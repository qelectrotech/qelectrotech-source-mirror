"""Read symbol libraries (*.sdb) and page graphics (Instance.eod) of an unpacked EPLAN .zw1.

Layout (read from the archives, a test project / EPLAN 2026):
- Every .sdb has Symbol.eod (class 20, name in eb51), Variant.eod (class 45, ed95 = reference to the symbol,
  edbe/edbf = connection point and its direction, ed97 = variant number) and Instance.eod with the graphic elements.
- Graphic elements (class): 31 line (ec73/ec74), 34 polyline (eccd points), 30 circle/arc,
  32 text, 89 rectangle (f0d3/f0d4); owner in ebf2 (variant 45, page 4, form 51 ...).
- Overflow: the record ends with 0A; if the zlib end is missing, the rest lies in Blob.eod of the same folder in
  256-byte blocks <table u16 BE><ID u32 BE><no. u16 BE><count u16 BE><flag u8><244 bytes><1 byte>
  (in the project blob with a leading 0A).
  The zlib checksum decides which block group fits.
Types of unknown properties are learned per table by majority vote (two passes)."""
import collections
import itertools
import os
import struct
import sys
import zlib

HIER = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HIER)
from autodetect import detect, loeschmarke                     # noqa: E402
from eodlib import parse_stream, Fail, Budget                  # noqa: E402
from eod_trace import load_types                                   # noqa: E402

_BLOB = {}


def _blob(ordner):
    if ordner not in _BLOB:
        p = os.path.join(ordner, "Blob.eod")
        b = open(p, "rb").read() if os.path.exists(p) else b""
        idx = collections.defaultdict(list)
        for o in range(0, len(b) - 255, 256):
            for hl in (0, 1):                     # project blob with 0A prefix, library blob without
                if hl and b[o] != 0x0A:
                    continue
                _, rid, nr, anz, _ = struct.unpack_from(">HIHHB", b, o + hl)
                if 0 < anz <= 400 and nr < anz:
                    idx[rid].append((anz, nr, b[o + hl + 11:o + hl + 255]))   # 244 bytes payload
                    break
        _BLOB[ordner] = idx
    return _BLOB[ordner]


def _ueberlauf(ordner, rid, r, pz, csz):
    gruppen = collections.defaultdict(dict)
    for anz, nr, pl in _blob(ordner).get(rid, []):
        gruppen[anz].setdefault(nr, []).append(pl)
    for ende in (1, 5):
        teil = r[pz:len(r) - ende]
        for anz, g in sorted(gruppen.items()):
            if len(g) != anz:
                continue
            for kombi in itertools.islice(itertools.product(*[g[k] for k in range(anz)]), 64):
                d = zlib.decompressobj()
                try:
                    out = d.decompress(teil + b"".join(kombi))
                    if d.eof:
                        return out
                except zlib.error:
                    pass
    return None


def saetze(pfad):
    """(id, class, stream, inline) per record; stream is None if it cannot be reconstructed."""
    t = detect(pfad) if os.path.exists(pfad) else None
    if t is None:
        return                                # empty table (no readable record)
    rs, pin, pz, _ = t
    d = open(pfad, "rb").read()
    ordner = os.path.dirname(pfad)
    marke = loeschmarke(pfad, rs)
    for i in range(len(d) // rs):
        r = d[i * rs:(i + 1) * rs]
        if marke is not None and r[marke] == 0:
            continue                          # D-ISAM record deleted (status byte 0, autodetect.loeschmarke)
        rid = struct.unpack(">I", r[:4])[0]
        cls = struct.unpack(">H", r[4:6])[0]
        if pin is not None and r[pin:pin + 8] == b"\x61\xea" + struct.pack("<HI", cls, rid):
            yield rid, cls, r[pin:], True
            continue
        csz = struct.unpack("<I", r[pz - 4:pz])[0]
        try:
            yield rid, cls, zlib.decompress(r[pz:pz + csz]), False
        except zlib.error:
            yield rid, cls, _ueberlauf(ordner, rid, r, pz, csz), False


def _rest(s, inline):
    """Bytes at the end of an inline record that are not part of it: the 8 known ones, or everything behind the zero
    padding - a record shorter than its predecessor in the same place keeps that one's end (the corners and
    junctions of SPECIAL.sdb: 72 bytes)."""
    if not inline:
        return 0
    n = s.rfind(bytes(16))
    return max(8, len(s) - n - 16) if n >= 0 else 8


def lesen(pfad, typen=None, budget=20000):
    """Parse a table: {id: (class, props | None)}. Two passes with a majority vote on types."""
    basis = dict(typen or load_types())
    roh = list(saetze(pfad))
    stimmen = collections.defaultdict(collections.Counter)
    for _, _, s, inl in roh:
        if s is None:
            continue
        try:
            _, nt = parse_stream(s, basis, learn=True, tail=_rest(s, inl), budget=budget)
            for k, v in nt.items():
                stimmen[k][v] += 1
        except (Fail, Budget):
            pass
    gelernt = dict(basis)
    gelernt.update({k: c.most_common(1)[0][0] for k, c in stimmen.items()})
    # types learned from other tables of the project can be wrong here (seen with one archive: thousands
    # of symbol variants unreadable, corners and junctions among them): then the types this program ships with
    versuche = [gelernt, basis]
    if typen:
        fest = load_types()
        if any(gelernt.get(k) != v for k, v in fest.items()):
            versuche.append({**gelernt, **fest})
        versuche.append(fest)
    aus = {}
    for rid, cls, s, inl in roh:
        p = None
        if s is not None:
            for tt in versuche:
                try:
                    p = parse_stream(s, tt, learn=True, tail=_rest(s, inl), budget=budget)[0]
                    break
                except (Fail, Budget):
                    continue
        aus[rid] = (cls, p)
    return aus, gelernt


def wert(props, pid, alle=False):
    w = [v for p, _, v in props or [] if p == pid]
    return w if alle else (w[0] if w else None)


def objekte(props, pid):
    return [v[1] for p, t, v in props or [] if p == pid and t == "obj"]
