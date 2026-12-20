/* Fail every individual device operation in turn on synthetic partitions. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "storage.h"

static unsigned char media[64 * 1024 * 1024];
static unsigned operation, fail_at;

static int
step(uint64_t offset, size_t size)
{
	assert(offset <= sizeof(media) && size <= sizeof(media) - offset);
	assert(offset % 512 == 0 && size % 512 == 0);
	return ++operation == fail_at ? -EIO : 0;
}

static int
read_disk(void *ctx, uint64_t offset, void *data, size_t size)
{
	if (step(offset, size))
		return -EIO;
	memcpy(data, (char *)ctx + offset, size);
	return 0;
}

static int
write_disk(void *ctx, uint64_t offset, const void *data, size_t size)
{
	if (step(offset, size))
		return -EIO;
	memcpy((char *)ctx + offset, data, size);
	return 0;
}

static int
flush_disk(void *ctx)
{
	assert(ctx == media);
	return step(0, 0);
}

static int
source(void *ctx, uint64_t offset, void *data, size_t size)
{
	(void)ctx;
	assert(offset + size <= 5001);
	memset(data, 0x5a, size);
	return 0;
}

static int
format(int esp)
{
	struct storage_io io = {media, sizeof(media), 512, read_disk, write_disk, flush_disk};
	if (!esp)
		return sfs_format(&io, 4096);
	struct esp_file files[ESP_FILE_COUNT];
	for (unsigned i = 0; i < ESP_FILE_COUNT; i++)
		files[i] = (struct esp_file){NULL, 5001, source};
	return esp_format(&io, 2048, 1, files);
}

int
main(void)
{
	for (int esp = 0; esp <= 1; esp++) {
		operation = fail_at = 0;
		assert(format(esp) == 0);
		unsigned total = operation;
		assert(total > 0);
		for (fail_at = 1; fail_at <= total; fail_at++) {
			operation = 0;
			assert(format(esp) == -EIO);
			assert(operation == fail_at);
		}
		printf("%s stopped at each of %u injected I/O errors\n",
		    esp ? "FAT32" : "SilliconFS", total);
	}
}
