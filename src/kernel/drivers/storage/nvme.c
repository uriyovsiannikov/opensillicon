#include <string.h>

#include "arch/x86_64/nvme.h"
#include "arch/x86_64/pci_resource.h"
#include "kernel/block.h"
#include "kernel/dma.h"
#include "kernel/errno.h"
#include "kernel/log.h"
#include "kernel/spinlock.h"
#include "kernel/timer.h"

/* NVM Express PCIe transport, one outstanding command per controller. */
#define MAX_CONTROLLERS 4U
#define PAGE 4096U
#define DEPTH 16U
#define NSID 1U
#define CAP 0x00
#define INTMS 0x0c
#define CC 0x14
#define CSTS 0x1c
#define AQA 0x24
#define ASQ 0x28
#define ACQ 0x30
#define DBS 0x1000

struct command {
	uint32_t op, nsid;
	uint64_t reserved, metadata, prp1, prp2;
	uint32_t cdw10, cdw11, cdw12, cdw13, cdw14, cdw15;
};

struct completion {
	uint32_t result, reserved;
	uint16_t sq_head, sq_id, cid, status;
};

_Static_assert(sizeof(struct command) == 64, "NVMe submission entry");
_Static_assert(sizeof(struct completion) == 16, "NVMe completion entry");

struct queue {
	struct command *sq;
	volatile struct completion *cq;
	volatile uint32_t *submit, *complete;
	uint16_t tail, head, phase;
};

struct controller {
	struct pci_device_lease lease;
	struct pci_mmio_lease mapping;
	volatile uint32_t *regs;
	struct dma_buffer rings, data;
	struct queue queues[2];
	struct spinlock lock;
	struct block_device disk;
	uint8_t *page;
	uint16_t cid;
	bool failed;
};

static struct controller controllers[MAX_CONTROLLERS];
static unsigned int controller_count;

static bool
ready(struct controller *c, bool enabled, uint64_t timeout)
{
	uint64_t start = timer_monotonic_ns();
	/* Early boot may lack a running tick source. Always bound the loop. */
	for (unsigned int i = 0; i < 100000000U; i++) {
		uint32_t status = c->regs[CSTS / 4];
		if (status == UINT32_MAX || (enabled && (status & 2)))
			return false;
		if ((status & 1) == (unsigned int)enabled)
			return true;
		if (!(i & 255) && timer_monotonic_ns() - start >= timeout)
			break;
		__asm__ volatile ("pause");
	}
	return false;
}

static int
submit(struct controller *c, unsigned int id, struct command cmd, bool data)
{
	struct queue *q = &c->queues[id];
	if (c->failed)
		return -EIO;
	if (data && !dma_device_acquire(c->data, &cmd.prp1))
		return -EIO;
	cmd.op |= (uint32_t)++c->cid << 16;
	q->sq[q->tail] = cmd;
	q->tail = (q->tail + 1) % DEPTH;
	__asm__ volatile ("sfence" ::: "memory");
	*q->submit = q->tail;

	volatile struct completion *entry = &q->cq[q->head];
	uint64_t start = timer_monotonic_ns();
	for (unsigned int i = 0; i < 100000000U; i++) {
		uint16_t status = entry->status;
		if ((status & 1) == q->phase) {
			__asm__ volatile ("lfence" ::: "memory");
			if (entry->cid != c->cid || entry->sq_id != id)
				break;
			if (++q->head == DEPTH) {
				q->head = 0;
				q->phase ^= 1;
			}
			*q->complete = q->head;
			if (data && !dma_device_complete(c->data))
				break;
			if (status & 0xffeU) {
				klog("nvme: command status ");
				klog_u64(status >> 1);
				klog("\n");
				return -EIO;
			}
			return 0;
		}
		if (!(i & 1023) && ((c->regs[CSTS / 4] & 2) ||
		    timer_monotonic_ns() - start >= 30000000000ULL))
			break;
		__asm__ volatile ("pause");
	}
	/* A late DMA completion could still target the bounce page. */
	c->failed = true;
	klog("nvme: completion timeout or invalid queue state, controller offline\n");
	return -ETIMEDOUT;
}

static void
identify_text(char *dst, const uint8_t *src, size_t length)
{
	while (length && src[length - 1] == ' ')
		length--;
	for (size_t i = 0; i < length; i++)
		dst[i] = src[i] >= 32 && src[i] <= 126 ? src[i] : '?';
	dst[length] = 0;
}

static bool
identify(struct controller *c)
{
	struct block_device *disk = &c->disk;
	if (submit(c, 0, (struct command){ .op = 6, .cdw10 = 1 }, true))
		return false;
	identify_text(disk->ident, c->page + 4, 20);
	identify_text(disk->model, c->page + 24, 40);
	if (submit(c, 0, (struct command){ .op = 6, .nsid = NSID }, true))
		return false;
	/* Accept plain NVM namespaces without separate metadata or protection. */
	uint8_t format = c->page[26] & 15;
	if ((c->page[26] & 0x60) || format > c->page[25] || (c->page[29] & 7))
		return false;
	uint8_t *lbaf = c->page + 128 + 4 * format;
	if (lbaf[0] || lbaf[1] || (lbaf[2] != 9 && lbaf[2] != 12))
		return false;
	memcpy(&disk->sector_count, c->page, sizeof(disk->sector_count));
	disk->logical_sector_size = 1U << lbaf[2];
	return disk->sector_count != 0;
}

static bool
start(struct controller *c, struct dma_buffer_info *rings, uint32_t stride,
    uint64_t timeout)
{
	for (unsigned int i = 0; i < 2; i++) {
		struct queue *q = &c->queues[i];
		uint8_t *base = (uint8_t *)rings->cpu_virtual_address + 2 * i * PAGE;
		q->sq = (void *)base;
		q->cq = (void *)(base + PAGE);
		q->phase = 1;
		q->submit = c->regs + DBS / 4 + 2 * i * stride;
		q->complete = q->submit + stride;
	}
	uint64_t addr = rings->device_address;
	c->regs[INTMS / 4] = UINT32_MAX;
	c->regs[AQA / 4] = ((DEPTH - 1) << 16) | (DEPTH - 1);
	c->regs[ASQ / 4] = (uint32_t)addr;
	c->regs[ASQ / 4 + 1] = addr >> 32;
	c->regs[ACQ / 4] = (uint32_t)(addr + PAGE);
	c->regs[ACQ / 4 + 1] = (addr + PAGE) >> 32;
	c->regs[CC / 4] = (4U << 20) | (6U << 16) | 1;
	if (!ready(c, true, timeout) || !identify(c))
		return false;
	/* Set Features: request one SQ/CQ pair, then create CQ before SQ. */
	uint32_t size_id = ((DEPTH - 1) << 16) | 1;
	return !submit(c, 0, (struct command){ .op = 9, .cdw10 = 7 }, false) &&
	    !submit(c, 0, (struct command){ .op = 5, .prp1 = addr + 3 * PAGE,
	        .cdw10 = size_id, .cdw11 = 1 }, false) &&
	    !submit(c, 0, (struct command){ .op = 1, .prp1 = addr + 2 * PAGE,
	        .cdw10 = size_id, .cdw11 = (1U << 16) | 1 }, false);
}

static int
transfer(struct block_device *disk, uint64_t lba, uint32_t count,
    uint8_t *dst, const uint8_t *src)
{
	struct controller *c = disk->context;
	uint32_t limit = PAGE / disk->logical_sector_size;
	while (count) {
		uint32_t n = count < limit ? count : limit;
		size_t bytes = n * disk->logical_sector_size;
		uint64_t flags = spinlock_lock_irqsave(&c->lock);
		if (c->failed) {
			spinlock_unlock_irqrestore(&c->lock, flags);
			return -EIO;
		}
		if (src)
			memcpy(c->page, src, bytes);
		int error = submit(c, 1, (struct command){
		    .op = src ? 1U : 2U, .nsid = NSID, .cdw10 = (uint32_t)lba,
		    .cdw11 = lba >> 32, .cdw12 = n - 1 }, true);
		if (!error && dst)
			memcpy(dst, c->page, bytes);
		spinlock_unlock_irqrestore(&c->lock, flags);
		if (error)
			return error;
		if (src)
			src += bytes;
		else
			dst += bytes;
		count -= n;
		lba += n;
	}
	return 0;
}

static int
nvme_read(struct block_device *d, uint64_t lba, uint32_t n, void *p)
{
	return transfer(d, lba, n, p, NULL);
}

static int
nvme_write(struct block_device *d, uint64_t lba, uint32_t n, const void *p)
{
	return transfer(d, lba, n, NULL, p);
}

static int
nvme_flush(struct block_device *d)
{
	struct controller *c = d->context;
	uint64_t flags = spinlock_lock_irqsave(&c->lock);
	int error = submit(c, 1, (struct command){ .nsid = NSID }, false);
	spinlock_unlock_irqrestore(&c->lock, flags);
	return error;
}

static const struct block_device_operations ops = {
	.read = nvme_read, .write = nvme_write, .flush = nvme_flush
};

static bool
set_command(const struct pci_device_info *pci, uint16_t command)
{
	uint32_t value;
	return pci_config_write(pci->segment, pci->bus, pci->device, pci->function,
	    4, 16, command) && pci_config_read(pci->segment, pci->bus, pci->device,
	    pci->function, 4, 16, &value) && value == command;
}

void
nvme_discover(const struct pci_device_info *pci)
{
	if (controller_count >= MAX_CONTROLLERS || (pci->header_type & 0x7f) ||
	    !dma_identity_addressing_available())
		return;
	struct controller *c = &controllers[controller_count];
	struct pci_bar_resource bar;
	struct dma_buffer_info rings, data;
	volatile void *address;
	bool pinned = false;
	if (!pci_device_claim(pci, &c->lease))
		return;
	klog("nvme: probing PCI controller\n");
	if (!pci_bar_probe_size(&c->lease, 0, &bar) || bar.prefetchable ||
	    bar.aperture_size < 8192 || !pci_mmio_map(&c->lease, &bar, 0,
	    bar.aperture_size < 16384 ? 8192 : 16384, &c->mapping))
		goto release;
	if (!pci_mmio_lease_address(&c->mapping, &address) ||
	    !set_command(pci, pci->command | 2U))
		goto unmap;
	c->regs = address;
	uint32_t low = c->regs[CAP / 4], high = c->regs[CAP / 4 + 1];
	uint32_t stride = 1U << (high & 15);
	uint64_t timeout = ((low >> 24) + 1ULL) * 500000000ULL;
	if (low == UINT32_MAX || !(high & (1U << 5)) || (high & 0xf0000) ||
	    (low & 0xffff) < DEPTH - 1 || DBS + 12 * stride + 4 > c->mapping.length)
		goto unmap;
	if (!dma_alloc(4 * PAGE, PAGE, 64, &c->rings) ||
	    !dma_buffer_query(c->rings, &rings) ||
	    !dma_alloc(PAGE, PAGE, 64, &c->data) ||
	    !dma_buffer_query(c->data, &data) || !dma_descriptor_ring_pin(c->rings))
		goto unmap;
	pinned = true;
	c->page = data.cpu_virtual_address;
	c->regs[CC / 4] = 0;
	if (!ready(c, false, timeout) || !set_command(pci, pci->command | 6U))
		goto unmap;
	c->disk = (struct block_device){ .name = "nvme0n1", .context = c, .operations = &ops };
	c->disk.name[4] += controller_count;
	if (start(c, &rings, stride, timeout) && !block_device_register(&c->disk)) {
		controller_count++;
		klog("nvme: registered ");
		klog(c->disk.name);
		klog(" ");
		klog(c->disk.model);
		klog(" sectors=");
		klog_u64(c->disk.sector_count);
		klog(" bytes/sector=");
		klog_u64(c->disk.logical_sector_size);
		klog("\n");
		return;
	}
	c->regs[CC / 4] = 0;
	if (!ready(c, false, timeout)) {
		klog("nvme: reset timed out, retaining DMA resources\n");
		controller_count++;
		return;
	}
	if (!dma_buffer_query(c->data, &data))
		(void)dma_device_complete(c->data);
unmap:
	if (pinned)
		(void)dma_descriptor_ring_unpin(c->rings);
	if (c->rings.generation)
		(void)dma_free(c->rings);
	if (c->data.generation)
		(void)dma_free(c->data);
	(void)set_command(pci, pci->command);
	(void)pci_mmio_release(&c->mapping);
release:
	(void)pci_device_release(&c->lease);
	memset(c, 0, sizeof(*c));
	klog("nvme: controller initialization failed\n");
}
