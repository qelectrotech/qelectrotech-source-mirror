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
import time
import unittest
import zlib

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
        # the baseline lies this far below the top of the text's box
        self.assertAlmostEqual(first.ascent, 0.905, places=3)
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


class HostileTest(unittest.TestCase):
    """PDFs made to hang the reader, fill the memory or end in a
    traceback (review of #2138): each ends quickly, in a PdfError or in a
    page read without what is damaged."""

    def setUp(self):
        self.start = time.time()

    def tearDown(self):
        self.assertLess(time.time() - self.start, 10, "took too long")

    def limit(self, name, value):
        old = getattr(R, name)
        setattr(R, name, value)
        self.addCleanup(setattr, R, name, old)

    def test_huge_xref_count(self):
        good = minipdf.build(minipdf.folio())
        data = good.replace(b"xref\n0 6\n", b"xref\n0 9999999999\n")
        self.assertNotEqual(data, good)
        # longer than the file: the table is damaged, and rebuilt by a scan
        doc = R.PdfDocument(data)
        self.assertTrue(doc.repaired)
        self.assertEqual(len(doc.pages()), 1)
        with self.assertRaises(R.PdfError) as e:
            R.PdfDocument(b"%PDF-1.4\n" + data[data.index(b"xref"):].replace(b" obj", b""))
        self.assertIn("damaged", str(e.exception))

    def test_inflate_limit(self):
        bomb = minipdf.deflate_zeros(8 * 1024 * 1024)
        self.assertLess(len(bomb), 16 * 1024)
        self.limit("MAX_STREAM_BYTES", 1024 * 1024)
        doc = R.PdfDocument(minipdf.build(b"", packed=bomb))
        with self.assertRaises(R.PdfError) as e:
            doc.pages()[0].content()
        self.assertIn("more than 1 MB", str(e.exception))
        self.assertEqual(len(R.inflate(minipdf.deflate_zeros(1024 * 1024))), 1024 * 1024)

    def test_inflate_limit_for_a_document(self):
        self.limit("MAX_INFLATED_BYTES", 1024 * 1024)
        form = minipdf.deflate_zeros(700 * 1024)
        res = b"<< /XObject << /Fm1 6 0 R /Fm2 7 0 R >> >>"
        extra = [b"<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Filter /FlateDecode "
                 b"/Length " + str(len(form)).encode() + b" >>\nstream\n" + form + b"\nendstream"] * 2
        doc = R.PdfDocument(minipdf.build(b"/Fm1 Do /Fm2 Do", resources=res, extra=extra))
        with self.assertRaises(R.PdfError) as e:
            doc.pages()[0].content()
        self.assertIn("streams of the PDF inflate to more than 1 MB", str(e.exception))

    def test_document_limit_bounds_the_next_stream(self):
        # what is left of the document's limit is the most the next
        # stream may inflate to: the memory never holds more (#2147)
        self.limit("MAX_INFLATED_BYTES", 1024 * 1024)
        limits = []
        real = R.inflate

        def spy(data, limit=None, past=None):
            limits.append(R.MAX_STREAM_BYTES if limit is None else limit)
            return real(data, limit, past)
        self.limit("inflate", spy)
        form = minipdf.deflate_zeros(700 * 1024)
        bomb = minipdf.deflate_zeros(8 * 1024 * 1024)
        res = b"<< /XObject << /Fm1 6 0 R /Fm2 7 0 R >> >>"
        extra = [b"<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Filter /FlateDecode "
                 b"/Length " + str(len(f)).encode() + b" >>\nstream\n" + f + b"\nendstream"
                 for f in (form, bomb)]
        doc = R.PdfDocument(minipdf.build(b"/Fm1 Do /Fm2 Do", resources=res, extra=extra))
        with self.assertRaises(R.PdfError) as e:
            doc.pages()[0].content()
        self.assertIn("streams of the PDF inflate to more than 1 MB", str(e.exception))
        self.assertLessEqual(limits[-1], 1024 * 1024 - doc.inflated)
        self.assertLessEqual(doc.inflated, 1024 * 1024)

    def test_odd_xref_stream_index(self):
        good = minipdf.build(minipdf.folio())
        xref = good.rindex(b"xref\n")
        body = b"\x01\x00\x00" * 6
        stream = (b"9 0 obj\n<< /Type /XRef /Size 6 /W [1 1 1] /Index [0 6 7] /Root 2 0 R "
                  b"/Length " + str(len(body)).encode() + b" >>\nstream\n" + body
                  + b"\nendstream\nendobj\n")
        data = good[:xref] + stream + b"startxref\n" + str(xref).encode() + b"\n%%EOF\n"
        doc = R.PdfDocument(data)
        # refused in so many words, then the file is read by a scan
        self.assertTrue(doc.repaired)
        self.assertEqual(len(doc.pages()), 1)
        with self.assertRaises(R.PdfError) as e:
            doc._xref_stream(R.Lexer(data, xref))
        self.assertIn("/Index of odd length", str(e.exception))

    def test_stream_damaged_midway(self):
        z = zlib.compressobj(9)
        part = b"0 0 m 10 10 l S\n" * 2000
        good = z.compress(part) + z.flush(zlib.Z_FULL_FLUSH)
        # cut short: what inflates is kept
        self.assertEqual(R.inflate(good), part)
        # an invalid block after it: an error, not half a folio
        with self.assertRaises(R.PdfError) as e:
            R.inflate(good + b"\x07" + b"garbage" * 10)
        self.assertIn("damaged", str(e.exception))

    def test_damaged_stream(self):
        doc = R.PdfDocument(minipdf.build(b"", packed=b"x\x9c not deflate at all"))
        with self.assertRaises(R.PdfError) as e:
            doc.pages()[0].content()
        self.assertIn("damaged", str(e.exception))

    def test_damaged_media_box(self):
        for media in [("0", "0", "/W", "533"), (0, 0, 781), (0, 0, 0, 0), ("0", "0", "1e999", "1")]:
            with self.subTest(media=media):
                doc = R.PdfDocument(minipdf.build(minipdf.folio(), media=media))
                with self.assertRaises(R.PdfError) as e:
                    doc.pages()
                self.assertIn("page 1 has no valid MediaBox", str(e.exception))

    def text_with(self, cmap, widths=b"[0 [500 500]]"):
        res, extra = minipdf.font_resources(cmap, widths)
        doc = R.PdfDocument(minipdf.build(b"BT /F1 12 Tf <00010002> Tj ET", resources=res,
                                          extra=extra))
        texts = doc.pages()[0].content().texts
        self.assertEqual(len(texts), 1)
        return texts[0]

    def test_character_map(self):
        good = b"1 beginbfrange\n<0001> <0002> <0041>\nendbfrange"
        self.assertEqual(self.text_with(good).text, "AB")
        # a /W range over every 32-bit code: skipped, the widths take the default
        self.assertEqual(self.text_with(good, b"[0 4294967295 500]").text, "AB")

    def test_damaged_character_map(self):
        for name, cmap in [
                ("odd digits", b"1 beginbfrange\n<001> <0002> <0041>\nendbfrange"),
                ("backwards", b"1 beginbfrange\n<0010> <0001> <0041>\nendbfrange"),
                ("every 32-bit code", b"1 beginbfrange\n<00000000> <FFFFFFFF> <0041>\nendbfrange"),
                ("past the last code", b"1 beginbfrange\n<0000> <00FF> <FFFF>\nendbfrange"),
                ("odd bfchar", b"1 beginbfchar\n<0001> <041>\nendbfchar")]:
            with self.subTest(name):
                # the text is kept, undecoded
                self.assertIsNone(self.text_with(cmap).text)

    def test_nesting_and_long_numbers(self):
        doc = R.PdfDocument(minipdf.build(b"[" * 100000))
        with self.assertRaises(R.PdfError) as e:
            doc.pages()[0].content()
        self.assertIn("nested too deep", str(e.exception))
        c = R.PdfDocument(minipdf.build(b"1" * 5000 + b" 0 m 10 0 l S")).pages()[0].content()
        # int() refuses 5000 digits: read as a float, the page is read
        self.assertEqual(c.strokes[0].subpaths[0].start[0], math.inf)


class AttachedProjectTest(unittest.TestCase):
    """The project --export-pdf --embed-project attaches (#2131), as
    sources/pdf_links.cpp writes it."""

    DATA = ('<?xml version="1.0" encoding="UTF-8"?>\r\n<project title="\u00c9tude">\n'
            '</project>\n').encode("utf-8") + bytes(range(256))

    def test_found_as_it_is(self):
        for names_object in (False, True):
            with self.subTest(names_object=names_object):
                pdf = minipdf.attach(minipdf.build(minipdf.folio(), names_object=names_object),
                                     "schema \u00e9.qet", self.DATA)
                doc = R.PdfDocument(pdf)
                self.assertFalse(doc.repaired)
                self.assertEqual(R.attached_project(doc), ("schema \u00e9.qet", self.DATA))
                self.assertEqual(len(doc.pages()), 1)

    def test_none(self):
        self.assertIsNone(R.attached_project(R.PdfDocument(minipdf.build(minipdf.folio()))))
        other = minipdf.attach(minipdf.build(minipdf.folio()), "notes.txt", b"hello")
        self.assertIsNone(R.attached_project(R.PdfDocument(other)))

    def test_damaged(self):
        for name, kw in [("size", {"size": 12}), ("checksum", {"checksum": bytes(16)})]:
            with self.subTest(name):
                pdf = minipdf.attach(minipdf.build(minipdf.folio()), "a.qet", self.DATA, **kw)
                with self.assertRaises(R.PdfError) as e:
                    R.attached_project(R.PdfDocument(pdf))
                self.assertIn("a.qet) is damaged", str(e.exception))

    def test_without_size_and_checksum(self):
        # only the root tells: a .qet is XML with a <project> root
        pdf = minipdf.attach(minipdf.build(minipdf.folio()), "a.qet", self.DATA, params=False)
        self.assertEqual(R.attached_project(R.PdfDocument(pdf)), ("a.qet", self.DATA))
        for name, data in [("not XML", b"hello"), ("other root", b"<?xml version='1.0'?><svg/>"),
                           ("cut short", self.DATA[:60])]:
            with self.subTest(name):
                pdf = minipdf.attach(minipdf.build(minipdf.folio()), "a.qet", data,
                                     params=False)
                with self.assertRaises(R.PdfError) as e:
                    R.attached_project(R.PdfDocument(pdf))
                self.assertIn("not a QElectroTech project", str(e.exception))

    def test_damaged_then_good(self):
        good = dict(name="b.qet", data=self.DATA)
        pdf = minipdf.attach(minipdf.build(minipdf.folio(), names_object=True), "a.qet",
                             self.DATA, checksum=bytes(16), more=[good])
        passed_over = []
        self.assertEqual(R.attached_project(R.PdfDocument(pdf), passed_over),
                         ("b.qet", self.DATA))
        # said once, though /AF and /EmbeddedFiles both name it
        self.assertEqual(len(passed_over), 1)
        self.assertIn("a.qet) is damaged", passed_over[0])
        # two damaged: the first reason, and how many more
        pdf = minipdf.attach(minipdf.build(minipdf.folio()), "a.qet", self.DATA, size=3,
                             more=[dict(good, checksum=bytes(16))])
        with self.assertRaises(R.PdfError) as e:
            R.attached_project(R.PdfDocument(pdf))
        self.assertIn("a.qet) is damaged: ", str(e.exception))
        self.assertIn("1 more attached project(s) passed over", str(e.exception))


if __name__ == "__main__":
    unittest.main()
