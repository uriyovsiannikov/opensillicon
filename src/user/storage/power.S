/* UEFI x64 passes EFI_SYSTEM_TABLE in RDX. Tail-call ResetSystem using
 * the caller's Microsoft ABI shadow space. ACTION is cold reset or shutdown. */
.text
.global efi_main
efi_main:
	mov 88(%rdx), %rax  /* RuntimeServices */
	mov $ACTION, %ecx
	xor %edx, %edx
	xor %r8d, %r8d
	xor %r9d, %r9d
	jmp *104(%rax)      /* ResetSystem */

/* Keep a relocation so firmware can load this image away from its base. */
.data
.quad efi_main
