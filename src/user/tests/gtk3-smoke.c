#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <fontconfig/fontconfig.h>
#include "abi/ioctl.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static unsigned draws, clicks;
static GtkWidget *window, *button;
static int passed;
static gboolean draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
 (void)widget; (void)cr; (void)data;
 draws++;
 if(draws==1) puts("GTK3_WINDOW_DRAWN");
 return FALSE;
}
static void clicked(GtkButton *widget, gpointer data)
{
 (void)data;
 clicks++;
 gtk_button_set_label(widget, "GTK signal OK");
}
static gboolean finish(gpointer data)
{
 (void)data;
 gtk_button_clicked(GTK_BUTTON(button));
 GtkAllocation allocation;
 gtk_widget_get_allocation(window, &allocation);
 passed = draws && clicks==1 && gtk_widget_get_mapped(window) &&
  allocation.width>=320 && allocation.height>=180;
 gtk_main_quit();
 return G_SOURCE_REMOVE;
}
static int display_ready(void)
{
 struct sockaddr_un address = {.sun_family=AF_UNIX};
 strcpy(address.sun_path, "/tmp/.X11-unix/X0");
 int fd=socket(AF_UNIX,SOCK_STREAM,0);
 if(fd<0) return 0;
 int rc=connect(fd,(struct sockaddr *)&address,
  offsetof(struct sockaddr_un,sun_path)+strlen(address.sun_path)+1);
 close(fd);
 return rc==0;
}
int main(int argc, char **argv)
{
 int framebuffer=0, status, result=1;
 pid_t server=-1;
 FcConfig *fonts=FcConfigCreate();
 if(!fonts || !FcConfigAppFontAddFile(fonts,(const FcChar8 *)"/usr/share/gtk3-smoke/LiberationSans-Regular.ttf") || !FcConfigSetCurrent(fonts)) return 1;
 setenv("DISPLAY",":0",1);
 setenv("GDK_BACKEND","x11",1);
 if(ioctl(STDOUT_FILENO,OS_TIOCSFB,&framebuffer)<0) goto cleanup;
 server=fork();
 if(server==0) { execl("/usr/bin/X","X",":0",(char *)NULL); _exit(127); }
 if(server<0) goto cleanup;
 unsigned i;
 for(i=0;i<200 && !display_ready();i++) {
  struct timespec delay={0,50000000}; nanosleep(&delay,NULL);
 }
 if(i==200 || !gtk_init_check(&argc,&argv)) goto cleanup;
 window=gtk_window_new(GTK_WINDOW_TOPLEVEL);
 gtk_window_set_title(GTK_WINDOW(window),"OpenSillicon GTK 3");
 gtk_window_set_default_size(GTK_WINDOW(window),360,200);
 GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);
 gtk_container_add(GTK_CONTAINER(window),box);
 GtkWidget *label=gtk_label_new("XFCE 4.20 — Привет");
 gtk_box_pack_start(GTK_BOX(box),label,TRUE,TRUE,8);
 GdkPixbuf *pixbuf=gdk_pixbuf_new(GDK_COLORSPACE_RGB,TRUE,8,32,32);
 gdk_pixbuf_fill(pixbuf,0x3070d0ff);
 GtkWidget *image=gtk_image_new_from_pixbuf(pixbuf);
 g_object_unref(pixbuf);
 gtk_box_pack_start(GTK_BOX(box),image,FALSE,FALSE,0);
 button=gtk_button_new_with_label("GTK signal test");
 g_signal_connect(button,"clicked",G_CALLBACK(clicked),NULL);
 gtk_box_pack_start(GTK_BOX(box),button,FALSE,FALSE,8);
 g_signal_connect(window,"draw",G_CALLBACK(draw),NULL);
 gtk_widget_show_all(window);
 g_timeout_add(2000,finish,NULL);
 gtk_main();
 result=passed ? 0 : 1;
 gtk_widget_destroy(window);
cleanup:
 if(server>0) {
  kill(server,SIGTERM); kill(server,SIGKILL);
  while(waitpid(server,&status,0)<0 && errno==EINTR) {}
 }
 framebuffer=1; ioctl(STDOUT_FILENO,OS_TIOCSFB,&framebuffer);
 FcConfigDestroy(fonts);
 if(!result) puts("GTK3_STATIC_OK");
 else fprintf(stderr,"GTK3_FAIL draws=%u clicks=%u\n",draws,clicks);
 return result;
}
