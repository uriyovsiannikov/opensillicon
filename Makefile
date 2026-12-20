.DEFAULT_GOAL := kernel
OPEN_SILLICON_ROOT := $(CURDIR)
include src/mk/common.mk
ROOT_IMAGE ?= $(BUILD_DIR)/root.img
LIVE_ROOT_IMAGE := $(BUILD_DIR)/live-root.img
QEMU_CPU ?= max
include src/kernel/drivers/input/usb/Makefile
include src/kernel/Makefile
include src/kernel/module/Makefile
include src/user/Makefile
include src/user/pkg/Makefile
include src/mk/output.mk

ifneq ($(filter clean,$(MAKECMDGOALS)),)
.NOTPARALLEL:
endif

.PHONY: clean iso live-iso kernel modules root run run-gui run-live check-ovmf pkg-new pkg-publish
root: $(ROOT_IMAGE)

pkg-new:
	python3 src/tools/pkg/scripts/pkg-new.py "$(NAME)" "$(VERSION)" "$(DESCRIPTION)"

pkg-publish:
	PKGS="$(PKGS)" python3 src/tools/pkg/scripts/pkg-publish.py

check-ovmf:
	@test -n "$(OVMF_CODE)" && test -r "$(OVMF_CODE)" || { \
		echo 'UEFI firmware not found. Install OVMF/edk2 or set OVMF_CODE=/path/to/firmware.fd.' >&2; \
		exit 1; \
	}

run: check-ovmf iso $(ROOT_IMAGE)
	$(QEMU) -machine q35 -cpu $(QEMU_CPU) -m 1024M -drive if=pflash,format=raw,readonly=on,file="$(OVMF_CODE)" -cdrom $(BUILD_DIR)/opensillicon.iso \
		-drive file=$(ROOT_IMAGE),if=none,id=rootdisk,format=raw \
		-device ide-hd,drive=rootdisk,bus=ide.0 \
		-netdev user,id=net0,net=10.15.3.0/24,host=10.15.3.2,dhcpstart=10.15.3.15 \
		-device e1000,netdev=net0,id=e1000,mac=52:54:00:15:03:01 \
		-serial stdio -display none

run-live: check-ovmf live-iso
	$(QEMU) -machine q35 -cpu $(QEMU_CPU) -m 1024M -smp 2 -drive if=pflash,format=raw,readonly=on,file="$(OVMF_CODE)" \
		-cdrom $(BUILD_DIR)/opensillicon-live.iso \
		-netdev user,id=net0,net=10.15.3.0/24,host=10.15.3.2,dhcpstart=10.15.3.15 \
		-device e1000,netdev=net0,id=e1000,mac=52:54:00:15:03:01 -serial stdio

run-gui: check-ovmf
	$(QEMU) -machine q35 -cpu $(QEMU_CPU) -m 1024M -smp 8 -drive if=pflash,format=raw,readonly=on,file="$(OVMF_CODE)" -cdrom $(BUILD_DIR)/opensillicon.iso \
		-drive file=$(ROOT_IMAGE),if=none,id=rootdisk,format=raw \
		-device ide-hd,drive=rootdisk,bus=ide.0 -nic none \
		-netdev user,id=net0,net=10.15.3.0/24,host=10.15.3.2,dhcpstart=10.15.3.15 \
		-device e1000,netdev=net0,id=e1000,mac=52:54:00:15:03:01 \
		-serial stdio -display gtk

clean:
	rm -rf $(BUILD_DIR)

include src/user/thirdparty/musl/opensillicon/Makefile

.PHONY: nvme-check
nvme-check: check-ovmf iso $(ROOT_IMAGE)
	python3 src/tools/check_nvme.py "$(QEMU)" "$(QEMU_CPU)" "$(OVMF_CODE)" \
		"$(BUILD_DIR)/opensillicon.iso" "$(ROOT_IMAGE)"

OVMF_VARS ?= $(subst OVMF_CODE,OVMF_VARS,$(OVMF_CODE))
.PHONY: dual-check
dual-check: check-ovmf live-iso
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/include src/user/storage/test_esp.c \
		src/user/storage/esp.c src/user/storage/esp_update.c src/user/storage/encoding.c \
		-o $(BUILD_DIR)/test_esp
	$(BUILD_DIR)/test_esp
	python3 src/tools/check_dual.py "$(QEMU)" "$(OVMF_CODE)" \
		"$(BUILD_DIR)/opensillicon-live.iso" "$(OVMF_VARS)"

.PHONY: preinstall-check
preinstall-check: check-ovmf live-iso format-errors-check
	python3 src/tools/check_preinstall.py "$(QEMU)" "$(OVMF_CODE)" \
		"$(BUILD_DIR)/opensillicon-live.iso" "$(OVMF_VARS)"

.PHONY: format-errors-check
format-errors-check: | $(BUILD_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/include src/user/storage/test_format_errors.c \
		src/user/storage/esp.c src/user/storage/newfs.c src/user/storage/encoding.c \
		-o $(BUILD_DIR)/test_format_errors
	$(BUILD_DIR)/test_format_errors

# Requires KVM with x2APIC support on the host.
.PHONY: apic-check
apic-check: madt-check check-ovmf iso $(ROOT_IMAGE)
	python3 src/tools/check_nvme.py --apic "$(QEMU)" "$(OVMF_CODE)" \
		"$(BUILD_DIR)/opensillicon.iso" "$(ROOT_IMAGE)"

.PHONY: madt-check
madt-check: | $(BUILD_DIR)
	$(CC) -std=c11 -ffreestanding -ffunction-sections -fdata-sections \
		-Isrc/include -Isrc/limine -DOPEN_SILLICON_KERNEL \
		-isystem $(ACPICA_ROOT)/include -c src/kernel/arch/x86_64/firmware/acpi.c \
		-o $(BUILD_DIR)/test_acpi.o
	$(CC) -std=c11 -Wall -Wextra -Werror -Isrc/include -Wl,--gc-sections \
		src/tools/test_madt.c $(BUILD_DIR)/test_acpi.o -o $(BUILD_DIR)/test_madt
	$(BUILD_DIR)/test_madt
