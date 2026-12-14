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
"""Tests of titleblock.py: the templates of the collection (titleblocks/
of the source tree), their cells at a width, and the fields read back
from the strings QElectroTech draws in them; and, on the fixture
schema_indus.pdf, the template and fields of a folio."""

import os
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import titleblock as TB  # noqa: E402

FOLDER = os.path.normpath(os.path.join(HERE, "..", "..", "..", "titleblocks"))


def template(name):
    return next(t for t in TB.templates(FOLDER) if t.name == name)


def drawn(t, width, strings):
    """A Drawn title block of @p t at @p width: its cells, and in the
    cells named in @p strings (cell name -> string) that string."""
    rects = t.rects(width)
    texts = []
    for x, y, w, h, cell in rects:
        if cell.name in strings:
            texts.append((x + w / 2, y + h / 2, strings[cell.name]))
    return TB.Drawn(width, t.height, {r[:4] for r in rects}, texts)


@unittest.skipUnless(os.path.isdir(FOLDER), "no titleblocks/ beside tools/")
class TemplateTest(unittest.TestCase):
    def test_widths(self):
        # t22%;r100%;t22%: shares of the whole, then what is left
        self.assertEqual(template("default").widths(1040), [229, 582, 229])
        self.assertEqual(template("default").height, 50)
        # pixels and what is left
        iso = template("ISO7200_A4_V1")
        self.assertEqual(sum(iso.widths(1040)), 1040)
        self.assertEqual(iso.widths(1040)[1:], [50, 70, 165, 215, 35, 100, 35, 35])

    def test_rects_span(self):
        rects = {c.name: r for *r, c in template("default").rects(1040)}
        # the title spans both rows
        self.assertEqual(rects["title"], [229, 0, 582, 50])
        self.assertEqual(rects["author"], [0, 0, 229, 25])

    def test_recognise_and_read(self):
        t = template("default")
        d = drawn(t, 1040, {"author": "Autor: QElectroTech Team", "title": "Volet roulant",
                            "file": "Fisier: volet.qet", "folio": "Pagina: 1/3"})
        found, share = TB.recognise(TB.templates(FOLDER), d)
        self.assertEqual((found.name, share), ("default", 1.0))
        sure, unsure, odd = TB.read_cells(found, d)
        self.assertEqual(sure, {"author": "QElectroTech Team", "title": "Volet roulant",
                                "filename": "volet.qet", "folio": "1/3"})
        self.assertEqual((unsure, odd), ([], []))

    def test_changed_template_is_not_taken(self):
        # drawn like ISO7200_A4_V1 but with a string its cells cannot give
        t = template("ISO7200_A4_V1")
        d = drawn(t, 1040, {"title": "main loop"})
        self.assertEqual(TB.recognise(TB.templates(FOLDER), d)[0].name, "ISO7200_A4_V1")
        fixed = next(c for c in t.cells if c.values and "%" not in c.values[0]
                     and c.values[0].strip())
        d = drawn(t, 1040, {fixed.name: "SOMETHING ELSE"})
        self.assertTrue(TB.read_cells(t, d)[2])

    def test_unknown_size(self):
        d = TB.Drawn(1040, 47, {(0, 0, 500, 47)}, [])
        self.assertEqual(TB.recognise(TB.templates(FOLDER), d), (None, 0.0))

    def test_labels_without_template(self):
        sure, unsure = TB.read_labels(TB.templates(FOLDER), ["Author: IM", "Fisier", "x: y"])
        self.assertEqual(sure, {"author": "IM"})


# a template whose value backtracks: text after three variables
SLOW = """<titleblocktemplate name="slow"><logos/>
<grid cols="t100%;" rows="25;">
<field row="0" col="0" name="x" displaylabel="false">
<value><translation lang="en">%{a}-%{b}-%{c}.</translation></value>
<label><translation lang="en">X</translation></label></field>
</grid></titleblocktemplate>"""


class LongCellTest(unittest.TestCase):
    """A cell text longer than MAX_CELL_TEXT is matched with no template:
    a hostile PDF cannot make the match backtrack for long."""

    def setUp(self):
        self.start = time.time()

    def tearDown(self):
        self.assertLess(time.time() - self.start, 10, "took too long")

    def test_backtracking_template(self):
        t = TB.Template("slow", SLOW)
        text = "-" * (TB.MAX_CELL_TEXT + 1)
        d = TB.Drawn(1000, 25, {(0, 0, 1000, 25)}, [(500, 12, text)])
        sure, unsure, odd = TB.read_cells(t, d)
        self.assertEqual((sure, unsure, odd), ({}, [], [text]))
        # at the limit it is still matched (and fails, as it has no ".")
        d = TB.Drawn(1000, 25, {(0, 0, 1000, 25)}, [(500, 12, "-" * 100)])
        self.assertEqual(TB.read_cells(t, d)[2], ["-" * 100])

    @unittest.skipUnless(os.path.isdir(FOLDER), "no titleblocks/ beside tools/")
    def test_megabyte_cell(self):
        t = template("default")
        text = "Autor: " + "A" * 1000000
        d = drawn(t, 1040, {"author": text})
        self.assertEqual(TB.read_cells(t, d)[2], [text])
        self.assertEqual(TB.read_labels(TB.templates(FOLDER), [text]), ({}, []))

    @unittest.skipUnless(os.path.isdir(FOLDER), "no titleblocks/ beside tools/")
    def test_open_question(self):
        import types
        import pdf_to_qet as P
        t = template("default")
        d = drawn(t, 1040, {"author": "Author: " + "A" * 5000, "title": "Volet"})
        plan = P.ImportPlan("t")
        plan.folios = 1
        questions = []
        me = types.SimpleNamespace(fr=types.SimpleNamespace(titleblock=(0, 0, 1040, 50)),
                                   folio=0, title_texts=["x"], plan=plan, q=questions.append)
        old = TB.drawn
        TB.drawn = lambda paths, texts: d
        try:
            P.FolioBuilder.title_block(me, types.SimpleNamespace(left={"titleblock": []}),
                                       TB.templates(FOLDER))
        finally:
            TB.drawn = old
        self.assertTrue(any(f"1 texts longer than {TB.MAX_CELL_TEXT} characters not read "
                            f"(the longest: 5008 characters)" in q for q in questions), questions)
        self.assertFalse(any("A" * 100 in q for q in questions))
        fields = {o["property"]: o["value"] for o in plan.ops if o["op"] == "set_folio"}
        self.assertNotIn("author", fields)


class TemplateFileTest(unittest.TestCase):
    """A template file with a document type or entities, or too large, is
    skipped and named; the others are read."""

    def setUp(self):
        import tempfile
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)

    def write(self, name, data):
        with open(os.path.join(self.dir.name, name), "wb") as f:
            f.write(data)

    def test_skipped(self):
        self.write("good.titleblock", SLOW.encode())
        laughs = ('<!DOCTYPE t [<!ENTITY a "xxxxxxxxxx">'
                  + "".join(f'<!ENTITY {chr(98 + i)} "' + f"&{chr(97 + i)};" * 10 + '">'
                            for i in range(9)) + "]>" + SLOW.replace("%{a}", "&j;"))
        self.write("laughs.titleblock", laughs.encode())
        self.write("entity.titleblock", SLOW.replace("<grid", "<!ENTITY x 'y'><grid").encode())
        self.write("broken.titleblock", b"<titleblocktemplate>")
        self.write("big.titleblock", SLOW.encode() + b" " * TB.MAX_TEMPLATE_BYTES)
        skipped = []
        start = time.time()
        found = TB.templates(self.dir.name, skipped)
        self.assertLess(time.time() - start, 5)
        self.assertEqual([t.name for t in found], ["good"])
        why = dict(skipped)
        self.assertEqual(sorted(why), ["big.titleblock", "broken.titleblock",
                                       "entity.titleblock", "laughs.titleblock"])
        self.assertIn("document type or entities", why["laughs.titleblock"])
        self.assertIn("document type or entities", why["entity.titleblock"])
        self.assertIn("larger than", why["big.titleblock"])
        self.assertIn("not read", why["broken.titleblock"])

    @unittest.skipUnless(os.path.isdir(FOLDER), "no titleblocks/ beside tools/")
    def test_shipped_templates_are_all_read(self):
        skipped = []
        self.assertTrue(TB.templates(FOLDER, skipped))
        self.assertEqual(skipped, [])


@unittest.skipUnless(os.path.isdir(FOLDER), "no titleblocks/ beside tools/")
class FixtureTest(unittest.TestCase):
    def test_schema_indus(self):
        import pdf_reader as R
        import frame as F
        import symbol_index as SI
        import symbol_match as M
        import wires as W
        import pdf_to_qet as P
        from test_symbol_match import FIXTURES
        doc = R.PdfDocument.open(os.path.join(FIXTURES, "schema_indus.pdf"))
        index = SI.SymbolIndex.build([])
        plan = P.ImportPlan("t")
        plan.folios = 1
        P.plan_page(plan, 0, doc.pages()[0].content(), index, M.Matcher(index),
                    W.WireFinder(index), (), TB.templates(FOLDER))
        fields = {o["property"]: o["value"] for o in plan.ops if o["op"] == "set_folio"}
        self.assertEqual(fields, {"author": "QElectroTech Team",
                                  "title": "Equipement d'un volet roulant",
                                  "folio": "%id/%total"})
        self.assertEqual(plan.counts["templates"], 1)
        del F


if __name__ == "__main__":
    unittest.main()
