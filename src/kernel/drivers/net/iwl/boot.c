#include "boot.h"

/* Intel v2 self-load registers, offsets from BAR0. */
#define BOOT_CTRL 0x000U
#define CONTEXT_ADDR 0x118U
#define IML_ADDR 0x120U
#define IML_SIZE 0x128U
#define AUTO_BOOT (1U << 1)

bool
iwl_boot_reclaim_stopped(struct iwl_boot *boot)
{
	if (!boot)
		return false;
	while (boot->owned) {
		if (!dma_device_complete(boot->buffers[boot->owned - 1]))
			return false;
		boot->owned--;
	}
	return true;
}

static bool
acquire(struct iwl_boot *boot, struct dma_buffer buffer, uint64_t expected)
{
	uint64_t address;
	if (!dma_device_acquire(buffer, &address))
		return false;
	boot->buffers[boot->owned++] = buffer;
	return address == expected;
}

static void
write_address(volatile uint32_t *bar, unsigned int offset, uint64_t address)
{
	bar[offset / 4] = (uint32_t)address;
	bar[offset / 4 + 1] = (uint32_t)(address >> 32);
}

bool
iwl_boot_kick(struct iwl_boot *boot, volatile uint32_t *bar, size_t bytes,
    const struct iwl_stage *stage, const struct iwl_queues *queues,
    const struct iwl_context *ctx)
{
	if (!boot || boot->owned || !bar || bytes < IML_SIZE + 4 || !stage ||
	    stage->allocated != IWL_REGION_COUNT + 1 || !stage->iml_size ||
	    !queues || !ctx || !ctx->address)
		return false;
	uint32_t control = bar[BOOT_CTRL / 4];
	if (control == UINT32_MAX || (control & AUTO_BOOT))
		return false;

	/* No MMIO writes until every address belongs to the device. */
	if (!acquire(boot, stage->buffers[IWL_LMAC], stage->map.lmac[0]) ||
	    !acquire(boot, stage->buffers[IWL_UMAC], stage->map.umac[0]) ||
	    !acquire(boot, stage->buffers[IWL_PAGING], stage->map.paging[0]) ||
	    !acquire(boot, stage->buffers[IWL_REGION_COUNT], stage->iml_address) ||
	    !acquire(boot, queues->buffer, queues->base) ||
	    !acquire(boot, ctx->buffer, ctx->address)) {
		iwl_boot_reclaim_stopped(boot);
		return false;
	}
	write_address(bar, CONTEXT_ADDR, ctx->address);
	write_address(bar, IML_ADDR, stage->iml_address);
	bar[IML_SIZE / 4] = stage->iml_size;
	bar[BOOT_CTRL / 4] = control | AUTO_BOOT;
	return true;
}
