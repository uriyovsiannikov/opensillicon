#ifndef KERNEL_TEXT_H
#define KERNEL_TEXT_H

#include <stdbool.h>
#include <stdint.h>

/* One reference per installed text PTE or pending mapping. The caller
 * supplies a full page, including any zero padding outside the segment. */
bool text_page_acquire(uint64_t inode, uint64_t offset, const void *bytes,
    uint64_t *physical);
bool text_page_retain(uint64_t physical);
bool text_page_release(uint64_t physical);
uint64_t text_page_count(bool references);

#endif
