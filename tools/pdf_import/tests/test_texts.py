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
"""Tests of texts.py and of what pdf_to_qet.py does with the texts of
the elements: the label, the information and the text fields read back
from the PDF, and on a fixture the labels of schema_indus. The
operations of the scripting API are checked, not run: no QElectroTech
binary needed."""

import os
import shutil
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import pdf_reader as R  # noqa: E402
import symbol_index as SI  # noqa: E402
import symbol_match as M  # noqa: E402
import texts as T  # noqa: E402
import wires as W  # noqa: E402
import pdf_to_qet as P  # noqa: E402
import minipdf  # noqa: E402
from minipdf import field_text  # noqa: E402
from test_symbol_index import lamp, STYLE  # noqa: E402
from test_symbol_match import placed, FIXTURES  # noqa: E402

FONT = "Liberation Sans,{},-1,5,50,0,0,0,0,0,Regular"
# a lamp with a label field, a user field and a static text
FIELDS = (f'<dynamic_text x="12" y="-30" rotation="0" text_from="ElementInfo" '
          f'font="{FONT.format(9)}"><text></text><info_name>label</info_name></dynamic_text>'
          f'<dynamic_text x="12" y="0" rotation="0" text_from="UserText" '
          f'font="{FONT.format(7)}"><text>...</text></dynamic_text>'
          f'<text text="L" x="-8" y="6" size="6" rotation="0"/>')
LAMP_FIELDS = lamp("lampfields", text=FIELDS)
REPORT = f"""<definition type="element" width="20" height="20" hotspot_x="10" hotspot_y="10"
  link_type="next_report"><names><name lang="en">report</name></names><description>
  <polygon x1="-8" y1="-6" x2="6" y2="0" x3="-8" y3="6" closed="true" style="{STYLE}"/>
  <dynamic_text x="8" y="-8" text_from="ElementInfo" font="{FONT.format(9)}"><text></text>
   <info_name>label</info_name></dynamic_text>
  <terminal x="-8" y="0" orientation="w" name="" uuid="{{9}}"/>
 </description></definition>"""


def text(s, x=0.0, y=0.0, size=9.0):
    return T.LocalText(text=s, x=x, y=y, rotation=0.0, size=size)


class LabelOfTest(unittest.TestCase):
    """Which text is taken for the label."""

    def test_looks_like_label(self):
        for s in ("Q1", "KM12", "-X3", "4Q1", "XE:2", "H1.2", "XPE"):
            self.assertTrue(T.looks_like_label(s), s)
        for s in ("63A", "230VAC", "400/230VAC", "2,5mm²", "C", "1", "motor on", "I>"):
            self.assertFalse(T.looks_like_label(s), s)

    def test_largest_then_nearest(self):
        texts = [text("A1", 0, -20, 6), text("KM1", 30, -10, 9), text("KM2", 60, 40, 9)]
        self.assertEqual(T.label_of(texts).text, "KM1")
        field = {"x": 55.0, "y": 40.0, "size": 9.0}
        self.assertEqual(T.label_of(texts, field).text, "KM2")

    def test_terminal_names_are_no_label(self):
        texts = [text("X1", 0, -20, 9), text("X2", 0, 20, 9)]
        self.assertIsNone(T.label_of(texts, terminals=["X1", "X2"]))

    def test_a_text_alone_is_no_label(self):
        # alone by its element, a text that does not look like a label
        # is not taken for one (3a guessed as many wrong as right)
        self.assertIsNone(T.label_of([text("10A")]))
        self.assertIsNone(T.label_of([text("10A"), text("16A")]))


def fake_record(link_type="simple"):
    return {"texts": [], "terminals": [], "link_type": link_type,
            "fields": [{"from": "ElementInfo", "info": "label", "text": "", "x": 12.0,
                        "y": -30.0, "rotation": 0.0, "size": 9.0}]}


class ReadTest(unittest.TestCase):
    """read() on a record without a drawing: the decisions on labels."""

    def test_label_at_its_field(self):
        et = T.read(fake_record(), [text("Q1", 12, -30)])
        self.assertEqual((et.label.text, et.label_how, et.added), ("Q1", "field", []))

    def test_slave_gets_no_label(self):
        # QElectroTech shows the master's label there once linked, and
        # nothing before: the text stays a text of the element
        for where in ((12, -30), (40, 0)):
            et = T.read(fake_record("slave"), [text("KM1", *where)])
            self.assertIsNone(et.label)
            self.assertEqual([t.text for t in et.added], ["KM1"])
            self.assertFalse(et.unread)

    def test_terminal_keeps_its_label(self):
        et = T.read(fake_record("terminal"), [text("X0.3", 12, -30)])
        self.assertEqual(et.label.text, "X0.3")

    def test_largest_away_from_the_field(self):
        texts = [text("KM1", 40, 0, 9), text("A1", 0, -20, 6)]
        et = T.read(fake_record(), texts)
        self.assertEqual((et.label.text, et.label_how), ("KM1", "moved"))
        et = T.read(fake_record(), texts, largest=False)
        self.assertIsNone(et.label)
        self.assertTrue(et.unread)
        self.assertEqual(len(et.added), 2)

    def test_unread_label(self):
        et = T.read(fake_record(), [text("10A", 40, 0)])
        self.assertIsNone(et.label)
        self.assertTrue(et.unread)
        self.assertEqual([t.text for t in et.added], ["10A"])
        self.assertFalse(T.read(fake_record(), []).unread)


class SyntheticTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp()
        for name, xml in (("lampfields", LAMP_FIELDS), ("report", REPORT)):
            with open(os.path.join(cls.dir, name + ".elmt"), "w", encoding="utf-8") as f:
                f.write(xml)
        cls.index = SI.SymbolIndex.build([("custom://", cls.dir)])
        cls.drawing = SI.subpaths_of_definition(ET.fromstring(LAMP_FIELDS))
        cls.report = SI.subpaths_of_definition(ET.fromstring(REPORT))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def plan(self, elements):
        res, extra = minipdf.text_font()
        doc = R.PdfDocument(minipdf.build(minipdf.folio(elements=elements), resources=res,
                                          extra=extra))
        plan = P.ImportPlan("t")
        P.plan_page(plan, 0, doc.pages()[0].content(), self.index, M.Matcher(self.index),
                    W.WireFinder(self.index), [("custom://", self.dir)])
        return plan

    @staticmethod
    def ops_of(plan, x, y):
        ident = next(o["id"] for o in plan.ops
                     if o["op"] == "add_element" and (o["x"], o["y"]) == (x, y))
        return [o for o in plan.ops if o.get("element") == f"${ident}"]

    def test_label_where_its_field_starts(self):
        texts = [field_text(12, -30, "H1", 9), field_text(25, 10, "24V", 7),
                 field_text(-8, 6, "L", 6)]
        plan = self.plan([(placed(0, False, 300, 200), self.drawing, texts)])
        ops = self.ops_of(plan, 300.0, 200.0)
        self.assertIn({"op": "set_label", "folio": 0, "element": ops[0]["element"],
                       "label": "H1"}, ops)
        # the label field stays where the definition has it
        self.assertFalse([o for o in ops if o["op"] == "set_element_text" and o["index"] == 0])
        # the user field "..." is not drawn: emptied
        self.assertIn(("set_element_text", 1, "text", ""),
                      [(o["op"], o.get("index"), o.get("property"), o.get("value")) for o in ops])
        # 24V: a text of the element where the PDF has it; "L" is the drawing's
        added = [o for o in ops if o["op"] == "add_element_text"]
        self.assertEqual(len(added), 1)
        self.assertEqual((added[0]["source"], added[0]["value"]), ("text", "24V"))
        self.assertAlmostEqual(added[0]["x"], 25, delta=0.05)
        self.assertAlmostEqual(added[0]["y"], 10, delta=0.05)
        size = [o for o in ops if o["op"] == "set_element_text" and o["index"] == 2
                and o["property"] == "size"]
        self.assertEqual(size[0]["value"], "7")
        self.assertEqual(plan.counts["labels"], 1)
        self.assertEqual(plan.counts["element_texts"], 1)
        self.assertTrue(any("1 texts drawn with elements match no text field" in q
                            and '"24V" (300, 200)' in q for q in plan.questions))
        self.assertFalse(any("labels were read" in q for q in plan.questions))

    def test_moved_label_on_a_turned_element(self):
        plan = self.plan([(placed(90, False, 500, 300), self.drawing,
                           [field_text(-40, 10, "KM1", 9), field_text(12, 0, "...", 7)])])
        ops = self.ops_of(plan, 500.0, 300.0)
        self.assertIn("KM1", [o["label"] for o in ops if o["op"] == "set_label"])
        moved = {o["property"]: float(o["value"]) for o in ops
                 if o["op"] == "set_element_text" and o["index"] == 0}
        self.assertAlmostEqual(moved["x"], -40, delta=0.05)
        self.assertAlmostEqual(moved["y"], 10, delta=0.05)
        self.assertEqual(moved["rotation"], 0)
        self.assertNotIn("size", moved)
        # the user field shows its own text where the definition has it
        self.assertFalse([o for o in ops if o["op"] == "set_element_text" and o["index"] == 1])
        self.assertTrue(any("1 labels were read from a text that does not stand where"
                            in q and "KM1 (500, 300)" in q for q in plan.questions))

    def test_turned_text(self):
        plan = self.plan([(placed(0, False, 300, 200), self.drawing,
                           [field_text(-30, 40, "Q7", 9, angle=270)])])
        moved = {o["property"]: float(o["value"]) for o in self.ops_of(plan, 300.0, 200.0)
                 if o["op"] == "set_element_text" and o["index"] == 0}
        self.assertAlmostEqual(moved["x"], -30, delta=0.05)
        self.assertAlmostEqual(moved["y"], 40, delta=0.05)
        self.assertEqual(moved["rotation"], 270)

    def test_report_texts_are_not_its_label(self):
        plan = self.plan([(placed(0, False, 300, 200), self.report,
                           [field_text(8, -8, "5-A1", 9)])])
        ops = self.ops_of(plan, 300.0, 200.0)
        self.assertFalse([o for o in ops if o["op"] in ("set_label", "add_element_text")])
        self.assertTrue(any("1 texts of folio reports are not read" in q
                            for q in plan.questions))


class FixtureTest(unittest.TestCase):
    """schema_indus exported by QElectroTech: its labels (Q1, KM1, S1...)
    are user texts of definitions of version 0.3, read as labels."""

    def test_schema_indus_labels(self):
        root = os.path.join(FIXTURES, "elements")
        roots = [(name + "://", os.path.join(root, name)) for name in sorted(os.listdir(root))]
        index = SI.SymbolIndex.build(roots)
        doc = R.PdfDocument.open(os.path.join(FIXTURES, "schema_indus.pdf"))
        plan = P.ImportPlan("t")
        P.plan_page(plan, 0, doc.pages()[0].content(), index, M.Matcher(index),
                    W.WireFinder(index), roots)
        labels = {}
        places = {o["id"]: (o["x"], o["y"]) for o in plan.ops if o["op"] == "add_element"}
        for o in plan.ops:
            if o["op"] == "set_label":
                labels[places[o["element"][1:]]] = o["label"]
        self.assertEqual(labels[(220.0, 250.0)], "Q1")
        self.assertEqual(labels[(220.0, 140.0)], "X0.3")
        self.assertEqual(labels[(600.0, 220.0)], "S1")
        self.assertEqual(labels[(870.0, 540.0)], "H1")
        self.assertGreaterEqual(len(labels), 40)


if __name__ == "__main__":
    unittest.main()
