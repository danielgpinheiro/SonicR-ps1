# Per-kind build, run by source/ps1/Makefile from build/ps1/<KIND>/ (never directly).
# Sources are found through VPATH; objects land beside this directory's outputs.

ifndef ROOT
$(error source/ps1/build.mk is run by source/ps1/Makefile)
endif

VPATH = $(ROOT)/source/ps1
# P12e (plan D46): the debug kinds gamedbg / gametestdbg build what game / gametest build, plus the debug overlay
BKIND := $(KIND:%dbg=%)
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
platform/stack.cpp \
platform/cdread.cpp

# Test-only files are not even compiled into the other kinds.
ifneq ($(filter test gametest,$(BKIND)),)
SRCS += platform/vramread.cpp
endif

# P07: the shared game code (the host twin's file set and stand-ins, D27's no-draw-data build; P08: plus hud_full.c's
# 2D layout, its draw-only HUD) on its fiber, with
# its C library (libc/) and the console platform (game/). Each shared file is compiled through a one-line wrapper
# in game_src/ here (main.c and main.cpp would otherwise both make main.o); the lists come from the twin's Makefile
# so the console and the twin cannot drift.
ifneq ($(filter game gametest,$(BKIND)),)
SDL := $(ROOT)/source/sdl
GAME_FILES := $(shell $(MAKE) -s -C $(SDL) PS1SIM=1 NODRAW=1 twin-files) \
              $(filter-out twin/null_oracle.c,$(shell $(MAKE) -s -C $(SDL) PS1SIM=1 NODRAW=1 twin-nulls)) \
              oracle/sdl_fake.c src/hud_full.c
# TEST kind: the oracle's clock, input script, trace and platform, as the twin links them (P07 WP4)
ifeq ($(BKIND),gametest)
GAME_FILES += oracle/oracle.c oracle/trace.c oracle/platform_oracle.c twin/null_oracle.c
SRCS += game/bot_stub.c game/testmode.c game/pc_sampler.cpp
# D63: the oracle's per-tick trace copy is timed as test work (game/testmode.c), so the record's logic is the release's
LDFLAGS += -Wl,--wrap=oracle_trace_tick
endif
GAME_WRAPS := $(foreach f,$(GAME_FILES),game_src/$(subst /,_,$(basename $(f))).c)
$(shell mkdir -p game_src; for f in $(GAME_FILES); do w=game_src/$$(echo $${f%.c} | tr / _).c; \
  l="#include \"$(SDL)/$$f\""; [ "$$(cat $$w 2>/dev/null)" = "$$l" ] || echo "$$l" > $$w; done)
SRCS += $(GAME_WRAPS) \
        ui/card.cpp save/routing.c save/device.c save/card.cpp save/sectors.cpp fiber.cpp fiber_switch.S sr_imath.c \
        game/game_glue.cpp game/cdfile.cpp game/draw_frame.cpp game/platform_ps1.c game/sr_course.c \
        game/racers.c render/racers.cpp game/objects.c render/objects.cpp game/hud.c render/hud.cpp game/front.c render/front.cpp render/weather.cpp render/envmap.cpp \
        audio/spu.cpp audio/sound.cpp audio/cdda.cpp audio/sound_io.c \
        libc/sr_stdio.c libc/sr_stdlib.c libc/sr_math.c ui/overlay.c ui/loading.cpp
# P16 round 7 (step D2): the racers' limbs in assembly (render/racers_hot.S); RACERS_ASM=0 builds racers.cpp's C
# reference (tools/ps1/racers_ab.sh compares the two)
RACERS_ASM ?= 1
ifeq ($(RACERS_ASM),1)
SRCS += render/racers_hot.S
endif

LDFLAGS += -Wl,--wrap=_ZN5psyqo10MemoryCard10readSectorENS0_4PortEtPvON5eastl8functionIFvNS0_5ErrorEEEE
LDFLAGS += -Wl,--wrap=_ZN5psyqo10MemoryCard11writeSectorENS0_4PortEtPKvON5eastl8functionIFvNS0_5ErrorEEEE

LDFLAGS += $(foreach f,sr_cardDropCaches sr_cardOpenLoaded sr_cardWriteLoaded sr_cardCloseLoaded,-Wl,--wrap=$(f))
GAME_DEFS := -DSONICR_PS1 -DSONICR_PS1_CONSOLE -DSR_NODRAW $(if $(filter gametest,$(BKIND)),-DSONICR_ORACLE)
GAME_INCS := -I$(ROOT)/source/ps1/libc/include -I$(SDL)/src -I$(SDL)/src/sound -I$(SDL)/src/input \
             -I$(SDL)/oracle/shim -I$(SDL)/oracle -I$(SDL)/twin
GAME_C_OBJS := save/routing.o save/device.o $(GAME_WRAPS:.c=.o) $(if $(filter gametest,$(BKIND)),game/bot_stub.o game/testmode.o) sr_imath.o game/platform_ps1.o game/sr_course.o game/racers.o game/objects.o game/hud.o game/front.o ui/overlay.o libc/sr_stdio.o libc/sr_stdlib.o \
               libc/sr_math.o audio/sound_io.o
$(GAME_C_OBJS) $(GAME_C_OBJS:.o=.dep): CPPFLAGS += $(GAME_INCS) $(GAME_DEFS) -std=gnu11 -w
game/game_glue.o game/game_glue.dep game/cdfile.o game/cdfile.dep fiber.o fiber.dep: CPPFLAGS += -I$(SDL)/src
endif

# P12e (plan D46, docs/ps1/debug-overlay.md): the debug overlay (FPS, RAM, VRAM, SPU in the top-right corner)
ifneq ($(BKIND),$(KIND))
SRCS += platform/debug_overlay.cpp
ifeq ($(BKIND),game)
SRCS += platform/heapcount.c
endif
endif

# The world's hot face loops in assembly (P05b); WORLD_ASM=0 builds the C reference loops instead.
WORLD_ASM ?= 1
ifeq ($(WORLD_ASM),1)
SRCS += render/hot.S
endif
# P16 round 7: the clip path in assembly (render/clip.S); CLIP_ASM=0 keeps world.cpp's cell() under the assembly loops
# (tools/ps1/world_ab.sh AB_CLIP=1 compares the two with every face through the clip path)
CLIP_ASM ?= $(WORLD_ASM)
ifeq ($(CLIP_ASM),1)
SRCS += render/clip.S
endif

CPPFLAGS += -I$(ROOT)/source/ps1 -I.
CXXFLAGS += -std=c++20 -fcoroutines

# P11 WP4: the front end's overlay (front.ld: the course arena below the RAM top, the section .front inside it;
# front_end.ld: the heap stops at the arena). front_sections.ld lists the overlay's input sections
# (tools/ps1/ovlgraph.py --ld, from the objects); the other kinds have no front end and an empty list.
OVERLAYSCRIPT := $(ROOT)/source/ps1/front.ld
EXTRA_LDSCRIPT := $(ROOT)/source/ps1/front_end.ld
OVERLAYSECTION := .front
EXTRA_DEPS += front_sections.ld $(OVERLAYSCRIPT) $(EXTRA_LDSCRIPT)
FRONT_ENTRIES := SegaLogoScreen TravellersTalesLogoScreen TitleScreen MainMenuScreen CharacterSelectScreen \
                 CourseSelectScreen MultiPlayerScreen TimeAttackModeSelect MultiPlayerModeSelect OptionsMenuScreen \
                 LoadSaveScreen TimeRankingScreen CreditsScreen ResultsScreen NetworkScreen NetworkScreenReentry
ifneq ($(filter game gametest,$(BKIND)),)
LDFLAGS += $(foreach e,$(FRONT_ENTRIES),-Wl,--wrap=$(e))
endif
# gametest: the heap's bytes in use, counted at the allocator's entry points (game/testmode.c); gamedbg: the same
# counters for the debug overlay (platform/heapcount.c, the same code through platform/heapcount.h)
ifneq ($(filter gametest gamedbg,$(KIND:gametestdbg=gametest)),)
LDFLAGS += $(foreach e,libc_malloc libc_realloc libc_free _Znwj _Znaj _ZdlPv _ZdaPv _ZdlPvj _ZdaPvj,-Wl,--wrap=$(e))
endif

# D63: the race frame's code first in the link, one pass's files beside each other (the world and its assembly loops,
# the racers, the objects, the HUD): the I-cache is 4 KiB direct mapped, and with these files anywhere in the list an
# edit to an unrelated file moved them (Regal Ruin's world +14 lines for a change in the racers and objects alone)
# P16 0.2: render/hot_begin.S and hot_end.S put the block on 4 KiB boundaries (kept by -u through --gc-sections), in
# every kind. (SR-004: the test kind's bench once "crashed" with them; the cause was headless.sh poking a global from
# vertical blank 1, into the OpenBIOS shell's code at that address. Pokes now wait for the EXE to be in RAM.)
SRCS += render/hot_begin.S render/hot_end.S
LDFLAGS += -Wl,-u,sr_hot_begin -Wl,-u,sr_hot_end
SR_FIRST := render/hot_begin.S render/world.cpp render/hot.S render/clip.S game/racers.c render/racers.cpp render/racers_hot.S \
            game/objects.c \
            render/objects.cpp game/hud.c render/hud.cpp render/hot_end.S
SRCS := $(foreach f,$(SR_FIRST),$(filter $(f),$(SRCS))) $(filter-out $(SR_FIRST),$(SRCS))

# P17 (D70): NUGGET = a nugget checkout (psyqo's), default the one beside the repository (the workspace's shim)
NUGGET ?= $(ROOT)/../nugget
include $(NUGGET)/psyqo/psyqo.mk

# P17 (D70): source paths in the image (assert's __FILE__) relative to the repository and nugget, so the disc is the
# same wherever the repository and nugget were cloned (the nugget map last: it wins where both match)
CPPFLAGS += -ffile-prefix-map=$(ROOT)/= -ffile-prefix-map=$(abspath $(NUGGET))/=nugget/ -ffile-prefix-map=$(NUGGET)/=nugget/

# The R3000A has no FPU: soft float and libgcc's helpers, after the include so it overrides common.mk's flags.
CPPFLAGS += -msoft-float
LDFLAGS += -msoft-float -lgcc

# P16 WP0 step 2: the fast memory routines in nugget's memory-s.s (--wrap sends memcpy/memset there; the C ones are
# the small versions, and memcpy was 3.4 % of the race logic's profile), and no zero-divisor trap: the port's integer
# maths never divides by zero on a traced path, and the check is instructions around every div.
LDFLAGS += -Wl,-wrap,memcpy -Wl,-wrap,memset
CPPFLAGS += -mno-check-zero-division

# The world renderer's inner loops: speed over size (P05); the hot face loops in assembly (P05b, WORLD_ASM=0 builds
# the C reference loops instead).
render/world.o: CPPFLAGS += -O2

# P16 WP0 step 2: the rest of the race frame's code at -O2 (every TU is -Os otherwise): the maths and the draw passes
# the profile puts at its top (docs/ps1/p16-report.md WP0), and the four shared game C files that profile names,
# built through game_src/ wrappers. The front end, the parsers and the disc/card code stay -Os: the resident image
# must not grow into D31's ~7 % reserve (docs/ps1/memory-map.md).
SR_HOT_OBJS = sr_imath.o game/objects.o render/racers.o render/objects.o render/hud.o render/weather.o \
              game_src/src_race_update.o game_src/src_track_surface_ai.o game_src/src_ground_collision.o \
              game_src/src_player_movement.o
$(SR_HOT_OBJS): CPPFLAGS += -O2
CPPFLAGS += -DWORLD_ASM=$(WORLD_ASM) -DCLIP_ASM=$(CLIP_ASM) -DRACERS_ASM=$(if $(RACERS_ASM),$(RACERS_ASM),0)

# Stock console: 2 MiB.
LDFLAGS += -Wl,--defsym,RAM_SIZE=2M

STAMP := $(shell cd $(ROOT) && git rev-parse --short=8 HEAD 2>/dev/null || echo nogit)$(if $(shell cd $(ROOT) && git status --porcelain -- source/ps1 tools/ps1 2>/dev/null),+)
$(shell $(ROOT)/tools/ps1/gen_build.sh . $(KIND) $(STAMP))
$(info sonicr build: KIND=$(KIND) stamp=$(STAMP))

# P11 WP4: the overlay's input sections from this kind's objects (before the link): what resident code reaches stays
# resident (ovlgraph.py prints it), the screens are entered through the stubs
front_sections.ld: $(OBJS) $(ROOT)/tools/ps1/ovlgraph.py
ifneq ($(filter game gametest,$(BKIND)),)
	python3 -I $(ROOT)/tools/ps1/ovlgraph.py . --ld $@
else
	echo "/* no front end in this kind */" > $@
endif
