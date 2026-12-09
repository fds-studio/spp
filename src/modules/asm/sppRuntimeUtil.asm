; (C) 2026 github.com/fds-studio
; This program is licensed under AGPLv3 terms
; SPDX-License-Identifier: AGPL-3.0-only

%ifidn __OUTPUT_FORMAT__, macho64
    %define SYM(name) _ %+ name
%else
    %define SYM(name) name
%endif

section .text
    global SYM(spp_asm_hash64)
    global SYM(spp_asm_pause)

%ifidn __OUTPUT_FORMAT__, win64
SYM(spp_asm_hash64):
    mov     rax, 0xcbf29ce484222325
    test    rcx, rcx
    jz      .done
    test    rdx, rdx
    jz      .done
    mov     r8, 0x100000001b3
.loop:
    movzx   r9d, byte [rcx]
    xor     rax, r9
    imul    rax, r8
    inc     rcx
    dec     rdx
    jnz     .loop
.done:
    ret
%else
SYM(spp_asm_hash64):
    mov     rax, 0xcbf29ce484222325
    test    rdi, rdi
    jz      .done
    test    rsi, rsi
    jz      .done
    mov     rcx, 0x100000001b3
.loop:
    movzx   edx, byte [rdi]
    xor     rax, rdx
    imul    rax, rcx
    inc     rdi
    dec     rsi
    jnz     .loop
.done:
    ret
%endif

SYM(spp_asm_pause):
    pause
    ret

%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif