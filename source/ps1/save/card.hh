#pragma once
#include <stdint.h>
namespace sr {
void cardPrepare();
void cardProbe();
void cardFrame();
void drawCard(uint32_t *words, unsigned room, uintptr_t &head);
}

extern "C" void __wrap_sr_cardBoot();
extern "C" void __wrap_sr_cardDraw(uint32_t *words, unsigned room, uintptr_t &head);
