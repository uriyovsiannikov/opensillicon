# Intel AX201 probe

Build with `make root`. After mounting the root filesystem the kernel loads
`/boot/modules/iwlprobe.ko` for PCI 8086:7740 with subsystem 8086:0074.
Look for `iwlprobe: HW_REV=` in the boot log. The probe reports raw CSR
values. Intel's [CSR definitions](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/intel/iwlwifi/iwl-csr.h)
describe the register offsets. PCI BAR sizing temporarily changes PCI
configuration and restores it. The module maps the CSRs read-only and
releases the mapping and device claim after probing.

On the development machine Linux identified an AX201 160 MHz with
revision 0x461 and RF ID 0x10a100 and loaded
`iwlwifi-bz-b0-hr-b0-100.ucode`. These are reference observations.
The probe does not load firmware, enable the radio or create an interface.

Run the PCI and MMIO mock test from the project root with

```sh
cc -Wall -Wextra -Werror -Isrc/include src/kernel/drivers/net/iwl/probe.c \
    src/kernel/drivers/net/iwl/test_probe.c -o src/build/test_iwl
src/build/test_iwl
```
