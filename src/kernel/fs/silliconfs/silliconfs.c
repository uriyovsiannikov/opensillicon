#include <stdint.h>
#include <string.h>

#include "kernel/errno.h"
#include "kernel/heap.h"
#include "kernel/log.h"
#include "kernel/silliconfs.h"

#define SFS_DIRECT SILLICONFS_DIRECT_BLOCKS
#define SFS_INDIRECT_COUNT SILLICONFS_INDIRECT_BLOCKS
/* Double-indirect blocks start after the direct and single-indirect ranges. */
#define SFS_DOUBLE_START (SFS_DIRECT + SFS_INDIRECT_COUNT)
/* Version 2 added the double-indirect block; version 1 images still mount. */
#define SFS_VERSION 2U
#define SFS_ROOT_INODE 1U
#define SFS_MODE_TYPE 0170000U
#define SFS_MODE_REGULAR 0100000U
#define SFS_MODE_DIRECTORY 0040000U
#define SFS_MODE_SOCKET 0140000U
#define SFS_DIR_HEADER 8U

static uint16_t
sfs_type_mode(enum vnode_type type)
{
	return type == VNODE_DIRECTORY ? SFS_MODE_DIRECTORY :
	    type == VNODE_SOCKET ? SFS_MODE_SOCKET : SFS_MODE_REGULAR;
}

static enum vnode_type
sfs_vnode_type(uint16_t mode)
{
	return (mode & SFS_MODE_TYPE) == SFS_MODE_DIRECTORY ? VNODE_DIRECTORY :
	    (mode & SFS_MODE_TYPE) == SFS_MODE_SOCKET ? VNODE_SOCKET : VNODE_REGULAR;
}

struct sfs_superblock {
	uint32_t total_blocks;
	uint32_t inode_count;
	uint32_t block_bitmap_start;
	uint32_t block_bitmap_blocks;
	uint32_t inode_bitmap_start;
	uint32_t inode_bitmap_blocks;
	uint32_t inode_table_start;
	uint32_t inode_table_blocks;
	uint32_t data_start;
};

struct sfs_inode {
	uint16_t mode;
	uint16_t flags;
	uint32_t uid;
	uint32_t gid;
	uint64_t size;
	uint32_t direct[SFS_DIRECT];
	uint32_t indirect;
	uint32_t double_indirect;
};

/* Used only while validating a freshly mounted filesystem. */
struct sfs_validation_cache {
	struct {
		uint32_t block;
		uint8_t data[SILLICONFS_BLOCK_SIZE];
	} slots[3];
};

struct silliconfs {
	struct silliconfs_device device;
	struct sfs_superblock super;
	struct sfs_validation_cache *validation_cache;
	uint32_t references;
	struct sfs_node **inode_vnodes;
	uint8_t *inode_unlinked;
};

struct sfs_node {
	struct vnode vnode;
	struct silliconfs *filesystem;
	uint32_t inode_number;
	struct vnode *unlinked_parent;
};

struct sfs_name_slot {
	uint32_t hash;
	uint32_t offset;
};

static uint16_t align4_u16(uint32_t);
static void write_dir_record(uint8_t *, uint32_t, uint16_t, const char *, uint8_t, uint8_t);
static int sfs_lookup(struct vnode *, const char *, size_t, struct vnode **);
static int sfs_create(struct vnode *, const char *, size_t, enum vnode_type,
	uint32_t, uint32_t, uint32_t, struct vnode **);
static int sfs_remove(struct vnode *, const char *, size_t, bool);
static int sfs_rename_file(struct vnode *, const char *, size_t, const char *, size_t);
static int sfs_read(struct vnode *, uint64_t, void *, size_t, size_t *);
static int sfs_write(struct vnode *, uint64_t, const void *, size_t, size_t *);
static int sfs_truncate(struct vnode *, uint64_t);
static int sfs_readdir(struct vnode *, uint64_t, struct vfs_dirent *);
static void sfs_destroy(struct vnode *);
static int sfs_chmod(struct vnode *, uint32_t);
static int sfs_chown(struct vnode *, uint32_t, uint32_t);
static void sync_vnode(struct sfs_node *, const struct sfs_inode *);
static int release_inode_storage(struct silliconfs *, uint32_t);

static int
sfs_can_unmount(struct vnode *root)
{
	struct sfs_node *node = root->private_data;
	return root->references == 1 && node->filesystem->references == 1
	    ? 0
	    : -EBUSY;
}
static int
sfs_sync(struct vnode *vnode)
{
	struct sfs_node *node = vnode->private_data;
	return node->filesystem->device.flush
	    ? node->filesystem->device.flush(node->filesystem->device.context)
	    : -EOPNOTSUPP;
}

static const struct vnode_operations sfs_operations = {
    .can_unmount = sfs_can_unmount,
    .sync = sfs_sync,
    .lookup = sfs_lookup,
    .create = sfs_create,
    .remove = sfs_remove,
    .rename_file = sfs_rename_file,
    .read = sfs_read,
    .write = sfs_write,
    .truncate = sfs_truncate,
    .readdir = sfs_readdir,
    .destroy = sfs_destroy,
    .chmod = sfs_chmod,
    .chown = sfs_chown};

static uint16_t
get_le16(const uint8_t *bytes)
{
	return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static uint32_t
get_le32(const uint8_t *bytes)
{
	return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
	    ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static uint64_t
get_le64(const uint8_t *bytes)
{
	return (uint64_t)get_le32(bytes) | ((uint64_t)get_le32(bytes + 4) << 32);
}

static void
put_le16(uint8_t *bytes, uint16_t value)
{
	bytes[0] = (uint8_t)value;
	bytes[1] = (uint8_t)(value >> 8);
}

static void
put_le32(uint8_t *bytes, uint32_t value)
{
	bytes[0] = (uint8_t)value;
	bytes[1] = (uint8_t)(value >> 8);
	bytes[2] = (uint8_t)(value >> 16);
	bytes[3] = (uint8_t)(value >> 24);
}

static void
put_le64(uint8_t *bytes, uint64_t value)
{
	put_le32(bytes, (uint32_t)value);
	put_le32(bytes + 4, (uint32_t)(value >> 32));
}

static uint32_t
crc32_block(const uint8_t *bytes, size_t length)
{
	uint32_t crc = UINT32_MAX;
	size_t i;
	unsigned int bit;

	for (i = 0; i < length; i++) {
		uint8_t value = (i >= 72 && i < 76) ? 0 : bytes[i];

		crc ^= value;
		for (bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320U : 0U);
	}
	return crc ^ UINT32_MAX;
}

static int
read_block(struct silliconfs *filesystem, uint32_t block, void *buffer)
{
	int error;

	if (block >= filesystem->super.total_blocks)
		return -EIO;
	if (filesystem->validation_cache &&
	    block >= filesystem->super.block_bitmap_start &&
	    block < filesystem->super.data_start) {
		unsigned int slot = block < filesystem->super.inode_bitmap_start ? 0 :
		    block < filesystem->super.inode_table_start ? 1 : 2;
		struct sfs_validation_cache *cache = filesystem->validation_cache;
		if (cache->slots[slot].block != block) {
			error = filesystem->device.read_block(filesystem->device.context,
			    block, cache->slots[slot].data);
			if (error != 0)
				return error < 0 ? error : -EIO;
			cache->slots[slot].block = block;
		}
		memcpy(buffer, cache->slots[slot].data, SILLICONFS_BLOCK_SIZE);
		return 0;
	}
	error = filesystem->device.read_block(filesystem->device.context, block,
	    buffer);
	return error == 0 ? 0 : (error < 0 ? error : -EIO);
}

static int
write_block(struct silliconfs *filesystem, uint32_t block,
	const void *buffer)
{
	int error;

	if (block >= filesystem->super.total_blocks ||
	    filesystem->device.write_block == NULL)
		return -EIO;
	error = filesystem->device.write_block(filesystem->device.context, block,
	    buffer);
	return error == 0 ? 0 : (error < 0 ? error : -EIO);
}

static uint32_t
blocks_for(uint64_t count, uint64_t per_block)
{
	return (uint32_t)(count / per_block + (count % per_block != 0));
}

static bool
zero_bytes(const uint8_t *bytes, size_t length)
{
	size_t i;

	for (i = 0; i < length; i++) {
		if (bytes[i] != 0)
			return false;
	}
	return true;
}

static int
load_superblock(struct silliconfs *filesystem)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	const uint8_t *bytes = block;
	uint32_t block_count;
	uint32_t inode_count;
	uint32_t version;
	uint64_t expected;
	uint64_t end;
	int error;

	error = read_block(filesystem, 0, block);
	if (error != 0)
		return error;
	version = get_le16(bytes + 8);
	if (memcmp(bytes, "SILFS1\0\0", 8) != 0 || version == 0 ||
	    version > SFS_VERSION ||
	    get_le16(bytes + 10) != 80 || get_le32(bytes + 12) !=
	    SILLICONFS_BLOCK_SIZE || get_le32(bytes + 16) != 0 ||
	    get_le32(bytes + 20) != 0 || get_le32(bytes + 24) != 0 ||
	    get_le32(bytes + 36) != SFS_ROOT_INODE || get_le32(bytes + 68) != 0 ||
	    !zero_bytes(bytes + 76, SILLICONFS_BLOCK_SIZE - 76) ||
	    get_le32(bytes + 72) != crc32_block(bytes, sizeof(block)))
		return -EIO;
	block_count = get_le32(bytes + 28);
	inode_count = get_le32(bytes + 32);
	if (block_count != filesystem->device.block_count || block_count == 0 ||
	    inode_count == 0)
		return -EIO;
	filesystem->super = (struct sfs_superblock){
		.total_blocks = block_count,
		.inode_count = inode_count,
		.block_bitmap_start = get_le32(bytes + 40),
		.block_bitmap_blocks = get_le32(bytes + 44),
		.inode_bitmap_start = get_le32(bytes + 48),
		.inode_bitmap_blocks = get_le32(bytes + 52),
		.inode_table_start = get_le32(bytes + 56),
		.inode_table_blocks = get_le32(bytes + 60),
		.data_start = get_le32(bytes + 64)
	};
	if (filesystem->super.block_bitmap_start != 1 ||
	    filesystem->super.block_bitmap_blocks !=
	    blocks_for(block_count, 32768) ||
	    filesystem->super.inode_bitmap_start != 1 +
	    filesystem->super.block_bitmap_blocks ||
	    filesystem->super.inode_bitmap_blocks !=
	    blocks_for(inode_count, 32768) ||
	    filesystem->super.inode_table_start !=
	    filesystem->super.inode_bitmap_start +
	    filesystem->super.inode_bitmap_blocks ||
	    filesystem->super.inode_table_blocks != blocks_for(inode_count, 32))
		return -EIO;
	expected = (uint64_t)filesystem->super.inode_table_start +
	    filesystem->super.inode_table_blocks;
	end = expected + 1;
	if (expected > UINT32_MAX || end > block_count ||
	    filesystem->super.data_start != expected)
		return -EIO;
	return 0;
}

static int
bitmap_get(struct silliconfs *filesystem, bool inode_map, uint32_t bit,
	bool *allocated)
{
	uint32_t start = inode_map ? filesystem->super.inode_bitmap_start :
	    filesystem->super.block_bitmap_start;
	uint32_t block_number = start + bit / 32768U;
	uint32_t within = bit % 32768U;
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	int error;

	if (allocated == NULL || block_number >= filesystem->super.total_blocks)
		return -EIO;
	error = read_block(filesystem, block_number, block);
	if (error != 0)
		return error;
	*allocated = (block[within / 8] & (1U << (within % 8))) != 0;
	return 0;
}

static int
bitmap_set(struct silliconfs *filesystem, bool inode_map, uint32_t bit,
	bool allocated)
{
	uint32_t start = inode_map ? filesystem->super.inode_bitmap_start :
	    filesystem->super.block_bitmap_start;
	uint32_t block_number = start + bit / 32768U;
	uint32_t within = bit % 32768U;
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint8_t mask = (uint8_t)(1U << (within % 8));
	int error = read_block(filesystem, block_number, block);

	if (error != 0)
		return error;
	if (allocated)
		block[within / 8] |= mask;
	else
		block[within / 8] &= (uint8_t)~mask;
	return write_block(filesystem, block_number, block);
}

static int
block_allocated(struct silliconfs *filesystem, uint32_t block, bool *allocated)
{
	if (block < filesystem->super.data_start ||
	    block >= filesystem->super.total_blocks)
		return -EIO;
	return bitmap_get(filesystem, false, block, allocated);
}

static int
read_inode(struct silliconfs *filesystem, uint32_t number,
	struct sfs_inode *inode)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint64_t record_offset;
	uint32_t block_number;
	uint32_t offset;
	bool allocated;
	const uint8_t *record;
	int error;

	if (number == 0 || number > filesystem->super.inode_count || inode == NULL)
		return -EIO;
	error = bitmap_get(filesystem, true, number - 1, &allocated);
	if (error != 0 || !allocated)
		return error != 0 ? error : -EIO;
	record_offset = (uint64_t)(number - 1) * 128;
	block_number = filesystem->super.inode_table_start +
	    (uint32_t)(record_offset / SILLICONFS_BLOCK_SIZE);
	offset = (uint32_t)(record_offset % SILLICONFS_BLOCK_SIZE);
	error = read_block(filesystem, block_number, block);
	if (error != 0)
		return error;
	record = block + offset;
	inode->mode = get_le16(record);
	inode->flags = get_le16(record + 2);
	inode->uid = get_le32(record + 4);
	inode->gid = get_le32(record + 8);
	inode->size = get_le64(record + 16);
	for (unsigned int i = 0; i < SFS_DIRECT; i++)
		inode->direct[i] = get_le32(record + 24 + i * 4);
	inode->indirect = get_le32(record + 72);
	inode->double_indirect = get_le32(record + 76);
	if (get_le32(record + 12) != 0 || !zero_bytes(record + 80, 48) ||
	    inode->flags != 0 || inode->size > SILLICONFS_MAX_FILE_SIZE ||
	    ((inode->mode & SFS_MODE_TYPE) != SFS_MODE_REGULAR &&
	    (inode->mode & SFS_MODE_TYPE) != SFS_MODE_DIRECTORY &&
	    (inode->mode & SFS_MODE_TYPE) != SFS_MODE_SOCKET) ||
	    ((inode->mode & SFS_MODE_TYPE) == SFS_MODE_SOCKET && inode->size != 0) ||
	    (inode->mode & ~(SFS_MODE_TYPE | 07777U)) != 0 ||
	    ((inode->mode & SFS_MODE_TYPE) == SFS_MODE_DIRECTORY &&
	    (inode->size == 0 || inode->size % SILLICONFS_BLOCK_SIZE != 0)))
		return -EIO;
	return 0;
}

static int
write_inode(struct silliconfs *filesystem, uint32_t number,
	const struct sfs_inode *inode)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint64_t record_offset = (uint64_t)(number - 1) * 128;
	uint32_t block_number = filesystem->super.inode_table_start +
	    (uint32_t)(record_offset / SILLICONFS_BLOCK_SIZE);
	uint32_t offset = (uint32_t)(record_offset % SILLICONFS_BLOCK_SIZE);
	uint8_t *record;
	int error;

	if (number == 0 || number > filesystem->super.inode_count)
		return -EINVAL;
	error = read_block(filesystem, block_number, block);
	if (error != 0)
		return error;
	record = block + offset;
	memset(record, 0, 128);
	put_le16(record, inode->mode);
	put_le16(record + 2, inode->flags);
	put_le32(record + 4, inode->uid);
	put_le32(record + 8, inode->gid);
	put_le64(record + 16, inode->size);
	for (unsigned int i = 0; i < SFS_DIRECT; i++)
		put_le32(record + 24 + i * 4, inode->direct[i]);
	put_le32(record + 72, inode->indirect);
	put_le32(record + 76, inode->double_indirect);
	return write_block(filesystem, block_number, block);
}

static int
mark_referenced_block(struct silliconfs *filesystem, uint8_t *seen,
	uint32_t block)
{
	bool allocated;
	uint8_t mask;
	int error = block_allocated(filesystem, block, &allocated);

	if (error != 0 || !allocated)
		return error != 0 ? error : -EIO;
	mask = (uint8_t)(1U << (block % 8));
	if ((seen[block / 8] & mask) != 0)
		return -EIO;
	seen[block / 8] |= mask;
	return 0;
}

static int
mark_table_blocks(struct silliconfs *filesystem, uint32_t table_block,
	uint8_t *seen_blocks)
{
	uint8_t table[SILLICONFS_BLOCK_SIZE];
	int error = mark_referenced_block(filesystem, seen_blocks, table_block);

	if (error != 0)
		return error;
	error = read_block(filesystem, table_block, table);
	if (error != 0)
		return error;
	for (unsigned int i = 0; i < SFS_INDIRECT_COUNT; i++) {
		uint32_t block = get_le32(table + i * 4);

		if (block == 0)
			continue;
		error = mark_referenced_block(filesystem, seen_blocks, block);
		if (error != 0)
			return error;
	}
	return 0;
}

static int
validate_inode_blocks(struct silliconfs *filesystem,
	const struct sfs_inode *inode, uint8_t *seen_blocks)
{
	uint8_t double_indirect[SILLICONFS_BLOCK_SIZE];
	int error;

	for (unsigned int i = 0; i < SFS_DIRECT; i++) {
		if (inode->direct[i] == 0)
			continue;
		error = mark_referenced_block(filesystem, seen_blocks,
		    inode->direct[i]);
		if (error != 0)
			return error;
	}
	if (inode->indirect != 0) {
		error = mark_table_blocks(filesystem, inode->indirect, seen_blocks);
		if (error != 0)
			return error;
	}
	if (inode->double_indirect == 0)
		return 0;
	error = mark_referenced_block(filesystem, seen_blocks,
	    inode->double_indirect);
	if (error != 0)
		return error;
	error = read_block(filesystem, inode->double_indirect, double_indirect);
	if (error != 0)
		return error;
	for (unsigned int i = 0; i < SFS_INDIRECT_COUNT; i++) {
		uint32_t table = get_le32(double_indirect + i * 4);

		if (table == 0)
			continue;
		error = mark_table_blocks(filesystem, table, seen_blocks);
		if (error != 0)
			return error;
	}
	return 0;
}

/* A file read visits the same allocation map and block tables repeatedly.
 * Keep the blocks for that read only; writes need no cache invalidation. */
struct sfs_read_cache {
	uint32_t bitmap_block;
	uint32_t table_block;
	uint32_t level;
	uint32_t level_table;
	bool level_valid;
	uint8_t bitmap[SILLICONFS_BLOCK_SIZE];
	uint8_t table[SILLICONFS_BLOCK_SIZE];
};

static int
check_read_block(struct silliconfs *filesystem, uint32_t block,
    struct sfs_read_cache *cache)
{
	bool allocated;
	if (!cache) {
		int error = block_allocated(filesystem, block, &allocated);
		return error != 0 ? error : allocated ? 0 : -EIO;
	}
	if (block < filesystem->super.data_start ||
	    block >= filesystem->super.total_blocks)
		return -EIO;
	uint32_t bitmap_block = filesystem->super.block_bitmap_start +
	    block / 32768U;
	if (cache->bitmap_block != bitmap_block) {
		int error = read_block(filesystem, bitmap_block, cache->bitmap);
		if (error != 0)
			return error;
		cache->bitmap_block = bitmap_block;
	}
	uint32_t bit = block % 32768U;
	allocated = (cache->bitmap[bit / 8U] & (1U << (bit % 8U))) != 0;
	return allocated ? 0 : -EIO;
}

static int
read_logical_block_cached(struct silliconfs *filesystem,
    const struct sfs_inode *inode, uint32_t logical, uint8_t *block,
    uint32_t *physical, struct sfs_read_cache *cache)
{
	uint32_t number = 0;
	int error;

	if ((uint64_t)logical >= SILLICONFS_MAX_FILE_BLOCKS)
		return -EIO;
	if (logical < SFS_DIRECT) {
		number = inode->direct[logical];
	} else if (logical < SFS_DOUBLE_START) {
		if (inode->indirect != 0) {
			/* The output block can hold the table until we read its data block. */
			uint8_t *table = cache ? cache->table : block;
			if (!cache || cache->table_block != inode->indirect) {
				error = check_read_block(filesystem, inode->indirect,
				    cache);
				if (error != 0)
					return error;
				error = read_block(filesystem, inode->indirect, table);
				if (error != 0)
					return error;
				if (cache)
					cache->table_block = inode->indirect;
			}
			number = get_le32(table + (logical - SFS_DIRECT) * 4);
		}
	} else if (inode->double_indirect != 0) {
		uint32_t index = logical - SFS_DOUBLE_START;
		uint32_t level = index / SFS_INDIRECT_COUNT;
		uint32_t entry = index % SFS_INDIRECT_COUNT;
		uint32_t table_number;

		if (cache == NULL) {
			/* No cache to preserve: walk both table levels through
			 * the output block, which the data read overwrites. */
			error = check_read_block(filesystem, inode->double_indirect,
			    NULL);
			if (error != 0)
				return error;
			error = read_block(filesystem, inode->double_indirect,
			    block);
			if (error != 0)
				return error;
			table_number = get_le32(block + level * 4);
			if (table_number != 0) {
				error = check_read_block(filesystem,
				    table_number, NULL);
				if (error != 0)
					return error;
				error = read_block(filesystem, table_number,
				    block);
				if (error != 0)
					return error;
				number = get_le32(block + entry * 4);
			}
		} else {
			/* Loading a level-2 table evicts the level-1 table, so
			 * remember which level it was resolved for. */
			if (cache->table_block == inode->double_indirect) {
				table_number = get_le32(cache->table + level * 4);
			} else if (cache->level_valid && cache->level == level) {
				table_number = cache->level_table;
			} else {
				error = check_read_block(filesystem,
				    inode->double_indirect, cache);
				if (error != 0)
					return error;
				error = read_block(filesystem,
				    inode->double_indirect, cache->table);
				if (error != 0)
					return error;
				cache->table_block = inode->double_indirect;
				table_number =
				    get_le32(cache->table + level * 4);
			}
			if (table_number != 0) {
				if (cache->table_block != table_number) {
					error = check_read_block(filesystem,
					    table_number, cache);
					if (error != 0)
						return error;
					error = read_block(filesystem,
					    table_number, cache->table);
					if (error != 0)
						return error;
					cache->table_block = table_number;
				}
				number = get_le32(cache->table + entry * 4);
				cache->level = level;
				cache->level_table = table_number;
				cache->level_valid = true;
			}
		}
	}
	if (physical != NULL)
		*physical = number;
	if (number == 0) {
		memset(block, 0, SILLICONFS_BLOCK_SIZE);
		return 0;
	}
	error = check_read_block(filesystem, number, cache);
	if (error != 0)
		return error;
	return read_block(filesystem, number, block);
}

static int
read_logical_block(struct silliconfs *filesystem,
    const struct sfs_inode *inode, uint32_t logical, uint8_t *block,
    uint32_t *physical)
{
	return read_logical_block_cached(filesystem, inode, logical, block,
	    physical, NULL);
}

static int
allocate_block(struct silliconfs *filesystem, uint32_t *result)
{
	uint8_t map[SILLICONFS_BLOCK_SIZE], zero[SILLICONFS_BLOCK_SIZE];
	uint32_t first = filesystem->super.data_start;
	uint32_t total = filesystem->super.total_blocks;

	memset(zero, 0, sizeof(zero));
	while (first < total) {
		uint32_t map_number =
		    filesystem->super.block_bitmap_start + first / 32768U;
		uint32_t within = first % 32768U;
		uint32_t count = 32768U - within;
		if (count > total - first)
			count = total - first;
		int error = read_block(filesystem, map_number, map);
		if (error != 0)
			return error;
		for (uint32_t i = 0; i < count; i++) {
			uint32_t bit = within + i;
			uint8_t mask = (uint8_t)(1U << (bit % 8));
			if (map[bit / 8] & mask)
				continue;
			map[bit / 8] |= mask;
			error = write_block(filesystem, map_number, map);
			if (error != 0)
				return error;
			error = write_block(filesystem, first + i, zero);
			if (error != 0) {
				map[bit / 8] &= (uint8_t)~mask;
				(void)write_block(filesystem, map_number, map);
				return error;
			}
			*result = first + i;
			return 0;
		}
		first += count;
	}
	return -ENOSPC;
}

static int
free_block(struct silliconfs *filesystem, uint32_t block)
{
	bool allocated;
	int error = block_allocated(filesystem, block, &allocated);

	if (error != 0 || !allocated)
		return error != 0 ? error : -EIO;
	return bitmap_set(filesystem, false, block, false);
}

static int
allocate_inode(struct silliconfs *filesystem, uint32_t *result)
{
	uint64_t candidate;
	bool allocated;
	struct sfs_inode empty = { 0 };
	int error;

	for (candidate = 2; candidate <= filesystem->super.inode_count;
	    candidate++) {
		uint32_t number = (uint32_t)candidate;
		error = bitmap_get(filesystem, true, number - 1, &allocated);
		if (error != 0)
			return error;
		if (allocated)
			continue;
		error = bitmap_set(filesystem, true, number - 1, true);
		if (error != 0)
			return error;
		error = write_inode(filesystem, number, &empty);
		if (error != 0) {
			(void)bitmap_set(filesystem, true, number - 1, false);
			return error;
		}
		*result = number;
		return 0;
	}
	return -ENOSPC;
}

static int
free_inode(struct silliconfs *filesystem, uint32_t number)
{
	struct sfs_inode empty = { 0 };
	int error = write_inode(filesystem, number, &empty);

	if (error != 0)
		return error;
	return bitmap_set(filesystem, true, number - 1, false);
}

static int
validate_allocated_block(struct silliconfs *filesystem, uint32_t block)
{
	bool allocated;
	int error = block_allocated(filesystem, block, &allocated);

	if (error != 0 || !allocated)
		return error != 0 ? error : -EIO;
	return 0;
}

/* Free every data block referenced by a table and the table itself. */
static int
release_indirect_table(struct silliconfs *filesystem, uint32_t table_block)
{
	uint8_t table[SILLICONFS_BLOCK_SIZE];
	int error = read_block(filesystem, table_block, table);

	if (error != 0)
		return error;
	for (unsigned int i = 0; i < SFS_INDIRECT_COUNT; i++) {
		uint32_t block = get_le32(table + i * 4);

		if (block != 0 && (error = free_block(filesystem, block)) != 0)
			return error;
	}
	return free_block(filesystem, table_block);
}

static int
release_inode_storage(struct silliconfs *filesystem, uint32_t number)
{
	struct sfs_inode inode;
	int error = read_inode(filesystem, number, &inode);
	if (error != 0) return error;
	for (unsigned int i = 0; i < SFS_DIRECT; i++)
		if (inode.direct[i] != 0 &&
		    (error = free_block(filesystem, inode.direct[i])) != 0)
			return error;
	if (inode.indirect != 0 &&
	    (error = release_indirect_table(filesystem, inode.indirect)) != 0)
		return error;
	if (inode.double_indirect != 0) {
		uint8_t double_indirect[SILLICONFS_BLOCK_SIZE];

		error = read_block(filesystem, inode.double_indirect,
		    double_indirect);
		if (error != 0) return error;
		for (unsigned int i = 0; i < SFS_INDIRECT_COUNT; i++) {
			uint32_t table = get_le32(double_indirect + i * 4);

			if (table == 0)
				continue;
			error = release_indirect_table(filesystem, table);
			if (error != 0) return error;
		}
		if ((error = free_block(filesystem, inode.double_indirect)) != 0)
			return error;
	}
	return free_inode(filesystem, number);
}

/* Resolve (and optionally allocate) one entry of an on-disk block table. */
static int
map_table_entry(struct silliconfs *filesystem, uint32_t table_block,
	uint32_t entry, bool create, uint32_t *physical)
{
	uint8_t table[SILLICONFS_BLOCK_SIZE];
	uint32_t block;
	int error = read_block(filesystem, table_block, table);

	if (error != 0)
		return error;
	block = get_le32(table + entry * 4);
	if (block == 0 && create) {
		error = allocate_block(filesystem, &block);
		if (error != 0)
			return error;
		put_le32(table + entry * 4, block);
		error = write_block(filesystem, table_block, table);
		if (error != 0)
			return error;
	}
	if (block != 0) {
		error = validate_allocated_block(filesystem, block);
		if (error != 0)
			return error;
	}
	*physical = block;
	return 0;
}

static int
map_block(struct silliconfs *filesystem, uint32_t inode_number,
	struct sfs_inode *inode, uint32_t logical, bool create, uint32_t *physical)
{
	uint32_t block;
	uint32_t table;
	uint32_t index;
	uint32_t level;
	uint32_t entry;
	int error;

	if ((uint64_t)logical >= SILLICONFS_MAX_FILE_BLOCKS || physical == NULL)
		return -EOVERFLOW;
	if (logical < SFS_DIRECT) {
		block = inode->direct[logical];
		if (block == 0 && create) {
			error = allocate_block(filesystem, &block);
			if (error != 0)
				return error;
			inode->direct[logical] = block;
			error = write_inode(filesystem, inode_number, inode);
			if (error != 0)
				return error;
		}
		if (block != 0) {
			error = validate_allocated_block(filesystem, block);
			if (error != 0)
				return error;
		}
		*physical = block;
		return 0;
	}
	if (logical < SFS_DOUBLE_START) {
		if (inode->indirect == 0) {
			if (!create) {
				*physical = 0;
				return 0;
			}
			error = allocate_block(filesystem, &inode->indirect);
			if (error != 0)
				return error;
			error = write_inode(filesystem, inode_number, inode);
			if (error != 0)
				return error;
		} else {
			error = validate_allocated_block(filesystem,
			    inode->indirect);
			if (error != 0)
				return error;
		}
		return map_table_entry(filesystem, inode->indirect,
		    logical - SFS_DIRECT, create, physical);
	}
	index = logical - SFS_DOUBLE_START;
	level = index / SFS_INDIRECT_COUNT;
	entry = index % SFS_INDIRECT_COUNT;
	if (inode->double_indirect == 0) {
		if (!create) {
			*physical = 0;
			return 0;
		}
		error = allocate_block(filesystem, &inode->double_indirect);
		if (error != 0)
			return error;
		error = write_inode(filesystem, inode_number, inode);
		if (error != 0)
			return error;
	} else {
		error = validate_allocated_block(filesystem,
		    inode->double_indirect);
		if (error != 0)
			return error;
	}
	error = map_table_entry(filesystem, inode->double_indirect, level,
	    create, &table);
	if (error != 0)
		return error;
	if (table == 0) {
		*physical = 0;
		return 0;
	}
	return map_table_entry(filesystem, table, entry, create, physical);
}

static int
read_inode_data(struct silliconfs *filesystem, uint32_t inode_number,
	struct sfs_inode *inode, uint64_t offset, void *buffer, size_t length,
	size_t *read_length)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	struct sfs_read_cache cache;
	size_t total = 0;

	cache.bitmap_block = 0;
	cache.table_block = 0;
	cache.level = 0;
	cache.level_table = 0;
	cache.level_valid = false;

	if ((inode->mode & SFS_MODE_TYPE) != SFS_MODE_REGULAR)
		return -EISDIR;
	if (read_length == NULL || (buffer == NULL && length != 0))
		return -EINVAL;
	if (offset >= inode->size || length == 0) {
		*read_length = 0;
		return 0;
	}
	if ((uint64_t)length > inode->size - offset)
		length = (size_t)(inode->size - offset);
	while (total < length) {
		uint64_t position = offset + total;
		uint32_t logical = (uint32_t)(position / SILLICONFS_BLOCK_SIZE);
		size_t within = (size_t)(position % SILLICONFS_BLOCK_SIZE);
		size_t amount = SILLICONFS_BLOCK_SIZE - within;
		int error;

		if (amount > length - total)
			amount = length - total;
		error = read_logical_block_cached(filesystem, inode, logical, block,
		    NULL, &cache);
		if (error != 0)
			return error;
		memcpy((uint8_t *)buffer + total, block + within, amount);
		total += amount;
	}
	(void)inode_number;
	*read_length = total;
	return 0;
}

static int
write_inode_data(struct silliconfs *filesystem, uint32_t inode_number,
	struct sfs_inode *inode, uint64_t offset, const void *buffer, size_t length,
	size_t *write_length)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	size_t total = 0;
	uint64_t end;

	if ((inode->mode & SFS_MODE_TYPE) != SFS_MODE_REGULAR)
		return -EISDIR;
	if (write_length == NULL || (buffer == NULL && length != 0))
		return -EINVAL;
	if (length == 0) {
		*write_length = 0;
		return 0;
	}
	if (offset > SILLICONFS_MAX_FILE_SIZE ||
	    length > SILLICONFS_MAX_FILE_SIZE - offset)
		return -EOVERFLOW;
	end = offset + length;
	while (total < length) {
		uint64_t position = offset + total;
		uint32_t logical = (uint32_t)(position / SILLICONFS_BLOCK_SIZE);
		uint32_t physical;
		size_t within = (size_t)(position % SILLICONFS_BLOCK_SIZE);
		size_t amount = SILLICONFS_BLOCK_SIZE - within;
		int error = map_block(filesystem, inode_number, inode, logical, true,
		    &physical);

		if (error != 0)
			return error;
		if (amount > length - total)
			amount = length - total;
		error = read_block(filesystem, physical, block);
		if (error != 0)
			return error;
		memcpy(block + within, (const uint8_t *)buffer + total, amount);
		error = write_block(filesystem, physical, block);
		if (error != 0)
			return error;
		total += amount;
	}
	if (end > inode->size) {
		inode->size = end;
		if (write_inode(filesystem, inode_number, inode) != 0)
			return -EIO;
	}
	*write_length = total;
	return 0;
}

static uint32_t
name_hash(const uint8_t *name, size_t length)
{
	uint32_t hash = 2166136261U;

	for (size_t i = 0; i < length; i++) {
		hash ^= name[i];
		hash *= 16777619U;
	}
	return hash == 0 ? 1 : hash;
}

static uint32_t
name_table_size(uint64_t maximum_entries)
{
	uint64_t needed = maximum_entries * 2;
	uint32_t size = 1;

	while (size < needed && size <= UINT32_MAX / 2)
		size <<= 1;
	return size >= needed ? size : 0;
}

static bool
name_is(const uint8_t *name, uint8_t length, const char *literal)
{
	size_t literal_length = strlen(literal);

	return length == literal_length && memcmp(name, literal, length) == 0;
}

static int
validate_directory(struct silliconfs *filesystem, uint32_t number,
	const struct sfs_inode *inode, uint8_t *references, uint32_t *parents,
	uint32_t *dotdot)
{
	uint8_t *contents;
	struct sfs_name_slot *slots;
	uint32_t slot_count;
	uint64_t max_entries = inode->size / 12;
	uint64_t position = 0;
	bool dot_found = false;
	bool dotdot_found = false;
	int error = 0;

	if (inode->size > SIZE_MAX)
		return -EIO;
	slot_count = name_table_size(max_entries);
	if (slot_count == 0)
		return -EIO;
	contents = kheap_alloc((size_t)inode->size);
	slots = kheap_alloc((size_t)slot_count * sizeof(*slots));
	if (contents == NULL || slots == NULL) {
		(void)kheap_free(contents);
		(void)kheap_free(slots);
		return -ENOMEM;
	}
	memset(slots, 0, (size_t)slot_count * sizeof(*slots));
	for (uint32_t logical = 0; logical < inode->size / SILLICONFS_BLOCK_SIZE;
	    logical++) {
		uint32_t physical;
		error = read_logical_block(filesystem, inode, logical,
		    contents + (size_t)logical * SILLICONFS_BLOCK_SIZE, &physical);
		if (error != 0 || physical == 0) {
			error = -EIO;
			goto done;
		}
	}
	while (position < inode->size) {
		uint64_t block_end = (position / SILLICONFS_BLOCK_SIZE + 1) *
		    SILLICONFS_BLOCK_SIZE;
		const uint8_t *record = contents + position;
		uint32_t target;
		uint16_t record_length;
		uint8_t name_length;
		uint8_t type;
		uint32_t hash;
		uint32_t slot;
		struct sfs_inode target_inode;

		if (block_end - position < SFS_DIR_HEADER) {
			error = -EIO;
			goto done;
		}
		target = get_le32(record);
		record_length = get_le16(record + 4);
		name_length = record[6];
		type = record[7];
		if (target == 0 && name_length == 0 && type == 0) {
			if (record_length < SFS_DIR_HEADER || record_length % 4 != 0 ||
			    record_length > block_end - position ||
			    !zero_bytes(record + SFS_DIR_HEADER,
			    record_length - SFS_DIR_HEADER)) {
				error = -EIO;
				goto done;
			}
			position += record_length;
			continue;
		}
		if (target == 0 || target > filesystem->super.inode_count ||
		    name_length == 0 ||
		    record_length < ((SFS_DIR_HEADER + name_length + 3U) & ~3U) ||
		    record_length % 4 != 0 || record_length > block_end - position ||
		    !zero_bytes(record + SFS_DIR_HEADER + name_length,
		    record_length - SFS_DIR_HEADER - name_length) ||
		    (type != VNODE_REGULAR && type != VNODE_DIRECTORY &&
		    type != VNODE_SOCKET)) {
			error = -EIO;
			goto done;
		}
		for (unsigned int i = 0; i < name_length; i++) {
			if (record[SFS_DIR_HEADER + i] == 0 ||
			    record[SFS_DIR_HEADER + i] == '/') {
				error = -EIO;
				goto done;
			}
		}
		if (read_inode(filesystem, target, &target_inode) != 0 ||
		    (target_inode.mode & SFS_MODE_TYPE) !=
		    sfs_type_mode((enum vnode_type)type)) {
			error = -EIO;
			goto done;
		}
		if (name_is(record + SFS_DIR_HEADER, name_length, ".")) {
			if (dot_found || target != number || type != VNODE_DIRECTORY) {
				error = -EIO;
				goto done;
			}
			dot_found = true;
		} else if (name_is(record + SFS_DIR_HEADER, name_length, "..")) {
			if (dotdot_found || type != VNODE_DIRECTORY) {
				error = -EIO;
				goto done;
			}
			dotdot_found = true;
			dotdot[number] = target;
		} else {
			if (references[target] != 0 || parents[target] != 0) {
				error = -EIO;
				goto done;
			}
			references[target] = 1;
			parents[target] = number;
		}
		hash = name_hash(record + SFS_DIR_HEADER, name_length);
		slot = hash & (slot_count - 1);
		while (slots[slot].hash != 0) {
			const uint8_t *previous = contents + slots[slot].offset;
			uint8_t previous_length = previous[6];

			if (slots[slot].hash == hash && previous_length == name_length &&
			    memcmp(previous + SFS_DIR_HEADER,
			    record + SFS_DIR_HEADER, name_length) == 0) {
				error = -EIO;
				goto done;
			}
			slot = (slot + 1) & (slot_count - 1);
		}
		slots[slot].hash = hash;
		slots[slot].offset = (uint32_t)position;
		position += record_length;
	}
	if (!dot_found || !dotdot_found || (number == SFS_ROOT_INODE &&
	    dotdot[number] != SFS_ROOT_INODE))
		error = -EIO;
done:
	(void)kheap_free(slots);
	(void)kheap_free(contents);
	return error;
}

static int
validate_filesystem(struct silliconfs *filesystem)
{
	uint32_t inode_count = filesystem->super.inode_count;
	uint8_t *references;
	uint32_t *parents;
	uint32_t *dotdot;
	uint8_t *seen_blocks;
	size_t seen_blocks_size = ((size_t)filesystem->super.total_blocks + 7) / 8;
	uint8_t bitmap[SILLICONFS_BLOCK_SIZE];
	bool allocated;
	int error;

	references = kheap_alloc((size_t)inode_count + 1);
	parents = kheap_alloc(((size_t)inode_count + 1) * sizeof(*parents));
	dotdot = kheap_alloc(((size_t)inode_count + 1) * sizeof(*dotdot));
	seen_blocks = kheap_alloc(seen_blocks_size);
	if (references == NULL || parents == NULL || dotdot == NULL ||
	    seen_blocks == NULL) {
		(void)kheap_free(references);
		(void)kheap_free(parents);
		(void)kheap_free(dotdot);
		(void)kheap_free(seen_blocks);
		return -ENOMEM;
	}
	memset(references, 0, (size_t)inode_count + 1);
	memset(parents, 0, ((size_t)inode_count + 1) * sizeof(*parents));
	memset(dotdot, 0, ((size_t)inode_count + 1) * sizeof(*dotdot));
	memset(seen_blocks, 0, seen_blocks_size);
	for (uint32_t block = 0; block < filesystem->super.block_bitmap_blocks;
	    block++) {
		error = read_block(filesystem,
		    filesystem->super.block_bitmap_start + block, bitmap);
		if (error != 0)
			goto done;
		for (uint32_t bit = 0; bit < 32768; bit++) {
			uint64_t number = (uint64_t)block * 32768 + bit;
			bool set = (bitmap[bit / 8] & (1U << (bit % 8))) != 0;

			if ((number >= filesystem->super.total_blocks ||
			    number < filesystem->super.data_start) && !set) {
				error = -EIO;
				goto done;
			}
		}
	}
	for (uint32_t block = 0; block < filesystem->super.inode_bitmap_blocks;
	    block++) {
		error = read_block(filesystem,
		    filesystem->super.inode_bitmap_start + block, bitmap);
		if (error != 0)
			goto done;
		for (uint32_t bit = 0; bit < 32768; bit++) {
			uint64_t number = (uint64_t)block * 32768 + bit;
			bool set = (bitmap[bit / 8] & (1U << (bit % 8))) != 0;

			if (number >= inode_count && !set) {
				error = -EIO;
				goto done;
			}
		}
	}
	for (uint64_t candidate = 1; candidate <= inode_count; candidate++) {
		uint32_t number = (uint32_t)candidate;
		struct sfs_inode inode;
		uint8_t raw[SILLICONFS_BLOCK_SIZE];
		uint64_t record_offset = (uint64_t)(number - 1) * 128;
		uint32_t table_block = filesystem->super.inode_table_start +
		    (uint32_t)(record_offset / SILLICONFS_BLOCK_SIZE);
		uint32_t within = (uint32_t)(record_offset % SILLICONFS_BLOCK_SIZE);

		error = bitmap_get(filesystem, true, number - 1, &allocated);
		if (error != 0)
			goto done;
		error = read_block(filesystem, table_block, raw);
		if (error != 0)
			goto done;
		if (!allocated) {
			if (!zero_bytes(raw + within, 128)) {
				error = -EIO;
				goto done;
			}
			continue;
		}
		error = read_inode(filesystem, number, &inode);
		if (error != 0)
			goto done;
		error = validate_inode_blocks(filesystem, &inode, seen_blocks);
		if (error != 0)
			goto done;
	}
	{
		struct sfs_inode root;
		error = read_inode(filesystem, SFS_ROOT_INODE, &root);
		if (error != 0 || (root.mode & SFS_MODE_TYPE) != SFS_MODE_DIRECTORY) {
			error = -EIO;
			goto done;
		}
	}
	for (uint64_t candidate = 1; candidate <= inode_count; candidate++) {
		uint32_t number = (uint32_t)candidate;
		struct sfs_inode inode;

		error = bitmap_get(filesystem, true, number - 1, &allocated);
		if (error != 0)
			goto done;
		if (!allocated)
			continue;
		error = read_inode(filesystem, number, &inode);
		if (error != 0)
			goto done;
		if ((inode.mode & SFS_MODE_TYPE) != SFS_MODE_DIRECTORY)
			continue;
		error = validate_directory(filesystem, number, &inode, references,
		    parents, dotdot);
		if (error != 0)
			goto done;
	}
	for (uint64_t candidate = 1; candidate <= inode_count; candidate++) {
		uint32_t number = (uint32_t)candidate;
		struct sfs_inode inode;

		error = bitmap_get(filesystem, true, number - 1, &allocated);
		if (error != 0)
			goto done;
		if (!allocated)
			continue;
		error = read_inode(filesystem, number, &inode);
		if (error != 0)
			goto done;
		if (number == SFS_ROOT_INODE) {
			if (references[number] != 0 || parents[number] != 0 ||
			    dotdot[number] != SFS_ROOT_INODE) {
				error = -EIO;
				goto done;
			}
		} else if (references[number] != 1 || parents[number] == 0) {
			error = -EIO;
			goto done;
		}
		if (number != SFS_ROOT_INODE &&
		    (inode.mode & SFS_MODE_TYPE) == SFS_MODE_DIRECTORY &&
		    (parents[number] == 0 || dotdot[number] != parents[number])) {
			error = -EIO;
			goto done;
		}
	}
	references[SFS_ROOT_INODE] = 2;
	for (uint64_t candidate = 2; candidate <= inode_count; candidate++) {
		uint32_t number = (uint32_t)candidate;
		bool inode_allocated;
		uint32_t cursor;

		error = bitmap_get(filesystem, true, number - 1, &inode_allocated);
		if (error != 0)
			goto done;
		if (!inode_allocated)
			continue;
		cursor = number;
		while (cursor != SFS_ROOT_INODE && references[cursor] != 2) {
			if (references[cursor] == 3 || parents[cursor] == 0) {
				error = -EIO;
				goto done;
			}
			references[cursor] = 3;
			cursor = parents[cursor];
		}
		if (cursor != SFS_ROOT_INODE && references[cursor] != 2) {
			error = -EIO;
			goto done;
		}
		cursor = number;
		while (cursor != SFS_ROOT_INODE && references[cursor] == 3) {
			references[cursor] = 2;
			cursor = parents[cursor];
		}
	}
	error = 0;
done:
	(void)kheap_free(references);
	(void)kheap_free(parents);
	(void)kheap_free(dotdot);
	(void)kheap_free(seen_blocks);
	return error;
}

static struct sfs_node *
node_from_vnode(struct vnode *node)
{
	return (struct sfs_node *)node->private_data;
}

static int
sfs_chmod(struct vnode *vnode, uint32_t mode)
{
	struct sfs_node *node = node_from_vnode(vnode);
	struct sfs_inode inode;
	int error = read_inode(node->filesystem, node->inode_number, &inode);
	if (error != 0)
		return error;
	inode.mode = (uint16_t)((inode.mode & SFS_MODE_TYPE) | (mode & 07777U));
	error = write_inode(node->filesystem, node->inode_number, &inode);
	if (error == 0)
		sync_vnode(node, &inode);
	return error;
}

static int
sfs_chown(struct vnode *vnode, uint32_t uid, uint32_t gid)
{
	struct sfs_node *node = node_from_vnode(vnode);
	struct sfs_inode inode;
	int error = read_inode(node->filesystem, node->inode_number, &inode);
	if (error != 0)
		return error;
	inode.uid = uid;
	inode.gid = gid;
	inode.mode &= (uint16_t)~06000U;
	error = write_inode(node->filesystem, node->inode_number, &inode);
	if (error == 0)
		sync_vnode(node, &inode);
	return error;
}

static void
sync_vnode(struct sfs_node *node, const struct sfs_inode *inode)
{
	node->vnode.type = sfs_vnode_type(inode->mode);
	node->vnode.mode = inode->mode & 07777U;
	node->vnode.uid = inode->uid;
	node->vnode.gid = inode->gid;
	node->vnode.size = inode->size;
}

static int
make_node(struct silliconfs *filesystem, uint32_t number,
	struct vnode **result)
{
	struct sfs_inode inode;
	struct sfs_node *node;
	int error = read_inode(filesystem, number, &inode);

	if (error != 0)
		return error;
	/* Every live reference to an inode must see the same ownership and mode.
	 * In particular, chown through a path must revoke fchmod on old FDs. */
	node = filesystem->inode_vnodes[number];
	if (node != NULL) {
		if (!vnode_get(&node->vnode))
			return -EOVERFLOW;
		sync_vnode(node, &inode);
		*result = &node->vnode;
		return 0;
	}
	node = kheap_alloc(sizeof(*node));
	if (node == NULL)
		return -ENOMEM;
	if (filesystem->references == UINT32_MAX) {
		(void)kheap_free(node);
		return -EOVERFLOW;
	}
	filesystem->references++;
	filesystem->inode_vnodes[number] = node;
	node->filesystem = filesystem;
	node->inode_number = number;
	node->unlinked_parent = NULL;
	node->vnode = (struct vnode){
		.operations = &sfs_operations,
		.inode = number,
		.references = 1,
		.private_data = node
	};
	sync_vnode(node, &inode);
	*result = &node->vnode;
	return 0;
}

static void
sfs_destroy(struct vnode *vnode)
{
	struct sfs_node *node = node_from_vnode(vnode);
	struct silliconfs *filesystem = node->filesystem;
	uint32_t number = node->inode_number;
	struct vnode *parent = node->unlinked_parent;

	filesystem->inode_vnodes[number] = NULL;
	(void)kheap_free(node);
	if (filesystem->inode_unlinked[number]) {
		(void)release_inode_storage(filesystem, number);
		filesystem->inode_unlinked[number] = 0;
	}
	if (--filesystem->references == 0)
	{
		(void)kheap_free(filesystem->inode_vnodes);
		(void)kheap_free(filesystem->inode_unlinked);
		(void)kheap_free(filesystem);
	}
	vnode_put(parent);
}

static int
find_directory_entry(struct silliconfs *filesystem,
	const struct sfs_inode *directory, const char *name, size_t name_length,
	uint32_t *number, uint8_t *type)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint64_t position = 0;
	int error;

	while (position < directory->size) {
		uint32_t logical = (uint32_t)(position / SILLICONFS_BLOCK_SIZE);
		uint32_t physical;
		error = read_logical_block(filesystem, directory, logical, block,
		    &physical);
		if (error != 0 || physical == 0)
			return -EIO;
		for (uint32_t offset = 0; offset < SILLICONFS_BLOCK_SIZE;) {
			const uint8_t *record = block + offset;
			uint16_t record_length = get_le16(record + 4);
			uint8_t record_name_length = record[6];

			if (record_length < SFS_DIR_HEADER ||
			    record_length > SILLICONFS_BLOCK_SIZE - offset ||
			    record_length % 4 != 0 ||
			    (record_name_length == 0 && get_le32(record) != 0) ||
			    (record_name_length != 0 && record_length < ((SFS_DIR_HEADER + record_name_length + 3U) &
			    ~3U)))
				return -EIO;
			if (record_name_length != 0 && record_name_length == name_length &&
			    memcmp(record + SFS_DIR_HEADER, name, name_length) == 0) {
				*number = get_le32(record);
				*type = record[7];
				return 0;
			}
			offset += record_length;
		}
		position += SILLICONFS_BLOCK_SIZE;
	}
	return -ENOENT;
}

struct sfs_record_location {
 uint32_t physical, offset, number;
 uint16_t length;
 uint8_t type;
};
static int
sfs_record_find(struct silliconfs *fs, const struct sfs_inode *directory,
 const char *name, size_t name_length, struct sfs_record_location *found)
{
 uint8_t block[SILLICONFS_BLOCK_SIZE];
 for(uint32_t logical=0;logical<directory->size/SILLICONFS_BLOCK_SIZE;logical++) {
  uint32_t physical;
  int error=read_logical_block(fs,directory,logical,block,&physical);
  if(error || !physical) return error ? error : -EIO;
  for(uint32_t off=0;off<SILLICONFS_BLOCK_SIZE;) {
   const uint8_t *record=block+off;
   uint16_t length=get_le16(record+4);
   uint8_t n=record[6];
   if(length<SFS_DIR_HEADER || length>SILLICONFS_BLOCK_SIZE-off || length%4 ||
      (get_le32(record)!=0 && (!n || length<align4_u16(SFS_DIR_HEADER+n))))
    return -EIO;
   if(get_le32(record) && n==name_length && !memcmp(record+SFS_DIR_HEADER,name,n)) {
    *found=(struct sfs_record_location){physical,off,get_le32(record),length,record[7]};
    return 0;
   }
   off+=length;
  }
 }
 return -ENOENT;
}
static void
sfs_restore_rename(struct silliconfs *fs, uint32_t first, const uint8_t *first_data,
 uint32_t second, const uint8_t *second_data)
{
 int a=write_block(fs,first,first_data);
 int b=second==first ? 0 : write_block(fs,second,second_data);
 if(a || b) {
  klog("panic: cannot restore failed rename directory records\n");
  kernel_halt();
 }
}
static int
sfs_rename_file(struct vnode *directory, const char *old_name, size_t old_length,
 const char *new_name, size_t new_length)
{
 struct sfs_node *node=node_from_vnode(directory);
 struct silliconfs *fs=node->filesystem;
 struct sfs_inode inode;
 struct sfs_record_location source, target;
 uint8_t old_source[SILLICONFS_BLOCK_SIZE], old_target[SILLICONFS_BLOCK_SIZE];
 uint8_t new_source[SILLICONFS_BLOCK_SIZE], new_target[SILLICONFS_BLOCK_SIZE];
 int error;
 if(!old_length || !new_length || new_length>VFS_NAME_MAX) return -EINVAL;
 if(fs->inode_unlinked[node->inode_number]) return -ENOENT;
 error=read_inode(fs,node->inode_number,&inode);
 if(error) return error;
 error=sfs_record_find(fs,&inode,old_name,old_length,&source);
 if(error) return error;
 if(source.type!=VNODE_REGULAR) return -EOPNOTSUPP;
 error=sfs_record_find(fs,&inode,new_name,new_length,&target);
 if(error!=-ENOENT && error) return error;
 bool replacing=error==0;
 if(replacing && target.number==source.number) return 0;
 if(replacing && target.type!=VNODE_REGULAR) return -EISDIR;
 if(!replacing && align4_u16(SFS_DIR_HEADER+new_length)>source.length)
  return -EOPNOTSUPP;
 error=read_block(fs,source.physical,old_source);
 if(error) return error;
 memcpy(new_source,old_source,sizeof(new_source));
 if(!replacing) {
  write_dir_record(new_source+source.offset,source.number,source.length,new_name,
      (uint8_t)new_length,source.type);
  error=write_block(fs,source.physical,new_source);
  if(error) sfs_restore_rename(fs,source.physical,old_source,source.physical,old_source);
  return error;
 }
 if(target.physical==source.physical) {
  put_le32(new_source+target.offset,source.number);
  memset(new_source+source.offset,0,source.length);
  put_le16(new_source+source.offset+4,source.length);
  error=write_block(fs,source.physical,new_source);
  if(error) sfs_restore_rename(fs,source.physical,old_source,source.physical,old_source);
 } else {
  error=read_block(fs,target.physical,old_target);
  if(error) return error;
  memcpy(new_target,old_target,sizeof(new_target));
  put_le32(new_target+target.offset,source.number);
  memset(new_source+source.offset,0,source.length);
  put_le16(new_source+source.offset+4,source.length);
  error=write_block(fs,target.physical,new_target);
  if(!error) error=write_block(fs,source.physical,new_source);
  if(error) sfs_restore_rename(fs,source.physical,old_source,target.physical,old_target);
 }
 if(error) return error;
 /* The VFS holds the overwritten vnode through commit. Existing opens retain
  * its inode/storage until the last reference is closed. */
 fs->inode_unlinked[target.number]=1;
 if(fs->inode_vnodes[target.number]==NULL) {
  fs->inode_unlinked[target.number]=0;
  return release_inode_storage(fs,target.number);
 }
 return 0;
}

static int
sfs_remove(struct vnode *directory_node, const char *name, size_t name_length,
	bool remove_directory)
{
	struct sfs_node *parent_node = node_from_vnode(directory_node);
	struct silliconfs *fs = parent_node->filesystem;
	struct sfs_inode parent, child;
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint64_t position = 0;
	uint32_t child_number = 0;
	uint8_t child_type = 0;
	uint32_t entry_physical = 0, entry_offset = 0;
	int error;
	if (directory_node->type != VNODE_DIRECTORY) return -ENOTDIR;
	if (name == NULL || name_length == 0 || name_length > VFS_NAME_MAX ||
	    name_is((const uint8_t *)name, (uint8_t)name_length, ".") ||
	    name_is((const uint8_t *)name, (uint8_t)name_length, ".."))
		return -EINVAL;
	error = read_inode(fs, parent_node->inode_number, &parent);
	if (error != 0) return error;
	while (position < parent.size) {
		uint32_t physical;
		error = read_logical_block(fs, &parent,
		    (uint32_t)(position / SILLICONFS_BLOCK_SIZE), block, &physical);
		if (error != 0 || physical == 0) return -EIO;
		for (uint32_t offset = 0; offset < SILLICONFS_BLOCK_SIZE;) {
			uint8_t *record = block + offset;
			uint16_t length = get_le16(record + 4);
			uint8_t n = record[6];
			if (length < SFS_DIR_HEADER ||
			    length > SILLICONFS_BLOCK_SIZE - offset ||
			    length % 4 != 0 ||
			    (n == 0 && get_le32(record) != 0) ||
			    (n != 0 && length <
			    ((SFS_DIR_HEADER + n + 3U) & ~3U)))
				return -EIO;
			if (n == name_length && get_le32(record) != 0 &&
			    memcmp(record + SFS_DIR_HEADER, name, name_length) == 0) {
				child_number = get_le32(record);
				child_type = record[7];
				entry_physical = physical;
				entry_offset = offset;
				break;
			}
			offset += length;
		}
		if (child_number != 0) break;
		position += SILLICONFS_BLOCK_SIZE;
	}
	if (child_number == 0) return -ENOENT;
	if ((child_type == VNODE_DIRECTORY) != remove_directory)
		return remove_directory ? -ENOTDIR : -EISDIR;
	error = read_inode(fs, child_number, &child);
	if (error != 0) return error;
	if (remove_directory) {
		uint64_t pos = 0;
		unsigned int entries = 0;
		uint8_t scan[SILLICONFS_BLOCK_SIZE];
		while (pos < child.size) {
			uint32_t physical;
			error = read_logical_block(fs, &child,
			    (uint32_t)(pos / SILLICONFS_BLOCK_SIZE), scan, &physical);
			if (error != 0 || physical == 0) return -EIO;
			for (uint32_t off = 0; off < SILLICONFS_BLOCK_SIZE;) {
				uint16_t len = get_le16(scan + off + 4);
				if (len < SFS_DIR_HEADER || len > SILLICONFS_BLOCK_SIZE-off)
					return -EIO;
				if (get_le32(scan + off) != 0) entries++;
				off += len;
			}
			pos += SILLICONFS_BLOCK_SIZE;
		}
		if (entries > 2) return -ENOTEMPTY;
	}
	/* A zero inode marks a reusable directory record while preserving layout. */
	error = read_block(fs, entry_physical, block);
	if (error != 0) return error;
	/* Retain the actual parent, so '..' cannot resolve a recycled inode. */
	struct sfs_node *held_child = remove_directory ?
	    fs->inode_vnodes[child_number] : NULL;
	if (held_child != NULL && !vnode_get(directory_node))
		return -EOVERFLOW;
	{
		uint8_t *record = block + entry_offset;
		uint16_t length = get_le16(record + 4);
		memset(record, 0, length);
		put_le16(record + 4, length);
		error = write_block(fs, entry_physical, block);
	}
	if (error != 0) {
		if (held_child != NULL)
			vnode_put(directory_node);
		return error;
	}
	if (held_child != NULL)
		held_child->unlinked_parent = directory_node;
	fs->inode_unlinked[child_number] = 1;
	if (fs->inode_vnodes[child_number] == NULL) {
		fs->inode_unlinked[child_number] = 0;
		return release_inode_storage(fs, child_number);
	}
	return 0;
}

static int
sfs_lookup(struct vnode *directory_node, const char *name, size_t name_length,
	struct vnode **result)
{
	struct sfs_node *node = node_from_vnode(directory_node);
	struct sfs_inode directory;
	uint32_t number;
	uint8_t type;
	int error;

	if (directory_node->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (name == NULL || name_length == 0 || name_length > VFS_NAME_MAX ||
	    result == NULL)
		return -EINVAL;
	if (node->unlinked_parent != NULL && name_length == 2 &&
	    name[0] == '.' && name[1] == '.') {
		if (!vnode_get(node->unlinked_parent))
			return -EOVERFLOW;
		*result = node->unlinked_parent;
		return 0;
	}
	error = read_inode(node->filesystem, node->inode_number, &directory);
	if (error != 0)
		return error;
	error = find_directory_entry(node->filesystem, &directory, name,
	    name_length, &number, &type);
	if (error != 0)
		return error;
	return make_node(node->filesystem, number, result);
}

static uint16_t
align4_u16(uint32_t length)
{
	return (uint16_t)((length + 3U) & ~3U);
}

static void
write_dir_record(uint8_t *record, uint32_t number, uint16_t length,
	const char *name, uint8_t name_length, uint8_t type)
{
	put_le32(record, number);
	put_le16(record + 4, length);
	record[6] = name_length;
	record[7] = type;
	memcpy(record + SFS_DIR_HEADER, name, name_length);
	memset(record + SFS_DIR_HEADER + name_length, 0,
	    length - SFS_DIR_HEADER - name_length);
}

static int
append_directory_entry(struct silliconfs *filesystem, uint32_t parent_number,
	struct sfs_inode *parent, const char *name, size_t name_length,
	uint32_t child_number, uint8_t type)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint16_t needed = align4_u16(SFS_DIR_HEADER + (uint32_t)name_length);
	int error;

	for (uint32_t logical = 0; logical < parent->size / SILLICONFS_BLOCK_SIZE;
	    logical++) {
		uint32_t physical;
		error = read_logical_block(filesystem, parent, logical, block, &physical);
		if (error != 0 || physical == 0)
			return -EIO;
		for (uint32_t offset = 0; offset < SILLICONFS_BLOCK_SIZE;) {
			uint8_t *record = block + offset;
			uint16_t old_length = get_le16(record + 4);
			uint16_t minimal = align4_u16(SFS_DIR_HEADER + record[6]);

			if (old_length < minimal || old_length > SILLICONFS_BLOCK_SIZE - offset)
				return -EIO;
			if (old_length - minimal >= needed) {
				uint16_t new_length = old_length - minimal;

				put_le16(record + 4, minimal);
				write_dir_record(record + minimal, child_number, new_length,
				    name, (uint8_t)name_length, type);
				return write_block(filesystem, physical, block);
			}
			offset += old_length;
		}
	}
	{
		uint32_t physical;
		uint32_t logical = (uint32_t)(parent->size / SILLICONFS_BLOCK_SIZE);

		error = map_block(filesystem, parent_number, parent, logical, true,
		    &physical);
		if (error != 0)
			return error;
		memset(block, 0, sizeof(block));
		write_dir_record(block, child_number, SILLICONFS_BLOCK_SIZE, name,
		    (uint8_t)name_length, type);
		error = write_block(filesystem, physical, block);
		if (error != 0)
			return error;
		parent->size += SILLICONFS_BLOCK_SIZE;
		return write_inode(filesystem, parent_number, parent);
	}
}

static int
initialize_directory(struct silliconfs *filesystem, uint32_t number,
	uint32_t parent_number, uint32_t mode, uint32_t uid, uint32_t gid,
	struct sfs_inode *inode)
{
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint32_t physical;
	int error;

	memset(inode, 0, sizeof(*inode));
	error = allocate_block(filesystem, &physical);
	if (error != 0)
		return error;
	inode->mode = SFS_MODE_DIRECTORY | (mode & 07777U);
	inode->uid = uid;
	inode->gid = gid;
	inode->size = SILLICONFS_BLOCK_SIZE;
	inode->direct[0] = physical;
	error = write_inode(filesystem, number, inode);
	if (error != 0)
		return error;
	memset(block, 0, sizeof(block));
	write_dir_record(block, number, 12, ".", 1, VNODE_DIRECTORY);
	write_dir_record(block + 12, parent_number, SILLICONFS_BLOCK_SIZE - 12,
	    "..", 2, VNODE_DIRECTORY);
	return write_block(filesystem, physical, block);
}

static int
sfs_create(struct vnode *directory_node, const char *name, size_t name_length,
	enum vnode_type type, uint32_t mode, uint32_t uid, uint32_t gid,
	struct vnode **result)
{
	struct sfs_node *parent_node = node_from_vnode(directory_node);
	struct silliconfs *filesystem = parent_node->filesystem;
	struct sfs_inode parent;
	struct sfs_inode child;
	struct vnode *child_node = NULL;
	uint32_t child_number;
	uint8_t found_type;
	uint32_t found_number;
	int error;

	if (directory_node->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (filesystem->inode_unlinked[parent_node->inode_number])
		return -ENOENT;
	if (name == NULL || name_length == 0 || name_length > VFS_NAME_MAX ||
	    result == NULL || (type != VNODE_REGULAR && type != VNODE_DIRECTORY &&
	    type != VNODE_SOCKET) ||
	    name_is((const uint8_t *)name, (uint8_t)name_length, ".") ||
	    name_is((const uint8_t *)name, (uint8_t)name_length, ".."))
		return -EINVAL;
	memset(&child, 0, sizeof(child));
	for (size_t i = 0; i < name_length; i++) {
		if (name[i] == '/' || name[i] == '\0')
			return -EINVAL;
	}
	error = read_inode(filesystem, parent_node->inode_number, &parent);
	if (error != 0)
		return error;
	error = find_directory_entry(filesystem, &parent, name, name_length,
	    &found_number, &found_type);
	if (error == 0)
		return -EEXIST;
	if (error != -ENOENT)
		return error;
	error = allocate_inode(filesystem, &child_number);
	if (error != 0)
		return error;
	if (type == VNODE_DIRECTORY) {
		error = initialize_directory(filesystem, child_number,
		    parent_node->inode_number, mode, uid, gid, &child);
	} else {
		child = (struct sfs_inode){
			.mode = sfs_type_mode(type) | (mode & 07777U),
			.uid = uid,
			.gid = gid
		};
		error = write_inode(filesystem, child_number, &child);
	}
	if (error != 0)
		goto rollback;
	error = make_node(filesystem, child_number, &child_node);
	if (error != 0)
		goto rollback;
	error = append_directory_entry(filesystem, parent_node->inode_number,
	    &parent, name, name_length, child_number,
	    type);
	if (error != 0) {
		vnode_put(child_node);
		goto rollback;
	}
	*result = child_node;
	return 0;
rollback:
	for (unsigned int i = 0; i < SFS_DIRECT; i++) {
		if (child.direct[i] != 0)
			(void)free_block(filesystem, child.direct[i]);
	}
	if (child.indirect != 0)
		(void)free_block(filesystem, child.indirect);
	(void)free_inode(filesystem, child_number);
	return error;
}

static int
sfs_read(struct vnode *vnode, uint64_t offset, void *buffer, size_t length,
	size_t *read_length)
{
	struct sfs_node *node = node_from_vnode(vnode);
	struct sfs_inode inode;
	int error = read_inode(node->filesystem, node->inode_number, &inode);

	if (error != 0)
		return error;
	error = read_inode_data(node->filesystem, node->inode_number, &inode,
	    offset, buffer, length, read_length);
	if (error == 0)
		sync_vnode(node, &inode);
	return error;
}

static int
sfs_write(struct vnode *vnode, uint64_t offset, const void *buffer,
	size_t length, size_t *write_length)
{
	struct sfs_node *node = node_from_vnode(vnode);
	struct sfs_inode inode;
	int error = read_inode(node->filesystem, node->inode_number, &inode);

	if (error != 0)
		return error;
	error = write_inode_data(node->filesystem, node->inode_number, &inode,
	    offset, buffer, length, write_length);
	if (error == 0)
		sync_vnode(node, &inode);
	return error;
}

static int
sfs_truncate(struct vnode *vnode, uint64_t size)
{
	struct sfs_node *node = node_from_vnode(vnode);
	struct silliconfs *filesystem = node->filesystem;
	struct sfs_inode inode;
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint8_t table[SILLICONFS_BLOCK_SIZE];
	int error = read_inode(filesystem, node->inode_number, &inode);

	if (error != 0)
		return error;
	if ((inode.mode & SFS_MODE_TYPE) != SFS_MODE_REGULAR)
		return -EISDIR;
	if (size > SILLICONFS_MAX_FILE_SIZE)
		return -EOVERFLOW;
	if (size < inode.size) {
		uint32_t keep_blocks = (uint32_t)(size / SILLICONFS_BLOCK_SIZE +
		    (size % SILLICONFS_BLOCK_SIZE != 0));

		if (size % SILLICONFS_BLOCK_SIZE != 0) {
			uint32_t physical;
			error = map_block(filesystem, node->inode_number, &inode,
			    (uint32_t)(size / SILLICONFS_BLOCK_SIZE), false, &physical);
			if (error != 0)
				return error;
			if (physical != 0) {
				error = read_block(filesystem, physical, block);
				if (error != 0)
					return error;
				memset(block + size % SILLICONFS_BLOCK_SIZE, 0,
				    SILLICONFS_BLOCK_SIZE -
				    (size_t)(size % SILLICONFS_BLOCK_SIZE));
				error = write_block(filesystem, physical, block);
				if (error != 0)
					return error;
			}
		}
		for (uint32_t i = keep_blocks; i < SFS_DIRECT; i++) {
			if (inode.direct[i] != 0) {
				error = free_block(filesystem, inode.direct[i]);
				if (error != 0)
					return error;
				inode.direct[i] = 0;
			}
		}
		if (inode.indirect != 0) {
			bool any = false;

			error = read_block(filesystem, inode.indirect, table);
			if (error != 0)
				return error;
			for (uint32_t i = 0; i < SFS_INDIRECT_COUNT; i++) {
				uint32_t logical = SFS_DIRECT + i;
				uint32_t physical = get_le32(table + i * 4);

				if (physical != 0 && logical >= keep_blocks) {
					error = free_block(filesystem, physical);
					if (error != 0)
						return error;
					put_le32(table + i * 4, 0);
				} else if (physical != 0) {
					any = true;
				}
			}
			if (any) {
				error = write_block(filesystem, inode.indirect, table);
				if (error != 0)
					return error;
			} else {
				error = free_block(filesystem, inode.indirect);
				if (error != 0)
					return error;
				inode.indirect = 0;
			}
		}
		if (inode.double_indirect != 0) {
			bool any_level = false;

			error = read_block(filesystem, inode.double_indirect, block);
			if (error != 0)
				return error;
			for (uint32_t level = 0; level < SFS_INDIRECT_COUNT;
			    level++) {
				uint32_t table_number =
				    get_le32(block + level * 4);
				bool any = false;

				if (table_number == 0)
					continue;
				error = read_block(filesystem, table_number, table);
				if (error != 0)
					return error;
				for (uint32_t i = 0; i < SFS_INDIRECT_COUNT;
				    i++) {
					uint32_t logical = SFS_DOUBLE_START +
					    level * SFS_INDIRECT_COUNT + i;
					uint32_t physical =
					    get_le32(table + i * 4);

					if (physical != 0 &&
					    logical >= keep_blocks) {
						error = free_block(filesystem,
						    physical);
						if (error != 0)
							return error;
						put_le32(table + i * 4, 0);
					} else if (physical != 0) {
						any = true;
					}
				}
				if (any) {
					error = write_block(filesystem,
					    table_number, table);
					if (error != 0)
						return error;
					any_level = true;
				} else {
					error = free_block(filesystem,
					    table_number);
					if (error != 0)
						return error;
					put_le32(block + level * 4, 0);
				}
			}
			if (any_level) {
				error = write_block(filesystem,
				    inode.double_indirect, block);
				if (error != 0)
					return error;
			} else {
				error = free_block(filesystem,
				    inode.double_indirect);
				if (error != 0)
					return error;
				inode.double_indirect = 0;
			}
		}
	}
	inode.size = size;
	error = write_inode(filesystem, node->inode_number, &inode);
	if (error == 0)
		sync_vnode(node, &inode);
	return error;
}

static int
sfs_readdir(struct vnode *vnode, uint64_t index, struct vfs_dirent *entry)
{
	struct sfs_node *node = node_from_vnode(vnode);
	struct sfs_inode directory;
	uint8_t block[SILLICONFS_BLOCK_SIZE];
	uint64_t current = 0;
	int error;

	if (vnode->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (entry == NULL)
		return -EINVAL;
	error = read_inode(node->filesystem, node->inode_number, &directory);
	if (error != 0)
		return error;
	for (uint32_t logical = 0; logical < directory.size / SILLICONFS_BLOCK_SIZE;
	    logical++) {
		uint32_t physical;
		error = read_logical_block(node->filesystem, &directory, logical, block,
		    &physical);
		if (error != 0 || physical == 0)
			return -EIO;
		for (uint32_t offset = 0; offset < SILLICONFS_BLOCK_SIZE;) {
			const uint8_t *record = block + offset;
			uint16_t length = get_le16(record + 4);
			uint8_t name_length = record[6];

			if (length < SFS_DIR_HEADER ||
			    length > SILLICONFS_BLOCK_SIZE - offset ||
			    length % 4 != 0 ||
			    (name_length == 0 && get_le32(record) != 0) ||
			    (name_length != 0 && length <
			    ((SFS_DIR_HEADER + name_length + 3U) & ~3U)))
				return -EIO;
			if (get_le32(record) != 0 && current++ == index) {
				struct sfs_inode target;
				uint32_t number = get_le32(record);

				error = read_inode(node->filesystem, number, &target);
				if (error != 0)
					return error;
				memset(entry, 0, sizeof(*entry));
				entry->inode = number;
				entry->type = sfs_vnode_type(target.mode);
				memcpy(entry->name, record + SFS_DIR_HEADER, name_length);
				return 1;
			}
			offset += length;
		}
	}
	return 0;
}

int
silliconfs_mount(const struct silliconfs_device *device, struct vnode **root)
{
	struct silliconfs *filesystem;
	struct vnode *root_node;
	int error;

	if (device == NULL || root == NULL || device->block_count == 0 ||
	    device->read_block == NULL || device->write_block == NULL)
		return -EINVAL;
	*root = NULL;
	filesystem = kheap_alloc(sizeof(*filesystem));
	if (filesystem == NULL)
		return -ENOMEM;
	memset(filesystem, 0, sizeof(*filesystem));
	filesystem->device = *device;
	filesystem->super.total_blocks = device->block_count;
	error = load_superblock(filesystem);
	if (error == 0) {
		size_t refs_size = ((size_t)filesystem->super.inode_count + 1U) *
		    sizeof(*filesystem->inode_vnodes);
		size_t unlinked_size = (size_t)filesystem->super.inode_count + 1U;
		filesystem->inode_vnodes = kheap_alloc(refs_size);
		filesystem->inode_unlinked = kheap_alloc(unlinked_size);
		if (filesystem->inode_vnodes == NULL ||
		    filesystem->inode_unlinked == NULL)
			error = -ENOMEM;
		else {
			memset(filesystem->inode_vnodes, 0, refs_size);
			memset(filesystem->inode_unlinked, 0, unlinked_size);
		}
	}
	if (error == 0) {
		struct sfs_validation_cache *cache = kheap_alloc(sizeof(*cache));
		if (cache == NULL) {
			error = -ENOMEM;
		} else {
			for (unsigned int i = 0; i < 3; i++)
				cache->slots[i].block = 0;
			filesystem->validation_cache = cache;
			error = validate_filesystem(filesystem);
			filesystem->validation_cache = NULL;
			(void)kheap_free(cache);
		}
	}
	if (error != 0) {
		(void)kheap_free(filesystem->inode_vnodes);
		(void)kheap_free(filesystem->inode_unlinked);
		(void)kheap_free(filesystem);
		return error;
	}
	error = make_node(filesystem, SFS_ROOT_INODE, &root_node);
	if (error != 0) {
		(void)kheap_free(filesystem->inode_vnodes);
		(void)kheap_free(filesystem->inode_unlinked);
		(void)kheap_free(filesystem);
		return error;
	}
	*root = root_node;
	return 0;
}
