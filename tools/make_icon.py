"""Draws assets/files.ico (the icon of the Files windows) with no dependencies: a teal rounded square and a white folder.
Run from the repository root: python tools/make_icon.py"""
import struct
import zlib

SIZES = [16, 24, 32, 48, 64, 256]
TOP, BOTTOM = (0x6F, 0xB4, 0xC2), (0x2E, 0x55, 0x60)  # the theme's accent, lighter above


def inside(x, y, box, radius):
    left, top, right, bottom = box
    if not (left <= x <= right and top <= y <= bottom):
        return False
    cx = min(max(x, left + radius), right - radius)
    cy = min(max(y, top + radius), bottom - radius)
    return (x - cx) ** 2 + (y - cy) ** 2 <= radius ** 2


def pixel(x, y):
    """RGBA (0..255, premultiplied-free) of the point (x, y) in the unit square."""
    if not inside(x, y, (0.04, 0.04, 0.96, 0.96), 0.22):
        return (0, 0, 0, 0)
    t = (y - 0.04) / 0.92
    r, g, b = (round(TOP[i] + (BOTTOM[i] - TOP[i]) * t) for i in range(3))
    if inside(x, y, (0.18, 0.34, 0.82, 0.76), 0.06):
        return (255, 255, 255, 245)
    if inside(x, y, (0.18, 0.24, 0.48, 0.42), 0.045):
        return (222, 238, 242, 235)
    return (r, g, b, 255)


def render(size):
    ss = 8 if size <= 32 else 4
    rows = []
    for py in range(size):
        row = bytearray()
        for px in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(ss):
                for sx in range(ss):
                    r, g, b, a = pixel((px + (sx + 0.5) / ss) / size, (py + (sy + 0.5) / ss) / size)
                    acc[0] += r * a; acc[1] += g * a; acc[2] += b * a; acc[3] += a
            n = ss * ss
            a = acc[3] / n
            row += bytes([round(acc[0] / acc[3]) if acc[3] else 0, round(acc[1] / acc[3]) if acc[3] else 0,
                          round(acc[2] / acc[3]) if acc[3] else 0, round(a)])
        rows.append(bytes(row))
    return rows


def png(size, rows):
    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + row for row in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


images = [(s, png(s, render(s))) for s in SIZES]
out = struct.pack("<HHH", 0, 1, len(images))
offset = 6 + 16 * len(images)
for size, data in images:
    out += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), offset)
    offset += len(data)
out += b"".join(data for _, data in images)
with open("assets/files.ico", "wb") as f:
    f.write(out)
print("assets/files.ico", len(out), "bytes")
