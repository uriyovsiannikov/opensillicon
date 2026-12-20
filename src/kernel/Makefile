# Internal file rules; included from the root build graph.

kernel: $(BUILD_DIR)/kernel.elf

CYCLONE_STACK_SOURCES := core/net.c core/net_mem.c core/net_misc.c core/nic.c \
	core/ethernet.c core/ethernet_misc.c core/ip.c core/socket.c \
	core/socket_misc.c core/raw_socket.c core/ping.c core/tcp.c core/tcp_fsm.c core/tcp_misc.c \
	core/tcp_timer.c core/udp.c ipv4/ipv4.c ipv4/ipv4_misc.c \
	ipv4/arp.c ipv4/arp_cache.c ipv4/icmp.c ipv4/ipv4_multicast.c \
	dhcp/dhcp_common.c dhcp/dhcp_client.c dhcp/dhcp_client_fsm.c \
	dhcp/dhcp_client_misc.c
CYCLONE_STACK_OBJECTS := $(addprefix $(BUILD_DIR)/cyclone/,$(CYCLONE_STACK_SOURCES:.c=.o)) \
	$(BUILD_DIR)/cyclone/common/cpu_endian.o

$(BUILD_DIR)/cyclone/cyclone_net.o: src/kernel/net/cyclonetcp/opensillicon/cyclone_net.c \
		src/include/kernel/cyclone_net.h src/include/kernel/smp.h \
		src/kernel/net/cyclonetcp/opensillicon/net_config.h \
		src/kernel/net/cyclonetcp/opensillicon/os_port_config.h | $(BUILD_DIR)
	mkdir -p $(@D)
	$(CC) $(CYCLONE_CFLAGS) -c $< -o $@

$(BUILD_DIR)/cyclone/%.o: $(CYCLONE_TCP_ROOT)/%.c \
		$(CYCLONE_PORT_ROOT)/net_config.h \
		$(CYCLONE_PORT_ROOT)/os_port_config.h | $(BUILD_DIR)
	mkdir -p $(@D)
	$(CC) $(CYCLONE_CFLAGS) -c $< -o $@

$(BUILD_DIR)/cyclone/common/cpu_endian.o: $(CYCLONE_COMMON_ROOT)/cpu_endian.c \
		$(CYCLONE_PORT_ROOT)/os_port_config.h | $(BUILD_DIR)
	mkdir -p $(@D)
	$(CC) $(CYCLONE_CFLAGS) -c $< -o $@

$(BUILD_DIR)/cyclone-config-check.o: src/kernel/net/cyclonetcp/opensillicon/config_check.c \
		src/kernel/net/cyclonetcp/opensillicon/os_port_config.h \
		src/kernel/net/cyclonetcp/opensillicon/net_config.h | $(BUILD_DIR)
	$(CC) $(CYCLONE_CFLAGS) -fsyntax-only $<
	$(CC) $(CYCLONE_CFLAGS) -c $< -o $@

$(BUILD_DIR)/main.o: src/kernel/main.c src/include/kernel/boot.h src/include/kernel/log.h \
		src/include/kernel/framebuffer.h \
		src/include/kernel/pmm.h src/include/kernel/vmm.h src/include/kernel/heap.h \
		src/include/kernel/errno.h \
		src/include/kernel/timer.h src/include/kernel/scheduler.h src/include/kernel/smp.h \
		src/include/arch/x86_64/lapic.h src/include/arch/x86_64/interrupts.h \
		src/include/arch/x86_64/user.h src/include/kernel/fd.h src/include/kernel/syscall.h \
		src/include/kernel/elf.h src/include/kernel/module.h src/include/kernel/process.h src/include/kernel/vfs.h \
		src/include/arch/x86_64/acpi.h src/include/arch/x86_64/ioapic.h \
		src/include/arch/x86_64/pci.h \
		src/include/kernel/dma.h \
		src/include/kernel/e1000.h src/include/kernel/e1000_profile.h \
		src/include/kernel/udp_socket.h \
		src/include/kernel/network_service.h \
		src/include/kernel/framebuffer_device.h src/include/abi/framebuffer.h \
	src/include/kernel/random.h src/include/kernel/boot_entropy.h \
	src/include/kernel/entropy.h \
	src/include/kernel/rdseed.h \
	src/include/kernel/virtio_rng.h \
	src/include/kernel/smp.h \
		src/include/arch/x86_64/ahci.h src/include/kernel/block.h \
		src/include/kernel/block_silliconfs.h src/include/kernel/silliconfs.h \
		src/include/kernel/devfs.h src/include/kernel/sysinfo.h \
		src/include/arch/x86_64/fpu.h \
		src/include/kernel/tty.h \
		src/include/kernel/framebuffer_device.h \
		src/limine/limine.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/boot.o: src/kernel/core/boot/boot.c src/include/kernel/boot.h src/limine/limine.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/boot_entropy.o: src/kernel/core/boot/boot_entropy.c \
		src/include/kernel/boot_entropy.h src/limine/limine.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/entropy.o: src/kernel/random/entropy.c src/include/kernel/entropy.h \
		src/include/kernel/random.h src/include/kernel/rdseed.h \
		src/include/kernel/virtio_rng.h src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -DOPEN_SILLICON_KERNEL -Iinclude -c $< -o $@

$(BUILD_DIR)/rdseed.o: src/kernel/drivers/entropy/rdseed.c \
		src/include/kernel/rdseed.h src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -DOPEN_SILLICON_KERNEL -Iinclude -c $< -o $@

$(BUILD_DIR)/virtio_rng.o: src/kernel/drivers/entropy/virtio_rng.c \
		src/include/kernel/virtio_rng.h src/include/kernel/dma.h \
		src/include/arch/x86_64/pci.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -DOPEN_SILLICON_KERNEL -Iinclude -c $< -o $@

$(BUILD_DIR)/pmm.o: src/kernel/mm/pmm.c src/include/kernel/pmm.h \
		src/include/kernel/boot.h src/include/kernel/spinlock.h src/limine/limine.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/text_pages.o: src/kernel/mm/text.c src/include/kernel/text.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/vmm.o: src/kernel/mm/vmm.c src/include/kernel/vmm.h \
		src/include/arch/x86_64/copy.h \
		src/include/kernel/pmm.h src/include/kernel/boot.h src/include/kernel/log.h \
		src/include/kernel/shm.h src/include/kernel/smp.h src/include/kernel/spinlock.h \
		src/limine/limine.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/dma.o: src/kernel/mm/dma.c src/include/kernel/dma.h \
		src/include/kernel/pmm.h src/include/kernel/vmm.h src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/dma_ring.o: src/kernel/mm/dma_ring.c src/include/kernel/dma_ring.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/shm.o: src/kernel/mm/shm.c src/include/kernel/shm.h \
		src/include/kernel/vmm.h src/include/kernel/pmm.h src/include/kernel/heap.h \
		src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/heap.o: src/kernel/mm/heap.c src/include/kernel/heap.h \
		src/include/kernel/vmm.h src/include/kernel/pmm.h \
		src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/log.o: src/kernel/core/log/log.c src/include/kernel/log.h src/include/kernel/tty.h \
		src/include/kernel/framebuffer.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/fd.o: src/kernel/proc/fd.c src/include/kernel/fd.h src/include/kernel/log.h \
		src/include/kernel/heap.h src/include/kernel/vfs.h src/include/kernel/tty.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/pipe.o: src/kernel/ipc/pipe.c src/include/kernel/pipe.h \
		src/include/kernel/process.h src/include/kernel/fd.h src/include/kernel/heap.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c src/kernel/ipc/pipe.c -o $@

$(BUILD_DIR)/pipe_buffer.o: src/kernel/ipc/pipe_buffer.c src/include/kernel/pipe.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/unix_socket.o: src/kernel/ipc/unix_socket.c \
		src/include/kernel/unix_socket.h src/include/kernel/fd.h \
		src/include/kernel/process.h src/include/kernel/heap.h \
		src/include/kernel/spinlock.h src/include/abi/unix_socket.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/terminal.o: src/kernel/tty/term/terminal.c src/include/kernel/terminal.h \
		src/include/kernel/fd.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/keyboard.o: src/kernel/tty/ctrl/keyboard.c \
		src/include/arch/x86_64/ps2_keyboard.h src/include/kernel/terminal.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/framebuffer.o: src/kernel/tty/fb/framebuffer.c \
		src/include/kernel/framebuffer.h src/include/kernel/terminal.h \
		src/kernel/tty/font/font.h src/kernel/tty/font/gallant.go | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/framebuffer_device.o: src/kernel/tty/fb/framebuffer_device.c \
		src/include/kernel/framebuffer_device.h src/include/abi/framebuffer.h \
		src/include/kernel/vmm.h src/limine/limine.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/tty.o: src/kernel/tty/term/tty.c src/include/kernel/tty.h \
		src/include/kernel/terminal.h src/include/kernel/framebuffer.h \
		src/include/arch/x86_64/ps2_keyboard.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/ps2_keyboard.o: src/kernel/drivers/input/ps2/ps2_keyboard.c \
		src/include/arch/x86_64/ps2_keyboard.h src/include/kernel/terminal.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/string.o: src/kernel/core/lib/string.c | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/vfs.o: src/kernel/fs/vfs/vfs.c src/include/kernel/vfs.h \
		src/include/kernel/fd.h src/include/kernel/heap.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/devfs.o: src/kernel/fs/devfs/devfs.c src/include/kernel/devfs.h \
		src/include/kernel/vfs.h src/include/kernel/fd.h src/include/kernel/heap.h \
		src/include/kernel/tty.h src/include/kernel/log.h src/include/kernel/random.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/hda_probe.o: src/kernel/drivers/audio/hda_probe.c src/include/kernel/hda_probe.h src/include/arch/x86_64/pci_resource.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/sysinfo.o: src/kernel/core/sysinfo.c src/include/kernel/sysinfo.h \
		src/include/abi/sysctl.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/ramfs.o: src/kernel/fs/ramfs/ramfs.c src/include/kernel/vfs.h \
		src/include/kernel/heap.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/initramfs.o: src/kernel/fs/initramfs/initramfs.c src/include/kernel/vfs.h \
		src/include/kernel/heap.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/silliconfs.o: src/kernel/fs/silliconfs/silliconfs.c \
		src/include/kernel/silliconfs.h src/include/kernel/vfs.h \
		src/include/kernel/heap.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

SYSCALL_SOURCES := s_dispatch s_device s_file s_io s_memory s_net s_proc \
	s_system s_time
SYSCALL_OBJECTS := $(addprefix $(BUILD_DIR)/syscall/,$(addsuffix .o,$(SYSCALL_SOURCES)))

$(BUILD_DIR)/syscall/%.o: src/kernel/core/syscall/%.c \
		src/kernel/core/syscall/syscall_internal.h | $(BUILD_DIR)
	mkdir -p $(@D)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/elf.o: src/kernel/proc/elf.c src/include/kernel/elf.h src/include/kernel/vmm.h \
		src/include/kernel/heap.h src/include/kernel/pmm.h src/include/kernel/shm.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/module.o: src/kernel/module/module.c src/include/kernel/module.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/module_loader.o: src/kernel/module/loader.c src/include/kernel/module.h \
		src/include/kernel/vmm.h src/include/kernel/pmm.h src/include/kernel/heap.h \
		src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/process.o: src/kernel/proc/process.c src/include/kernel/process.h \
		src/include/kernel/syscall.h src/include/abi/syscall.h \
		src/include/kernel/signal_state.h src/include/kernel/elf.h src/include/kernel/vmm.h src/include/kernel/heap.h \
		src/include/kernel/pmm.h src/include/kernel/fd.h src/include/kernel/timer.h \
		src/include/kernel/smp.h \
		src/include/kernel/network_service.h \
		src/include/arch/x86_64/gdt.h src/include/arch/x86_64/fpu.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/signal_state.o: src/kernel/proc/signal_state.c \
		src/include/kernel/signal_state.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/interrupts.o: src/kernel/arch/x86_64/interrupts/interrupts.c \
		src/include/arch/x86_64/gdt.h src/include/arch/x86_64/interrupts.h \
		src/include/kernel/log.h src/include/kernel/process.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/gdt.o: src/kernel/arch/x86_64/cpu/gdt.c src/include/arch/x86_64/gdt.h \
		src/include/kernel/smp.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/smp.o: src/kernel/arch/x86_64/cpu/smp.c src/include/kernel/smp.h \
		src/include/arch/x86_64/interrupts.h src/include/arch/x86_64/lapic.h \
		src/include/kernel/spinlock.h src/include/kernel/log.h src/include/kernel/vmm.h \
		src/include/kernel/scheduler.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -Ilimine -c $< -o $@

$(BUILD_DIR)/smp_topology.o: src/kernel/arch/x86_64/cpu/smp_topology.c \
		src/include/kernel/smp.h src/limine/limine.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -Ilimine -c $< -o $@

$(BUILD_DIR)/smp_asm.o: src/kernel/arch/x86_64/cpu/smp.S src/include/abi/syscall.h src/include/abi/syscall_list.h | $(BUILD_DIR)
	$(CC) $(KERNEL_ASFLAGS) -Isrc/include -c $< -o $@

$(BUILD_DIR)/fpu.o: src/kernel/arch/x86_64/cpu/fpu.c \
		src/include/arch/x86_64/fpu.h src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/random.o: src/kernel/random/random.c src/include/kernel/random.h \
		src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/lapic.o: src/kernel/arch/x86_64/controllers/lapic.c \
		src/include/arch/x86_64/lapic.h src/include/kernel/vmm.h src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/ioapic.o: src/kernel/arch/x86_64/controllers/ioapic.c \
		src/include/arch/x86_64/ioapic.h src/include/arch/x86_64/acpi.h \
		src/include/kernel/vmm.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/pci.o: src/kernel/drivers/bus/pci/pci.c \
		src/include/arch/x86_64/pci.h src/include/arch/x86_64/acpi.h \
		src/include/kernel/vmm.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/pci_resource.o: src/kernel/drivers/bus/pci/pci_resource.c \
		src/include/arch/x86_64/pci_resource.h src/include/arch/x86_64/pci.h \
		src/include/kernel/vmm.h src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/nouveau_device.o: src/kernel/drivers/gpu/nouveau/device.c \
		src/include/kernel/nouveau.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_pci.o: src/kernel/drivers/gpu/nouveau/pci.c \
		src/include/kernel/nouveau.h src/include/arch/x86_64/pci_resource.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_bios.o: src/kernel/drivers/gpu/nouveau/bios.c \
		src/include/kernel/nouveau_bios.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_bios_shadow.o: src/kernel/drivers/gpu/nouveau/bios_shadow.c \
		src/include/kernel/nouveau_bios.h src/include/kernel/heap.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_edid.o: src/kernel/drivers/gpu/nouveau/edid.c \
		src/include/kernel/nouveau_edid.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_ddc.o: src/kernel/drivers/gpu/nouveau/ddc.c \
		src/include/kernel/nouveau_edid.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_ddc_pci.o: src/kernel/drivers/gpu/nouveau/ddc_pci.c \
		src/include/kernel/nouveau_edid.h src/include/kernel/timer.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_display.o: src/kernel/drivers/gpu/nouveau/display.c \
		src/include/kernel/nouveau_display.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_display_pci.o: src/kernel/drivers/gpu/nouveau/display_pci.c \
		src/include/kernel/nouveau_display.h src/include/kernel/nouveau_engine.h src/include/kernel/nouveau_memory.h src/include/kernel/nouveau_vram.h src/include/kernel/framebuffer_device.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_memory.o: src/kernel/drivers/gpu/nouveau/memory.c \
		src/include/kernel/nouveau_memory.h src/include/kernel/nouveau_display.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_memory_dma.o: src/kernel/drivers/gpu/nouveau/memory_dma.c \
		src/include/kernel/nouveau_memory.h src/include/kernel/dma.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_vram.o: src/kernel/drivers/gpu/nouveau/vram.c \
		src/include/kernel/nouveau_vram.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_vram_pci.o: src/kernel/drivers/gpu/nouveau/vram_pci.c \
		src/include/kernel/nouveau_vram.h src/include/kernel/heap.h src/include/kernel/framebuffer_device.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_vram_pool.o: src/kernel/drivers/gpu/nouveau/vram_pool.c \
		src/include/kernel/nouveau_vram_pool.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_channel.o: src/kernel/drivers/gpu/nouveau/channel.c \
		src/include/kernel/nouveau_channel.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_channel_pci.o: src/kernel/drivers/gpu/nouveau/channel_pci.c \
		src/include/kernel/nouveau_channel.h src/include/kernel/nouveau_engine.h src/include/kernel/dma.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_upload.o: src/kernel/drivers/gpu/nouveau/upload.c \
		src/include/kernel/nouveau_upload.h src/include/kernel/nouveau_vram_pool.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_engine.o: src/kernel/drivers/gpu/nouveau/engine.c \
		src/include/kernel/nouveau_engine.h src/include/kernel/nouveau_upload.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_engine_pci.o: src/kernel/drivers/gpu/nouveau/engine_pci.c \
		src/include/kernel/nouveau_engine.h src/include/kernel/timer.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_upload_pci.o: src/kernel/drivers/gpu/nouveau/upload_pci.c \
		src/include/kernel/nouveau_engine.h src/include/kernel/nouveau_channel.h src/include/kernel/nouveau_memory.h src/include/kernel/heap.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_supervisor.o: src/kernel/drivers/gpu/nouveau/supervisor.c \
		src/include/kernel/nouveau_supervisor.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/nouveau_pll.o: src/kernel/drivers/gpu/nouveau/pll.c \
		src/include/kernel/nouveau_pll.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

.PHONY: check-nouveau
check-nouveau:
	python3 src/tools/checks/nouveau.py

$(BUILD_DIR)/netbuf.o: src/kernel/net/core/netbuf.c src/include/kernel/netbuf.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/netdev.o: src/kernel/net/core/netdev.c src/include/kernel/netdev.h \
		src/include/kernel/netbuf.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/udp_socket.o: src/kernel/net/udp/udp_socket.c \
		src/include/kernel/udp_socket.h \
		src/include/kernel/cyclone_net.h \
		src/include/kernel/netdev.h src/include/kernel/netbuf.h \
		src/include/kernel/fd.h src/include/kernel/timer.h src/include/kernel/errno.h \
		src/include/kernel/icmp_echo.h src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/tcp_socket.o: src/kernel/net/tcp/tcp_socket.c \
		src/include/kernel/tcp_socket.h src/include/kernel/cyclone_net.h \
		src/include/kernel/errno.h src/include/kernel/fd.h src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/network_service.o: src/kernel/net/service/network_service.c \
		src/include/kernel/network_service.h src/include/kernel/udp_socket.h \
		src/include/kernel/errno.h src/include/kernel/spinlock.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/e1000_profile.o: src/kernel/drivers/net/e1000/e1000_profile.c \
		src/include/kernel/e1000_profile.h src/include/arch/x86_64/pci.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/e1000_ring.o: src/kernel/drivers/net/e1000/e1000_ring.c \
		src/include/kernel/e1000_ring.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/e1000.o: src/kernel/drivers/net/e1000/e1000.c src/include/kernel/e1000.h \
		src/include/kernel/e1000_profile.h src/include/arch/x86_64/pci_resource.h \
		src/include/kernel/e1000_ring.h src/include/kernel/dma.h \
		src/include/kernel/dma_ring.h src/include/kernel/netdev.h \
		src/include/kernel/netbuf.h src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/e1000_reset.o: src/kernel/drivers/net/e1000/e1000_reset.c src/include/kernel/e1000.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/nvme.o: src/kernel/drivers/storage/nvme.c src/include/arch/x86_64/nvme.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/ahci.o: src/kernel/drivers/storage/ahci.c \
		src/include/arch/x86_64/ahci.h src/include/arch/x86_64/pci.h \
		src/include/kernel/block.h src/include/kernel/errno.h src/include/kernel/dma.h src/include/kernel/pmm.h \
		src/include/kernel/vmm.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/block.o: src/kernel/fs/block/block.c src/include/kernel/block.h \
		src/include/kernel/errno.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/mount.o: src/kernel/fs/block/mount.c src/include/kernel/mount.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/root_device.o: src/kernel/fs/block/root_device.c src/include/kernel/root_device.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/gpt.o: src/kernel/fs/block/gpt.c src/include/kernel/gpt.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/block_silliconfs.o: src/kernel/fs/block/block_silliconfs.c \
		src/include/kernel/block_silliconfs.h src/include/kernel/block.h \
		src/include/kernel/errno.h src/include/kernel/silliconfs.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/acpi.o: src/kernel/arch/x86_64/firmware/acpi.c \
		src/include/arch/x86_64/acpi.h src/include/kernel/heap.h \
		src/include/kernel/log.h src/include/kernel/timer.h src/include/kernel/vmm.h \
		src/kernel/arch/x86_64/firmware/acpica/source/include/acpi.h \
		src/kernel/arch/x86_64/firmware/acpica/source/include/acpiosxf.h \
		src/kernel/arch/x86_64/firmware/acpica/source/include/acpixf.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -DOPEN_SILLICON_KERNEL \
		-isystem src/kernel/arch/x86_64/firmware/acpica/source/include -Iinclude -c $< -o $@

$(BUILD_DIR)/timer.o: src/kernel/arch/x86_64/timer/timer.c \
		src/include/arch/x86_64/lapic.h src/include/arch/x86_64/interrupts.h \
		src/include/kernel/timer.h src/include/kernel/process.h src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/scheduler.o: src/kernel/sched/scheduler.c \
		src/include/kernel/scheduler.h src/include/kernel/heap.h src/include/kernel/vmm.h \
		src/include/kernel/smp.h src/include/kernel/spinlock.h \
		src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/gdt_asm.o: src/kernel/arch/x86_64/cpu/gdt.S | $(BUILD_DIR)
	$(CC) $(KERNEL_ASFLAGS) -c $< -o $@

$(BUILD_DIR)/interrupts_asm.o: src/kernel/arch/x86_64/interrupts/interrupts.S | $(BUILD_DIR)
	$(CC) $(KERNEL_ASFLAGS) -c $< -o $@

$(BUILD_DIR)/context.o: src/kernel/arch/x86_64/context/context.S | $(BUILD_DIR)
	$(CC) $(KERNEL_ASFLAGS) -c $< -o $@

$(BUILD_DIR)/user_entry.o: src/kernel/arch/x86_64/context/user_entry.S | $(BUILD_DIR)
	$(CC) $(KERNEL_ASFLAGS) -c $< -o $@

$(BUILD_DIR)/user_entry_c.o: src/kernel/arch/x86_64/context/user_entry.c \
		src/include/arch/x86_64/user.h src/include/kernel/smp.h src/include/kernel/log.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/acpica/%.o: $(ACPICA_ROOT)/%.c \
		$(ACPICA_ROOT)/include/platform/acenv.h \
		$(ACPICA_ROOT)/include/platform/acopensillicon.h \
		$(ACPICA_ROOT)/include/ctype.h
	mkdir -p $(dir $@)
	$(CC) $(ACPICA_CFLAGS) -c $< -o $@

$(BUILD_DIR)/reset.o: src/kernel/arch/x86_64/cpu/reset.c \
		src/include/arch/x86_64/reset.h src/include/arch/x86_64/acpi.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

KERNEL_OBJECTS := $(BUILD_DIR)/main.o $(BUILD_DIR)/boot.o $(BUILD_DIR)/boot_entropy.o $(BUILD_DIR)/entropy.o $(BUILD_DIR)/random.o $(BUILD_DIR)/rdseed.o $(BUILD_DIR)/pmm.o \
	$(BUILD_DIR)/virtio_rng.o \
	$(BUILD_DIR)/vmm.o $(BUILD_DIR)/text_pages.o $(BUILD_DIR)/shm.o $(BUILD_DIR)/heap.o $(BUILD_DIR)/log.o \
	$(BUILD_DIR)/gdt.o $(BUILD_DIR)/smp.o $(BUILD_DIR)/smp_topology.o \
	$(BUILD_DIR)/smp_asm.o \
	$(BUILD_DIR)/fpu.o $(BUILD_DIR)/lapic.o $(BUILD_DIR)/acpi.o \
	$(BUILD_DIR)/ioapic.o $(BUILD_DIR)/reset.o $(BUILD_DIR)/ahci.o $(BUILD_DIR)/nvme.o $(BUILD_DIR)/block.o \
	$(BUILD_DIR)/block_silliconfs.o $(BUILD_DIR)/gpt.o $(BUILD_DIR)/root_device.o $(BUILD_DIR)/mount.o \
	$(BUILD_DIR)/pci.o $(BUILD_DIR)/pci_resource.o $(BUILD_DIR)/dma.o \
	$(BUILD_DIR)/nouveau_device.o $(BUILD_DIR)/nouveau_pci.o \
	$(BUILD_DIR)/nouveau_bios.o $(BUILD_DIR)/nouveau_bios_shadow.o \
	$(BUILD_DIR)/nouveau_edid.o $(BUILD_DIR)/nouveau_ddc.o $(BUILD_DIR)/nouveau_ddc_pci.o \
	$(BUILD_DIR)/nouveau_display.o $(BUILD_DIR)/nouveau_display_pci.o \
	$(BUILD_DIR)/nouveau_memory.o $(BUILD_DIR)/nouveau_memory_dma.o \
	$(BUILD_DIR)/nouveau_vram.o $(BUILD_DIR)/nouveau_vram_pci.o $(BUILD_DIR)/nouveau_vram_pool.o $(BUILD_DIR)/nouveau_channel.o $(BUILD_DIR)/nouveau_channel_pci.o $(BUILD_DIR)/nouveau_upload.o $(BUILD_DIR)/nouveau_engine.o $(BUILD_DIR)/nouveau_engine_pci.o $(BUILD_DIR)/nouveau_upload_pci.o $(BUILD_DIR)/nouveau_supervisor.o $(BUILD_DIR)/nouveau_pll.o \
	$(BUILD_DIR)/dma_ring.o $(BUILD_DIR)/netbuf.o $(BUILD_DIR)/netdev.o \
	$(BUILD_DIR)/udp_socket.o $(BUILD_DIR)/tcp_socket.o \
	$(BUILD_DIR)/network_service.o \
	$(BUILD_DIR)/cyclone/cyclone_net.o $(CYCLONE_STACK_OBJECTS) \
	$(BUILD_DIR)/timer.o \
	$(BUILD_DIR)/scheduler.o $(BUILD_DIR)/interrupts.o $(BUILD_DIR)/gdt_asm.o \
	$(BUILD_DIR)/interrupts_asm.o $(BUILD_DIR)/context.o $(BUILD_DIR)/fd.o \
	$(BUILD_DIR)/terminal.o $(BUILD_DIR)/keyboard.o \
	$(BUILD_DIR)/framebuffer.o $(BUILD_DIR)/framebuffer_device.o $(BUILD_DIR)/tty.o \
	$(BUILD_DIR)/ps2_keyboard.o \
	$(SYSCALL_OBJECTS) $(BUILD_DIR)/pipe.o $(BUILD_DIR)/pipe_buffer.o \
	$(BUILD_DIR)/unix_socket.o \
	$(BUILD_DIR)/pty.o \
	$(BUILD_DIR)/user_entry.o \
	$(BUILD_DIR)/user_entry_c.o \
	$(BUILD_DIR)/elf.o \
	$(BUILD_DIR)/module.o \
	$(BUILD_DIR)/module_loader.o $(BUILD_DIR)/driver_api.o \
	$(BUILD_DIR)/process.o \
	$(BUILD_DIR)/signal_state.o \
	$(BUILD_DIR)/string.o $(BUILD_DIR)/vfs.o $(BUILD_DIR)/ramfs.o \
	$(BUILD_DIR)/initramfs.o $(BUILD_DIR)/silliconfs.o \
	$(BUILD_DIR)/devfs.o $(BUILD_DIR)/sysinfo.o $(BUILD_DIR)/hda_probe.o \
	$(ACPICA_OBJECTS)

-include $(KERNEL_OBJECTS:.o=.d)

$(BUILD_DIR)/kernel.elf: $(KERNEL_OBJECTS) $(USBX_KERNEL_OBJECTS) \
		$(BUILD_DIR)/usbx/libusbx.a src/kernel/arch/x86_64/boot/linker.ld
	$(LD) $(KERNEL_LDFLAGS) $(KERNEL_OBJECTS) $(USBX_KERNEL_OBJECTS) \
		$(BUILD_DIR)/usbx/libusbx.a -o $@

$(BUILD_DIR)/kernel-boot.elf: $(BUILD_DIR)/kernel.elf
	@set -eu; image=$$(mktemp '$@.tmp.XXXXXX'); \
	trap 'rm -f "$$image"' EXIT HUP INT TERM; \
	$(OBJCOPY) --strip-debug '$<' "$$image"; \
	chmod 644 "$$image"; mv -f "$$image" '$@'

iso: $(BUILD_DIR)/opensillicon.iso

INITRAMFS_INPUTS := $(shell find src/initramfs -print)

$(BUILD_DIR)/initramfs.cpio: src/tools/packers/mkinitramfs.py $(INITRAMFS_INPUTS) | $(BUILD_DIR)
	python3 src/tools/packers/mkinitramfs.py src/initramfs $@

live-iso: $(BUILD_DIR)/opensillicon-live.iso

$(BUILD_DIR)/opensillicon-live.iso: $(LIVE_ROOT_IMAGE)
$(BUILD_DIR)/opensillicon.iso $(BUILD_DIR)/opensillicon-live.iso: \
		$(BUILD_DIR)/kernel.elf $(BUILD_DIR)/initramfs.cpio \
		src/limine/BOOTX64.EFI src/limine/limine-uefi-cd.bin src/kernel/Makefile
	@set -eu; tree=$$(mktemp -d '$(ISO_ROOT).XXXXXX'); \
	image=$$(mktemp '$@.tmp.XXXXXX'); \
	trap 'rm -rf "$$tree"; rm -f "$$image"' EXIT HUP INT TERM; \
	mkdir -p "$$tree/EFI/BOOT" "$$tree/boot" "$$tree/limine"; \
	cp src/limine/BOOTX64.EFI "$$tree/EFI/BOOT/BOOTX64.EFI"; \
	cp src/limine/limine-uefi-cd.bin "$$tree/limine/limine-uefi-cd.bin"; \
	cp $(BUILD_DIR)/kernel.elf "$$tree/boot/kernel.elf"; \
	cp $(BUILD_DIR)/initramfs.cpio "$$tree/boot/initramfs.cpio"; \
	entry() { \
		printf '/ %s\n    protocol: limine\n    path: boot():/boot/kernel.elf\n    module_path: boot():/boot/initramfs.cpio\n    module_string: initramfs\n    resolution: 1920x1080x32\n' "$$1"; \
		if [ '$(@F)' = opensillicon-live.iso ]; then \
			printf '    module_path: boot():/boot/root.img\n    module_string: live-root\n'; \
		fi; \
		if [ -n "$$2" ]; then printf '    cmdline: %s\n' "$$2"; fi; \
	}; \
	if [ '$(@F)' = opensillicon-live.iso ]; then \
		cp '$(LIVE_ROOT_IMAGE)' "$$tree/boot/root.img"; \
		{ printf 'timeout: 10\n'; entry 'OpenSillicon Live' ''; \
		  if [ -n '$(IWL_FW_FILES)' ]; then \
		      entry 'OpenSillicon Live (Intel Wi-Fi firmware test)' iwl-selfload; \
		  fi; \
		  entry 'OpenSillicon Dual Boot (prepared partitions)' installer-dual; \
		  entry 'OpenSillicon Installer (erase whole disk)' installer; } > "$$tree/limine.conf"; \
	else \
		{ printf 'timeout: 10\n'; entry OpenSillicon ''; } > "$$tree/limine.conf"; \
	fi; \
	$(XORRISO) -as mkisofs -R -r -J \
		--efi-boot limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		"$$tree" -o "$$image"; \
	chmod 644 "$$image"; \
	mv -f "$$image" '$@'

$(BUILD_DIR)/pty.o: src/kernel/tty/term/pty.c src/include/kernel/pty.h src/include/kernel/pipe.h \
		src/include/kernel/fd.h
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@

$(BUILD_DIR)/driver_api.o: src/kernel/module/driver_api.c \
		src/include/kernel/cyclone_net.h \
		src/include/kernel/udp_socket.h src/include/kernel/tcp_socket.h \
		src/include/kernel/network_service.h | $(BUILD_DIR)
	$(CC) $(KERNEL_CFLAGS) -Iinclude -c $< -o $@
