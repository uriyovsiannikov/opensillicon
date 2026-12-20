#ifndef ABI_EXEC_H
#define ABI_EXEC_H

#include <stdint.h>

/* MAP_LIBRARY(fd, page-aligned span, text array, count) returns a private
 * RW mapping with the file-backed text ranges installed RX. Offsets in
 * the first and last pages outside a range are zero-filled. */
#define OS_LIBRARY_MAX_TEXT 32U
#define OS_LIBRARY_MAX_SPAN (1ULL << 30)
struct os_library_text {
	uint64_t address; /* relative to the returned base */
	uint64_t offset;  /* byte offset in the file */
	uint64_t size;    /* file bytes */
};

/* Native execve limits. Byte budgets include each terminating NUL. */
#define OS_EXEC_ARG_MAX 16U
#define OS_EXEC_ENV_MAX 64U
#define OS_EXEC_ARG_BYTES_MAX 2048U
#define OS_EXEC_ENV_BYTES_MAX 8192U

#endif
