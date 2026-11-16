# Per-kind build, run by source/ps1/Makefile from build/ps1/<KIND>/ (never directly).
# Sources are found through VPATH; objects land beside this directory's outputs.

ifndef ROOT
$(error source/ps1/build.mk is run by source/ps1/Makefile)
endif

VPATH = $(ROOT)/source/ps1
TARGET = sonicr
TYPE = ps-exe

SRCS = \
main.cpp \
demo.cpp \
pack.cpp \
pack_core.c \
render/world.cpp \
platform/arena.cpp \
platform/irq_guard.cpp \
platform/pad.cpp \
platform/perf.cpp \
platform/stack.cpp

# Test-only files are not even compiled into the other kinds.
ifeq ($(KIND),test)
SRCS += platform/vramread.cpp
endif

# The world's hot face loops in assembly (P05b); WORLD_ASM=0 builds the C reference loops instead.
WORLD_ASM ?= 1
ifeq ($(WORLD_ASM),1)
SRCS += render/hot.S
endif

CPPFLAGS += -I$(ROOT)/source/ps1 -I.
CXXFLAGS += -std=c++20 -fcoroutines

include $(ROOT)/../nugget/psyqo/psyqo.mk

# The R3000A has no FPU: soft float and libgcc's helpers, after the include so it overrides common.mk's flags.
CPPFLAGS += -msoft-float
LDFLAGS += -msoft-float -lgcc

# The world renderer's inner loops: speed over size (P05); the hot face loops in assembly (P05b, WORLD_ASM=0 builds
# the C reference loops instead).
render/world.o: CPPFLAGS += -O2
CPPFLAGS += -DWORLD_ASM=$(WORLD_ASM)

# Stock console: 2 MiB.
LDFLAGS += -Wl,--defsym,RAM_SIZE=2M

STAMP := $(shell cd $(ROOT) && git rev-parse --short=8 HEAD 2>/dev/null || echo nogit)$(if $(shell cd $(ROOT) && git status --porcelain -- source/ps1 tools/ps1 2>/dev/null),+)
$(shell $(ROOT)/tools/ps1/gen_build.sh . $(KIND) $(STAMP))
$(info sonicr build: KIND=$(KIND) stamp=$(STAMP))
