/* Use the image builder's host implementations of the kernel services. */
#define main populate_root_main
#include "../../../../tools/populate_root.c"
#undef main
#include <assert.h>
#include "kernel/driver_api.h"
#include "firmware.h"

static bool
check_image(const uint8_t *image, size_t size, void *context)
{
	struct iwl_firmware fw;
	assert(iwl_parse_firmware(image, size, &fw));
	FILE *source = fopen(context, "rb");
	assert(source);
	for (size_t i = 0; i < size; i++)
		assert(fgetc(source) == image[i]);
	assert(fgetc(source) == EOF && !ferror(source));
	fclose(source);
	printf("VFS firmware: %zu bytes identical, %u.%08x.%u\n",
	    size, fw.major, fw.minor, fw.patch);
	return true;
}

int
main(int argc, char **argv)
{
	assert(argc == 3);
	struct image_context context = { .file = fopen(argv[1], "rb") };
	assert(context.file && fseek(context.file, 0, SEEK_END) == 0);
	struct silliconfs_device device = {
		.context = &context,
		.block_count = ftell(context.file) / SILLICONFS_BLOCK_SIZE,
		.read_block = image_read,
		.write_block = image_write
	};
	struct vnode *root = NULL;
	assert(vfs_init() && silliconfs_mount(&device, &root) == 0);
	assert(vfs_mount("/", root) == 0);
	assert(!kernel_driver_firmware("../kernel.elf", check_image, argv[2]));
	assert(!kernel_driver_firmware("missing", check_image, argv[2]));
	assert(kernel_driver_firmware(IWL_FW_NAME, check_image, argv[2]));
	fclose(context.file);
	return 0;
}
