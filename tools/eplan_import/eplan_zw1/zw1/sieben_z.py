"""Safely unpack 7z archives (EPLAN .zw1) using only the Python standard library.

Supported: copy, LZMA, LZMA2, Deflate, BZip2, and BCJ (x86) or Delta in front of LZMA/LZMA2; encrypted archives or
archives packed otherwise are rejected (exception SiebenZipNichtUnterstuetzt), then 7-Zip can step in.

Safety: every name is checked before writing (relative, no "..", no drive, no control characters, no duplicate
names), only regular files and folders are created (no links), sizes and counts are limited, every file is checked
against its CRC32. The target is always a new, empty folder.
"""
import bz2
import lzma
import os
import re
import shutil
import stat
import struct
import subprocess
import time
import zlib

SIGNATUR = b"7z\xbc\xaf\x27\x1c"
MAX_DATEIEN = 20000
MAX_GESAMT = 4 * 1024 ** 3          # at most 4 GiB unpacked
MAX_ORDNERBLOCK = 1536 * 1024 ** 2   # one pack block at most 1.5 GiB in memory
_GERAETENAMEN = {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)), *(f"LPT{i}" for i in range(1, 10))}


class SiebenZipFehler(Exception):
    """Archive damaged, unsafe or too large."""


class SiebenZipNichtUnterstuetzt(SiebenZipFehler):
    """Valid 7z, but using a method the standard library cannot handle."""


class _Leser:
    def __init__(self, d):
        self.d, self.p = d, 0

    def byte(self):
        if self.p >= len(self.d):
            raise SiebenZipFehler("Kopf endet vorzeitig")
        b = self.d[self.p]
        self.p += 1
        return b

    def bytes(self, n):
        if n < 0 or self.p + n > len(self.d):
            raise SiebenZipFehler("Kopf endet vorzeitig")
        b = self.d[self.p:self.p + n]
        self.p += n
        return b

    def zahl(self):
        erstes = self.byte()
        maske, wert = 0x80, 0
        for i in range(8):
            if erstes & maske == 0:
                return wert | ((erstes & (maske - 1)) << (8 * i))
            wert |= self.byte() << (8 * i)
            maske >>= 1
        return wert

    def anzahl(self, je_eintrag_bytes=1, grenze=MAX_DATEIEN):
        """Counter from the header, limited before any allocation: at most as many entries as fit into the rest of
        the header (je_eintrag_bytes per entry), and never more than grenze."""
        n = self.zahl()
        rest = len(self.d) - self.p
        if n > grenze or (je_eintrag_bytes and n * je_eintrag_bytes > rest):
            raise SiebenZipFehler(f"implausible counter in the archive header ({n})")
        return n

    def u32(self):
        return struct.unpack("<I", self.bytes(4))[0]

    def bits(self, n):
        out, b, maske = [], 0, 0
        for _ in range(n):
            if maske == 0:
                b, maske = self.byte(), 0x80
            out.append(bool(b & maske))
            maske >>= 1
        return out

    def bits_oder_alle(self, n):
        return [True] * n if self.byte() else self.bits(n)


class _Coder:
    __slots__ = ("id", "ein", "aus", "props")

    def __init__(self, cid, ein, aus, props):
        self.id, self.ein, self.aus, self.props = cid, ein, aus, props


class _Ordner:
    def __init__(self):
        self.coder, self.bindungen, self.gepackt, self.groessen, self.crc, self.aus_ges = [], [], [], [], None, 0

    def entpackt_groesse(self):
        gebunden = {aus for _, aus in self.bindungen}
        for i in range(len(self.groessen) - 1, -1, -1):
            if i not in gebunden:
                return self.groessen[i]
        raise SiebenZipFehler("folder without output stream")


def _crcs(r, n):
    definiert = r.bits_oder_alle(n)
    return [r.u32() if d else None for d in definiert]


def _packinfo(r):
    pos, n = r.zahl(), r.anzahl(1)
    groessen, crcs = [0] * n, [None] * n
    while True:
        t = r.zahl()
        if t == 0x00:
            break
        if t == 0x09:
            groessen = [r.zahl() for _ in range(n)]
        elif t == 0x0A:
            crcs = _crcs(r, n)
        else:
            raise SiebenZipFehler(f"unbekannte PackInfo-Eigenschaft {t}")
    return pos, groessen, crcs


def _ordner(r):
    o = _Ordner()
    ein_ges = 0
    for _ in range(r.anzahl(1, 64)):
        f = r.byte()
        cid = r.bytes(f & 0x0F)
        if f & 0x80:
            raise SiebenZipNichtUnterstuetzt("alternative Coder-Methoden")
        ein, aus = (r.anzahl(0, 64), r.anzahl(0, 64)) if f & 0x10 else (1, 1)
        props = r.bytes(r.anzahl(1, 1 << 16)) if f & 0x20 else b""
        o.coder.append(_Coder(cid, ein, aus, props))
        ein_ges += ein
        o.aus_ges += aus
    if not o.coder or o.aus_ges == 0:
        raise SiebenZipFehler("folder without coder")
    for _ in range(o.aus_ges - 1):
        o.bindungen.append((r.zahl(), r.zahl()))
    n_gepackt = ein_ges - len(o.bindungen)
    if n_gepackt == 1:
        gebunden = {e for e, _ in o.bindungen}
        o.gepackt = [next(i for i in range(ein_ges) if i not in gebunden)]
    else:
        o.gepackt = [r.zahl() for _ in range(n_gepackt)]
    return o


def _unpackinfo(r):
    if r.zahl() != 0x0B:
        raise SiebenZipFehler("folder list expected")
    n = r.anzahl(2)
    if r.byte():
        raise SiebenZipNichtUnterstuetzt("external folder list")
    ordner = [_ordner(r) for _ in range(n)]
    if r.zahl() != 0x0C:
        raise SiebenZipFehler("output sizes expected")
    for o in ordner:
        o.groessen = [r.zahl() for _ in range(o.aus_ges)]
    while True:
        t = r.zahl()
        if t == 0x00:
            break
        if t == 0x0A:
            for o, c in zip(ordner, _crcs(r, n)):
                o.crc = c
        else:
            raise SiebenZipFehler(f"unbekannte UnpackInfo-Eigenschaft {t}")
    return ordner


def _substreams(r, ordner):
    anzahl = [1] * len(ordner)
    t = r.zahl()
    if t == 0x0D:
        anzahl = [r.anzahl(0) for _ in ordner]
        if sum(anzahl) > MAX_DATEIEN:
            raise SiebenZipFehler("too many streams in the archive")
        t = r.zahl()
    groessen = []
    if t == 0x09:
        for o, n in zip(ordner, anzahl):
            if n == 0:
                continue
            teil = [r.zahl() for _ in range(n - 1)]
            rest = o.entpackt_groesse() - sum(teil)
            if rest < 0:
                raise SiebenZipFehler("substreams larger than the folder")
            groessen += teil + [rest]
        t = r.zahl()
    else:
        for o, n in zip(ordner, anzahl):
            if n > 1:
                raise SiebenZipFehler("sizes of the substreams missing")
            if n == 1:
                groessen.append(o.entpackt_groesse())
    bekannt = []
    for o, n in zip(ordner, anzahl):
        if n == 1 and o.crc is not None:
            bekannt.append(o.crc)
        else:
            bekannt += [None] * n
    crcs = list(bekannt)
    while t != 0x00:
        if t == 0x0A:
            offen = sum(1 for c in bekannt if c is None)
            neu = iter(_crcs(r, offen))
            crcs = [c if c is not None else next(neu) for c in bekannt]
        else:
            raise SiebenZipFehler(f"unbekannte SubStreams-Eigenschaft {t}")
        t = r.zahl()
    return anzahl, groessen, crcs


def _streamsinfo(r):
    pack = (0, [], [])
    ordner, anzahl, groessen, crcs = [], None, None, None
    while True:
        t = r.zahl()
        if t == 0x00:
            break
        if t == 0x06:
            pack = _packinfo(r)
        elif t == 0x07:
            ordner = _unpackinfo(r)
        elif t == 0x08:
            anzahl, groessen, crcs = _substreams(r, ordner)
        else:
            raise SiebenZipFehler(f"unbekannte StreamsInfo-Eigenschaft {t}")
    if anzahl is None:
        anzahl = [1] * len(ordner)
        groessen = [o.entpackt_groesse() for o in ordner]
        crcs = [o.crc for o in ordner]
    return pack, ordner, anzahl, groessen, crcs


def _lzma_filter(c):
    if c.id == b"\x03\x01\x01":
        if len(c.props) < 5:
            raise SiebenZipFehler("LZMA-Eigenschaften fehlen")
        d = c.props[0]
        lc, d = d % 9, d // 9
        lp, pb = d % 5, d // 5
        return {"id": lzma.FILTER_LZMA1, "dict_size": struct.unpack("<I", c.props[1:5])[0], "lc": lc, "lp": lp,
                "pb": pb}
    if c.id == b"\x21":
        p = c.props[0] if c.props else 0
        if p > 40:
            raise SiebenZipFehler("invalid LZMA2 dictionary")
        groesse = 0xFFFFFFFF if p == 40 else (2 | (p & 1)) << (p // 2 + 11)
        return {"id": lzma.FILTER_LZMA2, "dict_size": groesse}
    return None


def _vorfilter(c):
    if c.id == b"\x03\x03\x01\x03":
        return {"id": lzma.FILTER_X86}
    if c.id == b"\x03":
        return {"id": lzma.FILTER_DELTA, "dist": (c.props[0] + 1) if c.props else 1}
    return None


def _entpacke_ordner(o, gepackt):
    """Decode a folder (pack block) -> bytes of the output length."""
    ziel = o.entpackt_groesse()
    if ziel > MAX_ORDNERBLOCK:
        raise SiebenZipNichtUnterstuetzt("packed block too large for memory")
    for c in o.coder:
        if c.id[:1] == b"\x06":
            raise SiebenZipFehler("encrypted archives are not supported")
        if c.ein != 1 or c.aus != 1:
            raise SiebenZipNichtUnterstuetzt("coder with several streams (e.g. BCJ2)")
    if len(gepackt) != 1:
        raise SiebenZipNichtUnterstuetzt("several packed streams per folder")
    daten = gepackt[0]
    try:
        if len(o.coder) == 1:
            c = o.coder[0]
            if c.id == b"\x00":
                out = daten
            elif _lzma_filter(c):
                out = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[_lzma_filter(c)]).decompress(daten, ziel)
            elif c.id == b"\x04\x01\x08":
                out = zlib.decompressobj(-15).decompress(daten, ziel)
            elif c.id == b"\x04\x02\x02":
                out = bz2.BZ2Decompressor().decompress(daten, ziel)
            else:
                raise SiebenZipNichtUnterstuetzt(f"Verfahren {c.id.hex()}")
        elif len(o.coder) == 2:
            # chain pre-filter (BCJ/Delta) <- LZMA/LZMA2: coder 0 reads the output of coder 1
            vor, haupt = o.coder
            if o.bindungen != [(0, 1)] or not _vorfilter(vor) or not _lzma_filter(haupt):
                raise SiebenZipNichtUnterstuetzt("Coder-Kette")
            out = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[_vorfilter(vor), _lzma_filter(haupt)]).decompress(
                daten, ziel)
        else:
            raise SiebenZipNichtUnterstuetzt("mehr als zwei Coder")
    except (lzma.LZMAError, zlib.error, OSError, EOFError) as e:
        raise SiebenZipFehler(f"packed block not readable: {e}") from e
    if len(out) != ziel:
        raise SiebenZipFehler("packed block shorter than declared (archive damaged)")
    if o.crc is not None and zlib.crc32(out) & 0xFFFFFFFF != o.crc:
        raise SiebenZipFehler("wrong checksum of a packed block")
    return out


def _gepackte_stroeme(f, basis, pack):
    pos, groessen, _ = pack
    f.seek(0, os.SEEK_END)
    dateigroesse = f.tell()
    if basis + pos + sum(groessen) > dateigroesse:
        raise SiebenZipFehler("archive truncated (packed streams larger than the file)")
    stroeme, p = [], basis + pos
    for g in groessen:
        f.seek(p)
        b = f.read(g)
        if len(b) != g:
            raise SiebenZipFehler("archive truncated")
        stroeme.append(b)
        p += g
    return stroeme


def _dateien(r, n_dateien):
    if n_dateien > MAX_DATEIEN:
        raise SiebenZipFehler(f"more than {MAX_DATEIEN} entries")
    leer_strom = [False] * n_dateien
    leer_datei = None
    anti = None
    namen = None
    attribute = [None] * n_dateien
    while True:
        t = r.zahl()
        if t == 0x00:
            break
        groesse = r.zahl()
        ende = r.p + groesse
        if groesse > len(r.d):
            raise SiebenZipFehler("file property runs past the header")
        if ende > len(r.d):
            raise SiebenZipFehler("file property runs past the header")
        if t == 0x0E:
            leer_strom = r.bits(n_dateien)
        elif t == 0x0F:
            leer_datei = r.bits(sum(leer_strom))
        elif t == 0x10:
            anti = r.bits(sum(leer_strom))
        elif t == 0x11:
            if r.byte():
                raise SiebenZipNichtUnterstuetzt("externe Namensliste")
            try:
                teile = r.bytes(ende - r.p).decode("utf-16-le", "strict").split("\x00")
            except UnicodeDecodeError as e:
                raise SiebenZipFehler("file names not readable") from e
            namen = teile[:n_dateien]
            if len(namen) != n_dateien:
                raise SiebenZipFehler("name list incomplete")
        elif t == 0x15:
            definiert = r.bits_oder_alle(n_dateien)
            if r.byte():
                raise SiebenZipNichtUnterstuetzt("externe Attribute")
            attribute = [r.u32() if d else None for d in definiert]
        r.p = ende
    if namen is None:
        raise SiebenZipFehler("archive without file names")
    if anti and any(anti):
        raise SiebenZipFehler("anti items are not supported")
    eintraege, k = [], 0
    for i in range(n_dateien):
        ist_ordner = False
        if leer_strom[i]:
            ist_ordner = not (leer_datei[k] if leer_datei else False)
            k += 1
        eintraege.append({"name": namen[i], "strom": not leer_strom[i], "ordner": ist_ordner,
                          "attribute": attribute[i], "groesse": 0, "crc": None})
    return eintraege


def sicherer_name(name):
    """Archive name -> list of path parts; SiebenZipFehler for anything that could lead out of the target folder."""
    if not name or any(ord(ch) < 32 for ch in name):
        raise SiebenZipFehler(f"name not allowed in the archive: {name!r}")
    n = name.replace("\\", "/")
    if n.startswith("/") or (len(n) > 1 and n[1] == ":"):
        raise SiebenZipFehler(f"absolute path in the archive: {name!r}")
    teile = [t for t in n.split("/") if t not in ("", ".")]
    if not teile or any(t == ".." for t in teile):
        raise SiebenZipFehler(f"path not allowed in the archive: {name!r}")
    for t in teile:
        if any(ch in t for ch in ':*?"<>|') or t.rstrip(" .") != t or t.upper().split(".")[0] in _GERAETENAMEN:
            raise SiebenZipFehler(f"name not allowed on Windows in the archive: {name!r}")
    return teile


def _lesen(pfad):
    """_lesen_roh, with every error of a malformed header (index, iterator, struct) as SiebenZipFehler."""
    try:
        return _lesen_roh(pfad)
    except SiebenZipFehler:
        raise
    except (IndexError, StopIteration, KeyError, ValueError, OverflowError, struct.error) as e:
        raise SiebenZipFehler(f"archive header damaged ({type(e).__name__})") from e


def _lesen_roh(pfad):
    with open(pfad, "rb") as f:
        kopf = f.read(32)
        if len(kopf) < 32 or kopf[:6] != SIGNATUR:
            raise SiebenZipFehler("no 7z file (EPLAN project archives .zw1 are 7z archives)")
        if zlib.crc32(kopf[12:32]) & 0xFFFFFFFF != struct.unpack_from("<I", kopf, 8)[0]:
            raise SiebenZipFehler("start header damaged")
        off, groesse, crc = struct.unpack_from("<QQI", kopf, 12)
        if groesse > 64 * 1024 ** 2:
            raise SiebenZipFehler("archive header implausibly large")
        f.seek(32 + off)
        hdr = f.read(groesse)
        if len(hdr) != groesse or zlib.crc32(hdr) & 0xFFFFFFFF != crc:
            raise SiebenZipFehler("archive header damaged or truncated")
        r = _Leser(hdr)
        t = r.zahl()
        tiefe = 0
        while t == 0x17:                         # compressed header
            tiefe += 1
            if tiefe > 4:
                raise SiebenZipFehler("header nested too often")
            pack, ordner, _, _, _ = _streamsinfo(r)
            if len(ordner) != 1:
                raise SiebenZipNichtUnterstuetzt("header in several folders")
            hdr = _entpacke_ordner(ordner[0], _gepackte_stroeme(f, 32, pack))
            r = _Leser(hdr)
            t = r.zahl()
        if t != 0x01:
            raise SiebenZipFehler("unknown archive header")
        pack, ordner, anzahl, groessen, crcs = (0, [], []), [], [], [], []
        eintraege = []
        while True:
            t = r.zahl()
            if t == 0x00:
                break
            if t == 0x02:
                raise SiebenZipNichtUnterstuetzt("archive properties")
            if t == 0x03:
                raise SiebenZipNichtUnterstuetzt("additional streams")
            if t == 0x04:
                pack, ordner, anzahl, groessen, crcs = _streamsinfo(r)
            elif t == 0x05:
                eintraege = _dateien(r, r.anzahl(0))
            else:
                raise SiebenZipFehler(f"unknown header property {t}")
    mit_strom = [e for e in eintraege if e["strom"]]
    if len(mit_strom) != len(groessen):
        raise SiebenZipFehler("files and streams do not match")
    for e, g, c in zip(mit_strom, groessen, crcs or [None] * len(groessen)):
        e["groesse"], e["crc"] = g, c
    if sum(groessen) > MAX_GESAMT or sum(o.entpackt_groesse() for o in ordner) > MAX_GESAMT:
        raise SiebenZipFehler("archive larger than 4 GiB unpacked")
    return eintraege, pack, ordner, anzahl


def inhalt(pfad):
    """[(name, is_folder, size)] without unpacking (checks the header completely)."""
    return [(e["name"], e["ordner"], e["groesse"]) for e in _lesen(pfad)[0]]


def _verknuepfung(a):
    # 7-Zip: bit 15 = Unix permissions in the upper 16 bits (S_IFLNK = link); 0x400 = Windows reparse point
    return a is not None and bool((a & 0x8000 and stat.S_ISLNK(a >> 16)) or a & 0x400)


def entpacken(pfad, ziel):
    """Unpack the archive into ziel (new, empty folder). Returns the number of files."""
    os.makedirs(ziel, exist_ok=True)
    if os.listdir(ziel):
        raise SiebenZipFehler("target folder is not empty")
    wurzel = os.path.realpath(ziel)
    eintraege, pack, ordner, anzahl = _lesen(pfad)
    gesehen = set()
    for e in eintraege:
        teile = sicherer_name(e["name"])
        schluessel = "/".join(teile).casefold()
        if schluessel in gesehen and not e["ordner"]:
            raise SiebenZipFehler(f"duplicate name in the archive: {e['name']!r}")
        gesehen.add(schluessel)
        e["teile"] = teile
        if _verknuepfung(e["attribute"]):
            raise SiebenZipFehler(f"link in the archive: {e['name']!r}")

    def zielpfad(teile):
        p = os.path.join(wurzel, *teile)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        if os.path.commonpath([wurzel, os.path.realpath(os.path.dirname(p))]) != wurzel:
            raise SiebenZipFehler("path leads out of the target folder")
        return p

    n = 0
    for e in eintraege:
        if e["ordner"]:
            os.makedirs(os.path.join(wurzel, *e["teile"]), exist_ok=True)
        elif not e["strom"]:
            open(zielpfad(e["teile"]), "xb").close()
            n += 1
    mit_strom = iter([e for e in eintraege if e["strom"]])
    with open(pfad, "rb") as f:
        stroeme = _gepackte_stroeme(f, 32, pack)
        pack_index = 0
        for o, k in zip(ordner, anzahl):
            gepackt = stroeme[pack_index:pack_index + len(o.gepackt)]
            pack_index += len(o.gepackt)
            if k == 0:
                continue
            daten = _entpacke_ordner(o, gepackt)
            pos = 0
            for _ in range(k):
                e = next(mit_strom)
                stueck = daten[pos:pos + e["groesse"]]
                pos += e["groesse"]
                if e["crc"] is not None and zlib.crc32(stueck) & 0xFFFFFFFF != e["crc"]:
                    raise SiebenZipFehler(f"wrong checksum: {e['name']!r}")
                with open(zielpfad(e["teile"]), "xb") as out:
                    out.write(stueck)
                n += 1
            del daten
    return n


# --- 7-Zip as fallback for methods the standard library cannot handle ---------------------------------------

def siebenzip_programm():
    for name in ("7z", "7zz", "7za"):
        p = shutil.which(name)
        if p:
            return p
    if os.name == "nt":
        for basis in (os.environ.get("ProgramW6432"), os.environ.get("ProgramFiles"),
                      os.environ.get("ProgramFiles(x86)")):
            if basis and os.path.isfile(os.path.join(basis, "7-Zip", "7z.exe")):
                return os.path.join(basis, "7-Zip", "7z.exe")
    return None


def _ordnergroesse(ziel):
    n = 0
    for verz, _, dateien in os.walk(ziel):
        for d in dateien:
            try:
                n += os.path.getsize(os.path.join(verz, d))
            except OSError:
                pass                      # a file 7-Zip is just writing
    return n


def entpacken_mit_7zip(programm, pfad, ziel, zeitgrenze=600):
    """Unpack with 7-Zip: check the name list first, then unpack into the empty folder, then check that only
    regular files were created inside the folder."""
    os.makedirs(ziel, exist_ok=True)
    if os.listdir(ziel):
        raise SiebenZipFehler("target folder is not empty")
    liste = subprocess.run([programm, "l", "-slt", "-ba", "-sccUTF-8", "--", pfad], capture_output=True,
                           timeout=zeitgrenze, encoding="utf-8", errors="replace")
    if liste.returncode != 0:
        raise SiebenZipFehler("7-Zip cannot read the archive")
    zeilen = liste.stdout.splitlines()
    namen = [z[len("Path = "):] for z in zeilen if z.startswith("Path = ")]
    if not namen or len(namen) > MAX_DATEIEN:
        raise SiebenZipFehler("archive empty or with too many entries")
    if any(z.startswith("Symbolic Link = ") and z.strip() != "Symbolic Link =" for z in zeilen):
        raise SiebenZipFehler("link in the archive")
    for n in namen:
        sicherer_name(n)
    deklariert = 0
    for z in zeilen:
        if z.startswith("Size = ") and z[7:].strip().isdigit():
            deklariert += int(z[7:].strip())
        if z.startswith("Attributes = ") and any(re.fullmatch(r"l[rwxsStT-]{9}", t) for t in z[13:].split()):
            raise SiebenZipFehler("link in the archive")
    if deklariert > MAX_GESAMT:
        raise SiebenZipFehler("archive larger than 4 GiB unpacked")
    # the declared sizes may lie: watch the folder while 7-Zip unpacks and stop it above the limit
    proz = subprocess.Popen([programm, "x", "-y", "-snl-", f"-o{ziel}", "--", pfad],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ende = time.monotonic() + zeitgrenze
    try:
        while True:
            try:
                rc = proz.wait(timeout=0.5)
                break
            except subprocess.TimeoutExpired:
                pass
            if time.monotonic() > ende:
                raise SiebenZipFehler("7-Zip took too long to unpack the archive")
            if _ordnergroesse(ziel) > MAX_GESAMT:
                raise SiebenZipFehler("archive larger than 4 GiB unpacked")
    finally:
        if proz.poll() is None:
            proz.kill()
            proz.wait()
    if rc != 0:
        raise SiebenZipFehler("7-Zip could not unpack the archive")
    wurzel = os.path.realpath(ziel)
    gesamt = 0
    for verz, ordner, dateien in os.walk(ziel):
        for d in ordner + dateien:
            p = os.path.join(verz, d)
            if os.path.islink(p) or os.path.commonpath([wurzel, os.path.realpath(p)]) != wurzel:
                raise SiebenZipFehler("link or path outside the target folder unpacked")
        gesamt += sum(os.path.getsize(os.path.join(verz, d)) for d in dateien)
    if gesamt > MAX_GESAMT:
        raise SiebenZipFehler("archive larger than 4 GiB unpacked")
    return len(namen)
