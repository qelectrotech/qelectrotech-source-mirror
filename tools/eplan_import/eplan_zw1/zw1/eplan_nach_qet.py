"""EPLAN project archive (.zw1) -> QElectroTech project: the translation, run by ../zw1_nach_qet.py.

What it makes:
- one folio per EPLAN page with its title and structure (=plant+location/page);
- per function the symbol of the EPLAN symbol library embedded in the archive (library, symbol number, variant
  A-P) as a QElectroTech element with terminals at the EPLAN connection points, placed at the EPLAN insertion
  point; written once per variant under EPLAN-Import/<library>/ (eplan_grafik.py);
- device tags as EPLAN shows them (without the =/+ of the page or structure box, without the part of the device
  box), connection point designations, terminal numbers, wire colours and cable types where EPLAN puts them;
- device boxes / black boxes, structure boxes (dash-dotted) and cable definition lines from the extent of the
  function; free page graphics (lines, arcs, rectangles, texts) and angles/branches as folio shapes;
- every connection of a page as a conductor between the symbol terminals (from Connection.eod);
- interruption points (IPoint) as linked report arrows, potential points (e.g. PE) as points;
- then terminal diagrams, cable overview and parts list from the EPLAN evaluations (table folios).
Functions without a symbol in the archive come in as connection points.

The elements made from the EPLAN symbols are written to the folder symbole.COMPANY of the run, which
QElectroTech sees as its company collection for that run only; it embeds them in the project. Whether they are
also kept in the user collection is up to the caller (zw1_nach_qet.py --collection)."""
import collections
import csv
import hashlib
import math
import os
import re
import sys

HIER = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HIER))                      # parent folder with the plan templates
sys.path.insert(0, HIER)
from planvorlagen import Plan, listen as L                     # noqa: E402
from planvorlagen import symbole as S                          # noqa: E402
from eod_lauf import importieren, archivordner                # noqa: E402
import eod_zwischen                                            # noqa: E402
import eplan_grafik as G                                       # noqa: E402
import eod_symbole as E                                        # noqa: E402
import wege as W                                                # noqa: E402
import eplan_einstellungen as EST                               # noqa: E402
import eplan_bibliothek as BIB                                 # noqa: E402
import eplan_kontaktspiegel as KS                              # noqa: E402
import eplan_fktdef as FD                                      # noqa: E402

PUNKT = S.ANSCHLUSSPUNKT
# generated symbols (EPLAN library symbols, no project data) in the element collection
SYMBOLE = "EPLAN-Import"
VARIANTE = "ABCDEFGHIJKLMNOP"
# properties whose texts are shown at symbols (EPLAN property numbers): terminal number, wire colour/number,
# cross-section, function text, technical characteristics, cable type/data
ZEIGEN = {20030, 20100, 20400, 20901, 31004, 31002, 20011, 20027, 20031, 20040, 20041, 20042, 20043, 20045, 20046, 20047}
# article properties (EPLAN number -> parts list column) for property texts at symbols and boxes
ARTIKEL_SPALTE = {22002: "Typnummer (22002)", 22003: "Bestellnummer (22003)", 22004: "Bezeichnung 1 (22004)",
                  22005: "Bezeichnung 2 (22005)", 22007: "Hersteller (22007)", 22017: "Technische Kenngrößen (22017)"}
# article properties as seen from the function (indexed by the article, 1..50 = 20100[index]) -> property of the
# article itself; the EPLAN property list gives both the same name (20193 FUNC_ARTICLE_DESCR1 "Artikel: Bezeichnung 1"
# = 22004 ARTICLE_DESCR1, 20194 = 22005, 20919 Bestellnummer = 22003, 20920 Lieferant = 22008, 20921 Hersteller =
# 22007)
FUNKTION_ARTIKEL = {20193: 22004, 20194: 22005, 20919: 22003, 20920: 22008, 20921: 22007}
K = 1560 / 420                    # px per mm (A3 sheet 420 mm over 10 columns of 156 px)
X0, H_MM = 20, 297
FORTSCHRITT = None        # callback (percent, step) for the progress lines
FEHLENDE_ENDEN = []       # (reason, connection row, A found, B found) for diagnosis
BERICHT = {}              # figures of the last run for the import report


def _csv(out, name):
    return list(csv.DictReader(open(os.path.join(out, name), encoding="utf-8-sig"), delimiter=";"))


def _kv(props, pid):
    for p, t, v in props or []:
        if p == pid and t == "kv":
            return {str(k): s for k, _, s in v}
    return {}


def _objekt(typ, oid):
    """Key of a connection end object: a function by its ID, any other object (interruption point, potential,
    instance) by table and ID - record IDs are only unique within one table (an older archive numbers Function,
    IPoint and Potential each from 1)."""
    return oid if typ.startswith("Funktion") else f"{typ.split()[0]}:{oid}"


def _ende(r, s):
    """(object key, connection index) of end s ("A"/"B") of a row of Verbindungen_aufgeloest.csv; ValueError if the
    index is not readable."""
    return (_objekt(r[f"{s}_typ"], int(r[f"{s}_objekt_id"] or 0)), int(r[f"{s}_anschlussindex_0basiert"] or 0))


def _wert(props, pid):
    for p, t, v in props or []:
        if p == pid:
            return v
    return None


MASSSTAB = {}            # page -> scale (11048); positions on scaled pages are model dimensions


def _pos(props):
    o = _wert(props, 61201)
    if o:
        for q, _, v in o[1]:
            if q == 60762:
                seite = _wert(props, 60402)
                s = MASSSTAB.get(seite[1], 1.0) if seite else 1.0
                return (v[0] / s, v[1] / s) if s != 1.0 else v
    return None


def _de(text):
    """'de_DE@Einspeisung;en_US@Power supply;' -> 'Einspeisung'"""
    m = re.search(r"de_DE@([^;]*)", text or "")
    return G.ohne_uebersetzungsmarke(m.group(1) if m else (text or "").split(";")[0].split("@")[-1])


def _px(p):
    return round(X0 + p[0] * K), round((H_MM - p[1]) * K)


def _verschoben(f, d):
    """Move a primitive by d (mm) (put symbol graphics without a function onto the page)."""
    def v(q):
        return (q[0] + d[0], q[1] + d[1])
    if f[0] == "L":
        return ("L", v(f[1]), v(f[2])) + tuple(f[3:])          # line style, colour, width stay
    if f[0] == "A":
        return ("A", v(f[1])) + tuple(f[2:])
    if f[0] == "P":
        return ("P", [v(q) for q in f[1]]) + tuple(f[2:])
    return (f[0], v(f[1])) + tuple(f[2:])           # text ("T") or element information ("D")


def _symbolpfad(gr, lib, sid, vid, var, cache, rolle=None):
    """QET element for the EPLAN symbol variant (written once per import); None without graphics.
    rolle: master/slave for split devices (own file per role)."""
    key = (lib, vid, rolle)
    if key not in cache:
        formen, an = gr.formen(lib, vid), gr.anschluesse(lib, vid)
        if not formen and not an:
            cache[key] = None
            return None
        name = gr.symbolname(lib, sid)
        endung = "" if not rolle else ("_M" if rolle[0] == "master" else "_S" + rolle[1])
        datei = re.sub(r"[^A-Za-z0-9_.+-]", "_", name) + "_" + VARIANTE[(var or 0) % 16] + endung + ".elmt"
        rel = f"{SYMBOLE}/{lib.replace('.sdb', '')}/{datei}"
        ziel = os.path.join(S.COMPANY, *rel.split("/"))
        os.makedirs(os.path.dirname(ziel), exist_ok=True)
        xml = G.element_xml(f"EPLAN {lib.replace('.sdb', '')} {name} {VARIANTE[(var or 0) % 16]}", formen, an,
                            f"From the EPLAN symbol library {lib}, symbol {name}, variant {VARIANTE[(var or 0) % 16]} "
                            f"(EPLAN project archive import)")
        xml = G.mit_rolle(xml, rolle)
        if not os.path.exists(ziel) or open(ziel, encoding="utf-8").read() != xml:
            open(ziel, "w", encoding="utf-8").write(xml)
        cache[key] = (S.U + rel, an)
    return cache[key]


def _lagen(symbol, eigene):
    """Property texts of a placement: if the function has its own text positions, these are ALL visible texts
    (EPLAN copies the symbol defaults into the function on insertion; what is missing there was removed) - of the
    symbol only the per-connection texts remain (20028/20029). Without own positions the symbol defaults apply; a
    placement whose own texts are all invisible or on non-printing layers shows none (the terminal strip definition
    "+S1-XP0" on layer 202 beside the outlet-direction legend of a 2013 archive)."""
    if not eigene and not getattr(eigene, "eigene_texte", False):
        aus = G.Lagen(symbol)
        aus.relation = dict(getattr(symbol, "relation", {}))
        aus.boxbreite = dict(getattr(symbol, "boxbreite", {}))
        aus.boxart = dict(getattr(symbol, "boxart", {}))
        aus.stil = dict(getattr(symbol, "stil", {}))
        return aus
    aus = G.Lagen({k: v for k, v in symbol.items() if k[0] in (20028, 20029)})
    aus.update(eigene)
    aus.relation = dict(getattr(eigene, "relation", {}))
    aus.boxbreite = dict(getattr(eigene, "boxbreite", {}))
    aus.boxart = dict(getattr(eigene, "boxart", {}))
    aus.stil = {**{k: v for k, v in getattr(symbol, "stil", {}).items() if k[0] in (20028, 20029)},
                **getattr(eigene, "stil", {})}
    return aus


DIAGNOSE = [t for t in os.environ.get("EPLAN_DIAGNOSE", "").split("|") if t]   # texts whose origin is reported
KLEMMEN_BMK_VON_LINKS = os.environ.get("EPLAN_KLEMMEN_VON_LINKS", "1") == "1"
VORZEICHEN = {1000: "==", 1100: "=", 1101: ".", 1300: "++", 1200: "+", 1201: ".", 1500: "&", 1600: "#", 20012: "-",
              20015: ".", 20016: "-"}   # 20016: prefix of the second device tag level (DT "-W1-S1" stored as W/1/S/1)


def bmk_aus_format(fmt, werte):
    """Visible DT from the display format stored at the function (60145) with the values (60144):
    number = property value, [ID] = prefix of the level (=, +, -, .), <...> = group shown only if a value inside
    it is set. Examples: <20013><20014> -> "X6", <[1100]1100><[20012]20013<20014>> -> "=SB-A4"."""
    def gruppe(i):
        aus, belegt = "", False
        while i < len(fmt) and fmt[i] != ">":
            c = fmt[i]
            if c == "<":
                t, b, i = gruppe(i + 1)
                if b:
                    aus, belegt = aus + t, True
                i += 1
            elif c == "[":
                j = fmt.index("]", i)
                aus += VORZEICHEN.get(int(fmt[i + 1:j]), "")
                i = j + 1
            elif c.isdigit():
                j = i
                while j < len(fmt) and fmt[j].isdigit():
                    j += 1
                w = werte.get(int(fmt[i:j]), "")
                if w:
                    aus, belegt = aus + w, True
                i = j
            else:
                aus += c
                i += 1
        return aus, belegt, i
    try:
        return gruppe(0)[0]
    except (ValueError, IndexError):
        return None


def strukturteil(zeichen, wert, eigener):
    """Structure identifier of a cross-reference target in the context of the own page: nothing if equal; with
    sub-levels ("S1.7" from 1100 + 1101) the levels equal to the own page are left out and only their separators
    stay, as in EPLAN's output ("=S1.7" seen from "=S1.1" -> "=.7")."""
    if wert == eigener:
        return ""
    w, e = wert.split("."), eigener.split(".")
    if len(w) > 1 and len(w) == len(e):
        gleich = 0
        while gleich < len(w) - 1 and w[gleich] == e[gleich]:
            gleich += 1
        w = [""] * gleich + w[gleich:]
    return zeichen + ".".join(w)


# identifier blocks of a DT text in EPLAN order with the name of their block in the PLC scheme
# (SymbolicAddressFormat.Sep<name>Main / Sub); "-" = device tag, its "." = sub-counter
SYMB_BLOECKE = (("==", "FunctionalAssignment"), ("=", "PlantDesignation"), ("++", "PlaceOfInstallation"),
                ("+", "MountingLocation"), ("#", "UserDefined"))


def symb_schema(einst):
    """Separators of the format of the symbolic address of the project's PLC scheme (help
    plcprocessorgui_r_formatsymbolischeadresse: every prefix replaceable, DT always, connection optional) or None if
    the archive does not hold them (only the older settings layout of a 2013 archive does). Scheme =
    PlcProcessor.Scheme.LastUsed (the scheme last chosen in the PLC settings; a CPU-specific scheme is not in the
    2013 archive)."""
    name = einst.get("PlcProcessor.Scheme.LastUsed", "")
    vor = f"PlcProcessor.Scheme.{name}.Data.SymbolicAddressFormat."
    sep = {k[len(vor):]: w for k, w in einst.items() if name and k.startswith(vor + "Sep")}
    return sep or None


def symbolische_adresse_formatieren(dt, anschluss, sep, projekt_bloecke, ohne_klammern=False):
    """Symbolic address from the DT text of the sensor/actuator found by the PLC target tracking, its connection and
    the separators of the scheme (symb_schema): every prefix is replaced by its separator (help), e.g. "=S1.7+S1-K2"
    with connection "A1" and the TwinCat scheme of the Beckhoff sample (all separators "_", plant "") ->
    "S1_7_S1_K2_A1". Observed, not documented (Beckhoff sample, all 33 addresses on 14 sheets agree):
    - the connection designation of the sensor/actuator is appended with SepConnectionDesignation;
    - a plug designation keeps its ":" (the scheme has no separator for it): "=Band+S1-U1:-X06", 0 ->
      "Band_S1_U1:-X06_0";
    - a block the project uses (projekt_bloecke, here = and +) stays with its separator even where the device has
      none: "=MatZuf-S1", 4 -> "MatZuf__S1_4"; blocks the project does not use are left out;
    - the Main/Sub switches of the scheme (all stored ones are 1) do not change the result and are not read.
    ohne_klammern: setting "hide brackets in DT", which the help says also applies to the symbolic address."""
    if not dt:
        return ""
    if ohne_klammern:
        dt = re.sub(r"\(([^()]*)\)", r"\1", dt, count=1)
    kopf, rest = (dt[:dt.index("-")], dt[dt.index("-"):]) if "-" in dt else (dt, "")
    teile = dict.fromkeys((z for z, _ in SYMB_BLOECKE), None)
    for m in re.finditer(r"(==|=|\+\+|\+|#)([^=+#:]*)", kopf):
        teile[m.group(1)] = m.group(2)
    aus = ""
    for z, n in SYMB_BLOECKE:
        if teile[z] is None and z not in projekt_bloecke:
            continue
        haupt, *unter = (teile[z] or "").split(".")
        aus += sep.get(f"Sep{n}Main", z) + haupt + "".join(sep.get(f"Sep{n}Sub", ".") + u for u in unter)
    rest, _, stecker = rest.partition(":")
    for b in re.findall(r"-([^-]*)", rest):
        haupt, *unter = b.split(".")
        aus += sep.get("SepDeviceTag", "-") + haupt + "".join(sep.get("SepSubCounter", ".") + u for u in unter)
    if stecker:
        aus += ":" + stecker
    if anschluss:
        aus += sep.get("SepConnectionDesignation", ":") + anschluss
    return aus


QUERSCHNITT_EINHEIT = {"2": "sqmm", "3": "AWG", "4": "mm", "5": "KCM", "6": "MCM", "7": "Zoll", "8": '"', "9": "inch",
                       "10": "µm", "11": "kcmil", "12": "µm²"}      # 20068, otherwise mm²


def ziel_format(fmt):
    """True if fmt is a property format of the form [20201<property,...][SP][LF]... (20202) that format_auswerten
    can evaluate: every bracket is a property reference or a space/line feed."""
    teile = re.findall(r"\[([^\]]*)\]", (fmt or "").split("@@")[0])
    return bool(teile) and any(t.startswith("20201<") for t in teile) and \
        all(t.startswith("20201<") or t in ("SP", "LF") for t in teile)


def format_auswerten(fmt, wert):
    """Evaluate a property format 20202 ("[20201<20010,...][SP][20201<20040,...][LF]..."): wert(property) gives
    the value of a referenced property; SP = space, LF = line break. Spaces/breaks next to empty values and at the
    ends are dropped."""
    aus = []
    for t in re.findall(r"\[([^\]]*)\]", (fmt or "").split("@@")[0]):
        if t == "SP":
            aus.append(" ")
        elif t == "LF":
            aus.append("\n")
        else:
            m = re.match(r"20201<(\d+)", t)
            aus.append((wert(int(m.group(1))) or "") if m else "")
    text = re.sub(r" *\n *", "\n", "".join(aus))
    text = re.sub(r"\n+", "\n", re.sub(r" +", " ", text))
    return text.strip(" \n")


def nur_verbindungsstuecke(formen):
    """True for the graphics of a corner/branch symbol without a dot: only short lines between the insertion point
    and the stub ends on its axes (corner: two stubs; T-piece with target definition: stubs plus the diagonal between
    two stub ends, EPLAN help egedgui_d_tstueck). EPLAN draws them as part of the connection line running through the
    symbol (and may show a T-piece as a dot instead, project setting "Display connection branches", which an archive
    of EPLAN 2.2 does not store); QET routes the conductor between the end points itself, so the stubs would float as
    marks beside it."""
    if not formen:
        return False

    def auf_achse(q):
        return math.hypot(*q) <= 5.0 and min(abs(q[0]), abs(q[1])) <= 1e-3

    for f in formen:
        if not f or f[0] != "L" or not (auf_achse(f[1]) and auf_achse(f[2])):
            return False
        if math.hypot(f[2][0] - f[1][0], f[2][1] - f[1][1]) > 5.0:
            return False
    return True


def definitionspunkt_texte(props, lagen):
    """Placed property texts of a connection/potential definition point -> [(text, anchor mm, height, angle,
    alignment)]: 31007 = cross-section with unit (31002 + unit, mm2 by default), other properties with their value
    (31004 colour, 33000 potential name ...). A text stacked on another (EPLAN docking) follows one line below
    (DockingStyle 8) or above."""
    p = _pos(props)
    if not p or not lagen:
        return []
    kv = {k: w for k, _, w in (E.wert(props, 0xea6b) or [])}

    def wert(eig):
        if eig == 31007:
            q = str(kv.get(31002) or "")
            return f"{q} mm²" if q else ""
        return G.text_de(str(kv.get(eig) or ""))
    lage = {}

    def ort(key, tiefe=0):
        if key in lage:
            return lage[key]
        tx, ty, h, ang, ausr, _, auf = lagen[key]
        if auf in lagen and tiefe < 8:
            bx, by = ort(auf, tiefe + 1)
            a_ = lagen[auf][4] or 7
            unten = getattr(auf, "richtung", 0) == 8 or (not getattr(auf, "richtung", 0) and a_ in (1, 2, 3))
            ueber_a, unter_a = G.zeilenanteile(a_, lagen[auf][2] * G.ZELLE)
            ueber_b, unter_b = G.zeilenanteile(a_, h * G.ZELLE)
            d = (unter_a + ueber_b) if unten else -(ueber_a + unter_b)
            w = lagen[auf][3] or 0.0
            lage[key] = (bx + d * math.sin(w), by - d * math.cos(w))
        else:
            lage[key] = (p[0] + tx, p[1] + ty)
        return lage[key]
    aus = []
    for key in lagen:
        t = wert(key[0])
        if t.strip():
            auf = lagen[key][6]
            ausr = (lagen[auf][4] if auf in lagen else None) or lagen[key][4]
            aus.append((t, ort(key), lagen[key][2], lagen[key][3] or 0.0, ausr))
    return aus


def _struktur(s):
    """Structure identifiers of a page (60049) with their sub-levels: higher-level function 1100 and its number 1101
    ("S1" + "1" -> "S1.1", as in the DT of the functions and in EPLAN's output), mounting location 1200 and 1201."""
    s = dict(s)
    for k, n in (("1100", "1101"), ("1200", "1201")):
        if s.get(n):
            s[k] = s.get(k, "") + "." + s[n]
    return s


def _seitennr(s):
    """Page name as in EPLAN: page number (11012) and page sub-counter (11013) -> "1", "1.1", "1.a"."""
    nr, sub = s.get("11012", ""), s.get("11013", "")
    return f"{nr}.{sub}" if sub else nr


def _seitenfolge(nr, anl, ort):
    """Sort key: page number numerically, then sub-counter (main page first, then number before letter), then
    structure. A report block starts on the main page and continues on sub-pages 1.1, 1.a (EPLAN help
    formgeneratorgui_d_einstellgrafikausgabe), so "1" comes before "1.1"."""
    haupt, _, sub = nr.partition(".")
    return (int(haupt) if haupt.isdigit() else 10 ** 6,
            (-1, 0, "") if not sub else (0, int(sub), "") if sub.isdigit() else (1, 0, sub), anl, ort)


def projektinfo(arbeit):
    """Project properties from the archive's ProjectInfo.xml: {id: text} (multilingual texts in German)."""
    pfad = os.path.join(archivordner(arbeit), "ProjectInfo.xml")
    if not os.path.exists(pfad):
        return {}
    import xml.etree.ElementTree as ET
    info = {}
    for e in ET.parse(pfad).getroot().iter("Property"):
        if e.get("index", "0") == "0" and e.text:
            info[e.get("id")] = _de(e.text)
    return info


def _datum(ts):
    """EPLAN timestamp (seconds since 1970) -> DD.MM.YYYY (date format of EPLAN's PDF output)."""
    import datetime
    try:
        return datetime.datetime.fromtimestamp(int(ts)).strftime("%d.%m.%Y")
    except (TypeError, ValueError, OSError):
        return ""


def _im_blatt(t, lage, h, ang, ausr):
    """Multi-line form text: lines running below the sheet border (y < 0) are not printed by EPLAN (title block
    field "Anlagenbezeichnung" with four lines from y = 13 mm, h = 2.5 mm: the fourth cell reaches -2 mm and is
    missing in EPLAN's output). Line height = cell height 1.5 x h; horizontal texts only."""
    zeilen = t.split("\n")
    if len(zeilen) < 2 or ang:
        return t
    zelle = G.ZELLE * h
    a_ = ausr or 7
    oben = lage[1] + (0 if a_ in (1, 2, 3) else len(zeilen) * zelle / 2 if a_ in (4, 5, 6)
                      else len(zeilen) * zelle if a_ in (7, 8, 9) else h)
    behalten = [z for i, z in enumerate(zeilen) if oben - (i + 1) * zelle >= -0.05]
    return "\n".join(behalten)


def _anschluss_schluessel(n):
    """Sort order of connection designations: numeric, alphanumeric, empty (EPLAN help
    xessettingsgui_k_querverweisarten)."""
    n = (n or "").strip()
    if not n:
        return (2, 0, "")
    return (0, int(n), "") if n.isdigit() else (1, 0, n)


def _label_als_text(t):
    """Designation of a part as user text instead of element information "label" (QET's own cross-reference off)."""
    sym = S.symbol(t.pfad)
    if sym.label_lage is None:                        # symbol without info text "label"
        return
    idx = sym.label_index
    lab = next((op_.get("label", "") for op_ in t.blatt.ops if op_.get("op") == "set_label"
                and op_.get("element") == t.ref), "")
    for prop_, wert_ in (("source", "text"), ("text", lab)):
        t.blatt.plan.lagen.append({"op": "set_element_text", "folio": t.blatt.folio, "element": t.ref,
                                   "index": idx, "property": prop_, "value": wert_})


def _kontaktspiegel(P, F, funk, gr, einst, blatt, fn_seite, massstab, teile, extra, querverweis, uebersicht, PG,
                    stat):
    """EPLAN contact image per main function with a contact image object (class 100 at the function or symbol
    variant) as page graphics (eplan_kontaktspiegel). Entries: function templates of the articles (Article.eod
    class 99, order of the device definition) - placed = contact with the same DT and the same connections (with
    cross-reference), otherwise not placed (without cross-reference); further placed contacts after that,
    connections sorted numerically (help: "device definition has priority"). QET's own contact image of these
    masters is switched off (designation as user text instead of element information: QET attaches the
    cross-reference only to the info text "label")."""
    if os.environ.get("EPLAN_OHNE_KONTAKTSPIEGEL"):    # test run without contact images
        return
    vorlagen = {}                                       # article number -> [(index, fd, efc6, efc7, connections)]
    for e_ in P.get("Article.eod", {}).values():
        pr_ = e_.get("props") or []
        kv_ = {t[0]: t[2] for x in pr_ if x[1] == "kv" for t in x[2] if t[1] == 0}
        if not kv_.get(22001):
            continue
        liste = []
        for q in pr_:
            if q[0] == 60005 and q[1] == "obj" and q[2][0] == 99:
                o = q[2][1]
                kv9 = {(k, i): w for x in o if x[1] == "kv" for k, i, w in x[2]}
                an_ = [kv9[(21000, i)] for i in sorted(i for k, i in kv9 if k == 21000)]
                liste.append((E.wert(o, 60004) or 0, E.wert(o, 61381), E.wert(o, 61382), E.wert(o, 61383), an_))
        if not liste:
            # older article records (class 117 of a 2013 archive; observed, not documented): the templates are not
            # objects but sections of the record, each opened by f25b = 99 and holding the function definition as
            # efc5/efc6/efc7 (as at the function) and the connections as 21000 index 1.. in ea6b
            vor_ = None
            for q in pr_:
                if q[0] == 0xf25b and q[2] == 99:
                    vor_ = [len(liste), None, None, None, []]
                    liste.append(vor_)
                elif vor_ is not None and q[0] in (0xefc5, 0xefc6, 0xefc7) and vor_[q[0] - 0xefc4] is None:
                    vor_[q[0] - 0xefc4] = q[2]
                elif vor_ is not None and q[0] == 0xea6b and q[1] == "kv":
                    kv9 = {(k, i): w for k, i, w in q[2]}
                    vor_[4] = [kv9[(21000, i)] for i in sorted(i for k, i in kv9 if k == 21000)]
                    vor_ = None
            liste = [tuple(v_) for v_ in liste if v_[1] is not None]
        # article record per (article number 62041/22001, variant 62042); the function selects it via 20100/20101
        # (FUNC_ARTICLE_PARTNR / FUNC_ARTICLE_VARIANT)
        vorlagen[(kv_[22001], str(E.wert(pr_, 62042) or "1"))] = sorted(liste)
    # symbol of a function that is not placed: see KS.symbol_fuer
    nach_bmk_k = collections.defaultdict(list)
    for f_, e_ in F.items():
        if e_["cls"] == 17 and e_["props"] and fn_seite.get(f_) in blatt and _pos(e_["props"]):
            nach_bmk_k[funk.get(f_, {}).get("bmk", "")].append(f_)
    folge = {pid: i for i, pid in enumerate(blatt)}
    normbl = {}
    for fid, e in F.items():
        pr = e["props"]
        if e["cls"] != 17 or not pr or E.wert(pr, 0xeb16) is not None:
            continue
        pid = fn_seite.get(fid)
        p = _pos(pr)
        if pid not in blatt or not p or massstab.get(pid, 1.0) != 1.0:
            continue
        v = gr.variante(E.wert(pr, 0xef4d), E.wert(pr, 0xef4e), E.wert(pr, 0xef4f))
        o = KS.objekt(pr, gr.var[v[0]][v[2]][1] if v else None)
        if o is None:
            continue
        m = KS.maske(o, einst)
        if m & 0x2000800 or m & 0x60000 or m & 0xc400:
            stat["kontaktspiegel_nicht_umgesetzt"] += 1      # form/table/rotation/hiding/lines still open
            continue
        bmk = funk.get(fid, {}).get("bmk", "")
        werte = {(k, i): w for k, i, w in (E.wert(pr, 0xea6b) or [])}
        roh_h = [n.strip() for n in (funk.get(fid, {}).get("anschluesse") or "").split("|")]
        kontakte = []
        for k_ in nach_bmk_k.get(bmk, []):
            pk = F[k_]["props"]
            if k_ == fid or E.wert(pk, 0xeb16) is None or E.wert(pk, 0xefc5) not in (201, 202, 203, 204) \
                    or uebersicht(F[k_]):
                continue
            kontakte.append(k_)
        kontakte.sort(key=lambda k_: (folge.get(fn_seite.get(k_), 0), _pos(F[k_]["props"])[0],
                                      -_pos(F[k_]["props"])[1]))

        def namen(k_):
            return [n.strip() for n in (funk.get(k_, {}).get("anschluesse") or "").split("|")]
        eintraege, frei = [], list(kontakte)
        for i in sorted(i for k, i in werte if k == 20100):
            for _, fd, c6, c7, an_ in vorlagen.get((werte[(20100, i)], str(werte.get((20101, i)) or "1")), []):
                if fd == E.wert(pr, 0xefc5) and an_ == roh_h[:len(an_)]:
                    continue                                    # template of the main function itself
                # same connections in any order: a make contact placed as 14/13 is the template 13/14
                treffer = next((k_ for k_ in frei if sorted(namen(k_)[:len(an_)]) == sorted(an_)
                                and E.wert(F[k_]["props"], 0xefc5) == fd), None)
                if treffer:
                    frei.remove(treffer)
                    eintraege.append(("platziert", treffer))
                elif fd in (201, 202, 203, 204):
                    eintraege.append(("frei", (fd, c6, c7, an_)))
        frei.sort(key=lambda k_: _anschluss_schluessel(namen(k_)[0] if namen(k_) else ""))
        eintraege += [("platziert", k_) for k_ in frei]
        liste = []
        for art, x in eintraege:
            if art == "platziert":
                pk = F[x]["props"]
                vk = gr.variante(E.wert(pk, 0xef4d), E.wert(pk, 0xef4e), E.wert(pk, 0xef4f))
                if not vk:
                    stat["kontaktspiegel_eintrag_ohne_symbol"] += 1
                    continue
                liste.append({"lib": vk[0], "sid": vk[1], "namen": namen(x), "qvw": querverweis(x, pid)})
            else:
                ls = KS.symbol_fuer(gr, v[0] if v else None, *x[:3])
                if not ls:
                    stat["kontaktspiegel_eintrag_ohne_symbol"] += 1
                    continue
                liste.append({"lib": ls[0], "sid": ls[1], "namen": list(x[3]), "qvw": ""})
        if not liste:
            continue
        nbn = _kv(PG[pid]["props"], 60011).get("11016") or einst.get("TrDMProject.Frame", "")
        if nbn not in normbl:
            normbl[nbn] = (gr.normblatt(nbn) or {}).get("kv", {})
        kv_s = {int(k): w for k, w in _kv(PG[pid]["props"], 60011).items() if k.isdigit()}
        O = KS.ursprung(o, m, p, kv_s, normbl[nbn])
        formen, ohne = KS.zeichnen(gr, m, O, liste, {k: G.text_de(w) for k, w in werte.items()})
        stat["kontaktspiegel_eintrag_ohne_symbol"] += ohne
        extra[pid] += formen
        stat["kontaktspiegel"] += 1
        t = teile.get(fid)
        if t and S.symbol(t.pfad).link_type == "master":
            lab = next((op_.get("label", "") for op_ in t.blatt.ops if op_.get("op") == "set_label"
                        and op_.get("element") == t.ref), "")
            for prop_, wert_ in (("source", "text"), ("text", lab)):
                t.blatt.plan.lagen.append({"op": "set_element_text", "folio": t.blatt.folio, "element": t.ref,
                                           "index": S.symbol(t.pfad).label_index, "property": prop_,
                                           "value": wert_})


def _fortschritt(prozent, schritt):
    """Report the progress to the caller (the progress bar of QElectroTech's import dialog)."""
    if FORTSCHRITT is not None:
        FORTSCHRITT(int(prozent), schritt)


def _wegenetz(gr, pid, F, IP, PO, s, endpunkte):
    """All connection points of page @p pid with their directions, for the wire paths (wege.Netz). endpunkte: keys
    of all points a connection ends at. Cable cores and wire markers placed on a line have no connection points of
    their own: they are left out, the line runs on through them."""
    netz = W.Netz()
    for typ, tabelle in (("Funktion", F), ("IPoint", IP), ("Potential", PO)):
        for oid, e in tabelle.items():
            pr = e["props"]
            seite = _wert(pr, 60402) if pr else None
            p = _pos(pr) if seite and seite[1] == pid else None
            v = gr.variante(E.wert(pr, 0xef4d), E.wert(pr, 0xef4e), E.wert(pr, 0xef4f)) if p else None
            if not v:
                continue
            punkte = [(p[0] + x, p[1] + y, r) for x, y, r in gr.anschluesse(v[0], v[2])]
            eigene = gr.hat_anschluesse(v[0], v[2])
            for i, (x, y, r) in enumerate(punkte):
                schluessel = (_objekt(typ, oid), i)
                if eigene:
                    netz.anschluss(schluessel, x, y, r)
                elif schluessel in endpunkte:          # no stored direction (plug pins ...): reachable from anywhere
                    for r_ in (1, 2, 4, 8):
                        netz.anschluss(schluessel, x, y, r_)
            if typ == "Potential" and len(punkte) > 1:       # connections also run on through the point
                netz.durchgang((typ, oid), p, punkte)
    for n, (idx, nr, var, lage) in enumerate(gr.seitensymbole(pid)):
        v = gr.variante(idx, nr, var)
        if v:
            m = (lage[0] / s, lage[1] / s)
            netz.durchgang(("Symbol", n), m, [(m[0] + x, m[1] + y, r) for x, y, r in gr.anschluesse(v[0], v[2])])
    return netz


def _leiternamen(draehte, netz, texte_je_netz):
    """Wire names: EPLAN's own connection designation (31011), else its potential name (33000), as stored; a text
    typed beside the wire only where EPLAN stores neither for the net.
    draehte: (sheet, end, end, connection record); netz: end -> net; texte_je_netz: net -> typed numbers.
    -> {net: name}, {wire index: name} where the wires of one net have different stored names, {net: typed name},
    {net: different typed names}"""
    gespeichert = collections.defaultdict(dict)
    for i, (_, a, _, r) in enumerate(draehte):
        name = r.get("31011 Verbindungsbezeichnung") or r.get("33000 Potenzialname")
        if name:
            gespeichert[netz(a)][i] = name
    namen, einzeln = {}, {}
    for n, je_draht in gespeichert.items():
        if len(set(je_draht.values())) == 1:
            namen[n] = next(iter(je_draht.values()))
        else:
            einzeln.update(je_draht)
    offen = {n: sorted(set(t)) for n, t in texte_je_netz.items() if n not in gespeichert}
    getippt = {n: t[0] for n, t in offen.items() if len(t) == 1}
    return namen, einzeln, getippt, {n: t for n, t in offen.items() if len(t) > 1}


def _leiterdaten(draehte, pfeilpaare, wege_mm, belegt, texte, stat):
    """Wire name, cable, cross-section and colour as data of the QElectroTech wires. The name belongs to the whole
    net (also across linked page arrows), the others to the single wire."""
    eltern = {}

    def f(x):
        eltern.setdefault(x, x)
        while eltern[x] != x:
            x = eltern[x]
        return x
    for _, a, z, _ in draehte:
        eltern[f(a)] = f(z)
    for _, q, _, z in pfeilpaare:
        eltern[f((q, 0))] = f((z, 0))
    netz_text = collections.defaultdict(list)
    for t in texte:
        if t.get("art") == "seite":
            netz_text[t["folio"]].append(t)
    texte_je_netz, folios, bericht = collections.defaultdict(list), collections.defaultdict(set), []
    for folio, wege_ in wege_mm.items():
        w = {i: (f(draehte[i][1]), p) for i, p in wege_.items() if p}
        n, konflikte, frei = W.nummern_zuordnen(netz_text.get(folio, []), w,
                                                lambda s_, h: G.breite_px(s_, G.schrift_px(h)) / K)
        for netz, t in [(k, [v]) for k, v in n.items()] + konflikte:
            texte_je_netz[netz] += t
            folios[netz].add(folio + 1)
        stat["nummer_texte_frei"] += len(frei)
        if frei:
            bericht.append(f"folio {folio + 1}: numbers without a clear wire: {', '.join(sorted(set(frei)))}")
    namen, einzeln, getippt, konflikte = _leiternamen(draehte, f, texte_je_netz)

    def wo(netz):
        return "folio " + ", ".join(map(str, sorted(folios[netz])))
    for netz, t in sorted(konflikte.items(), key=lambda k: (sorted(folios[k[0]]), k[1])):
        bericht.append(f"{wo(netz)}: one wire with different numbers beside it: {', '.join(t)}")
    je_ort = collections.defaultdict(set)
    for netz, t in getippt.items():
        je_ort[wo(netz)].add(t)
    bericht += [f"{o}: wire names taken from the text beside the wire, please check: {', '.join(sorted(t))}"
                for o, t in sorted(je_ort.items())]
    je_ort = collections.defaultdict(lambda: collections.defaultdict(set))
    for netz in namen.keys() & texte_je_netz.keys():
        andere = set(texte_je_netz[netz]) - {namen[netz]}
        if andere:
            je_ort[wo(netz)][namen[netz]] |= andere
            stat["nummer_neben_name"] += 1
    bericht += [f"{o}: named as in EPLAN, with another text beside the wire: " +
                "; ".join(f"{n} ({', '.join(sorted(t))})" for n, t in sorted(w.items()))
                for o, w in sorted(je_ort.items())]
    if einzeln:
        bericht.append("one net with different names in EPLAN, kept on each wire: " +
                       ", ".join(sorted(set(einzeln.values()))))
    stat["nummer_konflikte"] += len(konflikte)
    stat["leiter_num_eplan"] += len(namen)
    stat["leiter_num_text"] += len(getippt)

    def setze(draht, eigenschaft, wert, **bereich):
        """Name the wire by an end that carries only this one; False when both ends are shared."""
        blatt, a, z, _ = draht
        ende = a if belegt[a] == 1 else z if belegt[z] == 1 else None
        if ende is not None:
            blatt.ops.append({"op": "set_conductor", "folio": blatt.folio, "element": ende[0].ref,
                              "terminal": ende[0].an(ende[1]).uuid, "property": eigenschaft, "value": wert, **bereich})
        return ende is not None
    offen = {**getippt, **namen}
    for draht in draehte:                                  # once per net, by the first wire that can be named
        netz = f(draht[1])
        if netz in offen and setze(draht, "num", offen[netz]):
            del offen[netz]
    stat["leiter_num"] += len(namen) + len(getippt) - len(offen)
    stat["leiterdaten_nicht_gesetzt"] += len(offen)
    if offen:
        bericht.append("names not set, no wire of the net has an end of its own: " +
                       ", ".join(sorted(set(offen.values()))))
    for i, draht in enumerate(draehte):
        r = draht[3]
        werte = {"num": einzeln.get(i), "cable": (r.get("Verbindungs-BMK (eaf6, Bedeutung unbelegt)") or "").strip("-"),
                 "conductor_section": r.get("31002 Querschnitt/Durchmesser"),
                 "conductor_color": r.get("31004 Verbindungsfarbe/-nummer")}
        for k, v in werte.items():
            if v:
                stat["leiter_" + k if setze(draht, k, v, scope="wire") else "leiterdaten_nicht_gesetzt"] += 1
    BERICHT["leiterdaten_hinweise"] = bericht


def umsetzen(archiv, ziel_qet, arbeit, plannr=None, nur_seiten=None, entpackt=None, pruefung=None):
    """Translate the archive @p archiv into the project @p ziel_qet. arbeit: the working folder (required, the caller
    removes it); entpackt: the folder the archive was unpacked into already; nur_seiten: page numbers (text) for a
    trial run without the lists; pruefung: called with the decoded records before anything is made, to reject an
    archive that cannot be read. -> the written project."""
    if not arbeit:
        raise ValueError("a working folder is required")
    BERICHT.clear()
    _fortschritt(2, "read")
    plannr = plannr or os.path.splitext(os.path.basename(archiv))[0]
    out = importieren(archiv, arbeit, entpackt)
    _fortschritt(15, "functions")
    P = eod_zwischen.PARSED
    if pruefung:
        pruefung(P)              # reject an archive that cannot be read before anything is made
    F, PG, IP, PO = P["Function.eod"], P["Page.eod"], P.get("IPoint.eod", {}), P.get("Potential.eod", {})
    # 3D placements (mounting layout) do not belong in the schematic: recognisable by fields that only records of
    # classes 170-185 carry in the archives (test projects; no schematic class has them)
    nur_3d = {0xf412, 0xf413, 0xf414, 0xf417, 0xf418, 0xfa19}
    F = {k: v for k, v in F.items() if not (v["props"] and any(q[0] in nur_3d for q in v["props"]))}
    funk = {int(r["funktion_id"]): r for r in _csv(out, "Funktionen_dekodiert.csv") if int(r["funktion_id"]) in F}
    artikel = collections.defaultdict(list)
    for r in _csv(out, "Stueckliste_je_BMK.csv"):
        if r.get("Bestellnummer (22003)") and int(r["Funktion_id"]) in F:
            artikel[int(r["Funktion_id"])].append(r)

    _fortschritt(20, "pages")
    # pages in sheet order
    seiten, stufen = [], {}
    for pid, e in PG.items():
        roh_s = _kv(e["props"], 60049)
        if not roh_s:
            continue
        s = _struktur(roh_s)
        nr = _seitennr(s)
        titel = _de(_kv(e["props"], 60011).get("11011", ""))
        seiten.append((pid, s.get("1100", ""), s.get("1200", ""), nr, titel))
        stufen[pid] = roh_s
    # page order as in the EPLAN page navigator: structure identifiers in the order of the structure identifier
    # management (Location.eod 60083, help pleditorgui_k_start), within that the page name
    reihe = {}
    for e_ in P.get("Location.eod", {}).values():
        pr_ = {q[0]: q[2] for q in (e_["props"] or []) if q[0] in (60081, 60082, 60083)}
        if 60082 in pr_ and isinstance(pr_.get(60083), float):
            reihe[(str(pr_.get(60081)), pr_[60082])] = pr_[60083]

    def rang(block, wert):
        return (-math.inf, "") if not wert else (reihe.get((block, wert), math.inf), wert)
    seiten.sort(key=lambda a: tuple(rang(k, stufen[a[0]].get(k, "")) for k in ("1100", "1101", "1200", "1201"))
                + (_seitenfolge(a[3], a[1], a[2]),))
    if nur_seiten:
        seiten = [s for s in seiten if s[3] in nur_seiten]

    # form of the report page = name 11015 + page type ea8f (= form type ede5 in Form.eod). Only a page with a
    # page type has a form: a schematic page stores none (multi-line default), and a form name left in its 11015
    # (an older archive keeps the title page form there on schematic pages) is not drawn by EPLAN
    formular = {pid: (_kv(e["props"], 60011).get("11015", ""), E.wert(e["props"], 0xea8f))
                     if _kv(e["props"], 60011).get("11015") and E.wert(e["props"], 0xea8f) is not None else ""
                for pid, e in PG.items()}
    # scale (11048, e.g. 10 = 1:10 in the panel layout): positions on such pages are model dimensions
    massstab = {}
    for pid_, e_ in PG.items():
        try:
            massstab[pid_] = float((_kv(e_["props"], 60011).get("11048") or "1").replace(",", ".")) or 1.0
        except ValueError:
            massstab[pid_] = 1.0
    MASSSTAB.clear()
    MASSSTAB.update(massstab)
    pinfo = projektinfo(arbeit)
    G.schrift_einstellen(EST.lesen(arbeit), pinfo.get("10043"))   # "texts enlarged" (compatibility)

    def strukturformat(fd):
        """Structure format of the project per object type (10055 general, 10057 PLC, 10059 terminals, 10060
        plugs, 10061 cables): which project structures (10002 plant, 10004 mounting location) the DT carries."""
        k = {4: "10061", 3: "10057", 1: "10059"}.get((fd or 0) // 100, "10055")
        return pinfo.get(k) or pinfo.get("10055") or "<10002><10004>"

    def bmk_ident(bmk, fd):
        """DT (identifying, 20005) in the structure format: plant/location only if the format contains them; the
        prefix "-" only after a project structure (cables like "W292" or "=CB-W1.1" in test projects)."""
        m = re.match(r"(=[^+\-]*)?(\+[^\-]*)?-?(.*)$", bmk or "")
        f_ = strukturformat(fd)
        teile = (m.group(1) or "" if "<10002>" in f_ else "") + (m.group(2) or "" if "<10004>" in f_ else "")
        return f"{teile}-{m.group(3)}" if teile and m.group(3) else (teile or m.group(3))
    plan = Plan(f"EPLAN import {plannr}", os.path.dirname(os.path.abspath(ziel_qet)), None)
    blatt = {}
    for pid, anl, ort, nr, titel in seiten:
        blatt[pid] = plan.blatt(titel or f"Page {nr}", "=" + anl if anl else "", "+" + ort if ort else "", nr)
        # the EPLAN form draws the column bar itself (placeholder 19005)
        blatt[pid].ops.append({"op": "set_folio_border", "folio": blatt[pid].folio, "property": "display-columns",
                               "value": "false"})

    def im_blatt(p):
        return p and -5 <= p[0] <= 425 and 20 <= p[1] <= 300

    _fortschritt(25, "symbols")
    # symbol libraries and page graphics
    gr = G.Grafik(archivordner(arbeit))
    gr.bibliotheken_zuordnen([e["props"] for e in F.values() if e["props"]])
    cache, formen_je_blatt, texte_je_blatt = {}, collections.defaultdict(list), collections.defaultdict(list)
    bilder_je_blatt = collections.defaultdict(list)
    stat = collections.Counter()

    # boxes (device box/black box, structure box) and lines (cable definition) from the extent
    # eb1e/eb1f (min/max relative to the insertion point, mm); also used for the visible DT
    artikel_kv = {}                                    # article number (22001) -> {property: value} (index 0)
    for _, e_ in P.get("Article.eod", {}).items():
        kv_ = {t[0]: t[2] for x in (e_.get("props") or []) if x[1] == "kv" for t in x[2] if t[1] == 0}
        if kv_.get(22001):
            artikel_kv[kv_[22001]] = kv_

    def artikel_von(pr):
        nr_ = next((w for k, i, w in (E.wert(pr, 0xea6b) or []) if k == 20100 and i == 1 and w), "")
        return nr_, artikel_kv.get(nr_, {})

    def sichtbar_roh(fid):
        pr_ = F[fid]["props"]
        fmt_, kv_ = E.wert(pr_, 60145), E.wert(pr_, 60144)
        if isinstance(fmt_, str) and isinstance(kv_, list) and all(isinstance(t, tuple) for t in kv_):
            return bmk_aus_format(fmt_, {k: v for k, i, v in kv_ if i == 0}) or ""
        return funk.get(fid, {}).get("bmk", "")

    def panel_rolle(fid, pr):
        """Role in the fork panel model, from EPLAN data only: function definition 7 = mounting plate -> surface;
        article product group 55 (enclosure) / 49 (housing) -> enclosure; 53 cable ducts -> duct;
        product subgroup 5/140 DIN rail -> din_rail, 142 C-profile rail -> c_profile."""
        fd_ = E.wert(pr, 0xefc5)
        nr_, a_ = artikel_von(pr)
        pg_, ug_ = str(a_.get(22041, "")), str(a_.get(22028, ""))
        if pg_ in ("55", "49"):
            r_ = {"role": "enclosure"}
        elif fd_ == 7:
            r_ = {"role": "surface", "origin": "0"}
        elif pg_ == "53":
            r_ = {"role": "duct"}
        elif ug_ in ("5", "140"):
            r_ = {"role": "din_rail"}
        elif ug_ == "142":
            r_ = {"role": "c_profile"}
        else:
            return None
        bez_ = sichtbar_roh(fid)
        if bez_:
            r_["designation"] = bez_
        if nr_:
            r_["article"] = a_.get(22003) or nr_
            if a_.get(22007):
                r_["manufacturer"] = BIB.HERSTELLER.get(a_[22007], a_[22007])
        return r_
    kaesten = collections.defaultdict(list)            # page -> [(x0, y0, x1, y1, structure, device, class)]
    extra = collections.defaultdict(list)              # page -> primitives
    box_rect = {}                                      # function -> (x0, y0, x1, y1, page, index in extra)
    for fid, e in F.items():
        seite, p = _wert(e["props"], 60402), _pos(e["props"])
        if not seite or seite[1] not in blatt or not im_blatt(p):
            continue
        a_, b_ = E.wert(e["props"], 0xeb1e), E.wert(e["props"], 0xeb1f)          # device, cable
        if E.wert(e["props"], 0xf0bf) or E.wert(e["props"], 0xf0c0):              # structure box
            a_, b_ = list(E.wert(e["props"], 0xf0bf) or (0.0, 0.0)), list(E.wert(e["props"], 0xf0c0) or (0.0, 0.0))
        if not (isinstance(a_, list) and isinstance(b_, list) and len(a_) == 2 and len(b_) == 2):
            continue
        if not all(abs(v) < 1e5 for v in a_ + b_):
            continue
        # extent in model dimensions relative to the insertion point in model dimensions (the shapes are brought
        # to paper dimensions as a whole afterwards); boxes for position comparisons (kaesten, box_rect) in paper
        # dimensions like _pos
        s_m = massstab.get(seite[1], 1.0) or 1.0
        rx, ry = p[0] * s_m, p[1] * s_m
        X0, Y0, X1, Y1 = rx + a_[0], ry + a_[1], rx + b_[0], ry + b_[1]
        x0, y0, x1, y1 = X0 / s_m, Y0 / s_m, X1 / s_m, Y1 / s_m
        if X1 - X0 < 0.5 and Y1 - Y0 < 0.5:
            continue
        if X1 - X0 < 0.5 or Y1 - Y0 < 0.5:
            extra[seite[1]].append(("L", (X0, Y0), (X1, Y1), False))         # cable/shield definition line
            continue
        m = re.match(r"(=[^+\-]*)?(\+[^\-]*)?(-.*)?$", funk.get(fid, {}).get("bmk", ""))
        st, ge = ((m.group(1) or "") + (m.group(2) or ""), m.group(3) or "") if m else ("", "")
        kaesten[seite[1]].append((x0, y0, x1, y1, st, ge, e["cls"], fid))
        box_rect[fid] = (x0, y0, x1, y1, seite[1], len(extra[seite[1]]))
        rolle_ = panel_rolle(fid, e["props"])
        if rolle_:
            # panel layout (fork panel model): mounting plate -> mounting surface, enclosure -> housing
            attr_ = dict(rolle_)
            if attr_["role"] in ("surface", "enclosure"):
                attr_["mm_per_unit"] = f"{s_m / G.K:.6g}"
            extra[seite[1]].append(("R", (X0, Y0), (X1, Y1), attr_))
        elif E.wert(e["props"], 0xefc5) == 401 and Y1 - Y0 < X1 - X0:
            # shield (function definition 401): EPLAN draws its extent as an oval - two lines and two half circles
            # of the box height - in line type 1 (Beckhoff sample 2013: the 4 shield boxes are the 4 dashed ovals
            # of the PDF, 16 paths with the dash pattern 1.75/2.25 mm)
            r_ = (Y1 - Y0) / 2
            ym_ = (Y0 + Y1) / 2
            pts_ = [(X0 + r_, Y0), (X1 - r_, Y0)] + G._bogen_punkte((X1 - r_, ym_), r_, -math.pi / 2, math.pi / 2)[1:] \
                + [(X0 + r_, Y1)] + G._bogen_punkte((X0 + r_, ym_), r_, math.pi / 2, 3 * math.pi / 2)[1:]
            extra[seite[1]].append(("P", pts_, True, False, "dashed"))
        else:
            # graphic block of the box function (ea69) at the position of the function, like the placed blocks of
            # class 144: it holds the box outline itself and is drawn instead of the extent (observed, not
            # documented: the sensor black boxes of a 2013 archive have a 16 mm extent, their block a 24 mm frame,
            # the light barrier symbol and "+" / "-"); boxes of a macro get it inside their part (black boxes below)
            ref_ = E.wert(e["props"], 0xebf1)
            makro_ = ref_ and ref_[0] == 26 and E.wert(e["props"], 0xefc5) in (1303, 301)
            block_ = gr.blockformen(e["props"]) if s_m == 1.0 and not makro_ else []
            extra[seite[1]].append(("P", [(X0, Y0), (X1, Y0), (X1, Y1), (X0, Y1), (X0, Y0)], True, False,
                                    e["cls"] == 88) if not block_ else None)
            extra[seite[1]] += block_
    info_seite = {pid: (anl, ort) for pid, anl, ort, _, _ in seiten}

    def sichtbar(bmk, pid, p, fid=None):
        """DT as EPLAN shows it. Priority: the display format stored at the function (60145/60144, computed by
        EPLAN itself); otherwise an approximation: =plant/+location only if different from the page or the
        surrounding structure box; device tag without the part of the surrounding device box."""
        pr_ = F[fid]["props"] if fid in F and F[fid]["props"] else None
        fmt_ = E.wert(pr_, 60145) if pr_ else None
        kv_ = E.wert(pr_, 60144) if pr_ else None
        if fmt_ and isinstance(fmt_, str) and isinstance(kv_, list) and all(isinstance(t, tuple) for t in kv_):
            w_ = bmk_aus_format(fmt_, {k: v for k, i, v in kv_ if i == 0})
            if w_ is not None:
                return w_
        m = re.match(r"(=[^+\-]*)?(\+[^\-]*)?(-.*)?$", bmk or "")
        if not m:
            return bmk
        an, ot, ge = m.group(1) or "", m.group(2) or "", m.group(3) or ""
        anl, ort = info_seite.get(pid, ("", ""))
        um = [k for k in kaesten.get(pid, []) if k[7] != fid and k[0] - 0.1 <= p[0] <= k[2] + 0.1
              and k[1] - 0.1 <= p[1] <= k[3] + 0.1]
        anl_soll = {"=" + anl} | {re.match(r"(=[^+]*)?", k[4]).group(0) for k in um if k[6] == 88}
        ort_soll = {"+" + ort} | {"+" + k[4].split("+", 1)[1] for k in um if k[6] == 88 and "+" in k[4]}
        if an in anl_soll:
            an = ""
        if ot in ort_soll:
            ot = ""
        for k in um:
            if k[6] != 88 and k[5] and k[4] + k[5] == (m.group(1) or "") + (m.group(2) or "") + ge:
                return ""                          # function in its own device box (PLC connection, macro)
            if k[6] != 88 and k[5] and ge.startswith(k[5] + "-"):
                ge = ge[len(k[5]):]
                break
        return an + ot + ge

    def qv_relevant(f):
        """Show cross-reference (property 20021 of the function itself, EPLAN help "cross-reference display"):
        1 never, 2 always; 0 automatic: only with a DT and a visible DT. Applies to the function itself and to
        every target; 20021 is not inherited from the main function (matches EPLAN's output).
        Not implemented: targets of category 200 with 20047 or representation type 8 also apply without a
        visible DT."""
        pr_ = F[f]["props"] if f in F and F[f]["props"] else None
        if not pr_:
            return False
        try:
            z_ = int({(k_, i_): w_ for k_, i_, w_ in (E.wert(pr_, 0xea6b) or [])}.get((20021, 0)) or 0)
        except ValueError:
            z_ = 0
        if z_:
            return z_ == 2
        b_ = funk.get(f, {}).get("bmk", "")
        return bool(b_) and bool(sichtbar_gespeichert(b_, fn_seite.get(f), _pos(pr_) or (0, 0), f))

    def hat_spiegel(f):
        """Main function with an EPLAN contact image (class 100 at the function or symbol variant)."""
        pr_ = F[f]["props"]
        v_ = gr.variante(E.wert(pr_, 0xef4d), E.wert(pr_, 0xef4e), E.wert(pr_, 0xef4f))
        return KS.objekt(pr_, gr.var[v_[0]][v_[2]][1] if v_ else None) is not None

    def qv_ziele(fid, bmk):
        """Targets of the main/auxiliary function cross-reference (20300) in the schematic: other placed functions
        with the same DT without article placements (function definition 8, panel layout) and in the same
        representation (overview/schematic). Main functions with a contact image show no text (archive data of
        test projects: coils with a contact image carry the 20300 text of the symbol, EPLAN shows nothing there)."""
        pr_ = F[fid]["props"]
        ueb_ = uebersicht(F[fid])
        kand = [f for f in nach_bmk.get(bmk, []) if f != fid and _pos(F[f]["props"])
                and E.wert(F[f]["props"], 0xefc5) != 8 and uebersicht(F[f]) == ueb_]
        if E.wert(pr_, 0xeb16) is not None:
            return [f for f in kand if E.wert(F[f]["props"], 0xeb16) is None][:1]
        if hat_spiegel(fid):
            return []
        folge_ = {pid: i for i, (pid, *_r) in enumerate(seiten)}
        kand = [f for f in kand if E.wert(F[f]["props"], 0xeb16) is not None]
        kand.sort(key=lambda f: (folge_.get(fn_seite.get(f), 0), _pos(F[f]["props"])[0], -_pos(F[f]["props"])[1]))
        return kand

    def sichtbar_gespeichert(bmk, pid, p, fid):
        """Visible DT for the cross-reference display "automatic" (20021 = 0): EPLAN stores the computed visible DT
        as 60145/60144 only if it is not empty (archive data: without 60145 EPLAN shows no cross-reference for
        516 of 527 placements in test projects); without 60145 it is therefore empty."""
        pr_ = F[fid]["props"] if fid in F and F[fid]["props"] else None
        if not pr_ or E.wert(pr_, 60145) is None:
            return ""
        return sichtbar(bmk, pid, p, fid)

    # property values per DT (additional fields 20901 etc. are at the main function, e.g. the PLC card)
    je_bmk = collections.defaultdict(dict)
    je_bmk_fid = {}                                   # DT -> function with article (main function)
    # main function (without eb16) first: only it carries the articles of the device (help device/article);
    # auxiliary functions such as article placements in the panel layout (function definition 8) have their own
    # article references
    for fid, e in sorted(F.items(), key=lambda fe: E.wert(fe[1]["props"] or [], 0xeb16) is not None):
        b_ = funk.get(fid, {}).get("bmk", "")
        if artikel.get(fid):
            je_bmk_fid.setdefault(b_, fid)
        for k, i, w in (E.wert(e["props"] or [], 0xea6b) or []):
            je_bmk[b_].setdefault((k, i), w)
    # determined symbolic address (20201/20403) as in EPLAN: from the connection via connections, through
    # feed-through terminals (function definition 100), up to the first other device -> "DT:connection"
    nachbarn = collections.defaultdict(list)
    platziert = collections.defaultdict(set)    # function -> connection indices with placed connection (page 60402)
    for r in _csv(out, "Verbindungen_aufgeloest.csv"):
        try:
            a, z = _ende(r, "A"), _ende(r, "B")
        except ValueError:
            continue
        nachbarn[a].append((z, r["B_berechnet"]))
        nachbarn[z].append((a, r["A_berechnet"]))
        if r["seite_id"]:
            platziert[a[0]].add(a[1])
            platziert[z[0]].add(z[1])

    def ziel(fid, idx, anl, ort):
        gesehen, offen = {(fid, idx)}, [(fid, idx)]
        while offen:
            for (o, i), text in nachbarn.get(offen.pop(0), []):
                if (o, i) in gesehen:
                    continue
                gesehen.add((o, i))
                fe = F.get(o)
                if fe and fe["props"] and E.wert(fe["props"], 0xefc5) == 100:      # feed-through terminal: go through
                    n = len((funk.get(o, {}).get("anschluesse") or "").split("|"))
                    offen += [(o, k) for k in range(n) if (o, k) not in gesehen]
                    gesehen.update((o, k) for k in range(n))
                    continue
                return re.sub(r"^=" + re.escape(anl) + r"(?=[+\-])", "", text or "")
        return ""

    # symbolic address (determined) as in EPLAN (section 19 "PLC target tracking"): from the PLC connection via the
    # connections; at every function reached the connection logic applies (local logic of the function, otherwise
    # that of the function definition). Signal type sensor (input DE/AE) or actuator (DA/AA)
    # = found; otherwise continue via "target tracking (PLC) to" (eb07) to the other connection; without forwarding
    # stop -> DT of the last function (help plcgui_k_symbolischeadressen). Text = end point text without
    # ":connection".
    fd_logik = FD.anschlusslogik(arbeit)
    stat["sps_logik_nicht_lesbar"] = fd_logik.get("_nicht_lesbar", 0)
    ip_gleich = collections.defaultdict(list)          # interruption points of the same name are connected
    for oid_, e_ in IP.items():
        t_ = {str(k_): w_ for k_, i_, w_ in (E.wert(e_["props"], 0xeaf0) or [])}
        n_ = "".join(t_.get(k_, "") for k_ in ("20012", "20013", "20014")) or \
            "".join(_kv(e_["props"], 60144).get(k_, "") for k_ in ("20013", "20014"))
        if n_:
            ip_gleich[n_].append(_objekt("IPoint", oid_))
    ip_von = {o_: n_ for n_, l_ in ip_gleich.items() for o_ in l_}

    def anschluss_logik(fid, idx):
        pr_ = F[fid]["props"]
        lok_ = [dict((a, b) for a, _, b in v[1]) for p, t, v in pr_ if p == 0xee86 and t == "obj"]
        lg_ = lok_ or fd_logik.get((E.wert(pr_, 0xefc5), E.wert(pr_, 0xefc6), E.wert(pr_, 0xefc7)), [])
        if 0 <= idx < len(lg_) and lg_[idx].get(0xeb01) not in ("n", "z"):
            return lg_[idx]
        var_ = [c for c in lg_ if c.get(0xeb01) in ("n", "z")]   # variable definition: "z" = last connection
        n_ = len((funk.get(fid, {}).get("anschluesse") or "").split("|"))
        z_ = [c for c in var_ if c.get(0xeb01) == "z"]
        if z_ and idx == n_ - 1:
            return z_[0]
        return next((c for c in var_ if c.get(0xeb01) == "n"), {})

    def sps_ziel(fid, idx):
        """End point text of the found or last device (without connection) or None (no search possible)."""
        sig_ = anschluss_logik(fid, idx).get(0xeb06)
        if sig_ not in FD.SIGNAL_EINGANG + FD.SIGNAL_AUSGANG:
            stat["sps_symb_ohne_signalart"] += 1
            return None
        such_ = FD.SIGNAL_SENSOR if sig_ in FD.SIGNAL_EINGANG else FD.SIGNAL_AKTOR
        gesehen_, offen_, letzt_ = {(fid, idx)}, [(fid, idx)], None
        while offen_:
            for (o, k), text in nachbarn.get(offen_.pop(0), []):
                if (o, k) in gesehen_:
                    continue
                gesehen_.add((o, k))
                if o in ip_von:                                       # interruption point: all of the same name
                    for o2 in ip_gleich[ip_von[o]]:
                        if (o2, 0) not in gesehen_:
                            gesehen_.add((o2, 0))
                            offen_.append((o2, 0))
                    continue
                if o not in F or not F[o]["props"]:
                    continue
                an_ = ((funk.get(o, {}).get("anschluesse") or "").split("|") + [""] * (k + 1))[k].strip()
                t_ = text or ""
                t_ = t_[:-len(an_) - 1] if an_ and t_.endswith(":" + an_) else t_
                letzt_ = t_
                c_ = anschluss_logik(o, k)
                if c_.get(0xeb06) == such_:
                    return t_
                w_ = c_.get(0xeb07) or 0
                if w_ > 0 and (o, w_ - 1) not in gesehen_:
                    gesehen_.add((o, w_ - 1))
                    offen_.append((o, w_ - 1))
                elif c_.get(0xeb0f):
                    stat["sps_symb_verweis_text"] += 1               # reference to another function: not implemented
        return letzt_

    def sps_signal(fid, idx):
        """Signal type of a PLC connection: from the connection logic, otherwise from function definition 300/1/n
        (2 DE, 3 DA, 4 AE, 5 AA - the definitions are not in every archive)."""
        sig_ = anschluss_logik(fid, idx).get(0xeb06)
        if sig_ in FD.SIGNAL_EINGANG + FD.SIGNAL_AUSGANG:
            return sig_
        pr_ = F[fid]["props"]
        if E.wert(pr_, 0xefc5) == 300 and E.wert(pr_, 0xefc6) == 1:
            return {2: 6, 3: 7, 4: 8, 5: 9}.get(E.wert(pr_, 0xefc7))
        return None

    sps_gefunden = {}                                  # (PLC connection, index) -> found sensor/actuator
    sps_ziel_anschluss = {}                            # (PLC connection, index) -> (end point text, its connection)

    def sps_ziel_ermittelt(fid, idx):
        """Symbolic address (determined, 20403) as in EPLAN (checked on 15 sheets of a test project and the 2013
        Beckhoff sample):
        - empty for a deactivated I/O connection (20438) and with "without sensor/actuator search" (20196); observed,
          not documented: in the test project exactly the channels without PLC address carry 20438, while the
          Beckhoff sample shows symbolic addresses at channels that have no PLC address at all;
        - search from the connection via the connections: sensor (input) or actuator (output) found -> end;
          continue via "target tracking (PLC) to" (eb07), interruption points of the same name and through
          feed-through terminals (100) or plug pins (101) WITHOUT their own connection logic (connection a <-> b of
          the same level); a terminal WITH logic but without forwarding (plug terminal 100/5) ends the search;
        - result = text of the function where the search ends, complete (=plant+location DT, :plug if any),
          without its own connection: "=CA+MASCHINE-S171", "=EB+CA-XSUB441:15", "=SC+CA-A615:AX.4 X2"; the
          connection itself is kept in sps_ziel_anschluss for the scheme format (symb_formatiert)."""
        w_ = {k_: w_ for k_, i_, w_ in (E.wert(F[fid]["props"], 0xea6b) or [])}
        if str(w_.get(20438) or "0") == "1" or str(w_.get(20196) or "0") == "1":
            return ""
        sig_ = sps_signal(fid, idx)
        if sig_ is None:
            return ""
        such_ = FD.SIGNAL_SENSOR if sig_ in FD.SIGNAL_EINGANG else FD.SIGNAL_AKTOR
        gesehen_, offen_, letzt_ = {(fid, idx)}, [(fid, idx)], ""
        while offen_:
            for (o, k), text in nachbarn.get(offen_.pop(0), []):
                if (o, k) in gesehen_:
                    continue
                gesehen_.add((o, k))
                if o in ip_von:
                    for o2 in ip_gleich[ip_von[o]]:
                        if (o2, 0) not in gesehen_:
                            gesehen_.add((o2, 0))
                            offen_.append((o2, 0))
                    continue
                if o not in F or not F[o]["props"]:
                    continue
                an_ = ((funk.get(o, {}).get("anschluesse") or "").split("|") + [""] * (k + 1))[k].strip()
                t_ = text or ""
                t_ = t_[:-len(an_) - 1] if an_ and t_.endswith(":" + an_) else t_
                c_ = anschluss_logik(o, k)
                if c_.get(0xeb06) == such_:
                    sps_gefunden[(fid, idx)] = o
                    sps_ziel_anschluss[(fid, idx)] = (t_, an_)
                    return t_
                letzt_ = t_
                sps_ziel_anschluss[(fid, idx)] = (t_, an_)
                pr_o = F[o]["props"]
                if E.wert(pr_o, 0xefc5) in (100, 101) and not c_:
                    weiter_ = [k ^ 1]                    # terminal/plug pin without logic: other side (level)
                else:
                    weiter_ = [(c_.get(0xeb07) or 0) - 1]
                for j_ in weiter_:
                    if j_ >= 0 and (o, j_) not in gesehen_:
                        gesehen_.add((o, j_))
                        offen_.append((o, j_))
        return letzt_

    projekt_bloecke = {z_ for r_ in funk.values() for z_, _ in SYMB_BLOECKE
                       if re.search(r"(?:^|[^=+#])" + re.escape(z_) + r"[^=+#\-:]", r_.get("bmk") or "")}

    symb_cache = {}

    def symb_formatiert(fid, idx):
        """Determined symbolic address in the format of the project's PLC scheme (symb_schema,
        symbolische_adresse_formatieren) or None if the archive holds no such format."""
        if "sep" not in symb_cache:
            symb_cache["sep"] = symb_schema(einst)
        sep_ = symb_cache["sep"]
        if sep_ is None:
            return None
        if (fid, idx) not in sps_ziel_anschluss and sps_ziel_ermittelt(fid, idx) == "":
            return ""
        dt_, an_ = sps_ziel_anschluss.get((fid, idx), ("", ""))
        return symbolische_adresse_formatieren(
            dt_, an_, sep_, projekt_bloecke, einst.get("ESBase.BmkSet.SetSuppressBracketsInDevTags") == "1")

    alle_seiten = {}
    for pid_, e_ in PG.items():
        k_ = _struktur(_kv(e_["props"], 60049))
        if k_:
            alle_seiten[pid_] = (k_.get("1100", ""), k_.get("1200", ""), _seitennr(k_))
    pfadtexte = collections.defaultdict(list)          # page -> [(x, text)] of the path function texts (layer 110)
    for _, (c_, p_) in gr.seite.items():
        o_ = E.wert(p_, 0xebf2) if p_ else None
        if c_ in (30, 83) and o_ and o_[0] == 4 and E.wert(p_, 0xebfb) == 110:
            pfadtexte[o_[1]].append(((E.wert(p_, 0xec55) or (0.0, 0.0))[0], G.text_de(E.wert(p_, 0xec5f) or "")))
    nach_bmk = collections.defaultdict(list)
    for f_, e_ in F.items():
        if e_["cls"] == 17 and e_["props"] and E.wert(e_["props"], 60402):
            nach_bmk[funk.get(f_, {}).get("bmk", "")].append(f_)
    # overview <-> schematic belong together with the same DT, the same function definition, the same plug
    # designation (eb22) and the same connection designation (help plcgui_k_arbeitsweise)
    def pin_schluessel(f_):
        r_ = funk.get(f_, {})
        return (r_.get("bmk", ""), (r_.get("anschluesse") or "").split("|")[0].strip(),
                (r_.get("steckerbez_eb22") or "").strip(), E.wert(F[f_]["props"], 0xefc5))
    nach_pin = collections.defaultdict(list)           # (DT, first connection, plug, function def.) -> functions
    for f_, e_ in F.items():
        if e_["props"] and E.wert(e_["props"], 60402):
            nach_pin[pin_schluessel(f_)].append(f_)

    def gegenstuecke(fid):
        """All counterparts (relation 20305 of the function; built here as
        EPLAN builds them: same DT, connection, plug, function definition), other page, those with a symbol first."""
        k_ = pin_schluessel(fid) if fid in F and F[fid]["props"] else ("", "", "", None)
        if not k_[1]:
            return []
        kand = [f for f in nach_pin.get(k_, []) if f != fid and fn_seite.get(f) != fn_seite.get(fid)]
        kand.sort(key=lambda f: E.wert(F[f]["props"], 0xef4e) is None)
        return kand

    def gegenstueck(fid):
        """The same function in another representation (PLC overview <-> multi-line): same DT, connection, plug
        and function definition, other page; prefers the representation with a symbol."""
        k_ = pin_schluessel(fid) if fid in F and F[fid]["props"] else ("", "", "", None)
        if not k_[1]:
            return None
        kand = [f for f in nach_pin.get(k_, []) if f != fid and fn_seite.get(f) != fn_seite.get(fid)]
        kand.sort(key=lambda f: E.wert(F[f]["props"], 0xef4e) is None)
        return kand[0] if kand else None

    def haupt_anderswo(fid, bmk):
        """Main function (without eb16) with the same DT on another page (cross-reference of a box)."""
        for f in nach_bmk.get(bmk, []):
            if f != fid and fn_seite.get(f) != fn_seite.get(fid) and E.wert(F[f]["props"], 0xeb16) is None                     and _pos(F[f]["props"]):
                return f
        return None

    def uebersicht(e):
        """Overview representation: without a symbol or with an overview symbol (EPLAN name ...OV, e.g. PLCCPOV)."""
        v_ = gr.variante(E.wert(e["props"], 0xef4d), E.wert(e["props"], 0xef4e), E.wert(e["props"], 0xef4f))
        return v_ is None or "OV" in gr.symbolname(v_[0], v_[1]).upper()

    einst = EST.lesen(arbeit)

    nb_cache = {}

    def pfad_spalte(pid_, x_, spalten=10, breite=420.0):
        """Path (column) of a position like the column numbers of the form (page 11016, otherwise the project frame):
        column widths from Form.eod (X 21509, origin eb67), start value 12025, digits 12029 - the same calculation
        as the column bar (nb_wert, placeholder 19005); a position exactly on the border belongs to the right column
        (test project, page =BD/14: target x = 168 -> "/46/4"). Without form data: 10 x 42 mm."""
        nbn = (_kv(PG[pid_]["props"], 60011).get("11016") if pid_ in PG else None) or einst.get("TrDMProject.Frame", "")
        if nbn not in nb_cache:
            nb_cache[nbn] = gr.normblatt(nbn) if nbn else None
        nb = nb_cache[nbn]
        if not nb or len(nb["spalten"][1]) < 2:
            return str(min(spalten - 1, max(0, int(x_ // (breite / spalten)))))
        x0, br = nb["spalten"]
        x, i = x0, 0
        while i < len(br) - 1 and x_ >= x + br[i]:
            x += br[i]
            i += 1
        return str(int(nb["kv"].get(12025) or 0) + i).zfill(int(nb["kv"].get(12029) or 1))

    def querverweis(f, von_pid, spalten=10, breite=420.0):
        """EPLAN cross-reference (structure per EPLAN help "cross-references - format"): page name in context
        (=plant+location only if different) + Format.SeparatorForPage + page, then SeparatorBetweenPageAndPath
        + path (column); ShowInBrackets adds brackets. Separators from the project settings.
        Path = column of the form (pfad_spalte: column widths from Form.eod, like the column bar)."""
        pid_ = fn_seite.get(f)
        if pid_ not in alle_seiten or not _pos(F[f]["props"]):
            return ""
        anl, ort, nr = alle_seiten[pid_]
        a0, o0, _ = alle_seiten.get(von_pid, ("", "", ""))
        sp = pfad_spalte(pid_, _pos(F[f]["props"])[0], spalten, breite)
        t_seite = einst.get("EsCrossReference.Format.SeparatorForPage", "/")
        t_pfad = einst.get("EsCrossReference.Format.SeparatorBetweenPageAndPath", "/")
        qv = f"{strukturteil('=', anl, a0)}{strukturteil('+', ort, o0)}{t_seite}{nr}{t_pfad}{sp}"
        return f"({qv})" if einst.get("EsCrossReference.Format.ShowInBrackets") == "1" else qv

    def pfadtext(f, links=False):
        """Path function text of a function: the text on layer 110 in the SAME path (column of the form,
        pfad_spalte) - project setting "extend path function text to the schematic path" (PathtextUsePathArea = 1;
        without it the text would have to be exactly above the insertion point).
        links=True: "extended path function text handling" (PlcGui.ExtendedPathtextHandling) - the next path
        to the left with a path function text."""
        pid_, p_ = fn_seite.get(f), _pos(F[f]["props"]) if f in F and F[f]["props"] else None
        if not p_ or not pfadtexte.get(pid_):
            return ""
        def sp(x_):
            try:
                return int(pfad_spalte(pid_, x_))
            except ValueError:
                return None
        eigene_ = sp(p_[0])
        if eigene_ is None:
            return ""
        if not links:
            gleich_ = [t_ for x_, t_ in sorted(pfadtexte[pid_]) if sp(x_) == eigene_]
            return gleich_[0] if gleich_ else ""
        kand_ = [(sp(x_), t_) for x_, t_ in pfadtexte[pid_] if sp(x_) is not None and sp(x_) < eigene_]
        return max(kand_)[1] if kand_ else ""

    artikel_daten = {}                                   # article number (22001) -> {(property, index): value}
    hersteller_namen = {}                                # manufacturer short name (22900) -> manufacturer name (22908)
    for _, e_ in P.get("Article.eod", {}).items():
        kv_ = [t for x in (e_.get("props") or []) if x[1] == "kv" for t in x[2]]
        d_ = {(t[0], t[1]): t[2] for t in kv_ if isinstance(t[2], str)}
        if d_.get((22001, 0)):
            artikel_daten[d_[(22001, 0)]] = d_
        elif d_.get((22900, 0)) and d_.get((22908, 0)):
            hersteller_namen[d_[(22900, 0)]] = d_[(22908, 0)]   # manufacturer record: short name -> name
    for d_ in artikel_daten.values():
        # 22222 manufacturer name (ARTICLE_MANUFACTURER_NAME) = name of the manufacturer record for short name 22007
        if not d_.get((22222, 0)) and hersteller_namen.get(d_.get((22007, 0))):
            d_[(22222, 0)] = hersteller_namen[d_[(22007, 0)]]

    gruppen_mit_grafik = {E.wert(p_, 0xebf1)[1] for _, (c_, p_) in gr.seite.items()
                          if p_ and E.wert(p_, 0xebf1) and E.wert(p_, 0xebf1)[0] == 26 and c_ not in (53, 26)}

    def hat_makrografik(pr):
        g_ = E.wert(pr, 0xebf1)
        return bool(g_ and g_[0] == 26 and g_[1] in gruppen_mit_grafik)

    def symb_adresse(fid, seite_pid, eig=20404, werte_idx=None):
        """Symbolic address of a PLC connection (20404; 20201/20403 determined) as EPLAN shows it on page seite_pid:
        manual (20402), otherwise determined via PLC target tracking, without =plant/+location of the page."""
        if werte_idx is None:
            werte_idx = {(k_, i_): w_ for k_, i_, w_ in (E.wert(F[fid]["props"], 0xea6b) or [])}
        g_ = fid if nachbarn.get((fid, 0)) else (gegenstueck(fid) or fid)
        a0, o0, _ = alle_seiten.get(seite_pid, ("", "", ""))
        if werte_idx.get((20402, 0)) and eig != 20403:
            return werte_idx.get((20402, 0))
        f_ = symb_formatiert(g_, 0)
        if f_ is not None:
            return f_                      # scheme format of the project (2013 archive): complete, like EPLAN's PDF
        if eig in (20201, 20403):
            # according to format 20202 "[20201<20403 ...]" 20201 shows the determined address; manual (20402) wins
            w_e = werte_idx.get((20402, 0)) or sps_ziel_ermittelt(g_, 0)
            return w_e
        manuell_ = werte_idx.get((20402, 0)) if eig == 20404 else None   # automatic = manual, otherwise determined
        if manuell_:
            w = manuell_
        else:
            # determined address without =plant/+location of the page, plug and connection remain (EPLAN output,
            # overview: "=EB-XSUB441:10", "=SC-A615:AX.4 X2", /60: "-1-X4:1")
            w = sps_ziel_ermittelt(g_, 0)
            w = re.sub(r"^=" + re.escape(a0) + r"(?=[+\-])", "", w) if a0 else w
            w = re.sub(r"\+" + re.escape(o0) + r"(?=-)", "", w) if o0 else w
        return w

    def funktionstext(fid, werte):
        """Function text (automatic) of a PLC connection. Schematic: own function text (20011), otherwise the own
        path function text, only then that of the counterpart (EPLAN output: /21 "Y-Achse sP" from the path,
        not "SP" from the counterpart; /21 "Biegeende von CNC" below DO5.7). Overview: own function text, otherwise
        that of the counterpart in the schematic. A hyphen at the end of a line joins (/22 "Nachlaufwegmessung")."""
        def eigen(f_, w_=None):
            if w_ is None:
                w_ = {k_: v_ for k_, i_, v_ in (E.wert(F[f_]["props"], 0xea6b) or [])}
            return G.text_de(w_.get(20011) or "")
        g_ = gegenstueck(fid)

        def partner():
            # nothing in the own path: function text (automatic) of the connected sensor/actuator
            # (PLC target tracking)
            for f_ in ([fid] + ([g_] if g_ else [])):
                if (f_, 0) not in sps_gefunden:
                    sps_ziel_ermittelt(f_, 0)
                z_ = sps_gefunden.get((f_, 0))
                if z_ and z_ in F and F[z_]["props"]:
                    t_ = eigen(z_) or pfadtext(z_)
                    if t_:
                        return t_
            return ""

        def links():
            # extended path function text handling: the next path to the left with a path function text
            return pfadtext(fid, links=True) if einst.get("PlcGui.ExtendedPathtextHandling", "0") == "1" else ""
        def ueb(f_):
            # overview representation: overview symbol or page of type PLC overview (page type ea8f = 3)
            pg_ = PG.get(fn_seite.get(f_))
            return uebersicht(F[f_]) or bool(pg_ and E.wert(pg_["props"], 0xea8f) == 3)
        if ueb(fid):
            # overview: function text (automatic) of the counterpart on the multi-line page, by its rules;
            # path texts of the overview page itself do not count
            if g_ and not ueb(g_):
                reihe_ = [lambda: eigen(fid, werte),
                          lambda: funktionstext(g_, {k_: v_ for k_, i_, v_ in (E.wert(F[g_]["props"], 0xea6b) or [])})]
            else:
                # no counterpart in the schematic: path function text of the overview page itself
                reihe_ = [lambda: eigen(fid, werte)] + ([lambda: eigen(g_)] if g_ else []) + \
                    [lambda: pfadtext(fid), partner]
        else:
            reihe_ = [lambda: eigen(fid, werte), lambda: pfadtext(fid)] + \
                ([lambda: eigen(g_)] if g_ else []) + [partner, links]
        w = next((t_ for t_ in (r_() for r_ in reihe_) if t_), "")
        w = re.sub(r"(?<=\w)-\s*\n\s*(?=\w)", "", w)
        w = re.sub(r"(?<=[a-zäöüß])- (?=[a-zäöüß])", "", w.replace("\n", " "))
        return w.strip()

    def _texte(fid, e, p, b, lagen, an, roh, namen, klemme, spsan, werte, bmk, seite, sammel=None):
        """sammel: list -> collect texts there as primitives ("T", anchor mm, text, height, angle, alignment)
        (for a part, e.g. the PLC channel) instead of as free texts on the sheet."""
        werte_idx = {(k_, i_): w_ for k_, i_, w_ in (E.wert(e["props"], 0xea6b) or [])}
        # property texts at the EPLAN position (connection texts relative to the connection point)
        beschr = [w for w in E.wert(e["props"], 0xeb1a, alle=True) if isinstance(w, str)]
        werte_k = {}
        # cross-reference display 20021 (EPLAN FUNC_SUPPRESSCROSSREFERENCE): 0 automatic (only if the visible DT
        # is not empty), 1 never, 2 always
        try:
            # 20021 is a property of the function itself (not of the main function): archive data of test projects -
            # auxiliary functions without their own 20021 show the reference even if the main function carries 1 (never)
            qv_anzeige = int(werte_idx.get((20021, 0)) or 0)
        except ValueError:
            qv_anzeige = 0
        for (eig, idx), (tx, ty, h, ang, ausr, am, auf) in lagen.items():
            if eig == 20028 and not klemme and 1 <= idx <= len(roh):
                w = roh[idx - 1]
            elif eig == 20029 and 1 <= idx <= len(beschr):
                w = beschr[idx - 1]                      # EPLAN also prints a leading "\" (\Channel)
            elif eig in (20036, 20038):                  # 20036: connection designation at a box pin ("24", "+5V")
                w = " ".join(namen)
            elif eig == 20039:
                w = " ".join(x for x in beschr if x)
            elif eig == 20435:
                w = " ".join(namen)
            elif eig == 20301:
                # overview cross-reference (pair cross-reference): depends neither on 20021 nor on the visible DT;
                # relevant per EsCrossReference.Plc.ShowPairCrossreferenceOnCircuit (schematic)
                # or ...OnPlcOverview (overview); text = all counterparts, one reference per line
                ueb_ = uebersicht(e)
                if einst.get("EsCrossReference.Plc.ShowPairCrossreferenceOn" + ("PlcOverview" if ueb_ else "Circuit"),
                             "1") == "0":
                    w = ""
                else:
                    w = "\n".join(x for x in (querverweis(g_, seite[1]) for g_ in gegenstuecke(fid)) if x)
            elif eig in (20300, 20306) and not qv_relevant(fid):
                w = ""                                   # own cross-reference display (20021) or visible DT empty
            elif eig == 20306:                                       # cross-reference to the main function only
                g_ = haupt_anderswo(fid, bmk)
                w = querverweis(g_, seite[1]) if g_ and qv_relevant(g_) else ""
            elif eig == 20300:
                g_ = gegenstueck(fid) or (haupt_anderswo(fid, bmk) if fid in box_rect else None)
                # a device box or PLC box (1303, 301) that is itself the main function (no eb16) and has no
                # counterpart lists its auxiliary functions like any main function (help "main and auxiliary
                # functions"; Beckhoff sample: "/2.5 /2.4" below the panel box -A1, "/3.0 /4.0" below -U1)
                haupt_kasten_ = fid in box_rect and not g_ and E.wert(F[fid]["props"], 0xeb16) is None \
                    and E.wert(F[fid]["props"], 0xefc5) in (1303, 301)
                if (g_ or fid in box_rect) and not haupt_kasten_:
                    # PLC connection -> its counterpart in the PLC overview: the channel there shows no DT of its
                    # own, the visible DT is that of the card (main function of the same DT), so the card decides
                    # (Beckhoff sample: "=K1/3.5" below every card DT on the sensor pages)
                    rel_ = bool(g_) and (qv_relevant(g_) or (spsan and any(
                        qv_relevant(z_) for z_ in qv_ziele(g_, funk.get(g_, {}).get("bmk", "")))))
                    # the reference points to the card itself (its main function in the overview), not to the
                    # channel: Beckhoff sample "=K1/3.3" below "=K1+K1-DI1" with the card at x = 160 (column 3) and
                    # the channels at x = 168/180 (column 4)
                    karte_ = haupt_anderswo(fid, bmk) if spsan and g_ else None
                    if karte_ and fn_seite.get(karte_) != fn_seite.get(g_):
                        karte_ = None
                    w = querverweis(karte_ or g_, seite[1]) if rel_ else ""
                else:
                    # auxiliary function -> its main function, main function -> all auxiliary functions of the same name
                    # and the same representation type (EPLAN help "main and auxiliary functions"), qv_relevant per
                    # target; one reference per line (NoOfCrossReferencesInBlock = 1)
                    w = "\n".join(x for x in (querverweis(z_, seite[1]) for z_ in qv_ziele(fid, bmk)
                                               if qv_relevant(z_)) if x)
            elif eig in (20201, 20403, 20404) and spsan:
                w = symb_adresse(fid, seite[1], eig, werte_idx)
            elif eig == 20031 and spsan:
                w = funktionstext(fid, werte)
            elif eig == 20901:                                       # additional field: exactly this index
                w = G.text_de(werte_idx.get((eig, idx)) or je_bmk[bmk].get((eig, idx)) or "")
            elif eig == 20201 and not spsan and ziel_format(werte_idx.get((20202, idx)) or ""):
                # user-defined property: format 20202 [index] = sequence of [20201<property ...], [SP], [LF]
                # (cable definition of a 2013 archive: "-W1-S1 RKXX" / "4x0,25 mm²")
                def eig_wert(k_):
                    if k_ == 20010:
                        # DT without the structure levels equal to the page and without empty level prefixes
                        a0, o0, _ = alle_seiten.get(seite[1], ("", "", ""))
                        d_ = re.sub(r"^=" + re.escape(a0) + r"(?=[+\-])", "", bmk) if a0 else bmk
                        d_ = re.sub(r"\+" + re.escape(o0) + r"(?=-)", "", d_) if o0 else d_
                        return re.sub(r"^\+(?=-)", "", d_)
                    if k_ == 20071:
                        n_, q_ = werte.get(20042) or "", werte.get(20043) or ""
                        ein_ = QUERSCHNITT_EINHEIT.get(str(werte.get(20068) or "0"), "mm²")
                        return f"{n_}x{q_} {ein_}" if n_ and q_ else ""
                    return G.text_de(str(werte.get(k_) or ""))
                w = format_auswerten(werte_idx.get((20202, idx)), eig_wert)
            elif eig == 20200 and idx >= 1 and (artikel.get(fid) or artikel.get(je_bmk_fid.get(bmk))):
                # type number of the part with this index (PLC box of a 2013 archive: "EL1002" at the bottom right;
                # the value is the type number of the part reference, the same as in the parts list)
                arts_ = artikel.get(fid) or artikel.get(je_bmk_fid.get(bmk), [])
                w = arts_[idx - 1].get("Typnummer (22002)", "") if idx <= len(arts_) else ""
            elif eig in FUNKTION_ARTIKEL and idx >= 1 and (eig, idx) not in werte_idx:
                # article property of the function (article number 20100[idx], else that of the main function)
                nr_ = werte_idx.get((20100, idx)) or je_bmk[bmk].get((20100, idx)) or ""
                w = str(artikel_daten.get(nr_, {}).get((FUNKTION_ARTIKEL[eig], 0)) or "")
                w = G.text_de(w) if "@" in w else w
            elif 22000 <= eig < 23000:
                # article property: idx = article * 1000 + property index (eplan_grafik._index); auxiliary functions
                # show the articles of their main function (same DT)
                arts_ = artikel.get(fid) or artikel.get(je_bmk_fid.get(bmk), [])
                k_, ei_ = (idx // 1000 - 1, idx % 1000) if idx >= 1000 else (max(0, idx - 1), 0)
                w = ""
                # article number of exactly this article: function 20100[index] (or the main function), else parts list
                nr_ = werte_idx.get((20100, k_ + 1)) or je_bmk[bmk].get((20100, k_ + 1)) or ""
                if nr_ and nr_ in artikel_daten:
                    st_ = artikel_daten[nr_]
                    w = st_.get((eig, ei_)) or (st_.get((eig, 0)) if ei_ <= 1 else "") or ""
                elif 0 <= k_ < len(arts_):
                    st_ = artikel_daten.get(arts_[k_].get("Artikelnummer", ""), {})
                    w = st_.get((eig, ei_)) or (st_.get((eig, 0)) if ei_ <= 1 else "") or                         arts_[k_].get(ARTIKEL_SPALTE.get(eig, ""), "")
                w = G.text_de(w) if w and "@" in w else (w or "")
                if w in ("0", "0.0"):
                    w = ""
            elif eig == 20005:                           # DT (identifying) in the project's structure format
                w = bmk_ident(bmk, E.wert(e["props"], 0xefc5))
            elif eig == 20073:                           # cable: type, number of cores x cross-section with unit
                n_, q_ = werte.get(20042) or "", werte.get(20043) or ""
                ein_ = QUERSCHNITT_EINHEIT.get(str(werte.get(20068) or "0"), "mm²")
                w = " ".join(t for t in (werte.get(20040) or "", f"{n_}x{q_} {ein_}" if n_ and q_ else "") if t)
            elif eig == 20071:                           # cable: number of cores x cross-section with unit
                n_, q_ = werte.get(20042) or "", werte.get(20043) or ""
                ein_ = QUERSCHNITT_EINHEIT.get(str(werte.get(20068) or "0"), "mm²")
                w = f"{n_}x{q_} {ein_}" if n_ and q_ else ""
            elif eig == 31007:                           # connection/core: cross-section with unit (as definition point)
                q_ = str(werte_idx.get((31002, idx)) or werte.get(31002) or "")
                w = f"{q_} mm²" if q_ else ""
            elif eig == 20006:                           # DT (complete)
                w = bmk
            elif eig == 20053:                           # cable: number of cores x cross-section ("8x0,34")
                n_, q_ = werte.get(20042) or "", werte.get(20043) or ""
                w = f"{n_}x{q_}" if n_ and q_ else (n_ or q_)
            elif eig == 20211:                           # higher-level DT, without project structures, with prefix
                w = bmk[bmk.index("-"):] if "-" in bmk else ""
            elif eig == 20010 and klemme:
                # terminal: visible DT where 20010 is placed visibly. Without a visible DT stored by EPLAN (60145)
                # the terminal takes the DT from the left (help) and shows none, even where the text is placed
                # (test projects: only terminal 1 of -XD1 carries 60145, the following terminals do not; an older
                # archive places 20010 at every terminal of -XM1/-XP0, EPLAN prints it only at the one with 60145)
                pr_k = F[fid]["props"] if fid in F else None
                ohne_fmt = not (pr_k and isinstance(E.wert(pr_k, 60145), str))
                w = "" if (ohne_fmt and KLEMMEN_BMK_VON_LINKS) else sichtbar(bmk, seite[1], p, fid)
            elif eig == 20010 and werte.get(20010):
                w = werte[20010]
            elif eig == 20010 and spsan:
                # visible DT only if EPLAN stored it at the function (eaf0); the following channels of a card take
                # it from the first and show none (EPLAN output: "=SB-A3" only at the first of eight channels)
                if fid in F and F[fid]["props"] and E.wert(F[fid]["props"], 0xeaf0) is None:
                    w = ""
                elif fid in F and F[fid]["props"] and isinstance(E.wert(F[fid]["props"], 0xeaf1), str):
                    # the visible DT EPLAN stored (format 60145 with the values 60144), with the structure levels it
                    # names (Beckhoff sample, fieldbus overview =S1.7: "=S1.7+S1-A1-A2")
                    w = sichtbar(bmk, seite[1], p, fid)
                else:
                    a0, o0, _ = alle_seiten.get(seite[1], ("", "", ""))
                    w = re.sub(r"^=" + re.escape(a0) + r"(?=[+\-])", "", bmk) if a0 else bmk
                    w = re.sub(r"\+" + re.escape(o0) + r"(?=-)", "", w) if o0 else w
            elif getattr(lagen, "relation", {}).get((eig, idx)) == 20064 and (eig, idx) in je_bmk[bmk]:
                w = G.text_de(je_bmk[bmk][(eig, idx)])         # value of the main function (RelationType MainFunction)
            elif (eig, idx) in werte_idx or eig in werte:      # every placed property with a value (e.g. 20406)
                w = G.text_de(werte_idx.get((eig, idx)) or werte.get(eig) or "")
            elif fid in box_rect and eig in ZEIGEN and (eig, 0) in je_bmk[bmk]:   # box: value of the main function
                w = G.text_de(je_bmk[bmk][(eig, 0)])
            else:
                w = ""
            # alignment box with fixed width (ee25 bit 0x10; 0x30 = fixed width and height, e.g. the function text
            # in the PLC boxes of a 2013 archive): EPLAN wraps the text
            if w and (getattr(lagen, "boxart", {}).get((eig, idx), 0) & 0x10) and \
                    getattr(lagen, "boxbreite", {}).get((eig, idx)):
                w = G.umbrechen(w, lagen.boxbreite[(eig, idx)], lagen[(eig, idx)][2])
            werte_k[(eig, idx)] = w or ""
        lage_k = {}
        # QET draws the DT (20010) as the part label, not as a property text; for docking it still counts as an
        # occupied reference text (otherwise the next text of the chain lands exactly on the DT)
        stapel_w = dict(werte_k)
        if (20010, 0) in lagen and not stapel_w.get((20010, 0), "").strip() and not klemme and not spsan \
                and e["cls"] != 59:
            stapel_w[(20010, 0)] = sichtbar_gespeichert(bmk, seite[1], p, fid) or ""   # an empty DT occupies no line

        def lage_von(key, tiefe=0):
            # stacked texts: one line above the reference text if it has a value
            if key in lage_k:
                return lage_k[key]
            tx, ty, h, ang, ausr, am, auf = lagen[key]
            # an empty text of a vertical chain takes no line: the text docks to the last text above it that has a
            # value, with that text's line count (else a multi-line text docked to an empty cross-reference below a
            # two-line DT overlaps the DT: "400V / 32A / 11,5kW" under "+S1 / -Q1")
            for _ in range(12):
                if not (auf in lagen and not getattr(auf, "richtung", 0) & 0x60 and not stapel_w.get(auf, "").strip()
                        and lagen[auf][6] in lagen and not getattr(lagen[auf][6], "richtung", 0) & 0x60):
                    break
                auf = lagen[auf][6]
            if auf in lagen and tiefe < 12:
                bx, by = lage_von(auf, tiefe + 1)
                if getattr(auf, "richtung", 0) & 0x60:
                    # dock horizontally (style 32 right / 64 left, matches EPLAN's output):
                    # running edge = edge of the reference text (width from the alignment column), advanced by
                    # width + 0.3 x text height of the START text; empty text: width 0, no gap.
                    # The docked text lies with its edge at the running edge, same anchor height.
                    def _breite(k_):
                        z_ = [z for z in stapel_w.get(k_, "").split("\n") if z.strip()]
                        return max((G.breite_px(z, lagen[k_][2] * G.TAHOMA_EM) for z in z_), default=0.0)
                    wurzel_ = auf
                    for _ in range(12):
                        if lagen.get(wurzel_) and lagen[wurzel_][6] in lagen:
                            wurzel_ = lagen[wurzel_][6]
                    sk_ = MASSSTAB.get(seite[1], 1.0) or 1.0                                   # paper -> model
                    anteil_ = (0.0, 0.5, 1.0)
                    wa_, wb_ = _breite(auf) * sk_, _breite(key) * sk_
                    links_a = bx - wa_ * anteil_[((lagen[auf][4] or 7) - 1) % 3]
                    abstand_ = 0.3 * lagen[wurzel_][2] * sk_ if wa_ > 1e-5 else 0.0
                    if getattr(auf, "richtung", 0) & 0x20:
                        links_b = links_a + wa_ + abstand_
                    else:
                        links_b = links_a - abstand_ - wb_
                    # along the writing direction of the start text (text angle ee22)
                    d_ = links_b + wb_ * anteil_[((ausr or 7) - 1) % 3] - bx
                    w_ = lagen[wurzel_][3] or 0.0
                    lage_k[key] = (bx + d_ * math.cos(w_), by + d_ * math.sin(w_))
                    return lage_k[key]
                if stapel_w.get(auf, "").strip():
                    # docking direction from EPLAN (DockingStyle); if not given: upwards, downwards for a reference
                    # text aligned at the top
                    r_ = getattr(auf, "richtung", 0)
                    # direction of the chain (start text): 16 above, 8 below
                    nach_unten = r_ == 8 or (not r_ and (lagen[auf][4] or 7) in (1, 2, 3))
                    # spacing as in EPLAN (matches EPLAN's output): line height
                    # L = cell height of the font = 1.5 x text height per line; the part
                    # above/below the anchor depends on the alignment (stacked texts follow the reference)
                    a_ = lagen[auf][4] or 7
                    zl_a = max(1, stapel_w.get(auf, "").count("\n") + 1)
                    zl_b = max(1, stapel_w.get(key, "").count("\n") + 1)
                    ueber_a, unter_a = G.zeilenanteile(a_, lagen[auf][2] * G.ZELLE * zl_a)
                    ueber_b, unter_b = G.zeilenanteile(a_, h * G.ZELLE * zl_b)
                    zeile_ = (unter_a + ueber_b if nach_unten else ueber_a + unter_b) * \
                        (MASSSTAB.get(seite[1], 1.0) or 1.0)                                  # paper -> model dimension
                    # offset along (-sin, cos) of the angle of the first block text (matches rotated blocks in
                    # EPLAN's output)
                    wurzel_ = auf
                    for _ in range(12):
                        if lagen.get(wurzel_) and lagen[wurzel_][6] in lagen:
                            wurzel_ = lagen[wurzel_][6]
                    w_ = lagen[wurzel_][3] or 0.0
                    zeile_ = -zeile_ if nach_unten else zeile_
                    bx, by = bx - zeile_ * math.sin(w_), by + zeile_ * math.cos(w_)
                lage_k[key] = (bx, by)
            else:
                if am and 1 <= key[1] <= len(an):
                    tx, ty = tx + an[key[1] - 1][0], ty + an[key[1] - 1][1]
                lage_k[key] = (tx, ty)
            return lage_k[key]
        gesetzt = set()
        sk = MASSSTAB.get(seite[1], 1.0) or 1.0                 # scaled page: model dimensions -> paper
        for key, w in werte_k.items():
            if w.strip():
                tx, ty = lage_von(key)
                tx, ty = tx / sk, ty / sk
                kenn = (w.strip(), round(p[0] + tx), round(p[1] + ty))
                if kenn in gesetzt:
                    continue
                gesetzt.add(kenn)
                h, ausr = lagen[key][2], lagen[key][4]
                if lagen[key][6] in lagen:                       # stacked: alignment of the reference
                    ausr = lagen[lagen[key][6]][4] or ausr
                # position in model dimensions (/ scale), font height of property texts in paper dimensions (1.5 mm)
                if G.PROTOKOLL is not None:
                    G.KONTEXT = {"art": "eig", "folio": b.folio, "fid": fid, "cls": e["cls"],
                                 "fd": E.wert(e["props"], 0xefc5), "var": E.wert(e["props"], 0xef4f), "eig": list(key),
                                 "ang_eplan": lagen[key][3], "auf": list(lagen[key][6]) if lagen[key][6] in lagen
                                 else None, "richtung": getattr(lagen[key][6], "richtung", 0),
                                 "box": getattr(lagen, "boxbreite", {}).get(key), "kasten": fid in box_rect,
                                 "im_kasten": fid in im_kasten, "sk": sk, "am": lagen[key][5]}
                # text angle ee22 (rad counter-clockwise) as for free texts
                if sammel is not None:
                    # 7th field: property (number, index) - the PLC channel turns it into element information
                    sammel.append(("T", (p[0] + tx, p[1] + ty), w, h, lagen[key][3] or 0.0, ausr, key,
                                   getattr(lagen, "stil", {}).get(key, {})))
                else:
                    texte_je_blatt[b.folio].append(G.text_auf_blatt(w, (p[0] + tx, p[1] + ty), h,
                                                                     lagen[key][3] or 0.0, ausr,
                                                                     stil=getattr(lagen, "stil", {}).get(key)))
                if DIAGNOSE and any(d_ in w for d_ in DIAGNOSE):
                    print(f"DIAG {w!r} fid {fid} eig {key} anker ({p[0] + tx:.1f},{p[1] + ty:.1f}) h {h} "
                          f"ausr {ausr} lage {lagen[key][:2]} auf {lagen[key][6]}")
        # position of the DT (20010) after docking/angle: QET draws it as the part label (caller)
        return lage_von((20010, 0)) if (20010, 0) in lagen else None

    pins = {}                              # (object_id, connection index) -> (part, terminal)
    teile = {}                             # function -> placed part (for master/slave)
    fn_seite = {fid: E.wert(e["props"], 60402)[1] for fid, e in F.items()
                if e["props"] and E.wert(e["props"], 60402)}

    def roh_von(fid):
        return [n.strip() for n in (funk.get(fid, {}).get("anschluesse") or "").split("|")]

    _fortschritt(55, "boxes")
    # black boxes: device box (function definition 1303) or PLC card (301) together with everything in its
    # EPLAN macro group (device connections, contacts, graphics) -> ONE QET part (master)
    im_kasten, kasten_teil, kasten_gruppen = {}, {}, collections.defaultdict(set)
    texte_im_bauteil = set()                          # functions whose property texts are already in the part
    makros = collections.defaultdict(list)            # (page, macro group) -> boxes
    for bfid, (x0, y0, x1, y1, pid, ex_i) in box_rect.items():
        e = F[bfid]
        ref = E.wert(e["props"], 0xebf1)
        if e["cls"] == 17 and E.wert(e["props"], 0xefc5) in (1303, 301) and ref and ref[0] == 26 and pid in blatt:
            makros[(pid, ref[1])].append(bfid)
    makro_mitglieder = {}
    for (pid, g), kaesten_m in makros.items():
        makro_mitglieder[(pid, g)] = [f for f, e2 in F.items() if f not in kaesten_m and fn_seite.get(f) == pid
                                      and e2["props"] and _pos(e2["props"])
                                      and g in gr.gruppen_kette(E.wert(e2["props"], 0xebf1))]

    # PLC cards: channels (PLC connections, function definition 300, with address 20400) per DT in the whole project
    def sps_adresse_eigen(f_):
        return G.text_de({k_: w_ for k_, i_, w_ in (E.wert(F[f_]["props"], 0xea6b) or [])}.get(20400) or "").strip()

    io_name = re.compile(r"^(?:[DA]?[IOQE]|IN|OUT|[EA])\s*\d", re.I)

    def sps_beschreibung(f_):
        return " ".join(w_.strip() for w_ in E.wert(F[f_]["props"], 0xeb1a, alle=True) if isinstance(w_, str)
                        and w_.strip())

    def sps_adresse(f_):
        """Channel address: PLC address (20400); without it the connection designation if it is an I/O name
        ("DI1.2"), otherwise the connection description (20029, eb1a) if it is an I/O name ("DO5.7" at connection 7,
        Cybelec MVA-AA6) or the signal type of the connection DE/DA/AE/AA."""
        a_ = sps_adresse_eigen(f_)
        if a_:
            return a_
        n_ = " ".join(n for n in roh_von(f_) if n)
        if n_ and io_name.match(n_):
            return n_
        d_ = sps_beschreibung(f_)
        if d_ and (io_name.match(d_) or anschluss_logik(f_, 0).get(0xeb06) in FD.SIGNAL_EINGANG + FD.SIGNAL_AUSGANG):
            return d_
        return ""

    sps_anschluesse = collections.defaultdict(list)    # DT -> PLC connections with address
    for f_, e_ in F.items():
        if e_["cls"] == 17 and e_["props"] and E.wert(e_["props"], 0xefc5) == 300 and fn_seite.get(f_) \
                and sps_adresse(f_):
            sps_anschluesse[funk.get(f_, {}).get("bmk", "")].append(f_)

    def _natur(t_):
        return [(0, int(x_)) if x_.isdigit() else (1, x_) for x_ in re.split(r"(\d+)", t_ or "") if x_]

    def sps_kanaele(bmk_):
        """Channel table of card bmk_: one entry per address, in channel order (address sorted naturally);
        values preferably from the schematic representation (not the overview). Type from the signal type of the
        connection (function definition: DE/DA/AE/AA), otherwise from the channel name (20407) or the address."""
        nach_adr = collections.OrderedDict()
        for f_ in sorted(sps_anschluesse.get(bmk_, []), key=lambda f_: (not uebersicht(F[f_]), f_)):
            nach_adr.setdefault(sps_adresse(f_), []).append(f_)
        alt_stat = collections.Counter(stat)           # only read values, do not change the report counters
        kan = []
        for adr_, fs_ in nach_adr.items():
            schaltplan_ = [f_ for f_ in fs_ if not uebersicht(F[f_])] or fs_
            ansch_ = []
            for f_ in fs_:                              # overview first: all connections of the card are there
                for n_ in roh_von(f_):
                    if n_ and n_ not in ansch_:
                        ansch_.append(n_)
            werte_ = {}
            for k_, i_, w_ in (E.wert(F[schaltplan_[0]]["props"], 0xea6b) or []):
                werte_.setdefault(k_, w_)
            sig_ = anschluss_logik(fs_[0], 0).get(0xeb06)
            name_ = G.text_de(werte_.get(20407) or "").strip().upper()
            typ_ = {6: "entree_digitale", 7: "sortie_digitale", 8: "entree_analogique",
                    9: "sortie_analogique"}.get(sig_)
            if not typ_:
                n_ = (name_ or adr_).upper()
                analog_ = str(werte_.get(20405) or "BOOL").upper() not in ("BOOL", "BIT", "") or \
                    bool(re.match(r"A[IOQEA]\s*\d", n_))
                aus_ = not re.match(r"(IN|DI|AI|AE|I|E)", n_) and bool(re.match(r"(OUT|DQ|DO|AQ|AO|AA|Q|A)", n_))
                typ_ = ("sortie_" if aus_ else "entree_") + ("analogique" if analog_ else "digitale")
            funktion_ = next((t_ for t_ in (funktionstext(f_, {k_: w_ for k_, i_, w_ in
                                                             (E.wert(F[f_]["props"], 0xea6b) or [])})
                                            for f_ in schaltplan_) if t_), "")
            kommentar_ = next((t_ for t_ in (symb_adresse(f_, fn_seite.get(f_), 20201) for f_ in schaltplan_) if t_), "")
            kan.append({"type": typ_, "address": adr_, "function": funktion_, "comment": kommentar_,
                        "terminals": ansch_[:4] or [""], "name": name_})
        stat.clear()
        stat.update(alt_stat)
        kan.sort(key=lambda k_: _natur(k_["address"]))
        return kan

    # per card DT exactly ONE black box as PLC master: the one with the most PLC connections (overview of the card),
    # otherwise a PLC card (function definition 301); other boxes with the same DT stay device boxes
    sps_karte, sps_kanaele_von = {}, {}                # (page, macro group) -> DT; DT -> channel table
    kand_ = collections.defaultdict(list)
    for (pid, g), kaesten_m in makros.items():
        bmk_k = funk.get(sorted(kaesten_m, key=lambda f: (box_rect[f][0], -box_rect[f][3]))[0], {}).get("bmk", "")
        n_sps = sum(1 for f_ in makro_mitglieder[(pid, g)]
                    if E.wert(F[f_]["props"], 0xefc5) == 300 and sps_adresse(f_))
        ist_301 = any(E.wert(F[k_]["props"], 0xefc5) == 301 for k_ in kaesten_m)
        if bmk_k and sps_anschluesse.get(bmk_k) and (n_sps or ist_301):
            kand_[bmk_k].append((n_sps, ist_301, -pid, -g, (pid, g)))
    for bmk_k, ks_ in kand_.items():
        kan_ = sps_kanaele(bmk_k)
        if kan_:
            sps_karte[max(ks_)[4]] = bmk_k
            sps_kanaele_von[bmk_k] = kan_
    sps_master = {}                                     # DT -> placed part of the PLC card
    sps_master_label = {}                               # part -> designation was visible (otherwise hidden)

    for (pid, g), kaesten_m in makros.items():
        kaesten_m.sort(key=lambda f: (box_rect[f][0], -box_rect[f][3]))
        bfid = kaesten_m[0]                            # main box: top left
        pr = F[bfid]["props"]
        p0 = _pos(pr)
        x0, y0, x1, y1 = box_rect[bfid][:4]
        mitglieder = makro_mitglieder[(pid, g)]
        rel = (-p0[0], -p0[1])
        formen = []
        for kf in kaesten_m:
            a0, b0, a1, b1 = box_rect[kf][:4]
            pk = F[kf]["props"]
            block_ = gr.blockformen(pk)
            if not block_:
                formen.append(("P", [(a0 + rel[0], b0 + rel[1]), (a1 + rel[0], b0 + rel[1]),
                                     (a1 + rel[0], b1 + rel[1]), (a0 + rel[0], b1 + rel[1]),
                                     (a0 + rel[0], b0 + rel[1])], True, False, False))
            vb = gr.variante(E.wert(pk, 0xef4d), E.wert(pk, 0xef4e), E.wert(pk, 0xef4f))
            if vb:
                dk = (_pos(pk)[0] + rel[0], _pos(pk)[1] + rel[1])
                formen += [_verschoben(f, dk) for f in gr.formen(vb[0], vb[2])]
            # graphic block of the box function itself (ea69, see the extent above) instead of the outline
            formen += [_verschoben(f, rel) for f in block_]
            if kf != bfid:
                im_kasten[kf] = bfid
                extra[pid][box_rect[kf][5]] = None
                # the placed property texts of a further box of the macro (DT, cross-reference ...) go into the
                # part as well: the box keeps its own text positions (ea65), as the main box below
                werte_k = {}
                for k_, i_, w_ in (E.wert(pk, 0xea6b) or []):
                    werte_k.setdefault(k_, w_)
                lagen_k = _lagen(gr.textlagen(vb[0], vb[2], pk) if vb else {}, G.textlagen(pk))
                bmk_kf = funk.get(kf, {}).get("bmk", "")
                if (20010, 0) in lagen_k:
                    werte_k[20010] = sichtbar(bmk_kf, pid, _pos(pk), kf)
                ges_k = []
                _texte(kf, F[kf], _pos(pk), blatt[pid], lagen_k, [], roh_von(kf), [n for n in roh_von(kf) if n],
                       False, False, werte_k, bmk_kf, (4, pid), sammel=ges_k)
                formen += [_verschoben(t_, rel) for t_ in ges_k]
                texte_im_bauteil.add(kf)
        formen += [_verschoben(f, rel) for f in gr.seitenformen(pid, nur=g)]
        for i_, n_, v_, lage_ in gr.seitensymbole(pid, nur=g):
            vv = gr.variante(i_, n_, v_)
            if vv:
                formen += [_verschoben(f, (lage_[0] + rel[0], lage_[1] + rel[1])) for f in gr.formen(vv[0], vv[2])]
        bmk_b = funk.get(bfid, {}).get("bmk", "")
        ge_b = (re.match(r"(=[^+\-]*)?(\+[^\-]*)?(-.*)?$", bmk_b) or [None] * 4)[3] or ""
        anschl, namen_, zuord = [], [], {}
        for m in mitglieder:
            pm = _pos(F[m]["props"])
            d = (pm[0] + rel[0], pm[1] + rel[1])
            vm = gr.variante(E.wert(F[m]["props"], 0xef4d), E.wert(F[m]["props"], 0xef4e), E.wert(F[m]["props"], 0xef4f))
            pts = [(0.0, 0.0, 4)]
            if vm:
                formen += [_verschoben(f, d) for f in gr.formen(vm[0], vm[2])]
                pts = gr.anschluesse(vm[0], vm[2])
            rm = roh_von(m)
            ge_m = (re.match(r"(=[^+\-]*)?(\+[^\-]*)?(-.*)?$", funk.get(m, {}).get("bmk", "")) or [None] * 4)[3] or ""
            sub = ge_m[len(ge_b) + 1:] if ge_b and ge_m.startswith(ge_b + "-") else ""
            for i, (ax, ay, r_) in enumerate(pts):
                if i >= max(1, len(rm)):
                    break
                nm = (f"{sub}:" if sub else "") + (rm[i] if i < len(rm) and rm[i] else str(i + 1))
                while nm in namen_:
                    nm += "'"
                anschl.append((d[0] + ax, d[1] + ay, r_))
                namen_.append(nm)
                zuord[(m, i)] = nm
            if len(pts) == 1:
                for i in range(1, len(rm)):
                    zuord[(m, i)] = zuord[(m, 0)]
            # property texts of the function in the box (PLC channel: address, cross-reference, symbolic address,
            # function text ...) belong in the part, not loose on the sheet (an I/O field is one part)
            em = F[m]
            werte_m = {}
            for k_, i_, w_ in (E.wert(em["props"], 0xea6b) or []):
                werte_m.setdefault(k_, w_)
            r_m = funk.get(m, {})
            klemme_m = bool(r_m.get("20030 Klemmen-/Anschlussbezeichnung")) or 20030 in werte_m
            lagen_m = _lagen(gr.textlagen(vm[0], vm[2], em["props"]) if vm else {}, G.textlagen(em["props"]))
            ges_m = []
            _texte(m, em, pm, blatt[pid], lagen_m, gr.anschluesse(vm[0], vm[2]) if vm else [], rm,
                   [n for n in rm if n], klemme_m, E.wert(em["props"], 0xefc5) == 300, werte_m, r_m.get("bmk", ""),
                   _wert(em["props"], 60402), sammel=ges_m)
            formen += [_verschoben(t_, rel) for t_ in ges_m]
            texte_im_bauteil.add(m)
            im_kasten[m] = bfid
        kurz_b = sichtbar(bmk_b, pid, p0, bfid)
        # property texts of the box itself (card type, additional fields, article, cross-reference ...) also in the part
        werte_b = {}
        for k_, i_, w_ in (E.wert(pr, 0xea6b) or []):
            werte_b.setdefault(k_, w_)
        lagen_b = _lagen(gr.textlagen(vb[0], vb[2], pr) if vb else {}, G.textlagen(pr))
        # article texts without position and without reference: at the bottom of the box, index 1 lowest
        art_keys = sorted(k_ for k_, v_ in lagen_b.items() if 22000 <= k_[0] < 23000 and v_[6] is None
                          and abs(v_[0]) < 1e-6 and abs(v_[1]) < 1e-6)
        for j_, k_ in enumerate(art_keys):
            x_, y_, h_, a_, au_, am_, auf_ = lagen_b[k_]
            lagen_b[k_] = ((x0 + x1) / 2 - p0[0], y0 - p0[1] + 1.0 + j_ * h_ * 1.35, h_, a_, 8, am_, None)
        if (20010, 0) in lagen_b:
            werte_b[20010] = kurz_b                          # DT as text at the start of the stack (as in EPLAN)
        ges_b = []
        _texte(bfid, F[bfid], p0, blatt[pid], lagen_b, [], roh_von(bfid), [n for n in roh_von(bfid) if n],
               False, False, werte_b, bmk_b, (4, pid), sammel=ges_b)
        formen += [_verschoben(t_, rel) for t_ in ges_b]
        # PLC card (overview of the card): master "plc" with the channel table of all channels of its DT in the
        # project; the PLC channels (slaves) hang on it, selection properties > PLC moves them to another free channel
        karte_ = sps_karte.get((pid, g))
        rolle_b = ("master", "plc", sps_kanaele_von[karte_]) if karte_ else ("master", "commutator")
        xml = G.mit_rolle(G.element_xml(f"EPLAN Black Box {ge_b or bmk_b} ({pid}-{g})", formen, anschl,
                                        f"Black box (device box with macro contents) from an EPLAN project import, {bmk_b}"
                                        + (", PLC card" if karte_ else ""),
                                        namen=namen_), rolle_b)
        sig = hashlib.md5(xml.encode("utf-8")).hexdigest()[:8]
        haupt_b = BIB.hauptartikel(artikel.get(bfid, []))
        for m in kaesten_m + mitglieder:
            haupt_b = haupt_b or BIB.hauptartikel(artikel.get(m, []))
        rel_p = f"{SYMBOLE}/BlackBox/{re.sub(r'[^A-Za-z0-9_+-]', '_', bmk_b)[:40]}_{sig}.elmt"
        ziel_b = os.path.join(S.COMPANY, *rel_p.split("/"))
        os.makedirs(os.path.dirname(ziel_b), exist_ok=True)
        if not os.path.exists(ziel_b):
            open(ziel_b, "w", encoding="utf-8").write(xml)
        pfad_b = S.U + rel_p
        infos_b = {"function_bmk": bmk_b}
        if haupt_b:
            infos_b.update({"manufacturer": BIB.HERSTELLER.get(haupt_b.get("Hersteller (22007)", ""),
                                                               haupt_b.get("Hersteller (22007)", "")),
                            "manufacturer_reference": haupt_b.get("Bestellnummer (22003)", ""),
                            "designation": haupt_b.get("Bezeichnung 1 (22004)", "")})
        lagen_b0 = _lagen(gr.textlagen(vb[0], vb[2], pr) if vb else {}, G.textlagen(pr))
        label_b = "" if {(20010, 0), (20211, 0), (20005, 0), (20006, 0)} & lagen_b0.keys() else kurz_b
        # PLC card: always set the designation (selection properties > PLC shows the card with its DT); if the DT
        # is already a text in the box, the designation field becomes an empty user text after linking
        tb = blatt[pid].setze(pfad_b, *_px(p0), label=kurz_b if karte_ else label_b, infos=infos_b,
                              label_xy=(round((x0 - p0[0]) * K) + 2, round(-(y1 - p0[1]) * K) - 14))
        if karte_:
            sps_master[karte_] = tb
            sps_master_label[tb.ref] = label_b
            stat["sps_karte_master"] += 1
            stat["sps_karte_kanaele"] += len(sps_kanaele_von[karte_])
        for k_, nm in zuord.items():
            pins[k_] = (tb, nm)
        kasten_teil[bfid] = tb
        teile[bfid] = tb
        kasten_gruppen[pid].add(g)
        extra[pid][box_rect[bfid][5]] = None
        stat["blackbox"] += 1

    # PLC channel without its own box (channel macro of the module: PLC connections, function definition 300,
    # together with channel box, header and property texts in ONE macro group, e.g. "-A6 DQ 16x24 VDC" with
    # address, symbolic address, terminal, channel) -> ONE QET part. An I/O field is one part, not a connection
    # point with loose texts and shapes (see help plcgui_k_arbeitsweise: channel = macro of the module).
    sps_kanal = set()
    verknuepfte_karten = set()
    kanal_werte = collections.defaultdict(lambda: ([], []))   # (card, channel, field) -> (cards, channel values)
    kanal_seite = []                                   # (card DT, channel, values of this page, part)
    sps_unverknuepft = []                              # (DT, address, connections, page, reason)
    sps_abweichend = []                                # (DT, address, {info: (page, card)})
    kanal_gruppen = collections.defaultdict(list)
    for fid, e in F.items():
        pr = e["props"]
        if e["cls"] != 17 or not pr or fid in im_kasten or fid in kasten_teil or E.wert(pr, 0xefc5) != 300:
            continue
        pid, ref = fn_seite.get(fid), E.wert(pr, 0xebf1)
        if pid in blatt and ref and ref[0] == 26 and ref[1] not in kasten_gruppen[pid] and im_blatt(_pos(pr)):
            kanal_gruppen[(pid, ref[1])].append(fid)
    def sps_info(key, f_):
        """Property text of a PLC channel -> element information of the QET PLC slave (linking with the card
        overwrites it with the data of the selected channel; Element::setElementInformations, LinkElementCommand).
        Address: 20400, without a PLC address the connection description (20039/20029, "DO5.7"); terminal: 20028
        or 20038 (connection designations, one connection); DT: 20010 or 20211."""
        eig, idx = key
        if eig == 20400:
            return "plc_address"
        if eig in (20039, 20029) and not sps_adresse_eigen(f_) and sps_adresse(f_) and \
                sps_adresse(f_) == sps_beschreibung(f_):
            return "plc_address"
        if eig in (20201, 20403, 20404):
            return "plc_comment"
        if eig in (20031, 20011):
            return "plc_function"
        if eig == 20028 and 1 <= idx <= 4:
            return f"plc_t{idx}"
        if eig == 20038 and len([n for n in roh_von(f_) if n]) == 1:
            return "plc_t1"
        if eig in (20010, 20211):
            return "label"
        return None

    for (pid, g), mitglieder in kanal_gruppen.items():
        mitglieder.sort(key=lambda f: (_pos(F[f]["props"])[0], -_pos(F[f]["props"])[1]))
        # channel of the slave: the first PLC connection with an address (otherwise the first); only its texts become
        # element information, the others (e.g. supply connection "6A") stay fixed texts
        haupt_k = next((m for m in mitglieder if sps_adresse(m)), mitglieder[0])
        infos_k, label_k = {}, ""
        p0 = _pos(F[mitglieder[0]]["props"])
        rel = (-p0[0], -p0[1])
        formen = [_verschoben(f, rel) for f in gr.seitenformen(pid, nur=g)]
        for i_, n_, v_, lage_ in gr.seitensymbole(pid, nur=g):
            vv = gr.variante(i_, n_, v_)
            if vv:
                formen += [_verschoben(f, (lage_[0] + rel[0], lage_[1] + rel[1])) for f in gr.formen(vv[0], vv[2])]
        anschl, namen_, zuord = [], [], {}
        for m in mitglieder:
            em = F[m]
            pm = _pos(em["props"])
            d = (pm[0] + rel[0], pm[1] + rel[1])
            vm = gr.variante(E.wert(em["props"], 0xef4d), E.wert(em["props"], 0xef4e), E.wert(em["props"], 0xef4f))
            pts = [(0.0, 0.0, 4)]
            if vm:
                formen += [_verschoben(f, d) for f in gr.formen(vm[0], vm[2])]
                pts = gr.anschluesse(vm[0], vm[2]) or pts
            rm = roh_von(m)
            for i, (ax, ay, r_) in enumerate(pts):
                if i >= max(1, len(rm)):
                    break
                nm = rm[i] if i < len(rm) and rm[i] else str(i + 1)
                while nm in namen_:
                    nm += "'"
                anschl.append((d[0] + ax, d[1] + ay, r_))
                namen_.append(nm)
                zuord[(m, i)] = nm
            if len(pts) == 1:
                for i in range(1, len(rm)):
                    zuord[(m, i)] = zuord[(m, 0)]
            # property texts of the channel (DT, address, symbolic address, function text, terminal, channel ...)
            werte_m = {}
            for k_, i_, w_ in (E.wert(em["props"], 0xea6b) or []):
                werte_m.setdefault(k_, w_)
            r_m = funk.get(m, {})
            klemme_m = bool(r_m.get("20030 Klemmen-/Anschlussbezeichnung")) or 20030 in werte_m
            lagen_m = _lagen(gr.textlagen(vm[0], vm[2], em["props"]) if vm else {}, G.textlagen(em["props"]))
            gesammelt = []
            _texte(m, em, pm, blatt[pid], lagen_m, gr.anschluesse(vm[0], vm[2]) if vm else [], rm,
                   [n for n in rm if n], klemme_m, True, werte_m, r_m.get("bmk", ""), _wert(em["props"], 60402),
                   sammel=gesammelt)
            for t_ in gesammelt:
                info_ = sps_info(t_[6], m) if len(t_) > 6 else None
                einzeilig_ = "\n" not in t_[2]
                if info_ and (m == haupt_k or info_ == "label") and einzeilig_ and \
                        info_ not in infos_k and not (info_ == "label" and label_k):
                    if info_ == "label":
                        label_k = t_[2]
                    else:
                        infos_k[info_] = t_[2]
                    t_ = ("D",) + tuple(t_[1:6]) + (info_, t_[7] if len(t_) > 7 else {})
                    stat["sps_kanal_info_text"] += 1
                elif info_ and m == haupt_k:
                    stat["sps_kanal_info_fest"] += 1           # multi-line or duplicate: stays a fixed text
                formen.append(_verschoben(t_, rel))
            sps_kanal.add(m)
        bmk_k = funk.get(mitglieder[0], {}).get("bmk", "")
        infos_def = dict(infos_k)
        if label_k:
            infos_def["label"] = label_k
        # PLC slave (kindInformation type plc): selection properties > PLC selects card and channel
        xml = G.mit_rolle(G.element_xml(f"EPLAN PLC channel {bmk_k} {'/'.join(namen_)} ({pid}-{g})", formen, anschl,
                                        f"PLC channel (I/O field with address and texts) from an EPLAN project import, "
                                        f"{bmk_k}", namen=namen_, infos=infos_def), ("slave", "NO", "plc"))
        sig = hashlib.md5(xml.encode("utf-8")).hexdigest()[:8]
        rel_p = f"{SYMBOLE}/SPS-Kanal/{re.sub(r'[^A-Za-z0-9_+-]', '_', bmk_k)[:40]}_{sig}.elmt"
        ziel_k = os.path.join(S.COMPANY, *rel_p.split("/"))
        os.makedirs(os.path.dirname(ziel_k), exist_ok=True)
        if not os.path.exists(ziel_k):
            open(ziel_k, "w", encoding="utf-8").write(xml)
        tk = blatt[pid].setze(S.U + rel_p, *_px(p0), label=label_k, infos={"function_bmk": bmk_k, **infos_k})
        for k_, nm in zuord.items():
            pins[k_] = (tk, nm)
        for m in mitglieder:
            teile[m] = tk
        kasten_gruppen[pid].add(g)
        stat["sps_kanal"] += 1
        # link with the card of the same DT, to the channel with the same address (group_index = channel index)
        bmk_h = funk.get(haupt_k, {}).get("bmk", "")
        mt_ = sps_master.get(bmk_h)
        adr_ = sps_adresse(haupt_k)
        idx_ = next((i_ for i_, k_ in enumerate(sps_kanaele_von.get(bmk_h, [])) if k_["address"] == adr_), None) \
            if adr_ else None
        if mt_ is None or idx_ is None:
            stat["sps_kanal_ohne_karte"] += 1
            grund_ = ("keine Adresse" if not adr_ else "Karte ohne Black Box im Projekt" if bmk_h not in
                      sps_kanaele_von else "keine Black Box als Karte gesetzt" if mt_ is None else "Adresse fehlt in Karte")
            sps_unverknuepft.append((bmk_h, adr_, "/".join(namen_), alle_seiten.get(pid, ("", "", ""))[2], grund_))
            continue
        tk.blatt.plan.sps_links.append((tk.blatt.folio, tk, mt_.blatt.folio, mt_, idx_))
        stat["sps_kanal_verknuepft"] += 1
        for info_, feld_ in (("plc_comment", "comment"), ("plc_function", "function")):
            if infos_k.get(info_):
                kanal_werte[(mt_.ref, idx_, feld_)][1].append(infos_k[info_])
                kanal_werte[(mt_.ref, idx_, feld_)][0].append((mt_, bmk_h))
        # address, symbolic address, function text and terminal come ONLY from the card's row after linking, so that
        # a channel change shows the texts of the new channel; the values of this page are not put back (the report
        # counts differences). Designation as user text (otherwise QET draws its own cross-reference and the card's
        # designation at the slave, DynamicElementTextItem::updateXref/labelSource)
        kanal_seite.append((bmk_h, idx_, dict(infos_k), tk))
        _label_als_text(tk)
        verknuepfte_karten.add(mt_.ref)

    # channel table of the card: symbolic address/function text as the channel shows them in the schematic (e.g.
    # "+CA-T440:XCOMMAND:15" instead of the device alone); if several channels show different things on this row,
    # the first wins (report: differences). QET copies the changed row into the linked channels
    # (Element::setElementData)
    vorne_ = []
    for (ref_, idx_, feld_), (karten_, werte_) in kanal_werte.items():
        mt_, bmk_h = karten_[0]
        io_ = sps_kanaele_von[bmk_h][idx_]
        if werte_[0] != io_[feld_]:
            io_[feld_] = werte_[0]
            vorne_.append({"op": "set_plc_io", "folio": mt_.blatt.folio, "element": mt_.ref, "index": idx_,
                           "property": feld_, "value": io_[feld_]})
            stat["sps_karte_kanal_angeglichen"] += 1
    if vorne_:
        plan_ = next(iter(blatt.values())).plan
        plan_.lagen[0:0] = vorne_
    # channels whose page shows something other than the card's row (after linking the card wins)
    for bmk_h, idx_, seite_w, tk_ in kanal_seite:
        io_ = sps_kanaele_von[bmk_h][idx_]
        karte_w = {"plc_address": io_["address"], "plc_comment": io_["comment"], "plc_function": io_["function"],
                   "plc_t1": io_["terminals"][0] if io_["terminals"] else ""}
        abw_ = [k_ for k_, w_ in seite_w.items() if k_ in karte_w and w_ != karte_w[k_]]
        if abw_:
            stat["sps_kanal_seite_abweichend"] += 1
            for k_ in abw_:
                stat["sps_kanal_seite_abweichend_" + k_] += 1
            sps_abweichend.append((bmk_h, io_["address"], {k_: (seite_w[k_], karte_w[k_]) for k_ in abw_}))
    with open(os.path.join(arbeit, "sps_bericht.txt"), "w", encoding="utf-8") as f_:
        f_.write("SPS-Karten (Master): " + ", ".join(f"{b_} {len(k_)} Kanäle" for b_, k_ in sps_kanaele_von.items()
                                                    if b_ in sps_master) + "\n")
        f_.write(f"SPS-Kanäle {stat['sps_kanal']}, verknüpft {stat['sps_kanal_verknuepft']}, "
                 f"nicht verknüpft {len(sps_unverknuepft)}\n\nNicht verknüpft (BMK, Adresse, Anschlüsse, Seite, Grund):\n")
        for z_ in sps_unverknuepft:
            f_.write("  " + " | ".join(map(str, z_)) + "\n")
        f_.write("\nSeite zeigt anderes als die Kartenzeile (nach dem Verknüpfen gilt die Karte):\n")
        for z_ in sps_abweichend:
            f_.write("  " + " | ".join(map(str, z_)) + "\n")

    # designation of the PLC cards: if the DT was already a text in the box, clear the designation field (user
    # text); linked cards show it as user text (no QET cross-reference at the designation)
    for t_ in sps_master.values():
        if not sps_master_label.get(t_.ref):
            for prop_, wert_ in (("source", "text"), ("text", "")):
                t_.blatt.plan.lagen.append({"op": "set_element_text", "folio": t_.blatt.folio, "element": t_.ref,
                                            "index": S.symbol(t_.pfad).label_index, "property": prop_,
                                            "value": wert_})
        elif t_.ref in verknuepfte_karten:
            _label_als_text(t_)

    # split devices: main function (without eb16) or black box = master, contacts as auxiliary functions
    # (eb16 = 0, function definition 201 NO contact / 202 NC contact / 203-204 changeover) = slaves of the same DT
    rolle_von, master_von = {}, {}
    gruppen_bmk = collections.defaultdict(list)
    for fid, e in F.items():
        pr = e["props"]
        if e["cls"] != 17 or not pr or fid in im_kasten or fn_seite.get(fid) not in blatt:
            continue
        if E.wert(pr, 0xefc5) in (100, 101, 300, 301, 400, 401, 8, 1302, 15):
            continue
        gruppen_bmk[funk.get(fid, {}).get("bmk", "")].append(fid)
    sps_teile = {id(t_) for t_ in sps_master.values()}
    box_bmk = {funk.get(bf, {}).get("bmk", ""): bf for bf in kasten_teil if id(kasten_teil[bf]) not in sps_teile}
    for bmk_, fs in gruppen_bmk.items():
        if not bmk_:
            continue
        kont = [f for f in fs if E.wert(F[f]["props"], 0xeb16) is not None
                and E.wert(F[f]["props"], 0xefc5) in (201, 202, 203, 204)]
        haupt_ = [f for f in fs if E.wert(F[f]["props"], 0xeb16) is None and f not in kont]
        if not kont or not (haupt_ or bmk_ in box_bmk):
            continue
        if bmk_ in box_bmk:
            master_von[bmk_] = box_bmk[bmk_]
        else:
            m_ = haupt_[0]
            pm_ = F[m_]["props"]
            vm_ = gr.variante(E.wert(pm_, 0xef4d), E.wert(pm_, 0xef4e), E.wert(pm_, 0xef4f))
            sn = gr.symbolname(vm_[0], vm_[1]) if vm_ else ""
            fdm = E.wert(pm_, 0xefc5) or 0
            art_ = "coil" if fdm == 200 or sn.startswith("K") else ("protection" if fdm // 100 == 5 else "commutator")
            rolle_von[m_] = ("master", art_)
            master_von[bmk_] = m_
        for k_ in kont:
            pk = F[k_]["props"]
            vk = gr.variante(E.wert(pk, 0xef4d), E.wert(pk, 0xef4e), E.wert(pk, 0xef4f))
            sn = gr.symbolname(vk[0], vk[1]) if vk else ""
            zust = {201: "NO", 202: "NC"}.get(E.wert(pk, 0xefc5), "SW")
            rolle_von[k_] = ("slave", zust, "power" if sn[:2] in ("SL", "OL") else "simple")
    bmk_im_kasten = set()
    # top left first, so that the DT of a device in a box is at the first function
    _nf, _if = max(1, len(F)), 0
    for fid, e in sorted(F.items(), key=lambda fe: ((_pos(fe[1]["props"]) or (0, 0))[0] if fe[1]["props"] else 0,
                                                    -((_pos(fe[1]["props"]) or (0, 0))[1] if fe[1]["props"] else 0))):
        _if += 1
        if _if % 250 == 0:
            _fortschritt(60 + 20 * _if // _nf, f"placing {_if} {_nf}")
        seite = _wert(e["props"], 60402)
        p = _pos(e["props"])
        if not seite or seite[1] not in blatt or not im_blatt(p) or fid in kasten_teil or fid in sps_kanal:
            continue                                   # boxes/PLC channels are already placed as one part
        if (panel_rolle(fid, e["props"]) or {}).get("role") in ("surface", "enclosure"):
            continue                                   # mounting surface/housing are shapes of the panel model
        b = blatt[seite[1]]
        r = funk.get(fid, {})
        bmk = r.get("bmk", "")
        roh = [n.strip() for n in (r.get("anschluesse") or "").split("|")]
        namen = [n for n in roh if n]
        x, y = _px(p)
        werte = {}
        for k, i, w in (E.wert(e["props"], 0xea6b) or []):
            werte.setdefault(k, w)
        # terminals/plug pins show the terminal number, the DT is at the strip/plug definition;
        # cores show colour/number, the cable DT is at the cable definition
        klemme = bool(r.get("20030 Klemmen-/Anschlussbezeichnung")) or 20030 in werte
        # PLC connections (function definition 300) carry no DT, it is at the PLC box
        spsan = E.wert(e["props"], 0xefc5) == 300
        # visible DT only if EPLAN stored it (60145/60144): without a visible DT the function takes the DT from the
        # left or from the box and shows none (help devicetaggui_k_bmkuebernahme); archive data of test projects:
        # 0 of 131 DT placements without 60145 appear in EPLAN's output (neighbouring poles, slaves)
        kurz = "" if klemme or spsan or e["cls"] == 59 else sichtbar_gespeichert(bmk, seite[1], p, fid)
        art = artikel.get(fid, [])
        infos = {"function_bmk": bmk}
        if art:
            a = art[0]
            infos.update({"manufacturer": BIB.HERSTELLER.get(a.get("Hersteller (22007)", ""),
                                                             a.get("Hersteller (22007)", "")),
                          "manufacturer_reference": a.get("Bestellnummer (22003)", ""),
                          "designation": a.get("Bezeichnung 1 (22004)", "")})
        if E.wert(e["props"], 0xefc5) == 8:
            # article placement in the panel layout: outline eb1e/eb1f (model dimension, insertion point = top left
            # corner), depth 22014 of the article, rotation angle 20451 -> information of the fork panel model
            a8, b8 = E.wert(e["props"], 0xeb1e), E.wert(e["props"], 0xeb1f)
            if (isinstance(a8, list) and isinstance(b8, list) and len(a8) == 2 and len(b8) == 2
                    and all(isinstance(v_, (int, float)) and abs(v_) < 1e5 for v_ in a8 + b8)):
                if abs(b8[0] - a8[0]) > 0.1 and abs(b8[1] - a8[1]) > 0.1:
                    infos["width_mm"] = f"{abs(b8[0] - a8[0]):.6g}"
                    infos["height_mm"] = f"{abs(b8[1] - a8[1]):.6g}"
            nr8, a8k = artikel_von(e["props"])
            if a8k.get(22014) and str(a8k.get(22014)) not in ("0", "0.0"):
                infos["depth_mm"] = str(a8k[22014]).replace(",", ".")
            if nr8 and "manufacturer_reference" not in infos:
                infos["manufacturer_reference"] = a8k.get(22003) or nr8
        v = gr.variante(E.wert(e["props"], 0xef4d), E.wert(e["props"], 0xef4e), E.wert(e["props"], 0xef4f))
        var = E.wert(e["props"], 0xef4f) or 0
        if fid in im_kasten:                                     # is inside the black box part
            if True:
                an_k = gr.anschluesse(v[0], v[2]) if v else []
                lagen_k = _lagen(gr.textlagen(v[0], v[2], e["props"]) if v else {}, G.textlagen(e["props"]))
                if fid not in texte_im_bauteil:
                    _texte(fid, e, p, b, lagen_k, an_k, roh, namen, klemme, spsan, werte, bmk, seite)
                lx = lagen_k.get((20010, 0))
                schon_k = (im_kasten[fid], kurz)
                if kurz and lx and fid not in box_rect and schon_k not in bmk_im_kasten:
                    bmk_im_kasten.add(schon_k)
                    G.KONTEXT = {"art": "bmk_kasten", "folio": b.folio, "fid": fid}
                    texte_je_blatt[b.folio].append(G.text_auf_blatt(kurz, (p[0] + lx[0], p[1] + lx[1]), lx[2], 0.0,
                                                                     lx[4]))
            stat["im_kasten"] += 1
            continue
        sym = _symbolpfad(gr, *v[:3], var, cache, rolle_von.get(fid)) if v else None
        if sym:
            pfad, an = sym
            lagen = _lagen(gr.textlagen(v[0], v[2], e["props"]), G.textlagen(e["props"]))
            lx = lagen.get((20010, 0))
            label_xy = label_pt = None
            # property texts first: gives the position of the DT after docking (a docked DT is not at the stored
            # position, ec57 bit 2)
            bl_ = _texte(fid, e, p, b, lagen, an, roh, namen, klemme, spsan, werte, bmk, seite)
            if lx:
                ausr_l = (lagen[lx[6]][4] or lx[4]) if lx[6] in lagen else lx[4]   # docked: alignment of the reference
                lx = (*(bl_ or lx[:2]), lx[2], lx[3], ausr_l, *lx[5:])
                # designation = QGraphicsTextItem: position = top left corner incl. 4 px margin; rotated (ee22) about
                # this corner like free texts (text_auf_blatt)
                label_pt, px_, dx, dy = G._text_box(kurz or "X", lx[2], lx[4])
                # multi-line DT ("+S1" / "-Q1"): the block is aligned as a whole, the first line moves up by the
                # lines below it (middle row: half of them, bottom row: all)
                n_l = (kurz or "X").count("\n")
                dy -= n_l * G.ZELLE * lx[2] * G.K * (0.0, 0.5, 1.0)[min(2, max(0, ((lx[4] or 7) - 1) // 3))]
                ox_, oy_ = dx - G.QET_RAND, dy - G.QET_RAND - px_
                c_, s_ = math.cos(-(lx[3] or 0.0)), math.sin(-(lx[3] or 0.0))
                label_xy = (round(lx[0] * G.K + ox_ * c_ - oy_ * s_, 2),
                            round(-lx[1] * G.K + ox_ * s_ + oy_ * c_, 2))
            # DT only if EPLAN placed it (20010 in the text positions); article placements in the panel layout
            # carry e.g. only the item number (20450)
            if lx and kurz and G.PROTOKOLL is not None:
                G.PROTOKOLL.append({"art": "bmk", "folio": b.folio, "fid": fid, "t": kurz, "x": p[0] + lx[0],
                                    "y": p[1] + lx[1], "h": lx[2], "ang": lx[3], "ausr": lx[4],
                                    "var": E.wert(e["props"], 0xef4f), "cls": e["cls"]})
            t = b.setze(pfad, x, y, label=kurz if lx else "", infos=infos,
                        label_xy=label_xy or (-6 * len(kurz) - 14, -18), label_pt=label_pt)
            if lx and kurz and lx[3]:
                b.plan.lagen.append({"op": "set_element_text", "folio": b.folio, "element": t.ref,
                                     "index": S.symbol(pfad).label_index, "property": "rotation",
                                     "value": G._f(-math.degrees(lx[3]) % 360)})
            teile[fid] = t
            nm_ = [str(i + 1) for i in range(len(an))]
            for i in range(max(1, len(roh))):
                if i < len(an):
                    pins[(fid, i)] = (t, nm_[i])
                elif len(an) == 1:
                    pins[(fid, i)] = (t, nm_[0])              # all connections at the same point (core, shield ...)
            stat["eplan_symbol"] += 1
            stat["symbol"] += 1
            continue
        stat["punkte"] += 1
        eigene_f = G.textlagen(e["props"])
        if eigene_f:
            # without a symbol but with placed properties (e.g. PLC overview: address, channel, cross-reference,
            # target, function text): texts at the EPLAN position, connection as a point without label
            _texte(fid, e, p, b, eigene_f, [], roh, namen, klemme, spsan, werte, bmk, seite)
            t = b.setze(PUNKT, x, y, anker=0, label="", infos=infos)
            for i in range(max(1, len(roh))):
                pins[(fid, i)] = (t, 0)
            continue
        if kurz:
            b.text(kurz, x + 4, y - 26, "daten")
        for i, n in enumerate(namen or [""]):
            t = b.setze(PUNKT, x + 20 * i, y, anker=0, label=n, infos=infos if i == 0 else {"function_bmk": bmk})
            pins[(fid, i)] = (t, 0)

    # link master/slave (QET writes cross-references and contact images itself)
    for bmk_, mf in master_von.items():
        mt = teile.get(mf)
        if not mt or S.symbol(mt.pfad).link_type != "master":
            continue
        sl = [teile[k_] for k_ in gruppen_bmk[bmk_] if rolle_von.get(k_, ("",))[0] == "slave" and k_ in teile
              and S.symbol(teile[k_].pfad).link_type == "slave"]
        if sl:
            mt.blatt.verbinde(mt, *sl)
            stat["verknuepft"] += len(sl)
            # QET attaches its own cross-references to master and slaves (CrossRefItem or slave xref at the info
            # text "label", DynamicElementTextItem::updateXref); EPLAN cross-references come as property texts
            # 20300/20301 or contact images. Designation therefore as user text (link stays, QET draws no xref).
            if not os.environ.get("EPLAN_QET_XREF"):
                for t_ in [mt, *sl]:
                    _label_als_text(t_)
                    stat["qet_xref_aus"] += 1

    # EPLAN contact image as page graphics (switch off QET's own contact image of these masters)
    _kontaktspiegel(P, F, funk, gr, einst, blatt, fn_seite, massstab, teile, extra, querverweis, uebersicht, PG,
                    stat)

    # form per page: 11016 of the page, otherwise the project setting for the form
    normblaetter, nb_fehlt = {}, collections.Counter()
    folge = [s[0] for s in seiten]
    name_von = {s[0]: s[3] for s in seiten}

    def nb_wert(pid, eig, idx, quelle, lage, nb):
        kv_s = _kv(PG[pid]["props"], 60011) if pid in PG else {}
        st = _struktur(_kv(PG[pid]["props"], 60049)) if pid in PG else {}
        if quelle == 53 and eig == 19005:                       # column number from the position in the column bar
            x0, br = nb["spalten"]
            x, i = x0, 0
            while i < len(br) - 1 and lage[0] > x + br[i]:
                x += br[i]
                i += 1
            start = int(nb["kv"].get(12025) or 0)              # without a value 0 (EPLAN shows 0-9)
            return str(start + i).zfill(int(nb["kv"].get(12029) or 1))
        if quelle == 4:
            k = folge.index(pid) if pid in folge else -1
            if eig == 11000:
                return name_von.get(pid, "")                    # page name without structure identifier (help)
            if eig in (11040, 11041):
                j = k + (1 if eig == 11040 else -1)
                if not (0 <= j < len(folge) and k >= 0):
                    return ""
                # structure of the neighbouring sheet only if it differs (as for the DT; e.g. "=DA/28.1" on =DB)
                s_n = _struktur(_kv(PG[folge[j]]["props"], 60049)) if folge[j] in PG else {}
                vor = "".join(z + s_n[k_] for z, k_ in (("=", "1100"), ("+", "1200"))
                              if s_n.get(k_) and s_n.get(k_) != st.get(k_))
                return (vor + "/" if vor else "") + name_von.get(folge[j], "")
            if eig == 1140:
                return "=" + st["1100"] if st.get("1100") else ""
            if eig == 1240:
                return "+" + st["1200"] if st.get("1200") else ""
            if eig in (11021, 11024):
                return _datum(kv_s.get(str(eig)))
            return _de(kv_s.get(str(eig), ""))
        if quelle == 14:
            if eig in (10021, 10023, 10027, 10058):             # 10027 current date: value stored in the project
                return _datum(pinfo.get(str(eig)))
            if eig == 10000 and not pinfo.get("10000") and pinfo.get("10009"):
                # project name: not stored in an older archive's ProjectInfo.xml; it is the name of the project
                # file without its extension (10009 "project name (complete)" = path of the .elk; help: a project
                # is created with a name without extension)
                return os.path.splitext(re.split(r"[\\/]", pinfo["10009"])[-1])[0]
            return _de(pinfo.get(str(eig), ""))
        if quelle == 21:                                       # property of the form itself (18041 additional field)
            return _de(nb["kv_i"].get((eig, idx)) or "")
        nb_fehlt[(quelle, eig)] += 1
        return ""

    _fortschritt(82, "graphics")
    G.PROTOKOLL = []                       # every text put on a sheet, for the wire numbers typed beside the wires
    # free page graphics, symbols without a function (angles, branches ...) and connection definition points
    for pid, b in blatt.items():
        nbn = _kv(PG[pid]["props"], 60011).get("11016") or einst.get("TrDMProject.Frame", "")
        if nbn not in normblaetter:
            normblaetter[nbn] = gr.normblatt(nbn)
        nb = normblaetter[nbn]
        if nb:
            fn = list(nb["formen"])
            for eig, idx, quelle, lage, h, ang, ausr in nb["platzhalter"]:
                w = nb_wert(pid, eig, idx, quelle, lage, nb)
                if w:
                    fn.append(("T", lage, _im_blatt(w, lage, h, ang, ausr), h, ang, ausr))
            G.KONTEXT = {"art": "normblatt", "folio": b.folio}
            sh, inp = G.blatt_xml(fn)
            formen_je_blatt[b.folio] += sh
            texte_je_blatt[b.folio] += inp
            for x0, y0, x1, y1, datei in nb["bilder"]:
                bild = G.bild_xml(datei, x0, y0, x1, y1)
                if bild:
                    bilder_je_blatt[b.folio].append(bild)
        else:
            nb_fehlt[("Normblatt", nbn)] += 1
        ohne = kasten_gruppen.get(pid, set())
        formen = gr.seitenformen(pid, ohne=ohne) + [f for f in extra.get(pid, []) if f]
        formen += gr.masse(pid)                                     # dimensions (panel layout)
        s_ = massstab.get(pid, 1.0)
        if s_ != 1.0:
            formen = [G.skaliert(f, s_) for f in formen]
        formen += gr.platzhaltertexte(pid)                          # report contents, cover sheet
        if formular.get(pid):
            formen += gr.formulargrafik(formular[pid])              # table lines of the report page
            for x0, y0, x1, y1, datei in gr.formularbilder(formular[pid]):   # logo of the cover sheet ...
                bild = G.bild_xml(datei, x0, y0, x1, y1)
                if bild:
                    bilder_je_blatt[b.folio].append(bild)
            fp_ = gr.formularplatzhalter(formular[pid])             # header: form name, editor, date ...
            for eig, idx, quelle, lage, h, ang, ausr in (fp_[2] if fp_ else []):
                if quelle == 51:                                    # property of the form itself
                    if eig == 18000:                                # FORMBASE_NAME = name in the project (ede6)
                        w = fp_[0] or ""
                    elif eig in (14021, 14023):                     # creation/modification date (timestamp)
                        w = _datum(fp_[1].get(eig))
                    else:
                        w = _de(fp_[1].get(eig) or "")
                else:
                    w = nb_wert(pid, eig, idx, quelle, lage, nb)
                if w:
                    formen.append(("T", lage, w, h, ang, ausr))
        for idx, nr, var, lage in gr.seitensymbole(pid, ohne=ohne):
            v = gr.variante(idx, nr, var)
            if v and not nur_verbindungsstuecke(gr.formen(v[0], v[2])):
                formen += [_verschoben(f, (lage[0] / s_, lage[1] / s_)) for f in gr.formen(v[0], v[2])]
        G.KONTEXT = {"art": "seite", "folio": b.folio, "sk": s_}
        sh, inp = G.blatt_xml(formen)
        formen_je_blatt[b.folio] += sh
        texte_je_blatt[b.folio] += inp
        for x0, y0, x1, y1, datei in gr.seitenbilder(pid):
            bild = G.bild_xml(datei, x0 / s_, y0 / s_, x1 / s_, y1 / s_)
            if bild:
                bilder_je_blatt[b.folio].append(bild)
    for oid, (cls, p) in gr.seite.items():
        if cls != 130 or not p:
            continue
        seite = E.wert(p, 0xebf2)
        lage = None
        for o in E.objekte(p, 0xef11):
            lage = E.wert(o, 0xed5a) or lage
        if seite and seite[1] in blatt and lage and im_blatt(lage):
            t = blatt[seite[1]].setze(PUNKT, *_px(lage), anker=0, label="")
            for i in range(4):
                pins[(_objekt("Instance-Objekt", oid), i)] = (t, 0)

    _fortschritt(86, "interruptions")
    # interruption points: name = 20012+20013+20014 (e.g. "5L4+"); those of the same name in pairs in page order
    # (1<->2, 3<->4 ...); text as in EPLAN "name / cross-reference" (right-aligned: "cross-reference / name") at the
    # position of 20010
    def ip_name(pr):
        t_ = {str(k_): w_ for k_, i_, w_ in (E.wert(pr, 0xeaf0) or [])}
        # with the subordinate part (20015): "L11.A" and "L11" are two different interruption points
        def name(q, teile):
            grund = "".join(q.get(k_, "") for k_ in teile)
            return grund + ("." + q["20015"] if q.get("20015") else "")
        return name(t_, ("20012", "20013", "20014")) or name(_kv(pr, 60144), ("20013", "20014")) or "?"

    def ip_anzeige(pr):
        fmt_, kv_ = E.wert(pr, 60145), E.wert(pr, 60144)
        if not (isinstance(fmt_, str) and isinstance(kv_, list) and all(isinstance(t, tuple) for t in kv_)):
            return ""
        # the whole format with its lines: EPLAN stores the structure part (1100/1101) in 60144 only if it differs
        # from the page and shows it at the arrow, e.g. "[1100]<1100>[1101]<1101>\n[20012]<20013><20014>" ->
        # "=S1.1" above "-L0:1B", single-line "=S1.0-L3" (archive data of a test project)
        werte_ = {k: v for k, i, v in kv_ if i == 0}
        zeilen_ = [bmk_aus_format(z, werte_) or "" for z in fmt_.splitlines()]
        return "\n".join(z for z in zeilen_ if z)

    # page order of the page navigator (structure first, then page number): "=S1.1/2" comes before "=S1.7/1"
    # (archive data of a test project: the cross-reference of "=S1.1-L0:1B" on =S1.1/2 is "=.7/1.0")
    navigator_ = {pid: i for i, (pid, *_r) in enumerate(seiten)}

    def seitenfolge(pid_):
        a_, o_, nr_ = alle_seiten.get(pid_, ("", "", ""))
        return (navigator_.get(pid_, len(navigator_)), int(nr_) if nr_.isdigit() else 10 ** 6, a_, o_)
    ip_alle = []
    for oid, e in IP.items():
        sei_, p_ = _wert(e["props"], 60402), _pos(e["props"])
        if sei_ and p_:
            ip_alle.append((oid, sei_[1], p_, ip_name(e["props"])))
    ip_kette = collections.defaultdict(list)
    for t_ in sorted(ip_alle, key=lambda t: (seitenfolge(t[1]), t[2][0], -t[2][1])):
        ip_kette[t_[3]].append(t_)
    ip_partner = {}
    for kette in ip_kette.values():
        for i in range(0, len(kette) - 1, 2):
            ip_partner[kette[i][0]], ip_partner[kette[i + 1][0]] = kette[i + 1], kette[i]

    def ort_verweis(pid_, x_, von_):
        anl, ort, nr = alle_seiten.get(pid_, ("", "", ""))
        a0, o0, _ = alle_seiten.get(von_, ("", "", ""))
        t_seite = einst.get("EsCrossReference.Format.SeparatorForPage", "/")
        t_pfad = einst.get("EsCrossReference.Format.SeparatorBetweenPageAndPath", "/")
        return f"{strukturteil('=', anl, a0)}{strukturteil('+', ort, o0)}{t_seite}{nr}{t_pfad}{pfad_spalte(pid_, x_)}"
    # Arrow direction as EPLAN draws it: variant 0/1/2/3 (4..7 mirrored) = points right/up/left/down. Away from its
    # wire = outgoing, towards it = incoming. Without a wire: the first of a pair in page order is the outgoing one.
    # QElectroTech links only an outgoing arrow with an incoming one: the second of a pair takes the other kind.
    def ip_draht(oid_, pr_):
        """Side (1 up, 2 right, 4 down, 8 left) on which the wire of the interruption point is; None without a wire."""
        v_ = gr.variante(E.wert(pr_, 0xef4d), E.wert(pr_, 0xef4e), E.wert(pr_, 0xef4f))
        pt_ = gr.anschluesse(v_[0], v_[2]) if v_ else []
        return next((q[2] for i_, q in enumerate(pt_) if nachbarn.get((_objekt("IPoint", oid_), i_))), None)

    def ip_kopf(pr_):
        return (2, 1, 8, 4)[(E.wert(pr_, 0xef4f) or 0) % 4]
    ip_gehend = {}
    for kette in ip_kette.values():
        for i, t_ in enumerate(kette):
            pr_ = IP[t_[0]]["props"]
            draht_ = ip_draht(t_[0], pr_)
            g_ = i % 2 == 0 if draht_ not in (1, 2, 4, 8) else ip_kopf(pr_) != draht_
            ip_gehend[t_[0]] = g_ if i % 2 == 0 else not ip_gehend[kette[i - 1][0]]
    for oid, e in IP.items():
        seite, p = _wert(e["props"], 60402), _pos(e["props"])
        if not seite or seite[1] not in blatt or not im_blatt(p):
            continue
        b = blatt[seite[1]]
        n = ip_name(e["props"])
        x, y = _px(p)
        gehend = ip_gehend.get(oid, True)
        var_ip = (E.wert(e["props"], 0xef4f) or 0) % 4         # 0 right, 1 top, 2 left, 3 bottom
        # with a wire the arrow lies along it (also where the pair forces the kind)
        draht = ip_draht(oid, e["props"])
        kopf = ip_kopf(e["props"]) if draht not in (1, 2, 4, 8) else (
            {1: 4, 4: 1, 2: 8, 8: 2}[draht] if gehend else draht)
        var_ip = {2: 0, 1: 1, 8: 2, 4: 3}[kopf]
        senkrecht = var_ip in (1, 3)
        pfeil = (S.GEHEND_S if gehend else S.KOMMEND_S) if senkrecht else (S.GEHEND if gehend else S.KOMMEND)
        t = b.setze(pfeil, x, y, anker=0, drehung=180 if var_ip in (1, 2) else 0)
        (plan.quellen if gehend else plan.ziele).append((b.folio, n, t))
        vip = gr.variante(E.wert(e["props"], 0xef4d), E.wert(e["props"], 0xef4e), E.wert(e["props"], 0xef4f))
        lg_ip = _lagen(gr.textlagen(vip[0], vip[2], e["props"]) if vip else {}, G.textlagen(e["props"]))
        l0 = lg_ip.get((20010, 0))
        gestapelt = False
        if l0:
            # text on the open side of the arrow (away from the connected line), readable; spacing as in the
            # symbol. Line upwards -> text below, ends at the arrow (right-aligned in the rotated text) etc.
            d_ = max(abs(l0[0]), abs(l0[1]), 4.8)          # clear of the QET arrow (4 mm long)
            pts_ = gr.anschluesse(vip[0], vip[2]) if vip else []
            benutzt = [i_ for i_ in range(len(pts_)) if nachbarn.get((_objekt("IPoint", oid), i_))] or [0]
            richt = pts_[benutzt[0]][2] if pts_ else (4 if var_ip == 3 else 1 if var_ip == 1 else 2 if var_ip == 0 else 8)
            ang_ip = math.pi / 2 if richt in (1, 4) else 0.0
            ox, oy, ausr_ip = {1: (0.0, -d_, 6), 4: (0.0, d_, 4), 2: (-d_, 0.0, 6), 8: (d_, 0.0, 4)}.get(richt, (l0[0], l0[1], l0[4] or 7))
            # own horizontal text position at a vertical arrow (archive: 20010 with angle 0, alignment 11 above or
            # 2 below the arrow): EPLAN keeps it horizontal and puts the cross-reference one line further away from
            # the arrow instead of "name / cross-reference" (PDF of a test project: "=.7/1.0" above "-L0:1B")
            eigen_ = (G.textlagen(e["props"]) or {}).get((20010, 0))
            gestapelt = bool(eigen_) and richt in (1, 4) and abs(eigen_[3]) < 1e-3 and abs(eigen_[1]) > 1e-3
            if gestapelt:
                ox, oy, ang_ip, ausr_ip = eigen_[0], eigen_[1], 0.0, eigen_[4] or 7
        # name as EPLAN shows it: the display format stored at the interruption point (60145 with the values 60144,
        # e.g. "[20012]<20013><20014>" -> "-L0:1A" with the identifier prefix; "<20012><20013><20014>" -> "L1")
        n_anz = ip_anzeige(e["props"]) or n
        txt = n_anz
        if oid in ip_partner:
            pa = ip_partner[oid]
            vw = ort_verweis(pa[1], pa[2][0], seite[1]).lstrip("/")    # at arrows without a leading slash
            kopf_, _, name_ = n_anz.rpartition("\n")          # cross-reference on the name line, below the structure
            if l0 and gestapelt:
                G.KONTEXT = {"art": "ip", "folio": b.folio, "fid": oid}
                schritt_ = math.copysign(l0[2] * G.ZELLE, oy) * (1 + n_anz.count("\n") * (oy < 0))
                texte_je_blatt[b.folio].append(G.text_auf_blatt(vw, (p[0] + ox, p[1] + oy + schritt_), l0[2], 0.0,
                                                                ausr_ip))
            else:
                txt = kopf_ + "\n" * bool(kopf_) + (f"{vw} / {name_}" if l0 and ausr_ip in (3, 6, 9, 12) else f"{name_} / {vw}")
        if l0:
            G.KONTEXT = {"art": "ip", "folio": b.folio, "fid": oid}
            texte_je_blatt[b.folio].append(G.text_auf_blatt(txt, (p[0] + ox, p[1] + oy), l0[2], ang_ip, ausr_ip))
        else:
            b.text(txt, x + 6, y - 18, "daten")
        # symbol BP (SPECIAL 8) has two connection points at the same point, pointing in opposite directions
        # (Variant.eod edbe/edbf + edbd); Connection.eod eb2c/eb2f uses both (index 1 e.g. 127 and 95 times in two
        # test projects) -> both onto the one connection of the QET arrow
        for i_ in range(max(1, len(gr.anschluesse(vip[0], vip[2])) if vip else 1)):
            pins[(_objekt("IPoint", oid), i_)] = (t, 0)
    for oid, e in PO.items():
        seite, p = _wert(e["props"], 60402), _pos(e["props"])
        if not seite or seite[1] not in blatt or not im_blatt(p):
            continue
        b = blatt[seite[1]]
        x, y = _px(p)
        # connection definition point (the same table in older archives): EPLAN shows only its placed properties
        # (cross-section, colour ...), not the potential name
        texte_po = definitionspunkt_texte(e["props"], (G.textlagen(e["props"])))
        for t_, anker_, h_, ang_, ausr_ in texte_po:
            texte_je_blatt[b.folio].append(G.text_auf_blatt(t_, anker_, h_, ang_, ausr_))
        t = b.setze(PUNKT, x, y, anker=0, label="" if texte_po else (_wert(e["props"], 61691) or ""))
        # a potential point has a connection on each side (index 0 and 1 in Connection.eod), both at the point
        vpo = gr.variante(E.wert(e["props"], 0xef4d), E.wert(e["props"], 0xef4e), E.wert(e["props"], 0xef4f))
        for i_ in range(max(2, len(gr.anschluesse(vpo[0], vpo[2])) if vpo else 2)):
            pins[(_objekt("Potential", oid), i_)] = (t, 0)

    _fortschritt(88, "connections")
    texte_protokoll, G.PROTOKOLL = G.PROTOKOLL or [], None
    # connections (only within one sheet; across sheets they run via the arrows)
    gezeichnet = 0
    nicht = collections.Counter()          # reason -> number of connections not drawn
    schon = set()
    endpunkte_ = set()
    for r in _csv(out, "Verbindungen_aufgeloest.csv"):
        for s_ in "AB":
            try:
                endpunkte_.add(_ende(r, s_))
            except ValueError:
                pass
    netze, wege_mm, draehte = {}, collections.defaultdict(dict), []      # page -> wege.Netz; folio -> paths; wires
    leiter_standard, leiter_abweichend = {}, []      # folio -> default conductor colour; deviating conductors
    for r in _csv(out, "Verbindungen_aufgeloest.csv"):
        # without a page (Connection.eod without eb2a/60402) = not placed: automatic bridges between partial terminals
        # (at the last connection), connections via interruption points etc. - EPLAN does not draw them (help
        # connectionbrowsergui_k_verbindungseigenschaften, terminalgui_k_brueckenbildung)
        if not r["seite_id"]:
            nicht["ohne Seite"] += 1
            continue
        try:
            a, z = pins.get(_ende(r, "A")), pins.get(_ende(r, "B"))
        except ValueError:
            a = z = None
        if not a or not z:
            grund = "offenes Ende" if "0" in (r["A_objekt_id"] or "0", r["B_objekt_id"] or "0") else "Endpunkt fehlt"
            nicht[grund] += 1
            FEHLENDE_ENDEN.append((grund, r, a is not None, z is not None))
            continue
        (ta, aa), (tz, az) = a, z
        paar = frozenset((a, z))
        if ta.blatt is not tz.blatt:
            nicht["blattübergreifend"] += 1
        elif a == z or paar in schon or ta.pos(aa) == tz.pos(az):
            nicht["doppelt/deckungsgleich"] += 1   # QET does not allow duplicate connections and coincident points
        else:
            # colour of the connection (layer or own connection graphic): the folio default before the first
            # conductor, a deviating colour afterwards (set at the end, so that it does not split potentials while
            # the conductors are being added)
            fb_ = G.leiterfarbe(r.get("31005 Autoconnecting line: Farbe"), r.get("31006 Potenzialtyp"))
            if ta.blatt.folio not in leiter_standard:
                leiter_standard[ta.blatt.folio] = G.leiterfarbe()
                if leiter_standard[ta.blatt.folio]:
                    ta.blatt.ops.append({"op": "set_conductor_default", "folio": ta.blatt.folio, "property": "color",
                                         "value": leiter_standard[ta.blatt.folio]})
            ta.blatt.draht(ta, aa, tz, az)
            pid_ = int(r["seite_id"])
            if pid_ not in netze:
                netze[pid_] = _wegenetz(gr, pid_, F, IP, PO, massstab.get(pid_, 1.0), endpunkte_)
            weg_ = netze[pid_].weg(_ende(r, "A"), _ende(r, "B"))
            ecken_ = W.ecken_px(weg_, _px, ta.pos(aa), tz.pos(az)) if weg_ else None
            stat["weg_" + ("unbekannt" if weg_ is None else "nicht_darstellbar" if ecken_ is None else
                           "gerade" if not ecken_ else "mit_ecken")] += 1
            if ecken_:
                ta.blatt.ops.append({"op": "set_conductor_path", "folio": ta.blatt.folio, "from": ta.ref,
                                     "from_terminal": ta.an(aa).uuid, "to": tz.ref, "to_terminal": tz.an(az).uuid,
                                     "corners": ecken_})
            wege_mm[ta.blatt.folio][len(draehte)] = weg_ or []
            draehte.append((ta.blatt, a, z, r))
            if fb_ != leiter_standard[ta.blatt.folio]:
                leiter_abweichend.append((ta.blatt, a, z, fb_ or "#000000"))
            schon.add(paar)
            gezeichnet += 1
    # QET names a conductor by a terminal that carries only that one; the colour applies to its whole potential
    belegt_ = collections.Counter(e_ for p_ in schon for e_ in p_)
    leiter_ohne_farbe = 0
    for lb_, ende_a, ende_b, lf_ in leiter_abweichend:
        ende_ = next((e_ for e_ in (ende_a, ende_b) if belegt_[e_] == 1), None)
        if ende_ is None:
            leiter_ohne_farbe += 1
            continue
        lb_.ops.append({"op": "set_conductor", "folio": lb_.folio, "element": ende_[0].ref,
                        "terminal": ende_[0].an(ende_[1]).uuid, "property": "color", "value": lf_})

    _leiterdaten(draehte, plan.pfeilpaare()[0], wege_mm, belegt_, texte_protokoll, stat)
    _fortschritt(92, "tables")
    # reports from EPLAN as table sheets
    n = 900
    if not nur_seiten:
        # all strips in one continuous list (strip:terminal), sorted - otherwise one sheet per strip (QET max. 200)
        kl = sorted((r for r in _csv(out, "Klemmenplan.csv") if r["Klemme (20030)"]),
                    key=lambda r: (r["Leiste (BMK)"], L._sortkey(r["Klemme (20030)"])))
        zeilen = [[r["Ziele"], r.get("Farbe/Nr (31004)", ""), f'{r["Leiste (BMK)"]}:{r["Klemme (20030)"]}',
                   r.get("Anschluss", ""), r["Seite"]] for r in kl]
        n = L.seiten(plan, "Terminal diagrams", "ZKL", "", n, L.KLEMMEN_SPALTEN, zeilen)
        kab = [[r["Kabel (BMK)"], "", "", r["Typ (20040)"], r["Aderanzahl (20042)"], r["Querschnitt (20043)"]]
               for r in _csv(out, "Kabeluebersicht.csv")]
        n = L.seiten(plan, "Cable overview", "ZKP", "", n, L.KABEL_SPALTEN, kab)
        st = [[r["BMKs"][:60], r["Bestellnummer (22003)"], r["Hersteller (22007)"], r["Bezeichnung 1 (22004)"],
               r["Anzahl Referenzen"]] for r in _csv(out, "Stueckliste_summiert.csv")]
        n = L.seiten(plan, "Parts list", "ZST", "", n, L.STUECK_SPALTEN, st)

    _fortschritt(95, "writing")
    erg, _ = plan.erzeuge(os.path.basename(ziel_qet))
    # QET's own reference texts at the arrows off: the cross-reference is an EPLAN text at the interruption point
    s_qet = open(erg, encoding="utf-8").read()
    open(erg, "w", encoding="utf-8").write(re.sub(r'<report label="[^"]*"', '<report label=""', s_qet))
    G.in_projekt_einfuegen(erg, {f: (formen_je_blatt.get(f, []), texte_je_blatt.get(f, []), bilder_je_blatt.get(f, []))
                                 for f in set(formen_je_blatt) | set(texte_je_blatt) | set(bilder_je_blatt)})
    bilder_nicht = sum(getattr(gr, "bilder_fehlend", {}).values()) + sum(G.BILDER_NICHT_EINGEBETTET.values())
    BERICHT.update({
        "seiten": len(seiten), "blackbox": stat["blackbox"], "im_kasten": stat["im_kasten"],
        "verknuepft": stat["verknuepft"], "funktionen_mit_symbol": stat["symbol"],
        "funktionen_nur_anschlusspunkte": stat["punkte"], "symbolvarianten": sum(1 for v in cache.values() if v),
        "variantensaetze_unlesbar": getattr(gr, "varianten_unlesbar", 0), "anschluesse": len(pins),
        "verbindungen_gezeichnet": gezeichnet, "verbindungen_nicht_gezeichnet": dict(nicht),
        "leiterfarbe_nicht_gesetzt": leiter_ohne_farbe,
        "leitungswege": {k: v for k, v in stat.items() if k.startswith(("weg_", "leiter", "nummer_"))},
        "seitengrafik_formen": sum(len(v) for v in formen_je_blatt.values()),
        "bilder": sum(len(v) for v in bilder_je_blatt.values()), "bilder_nicht_uebernommen": bilder_nicht,
        "bilder_nicht_uebernommen_dateien": dict(getattr(gr, "bilder_fehlend", {})) | dict(G.BILDER_NICHT_EINGEBETTET),
        "offene_pfeile": len(plan.offen), "normblaetter": [k for k, v in normblaetter.items() if v],
        "normblatt_platzhalter_ohne_wert": {str(k): v for k, v in nb_fehlt.items()},
        "qet_operationen": getattr(plan, "ops_anzahl", 0), "qet_operationen_fehlgeschlagen": list(plan.fehl),
        "schriftbreiten": G.LAUFWEITEN_QUELLE,
    })
    return erg
