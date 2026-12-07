#include <fribidi.h>
#include <stdio.h>

int
main(void)
{
	FriBidiChar logical[] = {0x05d0, 0x05d1, 0x05d2};
	FriBidiChar visual[4] = {0};
	FriBidiStrIndex logical_to_visual[3], visual_to_logical[3];
	FriBidiLevel levels[3];
	FriBidiParType direction = FRIBIDI_PAR_RTL;
	if (!fribidi_log2vis(logical, 3, &direction, visual,
	    logical_to_visual, visual_to_logical, levels))
		return 1;
	for (int i = 0; i < 3; i++)
		if (visual[i] != logical[2 - i] || logical_to_visual[i] != 2 - i ||
		    visual_to_logical[i] != 2 - i || !(levels[i] & 1))
			return 2;
	puts("FRIBIDI_STATIC_OK");
	return 0;
}
