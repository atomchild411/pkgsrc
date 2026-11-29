$NetBSD$

From the author's repository, commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/effects.c.orig
+++ src/effects.c
@@ -39,6 +39,11 @@
 
     if (!ctx->dpy->caps.color_matrix)
         return NULL;
+    if (t->list != NULL && t->list != ctx->list) {
+        /* its copy would be made in another thread's share list than t's names */
+        ieg_tex_owned(ctx, t);
+        return NULL;
+    }
     memcpy(key, m, 16 * sizeof *key);
     for (i = 0; i < 4; i++)
         key[16 + i] = b != NULL ? b[i] : 0.0f;
