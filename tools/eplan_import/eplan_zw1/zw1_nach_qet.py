"""EPLAN project archive (.zw1) -> editable QElectroTech project (symbols, conductors, report arrows, lists).

    python zw1_nach_qet.py <project.zw1> [target.qet] [--unpacked DIR] [--pdf] [--collection] [--stop-on-eof]
    python zw1_nach_qet.py --check

File > Import EPLAN project in QElectroTech runs this program for a .zw1: it unpacks the archive itself and
passes the folder with --unpacked. Run on its own, the program unpacks the archive with its own 7z reader
(zw1/sieben_z.py, Python standard library), or with 7-Zip for packing methods the standard library lacks.
--check only says whether everything the import needs is there (exit code 0).
Output: one line "PROGRESS <percent> <step> [<n> <of>]" per step and "done: <project>" at the end.

What a .zw1 holds: the EPLAN project as EPLAN packs it for backup (a 7-Zip archive): one database file per
kind of object (Function.eod, Page.eod, Connection.eod, IPoint.eod, Article.eod, ...), the symbol libraries
the project uses (*.sdb), the function definitions (FctDefLib.fdb), the forms and the project settings. The
records hold EPLAN properties; the property numbers are those of the EPLAN help and API (20006 device tag,
20030 terminal number, 22003 order number, ...). How the records and value types are laid out is read from
the archives themselves: zw1/daten_typen holds the value type of every property id as learned from archives
(votes_*.json, seed*.json) and the types that differ per record class (klassentypen.json, made by
zw1/lerne_klassentypen.py). Records the decoder cannot read are counted in the import report.

What the import makes (zw1/eplan_nach_qet.py): one folio per page; each function with the symbol of the
EPLAN symbol library in the archive as an element with its terminals; conductors between the terminals
where EPLAN connected them; interruption points as linked report arrows; coils and contacts linked as master
and slave; device and PLC boxes; the page frame and other page graphics as folio graphics; terminal
diagrams, cable overview and parts list as table folios. The elements made from the EPLAN symbols live only
in the project; --collection also keeps them in the user collection (folder EPLAN_import/ZW1).

Beside the project it writes <name>_import_report.txt: what was read, what was made and what was left out.

The program writes no .qet by hand: it lets a headless QElectroTech carry out a list of edit operations
through the scripting API (misc/qet-mcp/qet_mcp.py), then adds the folio graphics to the saved file.
--stop-on-eof (the import dialog passes it): when standard input closes, stop the QElectroTech runs this
program started and exit with code 3.
"""
import re
import atexit
import collections
import datetime
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape as xml_escape

HIER = os.path.dirname(os.path.abspath(__file__))
ZW1 = os.path.join(HIER, "zw1")
sys.path.insert(0, HIER)
sys.path.insert(0, ZW1)
import qet_backend                                             # noqa: E402

ORDNER = "EPLAN_import/ZW1"           # folder of the kept elements in the user collection (--collection)
GRUPPEN = {"element": "elements", "conductor": "conductors", "input": "inputs", "shape": "shapes",
           "image": "images"}
_KINDER, _AUFRAEUMEN = [], []
_STOP, _FERTIG = threading.Event(), threading.Event()


class ImportFehler(RuntimeError):
    """The archive cannot be imported; the message says why."""


def _fortschritt(prozent, schritt):
    """One line for the progress bar of QElectroTech's import dialog, which translates the step."""
    print(f"PROGRESS {int(prozent)} {schritt}", flush=True)


def _stop_on_eof():
    """--stop-on-eof: when standard input closes, kill the processes started since (the QElectroTech runs),
    remove the working folder and exit with code 3."""
    popen_init = subprocess.Popen.__init__

    def init(self, *a, **k):
        popen_init(self, *a, **k)
        _KINDER.append(self)
    subprocess.Popen.__init__ = init

    def wache():
        try:
            # os.read, not sys.stdin: a thread blocked in the buffered reader holds its lock, and Python
            # aborts at shutdown when it cannot take it
            while os.read(0, 4096):
                pass
        except Exception:
            pass
        _STOP.set()
        for p in list(_KINDER):
            try:
                p.kill()
            except Exception:
                pass
        for d in _AUFRAEUMEN:
            shutil.rmtree(d, ignore_errors=True)
        print("stopped", flush=True)
        _FERTIG.set()
        os._exit(3)

    def beenden():
        if _STOP.is_set():
            _FERTIG.wait(10)
            os._exit(3)
    atexit.register(beenden)
    threading.Thread(target=wache, daemon=True).start()


def lesbarkeit(parsed):
    """{file: (readable, all)} of the decoded records."""
    return {f: (sum(1 for e in r.values() if e.get("props")), len(r)) for f, r in (parsed or {}).items() if r}


def pruefe_lesbarkeit(les):
    """Reject the archive when the pages or the functions of its EPLAN version cannot be read, instead of
    writing an empty or incomplete project."""
    seiten, seiten_n = les.get("Page.eod", (0, 0))
    funk, funk_n = les.get("Function.eod", (0, 0))
    if not seiten_n or not funk_n:
        raise ImportFehler("The archive holds no schematic pages or functions.")
    if seiten == 0 or funk < 0.9 * funk_n:
        raise ImportFehler(
            f"This EPLAN archive cannot be imported yet: {seiten} of {seiten_n} page records and {funk} of "
            f"{funk_n} function records are readable (the records of this EPLAN version are packed "
            "differently). No project was written.")


def zaehlen(qet):
    """What the written project holds: folios, elements, conductors, texts, shapes, pictures, embedded elements."""
    wurzel = ET.parse(qet).getroot()
    z = collections.Counter()
    for d in wurzel.iter("diagram"):
        z["folios"] += 1
        for tag, gruppe in GRUPPEN.items():
            for g in d.findall(gruppe):
                z[gruppe] += len(g.findall(tag))
    sammlung = wurzel.find("collection")
    z["embedded"] = len(list(sammlung.iter("element"))) if sammlung is not None else 0
    return dict(z)


def _weiter_nach_fehler(q):
    """qet_edit skips every operation after the first one that fails. An import has thousands that do not build on
    each other. So a failed operation no other one refers to (no "id", no folio made or removed) is reported and the
    rest still runs."""
    if getattr(q, "_import_weiter", False):
        return
    urspruenglich = q._build_script

    def bauen(operations, output):
        frei = {i for i, op in enumerate(operations) if not op.get("id") and "folio" not in str(op.get("op"))}
        return re.sub(r"^(  if \(v(\d+) === false .*\) )stop = true;$",
                      lambda m: m.group(1) + "{}" if int(m.group(2)) in frei else m.group(0),
                      urspruenglich(operations, output), flags=re.M)
    q._build_script, q._import_weiter = bauen, True


def _erzeuger(binary, elemente, zeitgrenze=3000):
    """The runner of planvorlagen.Plan: a new project, the operations applied by a headless QElectroTech that
    sees the element folder @p elemente of this run as its company collection; then the blank title block."""
    import qet_plan
    q = qet_backend.mcp()
    _weiter_nach_fehler(q)

    def erzeuge(leer, out, ops, title, folios, author):
        os.environ["QET_COMPANY_ELEMENTS_DIR"] = os.path.abspath(elemente)
        os.environ.setdefault("QET_SCRIPT_TIMEOUT_MS", str(zeitgrenze * 1000))
        neu = q.tool_project_new(binary, leer, title=title, folios=folios, author=author, overwrite=True,
                                 timeout=zeitgrenze)
        if not neu.get("ok", True) and not os.path.isfile(leer):
            # not a problem of the archive: say so, with the exit code (0xC0000135/0xC0000139 = a DLL missing or of
            # another version, e.g. Qt of another program first on PATH)
            code = neu.get("exit_code")
            raise ImportFehler("QElectroTech did not start or did not write the new project"
                               + (f" (exit code 0x{code & 0xFFFFFFFF:08X})" if isinstance(code, int) and code else "")
                               + f": {neu.get('hint') or neu}")
        r = q.tool_edit(binary, leer, ops, out, timeout=zeitgrenze)
        try:
            os.remove(leer)
        except OSError:
            pass
        if r.get("timed_out"):
            raise RuntimeError(f"QElectroTech did not finish within {zeitgrenze} s")
        if not os.path.isfile(out):
            raise RuntimeError(f"QElectroTech did not write {out}: {r.get('hint') or r.get('error')}")
        # the frame and title block of the EPLAN page come as folio graphics: an empty template, embedded
        qet_plan.embed_blank_title_block(out)
        return r
    return erzeuge


def _behalten(elemente, wurzel):
    """--collection: the elements made from the EPLAN symbols into the user collection @p wurzel, under ORDNER.
    -> number of files written."""
    quelle = os.path.join(elemente, "EPLAN-Import")
    if not os.path.isdir(quelle):
        return 0
    ziel = os.path.join(wurzel, *ORDNER.split("/"))
    n = 0
    for verz, _, dateien in os.walk(quelle):
        for d in dateien:
            if not d.endswith(".elmt"):
                continue
            z = os.path.join(ziel, os.path.relpath(verz, quelle), d)
            os.makedirs(os.path.dirname(z), exist_ok=True)
            shutil.copyfile(os.path.join(verz, d), z)
            n += 1
    for verz, _, _ in os.walk(ziel):           # folder names for the collection panel
        if not os.path.exists(os.path.join(verz, "qet_directory")):
            name = "EPLAN import (.zw1)" if os.path.samefile(verz, ziel) else os.path.basename(verz)
            name = xml_escape(name)              # a folder name with & or < must not break the file
            with open(os.path.join(verz, "qet_directory"), "w", encoding="utf-8") as f:
                f.write(f'<qet-directory>\n    <names>\n        <name lang="en">{name}</name>\n'
                        '    </names>\n</qet-directory>\n')
    return n


def _bericht(archiv, ziel, binary, b, z, les, behalten):
    """The import report: what was read from the archive and what the project holds."""
    import eod_lauf
    nicht = b.get("verbindungen_nicht_gezeichnet", {})
    fehl = b.get("qet_operationen_fehlgeschlagen", [])
    verloren = sum(v for k, v in nicht.items() if k in ("offenes Ende", "Endpunkt fehlt"))
    luecken = []
    if fehl:
        luecken.append(f"{len(fehl)} QElectroTech operation(s) failed")
    if verloren:
        luecken.append(f"{verloren} connection(s) without an end point left out")
    if b.get("bilder_nicht_uebernommen"):
        luecken.append(f"{b['bilder_nicht_uebernommen']} picture(s) left out")
    if b.get("funktionen_nur_anschlusspunkte"):
        luecken.append(f"{b['funktionen_nur_anschlusspunkte']} function(s) without symbol graphics only as "
                       "connection points")
    gruende = {"ohne Seite": "not placed in EPLAN", "blattübergreifend": "across pages (by report arrows)",
               "doppelt/deckungsgleich": "duplicate or on one point", "offenes Ende": "open end",
               "Endpunkt fehlt": "end point missing"}
    zeilen = [
        f"EPLAN project archive import - {datetime.datetime.now():%Y-%m-%d %H:%M}",
        f"Source: {archiv}",
        f"Target: {ziel}",
        f"Made by: {binary}",
        f"Unpacked by: {eod_lauf.ENTPACKT_MIT}",
        "Status: " + ("no gaps found" if not luecken else "WITH GAPS - " + "; ".join(luecken)),
        "",
        "In the QElectroTech project (counted in the saved file):",
        f"  folios: {z.get('folios', 0)}",
        f"  elements (symbols, arrows, connection points): {z.get('elements', 0)}",
        f"  conductors: {z.get('conductors', 0)}",
        f"  texts: {z.get('inputs', 0)}, shapes: {z.get('shapes', 0)}, pictures: {z.get('images', 0)}",
        f"  embedded elements: {z.get('embedded', 0)}",
        f"  elements kept in the user collection: {behalten}",
        "",
        "From the EPLAN archive:",
        "  readable records: " + ", ".join(f"{k.replace('.eod', '')} {a}/{n}" for k, (a, n) in sorted(les.items())),
        f"  pages: {b.get('seiten', 0)}",
        f"  functions with an EPLAN symbol: {b.get('funktionen_mit_symbol', 0)}; only as connection points "
        f"(no symbol graphics in the archive): {b.get('funktionen_nur_anschlusspunkte', 0)}",
        f"  black boxes: {b.get('blackbox', 0)} (functions in them {b.get('im_kasten', 0)}), "
        f"contacts linked to their master: {b.get('verknuepft', 0)}",
        f"  symbol variants: {b.get('symbolvarianten', 0)}, unreadable variant records: "
        f"{b.get('variantensaetze_unlesbar', 0)}",
        f"  connections drawn as conductors: {b.get('verbindungen_gezeichnet', 0)}",
        f"  connections not drawn as conductors: {sum(nicht.values())} "
        + (str({gruende.get(k, k): v for k, v in nicht.items()}) if nicht else ""),
        f"  report arrows without partner: {b.get('offene_pfeile', 0)}",
        f"  pictures left out: {b.get('bilder_nicht_uebernommen', 0)} {b.get('bilder_nicht_uebernommen_dateien') or ''}",
        f"  form placeholders without a value: {b.get('normblatt_platzhalter_ohne_wert') or 0}",
        f"  text widths: {b.get('schriftbreiten', '')}",
        f"  QElectroTech operations: {b.get('qet_operationen', 0)}, failed: {len(fehl)}"
        + (f" - first: {fehl[:5]}" if fehl else ""),
    ]
    w = b.get("leitungswege", {})
    zeilen += ["", "Wire names:",
               f"  nets named as stored in EPLAN: {w.get('leiter_num_eplan', 0)}; "
               f"from a text beside the wire (EPLAN stores none): {w.get('leiter_num_text', 0)}"]
    zeilen += [f"  {h}" for h in b.get("leiterdaten_hinweise", [])]
    return "\n".join(zeilen) + "\n"


def umsetzen(archiv, ziel_qet, entpackt=None, sammlung=False):
    """Translate the archive @p archiv into the project @p ziel_qet. entpackt: the folder the archive was unpacked
    into already; sammlung: also keep the elements made from the EPLAN symbols in the user collection.
    -> the written project."""
    archiv, ziel_qet = os.path.abspath(archiv), os.path.abspath(ziel_qet)
    if not os.path.isfile(archiv):
        raise ImportFehler(f"archive not found: {archiv}")
    binary = qet_backend.binary()
    arbeit = tempfile.mkdtemp(prefix="qet-zw1-import-")
    _AUFRAEUMEN.append(arbeit)
    try:
        elemente = os.path.join(arbeit, "elements")
        shutil.copytree(os.path.join(ZW1, "elemente"), elemente)
        from planvorlagen import symbole as S, blatt as B
        import eplan_nach_qet as NQ
        import eod_zwischen
        S.COMPANY = elemente
        B.ERZEUGER = _erzeuger(binary, elemente)
        NQ.FORTSCHRITT = lambda p, s: _fortschritt(min(95, p), s)
        projekt = os.path.join(arbeit, "result", os.path.basename(ziel_qet))
        os.makedirs(os.path.dirname(projekt))
        try:
            NQ.umsetzen(archiv, projekt, os.path.join(arbeit, "work"), entpackt=entpackt,
                        pruefung=lambda parsed: pruefe_lesbarkeit(lesbarkeit(parsed)))
        except ImportFehler:
            raise
        except Exception as e:
            if not os.path.isfile(projekt):
                raise ImportFehler("The archive could not be read completely (EPLAN version or record format not "
                                   f"supported): {type(e).__name__}: {e}") from e
            raise
        _fortschritt(96, "checking")
        zahlen = zaehlen(projekt)
        b = dict(NQ.BERICHT)
        if not b.get("seiten") or not zahlen.get("elements"):
            raise ImportFehler(f"The import gave no usable project (EPLAN pages {b.get('seiten', 0)}, elements "
                               f"{zahlen.get('elements', 0)}); nothing was saved.")
        behalten = 0
        if sammlung:
            wurzel = qet_backend.user_collection()
            if wurzel:
                behalten = _behalten(elemente, wurzel)
            else:
                print("No user collection found (QET_CUSTOM_ELEMENTS_DIR): the elements stay in the project only.")
        os.makedirs(os.path.dirname(ziel_qet), exist_ok=True)
        shutil.copyfile(projekt, ziel_qet)
        text = _bericht(archiv, ziel_qet, binary, b, zahlen, lesbarkeit(eod_zwischen.PARSED), behalten)
        with open(os.path.splitext(ziel_qet)[0] + "_import_report.txt", "w", encoding="utf-8") as f:
            f.write(text)
        print(f"folios {zahlen.get('folios', 0)}, elements {zahlen.get('elements', 0)}, conductors "
              f"{zahlen.get('conductors', 0)}, failed operations {len(b.get('qet_operationen_fehlgeschlagen', []))}")
        return ziel_qet
    finally:
        shutil.rmtree(arbeit, ignore_errors=True)


def standard_ziel(archiv):
    """<folder of the archive>/<name of the archive>.qet, as QElectroTech's import dialog proposes it."""
    return os.path.splitext(os.path.abspath(archiv))[0] + ".qet"


def pruefen():
    """--check: whether this Python runs the import -> (ok, message)."""
    if sys.version_info < (3, 9):
        return False, f"Python 3.9 or later is needed, this is {sys.version.split()[0]}"
    try:
        import eplan_nach_qet  # noqa: F401
        qet_backend.mcp()
        qet_backend.binary()
    except Exception as e:
        return False, str(e)
    return True, "ok"


def main(argv):
    if "--check" in argv:
        ok, meldung = pruefen()
        print(meldung)
        return 0 if ok else 1
    if "--stop-on-eof" in argv:
        _stop_on_eof()
    args, entpackt, i = [], None, 0
    while i < len(argv):
        a = argv[i]
        if a == "--unpacked" and i + 1 < len(argv):
            entpackt = argv[i + 1]
            i += 2
            continue
        if not a.startswith("--"):
            args.append(a)
        i += 1
    if not args:
        print(__doc__.split("\n\n")[0])
        return 2
    archiv = args[0]
    ziel = args[1] if len(args) > 1 else standard_ziel(archiv)
    try:
        erg = umsetzen(archiv, ziel, entpackt=entpackt, sammlung="--collection" in argv)
    except ImportFehler as e:
        print(f"error: {e}", flush=True)
        return 1
    if "--pdf" in argv:
        _fortschritt(97, "pdf")
        q = qet_backend.mcp()
        print("pdf:", q.tool_export(qet_backend.binary(), erg, "pdf", os.path.splitext(erg)[0] + ".pdf",
                                    timeout=3600).get("ok"))
    _fortschritt(100, "done")
    print("done:", erg)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
