$NetBSD$

From the author's repository, commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/state.h.orig
+++ src/state.h
@@ -31,8 +31,27 @@
     GLenum usage;
 };
 
+/*
+ * A GLX share list of a share group: one for each thread the group's contexts
+ * are used on. On the VPro, textures of one share list drawn with by contexts
+ * on two threads panic IRIX when graphics memory runs short and the driver
+ * evicts them (KERNEL FAULT, Bad addr 0x8, in mm_shake), whichever program
+ * fills the board; a browser draws each tab on a thread of its own, sharing
+ * one group. So a group has a list for each thread: texture names live in the
+ * list of the thread that made them, and another thread's deletes wait for it.
+ */
+struct ieg_list {
+    unsigned long thread;   /* pthread_self() of the thread it is for */
+    GLXContext root;        /* what its contexts share with; never made current */
+    GLXContext any;         /* one of its contexts, to free its objects when the group goes */
+    GLuint *dead;           /* texture names deleted from another thread, to delete here */
+    int ndead, cap;
+    struct ieg_list *next;
+};
+
 struct ieg_texture {
     GLuint gl;              /* IRIX texture name */
+    struct ieg_list *list;  /* the share list gl (and fgl) belong to */
     int w, h;               /* level 0 as the program sees it */
     int pw, ph;             /* as allocated (power of two unless npot) */
     GLenum format;          /* GL 1.1 format of the allocation */
@@ -113,6 +132,11 @@
 struct ieg_share {
     int refs;
     struct ieg_table textures, buffers, renderbuffers, glsl;
+    /* GLX contexts of this group's destroyed EGL contexts, kept until the group's
+     * objects are gone (objects.c, ieg_share_unref) */
+    GLXContext *retired;
+    int nretired;
+    struct ieg_list *lists; /* its GLX share lists, one for each thread */
 };
 
 struct ieg_attrib {
@@ -129,7 +153,8 @@
 struct ieg_ctx {
     struct ieg_display *dpy;
     struct ieg_config *config;
-    GLXContext glx;
+    GLXContext glx;         /* made at its first use, in that thread's share list */
+    struct ieg_list *list;
     struct ieg_share *share;
     struct ieg_surface *draw, *read;
     int current;            /* current in some thread */
@@ -165,8 +190,8 @@
 };
 
 /* ---- objects.c ---- */
-struct ieg_share *ieg_share_new(void);
-void ieg_share_unref(struct ieg_display *dpy, struct ieg_share *s);
+struct ieg_share *ieg_share_new(struct ieg_display *dpy);
+void ieg_share_unref(struct ieg_display *dpy, struct ieg_share *s, GLXContext member);
 struct ieg_texture *ieg_tex(struct ieg_ctx *ctx, GLuint name);
 struct ieg_buffer *ieg_buf(struct ieg_ctx *ctx, GLuint name);
 struct ieg_renderbuffer *ieg_rb(struct ieg_ctx *ctx, GLuint name);
@@ -174,6 +199,10 @@
 struct ieg_shader *ieg_shader(struct ieg_ctx *ctx, GLuint name);
 struct ieg_program *ieg_program(struct ieg_ctx *ctx, GLuint name);
 void ieg_texture_free(struct ieg_display *dpy, struct ieg_texture *t);
+void ieg_texture_release(struct ieg_ctx *ctx, struct ieg_texture *t);
+struct ieg_list *ieg_share_list(struct ieg_display *dpy, struct ieg_share *s);
+void ieg_list_flush(struct ieg_list *l);
+void ieg_tex_owned(struct ieg_ctx *ctx, const struct ieg_texture *t);
 
 /* ---- core.c ---- */
 /* Put ctx's GLX context current (on the drawable it last used). */
