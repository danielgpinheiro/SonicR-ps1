#include "save/card.hh"
#include "game/sr_console.h"
#include "srbuild.h"
#include <psyqo/memory-card-filesystem.hh>
#include <new>

namespace {
using FS = psyqo::MemoryCardFileSystem;
using Error = FS::Error;
using Port = FS::Port;
alignas(psyqo::MemoryCard) uint8_t rawCard[sizeof(psyqo::MemoryCard)];
alignas(FS) uint8_t rawFs[sizeof(FS)];
FS *fs;
Port slot;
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
    for (Port port : {Port::Port0, Port::Port1}) {
        Error e = waitCard([&](auto cb) { fs->getCardState(port, cb); });
#if SR_TEST
        g_srCardProbe[unsigned(port)] = 1 + unsigned(e);
#endif
        if (e == Error::NoCard) continue;
        slot = port;
        if (e != Error::OK) return;
#if SR_TEST
        if (sr_cardTimingRequested()) {
            static const FS::Icon icon =
#include "save/icon.inc"
            ;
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
        return;
    }
}
