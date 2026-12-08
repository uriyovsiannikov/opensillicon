#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/ICE/ICEutil.h>
#include <libxfce4ui/libxfce4ui.h>
#include <libxfce4util/libxfce4util.h>
#include <xfconf/xfconf.h>
#include <fontconfig/fontconfig.h>
#include "abi/ioctl.h"
#include <errno.h>
#include <signal.h>
#include <pwd.h>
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
static int passed, with_wm, with_panel, with_session, input_ready;
static pid_t window_manager=-1, panel_process=-1, thunar_process=-1, preferences_process=-1;
static gboolean draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
 (void)widget; (void)cr; (void)data;
 draws++;
 if(draws==1) puts("XFCE-UI_WINDOW_DRAWN");
 return FALSE;
}
static void clicked(GtkButton *widget, gpointer data)
{
 (void)data;
 clicks++;
 gtk_button_set_label(widget, "GTK signal OK");
}
static int typed_window_mapped(Display *display, const char *type_name)
{
 Atom actual; int format; unsigned long count,after; unsigned char *value=NULL;
 int found=0;
 if(XGetWindowProperty(display,DefaultRootWindow(display),XInternAtom(display,"_NET_CLIENT_LIST",False),
  0,1024,False,XA_WINDOW,&actual,&format,&count,&after,&value)==Success && format==32 && value) {
  Window *clients=(Window *)value;
  for(unsigned long i=0;i<count;i++) {
   unsigned char *types=NULL; unsigned long n,left; int f; Atom a;
   if(XGetWindowProperty(display,clients[i],XInternAtom(display,"_NET_WM_WINDOW_TYPE",False),
    0,32,False,XA_ATOM,&a,&f,&n,&left,&types)==Success && f==32 && types) {
    for(unsigned long j=0;j<n;j++) if(((Atom *)types)[j]==XInternAtom(display,type_name,False)) {
     XWindowAttributes attr;
     if(XGetWindowAttributes(display,clients[i],&attr) && attr.map_state==IsViewable && attr.width>=300 && attr.height>=24) found=1;
    }
   }
   if(types) XFree(types);
  }
 }
 if(value) XFree(value);
 return found;
}
static int class_window_mapped(Display *display, const char *name)
{
 Atom actual; int format; unsigned long count,after; unsigned char *value=NULL;
 int found=0;
 if(XGetWindowProperty(display,DefaultRootWindow(display),XInternAtom(display,"_NET_CLIENT_LIST",False),
  0,1024,False,XA_WINDOW,&actual,&format,&count,&after,&value)==Success && format==32 && value) {
  Window *clients=(Window *)value;
  static unsigned long previous_count=(unsigned long)-1;
  int report=with_session && previous_count!=count;
  previous_count=count;
  for(unsigned long i=0;i<count;i++) {
   XClassHint hint={0};
   if(XGetClassHint(display,clients[i],&hint)) {
    if(report) fprintf(stderr,"XFCE_SESSION_CLASS name=%s class=%s\n",hint.res_name ? hint.res_name : "",hint.res_class ? hint.res_class : "");
    if((hint.res_name && !strcmp(hint.res_name,name)) || (hint.res_class && !strcmp(hint.res_class,name))) {
     XWindowAttributes attr;
     if(XGetWindowAttributes(display,clients[i],&attr) && attr.map_state==IsViewable) found=1;
    }
    if(hint.res_name) XFree(hint.res_name);
    if(hint.res_class) XFree(hint.res_class);
   }
  }
 }
 if(value) XFree(value);
 return found;
}
static int thunar_bus_ready(void)
{
 GDBusConnection *bus=g_bus_get_sync(G_BUS_TYPE_SESSION,NULL,NULL);
 if(!bus) return 0;
 GVariant *reply=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus",
  "/org/freedesktop/DBus","org.freedesktop.DBus","NameHasOwner",
  g_variant_new("(s)","org.xfce.Thunar"),G_VARIANT_TYPE("(b)"),G_DBUS_CALL_FLAGS_NONE,1000,NULL,NULL);
 gboolean owned=FALSE;
 if(reply) { g_variant_get(reply,"(b)",&owned); g_variant_unref(reply); }
 g_object_unref(bus);
 return owned;
}
static gboolean finish(gpointer data)
{
 (void)data;
 if(!with_wm) gtk_button_clicked(GTK_BUTTON(button));
 GtkAllocation allocation;
 gtk_widget_get_allocation(window, &allocation);
 passed = draws && clicks==1 && gtk_widget_get_mapped(window) &&
  allocation.width>=320 && allocation.height>=180;
 if(with_wm) {
  Display *display=gdk_x11_display_get_xdisplay(gdk_display_get_default());
  Window root,parent,*children=NULL; unsigned count=0;
  Window xid=gdk_x11_window_get_xid(gtk_widget_get_window(window));
  int framed=XQueryTree(display,xid,&root,&parent,&children,&count) && parent!=root;
  if(children) XFree(children);
  passed=passed && input_ready && framed;
  if(!framed) fprintf(stderr,"XFWM4_FRAME_FAIL\n");
  if(with_panel) {
   int status=0;
   int alive=with_session ? window_manager>0 && waitpid(window_manager,&status,WNOHANG)==0 : panel_process>0 && waitpid(panel_process,&status,WNOHANG)==0;
   int dock=typed_window_mapped(display,"_NET_WM_WINDOW_TYPE_DOCK");
   passed=passed && alive && dock;
   if(with_session) {
    int desktop=typed_window_mapped(display,"_NET_WM_WINDOW_TYPE_DESKTOP");
    int settings=XGetSelectionOwner(display,XInternAtom(display,"_XSETTINGS_S0",False))!=None;
    int thunar=class_window_mapped(display,"Thunar");
    int preferences=class_window_mapped(display,"xfce4-settings-manager");
    passed=passed && desktop && settings && thunar && preferences;
    fprintf(stderr,"XFCE_SESSION_WINDOWS thunar=%d preferences=%d\n",thunar,preferences);
    fprintf(stderr,"XFCE_SESSION_COMPONENTS desktop=%d settings=%d dock=%d\n",desktop,settings,dock);
   }
   if(!alive || !dock) fprintf(stderr,"XFCE_PANEL_FAIL alive=%d dock=%d status=%d\n",alive,dock,status);
  }
 }
 gtk_main_quit();
 return G_SOURCE_REMOVE;
}
static gboolean input_ready_check(gpointer data)
{
 (void)data;
 int status=0;
 if(window_manager>0 && waitpid(window_manager,&status,WNOHANG)==window_manager) {
  fprintf(stderr,"XFWM4_EARLY_EXIT status=%d signal=%d\n",status,WIFSIGNALED(status) ? WTERMSIG(status) : 0);
  window_manager=-1; gtk_main_quit(); return G_SOURCE_REMOVE;
 }
 Display *display=gdk_x11_display_get_xdisplay(gdk_display_get_default());
 Atom actual; int format; unsigned long count,after; unsigned char *value=NULL;
 int rc=XGetWindowProperty(display,DefaultRootWindow(display),
  XInternAtom(display,"_NET_SUPPORTING_WM_CHECK",False),0,1,False,XA_WINDOW,
  &actual,&format,&count,&after,&value);
 int managed=rc==Success && format==32 && count==1 && value && *(Window *)value;
 if(value) XFree(value);
 if(!managed) return G_SOURCE_CONTINUE;
 if(with_session && (!typed_window_mapped(display,"_NET_WM_WINDOW_TYPE_DESKTOP") ||
    !typed_window_mapped(display,"_NET_WM_WINDOW_TYPE_DOCK") ||
    XGetSelectionOwner(display,XInternAtom(display,"_XSETTINGS_S0",False))==None)) return G_SOURCE_CONTINUE;
 if(with_session) {
  if(!thunar_bus_ready()) return G_SOURCE_CONTINUE;
  if(thunar_process<0) {
   pid_t renderer=fork(); int status=0;
   if(renderer==0) { execl("/usr/bin/xfdesktop-render-check","xfdesktop-render-check",(char *)NULL); _exit(127); }
   if(renderer<0) { gtk_main_quit(); return G_SOURCE_REMOVE; }
   while(waitpid(renderer,&status,0)<0 && errno==EINTR) {}
   if(!WIFEXITED(status) || WEXITSTATUS(status)) { fprintf(stderr,"XFDESKTOP_RENDER_CHILD_FAIL status=%d\n",status); gtk_main_quit(); return G_SOURCE_REMOVE; }
   thunar_process=fork();
   if(thunar_process==0) { execl("/usr/bin/Thunar","Thunar","/",(char *)NULL); _exit(127); }
   preferences_process=fork();
   if(preferences_process==0) { execl("/usr/bin/xfce4-settings-manager","xfce4-settings-manager",(char *)NULL); _exit(127); }
  }
  if(!class_window_mapped(display,"Thunar") || !class_window_mapped(display,"xfce4-settings-manager")) return G_SOURCE_CONTINUE;
 }
 gtk_widget_grab_focus(button);
 gtk_window_present(GTK_WINDOW(window));
 gdk_display_flush(gdk_display_get_default());
 input_ready=1;
 if(with_panel && !with_session) {
  panel_process=fork();
  if(panel_process==0) {
   setenv("PANEL_DEBUG","module",1);
   execl("/usr/bin/xfce4-panel","xfce4-panel","--disable-wm-check",(char *)NULL);
   _exit(127);
  }
 }
 puts(with_session ? "XFCE_SESSION_INPUT_READY" : "XFWM4_INPUT_READY");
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
#define CORE_CHECK(x) do { if(!(x)) { fprintf(stderr,"XFCE_CORE_FAIL line %d errno=%d\n",__LINE__,errno); return 0; } } while(0)
static pid_t settings_daemon=-1;
static void stop_settings_daemon(void)
{
 if(settings_daemon>0) {
  int status;
  kill(settings_daemon,SIGTERM);
  while(waitpid(settings_daemon,&status,0)<0 && errno==EINTR) {}
  settings_daemon=-1;
 }
}
static int start_settings_daemon(GDBusConnection *bus)
{
 settings_daemon=fork();
 if(settings_daemon==0) {
  execl("/usr/lib/xfce4/xfconf/xfconfd","xfconfd",(char *)NULL);
  perror("xfce smoke exec"); _exit(127);
 }
 if(settings_daemon<0) return 0;
 for(unsigned i=0;i<100;i++) {
  GError *error=NULL;
  GVariant *reply=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus",
   "/org/freedesktop/DBus","org.freedesktop.DBus","NameHasOwner",
   g_variant_new("(s)","org.xfce.Xfconf"),G_VARIANT_TYPE("(b)"),
   G_DBUS_CALL_FLAGS_NONE,1000,NULL,&error);
  gboolean owned=FALSE;
  if(reply) { g_variant_get(reply,"(b)",&owned); g_variant_unref(reply); }
  g_clear_error(&error);
  if(owned) return 1;
  g_usleep(50000);
 }
 return 0;
}
static int settings_check(void)
{
 CORE_CHECK(libxfce4util_major_version==4 && libxfce4util_minor_version==20);
 XfceRc *rc=xfce_rc_simple_open("/tmp/xfce-ui-smoke.rc",FALSE);
 CORE_CHECK(rc);
 xfce_rc_set_group(rc,"Desktop");
 xfce_rc_write_entry(rc,"Name","XFCE 4.20");
 xfce_rc_write_int_entry(rc,"Workspaces",4);
 xfce_rc_flush(rc); xfce_rc_close(rc);
 rc=xfce_rc_simple_open("/tmp/xfce-ui-smoke.rc",TRUE);
 CORE_CHECK(rc);
 xfce_rc_set_group(rc,"Desktop");
 int rc_ok=!strcmp(xfce_rc_read_entry(rc,"Name",""),"XFCE 4.20") &&
  xfce_rc_read_int_entry(rc,"Workspaces",0)==4;
 xfce_rc_close(rc);
 CORE_CHECK(rc_ok);
 puts("XFCE_RC_OK");
 GError *error=NULL;
 /* No GLib worker exists at this first fork; the child execs immediately. */
 settings_daemon=fork();
 if(settings_daemon==0) {
  execl("/usr/lib/xfce4/xfconf/xfconfd","xfconfd",(char *)NULL);
  perror("xfce smoke exec"); _exit(127);
 }
 if(settings_daemon<0) return 0;
 GDBusConnection *bus=g_bus_get_sync(G_BUS_TYPE_SESSION,NULL,&error);
 if(!bus) { fprintf(stderr,"XFCE_BUS_FAIL: %s\n",error->message); return 0; }
 g_dbus_connection_set_exit_on_close(bus,FALSE);
 /* The server process is already started; wait for its name. */
 int ready=0;
 for(unsigned i=0;i<100;i++) {
  GVariant *reply=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus",
   "/org/freedesktop/DBus","org.freedesktop.DBus","NameHasOwner",
   g_variant_new("(s)","org.xfce.Xfconf"),G_VARIANT_TYPE("(b)"),
   G_DBUS_CALL_FLAGS_NONE,1000,NULL,&error);
  gboolean owned=FALSE;
  if(reply) { g_variant_get(reply,"(b)",&owned); g_variant_unref(reply); }
  g_clear_error(&error);
  if(owned) { ready=1; break; }
  g_usleep(50000);
 }
 CORE_CHECK(ready);
 if(!xfconf_init(&error)) { fprintf(stderr,"XFCONF_INIT_FAIL: %s\n",error->message); return 0; }
 puts("XFCONF_DAEMON_READY");
 XfconfChannel *channel=xfconf_channel_new("opensillicon-static-smoke");
 CORE_CHECK(xfconf_channel_set_string(channel,"/desktop/message","XFCE native persistence"));
 GVariant *confirmed=g_dbus_connection_call_sync(bus,"org.xfce.Xfconf",
  "/org/xfce/Xfconf","org.xfce.Xfconf","GetProperty",
  g_variant_new("(ss)","opensillicon-static-smoke","/desktop/message"),
  G_VARIANT_TYPE("(v)"),G_DBUS_CALL_FLAGS_NONE,5000,NULL,&error);
 if(!confirmed) { fprintf(stderr,"XFCONF_CONFIRM_FAIL: %s\n",error->message); return 0; }
 puts("XFCONF_SET_OK");
 g_variant_unref(confirmed);
 /* xfconfd batches disk writes. Observe its actual XML commit before restart. */
 gchar *saved=g_build_filename(g_get_user_config_dir(),"xfce4","xfconf",
  "xfce-perchannel-xml","opensillicon-static-smoke.xml",NULL);
 int saved_ok=0;
 for(unsigned attempt=0;attempt<220;attempt++) {
  gchar *xml=NULL;
  if(g_file_get_contents(saved,&xml,NULL,NULL) && strstr(xml,"XFCE native persistence")) saved_ok=1;
  g_free(xml);
  if(saved_ok) break;
  while(g_main_context_iteration(NULL,FALSE)) {}
  g_usleep(50000);
 }
 if(!saved_ok) fprintf(stderr,"XFCONF_SAVE_FAIL: path=%s errno=%d\n",saved,errno);
 g_free(saved);
 CORE_CHECK(saved_ok);
 g_object_unref(channel); xfconf_shutdown();
 stop_settings_daemon();
 CORE_CHECK(start_settings_daemon(bus));
 CORE_CHECK(xfconf_init(&error));
 channel=xfconf_channel_new("opensillicon-static-smoke");
 gchar *value=xfconf_channel_get_string(channel,"/desktop/message",NULL);
 int ok=value && !strcmp(value,"XFCE native persistence");
 if(!ok) fprintf(stderr,"XFCONF_RELOAD_FAIL: value=%s config=%s\n",value ? value : "(null)",g_get_user_config_dir());
 g_free(value); g_object_unref(channel); xfconf_shutdown();
 g_object_unref(bus);
 if(ok) puts("XFCONF_PERSISTENCE_OK");
 return ok;
}

static int ice_lock_child(const char *mode)
{
 pid_t child=fork(); int status=0;
 if(child==0) { execl("/usr/bin/xfce-ui-smoke","xfce-ui-smoke",mode,(char *)NULL); _exit(127); }
 if(child<0) return 0;
 while(waitpid(child,&status,0)<0) if(errno!=EINTR) return 0;
 return WIFEXITED(status) && WEXITSTATUS(status)==0;
}
static int ice_lock_check(void)
{
 const char *path="/tmp/opensillicon-ice-auth";
 CORE_CHECK(IceLockAuthFile(path,1,0,0)==IceAuthLockSuccess);
 CORE_CHECK(ice_lock_child("--ice-lock-held"));
 IceUnlockAuthFile(path);
 CORE_CHECK(ice_lock_child("--ice-lock-free"));
 CORE_CHECK(ice_lock_child("--ice-lock-crash"));
 CORE_CHECK(IceLockAuthFile(path,1,0,0)==IceAuthLockSuccess);
 IceUnlockAuthFile(path);
 puts("ICE_AUTH_LOCK_OK");
 return 1;
}

int main(int argc, char **argv)
{
 if(argc==2 && !strncmp(argv[1],"--ice-lock-",11)) {
  const char *path="/tmp/opensillicon-ice-auth";
  int result=IceLockAuthFile(path,1,0,0);
  if(!strcmp(argv[1],"--ice-lock-held")) return result==IceAuthLockTimeout ? 0 : 1;
  if(result!=IceAuthLockSuccess) return 2;
  if(!strcmp(argv[1],"--ice-lock-free")) IceUnlockAuthFile(path);
  return 0;
 }
 int framebuffer=0, status, result=1;
 with_session=argc>1 && !strcmp(argv[1],"--with-session");
 with_panel=with_session || (argc>1 && !strcmp(argv[1],"--with-panel"));
 with_wm=with_panel || (argc>1 && !strcmp(argv[1],"--with-wm"));
 if(with_wm) {
  argc=1; argv[1]=NULL;
  setenv("FONTCONFIG_FILE","/usr/share/xfwm4-smoke/fonts.conf",1);
  setenv("XDG_CONFIG_DIRS","/usr/etc/xdg",1);
 }
 pid_t server=-1;
 struct passwd *account=getpwuid(getuid());
 const char *home=getenv("HOME"), *user=getenv("USER");
 if(!account || !home || strcmp(home,account->pw_dir) || !user || strcmp(user,account->pw_name)) {
  fprintf(stderr,"XFCE_LOGIN_ENV_FAIL\n"); return 2;
 }
 puts("XFCE_LOGIN_ENV_OK");
 if(!settings_check() || !ice_lock_check()) { stop_settings_daemon(); return 2; }
 FcConfig *fonts=FcConfigCreate();
 if(!fonts || !FcConfigAppFontAddFile(fonts,(const FcChar8 *)"/usr/share/xfce-ui-smoke/LiberationSans-Regular.ttf") || !FcConfigSetCurrent(fonts)) return 1;
 setenv("DISPLAY",":0",1);
 setenv("GDK_BACKEND","x11",1);
 if(ioctl(STDOUT_FILENO,OS_TIOCSFB,&framebuffer)<0) goto cleanup;
 server=fork();
 if(server==0) { execl("/usr/bin/X","X",":0",(char *)NULL); perror("xfce smoke exec"); _exit(127); }
 if(server<0) goto cleanup;
 unsigned i;
 for(i=0;i<200 && !display_ready();i++) {
  struct timespec delay={0,50000000}; nanosleep(&delay,NULL);
 }
 if(i==200) goto cleanup;
 if(with_wm) {
  window_manager=fork();
  if(window_manager==0) {
   if(with_session) {
    setpgid(0,0);
    setenv("PANEL_DEBUG","module",1);
    setenv("XFSM_VERBOSE","1",1);
    execl("/usr/bin/xfce4-session","xfce4-session",(char *)NULL);
   } else execl("/usr/bin/xfwm4","xfwm4","--replace",(char *)NULL);
   _exit(127);
  }
  if(window_manager<0) goto cleanup;
 }
 if(!gtk_init_check(&argc,&argv)) goto cleanup;
 window=xfce_titled_dialog_new();
 xfce_titled_dialog_set_subtitle(XFCE_TITLED_DIALOG(window),"Native settings and GTK verified");
 gtk_window_set_title(GTK_WINDOW(window),"XFCE 4.20 on OpenSillicon");
 gtk_window_set_default_size(GTK_WINDOW(window),360,200);
 GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);
 gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(window))),box,TRUE,TRUE,0);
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
 if(with_wm) g_timeout_add(100,input_ready_check,NULL);
 g_timeout_add(with_session ? 60000 : with_panel ? 25000 : with_wm ? 10000 : 2000,finish,NULL);
 gtk_main();
 result=passed ? 0 : 1;
 gtk_widget_destroy(window);
cleanup:
 if(thunar_process>0) { kill(thunar_process,SIGTERM); while(waitpid(thunar_process,&status,0)<0 && errno==EINTR) {} }
 if(preferences_process>0) { kill(preferences_process,SIGTERM); kill(preferences_process,SIGKILL); while(waitpid(preferences_process,&status,0)<0 && errno==EINTR) {} }
 if(panel_process>0) {
  kill(panel_process,SIGTERM); kill(panel_process,SIGKILL);
  while(waitpid(panel_process,&status,0)<0 && errno==EINTR) {}
 }
 if(window_manager>0) {
  if(with_session) { kill(-window_manager,SIGTERM); kill(-window_manager,SIGKILL); }
  kill(window_manager,SIGTERM); kill(window_manager,SIGKILL);
  while(waitpid(window_manager,&status,0)<0 && errno==EINTR) {}
 }
 if(server>0) {
  kill(server,SIGTERM); kill(server,SIGKILL);
  while(waitpid(server,&status,0)<0 && errno==EINTR) {}
 }
 framebuffer=1; ioctl(STDOUT_FILENO,OS_TIOCSFB,&framebuffer);
 FcConfigDestroy(fonts);
 stop_settings_daemon();
 if(!result) puts(with_session ? "XFCE-SESSION_STATIC_OK" : with_panel ? "XFCE4-PANEL_STATIC_OK" : with_wm ? "XFWM4_STATIC_OK" : "XFCE-UI_STATIC_OK");
 else fprintf(stderr,"XFCE_UI_FAIL draws=%u clicks=%u\n",draws,clicks);
 return result;
}
