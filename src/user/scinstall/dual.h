#ifndef SCINSTALL_DUAL_H
#define SCINSTALL_DUAL_H

#include <sys/disk.h>

#include "../storage/storage.h"

struct dual_targets {
	struct esp_menu menu;
	struct os_disk_partinfo esp, root;
};

/* Find exactly one unused EFI/SilliconFS pair on an existing GPT disk. */
int dual_find(const char *disk, struct dual_targets *targets);
int dual_check_esp(const char *path, const struct os_disk_partinfo *expected);

#endif
