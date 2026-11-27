#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum CardFile { CardSlots, CardOptions, CardPad, CardGhost, CardFiles };
enum CardMode { CardNormal, CardAbsent, CardFull, CardRamGhosts };
extern enum CardMode sr_cardMode;
enum CardNotice { CardQuiet, CardSaving, CardLoading, CardSpace, CardDamaged, CardRemoved, CardNoCard, CardNoSave, CardNoGhost };
extern enum CardNotice sr_cardNotice;
void sr_cardMessage(enum CardNotice notice, int acknowledge);
void sr_cardRegister(void);
// Read returns the stored byte count, zero for missing, -1 on error.
int sr_cardRead(enum CardFile kind, void *dst, unsigned capacity);
int sr_cardStore(enum CardFile kind, const void *src, unsigned size);
#ifdef __cplusplus
}
#endif
