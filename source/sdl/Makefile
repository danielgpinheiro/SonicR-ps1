# Sonic R SDL2 build
# Pure C + SDL2 + OpenGL. Builds on macOS, Linux, and Windows (MSYS2/MinGW UCRT64).

SRCDIR = src
BUILDDIR = build

# Platform detection
UNAME_S  := $(shell uname -s)
IS_MINGW := $(filter MINGW% MSYS%, $(UNAME_S))

# Optional features. Override from the command line, e.g. `make SOFT=1`.

ifeq ($(UNAME_S),Darwin)
  CC = clang
  GL_CFLAGS = -DGL_SILENCE_DEPRECATION
  GL_LIBS = -framework OpenGL
  PLATFORM_CFLAGS = -Wno-pointer-bool-conversion
  SANITIZE = -fsanitize=address,undefined -fno-sanitize=shift
  EXTRA_LDFLAGS =
else ifneq ($(IS_MINGW),)
  CC ?= gcc
  GL_CFLAGS =
  GL_LIBS =
  PLATFORM_CFLAGS = -Wno-strict-aliasing -Wno-unused-result -Wno-misleading-indentation \
                     -Wno-array-bounds -Wno-attribute-warning -Wno-maybe-uninitialized \
                     -Wno-parentheses -Wno-type-limits -Wno-stringop-overflow \
                     -Wno-unused-but-set-variable -Wno-implicit-fallthrough \
                     -Wno-error=unknown-pragmas \
                     -D_USE_MATH_DEFINES
  SANITIZE =
  EXTRA_LDFLAGS = -static
else
  CC ?= gcc
  GL_CFLAGS =
  GL_LIBS = -lGL
  PLATFORM_CFLAGS = -Wno-strict-aliasing -Wno-unused-result -Wno-misleading-indentation \
                     -Wno-array-bounds -Wno-attribute-warning -Wno-maybe-uninitialized \
                     -Wno-parentheses -Wno-type-limits -Wno-stringop-overflow \
                     -Wno-unused-but-set-variable -Wno-implicit-fallthrough \
                     -D_GNU_SOURCE
  SANITIZE =
  EXTRA_LDFLAGS =
endif

# All C source files (recursive — picks up subdirectories automatically)
# Exclude GLES2 backend (selected via Makefile.emscripten or GLES2=1)
CSRC = $(shell find $(SRCDIR) -name '*.c' ! -path '$(SRCDIR)/gles2/*')

SDL_CFLAGS = $(shell sdl2-config --cflags)
ifneq ($(IS_MINGW),)
  # Static-link chain for MSYS2 UCRT64: explicit SDL2 + SDL2_mixer codec deps
  # + Win32 system libs. Order matters; opengl32 lives at the tail.
  SDL_LIBS = -lmingw32 -lSDL2main -lSDL2_mixer -lSDL2 \
             -lopusfile -lopus -logg \
             -lvorbisfile -lvorbis -logg \
             -lFLAC -lmpg123 -lxmp -lwavpack \
             -limm32 -lversion -lole32 -loleaut32 -lsetupapi \
             -lwinmm -lgdi32 -luser32 -lshell32 -lws2_32 \
             -lopengl32 -lshlwapi
else
  SDL_LIBS = $(shell sdl2-config --libs) -lSDL2_mixer
endif

# Matchmaker — always enabled (BearSSL for HTTPS + miniupnpc for UPnP).
# BearSSL is compiled from source (sdl/src/net/bearssl/), no external dep.
ifneq ($(IS_MINGW),)
  MATCHMAKER_CFLAGS = -DSONICR_MATCHMAKER -DMINIUPNP_STATICLIB
  MATCHMAKER_LIBS   = -lminiupnpc -lws2_32 -liphlpapi
else
  # miniupnpc lives outside the default compiler search path on macOS
  # (Homebrew) and on many Linux distros, so ask pkg-config for the real
  # -I/-L flags. Fall back to a bare -lminiupnpc if pkg-config can't see it.
  MINIUPNPC_PC := $(shell pkg-config --exists miniupnpc && echo yes)
  ifeq ($(MINIUPNPC_PC),yes)
    MATCHMAKER_CFLAGS = -DSONICR_MATCHMAKER $(shell pkg-config --cflags miniupnpc)
    MATCHMAKER_LIBS   = $(shell pkg-config --libs miniupnpc)
  else
    MATCHMAKER_CFLAGS = -DSONICR_MATCHMAKER
    MATCHMAKER_LIBS   = -lminiupnpc
  endif
endif

# Single-precision build: route sr_double → float. The actual DC build pairs
# this with `-m4-single-only` (sh-elf-gcc), which constrains code generation
# to single precision regardless of literal types. Host FLOAT32=1 builds are
# for type/wrapper-coverage testing only, not bit-exact DC simulation.
FLOAT32 ?= 0
ifeq ($(FLOAT32),1)
  FLOAT32_CFLAGS = -DSONICR_FLOAT32
else
  FLOAT32_CFLAGS =
endif

# Host oracle (PS1 port, P01): `make ORACLE=1` builds a headless, deterministic
# reference binary — no SDL, no OpenGL, no mixer, virtual clock, scripted pads,
# per-tick state trace. The SDL platform and sound files are left out and
# oracle/*.c takes their place; it draws through the software backend (SOFT=1)
# with the present replaced by an optional PNG dump. `SAN=1` keeps the
# sanitizers on (own build directory). The normal build is not affected.
ORACLE ?= 0
SAN ?= 0
# P09 WP0: `make ORACLE=1 REFPIC=1` = the oracle with textured reference pictures (oracle/refpic.c) in its own
# build directory; the oracle itself compiles without that file and with the same code as before.
REFPIC ?= 0
TARGET_NAME = sonicr
ifeq ($(ORACLE),1)
  SOFT = 1
  TARGET_NAME = sonicr_oracle
  ifeq ($(SAN),1)
    BUILDDIR = ../../build/oracle-san
  else ifeq ($(REFPIC),1)
    BUILDDIR = ../../build/oracle-pic
    SANITIZE =
  else
    BUILDDIR = ../../build/oracle
    SANITIZE =
  endif
  ORACLE_SRC = $(wildcard oracle/*.c)
  ifneq ($(REFPIC),1)
    ORACLE_SRC := $(filter-out oracle/refpic.c, $(ORACLE_SRC))
  endif
  ORACLE_OBJS = $(patsubst oracle/%.c, $(BUILDDIR)/oracle/%.o, $(ORACLE_SRC))
  # oracle/shim holds stand-in <SDL.h> / <SDL_mixer.h>, so the upstream sound
  # files compile unchanged against a mixer that plays nothing (oracle/sdl_fake.c).
  ORACLE_CFLAGS = -DSONICR_ORACLE -Ioracle -ffp-contract=off
  ifeq ($(REFPIC),1)
    ORACLE_CFLAGS += -DSONICR_REFPIC
  endif
  SDL_CFLAGS = -Ioracle/shim
  CSRC := $(filter-out $(SRCDIR)/platform/platform_sdl.c, $(CSRC))
  GL_LIBS =
  SDL_LIBS =
else
  ORACLE_OBJS =
  ORACLE_CFLAGS =
endif

# Host twin (PS1 port, P06): `make PS1SIM=1` builds the game's logic as the
# PlayStation build compiles it (SONICR_PS1) on the oracle's null platform,
# clock and trace, without the desktop renderer, the SDL sound backends and the
# network. A file is either shared by the twin and the console or not in the
# twin: TWIN_DROP is the list (docs/ps1/memory-model.md). twin/*.c holds the
# stand-ins for what the console replaces (drawing).
PS1SIM ?= 0
ifeq ($(PS1SIM),1)
  TARGET_NAME = sonicr_twin
  # SAN=1: the twin with the sanitizers (own build directory; twin_suite.sh TWIN_BIN=build/twin-san/sonicr_twin)
  ifeq ($(SAN),1)
    BUILDDIR = ../../build/twin-san
  else
    BUILDDIR = ../../build/twin
    SANITIZE =
  endif
  # NODRAW=1 (P07 D27): the P07 console's data set, no draw-only data (racer lighting, animation frames, front-end
  # scene records); own build directory with -nodraw appended (build/twin-nodraw, build/twin-san-nodraw)
  ifeq ($(NODRAW),1)
    BUILDDIR := $(BUILDDIR)-nodraw
    NODRAW_CFLAGS = -DSR_NODRAW
  endif
  # Kept on purpose: render_scene.c (camera and terrain sampling, no drawing),
  # weather.c (the particle simulation draws Random(); its Draw* functions
  # reach the R_* stand-ins), sound/*_sdl.c on the oracle's silent mixer (the
  # logical CD track and its timer drive screen logic; P10 replaces them).
  TWIN_DROP ?= qrcodegen r_gl_backend r_soft_backend render_gl hud_full render_char_sprites \
               render_character_credits render_character_d3d render_character_podium \
               render_grid_d3d render_helpers render_hidden_obj render_track_d3d render_track_sdl sky_render
  CSRC := $(filter-out $(addprefix $(SRCDIR)/,$(addsuffix .c,$(TWIN_DROP))), \
            $(wildcard $(SRCDIR)/*.c $(SRCDIR)/sound/*.c $(SRCDIR)/input/*.c))
  # twin/null_<file>.c stands in for a dropped <file>.c; null_net.c and null_oracle.c always (no network, no census)
  TWIN_NULLS = $(wildcard $(addprefix twin/null_,$(addsuffix .c,$(notdir $(TWIN_DROP)))) \
               twin/null_net.c twin/null_oracle.c)
  ORACLE_SRC = $(filter-out oracle/png_out.c oracle/census.c,$(wildcard oracle/*.c)) $(TWIN_NULLS) \
               $(filter-out twin/null_%,$(wildcard twin/*.c))
  ORACLE_OBJS = $(patsubst %.c, $(BUILDDIR)/%.o, $(ORACLE_SRC))
  ORACLE_CFLAGS = -DSONICR_ORACLE -DSONICR_PS1 -DSONICR_TWIN -Ioracle -Itwin -I../ps1 -ffp-contract=off $(NODRAW_CFLAGS)
  SDL_CFLAGS = -Ioracle/shim
  MATCHMAKER_CFLAGS =
  MATCHMAKER_LIBS =
  GL_LIBS =
  SDL_LIBS =
endif

# Software wireframe backend: r_soft_backend.c replaces r_gl_backend.c and
# render_gl.c (they gate themselves out under the define). No header deps in
# this Makefile — run `make clean` when toggling.
SOFT ?= 0
ifeq ($(SOFT),1)
  SOFT_CFLAGS = -DSONICR_SOFT_RENDER
else
  SOFT_CFLAGS =
endif

#         -Wno-unused-variable -Wno-unused-function \
#         -Wno-unused-parameter \


# The oracle and the twin track header dependencies (P06: a changed header must rebuild what includes it, or a
# trace comparison runs on stale objects).
ifneq ($(filter 1,$(ORACLE) $(PS1SIM)),)
  DEPFLAGS = -MMD -MP
endif

CFLAGS = -I$(SRCDIR) -std=c11 -Os -g -Wall -Wextra -Werror $(DEPFLAGS) \
         $(SANITIZE) -fno-common \
         -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast \
         -DSONICR_SDL -DSONICR_DEBUG_LOG \
         $(PLATFORM_CFLAGS) $(GL_CFLAGS) \
         $(SDL_CFLAGS) $(MATCHMAKER_CFLAGS) $(FLOAT32_CFLAGS) $(SOFT_CFLAGS) $(ORACLE_CFLAGS)
LDFLAGS = $(SANITIZE) $(GL_LIBS) -lm $(SDL_LIBS) $(MATCHMAKER_LIBS) $(EXTRA_LDFLAGS)

# Object files
COBJS = $(patsubst $(SRCDIR)/%.c, $(BUILDDIR)/%.o, $(CSRC))
OBJS = $(COBJS) $(ORACLE_OBJS)

TARGET = $(BUILDDIR)/$(TARGET_NAME)

# Release build: no sanitizers, full optimization
RELEASE_BUILDDIR = build-release
RELEASE_CFLAGS = -I$(SRCDIR) -std=c11 -Os -g -Wall -Wextra \
                 -fno-common \
                 -Wno-unused-variable -Wno-unused-function \
                 -Wno-unused-parameter \
                 -DSONICR_SDL \
                         $(PLATFORM_CFLAGS) $(GL_CFLAGS) \
                 $(SDL_CFLAGS) $(MATCHMAKER_CFLAGS) $(FLOAT32_CFLAGS) $(SOFT_CFLAGS)
RELEASE_LDFLAGS = $(GL_LIBS) -lm $(SDL_LIBS) $(MATCHMAKER_LIBS) $(EXTRA_LDFLAGS)
RELEASE_OBJS = $(patsubst $(SRCDIR)/%.c, $(RELEASE_BUILDDIR)/%.o, $(CSRC))
RELEASE_TARGET = $(RELEASE_BUILDDIR)/sonicr

.PHONY: all clean release release-clean twin-files twin-nulls
.DEFAULT_GOAL := all

# The shared game files the twin compiles (PS1SIM=1): tools/ps1/check_link.sh --twin measures them for MIPS.
twin-files:
	@echo $(CSRC)

# The twin's stand-ins for the dropped files (P07: the console links the same ones, source/ps1/build.mk).
twin-nulls:
	@echo $(TWIN_NULLS)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) -o $@ $^ $(LDFLAGS)

$(BUILDDIR)/excluded/%.o: $(SRCDIR)/excluded/%.c | $(BUILDDIR)/excluded
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILDDIR)/%.o: $(SRCDIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILDDIR)/oracle/%.o: oracle/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILDDIR)/twin/%.o: twin/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILDDIR)/excluded:
	mkdir -p $(BUILDDIR)/excluded

ifneq ($(DEPFLAGS),)
-include $(OBJS:.o=.d)
endif

clean:
	rm -rf $(BUILDDIR)

release: $(RELEASE_TARGET)

$(RELEASE_TARGET): $(RELEASE_OBJS)
	$(CC) -o $@ $^ $(RELEASE_LDFLAGS)

$(RELEASE_BUILDDIR)/excluded/%.o: $(SRCDIR)/excluded/%.c | $(RELEASE_BUILDDIR)/excluded
	$(CC) $(RELEASE_CFLAGS) -c -o $@ $<

$(RELEASE_BUILDDIR)/%.o: $(SRCDIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(RELEASE_CFLAGS) -c -o $@ $<

$(RELEASE_BUILDDIR)/excluded:
	mkdir -p $(RELEASE_BUILDDIR)/excluded

release-clean:
	rm -rf $(RELEASE_BUILDDIR)
