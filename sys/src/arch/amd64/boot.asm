; M4KK1 4P1 - arch/amd64/boot.asm
; Multiboot1 entry -> 4-level paging -> long mode -> kmain64
;
; Copyright (c) 2026 Yaku Makki
; SPDX-License-Identifier: 4P1-Custom
;
; GRUB loads this ELF64 image and jumps to _start in 32-bit protected
; mode.  From there we build identity page tables covering the first
; 4 GiB with 2 MiB pages (so the LAPIC/IOAPIC MMIO windows are
; reachable), turn on PAE + LME + PG, load a 64-bit GDT and far-jump
; into long mode.  No stack switching tricks: the 32-bit stack is in
; .bss, which is identity mapped, so rsp stays valid across the jump.

MB_MAGIC  equ 0x1BADB002
MB_FLAGS  equ 0x00000003          ; page-align modules + provide mem info
MB_CHECK  equ -(MB_MAGIC + MB_FLAGS)

section .multiboot
align 4
    dd MB_MAGIC
    dd MB_FLAGS
    dd MB_CHECK

section .bss
align 4096
pml4:       resq 512              ; 1 x PML4
pdpt:       resq 512              ; 1 x PDPT  (4 entries used)
pd:         resq 2048             ; 4 x PD    (512 x 2 MiB = 1 GiB each)
stack_bottom:
            resb 32768
stack_top:
boot_mb_info:  resd 1
boot_mb_magic: resd 1

section .text
bits 32
global _start
extern kmain64

_start:
    cli
    mov [boot_mb_magic], eax
    mov [boot_mb_info], ebx
    mov esp, stack_top

    ; ── PML4[0] -> PDPT ──
    mov eax, pdpt
    or  eax, 0x3                  ; present | writable
    mov [pml4], eax
    mov dword [pml4 + 4], 0

    ; ── PDPT[0..3] -> four PD tables ──
    mov ecx, 4
    xor edi, edi
    mov eax, pd
    or  eax, 0x3
.pdpt_loop:
    mov [pdpt + edi * 8], eax
    mov dword [pdpt + edi * 8 + 4], 0
    add eax, 4096                 ; next PD table
    inc edi
    loop .pdpt_loop

    ; ── 2048 x 2 MiB identity pages (0 .. 4 GiB) ──
    mov ecx, 2048
    xor edi, edi
    mov eax, 0x83                 ; present | writable | PS (2 MiB page)
    xor edx, edx
.pd_loop:
    mov [pd + edi * 8], eax
    mov [pd + edi * 8 + 4], edx
    add eax, 0x200000
    adc edx, 0
    inc edi
    loop .pd_loop

    ; ── CR3 = PML4 ──
    mov eax, pml4
    mov cr3, eax

    ; ── CR4.PAE ──
    mov eax, cr4
    or  eax, 1 << 5
    mov cr4, eax

    ; ── EFER.LME ──
    mov ecx, 0xC0000080
    rdmsr
    or  eax, 1 << 8
    wrmsr

    ; ── CR0.PG (+ PE already set by GRUB) ──
    mov eax, cr0
    or  eax, 0x80000000
    mov cr0, eax

    lgdt [gdt64_ptr]
    jmp 0x08:long_mode

bits 64
long_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov rsp, stack_top
    xor rbp, rbp

    mov edi, [rel boot_mb_info]
    mov esi, [rel boot_mb_magic]
    call kmain64

.hang:
    cli
    hlt
    jmp .hang

section .data
align 16
global gdt64
global gdt64_tss
global gdt64_ptr
gdt64:
    dq 0x0000000000000000         ; 0x00: null
    dq 0x00AF9A000000FFFF         ; 0x08: kernel 64-bit code, DPL0
    dq 0x00CF92000000FFFF         ; 0x10: kernel data, DPL0
    dq 0x00CFF8000000FFFF         ; 0x18: user 32-bit compat code, DPL3 (STAR base)
    dq 0x00CFF2000000FFFF         ; 0x20: user data, DPL3 (SS = 0x23)
    dq 0x00AFFA000000FFFF         ; 0x28: user 64-bit code, DPL3 (CS = 0x2B)
gdt64_tss:
    dq 0x0000000000000000         ; 0x30: 64-bit TSS descriptor (low 8 bytes)
    dq 0x0000000000000000         ; 0x38: 64-bit TSS descriptor (high 8 bytes)
gdt64_end:

gdt64_ptr:
    dw gdt64_end - gdt64 - 1
    dq gdt64
