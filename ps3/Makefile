# Compile and link the game for the PPU: make -C ps3 -j4, from the root. Makes build/ico.elf.
# Needs the PS2 build first (./build.sh): it writes the game's data tables as C, from your own disc.

PS3DEV ?= $(HOME)/ps3dev
CC := $(PS3DEV)/ppu/bin/powerpc64-ps3-elf-gcc
ROOT := ..
OUT := build

# debug_exception.c is the PS2 crash screen (MIPS registers); its functions get stubs.
# A file in ps3/src/ replaces the game file of the same name.
SRCS := $(filter-out ico2/common/src/debug_exception.c $(patsubst src/%,\%/%,$(wildcard src/*.c)),\
	$(patsubst $(ROOT)/%,%,$(shell find $(ROOT)/ico2 -name '*.c' | sort)))
SRCS += $(patsubst %,ps3/%,$(wildcard src/*.c))
SRCS += $(patsubst $(ROOT)/%,%,$(wildcard $(ROOT)/build/pal/data/*.c))
# The PS2's own versions, so that sorting order and rounding stay the same (rand is in src/ps2libc.c).
SRCS += sce/libsndn2/sound.c sce/libc/stdlib/qsort.c $(patsubst $(ROOT)/%,%,$(wildcard $(ROOT)/sce/libm/*/*.c))
OBJS := $(SRCS:%.c=$(OUT)/%.o) $(OUT)/effects.o $(OUT)/strips.o

# Match the EE compiler's assumptions: signed char, no fused multiply-add,
# type punning and integer wraparound allowed, shared tentative globals.
# No automatic AltiVec: it always rounds to nearest, and the game rounds toward zero.
# Rounding, as on the PS2: constants worked out by the compiler to nearest; at run time toward zero, but divisions and
# double precision (software on the PS2) to nearest, which nearest.awk does by switching the mode around them. Our own math in
# src/ does its own rounding. sf_atan.c adds two constants at run time.
# ptr32.cc: 4-byte pointers; in the game's files 8-byte numbers with the low word first, as on the PS2.
CFLAGS := -fplugin=$(OUT)/ptr32.so -std=gnu89 -O2 -mcpu=cell -fsigned-char -ffp-contract=off -fno-strict-aliasing \
	-fwrapv -fcommon -fno-builtin -fno-tree-vectorize -MMD -MP \
	-DTARGET_PS3 -DVERSION_PAL '-DLN(pal,jpn,kor,ntsc,aug6,jun26,cn)=pal' $(CHECK)
# CHECK and CHECKLINK: extra options for a test build (tests/width.sh)
# Never -w: it hides calls to undeclared functions, which pass and return the wrong types.
WARN := -Wno-discarded-qualifiers -Wno-discarded-array-qualifiers -Werror=implicit-function-declaration

# Each programmer's own include folder first, as the PS2 build does.
prog = $(word 2,$(subst /, ,$<))
INCS = -Iinclude -include ps3.h $(patsubst %,-I$(ROOT)/ico2/%/include,$(prog) sugipon omori common ito fumi seki script) \
	$(patsubst %/,-I%,$(wildcard $(ROOT)/sce/*/))

all: $(OUT)/ico.elf

# librt first: otherwise its startup code takes a C library lock before the lock exists, and the program exits
$(OUT)/ico.elf: $(OBJS) $(OUT)/ico.ld
	PSL1GHT=$(PS3DEV) PS3DEV=$(PS3DEV) $(CC) -mcpu=cell $(OBJS) $(CHECKLINK) -o $@ -T $(OUT)/ico.ld -L$(PS3DEV)/ppu/lib -lm -laudio -lvdec -lrsx -lgcm_sys -lsysutil -lsysfs -lsysmodule -lio -Wl,-u,__librt_write_r -lrt

# The memory map: all of the game's data, heap and stacks lie from 128 to 256 MB, as the game cuts addresses to 28 bits in
# places (no difference on the PS2). It also writes into constant tables, which nothing stops on the PS2: they are writable
# here too.
# Code and data then share the console's first 256 MB, and it only starts the program if their flags agree on the SPUs' access
# (0x00400000 read, 0x00200000 write). RPCS3 does not check that.
$(OUT)/ico.ld: $(PS3DEV)/ppu/powerpc64-ps3-elf/lib/lv2.ld Makefile
	sed '/^\t\.data\.rel\.ro/d; /^\thdr_text/s/(0x01 | 0x04)/(0x00400005)/; /^\thdr_s*r*o*data/s/FLAGS(.*)/FLAGS(0x00600006)/; 0,/^\t\. = ALIGN(256M);/s//\t. = 0x8000000;\n\t.data.rel.ro : { *(.data.rel.ro*) } : hdr_srodata/' $< > $@

$(OUT)/ptr32.so: ptr32.cc
	@mkdir -p $(@D)
	g++ -shared -fPIC -fno-rtti -O1 -I$(shell $(CC) -print-file-name=plugin)/include $< -o $@

$(OUT)/%.o: $(ROOT)/%.c Makefile nearest.awk $(OUT)/ptr32.so
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fplugin-arg-ptr32-lowfirst $(WARN) $(INCS) -MT $@ -MF $(@:.o=.d) -S $< -o $(@:.o=.s)
	awk $(EXACT) -f nearest.awk $(@:.o=.s) | $(CC) -mcpu=cell -x assembler -c - -o $@
	@rm $(@:.o=.s)

$(OUT)/ps3/src/%.o: $(ROOT)/ps3/src/%.c Makefile $(OUT)/ptr32.so
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -frounding-math $(WARN) $(INCS) -c $< -o $@

$(OUT)/sce/libm/math/sf_atan.o: CFLAGS += -frounding-math
$(OUT)/sce/libm/%.o: CFLAGS += -ffixed-fr10 -ffixed-fr11 -ffixed-fr12 -ffixed-fr13
$(OUT)/sce/libm/%.o: EXACT = -v exact=1

# the PS3 library's own headers and pointers
$(OUT)/ps3/src/screen.o $(OUT)/ps3/src/gs.o $(OUT)/ps3/src/audio.o $(OUT)/ps3/src/movie.o: $(OUT)/ps3/src/%.o: $(ROOT)/ps3/src/%.c $(OUT)/shaders.h $(ROOT)/ps3/src/size.h Makefile
	@mkdir -p $(@D)
	$(CC) -std=gnu99 -O2 -mcpu=cell -Wall -fno-tree-vectorize -I$(PS3DEV)/ppu/include -I$(OUT) $(EXTRA) -c $< -o $@

# the SPUs' program (spu/), as an array in the PPU's
$(OUT)/ps3/src/gs.o: src/effects.h spu/effects.h spu/strips.h
$(OUT)/effects.o $(OUT)/strips.o: $(OUT)/%.o: spu/%.c spu/effects.h spu/pixels.h spu/strips.h src/size.h
	@mkdir -p $(@D)
	$(PS3DEV)/spu/bin/spu-gcc -O3 -Wall $(filter -DBIG,$(EXTRA)) $< -lm -o $(OUT)/$*.elf
	$(PS3DEV)/bin/bin2s -a 128 $(OUT)/$*.elf > $(OUT)/$*.s
	$(CC) -c $(OUT)/$*.s -o $@

# src/NAME.vp and .fp, vertex and pixel programs in assembly, as arrays NAME_vp and NAME_fp
$(OUT)/shaders.h: $(wildcard src/*.vp src/*.fp)
	@mkdir -p $(@D)
	for f in $^; do n=$$(basename $$f); $(PS3DEV)/bin/cgcomp -a -$$(echo $$n | sed 's/.*\.\(.\)p/\1/') $$f $@.o || exit 1; \
	echo "static unsigned char $$(echo $$n | tr . _)[] __attribute__((aligned(16))) = {"; od -An -v -tu1 $@.o | sed 's/[0-9][0-9]*/&,/g'; echo "};"; \
	done > $@.new && mv $@.new $@

# main in src/kernel.c starts it as a thread
$(OUT)/ico2/common/src/main.o: CFLAGS += -Dmain=icoMain

# defines Sony's functions without their arguments, so it must not see the real declarations
$(OUT)/ps3/src/stubs.o: INCS =

clean: # only what this file made: build/ holds other work too
	rm -rf $(addprefix $(OUT)/,ico2 ps3 sce build ico.elf ptr32.so effects.o effects.s effects.elf)

-include $(OBJS:.o=.d)
