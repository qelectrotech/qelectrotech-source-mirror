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
"""Tests of frame: the values each example's .qet holds come back from
its PDF; hidden headers, a title block on the right and lost transforms
on small PDFs written by minipdf. No QElectroTech binary needed."""

import json
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import frame as F  # noqa: E402
import pdf_reader as R  # noqa: E402
import minipdf  # noqa: E402

FIXTURES = os.path.join(HERE, "fixtures")
with open(os.path.join(FIXTURES, "expected.json"), encoding="utf-8") as _f:
    EXPECTED = json.load(_f)


def frame_of(data):
    return F.detect(R.PdfDocument(data).pages()[0].content())


class FixtureTest(unittest.TestCase):

    def test_frame_matches_the_project(self):
        for name, want in EXPECTED.items():
            doc = R.PdfDocument.open(os.path.join(FIXTURES, name))
            for page, wp in zip(doc.pages(), want["pages"]):
                with self.subTest(name, page=page.index + 1):
                    fr = F.detect(page.content())
                    self.assertEqual(fr.method, "ctm")
                    self.assertEqual(fr.notes, [])
                    self.assertEqual((fr.cols, fr.colsize, fr.rows, fr.rowsize),
                                     (wp["cols"], wp["colsize"], wp["rows"], wp["rowsize"]))
                    self.assertEqual((fr.row_header_width, fr.col_header_height), (20.0, 20.0))
                    self.assertEqual(fr.border[:2], (5.0, 5.0))
                    # QElectroTech's --info gives the folio one pixel larger
                    # (the border line is included)
                    self.assertEqual([fr.folio[2] + 1, fr.folio[3] + 1], wp["folio_px"])
                    self.assertEqual(fr.titleblock_edge, "bottom")

    def test_element_positions_fall_on_the_grid(self):
        for name, want in EXPECTED.items():
            doc = R.PdfDocument.open(os.path.join(FIXTURES, name))
            for page, wp in zip(doc.pages(), want["pages"]):
                c = page.content()
                fr = F.detect(c)
                origins = [fr.origin_of(it.ctm) for it in c.paths + c.texts]
                for x, y in wp["elements"]:
                    with self.subTest(name, page=page.index + 1, element=(x, y)):
                        best = min(abs(ox - x) + abs(oy - y) for ox, oy in origins)
                        self.assertLess(best, 0.01)


class SyntheticTest(unittest.TestCase):

    def test_default_folio(self):
        fr = frame_of(minipdf.build(minipdf.folio()))
        self.assertEqual(fr.method, "ctm")
        self.assertEqual((fr.cols, fr.colsize, fr.rows, fr.rowsize), (17, 60.0, 8, 80.0))
        self.assertEqual(fr.border, (5.0, 5.0, 1040.0, 660.0))
        self.assertEqual(fr.titleblock, (5.0, 665.0, 1040.0, 50.0))
        self.assertEqual(fr.titleblock_height, 50.0)
        self.assertEqual(fr.folio, (5.0, 5.0, 1040.0, 710.0))
        x, y = fr.scene(*fr.to_page[4:6])
        self.assertAlmostEqual(x, 0.0)

    def test_scale_of_fit_to_page(self):
        # a folio printed smaller (fit to page): the same scene values
        fr = frame_of(minipdf.build(minipdf.folio(scale=0.4)))
        self.assertEqual((fr.cols, fr.colsize, fr.rows, fr.rowsize), (17, 60.0, 8, 80.0))
        self.assertAlmostEqual(R.scale_of(fr.to_page), 0.3)

    def test_hidden_rows(self):
        fr = frame_of(minipdf.build(minipdf.folio(show_rows=False)))
        self.assertEqual((fr.cols, fr.colsize), (17, 60.0))
        # the default height fitted to the border, and said so
        self.assertEqual((fr.rows, fr.rowsize), (8, 80.0))
        self.assertIn("row headers hidden: number and height of rows unknown", fr.notes)
        self.assertTrue(any(n.startswith("rows assumed: 8 x 80 px") for n in fr.notes))

    def test_hidden_headers(self):
        fr = frame_of(minipdf.build(minipdf.folio(show_cols=False, show_rows=False)))
        self.assertTrue(fr.found)
        self.assertEqual(fr.border, (5.0, 5.0, 1040.0, 660.0))
        self.assertEqual((fr.cols, fr.colsize, fr.rows, fr.rowsize), (17, 60.0, 8, 80.0))
        self.assertTrue(any("no header cells" in n for n in fr.notes))
        self.assertTrue(any(n.startswith("columns assumed") for n in fr.notes))

    def test_default_grid_uneven(self):
        # 1000 px of columns: 17 x 58.82 is closer to 60 than 16 x 62.5
        self.assertEqual(F._fit(1000, 60), (17, 58.8235))
        self.assertEqual(F._fit(640, 80), (8, 80.0))
        self.assertEqual(F._fit(30, 80), (1, 30.0))

    def test_title_block_on_the_right(self):
        fr = frame_of(minipdf.build(minipdf.folio(titleblock="right", tb_size=66)))
        self.assertEqual(fr.titleblock_edge, "right")
        self.assertEqual(fr.titleblock, (1045.0, 5.0, 66.0, 660.0))
        self.assertEqual(fr.titleblock_height, 66.0)
        self.assertEqual(fr.folio, (5.0, 5.0, 1106.0, 660.0))

    def test_element_origin(self):
        data = minipdf.build(minipdf.folio())
        c = R.PdfDocument(data).pages()[0].content()
        fr = F.detect(c)
        circle = next(p for p in c.paths if p.fill == "evenodd")
        x, y = fr.origin_of(circle.ctm)
        self.assertAlmostEqual(x, 100.0, places=6)
        self.assertAlmostEqual(y, 90.0, places=6)

    def test_transforms_lost(self):
        # another program wrote the coordinates through: measured instead
        fr = frame_of(minipdf.build(minipdf.folio(baked=True, scale=0.9)))
        self.assertEqual(fr.method, "geometry")
        self.assertEqual((fr.cols, fr.rows), (17, 8))
        self.assertAlmostEqual(fr.colsize, 60.0, places=3)
        self.assertAlmostEqual(fr.rowsize, 80.0, places=3)
        self.assertTrue(any("assumed" in n for n in fr.notes))

    def test_no_frame(self):
        fr = frame_of(minipdf.build(b"0 0 m 100 100 l S"))
        self.assertFalse(fr.found)
        self.assertIsNone(fr.method)


if __name__ == "__main__":
    unittest.main()
