#include "stage.h"

/* Intel iwl-context-info.h: one address per chunk of up to 32 KiB.
 * Keep paging separate because it must outlive the boot sections. */
#define CHUNK_SIZE 32768U
_Static_assert(IWL_SECTION_LIMIT <= 64, "DRAM map capacity");
_Static_assert(sizeof(struct iwl_dram_map) == 1536, "DRAM map layout");

static bool
allocate(struct iwl_stage *stage, size_t bytes, struct dma_buffer_info *info)
{
	struct dma_buffer *buffer = &stage->buffers[stage->allocated];
	/* Low memory also prevents a section crossing a 4 GiB boundary. */
	if (!dma_alloc(bytes, 4096, 32, buffer))
		return false;
	stage->allocated++;
	return dma_buffer_query(*buffer, info) && info->device_address != 0 &&
	    info->cpu_virtual_address && info->requested_size >= bytes;
}

static void
copy_bytes(uint8_t *dst, const uint8_t *src, size_t size)
{
	for (size_t i = 0; i < size; i++)
		dst[i] = src[i];
}

bool
iwl_stage_prepare(struct iwl_stage *stage, const struct iwl_firmware *fw)
{
	if (!stage || stage->allocated || !fw || !fw->iml || !fw->iml_size ||
	    !dma_identity_addressing_available())
		return false;
	uint64_t *map[] = { stage->map.lmac, stage->map.umac, stage->map.paging };
	struct dma_buffer_info info;
	for (unsigned int r = 0; r < IWL_REGION_COUNT; r++) {
		unsigned int count = fw->count[r];
		if (!count || count > IWL_SECTION_LIMIT ||
		    !allocate(stage, count * CHUNK_SIZE, &info))
			return false;
		/* dma_alloc zeroes the unused tail of each chunk. */
		for (unsigned int i = 0; i < count; i++) {
			const struct iwl_section *s = &fw->sections[r][i];
			if (!s->data || !s->size || s->size > CHUNK_SIZE)
				return false;
			size_t offset = i * CHUNK_SIZE;
			copy_bytes((uint8_t *)info.cpu_virtual_address + offset,
			    s->data, s->size);
			map[r][i] = info.device_address + offset;
		}
	}
	if (!allocate(stage, fw->iml_size, &info))
		return false;
	copy_bytes(info.cpu_virtual_address, fw->iml, fw->iml_size);
	stage->iml_address = info.device_address;
	stage->iml_size = fw->iml_size;
	return true;
}

bool
iwl_stage_release(struct iwl_stage *stage)
{
	if (!stage)
		return false;
	while (stage->allocated) {
		if (!dma_free(stage->buffers[stage->allocated - 1]))
			return false;
		stage->allocated--;
	}
	/* The freestanding module ABI does not export memset. */
	volatile uint8_t *bytes = (volatile uint8_t *)stage;
	for (size_t i = 0; i < sizeof(*stage); i++)
		bytes[i] = 0;
	return true;
}
