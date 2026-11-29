$NetBSD$

From the author's repository, commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).

--- src/gles.c.orig
+++ src/gles.c
@@ -89,6 +89,8 @@
 ieg_glEnable(GLenum cap)
 {
     IEG_ENTER(IEG_VOID);
+    if (cap == GL_SCISSOR_TEST)
+        ieg_dbg(2, "glEnable(SCISSOR_TEST)");
     if (passed_cap(cap))
         G.glEnable(cap);
     else if (cap != GL_SAMPLE_ALPHA_TO_COVERAGE && cap != GL_SAMPLE_COVERAGE)
@@ -100,6 +102,8 @@
 ieg_glDisable(GLenum cap)
 {
     IEG_ENTER(IEG_VOID);
+    if (cap == GL_SCISSOR_TEST)
+        ieg_dbg(2, "glDisable(SCISSOR_TEST)");
     if (passed_cap(cap))
         G.glDisable(cap);
     else if (cap != GL_SAMPLE_ALPHA_TO_COVERAGE && cap != GL_SAMPLE_COVERAGE)
@@ -319,6 +323,7 @@
     ctx->viewport[1] = y;
     ctx->viewport[2] = width;
     ctx->viewport[3] = height;
+    ieg_dbg(2, "glViewport %d,%d %dx%d (drawable %#lx)", x, y, width, height, (unsigned long)ctx->drawable);
     G.glViewport(x, y, width, height);
     IEG_LEAVE(IEG_VOID);
 }
@@ -331,6 +336,7 @@
     ctx->scissor[1] = y;
     ctx->scissor[2] = width;
     ctx->scissor[3] = height;
+    ieg_dbg(2, "glScissor %d,%d %dx%d (drawable %#lx)", x, y, width, height, (unsigned long)ctx->drawable);
     G.glScissor(x, y, width, height);
     IEG_LEAVE(IEG_VOID);
 }
@@ -573,6 +579,8 @@
             ieg_texture_sync(ctx, ctx->target_tex);
         fb->color_type = texture != 0 ? GL_TEXTURE : GL_NONE;
         fb->color = texture;
+        ieg_dbg(2, "fbo %u: colour = texture %u (gl %u)", ctx->fbo, texture,
+            texture != 0 ? ieg_tex(ctx, texture)->gl : 0);
     } else if (texture != 0)
         ieg_once("depth-texture", "depth and stencil textures are not provided; the pbuffer's own buffers serve");
     IEG_LEAVE(IEG_VOID);
