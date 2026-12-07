#include "abi/syscall.h"

.text
.global __unmapself
.hidden __unmapself
.type __unmapself,@function
__unmapself:
    /* No calls or stack accesses after removing the current stack. */
    mov $SYSCALL_MUNMAP, %eax
    int $0x80
    xor %edi, %edi
1:
    mov $SYSCALL_EXIT, %eax
    int $0x80
    jmp 1b
.size __unmapself, .-__unmapself
.global __os_thread_start
.hidden __os_thread_start
.type __os_thread_start,@function
__os_thread_start:
    xor %ebp, %ebp
    call *%rsi
    mov %eax, %edi
2:
    mov $SYSCALL_EXIT, %eax
    int $0x80
    jmp 2b
.size __os_thread_start, .-__os_thread_start
.section .note.GNU-stack,"",@progbits
