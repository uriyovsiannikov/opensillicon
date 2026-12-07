#include <pango/pangocairo.h>
#include <fontconfig/fontconfig.h>
#include <stdint.h>
#include <stdio.h>

int
main(void)
{
	FcConfig *config = FcConfigCreate();
	if (config == NULL || !FcConfigAppFontAddFile(config, (const FcChar8 *)
	    "/usr/share/pango-smoke/LiberationSans-Regular.ttf") || !FcConfigSetCurrent(config))
		return 1;
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 256, 64);
	cairo_t *cr = cairo_create(surface);
	cairo_set_source_rgb(cr, 0, 0, 0);
	cairo_paint(cr);
	/* Keep normal Fontconfig initialization, including its worker thread.
	 * This gate must not pass until native pthread creation really works. */
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *font = pango_font_description_from_string("Liberation Sans 16");
	pango_layout_set_font_description(layout, font);
	pango_layout_set_text(layout, "XFCE 4.20 — Привет", -1);
	int width, height;
	pango_layout_get_pixel_size(layout, &width, &height);
	if (width <= 0 || height <= 0)
		return 2;
	cairo_set_source_rgb(cr, 1, 1, 1);
	pango_cairo_show_layout(cr, layout);
	cairo_surface_flush(surface);
	uint32_t *pixels = (void *)cairo_image_surface_get_data(surface);
	int stride = cairo_image_surface_get_stride(surface) / 4, drawn = 0;
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 256; x++)
			drawn += (pixels[y * stride + x] & 0x00ffffff) != 0;
	if (drawn < 10 || cairo_status(cr) != CAIRO_STATUS_SUCCESS)
		return 3;
	pango_font_description_free(font);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	FcConfigDestroy(config);
	puts("PANGO_STATIC_OK");
	return 0;
}
