/* Host oracle core: run file, virtual clock, frame counter, input script,
 * picture dump, logs, stop conditions. Built only with `make ORACLE=1`. */
#include "oracle.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CLOCK_GUARD 20000000L   /* clock reads without a sleep before giving up */

static OracleCfg s_cfg;
static int s_cfgRead;
static FILE *s_log, *s_soundLog, *s_record;
static uint32_t s_nowMs;
static long s_frame;
static long s_clockReads;

/* Input script, expanded: 4 pad words per frame. Past the end: no buttons. */
static unsigned short (*s_script)[4];
static long s_scriptFrames;

static void record_frame(int last);

static FILE *out_open(const char *name, const char *mode)
{
    char path[2100];
    if (name[0] == '/') snprintf(path, sizeof(path), "%s", name);
    else snprintf(path, sizeof(path), "%s/%s", s_cfg.out, name);
    FILE *f = fopen(path, mode);
    if (!f) {
        fprintf(stderr, "oracle: cannot open %s\n", path);
        exit(2);
    }
    return f;
}

static void copy_str(char *dst, size_t n, const char *src)
{
#ifdef SONICR_PS1_CONSOLE
    if ((size_t)snprintf(dst, n, "%s", src) >= n) {
        fprintf(stderr, "oracle: run file value longer than %u bytes: %s\n", (unsigned)n - 1, src);
        exit(2);
    }
#else
    snprintf(dst, n, "%s", src);
#endif
}

#ifdef SONICR_PS1_CONSOLE
/* The console's gametest (P07 WP4): 2 MiB has no room for the script expanded per frame (course 5: 82 KiB, twice
 * that while realloc grows it), so it keeps the script's lines as runs, which the recorded logs write in frame
 * order without overlaps (checked here), and oracle_pads walks them forward. P08: 8 bytes a run (was 16; course 5's
 * 1,361 runs: 10.6 KiB less heap): the frames since the previous run's end and the run's length (16 bits; a longer
 * one is split, a longer gap gets a run of no buttons), pad 1, and pads 2-4 as an index into a table of their
 * distinct triples. Same pad words on every frame; the oracle and the twin never compile this. */
struct ScriptRun { unsigned short gap, count, w0, rest; };
static struct ScriptRun *s_runs;
static long s_nruns, s_runAt, s_runStart, s_runEnd;
static unsigned short s_rest[64][3];
static int s_nrest;

static int rest_index(const unsigned int w[4])
{
    for (int i = 0; i < s_nrest; i++)
        if (s_rest[i][0] == w[1] && s_rest[i][1] == w[2] && s_rest[i][2] == w[3]) return i;
    if (s_nrest == 64) {
        fprintf(stderr, "oracle: input script: more than 64 distinct pad 2-4 words\n");
        exit(2);
    }
    s_rest[s_nrest][0] = (unsigned short)w[1], s_rest[s_nrest][1] = (unsigned short)w[2];
    s_rest[s_nrest][2] = (unsigned short)w[3];
    return s_nrest++;
}

/* pass 0 counts the runs, pass 1 stores them */
static long script_pass(FILE *f, int store)
{
    char line[256];
    long n = 0, prevEnd = 0;
    while (fgets(line, sizeof(line), f)) {
        long start, count;
        unsigned int w[4] = {0, 0, 0, 0};
        if (line[0] == '#' || line[0] == '\n') continue;
        int k = sscanf(line, "%ld %ld %x %x %x %x", &start, &count, &w[0], &w[1], &w[2], &w[3]);
        if (k < 3 || start < 0 || count < 1 || start < prevEnd) {
            fprintf(stderr, "oracle: bad input script line (the console needs runs in order): %s", line);
            exit(2);
        }
        const long end = start + count;
        long gap = start - prevEnd;
        while (gap > 0xffff) { /* a run of no buttons over most of the gap */
            if (store) s_runs[n] = (struct ScriptRun){0, 0xffff, 0, (unsigned short)rest_index((unsigned int[4]){0})};
            n++, gap -= 0xffff;
        }
        const int ri = store ? rest_index(w) : 0;
        while (count > 0) {
            const long c = count > 0xffff ? 0xffff : count;
            if (store) s_runs[n] = (struct ScriptRun){(unsigned short)gap, (unsigned short)c, (unsigned short)w[0],
                                                      (unsigned short)ri};
            n++, gap = 0, count -= c;
        }
        prevEnd = end;
        if (end > s_scriptFrames) s_scriptFrames = end;
    }
    return n;
}

static void load_script(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "oracle: cannot open input script %s\n", path);
        exit(2);
    }
    const long n = script_pass(f, 0);
    s_runs = malloc((size_t)(n ? n : 1) * sizeof(*s_runs));
    if (!s_runs) exit(2);
    fseek(f, 0, SEEK_SET);
    s_nruns = script_pass(f, 1);
    fclose(f);
    s_runAt = 0, s_runStart = s_nruns ? s_runs[0].gap : 0, s_runEnd = s_runStart + (s_nruns ? s_runs[0].count : 0);
}
#else
static void load_script(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "oracle: cannot open input script %s\n", path);
        exit(2);
    }
    char line[256];
    long cap = 0;
    while (fgets(line, sizeof(line), f)) {
        long start, count;
        unsigned int w[4] = {0, 0, 0, 0};
        if (line[0] == '#' || line[0] == '\n') continue;
        int n = sscanf(line, "%ld %ld %x %x %x %x", &start, &count, &w[0], &w[1], &w[2], &w[3]);
        if (n < 3 || start < 0 || count < 1) {
            fprintf(stderr, "oracle: bad input script line: %s", line);
            exit(2);
        }
        long end = start + count;
        if (end > cap) {
            long ncap = end + 4096;
            s_script = realloc(s_script, (size_t)ncap * sizeof(*s_script));
            if (!s_script) exit(2);
            memset(s_script + cap, 0, (size_t)(ncap - cap) * sizeof(*s_script));
            cap = ncap;
        }
        for (long i = start; i < end; i++)
            for (int k = 0; k < 4; k++) s_script[i][k] = (unsigned short)w[k];
        if (end > s_scriptFrames) s_scriptFrames = end;
    }
    fclose(f);
}
#endif

const OracleCfg *oracle_cfg(void)
{
    if (s_cfgRead) return &s_cfg;
    s_cfgRead = 1;
    s_cfg.seed = -1;
    s_cfg.course = s_cfg.character = s_cfg.mode = s_cfg.weather = s_cfg.tod = -1;
    s_cfg.laps = s_cfg.players = s_cfg.demo = -1;
    copy_str(s_cfg.out, sizeof(s_cfg.out), ".");
    const char *run = getenv("SR_ORACLE_RUN");
    if (!run) {
        fprintf(stderr, "oracle: SR_ORACLE_RUN is not set (use tools/ps1/oracle.sh)\n");
        exit(2);
    }
    FILE *f = fopen(run, "r");
    if (!f) {
        fprintf(stderr, "oracle: cannot open run file %s\n", run);
        exit(2);
    }
    char line[2200];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (line[0] == '#' || line[0] == 0 || !eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (!strcmp(k, "game")) copy_str(s_cfg.game, sizeof(s_cfg.game), v);
        else if (!strcmp(k, "out")) copy_str(s_cfg.out, sizeof(s_cfg.out), v);
        else if (!strcmp(k, "input")) copy_str(s_cfg.input, sizeof(s_cfg.input), v);
        else if (!strcmp(k, "record")) copy_str(s_cfg.record, sizeof(s_cfg.record), v);
        else if (!strcmp(k, "trace")) copy_str(s_cfg.trace, sizeof(s_cfg.trace), v);
        else if (!strcmp(k, "poses")) copy_str(s_cfg.poses, sizeof(s_cfg.poses), v);
        else if (!strcmp(k, "dump")) copy_str(s_cfg.dump, sizeof(s_cfg.dump), v);
        else if (!strcmp(k, "frames")) s_cfg.frames = atol(v);
        else if (!strcmp(k, "ticks")) s_cfg.ticks = atol(v);
        else if (!strcmp(k, "seed")) s_cfg.seed = atol(v);
        else if (!strcmp(k, "census")) copy_str(s_cfg.census, sizeof(s_cfg.census), v);
        else if (!strcmp(k, "far_pct")) s_cfg.far_pct = atoi(v);
        else if (!strcmp(k, "race")) s_cfg.race = atoi(v);
        else if (!strcmp(k, "course")) s_cfg.course = atoi(v);
        else if (!strcmp(k, "character")) s_cfg.character = atoi(v);
        else if (!strcmp(k, "mode")) s_cfg.mode = atoi(v);
        else if (!strcmp(k, "weather")) s_cfg.weather = atoi(v);
        else if (!strcmp(k, "tod")) s_cfg.tod = atoi(v);
        else if (!strcmp(k, "laps")) s_cfg.laps = atoi(v);
        else if (!strcmp(k, "players")) s_cfg.players = atoi(v);
        else if (!strcmp(k, "autopilot")) s_cfg.autopilot = atoi(v);
        else if (!strcmp(k, "ghostslots")) s_cfg.ghostslots = !!atoi(v);
        else if (!strcmp(k, "demo")) s_cfg.demo = atoi(v);
        else if (!strcmp(k, "path")) copy_str(s_cfg.path, sizeof(s_cfg.path), v);
        else if (!strcmp(k, "lookahead")) s_cfg.lookahead = atoi(v);
        else if (!strcmp(k, "deadband")) s_cfg.deadband = atoi(v);
        else if (!strcmp(k, "stop_at_finish")) s_cfg.stop_at_finish = atoi(v);
        else if (!strcmp(k, "warp")) {
            for (char *e = (char *)v; *e && s_cfg.nwarp < 8;) {
                s_cfg.warpTick[s_cfg.nwarp] = strtol(e, &e, 10);
                if (*e != ':') { fprintf(stderr, "oracle: warp= wants TICK:OBJ[,TICK:OBJ...]\n"); exit(2); }
                if (e[1] == '@') s_cfg.warpObj[s_cfg.nwarp++] = -1 - (int)strtol(e + 2, &e, 10); /* T:@R = racer R */
                else s_cfg.warpObj[s_cfg.nwarp++] = (int)strtol(e + 1, &e, 0);
                if (*e == ',') e++;
            }
        }
#ifndef SONICR_PS1_CONSOLE
        else if (!strcmp(k, "targets")) copy_str(s_cfg.targets, sizeof(s_cfg.targets), v);
        else if (!strcmp(k, "detour")) s_cfg.detour = atoi(v);
        else if (!strcmp(k, "tjump")) s_cfg.tjump = atoi(v);
        else if (!strcmp(k, "reach")) s_cfg.reach = atoi(v);
        else if (!strcmp(k, "balloons")) s_cfg.balloons = atoi(v);
        else if (!strcmp(k, "chase")) s_cfg.chase = atoi(v);
        else if (!strcmp(k, "jump")) copy_str(s_cfg.jump, sizeof(s_cfg.jump), v);
        else if (!strcmp(k, "autopilot_from")) s_cfg.from = atol(v);
        else if (!strcmp(k, "approach")) s_cfg.approach = atoi(v) + 1;
        else if (!strcmp(k, "autopilot2")) s_cfg.autopilot2 = atoi(v);
        else if (!strcmp(k, "path2")) copy_str(s_cfg.path2, sizeof(s_cfg.path2), v);
#endif
        else {
            fprintf(stderr, "oracle: unknown run-file key '%s'\n", k);
            exit(2);
        }
    }
    fclose(f);
    if (!s_cfg.game[0]) {
        fprintf(stderr, "oracle: the run file has no game= line\n");
        exit(2);
    }
    s_log = out_open("oracle.log", "w");
    s_soundLog = out_open("sound.log", "w");
    if (s_cfg.input[0]) load_script(s_cfg.input);
    if (s_cfg.record[0]) s_record = out_open(s_cfg.record, "w");
    oracle_log("oracle: game=%s frames=%ld ticks=%ld script=%ld frames\n",
               s_cfg.game, s_cfg.frames, s_cfg.ticks, s_scriptFrames);
    return &s_cfg;
}

void oracle_log(const char *fmt, ...)
{
    oracle_cfg();
    va_list ap;
    va_start(ap, fmt);
    vfprintf(s_log, fmt, ap);
    va_end(ap);
}

void oracle_sound_log(const char *fmt, ...)
{
    oracle_cfg();
    va_list ap;
    fprintf(s_soundLog, "%ld ", s_frame);
    va_start(ap, fmt);
    vfprintf(s_soundLog, fmt, ap);
    va_end(ap);
}

#ifdef SONICR_TWIN
void twin_report_peaks(void); /* twin/peaks_twin.c */
void twin_report_imath(void); /* twin/imath_twin.c */
#endif

void oracle_exit(int status, const char *why)
{
#ifdef SONICR_TWIN
    static int reported;
    if (!reported) { /* a mismatch exits from inside a report-free path; report once */
        reported = 1;
        twin_report_peaks();
        twin_report_imath();
    }
#endif
    oracle_log("oracle: stop at frame %ld, clock %u ms: %s (exit %d)\n", s_frame, s_nowMs, why, status);
    static int closing;
    if (!closing) {
        closing = 1;
        oracle_trace_close();
        oracle_census_close();
    }
    if (s_record) {
        record_frame(1);
        fclose(s_record);
    }
    if (s_soundLog) fclose(s_soundLog);
#ifndef SONICR_PS1_CONSOLE
    { /* P13 WP2: the save block at the stop (unlocks, Grand Prix tables, times), compared with the twin's and the
       * console's (tools/ps1/twin_suite.sh, ps1_trace.sh) */
        extern int g_saveBlock[554];
        FILE *sv = s_cfg.out[0] ? out_open("save.bin", "wb") : NULL;
        if (sv) fwrite(g_saveBlock, sizeof g_saveBlock, 1, sv), fclose(sv);
    }
#endif
    if (s_log) fclose(s_log);
    /* _Exit: the game's atexit handler (settings save) is part of a normal
     * quit, not of a reference run that stops at a chosen frame. */
    fflush(NULL);
    _Exit(status);
}

uint32_t oracle_now_ms(void)
{
    if (++s_clockReads > CLOCK_GUARD) {
        oracle_exit(3, "a loop reads the clock without ever waiting");
    }
    return s_nowMs;
}

uint32_t oracle_clock_peek(void)
{
    return s_nowMs;
}

void oracle_sleep_ms(int ms)
{
    if (ms > 0) s_nowMs += (uint32_t)ms;
    s_clockReads = 0;
}

long oracle_frame(void)
{
    return s_frame;
}

/* The pad words of a frame are fixed when first asked for: the game polls
 * several times per frame and every poll must see the same thing. */
static unsigned short s_pad[4];
static long s_padFrame = -1;

void oracle_pads(unsigned short pad[4])
{
    oracle_cfg();
    if (s_padFrame != s_frame) {
        s_padFrame = s_frame;
#ifdef SONICR_PS1_CONSOLE
        while (s_runAt < s_nruns && s_runEnd <= s_frame) {
            if (++s_runAt < s_nruns) s_runStart = s_runEnd + s_runs[s_runAt].gap, s_runEnd = s_runStart + s_runs[s_runAt].count;
        }
        const int on = s_runAt < s_nruns && s_runStart <= s_frame;
        const struct ScriptRun *r = &s_runs[on ? s_runAt : 0];
        s_pad[0] = on ? r->w0 : 0;
        for (int k = 1; k < 4; k++) s_pad[k] = on ? s_rest[r->rest][k - 1] : 0;
#else
        for (int k = 0; k < 4; k++) s_pad[k] = s_frame < s_scriptFrames ? s_script[s_frame][k] : 0;
#endif
#ifndef SONICR_PS1_CONSOLE
        if (s_cfg.autopilot && s_cfg.path[0]) s_pad[0] |= oracle_bot_pad_for(0);
        if (s_cfg.autopilot2 && s_cfg.path2[0]) s_pad[1] |= oracle_bot_pad_for(1);
#endif
    }
    memcpy(pad, s_pad, sizeof(s_pad));
}

/* record=: the pad words of the run as an input script (run-length lines). */
static void record_frame(int last)
{
    static unsigned short cur[4];
    static long start = -1, count;
    if (!s_record) return;
    unsigned short now[4];
    oracle_pads(now);
    if (start >= 0 && !last && memcmp(now, cur, sizeof(cur)) == 0) {
        count++;
        return;
    }
    if (start >= 0 && (cur[0] | cur[1] | cur[2] | cur[3]))
        fprintf(s_record, "%ld %ld %04x %04x %04x %04x\n", start, count, cur[0], cur[1], cur[2], cur[3]);
    memcpy(cur, now, sizeof(cur));
    start = s_frame;
    count = 1;
}

static int dump_wanted(long frame)
{
    const char *p = s_cfg.dump;
    while (*p) {
        char *end;
        long v = strtol(p, &end, 10);
        if (end == p) break;
        if (v == frame) return 1;
        p = *end ? end + 1 : end;
    }
    return 0;
}

void oracle_frame_end(const uint32_t *fb, int w, int h)
{
    oracle_cfg();
    if (fb && s_cfg.dump[0] && dump_wanted(s_frame)) {
        char path[1200];
        snprintf(path, sizeof(path), "%s/frame%06ld.png", s_cfg.out, s_frame);
        if (!oracle_png_write(path, fb, w, h)) oracle_log("oracle: cannot write %s\n", path);
    }
    record_frame(0);
    oracle_census_frame_end();
    oracle_trace_flush();
    oracle_menu_watch();
    s_frame++;
    if (s_cfg.frames > 0 && s_frame >= s_cfg.frames) oracle_exit(0, "frame limit");
}
