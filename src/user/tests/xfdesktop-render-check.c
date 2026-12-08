#include <gdk/gdk.h>
#include <gio/gio.h>
#include <stdio.h>
#include "xfdesktop-backdrop-renderer.h"

struct result { GMainLoop *loop; unsigned calls; int failed,timed_out; guint finish; gboolean expect_error; };
static gboolean finish(gpointer data)
{
 struct result *r=data; r->finish=0; g_main_loop_quit(r->loop); return G_SOURCE_REMOVE;
}
static gboolean timeout(gpointer data)
{
 struct result *r=data; r->timed_out=1; g_main_loop_quit(r->loop); return G_SOURCE_REMOVE;
}
static void rendered(cairo_surface_t *surface,gint width,gint height,GError *error,gpointer data)
{
 struct result *r=data;
 r->calls++;
 if(!surface || width!=96 || height!=64 || (error!=NULL)!=r->expect_error) r->failed=1;
 if(surface) cairo_surface_destroy(surface);
 if(r->calls==1) r->finish=g_timeout_add(100,finish,r);
 else { r->failed=1; g_main_loop_quit(r->loop); }
}
static int render_case(const char *path,XfceBackdropImageStyle style,gboolean expect_error)
{
 struct result r={.loop=g_main_loop_new(NULL,FALSE),.expect_error=expect_error};
 GFile *file=path ? g_file_new_for_path(path) : NULL;
 GCancellable *cancel=g_cancellable_new(); GdkRGBA color={0.1,0.2,0.3,1};
 guint deadline=g_timeout_add(3000,timeout,&r);
 xfdesktop_backdrop_render(cancel,XFCE_BACKDROP_COLOR_SOLID,&color,&color,style,file,96,64,rendered,&r);
 g_main_loop_run(r.loop);
 if(!r.timed_out) g_source_remove(deadline);
 if(r.finish) g_source_remove(r.finish);
 if(file) g_object_unref(file);
 g_object_unref(cancel); g_main_loop_unref(r.loop);
 if(r.calls!=1 || r.failed || r.timed_out) {
  fprintf(stderr,"XFDESKTOP_RENDER_FAIL path=%s calls=%u failed=%d timeout=%d\n",path ? path : "(none)",r.calls,r.failed,r.timed_out);
  return 0;
 }
 return 1;
}
int main(int argc,char **argv)
{
 if(!gdk_init_check(&argc,&argv)) return 1;
 if(!g_file_set_contents("/tmp/xfdesktop-broken.png","\211PNG\r\n\032\n",8,NULL)) return 2;
 if(!render_case("/usr/share/backgrounds/xfce/xfce-blue.jpg",XFCE_BACKDROP_IMAGE_ZOOMED,FALSE) ||
    !render_case("/tmp/xfdesktop-broken.png",XFCE_BACKDROP_IMAGE_ZOOMED,TRUE) ||
    !render_case("/tmp/xfdesktop-no-such-image",XFCE_BACKDROP_IMAGE_ZOOMED,TRUE) ||
    !render_case(NULL,XFCE_BACKDROP_IMAGE_NONE,FALSE)) return 3;
 puts("XFDESKTOP_RENDER_OK");
 return 0;
}
