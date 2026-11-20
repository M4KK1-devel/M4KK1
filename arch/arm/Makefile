# M4KK1 ARM Architecture Makefile
# 独特的M4KK1 ARM架构构建
#
# ---------------------------------------------------------------------------
# NOT A BUILDABLE TARGET.  This tree is a source template only:
#   - boot/*.asm is real ARM assembly, but it is fed to i386 NASM (-f elf32)
#   - CFLAGS use 32-bit x86 flags (-m32)
#   - the include path sys/src/arch/arm/include does not exist
# Verified: `make` here fails in nasm with "no such instruction: msr cpsr_c".
# See arch/README.md for what a real port requires.
# ---------------------------------------------------------------------------
ifneq ($(M4K_ALLOW_STUB_BUILD),1)
$(error arch/arm is a placeholder, NOT a bootable target - see arch/README.md)
endif

# 源代码文件
arch_src := $(wildcard boot/*.asm kernel/*.asm mm/*.asm)
arch_src += $(wildcard boot/*.c kernel/*.c mm/*.c)

# 目标文件名
ARCH_LIB := arch_arm.a

# 包含通用构建规则
include ../../scripts/Makefile.include

# 架构对象文件
arch_y := $(patsubst %.asm,%.o,$(filter %.asm,$(arch_src)))
arch_y += $(patsubst %.c,%.o,$(filter %.c,$(arch_src)))

# 汇编标志
ASFLAGS := -f elf32

# C编译标志
CFLAGS := -Wall -Wextra -O2 -g -ffreestanding -nostdlib -m32
CFLAGS += -I$(srctree)/sys/src/include -I$(srctree)/sys/src/arch/arm/include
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
	@echo "安装ARM架构相关库..."