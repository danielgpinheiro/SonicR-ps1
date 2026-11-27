# Sonic R -> PlayStation: the PS1 program (plan PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md).
#
#   make -C source/ps1                    the release EXE: build/ps1/release/sonicr.ps-exe
#   make -C source/ps1 TEST=1             test build (VRAM readback, test hooks): build/ps1/test/
#   make -C source/ps1 PERF=1             measurement build (GPU tail, counters on screen): build/ps1/perf/
#   make -C source/ps1 disc [TEST=1|PERF=1]   + game.bin / game.cue beside the EXE (tools/ps1/mkdisc.sh)
#   make -C source/ps1 dist               the release disc, checked, in build/ps1/dist/
#   make -C source/ps1 test               TEST build, headless: boot words, pad, stop path (tools/ps1/selftest.sh),
#                                         the P07 game kinds built and float-checked, then the host checks of `twin`
#   make -C source/ps1 twin               host only (seconds): the twin against the oracle on every input log
#                                         (tools/ps1/twin_suite.sh --build), the same with the P07 console's data set
#                                         (NODRAW=1 twin, D27) and the integer maths (twin/mathcheck.sh)
#   make -C source/ps1 GAME=1 [TEST=1]    P07: the game on its fiber, no world bench: build/ps1/game/ (gametest/:
#                                         + the oracle's input script and trace, docs/ps1/harness.md)
#   make -C source/ps1 GAME=1 [TEST=1] DEBUG_OVERLAY=1   P12e (plan D46): the same with Mania's debug overlay (FPS, RAM,
#                                         VRAM, SPU top-right; L2 + R2 hides it; a [PERF] TTY line a second):
#                                         build/ps1/gamedbg/ (gametestdbg/). A debug build: `make dist` refuses it
#   make -C source/ps1 clean [TEST=1|PERF=1|GAME=1] [DEBUG_OVERLAY=1]
#
# Every kind builds in its own directory, so a test build can never be mistaken for the release one. psyqo's
# makefile runs from that directory with VPATH pointing here (build.mk). Settings that change generated code go
# into build/ps1/<kind>/srbuild.h, rewritten only when its content changes.

KIND := release
ifeq ($(TEST),1)
KIND := test
endif
ifeq ($(PERF),1)
KIND := perf
endif
ifeq ($(TEST)$(PERF),11)
$(error TEST=1 and PERF=1 are separate builds)
endif
# P07: GAME=1 links the shared game code (its main() on a fiber) instead of the P05 world bench
ifeq ($(GAME),1)
KIND := game
ifeq ($(TEST),1)
KIND := gametest
endif
ifeq ($(PERF),1)
$(error GAME=1 PERF=1: not yet (P07 WP6))
endif
endif
# P12e (plan D46, docs/ps1/debug-overlay.md): the debug overlay, game kinds only, in their own build directories
ifeq ($(DEBUG_OVERLAY),1)
ifneq ($(GAME),1)
$(error DEBUG_OVERLAY=1 is a game kind's switch: GAME=1 [TEST=1] DEBUG_OVERLAY=1)
endif
KIND := $(KIND)dbg
endif

ROOT := $(abspath $(CURDIR)/../..)
OUT := $(ROOT)/build/ps1/$(KIND)

.PHONY: all disc dist test twin clean

all:
	@mkdir -p $(OUT)/platform $(OUT)/render $(OUT)/game $(OUT)/libc $(OUT)/game_src $(OUT)/audio $(OUT)/ui $(OUT)/save
	@$(MAKE) --no-print-directory -C $(OUT) -f $(ROOT)/source/ps1/build.mk ROOT=$(ROOT) KIND=$(KIND)
ifeq ($(GAME),1)
	@python3 -I $(ROOT)/tools/ps1/ovlgraph.py $(OUT) --check | tail -1 | tee /dev/stderr | grep -q PASS  # P11 WP4: jumps into the overlay only from the stubs
endif

disc:
	@$(ROOT)/tools/ps1/mkdisc.sh $(KIND)

# The release image only: refuses an EXE that carries a test, measurement or debug-overlay symbol.
dist:
	@$(ROOT)/tools/ps1/mkdisc.sh release
	@if mipsel-none-elf-nm $(ROOT)/build/ps1/release/sonicr.elf | grep -q -e g_srTestBuild -e g_srPerfBuild -e vramBuf -e g_srDbgVisible; then \
		echo "dist: build/ps1/release/sonicr.ps-exe is a TEST, PERF or DEBUG_OVERLAY build"; exit 1; fi
	@mkdir -p $(ROOT)/build/ps1/dist
	@cp $(ROOT)/build/ps1/release/game.bin $(ROOT)/build/ps1/release/game.cue $(ROOT)/build/ps1/dist/
	@echo "dist: build/ps1/dist/game.bin sha256 $$(shasum -a 256 $(ROOT)/build/ps1/dist/game.bin | cut -c1-16)"

test:
	@$(ROOT)/tools/ps1/selftest.sh
	@$(MAKE) --no-print-directory GAME=1 -j8 >/dev/null
	@$(MAKE) --no-print-directory GAME=1 TEST=1 -j8 >/dev/null
	@$(ROOT)/tools/ps1/twin/floatcheck_console.sh game
	@$(ROOT)/tools/ps1/twin/floatcheck_console.sh gametest
	@$(MAKE) --no-print-directory twin

twin:
	@$(ROOT)/tools/ps1/twin_suite.sh --build
	@$(MAKE) --no-print-directory -C $(ROOT)/source/sdl PS1SIM=1 NODRAW=1 -j8 CC=/usr/bin/clang >/dev/null
	@echo "twin_suite.sh: NODRAW twin (P07 D27)"
	@TWIN_BIN=$(ROOT)/build/twin-nodraw/sonicr_twin $(ROOT)/tools/ps1/twin_suite.sh
	@$(ROOT)/tools/ps1/twin/mathcheck.sh 1
	@$(ROOT)/tools/ps1/twin/powcheck.sh

clean:
	rm -rf $(OUT)/platform $(OUT)/render $(OUT)/game $(OUT)/libc $(OUT)/game_src $(OUT)/*.o $(OUT)/*.dep $(OUT)/sonicr.elf $(OUT)/sonicr.ps-exe $(OUT)/sonicr.map \
	       $(OUT)/srbuild.h $(OUT)/test_crc.h $(OUT)/iso $(OUT)/game.bin $(OUT)/game.cue $(OUT)/disc.xml $(OUT)/mkpsxiso.log
