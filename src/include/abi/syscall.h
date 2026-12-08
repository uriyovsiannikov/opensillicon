#ifndef ABI_SYSCALL_H
#define ABI_SYSCALL_H

/* ABI v31. Retired slots: 4–10, 14, 17, 23, 33, 34, 41, 43–47, 49–51, 53, 58,
 * 63, 67, 69, 81–90, 91–94, 96, 101, 109 and 121.
 * Slots are never reused; rebuild userspace after an ABI change. */
#define SYSCALL_ABI_VERSION 31U

#ifdef __ASSEMBLER__
#define OS_SYSCALL(name, number) .equ name, number ;
#include "abi/syscall_list.h"
#undef OS_SYSCALL
#else
enum os_syscall_number {
#define OS_SYSCALL(name, number) name = number,
#include "abi/syscall_list.h"
#undef OS_SYSCALL
};
#endif

/* Process-private 32-bit wait words: WAIT(address, expected, relative timespec
 * or NULL); WAKE(address, maximum) returns the number released. Aligned words
 * are keyed by process group and virtual address, never across fork. */
/* SET_TID_ADDRESS(address_or_null) returns TID and replaces the caller's
 * clear-on-exit word. A missing/unwritable mapping at exit is ignored. */
/* RENAME(old_path, new_path) atomically replaces same-directory regular
 * files. Other rename modes return EOPNOTSUPP; mount crossings return EXDEV. */
#define OS_AT_FDCWD (-100)
#define OS_WAIT_NOHANG 1U
#define OS_SOCKET_KIND_UNIX 1U
#define OS_SOCKET_KIND_TCP 2U
#define OS_SOCKET_KIND_UDP 3U
#include "abi/power.h"

#endif
