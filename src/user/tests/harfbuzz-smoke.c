#include <hb.h>
#include <hb-ot.h>
#include <stdio.h>

int
main(void)
{
	hb_blob_t *blob = hb_blob_create_from_file_or_fail(
	    "/usr/share/harfbuzz-smoke/LiberationSans-Regular.ttf");
	if (blob == NULL)
		return 1;
	hb_face_t *face = hb_face_create(blob, 0);
	hb_font_t *font = hb_font_create(face);
	hb_ot_font_set_funcs(font);
	unsigned int upem = hb_face_get_upem(face);
	if (upem == 0)
		return 2;
	hb_font_set_scale(font, upem, upem);
	hb_buffer_t *buffer = hb_buffer_create();
	/* Latin A + combining acute, then Cyrillic Zhe: normalization and
	 * shaping must produce two real glyphs, with original UTF-8 clusters. */
	hb_buffer_add_utf8(buffer, "A\xcc\x81\xd0\x96", -1, 0, -1);
	hb_buffer_guess_segment_properties(buffer);
	hb_shape(font, buffer, NULL, 0);
	unsigned int count = 0;
	hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buffer, &count);
	hb_glyph_position_t *positions = hb_buffer_get_glyph_positions(buffer, NULL);
	if (count != 2 || info[0].codepoint == 0 || info[1].codepoint == 0 ||
	    info[0].cluster != 0 || info[1].cluster != 3 ||
	    positions[0].x_advance <= 0 || positions[1].x_advance <= 0)
		return 3;
	hb_buffer_destroy(buffer);
	hb_font_destroy(font);
	hb_face_destroy(face);
	hb_blob_destroy(blob);
	puts("HARFBUZZ_STATIC_OK");
	return 0;
}
