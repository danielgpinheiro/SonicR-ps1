/*
 * Pack reader (P04-A): the packs tools/ps1/srconv writes (docs/ps1/asset-format.md, gen/srpack.h).
 *
 * A pack is read whole into an arena and used in place: offsets, never pointers. packCheck() proves it before any
 * use: magic, version, kind, size, CRC-32 over the file with the crc field read as zero, the section table (ids in
 * the kind's order, aligned, inside the file), the counts of INFO against the section sizes and every index range
 * (part and decoration vertex / face ranges, face -> texture reference, upload rectangles inside VRAM and outside the
 * framebuffers and the system slot).
 *
 * VRAM uploads must not race the frame's DMA chain (psyqo allows one GPU DMA at a time), so a texture or sky pack is
 * handed to the frame loop: packUpload() from the loader, packService() at the start of frame(), which waits
 * for the previous chain, uploads, and (TEST build) reads the rectangles back and CRCs them.
 *
 * The loader waits with `co_await packUpload(pack, row)`: packService() resumes it through psyqo's kernel callback
 * queue. Never with `co_await gpu().delay()` followed by a blocking call: psyqo's GPU::pumpCallbacks() erases an
 * expired timer only after its callback returns, so a coroutine resumed by a timer that then blocks (any
 * readSectorsBlocking / uploadToVRAM pumps callbacks) is resumed a second time by the same timer while it runs
 * (found here: a corrupt CD read, then a CD abort).
 */
#pragma once

#include <stdint.h>

#include <coroutine>

#include <psyqo/gpu.hh>

namespace sr {

enum PackStatus : uint32_t {
    kPkAbsent = 0,   /* not on the disc */
    kPkOk = 1,
    kPkRead,         /* the CD read failed */
    kPkRoom,         /* larger than the arena */
    kPkMagic,        /* magic, version or kind */
    kPkSize,         /* header size vs the directory entry, or not whole sectors */
    kPkCrc,
    kPkTable,        /* section table: order, alignment, range */
    kPkCounts,       /* INFO counts vs section sizes, or an index out of range */
};

/* Load evidence, one row per load of the boot test (g_srLoad[row][word]). */
enum LoadWord : unsigned {
    kLdStatus,     /* PackStatus */
    kLdBytes,      /* file size */
    kLdReadVbl,    /* vertical blanks spent reading from the CD */
    kLdCheckVbl,   /* ... checking (CRC and tables) */
    kLdUploadVbl,  /* ... uploading to VRAM (texture and sky packs) */
    kLdVramCrc,    /* TEST build: CRC-32 of the uploaded rectangles read back from VRAM, in pack order */
    kLdArenaMost,  /* course arena high-water mark after this load */
    kLdCount
};
constexpr unsigned kLoadRows = 3;

uint32_t crc32(const uint8_t *data, uint32_t size, uint32_t crc = 0);

PackStatus packCheck(const uint8_t *pack, uint32_t fileSize, uint16_t kind);

/* Section by id, or null; *size gets its size. The pack must have passed packCheck. */
const uint8_t *packSection(const uint8_t *pack, uint32_t id, uint32_t *size);

/* Loader side: hand a checked texture / sky pack to the frame loop and wait until it is in VRAM. */
struct PackUploadAwaiter {
    bool await_ready() const;
    void await_suspend(std::coroutine_handle<> handle);
    void await_resume() {}
};
PackUploadAwaiter packUpload(const uint8_t *pack, unsigned row);

/* Frame side: call once at the start of frame(), before anything is chained. */
void packService(psyqo::GPU &gpu);

}  // namespace sr

extern volatile uint32_t g_srLoad[sr::kLoadRows][sr::kLdCount];
