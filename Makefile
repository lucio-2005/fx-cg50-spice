# Name of the module, used in Python as "import spice"
MOD = spice

# The Python interface. The simulator is added below.
SRC = module.c

# Version of PythonExtra+ to build for. The module works with this version and
# later ones.
PYTHONEXTRA = v1.0.0

#---

ARCH = sh4eb
MPY_DIR = .pythonextra/$(PYTHONEXTRA)
.DEFAULT_GOAL = all

# The simulator and the parts of the C library it needs, joined in one object
SRC_O = $(BUILD)/simulator.o
LINK_RUNTIME = 0
BUILD ?= build

include $(MPY_DIR)/py/dynruntime.mk

# Download PythonExtra+ the first time, for its headers and tools
$(MPY_DIR)/py/dynruntime.mk:
	rm -rf $(MPY_DIR)
	git -c advice.detachedHead=false clone -q --depth 1 --branch $(PYTHONEXTRA) \
	  https://github.com/lucio-2005/PythonExtra-Plus $(MPY_DIR)

#--- The simulator

O := $(BUILD)/src
ARCHFLAGS := -m4-nofpu -mb
CORE_O := $(patsubst src/%.c,$(O)/%.o,$(wildcard src/core/*/*.c src/core/*/*/*.c)) \
    $(O)/conf_core.o
OTHER_O := $(addprefix $(O)/,front.o sync.o pool.o stubs.o setjmp.o fastfp.o \
    slow_addsub.o slow_mul.o slow_div.o)

FLAGS := $(ARCHFLAGS) -Wa,--dsp -ffreestanding -fno-pic -fno-common -w \
    -ffunction-sections -fdata-sections -fno-strict-aliasing
# Spice is from before ANSI C
SPICE_FLAGS := $(FLAGS) -std=gnu89 -Dlinux -include src/shim.h \
    -isystem src/compat -Isrc -Isrc/core/include -Isrc/core/dev -Isrc/core

# Speed for the matrix code, size for the rest
$(O)/core/sparse/%.o $(O)/core/ni/%.o: OPT := -O2
OPT ?= -Os

$(O)/core/%.o: src/core/%.c src/shim.h Makefile
	$(ECHO) "CC $<"
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)$(CROSS)gcc $(SPICE_FLAGS) $(OPT) -I$(dir $<) -c $< -o $@

$(O)/conf_core.o $(O)/front.o $(O)/sync.o: $(O)/%.o: src/%.c src/shim.h \
    src/front.h src/sync.h Makefile
	$(ECHO) "CC $<"
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)$(CROSS)gcc $(SPICE_FLAGS) $(OPT) -c $< -o $@

$(O)/pool.o $(O)/stubs.o: $(O)/%.o: src/%.c Makefile
	$(ECHO) "CC $<"
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)$(CROSS)gcc $(FLAGS) -std=gnu11 -O2 -c $< -o $@

$(O)/setjmp.o: src/setjmp.S Makefile
	$(ECHO) "AS $<"
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)$(CROSS)gcc $(FLAGS) -c $< -o $@

# PythonExtra+'s fast maths. It needs libgcc's routines, renamed, for
# infinities, NaNs and subnormal numbers. The names of their files depend on
# how GCC was built.
$(O)/fastfp.o: $(MPY_DIR)/ports/sh/fastfp/fastfp.c Makefile
	$(ECHO) "CC $<"
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)$(CROSS)gcc $(FLAGS) -std=gnu11 -O2 -c $< -o $@

$(O)/slow_%.o: Makefile
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)lib="$$($(CROSS)gcc $(ARCHFLAGS) -print-libgcc-file-name)"; \
	    $(CROSS)ar p "$$lib" $$($(CROSS)ar t "$$lib" | \
	        grep -xE '_$*_df\.o|$(*:addsub=add)df3\.o' | head -n 1) > $@.tmp
	$(Q)$(CROSS)objcopy --redefine-sym ___adddf3=_slow_adddf3 \
	    --redefine-sym ___subdf3=_slow_subdf3 \
	    --redefine-sym ___muldf3=_slow_muldf3 \
	    --redefine-sym ___divdf3=_slow_divdf3 $@.tmp $@

$(BUILD)/core.o: $(CORE_O)
	$(ECHO) "LINK $@"
	$(file >$(BUILD)/core.list,$^)
	$(Q)$(CROSS)ld -r --unique @$(BUILD)/core.list -o $@

# Keep what module.c uses, and what that needs
$(BUILD)/simulator.o: $(BUILD)/module.o $(BUILD)/core.o $(OTHER_O) src/link.ld
	$(ECHO) "LINK $@"
	$(Q)$(CROSS)ld -r -T src/link.ld --gc-sections \
	    $$($(CROSS)nm -u $(BUILD)/module.o | sed -n '/ _mp_/!s/^ *U /-u /p') \
	    $(OTHER_O) $(BUILD)/core.o --start-group \
	    "$$($(CROSS)gcc -print-file-name=libm.a)" \
	    "$$($(CROSS)gcc -print-file-name=libc.a)" \
	    "$$($(CROSS)gcc $(ARCHFLAGS) -print-libgcc-file-name)" \
	    --end-group -o $@
