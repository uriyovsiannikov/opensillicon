#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "stage.h"
#include "kernel/pmm.h"
#include "kernel/vmm.h"

/* Real kernel DMA allocator over a small, deterministic physical arena. */
static _Alignas(4096) uint8_t memory[4 * 1024 * 1024];
static size_t next = 4096;
static unsigned int live, fail_at;

uint64_t vmm_hhdm_offset(void) { return (uintptr_t)memory; }
uint64_t pmm_total_pages(void) { return sizeof(memory) / 4096; }

bool
pmm_alloc_contiguous(size_t pages, size_t alignment, uint64_t limit,
    uint64_t *address)
{
	assert(alignment == 1 && limit == (1ULL << 32));
	if (live == fail_at)
		return false;
	*address = next;
	next += pages * 4096;
	assert(next <= sizeof(memory));
	live++;
	return true;
}

bool
pmm_free_contiguous(uint64_t address, size_t pages)
{
	assert(live && address + pages * 4096 == next);
	next = address;
	live--;
	return true;
}

int
main(int argc, char **argv)
{
	assert(argc == 2);
	FILE *f = fopen(argv[1], "rb");
	assert(f && fseek(f, 0, SEEK_END) == 0);
	long length = ftell(f);
	assert(length > 0);
	rewind(f);
	uint8_t *image = malloc(length);
	assert(image && fread(image, 1, length, f) == (size_t)length);
	fclose(f);
	struct iwl_firmware fw;
	struct iwl_stage stage = {0};
	assert(iwl_parse_firmware(image, length, &fw));
	assert(!iwl_stage_prepare(&stage, &fw));
	struct dma_boot_contract contract = {
		.requested_revision_honored = true,
		.loaded_base_revision = DMA_REQUIRED_LIMINE_BASE_REVISION
	};
	assert(dma_init(&contract));
	for (fail_at = 0; fail_at < 4; fail_at++) {
		assert(!iwl_stage_prepare(&stage, &fw));
		assert(live == fail_at && iwl_stage_release(&stage));
		assert(!live && next == 4096);
	}
	assert(iwl_stage_prepare(&stage, &fw) && live == 4);
	assert(!iwl_stage_prepare(&stage, &fw));
	assert(stage.iml_size == fw.iml_size);
	assert(!memcmp(memory + stage.iml_address, fw.iml, fw.iml_size));
	const uint64_t *maps[] = { stage.map.lmac, stage.map.umac, stage.map.paging };
	for (unsigned int r = 0; r < IWL_REGION_COUNT; r++) {
		for (unsigned int i = 0; i < fw.count[r]; i++) {
			const struct iwl_section *s = &fw.sections[r][i];
			uint64_t addr = maps[r][i];
			assert(addr && addr % 4096 == 0 && addr + 32768 <= next);
			assert(!memcmp(memory + addr, s->data, s->size));
			for (size_t j = s->size; j < 32768; j++)
				assert(!memory[addr + j]);
		}
		for (unsigned int i = fw.count[r]; i < 64; i++)
			assert(!maps[r][i]);
	}
	printf("IML %u bytes, DMA %zu bytes in %u allocations\n",
	    stage.iml_size, next - 4096, live);
	assert(iwl_stage_release(&stage) && !live && !stage.iml_address);
	free(image);
}
