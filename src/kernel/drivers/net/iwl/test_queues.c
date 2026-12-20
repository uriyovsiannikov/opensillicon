#include "queues.h"
#include "test_memory.h"

int
main(void)
{
	struct iwl_queues q = {0};
	struct dma_boot_contract contract = {
		.requested_revision_honored = true,
		.loaded_base_revision = DMA_REQUIRED_LIMINE_BASE_REVISION
	};
	assert(dma_init(&contract));
	assert(!iwl_queues_init(&q) && !live);
	fail_at = 1;
	assert(iwl_queues_init(&q) && live == 1);
	assert(!iwl_queues_init(&q));
	assert(q.base == 4096 && (void *)q.cpu == memory + q.base);
	assert(!q.cpu->rx_head);
	for (unsigned int i = 0; i < IWL_RX_COUNT; i++) {
		const struct iwl_rx_desc *desc = &q.cpu->free_rx[i];
		assert(desc->id == i + 1 && !(desc->address & 4095));
		assert(memory + desc->address == q.cpu->data[i]);
		assert(!q.cpu->used_rx[i].id);
	}
	for (size_t i = 0; i < sizeof(q.cpu->commands); i++)
		assert(!((uint8_t *)q.cpu->commands)[i]);
	assert(iwl_queues_release(&q) && !live && !q.cpu);
	assert(iwl_queues_release(&q));
}
