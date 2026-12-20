/* Read-only FAT32 lookup for the Arch unified kernel image. */
#include <stdint.h>
#include <string.h>
#include "../storage/storage.h"

struct fat {
	const struct storage_io *io;
	uint32_t start, data, clusters, spc;
	uint8_t sector[4096];
};

static uint16_t
le16(const uint8_t *p)
{
	return p[0] | (uint16_t)p[1] << 8;
}

static uint32_t
le32(const uint8_t *p)
{
	return le16(p) | (uint32_t)le16(p + 2) << 16;
}

static int
read_sector(struct fat *fs, uint64_t lba)
{
	return !fs->io->read(fs->io->context, lba * fs->io->sector,
	    fs->sector, fs->io->sector);
}

static int
valid(const struct fat *fs, uint32_t cluster)
{
	return cluster >= 2 && cluster - 2 < fs->clusters;
}

static uint64_t
first(const struct fat *fs, uint32_t cluster)
{
	return fs->data + (uint64_t)(cluster - 2) * fs->spc;
}

static uint8_t
checksum(const uint8_t *alias)
{
	uint8_t sum = 0;
	for (unsigned i = 0; i < 11; i++)
		sum = ((sum & 1) << 7) + (sum >> 1) + alias[i];
	return sum;
}

/* arch-linux.efi spans two VFAT long-name entries in reverse order. */
static int
arch_fragment(const uint8_t *entry, unsigned index)
{
	static const char name[] = "arch-linux.efi";
	static const uint8_t pos[] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
	for (unsigned i = 0; i < 13; i++) {
		unsigned j = 13 * index + i;
		uint16_t value = le16(entry + pos[i]);
		if (value >= 'A' && value <= 'Z')
			value += 'a' - 'A';
		if (value != (j < sizeof(name) ? (uint16_t)name[j] : 0xffff))
			return 0;
	}
	return 1;
}

static uint32_t
lookup(struct fat *fs, uint32_t cluster, const char *directory)
{
	unsigned fragments = 0;
	uint8_t sum = 0;
	/* Bound corrupt or cyclic directory chains to 1 MiB. */
	unsigned budget = 1048576 / fs->io->sector;
	while (valid(fs, cluster)) {
		for (unsigned s = 0; s < fs->spc; s++) {
			if (!budget-- || !read_sector(fs, first(fs, cluster) + s))
				return 0;
			for (unsigned i = 0; i < fs->io->sector; i += 32) {
				const uint8_t *e = fs->sector + i;
				if (!e[0])
					return 0;
				if (e[11] == 15) {
					if (e[0] == 0x42 && arch_fragment(e, 1)) {
						sum = e[13];
						fragments = 1;
					} else if (fragments == 1 && e[0] == 1 &&
					    e[13] == sum && arch_fragment(e, 0))
						fragments = 2;
					else
						fragments = 0;
					continue;
				}
				int match = directory ?
				    (e[11] & 16) && !memcmp(e, directory, 11) :
				    !(e[11] & 16) && fragments == 2 && checksum(e) == sum &&
				    le32(e + 28) >= 512;
				fragments = 0;
				if (match && e[0] != 0xe5 && !(e[11] & 8)) {
					uint32_t next = (uint32_t)le16(e + 20) << 16 | le16(e + 26);
					return valid(fs, next) ? next : 0;
				}
			}
		}
		unsigned per_sector = fs->io->sector / 4;
		if (!read_sector(fs, fs->start + cluster / per_sector))
			return 0;
		cluster = le32(fs->sector + (cluster % per_sector) * 4) & 0x0fffffff;
	}
	return 0;
}

int
esp_has_arch(const struct storage_io *io)
{
	struct fat fs = {.io = io};
	const uint8_t *b = fs.sector;
	if ((io->sector != 512 && io->sector != 4096) || !read_sector(&fs, 0) ||
	    le16(b + 510) != 0xaa55 || le16(b + 11) != io->sector ||
	    le16(b + 17) || le16(b + 22))
		return 0;
	fs.spc = b[13];
	fs.start = le16(b + 14);
	uint32_t total = le32(b + 32), fat = le32(b + 36);
	uint64_t data = fs.start + (uint64_t)b[16] * fat;
	if (!fs.start || !b[16] || !fs.spc || (fs.spc & (fs.spc - 1)) ||
	    data >= total || total > io->bytes / io->sector)
		return 0;
	fs.data = data;
	fs.clusters = (total - fs.data) / fs.spc;
	if (fs.clusters > 0x0ffffff5 || fs.clusters + 2 > (uint64_t)fat * io->sector / 4)
		return 0;
	uint32_t efi = lookup(&fs, le32(b + 44), "EFI        ");
	uint32_t linux_dir = lookup(&fs, efi, "LINUX      ");
	uint32_t image = lookup(&fs, linux_dir, NULL);
	if (!image || !read_sector(&fs, first(&fs, image)) || memcmp(b, "MZ", 2))
		return 0;
	uint32_t pe = le32(b + 60);
	return pe <= 512 - 96 && !memcmp(b + pe, "PE\0\0", 4) &&
	    le16(b + pe + 4) == 0x8664 && le16(b + pe + 24) == 0x20b &&
	    le16(b + pe + 92) == 10;
}
