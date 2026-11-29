$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread) and 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output).
Also commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).
Also commits 9266e26 to eacdde5 (a VPro graphics memory budget, refused
pbuffers come back as None, one GLX share list per thread, the root
context never current, contexts kept while their share group lives).

--- src/objects.c.orig
+++ src/objects.c
@@ -3,6 +3,7 @@
  */
 #include <stdlib.h>
 #include <string.h>
+#include <pthread.h>
 #include "state.h"
 
 unsigned
@@ -72,17 +73,79 @@
 }
 
 struct ieg_share *
-ieg_share_new(void)
+ieg_share_new(struct ieg_display *dpy)
 {
     struct ieg_share *s = calloc(1, sizeof *s);
 
+    (void)dpy;
     s->refs = 1;
     return s;
 }
 
+/* This thread's share list in group s (state.h says why there is one a thread);
+ * NULL if GLX cannot make its root. */
+struct ieg_list *
+ieg_share_list(struct ieg_display *dpy, struct ieg_share *s)
+{
+    unsigned long me = (unsigned long)pthread_self();
+    struct ieg_list *l;
+
+    for (l = s->lists; l != NULL; l = l->next)
+        if (l->thread == me)
+            return l;
+    l = calloc(1, sizeof *l);
+    l->thread = me;
+    l->root = G.glXCreateContextWithConfigSGIX(dpy->x, dpy->root_config->fb, GLX_RGBA_TYPE_SGIX, NULL, True);
+    if (l->root == NULL) {
+        free(l);
+        return NULL;
+    }
+    l->next = s->lists;
+    s->lists = l;
+    ieg_dbg(1, "share group %p: a share list for thread %#lx", (void *)s, me);
+    return l;
+}
+
+/* Delete what other threads deleted of l's textures; a context of l is current. */
+void
+ieg_list_flush(struct ieg_list *l)
+{
+    if (l->ndead == 0)
+        return;
+    ieg_dbg(2, "share list of thread %#lx: %d textures deleted elsewhere freed", l->thread, l->ndead);
+    G.glDeleteTextures(l->ndead, l->dead);
+    l->ndead = 0;
+}
+
+static void
+list_defer(struct ieg_list *l, GLuint name)
+{
+    if (l->ndead == l->cap) {
+        int cap = l->cap ? 2 * l->cap : 16;
+        GLuint *v = realloc(l->dead, cap * sizeof *v);
+        if (v == NULL)
+            return; /* leaked rather than deleted in the wrong list */
+        l->dead = v;
+        l->cap = cap;
+    }
+    l->dead[l->ndead++] = name;
+}
+
+/* Drawing with a texture of another thread's share list: GL there has no such name. */
+void
+ieg_tex_owned(struct ieg_ctx *ctx, const struct ieg_texture *t)
+{
+    if (t->list != NULL && t->list != ctx->list)
+        ieg_once("tex-list", "a texture made on one thread is drawn with on another; it shows empty");
+}
+
+/* Free t with a context of t's own share list current (the group is going). */
 void
 ieg_texture_free(struct ieg_display *dpy, struct ieg_texture *t)
 {
+    ieg_dbg(2, "tex %u: freed (pbuffer %#lx)", t->gl, t->pb != NULL ? (unsigned long)t->pb->id : 0UL);
+    if (t->defined)
+        ieg_tex_texels -= (long)t->pw * t->ph;
     if (t->gl != 0)
         G.glDeleteTextures(1, &t->gl);
     if (t->fgl != 0)
@@ -92,6 +155,27 @@
     free(t);
 }
 
+/* glDeleteTextures: t's names are deleted now if they are in ctx's share list,
+ * else when a context of their own list is next current (ieg_use). */
+void
+ieg_texture_release(struct ieg_ctx *ctx, struct ieg_texture *t)
+{
+    if (t->list == NULL || t->list == ctx->list) {
+        ieg_texture_free(ctx->dpy, t);
+        return;
+    }
+    ieg_dbg(2, "tex %u: freed later, on thread %#lx", t->gl, t->list->thread);
+    if (t->defined)
+        ieg_tex_texels -= (long)t->pw * t->ph;
+    if (t->gl != 0)
+        list_defer(t->list, t->gl);
+    if (t->fgl != 0)
+        list_defer(t->list, t->fgl);
+    if (t->pb != NULL)
+        ieg_pbuf_put(ctx->dpy, t->pb);
+    free(t);
+}
+
 static void
 table_free(struct ieg_table *t)
 {
@@ -99,17 +183,34 @@
     free(t->free);
 }
 
+/* The group goes when its last context does: each texture is freed with a
+ * context of its own share list current (list->any; the group's contexts are
+ * all kept until now), the roots are never current. member is unused. */
 void
-ieg_share_unref(struct ieg_display *dpy, struct ieg_share *s)
+ieg_share_unref(struct ieg_display *dpy, struct ieg_share *s, GLXContext member)
 {
+    struct ieg_list *l, *next;
     unsigned i;
 
+    (void)member;
     if (--s->refs > 0)
         return;
-    ieg_glx_bind(dpy, dpy->root, dpy->null_pb->id);
-    for (i = 1; i < s->textures.n; i++)
-        if (s->textures.v[i] != NULL)
-            ieg_texture_free(dpy, s->textures.v[i]);
+    for (i = 1; i < s->textures.n; i++) {
+        struct ieg_texture *t = s->textures.v[i];
+        if (t == NULL)
+            continue;
+        /* again each time: freeing a texture's pbuffer binds the work context */
+        if (t->list != NULL && t->list->any != NULL)
+            ieg_glx_bind(dpy, t->list->any, dpy->null_pb->id);
+        else
+            t->gl = t->fgl = 0; /* never in GL */
+        ieg_texture_free(dpy, t);
+    }
+    for (l = s->lists; l != NULL; l = l->next)
+        if (l->ndead > 0 && l->any != NULL) {
+            ieg_glx_bind(dpy, l->any, dpy->null_pb->id);
+            ieg_list_flush(l);
+        }
     for (i = 1; i < s->buffers.n; i++)
         if (s->buffers.v[i] != NULL) {
             free(((struct ieg_buffer *)s->buffers.v[i])->data);
@@ -127,11 +228,29 @@
             extern void ieg_glsl_free(struct ieg_glsl *g);
             ieg_glsl_free(s->glsl.v[i]);
         }
+    /* The objects are gone, so the contexts that made them can go too. On the VPro a
+     * texture outliving the context that created it can panic IRIX: when graphics
+     * memory runs short, the driver evicts textures and faults on one whose creator
+     * was destroyed (a NULL set in its eviction pass, "Bad addr: 0x8"). So a context
+     * whose group lives on is kept, never current, until here. */
+    ieg_glx_bind(dpy, dpy->work, dpy->null_pb->id);
+    for (i = 0; i < (unsigned)s->nretired; i++)
+        G.glXDestroyContext(dpy->x, s->retired[i]);
+    if (s->nretired)
+        ieg_dbg(1, "share group gone: %d kept contexts destroyed", s->nretired);
+    free(s->retired);
+    for (l = s->lists; l != NULL; l = next) {
+        next = l->next;
+        G.glXDestroyContext(dpy->x, l->root);
+        free(l->dead);
+        free(l);
+    }
     table_free(&s->textures);
     table_free(&s->buffers);
     table_free(&s->renderbuffers);
     table_free(&s->glsl);
     free(s);
+    ieg_root_release(dpy);
 }
 
 struct ieg_texture *
