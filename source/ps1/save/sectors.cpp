// Keep psyqo's filesystem and directory allocation. Its callback sector path
// has no deadline after the first ACK. Service one bounded raw sector per
// scene frame so card removal can unwind the transaction and release SIO0.
#include "save/card.hh"
#include "srbuild.h"
#if SR_TEST
extern "C" int sr_cardFailAfter;
extern "C" void sr_markCardHeap();
#endif
#include <psyqo/memory-card.hh>

namespace {
using Card = psyqo::MemoryCard;
using Completion = eastl::function<void(Card::Error)>;
struct Request {
    Card *card;
    Card::Port port;
    uint16_t sector;
    void *read;
    const void *write;
    Completion complete;
} pending;
}

extern "C" void srCardRead(Card *, Card::Port, uint16_t, void *, Completion &&)
    asm("__wrap__ZN5psyqo10MemoryCard10readSectorENS0_4PortEtPvON5eastl8functionIFvNS0_5ErrorEEEE");
extern "C" void srCardWrite(Card *, Card::Port, uint16_t, const void *, Completion &&)
    asm("__wrap__ZN5psyqo10MemoryCard11writeSectorENS0_4PortEtPKvON5eastl8functionIFvNS0_5ErrorEEEE");

void srCardRead(Card *card, Card::Port port, uint16_t sector, void *buf, Completion &&cb) {
    pending = {card, port, sector, buf, nullptr, eastl::move(cb)};
}
void srCardWrite(Card *card, Card::Port port, uint16_t sector, const void *buf, Completion &&cb) {
    pending = {card, port, sector, nullptr, buf, eastl::move(cb)};
}
void sr::cardFrame() {
    if (!pending.card) return;
    Request request = eastl::move(pending);
    pending.card = nullptr;
#if SR_TEST
    sr_markCardHeap();
    if (request.write && sr_cardFailAfter > 0 && --sr_cardFailAfter == 0) {
        request.complete(Card::Error::NoCard);
        return;
    }
#endif
    Card::Error result = request.write
        ? request.card->writeSectorBlocking(request.port, request.sector, request.write)
        : request.card->readSectorBlocking(request.port, request.sector, request.read);
    request.complete(result);
}

extern "C" void sr_frontOverlay();
extern "C" int sr_frontLoaded();
void __wrap_sr_cardBoot() {
    sr_frontOverlay();
    sr::cardPrepare();
    sr::cardProbe();
}
void __wrap_sr_cardDraw(uint32_t *words, unsigned room, uintptr_t &head) {
    if (sr_frontLoaded()) sr::drawCard(words, room, head);
}
/* P15: the VS lobby's notice (the two-player mode is cut); ui/card.cpp, in the overlay */
extern "C" unsigned sr_cardVsDraw(uint32_t *words, unsigned room, uintptr_t &head);
extern "C" unsigned __wrap_sr_cardVsDraw(uint32_t *words, unsigned room, uintptr_t &head) {
    return sr_frontLoaded() ? sr_cardVsDraw(words, room, head) : 0;
}
/* Title screen build stamp ("v <commit>", RSDK convention); ui/card.cpp, in the overlay */
extern "C" unsigned sr_cardTitleDraw(uint32_t *words, unsigned room, uintptr_t &head);
extern "C" unsigned __wrap_sr_cardTitleDraw(uint32_t *words, unsigned room, uintptr_t &head) {
    return sr_frontLoaded() ? sr_cardTitleDraw(words, room, head) : 0;
}
