#include "save/card.hh"
#include "game/sr_console.h"
#include "srbuild.h"
#include <psyqo/memory-card-filesystem.hh>
#include <new>
#include "libc/include/string.h"
#include "save/storage.h"
#include "pack_core.h"

extern "C" int LoadGameSettings();

namespace {
using FS = psyqo::MemoryCardFileSystem;
using Error = FS::Error;
using Port = FS::Port;
alignas(psyqo::MemoryCard) uint8_t rawCard[sizeof(psyqo::MemoryCard)];
alignas(FS) uint8_t rawFs[sizeof(FS)];
FS *fs;
Port slot;
constexpr char names[CardFiles][2][21] = {
    {"BAHBRW-00009SAVE", "BAHBRW-00009SAVE2"}, {"BAHBRW-00009OPT", "BAHBRW-00009OPT2"},
    {"BAHBRW-00009PAD", "BAHBRW-00009PAD2"}, {"BAHBRW-00009GHO", "BAHBRW-00009GHO2"}
};
constexpr const char *titles[] = {"Sonic R Save Data", "Sonic R Options", "Sonic R Pad Config", "Sonic R Ghosts"};
constexpr FS::Icon icon =
#include "save/icon.inc"
;
struct Header {
    char magic[4];
    uint16_t version, kind;
    uint32_t generation, length, crc;
};
static_assert(sizeof(Header) == 20);
bool present[CardFiles][2];
constexpr unsigned limit[] = {22178, 168, 1136, 20480};
template<class Start>
Error waitCard(Start start) {
    bool done = false;
    Error result;
    start([&](Error e) { result = e; done = true; });
    while (!done) sr_consoleFileWait();
    return result;
}
}

void sr::cardPrepare() {
    auto card = new (rawCard) psyqo::MemoryCard;
    card->prepare();
    fs = new (rawFs) FS(*card);
}

#if SR_TEST
// Read by the headless card test. Probe writes are enabled only by its disc run file.
extern "C" { volatile uint32_t g_srCardProbe[7]; }
extern "C" uint32_t sr_consoleLiveFrames();
extern "C" int sr_cardTimingRequested();
#endif
void sr::cardProbe() {
    sr_cardMode = CardAbsent;
    for (Port port : {Port::Port0, Port::Port1}) {
        Error e = waitCard([&](auto cb) { fs->getCardState(port, cb); });
#if SR_TEST
        g_srCardProbe[unsigned(port)] = 1 + unsigned(e);
#endif
        if (e == Error::NoCard) continue;
        slot = port;
        sr_cardMode = CardFull;
        if (e != Error::OK) break;
#if SR_TEST
        if (sr_cardTimingRequested()) {
            static uint8_t bytes[7936]; // complete first block minus title and icon frames
            constexpr char name[] = "BAHBRW-00009TEST";
            bool exists = false;
            e = waitCard([&](auto cb) { fs->fileExists(slot, name, &exists, cb); });
            if (exists || e != Error::OK) return;
            uint32_t start = sr_consoleLiveFrames();
            e = waitCard([&](auto cb) { fs->writeFile(slot, name, "Sonic R Timing", icon, bytes, sizeof(bytes), cb); });
            g_srCardProbe[2] = 1 + unsigned(e);
            g_srCardProbe[3] = sr_consoleLiveFrames() - start;
        }
#endif
        FS::FileEntry entries[15];
        uint32_t count = 0, free = 0;
        e = waitCard([&](auto cb) { fs->listFiles(slot, entries, 15, &count, cb); });
        if (e != Error::OK) break;
        e = waitCard([&](auto cb) { fs->getFreeBlockCount(slot, &free, cb); });
        if (e != Error::OK) break;
        for (unsigned i = 0; i < count && i < 15; ++i)
            for (int k = 0; k < CardFiles; ++k)
                for (int g = 0; g < 2; ++g)
                    if (!strcmp(entries[i].name, names[k][g])) present[k][g] = true;
        unsigned core = 0;
        for (int k = 0; k < CardGhost; ++k) core += !(present[k][0] || present[k][1]);
        bool existingCore = core < 3;
        if (existingCore || free >= core) {
            sr_cardMode = (present[CardGhost][0] || present[CardGhost][1] || free >= (existingCore ? 0 : core) + 3)
                ? CardNormal : CardRamGhosts;
        }
        break;
    }
    if (sr_cardMode == CardRamGhosts && (present[CardOptions][0] || present[CardOptions][1])) {
        ::LoadGameSettings();
    }
    if (sr_cardMode != CardNormal)
        sr_cardMessage(sr_cardMode == CardAbsent ? CardNoCard : sr_cardMode == CardFull ? CardNoSave : CardNoGhost, 1);
}

CardMode sr_cardMode = CardAbsent;

namespace {
struct Copy {
    Header h{};
    uint8_t *buf;
};
// Two verified candidates on read. On write, reuse both buffers once the
// generation is known: the outgoing bytes and their independent readback.
alignas(4) uint8_t wire[2][sizeof(Header) + limit[CardSlots]] __attribute__((section(".cardwork")));
uint32_t checksum(const Header &h, const void *data) {
    uint32_t crc = sr_crc32(reinterpret_cast<const uint8_t *>(&h), sizeof(Header) - 4, 0);
    return sr_crc32(static_cast<const uint8_t *>(data), h.length, crc);
}
Error fetch(CardFile k, int side, Copy &copy) {
    Header &h = copy.h;
    auto read = [&](void *dst, unsigned n) {
        uint32_t got = 0;
        Error e = waitCard([&](auto cb) { fs->readFile(slot, names[k][side], dst, n, &got, cb); });
        return e == Error::OK && got != n ? Error::BadData : e;
    };
    Error e = read(&h, sizeof(h));
    if (e != Error::OK) return e;
    if (memcmp(h.magic, "SRMC", 4) || h.kind != k || h.version != 1 || !h.generation ||
        !h.length || h.length > limit[k]) return Error::BadData;
    e = read(copy.buf, sizeof(h) + h.length);
    if (e != Error::OK) return e;
    if (memcmp(copy.buf, &h, sizeof(h)) || h.crc != checksum(h, copy.buf + sizeof(h))) return Error::BadData;
    return Error::OK;
}
void failed(Error e) {
    sr_cardMessage(e == Error::OutOfSpace ? CardSpace : e == Error::BadData ? CardDamaged : CardRemoved, 1);
}
// Return the newest verified generation. Before writing also check apparently
// absent names: a swapped card must never have an unrecognised file replaced.
int generations(CardFile k, Copy (&copies)[2], int &newest, bool writing) {
    newest = -1;
    bool damaged = false;
    for (int side = 0; side < 2; ++side) {
        if (!writing && !present[k][side]) continue;
        Error e = fetch(k, side, copies[side]);
        if (e == Error::FileNotFound) { present[k][side] = false; continue; }
        present[k][side] = true;
        if (e == Error::BadData && !writing) { damaged = true; continue; }
        if (e != Error::OK) { failed(e); return -1; }
        if (newest < 0 || copies[side].h.generation > copies[newest].h.generation) newest = side;
    }
    if (damaged && newest < 0) { failed(Error::BadData); return -1; }
    return 0;
}
}
int sr_cardRead(CardFile k, void *dst, unsigned capacity) {
    if (!present[k][0] && !present[k][1]) return 0;
    sr_cardMessage(CardLoading, 0);
    Copy copies[2] = {{{}, wire[0]}, {{}, wire[1]}};
    int newest;
    if (generations(k, copies, newest, false) < 0) return -1;
    sr_cardNotice = CardQuiet;
    if (newest < 0) return 0;
    const Copy &c = copies[newest];
    if (c.h.length > capacity) { failed(Error::BadData); return -1; }
    memcpy(dst, c.buf + sizeof(Header), c.h.length);
    return c.h.length;
}

int sr_cardStore(CardFile k, const void *data, unsigned size) {
    if (!size || size > limit[k]) return 0;
    sr_cardMessage(CardSaving, 0);
    Copy old[2] = {{{}, wire[0]}, {{}, wire[1]}};
    int newest;
    if (generations(k, old, newest, true) < 0) return 0;
    int target = newest < 0 ? 0 : 1 - newest;
    Header h = {{'S','R','M','C'}, 1, uint16_t(k), newest < 0 ? 1u : old[newest].h.generation + 1u, size, 0};
    h.crc = checksum(h, data);
    uint8_t *payload = wire[0];
    if (!h.generation) { failed(Error::OutOfSpace); return 0; }
    memcpy(payload, &h, sizeof(h));
    memcpy(payload + sizeof(h), data, size);
    Error e = waitCard([&](auto cb) {
        fs->writeFile(slot, names[k][target], titles[k], icon, payload, sizeof(h) + size, cb);
    });
    if (e != Error::OK) { failed(e); return 0; }
    present[k][target] = true;
    Copy verify{{}, wire[1]};
    e = fetch(k, target, verify);
    if (e != Error::OK || verify.h.length != size || memcmp(verify.buf, payload, sizeof(h) + size)) {
        failed(e == Error::OK ? Error::BadData : e);
        return 0;
    }
    if (newest >= 0) {
        e = waitCard([&](auto cb) { fs->deleteFile(slot, names[k][newest], cb); });
        if (e == Error::OK) present[k][newest] = false;
    }
    sr_cardNotice = CardQuiet;
    return 1;
}
