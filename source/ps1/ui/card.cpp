#include "save/storage.h"
#include "game/sr_console.h"
#include "srbuild.h"
#include <stdint.h>
extern volatile uint32_t g_srFrame;
extern "C" int g_srUiLang;
CardNotice sr_cardNotice;
namespace {
#include "ui/card_font.inc"
const char *const messages[5][9] = {
    {"Saving. Do not remove the memory card.", "Loading memory card.", "Free space on the memory card.",
     "Memory card data is damaged.", "Memory card access failed.", "No memory card.\nProgress cannot be saved.",
     "Saving requires a formatted card\nwith 3 free blocks.", "Ghosts need 3 more free blocks.\nThe last ghost stays in memory.", "Press START to continue."},
    {"Sauvegarde. Ne retirez pas la carte.", "Lecture de la carte mémoire.", "Libérez de la place sur la carte.",
     "Données de carte endommagées.", "Accès à la carte impossible.", "Aucune carte. Sauvegarde impossible.",
     "Une carte formatée avec 3 blocs\nlibres est nécessaire.", "Fantômes : 3 blocs de plus requis.\nLe dernier reste en mémoire.", "Appuyez sur START."},
    {"Speichern. Memory Card nicht entfernen.", "Memory Card wird gelesen.", "Bitte Platz auf der Karte schaffen.",
     "Speicherdaten beschädigt.", "Zugriff auf die Karte fehlgeschlagen.", "Keine Karte. Speichern nicht möglich.",
     "Zum Speichern sind 3 freie Blöcke\nauf einer formatierten Karte nötig.", "Geister brauchen 3 weitere Blöcke.\nDer letzte bleibt im Speicher.", "START drücken."},
    {"Salvataggio. Non rimuovere la scheda.", "Lettura della scheda.", "Libera spazio sulla scheda.",
     "Dati sulla scheda danneggiati.", "Accesso alla scheda fallito.", "Scheda assente. Impossibile salvare.",
     "Servono 3 blocchi liberi\nsu una scheda formattata.", "I fantasmi richiedono altri 3 blocchi.\nL'ultimo resta in memoria.", "Premi START."},
    {"Guardando. No retires la tarjeta.", "Leyendo la tarjeta.", "Libera espacio en la tarjeta.",
     "Datos de la tarjeta dañados.", "Error al acceder a la tarjeta.", "Sin tarjeta. No se puede guardar.",
     "Se necesitan 3 bloques libres\nen una tarjeta formateada.", "Fantasmas: hacen falta 3 bloques más.\nEl último queda en memoria.", "Pulsa START."}
};
}
void sr_cardMessage(CardNotice notice, int acknowledge) {
    sr_cardNotice = notice;
    const uint32_t start = g_srFrame;
    while (g_srFrame - start < 2) sr_consoleFileWait(); // first notice has flipped before any write
    if (!acknowledge) return;
#if SR_TEST
    while (g_srFrame - start < 24) sr_consoleFileWait();
#else
    while (sr_consolePadBits() & 0x0800) sr_consoleFileWait();
    while (!(sr_consolePadBits() & 0x0800)) sr_consoleFileWait();
#endif
    sr_cardNotice = CardQuiet;
}
namespace sr {
void drawCard(uint32_t *p, unsigned room, uintptr_t &head) {
    uint32_t *end = p + room;
    const int lang = unsigned(g_srUiLang) < 5 ? g_srUiLang : 0;
    auto line = [&](const char *s, int y) {
        int x = 4;
        while (*s) {
            unsigned c = (unsigned char)*s++;
            if (c == '\n') { y += 18; x = 4; continue; }
            unsigned idx = c - 32;
            if (c == 0xc3 && *s) {
                unsigned tail = (unsigned char)*s++;
                static const char accents[] = "àáâäèéêëìíîïòóôöùúûüñ";
                idx = '?' - 32;
                for (unsigned i = 0; 2*i+1 < sizeof(accents)-1; ++i)
                    if ((unsigned char)accents[2*i+1] == tail) { idx = 95+i; break; }
            }
            if (idx >= sizeof(glyphs)/sizeof(*glyphs)) idx = '?' - 32;
            for (unsigned r = 0; r < 16; ++r) {
                unsigned mask = glyphs[idx][r];
                for (int col = 0; mask; ++col, mask >>= 1) {
                    if (!(mask & 1)) continue;
                    int width = 1;
                    while (mask & 2) { mask >>= 1; ++width; }
                    if (end-p < 4) return;
                    p[0] = 3u<<24 | (head & 0xffffffu);
                    p[1] = 0x60ffffff; p[2] = (y+r)<<16 | (x+col); p[3] = 1u<<16 | width;
                    head = (uintptr_t)p & 0xffffffu;
                    p += 4; col += width-1;
                }
            }
            x += 8;
        }
    };
    line(messages[lang][sr_cardNotice-1], 92);
    if (sr_cardNotice >= CardSpace) line(messages[lang][8], 154);
}
}
