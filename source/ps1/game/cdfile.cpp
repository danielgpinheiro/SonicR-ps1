/*
 * The CD as a stdio device for the shared game code (P07 WP3); see cdfile.hh.
 */
#include "audio/sr_sound.h"
#include "game/cdfile.hh"

#include <stdint.h>

#include <psyqo/cdrom-device.hh>
#include <psyqo/xprintf.h>

#include "game/sr_console.h"
#include "platform/cdread.hh"
#include "platform/cdstat.h"
#include "srbuild.h"
#include "platform/arena.hh"
#include "platform/irq_guard.hh"
#include "pack_core.h"
#include "libc/include/sr_fdev.h"

extern psyqo::CDRomDevice *g_ps1CDRom; /* main.cpp */

volatile uint32_t g_srCd[6]; /* files in the table, directories, reads, sectors read, cache hits, retries */
#include <psyqo/gpu.hh>
extern psyqo::GPU *g_ps1GPU; /* main.cpp */
#if SR_TEST
/* P08 WP6 load study: the last 160 reads (a course load is about 110), {lba, sectors, live vertical blank at the issue, vertical blanks to done}
 * (tools/ps1 load report: the host names the files from the disc's directory) */
volatile uint32_t g_srCdLog[160][4], g_srCdLogCount;
#endif

namespace {

struct FileRec {
    uint32_t hash, lba, size;
};
constexpr uint32_t kSizeOnly = 0xffffffffu; /* a file the disc does not carry; reads give zeros (MUSIC.SZ) */

constexpr unsigned kMaxFiles = 640, kMaxDirs = 96, kPathBytes = 48;
FileRec s_files[kMaxFiles];
unsigned s_nfiles;

/* FNV-1a over the path as the game spells it, normalised: a leading "./" or "/" dropped, '\' as '/', upper case,
 * ISO9660's ";1" cut. */
uint32_t pathHash(const char *p, uint32_t h = 2166136261u)
{
    if (p[0] == '.' && (p[1] == '/' || p[1] == '\\')) p += 2;
    while (*p == '/' || *p == '\\') p++;
    for (; *p && *p != ';'; p++) {
        char c = *p == '\\' ? '/' : *p;
        if (c >= 'a' && c <= 'z') c -= 32;
        h = (h ^ (uint8_t)c) * 16777619u;
    }
    return h;
}

const FileRec *lookup(const char *path)
{
    const uint32_t h = pathHash(path);
    for (unsigned i = 0; i < s_nfiles; i++) {
        if (s_files[i].hash == h) return &s_files[i];
    }
    return nullptr;
}

/* The sector cache: the game reads its files a word at a time (ReadDword), so reads go through 4 sectors. */
constexpr unsigned kCacheSectors = 4;
uint8_t s_cache[kCacheSectors * 2048] __attribute__((aligned(4)));
uint32_t s_cacheLba = 0, s_cacheCount = 0;

/* One CD read from the game's fiber: issued here, completed by the frame loop's callbacks; the fiber waits in
 * sr_consoleFileWait (the scene resumes it as soon as callbacks have run). */
void readSectors(uint32_t lba, uint32_t count, void *dst)
{
#if SR_TEST
    const uint32_t t0 = g_ps1GPU->getLiveFrameCount();
#endif
    sr_cdaBeforeRead(lba); /* P10: the drive cannot play music and read (audio/cdda.cpp) */
    /* WP-HW1 (plan D69, docs/ports/rsdk-common/40): every wait has a bound. The seek, a speed change and the sectors
     * at no worse than 50 a second, then 3 s more; past it the run is aborted (a Pause), and if even that brings no
     * answer the game stops with the counters on screen instead of freezing. */
    const uint32_t bound = 180 + count * 6 / 5;
    for (int attempt = 0;; attempt++) {
        volatile bool done = false, ok = false;
        g_ps1CdGameRead = 1; /* platform/irq_guard.cpp: a stray INT2 before the read's Pause is dropped */
        sr_cdReadSectors(lba, count, dst, [&done, &ok](bool success) {
            g_ps1CdGameRead = 0;
            ok = success;
            done = true;
        });
        uint32_t since = g_ps1GPU->getLiveFrameCount();
        bool aborted = false;
        while (!done) {
            sr_consoleFileWait();
            if (g_ps1GPU->getLiveFrameCount() - since <= (aborted ? 180u : bound)) continue;
            if (aborted) sr_consoleStop("CD: the drive does not answer");
            aborted = true;
            since = g_ps1GPU->getLiveFrameCount();
            sr_cdReadAbort();
        }
        g_srCd[2]++;
        g_srCd[3] += count;
#if SR_TEST
        if (ok) {
            volatile uint32_t *e = g_srCdLog[g_srCdLogCount % 160];
            e[0] = lba, e[1] = count, e[2] = t0, e[3] = g_ps1GPU->getLiveFrameCount() - t0;
            g_srCdLogCount = g_srCdLogCount + 1;
        }
#endif
        if (ok) {
            sr_cdaAfterRead();
            return;
        }
        g_srCd[5]++;
        if (attempt >= 5) sr_consoleStop("CD read failed");
    }
}

void *cdOpen(const char *path, int write, long *size)
{
    if (write) return nullptr; /* the disc is read only; saves are P14 */
    const FileRec *r = lookup(path);
    if (!r) return nullptr;
    *size = (long)r->size;
    return (void *)r;
}

long cdRead(void *h, long pos, void *buf, long n)
{
    const FileRec *r = (const FileRec *)h;
    uint8_t *dst = (uint8_t *)buf;
    if (r->lba == kSizeOnly) {
        __builtin_memset(dst, 0, (size_t)n);
        return n;
    }
    long done = 0;
    while (done < n) {
        const uint32_t at = (uint32_t)(pos + done);
        const uint32_t sector = r->lba + at / 2048, off = at % 2048;
        const uint32_t fileSectors = (r->size + 2047) / 2048;
        /* whole aligned sectors straight into the destination (the course pack: 544 KiB). The DMA needs a word-aligned
         * address: a destination 1-3 bytes past one (P11 WP7: the front end's pages, rows at 2-byte offsets) is read
         * that much lower, the data slid up and the bytes before it put back */
        if (off == 0 && n - done >= 2048 && (((uintptr_t)(dst + done) & 3) == 0 || done >= 3)) {
            const uint32_t count = (uint32_t)((n - done) / 2048);
            uint8_t *const to = dst + done;
            const uint32_t k = (uint32_t)((uintptr_t)to & 3); /* the k bytes below are this request's own (done >= 3) */
            if (k == 0) {
                readSectors(sector, count, to);
            } else {
                uint8_t keep[3];
                uint8_t *const low = to - k;
                for (uint32_t i = 0; i < k; i++) keep[i] = low[i];
                readSectors(sector, count, low);
                __builtin_memmove(to, low, count * 2048);
                for (uint32_t i = 0; i < k; i++) low[i] = keep[i];
            }
            done += (long)count * 2048;
            continue;
        }
        if (!(sector >= s_cacheLba && sector < s_cacheLba + s_cacheCount)) {
            uint32_t count = kCacheSectors;
            const uint32_t left = r->lba + fileSectors - sector;
            if (count > left) count = left;
            s_cacheCount = 0;
            readSectors(sector, count, s_cache);
            s_cacheLba = sector;
            s_cacheCount = count;
        } else {
            g_srCd[4]++;
        }
        const uint32_t from = (sector - s_cacheLba) * 2048 + off;
        uint32_t take = s_cacheCount * 2048 - from;
        if ((long)take > n - done) take = (uint32_t)(n - done);
        __builtin_memcpy(dst + done, s_cache + from, take);
        done += take;
    }
    return done;
}

const sr_fdev kCdDevice = {cdOpen, cdRead, nullptr, nullptr};

struct Dir {
    psyqo::ISO9660Parser::DirEntry entry;
    char path[kPathBytes];
};
/* boot only: the walk's queue, on top of the course arena (no course is loaded yet), given back after the walk
 * (P08 WP7: -8 KiB) */
Dir *s_dirs;

}  // namespace

psyqo::Coroutine<bool> sr::cdFilesScan(psyqo::ISO9660Parser &iso)
{
    unsigned head = 0, tail = 0;
    s_nfiles = 0;
    Arena &arena = g_arena[kArCourse];
    uint8_t *const mark = arena.mark();
    s_dirs = reinterpret_cast<Dir *>(arena.allocOrStop(kMaxDirs * sizeof(Dir), "disc: directory queue"));
    if (!co_await iso.getDirentry("", &s_dirs[0].entry)) {
        arena.release(mark);
        co_return false;
    }
    s_dirs[0].path[0] = 0;
    tail = 1;
    bool ok = true;
    /* P11 WP7: the disc's file table (tools/ps1/filetable.py), one read near the root instead of the walk's 59
     * directories across the disc (about 10 s of seeks on DuckStation); a missing or stale table falls back to the walk */
    {
        psyqo::ISO9660Parser::DirEntry t;
        if (co_await iso.getDirentry("FILES.TBL;1", &t) && t.type == psyqo::ISO9660Parser::DirEntry::FILE &&
            t.size >= 16 && t.size <= 16384 /* filetable.py SIZE */) {
            const uint32_t n = (t.size + 2047) / 2048;
            uint32_t *const w = reinterpret_cast<uint32_t *>(arena.alloc(n * 2048, 4)); /* released with the queue */
            bool good = false;
            /* WP-HW1 (plan D69): psyqo's read does not check its sectors; a failed table is read again before the
             * slow directory walk */
            for (int attempt = 0; w && !good && attempt < 3; attempt++) {
                if (attempt) g_srCdStat[SRCD_PACKRETRY] = g_srCdStat[SRCD_PACKRETRY] + 1;
                if (!co_await g_ps1CDRom->readSectorsForCoroutine(t.LBA, n, w)) continue;
                const uint32_t files = w[1];
                good = w[0] == 0x54465253u /* "SRFT" */ && files <= kMaxFiles && 16 + 12 * files <= t.size &&
                       sr_crc32(reinterpret_cast<const uint8_t *>(w + 4), 12 * files, 0) == w[3];
            }
            if (good) {
                const uint32_t files = w[1];
                const FileRec *rec = reinterpret_cast<const FileRec *>(w + 4);
                const uint32_t self = pathHash("FILES.TBL");
                bool selfOk = false;
                for (uint32_t i = 0; good && i < files; i++) selfOk |= rec[i].hash == self && rec[i].lba == t.LBA;
                if (good && selfOk) {
                    for (uint32_t i = 0; i < files; i++) s_files[i] = rec[i];
                    s_nfiles = files;
                    tail = w[2];
                    head = tail; /* no walk */
                    g_srCd[2]++;
                    g_srCd[3] += n;
                }
            }
        }
    }
    while (head < tail && ok) {
        Dir &d = s_dirs[head++];
        const char *prefix = d.path;
        ok = co_await iso.walkDirectory(d.entry, [&](eastl::string_view name, const psyqo::ISO9660Parser::DirEntry &e) {
            if (e.type != psyqo::ISO9660Parser::DirEntry::FILE && e.type != psyqo::ISO9660Parser::DirEntry::DIRECTORY)
                return false;
            /* "." and ".." (the raw 0 / 1 bytes, or the parser's dots) can come typed as directories */
            if (name.empty() || name[0] == 0 || name[0] == 1 || name[0] == '.') return false;
            char full[kPathBytes];
            unsigned n = 0;
            for (const char *p = prefix; *p && n < kPathBytes - 1; p++) full[n++] = *p;
            if (n && n < kPathBytes - 1) full[n++] = '/';
            for (char c : name) {
                if (c == ';' || n >= kPathBytes - 1) break;
                full[n++] = c;
            }
            full[n] = 0;
            if (e.type == psyqo::ISO9660Parser::DirEntry::DIRECTORY) {
                if (tail >= kMaxDirs) sr_consoleStop("disc: too many directories");
                s_dirs[tail].entry = e;
                __builtin_memcpy(s_dirs[tail].path, full, n + 1);
                tail++;
                return false;
            }
            const uint32_t h = pathHash(full);
            for (unsigned i = 0; i < s_nfiles; i++) {
                if (s_files[i].hash == h) {
                    static char msg[96];
                    snprintf(msg, sizeof(msg), "disc: %s: hash of file %u (LBA %u / %u)", full, i,
                             (unsigned)s_files[i].lba, (unsigned)e.LBA);
                    sr_consoleStop(msg);
                }
            }
            if (s_nfiles >= kMaxFiles) sr_consoleStop("disc: too many files");
            s_files[s_nfiles++] = {h, e.LBA, e.size};
            return false;
        });
    }
    /* MUSIC.SZ (tools/ps1/game_disc.py --sizes): size-only entries for the music tracks the disc does not carry */
    const FileRec *sz = ok ? lookup("MUSIC.SZ") : nullptr;
    if (sz && sz->size < sizeof(s_cache)) {
        ok = co_await g_ps1CDRom->readSectorsForCoroutine(sz->lba, (sz->size + 2047) / 2048, s_cache);
        s_cacheCount = 0;
        const char *p = (const char *)s_cache, *end = p + sz->size;
        while (ok && p < end) {
            char name[kPathBytes];
            unsigned n = 0;
            while (p < end && *p != ' ' && n < kPathBytes - 1) name[n++] = *p++;
            name[n] = 0;
            uint32_t bytes = 0;
            while (p < end && *p == ' ') p++;
            while (p < end && *p >= '0' && *p <= '9') bytes = bytes * 10 + (uint32_t)(*p++ - '0');
            while (p < end && (*p == '\n' || *p == '\r')) p++;
            if (!n) break;
            if (s_nfiles >= kMaxFiles) sr_consoleStop("disc: too many files");
            if (!lookup(name)) s_files[s_nfiles++] = {pathHash(name), kSizeOnly, bytes};
        }
    }
    g_srCd[0] = s_nfiles;
    g_srCd[1] = tail;
    if (ok) sr_stdioAddDevice(&kCdDevice);
    arena.release(mark); /* the queue's room goes back to the course arena */
    s_dirs = nullptr;
    co_return ok;
}

extern "C" void sr_cdInvalidate(void) { s_cacheCount = 0; }

