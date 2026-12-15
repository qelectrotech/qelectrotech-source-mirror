"""Tests of the .epdz import (epdz_nach_qet.py) on an export archive made here, from nothing.

    python3 tools/eplan_import/eplan_zw1/tests/test_epdz_nach_qet.py

The archive is built by make_export(): a manifest.db written with sqlite3 and two page SVGs drawn by hand --
a coil -K1 wired to a switch -S1 and to an interruption point on page 1, its partner, a contact of -K1 and a
lamp -H1 on page 2. No real EPLAN project is involved.

The unit tests need nothing else. The import itself needs a QElectroTech built with scripting: set
QET_BINARY to it (ctest does), or they are skipped. 7-Zip, when there is one, is used to pack the folder into
an .epdz once, so that the unpacking path is run too.
"""
import contextlib
import io
import os
import sqlite3
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import eplan_grafik as G      # noqa: E402
import epdz_nach_qet as E     # noqa: E402
import qet_backend            # noqa: E402

SVG_HEAD = ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
            'viewBox="0 0 420 297"><style>.P1{stroke-width:0.25;fill:none}.F1{font-size:2.2356px}</style>')
FRAME = ('<g><desc>Frame</desc><path class="P1" d="M5 5 L415 5 L415 292 L5 292 Z"/>'
         '<text class="F1" transform="translate(300 20) scale(1,-1)">Test frame</text></g>')

# page 1: -K1 coil (A1 top at (105,210), A2 bottom at (105,190)), -S1 switch (13 at (150,230), 14 at (150,210)
# left open), an interruption point at (105,170) whose jump target is the one on page 2
PAGE_1 = SVG_HEAD + FRAME + (
    '<g id="Id17_100"><title>-K1</title>'
    '<path class="P1" d="M105 210 L105 205"/><path class="P1" d="M100 205 L110 205 L110 195 L100 195 Z"/>'
    '<path class="P1" d="M105 195 L105 190"/>'
    '<text class="F1" transform="translate(112 202) scale(1,-1)">-K1</text>'
    '<text class="F1" transform="translate(106 209.5) scale(1,-1)">A1</text>'
    '<text class="F1" transform="translate(106 192.5) scale(1,-1)">A2</text></g>'
    '<g id="Id17_200"><title>-S1</title>'
    '<path class="P1" d="M150 230 L150 225 L146 217"/><path class="P1" d="M150 215 L150 210"/>'
    '<text class="F1" transform="translate(153 222) scale(1,-1)">-S1</text>'
    '<text class="F1" transform="translate(151 229.5) scale(1,-1)">13</text></g>'
    '<g id="Id70_300"><title>L1</title><a xlink:href="javascript:jump(\'Id70_300\',\'Id70_301\')">'
    '<path class="P1" d="M104 171 L105 169 L106 171"/></a></g>'
    # the conductors: up and across to -S1, down to the interruption point
    '<path class="P1" d="M105 210 L105 230 L150 230"/>'
    '<path class="P1" d="M105 190 L105 170"/>'
    '</svg>')

# page 2: the partner arrow at (50,250), the NO contact of -K1 (13 at (80,250), 14 at (80,235)), the lamp -H1
# (X1 at (100,222)); the conductor from the contact to the lamp bends with a short slant, as EPLAN draws a
# branch
PAGE_2 = SVG_HEAD + FRAME + (
    '<g id="Id70_301"><title>L1</title><path class="P1" d="M49 251 L51 250 L49 249"/></g>'
    '<g id="Id17_101"><title>-K1</title>'
    '<path class="P1" d="M80 250 L80 245 L76 238"/><path class="P1" d="M80 240 L80 235"/>'
    '<text class="F1" transform="translate(83 243) scale(1,-1)">-K1</text>'
    '<text class="F1" transform="translate(81 249.5) scale(1,-1)">13</text>'
    '<text class="F1" transform="translate(81 236.5) scale(1,-1)">14</text></g>'
    '<g id="Id17_103"><title>-H1</title>'
    '<path class="P1" d="M100 222 L100 218"/><circle class="P1" cx="100" cy="215" r="3"/></g>'
    '<path class="P1" d="M51 250 L80 250"/>'
    '<path class="P1" d="M80 235 L80 224 L82 222 L100 222"/>'
    '</svg>')


def make_export(folder):
    """Write an unpacked export archive into @p folder; -> folder."""
    pages = os.path.join(folder, "packages", "pages", "items", "pagesvg")
    spaces = os.path.join(folder, "packages", "installationspaces", "items", "installationspacee3d")
    os.makedirs(pages)
    os.makedirs(spaces)
    with open(os.path.join(pages, "1.svg"), "w", encoding="utf-8") as f:
        f.write(PAGE_1)
    with open(os.path.join(pages, "2.svg"), "w", encoding="utf-8") as f:
        f.write(PAGE_2)
    with open(os.path.join(spaces, "space.e3d"), "wb") as f:
        f.write(b"E3D test")
    db = sqlite3.connect(os.path.join(folder, "manifest.db"))
    db.executescript("""
        CREATE TABLE package (id INTEGER PRIMARY KEY, name TEXT, type TEXT);
        CREATE TABLE property (packageid INTEGER, propid INTEGER, propindex INTEGER, value TEXT);
        CREATE TABLE item (packageid INTEGER, locator TEXT);
        CREATE TABLE page_package (packageid INTEGER, name TEXT, ep1440 TEXT, ep1240 TEXT, ep1640 TEXT);
        CREATE TABLE function_package (packageid INTEGER);
        CREATE TABLE mergedconnection_package (packageid INTEGER);
        CREATE TABLE installationspace_package (packageid INTEGER, name TEXT);
    """)
    packages = [(1, "Test project", "project"), (2, "1", "page"), (3, "2", "page"),
                (10, "-K1", "function"), (11, "-K1", "function"), (12, "-S1", "function"),
                (13, "-H1", "function"), (14, "L1", "interruptionpoint"), (15, "L1", "interruptionpoint"),
                (20, "W1", "mergedconnection"), (21, "W2", "mergedconnection"),
                (22, "W3", "mergedconnection"), (30, "Cabinet", "installationspace")]
    db.executemany("INSERT INTO package VALUES (?, ?, ?)", packages)
    props = {
        2: {1140: "=A1", 1240: "+S1", 11000: "1", 11011: "Control"},
        3: {1140: "=A1", 1240: "+S1", 11000: "2", 11011: "Lamp"},
        10: {2000: "253/17/100/0", 20001: "-K1", 20006: "-K1", 20188: "200/1", 20122: "1", 20038: "A1;A2",
             20215: "-K1", 20026: "Coil", 20100: "SIE.3RT2015-1BB41", 20193: "Contactor"},
        11: {2000: "253/17/101/0", 20001: "-K1", 20006: "-K1", 20188: "201/1", 20038: "13;14", 20215: "-K1",
             20026: "NO contact"},
        12: {2000: "253/17/200/0", 20001: "-S1", 20006: "-S1", 20188: "201/1", 20038: "13;14", 20215: "-S1",
             20026: "Push button"},
        13: {2000: "253/17/103/0", 20001: "-H1", 20006: "-H1", 20188: "1300/1", 20038: "X1;X2", 20215: "-H1",
             20026: "Lamp"},
        14: {2000: "253/70/300/0"},
        15: {2000: "253/70/301/0"},
        # the two conductors differ in colour and potential: a master/slave link must not mind that
        20: {31019: "-K1:A1", 31020: "-S1:13", 31004: "BK", 31007: "1.5", 33003: "L1", 31003: "0.4 m"},
        21: {31019: "-K1:14", 31020: "-H1:X1", 31004: "BU", 31007: "0.75", 33003: "N"},
        # from -K1:A2 on page 1 over the interruption points to the contact -K1:13 on page 2
        22: {31019: "-K1:A2", 31020: "-K1:13", 31004: "RD", 31007: "2.5", 33003: "N2"},
    }
    for pid, values in props.items():
        db.executemany("INSERT INTO property VALUES (?, ?, 0, ?)", [(pid, k, v) for k, v in values.items()])
    db.executemany("INSERT INTO page_package VALUES (?, ?, ?, ?, ?)",
                   [(2, "1", "==A1", "+S1", "1"), (3, "2", "==A1", "+S1", "2")])
    db.executemany("INSERT INTO item VALUES (?, ?)",
                   [(2, "packages/pages/items/pagesvg/1.svg"), (3, "packages/pages/items/pagesvg/2.svg"),
                    (30, "packages/installationspaces/items/installationspacee3d/space.e3d")])
    db.executemany("INSERT INTO function_package VALUES (?)", [(10,), (11,), (12,), (13,)])
    db.executemany("INSERT INTO mergedconnection_package VALUES (?)", [(20,), (21,), (22,)])
    db.execute("INSERT INTO installationspace_package VALUES (30, 'Cabinet')")
    db.commit()
    db.close()
    return folder


class Geometry(unittest.TestCase):
    def test_path_commands(self):
        self.assertEqual(E.pfad("M0 0 L10 0 V5 H0 Z"), [([(0, 0), (10, 0), (10, 5), (0, 5), (0, 0)], True)])
        arc = E.pfad("M10 0 A10 10 0 0 1 -10 0")[0][0]
        self.assertEqual(arc[-1], (-10, 0))
        for x, y in arc:
            self.assertAlmostEqual(x * x + y * y, 100, delta=1e-6)

    def test_slanted_branch_becomes_a_corner(self):
        self.assertEqual(E.ecken([(80, 235), (80, 224), (82, 222), (100, 222)]), [(80, 222)])
        self.assertEqual(E.ecken([(96, 60), (96, 70), (98, 72), (98, 90)]), [(96, 72), (98, 72)])
        self.assertEqual(E.ecken([(0, 0), (0, 10), (10, 10)]), [(0, 10)])

    def test_nets_join_at_t_junctions_only(self):
        lines = [([(0, 0), (10, 0)], False, {}), ([(5, 0), (5, 5)], False, {}), ([(20, -5), (20, 5)], False, {}),
                 ([(15, 0), (25, 0)], False, {})]
        v = E.netze(lines)
        k = E._schluessel
        self.assertEqual(v.finde(k((0, 0))), v.finde(k((5, 5))))          # T junction
        self.assertNotEqual(v.finde(k((20, 5))), v.finde(k((25, 0))))     # crossing without a shared point

    def test_text_position_and_angle(self):
        (x, y), a = E._textlage("rotate(90 10 10) translate(20 10) scale(1,-1)")
        self.assertAlmostEqual(x, 10)
        self.assertAlmostEqual(y, 20)
        self.assertAlmostEqual(a, 1.5707963, places=6)

    def test_element_terminals_and_role(self):
        xml = G.with_role(G.element_xml("T", [("L", (0, 0), (0, 5), False, None, {})], [(0, 0, 1), (0, 5, 4)],
                                        names=["A1", "A2"]), ("master", "coil"))
        root = ET.fromstring(xml)
        self.assertEqual(root.get("link_type"), "master")
        self.assertEqual([t.get("name") for t in root.iter("terminal")], ["A1", "A2"])
        self.assertEqual([t.get("orientation") for t in root.iter("terminal")], ["n", "s"])

    def test_dash_dot_lines_stay_dash_dot(self):
        # dash patterns of EPLAN's export: shield, free dashed line, location box, dash-dot-dot line
        self.assertEqual(E.strichart("1.35,1.35"), "dashed")
        self.assertEqual(E.strichart("2,2"), "dashed")
        self.assertEqual(E.strichart("3.192,0.399,0.25,0.399"), "dashdotted")
        self.assertEqual(E.strichart("2,0.4,0.4,0.4,0.4,0.4"), "dashdotdotted")
        self.assertEqual(E._linienstil({"stroke-dasharray": "none"})["dashed"], False)
        box = E._form_linie([(0, 0), (10, 0), (10, 5)], False,
                            E._linienstil({"stroke-dasharray": "3.192,0.399,0.25,0.399"}))
        root = ET.fromstring(G.element_xml("T", [box], [(0, 0, 1)]))
        self.assertIn("line-style:dashdotted", root.find(".//polygon").get("style"))
        shapes, _ = G.folio_xml([box])
        self.assertIn('style="DashDotLine"', shapes[0])
        shapes, _ = G.folio_xml([E._form_linie([(0, 0), (10, 0)], False, E._linienstil({"stroke-dasharray": "2,2"}))])
        self.assertIn('style="DashLine"', shapes[0])

    def test_a_block_is_drawn_where_it_is_placed(self):
        # a block (a DXF drawing placed on the page) in its own coordinates, turned by 90 degrees and scaled by
        # 0.75 as in an EPLAN export; the page's outer group only turns y up and is left out
        with tempfile.TemporaryDirectory() as base:
            path = os.path.join(base, "page.svg")
            with open(path, "w", encoding="utf-8") as f:
                f.write(SVG_HEAD + '<g id="transformation" transform="matrix(1,0,0,-1,-0,297)">'
                        '<path class="P1" d="M1 2 H3"/>'
                        '<g transform="matrix(0 0.75 -0.75 0 300 100)"><desc>BlockReference</desc><g><desc>block'
                        '</desc><path class="P1" d="M4 -8 H8"/><circle class="P1" cx="0" cy="0" r="2"/>'
                        '<text class="F1" transform="translate(1 1) scale(1,-1)">T</text>'
                        '<image x="0" y="0" width="4" height="2"/></g></g>'
                        '<g transform="matrix(-0.5 0 0 0.5 50 50)"><image x="0" y="0" width="4" height="2"/></g>'
                        '</g></svg>')
            _, free, _ = E.seite_lesen(path)
        # line width and text height shrink with the block; an image under a turned block is left out, a
        # mirrored one keeps an ordered box
        self.assertAlmostEqual(free["linien"][1][2]["width"], 0.25 * 0.75)
        self.assertAlmostEqual(free["texte"][0]["hoehe"],
                               round(2.2356 * 0.75 * E.SCHRIFT_ZU_HOEHE * 20) / 20)
        self.assertEqual(free["bilder"], [("", 48.0, 50.0, 50.0, 51.0)])
        self.assertEqual(free["linien"][0][0], [(1.0, 2.0), (3.0, 2.0)])
        (a, b), _, _ = free["linien"][1]
        self.assertAlmostEqual(a[0], 306)
        self.assertAlmostEqual(a[1], 103)
        self.assertAlmostEqual(b[0], 306)
        self.assertAlmostEqual(b[1], 106)
        (c, r, _), = free["kreise"]
        self.assertEqual((c, r), ((300.0, 100.0), 1.5))

    def test_texts_keep_their_alignment(self):
        # EPLAN exports right-aligned and centred texts and texts on the baseline as they are aligned
        style = ('<style>text.F1{font-size:2.2356px;text-anchor:end;dominant-baseline:alphabetic}'
                 'text.F2{font-size:2.2356px;text-anchor:middle;dominant-baseline:alphabetic}'
                 'text.F3{font-size:2.2356px;text-anchor:start;dominant-baseline:text-before-edge}</style>')
        with tempfile.TemporaryDirectory() as base:
            path = os.path.join(base, "page.svg")
            with open(path, "w", encoding="utf-8") as f:
                f.write(SVG_HEAD + style + '<text class="F1" transform="translate(168 249.407) scale(1, -1)">X13'
                        '</text><text class="F2" transform="translate(24 288.45) scale(1, -1)">0</text>'
                        '<text class="F3" transform="translate(30 20) scale(1, -1)">A</text></svg>')
            _, free, _ = E.seite_lesen(path)
        self.assertEqual([t["ausrichtung"] for t in free["texte"]], [12, 11, 1])
        right, centre, top = (ET.fromstring(G.text_on_folio(t["text"], t["lage"], t["hoehe"], t["winkel"],
                                                            t["ausrichtung"])) for t in free["texte"])
        x_anchor, y_anchor = G._px(168, 249.407)
        # the right-aligned text ends at its anchor, its baseline lies on it: the text field (4 px margin)
        # starts a text width left of it and its top lies above it
        self.assertLess(float(right.get("x")), x_anchor - 10)
        self.assertLess(float(right.get("y")), y_anchor - 5)
        self.assertLess(float(centre.get("x")), G._px(24, 0)[0] - 4)
        self.assertAlmostEqual(float(top.get("x")), G._px(30, 0)[0] - G.QET_MARGIN, places=1)

    def test_texts_keep_their_size(self):
        # the export writes the em of a text: 3.105 for 2.5 mm, 2.2356 for 1.8 mm; the folio text gets that em
        # again (to the pixel)
        with tempfile.TemporaryDirectory() as base:
            path = os.path.join(base, "page.svg")
            with open(path, "w", encoding="utf-8") as f:
                f.write(SVG_HEAD + '<style>text.F2{font-size:3.105px}</style>'
                        '<text class="F2" transform="translate(30 20) scale(1, -1)">-K1</text>'
                        '<text class="F1" transform="translate(30 10) scale(1, -1)">13</text></svg>')
            _, free, _ = E.seite_lesen(path)
        self.assertEqual([t["hoehe"] for t in free["texte"]], [2.5, 1.8])
        for t, em in zip(free["texte"], (3.105, 2.2356)):
            self.assertLessEqual(abs(G.font_px(t["hoehe"]) - em * G.K), 0.5)

    def test_texts_keep_bold_italic_and_colour(self):
        # EPLAN exports the look of each text in the page's style: blue device tags, bold headings, italic and
        # underlined texts; black stays the default
        style = ('<style>text.F1{fill: rgb(0,0,255); font-size: 3.105px; font-weight: bold}'
                 'text.F2{fill: rgb(0,0,0); font-size: 3.105px; font-style: italic}'
                 'text.F3{fill: rgb(124,165,82); font-size: 2.2356px; text-decoration: underline}</style>')
        with tempfile.TemporaryDirectory() as base:
            path = os.path.join(base, "page.svg")
            with open(path, "w", encoding="utf-8") as f:
                f.write(SVG_HEAD + style + '<text class="F1" transform="translate(30 20) scale(1,-1)">-K1</text>'
                        '<text class="F2" transform="translate(30 30) scale(1,-1)">Note</text>'
                        '<text class="F3" transform="translate(30 40) scale(1,-1)">BK</text>'
                        '<text class="F1" transform="translate(30 50) scale(1,-1)">=A1</text></svg>')
            _, free, _ = E.seite_lesen(path)
        bold, italic, under, label = free["texte"]
        self.assertEqual((bold["farbe"], bold["stil"]), ("#0000ff", {"bold": True}))
        self.assertEqual((italic["farbe"], italic["stil"]), (None, {"italic": True}))
        self.assertEqual((under["farbe"], under["stil"]), ("#7ca552", {"underline": True}))

        def weight_italic_underline(font):
            return tuple(font.split(",")[4:7])
        # folio texts: font and HTML colour of the text field
        folio = [ET.fromstring(x) for x in E._blatttexte(free["texte"][:3])]
        self.assertEqual([weight_italic_underline(i.get("font")) for i in folio],
                         [("75", "0", "0"), ("50", "1", "0"), ("50", "0", "1")])
        self.assertIn('color="#0000ff"', folio[0].get("text"))
        self.assertNotIn("color", folio[1].get("text"))
        # element texts: fixed text and text from an information (the label)
        root = ET.fromstring(G.element_xml("T", [E._form_text(bold), E._form_text(label, info="label")],
                                           [(0, 0, 1)]))
        text, dyn = root.find(".//text"), root.find(".//dynamic_text")
        self.assertEqual(text.get("color"), "#0000ff")
        self.assertEqual(weight_italic_underline(text.get("font")), ("75", "0", "0"))
        self.assertEqual(dyn.findtext("color"), "#0000ff")
        self.assertEqual(weight_italic_underline(dyn.get("font")), ("75", "0", "0"))
        self.assertEqual((E.farbe("#00F"), E.farbe("none"), E.farbe("rgb(0, 0, 0)")), ("#0000ff", None, None))

    def test_png_size_without_pymupdf(self):
        png = b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x08\x00\x00\x00\x04"
        self.assertEqual(G._png_size(png), (8, 4))


class Reading(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.x = make_export(os.path.join(self.tmp.name, "x"))

    def tearDown(self):
        self.tmp.cleanup()

    def test_manifest(self):
        D = E.Daten(os.path.join(self.x, "manifest.db"))
        self.assertEqual([s["name"] for s in D.seiten], ["1", "2"])
        self.assertEqual(D.seiten[0]["titel"], "Control")
        self.assertEqual(D.funktion("17_100")[20001], "-K1")
        self.assertEqual(len(D.verbindungen), 3)
        self.assertEqual(D.verbindungen[0]["farbe"], "BK")
        rolle, _ = E._rollen(D, {"17_100", "17_101", "17_200", "17_103"})
        self.assertEqual(rolle["17_100"], ("master", "coil"))
        self.assertEqual(rolle["17_101"], ("slave", "NO", "simple"))
        self.assertNotIn("17_200", rolle)            # a switch with no main function of its tag

    def test_pages_in_the_order_of_the_archive(self):
        # EPLAN writes the pages in its page navigator order: the structure identifiers in the order of their
        # database (=GB1 before =E01), a main page before its sub-pages (1, 1.1, 2)
        db_path = os.path.join(self.tmp.name, "order.db")
        db = sqlite3.connect(db_path)
        db.executescript("""
            CREATE TABLE property (packageid INTEGER, propid INTEGER, propindex INTEGER, value TEXT);
            CREATE TABLE page_package (packageid INTEGER, name TEXT);
            CREATE TABLE function_package (packageid INTEGER);
            CREATE TABLE mergedconnection_package (packageid INTEGER);
        """)
        pages = [(5, "E01_1", "=E01", "1"), (2, "GB1_1", "=GB1", "1"), (4, "GB1_2", "=GB1", "2"),
                 (3, "GB1_1.1", "=GB1", "1.1")]
        db.executemany("INSERT INTO page_package VALUES (?, ?)", [(i, n) for i, n, _, _ in pages])
        for i, _, plant, nr in pages:
            db.executemany("INSERT INTO property VALUES (?, ?, 0, ?)", [(i, 1140, plant), (i, 11000, nr)])
        db.commit()
        db.close()
        D = E.Daten(db_path)
        self.assertEqual([s["name"] for s in D.seiten], ["GB1_1", "GB1_1.1", "GB1_2", "E01_1"])

    def test_connection_ends_with_a_plug_or_a_terminal_strip(self):
        idx = E._Index(list)
        idx["-A1:11"] = [("Id17_1", 0)]
        idx["-X1:2"] = [("Id17_2", 0)]
        idx.bmk = frozenset({"-A1", "-X1", "-X1:2", "-X1:21"})
        # a plug designation missing at the terminal: "-A1:11" stands for "-A1:I3:11"
        self.assertEqual(E._suche(idx, "-A1:I3:11"), [("Id17_1", 0)])
        # connection point 2 of terminal 21 of the strip -X1 is not terminal 2
        self.assertEqual(E._suche(idx, "-X1:21:2"), [])
        # a plug function -A1:X1 does not stop it: "-A1:11" is no function of its own
        idx.bmk = idx.bmk | {"-A1:X1"}
        self.assertEqual(E._suche(idx, "-A1:X1:11"), [("Id17_1", 0)])
        self.assertEqual(E.Daten(os.path.join(self.x, "manifest.db")).bmk, {"-K1", "-S1", "-H1"})

    def test_terminals_and_names(self):
        D = E.Daten(os.path.join(self.x, "manifest.db"))
        stat = __import__("collections").Counter()
        se = E.Seite(D.seiten[0], *E.seite_lesen(os.path.join(self.x, "packages", "pages", "items", "pagesvg",
                                                                "1.svg")), D, stat)
        se.namen(D.verbindungen)
        k1 = "Id17_100"
        names = {se.anschl[k1][i][0]: se.pins[(k1, i)] for i in range(len(se.anschl[k1]))}
        self.assertEqual(names, {(105.0, 210.0): "A1", (105.0, 190.0): "A2"})
        self.assertEqual([p for p, _ in se.anschl["Id70_300"]], [(105.0, 170.0)])
        edges = se.kanten(D.verbindungen)
        self.assertEqual(len(edges), 2)
        self.assertEqual(stat["verbindungen_aus_liste"], 1)
        self.assertEqual(se.weg((105.0, 210.0), (150.0, 230.0)), [(105.0, 210.0), (105.0, 230.0), (150.0, 230.0)])


class _Props:
    """Stands in for Daten: the properties of the functions by object identifier, no connection list."""

    def __init__(self, props=None):
        self.p = props or {}

    def funktion(self, oid):
        return self.p.get(oid, {})


def read_page(body, props=None, connections=()):
    """A page drawn by hand (SVG body, mm, y up) as the import reads it, terminal names given."""
    with tempfile.TemporaryDirectory() as base:
        path = os.path.join(base, "page.svg")
        with open(path, "w", encoding="utf-8") as f:
            f.write(SVG_HEAD + body + "</svg>")
        page = E.Seite({"name": "page"}, *E.seite_lesen(path), _Props(props),
                       __import__("collections").Counter())
    page.namen(list(connections))
    return page


class Conductors(unittest.TestCase):
    def test_a_closed_box_is_no_conductor(self):
        # two conductors from -A1 down to -B1; a box (a closed path) whose lower edge runs through both upper
        # terminals, as EPLAN draws a box around a card
        page = read_page(
            '<g id="Id17_1"><title>-A1</title><path class="P1" d="M10 30 L10 20"/>'
            '<path class="P1" d="M20 30 L20 20"/></g>'
            '<g id="Id17_2"><title>-B1</title><path class="P1" d="M10 0 L10 -5"/>'
            '<path class="P1" d="M20 0 L20 -5"/></g>'
            '<path class="P1" d="M10 20 L10 0"/><path class="P1" d="M20 20 L20 0"/>'
            '<path class="P1" d="M5 20 H25 V25 H5 Z"/>')
        pairs = {frozenset((page.anschl[a[0]][a[1]][0], page.anschl[b[0]][b[1]][0]))
                 for a, b, _ in page.kanten([])}
        self.assertEqual(pairs, {frozenset({(10.0, 20.0), (10.0, 0.0)}), frozenset({(20.0, 20.0), (20.0, 0.0)})})
        self.assertIn([(5.0, 20.0), (25.0, 20.0), (25.0, 25.0), (5.0, 25.0), (5.0, 20.0)],
                      [pts for pts, _, _ in page.grafik_linien()])

    def test_a_connection_point_on_the_outline_of_its_device(self):
        # a black box -A1 (its outline the first group) with the device connection point -A1:3 on its top edge,
        # wired up to -B1
        page = read_page(
            '<g id="Id17_1"><title>-A1</title><path class="P1" d="M0 0 H30 V20 H0 Z"/></g>'
            '<g id="Id17_2"><title>-A1:3</title><path class="P1" d="M14 18 H16 V20 H14 Z"/></g>'
            '<g id="Id17_3"><title>-B1</title><path class="P1" d="M15 30 L15 35"/></g>'
            '<path class="P1" d="M15 20 L15 30"/>',
            {"17_2": {20038: "3"}, "17_3": {20038: "1;2"}})
        self.assertEqual([(p, o, page.pins[("Id17_1", i)]) for i, (p, o) in enumerate(page.anschl["Id17_1"])],
                         [((15.0, 20.0), "17_2", "3")])

    def test_names_of_a_terminal_follow_the_connection_list(self):
        # a terminal -X1:1 with the connection points 1 and 2 shows only its number "1", here nearer the lower
        # point; the connection list joins -X1:1:1 to -A1 above and -X1:1:2 to -B1 below
        page = read_page(
            '<g id="Id17_10"><title>-X1:1</title><path class="P1" d="M50 29.25 V28"/>'
            '<circle class="P1" cx="50" cy="30" r="0.75"/><path class="P1" d="M50 32 V30.75"/>'
            '<text class="F1" transform="translate(51 29.5) scale(1, -1)">1</text></g>'
            '<g id="Id17_11"><title>-A1</title><path class="P1" d="M50 40 L50 45"/></g>'
            '<g id="Id17_12"><title>-B1</title><path class="P1" d="M50 20 L50 15"/></g>'
            '<path class="P1" d="M50 32 L50 40"/><path class="P1" d="M50 28 L50 20"/>',
            {"17_10": {20001: "-X1:1", 20006: "-X1", 20038: "1;2", 20030: "1"},
             "17_11": {20001: "-A1", 20006: "-A1", 20038: "A1"},
             "17_12": {20001: "-B1", 20006: "-B1", 20038: "B1"}},
            [{"von": "-X1:1:1", "nach": "-A1:A1"}, {"von": "-X1:1:2", "nach": "-B1:B1"}])
        names = {p: page.pins[("Id17_10", i)] for i, (p, _) in enumerate(page.anschl["Id17_10"])}
        self.assertEqual(names, {(50.0, 32.0): "1", (50.0, 28.0): "2"})

    def test_a_terminal_number_names_no_connection_point(self):
        # terminal -X2:2 (connection points "1;2") shows its number "2" beside its one drawn point; the
        # connection list joins its point 1 to -A1
        page = read_page(
            '<g id="Id17_20"><title>-X2:2</title><path class="P1" d="M50 29.25 V28"/>'
            '<circle class="P1" cx="50" cy="30" r="0.75"/>'
            '<text class="F1" transform="translate(51 29.5) scale(1, -1)">2</text></g>'
            '<g id="Id17_21"><title>-A1</title><path class="P1" d="M50 20 L50 15"/>'
            '<text class="F1" transform="translate(51 19.5) scale(1, -1)">A1</text></g>'
            '<path class="P1" d="M50 28 L50 20"/>',
            {"17_20": {20001: "-X2:2", 20006: "-X2", 20038: "1;2", 20030: "2"},
             "17_21": {20001: "-A1", 20006: "-A1", 20038: "A1"}},
            [{"von": "-A1:A1", "nach": "-X2:2:1"}])
        self.assertEqual([page.pins[("Id17_20", i)] for i in range(len(page.anschl["Id17_20"]))], ["1"])
        self.assertEqual([c["nach"] for _, _, c in page.kanten([{"von": "-A1:A1", "nach": "-X2:2:1"}])],
                         ["-X2:2:1"])

    def test_an_ambiguous_end_is_found_in_the_net_of_its_other_end(self):
        # a power supply -TB1 with two device connection points "-" of its plug OutDC, each with an outer and
        # an inner connection point; the inner ones are joined inside, the texts "-" stand nearer them. The
        # connection list wires -XD9:3 to "-TB1:OutDC:-": the outer point of the first one.
        page = read_page(
            '<g id="Id17_1"><title>-TB1</title><path class="P1" d="M10 12 H40 V30 H10 Z"/></g>'
            '<g id="Id17_2"><title>-TB1:-</title><path class="P1" d="M20 6 V9"/><path class="P1" d="M20 11 V12"/>'
            '<circle class="P1" cx="20" cy="10" r="1"/>'
            '<text class="F1" transform="translate(21 13.9) scale(1, -1)">-</text></g>'
            '<g id="Id17_3"><title>-TB1:-</title><path class="P1" d="M30 6 V9"/><path class="P1" d="M30 11 V12"/>'
            '<circle class="P1" cx="30" cy="10" r="1"/>'
            '<text class="F1" transform="translate(31 13.9) scale(1, -1)">-</text></g>'
            '<g id="Id17_9"><title>-XD9:3</title><path class="P1" d="M20 -5 V-10"/></g>'
            '<path class="P1" d="M20 6 V-5"/><path class="P1" d="M20 11 H30 V11"/>',
            {"17_1": {20001: "-TB1", 20006: "-TB1"},
             "17_2": {20001: "-TB1:-", 20006: "-TB1", 20038: "-"},
             "17_3": {20001: "-TB1:-", 20006: "-TB1", 20038: "-"},
             "17_9": {20001: "-XD9:3", 20006: "-XD9", 20038: "3"}},
            [{"von": "-XD9:3", "nach": "-TB1:OutDC:-"}])
        names = {p: page.pins[("Id17_1", i)] for i, (p, _) in enumerate(page.anschl["Id17_1"])}
        self.assertEqual(names[(20.0, 6.0)], "-")
        self.assertEqual(names[(20.0, 11.0)], "")
        listed = [(page.anschl[a[0]][a[1]][0], page.anschl[b[0]][b[1]][0]) for a, b, c in
                  page.kanten([{"von": "-XD9:3", "nach": "-TB1:OutDC:-"}]) if c]
        self.assertEqual(listed, [((20.0, -5.0), (20.0, 6.0))])

    def test_a_connection_point_without_designation(self):
        # the same power supply; the list names the conductor between the two inner points "-TB1:OutDC" ->
        # "-TB1:OutDC": no connection point, the inner points have no designation
        connections = [{"von": "-XD9:3", "nach": "-TB1:OutDC:-"}, {"von": "-TB1:OutDC", "nach": "-TB1:OutDC"}]
        page = read_page(
            '<g id="Id17_1"><title>-TB1</title><path class="P1" d="M10 12 H40 V30 H10 Z"/></g>'
            '<g id="Id17_2"><title>-TB1:-</title><path class="P1" d="M20 6 V9"/><path class="P1" d="M20 11 V12"/>'
            '<circle class="P1" cx="20" cy="10" r="1"/>'
            '<text class="F1" transform="translate(21 13.9) scale(1, -1)">-</text></g>'
            '<g id="Id17_3"><title>-TB1:-</title><path class="P1" d="M30 6 V9"/><path class="P1" d="M30 11 V12"/>'
            '<circle class="P1" cx="30" cy="10" r="1"/>'
            '<text class="F1" transform="translate(31 13.9) scale(1, -1)">-</text></g>'
            '<g id="Id17_9"><title>-XD9:3</title><path class="P1" d="M20 -5 V-10"/></g>'
            '<path class="P1" d="M20 6 V-5"/><path class="P1" d="M20 11 H30 V11"/>',
            {"17_1": {20001: "-TB1", 20006: "-TB1"},
             "17_2": {20001: "-TB1:-", 20006: "-TB1", 20038: "-"},
             "17_3": {20001: "-TB1:-", 20006: "-TB1", 20038: "-"},
             "17_9": {20001: "-XD9:3", 20006: "-XD9", 20038: "3"}},
            connections)
        names = {p: page.pins[("Id17_1", i)] for i, (p, _) in enumerate(page.anschl["Id17_1"])}
        self.assertEqual(names, {(20.0, 6.0): "-", (20.0, 11.0): "", (30.0, 11.0): ""})
        edges = {frozenset((page.anschl[a[0]][a[1]][0], page.anschl[b[0]][b[1]][0])): c and c["von"]
                 for a, b, c in page.kanten(connections)}
        self.assertEqual(edges, {frozenset({(20.0, -5.0), (20.0, 6.0)}): "-XD9:3",
                                 frozenset({(20.0, 11.0), (30.0, 11.0)}): "-TB1:OutDC"})

    def test_two_conductors_onto_one_stroke_are_one_terminal(self):
        # device connection point -TB2:13: its outer point (40,6) wired to -XD10, its inner stroke 11-12 reached
        # by two drawn connections from the contact inside the device (a symbol without function)
        page = read_page(
            '<g id="Id17_1"><title>-TB2</title><path class="P1" d="M30 12 H60 V30 H30 Z"/></g>'
            '<g id="Id17_2"><title>-TB2:13</title><path class="P1" d="M40 6 V9"/><path class="P1" d="M40 11 V12"/>'
            '<circle class="P1" cx="40" cy="10" r="1"/>'
            '<text class="F1" transform="translate(41 6.5) scale(1, -1)">13</text></g>'
            '<g id="Id17_5"><title>-TB2</title><path class="P1" d="M42 14 L44 16"/></g>'
            '<g id="Id17_9"><title>-XD10:5</title><path class="P1" d="M40 -5 V-10"/></g>'
            '<path class="P1" d="M40 6 V-5"/><path class="P1" d="M40 14 V11"/><path class="P1" d="M40 14 V12"/>'
            '<path class="P1" d="M40 14 H42"/>',
            {"17_1": {20001: "-TB2", 20006: "-TB2"},
             "17_2": {20001: "-TB2:13", 20006: "-TB2", 20038: "13"},
             "17_9": {20001: "-XD10:5", 20006: "-XD10", 20038: "5"}})
        edges = {frozenset((page.anschl[a[0]][a[1]][0], page.anschl[b[0]][b[1]][0])) for a, b, _ in page.kanten([])}
        self.assertNotIn(frozenset({(40.0, 11.0), (40.0, 12.0)}), edges)
        self.assertEqual(len([e for e in edges if (42.0, 14.0) in e]), 1)


def _binary():
    path = os.environ.get("QET_BINARY", "").strip()
    return path if path and os.path.isfile(path) else None


@unittest.skipUnless(_binary(), "QET_BINARY is not set: the import needs a QElectroTech built with scripting")
class Import(unittest.TestCase):
    """The whole import on the archive, through the headless QElectroTech."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        base = cls.tmp.name
        cls.collection = os.path.join(base, "collection")
        os.makedirs(cls.collection)
        cls.env = mock.patch.dict(os.environ, {
            "QET_ENABLE_SCRIPTING": "1",
            "QET_CUSTOM_ELEMENTS_DIR": cls.collection,
            # nothing of the user's own QElectroTech: no qet-assistant.json, no log, no working copies
            "QET_MCP_INFO_FILE": os.path.join(base, "no-assistant.json"),
            "QET_LOG_DISABLE": "1",
            "QET_WORKING_COPY_DIR": os.path.join(base, "working-copies")})
        cls.env.start()
        cls.x = make_export(os.path.join(base, "export"))
        cls.target = os.path.join(base, "out", "Test project.qet")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = E.main([os.path.join(base, "Test project.epdz"), cls.target, "--unpacked", cls.x])
        cls.output = out.getvalue()
        cls.code = code
        cls.root = ET.parse(cls.target).getroot() if os.path.isfile(cls.target) else None

    @classmethod
    def tearDownClass(cls):
        cls.env.stop()
        cls.tmp.cleanup()

    def folios(self):
        return self.root.findall("diagram")

    def test_done_and_progress(self):
        self.assertEqual(self.code, 0, self.output)
        self.assertIn("done: " + self.target, self.output)
        self.assertIn("PROGRESS 100 done", self.output)
        self.assertIsNotNone(self.root, self.output)

    def test_folios_and_title_block(self):
        folios = self.folios()
        self.assertEqual([f.get("title") for f in folios], ["Control", "Lamp"])
        self.assertEqual({f.get("plant") for f in folios}, {"A1"})
        self.assertEqual({f.get("locmach") for f in folios}, {"S1"})
        self.assertEqual({f.get("titleblocktemplate") for f in folios}, {"eplan_import_blank"})
        # EPLAN's frame brings its own column and row numbering: QElectroTech's headers are off
        self.assertEqual({f.get("displaycols") for f in folios}, {"false"})
        self.assertEqual({f.get("displayrows") for f in folios}, {"false"})
        names = [t.get("name") for t in self.root.iter("titleblocktemplate")]
        self.assertIn("eplan_import_blank", names)

    def test_parts_and_conductors(self):
        page1, page2 = self.folios()
        self.assertEqual(len(page1.find("elements")), 3)          # -K1, -S1, interruption point
        self.assertEqual(len(page2.find("elements")), 3)          # interruption point, -K1 contact, -H1
        self.assertEqual(len(page1.find("conductors")), 2, self.output)
        self.assertEqual(len(page2.find("conductors")), 2, self.output)
        labels = {e.findtext("elementInformations/elementInformation[@name='label']")
                  for f in self.folios() for e in f.find("elements")}
        self.assertTrue({"-K1", "-S1", "-H1"} <= labels, labels)
        # the parts are in the collection given for the run, and in the project
        made = [n for _, _, fs in os.walk(self.collection) for n in fs if n.endswith(".elmt")]
        self.assertGreaterEqual(len(made), 5)

    def test_conductor_follows_the_drawn_path(self):
        page1 = self.folios()[0]
        lengths = [float(s.get("length")) for c in page1.find("conductors") for s in c.iter("segment")
                   if s.get("orientation") == "horizontal"]
        self.assertTrue(any(abs(abs(v) - 45 * G.K) < 1.5 for v in lengths), lengths)
        props = {(c.get("conductor_color"), c.get("function")) for c in page1.find("conductors")}
        self.assertIn(("BK", "L1"), props)

    def test_a_connection_over_interruption_points(self):
        # no conductor of one page carries -K1:A2 -> -K1:13: both of its conductors end at an interruption
        # point; they get its values all the same
        props = [(f.get("title"), e.get("conductor_color"), e.get("conductor_section"), e.get("function"))
                 for f in self.folios() for e in f.find("conductors")]
        self.assertEqual([p[0] for p in props if p[1:] == ("RD", "2.5", "N2")], ["Control", "Lamp"], props)

    def test_master_slave_and_reports_linked(self):
        def links(folio):
            return {e.findtext("elementInformations/elementInformation[@name='label']") or e.get("type"):
                    len(list(e.iter("link_uuid"))) for e in folio.find("elements")}
        linked = sum(len(list(e.iter("link_uuid"))) for f in self.folios() for e in f.find("elements"))
        # coil <-> contact (2) and the two report arrows (2)
        self.assertEqual(linked, 4, (links(self.folios()[0]), links(self.folios()[1]), self.output))

    def test_lists_beside_the_project(self):
        base = os.path.splitext(self.target)[0]
        with open(base + "_devices.csv", encoding="utf-8-sig") as f:
            devices = f.read()
        self.assertIn("-K1;Coil;SIE.3RT2015-1BB41;Contactor", devices)
        with open(base + "_connections.csv", encoding="utf-8-sig") as f:
            self.assertIn("-K1:A1;-S1:13;L1;BK;1.5;0.4 m", f.read())
        self.assertTrue(os.path.isfile(os.path.join(base + "_3D", "space.e3d")))


@unittest.skipUnless(_binary() and qet_backend.seven_zip(), "needs QET_BINARY and a 7-Zip")
class PackedArchive(unittest.TestCase):
    """The archive as an .epdz file, unpacked by the program itself, the parts left out of the collection."""

    def test_packed(self):
        with tempfile.TemporaryDirectory() as base:
            collection = os.path.join(base, "collection")
            os.makedirs(collection)
            env = {"QET_ENABLE_SCRIPTING": "1", "QET_CUSTOM_ELEMENTS_DIR": collection,
                   "QET_MCP_INFO_FILE": os.path.join(base, "no-assistant.json"), "QET_LOG_DISABLE": "1",
                   "QET_WORKING_COPY_DIR": os.path.join(base, "working-copies")}
            x = make_export(os.path.join(base, "export"))
            epdz = os.path.join(base, "packed.epdz")
            subprocess.run([qet_backend.seven_zip(), "a", "-t7z", epdz, "."], cwd=x, check=True,
                           stdout=subprocess.DEVNULL)
            out = io.StringIO()
            with mock.patch.dict(os.environ, env), contextlib.redirect_stdout(out):
                code = E.main([epdz, "--no-collection"])
            self.assertEqual(code, 0, out.getvalue())
            self.assertTrue(os.path.isfile(os.path.join(base, "packed.qet")), out.getvalue())
            self.assertEqual([n for _, _, fs in os.walk(collection) for n in fs], [])
            self.assertFalse(os.path.isdir(os.path.join(base, "_epdz_import_packed")))
            self.assertTrue(os.path.isfile(os.path.join(base, "packed_import_report.txt")))


class PictureReferences(unittest.TestCase):
    """A page's pictures come only from inside the unpacked archive."""

    def test_inside_and_outside(self):
        with tempfile.TemporaryDirectory() as base:
            x = os.path.join(base, "x")
            pages = os.path.join(x, "packages", "pages", "items", "pagesvg")
            os.makedirs(os.path.join(pages, "img"))
            with open(os.path.join(pages, "img", "logo.png"), "wb") as f:
                f.write(b"png")
            with open(os.path.join(base, "outside.png"), "wb") as f:
                f.write(b"png")
            self.assertEqual(E._im_archiv(x, pages, "img/logo.png"),
                             os.path.realpath(os.path.join(pages, "img", "logo.png")))
            self.assertIsNotNone(E._im_archiv(x, pages, "../pagesvg/img/logo.png"))
            for href in (os.path.join(base, "outside.png"), "/etc/passwd", r"\\server\share\a.png",
                         "C:/a.png", "C:a.png", "../../../../../outside.png", "file:///etc/passwd",
                         "http://example.com/a.png", "data:image/png;base64,AAAA", ""):
                self.assertIsNone(E._im_archiv(x, pages, href), href)


class DamagedArchive(unittest.TestCase):
    """A damaged archive: what can be read comes, the rest is left out and counted, and a missing manifest
    says so."""

    def test_broken_paths_give_what_was_read(self):
        self.assertEqual(E.pfad("M 1 2 L 3 4 L"), [([(1.0, 2.0), (3.0, 4.0)], False)])
        self.assertEqual(E.pfad("M 1 2 L 3 4 M 5"), [([(1.0, 2.0), (3.0, 4.0)], False)])
        for d in ("M 10", "H 5", "5 5 M 1 1 2 2", "M 1 2 A 1 1 0 0", ""):
            self.assertEqual(E.pfad(d), [], d)

    def test_broken_shapes_and_pages_are_left_out(self):
        with tempfile.TemporaryDirectory() as base:
            x = make_export(os.path.join(base, "x"))
            pages = os.path.join(x, "packages", "pages", "items", "pagesvg")
            with open(os.path.join(pages, "1.svg"), "w", encoding="utf-8") as f:
                f.write(PAGE_1.replace("</svg>", '<circle class="P1" cx="1" cy="2"/><image x="a" width="3"/>'
                                                 '<path class="P1" d="H 5"/></svg>'))
            with open(os.path.join(pages, "2.svg"), "w", encoding="utf-8") as f:
                f.write(PAGE_2[:200])                       # cut off: no XML
            D = E.Daten(os.path.join(x, "manifest.db"))
            stat, left_out = __import__("collections").Counter(), __import__("collections").Counter()
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                read = [E.seite_laden(x, pages, s, D, stat, left_out) for s in D.seiten]
                # a page name of manifest.db leading out of the archive
                outside = E.seite_laden(x, pages, {"name": "../../../../../outside"}, D, stat, left_out)
            self.assertIsNotNone(read[0])
            self.assertEqual(len(read[0].anschl["Id17_100"]), 2)
            self.assertIsNone(read[1])
            self.assertIsNone(outside)
            self.assertEqual(left_out["seite_nicht_lesbar"], 2)
            self.assertIn("page 2 left out", out.getvalue())

    def test_no_manifest(self):
        with tempfile.TemporaryDirectory() as base:
            with self.assertRaisesRegex(RuntimeError, "no manifest.db"):
                E.Daten(os.path.join(base, "manifest.db"))
            with open(os.path.join(base, "manifest.db"), "wb") as f:
                f.write(b"not a database, " * 64)
            with self.assertRaisesRegex(RuntimeError, "cannot be read"):
                E.Daten(os.path.join(base, "manifest.db"))


STOP_PROBE = r"""
import subprocess, sys
sys.path.insert(0, sys.argv[1])
import epdz_nach_qet as E
E._stop_on_eof()
child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
if sys.argv[2] == "finish":
    child.kill()
    child.wait()
    print("done: probe", flush=True)
else:
    print("ready", flush=True)
    child.wait()
"""


class StopOnEof(unittest.TestCase):
    """--stop-on-eof: closing the input stops the run and its children (exit 3); a run that finishes while the
    input is still open ends cleanly (no "Fatal Python error" from the thread watching the input)."""

    def run_probe(self, mode):
        return subprocess.Popen([sys.executable, "-c", STOP_PROBE, os.path.dirname(HERE), mode],
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                text=True)

    def test_cancel(self):
        p = self.run_probe("cancel")
        self.assertEqual(p.stdout.readline().strip(), "ready")
        p.stdin.close()
        self.assertEqual(p.wait(15), 3)
        p.stdout.close()
        p.stderr.close()

    def test_finish_with_input_open(self):
        p = self.run_probe("finish")
        out = p.stdout.read()                      # the input stays open until the program has ended
        err = p.stderr.read()
        code = p.wait(30)
        for f in (p.stdin, p.stdout, p.stderr):
            f.close()
        self.assertEqual(code, 0, err)
        self.assertIn("done: probe", out)
        self.assertNotIn("Fatal Python error", err)


class CommandLine(unittest.TestCase):
    def test_default_target(self):
        self.assertEqual(E.standard_ziel(os.path.join("a", "Plan 1.epdz")),
                         os.path.abspath(os.path.join("a", "Plan 1.qet")))

    def test_check_names_what_is_missing(self):
        with mock.patch.dict(os.environ, {"QET_MCP": os.path.join(HERE, "missing.py")}), \
                mock.patch.object(qet_backend, "_MCP", None), \
                mock.patch.object(qet_backend, "mcp_path", lambda: None):
            ok, message = E.pruefen()
        self.assertFalse(ok)
        self.assertIn("qet_mcp.py", message)


if __name__ == "__main__":
    unittest.main()
