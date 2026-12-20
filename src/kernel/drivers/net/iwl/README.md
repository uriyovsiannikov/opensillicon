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
The probe reads the optional image into host memory after releasing PCI
resources and logs the version and runtime section counts. This checks
structure only. It does not authenticate the firmware, upload it to the
radio or create an interface.

## Optional firmware in the root image

Set `IWL_FW_DIR` to a directory with the uncompressed Intel firmware and
its license. Use the same variable for `make live-iso` or `make run`.
A plain `make root` omits both files. Example for Arch Linux with
linux-firmware-intel and zstd installed

```sh
mkdir -p src/build/iwl-fw
fw=iwlwifi-bz-b0-hr-b0-100.ucode
zstd -dc "/usr/lib/firmware/intel/iwlwifi/$fw.zst" > "src/build/iwl-fw/$fw"
cp /usr/share/licenses/linux-firmware-intel/LICENCE.iwlwifi_firmware src/build/iwl-fw/
make root IWL_FW_DIR=src/build/iwl-fw
```


Run the parser test against the same file with

```sh
cc -Wall -Wextra -Werror -fsanitize=address,undefined \
    src/kernel/drivers/net/iwl/firmware.c src/kernel/drivers/net/iwl/test_firmware.c \
    -o src/build/test_iwl_fw
src/build/test_iwl_fw src/build/iwl-fw/iwlwifi-bz-b0-hr-b0-100.ucode
```

`make iwl-check IWL_FW_DIR=src/build/iwl-fw` runs the probe and parser
tests, exercises the module with valid firmware under unavailable, failing and
working DMA configurations, and mounts the built root image in a host test. It reads the
firmware through the kernel driver API and compares every byte with
the local source file.

## DMA preparation

After parsing, the probe copies IML and the runtime sections to CPU-owned
DMA memory, prepares 256 RX pages, a 128-entry command ring and a v2
context, then releases all buffers. Look for `context v2 prepared and released`
in the boot log. The radio receives no addresses. This requires the kernel's identity
DMA boot contract and six contiguous allocations below 4 GiB.

The [Intel DRAM layout](https://github.com/torvalds/linux/blob/v6.16/drivers/net/wireless/intel/iwlwifi/iwl-context-info.h)
places UMAC before LMAC. The [v2 boot path](https://github.com/torvalds/linux/blob/v6.16/drivers/net/wireless/intel/iwlwifi/pcie/ctxt-info-v2.c)
also needs receive and command rings and peripheral scratch storage before
the device can use the map. The host DMA test uses the kernel allocator
with simulated physical pages and checks each allocation failure.

## Self-load diagnostic

`iwl_boot_kick` hands all six allocations to the device before publishing
the context and IML addresses. The host test uses simulated BAR0 storage
and checks that an invalid DMA handle prevents register writes. The
ALIVE test simulates the interrupt cause and completion posted by firmware.
The receive queue is published after the ALIVE interrupt cause. The log shows
`iwlprobe: firmware ALIVE <major>.<minor>` after validating the RX notification.
After ALIVE, the diagnostic submits one `ECHO_CMD` if RF kill is clear.
`iwlprobe: ECHO_CMD response verified` means the matching reply returned
the four bytes sent by the host. The DMA buffers stay reserved through shutdown.

Build `make live-iso IWL_FW_DIR=src/build/iwl-fw` and choose
**OpenSillicon Live (Intel Wi-Fi firmware test)** in Limine on the matching
laptop. On an installed system use `iwl-selfload` on the Limine kernel command
line. A regular boot runs the read-only probe. The self-load diagnostic uses polled interrupt
causes, stops DMA after the test and disables PCI bus mastering. It keeps
unconfirmed DMA allocations reserved until reboot. This diagnostic ends
before network interface setup.
