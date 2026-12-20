#ifndef IWL_BOOT_H
#define IWL_BOOT_H

#include "context.h"

struct iwl_boot {
	struct dma_buffer buffers[IWL_REGION_COUNT + 3];
	const struct iwl_queue_memory *rx;
	unsigned int owned;
	bool rx_published;
};

/* Requires an idle, initialized controller with load interrupts configured,
 * and a writable BAR0. Keep the boot object and allocations until DMA stops. */
bool iwl_boot_kick(struct iwl_boot *boot, volatile uint32_t *bar, size_t bytes,
    const struct iwl_stage *stage, const struct iwl_queues *queues,
    const struct iwl_context *ctx);

/* Poll BZ legacy causes after kick. Requires fresh causes and masked IRQs.
 * The controller retains ownership of DMA buffers on every return path. */
enum iwl_alive_result iwl_boot_wait_alive(struct iwl_boot *boot,
    volatile uint32_t *bar, size_t bytes, uint8_t version,
    struct iwl_alive *alive);

/* BZ transport only. Requires exclusive access to a writable BAR0.
 * On failure retain the boot object and its remaining device-owned buffers. */
bool iwl_boot_stop(struct iwl_boot *boot, volatile uint32_t *bar, size_t bytes);

#endif
