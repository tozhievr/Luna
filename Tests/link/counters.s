.intel_syntax noprefix
.text
.globl _start
_start:
    mov edi, 17
    xor esi, esi
    call paths
    mov edi, 1
    mov esi, 2
    call paths
    mov eax, 1
    mov edi, 1
    lea rsi, [rip + __skarn_counts_paths]
    mov edx, 64
    syscall
    xor edi, edi
    mov eax, 60
    syscall
.section .note.GNU-stack,"",@progbits
