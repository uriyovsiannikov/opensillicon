/* Read-only enumeration of boot applications on existing FAT32 ESPs. */
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include "../storage/storage.h"

struct fat {
	const struct storage_io *io;
	uint32_t start, data, clusters, spc, budget;
	uint8_t sector[4096];
	const uint8_t *uuid;
	struct esp_menu *menu;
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
	if (!fs->budget)
		return 0;
	fs->budget--;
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

struct long_name {
	char text[ESP_PATH_MAX + 1];
	uint8_t sum, pending;
	int active;
};

static void
fragment(struct long_name *name, const uint8_t *e)
{
	static const uint8_t pos[] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
	unsigned seq = e[0] & 31;
	if (e[0] & 0x40) {
		memset(name, 0, sizeof(*name));
		name->active = 1;
		name->sum = e[13];
		name->pending = seq;
	}
	if (!name->active || !seq || seq > 15 || (e[0] & 0xa0) ||
	    name->sum != e[13] || seq != name->pending || e[12] || le16(e + 26)) {
		name->active = 0;
		return;
	}
	name->pending--;
	for (unsigned i = 0; i < 13; i++) {
		uint16_t c = le16(e + pos[i]);
		unsigned j = 13 * (seq - 1) + i;
		if (c == 0 || c == 0xffff)
			continue;
		if (j >= ESP_PATH_MAX || c > 126 || c < 32 || c == '/') {
			name->active = 0;
			return;
		}
		name->text[j] = c;
	}
}

static void
short_name(char *text, const uint8_t *e)
{
	for (unsigned i = 0; i < 11; i++) {
		if (e[i] == ' ')
			continue;
		if (i == 8)
			*text++ = '.';
		*text++ = e[i];
	}
	*text = 0;
}

/* Rank unified kernels ahead of named boot managers and removable-media
 * fallbacks. Ignore unrelated EFI tools and duplicate GRUB/shim pairs. */
static int
priority(const char *path)
{
	const char *file = strrchr(path, '/') + 1;
	if (!strncasecmp(path, "/EFI/Linux/", 11))
		return 4;
	if (!strcasecmp(file, "shimx64.efi"))
		return 3;
	if (!strcasecmp(file, "grubx64.efi") || !strcasecmp(file, "systemd-bootx64.efi") ||
	    !strcasecmp(file, "bootmgfw.efi") || !strcasecmp(file, "refind_x64.efi") ||
	    !strcasecmp(file, "liminex64.efi"))
		return 2;
	return !strcasecmp(file, "bootx64.efi");
}

static uint32_t
next_cluster(struct fat *fs, uint32_t cluster)
{
	unsigned per = fs->io->sector / 4;
	if (!read_sector(fs, fs->start + cluster / per))
		return 0;
	return le32(fs->sector + (cluster % per) * 4) & 0x0fffffff;
}

static void
add(struct fat *fs, const char *path, uint32_t cluster, uint32_t size)
{
	if (!esp_valid_path(path) || size < 512 || !read_sector(fs, first(fs, cluster)))
		return;
	/* Section tables often extend past the first logical sector. */
	uint8_t b[4096];
	unsigned limit = size < sizeof(b) ? size : sizeof(b);
	if (memcmp(fs->sector, "MZ", 2))
		return;
	for (unsigned off = 0, sector = 0; off < limit; off += fs->io->sector) {
		if (sector == fs->spc) {
			cluster = next_cluster(fs, cluster);
			sector = 0;
		}
		if (off && (!valid(fs, cluster) || !read_sector(fs, first(fs, cluster) + sector)))
			return;
		memcpy(b + off, fs->sector, fs->io->sector);
		sector++;
	}
	uint32_t pe = le32(b + 60);
	if (pe > limit - 96 || memcmp(b + pe, "PE\0\0", 4) ||
	    le16(b + pe + 4) != 0x8664 || le16(b + pe + 24) != 0x20b ||
	    le16(b + pe + 92) != 10)
		return;
	int rank = priority(path);
	/* A UKI can live in an arbitrary vendor directory. */
	unsigned sections = le16(b + pe + 6);
	unsigned offset = pe + 24 + le16(b + pe + 20);
	for (unsigned i = 0; i < sections && offset + 40 <= limit; i++, offset += 40)
		if (!memcmp(b + offset, ".linux\0\0", 8))
			rank = 4;
	if (!rank)
		return;
	struct esp_menu *m = fs->menu;
	unsigned at = 0;
	for (unsigned i = 0; i < m->count; i++) {
		struct esp_entry *old = &m->entries[i];
		if (!memcmp(old->uuid, fs->uuid, 16)) {
			if (!strcasecmp(old->path, path))
				return;
			int pair = ((old->rank == 3 && rank == 2) ||
			    (rank == 3 && old->rank == 2)) &&
			    !strcasecmp(strrchr(rank == 2 ? path : old->path, '/') + 1, "grubx64.efi") &&
			    strrchr(old->path, '/') - old->path == strrchr(path, '/') - path &&
			    !strncasecmp(old->path, path, strrchr(path, '/') - path);
			if (pair || rank == 1 || old->rank == 1) {
				if (rank <= old->rank)
					return;
				m->count--;
				memmove(old, old + 1, (m->count - i) * sizeof(*old));
				break;
			}
		}
	}
	while (at < m->count && m->entries[at].rank >= rank)
		at++;
	if (m->count == ESP_ENTRY_MAX) {
		m->truncated = 1;
		if (at == m->count)
			return;
		m->count--;
	}
	memmove(m->entries + at + 1, m->entries + at,
	    (m->count - at) * sizeof(m->entries[0]));
	struct esp_entry *entry = &m->entries[at];
	*entry = (struct esp_entry){.rank = rank};
	memcpy(entry->uuid, fs->uuid, 16);
	strcpy(entry->path, path);
	m->count++;
}

static void
scan(struct fat *fs, uint32_t cluster, char *path, unsigned depth)
{
	struct long_name name = {0};
	size_t len = strlen(path);
	while (valid(fs, cluster)) {
		for (unsigned s = 0; s < fs->spc; s++) {
			uint64_t lba = first(fs, cluster) + s;
			if (!read_sector(fs, lba))
				return;
			for (unsigned i = 0; i < fs->io->sector; i += 32) {
				const uint8_t *e = fs->sector + i;
				if (!e[0])
					return;
				if (e[0] != 0xe5 && e[11] == 15) {
					fragment(&name, e);
					continue;
				}
				int lfn = name.active && !name.pending && name.sum == checksum(e);
				name.active = 0;
				if (e[0] == 0xe5 || e[0] == '.' || (e[11] & 8))
					continue;
				if (!lfn)
					short_name(name.text, e);
				size_t n = strlen(name.text);
				if (!n || len + n + 1 > ESP_PATH_MAX || strchr(name.text, '/') ||
				    (!depth && strcasecmp(name.text, "EFI")))
					continue;
				uint32_t next = (uint32_t)le16(e + 20) << 16 | le16(e + 26);
				if (!valid(fs, next))
					continue;
				path[len] = '/';
				strcpy(path + len + 1, name.text);
				if (e[11] & 16) {
					if (depth < 6)
						scan(fs, next, path, depth + 1);
				} else if (depth && n > 4 && !strcasecmp(name.text + n - 4, ".efi"))
					add(fs, path, next, le32(e + 28));
				path[len] = 0;
				if (!read_sector(fs, lba))
					return;
			}
		}
		cluster = next_cluster(fs, cluster);

	}
}

void
esp_discover(const struct storage_io *io, const uint8_t uuid[16], struct esp_menu *menu)
{
	struct fat fs = {.io = io, .uuid = uuid, .menu = menu, .budget = 4096};
	const uint8_t *b = fs.sector;
	if ((io->sector != 512 && io->sector != 4096) || !read_sector(&fs, 0) ||
	    le16(b + 510) != 0xaa55 || le16(b + 11) != io->sector ||
	    le16(b + 17) || le16(b + 22))
		return;
	fs.spc = b[13];
	fs.start = le16(b + 14);
	uint32_t total = le32(b + 32), fat = le32(b + 36);
	uint64_t data = fs.start + (uint64_t)b[16] * fat;
	if (!fs.start || !b[16] || !fs.spc || (fs.spc & (fs.spc - 1)) ||
	    data >= total || total > io->bytes / io->sector)
		return;
	fs.data = data;
	fs.clusters = (total - fs.data) / fs.spc;
	if (fs.clusters > 0x0ffffff5 || fs.clusters + 2 > (uint64_t)fat * io->sector / 4)
		return;
	char path[ESP_PATH_MAX + 1] = {0};
	scan(&fs, le32(b + 44), path, 0);
	if (!fs.budget)
		menu->truncated = 1;
}
