$NetBSD$

From the author's repository, commits 1287c30 (release the root GL context after
each use, on every thread) and 861467a (window-capable GLX configs first, whole
frames after a create or resize, more debug output).
Also commit b319873 (viewport and scissor follow a context onto another drawable,
more debug output, IRIX_EGL_DUMP).

--- src/objects.c.orig
+++ src/objects.c
@@ -83,6 +83,7 @@
 void
 ieg_texture_free(struct ieg_display *dpy, struct ieg_texture *t)
 {
+    ieg_dbg(2, "tex %u: freed (pbuffer %#lx)", t->gl, t->pb != NULL ? (unsigned long)t->pb->id : 0UL);
     if (t->gl != 0)
         G.glDeleteTextures(1, &t->gl);
     if (t->fgl != 0)
@@ -132,6 +133,7 @@
     table_free(&s->renderbuffers);
     table_free(&s->glsl);
     free(s);
+    ieg_root_release(dpy);
 }
 
 struct ieg_texture *
