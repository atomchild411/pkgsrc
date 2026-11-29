$NetBSD$

From the author's repository, commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/recipes/webkit_texmap.c.orig
+++ src/recipes/webkit_texmap.c
@@ -481,6 +481,7 @@
         report(o, O_RoundedRectClip, "drawn unclipped here (clips nested too deep, or no stencil)");
 
     if (t != NULL) {
+        ieg_tex_owned(ctx, t);
         ieg_bind_gl_texture(ctx, 0, t->gl);
         ieg_texture_enable(ctx, 0, 1);
         G.glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
@@ -497,6 +498,7 @@
     }
     if (o & O_ContentTexture) {
         /* sourceOver(content, colour so far) */
+        ieg_tex_owned(ctx, content);
         ieg_bind_gl_texture(ctx, 0, content->gl);
         ieg_texture_enable(ctx, 0, 1);
         ieg_texture_matrix(ctx, 0, content, ts);
