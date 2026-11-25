"""srconv: the single definition of every pack structure (P04-A).

A pack is one file the console reads into RAM and uses in place:

  header        32 bytes  (PackHeader)
  section table nsec x 12 bytes (SectionEntry), right after the header
  sections      each aligned to 4 bytes, in table order
  padding       zeros up to a multiple of 2,048 bytes (one CD sector)

All values little-endian. Offsets are from the start of the file, never pointers. The CRC-32 (zlib's) covers
the whole padded file with the crc field read as zero. `header_c()` writes source/ps1/gen/srpack.h from the
same tables, and `doc_tables()` the tables of docs/ps1/asset-format.md.
"""
import struct
import zlib

VERSION = 14  # 14: the menu racer packs CHM<n>.PAK, frame map FMAP (P13 WP1); 13: gradient-strip faces GRDF in the course pack (P12 WP3); 12: course-page particle frames SPRT in the course pack (P12 WP2); 11: ring doors DOOR / DORF in the course pack (P12c, plan D44); 10: texture animations TANM / TANS in the texture pack (P12b, plan D42); 9: ground LOD page 4-bit, HUD atlas in the texture pack (P08); 2: track part vertices are world positions (P05); 3: ground grid sections (P05); 4: TexRef in GP0 word order (P05 WP9); 5: decoration clusters (P05 WP9); 6: ground LOD page (P05b); 7: impostors (P05d); 8: CourseInfo.nsrcdv (P06)
MAGIC = b"SRPK"
SECTOR = 2048
CRC_OFFSET = 16    # PackHeader.crc

KIND_COURSE = 1     # geometry + logic data of one course (all variants)
KIND_TEX = 2        # VRAM uploads of one course variant (normal / snow) + ground-tile key mask
KIND_SKY = 3        # one sky image (course x time of day x weather)
KIND_CHAR = 4       # one racer: limbs, vertices, faces, 15-bit lighting table, animation frames (P08)
KIND_UI = 5         # the front end's page directory of one language (or the language-free set), P11: the pages
                    # follow it in the same file, each a KIND_TEX pack starting on a sector

# (name, struct format, field names, comment) -- every record type of every pack.
RECORDS = {
    # --- racer pack (P08) ---
    "CharInfo": ("<BBHHHHHHhhhH", ["chr", "flags", "nlimbs", "nverts", "nfaces", "nentries", "nanims", "usedw",
                                   "bx", "by", "bz", "reserved"],
                 "flags bit1 (P13): a menu pack CHM<n>.PAK: lighting row 0 only (nverts colours), no ANIM, only the frames FMAP names (character select's poses); flags bit0: frames are int32, 24 bytes an entry (a source file the game reads as little-endian garbage: Egg Robo's MRAN13/14); else 9 bytes an entry, six 12-bit fields from bit 0: x - bx, y - by, z - bz, then the three angles; nentries = animation entries (one per limb per frame, the game's g_animFrameData rows); usedw = 4-byte words up to the end of the last section (the console reads no more)"),
    "CharLimb": ("<HHHH", ["vfirst", "vcount", "ffirst", "fcount"],
                 "the limb's vertices and faces (triangles, then quads, as the game stores them), in the racer's own index space"),
    "CharVertex": ("<hhhH", ["x", "y", "z", "reserved"], "model position (the file's shorts)"),
    "CharFace": ("<HHHHBBBBBBBBBBH", ["v0", "v1", "v2", "v3", "u0", "t0", "u1", "t1", "u2", "t2", "u3", "t3",
                                      "page", "flags", "reserved"],
                 "the game's face slots 0x20..0x26 (triangles C B A A, quads D C B A) as racer vertex indices; u / t = the UV bytes in the same slot order; page 0 = PLAYER00, 1 = PLAYER01 after RemapCharacterTpages (track_init.c); flags = the game's byte 0x2E ((file flags * 2) | quad)"),
    "CharAnim": ("<HH", ["first", "count"], "one animation file: its first entry and entries, in load order"),

    "PackHeader": ("<4sHHHHII12x", ["magic", "version", "kind", "nsec", "flags", "size", "crc"],
                   "32 bytes; flags: kind-specific"),
    "SectionEntry": ("<4sII", ["id", "offset", "size"], "12 bytes"),
    # --- course pack ---
    "CourseInfo": ("<BBHHHHHHHHHH", ["course", "flags", "nparts", "ndecs", "npvtx", "npfac", "ndvtx", "ndfac",
                                     "ntref", "nsubs", "nblocks", "nsrcdv"],
                   "flags bit0: vertex colours are replaced at load (Radiant Emerald); bit1: vertex and flat colours are baked for the GPU (P12, D41: TXMT, srconv/txm.py); nsrcdv = the decoration vertices of the source file (clusters copy shared ones: ndvtx can be more), which the game's loader counts (3 Random() draws each on Radiant Emerald)"),
    "Part": ("<iiiHHHHHHHH", ["ox", "oy", "oz", "radius", "vfirst", "vcount", "ffirst", "fcount", "sfirst",
                              "scount", "txm"],
             "track part; origin in game axes (z negated): the cull centre, its vertices are world positions; index order = the file's (the logic indexes parts); txm = its two entries in TXMT (P12, D41): low byte A, high byte B, a vertex with rgb bit 15 maps through B"),
    "Vertex": ("<hhhH", ["x", "y", "z", "rgb"],
               "local position in game axes (z negated) + 15-bit colour r|g<<5|b<<10 (clamped byte >> 3, or the GPU colour baked by srconv/txm.py: P12, D41); a track part vertex's bit 15 picks its part's TXMT entry B"),
    "StripFace": ("<HBBH", ["tref", "flags", "txm", "flat"],
                  "track face f of a part uses vertices 2f, 2f+1, 2f+3, 2f+2 (slots 0..3); "
                  "flags bits 0-2 = the file's, bit 7 = flat: the four colours differ by at most 16 of 255 per "
                  "channel, `flat` = their mean as 15-bit colour (0 when not flat); `txm` = its part's entry in "
                  "TXMT (P12, D41: a flat face's colour maps through it)"),
    "Deco": ("<iiiiiihhhHHHHHHHHH", ["px", "py", "pz", "kx", "ky", "kz", "rx", "ry", "rz", "radius",
                                     "vfirst", "vcount", "ffirst", "ntris", "nquads", "flags", "cfirst", "ccount"],
             "decoration: position and pivot in game axes (z negated), rotation rx yaw / ry pitch / rz roll as the "
             "game holds it (4096 a turn); flags bits 8-15 = its entry in TXMT (P12, D41); flags bit1 = drawn from GRDF, not by the world (P12 WP3); flags bit0 = rotating (the game's mode 2: vertices = L(yaw, pitch, roll) "
             "local + pivot, culled at the pivot; else pivot + local, culled at the position); ccount clusters from "
             "DCLU[cfirst] (0: none; then faces and vertices are in the file's order)"),
    "DecoCluster": ("<hhhHHHHH", ["cx", "cy", "cz", "radius", "vfirst", "vcount", "ffirst", "nfaces"],
                    "a piece of a large static decoration: sphere centre (local, as the vertices) and radius "
                    "bounding its vertices; vertices vfirst.. and faces ffirst.., both relative to the "
                    "decoration's; its faces use only its vertices (a vertex two pieces share is stored twice)"),
    "DecoFace": ("<BBBBHBB", ["i0", "i1", "i2", "i3", "tref", "flags", "hi"],
                 "vertex indices (relative to the decoration, 9 bits: low byte here, bit 8 in `hi` bit k for "
                 "index k) in the game's slot order +0x20..+0x26; triangles repeat index 2 in slot 3; "
                 "flags = the file's low 7 bits, bit 7 = quad"),
    "TexRef": ("<BBHBBHBBBB", ["u0", "v0", "clut", "u1", "v1", "tpage", "u2", "v2", "u3", "v3"],
               "UVs per slot (inclusive texels), in GP0 word order: word 0 = slot 0's UV + the CLUT word, word 1 = "
               "slot 1's UV + the texpage attribute (x/64, y/256, depth), word 2 = slots 2 and 3"),
    "GridInfo": ("<iiiiHH", ["x0", "z0", "sx", "sz", "rgb", "reserved"],
                 "ground grid (RenderPlayfieldGridD3D): corner (x0, z0) and the step of one tile along x and z, "
                 "1/16 world units (game axes, the game's floats rounded); tile (row r, column c) spans x0 + c sx "
                 ".. + sx, z0 + r sz .. + sz at y = 0, its tile number TMAP[r * 256 + c], c and r < 128; rgb = the "
                 "game's grid colour (0xE0 grey, 15-bit)"),
    "GridLod": ("<HHHH", ["tpage", "clut", "x", "y"],
                "ground LOD page (P05b): texpage attribute (4-bit since P08: CLUT word + cell (v >> 6) * 4 + (u >> 6)) "
                "and CLUT word; its VRAM position. Tile (column "
                "c, row r) is texels (2c .. 2c + 1, 2r .. 2r + 1); index 0 is transparent (tile not drawn)"),
    "ImpInfo": ("<HHHH", ["tpage", "count", "x", "y"],
                "impostor page (P05d, plan D22): texpage attribute (4-bit), impostors, its VRAM position"),
    "Impostor": ("<HHHHHBB", ["deco", "zx", "depth", "clut", "vfirst", "nviews", "reserved"],
                 "a far whole static decoration drawn as one quad: decoration index; zx = the depth (world units) "
                 "from which it is at most 48 pixels across, the switch is max(zx, the runtime's share of the far "
                 "distance); depth = the picture's depth D (a texel is D / cz pixels at depth cz); its CLUT word (16 "
                 "colours, index 0 transparent); views vfirst.. (1, 4 or 8): the eye's yaw sector k of 8 around the "
                 "decoration (0 +z, 2 +x, 4 -z, 6 -x, the nearest direction, boundaries at |dx| / |dz| = 106 / 256) "
                 "uses view k % nviews"),
    "ImpView": ("<BBBBbb", ["u", "v", "w", "h", "ox", "oy"],
                "one view: texels u .. u + w - 1, v .. v + h - 1 of the impostor page; (ox, oy) = its top-left corner "
                "in texels from the decoration's cull centre on screen (x right, y down)"),
    "Sub": ("<iii", ["x", "z", "ny"], "hidden-object sub-entry exactly as the game stores it: X, Z, -Y"),
    # --- UI pack (P11) ---
    "UiInfo": ("<BBH", ["lang", "npages", "reserved"],
               "lang 0 = the language-free set (UI.PAK), 1..5 = ENG, FRE, GER, ITA, SPA (UI_<LANG>.PAK)"),
    "UiEntry": ("<HBBII", ["page", "depth", "flags", "offset", "size"],
                "page = index in gen/srui.h's page table; depth 4, 8 or 16 (a picture); flags bit0 = tint page (no "
                "CLUT in the pack: the console writes the game's tint ramp); offset / size = its KIND_TEX pack in "
                "this file (sector-aligned)"),
    # --- texture pack ---
    "TexInfo": ("<BBHHH", ["course", "variant", "nrects", "ntiles", "reserved"],
                "variant 0 normal, 1 snow"),
    "Rect": ("<HHHHI", ["x", "y", "w", "h", "offset"],
             "VRAM upload: w x h halfwords at (x, y), pixel data at offset (from the start of the pack)"),
    "DoorGroup": ("<BBHHH", ["item", "state", "first", "count", "reserved"],
                  "P12c (plan D44): one group of ring doors (tools/ps1/srconv/doors.py): its item (g_itemStateTable row, "
                  "activeFlag 0 = collected = the door opens), its opening counter (game/sr_course.c s_doorState: "
                  "0 g_animStateC8, 1 D0, 2 E0, 3 E4, 4 g_menuAnimY), its first DoorFace and count"),
    "DoorFace": ("<HBBHHHH", ["face", "kind", "deco", "t0", "t1", "t2", "t3"],
                 "P12c: one face of a ring door: its index in PFAC (deco 0) or DFAC (deco 1); kind 0 = a quadrant "
                 "(t0 closed, t1-t3 the opening's steps 1-3 by the counter), 1 = the ring sign (t0 closed, t1 / t2 "
                 "the blink's two phases by g_animFrameCounter / 4, t3 = t0); t* index TREF"),
    "GradVert": ("<HHHHBBBB", ["deco", "vert", "u", "v", "r", "g", "b", "pad"],
                 "P12 WP3: one slot of a face the game textures with the gradient strips (Regal Ruin's start-line "
                 "flags): decoration index, the slot's vertex in it, the UV the game writes (texels of the character "
                 "page, strips at v 240-254, u 16 a strip), the file's vertex colour (before the weather's add); three "
                 "records a triangle, in slot order"),
    "Sprite": ("<BBBBH", ["page", "u", "v", "size", "tref"],
               "P12 WP2: one frame of a particle on a course page (course.SPRITES): the game's page and the frame's "
               "top-left texel (u, v), size x size texels; tref indexes TREF (its UVs and VRAM place)"),
    "TexAnim": ("<BBBBHHHH", ["desc", "steps", "first", "reserved", "dx", "dy", "w", "h"],
                "P12b (plan D42): one piece of a texture animation (tools/ps1/srconv/texanim.py): the game's "
                "descriptor (g_animDescTable row), its step count, its first TexAnimStep; the cell the faces sample, "
                "w x h halfwords at (dx, dy), which the console overwrites with the step's frame when the step changes"),
    "TexAnimStep": ("<HH", ["sx", "sy"], "the frame of one step of a piece: w x h halfwords at (sx, sy)"),
    # --- sky pack ---
    "SkyInfo": ("<BBBBHHHH", ["course", "tod", "weather", "reserved", "x", "y", "clut_x", "clut_y"],
                "half-resolution 832x64, 8-bit: four 256x64 panels stacked at (x, y + 64p); CLUT 256 entries"),
}

# Sections: id -> (record or None for raw bytes, description)
SECTIONS = {
    KIND_COURSE: [
        ("INFO", "CourseInfo", "counts"),
        ("PART", "Part", "track parts"),
        ("PVTX", "Vertex", "track part vertices"),
        ("PFAC", "StripFace", "track faces as strips"),
        ("DECO", "Deco", "decorations"),
        ("DVTX", "Vertex", "decoration vertices"),
        ("DFAC", "DecoFace", "decoration triangles and quads"),
        ("DCLU", "DecoCluster", "pieces of the large static decorations (each culled on its own)"),
        ("TREF", "TexRef", "texture references (VRAM positions final)"),
        ("SUBS", "Sub", "hidden-object sub-entries"),
        ("POSN", None, "the seven position sections: 7 x u32 count, then the int32 triples as the game stores "
                       "them (sections 1-6: X, Y, -Z; section 3 >> 12; section 7: s0, -s1, s2)"),
        ("TERR", None, "the .TER file, byte for byte"),
        ("TMAP", None, "the .MAP tile map, byte for byte (65,536)"),
        ("AIDT", None, "the AISTUFF file as LoadAI leaves it in memory (sections 1 and 2 byte-swapped)"),
        ("GRID", "GridInfo", "the ground grid (not on Radiant Emerald)"),
        ("GVIS", None, "120 bytes: tile t is drawn when byte t != 0 (the game's g_gridColorTable row)"),
        ("GTRF", "TexRef", "120 texture references, tile t: its cell t % 64 of ground page t / 64, its CLUT"),
        ("GLOD", "GridLod", "the ground LOD page: far blocks of 4 x 4 tiles drawn as one quad (the texture pack "
                            "uploads it; 4-bit, CLUT + cell (v >> 6) * 4 + (u >> 6), P08)"),
        ("TXMT", None, "P12 (D41): u32 n, then n entries (r, g, b: the mean opaque source texel, 8-bit) for "
                       "each texture variant in turn (normal, then snow): what the tint maps through"),
        ("IMPI", "ImpInfo", "the impostor page (only when the course has impostors; the texture pack uploads it)"),
        ("IMPO", "Impostor", "impostors, by decoration index"),
        ("IMPV", "ImpView", "impostor views"),
        ("IMPX", None, "one byte per decoration: its impostor, 0xFF none (padded to 4)"),
        ("DOOR", "DoorGroup", "P12c: the ring doors' groups (absent when the course has none)"),
        ("DORF", "DoorFace", "P12c: their faces, in group order"),
        ("SPRT", "Sprite", "P12 WP2: the particles' frames on course pages (absent when the course has none)"),
        ("GRDF", "GradVert", "P12 WP3: the faces drawn from the gradient strips (absent when the course has none)"),
        ("ENVM", None, "P11: the results' trophies (env models 1-6, srconv envmap.trophies_section): only in the "
                       "results packs RES<n>.PAK"),
    ],
    KIND_TEX: [
        ("INFO", "TexInfo", "counts"),
        ("RECT", "Rect", "VRAM uploads"),
        ("PIXL", None, "pixel data of the uploads"),
        ("KEYM", None, "ground-tile key mask: 120 tiles x 32 rows x 32 bits (bit x of row y = key green)"),
        ("TANM", "TexAnim", "P12b: the course's texture animation pieces (absent when it has none)"),
        ("TANS", "TexAnimStep", "P12b: their steps, in piece order"),
    ],
    KIND_CHAR: [
        ("INFO", "CharInfo", "counts"),
        ("LIMB", "CharLimb", "limbs"),
        ("CVTX", "CharVertex", "vertices"),
        ("CFAC", "CharFace", "faces"),
        ("LGHT", None, "lighting: 32 heading directions x nverts 15-bit colours (r | g << 5 | b << 10 of the GRD bytes >> 3), direction-major as the GRD file"),
        ("ANIM", "CharAnim", "animation files"),
        ("FRAM", None, "nentries x (x, y, z, three angles): 9 bytes of 12-bit fields, or 6 x int32 when INFO flags bit0"),
        ("FMAP", None, "P13: a menu pack's (INFO flags bit1) frame map: one uint16 per frame of the full pack, the frame's place in FRAM here (0xFFFF = not kept); absent in a full pack"),
    ],
    KIND_UI: [
        ("INFO", "UiInfo", "language and page count"),
        ("UDIR", "UiEntry", "the pages; each is a KIND_TEX pack later in the file (its rectangles at most 16 KiB)"),
    ],
    KIND_SKY: [
        ("INFO", "SkyInfo", "position"),
        ("PIXL", None, "832x64 indices as four 256x64 panels (128 halfwords a row), then the 256-entry CLUT"),
    ],
}


def size(rec):
    return struct.calcsize(RECORDS[rec][0])


def pack_rec(rec, **kw):
    fmt, names, _ = RECORDS[rec]
    return struct.pack(fmt, *[kw.get(n, 0) for n in names])


def pack_many(rec, rows):
    fmt, names, _ = RECORDS[rec]
    s = struct.Struct(fmt)
    return b"".join(s.pack(*[r.get(n, 0) for n in names]) for r in rows)


def unpack_many(rec, data):
    fmt, names, _ = RECORDS[rec]
    s = struct.Struct(fmt)
    return [dict(zip(names, s.unpack_from(data, o))) for o in range(0, len(data), s.size)]


def build(kind, sections, flags=0):
    """sections: list of (id, bytes) in the order of SECTIONS[kind] (missing ids allowed)."""
    order = [s[0] for s in SECTIONS[kind]]
    ids = [s[0] for s in sections]
    assert ids == [i for i in order if i in ids], f"section order {ids}"
    n = len(sections)
    off = size("PackHeader") + n * size("SectionEntry")
    table, body = [], b""
    for sid, data in sections:
        off_al = (off + 3) & ~3
        body += b"\0" * (off_al - off)
        table.append(pack_rec("SectionEntry", id=sid.encode(), offset=off_al, size=len(data)))
        body += data
        off = off_al + len(data)
    total = (off + SECTOR - 1) // SECTOR * SECTOR
    hdr = pack_rec("PackHeader", magic=MAGIC, version=VERSION, kind=kind, nsec=n, flags=flags, size=total, crc=0)
    blob = bytearray(hdr + b"".join(table) + body + b"\0" * (total - off))
    crc = zlib.crc32(bytes(blob)) & 0xFFFFFFFF
    struct.pack_into("<I", blob, CRC_OFFSET, crc)
    return bytes(blob)


def parse(blob):
    """-> (header dict, {id: bytes}); raises on any inconsistency."""
    h = unpack_many("PackHeader", blob[:32])[0]
    if h["magic"] != MAGIC or h["version"] != VERSION:
        raise ValueError(f"bad magic/version {h['magic']} {h['version']}")
    if h["size"] != len(blob) or len(blob) % SECTOR:
        raise ValueError(f"size {h['size']} vs file {len(blob)}")
    z = bytearray(blob)
    struct.pack_into("<I", z, CRC_OFFSET, 0)
    if zlib.crc32(bytes(z)) & 0xFFFFFFFF != h["crc"]:
        raise ValueError("CRC mismatch")
    secs = {}
    for e in unpack_many("SectionEntry", blob[32:32 + 12 * h["nsec"]]):
        sid = e["id"].decode()
        if e["offset"] & 3 or e["offset"] + e["size"] > len(blob):
            raise ValueError(f"section {sid} out of range")
        secs[sid] = blob[e["offset"]:e["offset"] + e["size"]]
    return h, secs


# ---------------------------------------------------------------- generated header / document
CTYPES = {"i": "int32_t", "I": "uint32_t", "h": "int16_t", "H": "uint16_t", "b": "int8_t", "B": "uint8_t"}


def _fields(rec):
    fmt, names, _ = RECORDS[rec]
    out, i, pad = [], 0, 0
    for ch in [c for c in _expand(fmt[1:])]:
        if ch == "x":
            if out and out[-1][1].startswith(f"pad{pad - 1}["):
                n = out[-1][2] + 1
                out[-1] = ("uint8_t", f"pad{pad - 1}[{n}]", n)
            else:
                out.append(("uint8_t", f"pad{pad}[1]", 1))
                pad += 1
        elif ch == "4s":
            out.append(("char", names[i] + "[4]", 4))
            i += 1
        else:
            out.append((CTYPES[ch], names[i], struct.calcsize("<" + ch)))
            i += 1
    return out


def _expand(f):
    out, num = [], ""
    for c in f:
        if c.isdigit():
            num += c
        elif c == "s":
            out.append(num + "s")
            num = ""
        else:
            out.extend([c] * int(num or 1))
            num = ""
    return out


def header_c():
    L = ["/* Generated by tools/ps1/srconv/srconv.py header -- do not edit. Pack format of docs/ps1/asset-format.md. */",
         "#pragma once", "#include <stdint.h>", "",
         f"#define SRPK_VERSION {VERSION}", "#define SRPK_MAGIC 0x4b505253u /* 'SRPK' */",
         f"#define SRPK_SECTOR {SECTOR}",
         f"#define SRPK_KIND_COURSE {KIND_COURSE}", f"#define SRPK_KIND_TEX {KIND_TEX}",
         f"#define SRPK_KIND_SKY {KIND_SKY}", f"#define SRPK_KIND_CHAR {KIND_CHAR}",
         f"#define SRPK_KIND_UI {KIND_UI}", "",
         "#define SRPK_ID(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)",
         ""]
    for rec, (fmt, names, com) in RECORDS.items():
        L.append(f"/* {com} */")
        L.append(f"struct Sr{rec} {{")
        for t, n, _ in _fields(rec):
            L.append(f"    {t} {n};")
        L.append("};")
        L.append(f"static_assert(sizeof(struct Sr{rec}) == {size(rec)}, \"Sr{rec}\");")
        L.append("")
    L.append("/* Section ids of each kind in file order (a pack may leave one out, never reorder them). */")
    for kind, secs in SECTIONS.items():
        name = {KIND_COURSE: "Course", KIND_TEX: "Tex", KIND_SKY: "Sky", KIND_CHAR: "Char", KIND_UI: "Ui"}[kind]
        ids = ", ".join("SRPK_ID('%s', '%s', '%s', '%s')" % tuple(s[0]) for s in secs)
        L.append(f"#define SRPK_NSEC_{name.upper()} {len(secs)}")
        L.append(f"static const uint32_t srpkSections{name}[{len(secs)}] = {{{ids}}};")
    L.append("")
    return "\n".join(L)


def doc_tables():
    L = []
    for rec, (fmt, names, com) in RECORDS.items():
        L.append(f"**{rec}** ({size(rec)} bytes) — {com}")
        L.append("")
        L.append("| Field | Type |")
        L.append("|---|---|")
        for t, n, _ in _fields(rec):
            L.append(f"| `{n}` | `{t}` |")
        L.append("")
    for kind, secs in SECTIONS.items():
        name = {KIND_COURSE: "course", KIND_TEX: "texture", KIND_SKY: "sky", KIND_CHAR: "racer", KIND_UI: "UI"}[kind]
        L.append(f"**Sections of a {name} pack (kind {kind})**")
        L.append("")
        L.append("| Id | Record | Content |")
        L.append("|---|---|---|")
        for sid, rec, d in secs:
            L.append(f"| `{sid}` | {rec or 'bytes'} | {d} |")
        L.append("")
    return "\n".join(L)
