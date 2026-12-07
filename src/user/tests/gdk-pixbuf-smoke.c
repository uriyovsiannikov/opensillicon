#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "GDK_PIXBUF_FAIL line %d: %s\n", __LINE__, error ? error->message : #x); return 1; } } while (0)
int main(void)
{
 GError *error = NULL;
 GdkPixbuf *source = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, 8, 8);
 CHECK(source);
 gdk_pixbuf_fill(source, 0xff204080);
 char *png = NULL;
 gsize size = 0;
 CHECK(gdk_pixbuf_save_to_buffer(source, &png, &size, "png", &error, NULL));
 CHECK(size > 8 && !memcmp(png, "\211PNG\r\n\032\n", 8));
 GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
 CHECK(gdk_pixbuf_loader_write(loader, (const guchar *)png, size, &error));
 CHECK(gdk_pixbuf_loader_close(loader, &error));
 GdkPixbuf *decoded = gdk_pixbuf_loader_get_pixbuf(loader);
 CHECK(decoded && gdk_pixbuf_get_width(decoded)==8 && gdk_pixbuf_get_height(decoded)==8);
 CHECK(gdk_pixbuf_get_has_alpha(decoded));
 GdkPixbuf *scaled = gdk_pixbuf_scale_simple(decoded, 16, 16, GDK_INTERP_NEAREST);
 CHECK(scaled);
 guchar *pixels = gdk_pixbuf_get_pixels(scaled);
 int stride = gdk_pixbuf_get_rowstride(scaled);
 for (int y=0; y<16; y++) for (int x=0; x<16; x++) {
  guchar *p = pixels+y*stride+x*4;
  CHECK(p[0]==255 && p[1]==32 && p[2]==64 && p[3]==128);
 }
 char *jpeg = NULL;
 CHECK(gdk_pixbuf_save_to_buffer(source, &jpeg, &size, "jpeg", &error, "quality", "95", NULL));
 CHECK(size > 2 && (guchar)jpeg[0]==255 && (guchar)jpeg[1]==216);
 GdkPixbufLoader *jl = gdk_pixbuf_loader_new();
 CHECK(gdk_pixbuf_loader_write(jl, (const guchar *)jpeg, size, &error));
 CHECK(gdk_pixbuf_loader_close(jl, &error));
 GdkPixbuf *jd = gdk_pixbuf_loader_get_pixbuf(jl);
 CHECK(jd && gdk_pixbuf_get_width(jd)==8 && gdk_pixbuf_get_height(jd)==8);
 pixels = gdk_pixbuf_get_pixels(jd);
 CHECK(pixels[0]>245 && pixels[1]>=25 && pixels[1]<=40 && pixels[2]>=55 && pixels[2]<=75);
 g_free(jpeg); g_free(png);
 g_object_unref(jl); g_object_unref(scaled); g_object_unref(loader); g_object_unref(source);
 puts("GDK-PIXBUF_STATIC_OK");
 return 0;
}
