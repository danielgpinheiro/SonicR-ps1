/* Arenas: see arena.hh. */
#include "platform/arena.hh"

volatile uint32_t g_srArena[sr::kArCount][sr::kAsCount];
const char *volatile g_srStopMessage = nullptr;

namespace sr {

namespace {
alignas(8) uint8_t s_poolResident[kArenaBytes[kArResident]];
alignas(8) uint8_t s_poolScreen[kArenaBytes[kArScreen]];
}  // namespace

/* P11 WP4: the course arena is a fixed region below the top of RAM (front.ld), not .bss: the front end's overlay is
 * linked inside it */
extern "C" uint8_t __sr_arena_course[], __sr_arena_course_bytes[];

Arena g_arena[kArCount];

void arenaInit() {
    g_arena[kArResident].setup(kArResident, s_poolResident, sizeof(s_poolResident));
    static_assert(kArenaBytes[kArCourse] == 544u * 1024u, "front.ld's __sr_arena_course_bytes");
    g_arena[kArCourse].setup(kArCourse, __sr_arena_course, kArenaBytes[kArCourse]);
    g_arena[kArScreen].setup(kArScreen, s_poolScreen, sizeof(s_poolScreen));
}

void Arena::setup(ArenaKind kind, uint8_t *base, uint32_t bytes) {
    m_kind = kind;
    m_base = m_low = base;
    m_end = base + bytes;
    for (unsigned k = 0; k < kAsCount; k++) g_srArena[kind][k] = 0;
    g_srArena[kind][kAsBytes] = bytes;
}

void Arena::reset() {
    m_low = m_base;
    note();
}

void Arena::note() {
    const uint32_t used = (uint32_t)(m_low - m_base);
    g_srArena[m_kind][kAsUsed] = used;
    if (used > g_srArena[m_kind][kAsMost]) g_srArena[m_kind][kAsMost] = used;
}

uint8_t *Arena::alloc(uint32_t bytes, uint32_t align) {
    const uintptr_t at = ((uintptr_t)m_low + align - 1) & ~(uintptr_t)(align - 1);
    if (!m_base || at > (uintptr_t)m_end || bytes > (uintptr_t)m_end - at) {
        g_srArena[m_kind][kAsFailed] = g_srArena[m_kind][kAsFailed] + 1;
        return nullptr;
    }
    m_low = (uint8_t *)(at + bytes);
    note();
    return (uint8_t *)at;
}

uint8_t *Arena::allocOrStop(uint32_t bytes, const char *what, uint32_t align) {
    uint8_t *p = alloc(bytes, align);
    if (!p) stop(what);
    return p;
}

}  // namespace sr
