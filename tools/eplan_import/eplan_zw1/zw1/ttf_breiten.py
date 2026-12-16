"""Read the character widths of a TrueType font with the standard library (tables head, hhea, hmtx, cmap).

Replaces fontTools for the ZW1 import: only the advance widths per Unicode character (cmap formats 4 and 12)."""
import os
import struct
import sys


def tahoma_pfad():
    kandidaten = []
    if os.name == "nt":
        kandidaten.append(os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts", "tahoma.ttf"))
    elif sys.platform == "darwin":
        kandidaten += ["/System/Library/Fonts/Supplemental/Tahoma.ttf", "/Library/Fonts/Tahoma.ttf"]
    else:
        kandidaten += ["/usr/share/fonts/truetype/msttcorefonts/tahoma.ttf", "/usr/share/fonts/TTF/tahoma.ttf"]
    return next((p for p in kandidaten if os.path.isfile(p)), None)


def _tabellen(d):
    n = struct.unpack_from(">H", d, 4)[0]
    t = {}
    for i in range(n):
        tag, _, off, ln = struct.unpack_from(">4sIII", d, 12 + 16 * i)
        t[tag.decode("latin-1")] = (off, ln)
    return t


def _cmap(d, off):
    n = struct.unpack_from(">H", d, off + 2)[0]
    best = None
    for i in range(n):
        pid, eid, sub = struct.unpack_from(">HHI", d, off + 4 + 8 * i)
        fmt = struct.unpack_from(">H", d, off + sub)[0]
        rang = {(3, 10, 12): 0, (0, 4, 12): 1, (3, 1, 4): 2, (0, 3, 4): 3}.get((pid, eid, fmt))
        if rang is not None and (best is None or rang < best[0]):
            best = (rang, off + sub, fmt)
    if best is None:
        return {}
    _, s, fmt = best
    m = {}
    if fmt == 4:
        segx2 = struct.unpack_from(">H", d, s + 6)[0]
        seg = segx2 // 2
        ends = struct.unpack_from(f">{seg}H", d, s + 14)
        starts = struct.unpack_from(f">{seg}H", d, s + 16 + segx2)
        deltas = struct.unpack_from(f">{seg}h", d, s + 16 + 2 * segx2)
        ro_pos = s + 16 + 3 * segx2
        ros = struct.unpack_from(f">{seg}H", d, ro_pos)
        for k in range(seg):
            for c in range(starts[k], ends[k] + 1):
                if c == 0xFFFF:
                    continue
                if ros[k] == 0:
                    g = (c + deltas[k]) & 0xFFFF
                else:
                    p = ro_pos + 2 * k + ros[k] + 2 * (c - starts[k])
                    g = struct.unpack_from(">H", d, p)[0]
                    if g:
                        g = (g + deltas[k]) & 0xFFFF
                if g:
                    m[c] = g
    elif fmt == 12:
        ng = struct.unpack_from(">I", d, s + 12)[0]
        for k in range(ng):
            a, b, g0 = struct.unpack_from(">III", d, s + 16 + 12 * k)
            for c in range(a, b + 1):
                m[c] = g0 + c - a
    return m


def laufweiten(pfad):
    """{code point: width/em, None: width of .notdef}, or None if the file cannot be read."""
    try:
        d = open(pfad, "rb").read()
        t = _tabellen(d)
        upm = struct.unpack_from(">H", d, t["head"][0] + 18)[0]
        n_h = struct.unpack_from(">H", d, t["hhea"][0] + 34)[0]
        hm = t["hmtx"][0]
        adv = [struct.unpack_from(">H", d, hm + 4 * i)[0] for i in range(n_h)]

        def breite(g):
            return adv[g] if g < n_h else adv[-1]
        w = {c: breite(g) / upm for c, g in _cmap(d, t["cmap"][0]).items()}
        w[None] = breite(0) / upm
        return w
    except (OSError, KeyError, struct.error, IndexError, ZeroDivisionError):
        return None
