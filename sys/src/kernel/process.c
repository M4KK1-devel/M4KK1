/*
 * M4KK1 4P1 - process.c
 * Description: Process management core implementation
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <process.h>
#include <timer.h>
#include <memory.h>
#include <gdt.h>
#include "kernel.h"
#include "console.h"
#include "syscall.h"
#include "signal.h"
#include "vfs.h"
#include <string.h>
#include <stdint.h>

#ifndef asm
#define asm __asm__
#endif

static mkrn_process_ctrl_t process_ctrl;
/* current is the scheduler's authoritative pointer.  g_current_process
 * is an alias the syscall ISRs (idt.asm) use to store the user frame
 * into the CURRENT pcb without calling C code — keep both in sync in
 * pick/switch and init. */
mkrn_process_t *g_current_process = NULL;
static mkrn_process_t *current = NULL;
static uint32_t scheduler_enabled = 0;

/* Forward: reaping (defined below the scheduler) */
static void mkrn_process_reap(mkrn_process_t *p);

#define READY_QUEUE_SIZE 64
static mkrn_process_t *ready_queue[READY_QUEUE_SIZE];
static uint32_t ready_queue_head = 0;   /* next dequeue slot */
static uint32_t ready_queue_count = 0;

/* Ring buffer: enqueue/dequeue are O(1).  The old array-shift dequeue
 * moved up to READY_QUEUE_SIZE-1 pointers on EVERY context switch. */
static int ready_enqueue(mkrn_process_t *p)
{
    if (!p)
        return -1;
    if (ready_queue_count >= READY_QUEUE_SIZE) {
        /* Dropping the entry here is a lost wakeup: the task would
         * sleep forever with nobody left to requeue it.  Refuse and
         * let the caller (fork) back out cleanly. */
        M4K_LOG_ERROR("ready queue full, enqueue refused");
        return -1;
    }
    ready_queue[(ready_queue_head + ready_queue_count)
                % READY_QUEUE_SIZE] = p;
    ready_queue_count++;
    return 0;
}

static mkrn_process_t *ready_dequeue(void)
{
    if (ready_queue_count == 0)
        return NULL;
    mkrn_process_t *p = ready_queue[ready_queue_head];
    ready_queue_head =
        (ready_queue_head + 1) % READY_QUEUE_SIZE;
    ready_queue_count--;
    return p;
}

static void ready_remove(mkrn_process_t *p)
{
    for (uint32_t i = 0; i < ready_queue_count; i++) {
        uint32_t slot =
            (ready_queue_head + i) % READY_QUEUE_SIZE;
        if (ready_queue[slot] == p) {
            /* Close the hole by shifting the tail forward; removal
             * is rare (exit/kill) next to the O(1) hot path. */
            for (uint32_t j = i; j + 1 < ready_queue_count; j++) {
                uint32_t a = (ready_queue_head + j)
                             % READY_QUEUE_SIZE;
                uint32_t b = (ready_queue_head + j + 1)
                             % READY_QUEUE_SIZE;
                ready_queue[a] = ready_queue[b];
            }
            ready_queue_count--;
            return;
        }
    }
}

/* All-process registry: every PCB is linked here from creation until
 * its parent reaps it via waitpid.  The ready queue only holds tasks
 * waiting for the CPU; sleeping and zombie processes must stay
 * findable for kill()/waitpid()/procfs, which walk this list. */
static mkrn_process_t *all_procs = NULL;
static uint32_t all_procs_count = 0;

/* Number of processes carrying M4K_WAIT_TIMER (blocked in
 * mkrn_process_sleep).  Lets the PIT tick handler skip the
 * all_procs walk entirely when nobody sleeps — with 200+ resident
 * processes that turns a per-tick O(n) scan into O(1) in the
 * common case.  Invariant: equals the count of PCBs whose
 * state_tags contain M4K_WAIT_TIMER. */
static volatile uint32_t u32TimerWaiters = 0;

/** mkrn_process_timer_waiter_count - read-only view of
 * u32TimerWaiters for the SYSINFO syscall (free(1), sysmon).
 * Volatile read is atomic enough on UP: the value is advisory
 * telemetry, a torn read only skews one sample. */
uint32_t mkrn_process_timer_waiter_count(void)
{
    return u32TimerWaiters;
}

static void proc_registry_add(mkrn_process_t *p)
{
    if (!p)
        return;
    p->next = all_procs;
    all_procs = p;
    all_procs_count++;
}

static void proc_registry_remove(mkrn_process_t *p)
{
    mkrn_process_t **pp = &all_procs;
    while (*pp) {
        if (*pp == p) {
            *pp = p->next;
            p->next = NULL;
            all_procs_count--;
            return;
        }
        pp = &(*pp)->next;
    }
}

/* Release every allocation owned by a reaped zombie PCB.  Called from
 * waitpid after the parent harvested the exit status, at which point
 * no scheduler state can reference the process anymore. */
static void proc_free_zombie(mkrn_process_t *p)
{
    /* Stacks may originate from the buddy zone (fork children since
     * the overlap fix) or the linker heap (execve'd processes): free
     * by range.  Buddy pages cover [0x3000000, top-of-RAM); heap
     * blocks live below 0x3000000. */
    if (p->user_stack_base) {
        if (p->user_stack_base >= 0x3000000u)
            mkrn_memory_free_page((void *)p->user_stack_base,
                                  (M4K_STACK_SIZE + 0xFFF) >> 12);
        else
            mkrn_free((void *)p->user_stack_base);
    }
    if (p->kernel_stack) {
        uint32_t kbase = p->kernel_stack - M4K_STACK_SIZE;
        if (kbase >= 0x3000000u)
            mkrn_memory_free_page((void *)kbase,
                                  (M4K_STACK_SIZE + 0xFFF) >> 12);
        else
            mkrn_free((void *)kbase);
    }
    proc_registry_remove(p);
    mkrn_free(p);
}

/* Stall probe: dump current process + ready-queue contents */
void mkrn_process_dump_sched(void)
{
    mkrn_console_write("Q cur=");
    if (current) {
        mkrn_console_write_dec(current->pid);
        mkrn_console_write(":");
        mkrn_console_write(current->name);
        mkrn_console_write(" esp=");
        mkrn_console_write_hex(current->thread_esp);
        mkrn_console_write(" tags=");
        mkrn_console_write_hex((uint32_t)current->state_tags);
    } else {
        mkrn_console_write("none");
    }
    mkrn_console_write(" q=[");
    for (uint32_t i = 0; i < ready_queue_count; i++) {
        mkrn_process_t *qp =
            ready_queue[(ready_queue_head + i)
                        % READY_QUEUE_SIZE];
        if (i > 0)
            mkrn_console_write(",");
        mkrn_console_write_dec(qp->pid);
        mkrn_console_write(":");
        mkrn_console_write_hex((uint32_t)qp->state_tags);
    }
    mkrn_console_write("]\n");
}

int mkrn_process_is_ready(pid_t pid)
{
    for (uint32_t i = 0; i < ready_queue_count; i++) {
        mkrn_process_t *qp =
            ready_queue[(ready_queue_head + i)
                        % READY_QUEUE_SIZE];
        if (qp->pid == (uint32_t)pid)
            return 1;
    }
    return 0;
}

uint32_t mkrn_process_get_tags(pid_t pid)
{
    mkrn_process_t *p = mkrn_process_find(pid);
    return p ? (uint32_t)p->state_tags : 0;
}

uint32_t mkrn_process_get_thread_esp(pid_t pid)
{
    mkrn_process_t *p = mkrn_process_find(pid);
    return p ? p->thread_esp : 0;
}

static uint32_t next_pid(void)
{
    return process_ctrl.next_pid++;
}

/* ── Process lookup ── */

mkrn_process_t *mkrn_process_find(pid_t pid)
{
    /* Walk the all-process registry: the ready queue alone misses
     * sleeping and zombie processes, breaking kill/procfs/reparent. */
    for (mkrn_process_t *p = all_procs; p; p = p->next) {
        if (p->pid == (uint32_t)pid)
            return p;
    }

    /* Also check current (running right now) */
    if (current && current->pid == (uint32_t)pid)
        return current;

    return NULL;
}

/* Snapshot the pids of every live process (ready, sleeping, zombie)
 * into pids[], returning the count copied (capped at max).  One pass
 * over all_procs — lets procfs directory listings enumerate pids in
 * O(n) instead of probing find() once per candidate pid (O(1024*n)
 * in the old callers).  Includes current when not already linked,
 * matching mkrn_process_find's lookup set. */
uint32_t mkrn_process_get_pids(uint32_t *pids, uint32_t max)
{
    uint32_t n = 0;
    for (mkrn_process_t *p = all_procs; p && n < max; p = p->next)
        pids[n++] = p->pid;
    if (current && n < max) {
        int found = 0;
        for (uint32_t i = 0; i < n; i++) {
            if (pids[i] == current->pid) {
                found = 1;
                break;
            }
        }
        if (!found)
            pids[n++] = current->pid;
    }
    return n;
}

/* ── Public API ── */

mkrn_process_t *mkrn_process_get_current(void)
{
    return current;
}

uint32_t mkrn_process_get_pid(void)
{
    return current ? current->pid : 0;
}

uint32_t mkrn_process_get_ppid(void)
{
    return current ? current->ppid : 0;
}

uint32_t mkrn_process_get_uid(void)
{
    return current ? current->uid : 0;
}
uint32_t mkrn_process_get_euid(void)
{
    return current ? current->euid : 0;
}
uint32_t mkrn_process_get_gid(void)
{
    return current ? current->gid : 0;
}
uint32_t mkrn_process_get_egid(void)
{
    return current ? current->egid : 0;
}
/* Check if current process is in the prime group (GID 1001) */
static int is_prime_member(void)
{
    if (!current) return 0;
    if (current->egid == M4K_GID_PRIME) return 1;
    for (uint32_t i = 0; i < current->group_count; i++) {
        if (current->group_list[i] == M4K_GID_PRIME)
            return 1;
    }
    return 0;
}

int mkrn_process_set_uid(uint32_t uid)
{
    if (!current) return -M4K_EPERM;
    if (current->euid == M4K_UID_ROOT) {
        /* Root can set both RUID and EUID (§6.12.4) */
        current->uid = uid;
        current->euid = uid;
    } else if (uid == 0 && is_prime_member()) {
        /* Prime group members can escalate to root (§6.9) */
        current->euid = uid;
    } else if (uid == current->uid || uid == current->euid) {
        /* Non-root can only set EUID (§6.12.4) */
        current->euid = uid;
    } else {
        return -M4K_EPERM;
    }
    return 0;
}
int mkrn_process_set_gid(uint32_t gid)
{
    if (!current) return -M4K_EPERM;
    if (current->egid == M4K_GID_ROOT) {
        /* Root can set both RGID and EGID (§6.12.4) */
        current->gid = gid;
        current->egid = gid;
    } else if (gid == current->gid || gid == current->egid) {
        /* Non-root can only set EGID (§6.12.4) */
        current->egid = gid;
    } else {
        return -M4K_EPERM;
    }
    return 0;
}

int mkrn_process_get_groups(uint32_t *list, int size)
{
    if (!current) return -M4K_EPERM;
    if (!list || size <= 0) return (int)current->group_count;
    int count = (int)current->group_count;
    if (size < count) count = size;
    for (int i = 0; i < count; i++)
        list[i] = current->group_list[i];
    return count;
}

int mkrn_process_set_groups(int size, const uint32_t *list)
{
    if (!current) return -M4K_EPERM;
    if (current->euid != M4K_UID_ROOT)
        return -M4K_EPERM;
    if (size < 0) size = 0;
    if (size > 16) size = 16;
    current->group_count = (uint32_t)size;
    for (int i = 0; i < size; i++)
        current->group_list[i] = list[i];
    return 0;
}

int mkrn_process_set_rlimit(int resource, const struct m4k_rlimit *rlp)
{
    if (!current || !rlp) return -M4K_EINVAL;
    if (resource < 0 || resource >= M4K_RLIMIT_NLIMITS)
        return -M4K_EINVAL;
    if (current->euid != M4K_UID_ROOT) {
        if (rlp->rlim_max > current->rlimits[resource].rlim_max)
            return -M4K_EPERM;
    }
    current->rlimits[resource].rlim_cur = rlp->rlim_cur;
    current->rlimits[resource].rlim_max = rlp->rlim_max;
    return 0;
}

int mkrn_process_get_rlimit(int resource, struct m4k_rlimit *rlp)
{
    if (!current || !rlp) return -M4K_EINVAL;
    if (resource < 0 || resource >= M4K_RLIMIT_NLIMITS)
        return -M4K_EINVAL;
    rlp->rlim_cur = current->rlimits[resource].rlim_cur;
    rlp->rlim_max = current->rlimits[resource].rlim_max;
    return 0;
}

uint32_t mkrn_process_get_count(void)
{
    return process_ctrl.process_count;
}

int mkrn_process_enqueue_ready(mkrn_process_t *p)
{
    return ready_enqueue(p);
}

/* ── Syscall-yield quantum gate (fps-optimization round) ──
 *
 * isr_m4k_syscall used to call mkrn_process_yield() after EVERY
 * syscall.  Sprach's main loop issues a dozen int-0x4D polls per
 * frame (mouse/keyboard/uptime), so each poll re-queued the WM
 * behind every other process — with 5 processes the WM's frame
 * time ballooned to ~330 ms (≈3 FPS, measured 2026-09-13).
 *
 * Gate the yield on a 2 ms quantum: the ISR only switches when
 * the current process has actually been running for a while.
 * Blocking paths (sleep, wait) still call mkrn_process_yield()
 * directly and are unaffected.  Tuning history: 5 ms → 25 FPS
 * (sibling slices dominated); 2 ms → 27 FPS; 1 ms → the full
 * round-robin lap across 5 resident processes costs ~5 ms and
 * the WM sustains 30+ FPS with margin. */
#define SYSCALL_YIELD_QUANTUM_MS 1
void mkrn_process_syscall_yield(void)
{
    if (!scheduler_enabled || !current)
        return;
    /* Scheduling class decides how long a task may keep the CPU
     * between voluntary yields.  NORMAL keeps the tuned 1 ms quantum;
     * HIGH gets 4× that; LOW yields on every syscall (and additionally
     * sits out every other pick in switch_pick).  Only an explicit
     * setpriority() can reach the HIGH/LOW paths, so the default
     * desktop behaviour is byte-for-byte the tuned one. */
    uint32_t quantum = SYSCALL_YIELD_QUANTUM_MS;
    if (current->priority == M4K_PRIO_HIGH)
        quantum = 4 * SYSCALL_YIELD_QUANTUM_MS;
    else if (current->priority == M4K_PRIO_LOW)
        quantum = 0;

    uint32_t now = mkrn_timer_get_uptime();
    if (current->last_resume_ms == 0)
        current->last_resume_ms = now;   /* first touch */
    if (now - current->last_resume_ms < quantum)
        return;                          /* inside quantum: keep CPU */
    current->last_resume_ms = now;
    mkrn_process_yield();
}

void mkrn_sched_start(void)
{
    scheduler_enabled = 1;
    M4K_LOG_INFO("Scheduler started");
}

void mkrn_process_yield(void);

/* Scratch slot used by the naked context-switch trampoline below.
 * Exported (not static): the naked asm references it by absolute
 * symbol name, which linkers only resolve for global symbols. */
uint32_t g_switch_esp;

/* Pick the next process to run.  Called with g_switch_esp holding this
 * process's kernel stack pointer (after the 4-register push block of
 * the trampoline).  On a switch, g_switch_esp is overwritten with the
 * next process's thread_esp and that process is returned (non-NULL).
 * Returns NULL when the caller should simply continue. */
mkrn_process_t *mkrn_process_switch_pick(void)
{
    if (!scheduler_enabled || !current)
        return NULL;

    current->thread_esp = g_switch_esp;

    /* Re-enqueue if still running (yield) or sleeping (yield after block) */
    int was_running = (current->state_tags & M4K_SCHED_RUNNING) != 0;
    if (was_running) {
        current->state_tags &= ~M4K_SCHED_RUNNING;
        current->state_tags |= M4K_SCHED_READY;
        ready_enqueue(current);
    }

    /* Dequeue next ready process (skip stopped, reap terminated).
     *
     * The idle fallback below re-runs this scan after every wakeup,
     * hence the outer loop. */
    for (;;) {
    mkrn_process_t *next = NULL;
    uint32_t scanned = 0;
    int exhausted = 1;   /* assume wrap-around unless a valid pick
                          * breaks out of the loop below */
    while (scanned < ready_queue_count + 1) {
        mkrn_process_t *cand = ready_dequeue();
        if (!cand)
            break;
        scanned++;
        if (cand->state_tags & M4K_TERMINATE) {
            mkrn_process_reap(cand);
            scanned--;          /* reaped task left the queue */
            continue;
        }
        if (!(cand->state_tags & M4K_STOPPED) &&
            (cand->state_tags & M4K_SCHED_READY)) {
            /* Weighted round-robin (nice): a LOW-priority process sits
             * out every other pick while peers are runnable.  It can
             * never starve — when it is the only queued task,
             * ready_queue_count is 0 and it is selected below. */
            if (cand->priority == M4K_PRIO_LOW &&
                cand->sched_skip == 0 &&
                ready_queue_count > 0) {
                cand->sched_skip = 1;
                ready_enqueue(cand);
                continue;
            }
            cand->sched_skip = 0;
            next = cand;
            exhausted = 0;
            break;
        }
        /* Put stopped/non-ready back at end */
        ready_enqueue(cand);
    }
    /* Only nullify when the loop actually wrapped around (every
     * queued task was stopped).  The old post-check
     * `scanned >= ready_queue_count + 1` also fired after a VALID
     * early break whenever the dequeue had shrunk the queue — a
     * single ready task (e.g. a just-forked child) was dropped
     * from the queue and never scheduled: the "silently vanished
     * spawn" bug class. */
    if (exhausted)
        next = NULL;            /* every queued task is stopped */

    if (next) {
        current = next;
        g_current_process = next;
        next->state_tags &= ~(M4K_SCHED_READY | M4K_SCHED_SLEEPING);
        next->state_tags |= M4K_SCHED_RUNNING;
        next->last_resume_ms = mkrn_timer_get_uptime();
        g_switch_esp = next->thread_esp;
        mkrn_set_kernel_stack(next->kernel_stack);
        return next;
    }

    /* Nothing runnable.
     *
     * A process that yields without blocking (mkrn_process_yield from
     * the syscall path) keeps the CPU — that is the cooperative model.
     * A process that *blocked* must not: it has already left RUNNING,
     * so if we returned here it would carry on as if the wait had
     * completed.  There is no idle task to fall back on either:
     * mkrn_process_switch_first() hands the idle PCB over to init, so
     * the moment every process is blocked the ready queue stays empty
     * until an interrupt requeues someone (the PIT tick decrements
     * sleep_ticks and wakes timer waiters).
     *
     * Without this halt, m4k_sleep returned in 0 ms whenever the shell
     * was the only live process — measured on the cmd-only image:
     * "date; sleep 5; date" printed the same second twice, while the
     * same call on the desktop (7 GUI apps always ready) slept
     * correctly.  The leaked u32TimerWaiters counter made it visible
     * there too: free(1) reported 215779 processes "in m4k_sleep".
     *
     * sti/hlt is the classic idle idiom: `sti` defers interrupt
     * recognition by one instruction, so the maskable PIT IRQ is
     * delivered while halted even though the syscall gate entered
     * with IF=0.  The IRQ (and anything it wakes) completes before
     * `cli` runs, so no other handler observes this half-finished
     * state. */
    if (was_running)
        return NULL;        /* voluntary yield, no peer: keep the CPU */
    M4K_STI();
    M4K_HLT();
    M4K_CLI();
    }                       /* idle fallback: rescan after each wakeup */
}

/* Cooperative context switch.  Naked: the whole save/resume lives in
 * one inline-asm block, so no compiler-generated function frame sits
 * between the saved stack pointer and the return address it must pop.
 *
 * Frame protocol (identical for every resume path, including the
 * scheduler and mkrn_process_exit):
 *   [ebp][edi][esi][ebx] then ret-address into the caller; the forked
 *   child instead has [trampoline] and an iret frame below.
 */
__attribute__((naked)) void mkrn_process_yield(void)
{
    __asm__ volatile(
        "pushl %%ebp\n"
        "pushl %%edi\n"
        "pushl %%esi\n"
        "pushl %%ebx\n"
        "movl %%esp, g_switch_esp\n"
        "call mkrn_process_switch_pick\n"
        "movl g_switch_esp, %%esp\n"
        "popl %%ebx\n"
        "popl %%esi\n"
        "popl %%edi\n"
        "popl %%ebp\n"
        "ret\n"
        : : : "memory");
}

void mkrn_process_block(void)
{
    if (!current)
        return;
    current->state_tags &= ~M4K_SCHED_RUNNING;
    current->state_tags |= M4K_SCHED_SLEEPING;
    mkrn_process_yield();
}

void mkrn_process_wakeup(mkrn_process_t *p)
{
    if (!p)
        return;
    if (p->state_tags & M4K_SCHED_SLEEPING) {
        /* Invariant: u32TimerWaiters counts processes carrying the
         * WAIT_TIMER tag.  Clearing the tag here (whether the wakeup
         * ultimately succeeds or rolls back) keeps the counter in
         * sync; the tick handler re-arms WAIT_TIMER itself if the
         * ready queue was full and it wants a next-tick retry. */
        if (p->state_tags & M4K_WAIT_TIMER) {
            p->state_tags &= ~M4K_WAIT_TIMER;
            if (u32TimerWaiters > 0)
                u32TimerWaiters--;
        }
        p->state_tags &= ~M4K_SCHED_SLEEPING;
        p->state_tags |= M4K_SCHED_READY;
        if (ready_enqueue(p) != 0) {
            /* Queue full: the PCB now claims READY but sits in no
             * queue — nobody would ever reschedule or re-wake it.
             * Roll back to SLEEPING so a later wakeup retries. */
            p->state_tags &= ~M4K_SCHED_READY;
            p->state_tags |= M4K_SCHED_SLEEPING;
        }
    }
}

/* ── Timer-driven sleep (blocking) ──
 *
 * m4k_sleep used to hlt-busy-wait inside the syscall handler
 * (mkrn_timer_wait), so a sleeping process kept the CPU for the
 * whole interval.  With 7 GUI apps frame-pacing at m4k_sleep(100)
 * each one monopolised the CPU 100 ms per lap and sprach starved
 * down to ~1 FPS (measured, 2026-09-18 weekly report).
 *
 * Now the sleeper is parked off the ready queue (SLEEPING |
 * M4K_WAIT_TIMER) and mkrn_process_timer_tick() — called from the
 * PIT IRQ handler — requeues it when sleep_ticks expires.
 * sleep_ticks is in PIT ticks; the PIT runs at 1000 Hz so one
 * tick == one millisecond. */
void mkrn_process_sleep(uint32_t ms)
{
    if (!current || !scheduler_enabled)
        return;
    if (ms == 0) {
        /* sleep(0) is a pure yield request (POSIX semantic): give
         * up the remainder of the quantum to any READY peer instead
         * of returning instantly — the old `return` made sleep(0)
         * a no-op that silently re-monopolised the CPU.  Blocked
         * path below is only for an actual timeout. */
        mkrn_process_yield();
        return;
    }
    if (ms > 10000)
        ms = 10000;             /* same clamp the old handler had */
    /* sleep_ticks is in PIT ticks, not milliseconds.  The PIT is
     * normally programmed at 1000 Hz (1 tick == 1 ms), but if the
     * frequency is ever reconfigured via mkrn_timer_set_frequency
     * a raw ms count would silently mis-scale every sleep in the
     * system.  Convert ms -> ticks against the live frequency; the
     * +500 rounding keeps a 1 ms request at least one tick at any
     * supported rate (>= 100 Hz) instead of truncating to zero. */
    {
        extern u32 mkrn_timer_get_frequency(void);
        u32 freq = mkrn_timer_get_frequency();
        if (freq == 0)
            freq = 1000;
        /* Overflow-safe ms -> ticks conversion, no 64-bit math
         * (the kernel is not linked against libgcc, so u64
         * division drags in __udivdi3).  ms * freq overflows
         * u32 before either factor hits its own limit — ms is
         * clamped to 10000 here, but mkrn_timer_set_frequency
         * applies no clamp and the PIT master clock allows up
         * to ~1.19 MHz, so 10000 * 1193182 ≈ 1.19e10 > 2^32.
         * Split instead:  ms*f/1000 = (ms/1000)*f + (ms%1000)*f/1000
         * with ms <= 10000 the partial products max out at
         * 10 * 1.19e6 and 999 * 1.19e6 ≈ 1.19e9 — both well
         * inside u32.  The +500 rounding keeps a 1 ms request
         * at least one tick at any supported rate (>= 100 Hz). */
        u32 q = ms / 1000;
        u32 r = ms % 1000;
        current->sleep_ticks =
            q * freq + (r * freq + 500) / 1000;
        if (current->sleep_ticks == 0)
            current->sleep_ticks = 1;
    }
    current->state_tags &= ~M4K_SCHED_RUNNING;
    current->state_tags |= M4K_SCHED_SLEEPING | M4K_WAIT_TIMER;
    u32TimerWaiters++;
    mkrn_process_yield();
    /* Resumed here after the timer scan requeued us.  WAIT_TIMER is
     * purely informational, but clear it so a later unrelated
     * SLEEPING state is not misreported as a timer wait. */
    current->state_tags &= ~M4K_WAIT_TIMER;
}

/* Called from the PIT tick handler (IRQ0 context): decrement the
 * sleep counter of every timer-waiting process and wake the ones
 * that expired.  Memory-only walk plus ready_enqueue — the same
 * operations device ISRs already perform from interrupt context. */
void mkrn_process_timer_tick(void)
{
    if (!scheduler_enabled)
        return;
    /* Fast skip: nobody carries WAIT_TIMER, so the walk below could
     * not match anything.  Keeps the per-tick cost O(1) when the
     * system is idle of sleepers (the common case), independent of
     * the resident process count. */
    if (u32TimerWaiters == 0)
        return;
    mkrn_process_t *p = all_procs;
    while (p) {
        if ((p->state_tags & M4K_SCHED_SLEEPING)
            && (p->state_tags & M4K_WAIT_TIMER)
            && p->sleep_ticks != 0) {
            p->sleep_ticks--;
            if (p->sleep_ticks == 0) {
                mkrn_process_wakeup(p);
                if (p->state_tags & M4K_SCHED_SLEEPING) {
                    /* Wakeup rolled back (ready queue full).
                     * Retry next tick — leaving sleep_ticks at 0
                     * would strand the sleeper forever.  wakeup()
                     * cleared WAIT_TIMER per the counter invariant,
                     * so re-arm it here along with the retry. */
                    p->sleep_ticks = 1;
                    p->state_tags |= M4K_WAIT_TIMER;
                    u32TimerWaiters++;
                }
            }
        }
        p = p->next;
    }
}

void mkrn_process_switch_first(void)
{
    if (!current) {
        mkrn_panic("No process to switch to");
    }

    mkrn_process_t *p = current;
    p->state_tags = M4K_SCHED_RUNNING;
    /* NOTE: do NOT ready_enqueue(p) here.  The ready queue holds
     * processes that are waiting to be resumed by a future yield;
     * this process starts running directly and its thread_esp frame
     * would otherwise be consumed now while a stale queue entry still
     * points at it, so the first mkrn_process_yield() would resume a
     * process with an already-consumed frame (garbage EIP -> #UD). */
    scheduler_enabled = 1;

    mkrn_set_kernel_stack(p->kernel_stack);

    asm volatile(
        "movl %0, %%esp\n"
        "popl %%ebx\n"
        "popl %%esi\n"
        "popl %%edi\n"
        "popl %%ebp\n"
        "ret\n"
        :
        : "r" (p->thread_esp)
        : "memory"
    );

    __builtin_unreachable();
}

/* Reap a process: mark its state, notify parent, detach children.
 * Used both by mkrn_process_exit() (current process) and by the
 * scheduler when picking up a M4K_TERMINATE-marked task. */
static void mkrn_process_reap(mkrn_process_t *p)
{
    M4K_LOG_INFO("Process exiting: PID=");
    mkrn_console_write_dec(p->pid);
    mkrn_console_write("\n");

    /* Transition to zombie: keep the PCB (holding the exit status)
     * until the parent harvests it in waitpid, but stop scheduling. */
    p->state_tags &= ~(M4K_SCHED_RUNNING | M4K_SCHED_READY |
                       M4K_SCHED_SLEEPING | M4K_STOPPED | M4K_TERMINATE);
    p->state_tags |= M4K_ZOMBIE;
    ready_remove(p);

    /* Send SIGCHLD to parent */
    mkrn_process_t *parent = mkrn_process_find((pid_t)p->ppid);
    if (parent) {
        mkrn_kill((pid_t)p->ppid, M4K_SIGCHLD);
    }

    process_ctrl.process_count--;

    /* Reparent children to PID 1 */
    mkrn_process_reparent_children(p);
}

/* Dequeue the next runnable task, reaping any that were marked for
 * termination (M4K_TERMINATE).  Returns NULL when the queue is empty. */
static mkrn_process_t *mkrn_process_dequeue_live(void)
{
    for (;;) {
        mkrn_process_t *p = ready_dequeue();
        if (!p)
            return NULL;
        if (p->state_tags & M4K_TERMINATE) {
            mkrn_process_reap(p);
            continue;
        }
        return p;
    }
}

void mkrn_process_exit(int status)
{
    if (!current)
        return;

    current->exit_status = status;
    mkrn_process_reap(current);
    mkrn_process_t *dying = current;

    /* Switch to the next task */
    mkrn_process_t *next = mkrn_process_dequeue_live();
    if (next) {
        /* Publish the handoff BEFORE any logging: mkrn_console_write
         * paths can deliver interrupts whose handlers dereference
         * `current`, which would still point at the reaped zombie
         * PCB below.  The dying PCB stays valid until waitpid reaps
         * it, so reading its fields after the switch is safe. */
        current = next;
        g_current_process = next;
        next->state_tags &= ~(M4K_SCHED_READY | M4K_SCHED_SLEEPING);
        next->state_tags |= M4K_SCHED_RUNNING;

        mkrn_set_kernel_stack(next->kernel_stack);

        mkrn_console_write("[SW]save=0x");
        mkrn_console_write_hex(dying->thread_esp);
        mkrn_console_write(" kstk=0x");
        mkrn_console_write_hex(next->kernel_stack);
        mkrn_console_write(" next=");
        mkrn_console_write_dec(next->pid);
        mkrn_console_write(" esp=0x");
        mkrn_console_write_hex(next->thread_esp);
        mkrn_console_write(" state=0x");
        mkrn_console_write_hex((uint32_t)next->state_tags);
        mkrn_console_write("\n");

        asm volatile(
            "movl %0, %%esp\n"
            "popl %%ebx\n"
            "popl %%esi\n"
            "popl %%edi\n"
            "popl %%ebp\n"
            "ret\n"
            :
            : "r" (next->thread_esp)
            : "memory"
        );
    }

    /* No ready task right now.  Do NOT just hlt forever: a timer or
     * device ISR can wake a sleeping process (ready_enqueue from the
     * interrupt handler) after we parked, and without a running task
     * nobody would ever dispatch it — the system would freeze with
     * runnable work pending.  Park with interrupts enabled and
     * re-probe the queue after every wake-up. */
    for (;;) {
        asm volatile("hlt");

        mkrn_process_t *next = mkrn_process_dequeue_live();
        if (!next)
            continue;

        current = next;
        g_current_process = next;
        next->state_tags &= ~(M4K_SCHED_READY | M4K_SCHED_SLEEPING);
        next->state_tags |= M4K_SCHED_RUNNING;

        mkrn_set_kernel_stack(next->kernel_stack);

        asm volatile(
            "movl %0, %%esp\n"
            "popl %%ebx\n"
            "popl %%esi\n"
            "popl %%edi\n"
            "popl %%ebp\n"
            "ret\n"
            :
            : "r" (next->thread_esp)
            : "memory"
        );
    }
}

void mkrn_process_reparent_children(mkrn_process_t *parent)
{
    if (!parent) return;

    for (mkrn_process_t *p = all_procs; p; p = p->next) {
        if (p->ppid == parent->pid && p != parent) {
            p->ppid = 1;
        }
    }
}

/* ── Process initialization ── */

mkrn_process_t *mkrn_execve_create_idle(void);

void mkrn_process_init(void)
{
    M4K_LOG_INFO("Initializing process management...");

    mkrn_memset(&process_ctrl, 0, sizeof(process_ctrl));
    process_ctrl.next_pid = 1;
    ready_queue_head = 0;
    ready_queue_count = 0;
    all_procs = NULL;
    all_procs_count = 0;
    u32TimerWaiters = 0;

    mkrn_process_t *idle = mkrn_execve_create_idle();
    if (!idle) {
        mkrn_panic("Failed to create idle process");
    }

    current = idle;
    g_current_process = idle;
    process_ctrl.current = idle;
    process_ctrl.process_count = 1;
    process_ctrl.next_pid = 2;
    proc_registry_add(idle);

    M4K_LOG_INFO("Idle process created: PID=1");
}

/* ── fill_info for getprocs ── */

int mkrn_process_fill_info(struct mkrn_procinfo *buf, uint32_t max)
{
    if (!buf || max == 0)
        return 0;

    uint32_t written = 0;

    /* Convert state_tags to legacy state values for userspace PS */
#define TAG_TO_STATE(tags) ( \
    ((tags) & M4K_ZOMBIE)     ? 3 : \
    ((tags) & M4K_SCHED_READY)  ? 1 : \
    ((tags) & M4K_SCHED_RUNNING) ? 0 : \
    ((tags) & M4K_SCHED_SLEEPING) ? 2 : 2)

    /* Write current first */
    if (current && written < max) {
        buf[written].pid = current->pid;
        buf[written].ppid = current->ppid;
        buf[written].state = TAG_TO_STATE(current->state_tags);
        buf[written].mem_kb = current->mem_kb;
        mkrn_strncpy(buf[written].name, current->name, 31);
        buf[written].name[31] = '\0';
        written++;
    }

    /* Then every other process in the registry (includes sleeping
     * and zombie processes the ready queue never shows). */
    for (mkrn_process_t *p = all_procs; p && written < max; p = p->next) {
        if (p && p != current) {
            buf[written].pid = p->pid;
            buf[written].ppid = p->ppid;
            buf[written].state = TAG_TO_STATE(p->state_tags);
            buf[written].mem_kb = p->mem_kb;
            mkrn_strncpy(buf[written].name, p->name, 31);
            buf[written].name[31] = '\0';
            written++;
        }
    }
#undef TAG_TO_STATE

    return (int)written;
}

/* ── 4P1 fork_status: clone with selective inheritance ── */

/* Captured by isr_syscall / isr_m4k_syscall at every syscall entry:
 * {user_eip, user_cs, user_eflags, user_esp, user_ss, user_ebp}.
 * Retained for reference/forensics but no longer written by the ISRs —
 * they store into current->user_frame (per-PCB) now; a single global
 * raced against preempting syscalls from other tasks during fork's
 * 128KB stack copy. */
uint32_t g_syscall_user_frame[6];

/* The syscall ISRs address current->user_frame with hardcoded offsets
 * (204..224) because they run before any C frame exists.  Fail the
 * build if the PCB layout ever drifts. */
_Static_assert(
    __builtin_offsetof(mkrn_process_t, user_frame) == 204,
    "idt.asm frame-save offsets (204..224) are stale");

/* Resume trampoline for a freshly forked child: the scheduler pops
 * ebx/esi/edi/ebp and ret's here, then we pop the synthetic
 * interrupt frame and iret back into user mode right after the
 * fork syscall, with eax = 0 (child side). */
void mkrn_fork_child_restore(void)
{
    __asm__ volatile(
        "popl %%eax\n"
        "popl %%ebx\n"
        "popl %%ecx\n"
        "popl %%edx\n"
        "popl %%esi\n"
        "popl %%edi\n"
        "popl %%ebp\n"
        "iret\n"
        : : "r"(0) : "memory");
    __builtin_unreachable();
}

pid_t mkrn_fork_status(uint64_t inherit_mask, uint32_t flags)
{
    if (!(flags & RFPROC)) {
        M4K_LOG_ERROR("fork: no RFPROC");
        return -1;
    }

    if (inherit_mask & (M4K_ZOMBIE | M4K_IDLE | M4K_STATE_RESERVED)) {
        M4K_LOG_ERROR("fork: bad inherit_mask");
        return -1;
    }

    mkrn_process_t *parent = current;
    if (!parent) {
        M4K_LOG_ERROR("fork: no current");
        return -1;
    }

    mkrn_process_t *child = (mkrn_process_t *)mkrn_alloc(sizeof(mkrn_process_t));
    if (!child) {
        M4K_LOG_ERROR("fork: pcb alloc failed");
        return -1;
    }

    mkrn_memset(child, 0, sizeof(mkrn_process_t));

    /* Basic copy from parent */
    child->pid = next_pid();
    child->ppid = parent->pid;
    child->priority = parent->priority;
    child->uid = parent->uid;
    child->euid = parent->euid;
    child->gid = parent->gid;
    child->egid = parent->egid;
    child->group_count = parent->group_count;
    for (uint32_t gi = 0; gi < child->group_count; gi++)
        child->group_list[gi] = parent->group_list[gi];
    for (int ri = 0; ri < M4K_RLIMIT_NLIMITS; ri++) {
        child->rlimits[ri].rlim_cur = parent->rlimits[ri].rlim_cur;
        child->rlimits[ri].rlim_max = parent->rlimits[ri].rlim_max;
    }
    mkrn_strncpy(child->name, parent->name, sizeof(child->name) - 1);
    child->name[sizeof(child->name) - 1] = '\0';
    /* Inherited image; the child's own stack copy is added below. */
    child->mem_kb = parent->mem_kb;
    mkrn_strncpy(child->cwd, parent->cwd, sizeof(child->cwd) - 1);
    child->cwd[sizeof(child->cwd) - 1] = '\0';

    /* State inheritance: only inherit requested bits */
    child->state_tags = parent->state_tags & inherit_mask;

    /* Snapshot the parent's syscall user frame into the child's PCB:
     * the child's own next syscall will refresh it, but between fork
     * and that first syscall an isr entry on the child's context must
     * find a frame to write/read consistently. */
    mkrn_memcpy(child->user_frame, parent->user_frame,
                sizeof(child->user_frame));

    /* If no scheduling class inherited, default to SCHED_READY */
    if (!(child->state_tags & M4K_STATE_SCHED_MASK))
        child->state_tags |= M4K_SCHED_READY;

    /* File descriptors */
    if (flags & RFFDG) {
        /* Copy FD table - FIXME: this would need VFS integration */
    }

    /* Namespace */
    if (flags & RFNAMEG) {
        mkrn_ns_copy(&child->ns, &parent->ns);
    } else {
        mkrn_ns_init(&child->ns);
    }

    /* Environment */
    if (flags & RFENVG) {
        child->envp = parent->envp; /* shared */
    } else {
        child->envp = NULL;
    }

    /* Memory address space */
    if (!(flags & RFMEM)) {
        /* FIXME: proper address space copy would need paging support */
    }

    /* Private kernel stack for the child.  TSS esp0 is per-process
     * (set on each context switch), so the child's future syscalls
     * push onto its own stack instead of clobbering the parent's
     * still-pending ISR frame.  The child's resume block lives on the
     * top of this stack and is consumed once at first resume.
     *
     * Both child stacks come from the buddy zone, NOT the linker
     * heap: the heap's free-list bookkeeping is known-fragile
     * (u32UsedMemory has been observed at 56MB on a 4MB heap), and a
     * ghost free block can overlap the parent's live user stack —
     * the fork-time byte copy then memcpy'd the parent's stack ONTO
     * ITSELF through the overlapping window (rep movsl smear), the
     * child resumed on an all-zero frame and #UD'd at pc=3.
     * Page-granular buddy allocations are disjoint by construction. */
    uint32_t kstack_pages = (M4K_STACK_SIZE + 0xFFF) >> 12;
    uint32_t *kstack = (uint32_t *)mkrn_memory_alloc_page(kstack_pages);
    if (!kstack) {
        M4K_LOG_ERROR("fork: kstack alloc failed");
        mkrn_free(child);
        return -1;
    }
    child->kernel_stack = (uint32_t)kstack + M4K_STACK_SIZE;

    /* The child resumes in user mode right after the fork syscall,
     * with eax = 0 (child side).  It runs the parent's saved frame
     * chain (the legacy wrappers execute
     * `mov %eax,-0x4(%ebp); ...; leave; ret` right after `int $0x80`),
     * so it inherits the parent's user esp/ebp — relocated onto a
     * private byte-for-byte copy of the parent's stack (see below) so
     * the two processes never clobber each other's live frames.
     *
     * Scheduler resume protocol (mkrn_process_yield): esp is restored
     * to thread_esp, then pop ebx / pop esi / pop edi / pop ebp / ret.
     * So thread_esp must point at a block laid out (low -> high):
     *   [ebx][esi][edi][ebp][trampoline-ret]      <- yield pops + ret
     *   [eax][ebx][ecx][edx][esi][edi][ebp]       <- mkrn_fork_child_restore pops
     *   [eip][cs][eflags][esp][ss]                <- iret frame
     */
    uint32_t ueip    = parent->user_frame[0];
    uint32_t ucs     = parent->user_frame[1];
    uint32_t ueflags = parent->user_frame[2];
    uint32_t uesp    = parent->user_frame[3];
    uint32_t uss     = parent->user_frame[4];
    uint32_t uebp    = parent->user_frame[5];
    uint32_t child_top = child->kernel_stack;

    /* Private user stack for the child: a byte-for-byte copy of the
     * parent's stack.  Without this, the child resumes on the parent's
     * live frames and its continuation (m4k_spawn + wrapper calls)
     * pushes INTO the parent's saved-ebp/return-address slots, so the
     * parent later unwinds garbage when it resumes.  The resume esp/ebp
     * are remapped into the copy at the same relative offset. */
    if (parent->user_stack_base) {
        uint32_t upages = (M4K_STACK_SIZE + 0xFFF) >> 12;
        uint32_t *ustack = (uint32_t *)mkrn_memory_alloc_page(upages);
        if (ustack) {
            mkrn_memcpy(ustack, (void *)parent->user_stack_base,
                        M4K_STACK_SIZE);
            uint32_t orig_base = parent->user_stack_base;
            uint32_t new_base = (uint32_t)ustack;
            child->user_stack_base = new_base;
            child->mem_kb += M4K_STACK_SIZE >> 10;
            uesp = new_base + (uesp - orig_base);
            uebp = new_base + (uebp - orig_base);
            /* The byte copy still contains the parent's absolute frame
             * pointers; rebase every saved ebp in the chain the child
             * will unwind (each [ebp] slot up to the outermost frame). */
            uint32_t p = uebp;
            while (p >= new_base &&
                   p < new_base + M4K_STACK_SIZE) {
                uint32_t v = *(uint32_t *)p;
                if (v < orig_base ||
                    v >= orig_base + M4K_STACK_SIZE)
                    break;
                v = new_base + (v - orig_base);
                *(uint32_t *)p = v;
                p = v;
            }
        }
    }

    uint32_t *f = (uint32_t *)child_top;
    *--f = uss;
    *--f = uesp;                  /* user esp: resume on the child's stack copy */
    *--f = ueflags;
    *--f = ucs;
    *--f = ueip;
    *--f = uebp;                  /* user ebp: rebased into the stack copy */
    *--f = 0;                     /* edi */
    *--f = 0;                     /* esi */
    *--f = 0;                     /* edx */
    *--f = 0;                     /* ecx */
    *--f = 0;                     /* ebx */
    *--f = 0;                     /* eax: fork returns 0 in child */
    *--f = (uint32_t)mkrn_fork_child_restore;  /* trampoline ret target */
    *--f = 0;                     /* sched ebp */
    *--f = 0;                     /* sched edi */
    *--f = 0;                     /* sched esi */
    *--f = 0;                     /* sched ebx */
    child->thread_esp = (uint32_t)f;
    child->next = NULL;

    process_ctrl.process_count++;
    proc_registry_add(child);
    if (ready_queue_count >= READY_QUEUE_SIZE) {
        /* Queue full: undo the fork instead of returning a ghost pid
         * that the scheduler will silently drop. */
        M4K_LOG_ERROR("fork: ready queue full");
        proc_registry_remove(child);
        process_ctrl.process_count--;
        mkrn_memory_free_page(
            (void *)(child->kernel_stack - M4K_STACK_SIZE),
            (M4K_STACK_SIZE + 0xFFF) >> 12);
        if (child->user_stack_base)
            mkrn_memory_free_page(
                (void *)child->user_stack_base,
                (M4K_STACK_SIZE + 0xFFF) >> 12);
        mkrn_free(child);
        return -1;
    }
    ready_enqueue(child);

    return (pid_t)child->pid;
}

/* ── 4P1 waitpid ── */

pid_t mkrn_waitpid(pid_t pid, int *status, int options)
{
    (void)options; /* blocking wait only for now */

    /* ECHILD check up front: if no matching child exists at all,
     * POSIX says return -1 — the old code yield()-spun forever on
     * waitpid(pid_of_non_child) or waitpid(-1) from a childless
     * process, burning the CPU and never returning. */
    {
        int has_child = 0;
        pid_t mypid = mkrn_process_get_pid();
        for (mkrn_process_t *p = all_procs; p; p = p->next) {
            if (p->ppid == mypid && p != current
                && (pid == -1 || (uint32_t)pid == p->pid)) {
                has_child = 1;
                break;
            }
        }
        if (!has_child)
            return -1;
    }

    while (1) {
        mkrn_process_t *child = NULL;

        /* Find a matching child in the all-process registry (the
         * ready queue misses zombies — they were removed on exit). */
        for (mkrn_process_t *p = all_procs; p; p = p->next) {
            if (p->ppid == mkrn_process_get_pid()
                && p != current) {
                if (pid == -1 || (uint32_t)pid == p->pid) {
                    child = p;
                    if (child->state_tags & M4K_ZOMBIE)
                        break;
                }
            }
        }

        if (!child) {
            if (options & M4K_WNOHANG)
                return 0;
            /* FIXME: block on WAIT_CHILD */
            mkrn_process_yield();
            continue;
        }

        /* Check if child has exited */
        if (!(child->state_tags & M4K_ZOMBIE)) {
            if (options & M4K_WNOHANG)
                return 0;
            mkrn_process_yield();
            continue;
        }

        /* Reap the zombie */
        uint32_t exit_val = child->exit_status;
        pid_t child_pid = (pid_t)child->pid;

        /* Free the PCB and its stacks */
        proc_free_zombie(child);

        if (status) {
            if (exit_val < M4K_NSIG) {
                /* Killed by signal */
                *status = exit_val; /* low 7 bits = signal number */
            } else {
                /* Normal exit */
                *status = (exit_val & 0xFF) << 8;
            }
        }

        return child_pid;
    }
}

/* Mark a process for termination; the scheduler reaps it the next
 * time it would run.  Safe to call from another process's syscall. */
void mkrn_process_terminate(pid_t pid)
{
    mkrn_process_t *target = mkrn_process_find(pid);
    if (!target)
        return;

    target->state_tags &= ~M4K_SCHED_SLEEPING;
    target->state_tags |= M4K_TERMINATE;
    /* A SIGKILLed sleeper leaves the timer-waiter set through this
     * path (not wakeup()), so drop it from the fast-skip counter
     * here — otherwise u32TimerWaiters would never reach zero and
     * the tick scan would stay permanently enabled. */
    if (target->state_tags & M4K_WAIT_TIMER) {
        target->state_tags &= ~M4K_WAIT_TIMER;
        if (u32TimerWaiters > 0)
            u32TimerWaiters--;
    }
    if (!(target->state_tags & M4K_STATE_SCHED_MASK))
        target->state_tags |= M4K_SCHED_READY;
    /* A SLEEPING or STOPPED target is not in the ready queue — merely
     * setting M4K_SCHED_READY would never get it dispatched, so the
     * M4K_TERMINATE mark would sit forever and waitpid would hang.
     * Re-enqueue so the scheduler's reap path sees it (queue-full is
     * tolerable: a queued target gets reaped on its next dequeue). */
    if (!mkrn_process_is_ready(target->pid))
        ready_enqueue(target);
}

/* ── 4P1 kill ── */

int mkrn_kill(pid_t pid, int sig)
{
    if (sig <= 0 || sig >= M4K_NSIG)
        return -1;

    mkrn_process_t *target = mkrn_process_find(pid);
    if (!target)
        return -1;

    /* PID 1 is immune to SIGKILL */
    if (pid == 1 && sig == M4K_SIGKILL)
        return 0;

    mkrn_signal_deliver(target, sig);
    return 0;
}

/* ── 4P1 setns (namespace control) ── */

int mkrn_setns(const char *path, const char *target, uint32_t flags)
{
    if (!current || !path || !target)
        return -1;

    return mkrn_ns_set(&current->ns, path, target, flags);
}

/* ── 4P1 spawn: create a NEW process from an ELF (not an image swap) ──
 *
 * The old implementation was a stub returning -1, and the M4K_SYS_SPAWN
 * syscall was actually execve() — it replaced the caller's image, which
 * is why "spawn a second app" never produced a second PID.
 *
 * Without an MMU a process's link address is its physical address, so
 * two live copies of the same binary cannot coexist.  Rather than
 * silently scribbling over the first copy, mkrn_elf_load_into() compares
 * the new image window against every live process and fails the spawn.
 * That is a documented limitation of the flat model, not a bug in this
 * path; paging removes it.
 */
pid_t mkrn_spawn(const char *path, char *const argv[],
                 char *const envp[], uint32_t flags)
{
    (void)flags;

    if (!path || !current)
        return -1;

    int fd = mkrn_vfs_open(path, M4K_O_RDONLY);
    if (fd < 0) {
        M4K_LOG_ERROR("spawn: open failed");
        return -1;
    }

    const uint32_t cap = 1u << 20;      /* largest known ELF ~363 KB */
    u8 *elf_buf = (u8 *)mkrn_memory_alloc_page(cap >> 12);
    if (!elf_buf) {
        M4K_LOG_ERROR("spawn: staging alloc failed");
        mkrn_vfs_close(fd);
        return -1;
    }

    u32 total = 0;
    for (;;) {
        int n = mkrn_vfs_read(fd, elf_buf + total, cap - total);
        if (n < 0)
            break;
        if (n == 0)
            break;
        total += (u32)n;
        if (total >= cap)
            break;
    }
    mkrn_vfs_close(fd);

    if (total == 0 || total >= cap) {
        M4K_LOG_ERROR("spawn: read failed or ELF too large");
        mkrn_memory_free_page(elf_buf, cap >> 12);
        return -1;
    }

    mkrn_process_t *child =
        (mkrn_process_t *)mkrn_alloc(sizeof(mkrn_process_t));
    if (!child) {
        M4K_LOG_ERROR("spawn: pcb alloc failed");
        mkrn_memory_free_page(elf_buf, cap >> 12);
        return -1;
    }
    mkrn_memset(child, 0, sizeof(mkrn_process_t));

    child->pid = next_pid();
    child->ppid = current->pid;
    child->uid = current->uid;
    child->euid = current->euid;
    child->gid = current->gid;
    child->egid = current->egid;
    child->priority = M4K_PRIO_NORMAL;
    mkrn_strncpy(child->cwd, current->cwd, sizeof(child->cwd) - 1);
    child->cwd[sizeof(child->cwd) - 1] = '\0';
    for (int ri = 0; ri < M4K_RLIMIT_NLIMITS; ri++) {
        child->rlimits[ri].rlim_cur = current->rlimits[ri].rlim_cur;
        child->rlimits[ri].rlim_max = current->rlimits[ri].rlim_max;
    }
    child->argv = (char **)argv;
    child->envp = (char **)envp;
    mkrn_ns_init(&child->ns);

    /* Private kernel stack (TSS esp0 is per process). */
    void *kstack = mkrn_memory_alloc_page((M4K_STACK_SIZE + 0xFFF) >> 12);
    if (!kstack) {
        M4K_LOG_ERROR("spawn: kernel stack alloc failed");
        mkrn_free(child);
        mkrn_memory_free_page(elf_buf, cap >> 12);
        return -1;
    }
    child->kernel_stack = (uint32_t)kstack + M4K_STACK_SIZE;

    const char *base = path;
    for (const char *s = path; *s; s++)
        if (*s == '/')
            base = s + 1;

    if (mkrn_elf_load_into(child, elf_buf, total, base) != 0) {
        M4K_LOG_ERROR("spawn: ELF load refused");
        mkrn_memory_free_page(kstack, (M4K_STACK_SIZE + 0xFFF) >> 12);
        mkrn_free(child);
        mkrn_memory_free_page(elf_buf, cap >> 12);
        return -1;
    }
    mkrn_memory_free_page(elf_buf, cap >> 12);

    /* The loader marks its target RUNNING because execve() hands control
     * straight back to it.  A spawned child has never run: it must be
     * READY or the scheduler will never pick it up. */
    child->state_tags = M4K_SCHED_READY;

    process_ctrl.process_count++;
    proc_registry_add(child);

    if (ready_enqueue(child) != 0) {
        M4K_LOG_ERROR("spawn: ready queue full");
        proc_registry_remove(child);
        process_ctrl.process_count--;
        if (child->user_stack_base)
            mkrn_memory_free_page((void *)child->user_stack_base,
                                  (M4K_STACK_SIZE + 0xFFF) >> 12);
        mkrn_memory_free_page((void *)(child->kernel_stack - M4K_STACK_SIZE),
                              (M4K_STACK_SIZE + 0xFFF) >> 12);
        mkrn_free(child);
        return -1;
    }

    M4K_LOG_INFO("spawn: child ready");
    mkrn_console_write("spawn: pid ");
    mkrn_console_write_dec(child->pid);
    mkrn_console_write(" <- ");
    mkrn_console_write(path);
    mkrn_console_write("\n");

    return (pid_t)child->pid;
}

/* ── Scheduling class (nice) ── */

int mkrn_process_set_priority(pid_t pid, uint32_t prio)
{
    if (prio > M4K_PRIO_LOW)
        return -1;

    mkrn_process_t *p = mkrn_process_find(pid);
    if (!p)
        return -1;

    p->priority = prio;
    p->sched_skip = 0;
    return 0;
}

int mkrn_process_get_priority(pid_t pid)
{
    mkrn_process_t *p = mkrn_process_find(pid);
    if (!p)
        return -1;
    return (int)p->priority;
}

/* ── Program break ──
 *
 * The heap lives between the loaded image and the next 1 MiB slot
 * boundary (see execve.c), so it can never reach a neighbouring
 * fixed-address image.  Requests outside that window are refused
 * rather than silently granted — without an MMU there is no page fault
 * to catch the mistake later. */
uint32_t mkrn_process_brk(uint32_t addr)
{
    mkrn_process_t *p = current;
    if (!p)
        return (uint32_t)-1;

    if (addr == 0)
        return p->brk_cur;

    if (p->brk_end <= p->image_hi)
        return (uint32_t)-1;            /* no brk window for this image */
    if (addr < p->image_hi || addr > p->brk_end)
        return (uint32_t)-1;

    if (addr > p->brk_cur)
        mkrn_memset((void *)p->brk_cur, 0, addr - p->brk_cur);

    p->brk_cur = addr;
    return p->brk_cur;
}

/* ── Signal pending check ── */

int mkrn_process_has_pending_signal(mkrn_process_t *p)
{
    if (!p) return 0;
    return (p->pending_signals != 0);
}


