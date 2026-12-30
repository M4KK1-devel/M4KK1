# M4KK1 4P1 - standalone Sprach layout builds using the C drawing path.
# Run make iso at the repository root first to prepare the i386 libc.
ROOT := ../../..
LIB := ../lib
OBJ := $(ROOT)/build_objs/sprach-host
RUNTIME := $(LIB)/m4k_libc/libpcc.a
CC = gcc
LD = ld
CFLAGS := -ffreestanding -nostdlib -nostdinc -m32 -mno-sse -std=gnu99 \
          -fno-stack-protector -fno-pic -fno-pie -O2 -g
CPPFLAGS := -I$(ROOT)/sys/src/include -I$(ROOT)/include \
            -I$(ROOT)/sys/src/arch/m4kk1/include -I$(ROOT)/m4sh \
            -I$(LIB)/m4k_libc/include
LDFLAGS := -m elf_i386 -T sprach.ld -nostdlib -z max-page-size=0x1000
MODES := stack tiling scroll
BINS := $(addprefix sprach_,$(MODES))
CORE := sprach.c $(sort $(wildcard sp_*.c)) icons.c icons_data.c sf_symbols.c \
        libgui.c copland_proto.c pwd.c
OBJECTS := $(addprefix $(OBJ)/,$(CORE:.c=.o))
vpath %.c $(LIB) $(ROOT)/sys/src/copland $(ROOT)/m4sh/lib

.PHONY: all clean
all: $(BINS)

$(BINS): sprach_%: $(OBJECTS) $(OBJ)/sprach_mode_%.o $(RUNTIME) sprach.ld
	$(LD) $(LDFLAGS) -o $@ $(filter %.o %.a,$^)

# GCC otherwise emits an external memcpy for the passwd record assignment.
$(OBJ)/pwd.o: CFLAGS += -minline-all-stringops
$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(wildcard $(OBJ)/*.d)

clean:
	rm -f $(OBJ)/*.o $(OBJ)/*.d $(BINS)
