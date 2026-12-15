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
"""Tests of symbol_index: Qt's paths for each primitive, the keys, the
groups of definitions that look the same and the cache. No QElectroTech
binary needed."""

import math
import os
import shutil
import sys
import tempfile
import time
import unittest
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import symbol_index as SI  # noqa: E402

STYLE = "line-style:normal;line-weight:normal;filling:none;color:black"
LAMP = f"""<definition type="element" width="40" height="40" hotspot_x="20" hotspot_y="20"
  link_type="simple">
 <names><name lang="en">{{name}}</name></names>
 <kindInformations><kindInformation name="type">{{kind}}</kindInformation></kindInformations>
 <description>
  <circle x="-10" y="-10" diameter="20" style="{STYLE}" antialias="true"/>
  <line x1="-7" y1="-7" x2="7" y2="7" end1="none" end2="simple" length1="1.5" length2="3" style="{STYLE}"/>
  <arc x="-10" y="-10" width="20" height="20" start="30" angle="100" style="{STYLE}"/>
  <rect x="-15" y="-15" width="30" height="30" rx="2" ry="2" style="{STYLE}"/>
  <polygon x1="0" y1="10" x2="0" y2="20" x3="5" y3="20" closed="false" style="{STYLE}"/>
  {{text}}
  <terminal x="0" y="-20" orientation="n" name="1" uuid="{{{{1}}}}"/>
  <terminal x="0" y="20" orientation="s" name="2" uuid="{{{{2}}}}"/>
 </description>
</definition>
"""


def lamp(name="lamp", kind="simple", text=""):
    return LAMP.format(name=name, kind=kind, text=text)


def record(xml, path="x.elmt"):
    return SI.definition_record(ET.fromstring(xml), path)


class QtPathsTest(unittest.TestCase):
    def test_ellipse_is_four_cubics_from_the_right(self):
        p = SI.Path()
        p.add_ellipse(-10, -10, 20, 20)
        start, segs, closed = p.subpaths[0]
        self.assertEqual(start, (10, 0))
        self.assertTrue(closed)
        self.assertEqual([s[0] for s in segs], ["C"] * 4)
        # the first control point lies on the tangent, KAPPA of the radius down
        self.assertAlmostEqual(segs[0][2][1], 10 * SI.KAPPA)
        # going round the way Qt does: through the bottom first (y down)
        self.assertEqual(segs[0][4], (0, 10))

    def test_arc_angles_and_quarter(self):
        self.assertEqual(SI.t_for_arc_angle(0), 0.0)
        self.assertEqual(SI.t_for_arc_angle(90), 1.0)
        start, curves = SI.curves_for_arc(-10, -10, 20, 20, 0, 90)
        self.assertEqual(start, (10, 0))
        self.assertEqual(len(curves), 1)
        end = curves[-1][2]
        self.assertAlmostEqual(end[0], 0)
        self.assertAlmostEqual(end[1], -10)       # 90 degrees counter-clockwise: up
        # an arc of 45 degrees ends on the circle
        start, curves = SI.curves_for_arc(-10, -10, 20, 20, 0, 45)
        x, y = curves[-1][2]
        self.assertAlmostEqual(math.hypot(x, y), 10, places=6)

    def test_rounded_rect_corners(self):
        p = SI.Path()
        p.add_rounded_rect(0, 0, 30, 20, 3, 3)
        kinds = [s[0] for s in p.subpaths[0][1]]
        self.assertEqual(kinds.count("C"), 4)
        p = SI.Path()
        p.add_rounded_rect(0, 0, 30, 20, 0, 0)
        self.assertEqual([s[0] for s in p.subpaths[0][1]], ["L"] * 4)

    def test_line_end_shortens_the_line(self):
        root = ET.fromstring(f'<line x1="0" y1="0" x2="10" y2="0" end1="none" end2="simple" '
                             f'length1="1.5" length2="2" style="{STYLE}"/>')
        paths = SI.primitive_paths(root)
        self.assertEqual([info["kind"] for _, info in paths], ["line-end", "line"])
        end = paths[0][0].subpaths[0]
        self.assertEqual(end[1][0][2], (10, 0))                # the arrow's tip
        line = paths[1][0].subpaths[0][1][0]
        self.assertAlmostEqual(line[2][0], 9.5)                # stopped half a pen width short


class RecordTest(unittest.TestCase):
    def test_record(self):
        r = record(lamp(text='<text x="12" y="0" size="5" text="H1"/>'), "custom://lamp.elmt")
        self.assertEqual(r["path"], "custom://lamp.elmt")
        self.assertEqual(r["names"], {"en": "lamp"})
        self.assertEqual(r["kind"], {"type": "simple"})
        self.assertEqual([(t["x"], t["y"], t["orientation"]) for t in r["terminals"]],
                         [(0, -20, "n"), (0, 20, "s")])
        self.assertEqual([t["text"] for t in r["texts"]], ["H1"])
        self.assertEqual(r["primitives"], {"circle": 1, "line-end": 1, "line": 1,
                                           "arc": 1, "rect": 1, "polygon": 1})
        self.assertTrue(r["exact"])
        self.assertTrue(r["drawing"].endswith("#H1"))
        self.assertEqual(len(SI.unpack_samples(r["samples"])) > 50, True)
        self.assertEqual(r["fields"], [])

    def test_text_fields(self):
        fields = ('<dynamic_text x="12" y="-30" rotation="90" text_from="ElementInfo" '
                  'font="Liberation Sans,9,-1,5,50,0,0,0,0,0,Regular"><text></text>'
                  '<info_name>label</info_name></dynamic_text>'
                  '<dynamic_text x="5" y="2.5" text_from="UserText" font="bad"><text>...</text>'
                  '</dynamic_text>')
        r = record(lamp(text=fields))
        # in the order the element numbers its text fields
        self.assertEqual(r["fields"], [
            {"from": "ElementInfo", "info": "label", "text": "", "x": 12.0, "y": -30.0,
             "rotation": 90.0, "size": 9.0},
            {"from": "UserText", "info": "", "text": "...", "x": 5.0, "y": 2.5,
             "rotation": 0.0, "size": None}])
        # fields are not part of the drawing
        self.assertEqual(r["exact"], record(lamp())["exact"])

    def test_key_ignores_order_and_direction(self):
        a = record(lamp())
        swapped = lamp().replace('x1="-7" y1="-7" x2="7" y2="7" end1="none" end2="simple"',
                                 'x1="7" y1="7" x2="-7" y2="-7" end1="simple" end2="none"')
        swapped = swapped.replace("length1=\"1.5\" length2=\"3\"", "length1=\"3\" length2=\"1.5\"")
        moved = lamp()
        lines = moved.split("\n")
        circle = next(i for i, l in enumerate(lines) if "<circle" in l)
        poly = next(i for i, l in enumerate(lines) if "<polygon" in l)
        lines[circle], lines[poly] = lines[poly], lines[circle]
        self.assertEqual(record("\n".join(lines))["exact"], a["exact"])
        self.assertEqual(record(swapped)["exact"], a["exact"])

    def test_key_sees_a_moved_primitive(self):
        a = record(lamp())
        b = record(lamp().replace('x1="0" y1="10" x2="0"', 'x1="0" y1="10.5" x2="0"'))
        self.assertNotEqual(a["exact"], b["exact"])


class IndexTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.collection = os.path.join(self.dir, "elements")
        os.makedirs(os.path.join(self.collection, "a"))
        os.makedirs(os.path.join(self.collection, "b"))
        self.write("a/lamp.elmt", lamp("lamp"))
        self.write("b/signal.elmt", lamp("signal lamp", kind="other"))    # same drawing
        self.write("b/marked.elmt", lamp("marked", text='<text x="12" y="0" size="5" text="X"/>'))

    def tearDown(self):
        shutil.rmtree(self.dir)

    def write(self, rel, text):
        with open(os.path.join(self.collection, rel), "w", encoding="utf-8") as f:
            f.write(text)

    def test_same_drawing_same_group(self):
        index = SI.SymbolIndex.build([("custom://", self.collection)])
        paths = {r["path"]: i for i, r in enumerate(index.records)}
        lamp_i, signal_i = paths["custom://a/lamp.elmt"], paths["custom://b/signal.elmt"]
        self.assertEqual(sorted(index.group_of(lamp_i)), sorted([lamp_i, signal_i]))
        # a static text tells definitions apart that are otherwise drawn alike
        marked_i = paths["custom://b/marked.elmt"]
        self.assertEqual(index.group_of(marked_i), [marked_i])
        self.assertEqual(len(index.by_exact[index.records[marked_i]["exact"]]), 3)

    def test_cache_is_rebuilt_when_the_collection_changes(self):
        roots = [("custom://", self.collection)]
        cache = os.path.join(self.dir, "index.json")
        index, _, how = SI.SymbolIndex.load_or_build(roots, cache)
        self.assertEqual((how, len(index.records)), ("built", 3))
        index, _, how = SI.SymbolIndex.load_or_build(roots, cache)
        self.assertEqual((how, len(index.records)), ("loaded", 3))
        self.write("a/new.elmt", lamp("new"))
        index, _, how = SI.SymbolIndex.load_or_build(roots, cache)
        self.assertEqual((how, len(index.records)), ("built", 4))
        os.utime(os.path.join(self.collection, "a", "new.elmt"), (time.time() + 10, time.time() + 10))
        index, _, how = SI.SymbolIndex.load_or_build(roots, cache)
        self.assertEqual(how, "built")


if __name__ == "__main__":
    unittest.main()
