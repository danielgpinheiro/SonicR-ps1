/*
 * Arenas (plan D6): one fixed range of RAM per lifetime, bump allocated, with a high-water mark. Nothing is freed
 * singly: the owner of a lifetime resets its arena.
 *
 *   resident  boot to power-off (shared textures' tables, sound banks' tables, the game's static data moved here)
 *   course    one race: the course pack and the racers
 *   screen    one front-end screen (and the fiber's stack, P07)
 *
 * The pools are .bss arrays, so the linker map shows the whole memory plan and the psyqo heap (what is left above
 * .bss) can never overlap them. The sizes here are P03 placeholders: P06 sets them from the measured working set.
 * alloc() returns null and counts the failure; allocOrStop() stops the program on the error screen with a message.
 */
#pragma once

#include <stdint.h>

#include "memplan.h"
#include "srbuild.h"

namespace sr {

enum ArenaKind : unsigned { kArResident, kArCourse, kArScreen, kArCount };
enum ArenaStat : unsigned { kAsBytes, kAsUsed, kAsMost, kAsFailed, kAsCount };

/* P07 game kinds: the resident and screen pools have no user in the game code yet (its stores are its own arrays,
 * docs/ps1/memory-map.md); 16 KiB each until a phase gives them one, so the oracle layer of gametest fits at 2 MiB. */
constexpr uint32_t kArenaBytes[kArCount] = {SR_GAME ? 2u * 1024u : SR_ARENA_RESIDENT_BYTES, SR_ARENA_COURSE_BYTES,
                                            SR_GAME ? 2u * 1024u : SR_ARENA_SCREEN_BYTES};

class Arena {
  public:
    void setup(ArenaKind kind, uint8_t *base, uint32_t bytes);
    void reset();
    uint8_t *alloc(uint32_t bytes, uint32_t align = 4);
    uint8_t *allocOrStop(uint32_t bytes, const char *what, uint32_t align = 4);
    uint32_t room() const { return (uint32_t)(m_end - m_low); }
    /* a short-lived block on top: mark(), alloc, then release(mark) gives the room back (nothing allocated since) */
    uint8_t *mark() const { return m_low; }
    void release(uint8_t *mark) { m_low = mark; }

  private:
    void note();
    uint8_t *m_base = nullptr, *m_end = nullptr, *m_low = nullptr;
    ArenaKind m_kind = kArResident;
};

extern Arena g_arena[kArCount];
void arenaInit();

/* Stops the game on a red screen with the message, also on the TTY and in g_srStopMessage (main.cpp). */
[[noreturn]] void stop(const char *message);

}  // namespace sr

extern volatile uint32_t g_srArena[sr::kArCount][sr::kAsCount];
extern const char *volatile g_srStopMessage;
