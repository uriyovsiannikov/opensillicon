#include <dbus/dbus.h>
#include <gio/gio.h>
#include "abi/unix_socket.h"
#include <unistd.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
int main(void)
{
 DBusError error;
 dbus_error_init(&error);
 if (!dbus_threads_init_default()) { fprintf(stderr, "DBUS_THREADS_FAIL errno=%d\n", errno); return 1; }
 DBusConnection *connection = dbus_bus_get_private(DBUS_BUS_SESSION, &error);
 if (!connection) { fprintf(stderr, "DBUS_CONNECT_FAIL: %s\n", error.message); return 2; }
 dbus_connection_set_exit_on_disconnect(connection, FALSE);
 const char *name = dbus_bus_get_unique_name(connection);
 if (!name || name[0]!=':') return 3;
 int requested = dbus_bus_request_name(connection, "org.opensillicon.StaticSmoke", 0, &error);
 if (requested!=DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) return 4;
 DBusMessage *call = dbus_message_new_method_call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ListNames");
 DBusMessage *reply = dbus_connection_send_with_reply_and_block(connection, call, 5000, &error);
 if (!reply) { fprintf(stderr, "DBUS_CALL_FAIL: %s\n", error.message); return 5; }
 char **names = NULL;
 int count = 0, found = 0;
 if (!dbus_message_get_args(reply, &error, DBUS_TYPE_ARRAY, DBUS_TYPE_STRING, &names, &count, DBUS_TYPE_INVALID)) return 6;
 for (int i=0; i<count; i++) if (!strcmp(names[i], "org.opensillicon.StaticSmoke")) found=1;
 dbus_free_string_array(names);
 dbus_message_unref(reply); dbus_message_unref(call);
 if (!found || dbus_bus_release_name(connection, "org.opensillicon.StaticSmoke", &error)!=DBUS_RELEASE_NAME_REPLY_RELEASED) return 7;
 dbus_connection_close(connection);
 dbus_connection_unref(connection);
 dbus_shutdown();
 GError *gio_error=NULL;
 GCredentials *local=g_credentials_new();
 if(g_credentials_get_unix_user(local,NULL)!=geteuid() || g_credentials_get_unix_pid(local,NULL)!=getpid()) return 11;
 struct os_unix_ucred invalid={.pid=0,.uid=(unsigned)-1,.gid=(unsigned)-1};
 g_credentials_set_native(local,G_CREDENTIALS_TYPE_OPENSILLICON_UCRED,&invalid);
 if(g_credentials_get_unix_user(local,&gio_error)!=(uid_t)-1 ||
    !g_error_matches(gio_error,G_IO_ERROR,G_IO_ERROR_INVALID_DATA)) return 12;
 g_clear_error(&gio_error); g_object_unref(local);
 GDBusConnection *gio_bus=g_bus_get_sync(G_BUS_TYPE_SESSION,NULL,&gio_error);
 if(!gio_bus) { fprintf(stderr,"GDBUS_CONNECT_FAIL: %s\n",gio_error->message); return 8; }
 g_dbus_connection_set_exit_on_close(gio_bus,FALSE);
 GIOStream *stream=g_dbus_connection_get_stream(gio_bus);
 if(!G_IS_SOCKET_CONNECTION(stream)) return 13;
 GCredentials *peer=g_socket_get_credentials(g_socket_connection_get_socket(G_SOCKET_CONNECTION(stream)),&gio_error);
 if(!peer || g_credentials_get_unix_user(peer,NULL)!=geteuid()) return 13;
 struct os_unix_ucred *native_peer=g_credentials_get_native(peer,G_CREDENTIALS_TYPE_OPENSILLICON_UCRED);
 if(!native_peer || native_peer->pid<=0 || native_peer->pid==getpid() || native_peer->uid!=geteuid()) return 14;
 g_object_unref(peer);
 GVariant *gio_reply=g_dbus_connection_call_sync(gio_bus,"org.freedesktop.DBus",
  "/org/freedesktop/DBus","org.freedesktop.DBus","ListNames",NULL,
  G_VARIANT_TYPE("(as)"),G_DBUS_CALL_FLAGS_NONE,5000,NULL,&gio_error);
 if(!gio_reply) { fprintf(stderr,"GDBUS_CALL_FAIL: %s\n",gio_error->message); return 9; }
 gchar **gio_names=NULL;
 g_variant_get(gio_reply,"(^as)",&gio_names);
 int gio_found=0;
 for(gchar **n=gio_names;*n;n++) if(!strcmp(*n,"org.freedesktop.DBus")) gio_found=1;
 g_strfreev(gio_names); g_variant_unref(gio_reply);
 if(!gio_found || !g_dbus_connection_close_sync(gio_bus,NULL,&gio_error)) return 10;
 g_object_unref(gio_bus);
 puts("GDBUS_STATIC_OK");
 puts("DBUS_STATIC_OK");
 return 0;
}
