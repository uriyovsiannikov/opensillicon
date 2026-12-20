#ifndef IWL_FIRMWARE_H
#define IWL_FIRMWARE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IWL_FW_NAME "iwlwifi-bz-b0-hr-b0-100.ucode"
#define IWL_SECTION_LIMIT 32U

enum iwl_region { IWL_LMAC, IWL_UMAC, IWL_PAGING, IWL_REGION_COUNT };

struct iwl_section {
	const uint8_t *data;
	uint32_t size;
	uint32_t destination;
};

/* Section views borrow the caller's image and are valid only on success. */
struct iwl_firmware {
	uint32_t major, minor, patch;
	uint8_t alive_version;
	const uint8_t *iml;
	uint32_t iml_size;
	unsigned int count[IWL_REGION_COUNT];
	struct iwl_section sections[IWL_REGION_COUNT][IWL_SECTION_LIMIT];
};

bool iwl_parse_firmware(const uint8_t *image, size_t size, struct iwl_firmware *fw);

#endif
