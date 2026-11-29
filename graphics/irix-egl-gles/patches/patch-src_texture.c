$NetBSD$

From the author's repository, commit a667998: textures made without pixels
start clear, not with old graphics memory.
Also commits b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP) and 5a97934 (zero-filled textures read with packed rows, uploads reset the
row length).
Also commit 115f7fb (comment wording).
Also commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/texture.c.orig
+++ src/texture.c
@@ -107,6 +107,7 @@
     t->mag = GL_LINEAR;
     t->wrap_s = t->wrap_t = GL_REPEAT;
     G.glGenTextures(1, &t->gl);
+    t->list = ctx->list;
     ieg_bind_gl_texture(ctx, 0, t->gl);
     ieg_texture_apply_params(ctx, t);
     ieg_table_set(&ctx->share->textures, name, t);
@@ -175,7 +176,7 @@
             ctx->drawable = ieg_default_drawable(ctx);
         }
         ieg_table_del(&ctx->share->textures, textures[i]);
-        ieg_texture_free(ctx->dpy, t);
+        ieg_texture_release(ctx, t);
     }
     IEG_LEAVE(IEG_VOID);
 }
@@ -233,6 +234,7 @@
         ieg_error(ctx, GL_INVALID_ENUM);
         return;
     }
+    ieg_tex_owned(ctx, t);
     ieg_bind_gl_texture(ctx, 0, t->gl);
     ieg_texture_apply_params(ctx, t);
 }
@@ -534,6 +536,9 @@
     }
     if (p->conv == CONV_MATRIX)
         ieg_color_matrix(NULL);
+    /* GL's own unpack state back to packed rows: anything else that hands GL client memory
+     * reads what it means to. */
+    G.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
     free(tmp);
 }
 
@@ -570,15 +575,43 @@
         ieg_once("fmt", "texture format %#x type %#x is not provided", format, type);
         IEG_LEAVE(IEG_VOID);
     }
+    ieg_dbg(2, "tex %u: define %dx%d%s (was %dx%d, pbuffer %#lx, pb_newer %d, tex_newer %d)", t->gl, width, height,
+        pixels == NULL ? " empty" : "", t->w, t->h, t->pb != NULL ? (unsigned long)t->pb->id : 0UL, t->pb_newer, t->tex_newer);
     t->pb_newer = 0; /* respecified: whatever was drawn is gone */
     t->gen++;
+    if (t->defined)
+        ieg_tex_texels -= (long)t->pw * t->ph;
     t->w = width;
     t->h = height;
     t->pw = ctx->dpy->caps.npot ? width : pot(width);
     t->ph = ctx->dpy->caps.npot ? height : pot(height);
+    ieg_tex_texels += (long)t->pw * t->ph;
+    {
+        static long logged; /* each new million texels, up or down */
+        if (ieg_tex_texels / 1000000 != logged) {
+            logged = ieg_tex_texels / 1000000;
+            ieg_dbg(1, "textures %ld ktexels (tex %u %dx%d as %dx%d)", ieg_tex_texels / 1000, t->gl, width, height, t->pw, t->ph);
+        }
+    }
     t->format = p.gl_format;
+    ieg_tex_owned(ctx, t);
     ieg_bind_gl_texture(ctx, 0, t->gl);
-    G.glTexImage2D(GL_TEXTURE_2D, 0, p.gl_internal, t->pw, t->ph, 0, p.gl_format, GL_UNSIGNED_BYTE, NULL);
+    if (pixels == NULL) {
+        /* No contents given: GL leaves them undefined, and on SGI boards that is whatever the texture
+         * memory last held (another program's pictures). Start from transparent black instead. */
+        void *zero = calloc((size_t)t->pw * t->ph, 4);
+        /* Read as packed rows of pw: GL still has whatever unpack state the last upload left
+         * (a row length, after a sub-rectangle), which read past the end of this buffer (a
+         * crash where the image travels as GLX protocol (an emulated system); old heap contents,
+         * other pictures, in the texture on the VPro). */
+        G.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
+        G.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
+        G.glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
+        G.glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
+        G.glTexImage2D(GL_TEXTURE_2D, 0, p.gl_internal, t->pw, t->ph, 0, p.gl_format, GL_UNSIGNED_BYTE, zero);
+        free(zero);
+    } else
+        G.glTexImage2D(GL_TEXTURE_2D, 0, p.gl_internal, t->pw, t->ph, 0, p.gl_format, GL_UNSIGNED_BYTE, NULL);
     t->defined = 1;
     if (pixels != NULL) {
         upload(ctx, t, 0, 0, width, height, &p, pixels);
@@ -608,7 +641,10 @@
         ieg_once("fmt", "texture format %#x type %#x is not provided", format, type);
         IEG_LEAVE(IEG_VOID);
     }
+    ieg_dbg(2, "tex %u: upload %d,%d %dx%d (pbuffer %#lx, pb_newer %d)", t->gl, xoffset, yoffset, width, height,
+        t->pb != NULL ? (unsigned long)t->pb->id : 0UL, t->pb_newer);
     ieg_texture_sync(ctx, t); /* drawn pixels first, then the update on top */
+    ieg_tex_owned(ctx, t);
     ieg_bind_gl_texture(ctx, 0, t->gl);
     upload(ctx, t, xoffset, yoffset, width, height, &p, pixels);
     t->defined = 2;
@@ -635,6 +671,7 @@
         ieg_error(ctx, GL_INVALID_FRAMEBUFFER_OPERATION);
         IEG_LEAVE(IEG_VOID);
     }
+    ieg_tex_owned(ctx, t);
     ieg_bind_gl_texture(ctx, 0, t->gl);
     G.glCopyTexSubImage2D(GL_TEXTURE_2D, 0, xoffset, yoffset, x, y, width, height);
     t->defined = 2;
