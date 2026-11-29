$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread), 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output) and a667998 (pbuffers start
white and textures made without pixels start clear, not with old graphics memory).
Also commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).
Also commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/core.c.orig
+++ src/core.c
@@ -10,11 +10,15 @@
  */
 #include <stdio.h>
 #include <stdlib.h>
+#include <unistd.h>
 #include <string.h>
 #include <stdarg.h>
 #include <dlfcn.h>
+#include <pthread.h>
 #include "state.h"
 
+long ieg_tex_texels;
+
 struct ieg_gl11 G;
 struct ieg_display ieg_the_display;
 int ieg_debug;
@@ -85,17 +89,33 @@
         pc = &t->glx_ctx;
         pd = &t->glx_draw;
     }
-    if (*pc == c && *pd == d)
-        return 1;
-    if (!G.glXMakeCurrent(dpy->x, d, c)) {
-        ieg_log("glXMakeCurrent(%#lx, %p) failed", (unsigned long)d, (void *)c);
-        *pc = NULL;
-        *pd = None;
-        return 0;
+    if (*pc != c || *pd != d) {
+        if (!G.glXMakeCurrent(dpy->x, d, c)) {
+            ieg_log("glXMakeCurrent(%#lx, %p) failed", (unsigned long)d, (void *)c);
+            *pc = NULL;
+            *pd = None;
+            return 0;
+        }
+        ieg_dbg(3, "glXMakeCurrent(%#lx, %p)", (unsigned long)d, (void *)c);
+        *pc = c;
+        *pd = d;
+    }
+    /* Also when c is already current on d: the pool hands a pbuffer back
+     * under its old id, often the one this context last drew to, and a
+     * clear left for a later bind would land on a frame already drawn. */
+    if (ieg_pbuf_take_fresh(d)) {
+        /* A pbuffer's first use: white, like WebKit's own page background, so what WebKit has not
+         * drawn yet (a page still loading, a tab's tiles being repainted after it was hidden) shows
+         * as an empty page, not as what the memory held. WebKit clears a layer's target itself
+         * before drawing into it, so layers are unaffected. */
+        G.glPushAttrib(GL_COLOR_BUFFER_BIT | GL_SCISSOR_BIT);
+        G.glDisable(GL_SCISSOR_TEST);
+        G.glColorMask(1, 1, 1, 1);
+        G.glClearColor(1, 1, 1, 1);
+        G.glClear(GL_COLOR_BUFFER_BIT);
+        G.glPopAttrib();
+        ieg_dbg(1, "pbuffer %#lx cleared to white before its first use", (unsigned long)d);
     }
-    ieg_dbg(3, "glXMakeCurrent(%#lx, %p)", (unsigned long)d, (void *)c);
-    *pc = c;
-    *pd = d;
     return 1;
 }
 
@@ -112,13 +132,71 @@
     }
 }
 
+/* The work context, made current on this thread for a moment (a pbuffer or
+ * a context going, probing), let go of again. Every thread uses it so, and
+ * GLX refuses a context current on another thread (BadAccess): left current
+ * here, it would be refused everywhere else. */
+void
+ieg_root_release(struct ieg_display *dpy)
+{
+    if (!dpy->caps.glx_current_per_thread || ieg_self()->glx_ctx != dpy->work)
+        return;
+    G.glXMakeCurrent(dpy->x, None, NULL);
+    ieg_glx_forget(dpy);
+}
+
+/* ctx was just moved onto another drawable. Its viewport and scissor are
+ * set again: on the VPro the clip they make is worked out against the
+ * drawable current when they are set, and kept after a switch. A viewport
+ * set while the 64x64 null pbuffer was current (WebKit sets the new size's
+ * before drawing into the new target) clipped every frame after it to 64
+ * rows of the target (tests/t_resize). */
+void
+ieg_drawable_changed(struct ieg_ctx *ctx)
+{
+    G.glViewport(ctx->viewport[0], ctx->viewport[1], ctx->viewport[2], ctx->viewport[3]);
+    G.glScissor(ctx->scissor[0], ctx->scissor[1], ctx->scissor[2], ctx->scissor[3]);
+}
+
+/* The GLX context is made at the context's first use, in the share list of
+ * the thread using it (state.h, struct ieg_list, says why). */
+static int
+glx_make(struct ieg_ctx *ctx)
+{
+    struct ieg_display *dpy = ctx->dpy;
+    struct ieg_list *l = ieg_share_list(dpy, ctx->share);
+
+    if (l == NULL)
+        return 0;
+    ctx->glx = G.glXCreateContextWithConfigSGIX(dpy->x, dpy->root_config->fb, GLX_RGBA_TYPE_SGIX, l->root, True);
+    if (ctx->glx == NULL) {
+        ieg_once("ctx-make", "cannot create an OpenGL context");
+        return 0;
+    }
+    ctx->list = l;
+    l->any = ctx->glx;
+    if (ieg_debug >= 1) { /* direct, or rendered by the X server? */
+        Bool (*is_direct)(Display *, GLXContext) = (Bool (*)(Display *, GLXContext))dlsym(dpy->libgl, "glXIsDirect");
+        ieg_dbg(1, "context %p: config %d, %s, share list of thread %#lx", (void *)ctx->glx, ctx->config->id,
+            is_direct ? (is_direct(dpy->x, ctx->glx) ? "direct" : "INDIRECT") : "direct?", l->thread);
+    }
+    return 1;
+}
+
 void
 ieg_use(struct ieg_ctx *ctx)
 {
     GLXDrawable d = ctx->drawable != None ? ctx->drawable : ieg_default_drawable(ctx);
 
-    ieg_glx_bind(ctx->dpy, ctx->glx, d);
+    if (ctx->glx == NULL && !glx_make(ctx))
+        return;
+    if (ctx->list->thread != (unsigned long)pthread_self())
+        ieg_once("ctx-thread", "a context is used on another thread than the one it was first used on");
+    if (ieg_glx_bind(ctx->dpy, ctx->glx, d) && ctx->drawable != d)
+        ieg_drawable_changed(ctx);
     ctx->drawable = d;
+    if (ctx->list->ndead > 0)
+        ieg_list_flush(ctx->list);
 }
 
 /* ---- errors and logging ---- */
@@ -156,6 +234,8 @@
 
     if (ieg_debug < level)
         return;
+    /* which thread: contexts and drawables are bound per thread */
+    fprintf(stderr, "[%lx pid %d] ", (unsigned long)pthread_self(), (int)getpid());
     va_start(ap, fmt);
     vlog(fmt, ap);
     va_end(ap);
