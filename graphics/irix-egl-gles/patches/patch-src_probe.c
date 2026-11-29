$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread) and 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output).
Also commit d21f00d (pbuffers from the configuration with the least
accumulation, a pool budget in pixels).
Also commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/probe.c.orig
+++ src/probe.c
@@ -8,6 +8,7 @@
  */
 #include <stdio.h>
 #include <stdlib.h>
+#include <dlfcn.h>
 #include <string.h>
 #include <sys/time.h>
 #include "state.h"
@@ -78,6 +79,8 @@
         c->b = fbattr(dpy, fbs[i], GLX_BLUE_SIZE);
         c->a = fbattr(dpy, fbs[i], GLX_ALPHA_SIZE);
         c->depth = fbattr(dpy, fbs[i], GLX_DEPTH_SIZE);
+        c->accum = fbattr(dpy, fbs[i], GLX_ACCUM_RED_SIZE) + fbattr(dpy, fbs[i], GLX_ACCUM_GREEN_SIZE)
+            + fbattr(dpy, fbs[i], GLX_ACCUM_BLUE_SIZE) + fbattr(dpy, fbs[i], GLX_ACCUM_ALPHA_SIZE);
         c->stencil = fbattr(dpy, fbs[i], GLX_STENCIL_SIZE);
         c->samples = fbattr(dpy, fbs[i], GLX_SAMPLES_SGIS);
         c->doublebuffer = fbattr(dpy, fbs[i], GLX_DOUBLEBUFFER);
@@ -89,7 +92,65 @@
         c->id = ++k;
     }
     dpy->nconfigs = k;
-    dpy->root_config = k > 0 ? &dpy->configs[0] : NULL;
+    /* Configurations a window can have first, numbered again: the root
+     * configuration (contexts share its lists; present_to_window's window
+     * gets its visual) must have a visual, and an application's choice
+     * should match it. GLX lists pbuffer-only ones first on some boards
+     * (VPro: 8-bit alpha and stencil without a visual before 0x41/0x43),
+     * and with no visual frames could only be read back. */
+    {
+        int w = 0, j;
+        for (i = 0; i < k; i++)
+            if (dpy->configs[i].vi != NULL) {
+                struct ieg_config t = dpy->configs[i];
+                for (j = i; j > w; j--)
+                    dpy->configs[j] = dpy->configs[j - 1];
+                dpy->configs[w++] = t;
+            }
+        for (i = 0; i < k; i++)
+            dpy->configs[i].id = i + 1;
+        for (i = 0; i < k; i++)
+            ieg_dbg(1, "config %d: visual %#lx, depth %d, stencil %d, accum %d, %s", dpy->configs[i].id,
+                dpy->configs[i].vi ? (unsigned long)dpy->configs[i].vi->visualid : 0UL, dpy->configs[i].depth,
+                dpy->configs[i].stencil, dpy->configs[i].accum, dpy->configs[i].doublebuffer ? "double" : "single");
+    }
+    if (k == 0)
+        return 0;
+    /* Every pbuffer and context comes from one configuration (GLX makes a context current only
+     * on drawables of its own), and on the VPro a pbuffer takes board memory for each buffer its
+     * configuration has: colour and depth/stencil, 8 bytes a pixel, and an accumulation buffer
+     * where the X server was set up with hardware ones, about 25 bytes a pixel in all. With those
+     * a few pbuffers fill the board, and IRIX's VPro driver can panic when that happens. So the
+     * pbuffer configuration is the one with the least accumulation (then one with a visual, then
+     * single-buffered); windows get the least accumulation of those with a visual, and frames
+     * are copied into them by a context of their own when the two differ (glXMakeCurrentReadSGI
+     * reads a pbuffer of another configuration). IRIX_EGL_PBUFFER_CONFIG=<fbconfig id> chooses
+     * the pbuffer configuration, for testing. */
+    {
+        struct ieg_config *best = NULL, *win = NULL;
+        const char *force = getenv("IRIX_EGL_PBUFFER_CONFIG");
+        long fid = force != NULL ? strtol(force, NULL, 0) : 0;
+        for (i = 0; i < k; i++) {
+            struct ieg_config *c = &dpy->configs[i];
+            if (fid != 0) {
+                if (fbattr(dpy, c->fb, GLX_FBCONFIG_ID_SGIX) == fid)
+                    best = c;
+            } else if (best == NULL || c->accum < best->accum
+                || (c->accum == best->accum && (c->vi != NULL) > (best->vi != NULL))
+                || (c->accum == best->accum && (c->vi != NULL) == (best->vi != NULL)
+                    && c->doublebuffer < best->doublebuffer))
+                best = c;
+            if (c->vi != NULL && (win == NULL || c->accum < win->accum
+                || (c->accum == win->accum && c->doublebuffer < win->doublebuffer)))
+                win = c;
+        }
+        if (best == NULL)
+            best = &dpy->configs[0];
+        dpy->root_config = best;
+        dpy->present_config = best->vi != NULL ? best : win;
+        ieg_dbg(1, "pbuffers: config %d (accum %d)%s; windows: config %d", best->id, best->accum,
+            best->vi != NULL ? "" : ", no visual", dpy->present_config ? dpy->present_config->id : 0);
+    }
     return k;
 }
 
@@ -110,22 +171,56 @@
     return dpy->boot_win;
 }
 
+static int pbuffer_xerr;
+
+static int
+pbuffer_error(Display *d, XErrorEvent *e)
+{
+    (void)d;
+    pbuffer_xerr = e->error_code;
+    return 0;
+}
+
+/* A pbuffer the board has no room for comes back as an id, then a BadAlloc
+ * X error, which Xlib's default handler answers by ending the program. So
+ * the request is made under a handler of our own and synchronised, and a
+ * refusal is None (callers give up the target or free memory and retry). */
+static GLXPbufferSGIX
+make_pbuffer(struct ieg_display *dpy, int w, int h, int *attrs)
+{
+    int (*old)(Display *, XErrorEvent *);
+    GLXPbufferSGIX pb;
+
+    XSync(dpy->x, False);
+    pbuffer_xerr = 0;
+    old = XSetErrorHandler(pbuffer_error);
+    pb = G.glXCreateGLXPbufferSGIX(dpy->x, dpy->root_config->fb, w, h, attrs);
+    XSync(dpy->x, False);
+    XSetErrorHandler(old);
+    if (pbuffer_xerr) {
+        ieg_dbg(1, "pbuffer %dx%d: X error %d", w, h, pbuffer_xerr);
+        return None;
+    }
+    return pb;
+}
+
 GLXPbufferSGIX
 ieg_make_pbuffer(struct ieg_display *dpy, int w, int h)
 {
     int attrs[] = { GLX_PRESERVED_CONTENTS_SGIX, True, None };
     GLXPbufferSGIX pb;
 
-    pb = G.glXCreateGLXPbufferSGIX(dpy->x, dpy->root_config->fb, w, h, attrs);
+    pb = make_pbuffer(dpy, w, h, attrs);
     if (pb == None && G.glXGetCurrentContext() == NULL && boot_window(dpy) != None) {
         /* GLX does not need a current context here; the iris shim does. */
-        if (ieg_glx_bind(dpy, dpy->root, dpy->boot_win)) {
-            pb = G.glXCreateGLXPbufferSGIX(dpy->x, dpy->root_config->fb, w, h, attrs);
+        if (ieg_glx_bind(dpy, dpy->work, dpy->boot_win)) {
+            pb = make_pbuffer(dpy, w, h, attrs);
             if (pb != None && !dpy->caps.pbuffer_needs_current) {
                 dpy->caps.pbuffer_needs_current = 1;
                 ieg_dbg(1, "pbuffers need a current context here");
             }
         }
+        ieg_root_release(dpy);
     }
     return pb;
 }
@@ -253,6 +348,60 @@
     sscanf(c->gl_version, "%d.%d", &c->gl_major, &c->gl_minor);
 }
 
+/*
+ * On the VPro the screen, pbuffers and textures share the board's memory
+ * (32 or 128 MB, the number at the end of the renderer string). When it
+ * runs out, the driver evicts textures and pbuffers to the host, and that
+ * eviction pass can panic IRIX (a NULL pointer in mm_shake; seen with
+ * several contexts sharing textures). So pbuffers are refused before the
+ * board is full: a layer goes undrawn instead of the machine going down.
+ *
+ * The screen takes 10 or 18 bytes a pixel (an 8- or 16-byte framebuffer)
+ * and 12 more with hardware accumulation buffers (setmon -a1), as SGI's VPro
+ * porting guide gives it; that left as free what we measured on a 128 MB
+ * board at 1280x1024 (90 MB with -a1, 107 MB without). The budget is half
+ * of it, since the X server and other programs use the board too;
+ * IRIX_EGL_BUDGET_MB sets it (0: no limit). A pbuffer pixel takes 8 bytes
+ * (colour, depth and stencil), 25 with a 24-bit accumulation buffer; a
+ * texel 4.
+ */
+static void
+memory_budget(struct ieg_display *dpy)
+{
+    struct ieg_caps *c = &dpy->caps;
+    int want[] = { GLX_RENDER_TYPE_SGIX, GLX_RGBA_BIT_SGIX, GLX_DRAWABLE_TYPE_SGIX, GLX_WINDOW_BIT_SGIX, None };
+    const char *env = getenv("IRIX_EGL_BUDGET_MB"), *slash;
+    GLXFBConfigSGIX *fbs;
+    int n = 0, i, deep = 0, hw_accum = 0, board_mb = 0;
+    long screen, board;
+
+    c->pbuffer_bpp = dpy->root_config->accum >= 96 ? 25 : 8;
+    if (env != NULL && *env != '\0') {
+        c->mem_budget = atol(env) * 1048576L;
+        ieg_dbg(1, "graphics memory budget %ld MB (IRIX_EGL_BUDGET_MB)", c->mem_budget / 1048576L);
+        return;
+    }
+    if (strncmp(c->gl_renderer, "VPRO", 4) != 0 || (slash = strrchr(c->gl_renderer, '/')) == NULL
+        || (board_mb = atoi(slash + 1)) <= 0)
+        return;
+    fbs = G.glXChooseFBConfigSGIX(dpy->x, dpy->screen, want, &n);
+    for (i = 0; i < n; i++) {
+        if (fbattr(dpy, fbs[i], GLX_DOUBLEBUFFER) && fbattr(dpy, fbs[i], GLX_DEPTH_SIZE) > 0)
+            deep = 1;
+        if (fbattr(dpy, fbs[i], GLX_ACCUM_RED_SIZE) >= 24)
+            hw_accum = 1;
+    }
+    if (fbs != NULL)
+        XFree(fbs);
+    board = board_mb * 1048576L;
+    screen = (long)DisplayWidth(dpy->x, dpy->screen) * DisplayHeight(dpy->x, dpy->screen)
+        * ((deep ? 18 : 10) + (hw_accum ? 12 : 0));
+    c->mem_budget = screen < board ? (board - screen) / 2 : board / 8;
+    ieg_dbg(1, "graphics memory: %d MB board, screen %ld MB (%d-byte framebuffer%s), budget %ld MB, pbuffers %d bytes a pixel",
+        board_mb, screen / 1048576L, deep ? 16 : 8, hw_accum ? ", hardware accumulation" : "",
+        c->mem_budget / 1048576L, c->pbuffer_bpp);
+}
+
 int
 ieg_probe(struct ieg_display *dpy)
 {
@@ -278,8 +427,28 @@
         ieg_fail("no 32-bit RGBA pbuffer configuration with 8-bit alpha and a stencil buffer on this display");
         return 0;
     }
-    dpy->root = G.glXCreateContextWithConfigSGIX(dpy->x, dpy->root_config->fb, GLX_RGBA_TYPE_SGIX, NULL, True);
-    if (dpy->root == NULL) {
+    /*
+     * Contexts share with their EGL share group's root context (objects.c),
+     * which is never made current. On the VPro, a share group whose root has
+     * been current (even once, on a drawable of its own) panics IRIX when
+     * graphics memory runs short and the driver evicts the group's textures
+     * (KERNEL FAULT, Bad addr 0x8, in mm_shake), whichever program fills the
+     * board. What the library draws or probes itself is done with contexts
+     * outside every group: work (the pbuffers' configuration) and present
+     * (the windows').
+     */
+    dpy->work = G.glXCreateContextWithConfigSGIX(dpy->x, dpy->root_config->fb, GLX_RGBA_TYPE_SGIX, NULL, True);
+    dpy->present = G.glXCreateContextWithConfigSGIX(dpy->x,
+        (dpy->present_config != NULL ? dpy->present_config : dpy->root_config)->fb, GLX_RGBA_TYPE_SGIX, NULL, True);
+    /* Direct or indirect: SGI's GLX quietly makes every context indirect
+     * (rendered by an X server helper) when the display was opened by an
+     * Xlib other than IRIX's own /usr/lib32/libX11.so.1. */
+    if (ieg_debug >= 1 && dpy->work != NULL) {
+        Bool (*is_direct)(Display *, GLXContext) = (Bool (*)(Display *, GLXContext))dlsym(dpy->libgl, "glXIsDirect");
+        ieg_dbg(1, "display \"%s\", work context %p: %s", DisplayString(dpy->x), (void *)dpy->work,
+            is_direct ? (is_direct(dpy->x, dpy->work) ? "direct" : "INDIRECT") : "direct?");
+    }
+    if (dpy->work == NULL) {
         ieg_fail("cannot create an OpenGL context on this display");
         return 0;
     }
@@ -291,7 +460,7 @@
     dpy->null_pb = calloc(1, sizeof *dpy->null_pb);
     dpy->null_pb->id = pb;
     dpy->null_pb->w = dpy->null_pb->h = 64;
-    if (!ieg_glx_bind(dpy, dpy->root, pb)) {
+    if (!ieg_glx_bind(dpy, dpy->work, pb)) {
         ieg_fail("cannot make a context current on a pbuffer");
         return 0;
     }
@@ -332,6 +501,8 @@
     if (c->color_matrix)
         check_color_matrix(dpy);
 
+    memory_budget(dpy);
+
     /* Is glXMakeCurrent per thread (GLX) or per process (the iris shim)? */
     if (pthread_create(&th, NULL, current_in_thread, &other) == 0) {
         pthread_join(th, NULL);
@@ -348,5 +519,6 @@
             c->bgra_by_matrix ? "colour matrix" : "CPU swap");
         ieg_log("GLX current is per %s", c->glx_current_per_thread ? "thread" : "process");
     }
+    ieg_root_release(dpy);
     return 1;
 }
