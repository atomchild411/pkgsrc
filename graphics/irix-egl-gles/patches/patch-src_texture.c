$NetBSD$

From the author's repository, commit a667998: textures made without pixels
start clear, not with old graphics memory.
Also commits b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP) and 5a97934 (zero-filled textures read with packed rows, uploads reset the
row length).
Also commit 115f7fb (comment wording).

--- src/texture.c.orig
+++ src/texture.c
@@ -534,6 +534,9 @@
     }
     if (p->conv == CONV_MATRIX)
         ieg_color_matrix(NULL);
+    /* GL's own unpack state back to packed rows: anything else that hands GL client memory
+     * reads what it means to. */
+    G.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
     free(tmp);
 }
 
@@ -570,6 +573,8 @@
         ieg_once("fmt", "texture format %#x type %#x is not provided", format, type);
         IEG_LEAVE(IEG_VOID);
     }
+    ieg_dbg(2, "tex %u: define %dx%d%s (was %dx%d, pbuffer %#lx, pb_newer %d, tex_newer %d)", t->gl, width, height,
+        pixels == NULL ? " empty" : "", t->w, t->h, t->pb != NULL ? (unsigned long)t->pb->id : 0UL, t->pb_newer, t->tex_newer);
     t->pb_newer = 0; /* respecified: whatever was drawn is gone */
     t->gen++;
     t->w = width;
@@ -578,7 +583,22 @@
     t->ph = ctx->dpy->caps.npot ? height : pot(height);
     t->format = p.gl_format;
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
@@ -608,6 +628,8 @@
         ieg_once("fmt", "texture format %#x type %#x is not provided", format, type);
         IEG_LEAVE(IEG_VOID);
     }
+    ieg_dbg(2, "tex %u: upload %d,%d %dx%d (pbuffer %#lx, pb_newer %d)", t->gl, xoffset, yoffset, width, height,
+        t->pb != NULL ? (unsigned long)t->pb->id : 0UL, t->pb_newer);
     ieg_texture_sync(ctx, t); /* drawn pixels first, then the update on top */
     ieg_bind_gl_texture(ctx, 0, t->gl);
     upload(ctx, t, xoffset, yoffset, width, height, &p, pixels);
