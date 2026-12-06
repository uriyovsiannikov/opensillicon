#include <cairo.h>
#include <fontconfig/fontconfig.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <zlib.h>

#if !CAIRO_HAS_XLIB_SURFACE || !CAIRO_HAS_XLIB_XRENDER_SURFACE || !CAIRO_HAS_XCB_SURFACE || !CAIRO_HAS_FT_FONT
#error Cairo smoke requires the full X11 and FreeType build
#endif

int
main(void)
{
	unsigned char compressed[64], restored[16];
	uLongf compressed_size = sizeof(compressed), restored_size = sizeof(restored);
	if (compress(compressed, &compressed_size, (const Bytef *)"Cairo", 6) != Z_OK ||
	    uncompress(restored, &restored_size, compressed, compressed_size) != Z_OK ||
	    restored_size != 6 || memcmp(restored, "Cairo", 6) != 0)
		return 6;
	FcConfig *config = FcConfigCreate();
	if (config == NULL || !FcConfigAppFontAddFile(config, (const FcChar8 *)
	    "/usr/share/cairo-smoke/LiberationSans-Regular.ttf") || !FcConfigSetCurrent(config))
		return 1;
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 128, 64);
	cairo_t *cr = cairo_create(surface);
	cairo_set_source_rgb(cr, 0, 0, 1);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 1, 0, 0);
	cairo_rectangle(cr, 4, 4, 8, 8);
	cairo_fill(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_select_font_face(cr, "Liberation Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 16);
	cairo_move_to(cr, 20, 35);
	cairo_show_text(cr, "XFCE 4.20");
	if (cairo_status(cr) != CAIRO_STATUS_SUCCESS)
		return 2;
	cairo_surface_flush(surface);
	uint32_t *pixels = (void *)cairo_image_surface_get_data(surface);
	int stride = cairo_image_surface_get_stride(surface) / 4;
	if (pixels[0] != 0xff0000ff || pixels[5 * stride + 5] != 0xffff0000)
		return 3;
	int text_pixels = 0;
	for (int y = 16; y < 40; y++)
		for (int x = 18; x < 128; x++)
			text_pixels += pixels[y * stride + x] != 0xff0000ff;
	if (text_pixels < 10 || cairo_surface_write_to_png(surface, "/tmp/cairo-smoke.png") != CAIRO_STATUS_SUCCESS)
		return 4;
	cairo_surface_t *decoded = cairo_image_surface_create_from_png("/tmp/cairo-smoke.png");
	if (cairo_surface_status(decoded) != CAIRO_STATUS_SUCCESS ||
	    cairo_image_surface_get_width(decoded) != 128 || cairo_image_surface_get_height(decoded) != 64)
		return 5;
	cairo_surface_destroy(decoded);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	cairo_debug_reset_static_data();
	FcConfigDestroy(config);
	FcFini();
	puts("CAIRO_STATIC_OK");
	return 0;
}
