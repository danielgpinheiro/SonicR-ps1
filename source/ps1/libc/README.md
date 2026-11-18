# The console's C library (P07)

The shared game code (`source/sdl/src`) and the oracle layer (`source/sdl/oracle`) are desktop C: they include
`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`, `<getopt.h>`, `<unistd.h>`, `<assert.h>`. On the console
they are compiled with `-I source/ps1/libc/include` (only them: psyqo and the port's C++ keep nugget's headers,
`source/ps1/build.mk` `GAME_INCS`) and linked with these files:

| File | What |
|---|---|
| `sr_stdio.c` | `FILE` over *devices* (`sr_stdioAddDevice`: open / read / write / close; up to 4 devices, 8 open files): the CD device (P07 WP3) and, in gametest, the run and input-script files. Console streams (`stdout`, `stderr`) go to `sr_stdioSetConsole`'s callback. printf family on nugget's `vxprintf` / `vsnprintf`; `sscanf` / `vsscanf` with the conversions the code uses; `fscanf` reads one line per call (its only user, the oracle's path file, has one record per line). `remove`, `rename` fail |
| `sr_stdlib.c` | heap = nugget's allocator (`libc_malloc` / `libc_realloc` / `libc_free`); `strtol` family, `qsort` (insertion sort: short lists only), `getenv` over `sr_setEnv`'s table, `atexit` / `exit` / `abort` ending in `sr_setExitHandler`'s handler (never returns), the string functions (`mem*` are nugget's), `getopt_long` (long options only, as main.c uses), `chdir` (no-op) |
| `sr_math.c` | `sqrt`, `sqrtf`, `cos`, `powf` in soft float, for the four untraced sites of `docs/ps1/float-sites.md`'s allowed list. `powf(x, 1.5f)` feeds the mixer stand-in's gains, which reach the sound log: `tools/ps1/twin/powcheck.sh` proves those gains equal the host's on every input |

The logic itself has no float (`docs/ps1/float-sites.md`); `tools/ps1/twin/floatcheck_console.sh` checks the console
objects against `tools/ps1/twin/float_allow.txt`.
