#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include "../storage/storage.h"
#include "dual.h"

static const uint8_t esp_type[16] = {0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8,
    0xd2, 0x11, 0xba, 0x4b, 0, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b};
static const uint8_t root_type[16] = {0x46, 0x4c, 0x49, 0x53, 0, 0x53, 0,
    0x40, 0x80, 0, 0x4f, 0x50, 0x45, 0x4e, 0x53, 0x49};

/* Reject existing boot records (including the backup FAT32 boot sector)
 * and common filesystem signatures. Zeroes here do not prove a disk empty. */
static int
check_header(struct storage_io *io)
{
	static const uint8_t zero[4096];
	uint8_t block[4096];
	for (unsigned i = 0; i <= 16; i++) {
		int error = io->read(io->context, i * sizeof(block), block, sizeof(block));
		if (error)
			return error;
		if (memcmp(block, zero, sizeof(block)))
			return -EEXIST;
	}
	return 0;
}

static int
inspect(struct storage_device *part, const char *parent, unsigned number,
    struct dual_targets *targets)
{
	struct os_disk_partinfo info;
	if (ioctl(part->fd, DIOCGPARTINFO, &info) != 0)
		return -errno;
	if (!(info.flags & OS_DISK_PARTITION) || info.partition_number != number ||
	    strcmp(info.parent, parent) || info.media_bytes != part->io.bytes)
		return -EINVAL;
	struct os_disk_partinfo *slot;
	if (!memcmp(info.type_uuid, esp_type, 16))
		slot = &targets->esp;
	else if (!memcmp(info.type_uuid, root_type, 16))
		slot = &targets->root;
	else
		return 0;
	if (slot == &targets->esp && esp_has_arch(&part->io)) {
		targets->arch_count++;
		memcpy(targets->arch_uuid, info.uuid, 16);
		return 0;
	}
	if ((info.flags & OS_DISK_MOUNTED) || !(info.flags & OS_DISK_RAW_WRITE_ALLOWED))
		return 0;
	int error = check_header(&part->io);
	if (error == -EEXIST)
		return 0;
	if (error)
		return error;
	if (slot->partition_number)
		return -EEXIST;
	*slot = info;
	return 0;
}

int
dual_find(const char *disk, struct dual_targets *targets)
{
	if (!storage_valid_path(disk, 0))
		return -EINVAL;
	memset(targets, 0, sizeof(*targets));
	for (unsigned i = 1; i <= 128; i++) {
		char path[40];
		snprintf(path, sizeof(path), "%sp%u", disk, i);
		struct storage_device part;
		int error = storage_open(&part, path, 0);
		if (error == -ENOENT)
			continue;
		if (error)
			return error;
		error = inspect(&part, disk + 5, i, targets);
		storage_close(&part);
		if (error)
			return error;
	}
	if (!targets->esp.partition_number || !targets->root.partition_number)
		return -ENOENT;
	if (!memcmp(targets->esp.uuid, targets->root.uuid, 16))
		return -EINVAL;
	return 0;
}

int
dual_check_esp(const char *path, const struct os_disk_partinfo *expected)
{
	struct storage_device part;
	int error = storage_open(&part, path, 0);
	if (error)
		return error;
	struct dual_targets current = {0};
	error = inspect(&part, expected->parent, expected->partition_number, &current);
	storage_close(&part);
	if (!error && memcmp(&current.esp, expected, sizeof(*expected)))
		error = -EAGAIN;
	return error;
}
