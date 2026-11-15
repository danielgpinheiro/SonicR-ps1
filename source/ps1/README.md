# source/ps1 — the PlayStation program

psyqo (C++20) program of the port. Since P03: the skeleton — boot tests, the 30 Hz demo scene, the platform layer
(`platform/`: main stack in `.bss`, lost-IRQ guard, pad, arenas, frame counters, ordering-table clear, VRAM
readback for tests). The native renderer and the shared game code of `source/sdl/src` (behind `SONICR_PS1`) come
in P05 and P06.

Build and run: `docs/ps1/harness.md`. `make -C source/ps1 [TEST=1|PERF=1] [disc|dist|test|clean]`; outputs in
`build/ps1/<release|test|perf>/`.

Files from other ports of this workspace, adapted: `platform/stack.*`, `platform/pad.*` (RSDKv4-ps1),
`platform/irq_guard.*`, `platform/vramread.*`, `platform/ot.hh` (NFSU1-ps1). `platform/pad.cpp` derives from
nugget's `psyqo/src/advancedpad.cpp` (MIT, PCSX-Redux authors; notice kept in the file).
