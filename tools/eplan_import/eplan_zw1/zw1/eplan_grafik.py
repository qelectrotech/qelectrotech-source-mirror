"""EPLAN symbol graphics and page graphics from an unpacked .zw1 to QElectroTech.

- Symbol libraries: per function the library (ef4d), symbol number (ef4e = eb52 in the symbol) and variant
  (ef4f = ed96 of the variant, missing = A). The variant carries the connection points (edbe position, edbf
  direction 1 up, 2 right, 4 down, 8 left) and owns the graphic elements (Instance, ebf1 = variant).
- Graphics: 31 line, 32 arc/circle, 34 polyline, 44 spline, 89/128 rectangle, 30/83 text.
- Text alignment ee26 (as in EPLAN's PDF output): 1-3 top, 4-6 middle, 7-9 bottom, 10-12 baseline,
  each left/centre/right; missing = 7. Texts in the form "??_??@Text;" or "de_DE@...;en_US@...;".
- Coordinates in mm, origin bottom left, y up.
Result: QET element files per symbol variant (with terminals) and shapes/texts for the page graphics."""
import collections
import html
import json
import math
import os
import re
import uuid

import eod_symbole as E

HIER = os.path.dirname(os.path.abspath(__file__))
K = 1560 / 420                    # px per mm
X0, H_MM = 20, 297
RICHTUNG = {1: "n", 2: "e", 4: "s", 8: "w"}
# Types of the graphic properties (fixed, so that the majority vote does not bend them)
# Font of the texts: EPLAN font table (company-level setting GedViewer.Fonts, not in the project archive); the EPLAN
# PDFs of all test projects embed Tahoma as font 0 (also the 2013 archive, whose project settings name ARIAL only as
# PPEDb.STANDARD_FONT_FACE_KEY, the parts database font, not the drawing font; GedViewer.Fonts is empty there).
# Mapping rule: the EPLAN font is written to QET as is (QET uses the system font of that name); Tahoma ships with
# Windows, elsewhere Qt substitutes a sans font. No archive seen names another drawing font (ISOCPEUR/Arial would
# be kept as named). Override with EPLAN_SCHRIFT. Text sizes: the em is rounded to whole QET pixels
# (1 px = 0.27 mm), so sizes differ from EPLAN by up to +-0.13 mm em (about +-3 % for small texts).
SCHRIFT = os.environ.get("EPLAN_SCHRIFT", "Tahoma")
# Diagnostics: EPLAN_TEXTPROTOKOLL=<file> -> every folio text with its origin (KONTEXT set by the caller) as a JSON line
PROTOKOLL = [] if os.environ.get("EPLAN_TEXTPROTOKOLL") else None
KONTEXT = {}
# Font metrics. EPLAN: cell height = 1.5 x text height = ascent + descent of the
# font (Tahoma usWinAscent/Descent 2049/423 at 2048 units) -> em = 1.5*2048/2472 = 1.243 x text height;
# matches EPLAN's PDF output (2.5 mm -> 8.8 pt, 1.8 mm -> 6.34 pt, 1.5 mm -> 5.28 pt).
# QET (measured on its own PDF export): pixel size = round(pt*4/3), one scene px per em px; QGraphicsTextItem
# (folio text, part label) with a 4 px margin: first letter at x+4, baseline at y+4+ascent;
# element texts <text> (ElementPictureFactory::parseText) without margin, x/y = baseline left, or with
# anchor="alignment" centre/right; advance widths = Tahoma hmtx x pixel size.
TAHOMA_EM = 1.5 * 2048 / 2472
ZELLE = 1.5                     # cell height of the font / text height
TAHOMA_EM_MASSSTAB, ZELLE_MASSSTAB = TAHOMA_EM, ZELLE
EPLAN_BIS_2_2 = False           # see schrift_einstellen()


def schrift_einstellen(einstellungen, programmversion):
    """Project compatibility "display texts enlarged" (project setting GedViewer.TypeFontCreation):
    0 = enlarged as in old versions, 1 = true to scale. Up to EPLAN 2.9 the setting 0 used the cell height as the
    em of the font (em 1.5 x h instead of 1.5 * 2048/2472 x h, all text sizes x 2472/2048 = +20.7 %); from
    EPLAN 2023 on the switch no longer has an effect and all projects are true to scale.
    Program version = ProjectInfo 10043 (version last used)."""
    global TAHOMA_EM, ZELLE, EPLAN_BIS_2_2
    try:
        alt = int(str(programmversion or "").split(".")[0]) < 2000
    except ValueError:
        alt = False
    # Font style bits: an archive last saved with EPLAN 2.2 (Beckhoff sample 2013, version 2.2.5) has texts with
    # bit 0 set in the text format (e.g. 1, 5, 49), but its PDF output contains no bold font at all (only Tahoma).
    # So for versions up to 2.2 the bits are not read as bold/italic. Newer versions (e.g. 2023) print bit 0 bold.
    try:
        teile = [int(t) for t in str(programmversion or "").split(".")[:2]]
        EPLAN_BIS_2_2 = len(teile) == 2 and tuple(teile) <= (2, 2)
    except ValueError:
        EPLAN_BIS_2_2 = False
    v = 2472 / 2048 if alt and str(einstellungen.get("GedViewer.TypeFontCreation", "1")) == "0" else 1.0
    TAHOMA_EM, ZELLE = TAHOMA_EM_MASSSTAB * v, ZELLE_MASSSTAB * v
    return v
QET_RAND = 4
_LAUFWEITE = {}


LAUFWEITEN_QUELLE = ""      # where the character widths come from (for the import report)


def _laufweiten():
    """Character widths of the Tahoma font (fraction of the em) from the system font file, read with the
    standard library (cmap/hmtx); without the file a fixed mean width (the report says so)."""
    global LAUFWEITEN_QUELLE
    if not _LAUFWEITE:
        import ttf_breiten
        pfad = ttf_breiten.tahoma_pfad()
        werte = ttf_breiten.laufweiten(pfad) if pfad else None
        if werte:
            _LAUFWEITE.update(werte)
            LAUFWEITEN_QUELLE = pfad
        else:
            _LAUFWEITE[None] = 0.55
            LAUFWEITEN_QUELLE = "fallback width 0.55 em (Tahoma not found)"
    return _LAUFWEITE


def schrift_px(h_mm):
    """Pixel size of the QET font whose em corresponds to EPLAN's text height h."""
    return max(1, round(h_mm * TAHOMA_EM * K))


def schrift_pt(h_mm):
    """Point size for QET (multiple of 0.75 pt, so that Qt picks exactly schrift_px pixels)."""
    return schrift_px(h_mm) * 0.75


def breite_px(zeile, px):
    w = _laufweiten()
    return sum(w.get(ord(c), w[None]) for c in zeile) * px


# Alignment 13-15 (ee26; not in the EPLAN help, which lists 1-12): written by EPLAN up to 2.2 (Beckhoff sample 2013:
# 51 texts with 13 - 50 function texts in the PLC boxes (1.8 mm, box widths 34/54/74 mm) and one 3.5 mm page text -
# and 5 with 14). Read from the archive against EPLAN's PDF output: column as for 1-12 (13 left, 14 centred: all five 14 texts
# lie exactly centred on the anchor); first baseline 1.09 + 0.33 x text height below the anchor (1.8 mm: 1.68,
# 2.5 mm: 1.91, 3.5 mm: 2.23 mm measured, +-0.02); with 13 the text starts 5.0 mm left of the anchor (all 51 texts,
# independent of height and box width). Why EPLAN does this is open; 15 has no sample (treated like 13-14 without
# the shift).
AUSR_13_15 = (1.09, 0.33)
AUSR_X = {13: -5.0}                    # alignment -> horizontal offset of the text start (mm)


def grundlinie_px(h_mm, ausr):
    """Position of the first line's baseline below the EPLAN anchor (scene px, y down) per alignment:
    top = top of the cell, middle = middle of the cell, bottom = bottom of the cell, 10-12 = baseline,
    13-15 see AUSR_13_15."""
    zelle = ZELLE * h_mm * K
    oben = zelle * TAHOMA_OBEN
    a = ausr or 7
    if a in (13, 14, 15):
        return (AUSR_13_15[0] + AUSR_13_15[1] * h_mm) * K
    if a in (1, 2, 3):
        return oben
    if a in (4, 5, 6):
        return oben - zelle / 2
    if a in (7, 8, 9):
        return oben - zelle
    return 0.0
GRAFIK_TYPEN = {0xec73: "p16", 0xec74: "p16", 0xec89: "d8", 0xec8a: "d8", 0xec8b: "p16", 0xec8c: "d8",
                0xeccd: "p16", 0xf0d3: "p16", 0xf0d4: "p16", 0xf0d5: "d8", 0xec5f: "str", 0xec5a: "s2",
                0xebfe: "d8", 0xebff: "i4", 0xee21: "d8", 0xee22: "d8", 0xee25: "s2", 0xee26: "b1",
                0xee27: "d8", 0xee28: "d8", 0xed96: "b1", 0xed97: "s2", 0xedbe: "p16", 0xedbf: "b1",
                0xedbd: "obj", 0xeb51: "str", 0xeb52: "s2", 0xef4d: "s2", 0xef4e: "s2", 0xef4f: "b1",
                0xf0e7: "str", 0xf141: "p16", 0xf144: "p16", 0xf147: "p16", 0xf148: "p16", 0xf149: "p16",
                0xf14a: "str",
                # two flags of a polyline (class 34) in the blocks of a 2013 archive, one byte each ("cf ec 01 d0 ec 01"
                # before the end of the object; read from the archive): unknown, without them the blocks of the five
                # sensor black boxes (light barrier symbol, "+" / "-") did not parse
                0xeccf: "b1", 0xecd0: "b1"}
# Layer (EPLAN layer number) -> (font height mm, alignment): defaults for texts without their own values
EBENEN = {}
# Layers that are not printed (Layer.eod efef = 0, or HIDDEN/VIS); also applies to property texts (textlagen)
NICHT_GEDRUCKT = set()
# Colours: colour number = index into the EPLAN colour table (signed number). Stored: graphics ebfd (ebfc = line type),
# text ee24 in the text format, layer eff4 (pen and text colour of the layer at once). -16002 (stored 49534) = "from
# layer" (EPLAN help "Layer management"); the same applies when nothing is stored.
# Special colours: -3 background, -4 background offset
# (print: channel - 30 on a light background), -5 inverse of the background. PDF export "black and white" (setting
# OutputColor = 1 -> colour table "_BlackOnWhite": all table colours black, special colours on a white background)
# -> only -3 white and -4 #E1E1E1 differ from black (confirmed on a test project:
# project date layer 454, eff4 65532, text #E1E1E1).
FARBE_VON_EBENE = 49534
EBENENFARBE = {}
# Layer -> line width (Layer.eod eff5, mm): applies to graphics without their own width (ebfe missing or 0)
EBENENBREITE = {}
# EPLAN line type number -> QET line style. Read from the archives against EPLAN's PDF output: 0 solid; 1 and 2
# dashed (PDF dash patterns 1.75/2.25 mm and 2/2 mm); 3 dash-dot (Beckhoff 2013: the 15 lines with ebfc 3 are the
# 15 dash-dot paths of the PDF). Other numbers are drawn dashed (QET knows only dashed, dotted and dash-dot).
LINIENART = {0: None, 1: "dashed", 2: "dashed", 3: "dashdotted"}


def linienart(p):
    """QET line style of a graphic (None = solid): its own line type ebfc. ebfd is the colour, not the line type.
    The layer's eff3 is not used: in a 2023 archive layer 1113 carries 6 on 10113 lines that EPLAN prints solid."""
    t = E.wert(p, 0xebfc)
    if not isinstance(t, int) or isinstance(t, bool):
        return None
    return LINIENART.get(t, "dashed") if t else None


def strichart(v):
    """Line style field of a basic shape (None/False/True/"dashed"/"dashdotted") -> QET element line-style."""
    return v if isinstance(v, str) else ("dashed" if v else "normal")


def linienbreite(p):
    """Line width of a graphic (mm): its own width ebfe, else that of the layer (eff5). Matches EPLAN's PDF output:
    /1 bar ebfe 2.0 -> PDF 1.99 mm, /21 ebfe 0.13 -> 0.129 mm, no ebfe on layer 100 (0.25) -> 0.249 mm."""
    b = E.wert(p, 0xebfe)
    if not isinstance(b, (int, float)) or b <= 0:
        b = EBENENBREITE.get(E.wert(p, 0xebfb))
    return b if isinstance(b, (int, float)) and b > 0 else None


def textstil(fmt):
    """Font style of a text format (ec59, property 60965): bit 0 bold, bit 1 italic (EPLAN PDF output:
    company name 16385 -> Tahoma-Bold, "SIEMENS" 1 -> Tahoma-Bold, normal texts 16384)."""
    f = E.wert(fmt, 60965) if fmt else None
    f = f if isinstance(f, int) and not EPLAN_BIS_2_2 else 0
    return {"fett": bool(f & 1), "kursiv": bool(f & 2)}


def _stil(f):
    """Extra data of a basic shape (last field, dict): breite (width, mm), fett (bold), kursiv (italic)."""
    return f[-1] if f and f[0] != "R" and isinstance(f[-1], dict) else {}
SW_DRUCK = {65533: "#ffffff", 65532: "#e1e1e1"}


# Colour of connections (conductors). EPLAN help potentialbrowsergui_k_prinzippotenziale: autoconnect lines lie on
# layer EPLAN311 (Symbolgrafik.Verbindungssymbole.Autoconnecting); connections with the potential types L, N, PE/PEN,
# +, M, -, SH each on a layer of their own (e.g. EPLAN540 [L]), by default set like EPLAN311; the layer settings
# apply only where the connection has no connection graphic of its own (31005 "Autoconnecting line: colour",
# -16002 = from layer). Potential type 31006 = 1..7 in the order of the help, on layer 539 + type (observed, not
# documented: the potential definitions of the archives carry 2 at "N", 3 at "PE", 7 at "SH", 6 at a 0 V potential).
EBENE_VERBINDUNGEN = 311
# EPLAN colour number -> RGB for the basic colours only (observed, not documented: the colour PDF of an EPLAN 2.2
# archive prints layer colour 1 red, 5 blue and 6 magenta, the order of the AutoCAD colour index; 2 yellow, 3 green,
# 4 cyan follow that order). Other numbers stay black (no evidence for their RGB value).
GRUNDFARBEN = {1: "#ff0000", 2: "#ffff00", 3: "#00ff00", 4: "#00ffff", 5: "#0000ff", 6: "#ff00ff"}


def leiterfarbe(eigene=None, potenzialtyp=None):
    """QET colour (#rrggbb) of a connection from its own graphic colour 31005 or the layer; None = black."""
    def zahl(w):
        try:
            return int(w) if w not in (None, "") else None
        except ValueError:
            return None
    n = zahl(eigene)
    if n in (-16002, FARBE_VON_EBENE):
        n = None
    if n is None:
        typ = zahl(potenzialtyp)
        ebene = 539 + typ if typ and 1 <= typ <= 7 and (539 + typ) in EBENENFARBE else EBENE_VERBINDUNGEN
        n = EBENENFARBE.get(ebene)
    return GRUNDFARBEN.get(n)


def farbe(farb_id, ebene):
    """EPLAN colour number (possibly "from layer") -> QET colour as in the black-and-white PDF; None = black."""
    if farb_id is None or farb_id == FARBE_VON_EBENE:
        farb_id = EBENENFARBE.get(ebene)
    return SW_DRUCK.get(farb_id)
BIBLIOTHEKEN =("SPECIAL.sdb", "IEC_symbol.sdb", "IEC_single_symbol.sdb", "GRAPHICS.sdb")


def _seed():
    s = json.load(open(os.path.join(HIER, "daten_typen", "seed.json")))
    t = {int(k, 16): v for k, v in s.items()}
    t.update(GRAFIK_TYPEN)
    return t


def skaliert(f, s):
    """Basic shape of a scaled page (model dimensions) to paper size: positions and font height /s."""
    if not s or s == 1:
        return f
    def q(p):
        return (p[0] / s, p[1] / s)
    if f[0] == "L":
        return ("L", q(f[1]), q(f[2])) + tuple(f[3:])
    if f[0] == "A":
        return ("A", q(f[1]), f[2] / s) + tuple(f[3:])
    if f[0] == "P":
        return ("P", [q(p) for p in f[1]]) + tuple(f[2:])
    if f[0] == "R":
        return ("R", q(f[1]), q(f[2]), f[3])
    return ("T", q(f[1]), f[2], f[3] / s) + tuple(f[4:])


def ohne_uebersetzungsmarke(s):
    """"{{Text}}" = text marked as not to be translated (EPLAN help translategui_k_mehrsprachigetexte:
    shown in the dialog as {{+A}}); the drawing shows only the text."""
    return re.sub(r"\{\{(.*?)\}\}", r"\1", s, flags=re.S) if s and "{{" in s else s


# text of one language: ";" ends it, ";;" stands for a ";" inside the text (observed, not documented: the
# evaluated multi-value cells of a cable overview read "??_??@=A-S1;;=A-S2;;=A;" and EPLAN prints "=A-S1; =A-S2; =A");
# likewise "@@" stands for an "@" inside the text (observed, not documented: an e-mail address on a title page reads
# "name@@example.de" in every language and EPLAN prints one "@")
SPRACHTEXT = r"((?:[^;]|;;)*)"


def text_de(s):
    """'??_??@Text;' / 'de_DE@Text;en_US@…;' -> 'Text'"""
    if not s:
        return ""
    for muster in (r"de_DE@", r"\?\?_\?\?@", r"##_##@"):
        m = re.search(muster + SPRACHTEXT, s)
        if m:
            return ohne_uebersetzungsmarke(m.group(1).replace(";;", ";").replace("@@", "@"))
    m = re.match(r"[a-z]{2}_[A-Z]{2}@" + SPRACHTEXT, s)
    return ohne_uebersetzungsmarke(m.group(1).replace(";;", ";").replace("@@", "@") if m else s)


def _ohne_klammern(t):
    """EPLAN macro texts are stored as {{Text}} in the symbol."""
    return re.sub(r"\{\{([^{}]*)\}\}", lambda m: m.group(1), t)


# --- Graphic elements -> basic shapes (mm, y up) ------------------------------------------------------

def form(cls, p, ausgeblendet=()):
    w = E.wert
    if w(p, 0xebfb) in ausgeblendet:
        return None
    if cls in (30, 83) and w(p, 0xebf6) == 1:
        return None                     # text with ebf6 = Placement.Visibility 1 (invisible, EPLAN API), as for
                                        # property texts (textlagen); e.g. path function texts of an older archive
    gestrichelt = linienart(p) or False
    fb = farbe(w(p, 0xebfd), w(p, 0xebfb))           # pen colour (last tuple field; None = black)
    st = {"breite": linienbreite(p)}
    if cls == 31:
        return ("L", w(p, 0xec73) or (0.0, 0.0), w(p, 0xec74) or (0.0, 0.0), gestrichelt, fb, st)
    if cls == 32:
        r = w(p, 0xec8c)
        if not isinstance(r, float) or r <= 0:
            return None
        return ("A", w(p, 0xec8b) or (0.0, 0.0), r, w(p, 0xec89) or 0.0, w(p, 0xec8a) or 0.0, gestrichelt, fb, st)
    if cls in (34, 44):
        pts = [v for v in w(p, 0xeccd, alle=True) if isinstance(v, tuple)]
        if len(pts) < 2:
            return None
        if cls == 44 and len(pts) == 4:                     # cubic Bezier in 12 pieces
            a, b, c, d = pts
            pts = [tuple((1 - t) ** 3 * a[i] + 3 * (1 - t) ** 2 * t * b[i] + 3 * (1 - t) * t * t * c[i] + t ** 3 * d[i]
                         for i in (0, 1)) for t in [k / 12 for k in range(13)]]
        geschlossen = len(pts) > 2 and math.dist(pts[0], pts[-1]) < 1e-6
        gefuellt = bool((w(p, 0xebf4) or 0) & 64) and geschlossen
        return ("P", pts, geschlossen, gefuellt, gestrichelt, fb, st)
    if cls in (89, 128):
        a, b = w(p, 0xf0d3), w(p, 0xf0d4)
        if not a or not b:
            return None
        ang = w(p, 0xf0d5) or 0.0
        ecken = [(a[0], a[1]), (b[0], a[1]), (b[0], b[1]), (a[0], b[1])]
        if ang:
            c, s = math.cos(ang), math.sin(ang)
            ecken = [(a[0] + (x - a[0]) * c - (y - a[1]) * s, a[1] + (x - a[0]) * s + (y - a[1]) * c) for x, y in ecken]
        return ("P", ecken + [ecken[0]], True, bool((w(p, 0xebf4) or 0) & 64), gestrichelt, fb, st)
    if cls in (30, 83, 52, 122):       # 52 = evaluated placeholder text (form/report)
        # 122 = hyperlink: a multilingual text (f281) and the linked file (f282, "$(DOC)\\name.doc"); the help lists
        # "text contents" (19201) for texts and hyperlinks alike, EPLAN shows the text at the placement. The file
        # itself is not drawn
        t = _ohne_klammern(text_de((w(p, 0xf281) if cls == 122 else w(p, 0xec5f)) or ""))
        # "&..." texts (macro/article abbreviations like "&KU.M25") lie almost all on layer 1028 "Graphic.control text"
        # (Layer.eod efef = 0, not printed) and drop out by the layer rule; on printing layers EPLAN shows them
        # (cabinet layout of a test project, layer 1006: "&KU.M12", "&D5,0") -> no special case for "&"
        if not t.strip():
            return None
        fmt = (E.objekte(p, 0xec59) or [[]])[0]
        eb = EBENEN.get(w(p, 0xebfb), (2.5, 7))
        # Alignment box with fixed width (ee25 bit 0x10, width ee27; 0x30 = fixed width and height, the function
        # texts in the PLC boxes of a 2013 archive): EPLAN wraps the text.
        # Free texts only with ebf4 bit 0 (read from the archives: all wrapped page texts carry ebf4 33/49, all
        # unwrapped ones no ebf4; the exact meaning of the bit is still open, section 19 "Open")
        if (w(fmt, 0xee25) or 0) & 0x10 and w(fmt, 0xee27) and \
                (cls == 52 or (w(p, 0xebf4) or 0) & 1):                        # evaluated texts (52) as well
            t = umbrechen(t, w(fmt, 0xee27), w(fmt, 0xee21) or eb[0])
        return ("T", w(p, 0xec55) or (0.0, 0.0), t, w(fmt, 0xee21) or eb[0], w(fmt, 0xee22) or 0.0,
                w(fmt, 0xee26) or eb[1], farbe(w(fmt, 0xee24), w(p, 0xebfb)), textstil(fmt))
    return None


# --- Output as QET element (relative to the insertion point) ------------------------------------------

STIL = "line-style:{s};line-weight:{w};filling:{f};color:black"


def strichstaerke(breite):
    """EPLAN line width (mm) -> QET line weight of an element (ElementPictureFactory: thin 0.5 px, normal 1 px,
    hight 2 px, eleve 5 px; 1 px = 1/K mm = 0.27 mm). Without a width: thin."""
    if not breite:
        return "thin"
    px = breite * K
    return "thin" if px < 0.7 else "normal" if px < 1.5 else "hight" if px < 3.5 else "eleve"


def schrift(pt, stil=None):
    """QFont string (family,pointSize,pixelSize,styleHint,weight,italic,underline,strikeOut,fixedPitch,rawMode,
    styleName) with bold/italic from the EPLAN text format."""
    stil = stil or {}
    fett, kursiv = bool(stil.get("fett")), bool(stil.get("kursiv"))
    if not fett and not kursiv:
        return f"{SCHRIFT},{_f(pt)},-1,5,50,0,0,0,0,0,Regular"
    # no style name: with "Bold" Qt picked a slanted Tahoma in the PDF export (measured); weight/italic suffice
    return f"{SCHRIFT},{_f(pt)},-1,5,{75 if fett else 50},{1 if kursiv else 0},0,0,0,0"


def _f(v):
    return f"{v:.2f}".rstrip("0").rstrip(".")


def _text_box(t, h_mm, ausr):
    """Position of the left baseline relative to the anchor (px, y down) for QET element texts.
    -> (pt, px, dx, dy): offset of the left baseline point of the first (widest) line."""
    px = schrift_px(h_mm)
    breite = max(breite_px(z, px) for z in t.split("\n"))
    spalte = ((ausr or 7) - 1) % 3
    return schrift_pt(h_mm), px, -breite * (0, 0.5, 1)[spalte], grundlinie_px(h_mm, ausr)


def mit_rolle(xml, rolle):
    """rolle: None | ('master', kind) | ('slave', state, kind) -> link_type and kindInformations (QET:
    coil / protection / commutator; contact state NO/NC/SW, type simple/power)."""
    if not rolle:
        return xml
    if rolle[0] == "master":
        kind = f'<kindInformation name="type">{rolle[1]}</kindInformation>'
        if rolle[1] == "plc" and len(rolle) > 2:
            # PLC card: channel table (ElementData::plcMasterDataFromXml) - per channel type, address, function text,
            # symbolic address (comment) and terminals; index = group_index of the linked channels
            ios_ = "".join(
                f'<plcIO type="{html.escape(io_["type"], quote=True)}" address="{html.escape(io_["address"], quote=True)}" '
                f'functionText="{html.escape(io_["function"], quote=True)}" '
                f'comment="{html.escape(io_["comment"], quote=True)}" crossRef="" '
                f'terminalCount="{len(io_["terminals"])}">'
                + "".join(f"<terminal>{html.escape(t_)}</terminal>" for t_ in io_["terminals"]) + "</plcIO>"
                for io_ in rolle[2])
            kind += f'<plcMasterData rowHeight="8.00"><plcIOs>{ios_}</plcIOs></plcMasterData>'
    else:
        kind = (f'<kindInformation name="type">{rolle[2]}</kindInformation>'
                f'<kindInformation name="state">{rolle[1]}</kindInformation>'
                '<kindInformation name="number">1</kindInformation>')
    xml = xml.replace('link_type="simple"', f'link_type="{rolle[0]}"', 1)
    return xml.replace("    <description>", f"    <kindInformations>{kind}</kindInformations>\n    <description>", 1)


def element_xml(name, formen, anschluesse, beschreibung="", namen=None, infos=None):
    """formen in mm relative to the insertion point; anschluesse = [(x_mm, y_mm, direction)];
    namen: terminal names (else 1, 2, ...); infos: element informations of the part {name: value}.
    Shape ("D", anchor, text, height, angle, alignment, info name): text from the element information (dynamic_text
    text_from="ElementInfo") at the position the text would have as a fixed shape; a "D" with info "label" replaces
    the label at the top left."""
    teile, xs, ys, dyn = [], [0.0], [0.0], []
    mit_label = False

    def P(x, y):
        X, Y = x * K, -y * K
        xs.append(X)
        ys.append(Y)
        return X, Y
    for f in formen:
        if f[0] == "L":
            (x1, y1), (x2, y2) = P(*f[1]), P(*f[2])
            teile.append(f'<line x1="{_f(x1)}" y1="{_f(y1)}" x2="{_f(x2)}" y2="{_f(y2)}" length1="1.5" length2="1.5" '
                         f'end1="none" end2="none" style="{STIL.format(s=strichart(f[3]), f="none", w=strichstaerke(_stil(f).get("breite")))}" '
                         f'antialias="true"/>')
        elif f[0] == "A":
            (cx, cy), r = f[1], f[2]
            P(cx - r, cy - r)
            P(cx + r, cy + r)
            X, Y = cx * K - r * K, -cy * K - r * K
            a0, a1 = math.degrees(f[3]), math.degrees(f[4])
            stil = STIL.format(s=strichart(f[5]), f="none", w=strichstaerke(_stil(f).get("breite")))
            if abs(a1 - a0) < 1e-6 or abs(abs(a1 - a0) - 360) < 1e-6:
                teile.append(f'<ellipse x="{_f(X)}" y="{_f(Y)}" width="{_f(2 * r * K)}" height="{_f(2 * r * K)}" '
                             f'style="{stil}" antialias="true"/>')
            else:
                span = (a1 - a0) % 360 or 360
                teile.append(f'<arc x="{_f(X)}" y="{_f(Y)}" width="{_f(2 * r * K)}" height="{_f(2 * r * K)}" '
                             f'start="{_f(a0 % 360)}" angle="{_f(span)}" style="{stil}" antialias="true"/>')
        elif f[0] == "P":
            pts = [P(*q) for q in f[1]]
            if f[2]:
                pts = pts[:-1]
            attr = " ".join(f'x{i + 1}="{_f(x)}" y{i + 1}="{_f(y)}"' for i, (x, y) in enumerate(pts))
            teile.append(f'<polygon {attr} closed="{"true" if f[2] else "false"}" antialias="true" '
                         f'style="{STIL.format(s=strichart(f[4]), f="black" if f[3] else "none", w=strichstaerke(_stil(f).get("breite")))}"/>')
        elif f[0] == "T":
            (x, y), t, h, ang, ausr = f[1], f[2], f[3], f[4], f[5]
            pt, px, _, dy = _text_box(t, h, ausr)
            spalte = ((ausr or 7) - 1) % 3
            ausr_attr = ('', ' Halignment="AlignHCenter" anchor="alignment"',
                         ' Halignment="AlignRight" anchor="alignment"')[spalte]
            X, Y = P(x, y)
            r = math.radians(-math.degrees(ang) % 360)
            c, s_ = math.cos(r), math.sin(r)
            vx = AUSR_X.get(ausr, 0.0) * K                     # alignment 13: start 5 mm left of the anchor
            X, Y = X + vx * c, Y + vx * s_
            for k, zeile in enumerate(t.split("\n")):
                ly = dy + k * ZELLE * h * K          # line spacing = cell height 1.5 x text height
                w = breite_px(zeile, px)
                tx, ty = X - ly * s_, Y + ly * c   # baseline point in the rotated text system
                teile.append(f'<text text="{html.escape(zeile, quote=True)}" x="{_f(tx)}" y="{_f(ty)}" '
                             f'rotation="{_f(-math.degrees(ang) % 360)}"{ausr_attr} '
                             f'font="{schrift(pt, _stil(f))}" color="#000000"/>')
                lx0 = -w * (0, 0.5, 1)[spalte]
                for ex, ey in ((lx0, -px), (lx0 + w, 0.3 * px)):
                    xs.append(tx + ex * c - ey * s_)
                    ys.append(ty + ex * s_ + ey * c)
        elif f[0] == "D":
            # Element information as text: QGraphicsTextItem, position = top left corner incl. 4 px margin, rotated
            # about this corner - the same calculation as text_auf_blatt (free texts), so the text stands where the
            # fixed shape stood. The alignment is kept (QET holds the edge or centre when the value changes).
            (x, y), t, h, ang, ausr, info_ = f[1], f[2], f[3], f[4], f[5], f[6]
            px, pt = schrift_px(h), schrift_pt(h)
            spalte = ((ausr or 7) - 1) % 3
            X, Y = P(x, y)
            w = breite_px(t, px)
            lx = -w * (0, 0.5, 1)[spalte] - QET_RAND
            ly = grundlinie_px(h, ausr) - QET_RAND - px
            r = -ang
            c, s_ = math.cos(r), math.sin(r)
            tx, ty = X + lx * c - ly * s_, Y + lx * s_ + ly * c
            for ex, ey in ((QET_RAND, QET_RAND), (QET_RAND + w, QET_RAND + 1.3 * px)):
                xs.append(tx + ex * c - ey * s_)
                ys.append(ty + ex * s_ + ey * c)
            halign = ("AlignLeft", "AlignHCenter", "AlignRight")[spalte]
            u_d = uuid.uuid5(uuid.NAMESPACE_URL, f"{name}/info/{info_}/{len(dyn)}")
            if info_ == "label":
                mit_label = True
            dyn.append(f'<dynamic_text x="{_f(tx)}" y="{_f(ty)}" z="3" text_width="-1" Halignment="{halign}" '
                       f'Valignment="AlignTop" frame="false" rotation="{_f(-math.degrees(ang) % 360)}" '
                       f'keep_visual_rotation="false" text_from="ElementInfo" uuid="{{{u_d}}}" '
                       f'font="{schrift(pt, _stil(f))}"><text>{html.escape(t)}</text>'
                       f'<info_name>{html.escape(info_)}</info_name></dynamic_text>')
    for i, (x, y, r) in enumerate(anschluesse):
        X, Y = P(x, y)
        u = uuid.uuid5(uuid.NAMESPACE_URL, f"{name}/{i}")
        nm = html.escape(namen[i] if namen and i < len(namen) else str(i + 1), quote=True)
        teile.append(f'<terminal uuid="{{{u}}}" name="{nm}" x="{_f(X)}" y="{_f(Y)}" '
                     f'orientation="{RICHTUNG.get(r, "s")}" type="Generic"/>')
    x0, x1 = math.floor(min(xs) / 10) * 10 - 10, math.ceil(max(xs) / 10) * 10 + 10
    y0, y1 = math.floor(min(ys) / 10) * 10 - 10, math.ceil(max(ys) / 10) * 10 + 10
    u = uuid.uuid5(uuid.NAMESPACE_URL, name)
    lab = uuid.uuid5(uuid.NAMESPACE_URL, name + "/label")
    ei = ""
    if infos:
        ei = ("    <elementInformations>" + "".join(
            f'<elementInformation name="{html.escape(k_, quote=True)}" show="1">{html.escape(str(v_))}'
            '</elementInformation>' for k_, v_ in infos.items()) + "</elementInformations>\n")
    label_dyn = "" if mit_label else (
        f'\n        <dynamic_text x="{x0 + 2}" y="{y0 - 2}" z="3" text_width="-1" Halignment="AlignLeft" '
        f'Valignment="AlignTop" frame="false" rotation="0" keep_visual_rotation="false" text_from="ElementInfo" '
        f'uuid="{{{lab}}}" font="{SCHRIFT},7,-1,5,50,0,0,0,0,0,Regular"><text></text>'
        f'<info_name>label</info_name></dynamic_text>')
    return (f'<definition version="0.100.0" type="element" link_type="simple" width="{x1 - x0}" height="{y1 - y0}" '
            f'hotspot_x="{-x0}" hotspot_y="{-y0}">\n'
            f'    <uuid uuid="{{{u}}}"/>\n    <names>\n        <name lang="de">{html.escape(name)}</name>\n'
            f'        <name lang="en">{html.escape(name)}</name>\n    </names>\n' + ei +
            f'    <informations>{html.escape(beschreibung)}</informations>\n    <description>\n        '
            + "\n        ".join(teile + dyn) + label_dyn +
            f'\n    </description>\n</definition>\n')


# --- Output as QET shapes/texts on the folio (page graphics) ------------------------------------------

def _px(x, y):
    return X0 + x * K, (H_MM - y) * K


def _shape(typ, pts, gestrichelt=False, geschlossen=False, gefuellt=False, fb=None, breite=None):
    """breite: EPLAN line width (mm) -> pen width in scene px (K px per mm); without a width 1 px."""
    stil = {"normal": "SolidLine", "dashdotted": "DashDotLine", "dotted": "DotLine"}.get(strichart(gestrichelt), "DashLine")
    pen = f'<pen style="{stil}" color="{fb or "#000000"}" widthF="{_f(max(0.3, breite * K)) if breite else 1}"/>'
    brush = f'<brush style="{"SolidPattern" if gefuellt else "NoBrush"}" color="{fb or "#000000"}"/>'
    if typ == "Polygon":
        punkte = "".join(f'<point x="{_f(x)}" y="{_f(y)}"/>' for x, y in pts)
        return (f'<shape uuid="{{{uuid.uuid4()}}}" type="Polygon" is_movable="0" closed="{int(geschlossen)}" z="1">'
                f'{pen}{brush}<points>{punkte}</points></shape>')
    (x1, y1), (x2, y2) = pts
    return (f'<shape uuid="{{{uuid.uuid4()}}}" type="{typ}" is_movable="0" closed="0" x1="{_f(x1)}" y1="{_f(y1)}" '
            f'x2="{_f(x2)}" y2="{_f(y2)}" z="1">{pen}{brush}</shape>')


def _bogen_punkte(c, r, a0, a1, n=None):
    span = (a1 - a0) % (2 * math.pi) or 2 * math.pi
    n = n or max(6, int(span / (math.pi / 16)))
    return [(c[0] + r * math.cos(a0 + span * k / n), c[1] + r * math.sin(a0 + span * k / n)) for k in range(n + 1)]


def _input(t, x, y, pt, ang=0.0, fb=None, stil=None):
    font = schrift(pt, stil)
    # QET reads the text as HTML, which collapses spaces: leading spaces and runs of spaces of the archive text
    # (e.g. "     .0" indented below "=S1" in a legend) become non-breaking spaces of the same width
    t = re.sub(r"^ +| {2,}", lambda m: "\u00a0" * len(m.group()), t, flags=re.M)
    inhalt = html.escape(t).replace("\n", "<br/>")
    if fb:                                  # <input> has no colour attribute; QET reads the text as HTML (setHtml)
        inhalt = f'<font color="{fb}">{inhalt}</font>'
    return (f'<input uuid="{{{uuid.uuid4()}}}" x="{_f(x)}" y="{_f(y)}" rotation="{_f(-math.degrees(ang) % 360)}" '
            f'font="{font}" text="{html.escape(inhalt, quote=True)}"/>')


def text_auf_blatt(t, anker, h_mm, ang, ausr, dx=0.0, dy=0.0, fb=None, stil=None):
    """Free text at an EPLAN anchor (mm) with alignment -> one <input> per line. EPLAN aligns the FIRST line,
    further lines follow downwards at 1.5 x font height (EPLAN: cell height of the font = 1.5 x text height);
    each line is aligned left/centre/right on its own.
    QET's text field: 4 px margin, baseline at y + 4 + ascent (measured)."""
    px, pt = schrift_px(h_mm), schrift_pt(h_mm)
    zeilen = t.split("\n")
    spalte = ((ausr or 7) - 1) % 3
    ax, ay = _px(anker[0] + dx, anker[1] + dy)
    ly0 = grundlinie_px(h_mm, ausr) - QET_RAND - px
    # Multi-line: the alignment applies to the whole text block (n cells of 1.5 h) - top/baseline: first line at the
    # anchor, middle: block centred, bottom: last line at the anchor (lines 2..n count half each for 4-6, fully
    # above the anchor for 7-9, else below; matches multi-line texts in EPLAN's PDF output)
    a_ = ausr or 7
    if a_ in (4, 5, 6, 7, 8, 9) and len(zeilen) > 1:
        ly0 -= (len(zeilen) - 1) * h_mm * ZELLE * K * (0.5 if a_ in (4, 5, 6) else 1.0)
    # rotated text (EPLAN angle counter-clockwise): compute the offset in the text system and rotate it along;
    # QET rotates a text field about its top left corner (clockwise positive, y down)
    r = -ang
    c, s_ = math.cos(r), math.sin(r)
    if PROTOKOLL is not None:
        PROTOKOLL.append(dict(KONTEXT, t=t, x=anker[0] + dx, y=anker[1] + dy, h=h_mm, ang=ang, ausr=ausr))
    aus = []
    for k, z in enumerate(zeilen):
        if not z.strip():
            continue
        lx = -breite_px(z, px) * (0, 0.5, 1)[spalte] - QET_RAND + AUSR_X.get(ausr, 0.0) * K
        ly = ly0 + k * h_mm * ZELLE * K          # line height = cell height 1.5 x text height
        aus.append(_input(z, ax + lx * c - ly * s_, ay + lx * s_ + ly * c, pt, ang, fb, stil))
    return "".join(aus)


def _fb(f, i):
    """Colour of a basic shape (last field from form(); missing for shapes of other origin -> black)."""
    return f[i] if len(f) > i and isinstance(f[i], str) else None


def blatt_xml(formen, versatz=(0.0, 0.0)):
    """Basic shapes (mm, absolute on the page) -> (shapes, inputs) as XML strings."""
    shapes, inputs = [], []
    ox, oy = versatz
    for f in formen:
        if f[0] == "L":
            a, b = _px(f[1][0] + ox, f[1][1] + oy), _px(f[2][0] + ox, f[2][1] + oy)
            if math.dist(a, b) > 0.2:
                shapes.append(_shape("Line", [a, b], f[3], fb=_fb(f, 4), breite=_stil(f).get("breite")))
        elif f[0] == "A":
            c, r = (f[1][0] + ox, f[1][1] + oy), f[2]
            if abs(f[4] - f[3]) < 1e-6:
                p1, p2 = _px(c[0] - r, c[1] + r), _px(c[0] + r, c[1] - r)
                shapes.append(_shape("Ellipse", [p1, p2], f[5], fb=_fb(f, 6), breite=_stil(f).get("breite")))
            else:
                shapes.append(_shape("Polygon", [_px(*q) for q in _bogen_punkte(c, r, f[3], f[4])], f[5],
                                     fb=_fb(f, 6), breite=_stil(f).get("breite")))
        elif f[0] == "P":
            pts = [_px(x + ox, y + oy) for x, y in f[1]]
            if f[2]:
                pts = pts[:-1]
            shapes.append(_shape("Polygon", pts, f[4], f[2], f[3], fb=_fb(f, 5), breite=_stil(f).get("breite")))
        elif f[0] == "T":
            inputs.append(text_auf_blatt(f[2], (f[1][0] + ox, f[1][1] + oy), f[3], f[4], f[5], fb=_fb(f, 6),
                                         stil=_stil(f)))
        elif f[0] == "R":                                    # rectangle with panel role (cabinet layout)
            a, b = _px(f[1][0] + ox, f[1][1] + oy), _px(f[2][0] + ox, f[2][1] + oy)
            p1 = (min(a[0], b[0]), min(a[1], b[1]))
            p2 = (max(a[0], b[0]), max(a[1], b[1]))
            attrs = " ".join(f'{k}="{html.escape(str(v), quote=True)}"' for k, v in f[3].items())
            shapes.append(_shape("Rectangle", [p1, p2]).replace("</shape>", f"<panel {attrs}/></shape>"))
    return shapes, inputs


BILDER_NICHT_EINGEBETTET = collections.Counter()      # file -> count (format not readable, for the report)


def bild_xml(datei, x0, y0, x1, y1, max_px=1200):
    """Fit a picture (Images folder of the archive) into the EPLAN rectangle (mm) -> <image> (base64).
    The original bytes are embedded (PNG, JPEG, GIF, BMP: QElectroTech reads them itself); the size comes from the
    file header (standard library). Other formats are not embedded and are counted in the report."""
    import base64
    import bildkopf
    try:
        roh = open(datei, "rb").read()
        groesse = bildkopf.groesse(roh)
    except OSError:
        groesse = None
    if not groesse or not groesse[0] or not groesse[1]:
        BILDER_NICHT_EINGEBETTET[os.path.basename(datei)] += 1
        return None
    breite, hoehe = groesse
    daten = base64.b64encode(roh).decode()
    links, oben = _px(min(x0, x1), max(y0, y1))
    rechts, unten = _px(max(x0, x1), min(y0, y1))
    skala = min((rechts - links) / breite, (unten - oben) / hoehe)
    # QET: position = top left corner of the UNscaled picture, scaling is about its centre
    x = (links + rechts) / 2 - breite / 2
    y = (oben + unten) / 2 - hoehe / 2
    return (f'<image uuid="{{{uuid.uuid4()}}}" x="{_f(x)}" y="{_f(y)}" z="0" rotation="0" size="{skala:.6f}" '
            f'is_movable="false">{daten}</image>')


def in_projekt_einfuegen(qet, je_blatt):
    """Write je_blatt: {folio_index: (shapes, inputs[, images])} into the saved .qet (after generation)."""
    s = open(qet, encoding="utf-8").read()
    teile = re.split(r"(<diagram [^>]*>)", s)
    folio = -1
    for k, teil in enumerate(teile):
        if teil.startswith("<diagram "):
            folio += 1
            continue
        if folio < 0 or folio not in je_blatt:
            continue
        shapes, inputs = je_blatt[folio][:2]
        bilder = je_blatt[folio][2] if len(je_blatt[folio]) > 2 else []
        ende = teil.find("</diagram>")
        kopf, rest = teil[:ende], teil[ende:]
        for tag, neu in (("shapes", shapes), ("inputs", inputs), ("images", bilder)):
            if not neu:
                continue
            # only the folio's container (indent 8), not the element's one of the same name (indent 16)
            m = re.search(r"\n {8}<" + tag + r"(/?)>", kopf)
            if m and m.group(1):
                kopf = kopf[:m.start()] + f"\n        <{tag}>" + "".join(neu) + f"</{tag}>" + kopf[m.end():]
            elif m:
                kopf = kopf[:m.end()] + "".join(neu) + kopf[m.end():]
            else:
                kopf += f"<{tag}>" + "".join(neu) + f"</{tag}>"
        teile[k] = kopf + rest
    open(qet, "w", encoding="utf-8").write("".join(teile))


def _verschoben_um(f, d):
    """Graphic primitive f moved by d (mm)."""
    def v(q):
        return (q[0] + d[0], q[1] + d[1])
    if f[0] == "L":
        return ("L", v(f[1]), v(f[2])) + tuple(f[3:])
    if f[0] == "P":
        return ("P", [v(q) for q in f[1]]) + tuple(f[2:])
    return (f[0], v(f[1])) + tuple(f[2:])


# --- Load libraries and page graphics -----------------------------------------------------------------

class Grafik:
    def __init__(self, x):
        self.x = x
        typen = _seed()
        self.sym, self.var, self.inst = {}, {}, {}
        self.libs = [b for b in BIBLIOTHEKEN if os.path.isdir(os.path.join(x, b))] + \
            sorted(d for d in os.listdir(x) if d.endswith(".sdb") and d not in BIBLIOTHEKEN)
        for lib in self.libs:
            self.sym[lib] = E.lesen(os.path.join(x, lib, "Symbol.eod"), typen)[0]
            self.var[lib] = E.lesen(os.path.join(x, lib, "Variant.eod"), typen)[0]
            inst = collections.defaultdict(list)
            for iid, (cls, p) in E.lesen(os.path.join(x, lib, "Instance.eod"), typen)[0].items():
                o = E.wert(p, 0xebf1) if p else None
                if o and o[0] == 45:
                    inst[o[1]].append((cls, p))
            self.inst[lib] = inst
        self.seite = E.lesen(os.path.join(x, "Instance.eod"), typen)[0]
        # graphic blocks (Block.eod, older archives: the box graphics of a macro); placed on the page by objects of
        # class 144 (ea69 = block, ef11/ed5a = position) - the block keeps its graphic objects itself (ea65)
        blk = os.path.join(x, "Block.eod")
        # A property type is not the same in every block object (the 2013 sample: 39 of 146 blocks, among them
        # the seven panel boxes of the fieldbus overview, only parse with the alternative types); known types are
        # tried first, so blocks readable before stay identical
        import eodlib
        vorher, eodlib.AUSWEICHTYPEN = eodlib.AUSWEICHTYPEN, True
        try:
            self.bloecke = E.lesen(blk, typen)[0] if os.path.exists(blk) else {}
        finally:
            eodlib.AUSWEICHTYPEN = vorher
        # evaluated placeholder texts (report pages, title page) and forms (name -> form ID)
        pht = os.path.join(x, "PlaceHolderText.eod")
        self.platzhalter = E.lesen(pht, typen)[0] if os.path.exists(pht) else {}
        frm = os.path.join(x, "Form.eod")
        self.formulare, self.normblaetter, self.formularsatz = {}, {}, {}
        if os.path.exists(frm):
            for fid, (cls, p) in E.lesen(frm, typen)[0].items():
                # ede6 is the name only for form records; other classes (e.g. 169) carry a property list there
                n = E.wert(p, 0xede6) if p else None
                if isinstance(n, str) and n:
                    # form = name + form type (ede5; EPLAN: file extension .fNN per type, the same name may exist in
                    # several types, e.g. KD_001 as cable overview 21 and enclosure legend 29); the page carries
                    # its type in ea8f, the report block in 61414
                    self.formulare.setdefault((n, E.wert(p, 0xede5)), fid)
                    self.formulare.setdefault(n, fid)
                    self.formularsatz[fid] = p
                    if cls == 21:                      # plot frame
                        self.normblaetter[n] = (fid, p)
        self.ausgeblendet = set()
        lay = os.path.join(x, "Layer.eod")
        if os.path.exists(lay):
            for _, (cls, p) in E.lesen(lay, typen)[0].items():
                if not p:
                    continue
                if (E.wert(p, 0xeff0) or "").upper() in ("HIDDEN", "VIS"):
                    self.ausgeblendet.add(E.wert(p, 0xeff2))
                # layer: efee = visible, efef = print, eff9 = locked (columns of EPLAN's layer management);
                # default visible/print = 1, only the deviation 0 is stored (the parser reads the bool byte 00 as
                # empty text). The print state is reproduced.
                fl = {q[0]: q[2] for q in p if q[0] == 0xefef}
                if 0xefef in fl and fl[0xefef] in ("", 0, False):
                    self.ausgeblendet.add(E.wert(p, 0xeff2))
                EBENEN[E.wert(p, 0xeff2)] = (E.wert(p, 0xee21) or 2.5, E.wert(p, 0xee26) or 7)
                EBENENFARBE[E.wert(p, 0xeff2)] = E.wert(p, 0xeff4)      # colour of the layer (see farbe())
                if isinstance(E.wert(p, 0xeff5), (int, float)):
                    EBENENBREITE[E.wert(p, 0xeff2)] = E.wert(p, 0xeff5)  # line width of the layer (mm)
        NICHT_GEDRUCKT.clear()
        NICHT_GEDRUCKT.update(self.ausgeblendet)
        # symbol number (eb52) -> record ID, variants per symbol
        self.nummer = {lib: {(E.wert(p, 0xeb52) or 0): sid for sid, (c, p) in self.sym[lib].items() if p}
                       for lib in self.libs}
        self.varianten = collections.defaultdict(dict)
        self.varianten_unlesbar = 0                     # Variant.eod records without a readable reference (skipped)
        for lib in self.libs:
            for vid, (c, p) in self.var[lib].items():
                s_ = E.wert(p, 0xed95) if p else None    # reference (class, symbol ID); else record not readable
                if isinstance(s_, tuple) and len(s_) > 1:
                    self.varianten[(lib, s_[1])][E.wert(p, 0xed96) or 0] = vid
                else:
                    self.varianten_unlesbar += 1
        self.zuordnung = {}

    def bibliotheken_zuordnen(self, funktionen):
        """Library index (ef4d) -> .sdb: the library whose symbol matches the function definition most
        often (determined per project; the order is not stored in the archive)."""
        treffer = collections.defaultdict(collections.Counter)
        for p in funktionen:
            idx, nr = E.wert(p, 0xef4d), E.wert(p, 0xef4e)
            if nr is None:
                continue
            fd = (E.wert(p, 0xefc5), E.wert(p, 0xefc6))
            for lib in self.libs:
                sid = self.nummer[lib].get(nr)
                if sid is None:
                    continue
                sp = self.sym[lib][sid][1]
                treffer[idx or 0][lib] += 1 + 5 * ((E.wert(sp, 0xefc5), E.wert(sp, 0xefc6)) == fd)
        for idx, c in treffer.items():
            self.zuordnung[idx] = c.most_common(1)[0][0]
        return self.zuordnung

    def variante(self, idx, nr, var):
        lib = self.zuordnung.get(idx or 0)
        if lib is None or nr is None:
            return None
        sid = self.nummer[lib].get(nr)
        if sid is None:
            return None
        vid = self.varianten[(lib, sid)].get(var or 0)
        if vid is None:
            return None
        return lib, sid, vid

    def symbolname(self, lib, sid):
        p = self.sym[lib][sid][1]
        return E.wert(p, 0xeb51) or str(sid)

    def anschluesse(self, lib, vid):
        """Connection points of the variant in order; without a position (edbe) the point lies at the
        insertion point (e.g. plug pins XBD/XSD). Without any point (device connection DC, core CDP):
        one point at the insertion point."""
        p = self.var[lib][vid][1] or []
        pts = []
        if E.wert(p, 0xedbe) or E.wert(p, 0xedbf):
            pts.append((E.wert(p, 0xedbe) or (0.0, 0.0), E.wert(p, 0xedbf) or 4))
        for o in E.objekte(p, 0xedbd):
            if E.wert(o, 0xedbe) or E.wert(o, 0xedbf):
                pts.append((E.wert(o, 0xedbe) or (0.0, 0.0), E.wert(o, 0xedbf) or 4))
        if not pts:
            pts = [((0.0, 0.0), 4)]
        return [(q[0], q[1], r) for q, r in pts]

    def hat_anschluesse(self, lib, vid):
        """True when the variant stores connection points (anschluesse() returns a stand-in otherwise)."""
        p = self.var[lib][vid][1] or []
        return bool(E.wert(p, 0xedbe) or E.wert(p, 0xedbf) or
                    any(E.wert(o, 0xedbe) or E.wert(o, 0xedbf) for o in E.objekte(p, 0xedbd)))

    def textlagen(self, lib, vid, ref=None):
        """Property texts of the variant: {(property, index): (x, y, h, angle, alignment)}; ref = properties
        of the placement (function) -> only the texts of its property arrangement (anordnung())."""
        return textlagen(self.var[lib][vid][1] or [], self.anordnung(lib, vid, ref) if ref else 0)

    def anordnung(self, lib, vid, ref, alternativ=False):
        """Chosen property arrangement of a placement (EPLAN help "Property arrangement"): ed78 & 0x7f,
        bit 7 = own texts on the function; without a value the default of the variant ed98 (ed99 when the project
        uses the alternative property arrangement), else the first arrangement of the symbol (smallest
        index 1..63 of property 16050). 0 = no choice (all texts)."""
        r = (E.wert(ref, 0xed78) or 0) & 0x7F
        if r:
            return r
        vp = self.var[lib][vid][1] or []
        r = E.wert(vp, 0xed99 if alternativ else 0xed98) or 0
        if r:
            return r
        sid = E.wert(vp, 0xed95)
        sp = (self.sym[lib].get(sid[1], (None, []))[1] or []) if isinstance(sid, tuple) else []
        idx = [i for k, i, _ in (E.wert(sp, 0xea6b) or []) if k == 16050 and 0 < i < 64]
        return min(idx) if idx else 0

    def formen(self, lib, vid):
        return [f for f in (form(c, p, self.ausgeblendet) for c, p in self.inst[lib].get(vid, [])) if f]

    # --- Macro groups (page Instance class 26): ebf1 = parent group or page ----------------------------
    def _eltern(self):
        if not hasattr(self, "_gruppe"):
            self._gruppe = {oid: E.wert(p, 0xebf1) for oid, (cls, p) in self.seite.items() if p and cls == 26}
        return self._gruppe

    def gruppen_kette(self, ref):
        """All macro groups (IDs) that contain an object with owner ref (ebf1), from inside to outside."""
        eltern, kette = self._eltern(), []
        while ref and ref[0] == 26 and ref[1] not in kette and len(kette) < 32:
            kette.append(ref[1])
            ref = eltern.get(ref[1])
        return kette

    def seitenformen(self, seite_id, ohne=(), nur=None):
        """Graphics of the page; ohne = macro groups whose graphics are left out; nur = only this group."""
        out = []
        for _, (cls, p) in self.seite.items():
            if p and E.wert(p, 0xebf2) == (4, seite_id):
                kette = self.gruppen_kette(E.wert(p, 0xebf1))
                if nur is not None and nur not in kette:
                    continue
                if ohne and any(g in ohne for g in kette):
                    continue
                if cls == 144:
                    out += self.blockformen(p)
                    continue
                f = form(cls, p, self.ausgeblendet)
                if f:
                    out.append(f)
        return out

    def blockformen(self, p, tiefe=0):
        """Graphics of a placed block (class 144): the objects of the block record (Block.eod, ea65) moved to the
        position of the placement. A block placed inside a block (an object of class 144 in its ea65 list, with its
        own block ea69 and position ef11/ed5a relative to the outer block) is drawn the same way (the DIP switches
        of the Beckhoff sample's terminal boxes: frame, "ON", "1..8", "Add:1")."""
        ref, lage = E.wert(p, 0xea69), None
        for o in E.objekte(p, 0xef11):
            lage = E.wert(o, 0xed5a) or lage
        blk = self.bloecke.get(ref[1]) if isinstance(ref, tuple) and len(ref) == 2 else None
        if not lage or not blk or not blk[1]:
            return []
        out = []
        for pid, t, o in blk[1]:
            if pid != 0xea65 or t != "obj" or not isinstance(o, tuple):
                continue
            if not isinstance(E.wert(o[1], 0xebfb), (int, type(None))):
                continue                     # object read with an alternative type that does not fit (no layer)
            if o[0] == 144:
                if tiefe < 8:
                    out += [_verschoben_um(f, lage) for f in self.blockformen(o[1], tiefe + 1)]
                continue
            try:
                f = form(o[0], o[1], self.ausgeblendet)
            except (TypeError, ValueError, IndexError):
                f = None                     # same: values of the wrong type, the object is left out
            if not f:
                continue
            out.append(_verschoben_um(f, lage))
        return out

    def masse(self, seite_id):
        """Dimensions (class 97): measuring points f141/f144, dimension line f147/f148, text f149 (value f14a, else
        the distance)."""
        out = []
        for _, (cls, p) in self.seite.items():
            if not p or cls != 97 or E.wert(p, 0xebf2) != (4, seite_id):
                continue
            a, b, c, d, t = (E.wert(p, k) for k in (0xf141, 0xf144, 0xf147, 0xf148, 0xf149))
            if not all(isinstance(q, tuple) for q in (a, b, c, d, t)):
                continue
            wert_ = E.wert(p, 0xf14a)
            if not wert_:
                wert_ = f"{math.dist(a, b) if abs(a[0] - b[0]) > 1e-6 and abs(a[1] - b[1]) > 1e-6 else abs(a[0] - b[0]) + abs(a[1] - b[1]):.1f}".rstrip("0").rstrip(".")
            wert_ = wert_.replace(".", ",")                       # German decimal comma as in EPLAN's printout
            fmt = (E.objekte(p, 0xf112) or [[]])[0]
            out += [("L", a, c, False), ("L", b, d, False), ("L", c, d, False),
                    ("T", t, wert_, 2.5, 0.0, E.wert(fmt, 0xee26) or 8)]
        return out

    def platzhaltertexte(self, seite_id):
        """Texts of a page evaluated by EPLAN (terminal diagram, cable, parts list contents ...). Lines of earlier
        report runs (same position as the valid line) are deleted D-ISAM records in PlaceHolderText.eod
        (status byte 0) and are already dropped when reading (autodetect.loeschmarke). The check for a missing group (owner ebf1 = class 3) no longer fires
        in the test projects after that; it stays as a guard for archives without a readable .eox."""
        out = []
        for _, (cls, p) in self.platzhalter.items():
            if p and E.wert(p, 0xebf2) == (4, seite_id) and E.wert(p, 0xec5f):
                b_ = E.wert(p, 0xebf1)
                if b_ and b_[0] == 3 and self.seite.get(b_[1], (None,))[0] != 3:
                    continue
                f = form(cls, p, self.ausgeblendet)
                if f:
                    out.append(f)
        return out

    def formulargrafik(self, name, ab_y=20.0):
        """Graphics of the form (table lines of a report page) without the title block area (QET title block).
        name = form name or (name, form type); without a matching type the first record of the name applies."""
        fid = self.formulare.get(name)
        if fid is None and isinstance(name, tuple):
            fid = self.formulare.get(name[0])
        if fid is None:
            return []
        out = []
        for _, (cls, p) in self.seite.items():
            if p and E.wert(p, 0xebf2) == (51, fid) and cls != 53:
                f = form(cls, p, self.ausgeblendet)
                if not f:
                    continue
                ys = [q[1] for q in (f[1] if f[0] == "P" else [f[1]] + ([f[2]] if f[0] == "L" else []))]
                if min(ys) >= ab_y:
                    out.append(f)
        return out

    def formularbilder(self, name, ab_y=20.0):
        """Pictures of the form (class 91, owner (51, id)), e.g. the company logo of the title page
        (an $(IMG) picture in the title page form) -> [(x0, y0, x1, y1, file)]."""
        fid = self.formulare.get(name)
        if fid is None and isinstance(name, tuple):
            fid = self.formulare.get(name[0])
        if fid is None:
            return []
        out = []
        for _, (cls, p) in self.seite.items():
            if not p or cls != 91 or E.wert(p, 0xebf2) != (51, fid) or E.wert(p, 0xebf6) == 1 \
                    or E.wert(p, 0xebfb) in self.ausgeblendet:
                continue
            a, b = E.wert(p, 0xf0d3), E.wert(p, 0xf0d4)
            datei = self.bilddatei(E.wert(p, 0xf0e7) or "")
            if a and b and datei and min(a[1], b[1]) >= ab_y:
                out.append((a[0], a[1], b[0], b[1], datei))
        return out

    def formularplatzhalter(self, name, ab_y=20.0):
        """Placeholders of the form itself (Instance.eod class 53, owner (51, id)) - header lines, form name,
        editor/date, page and project properties; EPLAN stores no evaluated text for them
        (PlaceHolderText.eod holds only line contents). -> (name, kv, [(prop, idx, source, pos, h, angle, align)])
        with kv = properties of the form (ea6b), source ee17: 4 page, 14 project, 51 form."""
        fid = self.formulare.get(name)
        if fid is None and isinstance(name, tuple):
            fid = self.formulare.get(name[0])
        if fid is None:
            return None
        p = self.formularsatz.get(fid) or []
        kv = {k: v for k, _, v in (E.wert(p, 0xea6b) or [])}
        out = []
        for _, (cls, q) in self.seite.items():
            if not q or cls != 53 or E.wert(q, 0xebf2) != (51, fid) or E.wert(q, 0xebf6) == 1                     or E.wert(q, 0xebfb) in self.ausgeblendet:
                continue
            lage = E.wert(q, 0xec55) or (0.0, 0.0)
            if lage[1] < ab_y:
                continue
            fmt = (E.objekte(q, 0xec59) or [[]])[0]
            eb = EBENEN.get(E.wert(q, 0xebfb), (2.5, 7))
            out.append((E.wert(q, 0xed63), E.wert(q, 0xed64) or 0, E.wert(q, 0xee17), lage,
                        E.wert(fmt, 0xee21) or eb[0], E.wert(fmt, 0xee22) or 0.0, E.wert(fmt, 0xee26) or eb[1]))
        return E.wert(p, 0xede6), kv, out

    def normblatt(self, name):
        """Plot frame (Form.eod class 21) from its own graphic objects (Instance.eod, owner (21, id)):
        formen = lines/rectangles/fixed texts; bilder = [(x0, y0, x1, y1, file)]; platzhalter = property texts
        (class 53: ed63 property, ed64 index, ee17 source 4 page / 14 project / 53 column, ec55 position,
        ec59 format); spalten = (x0, [widths]) from the number array 81 03 (X 21509) and eb67; kv = ea6b
        (12025 start value of columns, 12029 digits, 12060 contact image spacing ...)."""
        if name not in self.normblaetter:
            return None
        fid, p = self.normblaetter[name]
        breiten = next((q[2][2] for q in p if q[0] == 0x0381 and q[2][0] == 21509), [])
        if not breiten:
            # older archives (2013): one field eb65 (double) per column instead of the number array
            breiten = [q[2] for q in p if q[0] == 0xeb65 and isinstance(q[2], float)]
        ursprung = E.wert(p, 0xeb67)
        x0 = ursprung[0] if isinstance(ursprung, tuple) else 0.0
        kv = {k: v for k, _, v in (E.wert(p, 0xea6b) or [])}
        kv_i = {(k, i): v for k, i, v in (E.wert(p, 0xea6b) or [])}
        formen, bilder, platzhalter = [], [], []
        for _, (cls, q) in self.seite.items():
            if not q or E.wert(q, 0xebf2) != (21, fid) or E.wert(q, 0xebf6) == 1 \
                    or E.wert(q, 0xebfb) in self.ausgeblendet:
                continue
            if cls == 53:
                fmt = (E.objekte(q, 0xec59) or [[]])[0]
                eb = EBENEN.get(E.wert(q, 0xebfb), (2.5, 7))
                platzhalter.append((E.wert(q, 0xed63), E.wert(q, 0xed64) or 0, E.wert(q, 0xee17),
                                    E.wert(q, 0xec55) or (0.0, 0.0), E.wert(fmt, 0xee21) or eb[0],
                                    E.wert(fmt, 0xee22) or 0.0, E.wert(fmt, 0xee26) or eb[1]))
            elif cls == 91:
                a, b, n = E.wert(q, 0xf0d3), E.wert(q, 0xf0d4), E.wert(q, 0xf0e7) or ""
                datei = self.bilddatei(n)
                if a and b and datei:
                    bilder.append((a[0], a[1], b[0], b[1], datei))
            else:
                f = form(cls, q, self.ausgeblendet)
                if f:
                    formen.append(f)
        return {"formen": formen, "bilder": bilder, "platzhalter": platzhalter, "spalten": (x0, breiten), "kv": kv,
                "kv_i": kv_i}

    def bilddatei(self, n):
        """Picture path f0e7 ("$(IMG)\\a.png", "$(MD_IMG)\\sub\\b.png") -> file in the Images folder of the archive.
        Read from the archives: $(IMG) files without a subfolder lie directly in Images; the archive puts everything
        else into folders "<hex>" or "M<hex>" (same hex name = same source folder, e.g. the $(MD_IMG) root is
        always bc146770). The hash function is not known, so the mapping (variable, subfolder) -> hex comes from the
        files themselves: the only hex name under which all pictures of this folder lie. Else None (counted)."""
        img = os.path.join(self.x, "Images")
        if not hasattr(self, "_bildordner"):
            self.bilder_fehlend = collections.Counter()
            gruppen = collections.defaultdict(set)
            for _, (cls, p) in self.seite.items():
                m = re.match(r"^\$\(?([A-Z_]*IMG)\)?[\\/](.*)$", (E.wert(p, 0xf0e7) or "") if p and cls == 91 else "",
                             re.I)                      # Windows path: case does not matter ("$(md_img)\pxc")
                if m:
                    *sub, f = re.split(r"[\\/]", m.group(2))
                    gruppen[(m.group(1).upper(), "\\".join(sub).lower())].add(f)
            hexe = {d[1:] if d.startswith("M") else d for d in (os.listdir(img) if os.path.isdir(img) else [])
                    if os.path.isdir(os.path.join(img, d))}
            self._bildordner = {}
            for g, fs in gruppen.items():
                k = [h for h in hexe if all(os.path.exists(os.path.join(img, "M" + h, f))
                                            or os.path.exists(os.path.join(img, h, f)) for f in fs)]
                def inhalt(h, f):
                    for v in ("M" + h, h):
                        if os.path.exists(os.path.join(img, v, f)):
                            return open(os.path.join(img, v, f), "rb").read()
                # several folders are unambiguous only if the pictures in them are byte-identical (archive duplicates)
                if len(k) == 1 or (k and all(len({inhalt(h, f) for h in k}) == 1 for f in fs)):
                    self._bildordner[g] = sorted(k)[0]
        # "$IMG\file" without brackets (older spelling, e.g. cabinet layout and form) = "$(IMG)\file"
        m = re.match(r"^\$\(?([A-Z_]*IMG)\)?[\\/](.*)$", n or "", re.I)
        if not m:
            self.bilder_fehlend[n or "(leer)"] += 1
            return None
        *sub, f = re.split(r"[\\/]", m.group(2))
        if m.group(1).upper() == "IMG" and not sub and os.path.exists(os.path.join(img, f)):
            return os.path.join(img, f)
        h = self._bildordner.get((m.group(1).upper(), "\\".join(sub).lower()))
        for v in (("M" + h, h) if h else ()):
            if os.path.exists(os.path.join(img, v, f)):
                return os.path.join(img, v, f)
        self.bilder_fehlend[n] += 1
        return None

    def seitenbilder(self, seite_id):
        """Pictures (class 91) of a page: [(x0, y0, x1, y1, file)] with the file from <archive>/Images (bilddatei)."""
        out = []
        for _, (cls, p) in self.seite.items():
            if p and cls == 91 and E.wert(p, 0xebf2) == (4, seite_id):
                a, b = E.wert(p, 0xf0d3), E.wert(p, 0xf0d4)
                datei = self.bilddatei(E.wert(p, 0xf0e7))
                if a and b and datei:
                    out.append((a[0], a[1], b[0], b[1], datei))
        return out

    def seitensymbole(self, seite_id, ohne=(), nur=None):
        """Symbol placements without a function (class 42: corners, branches, special symbols) of a page."""
        out = []
        for _, (cls, p) in self.seite.items():
            if p and cls == 42 and E.wert(p, 0xebf2) == (4, seite_id):
                kette = self.gruppen_kette(E.wert(p, 0xebf1))
                if (nur is not None and nur not in kette) or (ohne and any(g in ohne for g in kette)):
                    continue
                lage = None
                for o in E.objekte(p, 0xef11):
                    lage = E.wert(o, 0xed5a) or lage
                if lage:
                    out.append((E.wert(p, 0xef4d), E.wert(p, 0xef4e), E.wert(p, 0xef4f), lage))
        return out


# Tahoma: ascent/descent 2049/423 of 2472 units of the cell (font file tahoma.ttf, hhea)
TAHOMA_OBEN = 2049 / 2472


def zeilenanteile(ausr, zeile):
    """(above, below) the anchor for a text block of height zeile (EPLAN alignment 1-12): top 0/zeile,
    middle half each, bottom zeile/0, baseline ascent/descent of the font."""
    a = (ausr or 7)
    if a in (1, 2, 3):
        return 0.0, zeile
    if a in (4, 5, 6):
        return zeile / 2, zeile / 2
    if a in (7, 8, 9):
        return zeile, 0.0
    return zeile * TAHOMA_OBEN, zeile * (1 - TAHOMA_OBEN)


def umbrechen(text, breite, h):
    """Line wrapping at a fixed width like EPLAN (wrap mode ee25 & 0x70 = 0x10, EPLAN help "Text frame"): per
    paragraph (line break); no wrap if text height x 5 x character count < width or the line fits; else the line
    breaks at the last word separator (space, ";", whitespace; not the non-breaking space) up to which the text
    fits into the width, at least at the first one; a white-space separator is dropped, a ";" stays at the end of
    its line (list of values, cable overview). Words are not split.
    Advance width = Tahoma hmtx x em 1.243 x h (matches the line breaks in EPLAN's PDF output)."""
    px = h * TAHOMA_EM

    def trenner(c):
        return c != "\u00a0" and (c in " ;" or c.isspace())
    aus = []
    for absatz in text.split("\n"):
        zeilen, rest = [], absatz
        while rest and h * 5 * len(rest) >= breite and breite_px(rest, px) > breite:
            pos = [i for i, c in enumerate(rest) if trenner(c)]
            if not pos:
                break
            passt = [i for i in pos if breite_px(rest[:i + (rest[i] == ";")], px) <= breite]
            i = passt[-1] if passt else pos[0]
            zeilen.append(rest[:i + 1] if rest[i] == ";" else rest[:i])
            rest = rest[i + 1:].lstrip(" ") if rest[i] == ";" else rest[i + 1:]
        zeilen.append(rest)
        aus.append("\n".join(zeilen))
    return "\n".join(aus)


class Lagen(dict):
    """Text positions; .relation = {(property, index): ed65} - where the value comes from (EPLAN API
    PropertyPlacement.RelationType: 0 function, 20064 main function, 20190 part reference, 20191 part, 20192/20193
    part reference/part of the main function, 20194/20195 connection part)."""
    relation = {}
    boxbreite = {}                     # (property, index) -> width of the alignment box (ee27, mm): wrapping
    boxart = {}                        # (property, index) -> ee25 (wrap mode & 0x70)
    stil = {}                          # (property, index) -> {"fett", "kursiv"} (textstil)
    eigene_texte = False               # the placement has text records of its own (even if none of them prints)


class Bezug(tuple):
    """(property, index) of the text a text is docked to; .richtung = EPLAN DockingStyle bits of the
    chain = DockingStyle of the start text: 16 = above, 8 = below, 32 right, 64 left."""
    richtung = 0


def _index(o):
    """Index of a property text. Part properties (22xxx): ed66 = which part (1-based), ed64 = index
    of the property (e.g. 22051 "Attributes" 1..n) -> encoded as part * 1000 + property index."""
    eig = E.wert(o, 0xed63) or 0
    if 22000 <= eig < 23000:
        return (E.wert(o, 0xed66) or 1) * 1000 + (E.wert(o, 0xed64) or 0)
    return E.wert(o, 0xed64) or E.wert(o, 0xed66) or 0


def textlagen(props, satz=0):
    """Property texts (ea65, class 53) -> {(property, index): (x, y, h, angle, alignment, at_terminal,
    stacked_on)}.
    - satz = chosen property arrangement of the placement (Grafik.anordnung): a text with ee18 != 0 applies only in
      this arrangement (visible if ee18 = 0, choice = 0 or ee18 = choice);
      texts without ee18 (mainly terminal texts) apply in every arrangement.
    - ec55 position, ec56 reference to another entry (65535 = none); reference WITHOUT its own position = EPLAN
      stacks the text one line above the reference text (empty texts take no line) -> stacked_on = (property, index);
      ec57 bit 2 only marks the reference (no hiding);
    - terminal texts (20028/20029, index = terminal, 1-based) lie relative to their connection point;
    - ee19 1/2 = position for horizontal/vertical path: the one for vertical paths (2) is taken."""
    roh, kasten = {}, None
    for o in E.objekte(props, 0xea65):
        eig = E.wert(o, 0xed63)
        konf = E.wert(o, 0xee18)
        if eig and satz and isinstance(konf, int) and konf and konf != satz:
            continue                     # text of another property arrangement
        if eig:
            roh[E.wert(o, 0xea64)] = o
        elif E.wert(o, 0xf0d3) and E.wert(o, 0xf0d4):          # box (class 89) of the device/card
            kasten = (E.wert(o, 0xf0d3), E.wert(o, 0xf0d4))
    if kasten is None:
        a, b = E.wert(props, 0xeb1e), E.wert(props, 0xeb1f)
        if a and b and max(abs(v) for v in (*a, *b)) < 1e6:
            kasten = (a, b)

    def anker(o):
        """ee1a = base point (EPLAN API ContextPropertyPlacement.Enums.BasePoint): 0 insertion point, 1 top left,
        2 top right, 3 bottom left, 4 bottom right, 5 top centre, 6 bottom centre, 7 middle left, 8 middle right,
        9 middle; 13-15 cable, 16 connection, 17 fixed Y position (without a box: insertion point)."""
        k = E.wert(o, 0xee1a)
        if not kasten or k not in range(1, 10):
            return 0.0, 0.0
        (xa, ya), (xb, yb) = kasten
        x0, x1, y0, y1 = min(xa, xb), max(xa, xb), min(ya, yb), max(ya, yb)
        xm, ym = (x0 + x1) / 2, (y0 + y1) / 2
        return {1: (x0, y1), 2: (x1, y1), 3: (x0, y0), 4: (x1, y0), 5: (xm, y1), 6: (xm, y0), 7: (x0, ym),
                8: (x1, ym), 9: (xm, ym)}[k]

    def angedockt(o):
        """ec57 bit 2 = the text is docked to its reference text (EPLAN API "IsDocked"): its own position ec55 does
        not apply, the text follows the reference text one line further - connection point descriptions 20029/20039
        as well (every text with DockingStyle bit 2 belongs to the text block)."""
        return bool((E.wert(o, 0xec57) or 0) & 2)

    def kettenrichtung(i):
        """Docking direction of a text chain = DockingStyle of the START text (without reference): 16 DockToTop ->
        docked texts above, 8 DockToBottom -> below, 32/64 right/left; without a direction bit 8 applies (for the
        start text). Matches EPLAN's PDF output (PLC channel 20211 ec57=20 -> above, cable 20005 ec57=4 -> below)."""
        for _ in range(12):
            bez_ = E.wert(roh[i], 0xec56)
            if not (bez_ and bez_[0] != 65535 and bez_[2] in roh):
                break
            i = bez_[2]
        return ((E.wert(roh[i], 0xec57) or 0) & 0x78) or 8

    def lage(i, tiefe=0):
        o = roh[i]
        x, y = E.wert(o, 0xec55) or (0.0, 0.0)
        bez = E.wert(o, 0xec56)
        if bez and bez[0] != 65535 and bez[2] in roh and tiefe < 8:
            bx, by, am = lage(bez[2], tiefe + 1)
            if angedockt(o):
                return bx, by, am                    # docked: stored position is stale, EPLAN stacks
            return x + bx, y + by, am
        ax, ay = anker(o)
        return x + ax, y + ay, E.wert(o, 0xed63) in (20028, 20029)
    lagen, relation, boxbreite, boxart, stil = {}, {}, {}, {}, {}
    for i, o in roh.items():
        eig_o = E.wert(o, 0xed63)
        if E.wert(o, 0xebf6) == 1 and not (EPLAN_BIS_2_2 and eig_o == 20300):
            # ebf6 = Placement.Visibility (EPLAN API): 1 invisible (0 visible, 2 by layer). Exception: an archive of
            # EPLAN up to 2.2 sets 1 on the cross-reference (20300) of every PLC connection, but EPLAN prints it
            # (Beckhoff sample: "=K1/3.5" below the card DT on all sensor pages)
            continue
        if E.wert(o, 0xebf6) in (None, 2) and E.wert(o, 0xebfb) in NICHT_GEDRUCKT and not any(
                (E.wert(q, 0xec56) or (65535,))[0] != 65535 and (E.wert(q, 0xec56) or (0, 0, None))[2] == i
                and E.wert(q, 0xebfb) not in NICHT_GEDRUCKT for q in roh.values()):
            # layer does not print (Layer.eod efef = 0), e.g. part documents 22149 ff.; kept only as the reference of
            # a printed text (a chain all on non-printing layers, e.g. a terminal strip definition, shows nothing)
            continue
        eig, pfad = E.wert(o, 0xed63), E.wert(o, 0xee19)
        idx = _index(o)
        alt = lagen.get((eig, idx))
        if alt and pfad == 1 and alt[-1] != 1:
            continue
        fmt = (E.objekte(o, 0xec59) or [[]])[0]
        x, y, am = lage(i)
        eb = EBENEN.get(E.wert(o, 0xebfb), (2.5, None))              # layer default if the text has none
        bez, auf = E.wert(o, 0xec56), None
        if bez and bez[0] != 65535 and bez[2] in roh and (E.wert(o, 0xec55) is None or angedockt(o)):
            po = roh[bez[2]]
            auf = Bezug((E.wert(po, 0xed63), _index(po)))
            auf.richtung = kettenrichtung(i)
        if E.wert(o, 0xed65):
            relation[(eig, idx)] = E.wert(o, 0xed65)
        if any(textstil(fmt).values()):
            stil[(eig, idx)] = textstil(fmt)
        if E.wert(fmt, 0xee27):
            boxbreite[(eig, idx)] = E.wert(fmt, 0xee27)
            boxart[(eig, idx)] = E.wert(fmt, 0xee25) or 0
        lagen[(eig, idx)] = (x, y, E.wert(fmt, 0xee21) or eb[0], E.wert(fmt, 0xee22) or 0.0,
                             E.wert(fmt, 0xee26) or eb[1], am, auf, pfad)
    aus = Lagen({k: v[:7] for k, v in lagen.items()})
    aus.eigene_texte = bool(roh)
    aus.relation = relation
    aus.boxbreite = boxbreite
    aus.boxart = boxart
    aus.stil = stil
    return aus
