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
extern "C" unsigned __wrap_sr_cardVsDraw(uint32_t *words, unsigned room, uintptr_t &head); /* P15: the VS lobby's notice */
extern "C" unsigned __wrap_sr_cardTitleDraw(uint32_t *words, unsigned room, uintptr_t &head); /* title build stamp */
extern "C" volatile uint32_t sr_frontVs;
extern "C" volatile uint32_t sr_frontTitle;
