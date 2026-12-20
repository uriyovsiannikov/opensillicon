#ifndef KERNEL_IWL_PROFILE_H
#define KERNEL_IWL_PROFILE_H

#include "arch/x86_64/pci.h"

/* Arrow Lake CNVi with the AX201 subsystem seen on the target machine. */
static inline bool
iwl_ax201_matches(const struct pci_device_info *pci)
{
	uint32_t subsystem;
	return pci->vendor_id == 0x8086 && pci->device_id == 0x7740 &&
	    (pci->header_type & 0x7fU) == 0 && pci->class_code == 2 &&
	    pci->subclass == 0x80 && pci->programming_interface == 0 &&
	    pci_config_read(pci->segment, pci->bus, pci->device, pci->function,
	        0x2c, 32, &subsystem) && subsystem == 0x00748086U;
}

#endif
