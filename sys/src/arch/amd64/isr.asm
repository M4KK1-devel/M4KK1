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

; ── M3: 64-bit Ring 3 entry & SYSCALL/SYSRET trampoline ──

section .bss
align 16
global kstack_syscall_top
global kernel_resume_rsp
kstack_syscall_top: resq 1
user_rsp_scratch:   resq 1
kernel_resume_rsp:  resq 1

section .text
bits 64
extern syscall64_dispatch

; u64 enter_user64(u64 entry_rip, u64 user_rsp)
global enter_user64
enter_user64:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov [rel kernel_resume_rsp], rsp

    ; Build Ring 3 iretq frame: [SS][RSP][RFLAGS][CS][RIP]
    push qword 0x23               ; user SS (DPL3)
    push rsi                      ; user RSP
    push qword 0x202              ; RFLAGS (IF=1, bit 1=1)
    push qword 0x2B               ; user CS (64-bit, DPL3)
    push rdi                      ; user RIP

    mov ax, 0x23
    mov ds, ax
    mov es, ax
    xor rax, rax
    xor rbx, rbx
    xor rcx, rcx
    xor rdx, rdx
    xor rsi, rsi
    xor rdi, rdi
    xor rbp, rbp
    xor r8, r8
    xor r9, r9
    xor r10, r10
    xor r11, r11
    xor r12, r12
    xor r13, r13
    xor r14, r14
    xor r15, r15
    iretq

; void user64_exit_to_kernel(u64 exit_code)
global user64_exit_to_kernel
user64_exit_to_kernel:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov rax, rdi
    mov rsp, [rel kernel_resume_rsp]
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; SYSCALL entry point (IA32_LSTAR).
; CPU saved user RIP in RCX, user RFLAGS in R11, masked IF via FMASK.
; User ABI: RAX=num, RDI=a1, RSI=a2, RDX=a3, R10=a4, R8=a5
global syscall64_entry
syscall64_entry:
    mov [rel user_rsp_scratch], rsp
    mov rsp, [rel kstack_syscall_top]

    ; Preserve full user register state (SysV AMD64 SYSCALL preserves all
    ; GPRs except RAX, RCX, R11).
    push qword [rel user_rsp_scratch]
    push rcx                      ; user RIP
    push r11                      ; user RFLAGS
    push rbx
    push rbp
    push rdi
    push rsi
    push rdx
    push r8
    push r9
    push r10
    push r12
    push r13
    push r14
    push r15

    ; Marshal SYSCALL args -> C SysV ABI:
    ; syscall64_dispatch(rdi=num, rsi=a1, rdx=a2, rcx=a3, r8=a4, r9=a5)
    mov r9, r8                    ; a5
    mov r8, r10                   ; a4
    mov rcx, rdx                  ; a3
    mov rdx, rsi                  ; a2
    mov rsi, rdi                  ; a1
    mov rdi, rax                  ; num
    cld
    call syscall64_dispatch

    pop r15
    pop r14
    pop r13
    pop r12
    pop r10
    pop r9
    pop r8
    pop rdx
    pop rsi
    pop rdi
    pop rbp
    pop rbx
    pop r11                       ; user RFLAGS
    pop rcx                       ; user RIP
    pop rsp                       ; user RSP
    o64 sysret
