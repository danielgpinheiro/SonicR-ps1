#!/usr/bin/env python3
"""Sonic R card images. Commands: format IMAGE, raw IMAGE, fill IMAGE COUNT,
list IMAGE, check IMAGE, extract IMAGE NAME OUTPUT [INDEX].
INDEX selects a game slot or ghost, numbered 0 through 9.
"""
import os, re, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
FRAME, BLOCK = 128, 8192


def cksum(f):
    c = 0
    for b in f[:0x7f]:
        c ^= b
    return c


def frame(data, n):
    return data[n * FRAME:(n + 1) * FRAME]


def fmt_card():
    card = bytearray(128 * 1024)

    def put(n, f):
        f[0x7f] = cksum(f)
        card[n * FRAME:(n + 1) * FRAME] = f
    for n in (0, 63):
        f = bytearray(FRAME); f[0:2] = b'MC'; put(n, f)
    for n in range(1, 16):
        f = bytearray(FRAME); struct.pack_into('<IIH', f, 0, 0xA0, 0, 0xFFFF); put(n, f)
    for n in range(16, 36):
        f = bytearray(FRAME); struct.pack_into('<I', f, 0, 0xFFFFFFFF); struct.pack_into('<H', f, 8, 0xFFFF); put(n, f)
    return card


def sjis_table():
    """ASCII <- fullwidth Shift-JIS, from psyqo's own encoder table."""
    src = open(os.path.join(HERE, '..', '..', '..', 'nugget', 'common', 'util', 'sjis-fullwidth-ascii.cc')).read()
    codes = [int(v, 16) for v in re.findall(r'0x([0-9a-f]{4}),\s*//', src)][:95]
    return {c: chr(0x20 + i) for i, c in enumerate(codes)}


def decode_title(raw):
    t, out = sjis_table(), []
    for i in range(0, 64, 2):
        c = (raw[i] << 8) | raw[i + 1]
        if c == 0:
            break
        out.append(t.get(c, '?'))
    return ''.join(out).rstrip()


def directory(data):
    if frame(data, 0)[:2] != b'MC':
        raise SystemExit('not a formatted card')
    files = []
    for n in range(1, 16):
        f = frame(data, n)
        if cksum(f) != f[0x7f]:
            raise SystemExit('directory frame %d: bad checksum' % n)
        state, size, nxt = struct.unpack_from('<IIH', f, 0)
        if state == 0x51:
            name = f[0x0a:0x0a + 20].split(b'\0')[0].decode()
            chain, b = [n], nxt
            while b != 0xFFFF:
                if b >= 15 or b + 1 in chain:
                    raise ValueError("invalid card directory chain")
                chain.append(b + 1)
                b = struct.unpack_from('<H', frame(data, b + 1), 8)[0]
            files.append({'name': name, 'size': size, 'blocks': chain})
    return files


def read_file(data, name):
    for f in directory(data):
        if f['name'] == name:
            body = b''.join(data[b * BLOCK:(b + 1) * BLOCK] for b in f['blocks'])
            t = body[:FRAME]
            if t[:2] != b'SC':
                raise SystemExit('%s: title frame magic %r' % (name, t[:2]))
            frames = t[2] & 0x0f
            clut = list(struct.unpack_from('<16H', t, 0x60))
            icon = [body[(1 + i) * FRAME:(2 + i) * FRAME] for i in range(frames)]
            return {'title': decode_title(t[4:0x44]), 'clut': clut, 'icon': icon,
                    'payload': body[(1 + frames) * FRAME:], 'blocks': f['blocks']}
    return None



def unpack(body, limit):
    length, mode = struct.unpack_from('<II', body)
    src = body[8:]
    if not 0 < length <= limit or mode not in (0, 1):
        raise ValueError("invalid chunk header")
    out = bytearray()
    i = 0
    if not mode:
        out.extend(src)
    while mode and i < len(src):
        ctrl = src[i]
        i += 1
        if ctrl < 32:
            count = ctrl + 1
            if i + count > len(src):
                raise ValueError("short literal")
            out.extend(src[i:i+count])
            i += count
        else:
            count = ctrl >> 5
            if count == 7:
                count += src[i]
                i += 1
            distance = ((ctrl & 31) << 8) + src[i] + 1
            i += 1
            if distance > len(out):
                raise ValueError("invalid back reference")
            for _ in range(count + 2):
                out.append(out[-distance])
        if len(out) > length:
            raise ValueError("chunk exceeds declared length")
    if len(out) != length:
        raise ValueError("chunk length mismatch")
    return bytes(out)


def decode(name, payload):
    magic, version, kind, generation, size, crc = struct.unpack_from('<4sHHIII', payload)
    labels = ('SAVE', 'OPT', 'PAD', 'GHO')
    if magic != b'SRMC' or version != 1 or kind >= 4 or not generation:
        raise ValueError("invalid Sonic R header")
    base = 'BAHBRW-00009' + labels[kind]
    body = payload[20:20+size]
    if name not in (base, base+'2') or len(body) != size or zlib.crc32(payload[:16]+body) != crc:
        raise ValueError("wrong file name, length or CRC")
    if kind < 3:
        expected = (22170, 160, 1128)[kind]
        raw = unpack(body, expected)
        if len(raw) != expected:
            raise ValueError("wrong game file size")
        slots = {i: raw[10+i*2216:10+(i+1)*2216] for i in range(10) if raw[i]} if kind == 0 else {}
    else:
        if len(body) > 20480 or body[:4] != b'1GHO':
            raise ValueError("invalid ghost bundle")
        raw, slots, at = body, {}, 88
        for i in range(10):
            length, seq = struct.unpack_from('<II', body, 8+8*i)
            if length:
                ghost = unpack(body[at:at+length], 11276)
                if len(ghost) < 12 or len(ghost) != 12 + 2*struct.unpack_from('<I', ghost, 8)[0]:
                    raise ValueError("invalid ghost frame count")
                slots[i] = ghost
            at += length
        if at != size:
            raise ValueError("invalid ghost directory")
    return generation, raw, slots


def main(a):
    if len(a) < 2:
        raise SystemExit(__doc__)
    cmd = a[0]
    if cmd == 'format':
        open(a[1], 'wb').write(fmt_card()); print('formatted card %s' % a[1]); return
    if cmd == 'raw':
        open(a[1], 'wb').write(bytes(128 * 1024)); print('unformatted card %s' % a[1]); return
    if cmd == 'fill':  # N one-block files ("BASLUS-99999FILLnn", a plain title frame) in blocks 1..N
        card, n = fmt_card(), int(a[2])
        if not 0 <= n <= 15: raise ValueError("fill count must be 0..15")
        for k in range(n):
            f = bytearray(FRAME)
            struct.pack_into('<IIH', f, 0, 0x51, BLOCK, 0xFFFF)
            nm = ('BASLUS-99999FILL%02d' % k).encode()
            f[0x0a:0x0a + len(nm)] = nm
            f[0x7f] = cksum(f)
            card[(1 + k) * FRAME:(2 + k) * FRAME] = f
            body = bytearray(BLOCK)
            body[0:4] = b'SC\x11\x01'
            card[(1 + k) * BLOCK:(2 + k) * BLOCK] = body
        open(a[1], 'wb').write(card); print('card %s: %d one-block file(s), %d free' % (a[1], n, 15 - n)); return

    data = open(a[1], 'rb').read()
    if len(data) != 128*1024:
        raise ValueError("wrong card size")
    if cmd not in ('list', 'check', 'extract'):
        raise SystemExit(__doc__)
    found = False
    for entry in directory(data):
        name = entry['name']
        if cmd == 'extract' and name != a[2]:
            continue
        file = read_file(data, name)
        print(name, file['blocks'], file['title'])
        if cmd == 'list' or not name.startswith('BAHBRW-00009'):
            continue
        generation, raw, slots = decode(name, file['payload'])
        print("  generation", generation, "bytes", len(raw), "slots", sorted(slots))
        if cmd == 'extract':
            with open(a[3], 'wb') as f:
                f.write(slots[int(a[4])] if len(a) > 4 else raw)
            found = True
    if cmd == 'extract' and not found:
        raise ValueError("file missing")

if __name__ == '__main__':
    try:
        main(sys.argv[1:])
    except (IndexError, KeyError, ValueError, struct.error) as e:
        sys.exit(str(e))
