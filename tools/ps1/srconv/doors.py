"""srconv: the ring doors (P12c WP2, plan D44).

Every course has doors that open for 20 or 50 rings (Resort Island's Emerald door, ...). The game's logic opens
them (player_movement.c CollectibleCollision: the rings are taken, the collision masks swapped, the item's
activeFlag cleared); the drawing is a texture change. InitAnim* (track_anim_init.c) registers the door objects'
faces on the course's extra page (g_tpageExtra):

- RegisterAnimatedQuadrants (RegisterQuadBlock): the faces whose UVs all lie in one of four 64x64 quadrants
  ((0,0), (64,64), (64,128), (0,192)), each corner's offset in it kept;
- RegisterAnimatedGeometry (ScanAnimatedObject): the ring signs, u in 16..63 and v in one of two 24-texel bands
  (mode 0x32, 50 rings: v 80 or 144; mode 0x14, 20 rings: v 104 or 168), each corner's offset in it kept.

Once the door's item is collected, AnimateTrackGeometry (camera_per_track.c) writes UV = offset + table: pass 2
moves the quadrants to the open picture in three steps (s_animOffPass2[1..3], one per even frame; the group's state
counter counts them), pass 1 blinks the signs between two pictures (s_animOffPass1[g_animFrameCounter / 4]).

Under D26 the console keeps no face lists, so nothing is registered and the doors stayed closed (P12b's play-test).
The console does the same by switching texture references: this module makes, for every registered face, a face
per step with the step's UVs (they join the course's texture blocks, so the open pictures reach the atlas); the
course pack's DOOR / DORF tables give each face its closed TexRef and its step TexRefs, and game/sr_course.c
sr_courseDoors writes the one the game's state selects before the world is drawn.

Everything is read from the game's source (the single definition), as texanim.py does.
"""
import os
import re

import texanim as A

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "..", "..", "source", "sdl", "src")
NAMES = {1: "Island", 2: "City", 3: "Ruin", 4: "Factory", 5: "Emerald"}
OBJ_STRIDE = 0x44
# the state counters AnimateTrackGeometry is given (UpdateTrackWorld_*), as the console names them (game/sr_course.c
# s_doorState): the index is what the pack stores
STATES = ["g_animStateC8", "g_animStateD0", "g_animStateE0", "g_animStateE4", "g_menuAnimY"]
QUADRANTS = [(0, 0, 0x3FFFFF, 0x3FFFFF), (0x400000, 0x400000, 0x7FFFFF, 0x7FFFFF),
             (0x400000, 0x800000, 0x7FFFFF, 0xBFFFFF), (0, 0xC00000, 0x3FFFFF, 0xFFFFFF)]
KIND_QUAD, KIND_SIGN = 0, 1
MAX_FACES = 256  # the console's table bound (game/sr_course.c SR_DOOR_FACES)

_src = {}


def _read(name):
    if name not in _src:
        _src[name] = open(os.path.join(SRC, name)).read()
    return _src[name]


def _body(text, head):
    i = text.index(head)
    i = text.index("{", i)
    depth, j = 0, i
    while True:
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
        j += 1


def offsets():
    """-> (pass 1 offsets per phase, pass 2 offsets per step 1..3), (x, y) 16.16, from camera_per_track.c"""
    t = _read("camera_per_track.c")
    out = []
    for name in ("s_animOffPass1", "s_animOffPass2"):
        body = re.search(name + r"\[\]\[2\] = \{(.*?)\};", t, re.S).group(1)
        out.append([(int(a, 16), int(b, 16)) for a, b in re.findall(r"\{\s*(0x[0-9A-Fa-f]+),\s*(0x[0-9A-Fa-f]+)\s*\}",
                                                                   body)])
    p1, p2 = out
    assert len(p1) == 2 and len(p2) == 4, "door offset tables"
    return p1, p2[1:]


def groups(cid):
    """-> list of dicts: group (control struct = item index), mode, objects (object indices), state (STATES index),
    in InitAnim*'s order."""
    init = _body(_read("track_anim_init.c"), f"static void InitAnim{NAMES[cid]}(void)\n{{")
    wobj = {m.group(1): int(m.group(2), 16) for m in re.finditer(r"int \*(wobj\d)\s*=\s*\(int \*\)\(obj \+ (0x[0-9A-Fa-f]+)\)",
                                                                 init)}
    upd = _body(_read("camera_per_track.c"), f"void UpdateTrackWorld_{NAMES[cid]}(void)\n{{")
    state = {int(g): v for g, v in re.findall(r"AnimateTrackGeometry\((\d), &(\w+)\)", upd)}
    out = []
    geo = re.findall(r"RegisterAnimatedGeometry\((0x[0-9A-Fa-f]+), &g_geometryAnimCtrl\[(\d+)\], ([^)]*)\)", init)
    quad = re.findall(r"RegisterAnimatedQuadrants\(&g_geometryAnimCtrl\[(\d+)\], ([^)]*)\)", init)
    assert len(geo) == len(quad) and geo, f"course {cid}: door registrations"
    for (mode, ctrl, objs), (qctrl, qobjs) in zip(geo, quad):
        names = [o.strip() for o in objs.split(",") if o.strip() != "NULL"]
        assert ctrl == qctrl and names == [o.strip() for o in qobjs.split(",") if o.strip() != "NULL"], \
            f"course {cid}: the two door scans differ"
        g = int(ctrl) // 5
        assert int(ctrl) % 5 == 0 and g in state, f"course {cid}: door group {ctrl}"
        objects = []
        for n in names:
            assert wobj[n] % OBJ_STRIDE == 0, f"course {cid}: object offset {wobj[n]:#x}"
            objects.append(wobj[n] // OBJ_STRIDE)
        out.append({"group": g, "mode": int(mode, 16), "objects": objects, "state": STATES.index(state[g])})
    return out


def uvb(b):
    """track_geometry.c UVByte"""
    return (b << 16) + (0xFFFF if b & 1 else 0)


def _byte(v):
    b = v >> 16
    if not 0 <= b <= 255 or uvb(b) != v:
        raise ValueError(f"door UV {v:#x} is not a UV byte")
    return b


def pages_now(c):
    """Each face's page after InitAnim*'s RegisterAnimPolygons calls (they run first and move the faces they take
    to the descriptor's page): {id(face): page}."""
    out = {}
    faces = [f for p in c["parts"] for f in p["faces"]] + [f for d in c["decs"] for f in d["faces"]]
    for g in A.groups(c["id"]):
        for f in faces:
            page = out.get(id(f), f["page"])
            if A.registered(dict(f, page=page), g):
                out[id(f)] = g["target"]
    return out


def object_faces(c, k):
    """the game's object k: part k, else decoration k - parts"""
    np = len(c["parts"])
    return ("part", k, c["parts"][k]["faces"]) if k < np else ("deco", k - np, c["decs"][k - np]["faces"])


def _all_in(vals, lo, hi):
    return all(lo <= v <= hi for v in vals)


def doors(c):
    """-> list of groups: group, mode, state, faces: list of dicts kind (KIND_QUAD / KIND_SIGN), where ("part" or
    "deco"), owner (part or decoration index), index (face index in it, the file's order), face (the source face),
    steps (faces with the UVs of each step: quadrants steps 1..3, signs phases 0..1)."""
    cid = c["id"]
    extra = A.EXTRA[cid]
    p1, p2 = offsets()
    now = pages_now(c)
    out, total = [], 0
    for g in groups(cid):
        if g["mode"] == 0x32:
            bands = (0x500000, 0x900000)
        else:
            bands = (0x680000, 0xA80000)
        faces, seen = [], set()
        for k in g["objects"]:
            where, owner, fl = object_faces(c, k)
            for j, f in enumerate(fl):
                if now.get(id(f), f["page"]) != extra:
                    continue
                us, vs = [uvb(u) for u, v in f["uv"]], [uvb(v) for u, v in f["uv"]]
                # the game's poly holds four corners; a triangle repeats its third (slot 3 = slot 2)
                if all(u > 0xFFFFF for u in us) and all(u < 0x400000 for u in us):
                    band = next((b for b in bands if _all_in(vs, b, b + 0x17FFFF)), None)
                    if band is not None:
                        steps = [[(_byte((u - 0x100000) % 0x300000 + ox), _byte((v - band) % 0x180000 + oy))
                                  for u, v in zip(us, vs)] for ox, oy in p1]
                        faces.append({"kind": KIND_SIGN, "where": where, "owner": owner, "index": j, "face": f,
                                      "steps": [dict(f, uv=s, page=extra) for s in steps]})
                        seen.add((where, owner, j))
                for x0, y0, x1, y1 in QUADRANTS:
                    if _all_in(us, x0, x1) and _all_in(vs, y0, y1):
                        if (where, owner, j) in seen:
                            raise ValueError(f"course {cid}: a door face is both a sign and a quadrant")
                        steps = [[(_byte((u - x0) % 0x400000 + ox), _byte((v - y0) % 0x400000 + oy))
                                  for u, v in zip(us, vs)] for ox, oy in p2]
                        faces.append({"kind": KIND_QUAD, "where": where, "owner": owner, "index": j, "face": f,
                                      "steps": [dict(f, uv=s, page=extra) for s in steps]})
                        seen.add((where, owner, j))
        if not faces:
            raise ValueError(f"course {cid}: door group {g['group']} registers no face")
        total += len(faces)
        out.append(dict(g, faces=faces))
    if total > MAX_FACES:
        raise ValueError(f"course {cid}: {total} door faces over the console's table ({MAX_FACES})")
    return out


def final_only(ds):
    """the doors with the opening's last step only (steps 1 and 2 drawn as step 3: the door opens at once), when the
    course's VRAM cannot take the three pictures (srconv.door_layout)"""
    out = []
    for g in ds:
        fs = [dict(f, steps=[f["steps"][2]] * 3) if f["kind"] == KIND_QUAD else f for f in g["faces"]]
        out.append(dict(g, faces=fs))
    return out


def step_faces(ds):
    """the faces the open pictures are drawn with (they join the texture blocks: course.all_faces)"""
    out, seen = [], set()
    for g in ds:
        for f in g["faces"]:
            for st in f["steps"]:
                if id(st) not in seen:
                    seen.add(id(st))
                    out.append(st)
    return out


if __name__ == "__main__":
    import sys
    import course as C
    data = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "..", "..", "..", "SonicR_Data")
    for cid in sorted(NAMES):
        c = C.parse(data, cid)
        for g in doors(c):
            kinds = [f["kind"] for f in g["faces"]]
            wh = sorted({(f["where"], f["owner"]) for f in g["faces"]})
            print(f"course {cid} group {g['group']} mode {g['mode']:#x} state {STATES[g['state']]}: "
                  f"{kinds.count(KIND_QUAD)} quadrant faces, {kinds.count(KIND_SIGN)} sign faces in {wh}")
