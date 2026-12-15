"""Read the project settings of an EPLAN archive (x/Settings.xdb/Setting.eod).

Layout of an entry (read from the archives): the record starts with ff ff 61 ea; then fields <tag u16 LE><value>.
  ff df  name of the setting (e.g. "EsCrossReference.ContactImage.ContactorDisplayBitMask"), null-terminated
  ff f2  value as text (e.g. "262", "16"), null-terminated
  ff f4  unit/range (e.g. "0.1/32767"), null-terminated
Further fields (ff d7, d8, d9, e2, e4, f9) are identifiers/type and are not needed here.

Older archives (EPLAN P8 2.x, 2013) have no ff ff 61 ea records but a tree of nodes (lesen_baum):
  0a | node id (u32 BE) | 2 bytes | 4 bytes | type (u16 BE, 9 = group) | parent id (u32 BE) | name (16 bytes,
  null-padded, cut off when longer) | 1 byte | ff ff [df ff full name, null-terminated] [e4 ff u32] value
  (f2 ff / f3 ff / e7 ff text, null-terminated; f0 ff double)
The name of a setting is the path of node names from the root, joined by "." (as in the newer archives).

    python eplan_einstellungen.py <work folder containing x/> [filter]
"""
import os
import re
import struct
import sys


def _text(b, i):
    j = b.find(b"\x00", i)
    return b[i:j].decode("utf-8", "replace") if j >= 0 else ""


def lesen_baum(b):
    """Settings of the older node tree layout (see the module text) -> {name: value}."""
    knoten = {}
    for m in re.finditer(rb"\x0a(.{4})(.{2})(.{4})\x00[\x00-\x1f](.{4})([\x20-\x7e]{1,16})", b, re.S):
        nid, par = struct.unpack(">I", m.group(1))[0], struct.unpack(">I", m.group(4))[0]
        name, k = m.group(5).decode("ascii"), b.find(b"\xff\xff", m.end(5), m.end(5) + 24)
        wert = None
        if k >= 0:
            k += 2
            if b[k:k + 2] == b"\xdf\xff":
                e = b.find(b"\x00", k + 2)
                name, k = b[k + 2:e].decode("utf-8", "replace"), e + 1
            if b[k:k + 2] == b"\xe4\xff":
                tag, k = b[k + 6:k + 8], k + 8
                if tag in (b"\xf2\xff", b"\xf3\xff", b"\xe7\xff"):
                    wert = b[k:b.find(b"\x00", k)].decode("utf-8", "replace")
                elif tag == b"\xf0\xff" and k + 8 <= len(b):
                    wert = repr(struct.unpack("<d", b[k:k + 8])[0])
        knoten.setdefault(nid, (par, name, wert))
    out = {}
    for nid, (par, name, wert) in knoten.items():
        if wert is None:
            continue
        teile, n = [name], 0
        while par in knoten and n < 32:
            teile.append(knoten[par][1])
            par, n = knoten[par][0], n + 1
        out[".".join(reversed(teile))] = wert
    return out


def lesen(arbeit):
    """{name: value} of all project settings (if a name occurs more than once, the last record wins)."""
    from eod_lauf import archivordner
    pfad = os.path.join(archivordner(arbeit), "Settings.xdb", "Setting.eod")
    if not os.path.exists(pfad):
        return {}
    b = open(pfad, "rb").read()
    out = {}
    start = 0
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from autodetect import satzlaenge, loeschmarke
    rs = satzlaenge(pfad)
    marke = loeschmarke(pfad, rs) if rs and len(b) % rs == 0 else None
    while True:
        i = b.find(b"\xff\xff\x61\xea", start)
        if i < 0:
            break
        nxt = b.find(b"\xff\xff\x61\xea", i + 4)
        satz = b[i:nxt if nxt > 0 else len(b)]
        start = i + 4
        if marke is not None and b[i // rs * rs + marke] == 0:
            continue                      # D-ISAM record deleted (status byte 0, autodetect.loeschmarke)
        n = satz.find(b"\xdf\xff")
        if n < 0:
            continue
        name = _text(satz, n + 2)
        if not name or not all(32 <= ord(c) < 127 for c in name):
            continue
        w = satz.find(b"\xf2\xff", n + 2 + len(name))
        if w >= 0:
            out[name] = _text(satz, w + 2)
    if not out and b"\xff\xff\x61\xea" not in b:
        out = lesen_baum(b)              # older archive: node tree
    return out


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    e = lesen(sys.argv[1])
    filt = sys.argv[2] if len(sys.argv) > 2 else ""
    for k in sorted(e):
        if filt.lower() in k.lower():
            print(f"{k} = {e[k]}")
    print(len(e), "Einstellungen")
