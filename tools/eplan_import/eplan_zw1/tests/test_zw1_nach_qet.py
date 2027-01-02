"""Tests of the import of EPLAN project archives (.zw1) that need no EPLAN data: the 7z reader on archives the
test writes itself, the refusal of archives without project data, and the readability check.

    python3 tools/eplan_import/eplan_zw1/tests/test_zw1_nach_qet.py

With ZW1_TEST_ARCHIVE naming a .zw1 and QET_BINARY a QElectroTech built with scripting, the archive is also
imported end to end.
"""
import collections
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from unittest import mock

HIER = os.path.dirname(os.path.abspath(__file__))
PROGRAMM = os.path.join(HIER, "..", "zw1_nach_qet.py")
sys.path[:0] = [os.path.join(HIER, "..", "zw1"), os.path.join(HIER, "..")]
import sieben_z        # noqa: E402
import zw1_nach_qet    # noqa: E402


def _zahl(n):
    """A 7z number (only the one-byte and two-byte forms the tests need)."""
    if n < 0x80:
        return bytes([n])
    assert n < 0x4000
    return bytes([0x80 | (n >> 8), n & 0xFF])


def sieben_z_archiv(pfad, dateien):
    """Write a 7z archive with the files {name: bytes}, one stored ("copy") folder per file."""
    namen = list(dateien)
    daten = [dateien[n] for n in namen]
    kopf = bytearray([0x01, 0x04])                                  # header, main streams info
    kopf += bytes([0x06]) + _zahl(0) + _zahl(len(daten)) + bytes([0x09])
    for d in daten:
        kopf += _zahl(len(d))
    kopf += bytes([0x00])
    kopf += bytes([0x07, 0x0B]) + _zahl(len(daten)) + bytes([0x00])
    for _ in daten:
        kopf += bytes([0x01, 0x01, 0x00])                           # one coder, id size 1, id 00 = copy
    kopf += bytes([0x0C])
    for d in daten:
        kopf += _zahl(len(d))
    kopf += bytes([0x0A, 0x01])                                     # CRCs of the folders, all defined
    for d in daten:
        kopf += struct.pack("<I", zlib.crc32(d))
    kopf += bytes([0x00, 0x00])                                     # end of unpack info, end of streams info
    name_bytes = b"".join(n.encode("utf-16-le") + b"\0\0" for n in namen)
    kopf += bytes([0x05]) + _zahl(len(namen))
    kopf += bytes([0x11]) + _zahl(len(name_bytes) + 1) + bytes([0x00]) + name_bytes
    kopf += bytes([0x00, 0x00])                                     # end of files info, end of header
    gepackt = b"".join(daten)
    start = struct.pack("<QQI", len(gepackt), len(kopf), zlib.crc32(bytes(kopf)))
    with open(pfad, "wb") as f:
        f.write(b"7z\xbc\xaf\x27\x1c\x00\x04" + struct.pack("<I", zlib.crc32(start)) + start + gepackt + kopf)


class SiebenZip(unittest.TestCase):
    def setUp(self):
        self.ordner = tempfile.mkdtemp(prefix="zw1-test-")
        self.addCleanup(shutil.rmtree, self.ordner, True)

    def test_unpack(self):
        archiv = os.path.join(self.ordner, "p.zw1")
        sieben_z_archiv(archiv, {"Function.eod": b"\x00" * 40, "FctDefLib.fdb/FctDef.eod": b"abc"})
        ziel = os.path.join(self.ordner, "x")
        sieben_z.entpacken(archiv, ziel)
        with open(os.path.join(ziel, "FctDefLib.fdb", "FctDef.eod"), "rb") as f:
            self.assertEqual(f.read(), b"abc")
        self.assertEqual(os.path.getsize(os.path.join(ziel, "Function.eod")), 40)

    def test_refuses_path_out_of_the_folder(self):
        archiv = os.path.join(self.ordner, "p.zw1")
        sieben_z_archiv(archiv, {"../boese.txt": b"x"})
        with self.assertRaises(sieben_z.SiebenZipFehler):
            sieben_z.entpacken(archiv, os.path.join(self.ordner, "x"))
        self.assertFalse(os.path.exists(os.path.join(self.ordner, "boese.txt")))

    def test_refuses_no_7z(self):
        archiv = os.path.join(self.ordner, "p.zw1")
        with open(archiv, "wb") as f:
            f.write(b"PK\x03\x04 no 7z")
        with self.assertRaises(sieben_z.SiebenZipFehler):
            sieben_z.entpacken(archiv, os.path.join(self.ordner, "x"))


class Limits(unittest.TestCase):
    """Review of the pull request: crafted archives must fail with a message, not exhaust memory or crash."""

    def test_record_stream_has_an_output_cap(self):
        import eodlib
        bombe = zlib.compress(b"\x00" * (eodlib.MAX_STROM + 1), 9)
        with self.assertRaises(ValueError):
            eodlib._entpacke(bombe)
        self.assertEqual(eodlib._entpacke(zlib.compress(b"abc" * 100)), b"abc" * 100)

    def test_malformed_header_raises_siebenzipfehler(self):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d, True)
        for hdr in (bytes([0x01]), bytes([0x01, 0x04, 0x06]), bytes([0x01, 0x05, 0x01, 0x11])):
            start = struct.pack("<QQI", 0, len(hdr), zlib.crc32(hdr) & 0xFFFFFFFF)
            f = os.path.join(d, "x.7z")
            with open(f, "wb") as h:
                h.write(sieben_z.SIGNATUR + b"\x00\x04" + struct.pack("<I", zlib.crc32(start) & 0xFFFFFFFF)
                        + start + hdr)
            with self.assertRaises(sieben_z.SiebenZipFehler):
                sieben_z.inhalt(f)

    def test_collection_folder_name_is_escaped(self):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d, True)
        quelle = os.path.join(d, "el", "EPLAN-Import", "A & B")
        os.makedirs(quelle)
        with open(os.path.join(quelle, "s.elmt"), "w", encoding="utf-8") as h:
            h.write("<definition/>")
        wurzel = os.path.join(d, "sammlung")
        self.assertEqual(zw1_nach_qet._behalten(os.path.join(d, "el"), wurzel), 1)
        import xml.etree.ElementTree as ET
        for verz, _, dateien in os.walk(wurzel):
            if "qet_directory" in dateien:
                ET.parse(os.path.join(verz, "qet_directory"))      # raises on a broken file
        namen = [ET.parse(os.path.join(v, "qet_directory")).find("names/name").text
                 for v, _, f in os.walk(wurzel) if "qet_directory" in f]
        self.assertIn("A & B", namen)


class TitleBlock(unittest.TestCase):
    def test_folio_title_with_greater_than(self):
        """QElectroTech leaves ">" unescaped in attributes; a folio title "CNC <=> PLC" must stay intact."""
        import xml.etree.ElementTree as ET
        import qet_plan
        ordner = tempfile.mkdtemp(prefix="zw1-test-")
        self.addCleanup(shutil.rmtree, ordner, True)
        pfad = os.path.join(ordner, "t.qet")
        with open(pfad, "w", encoding="utf-8") as f:
            f.write('<project title="a => b"><titleblocktemplates/>'
                    '<diagram title="CNC &lt;=> PLC" order="1"><shapes/></diagram></project>')
        qet_plan.embed_blank_title_block(pfad)
        folio = ET.parse(pfad).getroot().find("diagram")
        self.assertEqual(folio.get("title"), "CNC <=> PLC")
        self.assertEqual(folio.get("titleblocktemplateCollection"), "embedded")


class OlderArchives(unittest.TestCase):
    """Rules found with an EPLAN P8 archive from 2013 (older than the other test archives)."""

    def test_property_ids_below_e000_are_refused(self):
        import eodlib
        # ea61 ref, then ee4a d8 whose bytes begin with ff ff: read as an empty object (class ffff + end) it would
        # go on with an invented id 1fff from the middle of the value
        wert = struct.pack("<d", 13.562499999999998)
        self.assertEqual(wert[:2], bytes([0xFF, 0xFF]))
        strom = struct.pack("<HHI", 0xEA61, 4, 7) + struct.pack("<H", 0xEE4A) + wert + bytes(2)
        props, _ = eodlib.parse_stream(strom, {0xEA61: "ref"}, learn=True)
        self.assertEqual([(p_, t_) for p_, t_, _ in props], [(0xEA61, "ref"), (0xEE4A, "d8")])

    def test_connection_ends_are_keyed_by_table(self):
        import eplan_nach_qet as N
        zeile = {"A_typ": "Funktion", "A_objekt_id": "30", "A_anschlussindex_0basiert": "1",
                 "B_typ": "IPoint", "B_objekt_id": "30", "B_anschlussindex_0basiert": "0"}
        self.assertEqual(N._ende(zeile, "A"), (30, 1))
        self.assertEqual(N._ende(zeile, "B"), ("IPoint:30", 0))
        self.assertNotEqual(N._ende(zeile, "A")[0], N._ende(zeile, "B")[0])

    def test_page_structure_with_sub_level(self):
        import eplan_nach_qet as N
        self.assertEqual(N._struktur({"1100": "S1", "1101": "1", "1200": "S1"})["1100"], "S1.1")
        self.assertEqual(N._struktur({"1100": "S1", "1200": "S1"}), {"1100": "S1", "1200": "S1"})
        self.assertEqual(N.bmk_aus_format("[1100]<1100>[1101]<1101>[1200]<1200>",
                                          {1100: "S1", 1101: "1", 1200: "S1"}), "=S1.1+S1")

    def test_main_page_before_its_sub_pages(self):
        import eplan_nach_qet as N
        nr = ["1.a", "2", "1.1", "1", "1.2"]
        self.assertEqual(sorted(nr, key=lambda n: N._seitenfolge(n, "", "")), ["1", "1.1", "1.2", "1.a", "2"])

    def test_escaped_semicolon_in_a_language_text(self):
        import eplan_grafik as G
        self.assertEqual(G.text_de("??_??@=A-S1;;=A-S2;;=A;"), "=A-S1;=A-S2;=A")
        self.assertEqual(G.text_de("de_DE@Einspeisung;en_US@Power supply;"), "Einspeisung")
        self.assertEqual(G.umbrechen("=AAAAAAAAAA;=BBBBBBBBBB", 20, 2.0), "=AAAAAAAAAA;\n=BBBBBBBBBB")

    def test_conductor_colour_from_the_layer(self):
        import eplan_grafik as G
        alt = dict(G.EBENENFARBE)
        try:
            G.EBENENFARBE.clear()
            G.EBENENFARBE.update({311: 1, **{e: 1 for e in range(540, 547)}})
            self.assertEqual(G.leiterfarbe("-16002", "0"), "#ff0000")       # from layer EPLAN311
            self.assertEqual(G.leiterfarbe("5", "0"), "#0000ff")            # own connection graphic
            self.assertEqual(G.leiterfarbe(None, "3"), "#ff0000")           # PE on layer 542
            G.EBENENFARBE[542] = 3
            self.assertEqual(G.leiterfarbe(None, "3"), "#00ff00")
            self.assertEqual(G.leiterfarbe(None, ""), "#ff0000")
            G.EBENENFARBE[311] = 73
            self.assertIsNone(G.leiterfarbe())                              # no evidence for its RGB value
        finally:
            G.EBENENFARBE.clear()
            G.EBENENFARBE.update(alt)

    def test_cross_reference_leaves_out_equal_levels(self):
        import eplan_nach_qet as N
        self.assertEqual(N.strukturteil("=", "S1.7", "S1.1"), "=.7")
        self.assertEqual(N.strukturteil("=", "S1.1", "S1.1"), "")
        self.assertEqual(N.strukturteil("=", "Band", "S1.1"), "=Band")
        self.assertEqual(N.strukturteil("=", "K1", "S1"), "=K1")
        self.assertEqual(N.strukturteil("+", "S2.1", "S1.1"), "+S2.1")

    def test_corner_stubs_are_not_drawn(self):
        import eplan_nach_qet as N
        ecke = [("L", (0.0, 0.0), (2.0, 0.0), False), ("L", (0.0, 0.0), (0.0, -2.0), False)]
        self.assertTrue(N.nur_verbindungsstuecke(ecke))
        self.assertFalse(N.nur_verbindungsstuecke(ecke + [("A", (0.0, 0.0), 0.5, 0.0, 360.0)]))  # dot
        self.assertFalse(N.nur_verbindungsstuecke([("L", (1.0, 1.0), (3.0, 1.0), False)]))
        self.assertFalse(N.nur_verbindungsstuecke([]))
        # T-piece with target definition: stubs and the diagonal between two stub ends
        t = [("L", (0.0, 2.0), (0.0, 0.0), False), ("L", (-2.0, 0.0), (0.0, 0.0), False),
             ("L", (0.0, 2.0), (2.0, 0.0), False)]
        self.assertTrue(N.nur_verbindungsstuecke(t))
        self.assertFalse(N.nur_verbindungsstuecke([("L", (1.0, 1.0), (2.0, 0.0), False)]))

    def test_connection_definition_point_texts(self):
        import eplan_nach_qet as N
        import eplan_grafik as G
        props = [(0xEF11, "obj", (40, [(60762, "p16", (100.0, 50.0))])),
                 (0xEA6B, "kv", [(31002, 0, "2,5"), (31004, 0, "BUWH"), (33000, 0, "L0")])]
        erster = G.Bezug((31007, 0))
        erster.richtung = 8
        lagen = {(31007, 0): (-1.4, -4.0, 2.5, 0.0, 12, False, None),
                 (31004, 0): (-1.4, -4.0, 2.5, 0.0, 7, False, erster)}
        texte = N.definitionspunkt_texte(props, lagen)
        self.assertEqual([t[0] for t in texte], ["2,5 mm²", "BUWH"])
        self.assertEqual(texte[0][1], (98.6, 46.0))
        self.assertLess(texte[1][1][1], texte[0][1][1])          # colour one line below the cross-section
        self.assertEqual(texte[1][4], 12)                          # alignment of the reference text
        self.assertEqual(N.definitionspunkt_texte(props, {}), [])

    def test_block_graphics_at_placement(self):
        import eplan_grafik as G
        gr = G.Grafik.__new__(G.Grafik)
        gr.ausgeblendet = set()
        gr.bloecke = {7: (5, [(0xEA65, "obj", (31, [(60531, "p16", (0.0, 0.0)), (60532, "p16", (40.0, 0.0))])),
                              (0xEA65, "obj", (89, [(61651, "p16", (0.0, -60.0)), (61652, "p16", (40.0, 0.0))]))])}
        platz = [(0xEA69, "ref", (5, 7)), (0xEF11, "obj", (40, [(60762, "p16", (72.0, 92.0))]))]
        formen = gr.blockformen(platz)
        self.assertEqual(formen[0][:3], ("L", (72.0, 92.0), (112.0, 92.0)))
        self.assertEqual(formen[1][0], "P")
        self.assertIn((72.0, 32.0), formen[1][1])
        self.assertEqual(gr.blockformen([(0xEA69, "ref", (5, 8))]), [])

    def test_property_format_of_a_cable_definition(self):
        import eplan_nach_qet as N
        teil = ",0,0,0,0,0,0,0,0,,0,0,0,0,0>]"
        fmt = (f"[20201<20010{teil}[SP][20201<20040{teil}[LF][20201<20071{teil}[SP][20201<20044{teil}"
               f"[20201<20011{teil}@@EPLAN 5")
        self.assertTrue(N.ziel_format(fmt))
        werte = {20010: "-W1-S1", 20040: "RKXX", 20071: "4x0,25 mm²"}
        self.assertEqual(N.format_auswerten(fmt, werte.get), "-W1-S1 RKXX\n4x0,25 mm²")
        werte[20044] = "24VDC"
        self.assertEqual(N.format_auswerten(fmt, werte.get), "-W1-S1 RKXX\n4x0,25 mm² 24VDC")
        self.assertFalse(N.ziel_format("[20201<20010,0>][TAB]"))
        self.assertFalse(N.ziel_format(""))

    def test_interruption_point_name_with_prefix_only_if_formatted(self):
        import eplan_nach_qet as N
        self.assertEqual(N.bmk_aus_format("[20012]<20013><20014>", {20013: "L0:", 20014: "1A"}), "-L0:1A")
        self.assertEqual(N.bmk_aus_format("<20012><20013><20014>", {20013: "L", 20014: "1"}), "L1")

    def test_line_type_of_a_graphic(self):
        import eplan_grafik as G
        self.assertEqual(G.linienart([(0xebfc, "s2", 3), (0xebfb, "s2", 100)]), "dashdotted")
        self.assertEqual(G.linienart([(0xebfc, "s2", 1)]), "dashed")
        self.assertIsNone(G.linienart([(0xebfc, "s2", 0), (0xebfb, "s2", 104)]))
        self.assertIsNone(G.linienart([(0xebfd, "s2", 5), (0xebfb, "s2", 100)]))    # ebfd = colour
        self.assertEqual(G.strichart(True), "dashed")
        self.assertEqual(G.strichart(None), "normal")

    def test_no_bold_in_eplan_2_2_archives(self):
        import eplan_grafik as G
        fmt = [(60965, "s2", 1)]
        try:
            G.schrift_einstellen({}, "2.2.5")
            self.assertFalse(G.textstil(fmt)["fett"])
            G.schrift_einstellen({}, "2023.0.3")
            self.assertTrue(G.textstil(fmt)["fett"])
        finally:
            G.schrift_einstellen({}, "")

    def test_settings_as_node_tree(self):
        import eplan_einstellungen as EST

        def knoten(nid, typ, eltern, name, wert=None):
            kurz = name.encode()[:16].ljust(16, b"\x00")
            b = b"\x0a" + struct.pack(">I", nid) + bytes(2) + bytes(4) + struct.pack(">H", typ) \
                + struct.pack(">I", eltern) + kurz + b"\x00"
            if wert is not None:
                b += b"\xff\xff"
                if len(name) > 16:
                    b += b"\xdf\xff" + name.encode() + b"\x00"
                b += b"\xe4\xff" + bytes(4) + b"\xf3\xff" + wert.encode() + b"\x00"
            return b + bytes(12)
        daten = (knoten(1, 9, 0, "EsCrossReference") + knoten(2, 9, 1, "Format")
                 + knoten(3, 7, 2, "SeparatorBetweenPageAndPath", ".") + knoten(4, 7, 2, "ShowInBrackets", "0")
                 + knoten(5, 9, 0, "TrDMProject") + knoten(6, 7, 5, "Frame", "FN1"))
        self.assertEqual(EST.lesen_baum(daten), {"EsCrossReference.Format.SeparatorBetweenPageAndPath": ".",
                                                 "EsCrossReference.Format.ShowInBrackets": "0",
                                                 "TrDMProject.Frame": "FN1"})

    def test_symbolic_address_in_scheme_format(self):
        import eplan_nach_qet as N
        vor = "PlcProcessor.Scheme.Sch.Data.SymbolicAddressFormat."
        einst = {"PlcProcessor.Scheme.LastUsed": "Sch", vor + "SepPlantDesignationMain": "",
                 vor + "SepPlantDesignationSub": "_", vor + "SepMountingLocationMain": "_", vor + "SepDeviceTag": "_",
                 vor + "SepSubCounter": "_", vor + "SepConnectionDesignation": "_", vor + "PlantDesignationSub": "1"}
        sep = N.symb_schema(einst)
        self.assertEqual(sep["SepDeviceTag"], "_")
        self.assertNotIn("PlantDesignationSub", sep)
        self.assertIsNone(N.symb_schema({"PlcProcessor.Scheme.LastUsed": "Sch"}))
        bloecke = {"=", "+"}
        f = N.symbolische_adresse_formatieren
        self.assertEqual(f("=A1.2+B3-K4", "X1", sep, bloecke), "A1_2_B3_K4_X1")
        self.assertEqual(f("=A1-K4", "7", sep, bloecke), "A1__K4_7")            # empty location keeps its separator
        self.assertEqual(f("=A1-K4", "7", sep, {"="}), "A1_K4_7")              # location not used in the project
        self.assertEqual(f("=A1+B3-U1:-X2", "0", sep, bloecke), "A1_B3_U1:-X2_0")
        self.assertEqual(f("=A1+B3-A2.1", "", sep, bloecke), "A1_B3_A2_1")
        self.assertEqual(f("=A1+B3-W(1)", "1", sep, bloecke, ohne_klammern=True), "A1_B3_W1_1")
        self.assertEqual(f("", "1", sep, bloecke), "")


class Programm(unittest.TestCase):
    def test_readability_check(self):
        zw1_nach_qet.pruefe_lesbarkeit({"Page.eod": (10, 10), "Function.eod": (95, 100)})
        with self.assertRaises(zw1_nach_qet.ImportFehler):
            zw1_nach_qet.pruefe_lesbarkeit({"Page.eod": (0, 10), "Function.eod": (100, 100)})
        with self.assertRaises(zw1_nach_qet.ImportFehler):
            zw1_nach_qet.pruefe_lesbarkeit({"Page.eod": (10, 10), "Function.eod": (50, 100)})
        with self.assertRaises(zw1_nach_qet.ImportFehler):
            zw1_nach_qet.pruefe_lesbarkeit({})

    def test_archive_without_project_data(self):
        """A 7z archive without Function.eod is refused before QElectroTech is started."""
        if not os.environ.get("QET_BINARY"):
            self.skipTest("QET_BINARY not set")
        ordner = tempfile.mkdtemp(prefix="zw1-test-")
        self.addCleanup(shutil.rmtree, ordner, True)
        archiv = os.path.join(ordner, "leer.zw1")
        sieben_z_archiv(archiv, {"readme.txt": b"no project"})
        r = subprocess.run([sys.executable, PROGRAMM, archiv, os.path.join(ordner, "leer.qet")],
                           capture_output=True, text=True, timeout=600)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("Function.eod", r.stdout)
        self.assertFalse(os.path.exists(os.path.join(ordner, "leer.qet")))

    def test_import(self):
        archiv = os.environ.get("ZW1_TEST_ARCHIVE")
        if not archiv or not os.environ.get("QET_BINARY"):
            self.skipTest("ZW1_TEST_ARCHIVE and QET_BINARY not set")
        ordner = tempfile.mkdtemp(prefix="zw1-test-")
        self.addCleanup(shutil.rmtree, ordner, True)
        ziel = os.path.join(ordner, "import.qet")
        r = subprocess.run([sys.executable, PROGRAMM, archiv, ziel], capture_output=True, text=True, timeout=3600)
        self.assertEqual(r.returncode, 0, r.stdout[-3000:] + r.stderr[-3000:])
        self.assertIn("done: ", r.stdout)
        zahlen = zw1_nach_qet.zaehlen(ziel)
        self.assertGreater(zahlen.get("folios", 0), 0)
        self.assertGreater(zahlen.get("elements", 0), 0)
        self.assertTrue(os.path.isfile(os.path.join(ordner, "import_import_report.txt")))


class Wege(unittest.TestCase):
    """Wire routes from the connection points (zw1/wege.py) and the operation script."""

    def test_two_phases_keep_their_own_rail(self):
        import wege
        netz = wege.Netz()
        for name, x, y in (("L1", 10, 80), ("L2", 20, 90)):
            netz.anschluss((name + "a", 0), x, 50, 1)
            netz.anschluss((name + "b", 0), x + 100, 50, 1)
            netz.durchgang(name + "l", (x, y), [(x, y, 4), (x, y, 2)])
            netz.durchgang(name + "r", (x + 100, y), [(x + 100, y, 8), (x + 100, y, 4)])
        hoehen = []
        for name in ("L1", "L2"):
            weg = netz.weg((name + "a", 0), (name + "b", 0))
            self.assertIsNotNone(weg)
            hoehen.append(max(q[1] for q in weg))
        self.assertEqual(hoehen, [80, 90])

    def _leiterdaten(self, records, texte=(), pfeile=()):
        """Run _leiterdaten on wires in a row, one per record: (folio, end, end, record) -> operations, report."""
        import types
        import eplan_nach_qet as N
        teile, blaetter = {}, {}

        def ende(name):
            if name not in teile:
                teile[name] = mock.Mock(ref=name)
            return teile[name], 0
        draehte, wege = [], collections.defaultdict(dict)
        for i, (folio, a, z, r) in enumerate(records):
            blatt = blaetter.setdefault(folio, types.SimpleNamespace(folio=folio, ops=[]))
            wege[folio][i] = [(100 * i, 50), (100 * i + 100, 50)]
            draehte.append((blatt, ende(a), ende(z), r))
        belegt = collections.Counter(e for _, a, z, _ in draehte for e in (a, z))
        texte = [{"art": "seite", "folio": f, "t": t, "x": x, "y": 51, "h": 2.5, "ang": 0.0, "ausr": 4}
                 for f, t, x in texte]
        paare = [(0, ende(a)[0], 0, ende(z)[0]) for a, z in pfeile]
        N._leiterdaten(draehte, paare, wege, belegt, texte, collections.Counter())
        return [o for b in blaetter.values() for o in b.ops], N.BERICHT["leiterdaten_hinweise"]

    def test_stored_name_is_taken_as_it_is_and_before_a_text(self):
        for name in ("24V", "230V", "0.1ana", "L1"):
            with self.subTest(name):
                ops, bericht = self._leiterdaten([(0, "A", "B", {"33000 Potenzialname": name})], [(0, "101", 50)])
                self.assertEqual([(o["property"], o["value"], "scope" in o) for o in ops], [("num", name, False)])
                self.assertEqual(bericht, [f"folio 1: named as in EPLAN, with another text beside the wire: {name} (101)"])
        ops, _ = self._leiterdaten([(0, "A", "B", {"31011 Verbindungsbezeichnung": "W7", "33000 Potenzialname": "L1"})])
        self.assertEqual([o["value"] for o in ops], ["W7"])

    def test_text_beside_the_wire_is_listed_in_the_report(self):
        for text in ("24V", "101"):
            with self.subTest(text):
                ops, bericht = self._leiterdaten([(0, "A", "B", {})], [(0, text, 50)])
                self.assertEqual([o["value"] for o in ops], [text])
                self.assertEqual(bericht, [f"folio 1: wire names taken from the text beside the wire, please check: {text}"])

    def test_name_is_set_once_for_the_whole_net(self):
        # the middle wire shares both ends and cannot be named by a terminal; the net goes on over a page arrow
        name = {"33000 Potenzialname": "L1"}
        ops, _ = self._leiterdaten([(0, "A", "B", {}), (0, "B", "C", name), (0, "C", "P1", {}), (1, "P2", "D", name)],
                                   pfeile=[("P1", "P2")])
        self.assertEqual([(o["property"], o["value"], "scope" in o) for o in ops], [("num", "L1", False)])

    def test_different_stored_names_in_one_net_stay_on_their_wires(self):
        ops, bericht = self._leiterdaten([(0, "A", "B", {"33000 Potenzialname": "L1"}),
                                          (0, "B", "C", {"33000 Potenzialname": "L2"})])
        self.assertEqual([(o["value"], o.get("scope")) for o in ops], [("L1", "wire"), ("L2", "wire")])
        self.assertEqual(len(bericht), 1)

    def test_data_of_one_wire_come_after_those_of_a_net(self):
        from planvorlagen import blatt as B
        plan = B.Plan("t", ".")
        for eig, bereich in (("cable", {"scope": "wire"}), ("num", {}), ("color", {})):
            plan.blatt("p", "", "", "1").ops.append({"op": "set_conductor", "property": eig, **bereich})
        gelaufen = []

        def erzeuger(leer, out, ops, **_):
            gelaufen.extend(o["property"] for o in ops if o["op"] == "set_conductor")
            raise InterruptedError
        with mock.patch.object(B, "ERZEUGER", erzeuger), self.assertRaises(InterruptedError):
            plan.erzeuge("x.qet")
        self.assertEqual(gelaufen, ["color", "num", "cable"])

    def test_leftover_bytes_behind_the_padding_are_not_read(self):
        import eod_symbole
        satz = b"\x61\xea" + bytes(40) + b"\x19\xd4" * 36
        self.assertEqual(eod_symbole._rest(satz, True), 72)
        self.assertEqual(eod_symbole._rest(satz, False), 0)


if __name__ == "__main__":
    unittest.main()
