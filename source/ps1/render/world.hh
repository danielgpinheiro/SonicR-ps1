/*
 * World renderer (P05): a course pack drawn through the GTE into an ordering table. See world.cpp.
 */
#pragma once

#ifndef SR_TREE_DEPTH
#define SR_TREE_DEPTH 7 /* D63: 6 left Ruin's 992 objects 16 a leaf; 7 = 8 a leaf: candidates 483 -> 378, CPU -3 */
#endif

#include <stdint.h>

#include "srbuild.h"

#include <psyqo/fragments.hh>

#include "../gen/poses.h"
#include "../gen/srpack.h"

namespace sr {

/* Evidence words, one frame's counts (g_srWorld[word]); the runner reads them from the map. */
enum WorldWord : unsigned {
    kWdObjects,    /* parts + decorations tested */
    kWdDrawnObj,   /* ... that passed the sphere test */
    kWdFaces,      /* faces submitted */
    kWdFlat,       /* ... of them flat-textured (2Ch) */
    kWdBack,       /* faces culled as back faces */
    kWdFar,        /* faces skipped: a vertex past the far distance */
    kWdNear,       /* faces with a vertex nearer than the near limit (clip path) */
    kWdBig,        /* faces too large for the GPU (clip path) */
    kWdDropped,    /* objects dropped: the primitive buffer was full (must stay 0) */
    kWdWords,      /* primitive buffer words used */
    kWdWordsMost,  /* ... the most of any frame */
    kWdPose,       /* the pose drawn */
    kWdSplit,      /* faces split for perspective (clip path) */
    kWdSlowPrims,  /* primitives the clip path emitted */
    kWdClipDrop,   /* clip-path pieces dropped: still too large at the deepest split, or no room */
    kWdCells,      /* clip-path pieces visited */
    kWdRotated,    /* rotating decorations drawn (the game's mode 2) */
    kWdGridBlocks, /* ground-grid blocks (4 x 4 tiles) that passed the sphere test */
    kWdGridTiles,  /* ground-grid tiles submitted (all of them in the farthest bucket, behind the track) */
    kWdGridSlow,   /* ground-grid tiles that took the clip path */
    kWdGridCells,  /* ... the clip-path pieces they visited */
    kWdHorizon,    /* backdrop: horizon line (screen y, + 0x8000) */
    kWdScroll,     /* backdrop: panorama scroll (0..1663, 1/256 of a strip) */
    kWdBackPrims,  /* backdrop primitives: sky rectangle and strips, water quads, water fill */
    kWdFogged,     /* distance fade: faces drawn with faded colours */
    kWdBandRows,   /* ... screen rows under the semi-transparent band */
    kWdFade,       /* ... the variant drawn (1 cull at the fog end, 2 + colours, 3 + band) */
    kWdEasy,       /* faces drawn by the lean loops (objects wholly inside every limit, WP9) */
    kWdImpostors,  /* whole decorations drawn as their impostor (P05d) */
    kWdCount
};

struct WorldCtx; /* world.cpp: one frame's drawing state */
struct ViewCfg;  /* render/view.hh: per-view split-screen overrides (null in single player) */

struct Camera {
    int32_t x, y, z;
    int16_t m[9]; /* rows x, y, z of the game's view matrix (4.12); y as the game has it (up) */
    int32_t far8; /* the far distance in world units: farClip * 8 * percent / 100 */
};

void cameraFromPose(Camera &cam, const SrPose &pose, unsigned farPercent);

class World {
  public:
    bool bind(const uint8_t *pack); /* a course pack that passed packCheck */
    bool bound() const { return m_info != nullptr; }
    /* The sky panorama in VRAM (a sky pack that passed packCheck and was uploaded): its page, CLUT and the colour
     * of texel (0, 0), which the game stretches over the sky above the strips and tints for the water fill. */
    void setSky(const uint8_t *skyPack);
#if SR_GAME
    /* The same from what a streamed load kept (P08, game/sr_course.c): VRAM place, CLUT, texel (0, 0)'s index and a
     * histogram of every 4th texel's index */
    void setSkyStats(unsigned x, unsigned y, unsigned clutX, unsigned clutY, uint8_t texel0, const uint16_t *clut,
                     const uint16_t *hist);
#endif

    /* Draw into the ordering table (its m_table + 1, `buckets` entries) from the primitive buffer `prims` of
     * `words` words. `view` is null in single player (320 x 240, shipped defaults). Returns the faces drawn. */
    unsigned draw(const Camera &cam, psyqo::Fragments::ChainEntry *ot, unsigned buckets, uint32_t *prims,
                  unsigned words, const ViewCfg *view = nullptr);

  private:
    unsigned drawGrid(const Camera &cam, WorldCtx &w);
    unsigned drawBackdrop(const Camera &cam, WorldCtx &w);
    static uint32_t gridOnSp(void *args);     /* P16 phase 1: drawGrid on the scratchpad stack */
    static uint32_t backdropOnSp(void *args); /* P16 phase 1: drawBackdrop on the scratchpad stack */
    void drawPieces(const Camera &cull, const Camera &cam, WorldCtx &w, const SrDeco &d);
    bool drawImpostor(const Camera &cam, WorldCtx &w, const SrDeco &d, unsigned i, int32_t impZ, int32_t hyst);
    void buildCells();
    /* object k's cull sphere (centre, radius; radius 0xFFFF = hidden): the part's origin, a static decoration's
     * position, a rotating one's pivot (as draw() tests them) */
    void objectSphere(unsigned k, int32_t *s) const;

    const SrCourseInfo *m_info = nullptr;
    const SrPart *m_parts = nullptr;
    const SrVertex *m_pv = nullptr;
    const SrStripFace *m_pf = nullptr;
    const SrDeco *m_decos = nullptr;
    const SrVertex *m_dv = nullptr;
    const SrDecoFace *m_df = nullptr;
    const SrDecoCluster *m_dcl = nullptr; /* pieces of the large static decorations (DCLU) */
    const SrTexRef *m_tref = nullptr;
    const SrGridInfo *m_grid = nullptr; /* null on Radiant Emerald */
    const uint8_t *m_gvis = nullptr;
    const SrTexRef *m_gtrf = nullptr;
    const uint8_t *m_tmap = nullptr;
    const SrGridLod *m_glod = nullptr; /* the ground LOD page (pack 6): far blocks as one quad; null = every tile */
    /* impostors (P05d): the page, the records, the views, one byte per decoration (0xFF none); null = none */
    const SrImpInfo *m_impi = nullptr;
    const SrImpostor *m_impo = nullptr;
    const SrImpView *m_impv = nullptr;
    const uint8_t *m_impx = nullptr;
    uint32_t m_gridBlocks[32] = {};     /* bit b of word r: 4 x 4-tile block (r, b) holds a tile that is drawn */
    /* Coarse object cells (P05b): the parts and decorations by the cell of their cull centre on an 8 x 8 grid over
     * the course, each cell bounded by a sphere that holds its objects' spheres for objectVisible's tests. A cell
     * that fails the test holds no object that passes, so its objects are not tested (built by bind; off when the
     * course has no object; a course pack holds at most kMaxCellObjects). Index k < nparts is part k, else decoration k - nparts. */
    static constexpr unsigned kMaxCellObjects = 1024;
    /* D63: the object tree (buildCells): at most kTreeDepth levels below the root, leaves of about kTreeLeaf objects */
    static constexpr unsigned kTreeDepth = SR_TREE_DEPTH, kTreeLeaf = 8;
    unsigned m_treeDepth = 0;
    bool m_cellsOn = false;
    uint32_t m_impOn[2][kMaxCellObjects / 32] = {}; /* decoration k drawn as its impostor last time, per view (hysteresis) */
    unsigned m_objects = 0;             /* parts and decorations not hidden (the `objects` counter) */
    uint16_t m_cellIdx[kMaxCellObjects] = {};          /* the objects in the tree's order */
    int32_t m_cellSphere[(2u << kTreeDepth) - 1][4] = {}; /* per node: x, y, z, radius (world units; -1 empty) */
    /* The rotating decorations (P12 WP2): the game moves some pivots (Reactive Factory's emeralds, the bobbing
     * boxes), so the cells and cullBits, which see the pack's pivot, are corrected at the live one each frame. */
    static constexpr unsigned kMaxRot = 96;
    uint16_t m_rot[kMaxRot] = {};
    unsigned m_nrot = 0;
    bool m_sky = false;
    uint32_t m_skyTpage = 0, m_skyClut = 0; /* GP0 texpage attribute and CLUT word, in the high halves */
    uint32_t m_skyColour = 0, m_fillColour = 0; /* GP0 colours: texel (0, 0); texel (0, 0) x the water fill tint */
    uint32_t m_horizon = 0x808080;      /* the distance fade's horizon tone (GP0 colour) */
    uint16_t m_waterScroll[5] = {};     /* the game's g_waterScrollA..E (render_track_d3d.c) */
};

}  // namespace sr

extern volatile uint32_t g_srWorld[sr::kWdCount];
