; M4KK1 4P1 - arch/amd64/isr.asm
; 64-bit IDT stubs: 32 CPU exceptions + IRQ0 (PIT) + APIC timer.
;
; Copyright (c) 2026 Yaku Makki
; SPDX-License-Identifier: 4P1-Custom
;
; Every stub normalises the stack to
;     [vector][error][rip][cs][rflags][rsp][ss]
; then calls C with (rdi = vector, rsi = error, rdx = frame pointer).
; The CPU pushes an error code for vectors 8, 10-14, 17, 21, 29, 30;
; those stubs must NOT push a dummy one.

section .text
bits 64

%macro ISR_NOERR 1
global isr%1
isr%1:
    push qword 0
    push qword %1
    jmp isr_common
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    push qword %1
    jmp isr_common
%endmacro

ISR_NOERR 0      ; #DE
ISR_NOERR 1      ; #DB
ISR_NOERR 2      ; NMI
ISR_NOERR 3      ; #BP
ISR_NOERR 4      ; #OF
ISR_NOERR 5      ; #BR
ISR_NOERR 6      ; #UD
ISR_NOERR 7      ; #NM
ISR_ERR   8      ; #DF
ISR_NOERR 9
ISR_ERR   10     ; #TS
ISR_ERR   11     ; #NP
ISR_ERR   12     ; #SS
ISR_ERR   13     ; #GP
ISR_ERR   14     ; #PF
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17     ; #AC
ISR_NOERR 18     ; #MC
ISR_NOERR 19     ; #XM
ISR_NOERR 20     ; #VE
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

; Hardware vectors used by the test build.
ISR_NOERR 32     ; IRQ0 (PIT)
ISR_NOERR 48     ; APIC timer
ISR_NOERR 255    ; LAPIC spurious

extern isr_dispatch
global isr_common
isr_common:
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    mov rdi, [rsp + 15 * 8]       ; vector
    mov rsi, [rsp + 16 * 8]       ; error code
    mov rdx, rsp                  ; saved-register frame

    cld
    call isr_dispatch

    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    add rsp, 16                   ; drop vector + error
    iretq
