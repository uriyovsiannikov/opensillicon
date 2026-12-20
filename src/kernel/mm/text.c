#include "kernel/text.h"
#include "kernel/heap.h"
#include "kernel/pmm.h"
#include "kernel/spinlock.h"
#include "kernel/vmm.h"

/* Inode numbers can be reused or collide across mounts. They select
 * candidates only. Compare the entire immutable snapshot before reuse. */
#define BUCKETS 512
struct text_page {
	uint64_t inode, offset, physical, refs;
	struct text_page *by_file, *by_frame;
};

static struct text_page *files[BUCKETS], *frames[BUCKETS];
static struct spinlock lock = SPINLOCK_INITIALIZER;
static uint64_t pages, references;

static struct text_page **
file_slot(uint64_t inode, uint64_t offset)
{
	return &files[(inode * 31 + offset / PMM_PAGE_SIZE) % BUCKETS];
}

static struct text_page **
frame_slot(uint64_t physical)
{
	struct text_page **slot = &frames[physical / PMM_PAGE_SIZE % BUCKETS];
	while (*slot && (*slot)->physical != physical)
		slot = &(*slot)->by_frame;
	return slot;
}

static uint64_t *
data(uint64_t physical)
{
	return (uint64_t *)(uintptr_t)(vmm_hhdm_offset() + physical);
}

static bool
same_bytes(uint64_t physical, const uint64_t *bytes)
{
	const uint64_t *stored = data(physical);
	for (size_t i = 0; i < PMM_PAGE_SIZE / sizeof(*stored); i++)
		if (stored[i] != bytes[i])
			return false;
	return true;
}

bool
text_page_acquire(uint64_t inode, uint64_t offset, const void *bytes,
    uint64_t *physical)
{
	struct text_page **slot = file_slot(inode, offset);
	struct text_page *fresh = NULL;
	for (;;) {
		uint64_t flags = spinlock_lock_irqsave(&lock);
		for (struct text_page *p = *slot; p; p = p->by_file) {
			if (p->inode != inode || p->offset != offset ||
			    !same_bytes(p->physical, bytes))
				continue;
			p->refs++;
			references++;
			*physical = p->physical;
			spinlock_unlock_irqrestore(&lock, flags);
			if (fresh) {
				(void)pmm_free_page(fresh->physical);
				(void)kheap_free(fresh);
			}
			return true;
		}
		if (fresh) {
			struct text_page **frame = frame_slot(fresh->physical);
			fresh->by_frame = *frame;
			*frame = fresh;
			fresh->by_file = *slot;
			*slot = fresh;
			pages++;
			references++;
			*physical = fresh->physical;
			spinlock_unlock_irqrestore(&lock, flags);
			return true;
		}
		spinlock_unlock_irqrestore(&lock, flags);

		/* Do not allocate or call the filesystem under the cache lock.
		 * Recheck for a concurrent insertion after filling the frame. */
		fresh = kheap_alloc(sizeof(*fresh));
		if (!fresh)
			return false;
		if (!pmm_alloc_page(&fresh->physical)) {
			(void)kheap_free(fresh);
			return false;
		}
		fresh->inode = inode;
		fresh->offset = offset;
		fresh->refs = 1;
		uint64_t *dest = data(fresh->physical);
		for (size_t i = 0; i < PMM_PAGE_SIZE / sizeof(*dest); i++)
			dest[i] = ((const uint64_t *)bytes)[i];
	}
}

bool
text_page_retain(uint64_t physical)
{
	uint64_t flags = spinlock_lock_irqsave(&lock);
	struct text_page *p = *frame_slot(physical);
	if (p) {
		p->refs++;
		references++;
	}
	spinlock_unlock_irqrestore(&lock, flags);
	return p != NULL;
}

bool
text_page_release(uint64_t physical)
{
	uint64_t flags = spinlock_lock_irqsave(&lock);
	struct text_page **frame = frame_slot(physical);
	struct text_page *p = *frame;
	if (!p) {
		spinlock_unlock_irqrestore(&lock, flags);
		return false;
	}
	references--;
	if (--p->refs) {
		spinlock_unlock_irqrestore(&lock, flags);
		return true;
	}
	struct text_page **slot = file_slot(p->inode, p->offset);
	while (*slot != p)
		slot = &(*slot)->by_file;
	*slot = p->by_file;
	*frame = p->by_frame;
	pages--;
	spinlock_unlock_irqrestore(&lock, flags);
	(void)kheap_free(p);
	return pmm_free_page(physical);
}

uint64_t
text_page_count(bool refs)
{
	uint64_t flags = spinlock_lock_irqsave(&lock);
	uint64_t count = refs ? references : pages;
	spinlock_unlock_irqrestore(&lock, flags);
	return count;
}
