#include "syscall_internal.h"
#include "abi/sysctl.h"
#include "abi/inet.h"
#include "kernel/cyclone_net.h"
#include "kernel/pmm.h"
#include "kernel/text.h"
#include "kernel/sysinfo.h"
#include "kernel/heap.h"
#include "kernel/timer.h"
#include "kernel/driver_api.h"
#include "kernel/fd.h"
#include "kernel/smp.h"
#include "kernel/version.h"

#include "arch/x86_64/acpi.h"
#include "arch/x86_64/reset.h"
#include "kernel/block.h"
#include "kernel/module.h"
#include "kernel/process.h"
#include "kernel/vfs.h"
#include "kernel/vmm.h"

#include <string.h>

struct sysctl_value {
	union {
		int32_t integer;
		uint64_t wide;
		struct os_ipv4_config ipv4;
		uint8_t dns[4];
		struct os_process_info processes[OS_PROCESS_INFO_MAX];
	} number;
	void *allocated;
	const void *data;
	size_t size;
};

static int sysctl_report(enum kernel_info_kind kind, struct sysctl_value *value)
{
	struct kernel_info_report *report = kheap_alloc(sizeof(*report));
	if (report == NULL)
		return ENOMEM;
	value->allocated = report;
	int result = kernel_info_snapshot(kind, report);
	if (result != 0)
		return -result;
	value->data = report->content;
	value->size = report->content_length + 1;
	return 0;
}

static int sysctl_value(const int name[2], struct sysctl_value *value)
{
	const char *text = NULL;
	if (name[0] == CTL_KERN) {
		switch (name[1]) {
		case KERN_BOOTARGS:
			text = kernel_info_bootargs();
			break;
		case KERN_DRIVERAPI:
			value->number.integer = kernel_driver_api_version();
			break;
		case KERN_MODULES:
			return sysctl_report(KERNEL_INFO_MODULES, value);
		case KERN_UPTIME_NS:
			value->number.wide = timer_monotonic_ns();
			value->data = &value->number.wide;
			value->size = sizeof(value->number.wide);
			return 0;
		case KERN_OSTYPE:
			text = KERNEL_OSTYPE;
			break;
		case KERN_OSRELEASE:
			text = KERNEL_OSRELEASE;
			break;
		case KERN_VERSION:
			text = KERNEL_VERSION;
			break;
		case KERN_HOSTNAME:
			text = KERNEL_HOSTNAME;
			break;
		case KERN_PROC_ALL: {
			int count = process_info_snapshot(
			    value->number.processes, OS_PROCESS_INFO_MAX);
			if (count < 0)
				return -count;
			value->data = value->number.processes;
			value->size =
			    (size_t)count * sizeof(value->number.processes[0]);
			return 0;
		}
		case KERN_MAXFILESPERPROC:
			value->number.integer = FD_TABLE_CAPACITY;
			break;
		default:
			return ENOENT;
		}
	} else if (name[0] == CTL_VM) {
		switch (name[1]) {
		case VM_FREEPAGES:
			value->number.wide = pmm_free_pages();
			break;
		case VM_TEXTPAGES:
		case VM_TEXTREFS:
			value->number.wide = text_page_count(name[1] == VM_TEXTREFS);
			break;
		default:
			return ENOENT;
		}
		value->data = &value->number.wide;
		value->size = sizeof(value->number.wide);
		return 0;
	} else if (name[0] == CTL_NET) {
		switch (name[1]) {
		case NET_INTERFACE:
			text = cyclone_net_device_name();
			if (text == NULL)
				return ENXIO;
			break;
		case NET_IPV4_CONFIG:
			if (!cyclone_net_ipv4_config(value->number.ipv4.address,
				value->number.ipv4.netmask,
				value->number.ipv4.gateway))
				return EAGAIN;
			value->data = &value->number.ipv4;
			value->size = sizeof(value->number.ipv4);
			return 0;
		case NET_IPV4_DNS:
			if (!cyclone_net_dns_server(value->number.dns))
				return EAGAIN;
			value->data = value->number.dns;
			value->size = sizeof(value->number.dns);
			return 0;
		default:
			return ENOENT;
		}
	} else if (name[0] == CTL_HW) {
		switch (name[1]) {
		case HW_CPUINFO:
			return sysctl_report(KERNEL_INFO_CPU, value);
		case HW_PCI:
			return sysctl_report(KERNEL_INFO_PCI, value);
		case HW_USB:
			return sysctl_report(KERNEL_INFO_USB, value);
		case HW_DISKS:
			return sysctl_report(KERNEL_INFO_DISKS, value);
		case HW_NETPCI:
			return sysctl_report(KERNEL_INFO_NETPCI, value);
		case HW_AUDIOPCI:
			return sysctl_report(KERNEL_INFO_AUDIOPCI, value);
		case HW_MACHINE:
		case HW_MACHINE_ARCH:
			text = KERNEL_MACHINE;
			break;
		case HW_NCPU:
			value->number.integer = (int32_t)smp_online_count();
			break;
		case HW_BYTEORDER:
			value->number.integer = 1234;
			break;
		case HW_PAGESIZE:
			value->number.integer = PMM_PAGE_SIZE;
			break;
		case HW_PHYSMEM:
			if (pmm_usable_pages() > UINT64_MAX / PMM_PAGE_SIZE)
				return EOVERFLOW;
			value->number.wide = pmm_usable_pages() * PMM_PAGE_SIZE;
			value->data = &value->number.wide;
			value->size = sizeof(value->number.wide);
			return 0;
		default:
			return ENOENT;
		}
	} else {
		return ENOENT;
	}
	if (text == NULL) {
		value->data = &value->number.integer;
		value->size = sizeof(value->number.integer);
		return 0;
	}
	value->data = text;
	value->size = strlen(text) + 1;
	return 0;
}

static struct interrupt_frame *sysctl_copy_result(
    struct interrupt_frame *frame, const struct sysctl_value *value)
{
	struct address_space *space = vmm_active_address_space();
	uint64_t capacity = 0;
	if (frame->r10 == 0) {
		if (frame->rdx != 0)
			syscall_error(frame, EFAULT);
		else
			frame->rax = 0;
		return frame;
	}
	if (!vmm_validate_user_write(space, frame->r10, sizeof(capacity)) ||
	    (frame->rdx != 0 && !vmm_copy_from_user(space, &capacity,
				    frame->r10, sizeof(capacity)))) {
		syscall_error(frame, EFAULT);
		return frame;
	}
	uint64_t amount = frame->rdx == 0	   ? value->size
			  : capacity < value->size ? capacity
						   : value->size;
	if (frame->rdx != 0 && amount != 0 &&
	    !vmm_copy_to_user(space, frame->rdx, value->data, (size_t)amount)) {
		syscall_error(frame, EFAULT);
		return frame;
	}
	if (!vmm_copy_to_user(space, frame->r10, &amount, sizeof(amount))) {
		syscall_error(frame, EFAULT);
		return frame;
	}
	if (frame->rdx != 0 && capacity < value->size)
		syscall_error(frame, ENOMEM);
	else
		frame->rax = 0;
	return frame;
}

static struct interrupt_frame *syscall_sysctl(struct interrupt_frame *frame)
{
	int name[2];
	struct sysctl_value value = {0};
	if (frame->rsi != 2) {
		syscall_error(frame, EINVAL);
		return frame;
	}
	if (!vmm_copy_from_user(
		vmm_active_address_space(), name, frame->rdi, sizeof(name))) {
		syscall_error(frame, EFAULT);
		return frame;
	}
	/* Writes must not cause even a read-only snapshot to enumerate
	 * hardware. */
	if (frame->r8 != 0 || frame->r9 != 0) {
		syscall_error(frame, frame->r8 ? EPERM : EINVAL);
		return frame;
	}
	int error = sysctl_value(name, &value);
	if (error)
		syscall_error(frame, error);
	else
		frame = sysctl_copy_result(frame, &value);
	if (value.allocated != NULL)
		kheap_free(value.allocated);
	return frame;
}
static uint64_t
errno_from_module(enum kernel_module_error error)
{
	switch (error) {
	case KERNEL_MODULE_OK: return 0;
	case KERNEL_MODULE_NO_MEMORY: return 12U;
	case KERNEL_MODULE_ALREADY_LOADED: return 17U;
	case KERNEL_MODULE_NOT_FOUND: return 2U;
	case KERNEL_MODULE_BUSY: return 16U;
	case KERNEL_MODULE_INIT_FAILED: return 6U;
	case KERNEL_MODULE_IO_ERROR: return 5U;
	case KERNEL_MODULE_UNSUPPORTED:
	case KERNEL_MODULE_UNSUPPORTED_RELOCATION: return 95U;
	default: return EINVAL;
	}
}

struct interrupt_frame *
syscall_system_bsp(struct interrupt_frame *frame)
{
	uint64_t number = frame->rax;

	switch (number) {
	case SYSCALL_SYSCTL:
		return syscall_sysctl(frame);
	case SYSCALL_POWER_CONTROL: {
		struct os_credentials credentials;
		if (!process_current_credentials(&credentials) ||
		    credentials.effective_uid != 0) {
			syscall_error(frame, EPERM);
			break;
		}
		if (frame->rdi != POWER_CONTROL_POWEROFF &&
		    frame->rdi != POWER_CONTROL_REBOOT) {
			syscall_error(frame, EINVAL);
			break;
		}
		int result = block_flush_all();
		if (result != 0) {
			syscall_error(frame, errno_from_kernel(result));
			break;
		}
		if (frame->rdi == POWER_CONTROL_POWEROFF)
			acpi_poweroff();
		else
			arch_reboot();
		/* A completed firmware transition does not return to its caller. */
		syscall_error(frame, EIO);
		break;
	}
	case SYSCALL_KLDLOAD:
		{
			char path[VFS_PATH_MAX], canonical[VFS_PATH_MAX];
			char name[KERNEL_MODULE_NAME_MAX + 1U];
			struct os_credentials credentials;
			struct fd_object *file = NULL;
			size_t name_length;
			int result;
			enum kernel_module_error module_error;
			if (!process_current_credentials(&credentials) ||
			    credentials.effective_uid != 0) {
				syscall_error(frame, 1U);
				break;
			}
			result = copy_user_string(frame->rdi, path, sizeof(path));
			if (result == 0)
				result = process_resolve_path(path, canonical,
				    sizeof(canonical));
			if (result != 0) {
				syscall_error(frame, errno_from_kernel(result));
				break;
			}
			name_length = strlen(canonical);
			while (name_length != 0 && canonical[name_length - 1U] != '/')
				name_length--;
			{
				size_t begin = name_length;
				name_length = strlen(canonical) - begin;
				if (name_length > 3U &&
				    canonical[begin + name_length - 3U] == '.' &&
				    canonical[begin + name_length - 2U] == 'k' &&
				    canonical[begin + name_length - 1U] == 'o')
					name_length -= 3U;
				if (name_length == 0 || name_length > KERNEL_MODULE_NAME_MAX) {
					syscall_error(frame, EINVAL);
					break;
				}
				memcpy(name, canonical + begin, name_length);
				name[name_length] = '\0';
			}
			result = vfs_open_as(canonical, OS_O_RDONLY, 0, 0, 0, &file);
			if (result != 0) {
				syscall_error(frame, errno_from_kernel(result));
				break;
			}
			module_error = kernel_module_load_file(name, file);
			fd_object_put(file);
			if (module_error != KERNEL_MODULE_OK)
				syscall_error(frame, errno_from_module(module_error));
			else
				frame->rax = 0;
		}
		break;
	case SYSCALL_KLDUNLOAD:
		{
			char name[KERNEL_MODULE_NAME_MAX + 1U];
			struct os_credentials credentials;
			enum kernel_module_error module_error;
			int result;
			if (!process_current_credentials(&credentials) ||
			    credentials.effective_uid != 0) {
				syscall_error(frame, 1U);
				break;
			}
			result = copy_user_string(frame->rdi, name, sizeof(name));
			if (result != 0) {
				syscall_error(frame, (uint64_t)-result);
				break;
			}
			module_error = kernel_module_unload(name);
			if (module_error != KERNEL_MODULE_OK)
				syscall_error(frame, errno_from_module(module_error));
			else
				frame->rax = 0;
		}
		break;
	default:
		syscall_error(frame, ENOSYS);
		break;
	}
	return frame;
}
