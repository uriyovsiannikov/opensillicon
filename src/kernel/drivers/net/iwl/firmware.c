#include "firmware.h"

/* Intel iwlwifi fw/file.h and fw/img.h, unified runtime TLV format. */
#define IWL_MAGIC 0x0a4c5749U
#define IWL_HEADER_SIZE 88U
#define TLV_SEC_RT 19U
#define TLV_FW_VERSION 36U
#define TLV_CMD_VERSIONS 48U
#define TLV_IML 52U
#define CPU_SEPARATOR 0xffffccccU
#define PAGING_SEPARATOR 0xaaaabbbbU

static uint32_t
le32(const uint8_t *p)
{
	return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
	    (uint32_t)p[3] << 24;
}

bool
iwl_parse_firmware(const uint8_t *image, size_t size, struct iwl_firmware *fw)
{
	if (!image || !fw || size < IWL_HEADER_SIZE || le32(image) != 0 ||
	    le32(image + 4) != IWL_MAGIC)
		return false;
	for (unsigned int i = 0; i < IWL_REGION_COUNT; i++)
		fw->count[i] = 0;
	enum iwl_region region = IWL_LMAC;
	bool version = false;
	fw->iml = NULL;
	fw->alive_version = 0;
	fw->iml_size = 0;
	size_t pos = IWL_HEADER_SIZE;
	while (pos < size) {
		if (size - pos < 8)
			return false;
		uint32_t type = le32(image + pos);
		uint32_t len = le32(image + pos + 4);
		pos += 8;
		size_t padding = (4U - len) & 3U;
		if (len > size - pos || padding > size - pos - len)
			return false;
		const uint8_t *p = image + pos;
		pos += (size_t)len + padding;
		if (type == TLV_FW_VERSION) {
			if (version || len != 12 || le32(p) != 100)
				return false;
			fw->major = le32(p);
			fw->minor = le32(p + 4);
			fw->patch = le32(p + 8);
			version = true;
		}
		if (type == TLV_CMD_VERSIONS) {
			if (len % 4)
				return false;
			/* Each entry is opcode, group, command version, notification version. */
			for (size_t j = 0; j < len; j += 4) {
				if (p[j] == 1 && p[j + 1] == 0) {
					if (fw->alive_version || !p[j + 3])
						return false;
					fw->alive_version = p[j + 3];
				}
			}
		}
		if (type == TLV_IML) {
			if (fw->iml || !len || len > 65536U)
				return false;
			fw->iml = p;
			fw->iml_size = len;
		}
		if (type != TLV_SEC_RT)
			continue;
		if (len <= 4)
			return false;
		uint32_t addr = le32(p);
		if (addr == CPU_SEPARATOR || addr == PAGING_SEPARATOR) {
			if (len != 8 || !fw->count[region] ||
			    region != (addr == CPU_SEPARATOR ? IWL_LMAC : IWL_UMAC))
				return false;
			region++;
			continue;
		}
		if (fw->count[region] >= IWL_SECTION_LIMIT ||
		    len - 4 > 32768U || addr > UINT32_MAX - (len - 5))
			return false;
		struct iwl_section *section =
		    &fw->sections[region][fw->count[region]++];
		section->destination = addr;
		section->data = p + 4;
		section->size = len - 4;
	}
	return version && fw->iml && region == IWL_PAGING && fw->count[IWL_PAGING] != 0;
}
