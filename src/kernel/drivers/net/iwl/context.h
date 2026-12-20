#ifndef IWL_CONTEXT_H
#define IWL_CONTEXT_H

#include "queues.h"
#include "stage.h"

struct iwl_context {
	struct dma_buffer buffer;
	uint64_t address;
};

bool iwl_context_init(struct iwl_context *ctx, uint16_t mac_id,
    const struct iwl_stage *stage, const struct iwl_queues *queues);
bool iwl_context_release(struct iwl_context *ctx);

#endif
