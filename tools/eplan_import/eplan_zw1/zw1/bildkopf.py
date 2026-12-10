"""Width and height of a picture from its file header (PNG, JPEG, GIF, BMP), standard library only."""
import struct


def groesse(d):
    if d[:8] == b"\x89PNG\r\n\x1a\n" and d[12:16] == b"IHDR":
        return struct.unpack_from(">II", d, 16)
    if d[:6] in (b"GIF87a", b"GIF89a"):
        return struct.unpack_from("<HH", d, 6)
    if d[:2] == b"BM" and len(d) >= 26:
        w, h = struct.unpack_from("<ii", d, 18)
        return abs(w), abs(h)
    if d[:2] == b"\xff\xd8":
        i = 2
        while i + 9 < len(d):
            if d[i] != 0xFF:
                i += 1
                continue
            marke = d[i + 1]
            if marke in (0xD8, 0x01) or 0xD0 <= marke <= 0xD7:
                i += 2
                continue
            laenge = struct.unpack_from(">H", d, i + 2)[0]
            if marke in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7, 0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
                h, w = struct.unpack_from(">HH", d, i + 5)
                return w, h
            i += 2 + laenge
    return None
