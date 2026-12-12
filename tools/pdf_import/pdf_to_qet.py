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
"""Turns a PDF printed or exported by QElectroTech back into a project.

Every page becomes a folio of the size its frame shows; the elements of
the collection found on it are placed where they were, turned and
mirrored as they were, with their label and texts (texts.py); a
drawing no element of the collection makes becomes an element of the
project only; the wires become conductors between the terminals they
end on; the free lines and shapes become shapes. The folio's own texts,
wire numbers, the title block and cross references are not read yet.

    python pdf_to_qet.py <file.pdf> [<target.qet>] [--elements <folder>]...
                         [--index-cache <file.json>]

Without a target: <folder of the PDF>/QET/<name>.qet, and next to it
<name>_open_questions.txt. --elements adds a folder of elements to look
for besides the common collection (a user or company collection); the
elements found there are embedded in the project. "PROGRESS <percent>
<step>" lines feed a progress bar; the last line is "done: <project>".

A PDF exported with the project attached (--export-pdf --embed-project,
or "Include the project file" in Export to PDF) gives that project back
byte for byte, and the drawing is not read.

Exit codes: 0 done, 1 the PDF or the collection cannot be read, 2 wrong
arguments, 3 a PDF QElectroTech did not make. An error is one line on
the standard error, "error: ...".
"""
import hashlib
import html
import math
import os
import re
import shutil
import sys
import time
import uuid as _uuid
from xml.sax.saxutils import escape as _escape

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))

import pdf_reader as R                           # noqa: E402
import frame as F                                # noqa: E402
import symbol_index as SI                        # noqa: E402
import symbol_match as M                         # noqa: E402
import texts as T                                # noqa: E402
import titleblock as TB                          # noqa: E402
import wires as W                                # noqa: E402

IMPORT_FOLDER = "pdf_import"                     # below custom:// while the project is made
GRID = 10                                        # px: the grid of a folio (Diagram::xGrid, yGrid)
GRID_SNAP = 0.05                                 # px: an element this near the grid is put on it
_NS = _uuid.UUID("6f1b3c2e-6a51-4d0e-9a57-2f1d1f0e5a10")
JOINING = ("terminal", "junction")             # link types whose terminals are one net
SHOWN = 10                                       # positions listed in one grouped question
QUOTED = 80                                      # characters of a text quoted in a question
LEFT_OUT = {
    "text_backgrounds": "backgrounds of texts",
    "text_frames": "frames of texts",
    "conductor_marks": "marks of conductors (colour, section)",
    "references": "cross references below elements",
    "other": "large drawings (generated tables, parts lists)",
}


def _progress(percent, step):
    print(f"PROGRESS {int(percent)} {step}", flush=True)


def escape(text):
    return _escape(str(text), {'"': "&quot;"})


def _clip(text):
    """A text of the PDF as a question quotes it: on one line, and cut
    after QUOTED characters, so a hostile PDF cannot fill the file."""
    text = " ".join(text.split("\n"))
    if len(text) <= QUOTED:
        return text
    return f"{text[:QUOTED]}... ({len(text)} characters)"


def _num(v):
    v = round(v, 2)
    return str(int(v)) if v == int(v) else f"{v:g}"


def safe_name(s):
    return re.sub(r"[^\w.-]+", "_", s).strip("_") or "import"


# --- elements of the project only ---------------------------------------------
def _flatten(start, segments, steps=8):
    """The points of a subpath, curves cut into @p steps lines."""
    pts = [start]
    for seg in segments:
        if seg[0] == "C":
            p0 = pts[-1]
            c1, c2, p3 = seg[-3], seg[-2], seg[-1]
            for k in range(1, steps + 1):
                t = k / steps
                u = 1 - t
                pts.append((u ** 3 * p0[0] + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0]
                            + t ** 3 * p3[0],
                            u ** 3 * p0[1] + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1]
                            + t ** 3 * p3[1]))
        else:
            pts.append(seg[-1])
    return pts


def definition_xml(name, local, terminals, filled):
    """An element definition drawing @p local (subpaths in the element's
    own coordinates: [start, segments, closed]) with @p terminals
    [(x, y, orientation n/e/s/w, uuid)]. Lines and polygons only: the PDF
    has no arcs or texts of their own."""
    body, xs, ys = [], [], []
    for (start, segments, closed), fill in zip(local, filled):
        pts = _flatten(start, segments)
        clean = [pts[0]]
        for p in pts[1:]:
            if math.hypot(p[0] - clean[-1][0], p[1] - clean[-1][1]) > 1e-6:
                clean.append(p)
        if closed and len(clean) > 2 and math.hypot(clean[0][0] - clean[-1][0],
                                                    clean[0][1] - clean[-1][1]) < 1e-6:
            clean.pop()
        if len(clean) < 2:
            continue
        xs += [p[0] for p in clean]
        ys += [p[1] for p in clean]
        style = (f"line-style:normal;line-weight:normal;filling:{'black' if fill else 'none'};"
                 "color:black")
        if len(clean) == 2 and not closed:
            (x1, y1), (x2, y2) = clean
            body.append(f'<line x1="{_num(x1)}" y1="{_num(y1)}" x2="{_num(x2)}" y2="{_num(y2)}" '
                        f'end1="none" end2="none" length1="1.5" length2="1.5" antialias="false" '
                        f'style="{style}"/>')
        else:
            coords = " ".join(f'x{i}="{_num(x)}" y{i}="{_num(y)}"'
                              for i, (x, y) in enumerate(clean, 1))
            body.append(f'<polygon {coords} closed="{"true" if closed else "false"}" '
                        f'antialias="false" style="{style}"/>')
    for x, y, orientation, uid in terminals:
        xs.append(x)
        ys.append(y)
        body.append(f'<terminal x="{_num(x)}" y="{_num(y)}" orientation="{orientation}" '
                    f'uuid="{uid}" name="" type="Generic"/>')
    x0 = math.floor(min(xs + [0]) / 10) * 10
    y0 = math.floor(min(ys + [0]) / 10) * 10
    x1 = math.ceil(max(xs + [0]) / 10) * 10
    y1 = math.ceil(max(ys + [0]) / 10) * 10
    key = hashlib.sha1("".join(body).encode()).hexdigest()
    return (f'<definition version="0.100.0" type="element" link_type="simple" '
            f'width="{max(10, x1 - x0)}" height="{max(10, y1 - y0)}" hotspot_x="{-x0}" '
            f'hotspot_y="{-y0}">\n'
            f'<uuid uuid="{{{_uuid.uuid5(_NS, key)}}}"/>\n'
            f'<names><name lang="en">{escape(name)}</name></names>\n'
            '<elementInformations/>\n'
            '<informations>Drawn as in a PDF printed by QElectroTech (tools/pdf_import): '
            'no element of the collection draws it</informations>\n'
            '<description>\n' + "\n".join(body) + '\n</description>\n</definition>\n')


def _local_direction(m, orientation):
    """A terminal's orientation in the scene -> in the element's own
    coordinates."""
    dx, dy = W.ORIENT[orientation]
    x0, y0 = W.local_of(m, m.position[0], m.position[1])
    x1, y1 = W.local_of(m, m.position[0] + dx, m.position[1] + dy)
    v = (x1 - x0, y1 - y0)
    return min(W.ORIENT, key=lambda k: (W.ORIENT[k][0] - v[0]) ** 2 + (W.ORIENT[k][1] - v[1]) ** 2)


# --- the plan: operations of the scripting API ----------------------------------
class ImportPlan:
    """What the import will have QElectroTech do: the folios, the
    operations of qet_edit (misc/qet-mcp), the definitions to embed
    (path below custom:// -> XML, or -> a file to copy) and the open
    questions. Made without QElectroTech, so it can be tested."""

    def __init__(self, title):
        self.title = title
        self.folios = 0
        self.ops = []
        self.definitions = {}
        self.copies = {}
        self.questions = []
        # (folio, x, y, text) -> font size (pt) of a text of the folio:
        # the scripting API sets none, set_text_sizes() writes them
        self.text_sizes = {}
        self.folio_texts = {}   # folio -> texts of the folio placed there
        self.counts = {"elements": 0, "project": 0, "conductors": 0, "shapes": 0,
                       "labels": 0, "element_texts": 0, "free_texts": 0, "wire_numbers": 0, "templates": 0, "title_fields": 0}

    def custom(self, rel):
        return f"custom://{IMPORT_FOLDER}/{rel}"


class FolioBuilder:
    def __init__(self, plan, folio, index, extra_roots):
        self.plan, self.folio, self.index = plan, folio, index
        self.extra_roots = dict(extra_roots)
        self.n = 0
        self.refs = {}          # id(Match) -> "$id"
        self.carried = {}       # (element ref, terminal) -> conductors on it so far
        self.pairs = {}         # terminals joined so far -> (end to name it by, path)
        self.off_grid = []      # positions of elements left off the grid
        self.joining = {}       # (path, link type) -> positions of elements that join
                                # their terminals into one net
        self.terms = {}         # id(Match) -> {Terminal number -> uuid or index}
        self.fr = None          # the frame of the page (texts)
        self.away = []          # labels read from a text away from the label field
        self.unread = []        # elements showing texts, none of them read as the label
        self.kept = []          # texts kept as texts of their element: no field
        self.references = 0     # texts of folio reports, not read
        self.built = []         # (Wire, (ref, terminal), (ref, terminal)): conductors made
        self.joins = []         # [(ref, terminal)]: terminals one element joins
        self.start = len(plan.ops)  # where the operations of the folio begin
        self.title_texts = []   # TextItems of the title block

    def q(self, text):
        self.plan.questions.append(f"Folio {self.folio + 1}: {text}")

    def _id(self, kind):
        self.n += 1
        return f"f{self.folio}_{kind}{self.n}"

    # -- folio ----------------------------------------------------------------
    def border(self, fr):
        f = self.folio
        ops = self.plan.ops
        # a conductor shows a text only when the PDF gives it its number
        # (wire_numbers())
        ops.append({"op": "set_conductor_default", "folio": f, "property": "displaytext",
                    "value": "false"})
        for prop, value in (("columns", fr.cols), ("column-width", fr.colsize),
                            ("rows", fr.rows), ("row-height", fr.rowsize)):
            if value:
                ops.append({"op": "set_folio_border", "folio": f, "property": prop,
                            "value": _num(value)})
        ops.append({"op": "set_folio_border", "folio": f, "property": "display-columns",
                    "value": "true" if fr.col_header_height else "false"})
        ops.append({"op": "set_folio_border", "folio": f, "property": "display-rows",
                    "value": "true" if fr.row_header_width else "false"})
        if fr.titleblock_edge == "right":
            self.q("the title block stands on the right of the border; the folio has it at "
                   "the bottom (the scripting API cannot turn it)")
        for note in fr.notes:
            self.q(note)

    # -- elements ---------------------------------------------------------------
    def _path_of(self, record):
        path = record["path"]
        if path.startswith("common://"):
            return path
        scheme, rel = path.split("://", 1)
        root = self.extra_roots.get(scheme + "://")
        target = f"{scheme}/{rel}"
        self.plan.copies[target] = os.path.join(root, *rel.split("/"))
        return self.plan.custom(target)

    def _place(self, m, path):
        ident = self._id("e")
        f = self.folio
        # on the grid when it lies within GRID_SNAP of it; otherwise where the
        # PDF has it: moved, it would leave the ends of its wires
        x, y = (_snap(v) for v in m.position)
        if x % GRID or y % GRID:
            self.off_grid.append((x, y))
        self.plan.ops.append({"op": "add_element", "folio": f, "path": path,
                              "x": x, "y": y, "id": ident})
        # the mirror is about the element's own axis and comes before its
        # rotation (Element::setMirror)
        if m.mirrored:
            self.plan.ops.append({"op": "mirror_element", "folio": f, "element": f"${ident}",
                                  "vertical": False})
        if m.rotation % 360:
            self.plan.ops.append({"op": "rotate_element", "folio": f, "element": f"${ident}",
                                  "angle": m.rotation % 360})
        self.refs[id(m)] = f"${ident}"
        return ident

    def element(self, m, record_number):
        record = self.index.records[record_number]
        ident = self._place(m, self._path_of(record))
        self.texts(m, ident, record)
        link = record.get("link_type", "simple")
        if link in JOINING:
            # the PDF shows the drawing, not the type: an older definition
            # drawn alike may be "simple" and keep its terminals apart
            self.joining.setdefault((record["path"], link), []).append(
                tuple(_snap(v) for v in m.position))
        # add_conductor names a terminal by its uuid, or by its place in
        # QElectroTech's order: top to bottom, then left to right
        order = sorted(range(len(record["terminals"])),
                       key=lambda i: (round(record["terminals"][i]["y"], 1),
                                      round(record["terminals"][i]["x"], 1)))
        self.terms[id(m)] = {i: (record["terminals"][i]["uuid"] or order.index(i))
                             for i in range(len(record["terminals"]))}
        if link in JOINING:
            self.joins.append([(self.refs[id(m)], t) for t in self.terms[id(m)].values()])
        self.plan.counts["elements"] += 1

    def project_element(self, m, terminals):
        if not m.local:
            self.q(f"drawing at ({m.position[0]:.0f}, {m.position[1]:.0f}) has nothing to draw; "
                   f"left out")
            self.free_texts(m)
            return
        filled = []
        for p in m.paths:
            filled += [bool(p.fill)] * len(p.subpaths)
        filled += [False] * (len(m.local) - len(filled))
        terms = []
        for t in terminals:
            lx, ly = W.local_of(m, t.x, t.y)
            uid = "{" + str(_uuid.uuid5(_NS, f"{self.folio}/{t.x:.2f}/{t.y:.2f}")) + "}"
            terms.append((lx, ly, _local_direction(m, t.orientation), uid))
        xml = definition_xml(f"Drawing from folio {self.folio + 1}", m.local, terms, filled)
        rel = f"folio{self.folio + 1}/" + hashlib.sha1(xml.encode()).hexdigest()[:12] + ".elmt"
        self.plan.definitions[rel] = xml
        ident = self._place(m, self.plan.custom(rel))
        self.texts(m, ident, None)
        # every terminal written has a uuid
        self.terms[id(m)] = {t.number: terms[k][3] for k, t in enumerate(terminals)}
        self.plan.counts["project"] += 1

    # -- texts ----------------------------------------------------------------------
    def texts(self, m, ident, record):
        """The label, information and text fields of the element @p ident
        (placed for @p m with the index @p record, None for an element of
        the project only), from the texts drawn with it."""
        if self.fr is None or not m.texts:
            return
        f, el = self.folio, f"${ident}"
        et = T.read(record, T.local_texts(m, self.fr))
        ops = self.plan.ops
        fields = record.get("fields", []) if record else []

        def field(index, prop, value):
            ops.append({"op": "set_element_text", "folio": f, "element": el, "index": index,
                        "property": prop, "value": str(value)})

        def place(index, t, size=None):
            field(index, "x", _num(t.x))
            field(index, "y", _num(t.y))
            field(index, "rotation", _num(t.rotation))
            if size is None or abs(t.size - size) > 0.3:
                field(index, "size", _num(t.size))

        if et.label is not None:
            ops.append({"op": "set_label", "folio": f, "element": el, "label": et.label.text})
            self.plan.counts["labels"] += 1
            if et.label_how != "field":
                self.away.append((m, et.label))
        elif et.unread:
            self.unread.append(m)
        for key, t in sorted(et.infos.items()):
            ops.append({"op": "set_info", "folio": f, "element": el, "key": key,
                        "value": t.text})
        for index, t in sorted(et.shown.items()):
            if fields[index]["from"] != "UserText":
                field(index, "source", "text")
            field(index, "text", t.text)
        for index in et.cleared:
            field(index, "text", "")
        for index, t in sorted(et.moved.items()):
            place(index, t, fields[index].get("size"))
        for k, t in enumerate(et.added):
            label = et.label_added and k == 0
            ops.append({"op": "add_element_text", "folio": f, "element": el,
                        "source": "info" if label else "text",
                        "value": "label" if label else t.text,
                        "x": round(t.x, 2), "y": round(t.y, 2)})
            place(len(fields) + k, t)
            if not label:
                self.kept.append((m, t))
                self.plan.counts["element_texts"] += 1
        self.references += len(et.references)

    def free_texts(self, m):
        """The texts of @p m, an element that is not placed: texts of the
        folio where the PDF has them."""
        if self.fr is None:
            return
        for t in m.texts:
            if (t.text or "").strip():
                self.free_text(T.free_text(self.fr, t), "of an element not placed")

    def free_text(self, t, why=None):
        f, ident = self.folio, self._id("t")
        self.plan.ops.append({"op": "add_text", "folio": f, "text": t.text,
                              "x": round(t.x, 2), "y": round(t.y, 2), "id": ident})
        if t.rotation:
            self.plan.ops.append({"op": "rotate_text", "folio": f, "index": f"${ident}",
                                  "angle": t.rotation})
        self.plan.text_sizes[_text_key(f, t.x, t.y, t.text)] = t.size
        self.plan.counts["free_texts"] += 1
        self.plan.folio_texts[f] = self.plan.folio_texts.get(f, 0) + 1
        if why:
            self.q(f"text \"{_clip(t.text)}\" at ({t.x:.0f}, {t.y:.0f}) {why}: kept as a text of the "
                   f"folio")

    # -- the texts of the page ----------------------------------------------------
    def page_texts(self, content, ps):
        """The texts no element drew: the frame's headers (left, QElectroTech
        draws them), the title block's, the conductors' and the folio's own."""
        fr = self.fr
        took = {id(t) for m in ps.elements + ps.project for t in m.texts}
        took |= {id(t) for t in ps.reference_texts}
        loose = []
        for t in content.texts:
            if id(t) in took or not (t.text or "").strip():
                continue
            (x, y), _, _ = T.scene_text(fr, t)
            if _in_headers(fr, x, y):
                continue
            if fr.titleblock and _within(fr.titleblock, x, y):
                self.title_texts.append(t)
                continue
            loose.append(T.WireText(fr, t))
        by_wire, several, moved, rest = T.wire_texts(loose, [w.points for w, _, _ in self.built])
        self.wire_numbers(by_wire)
        if several:
            shown = ", ".join(f"\"{_clip(t.text)}\" ({t.local.x:.0f}, {t.local.y:.0f})"
                              for t, _ in several[:SHOWN])
            self.q(f"{len(several)} texts stand where QElectroTech puts the text of more than "
                   f"one conductor: kept as texts of the folio: {shown}"
                   + (", ..." if len(several) > SHOWN else ""))
        if moved:
            shown = ", ".join(f"\"{_clip(t.text)}\" ({t.local.x:.0f}, {t.local.y:.0f})"
                              for t in moved[:SHOWN])
            self.q(f"{len(moved)} texts stand by a wire, parallel to it, but not where "
                   f"QElectroTech puts its number (a number moved by hand, or a note): kept as "
                   f"texts of the folio: {shown}" + (", ..." if len(moved) > SHOWN else ""))
        for t in [t for t, _ in several] + moved + rest:
            self.free_text(t.local)

    def wire_numbers(self, by_wire):
        """Sets the number of each potential from the texts drawn on its
        conductors: set_conductor gives it to every conductor of the
        potential (QetScriptApi::applyConductorProperties()), which goes
        through terminal elements and junctions."""
        parent = {}

        def find(k):
            parent.setdefault(k, k)
            while parent[k] != k:
                parent[k] = parent[parent[k]]
                k = parent[k]
            return k
        for _, a, b in self.built:
            parent[find(a)] = find(b)
        for ends in self.joins:
            for k in ends[1:]:
                parent[find(k)] = find(ends[0])
        potentials = {}
        for i, (_, a, _) in enumerate(self.built):
            potentials.setdefault(find(a), []).append(i)
        once, every, partly, differ, unnamed = [], 0, [], [], []
        for wires in potentials.values():
            shown = [t for i in wires for t in by_wire.get(i, [])]
            if not shown:
                continue
            numbers = sorted({t.text for t in shown})
            if len(numbers) > 1:
                differ.append(shown)
                for t in shown:
                    self.free_text(t.local)
                continue
            # set_conductor names a conductor by a terminal that carries
            # only it; any conductor of the potential will do
            end = next((e for i in wires for e in self.built[i][1:] if self.carried[e] == 1),
                       None)
            if end is None:
                unnamed.extend(shown)
                for t in shown:
                    self.free_text(t.local)
                continue
            size = max(1, round(shown[0].local.size))      # numsize: whole points
            for prop, value in (("num", numbers[0]), ("numsize", str(size)),
                                ("displaytext", "true")):
                self.plan.ops.append({"op": "set_conductor", "folio": self.folio,
                                      "element": end[0], "terminal": end[1],
                                      "property": prop, "value": value})
            self.plan.counts["wire_numbers"] += 1
            if len(wires) > 1:
                if len(shown) == 1:
                    once.append(shown[0])
                elif len(shown) >= len(wires):
                    every += 1
                else:
                    partly.append(shown[0])
        if differ:
            listed = "; ".join(", ".join(f"\"{_clip(t.text)}\" ({t.local.x:.0f}, {t.local.y:.0f})"
                                         for t in shown) for shown in differ[:SHOWN])
            self.q(f"{len(differ)} potentials show different numbers on their conductors; "
                   f"QElectroTech gives a number to the whole potential, so none was set and "
                   f"the numbers are kept as texts of the folio: {listed}"
                   + (" ..." if len(differ) > SHOWN else ""))
        if unnamed:
            shown = ", ".join(f"\"{_clip(t.text)}\" ({t.local.x:.0f}, {t.local.y:.0f})"
                              for t in unnamed[:SHOWN])
            self.q(f"{len(unnamed)} wire numbers belong to potentials whose every terminal "
                   f"carries more than one conductor, which the scripting API cannot name: kept "
                   f"as texts of the folio: {shown}" + (", ..." if len(unnamed) > SHOWN else ""))
        if once and not every and not partly:
            # the folio shows one number per potential: QElectroTech's
            # "one text per potential" option, on the longest conductor
            self.plan.ops.insert(self.start, {"op": "set_conductor_default", "folio": self.folio,
                                              "property": "onetextperfolio", "value": "true"})
        elif once or partly:
            fewer = once + partly
            shown = ", ".join(f"\"{_clip(t.text)}\" ({t.local.x:.0f}, {t.local.y:.0f})"
                              for t in fewer[:SHOWN])
            self.q(f"{len(fewer)} potentials show their number on fewer of their conductors than "
                   f"they have; QElectroTech shows it on every one of them: {shown}"
                   + (", ..." if len(fewer) > SHOWN else ""))

    def title_block(self, ps, templates):
        """The template of the folio's title block, when one of the
        collection draws it so, and the fields its texts give for sure."""
        fr, f = self.fr, self.folio
        d = TB.drawn(ps.left["titleblock"], self.title_texts) if fr.titleblock else None
        if d is None:
            if self.title_texts:
                self.q(f"{len(self.title_texts)} texts of the title block not read: no outline "
                       f"found")
            return
        template, _ = TB.recognise(templates, d)
        odd = []
        if template is not None:
            sure, unsure, odd = TB.read_cells(template, d)
            if odd:
                template = None
        if template is None:
            sure, unsure = TB.read_labels(templates, [s for _, _, s in d.texts])
            self.q(f"the title block is no template of the collection (a template of the "
                   f"project, or one changed): the folio keeps the default template, with the "
                   f"fields its texts name ({', '.join(sorted(k for k in sure if k in TB.FIELDS)) or 'none'})")
            used = set()
        else:
            self.plan.counts["templates"] += 1
            if template.name != "default":
                self.plan.ops.append({"op": "set_folio", "folio": f, "property": "template",
                                      "value": template.name})
        unread = []
        for key, value in sorted(sure.items()):
            if key in TB.FIELDS:
                self.plan.ops.append({"op": "set_folio", "folio": f, "property": TB.FIELDS[key],
                                      "value": value})
                self.plan.counts["title_fields"] += 1
            elif key == "folio":
                total = self.plan.folios
                form = {f"{f + 1}/{total}": "%id/%total", str(f + 1): "%id"}.get(value, value)
                self.plan.ops.append({"op": "set_folio", "folio": f, "property": "folio",
                                      "value": form})
                self.plan.counts["title_fields"] += 1
                if form == value:
                    unread.append(f"folio \"{_clip(value)}\" set as written: it does not read as "
                                  f"the folio's number")
            elif key == "date":
                unread.append(f"date \"{_clip(value)}\" not set: its form depends on the language "
                              f"QElectroTech ran in")
            elif key not in TB.COMPUTED:
                unread.append(f"{key} \"{_clip(value)}\" not set: the scripting API sets no field of "
                              f"the folio's own")
        for key, value in unsure:
            if key not in TB.COMPUTED:
                unread.append(f"{key} not set: \"{_clip(value)}\" does not read as it alone")
        if template is None:
            known = {v for k, v in sure.items()}
            rest = [s for _, _, s in d.texts if s and len(s) <= TB.MAX_CELL_TEXT
                    and not any(v and v in s for v in known)]
            if rest:
                unread.append(f"{len(rest)} texts not read: " + ", ".join(f"\"{_clip(s)}\""
                                                                          for s in rest[:SHOWN])
                              + (", ..." if len(rest) > SHOWN else ""))
        # a string, or the strings of one cell together, too long to read
        long = {s for _, _, s in d.texts if len(s) > TB.MAX_CELL_TEXT}
        long |= {s for s in odd if len(s) > TB.MAX_CELL_TEXT}
        if long:
            unread.append(f"{len(long)} texts longer than {TB.MAX_CELL_TEXT} characters not "
                          f"read (the longest: {max(len(s) for s in long)} characters)")
        for line in unread:
            self.q("title block: " + line)

    # -- conductors and shapes ---------------------------------------------------
    def conductor(self, w):
        f = self.folio
        a, b = w.a, w.b
        ra, rb = self.refs.get(id(a.owner)), self.refs.get(id(b.owner))
        ta, tb = self.terms.get(id(a.owner), {}).get(a.number), \
            self.terms.get(id(b.owner), {}).get(b.number)
        if None in (ra, rb, ta, tb):
            self._shape(W.Shape("polygon", w.points, False, w.path))
            self.q(f"wire from ({w.points[0][0]:.0f}, {w.points[0][1]:.0f}) to "
                   f"({w.points[-1][0]:.0f}, {w.points[-1][1]:.0f}): an end's element was not "
                   f"placed; kept as a free line")
            return
        pair = frozenset(((ra, ta), (rb, tb)))
        first = self.pairs.get(pair)
        if first and w.dashed and _same_path(first[1], w.points):
            # a bicolor conductor: QElectroTech draws the second colour as
            # dashes over the first, along the same path
            end, _ = first
            if end is None:
                self.q(f"wire from ({w.points[0][0]:.0f}, {w.points[0][1]:.0f}): second colour "
                       f"{_hex(w.color)} not set (both its terminals carry other wires)")
                return
            width = w.path.width or 1.0
            dash = round(w.path.dash[0][0] / width) if w.path.dash and w.path.dash[0] else 0
            for prop, value in (("bicolor", "true"), ("color2", _hex(w.color) or "#000000"),
                                ("dash-size", str(max(1, dash)))):
                self.plan.ops.append({"op": "set_conductor", "folio": f, "element": end[0],
                                      "terminal": end[1], "property": prop, "value": value})
            return
        if pair in self.pairs or len(pair) == 1:
            # QElectroTech joins two terminals by one conductor only
            self._shape(W.Shape("polygon", w.points, False, w.path))
            self.q(f"wire from ({w.points[0][0]:.0f}, {w.points[0][1]:.0f}) to "
                   f"({w.points[-1][0]:.0f}, {w.points[-1][1]:.0f}) joins two terminals already "
                   f"joined; kept as a free line")
            return
        self.plan.ops.append({"op": "add_conductor", "folio": f, "from": ra, "from_terminal": ta,
                              "to": rb, "to_terminal": tb})
        if len(w.points) > 2:
            corners = ";".join(f"{_num(x)},{_num(y)}" for x, y in w.points[1:-1])
            self.plan.ops.append({"op": "set_conductor_path", "folio": f, "from": ra,
                                  "from_terminal": ta, "to": rb, "to_terminal": tb,
                                  "corners": corners})
        props = []
        color = _hex(w.color)
        if color and color != "#000000":
            props.append(("color", color))
        if w.width and abs(w.width - 1) > 0.05:
            props.append(("condsize", _num(w.width)))
        if w.dashed:
            props.append(("style", "dashed"))
        for end in ((ra, ta), (rb, tb)):
            self.carried[end] = self.carried.get(end, 0) + 1
        # set_conductor names the wire by a terminal that carries only it,
        # and gives the property to every wire of the potential
        end = next((e for e in ((ra, ta), (rb, tb)) if self.carried[e] == 1), None)
        self.pairs[pair] = (end, w.points)
        self.built.append((w, (ra, ta), (rb, tb)))
        if props and end is None:
            self.q(f"wire from ({w.points[0][0]:.0f}, {w.points[0][1]:.0f}) to "
                   f"({w.points[-1][0]:.0f}, {w.points[-1][1]:.0f}): "
                   f"{', '.join(f'{k} {v}' for k, v in props)} not set (both its terminals carry "
                   f"other wires)")
            props = []
        for prop, value in props:
            self.plan.ops.append({"op": "set_conductor", "folio": f, "element": end[0],
                                  "terminal": end[1], "property": prop, "value": value})
        self.plan.counts["conductors"] += 1

    def _shape(self, s):
        f = self.folio
        ident = self._id("s")
        if s.kind in ("line", "rectangle", "ellipse"):
            (x1, y1), (x2, y2) = s.points[0], s.points[-1]
            op = {"op": "add_shape", "folio": f, "shape": s.kind, "x1": round(x1, 2),
                  "y1": round(y1, 2), "x2": round(x2, 2), "y2": round(y2, 2), "id": ident}
        else:
            if len(s.points) < 2:
                return
            op = {"op": "add_polygon", "folio": f,
                  "points": [{"x": round(x, 2), "y": round(y, 2)} for x, y in s.points],
                  "closed": bool(s.closed), "id": ident}
        self.plan.ops.append(op)
        color = _hex(s.color)
        if color and color != "#000000":
            self.plan.ops.append({"op": "set_shape", "folio": f, "index": f"${ident}",
                                  "property": "color", "value": color})
        if s.width and abs(s.width - 1) > 0.05:
            self.plan.ops.append({"op": "set_shape", "folio": f, "index": f"${ident}",
                                  "property": "width", "value": _num(s.width)})
        if s.dashed:
            self.plan.ops.append({"op": "set_shape", "folio": f, "index": f"${ident}",
                                  "property": "line-style", "value": "dashed"})
        if s.fill:
            self.plan.ops.append({"op": "set_shape", "folio": f, "index": f"${ident}",
                                  "property": "fill", "value": _hex(s.fill) or "#000000"})
        self.plan.counts["shapes"] += 1


def _same_path(a, b):
    if len(a) != len(b):
        return False
    if math.hypot(a[0][0] - b[0][0], a[0][1] - b[0][1]) > 0.01:
        b = b[::-1]
    return all(math.hypot(p[0] - q[0], p[1] - q[1]) <= 0.01 for p, q in zip(a, b))


def _snap(v, within=None):
    """@p v on the grid when it lies within @p within (GRID_SNAP) of it,
    else rounded to 0.01 px."""
    within = GRID_SNAP if within is None else within
    g = round(v / GRID) * GRID
    return float(g) if abs(v - g) <= within else round(v, 2)


def _hex(rgb):
    if not rgb:
        return None
    return "#" + "".join(f"{max(0, min(255, round(c * 255))):02x}" for c in rgb[:3])


def plan_page(plan, folio, content, index, matcher, finder, extra_roots=(), templates=()):
    """Adds one page to @p plan as folio number @p folio (from 0)."""
    b = FolioBuilder(plan, folio, index, extra_roots)
    fr = F.detect(content)
    if fr.to_scene is None:
        b.q("no frame found on the page: the folio is left empty")
        return
    b.border(fr)
    b.fr = fr
    ps = matcher.page(content, fr)
    pw = finder.page(ps, fr)
    for m in ps.elements:
        record = pw.choice.get(id(m))
        if record is None:
            b.free_texts(m)
            continue
        b.element(m, record)
    for m in ps.project:
        b.project_element(m, pw.terminals.get(id(m), []))
    for w in pw.wires:
        b.conductor(w)
    for s in pw.shapes:
        b._shape(s)
    b.page_texts(content, ps)
    b.title_block(ps, templates)
    for q in ps.questions + pw.questions:
        b.q(q)
    if b.off_grid:
        shown = ", ".join(f"({x:g}, {y:g})" for x, y in b.off_grid[:SHOWN])
        b.q(f"{len(b.off_grid)} elements lie off the {GRID} px grid, as in the PDF, and were "
            f"left there (moved, they would leave their wires): {shown}"
            + (", ..." if len(b.off_grid) > SHOWN else ""))
    for (path, link), at in sorted(b.joining.items()):
        shown = ", ".join(f"({x:g}, {y:g})" for x, y in at[:SHOWN])
        b.q(f"{len(at)} {'element' if len(at) == 1 else 'elements'} {path} (type {link}) "
            f"{'joins its' if len(at) == 1 else 'join their'} terminals into one net: {shown}"
            + (", ..." if len(at) > SHOWN else "")
            + "; an older definition drawn alike may keep them apart, so the original may "
              "have separate nets there")
    if b.away:
        shown = ", ".join(f"{_clip(t.text)} ({m.position[0]:.0f}, {m.position[1]:.0f})"
                          for m, t in b.away[:SHOWN])
        b.q(f"{len(b.away)} labels were read from a text that does not stand where the label "
            f"of the definition does (checked against nothing else): {shown}"
            + (", ..." if len(b.away) > SHOWN else ""))
    if b.unread:
        shown = ", ".join(f"({m.position[0]:.0f}, {m.position[1]:.0f})" for m in b.unread[:SHOWN])
        b.q(f"{len(b.unread)} elements show texts but no label was read: none stands where "
            f"the label of the definition does, and none looks like a label; their texts "
            f"stay texts of the element: {shown}" + (", ..." if len(b.unread) > SHOWN else ""))
    if b.kept:
        shown = ", ".join(f"\"{_clip(t.text)}\" ({m.position[0]:.0f}, {m.position[1]:.0f})"
                          for m, t in b.kept[:SHOWN])
        b.q(f"{len(b.kept)} texts drawn with elements match no text field of their "
            f"definition: kept as texts of their element, not as its information: {shown}"
            + (", ..." if len(b.kept) > SHOWN else ""))
    if b.references:
        b.q(f"{b.references} texts of folio reports are not read: they show where the linked "
            f"report stands, and cross references are not imported yet")
    for key, what in LEFT_OUT.items():
        if ps.left.get(key):
            b.q(f"{len(ps.left[key])} paths left out: {what}")


def plan_of(source, index, extra_roots=()):
    """Reads the PDF @p source: (ImportPlan, seconds per page)."""
    doc = R.PdfDocument.open(source)
    R.check_creator(doc)
    info = doc.info()
    title = info.get("Title") or os.path.splitext(os.path.basename(source))[0]
    plan = ImportPlan(title)
    from qet_sheet import symbols as S
    matcher, finder = M.Matcher(index), W.WireFinder(index)
    skipped = []
    templates = TB.templates(TB.default_folder(S.COMMON), skipped)
    for name, why in skipped:
        print(f"title block template {name} skipped: {why}", flush=True)
    pages = doc.pages()
    plan.folios = len(pages)
    for i, page in enumerate(pages):
        _progress(35 + 40 * i / max(1, len(pages)), f"folio {i + 1}")
        plan_page(plan, i, page.content(), index, matcher, finder, extra_roots, templates)
    return plan


# --- running it ------------------------------------------------------------------
def generate(plan, target):
    """Has QElectroTech make @p target from @p plan; returns the result
    of qet_edit."""
    from qet_sheet import qet_runner
    from qet_sheet import symbols as S
    folder = os.path.dirname(os.path.abspath(target))
    os.makedirs(folder, exist_ok=True)
    os.environ.setdefault("QET_SCRIPT_TIMEOUT_MS", "900000")
    with S.project_only(folder) as custom:
        for rel, xml in plan.definitions.items():
            path = os.path.join(custom, IMPORT_FOLDER, *rel.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(xml)
        for rel, source in plan.copies.items():
            path = os.path.join(custom, IMPORT_FOLDER, *rel.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            shutil.copyfile(source, path)
        empty = os.path.join(folder, "_empty_pdf_import.qet")
        qet_runner.project_new(empty, plan.title, min(200, max(1, plan.folios)))
        ops = [{"op": "add_folio"}] * max(0, plan.folios - 200) + plan.ops
        try:
            r = qet_runner.edit(empty, ops, target)
        finally:
            if os.path.exists(empty):
                os.remove(empty)
    if r.get("stopped_early") or not r.get("ok"):
        # qet_edit stops at the first operation that fails: the project
        # would lack everything after it
        why = [line for line in (r.get("stderr") or "").splitlines() if line.startswith("qet.")]
        raise RuntimeError("QElectroTech did not carry out every operation: "
                           + str(r.get("hint") or r.get("error") or "") + " " + " ".join(why[:3]))
    return r


def _within(box, x, y, slack=0.5):
    bx, by, bw, bh = box
    return bx - slack <= x <= bx + bw + slack and by - slack <= y <= by + bh + slack


def _in_headers(fr, x, y):
    """Whether (x, y) lies in the headers of the frame's columns or rows."""
    if not fr.border:
        return False
    bx, by, bw, bh = fr.border
    if fr.col_header_height and _within((bx, by, bw, fr.col_header_height), x, y):
        return True
    return bool(fr.row_header_width) and _within((bx, by, fr.row_header_width, bh), x, y)


def _text_key(folio, x, y, text):
    return folio, round(float(x), 1), round(float(y), 1), text


# a free text: its rich text holds ">" unescaped, so attribute by attribute
_INPUT = re.compile(r'<input(?:\s+[\w:-]+="[^"]*")*\s*/>')
_ATTR = re.compile(r'\b(x|y|text|font)="([^"]*)"')


def _plain(rich):
    """The string of a free text from its rich text (HTML)."""
    body = re.search(r"<body[^>]*>(.*)</body>", rich, re.S)
    inner = re.sub(r"<p[^>]*>", "", body.group(1) if body else rich)
    inner = re.sub(r"</p>", "\n", inner)
    return html.unescape(re.sub(r"<[^>]+>", "", inner)).strip()


def set_text_sizes(target, plan):
    """Writes into the project @p target the font size of each text of
    the folio the import placed: the scripting API places a text in the
    folio's default font and has no operation for its size. A free text
    (IndependentTextItem::toXml()) keeps its font twice: the attribute
    font, and the body style of its rich text, which wins when the text
    is read back; both are written. Returns how many texts were sized."""
    if not plan.text_sizes:
        return 0
    with open(target, encoding="utf-8") as f:
        s = f.read()
    parts = re.split(r"(<diagram\b[^>]*>)", s)
    folio, done = -1, 0
    for k, part in enumerate(parts):
        if part.startswith("<diagram"):
            folio += 1
            continue
        if folio < 0:
            continue

        def sized(m, f=folio):
            nonlocal done
            tag = m.group(0)
            a = {key: html.unescape(v) for key, v in _ATTR.findall(tag)}
            if not {"x", "y", "text"} <= a.keys():
                return tag
            size = plan.text_sizes.get(_text_key(f, a["x"], a["y"], _plain(a["text"])))
            if size is None:
                return tag
            n = f"{size:g}"
            done += 1
            tag = re.sub(r'(\bfont="[^",]*),[\d.]+,', lambda g: f"{g.group(1)},{n},", tag)
            return re.sub(r"font-size:[\d.]+pt", f"font-size:{n}pt", tag)
        parts[k] = _INPUT.sub(sized, part)
    with open(target, "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(parts))
    return done


def _describe(op):
    keep = ("path", "x", "y", "shape", "x1", "y1", "property", "value", "corners")
    return ", ".join(f"{k} {op[k]}" for k in keep if k in op)


def questions_path(target):
    return re.sub(r"\.qet$", "", target) + "_open_questions.txt"


def write_questions(path, source, plan):
    c = plan.counts
    z = [f"Open questions of the PDF import of {os.path.basename(source)}",
         f"Project: {plan.title}  ·  {plan.folios} folios  ·  {c['elements']} elements of the "
         f"collection, {c['project']} of the project only, {c['conductors']} conductors, "
         f"{c['shapes']} shapes",
         f"Texts: {c['labels']} labels, {c['element_texts']} texts of elements without a field, "
         f"{c['wire_numbers']} wire numbers, {c['free_texts']} texts of the folio"
         + (" (" + ", ".join(f"folio {f + 1}: {n}" for f, n in sorted(plan.folio_texts.items()))
            + ")" if plan.folio_texts else ""),
         f"Title blocks: {c['templates']} of {plan.folios} folios drawn by a template of the "
         f"collection, {c['title_fields']} fields set",
         "", "The import could not derive these points unambiguously from the PDF. The",
         "assumption named is what the QElectroTech project shows; please check it there.",
         "Cross references and folio reports are not imported yet.", ""]
    z += ["- " + q for q in plan.questions]
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(z) + "\n")


def default_target(source):
    return os.path.join(os.path.dirname(os.path.abspath(source)), "QET",
                        safe_name(os.path.splitext(os.path.basename(source))[0]) + ".qet")


class CollectionError(RuntimeError):
    """The collection of elements to look for cannot be used."""


def load_index(extra=(), cache=None):
    from qet_sheet import symbols as S
    if not S.COMMON:
        raise CollectionError("the common collection is not found: set QET_COMMON_ELEMENTS_DIR "
                              "to the elements folder of QElectroTech")
    for what, folder in [("common collection", S.COMMON)] + [("--elements", e) for e in extra]:
        if not os.path.isdir(folder):
            raise CollectionError(f"the {what} folder {os.path.abspath(folder)} does not exist")
    roots = SI.collection_roots(S.COMMON, extra)
    cache = cache or SI.default_cache(roots)
    if not os.path.exists(cache):
        _progress(10, "index (first run: a minute or two)")
    index, seconds, how = SI.SymbolIndex.load_or_build(roots, cache)
    print(f"index: {how} {len(index.records)} definitions in {seconds:.1f} s", flush=True)
    if not index.records:
        # every drawing would become an element of the project only
        raise CollectionError("no element definition found in "
                              + ", ".join(os.path.abspath(r) for _, r in roots)
                              + ": set QET_COMMON_ELEMENTS_DIR to the elements folder of "
                              "QElectroTech")
    return index, roots


def write_attached(doc, target):
    """Writes the project attached to @p doc to @p target as it is: its
    file name, or None when the PDF carries none. A damaged attachment
    is said and passed over: the drawing is read instead."""
    try:
        passed_over = []
        found = R.attached_project(doc, passed_over)
    except R.PdfError as e:
        print(f"attached project not used: {e}", flush=True)
        return None
    for reason in passed_over:
        print(f"attached project not used: {reason}", flush=True)
    if found is None:
        return None
    name, data = found
    os.makedirs(os.path.dirname(os.path.abspath(target)), exist_ok=True)
    with open(target, "wb") as f:
        f.write(data)
    print(f"project: the PDF carries its project ({name}); written byte for byte, "
          f"the drawing is not read", flush=True)
    return name


def convert(source, target, extra=(), cache=None):
    _progress(2, "read")
    doc = R.PdfDocument.open(source)
    R.check_creator(doc)
    if write_attached(doc, target):
        _progress(100, "done")
        return target
    _progress(5, "index")
    index, roots = load_index(extra, cache)
    _progress(35, "folios")
    t = time.time()
    plan = plan_of(source, index, [(p, r) for p, r in roots if p != "common://"])
    print(f"read: {plan.folios} folios in {time.time() - t:.1f} s, {len(plan.ops)} operations",
          flush=True)
    _progress(80, "write")
    r = generate(plan, target)
    if not os.path.isfile(target):
        raise RuntimeError("QElectroTech wrote no project: " + str(r.get("hint") or r.get("error")
                                                                    or ""))
    sized = set_text_sizes(target, plan)
    if sized != len(plan.text_sizes):
        plan.questions.append(f"{len(plan.text_sizes) - sized} texts of the folio were not "
                              f"found again in the project: they keep the folio's text size")
    write_questions(questions_path(target), source, plan)
    _progress(100, "done")
    return target


def main(argv):
    argv = list(argv)
    extra, cache = [], None
    while "--elements" in argv:
        k = argv.index("--elements")
        if k + 1 >= len(argv):
            return _error("--elements needs a folder", 2)
        extra.append(argv[k + 1])
        del argv[k:k + 2]
    if "--index-cache" in argv:
        k = argv.index("--index-cache")
        if k + 1 >= len(argv):
            return _error("--index-cache needs a file", 2)
        cache = argv[k + 1]
        del argv[k:k + 2]
    unknown = [a for a in argv if a.startswith("--")]
    if unknown:
        return _error(f"unknown option {unknown[0]}", 2)
    args = list(argv)
    if len(args) > 2:
        return _error(f"one PDF and one target at most, not {len(args)} files", 2)
    if not args:
        print(next(p for p in __doc__.split("\n\n") if "pdf_to_qet.py <" in p), file=sys.stderr)
        return 2
    source = args[0]
    target = args[1] if len(args) > 1 else default_target(source)
    try:
        result = convert(source, target, extra, cache)
    except R.NotQElectroTechError as e:
        return _error(e, 3)
    except (MemoryError, RecursionError) as e:
        # before RuntimeError, which RecursionError is
        return _error(f"the PDF is too large or too deeply nested to read ({type(e).__name__})",
                      1)
    except (OSError, R.PdfError, RuntimeError) as e:
        return _error(e, 1)
    except Exception as e:      # noqa: BLE001 -- a damaged PDF, said in one line
        return _error(f"the PDF could not be read ({type(e).__name__}: {e}); please report "
                      f"it with the PDF", 1)
    print("done:", result)
    return 0


def _error(message, code):
    print("error: " + " ".join(str(message).split()), file=sys.stderr)
    return code


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
