#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

static gboolean
idle_callback(gpointer data)
{
	(*(int *)data)++;
	return G_SOURCE_REMOVE;
}

int
main(void)
{
	GError *error = NULL;
	GRegex *regex = g_regex_new("^Open(Sillicon)$", 0, 0, &error);
	if (regex == NULL || !g_regex_match(regex, "OpenSillicon", 0, NULL))
		return 1;
	g_regex_unref(regex);
	GObject *object = g_object_new(G_TYPE_OBJECT, NULL);
	g_object_set_data_full(object, "value", g_strdup("XFCE"), g_free);
	if (strcmp(g_object_get_data(object, "value"), "XFCE") != 0)
		return 2;
	g_object_unref(object);
	int invoked = 0;
	g_idle_add(idle_callback, &invoked);
	if (!g_main_context_iteration(NULL, FALSE) || invoked != 1)
		return 3;
	GInputStream *stream = g_memory_input_stream_new_from_data("static GIO", 10, NULL);
	char buffer[16] = {0};
	if (g_input_stream_read(stream, buffer, sizeof(buffer), NULL, &error) != 10 ||
	    strcmp(buffer, "static GIO") != 0)
		return 4;
	g_object_unref(stream);
	puts("GLIB_STATIC_OK");
	return 0;
}
