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

static uint32_t
read32(const uint8_t *p)
{
	return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
	    (uint32_t)p[3] << 24;
}

enum iwl_alive_result
iwl_find_alive(const struct iwl_queues *q, uint8_t version, struct iwl_alive *alive)
{
	if (!q || !q->cpu || !alive || version < 6 || version > 8)
		return IWL_ALIVE_INVALID;
	const struct iwl_queue_memory *m = q->cpu;
	unsigned int head = m->rx_head;
	if (head >= IWL_RX_COUNT)
		return IWL_ALIVE_INVALID;
	uint64_t seen[IWL_RX_COUNT / 64] = {0};
	for (unsigned int i = 0; i < head; i++) {
		const struct iwl_rx_done *done = &m->used_rx[i];
		if (!done->id || done->id > IWL_RX_COUNT || done->flags)
			return IWL_ALIVE_INVALID;
		unsigned int index = done->id - 1;
		uint64_t bit = 1ULL << (index % 64);
		if (seen[index / 64] & bit)
			return IWL_ALIVE_INVALID;
		seen[index / 64] |= bit;
		const uint8_t *p = m->data[index];
		/* RX length excludes the length word, includes the command header. */
		uint32_t length = read32(p) & 0x3fffU;
		if (length < 4 || length > IWL_RX_BYTES - 4)
			return IWL_ALIVE_INVALID;
		if (p[4] != 1 || p[5] != 0)
			continue;
		/* fw/api/alive.h: versions 6 and 7 share a 144-byte prefix. */
		if (length - 4 < (version == 8 ? 152U : 144U))
			return IWL_ALIVE_INVALID;
		uint32_t status = read32(p + 8);
		if ((status & 0xffffU) == 0xdead)
			return IWL_ALIVE_ERROR;
		if ((status & 0xffffU) != 0xcafe)
			return IWL_ALIVE_INVALID;
		alive->rfkill = (status & (1U << 16)) != 0;
		alive->major = read32(p + 12);
		alive->minor = read32(p + 16);
		return IWL_ALIVE_OK;
	}
	return IWL_ALIVE_PENDING;
}
