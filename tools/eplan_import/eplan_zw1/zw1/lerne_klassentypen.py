"""Learn class-dependent property types from .zw1 archives (daten_typen/klassentypen.json).

    python lerne_klassentypen.py <archive.zw1 | folder with .zw1> ... [--je-klasse 40]

Background: the type of a property id is not the same in every class (eb01/eb03 are texts in the connection point
objects of the function definitions, 2-byte values elsewhere; efe0 is a text in pages of class 4). With the global
type such a record either does not parse at all, or only because the parser invents new property ids for the
misread bytes.

Method (from the data only): per file and record class, collect a sample from all archives; quality of a record =
(fails?, number of invented ids). A type must fit all records of the class at once - a single record is often
ambiguous (the text "X" is byte-identical to the 2-byte number 88). Hence coordinate descent over the whole sample:
for each id try every other type, keep it if the summed quality improves, repeat until nothing improves. Identical
records count once (the function definition library is in every archive). Then a new round: collect again with the
learned types - records that only stand out now join the sample - until no class changes any more. Result: the
types that differ for the class.
"""
import collections
import json
import os
import shutil
import sys
import tempfile

os.environ["EOD_AUTO"] = "1"
HIER = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HIER)
import eodlib  # noqa: E402
from eod_trace import load_types  # noqa: E402
import eplan_fktdef  # noqa: E402
from eod_lauf import _entpacken  # noqa: E402

DATEIEN = ["Connection.eod", "Function.eod", "Page.eod", "Location.eod", "Potential.eod", "ArticleRef.eod",
           "Article.eod", "IPoint.eod", "Relation.eod", "Plc.eod"]
FCTDEF = "FctDefLib.fdb/FctDef.eod"
ALTERNATIVEN = ["str", "s2", "b1", "i4", "ref", "d8"]
ZIEL = os.path.join(HIER, "daten_typen", "klassentypen.json")


def guete(strom, typen, tail):
    try:
        _, neu = eodlib.parse_stream(strom, typen, learn=True, tail=tail, budget=20000, alt={})
        return (0, len(neu))
    except (eodlib.Fail, eodlib.Budget, TypeError, ValueError, OverflowError, RecursionError):
        return (1, 0)                       # parser errors with an unsuitable trial type count as failure


def ids(strom, typen, tail):
    """Ids that occur in the record: from reading with the initial types; if that fails, all known ids whose
    bytes are in the stream."""
    try:
        p, _ = eodlib.parse_stream(strom, typen, learn=True, tail=tail, budget=20000, alt={})
    except (eodlib.Fail, eodlib.Budget):
        return {pid for pid in typen if pid.to_bytes(2, "little") in strom}
    aus = set()

    def geh(props):
        for pid, ty, v in props:
            if pid not in (0xffff, 0x0380, 0x0381):
                aus.add(pid)
            if ty == "obj":
                geh(v[1])
    geh(p)
    return aus


def texte(saetze_, typen):
    """Ids mostly followed by a text in the records of the class: at least two readable UTF-8 characters and a
    null byte, the next two bytes after it again a property id (>= 0xe000) or the end 00 00.
    Several such ids often have to be switched together - switched one by one, each makes the record worse."""
    treffer, alle = collections.Counter(), collections.Counter()
    for strom, _tail in saetze_:
        for pos in range(len(strom) - 4):
            pid = strom[pos] | strom[pos + 1] << 8
            if pid < 0xe000 or pid == 0xffff or typen.get(pid) in ("str", "obj"):
                continue
            alle[pid] += 1
            e = strom.find(b"\x00", pos + 2)
            if e < pos + 4 or e + 3 > len(strom):
                continue
            try:
                txt = strom[pos + 2:e].decode("utf-8")
            except UnicodeDecodeError:
                continue
            if any(ord(ch) < 32 and ch not in "\t\r\n" for ch in txt):
                continue
            nx = strom[e + 1] | strom[e + 2] << 8
            if nx >= 0xe000 or nx == 0:
                treffer[pid] += 1
    return {p: (n, alle[p]) for p, n in treffer.items()}


def lerne_klasse(saetze_, typen, text=None):
    """Text detector, then coordinate descent over all records of a class; returns {pid: type} of the changes."""
    jetzt = dict(typen)

    def summe0(ty):
        f = n = 0
        for strom, tail in saetze_:
            g = guete(strom, ty, tail)
            f += g[0]
            n += g[1]
        return (f, n)
    probe = dict(jetzt)
    text = text if text is not None else texte(saetze_, typen)    # trace over all records, not only the sample
    for pid, (n, alle) in text.items():
        if n >= 3 and n >= 0.3 * alle:
            probe[pid] = "str"
    if summe0(probe) < summe0(jetzt):
        jetzt = probe

    def summe(ty):
        f = n = 0
        for strom, tail in saetze_:
            g = guete(strom, ty, tail)
            f += g[0]
            n += g[1]
        return (f, n)
    g = summe(jetzt)
    geaendert = {p: t for p, t in jetzt.items() if t != typen.get(p)}
    for _runde in range(8):
        kandidaten = set()
        for strom, tail in saetze_:
            kandidaten |= ids(strom, jetzt, tail)
        kandidaten = {p for p in kandidaten if p >= 0xe000}
        besser = False
        for pid in sorted(kandidaten):
            for ty in ALTERNATIVEN:
                if ty == jetzt.get(pid):
                    continue
                probe = dict(jetzt)
                probe[pid] = ty
                gp = summe(probe)
                if gp < g:
                    g, jetzt = gp, probe
                    geaendert[pid] = ty
                    besser = True
        if not besser or g == (0, 0):
            break
    # Equally readable as text or as a short number (one character "1" = 2-byte number 49): text, if the same id
    # carries longer texts elsewhere in the class
    for pid in sorted(p for p in text if jetzt.get(p) in ("s2", "b1") and text[p][0] >= 2):
        probe = dict(jetzt)
        probe[pid] = "str"
        gp = summe(probe)
        if gp <= g:
            g, jetzt = gp, probe
            geaendert[pid] = "str"
    return {p: t for p, t in geaendert.items() if t != typen.get(p)}, g


def saetze(ordner, datei):
    if datei == FCTDEF:
        for _rid, cls, strom, tail in eplan_fktdef._saetze(os.path.join(ordner, "FctDefLib.fdb"), "FctDef.eod") or []:
            yield cls, strom, tail
        return
    if not os.path.exists(os.path.join(ordner, datei)):
        return
    eodlib.BASE = ordner
    for r in eodlib.records(datei):
        if r["stream"] is not None:
            yield r["cls"], r["stream"], 8 if r["mode"] == "inline" else 0


def klassen_typen(typen, erg, datei, cls):
    """Global types plus the ones already learned for the class."""
    return {**typen, **{int(p, 16): ty for p, ty in erg.get(datei, {}).get(str(cls), {}).items()}}


def sammle_archiv(archiv, typen, erg, proben, je_klasse, gute, spur, schon):
    """Collect records that do not read perfectly per (file, class), at most je_klasse per archive; plus as many
    perfectly readable ones (gute), so that a change that spoils them counts in the quality. Identical records
    (the same function definition library is in every archive) count once (schon = streams already seen)."""
    tmp = tempfile.mkdtemp(prefix="klassentypen_")
    try:
        os.rmdir(tmp)
        _entpacken(archiv, tmp)          # own 7z reader, 7-Zip only for other packing methods
        for datei in DATEIEN + [FCTDEF]:
            gesehen, gut = collections.Counter(), collections.Counter()
            for cls, strom, tail in saetze(tmp, datei):
                schluessel = (datei, hash(strom))
                if schluessel in schon:
                    continue
                schon.add(schluessel)
                ty = klassen_typen(typen, erg, datei, cls)
                if spur is not None:
                    for pid, (n, alle) in texte([(strom, tail)], ty).items():
                        spur[(datei, cls)][pid][0] += n
                        spur[(datei, cls)][pid][1] += alle
                if guete(strom, ty, tail) == (0, 0):
                    if gut[cls] < je_klasse:
                        gut[cls] += 1
                        gute[(datei, cls)].append((strom, tail))
                    continue
                if gesehen[cls] < je_klasse:
                    gesehen[cls] += 1
                    proben[(datei, cls)].append((strom, tail))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main(argv):
    je_klasse = int(argv[argv.index("--je-klasse") + 1]) if "--je-klasse" in argv else 4
    archive = []
    for a in argv:
        if a.startswith("--") or a.isdigit():
            continue
        if os.path.isdir(a):
            archive += sorted(os.path.join(a, n) for n in os.listdir(a) if n.lower().endswith(".zw1"))
        else:
            archive.append(a)
    typen = load_types()
    erg = collections.defaultdict(dict)
    spur = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0]))
    # Rounds: collect again with the learned types until no class has imperfectly readable records left that a type
    # change improves (records that only stand out with the new types join the sample this way)
    for runde in range(1, 5):
        proben, gute = collections.defaultdict(list), collections.defaultdict(list)
        schon = set()
        for a in archive:
            print("sammle", runde, os.path.basename(a), flush=True)
            sammle_archiv(a, typen, erg, proben, je_klasse, gute, spur if runde == 1 else None, schon)
        geaendert = False
        for (datei, cls), schlecht in sorted(proben.items()):
            saetze_ = schlecht + gute[(datei, cls)][:len(schlecht)]
            ty = klassen_typen(typen, erg, datei, cls)
            vorher = (sum(guete(s_, ty, t_)[0] for s_, t_ in saetze_), len(saetze_))
            aend, g = lerne_klasse(saetze_, ty, {p: tuple(v) for p, v in spur[(datei, cls)].items()})
            print("Runde", runde, datei, cls, "Sätze", len(saetze_), "scheitern vorher", vorher[0], "nachher", g[0],
                  "erfunden", g[1], {"%04x" % p: t for p, t in aend.items()}, flush=True)
            if aend:
                geaendert = True
                alt_ = erg[datei].get(str(cls), {})
                alt_.update({"%04x" % p: t for p, t in aend.items()})
                erg[datei][str(cls)] = {p: alt_[p] for p in sorted(alt_) if alt_[p] != typen.get(int(p, 16))}
        if not geaendert:
            break
    json.dump({"quelle": "learned from .zw1 archives with lerne_klassentypen.py (quality: every record of the "
                         "class reads completely, no invented ids)", "typen": erg}, open(ZIEL, "w", encoding="utf-8"), indent=1,
              sort_keys=True)
    print("written:", ZIEL)


if __name__ == "__main__":
    main(sys.argv[1:])
