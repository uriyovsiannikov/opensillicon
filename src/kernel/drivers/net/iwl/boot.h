#ifndef IWL_BOOT_H
#define IWL_BOOT_H

#include "context.h"

struct iwl_boot {
	struct dma_buffer buffers[IWL_REGION_COUNT + 3];
	unsigned int owned;
};

/* Requires an idle, initialized controller with load interrupts configured,
 * and a writable BAR0. Keep the boot object and allocations until DMA stops. */
bool iwl_boot_kick(struct iwl_boot *boot, volatile uint32_t *bar, size_t bytes,
    const struct iwl_stage *stage, const struct iwl_queues *queues,
    const struct iwl_context *ctx);
/* Caller must independently confirm hardware quiescence. Neither a timeout
 * nor ALIVE indicates that the device has stopped accessing these buffers. */
bool iwl_boot_reclaim_stopped(struct iwl_boot *boot);

#endif
