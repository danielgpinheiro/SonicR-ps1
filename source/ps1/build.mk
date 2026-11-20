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
ifneq ($(filter test gametest,$(KIND)),)
SRCS += platform/vramread.cpp
endif

# P07: the shared game code (the host twin's file set and stand-ins, D27's no-draw-data build; P08: plus hud_full.c's
# 2D layout, its draw-only HUD) on its fiber, with
# its C library (libc/) and the console platform (game/). Each shared file is compiled through a one-line wrapper
# in game_src/ here (main.c and main.cpp would otherwise both make main.o); the lists come from the twin's Makefile
# so the console and the twin cannot drift.
ifneq ($(filter game gametest,$(KIND)),)
SDL := $(ROOT)/source/sdl
GAME_FILES := $(shell $(MAKE) -s -C $(SDL) PS1SIM=1 NODRAW=1 twin-files) \
              $(filter-out twin/null_oracle.c,$(shell $(MAKE) -s -C $(SDL) PS1SIM=1 NODRAW=1 twin-nulls)) \
              oracle/sdl_fake.c src/hud_full.c
# TEST kind: the oracle's clock, input script, trace and platform, as the twin links them (P07 WP4)
ifeq ($(KIND),gametest)
GAME_FILES += oracle/oracle.c oracle/trace.c oracle/platform_oracle.c twin/null_oracle.c
SRCS += game/bot_stub.c game/testmode.c game/pc_sampler.cpp
endif
GAME_WRAPS := $(foreach f,$(GAME_FILES),game_src/$(subst /,_,$(basename $(f))).c)
$(shell mkdir -p game_src; for f in $(GAME_FILES); do w=game_src/$$(echo $${f%.c} | tr / _).c; \
  l="#include \"$(SDL)/$$f\""; [ "$$(cat $$w 2>/dev/null)" = "$$l" ] || echo "$$l" > $$w; done)
SRCS += $(GAME_WRAPS) \
        fiber.cpp fiber_switch.S sr_imath.c \
        game/game_glue.cpp game/cdfile.cpp game/draw_frame.cpp game/platform_ps1.c game/sr_course.c \
        game/racers.c render/racers.cpp game/objects.c render/objects.cpp game/hud.c render/hud.cpp game/front.c render/front.cpp render/weather.cpp render/envmap.cpp \
        audio/spu.cpp audio/sound.cpp audio/cdda.cpp audio/sound_io.c \
        libc/sr_stdio.c libc/sr_stdlib.c libc/sr_math.c

GAME_DEFS := -DSONICR_PS1 -DSONICR_PS1_CONSOLE -DSR_NODRAW $(if $(filter gametest,$(KIND)),-DSONICR_ORACLE)
GAME_INCS := -I$(ROOT)/source/ps1/libc/include -I$(SDL)/src -I$(SDL)/src/sound -I$(SDL)/src/input \
             -I$(SDL)/oracle/shim -I$(SDL)/oracle -I$(SDL)/twin
GAME_C_OBJS := $(GAME_WRAPS:.c=.o) $(if $(filter gametest,$(KIND)),game/bot_stub.o game/testmode.o) sr_imath.o game/platform_ps1.o game/sr_course.o game/racers.o game/objects.o game/hud.o game/front.o libc/sr_stdio.o libc/sr_stdlib.o \
               libc/sr_math.o audio/sound_io.o
$(GAME_C_OBJS) $(GAME_C_OBJS:.o=.dep): CPPFLAGS += $(GAME_INCS) $(GAME_DEFS) -std=gnu11 -w
game/game_glue.o game/game_glue.dep game/cdfile.o game/cdfile.dep fiber.o fiber.dep: CPPFLAGS += -I$(SDL)/src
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
