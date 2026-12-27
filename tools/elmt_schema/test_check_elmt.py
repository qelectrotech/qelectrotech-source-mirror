#!/usr/bin/env python3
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
"""Tests for elmt.xsd and check_elmt.py: a valid symbol passes, and each
kind of mistake is caught, with both schema engines (lxml when installed,
the system libxml2 always).

    python3 test_check_elmt.py
"""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_elmt  # noqa: E402

STYLE = 'style="line-style:normal;line-weight:normal;filling:none;color:black" antialias="false"'
VALID = """<definition type="element" version="0.100.0" link_type="simple"
            width="40" height="20" hotspot_x="20" hotspot_y="10">
    <uuid uuid="{9e0b5c1e-3f4a-4d6b-9a77-2f1f2b0f0c11}"/>
    <names><name lang="en">Resistor</name><name lang="pt_BR">Resistor</name></names>
    <elementInformations>
        <elementInformation name="manufacturer" show="1">ACME</elementInformation>
        <elementInformation name="erp_id" show="0">42</elementInformation>
    </elementInformations>
    <informations>Author: test</informations>
    <description>
        <rect x="-10" y="-4" width="20" height="8" rx="0" ry="0" %(s)s/>
        <line x1="-20" y1="0" x2="-10" y2="0" end1="none" end2="none" length1="1.5" length2="1.5" %(s)s/>
        <polygon x1="0" y1="0" x2="5" y2="5" x3="0" y3="5" closed="false" %(s)s/>
        <circle x="-2" y="-2" diameter="4" %(s)s/>
        <arc x="-3" y="-3" width="6" height="6" start="270" angle="-180" %(s)s/>
        <text text="R" x="1e1" y="-5.5" rotation="0" font="Liberation Sans,5,-1,5,50,0,0,0,0,0,Regular" color="#000000"/>
        <dynamic_text x="0" y="0" z="3" text_width="-1" Halignment="AlignLeft" Valignment="AlignTop"
            frame="false" rotation="0" text_from="ElementInfo" uuid="{8ec41ce2-0000-4000-8000-000000000001}"
            font="Liberation Sans,9,-1,5,50,0,0,0,0,0"><text/><info_name>label</info_name></dynamic_text>
        <terminal x="-20" y="0" orientation="w" name="1" type="Generic" uuid="{4b6c7e8a-1111-4c2d-8e9f-0a1b2c3d4e5f}"/>
        <terminal x="20" y="0" orientation="e" name="2" type="Generic" uuid="{4b6c7e8a-2222-4c2d-8e9f-0a1b2c3d4e5f}"/>
    </description>
</definition>""" % {"s": STYLE}

T1 = '<terminal x="-20" y="0" orientation="w" name="1" type="Generic" uuid="{4b6c7e8a-1111-4c2d-8e9f-0a1b2c3d4e5f}"/>'
T2 = '<terminal x="20" y="0" orientation="e" name="2" type="Generic" uuid="{4b6c7e8a-2222-4c2d-8e9f-0a1b2c3d4e5f}"/>'


def master(type_value):
    return (VALID.replace('link_type="simple"', 'link_type="master"')
            .replace("<elementInformations>",
                     '<kindInformations><kindInformation name="type">%s</kindInformation>'
                     "</kindInformations><elementInformations>" % type_value))


# (name, change to VALID, severity expected, text expected in the message)
CASES = [
    ("float width", lambda s: s.replace('width="40" height="20"', 'width="40.5" height="20"'), "error", "width"),
    ("missing uuid", lambda s: s.replace('<uuid uuid="{9e0b5c1e-3f4a-4d6b-9a77-2f1f2b0f0c11}"/>', ""), "error", "uuid"),
    ("unknown link_type", lambda s: s.replace('link_type="simple"', 'link_type="coil"'), "error", "link_type"),
    ("terminal typo", lambda s: s.replace('type="Generic" uuid="{4b6c7e8a-1111', 'type="Generic}" uuid="{4b6c7e8a-1111'), "error", "Generic}"),
    ("terminal no uuid", lambda s: s.replace(' uuid="{4b6c7e8a-2222-4c2d-8e9f-0a1b2c3d4e5f}"', ""), "error", "uuid"),
    ("terminal orientation", lambda s: s.replace('orientation="w"', 'orientation="west"'), "error", "orientation"),
    ("terminal medium typo", lambda s: s.replace('type="Generic" uuid="{4b6c7e8a-1111', 'type="Generic" medium="pipes" uuid="{4b6c7e8a-1111'), "error", "medium"),
    ("nan coordinate", lambda s: s.replace('x1="-20"', 'x1="nan"'), "error", "x1"),
    ("bad style", lambda s: s.replace("filling:none;color:black\" antialias=\"false\"/>\n        <line",
                                      "filling:nonee;color:black\" antialias=\"false\"/>\n        <line", 1), "error", "style"),
    ("bad colour", lambda s: s.replace('color="#000000"', 'color="black"'), "error", "color"),
    ("uppercase info key", lambda s: s.replace('name="erp_id"', 'name="ERP_id"'), "error", "ERP_id"),
    ("unknown part", lambda s: s.replace("<rect ", "<square "), "error", "square"),
    ("unknown attribute", lambda s: s.replace('<rect x="-10"', '<rect colour="red" x="-10"'), "error", "colour"),
    ("polygon one point", lambda s: s.replace('x2="5" y2="5" x3="0" y3="5" ', ""), "error", "polygon with 1"),
    ("polygon gap", lambda s: s.replace('x3="0" y3="5"', 'x4="0" y4="5"'), "error", "ignored"),
    ("master empty type", lambda s: master(""), "error", "master value"),
    ("terminals share uuid", lambda s: s.replace("{4b6c7e8a-2222", "{4b6c7e8a-1111"), "error", "share the uuid"),
    ("misspelt key", lambda s: s.replace('name="erp_id"', 'name="manufacturer-reference"'), "warning", "did you mean"),
    ("misspelt EAN", lambda s: s.replace('name="erp_id"', 'name="eans"'), "warning", "'ean'"),
    ("old key name", lambda s: s.replace('name="erp_id"', 'name="provider"'), "warning", "supplier"),
    ("flag not true", lambda s: s.replace('name="erp_id" show="0">42', 'name="exclude_from_bom" show="0">yes'), "warning", "exact string"),
    ("no English name", lambda s: s.replace('<name lang="en">Resistor</name>', ""), "warning", "English"),
    ("not xml", lambda s: s.replace("</definition>", ""), "error", ""),
    ("spaces round a kind value", lambda s: master(" protection "), "error", "spaces"),
    ("polygon leading zero", lambda s: s.replace('x1="0" y1="0" x2="5" y2="5" x3="0" y3="5"', 'x01="0" y01="0" x02="5" y02="5" x03="0" y03="5"'), "error", "polygon with 0"),
    ("three-letter language", lambda s: s.replace('lang="en"', 'lang="eng"'), "error", "lang"),
    ("fractional legacy size", lambda s: s.replace('font="Liberation Sans,5,-1,5,50,0,0,0,0,0,Regular"', 'size="6.5"'), "error", "size"),
    ("external entity", lambda s: '<!DOCTYPE definition [<!ENTITY x SYSTEM "file:///etc/hostname">]>' + s.replace("Author: test", "&x;"), "error", "DOCTYPE"),
]

ACCEPTED = [
    ("legacy orientation", lambda s: s.replace('link_type="simple"', 'link_type="simple" orientation="dyyy"')),
    ("legacy input", lambda s: s.replace("<description>", '<description><input x="0" y="0" size="9" text="_" tagg="label" rotate="true"/>')),
    ("legacy text size", lambda s: s.replace('font="Liberation Sans,5,-1,5,50,0,0,0,0,0,Regular"', 'size="6"')),
    ("children in another order", lambda s: s.replace("<informations>Author: test</informations>", "")
        .replace("<description>", "<informations>Author: test</informations><description>")),
    ("plc master", lambda s: master("plc").replace("<description>", "<description><plc_table x=\"0\" y=\"10\" %s/>" % STYLE)),
    ("terminal block", lambda s: s.replace('link_type="simple"', 'link_type="terminal"').replace(
        "<elementInformations>", '<kindInformations><kindInformation name="type">fuse</kindInformation>'
        '<kindInformation name="function">generic</kindInformation><kindInformation name="form">pluggable</kindInformation>'
        '<kindInformation name="drawing_aid">true</kindInformation></kindInformations><elementInformations>')),
    ("nozzle and signal terminal", lambda s: s.replace('uuid="{4b6c7e8a-1111', 'medium="pipe" uuid="{4b6c7e8a-1111')
        .replace('uuid="{4b6c7e8a-2222', 'medium="signal" uuid="{4b6c7e8a-2222')),
    ("terminal said electrical", lambda s: s.replace('uuid="{4b6c7e8a-1111', 'medium="electrical" uuid="{4b6c7e8a-1111')),
    ("custom properties", lambda s: s.replace("<informations>", '<customInformations><customInformation name="address_a"/>'
                                               "</customInformations><informations>")),
    ("image", lambda s: s.replace("<description>", '<description><image x="0" y="0" width="1" height="1" format="png">'
                                  "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==</image>")),
]


class Base:
    engine = None

    @classmethod
    def setUpClass(cls):
        xsd = os.path.join(HERE, "elmt.xsd")
        cls.schema = check_elmt._LxmlSchema(xsd) if cls.engine == "lxml" else check_elmt._CtypesSchema(xsd)
        cls.tmp = tempfile.TemporaryDirectory()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def findings(self, text):
        path = os.path.join(self.tmp.name, "t.elmt")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        out = [("error", line, msg) for line, msg in self.schema.validate(path)]
        return out + check_elmt.check_rules(path)

    def test_missing_path_is_a_usage_error(self):
        with self.assertRaises(SystemExit) as cm, open(os.devnull, "w") as null:
            stderr, sys.stderr = sys.stderr, null
            try:
                check_elmt.main([os.path.join(self.tmp.name, "no-such.elmt")])
            finally:
                sys.stderr = stderr
        self.assertEqual(cm.exception.code, 2)

    def test_bad_schema_is_a_usage_error(self):
        path = os.path.join(self.tmp.name, "ok.elmt")
        with open(path, "w", encoding="utf-8") as f:
            f.write(VALID)
        with self.assertRaises(SystemExit) as cm, open(os.devnull, "w") as null:
            stderr, sys.stderr = sys.stderr, null
            try:
                check_elmt.main(["--xsd", os.path.join(self.tmp.name, "no.xsd"), path])
            finally:
                sys.stderr = stderr
        self.assertEqual(cm.exception.code, 2)

    def test_late_doctype_is_caught(self):
        late = "<!--%s-->\n<!DOCTYPE definition>\n%s" % ("x" * 5000, VALID)
        self.assertTrue(any("DOCTYPE" in f[2] for f in check_elmt.check_rules(self._write(late))))

    def _write(self, text):
        path = os.path.join(self.tmp.name, "w.elmt")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def test_valid_symbol_is_clean(self):
        self.assertEqual(self.findings(VALID), [])

    def test_each_mistake_is_caught(self):
        for name, change, severity, needle in CASES:
            with self.subTest(name):
                found = [f for f in self.findings(change(VALID)) if f[0] == severity]
                self.assertTrue(found, "%s: nothing reported" % name)
                self.assertTrue(any(needle in f[2] for f in found), "%s: %r" % (name, found))

    def test_accepted_forms_have_no_error(self):
        for name, change in ACCEPTED:
            with self.subTest(name):
                errors = [f for f in self.findings(change(VALID)) if f[0] == "error"]
                self.assertEqual(errors, [], name)


class LibXml2(Base, unittest.TestCase):
    engine = "libxml2"


try:
    import lxml  # noqa: F401

    class Lxml(Base, unittest.TestCase):
        engine = "lxml"
except ImportError:
    pass


if __name__ == "__main__":
    unittest.main()
