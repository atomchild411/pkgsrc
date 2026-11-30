$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread), 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output), b8d3990 (copies reset the
pixel transfer state first), bba8de9 (the expose watcher gets a 1 MB stack) and
9368e9f (sync the window resize before copying the whole frame in).
Also commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).
Also commit d21f00d (pbuffers from the configuration with the least
accumulation, a pool budget in pixels).
Also commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).
Also commit 2a3ff21 (a whole frame raises its window; a frame from
another pbuffer than the last one goes in whole).
Also commit e34bf38 (a frame with no rects is whole, and raises its
window).

--- src/present.c.orig
+++ src/present.c
@@ -18,18 +18,26 @@
  * one: GPU to GPU. When the window is exposed (uncovered), a thread with its
  * own X connection repaints it from the last frame, without the caller.
  */
+#include <stdio.h>
 #include <stdlib.h>
 #include <string.h>
 #include <EGL/egl.h>
 #include "state.h"
 #include "gen/api.h"
 
-void ieg_glx_forget(struct ieg_display *dpy);
+
+#ifndef GL_POST_COLOR_MATRIX_RED_BIAS_SGI
+#define GL_POST_COLOR_MATRIX_RED_BIAS_SGI 0x80B8
+#endif
+#ifndef GL_COLOR
+#define GL_COLOR 0x1800
+#endif
 
 struct present {
     Window parent, child;
     int w, h;               /* child size = last frame size */
     int flip;
+    int whole;              /* made or resized, or another source: the next frame goes in whole */
     GLXDrawable src;        /* where the last frame is; None if gone */
     struct present *next;
 };
@@ -45,7 +53,11 @@
     char text[128];
 
     XGetErrorText(d, e->error_code, text, sizeof text);
-    ieg_once("x-error", "X error: %s (request %d); carrying on", text, e->request_code);
+    if (ieg_debug >= 1)
+        ieg_dbg(1, "X error: %s (request %d.%d, resource %#lx, serial %lu)", text, e->request_code,
+            e->minor_code, (unsigned long)e->resourceid, (unsigned long)e->serial);
+    else
+        ieg_once("x-error", "X error: %s (request %d); carrying on", text, e->request_code);
     return 0;
 }
 
@@ -63,9 +75,16 @@
 static void
 copy(struct ieg_display *dpy, GLXContext ctx, struct present *p, const int *rects, int n)
 {
+    static const GLenum scale[4] = { GL_RED_SCALE, GL_GREEN_SCALE, GL_BLUE_SCALE, GL_ALPHA_SCALE };
+    static const GLenum bias[4] = { GL_RED_BIAS, GL_GREEN_BIAS, GL_BLUE_BIAS, GL_ALPHA_BIAS };
     GLfloat ortho[16] = { 0 };
     int i, whole[4];
 
+    /* the window's own configuration's context where pbuffers have another one */
+    if (dpy->present != NULL)
+        ctx = dpy->present;
+    ieg_dbg(3, "present: glXMakeCurrentReadSGI(window %#lx, pbuffer %#lx, %p)", (unsigned long)p->child,
+        (unsigned long)p->src, (void *)ctx);
     if (!G.glXMakeCurrentReadSGI(dpy->x, p->child, p->src, ctx)) {
         ieg_once("present-current", "cannot read a pbuffer while drawing to a window here");
         ieg_glx_forget(dpy);
@@ -74,6 +93,23 @@
     ieg_glx_forget(dpy);
     G.glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_PIXEL_MODE_BIT | GL_VIEWPORT_BIT | GL_TRANSFORM_BIT
         | GL_CURRENT_BIT | GL_SCISSOR_BIT | GL_STENCIL_BUFFER_BIT);
+    /* glCopyPixels goes through the pixel transfer path: a colour matrix or
+     * scale and bias left set would recolour the frame on its way (a white
+     * page came out yellow through the ARGB matrix). The pixel state was
+     * pushed with GL_PIXEL_MODE_BIT; the colour matrix is a matrix stack. */
+    G.glPixelTransferf(GL_MAP_COLOR, 0.0f);
+    for (i = 0; i < 4; i++) {
+        G.glPixelTransferf(scale[i], 1.0f);
+        G.glPixelTransferf(bias[i], 0.0f);
+    }
+    if (dpy->caps.color_matrix) {
+        /* identity is what every user of the colour matrix leaves; the
+         * matrix mode comes back with GL_TRANSFORM_BIT */
+        for (i = 0; i < 4; i++)
+            G.glPixelTransferf(GL_POST_COLOR_MATRIX_RED_BIAS_SGI + i, 0.0f);
+        G.glMatrixMode(GL_COLOR);
+        G.glLoadIdentity();
+    }
     for (i = dpy->caps.units - 1; i >= 0; i--) {
         if (G.glActiveTextureARB != NULL && dpy->caps.units > 1)
             G.glActiveTextureARB(0x84C0 + i);
@@ -85,10 +121,10 @@
     G.glDisable(GL_DEPTH_TEST);
     G.glDisable(GL_ALPHA_TEST);
     G.glColorMask(1, 1, 1, 1);
-    if (dpy->root_config->doublebuffer) {
+    if (dpy->present_config->doublebuffer)
         G.glDrawBuffer(GL_FRONT);
+    if (dpy->root_config->doublebuffer)
         G.glReadBuffer(GL_BACK);
-    }
     G.glViewport(0, 0, p->w, p->h);
     ortho[0] = 2.0f / p->w;
     ortho[5] = 2.0f / p->h;
@@ -128,6 +164,44 @@
     }
     G.glPopAttrib();
     G.glFlush();
+    if (dpy->present != NULL) {
+        /* free for the next thread that presents (GLX refuses a context current on another) */
+        G.glXMakeCurrent(dpy->x, None, NULL);
+        ieg_glx_forget(dpy);
+    }
+}
+
+/* IRIX_EGL_DUMP=dir: each whole frame presented is written as two PPMs,
+ * what the pbuffer holds and what the window shows after the copy, to
+ * tell a frame drawn wrong from one copied wrong. For debugging. */
+static void
+dump(struct ieg_display *dpy, struct present *p, const char *what, GLenum buf)
+{
+    static int n;
+    const char *dir = getenv("IRIX_EGL_DUMP");
+    char path[512];
+    unsigned char *px;
+    FILE *f;
+    int y;
+
+    if (dir == NULL || *dir == '\0')
+        return;
+    px = malloc((size_t)p->w * p->h * 3);
+    if (px == NULL)
+        return;
+    G.glFinish();
+    G.glPixelStorei(GL_PACK_ALIGNMENT, 1);
+    G.glReadBuffer(buf);
+    G.glReadPixels(0, 0, p->w, p->h, GL_RGB, GL_UNSIGNED_BYTE, px);
+    snprintf(path, sizeof path, "%s/present-%03d-%s-%dx%d.ppm", dir, n++ / 2, what, p->w, p->h);
+    if ((f = fopen(path, "wb")) != NULL) {
+        fprintf(f, "P6\n%d %d\n255\n", p->w, p->h);
+        for (y = p->h - 1; y >= 0; y--)
+            fwrite(px + (size_t)y * p->w * 3, 3, p->w, f);
+        fclose(f);
+        ieg_dbg(1, "dumped %s", path);
+    }
+    free(px);
 }
 
 static void *
@@ -136,6 +210,8 @@
     struct ieg_display *dpy = arg;
     XEvent ev;
 
+    ieg_dbg(1, "expose watcher started");
+
     for (;;) {
         struct present *p;
         int r[4];
@@ -149,18 +225,43 @@
         ieg_lock();
         for (p = presents; p != NULL; p = p->next)
             if (p->child == ev.xexpose.window && p->src != None)
-                copy(dpy, dpy->root, p, r, 1);
+                copy(dpy, dpy->present, p, r, 1);
+        /* not current here between exposes: the present context is every thread's */
+        if (G.glXGetCurrentContext() == dpy->present) {
+            G.glXMakeCurrent(dpy->x, None, NULL);
+            ieg_glx_forget(dpy);
+        }
         ieg_unlock();
     }
     return NULL;
 }
 
+/* The watcher makes GL calls (glXMakeCurrentReadSGI, glCopyPixels), and on
+ * SGI graphics those run deep in the driver: IRIX's default thread stack
+ * (128 KB) is too small for them, and running out kills the whole process
+ * ("process or stack limit exceeded"). Moving and resizing the window send
+ * it a burst of exposes. */
+#define WATCHER_STACK (1024 * 1024)
+
+static int
+start_watcher(struct ieg_display *dpy)
+{
+    pthread_attr_t attr;
+    int ok;
+
+    pthread_attr_init(&attr);
+    pthread_attr_setstacksize(&attr, WATCHER_STACK);
+    ok = pthread_create(&watcher, &attr, watch, dpy) == 0;
+    pthread_attr_destroy(&attr);
+    return ok;
+}
+
 static struct present *
 find(struct ieg_display *dpy, Window parent, int w, int h, int flip)
 {
     struct present *p;
     XSetWindowAttributes swa;
-    XVisualInfo *vi = dpy->root_config->vi;
+    XVisualInfo *vi = dpy->present_config != NULL ? dpy->present_config->vi : NULL;
 
     for (p = presents; p != NULL; p = p->next)
         if (p->parent == parent)
@@ -179,26 +280,35 @@
         swa.colormap = XCreateColormap(dpy->x, RootWindow(dpy->x, dpy->screen), vi->visual, AllocNone);
         swa.border_pixel = 0;
         swa.background_pixmap = None;
+        /* A resize keeps what is shown (X's default throws it away: black
+         * until the next frame, and a frame of damaged rects leaves it so). */
+        swa.bit_gravity = NorthWestGravity;
         p->child = XCreateWindow(dpy->x, parent, 0, 0, w, h, 0, vi->depth, InputOutput, vi->visual,
-            CWColormap | CWBorderPixel | CWBackPixmap, &swa);
+            CWColormap | CWBorderPixel | CWBackPixmap | CWBitGravity, &swa);
         XMapWindow(dpy->x, p->child);
         XSync(dpy->x, False);
         p->w = w;
         p->h = h;
+        p->whole = 1;
         p->next = presents;
         presents = p;
         if (watch_x != NULL) {
             XSelectInput(watch_x, p->child, ExposureMask);
             XFlush(watch_x);
-            if (!watching && pthread_create(&watcher, NULL, watch, dpy) == 0)
+            if (!watching && start_watcher(dpy))
                 watching = 1;
         }
         ieg_dbg(1, "presenting into window %#lx (a child of %#lx), %dx%d", (unsigned long)p->child,
             (unsigned long)parent, w, h);
     } else if (p->w != w || p->h != h) {
+        /* Synced before the whole frame is copied in: GL draws into the
+         * window at the size the server has, and an unsynced copy is cut off
+         * at the old size, leaving the new part unpainted until an expose. */
         XResizeWindow(dpy->x, p->child, w, h);
+        XSync(dpy->x, False);
         p->w = w;
         p->h = h;
+        p->whole = 1;
     }
     p->flip = flip;
     return p;
@@ -224,8 +334,48 @@
         ieg_unlock();
         return EGL_FALSE;
     }
+    /* A frame from another pbuffer than the last one shown goes in whole: the
+     * tabs of a WebKit Web process present into this one window, each from a
+     * pbuffer of its own, and a frame's rects say what changed since that
+     * pbuffer's own last frame, not since the frame the window shows (a tab
+     * switched to kept showing the old tab's page). A pbuffer gone counts as
+     * another (ieg_present_forget). */
+    if (p->src != ctx->drawable)
+        p->whole = 1;
     p->src = ctx->drawable;
-    copy(dpy, ctx->glx, p, rects, n_rects > 0 && rects != NULL ? n_rects : 0);
+    /* No rects means all of it changed: a whole frame like any other. A
+     * frame WebKit draws only to show a page again (a tab switched back to,
+     * after its painting was suspended) has no damage, so it comes this way
+     * and must raise the window as well. */
+    if (n_rects <= 0 || rects == NULL)
+        p->whole = 1;
+    /* A window just made or resized may hold nothing of the last frame (a
+     * real server discards contents on resize when it must): the rects say
+     * what changed since that frame, so the whole of this one goes in. */
+    ieg_dbg(2, "present: pbuffer %#lx %dx%d -> window %#lx, %s", (unsigned long)p->src, width, height,
+        (unsigned long)p->child, n_rects > 0 && rects != NULL && !p->whole ? "rects" : "whole");
+    /* Each process presenting into parent has a child window of its own
+     * there (WebKit runs pages of different sites in different Web
+     * processes, and the tabs of one browser window share its page area):
+     * the one made last stays on top, so a tab switched back to drew its
+     * frames under the other tab's. A whole frame (a tab shown again gets
+     * one) raises the window it goes into. */
+    if (p->whole)
+        XRaiseWindow(dpy->x, p->child);
+    copy(dpy, ctx->glx, p, rects, n_rects > 0 && rects != NULL && !p->whole ? n_rects : 0);
+    if (p->whole && getenv("IRIX_EGL_DUMP") != NULL) {
+        /* current: drawing to the window, reading the pbuffer (again: copy() lets go of its own context) */
+        if (dpy->present != NULL)
+            G.glXMakeCurrentReadSGI(dpy->x, p->child, p->src, dpy->present);
+        dump(dpy, p, "pbuffer", dpy->root_config->doublebuffer ? GL_BACK : GL_FRONT);
+        if (G.glXMakeCurrentReadSGI(dpy->x, p->child, p->child, dpy->present ? dpy->present : ctx->glx)) {
+            dump(dpy, p, "window", GL_FRONT);
+        }
+        if (dpy->present != NULL)
+            G.glXMakeCurrent(dpy->x, None, NULL);
+        ieg_glx_forget(dpy);
+    }
+    p->whole = 0;
     ieg_use(ctx);
     ieg_unlock();
     return EGL_TRUE;
