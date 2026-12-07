#ifndef ABI_THREAD_H
#define ABI_THREAD_H
#include <stdint.h>
/* All fields are user virtual addresses. Entry receives argument in RDI and
 * function in RSI. Stack is 16-byte aligned, before a trampoline CALL. */
struct os_thread_create {
 uint64_t entry, stack, function, argument, tls, parent_tid, clear_tid;
};
#endif
