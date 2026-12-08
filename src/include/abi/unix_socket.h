#ifndef ABI_UNIX_SOCKET_H
#define ABI_UNIX_SOCKET_H

#include <stddef.h>
#include <stdint.h>

#define OS_UNIX_PATH_MAX 108U

struct os_unix_address {
	uint16_t family;
	uint8_t path[OS_UNIX_PATH_MAX];
};

_Static_assert(sizeof(struct os_unix_address) == 110, "Unix address ABI size");
_Static_assert(offsetof(struct os_unix_address, path) == 2, "Unix path ABI offset");

struct os_unix_ucred {
	int32_t pid;
	uint32_t uid;
	uint32_t gid;
};

/* Native stream message interface; descriptor arrays contain signed FD numbers.
 * Receives replace descriptor_count with the installed count. All addresses
 * are user virtual addresses and all structure fields have fixed widths. */
#define OS_UNIX_RIGHTS_MAX 16U
#define OS_UNIX_MSG_PEEK 0x01U
#define OS_UNIX_MSG_CLOEXEC 0x02U
#define OS_UNIX_MSG_DONTWAIT 0x04U
#define OS_UNIX_MSG_NOSIGNAL 0x08U
#define OS_UNIX_MSG_CTRUNC 0x01U
struct os_unix_message {
 uint64_t vectors;
 uint64_t descriptors;
 uint32_t vector_count;
 uint32_t descriptor_count;
 uint32_t flags;
 uint32_t result_flags;
};
_Static_assert(sizeof(struct os_unix_message) == 32, "Unix message ABI size");

#endif
