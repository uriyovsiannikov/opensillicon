#include <ffi.h>
#include <stdio.h>

static long
combine(int a, double b, long c)
{
	return a + (long)(b * 2) + c;
}

int
main(void)
{
	ffi_cif cif;
	ffi_type *types[] = {&ffi_type_sint, &ffi_type_double, &ffi_type_slong};
	int a = 7;
	double b = 2.5;
	long c = 30, result = 0;
	void *values[] = {&a, &b, &c};
	if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 3, &ffi_type_slong, types) != FFI_OK)
		return 1;
	ffi_call(&cif, FFI_FN(combine), &result, values);
	if (result != 42)
		return 2;
	puts("LIBFFI_STATIC_OK");
	return 0;
}
