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
"""Tests of symbol_match: elements found through their own transform in
all orientations, on the fixture PDFs against their .qet, a symbol no
definition draws, and the paths adding up. The index is built from the
definitions the fixture projects embed (fixtures/elements), a few
seconds at most. No QElectroTech binary needed."""

import json
import os
import shutil
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import frame as F  # noqa: E402
import pdf_reader as R  # noqa: E402
import symbol_index as SI  # noqa: E402
import symbol_match as M  # noqa: E402
import minipdf  # noqa: E402
from test_symbol_index import lamp  # noqa: E402

FIXTURES = os.path.join(HERE, "fixtures")
with open(os.path.join(FIXTURES, "expected.json"), encoding="utf-8") as _f:
    EXPECTED = json.load(_f)

# QElectroTech's orientations as a scene matrix: turned clockwise (y
# down), after a horizontal mirror
TURNS = {0: (1, 0, 0, 1), 90: (0, 1, -1, 0), 180: (-1, 0, 0, -1), 270: (0, -1, 1, 0)}


def placed(rot, mirrored, x, y):
    a, b, c, d = TURNS[rot]
    if mirrored:
        a, b = -a, -b
    return (a, b, c, d, x, y)


class SyntheticTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp()
        with open(os.path.join(cls.dir, "lamp.elmt"), "w", encoding="utf-8") as f:
            f.write(lamp())
        cls.index = SI.SymbolIndex.build([("custom://", cls.dir)])
        cls.matcher = M.Matcher(cls.index)
        cls.drawing = SI.subpaths_of_definition(ET.fromstring(lamp()))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def page(self, elements):
        content = R.PdfDocument(minipdf.build(minipdf.folio(elements=elements))).pages()[0].content()
        return self.matcher.page(content)

    def test_all_orientations(self):
        places = []
        for k, (rot, mir) in enumerate(M.VARIANTS):
            places.append((placed(rot, mir, 200 + 100 * k, 300), (rot, mir, 200 + 100 * k, 300)))
        ps = self.page([(m, self.drawing) for m, _ in places])
        got = sorted((m.rotation, m.mirrored, round(m.position[0], 3), round(m.position[1], 3))
                     for m in ps.elements if m.method == "exact")
        self.assertEqual(got, sorted(want for _, want in places))
        for m in ps.elements:
            self.assertEqual(self.index.records[m.candidates[0]]["path"], "custom://lamp.elmt")

    def test_unknown_symbol_is_kept(self):
        # minipdf's own element at (100, 90) (a dashed line and a dot) is
        # drawn by no definition of this index
        ps = self.page([(placed(0, False, 300, 200), self.drawing)])
        self.assertEqual(len(ps.elements), 1)
        self.assertEqual(len(ps.project), 1)
        p = ps.project[0]
        self.assertEqual((p.position, p.method, p.candidates), ((100.0, 90.0), "project", []))
        self.assertTrue(p.local)
        self.assertTrue(any("(100, 90)" in q and "project only" in q for q in ps.questions))
        self.assertTrue(ps.balance()["adds_up"])

    def test_placement_of_matrices(self):
        to_scene = (1, 0, 0, 1, 0, 0)
        for rot, mir in M.VARIANTS:
            self.assertEqual(M.placement(placed(rot, mir, 0, 0), to_scene), (rot, mir))
        self.assertEqual(M.canonical("1", None), (90, False))
        self.assertEqual(M.canonical("0", "vertical"), (180, True))
        self.assertEqual(M.canonical("3", "both"), (90, False))


class FixtureTest(unittest.TestCase):
    """The fixture PDFs against what their .qet holds."""

    @classmethod
    def setUpClass(cls):
        root = os.path.join(FIXTURES, "elements")
        cls.index = SI.SymbolIndex.build([(name + ":", os.path.join(root, name))
                                          for name in sorted(os.listdir(root))])
        cls.matcher = M.Matcher(cls.index)

    def test_symbols_found(self):
        for pdf, entry in sorted(EXPECTED.items()):
            pages = R.PdfDocument.open(os.path.join(FIXTURES, pdf)).pages()
            for n, (page, want) in enumerate(zip(pages, entry["pages"])):
                with self.subTest(pdf=pdf, page=n + 1):
                    content = page.content()
                    ps = self.matcher.page(content, F.detect(content))
                    self.assertTrue(ps.balance()["adds_up"])
                    found = list(ps.elements)
                    for s in want["symbols"]:
                        hit = [m for m in found
                               if abs(m.position[0] - s["x"]) <= 0.05 and abs(m.position[1] - s["y"]) <= 0.05
                               and any(self.index.records[i]["path"].endswith(":" + s["definition"])
                                       for i in m.candidates)]
                        self.assertTrue(hit, f"{s['definition']} at ({s['x']}, {s['y']})")
                        m = hit[0]
                        self.assertEqual((m.rotation, m.mirrored), (s["rotation"], s["mirrored"]))
                        self.assertEqual(m.method, "exact")
                        found.remove(m)
                    self.assertEqual(found, [], "elements the .qet does not hold")
                    self.assertEqual(ps.project, [])


if __name__ == "__main__":
    unittest.main()
