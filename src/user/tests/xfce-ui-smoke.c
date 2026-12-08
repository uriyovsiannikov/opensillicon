#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <gio/gdesktopappinfo.h>
#include <glib/gstdio.h>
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
static int session_apps_launched, session_preferences_set, pointer_pressed;
static pid_t window_manager=-1, panel_process=-1;
static gboolean finish(gpointer data);
static gchar *thunar_directory;
static enum {
 THUNAR_BROWSE, THUNAR_WAIT_CREATE, THUNAR_CREATED, THUNAR_WAIT_RENAME, THUNAR_RENAMED,
 THUNAR_COPY, THUNAR_WAIT_DELETE, THUNAR_DELETED, THUNAR_DONE
} thunar_phase;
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
 if(with_session && input_ready) {
  if(clicks==1 && !pointer_pressed) puts("XFCE_SESSION_KEY_OK");
  if(clicks==2 && pointer_pressed) {
   puts("XFCE_SESSION_MOUSE_OK");
   g_idle_add(finish,NULL);
  }
 }
}
static gboolean pointer_press(GtkWidget *widget, GdkEventButton *event, gpointer data)
{
 (void)widget; (void)data;
 if(input_ready && event->button==1 && !event->send_event) pointer_pressed=1;
 return FALSE;
}
static int window_has_type(Display *display, Window window_id, const char *type_name)
{
 Atom actual,type=XInternAtom(display,type_name,False);
 int format; unsigned long count,after; unsigned char *value=NULL;
 int found=0;
 if(XGetWindowProperty(display,window_id,XInternAtom(display,"_NET_WM_WINDOW_TYPE",False),
  0,32,False,XA_ATOM,&actual,&format,&count,&after,&value)==Success && format==32 && value) {
  for(unsigned long i=0;i<count;i++) if(((Atom *)value)[i]==type) found=1;
 }
 if(value) XFree(value);
 return found;
}
static int typed_window_mapped(Display *display, const char *type_name)
{
 Atom actual; int format; unsigned long count,after; unsigned char *value=NULL;
 int found=0;
 GdkDisplay *gdk_display=gdk_x11_lookup_xdisplay(display);
 gdk_x11_display_error_trap_push(gdk_display);
 if(XGetWindowProperty(display,DefaultRootWindow(display),XInternAtom(display,"_NET_CLIENT_LIST",False),
  0,1024,False,XA_WINDOW,&actual,&format,&count,&after,&value)==Success && format==32 && value) {
  Window *clients=(Window *)value;
  for(unsigned long i=0;i<count;i++) {
   XWindowAttributes attr;
   if(window_has_type(display,clients[i],type_name) && XGetWindowAttributes(display,clients[i],&attr) &&
      attr.map_state==IsViewable && attr.width>=300 && attr.height>=24) found=1;
  }
 }
 if(value) XFree(value);
 gdk_x11_display_error_trap_pop_ignored(gdk_display);
 return found;
}
static int class_window_mapped(Display *display, const char *name)
{
 Atom actual; int format; unsigned long count,after; unsigned char *value=NULL;
 int found=0;
 GdkDisplay *gdk_display=gdk_x11_lookup_xdisplay(display);
 gdk_x11_display_error_trap_push(gdk_display);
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
 gdk_x11_display_error_trap_pop_ignored(gdk_display);
 return found;
}
static int thunar_bus_ready(void)
{
 GDBusConnection *bus=g_bus_get_sync(G_BUS_TYPE_SESSION,NULL,NULL);
 if(!bus) return 0;
 if(!(g_dbus_connection_get_capabilities(bus)&G_DBUS_CAPABILITY_FLAGS_UNIX_FD_PASSING)) {
  g_object_unref(bus);
  return 0;
 }
 GVariant *reply=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus",
  "/org/freedesktop/DBus","org.freedesktop.DBus","NameHasOwner",
  g_variant_new("(s)","org.xfce.Thunar"),G_VARIANT_TYPE("(b)"),G_DBUS_CALL_FLAGS_NONE,1000,NULL,NULL);
 gboolean owned=FALSE;
 if(reply) { g_variant_get(reply,"(b)",&owned); g_variant_unref(reply); }
 g_object_unref(bus);
 return owned;
}
static int launch_desktop_entry(const char *name, GFile *location)
{
 GDesktopAppInfo *app=g_desktop_app_info_new(name);
 GError *error=NULL;
 GList files={.data=location};
 gboolean launched=app && g_app_info_launch(G_APP_INFO(app),location ? &files : NULL,NULL,&error);
 if(!launched) fprintf(stderr,"XFCE_SESSION_LAUNCH_FAIL %s: %s\n",name,
  error ? error->message : "desktop entry missing");
 g_clear_error(&error);
 g_clear_object(&app);
 return launched;
}
static void thunar_call_done(GObject *object, GAsyncResult *result, gpointer method)
{
 g_autoptr(GError) error=NULL;
 g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(object),result,&error);
 if(!reply) {
  fprintf(stderr,"XFCE_THUNAR_FAIL %s: %s\n",(const char *)method,error->message);
  gtk_main_quit();
 }
}
static int thunar_call(const char *method, GVariant *parameters)
{
 g_autoptr(GVariant) args=g_variant_ref_sink(parameters);
 g_autoptr(GDBusConnection) bus=g_bus_get_sync(G_BUS_TYPE_SESSION,NULL,NULL);
 if(!bus) return 0;
 g_dbus_connection_call(bus,"org.xfce.Thunar","/org/xfce/FileManager","org.xfce.FileManager",
  method,args,NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,30000,NULL,thunar_call_done,(gpointer)method);
 return 1;
}
static int thunar_dialog_active(Display *display)
{
 Atom actual; int format; unsigned long count,after; unsigned char *value=NULL;
 Window active=None;
 if(XGetWindowProperty(display,DefaultRootWindow(display),XInternAtom(display,"_NET_ACTIVE_WINDOW",False),
  0,1,False,XA_WINDOW,&actual,&format,&count,&after,&value)==Success && format==32 && count==1 && value)
  active=*(Window *)value;
 if(value) XFree(value);
 XClassHint hint={0};
 if(!active) return 0;
 GdkDisplay *gdk_display=gdk_x11_lookup_xdisplay(display);
 gdk_x11_display_error_trap_push(gdk_display);
 int thunar=window_has_type(display,active,"_NET_WM_WINDOW_TYPE_DIALOG") &&
  XGetClassHint(display,active,&hint) &&
  (!g_strcmp0(hint.res_class,"Thunar") || !g_strcmp0(hint.res_name,"thunar"));
 gdk_x11_display_error_trap_pop_ignored(gdk_display);
 if(hint.res_name) XFree(hint.res_name);
 if(hint.res_class) XFree(hint.res_class);
 return thunar;
}

/* The file manager performs the operations. Check each result on disk before
 * moving to the next dialog or asking the guest runner for input. */
static int thunar_file_check(Display *display)
{
 if(thunar_phase==THUNAR_DONE) return 1;
 g_autofree gchar *created=g_build_filename(thunar_directory,"created.txt",NULL);
 g_autofree gchar *renamed=g_build_filename(thunar_directory,"renamed.txt",NULL);
 g_autofree gchar *copy=g_build_filename(thunar_directory,"copied.txt",NULL);
 const gchar *display_name=getenv("DISPLAY");
 const gchar *source_paths[]={renamed,NULL}, *target_paths[]={copy,NULL};
 const char content[]="OpenSillicon Thunar copy check";
 switch(thunar_phase) {
 case THUNAR_BROWSE:
  if(!class_window_mapped(display,"Thunar")) return 0;
  if(!thunar_call("CreateFile",g_variant_new("(ssss)",thunar_directory,"text/plain",display_name,""))) return -1;
  thunar_phase=THUNAR_WAIT_CREATE;
  break;
 case THUNAR_WAIT_CREATE:
  if(!thunar_dialog_active(display)) return 0;
  puts("XFCE_THUNAR_CREATE_READY");
  thunar_phase=THUNAR_CREATED;
  break;
 case THUNAR_CREATED:
  if(!g_file_test(created,G_FILE_TEST_IS_REGULAR)) return 0;
  if(!thunar_call("RenameFile",g_variant_new("(sss)",created,display_name,""))) return -1;
  thunar_phase=THUNAR_WAIT_RENAME;
  break;
 case THUNAR_WAIT_RENAME:
  if(!thunar_dialog_active(display)) return 0;
  puts("XFCE_THUNAR_RENAME_READY");
  thunar_phase=THUNAR_RENAMED;
  break;
 case THUNAR_RENAMED:
  if(!g_file_test(renamed,G_FILE_TEST_IS_REGULAR)) return 0;
  if(g_file_test(created,G_FILE_TEST_EXISTS) || !g_file_set_contents(renamed,content,-1,NULL) ||
     !thunar_call("CopyTo",g_variant_new("(s^as^asss)",thunar_directory,source_paths,target_paths,display_name,""))) return -1;
  thunar_phase=THUNAR_COPY;
  break;
 case THUNAR_COPY: {
  g_autofree gchar *contents=NULL;
  if(!g_file_get_contents(copy,&contents,NULL,NULL) || strcmp(contents,content)) return 0;
  if(!thunar_call("UnlinkFiles",g_variant_new("(s^asss)",thunar_directory,target_paths,display_name,""))) return -1;
  thunar_phase=THUNAR_WAIT_DELETE;
  break;
 }
 case THUNAR_WAIT_DELETE:
  if(!thunar_dialog_active(display)) return 0;
  puts("XFCE_THUNAR_DELETE_READY");
  thunar_phase=THUNAR_DELETED;
  break;
 case THUNAR_DELETED:
  if(g_file_test(copy,G_FILE_TEST_EXISTS)) return 0;
  if(!g_file_test(renamed,G_FILE_TEST_IS_REGULAR) ||
     !launch_desktop_entry("xfce-settings-manager.desktop",NULL) ||
     !launch_desktop_entry("xfce-ui-settings.desktop",NULL) ||
     !launch_desktop_entry("xfce-mouse-settings.desktop",NULL) ||
     !launch_desktop_entry("xfce-workspaces-settings.desktop",NULL)) return -1;
  thunar_phase=THUNAR_DONE;
  puts("XFCE_THUNAR_FILES_OK");
  return 1;
 case THUNAR_DONE:
  return 1;
 }
 return 0;
}
static int launch_session_apps(void)
{
 int status=0;
 GtkWidget *message=xfce_message_dialog_new(GTK_WINDOW(window),"XFCE message",
  "dialog-information","Static dialog resources",NULL,"_OK",GTK_RESPONSE_OK,NULL);
 if(!message) return 0;
 gtk_widget_destroy(message);
 puts("XFCE_SESSION_DIALOG_OK");
 if(!g_spawn_command_line_sync("/usr/bin/xfdesktop-render-check",NULL,NULL,&status,NULL) ||
    !g_spawn_check_wait_status(status,NULL)) return 0;
 thunar_directory=g_build_filename(g_get_user_config_dir(),"thunar-files",NULL);
 if(g_mkdir(thunar_directory,0700)<0) return 0;
 g_autoptr(GFile) folder=g_file_new_for_path(thunar_directory);
 return launch_desktop_entry("thunar.desktop",folder);
}
static int set_session_property(const char *channel, const char *name, GVariant *value)
{
 g_autoptr(GVariant) arguments=g_variant_ref_sink(g_variant_new("(ssv)",channel,name,value));
 g_autoptr(GError) error=NULL;
 g_autoptr(GDBusConnection) bus=g_bus_get_sync(G_BUS_TYPE_SESSION,NULL,&error);
 g_autoptr(GVariant) reply=bus ? g_dbus_connection_call_sync(bus,"org.xfce.Xfconf",
  "/org/xfce/Xfconf","org.xfce.Xfconf","SetProperty",arguments,G_VARIANT_TYPE_UNIT,
  G_DBUS_CALL_FLAGS_NONE,5000,NULL,&error) : NULL;
 if(!reply) fprintf(stderr,"XFCE_SESSION_SETTINGS_FAIL %s %s: %s\n",channel,name,error->message);
 return reply!=NULL;
}
static int root_property(Display *display, const char *name, Atom type, unsigned long *result)
{
 Atom actual;
 int format;
 unsigned long count,after;
 unsigned char *value=NULL;
 int found=XGetWindowProperty(display,DefaultRootWindow(display),XInternAtom(display,name,False),
  0,1,False,type,&actual,&format,&count,&after,&value)==Success &&
  actual==type && format==32 && count==1 && value;
 if(found) *result=*(unsigned long *)value;
 if(value) XFree(value);
 return found;
}
static int session_preferences_applied(Display *display)
{
 g_autofree gchar *theme=NULL;
 gint double_click_time=0;
 g_object_get(gtk_settings_get_default(),"gtk-theme-name",&theme,"gtk-double-click-time",&double_click_time,NULL);
 if(g_strcmp0(theme,"Adwaita-dark") || double_click_time!=650) return 0;
 unsigned long workspaces;
 return root_property(display,"_NET_NUMBER_OF_DESKTOPS",XA_CARDINAL,&workspaces) && workspaces==3;
}
static gboolean report_input_ready(gpointer data)
{
 (void)data;
 Display *display=gdk_x11_display_get_xdisplay(gdk_display_get_default());
 Window root=DefaultRootWindow(display), child;
 Window xid=gdk_x11_window_get_xid(gtk_widget_get_window(window));
 int x,y,pointer_x,pointer_y,local_x,local_y;
 unsigned mask;
 GtkAllocation allocation;
 gtk_widget_get_allocation(button,&allocation);
 if(!gtk_widget_translate_coordinates(button,window,allocation.width/2,allocation.height/2,&x,&y) ||
    !XTranslateCoordinates(display,xid,root,x,y,&x,&y,&child) ||
    !XQueryPointer(display,root,&root,&child,&pointer_x,&pointer_y,&local_x,&local_y,&mask)) {
  gtk_main_quit();
  return G_SOURCE_REMOVE;
 }
 XChangePointerControl(display,True,True,1,1,0);
 XSync(display,False);
 input_ready=1;
 printf("XFCE_SESSION_INPUT_READY dx=%d dy=%d\n",x-pointer_x,y-pointer_y);
 fflush(stdout);
 return G_SOURCE_REMOVE;
}
static gboolean check_window_controls(gpointer data)
{
 (void)data;
 static enum { WAIT_FOCUS, SWITCH_AWAY, SWITCH_BACK, MOVE, RESIZE } phase;
 static int initial_x,initial_y,initial_width,initial_height;
 Display *display=gdk_x11_display_get_xdisplay(gdk_display_get_default());
 Window xid=gdk_x11_window_get_xid(gtk_widget_get_window(window)), child;
 XWindowAttributes attributes;
 unsigned long workspace,active;
 int x,y;
 if(!root_property(display,"_NET_CURRENT_DESKTOP",XA_CARDINAL,&workspace) ||
    !XGetWindowAttributes(display,xid,&attributes) ||
    !XTranslateCoordinates(display,xid,DefaultRootWindow(display),0,0,&x,&y,&child))
  return G_SOURCE_CONTINUE;
 switch(phase) {
  case WAIT_FOCUS:
   if(workspace!=0 || attributes.map_state!=IsViewable ||
      !root_property(display,"_NET_ACTIVE_WINDOW",XA_WINDOW,&active) || active!=xid)
    break;
   initial_x=x;
   initial_y=y;
   initial_width=attributes.width;
   initial_height=attributes.height;
   puts("XFCE_WM_CONTROLS_READY");
   phase=SWITCH_AWAY;
   break;
  case SWITCH_AWAY:
   if(workspace==1 && attributes.map_state!=IsViewable) {
    puts("XFCE_WM_WORKSPACE_2_OK");
    phase=SWITCH_BACK;
   }
   break;
  case SWITCH_BACK:
   if(workspace==0 && attributes.map_state==IsViewable &&
      root_property(display,"_NET_ACTIVE_WINDOW",XA_WINDOW,&active) && active==xid) {
    puts("XFCE_WM_WORKSPACE_1_OK");
    phase=MOVE;
   }
   break;
  case MOVE:
   if(x!=initial_x || y!=initial_y) {
    puts("XFCE_WM_MOVE_OK");
    phase=RESIZE;
   }
   break;
  case RESIZE:
   if(attributes.width!=initial_width || attributes.height!=initial_height) {
    puts("XFCE_WM_RESIZE_OK");
    fflush(stdout);
    g_timeout_add(300,report_input_ready,NULL);
    return G_SOURCE_REMOVE;
   }
   break;
 }
 fflush(stdout);
 return G_SOURCE_CONTINUE;
}
static gboolean finish(gpointer data)
{
 (void)data;
 if(!with_wm) gtk_button_clicked(GTK_BUTTON(button));
 GtkAllocation allocation;
 gtk_widget_get_allocation(window, &allocation);
 passed = draws && clicks==(with_session ? 2U : 1U) && gtk_widget_get_mapped(window) &&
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
   int alive=with_session || (panel_process>0 && waitpid(panel_process,&status,WNOHANG)==0);
   int dock=typed_window_mapped(display,"_NET_WM_WINDOW_TYPE_DOCK");
   passed=passed && alive && dock;
   if(with_session) {
    int desktop=typed_window_mapped(display,"_NET_WM_WINDOW_TYPE_DESKTOP");
    int settings=XGetSelectionOwner(display,XInternAtom(display,"_XSETTINGS_S0",False))!=None;
    int thunar=class_window_mapped(display,"Thunar");
    int preferences=class_window_mapped(display,"xfce4-settings-manager");
    passed=passed && desktop && settings && thunar && preferences && pointer_pressed;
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
  if(g_strcmp0(getenv("OPENSILLICON_XFCE_RELOAD"),"1")==0) {
   if(!session_preferences_applied(display)) return G_SOURCE_CONTINUE;
   passed=1;
   gtk_main_quit();
   return G_SOURCE_REMOVE;
  }
  if(!session_apps_launched) {
   session_apps_launched=1;
   if(!launch_session_apps()) { gtk_main_quit(); return G_SOURCE_REMOVE; }
  }
  int files=thunar_file_check(display);
  if(files<0) { gtk_main_quit(); return G_SOURCE_REMOVE; }
  if(!files) return G_SOURCE_CONTINUE;
  if(!class_window_mapped(display,"Thunar") || !class_window_mapped(display,"xfce4-settings-manager") ||
     !class_window_mapped(display,"xfce4-appearance-settings") ||
     !class_window_mapped(display,"xfce4-mouse-settings") ||
     !class_window_mapped(display,"xfwm4-workspace-settings")) return G_SOURCE_CONTINUE;
  if(!session_preferences_set) {
   session_preferences_set=1;
   if(!set_session_property("xsettings","/Net/ThemeName",g_variant_new_string("Adwaita-dark")) ||
      !set_session_property("xsettings","/Net/DoubleClickTime",g_variant_new_int32(650)) ||
      !set_session_property("xfwm4","/general/workspace_count",g_variant_new_int32(3))) {
    gtk_main_quit();
    return G_SOURCE_REMOVE;
   }
  }
  if(!session_preferences_applied(display)) return G_SOURCE_CONTINUE;
  puts("XFCE_SESSION_SETTINGS_APPLIED");
 }
 gtk_widget_grab_focus(button);
 gtk_window_present(GTK_WINDOW(window));
 gdk_display_flush(gdk_display_get_default());
 if(with_session) {
  g_timeout_add(100,check_window_controls,NULL);
  return G_SOURCE_REMOVE;
 }
 input_ready=1;
 if(with_panel && !with_session) {
  panel_process=fork();
  if(panel_process==0) {
   setenv("PANEL_DEBUG","module",1);
   execl("/usr/bin/xfce4-panel","xfce4-panel","--disable-wm-check",(char *)NULL);
   _exit(127);
  }
 }
 puts("XFWM4_INPUT_READY");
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

static int start_session_check(const char *saved_config)
{
 g_autofree gchar *prefix=g_build_filename(g_get_home_dir(),".opensillicon-xfce-check-",NULL);
 g_autofree gchar *config=saved_config ? g_strdup(saved_config) : g_strconcat(prefix,"XXXXXX",NULL);
 if(saved_config) {
  if(!g_str_has_prefix(config,prefix) || strlen(config)!=strlen(prefix)+6 ||
     strchr(config+strlen(prefix),'/')) return 1;
 } else if(!g_mkdtemp(config)) {
  perror("XFCE_SESSION_SETUP_FAIL");
  return 1;
 }
 g_autofree gchar *autostart=g_build_filename(config,"autostart",NULL);
 g_autofree gchar *entry=g_build_filename(autostart,"opensillicon-xfce-check.desktop",NULL);
 g_autofree gchar *result_path=g_build_filename(config,"result",NULL);
 g_autofree gchar *settings=g_build_filename(config,"xfce4/xfconf/xfce-perchannel-xml/xsettings.xml",NULL);
 if(!saved_config && (g_mkdir(autostart,0700)<0 || !g_file_set_contents(entry,
    "[Desktop Entry]\nType=Application\nName=OpenSillicon XFCE check\n"
    "Exec=/usr/bin/xfce-ui-smoke --session-probe\nOnlyShowIn=XFCE;\n",-1,NULL))) return 1;
 if(saved_config && g_unlink(result_path)<0) return 1;
 if(setenv("XDG_CONFIG_HOME",config,1)<0 || setenv("XDG_CACHE_HOME",config,1)<0 ||
    setenv("OPENSILLICON_XFCE_RELOAD",saved_config ? "1" : "0",1)<0 ||
    setenv("PANEL_DEBUG","module",1)<0 || unsetenv("XDG_RUNTIME_DIR")<0)
  return 1;
 printf("XFCE_SESSION_CONFIG %s\n",config);
 fflush(stdout);
 char *const argv[]={"/usr/bin/startx","xfce",NULL};
 pid_t child=fork();
 if(child==0) { execv(argv[0],argv); _exit(127); }
 if(child<0) return 1;
 int status;
 while(waitpid(child,&status,0)<0) if(errno!=EINTR) return 1;
 pid_t remaining=waitpid(-1,NULL,WNOHANG);
 int drained=remaining<0 && errno==ECHILD;
 g_autofree gchar *runtime=NULL, *stored=NULL;
 int x_stopped=!display_ready();
 int runtime_removed=g_file_get_contents(result_path,&runtime,NULL,NULL) &&
  g_str_has_prefix(runtime,"/tmp/xfce-session-") && !g_file_test(runtime,G_FILE_TEST_EXISTS);
 int settings_saved=g_file_get_contents(settings,&stored,NULL,NULL) && strstr(stored,"Adwaita-dark");
 if(!WIFEXITED(status) || WEXITSTATUS(status) || !drained || !x_stopped || !runtime_removed || !settings_saved) {
  fprintf(stderr,"XFCE_SESSION_TEARDOWN_FAIL status=%d drained=%d x_stopped=%d runtime_removed=%d settings_saved=%d\n",
   status,drained,x_stopped,runtime_removed,settings_saved);
  return 1;
 }
 puts("XFCE_SESSION_LOGOUT_OK");
 puts(saved_config ? "XFCE_SESSION_PERSISTENCE_OK" : "XFCE-SESSION_STATIC_OK");
 return 0;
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
 if(argc==2 && !strcmp(argv[1],"--with-session")) return start_session_check(NULL);
 if(argc==3 && !strcmp(argv[1],"--reload-session")) return start_session_check(argv[2]);
 with_session=argc>1 && !strcmp(argv[1],"--session-probe");
 with_panel=with_session || (argc>1 && !strcmp(argv[1],"--with-panel"));
 with_wm=with_panel || (argc>1 && !strcmp(argv[1],"--with-wm"));
 if(with_wm) {
  argc=1; argv[1]=NULL;
  if(!with_session) {
   setenv("FONTCONFIG_FILE","/usr/share/xfwm4-smoke/fonts.conf",1);
   setenv("XDG_CONFIG_DIRS","/usr/etc/xdg",1);
  }
 }
 pid_t server=-1;
 struct passwd *account=getpwuid(getuid());
 const char *home=getenv("HOME"), *user=getenv("USER");
 if(!account || !home || strcmp(home,account->pw_dir) || !user || strcmp(user,account->pw_name)) {
  fprintf(stderr,"XFCE_LOGIN_ENV_FAIL\n"); return 2;
 }
 puts("XFCE_LOGIN_ENV_OK");
 FcConfig *fonts=NULL;
 if(with_session) {
  const char *display=getenv("DISPLAY"), *desktop=getenv("XDG_CURRENT_DESKTOP");
  if((g_strcmp0(display,":0") && g_strcmp0(display,":0.0")) || g_strcmp0(desktop,"XFCE") ||
     !getenv("DBUS_SESSION_BUS_ADDRESS") || !getenv("XDG_RUNTIME_DIR")) {
   fprintf(stderr,"XFCE_SESSION_ENV_FAIL display=%s desktop=%s bus=%d runtime=%d\n",
    display ? display : "",desktop ? desktop : "",getenv("DBUS_SESSION_BUS_ADDRESS")!=NULL,
    getenv("XDG_RUNTIME_DIR")!=NULL);
   return 2;
  }
  goto show_window;
 }
 if(!settings_check() || !ice_lock_check()) { stop_settings_daemon(); return 2; }
 fonts=FcConfigCreate();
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
   execl("/usr/bin/xfwm4","xfwm4","--replace",(char *)NULL);
   _exit(127);
  }
  if(window_manager<0) goto cleanup;
 }
show_window:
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
 if(with_session) g_signal_connect(button,"button-press-event",G_CALLBACK(pointer_press),NULL);
 gtk_box_pack_start(GTK_BOX(box),button,FALSE,FALSE,8);
 g_signal_connect(window,"draw",G_CALLBACK(draw),NULL);
 gtk_widget_show_all(window);
 if(with_wm) g_timeout_add(100,input_ready_check,NULL);
 g_timeout_add(with_session ? 180000 : with_panel ? 25000 : with_wm ? 10000 : 2000,finish,NULL);
 gtk_main();
 result=passed ? 0 : 1;
 gtk_widget_destroy(window);
cleanup:
 if(with_session) {
  g_free(thunar_directory);
  g_autofree gchar *path=g_build_filename(g_get_user_config_dir(),"result",NULL);
  if(!result && !g_file_set_contents(path,getenv("XDG_RUNTIME_DIR"),-1,NULL)) result=1;
  if(!g_spawn_command_line_sync("/usr/bin/xfce4-session-logout --logout --fast",NULL,NULL,&status,NULL) ||
     !g_spawn_check_wait_status(status,NULL)) {
   g_unlink(path);
   result=1;
  }
  return result;
 }
 if(panel_process>0) {
  kill(panel_process,SIGTERM); kill(panel_process,SIGKILL);
  while(waitpid(panel_process,&status,0)<0 && errno==EINTR) {}
 }
 if(window_manager>0) {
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
 if(!result) puts(with_panel ? "XFCE4-PANEL_STATIC_OK" : with_wm ? "XFWM4_STATIC_OK" : "XFCE-UI_STATIC_OK");
 else fprintf(stderr,"XFCE_UI_FAIL draws=%u clicks=%u\n",draws,clicks);
 return result;
}
