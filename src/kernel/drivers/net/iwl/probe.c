#include "kernel/driver_api.h"
#include "kernel/iwl_profile.h"
#include "kernel/sysinfo.h"
#include "boot.h"

/* Intel iwlwifi/iwl-csr.h. These CSRs are accessible without waking the MAC. */
#define CSR_GP_CNTRL 0x024U
#define CSR_HW_REV   0x028U
#define CSR_HW_RF_ID 0x09cU
#define CSR_RF_ENABLED (1U << 27)
#define PCI_COMMAND 0x004U
#define PCI_BUS_MASTER (1U << 2)
#define PCI_INTX_DISABLE (1U << 10)

struct probe_result {
	struct pci_device_info pci;
	size_t matches;
};

struct firmware_target {
	const struct pci_device_info *pci;
	uint16_t mac_id;
};

static struct iwl_boot boot;
static struct pci_device_lease boot_device;
static struct pci_mmio_lease boot_mapping;
static bool retain_resources;

int
module_prepare_unload(void)
{
	return retain_resources ? -1 : 0;
}

static bool
selfload_requested(void)
{
	const char *arg = kernel_info_bootargs();
	while (*arg) {
		while (*arg == ' ' || *arg == '\t')
			arg++;
		const char *option = "iwl-selfload";
		while (*option && *arg == *option) {
			arg++;
			option++;
		}
		if (!*option && (!*arg || *arg == ' ' || *arg == '\t'))
			return true;
		while (*arg && *arg != ' ' && *arg != '\t')
			arg++;
	}
	return false;
}

static bool
write_command(const struct pci_device_info *p, uint16_t command)
{
	uint32_t readback;
	return pci_config_write(p->segment, p->bus, p->device, p->function,
	    PCI_COMMAND, 16, command) &&
	    pci_config_read(p->segment, p->bus, p->device, p->function,
	    PCI_COMMAND, 16, &readback) && readback == command;
}

static void
log_alive(enum iwl_rx_result result, const struct iwl_alive *alive)
{
	if (result == IWL_RX_OK) {
		klog("iwlprobe: firmware ALIVE ");
		klog_u64(alive->major);
		klog(".");
		klog_u64(alive->minor);
		klog(alive->rfkill ? " (RF kill active)\n" : "\n");
	} else if (result == IWL_RX_TIMEOUT) {
		klog("iwlprobe: firmware ALIVE timeout\n");
	} else if (result == IWL_RX_ERROR) {
		klog("iwlprobe: controller or firmware reported an error\n");
	} else {
		klog("iwlprobe: invalid firmware ALIVE notification\n");
	}
}

static void
log_echo(enum iwl_rx_result result)
{
	switch (result) {
	case IWL_RX_OK:
		klog("iwlprobe: ECHO_CMD response verified\n");
		break;
	case IWL_RX_TIMEOUT:
		klog("iwlprobe: ECHO_CMD response timeout\n");
		break;
	case IWL_RX_ERROR:
		klog("iwlprobe: ECHO_CMD controller or firmware error\n");
		break;
	default:
		klog("iwlprobe: invalid ECHO_CMD response or queue state\n");
		break;
	}
}

static void
try_selfload(const struct pci_device_info *pci, const struct iwl_stage *stage,
    const struct iwl_queues *queues, const struct iwl_context *ctx, uint8_t version)
{
	struct pci_bar_resource bar;
	volatile void *address;
	if (!pci_device_claim(pci, &boot_device)) {
		klog("iwlprobe: cannot claim controller for self-load\n");
		return;
	}
	if (!pci_bar_probe_size(&boot_device, 0, &bar) ||
	    bar.type != PCI_BAR_MEMORY64 || bar.prefetchable ||
	    !pci_mmio_map(&boot_device, &bar, 0, IWL_BOOT_BAR_BYTES, &boot_mapping)) {
		klog("iwlprobe: cannot map writable BAR0 for self-load\n");
		goto release_device;
	}
	if (!pci_mmio_lease_address(&boot_mapping, &address)) {
		klog("iwlprobe: writable BAR0 address unavailable\n");
		goto release_mapping;
	}

	uint16_t disabled = (pci->command & ~PCI_BUS_MASTER) | PCI_INTX_DISABLE;
	if (!write_command(pci, disabled) || !iwl_boot_prepare(address, IWL_BOOT_BAR_BYTES) ||
	    !write_command(pci, disabled | PCI_BUS_MASTER)) {
		klog("iwlprobe: self-load controller setup failed\n");
	} else if (!iwl_boot_kick(&boot, address, IWL_BOOT_BAR_BYTES, stage, queues, ctx)) {
		klog("iwlprobe: self-load kick failed\n");
	} else {
		struct iwl_alive alive;
		enum iwl_rx_result result = iwl_boot_wait_alive(&boot, address,
		    IWL_BOOT_BAR_BYTES, version, &alive);
		log_alive(result, &alive);
		if (result == IWL_RX_OK) {
			volatile uint32_t *csr = address;
			uint32_t control = csr[CSR_GP_CNTRL / 4];
			if (control == UINT32_MAX)
				log_echo(IWL_RX_ERROR);
			else if (alive.rfkill || !(control & CSR_RF_ENABLED))
				klog("iwlprobe: ECHO_CMD skipped because RF kill is active\n");
			else
				log_echo(iwl_boot_echo(&boot, address, IWL_BOOT_BAR_BYTES));
		}
	}

	bool stopped = iwl_boot_stop(&boot, address, IWL_BOOT_BAR_BYTES);
	bool disabled_ok = write_command(pci, disabled);
	if (!stopped || !disabled_ok) {
		klog("iwlprobe: controller shutdown incomplete, retaining device resources\n");
		retain_resources = true;
		return;
	}
	klog("iwlprobe: self-load finished, PCI bus mastering disabled\n");

release_mapping:
	if (!pci_mmio_release(&boot_mapping)) {
		klog("iwlprobe: cannot release self-load BAR0 mapping\n");
		retain_resources = true;
		return;
	}
release_device:
	if (!pci_device_release(&boot_device)) {
		klog("iwlprobe: cannot release self-load PCI claim\n");
		retain_resources = true;
	}
}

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
	const struct firmware_target *target = context;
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

	static struct iwl_stage stage;
	if (!dma_identity_addressing_available()) {
		klog("iwlprobe: DMA unavailable under this boot contract\n");
		return true;
	}
	struct iwl_queues queues = {0};
	struct iwl_context ctx = {0};
	bool ready = iwl_stage_prepare(&stage, &fw) &&
	    iwl_queues_init(&queues) && iwl_context_init(&ctx, target->mac_id, &stage, &queues);
	if (ready && selfload_requested()) {
		const uint32_t echo = IWL_ECHO_VALUE;
		if (iwl_prepare_first_command(&queues, IWL_LONG_GROUP, IWL_ECHO_CMD, 0,
		    &echo, sizeof(echo)))
			try_selfload(target->pci, &stage, &queues, &ctx, fw.alive_version);
		else
			klog("iwlprobe: cannot prepare firmware echo command\n");
		if (boot.owned)
			return true;
	}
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
	klog("iwlprobe: Intel AX201 [8086:7740/8086:0074]\n");
	if (!(result.pci.command & 2U)) {
		klog("iwlprobe: PCI memory decoding disabled\n");
		return -1;
	}
	if (!pci_device_claim(&result.pci, &device)) {
		klog("iwlprobe: PCI claim failed\n");
		return -1;
	}
	struct firmware_target target = {.pci = &result.pci};
	bool ok = probe_bar(&device, &target.mac_id);
	if (!pci_device_release(&device)) {
		klog("iwlprobe: cannot release PCI function\n");
		return -1;
	}
	if (!ok)
		return -1;
	if (!kernel_driver_firmware(IWL_FW_NAME, inspect_firmware, &target))
		klog("iwlprobe: firmware unavailable or rejected: " IWL_FW_NAME "\n");
	return 0;
}
