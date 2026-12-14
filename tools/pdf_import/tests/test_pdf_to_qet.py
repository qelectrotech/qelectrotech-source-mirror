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
"""Tests of the command line of pdf_to_qet.py: every way it ends before
QElectroTech is needed (wrong arguments, a PDF refused, a collection
missing or empty, a damaged PDF, a project attached to the PDF). No
QElectroTech binary needed.

    python -m unittest discover -s tools/pdf_import -p "test_*.py"
"""

import contextlib
import io
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import pdf_to_qet as P  # noqa: E402
import minipdf  # noqa: E402
from qet_sheet import symbols as S  # noqa: E402


class MainTest(unittest.TestCase):

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name
        self.common(os.path.join(self.dir, "no_collection"))

    def common(self, folder):
        old = S.COMMON
        S.COMMON = folder
        self.addCleanup(setattr, S, "COMMON", old)

    def pdf(self, data, name="in.pdf"):
        path = os.path.join(self.dir, name)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def run_main(self, *argv):
        """(exit code, standard output, standard error)."""
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = P.main(list(argv))
        return code, out.getvalue(), err.getvalue()

    def assertOneLineError(self, err, *parts):
        lines = err.splitlines()
        self.assertEqual(len(lines), 1, err)
        self.assertTrue(lines[0].startswith("error: "), err)
        self.assertNotIn("Traceback", err)
        for part in parts:
            self.assertIn(part, lines[0])

    def test_wrong_arguments(self):
        good = self.pdf(minipdf.build(minipdf.folio()))
        code, _, err = self.run_main()
        self.assertEqual(code, 2)
        self.assertIn("pdf_to_qet.py <file.pdf>", err)
        for argv, part in [((good, "--elements"), "--elements needs a folder"),
                           ((good, "--index-cache"), "--index-cache needs a file"),
                           ((good, "--target", "x.qet"), "unknown option --target"),
                           ((good, "a.qet", "b.qet"), "one PDF and one target at most")]:
            with self.subTest(argv=argv):
                code, _, err = self.run_main(*argv)
                self.assertEqual(code, 2)
                self.assertOneLineError(err, part)

    def test_missing_pdf(self):
        code, _, err = self.run_main(os.path.join(self.dir, "none.pdf"))
        self.assertEqual(code, 1)
        self.assertOneLineError(err, "none.pdf")

    def test_other_creator(self):
        path = self.pdf(minipdf.build(minipdf.folio(), creator="LibreOffice Draw"))
        code, _, err = self.run_main(path, os.path.join(self.dir, "out.qet"))
        self.assertEqual(code, 3)
        self.assertOneLineError(err, "not made by QElectroTech", "LibreOffice Draw")

    def test_collection_missing(self):
        path = self.pdf(minipdf.build(minipdf.folio()))
        code, _, err = self.run_main(path, os.path.join(self.dir, "out.qet"))
        self.assertEqual(code, 1)
        self.assertOneLineError(err, os.path.join(self.dir, "no_collection"), "does not exist")
        self.common("")
        code, _, err = self.run_main(path, os.path.join(self.dir, "out.qet"))
        self.assertEqual(code, 1)
        self.assertOneLineError(err, "QET_COMMON_ELEMENTS_DIR")

    def test_extra_collection_missing(self):
        empty = os.path.join(self.dir, "empty")
        os.makedirs(empty)
        self.common(empty)
        path = self.pdf(minipdf.build(minipdf.folio()))
        code, _, err = self.run_main(path, os.path.join(self.dir, "out.qet"),
                                     "--elements", os.path.join(self.dir, "mine"))
        self.assertEqual(code, 1)
        self.assertOneLineError(err, "--elements folder", os.path.join(self.dir, "mine"))

    def test_collection_without_definitions(self):
        # a folder that exists but holds no element: before, "built 0
        # definitions" and every drawing an element of the project only
        empty = os.path.join(self.dir, "empty")
        os.makedirs(empty)
        self.common(empty)
        path = self.pdf(minipdf.build(minipdf.folio()))
        code, out, err = self.run_main(path, os.path.join(self.dir, "out.qet"),
                                       "--index-cache", os.path.join(self.dir, "index.json"))
        self.assertEqual(code, 1)
        self.assertIn("0 definitions", out)
        self.assertOneLineError(err, "no element definition found in", empty)
        self.assertFalse(os.path.exists(os.path.join(self.dir, "out.qet")))

    def test_damaged_pdf(self):
        for name, data in [
                ("not a pdf", b"hello"),
                ("media box", minipdf.build(minipdf.folio(), media=("0", "0", "/W", "533"))),
                ("nesting", minipdf.build(b"[" * 100000))]:
            with self.subTest(name):
                empty = os.path.join(self.dir, "empty")
                os.makedirs(empty, exist_ok=True)
                with open(os.path.join(empty, "a.elmt"), "w", encoding="utf-8") as f:
                    f.write('<definition type="element" width="20" height="20" hotspot_x="10" '
                            'hotspot_y="10"><description><line x1="0" y1="-10" x2="0" '
                            'y2="10" style=""/></description></definition>')
                self.common(empty)
                code, _, err = self.run_main(self.pdf(data), os.path.join(self.dir, "out.qet"),
                                             "--index-cache", os.path.join(self.dir, "i.json"))
                self.assertEqual(code, 1)
                self.assertOneLineError(err)

    def test_unexpected_error_is_one_line(self):
        def boom(*args):
            raise KeyError("Kids\nsecond line")
        old = P.convert
        P.convert = boom
        self.addCleanup(setattr, P, "convert", old)
        code, _, err = self.run_main(self.pdf(b"%PDF-1.4"))
        self.assertEqual(code, 1)
        self.assertOneLineError(err, "KeyError", "please report it")

    def test_attached_project(self):
        data = ('<?xml version="1.0" encoding="UTF-8"?>\r\n<project title="Étude">\n'
                '</project>\n').encode("utf-8")
        path = self.pdf(minipdf.attach(minipdf.build(minipdf.folio(), names_object=True),
                                       "etude.qet", data))
        target = os.path.join(self.dir, "out", "etude.qet")
        # the collection is missing: the drawing is not read at all
        code, out, err = self.run_main(path, target)
        self.assertEqual((code, err), (0, ""))
        self.assertIn("the PDF carries its project (etude.qet); written byte for byte", out)
        self.assertTrue(out.rstrip().endswith("done: " + target))
        with open(target, "rb") as f:
            self.assertEqual(f.read(), data)
        self.assertFalse(os.path.exists(P.questions_path(target)))

    def test_damaged_attached_project_is_passed_over(self):
        path = self.pdf(minipdf.attach(minipdf.build(minipdf.folio()), "a.qet", b"<project/>",
                                       checksum=bytes(16)))
        target = os.path.join(self.dir, "a.qet")
        code, out, err = self.run_main(path, target)
        self.assertIn("attached project not used", out)
        self.assertFalse(os.path.exists(target))
        # the drawing is read instead, and here the collection is missing
        self.assertEqual(code, 1)
        self.assertOneLineError(err, "does not exist")


    def test_damaged_then_good_attached_project(self):
        data = b'<?xml version="1.0" encoding="UTF-8"?>\n<project>\n</project>\n'
        path = self.pdf(minipdf.attach(minipdf.build(minipdf.folio()), "a.qet", data,
                                       checksum=bytes(16), more=[dict(name="b.qet", data=data)]))
        target = os.path.join(self.dir, "b.qet")
        code, out, err = self.run_main(path, target)
        self.assertEqual((code, err), (0, ""))
        self.assertIn("attached project not used: The project attached to the PDF (a.qet) is "
                      "damaged", out)
        self.assertIn("the PDF carries its project (b.qet)", out)
        with open(target, "rb") as f:
            self.assertEqual(f.read(), data)

RICH = ('&lt;!DOCTYPE HTML PUBLIC &quot;-//W3C//DTD HTML 4.0//EN&quot; '
        '&quot;http://www.w3.org/TR/REC-html40/strict.dtd&quot;&gt;&#xa;&lt;html&gt;&lt;head&gt;'
        '&lt;/head>&lt;body style=&quot; font-family:\'Liberation Sans\'; font-size:9pt; '
        'font-weight:400;&quot;&gt;&#xa;&lt;p style=&quot; margin-top:0px;&quot;&gt;{}'
        '&lt;/p&gt;&lt;/body&gt;&lt;/html&gt;')


def free_input(text, x, y):
    return (f'<input font="Liberation Sans,9,-1,5,50,0,0,0,0,0,Regular" rotation="0" '
            f'text="{RICH.format(text)}" uuid="{{0}}" x="{x}" y="{y}"/>')


class TextSizesTest(unittest.TestCase):
    """The size of the texts of the folio, written after QElectroTech
    saved the project (the scripting API sets none)."""

    def test_sizes_written_per_folio(self):
        project = ("<project><diagram order=\"1\"><inputs>" + free_input("A &amp;amp; B", 10, 20)
                   + free_input("kept", 30, 40) + "</inputs></diagram>"
                   "<diagram order=\"2\"><inputs>" + free_input("A &amp;amp; B", 10, 20)
                   + "</inputs></diagram></project>")
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "p.qet")
            with open(path, "w", encoding="utf-8") as f:
                f.write(project)
            plan = P.ImportPlan("t")
            plan.text_sizes = {P._text_key(0, 10, 20, "A & B"): 14,
                               P._text_key(1, 10.04, 19.98, "A & B"): 6.5}
            self.assertEqual(P.set_text_sizes(path, plan), 2)
            with open(path, encoding="utf-8") as f:
                out = f.read()
        first, second = out.split("<diagram order=\"2\">")
        self.assertIn('font="Liberation Sans,14,-1', first)
        self.assertIn("font-size:14pt", first)
        # the text not placed by the import keeps its size
        self.assertEqual(first.count("font-size:9pt"), 1)
        self.assertIn('font="Liberation Sans,6.5,-1', second)
        self.assertIn("font-size:6.5pt", second)


class ClipTest(unittest.TestCase):
    """A text of the PDF quoted in an open question stays on one line and
    short, however long the PDF makes it."""

    def test_short_text_unchanged(self):
        self.assertEqual(P._clip("-K1"), "-K1")

    def test_line_break(self):
        self.assertEqual(P._clip("Offset\nnull"), "Offset null")

    def test_megabyte(self):
        clipped = P._clip("A" * 1000000 + "\n")
        self.assertEqual(clipped, "A" * P.QUOTED + "... (1000001 characters)")


if __name__ == "__main__":
    unittest.main()
