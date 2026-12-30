/*
 * M4KK1 4P1 - elf.h
 * Description: ELF binary format structure definitions.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#pragma once

#include <stdint.h>

#define M4K_ELF_NIDENT       16
#define M4K_ELFMAG0         0x7F
#define M4K_ELFMAG1         'E'
#define M4K_ELFMAG2         'L'
#define M4K_ELFMAG3         'F'

typedef struct {
    u8  e_ident[M4K_ELF_NIDENT];
    u16 e_type;
    u16 e_machine;
    u32 e_version;
    u32 e_entry;
    u32 e_phoff;
    u32 e_shoff;
    u32 e_flags;
    u16 e_ehsize;
    u16 e_phentsize;
    u16 e_phnum;
    u16 e_shentsize;
    u16 e_shnum;
    u16 e_shstrndx;
} __attribute__((packed)) mkrn_elf32_ehdr_t;

typedef struct {
    u32 p_type;
    u32 p_offset;
    u32 p_vaddr;
    u32 p_paddr;
    u32 p_filesz;
    u32 p_memsz;
    u32 p_flags;
    u32 p_align;
} __attribute__((packed)) mkrn_elf32_phdr_t;

#define M4K_EI_CLASS        4
#define M4K_EI_DATA         5
#define M4K_EI_VERSION      6
#define M4K_EI_OSABI        7

#define M4K_ELFCLASS32      1
#define M4K_ELFCLASS64      2
#define M4K_ELFDATA2LSB     1
#define M4K_ET_EXEC         2
#define M4K_ET_DYN          3
#define M4K_EM_386          3
#define M4K_EM_X86_64       62
#define M4K_EV_CURRENT      1

#define M4K_PT_NULL         0
#define M4K_PT_LOAD         1
#define M4K_PT_DYNAMIC      2
#define M4K_PT_INTERP       3

#define M4K_PF_X            1
#define M4K_PF_W            2
#define M4K_PF_R            4

/* Dynamic section tags (ELF32) */
#define M4K_DT_NULL         0
#define M4K_DT_NEEDED       1
#define M4K_DT_PLTRELSZ     2
#define M4K_DT_PLTGOT       3
#define M4K_DT_STRTAB       5
#define M4K_DT_SYMTAB       6
#define M4K_DT_STRSZ        10
#define M4K_DT_SYMENT       11
#define M4K_DT_REL          17
#define M4K_DT_RELSZ        18
#define M4K_DT_RELENT       19
#define M4K_DT_PLTREL       20
#define M4K_DT_JMPREL       23

/* i386 dynamic relocation types */
#define M4K_R_386_NONE      0
#define M4K_R_386_32        1
#define M4K_R_386_PC32      2
#define M4K_R_386_GLOB_DAT  6
#define M4K_R_386_JMP_SLOT  7
#define M4K_R_386_RELATIVE  8

#define M4K_ELF32_R_SYM(i)  ((i) >> 8)
#define M4K_ELF32_R_TYPE(i) ((uint8_t)(i))

typedef struct {
    int32_t  d_tag;
    uint32_t d_val;
} __attribute__((packed)) mkrn_elf32_dyn_t;

typedef struct {
    uint32_t r_offset;
    uint32_t r_info;
} __attribute__((packed)) mkrn_elf32_rel_t;

typedef struct {
    uint32_t st_name;
    uint32_t st_value;
    uint32_t st_size;
    uint8_t  st_info;
    uint8_t  st_other;
    uint16_t st_shndx;
} __attribute__((packed)) mkrn_elf32_sym_t;
