$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread), 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output) and a667998 (pbuffers start
white and textures made without pixels start clear, not with old graphics memory).
Also commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).
Also commit d21f00d (pbuffers from the configuration with the least
accumulation, a pool budget in pixels).
Also commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/target.c.orig
+++ src/target.c
@@ -25,21 +25,97 @@
 
 void ieg_present_forget(GLXDrawable d);
 
+/* Pbuffers alive and their pixels: on a real board they come out of its
+ * own memory (the screen's and the X server's too). Logged at debug 1. */
+static int live_pbufs;
+static long live_pixels;
+
+/* Pbuffers handed out and not drawn on yet. A pbuffer as it comes from GLX or
+ * the pool holds what was last drawn in that memory: on SGI boards another
+ * frame, often another program's, and WebKit, drawing only what it counts as
+ * damaged, may never cover all of it. So the first time a context is bound to
+ * one (ieg_glx_bind, on the binding thread: GLX refuses a context current on
+ * another thread), it is cleared to white. */
+#define FRESH_MAX 64
+static GLXDrawable fresh[FRESH_MAX];
+
+static void
+fresh_drop(GLXDrawable d)
+{
+    int i;
+
+    for (i = 0; i < FRESH_MAX; i++)
+        if (fresh[i] == d)
+            fresh[i] = None;
+}
+
+/* Whether d is a pbuffer not drawn on yet; it no longer is after this. */
+int
+ieg_pbuf_take_fresh(GLXDrawable d)
+{
+    int i;
+
+    if (d == None)
+        return 0;
+    for (i = 0; i < FRESH_MAX; i++)
+        if (fresh[i] == d) {
+            fresh[i] = None;
+            return 1;
+        }
+    return 0;
+}
+
 static void
 pbuf_destroy(struct ieg_display *dpy, struct ieg_pbuf *pb)
 {
+    fresh_drop(pb->id);
+    live_pbufs--;
+    live_pixels -= (long)pb->w * pb->h;
+    ieg_dbg(1, "pbuffer -%#lx %dx%d: live %d (%ld kpx), pool %d, textures %ld ktexels", (unsigned long)pb->id,
+        pb->w, pb->h, live_pbufs, live_pixels / 1000, dpy->npool, ieg_tex_texels / 1000);
     ieg_present_forget(pb->id);
     /* Not while anything is current on it. */
-    ieg_glx_bind(dpy, dpy->root, dpy->null_pb->id);
+    ieg_glx_bind(dpy, dpy->work, dpy->null_pb->id);
     if (ieg_self()->ctx != NULL && ieg_self()->ctx->drawable == pb->id)
         ieg_self()->ctx->drawable = None;
     G.glXDestroyGLXPbufferSGIX(dpy->x, pb->id);
     free(pb);
+    ieg_root_release(dpy);
+}
+
+static struct ieg_pbuf *pbuf_get(struct ieg_display *dpy, int w, int h);
+
+/* Would a w x h pbuffer take the pbuffers and textures past the graphics
+ * memory budget (probe.c, memory_budget)? */
+static int
+over_budget(struct ieg_display *dpy, int w, int h)
+{
+    long bpp = dpy->caps.pbuffer_bpp;
+
+    if (dpy->caps.mem_budget <= 0)
+        return 0;
+    return (live_pixels + (long)w * h) * bpp + ieg_tex_texels * 4 > dpy->caps.mem_budget;
 }
 
 struct ieg_pbuf *
 ieg_pbuf_get(struct ieg_display *dpy, int w, int h)
 {
+    struct ieg_pbuf *pb = pbuf_get(dpy, w, h);
+    int i;
+
+    if (pb != NULL) {
+        fresh_drop(pb->id);
+        for (i = 0; i < FRESH_MAX && fresh[i] != None; i++)
+            ;
+        if (i < FRESH_MAX)
+            fresh[i] = pb->id;
+    }
+    return pb;
+}
+
+static struct ieg_pbuf *
+pbuf_get(struct ieg_display *dpy, int w, int h)
+{
     struct ieg_pbuf **pp, *pb;
     GLXPbufferSGIX id;
 
@@ -56,6 +132,20 @@
             w, h, dpy->caps.pbuffer_max_w, dpy->caps.pbuffer_max_h);
         return NULL;
     }
+    while (over_budget(dpy, w, h) && dpy->pool != NULL) {
+        /* within the graphics memory budget: what the pool holds goes first */
+        pb = dpy->pool;
+        dpy->pool = pb->next;
+        dpy->npool--;
+        pbuf_destroy(dpy, pb);
+    }
+    if (over_budget(dpy, w, h)) {
+        ieg_dbg(1, "pbuffer %dx%d REFUSED: over the graphics memory budget (live %d, %ld kpx; textures %ld ktexels)",
+            w, h, live_pbufs, live_pixels / 1000, ieg_tex_texels / 1000);
+        ieg_once("budget", "graphics memory budget reached (%ld MB): a %dx%d render target is not made",
+            dpy->caps.mem_budget / 1048576L, w, h);
+        return NULL;
+    }
     id = ieg_make_pbuffer(dpy, w, h);
     while (id == None && dpy->pool != NULL) {
         /* Out of pbuffer memory: give back what the pool holds. */
@@ -66,6 +156,8 @@
         id = ieg_make_pbuffer(dpy, w, h);
     }
     if (id == None) {
+        ieg_dbg(1, "pbuffer %dx%d FAILED: live %d (%ld kpx), pool %d, textures %ld ktexels", w, h, live_pbufs,
+            live_pixels / 1000, dpy->npool, ieg_tex_texels / 1000);
         ieg_once("pbuffer-fail", "cannot create a %dx%d pbuffer (out of pbuffer memory?)", w, h);
         return NULL;
     }
@@ -73,14 +165,34 @@
     pb->id = id;
     pb->w = w;
     pb->h = h;
-    ieg_dbg(2, "pbuffer %#lx %dx%d", (unsigned long)id, w, h);
+    live_pbufs++;
+    live_pixels += (long)w * h;
+    ieg_dbg(1, "pbuffer +%#lx %dx%d: live %d (%ld kpx), pool %d, textures %ld ktexels", (unsigned long)id, w, h,
+        live_pbufs, live_pixels / 1000, dpy->npool, ieg_tex_texels / 1000);
     return pb;
 }
 
+/* Pixels the pool may keep, besides its POOL_MAX entries: on the VPro every pooled pbuffer holds
+ * board memory the X server and textures need too (8 bytes a pixel and more), and old sizes pile
+ * up after resizes. IRIX_EGL_POOL_PIXELS overrides. */
+static long
+pool_pixels(void)
+{
+    static long px = -1;
+    if (px < 0) {
+        const char *e = getenv("IRIX_EGL_POOL_PIXELS");
+        px = e != NULL ? atol(e) : 2000000L;
+        if (px < 0)
+            px = 0;
+    }
+    return px;
+}
+
 void
 ieg_pbuf_put(struct ieg_display *dpy, struct ieg_pbuf *pb)
 {
-    struct ieg_pbuf **pp;
+    struct ieg_pbuf **pp, *drop;
+    long kept = 0;
     int n = 0;
 
     if (pb == NULL || pb == dpy->null_pb)
@@ -89,15 +201,21 @@
     pb->next = dpy->pool;
     dpy->pool = pb;
     dpy->npool++;
-    if (dpy->npool <= POOL_MAX)
-        return;
-    for (pp = &dpy->pool; *pp != NULL && ++n < POOL_MAX; pp = &(*pp)->next)
-        ;
-    if (*pp != NULL && (*pp)->next != NULL) {
-        struct ieg_pbuf *old = (*pp)->next;
-        (*pp)->next = NULL;
+    /* keep the newest that fit the count and the pixels; give back the rest */
+    for (pp = &dpy->pool; *pp != NULL; pp = &(*pp)->next) {
+        long px = (long)(*pp)->w * (*pp)->h;
+        if (n + 1 > POOL_MAX || kept + px > pool_pixels())
+            break;
+        kept += px;
+        n++;
+    }
+    drop = *pp;
+    *pp = NULL;
+    while (drop != NULL) {
+        struct ieg_pbuf *next = drop->next;
         dpy->npool--;
-        pbuf_destroy(dpy, old);
+        pbuf_destroy(dpy, drop);
+        drop = next;
     }
 }
 
@@ -153,11 +271,12 @@
     ieg_glx_bind(ctx->dpy, ctx->glx, t->pb->id);
     ctx->drawable = t->pb->id;
     ctx->target_tex = t;
+    ieg_tex_owned(ctx, t);
     ieg_bind_gl_texture(ctx, 0, t->gl);
     ieg_copy_to_texture(t);
     t->pb_newer = 0;
     t->tex_newer = 0;
-    ieg_dbg(3, "texture %u <- pbuffer %dx%d", t->gl, t->w, t->h);
+    ieg_dbg(2, "tex %u: <- pbuffer %#lx %dx%d", t->gl, (unsigned long)t->pb->id, t->w, t->h);
 }
 
 /* Draw the texture into its pbuffer (GL is current on it). */
@@ -166,7 +285,7 @@
 {
     ieg_blit_texture(ctx, t);
     t->tex_newer = 0;
-    ieg_dbg(3, "pbuffer <- texture %u %dx%d", t->gl, t->w, t->h);
+    ieg_dbg(2, "tex %u: -> pbuffer %#lx %dx%d", t->gl, (unsigned long)t->pb->id, t->w, t->h);
 }
 
 void
@@ -217,6 +336,17 @@
         resolve(ctx, old);
     if (!ieg_glx_bind(ctx->dpy, ctx->glx, d))
         return;
+    if (ctx->drawable != d)
+        ieg_drawable_changed(ctx);
+    if (ieg_debug >= 2 && ctx->drawable != d) {
+        GLint vp[4], sc[4];
+        G.glGetIntegerv(GL_VIEWPORT, vp);
+        G.glGetIntegerv(GL_SCISSOR_BOX, sc);
+        ieg_dbg(2, "switch to %#lx: GL viewport %d,%d %dx%d scissor %d,%d %dx%d %s; cached viewport %dx%d scissor %d,%d %dx%d",
+            (unsigned long)d, vp[0], vp[1], vp[2], vp[3], sc[0], sc[1], sc[2], sc[3],
+            G.glIsEnabled(GL_SCISSOR_TEST) ? "on" : "off", ctx->viewport[2], ctx->viewport[3],
+            ctx->scissor[0], ctx->scissor[1], ctx->scissor[2], ctx->scissor[3]);
+    }
     ctx->drawable = d;
     ctx->target_tex = t;
     if (t != NULL && t->tex_newer)
@@ -248,6 +378,8 @@
             t->pb = ieg_pbuf_get(ctx->dpy, t->w, t->h);
             t->pb_newer = 0;
             t->tex_newer = t->defined > 1; /* it has pixels to carry over */
+            ieg_dbg(2, "tex %u: drawn into via pbuffer %#lx %dx%d (carry over %d)", t->gl,
+                t->pb != NULL ? (unsigned long)t->pb->id : 0UL, t->w, t->h, t->tex_newer);
         }
         pb = t->pb;
     } else {
