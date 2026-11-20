# M4KK1 RISC-V Architecture Makefile
# 独特的M4KK1 RISC-V架构构建
#
# ---------------------------------------------------------------------------
# NOT A BUILDABLE TARGET.  Template only: i386 NASM + -m32 flags, and
# sys/src/arch/riscv/include does not exist.  See arch/README.md.
# ---------------------------------------------------------------------------
ifneq ($(M4K_ALLOW_STUB_BUILD),1)
$(error arch/riscv is a placeholder, NOT a bootable target - see arch/README.md)
endif

# 源代码文件
arch_src := $(wildcard boot/*.asm kernel/*.asm mm/*.asm)
arch_src += $(wildcard boot/*.c kernel/*.c mm/*.c)

# 目标文件名
ARCH_LIB := arch_riscv.a

# 包含通用构建规则
include ../../scripts/Makefile.include

# 架构对象文件
arch_y := $(patsubst %.asm,%.o,$(filter %.asm,$(arch_src)))
arch_y += $(patsubst %.c,%.o,$(filter %.c,$(arch_src)))

# 汇编标志
ASFLAGS := -f elf64

# C编译标志
CFLAGS := -Wall -Wextra -O2 -g -ffreestanding -nostdlib -march=rv64gc -mabi=lp64
CFLAGS += -I$(srctree)/sys/src/include -I$(srctree)/sys/src/arch/riscv/include
CFLAGS += -DKERNEL_VERSION=\"$(KERNEL_VERSION)\"

# 默认目标
.PHONY: all
all: $(ARCH_LIB)

# 构建静态库
$(ARCH_LIB): $(arch_y)
	$(AR) rcs $@ $^

# 汇编文件编译规则
%.o: %.asm
	$(AS) $(ASFLAGS) $< -o $@

# C文件编译规则
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# 清理目标
.PHONY: clean
clean:
	rm -f $(arch_y) $(ARCH_LIB)

# 安装目标
.PHONY: install
install: $(ARCH_LIB)
	@echo "安装RISC-V架构相关库..."