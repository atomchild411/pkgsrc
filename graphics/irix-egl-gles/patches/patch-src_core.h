$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread), 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output) and a667998 (pbuffers start
white and textures made without pixels start clear, not with old graphics memory).
Also commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).
Also commit d21f00d (pbuffers from the configuration with the least
accumulation, a pool budget in pixels).

--- src/core.h.orig
+++ src/core.h
@@ -50,6 +50,8 @@
 extern int ieg_debug; /* IRIX_EGL_DEBUG: 1 decisions, 2 calls */
 void ieg_log(const char *fmt, ...);             /* always, to stderr */
 void ieg_dbg(int level, const char *fmt, ...);  /* when ieg_debug >= level */
+struct ieg_ctx;
+void ieg_drawable_changed(struct ieg_ctx *ctx); /* its viewport and scissor set again */
 void ieg_once(const char *key, const char *fmt, ...); /* once per key */
 void ieg_fail(const char *fmt, ...);            /* record why we cannot run */
 const char *ieg_failure(void);
@@ -80,6 +82,7 @@
     GLXFBConfigSGIX fb;
     XVisualInfo *vi;        /* visual for windows, NULL if none */
     int r, g, b, a, depth, stencil, samples;
+    int accum;              /* accumulation bits, all four channels */
     int surface_type;       /* EGL_WINDOW_BIT | EGL_PBUFFER_BIT */
     int doublebuffer;
 };
@@ -94,7 +97,10 @@
     int platform;           /* EGL_PLATFORM_* it was asked for */
     void *libgl;            /* dlopen handle */
     GLXContext root;        /* every context we make shares with this */
-    struct ieg_config *root_config;
+    struct ieg_config *root_config; /* every context and pbuffer is made from it */
+    struct ieg_config *present_config; /* windows (present_to_window): has a visual */
+    GLXContext present;     /* copies frames into windows when present_config is
+                             * another configuration than root_config; else NULL */
     Window boot_win;        /* unmapped; for pbuffer creation when a context
                              * must be current (the iris shim) */
     struct ieg_pbuf *null_pb; /* current while a context has no surface */
@@ -139,6 +145,9 @@
 
 /* Make `c` current in GLX on `d`, if it is not already. */
 int ieg_glx_bind(struct ieg_display *dpy, GLXContext c, GLXDrawable d);
+void ieg_glx_forget(struct ieg_display *dpy);
+void ieg_root_release(struct ieg_display *dpy);
+int ieg_pbuf_take_fresh(GLXDrawable d);
 extern struct ieg_display ieg_the_display;
 
 /* Every GLES entry point starts with IEG_ENTER and leaves with IEG_LEAVE:
