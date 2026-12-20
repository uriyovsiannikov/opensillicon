#ifndef ARCH_X86_64_NVME_H
#define ARCH_X86_64_NVME_H

#include "arch/x86_64/pci.h"

void nvme_discover(const struct pci_device_info *pci);

#endif
