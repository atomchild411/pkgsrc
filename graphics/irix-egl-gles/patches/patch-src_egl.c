$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread) and 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output).
Also commit d21f00d (pbuffers from the configuration with the least
accumulation, a pool budget in pixels).
Also commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/egl.c.orig
+++ src/egl.c
@@ -11,6 +11,7 @@
 #include <stdio.h>
 #include <stdlib.h>
 #include <string.h>
+#include <dlfcn.h>
 #include <EGL/egl.h>
 #include <EGL/eglext.h>
 #include "state.h"
@@ -449,6 +450,7 @@
     struct ieg_display *dpy = display(d);
     struct ieg_surface *s = surface;
 
+    ieg_dbg(2, "eglDestroySurface(%p)", (void *)s);
     if (dpy == NULL)
         return EGL_FALSE;
     if (s == NULL)
@@ -602,18 +604,17 @@
     ctx = calloc(1, sizeof *ctx);
     ctx->dpy = dpy;
     ctx->config = c;
-    ctx->glx = G.glXCreateContextWithConfigSGIX(dpy->x, c->fb, GLX_RGBA_TYPE_SGIX, dpy->root, True);
-    if (ctx->glx == NULL) {
-        free(ctx);
-        ieg_unlock();
-        fail(EGL_BAD_ALLOC);
-        return EGL_NO_CONTEXT;
-    }
     if (share != NULL) {
         ctx->share = share->share;
         ctx->share->refs++;
     } else
-        ctx->share = ieg_share_new();
+        ctx->share = ieg_share_new(dpy);
+    /* Its GLX context is made at its first use (core.c, ieg_use), in the share list
+     * of the thread using it, from the pbuffers' configuration whatever the config
+     * asked for: GLX makes a context current only on drawables of its own
+     * configuration, and every target is a pbuffer. */
+    ctx->glx = NULL;
+
     ctx->unpack_align = ctx->pack_align = 4;
     ctx->line_width = 1;
     ctx->clear_depth = 1;
@@ -633,18 +634,33 @@
 context_free(struct ieg_ctx *ctx)
 {
     struct ieg_display *dpy = ctx->dpy;
+    struct ieg_share *share = ctx->share;
     unsigned i;
 
     for (i = 1; i < ctx->fbos.n; i++)
         free(ctx->fbos.v[i]);
     free(ctx->fbos.v);
     free(ctx->fbos.free);
-    ieg_share_unref(dpy, ctx->share);
-    /* It must not be current anywhere when it goes. */
-    ieg_glx_bind(dpy, dpy->root, dpy->null_pb->id);
-    G.glXDestroyContext(dpy->x, ctx->glx);
+
+    /* It must not be current anywhere while it is kept or when it goes. */
+    ieg_glx_bind(dpy, dpy->work, dpy->null_pb->id);
+    if (ctx->glx != NULL) {
+        /* Its group's textures may have been made by it and outlive it: the GLX
+         * context is kept until the group goes, and goes with it, before the
+         * group's share list roots (ieg_share_unref says why). */
+        GLXContext *v = realloc(share->retired, (share->nretired + 1) * sizeof *v);
+        if (v != NULL) {
+            share->retired = v;
+            share->retired[share->nretired++] = ctx->glx;
+        }
+        /* else out of memory: leaked, which is better than destroying it under textures that live on */
+    }
+    ieg_dbg(1, "context %p: %s", (void *)ctx->glx, ctx->glx == NULL ? "never used"
+        : share->refs > 1 ? "released, kept while its share group lives" : "goes with its share group");
+    ieg_share_unref(dpy, share, ctx->glx);
     free(ctx->extensions);
     free(ctx);
+    ieg_root_release(dpy);
 }
 
 EGLBoolean
@@ -653,6 +669,8 @@
     struct ieg_display *dpy = display(d);
     struct ieg_ctx *ctx = context;
 
+    ieg_dbg(2, "eglDestroyContext(%p: glx %p, %s)", (void *)ctx, ctx != NULL ? (void *)ctx->glx : NULL,
+        ctx != NULL && ctx->current ? "current: pending" : "not current");
     if (dpy == NULL)
         return EGL_FALSE;
     if (ctx == NULL)
@@ -694,6 +712,8 @@
     struct ieg_surface *ds = draw, *rs = read;
     struct ieg_thread *t;
 
+    ieg_dbg(2, "eglMakeCurrent(draw %p, read %p, ctx %p: glx %p)", (void *)ds, (void *)rs, (void *)ctx,
+        ctx != NULL ? (void *)ctx->glx : NULL);
     if (dpy == NULL)
         return EGL_FALSE;
     if ((ds == NULL) != (rs == NULL))
