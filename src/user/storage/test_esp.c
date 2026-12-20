#include <assert.h>
#include <string.h>
#include "storage.h"

static unsigned char disk[64 * 1024 * 1024];
static unsigned writes;

static int
read_mem(void *context, uint64_t offset, void *p, size_t size)
{
	memcpy(p, (char *)context + offset, size);
	return 0;
}

static int
write_mem(void *context, uint64_t offset, const void *p, size_t size)
{
	writes++;
	memcpy((char *)context + offset, p, size);
	return 0;
}

static int
flush(void *context)
{
	return context != disk;
}

int
main(void)
{
	struct storage_io io = {disk, sizeof(disk), 512, read_mem, write_mem, flush};
	uint8_t root[16] = {1}, other[16] = {2};
	char config[ESP_CONFIG_MAX];
	int n = esp_limine_config(config, sizeof(config), root, NULL);
	assert(n > 0);
	struct esp_file files[ESP_FILE_COUNT];
	for (unsigned i = 0; i < ESP_FILE_COUNT; i++)
		files[i] = (struct esp_file){config, (size_t)n, read_mem};
	assert(!esp_matches_root(&io, root));
	assert(!esp_format(&io, 2048, 1, files));
	assert(esp_matches_root(&io, root));
	assert(!esp_matches_root(&io, other));
	writes = 0;
	assert(esp_update_boot(&io, files, files, other) < 0 && !writes);
	assert(!esp_update_boot(&io, files, files, root) && writes);
	assert(esp_matches_root(&io, root));
	struct esp_menu targets = {.count = 3};
	strcpy(targets.entries[0].path, "/EFI/Linux/Workstation-6.15.3-test-x64.efi");
	strcpy(targets.entries[1].path, "/EFI/Other OS/shimx64.EFI");
	strcpy(targets.entries[2].path, "/EFI/Example/grubx64.efi");
	for (unsigned i = 0; i < targets.count; i++)
		memcpy(targets.entries[i].uuid, other, 16);
	assert(!esp_valid_path("/EFI/../loader.efi"));
	assert(!esp_valid_path("/EFI/test\n/entry.efi"));
	assert(!esp_valid_path("/EFI/$macro.efi"));
	n = esp_limine_config(config, sizeof(config), root, &targets);
	assert(n > 512 && strstr(config, "):/EFI/Other OS/shimx64.EFI\n"));
	assert(strstr(config, "/Reboot\n") && strstr(config, "/Shutdown\n"));
	files[1].bytes = n;
	assert(!esp_format(&io, 2048, 1, files));
	assert(esp_matches_root(&io, root) && !esp_matches_root(&io, other));
	struct fat32_layout layout;
	assert(!fat32_plan(&io, &layout));
	uint8_t *menu = disk + (layout.data_start + 5) * 512;
	assert(!memcmp(menu, config, n));
	assert(!esp_update_boot(&io, files, files, root));
	assert(!memcmp(menu, config, n) && esp_matches_root(&io, root));
	menu[n - 2] ^= 1;
	assert(!esp_matches_root(&io, root));
}
