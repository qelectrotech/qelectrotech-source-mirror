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
"""Check QElectroTech symbol files (.elmt) against elmt.xsd and the rules
XSD 1.0 cannot express.

    check_elmt.py [--xsd FILE] [--json] [--warnings] PATH...

PATH is a .elmt file or a folder searched recursively. Exit status: 0 when
no file has an error, 1 when one has, 2 on bad usage.

XSD validation uses lxml when it is installed, else the system libxml2
through ctypes, so the script needs nothing beyond Python 3 on Linux.

Severities (the README lists every check):
  error    QElectroTech misreads or drops this, or a program must not write
           it: invalid against the schema, a kindInformation value it does
           not know, polygon points with a gap, two terminals with one uuid
  warning  QElectroTech reads it, but it is very likely a mistake: an
           information key that looks misspelt or old, a flag that is not
           exactly "true", no English name
"""
import argparse
import base64
import ctypes
import ctypes.util
import json
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))

# QETInformation::elementInfoKeys() plus the keys the program keeps for
# itself (QETInformation::elementCustomInfoKeys()), master of 2026-12-20.
_AUX = ["description", "designation", "manufacturer", "manufacturer_reference",
        "machine_manufacturer_reference", "supplier", "quantity", "unity"]
KNOWN_INFO_KEYS = set("""formula label terminal_number plant location higher_plant
higher_location comment function description designation manufacturer
manufacturer_reference model device_type category voltage_rating current_rating
notes machine_manufacturer_reference supplier quantity unity width height depth
unit_price labour_time ean plc_type plc_address plc_function plc_comment plc_crossref
xref exclude_from_bom formula_id auto_num_locked potential_isolating label_shown
outside_box""".split())
for _n in range(1, 5):
    KNOWN_INFO_KEYS.add("auxiliary%d" % _n)
    KNOWN_INFO_KEYS.update("%s_auxiliary%d" % (k, _n) for k in _AUX)

FLAG_INFO_KEYS = {"exclude_from_bom", "auto_num_locked", "potential_isolating", "outside_box"}
FLAG_KIND_KEYS = {"corner", "drawing_aid", "takes_conductor_color", "fixed_frame"}

SLAVE_TYPES = {"simple", "power", "delayOn", "delayOff", "delayOnOff", "plc"}
KIND_VALUES = {  # ElementData::kindInfoFromXml(), by link_type
    "master": {"type": {"coil", "protection", "commutator", "plc"}, "max_slaves": "int"},
    "slave": {"type": SLAVE_TYPES, "state": {"NO", "NC", "SW", "Other"}, "number": "int"},
    "terminal": {
        "type": {"generic", "fuse", "sectional", "diode", "ground", "antiparallel_diodes",
                 "resistor", "varistor", "test_socket", "diode_reversed"},
        "function": {"generic", "phase", "neutral"},
        "form": {"none", "feed_through_2", "feed_through_3", "feed_through_4", "multi_level",
                 "sectionable", "fuse", "block", "sensor_actuator", "pluggable"},
    },
}
JUNCTION_KEYS = {"junction_source", "junction_target_1", "junction_target_2", "junction_target_3"}

REAL = re.compile(r"^[+-]?([0-9]+(\.[0-9]*)?|\.[0-9]+)([eE][+-]?[0-9]+)?$")
POLY_ATTR = re.compile(r"^([xy])([1-9][0-9]*)$")  # x1, never x01: read by exact name


# ------------------------------------------------------------------ XSD

class _LxmlSchema:
    def __init__(self, xsd):
        from lxml import etree
        self._etree = etree
        self._schema = etree.XMLSchema(etree.parse(xsd))
        # Symbol files may come from anywhere: never load external entities.
        self._parser = etree.XMLParser(resolve_entities=False, no_network=True, load_dtd=False)

    def validate(self, path):
        try:
            doc = self._etree.parse(path, self._parser)
        except self._etree.XMLSyntaxError as e:
            return [(e.lineno or 0, "not well-formed XML: %s" % e.msg)]
        except OSError as e:
            return [(0, "cannot read the file: %s" % e)]
        try:
            if self._schema.validate(doc):
                return []
        except self._etree.XMLSchemaValidateError:
            return [(0, "not validated: the file uses an entity it does not define")]
        return [(e.line, e.message) for e in self._schema.error_log]


class _XmlError(ctypes.Structure):
    _fields_ = [("domain", ctypes.c_int), ("code", ctypes.c_int),
                ("message", ctypes.c_char_p), ("level", ctypes.c_int),
                ("file", ctypes.c_char_p), ("line", ctypes.c_int)]


class _CtypesSchema:
    """The same validation through the system libxml2, for machines without lxml."""

    def __init__(self, xsd):
        name = ctypes.util.find_library("xml2") or "libxml2.so.2"
        lib = ctypes.CDLL(name)
        for fn, res in (("xmlSchemaNewParserCtxt", ctypes.c_void_p),
                        ("xmlSchemaParse", ctypes.c_void_p),
                        ("xmlSchemaNewValidCtxt", ctypes.c_void_p),
                        ("xmlSchemaValidateFile", ctypes.c_int)):
            getattr(lib, fn).restype = res
        lib.xmlSchemaNewParserCtxt.argtypes = [ctypes.c_char_p]
        lib.xmlSchemaParse.argtypes = [ctypes.c_void_p]
        lib.xmlSchemaNewValidCtxt.argtypes = [ctypes.c_void_p]
        lib.xmlSchemaValidateFile.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        self._errors = []
        handler = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(_XmlError))

        def on_error(_user, err):
            e = err.contents
            self._errors.append((e.line, (e.message or b"").decode("utf-8", "replace").strip()))

        self._handler = handler(on_error)  # keep a reference
        lib.xmlSetStructuredErrorFunc.argtypes = [ctypes.c_void_p, handler]
        lib.xmlSetStructuredErrorFunc(None, self._handler)
        lib.xmlSchemaSetValidStructuredErrors.argtypes = [ctypes.c_void_p, handler, ctypes.c_void_p]
        pctx = lib.xmlSchemaNewParserCtxt(xsd.encode())
        schema = lib.xmlSchemaParse(pctx)
        if not schema:
            raise RuntimeError("cannot load %s: %s" % (xsd, self._errors))
        self._ctx = lib.xmlSchemaNewValidCtxt(schema)
        lib.xmlSchemaSetValidStructuredErrors(self._ctx, self._handler, None)
        self._lib = lib

    def validate(self, path):
        self._errors = []
        rc = self._lib.xmlSchemaValidateFile(self._ctx, path.encode(), 0)
        if rc == 0:
            return []
        return self._errors or [(0, "invalid (libxml2 code %d)" % rc)]


def load_schema(xsd):
    try:
        return _LxmlSchema(xsd), "lxml"
    except ImportError:
        return _CtypesSchema(xsd), "libxml2"


# ---------------------------------------------------------------- rules

# Keys renamed by QElectroTech without converting old files: "provider"
# and "group-function" became "supplier" and "plant" in 0.7 (2018), and
# hyphens became underscores in 0.8 (2020).
OLD_INFO_KEYS = {"provider": "supplier", "group-function": "plant"}


def _close_key(key):
    """A known key this one is probably a misspelling or an old name of, or None."""
    if key in OLD_INFO_KEYS:
        return OLD_INFO_KEYS[key]
    norm = key.replace("-", "_")
    if norm != key and norm in KNOWN_INFO_KEYS:
        return norm
    if key.endswith("s") and key[:-1] in KNOWN_INFO_KEYS:
        return key[:-1]
    return None


def check_rules(path):
    """The checks the schema cannot make. Returns [(severity, line, message)]."""
    out = []
    try:
        with open(path, "rb") as f:
            if b"<!DOCTYPE" in f.read():
                # Stop here: the schema pass reports the file, and this
                # parser would expand the DTD's entities.
                return [("error", 0, "a symbol file has no <!DOCTYPE>: QElectroTech does not "
                         "read entities, and a checker should not either")]
        root = ET.parse(path).getroot()
    except (ET.ParseError, OSError):
        return out  # reported by the schema pass
    if root.tag != "definition":
        return out
    link = root.get("link_type", "simple")

    def err(msg):
        out.append(("error", 0, msg))

    def warn(msg):
        out.append(("warning", 0, msg))

    # kindInformations: values QElectroTech knows for this link_type
    allowed = KIND_VALUES.get(link, {})
    for ki in root.iterfind("kindInformations/kindInformation"):
        # QElectroTech compares the text as it is, spaces included
        name, raw = ki.get("name", ""), ki.text or ""
        value = raw.strip()
        if not name:
            err("kindInformation without a name: skipped by QElectroTech")
        elif name in allowed:
            spec = allowed[name]
            if spec == "int":
                if not re.match(r"^-?[0-9]+$", value):
                    err("kindInformation %s=%r is not an integer" % (name, value))
            elif raw != value and value in spec:
                err("kindInformation %s=%r has spaces around it; QElectroTech then uses the default"
                    % (name, raw))
            elif value not in spec:
                err("kindInformation %s=%r is not a %s value (%s); QElectroTech uses the default"
                    % (name, value, link, ", ".join(sorted(spec))))
        elif name in FLAG_KIND_KEYS and value != "true":
            warn("kindInformation %s=%r: only the exact string 'true' sets it" % (name, value))
        elif name in JUNCTION_KEYS and link != "junction":
            warn("kindInformation %s on a %s symbol: only junctions use it" % (name, link))
    if root.find("kindInformations/plcMasterData") is not None or root.find("description/plc_table") is not None:
        mtype = [k.text for k in root.iterfind("kindInformations/kindInformation") if k.get("name") == "type"]
        if link != "master" or mtype != ["plc"]:
            warn("PLC table data in a symbol that is not a master of type plc: not drawn")

    # elementInformations: keys and flags
    seen = set()
    for ei in root.iterfind("elementInformations/elementInformation"):
        name = ei.get("name", "")
        if name in seen:
            warn("elementInformation %r appears twice; the last one wins" % name)
        seen.add(name)
        if name and name not in KNOWN_INFO_KEYS:
            close = _close_key(name)
            if close:
                warn("elementInformation %r is a custom property; did you mean %r?" % (name, close))
        if name in FLAG_INFO_KEYS and (ei.text or "").strip() not in ("", "true"):
            warn("elementInformation %s=%r: only the exact string 'true' sets it"
                 % (name, (ei.text or "").strip()))

    # names
    if root.find("names/name[@lang='en']") is None:
        warn("no English name (<name lang=\"en\">): shown when the interface language has none")

    # terminal uuids: projects refer to terminals by them.
    # Other parts are not checked: a placed copy gives its texts new uuids.
    uuids = set()
    for term in root.iterfind("description/terminal"):
        u = (term.get("uuid") or "").strip("{}").lower()
        if u and u in uuids:
            err("two terminals share the uuid %s: wires can attach to the wrong one" % term.get("uuid"))
        uuids.add(u)

    for part in root.iterfind("description/*"):
        # polygon points: x1 y1 ... numbered from 1, no gap, at least 2
        if part.tag == "polygon":
            idx = {"x": set(), "y": set()}
            for a, v in part.attrib.items():
                m = POLY_ATTR.match(a)
                if m:
                    if not REAL.match(v):
                        err("polygon %s=%r is not a number" % (a, v))
                    idx[m.group(1)].add(int(m.group(2)))
                elif a not in ("closed", "style", "antialias", "uuid"):
                    err("polygon has an unknown attribute %r" % a)
            pts = idx["x"] & idx["y"]
            n = 0
            while n + 1 in pts:
                n += 1
            if n < 2:
                err("polygon with %d point(s): not drawn" % n)
            if (idx["x"] | idx["y"]) - set(range(1, n + 1)):
                err("polygon points after x%d/y%d are ignored (gap or unpaired coordinate)" % (n, n))
        # image: base64 that decodes to PNG, JPEG or SVG
        elif part.tag == "image":
            try:
                data = base64.b64decode("".join((part.text or "").split()), validate=True)
            except ValueError:
                err("image content is not valid base64")
                continue
            if data.startswith(b"\x89PNG\r\n\x1a\n"):
                kind = "png"
            elif data.startswith(b"\xff\xd8\xff"):
                kind = "jpg"
            elif b"<svg" in data[:4096]:
                kind = "svg"
            else:
                err("image is not PNG, JPEG or SVG: not drawn")
                continue
            if part.get("format") and part.get("format") != kind:
                warn("image format=%r but the data is %s" % (part.get("format"), kind))
        elif part.tag == "text" and "font" not in part.attrib and "size" not in part.attrib:
            warn("text without font or size: drawn in the default font")
    return out


# ----------------------------------------------------------------- main

def iter_files(paths):
    for p in paths:
        if os.path.isdir(p):
            for d, dirs, fs in os.walk(p):
                dirs.sort()  # the same order on every run and file system
                for f in sorted(fs):
                    if f.lower().endswith(".elmt"):
                        yield os.path.join(d, f)
        else:
            yield p


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("paths", nargs="+")
    ap.add_argument("--xsd", default=os.path.join(HERE, "elmt.xsd"))
    ap.add_argument("--json", action="store_true", help="one JSON object per finding")
    ap.add_argument("--warnings", action="store_true", help="also print warnings")
    args = ap.parse_args(argv)

    missing = [p for p in args.paths if not os.path.exists(p)]
    if missing:
        ap.error("no such file or folder: %s" % ", ".join(missing))
    try:
        schema, engine = load_schema(args.xsd)
    except Exception as e:  # unreadable or invalid schema, no libxml2
        ap.error("cannot load the schema %s: %s" % (args.xsd, e))
    files = errors = warnings = bad_files = 0
    for path in iter_files(args.paths):
        files += 1
        found = [("error", line, msg) for line, msg in schema.validate(path)]
        found += check_rules(path)
        e = sum(1 for f in found if f[0] == "error")
        errors += e
        warnings += len(found) - e
        bad_files += bool(e)
        for sev, line, msg in found:
            if sev == "warning" and not args.warnings:
                continue
            if args.json:
                print(json.dumps({"file": path, "severity": sev, "line": line, "message": msg}))
            else:
                print("%s:%s: %s: %s" % (path, line or "", sev, msg))
    print("%d file(s), %d with errors; %d error(s), %d warning(s) [schema checked with %s]"
          % (files, bad_files, errors, warnings, engine), file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
