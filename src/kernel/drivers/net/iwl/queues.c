#include "queues.h"

_Static_assert(sizeof(struct iwl_rx_desc) == 16, "RX transfer stride");
_Static_assert(offsetof(struct iwl_rx_desc, address) == 8, "RX buffer address");
_Static_assert(sizeof(struct iwl_rx_done) == 4, "BZ completion stride");
_Static_assert(sizeof(struct iwl_cmd_tb) == 10, "TFH transfer buffer");
_Static_assert(sizeof(struct iwl_cmd_desc) == 256, "TFH descriptor stride");
_Static_assert(sizeof(struct iwl_cmd_header) == 8, "wide firmware command header");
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

bool
iwl_prepare_first_command(struct iwl_queues *q, uint8_t group, uint8_t opcode,
    uint8_t version, const void *payload, size_t length)
{
	struct dma_buffer_info info;
	struct iwl_cmd_header header = {
		.opcode = opcode, .group = group, .sequence = IWL_CMD_QUEUE << 8,
		.length = length, .version = version,
	};
	if (!q || !opcode || length > IWL_CMD_FIRST_TB - sizeof(header) ||
	    (length && !payload) || !dma_buffer_query(q->buffer, &info) ||
	    !q->cpu || info.cpu_virtual_address != q->cpu ||
	    info.device_address != q->base || info.requested_size < sizeof(*q->cpu) ||
	    q->cpu->commands[0].count)
		return false;
	const uint8_t *header_bytes = (const uint8_t *)&header;
	const uint8_t *payload_bytes = payload;
	for (size_t i = 0; i < sizeof(header); i++)
		q->cpu->first_command[i] = header_bytes[i];
	for (size_t i = 0; i < length; i++)
		q->cpu->first_command[sizeof(header) + i] = payload_bytes[i];
	q->cpu->commands[0].tb[0] = (struct iwl_cmd_tb){
		.length = sizeof(header) + length,
		.address = q->base + offsetof(struct iwl_queue_memory, first_command),
	};
	q->cpu->commands[0].count = 1;
	return true;
}

static uint32_t
read32(const volatile uint8_t *p)
{
	return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
	    (uint32_t)p[3] << 24;
}

static enum iwl_rx_result
find_packet(const volatile struct iwl_queue_memory *m, unsigned int last,
    unsigned int first, uint8_t opcode, uint8_t group, int sequence,
    const volatile uint8_t **payload, size_t *payload_length)
{
	if (!m)
		return IWL_RX_INVALID;
	unsigned int head = m->rx_head;
	if (head < first || head > last || head >= IWL_RX_COUNT)
		return IWL_RX_INVALID;
	/* PCI DMA is coherent on x86. Read completion data only after the head. */
	__atomic_thread_fence(__ATOMIC_ACQUIRE);
	uint64_t seen[IWL_RX_COUNT / 64] = {0};
	for (unsigned int i = 0; i < head; i++) {
		const volatile struct iwl_rx_done *done = &m->used_rx[i];
		unsigned int id = done->id;
		if (!id || id > last || done->flags)
			return IWL_RX_INVALID;
		unsigned int index = id - 1;
		uint64_t bit = 1ULL << (index % 64);
		if (seen[index / 64] & bit)
			return IWL_RX_INVALID;
		seen[index / 64] |= bit;
		const volatile uint8_t *p = m->data[index];
		/* RX length excludes the length word, includes the command header. */
		uint32_t length = read32(p) & 0x3fffU;
		if (length < 4 || length > IWL_RX_BYTES - 4)
			return IWL_RX_INVALID;
		if (i < first || p[4] != opcode || p[5] != group)
			continue;
		if (sequence >= 0 && (p[6] | (unsigned int)p[7] << 8) != (unsigned int)sequence)
			continue;
		*payload = p + 8;
		*payload_length = length - 4;
		return IWL_RX_OK;
	}
	return IWL_RX_PENDING;
}

static enum iwl_rx_result
find_alive(const volatile struct iwl_queue_memory *m, unsigned int last,
    uint8_t version, struct iwl_alive *alive)
{
	if (!alive || version < 6 || version > 8)
		return IWL_RX_INVALID;
	const volatile uint8_t *payload;
	size_t length;
	enum iwl_rx_result result = find_packet(m, last, 0, 1, 0, -1,
	    &payload, &length);
	if (result != IWL_RX_OK)
		return result;
	/* fw/api/alive.h: versions 6 and 7 share a 144-byte prefix. */
	if (length < (version == 8 ? 152U : 144U))
		return IWL_RX_INVALID;
	uint32_t status = read32(payload);
	if ((status & 0xffffU) == 0xdead)
		return IWL_RX_ERROR;
	if ((status & 0xffffU) != 0xcafe)
		return IWL_RX_INVALID;
	alive->rfkill = (status & (1U << 16)) != 0;
	alive->major = read32(payload + 4);
	alive->minor = read32(payload + 8);
	return IWL_RX_OK;
}

enum iwl_rx_result
iwl_find_alive(const struct iwl_queues *q, uint8_t version, struct iwl_alive *alive)
{
	return find_alive(q ? q->cpu : NULL, IWL_RX_COUNT, version, alive);
}

enum iwl_rx_result
iwl_poll_alive(const struct iwl_queue_memory *q, uint8_t version,
    struct iwl_alive *alive)
{
	return find_alive(q, IWL_RX_INITIAL, version, alive);
}

enum iwl_rx_result
iwl_poll_echo(const struct iwl_queue_memory *q, unsigned int first)
{
	const volatile uint8_t *payload;
	size_t length;
	enum iwl_rx_result result = find_packet(q, IWL_RX_INITIAL, first,
	    IWL_ECHO_CMD, IWL_LONG_GROUP, IWL_CMD_QUEUE << 8, &payload, &length);
	if (result != IWL_RX_OK)
		return result;
	if (length != sizeof(uint32_t) || read32(payload) != IWL_ECHO_VALUE)
		return IWL_RX_INVALID;
	return IWL_RX_OK;
}
