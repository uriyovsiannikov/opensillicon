#include "context.h"

/* Intel iwl-context-info-v2.h. All fields are little endian on x86.
 * Command and completion ring addresses are only dword aligned. */
struct context_v2 {
	uint16_t version, size;
	uint32_t config;
	uint64_t info, rx_head, tx_tail, rx_tail, tx_head;
	uint16_t rx_indices, tx_indices;
	uint64_t commands, completions;
	uint16_t command_size, completion_size;
	uint8_t optional[16];
	uint64_t scratch;
	uint32_t scratch_bytes, reserved;
} __attribute__((packed));

struct scratch_v2 {
	uint16_t mac_id, version, dwords, reserved;
	uint32_t flags, extended_flags;
	uint8_t pnvm[16], monitor[16];
	uint64_t free_rx;
	uint8_t reserved_rx[4], power[16], step[8], analog[8], padding[32];
	struct iwl_dram_map map;
	uint64_t fseq[8];
} __attribute__((packed));

struct boot_pages {
	struct context_v2 context;
	_Alignas(4096) struct scratch_v2 scratch;
	_Alignas(4096) uint8_t info[4096];
};

_Static_assert(sizeof(struct context_v2) == 104, "IPC context v2");
_Static_assert(offsetof(struct context_v2, commands) == 52, "MTR offset");
_Static_assert(offsetof(struct context_v2, scratch) == 88, "scratch address");
_Static_assert(offsetof(struct scratch_v2, map) == 124, "DRAM map");
_Static_assert(sizeof(struct scratch_v2) == 1724, "peripheral scratch");
_Static_assert(sizeof(struct boot_pages) == 12288, "boot DMA size");

bool
iwl_context_init(struct iwl_context *ctx, uint16_t mac_id,
    const struct iwl_stage *stage, const struct iwl_queues *queues)
{
	if (!ctx || ctx->buffer.generation || !mac_id || !stage ||
	    !stage->iml_address || !queues || !queues->base ||
	    !dma_alloc(sizeof(struct boot_pages), 4096, 32, &ctx->buffer))
		return false;
	struct dma_buffer_info info;
	if (!dma_buffer_query(ctx->buffer, &info) || !info.device_address ||
	    !info.cpu_virtual_address || info.requested_size < sizeof(struct boot_pages)) {
		iwl_context_release(ctx);
		return false;
	}
	ctx->address = info.device_address;
	struct boot_pages *pages = info.cpu_virtual_address;
	struct context_v2 *c = &pages->context;
	struct scratch_v2 *s = &pages->scratch;
	c->info = ctx->address + offsetof(struct boot_pages, info);
	c->tx_tail = c->info + 2048;
	c->rx_tail = c->info + 3072;
	c->rx_head = queues->base + offsetof(struct iwl_queue_memory, rx_head);
	c->commands = queues->base + offsetof(struct iwl_queue_memory, commands);
	c->completions = queues->base + offsetof(struct iwl_queue_memory, used_rx);
	c->command_size = __builtin_ctz(IWL_CMD_COUNT) - 3;
	c->completion_size = __builtin_ctz(IWL_RX_COUNT);
	c->scratch = ctx->address + offsetof(struct boot_pages, scratch);
	/* Without extended FSEQ, advertise only the common map to IPC. */
	c->scratch_bytes = offsetof(struct scratch_v2, fseq);
	s->mac_id = mac_id;
	s->dwords = sizeof(*s) / 4;
	/* 4 KiB receive buffers, message transfer ring, 256-byte commands. */
	s->flags = (1U << 16) | (1U << 17) | (3U << 18);
	s->free_rx = queues->base + offsetof(struct iwl_queue_memory, free_rx);
	for (unsigned int i = 0; i < 64; i++) {
		s->map.umac[i] = stage->map.umac[i];
		s->map.lmac[i] = stage->map.lmac[i];
		s->map.paging[i] = stage->map.paging[i];
	}
	return true;
}

bool
iwl_context_release(struct iwl_context *ctx)
{
	if (!ctx || (ctx->buffer.generation && !dma_free(ctx->buffer)))
		return false;
	*ctx = (struct iwl_context){0};
	return true;
}
