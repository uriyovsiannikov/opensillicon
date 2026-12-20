#include <stdint.h>

#include "arch/x86_64/lapic.h"
#include "kernel/vmm.h"
#include "kernel/log.h"

#define IA32_APIC_BASE 0x1bU
#define APIC_BASE_ENABLE (1ULL << 11)
#define APIC_BASE_X2 (1ULL << 10)
#define APIC_PHYSICAL_MASK 0x000ffffffffff000ULL
#define X2APIC_MSR(offset) (0x800U + ((offset) >> 4))
#define LAPIC_SVR 0x0f0U
#define LAPIC_ID 0x020U
#define LAPIC_TPR 0x080U
#define LAPIC_ICR_LOW 0x300U
#define LAPIC_ICR_HIGH 0x310U
#define LAPIC_LVT_TIMER 0x320U
#define LAPIC_LVT_THERMAL 0x330U
#define LAPIC_LVT_PERF 0x340U
#define LAPIC_LVT_LINT0 0x350U
#define LAPIC_LVT_LINT1 0x360U
#define LAPIC_LVT_ERROR 0x370U
#define LAPIC_LVT_MASKED (1U << 16)
#define LAPIC_TIMER_DIVIDE 0x3e0U
#define LAPIC_TIMER_INITIAL 0x380U
#define LAPIC_TIMER_CURRENT 0x390U
#define LAPIC_EOI 0x0b0U
#define LAPIC_TIMER_PERIODIC (1U << 17)
#define PIT_CHANNEL2 0x42U
#define PIT_COMMAND 0x43U
#define PIT_SPEAKER 0x61U
#define PIT_FREQUENCY 1193182U
#define PIT_POLL_LIMIT 1000000U
#define LAPIC_IPI_POLL_LIMIT 10000000U

static volatile uint32_t *lapic_registers;
static uint64_t lapic_physical;
static bool x2apic;

bool
lapic_is_x2apic(void)
{
	return x2apic;
}

static bool
lapic_ready(void)
{
	return x2apic || lapic_registers != NULL;
}

static inline void
outb(uint16_t port, uint8_t value)
{
	__asm__ volatile ("outb %0, %1" : : "a" (value), "Nd" (port));
}

static inline uint8_t
inb(uint16_t port)
{
	uint8_t value;

	__asm__ volatile ("inb %1, %0" : "=a" (value) : "Nd" (port));
	return value;
}

static uint64_t
read_msr(uint32_t msr)
{
	uint32_t low;
	uint32_t high;

	__asm__ volatile ("rdmsr" : "=a" (low), "=d" (high) : "c" (msr));
	return ((uint64_t)high << 32) | low;
}

static void
write_msr(uint32_t msr, uint64_t value)
{
	__asm__ volatile ("wrmsr" : : "c" (msr), "a" ((uint32_t)value),
	    "d" ((uint32_t)(value >> 32)));
}

static uint32_t
lapic_read(uint32_t offset)
{
	if (x2apic)
		return (uint32_t)read_msr(X2APIC_MSR(offset));
	return lapic_registers[offset / sizeof(uint32_t)];
}

static void
lapic_write(uint32_t offset, uint32_t value)
{
	if (x2apic)
		write_msr(X2APIC_MSR(offset), value);
	else
		lapic_registers[offset / sizeof(uint32_t)] = value;
}

static void
lapic_setup(void)
{
	lapic_write(LAPIC_TPR, 0);
	lapic_write(LAPIC_LVT_TIMER,
	    lapic_read(LAPIC_LVT_TIMER) | LAPIC_LVT_MASKED);
	lapic_write(LAPIC_LVT_THERMAL,
	    lapic_read(LAPIC_LVT_THERMAL) | LAPIC_LVT_MASKED);
	lapic_write(LAPIC_LVT_PERF,
	    lapic_read(LAPIC_LVT_PERF) | LAPIC_LVT_MASKED);
	lapic_write(LAPIC_LVT_LINT0,
	    lapic_read(LAPIC_LVT_LINT0) | LAPIC_LVT_MASKED);
	lapic_write(LAPIC_LVT_LINT1,
	    lapic_read(LAPIC_LVT_LINT1) | LAPIC_LVT_MASKED);
	lapic_write(LAPIC_LVT_ERROR,
	    lapic_read(LAPIC_LVT_ERROR) | LAPIC_LVT_MASKED);
	lapic_write(LAPIC_SVR, 0x1ffU);
}

static bool
local_base(uint64_t *base)
{
	uint32_t eax = 1, ebx, ecx, edx;
	__asm__ volatile ("cpuid" : "+a" (eax), "=b" (ebx), "=c" (ecx),
	    "=d" (edx));
	if (!(edx & (1U << 9)))
		return false;
	*base = read_msr(IA32_APIC_BASE);
	return !(*base & APIC_BASE_X2) ||
	    ((*base & APIC_BASE_ENABLE) && (ecx & (1U << 21)));
}

bool
lapic_init(void)
{
	uint64_t base;
	if (lapic_ready() || !vmm_kernel_address_space() || !local_base(&base))
		return false;
	/* Keep the mode selected by firmware and Limine, including locked x2APIC. */
	if (base & APIC_BASE_X2) {
		x2apic = true;
	} else {
		uint64_t physical = base & APIC_PHYSICAL_MASK;
		uint64_t address = vmm_vmalloc_start();
		if (!physical || !vmm_map_page(vmm_kernel_address_space(), address,
		    physical, VMM_WRITE | VMM_UNCACHED))
			return false;
		write_msr(IA32_APIC_BASE, base | APIC_BASE_ENABLE);
		lapic_registers = (volatile uint32_t *)(uintptr_t)address;
		lapic_physical = physical;
	}
	lapic_setup();
	return true;
}

bool
lapic_ap_init(uint32_t expected_apic_id)
{
	uint64_t base;
	if (!lapic_ready() || !local_base(&base) ||
	    ((base & APIC_BASE_X2) != 0) != x2apic)
		return false;
	if (!x2apic) {
		if ((base & APIC_PHYSICAL_MASK) != lapic_physical)
			return false;
		write_msr(IA32_APIC_BASE, base | APIC_BASE_ENABLE);
	}
	if (lapic_id() != expected_apic_id)
		return false;
	lapic_setup();
	return true;
}

uint32_t
lapic_id(void)
{
	if (x2apic)
		return lapic_read(LAPIC_ID);
	return lapic_registers == NULL ? UINT32_MAX : lapic_read(LAPIC_ID) >> 24;
}

static bool
lapic_send(uint32_t apic_id, uint32_t command)
{
	uint32_t polls;
	if (!lapic_ready() || apic_id == UINT32_MAX)
		return false;
	if (x2apic) {
		/* Publish shared requests before the non-serializing ICR write. */
		__asm__ volatile ("mfence; lfence" ::: "memory");
		write_msr(X2APIC_MSR(LAPIC_ICR_LOW), ((uint64_t)apic_id << 32) | command);
		return true;
	}
	if (apic_id >= UINT8_MAX)
		return false;
	for (polls = 0; polls < LAPIC_IPI_POLL_LIMIT; polls++) {
		if ((lapic_read(LAPIC_ICR_LOW) & (1U << 12)) == 0)
			break;
		__asm__ volatile ("pause" : : : "memory");
	}
	if (polls == LAPIC_IPI_POLL_LIMIT)
		return false;
	lapic_write(LAPIC_ICR_HIGH, apic_id << 24);
	__atomic_thread_fence(__ATOMIC_RELEASE);
	lapic_write(LAPIC_ICR_LOW, command);
	for (polls = 0; polls < LAPIC_IPI_POLL_LIMIT; polls++) {
		if ((lapic_read(LAPIC_ICR_LOW) & (1U << 12)) == 0)
			return true;
		__asm__ volatile ("pause" : : : "memory");
	}
	return false;
}

bool
lapic_send_ipi(uint32_t apic_id, uint8_t vector)
{
	return vector >= 32 && vector != UINT8_MAX && lapic_send(apic_id, vector);
}

bool
lapic_send_nmi(uint32_t apic_id)
{
	return lapic_send(apic_id, 4U << 8);
}

static uint64_t
read_tsc(void)
{
	uint32_t lo, hi;
	__asm__ volatile ("lfence; rdtsc" : "=a" (lo), "=d" (hi) : : "memory");
	return ((uint64_t)hi << 32) | lo;
}

/* Measure one scheduler tick without depending on legacy PIT channel 2.
 * Scale by the actual interval in case a VM was briefly descheduled. */
static bool
calibrate_tsc(uint64_t interval, uint32_t *initial_count)
{
	uint64_t start = read_tsc();
	lapic_write(LAPIC_TIMER_INITIAL, UINT32_MAX);
	for (uint32_t i = 0; i < 10000000U; i++) {
		if (read_tsc() - start >= interval) {
			uint32_t current = lapic_read(LAPIC_TIMER_CURRENT);
			uint64_t elapsed = read_tsc() - start;
			lapic_write(LAPIC_TIMER_INITIAL, 0);
			if (!current || current == UINT32_MAX || elapsed < interval)
				return false;
			*initial_count = (UINT32_MAX - current) * interval / elapsed;
			return *initial_count != 0;
		}
		__asm__ volatile ("pause");
	}
	lapic_write(LAPIC_TIMER_INITIAL, 0);
	return false;
}

bool
lapic_timer_calibrate(uint32_t frequency, uint64_t tsc_hz, uint32_t *initial_count)
{
	uint32_t pit_count;
	uint32_t current;
	uint32_t elapsed;
	uint32_t i;
	uint8_t speaker_state;
	bool started = false;
	bool completed = false;

	if (!lapic_ready() || frequency == 0 || initial_count == NULL)
		return false;
	pit_count = PIT_FREQUENCY / frequency;
	if (pit_count == 0 || pit_count > UINT16_MAX)
		return false;
	lapic_write(LAPIC_TIMER_DIVIDE, 0x3U);
	lapic_write(LAPIC_LVT_TIMER, LAPIC_LVT_MASKED | 0x20U);
	uint64_t interval = tsc_hz / frequency;
	if (interval && interval <= UINT32_MAX) {
		klog("timer: calibrating LAPIC against TSC\n");
		if (calibrate_tsc(interval, initial_count))
			return true;
	}
	klog("timer: calibrating LAPIC against PIT\n");
	speaker_state = inb(PIT_SPEAKER);
	outb(PIT_SPEAKER, speaker_state & (uint8_t)~0x03U);
	outb(PIT_COMMAND, 0xb0U);
	outb(PIT_CHANNEL2, (uint8_t)pit_count);
	outb(PIT_CHANNEL2, (uint8_t)(pit_count >> 8));
	lapic_write(LAPIC_TIMER_INITIAL, UINT32_MAX);
	outb(PIT_SPEAKER, (speaker_state & (uint8_t)~0x02U) | 0x01U);
	for (i = 0; i < PIT_POLL_LIMIT; i++) {
		if ((inb(PIT_SPEAKER) & 0x20U) == 0) {
			started = true;
			break;
		}
	}
	if (started) {
		for (i = 0; i < PIT_POLL_LIMIT; i++) {
			if ((inb(PIT_SPEAKER) & 0x20U) != 0) {
				completed = true;
				break;
			}
		}
	}
	current = lapic_read(LAPIC_TIMER_CURRENT);
	lapic_write(LAPIC_TIMER_INITIAL, 0);
	outb(PIT_SPEAKER, speaker_state);
	if (!completed)
		return false;
	elapsed = UINT32_MAX - current;
	if (elapsed == 0)
		return false;
	*initial_count = elapsed;
	return true;
}

bool
lapic_timer_start(uint8_t vector, uint32_t initial_count)
{
	if (!lapic_ready() || vector < 32 || vector == 255 ||
	    initial_count == 0)
		return false;
	lapic_write(LAPIC_TIMER_DIVIDE, 0x3U);
	lapic_write(LAPIC_LVT_TIMER, LAPIC_TIMER_PERIODIC | vector);
	lapic_write(LAPIC_TIMER_INITIAL, initial_count);
	return true;
}

void
lapic_eoi(void)
{
	if (lapic_ready())
		lapic_write(LAPIC_EOI, 0);
}
