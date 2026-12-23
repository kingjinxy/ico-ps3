# Compile the game code for the PPU. Run from anywhere: make -C ps3 -k -j4
# Objects only so far; no link step until the Sony calls are stubbed.
#   make -C ps3 -k -j4 WARN="-Wpointer-to-int-cast -Wint-to-pointer-cast"   (list the pointer casts)

PS3DEV ?= $(HOME)/ps3dev
CC := $(PS3DEV)/ppu/bin/powerpc64-ps3-elf-gcc
ROOT := ..
OUT := build

# debug_exception.c is the PS2 crash screen (MIPS registers); its functions get stubs.
# A file in ps3/src/ replaces the game file of the same name.
SRCS := $(filter-out ico2/common/src/debug_exception.c $(patsubst src/%,\%/%,$(wildcard src/*.c)),\
	$(patsubst $(ROOT)/%,%,$(shell find $(ROOT)/ico2 -name '*.c' | sort)))
SRCS += $(patsubst %,ps3/%,$(wildcard src/*.c))
OBJS := $(SRCS:%.c=$(OUT)/%.o)

# Match the EE compiler's assumptions: signed char, no fused multiply-add,
# type punning and integer wraparound allowed, shared tentative globals.
# No automatic AltiVec: it always rounds to nearest, and the game rounds toward zero.
CFLAGS := -std=gnu89 -O2 -mcpu=cell -fsigned-char -ffp-contract=off -fno-strict-aliasing \
	-fwrapv -fcommon -fno-builtin -fno-tree-vectorize -frounding-math -MMD -MP \
	-DTARGET_PS3 -DVERSION_PAL '-DLN(pal,jpn,kor,ntsc,aug6,jun26,cn)=pal'
WARN ?= -w

# Each programmer's own include folder first, as the PS2 build does.
prog = $(word 2,$(subst /, ,$<))
INCS = -Iinclude $(patsubst %,-I$(ROOT)/ico2/%/include,$(prog) sugipon omori common ito fumi seki script) \
	$(patsubst %/,-I%,$(wildcard $(ROOT)/sce/*/))

all: $(OBJS)

$(OUT)/%.o: $(ROOT)/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c $< -o $@

clean:
	rm -rf $(OUT)

-include $(OBJS:.o=.d)
