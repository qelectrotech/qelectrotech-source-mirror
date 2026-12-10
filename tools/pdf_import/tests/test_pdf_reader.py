# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech.
#
# QElectroTech is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 2 of the License, or
# (at your option) any later version.
#
# QElectroTech is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
"""Tests of pdf_reader: the exported examples in fixtures/ and small
PDFs written by minipdf. No QElectroTech binary needed.

    python -m unittest discover -s tools/pdf_import -p "test_*.py"
"""

import json
import math
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import pdf_reader as R  # noqa: E402
import minipdf  # noqa: E402

FIXTURES = os.path.join(HERE, "fixtures")
with open(os.path.join(FIXTURES, "expected.json"), encoding="utf-8") as _f:
    EXPECTED = json.load(_f)


class FixtureTest(unittest.TestCase):
    """The examples exported with --export-pdf."""

    def test_creator_and_pages(self):
        for name, want in EXPECTED.items():
            with self.subTest(name):
                doc = R.PdfDocument.open(os.path.join(FIXTURES, name))
                self.assertFalse(doc.repaired)
                self.assertEqual(doc.info()["Creator"], want["creator"])
                self.assertTrue(R.is_qelectrotech(doc))
                R.check_creator(doc)
                self.assertEqual(len(doc.pages()), len(want["pages"]))

    def test_counts(self):
        for name, want in EXPECTED.items():
            doc = R.PdfDocument.open(os.path.join(FIXTURES, name))
            for page, wp in zip(doc.pages(), want["pages"]):
                with self.subTest(name, page=page.index + 1):
                    c = page.content()
                    got = {"strokes": len(c.strokes), "fills": len(c.fills),
                           "texts": len(c.texts), "images": len(c.images),
                           "links": len(page.links())}
                    self.assertEqual(got, wp["counts"])

    def test_texts_are_located_and_decoded(self):
        doc = R.PdfDocument.open(os.path.join(FIXTURES, "schema_indus.pdf"))
        c = doc.pages()[0].content()
        self.assertEqual([t.text for t in c.texts[:3]], ["1", "2", "3"])
        first = c.texts[0]
        self.assertEqual(first.raw, b"\x00\x01")
        self.assertTrue(first.base_font.startswith("LiberationSans"))
        # column 1 spans scene x 25..85, i.e. 25..85 x 0.7489 pt on the page
        self.assertTrue(18 < first.origin[0] < 64, first.origin)
        self.assertAlmostEqual(first.size, 12 * 0.75 * 0.998593530, places=3)
        for t in c.texts:
            self.assertGreaterEqual(t.end[0], t.origin[0] - 1e-6)

    def test_strokes_carry_their_state(self):
        doc = R.PdfDocument.open(os.path.join(FIXTURES, "schema_indus.pdf"))
        c = doc.pages()[0].content()
        widths = {round(s.width, 4) for s in c.strokes}
        self.assertIn(round(0.75 * 0.998593530, 4), widths)
        self.assertTrue(any(s.dash for s in c.strokes))
        curved = [s for s in c.strokes if any(sp.has_curves() for sp in s.subpaths)]
        self.assertTrue(curved)
        indexes = [p.index for p in c.paths]
        self.assertEqual(indexes, sorted(indexes))


class SyntheticTest(unittest.TestCase):

    def doc(self, **kw):
        return R.PdfDocument(minipdf.build(minipdf.folio(), **kw))

    def test_other_creator_is_refused(self):
        doc = R.PdfDocument(minipdf.build(minipdf.folio(), creator="LibreOffice Draw"))
        self.assertFalse(R.is_qelectrotech(doc))
        with self.assertRaises(R.NotQElectroTechError) as e:
            R.check_creator(doc)
        self.assertIn("not made by QElectroTech", str(e.exception))
        self.assertIn("LibreOffice Draw", str(e.exception))

    def test_print_dialog_creator_is_accepted(self):
        # File > Print writes "QElectroTech <version>"
        self.assertTrue(R.is_qelectrotech(self.doc(creator="QElectroTech 0.100.0")))
        self.assertFalse(R.is_qelectrotech(self.doc(creator="QElectroTechnic")))

    def test_broken_xref_is_rebuilt(self):
        doc = self.doc(break_xref=True)
        self.assertTrue(doc.repaired)
        self.assertEqual(doc.info()["Creator"], "QElectroTech")
        self.assertGreater(len(doc.pages()[0].content().strokes), 10)

    def test_encrypted(self):
        with self.assertRaises(R.PdfError) as e:
            self.doc(encrypt=True)
        self.assertIn("encrypted", str(e.exception))

    def test_unknown_filter(self):
        doc = R.PdfDocument(minipdf.build(b"0 0 m 1 1 l S", filter_name=b"/LZWDecode"))
        with self.assertRaises(R.PdfError) as e:
            doc.pages()[0].content()
        self.assertIn("LZWDecode", str(e.exception))

    def test_damaged_files(self):
        good = minipdf.build(minipdf.folio())
        for name, data in [("not a pdf", b"hello"), ("empty", b""),
                           ("cut", good[:200]), ("no catalog", b"%PDF-1.4\n1 0 obj\n<< >>\nendobj\n")]:
            with self.subTest(name):
                with self.assertRaises(R.PdfError):
                    doc = R.PdfDocument(data)
                    for page in doc.pages():
                        page.content()

    def test_path_operators(self):
        content = (b"2 0 0 2 10 10 cm 0.5 w [3 1] 0 d 1 0 0 RG "
                   b"0 0 m 10 0 l 10 10 5 10 0 10 c h S "
                   b"0 0 1 rg 20 20 5 5 re f* "
                   b"q 0 0 0 RG 0 0 m 5 5 v 9 9 y n Q")
        c = R.PdfDocument(minipdf.build(content)).pages()[0].content()
        self.assertEqual(len(c.paths), 2)          # n paints nothing
        s, f = c.paths
        self.assertTrue(s.stroke)
        self.assertIsNone(s.fill)
        self.assertAlmostEqual(s.width, 1.0)        # 0.5 x scale 2
        self.assertEqual(s.dash, ([6.0, 2.0], 0.0))
        self.assertEqual(s.color, (1.0, 0.0, 0.0))
        self.assertEqual(s.subpaths[0].start, (10.0, 10.0))
        self.assertTrue(s.subpaths[0].closed)
        self.assertEqual([seg[0] for seg in s.subpaths[0].segments], ["L", "C", "L"])
        self.assertEqual(f.fill, "evenodd")
        self.assertFalse(f.stroke)
        self.assertEqual(f.fill_color, (0.0, 0.0, 1.0))
        self.assertTrue(f.subpaths[0].is_rect)
        self.assertEqual(f.bbox(), (50.0, 50.0, 60.0, 60.0))

    def test_circle_flattening(self):
        c = R.PdfDocument(minipdf.build(minipdf.folio())).pages()[0].content()
        circle = next(p for p in c.paths if p.fill == "evenodd" and p.stroke)
        pts = circle.subpaths[0].polyline(tolerance=0.01)
        cx = sum(p[0] for p in pts[:-1]) / (len(pts) - 1)
        cy = sum(p[1] for p in pts[:-1]) / (len(pts) - 1)
        r = 2.5 * 0.75
        for p in pts:
            self.assertAlmostEqual(math.hypot(p[0] - cx, p[1] - cy), r, delta=0.01)
        self.assertGreater(len(pts), 8)

    def test_form_xobject_is_followed(self):
        form = (b"<< /Type /XObject /Subtype /Form /BBox [0 0 100 100] "
                b"/Matrix [1 0 0 1 100 0] /Length 13 >>\nstream\n0 0 m 5 0 l S\nendstream")
        res = b"<< /XObject << /Fm1 6 0 R >> >>"
        data = minipdf.build(b"q 2 0 0 2 0 0 cm /Fm1 Do Q", resources=res, extra=[form])
        c = R.PdfDocument(data).pages()[0].content()
        self.assertEqual(len(c.strokes), 1)
        seg = c.strokes[0].subpaths[0].segments[0]
        self.assertEqual(seg[1:], ((200.0, 0.0), (210.0, 0.0)))


if __name__ == "__main__":
    unittest.main()
