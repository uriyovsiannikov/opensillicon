.text
.global _start
_start:
	mov %rsp,%r12
	mov %rsp,%rdi
	and $-16,%rsp
	call rtld
	mov %r12,%rsp
	xor %edx,%edx
	xor %ebp,%ebp
	jmp *%rax
.section .note.GNU-stack,"",@progbits
