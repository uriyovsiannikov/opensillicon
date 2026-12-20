#include "queues.h"

_Static_assert(sizeof(struct iwl_rx_desc) == 16, "RX transfer stride");
_Static_assert(offsetof(struct iwl_rx_desc, address) == 8, "RX buffer address");
_Static_assert(sizeof(struct iwl_rx_done) == 4, "BZ completion stride");
_Static_assert(offsetof(struct iwl_queue_memory, data) % 4096 == 0, "RX pages");

bool
iwl_queues_init(struct iwl_queues *q)
{
	struct dma_buffer_info info;
	if (!q || q->buffer.generation ||
	    !dma_alloc(sizeof(*q->cpu), 4096, 32, &q->buffer))
		return false;
	if (!dma_buffer_query(q->buffer, &info) || !info.device_address ||
	    !info.cpu_virtual_address || info.requested_size < sizeof(*q->cpu)) {
		iwl_queues_release(q);
		return false;
	}
	q->base = info.device_address;
	q->cpu = info.cpu_virtual_address;
	uint64_t data = q->base + offsetof(struct iwl_queue_memory, data);
	/* DMA memory starts zeroed. ID zero is invalid. No write index is
	 * published until the controller is ready to consume descriptors. */
	for (unsigned int i = 0; i < IWL_RX_COUNT; i++) {
		q->cpu->free_rx[i].id = i + 1;
		q->cpu->free_rx[i].address = data + i * IWL_RX_BYTES;
	}
	return true;
}

bool
iwl_queues_release(struct iwl_queues *q)
{
	if (!q || (q->buffer.generation && !dma_free(q->buffer)))
		return false;
	*q = (struct iwl_queues){0};
	return true;
}
