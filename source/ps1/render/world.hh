/*
 * World renderer (P05): a course pack drawn through the GTE into an ordering table. See world.cpp.
 */
#pragma once

#include <stdint.h>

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
    kWdCount
};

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

    /* Draw into the ordering table (its m_table + 1, `buckets` entries) from the primitive buffer `prims` of
     * `words` words. Returns the faces drawn. */
    unsigned draw(const Camera &cam, psyqo::Fragments::ChainEntry *ot, unsigned buckets, uint32_t *prims,
                  unsigned words);

  private:
    const SrCourseInfo *m_info = nullptr;
    const SrPart *m_parts = nullptr;
    const SrVertex *m_pv = nullptr;
    const SrStripFace *m_pf = nullptr;
    const SrDeco *m_decos = nullptr;
    const SrVertex *m_dv = nullptr;
    const SrDecoFace *m_df = nullptr;
    const SrTexRef *m_tref = nullptr;
};

}  // namespace sr

extern volatile uint32_t g_srWorld[sr::kWdCount];
