#include "stage.h"
#include "boot.h"
#include <assert.h>
#include <string.h>
#include "kernel/driver_api.h"

#include <stdio.h>
#include <stdlib.h>
#include "test_memory.h"

static uint8_t *image;
static size_t image_size;

int module_init(void);

static struct pci_device_info card = {
	.vendor_id = 0x8086, .device_id = 0x7740, .header_type = 0x80,
	.class_code = 2, .subclass = 0x80, .device = 20, .function = 3,
	.command = 2
};
static uint32_t subsystem = 0x00748086;
static uint32_t csr[IWL_BOOT_BAR_BYTES / 4] = {
	[0x28 / 4] = 0x461, [0x9c / 4] = 0x10a100
};
static const char *bootargs = "";
static uint16_t command;
static unsigned int writable_maps, command_writes;
static bool simulate_boot;
static bool omit_echo_reply;
static unsigned int claims, releases, unmaps;
static bool duplicate, map_failed;
static char log_text[512];

uint32_t kernel_driver_api_version(void) { return KERNEL_DRIVER_API_VERSION; }
const char *kernel_info_bootargs(void) { return bootargs; }
uint64_t timer_monotonic_ns(void)
{
	static uint64_t now;
	if (simulate_boot) {
		if (csr[0x024 / 4] & (1U << 29)) {
			csr[0x024 / 4] |= 1U << 28;
		} else if (!(csr[0] & 2)) {
			assert(!(command & 4));
			csr[0x024 / 4] |= (1U << 20) | (1U << 27);
			csr[0x008 / 4] = 0;
		} else if (!csr[0x460 / 4]) {
			assert(command & 4);
			csr[0x008 / 4] = 1;
		} else {
			uint64_t rx_head;
			memcpy(&rx_head, memory + csr[0x118 / 4] + 16, sizeof(rx_head));
			struct iwl_queue_memory *q = (void *)(memory + rx_head -
			    offsetof(struct iwl_queue_memory, rx_head));
			if (csr[0x460 / 4] == ((512U << 16) | IWL_RX_INITIAL)) {
				q->data[0][0] = 148;
				q->data[0][4] = 1;
				q->data[0][8] = 0xfe;
				q->data[0][9] = 0xca;
				q->data[0][12] = 100;
				q->used_rx[0].id = 1;
				q->rx_head = 1;
			} else if (!omit_echo_reply) {
				assert(csr[0x460 / 4] == 1 && q->rx_head == 1);
				const struct iwl_cmd_desc *desc = &q->commands[0];
				const uint8_t *request = memory + desc->tb[0].address;
				assert(desc->count == 1 && desc->tb[0].length == 12);
				assert(request == q->first_command);
				q->data[1][0] = 8;
				memcpy(q->data[1] + 4, request, 4);
				memcpy(q->data[1] + 8, request + 8, 4);
				q->used_rx[1].id = 2;
				q->rx_head = 2;
			}
		}
	}
	return now += 1000000;
}
static unsigned int requests;
void klog_u64(uint64_t value) { (void)value; }

bool kernel_driver_firmware(const char *name, driver_firmware_consumer consume,
    void *context)
{
	assert(strcmp(name, IWL_FW_NAME) == 0 && releases == claims);
	requests++;
	if (image)
		return consume(image, image_size, context);
	return consume((const uint8_t *)"bad", 3, context);
}

void klog(const char *s)
{
	assert(strlen(log_text) + strlen(s) < sizeof(log_text));
	strcat(log_text, s);
}

bool pci_enumerate(pci_device_callback callback, void *ctx)
{
	log_text[0] = 0;
	return callback(&card, ctx) && (!duplicate || callback(&card, ctx));
}

bool pci_config_read(uint16_t segment, uint8_t bus, uint8_t device,
    uint8_t function, uint16_t offset, unsigned int width, uint32_t *value)
{
	assert(!segment && !bus && device == 20 && function == 3);
	if (offset == 4 && width == 16)
		*value = command;
	else {
		assert(offset == 0x2c && width == 32);
		*value = subsystem;
	}
	return true;
}

bool pci_config_write(uint16_t segment, uint8_t bus, uint8_t device,
    uint8_t function, uint16_t offset, unsigned int width, uint32_t value)
{
	assert(!segment && !bus && device == 20 && function == 3);
	assert(offset == 4 && width == 16 && releases < claims);
	command_writes++;
	command = value;
	return true;
}

bool pci_device_claim(const struct pci_device_info *pci, struct pci_device_lease *d)
{
	assert(pci->device_id == card.device_id);
	d->generation = ++claims;
	return true;
}

bool pci_bar_probe_size(const struct pci_device_lease *d, unsigned int index,
    struct pci_bar_resource *bar)
{
	assert(d->generation == claims && index == 0);
	*bar = (struct pci_bar_resource){.type = PCI_BAR_MEMORY64,
	    .base = 0x4019274000ULL, .aperture_size = 16384};
	return true;
}

bool pci_mmio_map_readonly(const struct pci_device_lease *d,
    const struct pci_bar_resource *bar, uint64_t offset, size_t length,
    struct pci_mmio_lease *mapping)
{
	assert(d->generation == claims && bar->base == 0x4019274000ULL);
	assert(offset == 0 && length == 0xa0);
	mapping->generation = claims;
	return !map_failed;
}

bool pci_mmio_map(const struct pci_device_lease *d,
    const struct pci_bar_resource *bar, uint64_t offset, size_t length,
    struct pci_mmio_lease *mapping)
{
	assert(d->generation == claims && bar->base == 0x4019274000ULL);
	assert(offset == 0 && length == sizeof(csr));
	writable_maps++;
	mapping->generation = claims;
	return true;
}

bool pci_mmio_lease_address(const struct pci_mmio_lease *mapping, volatile void **p)
{
	assert(mapping->generation == claims);
	*p = csr;
	return true;
}

bool pci_mmio_release(struct pci_mmio_lease *mapping)
{
	assert(mapping->generation == claims && releases < claims);
	unmaps++;
	return true;
}

bool pci_device_release(struct pci_device_lease *d)
{
	assert(d->generation == claims);
	releases++;
	return true;
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	subsystem++;
	assert(module_init() != 0);
	subsystem--;
	card.subclass = 0;
	assert(module_init() != 0);
	card.subclass = 0x80;
	duplicate = true;
	assert(module_init() != 0);
	duplicate = false;
	card.command = 0;
	assert(module_init() != 0 && claims == 0);
	card.command = 2;
	map_failed = true;
	assert(module_init() != 0 && releases == 1 && unmaps == 0);
	map_failed = false;
	assert(module_init() == 0 && releases == 2 && unmaps == 1);
	assert(strstr(log_text, "HW_REV=0x00000461 HW_RF_ID=0x0010a100"));
	assert(requests == 1 && strstr(log_text, "invalid or unsupported"));
	csr[0x28 / 4] = UINT32_MAX;
	assert(module_init() != 0 && releases == 3 && unmaps == 2 && requests == 1);

	csr[0x28 / 4] = 0x461;
	FILE *file = fopen(argv[1], "rb");
	assert(file && fseek(file, 0, SEEK_END) == 0);
	long length = ftell(file);
	assert(length > 0);
	rewind(file);
	image_size = (size_t)length;
	image = malloc(image_size);
	assert(image && fread(image, 1, image_size, file) == image_size);
	fclose(file);
	assert(module_init() == 0 && strstr(log_text, "DMA unavailable"));
	struct dma_boot_contract contract = {
		.requested_revision_honored = true,
		.loaded_base_revision = DMA_REQUIRED_LIMINE_BASE_REVISION
	};
	assert(dma_init(&contract));
	for (fail_at = 0; fail_at < 6; fail_at++) {
		assert(module_init() == 0 && strstr(log_text, "could not prepare"));
		assert(!live && next == 4096 && releases == claims);
	}
	assert(module_init() == 0 && strstr(log_text, "context v2 prepared and released"));
	assert(!live && next == 4096 && releases == claims);
	bootargs = "no-iwl-selfload iwl-selfload-extra";
	assert(module_init() == 0 && !writable_maps && !command_writes);
	bootargs = "quiet\tiwl-selfload debug";
	assert(module_init() == 0 && strstr(log_text, "controller setup failed"));
	assert(writable_maps == 1 && command_writes == 2 && command == 0x402);
	assert(!csr[0x118 / 4] && !live && releases == claims);
	simulate_boot = true;
	assert(module_init() == 0 && strstr(log_text, "firmware ALIVE "));
	assert(strstr(log_text, "ECHO_CMD response verified"));
	assert(writable_maps == 2 && command_writes == 5 && command == 0x402);
	assert(!live && next == 4096 && releases == claims);
	csr[0] = 0;
	csr[0x024 / 4] = 0;
	csr[0x460 / 4] = 0;
	omit_echo_reply = true;
	assert(module_init() == 0 && strstr(log_text, "ECHO_CMD response timeout"));
	assert(writable_maps == 3 && command_writes == 8 && command == 0x402);
	assert(!live && next == 4096 && releases == claims);
	free(image);
}
