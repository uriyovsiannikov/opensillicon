#ifndef IWL_STAGE_H
#define IWL_STAGE_H

#include "kernel/dma.h"
#include "firmware.h"

/* Hardware order in the common DRAM map differs from the TLV order. */
struct iwl_dram_map {
	uint64_t umac[64];
	uint64_t lmac[64];
	uint64_t paging[64];
};

struct iwl_stage {
	struct iwl_dram_map map;
	uint64_t iml_address;
	uint32_t iml_size;
	struct dma_buffer buffers[IWL_REGION_COUNT + 1];
	unsigned int allocated;
};

/* Start with a zeroed stage. DMA ownership stays with the CPU.
 * Call release after every attempt, including partial allocation failures. */
bool iwl_stage_prepare(struct iwl_stage *stage, const struct iwl_firmware *fw);
bool iwl_stage_release(struct iwl_stage *stage);

#endif
