#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include <stdio.h>

int
main(void)
{
	static const PCRE2_UCHAR pattern[] = "^(Open)(Sillicon) ([0-9]+)$";
	static const PCRE2_UCHAR subject[] = "OpenSillicon 42";
	int error_code;
	PCRE2_SIZE error_offset;
	pcre2_code *code = pcre2_compile(pattern, PCRE2_ZERO_TERMINATED, 0,
	    &error_code, &error_offset, NULL);
	if (code == NULL) {
		fprintf(stderr, "pcre2_compile failed: %d at %zu\n", error_code,
		    (size_t)error_offset);
		return 1;
	}
	pcre2_match_data *match = pcre2_match_data_create_from_pattern(code, NULL);
	if (match == NULL) {
		pcre2_code_free(code);
		fputs("pcre2_match_data_create_from_pattern failed\n", stderr);
		return 1;
	}
	int count = pcre2_match(code, subject, PCRE2_ZERO_TERMINATED, 0, 0,
	    match, NULL);
	PCRE2_SIZE *offsets = pcre2_get_ovector_pointer(match);
	int result = count == 4 && offsets[3] - offsets[2] == 4 &&
	    offsets[5] - offsets[4] == 8 && offsets[7] - offsets[6] == 2;
	pcre2_match_data_free(match);
	pcre2_code_free(code);
	if (!result) {
		fprintf(stderr, "unexpected PCRE2 match result: %d\n", count);
		return 1;
	}
	static const PCRE2_UCHAR unicode_pattern[] = "^\\p{L}+$";
	static const PCRE2_UCHAR unicode_subject[] =
	    "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82";
	code = pcre2_compile(unicode_pattern, PCRE2_ZERO_TERMINATED,
	    PCRE2_UTF | PCRE2_UCP, &error_code, &error_offset, NULL);
	if (code == NULL) {
		fprintf(stderr, "Unicode pcre2_compile failed: %d at %zu\n",
		    error_code, (size_t)error_offset);
		return 1;
	}
	match = pcre2_match_data_create_from_pattern(code, NULL);
	if (match == NULL) {
		pcre2_code_free(code);
		fputs("Unicode match data allocation failed\n", stderr);
		return 1;
	}
	count = pcre2_match(code, unicode_subject, PCRE2_ZERO_TERMINATED, 0, 0,
	    match, NULL);
	pcre2_match_data_free(match);
	pcre2_code_free(code);
	if (count != 1) {
		fprintf(stderr, "unexpected Unicode PCRE2 match result: %d\n",
		    count);
		return 1;
	}
	puts("PCRE2_STATIC_OK");
	return 0;
}
