#include <fontconfig/fontconfig.h>
#include <stdio.h>
#include <string.h>

int
main(void)
{
	const FcChar8 *file = (const FcChar8 *)
	    "/usr/share/fontconfig-smoke/LiberationSans-Regular.ttf";
	FcConfig *config = FcConfigCreate();
	if (config == NULL || !FcConfigParseAndLoadFromMemory(config,
	    (const FcChar8 *)"<fontconfig><cachedir>/tmp/fontconfig-smoke-cache</cachedir></fontconfig>",
	    FcTrue) || !FcConfigAppFontAddFile(config, file))
		return 1;
	FcPattern *pattern = FcNameParse((const FcChar8 *)"Liberation Sans:size=12");
	if (pattern == NULL || !FcConfigSubstitute(config, pattern, FcMatchPattern))
		return 2;
	FcDefaultSubstitute(pattern);
	FcResult result;
	FcPattern *match = FcFontMatch(config, pattern, &result);
	FcChar8 *selected = NULL;
	if (match == NULL || FcPatternGetString(match, FC_FILE, 0, &selected) != FcResultMatch ||
	    strcmp((const char *)selected, (const char *)file) != 0)
		return 3;
	FcPatternDestroy(match);
	FcPatternDestroy(pattern);
	FcConfigDestroy(config);
	puts("FONTCONFIG_STATIC_OK");
	return 0;
}
