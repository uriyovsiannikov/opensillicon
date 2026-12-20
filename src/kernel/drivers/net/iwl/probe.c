#include "kernel/driver_api.h"
#include "kernel/iwl_profile.h"
#include "context.h"

/* Intel iwlwifi/iwl-csr.h. These CSRs are accessible without waking the MAC. */
#define CSR_GP_CNTRL 0x024U
#define CSR_HW_REV   0x028U
#define CSR_HW_RF_ID 0x09cU

struct probe_result {
	struct pci_device_info pci;
	size_t matches;
};

static bool
find_controller(const struct pci_device_info *pci, void *context)
{
	struct probe_result *result = context;
	if (iwl_ax201_matches(pci)) {
		result->pci = *pci;
		result->matches++;
	}
	return true;
}

static void
log_register(uint32_t value)
{
	char text[] = "0x00000000";
	for (unsigned int i = 0; i < 8; i++) {
		text[9 - i] = "0123456789abcdef"[value & 15U];
		value >>= 4;
	}
	klog(text);
}

static bool
read_identity(const volatile uint32_t *csr, uint16_t *mac_id)
{
	uint32_t revision = csr[CSR_HW_REV / 4];
	uint32_t radio = csr[CSR_HW_RF_ID / 4];
	uint32_t control = csr[CSR_GP_CNTRL / 4];

	if (!revision || revision == UINT32_MAX || radio == UINT32_MAX ||
	    control == UINT32_MAX) {
		klog("iwlprobe: invalid CSR response\n");
		return false;
	}
	*mac_id = (uint16_t)revision;
	klog("iwlprobe: HW_REV=");
	log_register(revision);
	klog(" HW_RF_ID=");
	log_register(radio);
	klog(" GP_CNTRL=");
	log_register(control);
	klog("\n");
	return true;
}

static bool
probe_bar(const struct pci_device_lease *device, uint16_t *mac_id)
{
	struct pci_bar_resource bar;
	struct pci_mmio_lease mapping;
	volatile void *address;

	if (!pci_bar_probe_size(device, 0, &bar) ||
	    bar.type != PCI_BAR_MEMORY64 || bar.prefetchable ||
	    bar.aperture_size < CSR_HW_RF_ID + 4 ||
	    !pci_mmio_map_readonly(device, &bar, 0, CSR_HW_RF_ID + 4, &mapping)) {
		klog("iwlprobe: cannot validate or map BAR0\n");
		return false;
	}
	bool ok = pci_mmio_lease_address(&mapping, &address);
	if (ok)
		ok = read_identity(address, mac_id);
	else
		klog("iwlprobe: BAR0 address unavailable\n");
	if (!pci_mmio_release(&mapping)) {
		klog("iwlprobe: cannot release BAR0\n");
		return false;
	}
	return ok;
}

static bool
inspect_firmware(const uint8_t *image, size_t size, void *context)
{
	struct iwl_firmware fw;
	uint16_t mac_id = *(const uint16_t *)context;
	if (!iwl_parse_firmware(image, size, &fw)) {
		klog("iwlprobe: invalid or unsupported runtime TLVs\n");
		return false;
	}
	klog("iwlprobe: firmware API ");
	klog_u64(fw.major);
	klog(" build ");
	log_register(fw.minor);
	klog(" patch ");
	klog_u64(fw.patch);
	klog(" ALIVE version=");
	klog_u64(fw.alive_version);
	klog(" IML bytes=");
	klog_u64(fw.iml_size);
	klog(" sections LMAC=");
	klog_u64(fw.count[IWL_LMAC]);
	klog(" UMAC=");
	klog_u64(fw.count[IWL_UMAC]);
	klog(" paging=");
	klog_u64(fw.count[IWL_PAGING]);
	klog("\n");

	/* This diagnostic never publishes addresses to the controller. */
	static struct iwl_stage stage;
	if (!dma_identity_addressing_available()) {
		klog("iwlprobe: DMA unavailable under this boot contract\n");
		return true;
	}
	struct iwl_queues queues = {0};
	struct iwl_context ctx = {0};
	bool ready = iwl_stage_prepare(&stage, &fw) &&
	    iwl_queues_init(&queues) && iwl_context_init(&ctx, mac_id, &stage, &queues);
	bool released = iwl_context_release(&ctx);
	released &= iwl_queues_release(&queues);
	released &= iwl_stage_release(&stage);
	if (!released) {
		klog("iwlprobe: failed to release boot DMA buffers\n");
		return false;
	}
	klog(ready ? "iwlprobe: RX, command ring and context v2 prepared and released, radio offline\n" :
	    "iwlprobe: could not prepare boot DMA buffers\n");
	return true;
}

int
module_init(void)
{
	struct probe_result result = {0};
	struct pci_device_lease device;
	if (kernel_driver_api_version() != KERNEL_DRIVER_API_VERSION ||
	    !pci_enumerate(find_controller, &result))
		return -1;
	if (result.matches != 1) {
		klog("iwlprobe: expected one AX201 [8086:7740/8086:0074]\n");
		return -1;
	}
	klog("iwlprobe: Intel AX201 [8086:7740/8086:0074], diagnostic only\n");
	if (!(result.pci.command & 2U)) {
		klog("iwlprobe: PCI memory decoding disabled\n");
		return -1;
	}
	if (!pci_device_claim(&result.pci, &device)) {
		klog("iwlprobe: PCI claim failed\n");
		return -1;
	}
	uint16_t mac_id = 0;
	bool ok = probe_bar(&device, &mac_id);
	if (!pci_device_release(&device)) {
		klog("iwlprobe: cannot release PCI function\n");
		return -1;
	}
	if (!ok)
		return -1;
	if (!kernel_driver_firmware(IWL_FW_NAME, inspect_firmware, &mac_id))
		klog("iwlprobe: firmware unavailable or rejected: " IWL_FW_NAME "\n");
	return 0;
}
