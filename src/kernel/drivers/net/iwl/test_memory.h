#ifndef IWL_TEST_MEMORY_H
#define IWL_TEST_MEMORY_H

#include <assert.h>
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

#endif
