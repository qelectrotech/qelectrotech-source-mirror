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
"""Tests of wires.py, of the stacked elements of symbol_match and of the
plan pdf_to_qet.py makes: wires joined at the terminals they end on, a
crossing without a junction, a junction, a free end, the choice between
definitions drawn alike (by their terminals, then by the names of their
terminals), elements drawn at the same place, and the
operations of the scripting API (not run: no QElectroTech binary
needed). On the fixture PDFs the nets found are checked against the nets
their .qet holds (expected.json, written once with the dev binary)."""

import json
import math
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
import wires as W  # noqa: E402
import pdf_to_qet as P  # noqa: E402
import texts as T  # noqa: E402
import minipdf  # noqa: E402
from minipdf import field_text  # noqa: E402
from test_symbol_index import lamp, STYLE  # noqa: E402
from test_symbol_match import placed, EXPECTED, FIXTURES  # noqa: E402

# the lamp drawn alike, with its terminals left and right
LAMP_SIDES = lamp("lampsides").replace(
    'x="0" y="-20" orientation="n"', 'x="-20" y="0" orientation="w"').replace(
    'x="0" y="20" orientation="s"', 'x="20" y="0" orientation="e"')
# drawn like the lamp; its terminals are named X1 and X2, the lamp's 1 and 2
LAMP_X = lamp("lampx").replace('name="1"', 'name="X1"').replace('name="2"', 'name="X2"')
BAR = f"""<definition type="element" width="20" height="40" hotspot_x="10" hotspot_y="20"
  link_type="simple"><names><name lang="en">bar</name></names><description>
  <line x1="-5" y1="-12" x2="5" y2="12" end1="none" end2="none" style="{STYLE}"/>
  <terminal x="0" y="-20" orientation="n" name="1" uuid="{{3}}"/>
 </description></definition>"""


def nets_of(pw):
    return sorted(sorted((round(t.x, 1), round(t.y, 1)) for t in n) for n in pw.nets())


class SyntheticBase(unittest.TestCase):
    """Definitions in a temporary folder, their index and finders, and the
    helpers to draw and read a page of them; no tests of its own, so the
    classes below run theirs once each."""

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp()
        for name, xml in (("lamp", lamp()), ("lampsides", LAMP_SIDES), ("bar", BAR)):
            with open(os.path.join(cls.dir, name + ".elmt"), "w", encoding="utf-8") as f:
                f.write(xml)
        cls.index = SI.SymbolIndex.build([("custom://", cls.dir)])
        cls.matcher = M.Matcher(cls.index)
        cls.finder = W.WireFinder(cls.index)
        cls.lamp = SI.subpaths_of_definition(ET.fromstring(lamp()))
        cls.bar = SI.subpaths_of_definition(ET.fromstring(BAR))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def content(self, elements, wires=(), dots=()):
        return R.PdfDocument(minipdf.build(minipdf.folio(elements=elements, wires=wires,
                                                         dots=dots))).pages()[0].content()

    def run_page(self, elements, wires=(), dots=()):
        content = self.content(elements, wires, dots)
        fr = F.detect(content)
        ps = self.matcher.page(content, fr)
        return ps, self.finder.page(ps, fr)

    def lamps(self, *places):
        return [(placed(0, False, x, y), self.lamp) for x, y in places]


class Synthetic(SyntheticBase):
    """Wires, junctions and the choice of a definition on pages drawn here."""

    def test_wire_between_terminals(self):
        ps, pw = self.run_page(self.lamps((300, 200), (300, 300)), [[(300, 220), (300, 280)]])
        self.assertEqual(nets_of(pw), [[(300.0, 220.0), (300.0, 280.0)]])
        self.assertEqual(pw.shapes, [])

    def test_crossing_without_junction_is_not_joined(self):
        # one wire down from (300, 220), one across from (270, 250): they cross at (300, 250)
        elements = self.lamps((300, 200), (300, 300))
        elements += [(placed(90, False, 250, 250), self.lamp), (placed(90, False, 350, 250), self.lamp)]
        ps, pw = self.run_page(elements, [[(300, 220), (300, 280)], [(270, 250), (330, 250)]])
        self.assertEqual(nets_of(pw), [[(270.0, 250.0), (330.0, 250.0)],
                                       [(300.0, 220.0), (300.0, 280.0)]])

    def test_junction_joins_through_the_terminal(self):
        # two wires leave the terminal at (500, 220) and part at the dot (500, 250)
        elements = self.lamps((500, 200), (450, 300), (550, 300))
        wires = [[(500, 220), (500, 250), (450, 250), (450, 280)],
                 [(500, 220), (500, 250), (550, 250), (550, 280)]]
        ps, pw = self.run_page(elements, wires, dots=[(500, 250)])
        self.assertEqual(nets_of(pw), [[(450.0, 280.0), (500.0, 220.0), (550.0, 280.0)]])
        self.assertEqual(pw.junctions, [(500.0, 250.0)])

    def test_free_end_is_a_question(self):
        ps, pw = self.run_page(self.lamps((700, 200)), [[(700, 220), (700, 260)]])
        self.assertEqual(pw.wires, [])
        self.assertEqual(len(pw.shapes), 1)
        self.assertTrue(any("(700, 260) on no terminal" in q for q in pw.questions))

    def test_choice_by_terminals(self):
        # the lamp and lampsides draw alike: the wires say which one it is
        elements = self.lamps((300, 450), (400, 450), (600, 450), (600, 550))
        wires = [[(320, 450), (380, 450)], [(600, 470), (600, 530)]]
        ps, pw = self.run_page(elements, wires)
        chosen = {(round(m.position[0]), round(m.position[1])):
                  self.index.records[pw.choice[id(m)]]["path"] for m in ps.elements}
        self.assertEqual(chosen[(300, 450)], "custom://lampsides.elmt")
        self.assertEqual(chosen[(600, 450)], "custom://lamp.elmt")
        self.assertEqual(len(pw.wires), 2)
        self.assertFalse(any("(300, 450) is drawn alike" in q for q in pw.questions))

    def test_choice_without_wires_is_the_rule_and_a_question(self):
        ps, pw = self.run_page(self.lamps((300, 450)))
        m = [m for m in ps.elements if m.position == (300.0, 450.0)][0]
        # equal paths in length: the first by name
        self.assertEqual(self.index.records[pw.choice[id(m)]]["path"], "custom://lamp.elmt")
        self.assertTrue(any("(300, 450) is drawn alike by 2 definitions" in q for q in pw.questions))

    def test_same_drawing_twice_at_one_place(self):
        # two lamps placed at the same point share the transform
        content = self.content([(placed(0, False, 300, 300), self.lamp + self.lamp)])
        ps = self.matcher.page(content, F.detect(content))
        here = [m for m in ps.elements if m.position == (300.0, 300.0)]
        self.assertEqual(len(here), 2)
        self.assertTrue(all(m.method == "exact" for m in here))
        self.assertTrue(ps.balance()["adds_up"])

    def test_different_drawings_at_one_place_stay_the_projects(self):
        # not split into elements of the index: kept whole, and asked about
        content = self.content([(placed(0, False, 300, 300), self.lamp + self.bar)])
        ps = self.matcher.page(content, F.detect(content))
        self.assertEqual([m.position for m in ps.elements if m.position == (300.0, 300.0)], [])
        self.assertEqual(len([m for m in ps.project if m.position == (300.0, 300.0)]), 1)
        self.assertTrue(any("(300, 300) matches no element" in q for q in ps.questions))

    def test_wire_on_project_element_makes_a_terminal(self):
        # minipdf's own element at (100, 90): a dashed line down to (100, 110)
        ps, pw = self.run_page(self.lamps((100, 200)), [[(100, 110), (100, 180)]])
        self.assertEqual(len(pw.wires), 1)
        t = pw.wires[0].a
        self.assertTrue(t.deduced)
        self.assertEqual((t.x, t.y, t.orientation), (100.0, 110.0, "s"))

    def test_plan_operations(self):
        elements = [(placed(90, True, 300, 200), self.lamp), (placed(0, False, 300, 300), self.lamp)]
        content = self.content(elements, [[(320, 200), (340, 200), (340, 260), (300, 260),
                                           (300, 280)]])
        plan = P.ImportPlan("t")
        P.plan_page(plan, 0, content, self.index, self.matcher, self.finder,
                    [("custom://", self.dir)])
        ops = plan.ops
        kinds = [o["op"] for o in ops]
        self.assertEqual(kinds.count("add_element"), 3)          # 2 lamps, 1 project element
        first = next(i for i, o in enumerate(ops) if o["op"] == "add_element"
                     and (o["x"], o["y"]) == (300, 200))
        # the mirror comes before the rotation
        self.assertEqual([o["op"] for o in ops[first + 1:first + 3]],
                         ["mirror_element", "rotate_element"])
        self.assertEqual(ops[first + 2]["angle"], 90)
        self.assertTrue(ops[first]["path"].startswith("custom://pdf_import/custom/"))
        con = [o for o in ops if o["op"] == "add_conductor"]
        self.assertEqual(len(con), 1)
        # mirrored and turned, the first lamp's terminal 1 (0, -20) lies at (320, 200)
        self.assertEqual((con[0]["from_terminal"], con[0]["to_terminal"]), ("{1}", "{1}"))
        self.assertNotEqual(con[0]["from"], con[0]["to"])
        path = [o for o in ops if o["op"] == "set_conductor_path"]
        self.assertEqual(path[0]["corners"], "340,200;340,260;300,260")
        # the drawing at (100, 90) is written as a definition of its own
        self.assertEqual(len(plan.definitions), 1)
        xml = next(iter(plan.definitions.values()))
        drawn = ET.fromstring(xml).find("description")
        self.assertTrue(drawn.findall("polygon") or drawn.findall("line"))
        self.assertIn("custom/lamp.elmt", plan.copies)
        self.assertTrue(any(o["op"] == "set_folio_border" and o["property"] == "columns"
                            and o["value"] == "17" for o in ops))


# a terminal block and a junction, typed so that QElectroTech joins their
# terminals into one net, drawn unlike the lamp and the bar
BLOCK = f"""<definition type="element" width="20" height="40" hotspot_x="10" hotspot_y="20"
  link_type="terminal"><names><name lang="en">block</name></names><description>
  <line x1="-5" y1="-5" x2="5" y2="5" end1="none" end2="none" style="{STYLE}"/>
  <line x1="-5" y1="5" x2="5" y2="-5" end1="none" end2="none" style="{STYLE}"/>
  <line x1="0" y1="-20" x2="0" y2="-5" end1="none" end2="none" style="{STYLE}"/>
  <terminal x="0" y="-20" orientation="n" name="1" uuid="{{5}}"/>
  <terminal x="0" y="20" orientation="s" name="2" uuid="{{6}}"/>
 </description></definition>"""
NODE = f"""<definition type="element" width="20" height="20" hotspot_x="10" hotspot_y="10"
  link_type="junction"><names><name lang="en">node</name></names><description>
  <line x1="-8" y1="0" x2="8" y2="3" end1="none" end2="none" style="{STYLE}"/>
  <terminal x="-10" y="0" orientation="w" name="1" uuid="{{7}}"/>
  <terminal x="10" y="0" orientation="e" name="2" uuid="{{8}}"/>
 </description></definition>"""


class JoiningElementsTest(unittest.TestCase):
    """Elements typed terminal or junction are listed in the open
    questions: their terminals are one net in QElectroTech, where an older
    definition drawn alike, typed simple, kept them apart (review of
    #2138: schema_indus has 49 nets, its import 28)."""

    def test_listed_per_definition(self):
        folder = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, folder)
        for name, xml in (("lamp", lamp()), ("block", BLOCK), ("node", NODE)):
            with open(os.path.join(folder, name + ".elmt"), "w", encoding="utf-8") as f:
                f.write(xml)
        index = SI.SymbolIndex.build([("custom://", folder)])
        block = SI.subpaths_of_definition(ET.fromstring(BLOCK))
        node = SI.subpaths_of_definition(ET.fromstring(NODE))
        elements = [(placed(0, False, 100 + 60 * i, 300), block) for i in range(12)]
        elements += [(placed(0, False, 400, 450), node),
                     (placed(0, False, 600, 450), SI.subpaths_of_definition(ET.fromstring(lamp())))]
        content = R.PdfDocument(minipdf.build(minipdf.folio(elements=elements))).pages()[0].content()
        plan = P.ImportPlan("t")
        P.plan_page(plan, 0, content, index, M.Matcher(index), W.WireFinder(index),
                    [("custom://", folder)])
        joined = [q for q in plan.questions if "terminals into one net" in q]
        self.assertEqual(len(joined), 2, joined)
        blocks = next(q for q in joined if "block.elmt" in q)
        nodes = next(q for q in joined if "node.elmt" in q)
        self.assertTrue(blocks.startswith("Folio 1: 12 elements custom://block.elmt (type terminal) "
                                          "join their terminals into one net: (100, 300), (160, 300)"),
                        blocks)
        self.assertEqual(blocks.count("("), 10 + 1)            # 10 positions shown, and the type
        self.assertIn("(640, 300), ...; an older definition drawn alike may keep them apart", blocks)
        self.assertTrue(nodes.startswith("Folio 1: 1 element custom://node.elmt (type junction) joins "
                                         "its terminals into one net: (400, 450); "), nodes)
        self.assertFalse(any("lamp.elmt" in q and "one net" in q for q in plan.questions))


class GridTest(unittest.TestCase):
    def test_on_the_grid_only_when_near_it(self):
        self.assertEqual(P._snap(299.99999965), 300.0)
        self.assertEqual(P._snap(300.04), 300.0)
        # further off: left where the PDF has it, so its wires still meet it
        self.assertEqual(P._snap(300.3), 300.3)
        self.assertEqual(P._snap(114.0), 114.0)


def near(p, points, tol=1.6):
    return next((q for q in points if math.hypot(p[0] - q[0], p[1] - q[1]) <= tol), None)


class TerminalNamesTest(unittest.TestCase):
    """Definitions drawn alike, told apart by the names of their
    terminals drawn by them."""

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp()
        for name, xml in (("lamp", lamp()), ("lampx", LAMP_X)):
            with open(os.path.join(cls.dir, name + ".elmt"), "w", encoding="utf-8") as f:
                f.write(xml)
        cls.index = SI.SymbolIndex.build([("custom://", cls.dir)])
        cls.drawing = SI.subpaths_of_definition(ET.fromstring(lamp()))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def choose(self, names):
        texts = [field_text(4, -28, names[0], 6), field_text(2, 12, names[1], 6)] if names else []
        res, extra = minipdf.text_font()
        content = R.PdfDocument(minipdf.build(minipdf.folio(
            elements=[(placed(0, False, 300, 200), self.drawing, texts)]), resources=res,
            extra=extra)).pages()[0].content()
        fr = F.detect(content)
        ps = M.Matcher(self.index).page(content, fr)
        pw = W.WireFinder(self.index).page(ps, fr)
        m = next(m for m in ps.elements if m.position == (300.0, 200.0))
        return self.index.records[pw.choice[id(m)]]["path"], pw.questions

    def test_names_decide(self):
        path, questions = self.choose(("X1", "X2"))
        self.assertEqual(path, "custom://lampx.elmt")
        self.assertFalse(any("drawn alike" in q for q in questions))
        self.assertFalse(any("the PDF shows" in q for q in questions))

    def test_without_names_the_rule(self):
        path, questions = self.choose(None)
        self.assertEqual(path, "custom://lamp.elmt")
        self.assertTrue(any("(300, 200) is drawn alike by 2 definitions" in q for q in questions))

    def test_names_of_none_are_a_question(self):
        path, questions = self.choose(("A1", "A2"))
        self.assertEqual(path, "custom://lamp.elmt")
        self.assertTrue(any("(300, 200) is drawn alike by 2 definitions" in q for q in questions))
        self.assertTrue(any("the PDF shows A1 by terminal 1, A2 by terminal 2 of "
                            "custom://lamp.elmt; no definition drawn alike names" in q
                            for q in questions), questions)


class WireNumbers(SyntheticBase):
    """The texts of conductors: where QElectroTech draws them
    (Conductor::posForText()), and the potentials they number."""

    # lamp A at (300, 200) joined below to lamp B at (300, 300), and from
    # the same terminal to lamp C at (400, 300): one potential, two wires
    WIRES = [[(300, 220), (300, 280)], [(300, 220), (300, 250), (400, 250), (400, 280)]]

    def plan(self, wire_texts=(), texts=()):
        res, extra = minipdf.text_font()
        content = R.PdfDocument(minipdf.build(minipdf.folio(
            elements=self.lamps((300, 200), (300, 300), (400, 300)), wires=self.WIRES,
            wire_texts=wire_texts, texts=texts), resources=res, extra=extra)).pages()[0].content()
        plan = P.ImportPlan("t")
        P.plan_page(plan, 0, content, self.index, self.matcher, self.finder,
                    [("custom://", self.dir)])
        return plan

    @staticmethod
    def numbers(plan):
        return [o["value"] for o in plan.ops if o["op"] == "set_conductor"
                and o["property"] == "num"]

    def test_anchor(self):
        self.assertEqual(T.wire_anchor([(300, 220), (300, 280)]), (300, 250, "v"))
        self.assertEqual(T.wire_anchor([(10, 0), (0, 0)]), (5, 0, "h"))
        # not straight: the middle of the longest segment, the first of them
        self.assertEqual(T.wire_anchor(self.WIRES[1]), (350, 250, "h"))
        self.assertEqual(T.wire_anchor([(0, 0), (0, 20), (20, 20), (20, 40)]), (0, 10, "v"))

    def test_number_on_every_wire(self):
        # right of the vertical wire, turned 270; below the horizontal one
        plan = self.plan({0: [minipdf.wire_text(311, 250, "X12", 7, 270)],
                          1: [minipdf.wire_text(350, 261, "X12", 7)]})
        self.assertEqual(self.numbers(plan), ["X12"])
        props = {o["property"]: o["value"] for o in plan.ops if o["op"] == "set_conductor"}
        self.assertEqual(props, {"num": "X12", "numsize": "7", "displaytext": "true"})
        self.assertEqual(plan.counts["wire_numbers"], 1)
        self.assertFalse(any(o["op"] == "add_text" or o["op"] == "set_conductor_default"
                             and o["property"] == "onetextperfolio" for o in plan.ops))

    def test_one_number_per_potential(self):
        # above the wire this time (the other alignment)
        plan = self.plan({1: [minipdf.wire_text(350, 241, "7", 7)]})
        self.assertEqual(self.numbers(plan), ["7"])
        default = [o for o in plan.ops if o["op"] == "set_conductor_default"
                   and o["property"] == "onetextperfolio"]
        self.assertEqual(default, [{"op": "set_conductor_default", "folio": 0,
                                    "property": "onetextperfolio", "value": "true"}])
        # set before the elements and conductors of the folio
        self.assertLess(plan.ops.index(default[0]),
                        next(i for i, o in enumerate(plan.ops) if o["op"] == "add_element"))

    def test_different_numbers_stay_texts(self):
        plan = self.plan({0: [minipdf.wire_text(311, 250, "1", 7, 270)],
                          1: [minipdf.wire_text(350, 261, "2", 7)]})
        self.assertEqual(self.numbers(plan), [])
        self.assertEqual(sorted(o["text"] for o in plan.ops if o["op"] == "add_text"), ["1", "2"])
        self.assertTrue(any("different numbers" in q for q in plan.questions))

    def test_texts_of_the_folio(self):
        # by the wire but not where its number goes; and far from any wire
        plan = self.plan(texts=[minipdf.wire_text(350, 226, "note", 9),
                                minipdf.wire_text(700, 400, "free", 12)])
        self.assertEqual(self.numbers(plan), [])
        added = {o["text"]: o for o in plan.ops if o["op"] == "add_text"}
        self.assertEqual(sorted(added), ["free", "note"])
        self.assertTrue(any("not where QElectroTech puts its number" in q and "note" in q
                            for q in plan.questions))
        self.assertFalse(any("free" in q for q in plan.questions))
        self.assertEqual(plan.counts["free_texts"], 2)
        size = {k[3]: v for k, v in plan.text_sizes.items()}
        self.assertEqual(size, {"note": 9, "free": 12})


class FixtureNets(unittest.TestCase):
    """The nets found on the fixture PDFs against those of their .qet."""

    # identical nets per fixture and page, at least (the rest: wires
    # that end on elements drawn only by texts, which PR 2 reads)
    MINIMUM = {"schema_indus.pdf": [49], "Easysolar-16Sbattery.pdf": [53],
               "ArduinoLCD.pdf": [11, 8, 18]}

    @classmethod
    def setUpClass(cls):
        root = os.path.join(FIXTURES, "elements")
        cls.index = SI.SymbolIndex.build([(name + ":", os.path.join(root, name))
                                          for name in sorted(os.listdir(root))])
        cls.matcher = M.Matcher(cls.index)
        cls.finder = W.WireFinder(cls.index)

    def test_nets(self):
        for pdf, entry in sorted(EXPECTED.items()):
            pages = R.PdfDocument.open(os.path.join(FIXTURES, pdf)).pages()
            for n, (page, want) in enumerate(zip(pages, entry["pages"])):
                with self.subTest(pdf=pdf, page=n + 1):
                    content = page.content()
                    fr = F.detect(content)
                    pw = self.finder.page(self.matcher.page(content, fr), fr)
                    expected = [set(map(tuple, net)) for net in want["nets"]]
                    points = set().union(*expected) if expected else set()
                    owner = {p: i for i, net in enumerate(expected) for p in net}
                    same = 0
                    for net in pw.nets():
                        got = {near((t.x, t.y), points) or (t.x, t.y) for t in net}
                        nets = {owner.get(p) for p in got}
                        # never two nets of the original joined
                        self.assertLessEqual(len(nets - {None}), 1, sorted(got))
                        if None not in nets and got == expected[nets.pop()]:
                            same += 1
                    self.assertGreaterEqual(same, self.MINIMUM[pdf][n])


if __name__ == "__main__":
    unittest.main()
