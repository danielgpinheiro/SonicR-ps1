/*
 * P08 WP4: the race objects on the console, from the game's state (the scene, main stack; nothing written that the
 * game reads), as screen-space billboards (render/objects.cpp draws them):
 *   - rings: render_track_sdl.c draws, after every track object (culled or not), the ring sub-entries of the
 *     objects in mode 0 outside time attack and tag, each through RenderHiddenSubEntry (render_hidden_obj.c): +-12
 *     world units, culled behind the eye, past the far distance and off screen, frame g_ringAnimFrame of the 16 in
 *     MISC00's top row;
 *   - ring chasers (DrawItemBoxD3D, hud_full.c): the 32 rings flying to a racer, the same billboard;
 *   - collect effects (DrawCollectEffectsD3D): 64 entries, their own size and animated UVs; alpha flag 0x10 = half,
 *     0x20 = additive (the sparkles), the rest opaque. Effects on another page than MISC00 / MISC01 are counted, not drawn.
 *   - particles (DrawOtherParticles, weather.c: rain, snow, splashes, sparkles): 64 entries, w x h halves, texels
 *     uvX / uvY + uvStep; flag 0x20 additive, 0x10 half, else opaque; on a course page (0, 3) counted, not drawn yet;
 *   - footprints (DrawFootShadows): the 80 ground quads BuildFootShadowQuad leaves behind the racers (5 x 16 slots),
 *     drawn while visible, culled per corner as the game does (behind, far, depth bias 0x1C, back face, all corners
 *     off one edge), the disc at MISC00 (0..31, 48..79), half blend (the game's alpha 0xC0);
 *   - pickup shadows (DrawPickupShadows -> SubmitGroundShadow): the course's baked quads of the pickups still there,
 *     the same disc at alpha 0x80 (half blend). Reactive Factory's two moving emerald shadows ask the terrain height
 *     (QueryTerrainHeight writes logic state) and are not drawn yet.
 *   - the racers' own shadows (RenderAllCharacterModels -> SetupCharacterShadowQuad, render_character_d3d.c): for a
 *     racer on the ground (yOffset 0 or 0x60000), a quad of the model's bounding size laid on the surface normal,
 *     the game's integer matrices with the two angles from sr_atan2Steps (rounded, as the game's lrint), its corner
 *     culls (depth bias 0x18) and back face; the disc at MISC00 (0, 48) (Amy and Egg Robo: (224, 176); a racer
 *     lifted by the emerald: the animated row at v 16), half blend (the game's alpha 0xC0).
 * The game's draw functions write screen positions back into the shadow buffers; nothing here writes game state.
 * The fog fade is left out (the console's far cut is nearer, 60 %).
 */
#include "gen/srhud.h"
#include "sr_pack.h" /* gen/srpack.h with C11 static_assert; sr_courseSection */
#include "game/objects.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "ter_types.h"
#include "collect_effect.h"
#include "sr_imath.h"
#include "srbuild.h"
#if SR_TEST
extern volatile uint32_t g_srPaced; /* game/testmode.c: the paced record leaves the C references out */
#endif

extern OtherParticle g_particleArray[]; /* weather.c, 64 */
extern PrecipParticle g_precipParticles[]; /* weather.c, 128: rain / snow */
extern int g_precipVpRange[];
extern GroundParticle g_particleSlots[]; /* weather.c, 16: rain splashes / leaves on the ground */
extern int g_particleAge[];
extern int g_renderStateBlock[];         /* globals_extra.c: slot in use (SrFrameLogic clears it) */
extern int g_footShadowCtrl[];
extern int g_footShadowVerts[];
extern int g_pickupShadowVerts[];
extern const short s_balloonModelPos[];   /* balloon_model_data.c (P13 WP4) */
extern const int s_balloonModelNormal[];
extern int s_balloonModelPoly[];
extern int *g_collectVertexPtrs[];         /* track_anim_init.c: each balloon's ground quad */
uint32_t g_srLitRgb[SR_LIT_QUADS][4];
/* P12 WP2: the game's terrain query (ground_collision.c) with the
 * globals it writes, which the emerald shadows save and restore */
extern int QueryTerrainHeight(int worldX, int worldZ, int minY);
extern int s_hitSurfaceIdx, s_hitEdgeIdx, s_hitSurfaceLayer, g_qtSurfIdx, g_qtEdgeIdx;

/* hud_full.c s_pickupShadow*: (visibility offset in the object array, buffer index), per course */
typedef struct { int visOff; int bufIdx; } PickupShadowItem;
static const PickupShadowItem kShIsland[] = {
    {0x8472,5}, {0xA122,0}, {0xA166,1}, {0x8582,2}, {0xA09A,3}, {0xA0DE,4}, {0x9FCE,7}, {0x84FA,8}, {-1,0}};
static const PickupShadowItem kShCity[] = {
    {0xEE2A,5}, {0xEE6E,6}, {0x10DC6,0}, {0x10D82,1}, {0x10D3E,2}, {0x10CFA,3}, {0xEEB2,4}, {0x107AA,7}, {0x10766,8},
    {0xBBF6,9}, {-1,0}};
static const PickupShadowItem kShRuin[] = {
    {0xD686,5}, {0xD6CA,6}, {0xD026,0}, {0x10656,1}, {0x1069A,2}, {0x106DE,3}, {0x10722,4}, {0xCF5A,7}, {0x104BE,8},
    {0x10502,9}, {-1,0}};
static const PickupShadowItem kShFactory[] = {
    {0xCF16,0}, {0x104BE,1}, {0x10502,2}, {0x10546,3}, {0x1058A,4}, {0xCED2,7}, {0x10436,8}, {0x1047A,9}, {-1,0}};
static const PickupShadowItem *const kShTables[] = {0, kShIsland, kShCity, kShRuin, kShFactory, 0};

#define BILLBOARD_HALF 12

/* P15b WP2: virtual view bounds centered at (160, 120) — [0..319] x [0..239] in single player.
 * s_splitView: 0 = 1P (160x120), 1 = vertical split (80x120), 2 = horizontal split (160x60) so
 * projectWH uses compile-time shift-adds (zero mults) and zero extra RAM loads in single player. */
static int s_splitView = 0;
static int s_minX = 0, s_maxX = 319, s_minY = 0, s_maxY = 239;

/* camera space of a game position (x, y, z as the game's billboards pass them) -> 0 when culled */
static int projectWH(int x, int y, int z, int hw, int hh, int farDepth8, struct SrQuad *o);
static int project(int x, int y, int z, int half, int farDepth8, struct SrQuad *o)
{
    return projectWH(x, y, z, half, half, farDepth8, o);
}

static int projectWH(int x, int y, int z, int hw, int hh, int farDepth8, struct SrQuad *o)
{
    const int dx = x - g_camIntX, dz = y - g_camIntY, dy = z - g_camIntZ;
    const int cz = (int)(((long long)g_viewMtx02 * dx + (long long)g_viewMtx12 * dz + (long long)g_viewMtx22 * dy) >> 12);
    if (cz < 1 || cz > farDepth8) return 0;
    const int cx = (int)(((long long)g_viewMtx00 * dx + (long long)g_viewMtx10 * dz + (long long)g_viewMtx20 * dy) >> 12);
    /* D63: the screen tests below before the divides, as shift-adds (cz > 0; C's division truncates toward zero) */
    const int sv = s_splitView;
    const int wcz = (sv == 1) ? (80 * cz) : (160 * cz);
    if (256 * (cx - hw) >= wcz || 256 * (cx + hw) <= -(wcz + cz)) return 0;
    const int cy = (int)(((long long)g_viewMtx01 * dx + (long long)g_viewMtx11 * dz + (long long)g_viewMtx21 * dy) >> 12);
    const int hcz = (sv == 2) ? (60 * cz) : (120 * cz);
    if (256 * (cy + hh) <= -hcz || 256 * (cy - hh) >= hcz + cz) return 0;
    /* 320 x 240: the game's 640 x 480 projection halved (H 256, as the world) */
    const int x0 = 160 + (256 * (cx - hw)) / cz, x1 = 160 + (256 * (cx + hw)) / cz;
    const int y0 = 120 - (256 * (cy + hh)) / cz, y1 = 120 - (256 * (cy - hh)) / cz;
    if (x0 > s_maxX || x1 < s_minX || y0 > s_maxY || y1 < s_minY) return 0;
    if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
    o->x[0] = o->x[2] = (int16_t)x0, o->x[1] = o->x[3] = (int16_t)x1;
    o->y[0] = o->y[1] = (int16_t)y0, o->y[2] = o->y[3] = (int16_t)y1;
    o->depth = cz;
    return 1;
}

/* one world corner -> screen, camera depth; 0 when behind or past the far distance */
static int corner(int x, int y, int z, int farDepth8, int *sx, int *sy, int *cz)
{
    const int dx = x - g_camIntX, dy = y - g_camIntY, dz = z - g_camIntZ;
    const int c = (int)(((long long)g_viewMtx02 * dx + (long long)g_viewMtx12 * dy + (long long)g_viewMtx22 * dz) >> 12);
    if (c < 1 || c > farDepth8) return 0;
    const int cx = (int)(((long long)g_viewMtx00 * dx + (long long)g_viewMtx10 * dy + (long long)g_viewMtx20 * dz) >> 12);
    const int cy = (int)(((long long)g_viewMtx01 * dx + (long long)g_viewMtx11 * dy + (long long)g_viewMtx21 * dz) >> 12);
    *sx = 160 + (256 * cx) / c, *sy = 120 - (256 * cy) / c, *cz = c;
    return 1;
}

/* a ground quad (corners 0..3 as the game gives them, 3 ints each at stride 'step') with the shadow disc; the game's
 * corner culls, depth bias 'bias', back face (mirror flips), all corners off one edge -> 0 when dropped */
static int groundQuad(const int *v, int step, int bias, int farDepth8, struct SrQuad *o)
{
    int sx[4], sy[4], cz[4], sum = 0;
    for (int k = 0; k < 4; k++) {
        const int *p = v + k * step;
        if (!corner(p[0], p[1], p[2], farDepth8, &sx[k], &sy[k], &cz[k]) || cz[k] - bias < 1) return 0;
        sum += cz[k] - bias;
    }
    const int cross = (sy[0] - sy[1]) * (sx[2] - sx[1]) - (sx[0] - sx[1]) * (sy[2] - sy[1]);
    if (g_mirrorMode ? cross > 0 : cross < 0) return 0;
    int l = 0, r = 0, t = 0, b = 0;
    const int mnX = s_minX, mxX = s_maxX, mnY = s_minY, mxY = s_maxY;
    for (int k = 0; k < 4; k++) l += sx[k] < mnX, r += sx[k] > mxX, t += sy[k] < mnY, b += sy[k] > mxY;
    if (l == 4 || r == 4 || t == 4 || b == 4) return 0;
    int x0 = sx[0], x1 = sx[0], y0 = sy[0], y1 = sy[0];
    for (int k = 1; k < 4; k++)
        x0 = sx[k] < x0 ? sx[k] : x0, x1 = sx[k] > x1 ? sx[k] : x1, y0 = sy[k] < y0 ? sy[k] : y0, y1 = sy[k] > y1 ? sy[k] : y1;
    if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
    /* the game's corners 0 1 2 3 carry u (0,1,1,0) v (0,0,1,1): the GPU's order is 0 1 3 2 */
    static const int8_t gpu[4] = {0, 1, 3, 2};
    for (int k = 0; k < 4; k++) o->x[k] = (int16_t)sx[gpu[k]], o->y[k] = (int16_t)sy[gpu[k]];
    o->depth = sum >> 2;
    o->u0 = 0, o->u1 = 31, o->v0 = 48, o->v1 = 79;
    o->page = SR_PAGE_MISC00, o->blend = SR_BLEND_HALF;
    return 1;
}

static void ringUV(struct SrQuad *o)
{
    const int f = g_ringAnimFrame & 15;
    o->u0 = (uint8_t)(f * 16), o->u1 = (uint8_t)(f * 16 + 15), o->v0 = 0, o->v1 = 15;
    o->page = SR_PAGE_MISC00, o->blend = SR_BLEND_NONE;
}

static int fdiv(int v) { return (v + ((v >> 31) & 0xFFF)) >> 12; } /* the game's signed / 4096 */

/* P09 WP5: the racers' attached sprites (render_char_sprites.c, called by RenderAllCharacterModels). The game's
 * camera space (g_camOrient, view matrix, its fixmul12), its 640 x 480 rectangle halved, its depth bias, and its fog
 * alpha's cut-off: none past 0.9 of (the game's far + the function's addend), where the alpha reaches 0. Opaque
 * below that (the PS1 has no per-quad alpha; the fade between 0.7 and 0.9 is the far band, as for the other
 * objects). */
static int fixmul12(int v) { return (v - ((v >> 31) << 12)) >> 12; }

static int attached(const Player *pl, int yOff, int hw, int hh, int bias, int fogAdd, int farDepth8, struct SrQuad *o)
{
    const int dx = (pl->posX - g_camOrientX) >> 12, dy = (-(yOff + pl->posY) - g_camOrientY) >> 12,
              dz = (pl->posZ - g_camOrientZ) >> 12;
    const int cz = fixmul12(g_viewMtx02 * dx + g_viewMtx12 * dy + g_viewMtx22 * dz);
    if (cz < 1 || cz > (g_farClipDepth << 3) || cz > farDepth8) return 0;
    const int cx = fixmul12(g_viewMtx00 * dx + g_viewMtx10 * dy + g_viewMtx20 * dz);
    const int cy = fixmul12(g_viewMtx01 * dx + g_viewMtx11 * dy + g_viewMtx21 * dz);
    const int depth = cz - bias;
    if (depth < 1 || depth * 10 > ((g_farClipDepth << 3) + fogAdd) * 9) return 0;
    const int x0 = 160 + (256 * (cx - hw)) / cz, x1 = 160 + (256 * (cx + hw)) / cz;
    const int y0 = 120 - (256 * (cy + hh)) / cz, y1 = 120 - (256 * (cy - hh)) / cz;
    if (x0 > s_maxX || x1 < s_minX || y0 > s_maxY || y1 < s_minY) return 0;
    if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
    o->x[0] = o->x[2] = (int16_t)x0, o->x[1] = o->x[3] = (int16_t)x1;
    o->y[0] = o->y[1] = (int16_t)y0, o->y[2] = o->y[3] = (int16_t)y1;
    o->depth = depth;
    return 1;
}

static void uvRect(struct SrQuad *o, int u, int v, int w, int h, int page, int blend)
{
    o->u0 = (uint8_t)u, o->u1 = (uint8_t)(u + w - 1), o->v0 = (uint8_t)v, o->v1 = (uint8_t)(v + h - 1);
    o->page = (uint8_t)page, o->blend = (uint8_t)blend;
}

/* RenderAirWaterEffect: the speed gate's ribbon, segment by segment from the position history the gate logic keeps
 * (g_gateHistoryBuf, read only: the game writes its screen points back into it, the console keeps them local).
 * ADD_SIGNED white at alpha 0x80 on the PC = half of (texel + 1/2) over the background: here a half-blended Gouraud
 * quad whose corners are the strip's colours + 1/2 (render/objects.cpp SR_BLEND_GRAD, P12d) */
static int gateTrail(int pi, const Player *pl, int farDepth8, struct SrQuad *out, int max, struct SrObjStats *st)
{
    const int cnt = pl->_unk_0x1E6 < 16 ? pl->_unk_0x1E6 : 15;
    if (cnt <= 0) return 0;
    /* the PC's per-vertex fog alpha (render_char_sprites.c): a quad's first corner (pt0) is 0x80 up to 0.9 of far, its
     * other three are 0x80 up to 0.7 and 0 beyond. The GPU's blend has no per-vertex alpha: a segment is drawn when at
     * least two corners keep 0x80, so a far one (a faint wedge on the PC) is not left as a solid quad (P12d) */
    const int step = 100 / cnt, far8 = g_farClipDepth << 3;
    const char *h = g_gateHistoryBuf + pi * 0x800;
    /* per history entry: the point (a) and the point raised by remaining + 1 (b), screen and depth; ok when in view */
    /* static (P16 phase 1): the objects pass runs on the scratchpad stack (render/spcall.h), 824 bytes */
    static int sx[17][2], sy[17][2], cz[17][2], ok[17][2];
    int remaining = 100;
    for (int k = 0; k <= cnt; k++, h += 0x80) {
        const int dx = *(const int *)(h + 0x14) - g_camIntX, dy = *(const int *)(h + 0x18) - g_camIntY,
                  dz = *(const int *)(h + 0x1C) - g_camIntZ;
        for (int b = 0; b < 2; b++) {
            const int y = b ? dy + remaining + 1 : dy;
            const int z = fixmul12(g_viewMtx02 * dx + g_viewMtx12 * y + g_viewMtx22 * dz);
            ok[k][b] = z >= 1 && z <= farDepth8;
            if (!ok[k][b]) continue;
            const int x = fixmul12(g_viewMtx00 * dx + g_viewMtx10 * y + g_viewMtx20 * dz);
            const int w = fixmul12(g_viewMtx01 * dx + g_viewMtx11 * y + g_viewMtx21 * dz);
            sx[k][b] = 160 + (256 * x) / z, sy[k][b] = 120 - (256 * w) / z, cz[k][b] = z;
        }
        remaining -= step;
    }
    /* the game's quad k: pt0 = entry k (a), pt1 = entry k (b), pt2 = entry k + 1 (b), pt3 = entry k + 1 (a) */
    int n = 0;
    for (int k = 0; k < cnt && n < max; k++) {
        if (!ok[k][0] || !ok[k][1] || !ok[k + 1][0] || !ok[k + 1][1]) continue;
        const int lit = (cz[k][0] * 10 <= far8 * 9) + (cz[k][1] * 10 <= far8 * 7) + (cz[k + 1][1] * 10 <= far8 * 7) +
                        (cz[k + 1][0] * 10 <= far8 * 7);
        if (lit < 2) continue;
        const int px[4] = {sx[k][0], sx[k][1], sx[k + 1][1], sx[k + 1][0]};
        const int py[4] = {sy[k][0], sy[k][1], sy[k + 1][1], sy[k + 1][0]};
        int l = 0, r = 0, t = 0, bo = 0, x0 = px[0], x1 = px[0], y0 = py[0], y1 = py[0];
        for (int c = 0; c < 4; c++) {
            l += px[c] < s_minX, r += px[c] > s_maxX, t += py[c] < s_minY, bo += py[c] > s_maxY;
            x0 = px[c] < x0 ? px[c] : x0, x1 = px[c] > x1 ? px[c] : x1;
            y0 = py[c] < y0 ? py[c] : y0, y1 = py[c] > y1 ? py[c] : y1;
        }
        if (l == 4 || r == 4 || t == 4 || bo == 4 || x1 - x0 > 1023 || y1 - y0 > 511) continue;
        struct SrQuad *o = &out[n];
        /* u runs pt0 -> pt3, v pt0 -> pt1: the GPU's order TL TR BL BR = pt0 pt3 pt1 pt2 */
        static const int8_t gpu[4] = {0, 3, 1, 2};
        for (int c = 0; c < 4; c++) o->x[c] = (int16_t)px[gpu[c]], o->y[c] = (int16_t)py[gpu[c]];
        /* the sort depth: half the nearest corner's. The ribbon stands on the road and the PC's depth buffer keeps it in
         * front of the road it crosses; in the ordering table, a road face reaching nearer than the ribbon sorted in
         * front of it and cut it into steps (by the mean depth, and still by the nearest corner minus 64 units). Half
         * the nearest depth draws it whole in every pad picture (P12d); a wall nearer than that still hides it. P12 WP3
         * (known gap, P16): a ribbon right behind a bank shows through it (race_course3 rows 3000, 4385: the bank sorts
         * under 100 units in front; a pull capped at 64 hides it but cuts Radical City's ribbons into steps again) */
        int zn = cz[k][0];
        for (int c = 1; c < 4; c++) {
            const int zc = cz[k + (c >> 1)][c & 1];
            zn = zc < zn ? zc : zn;
        }
        o->depth = zn / 2 + 1;
        /* the PC samples strip k & 7 of the cell GenerateSkyGradientTpage paints at v 240 (not in MISC00.RAW: its rows
         * 240-255 are key green); the console draws that strip's colours directly (P12d, plan D45) */
        uvRect(o, k & 7, 0, 1, 1, SR_PAGE_MISC00, SR_BLEND_GRAD);
        n++;
        st->trails++;
    }
    return n;
}

static int racerShadow(const Player *player, int farDepth8, struct SrQuad *o)
{
    int nX, nY, nZ;
    if (player->loopMode != 0) {
        const int terrIdx = player->_unk_0x94;
        const int surfEntry = (int)((const TerLoopEntry *)g_terLoopTable)[terrIdx].vtxBase + player->_unk_0xBC;
        const char *vtx = (const char *)g_terUnknown74 + ((surfEntry << 4) + surfEntry) * 2;
        nX = *(const short *)(vtx + 0x18), nY = -*(const short *)(vtx + 0x1A), nZ = *(const short *)(vtx + 0x1C);
    } else {
        nX = (int)player->surfNormX, nY = -(int)player->surfNormY, nZ = (int)player->surfNormZ;
    }
    const int *cosTab = g_cosTable;
    const int yawAngle = sr_atan2Steps(nZ, nY, SR_ANG_ROUND) & 0xFFF;
    const int yawComp = 0xFFF - yawAngle;
    const int hProj = fdiv((cosTab[yawComp] >> 2) * nY - (g_sinTable[yawComp] >> 2) * nZ);
    const int pitchAngle = sr_atan2Steps(nX, hProj, SR_ANG_ROUND) & 0xFFF;
    const int pitchComp = 0xFFF - pitchAngle;
    const int sinYaw = g_sinTable[yawAngle] >> 2, cosYaw = cosTab[yawAngle] >> 2;
    const int headIdx = (player->angleYaw + player->pitchCombo) & 0xFFF;
    const int sinHead = g_sinTable[headIdx] >> 2, cosHead = cosTab[headIdx] >> 2;
    const int cosPC = cosTab[pitchComp] >> 2, sinPC = g_sinTable[pitchComp] >> 2;
    const int m01d = (cosHead * sinPC) >> 12;
    const int r0c2 = (m01d * cosYaw - (-sinHead) * sinYaw) >> 12;
    const int r0c0 = (cosHead * cosPC) >> 12;
    const int r0c1 = ((-sinHead) * cosYaw + m01d * sinYaw) >> 12;
    const int r2c0 = (sinHead * cosPC) >> 12;
    const int m21d = (sinPC * sinHead) >> 12;
    const int r2c1 = (m21d * cosYaw - cosHead * sinYaw) >> 12;
    const int r2c2 = (sinYaw * m21d + cosYaw * cosHead) >> 12;
    const int camDx = (player->posX - g_camOrientX) >> 12;
    const int camDy = (-player->groundHeight - g_camOrientY) >> 12;
    const int camDz = (player->posZ - g_camOrientZ) >> 12;
    const int a0 = (r0c0 * g_viewMtx00 + r0c2 * g_viewMtx10 + r0c1 * g_viewMtx20) >> 12;
    const int a1 = (r0c0 * g_viewMtx01 + r0c2 * g_viewMtx11 + r0c1 * g_viewMtx21) >> 12;
    const int a2 = (r0c0 * g_viewMtx02 + r0c2 * g_viewMtx12 + r0c1 * g_viewMtx22) >> 12;
    const int b0 = (r2c0 * g_viewMtx00 + r2c1 * g_viewMtx10 + r2c2 * g_viewMtx20) >> 12;
    const int b1 = (r2c0 * g_viewMtx01 + r2c1 * g_viewMtx11 + r2c2 * g_viewMtx21) >> 12;
    const int b2 = (r2c0 * g_viewMtx02 + r2c1 * g_viewMtx12 + r2c2 * g_viewMtx22) >> 12;
    const int t0 = (camDx * g_viewMtx00 + camDy * g_viewMtx10 + camDz * g_viewMtx20) >> 12;
    const int t1 = (camDx * g_viewMtx01 + camDy * g_viewMtx11 + camDz * g_viewMtx21) >> 12;
    const int t2 = (camDx * g_viewMtx02 + camDy * g_viewMtx12 + camDz * g_viewMtx22) >> 12;
    const int charId = (int)player->charId;
    const int bound = g_modelMeta[charId].lightGroup;
    const int half = charId == CHAR_AMY ? (bound * 4) / 3 : bound;
    /* corners (a, b) = (-bound, half), (bound, half), (bound, -half), (-bound, -half): top left, top right, bottom
     * right, bottom left of the disc */
    static const int8_t ca[4] = {-1, 1, 1, -1}, cb[4] = {1, 1, -1, -1};
    int sx[4], sy[4], d[4], sum = 0;
    for (int k = 0; k < 4; k++) {
        const int ea = ca[k] * bound, eb = cb[k] * half;
        d[k] = fdiv(ea * a2 + eb * b2 + (t2 << 12));
        if (d[k] < 1 || d[k] > farDepth8) return 0;
        const int x = fdiv(ea * a0 + eb * b0 + (t0 << 12)), y = fdiv(ea * a1 + eb * b1 + (t1 << 12));
        sx[k] = 160 + (256 * x) / d[k], sy[k] = 120 - (256 * y) / d[k];
    }
    for (int k = 0; k < 4; k++) {
        d[k] -= 0x18;
        if (d[k] < 1) return 0;
        sum += d[k];
    }
    int l = 0, r = 0, t = 0, b = 0;
    const int mnX = s_minX, mxX = s_maxX, mnY = s_minY, mxY = s_maxY;
    for (int k = 0; k < 4; k++) l += sx[k] < mnX, r += sx[k] > mxX, t += sy[k] < mnY, b += sy[k] > mxY;
    if (l == 4 || r == 4 || t == 4 || b == 4) return 0;
    const int cross = (sy[0] - sy[1]) * (sx[2] - sx[1]) - (sy[2] - sy[1]) * (sx[0] - sx[1]);
    if (g_mirrorMode ? cross > 0 : cross < 0) return 0;
    int x0 = sx[0], x1 = sx[0], y0 = sy[0], y1 = sy[0];
    for (int k = 1; k < 4; k++)
        x0 = sx[k] < x0 ? sx[k] : x0, x1 = sx[k] > x1 ? sx[k] : x1, y0 = sy[k] < y0 ? sy[k] : y0, y1 = sy[k] > y1 ? sy[k] : y1;
    if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
    static const int8_t gpu[4] = {0, 1, 3, 2};
    for (int k = 0; k < 4; k++) o->x[k] = (int16_t)sx[gpu[k]], o->y[k] = (int16_t)sy[gpu[k]];
    o->depth = sum >> 2;
    int u = 0, v = 48;
    if (player->yOffset >= 0x30000) u = (g_emeraldAnimFrame1 << 5) & 0xFF, v = 16;
    else if (charId == CHAR_AMY || charId == CHAR_EGG_ROBO) u = 224, v = 176;
    o->u0 = (uint8_t)u, o->u1 = (uint8_t)(u + 31), o->v0 = (uint8_t)v, o->v1 = (uint8_t)(v + 31);
    o->page = SR_PAGE_MISC00, o->blend = SR_BLEND_HALF;
    return 1;
}

/* P12 WP2: a particle frame on a course page (the course pack's SPRT, tools/ps1/srconv/course.py SPRITES: Reactive
 * Factory's smoke, tpage 3) -> its TexRef in the course atlas and the frame's source rectangle; 0 when the course has
 * no such frame. The tables are looked up once a frame (s_sprtGen) */
static int s_sprtGen;
static const struct SrSprite *s_sprt;
static const struct SrTexRef *s_sprtRef;
static unsigned s_sprtN, s_sprtRefN;

static const struct SrTexRef *courseSprite(unsigned page, unsigned u, unsigned v, int *su, int *sv, int *ss)
{
    if (!s_sprtGen) {
        uint32_t a = 0, b = 0;
        s_sprt = (const struct SrSprite *)sr_courseSection(SRPK_ID('S', 'P', 'R', 'T'), &a);
        s_sprtRef = (const struct SrTexRef *)sr_courseSection(SRPK_ID('T', 'R', 'E', 'F'), &b);
        s_sprtN = s_sprt && s_sprtRef ? a / sizeof(*s_sprt) : 0, s_sprtRefN = b / sizeof(*s_sprtRef);
        s_sprtGen = 1;
    }
    for (unsigned i = 0; i < s_sprtN; i++) {
        const struct SrSprite *e = &s_sprt[i];
        if (e->page == page && u >= e->u && u < (unsigned)e->u + e->size && v >= e->v && v < (unsigned)e->v + e->size &&
            e->tref < s_sprtRefN) {
            *su = e->u, *sv = e->v, *ss = e->size;
            return &s_sprtRef[e->tref];
        }
    }
    return 0;
}

/* P12 WP3: the faces the game textures with the gradient strips GenerateSkyGradientTpage paints at load (Regal
 * Ruin's start-line flags, InitAnimRuin; the course pack's GRDF, tools/ps1/srconv/course.py GRAD_FACES). The strips
 * are random each race and not in any file: the console keeps their corner colours (g_srTrailGrad, P12d D45). Each
 * triangle is cut at the strips' edges (u = 16 k) in texture space; every piece's corner takes the strip's colour at its
 * UV (bilinear: along u between the strip's top / bottom entries, along v over rows 240-254) plus the PC's
 * ADD_SIGNED with the vertex colour (the file's + the weather's add, sr_courseTintAdd) - 128, and the piece is drawn as
 * an opaque Gouraud polygon. The world skips these decorations (Deco.flags bit 1). Double sided, as the file's face. */
extern unsigned char g_srTrailGrad[2][9][3]; /* sky_gradient.c */
extern unsigned g_srTrailGradSet;           /* sky_gradient.c: the strips were made (a course load) */
extern void sr_courseTintAdd(int add[3]);   /* sr_course.c */
uint32_t g_srGradRgb[SR_GRAD_PIECES][4];

struct GradPt { int u, v, w[3], c[3]; }; /* u, v in 1/16 texels; world position; colour (8-bit, file + add) */

static int gradChannel(int u16, int v16, int ch)
{
    int s = u16 >> 8; /* strip: 16 texels = 256 */
    if (s > 7) s = 7;
    if (s < 0) s = 0;
    const int cu = u16 - (s << 8); /* 0..256 */
    const int t0 = g_srTrailGrad[0][s][ch], t1 = g_srTrailGrad[0][s + 1][ch];
    const int b0 = g_srTrailGrad[1][s][ch], b1 = g_srTrailGrad[1][s + 1][ch];
    const int top = t0 * 256 + (t1 - t0) * cu, bot = b0 * 256 + (b1 - b0) * cu; /* x 256 */
    int r = v16 - 240 * 16; /* rows 240..254 written; 255 is not */
    r = r < 0 ? 0 : r > 14 * 16 ? 14 * 16 : r;
    const int c5 = (top * 15 * 16 + (bot - top) * r) / (15 * 16 * 256); /* 0..31 */
    return (c5 << 3) | (c5 >> 2);
}

static void gradLerp(const struct GradPt *a, const struct GradPt *b, int u16, struct GradPt *o)
{
    const int du = b->u - a->u, t = u16 - a->u;
    o->u = u16;
    o->v = a->v + (int)((long long)(b->v - a->v) * t / du);
    for (int k = 0; k < 3; k++) {
        o->w[k] = a->w[k] + (int)((long long)(b->w[k] - a->w[k]) * t / du);
        o->c[k] = a->c[k] + (int)((long long)(b->c[k] - a->c[k]) * t / du);
    }
}

/* the polygon p (n corners) clipped to u >= lo (keep = 1) or u <= lo (keep = 0) -> corners in q */
static int gradClip(const struct GradPt *p, int n, int lo, int keepAbove, struct GradPt *q)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const struct GradPt *a = &p[i], *b = &p[(i + 1) % n];
        const int ina = keepAbove ? a->u >= lo : a->u <= lo, inb = keepAbove ? b->u >= lo : b->u <= lo;
        if (ina) q[m++] = *a;
        if (ina != inb) gradLerp(a, b, lo, &q[m++]);
    }
    return m;
}

static int gradPieces(int farDepth8, struct SrQuad *out, int max, struct SrObjStats *st)
{
    uint32_t ng = 0, nd = 0, nv = 0;
    const struct SrGradVert *g = (const struct SrGradVert *)sr_courseSection(SRPK_ID('G', 'R', 'D', 'F'), &ng);
    const struct SrDeco *dd = (const struct SrDeco *)sr_courseSection(SRPK_ID('D', 'E', 'C', 'O'), &nd);
    const struct SrVertex *dv = (const struct SrVertex *)sr_courseSection(SRPK_ID('D', 'V', 'T', 'X'), &nv);
    if (!g || !dd || !dv || !g_srTrailGradSet) return 0;
    ng /= sizeof(*g), nd /= sizeof(*dd), nv /= sizeof(*dv);
    int add[3];
    sr_courseTintAdd(add);
    int n = 0, piece = 0;
    for (uint32_t f = 0; f + 3 <= ng; f += 3) {
        if (g[f].deco >= nd) continue;
        const struct SrDeco *d = &dd[g[f].deco];
        static struct GradPt tri[3]; /* static: the pass's stack is on the scratchpad (P16 phase 1) */
        int ok = 1;
        for (int k = 0; k < 3; k++) {
            const struct SrGradVert *e = &g[f + k];
            if (e->deco != g[f].deco || e->vert >= d->vcount || (uint32_t)d->vfirst + e->vert >= nv) ok = 0;
            if (!ok) break;
            const struct SrVertex *vx = &dv[d->vfirst + e->vert];
            tri[k].u = e->u * 16, tri[k].v = e->v * 16;
            tri[k].w[0] = d->kx + vx->x, tri[k].w[1] = d->ky + vx->y, tri[k].w[2] = d->kz + vx->z;
            const int fc[3] = {e->r, e->g, e->b};
            for (int c = 0; c < 3; c++) {
                const int v = fc[c] + add[c];
                tri[k].c[c] = v > 255 ? 255 : v < 0 ? 0 : v;
            }
        }
        if (!ok) continue;
        int umin = tri[0].u, umax = tri[0].u;
        for (int k = 1; k < 3; k++) umin = tri[k].u < umin ? tri[k].u : umin, umax = tri[k].u > umax ? tri[k].u : umax;
        for (int a = umin & ~255; a < umax && n < max && piece < SR_GRAD_PIECES; a += 256) {
            static struct GradPt p1[6], p2[8];
            int m = gradClip(tri, 3, a, 1, p1);
            m = gradClip(p1, m, a + 256, 0, p2);
            if (m < 3) continue;
            /* a fan of quads (p0, k, k + 1, k + 2) / triangles: at most 5 corners here */
            for (int k = 1; k + 1 < m && n < max && piece < SR_GRAD_PIECES; k += 2) {
                const int idx[4] = {0, k, k + 1, k + 2 < m ? k + 2 : k + 1};
                int sx[4], sy[4], cz[4], sum = 0, l = 0, r = 0, t = 0, b = 0, cull = 0;
                for (int c = 0; c < 4; c++) {
                    const struct GradPt *q = &p2[idx[c]];
                    if (!corner(q->w[0], q->w[1], q->w[2], farDepth8, &sx[c], &sy[c], &cz[c])) cull = 1;
                    if (cull) break;
                    sum += cz[c];
                    l += sx[c] < s_minX, r += sx[c] > s_maxX, t += sy[c] < s_minY, b += sy[c] > s_maxY;
                }
                if (cull || l == 4 || r == 4 || t == 4 || b == 4) continue;
                int x0 = sx[0], x1 = sx[0], y0 = sy[0], y1 = sy[0];
                for (int c = 1; c < 4; c++)
                    x0 = sx[c] < x0 ? sx[c] : x0, x1 = sx[c] > x1 ? sx[c] : x1, y0 = sy[c] < y0 ? sy[c] : y0,
                    y1 = sy[c] > y1 ? sy[c] : y1;
                if (x1 - x0 > 1023 || y1 - y0 > 511) continue;
                /* corners around the polygon 0 1 2 3 -> the GPU's order TL TR BL BR = 0 1 3 2 */
                static const int8_t gpu[4] = {0, 1, 3, 2};
                struct SrQuad *o = &out[n];
                for (int c = 0; c < 4; c++) {
                    const struct GradPt *q = &p2[idx[gpu[c]]];
                    o->x[c] = (int16_t)sx[gpu[c]], o->y[c] = (int16_t)sy[gpu[c]];
                    uint32_t w = 0;
                    for (int ch = 0; ch < 3; ch++) {
                        int v = gradChannel(q->u, q->v, ch) + q->c[ch] - 128;
                        v = v < 0 ? 0 : v > 255 ? 255 : v;
                        w |= (uint32_t)v << (8 * ch);
                    }
                    g_srGradRgb[piece][c] = w;
                }
                o->depth = sum >> 2;
                o->u0 = (uint8_t)piece, o->v0 = o->u1 = o->v1 = 0;
                o->page = SR_PAGE_MISC00, o->blend = SR_BLEND_GOURAUD, o->clut = o->tpage = 0;
                piece++, n++;
                st->gradPieces++;
            }
        }
    }
    return n;
}

/* P12 WP2: hud_full.c DrawMovingPickupShadow (Reactive Factory's two moving emeralds): the disc laid on the ground
 * under (x, z): the game's terrain query (its height and the face's normal), two angles from the normal (the C
 * spelling, sr_atan2Steps), the game's integer matrices, depths, culls (behind, its far test, all corners off one
 * edge, back face), depth bias 16, alpha 0x80 = half blend; past 0.9 of the far distance the PC's fog alpha is 0.
 * QueryTerrainHeight writes the collision's scratch globals: they are saved and restored, so the game's state is
 * unchanged (the PC writes them from its drawing; the twin and the logs show the game never reads them stale) */
static int movingShadow(int worldX, int worldY, int worldZ, int scale, int farDepth8, struct SrQuad *o)
{
    const int k0 = s_hitSurfaceIdx, k1 = s_hitEdgeIdx, k2 = s_hitSurfaceLayer, k3 = g_qtSurfIdx, k4 = g_qtEdgeIdx;
    const int height = -QueryTerrainHeight(worldX, worldZ, -worldY);
    int normX = 0, normY = 0x1000, normZ = 0;
    if (height != 0) {
        const TerSurface *surf = (const TerSurface *)g_trackSurfaceData + g_qtSurfIdx;
        const TerFace *face = &((const TerFace *)g_terFaceTable)[surf->faceBase + g_qtEdgeIdx];
        normX = face->normalX, normY = -face->normalY, normZ = face->normalZ;
    }
    s_hitSurfaceIdx = k0, s_hitEdgeIdx = k1, s_hitSurfaceLayer = k2, g_qtSurfIdx = k3, g_qtEdgeIdx = k4;
    const int iAngle = (((sr_atan2Steps(normZ, normY, SR_ANG_C)) << 4) >> 4) & 0xFFF;
    const int angleComp = 0xFFF - iAngle;
    const int cosA = g_cosTable[angleComp] >> 2, sinA = g_sinTable[angleComp] >> 2;
    const int pitchComp = (normY * cosA - sinA * normZ) / 4096;
    const int cosI = g_cosTable[iAngle] >> 2, sinI = g_sinTable[iAngle] >> 2;
    const int iAngle2 = (((sr_atan2Steps(normX, pitchComp, SR_ANG_C)) << 4) >> 4) & 0xFFF;
    const int angle2Comp = 0xFFF - iAngle2;
    const int cos0 = g_cosTable[0] >> 2, sinB = g_sinTable[angle2Comp] >> 2, cosB = g_cosTable[angle2Comp] >> 2;
    const int r0 = (cos0 * cosB) / 4096, r2 = (cos0 * sinB) / 4096;
    const int rowA_0 = (cosI * r2) / 4096, rowA_1 = r0, rowA_2 = (sinI * r2) / 4096;
    const int rowB_2 = (cos0 * cosI) / 4096; /* rowB_0 = rowB_1 = 0 */
    const int dX = (worldX - g_camOrientX) / 4096, dY = (height - g_camOrientY) / 4096, dZ = (worldZ - g_camOrientZ) / 4096;
    const int *vm = g_viewMtx;
    const int fwd_x = (rowA_1 * vm[0] + rowA_0 * vm[4] + rowA_2 * vm[8]) / 4096;
    const int fwd_y = (rowA_1 * vm[1] + rowA_0 * vm[5] + rowA_2 * vm[9]) / 4096;
    const int fwd_z = (rowA_0 * vm[2] + rowA_1 * vm[6] + rowA_2 * vm[10]) / 4096; /* the game's own order */
    const int up_x = (rowB_2 * vm[8]) / 4096, up_y = (rowB_2 * vm[9]) / 4096, up_z = (rowB_2 * vm[10]) / 4096;
    const int ctr_x = (dY * vm[4] + dX * vm[0] + dZ * vm[8]) / 4096;
    const int ctr_y = (dX * vm[1] + dY * vm[5] + dZ * vm[9]) / 4096;
    const int ctr_z = (dX * vm[2] + dY * vm[6] + dZ * vm[10]) / 4096;
    /* corners (-fwd + up), (+fwd + up), (+fwd - up), (-fwd - up): u 0 / 32, v 48 / 80 of MISC00 */
    static const int8_t cf[4] = {-1, 1, 1, -1}, cu[4] = {1, 1, -1, -1};
    int d[4], sx[4], sy[4];
    for (int k = 0; k < 4; k++) {
        const int f = cf[k] * scale, u = cu[k] * scale;
        d[k] = (f * fwd_z + u * up_z + (ctr_z << 12)) / 4096;
        if (d[k] < 1) return 0;
    }
    const int far8 = g_farClipDepth << 3;
    if (((d[0] + d[2]) >> 4) + 0xC > g_farClipDepth) return 0;
    for (int k = 0; k < 4; k++) {
        if (d[k] > farDepth8) return 0;
        const int f = cf[k] * scale, u = cu[k] * scale;
        const int vx = (f * fwd_x + u * up_x + (ctr_x << 12)) / 4096, vy = (f * fwd_y + u * up_y + (ctr_y << 12)) / 4096;
        sx[k] = 160 + (256 * vx) / d[k], sy[k] = 120 - (256 * vy) / d[k];
    }
    int l = 0, r = 0, t = 0, b = 0;
    const int mnX = s_minX, mxX = s_maxX, mnY = s_minY, mxY = s_maxY;
    for (int k = 0; k < 4; k++) l += sx[k] < mnX, r += sx[k] > mxX, t += sy[k] < mnY, b += sy[k] > mxY;
    if (l == 4 || r == 4 || t == 4 || b == 4) return 0;
    const int cross1 = (sx[2] - sx[1]) * (sy[0] - sy[1]), cross2 = (sy[2] - sy[1]) * (sx[0] - sx[1]);
    if ((g_mirrorMode ? cross2 - cross1 : cross1 - cross2) < 0) return 0;
    int sum = 0;
    for (int k = 0; k < 4; k++) {
        d[k] = d[k] - 0x10 < 1 ? 1 : d[k] - 0x10;
        sum += d[k];
    }
    if ((sum >> 2) * 10 > far8 * 9) return 0; /* the PC's fog alpha reaches 0 at 0.9 of the far distance */
    int x0 = sx[0], x1 = sx[0], y0 = sy[0], y1 = sy[0];
    for (int k = 1; k < 4; k++)
        x0 = sx[k] < x0 ? sx[k] : x0, x1 = sx[k] > x1 ? sx[k] : x1, y0 = sy[k] < y0 ? sy[k] : y0, y1 = sy[k] > y1 ? sy[k] : y1;
    if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
    static const int8_t gpu[4] = {0, 1, 3, 2};
    for (int k = 0; k < 4; k++) o->x[k] = (int16_t)sx[gpu[k]], o->y[k] = (int16_t)sy[gpu[k]];
    o->depth = sum >> 2;
    o->u0 = 0, o->u1 = 31, o->v0 = 48, o->v1 = 79;
    o->page = SR_PAGE_MISC00, o->blend = SR_BLEND_HALF;
    return 1;
}

/* hud_full.c DrawGroundParticlesD3D: a ground quad at y = 0 (the game's), each corner culled by depth, no back face
 * cull, all corners off one edge dropped; depth + 16; texels (224 .. 255, 32 (age / 2) ..) of the ICON01 composite,
 * i.e. the HUD atlas's splash regions; colour 0x80FFFFFF: half blended */
static int splash(const GroundParticle *gp, int age, int farDepth8, struct SrQuad *o)
{
    int sx[4], sy[4], cz[4], sum = 0;
    for (int k = 0; k < 4; k++) {
        if (!corner(gp->corners[k].x, 0, gp->corners[k].z, farDepth8, &sx[k], &sy[k], &cz[k])) return 0;
        sum += cz[k] + 16;
    }
    int l = 0, r = 0, t = 0, b = 0;
    const int mnX = s_minX, mxX = s_maxX, mnY = s_minY, mxY = s_maxY;
    for (int k = 0; k < 4; k++) l += sx[k] < mnX, r += sx[k] > mxX, t += sy[k] < mnY, b += sy[k] > mxY;
    if (l == 4 || r == 4 || t == 4 || b == 4) return 0;
    int x0 = sx[0], x1 = sx[0], y0 = sy[0], y1 = sy[0];
    for (int k = 1; k < 4; k++)
        x0 = sx[k] < x0 ? sx[k] : x0, x1 = sx[k] > x1 ? sx[k] : x1, y0 = sy[k] < y0 ? sy[k] : y0, y1 = sy[k] > y1 ? sy[k] : y1;
    if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
    const int f = age >> 1;
    if (f < 0 || f > 6) return 0;
    const struct SrHudRegion *rg = &srHudRegions[SR_HUD_SPLASH0 + f];
    static const int8_t gpu[4] = {0, 1, 3, 2}; /* corners 0 1 2 3 carry u (0,1,1,0) v (0,0,1,1) */
    for (int k = 0; k < 4; k++) o->x[k] = (int16_t)sx[gpu[k]], o->y[k] = (int16_t)sy[gpu[k]];
    o->depth = sum >> 2;
    o->u0 = rg->au, o->u1 = (uint8_t)(rg->au + 31), o->v0 = rg->av, o->v1 = (uint8_t)(rg->av + 31);
    o->page = SR_PAGE_HUD, o->blend = SR_BLEND_HALF, o->clut = rg->clut;
    return 1;
}

/* P13 WP4 (plan D34): render_track_d3d.c RenderBalloonModelForRace in the game's integer maths: the culls of the
 * centre (radius 0x5F), the Euler matrix composed with the view, 52 vertices projected on the 320 x 240 screen (the
 * world's H 256) and lit from the normals' scale with the balloon's colour (+ the course tint), 34 quads with the game's
 * corner culls (depth bias 0x20, far + 32), back faces (flag 2 tests the second half; mirror flips) and all corners
 * off one edge. Each is an opaque textured Gouraud quad of PLAYER00's (128..135, 192..199) (RemapBalloonTpages);
 * its colour bytes are the GPU's as the racers' (ADD_SIGNED: 128 = the texel). -> quads written */
static int balloonModel(int posX, int posY, int posZ, int pitch, int yaw, int roll, int lx, int ly, int lz,
                        int farDepth8, struct SrQuad *out, int max, int *lit, struct SrObjStats *st)
{
    const int dx = posX - g_camIntX, dy = posY - g_camIntY, dz = posZ - g_camIntZ;
    int cz = (dx * g_viewMtx02 + dy * g_viewMtx12 + dz * g_viewMtx22) / 4096;
    if (cz - 0x5F > farDepth8 || cz < -0x5F) return 0;
    if (cz < 1) cz = 1;
    const int cx = (dx * g_viewMtx00 + dy * g_viewMtx10 + dz * g_viewMtx20) / 4096;
    const int scx = 160 + (256 * cx) / cz, rad = (0x5F * 256) / cz;
    if (scx - rad > s_maxX || scx + rad < s_minX) return 0;
    const int cy = (dx * g_viewMtx01 + dy * g_viewMtx11 + dz * g_viewMtx21) / 4096;
    const int scy = 120 - (256 * cy) / cz;
    if (scy - rad > s_maxY || scy + rad < s_minY) return 0;
    const int sinY = g_sinTable[yaw] >> 2, cosY = g_cosTable[yaw] >> 2, sinR = g_sinTable[roll] >> 2;
    const int cosR = g_cosTable[roll] >> 2, sinP = g_sinTable[pitch] >> 2, cosP = g_cosTable[pitch] >> 2;
    const int L00 = (cosY * cosR) >> 12, L01 = (cosY * sinR) >> 12, L02 = -(sinR << 12) >> 12, L10 = (cosR << 12) >> 12;
    const int L20 = (cosR * sinY) >> 12, L21 = (sinR * sinY) >> 12;
    const int R10 = (L01 * cosP - (-sinY) * sinP) >> 12, R11 = (L01 * sinP + (-sinY) * cosP) >> 12;
    const int R20 = (L10 * cosP) >> 12, R21 = (L10 * sinP) >> 12;
    const int R30 = (L21 * cosP - cosY * sinP) >> 12, R31 = (sinP * L21 + cosP * cosY) >> 12;
    const int f00 = (L00 * g_viewMtx00 + R10 * g_viewMtx10 + R11 * g_viewMtx20) >> 12;
    const int f01 = (L00 * g_viewMtx01 + R10 * g_viewMtx11 + R11 * g_viewMtx21) >> 12;
    const int f02 = (L00 * g_viewMtx02 + R10 * g_viewMtx12 + R11 * g_viewMtx22) >> 12;
    const int f10 = (L02 * g_viewMtx00 + R20 * g_viewMtx10 + R21 * g_viewMtx20) >> 12;
    const int f11 = (L02 * g_viewMtx01 + R20 * g_viewMtx11 + R21 * g_viewMtx21) >> 12;
    const int f12 = (L02 * g_viewMtx02 + R20 * g_viewMtx12 + R21 * g_viewMtx22) >> 12;
    const int f20 = (L20 * g_viewMtx00 + R30 * g_viewMtx10 + R31 * g_viewMtx20) >> 12;
    const int f21 = (L20 * g_viewMtx01 + R30 * g_viewMtx11 + R31 * g_viewMtx21) >> 12;
    const int f22 = (L20 * g_viewMtx02 + R30 * g_viewMtx12 + R31 * g_viewMtx22) >> 12;
    const int tx = ((dx * g_viewMtx00 + dy * g_viewMtx10 + dz * g_viewMtx20) >> 12) << 12;
    const int ty = ((dx * g_viewMtx01 + dy * g_viewMtx11 + dz * g_viewMtx21) >> 12) << 12;
    const int tz = ((dx * g_viewMtx02 + dy * g_viewMtx12 + dz * g_viewMtx22) >> 12) << 12;
    static int16_t vx[52], vy[52];
    static int32_t vz[52];
    static uint32_t vc[52];
    const int light[3] = {lx, ly, lz};
    for (int i = 0; i < 52; i++) {
        const int x = s_balloonModelPos[i * 3], y = s_balloonModelPos[i * 3 + 1], z = s_balloonModelPos[i * 3 + 2];
        const int depth = (x * f02 + y * f12 + z * f22 + tz) / 4096;
        vz[i] = depth;
        if (depth <= 0) continue;
        vx[i] = (int16_t)(160 + ((x * f00 + y * f10 + z * f20 + tx) / 4096 * 256) / depth);
        vy[i] = (int16_t)(120 - ((x * f01 + y * f11 + z * f21 + ty) / 4096 * 256) / depth);
        uint32_t c = 0;
        for (int k = 0; k < 3; k++) { /* (light * n) / 256 + 0x80000, at most 0x1FFFFF, >> 13 (32-bit as the PC's) */
            int v = (int)((uint32_t)light[k] * (uint32_t)s_balloonModelNormal[i]) / 256 + 0x80000;
            if (v > 0x1FFFFF) v = 0x1FFFFF;
            v >>= 13;
            if (g_colorTintEnable) {
                v += k == 0 ? g_gridTintR : k == 1 ? g_gridTintG : g_gridTintB;
                if (v > 255) v = 255;
            }
            c |= (uint32_t)(v < 0 ? 0 : v) << (8 * k);
        }
        vc[i] = c;
        vz[i] = depth - 0x20;
    }
    const int far = farDepth8 + 32;
    int n = 0;
    for (int pi = 0; pi < 34; pi++) {
        const unsigned char *poly = (const unsigned char *)&s_balloonModelPoly[pi * 12];
        const int a = *(const unsigned short *)(poly + 0x20), b = *(const unsigned short *)(poly + 0x22);
        const int c = *(const unsigned short *)(poly + 0x24), d = *(const unsigned short *)(poly + 0x26);
        if (vz[a] < 1 || vz[a] > far || vz[b] < 1 || vz[b] > far || vz[c] < 1 || vz[c] > far || vz[d] < 1 || vz[d] > far)
            continue;
        const unsigned flags = poly[0x2E];
        if (!(flags & 4)) {
            int cr = (vy[a] - vy[b]) * (vx[c] - vx[b]) - (vy[c] - vy[b]) * (vx[a] - vx[b]);
            if (g_mirrorMode) cr = -cr;
            if (cr < 0) {
                if (!(flags & 2)) continue;
                int c2 = (vy[a] - vy[c]) * (vx[d] - vx[c]) - (vy[d] - vy[c]) * (vx[a] - vx[c]);
                if (g_mirrorMode) c2 = -c2;
                if (c2 < 0) continue;
            }
        }
        if ((vx[a] < s_minX && vx[b] < s_minX && vx[c] < s_minX && vx[d] < s_minX) ||
            (vy[a] < s_minY && vy[b] < s_minY && vy[c] < s_minY && vy[d] < s_minY) ||
            (vx[a] > s_maxX && vx[b] > s_maxX && vx[c] > s_maxX && vx[d] > s_maxX) ||
            (vy[a] > s_maxY && vy[b] > s_maxY && vy[c] > s_maxY && vy[d] > s_maxY))
            continue;
        if (n >= max || *lit >= SR_LIT_QUADS) {
            st->balloonDropped++;
            continue;
        }
        /* corners A B C D carry (128,192) (128,199) (135,199) (135,192): the GPU's TL TR BL BR = A D B C */
        const int g[4] = {a, d, b, c};
        struct SrQuad *o = &out[n];
        int x0 = 4096, x1 = -4096, y0 = 4096, y1 = -4096;
        for (int k = 0; k < 4; k++) {
            o->x[k] = vx[g[k]], o->y[k] = vy[g[k]];
            g_srLitRgb[*lit][k] = vc[g[k]];
            x0 = vx[g[k]] < x0 ? vx[g[k]] : x0, x1 = vx[g[k]] > x1 ? vx[g[k]] : x1;
            y0 = vy[g[k]] < y0 ? vy[g[k]] : y0, y1 = vy[g[k]] > y1 ? vy[g[k]] : y1;
        }
        if (x1 - x0 > 1023 || y1 - y0 > 511) continue;
        o->depth = (vz[a] + vz[b] + vz[c] + vz[d]) >> 2;
        o->u0 = 0x80, o->u1 = 0x87, o->v0 = 0xC0, o->v1 = 0xC7;
        o->page = SR_PAGE_PLAYER00, o->blend = SR_BLEND_LIT, o->clut = (uint16_t)*lit, o->tpage = 0;
        (*lit)++, n++;
    }
    return n;
}

/* P13 WP4: camera_per_track.c AnimateBalloons (Balloon submode): each balloon still up bobs and turns with the frame
 * counter, then its model and its ground shadow (SubmitGroundShadow: the pickup shadows' disc) */
static int balloons(int farDepth8, struct SrQuad *out, int max, struct SrObjStats *st)
{
    if (g_raceSubMode != SUBMODE_BALLOON) return 0;
    const int phase1 = (g_totalFrames & 0x7F) << 5, phase2 = (g_totalFrames & 0xFF) << 4, phase3 = (g_totalFrames & 0x3F) << 6;
    const int *items = (const int *)g_balloonArray;
    int n = 0, lit = 0;
    for (int i = 0; i < 17; i++, items = (const int *)((const char *)items + 0x2C)) {
        if (items[6] <= -1) continue;
        const int rot1 = (g_sinTable[phase2] >> 6) & 0xFFF, rot2 = (g_sinTable[phase1] >> 6) & 0xFFF;
        const int bob = g_sinTable[phase3] >> 10;
        const int k = balloonModel(items[0], items[1] + bob, items[2], rot2, rot1, 0, items[7], items[8], items[9],
                                   farDepth8, out + n, max - n, &lit, st);
        if (k) st->balloons++, st->balloonQuads += (uint32_t)k;
        n += k;
        if (g_collectVertexPtrs[i] && n < max && groundQuad(g_collectVertexPtrs[i], 3, 20, farDepth8, &out[n]))
            n++, st->balloonShadows++;
    }
    return n;
}

#if SR_TEST
/* D63's checks out of line (cold), so the measured frame's code keeps its size: the ring list = every object with
 * rings; a ring the box rejects is never drawn */
__attribute__((cold, noinline)) static void ringListCheck(const uint16_t *list, int count)
{
    int m = 0;
    const char *o = (const char *)g_objectStructArray;
    for (int k = 0; k < g_totalObjects; k++, o += 17 * 4)
        if (*(const unsigned short *)(o + 0x36) && (m >= count || list[m++] != k)) __builtin_trap();
    if (m != count) __builtin_trap();
}
__attribute__((cold, noinline)) static void ringBoxCheck(const int *e, int farDepth8)
{
    struct SrQuad q;
    if (project(e[0], e[1], e[2], BILLBOARD_HALF, farDepth8, &q)) __builtin_trap();
}
#endif

int sr_objectsFrame(struct SrQuad *out, int max, int farDepth8, struct SrObjStats *st)
{
    return sr_objectsFrameView(out, max, farDepth8, st, 0, 160, 120, 1, 0);
}

int sr_objectsFrameView(struct SrQuad *out, int max, int farDepth8, struct SrObjStats *st, int vp, int halfW, int halfH,
                        int precipStep, int nearShadows)
{
    s_splitView = (halfW == 80) ? 1 : (halfH == 60) ? 2 : 0;
    s_minX = 160 - halfW, s_maxX = 160 + halfW - 1;
    s_minY = 120 - halfH, s_maxY = 120 + halfH - 1;
    int n = 0;
    st->rings = st->chasers = st->effects = st->effectsOtherPage = st->footprints = st->pickupShadows = st->racerShadows = 0;
    st->splashes = st->precip = st->charSprites = st->items = st->shields = st->trails = 0;
    st->coursePage = st->movingShadows = st->movingShadowSize = st->gradPieces = 0;
    st->balloons = st->balloonQuads = st->balloonShadows = st->balloonDropped = 0;
    s_sprtGen = 0; /* the course pack's SPRT / TREF: looked up again on the first course-page particle this frame */
    /* rings */
    if (g_objectStructArray && g_ringSpawnArray && g_raceType != RACE_TIMEATTACK && g_raceSubMode != SUBMODE_TAG) {
        /* D63: the objects that own rings, listed once per course (BuildTrackObjects sets the counts at load,
         * track_geometry.c; nothing changes them in a race): the walk over every object read two halfwords of each
         * (~11 lines a frame on Regal Ruin's 992). A list that would not fit -> the walk. */
        static const void *s_ringArr;
        static int s_ringTotal = -1, s_ringN = -1;
        static uint16_t s_ringObj[256];
        if (s_ringArr != g_objectStructArray || s_ringTotal != g_totalObjects) {
            s_ringArr = g_objectStructArray, s_ringTotal = g_totalObjects, s_ringN = 0;
            const char *o = (const char *)g_objectStructArray;
            for (int k = 0; k < g_totalObjects; k++, o += 17 * 4)
                if (*(const unsigned short *)(o + 0x36)) {
                    if (s_ringN == 256 || k > 0xffff) {
                        s_ringN = -1;
                        break;
                    }
                    s_ringObj[s_ringN++] = (uint16_t)k;
                }
        }
#if SR_TEST
        if (!g_srPaced && s_ringN >= 0) ringListCheck(s_ringObj, s_ringN);
#endif
        /* a ring further than twice the far distance on an axis is never drawn (a drawn point is within about 1.3 x
         * the far distance: depth <= far, |x| < 0.63 depth + 12, |y| < 0.48 depth + 12), so it skips the projection */
        const unsigned box = 2u * (unsigned)farDepth8 + 64u;
        const int bx = g_camIntX - (int)box, by = g_camIntY - (int)box, bz = g_camIntZ - (int)box;
        const int nObj = s_ringN >= 0 ? s_ringN : g_totalObjects;
        for (int j = 0; j < nObj; j++) {
            const int k = s_ringN >= 0 ? s_ringObj[j] : j;
            const char *obj = (const char *)g_objectStructArray + k * 17 * 4;
            if (*(const short *)(obj + 0x2E) != 0) continue;
            const unsigned cnt = *(const unsigned short *)(obj + 0x36);
            if (!cnt) continue;
            const unsigned first = *(const unsigned short *)(obj + 0x34);
            const int *e = g_ringSpawnArray + first * 4;
            for (unsigned r = 0; r < cnt && n < max; r++, e += 4) {
                if (e[3] != 0) continue;
                if ((unsigned)(e[0] - bx) > 2 * box || (unsigned)(e[1] - by) > 2 * box || (unsigned)(e[2] - bz) > 2 * box) {
#if SR_TEST
                    if (!g_srPaced) ringBoxCheck(e, farDepth8);
#endif
                    continue;
                }
                if (!project(e[0], e[1], e[2], BILLBOARD_HALF, farDepth8, &out[n])) continue;
                ringUV(&out[n++]);
                st->rings++;
            }
        }
    }
    /* ring chasers */
    const char *p = (const char *)g_ringChaseArray;
    for (int i = 0; i < 32 && n < max; i++, p += 0x20) {
        if (*(const int *)(p + 0x18) == 0) continue;
        if (!project(*(const int *)p >> 8, (-*(const int *)(p + 4)) >> 8, *(const int *)(p + 8) >> 8, BILLBOARD_HALF,
                     farDepth8, &out[n]))
            continue;
        ringUV(&out[n++]);
        st->chasers++;
    }
    /* collect effects */
    const CollectEffect *e = g_collectEffectBuf;
    for (int i = 0; i < COLLECT_EFFECT_COUNT && n < max; i++, e++) {
        if (e->lifetime == 0) continue;
        struct SrQuad *o = &out[n];
        if (!project(e->posX >> 8, (-e->posY) >> 8, e->posZ >> 8, e->billboardSize, farDepth8, o)) continue;
        if (o->depth - 0x48 < 1) continue; /* the game's depth bias (adjZ) */
        /* the particle pages (sonicr_globals.h): 1 = MISC00 (g_tpageCharBase), 2 = MISC01 (g_tpagePlayfield2) */
        int page;
        if (e->tpage == (unsigned char)g_tpageCharBase) page = SR_PAGE_MISC00;
        else if (e->tpage == (unsigned char)g_tpagePlayfield2) page = SR_PAGE_MISC01;
        else {
            st->effectsOtherPage++;
            continue;
        }
        const int frame = e->animDiv ? e->timer / e->animDiv : 0;
        const int u = e->uvBaseX + frame * e->uvSpan, v = e->uvBaseY, s = e->uvSpan;
        if (s <= 0 || u + s > 256 || v + s > 256) continue;
        o->u0 = (uint8_t)u, o->u1 = (uint8_t)(u + s - 1), o->v0 = (uint8_t)v, o->v1 = (uint8_t)(v + s - 1);
        o->page = (uint8_t)page;
        const unsigned char a = (unsigned char)e->halfW;
        o->blend = (a & 0x20) ? SR_BLEND_ADD : (a & 0x10) ? SR_BLEND_HALF : SR_BLEND_NONE;
        o->depth -= 0x48; /* drawn in front of the model it belongs to */
        n++;
        st->effects++;
    }
    /* particles */
    for (int i = 0; i < 64 && n < max; i++) {
        const OtherParticle *p = &g_particleArray[i];
        if (!p->active || !p->lifetime) continue;
        int page;
        const struct SrTexRef *ct = 0;
        int cu = 0, cv = 0, cs = 0;
        if (p->tpage == (unsigned char)g_tpageCharBase) page = SR_PAGE_MISC00;
        else if (p->tpage == (unsigned char)g_tpagePlayfield2) page = SR_PAGE_MISC01;
        else if ((ct = courseSprite(p->tpage, p->uvX, p->uvY, &cu, &cv, &cs)) != 0) page = SR_PAGE_COURSE;
        else {
            st->effectsOtherPage++;
            continue;
        }
        struct SrQuad *o = &out[n];
        if (!projectWH(p->posX >> 8, p->posY >> 8, p->posZ >> 8, p->width, p->height, farDepth8, o)) continue;
        int u1 = p->uvX + p->uvStep - 1, v1 = p->uvY + p->uvStep - 1;
        u1 = u1 < 0 ? 0 : u1 > 255 ? 255 : u1, v1 = v1 < 0 ? 0 : v1 > 255 ? 255 : v1;
        o->u0 = p->uvX, o->v0 = p->uvY, o->u1 = (uint8_t)u1, o->v1 = (uint8_t)v1;
        if (ct) {
            /* P12 WP2: the frame's place in the course atlas (its TexRef: slot 0 = its top-left texel), the
             * particle's rectangle kept inside the frame */
            const int du1 = u1 - cu < cs - 1 ? u1 - cu : cs - 1, dv1 = v1 - cv < cs - 1 ? v1 - cv : cs - 1;
            o->u0 = (uint8_t)(ct->u0 + (p->uvX - cu)), o->v0 = (uint8_t)(ct->v0 + (p->uvY - cv));
            o->u1 = (uint8_t)(ct->u0 + du1), o->v1 = (uint8_t)(ct->v0 + dv1);
            o->clut = ct->clut, o->tpage = ct->tpage;
            st->coursePage++;
        }
        o->page = (uint8_t)page;
        o->blend = (p->flags & 0x20) ? SR_BLEND_ADD : (p->flags & 0x10) ? SR_BLEND_HALF : SR_BLEND_NONE;
        n++;
        st->effects++;
    }
    /* precipitation (P09 WP2): DrawSnowParticlesGate's conditions; the game's DrawSnowParticles (run in the frame's
     * logic) marked the particles in view (state 1) of viewport 0's range. Additive (the PC's ONE, ONE: its alpha only
     * says whether a particle is drawn): none past 0.9 of the game's far distance, where its fog alpha reaches 0. */
    if (g_trackId != TRACK_RADIANT_EMERALD && !(g_raceType == RACE_TIMEATTACK && g_raceSubMode < SUBMODE_TAG) &&
        (g_weatherType == WEATHER_RAIN || g_weatherType == WEATHER_SNOW)) {
        int far8 = g_farClipDepth << 3;
        if (far8 <= 0) far8 = 0x15800;
        const int vp0 = (vp >= 0 && vp < 4) ? vp : 0;
        const int first = g_precipVpRange[vp0] > 0 ? g_precipVpRange[vp0] : 0;
        const int last = g_precipVpRange[vp0 + 1] < 128 ? g_precipVpRange[vp0 + 1] : 128;
        const int step = precipStep >= 2 ? precipStep : 1;
        for (int i = first; i < last && n < max; i += step) {
            const PrecipParticle *q = &g_precipParticles[i];
            if (q->state != 1 || q->posY < 0) continue;
            struct SrQuad *o = &out[n];
            if (!projectWH(q->posX >> 8, q->posY >> 8, q->posZ >> 8, q->sizeW, q->sizeH, farDepth8, o)) continue;
            if (o->depth * 10 > far8 * 9) continue;
            int u1 = q->uvBaseX + q->frameW - 1, v1 = q->uvBaseY + q->frameH - 1;
            u1 = u1 < 0 ? 0 : u1 > 255 ? 255 : u1, v1 = v1 < 0 ? 0 : v1 > 255 ? 255 : v1;
            o->u0 = q->uvBaseX, o->v0 = q->uvBaseY, o->u1 = (uint8_t)u1, o->v1 = (uint8_t)v1;
            o->page = SR_PAGE_MISC00; /* g_tpageParticle1 = g_tpageCharBase's low byte */
            o->blend = SR_BLEND_ADD;
            n++;
            st->precip++;
        }
    }
    /* P09 WP5: RenderAllCharacterModels' attached sprites, in its order per player */
    for (int i = 0; i < g_numPlayers && n < max; i++) {
        const Player *pl = &g_playerBase[i];
        const int cid = (int)pl->charId;
        /* SubmitCharacterSprite: 80 x 80 world units, texels 48 x 48 at (charId 48 + 96, 48) (Super Sonic (96, 192)) */
        if ((cid < CHAR_AMY || cid == CHAR_SUPER_SONIC) && pl->animId == 1 && pl->renderEnabled != 0 &&
            g_raceOrder[3] != 0 && attached(pl, (int)0xFFFD7000, 0x28, 0x28, 0x18, -24, farDepth8, &out[n])) {
            if (cid == CHAR_SUPER_SONIC) uvRect(&out[n], 0xC0, 0x60, 48, 48, SR_PAGE_MISC00, SR_BLEND_NONE);
            else uvRect(&out[n], cid * 48 + 0x60, 0x30, 48, 48, SR_PAGE_MISC00, SR_BLEND_NONE);
            /* the PC's depth buffer lets the curled model's near parts (spikes, gloves, shoes) through the ball; the
             * console sorts whole faces, which sit behind the sprite's plane: 16 units further back shows them as
             * the PC does (basic_jump row 340 beside the reference) */
            out[n].depth += 16;
            n++, st->charSprites++;
        }
        if (g_raceType == RACE_TIMEATTACK) continue;
        /* RenderItemSprite: 64 x 32, texels 64 x 32 by item type */
        if (pl->itemEffectId != 0 && pl->itemHeightMod != 0x0FFFFFFF && n < max &&
            attached(pl, pl->itemHeightMod, 0x20, 0x10, 0x48, -72, farDepth8, &out[n])) {
            const int t = (int)pl->itemEffectId - 1;
            const int v = ((t + ((t >> 31) & 3)) >> 2) * 32 + 0x90, u = ((pl->itemEffectId << 6) - 0x40) & 0xC0;
            if (v + 32 <= 256) {
                uvRect(&out[n], u, v, 64, 32, SR_PAGE_MISC00, SR_BLEND_NONE);
                n++, st->items++;
            }
        }
        /* RenderAirWaterEffect: the gate ribbon (only while the gate logic runs) */
        if ((pl->_unk_0x78 != 0 || pl->_unk_0x7A != 0) && n < max) n += gateTrail(i, pl, farDepth8, &out[n], max - n, st);
        /* RenderPlayerItemEffect, after the model: the water shield (< 0) or the attractor's gold shield (> 0, flickers
         * on even frames under 60 left), alpha 0x80 = half */
        const int es = pl->itemEffectState;
        if (es != 0 && pl->effectYMod != 0x0FFFFFFF && n < max && !(es > 0 && es < 0x3C && g_raceOrder[2] != 0) &&
            attached(pl, (int)0xFFFD7000, 0x30 - pl->effectYMod, pl->effectYMod + 0x30, 0x48, -24, farDepth8, &out[n])) {
            if (es < 0) uvRect(&out[n], 0x80, 0xB0, 64, 64, SR_PAGE_MISC00, SR_BLEND_HALF);
            else {
                const int ph = g_itemEffectAnimPhase;
                uvRect(&out[n], (ph & 3) << 6, ((ph - ((ph >> 31) << 2)) >> 2) * 64 & 0xFF, 64, 64, SR_PAGE_MISC01,
                       SR_BLEND_HALF);
            }
            n++, st->shields++;
        }
    }
    n += balloons(farDepth8, out + n, max - n, st); /* RenderHUD: after RenderAllCharacterModels (P13 WP4) */
    /* the racers' shadows */
    for (int i = 0; i < g_numPlayers && n < max; i++) {
        const Player *pl = &g_playerBase[i];
        if ((pl->yOffset == 0 || pl->yOffset == 0x60000) && racerShadow(pl, farDepth8, &out[n])) n++, st->racerShadows++;
    }
    /* pickup shadows (Resort Island .. Reactive Factory), then footprints (outside the post-race camera). Reactive
     * Factory's two emeralds move (a scripted arc): DrawPickupShadows lays their shadows on the ground every frame,
     * before the baked ones (objects 777 and 781: X / Y / Z / visibility at 0xCE84.. and 0xCF94..) */
    n += gradPieces(farDepth8, out + n, max - n, st); /* P12 WP3: Regal Ruin's start-line flags */
    if (g_objectStructArray && g_trackId == TRACK_REACTIVE_FACTORY) {
        static const int at[2] = {0xCE84, 0xCF94};
        for (int k = 0; k < 2 && n < max; k++) {
            const char *obj = (const char *)g_objectStructArray + at[k];
            if (*(const short *)(obj + 12) == -1) continue;
            if (movingShadow(*(const int *)obj << 12, (*(const int *)(obj + 4) + 0x20) << 12, *(const int *)(obj + 8) << 12,
                             0x20, farDepth8, &out[n])) {
                const int w = out[n].x[1] - out[n].x[0] > out[n].x[0] - out[n].x[1] ? out[n].x[1] - out[n].x[0]
                                                                                     : out[n].x[0] - out[n].x[1];
                if ((uint32_t)w > st->movingShadowSize) st->movingShadowSize = (uint32_t)w;
                n++, st->movingShadows++;
            }
        }
    }
    const int shadowFar = nearShadows ? (farDepth8 >> 1) : farDepth8;
    if (g_objectStructArray && g_trackId >= 1 && g_trackId <= 4) {
        for (const PickupShadowItem *it = kShTables[g_trackId]; it->visOff != -1 && n < max; it++) {
            if (*(const short *)((const char *)g_objectStructArray + it->visOff + 2) == -1) continue;
            const int *v = &g_pickupShadowVerts[it->bufIdx * 12];
            /* SubmitGroundShadow's far test: the mean depth of corners 0 and 2 (/ 16) + 12 against the far depth */
            if (groundQuad(v, 3, 20, shadowFar, &out[n])) n++, st->pickupShadows++;
        }
    }
    /* the ground particles (RenderHUD: courses other than Radiant Emerald, after the pickup shadows) */
    if (g_trackId != TRACK_RADIANT_EMERALD)
        for (int i = 0; i < 16 && n < max; i++)
            if (g_renderStateBlock[i] != 0 && splash(&g_particleSlots[i], g_particleAge[i], farDepth8, &out[n]))
                n++, st->splashes++;
    if (g_postRaceCameraMode == 0 && nearShadows < 2) {
        const int *c = g_footShadowCtrl, *v = g_footShadowVerts;
        for (int i = 0; i < 80 && n < max; i++, c += 4, v += 64)
            if (c[3] != 0 && groundQuad(v + 5, 16, 0x1C, shadowFar, &out[n])) n++, st->footprints++;
    }
    return n;
}
