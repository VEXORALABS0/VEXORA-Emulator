#!/usr/bin/env python3
"""Generate res/vexora.ico (PNG-in-ICO, sizes 16..256) with no third-party deps.

Design: dark rounded tile, cyan->blue diagonal accent, bold white "V".
Run from repo root:  python scripts/gen_icon.py
"""
import math
import os
import struct
import zlib

SIZES = [16, 24, 32, 48, 64, 128, 256]


def _clamp8(v):
    return 0 if v < 0 else 255 if v > 255 else int(v)


def _rounded_mask(x, y, n, radius):
    """Return coverage 0..1 of a rounded square of side n."""
    cx = x + 0.5
    cy = y + 0.5
    r = min(max(radius, 0.0), n / 2.0)
    # distance from the corner circle center
    dx = max(abs(cx - n / 2.0) - (n / 2.0 - r), 0.0)
    dy = max(abs(cy - n / 2.0) - (n / 2.0 - r), 0.0)
    dist = math.hypot(dx, dy)
    if dist <= r:
        return 1.0
    if dist >= r + 1.0:
        return 0.0
    return r + 1.0 - dist


def _seg_dist(px, py, ax, ay, bx, by):
    vx, vy = bx - ax, by - ay
    wx, wy = px - ax, py - ay
    l2 = vx * vx + vy * vy
    t = 0.0 if l2 == 0 else max(0.0, min(1.0, (wx * vx + wy * vy) / l2))
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


def render(n):
    """Return RGBA bytes for an n x n icon."""
    buf = bytearray(n * n * 4)
    s = float(n)
    # "V" glyph as two thick strokes in normalized coords
    ax, ay = 0.30 * s, 0.26 * s
    bx, by = 0.50 * s, 0.74 * s
    cx, cy = 0.70 * s, 0.26 * s
    stroke = 0.085 * s
    for y in range(n):
        for x in range(n):
            cov = _rounded_mask(x, y, n, 0.20 * s)
            if cov <= 0.0:
                continue
            # background: vertical gradient dark navy
            t = y / max(1.0, s - 1.0)
            r = 16 + t * 6
            g = 20 + t * 8
            b = 30 + t * 12
            # diagonal accent glow (sky blue) behind the V
            gd = abs((x - y) - 0.02 * s) / (0.9 * s)
            glow = max(0.0, 1.0 - gd)
            r = r + 0 * glow
            g = g + 55 * glow * 0.35
            b = b + 95 * glow * 0.55
            # V glyph coverage
            d = min(_seg_dist(x, y, ax, ay, bx, by), _seg_dist(x, y, bx, by, cx, cy))
            glyph = max(0.0, min(1.0, stroke - d + 0.5))
            # accent the V with bright cyan-white
            gr = 230 + 25 * glyph
            gg = 240 + 15 * glyph
            gb = 250
            r = r * (1 - glyph) + gr * glyph
            g = g * (1 - glyph) + gg * glyph
            b = b * (1 - glyph) + gb * glyph
            a = cov * 255.0
            i = (y * n + x) * 4
            buf[i + 0] = _clamp8(r)
            buf[i + 1] = _clamp8(g)
            buf[i + 2] = _clamp8(b)
            buf[i + 3] = _clamp8(a)
    return bytes(buf)


def png_bytes(n):
    raw = render(n)
    # build scanlines with filter byte 0
    rows = bytearray()
    stride = n * 4
    for y in range(n):
        rows.append(0)
        rows.extend(raw[y * stride:(y + 1) * stride])

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        c += struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        return c

    ihdr = struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0)
    out = b"\x89PNG\r\n\x1a\n"
    out += chunk(b"IHDR", ihdr)
    out += chunk(b"IDAT", zlib.compress(bytes(rows), 9))
    out += chunk(b"IEND", b"")
    return out


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = os.path.join(root, "res", "vexora.ico")
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    images = [(n, png_bytes(n)) for n in SIZES]

    # ICONDIR
    header = struct.pack("<HHH", 0, 1, len(images))
    entries = b""
    data = b""
    offset = 6 + 16 * len(images)
    for n, blob in images:
        w = 0 if n >= 256 else n
        h = 0 if n >= 256 else n
        entries += struct.pack("<BBBBHHII", w, h, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)
        data += blob
    with open(out_path, "wb") as f:
        f.write(header + entries + data)
    print("wrote", out_path, os.path.getsize(out_path), "bytes")


if __name__ == "__main__":
    main()
