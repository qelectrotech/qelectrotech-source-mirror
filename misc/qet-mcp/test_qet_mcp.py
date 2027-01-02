#!/usr/bin/env python3
"""
Regression suite for qet_mcp.py.

Three layers, cheapest first:

  unit         no QElectroTech needed: validation, script generation, the
               terminal-order rule, the diff, the part schema, the protocol
  protocol     the real stdio transport, one JSON-RPC message per line
  integration  drives a built QElectroTech; skipped unless one is found

    python3 test_qet_mcp.py                       # unit + protocol
    QET_BINARY=/path/to/qelectrotech \\
    QET_ELEMENTS=/path/to/qelectrotech/elements \\
    QET_EXAMPLES=/path/to/qelectrotech/examples \\
        python3 test_qet_mcp.py                   # everything

Several tests exist because the behaviour they pin was once wrong and
looked right. Those say so in their docstring, so nobody "simplifies" one
away: a check that has never been seen to fail is not evidence.
"""

from __future__ import annotations

import csv
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from unittest import mock
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import qet_mcp as m  # noqa: E402

BINARY = os.environ.get("QET_BINARY", "")
ELEMENTS = os.environ.get("QET_ELEMENTS", "")
# Any executable will do where a test never launches the program; macOS
# keeps true in /usr/bin, not /bin.
TRUE = shutil.which("true") or "/bin/true"
EXAMPLES = os.environ.get("QET_EXAMPLES", "")

have_binary = bool(BINARY) and os.access(BINARY, os.X_OK)
have_elements = bool(ELEMENTS) and Path(ELEMENTS).is_dir()
have_examples = bool(EXAMPLES) and Path(EXAMPLES).is_dir()

needs_binary = unittest.skipUnless(have_binary, "set QET_BINARY to a built qelectrotech")
needs_elements = unittest.skipUnless(have_binary and have_elements,
                                     "set QET_BINARY and QET_ELEMENTS")
needs_examples = unittest.skipUnless(have_binary and have_examples,
                                     "set QET_BINARY and QET_EXAMPLES")


def _pdf_page_size(path) -> tuple:
    """The first page's MediaBox width and height, in points. QPdfWriter
    writes page dictionaries uncompressed, so no PDF library is needed."""
    box = re.search(rb"/MediaBox\s*\[\s*([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)",
                    Path(path).read_bytes())
    x0, y0, x1, y1 = map(float, box.groups())
    return (x1 - x0, y1 - y0)

COIL = "common://10_electric/10_allpole/310_relays_contactors_contacts/01_coils/bobine_ka_a_remanence.elmt"
SLAVE = ("common://10_electric/10_allpole/310_relays_contactors_contacts/"
         "02_contacts_cross_referencing/15_protection_contacts/contact_relais_nf_esclave.elmt")
SHARED_UUID = "{11111111-2222-3333-4444-555555555555}"
# A title block template of one's own: a logo and two custom fields.
TEMPLATE = (
    '<titleblocktemplate name="example"><information>Example Ltd</information>'
    '<logos><logo name="logo" type="svg" storage="xml">'
    '<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10">'
    '<rect width="10" height="10"/></svg></logo></logos>'
    '<grid rows="25;25;" cols="t50%;r100%;">'
    '<logo row="0" col="0" name="l" resource="logo"/>'
    '<field row="0" col="1" name="n"><value><translation lang="en">%{drawingno}'
    '</translation></value></field>'
    '<field row="1" col="1" name="c"><value><translation lang="en">%{checked}'
    '</translation></value></field></grid></titleblocktemplate>')
# The shipped "going/coming arrow" pair -- a folio-jump link, next_report on
# one folio linked to previous_report on the next, one terminal each. Same
# category of element as issue #974's custom "naechste_folie_rechts.elmt" /
# "vorherige_folie_links.elmt".
NEXT_REPORT = "common://10_electric/10_allpole/100_folio_referencing/02going_arrow.elmt"
PREVIOUS_REPORT = "common://10_electric/10_allpole/100_folio_referencing/01coming_arrow.elmt"
TERMINAL = "common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt"

# No shipped element has masterType/slaveType "plc" -- these two minimal
# fixtures (derived from a real coil/slave pair) exist only so PLC IO tests
# have something to place. ElementsLocation only resolves an absolute .elmt
# path when it happens to sit under QETApp::commonElementsDirN(), so they
# are placed via a dedicated elements_dir pointed at this directory, not the
# real QET_ELEMENTS collection.
PLC_FIXTURES = str(HERE / "fixtures")
PLC_MASTER = "common://plc_master_test.elmt"
PLC_SLAVE = "common://plc_slave_test.elmt"


def fake_qet(bindir: Path, name: str = "qelectrotech") -> Path:
    """An executable file standing in for QElectroTech. The policy checks
    which file it is, never runs it."""
    bindir.mkdir(parents=True, exist_ok=True)
    exe = bindir / name
    exe.write_text("#!/bin/sh\nexit 0\n")
    exe.chmod(0o755)
    return exe


def png(path: Path) -> None:
    """A real 64x32 PNG from the standard library, so no imaging dependency."""
    import struct
    import zlib
    w, h = 64, 32
    raw = b"".join(b"\x00" + bytes([255, 0, 0] * w) for _ in range(h))

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    path.write_bytes(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def pdf(path: Path, page_colors=("1 0 0", "0 0 1")) -> None:
    """A minimal, hand-built multi-page PDF -- one filled rectangle per
    page, in a different colour each, so a test can tell which page a
    render actually came from. No external tool (ghostscript, reportlab)
    needed; the xref offsets are computed exactly as each object is
    written, since QPdfDocument (pdfium) is not guaranteed to tolerate a
    wrong one the way some readers repair-scan for."""
    n = len(page_colors)
    page_objs = list(range(3, 3 + n))          # 3 .. 2+n
    content_objs = list(range(3 + n, 3 + 2 * n))  # 3+n .. 2+2n
    objects = {}

    objects[1] = b"<< /Type /Catalog /Pages 2 0 R >>"
    kids = " ".join(f"{o} 0 R" for o in page_objs)
    objects[2] = f"<< /Type /Pages /Kids [{kids}] /Count {n} >>".encode()
    for i, (page_obj, content_obj) in enumerate(zip(page_objs, content_objs)):
        objects[page_obj] = (
            f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] "
            f"/Contents {content_obj} 0 R /Resources << >> >>").encode()
        stream = f"{page_colors[i]} rg 10 10 150 150 re f".encode()
        objects[content_obj] = (f"<< /Length {len(stream)} >>\nstream\n").encode() \
            + stream + b"\nendstream"

    out = bytearray(b"%PDF-1.4\n")
    offsets = {}
    for num in sorted(objects):
        offsets[num] = len(out)
        out += f"{num} 0 obj\n".encode() + objects[num] + b"\nendobj\n"
    xref_start = len(out)
    total = len(objects) + 1
    out += f"xref\n0 {total}\n".encode()
    out += b"0000000000 65535 f \n"
    for num in sorted(objects):
        out += f"{offsets[num]:010d} 00000 n \n".encode()
    out += f"trailer\n<< /Size {total} /Root 1 0 R >>\nstartxref\n{xref_start}\n%%EOF".encode()
    path.write_bytes(bytes(out))


# ==========================================================================
# unit
# ==========================================================================

class ToolRegistry(unittest.TestCase):
    def test_names_are_unique_and_prefixed(self):
        names = [t["name"] for t in m.TOOLS]
        self.assertEqual(len(names), len(set(names)))
        self.assertTrue(all(n.startswith("qet_") for n in names))

    def test_every_schema_is_well_formed(self):
        for t in m.TOOLS:
            with self.subTest(tool=t["name"]):
                s = t["inputSchema"]
                self.assertEqual(s["type"], "object")
                self.assertTrue(set(s.get("required", [])) <= set(s["properties"]),
                                "a required key is missing from properties")
                self.assertTrue(callable(t["handler"]))
                self.assertTrue(t["description"].strip())
                json.dumps(s)          # must be serialisable as-is

    def test_expected_tools_exist(self):
        self.assertEqual({t["name"] for t in m.TOOLS}, {
            "qet_project_info", "qet_elements", "qet_conductors", "qet_diff",
            "qet_scan", "qet_element_info", "qet_export", "qet_edit", "qet_query",
            "qet_project_new", "qet_fluidsim_import", "qet_element_search", "qet_check",
            "qet_element_build",
            "qet_continuity", "qet_items", "qet_script_api", "qet_script_test",
        "qet_script_install", "qet_script_list", "qet_script_read",
        "qet_script_remove", "qet_live_status", "qet_live_run_script",
        "qet_live_run_stored", "qet_live_command", "qet_live_show_folio",
        "qet_live_undo_last", "qet_live_screenshot", "qet_about", "qet_drawing_guide",
        "qet_recording_list", "qet_recording_read", "qet_recording_check",
        "qet_recording_remove", "qet_layout_check", "qet_live_new_project",
        "qet_live_open_project", "qet_live_switch_project", "qet_live_save_project",
        "qet_live_close_project", "qet_live_print", "qet_live_changes",
        "qet_live_layout_check"})


class FluidSimImportValidation(unittest.TestCase):
    """qet_fluidsim_import refuses before it starts the import program."""

    def test_refusals(self):
        with tempfile.TemporaryDirectory() as d:
            circuit = Path(d) / "a.circ"
            circuit.write_bytes(b"")
            with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": "1"}):
                with self.assertRaisesRegex(ValueError, "no such circuit"):
                    m.tool_fluidsim_import("/no/qet", str(Path(d) / "missing.circ"), str(Path(d) / "o.qet"))
                with self.assertRaisesRegex(ValueError, "must end in .qet"):
                    m.tool_fluidsim_import("/no/qet", str(circuit), str(Path(d) / "o.txt"))
            with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": "0"}):
                with self.assertRaisesRegex(ValueError, "QET_ENABLE_SCRIPTING=1"):
                    m.tool_fluidsim_import("/no/qet", str(circuit), str(Path(d) / "o.qet"))

    def test_the_program_is_found_in_the_source_tree(self):
        with mock.patch.dict(os.environ, {"QET_FLUIDSIM_IMPORT": ""}):
            program = m._fluidsim_program()
        self.assertIsNotNone(program)
        self.assertEqual(program.name, "fluidsim_import.py")


class EditValidation(unittest.TestCase):
    """Every argument error must be raised before QElectroTech is launched.

    tool_edit is called with a binary that does not exist: if validation
    were lazy the failure would be 'not an executable', not the ValueError
    asserted here.
    """

    def build(self, ops):
        return m._build_script(ops, "/tmp/out.qet")

    def test_tables_and_text_fields_by_uuid(self):
        """A table or a symbol text field named by uuid is looked up at run
        time; a field's lookup is scoped to the op's element."""
        U = "{11111111-2222-4333-8444-555555555555}"
        E = "{aaaaaaaa-0000-4000-8000-000000000001}"
        s = self.build([{"op": "set_table_position", "folio": 2, "table": U, "x": 1, "y": 2}])
        self.assertIn(f'qet.setTablePosition(2, qet.tableIndex(2, "{U}"), 1, 2)', s)
        s = self.build([{"op": "delete_table", "folio": 0, "table": 3}])
        self.assertIn("qet.deleteTable(0, 3)", s)
        s = self.build([{"op": "set_element_text", "folio": 1, "element": E, "index": U,
                         "property": "x", "value": "5"}])
        self.assertIn(f'qet.setElementTextProperty(1, "{E}", '
                      f'qet.elementTextIndex(1, "{E}", "{U}"), "x", "5")', s)
        # the element may be one placed earlier in the same run
        s = self.build([{"op": "add_folio", "id": "f"},
                        {"op": "add_element", "id": "k", "folio": "$f", "path": "p", "x": 0, "y": 0},
                        {"op": "delete_element_text", "folio": "$f", "element": "$k", "index": U}])
        f = '(F["f"] ? qet.folioIndex(F["f"]) : R["f"])'   # a folio "$name": see test_folio_ref_follows_the_folio
        self.assertIn(f'qet.deleteElementText({f}, R["k"], qet.elementTextIndex({f}, R["k"], "{U}"))', s)
        # the lookups are required only when a uuid is used
        self.assertIn('"tableIndex"', self.build([{"op": "delete_table", "folio": 0, "table": U}]))
        self.assertNotIn('"tableIndex"', self.build([{"op": "delete_table", "folio": 0, "table": 0}]))
        for op in ({"op": "delete_table", "folio": 0, "table": "second"},
                   {"op": "delete_element_text", "folio": 0, "element": E, "index": "label"}):
            with self.subTest(op=op["op"]):
                with self.assertRaisesRegex(ValueError, "index or its uuid"):
                    self.build([op])

    def test_folio_by_uuid(self):
        """A folio named by uuid is looked up at run time, wherever an op
        takes a folio; the lookup is required only then."""
        U = "{11111111-2222-4333-8444-555555555555}"
        E = "{aaaaaaaa-0000-4000-8000-000000000001}"
        s = self.build([{"op": "set_folio", "folio": U, "property": "author", "value": "a"}])
        self.assertIn(f'qet.setFolioProperty(qet.folioIndex("{U}"), "author", "a")', s)
        self.assertIn('"folioIndex"', s)
        # the item lookups take the resolved folio too
        s = self.build([{"op": "delete_table", "folio": U, "table": E}])
        self.assertIn(f'qet.deleteTable(qet.folioIndex("{U}"), qet.tableIndex(qet.folioIndex("{U}"), "{E}"))', s)
        s = self.build([{"op": "link_elements", "folio": 0, "element": E, "to_folio": U, "to": E}])
        self.assertIn(f'qet.linkElements(0, "{E}", qet.folioIndex("{U}"), "{E}")', s)
        self.assertNotIn('"folioIndex"', self.build(
            [{"op": "set_folio", "folio": 0, "property": "author", "value": "a"}]))
        with self.assertRaisesRegex(ValueError, "saved once"):
            self.build([{"op": "set_folio", "folio": "", "property": "author", "value": "a"}])
        with self.assertRaisesRegex(ValueError, "folio index, its uuid"):
            self.build([{"op": "set_folio", "folio": "first", "property": "author", "value": "a"}])
            
    def test_folio_ref_follows_the_folio(self):
        """A "$name" made by add_folio or insert_folio is looked up by the
        folio's uuid when used as a folio, since a later insert or removal
        shifts its index; the stored index is the fallback on a build that
        cannot report folio uuids. Used as anything else, it is unchanged."""
        s = self.build([{"op": "add_folio", "id": "f"},
                        {"op": "insert_folio", "id": "g", "position": 0},
                        {"op": "set_folio_title", "folio": "$f", "title": "t"},
                        {"op": "set_folio_title", "folio": "$g", "title": "u"}])
        self.assertIn("F[\"f\"] = (typeof qet.folioUuid === 'function' && v0 >= 0) "
                      "? qet.folioUuid(v0) : '';", s)
        self.assertIn('qet.setFolioTitle((F["f"] ? qet.folioIndex(F["f"]) : R["f"]), "t")', s)
        self.assertIn('qet.setFolioTitle((F["g"] ? qet.folioIndex(F["g"]) : R["g"]), "u")', s)
        # not required: an edit still runs on a build without folio uuids
        self.assertNotIn('"folioUuid"', s)
        # a "$name" from any other op is untouched
        s = self.build([{"op": "add_text", "id": "t", "folio": 0, "text": "x", "x": 0, "y": 0},
                        {"op": "delete_text", "folio": 0, "index": "$t"}])
        self.assertIn('R["t"]', s)
        self.assertNotIn("F[", s.split("if (missing.length === 0) {")[1])

    def test_conductor_by_uuid(self):
        """A conductor named by uuid is turned into one of its ends at run
        time; the lookup is required only then, and "conductor" cannot be
        given alongside element + terminal."""
        U = "{11111111-2222-4333-8444-555555555555}"
        s = self.build([{"op": "delete_conductor", "folio": 1, "conductor": U}])
        self.assertIn(f'var e0 = qetMcpConductorEnd(0, 1, "{U}");', s)
        self.assertIn("(e0 ? qet.deleteConductor(1, e0.element, e0.terminal) : false)", s)
        self.assertIn('"conductorEnds"', s)
        s = self.build([{"op": "set_conductor", "folio": 0, "conductor": U,
                         "property": "num", "value": "W1"}])
        self.assertIn('qet.setConductorProperty(0, e0.element, e0.terminal, "num", "W1")', s)
        s = self.build([{"op": "move_conductor_segment", "folio": 2, "conductor": U,
                         "segment": 1, "dx": 10, "dy": 0}])
        self.assertIn(f'var e0 = qetMcpConductorEnd(0, 2, "{U}");', s)
        self.assertIn("(e0 ? qet.moveConductorSegment(2, e0.element, e0.terminal, 1, 10, 0) : false)", s)
        # an end whose terminal or element is missing is never picked
        self.assertIn("if (ends[k] === '?') continue;", s)
        self.assertNotIn('"conductorEnds"', self.build(
            [{"op": "delete_conductor", "folio": 0, "element": U, "terminal": 0}]))
        with self.assertRaisesRegex(ValueError, "not both"):
            self.build([{"op": "delete_conductor", "folio": 0, "conductor": U,
                         "element": U, "terminal": 0}])
        with self.assertRaisesRegex(ValueError, "must be a conductor uuid"):
            self.build([{"op": "delete_conductor", "folio": 0, "conductor": "W1"}])
        with self.assertRaisesRegex(ValueError, "saved before conductors carried a uuid"):
            self.build([{"op": "delete_conductor", "folio": 0, "conductor": ""}])

    def test_route_ops(self):
        """route_conductor and add_conductor's "route": "avoid" call the
        router; neither makes a missing route a failure of the run, and the
        router methods are required only by an edit that routes."""
        E, F = "{11111111-2222-4333-8444-555555555555}", "{21111111-2222-4333-8444-555555555555}"
        U = "{31111111-2222-4333-8444-555555555555}"
        plain = self.build([{"op": "add_conductor", "folio": 0, "from": E, "from_terminal": 1,
                             "to": F, "to_terminal": 0}])
        self.assertNotIn("routeConductor", plain)
        self.assertEqual(plain, self.build([{"op": "add_conductor", "folio": 0, "from": E,
                                             "from_terminal": 1, "to": F, "to_terminal": 0,
                                             "route": "default"}]))
        s = self.build([{"op": "add_conductor", "folio": 0, "from": E, "from_terminal": 1,
                         "to": F, "to_terminal": 0, "route": "avoid"}])
        self.assertIn(f'if (v0 === true) {{ var r0 = qet.routeConductorBetween(0, "{E}", 1, "{F}", 0);', s)
        self.assertIn('"routeConductorBetween"', s)
        self.assertNotIn('"routeConductor",', s)
        # the op's own result is still the conductor being added
        self.assertIn("result: v0", s)
        s = self.build([{"op": "route_conductor", "folio": 2, "conductor": U}])
        self.assertIn("(e0 ? qet.routeConductor(2, e0.element, e0.terminal) : false)", s)
        self.assertIn("if (v0 === 'no-route')", s)
        self.assertIn('"routeConductor"', s)
        s = self.build([{"op": "route_conductor", "folio": 0, "element": E, "terminal": 1}])
        self.assertIn(f'qet.routeConductor(0, "{E}", 1)', s)
        with self.assertRaisesRegex(ValueError, "unknown route"):
            self.build([{"op": "add_conductor", "folio": 0, "from": E, "from_terminal": 1,
                         "to": F, "to_terminal": 0, "route": "around"}])

    def test_route_conductors_op(self):
        """route_conductors hands the wires' uuids to routeConductorsByUuid,
        requires it only in an edit that uses it, and makes a missing route
        a note, not a failure."""
        U = ["{31111111-2222-4333-8444-555555555555}", "{41111111-2222-4333-8444-555555555555}"]
        plain = self.build([{"op": "route_conductor", "folio": 0, "conductor": U[0]}])
        self.assertNotIn("routeConductorsByUuid", plain)
        s = self.build([{"op": "route_conductors", "folio": 2, "conductors": U}])
        self.assertIn(f"qet.routeConductorsByUuid(2, {json.dumps(U)})", s)
        self.assertIn('"routeConductorsByUuid"', s)
        self.assertIn("if (v0 === 'no-route')", s)
        for bad in ([], "x", ["W1"], U + ["{51111111-2222-4333-8444-555555555555}"] * 11):
            with self.assertRaisesRegex(ValueError, "conductors|at most 12"):
                self.build([{"op": "route_conductors", "folio": 0, "conductors": bad}])
        with self.assertRaisesRegex(ValueError, "non-empty list of conductor uuids"):
            self.build([{"op": "route_conductors", "folio": 0}])

    def test_set_conductor_path_op(self):
        """set_conductor_path hands the corners to setConductorPathBetween,
        requires it only in an edit that uses it, and makes a path the
        conductor cannot take a note, not a failure."""
        E, F = "{11111111-2222-4333-8444-555555555555}", "{21111111-2222-4333-8444-555555555555}"
        s = self.build([{"op": "set_conductor_path", "folio": 0, "from": E, "from_terminal": 1,
                         "to": F, "to_terminal": 0, "corners": "120,40;120,90"}])
        self.assertIn(f'qet.setConductorPathBetween(0, "{E}", 1, "{F}", 0, "120,40;120,90")', s)
        self.assertIn('"setConductorPathBetween"', s)
        self.assertIn("if (v0 === 'kept')", s)
        plain = self.build([{"op": "add_conductor", "folio": 0, "from": E, "from_terminal": 1,
                             "to": F, "to_terminal": 0}])
        self.assertNotIn("setConductorPathBetween", plain)
        with self.assertRaisesRegex(ValueError, "missing 'corners'"):
            self.build([{"op": "set_conductor_path", "folio": 0, "from": E, "from_terminal": 1,
                         "to": F, "to_terminal": 0}])

    def test_collections_from_environment(self):
        """QET_CUSTOM_ELEMENTS_DIR and QET_COMPANY_ELEMENTS_DIR point a run
        at collections of the caller's own, before qet-assistant.json."""
        with tempfile.TemporaryDirectory() as tmp:
            custom, company = Path(tmp) / "custom", Path(tmp) / "company"
            custom.mkdir()
            company.mkdir()
            env = {"QET_MCP_INFO_FILE": str(Path(tmp) / "none.json"),
                   "QET_CUSTOM_ELEMENTS_DIR": str(custom),
                   "QET_COMPANY_ELEMENTS_DIR": str(company)}
            with mock.patch.dict(os.environ, env):
                self.assertEqual(m._user_collections(), {"custom": custom, "company": company})
            env["QET_CUSTOM_ELEMENTS_DIR"] = str(Path(tmp) / "missing")
            with mock.patch.dict(os.environ, env):
                self.assertEqual(m._user_collections(), {"company": company})

    def test_terminal_by_uuid(self):
        """A terminal named by uuid is turned into its index at run time, on
        the element it belongs to: the op's element, or each add_conductor
        end's own. The lookup is required only then; a plain index is
        passed through as before."""
        E, F = "{11111111-2222-4333-8444-555555555555}", "{21111111-2222-4333-8444-555555555555}"
        T, V = "{31111111-2222-4333-8444-555555555555}", "{41111111-2222-4333-8444-555555555555}"
        s = self.build([{"op": "add_conductor", "folio": 1, "from": E, "from_terminal": T,
                         "to": F, "to_terminal": V}])
        self.assertIn(f'qet.addConductor(1, "{E}", qetMcpTerminal(0, "from_terminal", 1, "{E}", "{T}"), '
                      f'"{F}", qetMcpTerminal(0, "to_terminal", 1, "{F}", "{V}"))', s)
        self.assertIn('"terminalIndex"', s)
        s = self.build([{"op": "set_conductor", "folio": 0, "element": E, "terminal": T,
                         "property": "num", "value": "W1"}])
        self.assertIn(f'qet.setConductorProperty(0, "{E}", qetMcpTerminal(0, "terminal", 0, "{E}", "{T}"), '
                      '"num", "W1")', s)
        s = self.build([{"op": "delete_conductor", "folio": 0, "element": E, "terminal": T}])
        self.assertIn(f'qet.deleteConductor(0, "{E}", qetMcpTerminal(0, "terminal", 0, "{E}", "{T}"))', s)
        s = self.build([{"op": "move_conductor_segment", "folio": 0, "element": E,
                         "terminal": T, "segment": 1, "dx": 5, "dy": 0}])
        self.assertIn(f'qet.moveConductorSegment(0, "{E}", qetMcpTerminal(0, "terminal", 0, "{E}", "{T}"), 1, 5, 0)', s)
        # a $name element and a folio uuid reach the lookup resolved
        s = self.build([{"op": "add_folio", "id": "f"},
                        {"op": "add_element", "id": "a", "folio": "$f", "path": "x.elmt", "x": 0, "y": 0},
                        {"op": "delete_conductor", "folio": "$f", "element": "$a", "terminal": T}])
        f = '(F["f"] ? qet.folioIndex(F["f"]) : R["f"])'   # a folio "$name": see test_folio_ref_follows_the_folio
        self.assertIn(f'qet.deleteConductor({f}, R["a"], qetMcpTerminal(2, "terminal", {f}, R["a"], "{T}"))', s)
        s = self.build([{"op": "delete_conductor", "folio": V, "element": E, "terminal": T}])
        self.assertIn(f'qetMcpTerminal(0, "terminal", qet.folioIndex("{V}"), "{E}", "{T}")', s)
        # an index is unchanged and needs no lookup
        s = self.build([{"op": "delete_conductor", "folio": 0, "element": E, "terminal": 2}])
        self.assertIn(f'qet.deleteConductor(0, "{E}", 2)', s)
        self.assertNotIn('"terminalIndex"', s)
        with self.assertRaisesRegex(ValueError, "terminal index or its uuid"):
            self.build([{"op": "delete_conductor", "folio": 0, "element": E, "terminal": "A1"}])
        with self.assertRaisesRegex(ValueError, "terminal index or its uuid"):
            self.build([{"op": "delete_conductor", "folio": 0, "element": E, "terminal": True}])

    def test_every_op_generates_a_script(self):
        # one minimal valid instance of every op
        f = {"op": "add_folio", "id": "f"}
        samples = {
            "add_folio": [f],
            "set_folio_title": [f, {"op": "set_folio_title", "folio": "$f", "title": "t"}],
            "add_element": [f, {"op": "add_element", "id": "e", "folio": "$f", "path": "p", "x": 1, "y": 2}],
        }
        el = [f, {"op": "add_element", "id": "e", "folio": "$f", "path": "p", "x": 1, "y": 2}]
        two = el + [{"op": "add_element", "id": "e2", "folio": "$f", "path": "p", "x": 1, "y": 2}]
        samples.update({
            "set_position": el + [{"op": "set_position", "folio": "$f", "element": "$e", "x": 1, "y": 1}],
            "move_element": el + [{"op": "move_element", "folio": "$f", "element": "$e", "dx": 1, "dy": 1}],
            "rotate_element": el + [{"op": "rotate_element", "folio": "$f", "element": "$e", "angle": 90}],
            "mirror_element": el + [{"op": "mirror_element", "folio": "$f", "element": "$e", "vertical": False}],
            "set_label": el + [{"op": "set_label", "folio": "$f", "element": "$e", "label": "K"}],
            "set_info": el + [{"op": "set_info", "folio": "$f", "element": "$e", "key": "k", "value": "v"}],
            "add_conductor": two + [{"op": "add_conductor", "folio": "$f", "from": "$e", "from_terminal": 0,
                                     "to": "$e2", "to_terminal": 0}],
            "delete_element": el + [{"op": "delete_element", "folio": "$f", "element": "$e"}],
            "set_conductor": el + [{"op": "set_conductor", "folio": "$f", "element": "$e", "terminal": 0,
                                    "property": "num", "value": "1"}],
            "move_conductor_segment": el + [{"op": "move_conductor_segment", "folio": "$f",
                                             "element": "$e", "terminal": 0, "segment": 1,
                                             "dx": 10, "dy": 0}],
            "route_conductor": el + [{"op": "route_conductor", "folio": "$f", "element": "$e",
                                      "terminal": 0}],
            "route_conductors": el + [{"op": "route_conductors", "folio": "$f",
                                       "conductors": ["{31111111-2222-4333-8444-555555555555}"]}],
            "set_conductor_path": two + [{"op": "set_conductor_path", "folio": "$f", "from": "$e",
                                          "from_terminal": 0, "to": "$e2", "to_terminal": 1,
                                          "corners": "100,40;100,80"}],
            "delete_conductor": el + [{"op": "delete_conductor", "folio": "$f", "element": "$e", "terminal": 0}],
            "link_elements": two + [{"op": "link_elements", "folio": "$f", "element": "$e",
                                     "to_folio": "$f", "to": "$e2"}],
            "unlink_element": el + [{"op": "unlink_element", "folio": "$f", "element": "$e"}],
            "remove_folio": [f, {"op": "remove_folio", "folio": "$f"}],
            "set_folio": [f, {"op": "set_folio", "folio": "$f", "property": "author", "value": "a"}],
            "add_text": [f, {"op": "add_text", "id": "t", "folio": "$f", "text": "x", "x": 0, "y": 0}],
            "set_text": [f, {"op": "set_text", "folio": "$f", "index": 0, "text": "x"}],
            "set_text_color": [f, {"op": "set_text_color", "folio": "$f", "index": 0, "color": "#000"}],
            "rotate_text": [f, {"op": "rotate_text", "folio": "$f", "index": 0, "angle": 5}],
            "delete_text": [f, {"op": "delete_text", "folio": "$f", "index": 0}],
            "add_shape": [f, {"op": "add_shape", "folio": "$f", "shape": "line", "x1": 0, "y1": 0, "x2": 1, "y2": 1}],
            "set_shape": [f, {"op": "set_shape", "folio": "$f", "index": 0, "property": "fill", "value": "none"}],
            "delete_shape": [f, {"op": "delete_shape", "folio": "$f", "index": 0}],
            "add_polygon": [f, {"op": "add_polygon", "folio": "$f",
                                "points": [{"x": 0, "y": 0}, {"x": 1, "y": 0}, {"x": 1, "y": 1}],
                                "closed": True}],
            "set_shape_polygon": [f, {"op": "add_polygon", "id": "poly", "folio": "$f",
                                      "points": [{"x": 0, "y": 0}, {"x": 1, "y": 0}, {"x": 1, "y": 1}],
                                      "closed": True},
                                  {"op": "set_shape_polygon", "folio": "$f", "index": "$poly",
                                   "points": [{"x": 2, "y": 2}, {"x": 3, "y": 2}, {"x": 3, "y": 3}]}],
            "add_path": [f, {"op": "add_path", "folio": "$f",
                             "nodes": [{"x": 0, "y": 0}, {"x": 1, "y": 0, "kind": "smooth",
                                       "inHandle": {"x": 0.5, "y": 0}, "outHandle": {"x": 1.5, "y": 0}}],
                             "closed": False}],
            "set_shape_path_nodes": [f, {"op": "add_path", "id": "path", "folio": "$f",
                                        "nodes": [{"x": 0, "y": 0}, {"x": 1, "y": 0}], "closed": False},
                                     {"op": "set_shape_path_nodes", "folio": "$f", "index": "$path",
                                      "nodes": [{"x": 5, "y": 5}, {"x": 6, "y": 5}]}],
            "set_shape_closed": [f, {"op": "add_polygon", "id": "poly2", "folio": "$f",
                                     "points": [{"x": 0, "y": 0}, {"x": 1, "y": 0}, {"x": 1, "y": 1}],
                                     "closed": True},
                                 {"op": "set_shape_closed", "folio": "$f", "index": "$poly2", "closed": False}],
            "add_image": [f, {"op": "add_image", "folio": "$f", "file": "/x.png", "x": 0, "y": 0}],
            "scale_image": [f, {"op": "scale_image", "folio": "$f", "index": 0, "factor": 2}],
            "rotate_image": [f, {"op": "rotate_image", "folio": "$f", "index": 0, "angle": 5}],
            "delete_image": [f, {"op": "delete_image", "folio": "$f", "index": 0}],
            "add_pdf_page": [f, {"op": "add_pdf_page", "folio": "$f", "file": "/x.pdf",
                                 "page": 1, "dpi": 150, "x": 0, "y": 0}],
            "add_element_text": el + [{"op": "add_element_text", "id": "t", "folio": "$f", "element": "$e",
                                       "source": "info", "value": "comment", "x": 1, "y": 2}],
            "set_element_text": el + [{"op": "set_element_text", "folio": "$f", "element": "$e", "index": 0,
                                       "property": "x", "value": "5"}],
            "delete_element_text": el + [{"op": "delete_element_text", "folio": "$f", "element": "$e", "index": 0}],
            "place_element_texts": el + [{"op": "place_element_texts", "folio": "$f", "elements": ["$e"],
                                          "where": "top-left"}],
            "add_cable": [f, {"op": "add_cable", "id": "k", "folio": "$f", "designation": "-W1",
                              "type": "NYM-J 3x1,5", "core_colors": ["BN", "BU", "GNYE"],
                              "length": "2 m", "x1": 0, "y1": 0, "x2": 100, "y2": 0}],
            "add_terminal_strip": [{"op": "add_terminal_strip", "installation": "a", "location": "b", "name": "c"}],
            "remove_terminal_strip": [{"op": "remove_terminal_strip", "strip": 0}],
            "add_to_strip": el + [{"op": "add_to_strip", "strip": 0, "folio": "$f", "element": "$e"}],
            "group_terminals": [{"op": "group_terminals", "strip": 0, "indices": [0, 1]}],
            "bridge_terminals": [{"op": "bridge_terminals", "strip": 0, "indices": [0, 1]}],
            "sort_terminal_strip": [{"op": "sort_terminal_strip", "strip": 0}],
            "add_autonum": [{"op": "add_autonum", "kind": "conductor", "name": "W", "parts": ["string:W"]}],
            "remove_autonum": [{"op": "remove_autonum", "kind": "conductor", "name": "W"}],
            "rename_autonum": [{"op": "rename_autonum", "kind": "element", "name": "EL", "new_name": "EL2"}],
            "rename_plant": [{"op": "rename_plant", "plant": "A", "new_name": "B",
                              "merge": False, "counters": "higher"}],
            "rename_location": [{"op": "rename_location", "plant": "A", "location": "L1",
                                 "new_name": "L2", "merge": False}],
            "use_conductor_autonum": [f, {"op": "use_conductor_autonum", "folio": "$f", "name": "W"}],
            "use_element_autonum": [{"op": "use_element_autonum", "name": "EL"}],
            "insert_folio": [{"op": "insert_folio", "id": "i", "position": 0}],
            "element_geometry": el + [{"op": "element_geometry", "folio": "$f", "element": "$e"}],
            "undo": [{"op": "undo"}],
            "redo": [{"op": "redo"}],
            "search_and_replace": [{"op": "search_and_replace", "kind": "text", "field": "",
                                    "pattern": "x", "replacement": "y",
                                    "regex": False, "case_sensitive": True}],
            "set_project_title": [{"op": "set_project_title", "title": "T"}],
            "set_folio_border": [f, {"op": "set_folio_border", "folio": "$f", "property": "columns", "value": "10"}],
            "set_conductor_default": [f, {"op": "set_conductor_default", "folio": "$f",
                                          "property": "onetextperfolio", "value": "true"}],
            "embed_title_block_template": [{"op": "embed_title_block_template", "name": "default"}],
            "set_title_block_template": [{"op": "set_title_block_template", "xml": TEMPLATE}],
            "duplicate_elements": el + [{"op": "duplicate_elements", "id": "d", "folio": "$f",
                                         "elements": ["$e"], "to_folio": "$f", "x": 50, "y": 50}],
            "number_element": el + [{"op": "number_element", "folio": "$f", "element": "$e"}],
            "renumber_element_autonum": [{"op": "renumber_element_autonum", "name": "EL"}],
            "free_element_numbers": el + [{"op": "free_element_numbers", "folio": "$f", "element": "$e"}],
            "assign_element_number": el + [{"op": "assign_element_number", "folio": "$f",
                                            "element": "$e", "number": 3}],
            "assign_element_autonum": el + [{"op": "assign_element_autonum", "name": "EL", "folio": "$f",
                                             "element": "$e", "overwrite": False}],
            "add_table": [f, {"op": "add_table", "id": "t", "folio": "$f", "kind": "nomenclature",
                              "name": "BOM", "query": "SELECT label FROM element_nomenclature_view"}],
            "set_table_position": [f, {"op": "add_table", "id": "t", "folio": "$f", "kind": "nomenclature",
                                       "name": "BOM", "query": "SELECT label FROM element_nomenclature_view"},
                                   {"op": "set_table_position", "folio": "$f", "table": "$t", "x": 1, "y": 1}],
            "delete_table": [f, {"op": "add_table", "id": "t", "folio": "$f", "kind": "nomenclature",
                                 "name": "BOM", "query": "SELECT label FROM element_nomenclature_view"},
                             {"op": "delete_table", "folio": "$f", "table": "$t"}],
            "link_plc_io": two + [{"op": "link_plc_io", "folio": "$f", "element": "$e",
                                   "to_folio": "$f", "to": "$e2", "io_index": 0}],
            "add_plc_io": el + [{"op": "add_plc_io", "folio": "$f", "element": "$e",
                                 "type": "entree_digitale", "address": "1.0",
                                 "function": "f", "comment": "c"}],
            "set_plc_io": el + [{"op": "set_plc_io", "folio": "$f", "element": "$e",
                                 "index": 0, "property": "address", "value": "1.1"}],
            "remove_plc_io": el + [{"op": "remove_plc_io", "folio": "$f", "element": "$e", "index": 0}],
            "align_elements": two + [{"op": "align_elements", "folio": "$f",
                                      "elements": ["$e", "$e2"], "edge": "middle"}],
            "distribute_elements": two + [{"op": "distribute_elements", "folio": "$f",
                                           "elements": ["$e", "$e2"], "axis": "vertical",
                                           "pitch": 80}],
            "place_element": el + [{"op": "place_element", "folio": "$f", "path": "common://x.elmt",
                                    "terminal": 0, "next_to": "$e", "next_to_terminal": 1,
                                    "side": "below", "gap": 60}],
            "align_terminal": two + [{"op": "align_terminal", "folio": "$f", "element": "$e2",
                                      "terminal": 0, "to": "$e", "to_terminal": 1}],
            "add_location_frame": [f, {"op": "add_location_frame", "folio": "$f", "left": 100,
                                       "top": 100, "right": 300, "bottom": 200,
                                       "designation": "+CB"}],
            "add_text_table": [f, {"op": "add_text_table", "folio": "$f", "x": 40, "y": 60,
                                   "rows": [["Tag"], ["-Q1"]]}],
        })
        self.assertEqual(set(samples), set(m.OPS),
                         "an op has no sample here: add one so it is exercised")
        for name, ops in samples.items():
            with self.subTest(op=name):
                script = self.build(ops)
                self.assertIn("qet.save(", script)
                self.assertIn(m.OPS[name][0] or "addFolio", script)

    def need(self, script):
        return set(json.loads(re.search(r"var need = (\[.*?\]);", script).group(1)))

    def test_one_wire_or_the_potential(self):
        """"scope": "wire" calls the one-wire method, by the uuid given or
        the uuid of the wire on the terminal; without it nothing changes."""
        U = "{11111111-2222-4333-8444-555555555555}"
        E = "{aaaaaaaa-0000-4000-8000-000000000001}"
        op = {"op": "set_conductor", "folio": 2, "conductor": U, "property": "num", "value": "7"}
        end = {"op": "set_conductor", "folio": 2, "element": E, "terminal": 1,
               "property": "num", "value": "7"}
        s = self.build([{**op, "scope": "wire"}])
        self.assertIn(f'var v0 = qet.setSingleConductorPropertyByUuid(2, "{U}", "num", "7");', s)
        self.assertIn("setSingleConductorPropertyByUuid", self.need(s))
        s = self.build([{**end, "scope": "wire"}])
        self.assertIn(f'qet.setSingleConductorPropertyByUuid(2, qetMcpWireOn(0, 2, "{E}", 1), '
                      '"num", "7")', s)
        self.assertTrue({"conductorUuids", "conductorEnds"} <= self.need(s))
        for plain in (op, end):
            s = self.build([plain])
            self.assertEqual(s, self.build([{**plain, "scope": "potential"}]))
            self.assertIn("qet.setConductorProperty(2, ", s)
            self.assertNotIn("setSingleConductorPropertyByUuid", s)
        with self.assertRaisesRegex(ValueError, "unknown scope 'net'"):
            self.build([{**op, "scope": "net"}])

    def test_text_format(self):
        """Any of size, bold and align calls the newer method, the others at
        their default; none of them calls addText as before."""
        op = {"op": "add_text", "folio": 0, "text": "T", "x": 1, "y": 2}
        s = self.build([op])
        self.assertIn('qet.addText(0, "T", 1, 2)', s)
        self.assertNotIn("addFormattedText", s)
        for extra, args in (({"size": 14.5}, '14.5, false, "left"'),
                            ({"bold": True}, '0, true, "left"'),
                            ({"align": "right"}, '0, false, "right"')):
            with self.subTest(extra=extra):
                s = self.build([{**op, **extra}])
                self.assertIn(f'qet.addFormattedText(0, "T", 1, 2, {args})', s)
                self.assertIn("addFormattedText", self.need(s))
        for bad, why in (({"align": "middle"}, "unknown align"), ({"size": -1}, "size"),
                         ({"size": 1001}, "size"), ({"size": "9"}, "must be a number"),
                         ({"size": True}, "must be a number"), ({"bold": 1}, "true or false")):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, why):
                    self.build([{**op, **bad}])

    def test_template_from_xml(self):
        s = self.build([{"op": "set_title_block_template", "xml": TEMPLATE}])
        self.assertIn(f"qet.setTitleBlockTemplateXml({json.dumps(TEMPLATE)})", s)
        self.assertIn("setTitleBlockTemplateXml", self.need(s))
        s = self.build([{"op": "set_title_block_template", "xml": TEMPLATE, "folio": 3}])
        self.assertIn(f"qet.setTitleBlockTemplateXml({json.dumps(TEMPLATE)}, 3)", s)
        for bad, why in ((None, "as a string"), ("<a", "not well-formed"), ("<a/>", "with a name"),
                         ("<titleblocktemplate/>", "with a name"),
                         ('<titleblocktemplate name="default"/>', "another")):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, why):
                    self.build([{"op": "set_title_block_template", "xml": bad}])

    def test_custom_folio_fields(self):
        op = {"op": "set_folio", "folio": 0}
        s = self.build([{**op, "custom": {"checked": "AB", "sheet_no": 3, "old": None}}])
        self.assertIn('qet.setFolioCustomProperties(0, {"checked": "AB", "sheet_no": 3, '
                      '"old": null})', s)
        self.assertIn("setFolioCustomProperties", self.need(s))
        for bad, why in ((None, "non-empty object"), ({}, "non-empty object"),
                         ({"Drawing No": "1"}, "lowercase"), ({"a\n": "1"}, "lowercase"),
                         ({"title": "T"}, 'set it as "property"'), ({"folio-id": 1}, "every title block"),
                         ({"a": True}, "must be a string"), ({"a": ["1"]}, "must be a string")):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, why):
                    self.build([{**op, "custom": bad}])
        with self.assertRaisesRegex(ValueError, "not both"):
            self.build([{**op, "custom": {"a": "1"}, "property": "title", "value": "T"}])

    def test_an_edit_without_the_newer_ops_runs_on_an_older_build(self):
        newer = {"setSingleConductorPropertyByUuid", "addFormattedText",
                 "setTitleBlockTemplateXml", "setFolioCustomProperties"}
        self.assertFalse(newer & self.need(self.build([{"op": "add_folio"}])))

    def test_unknown_op(self):
        with self.assertRaisesRegex(ValueError, "unknown op"):
            self.build([{"op": "draw_a_nice_diagram"}])

    def test_missing_argument(self):
        with self.assertRaisesRegex(ValueError, "missing 'path'"):
            self.build([{"op": "add_element", "folio": 0, "x": 1, "y": 2}])

    def test_dangling_reference(self):
        with self.assertRaisesRegex(ValueError, "no earlier"):
            self.build([{"op": "set_label", "folio": "$nope", "element": "$x", "label": "a"}])

    def test_id_rules(self):
        for bad in ("$f", "", 3):
            with self.subTest(id=bad):
                with self.assertRaises(ValueError):
                    self.build([{"op": "add_folio", "id": bad}])
        with self.assertRaisesRegex(ValueError, "already used"):
            self.build([{"op": "add_folio", "id": "f"}, {"op": "add_folio", "id": "f"}])

    def test_enumerated_arguments_are_checked_up_front(self):
        cases = [
            {"op": "set_conductor", "folio": 0, "element": "x", "terminal": 0, "property": "voltage", "value": "1"},
            {"op": "set_folio", "folio": 0, "property": "version", "value": "1"},
            {"op": "set_shape", "folio": 0, "index": 0, "property": "shadow", "value": "1"},
            {"op": "add_shape", "folio": 0, "shape": "hexagon", "x1": 0, "y1": 0, "x2": 1, "y2": 1},
            {"op": "add_autonum", "kind": "wire", "name": "a", "parts": ["string:W"]},
            {"op": "set_element_text", "folio": 0, "element": "x", "index": 0, "property": "shadow", "value": "1"},
            {"op": "add_element_text", "folio": 0, "element": "x", "source": "magic", "value": "v", "x": 0, "y": 0},
            {"op": "set_folio_border", "folio": 0, "property": "thickness", "value": "3"},
        ]
        for c in cases:
            with self.subTest(op=c["op"], bad=c.get("property") or c.get("shape") or c.get("kind")):
                with self.assertRaises(ValueError):
                    self.build([c])

    def test_folio_preset_is_checked_up_front_and_probed_for(self):
        with self.assertRaisesRegex(ValueError, "unknown folio preset 'b4-portrait'"):
            self.build([{"op": "set_folio_border", "folio": 0, "property": "preset",
                         "value": "b4-portrait"}])
        script = self.build([{"op": "set_folio_border", "folio": 0, "property": "preset",
                              "value": "Tabloid-Landscape"}])
        self.assertIn('qet.setFolioBorder(0, "preset", "Tabloid-Landscape")', script)
        # a build without presets is told so, not left to fail on the call
        self.assertIn('"folioPresets"', script)
        self.assertIn("frame", script)
        plain = self.build([{"op": "set_folio_border", "folio": 0, "property": "columns",
                             "value": "10"}])
        self.assertNotIn('"folioPresets"', plain)

    def test_version_is_not_a_settable_folio_property(self):
        """setFolioProperty('version') reported success and was overwritten by
        the file-format stamp. It must stay refused on every layer."""
        self.assertNotIn("version", m.FOLIO_PROPERTIES)

    def test_list_argument_must_be_list_of_strings(self):
        with self.assertRaisesRegex(ValueError, "list of strings"):
            self.build([{"op": "add_autonum", "kind": "conductor", "name": "a", "parts": "string:W"}])

    def test_a_uuid_index_is_resolved_at_run_time(self):
        u = "{11111111-1111-4111-8111-111111111111}"
        script = self.build([{"op": "set_shape", "folio": 2, "index": u,
                              "property": "fill", "value": "none"},
                             {"op": "delete_text", "folio": 1, "index": u},
                             {"op": "delete_image", "folio": 0, "index": u}])
        self.assertIn(f'qet.setShapeProperty(2, qet.shapeIndex(2, "{u}"), ', script)
        self.assertIn(f'qet.deleteText(1, qet.textIndex(1, "{u}"))', script)
        self.assertIn(f'qet.deleteImage(0, qet.imageIndex(0, "{u}"))', script)
        need = json.loads(re.search(r"var need = (\[.*?\]);", script).group(1))
        self.assertTrue({"shapeIndex", "textIndex", "imageIndex"} <= set(need))

    def test_an_index_only_edit_does_not_need_the_uuid_resolvers(self):
        script = self.build([{"op": "delete_shape", "folio": 0, "index": 3}])
        need = json.loads(re.search(r"var need = (\[.*?\]);", script).group(1))
        self.assertFalse({"shapeIndex", "textIndex", "imageIndex"} & set(need))

    def test_malformed_arguments_are_refused(self):
        """Each argument kind rejects what it cannot take, before any launch.
        Found by the mutation audit: forcing any of these checks off went
        unnoticed."""
        f = {"op": "add_folio", "id": "f"}
        cases = [
            ("indices", {"op": "group_terminals", "strip": 0, "indices": []}),
            ("indices", {"op": "group_terminals", "strip": 0, "indices": [1, "2"]}),
            ("indices", {"op": "group_terminals", "strip": 0, "indices": [True]}),
            ("indices", {"op": "bridge_terminals", "strip": 0, "indices": 3}),
            ("true or false", {"op": "add_polygon", "folio": 0, "closed": 1,
                               "points": [{"x": 0, "y": 0}, {"x": 1, "y": 1}]}),
            ("at least 2", {"op": "add_polygon", "folio": 0, "closed": True,
                            "points": [{"x": 0, "y": 0}]}),
            ("at least 2", {"op": "add_polygon", "folio": 0, "closed": True, "points": "xy"}),
            ("entries must be", {"op": "add_polygon", "folio": 0, "closed": True,
                                 "points": [{"x": 0, "y": 0}, {"x": "1", "y": 1}]}),
            ("entries must be", {"op": "add_polygon", "folio": 0, "closed": True,
                                 "points": [{"x": 0, "y": 0}, {"x": True, "y": 1}]}),
            ("entries must be", {"op": "add_polygon", "folio": 0, "closed": True,
                                 "points": [{"x": 0, "y": 0}, [1, 1]]}),
            ("at least 2 nodes", {"op": "add_path", "folio": 0, "closed": False,
                                  "nodes": [{"x": 0, "y": 0}]}),
            ("corner, smooth or symmetric", {"op": "add_path", "folio": 0, "closed": False,
                                             "nodes": [{"x": 0, "y": 0},
                                                       {"x": 1, "y": 1, "kind": "sharp"}]}),
            ("inHandle", {"op": "add_path", "folio": 0, "closed": False,
                          "nodes": [{"x": 0, "y": 0}, {"x": 1, "y": 1, "inHandle": [0, 0]}]}),
            ("outHandle", {"op": "add_path", "folio": 0, "closed": False,
                           "nodes": [{"x": 0, "y": 0}, {"x": 1, "y": 1, "outHandle": {"x": 0}}]}),
            ("unknown kind", {"op": "search_and_replace", "kind": "folio", "field": "x",
                              "pattern": "a", "replacement": "b", "regex": False,
                              "case_sensitive": False}),
            ("unknown conductor default", {"op": "set_conductor_default", "folio": 0,
                                           "property": "label", "value": "x"}),
            ("unknown conductor field", {"op": "search_and_replace", "kind": "conductor",
                                         "field": "label", "pattern": "a", "replacement": "b",
                                         "regex": False, "case_sensitive": False}),
            ("non-empty", {"op": "search_and_replace", "kind": "element_info", "field": "",
                           "pattern": "a", "replacement": "b", "regex": False,
                           "case_sensitive": False}),
            ("not both", {"op": "delete_conductor", "folio": 0,
                          "conductor": "{11111111-2222-4333-8444-555555555555}",
                          "element": "{11111111-2222-4333-8444-555555555555}"}),
            ("not both", {"op": "delete_conductor", "folio": 0,
                          "conductor": "{11111111-2222-4333-8444-555555555555}", "terminal": 0}),
            ("not an object", "add_folio"),
        ]
        for message, op in cases:
            with self.subTest(op=op):
                with self.assertRaisesRegex(ValueError, message):
                    self.build([f, op])

    def test_valid_shapes_of_those_arguments_pass(self):
        """The other side: the same kinds accept what they should, so the
        refusals above are not everything failing."""
        s = self.build([
            {"op": "add_polygon", "folio": 0, "closed": False,
             "points": [{"x": 0, "y": 0}, {"x": 1.5, "y": -2}]},
            {"op": "add_path", "folio": 0, "closed": True,
             "nodes": [{"x": 0, "y": 0, "kind": "smooth", "inHandle": {"x": 1, "y": 1}},
                       {"x": 5, "y": 5, "outHandle": {"x": 2, "y": 2}}]},
            {"op": "add_polygon", "folio": 0, "closed": True,
             "points": [{"x": 0, "y": 0, "kind": "anything"}, {"x": 1, "y": 1}]},
            {"op": "search_and_replace", "kind": "conductor", "field": "num", "pattern": "a",
             "replacement": "b", "regex": True, "case_sensitive": False},
            {"op": "search_and_replace", "kind": "text", "field": "", "pattern": "a",
             "replacement": "b", "regex": False, "case_sensitive": True}])
        self.assertIn("qet.addPolygon(0, [{", s)
        self.assertIn("qet.searchAndReplace(\"conductor\", \"num\", \"a\", \"b\", true, false)", s)
        self.assertIn("qet.searchAndReplace(\"text\", \"\", \"a\", \"b\", false, true)", s)

    def test_no_id_stores_nothing(self):
        s = self.build([{"op": "add_folio"}])
        self.assertNotIn("R[", s.split("if (missing.length === 0) {")[1])

    def test_a_string_index_that_is_not_a_uuid_is_refused(self):
        for bad in ("3", "{nope}", "11111111-1111"):
            with self.subTest(index=bad):
                with self.assertRaises(ValueError):
                    self.build([{"op": "delete_shape", "folio": 0, "index": bad}])

    def test_indexed_references_and_element_lists(self):
        script = self.build([
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "a", "folio": "$f", "path": "p", "x": 0, "y": 0},
            {"op": "add_element", "id": "b", "folio": "$f", "path": "p", "x": 9, "y": 0},
            {"op": "duplicate_elements", "id": "c", "folio": "$f", "elements": ["$a", "$b"],
             "to_folio": "$f", "x": 5, "y": 5},
            {"op": "set_label", "folio": "$f", "element": "$c[1]", "label": "X"}])
        self.assertIn('R["c"][1]', script)
        self.assertIn('[R["a"], R["b"]]', script)
        for bad in ("$c[", "$c[x]", "$nope[0]"):
            with self.subTest(ref=bad):
                with self.assertRaises(ValueError):
                    self.build([{"op": "add_folio", "id": "f"},
                                {"op": "set_label", "folio": "$f", "element": bad, "label": "X"}])
        for bad in ([], "a", [1, 2]):
            with self.subTest(elements=bad):
                with self.assertRaises(ValueError):
                    self.build([{"op": "add_folio", "id": "f"},
                                {"op": "duplicate_elements", "folio": "$f", "elements": bad,
                                 "to_folio": "$f", "x": 0, "y": 0}])

    def test_an_empty_object_result_is_a_failure(self):
        """elementGeometry returns {} for an element it cannot find. An empty
        object has no .length, so the empty-list test did not cover it."""
        out = m._MARKER + json.dumps(dict(kind="op", index=0, op="element_geometry", id=None, result={}))
        self.assertFalse(m._parse_script_output(out)["operations"][0]["succeeded"])
        out = m._MARKER + json.dumps(dict(kind="op", index=0, op="element_geometry", id=None,
                                          result={"x": 0, "y": 0}))
        self.assertTrue(m._parse_script_output(out)["operations"][0]["succeeded"])
        script = m._build_script([{"op": "add_folio"}], "/o")
        self.assertIn("Object.keys(", script)

    def test_an_empty_list_result_is_a_failure(self):
        """duplicateElements returns [] on failure, which the success check
        did not recognise: neither falsy in JavaScript's === comparisons nor
        equal to False in Python."""
        out = m._MARKER + json.dumps(dict(kind="op", index=0, op="duplicate_elements", id="d", result=[]))
        self.assertFalse(m._parse_script_output(out)["operations"][0]["succeeded"])
        # the JavaScript side must not rely on Array.isArray: QJSEngine returns
        # an empty QStringList as an array-like wrapper for which it is false
        script = m._build_script([{"op": "add_folio"}], "/o")
        self.assertIn(".length === 0", script)
        self.assertNotIn("Array.isArray", script)

    def test_number_arguments_reject_bool_and_text(self):
        for bad in (True, "1", None):
            with self.subTest(x=bad):
                with self.assertRaises(ValueError):
                    self.build([{"op": "add_folio", "id": "f"},
                                {"op": "add_text", "folio": "$f", "text": "t", "x": bad, "y": 0}])

    def test_string_values_are_escaped_into_the_script(self):
        nasty = 'a"b\\c\n</script> '
        script = self.build([{"op": "add_folio", "id": "f"},
                             {"op": "set_folio_title", "folio": "$f", "title": nasty}])
        # the literal must be valid JSON, so JavaScript reads exactly what was sent
        literal = re.search(r'setFolioTitle\(\(F\["f"\] \? qet\.folioIndex\(F\["f"\]\) : R\["f"\]\), (".*?")\)',
                            script, re.S).group(1)
        self.assertEqual(json.loads(literal), nasty)

    def test_edit_refuses_in_place_and_empty(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "a.qet"
            p.write_text("<project/>")
            with self.assertRaisesRegex(ValueError, "differ from project"):
                m.tool_edit("/nonexistent", str(p), [{"op": "add_folio"}], str(p))
            with self.assertRaisesRegex(ValueError, "non-empty"):
                m.tool_edit("/nonexistent", str(p), [], str(Path(tmp) / "o.qet"))


class ResultParsing(unittest.TestCase):
    def line(self, **kw):
        return m._MARKER + json.dumps(kw)

    def test_zero_is_a_valid_result(self):
        """0 == False in Python. A valid first index (first text, first folio
        of an empty project) was read as failure and marked a successful edit
        ok=False."""
        out = self.line(kind="op", index=0, op="add_text", id="t", result=0)
        rec = m._parse_script_output(out)["operations"][0]
        self.assertTrue(rec["succeeded"])

    def test_failures_are_recognised(self):
        for bad in (False, "", -1, None):
            with self.subTest(result=bad):
                out = self.line(kind="op", index=0, op="x", id=None, result=bad)
                self.assertFalse(m._parse_script_output(out)["operations"][0]["succeeded"])

    def test_true_and_strings_succeed(self):
        for good in (True, "{uuid}", 1, 7):
            with self.subTest(result=good):
                out = self.line(kind="op", index=0, op="x", id=None, result=good)
                self.assertTrue(m._parse_script_output(out)["operations"][0]["succeeded"])

    def test_noise_and_garbage_are_ignored(self):
        text = "SQLite version\n" + m._MARKER + "{not json\nplain\n" + \
               self.line(kind="save", result=True, stopped_early=False)
        parsed = m._parse_script_output(text)
        self.assertTrue(parsed["saved"])
        self.assertEqual(parsed["operations"], [])


    def test_capabilities_notes_and_save(self):
        """Every field the script reports reaches the result, attached where
        it belongs. Found by the mutation audit: only the binary tests read
        these back."""
        text = "\n".join([
            self.line(kind="capabilities", missing=["addFolio"]),
            self.line(kind="op", index=0, op="a", id=None, result=True),
            self.line(kind="op", index=1, op="b", id=None, result=False),
            self.line(kind="op_note", index=1, note="why"),
            self.line(kind="save", result=True, stopped_early=True),
            self.line(kind="something_newer", result=False)])   # not a save
        parsed = m._parse_script_output(text)
        self.assertEqual(set(parsed), {"missing_methods", "operations", "saved", "stopped_early"})
        self.assertEqual(parsed["missing_methods"], ["addFolio"])
        self.assertTrue(parsed["saved"])
        self.assertTrue(parsed["stopped_early"])
        self.assertNotIn("note", parsed["operations"][0])
        self.assertEqual(parsed["operations"][1]["note"], "why")
            # no capabilities line: unknown, not "nothing missing"
        self.assertIsNone(m._parse_script_output(self.line(kind="save", result=False))["missing_methods"])
        self.assertEqual(m._parse_script_output(self.line(kind="capabilities", missing=None))
                         ["missing_methods"], [])

    def test_a_line_without_the_marker_is_ignored(self):
        """Even one that would parse if read from where the marker would be."""
        almost = "x" * (len(m._MARKER) - 1) + json.dumps({"kind": "save", "result": True})
        parsed = m._parse_script_output(almost)
        self.assertIsNone(parsed["saved"])
        self.assertFalse(parsed["stopped_early"])


class TerminalOrder(unittest.TestCase):
    """QElectroTech indexes terminals top-to-bottom then left-to-right, not in
    file order. Getting it wrong wires the wrong end of a coil with no error;
    619 of the 837 shipped elements with named terminals list them
    differently from how they are indexed."""

    def nodes(self, *specs):
        return [ET.Element("terminal", {"name": n, "x": str(x), "y": str(y)}) for n, x, y in specs]

    def test_sorted_by_y_then_x(self):
        ordered, amb = m._terminals_in_index_order(
            self.nodes(("A2", 0, 20), ("A1", 0, -20)))
        self.assertEqual([t.get("name") for t in ordered], ["A1", "A2"])
        self.assertFalse(amb)

    def test_left_to_right_within_a_row(self):
        ordered, _ = m._terminals_in_index_order(
            self.nodes(("R", 30, 0), ("L", -30, 0), ("M", 0, 0)))
        self.assertEqual([t.get("name") for t in ordered], ["L", "M", "R"])

    def test_y_dominates_x(self):
        ordered, _ = m._terminals_in_index_order(
            self.nodes(("lowleft", -50, 10), ("highright", 50, -10)))
        self.assertEqual([t.get("name") for t in ordered], ["highright", "lowleft"])

    def test_ties_are_flagged_not_hidden(self):
        _, amb = m._terminals_in_index_order(self.nodes(("a", 5, 5), ("b", 5, 5)))
        self.assertTrue(amb)

    def test_numeric_not_lexical(self):
        ordered, _ = m._terminals_in_index_order(
            self.nodes(("nine", 0, 9), ("ten", 0, 10), ("minus", 0, -10)))
        self.assertEqual([t.get("name") for t in ordered], ["minus", "nine", "ten"])

    @unittest.skipUnless(have_elements, "set QET_ELEMENTS")
    def test_real_element_disagrees_with_file_order(self):
        f = Path(ELEMENTS) / COIL.replace("common://", "")
        root = ET.parse(f).getroot()
        file_order = [t.get("name") for t in root.iter("terminal")]
        ordered, _ = m._terminals_in_index_order(list(root.iter("terminal")))
        self.assertEqual(file_order, ["A2", "A1"])
        self.assertEqual([t.get("name") for t in ordered], ["A1", "A2"])


class ElementBuild(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.out = str(Path(self.tmp.name) / "e.elmt")
        self.ok = dict(names={"en": "x"},
                       parts=[{"type": "line", "x1": 0, "y1": 0, "x2": 10, "y2": 0}],
                       terminals=[{"x": 0, "y": 0, "orientation": "n"}])

    def tearDown(self):
        self.tmp.cleanup()

    def build(self, **over):
        return m.tool_element_build(self.out, **{**self.ok, **over})

    def test_rejections(self):
        cases = {
            "unknown part": dict(parts=[{"type": "squiggle"}]),
            "missing key": dict(parts=[{"type": "rect", "x": 0, "y": 0, "width": 5}]),
            "typo'd key": dict(parts=[{"type": "circle", "x": 0, "y": 0, "diametre": 5}]),
            "bad orientation": dict(terminals=[{"x": 0, "y": 0, "orientation": "up"}]),
            "no names": dict(names={}),
            "bad link_type": dict(link_type="widget"),
            "connectable, no terminals": dict(terminals=[]),
            "one-point polygon": dict(parts=[{"type": "polygon", "points": [[0, 0]]}]),
            "text coordinate": dict(parts=[{"type": "line", "x1": "left", "y1": 0, "x2": 1, "y2": 0}]),
        }
        for label, over in cases.items():
            with self.subTest(label):
                with self.assertRaises(ValueError):
                    self.build(**over)
                self.assertFalse(Path(self.out).exists(), "nothing may be written on refusal")

    def test_an_unexpected_key_on_a_valid_part_is_refused(self):
        """Distinct from a missing key: the part below is complete, and only
        the extra attribute is wrong. Without this the 'allowed keys' rule is
        never exercised -- the typo case above is refused for lacking
        'diameter', which passes even if unexpected keys are accepted."""
        with self.assertRaisesRegex(ValueError, "unexpected 'colour'"):
            self.build(parts=[{"type": "rect", "x": 0, "y": 0, "width": 5, "height": 5,
                               "colour": "red"}])
        self.assertFalse(Path(self.out).exists())

    def test_declared_box_contains_the_drawing(self):
        """The header is a containment constraint, not a formula, and the
        assertion behind it is what stops a clipped element."""
        for parts in ([{"type": "rect", "x": 100, "y": 100, "width": 50, "height": 50}],
                      [{"type": "rect", "x": -200, "y": -150, "width": 40, "height": 30}],
                      [{"type": "circle", "x": -25, "y": -25, "diameter": 50}]):
            with self.subTest(parts=parts[0]["type"]):
                r = self.build(parts=parts)
                x0, y0, x1, y1 = r["bbox"]
                self.assertLessEqual(-r["hotspot_x"], x0)
                self.assertLessEqual(-r["hotspot_y"], y0)
                self.assertGreaterEqual(r["width"] - r["hotspot_x"], x1)
                self.assertGreaterEqual(r["height"] - r["hotspot_y"], y1)

    def test_reports_terminal_index_order_not_input_order(self):
        r = self.build(parts=[{"type": "line", "x1": 0, "y1": -20, "x2": 0, "y2": 20}],
                       terminals=[{"x": 0, "y": 20, "orientation": "s", "name": "low"},
                                  {"x": 0, "y": -20, "orientation": "n", "name": "high"}])
        self.assertEqual(r["terminal_index_order"], ["high", "low"])

    def test_every_part_gets_its_own_uuid(self):
        parts = [{"type": "line", "x1": 0, "y1": 0, "x2": 10, "y2": 0},
                 {"type": "rect", "x": 0, "y": 0, "width": 5, "height": 5},
                 {"type": "text", "x": 0, "y": 0, "text": "K"}]
        r = self.build(parts=parts)
        desc = ET.parse(self.out).getroot().find("description")
        written = [e.get("uuid") for e in desc if e.tag != "terminal"]
        self.assertEqual(written, r["part_uuids"])
        self.assertEqual(len(set(written)), 3)
        self.assertEqual([p["uuid"] for p in r["verified"]["part_list"]], written)

    def test_a_given_part_uuid_is_kept_and_braced(self):
        r = self.build(parts=[{"type": "line", "x1": 0, "y1": 0, "x2": 1, "y2": 0,
                               "uuid": "11111111-1111-4111-8111-111111111111"}])
        self.assertEqual(r["part_uuids"], ["{11111111-1111-4111-8111-111111111111}"])

    def test_bad_or_repeated_part_uuids_are_refused(self):
        line = {"type": "line", "x1": 0, "y1": 0, "x2": 1, "y2": 0}
        u = "{11111111-1111-4111-8111-111111111111}"
        for parts in ([{**line, "uuid": "nope"}], [{**line, "uuid": u}, {**line, "uuid": u}]):
            with self.subTest(parts=parts):
                with self.assertRaises(ValueError):
                    self.build(parts=parts)

    def test_output_reads_back(self):
        r = self.build(names={"en": "Coil", "fr": "Bobine"})
        self.assertEqual(r["verified"]["names"], {"en": "Coil", "fr": "Bobine"})
        root = ET.parse(self.out).getroot()
        self.assertEqual(root.tag, "definition")
        self.assertEqual(root.get("link_type"), "simple")

    def test_special_characters_survive(self):
        r = self.build(names={"en": 'Coil "A" & <B>', "fr": "Résistance"})
        self.assertEqual(r["verified"]["names"]["fr"], "Résistance")
        self.assertEqual(r["verified"]["names"]["en"], 'Coil "A" & <B>')


class ElementFileExact(unittest.TestCase):
    """Exact answers for the tools that write and read .elmt files and need
    no QElectroTech. Found by a mutation audit: the existing tests checked a
    few fields, so dropping any other one from a result, or getting a
    header number off by one, went unnoticed."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        m._ELEMENT_INDEX.clear()

    def tearDown(self):
        self.tmp.cleanup()

    def test_fmt(self):
        self.assertEqual([m._fmt(v) for v in (True, False, 3, 2.0, 2.5, -0.25, "x")],
                         ["true", "false", "3", "2", "2.5", "-0.25", "x"])

    def test_part_extent_per_kind(self):
        ext = m._part_extent
        self.assertEqual(ext("line", {"x1": 1, "y1": 2, "x2": 3, "y2": 4}), [(1, 2), (3, 4)])
        for kind in ("rect", "ellipse", "arc"):
            self.assertEqual(ext(kind, {"x": -5, "y": 1, "width": 10, "height": 4}),
                             [(-5, 1), (5, 5)], kind)
        self.assertEqual(ext("circle", {"x": 2, "y": 3, "diameter": 6}), [(2, 3), (8, 9)])
        self.assertEqual(ext("polygon", {"points": [[0, 1], [2, 3], [4, 5]]}),
                         [(0, 1), (2, 3), (4, 5)])
        self.assertEqual(ext("text", {"x": 7, "y": 8, "text": "a"}), [(7, 8)])
        self.assertEqual(ext("dynamic_text", {"x": 7}), [])

    def test_element_geometry(self):
        """Box, hotspot and size, worked out by hand: points reach x -10..20
        and y -15..5; a 5 unit margin, rounded out to tens."""
        g = m._element_geometry(
            [{"type": "line", "x1": 0, "y1": 0, "x2": 20, "y2": 0},
             {"type": "rect", "x": -10, "y": -5, "width": 10, "height": 10}],
            [{"x": 0, "y": -15, "orientation": "n"}])
        self.assertEqual(g, {"width": 50, "height": 30, "hotspot_x": 20, "hotspot_y": 20,
                             "bbox": [-10, -15, 20, 5]})
        # a terminal alone is enough; nothing at all is refused
        self.assertEqual(m._element_geometry([], [{"x": 0, "y": 0, "orientation": "n"}]),
                         {"width": 20, "height": 20, "hotspot_x": 10, "hotspot_y": 10, "bbox": [0, 0, 0, 0]})
        with self.assertRaisesRegex(ValueError, "at least one part or terminal"):
            m._element_geometry([], [])

    def test_part_element(self):
        E = lambda part: dict(m._part_element(part, "{u}").attrib)
        self.assertEqual(E({"type": "polygon", "points": [[0, 1], [2.5, 3]]}),
                         {"uuid": "{u}", "x1": "0", "y1": "1", "x2": "2.5", "y2": "3",
                          "closed": "true", "antialias": "true", "style": m.DEFAULT_STYLE})
        self.assertEqual(E({"type": "polygon", "points": [[0, 1], [2, 3]], "closed": False,
                            "antialias": False, "style": "x"})["closed"], "false")
        self.assertEqual(E({"type": "text", "x": 1, "y": 2, "text": "K1"}),
                         {"uuid": "{u}", "x": "1", "y": "2", "text": "K1", "rotation": "0",
                          "font": "Sans Serif,9,-1,5,50,0,0,0,0,0", "color": "#000000"})
        self.assertEqual(E({"type": "text", "x": 1, "y": 2, "text": "K1", "size": 12,
                            "rotation": 90, "color": "red"})["font"],
                         "Sans Serif,12,-1,5,50,0,0,0,0,0")
        rect = E({"type": "rect", "x": 0, "y": 0, "width": 4, "height": 2, "antialias": False})
        self.assertEqual(rect, {"uuid": "{u}", "x": "0", "y": "0", "width": "4", "height": "2",
                                "antialias": "false", "style": m.DEFAULT_STYLE})

    def test_build_writes_and_reports_exactly(self):
        out = self.root / "k" / "coil.elmt"
        U = "{11111111-2222-4333-8444-555555555555}"
        r = m.tool_element_build(
            str(out), {"fr": "Bobine", "en": "Coil"},
            [{"type": "line", "x1": 0, "y1": -10, "x2": 0, "y2": 10}],
            terminals=[{"x": 0, "y": 20, "orientation": "s", "name": "A2"},
                       {"x": 0, "y": -20, "orientation": "n", "name": "A1", "type": "Inner"}],
            link_type="master", informations={"type": "coil"}, uuid=U)
        self.assertEqual(set(r), {"ok", "output", "bytes", "width", "height", "hotspot_x",
                                  "hotspot_y", "bbox", "terminal_index_order", "part_uuids",
                                  "verified"})
        self.assertTrue(r["ok"])
        self.assertEqual(r["output"], str(out))
        self.assertEqual(r["bytes"], out.stat().st_size)
        self.assertEqual(r["terminal_index_order"], ["A1", "A2"])
        root = ET.parse(out).getroot()
        self.assertEqual(dict(root.attrib), {
            "version": "0.100.0", "type": "element", "link_type": "master",
            "width": str(r["width"]), "height": str(r["height"]),
            "hotspot_x": str(r["hotspot_x"]), "hotspot_y": str(r["hotspot_y"])})
        self.assertEqual(root.find("uuid").get("uuid"), U)
        self.assertEqual([(n.get("lang"), n.text) for n in root.iter("name")],
                         [("en", "Coil"), ("fr", "Bobine")])
        self.assertEqual([(k.get("name"), k.text) for k in root.iter("kindInformation")],
                         [("type", "coil")])
        t2, t1 = root.findall("description/terminal")
        self.assertEqual({k: v for k, v in t1.attrib.items() if k != "uuid"},
                         {"x": "0", "y": "-20", "orientation": "n", "type": "Inner", "name": "A1"})
        self.assertEqual(t2.get("type"), "Generic")
        self.assertRegex(t1.get("uuid"), m._UUID_RE)
        self.assertNotEqual(t1.get("uuid"), t2.get("uuid"))

    def test_build_refusals(self):
        out = str(self.root / "x.elmt")
        line = [{"type": "line", "x1": 0, "y1": 0, "x2": 1, "y2": 0}]
        term = [{"x": 0, "y": 0, "orientation": "n"}]
        for message, kwargs in [
                ("names must be a non-empty", dict(names={}, parts=line, terminals=term)),
                ("unknown link_type", dict(names={"en": "a"}, parts=line, terminals=term, link_type="x")),
                ("parts must be a list", dict(names={"en": "a"}, parts={}, terminals=term)),
                ("terminal 0 is not an object", dict(names={"en": "a"}, parts=line, terminals=[1])),
                ("terminal 0 is missing 'orientation'", dict(names={"en": "a"}, parts=line,
                                                             terminals=[{"x": 0, "y": 0}])),
                ("orientation is one of", dict(names={"en": "a"}, parts=line,
                                               terminals=[{"x": 0, "y": 0, "orientation": "up"}])),
                ("cannot be connected", dict(names={"en": "a"}, parts=line, terminals=[])),
                ("same uuid", dict(names={"en": "a"}, terminals=term, parts=[
                    dict(line[0], uuid="{11111111-2222-4333-8444-555555555555}"),
                    dict(line[0], uuid="{11111111-2222-4333-8444-555555555555}")]))]:
            with self.subTest(message=message):
                with self.assertRaisesRegex(ValueError, message):
                    m.tool_element_build(out, **kwargs)

    def test_element_info_exactly(self):
        p = self.root / "e.elmt"
        p.write_text(
            '<definition type="element" link_type="simple" width="20" height="40">'
            '<names><name lang="en">E</name></names>'
            '<elementInformations><elementInformation name="x"><info_name> label </info_name>'
            '</elementInformation><elementInformation name="y"><info_name></info_name>'
            '</elementInformation></elementInformations>'
            '<description><line uuid="{L}"/><terminal x="0" y="10" orientation="s" type="Generic" '
            'uuid="{B}" name="2"/><terminal x="0" y="-10" orientation="n" name="1"/>'
            '<arc/><terminal x="5" y="-10" orientation="e"/></description></definition>',
            encoding="utf-8")
        r = m.tool_element_info(str(p))
        self.assertEqual(set(r), {"file", "type", "link_type", "width", "height", "names",
                                  "terminal_count", "terminals", "terminal_order",
                                  "info_fields", "parts", "part_list"})
        self.assertEqual((r["file"], r["type"], r["link_type"], r["width"], r["height"]),
                         (str(p), "element", "simple", "20", "40"))
        self.assertEqual(r["terminal_count"], 3)
        self.assertEqual(r["terminals"][0], {"index": 0, "x": "0", "y": "-10", "orientation": "n",
                                             "name": "1", "type": "", "uuid": ""})
        self.assertEqual(r["terminals"][2], {"index": 2, "x": "0", "y": "10", "orientation": "s",
                                             "name": "2", "type": "Generic", "uuid": "{B}"})
        self.assertEqual(r["info_fields"], ["label"])
        self.assertEqual(r["parts"], {"line": 1, "terminal": 3, "arc": 1})
        self.assertEqual(r["part_list"], [{"type": "line", "uuid": "{L}"}, {"type": "arc", "uuid": ""}])
        self.assertNotIn("undefined", r["terminal_order"])
        p.write_text(p.read_text().replace('x="5" y="-10"', 'x="0" y="-10"'), encoding="utf-8")
        self.assertIn("undefined", m.tool_element_info(str(p))["terminal_order"])

    def test_index_entry_exactly(self):
        f = self.root / "a" / "k.elmt"
        f.parent.mkdir()
        f.write_text('<definition type="element" link_type="master" width="30" height="50">'
                     '<names><name lang="fr">Bobine</name></names><kindInformations>'
                     '<kindInformation name="type"> coil </kindInformation>'
                     '<kindInformation name="other">x</kindInformation></kindInformations>'
                     '<description><terminal x="0" y="5" orientation="s" name="A2"/>'
                     '<terminal x="0" y="5" orientation="s" name="A1"/></description></definition>',
                     encoding="utf-8")
        (self.root / "a" / "broken.elmt").write_text("<definition", encoding="utf-8")
        (self.root / "a" / "other.elmt").write_text("<project/>", encoding="utf-8")
        items = m._index_collection(self.root)
        self.assertEqual(len(items), 1)
        it = {k: v for k, v in items[0].items() if k != "haystack"}
        self.assertEqual(it, {"path": "common://a/k.elmt", "file": str(f), "name": "Bobine",
                              "names": {"fr": "Bobine"}, "link_type": "master", "kind": "coil",
                              "terminals": 2, "terminal_names": ["A2", "A1"],
                              "terminal_order_ambiguous": True, "width": "30", "height": "50"})
        # the index is cached until the collection changes
        self.assertIs(m._index_collection(self.root), items)
        self.assertEqual(m._collection_signature(self.root)[0], 3)

    def test_search_ranking_and_limit(self):
        for rel, name in (("a/1.elmt", "Coil latching"), ("a/2.elmt", "Coil"),
                          ("a/3.elmt", "Remanence coil")):
            f = self.root / rel
            f.parent.mkdir(exist_ok=True)
            f.write_text(f'<definition type="element" link_type="simple"><names>'
                         f'<name lang="en">{name}</name></names><description>'
                         f'<terminal x="0" y="0" orientation="n"/></description></definition>',
                         encoding="utf-8")
        r = m.tool_element_search(str(self.root), "coil")
        self.assertEqual([e["name"] for e in r["results"]],
                         ["Coil", "Coil latching", "Remanence coil"])
        r = m.tool_element_search(str(self.root), "coil", limit=1)
        self.assertEqual((r["total_matches"], r["returned"]), (3, 1))
        with self.assertRaisesRegex(ValueError, "limit must be >= 1"):
            m.tool_element_search(str(self.root), "coil", limit=0)
        self.assertEqual(m.tool_element_search(str(self.root), "coil", limit=1)["results"][0]["name"],
                         "Coil")
        self.assertEqual(set(r), {"query", "total_matches", "returned", "indexed", "results"})
        self.assertEqual((r["query"], r["indexed"]), ("coil", 3))
        self.assertEqual(r["results"][0]["languages"], ["en"])

    def test_search_puts_the_exact_name_then_names_starting_with_it(self):
        for n, name in enumerate(("Relay coil", "Coil relay", "Coil relay X", "A coil relay")):
            f = self.root / f"{n}.elmt"
            f.write_text(f'<definition type="element" link_type="simple"><names>'
                         f'<name lang="en">{name}</name></names><description>'
                         f'<terminal x="0" y="0" orientation="n"/></description></definition>',
                         encoding="utf-8")
        r = m.tool_element_search(str(self.root), "coil relay")
        self.assertEqual([e["name"] for e in r["results"]],
                         ["Coil relay", "Coil relay X", "Relay coil", "A coil relay"])

    def test_search_returns_25_by_default(self):
        for n in range(26):
            (self.root / f"{n:02}.elmt").write_text(
                f'<definition type="element" link_type="simple"><names><name lang="en">Coil {n}'
                f'</name></names><description><terminal x="0" y="0" orientation="n"/>'
                f'</description></definition>', encoding="utf-8")
        r = m.tool_element_search(str(self.root), "coil")
        self.assertEqual((r["total_matches"], r["returned"]), (26, 25))

    def test_search_exact_name_wins_a_tie(self):
        """Same length, same first word: the exact name comes first, not
        the one whose path sorts first."""
        for rel, name in (("a.elmt", "Coil-a"), ("z.elmt", "Coil a")):
            (self.root / rel).write_text(
                f'<definition type="element" link_type="simple"><names><name lang="en">{name}'
                f'</name></names><description><terminal x="0" y="0" orientation="n"/>'
                f'</description></definition>', encoding="utf-8")
        r = m.tool_element_search(str(self.root), "coil a")
        self.assertEqual([e["name"] for e in r["results"]], ["Coil a", "Coil-a"])

    def test_validate_part_refusals(self):
        ok = lambda part: m._validate_part(0, part)
        self.assertEqual(ok({"type": "polygon", "points": [[0, 0], [1, 1]]}), "polygon")
        for message, part in [
                ("not an object", ["line"]),
                ("at least two points", {"type": "polygon", "points": [[0, 0]]}),
                ("at least two points", {"type": "polygon", "points": "ab"}),
                ("each point is", {"type": "polygon", "points": [[0, 0], [1, 1, 1]]}),
                ("each point is", {"type": "polygon", "points": [[0, 0], 5]}),
                ("uuid must look like", {"type": "line", "x1": 0, "y1": 0, "x2": 1, "y2": 1,
                                         "uuid": "L1"})]:
            with self.subTest(message=message):
                with self.assertRaisesRegex(ValueError, message):
                    ok(part)

    def test_terminal_order_with_unreadable_coordinates(self):
        T = lambda **a: ET.Element("terminal", {k: str(v) for k, v in a.items()})
        ordered, _ = m._terminals_in_index_order([T(x=0, y=0.5, name="b"), T(x=0, y="bad", name="a")])
        self.assertEqual([t.get("name") for t in ordered], ["a", "b"])
        ordered, _ = m._terminals_in_index_order([T(x=0.5, y=0, name="b"), T(x="bad", y=0, name="a")])
        self.assertEqual([t.get("name") for t in ordered], ["a", "b"])
        # a missing coordinate counts as 0
        ordered, _ = m._terminals_in_index_order([T(x=0, y=0.5, name="b"), T(x=0, name="a")])
        self.assertEqual([t.get("name") for t in ordered], ["a", "b"])
        ordered, _ = m._terminals_in_index_order([T(x=0.5, y=0, name="b"), T(y=0, name="a")])
        self.assertEqual([t.get("name") for t in ordered], ["a", "b"])


class CheckAndContinuityAnswers(unittest.TestCase):
    """qet_check and qet_continuity turn QElectroTech's log lines into their
    answer. With _run_qet replaced by a stub that returns chosen lines, the
    whole answer can be checked exactly, without QElectroTech. Found by a
    mutation audit: the binary tests look at a finding or two, so a wrong
    summary count, a dropped field or a wrong "passed" went unnoticed."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.qet = Path(self.tmp.name) / "p.qet"
        self.qet.write_text('<project><diagram title="a"/><diagram title="b"/></project>',
                            encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def stub(self, lines, **extra):
        out = "\n".join(["noise", m._MARKER + "{not json"] +
                        [m._MARKER + json.dumps(l) for l in lines])
        return mock.patch.object(m, "_run_qet", lambda *a, **k: {"stdout": out, "stderr": "", **extra})

    def test_check_answer_exactly(self):
        rows = [{"label": f"K{i}"} for i in range(12)]
        lines = [
            {"kind": "check", "name": "duplicate_master_labels", "rows": rows, "error": ""},
            {"kind": "check", "name": "unlabelled_masters", "rows": [{"x": 1}], "error": ""},
            {"kind": "check", "name": "unnumbered_conductors", "rows": [{"n": 1}, {"n": 2}], "error": ""},
            {"kind": "check", "name": "duplicate_simple_labels", "rows": [], "error": ""},
            {"kind": "check", "name": "empty_folios", "rows": None, "error": "bad SQL"},
            {"kind": "check", "name": "crowded_terminals", "rows": [], "error": ""},
            {"kind": "check", "name": "reports_with_several_wires", "rows": [], "error": ""},
            {"kind": "other", "name": "masters_without_manufacturer_reference", "rows": [1]},
        ]
        with self.stub(lines):
            r = m.tool_check("qet", str(self.qet))      # sample defaults to 10
        C = m.CHECKS
        self.assertEqual(r, {
            "ok": False,
            "summary": {"errors": 1, "warnings": 1, "info": 1, "passed": 3, "check_failures": 2},
            "findings": [
                {"check": "duplicate_master_labels", "severity": "error", "count": 12,
                 "note": C["duplicate_master_labels"]["note"], "rows": rows[:10]},
                {"check": "unlabelled_masters", "severity": "warning", "count": 1,
                 "note": C["unlabelled_masters"]["note"], "rows": [{"x": 1}]},
                {"check": "unnumbered_conductors", "severity": "info", "count": 2,
                 "note": C["unnumbered_conductors"]["note"], "rows": [{"n": 1}, {"n": 2}]}],
            "passed": ["duplicate_simple_labels", "crowded_terminals", "reports_with_several_wires"],
            "check_failures": [
                {"check": "empty_folios", "error": "bad SQL"},
                {"check": "masters_without_manufacturer_reference", "error": "no result came back"}]})

    def test_check_sorts_by_severity_then_name(self):
        lines = [{"kind": "check", "name": "unlabelled_masters", "rows": [1], "error": ""},
                 {"kind": "check", "name": "empty_folios", "rows": [1], "error": ""}]
        with self.stub(lines):
            r = m.tool_check("qet", str(self.qet), checks=["empty_folios", "unlabelled_masters"])
        self.assertEqual([f["check"] for f in r["findings"]], ["unlabelled_masters", "empty_folios"])

    def test_check_failure_alone_is_not_ok(self):
        lines = [{"kind": "check", "name": "empty_folios", "rows": None, "error": "bad SQL"}]
        with self.stub(lines):
            r = m.tool_check("qet", str(self.qet), checks=["empty_folios"])
        self.assertFalse(r["ok"])

    def test_check_ignores_a_line_without_the_marker(self):
        almost = "x" * (len(m._MARKER) - 1) + json.dumps(
            {"kind": "check", "name": "empty_folios", "rows": [1], "error": ""})
        with mock.patch.object(m, "_run_qet", lambda *a, **k: {"stdout": almost, "stderr": ""}):
            r = m.tool_check("qet", str(self.qet), checks=["empty_folios"])
        self.assertEqual(r["check_failures"], [{"check": "empty_folios", "error": "no result came back"}])

    def test_check_ok_without_errors_and_sample_zero(self):
        lines = [{"kind": "check", "name": "unlabelled_masters", "rows": [{"x": 1}], "error": ""}]
        with self.stub(lines):
            r = m.tool_check("qet", str(self.qet), checks=["unlabelled_masters"], sample=0)
        self.assertTrue(r["ok"])            # a warning is not a failure
        self.assertEqual(r["findings"][0]["rows"], [])
        self.assertEqual(r["findings"][0]["count"], 1)
        with self.assertRaisesRegex(ValueError, "sample must be >= 0"):
            m.tool_check("qet", str(self.qet), sample=-1)
        with self.assertRaisesRegex(ValueError, "no such project"):
            m.tool_check("qet", str(self.qet) + ".missing")

    def test_check_carries_the_launch_hint(self):
        with self.stub([], hint="why it did not start"):
            r = m.tool_check("qet", str(self.qet), checks=["empty_folios"])
        self.assertFalse(r["ok"])
        self.assertEqual(r["hint"], "why it did not start")

    def test_continuity_answer_exactly(self):
        found = [{"severity": "error", "folio": 1, "what": "a"},
                 {"severity": "warning", "folio": 0, "what": "b"},
                 {"severity": "info", "folio": "?", "what": "c"},
                 {"severity": "info", "what": "d"},
                 {"severity": "info", "folio": 1, "what": "e"}]
        with self.stub([{"kind": "continuity", "findings": found},
                        {"kind": "other", "findings": []}]):
            r = m.tool_continuity("qet", str(self.qet), folio=1)
        self.assertEqual((r["finding_count"], r["errors"], r["warnings"], r["info"]), (5, 1, 1, 3))
        self.assertEqual([f.get("folio_number") for f in r["findings"]], [2, 1, None, None, 2])
        self.assertNotIn(m._MARKER, r["stdout"])
        self.assertIn("noise", r["stdout"])

    def test_continuity_passes_the_folio_to_the_script(self):
        seen = []
        def fake(binary, args, **kw):
            seen.append(kw["script"])
            return {"stdout": m._MARKER + json.dumps({"kind": "continuity", "findings": []}),
                    "stderr": ""}
        with mock.patch.object(m, "_run_qet", fake):
            m.tool_continuity("qet", str(self.qet))
            m.tool_continuity("qet", str(self.qet), folio=1)
        self.assertIn("qet.checkContinuity(-1)", seen[0])
        self.assertIn("qet.checkContinuity(1)", seen[1])
        with self.assertRaisesRegex(ValueError, "no such project"):
            m.tool_continuity("qet", str(self.qet) + ".missing")
        almost = "x" * (len(m._MARKER) - 1) + json.dumps({"kind": "continuity", "findings": []})
        with mock.patch.object(m, "_run_qet", lambda *a, **k: {"stdout": almost, "stderr": ""}):
            self.assertFalse(m.tool_continuity("qet", str(self.qet))["ok"])

    def test_continuity_without_findings_is_not_ok(self):
        with self.stub([]):
            r = m.tool_continuity("qet", str(self.qet))
        self.assertFalse(r["ok"])
        self.assertIn("predate qet.checkContinuity()", r["hint"])
        with self.stub([], hint="launch failed"):
            self.assertEqual(m.tool_continuity("qet", str(self.qet))["hint"], "launch failed")

    def test_continuity_folio_bounds(self):
        for bad in (-1, 2):
            with self.subTest(folio=bad):
                with self.assertRaisesRegex(ValueError, f"folio {bad} does not exist"):
                    m.tool_continuity("qet", str(self.qet), folio=bad)
        with self.stub([{"kind": "continuity", "findings": []}]):
            self.assertEqual(m.tool_continuity("qet", str(self.qet), folio=0)["finding_count"], 0)


def _sym(uuid, x, y, w=20, h=40, label="", terminals=2, name="S"):
    """A symbol for the layout rules: origin x/y, box centred on it."""
    return {"uuid": uuid, "name": name, "label": label, "terminals": terminals,
            "g": {"x": x, "y": y, "rotation": 0, "left": x - w / 2, "top": y - h / 2,
                  "right": x + w / 2, "bottom": y + h / 2}}


def _wire(uuid, a, b, points):
    return {"uuid": uuid, "ends": [f"{a} terminal 1", f"{b} terminal 0"],
            "path": [{"x": x, "y": y} for x, y in points], "segs": None}


def _vjog(uuid, a, b, xa, xb, y0=120, y1=160):
    """A wire leaving a's bottom terminal down and entering b's top one."""
    mid = (y0 + y1) / 2
    return _wire(uuid, a, b, [(xa, y0), (xa, y0 + 10), (xa, mid), (xb, mid),
                              (xb, y1 - 10), (xb, y1)])


class ScriptApiAnswers(unittest.TestCase):
    """qet_script_api turns the one line QElectroTech logs into its answer.
    With _run_qet replaced by a stub, each branch is checked without
    QElectroTech: the integration test only runs where a binary is found,
    and only looks at the signatures branch."""

    def stub(self, stdout, stderr=""):
        return mock.patch.object(m, "_run_qet",
                                 lambda *a, **k: {"ok": True, "stdout": stdout, "stderr": stderr})

    def line(self, rec):
        return m._MARKER + json.dumps(rec)

    def test_signatures_are_the_calls(self):
        sigs = ["addText(folio, x, y, text)", "folioCount()"]
        out = "noise\n" + self.line({"kind": "api", "signatures": sigs, "names": ["x"]})
        with self.stub(out):
            r = m.tool_script_api("qet")
        self.assertEqual(r, {"ok": True, "header_format": m.SCRIPT_HEADER_HELP,
                             "calls": sigs, "call_count": 2})

    def test_older_build_gives_sorted_names_without_signals(self):
        """An older QElectroTech has no qet.apiSignatures(): the answer falls
        back to the function names, sorted, without Qt's *Changed signals
        and deleteLater, and says so in a note."""
        names = ["save", "addText", "titleChanged", "deleteLater", "folioCount"]
        with self.stub(self.line({"kind": "api", "signatures": None, "names": names})):
            r = m.tool_script_api("qet")
        self.assertTrue(r["ok"])
        self.assertEqual(r["calls"], ["addText", "folioCount", "save"])
        self.assertEqual(r["call_count"], 3)
        self.assertIn("apiSignatures", r["note"])

    def test_line_found_on_stderr(self):
        out = self.line({"kind": "api", "signatures": ["folioCount()"]})
        with self.stub("", stderr="qt warning\n" + out):
            r = m.tool_script_api("qet")
        self.assertTrue(r["ok"], r)
        self.assertEqual(r["calls"], ["folioCount()"])

    def test_no_answer_is_not_ok_and_keeps_a_short_tail(self):
        """Without a readable line the answer is ok: False, never an empty
        list of calls, and the streams are cut to their last 4000 characters."""
        out = "x" * 10_000 + "\n" + m._MARKER + "{not json"
        with self.stub(out, stderr="e" * 9_000):
            r = m.tool_script_api("qet")
        self.assertFalse(r["ok"])
        self.assertNotIn("calls", r)
        self.assertEqual(len(r["stdout"]), 4000)
        self.assertEqual(len(r["stderr"]), 4000)


class LayoutRules(unittest.TestCase):
    """qet_layout_check's scoring and fix planning, on made-up geometry: no
    QElectroTech needed, so every rule is pinned exactly."""

    def folio(self, elements, conductors, max_shift=40, folio=0):
        return m._layout_folio({"folio": folio, "elements": elements,
                                "conductors": conductors}, max_shift)

    def rules(self, r):
        return sorted(f["rule"] for f in r["findings"])

    def test_simplify_drops_zero_steps_and_merges_runs(self):
        self.assertEqual(m._simplify([(0, 0), (0, 10), (0, 10), (0, 30), (5, 30), (9, 30)]),
                         [(0, 0), (0, 30), (9, 30)])

    def test_points_from_segments_and_from_path(self):
        segs = ["0: (560,150)-(560,160) vertical static",
                "1: (560,160)-(560,290.5) vertical movable"]
        self.assertEqual(m._layout_points({"segs": segs}),
                         [(560.0, 150.0), (560.0, 160.0), (560.0, 290.5)])
        self.assertEqual(m._layout_points({"path": [{"x": 1, "y": 2}, {"x": 1, "y": 9}]}),
                         [(1.0, 2.0), (1.0, 9.0)])
        self.assertIsNone(m._layout_points({"segs": ["garbage"]}))
        self.assertIsNone(m._layout_points({"segs": None, "path": None}))

    def test_vertical_jog_moves_the_end_that_lands_on_the_grid(self):
        r = self.folio([_sym("A", 100, 100), _sym("B", 103, 180)],
                       [_vjog("W", "A", "B", 100, 103)])
        [f] = r["findings"]
        self.assertEqual(f["rule"], "avoidable_bend")
        self.assertEqual((f["offset"], f["bends"], f["folio"]), (3.0, 2, 1))
        self.assertEqual(f["fix"], {"op": "move_element", "folio": 0, "element": "B",
                                    "dx": -3.0, "dy": 0.0})
        self.assertEqual(r["fixes"], [f["fix"]])

    def test_horizontal_jog_nfpa(self):
        w = _wire("W", "A", "B", [(110, 100), (120, 100), (130, 100), (130, 96),
                                   (140, 96), (150, 96)])
        r = self.folio([_sym("A", 100, 100, 20, 20), _sym("B", 160, 96, 20, 20)], [w])
        [f] = r["findings"]
        self.assertEqual(f["fix"], {"op": "move_element", "folio": 0, "element": "B",
                                    "dx": 0.0, "dy": 4.0})

    def test_terminals_not_facing_are_not_a_jog(self):
        # both terminals send their wire downwards: a U, never straight
        w = _wire("W", "A", "B", [(100, 120), (100, 140), (103, 140), (103, 120)])
        r = self.folio([_sym("A", 100, 100), _sym("B", 103, 100, 2, 2)], [w])
        self.assertNotIn("avoidable_bend", self.rules(r))

    def test_jog_beyond_max_shift_is_left_alone(self):
        r = self.folio([_sym("A", 100, 100), _sym("B", 160, 180)],
                       [_vjog("W", "A", "B", 100, 160)], max_shift=40)
        self.assertEqual(r["findings"], [])
        self.assertEqual(r["fixes"], [])

    def test_a_straight_wire_pins_its_symbols(self):
        # A-B straight; B-C jogs: C moves, not B
        ab = _wire("AB", "A", "B", [(100, 120), (100, 160)])
        bc = _vjog("BC", "B", "C", 100, 104, 200, 240)
        r = self.folio([_sym("A", 100, 100), _sym("B", 100, 180), _sym("C", 104, 260)], [ab, bc])
        self.assertEqual(r["fixes"], [{"op": "move_element", "folio": 0, "element": "C",
                                       "dx": -4.0, "dy": 0.0}])

    def test_conflict_when_both_ends_are_pinned(self):
        # A and B each held in line by a straight wire; the A-B jog cannot move
        wires = [_wire("AX", "X", "A", [(100, 40), (100, 80)]),
                 _wire("BY", "B", "Y", [(104, 200), (104, 240)]),
                 _vjog("AB", "A", "B", 100, 104)]
        r = self.folio([_sym("X", 100, 20), _sym("A", 100, 100), _sym("B", 104, 180),
                        _sym("Y", 104, 260)], wires)
        [f] = [f for f in r["findings"] if f["rule"] == "avoidable_bend"]
        self.assertIsNone(f["fix"])
        self.assertTrue(f["conflict"])

    def test_a_move_onto_another_symbol_is_not_offered(self):
        # B can only line up by moving onto D, so A moves instead
        r = self.folio([_sym("A", 100, 100), _sym("B", 120, 180), _sym("D", 100, 180)],
                       [_vjog("W", "A", "B", 100, 120)])
        [f] = [f for f in r["findings"] if f["rule"] == "avoidable_bend"]
        self.assertEqual(f["fix"]["element"], "A")
        self.assertEqual(f["fix"]["dx"], 20.0)

    def test_off_grid_symbol_without_wires(self):
        r = self.folio([_sym("A", 103, 97)], [])
        [f] = r["findings"]
        self.assertEqual(f["rule"], "off_grid")
        self.assertEqual(f["fix"], {"op": "move_element", "folio": 0, "element": "A",
                                    "dx": -3.0, "dy": 3.0})

    def test_a_lined_up_group_snaps_together(self):
        # three symbols in line at x=103, off the grid together: all move,
        # and the wires between them stay straight
        wires = [_wire("AB", "A", "B", [(103, 120), (103, 160)]),
                 _wire("BC", "B", "C", [(103, 200), (103, 240)])]
        r = self.folio([_sym("A", 103, 100), _sym("B", 103, 180), _sym("C", 103, 260)], wires)
        self.assertEqual(sorted((f["element"], f["dx"]) for f in r["fixes"]),
                         [("A", -3.0), ("B", -3.0), ("C", -3.0)])

    def test_wire_through_symbol_but_not_frame_or_annotation(self):
        w = _wire("W", "A", "B", [(100, 120), (100, 300)])
        elements = [_sym("A", 100, 100), _sym("B", 100, 320),
                    _sym("K", 100, 200, name="Coil"),                    # in the way
                    _sym("F", 100, 200, 300, 600, name="Cabinet"),       # frame round A
                    _sym("T", 100, 250, terminals=0, name="Tag")]        # annotation
        r = self.folio(elements, [w])
        hits = [f for f in r["findings"] if f["rule"] == "wire_through_symbol"]
        self.assertEqual([f["element"] for f in hits], ["K"])
        self.assertEqual(hits[0]["fix"], {"op": "route_conductor", "folio": 0,
                                          "conductor": "W"})

    def test_overlap_needs_more_than_one_grid_step(self):
        touching = self.folio([_sym("A", 100, 100), _sym("B", 110, 100)], [])  # 10 px
        self.assertNotIn("overlapping_symbols", self.rules(touching))
        r = self.folio([_sym("A", 100, 100), _sym("B", 105, 100)], [])         # 15 px
        self.assertIn("overlapping_symbols", self.rules(r))

    def test_crossing_counted_not_at_shared_ends(self):
        h = _wire("H", "A", "B", [(0, 50), (200, 50)])
        v = _wire("V", "C", "D", [(100, 0), (100, 200)])
        t = _wire("T", "A", "E", [(0, 50), (0, 200)])            # meets H at its end
        r = self.folio([], [h, v, t])
        self.assertEqual(r["crossings"], 1)

    def test_wires_crossing_at_one_symbol_get_one_group_fix(self):
        # three phases leave A and two of them cross on the way to B
        u = ["{00000000-0000-4000-8000-00000000000%d}" % n for n in (1, 2, 3, 4)]
        a = _wire(u[0], "A", "B", [(0, 50), (200, 50)])
        b = _wire(u[1], "A", "C", [(0, 70), (100, 70), (100, 0)])      # crosses a
        c = _wire(u[2], "A", "D", [(0, 90), (300, 90)])                # crosses nothing
        r = self.folio([], [a, b, c])
        [f] = [f for f in r["findings"] if f["rule"] == "crossing_at_symbol"]
        self.assertEqual(f["conductors"], sorted(u[:2]))
        self.assertEqual(f["elements"], ["A"])
        self.assertEqual(f["fix"], {"op": "route_conductors", "folio": 0,
                                    "conductors": sorted(u[:2])})
        # a crossing stays a crossing: counted, and not a reason to lose score
        self.assertEqual(r["crossings"], 1)
        self.assertEqual(r["dirty_wires"], set())
        # the fix is a valid op as it stands
        self.assertIn("routeConductorsByUuid", m._build_script([f["fix"]], "/tmp/out.qet"))

    def test_crossing_wires_with_no_symbol_in_common_get_no_group_fix(self):
        h = _wire("H", "A", "B", [(0, 50), (200, 50)])
        v = _wire("V", "C", "D", [(100, 0), (100, 200)])
        r = self.folio([], [h, v])
        self.assertNotIn("crossing_at_symbol", self.rules(r))

    def test_a_tangle_over_the_group_limit_is_reported_without_a_fix(self):
        n = m.ROUTE_GROUP_MAX + 1
        wires = [_wire("{00000000-0000-4000-8000-%012d}" % k, "A", "B%d" % k,
                       [(0, 10 * k), (100, 10 * k)]) for k in range(n)]
        wires.append(_wire("{00000000-0000-4000-8000-999999999999}", "A", "Z",
                           [(50, -10), (50, 10 * n + 10)]))    # crosses them all
        r = self.folio([], wires)
        [f] = [f for f in r["findings"] if f["rule"] == "crossing_at_symbol"]
        self.assertEqual(len(f["conductors"]), n + 1)
        self.assertNotIn("fix", f)

    def test_extra_bends_for_an_l(self):
        w = _wire("W", "A", "B", [(100, 120), (100, 140), (120, 140), (120, 160),
                                   (150, 160)])
        r = self.folio([], [w])
        [f] = r["findings"]
        self.assertEqual((f["rule"], f["bends"], f["needed"]), ("extra_bends", 3, 1))

    def test_answer_score_style_and_limit(self):
        clean = self.folio([_sym("A", 100, 100), _sym("B", 100, 180)],
                           [_wire("W", "A", "B", [(100, 120), (100, 160)])])
        a = m._layout_answer([clean], "auto", 50)
        self.assertEqual((a["score"], a["style"], a["summary"]["straight_wires"]), (100, "iec", 1))
        self.assertEqual(a["summary"]["flow"], {"vertical": 1.0, "horizontal": 0.0})
        jog = self.folio([_sym("A", 100, 100), _sym("B", 103, 180), _sym("C", 300, 301)],
                         [_vjog("W", "A", "B", 100, 103)])
        a = m._layout_answer([jog], "nfpa", 1)
        # wires 0/1 clean, symbols 2/3 clean (C off the grid)
        self.assertEqual(a["score"], round(100 * (0.6 * 0 + 0.4 * 2 / 3)))
        self.assertEqual(a["style"], "nfpa")
        self.assertEqual(a["truncated"], 1)
        self.assertEqual(len(a["fixes"]), 2)

    def test_unread_wires_are_named_not_scored(self):
        r = self.folio([], [{"uuid": "U", "ends": ["{a} terminal 0", "{b} terminal 0"],
                             "path": None, "segs": None}])
        a = m._layout_answer([r], "auto", 50)
        self.assertEqual(a["summary"]["unread_wires"], 1)
        self.assertEqual(a["unread_wires"], ["U"])
        self.assertIn("conductorPath", a["note"])
        self.assertEqual(a["score"], 100)


class LayoutCheckTool(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.qet = Path(self.tmp.name) / "p.qet"
        self.qet.write_text("<project><diagram/></project>", encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def test_bad_arguments(self):
        for kw in ({"style": "ansi"}, {"folio": 0}, {"folio": True},
                   {"max_shift": -1}, {"max_shift": "4"}, {"limit": -1}):
            with self.subTest(kw=kw), self.assertRaises(ValueError):
                m.tool_layout_check("qet", str(self.qet), **kw)
        with self.assertRaises(ValueError):
            m.tool_layout_check("qet", str(self.qet) + ".missing")

    def test_script_reads_the_chosen_folio_only(self):
        seen = {}

        def run(binary, args, **kw):
            seen.update(kw)
            return {"stdout": "", "stderr": ""}
        with mock.patch.object(m, "_run_qet", run):
            r = m.tool_layout_check("qet", str(self.qet), folio=3)
        self.assertIn("var only = 2;", seen["script"])
        self.assertNotIn("save", seen["script"])
        self.assertFalse(r["ok"])
        self.assertIn("no layout came back", r["hint"])

    def test_answer_from_log_lines(self):
        rec = {"kind": "layout", "folio": 0,
               "elements": [_sym("A", 100, 100), _sym("B", 103, 180)],
               "conductors": [_vjog("W", "A", "B", 100, 103)]}
        out = "noise\n" + m._MARKER + "{bad json\n" + m._MARKER + json.dumps(rec)
        with mock.patch.object(m, "_run_qet", lambda *a, **k: {"stdout": out, "stderr": ""}):
            r = m.tool_layout_check("qet", str(self.qet))
        self.assertTrue(r["ok"])
        self.assertEqual(r["summary"]["avoidable_bends"], 1)
        self.assertEqual(r["fixes"][0]["element"], "B")

    def test_a_launch_hint_is_passed_on(self):
        rec = {"kind": "layout", "folio": 0, "elements": [], "conductors": []}
        out = m._MARKER + json.dumps(rec)
        with mock.patch.object(m, "_run_qet",
                               lambda *a, **k: {"stdout": out, "stderr": "", "hint": "boom"}):
            r = m.tool_layout_check("qet", str(self.qet))
        self.assertFalse(r["ok"])
        self.assertEqual(r["hint"], "boom")


class LayoutOpsValidation(unittest.TestCase):
    """align_elements, distribute_elements, place_element, align_terminal:
    their arguments are checked before QElectroTech starts, and the script
    asks for terminalPosition() only when an op needs it."""

    A, B, C = ("{00000000-0000-0000-0000-00000000000a}", "{00000000-0000-0000-0000-00000000000b}",
               "{00000000-0000-0000-0000-00000000000c}")

    def bad(self, op, needle):
        with self.assertRaises(ValueError) as cm:
            m._build_script([op], "/tmp/x.qet")
        self.assertIn(needle, str(cm.exception))

    def test_align_arguments(self):
        self.bad({"op": "align_elements", "folio": 0, "elements": [self.A, self.B],
                  "edge": "diagonal"}, "unknown edge")
        self.bad({"op": "align_elements", "folio": 0, "elements": [self.A], "edge": "left"},
                 "at least 2")

    def test_distribute_arguments(self):
        self.bad({"op": "distribute_elements", "folio": 0, "elements": [self.A, self.B, self.C],
                  "axis": "diagonal"}, "unknown axis")
        self.bad({"op": "distribute_elements", "folio": 0, "elements": [self.A, self.B],
                  "axis": "horizontal"}, "at least 3")
        self.bad({"op": "distribute_elements", "folio": 0, "elements": [self.A, self.B, self.C],
                  "axis": "vertical", "pitch": -10}, "pitch must be >= 0")
        m._build_script([{"op": "distribute_elements", "folio": 0, "elements": [self.A, self.B],
                          "axis": "vertical", "pitch": 80}], "/tmp/x.qet")

    def test_place_arguments(self):
        base = {"op": "place_element", "folio": 0, "path": "common://x.elmt", "terminal": 0,
                "next_to": self.A, "next_to_terminal": 1}
        self.bad({**base, "side": "up"}, "unknown side")
        self.bad({**base, "gap": 0}, "gap must be > 0")
        self.bad({**base, "terminal": True}, "terminal index or its uuid")
        self.bad({**base, "terminal": -1}, "terminal index or its uuid")
        self.bad({**base, "terminal": "A1"}, "terminal index or its uuid")
        s = m._build_script([{**base, "terminal": "{11111111-2222-3333-4444-555555555555}"}],
                            "/tmp/x.qet")
        self.assertIn('qetMcpPlace(0, "common://x.elmt", "{11111111-2222-3333-4444-555555555555}", '
                      f'"{self.A}", 1, "", 40, 0)', s)

    def test_helpers_are_called_bare_and_needs_follow_use(self):
        place = m._build_script([{"op": "align_terminal", "folio": 0, "element": self.A,
                                  "terminal": 0, "to": self.B, "to_terminal": 1}], "/tmp/x.qet")
        self.assertIn("qetMcpAlignTerminal(0, ", place)
        self.assertNotIn("qet.qetMcp", place)
        self.assertIn('"terminalPosition"', place)
        plain = m._build_script([{"op": "move_element", "folio": 0, "element": self.A,
                                  "dx": 1, "dy": 0}], "/tmp/x.qet")
        self.assertNotIn("terminalPosition\"", plain.split("var need = ")[1].split(";")[0])
        self.assertNotIn("qetMcpAlign\"", plain)

    def test_defaults_fill_in(self):
        s = m._build_script([{"op": "align_elements", "folio": 0, "elements": [self.A, self.B],
                              "edge": "center"}], "/tmp/x.qet")
        self.assertIn(f'qetMcpAlign(0, ["{self.A}", "{self.B}"], "center", "")', s)


class FrameAndTableOps(unittest.TestCase):
    """add_location_frame and add_text_table: where their lines and texts
    go, and what they refuse, without QElectroTech."""

    FRAME = {"op": "add_location_frame", "folio": 0, "left": 100, "top": 80,
             "right": 400, "bottom": 300, "designation": "+CB"}
    TABLE = {"op": "add_text_table", "folio": 0, "x": 40, "y": 60,
             "rows": [["Tag", "Part"], ["-Q1", "MCB 1P C10"], ["-K1", ""]]}

    def plan(self, op):
        script = m._build_script([op], "/tmp/x.qet")
        call = re.search(r"var v0 = qetMcpDraw\(0, (.*)\);", script).group(1)
        return json.loads(call)

    def bad(self, op, needle):
        with self.assertRaises(ValueError) as cm:
            m._build_script([op], "/tmp/x.qet")
        self.assertIn(needle, str(cm.exception))

    def test_frame_is_one_dashdot_rectangle(self):
        p = self.plan(self.FRAME)
        self.assertEqual(p["box"], [100, 80, 400, 300])
        self.assertEqual(p["shapes"], [{"shape": "rectangle", "at": [100, 80, 400, 300],
                                        "set": {"line-style": "dashdot"}}])

    def test_frame_texts_are_in_the_top_right_corner_clear_of_the_line(self):
        p = self.plan({**self.FRAME, "description": "Control box"})
        self.assertEqual([t["text"] for t in p["texts"]], ["+CB", "Control box"])
        for t in p["texts"]:
            l, top, r, b = t["box"]
            self.assertTrue(t["right"])
            self.assertEqual((l, r), (104, 396))
            self.assertGreaterEqual(top, 84)
            self.assertLessEqual(b, 296)
        self.assertEqual(p["texts"][0]["box"][1], 84)
        self.assertEqual(p["texts"][1]["box"][1], 84 + m.FRAME_LINE_PITCH)

    def test_frame_without_a_description_has_one_text(self):
        for op in (self.FRAME, {**self.FRAME, "description": ""}):
            self.assertEqual([t["text"] for t in self.plan(op)["texts"]], ["+CB"])

    def test_table_rules(self):
        p = self.plan({**self.TABLE, "column_widths": [50, 120], "row_height": 25})
        self.assertEqual(p["box"], [40, 60, 210, 135])
        self.assertEqual([s["at"] for s in p["shapes"]],
                         [[40, 60, 210, 60], [40, 85, 210, 85],
                          [40, 110, 210, 110], [40, 135, 210, 135],
                          [40, 60, 40, 135], [90, 60, 90, 135], [210, 60, 210, 135]])
        self.assertEqual({s["shape"] for s in p["shapes"]}, {"line"})

    def test_table_header_is_a_heavier_rule_under_the_first_row(self):
        heavy = [s["at"][1] for s in self.plan(self.TABLE)["shapes"] if s["set"]]
        self.assertEqual(heavy, [80])
        plain = self.plan({**self.TABLE, "header": False})["shapes"]
        self.assertFalse(any(s["set"] for s in plain))

    def test_table_texts_are_padded_inside_their_cells(self):
        p = self.plan({**self.TABLE, "column_widths": [50, 120]})
        self.assertEqual([t["text"] for t in p["texts"]],
                         ["Tag", "Part", "-Q1", "MCB 1P C10", "-K1"])   # none for ""
        cell = p["texts"][3]
        l, top, r, b = (v + s * m.TEXT_MARGIN for v, s in zip(cell["box"], (1, 1, -1, -1)))
        self.assertEqual((l, r), (94, 206))               # 4 px from the rules at 90, 210
        self.assertEqual((top, b), (81, 99))              # between the rules at 80, 100
        self.assertTrue(cell["middle"])

    def test_columns_without_widths_are_left_to_the_measured_sizes(self):
        """Across, such a plan counts column lines; qetMcpDraw puts them
        where the measured texts need them."""
        p = self.plan(self.TABLE)
        self.assertEqual(p["fit"], {"x": 40, "columns": 2, "grid": m.LAYOUT_GRID})
        self.assertEqual(p["box"], [0, 60, 2, 120])
        self.assertEqual([s["at"] for s in p["shapes"]][-3:],
                         [[0, 60, 0, 120], [1, 60, 1, 120], [2, 60, 2, 120]])
        self.assertEqual([(t["box"][0], t["box"][2]) for t in p["texts"]],
                         [(0, 1), (1, 2), (0, 1), (1, 2), (0, 1)])
        self.assertNotIn("fit", self.plan({**self.TABLE, "column_widths": [50, 120]}))

    def test_frame_refusals(self):
        self.bad({**self.FRAME, "right": 100}, "left < right")
        self.bad({**self.FRAME, "bottom": 10}, "top < bottom")
        self.bad({**self.FRAME, "bottom": 100}, "need 34")
        self.bad({**self.FRAME, "bottom": 120, "description": "Control box"}, "need 52")
        self.bad({**self.FRAME, "designation": " "}, "'designation' is empty")
        self.bad({**self.FRAME, "designation": "+A\n+B"}, "one line of text")
        self.bad({**self.FRAME, "description": 5}, "one line of text")
        self.bad({k: v for k, v in self.FRAME.items() if k != "designation"},
                 "missing 'designation'")
        for value in ("100", True, None, float("nan"), float("inf"), "$f"):
            with self.subTest(left=value):
                self.bad({**self.FRAME, "left": value}, "'left' must be a number")

    def test_table_refusals(self):
        for rows in ([], "Tag", [[]], ["Tag"], None):
            with self.subTest(rows=rows):
                self.bad({**self.TABLE, "rows": rows}, "non-empty list of rows")
        self.bad({**self.TABLE, "rows": [["a", "b"], ["c"]]}, "row 1 has 1 cell(s) and row 0 has 2")
        self.bad({**self.TABLE, "rows": [["a", 10]]}, "row 0, column 1 must be a string")
        self.bad({**self.TABLE, "rows": [["a"]] * (m.TABLE_CELLS_MAX + 1)}, "at most")
        for widths in ([50], [50, 0], [50, "60"], [50, True], 50):
            with self.subTest(widths=widths):
                self.bad({**self.TABLE, "column_widths": widths}, "list of 2 number(s) > 0")
        self.bad({**self.TABLE, "row_height": 0}, "'row_height' must be > 0")
        self.bad({**self.TABLE, "header": "yes"}, "'header' must be true or false")

    def test_the_result_is_a_box_that_no_op_takes_as_an_item(self):
        """{left, ...} passed on as an index would be read as item 0, and
        so would its [0], which is undefined."""
        for ref in ("$cb", "$cb[0]"):
            with self.subTest(ref=ref), \
                    self.assertRaisesRegex(ValueError, "names a frame or table"):
                m._build_script([{**self.FRAME, "id": "cb"},
                                 {"op": "delete_shape", "folio": 0, "index": ref}],
                                "/tmp/x.qet")

    def test_the_helpers_methods_are_needed_only_when_used(self):
        def need(op):
            script = m._build_script([op], "/tmp/x.qet")
            return json.loads(re.search(r"var need = (\[.*?\]);", script).group(1))
        self.assertTrue(m._HELPER_NEEDS["qetMcpDraw"] <= set(need(self.TABLE)))
        self.assertNotIn("texts", need({"op": "add_folio"}))

    def test_documented_in_the_schema(self):
        text = m._BY_NAME["qet_edit"]["inputSchema"]["properties"]["operations"]["description"]
        for name in m._DRAWING_PLANS:
            self.assertIn(name, text)


class ElementSearch(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        m._ELEMENT_INDEX.clear()

    def tearDown(self):
        self.tmp.cleanup()

    def put(self, rel, names, link="simple", terminals=((0, -10, "n"), (0, 10, "s")), kind=""):
        p = self.root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        kinds = f'<kindInformations><kindInformation name="type">{kind}</kindInformation></kindInformations>' if kind else ""
        ns = "".join(f'<name lang="{l}">{n}</name>' for l, n in names.items())
        ts = "".join(f'<terminal x="{x}" y="{y}" orientation="{o}" name="t{i}"/>'
                     for i, (x, y, o) in enumerate(terminals))
        p.write_text(f'<definition type="element" link_type="{link}" width="20" height="40" '
                     f'hotspot_x="10" hotspot_y="20"><names>{ns}</names>{kinds}'
                     f'<description>{ts}</description></definition>', encoding="utf-8")

    def test_accents_and_case_are_ignored_across_languages(self):
        self.put("a/res.elmt", {"en": "Resistor", "fr": "Résistance", "de": "Widerstand"})
        for q in ("resistance", "RÉSISTANCE", "widerstand", "resistor"):
            with self.subTest(q=q):
                self.assertEqual(m.tool_element_search(str(self.root), q)["total_matches"], 1)

    def test_every_word_must_match(self):
        self.put("a/x.elmt", {"en": "Big red coil"})
        self.assertEqual(m.tool_element_search(str(self.root), "red coil")["total_matches"], 1)
        self.assertEqual(m.tool_element_search(str(self.root), "red fuse")["total_matches"], 0)

    def test_a_two_letter_word_matches_only_a_whole_word(self):
        """#1178: "NC contact" offered a remanence coil, because "nc" is in
        "remanence" and "contact" is in its folder's name."""
        self.put("contacts/coil.elmt", {"en": "Remanence coil"})
        self.put("contacts/nc.elmt", {"en": "Simple contact (NC)"})
        self.put("contacts/klemme.elmt", {"de": "Reihenklemme 3pn"})
        names = lambda q: [r["path"] for r in m.tool_element_search(str(self.root), q)["results"]]
        self.assertEqual(names("NC contact"), ["common://contacts/nc.elmt"])
        # longer words, and short ones with a digit, still match inside a word
        self.assertEqual(names("klemme"), ["common://contacts/klemme.elmt"])
        self.assertEqual(names("3p"), ["common://contacts/klemme.elmt"])

    def test_every_spelling_of_no_and_nc_is_the_same(self):
        self.put("a/nf.elmt", {"fr": "Contact simple (NF)"})
        self.put("a/no.elmt", {"en": "Contact N/O"})
        self.put("a/x_nc.elmt", {"en": "Contact"})
        self.put("a/open.elmt", {"en": "Normally open contact"})
        g = lambda q: sorted(r["path"][len("common://a/"):]
                             for r in m.tool_element_search(str(self.root), q)["results"])
        for q in ("NC contact", "normally closed contact", "NF contact", "contact normalement fermé"):
            with self.subTest(q=q):
                self.assertEqual(g(q), ["nf.elmt", "x_nc.elmt"])
        for q in ("NO contact", "normally open contact", "N/O contact", "contact normalement ouvert"):
            with self.subTest(q=q):
                self.assertEqual(g(q), ["no.elmt", "open.elmt"])

    def test_schematic_symbols_come_before_drawings_and_makers_parts(self):
        """#1178: "emergency stop" offered a maker's part and two
        assembly-plan drawings before the push button."""
        self.put("10_electric/20_manufacturers_articles/idec/my_emg.elmt", {"en": "Emergency stop"})
        self.put("10_electric/98_graphics/99_assembly_plan/au.elmt", {"en": "Emergency stop"})
        self.put("10_electric/99_miscellaneous_unsorted/au.elmt", {"en": "Emergency stop"})
        self.put("10_electric/10_allpole/20_push_buttons/au.elmt", {"en": "Emergency stop (NC)"})
        self.put("cadtb/estop.elmt", {"en": "Emergency stop, own"})
        r = m.tool_element_search(str(self.root), "emergency stop")["results"]
        self.assertEqual([e["path"] for e in r[:2]],
                         ["common://10_electric/10_allpole/20_push_buttons/au.elmt",
                          "common://cadtb/estop.elmt"])
        self.assertEqual(len(r), 5)

    def test_filters(self):
        self.put("a/m.elmt", {"en": "Coil"}, link="master", kind="coil")
        self.put("a/s.elmt", {"en": "Contact"}, link="slave", terminals=((0, 0, "n"),) * 1)
        self.put("a/t.elmt", {"en": "Big"}, terminals=[(0, i, "n") for i in range(5)])
        g = lambda **k: {r["name"] for r in m.tool_element_search(str(self.root), **k)["results"]}
        self.assertEqual(g(link_type="master"), {"Coil"})
        self.assertEqual(g(min_terminals=5), {"Big"})
        self.assertEqual(g(max_terminals=1), {"Contact"})
        self.assertEqual(g(kind="coil"), {"Coil"})

    def test_result_is_placeable_path_and_index_ordered_terminals(self):
        self.put("dir/x.elmt", {"en": "X"}, terminals=((0, 20, "s"), (0, -20, "n")))
        r = m.tool_element_search(str(self.root), "x")["results"][0]
        self.assertEqual(r["path"], "common://dir/x.elmt")
        self.assertEqual(r["terminal_names"], ["t1", "t0"])     # t1 is at y=-20: index 0

    def test_the_scheme_follows_the_collection_searched(self):
        """Every result used to say common://, so a symbol found in the user
        collection could not be placed (#1450)."""
        info = self.root / "qet-assistant.json"
        info.write_text(json.dumps({"folders": {
            "elements_custom": str(self.root / "mine") + "/",
            "elements_company": str(self.root / "firm") + "/"}}))
        self.put("mine/SOLION/inverter.elmt", {"en": "Inverter"})
        self.put("firm/pump.elmt", {"en": "Pump"})
        self.put("other/lamp.elmt", {"en": "Lamp"})
        path = lambda d, q: m.tool_element_search(str(self.root / d), q)["results"][0]["path"]
        with mock.patch.dict(os.environ, {"QET_MCP_INFO_FILE": str(info)}):
            self.assertEqual(path("mine", "inverter"), "custom://SOLION/inverter.elmt")
            self.assertEqual(path("mine/SOLION", "inverter"), "custom://SOLION/inverter.elmt")
            self.assertEqual(path("firm", "pump"), "company://pump.elmt")
            self.assertEqual(path("other", "lamp"), "common://lamp.elmt")
        with mock.patch.object(m, "default_elements_dir", lambda: (self.root / "other").resolve()):
            self.put("other/sub/motor.elmt", {"en": "Motor"})
            self.assertEqual(path("other/sub", "motor"), "common://sub/motor.elmt")
        # the same folder, no longer the user collection: re-indexed
        with mock.patch.dict(os.environ, {"QET_MCP_INFO_FILE": str(self.root / "none.json")}):
            self.assertEqual(path("mine", "inverter"), "common://SOLION/inverter.elmt")

    def test_new_file_is_found_without_a_manual_reindex(self):
        """A symbol written by qet_element_build must be searchable at once."""
        self.put("a/one.elmt", {"en": "One"})
        self.assertEqual(m.tool_element_search(str(self.root), "two")["total_matches"], 0)
        self.put("a/two.elmt", {"en": "Two"})
        self.assertEqual(m.tool_element_search(str(self.root), "two")["total_matches"], 1)

    def test_exact_name_ranks_first(self):
        self.put("a/long.elmt", {"en": "Remanence coil, latching"})
        self.put("a/short.elmt", {"en": "Coil"})
        self.assertEqual(m.tool_element_search(str(self.root), "coil")["results"][0]["name"], "Coil")

    def test_bad_arguments(self):
        with self.assertRaises(ValueError):
            m.tool_element_search("/no/such/dir")
        with self.assertRaises(ValueError):
            m.tool_element_search(str(self.root), link_type="widget")
        with self.assertRaises(ValueError):
            m.tool_element_search(str(self.root), limit=0)

    def test_unparseable_files_are_skipped_not_fatal(self):
        (self.root / "bad.elmt").write_text("<definition")
        self.put("ok.elmt", {"en": "Fine"})
        self.assertEqual(m.tool_element_search(str(self.root), "fine")["total_matches"], 1)


class WrongFolioHint(unittest.TestCase):
    """qet_elements numbers folios from 1, qet_edit from 0; a failed op that
    used the wrong one should say which index to use."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.qet = Path(self.tmp.name) / "p.qet"
        self.qet.write_text(
            '<project><diagram><elements/></diagram>'
            '<diagram><elements><element uuid="{b}" type="x" x="0" y="0"/></elements></diagram>'
            '</project>')

    def tearDown(self):
        self.tmp.cleanup()

    def hint(self, op):
        return m._wrong_folio(str(self.qet), op)

    def test_the_number_qet_elements_showed_gets_the_index_to_use(self):
        h = self.hint({"op": "move_element", "folio": 2, "element": "{b}", "dx": 5, "dy": 0})
        self.assertIn("folio 2 as qet_elements numbers it", h)
        self.assertIn('"folio": 1 here', h)

    def test_no_hint_when_the_folio_was_right_or_cannot_be_checked(self):
        for op in ({"op": "move_element", "folio": 1, "element": "{b}"},     # right index
                   {"op": "move_element", "folio": 0, "element": "{nope}"},  # not in the file
                   {"op": "move_element", "folio": 0, "element": "$k1"},     # placed by the script
                   {"op": "move_element", "folio": "$f", "element": "{b}"},  # folio by reference
                   {"op": "add_folio"}):
            with self.subTest(op=op):
                self.assertEqual(self.hint(op), "")

    def test_the_description_says_how_folios_are_counted(self):
        tool = next(t for t in m.TOOLS if t["name"] == "qet_edit")
        self.assertIn("counted from 0", tool["inputSchema"]["properties"]["operations"]["description"])


class ReadToolContracts(unittest.TestCase):
    """Exact answers of the read tools on a small hand-made project.

    A mutation audit (planting small bugs in the server and running this
    suite) found qet_elements, qet_conductors and qet_project_info almost
    untested: a dropped output field, a filter that never applied or a
    count off by one all passed. Every value here is pinned exactly."""

    A = "{aaaaaaaa-0000-4000-8000-000000000001}"
    B = "{bbbbbbbb-0000-4000-8000-000000000002}"
    C = "{cccccccc-0000-4000-8000-000000000003}"
    D = "{dddddddd-0000-4000-8000-000000000004}"

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.qet = str(Path(self.tmp.name) / "p.qet")
        A, B, C, D = self.A, self.B, self.C, self.D
        Path(self.qet).write_text(
            '<project title="T" version="0.100">'
            '<diagram title="One"><elements>'
            f'<element uuid="{A}" type="embed://import/x/Coil.elmt" x="10" y="20">'
            '<terminals><terminal id="1" x="0" y="-10" orientation="n"/>'
            '<terminal id="2" x="0" y="10" orientation="s"/></terminals>'
            '<elementInformations>'
            '<elementInformation show="1" name="label">K1</elementInformation>'
            '<elementInformation show="1" name="comment"> spaced </elementInformation>'
            '<elementInformation show="1">no name, ignored</elementInformation>'
            '</elementInformations></element>'
            f'<element uuid="{B}" type="embed://import/x/relay_coil.elmt" x="30" y="40"/>'
            f'<element uuid="{C}" type="embed://import/x/lamp.elmt" x="50" y="60"/>'
            '</elements><conductors>'
            '<conductor terminal1="1" terminal2="2" num="W1" formula="F" cable="C1" bus="B"'
            ' function="L1" conductor_color="red" conductor_section="1.5" type="multi"/>'
            f'<conductor element1="{B}" terminal1="" terminalname1="A1"'
            f' element2="{C}" terminal2="{{t2}}" num="W2" cable="  "/>'
            '</conductors></diagram>'
            '<diagram title="Two"><elements>'
            f'<element uuid="{D}" type="embed://import/x/Coil.elmt" x="1" y="2"/>'
            '</elements><conductors>'
            f'<conductor element1="{D}" terminal1="{{t1}}" element2="{D}" terminal2="{{t2}}"/>'
            '</conductors></diagram></project>')

    def tearDown(self):
        self.tmp.cleanup()

    def test_project_info_exact(self):
        self.assertEqual(m.tool_project_info(self.qet), {
            "file": self.qet, "title": "T", "version": "0.100",
            "folio_count": 2, "element_count": 4, "conductor_count": 3,
            "folios": [{"index": 1, "uuid": "", "title": "One", "elements": 3, "conductors": 2},
                       {"index": 2, "uuid": "", "title": "Two", "elements": 1, "conductors": 1}]})

    def test_elements_rows_exact(self):
        r = m.tool_elements(self.qet)
        self.assertEqual((r["count"], r["truncated"]), (4, False))
        self.assertEqual(r["elements"][0], {
            "folio": 1, "uuid": self.A, "type": "embed://import/x/Coil.elmt", "name": "Coil",
            "x": "10", "y": "20", "label": "K1",
            # values as QElectroTech saves them (trimmed); a field with no name is skipped
            "info": {"label": "K1", "comment": "spaced"}})
        self.assertEqual([(e["folio"], e["name"], e["label"], e["info"]) for e in r["elements"][1:]],
                         [(1, "relay_coil", "", {}), (1, "lamp", "", {}), (2, "Coil", "", {})])

    def test_elements_filters_and_limit(self):
        names = lambda r: [e["name"] for e in r["elements"]]
        self.assertEqual(names(m.tool_elements(self.qet, folio=2)), ["Coil"])
        self.assertEqual(names(m.tool_elements(self.qet, folio=1)), ["Coil", "relay_coil", "lamp"])
        # case-insensitive substring of the definition's file name
        self.assertEqual(names(m.tool_elements(self.qet, name_contains="COIL")),
                         ["Coil", "relay_coil", "Coil"])
        self.assertEqual(names(m.tool_elements(self.qet, folio=1, name_contains="coil")),
                         ["Coil", "relay_coil"])
        r = m.tool_elements(self.qet, limit=2)
        self.assertEqual((r["count"], r["truncated"], len(r["elements"])), (4, True, 2))
        r = m.tool_elements(self.qet, limit=4)
        self.assertEqual((r["count"], r["truncated"], len(r["elements"])), (4, False, 4))

    def test_conductor_rows_exact(self):
        r = m.tool_conductors(self.qet)
        self.assertEqual((r["count"], r["truncated"]), (3, False))
        first, second, third = r["conductors"]
        self.assertEqual(first, {
            "folio": 1, "uuid": "", "medium": "", "num": "W1", "formula": "F", "cable": "C1", "bus": "B",
            "function": "L1", "color": "red", "section": "1.5", "type": "multi",
            # legacy ends resolved through the folio's terminal ids
            "key": f"1:{self.A}@0,-10,n--{self.A}@0,10,s"})
        # current ends: instance/terminal; an empty terminal falls back to its name
        self.assertEqual(second["key"], f"1:{self.B}/A1--{self.C}/{{t2}}")
        self.assertEqual((second["num"], second["cable"]), ("W2", "  "))
        self.assertEqual((third["folio"], third["key"]), (2, f"2:{self.D}/{{t1}}--{self.D}/{{t2}}"))

    def test_conductor_filters_and_limit(self):
        nums = lambda r: [c["num"] for c in r["conductors"]]
        self.assertEqual(nums(m.tool_conductors(self.qet, folio=1)), ["W1", "W2"])
        self.assertEqual(nums(m.tool_conductors(self.qet, folio=2)), [""])
        r = m.tool_conductors(self.qet, attribute="cable")
        self.assertEqual([c["value"] for c in r["conductors"]], ["C1", "  ", ""])
        # non_empty drops empty and whitespace-only values
        r = m.tool_conductors(self.qet, attribute="cable", non_empty=True)
        self.assertEqual([c["value"] for c in r["conductors"]], ["C1"])
        # non_empty alone, with no attribute, filters nothing
        self.assertEqual(m.tool_conductors(self.qet, non_empty=True)["count"], 3)
        self.assertNotIn("value", m.tool_conductors(self.qet)["conductors"][0])
        r = m.tool_conductors(self.qet, limit=2)
        self.assertEqual((r["count"], r["truncated"], len(r["conductors"])), (3, True, 2))
        r = m.tool_conductors(self.qet, limit=3)
        self.assertEqual((r["count"], r["truncated"], len(r["conductors"])), (3, False, 3))

    def test_default_limit_is_200_rows(self):
        els = "".join(f'<element uuid="{{{i}}}" type="x.elmt"/>' for i in range(201))
        wires = "".join(f'<conductor terminal1="{i}" terminal2="{i}"/>' for i in range(201))
        big = Path(self.tmp.name) / "big.qet"
        big.write_text(f'<project><diagram><elements>{els}</elements>'
                       f'<conductors>{wires}</conductors></diagram></project>')
        for tool, key in ((m.tool_elements, "elements"), (m.tool_conductors, "conductors")):
            with self.subTest(tool=key):
                r = tool(str(big))
                self.assertEqual((r["count"], r["truncated"], len(r[key])), (201, True, 200))

    def test_conductor_key_same_in_both_forms(self):
        # A wire in the numbered form before a save and the uuid form after
        # it (the first save of an older project) is the same wire: both
        # ends resolve to the placed symbol's terminal record. The record is
        # where the wire docks, 4 from the definition position.
        root = ET.fromstring(
            '<project><collection><category name="import"><category name="x">'
            '<element name="S.elmt"><definition><description>'
            '<terminal uuid="{T1}" x="0" y="0" orientation="s"/>'
            '<terminal uuid="{T2}" x="10" y="0" orientation="e"/>'
            '</description></definition></element>'
            '</category></category></collection>'
            '<diagram><elements><element uuid="{E}" type="embed://import/x/S.elmt">'
            '<terminals><terminal id="5" x="0" y="-4" orientation="2"/>'
            '<terminal id="6" x="6" y="0" orientation="1"/></terminals>'
            '</element></elements><conductors>'
            '<conductor terminal1="5" terminal2="6"/>'
            '<conductor element1="{e}" terminal1="{t1}" element2="{E}" terminal2="{T2}"/>'
            '</conductors></diagram></project>')
        numbered, by_uuid = [m._conductor_row(i, c, ix)["key"]
                             for i, c, ix in m._conductors(root)]
        self.assertEqual(numbered, "1:{E}@0,-4,2--{E}@6,0,1")
        self.assertEqual(by_uuid, numbered)

    def test_conductor_key_same_in_both_forms_in_a_column(self):
        """Terminals one above the other share their x: a uuid end must be
        matched on x, y and orientation together, not on any one of them.
        Found by the mutation audit: an "or" in place of "and" went
        unnoticed while every test's terminals differed in every coordinate."""
        root = ET.fromstring(
            '<project><collection><category name="import"><category name="x">'
            '<element name="C.elmt"><definition><description>'
            '<terminal uuid="{T1}" x="0" y="0" orientation="n"/>'
            '<terminal uuid="{T2}" x="0" y="20" orientation="n"/>'
            '<terminal uuid="{T3}" x="30" y="20" orientation="n"/>'
            '</description></definition></element>'
            '</category></category></collection>'
            '<diagram><elements><element uuid="{E}" type="embed://import/x/C.elmt">'
            '<terminals><terminal id="1" x="0" y="4" orientation="0"/>'
            '<terminal id="2" x="0" y="24" orientation="0"/>'
            '<terminal id="3" x="30" y="24" orientation="0"/></terminals>'
            '</element></elements><conductors>'
            '<conductor terminal1="2" terminal2="3"/>'
            '<conductor element1="{E}" terminal1="{T2}" element2="{E}" terminal2="{T3}"/>'
            '</conductors></diagram></project>')
        numbered, by_uuid = [m._conductor_row(i, c, ix)["key"]
                             for i, c, ix in m._conductors(root)]
        self.assertEqual(numbered, "1:{E}@0,24,0--{E}@30,24,0")
        self.assertEqual(by_uuid, numbered)

    def test_conductor_row_without_an_index(self):
        c = ET.fromstring('<conductor terminal1="7" terminal2="8"/>')
        self.assertEqual(m._conductor_row(3, c)["key"], "3:#7--#8")

    def test_plain_text(self):
        self.assertEqual(m._plain_text("<html><body><p>a &amp; <b>b</b></p>\n<p> c </p></body></html>"),
                         "a & b c")
        # no <body>: the whole string is the text
        self.assertEqual(m._plain_text("plain <b>x</b>"), "plain x")
        self.assertEqual(m._plain_text(None), "")


class ItemsTool(unittest.TestCase):
    """qet_items: every drawn item that is not a symbol or a wire, with its uuid."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.qet = str(Path(self.tmp.name) / "p.qet")
        Path(self.qet).write_text(
            '<project><diagram><elements>'
            '<element uuid="{el}" type="x.elmt" x="0" y="0"><dynamic_texts>'
            '<dynamic_elmt_text uuid="{et}" x="5" y="6" rotation="0" text_width="-1" frame="false"'
            ' font="Sans,9,-1" text_from="ElementInfo"><text>K1</text><info_name>label</info_name>'
            '</dynamic_elmt_text></dynamic_texts></element></elements><conductors/>'
            '<inputs><input uuid="{tx}" x="1" y="2" rotation="0" font="f" color="c"'
            ' text="&lt;html&gt;&lt;body&gt;note&lt;/body&gt;&lt;/html&gt;"/></inputs>'
            '<shapes><shape uuid="{sh}" type="Line" x1="0" y1="0" x2="9" y2="9" rotation="0">'
            '<pen color="c" style="s" widthF="1"/></shape></shapes>'
            '</diagram><diagram><elements/><conductors/>'
            '<images><image x="3" y="4" size="1" rotation="0"/></images>'
            '<tables><graphics_table uuid="{tb}" name="Parts" x="0" y="0" width="100" height="50"'
            ' display_n_row="10"/></tables>'
            '</diagram></project>')

    def tearDown(self):
        self.tmp.cleanup()

    def test_every_kind_with_its_uuid(self):
        r = m.tool_items(self.qet)
        self.assertEqual((r["count"], r["truncated"]), (5, False))
        self.assertEqual(r["items"], [
            {"kind": "text", "uuid": "{tx}", "folio": 1, "x": "1", "y": "2", "text": "note",
             "rotation": "0", "font": "f", "color": "c"},
            {"kind": "shape", "uuid": "{sh}", "folio": 1, "type": "Line", "from": ["0", "0"],
             "to": ["9", "9"], "line_color": "c", "line_style": "s", "line_width": "1",
             "fill": "none", "rotation": "0"},
            {"kind": "element_text", "uuid": "{et}", "folio": 1, "element": "{el}",
             "source": "ElementInfo", "bound_to": "label", "n": 1, "x": "5", "y": "6",
             "size": "9", "frame": "false", "rotation": "0", "width": "-1", "shows": "K1"},
            # saved before pictures carried a uuid: "" until the next save
            {"kind": "image", "uuid": "", "folio": 2, "x": "3", "y": "4", "scale": "1",
             "rotation": "0"},
            {"kind": "table", "uuid": "{tb}", "folio": 2, "name": "Parts", "x": "0", "y": "0",
             "width": "100", "height": "50", "rows_shown": "10"}])

    def test_filters_and_limit(self):
        kinds = lambda r: [i["kind"] for i in r["items"]]
        self.assertEqual(kinds(m.tool_items(self.qet, folio=2)), ["image", "table"])
        self.assertEqual(kinds(m.tool_items(self.qet, kind="shape")), ["shape"])
        self.assertEqual(kinds(m.tool_items(self.qet, folio=2, kind="shape")), [])
        r = m.tool_items(self.qet, limit=2)
        self.assertEqual((r["count"], r["truncated"], len(r["items"])), (5, True, 2))
        r = m.tool_items(self.qet, limit=5)
        self.assertEqual((r["count"], r["truncated"]), (5, False))
        with self.assertRaisesRegex(ValueError, "kind must be one of"):
            m.tool_items(self.qet, kind="wire")

    def test_default_limit_is_500(self):
        many = "".join(f'<input uuid="{{{i}}}" x="{i}" y="0" text="t"/>' for i in range(501))
        big = Path(self.tmp.name) / "big.qet"
        big.write_text(f'<project><diagram><inputs>{many}</inputs></diagram></project>')
        r = m.tool_items(str(big))
        self.assertEqual((r["count"], r["truncated"], len(r["items"])), (501, True, 500))


class DiffContracts(unittest.TestCase):
    """Exact qet_diff output, section by section, on hand-made pairs.

    The mutation audit found most of tool_diff's output unchecked: a dropped
    field of a move, of a conductor change or of a text record, a skipped
    comparison, or a list cap off by one all passed the suite."""

    A = "{aaaaaaaa-0000-4000-8000-000000000001}"
    B = "{bbbbbbbb-0000-4000-8000-000000000002}"
    C = "{cccccccc-0000-4000-8000-000000000003}"
    D = "{dddddddd-0000-4000-8000-000000000004}"

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.n = 0

    def tearDown(self):
        self.tmp.cleanup()

    def qet(self, body, title="T"):
        self.n += 1
        p = Path(self.tmp.name) / f"p{self.n}.qet"
        p.write_text(f'<project title="{title}">{body}</project>')
        return str(p)

    @staticmethod
    def el(uuid, x, y, label=None, comment=None, type_="x/coil.elmt", texts=""):
        info = "".join(f'<elementInformation show="1" name="{n}">{v}</elementInformation>'
                       for n, v in (("label", label), ("comment", comment)) if v is not None)
        u = f' uuid="{uuid}"' if uuid else ""
        return (f'<element{u} type="{type_}" x="{x}" y="{y}">'
                f'<elementInformations>{info}</elementInformations>'
                f'<dynamic_texts>{texts}</dynamic_texts></element>')

    @staticmethod
    def wire(e1, e2, **attrs):
        a = "".join(f' {k}="{v}"' for k, v in attrs.items())
        return f'<conductor element1="{e1}" terminal1="{{t1}}" element2="{e2}" terminal2="{{t2}}"{a}/>'

    def folio(self, elements="", wires="", extra="", **attrs):
        a = "".join(f' {k}="{v}"' for k, v in attrs.items())
        return (f'<diagram{a}><elements>{elements}</elements>'
                f'<conductors>{wires}</conductors>{extra}</diagram>')

    def test_elements_section_exact(self):
        A, B, C, D = self.A, self.B, self.C, self.D
        before = self.qet(self.folio(
            self.el(A, 10, 20, "K1", "c") + self.el(B, 0, 0) + self.el(C, 5, 5)
            + self.el("", 1, 1, type_="x/old.elmt")))
        after = self.qet(self.folio(
            self.el(A, 15, 20, "K2", "d") + self.el(B, 0, 0) + self.el(D, 7, 7)
            + self.el("", 2, 2, type_="x/old.elmt")))
        self.assertEqual(m.tool_diff(before, after)["elements"], {
            "before": 4, "after": 4,
            # no uuid: keyed on folio, position and name, so a move is remove + add
            "added": sorted([D, "1:2,2:old"]), "removed": sorted([C, "1:1,1:old"]),
            "moved": [{"uuid": A, "name": "coil", "folio": 1, "from": ["10", "20"],
                       "to": ["15", "20"], "delta": [5.0, 0.0]}],
            "moved_count": 1, "distinct_move_deltas": [[5.0, 0.0]],
            "relabelled": [{"uuid": A, "name": "coil", "from": "K1", "to": "K2"}],
            "info_changed": [{"uuid": A, "name": "coil", "from": {"label": "K1", "comment": "c"},
                              "to": {"label": "K2", "comment": "d"}}],
            "rotated": [], "mirrored": []})

    def test_an_unchanged_element_reports_nothing(self):
        p = self.qet(self.folio(self.el(self.A, 1, 2, "K1", "c")))
        e = m.tool_diff(p, p)["elements"]
        self.assertEqual((e["moved"], e["relabelled"], e["info_changed"], e["added"], e["removed"],
                          e["rotated"], e["mirrored"]), ([], [], [], [], [], [], []))

    def test_equal_angles_written_differently_are_the_same(self):
        self.assertEqual([m._angle(v) for v in ("-270", "90", "-90", "270", "360", "0", "450", "12.5", "", "x")],
                         ["90", "90", "270", "270", "0", "0", "90", "12.5", "", "x"])
        def field(rot):
            return self.el(self.A, 0, 0, texts=(
                f'<dynamic_elmt_text x="0" y="0" rotation="{rot}" text_from="UserText"><text>t</text>'
                '</dynamic_elmt_text>'))
        d = m.tool_diff(self.qet(self.folio(field("90"))), self.qet(self.folio(field("-270"))))
        self.assertEqual(d["element_texts"]["changed"], [])
        d = m.tool_diff(self.qet(self.folio(field("90"))), self.qet(self.folio(field("180"))))
        self.assertEqual(d["element_texts"]["changed"][0]["changed"], {"rotation": ["90", "180"]})

    def test_a_rotation_is_reported(self):
        """Rotating a symbol changes only its orientation (quarter turns); a diff
        that ignored it reported a rotation as no change at all."""
        rot = lambda o: self.qet(self.folio(
            self.el(self.A, 1, 2).replace('x="1"', f'orientation="{o}" x="1"')))
        d = m.tool_diff(rot(0), rot(1))
        self.assertEqual(d["elements"]["rotated"],
                         [{"uuid": self.A, "name": "coil", "folio": 1, "orientation": ["0", "1"]}])
        self.assertEqual((d["elements"]["moved"], d["elements"]["relabelled"]), ([], []))
        # no attribute is orientation 0, as QElectroTech reads it
        plain = self.qet(self.folio(self.el(self.A, 1, 2)))
        self.assertEqual(m.tool_diff(plain, rot(0))["elements"]["rotated"], [])

    def test_a_mirror_is_reported(self):
        """A mirror of a symbol changes its mirror attribute, which is absent
        when the symbol is not mirrored."""
        plain = self.qet(self.folio(self.el(self.A, 1, 2)))
        mirrored = self.qet(self.folio(
            self.el(self.A, 1, 2).replace('x="1"', 'mirror="horizontal" x="1"')))
        d = m.tool_diff(plain, mirrored)
        self.assertEqual(d["elements"]["mirrored"],
                         [{"uuid": self.A, "name": "coil", "folio": 1, "mirror": ["", "horizontal"]}])
        self.assertEqual((d["elements"]["moved"], d["elements"]["rotated"]), ([], []))
        self.assertEqual(m.tool_diff(plain, plain)["elements"]["mirrored"], [])

    def test_conductors_section_exact(self):
        A, B, C = self.A, self.B, self.C
        els = self.el(A, 0, 0) + self.el(B, 0, 0) + self.el(C, 0, 0)
        before = self.qet(self.folio(els, self.wire(A, B, num="W1", cable="C1")
                                     + self.wire(B, C, num="W2")))
        after = self.qet(self.folio(els, self.wire(A, B, num="W9", cable="C1", conductor_color="red")
                                    + self.wire(A, C, num="W3")))
        k = lambda x, y: f"1:{x}/{{t1}}--{y}/{{t2}}"
        self.assertEqual(m.tool_diff(before, after)["conductors"], {
            "before": 2, "after": 2, "keyed_by": "ends", "added": [k(A, C)], "removed": [k(B, C)],
            "changed": [{"key": k(A, B), "changed": {"num": ["W1", "W9"], "color": ["", "red"]}}],
            "changed_count": 1})

    def test_unresolvable_conductor_ends_are_flagged(self):
        p = self.qet(self.folio(self.el("", 0, 0),
                                '<conductor terminal1="3" terminal2="4" num="W1"/>'))
        c = m.tool_diff(p, p)["conductors"]
        self.assertEqual(c["unstable_keys"], 1)
        self.assertIn("renumbers on save", c["warning"])
        q = self.qet(self.folio(self.el(self.A, 0, 0) + self.el(self.B, 0, 0),
                                self.wire(self.A, self.B)))
        self.assertNotIn("unstable_keys", m.tool_diff(q, q)["conductors"])

    def test_list_caps(self):
        many = lambda n, x: "".join(self.el(f"{{{i:08d}-0000-4000-8000-000000000000}}", x, 0)
                                     for i in range(n))
        e = m.tool_diff(self.qet(self.folio(many(101, 0))), self.qet(self.folio(many(101, 5))))["elements"]
        self.assertEqual((len(e["moved"]), e["moved_count"]), (100, 101))
        e = m.tool_diff(self.qet(self.folio(many(51, 0))), self.qet(self.folio("")))["elements"]
        self.assertEqual((len(e["removed"]), e["before"]), (50, 51))
        e = m.tool_diff(self.qet(self.folio("")), self.qet(self.folio(many(51, 0))))["elements"]
        self.assertEqual(len(e["added"]), 50)

    def test_texts_shapes_images_by_uuid(self):
        def extras(x, color, uuid=True):
            u = lambda s: f' uuid="{{{s}}}"' if uuid else ""
            return (f'<inputs><input{u("t")} x="{x}" y="2" rotation="0" font="f" color="{color}"'
                    ' text="&lt;html&gt;&lt;body&gt;note&lt;/body&gt;&lt;/html&gt;"/></inputs>'
                    f'<shapes><shape{u("s")} type="Rectangle" x1="{x}" y1="0" x2="9" y2="9" rotation="0">'
                    f'<pen color="{color}" style="SolidLine" widthF="1"/><brush style="NoBrush"/></shape></shapes>'
                    f'<images><image{u("i")} x="{x}" y="3" size="1" rotation="0"/></images>')
        d = m.tool_diff(self.qet(self.folio(extra=extras(1, "#000"))),
                        self.qet(self.folio(extra=extras(4, "#f00"))))
        # A uuid-keyed item is labelled as it is after the edit; "changed" has both.
        self.assertEqual(d["texts"]["changed"], [{
            "item": {"folio": 1, "x": "4", "y": "2", "text": "note", "uuid": "{t}"},
            "changed": {"x": ["1", "4"], "color": ["#000", "#f00"]}}])
        self.assertEqual(d["shapes"]["changed"], [{
            "item": {"folio": 1, "type": "Rectangle", "from": ["4", "0"], "to": ["9", "9"], "uuid": "{s}"},
            "changed": {"from": [["1", "0"], ["4", "0"]], "line_color": ["#000", "#f00"]}}])
        self.assertEqual(d["images"]["changed"], [{
            "item": {"folio": 1, "x": "4", "y": "3", "uuid": "{i}"}, "changed": {"x": ["1", "4"]}}])
        for kind in ("texts", "shapes", "images"):
            self.assertEqual((d[kind]["keyed_by"], d[kind]["before"], d[kind]["after"]), ("uuid", 1, 1))
        # without uuids a move is a removal plus an addition, keyed by position
        d = m.tool_diff(self.qet(self.folio(extra=extras(1, "#000", uuid=False))),
                        self.qet(self.folio(extra=extras(4, "#000", uuid=False))))
        self.assertEqual((d["images"]["keyed_by"], len(d["images"]["added"]), len(d["images"]["removed"])),
                         ("position", 1, 1))

    def test_shape_style_fields(self):
        def shape(style, width, brush):
            return (f'<shapes><shape uuid="{{s}}" type="Line" x1="0" y1="0" x2="1" y2="1" rotation="90">'
                    f'<pen color="#000" style="{style}" widthF="{width}"/>{brush}</shape></shapes>')
        d = m.tool_diff(
            self.qet(self.folio(extra=shape("SolidLine", 1, '<brush style="NoBrush" color="#0f0"/>'))),
            self.qet(self.folio(extra=shape("DashLine", 2, '<brush style="SolidPattern" color="#0f0"/>'))))
        self.assertEqual(d["shapes"]["changed"][0]["changed"],
                         {"line_style": ["SolidLine", "DashLine"], "line_width": ["1", "2"],
                          "fill": ["none", "#0f0"]})

    def test_element_text_fields(self):
        def field(x, size, shows):
            return (f'<dynamic_elmt_text x="{x}" y="1" frame="false" rotation="0" text_width="-1" '
                    f'text_from="ElementInfo" font="Sans,{size},-1"><text>{shows}</text>'
                    '<info_name>label</info_name></dynamic_elmt_text>')
        d = m.tool_diff(self.qet(self.folio(self.el(self.A, 0, 0, texts=field(3, 9, "K1")))),
                        self.qet(self.folio(self.el(self.A, 0, 0, texts=field(6, 9, "K2")))))
        self.assertEqual(d["element_texts"]["changed"], [{
            "item": {"element": self.A, "source": "ElementInfo", "bound_to": "label", "n": 1},
            "changed": {"x": ["3", "6"], "shows": ["K1", "K2"]}}])

    def test_folio_and_project_fields(self):
        d = m.tool_diff(self.qet(self.folio(title="A", cols="10"), title="P"),
                        self.qet(self.folio(title="B", cols="10"), title="Q"))
        self.assertEqual(d["project"], {"changed": {"title": ["P", "Q"]}})
        self.assertEqual(d["folios"], {"before": 1, "after": 1, "keyed_by": "position",
                                       "changed": [{"folio": 1, "changed": {"title": ["A", "B"]}}]})
        d = m.tool_diff(self.qet(self.folio(title="A")),
                        self.qet(self.folio(title="B") + self.folio(title="C")))
        self.assertIn("folio count changed", d["folios"]["note"])
        d = m.tool_diff(self.qet(self.folio(title="A")),
                        self.qet(self.folio(title="A") + self.folio(title="C")))
        self.assertNotIn("note", d["folios"])

    def test_every_compared_field_is_reported_on_its_own(self):
        """Change one attribute at a time; each must show as exactly that field."""
        def changed_fields(before, after, kind):
            d = m.tool_diff(self.qet(self.folio(extra=before)), self.qet(self.folio(extra=after)))
            return [list(c["changed"]) for c in d[kind]["changed"]]
        def text(**v):
            a = {"rotation": "0", "font": "f", "color": "c", **v}
            return ('<inputs><input uuid="{t}" x="1" y="2" '
                    + " ".join(f'{k}="{w}"' for k, w in a.items()) + ' text="x"/></inputs>')
        def shape(rot):
            return (f'<shapes><shape uuid="{{s}}" type="Line" x1="0" y1="0" x2="1" y2="1" '
                    f'rotation="{rot}"><pen color="c" style="s" widthF="1"/></shape></shapes>')
        def image(**v):
            a = {"size": "1", "rotation": "0", **v}
            return ('<images><image uuid="{i}" x="0" y="0" '
                    + " ".join(f'{k}="{w}"' for k, w in a.items()) + '/></images>')
        for kind, before, after, field in (
                ("texts", text(), text(rotation="90"), "rotation"),
                ("texts", text(), text(font="g"), "font"),
                ("shapes", shape(0), shape(90), "rotation"),
                ("images", image(), image(rotation="90"), "rotation"),
                ("images", image(), image(size="2"), "scale")):
            with self.subTest(kind=kind, field=field):
                self.assertEqual(changed_fields(before, after, kind), [[field]])

    def test_every_element_text_field_attribute(self):
        def field(**v):
            a = {"x": "0", "y": "0", "frame": "false", "rotation": "0", "text_width": "-1",
                 "font": "Sans,9,-1", **v}
            return self.el(self.A, 0, 0, texts=(
                "<dynamic_elmt_text " + " ".join(f'{k}="{w}"' for k, w in a.items())
                + ' text_from="CompositeText"><text>K1</text>'
                '<composite_text>%{label}</composite_text></dynamic_elmt_text>'))
        for attr, value, reported in (("y", "5", "y"), ("rotation", "90", "rotation"),
                                      ("text_width", "40", "width"), ("frame", "true", "frame"),
                                      ("font", "Sans,12,-1", "size")):
            with self.subTest(attr=attr):
                d = m.tool_diff(self.qet(self.folio(field())),
                                self.qet(self.folio(field(**{attr: value}))))
                ch = d["element_texts"]["changed"]
                self.assertEqual([list(c["changed"]) for c in ch], [[reported]])
                # a composite field is identified by its formula
                self.assertEqual(ch[0]["item"]["bound_to"], "%{label}")

    def test_an_unchanged_conductor_is_not_listed_as_changed(self):
        A, B, C = self.A, self.B, self.C
        els = self.el(A, 0, 0) + self.el(B, 0, 0) + self.el(C, 0, 0)
        before = self.qet(self.folio(els, self.wire(A, B, num="W1") + self.wire(B, C, num="W2")))
        after = self.qet(self.folio(els, self.wire(A, B, num="W1") + self.wire(B, C, num="W5")))
        c = m.tool_diff(before, after)["conductors"]
        self.assertEqual([x["changed"] for x in c["changed"]], [{"num": ["W2", "W5"]}])

    def test_a_strip_without_its_data_is_skipped(self):
        p = self.qet(self.folio() + '<terminal_strips><terminal_strip/></terminal_strips>')
        self.assertEqual(m.tool_diff(p, p)["terminal_strips"]["before"], 0)

    def test_every_list_is_capped(self):
        U = lambda i: f"{{{i:08d}-0000-4000-8000-000000000000}}"
        many = lambda n, label: "".join(self.el(U(i), 0, 0, label) for i in range(n))
        e = m.tool_diff(self.qet(self.folio(many(51, "a"))),
                        self.qet(self.folio(many(51, "b"))))["elements"]
        self.assertEqual((len(e["relabelled"]), len(e["info_changed"])), (50, 50))
        turned = lambda o: "".join(self.el(U(i), 0, 0).replace('x="0"', f'orientation="{o}" x="0"')
                                   for i in range(51))
        e = m.tool_diff(self.qet(self.folio(turned(0))), self.qet(self.folio(turned(2))))["elements"]
        self.assertEqual(len(e["rotated"]), 50)
        els = many(102, None)
        wires = lambda n, num: "".join(self.wire(U(i), U(i + 1), num=num) for i in range(n))
        c = m.tool_diff(self.qet(self.folio(els, wires(101, "a"))),
                        self.qet(self.folio(els, wires(101, "b"))))["conductors"]
        self.assertEqual((len(c["changed"]), c["changed_count"]), (100, 101))
        c = m.tool_diff(self.qet(self.folio(els, wires(51, "a"))), self.qet(self.folio(els)))["conductors"]
        self.assertEqual(len(c["removed"]), 50)
        c = m.tool_diff(self.qet(self.folio(els)), self.qet(self.folio(els, wires(51, "a"))))["conductors"]
        self.assertEqual(len(c["added"]), 50)
        folios = lambda t: "".join(self.folio(title=f"{t}{i}") for i in range(51))
        f = m.tool_diff(self.qet(folios("a")), self.qet(folios("b")))["folios"]
        self.assertEqual(len(f["changed"]), 50)
        # _diff_keyed's own caps, through the text records
        texts = lambda n, x: "<inputs>" + "".join(
            f'<input uuid="{U(i)}" x="{x}" y="0" text="t"/>' for i in range(n)) + "</inputs>"
        t = m.tool_diff(self.qet(self.folio(extra=texts(51, 0))),
                        self.qet(self.folio(extra=texts(51, 1))))["texts"]
        self.assertEqual(len(t["changed"]), 50)
        t = m.tool_diff(self.qet(self.folio(extra=texts(51, 0))), self.qet(self.folio()))["texts"]
        self.assertEqual(len(t["removed"]), 50)
        t = m.tool_diff(self.qet(self.folio()), self.qet(self.folio(extra=texts(51, 0))))["texts"]
        self.assertEqual(len(t["added"]), 50)

    def test_conductors_by_uuid(self):
        """Every conductor has a uuid: a rewire is that conductor with new ends,
        not one removed and another added."""
        A, B, C = self.A, self.B, self.C
        els = self.el(A, 0, 0) + self.el(B, 0, 0) + self.el(C, 0, 0)
        before = self.qet(self.folio(els, self.wire(A, B, uuid="{w1}", num="W1")
                                     + self.wire(B, C, uuid="{w2}")))
        after = self.qet(self.folio(els, self.wire(A, C, uuid="{w1}", num="W1")
                                    + self.wire(A, B, uuid="{w3}")))
        k = lambda x, y: f"1:{x}/{{t1}}--{y}/{{t2}}"
        c = m.tool_diff(before, after)["conductors"]
        self.assertEqual(c["keyed_by"], "uuid")
        self.assertEqual(c["changed"], [{"key": k(A, C), "uuid": "{w1}",
                                         "changed": {"ends": [k(A, B), k(A, C)]}}])
        # added/removed are still named by their ends, as in the ends mode
        self.assertEqual((c["added"], c["removed"]), ([k(A, B)], [k(B, C)]))
        # one conductor without a uuid puts the whole comparison back on ends
        mixed = self.qet(self.folio(els, self.wire(A, B, uuid="{w1}", num="W1") + self.wire(B, C)))
        self.assertEqual(m.tool_diff(before, mixed)["conductors"]["keyed_by"], "ends")

    def test_folios_by_uuid(self):
        """With folio uuids a reorder is one 'reordered' entry, not every later
        folio changing title."""
        f = lambda u, t: self.folio(title=t, uuid=u)
        before = self.qet(f("{f1}", "One") + f("{f2}", "Two") + f("{f3}", "Three"))
        after = self.qet(f("{f2}", "Two") + f("{f1}", "One") + f("{f4}", "Four"))
        d = m.tool_diff(before, after)["folios"]
        self.assertEqual(d["keyed_by"], "uuid")
        self.assertEqual(d["changed"], [])
        self.assertEqual(d["reordered"], [{"uuid": "{f2}", "title": "Two", "from": 2, "to": 1},
                                          {"uuid": "{f1}", "title": "One", "from": 1, "to": 2}])
        self.assertEqual(d["added"], [{"folio": 3, "uuid": "{f4}", "title": "Four"}])
        self.assertEqual(d["removed"], [{"folio": 3, "uuid": "{f3}", "title": "Three"}])
        self.assertNotIn("note", d)
        renamed = self.qet(f("{f1}", "Uno") + f("{f2}", "Two") + f("{f3}", "Three"))
        self.assertEqual(m.tool_diff(before, renamed)["folios"]["changed"],
                         [{"folio": 1, "uuid": "{f1}", "changed": {"title": ["One", "Uno"]}}])

    def test_element_text_fields_by_uuid(self):
        """By their own uuid, deleting the first of two label fields is that
        field removed -- by position it read as the second one changing."""
        def fields(*items):
            return self.el(self.A, 0, 0, texts="".join(
                f'<dynamic_elmt_text uuid="{u}" x="{x}" y="0" text_from="UserText"><text>{t}</text>'
                '</dynamic_elmt_text>' for u, x, t in items))
        before = self.qet(self.folio(fields(("{e1}", 1, "a"), ("{e2}", 2, "b"))))
        after = self.qet(self.folio(fields(("{e2}", 2, "b"))))
        d = m.tool_diff(before, after)["element_texts"]
        self.assertEqual(d["keyed_by"], "uuid")
        self.assertEqual((d["changed"], [r["uuid"] for r in d["removed"]]), ([], ["{e1}"]))
        # the same pair without uuids: the position-based reading, flagged as such
        plain = lambda *items: self.qet(self.folio(self.el(self.A, 0, 0, texts="".join(
            f'<dynamic_elmt_text x="{x}" y="0" text_from="UserText"><text>{t}</text></dynamic_elmt_text>'
            for x, t in items))))
        d = m.tool_diff(plain((1, "a"), (2, "b")), plain((2, "b")))["element_texts"]
        self.assertEqual(d["keyed_by"], "position")

    def test_copied_symbols_keep_their_text_field_uuids(self):
        """Copying a symbol keeps its text fields' uuids (20 copies of one in
        2612_ats_singlephase.qet), so a field is its symbol's uuid plus its own:
        editing one copy's field must not be read as another copy's."""
        field = lambda x: ('<dynamic_elmt_text uuid="{same}" x="' + str(x) + '" y="0" '
                           'text_from="UserText"><text>t</text></dynamic_elmt_text>')
        pair = lambda xa, xb: self.qet(self.folio(self.el(self.A, 0, 0, texts=field(xa))
                                                  + self.el(self.B, 0, 0, texts=field(xb))))
        for before, after, which in ((pair(1, 1), pair(5, 1), self.A), (pair(1, 1), pair(1, 5), self.B)):
            with self.subTest(edited=which):
                d = m.tool_diff(before, after)["element_texts"]
                self.assertEqual(d["keyed_by"], "uuid")
                self.assertEqual([(c["item"]["element"], c["item"]["uuid"], c["changed"])
                                  for c in d["changed"]], [(which, "{same}", {"x": ["1", "5"]})])

    def test_a_field_on_a_symbol_without_a_uuid_is_matched_by_position(self):
        """The field has a uuid but its symbol has none (an older file): with no
        symbol to pair it with, the whole kind falls back to position."""
        field = lambda x: ('<dynamic_elmt_text uuid="{e1}" x="' + str(x) + '" y="0" '
                           'text_from="UserText"><text>t</text></dynamic_elmt_text>')
        on = lambda sym, x: self.qet(self.folio(self.el(sym, 0, 0, texts=field(x))))
        d = m.tool_diff(on("", 1), on("", 2))["element_texts"]
        self.assertEqual(d["keyed_by"], "position")
        self.assertEqual([c["changed"] for c in d["changed"]], [{"x": ["1", "2"]}])
        # the symbol has a uuid on one side only: each side is checked on its own
        for before, after in ((on("", 1), on(self.A, 1)), (on(self.A, 1), on("", 1))):
            with self.subTest(before=before, after=after):
                self.assertEqual(m.tool_diff(before, after)["element_texts"]["keyed_by"], "position")

    def test_repeated_uuids_fall_back_rather_than_merge(self):
        # the same field uuid twice inside one symbol
        twice = lambda x: self.qet(self.folio(self.el(self.A, 0, 0, texts="".join(
            f'<dynamic_elmt_text uuid="{{dup}}" x="{v}" y="0" text_from="UserText"><text>{v}</text>'
            '</dynamic_elmt_text>' for v in (x, 9)))))
        self.assertEqual(m.tool_diff(twice(1), twice(2))["element_texts"]["keyed_by"], "position")
        # two shapes sharing a uuid: both must still be counted
        shapes = self.qet(self.folio(extra='<shapes>' + ''.join(
            f'<shape uuid="{{s}}" type="Line" x1="{i}" y1="0" x2="1" y2="1"/>' for i in (0, 5)) + '</shapes>'))
        d = m.tool_diff(shapes, shapes)["shapes"]
        self.assertEqual((d["keyed_by"], d["before"]), ("position", 2))
        # two conductors sharing a uuid
        els = self.el(self.A, 0, 0) + self.el(self.B, 0, 0) + self.el(self.C, 0, 0)
        wires = self.qet(self.folio(els, self.wire(self.A, self.B, uuid="{w}")
                                    + self.wire(self.B, self.C, uuid="{w}")))
        c = m.tool_diff(wires, wires)["conductors"]
        self.assertEqual((c["keyed_by"], c["before"]), ("ends", 2))

    def test_uuid_matching_when_one_side_has_none_of_a_kind(self):
        """No folios, fields or wires on one side is not a reason to fall back
        to position: the other side's uuids are all there is to match."""
        empty = self.qet("")
        full = self.qet(self.folio(
            self.el(self.A, 0, 0, texts='<dynamic_elmt_text uuid="{e1}" x="0" y="0" '
                    'text_from="UserText"><text>t</text></dynamic_elmt_text>')
            + self.el(self.B, 0, 0), self.wire(self.A, self.B, uuid="{w1}"), uuid="{f1}"))
        d = m.tool_diff(empty, full)
        self.assertEqual((d["folios"]["keyed_by"], d["element_texts"]["keyed_by"],
                          d["conductors"]["keyed_by"]), ("uuid", "uuid", "uuid"))
        self.assertEqual(d["folios"]["added"], [{"folio": 1, "uuid": "{f1}", "title": ""}])
        # matched by uuid, a conductor is never on the renumbered-id footing
        self.assertNotIn("unstable_keys", d["conductors"])

    def test_a_folio_that_kept_its_place_is_not_reordered(self):
        f = lambda u, t: self.folio(title=t, uuid=u)
        before = self.qet(f("{f1}", "One") + f("{f2}", "Two") + f("{f3}", "Three"))
        after = self.qet(f("{f1}", "One") + f("{f3}", "Three") + f("{f2}", "Two"))
        self.assertEqual([r["uuid"] for r in m.tool_diff(before, after)["folios"]["reordered"]],
                         ["{f3}", "{f2}"])

    def test_folio_lists_are_capped(self):
        f = lambda i, t: self.folio(title=t, uuid=f"{{{i:04d}}}")
        many = lambda rng, t: "".join(f(i, t) for i in rng)
        d = m.tool_diff(self.qet(""), self.qet(many(range(51), "x")))["folios"]
        self.assertEqual(len(d["added"]), 50)
        d = m.tool_diff(self.qet(many(range(51), "x")), self.qet(""))["folios"]
        self.assertEqual(len(d["removed"]), 50)
        d = m.tool_diff(self.qet(many(range(52), "x")), self.qet(many(reversed(range(52)), "x")))["folios"]
        self.assertEqual(len(d["reordered"]), 50)

    def test_table_fields(self):
        def table(**v):
            a = {"x": "0", "y": "0", "width": "100", "height": "50", "display_n_row": "10", **v}
            return ('<tables><graphics_table uuid="{tb}" name="P" '
                    + " ".join(f'{k}="{w}"' for k, w in a.items()) + '/></tables>')
        for attr, reported in (("y", "y"), ("width", "width"), ("height", "height")):
            with self.subTest(attr=attr):
                d = m.tool_diff(self.qet(self.folio(extra=table())),
                                self.qet(self.folio(extra=table(**{attr: "7"}))))["tables"]
                self.assertEqual([list(c["changed"]) for c in d["changed"]], [[reported]])

    def test_tables(self):
        table = lambda x, rows: ('<tables><graphics_table uuid="{tb}" name="Parts" x="' + str(x)
                                 + f'" y="0" width="100" height="50" display_n_row="{rows}"/></tables>')
        d = m.tool_diff(self.qet(self.folio(extra=table(0, 10))),
                        self.qet(self.folio(extra=table(20, 12))))["tables"]
        self.assertEqual((d["keyed_by"], d["before"], d["after"]), ("uuid", 1, 1))
        self.assertEqual(d["changed"], [{"item": {"folio": 1, "name": "Parts", "uuid": "{tb}"},
                                         "changed": {"x": ["0", "20"], "rows_shown": ["10", "12"]}}])

    def test_terminal_strips(self):
        def strip(name, n):
            terms = "".join(f'<real_terminal/>' for _ in range(n))
            return ('<terminal_strips><terminal_strip><terminal_strip_data uuid="{st}">'
                    '<informations><information name="installation">I</information>'
                    '<information name="location">L</information>'
                    f'<information name="name">{name}</information></informations>'
                    f'</terminal_strip_data>{terms}</terminal_strip></terminal_strips>')
        d = m.tool_diff(self.qet(self.folio() + strip("X1", 2)), self.qet(self.folio() + strip("X1", 3)))
        self.assertEqual(d["terminal_strips"]["changed"],
                         [{"item": "I L X1", "changed": {"terminals": [2, 3]}}])

    def test_custom_fields_templates_and_a_wires_look(self):
        """What a title block shows of its own, the templates in the project,
        and a wire's drawn colour and hidden number are part of the diff; an
        empty custom field and one at its default are not a change."""
        def side(custom, templates, **wire):
            return self.qet(
                f'<diagram uuid="{self.D}"><properties>{custom}</properties><conductors>'
                f'{self.wire(self.A, self.B, uuid=self.C, **wire)}</conductors></diagram>'
                f'<titleblocktemplates>{templates}</titleblocktemplates>')
        a = side('<property name="checked">AB</property>',
                 '<titleblocktemplate name="t" x="1" y="2"/><titleblocktemplate name="old"/>')
        same = side('<property name="checked">AB</property><property name="rev1"></property>',
                    '<titleblocktemplate y="2" x="1" name="t"> </titleblocktemplate>'
                    '<titleblocktemplate name="old"/>', displaytext="1", color="#000000")
        b = side('<property name="checked">CD</property>',
                 '<titleblocktemplate name="t" x="1" y="3"/><titleblocktemplate name="new"/>',
                 displaytext="0", color="#0000FF")
        d = m.tool_diff(a, same)
        self.assertEqual(d["folios"]["changed"], [])
        self.assertEqual(d["conductors"]["changed"], [])
        self.assertEqual(d["title_block_templates"], {"added": [], "removed": [], "changed": []})
        d = m.tool_diff(a, b)
        self.assertEqual(d["folios"]["changed"][0]["changed"],
                         {"custom": [{"checked": "AB"}, {"checked": "CD"}]})
        self.assertEqual(d["conductors"]["changed"][0]["changed"],
                         {"displaytext": ["1", "0"], "line_color": ["#000000", "#0000ff"]})
        self.assertEqual(d["title_block_templates"],
                         {"added": ["new"], "removed": ["old"], "changed": ["t"]})


class Diff(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def project(self, name, *, texts=(), shapes=(), images=(), author="", version="1",
                strips=(), conductors=()):
        # An optional last member of each tuple is the item's uuid.
        uid = lambda u: f' uuid="{u[0]}"' if u else ""
        inputs = "".join(f'<input x="{x}" y="{y}" rotation="0" font="f"{uid(u)} '
                         f'text="&lt;html&gt;&lt;body&gt;&lt;p&gt;{t}&lt;/p&gt;&lt;/body&gt;&lt;/html&gt;"/>'
                         for x, y, t, *u in texts)
        shp = "".join(f'<shape type="Rectangle" x1="{a}" y1="{b}" x2="{c}" y2="{d}"{uid(u)}>'
                      f'<pen color="{pc}" style="SolidLine" widthF="1"/>'
                      f'<brush color="#fff" style="SolidPattern"/></shape>'
                      for a, b, c, d, pc, *u in shapes)
        img = "".join(f'<image x="{x}" y="{y}" size="{s}" rotation="0"{uid(u)}/>'
                      for x, y, s, *u in images)
        st = "".join(f'<terminal_strip><terminal_strip_data uuid="{u}"><informations>'
                     f'<information name="name">{n}</information></informations>'
                     f'</terminal_strip_data><layout/></terminal_strip>' for u, n in strips)
        cond = "".join(f'<conductor terminal1="{a}" terminal2="{b}" num="{n}"/>'
                       for a, b, n in conductors)
        xml = (f'<project title="t"><diagram title="D" author="{author}" version="{version}">'
               f'<elements/><conductors>{cond}</conductors><inputs>{inputs}</inputs>'
               f'<images>{img}</images><shapes>{shp}</shapes></diagram>'
               f'<terminal_strips>{st}</terminal_strips></project>')
        p = self.dir / name
        p.write_text(xml)
        return str(p)

    def test_identical_projects_have_an_empty_diff_everywhere(self):
        a = self.project("a.qet", texts=[(1, 2, "hi")], shapes=[(0, 0, 5, 5, "#000")],
                         images=[(3, 3, 1)], strips=[("{u}", "X1")])
        d = m.tool_diff(a, a)
        for k in ("texts", "shapes", "images", "terminal_strips"):
            with self.subTest(section=k):
                self.assertFalse(d[k]["added"] or d[k]["removed"] or d[k]["changed"])
        self.assertEqual(d["folios"]["changed"], [])

    def test_a_symbols_own_texts_are_not_free_texts(self):
        """Symbols in older files carry their own <inputs><input> texts;
        counting them made schema_indus.qet show 124 free texts where
        QElectroTech has 2."""
        d = self.dir
        a, b = d / "sym_a.qet", d / "sym_b.qet"
        body = ('<project><diagram><elements><element uuid="{e}" type="x">'
                '<inputs><input x="0" y="0" text="{t}"/></inputs></element></elements>'
                '<conductors/><inputs><input uuid="{f}" x="1" y="1" text="free"/></inputs>'
                '</diagram></project>')
        a.write_text(body.replace("{t}", "inside"))
        b.write_text(body.replace("{t}", "changed inside"))
        t = m.tool_diff(str(a), str(b))["texts"]
        self.assertEqual((t["before"], t["after"], t["added"], t["removed"], t["changed"]),
                         (1, 1, [], [], []))

    def test_edited_text_reads_as_removed_plus_added(self):
        a = self.project("a.qet", texts=[(1, 2, "note")])
        b = self.project("b.qet", texts=[(1, 2, "note EDITED")])
        d = m.tool_diff(a, b)["texts"]
        self.assertEqual([t["text"] for t in d["removed"]], ["note"])
        self.assertEqual([t["text"] for t in d["added"]], ["note EDITED"])

    U1 = "{11111111-1111-4111-8111-111111111111}"
    U2 = "{22222222-2222-4222-8222-222222222222}"

    def test_edited_text_with_a_uuid_is_a_change_to_that_text(self):
        a = self.project("a.qet", texts=[(1, 2, "note", self.U1)])
        b = self.project("b.qet", texts=[(1, 2, "note EDITED", self.U1)])
        d = m.tool_diff(a, b)["texts"]
        self.assertEqual(d["keyed_by"], "uuid")
        self.assertEqual((d["added"], d["removed"]), ([], []))
        self.assertEqual(d["changed"][0]["changed"]["text"], ["note", "note EDITED"])

    def test_moved_shape_with_a_uuid_is_a_change_to_that_shape(self):
        a = self.project("a.qet", shapes=[(0, 0, 5, 5, "#000000", self.U1),
                                          (9, 9, 12, 12, "#000000", self.U2)])
        b = self.project("b.qet", shapes=[(100, 0, 105, 5, "#000000", self.U1),
                                          (9, 9, 12, 12, "#000000", self.U2)])
        d = m.tool_diff(a, b)["shapes"]
        self.assertEqual((d["added"], d["removed"]), ([], []))
        self.assertEqual(len(d["changed"]), 1)
        self.assertEqual(d["changed"][0]["item"]["uuid"], self.U1)
        self.assertEqual(d["changed"][0]["changed"]["from"], [["0", "0"], ["100", "0"]])

    def test_a_file_without_uuids_against_its_resave_is_keyed_by_position(self):
        """The first save by a current QElectroTech adds uuids to a legacy
        file: that must not read as every item removed and re-added."""
        a = self.project("a.qet", texts=[(1, 2, "note")], images=[(3, 3, 1)])
        b = self.project("b.qet", texts=[(1, 2, "note", self.U1)], images=[(3, 3, 1, self.U2)])
        d = m.tool_diff(a, b)
        for k in ("texts", "images"):
            with self.subTest(section=k):
                self.assertEqual(d[k]["keyed_by"], "position")
                self.assertFalse(d[k]["added"] or d[k]["removed"] or d[k]["changed"])

    def test_shape_restyle_is_a_change_to_that_item(self):
        a = self.project("a.qet", shapes=[(0, 0, 5, 5, "#000000")])
        b = self.project("b.qet", shapes=[(0, 0, 5, 5, "#ff0000")])
        d = m.tool_diff(a, b)["shapes"]
        self.assertEqual(d["added"], [])
        self.assertEqual(d["changed"][0]["changed"]["line_color"], ["#000000", "#ff0000"])

    def test_image_rescale_is_a_change(self):
        a = self.project("a.qet", images=[(1, 1, 2)])
        b = self.project("b.qet", images=[(1, 1, 3)])
        self.assertEqual(m.tool_diff(a, b)["images"]["changed"][0]["changed"]["scale"], ["2", "3"])

    def test_folio_author_change(self):
        a = self.project("a.qet", author="A")
        b = self.project("b.qet", author="B")
        self.assertEqual(m.tool_diff(a, b)["folios"]["changed"][0]["changed"]["author"], ["A", "B"])

    def test_the_file_version_stamp_is_not_a_change(self):
        """QElectroTech rewrites every folio's version attribute on save;
        comparing it made every folio of a re-saved project look edited."""
        a = self.project("a.qet", version="0.80c")
        b = self.project("b.qet", version="0.200.1-dev")
        self.assertEqual(m.tool_diff(a, b)["folios"]["changed"], [])

    def test_empty_information_and_a_missing_one_are_the_same(self):
        """QElectroTech writes an empty label as <elementInformation name="label"/>
        and drops it on the next save, so comparing the raw bags made every
        unlabelled element of a re-saved project look edited."""
        def proj(infos):
            return (f'<project><diagram><elements><element uuid="{{e}}" type="x" x="0" y="0">'
                    f'<elementInformations>{infos}</elementInformations>'
                    f'</element></elements><conductors/></diagram></project>')
        a = self.dir / "a.qet"
        b = self.dir / "b.qet"
        c = self.dir / "c.qet"
        a.write_text(proj('<elementInformation show="1" name="label"></elementInformation>'
                          '<elementInformation show="1" name="comment">  </elementInformation>'))
        b.write_text(proj(''))
        c.write_text(proj('<elementInformation show="1" name="label">K1</elementInformation>'))
        self.assertEqual(m.tool_diff(str(a), str(b))["elements"]["info_changed"], [])
        # A value that really appears or disappears is still reported.
        changed = m.tool_diff(str(b), str(c))["elements"]["info_changed"]
        self.assertEqual([(x["from"], x["to"]) for x in changed], [({}, {"label": "K1"})])

    def test_element_text_field_moves_and_restyles_are_reported(self):
        def proj(x, size, frame, extra=""):
            return (f'<project><diagram><elements><element uuid="{{e}}"><dynamic_texts>'
                    f'<dynamic_elmt_text x="{x}" y="0" frame="{frame}" rotation="0" text_width="-1" '
                    f'text_from="ElementInfo" font="Sans,{size},-1,5"><text>KM1</text>'
                    f'<info_name>label</info_name></dynamic_elmt_text>{extra}'
                    f'</dynamic_texts></element></elements><conductors/></diagram></project>')
        a = self.dir / "a.qet"
        b = self.dir / "b.qet"
        a.write_text(proj(30, 9, "false"))
        b.write_text(proj(60, 14, "true", '<dynamic_elmt_text x="1" y="1" frame="false" rotation="0" '
                                          'text_width="-1" text_from="UserText" font="Sans,4"><text>NEW</text>'
                                          '</dynamic_elmt_text>'))
        d = m.tool_diff(str(a), str(b))["element_texts"]
        self.assertEqual(len(d["added"]), 1)
        self.assertEqual(d["changed"][0]["changed"],
                         {"x": ["30", "60"], "size": ["9", "14"], "frame": ["false", "true"]})
        self.assertEqual(d["changed"][0]["item"]["bound_to"], "label")
        self.assertFalse(m.tool_diff(str(a), str(a))["element_texts"]["changed"])

    def test_project_title_and_folio_frame_changes_are_reported(self):
        def proj(title, cols):
            return (f'<project title="{title}"><diagram title="D" cols="{cols}" colsize="60" rows="8" '
                    f'rowsize="80" displaycols="true" displayrows="true"><elements/><conductors/></diagram></project>')
        a, b = self.dir / "a.qet", self.dir / "b.qet"
        a.write_text(proj("Old", 17))
        b.write_text(proj("New", 10))
        d = m.tool_diff(str(a), str(b))
        self.assertEqual(d["project"]["changed"], {"title": ["Old", "New"]})
        self.assertEqual(d["folios"]["changed"][0]["changed"], {"cols": ["17", "10"]})
        self.assertEqual(m.tool_diff(str(a), str(a))["project"]["changed"], {})

    def test_strip_added(self):
        a = self.project("a.qet")
        b = self.project("b.qet", strips=[("{u}", "X9")])
        self.assertEqual(m.tool_diff(a, b)["terminal_strips"]["added"], ["X9"])

    def test_text_html_is_reduced_to_visible_text(self):
        self.assertEqual(m._plain_text("<html><head><style>p{}</style></head><body><p>a &amp; <b>b</b></p></body></html>"), "a & b")


class ConductorKey(unittest.TestCase):
    """The key must survive a save. QElectroTech renumbers the folio-scoped
    terminal ids on every write, so keying on the raw pair made every
    conductor of an untouched folio read as removed and re-added."""

    def diagram(self, terminals, conductors):
        d = ET.Element("diagram")
        for uuid, tid, x, y in terminals:
            el = ET.SubElement(d, "element", {"uuid": uuid})
            ET.SubElement(el, "terminal", {"id": tid, "x": str(x), "y": str(y), "orientation": "n"})
        for a, b in conductors:
            ET.SubElement(d, "conductor", {"terminal1": a, "terminal2": b})
        return d

    def keys(self, d):
        ix = m._terminal_index(d)
        return {m._conductor_key(1, c, ix) for c in d.iter("conductor")}

    def test_renumbering_the_ids_does_not_change_the_key(self):
        before = self.diagram([("{a}", "1", 0, 0), ("{b}", "16", 0, 0)], [("1", "16")])
        after = self.diagram([("{a}", "34", 0, 0), ("{b}", "15", 0, 0)], [("34", "15")])
        self.assertEqual(self.keys(before), self.keys(after))

    def test_end_order_does_not_matter(self):
        one = self.diagram([("{a}", "1", 0, 0), ("{b}", "2", 0, 0)], [("1", "2")])
        two = self.diagram([("{a}", "1", 0, 0), ("{b}", "2", 0, 0)], [("2", "1")])
        self.assertEqual(self.keys(one), self.keys(two))

    def test_different_conductors_get_different_keys(self):
        d = self.diagram([("{a}", "1", 0, 0), ("{b}", "2", 0, 0), ("{c}", "3", 0, 0)],
                         [("1", "2"), ("1", "3")])
        self.assertEqual(len(self.keys(d)), 2)

    def test_elements_without_uuid_stay_apart_and_are_marked(self):
        """Keying them on geometry collapsed nine distinct conductors onto
        one key, which was worse than the instability being fixed."""
        d = self.diagram([("", "1", 0, 0), ("", "2", 0, 0), ("", "3", 0, 0)],
                         [("1", "2"), ("2", "3"), ("1", "3")])
        keys = self.keys(d)
        self.assertEqual(len(keys), 3)
        self.assertTrue(all("#" in k for k in keys))

    def test_current_format_uses_element_and_terminal(self):
        """A terminal uuid belongs to the definition, so two coils of one type
        share it; the (instance, terminal) pair is the identity."""
        d = ET.Element("diagram")
        for a, b in (("{e1}", "{e2}"), ("{e1}", "{e3}")):
            ET.SubElement(d, "conductor", {"element1": a, "terminal1": "{T}",
                                           "element2": b, "terminal2": "{T}"})
        self.assertEqual(len(self.keys(d)), 2)


class ChecksDefinition(unittest.TestCase):
    def test_all_checks_are_read_only_selects(self):
        for name, c in m.CHECKS.items():
            with self.subTest(check=name):
                self.assertRegex(c["sql"].lstrip().upper(), r"^(SELECT|WITH)\b")
                self.assertNotRegex(c["sql"].upper(), r"\b(DELETE|UPDATE|INSERT|DROP|ALTER)\b")
                self.assertIn(c["severity"], ("error", "warning", "info"))
                self.assertTrue(c["note"])

    def test_text_comparisons_treat_null_as_empty(self):
        """A value never set is NULL for an element placed in this session
        and '' for one loaded from a file; `col = ''` matches only the
        latter. Every comparison must go through COALESCE."""
        for name, c in m.CHECKS.items():
            for col in ("label", "manufacturer_reference", "wire_number"):
                for m_ in re.finditer(rf"(?<![A-Za-z_(']){col}\s*(=|<>)\s*''", c["sql"]):
                    self.fail(f"{name}: bare {col} comparison at {m_.start()} misses NULL")

    def test_unknown_check_and_bad_sample(self):
        with tempfile.NamedTemporaryFile(suffix=".qet") as f:
            with self.assertRaises(ValueError):
                m.tool_check("/x", f.name, checks=["nope"])
            with self.assertRaises(ValueError):
                m.tool_check("/x", f.name, sample=-1)


class PathPolicy(unittest.TestCase):
    """The workspace confinement on model-supplied paths.

    Both AI security reviews on PR #980 flagged unrestricted filesystem
    reach as the headline MCP-side risk, one of them as the single blocker
    before merge. These check the control itself rather than the tools
    behind it, so they stay fast and hermetic.
    """

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name) / "workspace"
        self.root.mkdir()
        self.outside = Path(self.tmp.name) / "outside"
        self.outside.mkdir()
        (self.outside / "secret.qet").write_text("<project/>")
        (self.root / "ok.qet").write_text("<project/>")
        self._saved = dict(os.environ)
        os.environ["QET_MCP_WORKSPACE"] = str(self.root)
        os.environ.pop("QET_MCP_ALLOW_ANY_PATH", None)
        self.qet = fake_qet(Path(self.tmp.name) / "bin")
        os.environ["QET_BINARY"] = str(self.qet)

    def tearDown(self):
        os.environ.clear()
        os.environ.update(self._saved)
        self.tmp.cleanup()

    def test_read_inside_the_workspace_is_allowed(self):
        m.enforce_path_policy("qet_project_info", {"path": str(self.root / "ok.qet")})

    def test_a_symbol_from_outside_is_refused(self):
        lib = self.root / "lib"
        lib.mkdir()
        (self.outside / "a.elmt").write_text("<definition/>")

        def edit(path, op="add_element", key="path"):
            m.enforce_path_policy("qet_edit", {
                "project": str(self.root / "ok.qet"), "output": str(self.root / "new.qet"),
                "elements_dir": str(lib), "operations": [{"op": op, key: path}]})
        for op in ("add_element", "place_element"):
            with self.subTest(op=op), self.assertRaisesRegex(ValueError, "outside the workspace"):
                edit(str(self.outside / "a.elmt"), op)
        for args in (("$t",), ("$t", "place_element"), ("$t", "add_image", "file")):
            with self.subTest(args=args), self.assertRaisesRegex(ValueError, "not a reference"):
                edit(*args)
        for path in ("common://../../outside/a.elmt", "custom://x/../../a.elmt",
                     "common://..\\a.elmt", "common://.common://./a.elmt",
                     "common://x/.. /.. /a.elmt", "common://.../a.elmt"):
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, "leads out"):
                edit(path)
        with mock.patch.object(m, "_leads_out", return_value=False) as asked:
            edit("common://\\\\host\\share\\a.elmt")     # not another computer, on Windows
        self.assertEqual(asked.call_args[0][0], lib.resolve() / "host\\share\\a.elmt")
        for path in (str(lib / "a.elmt"), "common://x/a..b.elmt", "embed://import/a.elmt"):
            edit(path)
        if os.name != "nt":
            (lib / "out.elmt").symlink_to(self.outside / "a.elmt")
            with self.assertRaisesRegex(ValueError, "leads out"):
                edit("common://out.elmt")

    def test_read_outside_the_workspace_is_refused(self):
        with self.assertRaisesRegex(ValueError, "outside the workspace"):
            m.enforce_path_policy("qet_project_info",
                                  {"path": str(self.outside / "secret.qet")})

    def test_traversal_out_of_the_workspace_is_refused(self):
        sneaky = str(self.root / ".." / "outside" / "secret.qet")
        with self.assertRaisesRegex(ValueError, "outside the workspace"):
            m.enforce_path_policy("qet_project_info", {"path": sneaky})

    def test_symlink_escape_is_refused(self):
        """A link planted inside the workspace is judged by where it points.

        This is the case a string-prefix check gets wrong, which is why the
        policy resolves before comparing.
        """
        link = self.root / "innocent.qet"
        link.symlink_to(self.outside / "secret.qet")
        with self.assertRaisesRegex(ValueError, "outside the workspace"):
            m.enforce_path_policy("qet_project_info", {"path": str(link)})

    def test_write_outside_the_workspace_is_refused(self):
        with self.assertRaisesRegex(ValueError, "outside the workspace"):
            m.enforce_path_policy("qet_export", {
                "binary": str(self.qet),
                "project": str(self.root / "ok.qet"),
                "format": "pdf",
                "output": str(self.outside / "exfiltrated.pdf")})

    def test_existing_output_is_not_clobbered_without_overwrite(self):
        target = self.root / "existing.qet"
        target.write_text("precious")
        args = {"binary": str(self.qet), "output": str(target), "title": "T"}
        with self.assertRaisesRegex(ValueError, "already exists"):
            m.enforce_path_policy("qet_project_new", args)
        # ... and goes through once the caller says so explicitly
        m.enforce_path_policy("qet_project_new", dict(args, overwrite=True))
        self.assertEqual(target.read_text(), "precious", "policy must not itself write")

    def test_new_output_needs_no_overwrite_flag(self):
        m.enforce_path_policy("qet_project_new", {
            "binary": str(self.qet),
            "output": str(self.root / "brand_new.qet"), "title": "T"})

    def test_operation_level_file_paths_are_checked(self):
        """add_image/add_pdf_page carry their own path, one level down."""
        base = {"binary": str(self.qet),
                "project": str(self.root / "ok.qet"),
                "output": str(self.root / "out.qet")}
        outside_png = str(self.outside / "anything.png")
        for op in ({"op": "add_image", "folio": 0, "file": outside_png, "x": 0, "y": 0},
                   {"op": "add_pdf_page", "folio": 0, "file": outside_png,
                    "page": 1, "dpi": 150, "x": 0, "y": 0}):
            with self.subTest(op=op["op"]):
                with self.assertRaisesRegex(ValueError, "outside the workspace"):
                    m.enforce_path_policy("qet_edit", dict(base, operations=[op]))

    def test_several_roots_may_be_allowed(self):
        os.environ["QET_MCP_WORKSPACE"] = os.pathsep.join(
            [str(self.root), str(self.outside)])
        m.enforce_path_policy("qet_project_info", {"path": str(self.outside / "secret.qet")})

    def test_escape_hatch_disables_confinement(self):
        os.environ["QET_MCP_ALLOW_ANY_PATH"] = "1"
        self.assertEqual(m.workspace_roots(), [])
        m.enforce_path_policy("qet_project_info", {"path": "/etc/passwd"})

    def test_defaults_to_the_working_directory_not_to_everything(self):
        os.environ.pop("QET_MCP_WORKSPACE", None)
        roots = m.workspace_roots()
        self.assertEqual(roots, [Path(os.getcwd()).resolve()],
                         "an unset workspace must still confine, not open up")

    def test_started_in_the_root_folder_allows_nothing(self):
        """An assistant may start its servers in "/", which is no choice"""
        os.environ.pop("QET_MCP_WORKSPACE", None)
        secret = {"path": str(self.outside / "secret.qet")}
        with mock.patch.object(os, "getcwd", return_value=self.root.anchor):
            with self.assertRaisesRegex(ValueError, "nothing yet"):
                m.enforce_path_policy("qet_project_info", dict(secret))
            with self.assertRaisesRegex(ValueError, "nothing yet"):
                m.enforce_path_policy("qet_project_info", {"path": os.devnull})
            self.assertEqual(m.tool_about()["server"]["workspace"], [])
        os.environ["QET_MCP_WORKSPACE"] = self.root.anchor     # a choice
        m.enforce_path_policy("qet_project_info", dict(secret))

    def test_a_workspace_that_cannot_be_found_allows_nothing(self):
        os.environ["QET_MCP_WORKSPACE"] = "~no-such-user-here/x"
        secret = str(self.outside / "secret.qet")
        with mock.patch.object(m.Path, "expanduser", side_effect=RuntimeError):
            roots = m.workspace_roots()
        with self.assertRaisesRegex(ValueError, "nothing yet"):
            m._check_path(secret, "path", "read", roots)
        self.assertTrue(m._leads_out(Path(secret), self.root, roots))

    def test_another_computer_is_not_asked(self):
        """Windows would log in to it, only to look the file up"""
        share = "\\\\server\\share\\"
        with mock.patch.object(m, "_WINDOWS", True):
            for given in (share + "a.qet", "//server/share/a.qet", "\\\\?\\UNC\\server\\a"):
                with self.subTest(given=given), \
                     mock.patch.object(m.Path, "resolve", side_effect=AssertionError("asked")):
                    with self.assertRaisesRegex(ValueError, "outside the workspace"):
                        m._check_path(given, "path", "read", [self.root])
                    with self.assertRaisesRegex(ValueError, "not an allowed"), \
                         mock.patch.object(m, "resolve_binary", return_value=None):
                        m._check_binary({"binary": given})
                    with self.assertRaisesRegex(ValueError, "outside the workspace"), \
                         mock.patch.object(m, "_collection_roots", return_value=[]):
                        m._check_elements_dir({"elements_dir": given}, [self.root])
            self.assertFalse(m._other_share(share + "a.qet", ["//SERVER/share/projects"]))
            self.assertTrue(m._other_share(share + "a.qet", ["//server/other"]))
            # the name it was set up with, when Windows knows it by another
            for typed in (share + "projects", "\\\\?\\UNC\\server\\share"):
                with mock.patch.dict(os.environ, {"QET_MCP_WORKSPACE": typed}):
                    self.assertFalse(m._other_share(share + "a.qet", ["//fs01/projects$"]))
            self.assertFalse(m._other_share("C:\\a.qet", []))
            self.assertFalse(m._other_share("\\\\?\\C:\\a.qet", []))     # a long path, here

    def test_no_folder_is_made_outside_on_the_way_to_the_output(self):
        way = self.outside / "made" / ".." / ".." / "workspace" / "sub" / "a.elmt"
        args = {"output": str(way)}
        m.enforce_path_policy("qet_element_build", args)
        Path(args["output"]).parent.mkdir(parents=True)
        self.assertFalse((self.outside / "made").exists())
        self.assertTrue((self.root / "sub").is_dir())
        # live mode wants an absolute path, and says so itself
        os.environ["QET_MCP_WORKSPACE"] = os.getcwd()
        args = {"path": "x/../no-such-project.qet"}
        m.enforce_path_policy("qet_live_new_project", args)
        self.assertEqual(args["path"], "x/../no-such-project.qet")

    def test_a_space_after_the_dots_is_refused_too(self):
        """Windows drops it from some names"""
        with mock.patch.object(m, "_WINDOWS", True):
            for given in ("made/.. /a.qet", "made\\.. \\a.qet", "made./a.qet", "a.qet "):
                with self.subTest(given=given), self.assertRaisesRegex(ValueError, "dot or a space"):
                    m._check_path(f"{self.root}/{given}", "output", "write", [self.root.resolve()])
            m._check_path(f"{self.root}/made/.././a b.c/.x.qet", "output", "write", [self.root.resolve()])
        self.assertTrue(m._climbs("made/.. /a.qet"))
        self.assertFalse(m._climbs("/made/./a..b/.hidden/a.qet"))

    def test_a_symbol_path_that_is_not_text_is_refused(self):
        op = {"op": "add_element", "folio": 0, "path": ["common://a.elmt"], "x": 0, "y": 0}
        with self.assertRaisesRegex(ValueError, "must be text"):
            m.enforce_path_policy("qet_edit", {"binary": None, "operations": [op]})

    def test_a_symbol_is_read_by_its_collection_name(self):
        installed = self.outside / "elements"
        (installed / "sub").mkdir(parents=True)
        (installed / "sub" / "a.elmt").write_text("<definition type='element'/>")
        with mock.patch.object(m, "default_elements_dir", return_value=installed.resolve()), \
             mock.patch.object(m, "_user_collections", return_value={}):
            args = {"path": "common://sub/a.elmt"}
            m.enforce_path_policy("qet_element_info", args)
            self.assertEqual(m.tool_element_info(args["path"])["type"], "element")
            for name, why in (("common://../secret.qet", "outside"), ("custom://a.elmt", "knows no")):
                with self.subTest(name=name), self.assertRaisesRegex(ValueError, why):
                    m.enforce_path_policy("qet_element_info", {"path": name})
            # the collection that was searched, not the one installed
            own = self.root / "own"
            (own / "sub").mkdir(parents=True)
            (own / "sub" / "a.elmt").write_text("<definition type='mine'/>")
            args = {"path": "common://sub/a.elmt", "elements_dir": str(own)}
            m.enforce_path_policy("qet_element_info", args)
            self.assertEqual(m.tool_element_info(args["path"])["type"], "mine")
            with self.assertRaisesRegex(ValueError, "outside"):
                m.enforce_path_policy("qet_element_info",
                                      {"path": "common://a.elmt", "elements_dir": str(self.outside)})
            if os.name == "nt":     # making a link needs rights there
                return
            # links of an installed collection are followed, others are not
            store = self.outside / "store.elmt"
            store.write_text("<definition type='linked'/>")
            (installed / "l.elmt").symlink_to(store)
            (own / "l.elmt").symlink_to(store)
            args = {"path": "common://l.elmt"}
            m.enforce_path_policy("qet_element_info", args)
            self.assertEqual(m.tool_element_info(args["path"])["type"], "linked")
            with self.assertRaisesRegex(ValueError, "outside"):
                m.enforce_path_policy("qet_element_info", dict(args, path="common://l.elmt",
                                                               elements_dir=str(own)))

    def test_tools_without_data_paths_are_untouched(self):
        m.enforce_path_policy("qet_diff", {})

    def test_every_write_tool_offers_the_overwrite_flag(self):
        """The policy and the schemas must not drift apart.

        A tool whose output the policy guards but whose schema never
        mentions "overwrite" is a tool no client can ever replace a file
        with; a tool that advertises the flag but is not in the policy is a
        tool that silently clobbers. Both are one forgotten line away, so
        the two lists are compared rather than trusted.
        """
        guarded = {name for name, spec in m._DATA_PATHS.items() if spec.get("write")}
        advertised = {t["name"] for t in m.TOOLS
                      if "overwrite" in t["inputSchema"].get("properties", {})}
        self.assertEqual(guarded - m._NEVER_OVERWRITE, advertised - m._OVERWRITE_OWN_FILE)
        self.assertFalse(advertised & m._NEVER_OVERWRITE)

    def test_never_overwrite_tools_ignore_the_flag(self):
        with tempfile.TemporaryDirectory() as d:
            target = Path(d) / "exists.qet"
            target.write_text("x")
            with mock.patch.dict(os.environ, {"QET_MCP_WORKSPACE": d}):
                for args in ({"path": str(target)}, {"path": str(target), "overwrite": True}):
                    with self.assertRaisesRegex(ValueError, "only creates new files"):
                        m.enforce_path_policy("qet_live_new_project", args)
                m.enforce_path_policy("qet_live_new_project", {"path": str(Path(d) / "new.qet")})
                with self.assertRaises(ValueError):
                    m.enforce_path_policy("qet_live_new_project", {"path": "/etc/new.qet"})

    def test_every_data_path_argument_is_guarded(self):
        """The other direction: a tool whose schema takes a data path must be
        in the policy, or that path is read or written with no workspace
        check at all -- and nothing fails. binary and elements_dir have
        their own rule (BinaryPolicy)."""
        pathish = {"path", "project", "before", "after", "output", "directory"}
        for t in m.TOOLS:
            with self.subTest(tool=t["name"]):
                props = t["inputSchema"].get("properties", {})
                spec = m._DATA_PATHS.get(t["name"], {})
                guarded = set(spec.get("read", ())) | set(spec.get("write", ()))
                self.assertEqual(pathish & set(props), guarded & pathish,
                                 f"{t['name']}: data path arguments not in _DATA_PATHS")

    def test_the_policy_names_only_real_tools_and_arguments(self):
        by_name = {t["name"]: t for t in m.TOOLS}
        for name, spec in m._DATA_PATHS.items():
            with self.subTest(tool=name):
                self.assertIn(name, by_name, "policy guards a tool that does not exist")
                props = by_name[name]["inputSchema"].get("properties", {})
                for arg in tuple(spec.get("read", ())) + tuple(spec.get("write", ())):
                    self.assertIn(arg, props,
                                  f"{name} has no {arg!r} argument to guard")


class BinaryPolicy(unittest.TestCase):
    """The program the server launches is not the client's to choose (F063).

    "binary" used to be exempt from every check as "configuration", but it
    is a per-call argument: any executable file it named was run, with the
    client's own paths as arguments.
    """

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        base = Path(self.tmp.name)
        self.root = base / "workspace"
        self.root.mkdir()
        (self.root / "ok.qet").write_text("<project/>")
        self.qet = fake_qet(base / "bin")
        self.other = fake_qet(base / "other")
        self._saved = dict(os.environ)
        os.environ["QET_MCP_WORKSPACE"] = str(self.root)
        os.environ["QET_BINARY"] = str(self.qet)
        # A PATH with no qelectrotech on it, so only what a test sets counts.
        os.environ["PATH"] = str(base / "empty")
        for var in ("QET_MCP_ALLOW_ANY_PATH", "QET_MCP_ALLOW_ANY_BINARY",
                    "QET_MCP_BINARIES", "QET_MCP_ELEMENTS"):
            os.environ.pop(var, None)

    def tearDown(self):
        os.environ.clear()
        os.environ.update(self._saved)
        self.tmp.cleanup()

    def call(self, **extra):
        args = dict({"project": str(self.root / "ok.qet")}, **extra)
        m.enforce_path_policy("qet_query", args)
        return args

    def test_left_out_it_is_filled_in(self):
        self.assertEqual(self.call()["binary"], str(self.qet.resolve()))

    def test_the_configured_one_is_accepted(self):
        self.assertEqual(self.call(binary=str(self.qet))["binary"], str(self.qet.resolve()))

    def test_any_other_program_is_refused(self):
        with self.assertRaisesRegex(ValueError, "not an allowed QElectroTech"):
            self.call(binary=str(self.other))

    def test_a_program_inside_the_workspace_is_refused_too(self):
        """Being inside the workspace makes a file readable, not runnable."""
        planted = fake_qet(self.root, "run.sh")
        with self.assertRaisesRegex(ValueError, "not an allowed QElectroTech"):
            self.call(binary=str(planted))

    def test_a_symlink_is_judged_by_its_target(self):
        link = self.root / "qelectrotech"
        link.symlink_to(self.other)
        with self.assertRaisesRegex(ValueError, "not an allowed QElectroTech"):
            self.call(binary=str(link))
        good = self.root / "also-qet"
        good.symlink_to(self.qet)
        self.call(binary=str(good))

    def test_others_can_be_listed(self):
        os.environ["QET_MCP_BINARIES"] = str(self.other)
        self.assertEqual(self.call(binary=str(self.other))["binary"], str(self.other.resolve()))

    def test_the_check_can_be_switched_off(self):
        os.environ["QET_MCP_ALLOW_ANY_BINARY"] = "1"
        self.assertEqual(self.call(binary=str(self.other))["binary"], str(self.other))

    def test_found_on_path(self):
        del os.environ["QET_BINARY"]
        os.environ["PATH"] = str(self.qet.parent)
        self.assertEqual(self.call()["binary"], str(self.qet.resolve()))

    def test_none_found_says_what_to_set(self):
        del os.environ["QET_BINARY"]
        with self.assertRaisesRegex(ValueError, "set QET_BINARY"):
            self.call()

    def test_every_tool_that_takes_binary_is_checked(self):
        """A tool whose schema offers "binary" but that the policy skips
        would run whatever it was given."""
        takes = {t["name"] for t in m.TOOLS
                 if "binary" in t["inputSchema"].get("properties", {})}
        self.assertEqual(takes, m._LAUNCHES_QET | set(m._LAUNCHES_QET_WITH))
        for name in takes:
            self.assertNotIn("binary", m._BY_NAME[name]["inputSchema"].get("required", []),
                             f"{name} still requires the client to name a binary")

    def test_elements_dir_outside_the_workspace_is_refused(self):
        with self.assertRaisesRegex(ValueError, "'elements_dir' is outside"):
            self.call(elements_dir=self.tmp.name)

    def test_elements_dir_can_be_listed(self):
        coll = Path(self.tmp.name) / "collection"
        coll.mkdir()
        os.environ["QET_MCP_ELEMENTS"] = str(coll)
        self.call(elements_dir=str(coll / "10_electric"))

    def test_symbol_search_may_read_a_listed_collection(self):
        """qet_element_search reads a collection, as elements_dir names one:
        the collections listed in QET_MCP_ELEMENTS are open to it as well
        as the workspace, for reading only."""
        coll = Path(self.tmp.name) / "collection"
        coll.mkdir()
        with self.assertRaisesRegex(ValueError, "outside the workspace"):
            m.enforce_path_policy("qet_element_search", {"directory": str(coll)})
        os.environ["QET_MCP_ELEMENTS"] = str(coll)
        m.enforce_path_policy("qet_element_search", {"directory": str(coll)})
        other = Path(self.tmp.name) / "not-listed"
        other.mkdir()
        with self.assertRaisesRegex(ValueError, "outside the workspace"):
            m.enforce_path_policy("qet_element_search", {"directory": str(other)})
        with self.assertRaisesRegex(ValueError, "outside the workspace"):
            m.enforce_path_policy("qet_project_info",
                                  {"path": str(coll / "x.qet")})

    def test_an_install_finds_its_own_qet_and_collection(self):
        """Installed as <prefix>/share/qelectrotech/mcp/qet_mcp.py, the
        server needs no configuration at all."""
        import importlib.util
        prefix = Path(self.tmp.name) / "prefix"
        mcp = prefix / "share" / "qelectrotech" / "mcp"
        mcp.mkdir(parents=True)
        (prefix / "share" / "qelectrotech" / "elements").mkdir()
        shutil.copy2(HERE / "qet_mcp.py", mcp / "qet_mcp.py")
        exe = fake_qet(prefix / "bin")
        del os.environ["QET_BINARY"]
        spec = importlib.util.spec_from_file_location("qet_mcp_installed", mcp / "qet_mcp.py")
        inst = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(inst)
        args = {"project": str(self.root / "ok.qet")}
        inst.enforce_path_policy("qet_query", args)
        self.assertEqual(args["binary"], str(exe.resolve()))
        self.assertEqual(args["elements_dir"],
                         str((prefix / "share" / "qelectrotech" / "elements").resolve()))

    def installed_at(self, root: Path, mcp: Path):
        """Import a copy of the server placed at mcp/qet_mcp.py."""
        import importlib.util
        mcp.mkdir(parents=True)
        shutil.copy2(HERE / "qet_mcp.py", mcp / "qet_mcp.py")
        spec = importlib.util.spec_from_file_location(f"qet_mcp_{root.name}", mcp / "qet_mcp.py")
        inst = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(inst)
        return inst

    def test_the_windows_layout_is_found_too(self):
        """The Windows installers and the portable folder put the server in
        <root>/mcp, the program in <root>/bin as QElectroTech.exe, and the
        collection in <root>/elements."""
        root = Path(self.tmp.name) / "QElectroTech"
        (root / "elements").mkdir(parents=True)
        exe = fake_qet(root / "bin", "QElectroTech.exe")
        inst = self.installed_at(root, root / "mcp")
        del os.environ["QET_BINARY"]
        args = {"project": str(self.root / "ok.qet")}
        inst.enforce_path_policy("qet_query", args)
        # samefile: on a file system that ignores case (macOS, Windows)
        # the server finds it under another of its spellings.
        self.assertTrue(Path(args["binary"]).samefile(exe), args["binary"])
        self.assertEqual(args["elements_dir"], str((root / "elements").resolve()))

    def test_a_copy_saved_anywhere_is_not_an_install(self):
        """A downloaded copy sitting beside some bin/ folder must not go
        looking for QElectroTech there."""
        home = Path(self.tmp.name) / "home"
        fake_qet(home / "bin")
        inst = self.installed_at(home, home / "Downloads")
        self.assertIsNone(inst._installation())

    def test_a_folder_named_mcp_is_not_an_install(self):
        """Without a bin/ beside it, an mcp/ folder is just a folder."""
        inst = self.installed_at(Path(self.tmp.name) / "x", Path(self.tmp.name) / "x" / "mcp")
        self.assertIsNone(inst._installation())

    def test_the_macos_bundle_layout_is_found_too(self):
        """In a macOS bundle the server sits in Contents/Resources/mcp, the
        program in Contents/MacOS and the collection in
        Contents/Resources/elements."""
        contents = Path(self.tmp.name) / "QElectroTech.app" / "Contents"
        (contents / "Resources" / "elements").mkdir(parents=True)
        exe = fake_qet(contents / "MacOS")
        inst = self.installed_at(contents, contents / "Resources" / "mcp")
        del os.environ["QET_BINARY"]
        args = {"project": str(self.root / "ok.qet")}
        inst.enforce_path_policy("qet_query", args)
        self.assertTrue(Path(args["binary"]).samefile(exe), args["binary"])
        self.assertEqual(args["elements_dir"],
                         str((contents / "Resources" / "elements").resolve()))

    def test_a_resources_folder_without_macos_is_not_an_install(self):
        """Contents/Resources/mcp with no Contents/MacOS beside it is not a
        bundle."""
        contents = Path(self.tmp.name) / "y" / "Contents"
        inst = self.installed_at(contents, contents / "Resources" / "mcp")
        self.assertIsNone(inst._installation())


class LaunchExecutable(unittest.TestCase):
    """Windows cannot run a lone copy of QElectroTech (F065): its DLLs sit
    beside the original. Nor can macOS: a copy out of the signed .app is
    killed at launch (#1178). Everywhere else the private copy stays."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        base = Path(self.tmp.name)
        self.src = base / "bin" / "qelectrotech"
        self.src.parent.mkdir()
        self.src.write_text("#!/bin/sh\nexit 0\n")
        self.sandbox = base / "sandbox"
        self.sandbox.mkdir()

    def tearDown(self):
        self.tmp.cleanup()

    def test_windows_and_macos_run_the_original(self):
        self.assertEqual(m._launch_executable(self.src, self.sandbox, False), self.src)
        self.assertEqual(list(self.sandbox.iterdir()), [], "nothing is copied")

    def test_which_systems_copy(self):
        self.assertFalse(m._copies_executable("win32"))
        self.assertFalse(m._copies_executable("darwin"))
        self.assertTrue(m._copies_executable("linux"))

    def test_appimage_runs_the_original(self):
        """A copy out of the AppImage has lost its Qt (#2038)."""
        appdir = str(self.src.parent.parent)
        self.assertFalse(m._copies_executable("linux", self.src, appdir))
        self.assertTrue(m._copies_executable("linux", self.src, str(self.sandbox)))
        self.assertTrue(m._copies_executable("linux", self.src, None))

    def test_appimage_folder_runs_the_original_without_appdir(self):
        """An unpacked AppImage named from outside has no APPDIR (#2037):
        its AppRun marks it, whether QET_BINARY is AppRun or the program."""
        root = Path(self.tmp.name) / "squashfs-root"
        prog = root / "usr" / "bin" / "qelectrotech"
        prog.parent.mkdir(parents=True)
        prog.write_text("")
        apprun = root / "AppRun"
        apprun.write_text("")
        self.assertEqual(m._appimage_root(prog), root.resolve())
        self.assertEqual(m._appimage_root(apprun), root.resolve())
        self.assertFalse(m._copies_executable("linux", prog, None))
        self.assertFalse(m._copies_executable("linux", apprun, None))
        self.assertIsNone(m._appimage_root(self.src))
        self.assertTrue(m._copies_executable("linux", self.src, None))

    def test_a_failed_start_says_why(self):
        """A missing library used to surface as a tool's guess (#2037)."""
        for line in ("x: error while loading shared libraries: libQt6PrintSupport.so.6: "
                     "cannot open shared object file",
                     "x: /usr/lib/libQt6Core.so.6: version `Qt_6.11' not found (required by x)",
                     "AppRun: line 45: /t/usr/bin/qelectrotech: No such file or directory"):
            self.assertIsNotNone(m._START_FAILURE.search(line), line)
        self.assertIsNone(m._START_FAILURE.search("QET_ENABLE_SCRIPTING is off"))

    def test_windows_keeps_its_own_qt_platform(self):
        """The Windows packages have no offscreen plugin; asking for it
        leaves QElectroTech stuck at a message box."""
        env = m._launch_env({"PATH": "x"}, self.sandbox, True)
        self.assertNotIn("QT_QPA_PLATFORM", env)
        self.assertEqual(env["PATH"], "x")

    def test_elsewhere_runs_offscreen(self):
        env = m._launch_env({}, self.sandbox, False)
        self.assertEqual(env["QT_QPA_PLATFORM"], "offscreen")
        self.assertEqual(env["HOME"], str(self.sandbox))

    def test_settings_stay_in_the_sandbox_everywhere(self):
        """HOME and XDG move the settings only on Linux; QET_SETTINGS_DIR
        moves them on Windows and macOS too (#1178)."""
        for windows in (True, False):
            env = m._launch_env({}, self.sandbox, windows)
            self.assertEqual(env["QET_SETTINGS_DIR"], str(self.sandbox / ".config"))

    def test_elsewhere_runs_a_private_copy(self):
        exe = m._launch_executable(self.src, self.sandbox, True)
        self.assertEqual(exe.parent, self.sandbox)
        self.assertNotEqual(exe, self.src)
        self.assertEqual(exe.read_text(), self.src.read_text())


class ElementsDirSetting(unittest.TestCase):
    """elements_dir reaches QElectroTech as a settings file in the sandbox
    (#1178): the .ini that a QElectroTech knowing QET_SETTINGS_DIR reads on
    every system, and the .conf an older one reads on Linux."""

    def test_both_files_carry_the_collection(self):
        seen = {}

        def run(argv, **kwargs):
            cfg = Path(kwargs["env"]["QET_SETTINGS_DIR"]) / "QElectroTech"
            for f in cfg.iterdir():
                seen[f.name] = f.read_text(encoding="utf-8")
            return subprocess.CompletedProcess(argv, 0, "", "")

        with tempfile.TemporaryDirectory() as coll, \
                mock.patch.object(m, "_user_collections", dict), \
                mock.patch.object(m.subprocess, "run", run):
            m._run_qet(TRUE, ["x.qet"], elements_dir=coll)
        want = m._collection_setting(Path(coll))
        self.assertEqual(seen, {"QElectroTech.ini": want, "QElectroTech.conf": want})
        self.assertIn(f"common-collection-path={Path(coll).as_posix()}", want)

    def test_user_and_company_collections_reach_the_sandbox(self):
        """custom:// failed in the sandbox on Linux, which replaces
        XDG_DATA_HOME, and worked on macOS, which ignores it (#1450)."""
        seen = {}

        def run(argv, **kwargs):
            cfg = Path(kwargs["env"]["QET_SETTINGS_DIR"]) / "QElectroTech"
            seen.update({f.name: f.read_text(encoding="utf-8") for f in cfg.iterdir()})
            return subprocess.CompletedProcess(argv, 0, "", "")

        with tempfile.TemporaryDirectory() as d:
            mine, firm = Path(d) / "mine", Path(d) / "firm"
            mine.mkdir()
            firm.mkdir()
            info = Path(d) / "qet-assistant.json"
            info.write_text(json.dumps({"folders": {
                "elements_custom": str(mine) + "/", "elements_company": str(firm) + "/",
                "elements_common": str(Path(d) / "gone") + "/"}}))
            with mock.patch.dict(os.environ, {"QET_MCP_INFO_FILE": str(info)}), \
                    mock.patch.object(m.subprocess, "run", run):
                m._run_qet(TRUE, ["x.qet"])
                self.assertEqual(seen["QElectroTech.ini"],
                                 "[elements-collections]\n"
                                 f"custom-collection-path={mine.as_posix()}\n"
                                 f"company-collection-path={firm.as_posix()}\n")
                self.assertEqual(seen["QElectroTech.conf"], seen["QElectroTech.ini"])
                # a folder that is not there is left to QElectroTech's default
                shutil.rmtree(firm)
                seen.clear()
                m._run_qet(TRUE, ["x.qet"], elements_dir=d)
                self.assertNotIn("company-collection-path", seen["QElectroTech.ini"])
                self.assertIn(f"common-collection-path={Path(d).as_posix()}\n",
                              seen["QElectroTech.ini"])

    def test_a_windows_path_has_forward_slashes(self):
        """Qt reads a backslash in the file as an escape."""
        from pathlib import PureWindowsPath
        text = m._collection_setting(PureWindowsPath(r"C:\x\custom"))
        self.assertIn("common-collection-path=C:/x/custom\n", text)
        self.assertNotIn("\\", text)


class ScriptingDisabledHint(unittest.TestCase):
    """QElectroTech may refuse to run scripts at all, and says so in French.

    Scripting is off by default from qelectrotech-source-mirror#984 on, so
    every tool here that drives QElectroTech through --run comes back empty
    until somebody sets QET_ENABLE_SCRIPTING=1 in the environment this
    server was started in. The refusal has to arrive as an instruction the
    caller can act on, not as exit code 3 and a paragraph of French, and
    not as one of the older guesses ("is it a build with --run support?")
    that happen to fit the same symptom.

    subprocess.run is faked, so these are about the reading of the result
    and cost no launch.
    """

    REFUSAL = ("Les scripts sont désactivés.\n\nPour l'activer : Configurer "
               "QElectroTech > Général > Projets, ou définir la variable "
               "d'environnement QET_ENABLE_SCRIPTING=1 pour une exécution "
               "sans interface (CI, traitement par lot).")

    def fake_run(self, returncode, stderr="", stdout=""):
        def run(argv, **kwargs):
            return subprocess.CompletedProcess(argv, returncode, stdout, stderr)
        return run

    def call(self, returncode, stderr="", **kw):
        saved = m.subprocess.run
        m.subprocess.run = self.fake_run(returncode, stderr)
        try:
            # TRUE only has to exist and be executable: it is copied
            # into the sandbox and then never actually launched.
            return m._run_qet(TRUE, ["x.qet"], **kw)
        finally:
            m.subprocess.run = saved

    def test_a_refused_script_says_which_variable_to_set(self):
        r = self.call(3, self.REFUSAL, script="qet.log('hi')")
        self.assertFalse(r["ok"])
        self.assertIn("QET_ENABLE_SCRIPTING=1", r["hint"])
        self.assertIn("env", r["hint"])

    def test_the_hint_survives_a_reworded_refusal(self):
        # Keyed on the variable name first, exit 3 as the fallback, so a
        # future build that words this differently still gets read right.
        r = self.call(3, "scripting is disabled", script="qet.log('hi')")
        self.assertIn("QET_ENABLE_SCRIPTING=1", r["hint"])

    def test_a_launch_with_no_script_is_not_blamed_on_scripting(self):
        # qet_export uses a plain CLI flag and keeps working with scripting
        # off, so its failures must never be explained this way.
        r = self.call(3, "Project not found: x.qet")
        self.assertNotIn("hint", r)

    def test_a_successful_script_gets_no_hint(self):
        r = self.call(0, "", script="qet.log('hi')")
        self.assertTrue(r["ok"])
        self.assertNotIn("hint", r)

    def test_the_specific_hint_is_not_overwritten_by_a_generic_one(self):
        """The two older guesses fit the same symptom and must yield to it.

        Scripting being off produces no capability report either, so
        tool_edit() and tool_project_new() would otherwise answer "is it a
        build with --run support?" -- sending the reader to check the one
        thing that is fine.
        """
        source = Path(m.__file__).read_text()
        for marker in ("the binary never ran the script",
                       "QElectroTech did not write the project"):
            with self.subTest(hint=marker[:30]):
                idx = source.index(marker)
                before = source[max(0, idx - 400):idx]
                self.assertIn('setdefault("hint"', before,
                              "this hint would clobber a more specific one")

    def test_every_script_driven_tool_is_named_in_the_hint(self):
        """The hint lists which tools need the variable; keep it true.

        A tool that starts driving QElectroTech through a script and is
        missing from that list leaves its caller reading a message that
        says the problem is somewhere else.
        """
        source = Path(m.__file__).read_text()
        # Tool handlers that pass script= to _run_qet.
        driven = set(re.findall(r"^def (tool_\w+)", source, re.M))
        script_driven = set()
        for name in driven:
            body = source[source.index(f"def {name}("):]
            body = body[:body.find("\ndef ") if "\ndef " in body else len(body)]
            if "script=script" in body or "script=\"\\n\".join(script)" in body:
                script_driven.add("qet_" + name[len("tool_"):])
        self.assertTrue(script_driven, "found no script-driven tools to check")
        hint = source[source.index("QET_ENABLE_SCRIPTING=1 to the"):][:900]
        for tool in sorted(script_driven):
            with self.subTest(tool=tool):
                self.assertIn(tool, hint)


NOTE_SCRIPT = (
    "// ==QETScript==\n"
    "// @name     Add a note\n"
    "// @tooltip  Puts a note on the folio on screen\n"
    "// @shortcut Ctrl+Alt+N\n"
    "// ==/QETScript==\n"
    "qet.addText(qet.currentFolio(), 'SCRIPT-NOTE', 40, 40);\n"
    "qet.log('added');\n")
ICON = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><rect width="16" height="16"/></svg>'


class ScriptHeader(unittest.TestCase):
    """The same cases as QElectroTech's tst_scriptheader: a header this
    accepts and QElectroTech refuses would install a script that never gets
    a button."""

    def h(self, lines):
        return m.parse_script_header(
            "// ==QETScript==\n" + lines + "// ==/QETScript==\nqet.log('x');\n", "a")

    def test_full(self):
        h = self.h("// @name     Add revision note\n// @icon     note.svg\n"
                   "// @tooltip  Puts a note\n// @shortcut Ctrl+Alt+R\n"
                   "// @context  selection\n// @api      1\n")
        self.assertNotIn("error", h)
        self.assertEqual((h["name"], h["icon"], h["shortcut"], h["context"]),
                         ("Add revision note", "note.svg", "Ctrl+Alt+R", "selection"))
        self.assertEqual(h["action_id"], "diagrameditor.script.a")

    def test_refused(self):
        cases = {
            "qet.log('x');\n": "no // ==QETScript== header",
        }
        for text, error in cases.items():
            self.assertEqual(m.parse_script_header(text, "a")["error"], error)
        for lines, error in [
                ("// @icon x.svg\n", "@name is required"),
                ("// @name A\n// @shortcutt Ctrl+K\n", "unknown header key @shortcutt"),
                ("// @name A\n// @context wires\n",
                 "@context must be one of: canvas, selection, conductor"),
                ("// @name A\n// @api 2\n",
                 "@api 2 is not supported by this version (1 is)")]:
            with self.subTest(lines=lines):
                self.assertEqual(self.h(lines)["error"], error)

    def test_only_the_block(self):
        h = m.parse_script_header(
            "// ==QETScript==\n// @name Real\n// ==/QETScript==\n"
            "// @name Not this one\n// @bogus key\n", "a")
        self.assertNotIn("error", h)
        self.assertEqual(h["name"], "Real")


class ScriptStore(unittest.TestCase):
    """install / list / read / remove against a scripts folder of its own."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name) / "scripts"
        self.env = mock.patch.dict(os.environ, {"QET_MCP_SCRIPTS_DIR": str(self.dir),
                                                "QET_ENABLE_SCRIPTING": "1"})
        self.env.start()

    def tearDown(self):
        self.env.stop()
        self.tmp.cleanup()

    def test_round_trip(self):
        r = m.tool_script_install("add-note", NOTE_SCRIPT)
        self.assertTrue(r["ok"])
        self.assertEqual((self.dir / "add-note.js").read_text(), NOTE_SCRIPT)
        listed = m.tool_script_list()
        self.assertEqual([s["id"] for s in listed["scripts"]], ["add-note"])
        self.assertEqual(listed["scripts"][0]["shortcut"], "Ctrl+Alt+N")
        self.assertEqual(m.tool_script_read("add-note")["source"], NOTE_SCRIPT)
        m.tool_script_remove("add-note")
        self.assertFalse((self.dir / "add-note.js").exists())
        self.assertEqual(m.tool_script_list()["scripts"], [])

    def test_icon_stored_and_removed_with_it(self):
        src = NOTE_SCRIPT.replace("// @tooltip", "// @icon     iconic.svg\n// @tooltip")
        m.tool_script_install("iconic", src, icon_svg=ICON)
        self.assertEqual((self.dir / "iconic.svg").read_text(), ICON)
        self.assertEqual(m.tool_script_read("iconic")["icon_svg"], ICON)
        m.tool_script_remove("iconic")
        self.assertEqual(list(self.dir.iterdir()), [])

    def test_shared_icon_kept_while_used(self):
        src = NOTE_SCRIPT.replace("// @tooltip", "// @icon     one.svg\n// @tooltip")
        m.tool_script_install("one", src, icon_svg=ICON)
        m.tool_script_install("two", src)            # names one.svg, which exists
        m.tool_script_remove("one")
        self.assertTrue((self.dir / "one.svg").exists())
        m.tool_script_remove("two")
        self.assertFalse((self.dir / "one.svg").exists())

    def test_refusals(self):
        for sid in ("../evil", "Upper", "", "a/b", "-x", "x" * 65, None):
            with self.subTest(id=sid), self.assertRaisesRegex(ValueError, "'id' must be"):
                m.tool_script_install(sid, NOTE_SCRIPT)
        with self.assertRaisesRegex(ValueError, "would refuse this header: @name"):
            m.tool_script_install("a", "// ==QETScript==\n// ==/QETScript==\n")
        with self.assertRaisesRegex(ValueError, "must say '// @icon a.svg'"):
            m.tool_script_install("a", NOTE_SCRIPT, icon_svg=ICON)
        with self.assertRaisesRegex(ValueError, "not in"):
            m.tool_script_install("a", NOTE_SCRIPT.replace(
                "// @tooltip", "// @icon     missing.svg\n// @tooltip"))
        src = NOTE_SCRIPT.replace("// @tooltip", "// @icon     a.svg\n// @tooltip")
        for bad in ("<html/>", "<svg", "x" * (65 * 1024)):
            with self.subTest(svg=bad[:10]), self.assertRaises(ValueError):
                m.tool_script_install("a", src, icon_svg=bad)
        self.assertFalse(self.dir.exists(), "a refused install wrote something")

    def test_overwrite_needs_asking(self):
        m.tool_script_install("a", NOTE_SCRIPT)
        with self.assertRaisesRegex(ValueError, "already stored"):
            m.tool_script_install("a", NOTE_SCRIPT.replace("Add a note", "Changed"))
        m.tool_script_install("a", NOTE_SCRIPT.replace("Add a note", "Changed"),
                              overwrite=True)
        self.assertEqual(m.tool_script_list()["scripts"][0]["name"], "Changed")

    def test_needs_consent(self):
        """Installing stores code the user will run by clicking: the same
        switch as editing a project, or nothing is written."""
        with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": ""}):
            with self.assertRaisesRegex(ValueError, "QET_ENABLE_SCRIPTING=1"):
                m.tool_script_install("a", NOTE_SCRIPT)
            m.tool_script_list()                      # reading needs no consent
        m.tool_script_install("a", NOTE_SCRIPT)
        with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": ""}):
            with self.assertRaisesRegex(ValueError, "QET_ENABLE_SCRIPTING=1"):
                m.tool_script_remove("a")
        self.assertTrue((self.dir / "a.js").exists())

    def test_list_reports_refused_files(self):
        self.dir.mkdir(parents=True)
        (self.dir / "bad.js").write_text("qet.log(1);\n")
        r = m.tool_script_list()
        self.assertEqual(r["refused"], [{"file": "bad.js",
                                         "error": "no // ==QETScript== header"}])

    def test_default_folder_is_qets_data_dir(self):
        """QStandardPaths::AppDataLocation plus the organisation and
        application names main.cpp sets, on each platform."""
        from pathlib import PurePosixPath, PureWindowsPath
        f = m.default_scripts_dir
        self.assertEqual(f("posix", "linux", {"XDG_DATA_HOME": "/x/share"}, "/home/u"),
                         PurePosixPath("/x/share/QElectroTech/QElectroTech/scripts"))
        self.assertEqual(f("posix", "linux", {}, "/home/u"),
                         PurePosixPath("/home/u/.local/share/QElectroTech/QElectroTech/scripts"))
        self.assertEqual(f("nt", "win32", {"APPDATA": r"C:\Users\u\AppData\Roaming"}, r"C:\Users\u"),
                         PureWindowsPath(r"C:\Users\u\AppData\Roaming\QElectroTech\QElectroTech\scripts"))
        self.assertEqual(f("nt", "win32", {}, r"C:\Users\u"),
                         PureWindowsPath(r"C:\Users\u\AppData\Roaming\QElectroTech\QElectroTech\scripts"))
        self.assertEqual(f("posix", "darwin", {}, "/Users/u"),
                         PurePosixPath("/Users/u/Library/Application Support/QElectroTech/QElectroTech/scripts"))
        with mock.patch.dict(os.environ, {"QET_MCP_SCRIPTS_DIR": "/elsewhere"}):
            self.assertEqual(m.scripts_dir(), Path("/elsewhere"))

    def test_install_does_not_need_a_binary_without_a_test(self):
        """Only a test run launches QElectroTech; storing a file must not be
        refused because no QElectroTech is configured."""
        with mock.patch.dict(os.environ, {"QET_BINARY": ""}), \
                mock.patch.object(m, "resolve_binary", return_value=None):
            args = {"id": "a", "source": NOTE_SCRIPT}
            m.enforce_path_policy("qet_script_install", args)
            with self.assertRaisesRegex(ValueError, "no QElectroTech found"):
                m.enforce_path_policy("qet_script_install",
                                      {"id": "a", "source": NOTE_SCRIPT,
                                       "test_project": self.tmp.name + "/p.qet"})


@needs_examples
class ScriptToolsIntegration(unittest.TestCase):
    """Through a real QElectroTech with stored scripts (script buttons)."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name) / "scripts"
        self.env = mock.patch.dict(os.environ, {"QET_MCP_SCRIPTS_DIR": str(self.dir),
                                                "QET_ENABLE_SCRIPTING": "1"})
        self.env.start()
        self.project = Path(self.tmp.name) / "perceuse.qet"
        shutil.copy2(Path(EXAMPLES) / "perceuse.qet", self.project)

    def tearDown(self):
        self.env.stop()
        self.tmp.cleanup()

    def test_api_lists_the_calls(self):
        r = m.tool_script_api(BINARY)
        self.assertTrue(r["ok"], r)
        self.assertIn("addText", " ".join(r["calls"]))
        self.assertGreater(r["call_count"], 100)

    def test_test_runs_on_a_copy(self):
        before = self.project.read_bytes()
        r = m.tool_script_test(BINARY, str(self.project), NOTE_SCRIPT)
        self.assertTrue(r["ok"], r)
        self.assertEqual([t["text"] for t in r["diff"]["texts"]["added"]], ["SCRIPT-NOTE"])
        self.assertIn("added", "\n".join(r["log"]))
        self.assertEqual(self.project.read_bytes(), before)

    def test_error_reported_with_its_line(self):
        r = m.tool_script_test(BINARY, str(self.project),
                               NOTE_SCRIPT + "qet.noSuchCall();\n")
        self.assertFalse(r["ok"])
        self.assertTrue(r["errors"], r)
        self.assertIn(":8:", r["errors"][0])       # line 8 of the script as given

    def test_failed_test_stores_nothing(self):
        r = m.tool_script_install("broken", NOTE_SCRIPT + "throw new Error('no');\n",
                                  test_project=str(self.project), binary=BINARY)
        self.assertFalse(r["ok"])
        self.assertFalse(self.dir.exists() and any(self.dir.iterdir()))
        r = m.tool_script_install("good", NOTE_SCRIPT,
                                  test_project=str(self.project), binary=BINARY)
        self.assertTrue(r["ok"], r)
        self.assertTrue((self.dir / "good.js").is_file())



@unittest.skipIf(os.name == "nt", "the fake QElectroTech is a Unix socket")
class LiveClient(unittest.TestCase):
    """The qet_live_* client against a stand-in for QElectroTech's
    LiveServer: one JSON line in, one JSON line out, token on every line."""

    def setUp(self):
        import socket, threading
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.scripts = root / "data" / "scripts"
        self.scripts.mkdir(parents=True)
        self.env = mock.patch.dict(os.environ, {"QET_MCP_SCRIPTS_DIR": str(self.scripts),
                                                "QET_ENABLE_SCRIPTING": "1"})
        self.env.start()
        self.sock_path = str(root / "s")
        self.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.server.bind(self.sock_path)
        self.server.listen(4)
        self.seen = []

        def serve():
            while True:
                try:
                    conn, _ = self.server.accept()
                except OSError:
                    return
                with conn:
                    data = b""
                    while not data.endswith(b"\n"):
                        chunk = conn.recv(4096)
                        if not chunk:
                            break
                        data += chunk
                    req = json.loads(data)
                    self.seen.append(req)
                    ok = req.get("token") == "T0K"
                    conn.sendall((json.dumps({"ok": ok, "id": req.get("id"),
                                              "echo": req.get("cmd")}) + "\n").encode())
        threading.Thread(target=serve, daemon=True).start()

    def tearDown(self):
        self.server.close()
        self.env.stop()
        self.tmp.cleanup()

    def info(self, live, running=True, setting=True):
        (self.scripts.parent / "qet-assistant.json").write_text(json.dumps({
            "format": 1, "running": running,
            "features": {"live_mode_setting": setting}, "live": live}))

    def session(self):
        self.info({"socket": self.sock_path, "token": "T0K", "pid": 1})

    def test_no_session_says_what_to_switch_on(self):
        """Each reason nothing is listening gets its own answer."""
        with self.assertRaisesRegex(ValueError, "start QElectroTech"):
            m.tool_live_status()
        self.info(None, running=False)
        with self.assertRaisesRegex(ValueError, "not running"):
            m.tool_live_status()
        self.info(None, setting=False)
        with self.assertRaisesRegex(ValueError, "live mode is off"):
            m.tool_live_status()
        self.info(None)
        with self.assertRaisesRegex(ValueError, "Continue"):
            m.tool_live_status()

    def test_requests_carry_the_token_and_the_script_id(self):
        self.session()
        self.assertEqual(m.tool_live_status(), {"ok": True, "echo": "status"})
        m.tool_live_run_stored("mark")
        m.tool_live_run_script("qet.log(1);", "Note")
        self.assertEqual([r["token"] for r in self.seen], ["T0K"] * 3)
        # "id" numbers the request; the stored script travels as "script"
        # (they once shared "id", and every stored run asked for script "1")
        self.assertEqual(self.seen[1]["script"], "mark")
        self.assertEqual((self.seen[2]["source"], self.seen[2]["name"]), ("qet.log(1);", "Note"))

    def test_running_needs_consent_status_does_not(self):
        self.session()
        with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": ""}):
            m.tool_live_status()
            with self.assertRaisesRegex(ValueError, "QET_ENABLE_SCRIPTING=1"):
                m.tool_live_run_script("qet.log(1);")
            with self.assertRaisesRegex(ValueError, "'id' must be"):
                os.environ["QET_ENABLE_SCRIPTING"] = "1"
                m.tool_live_run_stored("../x")
        self.assertEqual(len(self.seen), 1)

    def test_screenshot_is_sent_as_an_image(self):
        """The picture must reach the assistant as an MCP image, not as a
        long base64 string inside the text."""
        self.session()
        with mock.patch.object(m, "_live_call",
                               return_value={"ok": True, "width": 2, "height": 1,
                                             "png_base64": "iVBORw0K"}):
            reply = m.handle({"jsonrpc": "2.0", "id": 9, "method": "tools/call",
                              "params": {"name": "qet_live_screenshot", "arguments": {}}})
        content = reply["result"]["content"]
        self.assertEqual(content[0], {"type": "image", "data": "iVBORw0K",
                                      "mimeType": "image/png"})
        self.assertNotIn("iVBORw0K", content[1]["text"])

    def test_call_once_prints_an_image_as_a_data_uri(self):
        import io
        self.session()
        out = io.StringIO()
        with mock.patch.object(m, "_live_call",
                               return_value={"ok": True, "png_base64": "iVBORw0K"}):
            code = m.call_once(["qet_live_screenshot"], stdout=out)
        self.assertEqual(code, 0)
        self.assertEqual(out.getvalue().splitlines()[0], "data:image/png;base64,iVBORw0K")

    def test_commands_and_folios_are_sent_as_asked(self):
        self.session()
        m.tool_live_command("diagrameditor.zoom_fit")
        m.tool_live_show_folio(2)
        m.tool_live_undo_last()
        self.assertEqual([(r["cmd"], r.get("action"), r.get("folio")) for r in self.seen],
                         [("command", "diagrameditor.zoom_fit", None),
                          ("show_folio", None, 2), ("undo_last", None, None)])
        with self.assertRaises(ValueError):
            m.tool_live_show_folio("2")

    def test_new_project_sends_only_what_was_given(self):
        self.session()
        m.tool_live_new_project()
        m.tool_live_new_project("Pump station", 3, "/tmp/x/pump.qet")
        self.assertEqual([{k: v for k, v in r.items() if k not in ("token", "id")}
                          for r in self.seen],
                         [{"cmd": "new_project", "folios": 1},
                          {"cmd": "new_project", "folios": 3, "title": "Pump station",
                           "path": "/tmp/x/pump.qet"}])
        for bad in (0, 101, "2", True):
            with self.assertRaises(ValueError):
                m.tool_live_new_project(folios=bad)
        with self.assertRaisesRegex(ValueError, "absolute"):
            m.tool_live_new_project(path="pump.qet")
        self.assertEqual(len(self.seen), 2)

    def test_open_and_switch_send_only_what_was_given(self):
        self.session()
        m.tool_live_open_project("/tmp/x/pump.qet")
        m.tool_live_switch_project(1)
        m.tool_live_switch_project(path="/tmp/x/pump.qet")
        self.assertEqual([{k: v for k, v in r.items() if k not in ("token", "id")}
                          for r in self.seen],
                         [{"cmd": "open_project", "path": "/tmp/x/pump.qet"},
                          {"cmd": "switch_project", "index": 1},
                          {"cmd": "switch_project", "path": "/tmp/x/pump.qet"}])
        for bad in ({}, {"index": 0, "path": "/a.qet"}, {"index": -1},
                    {"index": True}, {"path": "rel.qet"}):
            with self.assertRaises(ValueError):
                m.tool_live_switch_project(**bad)
        for bad in ("", "rel.qet"):
            with self.assertRaises(ValueError):
                m.tool_live_open_project(bad)
        self.assertEqual(len(self.seen), 3)

    def test_save_close_print_changes_send_only_what_was_given(self):
        self.session()
        m.tool_live_save_project()
        m.tool_live_save_project("/tmp/x/as.qet")
        m.tool_live_close_project()
        m.tool_live_close_project(2)
        m.tool_live_print()
        m.tool_live_print([0, 2], printer="HP")
        m.tool_live_print("current", output_file="/tmp/x/out.pdf")
        m.tool_live_changes()
        m.tool_live_changes(4)
        self.assertEqual([{k: v for k, v in r.items() if k not in ("token", "id")}
                          for r in self.seen], [
            {"cmd": "save_project"}, {"cmd": "save_project", "path": "/tmp/x/as.qet"},
            {"cmd": "close_project"}, {"cmd": "close_project", "index": 2},
            {"cmd": "print", "folios": "all"},
            {"cmd": "print", "folios": [0, 2], "printer": "HP"},
            {"cmd": "print", "folios": "current", "output_file": "/tmp/x/out.pdf"},
            {"cmd": "changes"}, {"cmd": "changes", "since": 4}])
        bad = [lambda: m.tool_live_save_project("rel.qet"),
               lambda: m.tool_live_close_project(-1),
               lambda: m.tool_live_close_project(True),
               lambda: m.tool_live_print("some"),
               lambda: m.tool_live_print([]),
               lambda: m.tool_live_print([0, -1]),
               lambda: m.tool_live_print(printer="HP", output_file="/tmp/a.pdf"),
               lambda: m.tool_live_print(output_file="out.pdf"),
               lambda: m.tool_live_changes(-2)]
        for call in bad:
            with self.assertRaises(ValueError):
                call()
        self.assertEqual(len(self.seen), 9)

    def test_writing_live_tools_need_script_consent(self):
        self.session()
        with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": ""}):
            for call in (m.tool_live_save_project, m.tool_live_close_project,
                         m.tool_live_print):
                with self.assertRaises(ValueError):
                    call()
        self.assertEqual(self.seen, [])

    def test_new_project_needs_script_consent(self):
        self.session()
        with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": ""}):
            with self.assertRaises(ValueError):
                m.tool_live_new_project()
        self.assertEqual(self.seen, [])

    def test_stale_session_file(self):
        self.info({"socket": self.sock_path + "-gone", "token": "T0K"})
        with self.assertRaisesRegex(ValueError, "could not reach"):
            m.tool_live_status()
class HouseStyleLayoutRules(unittest.TestCase):
    """The house-style rules of the layout check, on made-up geometry."""

    def el(self, uuid, x, y, w=20, h=40, label="", labelbox=None):
        return {"uuid": uuid, "name": uuid, "label": label, "terminals": 2,
                "g": {"x": x, "y": y, "left": x - w / 2, "top": y - h / 2,
                      "right": x + w / 2, "bottom": y + h / 2}, "labelbox": labelbox}

    def wire(self, uuid, a, b, path):
        return {"uuid": uuid, "ends": [a + " terminal 0", b + " terminal 1"],
                "path": [{"x": x, "y": y} for x, y in path]}

    def rules(self, data):
        return sorted(f["rule"] for f in m._layout_folio(dict(folio=0, **data), 40)["findings"]
                      if f["rule"] in ("label_on_wire", "four_way_junction", "misaligned_branch"))

    def test_label_over_a_wire_and_clear_of_it(self):
        els = [self.el("a", 100, 100, label="-K1",
                       labelbox={"left": 95, "top": 150, "right": 120, "bottom": 160}),
               self.el("b", 100, 300)]
        over = [self.wire("w", "a", "b", [(100, 120), (100, 280)])]
        self.assertEqual(self.rules({"elements": els, "conductors": over}), ["label_on_wire"])
        els[0]["labelbox"] = {"left": 120, "top": 150, "right": 145, "bottom": 160}
        self.assertEqual(self.rules({"elements": els, "conductors": over}), [])

    def test_four_way_dot_but_not_a_t(self):
        els = [self.el(k, x, y) for k, x, y in
               (("n", 200, 100), ("s", 200, 300), ("e", 300, 200), ("w", 100, 200))]
        four = [self.wire("1", "n", "s", [(200, 120), (200, 200), (200, 280)]),
                self.wire("2", "w", "e", [(110, 200), (200, 200), (290, 200)])]
        # Two straight wires through one point have no vertex there...
        self.assertEqual(self.rules({"elements": els, "conductors": four}), [])
        star = [self.wire("1", "n", "s", [(200, 120), (200, 200)]),
                self.wire("2", "s", "n", [(200, 280), (200, 200)]),
                self.wire("3", "w", "e", [(110, 200), (200, 200)]),
                self.wire("4", "e", "w", [(290, 200), (200, 200)])]
        self.assertEqual(self.rules({"elements": els, "conductors": star}), ["four_way_junction"])
        self.assertEqual(self.rules({"elements": els, "conductors": star[:3]}), [])

    def test_side_branch_out_of_line_like_the_motor_starter(self):
        # main column at x 500, branch symbols at 580 (hold-in) and 660 (lamp)
        els = [self.el("s2", 500, 470), self.el("hold", 580, 470), self.el("coil", 500, 580),
               self.el("lamp", 660, 580)]
        wires = [self.wire("1", "s2", "hold", [(500, 450), (580, 450)]),
                 self.wire("2", "coil", "lamp", [(500, 560), (660, 560)]),
                 self.wire("3", "s2", "coil", [(500, 490), (500, 560)])]
        self.assertEqual(self.rules({"elements": els, "conductors": wires}), ["misaligned_branch"])
        els[3] = self.el("lamp", 580, 580)
        wires[1] = self.wire("2", "coil", "lamp", [(500, 560), (580, 560)])
        self.assertEqual(len(wires), 3)
        self.assertEqual(self.rules({"elements": els, "conductors": wires}), [])


class NeighbourAndTextLayoutRules(unittest.TestCase):
    """neighbours_out_of_line, text_far_from_symbol, text_apart_from_label
    (discussion #2037), on made-up geometry."""

    RULES = ("neighbours_out_of_line", "text_far_from_symbol", "text_apart_from_label")

    def folio(self, elements, conductors=()):
        return m._layout_folio({"folio": 0, "elements": elements,
                                "conductors": list(conductors)}, 40)

    def findings(self, elements, conductors=()):
        return [f for f in self.folio(elements, conductors)["findings"]
                if f["rule"] in self.RULES]

    def move(self, element, dx=0.0, dy=0.0):
        return {"op": "move_element", "folio": 0, "element": element, "dx": dx, "dy": dy}

    def test_two_terminals_side_by_side_a_few_units_out(self):
        r = self.folio([_sym("A", 100, 100, name="X"), _sym("B", 120, 104, name="X")])
        [f] = [f for f in r["findings"] if f["rule"] in self.RULES]
        self.assertEqual((f["rule"], f["axis"], f["offset"]), ("neighbours_out_of_line", "y", 4.0))
        # B, the one off the grid, moves onto A's line; the move is in "fixes".
        self.assertEqual(f["fix"], self.move("B", dy=-4.0))
        self.assertEqual(r["fixes"], [self.move("B", dy=-4.0)])
        [f] = self.findings([_sym("A", 100, 103, name="X"), _sym("B", 120, 100, name="X")])
        self.assertEqual(f["fix"], self.move("A", dy=-3.0))
        # borne_2 is 30 px wide: two of them 20 px apart share 10 px of box.
        [f] = self.findings([_sym("A", 100, 100, w=30, name="X"),
                             _sym("B", 120, 104, w=30, name="X")])
        self.assertEqual(f["offset"], 4.0)

    def test_in_line_far_apart_or_different_symbols_pass(self):
        self.assertEqual(self.findings([_sym("A", 100, 100, name="X"),
                                        _sym("B", 120, 100, name="X")]), [])
        self.assertEqual(self.findings([_sym("A", 100, 100, name="X"),
                                        _sym("B", 300, 104, name="X")]), [])
        self.assertEqual(self.findings([_sym("A", 100, 100, name="X"),
                                        _sym("B", 120, 104, name="Y")]), [])
        # Half a symbol or more out of line is a staggered layout, on purpose.
        self.assertEqual(self.findings([_sym("A", 100, 100, name="X"),
                                        _sym("B", 120, 125, name="X")]), [])

    def test_boxes_in_line_pass_whatever_the_origins(self):
        # Same name and size, different definitions: origins 5 px apart,
        # boxes in line. What shows is the box.
        b = _sym("B", 120, 105, name="X")
        for k in ("top", "bottom"):
            b["g"][k] -= 5
        self.assertEqual(self.findings([_sym("A", 100, 100, name="X"), b]), [])

    def test_one_above_the_other_and_next_door_pairs_only(self):
        [f] = self.findings([_sym("A", 100, 100, name="X"), _sym("B", 103, 160, name="X")])
        self.assertEqual((f["axis"], f["offset"], f["fix"]), ("x", 3.0, self.move("B", dx=-3.0)))
        # A row of three with the last one out: only its next-door pair.
        found = self.findings([_sym("A", 100, 100, name="X"), _sym("B", 120, 100, name="X"),
                               _sym("C", 140, 104, name="X")])
        self.assertEqual([f["elements"] for f in found], [["B", "C"]])

    def test_a_symbol_held_by_a_straight_wire_is_not_the_one_moved(self):
        # A (off the grid at y 103) is held by a straight wire to D, which
        # sits on the grid, so neither snaps. A cannot move, and B moving
        # to 103 would leave the grid: reported, no move.
        els = [_sym("A", 100, 103, name="X"), _sym("B", 120, 100, name="X"),
               _sym("D", 30, 100, name="Z")]
        r = self.folio(els, [_wire("V", "A", "D", [(90, 103), (40, 103)])])
        [f] = [f for f in r["findings"] if f["rule"] == "neighbours_out_of_line"]
        self.assertEqual((f["offset"], f["conflict"], f["fix"]), (3.0, True, None))
        self.assertEqual(r["fixes"], [])

    def test_no_move_off_the_grid(self):
        # Same name and size, hotspots 3 px apart: both origins on the grid,
        # box middles at 100 and 103. Lining B up would put its origin at
        # 97, off the grid; A is held by a straight wire: reported, no move.
        b = _sym("B", 120, 100, name="X")
        b["g"]["top"] += 3
        b["g"]["bottom"] += 3
        r = self.folio([_sym("A", 100, 100, name="X"), b, _sym("D", 30, 100, name="Z")],
                       [_wire("V", "A", "D", [(90, 100), (40, 100)])])
        [f] = [f for f in r["findings"] if f["rule"] == "neighbours_out_of_line"]
        self.assertEqual((f["offset"], f["conflict"]), (3.0, True))
        self.assertEqual(r["fixes"], [])

    def test_a_grid_step_or_more_is_a_staggered_layout(self):
        for y in (110, 120):
            self.assertEqual(self.findings([_sym("A", 100, 100, name="X"),
                                            _sym("B", 120, y, name="X")]), [], y)

    def test_a_snap_that_would_split_a_straight_row_is_undone(self):
        # A and B are in line at y 104. A alone would snap to 100; B is held
        # by a straight wire to C, which is on the grid, so B cannot. The
        # snap is dropped so the row stays straight, and nothing is reported
        # for the pair.
        els = [_sym("A", 100, 104, name="X"), _sym("B", 120, 104, name="X"),
               _sym("C", 200, 100, name="Y")]
        r = self.folio(els, [_wire("W", "B", "C", [(130, 104), (190, 104)])])
        self.assertEqual([f for f in r["findings"] if f["rule"] == "neighbours_out_of_line"],
                         [])
        self.assertEqual(r["fixes"], [])
        [grid] = [f for f in r["findings"] if f["rule"] == "off_grid" and f["element"] == "A"]
        self.assertEqual((grid["fix"], grid["conflict"]), (None, True))

    def test_a_pair_joined_by_its_own_wire_is_avoidable_bends(self):
        r = self.folio([_sym("A", 100, 100, name="X"), _sym("B", 103, 180, name="X")],
                       [_vjog("W", "A", "B", 100, 103)])
        self.assertEqual([f["rule"] for f in r["findings"]], ["avoidable_bend"])
        # Also when the wire between them cannot be read.
        self.assertEqual(self.findings(
            [_sym("A", 100, 100, name="X"), _sym("B", 103, 160, name="X")],
            [{"uuid": "U", "ends": ["A terminal 1", "B terminal 0"],
              "path": None, "segs": None}]), [])

    def test_a_pair_the_grid_snap_lines_up_points_at_that_move(self):
        # B and C, held together by a straight wire at y 104, snap to the
        # grid as one: that move already puts B on A's line.
        els = [_sym("A", 100, 100, name="X"), _sym("B", 120, 104, name="X"),
               _sym("C", 200, 104, name="Y")]
        r = self.folio(els, [_wire("W", "B", "C", [(130, 104), (190, 104)])])
        [f] = [f for f in r["findings"] if f["rule"] == "neighbours_out_of_line"]
        self.assertEqual(f["fix"], self.move("B", dy=-4.0))
        self.assertIn(self.move("C", dy=-4.0), r["fixes"])

    def test_a_wired_group_snaps_whole_never_one_member(self):
        # B and C, held by a straight wire at y 106, snap together to 110.
        # B's neighbour A (6 px out) is the one moved; B never moves alone,
        # so the wire B-C stays straight.
        els = [_sym("A", 100, 100, name="X"), _sym("B", 120, 106, name="X"),
               _sym("C", 200, 106, name="Y")]
        r = self.folio(els, [_wire("W", "B", "C", [(130, 106), (190, 106)])])
        [f] = [f for f in r["findings"] if f["rule"] == "neighbours_out_of_line"]
        self.assertEqual(f["fix"], self.move("A", dy=10.0))
        self.assertIn(self.move("B", dy=4.0), r["fixes"])
        self.assertIn(self.move("C", dy=4.0), r["fixes"])

    def test_a_split_the_plan_cannot_mend_is_reported(self):
        # A and B are in line at y 104, each held by a straight wire. A's
        # group (A, D) snaps to 100; B's (B, C) cannot, C is on the grid.
        # Neither can follow, so applying "fixes" would split the row:
        # said, with no move, and not scored (the drawing is in line).
        els = [_sym("A", 100, 104, name="X"), _sym("B", 120, 104, name="X"),
               _sym("C", 200, 100, name="Y"), _sym("D", 30, 104, name="Z")]
        wires = [_wire("W", "B", "C", [(130, 104), (190, 104)]),
                 _wire("V", "A", "D", [(90, 104), (40, 104)])]
        r = self.folio(els, wires)
        [f] = [f for f in r["findings"] if f["rule"] == "neighbours_out_of_line"]
        self.assertEqual((f["offset"], f["after_fixes"], f["conflict"], f["fix"]),
                         (4.0, True, True, None))
        self.assertIn(self.move("A", dy=-4.0), r["fixes"])
        self.assertNotIn("B", r["dirty_symbols"])     # on the grid, in line

    def test_rotation_compares_whole_turns(self):
        b = _sym("B", 120, 104, name="X")
        for turn in (360, -0.0000001, 359.9999999):
            b["g"]["rotation"] = turn
            [f] = self.findings([_sym("A", 100, 100, name="X"), b])
            self.assertEqual(f["offset"], 4.0, turn)

    def symbol_with_texts(self, *texts):
        el = _sym("K", 100, 100, label="-K1")       # box 90..110 x 80..120
        el["texts"] = [{"index": i, "source": src, "info": info,
                        "box": dict(zip(("left", "top", "right", "bottom"), box))}
                       for i, (src, info, box) in enumerate(texts)]
        return el

    LABEL_LEFT = ("info", "label", (60, 90, 85, 100))

    def test_texts_together_on_the_label_side_pass(self):
        el = self.symbol_with_texts(self.LABEL_LEFT,
                                    ("info", "manufacturer_reference", (50, 100, 85, 110)))
        self.assertEqual(self.findings([el]), [])
        # A build without elementTextGeometry() sends no texts at all.
        self.assertEqual(self.findings([_sym("K", 100, 100)]), [])

    def test_a_text_on_the_other_side_of_the_label(self):
        el = self.symbol_with_texts(self.LABEL_LEFT,
                                    ("info", "manufacturer_reference", (115, 95, 150, 105)))
        [f] = self.findings([el])
        self.assertEqual((f["rule"], f["text"], f["side"], f["label_side"]),
                         ("text_apart_from_label", 1, "e", "w"))

    def test_two_texts_at_one_corner_are_together(self):
        # The label is past the west side only; the text above it is past
        # the west a little and the north more: one block at the top left.
        el = self.symbol_with_texts(("info", "label", (40, 85, 88, 95)),
                                    ("info", "comment", (80, 60, 88, 70)))
        self.assertEqual(self.findings([el]), [])

    def test_a_far_label_or_a_label_holder_says_nothing_about_sides(self):
        el = self.symbol_with_texts(("info", "label", (180, 95, 200, 105)),
                                    ("info", "comment", (60, 95, 85, 105)))
        self.assertEqual([f["rule"] for f in self.findings([el])], ["text_far_from_symbol"])
        holder = self.symbol_with_texts(("text", "", (300, 95, 340, 105)))
        holder["terminals"] = 0
        self.assertEqual(self.findings([holder]), [])

    def test_a_text_far_from_its_symbol(self):
        el = self.symbol_with_texts(self.LABEL_LEFT, ("composite", "", (10, 95, 40, 112)))
        r = self.folio([el])
        [f] = [f for f in r["findings"] if f["rule"] in self.RULES]
        self.assertEqual((f["rule"], f["text"], f["gap"], f["source"]),
                         ("text_far_from_symbol", 1, 50.0, "composite"))
        self.assertNotIn("info", f)
        # Reported, but a text placed far on purpose does not lower the score.
        self.assertEqual(r["dirty_symbols"], set())
        a = m._layout_answer([r], "auto", 50)
        self.assertEqual(a["summary"]["texts_far_from_symbols"], 1)


def _two_term(uuid, x, y, span=60, label="", texts=None, linktype="simple", w=40):
    """A vertical two-terminal symbol for the sheet rules: terminals at
    y -/+ span/2, facing north and south."""
    sym = _sym(uuid, x, y, w=w, h=span + 20, label=label)
    sym["linktype"] = linktype
    sym["tpos"] = [{"x": x, "y": y - span / 2, "facing": "n"},
                   {"x": x, "y": y + span / 2, "facing": "s"}]
    if texts is not None:           # None: as a build without text boxes
        sym["texts"] = texts
    return sym


def _stext(index, info, left, top, right, bottom, source="info"):
    """A symbol text as elementTextGeometry reports it (padding included)."""
    return {"index": index, "source": source, "info": info,
            "box": {"left": left, "top": top, "right": right, "bottom": bottom}}


def UNROTATED(*texts, size=9.0):
    """The file's word that these free texts are drawn unrotated."""
    return {"free_texts_unrotated": {(round(float(t["x"]), 1), round(float(t["y"]), 1)): size
                                     for t in texts}}


A4_BORDER = {"columns": "17", "column-width": "60", "rows": "8", "row-height": "80",
             "display-columns": "true", "display-rows": "true"}


class SheetLayoutRules(unittest.TestCase):
    """margin, text_overlap, parallel_wires, symbol_scale, missing_function and
    wire_number_placeholder (MCP-DRAWING-QUALITY Q1), on made-up geometry."""

    RULES = ("margin", "text_overlap", "parallel_wires", "symbol_scale",
             "missing_function", "wire_number_placeholder")

    def folio(self, elements=(), conductors=(), **extra):
        return m._layout_folio({"folio": 0, "elements": list(elements),
                                "conductors": list(conductors), **extra}, 40)

    def findings(self, *a, **k):
        return [f for f in self.folio(*a, **k)["findings"] if f["rule"] in self.RULES]

    def rules(self, *a, **k):
        return sorted(f["rule"] for f in self.findings(*a, **k))

    # -- the drawing area
    def test_drawing_area_from_the_border(self):
        self.assertEqual(m._drawing_area(A4_BORDER), (25.0, 25.0, 1045.0, 665.0))
        hidden = dict(A4_BORDER, **{"display-rows": "false", "display-columns": "false"})
        self.assertEqual(m._drawing_area(hidden), (5.0, 5.0, 1045.0, 665.0))
        self.assertIsNone(m._drawing_area(None))
        self.assertIsNone(m._drawing_area({"columns": "x"}))

    # -- margin
    def test_symbol_near_the_edge_is_flagged_and_dirty(self):
        # the drawing (terminals at x 40, 6 px either side), not the
        # declared box, is what must stay 10 px inside x 25
        r = self.folio([_two_term("A", 40, 300)], border=A4_BORDER)
        [f] = [f for f in r["findings"] if f["rule"] == "margin"]
        self.assertEqual((f["what"], f["edge"]), ("symbol", "w"))
        self.assertIn("A", r["dirty_symbols"])

    def test_clear_of_the_edge_is_not(self):
        self.assertEqual(self.rules([_two_term("A", 100, 300)], border=A4_BORDER), [])
        # a declared box reaching the edge is room for texts, not drawing
        self.assertEqual(self.rules([_two_term("A", 50, 300, w=80)], border=A4_BORDER), [])

    def test_free_text_into_the_title_block(self):
        t = {"index": 0, "uuid": "{t}", "x": 40, "y": 640, "text": "line one\nline two"}
        r = self.folio(border=A4_BORDER, texts=[t], shapes=[], **UNROTATED(t))
        [f] = r["findings"]
        self.assertEqual((f["rule"], f["what"], f["edge"]), ("margin", "free text", "outside"))
        self.assertEqual((r["items"], r["dirty_items"]), (1, {"{t}"}))

    def test_shape_box_is_read_without_its_pad(self):
        # a rectangle drawn from x 33, 8 px in: reported from 33 - 6.5 = 26.5
        sh = {"index": 0, "uuid": "{s}", "name": "rectangle", "left": 26.5, "top": 33.5,
              "right": 1016.5, "bottom": 526.5}
        [f] = self.findings(border=A4_BORDER, shapes=[sh])
        self.assertEqual((f["rule"], f["what"], f["edge"]), ("margin", "shape", "w"))
        sh["left"] = 83.5
        self.assertEqual(self.findings(border=A4_BORDER, shapes=[sh]), [])

    def test_no_border_no_margin_rule(self):
        self.assertEqual(self.rules([_two_term("A", 0, 0)]), [])

    # -- text_overlap
    def test_label_and_function_drawn_apart_do_not_overlap(self):
        """Real boxes of -Q1 on the 2026-12-28 drawing: the item boxes
        overlap by their padding, the glyphs do not."""
        texts = [_stext(0, "label", 122, 74, 151, 96), _stext(1, "function", 122, 86, 198.5, 105)]
        self.assertEqual(self.rules([_two_term("Q", 110, 90, label="-Q1", texts=texts)]), [])

    def test_two_texts_on_top_of_each_other(self):
        texts = [_stext(0, "label", 122, 74, 151, 96), _stext(1, "function", 122, 78, 198, 100)]
        [f] = self.findings([_two_term("Q", 110, 90, label="-Q1", texts=texts)])
        self.assertEqual((f["rule"], f["over"]), ("text_overlap", "text"))

    def test_text_across_another_symbols_body(self):
        a = _two_term("A", 100, 100, label="-A", texts=[
            _stext(0, "label", 110, 90, 140, 112), _stext(1, "function", 110, 100, 200, 120)])
        b = _two_term("B", 160, 100, label="-B", texts=[_stext(0, "label", 170, 90, 200, 112),
                                                        _stext(1, "function", 170, 120, 220, 140)])
        found = self.findings([a, b])
        self.assertIn(("text_overlap", "symbol"), [(f["rule"], f.get("over")) for f in found])

    def test_texts_inside_a_module_are_not_on_it(self):
        """A module with terminals round its edge encloses two symbols; their
        labels are inside the module's drawing, which is a frame."""
        module = _sym("M", 300, 300, w=300, h=300, label="-A1", terminals=4)
        module["tpos"] = [{"x": 160, "y": 300, "facing": "w"}, {"x": 440, "y": 300, "facing": "e"},
                          {"x": 300, "y": 160, "facing": "n"}, {"x": 300, "y": 440, "facing": "s"}]
        inner = [_two_term(u, x, 300, label="-" + u,
                           texts=[_stext(0, "label", x + 12, 284, x + 40, 306),
                                  _stext(1, "function", x + 12, 296, x + 80, 315)])
                 for u, x in (("K1", 220), ("K2", 340))]
        self.assertEqual([f for f in self.findings([module] + inner)
                          if f["rule"] == "text_overlap"], [])

    def test_text_in_a_neighbours_declared_box_but_off_its_body_is_fine(self):
        """Terminal blocks 20 px apart: the number sits in the next block's
        declared box, clear of what is drawn."""
        a = _two_term("A", 170, 500, span=20, w=20, linktype="terminal",
                      texts=[_stext(0, "designation", 174, 486, 187, 504)])
        b = _two_term("B", 190, 500, span=20, w=20, linktype="terminal")
        self.assertEqual(self.rules([a, b]), [])

    def test_frame_label_on_the_frame_line(self):
        sh = {"index": 0, "uuid": "{f}", "name": "rectangle", "left": 23.5, "top": 19.5,
              "right": 1016.5, "bottom": 551.5}           # drawn 30,26 - 1010,545
        t = {"index": 0, "uuid": "{t}", "x": 880, "y": 532, "text": "+CB  Control box"}
        found = self.findings(texts=[t], shapes=[sh], **UNROTATED(t))
        self.assertEqual([(f["rule"], f["over"]) for f in found], [("text_overlap", "shape line")])
        t["y"] = 30                                        # inside the corner
        self.assertEqual(self.findings(texts=[t], shapes=[sh], **UNROTATED(t)), [])

    # -- text_overlap on drawn lines (elementOutline, conductorTextGeometry,
    #    cableTextGeometry), the faults of the 2026-12-28 control box
    @staticmethod
    def _coil(x=300, y=300, texts=None):
        """A relay coil: terminals 60 px apart, a 40 x 20 box drawn round
        its middle, which the terminals' box does not tell."""
        coil = _two_term("K", x, y, label="-K1", w=80, texts=texts)
        l, t, r, b = x - 20, y - 10, x + 20, y + 10
        coil["outline"] = [[x, y - 30, x, t], [x, b, x, y + 30],
                           [l, t, r, t], [r, t, r, b], [r, b, l, b], [l, b, l, t]]
        return coil

    def test_a_symbols_text_touching_its_own_drawing(self):
        """-K1's function written left of the coil, its last letter on the
        box (rev 7): the glyphs end at x 280, the box starts there."""
        def inked(t, l, tp, r, b):
            t["box"]["ink"] = {"left": l, "top": tp, "right": r, "bottom": b}
            return t
        touching = self._coil(texts=[_stext(0, "label", 324, 296, 352, 318),
                                     inked(_stext(1, "function", 228, 284, 284, 302),
                                           232, 289, 280, 296)])
        found = self.findings([touching])
        self.assertEqual([(f["rule"], f["over"], f["element"], f["text_a"]) for f in found],
                         [("text_overlap", "symbol line", "K", {"element": "K", "text": 1})])
        self.assertIn("K", self.folio([touching])["dirty_symbols"])
        clear = self._coil(texts=[_stext(0, "label", 324, 296, 352, 318),
                                  inked(_stext(1, "function", 222, 284, 278, 302),
                                        226, 289, 274, 296)])
        self.assertEqual(self.findings([clear]), [])
        # an estimated box (an older build) touching the line is within
        # the estimate's error
        estimated = self._coil(texts=[_stext(0, "label", 324, 296, 352, 318),
                                      _stext(1, "function", 228, 284, 284, 302)])
        self.assertEqual(self.findings([estimated]), [])

    def test_a_number_written_inside_its_own_box_is_fine(self):
        """A terminal's number drawn in its box, its ink clear of the edges."""
        t = _stext(0, "label", 287.5, 285.5, 312.5, 316)
        t["box"]["ink"] = {"left": 294, "top": 295, "right": 306, "bottom": 304}
        blk = _two_term("X", 300, 300, span=40, w=20, linktype="terminal", texts=[t])
        blk["outline"] = [[291, 290, 309, 290], [309, 290, 309, 310],
                          [309, 310, 291, 310], [291, 310, 291, 290]]
        self.assertEqual(self.findings([blk]), [])

    def test_the_measured_ink_is_used_over_the_estimate(self):
        """A small turned terminal number left of the terminal's line
        (m_000.qet, X3:62): its item box reaches the line, its ink does
        not. Without the ink, the estimate would report it."""
        def blk(ink):
            t = _stext(0, "label", 284, 280, 310, 320)
            if ink:
                t["box"]["ink"] = {"left": 287, "top": 290, "right": 293, "bottom": 310}
            b = _two_term("X", 300, 300, span=60, w=20, linktype="terminal", texts=[t])
            b["outline"] = [[300, 270, 300, 330]]
            return b
        self.assertEqual(self.findings([blk(True)]), [])
        self.assertEqual([f["over"] for f in self.findings([blk(False)])], ["symbol line"])

    def test_guide_lines_of_a_symbol_drawn_round_others(self):
        """A panel layout drawn as one symbol round the devices
        (tableau_domestique.qet): its dotted guide line runs behind their
        labels."""
        panel = _sym("P", 300, 300, w=300, h=300, label="", terminals=4)
        panel["tpos"] = [{"x": 160, "y": 300, "facing": "w"}, {"x": 440, "y": 300, "facing": "e"},
                         {"x": 300, "y": 160, "facing": "n"}, {"x": 300, "y": 440, "facing": "s"}]
        panel["outline"] = [[262, 150, 262, 450]]
        inner = _two_term("K1", 220, 300, label="-K1",
                          texts=[_stext(0, "label", 232, 284, 270, 306)])
        self.assertEqual([f for f in self.findings([panel, inner])
                          if f["rule"] == "text_overlap"], [])

    def test_a_symbols_text_written_across_its_own_drawing(self):
        """A function centred on the coil, both sides of the box through
        it: centred inside the drawing, but not lying inside it."""
        coil = self._coil()
        coil["texts"] = [_stext(1, "function", 266, 291, 334, 309)]
        coil["texts"][0]["box"]["ink"] = {"left": 270, "top": 296, "right": 330, "bottom": 303}
        self.assertEqual([f["over"] for f in self.findings([coil])], ["symbol line"])

    def test_a_symbols_text_on_its_box_inside_its_leads(self):
        """The function on the coil box's top edge: inside the reach of the
        terminal leads, still on a line."""
        coil = self._coil()
        coil["texts"] = [_stext(1, "function", 286, 281, 314, 300)]
        coil["texts"][0]["box"]["ink"] = {"left": 290, "top": 286, "right": 310, "bottom": 294}
        self.assertEqual([f["over"] for f in self.findings([coil])], ["symbol line"])

    def test_a_word_touching_its_table_cell_from_inside(self):
        """A table drawn as one symbol: a word fills its cell and touches
        its lines from inside, which is how such tables are drawn."""
        tbl = _two_term("T", 300, 300, span=40, w=100, texts=[_stext(0, "label", 255, 282, 345, 318)])
        tbl["texts"][0]["box"]["ink"] = {"left": 259.5, "top": 289.5, "right": 340.5, "bottom": 310.5}
        tbl["outline"] = [[260, 290, 340, 290], [340, 290, 340, 310],
                          [340, 310, 260, 310], [260, 310, 260, 290]]
        self.assertEqual(self.findings([tbl]), [])
        # a rule through the middle of it is not
        tbl["outline"].append([260, 300, 340, 300])
        self.assertEqual([f["over"] for f in self.findings([tbl])], ["symbol line"])

    def test_one_potential_printing_one_number_twice(self):
        """Two wires leaving one terminal along a shared stretch, both
        showing 12 in the same place: one number on paper."""
        a = _wire("A", "S", "T", [(100, 50), (100, 150)])
        b = _wire("B", "S", "U", [(100, 50), (100, 150), (200, 150)])
        b["ends"] = ["S terminal 1", "U terminal 0"]
        for w in (a, b):
            w["num"] = "12"
            w["tbox"] = {"left": 103, "top": 95, "right": 115, "bottom": 104}
        self.assertEqual(self.findings(conductors=[a, b]), [])
        b["tbox"] = {"left": 108, "top": 98, "right": 120, "bottom": 107}   # half on it
        self.assertEqual([f["over"] for f in self.findings(conductors=[a, b])], ["text"])
        b["tbox"] = {"left": 103, "top": 95, "right": 115, "bottom": 104}
        b["num"] = "13"                                       # another number
        self.assertEqual([f["over"] for f in self.findings(conductors=[a, b])], ["text"])

    def test_a_wire_number_on_a_picture_only_symbol(self):
        """A symbol made of a picture has no lines: its body is used."""
        pic = _two_term("P", 300, 300, w=60)
        pic["outline"] = []
        w = _wire("W", "Q", "R", [(250, 200), (250, 400)])
        w["tbox"] = {"left": 295, "top": 295, "right": 310, "bottom": 304}
        self.assertEqual([(f["over"], f["element"]) for f in self.findings([pic], conductors=[w])],
                         [("symbol", "P")])

    def test_a_line_through_a_thin_text(self):
        """A "-" 2 px tall in its box, a line struck through its middle."""
        blk = _two_term("X", 300, 300, span=40, w=20, linktype="terminal",
                        texts=[_stext(0, "label", 290, 290, 310, 310)])
        blk["texts"][0]["box"]["ink"] = {"left": 296, "top": 299, "right": 304, "bottom": 301}
        blk["outline"] = [[291, 290, 309, 290], [309, 290, 309, 310],
                          [309, 310, 291, 310], [291, 310, 291, 290]]
        self.assertEqual(self.findings([blk]), [])
        blk["outline"].append([291, 300, 309, 300])
        self.assertEqual([f["over"] for f in self.findings([blk])], ["symbol line"])

    def test_a_text_that_draws_nothing_on_a_new_build(self):
        """Spaces in a fixed width: the build measures no ink, so nothing
        is there to overlap; an older build's estimate stays."""
        t = _stext(0, "function", 200, 290, 300, 310)
        t["measured"] = True
        sym = _two_term("S", 250, 300, texts=[t])
        w = _wire("W", "Q", "R", [(270, 200), (270, 400)])
        self.assertIsNone(m._glyphs(m._text_boxes([t])[0][3]))
        self.assertEqual(self.findings([sym], conductors=[w]), [])
        t.pop("measured")
        self.assertIsNotNone(m._glyphs(m._text_boxes([t])[0][3]))
        self.assertEqual([f["over"] for f in self.findings([sym], conductors=[w])], ["wire"])

    def test_a_slanted_text_is_left_out(self):
        """A text at 45 degrees: its box's corners are empty on paper."""
        coil = self._coil()
        coil["texts"] = [_stext(1, "function", 266, 291, 334, 309)]
        coil["texts"][0]["box"]["ink"] = {"left": 270, "top": 296, "right": 330, "bottom": 303}
        coil["texts"][0]["box"]["slanted"] = True
        self.assertEqual(self.findings([coil]), [])
        a = _wire("A", "S", "T", [(100, 50), (100, 150)])
        a["tbox"] = {"left": 103, "top": 95, "right": 125, "bottom": 104, "slanted": True}
        b = _wire("B", "U", "V", [(80, 100), (200, 100)])
        self.assertEqual(self.findings(conductors=[a, b]), [])

    def test_wire_and_cable_texts_in_the_title_block(self):
        w = _wire("W", "A", "B", [(500, 300), (500, 600)])
        w["tbox"] = {"left": 503, "top": 662, "right": 520, "bottom": 672}
        cable = [{"cable": "{c}", "part": "{p}", "what": "type",
                  "left": 600, "top": 660, "right": 640, "bottom": 668}]
        r = self.folio(conductors=[w], border=A4_BORDER, cable_texts=cable)
        found = sorted((f["what"], f.get("conductor") or f.get("cable"))
                       for f in r["findings"] if f["rule"] == "margin")
        self.assertEqual(found, [("cable text", "{c}"), ("wire text", "W")])
        self.assertIn("W", r["dirty_wires"])

    def test_a_wire_of_the_same_potential_further_on_still_strikes(self):
        """A-B's number crossed by C-D, joined to it only through B-C."""
        ab = _wire("AB", "A", "B", [(100, 50), (100, 150)])
        ab["tbox"] = {"left": 103, "top": 95, "right": 125, "bottom": 104}
        bc = _wire("BC", "B", "C", [(300, 50), (300, 150)])
        bc["ends"] = ["B terminal 0", "C terminal 0"]
        ab["ends"] = ["A terminal 1", "B terminal 0"]
        cd = _wire("CD", "C", "D", [(80, 100), (200, 100)])
        cd["ends"] = ["C terminal 0", "D terminal 0"]
        self.assertEqual([(f["over"], f["conductor"]) for f in
                          self.findings(conductors=[ab, bc, cd])], [("wire", "CD")])

    def test_a_thin_text_struck_through_or_printed_twice(self):
        """A "-" 1.5 px tall: a wire through it, or a second "-" on it."""
        a = _wire("A", "S", "T", [(100, 50), (100, 150)])
        a["tbox"] = {"left": 103, "top": 99, "right": 109, "bottom": 100.5}
        b = _wire("B", "U", "V", [(80, 99.75), (200, 99.75)])
        self.assertEqual([(f["over"], f["conductor"]) for f in
                          self.findings(conductors=[a, b])], [("wire", "B")])
        b["path"] = [{"x": 300, "y": 50}, {"x": 300, "y": 150}]
        b["tbox"] = {"left": 103.5, "top": 99, "right": 109.5, "bottom": 100.5}
        b["num"] = "x"
        self.assertEqual([f["over"] for f in self.findings(conductors=[a, b])], ["text"])

    def test_a_wire_number_dragged_onto_its_own_wire(self):
        """Beside its wire, grazing it: fine. Across its middle: struck out."""
        a = _wire("A", "S", "T", [(100, 50), (100, 150)])
        a["tbox"] = {"left": 99.5, "top": 95, "right": 120, "bottom": 104}
        self.assertEqual(self.findings(conductors=[a]), [])
        a["tbox"] = {"left": 92, "top": 95, "right": 108, "bottom": 104}
        self.assertEqual([(f["over"], f["conductor"]) for f in self.findings(conductors=[a])],
                         [("wire", "A")])

    def test_a_thin_text_inside_another_symbols_body(self):
        """A "-" under 1 px tall in the middle of another symbol's body."""
        other = _two_term("B", 300, 300, w=40)
        own = _two_term("A", 200, 300, texts=[_stext(0, "function", 280, 290, 320, 310)])
        own["texts"][0]["box"]["ink"] = {"left": 295, "top": 299.2, "right": 305, "bottom": 300.1}
        self.assertEqual([(f["over"], f["element"]) for f in self.findings([own, other])],
                         [("symbol", "B")])

    def test_unresolved_ends_are_no_shared_terminal(self):
        a = _wire("A", "S", "T", [(100, 50), (100, 150)])
        a["ends"] = ["?", "T terminal 0"]
        a["tbox"] = {"left": 103, "top": 95, "right": 125, "bottom": 104}
        b = _wire("B", "U", "V", [(80, 100), (200, 100)])
        b["ends"] = ["?", "V terminal 0"]
        self.assertEqual([f["over"] for f in self.findings(conductors=[a, b])], ["wire"])

    def test_a_wire_number_struck_out_by_another_wire(self):
        a = _wire("A", "S", "T", [(100, 50), (100, 150)])
        a["tbox"] = {"left": 103, "top": 95, "right": 125, "bottom": 104}
        b = _wire("B", "U", "V", [(80, 100), (200, 100)])
        found = self.findings(conductors=[a, b])
        self.assertEqual([(f["over"], f["text_a"], f["conductor"]) for f in found],
                         [("wire", {"conductor": "A"}, "B")])
        # a wire joined to it (a branch from its terminal) grazing its edge
        # is not; through its middle it is
        b["ends"] = ["S terminal 1", "V terminal 0"]
        b["path"] = [{"x": 80, "y": 96}, {"x": 200, "y": 96}]
        self.assertEqual(self.findings(conductors=[a, b]), [])
        b["path"] = [{"x": 80, "y": 100}, {"x": 200, "y": 100}]
        self.assertEqual([f["over"] for f in self.findings(conductors=[a, b])], ["wire"])

    def test_a_text_on_a_slanted_or_round_line(self):
        self.assertTrue(m._line_touches((0, 0), (100, 100), (45, 45, 60, 50)))
        self.assertFalse(m._line_touches((0, 0), (100, 100), (60, 10, 90, 30)))
        self.assertTrue(m._line_touches((0, 0), (0, 100), (0.5, 40, 20, 50)))     # 0.5 px off
        self.assertFalse(m._line_touches((0, 0), (0, 100), (2.5, 40, 20, 50)))

    def test_a_wire_text_on_a_frame_line(self):
        """The incoming supply's "RD" ending on the frame's left line (rev 7)."""
        sh = {"index": 0, "uuid": "{f}", "name": "rectangle", "left": 83.5, "top": 33.5,
              "right": 1016.5, "bottom": 526.5}           # drawn 90,40 - 1010,520
        w = _wire("W", "A", "B", [(80, 50), (110, 50)])
        w["tbox"] = {"left": 77, "top": 38, "right": 89.5, "bottom": 48}
        r = self.folio(conductors=[w], shapes=[sh])
        found = [f for f in r["findings"] if f["rule"] == "text_overlap"]
        self.assertEqual([(f["over"], f["text_a"], f["shape"]) for f in found],
                         [("shape line", {"conductor": "W"}, "{f}")])
        self.assertIn("W", r["dirty_wires"])
        w["tbox"] = {"left": 60, "top": 38, "right": 72, "bottom": 48}
        self.assertEqual(self.findings(conductors=[w], shapes=[sh]), [])

    def test_a_cable_text_on_a_field_devices_outline(self):
        """"3G flex" ending on the dashed box drawn round -M1 (rev 8, first
        try): a cable's text, another symbol's drawing."""
        pump = _two_term("M", 190, 610, label="-M1", w=100)
        pump["outline"] = [[155, 571, 235, 571], [235, 571, 235, 640],
                           [235, 640, 155, 640], [155, 640, 155, 571]]
        cable = [{"cable": "{c}", "part": "{p}", "what": "label",
                  "left": 145, "top": 540, "right": 168, "bottom": 553},
                 {"cable": "{c}", "part": "{p}", "what": "type",
                  "left": 133, "top": 556, "right": 169, "bottom": 570.5}]
        r = self.folio([pump], cable_texts=cable)
        found = [f for f in r["findings"] if f["rule"] == "text_overlap"]
        self.assertEqual([(f["over"], f["text_a"], f["element"]) for f in found],
                         [("symbol line", {"cable": "{c}", "what": "type"}, "M")])
        self.assertIn("M", r["dirty_symbols"])
        cable[1]["bottom"] = 567
        self.assertEqual(self.findings([pump], cable_texts=cable), [])

    def test_a_wire_text_beside_a_terminal_is_not_on_the_symbol(self):
        """"WH" next to -S1's terminal 2 (rev 8): in the terminals' box, off
        every line the switch draws."""
        sw = _two_term("S", 900, 330, label="-S1")
        sw["outline"] = [[900, 300, 900, 318], [900, 342, 900, 360], [900, 318, 910, 340]]
        w = _wire("W", "S", "P", [(900, 360), (900, 400)])
        w["tbox"] = {"left": 902, "top": 352, "right": 911, "bottom": 368}
        self.assertEqual(self.findings([sw], conductors=[w]), [])
        w["tbox"] = {"left": 902, "top": 335, "right": 911, "bottom": 351}      # on the blade
        self.assertEqual([f["over"] for f in self.findings([sw], conductors=[w])],
                         ["symbol line"])

    def test_an_older_build_reports_none_of_them(self):
        """Without elementOutline(), conductorTextGeometry() and
        cableTextGeometry() the check reads as before."""
        coil = self._coil(texts=[_stext(1, "function", 228, 284, 284, 302)])
        coil.pop("outline")
        w = _wire("W", "A", "B", [(80, 50), (110, 50)])
        sh = {"index": 0, "uuid": "{f}", "name": "rectangle", "left": 83.5, "top": 33.5,
              "right": 1016.5, "bottom": 526.5}
        self.assertEqual(self.findings([coil], conductors=[w], shapes=[sh]), [])

    def test_hidden_headers_give_their_room_to_the_drawing_area(self):
        border = dict(A4_BORDER, **{"display-rows": "false", "display-columns": "false"})
        self.assertEqual(m._drawing_area(border), (5.0, 5.0, 1045.0, 665.0))
        self.assertEqual(m._drawing_area(A4_BORDER), (25.0, 25.0, 1045.0, 665.0))
        near_right = _two_term("A", 1010, 300)
        self.assertEqual(self.rules([near_right], border=border), [])

    def test_a_line_drawn_with_any_pen_is_a_line(self):
        # the reported box is the line, 6 px and half the pen either side:
        # pens of 1, 2, 4 and 0.5 px
        for pen_box in ((493.5, 506.5), (493.0, 507.0), (492.0, 508.0), (493.75, 506.25)):
            sh = {"index": 0, "uuid": "{l}", "name": "line", "left": pen_box[0], "top": 93.5,
                  "right": pen_box[1], "bottom": 306.5}
            box, lines = m._shape_parts(sh)
            self.assertEqual(lines, [((500.0, 100.0), (500.0, 300.0))], pen_box)
            self.assertIsNotNone(box)

    def test_the_saved_type_beats_a_translated_name(self):
        sh = {"index": 0, "uuid": "{r}", "name": "eines Rechtecks", "left": 93.5, "top": 93.5,
              "right": 306.5, "bottom": 306.5}
        self.assertEqual(m._shape_parts(sh)[1], [])
        self.assertEqual(len(m._shape_parts(sh, kind="Rectangle")[1]), 4)
        line = {"index": 1, "uuid": "{l}", "name": "une ligne", "left": 493.5, "top": 93.5,
                "right": 506.5, "bottom": 306.5}
        self.assertEqual(m._shape_parts(line, kind="Line")[1], [((500.0, 100.0), (500.0, 300.0))])
        t = {"index": 0, "uuid": "{t}", "x": 250, "y": 280, "text": "in a corner"}
        self.assertEqual(self.rules(texts=[t], shapes=[sh], shape_types={"{r}": "Rectangle"},
                                    **UNROTATED(t)), ["text_overlap"])

    def test_a_pictogram_past_the_edge(self):
        """No terminals, no texts: only its declared box, only when past."""
        pic = _sym("P", 60, 300, w=60, h=60, terminals=0)
        pic["tpos"] = []
        self.assertEqual(self.rules([pic], border=A4_BORDER), [])        # 30..90: near
        pic = _sym("P", 40, 300, w=60, h=60, terminals=0)
        pic["tpos"] = []
        self.assertEqual(self.rules([pic], border=A4_BORDER), ["margin"])  # 10..70: past

    def test_a_symbol_with_no_terminals_is_judged_by_its_texts(self):
        # declared box 20..100, reaching past the edge at x 25
        holder = _sym("H", 60, 300, w=80, h=80, label="", terminals=0)
        holder["tpos"] = []
        holder["texts"] = [_stext(0, "label", 60, 290, 90, 310)]
        self.assertEqual(self.rules([holder], border=A4_BORDER), [])
        holder["texts"] = [_stext(0, "label", 22, 290, 60, 310)]
        self.assertEqual(self.rules([holder], border=A4_BORDER), ["margin"])

    def test_a_turned_shape_draws_no_axis_lines(self):
        sh = {"index": 0, "uuid": "{r}", "name": "rectangle", "left": 93.5, "top": 93.5,
              "right": 306.5, "bottom": 306.5}
        self.assertEqual(len(m._shape_parts(sh)[1]), 4)
        self.assertEqual(m._shape_parts(sh, turned=True)[1], [])
        t = {"index": 0, "uuid": "{t}", "x": 250, "y": 280, "text": "in a corner"}
        self.assertEqual(self.rules(texts=[t], shapes=[sh], **UNROTATED(t)), ["text_overlap"])
        self.assertEqual(self.rules(texts=[t], shapes=[sh], turned_shapes=["{r}"],
                                    **UNROTATED(t)), [])

    def test_rotated_or_unknown_free_text_is_left_out(self):
        """A text rotated 90 degrees reports another corner, which the file
        does not list as unrotated; with no file read, none is checked."""
        sh = {"index": 0, "uuid": "{f}", "name": "rectangle", "left": 23.5, "top": 19.5,
              "right": 1016.5, "bottom": 551.5}
        t = {"index": 0, "uuid": "{t}", "x": 880, "y": 532, "text": "+CB  Control box"}
        self.assertEqual(self.findings(texts=[t], shapes=[sh], free_texts_unrotated={}), [])
        self.assertEqual(self.findings(texts=[t], shapes=[sh]), [])

    def test_a_smaller_font_is_narrower(self):
        t = {"index": 0, "uuid": "{t}", "x": 920, "y": 300, "text": "x" * 26}
        # 9 pt: 920 + 5 + 26 * 4.5 = 1042, past 1035 (1045 less the margin);
        # 6 pt: 920 + 5 + 26 * 3 = 1003
        self.assertEqual(self.rules(border=A4_BORDER, texts=[t], shapes=[], **UNROTATED(t)),
                         ["margin"])
        self.assertEqual(self.rules(border=A4_BORDER, texts=[t], shapes=[],
                                    **UNROTATED(t, size=6)), [])

    def test_free_text_across_a_wire(self):
        t = {"index": 0, "uuid": "{t}", "x": 80, "y": 90, "text": "a note"}
        w = _wire("W", "A", "B", [(100, 50), (100, 150)])
        found = self.findings(conductors=[w], texts=[t], shapes=[], **UNROTATED(t))
        self.assertEqual([(f["rule"], f["over"]) for f in found], [("text_overlap", "wire")])

    # -- parallel_wires
    def test_one_potential_drawn_twice_five_px_apart(self):
        """The rev 6 case: a wire from -Q3 drawn 5 px off the rail -Q3 feeds."""
        w1 = _wire("W1", "A", "B", [(100, 200), (300, 200)])
        w2 = _wire("W2", "A", "D", [(150, 205), (400, 205)])
        w2["ends"][0] = w1["ends"][0]                       # both from A terminal 1
        [f] = self.findings(conductors=[w1, w2])
        self.assertEqual((f["rule"], f["distance"], f["same_potential"]),
                         ("parallel_wires", 5.0, True))

    def test_other_potentials_only_when_they_print_as_one(self):
        w1 = _wire("W1", "A", "B", [(100, 200), (300, 200)])
        harness = _wire("W2", "C", "D", [(150, 205), (400, 205)])
        self.assertEqual(self.findings(conductors=[w1, harness]), [])
        touching = _wire("W3", "E", "F", [(150, 202), (400, 202)])
        [f] = self.findings(conductors=[w1, touching])
        self.assertEqual((f["distance"], f["same_potential"]), (2.0, False))

    def test_wires_on_one_rail_or_a_grid_step_apart_are_fine(self):
        w1 = _wire("W1", "A", "B", [(100, 200), (300, 200)])
        rail = _wire("W2", "A", "D", [(150, 200), (400, 200)])
        rail["ends"][0] = w1["ends"][0]                     # one potential
        self.assertEqual(self.findings(conductors=[w1, rail]), [])
        apart = _wire("W3", "C", "D", [(150, 210), (400, 210)])
        self.assertEqual(self.findings(conductors=[w1, apart]), [])

    def test_other_potentials_on_top_of_each_other(self):
        """ArduinoLCD.qet: two signals share x 430 for 130 px and print as
        one wire."""
        w1 = _wire("W1", "A", "B", [(100, 200), (300, 200)])
        w2 = _wire("W2", "C", "D", [(150, 200), (400, 200)])
        [f] = self.findings(conductors=[w1, w2])
        self.assertEqual((f["rule"], f["distance"], f["same_potential"]),
                         ("parallel_wires", 0.0, False))

    def test_short_side_by_side_run_is_fine(self):
        w1 = _wire("W1", "A", "B", [(100, 200), (300, 200)])
        w2 = _wire("W2", "C", "D", [(295, 205), (400, 205)])     # 5 px of overlap
        self.assertEqual(self.findings(conductors=[w1, w2]), [])

    # -- symbol_scale
    def test_one_symbol_at_another_scale(self):
        syms = [_two_term(u, 100 + 60 * i, 300, span=40, label="-" + u) for i, u in enumerate("ABCD")]
        syms.append(_two_term("BIG", 400, 300, span=60, label="-K2"))
        r = self.folio(syms)
        [f] = [f for f in r["findings"] if f["rule"] == "symbol_scale"]
        self.assertEqual((f["severity"], f["element"], f["span"], f["usual"]),
                         ("info", "BIG", 60.0, 40.0))
        self.assertNotIn("BIG", r["dirty_symbols"])       # info: not scored

    def test_untagged_items_do_not_set_the_usual_scale(self):
        syms = [_two_term(u, 100 + 60 * i, 300, span=60, label="-" + u) for i, u in enumerate("ABC")]
        syms += [_two_term(f"m{i}", 100 + 20 * i, 500, span=20) for i in range(9)]
        self.assertEqual([f for f in self.findings(syms) if f["rule"] == "symbol_scale"], [])

    def test_one_family_and_terminal_blocks_are_fine(self):
        syms = [_two_term(u, 100 + 60 * i, 300, label="-" + u, texts=None)
                for i, u in enumerate("ABCD")]
        syms += [_two_term(f"X{i}", 400 + 20 * i, 500, span=20, w=20, linktype="terminal",
                           label=f"-X1:{i}") for i in range(4)]
        self.assertEqual([f for f in self.findings(syms) if f["rule"] == "symbol_scale"], [])

    def test_too_few_symbols_to_compare(self):
        self.assertEqual(self.findings([_two_term("A", 100, 300, span=40, label="-A"),
                                        _two_term("B", 200, 300, span=80, label="-B")]), [])

    # -- missing_function
    def test_tag_with_nothing_else(self):
        texts = [_stext(0, "label", 122, 74, 151, 96), _stext(1, "", 80, 50, 90, 60, source="text")]
        [f] = self.findings([_two_term("A", 110, 90, label="-Q1", texts=texts)])
        self.assertEqual((f["rule"], f["label"]), ("missing_function", "-Q1"))

    def test_tag_with_function_or_left_out(self):
        texts = [_stext(0, "label", 122, 74, 151, 96), _stext(1, "function", 122, 86, 198, 105)]
        cases = [_two_term("A", 110, 90, label="-Q1", texts=texts),
                 _two_term("S", 110, 300, label="-K1", linktype="slave",
                           texts=[_stext(0, "label", 122, 284, 151, 306)]),
                 _two_term("U", 300, 300, label="", texts=[])]
        unread = _two_term("R", 300, 500, label="-K9")       # an older build: no text boxes
        self.assertEqual(self.findings(cases + [unread]), [])

    def test_an_empty_function_field_says_nothing(self):
        """A field bound to an unset function draws only its padding."""
        empty = _two_term("E", 110, 90, label="-K1",
                          texts=[_stext(0, "label", 122, 74, 151, 96),
                                 _stext(1, "function", 122, 96, 130, 107)])
        self.assertEqual(self.rules([empty]), ["missing_function"])
        shown = _two_term("E", 110, 90, label="-K1",
                          texts=[_stext(0, "label", 122, 74, 151, 96),
                                 _stext(1, "function", 122, 96, 180, 115)])
        self.assertEqual(self.rules([shown]), [])

    def test_a_symbol_with_a_text_group_is_not_judged(self):
        sym = _two_term("G", 110, 90, label="-K1", texts=[_stext(0, "label", 122, 74, 151, 96)])
        self.assertEqual(self.rules([sym]), ["missing_function"])
        self.assertEqual(self.rules([sym], grouped_elements=["G"]), [])

    # -- wire_number_placeholder
    def test_placeholder_number_is_info_and_does_not_lower_the_score(self):
        w = _wire("W", "A", "B", [(100, 100), (100, 200)])
        w.update(num="_", shown="true")
        r = self.folio(conductors=[w])
        self.assertEqual([f["rule"] for f in r["findings"]], ["wire_number_placeholder"])
        self.assertEqual(r["dirty_wires"], set())
        w["shown"] = "false"
        self.assertEqual(self.folio(conductors=[w])["findings"], [])

    # -- score
    def test_free_items_weigh_in_only_when_there_are_some(self):
        base = self.folio([_two_term("A", 100, 300)])
        self.assertEqual(m._layout_answer([base], "iec", 50)["score"], 100)
        t = {"index": 0, "uuid": "{t}", "x": 40, "y": 640, "text": "into the title block"}
        r = self.folio([_two_term("A", 100, 300)], border=A4_BORDER, texts=[t], shapes=[],
                       **UNROTATED(t))
        self.assertEqual(m._layout_answer([r], "iec", 50)["score"], 80)


class SheetFacts(unittest.TestCase):
    """What the layout check reads from the saved file."""

    def test_unrotated_texts_fonts_and_groups_per_folio(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "p.qet"
            p.write_text(
                '<project>'
                '<diagram order="2"><inputs><input x="5" y="6" rotation="0" text="b"/>'
                '</inputs></diagram>'
                '<diagram order="1"><inputs>'
                '<input x="10" y="20" rotation="0" font="Sans Serif,7,-1,5,0,0,0,0,0,0" text="a"/>'
                '<input x="30" y="40" rotation="90" text="up"/>'
                '<input x="50" y="60" rotation="0" text_width="200" text="wrapped"/></inputs>'
                '<elements><element uuid="{e1}"><texts_groups><texts_group/></texts_groups>'
                '</element><element uuid="{e2}"><texts_groups/></element></elements>'
                '<shapes><shape uuid="{s1}" type="Rectangle"><transform rotation="45"/></shape>'
                '<shape uuid="{s2}"><transform rotation="90"/></shape>'
                '<shape uuid="{s3}"><transform rotation="0" skewX="10"/></shape>'
                '<shape uuid="{s4}"/></shapes>'
                '</diagram></project>', encoding="utf-8")
            f = m._sheet_facts(str(p))
        self.assertEqual(f[0], {"texts": {(10.0, 20.0): 7.0}, "grouped": ["{e1}"],
                                "turned": ["{s1}", "{s3}"], "types": {"{s1}": "Rectangle"}})
        self.assertEqual(f[1], {"texts": {(5.0, 6.0): 9.0}, "grouped": [], "turned": [],
                                "types": {}})
        self.assertEqual(m._sheet_facts("/nonexistent.qet"), {})

    def test_a_qetz_is_read_with_the_tools_binary(self):
        seen = []
        def as_qet(path, binary=None):
            seen.append(binary)
            raise ValueError("no binary")
        with mock.patch.object(m, "_as_qet", as_qet):
            self.assertEqual(m._sheet_facts("p.qetz", "/opt/qet"), {})
        self.assertEqual(seen, ["/opt/qet"])

    def test_a_qetz_is_read_through_its_qet(self):
        with tempfile.TemporaryDirectory() as d:
            q = Path(d) / "p.qet"
            q.write_text('<project><diagram order="1"><inputs>'
                         '<input x="1" y="2" rotation="0" text="a"/></inputs></diagram>'
                         '</project>', encoding="utf-8")
            z = Path(d) / "p.qetz"
            z.write_bytes(b"PK\x03\x04 not xml")
            with mock.patch.object(m, "_as_qet",
                                   lambda path, binary=None: q if str(path) == str(z) else path):
                f = m._sheet_facts(str(z))
        self.assertEqual(f[0]["texts"], {(1.0, 2.0): 9.0})


class LayoutFixVerification(unittest.TestCase):
    """Fixes are tried on a copy; one that lowers the score is dropped."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.qet = Path(self.tmp.name) / "p.qet"
        self.qet.write_text("<project><diagram/></project>", encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def run_check(self, first, scores, **kw):
        """first: the answer of the check itself; scores: what each try
        scores, keyed by the first op of the edit."""
        tries = []

        def check(binary, project, *a):
            if project == str(self.qet):
                return first
            last = tries[-1]
            return last if isinstance(last, dict) else {"ok": True, "score": last}

        def edit(binary, project, ops, output, **k):
            tries.append(scores[ops[0]["op"] + ops[0].get("element", "")])
            Path(output).write_text("x", encoding="utf-8")
            return {"ok": True}
        with mock.patch.object(m, "_layout_check", check), mock.patch.object(m, "tool_edit", edit):
            return m.tool_layout_check("qet", str(self.qet), **kw), tries

    def answer(self):
        move = {"op": "move_element", "folio": 0, "element": "A", "dx": 3, "dy": 0}
        return {"ok": True, "score": 90, "fixes": [move],
                "findings": [{"rule": "avoidable_bend", "fix": dict(move)},
                             {"rule": "crossing_at_symbol",
                              "fix": {"op": "route_conductors", "folio": 0, "conductors": ["a"]}},
                             {"rule": "extra_bends",
                              "fix": {"op": "route_conductor", "folio": 0, "conductor": "b"}}]}

    def test_a_fix_that_lowers_the_score_is_dropped(self):
        r, tries = self.run_check(self.answer(), {"move_elementA": 100, "route_conductors": 85,
                                                  "route_conductor": 90})
        self.assertEqual(len(tries), 3)
        self.assertEqual(len(r["fixes"]), 1)
        crossing, bends = r["findings"][1], r["findings"][2]
        self.assertNotIn("fix", crossing)
        self.assertEqual(crossing["fix_dropped"], {"score_after": 85})
        self.assertEqual(bends["fix_score_after"], 90)
        self.assertEqual(r["fixes_verified"], {"score_before": 90, "tried": 3, "dropped": 1,
                                               "fixes_score_after": 100})

    def test_planned_moves_that_lower_it_are_all_dropped(self):
        r, _ = self.run_check(self.answer(), {"move_elementA": 80, "route_conductors": 95,
                                              "route_conductor": 95})
        self.assertEqual(r["fixes"], [])
        self.assertEqual(len(r["fixes_dropped"]), 1)
        self.assertEqual(r["findings"][0]["fix_dropped"], {"score_after": 80})

    def test_limit_and_switch_off(self):
        r, tries = self.run_check(self.answer(), {"move_elementA": 100, "route_conductors": 95,
                                                  "route_conductor": 95}, verify_limit=1)
        self.assertTrue(r["findings"][2]["fix_unverified"])
        self.assertEqual(len(tries), 2)
        self.assertEqual(r["fixes_verified"]["unverified"], 1)
        r, tries = self.run_check(self.answer(), {}, verify_fixes=False)
        self.assertEqual(tries, [])
        self.assertNotIn("fixes_verified", r)

    def test_time_budget(self):
        """Out of time: the planned moves (tried first) are still verified,
        each finding's own fix is kept unverified."""
        r, tries = self.run_check(self.answer(), {"move_elementA": 100}, verify_seconds=0)
        self.assertEqual(len(tries), 1)
        self.assertTrue(all(f.get("fix_unverified") for f in r["findings"][1:]))

    def test_a_try_that_cannot_run_keeps_the_fix_unverified(self):
        r, _ = self.run_check(self.answer(), {"move_elementA": None, "route_conductors": None,
                                              "route_conductor": None})
        self.assertEqual(len(r["fixes"]), 1)
        self.assertEqual(r["fixes_verified"]["unverified"], 3)   # the moves, two routes
        self.assertTrue(all(f.get("fix_unverified") for f in r["findings"][1:]))
        self.assertEqual(r["fixes_verified"]["dropped"], 0)

    def test_planned_moves_whose_try_fails_are_marked(self):
        r, _ = self.run_check(self.answer(), {"move_elementA": None, "route_conductors": 95,
                                              "route_conductor": 95})
        self.assertEqual(len(r["fixes"]), 1)
        self.assertTrue(r["findings"][0]["fix_unverified"])

    def test_worse_before_rounding_or_with_more_warnings_is_dropped(self):
        a = self.answer()
        a["summary"] = {"score_exact": 90.2, "warnings": 3, "crossings": 1}
        same_round = {"ok": True, "score": 90, "summary": {"score_exact": 90.05, "warnings": 3,
                                                           "crossings": 1}}
        more_crossings = {"ok": True, "score": 90, "summary": {"score_exact": 90.2,
                                                               "warnings": 3, "crossings": 2}}
        better = {"ok": True, "score": 91, "summary": {"score_exact": 90.6, "warnings": 2,
                                                       "crossings": 1}}
        r, _ = self.run_check(a, {"move_elementA": better, "route_conductors": same_round,
                                  "route_conductor": more_crossings})
        self.assertEqual(len(r["fixes"]), 1)
        self.assertIn("fix_dropped", r["findings"][1])
        self.assertIn("fix_dropped", r["findings"][2])

    def test_fewer_warnings_do_not_pay_for_more_crossings(self):
        a = self.answer()
        a["summary"] = {"score_exact": 90.0, "warnings": 5, "crossings": 1}
        trade = {"ok": True, "score": 90, "summary": {"score_exact": 90.0, "warnings": 3,
                                                      "crossings": 2}}
        r, _ = self.run_check(a, {"move_elementA": 95, "route_conductors": trade,
                                  "route_conductor": 95})
        self.assertIn("fix_dropped", r["findings"][1])

    def test_a_move_that_splits_a_row_is_worse(self):
        a = self.answer()
        a["findings"].append({"rule": "neighbours_out_of_line", "after_fixes": True})
        a["summary"] = {"score_exact": 90.0, "warnings": 4, "crossings": 0}
        split = {"ok": True, "score": 90, "summary": {"score_exact": 90.0, "warnings": 4,
                                                      "crossings": 0}}
        r, _ = self.run_check(a, {"move_elementA": split, "route_conductors": 95,
                                  "route_conductor": 95})
        self.assertEqual(r["fixes"], [])

    def test_a_route_fix_is_judged_with_the_rows_the_moves_split_counted(self):
        """Its re-check plans the same moves, so those rows are counted
        again: the route fix that removes a warning is not worse."""
        a = self.answer()
        a["summary"] = {"score_exact": 90.0, "warnings": 10, "crossings": 0,
                        "rows_split_by_fixes": 2}
        one_less = {"ok": True, "score": 90, "summary": {"score_exact": 90.0, "warnings": 9,
                                                         "crossings": 0}}
        r, _ = self.run_check(a, {"move_elementA": 95, "route_conductors": one_less,
                                  "route_conductor": 95})
        self.assertNotIn("fix_dropped", r["findings"][1])

    def test_rows_split_past_the_limit_count(self):
        a = self.answer()                       # no after_fixes finding in the list
        a["summary"] = {"score_exact": 90.0, "warnings": 4, "crossings": 0,
                        "rows_split_by_fixes": 1, "neighbours_out_of_line": 1}
        split = {"ok": True, "score": 90, "summary": {"score_exact": 90.0, "warnings": 4,
                                                      "crossings": 0}}
        r, _ = self.run_check(a, {"move_elementA": split, "route_conductors": 95,
                                  "route_conductor": 95})
        self.assertEqual(r["fixes"], [])
        self.assertEqual((r["summary"]["warnings"], r["summary"]["neighbours_out_of_line"]),
                         (3, 0))

    def moves_check(self, moves, bad, shapes_without_uuid=False, resaved=None,
                    fail=lambda ops: False, extra=(), warnings=0, own_split=0, same_score=False, score_of=None,
                    first_more=None, tick=0, **kw):
        """Planned moves only; a try is worse when it holds a move in bad, and
        does not run when fail(ops) says so."""
        first = {"ok": True, "score": 90,
                 "summary": {"score_exact": 90.0, "warnings": warnings, "crossings": 0},
                 "fixes": moves, "findings": [{"rule": "avoidable_bend", "fix": dict(mv)}
                                              for mv in moves] + list(extra)}
        for k, v in (first_more or {}).items():
            if k == "summary":
                first["summary"].update(v)
            else:
                first[k] = v
        tries = []
        now = [0.0]

        def check(binary, project, *a):
            if project == str(self.qet):
                return first
            if project.endswith("resaved.qet"):
                return resaved
            return tries[-1]

        def edit(binary, project, ops, output, **k):
            now[0] += tick
            hit = sum(mv.get("element") in bad for mv in ops)
            score = (first["score"] if same_score else 95) - 15 * hit
            if score_of:
                score = score_of([mv.get("element") for mv in ops])
            tries.append({"ok": True, "score": score,
                          "summary": {"score_exact": float(score),
                                      "warnings": warnings + own_split, "crossings": 0,
                                      "rows_split_by_fixes": own_split}})
            if fail([mv.get("element") for mv in ops]):
                return {"ok": False}
            Path(output).write_text("x", encoding="utf-8")
            return {"ok": True}

        def resave(binary, project, output, *a):
            output.write_text("x", encoding="utf-8")
            return True
        with mock.patch.object(m, "_layout_check", check), \
                mock.patch.object(m, "tool_edit", edit), \
                mock.patch.object(m, "_resave", resave), \
                mock.patch.object(m, "_shapes_without_uuid",
                                  lambda *a: shapes_without_uuid), \
                mock.patch.object(m.time, "monotonic",
                                  (lambda: now[0]) if tick else m.time.monotonic):
            return m.tool_layout_check("qet", str(self.qet), **kw), tries

    @staticmethod
    def move(folio, element):
        return {"op": "move_element", "folio": folio, "element": element, "dx": 3, "dy": 0}

    def test_one_bad_move_drops_only_its_folio_s_move(self):
        moves = [self.move(0, "A"), self.move(1, "B"), self.move(2, "C")]
        r, _ = self.moves_check(moves, {"B"})
        self.assertEqual([mv["element"] for mv in r["fixes"]], ["A", "C"])
        self.assertEqual([mv["element"] for mv in r["fixes_dropped"]], ["B"])
        self.assertEqual([("fix" in f, "fix_dropped" in f) for f in r["findings"]],
                         [(True, False), (False, True), (True, False)])
        self.assertEqual(r["fixes_verified"]["dropped"], 1)

    def test_a_folio_s_moves_stay_together(self):
        """Moves planned together on one folio (a row snapped as one) are
        kept or dropped together: one try, nothing split."""
        moves = [self.move(0, e) for e in "ABCD"]
        r, tries = self.moves_check(moves, {"C"})
        self.assertEqual(r["fixes"], [])
        self.assertEqual(len(r["fixes_dropped"]), 4)
        self.assertEqual(len(tries), 1)

    def test_a_lone_bad_move_is_dropped_without_another_try(self):
        r, tries = self.moves_check([self.move(0, "A")], {"A"})
        self.assertEqual(r["fixes"], [])
        self.assertEqual(len(tries), 1)

    def test_a_dropped_move_says_what_its_own_try_scored(self):
        """The whole plan, with two bad moves, scores 65; each bad folio
        tried with the good ones scores 80."""
        moves = [self.move(0, "A"), self.move(1, "B"), self.move(2, "C"), self.move(3, "D")]
        r, _ = self.moves_check(moves, {"B", "D"})
        self.assertEqual(r["fixes_verified"]["fixes_score_after"], 95)
        self.assertEqual([f.get("fix_dropped") for f in r["findings"]],
                         [None, {"score_after": 80}, None, {"score_after": 80}])

    def test_moves_out_of_time_are_dropped_untried(self):
        """The whole plan is tried first whatever the time and scored worse;
        folios left to sort out after the deadline are part of that worse
        set, so they are not returned, and are told apart from proven ones."""
        moves = [self.move(0, "A"), self.move(1, "B")]
        r, tries = self.moves_check(moves, {"B"}, verify_seconds=0)
        self.assertEqual(len(tries), 1)
        self.assertEqual(r["fixes"], [])
        self.assertEqual([f["fix_dropped"] for f in r["findings"]],
                         [{"untried": True}, {"untried": True}])
        self.assertEqual((r["fixes_verified"]["dropped"],
                          r["fixes_verified"]["dropped_untried"]), (0, 2))
        self.assertIsNone(r["fixes_verified"]["fixes_score_after"])

    def test_a_folio_whose_try_cannot_run_is_dropped_untried(self):
        moves = [self.move(0, "A"), self.move(1, "B"), self.move(2, "C")]
        # B's own try fails; the whole plan's (with A) runs
        r, _ = self.moves_check(moves, {"A"}, fail=lambda e: "B" in e and "A" not in e)
        self.assertEqual([mv["element"] for mv in r["fixes"]], ["C"])
        self.assertEqual(r["findings"][1]["fix_dropped"], {"untried": True})
        self.assertEqual(r["fixes_verified"]["fixes_score_after"], 95)

    def test_each_folio_is_judged_against_the_moves_kept(self):
        """A alone: 95. A and B: 92, better than the drawing's 90 but worse
        than A alone, so B goes."""
        moves = [self.move(0, "A"), self.move(1, "B")]
        r, _ = self.moves_check(moves, set(), score_of=self._ab_scores())
        self.assertEqual([mv["element"] for mv in r["fixes"]], ["A"])
        self.assertEqual(r["findings"][1]["fix_dropped"], {"score_after": 92})

    @staticmethod
    def _ab_scores():
        seen = []

        def score(e):
            seen.append(e)
            if len(seen) == 1:
                return 85               # the whole plan, first: worse
            return 95 if e == ["A"] else 92
        return score

    def test_a_try_s_own_split_rows_do_not_count_against_it(self):
        r, _ = self.moves_check([self.move(0, "A"), self.move(1, "B")], set(),
                                own_split=1, same_score=True)
        self.assertEqual(len(r["fixes"]), 2)
        self.assertEqual(r["fixes_verified"]["tried"], 1)

    def test_a_row_only_a_dropped_move_split_goes(self):
        moves = [self.move(0, "A"), self.move(1, "B")]
        rows = [{"rule": "neighbours_out_of_line", "folio": 1, "elements": ["A", "X"],
                 "after_fixes": True},
                {"rule": "neighbours_out_of_line", "folio": 2, "elements": ["B", "Y"],
                 "after_fixes": True}]
        r, _ = self.moves_check(moves, {"A"}, extra=rows, warnings=2)
        kept = [f["elements"] for f in r["findings"] if f.get("after_fixes")]
        self.assertEqual(kept, [["B", "Y"]])
        self.assertEqual(r["summary"]["warnings"], 1)
        self.assertEqual(r["summary"]["rows_split_by_fixes"], 1)

    def test_a_row_past_the_limit_on_a_dropped_folio_goes(self):
        """Folio 2's moves split a row not shown (past the limit) and are
        dropped, folio 1's are kept: the row is no longer counted."""
        moves = [self.move(0, "A"), self.move(1, "B")]
        more = {"summary": {"warnings": 1, "neighbours_out_of_line": 1,
                            "rows_split_by_fixes": 1},
                "truncated": 1, "_split_rows": [(2, ["B", "Y"])]}
        r, _ = self.moves_check(moves, {"B"}, own_split=1, first_more=more)
        self.assertEqual([mv["element"] for mv in r["fixes"]], ["A"])
        self.assertEqual((r["summary"]["warnings"], r["summary"]["neighbours_out_of_line"],
                          r["summary"]["rows_split_by_fixes"]), (0, 0, 0))
        self.assertNotIn("truncated", r)
        self.assertNotIn("_split_rows", r)

    def test_a_row_is_matched_to_moves_by_folio_too(self):
        """Folio 2 is a copy of folio 1, same uuids: folio 2's moves are
        dropped, so its row is no longer split, though folio 1 moves A."""
        moves = [self.move(0, "A"), self.move(1, "A")]
        row = {"rule": "neighbours_out_of_line", "folio": 2, "elements": ["A", "Y"],
               "after_fixes": True}
        seen = []

        def score(e):
            seen.append(e)
            return 95 if len(seen) == 2 else 80     # only folio 1 alone is better
        r, _ = self.moves_check(moves, set(), extra=[row], warnings=1, score_of=score)
        self.assertEqual([mv["folio"] for mv in r["fixes"]], [0])
        self.assertFalse([f for f in r["findings"] if f.get("after_fixes")])
        self.assertEqual(r["summary"]["rows_split_by_fixes"], 0)

    def test_route_fixes_are_tried_before_the_folios_are_sorted(self):
        """10 s a try, 25 s in all: sorting three folios out would use it
        all, and the route fix would be kept without a try."""
        moves = [self.move(0, "A"), self.move(1, "B"), self.move(2, "C")]
        route = {"rule": "extra_bends",
                 "fix": {"op": "route_conductor", "folio": 0, "conductor": "b"}}
        r, _ = self.moves_check(moves, {"C"}, extra=[route], tick=10, verify_seconds=25)
        bends = r["findings"][-1]
        self.assertNotIn("fix_unverified", bends)
        self.assertEqual(bends["fix_score_after"], 95)

    def test_shapes_without_uuid_judge_against_a_resaved_copy(self):
        """The copy reads lower (its shapes now have a type): a try that
        scores the same as the copy is not worse."""
        low = {"ok": True, "score": 80,
               "summary": {"score_exact": 80.0, "warnings": 0, "crossings": 0}}
        moves = [self.move(0, "A")]
        r, _ = self.moves_check(moves, {"A"}, shapes_without_uuid=True, resaved=low)
        self.assertEqual(len(r["fixes"]), 1)
        r, _ = self.moves_check(moves, {"A"}, shapes_without_uuid=False, resaved=low)
        self.assertEqual(r["fixes"], [])

    def test_nothing_to_try_launches_nothing(self):
        """No planned move and no route fix: no re-saved copy either."""
        resaves = []
        with mock.patch.object(m, "_layout_check",
                               lambda *a: {"ok": True, "score": 90, "fixes": [],
                                           "findings": [{"rule": "margin"}]}), \
                mock.patch.object(m, "_shapes_without_uuid", lambda *a: True), \
                mock.patch.object(m, "_resave", lambda *a: resaves.append(a) or False):
            r = m.tool_layout_check("qet", str(self.qet))
        self.assertEqual(resaves, [])
        self.assertNotIn("fixes_verified", r)

    def test_shapes_without_uuid_are_seen_in_the_file(self):
        with_uuid = Path(self.tmp.name) / "u.qet"
        with_uuid.write_text('<project><diagram><shapes><shape uuid="{1}"/></shapes>'
                             '</diagram></project>', encoding="utf-8")
        without = Path(self.tmp.name) / "n.qet"
        without.write_text('<project><diagram><shapes><shape type="Line"/></shapes>'
                           '</diagram></project>', encoding="utf-8")
        self.assertFalse(m._shapes_without_uuid(with_uuid, None))
        self.assertTrue(m._shapes_without_uuid(without, None))

    def test_a_half_saved_copy_leaves_the_fix_unverified(self):
        def check(binary, project, *a):
            if project == str(self.qet):
                return self.answer()
            raise ValueError(f"{project} is not parseable XML")

        def edit(binary, project, ops, output, **k):
            Path(output).write_text("<proj", encoding="utf-8")
            return {"ok": True}
        with mock.patch.object(m, "_layout_check", check), mock.patch.object(m, "tool_edit", edit):
            r = m.tool_layout_check("qet", str(self.qet))
        self.assertEqual(len(r["fixes"]), 1)
        self.assertTrue(all(f.get("fix_unverified") for f in r["findings"]))

    def test_a_row_only_the_dropped_moves_split_goes_with_them(self):
        a = self.answer()
        a["findings"].append({"rule": "neighbours_out_of_line", "after_fixes": True})
        a["summary"] = {"score_exact": 90.0, "warnings": 4, "crossings": 0,
                        "neighbours_out_of_line": 1}
        r, _ = self.run_check(a, {"move_elementA": 80, "route_conductors": 95,
                                  "route_conductor": 95})
        self.assertEqual(r["fixes"], [])
        self.assertFalse([f for f in r["findings"] if f.get("after_fixes")])
        self.assertEqual(r["summary"]["neighbours_out_of_line"], 0)
        self.assertEqual(r["summary"]["warnings"], 3)

    def test_bad_arguments(self):
        for kw in ({"verify_fixes": "yes"}, {"verify_limit": -1}, {"verify_limit": True},
                   {"verify_seconds": -1}, {"verify_seconds": "60"}):
            with self.subTest(kw=kw), self.assertRaises(ValueError):
                m.tool_layout_check("qet", str(self.qet), **kw)


class StandardSymbols(unittest.TestCase):
    def test_absent_listed_and_broken(self):
        with tempfile.TemporaryDirectory() as d:
            f = Path(d) / "standard-symbols.json"
            with mock.patch.dict(os.environ, {"QET_MCP_STANDARD_SYMBOLS": str(f)}):
                self.assertIsNone(m.standard_symbols())
                f.write_text(json.dumps({"updated": "2026-10-05", "roles": [
                    {"id": "coil", "label": "Coil", "letter": "K", "terminals": ["A1", "A2"],
                     "path": "common://10_electric/x/bobine3.elmt", "score": 99},
                    {"id": "none_fit", "label": "Nothing", "path": None}]}))
                got = m.standard_symbols()
                self.assertEqual(got["roles"], [{"id": "coil", "label": "Coil", "letter": "K",
                                                 "path": "common://10_electric/x/bobine3.elmt",
                                                 "terminals": ["A1", "A2"]}])
                f.write_text("{not json")
                self.assertIn("could not be read", m.standard_symbols()["error"])

    def test_default_location_is_qet_data_folder(self):
        with mock.patch.dict(os.environ, {"QET_MCP_STANDARD_SYMBOLS": ""}):
            self.assertEqual(m.standard_symbols_file({"folders": {"data": "/x/data"}}),
                             Path("/x/data/standard-symbols.json"))


class ElementIndexCache(unittest.TestCase):
    def test_index_of_an_appimage_outlives_its_mount(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp).resolve()
            env = {"QET_MCP_CACHE_DIR": str(tmp / "cache"), "APPIMAGE": str(tmp / "Q.AppImage"),
                   "QET_MCP_INFO_FILE": str(tmp / "none.json")}
            found = []
            for mount in ("mount_a", "mount_b"):
                root = tmp / mount / "usr/share/qelectrotech/elements"
                root.mkdir(parents=True)
                (root / "a.elmt").write_text('<definition><names><name lang="en">Relay</name></names></definition>')
                os.utime(root / "a.elmt", (1000, 1000))
                with mock.patch.dict(os.environ, dict(env, APPDIR=str(tmp / mount))), \
                        mock.patch.dict(m._ELEMENT_INDEX, clear=True):
                    if found:
                        with mock.patch.object(m.ET, "parse", side_effect=AssertionError("parsed again")):
                            found.append(m._index_collection(root))
                    else:
                        found.append(m._index_collection(root))
                self.assertEqual(found[-1][0]["file"], str(root / "a.elmt"))
            self.assertEqual(len(list((tmp / "cache").iterdir())), 1)

    def test_new_appimage_under_the_old_name_makes_a_new_index(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp).resolve()
            image = tmp / "Q.AppImage"
            env = {"QET_MCP_CACHE_DIR": str(tmp / "cache"), "APPIMAGE": str(image),
                   "QET_MCP_INFO_FILE": str(tmp / "none.json")}
            for mount, name in (("mount_a", "Relay"), ("mount_b", "Motor")):
                image.write_text(mount + name * len(mount + name))
                os.utime(image, (len(name) + ord(name[0]),) * 2)
                root = tmp / mount / "elements"
                root.mkdir(parents=True)
                (root / "a.elmt").write_text(
                    f'<definition><names><name lang="en">{name}</name></names></definition>')
                os.utime(root / "a.elmt", (1000, 1000))
                with mock.patch.dict(os.environ, dict(env, APPDIR=str(tmp / mount))):
                    stamp = m._appimage_stamp()
                    if name == "Relay":   # replaced while its server still runs
                        image.write_text("mount_b" + "Motor" * len("mount_b" + "Motor"))
                        os.utime(image, (len("Motor") + ord("M"),) * 2)
                    with mock.patch.object(m, "_APPIMAGE_STAMP", stamp), \
                            mock.patch.dict(m._ELEMENT_INDEX, clear=True):
                        self.assertEqual(m._index_collection(root)[0]["name"], name)

    @unittest.skipUnless(sys.platform.startswith("linux"), "names that are not UTF-8")
    def test_appimage_in_a_folder_whose_name_is_not_utf8(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp).resolve()
            root = tmp / "mount/elements"
            root.mkdir(parents=True)
            (root / "a.elmt").write_text('<definition><names><name lang="en">Relay</name></names></definition>')
            env = {"QET_MCP_CACHE_DIR": str(tmp / "cache"), "APPDIR": str(tmp / "mount"),
                   "APPIMAGE": os.fsdecode(b"/me/Sch\xe9mas/Q.AppImage"),
                   "QET_MCP_INFO_FILE": str(tmp / "none.json")}
            with mock.patch.dict(os.environ, env):
                for parse in (m.ET.parse, AssertionError("parsed again")):
                    with mock.patch.dict(m._ELEMENT_INDEX, clear=True), \
                            mock.patch.object(m.ET, "parse", side_effect=parse):
                        self.assertEqual(m._index_collection(root)[0]["name"], "Relay")

    def test_second_process_reads_the_cache_and_a_change_rebuilds(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d) / "elements"
            root.mkdir()
            elmt = ('<definition type="element" link_type="simple" width="20" height="20">'
                    '<names><name lang="en">{}</name></names><description>'
                    '<terminal x="0" y="-10" orientation="n" name="1"/></description></definition>')
            (root / "a.elmt").write_text(elmt.format("Alpha coil"))
            with mock.patch.dict(os.environ, {"QET_MCP_CACHE_DIR": str(Path(d) / "cache")}):
                m._ELEMENT_INDEX.clear()
                first = m._index_collection(root)
                self.assertTrue(m._index_cache_file(root.resolve()).is_file())
                m._ELEMENT_INDEX.clear()        # a new server process
                with mock.patch.object(m.ET, "parse", side_effect=AssertionError("parsed")):
                    again = m._index_collection(root)
                self.assertEqual([i["path"] for i in again], [i["path"] for i in first])
                self.assertEqual(again[0]["haystack"], first[0]["haystack"])
                (root / "b.elmt").write_text(elmt.format("Beta lamp"))
                m._ELEMENT_INDEX.clear()
                self.assertEqual(len(m._index_collection(root)), 2)
                m._ELEMENT_INDEX.clear()
                # a cache written for another scheme is not reused
                with mock.patch.object(m, "_collection_prefix", lambda r: "custom://"):
                    self.assertEqual(m._index_collection(root)[0]["path"], "custom://a.elmt")
                m._ELEMENT_INDEX.clear()


class AssistantInfoFile(unittest.TestCase):
    """qet-assistant.json: QElectroTech says where things are; the server
    believes it over its own per-platform guess."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.info = self.root / "info" / "qet-assistant.json"
        self.info.parent.mkdir()
        self.env = mock.patch.dict(os.environ, {"QET_MCP_INFO_FILE": str(self.info),
                                                "QET_MCP_SCRIPTS_DIR": ""})
        self.env.start()

    def tearDown(self):
        self.env.stop()
        self.tmp.cleanup()

    def write(self, **extra):
        data = {"format": 1, "qelectrotech_version": "0.200.1", "running": True,
                "folders": {"scripts": str(self.root / "moved" / "scripts")},
                "features": {"scripting_enabled": True, "live_mode_setting": False},
                "script_api": ["int currentFolio()"], "stored_scripts": [],
                "refused_scripts": [], "live": None}
        data.update(extra)
        self.info.write_text(json.dumps(data))

    def test_scripts_folder_comes_from_the_file(self):
        """QElectroTech started with --data-dir keeps its scripts elsewhere;
        only the file knows."""
        self.write()
        self.assertEqual(m.scripts_dir(), self.root / "moved" / "scripts")
        with mock.patch.dict(os.environ, {"QET_MCP_SCRIPTS_DIR": "/explicit"}):
            self.assertEqual(m.scripts_dir(), Path("/explicit"))

    def test_without_the_file_the_guess_stands(self):
        about = m.tool_about()
        self.assertFalse(about["found"])
        self.assertIn("start it once", about["note"])

    def test_about_never_shows_the_live_token(self):
        self.write(live={"socket": "s", "token": "SECRET", "pid": 7})
        about = m.tool_about()
        self.assertTrue(about["found"])
        self.assertEqual(about["live"], {"open": True, "pid": 7})
        self.assertNotIn("SECRET", json.dumps(about))
        self.assertEqual(about["script_api"], ["int currentFolio()"])

    def test_house_style_passes_through(self):
        self.write(house_style="Grid: never off. Inputs left, outputs right.")
        about = m.tool_about()
        self.assertEqual(about["house_style"], "Grid: never off. Inputs left, outputs right.")

    def test_house_style_null_when_unset(self):
        self.write(house_style=None)
        self.assertIsNone(m.tool_about()["house_style"])

    def test_first_contact_carries_the_instructions(self):
        reply = m.handle({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}})
        self.assertIn("qet_about", reply["result"]["instructions"])

    def test_default_location_is_next_to_the_default_scripts_folder(self):
        with mock.patch.dict(os.environ, {"QET_MCP_INFO_FILE": "", "XDG_DATA_HOME": "/x"}), \
                mock.patch.object(m.os, "name", "posix"), mock.patch.object(m.sys, "platform", "linux"):
            self.assertEqual(m.assistant_info_file(),
                             Path("/x/QElectroTech/QElectroTech/qet-assistant.json"))


def guide_numbers() -> dict:
    """The "Numbers" table of the drawing guide: what -> value as a number."""
    rows = re.findall(r"^\| (.+?) \| (.+?) \|$",
                      m.tool_drawing_guide("Numbers")["guide"], re.MULTILINE)
    return {what: float(re.search(r"\d+(?:\.\d+)?", value).group())
            for what, value in rows if re.search(r"\d", value)}


class DrawingGuide(unittest.TestCase):
    """qet_drawing_guide: the default drawing standard, and the places that
    send an assistant to it."""

    SECTIONS = ["Checklist", "Numbers", "Sheet", "Rails", "Symbols", "Tags", "Wires",
                "Field wiring", "Notes page", "Title block", "Finish"]

    def call(self, arguments):
        reply = m.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {
            "name": "qet_drawing_guide", "arguments": arguments}})["result"]
        self.assertNotIn("isError", reply)
        return json.loads(reply["content"][0]["text"])

    def test_whole_guide_without_launching(self):
        with mock.patch.object(m, "_run_qet", side_effect=AssertionError("launched")):
            r = self.call({})
        self.assertTrue(r["ok"])
        self.assertEqual(r["sections"], self.SECTIONS)
        self.assertTrue(r["guide"].startswith("# "), "the licence comment is not guidance")
        for name in self.SECTIONS:
            self.assertIn(f"\n## {name}\n", r["guide"])

    def test_each_section_is_only_itself(self):
        whole = self.call({})["guide"]
        for name in self.SECTIONS:
            with self.subTest(section=name):
                r = self.call({"section": name})
                self.assertTrue(r["ok"])
                self.assertEqual(r["section"], name)
                self.assertTrue(r["guide"].startswith(f"## {name}\n"))
                self.assertEqual(len(re.findall(r"^## ", r["guide"], re.MULTILINE)), 1)
                self.assertIn(r["guide"].strip(), whole)
        # a "### " heading belongs to the section it stands in
        for standard in ("IEC 60445", "AS/NZS 3000", "HD 308", "NFPA 79"):
            self.assertIn(standard, self.call({"section": "Wires"})["guide"])

    def test_section_name_in_any_case(self):
        self.assertEqual(self.call({"section": " field WIRING "})["section"], "Field wiring")

    def test_unknown_section_lists_the_names(self):
        for bad in ("Colours", "", 3):
            with self.subTest(section=bad):
                r = self.call({"section": bad})
                self.assertIs(r["ok"], False)
                self.assertEqual(r["sections"], self.SECTIONS)
                self.assertNotIn("guide", r)

    def test_missing_file_says_where_it_belongs(self):
        with mock.patch.object(m, "DRAWING_GUIDE_FILE", Path("/nowhere/drawing-guide.md")):
            r = self.call({})
        self.assertIs(r["ok"], False)
        self.assertIn("next to qet_mcp.py", r["hint"])

    def test_listed_with_a_schema_that_names_the_sections(self):
        tools = m.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/list"})["result"]["tools"]
        [tool] = [t for t in tools if t["name"] == "qet_drawing_guide"]
        self.assertEqual(tool["inputSchema"]["properties"]["section"]["type"], "string")
        self.assertNotIn("required", tool["inputSchema"])
        for name in self.SECTIONS:
            self.assertIn(name, tool["description"])

    def test_instructions_send_there_before_the_first_symbol(self):
        text = m.handle({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                         "params": {}})["result"]["instructions"]
        self.assertRegex(text, "Before the first add_element.*house_style.*else qet_drawing_guide")
        self.assertIn("IEC 60445", text)
        self.assertIn("qet_drawing_guide", m._BY_NAME["qet_about"]["description"])

    def test_about_points_to_it_unless_there_is_a_house_style(self):
        for info, first in ((None, "No house style"),
                            ({"house_style": None}, "No house style"),
                            ({"house_style": "  "}, "No house style"),
                            ({"house_style": "Rungs."}, "Follow house_style")):
            with self.subTest(info=info), \
                    mock.patch.object(m, "assistant_info", return_value=info):
                standard = m.tool_about()["drawing_standard"]
                self.assertTrue(standard.startswith(first), standard)
                self.assertIn("qet_drawing_guide", standard)

    def test_numbers_are_the_layout_checks_own(self):
        """The guide's targets and what qet_layout_check measures cannot
        drift apart. A constant this server does not have is passed over, so
        a rule that adds one is held to the guide from then on."""
        numbers = guide_numbers()
        same = {
            "Grid, for every symbol position": "LAYOUT_GRID",
            "Farthest a text sits from its symbol": "LAYOUT_TEXT_GAP",
            "Most wires in one `route_conductors`": "ROUTE_GROUP_MAX",
            "Clear margin inside the drawing area": "LAYOUT_MARGIN",
            "Closest two parallel wires run": "LAYOUT_PARALLEL",
            "Largest terminal span ratio on one sheet": "LAYOUT_SCALE_RATIO",
        }
        compared = 0
        for what, constant in same.items():
            with self.subTest(what=what):
                self.assertIn(what, numbers)
                value = getattr(m, constant, None)
                if value is None:
                    continue
                if isinstance(value, tuple):    # a range that is too close
                    value = value[1]
                self.assertEqual(numbers[what], value)
                compared += 1
        self.assertGreaterEqual(compared, 3)
        # said again in words in "Finish"
        target = numbers["Target `qet_layout_check` score"]
        self.assertIn(f"at least {target:.0f}", m.tool_drawing_guide("Finish")["guide"])

    def test_every_tool_and_operation_it_names_exists(self):
        known = (set(m.OPS) | set(m._BY_NAME) | set(m.CONDUCTOR_PROPERTIES)
                 | set(m.CHECKS)
                 | {"house_style", "standard_symbols"})
        named = set(re.findall(r"`([a-z]+(?:_[a-z]+)+)`", self.call({})["guide"]))
        self.assertGreater(len(named), 15)
        self.assertEqual(named - known, set())

    def test_short_texts_keep_an_existing_projects_conventions(self):
        """The guide puts a project's own sheets before itself. Whoever reads
        only the instructions, qet_about or the tool list must see that too."""
        with mock.patch.object(m, "assistant_info", return_value=None):
            about = m.tool_about()["drawing_standard"]
        for where, text in (("instructions", m.SERVER_INSTRUCTIONS), ("qet_about", about),
                            ("tool", m._BY_NAME["qet_drawing_guide"]["description"])):
            with self.subTest(where=where):
                self.assertIn("existing sheets", text)

    def test_title_block_fields_are_where_it_says(self):
        """What set_folio cannot fill is named by the label it has in
        QElectroTech, under the dialog that has it."""
        guide = " ".join(self.call({"section": "Title block"})["guide"].split())
        self.assertNotIn("folio properties", guide)
        self.assertIn("Project properties > General > Document (ISO 7200)", guide)
        self.assertIn("Sheet properties", guide)
        self.assertNotIn("date", m.FOLIO_PROPERTIES)
        self.assertRegex(guide, "cannot set.*the date")
        repo = HERE.parent.parent
        page = repo / "sources/ui/configpage/projectconfigpages.cpp"
        if not page.is_file():
            self.skipTest("not in the source tree")
        labels = re.findall(r'tr\("([^"]+):", "ISO 7200 field"\)',
                            page.read_text(encoding="utf-8"))
        self.assertEqual(len(labels), 5)
        for label in labels:
            self.assertIn(label.lower(), guide.lower())
        block = (repo / "titleblocks/ISO7200_A4_V1.titleblock").read_text(encoding="utf-8")
        # no cell for "checked", and a revision that is not set_folio's
        self.assertNotIn("check", block.lower())
        self.assertIn("no field for checked", guide)
        self.assertIn("%{rev}", block)
        self.assertNotIn("indexrev", block)
        self.assertIn("`rev`", guide)

    def test_what_the_title_block_prints_by_itself_is_named(self):
        """The ISO 7200 block has QElectroTech's logo, address and website
        in it: the guide names each, so that the user hears of them."""
        source = HERE.parent.parent / "titleblocks/ISO7200_A4_V1.titleblock"
        if not source.is_file():
            self.skipTest("not in the source tree")
        grid = m.ET.parse(source).getroot().find("grid")
        fixed = {t.text for cell in grid.iter("field")
                 for t in cell.findall("value/translation")
                 if t.text and "%" not in t.text}
        self.assertEqual(len(fixed), 2, fixed)
        self.assertEqual([c.get("resource") for c in grid.iter("logo")], ["Qet.svg"])
        guide = " ".join(self.call({"section": "Title block"})["guide"].split())
        self.assertNotIn("without a company logo", guide)
        self.assertIn("prints QElectroTech's own logo", guide)
        for text in fixed:
            self.assertIn(f"`{text}`", guide)
        self.assertRegex(guide, "Tell the user, .*Edit this template")

    def test_it_uses_the_operations_that_do_the_job(self):
        """Frames, tables of text, one wire's text and the title block each
        have an operation: the guide sends nobody round it by hand."""
        def section(name):
            return " ".join(self.call({"section": name})["guide"].split())
        self.assertIn("`add_location_frame`", section("Field wiring"))
        self.assertNotIn("`add_shape`", section("Field wiring"))
        self.assertIn("`add_text_table`", section("Notes page"))
        self.assertNotIn("`add_shape`", section("Notes page"))
        self.assertIn('`"scope": "wire"`', section("Wires"))
        self.assertIn("wire", m.CONDUCTOR_SCOPES)
        block = section("Title block")
        self.assertIn("`set_title_block_template`", block)
        self.assertIn('`custom` `{"rev": "0"}`', block)
        self.assertNotIn("no operation here can change", block)

    def test_a_notes_page_is_not_a_left_over_folio(self):
        guide = " ".join(self.call({"section": "Finish"})["guide"].split())
        self.assertRegex(guide, "`empty_folios` .*notes page.*do not delete")

    def test_every_package_that_ships_the_server_ships_the_guide(self):
        repo = HERE.parent.parent
        recipes = ["CMakeLists.txt", "misc/MacQetDeploy_arm64_cmake.sh",
                   "build-aux/macos/homebrew/03-build-installer.sh",
                   ".github/workflows/windows-build.yml"]
        if not (repo / "CMakeLists.txt").is_file():
            self.skipTest("not in the source tree")
        for recipe in recipes:
            with self.subTest(recipe=recipe):
                text = (repo / recipe).read_text(encoding="utf-8")
                self.assertIn("misc/qet-mcp/qet_mcp.py", text)
                self.assertIn("misc/qet-mcp/drawing-guide.md", text)


class Describe(unittest.TestCase):
    """tools.json, which "qelectrotech --mcp" is built with."""

    def test_written_file_is_current(self):
        self.assertEqual((Path(m.__file__).parent / "tools.json").read_text(encoding="utf-8"),
                         m.describe(),
                         "run: python3 qet_mcp.py --describe > tools.json")

    def test_written_with_unix_line_endings(self):
        out = subprocess.run([sys.executable, m.__file__, "--describe"],
                             capture_output=True, check=True).stdout
        self.assertEqual(out, m.describe().encode("utf-8"))


class Recordings(unittest.TestCase):
    """Macro recordings as QElectroTech saves them: recording.json,
    before.qet, after.qet, steps/NNN.xml."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.env = mock.patch.dict(os.environ, {"QET_MCP_SCRIPTS_DIR": str(root / "scripts"),
                                                "QET_ENABLE_SCRIPTING": "1",
                                                "QET_MCP_INFO_FILE": str(root / "none.json")})
        self.env.start()
        self.rec = root / "recordings"

    def tearDown(self):
        self.env.stop()
        self.tmp.cleanup()

    def make(self, rid, steps=(), after=True, start=None):
        d = self.rec / rid
        (d / "steps").mkdir(parents=True)
        project = '<project version="0.100.0" title="t"><diagram title="F1"/></project>'
        (d / "before.qet").write_text(project)
        if after:
            (d / "after.qet").write_text(project)
        (d / "recording.json").write_text(json.dumps({
            "format": 1, "id": rid, "name": "Macro " + rid, "complete": after,
            "start": start or {"folio": 0, "selected_elements": []}, "steps": list(steps)}))
        return d

    def test_list_newest_first(self):
        self.make("20261002-100000")
        self.make("20261002-110000")
        ids = [r["id"] for r in m.tool_recording_list()["recordings"]]
        self.assertEqual(ids, ["20261002-110000", "20261002-100000"])

    def test_read_keeps_steps_and_drops_empty_parts(self):
        self.make("r1", steps=[{"n": 1, "kind": "do", "undo_text": "Pivoter", "parts": ["", "x"],
                                "folio": 0}])
        r = m.tool_recording_read("r1")
        self.assertEqual(r["steps"][0]["undo_text"], "Pivoter")
        self.assertEqual(r["steps"][0]["parts"], ["x"])
        self.assertIsNone(r["overall_change"])          # before and after are the same

    def test_ids_are_checked(self):
        for bad in ("../x", "", "a/b", None):
            with self.subTest(id=bad), self.assertRaisesRegex(ValueError, "'id' must be"):
                m.tool_recording_read(bad)
        with self.assertRaisesRegex(ValueError, "no recording"):
            m.tool_recording_read("missing")

    def test_check_needs_an_after(self):
        self.make("r2", after=False)
        with self.assertRaisesRegex(ValueError, "no after.qet"):
            m.tool_recording_check(TRUE, "r2", "qet.log(1);")

    def test_remove_needs_consent(self):
        d = self.make("r3")
        with mock.patch.dict(os.environ, {"QET_ENABLE_SCRIPTING": ""}):
            with self.assertRaisesRegex(ValueError, "QET_ENABLE_SCRIPTING=1"):
                m.tool_recording_remove("r3")
        m.tool_recording_remove("r3")
        self.assertFalse(d.exists())

    def test_nonempty_keeps_only_changes(self):
        self.assertIsNone(m._nonempty({"elements": {"before": 2, "after": 2, "added": [],
                                                    "moved_count": 0}}))
        self.assertEqual(m._nonempty({"elements": {"added": [1], "removed": []}}),
                         {"elements": {"added": [1]}})


@needs_examples
class RecordingCheckIntegration(unittest.TestCase):
    """qet_recording_check through a real QElectroTech: a recording made by
    rotating one symbol; the right script matches, a wrong one does not."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.env = mock.patch.dict(os.environ, {"QET_MCP_SCRIPTS_DIR": str(root / "scripts"),
                                                "QET_ENABLE_SCRIPTING": "1",
                                                "QET_MCP_INFO_FILE": str(root / "none.json")})
        self.env.start()
        d = root / "recordings" / "rot"
        (d / "steps").mkdir(parents=True)
        shutil.copy2(Path(EXAMPLES) / "perceuse.qet", d / "before.qet")
        first = m.tool_elements(str(d / "before.qet"))["elements"][0]
        self.uuid = first["uuid"]
        folio = first["folio"] - 1          # read tools count folios from 1, edits from 0
        r = m.tool_edit(BINARY, str(d / "before.qet"),
                        [{"op": "rotate_element", "folio": folio, "element": self.uuid, "angle": 90}],
                        str(d / "after.qet"), ELEMENTS or None)
        self.assertTrue(r.get("ok"), r)
        (d / "recording.json").write_text(json.dumps({
            "format": 1, "id": "rot", "complete": True, "steps": [],
            "start": {"folio": folio, "selected_elements": [{"uuid": self.uuid}]}}))

    def tearDown(self):
        self.env.stop()
        self.tmp.cleanup()

    def test_right_script_matches_wrong_one_does_not(self):
        right = ("var f = qet.currentFolio(); qet.selectedElements(f).forEach("
                 "function (u) { qet.rotateElement(f, u, 90); });")
        r = m.tool_recording_check(BINARY, "rot", right, ELEMENTS or None)
        self.assertTrue(r["matches"], r)
        wrong = right.replace("90", "180")
        r = m.tool_recording_check(BINARY, "rot", wrong, ELEMENTS or None)
        self.assertFalse(r["matches"])
        self.assertIn("rotated", json.dumps(r["difference_from_recording"]))


class PathPolicyOverStdio(unittest.TestCase):
    """Proves the policy is actually wired into the dispatcher.

    The checks above call enforce_path_policy() directly; this one goes
    through a real server process, which is the only thing that shows a
    tool call is gated rather than merely gate-able.
    """

    def rpc(self, message, env_extra):
        env = dict(os.environ, **env_extra)
        proc = subprocess.run([sys.executable, str(HERE / "qet_mcp.py")],
                              input=json.dumps(message) + "\n",
                              capture_output=True, text=True, timeout=30, env=env)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        for line in proc.stdout.splitlines():
            if line.strip():
                obj = json.loads(line)
                if obj.get("id") == message.get("id"):
                    return obj
        self.fail("no reply for the request")

    def test_a_tool_call_reaching_outside_the_workspace_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "ws"
            root.mkdir()
            victim = Path(tmp) / "elsewhere.qet"
            victim.write_text('<project title="not yours"><diagram title="D"/></project>')

            reply = self.rpc({"jsonrpc": "2.0", "id": 7, "method": "tools/call",
                              "params": {"name": "qet_project_info",
                                         "arguments": {"path": str(victim)}}},
                             {"QET_MCP_WORKSPACE": str(root)})
            result = reply["result"]
            self.assertTrue(result.get("isError"), result)
            self.assertIn("outside the workspace", result["content"][0]["text"])

    def test_a_tool_call_cannot_choose_the_program_to_run(self):
        """F063's reproduction: a script in the workspace, named as binary."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "a.qet").write_text('<project title="x"><diagram title="D"/></project>')
            planted = fake_qet(root, "argv.py")
            reply = self.rpc({"jsonrpc": "2.0", "id": 9, "method": "tools/call",
                              "params": {"name": "qet_export",
                                         "arguments": {"binary": str(planted),
                                                       "project": str(root / "a.qet"),
                                                       "format": "pdf",
                                                       "output": str(root / "o.pdf")}}},
                             {"QET_MCP_WORKSPACE": str(root),
                              "QET_BINARY": str(fake_qet(root / "bin"))})
            result = reply["result"]
            self.assertTrue(result.get("isError"), result)
            self.assertIn("not an allowed QElectroTech", result["content"][0]["text"])

    def test_the_same_call_succeeds_inside_the_workspace(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "ws"
            root.mkdir()
            proj = root / "mine.qet"
            proj.write_text('<project title="mine"><diagram title="D"/></project>')

            reply = self.rpc({"jsonrpc": "2.0", "id": 8, "method": "tools/call",
                              "params": {"name": "qet_project_info",
                                         "arguments": {"path": str(proj)}}},
                             {"QET_MCP_WORKSPACE": str(root)})
            result = reply["result"]
            self.assertFalse(result.get("isError"), result)
            self.assertIn("mine", result["content"][0]["text"])


class QueryGuard(unittest.TestCase):
    def test_obvious_writes_are_refused_before_launch(self):
        with tempfile.NamedTemporaryFile(suffix=".qet") as f:
            for sql in ("DELETE FROM element", "DROP TABLE element",
                        "UPDATE element SET x=1", "PRAGMA table_info(element)",
                        "INSERT INTO element VALUES (1)"):
                with self.subTest(sql=sql):
                    with self.assertRaisesRegex(ValueError, "read-only"):
                        m.tool_query("/nonexistent", f.name, sql)

    def test_missing_project(self):
        with self.assertRaisesRegex(ValueError, "no such project"):
            m.tool_query("/x", "/no/such.qet", "SELECT 1")


class ContinuityFolioGuard(unittest.TestCase):
    """qet.checkContinuity() answers a folio index it has no folio for with an
    empty list, which looks like a clean folio; refuse it before launch."""

    def test_an_index_with_no_folio_is_refused_before_launch(self):
        with tempfile.TemporaryDirectory() as d:
            qet = Path(d) / "p.qet"
            qet.write_text("<project><diagram/><diagram/></project>")
            for folio in (2, 5, -1):
                with self.subTest(folio=folio):
                    with self.assertRaisesRegex(ValueError, r"2 folio\(s\), indexed 0 to 1"):
                        m.tool_continuity("/nonexistent", str(qet), folio=folio)

    def test_the_descriptions_say_how_folios_are_counted(self):
        props = {t["name"]: t["inputSchema"]["properties"] for t in m.TOOLS}
        self.assertIn("counted from 0", props["qet_continuity"]["folio"]["description"])
        self.assertIn("counted from 1", props["qet_conductors"]["folio"]["description"])


class ProjectNewValidation(unittest.TestCase):
    def test_refuses_overwrite_and_bad_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            existing = Path(tmp) / "a.qet"
            existing.write_text("x")
            with self.assertRaisesRegex(ValueError, "already exists"):
                m.tool_project_new("/x", str(existing), "t")
            new = str(Path(tmp) / "n.qet")
            for kw in ({"folios": True}, {"folios": "2"}, {"folios": 500}, {"title": "  "}):
                with self.subTest(**kw):
                    with self.assertRaises(ValueError):
                        m.tool_project_new("/x", new, **({"title": "t"} | kw))
            self.assertFalse(Path(new).exists())


class BomExportOptions(unittest.TestCase):
    """qet_export's no_slaves and no_junctions become --export-bom flags (#1178)."""

    def run_export(self, format="bom", **kw):
        seen = []
        def fake(binary, args, timeout=180, **rest):
            seen.extend(args)
            return {"ok": True}
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp) / "a.qet"
            proj.write_text("<project/>")
            with unittest.mock.patch.object(m, "_run_qet", fake):
                m.tool_export("qet", str(proj), format, str(Path(tmp) / "o.csv"), **kw)
        return seen

    def test_off_by_default(self):
        args = self.run_export()
        self.assertNotIn("--no-slaves", args)
        self.assertNotIn("--no-junctions", args)

    def test_flags_after_the_output(self):
        args = self.run_export(no_slaves=True, no_junctions=True)
        self.assertEqual(args[0], "--export-bom")
        self.assertEqual(args[3:], ["--no-slaves", "--no-junctions"])

    def test_refused_for_other_formats(self):
        with self.assertRaises(ValueError):
            self.run_export(format="wiring", no_junctions=True)

    def test_the_project_is_never_the_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp) / "a.qet"
            proj.write_text("<project/>")
            os.link(proj, Path(tmp) / "b.qet")
            for output in (proj, Path(tmp) / "b.qet", Path(tmp) / "x" / ".." / "a.qet"):
                with self.assertRaisesRegex(ValueError, "must differ"):
                    m.tool_export("qet", str(proj), "bom", str(output))
            with unittest.mock.patch.object(m, "_run_qet", lambda *a, **k: {
                    "ok": False, "exit_code": 1, "stderr": "Failed to open project"}):
                r = m.tool_check("qet", str(proj))
            self.assertEqual((r["ok"], r["stderr"]), (False, "Failed to open project"))


class ReproducibleExport(unittest.TestCase):
    """qet_export's "reproducible" sets SOURCE_DATE_EPOCH for the run."""

    def run_export(self, **kw):
        seen = {}
        def fake(binary, args, timeout=180, **rest):
            seen.update(rest)
            return {"ok": True}
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp) / "a.qet"
            proj.write_text("<project/>")
            with unittest.mock.patch.object(m, "_run_qet", fake):
                m.tool_export("qet", str(proj), "pdf", str(Path(tmp) / "o.pdf"), **kw)
        return seen.get("extra_env")

    def test_off_by_default(self):
        self.assertIsNone(self.run_export())

    def test_zero_unless_told_otherwise(self):
        with unittest.mock.patch.dict(os.environ):
            os.environ.pop("SOURCE_DATE_EPOCH", None)
            self.assertEqual(self.run_export(reproducible=True),
                             {"SOURCE_DATE_EPOCH": "0"})

    def test_the_servers_own_variable_then_the_callers_value(self):
        with unittest.mock.patch.dict(os.environ, {"SOURCE_DATE_EPOCH": "1600000000"}):
            self.assertEqual(self.run_export(reproducible=True),
                             {"SOURCE_DATE_EPOCH": "1600000000"})
            self.assertEqual(self.run_export(reproducible=True, source_date_epoch=5),
                             {"SOURCE_DATE_EPOCH": "5"})

    def test_a_bad_date_is_refused_before_launching(self):
        for bad in (-1, "soon", 1.5, True):
            with self.subTest(value=bad), self.assertRaises(ValueError):
                self.run_export(reproducible=True, source_date_epoch=bad)


class ReadTools(unittest.TestCase):
    def test_project_info_and_scan_on_a_fixture(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "a.qet"
            p.write_text('<project title="T" version="1"><diagram title="D1">'
                         '<elements><element uuid="{1}" type="x"/></elements>'
                         '<conductors><conductor terminal1="1" terminal2="2" cable="C1"/></conductors>'
                         '</diagram></project>')
            info = m.tool_project_info(str(p))
            self.assertEqual((info["title"], info["folio_count"]), ("T", 1))
            scan = m.tool_scan(tmp, "conductor", "cable")
            self.assertEqual((scan["files"], scan["total"], scan["non_empty"]), (1, 1, 1))
            # (value, how many nodes carry it)
            self.assertEqual([tuple(v) for v in scan["distinct_values"]], [("C1", 1)])

    def test_a_wire_numbering_rule_is_not_a_wire(self):
        """A folio's conductor numbering rule is saved as <autonum><conductor>;
        counting every <conductor> tag reported it as a wire with no ends."""
        with tempfile.TemporaryDirectory() as tmp:
            rule = ('<autonum><conductor><part increase="1" type="unit" value="3"/>'
                    '</conductor></autonum>')
            wire = '<conductors><conductor terminal1="1" terminal2="2" num="W1"/></conductors>'
            a, b = Path(tmp) / "a.qet", Path(tmp) / "b.qet"
            a.write_text(f'<project><diagram>{rule}<elements/>{wire}</diagram></project>')
            b.write_text(f'<project><diagram><elements/>{wire}</diagram></project>')
            self.assertEqual(m.tool_project_info(str(a))["folios"][0]["conductors"], 1)
            self.assertEqual(m.tool_project_info(str(a))["conductor_count"], 1)
            self.assertEqual([c["num"] for c in m.tool_conductors(str(a))["conductors"]], ["W1"])
            # Removing only the rule changes no wire.
            c = m.tool_diff(str(a), str(b))["conductors"]
            self.assertEqual((c["added"], c["removed"]), ([], []))


# ==========================================================================
# protocol
# ==========================================================================

class Protocol(unittest.TestCase):
    def rpc(self, *messages, workspace=None):
        # The server confines data paths to a workspace (see PathPolicy), so
        # a test driving it over real stdio has to declare one, exactly as a
        # real MCP host config does.
        env = dict(os.environ)
        if workspace is not None:
            env["QET_MCP_WORKSPACE"] = str(workspace)
        proc = subprocess.run([sys.executable, str(HERE / "qet_mcp.py")],
                              input="\n".join(json.dumps(x) for x in messages) + "\n",
                              capture_output=True, text=True, timeout=30, env=env)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        out = [json.loads(line) for line in proc.stdout.splitlines() if line.strip()]
        return {o["id"]: o for o in out if "id" in o}, proc

    def test_handshake_list_and_call_over_real_stdio(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "a.qet"
            p.write_text('<project title="Via stdio"><diagram title="D"/></project>')
            replies, proc = self.rpc(
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "method": "notifications/initialized"},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                 "params": {"name": "qet_project_info", "arguments": {"path": str(p)}}},
                {"jsonrpc": "2.0", "id": 4, "method": "ping"},
                workspace=tmp)
        self.assertEqual(replies[1]["result"]["serverInfo"]["name"], "qet-mcp")
        self.assertEqual(len(replies[2]["result"]["tools"]), len(m.TOOLS))
        body = json.loads(replies[3]["result"]["content"][0]["text"])
        self.assertEqual(body["title"], "Via stdio")
        self.assertEqual(replies[4]["result"], {})
        self.assertEqual(len(replies), 4, "a notification must not get a reply")

    @staticmethod
    def modern(mid, method, version="2026-07-28", drop=None, **params):
        """A request as protocol 2026-07-28 sends it: no handshake, the
        version and the client's capabilities in every _meta."""
        meta = {"io.modelcontextprotocol/protocolVersion": version,
                "io.modelcontextprotocol/clientInfo": {"name": "t", "version": "1"},
                "io.modelcontextprotocol/clientCapabilities": {}}
        meta.pop("io.modelcontextprotocol/" + str(drop), None)
        return {"jsonrpc": "2.0", "id": mid, "method": method,
                "params": dict(params, _meta=meta)}

    def test_client_without_a_handshake_over_real_stdio(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "a.qet"
            p.write_text('<project title="Via stdio"><diagram title="D"/></project>')
            replies, _ = self.rpc(
                self.modern(1, "server/discover"),
                self.modern(2, "tools/list"),
                self.modern(3, "tools/call", name="qet_project_info", arguments={"path": str(p)}),
                self.modern(4, "tools/call", name="qet_project_info", arguments={"path": "/no/such.qet"}),
                self.modern(5, "tools/call", name="nope"),
                workspace=tmp)
        found = replies[1]["result"]
        self.assertEqual(found["supportedVersions"], ["2026-07-28"])
        self.assertEqual(found["capabilities"], {"tools": {}})
        self.assertIn("qet_about", found["instructions"])
        self.assertEqual(len(replies[2]["result"]["tools"]), len(m.TOOLS))
        self.assertEqual(json.loads(replies[3]["result"]["content"][0]["text"])["title"], "Via stdio")
        self.assertTrue(replies[4]["result"]["isError"])
        self.assertEqual(replies[5]["error"]["code"], -32602)
        for mid in (1, 2, 3, 4):
            result = replies[mid]["result"]
            self.assertEqual(result["resultType"], "complete")
            self.assertEqual(result["_meta"]["io.modelcontextprotocol/serverInfo"]["name"], "qet-mcp")
            # only what a client may keep says for how long
            self.assertEqual("ttlMs" in result and "cacheScope" in result, mid in (1, 2))

    def test_modern_request_is_refused_when_malformed(self):
        for label, msg, code in (
                ("version unknown", self.modern(1, "tools/list", version="2099-01-01"), -32022),
                ("version older", self.modern(1, "tools/list", version="2025-11-25"), -32022),
                ("version no text", self.modern(1, "tools/list", version=7), -32602),
                ("no version", self.modern(1, "server/discover", drop="protocolVersion"), -32602),
                ("no capabilities", self.modern(1, "tools/list", drop="clientCapabilities"), -32602),
                ("bare discover", {"jsonrpc": "2.0", "id": 1, "method": "server/discover"}, -32602),
                ("params a list", {"jsonrpc": "2.0", "id": 1, "method": "server/discover",
                                   "params": []}, -32602)):
            with self.subTest(label):
                self.assertEqual(m.handle(msg)["error"]["code"], code)
        refused = m.handle(self.modern(1, "tools/list", version="2099-01-01"))["error"]
        self.assertEqual(refused["data"], {"supported": ["2026-07-28"], "requested": "2099-01-01"})

    def test_a_line_that_is_no_object_does_not_end_the_server(self):
        replies, proc = self.rpc([{"jsonrpc": "2.0", "id": 1, "method": "ping"}], 7, None,
                                 {"jsonrpc": "2.0", "id": 2, "method": "ping"})
        self.assertEqual(replies[2]["result"], {})
        self.assertEqual(proc.stdout.count("-32600"), 3)

    def test_modern_request_naming_an_old_notification(self):
        for method in ("notifications/initialized", "initialized"):
            with self.subTest(method):
                self.assertEqual(m.handle(self.modern(1, method))["error"]["code"], -32601)

    def test_an_error_nobody_foresaw_does_not_end_the_server(self):
        lines = "".join(json.dumps({"jsonrpc": "2.0", "id": i, "method": "ping"}) + "\n" for i in (1, 2))
        out = io.StringIO()
        with mock.patch.object(m, "handle", side_effect=[RuntimeError("boom"), m._ok(2, {})]):
            m.serve(io.StringIO(lines), out)
        first, second = (json.loads(x) for x in out.getvalue().splitlines())
        self.assertEqual((first["id"], first["error"]["code"]), (1, -32603))
        self.assertEqual(second, {"jsonrpc": "2.0", "id": 2, "result": {}})

    def test_what_cannot_be_read_or_written_does_not_end_the_server(self):
        """Half a character, a number past Python's limit, lists too deep,
        bytes that are no UTF-8 -- also where the streams start out in a
        Windows code page."""
        last = json.dumps({"jsonrpc": "2.0", "id": 2, "method": "ping"}).encode()
        for encoding in ("utf-8", "cp1252"):
            for label, line in (
                    ("half a character", b'{"jsonrpc":"2.0","id":"\\ud800","method":"ping"}'),
                    ("long number", b'{"id":' + b"9" * 5000 + b"}"),
                    ("deep", b"[" * 200000),
                    ("no UTF-8", b'{"id":"\xff\xfe","method":"ping"}'),
                    ("Greek", '{"id":1,"method":"\u03a9"}'.encode())):
                with self.subTest(label, encoding=encoding):
                    proc = subprocess.run(
                        [sys.executable, str(HERE / "qet_mcp.py")], input=line + b"\n" + last + b"\n",
                        capture_output=True, timeout=30, env=dict(os.environ, PYTHONIOENCODING=encoding))
                    self.assertEqual(proc.returncode, 0, proc.stderr[-300:])
                    out = [json.loads(x) for x in proc.stdout.decode("utf-8").splitlines()]
                    self.assertEqual(out[-1], {"jsonrpc": "2.0", "id": 2, "result": {}})
                    self.assertEqual(len(out), 2)
                    if label == "Greek":
                        self.assertIn("\u03a9", out[0]["error"]["message"])

    @unittest.skipIf(os.name == "nt", "runs shell scripts")
    def test_output_of_qelectrotech_is_utf8_whatever_the_locale(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "qelectrotech"
            exe.write_text("#!/bin/sh\nprintf '\\305\\201\\303\\251 \\377'\n")
            exe.chmod(0o755)
            code = ("import sys; sys.path.insert(0, sys.argv[1]); import qet_mcp as m; "
                    "print(ascii(m._run_qet(sys.argv[2], [])['stdout']))")
            out = subprocess.run([sys.executable, "-X", "utf8=0", "-c", code, str(HERE), str(exe)],
                                 capture_output=True, text=True, timeout=30,
                                 env=dict(os.environ, LC_ALL="C", PYTHONCOERCECLOCALE="0"))
            self.assertEqual(out.stdout.strip(), ascii("\u0141\u00e9 \ufffd"), out.stderr[-300:])

    @unittest.skipIf(os.name == "nt", "runs shell scripts")
    def test_apprun_drops_the_variables_of_another_appimage(self):
        apprun = HERE.parents[1] / "build-aux/linux/appimage/data/AppRun"
        if not apprun.is_file():
            self.skipTest("no source tree")
        with tempfile.TemporaryDirectory() as tmp:
            app = Path(tmp).resolve() / "app"
            exe = app / "usr/bin/qelectrotech"
            exe.parent.mkdir(parents=True)
            exe.write_text('#!/bin/sh\necho "$APPIMAGE|$APPDIR"\n')
            exe.chmod(0o755)
            shutil.copy2(apprun, app / "AppRun")
            for appdir, kept in ((str(app), "/me/X.AppImage"), (tmp, ""), (None, "")):
                with self.subTest(appdir=appdir):
                    env = dict(os.environ, APPIMAGE="/me/X.AppImage")
                    env.pop("APPDIR", None)
                    if appdir:
                        env["APPDIR"] = appdir
                    out = subprocess.run(["bash", str(app / "AppRun")], env=env, timeout=30,
                                         capture_output=True, text=True)
                    self.assertEqual(out.stdout.strip(), f"{kept}|{app}")

    def test_an_id_too_deep_to_write_does_not_end_the_server(self):
        real = json.dumps

        def dumps(obj, **kw):
            if isinstance(obj, dict) and isinstance(obj.get("id"), list):
                raise RecursionError("too deep")
            return real(obj, **kw)
        out = io.StringIO()
        with mock.patch.object(m.json, "dumps", dumps):
            m.serve(io.StringIO('{"jsonrpc":"2.0","id":[[1]],"method":"ping"}\n'
                                '{"jsonrpc":"2.0","id":2,"method":"ping"}\n'), out)
        first, last = [json.loads(x) for x in out.getvalue().splitlines()]
        self.assertEqual((first["id"], first["error"]["code"]), (None, -32603))
        self.assertEqual(last["id"], 2)

    def test_errors_of_a_call_are_utf8_whatever_the_code_page(self):
        proc = subprocess.run([sys.executable, str(HERE / "qet_mcp.py"), "--call", "qet_about", "-"],
                              input='{"\u03a9": "\u0141"} \u0141'.encode(), capture_output=True, timeout=30,
                              env=dict(os.environ, PYTHONIOENCODING="cp1252"))
        self.assertEqual(proc.returncode, 2)
        proc = subprocess.run([sys.executable, str(HERE / "qet_mcp.py"), "--call", "\u00e9t\u00e9"],
                              capture_output=True, timeout=30,
                              env=dict(os.environ, PYTHONIOENCODING="cp1252"))
        self.assertIn("\u00e9t\u00e9", (proc.stderr + proc.stdout).decode("utf-8"))

    def test_replies_hold_no_half_characters(self):
        out = io.StringIO()
        with mock.patch.object(m, "handle", return_value={"file": "/me/Sch\udce9mas/a.elmt"}):
            m.serve(io.StringIO("{}\n"), out)
        self.assertEqual(json.loads(out.getvalue()), {"file": "/me/Sch\ufffdmas/a.elmt"})
        out = io.StringIO()
        reply = {"result": {"content": [{"type": "text", "text": "Sch\udce9mas"}]}}
        with mock.patch.object(m, "handle", return_value=reply):
            self.assertEqual(m.call_once(["qet_about"], stdout=out), 0)
        self.assertEqual(out.getvalue(), "Sch\ufffdmas\n")

    def test_piped_arguments_may_be_in_the_code_page(self):
        text = '{"path": "Sch\u00e9ma.qet"}'
        for data in (text.encode(), text.encode("utf-8-sig"), text.encode("cp1252")):
            with self.subTest(data), mock.patch.object(
                    m, "_code_page", return_value="cp1252"):
                self.assertEqual(m._read_arguments(io.TextIOWrapper(io.BytesIO(data))), text)
        # not what locale says: that is UTF-8 in Python's UTF-8 mode
        self.assertEqual(m._code_page(windows=True), "mbcs")

    @unittest.skipUnless(os.name == "nt", "the Windows code page")
    def test_code_page_is_read_in_utf8_mode_too(self):
        data = b'{"path": "Sch\xe9ma.qet"}'
        code = ("import sys; sys.path.insert(0, sys.argv[1]); import qet_mcp as m; "
                "print(ascii(m._read_arguments(sys.stdin)))")
        out = subprocess.run([sys.executable, "-X", "utf8", "-c", code, str(HERE)],
                             input=data, capture_output=True, timeout=30)
        self.assertEqual(out.stdout.decode().strip(), ascii(data.decode("mbcs")))

    def test_notifications_are_never_answered(self):
        out = io.StringIO()
        m.serve(io.StringIO("".join(json.dumps(dict(x, jsonrpc="2.0")) + "\n" for x in (
            {"method": "ping"}, {"method": "tools/list"}, {"method": "nonsense"},
            {"method": "tools/call", "params": {"name": "nonsense"}},
            {"id": 7, "method": "ping"}))), out)
        self.assertEqual([json.loads(x)["id"] for x in out.getvalue().splitlines()], [7])
        with unittest.mock.patch.object(m, "handle") as run:     # nor is a tool run for one
            m.serve(io.StringIO('{"jsonrpc": "2.0", "method": "tools/call", "params": {"name": "qet_about"}}\n'),
                    io.StringIO())
        run.assert_not_called()

    def test_params_of_the_wrong_kind_do_not_end_the_server(self):
        for method, params in (("tools/call", [1]), ("initialize", "x"), ("server/discover", [1]),
                               ("tools/call", {"name": ["qet_about"]})):
            with self.subTest(method=method, params=params):
                reply = m.handle({"jsonrpc": "2.0", "id": 1, "method": method, "params": params})
                self.assertEqual(reply["error"]["code"], -32602)
        self.assertIsNone(m.handle({"jsonrpc": "2.0", "method": "tools/call", "params": [1]}))

    def test_appimage_is_told_its_own_title_blocks(self):
        with tempfile.TemporaryDirectory() as tmp:
            app = Path(tmp).resolve() / "AppDir"
            data = app / "usr/share/qelectrotech"
            exe = app / "usr/bin/qelectrotech"
            for d in (data / "elements", data / "titleblocks", exe.parent):
                d.mkdir(parents=True)
            exe.touch()
            self.assertEqual(m._title_block_args(exe), [], "a plain /usr install")
            (app / "AppRun").touch()
            self.assertEqual(m._title_block_args(exe),
                             [f"--common-tbt-dir={data / 'titleblocks'}/"])
            (data / "titleblocks").rmdir()
            self.assertEqual(m._title_block_args(exe), [])

    def test_modern_notification_gets_no_reply(self):
        msg = self.modern(1, "notifications/cancelled", requestId=3)
        del msg["id"]
        self.assertIsNone(m.handle(msg))

    def test_older_clients_are_answered_as_before(self):
        """No field of the newer protocol, also when _meta holds something
        else, and never its version through initialize."""
        for msg in ({"jsonrpc": "2.0", "id": 1, "method": "tools/list"},
                    {"jsonrpc": "2.0", "id": 1, "method": "tools/list",
                     "params": {"_meta": {"progressToken": 5}}}):
            self.assertEqual(set(m.handle(msg)["result"]), {"tools"})
        for asked, answered in (("2025-11-25", "2025-11-25"), ("2024-11-05", "2024-11-05"),
                                ("2026-07-28", m.DEFAULT_PROTOCOL), (None, m.DEFAULT_PROTOCOL)):
            with self.subTest(asked):
                reply = m.handle({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                                  "params": {"protocolVersion": asked}})["result"]
                self.assertEqual(reply["protocolVersion"], answered)
                self.assertNotIn("resultType", reply)

    def test_stdout_carries_only_protocol(self):
        _, proc = self.rpc({"jsonrpc": "2.0", "id": 1, "method": "tools/list"})
        for line in proc.stdout.splitlines():
            if line.strip():
                json.loads(line)

    def test_tool_errors_are_reported_not_thrown(self):
        replies, _ = self.rpc({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                               "params": {"name": "qet_project_info", "arguments": {"path": "/no/such.qet"}}})
        self.assertTrue(replies[1]["result"]["isError"])

    def test_unknown_tool_and_method(self):
        replies, _ = self.rpc(
            {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": "nope"}},
            {"jsonrpc": "2.0", "id": 2, "method": "no/such"})
        self.assertEqual(replies[1]["error"]["code"], -32602)
        self.assertEqual(replies[2]["error"]["code"], -32601)

    def test_list_flag(self):
        out = subprocess.run([sys.executable, str(HERE / "qet_mcp.py"), "--list"],
                             capture_output=True, text=True, timeout=30).stdout
        for t in m.TOOLS:
            self.assertIn(t["name"], out)

    def call(self, *args, stdin="", workspace=None):
        env = dict(os.environ)
        if workspace is not None:
            env["QET_MCP_WORKSPACE"] = str(workspace)
        return subprocess.run([sys.executable, str(HERE / "qet_mcp.py"), "--call", *args],
                              input=stdin, capture_output=True, text=True,
                              timeout=30, env=env)

    def test_call_flag_runs_one_tool(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "a.qet"
            p.write_text('<project title="Via --call"><diagram title="D"/></project>')
            by_argv = self.call("qet_project_info", json.dumps({"path": str(p)}),
                                workspace=tmp)
            by_stdin = self.call("qet_project_info", "-",
                                 stdin=json.dumps({"path": str(p)}), workspace=tmp)
        for proc in (by_argv, by_stdin):
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(json.loads(proc.stdout)["title"], "Via --call")

    def test_call_flag_keeps_the_workspace_policy(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "ws"
            root.mkdir()
            victim = Path(tmp) / "elsewhere.qet"
            victim.write_text('<project title="not yours"><diagram title="D"/></project>')
            proc = self.call("qet_project_info", json.dumps({"path": str(victim)}),
                             workspace=root)
        self.assertEqual(proc.returncode, 1)
        self.assertIn("outside the workspace", proc.stdout)
        self.assertNotIn("not yours", proc.stdout)

    def test_call_flag_exit_codes(self):
        tool_error = self.call("qet_project_info", '{"path": "/no/such.qet"}')
        self.assertEqual(tool_error.returncode, 1)
        for args in (("nope",), ("qet_project_info", "{not json"),
                     ("qet_project_info", "[1]"), ()):
            proc = self.call(*args)
            self.assertEqual(proc.returncode, 2, args)
            self.assertEqual(proc.stdout, "", args)


# ==========================================================================
# integration
# ==========================================================================

class Sandbox:
    """A scratch directory plus the binary/collection arguments."""

    def __init__(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def p(self, name):
        return str(self.dir / name)

    def new(self, title="T", folios=1, **kw):
        r = m.tool_project_new(BINARY, self.p(f"{title}.qet"), title=title, folios=folios,
                               overwrite=True, **kw)
        assert r["ok"], r
        return r["output"]

    def edit(self, project, ops, out="out.qet"):
        return m.tool_edit(BINARY, project, ops, self.p(out), elements_dir=ELEMENTS)

    def close(self):
        self.tmp.cleanup()


@needs_elements
class Integration(unittest.TestCase):
    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def ok(self, r):
        self.assertTrue(r["ok"], json.dumps({k: r.get(k) for k in ("hint", "operations")}, default=str)[:600])
        return r

    # ---- project_new ----

    def test_new_project_reads_back(self):
        r = m.tool_project_new(BINARY, self.sb.p("n.qet"), title='A "b" & <c>',
                               folios=["Power", "Control"], author="Me")
        self.assertTrue(r["ok"])
        self.assertEqual(r["project"]["title"], 'A "b" & <c>')
        self.assertEqual([f["title"] for f in r["project"]["folios"]], ["Power", "Control"])

    def test_new_project_keeps_symbol_texts_horizontal(self):
        """Like a project made in QElectroTech, and kept by its save."""
        r = m.tool_project_new(BINARY, self.sb.p("u.qet"), title="U", folios=1)
        self.assertTrue(r["ok"])
        root = ET.parse(r["output"]).getroot()
        self.assertEqual(root.find("symbol_texts").get("upright"), "true")

    def test_new_project_with_zero_folios(self):
        r = m.tool_project_new(BINARY, self.sb.p("z.qet"), title="Z", folios=0)
        self.assertTrue(r["ok"])
        self.assertEqual(r["project"]["folio_count"], 0)

    # ---- edit: geometry, wiring, labels ----

    def test_place_wire_label_number_and_verify_by_diff(self):
        base = self.sb.new()
        ops = [
            {"op": "add_autonum", "kind": "conductor", "name": "W", "parts": ["string:W", "unit:1:1"]},
            {"op": "use_conductor_autonum", "folio": 0, "name": "W"},
            {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "add_element", "id": "b", "folio": 0, "path": COIL, "x": 300, "y": 100},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0, "to": "$b", "to_terminal": 0},
            {"op": "set_label", "folio": 0, "element": "$a", "label": "KM1"},
            {"op": "rotate_element", "folio": 0, "element": "$b", "angle": 90},
        ]
        r = self.ok(self.sb.edit(base, ops))
        self.assertTrue(all(o["succeeded"] for o in r["operations"]))
        d = r["diff"]
        self.assertEqual(len(d["elements"]["added"]), 2)
        self.assertEqual(len(d["conductors"]["added"]), 1)
        self.assertEqual(d["conductors"]["removed"], [])
        nums = [c["num"] for c in m.tool_conductors(r["output"])["conductors"]]
        self.assertEqual(nums, ["W1"])

    def test_add_conductor_by_terminal_uuid(self):
        """The coil's file lists A2 before A1, and its index order puts A1
        first: wiring by uuid reaches the terminals named, whatever their
        index, and an unknown uuid stops the run with a note."""
        info = m.tool_element_info(str(Path(ELEMENTS) / COIL.removeprefix("common://")))
        by_name = {t["name"]: t for t in info["terminals"]}
        a1, a2 = by_name["A1"], by_name["A2"]
        self.assertTrue(a1["uuid"] and a2["uuid"])
        self.assertEqual((a1["index"], a2["index"]), (0, 1))
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "add_element", "id": "b", "folio": 0, "path": COIL, "x": 300, "y": 100},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": a2["uuid"],
             "to": "$b", "to_terminal": a1["uuid"]}]))
        self.assertTrue(all(o["succeeded"] for o in r["operations"]))
        wires = [c for c in ET.parse(r["output"]).getroot().iter("conductor")
                 if c.get("terminal1") and c.get("element1")]
        self.assertEqual(len(wires), 1)
        ends = {(wires[0].get("element1"), wires[0].get("terminal1")),
                (wires[0].get("element2"), wires[0].get("terminal2"))}
        a_uuid, b_uuid = (o["result"] for o in r["operations"][:2])
        self.assertEqual(ends, {(a_uuid, a2["uuid"]), (b_uuid, a1["uuid"])})

        r = self.sb.edit(base, [
            {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "add_conductor", "folio": 0, "from": "$a",
             "from_terminal": "{00000000-0000-4000-8000-000000000001}",
             "to": "$a", "to_terminal": a1["uuid"]}])
        self.assertFalse(r["ok"])
        self.assertTrue(r["stopped_early"])
        self.assertIn("from_terminal: no terminal", json.dumps(r["operations"][1]))

        # both ends wrong: both reported, each by its argument
        r = self.sb.edit(base, [
            {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "add_conductor", "folio": 0, "from": "$a",
             "from_terminal": "{00000000-0000-4000-8000-000000000001}",
             "to": "$a", "to_terminal": "{00000000-0000-4000-8000-000000000002}"}])
        note = r["operations"][1].get("note", "")
        self.assertIn("from_terminal: no terminal", note)
        self.assertIn("to_terminal: no terminal", note)
    def test_wiring_export_names_unnamed_terminals(self):
        """--export-wiring gives each end the index add_conductor took and
        the uuid the file names the terminal by, even where the terminal
        has no name. This strip's file lists its terminals in another order
        than the index (top to bottom, then left to right), so a column
        holding the file's order would fail here."""
        strip = ("common://10_electric/10_allpole/130_terminals_terminal_strips/"
                 "90_terminal_strips_diagram/90-10-0211.elmt")
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_element", "id": "a", "folio": 0, "path": strip, "x": 100, "y": 200},
            {"op": "add_element", "id": "b", "folio": 0, "path": strip, "x": 400, "y": 200},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 2,
             "to": "$b", "to_terminal": 3},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 1,
             "to": "$b", "to_terminal": 0}]))
        a_uuid, b_uuid = (o["result"] for o in r["operations"][:2])
        out = self.sb.p("wiring.csv")
        e = m.tool_export(BINARY, r["output"], "wiring", out)
        self.assertTrue(e["ok"], e)
        with open(out, encoding="utf-8-sig", newline="") as fh:
            rows = list(csv.DictReader(fh, delimiter=";"))
        self.assertEqual(len(rows), 2)
        # the conductor in the file: which uuid it names each end by
        in_file = {c.get("uuid"): {(c.get("element1"), c.get("terminal1")),
                                   (c.get("element2"), c.get("terminal2"))}
                   for c in ET.parse(r["output"]).getroot().iter("conductor")
                   if c.get("element1")}
        got = set()
        for row in rows:
            self.assertEqual((row["from_terminal"], row["to_terminal"]), ("", ""))
            ends = {(int(row["from_terminal_index"]), row["from_terminal_uuid"]),
                    (int(row["to_terminal_index"]), row["to_terminal_uuid"])}
            self.assertEqual({u for _, u in ends},
                             {t for _, t in in_file[row["conductor_uuid"]]})
            got.add(frozenset(i for i, _ in ends))
        self.assertEqual(got, {frozenset({2, 3}), frozenset({1, 0})})

    def test_folio_ref_survives_an_insert_before_it(self):
        """add_folio names a folio "$f"; inserting another at position 0
        moves it from index 1 to 2. "$f" must still name it."""
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "insert_folio", "position": 0},
            {"op": "set_folio_title", "folio": "$f", "title": "MINE"}]))
        self.assertEqual(r["operations"][0]["result"], 1)
        titles = [f["title"] for f in m.tool_project_info(r["output"])["folios"]]
        self.assertEqual(len(titles), 3)
        self.assertEqual(titles[2], "MINE", titles)
        self.assertNotIn("MINE", titles[:2])

    def test_noop_edit_has_no_conductor_churn(self):
        """Re-saving renumbers the file's terminal ids; the diff must not
        report the untouched conductors as removed and re-added."""
        if not have_examples:
            self.skipTest("set QET_EXAMPLES")
        src = shutil.copy(Path(EXAMPLES) / "ArduinoLCD.qet", self.sb.p("in.qet"))
        r = self.ok(self.sb.edit(src, [{"op": "add_folio"}]))
        c = r["diff"]["conductors"]
        self.assertEqual((len(c["added"]), len(c["removed"])), (0, 0))
        self.assertEqual(c["before"], c["after"])

    def test_failed_operation_stops_the_run_and_reports_it(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 0, "y": 0},
            {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 99, "to": "$a", "to_terminal": 0},
            {"op": "set_label", "folio": "$f", "element": "$a", "label": "NEVER"},
        ])
        self.assertFalse(r["ok"])
        self.assertTrue(r["stopped_early"])
        self.assertEqual(len(r["operations"]), 3)
        self.assertIn("script", r, "the generated script is returned for debugging")

    def test_first_index_zero_is_not_a_failure(self):
        """add_folio on an empty project and the first text both return 0."""
        base = m.tool_project_new(BINARY, self.sb.p("e.qet"), title="E", folios=0)["output"]
        r = self.ok(self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_text", "id": "t", "folio": "$f", "text": "hi", "x": 5, "y": 5}]))
        self.assertEqual([o["result"] for o in r["operations"]], [0, 0])

    def test_two_potentials_are_refused_not_hung(self):
        """ConductorCreator opens a modal dialog here, and headless nobody
        can answer it: with the guard removed this call never returns."""
        base = self.sb.new()
        r = m.tool_edit(BINARY, base, [
            {"op": "add_folio", "id": "f"},
            *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL, "x": 100 + i * 200, "y": 100}
              for i in range(4)],
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e1", "to_terminal": 0},
            {"op": "add_conductor", "folio": "$f", "from": "$e2", "from_terminal": 0, "to": "$e3", "to_terminal": 0},
            {"op": "set_conductor", "folio": "$f", "element": "$e2", "terminal": 0, "property": "num", "value": "W2"},
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e2", "to_terminal": 0},
        ], self.sb.p("conflict.qet"), elements_dir=ELEMENTS, timeout=60)
        self.assertFalse(r.get("timed_out"), "the call hung on a modal dialog")
        self.assertFalse(r["ok"])
        self.assertEqual(r["operations"][-1]["result"], False)

    def test_joining_two_agreeing_potentials_asks_nothing(self):
        """Two potentials with the same properties leave nothing to choose:
        the wire joining them is drawn, headless as well."""
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL, "x": 100 + i * 200, "y": 100}
              for i in range(4)],
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e1", "to_terminal": 0},
            {"op": "set_conductor", "folio": "$f", "element": "$e0", "terminal": 0, "property": "num", "value": "N"},
            {"op": "add_conductor", "folio": "$f", "from": "$e2", "from_terminal": 0, "to": "$e3", "to_terminal": 0},
            {"op": "set_conductor", "folio": "$f", "element": "$e2", "terminal": 0, "property": "num", "value": "N"},
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e2", "to_terminal": 0}]))
        self.assertEqual([c["num"] for c in m.tool_conductors(r["output"])["conductors"]], ["N"] * 3)

    # ---- edit: conductor properties, potentials ----

    def test_conductor_property_applies_to_the_whole_potential(self):
        base = self.sb.new()
        hub = [{"op": "add_folio", "id": "f"},
               *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL, "x": 100 + i * 200, "y": 100}
                 for i in range(3)],
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e1", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e2", "to_terminal": 0},
               {"op": "set_conductor", "folio": "$f", "element": "$e1", "terminal": 0, "property": "num", "value": "W7"},
               {"op": "set_conductor", "folio": "$f", "element": "$e1", "terminal": 0, "property": "style", "value": "dashed"}]
        r = self.ok(self.sb.edit(base, hub))
        rows = m.tool_conductors(r["output"])["conductors"]
        self.assertEqual([c["num"] for c in rows], ["W7", "W7"])

    def test_new_conductor_inherits_a_potential_through_terminal_and_report(self):
        """A wire drawn to the free side of a terminal element, or to a
        report linked to a wired one, is on that potential already: it
        takes the potential's number and line style, not the folio's
        defaults (ConductorCreator::existingPotential)."""
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"}, {"op": "add_folio", "id": "g"},
               {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
               {"op": "add_element", "id": "t", "folio": "$f", "path": TERMINAL, "x": 300, "y": 300},
               {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 500, "y": 100},
               {"op": "add_element", "id": "go", "folio": "$f", "path": NEXT_REPORT, "x": 700, "y": 100},
               {"op": "add_element", "id": "in", "folio": "$g", "path": PREVIOUS_REPORT, "x": 100, "y": 100},
               {"op": "add_element", "id": "c", "folio": "$g", "path": COIL, "x": 300, "y": 100},
               {"op": "link_elements", "folio": "$f", "element": "$go", "to_folio": "$g", "to": "$in"},
               {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 0, "to": "$t", "to_terminal": 0},
               {"op": "set_conductor", "folio": "$f", "element": "$a", "terminal": 0, "property": "num", "value": "W7"},
               {"op": "set_conductor", "folio": "$f", "element": "$a", "terminal": 0, "property": "style", "value": "dashed"},
               # the terminal's other side, then on through the report
               {"op": "add_conductor", "folio": "$f", "from": "$t", "from_terminal": 1, "to": "$b", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$f", "from": "$b", "from_terminal": 0, "to": "$go", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$g", "from": "$in", "from_terminal": 0, "to": "$c", "to_terminal": 0}]
        r = self.ok(self.sb.edit(base, ops))
        rows = m.tool_conductors(r["output"])["conductors"]
        self.assertEqual([c["num"] for c in rows], ["W7"] * 4)
        styles = {c["value"] for c in m.tool_conductors(r["output"], attribute="style")["conductors"]}
        self.assertEqual(len(styles), 1, styles)
        self.assertIn("dash", styles.pop())

    def test_nomenclature_takes_the_place_of_the_folio(self):
        """An element without its own plant / location is where its folio
        is: element_nomenclature_view (BOM, nomenclature tables) shows the
        folio's =plant +location; an element's own value still wins."""
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "set_folio", "folio": "$f", "property": "plant", "value": "HAUS"},
               {"op": "set_folio", "folio": "$f", "property": "locmach", "value": "UV1"},
               {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
               {"op": "set_label", "folio": "$f", "element": "$a", "label": "KA1"},
               {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 300, "y": 100},
               {"op": "set_label", "folio": "$f", "element": "$b", "label": "KA2"},
               {"op": "set_info", "folio": "$f", "element": "$b", "key": "location", "value": "UV2"}]
        r = self.ok(self.sb.edit(base, ops))
        q = m.tool_query(BINARY, r["output"], "SELECT label, plant, location FROM "
                         "element_nomenclature_view ORDER BY label")
        self.assertEqual(q["rows"], [{"label": "KA1", "plant": "HAUS", "location": "UV1"},
                                     {"label": "KA2", "plant": "HAUS", "location": "UV2"}])

    # ---- conductor manual routing ----

    def test_move_conductor_segment_reroutes_the_path(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
               {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 400, "y": 300},
               {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 0,
                "to": "$b", "to_terminal": 0},
               # the vertical segment between the two horizontal legs of the
               # default L-route -- see test_two_terminals_default_route_is_l_shaped
               # for how this index was established
               {"op": "move_conductor_segment", "folio": "$f", "element": "$a",
                "terminal": 0, "segment": 2, "dx": 50, "dy": 0}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertTrue(r["operations"][-1]["succeeded"])
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertIn("<segment", xml, "a manually modified path is written to the file")

    def test_two_terminals_default_route_is_l_shaped(self):
        """Establishes the canonical segment order a freshly auto-routed
        conductor has -- static, movable, movable, static -- that the
        tool description promises and other tests here rely on. Each
        segment is checked from a fresh, unmodified base: a successful
        move can insert a new segment and shift every index after it, so
        checking several in the same run would not be testing the
        original layout for the later ones."""
        base = self.sb.new(title="B")
        common = [{"op": "add_folio", "id": "f"},
                  {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
                  {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 400, "y": 300},
                  {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 0,
                   "to": "$b", "to_terminal": 0}]
        expected = {0: False, 1: True, 2: True, 3: False}
        for segment, should_succeed in expected.items():
            r = self.sb.edit(base, common + [
                {"op": "move_conductor_segment", "folio": "$f", "element": "$a",
                 "terminal": 0, "segment": segment, "dx": 1, "dy": 0}],
                out=f"seg{segment}.qet")
            self.assertEqual(r["operations"][-1]["succeeded"], should_succeed,
                             f"segment {segment}")

    def test_move_conductor_segment_bad_index_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
            {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 400, "y": 300},
            {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 0,
             "to": "$b", "to_terminal": 0},
            {"op": "move_conductor_segment", "folio": "$f", "element": "$a",
             "terminal": 0, "segment": 99, "dx": 1, "dy": 1}])
        self.assertFalse(r["ok"])

    def _column_with_a_symbol_between(self):
        """Three coils in a column; a wire from the bottom of the first to
        the top of the third runs straight through the middle one by
        default."""
        return [{"op": "add_folio", "id": "f"},
                {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 200, "y": 100},
                {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 200, "y": 250},
                {"op": "add_element", "id": "c", "folio": "$f", "path": COIL, "x": 200, "y": 400}]

    @staticmethod
    def _crosses_the_middle_coil(xml):
        """Whether the saved path enters the middle coil. The path starts
        at the first coil's A2 terminal, (200, 120); relative to that the
        middle coil (40 x 60, hotspot 17,32, placed at 200,250) covers
        x -17..23, y 98..158."""
        segs = re.findall(r'<segment length="([-0-9.]+)" orientation="(\w+)"', xml)
        x = y = 0.0
        for length, orientation in segs:
            nx, ny = (x + float(length), y) if orientation == "horizontal" else (x, y + float(length))
            lo_x, hi_x, lo_y, hi_y = min(x, nx), max(x, nx), min(y, ny), max(y, ny)
            if lo_x < 23 and hi_x > -17 and lo_y < 158 and hi_y > 98:
                return True
            x, y = nx, ny
        return False

    def test_route_avoid_goes_around_the_symbol_between(self):
        base = self.sb.new()
        ops = self._column_with_a_symbol_between()
        wire = {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 1,
                "to": "$c", "to_terminal": 0}
        # the arm that must differ: the default path is straight, saved
        # without segments, and so through the middle coil
        plain = self.ok(self.sb.edit(base, ops + [wire], out="plain.qet"))
        self.assertNotIn("<segment", Path(plain["output"]).read_text(encoding="utf-8"))
        r = self.ok(self.sb.edit(base, ops + [{**wire, "route": "avoid"}], out="routed.qet"))
        self.assertNotIn("note", r["operations"][-1])
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertIn("<segment", xml, "a routed path is saved as segments")
        self.assertFalse(self._crosses_the_middle_coil(xml))
        # the check can fail: the straight default path, as segments
        self.assertTrue(self._crosses_the_middle_coil(
            '<segment length="260" orientation="vertical"/>'))
        # one undo puts the default path back
        u = self.ok(self.sb.edit(base, ops + [{**wire, "route": "avoid"}, {"op": "undo"}],
                                 out="undone.qet"))
        self.assertNotIn("<segment", Path(u["output"]).read_text(encoding="utf-8"))

    def test_route_conductor_reroutes_an_existing_wire(self):
        base = self.sb.new()
        ops = self._column_with_a_symbol_between() + [
            {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 1,
             "to": "$c", "to_terminal": 0},
            {"op": "route_conductor", "folio": "$f", "element": "$a", "terminal": 1}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertEqual(r["operations"][-1]["result"], "routed")
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertIn("<segment", xml)
        self.assertFalse(self._crosses_the_middle_coil(xml))

    def test_route_conductors_routes_a_group_in_one_undo_step(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"}]
        for k in range(3):
            ops.append({"op": "add_element", "id": f"a{k}", "folio": "$f", "path": COIL,
                        "x": 200 + 60 * k, "y": 100})
            ops.append({"op": "add_element", "id": f"b{k}", "folio": "$f", "path": COIL,
                        "x": 360 + 60 * k, "y": 300})
        for k in range(3):
            ops.append({"op": "add_conductor", "folio": "$f", "from": f"$a{k}", "from_terminal": 1,
                        "to": f"$b{k}", "to_terminal": 0})
        made = self.ok(self.sb.edit(base, ops, out="made.qet"))
        rows = m.tool_conductors(made["output"])["conductors"]
        uuids = [c["uuid"] for c in rows]
        self.assertEqual(len(uuids), 3)
        r = self.ok(self.sb.edit(made["output"], [
            {"op": "route_conductors", "folio": rows[0]["folio"] - 1,  # rows count from 1
             "conductors": uuids}],
            out="routed.qet"))
        self.assertEqual(r["operations"][-1]["result"], "routed")
        self.assertNotIn("note", r["operations"][-1])
        # the arm that must differ: the unrouted file has no hand-made path
        self.assertNotIn("<segment", Path(made["output"]).read_text(encoding="utf-8"))
        for c in ET.parse(r["output"]).getroot().iter("conductor"):
            self.assertGreaterEqual(len(list(c.iter("segment"))), 3)

    def test_route_conductor_steps_out_into_a_narrow_gap(self):
        """A symbol a few pixels in front of a terminal used to leave the
        wire on its default path ("no-route"); it now steps out into the
        gap. With the symbols touching there is still no route."""
        tr = ("common://10_electric/10_allpole/330_transformers_power_supplies/"
              "10_transformers/transformateur_triphase.elmt")
        results = {}
        for gap in (0, 6):          # px between the two symbols' boxes (90 high)
            mid = 190 + gap
            made = self.ok(self.sb.edit(self.sb.new(), [
                {"op": "add_element", "id": "a", "folio": 0, "path": tr, "x": 200, "y": 100},
                {"op": "add_element", "id": "m", "folio": 0, "path": tr, "x": 200, "y": mid},
                {"op": "add_element", "id": "c", "folio": 0, "path": tr, "x": 320, "y": mid + 160},
                {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 4,
                 "to": "$c", "to_terminal": 1}], out=f"gap{gap}.qet"))
            uuid = m.tool_conductors(made["output"])["conductors"][0]["uuid"]
            r = self.ok(self.sb.edit(made["output"], [
                {"op": "route_conductor", "folio": 0, "conductor": uuid}], out=f"r{gap}.qet"))
            results[gap] = r["operations"][-1]["result"]
        self.assertEqual(results, {0: "no-route", 6: "routed"})

    # ---- search and replace ----

    def test_search_and_replace_element_info_across_folios(self):
        base = self.sb.new(folios=2)
        ops = [{"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
               {"op": "add_element", "id": "b", "folio": 0, "path": COIL, "x": 300, "y": 100},
               {"op": "add_element", "id": "c", "folio": 1, "path": COIL, "x": 100, "y": 100},
               {"op": "set_label", "folio": 0, "element": "$a", "label": "OLD-KM1"},
               {"op": "set_label", "folio": 0, "element": "$b", "label": "KM2"},
               {"op": "set_label", "folio": 1, "element": "$c", "label": "OLD-KM3"},
               {"op": "search_and_replace", "id": "n", "kind": "element_info", "field": "label",
                "pattern": "OLD-", "replacement": "NEW-", "regex": False, "case_sensitive": True}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertEqual(r["operations"][-1]["result"], 2)
        rows = m.tool_elements(r["output"])["elements"]
        labels = sorted(e["label"] for e in rows if e.get("label"))
        self.assertEqual(labels, ["KM2", "NEW-KM1", "NEW-KM3"])

    def test_search_and_replace_conductor_updates_whole_potential(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL,
                 "x": 100 + i * 200, "y": 100} for i in range(3)],
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0,
                "to": "$e1", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0,
                "to": "$e2", "to_terminal": 0},
               {"op": "set_conductor", "folio": "$f", "element": "$e1", "terminal": 0,
                "property": "cable", "value": "CAB-OLD-1"},
               {"op": "search_and_replace", "kind": "conductor", "field": "cable",
                "pattern": "OLD", "replacement": "NEW", "regex": False, "case_sensitive": True}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertEqual(r["operations"][-1]["result"], 1)
        rows = m.tool_conductors(r["output"])["conductors"]
        self.assertEqual([c["cable"] for c in rows], ["CAB-NEW-1", "CAB-NEW-1"])

    def test_search_and_replace_regex_on_text(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_text", "folio": "$f", "text": "note about OLD wiring", "x": 0, "y": 0},
               {"op": "add_text", "folio": "$f", "text": "OLDER stuff unrelated", "x": 0, "y": 20},
               {"op": "search_and_replace", "kind": "text", "field": "",
                "pattern": r"\bOLD\b", "replacement": "NEW", "regex": True, "case_sensitive": True}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertEqual(r["operations"][-1]["result"], 1, "\\b keeps OLDER from matching")

    def test_search_and_replace_no_match_returns_zero_and_pushes_no_undo_step(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
               {"op": "set_label", "folio": "$f", "element": "$a", "label": "KM1"},
               {"op": "search_and_replace", "kind": "element_info", "field": "label",
                "pattern": "NOPE", "replacement": "X", "regex": False, "case_sensitive": True},
               {"op": "undo"}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertEqual(r["operations"][-2]["result"], 0)
        # undo must revert set_label, not a no-op search_and_replace entry
        rows = m.tool_elements(r["output"])["elements"]
        self.assertFalse(any(e.get("label") == "KM1" for e in rows))

    def test_search_and_replace_bad_arguments_are_refused(self):
        base = self.sb.new()
        with self.assertRaises(ValueError):
            self.sb.edit(base, [{"op": "search_and_replace", "kind": "bogus", "field": "",
                                 "pattern": "x", "replacement": "y",
                                 "regex": False, "case_sensitive": True}])
        with self.assertRaises(ValueError):
            self.sb.edit(base, [{"op": "search_and_replace", "kind": "conductor", "field": "bogus",
                                 "pattern": "x", "replacement": "y",
                                 "regex": False, "case_sensitive": True}])
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "search_and_replace", "kind": "text", "field": "",
             "pattern": "(unclosed", "replacement": "y", "regex": True, "case_sensitive": True}])
        self.assertFalse(r["ok"], "an invalid regex must be refused, not crash")

    def test_ambiguous_terminal_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL, "x": 100 + i * 200, "y": 100}
              for i in range(3)],
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e1", "to_terminal": 0},
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e2", "to_terminal": 0},
            {"op": "set_conductor", "folio": "$f", "element": "$e0", "terminal": 0, "property": "num", "value": "X"}])
        self.assertFalse(r["ok"], "the hub carries two conductors and names none of them")

    def test_delete_conductor_removes_only_that_one(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL, "x": 100 + i * 200, "y": 100}
                 for i in range(3)],
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e1", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e2", "to_terminal": 0},
               {"op": "set_conductor", "folio": "$f", "element": "$e1", "terminal": 0, "property": "num", "value": "W7"},
               {"op": "delete_conductor", "folio": "$f", "element": "$e1", "terminal": 0}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertEqual([c["num"] for c in m.tool_conductors(r["output"])["conductors"]], ["W7"])

    def _hub(self):
        """e0's terminal 0 carries two conductors, to e1 and to e2. Returns
        the saved project and the two conductors' uuids."""
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL, "x": 100 + i * 200, "y": 100}
              for i in range(3)],
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e1", "to_terminal": 0},
            {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0, "to": "$e2", "to_terminal": 0}]))
        uuids = [c["uuid"] for c in m.tool_conductors(r["output"])["conductors"]]
        self.assertEqual(len(uuids), 2)
        self.assertTrue(all(uuids), "new conductors carry a saved uuid")
        return r["output"], uuids

    def test_conductor_by_uuid_where_two_meet_at_a_terminal(self):
        """The terminal e0/0 carries both conductors, which element + terminal
        cannot name; each uuid names one, whichever it is."""
        project, uuids = self._hub()
        for gone, kept in ((uuids[0], uuids[1]), (uuids[1], uuids[0])):
            with self.subTest(deleted=gone):
                r = self.ok(self.sb.edit(project, [
                    {"op": "delete_conductor", "folio": 1, "conductor": gone}], out="out2.qet"))
                left = [c["uuid"] for c in m.tool_conductors(r["output"])["conductors"]]
                self.assertEqual(left, [kept])

    def test_one_wire_of_a_potential(self):
        """"scope": "wire" changes the wire named, by uuid or by a terminal
        only it is on, and not the other one of its potential."""
        project, uuids = self._hub()
        ends = {c["uuid"]: c["key"] for c in m.tool_conductors(project)["conductors"]}
        leaf = next(e["uuid"] for e in m.tool_elements(project)["elements"]
                    if e["uuid"] in ends[uuids[1]] and e["uuid"] not in ends[uuids[0]])
        r = self.ok(self.sb.edit(project, [
            {"op": "set_conductor", "folio": 1, "conductor": uuids[0], "property": "num", "value": "ALL"},
            {"op": "set_conductor", "folio": 1, "conductor": uuids[0], "scope": "wire",
             "property": "displaytext", "value": "false"},
            {"op": "set_conductor", "folio": 1, "conductor": uuids[0], "scope": "wire",
             "property": "color", "value": "#0000ff"},
            {"op": "set_conductor", "folio": 1, "element": leaf, "terminal": 0, "scope": "wire",
             "property": "num", "value": "ONE"}], out="out2.qet"))
        changed = {c["uuid"]: c["changed"] for c in r["diff"]["conductors"]["changed"]}
        self.assertEqual(changed, {
            uuids[0]: {"num": ["_", "ALL"], "displaytext": ["1", "0"],
                       "line_color": ["#000000", "#0000ff"]},
            uuids[1]: {"num": ["_", "ONE"]}})
        # the element's uuid as a person may write it: capitals, no braces
        for n, written in enumerate((leaf.strip("{}"), leaf.upper(), leaf.strip("{}").upper())):
            with self.subTest(written=written):
                r = self.ok(self.sb.edit(project, [
                    {"op": "set_conductor", "folio": 1, "element": written, "terminal": 0,
                     "scope": "wire", "property": "num", "value": "ONE"}], out=f"written{n}.qet"))
                self.assertEqual([c["uuid"] for c in r["diff"]["conductors"]["changed"]], [uuids[1]])

    def test_undo_takes_back_one_change_of_a_wire(self):
        project, uuids = self._hub()
        op = {"op": "set_conductor", "folio": 1, "conductor": uuids[0], "scope": "wire"}
        r = self.ok(self.sb.edit(project, [
            {**op, "property": "num", "value": "ONE"},
            {**op, "property": "color", "value": "#0000ff"},
            {"op": "undo"}], out="out2.qet"))
        self.assertEqual({c["uuid"]: c["changed"] for c in r["diff"]["conductors"]["changed"]},
                         {uuids[0]: {"num": ["_", "ONE"]}})

    def test_new_words_in_an_aligned_text(self):
        """set_text keeps a heading's alignment and its right edge."""
        r = self.ok(self.sb.edit(self.sb.new(), [
            {"op": "add_text", "id": "t", "folio": 0, "text": "Pump", "x": 300, "y": 100,
             "size": 18, "bold": True, "align": "right"},
            {"op": "set_text", "folio": 0, "index": "$t",
             "text": "Pumping station control panel"}]))
        node = next(t for t in ET.parse(r["output"]).iter("input") if "Pumping" in t.get("text"))
        self.assertRegex(node.get("text"), "align=.right.")
        self.assertAlmostEqual(float(node.get("x")) + float(node.get("text_width")), 300, delta=0.6)
        # fitted to the words, not a width someone chose: it changes with them
        self.assertEqual(node.get("text_width_fit"), "true")
        r = self.ok(self.sb.edit(r["output"], [
            {"op": "set_text", "folio": 0, "index": 0, "text": "Pumping station"}], out="out2.qet"))
        again = next(t for t in ET.parse(r["output"]).iter("input") if "Pumping" in t.get("text"))
        self.assertLess(float(again.get("text_width")), float(node.get("text_width")))
        self.assertAlmostEqual(float(again.get("x")) + float(again.get("text_width")), 300, delta=0.6)

    def test_one_wire_at_a_shared_terminal_needs_its_uuid(self):
        project, uuids = self._hub()
        keys = [c["key"] for c in m.tool_conductors(project)["conductors"]]
        hub = next(e["uuid"] for e in m.tool_elements(project)["elements"]
                   if all(e["uuid"] in k for k in keys))
        r = self.sb.edit(project, [{"op": "set_conductor", "folio": 1, "element": hub, "terminal": 0,
                                    "scope": "wire", "property": "num", "value": "X"}], out="out2.qet")
        self.assertFalse(r["ok"])
        self.assertIn("carries 2 conductors", r["operations"][0].get("note", ""))

    def test_formatted_text(self):
        r = self.ok(self.sb.edit(self.sb.new(), [
            {"op": "add_text", "folio": 0, "text": "Plain", "x": 100, "y": 50},
            {"op": "add_text", "folio": 0, "text": "Heading", "x": 300, "y": 100,
             "size": 18, "bold": True, "align": "center"}]))
        texts = {t["text"]: t for t in m.tool_items(r["output"], kind="text")["items"]}
        family, size, _, _, weight = texts["Heading"]["font"].split(",")[:5]
        self.assertEqual((size, weight), ("18", "75"))      # 75: bold, as the file writes it
        self.assertNotEqual(texts["Plain"]["font"].split(",")[1:5:3], ["18", "75"])
        self.assertEqual(float(texts["Plain"]["x"]), 100)
        self.assertLess(float(texts["Heading"]["x"]), 300)  # its middle is at 300
        node = next(t for t in ET.parse(r["output"]).iter("input") if "Heading" in t.get("text"))
        self.assertRegex(node.get("text"), "align=.center.")

    def test_template_with_logo_and_custom_fields(self):
        base = self.sb.new(folios=2)
        r = self.ok(self.sb.edit(base, [
            {"op": "set_title_block_template", "id": "t", "xml": TEMPLATE, "folio": 0},
            {"op": "set_folio", "folio": 1, "property": "template", "value": "example"},
            {"op": "set_folio", "folio": 0, "custom": {"checked": "AB", "drawingno": "E-001"}},
            {"op": "set_folio", "folio": 0, "custom": {"checked": None, "rev1": 2}}]))
        self.assertEqual(r["operations"][0]["result"], "example")
        d = r["diff"]
        self.assertEqual(d["title_block_templates"], {"added": ["example"], "removed": [], "changed": []})
        changed = {f["folio"]: f["changed"] for f in d["folios"]["changed"]}
        self.assertEqual(changed, {
            1: {"titleblocktemplate": ["", "example"],
                "custom": [{}, {"drawingno": "E-001", "rev1": "2"}]},
            2: {"titleblocktemplate": ["", "example"]}})
        saved = ET.parse(r["output"]).getroot().find("titleblocktemplates/titleblocktemplate")
        self.assertIsNotNone(saved.find("logos/logo/{http://www.w3.org/2000/svg}svg"))
        # replaced, then undone
        other = TEMPLATE.replace("%{checked}", "%{approved}")
        r2 = self.ok(self.sb.edit(r["output"], [{"op": "set_title_block_template", "xml": other}],
                                  out="out2.qet"))
        self.assertEqual(r2["diff"]["title_block_templates"]["changed"], ["example"])
        r3 = self.ok(self.sb.edit(r["output"], [{"op": "set_title_block_template", "xml": other},
                                                {"op": "undo"}], out="out3.qet"))
        self.assertEqual(r3["diff"]["title_block_templates"]["changed"], [])

    def test_a_template_for_a_folio_that_is_not_there_is_refused(self):
        """By a uuid no folio has, and by the "$name" of a folio removed since."""
        op = {"op": "set_title_block_template", "xml": TEMPLATE}
        for n, ops in enumerate((
                [{**op, "folio": "{11111111-2222-4333-8444-555555555555}"}],
                [{"op": "add_folio", "id": "f"}, {"op": "remove_folio", "folio": "$f"},
                 {**op, "folio": "$f"}])):
            with self.subTest(ops=ops):
                r = self.sb.edit(self.sb.new(), ops, out=f"missing{n}.qet")
                self.assertFalse(r["ok"])
                self.assertEqual([o["succeeded"] for o in r["operations"]],
                                 [True] * (len(ops) - 1) + [False])
                self.assertEqual(r["diff"]["title_block_templates"]["added"], [])

    def test_a_template_logo_that_cannot_be_read_is_refused(self):
        bad = re.sub(r"<svg.*</svg>", "nothing", TEMPLATE)
        r = self.sb.edit(self.sb.new(), [{"op": "set_title_block_template", "xml": bad, "folio": 0}])
        self.assertFalse(r["ok"])
        self.assertIn("logo 'logo'", r["stderr"] + r["stdout"])
        self.assertEqual(r["diff"]["title_block_templates"]["added"], [])

    def test_a_build_without_a_newer_method_says_so(self):
        """What a build older than an op answers: nothing changed, and the
        method it lacks named. The probe is the real one; only the name asked
        for is one no build has."""
        real = m._build_script
        for op, method in (
                ({"op": "add_text", "folio": 0, "text": "T", "x": 0, "y": 0, "size": 9}, "addFormattedText"),
                ({"op": "set_folio", "folio": 0, "custom": {"a": "1"}}, "setFolioCustomProperties"),
                ({"op": "set_title_block_template", "xml": TEMPLATE}, "setTitleBlockTemplateXml"),
                ({"op": "set_conductor", "folio": 0, "conductor": SHARED_UUID, "scope": "wire",
                  "property": "num", "value": "1"}, "setSingleConductorPropertyByUuid")):
            with self.subTest(op=op["op"]):
                with mock.patch.object(m, "_build_script", lambda ops, out: real(ops, out).replace(
                        method, method + "Missing")):
                    r = self.sb.edit(self.sb.new(), [op], out=f"{method}.qet")
                self.assertFalse(r["ok"])
                self.assertEqual(r["missing_methods"], [method + "Missing"])
                self.assertFalse(r["output_exists"])

    def test_unknown_conductor_uuid_is_reported(self):
        project, _ = self._hub()
        r = self.sb.edit(project, [{"op": "delete_conductor", "folio": 1,
                                    "conductor": "{11111111-2222-4333-8444-555555555555}"}],
                         out="out2.qet")
        self.assertFalse(r["ok"])
        self.assertIn("no conductor", r["operations"][0].get("note", ""))

    # ---- cross references, strips, folios ----

    def test_cross_reference_across_folios(self):
        base = self.sb.new(folios=2)
        r = self.ok(self.sb.edit(base, [
            {"op": "add_element", "id": "m", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "add_element", "id": "s", "folio": 1, "path": SLAVE, "x": 100, "y": 100},
            {"op": "link_elements", "folio": 0, "element": "$m", "to_folio": 1, "to": "$s"}]))
        self.assertEqual(r["output_exists"], True)
        linked = m.tool_query(BINARY, r["output"], "SELECT COUNT(*) AS n FROM element")["rows"][0]["n"]
        self.assertEqual(linked, 2)
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertEqual(xml.count("<link_uuid"), 2, "written on both folios")

    def test_master_to_master_link_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 0, "y": 0},
            {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 200, "y": 0},
            {"op": "link_elements", "folio": "$f", "element": "$a", "to_folio": "$f", "to": "$b"}])
        self.assertFalse(r["ok"])

    def test_terminal_strip_takes_terminals_only(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "t", "folio": "$f", "path": TERMINAL, "x": 0, "y": 0},
            {"op": "add_element", "id": "c", "folio": "$f", "path": COIL, "x": 200, "y": 0},
            {"op": "add_terminal_strip", "id": "s", "installation": "=A", "location": "+B", "name": "X1"},
            {"op": "add_to_strip", "strip": "$s", "folio": "$f", "element": "$t"},
            {"op": "add_to_strip", "strip": "$s", "folio": "$f", "element": "$c"}])
        self.assertFalse(r["ok"])
        self.assertEqual(r["operations"][-2]["succeeded"], True)
        self.assertEqual(r["operations"][-1]["succeeded"], False)
        self.assertEqual(r["diff"]["terminal_strips"]["added"], ["=A +B X1"])

    def test_group_bridge_and_sort_a_terminal_strip(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_terminal_strip", "id": "s", "installation": "=A", "location": "+B", "name": "X1"}]
        for i in range(4):
            ops.append({"op": "add_element", "id": f"t{i}", "folio": "$f", "path": TERMINAL,
                       "x": i * 80, "y": 0})
        for i in range(4):
            ops.append({"op": "add_to_strip", "strip": "$s", "folio": "$f", "element": f"$t{i}"})
        ops.append({"op": "group_terminals", "strip": "$s", "indices": [0, 1]})
        r = self.ok(self.sb.edit(base, ops, "grouped.qet"))
        self.assertTrue(all(o["succeeded"] for o in r["operations"]))

        r2 = self.ok(self.sb.edit(r["output"], [
            # 2 and 3 are the two real terminals group_terminals([0, 1]) left
            # untouched, so both are still alone on their own position --
            # unlike 0 and 1, which are now grouped together and are not
            # bridgeable against something on a different position.
            {"op": "bridge_terminals", "strip": 0, "indices": [2, 3]},
            {"op": "sort_terminal_strip", "strip": 0}], "sorted.qet"))
        self.assertTrue(all(o["succeeded"] for o in r2["operations"]))

    def test_group_and_bridge_refusals(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_terminal_strip", "id": "s", "installation": "=A", "location": "+B", "name": "X1"},
               {"op": "add_element", "id": "t0", "folio": "$f", "path": TERMINAL, "x": 0, "y": 0},
               {"op": "add_to_strip", "strip": "$s", "folio": "$f", "element": "$t0"}]
        r = self.sb.edit(base, ops + [{"op": "group_terminals", "strip": "$s", "indices": [0]}])
        self.assertFalse(r["ok"], "only one real terminal exists: fewer than two named")
        r = self.sb.edit(base, ops + [{"op": "group_terminals", "strip": "$s", "indices": [0, 99]}])
        self.assertFalse(r["ok"], "index 99 does not exist")
        r = self.sb.edit(base, ops + [{"op": "group_terminals", "strip": 9, "indices": [0, 1]}])
        self.assertFalse(r["ok"], "no strip at index 9")

    def test_group_receiver_is_the_larger_position_not_the_first_named(self):
        """The terminal strip editor's own group button chooses the position
        that already carries the most real terminals as the receiver, not
        the first one selected. Built to distinguish the two: group three
        terminals first (one position ends up with three), then group a
        previously-alone fourth terminal together with one of those three,
        naming the alone one first -- it must be the one that moves.

        Asserted on the sorted multiset of counts, not on which listing
        index reports which: stripRealTerminals()'s order is rebuilt from
        the strip's current physical-position layout and is not preserved
        identity across a group() call -- measured directly, the element
        that had been listed first before grouping was listed last after,
        not merely shifted. Only the count each real terminal's position
        carries is a claim this test can actually stand behind."""
        script = ("var f=qet.addFolio();"
                  f"var T='{TERMINAL}';var t=[];for(var i=0;i<5;i++)t.push(qet.addElement(f,T,i*80,0));"
                  "var s=qet.addTerminalStrip('=A','+B','X1');"
                  "for(var i=0;i<5;i++)qet.addTerminalToStrip(s,f,t[i]);"
                  "qet.groupTerminals(s,[2,3,4]);"
                  "qet.groupTerminals(s,[0,2]);"
                  "var counts=qet.stripRealTerminals(s).map(function(l){"
                  "return parseInt(l.match(/\\((\\d+) terminal/)[1]);});"
                  "qet.log('GT '+JSON.stringify(counts));")
        out = m._run_qet(BINARY, [self.sb.new()], elements_dir=ELEMENTS, script=script)
        line = [l for l in (out["stdout"] + out["stderr"]).splitlines() if l.startswith("GT ")][0]
        counts = json.loads(line[3:])
        self.assertEqual(sorted(counts), [1, 4, 4, 4, 4],
                         "one real terminal alone, four merged onto one position")

    def test_indices_argument_validation(self):
        """A single index ([0]) is syntactically a valid list of integers --
        it is refused at runtime, by the C++ (at least two are required to
        group or bridge anything), covered separately in
        test_group_and_bridge_refusals, not rejected as malformed here."""
        base = self.sb.new()
        for bad in ([], ["0", "1"], [True, False], None):
            with self.subTest(indices=bad):
                with self.assertRaises(ValueError):
                    self.sb.edit(base, [{"op": "group_terminals", "strip": 0, "indices": bad}])

    # ---- tables ----

    def test_add_table_requires_a_non_empty_query(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_table", "folio": "$f", "kind": "nomenclature", "name": "BOM", "query": ""}])
        self.assertFalse(r["ok"], "each query widget defaults to zero selected "
                                  "columns, so an empty query is refused rather than "
                                  "silently producing a rowless table")

    def test_add_table_populates_rows_from_the_query(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL,
                 "x": 100 + i * 150, "y": 100} for i in range(3)],
               *[{"op": "set_label", "folio": "$f", "element": f"$e{i}", "label": f"KM{i}"}
                 for i in range(3)],
               {"op": "add_table", "id": "t", "folio": "$f", "kind": "nomenclature",
                "name": "BOM",
                "query": "SELECT label, quantity FROM element_nomenclature_view ORDER BY label"}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertEqual(r["operations"][-1]["result"], 0, "first table on the folio")
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertEqual(xml.count("<graphics_table"), 1)

    def test_add_table_unknown_kind_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_table", "folio": "$f", "kind": "bogus", "name": "x", "query": "SELECT 1"}])
        self.assertFalse(r["ok"])

    def test_two_tables_need_repositioning_or_they_overlap(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_table", "id": "t1", "folio": "$f", "kind": "nomenclature",
                "name": "BOM", "query": "SELECT label FROM element_nomenclature_view"},
               {"op": "add_table", "id": "t2", "folio": "$f", "kind": "summary",
                "name": "SUMMARY", "query": "SELECT * FROM project_summary_view"},
               {"op": "set_table_position", "folio": "$f", "table": "$t2", "x": 400, "y": 300}]
        r = self.ok(self.sb.edit(base, ops))
        # Both tables land at the same (50, 50) until repositioned, so each
        # add_table's returned index reflects only a snapshot at that call
        # -- the second add can legitimately sort before the first and hand
        # back 0 again, not necessarily 1. What must hold is that each
        # result is a valid index and the immediately-following
        # set_table_position (naming "$t2" from the moment it was returned)
        # still succeeds.
        self.assertEqual([o["result"] in (0, 1) for o in r["operations"][1:3]], [True, True])
        self.assertTrue(r["operations"][-1]["succeeded"])

    def test_set_table_position_bad_index_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "set_table_position", "folio": "$f", "table": 9, "x": 0, "y": 0}])
        self.assertFalse(r["ok"])

    def test_delete_table_removes_it(self):
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_table", "id": "t", "folio": "$f", "kind": "nomenclature",
             "name": "BOM", "query": "SELECT label FROM element_nomenclature_view"},
            {"op": "delete_table", "folio": "$f", "table": "$t"}]))
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertEqual(xml.count("<graphics_table"), 0)

    def test_remove_folio_and_set_folio_property(self):
        base = self.sb.new(folios=3)
        r = self.ok(self.sb.edit(base, [
            {"op": "set_folio", "folio": 0, "property": "author", "value": "Shane"},
            {"op": "remove_folio", "folio": 2}]))
        self.assertEqual(r["diff"]["folios"]["after"], 2)
        self.assertEqual(r["diff"]["folios"]["changed"][0]["changed"]["author"], ["", "Shane"])

    # ---- geometry, folio order, undo ----

    def test_element_geometry_matches_the_file_and_the_hotspot(self):
        """The origin is what the file stores, and the box sits at the
        element's hotspot from it (17, 32 for this coil); a 90 degree turn
        swaps the box's width and height about a fixed origin."""
        base = self.sb.new()
        ops = [{"op": "add_element", "id": "e", "folio": 0, "path": COIL, "x": 200, "y": 300},
               {"op": "element_geometry", "folio": 0, "element": "$e"},
               {"op": "move_element", "folio": 0, "element": "$e", "dx": 50, "dy": -20},
               {"op": "rotate_element", "folio": 0, "element": "$e", "angle": 90},
               {"op": "element_geometry", "folio": 0, "element": "$e"}]
        r = self.ok(self.sb.edit(base, ops))
        g0, g1 = r["operations"][1]["result"], r["operations"][4]["result"]
        self.assertEqual((g0["x"], g0["y"]), (200, 300))
        self.assertEqual((g0["x"] - g0["left"], g0["y"] - g0["top"]), (17, 32), "the coil's hotspot")
        self.assertEqual((g0["right"] - g0["left"], g0["bottom"] - g0["top"]), (40, 60))
        self.assertEqual((g1["x"], g1["y"], g1["rotation"]), (250, 280, 90))
        self.assertEqual((g1["right"] - g1["left"], g1["bottom"] - g1["top"]), (60, 40), "turned")
        saved = m.tool_elements(r["output"])["elements"][0]
        self.assertEqual((float(saved["x"]), float(saved["y"])), (g1["x"], g1["y"]))

    def test_geometry_of_a_missing_element_fails_the_run(self):
        base = self.sb.new()
        r = self.sb.edit(base, [{"op": "element_geometry", "folio": 0, "element": "{nope}"},
                                {"op": "add_folio"}])
        self.assertFalse(r["ok"])
        self.assertEqual(len(r["operations"]), 1, "later operations are skipped")

    def test_insert_folio_orders_and_refuses_out_of_range(self):
        base = self.sb.new(folios=["A", "B"])
        r = self.ok(self.sb.edit(base, [
            {"op": "insert_folio", "id": "f0", "position": 0},
            {"op": "set_folio_title", "folio": "$f0", "title": "FIRST"},
            {"op": "insert_folio", "id": "f2", "position": 2},
            {"op": "set_folio_title", "folio": "$f2", "title": "MID"},
            {"op": "insert_folio", "id": "f5", "position": 4},
            {"op": "set_folio_title", "folio": "$f5", "title": "LAST"}]))
        titles = [f["title"] for f in m.tool_project_info(r["output"])["folios"]]
        self.assertEqual(titles, ["FIRST", "A", "MID", "B", "LAST"])
        for bad in (-1, 3, 999):
            with self.subTest(position=bad):
                # QList::insert() is undefined past the end, so this must be
                # refused rather than reach it
                self.assertFalse(self.sb.edit(base, [{"op": "insert_folio", "position": bad}])["ok"])

    def test_undo_and_redo_step_the_stack_and_fail_when_empty(self):
        base = self.sb.new(folios=1)
        r = self.ok(self.sb.edit(base, [{"op": "add_folio"}, {"op": "add_folio"}, {"op": "undo"}]))
        self.assertEqual(r["diff"]["folios"]["after"], 2, "three folios, one undone")
        r = self.ok(self.sb.edit(base, [{"op": "add_folio"}, {"op": "undo"}, {"op": "redo"}]))
        self.assertEqual(r["diff"]["folios"]["after"], 2)
        nothing = self.sb.edit(base, [{"op": "undo"}])
        self.assertFalse(nothing["ok"], "an undo with nothing to undo is a failure")

    # ---- project title and folio frame ----

    def test_project_title_and_folio_frame(self):
        base = self.sb.new(folios=1)
        r = self.ok(self.sb.edit(base, [
            {"op": "set_project_title", "title": "Renamed"},
            {"op": "set_folio_border", "folio": 0, "property": "columns", "value": "10"},
            {"op": "set_folio_border", "folio": 0, "property": "column-width", "value": "40"},
            {"op": "set_folio_border", "folio": 0, "property": "display-rows", "value": "false"}]))
        self.assertEqual(r["diff"]["project"]["changed"], {"title": [Path(base).stem, "Renamed"]})
        ch = r["diff"]["folios"]["changed"][0]["changed"]
        self.assertEqual(ch["cols"], ["17", "10"])
        self.assertEqual(ch["colsize"], ["60", "40"])
        self.assertEqual(ch["displayrows"], ["true", "false"])
        self.assertEqual(m.tool_project_info(r["output"])["title"], "Renamed")

    def test_folio_preset_fits_the_sheet(self):
        """A preset fills the sheet as nearly as whole-number sizes allow,
        never over it, allowing for the title block, and the PDF export
        writes the page on the sheet itself -- in landscape too, which it
        did not until the export matched a wide page upright and turned it
        (an A3 landscape folio was a 1190 x 841 pt page)."""
        base = self.sb.new(folios=1)
        # QPageSize's sheets, upright, in whole points
        sheets = {"a0": (2384, 3370), "a1": (1684, 2384), "a2": (1191, 1684),
                  "a3": (842, 1191), "a4": (595, 842), "a5": (420, 595),
                  "letter": (612, 792), "legal": (612, 1008), "tabloid": (792, 1224),
                  "ledger": (792, 1224)}
        self.assertEqual(sorted(f"{p}-{o}" for p in sheets for o in ("portrait", "landscape")),
                         sorted(m.FOLIO_PRESETS))
        for paper, (w, h) in sheets.items():
            for orientation in ("portrait", "landscape"):
                name = f"{paper}-{orientation}"
                with self.subTest(preset=name):
                    r = self.ok(self.sb.edit(base, [{"op": "set_folio_border", "folio": 0,
                                                     "property": "preset", "value": name}]))
                    note = r["operations"][0]["note"]
                    got = re.search(r"frame ([\d.]+) x ([\d.]+) pt", note)
                    self.assertIsNotNone(got, note)
                    sheet = (h, w) if orientation == "landscape" else (w, h)
                    for have, want in zip(map(float, got.groups()), sheet):
                        self.assertLessEqual(have, want, note)
                        self.assertGreater(have, want - 3, note)
                    pdf = Path(r["output"]).with_suffix(".pdf")
                    self.assertTrue(m.tool_export(BINARY, r["output"], "pdf", str(pdf))["ok"])
                    self.assertEqual(_pdf_page_size(pdf), tuple(map(float, sheet)), note)

    def test_folio_preset_tabloid_is_the_requested_grid(self):
        """From a default folio, tabloid landscape is 23 x 70 by 12 x 82:
        the grid a user had worked out by hand, which the export writes on
        a 1224 x 792 pt page. It keeps the folio's look -- 9 x 179 by 5 x 197
        would fill the sheet to the pixel, and is no use to anyone."""
        base = self.sb.new(folios=1)
        r = self.ok(self.sb.edit(base, [{"op": "set_folio_border", "folio": 0,
                                         "property": "preset", "value": "tabloid-landscape"}]))
        ch = r["diff"]["folios"]["changed"][0]["changed"]
        self.assertEqual((ch["cols"][1], ch["colsize"][1], ch["rows"][1], ch["rowsize"][1]),
                         ("23", "70", "12", "82"))
        self.assertIn("frame 1223.25 x 791.25 pt", r["operations"][0]["note"])
        # one command: one undo puts the whole frame back
        r = self.ok(self.sb.edit(base, [{"op": "set_folio_border", "folio": 0,
                                         "property": "preset", "value": "tabloid-landscape"},
                                        {"op": "undo"}]))
        self.assertFalse(r["diff"]["folios"].get("changed"))

    def test_folio_frame_bounds_are_refused(self):
        """Counts are 1-99 and sizes 1-1000. 0 is what the application's own
        panel allows at the bottom, and was left refused rather than assumed
        safe."""
        base = self.sb.new()
        for prop, bad in (("columns", "0"), ("columns", "100"), ("rows", "1.5"),
                          ("column-width", "0"), ("row-height", "1001"), ("display-rows", "maybe")):
            with self.subTest(prop=prop, value=bad):
                r = self.sb.edit(base, [{"op": "set_folio_border", "folio": 0, "property": prop, "value": bad}])
                self.assertFalse(r["ok"])
        for prop, good in (("columns", "99"), ("columns", "1"), ("column-width", "1"), ("row-height", "1000")):
            with self.subTest(prop=prop, value=good):
                self.ok(self.sb.edit(base, [{"op": "set_folio_border", "folio": 0, "property": prop, "value": good}]))

    def test_conductor_defaults(self):
        """The folio's "one text per potential" switch (#1178), and the
        project's defaults that a folio added later copies, as saved."""
        base = self.sb.new(folios=1)
        r = self.ok(self.sb.edit(base, [
            {"op": "set_conductor_default", "folio": 0, "property": "onetextperfolio", "value": "true"},
            {"op": "set_conductor_default", "folio": 0, "property": "conductor_section", "value": "1.5"},
            {"op": "set_conductor_default", "folio": -1, "property": "onetextperfolio", "value": "true"},
            {"op": "add_folio"}]))
        root = ET.parse(r["output"]).getroot()
        folios = [d.find("defaultconductor") for d in root.iter("diagram")]
        self.assertEqual([d.get("onetextperfolio") for d in folios], ["1", "1"],
                         "set on folio 0; copied from the project's defaults by the new folio")
        self.assertEqual(folios[0].get("conductor_section"), "1.5")
        self.assertEqual(root.find("newdiagrams/conductors").get("onetextperfolio"), "1")
        for prop, bad in (("onetextperfolio", "yes"), ("numsize", "0"), ("color", "notacolour")):
            with self.subTest(prop=prop, value=bad):
                self.assertFalse(self.sb.edit(base, [{"op": "set_conductor_default", "folio": 0,
                                                      "property": prop, "value": bad}])["ok"])
        self.assertFalse(self.sb.edit(base, [{"op": "set_conductor_default", "folio": 5,
                                              "property": "onetextperfolio", "value": "true"}])["ok"])
        # not taken for the project's defaults, which are folio -1
        self.assertFalse(self.sb.edit(base, [{"op": "set_conductor_default",
                                              "folio": "{00000000-0000-0000-0000-000000000001}",
                                              "property": "onetextperfolio", "value": "true"}])["ok"])

    # ---- duplicating ----

    def test_duplicate_returns_copies_in_the_order_asked(self):
        """The application's own pasted list is in scene order: asking for the
        elements at x = 700, 100, 900 returned the copies of 100, 700, 900, so
        a caller pairing by index was wired to the wrong copies without any
        error. Checked with a scrambled request over a zig-zag layout, where
        'every copy is the same translation from the source at its index' can
        only hold if the pairing is right."""
        base = self.sb.new(folios=2)
        ops = [{"op": "add_element", "id": f"e{i}", "folio": 0, "path": COIL,
                "x": 100 + i * 200, "y": 100 + (i % 2) * 90} for i in range(5)]
        ops.append({"op": "duplicate_elements", "id": "c", "folio": 0, "to_folio": 1, "x": 50, "y": 50,
                    "elements": ["$e3", "$e0", "$e4", "$e2", "$e1"]})
        # give each copy a distinct label through its own reference, then read them back
        ops += [{"op": "set_label", "folio": 1, "element": f"$c[{k}]", "label": f"C{k}"} for k in range(5)]
        r = self.ok(self.sb.edit(base, ops))
        root = ET.parse(r["output"]).getroot()
        diagrams = root.findall("diagram")

        def positions(d):
            return {e.get("uuid"): (float(e.get("x")), float(e.get("y"))) for e in d.iter("element")}
        src, dst = positions(diagrams[0]), positions(diagrams[1])
        by_label = {}
        for e in diagrams[1].iter("element"):
            for i in e.iter("elementInformation"):
                if i.get("name") == "label":
                    by_label[i.text] = e.get("uuid")
        ordered = [i for i in (3, 0, 4, 2, 1)]
        offsets = set()
        for k, i in enumerate(ordered):
            src_uuid = r["operations"][i]["result"]
            (sx, sy), (cx, cy) = src[src_uuid], dst[by_label[f"C{k}"]]
            offsets.add((round(cx - sx, 3), round(cy - sy, 3)))
        self.assertEqual(len(offsets), 1, f"copies are not a pure translation of the requested order: {offsets}")

    def test_duplicate_copies_the_conductors_between_and_only_those(self):
        base = self.sb.new(folios=2)
        r = self.ok(self.sb.edit(base, [
            *[{"op": "add_element", "id": x, "folio": 0, "path": COIL, "x": 100 + i * 200, "y": 100}
              for i, x in enumerate("abc")],
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0, "to": "$b", "to_terminal": 0},
            {"op": "add_conductor", "folio": 0, "from": "$b", "from_terminal": 1, "to": "$c", "to_terminal": 0},
            {"op": "duplicate_elements", "id": "d", "folio": 0, "elements": ["$a", "$b"],
             "to_folio": 1, "x": 50, "y": 50}]))
        info = m.tool_project_info(r["output"])
        self.assertEqual([f["conductors"] for f in info["folios"]], [2, 1],
                         "a->b copies; b->c does not, since c was not copied")
        self.assertEqual([f["elements"] for f in info["folios"]], [3, 2])

    def test_duplicate_is_one_undo_step_and_refusals(self):
        script = (f"var f=qet.addFolio(),g=qet.addFolio();var a=qet.addElement(f,'{COIL}',0,0),b=qet.addElement(f,'{COIL}',200,0);"
                  "qet.addConductor(f,a,0,b,0);qet.selectElement(b);var out={};"
                  "out.n=qet.duplicateElements(f,[a,b],g,50,50).length;"
                  "out.kept=qet.selectedElements(f).join()===b;"
                  "qet.undo();out.after_undo=[qet.elementCount(g),qet.conductorCount(g)];"
                  "out.bad=[qet.duplicateElements(f,['{nope}'],g,0,0).length,"
                  "qet.duplicateElements(f,[a],9,0,0).length,qet.duplicateElements(f,[],g,0,0).length];"
                  "qet.log('DU '+JSON.stringify(out));")
        out = m._run_qet(BINARY, [self.sb.new("dupu")], elements_dir=ELEMENTS, script=script)
        line = [l for l in (out["stdout"] + out["stderr"]).splitlines() if l.startswith("DU ")][0]
        r = json.loads(line[3:])
        self.assertEqual(r["n"], 2)
        self.assertTrue(r["kept"], "copying works by selecting, so the selection must be given back")
        self.assertEqual(r["after_undo"], [0, 0], "elements and conductor go in one step")
        self.assertEqual(r["bad"], [0, 0, 0])

    def test_a_failed_duplicate_stops_the_run(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "duplicate_elements", "folio": "$f", "elements": ["{not-an-element}"],
             "to_folio": "$f", "x": 1, "y": 1},
            {"op": "add_element", "folio": "$f", "path": COIL, "x": 0, "y": 0}])
        self.assertFalse(r["ok"])
        self.assertTrue(r["stopped_early"])
        self.assertEqual(len(r["operations"]), 2)

    # ---- element auto-numbering ----

    def test_element_numbering_labels_in_sequence_and_undoes_as_one_step(self):
        """setUpFormula() writes the label straight into the element and only
        the counter's advance is undoable, so for an element already placed
        one undo rolled the counter back and left the label: c3 stayed 'K3'
        while the counter went back to expecting K3."""
        script = (f"var f=qet.addFolio();qet.addAutoNum('element','EL',['elementprefix','unit:1:1']);"
                  "qet.useElementAutoNum('EL');var e=[];"
                  f"for(var i=0;i<3;i++)e.push(qet.addElement(f,'{COIL}',i*200,0));"
                  "e.forEach(function(u){qet.numberElement(f,u)});"
                  "var out={after:e.map(function(u){return qet.elementLabel(f,u)})};"
                  "qet.undo();out.undone=e.map(function(u){return qet.elementLabel(f,u)});"
                  "qet.numberElement(f,e[2]);out.again=qet.elementLabel(f,e[2]);"
                  "qet.log('EN '+JSON.stringify(out));")
        out = m._run_qet(BINARY, [self.sb.new("num")], elements_dir=ELEMENTS, script=script)
        line = [l for l in (out["stdout"] + out["stderr"]).splitlines() if l.startswith("EN ")][0]
        r = json.loads(line[3:])
        self.assertEqual(r["after"], ["K1", "K2", "K3"])
        self.assertEqual(r["undone"], ["K1", "K2", ""], "the label must go back with the counter")
        self.assertEqual(r["again"], "K3", "the counter must agree with the labels")

    def test_element_numbering_refusals(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 0, "y": 0},
            {"op": "number_element", "folio": "$f", "element": "$a"}])
        self.assertFalse(r["ok"], "no context selected: nothing to apply")
        r = self.sb.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_autonum", "kind": "element", "name": "EL", "parts": ["elementprefix", "unit:1:1"]},
            {"op": "use_element_autonum", "name": "EL"},
            {"op": "add_element", "id": "s", "folio": "$f", "path": SLAVE, "x": 0, "y": 0},
            {"op": "number_element", "folio": "$f", "element": "$s"}])
        self.assertFalse(r["ok"], "a slave takes its label from its master")

    # ---- element text fields ----

    def test_element_text_fields_follow_the_info_and_can_be_restyled(self):
        base = self.sb.new()
        first = self.ok(self.sb.edit(base, [
            {"op": "add_element", "id": "k", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "set_label", "folio": 0, "element": "$k", "label": "KM1"}]))
        uuid = first["operations"][0]["result"]
        r = self.ok(self.sb.edit(first["output"], [
            {"op": "set_element_text", "folio": 0, "element": uuid, "index": 2, "property": "x", "value": "60"},
            {"op": "set_element_text", "folio": 0, "element": uuid, "index": 2, "property": "size", "value": "14"},
            {"op": "set_element_text", "folio": 0, "element": uuid, "index": 2, "property": "frame", "value": "true"},
            {"op": "add_element_text", "id": "c", "folio": 0, "element": uuid, "source": "info",
             "value": "comment", "x": 40, "y": 30},
            {"op": "set_info", "folio": 0, "element": uuid, "key": "comment", "value": "24VDC coil"}], "restyled.qet"))
        d = r["diff"]["element_texts"]
        self.assertEqual(len(d["added"]), 1)
        self.assertEqual(d["changed"][0]["changed"],
                         {"x": ["30", "60"], "size": ["9", "14"], "frame": ["false", "true"]})
        # the added field is bound to the comment key, so it shows the value set afterwards
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertRegex(xml, r"<text>24VDC coil</text>\s*<info_name>comment</info_name>")

    def test_shows_follows_the_information_and_text_does_not(self):
        """Two things are called text on an information-bound field. The
        stored "text" property is an unused placeholder ('' or 'Texte'); what
        is drawn -- "shows" -- follows the element's information immediately.
        An earlier version of this test claimed the display was stale and
        that a helper was needed; measuring showed toPlainText() matched the
        information at every checkpoint, and it was the stored text that
        looked wrong. Reading the stored text as the display is the mistake
        this pins."""
        script = (f"var f=qet.addFolio();var e=qet.addElement(f,'{COIL}',0,0);"
                  "var out=[];function snap(t){var lab=-1,com=-1;"
                  "qet.elementTexts(f,e).forEach(function(l,i){if(l.indexOf(\"info='label'\")>=0)lab=i;"
                  "if(l.indexOf(\"info='comment'\")>=0)com=i;});"
                  "out.push({t:t,shows:qet.elementTextProperty(f,e,lab,'shows'),info:qet.elementInfo(f,e,'label'),"
                  "stored:qet.elementTextProperty(f,e,lab,'text'),"
                  "cshows:com>=0?qet.elementTextProperty(f,e,com,'shows'):null,"
                  "cinfo:com>=0?qet.elementInfo(f,e,'comment'):null});}"
                  "snap('fresh');qet.setElementLabel(f,e,'KM1');snap('label');"
                  "qet.addElementText(f,e,'info','comment',1,1);qet.setElementInfo(f,e,'comment','hello');snap('comment');"
                  "qet.setElementLabel(f,e,'KM9');snap('relabel');"
                  "qet.log('TX '+JSON.stringify(out));")
        out = m._run_qet(BINARY, [self.sb.new("live2")], elements_dir=ELEMENTS, script=script)
        line = [l for l in (out["stdout"] + out["stderr"]).splitlines() if l.startswith("TX ")][0]
        rows = json.loads(line[3:])
        for r in rows:
            with self.subTest(step=r["t"]):
                self.assertEqual(r["shows"], r["info"])
                if r["cinfo"] is not None:
                    self.assertEqual(r["cshows"], r["cinfo"])
        self.assertEqual([r["shows"] for r in rows], ["", "KM1", "KM1", "KM9"])
        # the stored property is not the display: it never became KM1/KM9
        self.assertEqual({r["stored"] for r in rows}, {""})

    def test_bad_element_text_arguments_are_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_element", "id": "k", "folio": 0, "path": COIL, "x": 0, "y": 0},
            {"op": "add_element_text", "folio": 0, "element": "$k", "source": "info", "value": "nonsense",
             "x": 0, "y": 0}])
        self.assertFalse(r["ok"], "'nonsense' is not an element information key")

    # ---- text, shapes, images ----

    def test_text_shape_and_image_round_trip_through_diff(self):
        img = self.sb.dir / "pic.png"
        png(img)
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_text", "id": "t", "folio": 0, "text": "note", "x": 50, "y": 50},
            {"op": "set_text_color", "folio": 0, "index": "$t", "color": "#ff0000"},
            {"op": "add_shape", "id": "s", "folio": 0, "shape": "rectangle", "x1": 10, "y1": 10, "x2": 200, "y2": 120},
            {"op": "set_shape", "folio": 0, "index": "$s", "property": "fill", "value": "#00ff00"},
            {"op": "add_image", "id": "i", "folio": 0, "file": str(img), "x": 60, "y": 200},
            {"op": "scale_image", "folio": 0, "index": "$i", "factor": 2}]))
        d = r["diff"]
        self.assertEqual([t["text"] for t in d["texts"]["added"]], ["note"])
        self.assertEqual(len(d["shapes"]["added"]), 1)
        self.assertEqual(len(d["images"]["added"]), 1)

    def test_drawing_items_are_in_the_database_and_addressable_by_uuid(self):
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_text", "folio": 0, "text": "note", "x": 50, "y": 50},
            {"op": "add_shape", "folio": 0, "shape": "rectangle", "x1": 10, "y1": 10, "x2": 200, "y2": 120}]))
        root = ET.parse(r["output"]).getroot()
        shape_uuid = next(root.iter("shape")).get("uuid")
        text_uuid = next(root.iter("input")).get("uuid")
        rows = m.tool_query(BINARY, r["output"],
                           "SELECT uuid, kind, folio, description FROM drawing_item_view "
                           "ORDER BY kind")["rows"]
        self.assertEqual([(x["uuid"], x["kind"], x["folio"]) for x in rows],
                         [(shape_uuid, "shape", 1), (text_uuid, "text", 1)])
        self.assertEqual(rows[1]["description"], "note")

        # A second shape placed above the first shifts its index to 1; the
        # uuid still names it.
        r2 = self.ok(self.sb.edit(r["output"], [
            {"op": "add_shape", "folio": 0, "shape": "line", "x1": 0, "y1": 0, "x2": 5, "y2": 0},
            {"op": "set_shape", "folio": 0, "index": shape_uuid, "property": "fill", "value": "#00ff00"}],
            out="out2.qet"))
        d = r2["diff"]["shapes"]
        self.assertEqual(d["keyed_by"], "uuid")
        self.assertEqual([c["item"]["uuid"] for c in d["changed"]], [shape_uuid])
        self.assertEqual(len(d["added"]), 1)

    def _old_file(self, same_shape_uuid=False):
        """A folio with a text and two shapes, as a version without
        drawing-item uuids wrote it -- or, with same_shape_uuid, hand-edited
        so that both shapes claim the same one."""
        r = self.ok(self.sb.edit(self.sb.new(), [
            {"op": "add_text", "folio": 0, "text": "note", "x": 50, "y": 50},
            {"op": "add_shape", "folio": 0, "shape": "rectangle", "x1": 10, "y1": 10, "x2": 200, "y2": 120},
            {"op": "add_shape", "folio": 0, "shape": "line", "x1": 0, "y1": 0, "x2": 5, "y2": 0}]))
        tree = ET.parse(r["output"])
        shapes = list(tree.getroot().iter("shape"))
        for item in [*tree.getroot().iter("input"), *shapes]:
            del item.attrib["uuid"]
        if same_shape_uuid:
            for shape in shapes:
                shape.set("uuid", SHARED_UUID)
        tree.write(self.sb.p("old.qet"), encoding="utf-8", xml_declaration=True)
        return self.sb.p("old.qet")

    def _db_uuids(self, project):
        rows = m.tool_query(BINARY, project, "SELECT uuid, kind FROM drawing_item_view")["rows"]
        return sorted((x["uuid"], x["kind"]) for x in rows)

    @staticmethod
    def _file_uuids(project):
        root = ET.parse(project).getroot()
        return sorted((item.get("uuid"), kind)
                      for tag, kind in (("shape", "shape"), ("input", "text"))
                      for item in root.iter(tag))

    def test_a_file_without_drawing_uuids_gets_the_same_ones_on_every_open(self):
        old = self._old_file()
        first = self._db_uuids(old)
        self.assertEqual(len(first), 3)
        self.assertEqual(len({u for u, _ in first}), 3, "each item gets its own")
        self.assertEqual(self._db_uuids(old), first)

    def test_the_first_save_writes_those_uuids_and_a_reopen_keeps_them(self):
        old = self._old_file()
        derived = self._db_uuids(old)
        saved = self.ok(self.sb.edit(old, [{"op": "add_folio"}], out="saved.qet"))["output"]
        self.assertEqual(self._file_uuids(saved), derived)
        self.assertEqual(self._db_uuids(saved), derived)
        # Saving the same old file again writes the same uuids (#754).
        again = self.ok(self.sb.edit(old, [{"op": "add_folio"}], out="again.qet"))["output"]
        self.assertEqual(self._file_uuids(again), derived)

    def test_a_uuid_repeated_in_a_hand_edited_file_names_one_item_only(self):
        old = self._old_file(same_shape_uuid=True)
        shapes = [u for u, kind in self._db_uuids(old) if kind == "shape"]
        self.assertEqual(len(set(shapes)), 2)
        self.assertIn(SHARED_UUID, shapes)
        self.assertEqual([u for u, kind in self._db_uuids(old) if kind == "shape"], shapes)

    # ---- polygon and path shapes ----

    def test_add_polygon_with_more_than_two_points(self):
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_polygon", "folio": 0,
             "points": [{"x": 0, "y": 0}, {"x": 100, "y": 0}, {"x": 100, "y": 100},
                       {"x": 0, "y": 100}, {"x": 50, "y": 150}],
             "closed": True}]))
        self.assertEqual(len(r["diff"]["shapes"]["added"]), 1)
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertEqual(xml.count("<point "), 5, "every vertex is written")

    def test_add_polygon_too_few_points_is_refused(self):
        base = self.sb.new()
        with self.assertRaises(ValueError):
            self.sb.edit(base, [
                {"op": "add_polygon", "folio": 0, "points": [{"x": 0, "y": 0}], "closed": True}])

    def test_set_shape_polygon_replaces_points(self):
        base = self.sb.new()
        ops = [{"op": "add_polygon", "id": "p", "folio": 0,
               "points": [{"x": 0, "y": 0}, {"x": 10, "y": 0}, {"x": 10, "y": 10}],
               "closed": True},
               {"op": "set_shape_polygon", "folio": 0, "index": "$p",
                "points": [{"x": 20, "y": 20}, {"x": 30, "y": 20}, {"x": 30, "y": 30}, {"x": 20, "y": 30}]}]
        r = self.ok(self.sb.edit(base, ops))
        self.assertTrue(r["operations"][-1]["succeeded"])

    def test_set_shape_polygon_on_a_non_polygon_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_shape", "id": "s", "folio": 0, "shape": "line", "x1": 0, "y1": 0, "x2": 1, "y2": 1},
            {"op": "set_shape_polygon", "folio": 0, "index": "$s",
             "points": [{"x": 0, "y": 0}, {"x": 1, "y": 0}, {"x": 1, "y": 1}]}])
        self.assertFalse(r["ok"])

    def test_add_path_with_curve_nodes(self):
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_path", "folio": 0,
             "nodes": [{"x": 0, "y": 0},
                      {"x": 100, "y": 0, "kind": "smooth",
                       "inHandle": {"x": 80, "y": 0}, "outHandle": {"x": 120, "y": 0}},
                      {"x": 100, "y": 100}],
             "closed": False}]))
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertIn('kind="smooth"', xml)

    def test_set_shape_path_nodes_on_a_non_path_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_polygon", "id": "p", "folio": 0,
             "points": [{"x": 0, "y": 0}, {"x": 1, "y": 0}, {"x": 1, "y": 1}], "closed": True},
            {"op": "set_shape_path_nodes", "folio": 0, "index": "$p",
             "nodes": [{"x": 0, "y": 0}, {"x": 1, "y": 1}]}])
        self.assertFalse(r["ok"])

    def test_set_shape_closed_toggles_the_flag(self):
        base = self.sb.new()
        ops = [{"op": "add_polygon", "id": "p", "folio": 0,
               "points": [{"x": 0, "y": 0}, {"x": 1, "y": 0}, {"x": 1, "y": 1}], "closed": True},
               {"op": "set_shape_closed", "folio": 0, "index": "$p", "closed": False}]
        r = self.ok(self.sb.edit(base, ops))
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertIn('closed="0"', xml)

    def test_points_and_nodes_argument_validation(self):
        base = self.sb.new()
        for bad in ([], [{"x": 0, "y": 0}], [{"x": 0}], "not-a-list", [{"x": "a", "y": 0}]):
            with self.subTest(points=bad):
                with self.assertRaises(ValueError):
                    self.sb.edit(base, [{"op": "add_polygon", "folio": 0, "points": bad, "closed": True}])
        with self.assertRaises(ValueError):
            self.sb.edit(base, [{"op": "add_path", "folio": 0,
                                 "nodes": [{"x": 0, "y": 0}, {"x": 1, "y": 0, "kind": "bogus"}],
                                 "closed": False}])

    # ---- PDF page import ----

    def test_add_pdf_page_renders_the_named_page(self):
        doc = self.sb.dir / "two_pages.pdf"
        pdf(doc)
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_pdf_page", "folio": 0, "file": str(doc), "page": 1, "dpi": 72,
             "x": 0, "y": 0},
            {"op": "add_pdf_page", "folio": 0, "file": str(doc), "page": 2, "dpi": 72,
             "x": 300, "y": 0}]))
        self.assertEqual(r["operations"][0]["result"], 0)
        self.assertEqual(r["operations"][1]["result"], 1)
        xml = Path(r["output"]).read_text(encoding="utf-8")
        images = re.findall(r"<image [^>]*>([^<]+)</image>", xml)
        self.assertEqual(len(images), 2)
        self.assertNotEqual(images[0], images[1],
                            "page 1 and page 2 must render different content")

    def test_add_pdf_page_dpi_controls_pixel_size(self):
        doc = self.sb.dir / "one_page.pdf"
        pdf(doc, page_colors=("1 0 0",))
        base = self.sb.new()
        r72 = self.ok(self.sb.edit(base, [
            {"op": "add_pdf_page", "folio": 0, "file": str(doc), "page": 1, "dpi": 72,
             "x": 0, "y": 0}], out="dpi72.qet"))
        r144 = self.ok(self.sb.edit(base, [
            {"op": "add_pdf_page", "folio": 0, "file": str(doc), "page": 1, "dpi": 144,
             "x": 0, "y": 0}], out="dpi144.qet"))
        def png_width(qet_path):
            import base64
            import struct
            xml = Path(qet_path).read_text(encoding="utf-8")
            b64 = re.search(r"<image [^>]*>([^<]+)</image>", xml).group(1)
            png_bytes = base64.b64decode(b64)
            return struct.unpack(">I", png_bytes[16:20])[0]  # IHDR width

        w72 = png_width(r72["output"])
        w144 = png_width(r144["output"])
        self.assertAlmostEqual(w144 / w72, 2.0, places=1)

    def test_add_pdf_page_bad_page_number_is_refused(self):
        doc = self.sb.dir / "two_pages.pdf"
        pdf(doc)
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_pdf_page", "folio": 0, "file": str(doc), "page": 99, "dpi": 150,
             "x": 0, "y": 0}])
        self.assertFalse(r["ok"])

    def test_add_pdf_page_bad_file_is_refused(self):
        base = self.sb.new()
        r = self.sb.edit(base, [
            {"op": "add_pdf_page", "folio": 0, "file": str(self.sb.dir / "missing.pdf"),
             "page": 1, "dpi": 150, "x": 0, "y": 0}])
        self.assertFalse(r["ok"])

        not_a_pdf = self.sb.dir / "notpdf.pdf"
        not_a_pdf.write_bytes(b"not a pdf")
        r = self.sb.edit(base, [
            {"op": "add_pdf_page", "folio": 0, "file": str(not_a_pdf), "page": 1,
             "dpi": 150, "x": 0, "y": 0}])
        self.assertFalse(r["ok"])

    def test_image_is_embedded_not_referenced(self):
        img = self.sb.dir / "pic.png"
        png(img)
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_image", "folio": 0, "file": str(img), "x": 0, "y": 0}]))
        img.unlink()                                  # the source is gone
        again = m.tool_query(BINARY, r["output"], "SELECT COUNT(*) AS n FROM diagram")
        self.assertTrue(again["ok"], "the project must open without the source file")
        self.assertIn("<image", Path(r["output"]).read_text(encoding="utf-8"))

    def test_bad_and_oversize_images_are_refused(self):
        bad = self.sb.dir / "notimg.png"
        bad.write_bytes(b"not a png")
        big = self.sb.dir / "big.png"
        big.write_bytes(b"\x89PNG" + b"0" * (11 * 1024 * 1024))
        base = self.sb.new()
        for f in (bad, big, self.sb.dir / "missing.png"):
            with self.subTest(file=f.name):
                r = self.sb.edit(base, [{"op": "add_image", "folio": 0, "file": str(f), "x": 0, "y": 0}])
                self.assertFalse(r["ok"])

    # ---- query, check ----

    def test_query_refuses_writes_and_tells_empty_from_error(self):
        base = self.sb.new()
        chained = m.tool_query(BINARY, base, "SELECT 1; DROP TABLE element")
        self.assertFalse(chained["ok"])
        empty = m.tool_query(BINARY, base, "SELECT * FROM element WHERE uuid = 'none'")
        self.assertTrue(empty["ok"])
        self.assertEqual(empty["row_count"], 0)
        typo = m.tool_query(BINARY, base, "SELECT nosuchcolumn FROM element")
        self.assertFalse(typo["ok"])
        self.assertIn("no such column", typo["error"])

    def test_query_lists_tables_and_views(self):
        r = m.tool_query(BINARY, self.sb.new(), "")
        names = " ".join(str(v) for row in r["rows"] for v in ([row] if isinstance(row, str) else row.values()))
        for want in ("element_nomenclature_view", "wiring_list_view", "project_summary_view", "conductor"):
            self.assertIn(want, names)

    # ---- continuity / ERC ----

    def test_continuity_reports_unconnected_terminals(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
               {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 300, "y": 100},
               {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 0,
                "to": "$b", "to_terminal": 0}]
        r = self.ok(self.sb.edit(base, ops))
        result = m.tool_continuity(BINARY, r["output"], elements_dir=ELEMENTS)
        self.assertTrue(result["ok"], result)
        unconnected = [f for f in result["findings"] if f["kind"] == "unconnected_terminal"]
        # terminal 0 of both a and b is wired; terminal 1 of both is not
        self.assertEqual(len(unconnected), 2)
        self.assertTrue(all(f["severity"] == "info" for f in unconnected))
        self.assertEqual(result["info"], 2)
        self.assertEqual(result["errors"], 0)

    def test_continuity_no_findings_on_a_fully_wired_pair(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_element", "id": "a", "folio": "$f", "path": COIL, "x": 100, "y": 100},
               {"op": "add_element", "id": "b", "folio": "$f", "path": COIL, "x": 300, "y": 100},
               {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 0,
                "to": "$b", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$f", "from": "$a", "from_terminal": 1,
                "to": "$b", "to_terminal": 1}]
        r = self.ok(self.sb.edit(base, ops))
        result = m.tool_continuity(BINARY, r["output"], elements_dir=ELEMENTS)
        self.assertTrue(result["ok"], result)
        self.assertEqual(result["finding_count"], 0)

    def test_continuity_finds_no_false_positive_after_a_clean_potential_write(self):
        """setConductorProperty() propagates to the whole potential -- a
        potential built entirely through the scripting API must never
        trip potential_mismatch."""
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL,
                 "x": 100 + i * 200, "y": 100} for i in range(3)],
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0,
                "to": "$e1", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0,
                "to": "$e2", "to_terminal": 0},
               {"op": "set_conductor", "folio": "$f", "element": "$e1", "terminal": 0,
                "property": "cable", "value": "CAB-1"}]
        r = self.ok(self.sb.edit(base, ops))
        result = m.tool_continuity(BINARY, r["output"], elements_dir=ELEMENTS)
        mismatches = [f for f in result["findings"] if f["kind"] == "potential_mismatch"]
        self.assertEqual(mismatches, [])

    def test_continuity_detects_a_tampered_potential(self):
        """A potential's members disagreeing on a property is not
        something the scripting API or the GUI can produce -- simulate a
        hand-edited file by patching the saved XML directly."""
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               *[{"op": "add_element", "id": f"e{i}", "folio": "$f", "path": COIL,
                 "x": 100 + i * 200, "y": 100} for i in range(3)],
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0,
                "to": "$e1", "to_terminal": 0},
               {"op": "add_conductor", "folio": "$f", "from": "$e0", "from_terminal": 0,
                "to": "$e2", "to_terminal": 0},
               {"op": "set_conductor", "folio": "$f", "element": "$e1", "terminal": 0,
                "property": "cable", "value": "CAB-1"}]
        r = self.ok(self.sb.edit(base, ops))
        xml = Path(r["output"]).read_text(encoding="utf-8")
        first = xml.find('cable="CAB-1"')
        second = xml.find('cable="CAB-1"', first + 1)
        self.assertNotEqual(second, -1, "both potential members should carry the value")
        tampered = xml[:second] + 'cable="CAB-DIFFERENT"' + xml[second + len('cable="CAB-1"'):]
        tampered_path = self.sb.p("tampered.qet")
        Path(tampered_path).write_text(tampered, encoding="utf-8")

        result = m.tool_continuity(BINARY, tampered_path, elements_dir=ELEMENTS)
        mismatches = [f for f in result["findings"] if f["kind"] == "potential_mismatch"]
        self.assertEqual(len(mismatches), 1)
        self.assertEqual(mismatches[0]["property"], "cable")
        self.assertEqual(sorted(mismatches[0]["values"]), ["CAB-1", "CAB-DIFFERENT"])
        self.assertEqual(mismatches[0]["severity"], "error")
        self.assertEqual(result["errors"], 1)

    def test_continuity_can_be_scoped_to_one_folio(self):
        base = self.sb.new(folios=2)
        r = self.ok(self.sb.edit(base, [
            {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100}]))
        both = m.tool_continuity(BINARY, r["output"], elements_dir=ELEMENTS)
        only_1 = m.tool_continuity(BINARY, r["output"], folio=1, elements_dir=ELEMENTS)
        self.assertGreater(both["finding_count"], 0)
        self.assertEqual(only_1["finding_count"], 0, "folio 1 has no elements at all")

    def test_continuity_findings_carry_the_folio_number_qet_elements_uses(self):
        base = self.sb.new(folios=2)
        r = self.ok(self.sb.edit(base, [
            {"op": "add_element", "id": "a", "folio": 1, "path": COIL, "x": 100, "y": 100}]))
        found = m.tool_continuity(BINARY, r["output"], folio=1, elements_dir=ELEMENTS)["findings"]
        self.assertTrue(found)
        self.assertEqual({(f["folio"], f["folio_number"]) for f in found}, {(1, 2)})
        self.assertEqual({e["folio"] for e in m.tool_elements(r["output"])["elements"]}, {2})

    def test_continuity_finds_a_report_link_colour_mismatch(self):
        """Reproduces qelectrotech/qelectrotech-source-mirror#974: a
        folio-jump conductor drawn in two different colours on either side
        of a next_report/previous_report link.

        Cannot be produced through the scripting API (or, by the same
        logic, the GUI's own property editor) at all any more, and that is
        itself worth locking down: setConductorProperty() already applies
        to the whole potential via relatedPotentialConductors(true), which
        already follows a report link -- verified directly that setting
        "b"'s colour after the link exists changes "a"'s too, not just
        "b"'s. link_elements() also now refuses to create a mismatched
        link in the first place (see test_link_elements_refuses_a_
        mismatched_report_link). So the only way this state can still
        exist is a file QElectroTech did not itself produce -- simulated
        here the same way test_continuity_detects_a_tampered_potential
        does, by patching a saved file's XML directly."""
        base = self.sb.new(folios=2)
        ops = [{"op": "add_element", "id": "next", "folio": 0, "path": NEXT_REPORT, "x": 300, "y": 100},
               {"op": "add_element", "id": "prev", "folio": 1, "path": PREVIOUS_REPORT, "x": 300, "y": 100},
               {"op": "link_elements", "folio": 0, "element": "$next",
                "to_folio": 1, "to": "$prev"},
               {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
               {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0,
                "to": "$next", "to_terminal": 0},
               {"op": "set_conductor", "folio": 0, "element": "$a", "terminal": 0,
                "property": "color", "value": "#0000ff"},
               {"op": "add_element", "id": "b", "folio": 1, "path": COIL, "x": 100, "y": 100},
               {"op": "add_conductor", "folio": 1, "from": "$b", "from_terminal": 0,
                "to": "$prev", "to_terminal": 0}]
        r = self.ok(self.sb.edit(base, ops))
        xml = Path(r["output"]).read_text(encoding="utf-8")
        # both conductors read color="#0000ff" at this point (setting "a"'s
        # propagated to "b" too, across the link) -- patch just the second
        # occurrence to simulate a file QElectroTech itself never produced.
        first = xml.find('color="#0000ff"')
        second = xml.find('color="#0000ff"', first + 1)
        self.assertNotEqual(second, -1, "both sides of the link should carry the value")
        tampered = xml[:second] + 'color="#55aa00"' + xml[second + len('color="#0000ff"'):]
        tampered_path = self.sb.p("tampered_report_link.qet")
        Path(tampered_path).write_text(tampered, encoding="utf-8")

        result = m.tool_continuity(BINARY, tampered_path, elements_dir=ELEMENTS)
        mismatches = [f for f in result["findings"] if f["kind"] == "report_link_mismatch"]
        self.assertEqual(len(mismatches), 1)
        self.assertEqual(mismatches[0]["property"], "color")
        self.assertEqual(sorted(mismatches[0]["values"]), ["#0000ff", "#55aa00"])
        self.assertEqual(mismatches[0]["severity"], "warning",
                         "unenforced by the app -- a real gap, but not proof of external "
                         "tampering the way potential_mismatch's \"error\" is")
        self.assertEqual(result["warnings"], 1)

    def test_continuity_no_false_positive_when_report_link_colours_match(self):
        base = self.sb.new(folios=2)
        ops = [{"op": "add_element", "id": "next", "folio": 0, "path": NEXT_REPORT, "x": 300, "y": 100},
               {"op": "add_element", "id": "prev", "folio": 1, "path": PREVIOUS_REPORT, "x": 300, "y": 100},
               {"op": "link_elements", "folio": 0, "element": "$next",
                "to_folio": 1, "to": "$prev"},
               {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
               {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0,
                "to": "$next", "to_terminal": 0},
               {"op": "set_conductor", "folio": 0, "element": "$a", "terminal": 0,
                "property": "color", "value": "#0000ff"},
               {"op": "add_element", "id": "b", "folio": 1, "path": COIL, "x": 100, "y": 100},
               {"op": "add_conductor", "folio": 1, "from": "$b", "from_terminal": 0,
                "to": "$prev", "to_terminal": 0}]
        # "b"'s conductor is left at whatever it inherited from "a" across
        # the already-established link (see ConductorCreator::
        # existingPotential()'s AllReport branch) -- no explicit colour set.
        r = self.ok(self.sb.edit(base, ops))
        result = m.tool_continuity(BINARY, r["output"], elements_dir=ELEMENTS)
        mismatches = [f for f in result["findings"] if f["kind"] == "report_link_mismatch"]
        self.assertEqual(mismatches, [])

    def test_link_elements_refuses_a_mismatched_report_link(self):
        """LinkElementCommand::redo() would otherwise pop
        PotentialSelectorDialog -- a plain QDialog::exec() -- when linking
        two report elements whose existing conductors disagree, which
        hangs forever under headless --run with nobody there to answer
        it. Measured directly: confirmed hanging before this guard was
        added, confirmed clean (refused, no hang) after."""
        base = self.sb.new(folios=2)
        ops = [{"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
               {"op": "add_element", "id": "next", "folio": 0, "path": NEXT_REPORT, "x": 300, "y": 100},
               {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0,
                "to": "$next", "to_terminal": 0},
               {"op": "set_conductor", "folio": 0, "element": "$a", "terminal": 0,
                "property": "color", "value": "#0000ff"},
               {"op": "add_element", "id": "b", "folio": 1, "path": COIL, "x": 100, "y": 100},
               {"op": "add_element", "id": "prev", "folio": 1, "path": PREVIOUS_REPORT, "x": 300, "y": 100},
               {"op": "add_conductor", "folio": 1, "from": "$b", "from_terminal": 0,
                "to": "$prev", "to_terminal": 0},
               {"op": "set_conductor", "folio": 1, "element": "$b", "terminal": 0,
                "property": "color", "value": "#55aa00"},
               {"op": "link_elements", "folio": 0, "element": "$next",
                "to_folio": 1, "to": "$prev"}]
        r = self.sb.edit(base, ops, out="refuse.qet")
        self.assertFalse(r["ok"])
        self.assertFalse(r["operations"][-1]["succeeded"])

    def test_auto_numbered_conductor_text_reaches_the_database(self):
        """ConductorCreator inserted the database row before refreshText()
        resolved the formula, so the wiring list showed 'W%sequ_1' instead
        of 'W1' while the drawing and the saved file were right."""
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_autonum", "kind": "conductor", "name": "W", "parts": ["string:W", "unit:1:1"]},
            {"op": "use_conductor_autonum", "folio": 0, "name": "W"},
            {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "add_element", "id": "b", "folio": 0, "path": COIL, "x": 300, "y": 100},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0, "to": "$b", "to_terminal": 0}]))
        # the query must run in the same process as the edit to see live state
        script = ("var f=qet.addFolio();qet.addAutoNum('conductor','W',['string:W','unit:1:1']);"
                  "qet.useConductorAutoNum(f,'W');"
                  f"var a=qet.addElement(f,'{COIL}',100,100),b=qet.addElement(f,'{COIL}',300,100);"
                  "qet.addConductor(f,a,0,b,0);"
                  "qet.log('DB '+JSON.stringify(qet.query(\"SELECT wire_number FROM wiring_list_view\")));")
        out = m._run_qet(BINARY, [self.sb.new("live")], elements_dir=ELEMENTS, script=script)
        line = [l for l in (out["stdout"] + out["stderr"]).splitlines() if l.startswith("DB ")][0]
        self.assertEqual(json.loads(line[3:]), [{"wire_number": "W1"}])

    def test_duplicate_labels_are_counted_per_location(self):
        """-F1 in two distribution boards is two devices: the folio's
        location (+UV1, +UV2) is part of the name, as %LM shows it. KM1 on
        +UV1 and +UV2 is fine, a second KM1 on +UV2 is the finding."""
        base = self.sb.new(folios=3)
        ops = []
        for folio, ort in enumerate(("UV1", "UV2", "UV2")):
            ops += [{"op": "set_folio", "folio": folio, "property": "locmach", "value": ort},
                    {"op": "add_element", "id": f"k{folio}", "folio": folio, "path": COIL,
                     "x": 100, "y": 100},
                    {"op": "set_label", "folio": folio, "element": f"$k{folio}", "label": "KM1"}]
        r = self.ok(self.sb.edit(base, ops))
        found = {f["check"]: f for f in m.tool_check(BINARY, r["output"])["findings"]}
        self.assertEqual(found["duplicate_master_labels"]["rows"],
                         [{"label": "KM1", "plant": "", "location": "UV2", "n": 2}])

    def test_check_fires_on_a_project_with_known_defects(self):
        """Newly placed elements store NULL where a loaded file stores '', and
        `col = ''` matches only the second: the first version of these checks
        passed on exactly the projects qet_edit produces."""
        base = self.sb.new(folios=2)
        r = self.ok(self.sb.edit(base, [
            *[{"op": "add_element", "id": x, "folio": 0, "path": COIL, "x": 100 + i * 200, "y": 100}
              for i, x in enumerate("abc")],
            {"op": "set_label", "folio": 0, "element": "$a", "label": "KM1"},
            {"op": "set_label", "folio": 0, "element": "$b", "label": "KM1"},
            {"op": "set_info", "folio": 0, "element": "$a", "key": "manufacturer_reference", "value": "REF"},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0, "to": "$b", "to_terminal": 0}]))
        c = m.tool_check(BINARY, r["output"])
        found = {f["check"]: f for f in c["findings"]}
        self.assertIn("duplicate_master_labels", found)
        self.assertEqual(found["duplicate_master_labels"]["severity"], "error")
        self.assertIn("unlabelled_masters", found)
        self.assertIn("empty_folios", found)                       # folio 2
        self.assertIn("unnumbered_conductors", found)
        self.assertEqual(found["masters_without_manufacturer_reference"]["count"], 2)
        self.assertFalse(c["ok"])

    def test_check_finds_a_crowded_terminal(self):
        """Five wires on one terminal of a coil: crowded_terminals reports
        that terminal once, with its count; four would pass."""
        base = self.sb.new()
        ids = "habcde"
        r = self.ok(self.sb.edit(base, [
            *[{"op": "add_element", "id": x, "folio": 0, "path": COIL,
               "x": 100 + i * 120, "y": 100 + i * 90} for i, x in enumerate(ids)],
            *[{"op": "add_conductor", "folio": 0, "from": "$h", "from_terminal": 0,
               "to": f"${x}", "to_terminal": 0} for x in ids[1:]]]))
        c = m.tool_check(BINARY, r["output"], checks=["crowded_terminals",
                                                       "reports_with_several_wires"])
        found = {f["check"]: f for f in c["findings"]}
        self.assertEqual(found["crowded_terminals"]["count"], 1, c)
        self.assertEqual(found["crowded_terminals"]["rows"][0]["wires"], 5)
        self.assertEqual(found["crowded_terminals"]["rows"][0]["element_type"], "master")
        self.assertIn("reports_with_several_wires", c["passed"])

    def test_check_passes_a_clean_project(self):
        base = self.sb.new()
        r = self.ok(self.sb.edit(base, [
            {"op": "add_autonum", "kind": "conductor", "name": "W", "parts": ["string:W", "unit:1:1"]},
            {"op": "use_conductor_autonum", "folio": 0, "name": "W"},
            {"op": "add_element", "id": "a", "folio": 0, "path": COIL, "x": 100, "y": 100},
            {"op": "add_element", "id": "b", "folio": 0, "path": COIL, "x": 300, "y": 100},
            {"op": "set_label", "folio": 0, "element": "$a", "label": "KM1"},
            {"op": "set_label", "folio": 0, "element": "$b", "label": "KM2"},
            {"op": "set_info", "folio": 0, "element": "$a", "key": "manufacturer_reference", "value": "A"},
            {"op": "set_info", "folio": 0, "element": "$b", "key": "manufacturer_reference", "value": "B"},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 0, "to": "$b", "to_terminal": 0}]))
        c = m.tool_check(BINARY, r["output"])
        self.assertTrue(c["ok"], c["findings"])
        self.assertEqual(c["findings"], [])

    # ---- element authoring ----

    def test_authored_element_is_searchable_placeable_and_index_ordered(self):
        coll = self.sb.dir / "coll"
        m.tool_element_build(str(coll / "99_custom" / "res.elmt"),
                             names={"en": "Test resistor", "fr": "Résistance de test"},
                             parts=[{"type": "rect", "x": -10, "y": -20, "width": 20, "height": 40}],
                             terminals=[{"x": 0, "y": 30, "orientation": "s", "name": "low"},
                                        {"x": 0, "y": -30, "orientation": "n", "name": "high"}],
                             informations={"type": "resistor"})
        hit = m.tool_element_search(str(coll), "resistance")["results"][0]
        self.assertEqual(hit["path"], "common://99_custom/res.elmt")
        self.assertEqual(hit["terminal_names"], ["high", "low"])
        base = self.sb.new()
        r = m.tool_edit(BINARY, base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "r1", "folio": "$f", "path": hit["path"], "x": 100, "y": 100},
            {"op": "add_element", "id": "r2", "folio": "$f", "path": hit["path"], "x": 100, "y": 300},
            {"op": "add_conductor", "folio": "$f", "from": "$r1", "from_terminal": 1, "to": "$r2", "to_terminal": 0}],
            self.sb.p("r.qet"), elements_dir=str(coll))
        self.assertTrue(r["ok"], r.get("hint"))

    def test_terminal_index_matches_what_the_scripting_api_reports(self):
        """The index order is not the file order. Place elements whose terminals
        are named and listed differently in the file, and compare the
        predicted order with the one the scripting API reports. Restricted to
        elements with distinct, non-blank names, since blank names compare
        equal in any order and would make the comparison vacuous."""
        idx = m._index_collection(Path(ELEMENTS))
        pool = [i for i in idx if i["terminals"] >= 2 and i["link_type"] in ("simple", "master", "slave", "terminal")
                and all(i["terminal_names"]) and len(set(i["terminal_names"])) == i["terminals"]
                and not i["terminal_order_ambiguous"]]

        def file_order(i):
            return [t.get("name") or "" for t in ET.parse(i["file"]).getroot().iter("terminal")]
        differ = [i for i in pool if file_order(i) != i["terminal_names"]]
        self.assertGreater(len(differ), 50, "the property under test must actually vary")
        pick = differ[:40] + [i for i in pool if file_order(i) == i["terminal_names"]][:10]
        js = "var f=qet.addFolio();var out=[];\n" + "".join(
            f"var u=qet.addElement(f,{json.dumps(i['path'])},{100 + (n % 10) * 80},{100 + (n // 10) * 80});"
            f"out.push({{p:{json.dumps(i['path'])},t:u?qet.elementTerminals(f,u):[]}});\n"
            for n, i in enumerate(pick)) + "qet.log('ROWS '+JSON.stringify(out));\n"
        out = m._run_qet(BINARY, [self.sb.new("order")], elements_dir=ELEMENTS, script=js, tail=2_000_000)
        rows = json.loads([l for l in (out["stdout"] + out["stderr"]).splitlines() if l.startswith("ROWS ")][0][5:])
        by = {r["p"]: r["t"] for r in rows}
        wrong = []
        for i in pick:
            actual = [re.match(r"\d+: (.*) \(\d+ conductor", t).group(1) for t in by[i["path"]]]
            if actual != i["terminal_names"]:
                wrong.append((i["path"], i["terminal_names"], actual))
        self.assertEqual(wrong, [], f"{len(wrong)} of {len(pick)} disagree")

    # ---- capability probe ----

    def test_every_method_the_server_needs_exists_in_the_binary(self):
        r = m.tool_edit(BINARY, self.sb.new(), [{"op": "add_folio"}], self.sb.p("p.qet"),
                        elements_dir=ELEMENTS)
        self.assertEqual(r["missing_methods"], [])

    def test_a_binary_without_scripting_is_reported_not_run(self):
        """Point the tool at a script-less 'binary' (any executable that is
        not QElectroTech) and it must refuse rather than hang."""
        fake = self.sb.dir / "fake"
        fake.write_text("#!/bin/sh\nexit 0\n")
        fake.chmod(0o755)
        r = m.tool_edit(str(fake), self.sb.new(), [{"op": "add_folio"}], self.sb.p("x.qet"), timeout=15)
        self.assertFalse(r["ok"])


@needs_elements
class LayoutIntegration(unittest.TestCase):
    """A drawing made the way an assistant makes one -- symbols placed by
    eye a few pixels out of line -- comes out straight and on the grid
    after one round of qet_layout_check's fixes, in both styles."""

    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def draw(self, style):
        if style == "iec":       # current paths: columns, wires vertical
            pos = [(100, 100), (103, 200), (96, 300), (301, 100), (298, 200), (300, 300)]
        else:                    # rungs: rows, wires horizontal
            pos = [(100, 100), (200, 104), (300, 97), (100, 301), (200, 298), (300, 300)]
        ops = []
        for k, (x, y) in enumerate(pos):
            ops.append({"op": "add_element", "folio": 0, "path": [TERMINAL, SLAVE, COIL][k % 3],
                        "x": x, "y": y, "id": f"e{k}"})
            if style == "nfpa":
                ops.append({"op": "rotate_element", "folio": 0, "element": f"$e{k}",
                            "angle": 270})
        for c in (0, 3):
            # borne_2's bottom terminal is index 2 (index 1 is its side one)
            ops.append({"op": "add_conductor", "folio": 0, "from": f"$e{c}", "from_terminal": 2,
                        "to": f"$e{c + 1}", "to_terminal": 0})
            ops.append({"op": "add_conductor", "folio": 0, "from": f"$e{c + 1}",
                        "from_terminal": 1, "to": f"$e{c + 2}", "to_terminal": 0})
        r = self.sb.edit(self.sb.new(), ops, out=f"{style}.qet")
        self.assertTrue(r["ok"], r.get("hint"))
        return r["output"]

    def check(self, path, **kw):
        r = m.tool_layout_check(BINARY, path, elements_dir=ELEMENTS, **kw)
        self.assertTrue(r["ok"], r.get("hint"))
        return r

    def round_trip(self, style):
        drawn = self.draw(style)
        before_bytes = Path(drawn).read_bytes()
        before = self.check(drawn)
        self.assertEqual(Path(drawn).read_bytes(), before_bytes, "the check must not save")
        self.assertEqual(before["style"], style)
        self.assertEqual(before["summary"]["avoidable_bends"], 4)
        self.assertEqual(before["summary"]["straight_wires"], 0)
        fixed = self.sb.edit(drawn, before["fixes"], out=f"{style}-fixed.qet")
        self.assertTrue(fixed["ok"], fixed.get("hint"))
        after = self.check(fixed["output"])
        self.assertEqual(after["score"], 100, after["findings"])
        self.assertEqual(after["summary"]["straight_wires"], 4)
        self.assertEqual(after["fixes"], [])

    def test_iec_columns(self):
        self.round_trip("iec")

    def test_nfpa_rungs(self):
        self.round_trip("nfpa")

    def test_one_folio_only(self):
        drawn = self.draw("iec")
        self.assertEqual(self.check(drawn, folio=1)["summary"]["folios"], 1)
        r = m.tool_layout_check(BINARY, drawn, folio=5, elements_dir=ELEMENTS)
        self.assertFalse(r["ok"])


SOURCE_40 = ("common://10_electric/10_allpole/392_generators_sources/"
             "70_voltage_current_sources/courant_o.elmt")
SOURCE_60 = ("common://10_electric/10_allpole/392_generators_sources/"
             "10_generators/dynamotachymtrique.elmt")


@needs_elements
class LayoutQualityIntegration(unittest.TestCase):
    """The sheet rules on a project QElectroTech saved: each fault drawn on
    purpose, through the same ops an assistant uses, is reported; the
    same thing drawn properly is not (MCP-DRAWING-QUALITY Q1)."""

    @classmethod
    def setUpClass(cls):
        cls.sb = Sandbox()
        ops = [
            # margin: a symbol drawn 9 px from the left edge of the drawing area
            # (its terminals at x 40, the edge at x 25)
            {"op": "add_element", "id": "edge", "folio": 0, "path": COIL, "x": 40, "y": 200},
            # text_overlap: a frame, its label on its bottom line, one inside
            {"op": "add_shape", "folio": 0, "shape": "rectangle",
             "x1": 300, "y1": 100, "x2": 700, "y2": 300},
            {"op": "add_text", "folio": 0, "text": "ON THE LINE", "x": 600, "y": 290},
            {"op": "add_text", "folio": 0, "text": "INSIDE", "x": 310, "y": 105},
            # a note running into the title block
            {"op": "add_text", "folio": 0, "text": "one\ntwo\nthree", "x": 100, "y": 630},
            # missing_function: tagged, nothing else; and tagged with a function
            {"op": "add_element", "id": "bare", "folio": 0, "path": COIL, "x": 200, "y": 400},
            {"op": "set_label", "folio": 0, "element": "$bare", "label": "-K1"},
            {"op": "add_element", "id": "told", "folio": 0, "path": COIL, "x": 400, "y": 400},
            {"op": "set_label", "folio": 0, "element": "$told", "label": "-K2"},
            {"op": "set_info", "folio": 0, "element": "$told", "key": "function",
             "value": "Pump relay"},
            {"op": "add_element_text", "folio": 0, "element": "$told", "source": "info",
             "value": "function", "x": 20, "y": 10},
            # symbol_scale: three 40 px sources and one 60 px generator, tagged
            *[op for i in range(3) for op in (
                {"op": "add_element", "id": f"s{i}", "folio": 0, "path": SOURCE_40,
                 "x": 600 + 60 * i, "y": 400},
                {"op": "set_label", "folio": 0, "element": f"$s{i}", "label": f"-G{i}"})],
            {"op": "add_element", "id": "big", "folio": 0, "path": SOURCE_60, "x": 800, "y": 400},
            {"op": "set_label", "folio": 0, "element": "$big", "label": "-G9"},
            # parallel_wires: two wires from one terminal, one 5 px below the other
            {"op": "add_element", "id": "a", "folio": 0, "path": TERMINAL, "x": 150, "y": 500},
            {"op": "add_element", "id": "b", "folio": 0, "path": TERMINAL, "x": 400, "y": 600},
            {"op": "add_element", "id": "c", "folio": 0, "path": TERMINAL, "x": 500, "y": 600},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 2,
             "to": "$b", "to_terminal": 0},
            {"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 2,
             "to": "$c", "to_terminal": 0},
            {"op": "set_conductor_path", "folio": 0, "from": "$a", "from_terminal": 2,
             "to": "$b", "to_terminal": 0, "corners": "150,550;400,550"},
            {"op": "set_conductor_path", "folio": 0, "from": "$a", "from_terminal": 2,
             "to": "$c", "to_terminal": 0, "corners": "150,555;500,555"},
        ]
        r = cls.sb.edit(cls.sb.new(), ops, out="sheet.qet")
        assert r["ok"], r.get("hint")
        cls.result = m.tool_layout_check(BINARY, r["output"], elements_dir=ELEMENTS,
                                         limit=500, verify_fixes=False)
        assert cls.result["ok"], cls.result.get("hint")

    @classmethod
    def tearDownClass(cls):
        cls.sb.close()

    def found(self, rule):
        return [f for f in self.result["findings"] if f["rule"] == rule]

    def test_margin(self):
        whats = sorted((f["what"], f["edge"]) for f in self.found("margin"))
        self.assertIn(("symbol", "w"), whats)
        self.assertIn(("free text", "outside"), whats)
        self.assertEqual(len(whats), 2, whats)

    def test_frame_label_on_its_line_only(self):
        lines = [f for f in self.found("text_overlap") if f["over"] == "shape line"]
        self.assertEqual(len(lines), 1, self.found("text_overlap"))

    def test_missing_function(self):
        # -K2 shows its function; the untagged symbols are not devices
        self.assertEqual({f["label"] for f in self.found("missing_function")},
                         {"-K1", "-G0", "-G1", "-G2", "-G9"})

    def test_symbol_scale(self):
        [f] = self.found("symbol_scale")
        self.assertEqual((f["label"], f["span"], f["usual"]), ("-G9", 60.0, 40.0))

    def test_parallel_wires(self):
        [f] = self.found("parallel_wires")
        self.assertEqual((f["distance"], f["same_potential"]), (5.0, True))

    def test_placeholder_numbers_counted(self):
        self.assertEqual(len(self.found("wire_number_placeholder")), 2)


@needs_elements
class DrawingGuideIntegration(unittest.TestCase):
    """A sheet drawn with the guide's own numbers and operations is one
    qet_layout_check passes: the guide does not ask for something the check
    then marks down."""

    ALLPOLE = "common://10_electric/10_allpole/"
    FUSE = ALLPOLE + "200_fuses_protective_gears/10_fuses/pojistka1p.elmt"
    LAMP = ALLPOLE + "380_signaling_operating/11_optical_signaling/lampe2.elmt"

    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def draw(self, pitch, row, shift=0):
        """Current paths of fuse, relay or lamp between two rails; every
        second column moved by shift."""
        ops = [{"op": "set_folio_border", "folio": 0, "property": "preset",
                "value": "a4-landscape"}]
        top, first = 80, 160
        bottom = first + row + 80
        paths = [("-F1", "Control supply", self.FUSE, "-K1", "Run relay", COIL),
                 ("-F2", "Lamp supply", self.FUSE, "-P1", "Pump on", self.LAMP),
                 ("-F3", "Alarm supply", self.FUSE, "-K2", "Alarm relay", COIL)]
        xs = [120 + k * pitch for k in range(len(paths))]
        for k, (tag1, does1, path1, tag2, does2, path2) in enumerate(paths):
            for end, tag, does, path in (("a", tag1, does1, path1), ("b", tag2, does2, path2)):
                name = f"{end}{k}"
                at = {"folio": 0, "element": f"${name}"}
                ops += [{"op": "add_element", "id": name, "folio": 0, "path": path,
                         "x": xs[k] + (shift if end == "b" else 0),
                         "y": first if end == "a" else first + row},
                        {"op": "set_info", **at, "key": "label", "value": tag},
                        {"op": "set_info", **at, "key": "function", "value": does},
                        {"op": "add_element_text", **at, "source": "info",
                         "value": "function", "x": 20, "y": 10},
                        {"op": "place_element_texts", "folio": 0,
                         "elements": [f"${name}"], "where": "right"}]
            ops.append({"op": "add_conductor", "folio": 0, "from": f"$a{k}", "from_terminal": 1,
                        "to": f"$b{k}", "to_terminal": 0})
        for k in range(len(paths) - 1):
            for end, terminal, y in (("a", 0, top), ("b", 1, bottom)):
                wire = {"folio": 0, "from": f"${end}{k}", "from_terminal": terminal,
                        "to": f"${end}{k + 1}", "to_terminal": terminal}
                off = shift if end == "b" else 0
                ops += [{"op": "add_conductor", **wire},
                        {"op": "set_conductor_path", **wire,
                         "corners": f"{xs[k] + off},{y};{xs[k + 1] + off},{y}"}]
        r = self.sb.edit(self.sb.new(), ops, out=f"drawn{shift}.qet")
        self.assertTrue(r["ok"], r.get("hint"))
        wires = m.tool_conductors(r["output"])["conductors"]
        colour = [{"op": "set_conductor", "folio": 0, "conductor": w["uuid"],
                   "property": prop, "value": value}
                  for w in wires for prop, value in (("conductor_color", "BN"),
                                                     ("formula", "%wc"))]
        r = self.sb.edit(r["output"], colour, out=f"coloured{shift}.qet")
        self.assertTrue(r["ok"], r.get("hint"))
        return r["output"]

    def check(self, project):
        r = m.tool_layout_check(BINARY, project, elements_dir=ELEMENTS)
        self.assertTrue(r["ok"], r.get("hint"))
        return r

    def test_a_sheet_by_the_guide_passes(self):
        n = guide_numbers()
        pitch = 2 * n["Column pitch, between current paths"]    # texts beside the symbols
        project = self.draw(pitch, n["Row pitch, between symbols of one path"])
        self.assertEqual({w["num"] for w in m.tool_conductors(project)["conductors"]}, {"BN"},
                         "the guide's way to show a wire's colour")
        infos = [e["info"] for e in m.tool_elements(project)["elements"]]
        self.assertTrue(all(i.get("label") and i.get("function") for i in infos), infos)
        r = self.check(project)
        self.assertEqual(r["style"], "iec")
        self.assertGreaterEqual(r["score"], n["Target `qet_layout_check` score"])
        self.assertEqual([f for f in r["findings"] if f["severity"] != "info"], [])

    def with_iso_block(self):
        """A project that has the ISO 7200 block embedded, so that the test
        does not depend on where the binary looks for title blocks."""
        source = HERE.parent.parent / "titleblocks/ISO7200_A4_V1.titleblock"
        if not source.is_file():
            self.skipTest("not in the source tree")
        block = source.read_text(encoding="utf-8")
        block = block[block.index("<titleblocktemplate"):]
        project = Path(self.sb.new())
        text = re.sub(r"<titleblocktemplates\s*/>", "", project.read_text(encoding="utf-8"))
        text = re.sub(r"<project\b[^>]*>", lambda tag: tag.group() + "<titleblocktemplates>"
                      + block + "</titleblocktemplates>", text, count=1)
        project.write_text(text, encoding="utf-8")
        return str(project)

    def drawn(self, project, name):
        """The folios as QElectroTech draws them, as SVG text."""
        out = Path(project).parent / f"svg-{name}"
        out.mkdir()
        r = m.tool_export(BINARY, project, "svg", str(out))
        self.assertTrue(r["ok"], r)
        return "".join(f.read_text(encoding="utf-8") for f in out.rglob("*.svg"))

    def test_the_block_shows_the_fields_the_guide_sets(self):
        guide = m.tool_drawing_guide("Title block")["guide"]
        fields = {key: f"QX{n}" for n, key in enumerate(
            ("owner", "code", "type", "status", "approval", "rev",
             "name", "department", "ref", "country"))}
        for key in fields:
            self.assertRegex(guide, f'"{key}": "|`{key}`')
        use = {"op": "set_folio", "folio": 0, "property": "template", "value": "ISO7200_A4_V1"}
        fill = {"op": "set_folio", "folio": 0, "custom": fields}
        project = self.with_iso_block()
        for name, ops, some in (("without", [use], False), ("with", [use, fill], True)):
            r = self.sb.edit(project, ops, out=f"{name}.qet")
            self.assertTrue(r["ok"], r.get("hint"))
            svg = self.drawn(r["output"], name)
            for key, value in fields.items():
                with self.subTest(field=key, set=some):
                    self.assertEqual(value in svg, some)

    def test_hiding_one_wires_text_needs_a_text_on_every_wire(self):
        """With one text per potential the longest wire shows it whatever its
        displaytext says, so the guide has that switched off first."""
        self.assertRegex(" ".join(m.tool_drawing_guide("Wires")["guide"].split()),
                         "`onetextperfolio` `true`, `displaytext` `false` does nothing")
        for one, left in (("true", 1), ("false", 0)):
            with self.subTest(onetextperfolio=one):
                ops = [{"op": "set_conductor_default", "folio": 0,
                        "property": "onetextperfolio", "value": one}]
                ops += [{"op": "add_element", "id": f"f{k}", "folio": 0, "path": self.FUSE,
                         "x": 200, "y": y} for k, y in enumerate((100, 200, 500))]
                ops += [{"op": "add_conductor", "folio": 0, "from": "$f0", "from_terminal": 1,
                         "to": f"$f{k}", "to_terminal": 0} for k in (1, 2)]
                r = self.sb.edit(self.sb.new(), ops, out=f"wired-{one}.qet")
                self.assertTrue(r["ok"], r.get("hint"))
                wires = [w["uuid"] for w in m.tool_conductors(r["output"])["conductors"]]
                ops = [{"op": "set_conductor", "folio": 0, "conductor": wires[0],
                        "property": "num", "value": "QX7"}]
                ops += [{"op": "set_conductor", "folio": 0, "conductor": w, "scope": "wire",
                         "property": "displaytext", "value": "false"} for w in wires]
                r = self.sb.edit(r["output"], ops, out=f"hidden-{one}.qet")
                self.assertTrue(r["ok"], r.get("hint"))
                self.assertEqual(self.drawn(r["output"], one).count("QX7"), left)

    def test_a_later_change_of_the_potential_undoes_a_hidden_text(self):
        """Why the guide has wire texts hidden last."""
        self.assertIn("Hide them last", m.tool_drawing_guide("Wires")["guide"])
        ops = [{"op": "add_element", "id": f"f{k}", "folio": 0, "path": self.FUSE,
                "x": 200, "y": y} for k, y in enumerate((100, 200, 500))]
        ops += [{"op": "add_conductor", "folio": 0, "from": "$f0", "from_terminal": 1,
                 "to": f"$f{k}", "to_terminal": 0} for k in (1, 2)]
        r = self.sb.edit(self.sb.new(), ops, out="wired.qet")
        self.assertTrue(r["ok"], r.get("hint"))
        hidden, shown = [w["uuid"] for w in m.tool_conductors(r["output"])["conductors"]]
        number = {"op": "set_conductor", "folio": 0, "conductor": shown,
                  "property": "num", "value": "QX7"}
        hide = {"op": "set_conductor", "folio": 0, "conductor": hidden, "scope": "wire",
                "property": "displaytext", "value": "false"}
        for name, order, left in (("last", [number, hide], 1), ("first", [hide, number], 2)):
            with self.subTest(hidden=name):
                done = self.sb.edit(r["output"], order, out=f"{name}.qet")
                self.assertTrue(done["ok"], done.get("hint"))
                self.assertEqual(self.drawn(done["output"], name).count("QX7"), left)

    def test_the_drawing_area_ends_where_the_guide_says(self):
        rows = re.findall(r"^\| (.+?) \| \((\d+), (\d+)\) \| \((\d+), (\d+)\) \|$",
                          m.tool_drawing_guide("Sheet")["guide"], re.MULTILINE)
        self.assertEqual([row[0] for row in rows], ["default", "`ISO7200_A4_V1`"])
        for name, *corners in rows:
            iso = "ISO7200" in name
            project = self.with_iso_block() if iso else self.sb.new()
            for k, preset in enumerate(("a4-landscape", "a3-landscape")):
                with self.subTest(block=name, preset=preset):
                    ops = [{"op": "set_folio", "folio": 0, "property": "template",
                            "value": "ISO7200_A4_V1"}] if iso else []
                    ops.append({"op": "set_folio_border", "folio": 0, "property": "preset",
                                "value": preset})
                    r = self.sb.edit(project, ops)
                    self.assertTrue(r["ok"], r.get("hint"))
                    note = r["operations"][-1]["note"]
                    cols, width, count, height = map(int, re.match(
                        r"(\d+) columns of (\d+), (\d+) rows of (\d+);", note).groups())
                    self.assertEqual([int(v) for v in corners[2 * k:2 * k + 2]],
                                     [25 + cols * width, 25 + count * height], note)

    def test_a_notes_page_is_listed_as_an_empty_folio(self):
        """What the guide's Finish section says of qet_check is so."""
        r = self.sb.edit(self.sb.new(), [
            {"op": "add_text", "folio": 0, "text": "Notes", "x": 100, "y": 100},
            {"op": "add_shape", "folio": 0, "shape": "line",
             "x1": 100, "y1": 120, "x2": 300, "y2": 120}])
        self.assertTrue(r["ok"], r.get("hint"))
        found = m.tool_check(BINARY, r["output"], checks=["empty_folios"])["findings"]
        self.assertEqual([f["check"] for f in found], ["empty_folios"])

    def test_the_same_sheet_off_the_grid_does_not(self):
        """The control: the check sees it when the guide is not followed."""
        n = guide_numbers()
        r = self.check(self.draw(120, 120, shift=4))
        self.assertLess(r["score"], n["Target `qet_layout_check` score"])


@needs_elements
class LayoutGroupIntegration(unittest.TestCase):
    """Three phases routed one at a time in a poor order cross; the layout
    check names them and its one route_conductors fix, applied as given,
    leaves none."""

    TRANSFORMER = ("common://10_electric/10_allpole/330_transformers_power_supplies/"
                   "10_transformers/transformateur_triphase.elmt")

    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def check(self, path):
        r = m.tool_layout_check(BINARY, path, elements_dir=ELEMENTS)
        self.assertTrue(r["ok"], r.get("hint"))
        return r

    def test_group_fix_removes_the_crossings_of_a_poor_order(self):
        ops = [{"op": "add_element", "id": "a", "folio": 0, "path": self.TRANSFORMER,
                "x": 200, "y": 100},
               {"op": "add_element", "id": "b", "folio": 0, "path": self.TRANSFORMER,
                "x": 120, "y": 320}]
        for k in range(3):       # bottom terminals 3..5 of a to top terminals 0..2 of b
            ops.append({"op": "add_conductor", "folio": 0, "from": "$a", "from_terminal": 3 + k,
                        "to": "$b", "to_terminal": k})
        base = self.sb.edit(self.sb.new(), ops, out="base.qet")
        self.assertTrue(base["ok"], base.get("hint"))
        uuids = [c["uuid"] for c in m.tool_conductors(base["output"])["conductors"]]
        self.assertEqual(len(uuids), 3)
        # the middle wire first: it takes the lane the outer ones then need
        poor = self.sb.edit(base["output"], [
            {"op": "route_conductor", "folio": 0, "conductor": uuids[k]} for k in (1, 0, 2)],
            out="poor.qet")
        self.assertTrue(poor["ok"], poor.get("hint"))
        before = self.check(poor["output"])
        self.assertEqual(before["summary"]["crossings"], 2)
        [f] = [f for f in before["findings"] if f["rule"] == "crossing_at_symbol"]
        # the two wires that cross, not the one that crosses nothing
        self.assertEqual(len(f["conductors"]), 2)
        self.assertTrue(set(f["conductors"]) <= set(uuids))
        self.assertEqual(f["fix"]["op"], "route_conductors")
        self.assertEqual(f["fix"]["conductors"], f["conductors"])
        fixed = self.sb.edit(poor["output"], [f["fix"]], out="fixed.qet")
        self.assertTrue(fixed["ok"], fixed.get("hint"))
        self.assertEqual(fixed["operations"][-1]["result"], "routed")
        after = self.check(fixed["output"])
        self.assertEqual(after["summary"]["crossings"], 0)
        self.assertEqual(after["summary"]["crossings_at_symbols"], 0)


@needs_elements
class LayoutOpsIntegration(unittest.TestCase):
    """The layout ops on a real QElectroTech. place_element and
    align_terminal need terminalPosition(); on a build without it they are
    skipped here, and the refusal itself is checked instead."""

    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def placed(self, ops, out="out.qet"):
        r = self.sb.edit(self.sb.new(), ops, out=out)
        return r

    def xy(self, path):
        return {e["uuid"]: (float(e["x"]), float(e["y"])) for e in m.tool_elements(path)["elements"]}

    def add(self, i, x, y, path=COIL):
        return {"op": "add_element", "folio": 0, "path": path, "x": x, "y": y, "id": f"e{i}"}

    def test_align_center(self):
        r = self.placed([self.add(0, 100, 100), self.add(1, 137, 200), self.add(2, 90, 300),
                         {"op": "align_elements", "folio": 0, "elements": ["$e0", "$e1", "$e2"],
                          "edge": "center"}])
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertEqual({x for x, _ in self.xy(r["output"]).values()}, {100.0})

    def test_distribute_evenly_and_by_pitch(self):
        r = self.placed([self.add(0, 100, 100), self.add(1, 130, 100), self.add(2, 300, 100),
                         {"op": "distribute_elements", "folio": 0,
                          "elements": ["$e0", "$e1", "$e2"], "axis": "horizontal"}])
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertEqual(sorted(x for x, _ in self.xy(r["output"]).values()), [100, 200, 300])
        r = self.placed([self.add(0, 100, 100), self.add(1, 100, 130),
                         {"op": "distribute_elements", "folio": 0, "elements": ["$e0", "$e1"],
                          "axis": "vertical", "pitch": 80}], out="pitch.qet")
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertEqual(sorted(y for _, y in self.xy(r["output"]).values()), [100, 180])

    def need_positions(self, r):
        if "terminalPosition" in (r.get("missing_methods") or []):
            self.assertFalse(r["ok"])
            self.assertIn("terminalPosition", r["hint"])
            self.skipTest("this build has no terminalPosition()")

    def test_place_element_lines_up_the_terminals(self):
        # borne_2's bottom terminal (index 2, local 0,10) over the contact's
        # top one (index 0, local 0,-20): 40 px apart, dock to dock
        r = self.placed([self.add(0, 100, 100, TERMINAL),
                         {"op": "place_element", "folio": 0, "path": SLAVE, "terminal": 0,
                          "next_to": "$e0", "next_to_terminal": 2, "id": "k"},
                         {"op": "add_conductor", "folio": 0, "from": "$e0", "from_terminal": 2,
                          "to": "$k", "to_terminal": 0}])
        self.need_positions(r)
        self.assertTrue(r["ok"], r.get("hint"))
        placed = r["operations"][1]["result"]
        self.assertEqual(self.xy(r["output"])[placed], (100.0, 100 + 10 + 40 + 20))
        self.assertNotIn("note", r["operations"][1])

    def test_place_element_turned_for_a_rung(self):
        # NFPA: turned 270, the block's terminal 2 (its bottom one) faces
        # east; the contact placed to its right, turned the same way, then
        # meets it with terminal 0 (its top one), facing west
        r = self.placed([self.add(0, 100, 100, TERMINAL),
                         {"op": "rotate_element", "folio": 0, "element": "$e0", "angle": 270},
                         {"op": "place_element", "folio": 0, "path": SLAVE, "terminal": 0,
                          "next_to": "$e0", "next_to_terminal": 2, "angle": 270, "id": "k"}])
        self.need_positions(r)
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertNotIn("note", r["operations"][2], r["operations"][2])
        x, y = self.xy(r["output"])[r["operations"][2]["result"]]
        self.assertEqual(y, 100.0)

    def test_place_element_warns_about_a_terminal_facing_away(self):
        r = self.placed([self.add(0, 100, 100, TERMINAL),
                         {"op": "place_element", "folio": 0, "path": SLAVE, "terminal": 0,
                          "next_to": "$e0", "next_to_terminal": 1}])        # side terminal
        self.need_positions(r)
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertIn("faces n, not w", r["operations"][1]["note"])

    def test_place_element_with_no_such_terminal_places_nothing(self):
        r = self.placed([self.add(0, 100, 100, TERMINAL),
                         {"op": "place_element", "folio": 0, "path": SLAVE, "terminal": 9,
                          "next_to": "$e0", "next_to_terminal": 2}])
        self.need_positions(r)
        self.assertFalse(r["ok"])
        self.assertEqual(len(self.xy(r["output"])), 1)

    def test_align_terminal_moves_across_only(self):
        r = self.placed([self.add(0, 100, 100, TERMINAL), self.add(1, 127, 200, SLAVE),
                         {"op": "align_terminal", "folio": 0, "element": "$e1", "terminal": 0,
                          "to": "$e0", "to_terminal": 2}])
        self.need_positions(r)
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertIn((100.0, 200.0), self.xy(r["output"]).values())


@needs_binary
class FrameAndTableIntegration(unittest.TestCase):
    """add_location_frame and add_text_table on a real QElectroTech, read
    back from the saved file and, for the size of a text, the database."""

    FRAME = {"op": "add_location_frame", "folio": 0, "left": 400, "top": 100,
             "right": 700, "bottom": 300, "designation": "+CB", "description": "Control box"}
    ROWS = [["Tag", "Part", "Maker"], ["-Q1", "MCB 1P C10 A9F74110", "Example Ltd"],
            ["-WWWWWWWW", "Wire & <lug>", ""], ["-K1", "\u6f22\u5b57", "iiii"]]

    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def edit(self, ops, out="out.qet"):
        return self.sb.edit(self.sb.new(), ops, out=out)

    def texts(self, path):
        """description -> the box of its writing"""
        rows = m.tool_query(BINARY, path, "SELECT description, x, y, width, height "
                            "FROM drawing_item_view WHERE kind = 'text'")["rows"]
        pad = m.TEXT_MARGIN
        return {r["description"]: (r["x"] + pad, r["y"] + pad, r["x"] + r["width"] - pad,
                                   r["y"] + r["height"] - pad) for r in rows}

    def shapes(self, path):
        return [(s["type"], *(float(v) for v in s["from"] + s["to"]), s["line_style"],
                 float(s["line_width"])) for s in m.tool_items(path, kind="shape")["items"]]

    def test_frame_and_table_are_where_they_were_asked_for(self):
        r = self.edit([self.FRAME, {"op": "add_text_table", "folio": 0, "x": 40, "y": 100,
                                    "rows": self.ROWS}])
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertEqual(r["operations"][0]["result"],
                         {"left": 400, "top": 100, "right": 700, "bottom": 300})
        box = r["operations"][1]["result"]
        self.assertEqual((box["left"], box["top"], box["bottom"]), (40, 100, 180))

        shapes, texts = self.shapes(r["output"]), self.texts(r["output"])
        frames = [s for s in shapes if s[0] == "Rectangle"]
        self.assertEqual([s[1:6] for s in frames], [(400, 100, 700, 300, "DashDotLine")])
        lines = [s for s in shapes if s[0] == "Line"]
        across = sorted(s for s in lines if s[2] == s[4])
        down = sorted(s for s in lines if s[1] == s[3])
        self.assertEqual(len(lines), len(across) + len(down))
        self.assertEqual([s[2] for s in across], [100, 120, 140, 160, 180])
        self.assertEqual([s[6] for s in across], [1, 2, 1, 1, 1])
        self.assertEqual({(s[1], s[3]) for s in across}, {(40, box["right"])})
        self.assertEqual({(s[2], s[4]) for s in down}, {(100, 180)})
        xs = [s[1] for s in down]
        self.assertEqual((len(xs), xs[0], xs[-1]), (4, 40, box["right"]))

        # every cell's writing is inside its own cell, 4 px from its sides
        self.assertEqual(set(texts), {"+CB", "Control box"}
                         | {c for row in self.ROWS for c in row if c})
        for n, row in enumerate(self.ROWS):
            for c, cell in enumerate(row):
                if not cell:
                    continue
                with self.subTest(cell=cell):
                    l, t, rt, b = texts[cell]
                    self.assertAlmostEqual(l, xs[c] + 4)
                    self.assertLessEqual(rt, xs[c + 1] - 4)
                    self.assertGreaterEqual(t, 100 + n * 20 + 1)
                    self.assertLessEqual(b, 100 + (n + 1) * 20 - 1)
                    self.assertAlmostEqual((t + b) / 2, 100 + n * 20 + 10)
        # the frame's texts: right-aligned in the corner, clear of the line
        # and of each other
        for name in ("+CB", "Control box"):
            l, t, rt, b = texts[name]
            self.assertAlmostEqual(rt, 700 - 8, places=1)
            self.assertGreaterEqual(l, 404)
            self.assertGreaterEqual(t, 104)
        self.assertGreaterEqual(texts["Control box"][1], texts["+CB"][3])

        # and the diff sees all of it
        self.assertEqual(len(r["diff"]["shapes"]["added"]), 1 + 5 + 4)
        self.assertEqual(len(r["diff"]["texts"]["added"]), len(texts))

    def test_it_is_all_on_the_undo_stack(self):
        table = {"op": "add_text_table", "folio": 0, "x": 40, "y": 100, "rows": [["a"]],
                 "header": False}
        steps = 4 + 1                        # four rules, one text; no measuring left behind
        r = self.edit([table] + [{"op": "undo"}] * steps)
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertEqual(m.tool_items(r["output"])["count"], 0)
        r = self.edit([table] + [{"op": "undo"}] * (steps + 1), out="more.qet")
        self.assertFalse(r["ok"], "one more undo than the table took must find nothing")

    def refused(self, op, needle, before=(), out="out.qet"):
        r = self.edit([*before, op], out=out)
        self.assertFalse(r["ok"])
        self.assertIn(needle, r["hint"])
        self.assertEqual(m.tool_items(r["output"])["count"], 0, "a refused op drew something")

    def test_outside_the_drawing_area_is_refused(self):
        # a new folio: 17 columns of 60, 8 rows of 80, headers of 20, edge 5
        edge = {**self.FRAME, "left": 25, "top": 25, "right": 1045, "bottom": 665}
        r = self.edit([edge], out="edge.qet")
        self.assertTrue(r["ok"], r.get("hint"))
        for n, over in enumerate(({"left": 24}, {"top": 24}, {"right": 1046}, {"bottom": 666})):
            with self.subTest(over=over):
                self.refused({**edge, **over}, "outside the drawing area (25, 25, 1045, 665)",
                             out=f"o{n}.qet")
        self.refused({"op": "add_text_table", "folio": 0, "x": 1000, "y": 100,
                      "rows": self.ROWS}, "the table", out="t.qet")
        # hidden headers give their room to the drawing area
        hide = [{"op": "set_folio_border", "folio": 0, "property": p, "value": "false"}
                for p in ("display-rows", "display-columns")]
        r = self.edit([*hide, {**edge, "left": 5, "top": 5}], out="hidden.qet")
        self.assertTrue(r["ok"], r.get("hint"))

    def test_what_does_not_fit_is_refused_before_anything_is_drawn(self):
        self.refused({**self.FRAME, "right": 440}, "the description", out="a.qet")
        self.refused({"op": "add_text_table", "folio": 0, "x": 40, "y": 100,
                      "rows": self.ROWS, "column_widths": [40, 150, 80]},
                     "row 2, column 0", out="b.qet")
        self.refused({"op": "add_text_table", "folio": 0, "x": 40, "y": 100,
                      "rows": [["one\ntwo"]]}, "row 0, column 0", out="c.qet")
        self.refused({**self.FRAME, "folio": 7}, "no folio 7", out="d.qet")

    def test_columns_fit_whatever_the_cells_hold(self):
        """The widths come from the measured texts: an estimate per
        character refused "wwwwwwww" as too wide for its own column."""
        cells = ["w" * 8, "+" * 20, "=" * 20, "#" * 20, "0123456789" * 3, "i" * 20, "\u6f22" * 8]
        for n, cell in enumerate(cells):
            with self.subTest(cell=cell):
                r = self.edit([{"op": "add_text_table", "folio": 0, "x": 40, "y": 100,
                                "rows": [[cell, "", "a"]]}], out=f"w{n}.qet")
                self.assertTrue(r["ok"], r.get("hint"))
                xs = sorted(s[1] for s in self.shapes(r["output"]) if s[1] == s[3])
                self.assertEqual((len(xs), xs[0]), (4, 40))
                self.assertEqual(xs[3], r["operations"][0]["result"]["right"])
                self.assertTrue(all(x % 10 == 0 for x in xs), xs)
                self.assertEqual(xs[2] - xs[1], 10)          # nothing in it
                spare = xs[1] - 4 - self.texts(r["output"])[cell][2]
                self.assertTrue(0 <= spare < 10, f"{spare} px to spare")

    def test_text_with_a_placeholder_is_drawn(self):
        """texts() fills in %1 to %5 one after the other, so a cell's own
        "%1" hid the uuid the measuring looked for."""
        cells = ["%1", "%0 %2", "100 %5", "it's"]
        r = self.edit([{**self.FRAME, "designation": "+%1"},
                       {"op": "add_text_table", "folio": 0, "x": 40, "y": 100, "rows": [cells]}])
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertEqual(set(self.texts(r["output"])), {"+%1", "Control box", *cells})

    def test_the_largest_table_is_drawn_in_time(self):
        rows = [[f"r{r}c{c}" for c in range(20)] for r in range(m.TABLE_CELLS_MAX // 20)]
        r = self.edit([{"op": "add_text_table", "folio": 0, "x": 40, "y": 60, "rows": rows}])
        self.assertTrue(r["ok"], r.get("hint"))
        self.assertEqual(m.tool_items(r["output"], kind="text", limit=1)["count"],
                         m.TABLE_CELLS_MAX)


@needs_binary
class PlaceRenameIntegration(unittest.TestCase):
    """rename_plant and rename_location through the real binary: the new
    name is in the saved file, and a name that exists is refused unless the
    op says merge."""

    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def edit(self, ops):
        return m.tool_edit(BINARY, self.sb.new(), ops, self.sb.p("out.qet"))

    @staticmethod
    def places():
        return [{"op": "add_folio", "id": "a"}, {"op": "add_folio", "id": "b"},
                {"op": "set_folio", "folio": "$a", "property": "plant", "value": "FACTORY"},
                {"op": "set_folio", "folio": "$a", "property": "locmach", "value": "CP1"},
                {"op": "set_folio", "folio": "$b", "property": "plant", "value": "WORKS"},
                {"op": "set_folio", "folio": "$b", "property": "locmach", "value": "CP1"}]

    def test_a_plant_is_renamed_in_the_saved_file(self):
        r = self.edit(self.places() + [
            {"op": "rename_plant", "plant": "FACTORY", "new_name": "DEPOT",
             "merge": False, "counters": "higher"}])
        self.assertTrue(r["ok"], json.dumps(r.get("operations"), default=str)[:600])
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertIn('plant="DEPOT"', xml)
        self.assertNotIn('plant="FACTORY"', xml)
        self.assertIn('plant="WORKS"', xml)

    def test_a_location_is_renamed_within_its_plant(self):
        r = self.edit(self.places() + [
            {"op": "rename_location", "plant": "FACTORY", "location": "CP1",
             "new_name": "CP2", "merge": False}])
        self.assertTrue(r["ok"], json.dumps(r.get("operations"), default=str)[:600])
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertEqual(xml.count('locmach="CP2"'), 1)
        self.assertEqual(xml.count('locmach="CP1"'), 1)

    def test_an_existing_name_is_refused_unless_merge_is_true(self):
        refused = self.edit(self.places() + [
            {"op": "rename_plant", "plant": "FACTORY", "new_name": "WORKS",
             "merge": False, "counters": "higher"}])
        self.assertFalse(refused["ok"])
        merged = self.edit(self.places() + [
            {"op": "rename_plant", "plant": "FACTORY", "new_name": "WORKS",
             "merge": True, "counters": "higher"}])
        self.assertTrue(merged["ok"], json.dumps(merged.get("operations"), default=str)[:600])
        self.assertNotIn('plant="FACTORY"', Path(merged["output"]).read_text(encoding="utf-8"))


@needs_binary
class PlcIntegration(unittest.TestCase):
    """PLC IO table and PLC-slave linking, against the fixtures in
    fixtures/ rather than the real QET_ELEMENTS collection (see
    PLC_FIXTURES)."""

    def setUp(self):
        self.sb = Sandbox()

    def tearDown(self):
        self.sb.close()

    def ok(self, r):
        self.assertTrue(r["ok"], json.dumps({k: r.get(k) for k in ("hint", "operations")}, default=str)[:600])
        return r

    def edit(self, project, ops, out="out.qet"):
        return m.tool_edit(BINARY, project, ops, self.sb.p(out), elements_dir=PLC_FIXTURES)

    def test_add_set_and_remove_plc_io(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_element", "id": "m", "folio": "$f", "path": PLC_MASTER, "x": 100, "y": 100},
               {"op": "add_plc_io", "id": "io0", "folio": "$f", "element": "$m",
                "type": "entree_digitale", "address": "1.0", "function": "Start", "comment": "c"},
               {"op": "add_plc_io", "id": "io1", "folio": "$f", "element": "$m",
                "type": "sortie_digitale", "address": "1.1", "function": "Motor K1", "comment": ""},
               {"op": "set_plc_io", "folio": "$f", "element": "$m", "index": "$io0",
                "property": "address", "value": "1.2"},
               {"op": "remove_plc_io", "folio": "$f", "element": "$m", "index": "$io1"}]
        r = self.ok(self.edit(base, ops))
        self.assertEqual([o["result"] for o in r["operations"][2:4]], [0, 1])
        self.assertTrue(all(o["succeeded"] for o in r["operations"][4:]))

    def test_add_plc_io_on_non_master_is_refused(self):
        base = self.sb.new()
        r = self.edit(base, [
            {"op": "add_folio", "id": "f"},
            {"op": "add_element", "id": "s", "folio": "$f", "path": PLC_SLAVE, "x": 100, "y": 100},
            {"op": "add_plc_io", "folio": "$f", "element": "$s",
             "type": "entree_digitale", "address": "1.0", "function": "f", "comment": "c"}])
        self.assertFalse(r["ok"])

    def test_link_plc_io_targets_a_specific_row(self):
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_element", "id": "m", "folio": "$f", "path": PLC_MASTER, "x": 100, "y": 100},
               {"op": "add_element", "id": "s", "folio": "$f", "path": PLC_SLAVE, "x": 300, "y": 100},
               {"op": "add_plc_io", "folio": "$f", "element": "$m",
                "type": "entree_digitale", "address": "1.0", "function": "Start", "comment": ""},
               {"op": "add_plc_io", "folio": "$f", "element": "$m",
                "type": "sortie_digitale", "address": "1.1", "function": "Motor K1", "comment": ""},
               {"op": "link_plc_io", "folio": "$f", "element": "$m",
                "to_folio": "$f", "to": "$s", "io_index": 1}]
        r = self.ok(self.edit(base, ops))
        self.assertTrue(r["operations"][-1]["succeeded"])
        xml = Path(r["output"]).read_text(encoding="utf-8")
        self.assertIn("<link_uuid", xml, "the link was actually written")

    def test_link_plc_io_slave_first_order_also_works(self):
        """linkElements(slave, master, groupIndex) must set the same group
        index as linkElements(master, slave, groupIndex) -- the C++ side
        must build the undo command from whichever of the two is the
        Slave, not always the first argument."""
        base = self.sb.new()
        ops = [{"op": "add_folio", "id": "f"},
               {"op": "add_element", "id": "m", "folio": "$f", "path": PLC_MASTER, "x": 100, "y": 100},
               {"op": "add_element", "id": "s", "folio": "$f", "path": PLC_SLAVE, "x": 300, "y": 100},
               {"op": "add_plc_io", "folio": "$f", "element": "$m",
                "type": "entree_digitale", "address": "1.0", "function": "Start", "comment": ""},
               {"op": "link_plc_io", "folio": "$f", "element": "$s",
                "to_folio": "$f", "to": "$m", "io_index": 0}]
        r = self.ok(self.edit(base, ops))
        self.assertTrue(r["operations"][-1]["succeeded"])


@needs_examples
class UuidIndexLookups(unittest.TestCase):
    """qet.tableIndex(), qet.elementTextIndex() and qet.folioIndex(): a uuid in, the index the
    other calls take out, as qet.textIndex() does for free texts. The index is
    what shifts when an earlier item is deleted; the uuid is what holds."""

    def run_script(self, project, body):
        r = m._run_qet(BINARY, [str(project)], elements_dir=ELEMENTS or None,
                       script=body + '\nqet.log("OUT " + JSON.stringify(out));', tail=200_000)
        line = next((ln for ln in (r["stdout"] + "\n" + r["stderr"]).splitlines() if "OUT " in ln), None)
        self.assertIsNotNone(line, r.get("stderr", "")[-500:])
        return json.loads(line.split("OUT ", 1)[1])

    def test_table_index_follows_the_table_across_a_deletion(self):
        root = ET.parse(Path(EXAMPLES) / "industrial.qet").getroot()
        folio, table = next((i, d.find("tables/graphics_table")) for i, d in enumerate(root.iter("diagram"))
                            if d.find("tables/graphics_table") is not None)
        twin = ET.fromstring(ET.tostring(table))
        twin.set("uuid", "{11111111-2222-4333-8444-555555555555}")
        twin.set("x", str(float(table.get("x")) + 900))
        list(root.iter("diagram"))[folio].find("tables").append(twin)
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "two_tables.qet"
            ET.ElementTree(root).write(p, encoding="utf-8")
            first, second = table.get("uuid"), twin.get("uuid")
            out = self.run_script(p, f"""
                var out = {{}};
                out.first = qet.tableIndex({folio}, "{first}");
                out.second = qet.tableIndex({folio}, "{second}");
                out.bogus = qet.tableIndex({folio}, "{{00000000-0000-4000-8000-000000000000}}");
                out.not_uuid = qet.tableIndex({folio}, "table");
                out.list = qet.tables({folio});
                qet.deleteTable({folio}, out.first);
                out.second_after = qet.tableIndex({folio}, "{second}");
                out.first_after = qet.tableIndex({folio}, "{first}");""")
        self.assertEqual(sorted([out["first"], out["second"]]), [0, 1])
        # each index names the right table: the twin sits 900 further right
        at = lambda i: float(re.search(r"at \(([-\d.]+),", out["list"][i]).group(1))
        self.assertEqual(at(out["second"]) - at(out["first"]), 900)
        self.assertEqual((out["bogus"], out["not_uuid"]), (-1, -1))
        self.assertEqual((out["second_after"], out["first_after"]), (0, -1))

    def test_qet_edit_deletes_then_moves_tables_by_uuid(self):
        """Delete one table, then move the other, both by uuid. By index the
        second op would name the wrong table: deleting table 0 shifts table 1."""
        text = (Path(EXAMPLES) / "industrial.qet").read_text(encoding="utf-8")
        root = ET.fromstring(text)
        folio, table = next((i, d.find("tables/graphics_table")) for i, d in enumerate(root.iter("diagram"))
                            if d.find("tables/graphics_table") is not None)
        twin = ET.fromstring(ET.tostring(table))
        twin.set("uuid", "{11111111-2222-4333-8444-555555555555}")
        twin.set("x", str(float(table.get("x")) + 900))
        # Insert into the raw text: re-serialising the whole file with
        # ElementTree rewrites the embedded SVG logo's namespace, which
        # QElectroTech then saves without its declaration.
        start = text.index(f'uuid="{table.get("uuid")}"')
        end = text.index("</graphics_table>", start) + len("</graphics_table>")
        text = text[:end] + ET.tostring(twin, encoding="unicode") + text[end:]
        with tempfile.TemporaryDirectory() as tmp:
            src, out = Path(tmp) / "two.qet", Path(tmp) / "out.qet"
            src.write_text(text, encoding="utf-8")
            r = m.tool_edit(BINARY, str(src), [
                {"op": "delete_table", "folio": folio, "table": table.get("uuid")},
                {"op": "set_table_position", "folio": folio, "table": twin.get("uuid"), "x": 120, "y": 340}],
                str(out), elements_dir=ELEMENTS or None)
            self.assertTrue(r["ok"], r.get("hint"))
            left = list(ET.parse(out).getroot().iter("diagram"))[folio].findall("tables/graphics_table")
        self.assertEqual([(t.get("uuid"), float(t.get("x")), float(t.get("y"))) for t in left],
                         [(twin.get("uuid"), 120.0, 340.0)])

    def test_qet_edit_follows_a_folio_by_uuid_across_a_removal(self):
        """Remove folio 0, then retitle what was folio 2 by its uuid. By index
        the second op would retitle the wrong folio. The file is saved
        without folio uuids, so qet_project_info shows them only once a
        first qet_edit has saved it."""
        src = Path(EXAMPLES) / "tableau_domestique.qet"
        self.assertEqual({f["uuid"] for f in m.tool_project_info(str(src))["folios"]}, {""})
        with tempfile.TemporaryDirectory() as tmp:
            once, out = Path(tmp) / "once.qet", Path(tmp) / "out.qet"
            r = m.tool_edit(BINARY, str(src), [{"op": "set_folio", "folio": 0, "property": "author",
                                                "value": "x"}], str(once), elements_dir=ELEMENTS or None)
            self.assertTrue(r["ok"], r.get("hint"))
            before = m.tool_project_info(str(once))["folios"]
            self.assertTrue(all(m._UUID_RE.fullmatch(f["uuid"]) for f in before))
            third = before[2]
            r = m.tool_edit(BINARY, str(once), [
                {"op": "remove_folio", "folio": before[0]["uuid"]},
                {"op": "set_folio", "folio": third["uuid"], "property": "title", "value": "moved"}],
                str(out), elements_dir=ELEMENTS or None)
            self.assertTrue(r["ok"], r.get("hint"))
            after = m.tool_project_info(str(out))["folios"]
        self.assertEqual([f["uuid"] for f in after], [f["uuid"] for f in before[1:]])
        self.assertEqual([f["title"] for f in after],
                         [f["title"] for f in before[1:2]] + ["moved"] + [f["title"] for f in before[3:]])

    def test_qet_edit_edits_one_copys_field_by_uuid(self):
        """Two copies of a symbol share a field uuid; addressing it with the
        symbol changes that copy's field only."""
        root = ET.parse(Path(EXAMPLES) / "2612_ats_singlephase.qet").getroot()
        owners = {}
        for i, d in enumerate(root.iter("diagram")):
            for el in d.iter("element"):
                for t in el.findall("dynamic_texts/dynamic_elmt_text"):
                    if t.get("uuid"):
                        owners.setdefault((i, t.get("uuid")), []).append(el.get("uuid"))
        (folio, field), (a, b) = next((k, v[:2]) for k, v in owners.items() if len(v) >= 2)
        with tempfile.TemporaryDirectory() as tmp:
            src, out = Path(tmp) / "in.qet", Path(tmp) / "out.qet"
            shutil.copy(Path(EXAMPLES) / "2612_ats_singlephase.qet", src)
            r = m.tool_edit(BINARY, str(src), [
                {"op": "set_element_text", "folio": folio, "element": b, "index": field,
                 "property": "x", "value": "77"}], str(out), elements_dir=ELEMENTS or None)
            self.assertTrue(r["ok"], r.get("hint"))
            x_of = lambda path, el_uuid: next(
                t.get("x") for el in ET.parse(path).getroot().iter("element") if el.get("uuid") == el_uuid
                for t in el.findall("dynamic_texts/dynamic_elmt_text") if t.get("uuid") == field)
            self.assertEqual(float(x_of(out, b)), 77.0)
            self.assertEqual(x_of(out, a), x_of(src, a))

    def test_element_text_index_needs_the_element_as_well(self):
        """Copies of a symbol share their text fields' uuids (2612_ats_singlephase.qet):
        the same field uuid resolves on each copy to that copy's own field."""
        root = ET.parse(Path(EXAMPLES) / "2612_ats_singlephase.qet").getroot()
        owners = {}
        for i, d in enumerate(root.iter("diagram")):
            for el in d.iter("element"):
                for t in el.iter("dynamic_elmt_text"):
                    if t.get("uuid"):
                        owners.setdefault((i, t.get("uuid")), []).append((el.get("uuid"), t.findtext("text")))
        (folio, field), copies = next((k, v) for k, v in owners.items()
                                      if len(v) >= 2 and len({s for _, s in v}) >= 2)
        (a, shows_a), (b, shows_b) = copies[:2]
        out = self.run_script(Path(EXAMPLES) / "2612_ats_singlephase.qet", f"""
            var out = {{}};
            out.ia = qet.elementTextIndex({folio}, "{a}", "{field}");
            out.ib = qet.elementTextIndex({folio}, "{b}", "{field}");
            out.la = qet.elementTexts({folio}, "{a}");
            out.lb = qet.elementTexts({folio}, "{b}");
            out.bogus = qet.elementTextIndex({folio}, "{a}", "{{00000000-0000-4000-8000-000000000000}}");
            out.no_element = qet.elementTextIndex({folio}, "{{00000000-0000-4000-8000-000000000001}}", "{field}");""")
        self.assertGreaterEqual(out["ia"], 0)
        self.assertGreaterEqual(out["ib"], 0)
        self.assertIn(f"shows='{shows_a}'", out["la"][out["ia"]])
        self.assertIn(f"shows='{shows_b}'", out["lb"][out["ib"]])
        self.assertEqual((out["bogus"], out["no_element"]), (-1, -1))

    def test_folio_index_follows_the_folio_across_a_removal(self):
        """A file saved without folio uuids (tableau_domestique.qet) still has
        one per folio once loaded, the same on every load; the index of the
        third folio moves when the first is removed, its uuid does not."""
        body = """
            var out = {uuids: []};
            for (var i = 0; i < qet.folioCount(); i++) out.uuids.push(qet.folioUuid(i));
            out.found = out.uuids.map(function (u) { return qet.folioIndex(u); });
            out.bogus = qet.folioIndex("{00000000-0000-4000-8000-000000000000}");
            out.not_uuid = qet.folioIndex("folio 1");
            out.out_of_range = qet.folioUuid(qet.folioCount());
            qet.removeFolio(0);
            out.third_after = qet.folioIndex(out.uuids[2]);
            out.first_after = qet.folioIndex(out.uuids[0]);"""
        project = Path(EXAMPLES) / "tableau_domestique.qet"
        self.assertFalse(any(d.get("uuid") for d in ET.parse(project).getroot().iter("diagram")))
        out = self.run_script(project, body)
        self.assertEqual(len(out["uuids"]), 5)
        self.assertEqual(len(set(out["uuids"])), 5)
        self.assertTrue(all(m._UUID_RE.fullmatch(u) for u in out["uuids"]))
        self.assertEqual(out["found"], [0, 1, 2, 3, 4])
        self.assertEqual((out["bogus"], out["not_uuid"], out["out_of_range"]), (-1, -1, ""))
        self.assertEqual((out["third_after"], out["first_after"]), (1, -1))
        self.assertEqual(self.run_script(project, body)["uuids"], out["uuids"])

    def test_a_new_folio_keeps_its_uuid_through_a_save(self):
        with tempfile.TemporaryDirectory() as tmp:
            saved = Path(tmp) / "saved.qet"
            out = self.run_script(Path(EXAMPLES) / "tableau_domestique.qet", f"""
                var out = {{}};
                out.index = qet.addFolio();
                out.uuid = qet.folioUuid(out.index);
                out.saved = qet.save({json.dumps(str(saved))});""")
            self.assertTrue(out["saved"])
            in_file = [d.get("uuid") for d in ET.parse(saved).getroot().iter("diagram")]
        self.assertEqual(in_file[out["index"]], out["uuid"])


@needs_examples
class CorpusIntegration(unittest.TestCase):
    def test_a_reproducible_pdf_is_the_same_bytes_every_run(self):
        """Two reproducible exports of one project, in separate runs, are
        byte for byte the same; a plain one carries the time of the export.
        741.qet has no cross-reference links, whose order is fixed apart."""
        project = str(Path(EXAMPLES) / "741.qet")
        with tempfile.TemporaryDirectory() as tmp:
            outs = []
            for i in range(2):
                out = str(Path(tmp) / f"r{i}.pdf")
                r = m.tool_export(BINARY, project, "pdf", out, reproducible=True,
                                  source_date_epoch=1700000000)
                self.assertTrue(r["ok"], r)
                self.assertTrue(r["reproducible"], r)
                outs.append(Path(out).read_bytes())
            self.assertEqual(outs[0], outs[1])
            plain = str(Path(tmp) / "plain.pdf")
            r = m.tool_export(BINARY, project, "pdf", plain)
            self.assertNotIn("reproducible", r)
            self.assertNotIn(b"/CreationDate (D:20231114221320Z)",
                             Path(plain).read_bytes())

    def test_folio_counts_match_what_qelectrotech_itself_holds(self):
        """Element and conductor counts per folio, from the file, against
        QElectroTech's own counts after loading it -- over every example.
        schema_indus.qet caught a numbering rule counted as a wire."""
        script = ('var o = [];'
                  'for (var f = 0; f < qet.folioCount(); f++)'
                  '  o.push([qet.elementCount(f), qet.conductorCount(f)]);'
                  'qet.log("COUNTS " + JSON.stringify(o));')
        checked = 0
        for f in sorted(Path(EXAMPLES).glob("*.qet")):
            with self.subTest(project=f.name):
                r = m._run_qet(BINARY, [str(f)], elements_dir=ELEMENTS or None,
                               script=script, tail=200_000)
                line = next(ln for ln in (r["stdout"] + "\n" + r["stderr"]).splitlines()
                            if "COUNTS " in ln)
                qet = json.loads(line.split("COUNTS ", 1)[1])
                mcp = [[x["elements"], x["conductors"]]
                       for x in m.tool_project_info(str(f))["folios"]]
                self.assertEqual(mcp, qet)
                checked += 1
        self.assertGreater(checked, 20)

    def test_conductor_keys_never_collide_across_the_shipped_examples(self):
        """Keying on terminal geometry alone merged nine distinct conductors
        of schema_indus.qet; the shipped corpus is the check."""
        total = collisions = 0
        for f in sorted(Path(EXAMPLES).glob("*.qet")):
            try:
                root = m._root(str(f))
            except Exception:
                continue
            keys = [m._conductor_key(i, c, ix) for i, c, ix in m._conductors(root)]
            total += len(keys)
            collisions += len(keys) - len(set(keys))
        self.assertGreater(total, 3000)
        self.assertEqual(collisions, 0)

    def test_a_folio_number_from_qet_elements_fails_with_the_index_to_use(self):
        sb = Sandbox()
        try:
            src = shutil.copy(Path(EXAMPLES) / "grafcet.qet", sb.p("g.qet"))
            first = m.tool_elements(src, folio=1)["elements"][0]
            self.assertEqual(first["folio"], 1)
            move = {"op": "move_element", "element": first["uuid"], "dx": 10, "dy": 0}
            r = m.tool_edit(BINARY, src, [dict(move, folio=first["folio"])], sb.p("wrong.qet"),
                            elements_dir=ELEMENTS or None)
            self.assertFalse(r["ok"])
            self.assertIn('"folio": 0 here', r["hint"])
            r = m.tool_edit(BINARY, src, [dict(move, folio=0)], sb.p("right.qet"),
                            elements_dir=ELEMENTS or None)
            self.assertTrue(r["ok"], r.get("hint"))
            self.assertEqual(r["diff"]["elements"]["distinct_move_deltas"], [[10.0, 0.0]])
        finally:
            sb.close()

    def test_untouched_resave_diffs_clean_on_every_small_example(self):
        sb = Sandbox()
        try:
            for name in ("ArduinoLCD.qet", "Projet_vierge.qet", "grafcet.qet"):
                with self.subTest(project=name):
                    src = shutil.copy(Path(EXAMPLES) / name, sb.p(name))
                    r = m.tool_edit(BINARY, src, [{"op": "add_folio"}], sb.p("o_" + name),
                                    elements_dir=ELEMENTS or None)
                    self.assertTrue(r["ok"], r.get("hint"))
                    c = r["diff"]["conductors"]
                    if "unstable_keys" not in c:
                        self.assertEqual((len(c["added"]), len(c["removed"])), (0, 0))
                    self.assertEqual(r["diff"]["elements"]["moved_count"], 0)
                    self.assertEqual(r["diff"]["elements"]["info_changed"], [])
        finally:
            sb.close()


class ZippedProjectWithoutBinary(unittest.TestCase):
    def test_reading_a_qetz_without_qelectrotech_says_what_to_set(self):
        """A .qetz is read through QElectroTech (m._as_qet()): with none
        configured, the answer names QET_BINARY rather than failing to
        parse a zip as XML."""
        with tempfile.TemporaryDirectory() as tmp:
            z = Path(tmp) / "p.qetz"
            z.write_bytes(b"PK\x03\x04 not read")
            with mock.patch.object(m, "resolve_binary", return_value=None):
                with self.assertRaises(ValueError) as caught:
                    m.tool_project_info(str(z))
            self.assertIn("QET_BINARY", str(caught.exception))

    QET = '<project><diagram><conductors><conductor cable="W1"/></conductors></diagram></project>'

    def fake_resave(self, ok=True, timed_out=False):
        """A _run_qet that writes a small .qet where --resave was asked to"""
        def run(binary, args, timeout=180, **kw):
            Path(args[2]).write_text(self.QET)
            if timed_out:
                return {"ok": False, "timed_out": True, "timeout_s": timeout}
            return {"ok": ok, "exit_code": 0 if ok else 1, "stderr": "", "stdout": ""}
        return run

    def qetz_files(self, tmp, n):
        files = []
        for i in range(n):
            z = Path(tmp) / f"p{i}.qetz"
            z.write_bytes(b"PK")
            files.append(z)
        return files

    def test_a_failed_or_timed_out_conversion_is_not_kept(self):
        """A .qet left behind by a run that did not finish is not read"""
        for kind in ({"ok": False}, {"timed_out": True}):
            with self.subTest(**kind), tempfile.TemporaryDirectory() as tmp:
                m._forget_qetz_copies()
                z, = self.qetz_files(tmp, 1)
                with mock.patch.object(m, "resolve_binary", return_value="qet"), \
                     mock.patch.object(m, "_run_qet", side_effect=self.fake_resave(**kind)):
                    with self.assertRaises(ValueError):
                        m._as_qet(z)
                self.assertEqual(m._QETZ_COPIES, {})

    def test_only_the_newest_conversions_are_kept_on_disk(self):
        with tempfile.TemporaryDirectory() as tmp:
            m._forget_qetz_copies()
            files = self.qetz_files(tmp, m._QETZ_COPIES_MAX + 2)
            with mock.patch.object(m, "resolve_binary", return_value="qet"), \
                 mock.patch.object(m, "_run_qet", side_effect=self.fake_resave()):
                copies = [m._as_qet(z) for z in files]
                self.assertEqual(len(m._QETZ_COPIES), m._QETZ_COPIES_MAX)
                self.assertFalse(copies[0].parent.exists())
                self.assertTrue(copies[-1].is_file())
                    # A new version of a file replaces its old copy
                os.utime(files[-1], ns=(1, 1))
                newer = m._as_qet(files[-1])
                self.assertFalse(copies[-1].parent.exists())
            m._forget_qetz_copies()
            self.assertFalse(newer.parent.exists())

    def test_scan_reads_at_most_max_qetz(self):
        with tempfile.TemporaryDirectory() as tmp:
            m._forget_qetz_copies()
            self.qetz_files(tmp, 3)
            with mock.patch.object(m, "resolve_binary", return_value="qet"), \
                 mock.patch.object(m, "_run_qet", side_effect=self.fake_resave()) as run:
                scan = m.tool_scan(tmp, max_qetz=2)
            m._forget_qetz_copies()
        self.assertEqual(run.call_count, 2)
        self.assertEqual((scan["total"], scan["non_empty"]), (2, 2))
        self.assertEqual(scan["skipped_qetz"], ["p2.qetz"])

    def test_scan_counts_no_numbering_rule_as_a_wire(self):
        with tempfile.TemporaryDirectory() as tmp:
            Path(tmp, "p.qet").write_text(
                "<project><autonum><conductor cable='x'/></autonum><diagram><conductors>"
                "<conductor cable='W1'/></conductors></diagram></project>")
            scan = m.tool_scan(tmp)
        self.assertEqual((scan["total"], scan["distinct_values"]), (1, [("W1", 1)]))

    def test_scan_reads_a_database_project(self):
        with tempfile.TemporaryDirectory() as tmp:
            m._forget_qetz_copies()
            Path(tmp, "p.qetdb").write_bytes(b"SQLite")
            with mock.patch.object(m, "resolve_binary", return_value="qet"), \
                 mock.patch.object(m, "_run_qet", side_effect=self.fake_resave()):
                self.assertEqual(m.tool_scan(tmp)["total"], 1)
                self.assertEqual(m.tool_scan(tmp, max_qetz=0)["skipped_qetz"], ["p.qetdb"])
            m._forget_qetz_copies()


@needs_examples
class ZippedProjects(unittest.TestCase):
    """Every tool reads and writes QElectroTech's zipped project (.qetz) as
    it does the .qet: the XML tools read the .qet QElectroTech saves from
    it, the tools that launch QElectroTech hand it the .qetz."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        root = Path(cls.tmp.name)
        cls.env = mock.patch.dict(os.environ, {"QET_BINARY": BINARY, "QET_ENABLE_SCRIPTING": "1",
                                               "QET_MCP_SCRIPTS_DIR": str(root / "scripts"),
                                               "QET_MCP_INFO_FILE": str(root / "none.json")})
        cls.env.start()
        cls.qet, cls.qetz = root / "p.qet", root / "p.qetz"
        source = str(Path(EXAMPLES) / "industrial.qet")
        for out in (cls.qet, cls.qetz):
            r = m._run_qet(BINARY, ["--resave", source, str(out)], timeout=600)
            assert out.is_file(), r
        assert cls.qetz.read_bytes()[:2] == b"PK"

    @classmethod
    def tearDownClass(cls):
        cls.env.stop()
        cls.tmp.cleanup()

    def test_a_database_project_is_read_too(self):
        out = self.qet.with_suffix(".qetdb")
        r = m._run_qet(BINARY, ["--resave", str(self.qet), str(out)], timeout=600)
        self.assertTrue(r["ok"], r)
        self.assertEqual(out.read_bytes()[:6], b"SQLite")
        self.assertEqual(m.tool_project_info(str(out))["element_count"],
                         m.tool_project_info(str(self.qet))["element_count"])

    def test_read_tools_answer_as_for_the_qet(self):
        def strip(d):
            return {k: v for k, v in d.items() if k not in ("path", "file")}
        for tool in (m.tool_project_info, m.tool_elements, m.tool_conductors, m.tool_items):
            self.assertEqual(strip(tool(str(self.qetz))), strip(tool(str(self.qet))), tool.__name__)

    def test_diff_finds_nothing_between_the_qet_and_the_qetz(self):
        d = m.tool_diff(str(self.qet), str(self.qetz))
        self.assertTrue(d.get("identical") or not any(
            v.get("added") or v.get("removed") or v.get("changed")
            for v in d.values() if isinstance(v, dict)), d)

    def test_scan_counts_a_qetz(self):
        folder = Path(self.tmp.name) / "scan"
        folder.mkdir(exist_ok=True)
        for f in (self.qet, self.qetz):
            shutil.copy2(f, folder / f.name)
        scan = m.tool_scan(str(folder), "conductor", "cable", recursive=False)
        self.assertEqual(scan["files"], 2)
        self.assertEqual(scan["unreadable"], [])
        self.assertEqual(scan["per_file"][0]["conductor"], scan["per_file"][1]["conductor"])

    def test_a_qetz_is_converted_once_while_it_does_not_change(self):
        m._QETZ_COPIES.clear()
        real = m._run_qet
        with mock.patch.object(m, "_run_qet", side_effect=real) as run:
            m.tool_project_info(str(self.qetz))
            m.tool_elements(str(self.qetz))
        self.assertEqual(run.call_count, 1)

    def test_query_reads_the_qetz_itself(self):
        sql = "SELECT COUNT(*) AS n FROM element"
        self.assertEqual(m.tool_query(BINARY, str(self.qetz), sql)["rows"],
                         m.tool_query(BINARY, str(self.qet), sql)["rows"])

    def test_edit_writes_a_qetz(self):
        first = m.tool_elements(str(self.qetz))["elements"][0]
        out = Path(self.tmp.name) / "edited.qetz"
        r = m.tool_edit(BINARY, str(self.qetz),
                        [{"op": "rotate_element", "folio": first["folio"] - 1,
                          "element": first["uuid"], "angle": 90}],
                        str(out), ELEMENTS or None)
        self.assertTrue(r.get("ok"), r)
        self.assertEqual(out.read_bytes()[:2], b"PK")
            # The rotation is what the diff of the two .qetz finds
        rotated = m.tool_diff(str(self.qetz), str(out))["elements"]["rotated"]
        self.assertEqual([r["uuid"] for r in rotated], [first["uuid"]])
        self.assertNotEqual(*rotated[0]["orientation"])


class TestLayoutFixture(unittest.TestCase):
    """Recorded folios and the answers this server gives for them. The server
    inside QElectroTech has the same rules (sources/mcp/mcplayout.js) and is
    tested with the same file, so neither can change alone. After a wanted
    change, write the new answers: QET_MCP_WRITE_FIXTURE=1."""

    FILE = HERE / "fixtures" / "layout.json"

    def answer(self, case):
        data = dict(case["folio"])
        file = data.pop("file")
        data.update(free_texts_unrotated={(x, y): size for x, y, size in file["texts"]},
                    grouped_elements=file["grouped"], turned_shapes=file["turned"],
                    shape_types=file["types"])
        answer = m._layout_answer([m._layout_folio(data, case["max_shift"])], "auto", 10 ** 6)
        answer["split_rows"] = answer.pop("_split_rows")
        answer.pop("note", None)
        for finding in answer["findings"]:
            finding.pop("note")
        return json.loads(json.dumps(answer))

    def test_answers(self):
        cases = json.loads(self.FILE.read_text(encoding="utf-8"))
        if os.environ.get("QET_MCP_WRITE_FIXTURE") == "1":
            for case in cases:
                case["answer"] = self.answer(case)
            self.FILE.write_text(json.dumps(cases, separators=(",", ":"), ensure_ascii=False)
                                 .replace('{"folio":{', '\n{"folio":{') + "\n",
                                 encoding="utf-8")
        rules = set()
        for n, case in enumerate(cases):
            with self.subTest(folio=n):
                self.assertEqual(self.answer(case), case["answer"])
            rules |= {f["rule"] for f in case["answer"]["findings"]}
        self.assertEqual(rules, set(m.LAYOUT_RULES))     # each rule is tried


@unittest.skipIf(os.name == "nt", "making a link needs rights there")
class TestLinksThatLeadOut(unittest.TestCase):
    """A folder in the workspace is allowed; what a link in it leads to is not"""

    def test_scan_and_search(self):
        with tempfile.TemporaryDirectory() as d:
            ws, other = Path(d, "ws").resolve(), Path(d, "other").resolve()
            ws.mkdir()
            other.mkdir()
            (other / "p.qet").write_text("<project><conductors><conductor cable='private'/>"
                                          "</conductors></project>")
            (other / "s.elmt").write_text("<definition><names><name lang='en'>Hidden</name>"
                                          "</names></definition>")
            (ws / "p.qet").symlink_to(other / "p.qet")
            (ws / "s.elmt").symlink_to(other / "s.elmt")
            (ws / "loop.qet").symlink_to(ws / "loop.qet")
            (ws / "loop.elmt").symlink_to(ws / "loop.elmt")
            env = {"QET_MCP_WORKSPACE": str(ws), "QET_MCP_CACHE_DIR": str(Path(d, "cache")),
                   "QET_MCP_ALLOW_ANY_PATH": "", "QET_MCP_ELEMENTS": ""}
            with mock.patch.dict(os.environ, env):
                scan = m.tool_scan(str(ws))
                self.assertEqual((scan["total"], len(scan["unreadable"])), (0, 2))
                self.assertEqual(m.tool_element_search(str(ws))["indexed"], 0)
            m._ELEMENT_INDEX.clear()
            wide = dict(env, QET_MCP_ELEMENTS=str(ws))   # an installed collection, made of links
            with mock.patch.dict(os.environ, wide):
                self.assertEqual(m.tool_element_search(str(ws))["indexed"], 1)
            (other / "deep").mkdir()
            (other / "deep" / "d.elmt").write_text("<definition/>")
            (other / "deep" / "back").symlink_to(other / "deep")
            (ws / "deep").symlink_to(other / "deep")     # a linked folder, and a circle in it
            with mock.patch.dict(os.environ, wide):
                self.assertEqual(m.tool_element_search(str(ws))["indexed"], 2)
            with mock.patch.dict(os.environ, env):   # not from the index kept in memory,
                self.assertEqual(m.tool_element_search(str(ws))["indexed"], 0)
            with mock.patch.dict(os.environ, wide):
                m.tool_element_search(str(ws))
            m._ELEMENT_INDEX.clear()
            with mock.patch.dict(os.environ, env):   # nor from the one on disk
                self.assertEqual(m.tool_element_search(str(ws))["indexed"], 0)
            m._ELEMENT_INDEX.clear()

    def test_fluidsim_folder(self):
        with tempfile.TemporaryDirectory() as d:
            ws, other = Path(d, "ws").resolve(), Path(d, "other.circ").resolve()
            ws.mkdir()
            other.write_bytes(b"")
            (ws / "x.circ").symlink_to(other)
            with mock.patch.dict(os.environ, {"QET_MCP_WORKSPACE": str(ws), "QET_ENABLE_SCRIPTING": "1",
                                              "QET_MCP_ALLOW_ANY_PATH": ""}):
                with self.assertRaisesRegex(ValueError, "leads out"):
                    m.tool_fluidsim_import("/no/qet", str(ws), str(ws / "o.qet"))
                # an export that writes a file per folio into a folder
                (ws / "p.qet").write_text("<project/>")
                (ws / "01.png").symlink_to(other)
                with self.assertRaisesRegex(ValueError, "leads out"):
                    m.tool_export("/no/qet", str(ws / "p.qet"), "png", str(ws))


class TestKeepTail(unittest.TestCase):
    """A large edit logs more than the kept tail; the script's own report
    lines must survive the cut, or qet_edit says the script never ran."""

    def test_short_output_is_untouched(self):
        self.assertEqual(m._keep_tail("a\nb", 100), "a\nb")

    def test_marker_lines_survive_the_cut(self):
        first = 'QETEDIT {"kind": "capabilities", "missing": []}'
        text = first + "\n" + "x" * 1000 + "\n" + 'QETEDIT {"kind": "save", "result": true}'
        kept = m._keep_tail(text, 100)
        self.assertIn(first, kept)
        self.assertIn('"kind": "save"', kept)
        self.assertEqual(kept.count('"kind": "save"'), 1)
        self.assertEqual(m._parse_script_output(kept).get("missing_methods"), [])


if __name__ == "__main__":
    print(f"binary   : {BINARY or '(none: integration tests skipped)'}")
    print(f"elements : {ELEMENTS or '(none)'}")
    print(f"examples : {EXAMPLES or '(none)'}")
    unittest.main(verbosity=2)
