$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread), 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output) and a667998 (pbuffers start
white and textures made without pixels start clear, not with old graphics memory).
Also commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).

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
@@ -139,6 +141,9 @@
 
 /* Make `c` current in GLX on `d`, if it is not already. */
 int ieg_glx_bind(struct ieg_display *dpy, GLXContext c, GLXDrawable d);
+void ieg_glx_forget(struct ieg_display *dpy);
+void ieg_root_release(struct ieg_display *dpy);
+int ieg_pbuf_take_fresh(GLXDrawable d);
 extern struct ieg_display ieg_the_display;
 
 /* Every GLES entry point starts with IEG_ENTER and leaves with IEG_LEAVE:
