#ifndef SCINSTALL_DUAL_H
#define SCINSTALL_DUAL_H

#include <sys/disk.h>

struct storage_io;
int esp_has_arch(const struct storage_io *io);

struct dual_targets {
	unsigned arch_count;
	uint8_t arch_uuid[16];
	struct os_disk_partinfo esp, root;
};

/* Find exactly one unused EFI/SilliconFS pair on an existing GPT disk. */
int dual_find(const char *disk, struct dual_targets *targets);
int dual_check_esp(const char *path, const struct os_disk_partinfo *expected);

#endif
