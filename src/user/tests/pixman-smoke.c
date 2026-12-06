#include <pixman.h>
#include <stdint.h>
#include <stdio.h>

int
main(void)
{
	uint32_t source[4] = {0x80800000, 0x80800000, 0x80800000, 0x80800000};
	uint32_t destination[4] = {0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff};
	pixman_image_t *src = pixman_image_create_bits(PIXMAN_a8r8g8b8, 2, 2, source, 8);
	pixman_image_t *dst = pixman_image_create_bits(PIXMAN_a8r8g8b8, 2, 2, destination, 8);
	if (src == NULL || dst == NULL)
		return 1;
	pixman_image_composite32(PIXMAN_OP_OVER, src, NULL, dst,
	    0, 0, 0, 0, 0, 0, 2, 2);
	for (int i = 0; i < 4; i++)
		if (destination[i] != 0xff80007f)
			return 2;
	pixman_image_unref(src);
	pixman_image_unref(dst);
	puts("PIXMAN_STATIC_OK");
	return 0;
}
