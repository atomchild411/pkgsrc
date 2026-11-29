$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread) and 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output).
Also commit d21f00d (pbuffers from the configuration with the least
accumulation, a pool budget in pixels).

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
 
@@ -126,6 +187,7 @@
                 ieg_dbg(1, "pbuffers need a current context here");
             }
         }
+        ieg_root_release(dpy);
     }
     return pb;
 }
@@ -279,6 +341,17 @@
         return 0;
     }
     dpy->root = G.glXCreateContextWithConfigSGIX(dpy->x, dpy->root_config->fb, GLX_RGBA_TYPE_SGIX, NULL, True);
+    if (dpy->present_config != NULL && dpy->present_config != dpy->root_config)
+        dpy->present = G.glXCreateContextWithConfigSGIX(dpy->x, dpy->present_config->fb, GLX_RGBA_TYPE_SGIX,
+            NULL, True);
+    /* Direct or indirect: SGI's GLX quietly makes every context indirect
+     * (rendered by an X server helper) when the display was opened by an
+     * Xlib other than IRIX's own /usr/lib32/libX11.so.1. */
+    if (ieg_debug >= 1 && dpy->root != NULL) {
+        Bool (*is_direct)(Display *, GLXContext) = (Bool (*)(Display *, GLXContext))dlsym(dpy->libgl, "glXIsDirect");
+        ieg_dbg(1, "display \"%s\", root context %p: %s", DisplayString(dpy->x), (void *)dpy->root,
+            is_direct ? (is_direct(dpy->x, dpy->root) ? "direct" : "INDIRECT") : "direct?");
+    }
     if (dpy->root == NULL) {
         ieg_fail("cannot create an OpenGL context on this display");
         return 0;
@@ -348,5 +421,6 @@
             c->bgra_by_matrix ? "colour matrix" : "CPU swap");
         ieg_log("GLX current is per %s", c->glx_current_per_thread ? "thread" : "process");
     }
+    ieg_root_release(dpy);
     return 1;
 }
