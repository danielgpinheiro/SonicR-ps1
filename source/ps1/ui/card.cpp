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
    while (sr_consolePadBits(0) & 0x0800) sr_consoleFileWait();
    while (!(sr_consolePadBits(0) & 0x0800)) sr_consoleFileWait();
#endif
    sr_cardNotice = CardQuiet;
}
namespace {
/* The font's table, checked at compile time: each glyph's rectangles, drawn in order, give its bitmap again. */
constexpr bool fontMatches() {
    for (int g = 0; g < kCardGlyphCount; ++g) {
        uint8_t px[10] = {};
        for (int r = kCardGlyphStart[g]; r < kCardGlyphStart[g + 1]; ++r) {
            unsigned v = kCardGlyphRects[r], x = v & 7, y = v >> 3 & 15, w = (v >> 7 & 7) + 1, h = (v >> 10 & 7) + 1;
            uint8_t bits = uint8_t(((1u << w) - 1) << (5 - x - w));
            for (unsigned k = y; k < y + h; ++k) px[k] = v >> 13 & 1 ? uint8_t(px[k] & ~bits) : uint8_t(px[k] | bits);
        }
        for (int r = 0; r < 10; ++r)
            if (px[r] != kCardGlyphBits[g][r]) return false;
    }
    return true;
}
static_assert(fontMatches(), "card_font.inc does not draw its bitmaps: rerun tools/ps1/card_font.py");
struct GlyphIndex { uint8_t of[256]; };
constexpr GlyphIndex makeIndex() {
    GlyphIndex t{};
    for (int k = 0; k < 256; ++k) t.of[k] = 0xff;
    for (int g = 0; g < kCardGlyphCount; ++g) t.of[kCardGlyphKey[g]] = uint8_t(g);
    return t;
}
constexpr GlyphIndex kIndex = makeIndex();
constexpr int CELL = 6, PITCH = 12;
/* The glyph of the next character of s (UTF-8), folded to upper case; advances s. */
unsigned nextGlyph(const char *&s) {
    unsigned c = (unsigned char)*s++;
    if (c == 0xc3 && *s) {
        c = (unsigned char)*s++;
        if (c >= 0xa0 && c < 0xc0) c -= 0x20; /* à..ÿ -> À..ß */
    } else if (c >= 'a' && c <= 'z') {
        c -= 0x20;
    }
    unsigned g = kIndex.of[c];
    return g != 0xff ? g : kIndex.of['?'];
}
int lineWidth(const char *s) {
    int n = 0;
    while (*s && *s != '\n') { nextGlyph(s); ++n; }
    return n ? n * CELL - 1 : 0;
}
/* Text in the debug overlay's blocky font (card_font.py): white opaque rectangles, holes black, each line centred on
 * the screen, `PITCH` apart, linked into `head`; a black bar behind it when `bar` (the VS screen's notice over the
 * game's page). P15, P16 round 7. */
void glyphText(const char *s, int y0, int bar, uint32_t *&p, uint32_t *end, uintptr_t &head) {
    int lines = 1;
    for (const char *c = s; *c; ++c) lines += *c == '\n';
    int y = y0, x = 160 - lineWidth(s) / 2;
    while (*s) {
        if (*s == '\n') { ++s; y += PITCH; x = 160 - lineWidth(s) / 2; continue; }
        unsigned g = nextGlyph(s);
        /* the chain is linked head first, so it draws in reverse: the holes (last in the table) go in first */
        for (int r = kCardGlyphStart[g + 1] - 1; r >= kCardGlyphStart[g]; --r) {
            if (end - p < 4) return;
            unsigned v = kCardGlyphRects[r];
            p[0] = 3u << 24 | (head & 0xffffffu);
            p[1] = v >> 13 & 1 ? 0x60000000 : 0x60ffffff;
            p[2] = uint32_t(y + (v >> 3 & 15)) << 16 | uint32_t(x + (v & 7));
            p[3] = ((v >> 10 & 7) + 1) << 16 | ((v >> 7 & 7) + 1);
            head = (uintptr_t)p & 0xffffffu;
            p += 4;
        }
        x += CELL;
    }
    if (bar && end - p >= 4) { /* appended last: the chain draws it before the glyphs (a bar behind the text) */
        p[0] = 3u << 24 | (head & 0xffffffu);
        p[1] = 0x60000000; p[2] = uint32_t(uint16_t(y0 - 3)) << 16 | 0; p[3] = uint32_t(PITCH * lines + 4) << 16 | 320;
        head = (uintptr_t)p & 0xffffffu;
        p += 4;
    }
}
/* P15b WP1: on the VS lobby with only one pad connected, tell the player two controllers are needed. */
const char *const vsText[5] = {
    "Two controllers are needed\nfor two-player mode.",
    "Deux manettes sont requises\npour le mode deux joueurs.",
    "Zwei Controller sind für den\nZwei-Spieler-Modus nötig.",
    "Servono due controller per\nla modalità a due giocatori.",
    "Se necesitan dos mandos para\nel modo de dos jugadores.",
};
}  // namespace
namespace sr {
void drawCard(uint32_t *p, unsigned room, uintptr_t &head) {
    uint32_t *end = p + room;
    const int lang = unsigned(g_srUiLang) < 5 ? g_srUiLang : 0;
    glyphText(messages[lang][sr_cardNotice-1], 92, 0, p, end, head);
    if (sr_cardNotice >= CardSpace) glyphText(messages[lang][8], 154, 0, p, end, head);
}
}  // namespace
extern "C" unsigned sr_cardVsDraw(uint32_t *p, unsigned room, uintptr_t &head) {
    uint32_t *start = p, *end = p + room;
    const int lang = unsigned(g_srUiLang) < 5 ? g_srUiLang : 0;
    glyphText(vsText[lang], 198, 1, p, end, head);
    return (unsigned)(p - start);
}
