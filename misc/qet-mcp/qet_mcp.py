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
"""
qet-mcp — a Model Context Protocol server over QElectroTech projects.

WHY THIS EXISTS

Verifying a QET change by screenshot is unreliable. Twice in one review
session a screenshot was read as showing a defect that the saved file
proved had not happened: once "dragging a multi-selection leaves the
symbols behind and detaches their labels" (the XML showed all four
elements moved and no label moved), and once "Apply does nothing" (Apply
was disabled because a required field was empty). Both times the pixels
misled and the model told the truth.

So the primary tools here read the *model*, not the screen, and the
primary tool is qet_diff: do the thing, then ask what actually changed.

DESIGN

Most tools parse the .qet XML directly and never launch QElectroTech.
That is deliberate: it is fast, deterministic, needs no display, and
cannot be confused by a dialog. Only qet_export shells out to the
binary, and it carries the launch traps with it (see _run_qet).

The project database would be a better query surface than XML, but it is
not reachable from outside the application: projectDataBase::newQuery()
and isReadOnlySelect() are C++-internal and the JavaScript scripting API
exposes no SQL binding. Until it does, structure lives here.

PROTOCOL

Line-delimited JSON-RPC 2.0 on stdin/stdout, per MCP's stdio transport.
Nothing but protocol goes to stdout; diagnostics go to stderr.
No third-party dependencies — the MCP SDK is not assumed to be present.

`--call <tool> [arguments]` runs one tool without an MCP client, for an
assistant that can execute Python but cannot launch a server (a web chat
with code execution). It goes through the same dispatcher, so the
workspace policy applies exactly as it does over stdio.
"""

from __future__ import annotations

import atexit
import datetime
import json
import locale
import math
import re
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import uuid
import xml.etree.ElementTree as ET
from pathlib import Path, PurePath, PurePosixPath, PureWindowsPath

SERVER_NAME = "qet-mcp"
SERVER_VERSION = "0.1.0"
DEFAULT_PROTOCOL = "2025-06-18"
# From this revision on there is no initialize: every request names its
# version in _meta and server/discover says what the server can do. Clients
# of both kinds are served, told apart request by request.
MODERN_PROTOCOLS = ["2026-07-28"]
_META = "io.modelcontextprotocol/"
_MODERN_TTL_MS = 3600000  # the tools never change while the server runs

EXPORT_FORMATS = {
    "pdf": "--export-pdf",
    "png": "--export-png",
    "svg": "--export-svg",
    "dxf": "--export-dxf",
    "bom": "--export-bom",
    "cables": "--export-cables",
    "wires": "--export-wires",
    "wiring": "--export-wiring",
    "nets": "--export-nets",
    "links": "--export-links",
    "info": "--info",
}


# --------------------------------------------------------------------------
# model reading
# --------------------------------------------------------------------------

def _root(path: str) -> ET.Element:
    p = Path(path).expanduser()
    if not p.is_file():
        raise ValueError(f"no such file: {p}")
    try:
        return ET.parse(_as_qet(p)).getroot()
    except ET.ParseError as exc:
        raise ValueError(f"{p.name} is not parseable XML: {exc}") from exc


# --------------------------------------------------------------------------
# zipped projects (.qetz)
# --------------------------------------------------------------------------

# A .qetz is QElectroTech's zipped project: a database and one file per
# folio. The tools that read a project's XML read the .qet QElectroTech
# saves from it, so they read what QElectroTech reads, whatever the zipped
# format holds; one copy per version of the file (path, size, time).
# Only the newest few are kept, and the server removes them when it exits.
_QETZ_COPIES: dict = {}
_QETZ_COPIES_MAX = 8


def _forget_qetz_copy(key) -> None:
    out = _QETZ_COPIES.pop(key, None)
    if out is not None:
        shutil.rmtree(out.parent, ignore_errors=True)


@atexit.register
def _forget_qetz_copies() -> None:
    for key in list(_QETZ_COPIES):
        _forget_qetz_copy(key)


def _is_saved_first(path) -> bool:
    """True for a project that is no XML: zipped, or a database (.qetdb)."""
    return str(path).lower().endswith((".qetz", ".qetdb"))


def _as_qet(path, binary: str | None = None) -> Path:
    """The file the XML tools read for `path`: itself, or for a .qetz or
    .qetdb the .qet QElectroTech saves from it (made with `binary`, or the configured
    one)."""
    p = Path(path).expanduser()
    if not _is_saved_first(p):
        return p
    if not p.is_file():
        raise ValueError(f"no such file: {p}")
    st = p.stat()
    key = (str(p.resolve()), st.st_size, st.st_mtime_ns)
    cached = _QETZ_COPIES.get(key)
    if cached is not None and cached.is_file():
        _QETZ_COPIES[key] = _QETZ_COPIES.pop(key)   # newest last
        return cached
    binary = binary or resolve_binary()
    if not binary:
        raise ValueError(f"{p.name} is no .qet file: reading it needs "
                         "QElectroTech; set QET_BINARY")
    folder = Path(tempfile.mkdtemp(prefix="qet-mcp-qetz-"))
    out = folder / (p.stem + ".qet")
    # Saving as .qet builds every folio: allow a big project its time
    result = _run_qet(str(binary), ["--resave", str(p), str(out)], timeout=900)
    # A run that timed out or failed may have left part of a .qet behind
    if not result.get("ok") or not out.is_file() or out.stat().st_size == 0:
        shutil.rmtree(folder, ignore_errors=True)
        if result.get("timed_out"):
            detail = f"timed out after {result.get('timeout_s')} s"
        else:
            detail = (result.get("stderr") or result.get("stdout") or "").strip()[-400:]
        raise ValueError(f"QElectroTech could not read {p.name}"
                         + (f": {detail}" if detail else ""))
    # An older version of the same file is not read again
    for old in [k for k in _QETZ_COPIES if k[0] == key[0]]:
        _forget_qetz_copy(old)
    _QETZ_COPIES[key] = out
    while len(_QETZ_COPIES) > _QETZ_COPIES_MAX:
        _forget_qetz_copy(next(iter(_QETZ_COPIES)))
    return out


def _element_info(el: ET.Element) -> dict:
    """The <elementInformations> bag, as a plain dict."""
    out = {}
    bag = el.find("elementInformations")
    if bag is not None:
        for info in bag.findall("elementInformation"):
            name = info.get("name")
            if name:
                out[name] = (info.text or "").strip()
    return out


def _folios(root: ET.Element):
    """Yield (index, diagram) for each folio, 1-based as the UI numbers them."""
    for i, d in enumerate(root.iter("diagram"), start=1):
        yield i, d


def _elements(root: ET.Element):
    for i, d in _folios(root):
        for el in d.iter("element"):
            yield i, el


def _wires(diagram: ET.Element):
    """The folio's conductors: children of <conductors> only. A folio's wire
    numbering rule is also saved as a <conductor> tag, under <autonum>, and
    is not a wire."""
    return diagram.findall("conductors/conductor")


def _conductors(root: ET.Element):
    definitions = _definition_terminals(root)
    for i, d in _folios(root):
        index = _terminal_index(d, definitions)
        for c in _wires(d):
            yield i, c, index


def _uuid_key(value: str) -> str:
    return (value or "").strip().strip("{}").lower()


# Orientation as a placed symbol's <terminal> record writes it (an int,
# Qet::Orientation) or as a definition does (n/e/s/w).
_ORIENTATIONS = {"n": 0, "e": 1, "s": 2, "w": 3, "0": 0, "1": 1, "2": 2, "3": 3}

# Where QElectroTech docks a wire, relative to the terminal's position in
# its definition (Terminal's constructor, Terminal::terminalSize = 4). A
# placed symbol's <terminal> record is written at that point.
_DOCK_OFFSET = {0: (0.0, 4.0), 1: (-4.0, 0.0), 2: (0.0, -4.0), 3: (4.0, 0.0)}


def _definition_terminals(root: ET.Element) -> dict:
    """Map each symbol stored in the project ("embed://" + its path in the
    <collection>) to its terminals: {terminal uuid: (x, y, orientation)},
    the position being the one in the definition."""
    out = {}

    def walk(node, path):
        for child in node:
            if child.tag == "category":
                walk(child, path + [child.get("name", "")])
            elif child.tag == "element":
                terminals = {}
                for t in child.findall("definition/description/terminal"):
                    try:
                        terminals[_uuid_key(t.get("uuid"))] = (
                            float(t.get("x")), float(t.get("y")),
                            _ORIENTATIONS.get((t.get("orientation") or "n")[:1], 0))
                    except (TypeError, ValueError):
                        continue
                terminals.pop("", None)
                if terminals:
                    out["embed://" + "/".join(path + [child.get("name", "")])] = terminals

    collection = root.find("collection")
    if collection is not None:
        walk(collection, [])
    return out


def _element_row(folio: int, el: ET.Element) -> dict:
    info = _element_info(el)
    etype = el.get("type", "")
    return {
        "folio": folio,
        "uuid": el.get("uuid", ""),
        "type": etype,
        "name": etype.rsplit("/", 1)[-1].removesuffix(".elmt"),
        "x": el.get("x"),
        "y": el.get("y"),
        "label": info.get("label", ""),
        "info": info,
    }


def _terminal_index(diagram: ET.Element, definitions: dict | None = None) -> dict:
    """Map a folio's terminal ids to an identity that survives a save.

    A conductor names its ends with terminal1/terminal2, which are plain
    integers scoped to the folio -- and QElectroTech reassigns them on every
    write, in whatever order it happens to serialise the elements. The same
    untouched conductor comes back as terminal1="1" terminal2="16" before a
    save and terminal1="34" terminal2="15" after one. Keying a conductor on
    that pair, which this tool used to do, made every conductor in the file
    read as removed-and-re-added whenever the "after" side had been through
    QElectroTech -- which is exactly the case qet_edit produces, so the
    conductor half of the diff was noise precisely when it was needed.

    So resolve each id to (owning element uuid, terminal position and
    orientation inside that element). Element uuids are persisted and
    stable; the terminal's local geometry comes from the element definition
    and does not move when the element moves. That pair is the same basis
    QET's own Terminal::stableUuid() uses for terminals with no uuid of
    their own, and it is stable for the same reasons.

    Conductors in the corpus carry no element1/element2 attribute -- 0 of
    47 in ArduinoLCD.qet, 0 of 67 in 741.qet -- so this mapping has to be
    built from the elements rather than read off the conductor.

    A conductor can also name its ends by terminal uuid (element1 +
    terminal1), and QElectroTech writes that form as soon as the terminal
    has a uuid -- which, since a project gives every terminal one on
    opening, is the first save of any older file. So the same untouched
    conductor is written in the numbered form before a save and the uuid
    form after it. With @p definitions (from _definition_terminals()), a
    uuid end is resolved too, keyed (element uuid, terminal uuid), to the
    very same identity as the numbered end: the terminal's definition
    position, moved to where the wire docks, is where the placed symbol's
    <terminal> record is.
    """
    index = {}
    for el in diagram.iter("element"):
        uuid = el.get("uuid", "")
        if not uuid:
            # Old enough to predate persisted element uuids. Leaving these
            # ids unresolved is deliberate: keyed on terminal geometry
            # alone, every element of the same type collapses together --
            # in schema_indus.qet that merged nine distinct conductors onto
            # one key, which is worse than the instability it was meant to
            # fix. An unresolved end keeps them apart and stays visibly
            # marked with a "#" so the caller can see the diff is on the
            # unstable footing that file forces.
            continue
        records = []
        for t in el.iter("terminal"):
            tid = t.get("id")
            if tid is None:
                continue
            key = (f"{uuid}@{t.get('x','?')},{t.get('y','?')}"
                   f",{t.get('orientation','?')}")
            index[tid] = key
            records.append((t, key))
        for tuuid, (x, y, o) in (definitions or {}).get(el.get("type", ""), {}).items():
            dx, dy = _DOCK_OFFSET[o]
            for t, key in records:
                try:
                    if (abs(float(t.get("x")) - (x + dx)) < 1e-6
                            and abs(float(t.get("y")) - (y + dy)) < 1e-6
                            and _ORIENTATIONS.get((t.get("orientation") or "")[:1]) == o):
                        index[(_uuid_key(uuid), tuuid)] = key
                        break
                except (TypeError, ValueError):
                    continue
    return index


def _conductor_key(folio: int, c: ET.Element, index: dict) -> str:
    """Identify a conductor by its two ends, in whichever scheme it uses.

    The project format has two, and a file can hold both at once -- the
    same folio, after an edit, carries legacy conductors and new ones:

    - legacy: terminal1/terminal2 are the folio-scoped integer ids, and
      there is no element1/element2. Resolve them through index.
    - current: terminal1/terminal2 are terminal uuids from the element
      *definition*, with element1/element2 naming the placed instances.
      The terminal uuid alone is not an identity -- two coils of the same
      type have the same one on both ends, so a conductor between them
      would key as a self-loop -- so it is the (instance, terminal) pair
      that identifies an end.
    """
    ends = []
    for elem_attr, term_attr, name_attr in (("element1", "terminal1", "terminalname1"),
                                            ("element2", "terminal2", "terminalname2")):
        tid = c.get(term_attr, "?")
        owner = c.get(elem_attr)
        if owner:
            ends.append(index.get((_uuid_key(owner), _uuid_key(tid)))
                        or f"{owner}/{tid or c.get(name_attr, '?')}")
        else:
            # An id with no element behind it stays visible as itself
            # rather than silently collapsing conductors onto one key.
            ends.append(index.get(tid, f"#{tid}"))
    # A conductor is undirected: whichever end QET happens to write first,
    # it is the same connection.
    return f"{folio}:" + "--".join(sorted(ends))


def _conductor_row(folio: int, c: ET.Element, index: dict | None = None) -> dict:
    return {
        "folio": folio,
        "uuid": c.get("uuid", ""),
        "key": _conductor_key(folio, c, index or {}),
        # "pipe" or "signal" for a line of a process diagram, empty for a wire
        "medium": c.get("medium", ""),
        "num": c.get("num", ""),
        "formula": c.get("formula", ""),
        "cable": c.get("cable", ""),
        "bus": c.get("bus", ""),
        "function": c.get("function", ""),
        "color": c.get("conductor_color", ""),
        "section": c.get("conductor_section", ""),
        "type": c.get("type", ""),
    }


# --------------------------------------------------------------------------
# tools
# --------------------------------------------------------------------------

def tool_project_info(path: str) -> dict:
    root = _root(path)
    folios = []
    for i, d in _folios(root):
        folios.append({
            "index": i,
            "uuid": d.get("uuid", ""),
            "title": d.get("title", ""),
            "elements": sum(1 for _ in d.iter("element")),
            "conductors": len(_wires(d)),
        })
    return {
        "file": str(Path(path).expanduser()),
        "title": root.get("title", ""),
        "version": root.get("version", ""),
        "folio_count": len(folios),
        "element_count": sum(f["elements"] for f in folios),
        "conductor_count": sum(f["conductors"] for f in folios),
        "folios": folios,
    }


def tool_elements(path: str, folio: int | None = None,
                  name_contains: str | None = None, limit: int = 200) -> dict:
    rows = []
    for i, el in _elements(_root(path)):
        if folio is not None and i != folio:
            continue
        row = _element_row(i, el)
        if name_contains and name_contains.lower() not in row["name"].lower():
            continue
        rows.append(row)
    return {"count": len(rows), "truncated": len(rows) > limit,
            "elements": rows[:limit]}


ITEM_KINDS = ["text", "shape", "image", "table", "element_text"]


def tool_items(path: str, folio: int | None = None, kind: str | None = None,
               limit: int = 500) -> dict:
    """Every drawn item that is not a symbol or a wire, with its uuid.

    Free texts, shapes, pictures, tables and the text fields of symbols --
    the items a qet_edit op or a qet_diff entry names by uuid. Folios are
    numbered from 1, as in qet_elements. An item saved before these items
    carried a uuid has "" here; QElectroTech gives it one on the next save.
    """
    if kind is not None and kind not in ITEM_KINDS:
        raise ValueError(f"kind must be one of {ITEM_KINDS}, not {kind!r}")
    ex = _extras(_root(path))
    rows = []
    for name, records in (("text", ex["texts"]), ("shape", ex["shapes"]),
                          ("image", ex["images"]), ("table", ex["tables"])):
        for r in records:
            rows.append({"kind": name, "uuid": r["uuid"], **r["label"], **r["value"]})
    for k, v in ex["element_texts"].items():
        rows.append({"kind": "element_text", "uuid": ex["element_text_uuids"][k],
                     "folio": ex["element_text_folios"][k], "element": k[0],
                     "source": k[1], "bound_to": k[2], "n": k[3], **v})
    rows = [r for r in rows if (folio is None or r["folio"] == folio)
            and (kind is None or r["kind"] == kind)]
    rows.sort(key=lambda r: (r["folio"], ITEM_KINDS.index(r["kind"])))
    return {"count": len(rows), "truncated": len(rows) > limit, "items": rows[:limit]}


def tool_conductors(path: str, folio: int | None = None,
                    attribute: str | None = None,
                    non_empty: bool = False, limit: int = 200) -> dict:
    rows = []
    for i, c, ix in _conductors(_root(path)):
        if folio is not None and i != folio:
            continue
        row = _conductor_row(i, c, ix)
        if attribute is not None:
            value = c.get(attribute, "")
            if non_empty and not value.strip():
                continue
            row["value"] = value
        rows.append(row)
    return {"count": len(rows), "truncated": len(rows) > limit,
            "conductors": rows[:limit]}


# No "version": that attribute is the file-format stamp QElectroTech rewrites
# on every save, so diffing it made every folio of any re-saved project look
# edited, and it is not something a script can set (see setFolioProperty).
_FOLIO_FIELDS = ("title", "author", "plant", "locmach", "indexrev",
                 "folio", "filename",
                 # the frame: attribute names as the file writes them
                 "cols", "colsize", "rows", "rowsize", "displaycols", "displayrows",
                 "titleblocktemplate")
_FOLIO_COMPARED = _FOLIO_FIELDS + ("custom",)


def _plain_text(html: str) -> str:
    """The visible text of an independent text's HTML, which is what a
    person means by "the text". The file stores a whole HTML document."""
    import re
    body = re.search(r"<body[^>]*>(.*)</body>", html or "", re.S)
    inner = body.group(1) if body else (html or "")
    inner = re.sub(r"<[^>]+>", "", inner)
    for a, b in (("&lt;", "<"), ("&gt;", ">"), ("&amp;", "&"), ("&quot;", '"'), ("&#39;", "'")):
        inner = inner.replace(a, b)
    return " ".join(inner.split())


def _angle(value: str) -> str:
    """A rotation in degrees, reduced to [0, 360) so equal angles compare equal.

    QElectroTech writes the same angle in more than one way: rotating a symbol
    and undoing it leaves its text fields at "-270" where they were "90", or
    "-90" where they were "270". Compared as written, that read as a change.
    Anything that is not a number is returned unchanged.
    """
    try:
        deg = float(value) % 360
    except (TypeError, ValueError):
        return value
    return f"{deg:g}"


def _extras(root: ET.Element) -> dict:
    """Everything a folio holds besides elements and conductors.

    Independent texts, shapes and images are records, not a keyed dict:
    files written since they carry a uuid are compared by it (see
    _diff_items), so an edited or moved text reads as that text, changed.
    Older files have only position to go on, and there a change reads as
    the old one removed and a new one added, with both shown.
    """
    folios, folio_uuids, texts, shapes, images, tables = {}, {}, [], [], [], []

    def record(el, label, value):
        return {"uuid": el.get("uuid", ""), "key": tuple(label.values()),
                "label": label, "value": value}

    for n, d in _folios(root):
        folios[n] = {f: d.get(f, "") for f in _FOLIO_FIELDS}
        # The title block's custom fields. An empty one shows nothing, like
        # one that is not there.
        folios[n]["custom"] = {p.get("name", ""): p.text
                               for p in d.findall("properties/property") if p.text}
        folio_uuids[n] = d.get("uuid", "")
        for tb in d.findall("tables/graphics_table"):
            tables.append(record(
                tb, {"folio": n, "name": tb.get("name", "")},
                {"x": tb.get("x", ""), "y": tb.get("y", ""), "width": tb.get("width", ""),
                 "height": tb.get("height", ""), "rows_shown": tb.get("display_n_row", "")}))
        # The folio's own items only: direct children of its <inputs>,
        # <shapes> and <images>. Symbols in older files carry their own
        # <inputs><input> texts, which iter() would count as free texts
        # (122 extra in schema_indus.qet).
        for t in d.findall("inputs/input"):
            texts.append(record(
                t, {"folio": n, "x": t.get("x", ""), "y": t.get("y", ""),
                    "text": _plain_text(t.get("text", ""))},
                {"rotation": _angle(t.get("rotation", "0")),
                 "font": t.get("font", ""), "color": t.get("color", "")}))
        for sh in d.findall("shapes/shape"):
            pen, brush = sh.find("pen"), sh.find("brush")
            shapes.append(record(
                sh, {"folio": n, "type": sh.get("type", ""),
                     "from": [sh.get("x1", ""), sh.get("y1", "")],
                     "to": [sh.get("x2", ""), sh.get("y2", "")]},
                {"line_color": pen.get("color", "") if pen is not None else "",
                 "line_style": pen.get("style", "") if pen is not None else "",
                 "line_width": pen.get("widthF", "") if pen is not None else "",
                 "fill": (brush.get("color", "") if brush is not None and
                          brush.get("style", "") != "NoBrush" else "none"),
                 "rotation": _angle(sh.get("rotation", "0"))}))
        for im in d.findall("images/image"):
            images.append(record(
                im, {"folio": n, "x": im.get("x", ""), "y": im.get("y", "")},
                {"scale": im.get("size", ""), "rotation": _angle(im.get("rotation", ""))}))

    element_texts, element_text_uuids, element_text_folios = {}, {}, {}
    for n, d in _folios(root):
        for el in d.iter("element"):
            uuid = el.get("uuid", "")
            seen = {}
            for t in el.iter("dynamic_elmt_text"):
                src = t.get("text_from", "")
                what = (t.findtext("info_name") if src == "ElementInfo"
                        else t.findtext("composite_text") if src == "CompositeText"
                        else t.findtext("text")) or ""
                base = (uuid, src, what)
                seen[base] = seen.get(base, 0) + 1
                fs = (t.get("font", "").split(",") + ["", ""])[1]
                element_text_uuids[base + (seen[base],)] = t.get("uuid", "")
                element_text_folios[base + (seen[base],)] = n
                element_texts[base + (seen[base],)] = {
                    "x": t.get("x", ""), "y": t.get("y", ""), "size": fs,
                    "frame": t.get("frame", ""), "rotation": _angle(t.get("rotation", "")),
                    "width": t.get("text_width", ""),
                    "shows": t.findtext("text") or ""}

    strips = {}
    for st in root.iter("terminal_strip"):
        data = st.find("terminal_strip_data")
        if data is None:
            continue
        info = {i.get("name"): (i.text or "") for i in data.iter("information")}
        strips[data.get("uuid", "")] = {
            "installation": info.get("installation", ""),
            "location": info.get("location", ""),
            "name": info.get("name", ""),
            "terminals": sum(1 for _ in st.iter("real_terminal"))}
    return {"folios": folios, "folio_uuids": folio_uuids, "texts": texts, "shapes": shapes,
            "images": images, "tables": tables, "strips": strips,
            "element_texts": element_texts, "element_text_uuids": element_text_uuids,
            "element_text_folios": element_text_folios}


def _usable_ids(*sides) -> bool:
    """Whether uuids can identify items: present on every item, unique on each
    side. Copying a symbol keeps its text fields' uuids, so a project can
    hold the same field uuid twenty times; keying on it would merge them."""
    return (any(sides) and all(all(s) for s in sides)
            and all(len(set(s)) == len(s) for s in sides))


def _diff_keyed(a: dict, b: dict, label) -> dict:
    """added / removed / changed for two dicts keyed by identity."""
    changed = []
    for k in sorted(set(a) & set(b), key=str):
        delta = {f: [a[k][f], b[k][f]] for f in a[k] if a[k][f] != b[k].get(f)}
        if delta:
            changed.append({"item": label(k), "changed": delta})
    return {"before": len(a), "after": len(b),
            "added": [label(k) for k in sorted(set(b) - set(a), key=str)][:50],
            "removed": [label(k) for k in sorted(set(a) - set(b), key=str)][:50],
            "changed": changed[:50]}


def _diff_items(a: list, b: list) -> dict:
    """_diff_keyed() over _extras() records of one kind.

    Keyed on uuid only when every item on both sides has one. A file saved
    before these items carried a uuid has none, and the first save by a
    current QElectroTech gives them one, so a mixed pair falls back to
    position for the whole kind rather than reading as everything removed
    and re-added. On uuid, position is part of what is compared, so a move
    is a change to that item.
    """
    by_uuid = _usable_ids([r["uuid"] for r in a], [r["uuid"] for r in b])

    def key(r):
        return r["uuid"] if by_uuid else str(r["key"])

    def keyed(rs):
        return {key(r): ({**r["label"], **r["value"]} if by_uuid else r["value"])
                for r in rs}

    labels = {key(r): ({**r["label"], "uuid": r["uuid"]} if by_uuid else r["label"])
              for r in a + b}
    out = _diff_keyed(keyed(a), keyed(b), lambda k: labels[k])
    out["keyed_by"] = "uuid" if by_uuid else "position"
    return out


def _diff_folios(a: dict, b: dict) -> dict:
    """Folio fields, keyed by the folio's uuid when every folio has one.

    By uuid, a folio moved to another position is reported once, under
    "reordered", instead of as every folio after it changing its fields.
    Without uuids (older files) folios are keyed by position, and a
    removal or reorder in the middle shifts every later index -- the note
    says so when the count changed.
    """
    ua, ub = a["folio_uuids"], b["folio_uuids"]
    by_uuid = _usable_ids(list(ua.values()), list(ub.values()))
    changed, reordered, added, removed = [], [], [], []
    if by_uuid:
        pos_a = {u: n for n, u in ua.items()}
        pos_b = {u: n for n, u in ub.items()}
        for u in sorted(set(pos_a) & set(pos_b), key=lambda u: pos_b[u]):
            fa, fb = a["folios"][pos_a[u]], b["folios"][pos_b[u]]
            delta = {f: [fa[f], fb[f]] for f in _FOLIO_COMPARED if fa[f] != fb[f]}
            if delta:
                changed.append({"folio": pos_b[u], "uuid": u, "changed": delta})
            if pos_a[u] != pos_b[u]:
                reordered.append({"uuid": u, "title": fb["title"],
                                  "from": pos_a[u], "to": pos_b[u]})
        added = [{"folio": pos_b[u], "uuid": u, "title": b["folios"][pos_b[u]]["title"]}
                 for u in sorted(set(pos_b) - set(pos_a), key=lambda u: pos_b[u])]
        removed = [{"folio": pos_a[u], "uuid": u, "title": a["folios"][pos_a[u]]["title"]}
                   for u in sorted(set(pos_a) - set(pos_b), key=lambda u: pos_a[u])]
    else:
        for n in sorted(set(a["folios"]) & set(b["folios"])):
            delta = {f: [a["folios"][n][f], b["folios"][n][f]] for f in _FOLIO_COMPARED
                     if a["folios"][n][f] != b["folios"][n][f]}
            if delta:
                changed.append({"folio": n, "changed": delta})
    out = {"before": len(a["folios"]), "after": len(b["folios"]),
           "keyed_by": "uuid" if by_uuid else "position", "changed": changed[:50]}
    if by_uuid:
        out.update(added=added[:50], removed=removed[:50], reordered=reordered[:50])
    elif len(a["folios"]) != len(b["folios"]) and changed:
        out["note"] = ("the folio count changed, so changes listed here may be "
                       "later folios shifting position rather than edits")
    return out


def _diff_element_texts(a: dict, b: dict) -> dict:
    """Element text fields, keyed by their own uuid when every field has one.

    Otherwise by element, what the field is bound to, and the nth such field
    -- which cannot tell a field that was removed from one that moved down
    the list. A field's own text is also compared ("shows"), so relabelling
    an element shows up here as well as in the element's information.
    """
    # A field's uuid is unique only within its symbol (copies keep them), so
    # a field is identified by its symbol's uuid and its own.
    ka = {k: (k[0], u) if k[0] and u else "" for k, u in a["element_text_uuids"].items()}
    kb = {k: (k[0], u) if k[0] and u else "" for k, u in b["element_text_uuids"].items()}
    by_uuid = _usable_ids(list(ka.values()), list(kb.values()))
    def label(k):
        return {"element": k[0], "source": k[1], "bound_to": k[2], "n": k[3]}
    if not by_uuid:
        out = _diff_keyed(a["element_texts"], b["element_texts"], label)
        out["keyed_by"] = "position"
        return out
    labels = {u: {**label(k), "uuid": u[1]} for side in (ka, kb) for k, u in side.items()}
    out = _diff_keyed({ka[k]: v for k, v in a["element_texts"].items()},
                      {kb[k]: v for k, v in b["element_texts"].items()},
                      lambda u: labels[u])
    out["keyed_by"] = "uuid"
    return out


def _diff_templates(before: ET.Element, after: ET.Element) -> dict:
    """The title block templates in the project, by name. Which folio uses
    one is a field of the folio."""
    def read(root):
        return {t.get("name", ""): ET.canonicalize(ET.tostring(t, encoding="unicode"),
                                                   strip_text=True)
                for t in root.findall("titleblocktemplates/titleblocktemplate")}
    a, b = read(before), read(after)
    return {"added": sorted(set(b) - set(a)), "removed": sorted(set(a) - set(b)),
            "changed": sorted(n for n in set(a) & set(b) if a[n] != b[n])}


def _diff_extras(before: ET.Element, after: ET.Element) -> dict:
    a, b = _extras(before), _extras(after)
    out = {}
    ta, tb = before.get("title", ""), after.get("title", "")
    out["project"] = {"changed": {"title": [ta, tb]} if ta != tb else {}}
    out["folios"] = _diff_folios(a, b)
    out["title_block_templates"] = _diff_templates(before, after)
    out["texts"] = _diff_items(a["texts"], b["texts"])
    out["shapes"] = _diff_items(a["shapes"], b["shapes"])
    out["images"] = _diff_items(a["images"], b["images"])
    out["tables"] = _diff_items(a["tables"], b["tables"])
    out["element_texts"] = _diff_element_texts(a, b)
    out["terminal_strips"] = _diff_keyed(
        a["strips"], b["strips"],
        lambda k: (lambda v: f"{v['installation']} {v['location']} {v['name']}".strip())(
            (b["strips"].get(k) or a["strips"].get(k))))
    return out


def tool_diff(before: str, after: str) -> dict:
    """Structural diff of two .qet files.

    This is the tool that answers "what did that edit actually change",
    which is the question a screenshot answers badly.
    """
    # Key on uuid where there is one. Files written before conductors and
    # elements carried persisted uuids fall back to a positional key, which
    # is why a move in such a file reads as remove+add rather than a move.
    a_el, b_el = {}, {}
    for i, e in _elements(_root(before)):
        r = _element_row(i, e)
        # Rotation is saved as "orientation", in quarter turns (0-3); it is
        # the only thing a rotation changes, so without it a rotated symbol
        # reads as untouched.
        r["orientation"] = e.get("orientation", "0")
        # A mirrored symbol carries mirror="horizontal", "vertical" or
        # "both", about its own axes; a mirror changes nothing else unless
        # the symbol's hotspot is off its centre.
        r["mirror"] = e.get("mirror", "")
        a_el[r["uuid"] or f"{i}:{r['x']},{r['y']}:{r['name']}"] = r
    for i, e in _elements(_root(after)):
        r = _element_row(i, e)
        r["orientation"] = e.get("orientation", "0")
        r["mirror"] = e.get("mirror", "")
        b_el[r["uuid"] or f"{i}:{r['x']},{r['y']}:{r['name']}"] = r

    moved, rotated, mirrored, relabelled, changed_info = [], [], [], [], []
    for k, a in a_el.items():
        b = b_el.get(k)
        if b is None:
            continue
        if a["orientation"] != b["orientation"]:
            rotated.append({"uuid": k, "name": a["name"], "folio": a["folio"],
                            "orientation": [a["orientation"], b["orientation"]]})
        if a["mirror"] != b["mirror"]:
            mirrored.append({"uuid": k, "name": a["name"], "folio": a["folio"],
                             "mirror": [a["mirror"], b["mirror"]]})
        if (a["x"], a["y"]) != (b["x"], b["y"]):
            moved.append({
                "uuid": k, "name": a["name"], "folio": a["folio"],
                "from": [a["x"], a["y"]], "to": [b["x"], b["y"]],
                "delta": [_num(b["x"]) - _num(a["x"]),
                          _num(b["y"]) - _num(a["y"])],
            })
        if a["label"] != b["label"]:
            relabelled.append({"uuid": k, "name": a["name"],
                               "from": a["label"], "to": b["label"]})
        # An empty field and a missing one mean the same thing, and
        # QElectroTech drops empty ones when it saves, so compare only the
        # fields that hold a value.
        a_info = {n: v for n, v in a["info"].items() if v}
        b_info = {n: v for n, v in b["info"].items() if v}
        if a_info != b_info:
            changed_info.append({"uuid": k, "name": a["name"],
                                 "from": a_info, "to": b_info})

    def rows(path):
        # Also the drawn line's colour and whether the number is shown; a
        # file leaves out what is at its default.
        return [{**_conductor_row(i, c, ix),
                 "line_color": (c.get("color", "") or "#000000").lower(),
                 "displaytext": c.get("displaytext", "") or "1"}
                for i, c, ix in _conductors(_root(path))]
    a_rows, b_rows = rows(before), rows(after)
    # Keyed by the conductor's own uuid when every conductor on both sides
    # has one, so a rewired conductor is that conductor, changed ("ends").
    # QElectroTech keeps a uuid only on conductors that were loaded with one
    # or created since, so an older file keys on its two ends instead.
    co_by_uuid = _usable_ids([r["uuid"] for r in a_rows], [r["uuid"] for r in b_rows])
    co_id = (lambda r: r["uuid"]) if co_by_uuid else (lambda r: r["key"])
    a_co = {co_id(r): r for r in a_rows}
    b_co = {co_id(r): r for r in b_rows}
    # An end that could not be resolved to an element is keyed on the
    # folio-scoped integer id, which QElectroTech reassigns on every write.
    # Say so rather than presenting the result as if it were comparable:
    # in such a file an untouched conductor can read as removed and re-added.
    shaky = 0 if co_by_uuid else sum(1 for k in set(a_co) | set(b_co) if "#" in k)
    unstable = {} if not shaky else {
        "unstable_keys": shaky,
        "warning": "some conductors sit on elements with no persisted uuid, so "
                   "they are keyed on folio-scoped terminal ids that "
                   "QElectroTech renumbers on save; added/removed entries "
                   "marked with # may be the same conductor, not a change",
    }
    conductor_changes = []
    for k, a in a_co.items():
        b = b_co.get(k)
        if b is None:
            continue
        fields = {f: [a[f], b[f]] for f in
                  ("medium", "num", "formula", "cable", "bus", "color",
                   "section", "function", "type", "line_color", "displaytext")
                  if a[f] != b[f]}
        if a["key"] != b["key"]:
            fields["ends"] = [a["key"], b["key"]]
        if fields:
            conductor_changes.append({"key": b["key"], **({"uuid": k} if co_by_uuid else {}),
                                      "changed": fields})

    deltas = sorted({tuple(m["delta"]) for m in moved})
    return {
        "elements": {
            "before": len(a_el), "after": len(b_el),
            "added": sorted(set(b_el) - set(a_el))[:50],
            "removed": sorted(set(a_el) - set(b_el))[:50],
            "moved": moved[:100],
            "moved_count": len(moved),
            "distinct_move_deltas": [list(d) for d in deltas],
            "relabelled": relabelled[:50],
            "info_changed": changed_info[:50],
            "rotated": rotated[:50],
            "mirrored": mirrored[:50],
        },
        "conductors": {
            "before": len(a_co), "after": len(b_co),
            "keyed_by": "uuid" if co_by_uuid else "ends",
            "added": sorted(b_co[k]["key"] for k in set(b_co) - set(a_co))[:50],
            "removed": sorted(a_co[k]["key"] for k in set(a_co) - set(b_co))[:50],
            "changed": conductor_changes[:100],
            "changed_count": len(conductor_changes),
            **unstable,
        },
        **_diff_extras(_root(before), _root(after)),
    }


def _num(v) -> float:
    try:
        return float(v)
    except (TypeError, ValueError):
        return 0.0


def tool_scan(directory: str, tag: str = "conductor",
              attribute: str = "cable", recursive: bool = True,
              max_qetz: int = 20) -> dict:
    """Sweep every project in a directory, counting how many <tag> carry a
    non-empty `attribute`.

    This is the corpus question: "3190 conductors, 0 cable values across
    25 projects" is exactly one call to this tool.

    Each .qetz and .qetdb is read by QElectroTech saving it as a .qet, which can take
    minutes for a big project, so only the first `max_qetz` are read; the
    others are listed as skipped.
    """
    d = Path(directory).expanduser()
    if not d.is_dir():
        raise ValueError(f"not a directory: {d}")
    files = sorted([f for pattern in ("*.qet", "*.qetz", "*.qetdb")
                    for f in (d.rglob(pattern) if recursive else d.glob(pattern))])
    total = non_empty = 0
    per_file, values, unreadable, skipped = [], {}, [], []
    qetz_read = 0
    roots = workspace_roots()
    for f in files:
        # A link in the folder can lead out of the workspace
        if _leads_out(f, d, roots):
            unreadable.append({"file": f.name, "error": "a link that leads out of the workspace"})
            continue
        if _is_saved_first(f):
            if qetz_read >= max_qetz:
                skipped.append(f.name)
                continue
            qetz_read += 1
        try:
            root = ET.parse(_as_qet(f)).getroot()
        except (ET.ParseError, ValueError, OSError) as exc:
            unreadable.append({"file": f.name, "error": str(exc)})
            continue
        n = ne = 0
        # a folio's numbering rule is a <conductor> too, and no wire
        for node in (root.iterfind(".//conductors/conductor") if tag == "conductor"
                     else root.iter(tag)):
            n += 1
            v = (node.get(attribute) or "").strip()
            if v:
                ne += 1
                values[v] = values.get(v, 0) + 1
        total += n
        non_empty += ne
        per_file.append({"file": f.name, tag: n, "non_empty": ne})
    return {
        "directory": str(d), "files": len(files), "unreadable": unreadable,
        **({"skipped_qetz": skipped,
            "note": f"only the first {max_qetz} .qetz and .qetdb were read (max_qetz)"}
           if skipped else {}),
        "tag": tag, "attribute": attribute,
        "total": total, "non_empty": non_empty,
        "distinct_values": sorted(values.items(), key=lambda kv: -kv[1])[:25],
        "per_file": per_file,
    }


def _terminals_in_index_order(terminal_nodes) -> tuple:
    """Order an element's terminals the way QElectroTech indexes them.

    Not file order. Element::parseTerminal() re-sorts the terminals every
    time it adds one, top to bottom and then left to right, on each
    terminal's local (y, x) -- Terminal::dockConductor() is mapToScene() of
    its position, evaluated while the element still sits unrotated at the
    origin. So the terminal a script reaches as index 0 is the topmost one,
    whatever order the .elmt lists them in: bobine_ka_a_remanence.elmt
    writes A2 (y=20) before A1 (y=-20), and add_conductor's index 0 is A1.
    Getting this wrong wires the wrong end of a coil and nothing complains.

    Returns (nodes in index order, ambiguous). Two terminals at the same
    point tie, and the C++ sort is not stable, so which one is index 0 is
    not defined; ambiguous says so instead of pretending.
    """
    def key(t):
        try:
            return (float(t.get("y", 0)), float(t.get("x", 0)))
        except ValueError:
            return (0.0, 0.0)
    ordered = sorted(terminal_nodes, key=key)
    keys = [key(t) for t in ordered]
    return ordered, len(keys) != len(set(keys))


def tool_element_info(path: str) -> dict:
    """Introspect a .elmt: names, terminals, and which info fields it carries."""
    root = _root(path)
    names = {n.get("lang"): (n.text or "") for n in root.iter("name")}
    ordered, ambiguous = _terminals_in_index_order(list(root.iter("terminal")))
    terminals = [{"index": i, "x": t.get("x"), "y": t.get("y"),
                  "orientation": t.get("orientation"),
                  "name": t.get("name", ""), "type": t.get("type", ""),
                  "uuid": t.get("uuid", "")}
                 for i, t in enumerate(ordered)]
    info_fields = sorted({(i.text or "").strip()
                          for i in root.iter("info_name") if (i.text or "").strip()})
    parts = {}
    part_list = []
    desc = root.find("description")
    for child in (desc if desc is not None else []):
        parts[child.tag] = parts.get(child.tag, 0) + 1
        if child.tag != "terminal":
            # uuid is empty for a part saved before parts carried one; the
            # element editor gives it one on the next save.
            part_list.append({"type": child.tag, "uuid": child.get("uuid", "")})
    return {
        "file": str(Path(path).expanduser()),
        "type": root.get("type", ""), "link_type": root.get("link_type", ""),
        "width": root.get("width"), "height": root.get("height"),
        "names": names,
        "terminal_count": len(terminals), "terminals": terminals,
        "terminal_order": "index order: top to bottom then left to right, "
                          "not the file's order" + (
                              "; two terminals share a point, so their relative "
                              "index is undefined" if ambiguous else ""),
        "info_fields": info_fields,
        "parts": parts,
        "part_list": part_list,
    }


def _copies_executable(platform: str = sys.platform, src: Path | None = None,
                       appdir: str | None = None) -> bool:
    """Whether _run_qet() runs a private copy of QElectroTech @p src on
    @p platform: not on Windows or macOS, nor when @p src lies inside
    @p appdir, the mounted AppImage QElectroTech runs from, nor inside any
    AppImage folder (see _appimage_root() and _launch_executable())."""
    if platform in ("win32", "darwin"):
        return False
    if src is not None and appdir:
        try:
            Path(src).resolve().relative_to(Path(appdir).resolve())
            return False
        except ValueError:
            pass
    if src is not None and _appimage_root(Path(src)) is not None:
        return False
    return True


def _appimage_root(src: Path) -> Path | None:
    """The AppImage folder @p src belongs to, or None.

    An AppImage unpacked with --appimage-extract, or mounted, is a folder
    with AppRun at its top and the program in usr/bin. APPDIR names that
    folder only inside a process AppRun started, so a QET_BINARY pointing
    into an unpacked folder from outside arrives without it: @p src is
    AppRun itself, or a program two levels under a folder that has one
    (#2037)."""
    path = src.resolve()
    if path.name == "AppRun":
        return path.parent
    for parent in list(path.parents)[:3]:
        if (parent / "AppRun").is_file():
            return parent
    return None


def _launch_executable(src: Path, sandbox: Path, copy: bool) -> Path:
    """The executable _run_qet() starts: a private copy when @p copy is set,
    otherwise the original.

    The copy gives each run its own SingleApplication key, which is derived
    from the executable's path. Three kinds of install cannot run a copy:

    - Windows: a program loads its DLLs from its own folder, so a copy on
      its own dies before main() (0xC0000135, DLL not found).
    - macOS: a copy taken out of the signed .app bundle is killed at launch
      (exit 137) and has lost the path to the bundle's Qt frameworks
      (qelectrotech-source-mirror#1178).
    - Linux AppImage: the program finds its Qt through RUNPATH
      $ORIGIN/../lib, which points at nothing once copied out, so the copy
      loads the system's Qt or none (qelectrotech-source-mirror#2038). The
      EPLAN and FluidSIM importers start this server with QET_BINARY inside
      the mounted AppImage; an AppImage file named as QET_BINARY is still
      copied, whole.

    There, run the original instead: every flag this server passes is a CLI
    export flag or --run, and QElectroTech handles both and returns before
    it constructs SingleApplication (main.cpp), so there is no instance to
    be handed to. The copy stays elsewhere for builds from before that
    early return.
    """
    if not copy:
        return src
    exe = sandbox / f"qet-mcp-{os.getpid()}"
    shutil.copy2(src, exe)
    return exe


def _title_block_args(src: Path) -> list:
    """The option that names the title blocks of the AppImage the program
    @p src is in, mounted or unpacked: that QElectroTech is built for
    /usr/share and would look there. No other install needs it."""
    root = _appimage_root(src)
    if root is None:
        return []
    folder = root / "usr" / "share" / "qelectrotech" / "titleblocks"
    return [f"--common-tbt-dir={folder}/"] if folder.is_dir() else []


def _launch_env(env: dict, home: Path, windows: bool) -> dict:
    """The environment _run_qet() starts QElectroTech in.

    A private HOME and XDG directories, and QET_SETTINGS_DIR pointing into
    them. HOME and XDG move QElectroTech's settings only on Linux: Qt keeps
    them in the registry on Windows and in the user's preferences on
    macOS, so without QET_SETTINGS_DIR every run there read the user's own
    settings and never saw a collection path written for it
    (qelectrotech-source-mirror#1178). A QElectroTech that knows the
    variable keeps its settings in an INI file in that folder instead.

    Except on Windows, also Qt's offscreen platform so no display is
    needed. The Windows packages ship only the qwindows platform plugin:
    asked for "offscreen", Qt finds no plugin and stops at a message box
    nobody can close, so every call hung until its timeout. The export
    flags and --run open no window there, so the default platform is what
    they need.
    """
    env = dict(env,
               HOME=str(home),
               XDG_CONFIG_HOME=str(home / ".config"),
               XDG_DATA_HOME=str(home / ".local" / "share"),
               QET_SETTINGS_DIR=str(home / ".config"))
    if not windows:
        env["QT_QPA_PLATFORM"] = "offscreen"
    return env


def _collection_setting(collection: PurePath | None = None,
                        custom: PurePath | None = None,
                        company: PurePath | None = None) -> str:
    """The settings file that points QElectroTech at its collections.

    Forward slashes: Qt reads a backslash in these files as an escape, so a
    Windows path written as-is arrives mangled."""
    lines = ["[elements-collections]"]
    for key, path in (("common", collection), ("custom", custom), ("company", company)):
        if path is not None:
            lines.append(f"{key}-collection-path={path.as_posix()}")
    return "\n".join(lines) + "\n"


def _user_collections() -> dict:
    """The user and company collections of the QElectroTech this server
    works with, as qet-assistant.json names them: {"custom": Path, ...}.

    The sandbox's own HOME hides them: on Linux QElectroTech finds the user
    collection under XDG_DATA_HOME, which the sandbox replaces, so a
    custom:// path failed there while the same call worked on macOS
    (qelectrotech-source-mirror#1450). Only folders that exist are kept."""
    folders = (assistant_info() or {}).get("folders") or {}
    found = {}
    for scheme in ("custom", "company"):
        named = folders.get(f"elements_{scheme}")
        # QET_CUSTOM_ELEMENTS_DIR / QET_COMPANY_ELEMENTS_DIR name the folder
        # for this process instead: a program that writes the parts it
        # places (the EPLAN import) or a test with a collection of its own
        override = os.environ.get(f"QET_{scheme.upper()}_ELEMENTS_DIR", "").strip()
        if override:
            named = override
        if isinstance(named, str) and named and Path(named).is_dir():
            found[scheme] = Path(named)
    return found


def _keep_tail(text: str, tail: int) -> str:
    """The last `tail` characters of a run's output, but every line an edit
    script reported through its marker kept whole, wherever it stands.

    A large qet_edit logs far more than `tail` characters; cut from the
    front, it lost the capability report the script makes first, and the
    tool then said the binary had never run the script."""
    if len(text) <= tail:
        return text
    marked = [ln for ln in text.splitlines() if "QETEDIT " in ln]
    rest = text[-tail:]
    if not marked:
        return rest
    kept = set(rest.splitlines())
    return "\n".join([ln for ln in marked if ln not in kept] + [rest])


# How a failed start reads on stderr: the loader missing a library or a
# version of one, or AppRun not finding the program beside it.
_START_FAILURE = re.compile(
    r"error while loading shared libraries:[^\n]*"
    r"|version `[^']+' not found[^\n]*"
    r"|usr/bin/qelectrotech: No such file or directory")


def _run_qet(binary: str, args: list[str], timeout: int = 180,
             elements_dir: str | None = None,
             script: str | None = None, tail: int = 4000,
             extra_env: dict | None = None) -> dict:
    """Launch QElectroTech headlessly, carrying the known launch traps.

    SingleApplication keys its socket on applicationFilePath(), so a second
    launch of the same path forwards its request to an already-running
    instance and returns THAT process's answer with no error. Copying the
    binary to a unique path gives this run its own socket. A symlink will
    not do: applicationFilePath() resolves it back.

    The sandbox HOME that isolation buys also costs something, and it is
    not obvious: with no settings file, QETApp::commonElementsDir() falls
    back to the compiled-in QET_COMMON_COLLECTION_PATH, which on a machine
    that has never run `make install` does not exist. Every "common://..."
    path then fails to resolve and the only symptom is addElement()
    reporting "does not resolve to an element" for a file that is plainly
    there. elements_dir writes the one setting that fixes it. The user and
    company collections are written too, from qet-assistant.json, so that
    custom:// and company:// paths resolve as they do in the application;
    on Linux the sandbox's XDG_DATA_HOME would otherwise hide the user
    collection (#1450). The file name
    is not free-choice: QSettings derives it from the organisation and
    application names main.cpp sets before this branch runs. It is written
    twice: QElectroTech/QElectroTech.ini is what a QElectroTech that knows
    QET_SETTINGS_DIR reads, on every system (see _launch_env()), and
    QElectroTech/QElectroTech.conf is what an older one reads on Linux.

    script, when given, is written into the sandbox and passed to --run.
    It lives inside the temporary directory so it cannot collide with a
    concurrent call, and it is returned to the caller on failure, because a
    generated script nobody can see is not debuggable.

    The environment is inherited, not rebuilt, so QET_ENABLE_SCRIPTING
    reaches QElectroTech from wherever this server was started -- normally
    the "env" block of the MCP client's own configuration. That is the
    consent: whoever configured this server and pointed it at a
    QElectroTech binary made the choice, and their interactive
    QElectroTech keeps whatever its own setting says. This server does not
    set the variable itself, because a switch a program turns on for
    itself is not a switch.
    """
    src = Path(binary).expanduser()
    if not src.is_file() or not os.access(src, os.X_OK):
        raise ValueError(f"not an executable: {src}")
    with tempfile.TemporaryDirectory(prefix="qet-mcp-") as tmp:
        sandbox = Path(tmp)
        exe = _launch_executable(src, sandbox, _copies_executable(
            src=src, appdir=os.environ.get("APPDIR")))
        home = sandbox / "home"
        (home / ".config").mkdir(parents=True)
        (home / ".local" / "share").mkdir(parents=True)
        coll = None
        if elements_dir:
            coll = Path(elements_dir).expanduser()
            if not coll.is_dir():
                raise ValueError(f"no such elements directory: {coll}")
        user = _user_collections()
        if coll or user:
            cfg = home / ".config" / "QElectroTech"
            cfg.mkdir(parents=True, exist_ok=True)
            setting = _collection_setting(coll, user.get("custom"), user.get("company"))
            for name in ("QElectroTech.ini", "QElectroTech.conf"):
                (cfg / name).write_text(setting, encoding="utf-8")
        if script is not None:
            script_path = sandbox / "qet-mcp-edit.js"
            script_path.write_text(script, encoding="utf-8")
            args = ["--run", str(script_path), *args, *_title_block_args(src)]
        env = _launch_env(dict(os.environ), home, os.name == "nt")
        env.update(extra_env or {})
        try:
            p = subprocess.run([str(exe), *args], env=env, timeout=timeout,
                               capture_output=True, encoding="utf-8", errors="replace")
        except subprocess.TimeoutExpired:
            return {"ok": False, "timed_out": True, "timeout_s": timeout,
                    "hint": "a modal dialog during load will hang a headless "
                            "run; check the project's format version"}
        result = {"ok": p.returncode == 0, "exit_code": p.returncode,
                  "stdout": _keep_tail(p.stdout, tail), "stderr": _keep_tail(p.stderr, tail)}
        # A program that cannot load its libraries never reaches main(), so
        # a tool reading its output finds nothing and guesses at why. Say
        # what the loader said instead (#2037).
        if not result["ok"] and _START_FAILURE.search(p.stderr):
            result["hint"] = (
                "QElectroTech did not start: "
                + _START_FAILURE.search(p.stderr).group(0).strip()
                + ". Point QET_BINARY at an installed QElectroTech, or at "
                "AppRun or usr/bin/qelectrotech inside an AppImage folder.")
        # QElectroTech refuses --run when scripting is switched off, which
        # it is by default. Its own message is clear but French, and it
        # names a settings dialog that nobody driving this server is
        # looking at -- so say the thing that actually applies here. Keyed
        # on QElectroTech naming the variable, with exit 3 as a fallback
        # for a future build that words the refusal differently.
        if script is not None and not result["ok"] and (
                "QET_ENABLE_SCRIPTING" in p.stderr or p.returncode == 3):
            result["hint"] = (
                "this tool drives QElectroTech through a script, and this "
                "QElectroTech has scripting switched off. Add "
                "QET_ENABLE_SCRIPTING=1 to the environment this server is "
                "started in -- in an MCP client that is the \"env\" block of "
                "its entry in the client configuration. Only qet_query, "
                "qet_continuity, qet_check, qet_layout_check, qet_project_new, "
                "qet_edit, "
                "qet_script_api, qet_script_test, qet_script_install, "
                "qet_script_remove and qet_recording_check need it; every "
                "other tool either reads "
                "the file directly "
                "or uses a plain CLI flag.")
        return result


def _source_date_epoch(value) -> int:
    """The SOURCE_DATE_EPOCH a reproducible export uses: @p value when the
    caller gives one, else the one this server was started with, else 0.

    0 (1 January 1970) rather than a date read from the project: the file's
    modification time changes with every copy and checkout, and a date the
    drawing carries is a title block field, not when the PDF was made. A
    caller who wants a meaningful date passes it.
    """
    if value is None:
        value = os.environ.get("SOURCE_DATE_EPOCH", "0")
    try:
        seconds = None if isinstance(value, (bool, float)) else int(value)
    except (TypeError, ValueError):
        seconds = None
    if seconds is None or seconds < 0:
        raise ValueError(f"source_date_epoch must be a whole number of seconds "
                         f"since 1970, got {value!r}")
    return seconds


def _refuse_links_out(folder: Path, suffix: str) -> None:
    """Refuse a folder with a file of this kind that is really elsewhere."""
    if not folder.is_dir():
        return
    for f in sorted(folder.iterdir()):
        if f.suffix.lower() == "." + suffix and _leads_out(f, folder, workspace_roots()):
            raise ValueError(f"{f} is a link that leads out of the workspace")


def _same_file(a: Path, b: Path) -> bool:
    try:
        return a.resolve() == b.resolve() or a.samefile(b)
    except (OSError, RuntimeError):
        return False


def tool_export(binary: str, project: str, format: str, output: str,
                timeout: int = 180, reproducible: bool = False,
                source_date_epoch: int | None = None,
                no_slaves: bool = False, no_junctions: bool = False) -> dict:
    if format not in EXPORT_FORMATS:
        raise ValueError(f"unknown format {format!r}; "
                         f"expected one of {', '.join(sorted(EXPORT_FORMATS))}")
    if (no_slaves or no_junctions) and format != "bom":
        raise ValueError("no_slaves and no_junctions only apply to format \"bom\"")
    proj = Path(project).expanduser()
    if not proj.is_file():
        raise ValueError(f"no such project: {proj}")
    # "overwrite" is for an export made before, not for the drawing itself
    if _same_file(Path(output).expanduser(), proj):
        raise ValueError("output must differ from project: the export would replace the project")
    # These write a file per folio into a folder, and would follow a link
    _refuse_links_out(Path(output).expanduser(), format)
    # The CLI matches its flags by exact string (cli_export.cpp:828) and takes
    # the project and output as the two positional arguments after the flag
    # (:862, :882). A "--export-bom=out.csv" form is NOT recognised: it fails
    # the flag test, so the run is not treated as an export at all and the
    # application starts its GUI instead, which then hangs on an offscreen
    # platform. Order matters here.
    flag = EXPORT_FORMATS[format]
    # SOURCE_DATE_EPOCH (reproducible-builds.org) makes --export-pdf write
    # the same bytes for the same project: the dates it names instead of
    # now, a document id from the project file, fonts in a fixed order.
    extra_env = None
    if reproducible or source_date_epoch is not None:
        epoch = _source_date_epoch(source_date_epoch)
        extra_env = {"SOURCE_DATE_EPOCH": str(epoch)}
    args = [flag, str(proj), output]
    if no_slaves:
        args.append("--no-slaves")
    if no_junctions:
        args.append("--no-junctions")
    result = _run_qet(binary, args, timeout, extra_env=extra_env)
    out = Path(output).expanduser()
    result["output"] = str(out)
    result["output_exists"] = out.exists()
    if out.exists() and out.is_file():
        result["output_bytes"] = out.stat().st_size
        if extra_env and format == "pdf":
            # A QElectroTech older than this option ignores the variable and
            # writes the time of the export, so say whether this one did.
            stamp = datetime.datetime.fromtimestamp(epoch, datetime.timezone.utc)
            honoured = (b"/CreationDate (D:" + stamp.strftime("%Y%m%d%H%M%S").encode()
                        + b"Z)") in out.read_bytes()
            result["reproducible"] = honoured
            if not honoured:
                result["hint"] = ("this QElectroTech ignores SOURCE_DATE_EPOCH, so the "
                                  "PDF carries the time of the export; it needs a build "
                                  "with repeatable PDF export")
    return result


# --------------------------------------------------------------------------
# qet_element_build: author a .elmt definition
# --------------------------------------------------------------------------

# Derived from the 6,918 shipped elements rather than from documentation:
# these are the attributes each part tag actually carries. Everything not
# listed here is refused, so a typo becomes an error instead of an
# attribute QElectroTech silently ignores.
PART_SCHEMA = {
    "line":    {"required": ("x1", "y1", "x2", "y2"),
                "optional": ("end1", "end2", "length1", "length2")},
    "rect":    {"required": ("x", "y", "width", "height"), "optional": ("rx", "ry")},
    "ellipse": {"required": ("x", "y", "width", "height"), "optional": ()},
    "circle":  {"required": ("x", "y", "diameter"), "optional": ()},
    "arc":     {"required": ("x", "y", "width", "height", "start", "angle"),
                "optional": ()},
    "polygon": {"required": ("points",), "optional": ("closed",)},
    "text":    {"required": ("x", "y", "text"), "optional": ("size", "rotation", "color")},
}

DEFAULT_STYLE = "line-style:normal;line-weight:normal;filling:none;color:black"

TERMINAL_ORIENTATIONS = ("n", "s", "e", "w")

# As used in the collection. "thumbnail" is included because it is the
# second most common value, not because this tool can build a good one.
LINK_TYPES = ("simple", "thumbnail", "master", "slave", "terminal",
              "next_report", "previous_report")


def _f(value, where: str) -> float:
    try:
        return float(value)
    except (TypeError, ValueError):
        raise ValueError(f"{where}: expected a number, got {value!r}")


def _part_extent(kind: str, part: dict) -> list:
    """The x,y points a part reaches, for the bounding box."""
    g = lambda k: _f(part[k], f"{kind}.{k}")
    if kind == "line":
        return [(g("x1"), g("y1")), (g("x2"), g("y2"))]
    if kind in ("rect", "ellipse", "arc"):
        x, y, w, h = g("x"), g("y"), g("width"), g("height")
        return [(x, y), (x + w, y + h)]
    if kind == "circle":
        x, y, d = g("x"), g("y"), g("diameter")
        return [(x, y), (x + d, y + d)]
    if kind == "polygon":
        return [(_f(px, "polygon point"), _f(py, "polygon point"))
                for px, py in part["points"]]
    if kind == "text":
        return [(g("x"), g("y"))]
    return []


def _element_geometry(parts: list, terminals: list) -> dict:
    """Bounding box, then a declared box that contains it.

    The .elmt header carries width/height/hotspot_x/hotspot_y, and the
    relationship to the drawing is a containment constraint rather than a
    formula: the declared box runs from (-hotspot_x, -hotspot_y) to
    (width - hotspot_x, height - hotspot_y) in the element's own
    coordinates, and the drawing has to fit inside it. Checked against the
    shipped collection, where authors chose their own margins -- one
    element pads 2 units on the left and 3 on the right, another 8 and 2 --
    so there is nothing to copy, only an invariant to satisfy.

    Sizes are rounded out to multiples of 10, which is what every element
    sampled from the collection uses and what keeps terminals on the grid.
    """
    points = []
    for part in parts:
        points += _part_extent(part["type"], part)
    for t in terminals:
        points.append((_f(t["x"], "terminal.x"), _f(t["y"], "terminal.y")))
    if not points:
        raise ValueError("an element needs at least one part or terminal")

    min_x = min(x for x, _ in points)
    max_x = max(x for x, _ in points)
    min_y = min(y for _, y in points)
    max_y = max(y for _, y in points)

    import math
    pad = 5.0
    hotspot_x = int(math.ceil((-min_x + pad) / 10.0) * 10)
    hotspot_y = int(math.ceil((-min_y + pad) / 10.0) * 10)
    width = int(math.ceil((max_x + hotspot_x + pad) / 10.0) * 10)
    height = int(math.ceil((max_y + hotspot_y + pad) / 10.0) * 10)

    # The invariant, asserted rather than trusted: an element whose drawing
    # escapes its declared box is the classic way a hand-written .elmt
    # renders clipped in the collection panel while looking fine in XML.
    if not (-hotspot_x <= min_x and max_x <= width - hotspot_x
            and -hotspot_y <= min_y and max_y <= height - hotspot_y):
        raise ValueError(
            f"internal error: declared box ({-hotspot_x}, {-hotspot_y}) to "
            f"({width - hotspot_x}, {height - hotspot_y}) does not contain the "
            f"drawing ({min_x}, {min_y}) to ({max_x}, {max_y})")

    return {"width": width, "height": height,
            "hotspot_x": hotspot_x, "hotspot_y": hotspot_y,
            "bbox": [min_x, min_y, max_x, max_y]}


def _validate_part(index: int, part) -> str:
    if not isinstance(part, dict):
        raise ValueError(f"part {index} is not an object: {part!r}")
    kind = part.get("type")
    if kind not in PART_SCHEMA:
        raise ValueError(f"part {index}: unknown type {kind!r}; expected one of "
                         f"{', '.join(sorted(PART_SCHEMA))}")
    spec = PART_SCHEMA[kind]
    for key in spec["required"]:
        if key not in part:
            raise ValueError(f"part {index} ({kind}) is missing {key!r}")
    allowed = set(spec["required"]) | set(spec["optional"]) | {"type", "style", "antialias", "uuid"}
    for key in part:
        if key not in allowed:
            raise ValueError(f"part {index} ({kind}): unexpected {key!r}; "
                             f"allowed: {', '.join(sorted(allowed))}")
    if "uuid" in part and not (isinstance(part["uuid"], str)
                               and _UUID_RE.fullmatch(part["uuid"])):
        raise ValueError(f"part {index} ({kind}): uuid must look like "
                         f"{{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}}, got {part['uuid']!r}")
    if kind == "polygon":
        pts = part["points"]
        if not isinstance(pts, list) or len(pts) < 2:
            raise ValueError(f"part {index} (polygon) needs at least two points")
        for pt in pts:
            if not (isinstance(pt, (list, tuple)) and len(pt) == 2):
                raise ValueError(f"part {index} (polygon): each point is [x, y], got {pt!r}")
    return kind


def _part_uuid(part: dict) -> str:
    """The caller's uuid for this part, braced as QElectroTech writes it, or
    a new one. Every part carries one, as the element editor saves them."""
    given = part.get("uuid")
    if given:
        return given if given.startswith("{") else "{" + given + "}"
    return "{" + str(__import__("uuid").uuid4()) + "}"


def _part_element(part: dict, uuid: str) -> ET.Element:
    kind = part["type"]
    node = ET.Element(kind)
    node.set("uuid", uuid)
    if kind == "polygon":
        for n, (px, py) in enumerate(part["points"], start=1):
            node.set(f"x{n}", _fmt(px))
            node.set(f"y{n}", _fmt(py))
        node.set("closed", "true" if part.get("closed", True) else "false")
    elif kind == "text":
        node.set("x", _fmt(part["x"]))
        node.set("y", _fmt(part["y"]))
        node.set("text", str(part["text"]))
        node.set("rotation", _fmt(part.get("rotation", 0)))
        node.set("font", f"Sans Serif,{int(part.get('size', 9))},-1,5,50,0,0,0,0,0")
        node.set("color", str(part.get("color", "#000000")))
        return node
    else:
        for key in PART_SCHEMA[kind]["required"] + PART_SCHEMA[kind]["optional"]:
            if key in part:
                node.set(key, _fmt(part[key]))
    node.set("antialias", "true" if part.get("antialias", True) else "false")
    node.set("style", part.get("style", DEFAULT_STYLE))
    return node


def _fmt(v) -> str:
    """Numbers the way QElectroTech writes them: no trailing .0."""
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, (int, float)):
        f = float(v)
        return str(int(f)) if f == int(f) else repr(f)
    return str(v)


def tool_element_build(output: str, names: dict, parts: list,
                       terminals: list | None = None,
                       link_type: str = "simple",
                       informations: dict | None = None,
                       uuid: str | None = None) -> dict:
    """Write a .elmt element definition.

    Unlike a project, an element definition is not rewritten by
    QElectroTech on a round trip, so generating one here is safe in a way
    that generating a .qet would not be: there is no toXml() that will
    drop what this writer did not know to emit.

    What it will not do is invent geometry. The caller supplies the parts;
    this validates them against the schema the shipped collection actually
    uses, computes the width/height/hotspot header so the declared box
    contains the drawing, and refuses anything it cannot place.
    """
    terminals = terminals or []
    if not isinstance(names, dict) or not names:
        raise ValueError('names must be a non-empty object, e.g. {"en": "Coil", "fr": "Bobine"}')
    if link_type not in LINK_TYPES:
        raise ValueError(f"unknown link_type {link_type!r}; expected one of "
                         f"{', '.join(LINK_TYPES)}")
    if not isinstance(parts, list):
        raise ValueError("parts must be a list")
    for i, part in enumerate(parts):
        _validate_part(i, part)
    for i, t in enumerate(terminals):
        if not isinstance(t, dict):
            raise ValueError(f"terminal {i} is not an object: {t!r}")
        for key in ("x", "y", "orientation"):
            if key not in t:
                raise ValueError(f"terminal {i} is missing {key!r}")
        if t["orientation"] not in TERMINAL_ORIENTATIONS:
            raise ValueError(f"terminal {i}: orientation is one of "
                             f"{', '.join(TERMINAL_ORIENTATIONS)}, got {t['orientation']!r}")
    # A master with no terminal cannot be wired, and a slave with none
    # cannot be placed on a rail -- both are silent failures at use time.
    if link_type in ("master", "slave", "simple") and not terminals:
        raise ValueError(f"a {link_type} element with no terminals cannot be connected; "
                         "add terminals, or use link_type 'thumbnail' for a drawing-only element")

    geometry = _element_geometry(parts, terminals)

    root = ET.Element("definition", {
        "version": "0.100.0", "type": "element", "link_type": link_type,
        "width": str(geometry["width"]), "height": str(geometry["height"]),
        "hotspot_x": str(geometry["hotspot_x"]), "hotspot_y": str(geometry["hotspot_y"]),
    })
    ET.SubElement(root, "uuid", {"uuid": uuid or "{" + str(__import__("uuid").uuid4()) + "}"})
    names_node = ET.SubElement(root, "names")
    for lang in sorted(names):
        ET.SubElement(names_node, "name", {"lang": lang}).text = str(names[lang])
    if informations:
        kind = ET.SubElement(root, "kindInformations")
        for key in sorted(informations):
            ET.SubElement(kind, "kindInformation", {"name": key}).text = str(informations[key])
    ET.SubElement(root, "informations")
    description = ET.SubElement(root, "description")
    part_uuids = [_part_uuid(part) for part in parts]
    if len(set(part_uuids)) != len(part_uuids):
        raise ValueError("two parts were given the same uuid")
    for part, part_uuid in zip(parts, part_uuids):
        description.append(_part_element(part, part_uuid))
    for t in terminals:
        attrs = {"x": _fmt(t["x"]), "y": _fmt(t["y"]),
                 "orientation": t["orientation"],
                 "type": t.get("type", "Generic"),
                 "uuid": "{" + str(__import__("uuid").uuid4()) + "}"}
        if t.get("name"):
            attrs["name"] = str(t["name"])
        ET.SubElement(description, "terminal", attrs)

    out = Path(output).expanduser()
    out.parent.mkdir(parents=True, exist_ok=True)
    ET.indent(root, space="    ")
    out.write_bytes(ET.tostring(root, encoding="utf-8", xml_declaration=True))

    # Read it back with the same reader every other tool here uses, rather
    # than reporting what was intended.
    check = tool_element_info(str(out))
    return {"ok": True, "output": str(out), "bytes": out.stat().st_size,
            **geometry,
            # The order add_conductor will use, which is not the order the
            # caller listed them in.
            "terminal_index_order": [t["name"] or f"({t['x']},{t['y']})"
                                    for t in check["terminals"]],
            # In the order the parts were given.
            "part_uuids": part_uuids,
            "verified": check}


# --------------------------------------------------------------------------
# qet_edit: drive the scripting API, then prove what it did
# --------------------------------------------------------------------------

# op name -> (qet method, argument spec). A spec entry is (json key, kind),
# where kind says how the value is turned into JavaScript and, for "folio"
# and "elmt", that it may be a "$name" reference to an earlier op's result.
OPS = {
    "add_folio":        (None,                  []),
    "set_folio_title":  ("setFolioTitle",       [("folio", "folio"), ("title", "str")]),
    "add_element":      ("addElement",          [("folio", "folio"), ("path", "str"),
                                                 ("x", "num"), ("y", "num")]),
    "set_position":     ("setElementPosition",  [("folio", "folio"), ("element", "elmt"),
                                                 ("x", "num"), ("y", "num")]),
    "move_element":     ("moveElement",         [("folio", "folio"), ("element", "elmt"),
                                                 ("dx", "num"), ("dy", "num")]),
    "rotate_element":   ("rotateElement",       [("folio", "folio"), ("element", "elmt"),
                                                 ("angle", "num")]),
    "mirror_element":   ("mirrorElement",       [("folio", "folio"), ("element", "elmt"),
                                                 ("vertical", "bool")]),
    "set_label":        ("setElementLabel",     [("folio", "folio"), ("element", "elmt"),
                                                 ("label", "str")]),
    "set_info":         ("setElementInfo",      [("folio", "folio"), ("element", "elmt"),
                                                 ("key", "str"), ("value", "str")]),
    "add_conductor":    ("addConductor",        [("folio", "folio"),
                                                 ("from", "elmt"), ("from_terminal", "term"),
                                                 ("to", "elmt"), ("to_terminal", "term")]),
    "delete_element":   ("deleteElement",       [("folio", "folio"), ("element", "elmt")]),
    "set_conductor":    ("setConductorProperty", [("folio", "folio"), ("element", "elmt"),
                                                  ("terminal", "term"), ("property", "str"),
                                                  ("value", "str")]),
    "move_conductor_segment": ("moveConductorSegment", [("folio", "folio"), ("element", "elmt"),
                                                         ("terminal", "term"), ("segment", "num"),
                                                         ("dx", "num"), ("dy", "num")]),
    # Redraws one conductor around the symbols in its way; the result is
    # "routed", or "no-route" when there is none, the path then unchanged.
    "route_conductor":  ("routeConductor",      [("folio", "folio"), ("element", "elmt"),
                                                 ("terminal", "term")]),
    # Routes several wires of one folio together, e.g. L1, L2 and L3 to the
    # same loads: every order is tried and the one with the fewest crossings
    # kept, as one undo step. "conductors" are the wires' uuids (qet_conductors).
    "route_conductors": ("routeConductorsByUuid", [("folio", "folio"), ("conductors", "list")]),
    # The path a drawing gave the wire, through its corners ("x,y;x,y",
    # scene coordinates, from "from"): an importer keeps the source's
    # routing. "set", or "kept" when the corners do not make horizontal
    # and vertical segments, the path then unchanged.
    "set_conductor_path": ("setConductorPathBetween", [("folio", "folio"),
                                                 ("from", "elmt"), ("from_terminal", "term"),
                                                 ("to", "elmt"), ("to_terminal", "term"),
                                                 ("corners", "str")]),
    "link_elements":    ("linkElements",        [("folio", "folio"), ("element", "elmt"),
                                                 ("to_folio", "folio"), ("to", "elmt")]),
    "link_plc_io":      ("linkElements",        [("folio", "folio"), ("element", "elmt"),
                                                 ("to_folio", "folio"), ("to", "elmt"),
                                                 ("io_index", "folio")]),
    "unlink_element":   ("unlinkElement",       [("folio", "folio"), ("element", "elmt")]),
    "add_plc_io":       ("addPlcIO",            [("folio", "folio"), ("element", "elmt"),
                                                 ("type", "str"), ("address", "str"),
                                                 ("function", "str"), ("comment", "str")]),
    "set_plc_io":       ("setPlcIO",            [("folio", "folio"), ("element", "elmt"),
                                                 ("index", "folio"), ("property", "str"),
                                                 ("value", "str")]),
    "remove_plc_io":    ("removePlcIO",         [("folio", "folio"), ("element", "elmt"),
                                                 ("index", "folio")]),
    # Texts, shapes and images are addressed by "index": their index in a
    # position-sorted listing, which add_text/add_shape return, or their
    # uuid, which does not shift when another one is added. So
    # it can be named as "$id". Indexes shift when one is added or deleted.
    "delete_conductor": ("deleteConductor",     [("folio", "folio"), ("element", "elmt"),
                                                 ("terminal", "term")]),
    "remove_folio":     ("removeFolio",         [("folio", "folio")]),
    "set_folio":        ("setFolioProperty",    [("folio", "folio"), ("property", "str"),
                                                 ("value", "str")]),
    # A cable drawn across conductors, as the cable tool draws it: every
    # conductor the line crosses gets the next core and its colour.
    "add_cable":             ("addCable",            [("folio", "folio"), ("designation", "str"),
                                                      ("type", "str"), ("core_colors", "list"),
                                                      ("length", "str"),
                                                      ("x1", "num"), ("y1", "num"),
                                                      ("x2", "num"), ("y2", "num")]),
    "add_terminal_strip":    ("addTerminalStrip",    [("installation", "str"), ("location", "str"),
                                                      ("name", "str")]),
    "remove_terminal_strip": ("removeTerminalStrip", [("strip", "folio")]),
    "add_to_strip":          ("addTerminalToStrip",  [("strip", "folio"), ("folio", "folio"),
                                                      ("element", "elmt")]),
    "group_terminals":       ("groupTerminals",       [("strip", "folio"), ("indices", "indices")]),
    "bridge_terminals":      ("bridgeTerminals",      [("strip", "folio"), ("indices", "indices")]),
    "sort_terminal_strip":   ("sortTerminalStrip",    [("strip", "folio")]),
    "add_autonum":      ("addAutoNum",          [("kind", "str"), ("name", "str"),
                                                 ("parts", "list")]),
    "remove_autonum":   ("removeAutoNum",       [("kind", "str"), ("name", "str")]),
    "rename_autonum":   ("renameAutoNum",       [("kind", "str"), ("name", "str"),
                                                 ("new_name", "str")]),
    # A plant or a location renamed in the whole project, in one undo step.
    # Every key is required: the caller says whether the new name may be an
    # existing one (merge) and which wire counters win (higher, new, old).
    "rename_plant":     ("renamePlant",         [("plant", "str"), ("new_name", "str"),
                                                 ("merge", "bool"), ("counters", "str")]),
    "rename_location":  ("renameLocation",      [("plant", "str"), ("location", "str"),
                                                 ("new_name", "str"), ("merge", "bool")]),
    "use_conductor_autonum": ("useConductorAutoNum", [("folio", "folio"), ("name", "str")]),
    "use_element_autonum": ("useElementAutoNum", [("name", "str")]),
    "number_element":   ("numberElement",       [("folio", "folio"), ("element", "elmt")]),
    "renumber_element_autonum": ("renumberElementAutoNum", [("name", "str")]),
    "free_element_numbers": ("freeElementNumbers", [("folio", "folio"), ("element", "elmt")]),
    "assign_element_number": ("assignElementNumber", [("folio", "folio"), ("element", "elmt"),
                                                      ("number", "num")]),
    "assign_element_autonum": ("assignElementAutoNum", [("name", "str"), ("folio", "folio"),
                                                        ("element", "elmt"), ("overwrite", "bool")]),
    # The text fields drawn on a symbol. Indexed within the element's own
    # list, which follows its definition and shifts on delete (and undo of a
    # delete puts the field back at the end).
    "add_element_text":    ("addElementText",         [("folio", "folio"), ("element", "elmt"),
                                                       ("source", "str"), ("value", "str"),
                                                       ("x", "num"), ("y", "num")]),
    "set_element_text":    ("setElementTextProperty", [("folio", "folio"), ("element", "elmt"),
                                                       ("index", "element_text"), ("property", "str"),
                                                       ("value", "str")]),
    "delete_element_text": ("deleteElementText",      [("folio", "folio"), ("element", "elmt"),
                                                       ("index", "element_text")]),
    # The label and notes of each symbol as one block at one of nine points
    # around it (Edit > Place symbol texts): top-left, top, top-right,
    # left, center, right, bottom-left, bottom, bottom-right.
    "place_element_texts": ("placeElementTexts",      [("folio", "folio"), ("elements", "elmts"),
                                                       ("where", "str")]),
    # Returns the uuids of the copies IN THE ORDER the elements were named,
    # so "$copies[0]" is the copy of the first one. Conductors between the
    # copied elements are copied with them; copies arrive without labels or
    # wire numbers, as they do on a paste in the application.
    "insert_folio":     ("insertFolio",         [("position", "folio")]),
    # Reads, not edits: the result is reported in the operations list, so a
    # follow-up call can lay something out relative to it.
    "element_geometry": ("elementGeometry",     [("folio", "folio"), ("element", "elmt")]),
    # Undo/redo act on QElectroTech's undo stack for this run, one command at
    # a time. Consecutive edits to the same property or information key merge
    # into one command, so one undo can revert several of them.
    "undo":             ("undo",                []),
    "redo":             ("redo",                []),
    "search_and_replace": ("searchAndReplace",  [("kind", "str"), ("field", "str"),
                                                 ("pattern", "str"), ("replacement", "str"),
                                                 ("regex", "bool"), ("case_sensitive", "bool")]),
    "set_project_title": ("setProjectTitle",    [("title", "str")]),
    "set_folio_border": ("setFolioBorder",      [("folio", "folio"), ("property", "str"),
                                                 ("value", "str")]),
    # A folio's conductor defaults, or with "folio": -1 the project's ones
    # that each new folio copies.
    "set_conductor_default": ("setConductorDefault", [("folio", "folio"), ("property", "str"),
                                                      ("value", "str")]),
    "embed_title_block_template": ("embedTitleBlockTemplate", [("name", "str")]),
    # The template itself, as XML with its logos inside, and optionally the
    # folio to show it. Returns the template's name.
    "set_title_block_template": ("setTitleBlockTemplateXml", [("xml", "str"),
                                                              ("folio", "folio")]),
    "duplicate_elements": ("duplicateElements", [("folio", "folio"), ("elements", "elmts"),
                                                 ("to_folio", "folio"), ("x", "num"), ("y", "num")]),
    "add_text":         ("addText",             [("folio", "folio"), ("text", "str"),
                                                 ("x", "num"), ("y", "num")]),
    "set_text":         ("setTextContent",      [("folio", "folio"), ("index", "text"),
                                                 ("text", "str")]),
    "set_text_color":   ("setTextColor",        [("folio", "folio"), ("index", "text"),
                                                 ("color", "str")]),
    "rotate_text":      ("setTextRotation",     [("folio", "folio"), ("index", "text"),
                                                 ("angle", "num")]),
    "delete_text":      ("deleteText",          [("folio", "folio"), ("index", "text")]),
    "add_shape":        ("addShape",            [("folio", "folio"), ("shape", "str"),
                                                 ("x1", "num"), ("y1", "num"),
                                                 ("x2", "num"), ("y2", "num")]),
    "set_shape":        ("setShapeProperty",    [("folio", "folio"), ("index", "shape"),
                                                 ("property", "str"), ("value", "str")]),
    "add_image":        ("addImage",            [("folio", "folio"), ("file", "str"),
                                                 ("x", "num"), ("y", "num")]),
    "add_pdf_page":     ("addPdfPage",           [("folio", "folio"), ("file", "str"),
                                                 ("page", "num"), ("dpi", "num"),
                                                 ("x", "num"), ("y", "num")]),
    "scale_image":      ("setImageScale",       [("folio", "folio"), ("index", "image"),
                                                 ("factor", "num")]),
    "rotate_image":     ("setImageRotation",    [("folio", "folio"), ("index", "image"),
                                                 ("angle", "num")]),
    "delete_image":     ("deleteImage",         [("folio", "folio"), ("index", "image")]),
    "delete_shape":     ("deleteShape",         [("folio", "folio"), ("index", "shape")]),
    "add_polygon":      ("addPolygon",          [("folio", "folio"), ("points", "points"),
                                                 ("closed", "bool")]),
    "set_shape_polygon": ("setShapePolygon",    [("folio", "folio"), ("index", "shape"),
                                                 ("points", "points")]),
    "add_path":         ("addPath",             [("folio", "folio"), ("nodes", "nodes"),
                                                 ("closed", "bool")]),
    "set_shape_path_nodes": ("setShapePathNodes", [("folio", "folio"), ("index", "shape"),
                                                   ("nodes", "nodes")]),
    "set_shape_closed": ("setShapeClosed",      [("folio", "folio"), ("index", "shape"),
                                                 ("closed", "bool")]),
    "add_table":        ("addTable",            [("folio", "folio"), ("kind", "str"),
                                                 ("name", "str"), ("query", "str")]),
    "set_table_position": ("setTablePosition",  [("folio", "folio"), ("table", "table"),
                                                 ("x", "num"), ("y", "num")]),
    "delete_table":     ("deleteTable",         [("folio", "folio"), ("table", "table")]),
    # Lining symbols up. These run several calls each, in helpers the
    # generated script defines (qetMcp*), not one scripting call.
    "align_elements":   ("qetMcpAlign",         [("folio", "folio"), ("elements", "elmts"),
                                                 ("edge", "str"), ("to", "elmt")]),
    "distribute_elements": ("qetMcpDistribute", [("folio", "folio"), ("elements", "elmts"),
                                                 ("axis", "str"), ("pitch", "num")]),
    # Place a symbol so one of its terminals is exactly in line with
    # another symbol's: the wire between the two is then straight. Returns
    # the new element's uuid, as add_element does.
    "place_element":    ("qetMcpPlace",         [("folio", "folio"), ("path", "str"),
                                                 ("terminal", "anyterm"), ("next_to", "elmt"),
                                                 ("next_to_terminal", "anyterm"),
                                                 ("side", "str"), ("gap", "num"),
                                                 ("angle", "num")]),
    "align_terminal":   ("qetMcpAlignTerminal", [("folio", "folio"), ("element", "elmt"),
                                                 ("terminal", "anyterm"), ("to", "elmt"),
                                                 ("to_terminal", "anyterm")]),
    # Several shapes and texts drawn by one op. _DRAWING_PLANS turns the
    # arguments after the folio into the plan qetMcpDraw carries out.
    "add_location_frame": ("qetMcpDraw",         [("folio", "folio"), ("left", "num"),
                                                 ("top", "num"), ("right", "num"),
                                                 ("bottom", "num"), ("designation", "str"),
                                                 ("description", "str")]),
    "add_text_table":   ("qetMcpDraw",          [("folio", "folio"), ("x", "num"), ("y", "num"),
                                                 ("rows", "cells"), ("column_widths", "widths"),
                                                 ("row_height", "num"), ("header", "bool")]),
}

# Arguments those ops may leave out.
OP_DEFAULTS = {
    "align_elements": {"to": ""},
    "distribute_elements": {"pitch": 0},
    "place_element": {"side": "", "gap": 40, "angle": 0},
    "add_location_frame": {"description": ""},
    "add_text_table": {"column_widths": None, "row_height": 20, "header": True},
}
# add_text with any of these is addFormattedText(); without, addText(), which
# every build has.
TEXT_FORMAT = {"size": 0, "bold": False, "align": "left"}
TEXT_ALIGNS = ["left", "center", "right"]
# What set_conductor changes: every wire of the potential, or the one named.
CONDUCTOR_SCOPES = ["potential", "wire"]
# Names set_folio's "custom" cannot take: every title block fills these itself
# (TitleBlockPropertiesWidget::standardVariables()).
STANDARD_FOLIO_VARIABLES = {
    "author", "date", "title", "filename", "plant", "locmach", "folio_group",
    "folio_subgroup", "higher_plant", "higher_location", "document_kind",
    "folio_designation", "indexrev", "version", "folio", "folio-id", "folio-total",
    "auto_page_num", "previous-folio-num", "next-folio-num"}
ALIGN_EDGES = ["left", "center", "right", "top", "middle", "bottom"]
DISTRIBUTE_AXES = ["horizontal", "vertical"]
PLACE_SIDES = ["", "below", "above", "right", "left"]
# What the helpers call, beyond what every edit needs.
_HELPER_NEEDS = {
    "qetMcpAlign": {"elementGeometry", "moveElement"},
    "qetMcpDistribute": {"elementGeometry", "moveElement"},
    "qetMcpPlace": {"elementGeometry", "addElement", "deleteElement", "moveElement",
                    "rotateElement", "terminalPosition", "terminalIndex"},
    "qetMcpAlignTerminal": {"moveElement", "terminalPosition", "terminalIndex"},
    "qetMcpDraw": {"addShape", "setShapeProperty", "addText", "setTextContent", "texts",
                   "undo", "query", "folioBorder"},
}

SHAPES = ["line", "rectangle", "ellipse", "polygon"]
FOLIO_BORDER_PROPERTIES = ["columns", "column-width", "display-columns",
                           "rows", "row-height", "display-rows", "preset"]
# The sheets set_folio_border's "preset" sizes a folio for, as the scripting
# API names them (QetScriptApi::folioPresets()). Tabloid and ledger are the
# same 11 x 17 in sheet.
FOLIO_PRESETS = [f"{paper}-{orientation}"
                 for paper in ("a0", "a1", "a2", "a3", "a4", "a5",
                               "letter", "legal", "tabloid", "ledger")
                 for orientation in ("portrait", "landscape")]
ELEMENT_TEXT_SOURCES = ["text", "info", "composite"]
ELEMENT_TEXT_PROPERTIES = ["text", "source", "info", "composite", "frame", "size",
                           "x", "y", "rotation", "width"]
SHAPE_PROPERTIES = ["color", "fill", "width", "line-style", "rotation"]
AUTONUM_KINDS = ["conductor", "element", "folio"]
SEARCH_REPLACE_KINDS = ["element_info", "conductor", "text"]
FOLIO_PROPERTIES = ["title", "author", "filename", "plant", "locmach",
                    "indexrev", "folio", "template"]

# The ops that make a folio: their "$id" is an index the next insert_folio
# or remove_folio can shift, so the script also keeps the folio's uuid.
FOLIO_MAKING_OPS = ("add_folio", "insert_folio")

# The ops that address one conductor by element + terminal, and so also
# take "conductor": "{uuid}" (qet_conductors reports each one's uuid).
CONDUCTOR_UUID_OPS = ("set_conductor", "move_conductor_segment", "delete_conductor",
                      "route_conductor")

# add_conductor's "route": "default" is the application's own two or three
# segments; "avoid" then redraws the new conductor around the symbols.
ROUTE_MODES = ["default", "avoid"]

# Routing arrived after the other drawing verbs, so it is required only by
# an edit that routes: every other edit still runs on a build without it.
_ROUTE_METHODS = {"routeConductor", "routeConductorBetween", "routeConductorsByUuid",
                 "setConductorPathBetween"}

# Likewise: an edit without a template from XML runs on a build without it.
_NEWER_METHODS = {"setTitleBlockTemplateXml"}

# Accepted by set_conductor. The names are the project file's own, so what
# a script sets is what qet_conductors reports back.
CONDUCTOR_PROPERTIES = ["num", "formula", "function", "bus", "cable",
                        "tension_protocol", "conductor_color",
                        "conductor_section", "color", "text_color",
                        # the conductor's look, under the file's own names
                        "color2", "bicolor", "style", "dash-size",
                        "condsize", "numsize", "displaytext"]

# A folio's conductor defaults take the same names, plus the folio-wide
# "one text per potential" switch, which no single conductor carries.
CONDUCTOR_DEFAULT_PROPERTIES = ["onetextperfolio"] + CONDUCTOR_PROPERTIES

# Methods this tool needs that only exist in a build carrying the drawing
# verbs. Probed in the script rather than assumed, because the failure mode
# otherwise is a TypeError on line N of a generated file the caller never
# sees, reported as "the edit failed".
_REQUIRED_METHODS = sorted(({m for m, _ in OPS.values()
                             if m and not m.startswith("qetMcp")}
                            - _ROUTE_METHODS - _NEWER_METHODS) |
                           {"save", "folioCount", "conductorCount", "elementCount"})

# A free text's box, as drawing_item_view gives it, is its writing plus the
# text document's margin on every side.
TEXT_MARGIN = 4.0
FRAME_TEXT_GAP = 4.0        # clear space between a frame's line and its texts' boxes
FRAME_LINE_PITCH = 18.0     # from the designation down to the description
FRAME_TEXT_HEIGHT = 26.0    # room for one line: 22 in Latin script, 26 in Chinese
CELL_TEXT_CLEAR = 1.0       # least space between a cell's writing and the rule above it
TABLE_CELLS_MAX = 500       # QElectroTech stops a script after 30 s


def _finite(op_index: int, op: dict, key: str) -> float:
    value = op[key]
    if (not isinstance(value, (int, float)) or isinstance(value, bool)
            or not math.isfinite(value)):
        raise ValueError(f"operation {op_index}: {key!r} must be a number, got {value!r}")
    return float(value)


def _location_frame_plan(i: int, op: dict) -> dict:
    """What add_location_frame draws: a dash-dot rectangle with the
    designation, and the description under it, inside its top-right corner.

    A plan's texts each carry the box they must stay in; "right" puts the
    text against the box's right side, "middle" halfway down it."""
    left, top, right, bottom = (_finite(i, op, k) for k in ("left", "top", "right", "bottom"))
    if left >= right or top >= bottom:
        raise ValueError(f"operation {i}: the frame needs left < right and top < bottom, "
                         f"got left {left:g}, top {top:g}, right {right:g}, bottom {bottom:g}")
    for key in ("designation", "description"):
        if not isinstance(op[key], str) or "\n" in op[key]:
            raise ValueError(f"operation {i}: {key!r} must be one line of text, "
                             f"got {op[key]!r}")
    if not op["designation"].strip():
        raise ValueError(f"operation {i}: 'designation' is empty; give the location's "
                         "name, e.g. \"+CB\"")
    lines = [k for k in ("designation", "description") if op[k].strip()]
    least = 2 * FRAME_TEXT_GAP + FRAME_TEXT_HEIGHT + (len(lines) - 1) * FRAME_LINE_PITCH
    if bottom - top < least:
        raise ValueError(f"operation {i}: the frame is {bottom - top:g} px high; its "
                         f"{' and '.join(lines)} need {least:g}")
    texts = []
    for n, key in enumerate(lines):
        y = top + FRAME_TEXT_GAP + n * FRAME_LINE_PITCH
        texts.append({"name": f"the {key}", "text": op[key], "right": True, "middle": False,
                      "box": [left + FRAME_TEXT_GAP, y,
                              right - FRAME_TEXT_GAP, y + FRAME_TEXT_HEIGHT]})
    return {"name": "the frame", "box": [left, top, right, bottom],
            "shapes": [{"shape": "rectangle", "at": [left, top, right, bottom],
                        "set": {"line-style": "dashdot"}}],
            "texts": texts}


def _text_table_plan(i: int, op: dict) -> dict:
    """What add_text_table draws: one line per rule, one text per cell that
    has something in it, its writing TEXT_MARGIN px clear of the rules at
    its sides and halfway between those above and below.

    Without column_widths only QElectroTech can tell how wide the columns
    are, so the plan counts column lines across (0 is the left one) and
    "fit" tells qetMcpDraw to put them where the measured texts need them."""
    x, y, height = (_finite(i, op, k) for k in ("x", "y", "row_height"))
    rows, widths = op["rows"], op["column_widths"]
    if (not isinstance(rows, list) or not rows
            or not all(isinstance(r, list) and r for r in rows)):
        raise ValueError(f"operation {i}: 'rows' must be a non-empty list of rows, each a "
                         f"non-empty list of strings, got {rows!r}")
    columns = len(rows[0])
    for r, row in enumerate(rows):
        if len(row) != columns:
            raise ValueError(f"operation {i}: row {r} has {len(row)} cell(s) and row 0 has "
                             f"{columns}; give every row the same number (\"\" for an "
                             "empty cell)")
        for c, cell in enumerate(row):
            if not isinstance(cell, str):
                raise ValueError(f"operation {i}: row {r}, column {c} must be a string, "
                                 f"got {cell!r}")
    if len(rows) * columns > TABLE_CELLS_MAX:
        raise ValueError(f"operation {i}: a table takes at most {TABLE_CELLS_MAX} cells "
                         f"(got {len(rows) * columns}); split it")
    if not isinstance(op["header"], bool):
        raise ValueError(f"operation {i}: 'header' must be true or false, "
                         f"got {op['header']!r}")
    if height <= 0:
        raise ValueError(f"operation {i}: 'row_height' must be > 0, got {height:g}")
    if widths is not None and (
            not isinstance(widths, list) or len(widths) != columns
            or not all(isinstance(w, (int, float)) and not isinstance(w, bool)
                       and math.isfinite(w) and w > 0 for w in widths)):
        raise ValueError(f"operation {i}: 'column_widths' must be a list of {columns} "
                         f"number(s) > 0, one per column, got {widths!r}")
    xs = (list(range(columns + 1)) if widths is None
          else [x + sum(widths[:c]) for c in range(columns + 1)])
    ys = [y + r * height for r in range(len(rows) + 1)]
    shapes = [{"shape": "line", "at": [xs[0], v, xs[-1], v],
               # texts have no bold in the scripting API: the header is set
               # apart by a heavier rule under it
               "set": {"width": "2"} if op["header"] and r == 1 else {}}
              for r, v in enumerate(ys)]
    shapes += [{"shape": "line", "at": [h, ys[0], h, ys[-1]], "set": {}} for h in xs]
    over = TEXT_MARGIN - CELL_TEXT_CLEAR     # the box may pass a rule, the writing not
    texts = [{"name": f"row {r}, column {c}", "text": cell, "right": False, "middle": True,
              "box": [xs[c], ys[r] - over, xs[c + 1], ys[r + 1] + over]}
             for r, row in enumerate(rows) for c, cell in enumerate(row) if cell.strip()]
    plan = {"name": "the table", "box": [xs[0], ys[0], xs[-1], ys[-1]],
            "shapes": shapes, "texts": texts}
    if widths is None:
        plan["fit"] = {"x": x, "columns": columns, "grid": LAYOUT_GRID}
    return plan


_DRAWING_PLANS = {"add_location_frame": _location_frame_plan,
                  "add_text_table": _text_table_plan}

_MARKER = "QETEDIT "

_UUID_RE = re.compile(r"\{?[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-"
                      r"[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\}?")


def _js(value) -> str:
    """A JSON literal is a JavaScript literal for every type used here."""
    return json.dumps(value)


def _check_custom_fields(i: int, op: dict) -> None:
    """set_folio's "custom": the title block's own fields by name."""
    if "property" in op or "value" in op:
        raise ValueError(f"operation {i} (set_folio): give either \"custom\" or "
                         f"\"property\" + \"value\", not both")
    custom = op["custom"]
    if not isinstance(custom, dict) or not custom:
        raise ValueError(f"operation {i}: \"custom\" must be a non-empty object of "
                         f"name -> value, got {custom!r}")
    for key, value in custom.items():
        if not isinstance(key, str) or not re.fullmatch(r"[a-z0-9_-]+", key):
            raise ValueError(f"operation {i}: custom field name {key!r} must be lowercase "
                             f"letters, digits, - and _")
        if key in STANDARD_FOLIO_VARIABLES and value is not None:
            raise ValueError(f"operation {i}: {key!r} is a field of every title block, "
                             f"not a custom one" + (f"; set it as \"property\": {key!r}"
                                                    if key in FOLIO_PROPERTIES else ""))
        if value is not None and (isinstance(value, bool)
                                  or not isinstance(value, (str, int, float))):
            raise ValueError(f"operation {i}: custom field {key!r} must be a string, a "
                             f"number, or null to remove it, got {value!r}")


def _check_template_xml(i: int, xml) -> None:
    """set_title_block_template's "xml", as far as it can be told without
    QElectroTech, which refuses a grid or a logo it cannot read."""
    if not isinstance(xml, str):
        raise ValueError(f"operation {i} (set_title_block_template): \"xml\" must be the "
                         f"template's XML as a string, got {xml!r}")
    try:
        root = ET.fromstring(xml)
    except (ET.ParseError, ValueError) as exc:
        raise ValueError(f"operation {i}: the template is not well-formed XML: {exc}")
    if root.tag != "titleblocktemplate" or not root.get("name"):
        raise ValueError(f"operation {i}: \"xml\" must be a <titleblocktemplate> with a name")
    if root.get("name") == "default":
        raise ValueError(f"operation {i}: \"default\" is the name of QElectroTech's own "
                         f"template; give this one another")


def _build_script(operations: list, output: str) -> str:
    """Turn the operation list into a script, or raise on a bad operation.

    Every op is validated here, before QElectroTech is launched at all: a
    typo in an op name should cost nothing, not a process start and a
    JavaScript exception.
    """
    refs: set[str] = set()
    # "$name"s made by an op that creates a folio: held as the folio's uuid
    # too, since a later insert_folio or remove_folio shifts its index.
    folio_refs: set[str] = set()
    # "$name"s of an op that drew several items: its result is a box, which
    # no op takes.
    box_refs: set[str] = set()
    # Resolvers a uuid reference needs; required only when one is used, so
    # an index-only edit still runs on a build that predates them.
    uuid_methods: set[str] = set()
    folio_js = "0"
    element_js = None      # the op's element, for lookups scoped to it
    owner_js = None        # the element a terminal argument belongs to
    lines = [
        "// generated by qet-mcp; do not edit",
        "var R = {};",                       # $name -> value from an earlier op
        "var F = {};",                       # $name -> uuid of a folio an op made
        "var missing = [];",
        "var need = @NEED@;",
        "for (var i = 0; i < need.length; i++) {",
        "  if (typeof qet[need[i]] !== 'function') missing.push(need[i]);",
        "}",
        f"qet.log({_js(_MARKER)} + JSON.stringify("
        "{kind: 'capabilities', missing: missing}));",
        "var stop = false;",
        # A conductor named by uuid is turned into one of its ends, as the
        # conductor calls take it: an end whose terminal carries no other
        # conductor, so the call cannot pick the wrong one. null, with the
        # reason logged, if it is not on the folio or both ends are shared.
        "function qetMcpConductorEnd(index, folio, uuid) {",
        "  var ends = qet.conductorEnds(folio, uuid);",
        "  var why = 'no conductor ' + uuid + ' on folio ' + folio;",
        "  if (ends && ends.length === 2) {",
        "    var lines = qet.conductors(folio);",
        "    for (var k = 0; k < 2; k++) {",
        "      if (ends[k] === '?') continue;",
        "      var n = 0;",
        "      for (var j = 0; j < lines.length; j++) {",
        "        var p = lines[j].split(' : ')[0].split(' -- ');",
        "        if (p[0] === ends[k] || p[1] === ends[k]) n++;",
        "      }",
        "      if (n === 1) {",
        "        var m = ends[k].split(' terminal ');",
        "        return {element: m[0], terminal: parseInt(m[1], 10)};",
        "      }",
        "    }",
        "    why = 'conductor ' + uuid + ' shares both of its terminals with other '",
        "        + 'conductors; the conductor calls address one by a terminal carrying '",
        "        + 'only it';",
        "  }",
        f"  qet.log({_js(_MARKER)} + JSON.stringify("
        "{kind: 'op_note', index: index, note: why}));",
        "  return null;",
        "}",
        # The uuid of the one conductor on a terminal, for the call that
        # changes one wire; '', with the reason logged, for none or several.
        # The element's uuid is compared as conductorEnds() writes it: braces,
        # small letters.
        "function qetMcpWireOn(index, folio, element, terminal) {",
        "  element = '{' + String(element).replace(/[{}]/g, '').toLowerCase() + '}';",
        "  var end = element + ' terminal ' + terminal, uuids = qet.conductorUuids(folio), on = [];",
        "  for (var k = 0; k < uuids.length; k++) {",
        "    var ends = qet.conductorEnds(folio, uuids[k]);",
        "    if (ends[0] === end || ends[1] === end) on.push(uuids[k]);",
        "  }",
        "  if (on.length === 1) return on[0];",
        f"  qet.log({_js(_MARKER)} + JSON.stringify("
        "{kind: 'op_note', index: index, note: end + ' carries ' + on.length + "
        "' conductors, so it names none; give \"conductor\", its uuid'}));",
        "  return '';",
        "}",
        # A terminal named by uuid is turned into the index the calls take,
        # on its own element; -1, with the reason logged, if that element
        # has no terminal with it.
        "function qetMcpTerminal(index, key, folio, element, uuid) {",
        "  var t = qet.terminalIndex(folio, element, uuid);",
        "  if (t < 0) qet.log(" + _js(_MARKER) + " + JSON.stringify({kind: 'op_note', "
        "index: index, note: key + ': no terminal ' + uuid + ' on element ' + element + "
        "' (or two of its terminals carry it)'}));",
        "  return t;",
        "}",
        # The layout ops' helpers. qetMcpOp is the index of the op running,
        # for the notes they log.
        "var qetMcpOp = -1;",
        "function qetMcpNote(note) {",
        f"  qet.log({_js(_MARKER)} + JSON.stringify("
        "{kind: 'op_note', index: qetMcpOp, note: note}));",
        "}",
        "function qetMcpTerm(folio, element, t) {",
        "  return typeof t === 'string' ? qet.terminalIndex(folio, element, t) : t;",
        "}",
        "function qetMcpAlign(folio, els, edge, to) {",
        "  var ref = qet.elementGeometry(folio, to || els[0]);",
        "  if (ref.left === undefined) { qetMcpNote('no element ' + (to || els[0])); return false; }",
        "  var across = edge === 'left' || edge === 'center' || edge === 'right';",
        "  function at(g) {",
        "    if (edge === 'center') return (g.left + g.right) / 2;",
        "    if (edge === 'middle') return (g.top + g.bottom) / 2;",
        "    return g[edge];",
        "  }",
        "  var moved = 0;",
        "  for (var i = 0; i < els.length; i++) {",
        "    if (els[i] === to) continue;",
        "    var g = qet.elementGeometry(folio, els[i]);",
        "    if (g.left === undefined) { qetMcpNote('no element ' + els[i]); return false; }",
        "    var d = at(ref) - at(g);",
        "    if (Math.abs(d) < 1e-9) continue;",
        "    if (!qet.moveElement(folio, els[i], across ? d : 0, across ? 0 : d)) return false;",
        "    moved++;",
        "  }",
        "  return moved;",
        "}",
        "function qetMcpDistribute(folio, els, axis, pitch) {",
        "  var k = axis === 'horizontal' ? 'x' : 'y', gs = [];",
        "  for (var i = 0; i < els.length; i++) {",
        "    var g = qet.elementGeometry(folio, els[i]);",
        "    if (g.left === undefined) { qetMcpNote('no element ' + els[i]); return false; }",
        "    gs.push({e: els[i], v: g[k]});",
        "  }",
        "  gs.sort(function (a, b) { return a.v - b.v; });",
        "  var n = gs.length, first = gs[0].v;",
        "  var step = pitch > 0 ? pitch : (gs[n - 1].v - first) / (n - 1);",
        "  var moved = 0;",
        "  for (var j = 1; j < n; j++) {",
        "    var t = first + j * step;",
        # an even split of a gap that is not a whole number of grid steps
        # rounds each place to the grid, so symbols on it stay on it
        "    if (pitch <= 0 && j < n - 1) t = first + Math.round((t - first) / 10) * 10;",
        "    var d = t - gs[j].v;",
        "    if (Math.abs(d) < 1e-9) continue;",
        "    if (!qet.moveElement(folio, gs[j].e, k === 'x' ? d : 0, k === 'y' ? d : 0)) return false;",
        "    moved++;",
        "  }",
        "  return moved;",
        "}",
        "var qetMcpStep = {below: [0, 1], above: [0, -1], right: [1, 0], left: [-1, 0]};",
        "var qetMcpFacingSide = {s: 'below', n: 'above', e: 'right', w: 'left'};",
        "var qetMcpBack = {below: 'n', above: 's', right: 'w', left: 'e'};",
        "function qetMcpPlace(folio, path, term, near, nearTerm, side, gap, angle) {",
        "  var g = qet.elementGeometry(folio, near);",
        "  if (g.left === undefined) { qetMcpNote('no element ' + near); return ''; }",
        "  var to = qet.terminalPosition(folio, near, qetMcpTerm(folio, near, nearTerm));",
        "  if (to.x === undefined) { qetMcpNote('next_to_terminal ' + nearTerm + ' is not a terminal of ' + near); return ''; }",
        "  var el = qet.addElement(folio, path, g.x, g.y);",
        "  if (!el) return '';",
        # turned first, so the terminal is measured where it ends up
        "  if (angle && !qet.rotateElement(folio, el, angle)) { qet.deleteElement(folio, el); return ''; }",
        "  var mine = qet.terminalPosition(folio, el, qetMcpTerm(folio, el, term));",
        "  if (mine.x === undefined) {",
        "    qet.deleteElement(folio, el);",
        "    qetMcpNote('terminal ' + term + ' is not a terminal of ' + path);",
        "    return '';",
        "  }",
        "  side = side || qetMcpFacingSide[to.facing];",
        "  var s = qetMcpStep[side];",
        "  if (!qet.moveElement(folio, el, to.x + s[0] * gap - mine.x, to.y + s[1] * gap - mine.y)) return '';",
        "  if (mine.facing !== qetMcpBack[side])",
        "    qetMcpNote('terminal ' + term + ' of the new symbol faces ' + mine.facing + ', not '",
        "      + qetMcpBack[side] + ': the wire to it will bend. Rotate the symbol (rotate_element) '",
        "      + 'or name another terminal');",
        "  return el;",
        "}",
        "function qetMcpAlignTerminal(folio, el, term, to, toTerm) {",
        "  var a = qet.terminalPosition(folio, to, qetMcpTerm(folio, to, toTerm));",
        "  var b = qet.terminalPosition(folio, el, qetMcpTerm(folio, el, term));",
        "  if (a.x === undefined || b.x === undefined) {",
        "    qetMcpNote('terminal not found: ' + (a.x === undefined ? to + ' ' + toTerm : el + ' ' + term));",
        "    return false;",
        "  }",
        "  var along = a.facing === 'n' || a.facing === 's';",
        "  return qet.moveElement(folio, el, along ? a.x - b.x : 0, along ? 0 : a.y - b.y);",
        "}",
        # The folio's drawing area, inside its column and row headers;
        # null if there is no such folio.
        "function qetMcpArea(folio) {",
        "  function b(p) { return qet.folioBorder(folio, p); }",
        "  if (b('columns') === '') return null;",
        "  var edge = 5, head = 20;",       # Diagram::margin, the headers' size
        "  return [edge + (b('display-rows') === 'true' ? head : 0),",
        "          edge + (b('display-columns') === 'true' ? head : 0),",
        "          edge + head + b('columns') * b('column-width'),",
        "          edge + head + b('rows') * b('row-height')];",
        "}",
        # The size a text will have: put on the folio, read back, undone.
        # It goes on empty and is filled in after, as texts() garbles the
        # uuid of a text that holds a "%1".
        "function qetMcpTextSize(folio, text) {",
        "  var i = qet.addText(folio, '', 0, 0);",
        "  if (i < 0) return null;",
        "  var uuid = qet.texts(folio)[i].split(' ').pop(), r = [];",
        "  if (qet.setTextContent(folio, i, text)) {",
        "    r = qet.query(\"SELECT width, height FROM drawing_item_view WHERE uuid = '\" + uuid + \"'\");",
        "    qet.undo();",
        "  }",
        "  qet.undo();",
        "  return r.length === 1 ? r[0] : null;",
        "}",
        # Gives a plan with "fit" its places across: each column as wide as
        # its widest text, up to the next grid step so the rules are on the
        # grid with x.
        "function qetMcpFitColumns(plan, size) {",
        "  var f = plan.fit, wide = [], xs = [f.x];",
        "  for (var c = 0; c < f.columns; c++) wide.push(f.grid);",
        "  plan.texts.forEach(function (t) {",
        "    var c = t.box[0];",
        "    wide[c] = Math.max(wide[c], Math.ceil(size(t).width / f.grid) * f.grid);",
        "  });",
        "  wide.forEach(function (w) { xs.push(xs[xs.length - 1] + w); });",
        "  function place(b) { b[0] = xs[b[0]]; b[2] = xs[b[2]]; }",
        "  place(plan.box);",
        "  plan.shapes.forEach(function (p) { place(p.at); });",
        "  plan.texts.forEach(function (t) { place(t.box); });",
        "}",
        # Draws a plan (_DRAWING_PLANS), or nothing: every text is measured
        # and found to fit before the first shape is added.
        "function qetMcpDraw(folio, plan) {",
        "  var area = qetMcpArea(folio), box = plan.box, sizes = {}, at = [];",
        "  function size(t) { return sizes['t' + t.text]; }",
        "  if (!area) { qetMcpNote('no folio ' + folio); return false; }",
        "  for (var q = 0; q < plan.texts.length; q++) {",
        "    var u = plan.texts[q];",
        "    if (!size(u) && !(sizes['t' + u.text] = qetMcpTextSize(folio, u.text))) {",
        "      qetMcpNote('could not measure ' + u.name);",
        "      return false;",
        "    }",
        "  }",
        "  if (plan.fit) qetMcpFitColumns(plan, size);",
        "  if (box[0] < area[0] || box[1] < area[1] || box[2] > area[2] || box[3] > area[3]) {",
        "    qetMcpNote(plan.name + ' (' + box.join(', ') + ') is outside the drawing area ('",
        "      + area.join(', ') + '); both are left, top, right, bottom');",
        "    return false;",
        "  }",
        "  for (var i = 0; i < plan.texts.length; i++) {",
        "    var t = plan.texts[i], b = t.box, s = size(t);",
        "    if (s.width > b[2] - b[0] || s.height > b[3] - b[1]) {",
        "      qetMcpNote(t.name + ' (' + JSON.stringify(t.text) + ') needs ' + Math.ceil(s.width)",
        "        + ' x ' + Math.ceil(s.height) + ' px and has ' + (b[2] - b[0]) + ' x '",
        "        + (b[3] - b[1]) + '; nothing was drawn');",
        "      return false;",
        "    }",
        "    at.push([t.right ? b[2] - s.width : b[0],",
        "             t.middle ? (b[1] + b[3] - s.height) / 2 : b[1]]);",
        "  }",
        "  for (var j = 0; j < plan.shapes.length; j++) {",
        "    var p = plan.shapes[j], a = p.at;",
        "    var n = qet.addShape(folio, p.shape, a[0], a[1], a[2], a[3]);",
        "    if (n < 0) return false;",
        "    for (var k in p.set) if (!qet.setShapeProperty(folio, n, k, p.set[k])) return false;",
        "  }",
        "  for (var m = 0; m < plan.texts.length; m++)",
        "    if (qet.addText(folio, plan.texts[m].text, at[m][0], at[m][1]) < 0) return false;",
        "  return {left: box[0], top: box[1], right: box[2], bottom: box[3]};",
        "}",
        "if (missing.length === 0) {",
    ]

    def ref_or(value, kind: str, op_index: int, key: str) -> str:
        if kind == "elmts":
            if not isinstance(value, list) or not value or not all(isinstance(v, str) for v in value):
                raise ValueError(f"operation {op_index}: {key!r} must be a non-empty list of "
                                 f"elements (uuids or \"$id\" references), got {value!r}")
            return "[" + ", ".join(ref_or(v, "elmt", op_index, key) for v in value) + "]"
        if isinstance(value, str) and value.startswith("$"):
            indexed = re.fullmatch(r"\$([A-Za-z0-9_]+)\[(\d+)\]", value)
            if (indexed.group(1) if indexed else value[1:]) in box_refs:
                raise ValueError(
                    f"operation {op_index}: {value!r} names a frame or table, whose result "
                    f"is its box, not an item; name its shapes and texts by uuid "
                    f"(the diff of this run lists them)")
            if indexed:
                # one item of a list result, e.g. the second copy from
                # duplicate_elements
                name, n = indexed.group(1), int(indexed.group(2))
                if name not in refs:
                    raise ValueError(
                        f"operation {op_index} refers to {value!r}, which no earlier "
                        f"operation defined (set \"id\": {name!r} on the op that creates it)")
                return f"R[{_js(name)}][{n}]"
            name = value[1:]
            if name not in refs:
                raise ValueError(
                    f"operation {op_index} refers to {value!r}, which no earlier "
                    f"operation defined (set \"id\": {name!r} on the op that creates it)")
            if kind == "folio" and name in folio_refs:
                # the folio's index now, not when it was made; the stored
                # index on a build that cannot report folio uuids
                ref = _js(name)
                return f"(F[{ref}] ? qet.folioIndex(F[{ref}]) : R[{ref}])"
            return f"R[{_js(name)}]"
        if kind == "num":
            if not isinstance(value, (int, float)) or isinstance(value, bool):
                raise ValueError(f"operation {op_index}: {key!r} must be a number, "
                                 f"got {value!r}")
            return _js(value)
        if kind == "json":           # checked by the op itself
            return _js(value)
        if kind == "list":
            if not isinstance(value, list) or not all(isinstance(x, str) for x in value):
                raise ValueError(f"operation {op_index}: {key!r} must be a list of strings, "
                                 f"got {value!r}")
            return _js(value)
        if kind == "indices":
            if (not isinstance(value, list) or not value
                    or not all(isinstance(x, int) and not isinstance(x, bool) for x in value)):
                raise ValueError(f"operation {op_index}: {key!r} must be a non-empty list of "
                                 f"integer indices, got {value!r}")
            return _js(value)
        if kind == "table":
            # As for texts below: a uuid is resolved to the current index at
            # run time, since deleting an earlier table shifts every index.
            if isinstance(value, str) and _UUID_RE.fullmatch(value):
                uuid_methods.add("tableIndex")
                return f"qet.tableIndex({folio_js}, {_js(value)})"
            if not isinstance(value, int) or isinstance(value, bool):
                raise ValueError(f"operation {op_index}: {key!r} must be a table index "
                                 f"or its uuid, got {value!r}")
            return _js(value)
        if kind == "term":
            # A terminal's uuid comes from its symbol's definition, so it
            # names a terminal only on its element: the op's element, or for
            # add_conductor the end's own. Turned into the index the call
            # takes at run time; unlike the index, it is defined between two
            # terminals at the same point.
            if isinstance(value, str) and _UUID_RE.fullmatch(value):
                uuid_methods.add("terminalIndex")
                return (f"qetMcpTerminal({op_index}, {_js(key)}, {folio_js}, {owner_js}, "
                        f"{_js(value)})")
            if not isinstance(value, int) or isinstance(value, bool):
                raise ValueError(f"operation {op_index}: {key!r} must be a terminal index "
                                 f"or its uuid, got {value!r}")
            return _js(value)
        if kind == "anyterm":
            # A terminal of an element the helper resolves itself (for
            # place_element, one that does not exist yet): its index, or its
            # uuid, which the helper turns into the index.
            if isinstance(value, str) and _UUID_RE.fullmatch(value):
                return _js(value)
            if not isinstance(value, int) or isinstance(value, bool) or value < 0:
                raise ValueError(f"operation {op_index}: {key!r} must be a terminal index "
                                 f"or its uuid, got {value!r}")
            return _js(value)
        if kind == "element_text":
            # A field's uuid is unique only within its element (copies keep
            # them), so the lookup takes the op's element too.
            if isinstance(value, str) and _UUID_RE.fullmatch(value):
                uuid_methods.add("elementTextIndex")
                return f"qet.elementTextIndex({folio_js}, {element_js}, {_js(value)})"
            if not isinstance(value, int) or isinstance(value, bool):
                raise ValueError(f"operation {op_index}: {key!r} must be a text field index "
                                 f"or its uuid, got {value!r}")
            return _js(value)
        if kind in ("text", "shape", "image"):
            # A uuid names the item for good; it is turned into the index
            # the call takes at run time, by the item's own folio.
            if isinstance(value, str) and _UUID_RE.fullmatch(value):
                method = {"text": "textIndex", "shape": "shapeIndex",
                          "image": "imageIndex"}[kind]
                uuid_methods.add(method)
                return f"qet.{method}({folio_js}, {_js(value)})"
            if not isinstance(value, int) or isinstance(value, bool):
                raise ValueError(f"operation {op_index}: {key!r} must be a {kind} index, "
                                 f"its uuid, or a \"$name\" reference, got {value!r}")
            return _js(value)
        if kind == "folio":
            # A uuid names the folio for good; it is turned into the index
            # the call takes at run time, since adding or removing a folio
            # shifts every index after it.
            if isinstance(value, str) and _UUID_RE.fullmatch(value):
                uuid_methods.add("folioIndex")
                return f"qet.folioIndex({_js(value)})"
            if value == "":
                raise ValueError(f"operation {op_index}: {key!r} is empty -- a folio saved "
                                 f"without a uuid has none in the file until the project is "
                                 f"saved once; give its index instead")
            if not isinstance(value, int) or isinstance(value, bool):
                raise ValueError(f"operation {op_index}: {key!r} must be a folio index, "
                                 f"its uuid, or a \"$name\" reference, got {value!r}")
            return _js(value)
        if kind == "bool":
            if not isinstance(value, bool):
                raise ValueError(f"operation {op_index}: {key!r} must be true or false, "
                                 f"got {value!r}")
            return _js(value)
        if kind in ("points", "nodes"):
            def _num(v):
                return isinstance(v, (int, float)) and not isinstance(v, bool)
            if not isinstance(value, list) or len(value) < 2:
                raise ValueError(f"operation {op_index}: {key!r} must be a list of at "
                                 f"least 2 {'points' if kind == 'points' else 'nodes'}, "
                                 f"got {value!r}")
            for item in value:
                if not isinstance(item, dict) or not _num(item.get("x")) or not _num(item.get("y")):
                    raise ValueError(f"operation {op_index}: {key!r} entries must be "
                                     f"{{\"x\": num, \"y\": num, ...}}, got {item!r}")
                if kind == "nodes":
                    if "kind" in item and item["kind"] not in ("corner", "smooth", "symmetric"):
                        raise ValueError(f"operation {op_index}: {key!r} entry kind "
                                         f"{item['kind']!r} must be corner, smooth or symmetric")
                    for hkey in ("inHandle", "outHandle"):
                        if hkey in item and (not isinstance(item[hkey], dict)
                                             or not _num(item[hkey].get("x"))
                                             or not _num(item[hkey].get("y"))):
                            raise ValueError(f"operation {op_index}: {key!r} entry "
                                             f"{hkey!r} must be {{\"x\": num, \"y\": num}}")
            return _js(value)
        return _js("" if value is None else str(value))

    for i, op in enumerate(operations):
        if not isinstance(op, dict):
            raise ValueError(f"operation {i} is not an object: {op!r}")
        name = op.get("op")
        if name not in OPS:
            raise ValueError(f"operation {i}: unknown op {name!r}; "
                             f"expected one of {', '.join(sorted(OPS))}")
        method, spec = OPS[name]
        if name == "set_conductor" and op.get("property") not in CONDUCTOR_PROPERTIES:
            raise ValueError(f"operation {i}: unknown conductor property "
                             f"{op.get('property')!r}; expected one of "
                             f"{', '.join(CONDUCTOR_PROPERTIES)}")
        one_wire = False
        if name == "set_conductor":
            scope = op.get("scope", "potential")
            if scope not in CONDUCTOR_SCOPES:
                raise ValueError(f"operation {i}: unknown scope {scope!r}; "
                                 f"expected one of {', '.join(CONDUCTOR_SCOPES)}")
            one_wire = scope == "wire"
        formatted = name == "add_text" and any(key in op for key in TEXT_FORMAT)
        if formatted:
            op = {**TEXT_FORMAT, **op}
            if op["align"] not in TEXT_ALIGNS:
                raise ValueError(f"operation {i}: unknown align {op['align']!r}; "
                                 f"expected one of {', '.join(TEXT_ALIGNS)}")
            size = op["size"]
            if (isinstance(size, (int, float)) and not isinstance(size, bool)
                    and not 0 <= size <= 1000):
                raise ValueError(f"operation {i}: \"size\" must be from 0 (the usual size) "
                                 f"to 1000 points, got {size!r}")
            method = "addFormattedText"
            spec = spec + [("size", "num"), ("bold", "bool"), ("align", "str")]
            uuid_methods.add(method)
        custom = name == "set_folio" and "custom" in op
        if custom:
            _check_custom_fields(i, op)
            method, spec = "setFolioCustomProperties", [("folio", "folio"), ("custom", "json")]
            uuid_methods.add(method)
        if name == "set_title_block_template":
            _check_template_xml(i, op.get("xml"))
            uuid_methods.add(method)
            if "folio" not in op:    # -1 would be a folio not found, which fails
                spec = spec[:1]
        route = op.get("route", "default") if name == "add_conductor" else "default"
        if route not in ROUTE_MODES:
            raise ValueError(f"operation {i}: unknown route {route!r}; "
                             f"expected one of {', '.join(ROUTE_MODES)}")
        if name == "route_conductor":
            uuid_methods.add("routeConductor")
        if name == "route_conductors":
            wires = op.get("conductors")
            if (not isinstance(wires, list) or not wires
                    or not all(isinstance(w, str) and _UUID_RE.fullmatch(w) for w in wires)):
                raise ValueError(f"operation {i}: \"conductors\" must be a non-empty list of "
                                 f"conductor uuids (qet_conductors), got {wires!r}")
            if len(wires) > ROUTE_GROUP_MAX:
                raise ValueError(f"operation {i}: route_conductors takes at most "
                                 f"{ROUTE_GROUP_MAX} wires "
                                 f"(got {len(wires)}); route the rest in another op")
            uuid_methods.add("routeConductorsByUuid")
        if name == "set_conductor_path":
            uuid_methods.add("setConductorPathBetween")
        if route == "avoid":
            uuid_methods.add("routeConductorBetween")
        if name == "set_folio" and not custom and op.get("property") not in FOLIO_PROPERTIES:
            raise ValueError(f"operation {i}: unknown folio property "
                             f"{op.get('property')!r}; expected one of "
                             f"{', '.join(FOLIO_PROPERTIES)}")
        if name in ("add_autonum", "remove_autonum", "rename_autonum") and op.get("kind") not in AUTONUM_KINDS:
            raise ValueError(f"operation {i}: unknown kind {op.get('kind')!r}; "
                             f"expected one of {', '.join(AUTONUM_KINDS)}")
        if name == "search_and_replace":
            if op.get("kind") not in SEARCH_REPLACE_KINDS:
                raise ValueError(f"operation {i}: unknown kind {op.get('kind')!r}; "
                                 f"expected one of {', '.join(SEARCH_REPLACE_KINDS)}")
            if op.get("kind") == "conductor" and op.get("field") not in CONDUCTOR_PROPERTIES:
                raise ValueError(f"operation {i}: unknown conductor field "
                                 f"{op.get('field')!r}; expected one of "
                                 f"{', '.join(CONDUCTOR_PROPERTIES)}")
            if op.get("kind") == "element_info" and not op.get("field"):
                raise ValueError(f"operation {i}: element_info needs a non-empty "
                                 f"\"field\" (information key)")
        if (name == "set_conductor_default"
                and op.get("property") not in CONDUCTOR_DEFAULT_PROPERTIES):
            raise ValueError(f"operation {i}: unknown conductor default "
                             f"{op.get('property')!r}; expected one of "
                             f"{', '.join(CONDUCTOR_DEFAULT_PROPERTIES)}")
        if name == "set_folio_border" and op.get("property") not in FOLIO_BORDER_PROPERTIES:
            raise ValueError(f"operation {i}: unknown folio border property "
                             f"{op.get('property')!r}; expected one of "
                             f"{', '.join(FOLIO_BORDER_PROPERTIES)}")
        preset = name == "set_folio_border" and op.get("property") == "preset"
        if preset:
            if str(op.get("value", "")).lower() not in FOLIO_PRESETS:
                raise ValueError(f"operation {i}: unknown folio preset {op.get('value')!r}; "
                                 f"expected one of {', '.join(FOLIO_PRESETS)}")
            # Only a build that has it can say why it refused one.
            uuid_methods.add("folioPresets")
        if name == "add_element_text" and op.get("source") not in ELEMENT_TEXT_SOURCES:
            raise ValueError(f"operation {i}: unknown source {op.get('source')!r}; "
                             f"expected one of {', '.join(ELEMENT_TEXT_SOURCES)}")
        if name == "set_element_text" and op.get("property") not in ELEMENT_TEXT_PROPERTIES:
            raise ValueError(f"operation {i}: unknown element-text property "
                             f"{op.get('property')!r}; expected one of "
                             f"{', '.join(ELEMENT_TEXT_PROPERTIES)}")
        if name == "set_shape" and op.get("property") not in SHAPE_PROPERTIES:
            raise ValueError(f"operation {i}: unknown shape property "
                             f"{op.get('property')!r}; expected one of "
                             f"{', '.join(SHAPE_PROPERTIES)}")
        if name == "add_shape" and op.get("shape") not in SHAPES:
            raise ValueError(f"operation {i}: unknown shape {op.get('shape')!r}; "
                             f"expected one of {', '.join(SHAPES)}")
        # The conductor ops take "conductor": "{uuid}" in place of element +
        # terminal: a uuid names one conductor for good, where a terminal
        # can carry several.
        if name in OP_DEFAULTS:
            op = {**OP_DEFAULTS[name], **op}
        if name == "align_elements":
            if op.get("edge") not in ALIGN_EDGES:
                raise ValueError(f"operation {i}: unknown edge {op.get('edge')!r}; "
                                 f"expected one of {', '.join(ALIGN_EDGES)}")
            if not isinstance(op.get("elements"), list) or len(op["elements"]) < 2:
                raise ValueError(f"operation {i}: align_elements needs at least 2 elements")
        if name == "distribute_elements":
            if op.get("axis") not in DISTRIBUTE_AXES:
                raise ValueError(f"operation {i}: unknown axis {op.get('axis')!r}; "
                                 f"expected one of {', '.join(DISTRIBUTE_AXES)}")
            pitch = op.get("pitch")
            if isinstance(pitch, (int, float)) and not isinstance(pitch, bool) and pitch < 0:
                raise ValueError(f"operation {i}: pitch must be >= 0 (0: spread evenly)")
            least = 2 if isinstance(pitch, (int, float)) and pitch > 0 else 3
            if not isinstance(op.get("elements"), list) or len(op["elements"]) < least:
                raise ValueError(f"operation {i}: distribute_elements needs at least "
                                 f"{least} elements" + ("" if least == 2 else
                                 " (or 2 with a \"pitch\")"))
        if name == "place_element":
            if op.get("side") not in PLACE_SIDES:
                raise ValueError(f"operation {i}: unknown side {op.get('side')!r}; expected "
                                 f"one of {', '.join(s for s in PLACE_SIDES if s)}, or none "
                                 "for the way next_to_terminal faces")
            gap = op.get("gap")
            if isinstance(gap, (int, float)) and not isinstance(gap, bool) and gap <= 0:
                raise ValueError(f"operation {i}: gap must be > 0")
        if method and method.startswith("qetMcp"):
            uuid_methods.update(_HELPER_NEEDS[method])
        conductor_js = None
        if name in CONDUCTOR_UUID_OPS and "conductor" in op:
            if "element" in op or "terminal" in op:
                raise ValueError(f"operation {i} ({name}): give either \"conductor\" "
                                 f"(its uuid) or \"element\" + \"terminal\", not both")
            if op["conductor"] == "":
                raise ValueError(f"operation {i}: \"conductor\" is empty -- a conductor "
                                 f"from a project saved before conductors carried a uuid "
                                 f"has none in the file; name it by \"element\" + "
                                 f"\"terminal\" instead")
            if not isinstance(op["conductor"], str) or not _UUID_RE.fullmatch(op["conductor"]):
                raise ValueError(f"operation {i}: \"conductor\" must be a conductor uuid, "
                                 f"got {op['conductor']!r}")
            conductor_js = _js(op["conductor"])
            if not one_wire:
                uuid_methods.add("conductorEnds")
            op = {**op, "element": "{00000000-0000-0000-0000-000000000000}", "terminal": 0}
        args = []
        for key, kind in spec:
            if key not in op:
                raise ValueError(f"operation {i} ({name}) is missing {key!r}")
            folio_js = args[0] if args else "0"
            element_js = args[1] if len(args) > 1 else None
            owner_js = args[-1] if args else None     # a terminal's element precedes it
            if name in _DRAWING_PLANS and args:
                continue                    # the plan checks everything but the folio
            args.append(ref_or(op[key], kind, i, key))
        if name == "set_conductor_default" and isinstance(op["folio"], str):
            # -1 is the project's own defaults: a folio that is not there
            # must not mean those
            args[0] = f"(({args[0]}) + 1 || -1) - 1"
        if one_wire:
            method = "setSingleConductorPropertyByUuid"
            uuid_methods.add(method)
            wire = conductor_js
            if wire is None:
                uuid_methods.update(("conductorUuids", "conductorEnds"))
                wire = f"qetMcpWireOn({i}, {', '.join(args[:3])})"
            args[1:3] = [wire]
            conductor_js = None      # no end of it is needed
        if conductor_js is not None:
            args[1], args[2] = f"e{i}.element", f"e{i}.terminal"

        if name in _DRAWING_PLANS:
            args.append(_js(_DRAWING_PLANS[name](i, op)))

        ident = op.get("id")
        if ident is not None:
            if not isinstance(ident, str) or not ident or ident.startswith("$"):
                raise ValueError(f"operation {i}: \"id\" must be a non-empty name "
                                 f"without a leading $, got {ident!r}")
            if ident in refs:
                raise ValueError(f"operation {i}: \"id\" {ident!r} is already used")

        call = "qet.addFolio()" if method is None else f"qet.{method}({', '.join(args)})"
        if method and method.startswith("qetMcp"):
            call = f"{method}({', '.join(args)})"
        lines.append("  if (!stop) {")
        lines.append(f"  qetMcpOp = {i};")
        if conductor_js is not None:
            lines.append(f"  var e{i} = qetMcpConductorEnd({i}, {args[0]}, {conductor_js});")
            call = f"(e{i} ? {call} : false)"
        lines.append(f"  var v{i} = {call};")
        if preset:
            # Say what the preset chose, and the size of the frame and title
            # block as a PDF export measures it: plus its one-pixel line, at
            # 96 pixels an inch, in points. The export writes that on the
            # standard sheet it is within 3 pt of.
            f = args[0]
            lines.append(
                f"  if (v{i}) qet.log({_js(_MARKER)} + JSON.stringify({{kind: 'op_note', "
                f"index: {i}, note: qet.folioBorder({f}, 'columns') + ' columns of ' + "
                f"qet.folioBorder({f}, 'column-width') + ', ' + qet.folioBorder({f}, 'rows') + "
                f"' rows of ' + qet.folioBorder({f}, 'row-height') + '; frame ' + "
                f"Math.ceil(Number(qet.folioBorder({f}, 'width')) + 1) * 0.75 + ' x ' + "
                f"Math.ceil(Number(qet.folioBorder({f}, 'height')) + 1) * 0.75 + ' pt'}}));")
        if route == "avoid":
            # The wire exists either way; a route not found leaves it on the
            # default path, which is a note on the op, not a failure of it.
            lines.append(f"  if (v{i} === true) {{ var r{i} = qet.routeConductorBetween("
                         f"{', '.join(args)}); if (r{i} !== 'routed') qet.log({_js(_MARKER)} + "
                         f"JSON.stringify({{kind: 'op_note', index: {i}, note: 'no route "
                         f"around the symbols was found; the conductor keeps the default "
                         f"path'}})); }}")
        if name == "set_conductor_path":
            lines.append(f"  if (v{i} === 'kept') qet.log({_js(_MARKER)} + "
                         f"JSON.stringify({{kind: 'op_note', index: {i}, note: 'the corners do "
                         f"not make horizontal and vertical segments; the conductor keeps its "
                         f"path'}}));")
        if name == "route_conductors":
            lines.append(f"  if (v{i} === 'no-route') qet.log({_js(_MARKER)} + "
                         f"JSON.stringify({{kind: 'op_note', index: {i}, note: 'no order of the "
                         f"wires could be routed around the symbols; the wires keep their "
                         f"paths'}}));")
        if name == "route_conductor":
            lines.append(f"  if (v{i} === 'no-route') qet.log({_js(_MARKER)} + "
                         f"JSON.stringify({{kind: 'op_note', index: {i}, note: 'no route "
                         f"around the symbols was found; the conductor keeps its path'}}));")
        if ident is not None:
            lines.append(f"  R[{_js(ident)}] = v{i};")
            refs.add(ident)
            if name in _DRAWING_PLANS:
                box_refs.add(ident)
            if name in FOLIO_MAKING_OPS:
                lines.append(f"  F[{_js(ident)}] = (typeof qet.folioUuid === 'function' "
                             f"&& v{i} >= 0) ? qet.folioUuid(v{i}) : '';")
                folio_refs.add(ident)
        lines.append(
            f"  qet.log({_js(_MARKER)} + JSON.stringify("
            f"{{kind: 'op', index: {i}, op: {_js(name)}, "
            f"id: {_js(ident)}, result: v{i}}}));")
        # An op that failed usually invalidates the ones after it -- a
        # conductor to an element that was never placed is not a second,
        # independent finding, it is noise on top of the first one. The
        # three falsey returns are the three the API uses: false for a
        # refused edit, "" for an addElement that placed nothing, -1 for an
        # addFolio that added none.
        # An empty list is a failure too (duplicateElements returns [] when it
        # refuses). Duck-typed on .length, not Array.isArray: QJSEngine hands
        # an empty QStringList back as an array-like wrapper for which
        # Array.isArray is false, so that test never fired and the run went
        # on past the failed operation.
        lines.append(f"  if (v{i} === false || v{i} === '' || v{i} === -1 || "
                     f"(typeof v{i} === 'object' && v{i} !== null && "
                     f"(v{i}.length === 0 || (v{i}.length === undefined && "
                     f"Object.keys(v{i}).length === 0)))) "
                     "stop = true;")
        lines.append("  }")
    lines.append("  // ---- end of operations ----")

    # Save even after a failed op: a partial result that can be inspected
    # beats no result at all, and the diff is what says how far it got.
    lines.append(f"  var saved = qet.save({_js(output)});")
    lines.append(f"  qet.log({_js(_MARKER)} + JSON.stringify("
                 "{kind: 'save', result: saved, stopped_early: stop}));")
    lines.append("}")
    need = _js(sorted(set(_REQUIRED_METHODS) | uuid_methods))
    return "\n".join(line.replace("@NEED@", need) for line in lines) + "\n"


def _parse_script_output(text: str) -> dict:
    """Read the marker lines the generated script emits.

    They arrive on stderr, not stdout: QetScriptApi::log() is a
    QTextStream(stderr). Read both anyway rather than depending on that --
    the cost is nothing and the failure it prevents is silent (an edit that
    worked, reported as having run no operations at all, which is what the
    first version of this tool did)."""
    caps, ops, saved, stopped, notes = None, [], None, False, {}
    for line in text.splitlines():
        idx = line.find(_MARKER)
        if idx < 0:
            continue
        try:
            rec = json.loads(line[idx + len(_MARKER):])
        except json.JSONDecodeError:
            continue
        if rec.get("kind") == "capabilities":
            caps = rec.get("missing") or []
        elif rec.get("kind") == "op":
            rec.pop("kind", None)
            # Not "in (False, ...)": 0 == False in Python, and 0 is a valid
            # index/folio result. The script side already uses strict ===.
            r = rec.get("result")
            rec["succeeded"] = not (r is None or r is False or r == "" or r == [] or r == {} or
                                    (isinstance(r, int) and not isinstance(r, bool) and r == -1))
            ops.append(rec)
        elif rec.get("kind") == "op_note":
            # An op can log more than one (add_conductor, one per end):
            # keep them all rather than only the last.
            idx = rec.get("index")
            notes[idx] = (notes[idx] + "; " if idx in notes else "") + str(rec.get("note"))
        elif rec.get("kind") == "save":
            saved = bool(rec.get("result"))
            stopped = bool(rec.get("stopped_early"))
    for rec in ops:
        if rec.get("index") in notes:
            rec["note"] = notes[rec["index"]]
    return {"missing_methods": caps, "operations": ops, "saved": saved,
            "stopped_early": stopped}


def tool_query(binary: str, project: str, sql: str,
               elements_dir: str | None = None, timeout: int = 180) -> dict:
    """Run a read-only SELECT against the project's SQLite database.

    This is the surface the rest of this server has done without. Every
    other structural tool here re-derives its answer from the XML, because
    the database was unreachable from outside the application; it is
    reachable now, through the same guarded path QElectroTech's own
    "Requête SQL personnalisée" box uses, so a structural question can be
    asked of the database that already knows it.

    The three *_view names are the surface to depend on --
    element_nomenclature_view, project_summary_view, wiring_list_view.
    They exist to be queried. The underlying tables are how the cache is
    arranged today and a column may move; qet_query with sql omitted
    lists both.
    """
    proj = Path(project).expanduser()
    if not proj.is_file():
        raise ValueError(f"no such project: {proj}")

    if sql:
        # Same first-word rule projectDataBase::isReadOnlySelect() applies,
        # checked here too so an obvious write is refused without paying
        # for a process launch. QET still enforces it; this is not the
        # guard, only an early one.
        head = sql.strip().lstrip("(").split(None, 1)[0].upper() if sql.strip() else ""
        if head not in ("SELECT", "WITH"):
            raise ValueError("only read-only queries are allowed: a statement must "
                             f"begin with SELECT or WITH, not {head or '(nothing)'}")

    script = ("var out = %s ? qet.query(%s) : qet.tables();\n"
              "qet.log(%s + JSON.stringify({kind: 'query', rows: out, "
              "error: qet.queryError ? qet.queryError() : ''}));\n"
              % (json.dumps(bool(sql)), json.dumps(sql or ""), json.dumps(_MARKER)))

    result = _run_qet(binary, [str(proj)], timeout=timeout,
                      elements_dir=elements_dir, script=script, tail=400_000)
    streams = result.get("stdout", "") + "\n" + result.get("stderr", "")
    rows, error = None, ""
    for line in streams.splitlines():
        idx = line.find(_MARKER)
        if idx < 0:
            continue
        try:
            rec = json.loads(line[idx + len(_MARKER):])
        except json.JSONDecodeError:
            continue
        if rec.get("kind") == "query":
            rows, error = rec.get("rows"), rec.get("error") or ""
    for key in ("stdout", "stderr"):
        kept = [ln for ln in result.get(key, "").splitlines() if _MARKER not in ln]
        result[key] = "\n".join(kept)[-4000:]

    if rows is None:
        result["ok"] = False
        result.setdefault("hint", "the query returned nothing at all -- this build's "
                                  "scripting API may predate qet.query()")
        return result
    if error:
        result["ok"] = False
        result["error"] = error
    result["rows"] = rows
    result["row_count"] = len(rows)
    result["listing"] = not sql
    return result


# --------------------------------------------------------------------------
# qet_continuity: electrical continuity / ERC-style structural checks
# --------------------------------------------------------------------------

def tool_continuity(binary: str, project: str, folio: int | None = None,
                    elements_dir: str | None = None, timeout: int = 180) -> dict:
    """Run qet.checkContinuity() and get its findings back.

    Three checks, against the live Terminal/Conductor object graph rather
    than a heuristic read of the XML (that is qet_check's job, and the two
    are complementary, not redundant -- qet_check looks at labels and
    numbering conventions, this looks at the electrical graph itself):
    unconnected_terminal (info -- routine, not necessarily a mistake),
    potential_mismatch (error -- two conductors QElectroTech's own
    setConductorProperty() would always keep identical, found disagreeing,
    which only happens from hand-edited XML, a legacy file, or an external
    tool), and report_link_mismatch (warning -- a next_report/
    previous_report folio-jump pair whose conductors disagree on colour,
    style, num, etc.; unlike potential_mismatch this one CAN happen through
    ordinary use, since LinkElementCommand::isLinkable() never checks
    conductor properties, only type and freedom -- see
    qelectrotech/qelectrotech-source-mirror#974, which this check
    reproduces exactly: one folio-link conductor drawn in two different
    colours on either side of the link). See qet.checkContinuity()'s own
    doc comment (qetscriptapi.cpp) for what this deliberately does not
    check: pin electrical direction/power conflicts and No/Nc/Common
    contact shorts, since QElectroTech's terminal data model does not
    carry the information either would need.
    """
    proj = Path(project).expanduser()
    if not proj.is_file():
        raise ValueError(f"no such project: {proj}")
    if folio is not None:
        # qet.checkContinuity() answers an index it has no folio for with an
        # empty list, which reads exactly like a clean folio. The index counts
        # from 0 while qet_elements numbers folios from 1, so the likely
        # mistake -- passing the last folio's number -- would pass silently.
        count = len(list(_folios(_root(str(proj)))))
        if not 0 <= folio < count:
            raise ValueError(
                f"folio {folio} does not exist: the project has {count} folio(s), "
                f"indexed 0 to {count - 1} here. qet_continuity counts folios from 0; "
                "the folio qet_elements calls N is N - 1.")

    folio_arg = -1 if folio is None else folio
    script = ("var out = qet.checkContinuity(%s);\n"
              "qet.log(%s + JSON.stringify({kind: 'continuity', findings: out}));\n"
              % (json.dumps(folio_arg), json.dumps(_MARKER)))

    result = _run_qet(binary, [str(proj)], timeout=timeout,
                      elements_dir=elements_dir, script=script, tail=400_000)
    streams = result.get("stdout", "") + "\n" + result.get("stderr", "")
    findings = None
    for line in streams.splitlines():
        idx = line.find(_MARKER)
        if idx < 0:
            continue
        try:
            rec = json.loads(line[idx + len(_MARKER):])
        except json.JSONDecodeError:
            continue
        if rec.get("kind") == "continuity":
            findings = rec.get("findings")
    for key in ("stdout", "stderr"):
        kept = [ln for ln in result.get(key, "").splitlines() if _MARKER not in ln]
        result[key] = "\n".join(kept)[-4000:]

    if findings is None:
        result["ok"] = False
        result.setdefault("hint", "no findings came back at all -- this build's "
                                  "scripting API may predate qet.checkContinuity()")
        return result
    for f in findings:
        # "folio" is the 0-based index qet.checkContinuity() uses; add the
        # number qet_elements and the application show, so the two can be
        # matched without arithmetic.
        if isinstance(f, dict) and isinstance(f.get("folio"), int):
            f["folio_number"] = f["folio"] + 1
    result["findings"] = findings
    result["finding_count"] = len(findings)
    result["errors"] = sum(1 for f in findings if f.get("severity") == "error")
    result["warnings"] = sum(1 for f in findings if f.get("severity") == "warning")
    result["info"] = sum(1 for f in findings if f.get("severity") == "info")
    return result


# --------------------------------------------------------------------------
# qet_element_search: find a symbol in the collection
# --------------------------------------------------------------------------

_ELEMENT_INDEX: dict = {}


def _fold(text: str) -> str:
    """Case- and accent-insensitive form, so 'resistance' finds 'Résistance'."""
    import unicodedata
    return "".join(c for c in unicodedata.normalize("NFKD", text.lower())
                   if not unicodedata.combining(c))


# Spellings of "normally open" and "normally closed" in the collection's names
# and file names, folded to one word each: N/O, NF (French "normalement
# fermé"), the words written out.
_CONTACT_SYNONYMS = (
    (re.compile(r"\bnormal(?:ly|ement)\s+(?:closed|fermee?s?)\b"), " nc "),
    (re.compile(r"\bnormal(?:ly|ement)\s+(?:open|ouverte?s?)\b"), " no "),
    (re.compile(r"\bn\s*/\s*([ocf])\b"), r" n\1 "),
)


def _search_words(text: str) -> list:
    """The words of text as a search sees them: folded, split on anything
    that is not a letter or digit (so a path's '_' and '/' separate words),
    with every spelling of NO and NC reduced to 'no' and 'nc'."""
    t = _fold(text)
    for pattern, repl in _CONTACT_SYNONYMS:
        t = pattern.sub(repl, t)
    return ["nc" if w == "nf" else w for w in re.findall(r"[^\W_]+", t)]


def _word_matches(word: str, words: frozenset) -> bool:
    """A query of one or two letters must be a whole word, so 'nc' does
    not find 'remanence' and 'no' does not find 'normal'. Anything longer,
    or with a digit, may be part of a word: 'schutz' finds
    'Leitungsschutzschalter', '3p' finds '3pn'."""
    if word in words:
        return True
    if len(word) <= 2 and word.isalpha():
        return False
    return any(word in w for w in words)


# Folders of drawings that are not schematic symbols, or of one maker's
# parts: offered after everything else, so "emergency stop" gives the
# push button before an assembly-plan drawing of one.
_SECONDARY_FOLDER = re.compile(r"(?:^|/)\d+_(?:graphics|manufacturers_articles|miscellaneous_unsorted)/")


def _symbol_files(root: Path, follow: bool) -> list:
    """The .elmt files under root; with `follow` in linked folders too, each
    folder once, as links can go in a circle."""
    if not follow:
        return sorted(root.rglob("*.elmt"))
    found, seen = [], set()
    for folder, inside, files in os.walk(root, followlinks=True):
        real = os.path.realpath(folder)
        if real in seen:
            inside.clear()
            continue
        seen.add(real)
        found += [Path(folder, f) for f in files if f.endswith(".elmt")]
    return sorted(found)


def _collection_signature(root: Path, follow: bool = False):
    """Cheap change detector: file count and newest mtime, no parsing.
    os.scandir() rather than Path.rglob(): the same answer in about a third
    of the time, which every search pays."""
    count, newest = 0, 0.0
    stack = [str(root)]
    seen = {os.path.realpath(root)}
    while stack:
        try:
            it = os.scandir(stack.pop())
        except OSError:
            continue
        with it:
            for entry in it:
                try:
                    if entry.is_dir(follow_symlinks=False):
                        stack.append(entry.path)
                    elif follow and entry.is_dir():
                        real = os.path.realpath(entry.path)
                        if real not in seen:
                            seen.add(real)
                            stack.append(entry.path)
                    elif entry.name.endswith(".elmt"):
                        count += 1
                        newest = max(newest, entry.stat().st_mtime)
                except OSError:
                    pass
    return count, newest


def _index_cache_root(root: Path) -> str:
    """The name a collection's cache goes by: its path, or for one in the
    AppImage this server runs from, the AppImage file and the path inside.
    Each start mounts the image in another folder, so by path the index
    would be made anew, and another file left, every time."""
    image = os.environ.get("APPIMAGE", "")
    appdir = os.environ.get("APPDIR", "")
    if image and appdir:
        try:
            return f"{image}!/{root.relative_to(Path(appdir).resolve()).as_posix()}"
        except (OSError, ValueError):
            pass
    return str(root)


def _appimage_stamp() -> list:
    """Size and time of the AppImage file, [] when there is none."""
    try:
        st = os.stat(os.environ["APPIMAGE"])
    except (KeyError, OSError, ValueError):
        return []
    return [st.st_size, st.st_mtime_ns]


# Taken at the start: the file may be replaced while this server still reads
# the old one's mount.
_APPIMAGE_STAMP = _appimage_stamp()


def _index_cache_image(root: Path) -> list:
    """Which version of the AppImage a cache named after it was made from: a
    new one under the same name may hold as many symbols, dated the same."""
    return [] if _index_cache_root(root) == str(root) else _APPIMAGE_STAMP


def _index_cache_file(root: Path) -> Path:
    """Where the parsed index of one collection is kept between runs."""
    base = os.environ.get("QET_MCP_CACHE_DIR") or os.path.join(
        os.environ.get("XDG_CACHE_HOME") or os.path.join(str(Path.home()), ".cache"), "qet-mcp")
    import hashlib
    digest = hashlib.sha1(_index_cache_root(root).encode("utf-8", "surrogateescape")).hexdigest()[:16]
    return Path(base) / f"element-index-{digest}.json"


_INDEX_CACHE_FORMAT = 2


def _collection_prefix(root: Path) -> str:
    """What goes before a path relative to root to make it a collection path.

    "custom://" for the user collection and "company://" for the company
    one, as qet-assistant.json names them, and "common://" for the installed
    one, with the folder's own place in the collection when root is a folder
    inside one. Any other directory is
    taken to be a common collection: that is what qet_edit's elements_dir
    makes of it, so common:// is what places a symbol found there.
    """
    resolved = root.resolve()
    known = _user_collections()
    installed = default_elements_dir()
    if installed is not None:
        known["common"] = installed
    for scheme, folder in known.items():
        try:
            rel = resolved.relative_to(folder.resolve()).as_posix()
        except ValueError:
            continue
        return f"{scheme}://" + ("" if rel == "." else rel + "/")
    return "common://"


def _load_index_cache(root: Path, sig, prefix: str) -> list | None:
    try:
        data = json.loads(_index_cache_file(root).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    if (data.get("format") != _INDEX_CACHE_FORMAT or data.get("root") != _index_cache_root(root)
            or data.get("prefix") != prefix or tuple(data.get("sig") or ()) != tuple(sig)
            or (data.get("image") or []) != _index_cache_image(root)):
        return None
    items = data.get("items") or []
    for it in items:
        it["haystack"] = frozenset(it.get("haystack") or ())
        if data["root"] != str(root):
            it["file"] = str(root / it["path"][len(prefix):])
    return items


def _save_index_cache(root: Path, sig, prefix: str, items: list) -> None:
    """Best effort: a cache that cannot be written only costs the next
    start its 6 s; it never fails a search."""
    try:
        path = _index_cache_file(root)
        path.parent.mkdir(parents=True, exist_ok=True)
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps({
            "format": _INDEX_CACHE_FORMAT, "root": _index_cache_root(root), "prefix": prefix,
            "sig": list(sig), "image": _index_cache_image(root),
            "items": [dict(it, haystack=sorted(it["haystack"])) for it in items]}),
            encoding="utf-8")
        os.replace(tmp, path)
    except (OSError, ValueError):
        pass


def _index_collection(root: Path) -> list:
    """Parse every .elmt under root once and keep what a search needs.

    Cached for the life of the process and rebuilt when the file count or
    the newest modification time changes -- which is what makes a symbol
    written by qet_element_build findable straight away, without the caller
    knowing there is an index at all. The paths carry the scheme of the
    collection that root is in (_collection_prefix), so the index is
    rebuilt when that changes too.
    """
    key = str(root.resolve())
    # A link in a folder can lead out of the workspace. An installed
    # collection may be made of links: those are followed.
    allowed = workspace_roots()
    if _within_workspace(root.resolve(), _collection_roots()):
        allowed = []
    # an index made with other folders allowed may hold what is not allowed now
    sig = (*_collection_signature(root, not allowed), "|".join(sorted(map(str, allowed))))
    prefix = _collection_prefix(root)
    cached = _ELEMENT_INDEX.get(key)
    if cached and cached["sig"] == sig and cached["prefix"] == prefix:
        return cached["items"]
    items = _load_index_cache(root.resolve(), sig, prefix)
    if items is not None:
        _ELEMENT_INDEX[key] = {"sig": sig, "prefix": prefix, "items": items}
        return items

    items = []
    for f in _symbol_files(root, not allowed):
        if _leads_out(f, root, allowed):
            continue
        try:
            d = ET.parse(f).getroot()
        except (ET.ParseError, OSError):
            continue
        if d.tag != "definition":
            continue
        names = {n.get("lang", ""): (n.text or "").strip() for n in d.iter("name")}
        kind = ""
        for ki in d.iter("kindInformation"):
            if ki.get("name") == "type":
                kind = (ki.text or "").strip()
        ordered, ambiguous = _terminals_in_index_order(list(d.iter("terminal")))
        terminals = [t.get("name") or "" for t in ordered]
        rel = f.relative_to(root).as_posix()
        items.append({
            "path": prefix + rel,
            "file": str(f),
            "name": names.get("en") or names.get("fr") or next(iter(names.values()), ""),
            "names": names,
            "link_type": d.get("link_type", "simple"),
            "kind": kind,
            "terminals": len(terminals),
            "terminal_names": terminals,       # index order, not file order
            "terminal_order_ambiguous": ambiguous,
            "width": d.get("width"), "height": d.get("height"),
            "haystack": frozenset(_search_words(" ".join([*names.values(), rel, kind]))),
        })
    _ELEMENT_INDEX[key] = {"sig": sig, "prefix": prefix, "items": items}
    _save_index_cache(root.resolve(), sig, prefix, items)
    return items


def tool_element_search(directory: str, query: str = "", link_type: str | None = None,
                        min_terminals: int | None = None, max_terminals: int | None = None,
                        kind: str | None = None, limit: int = 25) -> dict:
    """Search an element collection by name, type and terminal count.

    Matches every word of query against all the translated names, the
    element's path and its kind, ignoring case and accents -- so a French
    or German search finds the same symbol an English one does. Results
    carry a path that qet_edit's add_element takes directly (custom:// in
    the user collection, company:// in the company one, common:// anywhere
    else, which qet_edit places when given the same directory as
    elements_dir), and the terminal names in the order add_conductor
    indexes them -- which is top to bottom then left to right, not the
    order the file lists them.
    """
    root = Path(directory).expanduser()
    if not root.is_dir():
        raise ValueError(f"no such directory: {root}")
    if link_type is not None and link_type not in LINK_TYPES:
        raise ValueError(f"unknown link_type {link_type!r}; expected one of "
                         f"{', '.join(LINK_TYPES)}")
    if limit < 1:
        raise ValueError("limit must be >= 1")

    words = _fold(query).split()
    search = _search_words(query)
    matches = []
    for it in _index_collection(root):
        if link_type and it["link_type"] != link_type:
            continue
        if kind and _fold(kind) not in _fold(it["kind"]):
            continue
        if min_terminals is not None and it["terminals"] < min_terminals:
            continue
        if max_terminals is not None and it["terminals"] > max_terminals:
            continue
        if not all(_word_matches(w, it["haystack"]) for w in search):
            continue
        matches.append(it)

    # Schematic symbols before drawings and makers' parts; then whole-name
    # hits before substring hits, then shorter names first: a search for
    # "coil" should offer "Coil" before "Remanence coil, latching".
    def rank(it):
        name = _fold(it["name"])
        secondary = 1 if _SECONDARY_FOLDER.search(it["path"]) else 0
        exact = 0 if (words and name == " ".join(words)) else 1
        starts = 0 if (words and name.startswith(words[0])) else 1
        return (secondary, exact, starts, len(it["name"]), it["path"])
    matches.sort(key=rank)

    shown = [{k: v for k, v in it.items() if k not in ("haystack", "names", "file")}
             | {"languages": sorted(it["names"])} for it in matches[:limit]]
    return {"query": query, "total_matches": len(matches), "returned": len(shown),
            "indexed": len(_ELEMENT_INDEX[str(root.resolve())]["items"]),
            "results": shown}


# Design-rule checks, each one a read-only query over the project database.
#
# Every check is a SELECT that returns the offending rows, so "no rows" is a
# pass and the same query is what a human would write by hand. The severity
# and the note say how much to trust a hit, because these are heuristics
# tuned against the 24 shipped examples, not standards:
#
# - Every text comparison is COALESCE'd. A value that was never set is NULL
#   in the database when the element was placed in this session and an empty
#   string when it was loaded from a file, and `col = ''` matches only the
#   second -- which made the first version of these checks silently pass on
#   exactly the freshly-edited projects qet_edit produces. The JavaScript
#   side renders both as "", so the difference is invisible until a check
#   fails to fire. Likewise exclude_from_bom is text, not a number.
# - An unnumbered conductor is '' in some files and '_' in others: '_' is the
#   placeholder QElectroTech assigns when no numbering is configured, so
#   testing for '' alone passed on industrial.qet's 36 placeholder conductors
#   and on every project qet_edit builds without a numbering context.
# - Slaves and terminals are excluded from the duplicate-label check on
#   purpose. A slave contact carries its master coil's label by design, and
#   terminals repeat their numbers from one strip to the next; counting
#   either would bury the real findings.
# - "simple" elements are checked for duplicates too but only as a warning:
#   industrial.qet reuses V1..V6 across folios on purpose.
#
# A label names one device per place: the same "-F1" in two distribution
# boards (+UV1-F1, +UV2-F1) is two devices, as in IEC 81346 / EPLAN. The
# place is the element's own plant/location, else its folio's -- what the
# label formulas %M/%LM show. element_nomenclature_view carries only the
# element's, so these two checks read the tables.
_LABELS_PER_PLACE_SQL = (
    "SELECT ei.label AS label, "
    "COALESCE(NULLIF(ei.plant,''), di.plant, '') AS plant, "
    "COALESCE(NULLIF(ei.location,''), di.locmach, '') AS location, COUNT(*) AS n "
    "FROM element_info ei JOIN element e ON ei.element_uuid = e.uuid "
    "JOIN diagram_info di ON di.diagram_uuid = e.diagram_uuid "
    "WHERE COALESCE(ei.label,'') <> '' AND e.type = '{type}' "
    "AND COALESCE(LOWER(TRIM(ei.exclude_from_bom)), '') NOT IN ('true', '1', 'yes', 'on') "
    "GROUP BY ei.label, 2, 3 HAVING n > 1 ORDER BY n DESC, ei.label")

CHECKS = {
    "duplicate_master_labels": {
        "severity": "error",
        "note": "Two master elements with the same label are ambiguous in every "
                "report that keys on it (BOM, cross-references, wiring list).",
        "sql": _LABELS_PER_PLACE_SQL.format(type="master"),
    },
    "duplicate_simple_labels": {
        "severity": "warning",
        "note": "Legitimate when a label is reused on purpose across folios "
                "(industrial.qet does); worth a look otherwise.",
        "sql": _LABELS_PER_PLACE_SQL.format(type="simple"),
    },
    "unlabelled_masters": {
        "severity": "warning",
        "note": "A master with no label cannot be told apart from its slaves' "
                "cross-references.",
        "sql": "SELECT folio, diagram_position, element_sub_type FROM "
               "element_nomenclature_view WHERE element_type = 'master' AND COALESCE(label,'') = '' "
               "ORDER BY folio, diagram_position",
    },
    "unnumbered_conductors": {
        "severity": "info",
        "note": "Conductors with no wire number -- empty, or QElectroTech's own "
                "'_' placeholder, which is what a conductor gets when no "
                "numbering is configured. If every conductor is unnumbered the "
                "project simply does not use wire numbering; a few among many "
                "numbered ones is the finding.",
        # wires only: a pipe or a signal line takes no wire number
        "sql": "SELECT COUNT(*) AS unnumbered, (SELECT COUNT(*) FROM wiring_list_view "
               "WHERE conductor_uuid NOT IN (SELECT conductor_uuid FROM conductor_properties "
               "WHERE name = 'medium' AND value IN ('pipe', 'signal'))) AS total "
               "FROM wiring_list_view WHERE COALESCE(wire_number,'') IN ('', '_') "
               "AND conductor_uuid NOT IN (SELECT conductor_uuid FROM conductor_properties "
               "WHERE name = 'medium' AND value IN ('pipe', 'signal')) "
               "HAVING unnumbered > 0",
    },
    "empty_folios": {
        "severity": "info",
        "note": "Folios with no element on them. Often cover pages, sometimes "
                "left behind by a deleted drawing.",
        "sql": "SELECT p.pos AS position, p.title AS title FROM diagram d "
               "JOIN project_summary_view p ON p.pos = d.pos "
               "WHERE NOT EXISTS (SELECT 1 FROM element e WHERE e.diagram_uuid = d.uuid) "
               "ORDER BY p.pos",
    },
    "crowded_terminals": {
        "severity": "info",
        "note": "Terminals with more than four wires: two double ferrules, one "
                "either side of the screw, is already a lot for a real terminal "
                "(discussion #1158). Cable, busbar and single-line symbols carry "
                "more on purpose; element_type and label tell them apart.",
        "sql": "SELECT d.pos AS folio, e.pos AS diagram_position, "
               "COALESCE(ei.label,'') AS label, e.type AS element_type, "
               "COALESCE(t.name,'') AS terminal, w.n AS wires FROM ("
               "SELECT tu, eu, COUNT(*) AS n FROM ("
               "SELECT terminal1_uuid AS tu, terminal1_element_uuid AS eu FROM conductor "
               "WHERE uuid NOT IN (SELECT conductor_uuid FROM conductor_properties "
               "WHERE name = 'medium' AND value IN ('pipe', 'signal')) "
               "UNION ALL SELECT terminal2_uuid, terminal2_element_uuid FROM conductor "
               "WHERE uuid NOT IN (SELECT conductor_uuid FROM conductor_properties "
               "WHERE name = 'medium' AND value IN ('pipe', 'signal'))"
               ") GROUP BY tu, eu HAVING n > 4) AS w "
               "JOIN element e ON e.uuid = w.eu "
               "LEFT JOIN diagram d ON d.uuid = e.diagram_uuid "
               "LEFT JOIN element_info ei ON ei.element_uuid = e.uuid "
               "LEFT JOIN terminal t ON t.uuid = w.tu AND t.element_uuid = w.eu "
               "WHERE e.type NOT IN ('next_report', 'previous_report') "
               "ORDER BY w.n DESC, folio, diagram_position",
    },
    "reports_with_several_wires": {
        "severity": "info",
        "note": "Folio report arrows with more than one wire. A report is a "
                "virtual point: one wire, continued on the other folio, says "
                "where the wire really runs (discussion #1158). A third of the "
                "shipped examples' reports have several, so this is a style, "
                "not an error.",
        "sql": "SELECT d.pos AS folio, e.pos AS diagram_position, "
               "COALESCE(ei.label,'') AS label, w.n AS wires FROM ("
               "SELECT tu, eu, COUNT(*) AS n FROM ("
               "SELECT terminal1_uuid AS tu, terminal1_element_uuid AS eu FROM conductor "
               "WHERE uuid NOT IN (SELECT conductor_uuid FROM conductor_properties "
               "WHERE name = 'medium' AND value IN ('pipe', 'signal')) "
               "UNION ALL SELECT terminal2_uuid, terminal2_element_uuid FROM conductor "
               "WHERE uuid NOT IN (SELECT conductor_uuid FROM conductor_properties "
               "WHERE name = 'medium' AND value IN ('pipe', 'signal'))"
               ") GROUP BY tu, eu HAVING n > 1) AS w "
               "JOIN element e ON e.uuid = w.eu "
               "LEFT JOIN diagram d ON d.uuid = e.diagram_uuid "
               "LEFT JOIN element_info ei ON ei.element_uuid = e.uuid "
               "WHERE e.type IN ('next_report', 'previous_report') "
               "ORDER BY w.n DESC, folio, diagram_position",
    },
    "masters_without_manufacturer_reference": {
        "severity": "info",
        "note": "Masters that will show a blank article number in the BOM.",
        "sql": "SELECT label, folio, diagram_position FROM element_nomenclature_view "
               "WHERE element_type = 'master' AND COALESCE(manufacturer_reference,'') = '' "
               "AND COALESCE(exclude_from_bom,'') IN ('', '0', 'false') "
               "ORDER BY folio, diagram_position",
    },
}


def tool_check(binary: str, project: str, checks: list | None = None,
               sample: int = 10, elements_dir: str | None = None,
               timeout: int = 180) -> dict:
    """Run design-rule checks over a project in one QElectroTech launch.

    Every check is a read-only SELECT over the project database, so this is
    qet_query with the questions already written down. It exists because the
    useful questions are always the same handful and re-deriving them per
    conversation is where the mistakes creep in -- the first draft of the
    duplicate-label check counted slave contacts, which share their coil's
    label by design and flagged nearly every relay.
    """
    proj = Path(project).expanduser()
    if not proj.is_file():
        raise ValueError(f"no such project: {proj}")
    chosen = list(CHECKS) if not checks else list(checks)
    for name in chosen:
        if name not in CHECKS:
            raise ValueError(f"unknown check {name!r}; expected one of "
                             f"{', '.join(sorted(CHECKS))}")
    if sample < 0:
        raise ValueError("sample must be >= 0")

    queries = {name: CHECKS[name]["sql"] for name in chosen}
    script = ("var Q = %s;\nfor (var k in Q) {\n"
              "  var rows = qet.query(Q[k]);\n"
              "  qet.log(%s + JSON.stringify({kind: 'check', name: k, rows: rows, "
              "error: qet.queryError()}));\n}\n" % (json.dumps(queries), json.dumps(_MARKER)))
    result = _run_qet(binary, [str(proj)], timeout=timeout,
                      elements_dir=elements_dir, script=script, tail=2_000_000)
    streams = result.get("stdout", "") + "\n" + result.get("stderr", "")

    got = {}
    for line in streams.splitlines():
        idx = line.find(_MARKER)
        if idx < 0:
            continue
        try:
            rec = json.loads(line[idx + len(_MARKER):])
        except json.JSONDecodeError:
            continue
        if rec.get("kind") == "check":
            got[rec["name"]] = rec

    findings, errors, passed = [], [], []
    for name in chosen:
        rec = got.get(name)
        if rec is None:
            errors.append({"check": name, "error": "no result came back"})
            continue
        if rec.get("error"):
            errors.append({"check": name, "error": rec["error"]})
            continue
        rows = rec.get("rows") or []
        if not rows:
            passed.append(name)
            continue
        findings.append({"check": name, "severity": CHECKS[name]["severity"],
                         "count": len(rows), "note": CHECKS[name]["note"],
                         "rows": rows[:sample]})

    order = {"error": 0, "warning": 1, "info": 2}
    findings.sort(key=lambda f: (order[f["severity"]], f["check"]))
    answer = {"ok": not errors and not any(f["severity"] == "error" for f in findings),
              "summary": {"errors": sum(f["severity"] == "error" for f in findings),
                          "warnings": sum(f["severity"] == "warning" for f in findings),
                          "info": sum(f["severity"] == "info" for f in findings),
                          "passed": len(passed), "check_failures": len(errors)},
              "findings": findings, "passed": passed, "check_failures": errors}
    # This answer is built fresh rather than layered onto the launch result,
    # so a reason the launch failed at all has to be carried across
    # explicitly. Without it every check reads "no result came back", which
    # is true and tells nobody why.
    if result.get("hint") or not got:
        answer["ok"] = False
        answer["hint"] = result.get("hint") or 'the checks could not be run: "stderr" says why'
        answer["exit_code"] = result.get("exit_code")
        if not got and result.get("stderr"):
            answer["stderr"] = result["stderr"][-4000:]
    return answer


# --------------------------------------------------------------------------
# Layout check: does the drawing read well?
# --------------------------------------------------------------------------
#
# A wire is straight only when its two terminals share an x or a y exactly.
# An assistant places a symbol by its origin, and its terminals sit at an
# offset from that origin it cannot see, so "under K1" lands a few pixels
# off and QElectroTech draws a jog. This check finds those, with the move
# that removes each one.
#
# The drawn path of a wire is not in the file: a wire on QElectroTech's
# default path is saved with no <segment> at all. So the geometry comes from
# QElectroTech, through the read calls of its scripting API, and is scored
# here. Nothing is saved.

LAYOUT_STYLES = ["auto", "iec", "nfpa"]
ROUTE_GROUP_MAX = 12        # most wires one route_conductors op takes
LAYOUT_GRID = 10.0           # Diagram::xGrid / yGrid
LAYOUT_RULES = {
    "avoidable_bend": {
        "severity": "warning",
        "note": "The two terminals face each other along one axis but are a few "
                "pixels out of line, so the wire jogs. Moving one symbol makes it "
                "straight; \"fix\" is that symbol's move from \"fixes\". "
                "\"conflict\": no move is offered, because both symbols are "
                "already lined up by other wires along this axis or moving either "
                "would put it on another symbol or across another wire.",
    },
    "extra_bends": {
        "severity": "info",
        "note": "The wire bends more often than its two terminals need. Often a "
                "segment moved by hand; route_conductor redraws it.",
    },
    "wire_through_symbol": {
        "severity": "warning",
        "note": "A wire runs through a symbol it is not connected to. A symbol "
                "drawn around one of the wire's own ends is a frame and is left "
                "out, as the router does, and so is a symbol with no terminals. "
                "Cable tags and shields are drawn across wires on purpose: ignore "
                "the finding for those.",
    },
    "overlapping_symbols": {
        "severity": "warning",
        "note": "Two symbols overlap by more than one grid step (a symbol's box "
                "is its declared size, so side-by-side symbols can share a few "
                "pixels of it). Frames, drawn around another symbol, and symbols "
                "with no terminals (tags, shields, label holders) are left out.",
    },
    "off_grid": {
        "severity": "warning",
        "note": "The symbol's origin is off the 10 px grid QElectroTech snaps "
                "symbols to, so its terminals are off the grid the other symbols "
                "are on. An axis a straight wire lines it up on is left alone. "
                "\"fix\" moves it onto the grid.",
    },
    "label_on_wire": {
        "severity": "warning",
        "note": "A symbol's label is drawn over a wire. House style: a label sits at "
                "least 20 px past the outermost connected terminal, on a side no "
                "wire arrives from. Move the label (setElementTextProperty x/y), not "
                "the symbol. Needs a QElectroTech with elementTextGeometry(); older "
                "builds skip this rule.",
    },
    "four_way_junction": {
        "severity": "warning",
        "note": "Wires leave one point in all four directions: a 4-way dot, which "
                "reads as a crossing when printed. Stagger it into two 3-way "
                "T-junctions a grid step or more apart.",
    },
    "misaligned_branch": {
        "severity": "info",
        "note": "Two symbols stacked in the same side branch (each fed by a wire with "
                "a horizontal run) are a little out of line, so the branch is not one "
                "straight column. House style: parallel branches share one vertical "
                "axis. \"dx\" is how far apart their wire docks are.",
    },
    "crossing": {
        "severity": "info",
        "note": "Two wires cross. Counted so two drafts can be compared; some "
                "crossings cannot be avoided, so they do not lower the score.",
    },
    "crossing_at_symbol": {
        "severity": "info",
        "note": "Wires that leave the same symbol cross each other, as three phases "
                "do when they are routed one at a time in the wrong order. \"fix\" "
                "is one route_conductors call: it routes them together and keeps "
                "the order with the fewest crossings. Check again afterwards: when a "
                "crossing cannot be avoided, the wires still cross. The edit writes a "
                "new file, so the original stays. A crossing does not lower the score.",
    },
    "neighbours_out_of_line": {
        "severity": "warning",
        "note": "Two of the same symbol, side by side (or one above the other), are "
                "out of line by less than one grid step, so the row (or column) "
                "looks crooked; a step or more is taken as a staggered layout. "
                "No wire has to join them for this to show. \"offset\" is how far "
                "out they are along \"axis\"; \"fix\" is the moving symbol's move "
                "from \"fixes\". \"conflict\": no move is offered, because a "
                "straight wire holds each of them on that axis, or moving either "
                "would put it off the grid, on another symbol or across a wire. "
                "\"after_fixes\": in line as drawn, but the moves in \"fixes\" "
                "(each needed for a straight wire) would put them \"offset\" "
                "apart and neither can follow; not scored.",
    },
    "text_far_from_symbol": {
        "severity": "info",
        "note": "A text of the symbol is drawn more than 40 px (four grid steps) "
                "from the symbol, so it reads as belonging to something else. "
                "Some drawings put a text such as the description in a header "
                "band on purpose, so this does not lower the score. "
                "\"gap\" is the distance from the text to the symbol's box. Move "
                "the text (setElementTextProperty x/y), not the symbol. Texts in a "
                "text group are not checked. Needs a QElectroTech with "
                "elementTextGeometry(); older builds skip this rule.",
    },
    "text_apart_from_label": {
        "severity": "info",
        "note": "A text of the symbol is on a different side of it than the "
                "symbol's label, so the two do not read as one block. House style: "
                "a symbol's texts sit together on the label's side. \"side\" and "
                "\"label_side\" are n, e, s or w. Texts in a text group are not "
                "checked.",
    },
    "margin": {
        "severity": "warning",
        "note": "Drawn within 10 px of the edge of the folio's drawing area, or "
                "outside it: over the row/column headers or into the title block. "
                "A drawing office keeps a clear margin inside the frame. \"what\" "
                "says which item: a symbol, one of its texts, a wire, a wire text, "
                "a cable text, a free text or a shape; \"edge\" which side (n, e, s, w; \"outside\" when "
                "past it). Move the item in; for a whole sheet, move everything. "
                "A free text's size is estimated from its characters and font "
                "(the scripting API reports only its corner); a rotated free "
                "text is not checked.",
    },
    "text_overlap": {
        "severity": "warning",
        "note": "A text is drawn over another text, over a symbol it does not "
                "belong to, across a wire, or across a line of a shape (a frame or "
                "a table rule) -- a location frame's label sitting on the frame's "
                "own line is the usual case. \"over\": \"symbol line\" is a text "
                "on or touching a line a symbol draws, its own symbol's too (a "
                "coil's function written into its box). Wire texts (\"conductor\") "
                "and cable texts (\"cable\", \"what\": label, type, length, "
                "reference or core) are checked as well when this QElectroTech "
                "can tell where they are drawn; touching a frame line counts for "
                "them. Symbol labels over wires are label_on_wire's. Move the "
                "text, the frame, or the cable marker; for a frame label, put it "
                "inside the frame's corner, clear of the line. A symbol drawn "
                "around other symbols (a module, a panel layout) is a frame and is "
                "left out; rotated free texts are not checked.",
    },
    "parallel_wires": {
        "severity": "warning",
        "note": "Two wires run side by side \"distance\" px apart, so they print as "
                "one thick or doubled line: wires of one potential 1 to 8 px apart "
                "(a rail drawn twice; \"same_potential\"), or of different "
                "potentials 0 to 3 px apart (0: on top of each other, which reads "
                "as one connected wire). Wires meant to share a rail should "
                "lie exactly on it (give set_conductor_path the rail's own "
                "coordinate). Different potentials packed 4 px or more apart, as "
                "harness drawings do, are left alone.",
    },
    "symbol_scale": {
        "severity": "info",
        "note": "A two-terminal symbol whose terminals are \"span\" px apart while "
                "most two-terminal symbols on the folio span \"usual\" px: 1.5 "
                "times bigger or smaller, or more, so the sheet mixes symbol libraries "
                "drawn at different scales. Use one family of symbols per sheet. "
                "Only tagged devices are compared; terminal blocks and folio "
                "reports are left out. QElectroTech's own collection mixes 40, "
                "42 and 60 px spans, so this does not lower the score.",
    },
    "missing_function": {
        "severity": "warning",
        "note": "The device has a tag but nothing on the sheet says what it does: "
                "no function, description or other text is shown beside the "
                "label (terminal markings and other texts typed into the "
                "symbol do not count, as the check cannot tell them apart). Set the \"function\" information (set_info key function) "
                "and show it under the tag. Linked contacts (slaves), terminal "
                "blocks and folio reports are left out, and so is a symbol "
                "with a text group, whose texts the check cannot see.",
    },
    "wire_number_placeholder": {
        "severity": "info",
        "note": "The wire shows QElectroTech's placeholder number \"_\". Number the "
                "wire, give it a colour code, or hide its text (set_conductor "
                "displaytext false). Freshly drawn wires all show it, so this does "
                "not lower the score.",
    },
}
LAYOUT_TEXT_GAP = 40.0       # text_far_from_symbol: four grid steps
LAYOUT_MARGIN = 10.0         # margin: clear space inside the drawing area
LAYOUT_PARALLEL = (1.0, 8.0)  # parallel_wires: a gap in this range, in px
LAYOUT_PARALLEL_RUN = 10.0   # ...along at least this much of both wires
LAYOUT_PARALLEL_OTHER = 3.0  # wires of different potentials: up to this gap
LAYOUT_SCALE_RATIO = 1.5     # symbol_scale
# A free text's box from its corner: QElectroTech's default 9 pt text, a
# document margin of ~5 px, ~5.6 px a character, 14 px a line, glyphs
# 12 px tall. Measured on exported folios (2026-12-28).
TEXT_PAD, TEXT_CHAR_W, TEXT_LINE_H, TEXT_GLYPH_H = 5.0, 5.6, 14.0, 12.0
# A free text's font size is not readable, and many are smaller than the
# default: the checks take the narrowest plausible width, so an estimate
# that runs long cannot invent a finding.
TEXT_CHAR_W_MIN = 4.5
SHAPE_PAD = 6.5             # shapes() reports the pen and handle margin too
SHAPE_LINE_PEN = 6          # thickest pen a straight line is taken for
BORDER_MARGIN, BORDER_HEADER = 5.0, 20.0   # Diagram::margin, header size
SLACK = 2.0                  # estimated boxes: overlap must exceed this
# elementTextGeometry() includes the text item's document margin; the
# glyphs start this far in (left, top, right, bottom), measured 2026-12-28.
SYMBOL_TEXT_PAD = (4.0, 5.0, 4.0, 6.0)
SYMBOL_BODY_PAD = 6.0        # a symbol's body: its terminals' box, this much wider
TEXT_LINE_REACH = 1.0        # a text this close to a drawn line touches it
TEXT_LINE_CROSS = 1.5        # a line this far inside a text runs through it

_LAYOUT_SEG = re.compile(r"^\s*\d+:\s*\(([^,]+),([^)]+)\)-\(([^,]+),([^)]+)\)")

# One launch, read-only. Per folio: every symbol's geometry and terminals,
# every wire's ends and drawn path. conductorPath() reads any wire by its
# uuid; a build without it reads a wire through one of its ends, which
# conductorSegments() refuses on a terminal carrying a second wire.
_LAYOUT_JS = r"""
var only = @FOLIO@;
var byUuid = typeof qet.conductorPath === 'function';
// Every text field of a symbol that shows something, where it is drawn.
// Texts inside a text group are not text fields of the symbol to the
// scripting API, so they are not here.
function textBoxes(f, u) {
  if (typeof qet.elementTextGeometry !== 'function') return null;
  var t = qet.elementTexts(f, u), out = [];
  for (var i = 0; i < t.length; i++) {
    if (!qet.elementTextProperty(f, u, i, 'shows')) continue;
    var g = qet.elementTextGeometry(f, u, i);
    if (!g || !(g.right > g.left)) continue;
    var src = qet.elementTextProperty(f, u, i, 'source');
    out.push({index: i, source: src, box: g,
              measured: typeof qet.elementOutline === 'function',
              info: src === 'info' ? qet.elementTextProperty(f, u, i, 'info') : ''});
  }
  return out;
}
function terminalPositions(f, u) {
  if (typeof qet.terminalPosition !== 'function') return null;
  var n = qet.elementTerminals(f, u).length, out = [];
  for (var k = 0; k < n; k++) out.push(qet.terminalPosition(f, u, k));
  return out;
}
// The folio's frame, free texts and shapes, for the margin and overlap
// rules. Each list is null on a build without the call.
function border(f) {
  if (typeof qet.folioBorder !== 'function') return null;
  var b = {}, keys = ['columns', 'column-width', 'rows', 'row-height',
                      'display-columns', 'display-rows'];
  for (var i = 0; i < keys.length; i++) b[keys[i]] = qet.folioBorder(f, keys[i]);
  return b;
}
function freeTexts(f) {
  if (typeof qet.texts !== 'function' || typeof qet.textContent !== 'function') return null;
  var t = qet.texts(f), out = [];
  for (var i = 0; i < t.length; i++) {
    var m = /at \(([-0-9.e]+), ([-0-9.e]+)\) (\{[^}]*\})$/.exec(t[i]);
    if (m) out.push({index: i, text: qet.textContent(f, i), uuid: m[3],
                     x: parseFloat(m[1]), y: parseFloat(m[2])});
  }
  return out;
}
function shapeList(f) {
  if (typeof qet.shapes !== 'function') return null;
  var t = qet.shapes(f), out = [];
  for (var i = 0; i < t.length; i++) {
    var m = /^\d+: (.*) \(([-0-9.e]+), ([-0-9.e]+)\) to \(([-0-9.e]+), ([-0-9.e]+)\) (\{[^}]*\})$/.exec(t[i]);
    if (m) out.push({index: i, name: m[1], uuid: m[6], left: parseFloat(m[2]),
                     top: parseFloat(m[3]), right: parseFloat(m[4]),
                     bottom: parseFloat(m[5])});
  }
  return out;
}
function labelBox(texts) {
  for (var i = 0; texts && i < texts.length; i++)
    if (texts[i].source === 'info' && texts[i].info === 'label') return texts[i].box;
  return null;
}
for (var f = 0; f < qet.folioCount(); f++) {
  if (only >= 0 && f !== only) continue;
  var els = qet.elementUuids(f), E = [];
  for (var i = 0; i < els.length; i++) {
    var texts = textBoxes(f, els[i]);
    E.push({uuid: els[i], name: qet.elementName(f, els[i]),
            label: qet.elementLabel(f, els[i]), g: qet.elementGeometry(f, els[i]),
            terminals: qet.elementTerminals(f, els[i]).length,
            labelbox: labelBox(texts), texts: texts,
            linktype: typeof qet.elementLinkType === 'function'
                      ? qet.elementLinkType(f, els[i]) : '',
            tpos: terminalPositions(f, els[i]),
            outline: typeof qet.elementOutline === 'function'
                     ? qet.elementOutline(f, els[i]) : null});
  }
  var cu = qet.conductorUuids(f), lines = qet.conductors(f), C = [];
  for (var j = 0; j < cu.length; j++) {
    var ends = qet.conductorEnds(f, cu[j]), path = null, segs = null;
    if (byUuid) {
      path = qet.conductorPath(f, cu[j]);
    } else if (ends.length === 2) {
      for (var k = 0; k < 2 && segs === null; k++) {
        if (ends[k] === '?') continue;
        var n = 0;
        for (var l = 0; l < lines.length; l++) {
          var p = lines[l].split(' : ')[0].split(' -- ');
          if (p[0] === ends[k] || p[1] === ends[k]) n++;
        }
        if (n !== 1) continue;
        var m = ends[k].split(' terminal ');
        segs = qet.conductorSegments(f, m[0], parseInt(m[1], 10));
      }
    }
    var num = null, shown = null;
    if (typeof qet.conductorPropertyByUuid === 'function') {
      num = qet.conductorPropertyByUuid(f, cu[j], 'num');
      shown = qet.conductorPropertyByUuid(f, cu[j], 'displaytext');
    }
    var tbox = typeof qet.conductorTextGeometry === 'function'
               ? qet.conductorTextGeometry(f, cu[j]) : null;
    C.push({uuid: cu[j], ends: ends, path: path, segs: segs, num: num, shown: shown,
            tbox: tbox});
  }
  emit({kind: 'layout', folio: f, elements: E, conductors: C, border: border(f),
        texts: freeTexts(f), shapes: shapeList(f),
        cable_texts: typeof qet.cableTextGeometry === 'function'
                     ? qet.cableTextGeometry(f) : null});
}
"""


def _layout_points(wire: dict) -> list | None:
    """The wire's drawn path as points, from either read call; None if it
    could not be read."""
    if wire.get("path"):
        try:
            return [(float(p["x"]), float(p["y"])) for p in wire["path"]]
        except (KeyError, TypeError, ValueError):
            return None
    segs = wire.get("segs")
    if not segs:
        return None
    pts = []
    for line in segs:
        mt = _LAYOUT_SEG.match(line)
        if not mt:
            return None
        x1, y1, x2, y2 = (float(v) for v in mt.groups())
        if not pts:
            pts.append((x1, y1))
        pts.append((x2, y2))
    return pts if len(pts) >= 2 else None


def _simplify(pts: list) -> list:
    """Drop zero-length steps and merge straight runs, so what is left has a
    corner at every inner point."""
    out = []
    for p in pts:
        if out and abs(p[0] - out[-1][0]) < 1e-6 and abs(p[1] - out[-1][1]) < 1e-6:
            continue
        if len(out) >= 2:
            a, b = out[-2], out[-1]
            if ((abs(a[0] - b[0]) < 1e-6 and abs(b[0] - p[0]) < 1e-6)
                    or (abs(a[1] - b[1]) < 1e-6 and abs(b[1] - p[1]) < 1e-6)):
                out[-1] = p
                continue
        out.append(p)
    return out


def _facing(dock: tuple, nxt: tuple) -> tuple | None:
    """Which way a terminal sends its wire: the unit step from the dock point
    to the next distinct point of the path, or None if that is not along an
    axis."""
    dx, dy = nxt[0] - dock[0], nxt[1] - dock[1]
    if abs(dx) < 1e-6 and abs(dy) > 1e-6:
        return (0, 1 if dy > 0 else -1)
    if abs(dy) < 1e-6 and abs(dx) > 1e-6:
        return (1 if dx > 0 else -1, 0)
    return None


def _box(g: dict) -> tuple | None:
    try:
        return (float(g["left"]), float(g["top"]), float(g["right"]), float(g["bottom"]))
    except (KeyError, TypeError, ValueError):
        return None


def _contains(outer: tuple, inner: tuple) -> bool:
    return (outer[0] <= inner[0] and outer[1] <= inner[1]
            and outer[2] >= inner[2] and outer[3] >= inner[3] and outer != inner)


def _overlap(a: tuple, b: tuple, margin: float = 1.0) -> bool:
    return (min(a[2], b[2]) - max(a[0], b[0]) > margin
            and min(a[3], b[3]) - max(a[1], b[1]) > margin)


def _segment_through(p: tuple, q: tuple, box: tuple, margin: float = 1.0) -> bool:
    """Does the axis-aligned segment p-q run through the inside of box?"""
    l, t, r, b = box[0] + margin, box[1] + margin, box[2] - margin, box[3] - margin
    if l >= r or t >= b:
        return False
    if abs(p[1] - q[1]) < 1e-6:          # horizontal
        lo, hi = sorted((p[0], q[0]))
        return t < p[1] < b and min(hi, r) - max(lo, l) > 1e-6
    if abs(p[0] - q[0]) < 1e-6:          # vertical
        lo, hi = sorted((p[1], q[1]))
        return l < p[0] < r and min(hi, b) - max(lo, t) > 1e-6
    return False


def _outline(lines) -> list | None:
    """A symbol's drawn lines (elementOutline()) as point pairs; None when
    the build cannot tell them."""
    if not isinstance(lines, list):
        return None
    out = []
    for line in lines:
        try:
            x1, y1, x2, y2 = (float(v) for v in line)
        except (TypeError, ValueError):
            continue
        out.append(((x1, y1), (x2, y2)))
    return out


def _centre(box: tuple) -> tuple:
    return ((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)


def _grown(box: tuple, by: float) -> tuple:
    return (box[0] - by, box[1] - by, box[2] + by, box[3] + by)


def _thinnest(*boxes: tuple) -> float:
    """The smallest width or height among boxes: a margin wider than half
    of it would leave a thin text ("-", "I") nothing to be touched in."""
    return min(min(b[2] - b[0], b[3] - b[1]) for b in boxes)


def _cross_reach(box: tuple, depth: float = TEXT_LINE_CROSS) -> float:
    """The reach that asks a line to run depth inside box, or through its
    middle when the box is thinner than twice that ("1", "-")."""
    return -min(depth, 0.49 * min(box[2] - box[0], box[3] - box[1]))


def _enclosed(pt: tuple, lines: list) -> bool:
    """Do lines close round pt: does a ray from it meet one of them going
    left, right, up and down?"""
    x, y = pt
    hit = set()
    for (x1, y1), (x2, y2) in lines:
        if (y1 - y) * (y2 - y) <= 0 and y1 != y2:          # crosses the row
            cx = x1 + (y - y1) * (x2 - x1) / (y2 - y1)
            hit.add("w" if cx < x else "e")
        if (x1 - x) * (x2 - x) <= 0 and x1 != x2:          # crosses the column
            cy = y1 + (x - x1) * (y2 - y1) / (x2 - x1)
            hit.add("n" if cy < y else "s")
    return len(hit) == 4


def _line_touches(p: tuple, q: tuple, box: tuple, reach: float = TEXT_LINE_REACH) -> bool:
    """Does the line p-q, at any angle, pass through box or come within
    reach of it? Clips the line to the box grown by reach (Liang-Barsky);
    a negative reach asks for the line to run that far inside."""
    l, t, r, b = box[0] - reach, box[1] - reach, box[2] + reach, box[3] + reach
    dx, dy = q[0] - p[0], q[1] - p[1]
    lo, hi = 0.0, 1.0
    for d, gap in ((-dx, p[0] - l), (dx, r - p[0]), (-dy, p[1] - t), (dy, b - p[1])):
        if abs(d) < 1e-12:
            if gap < 0:
                return False
            continue
        k = gap / d
        if d < 0:
            lo = max(lo, k)
        else:
            hi = min(hi, k)
        if lo > hi:
            return False
    return True


def _crosses(a: tuple, b: tuple, c: tuple, d: tuple) -> bool:
    """Do a horizontal and a vertical segment cross inside both?"""
    if abs(a[1] - b[1]) < 1e-6 and abs(c[0] - d[0]) < 1e-6:
        h, v = (a, b), (c, d)
    elif abs(a[0] - b[0]) < 1e-6 and abs(c[1] - d[1]) < 1e-6:
        h, v = (c, d), (a, b)
    else:
        return False
    x, y = v[0][0], h[0][1]
    hx = sorted((h[0][0], h[1][0]))
    vy = sorted((v[0][1], v[1][1]))
    return hx[0] + 1e-6 < x < hx[1] - 1e-6 and vy[0] + 1e-6 < y < vy[1] - 1e-6


def _end_element(end: str) -> str:
    return end.split(" terminal ")[0] if " terminal " in end else ""


def _grid_offset(v: float) -> float:
    """How far v must move to reach the nearest grid line."""
    return round(v / LAYOUT_GRID) * LAYOUT_GRID - v


def _layout_folio(data: dict, max_shift: float) -> dict:
    """Score one folio's dump and plan the moves that fix it. Pure: no
    QElectroTech, so every rule is testable with made-up geometry.

    Fixes are planned together, one move per symbol, because they interact:
    two jogs can ask one symbol to move two ways, and snapping a symbol to
    the grid can bend a straight wire. So straight wires are taken first and
    pin their two symbols on their axis; jogs then move a symbol not yet
    pinned, preferring a move that lands it on the grid; grid snaps come
    last and only on an axis nothing pinned.
    Applying all of "fixes" at once is therefore consistent; applying each
    finding's fix on its own, one after the other, is not.
    """
    folio = int(data.get("folio", 0))
    symbols = {}
    for el in data.get("elements") or []:
        box = _box(el.get("g") or {})
        if box is None:
            continue
        g = el["g"]
        symbols[el["uuid"]] = {"uuid": el["uuid"], "name": el.get("name", ""),
                               "label": el.get("label", ""),
                               # No terminals: a label holder or a drawing
                               # aid, put on top of other symbols on purpose.
                               "annotation": int(el.get("terminals", 1) or 0) == 0,
                               "x": float(g.get("x", 0)), "y": float(g.get("y", 0)),
                               "xy": (float(g.get("x", 0)), float(g.get("y", 0))),
                               "rotation": float(g.get("rotation", 0) or 0),
                               "box": box, "docks": [],
                               "labelbox": _box(el.get("labelbox") or {})
                               if el.get("labelbox") else None,
                               "texts": _text_boxes(el.get("texts")),
                               "texts_read": el.get("texts") is not None,
                               "linktype": el.get("linktype") or "",
                               "tpos": el.get("tpos"),
                               "outline": _outline(el.get("outline"))}
    wire_count = {}
    wires, unread = [], []
    joined = set()          # pairs of symbols with a wire between them
    for w in data.get("conductors") or []:
        ends = [_end_element(e) for e in (w.get("ends") or [])]
        if len(ends) == 2 and all(ends):
            joined.add(frozenset(ends))
        for e in ends:
            if e:
                wire_count[e] = wire_count.get(e, 0) + 1
        pts = _layout_points(w)
        if pts is None:
            unread.append(w.get("uuid", ""))
            continue
        ends = (ends + ["", ""])[:2]
        # The path runs from the first end's terminal to the second's.
        for end, dock in ((ends[0], pts[0]), (ends[1], pts[-1])):
            if end in symbols:
                symbols[end]["docks"].append(dock)
        wires.append({"uuid": w.get("uuid", ""), "ends": ends, "pts": _simplify(pts),
                      "raw_ends": list(w.get("ends") or []),
                      "num": w.get("num"), "shown": w.get("shown"),
                      "tbox": _box(w.get("tbox") or {}),
                      "tslanted": bool((w.get("tbox") or {}).get("slanted"))})

    findings = []
    dirty_wires, dirty_symbols = set(), set()
    length = {"vertical": 0.0, "horizontal": 0.0}
    move = {}               # symbol uuid -> [dx, dy], the one planned move
    locked = set()          # (symbol uuid, axis) a jog fix already decided

    def add(rule, **fields):
        findings.append({"rule": rule, "severity": LAYOUT_RULES[rule]["severity"],
                         "folio": folio + 1, **fields})

    def on_grid(v):
        return abs(_grid_offset(v)) < 1e-6

    solid = [x for x in symbols.values() if not x["annotation"]]

    # Symbols lined up on an axis by straight wires (as planned) form a
    # group; the grid snap moves a group together so it stays in line.
    parent = {}

    def find(k):
        parent.setdefault(k, k)
        while parent[k] != k:
            parent[k] = parent[parent[k]]
            k = parent[k]
        return k

    def union(a, b):
        parent[find(a)] = find(b)

    def shifted(box, d):
        return (box[0] + d[0], box[1] + d[1], box[2] + d[0], box[3] + d[1])

    def blocked(uuid, total):
        """Would moving this symbol by total (its whole planned move) put it
        on another symbol, or across a wire it is not on, where it was not
        before? A fix must not trade a jog for a collision."""
        me = symbols[uuid]
        if me["annotation"]:
            return False
        old, new = me["box"], shifted(me["box"], total)
        for o in solid:
            if o["uuid"] == uuid:
                continue
            ob = shifted(o["box"], move.get(o["uuid"], [0, 0]))
            if _contains(ob, old) or _contains(old, ob) or _contains(ob, new) or _contains(new, ob):
                continue
            if _overlap(new, ob, margin=LAYOUT_GRID) and not _overlap(old, o["box"], margin=LAYOUT_GRID):
                return True
        for w in wires:
            if uuid in w["ends"]:
                continue
            for p, q in zip(w["pts"], w["pts"][1:]):
                if _segment_through(p, q, new) and not _segment_through(p, q, old):
                    return True
        return False

    for w in wires:
        pts = w["pts"]
        for p, q in zip(pts, pts[1:]):
            length["vertical" if abs(p[0] - q[0]) < 1e-6 else "horizontal"] += (
                abs(p[0] - q[0]) + abs(p[1] - q[1]))
        w["bends"] = max(0, len(pts) - 2)

    # Every wire whose terminals face each other along one axis: straight
    # ones first, so they pin their symbols on that axis (a fix must not
    # trade one straight wire for another), then jogs, smallest first.
    in_line = []
    for w in wires:
        pts, bends = w["pts"], w["bends"]
        if len(pts) < 2:
            continue
        a, b = pts[0], pts[-1]
        fa, fb = _facing(a, pts[1]), _facing(b, pts[-2])
        if not (fa and fb):
            continue
        if fa[0] == 0 and fb[0] == 0:                  # both vertical
            axis, i = "x", 0
            facing = fa[1] == (1 if b[1] > a[1] else -1) and fb[1] == -fa[1]
        elif fa[1] == 0 and fb[1] == 0:                # both horizontal
            axis, i = "y", 1
            facing = fa[0] == (1 if b[0] > a[0] else -1) and fb[0] == -fa[0]
        else:                                          # an L at best
            if bends > 1:
                add("extra_bends", conductor=w["uuid"], bends=bends, needed=1,
                    note=LAYOUT_RULES["extra_bends"]["note"],
                    fix={"op": "route_conductor", "folio": folio, "conductor": w["uuid"]})
                dirty_wires.add(w["uuid"])
            continue
        offset = b[i] - a[i]
        straight = facing and abs(offset) < 1e-6
        jog = facing and 1e-6 <= abs(offset) <= max_shift and bends > 0
        if straight or jog:
            in_line.append((0 if straight else 1, abs(offset), w, axis, i, a, b, jog))
        need = 0 if straight else 2
        if not jog and bends > need:
            add("extra_bends", conductor=w["uuid"], bends=bends, needed=need,
                note=LAYOUT_RULES["extra_bends"]["note"],
                fix={"op": "route_conductor", "folio": folio, "conductor": w["uuid"]})
            dirty_wires.add(w["uuid"])

    for _, _, w, axis, i, a, b, jog in sorted(in_line, key=lambda t: t[:2]):
        ea, eb = w["ends"]
        # As it will be once the moves planned so far are applied.
        left = (b[i] + move.get(eb, [0, 0])[i]) - (a[i] + move.get(ea, [0, 0])[i])
        mover = None
        if abs(left) > 1e-6:
            # Prefer the end that lands on the grid, then the one with fewer
            # other wires (on a tie the second, so the first anchors a chain).
            def rank(e):
                delta = -left if e == eb else left
                origin = symbols[e]["xy"][i] + move.get(e, [0, 0])[i] + delta
                return (not on_grid(origin), wire_count.get(e, 0), e != eb)
            free = [e for e in (ea, eb) if e in symbols and (e, axis) not in locked]
            for cand in sorted(free, key=rank):
                total = list(move.get(cand, [0.0, 0.0]))
                total[i] += -left if cand == eb else left
                if blocked(cand, total):
                    continue
                mover = cand
                move[cand] = total
                break
        locked.update((e, axis) for e in (ea, eb) if e in symbols)
        if (abs(left) < 1e-6 or mover is not None) and ea in symbols and eb in symbols:
            union((ea, axis), (eb, axis))
        if jog:
            w["mover"] = mover
            w["conflict"] = abs(left) > 1e-6 and mover is None
            add("avoidable_bend", conductor=w["uuid"],
                offset=round(abs(b[i] - a[i]), 3), bends=w["bends"],
                note=LAYOUT_RULES["avoidable_bend"]["note"])
            dirty_wires.add(w["uuid"])

    # Off the grid: the symbol's origin, which is what QElectroTech's own
    # grid snaps. A symbol lined up with others by straight wires moves only
    # with its whole group, and only when they are all off by the same
    # amount -- straight wires matter more than the grid, and snapping one
    # member alone would bend them, so the next run would undo it.
    groups = {}
    for (uuid, axis) in locked:
        groups.setdefault(find((uuid, axis)), set()).add(uuid)

    def offset(u, i):
        return _grid_offset(symbols[u]["xy"][i] + move.get(u, [0, 0])[i])

    step = {u: [0.0, 0.0] for u in symbols}
    for i, axis in ((0, "x"), (1, "y")):
        for u in symbols:
            if (u, axis) not in locked:
                step[u][i] = offset(u, i)
        for root, members in groups.items():
            if root[1] != axis:
                continue
            offs = {round(offset(u, i), 6) for u in members}
            if len(offs) == 1:
                d = offs.pop()
                for u in members:
                    step[u][i] = d

    def total(u):
        m = move.get(u, [0.0, 0.0])
        return [m[0] + step[u][0], m[1] + step[u][1]]

    # A blocked member holds its whole group back on that axis.
    for u in [u for u in symbols if any(abs(v) > 1e-6 for v in step[u])]:
        if not blocked(u, total(u)):
            continue
        symbols[u]["blocked"] = True
        for i, axis in ((0, "x"), (1, "y")):
            if (u, axis) in locked and abs(step[u][i]) > 1e-6:
                for v in groups.get(find((u, axis)), {u}):
                    step[v][i] = 0.0
    snapped = []
    for u, s in symbols.items():
        if abs(step[u][0]) > 1e-6 or abs(step[u][1]) > 1e-6:
            if blocked(u, total(u)):
                s["blocked"] = True
            else:
                s["blocked"] = False
                move[u] = total(u)
            snapped.append(s)
        elif s.get("blocked"):
            snapped.append(s)

    def move_op(uuid):
        if uuid not in move or not any(abs(v) > 1e-6 for v in move[uuid]):
            return None
        dx, dy = move[uuid]
        return {"op": "move_element", "folio": folio, "element": uuid,
                "dx": round(dx, 3) + 0.0, "dy": round(dy, 3) + 0.0}

    by_wire = {w["uuid"]: w for w in wires}
    for f in findings:
        if f["rule"] == "avoidable_bend":
            w = by_wire[f["conductor"]]
            f["fix"] = move_op(w.get("mover"))
            if w.get("conflict"):
                f["conflict"] = True

    for s in snapped:
        extra = {"conflict": True} if s.get("blocked") else {}
        add("off_grid", element=s["uuid"], label=s["label"], name=s["name"],
            x=s["x"], y=s["y"], note=LAYOUT_RULES["off_grid"]["note"],
            fix=None if s.get("blocked") else move_op(s["uuid"]), **extra)
        dirty_symbols.add(s["uuid"])

    # Wires through symbols. A symbol drawn around either end's own symbol
    # is a frame (conductorrouter.cpp), not an obstacle.
    for w in wires:
        own = [symbols[e]["box"] for e in w["ends"] if e in symbols]
        for uuid, s in symbols.items():
            if (s["annotation"] or uuid in w["ends"]
                    or any(_contains(s["box"], o) for o in own)):
                continue
            pts = w["pts"]
            if any(_segment_through(p, q, s["box"]) for p, q in zip(pts, pts[1:])):
                add("wire_through_symbol", conductor=w["uuid"], element=uuid,
                    label=s["label"], name=s["name"],
                    note=LAYOUT_RULES["wire_through_symbol"]["note"],
                    fix={"op": "route_conductor", "folio": folio, "conductor": w["uuid"]})
                dirty_wires.add(w["uuid"])

    # A symbol's box is its declared size, rounded up to the grid, so two
    # symbols drawn side by side can share up to one grid step of it.
    for i, s in enumerate(solid):
        for t in solid[i + 1:]:
            if _contains(s["box"], t["box"]) or _contains(t["box"], s["box"]):
                continue
            if _overlap(s["box"], t["box"], margin=LAYOUT_GRID):
                add("overlapping_symbols", elements=[s["uuid"], t["uuid"]],
                    labels=[s["label"], t["label"]], names=[s["name"], t["name"]],
                    note=LAYOUT_RULES["overlapping_symbols"]["note"])
                dirty_symbols.update((s["uuid"], t["uuid"]))

    crossings = 0
    # Wires that cross and have a symbol in common, joined into groups.
    group_of = {}

    def group_root(k):
        while group_of.setdefault(k, k) != k:
            group_of[k] = group_of[group_of[k]]
            k = group_of[k]
        return k

    group_ends = {}
    for i, w in enumerate(wires):
        sw = list(zip(w["pts"], w["pts"][1:]))
        for v in wires[i + 1:]:
            n = sum(1 for a, b in sw for c, d in zip(v["pts"], v["pts"][1:])
                    if _crosses(a, b, c, d))
            if n:
                crossings += n
                add("crossing", conductors=[w["uuid"], v["uuid"]], count=n,
                    note=LAYOUT_RULES["crossing"]["note"])
                shared = (set(w["ends"]) & set(v["ends"])) - {""}
                if shared and w["uuid"] and v["uuid"]:
                    group_of[group_root(w["uuid"])] = group_root(v["uuid"])
                    group_ends.setdefault(w["uuid"], set()).update(shared)
                    group_ends.setdefault(v["uuid"], set()).update(shared)

    groups = {}
    for u in group_ends:
        groups.setdefault(group_root(u), []).append(u)
    for members in groups.values():
        # route_conductors takes at most ROUTE_GROUP_MAX wires; a larger
        # tangle is reported with no fix rather than a partial one.
        members.sort()
        ends = sorted(set().union(*(group_ends[u] for u in members)))
        fix = ({"op": "route_conductors", "folio": folio, "conductors": members}
               if len(members) <= ROUTE_GROUP_MAX else None)
        add("crossing_at_symbol", conductors=members, elements=ends,
            note=LAYOUT_RULES["crossing_at_symbol"]["note"],
            **({"fix": fix} if fix else {}))

    _house_style_rules(symbols, wires, add, dirty_symbols)
    # Pairs another rule already speaks for: joined by a wire of their own
    # (avoidable_bend), or stacked in a side branch (misaligned_branch).
    reported = (joined | {frozenset(f["elements"]) for f in findings
                          if f["rule"] == "misaligned_branch"})
    _neighbour_rules(solid, folio, add, dirty_symbols, reported, move, locked, blocked,
                     wire_count)
    _text_rules(symbols, add)
    items, dirty_items = _sheet_rules(data, symbols, wires, add, dirty_symbols,
                                      dirty_wires)

    # The neighbour pass can add to a planned move or undo one, so each
    # finding's fix is read again from the final plan: a finding's fix is
    # always its symbol's move from "fixes".
    for f in findings:
        fix = f.get("fix")
        if fix and fix.get("op") == "move_element":
            f["fix"] = move_op(fix["element"])
            if f["fix"] is None:
                f["conflict"] = True

    return {"folio": folio, "symbols": len(symbols), "wires": len(wires),
            "unread": unread, "findings": findings, "dirty_wires": dirty_wires,
            "dirty_symbols": dirty_symbols, "length": length, "crossings": crossings,
            "items": items, "dirty_items": dirty_items,
            "straight": sum(1 for w in wires if w.get("bends") == 0),
            "fixes": [op for op in map(move_op, move) if op]}


def _house_style_rules(symbols: dict, wires: list, add, dirty_symbols: set) -> None:
    """The house-style rules: labels over wires, 4-way junctions, side
    branches out of line. Pure geometry, like the rest of the scorer."""
    def seg_hits_box(a, b, box, inset=1.0):
        l, t, r, btm = box[0] + inset, box[1] + inset, box[2] - inset, box[3] - inset
        if l >= r or t >= btm:
            return False
        (x1, y1), (x2, y2) = a, b
        if abs(y1 - y2) < 1e-6:     # horizontal
            return t <= y1 <= btm and min(x1, x2) <= r and max(x1, x2) >= l
        if abs(x1 - x2) < 1e-6:     # vertical
            return l <= x1 <= r and min(y1, y2) <= btm and max(y1, y2) >= t
        return False

    for s in symbols.values():
        lb = s.get("labelbox")
        if not lb:
            continue
        hit = [w["uuid"] for w in wires
               if any(seg_hits_box(a, b, lb) for a, b in zip(w["pts"], w["pts"][1:]))]
        if hit:
            add("label_on_wire", element=s["uuid"], label=s["label"], name=s["name"],
                conductors=hit, note=LAYOUT_RULES["label_on_wire"]["note"])
            dirty_symbols.add(s["uuid"])

    def key(p):
        return (round(p[0]), round(p[1]))

    def direction(a, b):
        dx, dy = b[0] - a[0], b[1] - a[1]
        if abs(dx) < 1e-6 and abs(dy) < 1e-6:
            return None
        if abs(dx) >= abs(dy):
            return "e" if dx > 0 else "w"
        return "s" if dy > 0 else "n"

    ways, owners = {}, {}
    for w in wires:
        pts = w["pts"]
        for i, p in enumerate(pts):
            for q in ((pts[i - 1],) if i else ()) + ((pts[i + 1],) if i + 1 < len(pts) else ()):
                d = direction(p, q)
                if d:
                    ways.setdefault(key(p), set()).add(d)
                    owners.setdefault(key(p), set()).add(w["uuid"])
    for pt, d in sorted(ways.items()):
        if len(d) == 4 and len(owners[pt]) >= 2:
            add("four_way_junction", at=list(pt), conductors=sorted(owners[pt]),
                note=LAYOUT_RULES["four_way_junction"]["note"])

    # A side branch symbol is fed only by wires that jog sideways; one
    # joined to a neighbour by a straight vertical wire is in a column.
    side, column = set(), set()
    for w in wires:
        xs = {round(p[0], 3) for p in w["pts"]}
        ends = [e for e in w["ends"] if e]
        if len(xs) == 1:
            column.update(ends)
        elif any(abs(a[1] - b[1]) < 1e-6 and abs(a[0] - b[0]) > 1e-6
                 for a, b in zip(w["pts"], w["pts"][1:])):
            side.update(ends)
    side -= column
    cand = [s for s in symbols.values() if s["uuid"] in side and s["docks"]
            and not s["annotation"]]
    # Two symbols joined by a wire of their own are avoidable_bend's case.
    joined = {frozenset(w["ends"]) for w in wires if all(w["ends"])}
    for i, s in enumerate(cand):
        for t in cand[i + 1:]:
            sb, tb = s["box"], t["box"]
            if sb[1] < tb[3] and tb[1] < sb[3]:
                continue        # side by side, not stacked
            if frozenset((s["uuid"], t["uuid"])) in joined:
                continue
            dx = min(abs(p[0] - q[0]) for p in s["docks"] for q in t["docks"])
            if 0.5 < dx <= 80:
                add("misaligned_branch", elements=[s["uuid"], t["uuid"]],
                    labels=[s["label"], t["label"]], names=[s["name"], t["name"]],
                    dx=round(dx, 1), note=LAYOUT_RULES["misaligned_branch"]["note"])


def _drawing_area(border) -> tuple | None:
    """The folio's drawing area in scene coordinates: inside the row and
    column headers, above the title block. None without the border."""
    try:
        cols, colw = float(border["columns"]), float(border["column-width"])
        rows, rowh = float(border["rows"]), float(border["row-height"])
    except (KeyError, TypeError, ValueError):
        return None
    # As BorderTitleBlock::insideBorderRect(): a hidden header's room goes
    # to the drawing area.
    rows_shown = border.get("display-rows") == "true"
    cols_shown = border.get("display-columns") == "true"
    left = BORDER_MARGIN + (BORDER_HEADER if rows_shown else 0.0)
    top = BORDER_MARGIN + (BORDER_HEADER if cols_shown else 0.0)
    width = cols * colw + (0.0 if rows_shown else BORDER_HEADER)
    height = rows * rowh + (0.0 if cols_shown else BORDER_HEADER)
    return (left, top, left + width, top + height)


def _free_text_lines(t: dict, size: float = 9.0) -> list:
    """A free text's lines as estimated glyph boxes, unrotated, for a font of
    `size` points, at the narrowest plausible width (TEXT_CHAR_W_MIN at 9 pt)."""
    try:
        x, y = float(t["x"]), float(t["y"])
    except (KeyError, TypeError, ValueError):
        return []
    k = size / 9.0
    out = []
    for i, line in enumerate(str(t.get("text", "")).split("\n")):
        line = line.rstrip()
        if not line.strip():
            continue
        lead = len(line) - len(line.lstrip())
        top = y + TEXT_PAD + i * TEXT_LINE_H * k
        out.append((x + TEXT_PAD + lead * TEXT_CHAR_W_MIN * k, top,
                    x + TEXT_PAD + len(line) * TEXT_CHAR_W_MIN * k, top + TEXT_GLYPH_H * k))
    return out


def _sheet_facts(project: str, binary: str | None = None) -> dict:
    """What the scripting API does not report, from the saved file, per folio
    (counted from 0): the free texts drawn unrotated, by position, with their
    font size (not those wrapped to a set width); the symbols that keep texts
    in a text group; the shapes rotated other than by quarter turns, or
    skewed. {} when the file cannot be read."""
    try:
        root = ET.parse(_as_qet(project, binary)).getroot()
    except (ET.ParseError, OSError, ValueError):
        return {}
    diagrams = [d for d in root if d.tag == "diagram"]
    try:
        diagrams.sort(key=lambda d: int(d.get("order")))
    except (TypeError, ValueError):
        pass                        # no order: as written
    facts = {}
    for index, d in enumerate(diagrams):
        texts = {}
        for t in d.iter("input"):
            try:
                if float(t.get("rotation") or 0) % 360 or float(t.get("text_width") or -1) > 0:
                    continue
                key = (round(float(t.get("x")), 1), round(float(t.get("y")), 1))
            except (TypeError, ValueError):
                continue
            try:
                size = float((t.get("font") or "").split(",")[1])
            except (IndexError, ValueError):
                size = 9.0
            texts[key] = size if size > 0 else 9.0
        grouped = {e.get("uuid") for e in d.iter("element")
                   if e.find("texts_groups") is not None and len(e.find("texts_groups"))}
        turned, kinds = set(), {}
        for sh in d.iter("shape"):
            if sh.get("uuid") and sh.get("type"):
                kinds[sh.get("uuid")] = sh.get("type")
            tr = sh.find("transform")
            if tr is None:
                continue
            try:
                if (float(tr.get("rotation") or 0) % 90 or float(tr.get("skewX") or 0)
                        or float(tr.get("skewY") or 0)):
                    turned.add(sh.get("uuid"))
            except ValueError:
                turned.add(sh.get("uuid"))
        facts[index] = {"texts": texts, "grouped": sorted(u for u in grouped if u),
                        "turned": sorted(u for u in turned if u), "types": kinds}
    return facts


def _shape_parts(sh: dict, turned: bool = False, kind: str | None = None) -> tuple:
    """A shape's drawn box (the reported one less SHAPE_PAD, which assumes a
    1 px pen) and the axis-aligned lines it draws: a rectangle's four edges,
    a straight line (on its centre line, whatever the pen). Other shapes, and
    a shape `turned` (rotated other than by quarter turns, or skewed), whose
    reported box is not its outline, give their box only. `kind` is the
    shape's type as saved (Line, Rectangle...); shapes() gives only a name in
    the user's language, which is used, in English, when the type is not
    known."""
    try:
        L, T, R, B = (float(sh[k]) for k in ("left", "top", "right", "bottom"))
    except (KeyError, TypeError, ValueError):
        return None, []
    if R < L or B < T:
        return None, []
    cx, cy = (L + R) / 2, (T + B) / 2
    l, r = (L + SHAPE_PAD, R - SHAPE_PAD) if R - L >= 2 * SHAPE_PAD else (cx, cx)
    t, b = (T + SHAPE_PAD, B - SHAPE_PAD) if B - T >= 2 * SHAPE_PAD else (cy, cy)
    if kind:
        is_rect, is_line = kind.lower() == "rectangle", kind.lower() == "line"
    else:
        name = str(sh.get("name", "")).lower()
        is_rect, is_line = "rect" in name, "line" in name and "poly" not in name
    if turned:
        return (l, t, r, b), []
    if is_rect:
        return (l, t, r, b), [((l, t), (r, t)), ((r, t), (r, b)), ((l, b), (r, b)),
                              ((l, t), (l, b))]
    if is_line:
        # A straight line's box is its pen wide across: a few pixels at most.
        if r - l <= SHAPE_LINE_PEN:
            return (cx, t, cx, b), [((cx, t), (cx, b))]
        if b - t <= SHAPE_LINE_PEN:
            return (l, cy, r, cy), [((l, cy), (r, cy))]
    return (l, t, r, b), []


def _symbol_body(s: dict) -> tuple | None:
    """Where a symbol is drawn, as near as the dump tells: the box around its
    terminals, SYMBOL_BODY_PAD wider, inside its declared box. The declared
    box is often much bigger than the drawing (room for texts), so a text in
    it is not on the symbol. None without terminal positions."""
    tp = [p for p in (s.get("tpos") or []) if isinstance(p, dict)]
    try:
        xs = [float(p["x"]) for p in tp]
        ys = [float(p["y"]) for p in tp]
    except (KeyError, TypeError, ValueError):
        return None
    if not xs:
        return None
    b = s["box"]
    box = (max(b[0], min(xs) - SYMBOL_BODY_PAD), max(b[1], min(ys) - SYMBOL_BODY_PAD),
           min(b[2], max(xs) + SYMBOL_BODY_PAD), min(b[3], max(ys) + SYMBOL_BODY_PAD))
    return box if box[2] > box[0] and box[3] > box[1] else None


def _past_margin(box: tuple, area: tuple, margin: float) -> str:
    """Which edge of the drawing area box comes within margin of, or
    "outside" when it is past one; "" when clear."""
    l, t, r, b = area
    if box[0] < l or box[1] < t or box[2] > r or box[3] > b:
        return "outside"
    for edge, gap in (("w", box[0] - l), ("n", box[1] - t), ("e", r - box[2]),
                      ("s", b - box[3])):
        if gap < margin:
            return edge
    return ""


def _glyphs(box: tuple) -> tuple | None:
    """A symbol text's glyphs: the ink elementTextGeometry measured, or on
    an older build its box less the text item's margin, SYMBOL_TEXT_PAD
    (right for an unturned text at the usual size only)."""
    if getattr(box, "ink", None):
        return box.ink
    if getattr(box, "measured", False):          # measured, and draws nothing
        return None
    pl, pt, pr, pb = SYMBOL_TEXT_PAD
    g = (box[0] + pl, box[1] + pt, box[2] - pr, box[3] - pb)
    return g if g[2] > g[0] and g[3] > g[1] else None


def _potentials(wires: list) -> dict:
    """Wire uuid -> a potential id: wires sharing a terminal are joined.
    Read from the dump's ends ("{element} terminal N"), so a potential
    continued through a terminal block counts as two, as it is drawn."""
    parent = {}

    def root(k):
        while parent.setdefault(k, k) != k:
            parent[k] = parent[parent[k]]
            k = parent[k]
        return k
    for w in wires:
        for end in w.get("raw_ends") or []:
            if end and end != "?":
                parent[root(("w", w["uuid"]))] = root(("t", end))
    return {w["uuid"]: root(("w", w["uuid"])) for w in wires}


def _segments(wire: dict) -> list:
    return list(zip(wire["pts"], wire["pts"][1:]))


def _parallel_gap(a: tuple, b: tuple, c: tuple, d: tuple) -> float | None:
    """The gap between two parallel axis-aligned segments that run side by
    side for at least LAYOUT_PARALLEL_RUN, or None."""
    for axis in (0, 1):             # 0: horizontal (same y), 1: vertical
        o = 1 - axis
        if abs(a[o] - b[o]) < 1e-6 and abs(c[o] - d[o]) < 1e-6:
            lo = max(min(a[axis], b[axis]), min(c[axis], d[axis]))
            hi = min(max(a[axis], b[axis]), max(c[axis], d[axis]))
            if hi - lo >= LAYOUT_PARALLEL_RUN:
                return abs(a[o] - c[o])
    return None


def _sheet_rules(data: dict, symbols: dict, wires: list, add, dirty_symbols: set,
                 dirty_wires: set) -> tuple:
    """margin, text_overlap, parallel_wires, symbol_scale, missing_function and
    wire_number_placeholder: what a drawing office would send back that the
    wire and symbol rules do not see. Returns (free items, dirty free items):
    free texts and shapes, which the score counts once a folio has any."""
    ftexts = data.get("texts") or []
    shapes = data.get("shapes") or []
    dirty_items = set()
    # Free texts whose rotation is known to be 0 (matched in the saved file
    # by position) are checked; a rotated one, or any when the file was not
    # read, is left out rather than guessed.
    unrotated = data.get("free_texts_unrotated")
    ftext_lines = {}
    for t in ftexts:
        try:
            key = (round(float(t["x"]), 1), round(float(t["y"]), 1))
        except (KeyError, TypeError, ValueError):
            continue
        if unrotated is None or key not in unrotated:
            continue
        ftext_lines[t.get("uuid") or f"text{t.get('index')}"] = (
            t, _free_text_lines(t, unrotated[key]))
    turned = set(data.get("turned_shapes") or ())
    kinds = data.get("shape_types") or {}
    shape_parts = {sh.get("uuid") or f"shape{sh.get('index')}":
                   _shape_parts(sh, sh.get("uuid") in turned, kinds.get(sh.get("uuid")))
                   for sh in shapes}

    # margin
    area = _drawing_area(data.get("border"))
    if area:
        def check(box, what, **ids):
            edge = _past_margin(box, area, LAYOUT_MARGIN)
            if edge:
                add("margin", what=what, edge=edge,
                    note=LAYOUT_RULES["margin"]["note"], **ids)
            return bool(edge)
        for s in symbols.values():
            # a symbol, then its texts: one finding per symbol is enough.
            # The drawn body, not the declared box, which is often much
            # bigger than the drawing; a symbol with no terminals (a label
            # holder) has no body to tell, so only its texts are checked.
            body = _symbol_body(s)
            if body is None and not s.get("texts") and s.get("box"):
                # a pictogram: only its declared box can tell, and only
                # when it is past the edge, not when it is near it
                if _past_margin(s["box"], area, 0.0):
                    add("margin", what="symbol", edge="outside", element=s["uuid"],
                        label=s["label"], note=LAYOUT_RULES["margin"]["note"])
                    dirty_symbols.add(s["uuid"])
                continue
            if (body is not None and check(body, "symbol", element=s["uuid"],
                                           label=s["label"])) or any(
                    check(_glyphs(box), "symbol text", element=s["uuid"],
                          label=s["label"], text=i)
                    for i, _, _, box in s.get("texts") or [] if _glyphs(box)):
                dirty_symbols.add(s["uuid"])
        for w in wires:
            xs = [p[0] for p in w["pts"]]
            ys = [p[1] for p in w["pts"]]
            if xs and check((min(xs), min(ys), max(xs), max(ys)), "wire",
                            conductor=w["uuid"]):
                dirty_wires.add(w["uuid"])
            elif w.get("tbox") and check(w["tbox"], "wire text", conductor=w["uuid"]):
                dirty_wires.add(w["uuid"])
        # a cable's texts: reported; a cable is no item of the score
        for ct in data.get("cable_texts") or []:
            box = _box(ct if isinstance(ct, dict) else {})
            if box:
                check(box, "cable text", cable=str(ct.get("cable", "")),
                      text_what=str(ct.get("what", "")))
        for key, (t, lines) in ftext_lines.items():
            if lines:
                box = (min(b[0] for b in lines), min(b[1] for b in lines),
                       max(b[2] for b in lines), max(b[3] for b in lines))
                if check(box, "free text", text=t.get("index"),
                         content=str(t.get("text", ""))[:60]):
                    dirty_items.add(key)
        for key, (box, _) in shape_parts.items():
            if box and check(box, "shape", shape=key):
                dirty_items.add(key)

    # text_overlap. Boxes of symbol texts are exact (elementTextGeometry)
    # but include the text item's margin; free text boxes are estimates.
    boxes = []              # (owner kind, owner, id, glyph box, is_label)
    measured = set()        # (kind, owner, id) whose box the build measured
    for s in symbols.values():
        for i, src, info, box in s.get("texts") or []:
            # a text at a slant: its box holds empty corners, so it is left
            # out, as turned free texts are
            if _glyphs(box) and not getattr(box, "slanted", False):
                boxes.append(("symbol", s["uuid"], i, _glyphs(box),
                              src == "info" and info == "label"))
                if getattr(box, "ink", None):
                    measured.add(("symbol", s["uuid"], i))
    for key, (t, lines) in ftext_lines.items():
        for box in lines:
            boxes.append(("text", key, t.get("index"), box, False))
    # What wires and cable markers write, where the build says (None on an
    # older one): a wire's number or colour, a cable's designation, type,
    # length and the colour beside each core.
    for w in wires:
        if w.get("tbox") and not w.get("tslanted"):
            boxes.append(("wire", w["uuid"], 0, w["tbox"], False))
            measured.add(("wire", w["uuid"], 0))
    for n, ct in enumerate(data.get("cable_texts") or []):
        box = _box(ct if isinstance(ct, dict) else {})
        if box:
            boxes.append(("cable", str(ct.get("cable", "")), n, box, False,
                          str(ct.get("what", ""))))
            measured.add(("cable", str(ct.get("cable", "")), n))
    reported = set()

    def overlap(a, b, other, **fields):
        """a over b (another text) or over `other` (a symbol, wire or shape)."""
        pair = frozenset(((a[1], a[2]), (b[1], b[2]) if b else other))
        if pair in reported:
            return
        reported.add(pair)
        add("text_overlap", note=LAYOUT_RULES["text_overlap"]["note"], **fields)
        for x in (a, b):
            if x is None:
                continue
            if x[0] == "symbol":
                dirty_symbols.add(x[1])
            elif x[0] == "wire":
                dirty_wires.add(x[1])
            elif x[0] == "text":
                dirty_items.add(x[1])
        # A cable's text is no symbol, wire or item of the score: what it
        # lies on is what the sheet loses
        if a[0] == "cable" and b is None:
            if fields.get("element"):
                dirty_symbols.add(fields["element"])
            elif fields.get("shape"):
                dirty_items.add(fields["shape"])
    def ident(x):
        if x[0] == "symbol":
            return {"element": x[1], "text": x[2]}
        if x[0] == "wire":
            return {"conductor": x[1]}
        if x[0] == "cable":
            return {"cable": x[1], "what": x[5]}
        return {"free_text": x[2]}
    # A symbol drawn around others (a module, a device frame) is a frame:
    # texts inside it are not on it, as wire_through_symbol leaves frames out.
    bodies = {u: _symbol_body(s) for u, s in symbols.items() if not s["annotation"]}
    enclosures = {u for u, b in bodies.items() if b and any(
        o != u and ob and _contains(b, ob) for o, ob in bodies.items())}
    potential = _potentials(wires)
    texts_of = {w["uuid"]: str(w.get("num") or "") for w in wires}
    # the box round each symbol's lines: a text clear of it touches none
    outline_box = {u: (min(v for p, q in s["outline"] for v in (p[0], q[0])),
                       min(v for p, q in s["outline"] for v in (p[1], q[1])),
                       max(v for p, q in s["outline"] for v in (p[0], q[0])),
                       max(v for p, q in s["outline"] for v in (p[1], q[1])))
                   for u, s in symbols.items() if s.get("outline")}
    ends_of = {w["uuid"]: [e for e in w.get("raw_ends") or [] if e and e != "?"]
               for w in wires}
    for i, a in enumerate(boxes):
        # A measured box may only touch a drawn line; an estimated one (a
        # free text, a symbol text on an older build) must be crossed by
        # more than its error
        reach = TEXT_LINE_REACH if a[:3] in measured else _cross_reach(a[3], SLACK)
        for b in boxes[i + 1:]:
            if (a[1], a[2]) == (b[1], b[2]) or not _overlap(
                    a[3], b[3], min(SLACK, 0.49 * _thinnest(a[3], b[3]))):
                continue
            # Two wires of one potential on a shared stretch print the same
            # number in the same place: one number on paper
            if (a[0] == b[0] == "wire" and potential.get(a[1]) == potential.get(b[1])
                    and texts_of.get(a[1]) == texts_of.get(b[1])
                    and all(abs(u - v) <= SLACK for u, v in zip(a[3], b[3]))):
                continue
            overlap(a, b, None, over="text", text_a=ident(a), text_b=ident(b))
        for s in symbols.values():
            # A symbol drawn around others (a module, a panel layout) is a
            # frame: texts sit inside it and over its guide lines on purpose
            if s["annotation"] or s["uuid"] in enclosures:
                continue
            own = a[0] == "symbol" and a[1] == s["uuid"]
            body = bodies.get(s["uuid"])
            # A wire's or a cable's text stands next to the terminal its
            # wire docks on, inside that body box: only the drawn lines
            # tell whether it is on the symbol, when the build can say and
            # the symbol has lines (not a picture alone)
            beside = a[0] in ("wire", "cable") and bool(s.get("outline"))
            if (not own and not beside and body
                    and _overlap(a[3], body, min(1.0, 0.49 * _thinnest(a[3])))):
                overlap(a, None, s["uuid"], over="symbol", text_a=ident(a),
                        element=s["uuid"], label=s["label"])
            # On or touching a line the symbol draws, its own included:
            # what its body misses (a coil's box, a field device's outline).
            # A text written inside its own drawing (a terminal's number in
            # its box, a word in a table cell) may touch the lines round it;
            # one a line runs through, or touching from outside, may not
            elif s.get("outline") and _overlap(_grown(a[3], TEXT_LINE_REACH),
                                               outline_box[s["uuid"]], -1e-9) and (
                    any(_line_touches(p, q, a[3], _cross_reach(a[3]) if own else reach)
                        for p, q in s["outline"])
                    or (own and not _enclosed(_centre(a[3]), s["outline"])
                        and any(_line_touches(p, q, a[3], reach) for p, q in s["outline"]))):
                overlap(a, None, s["uuid"], over="symbol line", text_a=ident(a),
                        element=s["uuid"], label=s["label"])
        # labels over wires: label_on_wire's. A wire's text stands beside
        # its own wire, and may meet the wires sharing a terminal with it;
        # any other wire through it strikes it out. A cable's texts sit across the
        # wires it carries and are not checked against wires.
        if not a[4] and a[0] != "cable":
            mine = set(ends_of.get(a[1], ())) if a[0] == "wire" else set()
            for w in wires:
                # Its own wire, and the wires sharing a terminal with it,
                # may graze the number beside them; one through its middle
                # (a number dragged onto the line) strikes it out all the same
                near = a[0] == "wire" and (w["uuid"] == a[1]
                                          or mine & set(ends_of.get(w["uuid"], ())))
                margin = (0.25 * _thinnest(a[3]) if near
                          else min(1.0, 0.49 * _thinnest(a[3])))
                if any(_segment_through(p, q, a[3], margin) for p, q in _segments(w)):
                    overlap(a, None, w["uuid"], over="wire", text_a=ident(a),
                            conductor=w["uuid"])
                    break
        # A wire's or a cable's text placed by QElectroTech touching a frame
        # line is as bad as one across it; a free text inside a table cell
        # sits that close on purpose
        thin = min(1.0, 0.49 * _thinnest(a[3]))
        on_line = (_line_touches if a[0] in ("wire", "cable")
                   else lambda p, q, box: _segment_through(p, q, box, thin))
        for key, (_, lines) in shape_parts.items():
            if any(on_line(p, q, a[3]) for p, q in lines):
                overlap(a, None, key, over="shape line", text_a=ident(a), shape=key)

    # parallel_wires: two wires of one potential a few pixels apart are a
    # rail drawn twice; wires of different potentials are often packed
    # 5 px apart on purpose (harness drawings), so only a gap that prints
    # as one line counts for them, on top of each other (gap 0) included.
    lo, hi = LAYOUT_PARALLEL
    for i, w in enumerate(wires):
        for v in wires[i + 1:]:
            same = potential.get(w["uuid"]) == potential.get(v["uuid"])
            low, top = (lo, hi) if same else (0.0, LAYOUT_PARALLEL_OTHER)
            gaps = [g for a, b in _segments(w) for c, d in _segments(v)
                    for g in [_parallel_gap(a, b, c, d)] if g is not None and low <= g <= top]
            if gaps:
                add("parallel_wires", conductors=[w["uuid"], v["uuid"]],
                    distance=round(min(gaps), 1), same_potential=same,
                    note=LAYOUT_RULES["parallel_wires"]["note"])
                dirty_wires.update((w["uuid"], v["uuid"]))

    # symbol_scale: two terminals facing opposite ways, span between them
    opposite = ({"n", "s"}, {"e", "w"})
    spans = {}
    for s in symbols.values():
        tp = s.get("tpos")
        if (not tp or len(tp) != 2 or not str(s["label"]).strip()
                or s["linktype"] in ("terminal", "next_report", "previous_report")
                or any(not isinstance(p, dict) for p in tp)):
            continue
        if {tp[0].get("facing"), tp[1].get("facing")} not in opposite:
            continue
        try:
            spans[s["uuid"]] = math.hypot(float(tp[0]["x"]) - float(tp[1]["x"]),
                                          float(tp[0]["y"]) - float(tp[1]["y"]))
        except (KeyError, TypeError, ValueError):
            continue
    if len(spans) >= 3:
        usual = statistics.median(spans.values())
        for u, span in spans.items():
            if usual > 0 and span > 0 and max(span / usual, usual / span) >= LAYOUT_SCALE_RATIO - 1e-9:
                add("symbol_scale", element=u, label=symbols[u]["label"],
                    name=symbols[u]["name"], span=round(span, 1), usual=round(usual, 1),
                    note=LAYOUT_RULES["symbol_scale"]["note"])

    # missing_function. Texts in a text group are invisible to the scripting
    # API, so a symbol that has one is not judged.
    grouped = set(data.get("grouped_elements") or ())
    for s in symbols.values():
        if (s["annotation"] or not str(s["label"]).strip() or not s.get("texts_read")
                or s["uuid"] in grouped
                or s["linktype"] in ("slave", "terminal", "next_report", "previous_report")):
            continue
        # Static texts on a symbol are its terminal markings; only an
        # information text other than the tag, or a composite one, says
        # what the device does, and only when it draws something (a field
        # for an empty "function" is a box of padding).
        texts = s.get("texts") or []
        if not any(((src == "info" and info != "label") or src.startswith("composite"))
                   and _glyphs(box) is not None for _, src, info, box in texts):
            add("missing_function", element=s["uuid"], label=s["label"], name=s["name"],
                note=LAYOUT_RULES["missing_function"]["note"])
            dirty_symbols.add(s["uuid"])

    # wire_number_placeholder (info: does not lower the score)
    for w in wires:
        if w.get("num") == "_" and w.get("shown") == "true":
            add("wire_number_placeholder", conductor=w["uuid"],
                note=LAYOUT_RULES["wire_number_placeholder"]["note"])

    return len(ftext_lines) + len(shape_parts), dirty_items


class _TextBox(tuple):
    """A symbol text's box (left, top, right, bottom) as the item covers
    it, carrying in .ink what the build measured as drawn, if it did;
    .measured says the build measures ink at all."""
    ink = None
    measured = False
    slanted = False


def _text_boxes(texts) -> list:
    """The dump's text fields as (index, source, info, box), skipping any
    whose box cannot be read."""
    out = []
    for t in texts or []:
        g = (t.get("box") or {}) if isinstance(t, dict) else {}
        box = _box(g)
        if box is not None:
            box = _TextBox(box)
            box.ink = _box(g.get("ink") or {}) if isinstance(g, dict) else None
            box.measured = bool(t.get("measured"))
            box.slanted = bool(g.get("slanted")) if isinstance(g, dict) else False
            out.append((t.get("index"), t.get("source", ""), t.get("info", ""), box))
    return out


def _box_gap(a: tuple, b: tuple) -> float:
    """The shortest distance between two boxes; 0 if they touch or overlap."""
    dx = max(a[0] - b[2], b[0] - a[2], 0.0)
    dy = max(a[1] - b[3], b[1] - a[3], 0.0)
    return math.hypot(dx, dy)


def _sides_of(box: tuple, of: tuple) -> frozenset:
    """Which sides of box `of` the centre of `box` is past: n, e, s, w; two
    of them near a corner, none if the centre is inside `of`."""
    cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
    past = {"w": of[0] - cx, "e": cx - of[2], "n": of[1] - cy, "s": cy - of[3]}
    return frozenset(k for k, v in past.items() if v > 1e-6)


def _neighbour_rules(solid: list, folio: int, add, dirty_symbols: set, reported: set,
                     move: dict, locked: set, blocked, wire_count: dict) -> None:
    """neighbours_out_of_line: two of the same symbol, turned the same way,
    next door to each other along one axis and out of line on the other by
    less than one grid step, as drawn. A step or more is a layout choice (a
    staggered row). Measured on the middle of their boxes, which is what
    shows. Only next-door pairs: a third of the same symbol between them is
    the one to compare with.

    When the moves already planned line them up, the finding points at
    that move. Otherwise the move that does joins the plan: made by the
    symbol not held on that axis by a straight wire, preferring the one off
    the grid, then the one with fewer wires, and never off the grid, onto
    another symbol or across a wire.

    A pair in line as drawn that the planned moves would split (one snaps
    to the grid, the other is held) gets no finding when the plan can be
    mended; when it cannot (both held by straight wires), the finding says
    "after_fixes", so applying "fixes" never makes a crooked row unsaid."""
    def size(s):
        b = s["box"]
        return b[2] - b[0], b[3] - b[1]

    def mid(s, planned=False):
        b = s["box"]
        d = move.get(s["uuid"], [0.0, 0.0]) if planned else (0.0, 0.0)
        return ((b[0] + b[2]) / 2 + d[0], (b[1] + b[3]) / 2 + d[1])

    def move_op(s):
        dx, dy = move[s["uuid"]]
        return {"op": "move_element", "folio": folio, "element": s["uuid"],
                "dx": round(dx, 3) + 0.0, "dy": round(dy, 3) + 0.0}

    for n, s in enumerate(solid):
        for t in solid[n + 1:]:
            turn = (s["rotation"] - t["rotation"]) % 360
            if (s["name"] != t["name"] or min(turn, 360 - turn) > 1e-6
                    or frozenset((s["uuid"], t["uuid"])) in reported):
                continue
            (w, h), (tw, th) = size(s), size(t)
            if abs(w - tw) > 0.5 or abs(h - th) > 0.5:
                continue
            sb, tb = s["box"], t["box"]
            reach = max(w, h)
            # Boxes may share up to one grid step, as overlapping_symbols
            # allows: a 30 px terminal placed 20 px from the next one does.
            gap_x = max(sb[0], tb[0]) - min(sb[2], tb[2])
            gap_y = max(sb[1], tb[1]) - min(sb[3], tb[3])
            if -LAYOUT_GRID <= gap_x <= reach and abs(mid(t)[1] - mid(s)[1]) < LAYOUT_GRID:
                axis, i, half = "y", 1, h / 2
            elif -LAYOUT_GRID <= gap_y <= reach and abs(mid(t)[0] - mid(s)[0]) < LAYOUT_GRID:
                axis, i, half = "x", 0, w / 2
            else:
                continue
            offset = abs(mid(t)[i] - mid(s)[i])
            split = abs(mid(t, True)[i] - mid(s, True)[i]) >= 0.5
            if offset <= 0.5 and not split:
                continue
            lo, hi = sorted((mid(s)[1 - i], mid(t)[1 - i]))
            if any(u is not s and u is not t and u["name"] == s["name"]
                   and lo < mid(u)[1 - i] < hi and abs(mid(u)[i] - mid(s)[i]) <= half
                   for u in solid):
                continue
            fields, mover = {"axis": axis, "offset": round(offset, 1)}, None
            if not split:
                # Lined up by a move already planned (a grid snap, a jog).
                mover = next((u for u in (t, s)
                              if abs(move.get(u["uuid"], [0.0, 0.0])[i]) > 1e-6), None)
            else:
                for cand, anchor in sorted(((s, t), (t, s)), key=lambda p: (
                        abs(_grid_offset(p[0]["xy"][i] + move.get(p[0]["uuid"], [0, 0])[i]))
                        < 1e-6, wire_count.get(p[0]["uuid"], 0), p[0] is s)):
                    if (cand["uuid"], axis) in locked:
                        continue
                    before = list(move.get(cand["uuid"], [0.0, 0.0]))
                    total = list(before)
                    total[i] += mid(anchor, True)[i] - mid(cand, True)[i]
                    # Never off the grid for this, which trades one finding
                    # for another -- except back to where it is drawn,
                    # undoing a planned snap that would split the pair.
                    if (abs(_grid_offset(cand["xy"][i] + before[i])) < 1e-6
                            and abs(_grid_offset(cand["xy"][i] + total[i])) >= 1e-6
                            and abs(total[i]) > 1e-6):
                        continue
                    if blocked(cand["uuid"], total):
                        continue
                    mover = cand
                    move[cand["uuid"]] = total
                    # Both now hold this line: a later pair must not undo it.
                    locked.update(((cand["uuid"], axis), (anchor["uuid"], axis)))
                    break
            if offset <= 0.5:
                if mover is not None:
                    continue    # in line as drawn, and the plan is mended
                # In line as drawn; only the plan splits them, so not scored.
                fields.update(offset=round(abs(mid(t, True)[i] - mid(s, True)[i]), 1),
                              after_fixes=True)
            if mover is None:
                fields["conflict"] = True
            add("neighbours_out_of_line", elements=[s["uuid"], t["uuid"]],
                labels=[s["label"], t["label"]], name=s["name"], **fields,
                note=LAYOUT_RULES["neighbours_out_of_line"]["note"],
                fix=move_op(mover) if mover else None)
            if not fields.get("after_fixes"):
                dirty_symbols.add((mover or t)["uuid"])


def _text_rules(symbols: dict, add) -> None:
    """text_far_from_symbol and text_apart_from_label, from where each of a
    symbol's text fields is drawn. Neither lowers the score. Symbols with
    no terminals (label holders, frames) are left out: their texts are
    placed freely on purpose."""
    for s in symbols.values():
        if s["annotation"]:
            continue
        texts = s.get("texts") or []
        # A label that is itself far off says nothing about where the
        # other texts belong.
        label_sides = next((_sides_of(box, s["box"]) for _, src, info, box in texts
                            if src == "info" and info == "label"
                            and _box_gap(box, s["box"]) <= LAYOUT_TEXT_GAP), None)
        for index, src, info, box in texts:
            what = {"element": s["uuid"], "label": s["label"], "name": s["name"],
                    "text": index, "source": src}
            if info:
                what["info"] = info
            gap = _box_gap(box, s["box"])
            if gap > LAYOUT_TEXT_GAP:
                add("text_far_from_symbol", gap=round(gap, 1),
                    note=LAYOUT_RULES["text_far_from_symbol"]["note"], **what)
                continue
            sides = _sides_of(box, s["box"])
            # Near a corner a text is past two sides; sharing either is
            # enough to be in one block with the label.
            if label_sides and sides and not sides & label_sides:
                add("text_apart_from_label", side="".join(sorted(sides)),
                    label_side="".join(sorted(label_sides)),
                    note=LAYOUT_RULES["text_apart_from_label"]["note"], **what)


def _layout_answer(folios: list, style: str, limit: int) -> dict:
    """Combine per-folio results into the tool's answer."""
    symbols = sum(f["symbols"] for f in folios)
    wires = sum(f["wires"] for f in folios)
    vertical = sum(f["length"]["vertical"] for f in folios)
    horizontal = sum(f["length"]["horizontal"] for f in folios)
    total = vertical + horizontal
    if style == "auto":
        style = "nfpa" if horizontal > vertical else "iec"
    findings = [x for f in folios for x in f["findings"]]
    order = {"error": 0, "warning": 1, "info": 2}
    findings.sort(key=lambda x: (order[x["severity"]], x["folio"], x["rule"]))
    count = {r: sum(1 for x in findings if x["rule"] == r) for r in LAYOUT_RULES}
    clean_wires = wires - sum(len(f["dirty_wires"]) for f in folios)
    clean_symbols = symbols - sum(len(f["dirty_symbols"]) for f in folios)
    items = sum(f.get("items", 0) for f in folios)
    clean_items = items - sum(len(f.get("dirty_items", ())) for f in folios)
    wire_part = clean_wires / wires if wires else 1.0
    symbol_part = clean_symbols / symbols if symbols else 1.0
    # Free texts and shapes (notes, frames, tables) count once a folio has
    # any, so a sheet with none scores as it always did.
    if items:
        score = 100.0 * (0.5 * wire_part + 0.3 * symbol_part + 0.2 * clean_items / items)
    else:
        score = 100.0 * (0.6 * wire_part + 0.4 * symbol_part)
    unread = [u for f in folios for u in f["unread"]]
    answer = {
        "ok": True,
        "style": style,
        "score": round(score),
        "summary": {
            "score_exact": round(score, 3),
            "warnings": sum(1 for x in findings
                            if LAYOUT_RULES.get(x["rule"], {}).get("severity") == "warning"),
            # rows in line as drawn that the moves in "fixes" would split
            "rows_split_by_fixes": sum(1 for x in findings if x.get("after_fixes")),
            "folios": len(folios), "symbols": symbols, "wires": wires,
            "unread_wires": len(unread),
            "straight_wires": sum(f["straight"] for f in folios),
            "avoidable_bends": count["avoidable_bend"],
            "extra_bends": count["extra_bends"],
            "wires_through_symbols": count["wire_through_symbol"],
            "overlaps": count["overlapping_symbols"],
            "off_grid": count["off_grid"],
            "crossings": sum(f["crossings"] for f in folios),
            "crossings_at_symbols": count["crossing_at_symbol"],
            "labels_on_wires": count["label_on_wire"],
            "four_way_junctions": count["four_way_junction"],
            "misaligned_branches": count["misaligned_branch"],
            "neighbours_out_of_line": count["neighbours_out_of_line"],
            "texts_far_from_symbols": count["text_far_from_symbol"],
            "texts_apart_from_labels": count["text_apart_from_label"],
            "free_items": items,
            "margin": count["margin"],
            "text_overlaps": count["text_overlap"],
            "parallel_wires": count["parallel_wires"],
            "symbol_scale": count["symbol_scale"],
            "missing_functions": count["missing_function"],
            "wire_number_placeholders": count["wire_number_placeholder"],
            "flow": {"vertical": round(vertical / total, 3) if total else 0.0,
                     "horizontal": round(horizontal / total, 3) if total else 0.0},
        },
        "findings": findings[:limit],
        # One move per symbol, all findings' moves combined: apply them
        # together in one qet_edit call.
        "fixes": [op for f in folios for op in f["fixes"]],
    }
    if len(findings) > limit:
        answer["truncated"] = len(findings) - limit
    # Every row only the planned moves split, shown or past the limit: the
    # fix verification needs them all (tool_layout_check takes it out).
    answer["_split_rows"] = [(x["folio"], list(x.get("elements") or ()))
                             for x in findings if x.get("after_fixes")]
    if unread:
        answer["unread_wires"] = unread[:limit]
        answer["note"] = (f"{len(unread)} wire(s) could not be read: both of their "
                          "terminals carry other wires too, and this QElectroTech build "
                          "has no conductorPath() to read them by uuid. They are left "
                          "out of the score.")
    return answer


def tool_layout_check(binary: str, project: str, folio: int | None = None,
                      style: str = "auto", max_shift: float = 40, limit: int = 50,
                      elements_dir: str | None = None, timeout: int = 180,
                      verify_fixes: bool = True, verify_limit: int = 8,
                      verify_seconds: float = 60) -> dict:
    """Score how well a project's drawing reads: straight wires, symbols in
    line and on the grid, nothing overlapping, a clear margin, readable
    texts. Read-only: fixes are tried on temporary copies (verify_fixes)."""
    if not isinstance(verify_fixes, bool):
        raise ValueError("verify_fixes must be true or false")
    if (isinstance(verify_limit, bool) or not isinstance(verify_limit, int)
            or verify_limit < 0):
        raise ValueError("verify_limit must be an integer >= 0")
    if (isinstance(verify_seconds, bool) or not isinstance(verify_seconds, (int, float))
            or verify_seconds < 0):
        raise ValueError("verify_seconds must be a number >= 0")
    answer = _layout_check(binary, project, folio, style, max_shift, limit,
                           elements_dir, timeout)
    if verify_fixes and answer.get("ok"):
        _verify_fixes(answer, binary, project, folio, style, max_shift,
                      elements_dir, timeout, verify_limit, verify_seconds)
    answer.pop("_split_rows", None)
    return answer


def _verify_fixes(answer: dict, binary: str, project: str, folio, style, max_shift,
                  elements_dir, timeout: int, verify_limit: int,
                  verify_seconds: float = 60) -> None:
    """Try the answer's fixes on temporary copies and keep only those that do
    not make the drawing worse: "fixes" (the planned moves) as one edit and,
    when that is worse, a folio at a time, so that only the folios whose
    moves make it worse lose them (a finding's move is one of these and is
    judged with them); each other finding's own "fix" (a route_conductor(s))
    on its own. A file with shapes saved without a
    uuid is judged against a re-saved copy, as the tries are. Worse is a lower score before rounding,
    or the same score with more warnings or crossings. A fix
    that lowers the score is taken out and its finding says by how much; a
    fix past verify_limit, past verify_seconds, or one whose try could not
    run (the edit failed), is kept and marked "fix_unverified". Each try is
    two launches of QElectroTech, so a large project takes longer a try.

    Applying every suggested fix of an earlier version without checking
    lowered a real drawing's score twice (84 -> 83, 98 -> 96, 2026-12-28)."""
    def faults(a: dict) -> tuple:
        """What a fix must not make worse: the score before rounding, then
        warnings and crossings, which a large project's score can hide."""
        summary = a.get("summary") or {}
        warn = summary.get("warnings", 0) or 0
        return (-float(summary.get("score_exact", a.get("score", 0))), warn,
                summary.get("crossings", 0) or 0)

    proj = Path(project).expanduser()
    with tempfile.TemporaryDirectory(prefix="qet-layout-") as tmp:
        _verify_fixes_in(answer, binary, proj, folio, style, max_shift, elements_dir,
                         timeout, verify_limit, verify_seconds, faults, Path(tmp))


def _shapes_without_uuid(project: Path, binary: str) -> bool:
    """Whether the saved file has a shape with no uuid. QElectroTech gives
    one on the next save, so the facts read from a re-saved copy (shape
    types, turned shapes) differ from those of the file as it is."""
    try:
        root = ET.parse(_as_qet(str(project), binary)).getroot()
    except (ET.ParseError, OSError, ValueError):
        return False
    return any(not sh.get("uuid") for sh in root.iter("shape"))


def _resave(binary: str, project: Path, output: Path, elements_dir, timeout: int) -> bool:
    """Open and save the project unchanged, as every try's copy is."""
    _run_qet(binary, [str(project)], timeout=timeout, elements_dir=elements_dir,
             script=_build_script([], str(output)), tail=200_000)
    return output.is_file()


def _verify_fixes_in(answer, binary, proj, folio, style, max_shift, elements_dir,
                     timeout, verify_limit, verify_seconds, faults, tmp: Path) -> None:
    deadline = time.monotonic() + verify_seconds
    base = answer["score"]
    base_faults = faults(answer)
    judged = answer
    if not answer.get("fixes") and not any(
            (f.get("fix") or {}).get("op") not in (None, "move_element")
            for f in answer.get("findings") or []):
        return                      # nothing to try
    # A file with shapes saved without a uuid is read differently once
    # re-saved (as every try is): judge the tries against a re-saved copy.
    if _shapes_without_uuid(proj, binary):
        copy = tmp / "resaved.qet"
        try:
            again = (_layout_check(binary, str(copy), folio, style, max_shift, 0,
                                   elements_dir, timeout)
                     if _resave(binary, proj, copy, elements_dir, timeout) else None)
        except (ValueError, OSError, ET.ParseError):
            again = None
        if again and again.get("ok"):
            judged = again
            base_faults = faults(again)
    # A row in line as drawn that only the planned moves split
    # ("after_fixes") is in the warnings already. Every re-check plans the
    # same moves and counts it again, except after the moves are applied,
    # when it is a real crooked row: so it is taken out of the count only
    # for judging the moves.
    def split_of(a: dict) -> int:
        n = (a.get("summary") or {}).get("rows_split_by_fixes")
        if n is None:
            n = sum(1 for f in a.get("findings") or [] if f.get("after_fixes"))
        return n
    split = split_of(answer)
    moves_base = (base_faults[0], base_faults[1] - split_of(judged), base_faults[2])
    n = [0]

    def score_after(ops: list):
        n[0] += 1
        out = tmp / f"try{n[0]}.qet"
        try:
            edit = tool_edit(binary, str(proj), ops, str(out),
                             elements_dir=elements_dir, timeout=timeout)
            if not edit.get("ok") or not out.is_file():
                return None
            again = _layout_check(binary, str(out), folio, style, max_shift, 0,
                                  elements_dir, timeout)
        except (ValueError, OSError, ET.ParseError):
            return None         # e.g. a copy left half-saved by a timeout
        return again if again.get("ok") else None

    def worse(again: dict, b: tuple = base_faults) -> bool:
        a = faults(again)
        return a[0] > b[0] + 1e-6 or (abs(a[0] - b[0]) <= 1e-6
                                      and (a[1] > b[1] or a[2] > b[2]))

    def key(mv: dict) -> str:
        return json.dumps(mv, sort_keys=True)

    def move_faults(again: dict) -> tuple:
        """A try's faults, for planned moves: its re-check plans moves of its
        own, and the rows that plan alone would split are not crooked yet."""
        a = faults(again)
        return (a[0], a[1] - split_of(again), a[2])

    def worse_moves(again: dict, b: tuple = moves_base) -> bool:
        a = move_faults(again)
        return worse({"summary": {"score_exact": -a[0], "warnings": a[1],
                                  "crossings": a[2]}}, b)

    report = {"score_before": base, "tried": 0, "dropped": 0}
    # Each finding's own fix first, up to verify_limit: sorting the planned
    # moves out folio by folio can take every second left.
    tried = {}
    for f in answer["findings"]:
        fix = f.get("fix")
        if not fix or fix.get("op") == "move_element":
            continue
        k = key(fix)
        if k not in tried:
            if len(tried) >= verify_limit or time.monotonic() > deadline:
                f["fix_unverified"] = True
                report["unverified"] = report.get("unverified", 0) + 1
                continue
            tried[k] = score_after([fix])
            report["tried"] += 1
        again = tried[k]
        after = again["score"] if again else None
        if after is None:           # the try did not run: say so, keep it
            f["fix_unverified"] = True
            report["unverified"] = report.get("unverified", 0) + 1
        elif worse(again):
            f.pop("fix")
            f["fix_dropped"] = {"score_after": after}
            report["dropped"] += 1
        else:
            f["fix_score_after"] = after
    if answer.get("fixes"):
        moves = answer["fixes"]
        again = score_after(moves)
        after = again["score"] if again else None
        report["tried"] += 1
        report["fixes_score_after"] = after
        if after is None:
            report["unverified"] = report.get("unverified", 0) + 1
            for f in answer["findings"]:
                if (f.get("fix") or {}).get("op") == "move_element":
                    f["fix_unverified"] = True
        elif worse_moves(again):
            # Find the folios whose moves make it worse, so that one bad
            # move does not cost every folio's. A folio's moves are planned
            # together (a row snapped as one) and stay together, and each
            # folio is judged against the moves kept so far. A folio not
            # tried (out of time, or its try did not run) is part of a set
            # measured worse, so it is dropped too, marked "untried".
            kept, untried, bad = [], [], {}
            ref = moves_base
            groups = [[mv for mv in moves if mv.get("folio") == fo]
                      for fo in dict.fromkeys(mv.get("folio") for mv in moves)]
            if len(groups) == 1:
                bad = {key(mv): after for mv in moves}
                groups = []
            report["fixes_score_after"] = None
            for group in groups:
                trial = None
                if time.monotonic() <= deadline:
                    trial = score_after(kept + group)
                    report["tried"] += 1
                if trial is None:
                    untried += group
                elif not worse_moves(trial, ref):
                    kept += group
                    ref = move_faults(trial)
                    report["fixes_score_after"] = trial["score"]
                else:
                    bad.update((key(mv), trial["score"]) for mv in group)
            gone = set(bad) | {key(mv) for mv in untried}
            answer["fixes"] = [mv for mv in moves if key(mv) not in gone]
            answer["fixes_dropped"] = [mv for mv in moves if key(mv) in gone]
            report["dropped"] += len(bad)
            if untried:
                report["dropped_untried"] = len(untried)
            for f in answer["findings"]:
                fix = f.get("fix") or {}
                if fix.get("op") != "move_element" or key(fix) not in gone:
                    continue
                f.pop("fix")
                f["fix_dropped"] = ({"score_after": bad[key(fix)]} if key(fix) in bad
                                    else {"untried": True})
            if gone:
                _drop_unsplit_rows(answer, split)
    answer["fixes_verified"] = report


def _drop_unsplit_rows(answer: dict, split: int) -> None:
    """After planned moves are dropped: a row in line as drawn that only the
    plan split ("after_fixes") is no longer split when none of its symbols
    on its folio still has a move, and its finding goes; so do such rows
    not shown (past the limit) from the count. Findings count folios from
    1, moves from 0."""
    if not split:
        return
    moved = {(mv.get("folio"), mv.get("element")) for mv in answer.get("fixes") or []}
    moved_any = {e for _, e in moved}

    def unsplit(folio, elements) -> bool:
        if folio is None:
            return not moved_any.intersection(elements or ())
        return not any((folio - 1, e) in moved for e in elements or ())
    gone = [f for f in answer["findings"] if f.get("after_fixes")
            and unsplit(f.get("folio"), f.get("elements"))]
    answer["findings"] = [f for f in answer["findings"]
                          if not any(f is g for g in gone)]
    shown = sum(1 for f in answer["findings"] if f.get("after_fixes"))
    rows = answer.get("_split_rows")
    if not answer.get("fixes"):
        removed = split - shown         # every such row, shown or not
    elif rows is not None:
        removed = sum(1 for folio, elements in rows if unsplit(folio, elements))
    else:
        removed = len(gone)
    hidden = removed - len(gone)
    if hidden > 0 and answer.get("truncated"):
        answer["truncated"] = max(0, answer["truncated"] - hidden)
        if not answer["truncated"]:
            answer.pop("truncated")
    summary = answer.get("summary") or {}
    for k in ("neighbours_out_of_line", "warnings"):
        if k in summary:
            summary[k] -= removed
    summary["rows_split_by_fixes"] = split - removed


def _layout_script(folio: int = -1) -> str:
    """The script that reads the folio with this index, or every folio: one
    line per folio in the log, _MARKER and its JSON."""
    return ("function emit(data) { qet.log(%s + JSON.stringify(data)); }\n"
            % json.dumps(_MARKER) + _LAYOUT_JS.replace("@FOLIO@", str(folio)))


def _layout_check(binary: str, project: str, folio: int | None, style: str,
                  max_shift: float, limit: int, elements_dir: str | None,
                  timeout: int) -> dict:
    """tool_layout_check without the fix verification."""
    proj = Path(project).expanduser()
    if not proj.is_file():
        raise ValueError(f"no such project: {proj}")
    if style not in LAYOUT_STYLES:
        raise ValueError(f"unknown style {style!r}; expected one of {', '.join(LAYOUT_STYLES)}")
    if (isinstance(max_shift, bool) or not isinstance(max_shift, (int, float))
            or max_shift < 0):
        raise ValueError("max_shift must be a number >= 0")
    if isinstance(limit, bool) or not isinstance(limit, int) or limit < 0:
        raise ValueError("limit must be an integer >= 0")
    if folio is not None and (isinstance(folio, bool) or not isinstance(folio, int)
                              or folio < 1):
        raise ValueError("folio is counted from 1, as qet_elements numbers them")

    script = _layout_script(folio - 1 if folio else -1)
    result = _run_qet(binary, [str(proj)], timeout=timeout,
                      elements_dir=elements_dir, script=script, tail=20_000_000)
    folios = []
    facts = None
    for line in (result.get("stdout", "") + "\n" + result.get("stderr", "")).splitlines():
        idx = line.find(_MARKER)
        if idx < 0:
            continue
        try:
            rec = json.loads(line[idx + len(_MARKER):])
        except json.JSONDecodeError:
            continue
        if rec.get("kind") == "layout":
            if facts is None:
                facts = _sheet_facts(str(proj), binary)
            fact = facts.get(int(rec.get("folio", -1)))
            if fact is not None:
                rec["free_texts_unrotated"] = fact["texts"]
                rec["grouped_elements"] = fact["grouped"]
                rec["turned_shapes"] = fact["turned"]
                rec["shape_types"] = fact["types"]
            folios.append(_layout_folio(rec, float(max_shift)))

    if not folios:
        answer = {"ok": False,
                  "hint": result.get("hint") or (
                      "no layout came back: the folio does not exist, or this build's "
                      "scripting API predates the read calls this check needs")}
        if result.get("exit_code") is not None:
            answer["exit_code"] = result["exit_code"]
        return answer
    answer = _layout_answer(folios, style, limit)
    if not facts:
        answer["note_file"] = ("The saved file could not be read, so free texts were "
                               "not checked, symbols with a text group may be reported "
                               "as missing a function, and shapes are taken by their "
                               "names.")
    if result.get("hint"):
        answer["ok"] = False
        answer["hint"] = result["hint"]
    return answer


def tool_project_new(binary: str, output: str, title: str = "Untitled",
                     folios=1, author: str = "", overwrite: bool = False,
                     elements_dir: str | None = None, timeout: int = 180) -> dict:
    """Create a new, empty project so qet_edit has something to start from.

    Every other edit tool needs an existing .qet, which made building a
    schematic from nothing impossible. The obvious candidate,
    examples/Projet_vierge.qet, is not blank: it is a 600 KB real project
    with 23 elements and 15 conductors.

    So this writes the smallest project QElectroTech will open -- one
    element with a title, no folios -- and then has QElectroTech itself
    add the folios and save. What is left on disk is QElectroTech's own
    canonical output, not the hand-written skeleton, which is why this is
    not the "write .qet XML directly" route that was rejected: the
    skeleton never reaches the result, and the result is checked by
    reading it back.

    folios is a count, or a list of folio titles.
    """
    out = Path(output).expanduser()
    if out.exists() and not overwrite:
        raise ValueError(f"{out} already exists; pass overwrite=true to replace it")
    if isinstance(folios, bool) or not isinstance(folios, (int, list)):
        raise ValueError("folios must be a count or a list of titles")
    titles = ([""] * folios) if isinstance(folios, int) else [str(t) for t in folios]
    if not 0 <= len(titles) <= 200:
        raise ValueError("folios must be between 0 and 200")
    if not isinstance(title, str) or not title.strip():
        raise ValueError("title must be a non-empty string")

    from xml.sax.saxutils import quoteattr
    script = ["var t = %s;" % json.dumps(titles), "var made = [];",
              "for (var i = 0; i < t.length; i++) {",
              "  var f = qet.addFolio(); made.push(f);",
              "  if (f >= 0 && t[i]) qet.setFolioTitle(f, t[i]);",
              "  if (f >= 0 && %s) qet.setFolioProperty(f, 'author', %s);" %
              (json.dumps(bool(author)), json.dumps(author)),
              "}",
              "var saved = qet.save(%s);" % json.dumps(str(out)),
              "qet.log(%s + JSON.stringify({kind: 'new', folios: made, saved: saved}));"
              % json.dumps(_MARKER)]

    if os.environ.get("QET_ENABLE_SCRIPTING") == "1":
        out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="qet-mcp-new-") as tmp:
        skeleton = Path(tmp) / "skeleton.qet"
        # <symbol_texts>: a project made in QElectroTech starts with the texts
        # of its turned symbols kept horizontal; one read from a file without
        # it does not, so say it here as QElectroTech would have
        skeleton.write_text('<project version="0.100.0" title=%s>\n'
                            '    <symbol_texts upright="true"/>\n</project>\n'
                            % quoteattr(title), encoding="utf-8")
        result = _run_qet(binary, [str(skeleton)], timeout=timeout,
                          elements_dir=elements_dir, script="\n".join(script), tail=200_000)

    rec = None
    for line in (result.get("stdout", "") + "\n" + result.get("stderr", "")).splitlines():
        idx = line.find(_MARKER)
        if idx >= 0:
            try:
                r = json.loads(line[idx + len(_MARKER):])
            except json.JSONDecodeError:
                continue
            if r.get("kind") == "new":
                rec = r
    for key in ("stdout", "stderr"):
        result[key] = "\n".join(l for l in result.get(key, "").splitlines()
                                if _MARKER not in l)[-2000:]

    if rec is None or not rec.get("saved") or not out.is_file():
        result["ok"] = False
            #setdefault: _run_qet() may already have said something more
            #specific than this guess -- notably that scripting is switched
            #off, in which case "your build is too old" sends the reader
            #looking for the wrong thing entirely.
        result.setdefault("hint",
                          "QElectroTech did not write the project; this build's scripting "
                          "API may predate addFolio()/save()")
        return result
    if any(f < 0 for f in rec["folios"]):
        result["ok"] = False
        result["hint"] = "a folio could not be added"
        return result

    # Read back what is actually on disk rather than report what was asked for.
    info = tool_project_info(str(out))
    if info["title"] != title or info["folio_count"] != len(titles):
        result["ok"] = False
        result["hint"] = (f"the file on disk has title {info['title']!r} and "
                          f"{info['folio_count']} folio(s), not what was requested")
    result["output"] = str(out)
    result["project"] = info
    return result


def _wrong_folio(project: str, op: dict) -> str:
    """Explain a failed op that named an element on the wrong folio.

    qet_elements and qet_project_info number folios from 1, as the UI does;
    qet_edit passes "folio" straight to the scripting API, which counts from
    0. Passing the number qet_elements showed therefore addresses the next
    folio, and the op fails with nothing but "false". When the element the
    op names is in the project on some other folio, say which index to use.
    """
    folio = op.get("folio")
    spec = OPS.get(op.get("op"), (None, []))[1]
    uuids = [op[key] for key, kind in spec
             if kind == "elmt" and isinstance(op.get(key), str)
             and not op[key].startswith("$")]
    if not isinstance(folio, int) or not uuids:
        return ""
    try:
        where = {el.get("uuid"): i for i, el in _elements(_root(project))}
    except (OSError, ET.ParseError):
        return ""
    for uuid in uuids:
        number = where.get(uuid)
        if number is not None and number - 1 != folio:
            return (f"Element {uuid} is on folio {number} as qet_elements numbers "
                    f"it, which is \"folio\": {number - 1} here: qet_edit counts "
                    "folios from 0.")
    return ""


def tool_edit(binary: str, project: str, operations: list, output: str,
              elements_dir: str | None = None, timeout: int = 180) -> dict:
    """Apply edits through the scripting API and report what actually changed.

    The point is the last part. The scripting API returns a bool per call,
    which says the call was accepted, not that the file came out the way
    anyone intended -- so this runs qet_diff between the input project and
    the saved result and puts that in the answer. A caller that trusts
    "addConductor -> true" and stops there is back to trusting the
    screenshot.

    The project is never written in place: output is a separate file, and
    the original is what the diff is taken against.
    """
    proj = Path(project).expanduser()
    if not proj.is_file():
        raise ValueError(f"no such project: {proj}")
    if not isinstance(operations, list) or not operations:
        raise ValueError("operations must be a non-empty list")
    out = Path(output).expanduser()
    if _same_file(out, proj):
        raise ValueError("output must differ from project; this tool does not "
                         "edit a project in place")

    script = _build_script(operations, str(out))
    if os.environ.get("QET_ENABLE_SCRIPTING") == "1":
        out.parent.mkdir(parents=True, exist_ok=True)
    # QET interrupts a script at 30 s (kScriptTimeoutMs in qetscripting.cpp),
    # independently of this timeout. Leaving room above it means a script
    # that hits the engine's limit comes back as a script error we can
    # report, rather than as our own opaque process timeout.
    result = _run_qet(binary, [str(proj)], timeout=timeout,
                      elements_dir=elements_dir, script=script, tail=200_000)
    streams = result.get("stdout", "") + "\n" + result.get("stderr", "")
    result.update(_parse_script_output(streams))
    # The marker lines have been parsed into "operations"; leaving them in
    # the reported streams as well just doubles the size of the answer.
    for key in ("stdout", "stderr"):
        kept = [ln for ln in result.get(key, "").splitlines() if _MARKER not in ln]
        result[key] = "\n".join(kept)[-4000:]
    result["output"] = str(out)
    result["output_exists"] = out.exists()

    if result.get("missing_methods") is None and not result.get("timed_out"):
        # The script's first act is to report which methods exist. No report
        # means the script never ran -- a binary with no --run support, one
        # that exited early, or the wrong executable -- and exit code 0 from
        # something that did nothing is not success.
        result["ok"] = False
            #setdefault, for the same reason as in tool_project_new(): a
            #refusal to run scripts at all also produces no capability
            #report, and "is it a build with --run support?" is then the
            #wrong question.
        result.setdefault("hint",
                          "the binary never ran the script (no capability report came "
                          "back), so nothing was changed. Is it a QElectroTech build with "
                          "--run support?")
        result["script"] = script
        return result

    missing = result.get("missing_methods")
    if missing:
        result["ok"] = False
        result["hint"] = (
            "this build's scripting API lacks " + ", ".join(missing) +
            " -- it predates the drawing verbs, so nothing was changed")
        result["script"] = script
        return result

    for record in result.get("operations", []):
        if not record["succeeded"]:
            result["ok"] = False
            hint = (f"operation {record['index']} ({record['op']}) returned "
                    f"{record['result']!r}; later operations were skipped. "
                    "qet.log lines in stderr/stdout say why.")
            if record.get("note"):
                hint += f" Note: {record['note']}."
            if 0 <= record["index"] < len(operations):
                wrong = _wrong_folio(str(proj), operations[record["index"]])
                if wrong:
                    hint += " " + wrong
            result.setdefault("hint", hint)
            break

    if result.get("saved") is False:
        result["ok"] = False
        result.setdefault("hint", "the edits were made but save() failed")

    # not what an earlier call left there
    if result.get("saved") and out.is_file():
        result["output_bytes"] = out.stat().st_size
        try:
            result["diff"] = tool_diff(str(proj), str(out))
        except ET.ParseError as exc:          # a truncated or unwritten save
            result["ok"] = False
            result["diff_error"] = str(exc)
    if not result.get("ok"):
        result["script"] = script
    return result


# --------------------------------------------------------------------------
# qet_fluidsim_import: FluidSIM 6 circuits as a new project
# --------------------------------------------------------------------------

def _fluidsim_program() -> Path | None:
    """fluidsim_import.py: next to an installed QElectroTech (<data>/fluidsim_import,
    beside this server's mcp folder) or in the source tree (tools/fluidsim_import)."""
    here = Path(__file__).resolve().parent
    env = os.environ.get("QET_FLUIDSIM_IMPORT", "").strip()
    candidates = [Path(env)] if env else []
    candidates += [here.parent / "fluidsim_import" / "fluidsim_import.py",
                   here.parents[1] / "tools" / "fluidsim_import" / "fluidsim_import.py"]
    return next((c for c in candidates if c.is_file()), None)


def tool_fluidsim_import(binary: str, circuit: str, output: str,
                         timeout: int = 600) -> dict:
    """Import FluidSIM 6 circuits (.circ, or a folder of them, one folio
    each) as a QElectroTech project, through the import program that comes
    with QElectroTech. The parts are drawn anew with the import's own
    symbols, so it takes no element collection."""
    src = Path(circuit).expanduser()
    if not (src.is_file() or src.is_dir()):
        raise ValueError(f"no such circuit or folder: {src}")
    if src.is_dir():
        # the import takes every circuit of a folder, and follows links
        _refuse_links_out(src, "circ")
    out = Path(output).expanduser()
    if out.suffix.lower() != ".qet":
        raise ValueError("output must end in .qet")
    if os.environ.get("QET_ENABLE_SCRIPTING") != "1":
        raise ValueError(
            "the import writes the project through QElectroTech's scripting, so it "
            "needs the same consent as editing a project: QET_ENABLE_SCRIPTING=1 in "
            "the environment this server is started in.")
    program = _fluidsim_program()
    if program is None:
        raise ValueError("the FluidSIM import program (fluidsim_import/fluidsim_import.py) "
                         "is not installed next to this server; set QET_FLUIDSIM_IMPORT "
                         "to its path")
    with tempfile.TemporaryDirectory(prefix="qet-fluidsim-") as tmp:
        report = Path(tmp) / "report.json"
        env = dict(os.environ, PYTHONIOENCODING="utf-8", PYTHONUTF8="1")
        try:
            r = subprocess.run([sys.executable, str(program), str(src), str(out),
                                "--qet", str(binary), "--report", str(report)],
                               capture_output=True, text=True, encoding="utf-8",
                               errors="replace", timeout=timeout, env=env)
        except subprocess.TimeoutExpired:
            return {"ok": False, "timed_out": True}
        result = {"ok": r.returncode == 0 and report.is_file(), "output": str(out)}
        if report.is_file():
            data = json.loads(report.read_text(encoding="utf-8"))
            result.update({
                "parts": data.get("parts"), "wires": data.get("wires"),
                "links": data.get("links"), "labels_added": data.get("labels_added"),
                "grafcet": {"steps": data.get("steps"),
                            "transitions": data.get("transitions"),
                            "actions": data.get("actions")},
                "push_buttons": data.get("push_buttons", []),
                "manual_valves": data.get("manual_valves", []),
                "not_imported": data.get("not_imported", []),
                "failed_operations": data.get("failures", []),
            })
        if not result["ok"]:
            result["exit_code"] = r.returncode
            result["stderr"] = _keep_tail(r.stderr or r.stdout, 4000)
        return result


# --------------------------------------------------------------------------
# Stored scripts: the buttons in Project > Scripts and on the Scripts toolbar
# --------------------------------------------------------------------------
#
# QElectroTech turns every .js file in one folder into a command with an
# icon, read from a // ==QETScript== header at the top of the file. The
# folder is the whole contract: a person writing a script by hand and an
# assistant using these tools both end with a file there, and QElectroTech
# notices it without a restart. So installing is writing a file, and these
# tools never talk to a running QElectroTech.
#
# The folder is not the client's to choose -- scripts_dir() finds it the
# way QElectroTech does -- and writing to it needs the same consent as
# editing a project: QET_ENABLE_SCRIPTING=1 in this server's environment.
# A stored script runs, with the user's rights, when they click its button.

_SCRIPT_CONTEXTS = ("canvas", "selection", "conductor")
_SCRIPT_ID = re.compile(r"^[a-z0-9][a-z0-9_-]{0,63}$")
_SCRIPT_MAX_BYTES = 256 * 1024
_ICON_MAX_BYTES = 64 * 1024

SCRIPT_HEADER_HELP = (
    "A stored script is one .js file; its first lines say how its button "
    "looks:\n"
    "// ==QETScript==\n"
    "// @name     Add revision note          (required)\n"
    "// @icon     <id>.svg                   (optional: a file next to the "
    "script, or builtin:<icon theme name>; a tile with the initials otherwise)\n"
    "// @tooltip  Puts a note on the folio on screen\n"
    "// @shortcut Ctrl+Alt+R                 (optional default shortcut)\n"
    "// @context  canvas                     (canvas: always enabled; "
    "selection: something selected; conductor: a conductor selected)\n"
    "// @api      1\n"
    "// ==/QETScript==\n"
    "The script sees one global, qet. qet.currentFolio() is the folio on "
    "screen; folio indexes count from 0. A click is one undo step, so do "
    "not call qet.undo() in a stored script. Report with qet.log(); "
    "qet.showMessage() opens a dialog the user has to close.")


def default_scripts_dir(os_name: str, platform: str, env, home) -> PurePath:
    """QETApp::dataDir() + "/scripts" for a given platform.

    dataDir() is Qt's AppDataLocation with organisation and application
    both "QElectroTech" (main.cpp). Pure, so the Windows and macOS answers
    are tested on any machine.
    """
    if os_name == "nt":
        appdata = env.get("APPDATA")
        base = (PureWindowsPath(appdata) if appdata
                else PureWindowsPath(home, "AppData", "Roaming"))
    elif platform == "darwin":
        base = PurePosixPath(home, "Library", "Application Support")
    else:
        base = PurePosixPath(env.get("XDG_DATA_HOME") or PurePosixPath(home, ".local", "share"))
    return base / "QElectroTech" / "QElectroTech" / "scripts"


def assistant_info_file() -> Path:
    """Where QElectroTech writes qet-assistant.json.

    QET_MCP_INFO_FILE if set; next to a QET_MCP_SCRIPTS_DIR if that is set
    (one folder up, as in QElectroTech's own layout); else the platform's
    standard data folder, where QElectroTech always writes it, even when
    --data-dir moves the rest.
    """
    explicit = os.environ.get("QET_MCP_INFO_FILE", "").strip()
    if explicit:
        return Path(explicit).expanduser()
    scripts = os.environ.get("QET_MCP_SCRIPTS_DIR", "").strip()
    if scripts:
        return Path(scripts).expanduser().parent / "qet-assistant.json"
    default = default_scripts_dir(os.name, sys.platform, os.environ, str(Path.home()))
    return Path(str(default.parent)) / "qet-assistant.json"


def assistant_info() -> dict | None:
    """qet-assistant.json as QElectroTech last wrote it, or None.

    QElectroTech rewrites it whenever an editor opens and whenever its
    stored scripts, settings or live channel change: its folders, features,
    the calls a script can make, the stored scripts, and the live channel
    while one is open.
    """
    path = assistant_info_file()
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def scripts_dir() -> Path:
    """The folder QElectroTech reads stored scripts from.

    QET_MCP_SCRIPTS_DIR first (a test, or a deliberate choice); then the
    folder qet-assistant.json names; else the platform's default.
    """
    env = os.environ.get("QET_MCP_SCRIPTS_DIR", "").strip()
    if env:
        return Path(env).expanduser()
    info = assistant_info() or {}
    named = (info.get("folders") or {}).get("scripts")
    if isinstance(named, str) and named:
        return Path(named)
    return Path(str(default_scripts_dir(os.name, sys.platform, os.environ, str(Path.home()))))


SERVER_INSTRUCTIONS = (
    "This server works with QElectroTech, a free editor for electrical "
    "diagrams. A project (.qet, or .qetz: the same project zipped) holds "
    "folios (sheets) of symbols (elements) joined by wires (conductors). "
    "Every tool takes either; a .qetz is read through QElectroTech, so the "
    "first read of a big one takes a while. Folio indexes count from 0.\n"
    "Start with qet_about: where QElectroTech keeps things, what is "
    "switched on, the stored scripts, and house_style -- this "
    "installation's own drawing conventions if the user set any.\n"
    "Before the first add_element, read how to draw: house_style if one is "
    "set, else qet_drawing_guide, and follow it when placing or wiring "
    "anything. What the project's existing sheets do comes before the guide. "
    "For a new drawing with no house style the default is IEC symbols in "
    "vertical current paths, and wire colours of the installation's region "
    "if known, else IEC 60445.\n"
    "Two ways of working. HEADLESS (qet_* and qet_script_*): read, check "
    "and edit .qet files and store script buttons; nothing the user has "
    "open is touched. To make a button: qet_script_api for the calls, "
    "qet_script_test on a copy until the diff is right, then "
    "qet_script_install with test_project set. LIVE (qet_live_*): act on "
    "the project open in the user's QElectroTech while they watch; only "
    "when they switched live mode on and accepted its warning at this "
    "start, each action one undo step, scripts written on the spot shown "
    "to them first.\n"
    "MACRO RECORDINGS: the user records something by hand in QElectroTech "
    "and pastes you a request naming it; qet_recording_read it, write a "
    "general script, qet_recording_check it until it matches, then "
    "qet_script_install it.\n"
    "Verify edits by reading the result (qet_diff, qet_elements), not by "
    "assuming them. After drawing, run qet_layout_check and apply its fixes: "
    "a wire is straight only when its two terminals are exactly in line.")


def standard_symbols_file(info: dict | None = None) -> Path:
    """The installation's standard symbols: one symbol per device role,
    chosen by the user. QET_MCP_STANDARD_SYMBOLS if set, else
    standard-symbols.json in QElectroTech's data folder."""
    explicit = os.environ.get("QET_MCP_STANDARD_SYMBOLS", "").strip()
    if explicit:
        return Path(explicit).expanduser()
    data = ((info or {}).get("folders") or {}).get("data")
    return (Path(data) if data else assistant_info_file().parent) / "standard-symbols.json"


def standard_symbols(info: dict | None = None):
    """The roles from standard-symbols.json, or None when there is none.
    A file that cannot be read is reported, not hidden."""
    path = standard_symbols_file(info)
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return None
    except (OSError, ValueError) as exc:
        return {"error": f"{path} could not be read: {exc}"}
    roles = data.get("roles") if isinstance(data, dict) else None
    if not isinstance(roles, list):
        return {"error": f"{path} has no \"roles\" list"}
    return {"file": str(path), "updated": data.get("updated"),
            "roles": [{k: r.get(k) for k in ("id", "label", "letter", "path",
                                             "terminals", "note") if r.get(k) is not None}
                      for r in roles if isinstance(r, dict) and r.get("path")]}


# The default drawing standard, in a file of its own so that it can be
# reviewed like documentation. Every "## " heading is a section.
DRAWING_GUIDE_FILE = Path(__file__).resolve().parent / "drawing-guide.md"


def _drawing_guide() -> tuple:
    """The guide's text, without the licence comment above its title, and
    its sections by name, in the file's order."""
    text = DRAWING_GUIDE_FILE.read_text(encoding="utf-8")
    text = text[text.index("# "):].strip() + "\n"
    sections = {}
    for part in re.split(r"^(?=## )", text, flags=re.MULTILINE)[1:]:
        sections[part.split("\n", 1)[0][3:].strip()] = part.strip() + "\n"
    return text, sections


def tool_drawing_guide(section: str | None = None) -> dict:
    """The default drawing standard, whole or one section of it."""
    try:
        text, sections = _drawing_guide()
    except (OSError, ValueError) as exc:
        return {"ok": False,
                "hint": f"{DRAWING_GUIDE_FILE} could not be read ({exc}). It "
                        "belongs next to qet_mcp.py: copy it from the same version."}
    names = list(sections)
    if section is None:
        return {"ok": True, "guide": text, "sections": names}
    wanted = section.strip().casefold() if isinstance(section, str) else None
    for name in names:
        if name.casefold() == wanted:
            return {"ok": True, "section": name, "guide": sections[name],
                    "sections": names}
    return {"ok": False, "hint": f"no section {section!r}; use one of \"sections\", "
                                 "or leave section out for the whole guide",
            "sections": names}


def _drawing_standard(house_style) -> str:
    """qet_about's pointer to the conventions to read before drawing."""
    if isinstance(house_style, str) and house_style.strip():
        return ("Follow house_style. For what it leaves open, keep to the "
                "project's existing sheets, then to qet_drawing_guide, the "
                "default standard.")
    return ("No house style is known: read qet_drawing_guide before the first "
            "add_element and follow it, except where the project's existing "
            "sheets do otherwise: keep their conventions.")


def tool_about() -> dict:
    """What this server and the QElectroTech it works with look like now."""
    info = assistant_info()
    binary = resolve_binary()
    out = {
        "server": {
            "version": SERVER_VERSION,
            "qelectrotech_binary": str(binary) if binary else None,
            "workspace": ([str(r) for r in workspace_roots() if r != _NO_FOLDER]
                          if os.environ.get("QET_MCP_ALLOW_ANY_PATH") != "1"
                          else "any path (QET_MCP_ALLOW_ANY_PATH=1)"),
            "scripting_allowed_here": os.environ.get("QET_ENABLE_SCRIPTING") == "1",
        },
        "info_file": str(assistant_info_file()),
        "scripts_folder": str(scripts_dir()),
    }
    if info is None:
        out["found"] = False
        out["drawing_standard"] = _drawing_standard(None)
        out["note"] = ("QElectroTech writes this file when an editor window opens; "
                       "start it once (a version with script buttons) to fill it in. "
                       "Until then folders are this server's own guess.")
        return out
    live = info.get("live")
    out.update({
        "found": True,
        "qelectrotech": {k: info.get(k) for k in
                         ("qelectrotech_version", "program", "running", "written")},
        "folders": info.get("folders"),
        "features": info.get("features"),
        "stored_scripts": info.get("stored_scripts"),
        "refused_scripts": info.get("refused_scripts"),
        "script_api": info.get("script_api"),
        # Never the token: it is for the live tools, not the conversation.
        "live": {"open": bool(live), "pid": (live or {}).get("pid")},
        # This installation's drawing conventions, set once via
        # qet.setHouseStyle() (scripting consent required, same as any
        # other write) and read here so every assistant that connects sees
        # them without being told by the user each time. No GUI field yet
        # -- QetSettings::setHouseStyle() is there for one if it is wanted.
        "house_style": info.get("house_style"),
        "drawing_standard": _drawing_standard(info.get("house_style")),
        # One symbol per device role, the user's own choice: use these
        # paths with add_element / qet.addElement before searching.
        "standard_symbols": standard_symbols(info),
    })
    return out


def parse_script_header(text: str, script_id: str) -> dict:
    """The same rules as QElectroTech's ScriptHeader::parse().

    Returns the header's fields, with "error" set when QElectroTech would
    refuse it (and so show no button for it).
    """
    h = {"id": script_id, "name": "", "icon": "", "tooltip": "", "shortcut": "",
         "context": "canvas", "api": 1,
         "action_id": "diagrameditor.script." + script_id}
    m = re.search(r"//\s*==QETScript==\s*\n(.*?)//\s*==/QETScript==", text, re.S)
    if not m:
        h["error"] = "no // ==QETScript== header"
        return h
    for line in m.group(1).split("\n"):
        lm = re.match(r"^\s*//\s*@(\w+)\s+(.*?)\s*$", line)
        if not lm:
            continue
        key, value = lm.groups()
        if key == "api":
            try:
                h["api"] = int(value)
            except ValueError:
                h["api"] = 0
        elif key in ("name", "icon", "tooltip", "shortcut", "context"):
            h[key] = value
        else:
            h["error"] = f"unknown header key @{key}"
            return h
    if not h["name"]:
        h["error"] = "@name is required"
    elif h["context"] not in _SCRIPT_CONTEXTS:
        h["error"] = "@context must be one of: " + ", ".join(_SCRIPT_CONTEXTS)
    elif h["api"] != 1:
        h["error"] = f"@api {h['api']} is not supported by this version (1 is)"
    return h


def _script_id(script_id) -> str:
    if not isinstance(script_id, str) or not _SCRIPT_ID.match(script_id):
        raise ValueError("'id' must be 1-64 characters of a-z, 0-9, '-' and '_', "
                         "starting with a letter or digit: it is the file name")
    return script_id


def _require_script_consent() -> None:
    if os.environ.get("QET_ENABLE_SCRIPTING") != "1":
        raise ValueError(
            "storing a script needs the same consent as editing a project: "
            "QET_ENABLE_SCRIPTING=1 in the environment this server is started "
            "in. A stored script runs with the user's rights when they click it.")


def _check_icon_svg(svg: str) -> None:
    if not isinstance(svg, str) or len(svg.encode("utf-8")) > _ICON_MAX_BYTES:
        raise ValueError(f"'icon_svg' must be SVG text under {_ICON_MAX_BYTES // 1024} KB")
    try:
        root = ET.fromstring(svg)
    except ET.ParseError as exc:
        raise ValueError(f"'icon_svg' is not well-formed XML: {exc}") from None
    if root.tag.rsplit("}", 1)[-1] != "svg":
        raise ValueError("'icon_svg' must have <svg> as its root element")


def _write_atomic(path: Path, data: str) -> None:
    """Write, then rename into place, so the watcher never reads half a file."""
    tmp = path.with_name("." + path.name + ".tmp")
    tmp.write_text(data, encoding="utf-8")
    os.replace(tmp, path)


def tool_script_api(binary: str, timeout: int = 120) -> dict:
    """The calls a script can make, asked of the QElectroTech that will run it."""
    script = ("var sigs = typeof qet.apiSignatures === 'function' ? qet.apiSignatures()"
              " : null;\n"
              "var names = []; for (var k in qet) if (typeof qet[k] === 'function') "
              "names.push(k);\n"
              "qet.log(%s + JSON.stringify({kind: 'api', signatures: sigs, names: names}));\n"
              % json.dumps(_MARKER))
    with tempfile.TemporaryDirectory(prefix="qet-mcp-api-") as tmp:
        proj = Path(tmp) / "api.qet"
        proj.write_text('<project version="0.100.0" title="api">\n</project>\n',
                        encoding="utf-8")
        result = _run_qet(binary, [str(proj)], timeout=timeout, script=script,
                          tail=400_000)
    rec = None
    for line in (result.get("stdout", "") + "\n" + result.get("stderr", "")).splitlines():
        idx = line.find(_MARKER)
        if idx >= 0:
            try:
                rec = json.loads(line[idx + len(_MARKER):])
            except json.JSONDecodeError:
                pass
    if rec is None:
        result["ok"] = False
        result["stdout"] = result.get("stdout", "")[-4000:]
        result["stderr"] = result.get("stderr", "")[-4000:]
        return result
    out = {"ok": True, "header_format": SCRIPT_HEADER_HELP}
    if rec.get("signatures"):
        out["calls"] = rec["signatures"]
    else:
        out["calls"] = sorted(n for n in rec.get("names", [])
                              if not n.endswith("Changed") and n != "deleteLater")
        out["note"] = ("this QElectroTech predates qet.apiSignatures(): names only, "
                       "see the JavaScript Scripting wiki page for parameters")
    out["call_count"] = len(out["calls"])
    return out


def tool_script_test(binary: str, project: str, source: str,
                     elements_dir: str | None = None, timeout: int = 180) -> dict:
    """Run a script on a copy of a project and say what it would change.

    What clicking its button would do, without touching the project: the
    script runs headless on a copy, the copy is saved, and qet_diff compares
    it with the original. Headless there is no folio on screen, so
    qet.currentFolio() is the first folio.
    """
    proj = Path(project).expanduser()
    if not proj.is_file():
        raise ValueError(f"no such project: {proj}")
    if not isinstance(source, str) or not source.strip():
        raise ValueError("'source' must be the script's text")
    header = parse_script_header(source, "test")
    with tempfile.TemporaryDirectory(prefix="qet-mcp-script-") as tmp:
        copy = Path(tmp) / proj.name
        shutil.copy2(proj, copy)
        # Older builds have no currentFolio(); the first folio stands in, as
        # it does headless in builds that have it. On the script's own first
        # line, so the line numbers in its errors are its own.
        script = ("if (typeof qet.currentFolio !== 'function') "
                  "qet.currentFolio = function () { return qet.folioCount() ? 0 : -1; }; "
                  + source + "\n"
                  "qet.log(%s + JSON.stringify({kind: 'save', result: qet.save(%s)}));\n"
                  % (json.dumps(_MARKER), json.dumps(str(copy))))
        result = _run_qet(binary, [str(copy)], timeout=timeout,
                          elements_dir=elements_dir, script=script, tail=400_000)
        streams = result.get("stdout", "") + "\n" + result.get("stderr", "")
        saved = None
        for line in streams.splitlines():
            idx = line.find(_MARKER)
            if idx >= 0:
                try:
                    saved = json.loads(line[idx + len(_MARKER):]).get("result")
                except json.JSONDecodeError:
                    pass
        errors = [ln.strip() for ln in streams.splitlines() if "Script error:" in ln]
        log = [ln for ln in streams.splitlines()
               if ln.strip() and _MARKER not in ln and "Script error:" not in ln]
        out = {"ok": bool(result.get("ok")) and saved is True and not errors,
               "header": header, "errors": errors, "log": log[-60:]}
        if result.get("hint"):
            out["hint"] = result["hint"]
        if result.get("timed_out"):
            out["timed_out"] = True
        if saved is True:
            out["diff"] = tool_diff(str(proj), str(copy))
        elif not errors:
            out["errors"] = ["the script did not finish: it threw before the "
                             "copy could be saved, or never ran"]
        if header.get("error"):
            out["header_warning"] = (f"QElectroTech would show no button for this "
                                     f"script: {header['error']}")
        return out


def tool_script_install(script_id: str, source: str, icon_svg: str | None = None,
                        overwrite: bool = False, test_project: str | None = None,
                        binary: str | None = None, elements_dir: str | None = None,
                        timeout: int = 180) -> dict:
    """Store a script so QElectroTech shows it as a button."""
    _require_script_consent()
    sid = _script_id(script_id)
    if not isinstance(source, str) or not source.strip():
        raise ValueError("'source' must be the script's text")
    if len(source.encode("utf-8")) > _SCRIPT_MAX_BYTES:
        raise ValueError(f"'source' is over {_SCRIPT_MAX_BYTES // 1024} KB")
    header = parse_script_header(source, sid)
    if header.get("error"):
        raise ValueError(f"QElectroTech would refuse this header: {header['error']}. "
                         + SCRIPT_HEADER_HELP)
    folder = scripts_dir()
    icon = header["icon"]
    if icon_svg is not None:
        _check_icon_svg(icon_svg)
        if icon != f"{sid}.svg":
            raise ValueError(f"with 'icon_svg', the header must say '// @icon {sid}.svg'")
    elif icon and not icon.startswith("builtin:") and not (folder / icon).is_file():
        raise ValueError(f"the header names icon file {icon!r}, which is not in "
                         f"{folder}: pass its SVG as 'icon_svg', use builtin:<name>, "
                         "or leave @icon out for an initials tile")

    target = folder / f"{sid}.js"
    if target.exists() and not overwrite:
        raise ValueError(f"a script with id {sid!r} is already stored: {target}. "
                         "Pass \"overwrite\": true to replace it.")

    test = None
    if test_project:
        test = tool_script_test(binary, test_project, source, elements_dir, timeout)
        if not test.get("ok"):
            return {"ok": False, "installed": None,
                    "reason": "the test run failed, so nothing was stored",
                    "test": test}

    folder.mkdir(parents=True, exist_ok=True)
    if icon_svg is not None:
        _write_atomic(folder / f"{sid}.svg", icon_svg)
    _write_atomic(target, source)
    out = {"ok": True, "installed": str(target), "header": header,
           "where": "Project > Scripts, the Scripts toolbar, command search "
                    "(Ctrl+Shift+M) and the shortcut bar's Customise list; an "
                    "open QElectroTech picks it up without a restart"}
    if test is not None:
        out["test"] = {"ok": True, "diff": test.get("diff")}
    return out


def tool_script_list() -> dict:
    folder = scripts_dir()
    scripts, refused = [], []
    if folder.is_dir():
        for path in sorted(folder.glob("*.js")):
            try:
                text = path.read_text(encoding="utf-8")
            except (OSError, UnicodeDecodeError) as exc:
                refused.append({"file": path.name, "error": str(exc)})
                continue
            h = parse_script_header(text, path.stem)
            if h.get("error"):
                refused.append({"file": path.name, "error": h["error"]})
            else:
                scripts.append(h)
    return {"folder": str(folder), "exists": folder.is_dir(),
            "scripts": scripts, "refused": refused}


def tool_script_read(script_id: str) -> dict:
    sid = _script_id(script_id)
    folder = scripts_dir()
    path = folder / f"{sid}.js"
    if not path.is_file():
        raise ValueError(f"no stored script {sid!r} in {folder}")
    source = path.read_text(encoding="utf-8")
    out = {"id": sid, "path": str(path), "source": source,
           "header": parse_script_header(source, sid)}
    icon = folder / f"{sid}.svg"
    if icon.is_file():
        out["icon_svg"] = icon.read_text(encoding="utf-8")
    return out


def tool_script_remove(script_id: str) -> dict:
    _require_script_consent()
    sid = _script_id(script_id)
    folder = scripts_dir()
    path = folder / f"{sid}.js"
    if not path.is_file():
        raise ValueError(f"no stored script {sid!r} in {folder}")
    icon = parse_script_header(path.read_text(encoding="utf-8"), sid).get("icon", "")
    path.unlink()
    removed = [str(path)]
    # The icon goes too unless another script still names it.
    if icon and not icon.startswith("builtin:") and "/" not in icon and "\\" not in icon:
        others = {parse_script_header(p.read_text(encoding="utf-8"), p.stem).get("icon")
                  for p in folder.glob("*.js")}
        if icon not in others and (folder / icon).is_file():
            (folder / icon).unlink()
            removed.append(str(folder / icon))
    return {"removed": removed}


# --------------------------------------------------------------------------
# Live mode: act on the project open in a running QElectroTech
# --------------------------------------------------------------------------
#
# Everything above is headless: it reads and writes files and launches its
# own QElectroTech. These tools instead talk to the QElectroTech the user
# has open, which only listens when three things are true: scripting is
# allowed, its "mode direct" setting is on (off by default), and the user
# accepted the warning it shows at every start. It then puts the socket
# name and token in the "live" part of qet-assistant.json, and clears it
# when the channel closes. Each action is one undo step in front of the user.

def _live_session() -> dict:
    """The live channel QElectroTech advertises in qet-assistant.json."""
    info = assistant_info()
    path = assistant_info_file()
    if info is None:
        raise ValueError(
            "QElectroTech has not written qet-assistant.json yet (looked for "
            f"{path}): start QElectroTech, a version with live mode, first.")
    live = info.get("live")
    if not info.get("running") or not live:
        features = info.get("features") or {}
        if not info.get("running"):
            why = "QElectroTech is not running"
        elif not features.get("live_mode_setting"):
            why = ("live mode is off: in QElectroTech, tick Settings > Configure "
                   "QElectroTech > General > Projects > \"Allow an AI assistant to "
                   "act on the open project (live mode)\" (in French: Configurer "
                   "QElectroTech > Général > Projets), then restart it")
        else:
            why = ("live mode is on but not open for this session: answer "
                   "\"Continue\" (\"Continuer\") in the warning QElectroTech shows "
                   "at start, or restart it if \"Not this session\" or \"Stop\" "
                   "was chosen")
        raise ValueError(f"no QElectroTech is listening for an assistant: {why}.")
    return live


_live_last_end = None


def _live_call(request: dict, timeout: float = 60.0) -> dict:
    # QET_LIVE_PERF_LOG: append one JSON line per request with where its
    # time went (tools/live-perf/monitor.py in the docker harness reads it;
    # QElectroTech writes its own half when started with the same variable).
    perf_log = os.environ.get("QET_LIVE_PERF_LOG", "").strip()
    started = time.perf_counter()
    session = _live_session()
    request_id = uuid.uuid4().hex[:12] if perf_log else 1
    request = dict(request, token=session.get("token", ""), id=request_id)
    if perf_log:
        request["timing"] = True
    t_session = time.perf_counter()
    line = (json.dumps(request) + "\n").encode("utf-8")
    name = session.get("socket", "")
    try:
        if os.name == "nt":
            # QLocalServer is a named pipe on Windows; fullServerName() is
            # already \\.\pipe\<name>.
            with open(name, "r+b", buffering=0) as pipe:
                pipe.write(line)
                data = b""
                while not data.endswith(b"\n"):
                    chunk = pipe.read(1)
                    if not chunk:
                        break
                    data += chunk
        else:
            import socket
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
                sock.settimeout(timeout)
                sock.connect(name)
                sock.sendall(line)
                data = b""
                while not data.endswith(b"\n"):
                    chunk = sock.recv(65536)
                    if not chunk:
                        break
                    data += chunk
    except OSError as exc:
        raise ValueError(f"could not reach QElectroTech's live channel ({exc}); it "
                         "may have been stopped, or QElectroTech closed") from None
    if not data.strip():
        raise ValueError("QElectroTech closed the live channel without answering")
    answer = json.loads(data.decode("utf-8"))
    answer.pop("id", None)
    if perf_log:
        global _live_last_end
        ended = time.perf_counter()
        line = {"src": "client", "id": request_id, "cmd": request.get("cmd"),
                "label": "mcp", "t": time.time(), "pid": os.getpid(),
                "gap_ms": round((started - _live_last_end) * 1000, 2)
                if _live_last_end is not None else None,
                "session_ms": round((t_session - started) * 1000, 2),
                "total_ms": round((ended - started) * 1000, 2),
                "answer_bytes": len(data), "ok": answer.get("ok"),
                "server": answer.pop("timing", None)}
        _live_last_end = ended
        try:
            with open(perf_log, "a", encoding="utf-8") as f:
                f.write(json.dumps(line) + "\n")
        except OSError:
            pass
    return answer


def tool_live_status() -> dict:
    return _live_call({"cmd": "status"})


def tool_live_run_script(source: str, name: str = "", timeout: int = 300) -> dict:
    _require_script_consent()
    if not isinstance(source, str) or not source.strip():
        raise ValueError("'source' must be the script's text")
    return _live_call({"cmd": "run_script", "source": source, "name": name or "script"},
                      timeout)


def tool_live_run_stored(script_id: str, timeout: int = 60) -> dict:
    _require_script_consent()
    return _live_call({"cmd": "run_stored", "script": _script_id(script_id)}, timeout)


def tool_live_command(action: str) -> dict:
    _require_script_consent()
    if not isinstance(action, str) or not action:
        raise ValueError("'action' must be a command id, e.g. diagrameditor.zoom_fit")
    return _live_call({"cmd": "command", "action": action})


def tool_live_show_folio(folio: int) -> dict:
    if not isinstance(folio, int) or isinstance(folio, bool):
        raise ValueError("'folio' must be an index counted from 0")
    return _live_call({"cmd": "show_folio", "folio": folio})


def tool_live_new_project(title: str = "", folios: int = 1, path: str = "") -> dict:
    _require_script_consent()
    if not isinstance(folios, int) or isinstance(folios, bool) or not 1 <= folios <= 100:
        raise ValueError("'folios' must be a whole number from 1 to 100")
    if not isinstance(title, str) or not isinstance(path, str):
        raise ValueError("'title' and 'path' must be text")
    if path and not Path(path).expanduser().is_absolute():
        raise ValueError("'path' must be absolute, e.g. /home/me/projects/pump.qet")
    request = {"cmd": "new_project", "folios": folios}
    if title:
        request["title"] = title
    if path:
        request["path"] = str(Path(path).expanduser())
    return _live_call(request)


def tool_live_open_project(path: str) -> dict:
    if not isinstance(path, str) or not path.strip():
        raise ValueError("'path' must be the project's file, e.g. /home/me/projects/pump.qet")
    p = Path(path).expanduser()
    if not p.is_absolute():
        raise ValueError("'path' must be absolute, e.g. /home/me/projects/pump.qet")
    return _live_call({"cmd": "open_project", "path": str(p)})


def tool_live_switch_project(index: int | None = None, path: str = "") -> dict:
    if (index is None) == (not path):
        raise ValueError("give exactly one of 'index' (from qet_live_status's "
                         "\"projects\") or 'path'")
    if index is not None:
        if not isinstance(index, int) or isinstance(index, bool) or index < 0:
            raise ValueError("'index' must be a whole number counted from 0")
        return _live_call({"cmd": "switch_project", "index": index})
    p = Path(path).expanduser()
    if not p.is_absolute():
        raise ValueError("'path' must be absolute")
    return _live_call({"cmd": "switch_project", "path": str(p)})


def _abs_path(value, arg: str) -> str:
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f"'{arg}' must be a file path")
    p = Path(value).expanduser()
    if not p.is_absolute():
        raise ValueError(f"'{arg}' must be absolute, e.g. /home/me/projects/pump.qet")
    return str(p)


def _index_arg(index):
    if index is not None and (not isinstance(index, int) or isinstance(index, bool) or index < 0):
        raise ValueError("'index' must be a whole number counted from 0")
    return index


def tool_live_save_project(path: str = "") -> dict:
    _require_script_consent()
    request = {"cmd": "save_project"}
    if path:
        request["path"] = _abs_path(path, "path")
    return _live_call(request)


def tool_live_close_project(index: int | None = None) -> dict:
    _require_script_consent()
    request = {"cmd": "close_project"}
    if _index_arg(index) is not None:
        request["index"] = index
    return _live_call(request)


def tool_live_print(folios="all", printer: str = "", output_file: str = "") -> dict:
    _require_script_consent()
    if isinstance(folios, list):
        if not folios or not all(isinstance(i, int) and not isinstance(i, bool) and i >= 0
                                 for i in folios):
            raise ValueError("'folios' as a list holds folio indexes counted from 0")
    elif folios not in ("all", "current"):
        raise ValueError("'folios' must be \"all\", \"current\" or a list of indexes")
    if printer and output_file:
        raise ValueError("give 'printer' or 'output_file', not both")
    request = {"cmd": "print", "folios": folios}
    if printer:
        request["printer"] = printer
    if output_file:
        request["output_file"] = _abs_path(output_file, "output_file")
    # The user answers QElectroTech's question before anything prints.
    return _live_call(request, timeout=300)


def tool_live_changes(since: int | None = None) -> dict:
    request = {"cmd": "changes"}
    if since is not None:
        if not isinstance(since, int) or isinstance(since, bool) or since < -1:
            raise ValueError("'since' must be a step index from an earlier answer (or -1)")
        request["since"] = since
    return _live_call(request)


def tool_live_layout_check(folio: str | int = "current", style: str = "auto",
                           max_shift: float = 40, limit: int = 50,
                           elements_dir: str | None = None, timeout: int = 180,
                           binary: str | None = None) -> dict:
    """qet_layout_check on what the user sees: QElectroTech writes a copy of
    the open project (unsaved changes included) to a private folder, the
    check reads the copy, the copy is deleted. The user's project and file
    are not touched, and no "run this script?" window is shown."""
    binary = binary or resolve_binary()
    if not binary:
        raise ValueError("no QElectroTech binary to run the check with: set QET_BINARY")
    work = Path(tempfile.mkdtemp(prefix="qet-live-check-"))
    try:
        snap = _live_call({"cmd": "snapshot", "path": str(work / "live.qet")})
        if not snap.get("ok"):
            return snap
        if folio == "current":
            folio_no = snap.get("folio", -1) + 1 or None
        elif folio == "all":
            folio_no = None
        elif isinstance(folio, int) and not isinstance(folio, bool) and folio >= 1:
            folio_no = folio
        else:
            raise ValueError("'folio' is \"current\", \"all\" or a folio number counted from 1")
        # No fix verification: live fixes are applied to the open project by
        # script, and trying them on the snapshot would add two launches each.
        answer = tool_layout_check(str(binary), snap["path"], folio=folio_no, style=style,
                                   max_shift=max_shift, limit=limit,
                                   elements_dir=elements_dir, timeout=timeout,
                                   verify_fixes=False)
        answer["checked"] = "the open project, as on screen (unsaved changes included)"
        # The moves in "fixes" are for qet_edit on a file; live, apply them
        # with qet_live_run_script (qet.moveElement), one undo step.
        return answer
    finally:
        shutil.rmtree(work, ignore_errors=True)


def tool_live_undo_last() -> dict:
    _require_script_consent()
    return _live_call({"cmd": "undo_last"})


def tool_live_screenshot() -> dict:
    answer = _live_call({"cmd": "screenshot"})
    data = answer.pop("png_base64", None)
    if data:
        answer["_image_png_base64"] = data
    return answer


# --------------------------------------------------------------------------
# Macro recordings: what a person did by hand, for a script to repeat
# --------------------------------------------------------------------------
#
# QElectroTech's Project > Scripts > Record a macro saves, per
# recording, the whole project before and after, and each step from its
# undo history with the folio as it was after the step. QElectroTech cannot
# send these anywhere; these tools fetch them. The person pastes a request
# QElectroTech copied for them, naming the recording.

_RECORDING_ID = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$")


def recordings_dir() -> Path:
    info = assistant_info() or {}
    named = (info.get("folders") or {}).get("recordings")
    if isinstance(named, str) and named and not os.environ.get("QET_MCP_SCRIPTS_DIR"):
        return Path(named)
    return scripts_dir().parent / "recordings"


def _recording(recording_id: str) -> tuple:
    if not isinstance(recording_id, str) or not _RECORDING_ID.match(recording_id):
        raise ValueError("'id' must be a recording id as qet_recording_list gives it")
    folder = recordings_dir() / recording_id
    meta_path = folder / "recording.json"
    if not meta_path.is_file():
        raise ValueError(f"no recording {recording_id!r} in {recordings_dir()}")
    return folder, json.loads(meta_path.read_text(encoding="utf-8"))


def _nonempty(value):
    """A diff with every empty list, empty object and bookkeeping field
    dropped: what actually changed, or None for nothing."""
    if isinstance(value, dict):
        out = {}
        for k, v in value.items():
            if k in ("before", "after", "keyed_by", "moved_count", "distinct_move_deltas"):
                continue
            v = _nonempty(v)
            if v not in (None, {}, [], "", 0):
                out[k] = v
        return out or None
    if isinstance(value, list):
        return value or None
    return value


def _folio_project(diagram: ET.Element, collection: ET.Element | None, path: Path) -> Path:
    """One folio as the smallest project qet_diff reads."""
    root = ET.Element("project", {"version": "0.100.0", "title": "step"})
    if collection is not None:
        root.append(collection)
    root.append(diagram)
    ET.ElementTree(root).write(path, encoding="utf-8", xml_declaration=False)
    return path


def tool_recording_list() -> dict:
    folder = recordings_dir()
    out = []
    if folder.is_dir():
        for meta_path in sorted(folder.glob("*/recording.json"), reverse=True):
            try:
                r = json.loads(meta_path.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                continue
            out.append({"id": meta_path.parent.name, "name": r.get("name"),
                        "steps": len(r.get("steps") or []), "started": r.get("started"),
                        "complete": r.get("complete"), "project": r.get("project_title"),
                        "start_folio": (r.get("start") or {}).get("folio")})
    return {"folder": str(folder), "recordings": out}


def tool_recording_read(recording_id: str) -> dict:
    """A recording as structured changes: each step, and before -> after."""
    folder, meta = _recording(recording_id)
    before = folder / "before.qet"
    after = folder / "after.qet"
    out = {"id": recording_id, "name": meta.get("name"), "project": meta.get("project_title"),
           "start": meta.get("start"), "complete": meta.get("complete"),
           "files": {"before": str(before), "after": str(after) if after.is_file() else None}}
    if meta.get("note"):
        out["note"] = meta["note"]
    if after.is_file():
        out["overall_change"] = _nonempty(tool_diff(str(before), str(after)))

    before_root = ET.parse(before).getroot()
    collection = before_root.find("collection")
    folios = before_root.findall("diagram")
    last_by_folio = {}
    steps = []
    with tempfile.TemporaryDirectory(prefix="qet-mcp-rec-") as tmp:
        tmp = Path(tmp)
        for step in meta.get("steps") or []:
            row = {k: step.get(k) for k in ("n", "kind", "undo_text", "parts", "folio",
                                            "folio_title", "selected_elements")}
            row["parts"] = [p for p in (row.get("parts") or []) if p]
            f = step.get("folio")
            file = step.get("folio_file")
            if isinstance(f, int) and file and (folder / file).is_file():
                now = ET.parse(folder / file).getroot()
                prev = last_by_folio.get(f)
                if prev is None and 0 <= f < len(folios):
                    prev = folios[f]
                if prev is not None:
                    a = _folio_project(prev, collection, tmp / f"a{step['n']}.qet")
                    b = _folio_project(now, collection, tmp / f"b{step['n']}.qet")
                    row["change"] = _nonempty(tool_diff(str(a), str(b)))
                last_by_folio[f] = now
            steps.append(row)
    out["steps"] = steps
    out["how_to_use"] = (
        "Write a script that has the same effect in general (e.g. on "
        "qet.selectedElements(qet.currentFolio()) rather than these uuids), then "
        "qet_recording_check it against this recording until it matches, then "
        "qet_script_install it.")
    return out


def tool_recording_check(binary: str, recording_id: str, source: str,
                         elements_dir: str | None = None, timeout: int = 180) -> dict:
    """Run a script on a copy of the recording's before.qet, from where the
    person started (folio on screen, selection), and compare with after.qet."""
    if not isinstance(source, str) or not source.strip():
        raise ValueError("'source' must be the script's text")
    folder, meta = _recording(recording_id)
    after = folder / "after.qet"
    if not after.is_file():
        raise ValueError("this recording has no after.qet (the project was closed while "
                         "recording), so there is nothing to compare with")
    start = meta.get("start") or {}
    folio = start.get("folio") if isinstance(start.get("folio"), int) else 0
    selected = [e.get("uuid") for e in start.get("selected_elements") or [] if e.get("uuid")]
    with tempfile.TemporaryDirectory(prefix="qet-mcp-check-") as tmp:
        result = Path(tmp) / "result.qet"
        shutil.copy2(folder / "before.qet", result)
        # Where the person was: the folio on screen and what was selected.
        # On the script's own first line, so its error lines stay its own.
        # qet is a Qt object whose methods cannot be replaced, so a proxy
        # answers currentFolio() and hands everything else to the real one.
        preamble = ("var __qet = qet; qet = new Proxy(__qet, {get: function (t, k) { "
                    "if (k === 'currentFolio') return function () { return %d; }; "
                    "var v = t[k]; return typeof v === 'function' ? v.bind(t) : v; }}); "
                    "%s.forEach(function (u) { __qet.selectElement(u); }); "
                    % (folio, json.dumps(selected)))
        script = (preamble + source + "\n"
                  "qet.log(%s + JSON.stringify({kind: 'save', result: qet.save(%s)}));\n"
                  % (json.dumps(_MARKER), json.dumps(str(result))))
        run = _run_qet(binary, [str(result)], timeout=timeout,
                       elements_dir=elements_dir, script=script, tail=400_000)
        streams = run.get("stdout", "") + "\n" + run.get("stderr", "")
        errors = [ln.strip() for ln in streams.splitlines() if "Script error:" in ln]
        saved = any(_MARKER in ln and '"result": true' in ln.replace('":true', '": true')
                    for ln in streams.splitlines())
        out = {"errors": errors, "started_from": {"folio": folio, "selected": selected}}
        if run.get("hint"):
            out["hint"] = run["hint"]
        if not saved:
            out["matches"] = False
            out["errors"] = errors or ["the script did not finish, so nothing was compared"]
            return out
        remaining = _nonempty(tool_diff(str(after), str(result)))
        # The project's own fields (save path, save date) always differ.
        if remaining:
            remaining.pop("project", None)
            remaining = remaining or None
        out["matches"] = remaining is None and not errors
        out["difference_from_recording"] = remaining
        out["script_change"] = _nonempty(tool_diff(str(folder / "before.qet"), str(result)))
        return out


def tool_recording_remove(recording_id: str) -> dict:
    _require_script_consent()
    folder, _ = _recording(recording_id)
    shutil.rmtree(folder)
    return {"removed": str(folder)}


TOOLS = [
    {
        "name": "qet_project_info",
        "description": "Summarise a .qet project: title, format version, folios "
                       "with their uuids, and element/conductor counts per folio. A "
                       "folio saved without a uuid shows it empty; QElectroTech gives "
                       "it one on load and writes it on the next save. Reads the file "
                       "directly; does not launch QElectroTech.",
        "inputSchema": {
            "type": "object",
            "properties": {"path": {"type": "string", "description": "path to a .qet file"}},
            "required": ["path"],
        },
        "handler": lambda a: tool_project_info(a["path"]),
    },
    {
        "name": "qet_items",
        "description": "List the drawn items that are not symbols or wires -- free texts, "
                       "shapes, pictures, tables and the text fields of symbols -- with "
                       "each one's uuid, folio (counted from 1) and main fields. Use the "
                       "uuid to address an item in qet_edit or to find it in qet_diff. "
                       "Reads the file directly; does not launch QElectroTech.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "path": {"type": "string"},
                "folio": {"type": "integer", "description": "folio number counted from 1"},
                "kind": {"type": "string", "enum": ITEM_KINDS},
                "limit": {"type": "integer", "default": 500},
            },
            "required": ["path"],
        },
        "handler": lambda a: tool_items(a["path"], a.get("folio"), a.get("kind"),
                                        a.get("limit", 500)),
    },
    {
        "name": "qet_elements",
        "description": "List placed elements with uuid, type, position, label and "
                       "their elementInformations bag. Optionally filter by folio "
                       "or by element name substring.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "path": {"type": "string"},
                "folio": {"type": "integer", "description": "1-based folio number"},
                "name_contains": {"type": "string"},
                "limit": {"type": "integer", "default": 200},
            },
            "required": ["path"],
        },
        "handler": lambda a: tool_elements(a["path"], a.get("folio"),
                                           a.get("name_contains"),
                                           a.get("limit", 200)),
    },
    {
        "name": "qet_conductors",
        "description": "List conductors with their documentation fields (num, "
                       "formula, cable, bus, function, colour, section). Set "
                       "attribute+non_empty to find only conductors that carry a "
                       "value for one attribute.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "path": {"type": "string"},
                "folio": {"type": "integer",
                          "description": "folio number counted from 1, as qet_elements and the application show it"},
                "attribute": {"type": "string",
                              "description": "an XML attribute of <conductor>, e.g. cable"},
                "non_empty": {"type": "boolean", "default": False},
                "limit": {"type": "integer", "default": 200},
            },
            "required": ["path"],
        },
        "handler": lambda a: tool_conductors(a["path"], a.get("folio"),
                                             a.get("attribute"),
                                             a.get("non_empty", False),
                                             a.get("limit", 200)),
    },
    {
        "name": "qet_diff",
        "description": "Structurally diff two .qet files: which elements moved and "
                       "by what delta, which were rotated (orientation in quarter "
                       "turns, 0-3), which were added, removed or relabelled, and "
                       "which conductor fields changed; also folio fields, texts, shapes, "
                       "pictures, tables, symbol text fields and terminal strips. Items are "
                       "matched by their uuid when every one of a kind has one (each "
                       "section says so in \"keyed_by\"), otherwise by position or ends. "
                       "Use this to verify what an edit actually did, rather than reading "
                       "a screenshot.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "before": {"type": "string"},
                "after": {"type": "string"},
            },
            "required": ["before", "after"],
        },
        "handler": lambda a: tool_diff(a["before"], a["after"]),
    },
    {
        "name": "qet_scan",
        "description": "Sweep every .qet, .qetz and .qetdb in a directory and count how many "
                       "nodes of a given tag carry a non-empty attribute, with the "
                       "distinct values found. For corpus questions such as how many "
                       "conductors in the shipped examples have a cable value. Each "
                       ".qetz and .qetdb is read through QElectroTech, which can take minutes "
                       "for a big project: only the first max_qetz are read.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "directory": {"type": "string"},
                "tag": {"type": "string", "default": "conductor"},
                "attribute": {"type": "string", "default": "cable"},
                "recursive": {"type": "boolean", "default": True},
                "max_qetz": {"type": "integer", "default": 20},
            },
            "required": ["directory"],
        },
        "handler": lambda a: tool_scan(a["directory"], a.get("tag", "conductor"),
                                       a.get("attribute", "cable"),
                                       a.get("recursive", True),
                                       a.get("max_qetz", 20)),
    },
    {
        "name": "qet_element_info",
        "description": "Introspect a .elmt element definition: translated names, "
                       "terminals, which dynamic-text info fields it carries, and a "
                       "count of its drawing parts.",
        "inputSchema": {
            "type": "object",
            "properties": {"path": {"type": "string", "description":
                                    "path to a .elmt file, or its name in a collection, "
                                    "e.g. common://... as qet_element_search gives it; "
                                    "custom:// and company:// only if that collection is in "
                                    "a folder this server may read"},
                           "elements_dir": {"type": "string", "description":
                                            "what common:// stands for: the directory you "
                                            "searched, if it is not in the installed collection"}},
            "required": ["path"],
        },
        "handler": lambda a: tool_element_info(a["path"]),
    },
    {
        "name": "qet_export",
        "description": "Run a QElectroTech export headlessly (pdf, png, svg, dxf, bom, "
                       "cables, wires, wiring, nets, links, info). Launches the "
                       "binary in an isolated sandbox so it cannot be captured by, "
                       "or capture, a running QElectroTech.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "project": {"type": "string"},
                "format": {"type": "string", "enum": sorted(EXPORT_FORMATS)},
                "output": {"type": "string"},
                "overwrite": {"type": "boolean", "default": False,
                              "description": "replace \"output\" if it already exists; "
                                             "without this an existing file is never clobbered"},
                "timeout": {"type": "integer", "default": 180},
                "reproducible": {"type": "boolean", "default": False,
                                 "description": "pdf: write the same bytes for the same "
                                                "project in every run, so two exports can be "
                                                "compared byte for byte. Sets "
                                                "SOURCE_DATE_EPOCH; the result's "
                                                "\"reproducible\" says whether this "
                                                "QElectroTech honoured it"},
                "source_date_epoch": {"type": "integer", "minimum": 0,
                                      "description": "with reproducible: the date the PDF "
                                                     "carries, in seconds since 1970 UTC. "
                                                     "Default: this server's own "
                                                     "SOURCE_DATE_EPOCH, else 0"},
                "no_slaves": {"type": "boolean", "default": False,
                              "description": "bom: leave out the contact blocks (slave "
                                             "elements), which otherwise get a row of "
                                             "their own with their master's label"},
                "no_junctions": {"type": "boolean", "default": False,
                                 "description": "bom: leave out the junctions: "
                                                "terminal-type elements with no label, "
                                                "designation, manufacturer or "
                                                "manufacturer reference"},
            },
            "required": ["project", "format", "output"],
        },
        "handler": lambda a: tool_export(a["binary"], a["project"], a["format"],
                                         a["output"], a.get("timeout", 180),
                                         a.get("reproducible", False),
                                         a.get("source_date_epoch"),
                                         a.get("no_slaves", False),
                                         a.get("no_junctions", False)),
    },
    {
        "name": "qet_edit",
        "description": "Edit a project through QElectroTech's own scripting API "
                       "and report what actually changed. Places, moves, rotates, "
                       "labels and deletes elements, wires two terminals together, "
                       "and adds folios -- each through the same undo command the "
                       "GUI uses, so the result is undoable and reaches the project "
                       "database. Writes a new file, never the input, and returns a "
                       "qet_diff of the two. Needs a build whose scripting API "
                       "carries the drawing verbs; says so plainly if it does not.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "project": {"type": "string", "description": "the .qet to start from; not modified"},
                "output": {"type": "string", "description": "where to write the edited project"},
                "overwrite": {"type": "boolean", "default": False,
                              "description": "replace \"output\" if it already exists; "
                                             "without this an existing file is never clobbered"},
                "operations": {
                    "type": "array",
                    "minItems": 1,
                    "description":
                        "Operations applied in order. Each is an object with \"op\" "
                        "and that op's arguments. Ops: " + ", ".join(sorted(OPS)) + ". "
                        "Lining symbols up, so wires come out straight: a wire is "
                        "straight only when its two terminals are exactly in line. "
                        "place_element (folio, path, terminal, next_to, "
                        "next_to_terminal, optional side below|above|right|left -- "
                        "default the way next_to_terminal faces -- gap, 40 px "
                        "terminal to terminal, and angle, a rotation applied first, as "
                        "for a ladder rung) adds a symbol with its terminal in line "
                        "with next_to's, and notes when that terminal faces the wrong "
                        "way; align_terminal (folio, element, terminal, to, "
                        "to_terminal) moves a placed symbol across so the two are in "
                        "line; align_elements (folio, elements, edge left|center|right|"
                        "top|middle|bottom, optional to) lines up their boxes, as Edit > "
                        "Align does; distribute_elements (folio, elements, axis "
                        "horizontal|vertical, optional pitch) spaces their origins "
                        "evenly, or pitch apart. place_element and align_terminal need "
                        "a build with qet.terminalPosition(). "
                        "Give an op an \"id\" to name what it produced, then refer to "
                        "it later as \"$id\" -- that is how an element placed by "
                        "add_element gets wired by add_conductor, and how a folio made "
                        "by add_folio is addressed. A \"folio\" given as a number is "
                        "an index counted from 0: the folio qet_elements and "
                        "qet_project_info call 1 is \"folio\": 0 here. A folio can "
                        "be given as its uuid instead (qet_project_info lists them), "
                        "which still names the same folio after an earlier op adds or "
                        "removes one; so does the \"$id\" of an add_folio or "
                        "insert_folio. A terminal (\"terminal\", \"from_terminal\", "
                        "\"to_terminal\") is given by its index -- qet_element_info "
                        "lists terminals in index order, top to bottom then left to "
                        "right -- or by its uuid, which qet_element_info also lists and "
                        "which, unlike the index, tells apart two terminals at the same "
                        "point; a terminal uuid names a terminal of the op's own "
                        "element (for add_conductor, of that end's element). "
                        "set_conductor addresses a conductor as the one on a given "
                        "terminal and applies the change to its whole electrical "
                        "potential, so name a terminal carrying exactly one conductor, "
                        "or give \"conductor\": its uuid from qet_conductors in place "
                        "of \"element\" + \"terminal\" (set_conductor, "
                        "move_conductor_segment and delete_conductor all accept it; it "
                        "needs one of the conductor's two terminals to carry only it, "
                        "and a conductor qet_conductors lists with an empty uuid has "
                        "none to give). A uuid names one wire, but set_conductor still "
                        "changes its whole potential, as it does by terminal, "
                        "unless \"scope\" is \"wire\" (default \"potential\"): then "
                        "only the wire named changes, e.g. to hide the number "
                        "(\"displaytext\": \"false\") on all but one wire of a "
                        "potential, and its uuid works at a shared terminal too. "
                        "qet_continuity reports a potential whose wires "
                        "differ in number, colour, section or function. "
                        "set_conductor's \"property\" is one of " + ", ".join(CONDUCTOR_PROPERTIES) +
                        ". move_conductor_segment reroutes the drawn path itself rather "
                        "than a property of the potential -- addressed the same way (a "
                        "terminal carrying exactly one conductor), plus a segment index "
                        "into that conductor's own path. A segment only moves "
                        "perpendicular to its own direction, the same as dragging its "
                        "handle in the GUI: dx moves a vertical segment, dy moves a "
                        "horizontal one, the other of the pair is silently ignored, and "
                        "the two segments touching a terminal are static (refused, no "
                        "handle exists on them either). There is no query op to list "
                        "segments or their indexes first -- a freshly auto-routed "
                        "conductor between two terminals is a static segment, one or two "
                        "movable ones, then a static segment, in that order from the "
                        "first terminal; call with a guessed index and read \"succeeded\" "
                        "to check it landed on a movable one. "
                        "add_conductor takes an optional \"route\": \"avoid\" to "
                        "redraw the new wire around the symbols in its way instead of "
                        "QElectroTech's default two or three straight segments; "
                        "route_conductor does the same to an existing conductor "
                        "(addressed like move_conductor_segment, or by \"conductor\") "
                        "and returns \"routed\" or \"no-route\". set_conductor_path "
                        "gives the conductor joining two terminals (\"from\", "
                        "\"from_terminal\", \"to\", \"to_terminal\") the path through "
                        "\"corners\" (\"x,y;x,y\", scene coordinates, from \"from\"); "
                        "corners that do not make horizontal and vertical segments "
                        "leave the path as it was, with a note. Where no route "
                        "exists the wire keeps its path and the op's note says so -- "
                        "not a failure. Route after placing everything: moving a "
                        "symbol later stretches the routed path, it does not reroute it. "
                        "link_elements takes a folio for each end, since a master "
                        "and its slave are usually on different ones. "
                        "delete_conductor removes only the conductor on the named "
                        "terminal (which must carry exactly one). remove_folio shifts "
                        "later folio indexes down. set_folio takes one of " +
                        ", ".join(FOLIO_PROPERTIES) + ", or \"custom\" in place of "
                        "\"property\" and \"value\": an object of the title block's own "
                        "fields, name to value ({\"checked\": \"AB\", \"rev1\": \"A\"}; "
                        "lowercase letters, digits, - and _), which a template shows as "
                        "%{checked}; null removes one, those not named stay. "
                        "Auto-numbering: add_autonum defines a named context of kind "
                        "conductor, element or folio from parts written "
                        "\"type[:value[:increase]]\" (e.g. [\"string:W\", \"unit:1:1\"]); "
                        "use_conductor_autonum then makes new conductors on a folio "
                        "take their number from it, so define and select it BEFORE the "
                        "add_conductor ops it should number. For elements, "
                        "renumber_element_autonum numbers an element context's elements again "
                        "(an element with a frozen label keeps its label, and nobody else gets it); "
                        "free_element_numbers lists the numbers an element of an element context may "
                        "be given by hand, assign_element_number gives it one of them "
                        "(it keeps following the context, its counter moves past the number); "
                        "assign_element_autonum makes one element follow a named element context "
                        "(refused when it holds a formula, frozen label or follows "
                        "another one, unless overwrite is true); "
                        "rename_plant and rename_location rename a plant, or a location "
                        "of a plant, in the whole project (folio title blocks, structure boxes, "
                        "symbols, the defaults for new folios, wire counters) as one undo step; "
                        "merge must say whether the new name may already exist (the two then "
                        "become one), counters (rename_plant) which wire counters win when both "
                        "plants have some: higher, new or old; read the places with qet_query "
                        "on qet_locations. "
                        "rename_autonum renames a context of any kind, what follows it (elements, or "
                        "the folios of a conductor or folio context) keeps following it; "
                        "remove_autonum refuses a context which elements (element kind) or "
                        "folios (conductor and folio kinds) still follow. "
                        "use_element_autonum selects the context and number_element applies "
                        "it to one element AFTER it is placed (add_element does not number "
                        "what it places); slaves and reports are refused, since they take "
                        "their label from their master. "
                        "Cables: add_cable (folio, designation -- empty for the next free name --, type, core_colors, length, x1, y1, x2, y2) draws a new cable's trunk line across the conductors between the two points, as the cable tool does: each crossed conductor, in order along the line, gets the next core and the colour core_colors lists at that place; a conductor another cable already holds makes the op fail. Returns the cable's uuid. Terminal strips: add_terminal_strip returns an index (name "
                        "it \"$id\"); add_to_strip puts a terminal-type element on "
                        "it, and refuses any other kind. group_terminals/bridge_terminals "
                        "take \"indices\" (at least two) into that strip's real-terminal "
                        "listing -- group merges onto whichever named position already has "
                        "the most terminals, not necessarily the first index given; bridge "
                        "refuses terminals that are not all at the same level. A group() call "
                        "can fully reorder the listing, not just shift indices after it -- "
                        "always re-list before addressing one by index again. "
                        "sort_terminal_strip reorders it canonically. "
                        "Images: add_image takes a file path (over 10 MB is refused) "
                        "and returns an index; the pixels are embedded in the saved "
                        "project. scale_image/rotate_image can change an image's sort "
                        "index, so rely on the \"$id\" only until the next scale or "
                        "rotate. "
                        "add_pdf_page renders one page of a PDF file to an image and "
                        "places it, through the same code path as the \"add image\" "
                        "toolbar action's own PDF support: \"page\" is 1-based, \"dpi\" "
                        "is the render resolution (the GUI dialog defaults to 150), and "
                        "the result is an ordinary image afterwards -- scale_image, "
                        "rotate_image and delete_image all apply to it same as any other. "
                        "Only reachable in a build with the QtPdf module (Qt >= 6.4); "
                        "some Qt6 distributions omit it, and the op is refused with a "
                        "clear reason rather than being absent, so check the op's own "
                        "\"succeeded\"/result rather than assuming a missing method. "
                        "insert_folio puts a new folio at a position (0 = first, the "
                        "folio count = last) and returns its index; element_geometry reads "
                        "an element's x, y, rotation and the box it occupies "
                        "(left/top/right/bottom) and reports it in the result -- use it to "
                        "lay things out relative to each other across calls; undo/redo step "
                        "QElectroTech's undo stack (consecutive edits to one property merge, "
                        "so one undo can revert several) and fail if there is nothing to "
                        "undo. search_and_replace finds and replaces a substring or (with "
                        "\"regex\": true) a regular expression within one text field, "
                        "across every folio, as a single undo step -- unlike doing the "
                        "same with a read op and set_conductor/set_info/set_text in a "
                        "loop, which would leave one undo entry per item touched. \"kind\" "
                        "is element_info (\"field\" is an information key such as "
                        "\"label\"), conductor (\"field\" is one of " +
                        ", ".join(CONDUCTOR_PROPERTIES) + " -- replacing on one conductor "
                        "of a potential updates the whole potential, the same as "
                        "set_conductor always does) or text (independent texts; \"field\" "
                        "is ignored). This is NOT QElectroTech's own \"Search and replace\" "
                        "panel: that one is a batch overwrite-with-sentinel template built "
                        "for picking items from a tree interactively, a poor fit for a "
                        "script that can already say precisely which items it means. This "
                        "does what the name says instead -- an actual substring/regex "
                        "replace within each item's current value, touching only items "
                        "where it is found. Returns the number of items changed; never "
                        "matches an empty field. set_project_title renames the project. "
                        "set_folio_border sets one "
                        "of the folio frame's " + ", ".join(FOLIO_BORDER_PROPERTIES[:-1]) +
                        " (counts 1-99, sizes 1-1000, display-* true/false), or \"property\": "
                        "\"preset\" with a sheet of paper as the value (" +
                        ", ".join(FOLIO_PRESETS) + "): it picks the column and row counts "
                        "and whole-number sizes that fill that sheet best without going "
                        "over it, allowing for the folio's own title block, as one undo "
                        "step; the op's note says what it chose and the frame's size in "
                        "points, which qet_export's pdf writes on that sheet exactly. "
                        "set_conductor_default sets one of a folio's conductor defaults "
                        "(Folio properties > Conductors): onetextperfolio (true/false, one "
                        "wire number per potential on the folio) or any set_conductor "
                        "property, which new conductors on that folio start from; \"folio\": "
                        "-1 sets the project's defaults that each folio added later copies. "
                        "Not on the undo stack. "
                        "embed_title_block_template copies a template into the project from "
                        "the common/company/custom collection that has it (the common one is "
                        "that of an installed QElectroTech or AppImage; a build that was never "
                        "installed has none, and there is no argument for it the way "
                        "elements_dir is for elements). set_folio's \"template\" property "
                        "then embeds-if-needed and applies it in one call; a template literally "
                        "named \"default\" reads back as \"\" afterwards, since QElectroTech "
                        "treats the two as the same thing. "
                        "set_title_block_template puts a template of your own in the "
                        "project: \"xml\" is the whole <titleblocktemplate name=\"...\">, "
                        "its logos inside it (<logos><logo name type=\"svg\" "
                        "storage=\"xml\"><svg>...), and replaces one of the same name; "
                        "with \"folio\", that folio shows it, and set_folio's "
                        "\"template\" gives it to others. Returns the name. "
                        "duplicate_elements copies elements, with the conductors between "
                        "them, to a position (the top-left of the copied group's bounding "
                        "box; (0,0) keeps the source coordinates) on the same or another "
                        "folio: \"elements\" is a list of uuids or \"$id\" references, "
                        "and the result lists the copies in that same order, so "
                        "\"$copies[0]\" is the copy of the first. Copies come without "
                        "labels or wire numbers, as on a paste in the application. "
                        "Symbol text fields (the label, terminal names, values drawn on a "
                        "symbol): add_element_text (source text|info|composite; value is "
                        "the string, an information key such as \"label\", or a formula; "
                        "x/y are in the element's own coordinates) returns an index within "
                        "that element; set_element_text takes " +
                        ", ".join(ELEMENT_TEXT_PROPERTIES) + ". A field bound with source "
                        "\"info\" follows set_label/set_info. Indexes shift on delete. "
                        "Texts, shapes and images: add_text takes optional \"size\" "
                        "(points), \"bold\" (true/false; left out beside another "
                        "of the three, not bold) and \"align\" (" +
                        ", ".join(TEXT_ALIGNS) + ": which part of the text x is, its left "
                        "edge, middle or right edge). add_text/add_shape/add_image return an "
                        "index you can name as \"$id\", and the other text/shape/image "
                        "ops take it as \"index\". Indexes shift when one is added or "
                        "deleted; \"index\" also accepts the item's uuid (from the "
                        "project database's drawing_item_view, or a saved file), which "
                        "does not. Shapes: " + ", ".join(SHAPES) + "; set_shape takes " + ", ".join(SHAPE_PROPERTIES) +
                        " (fill accepts a colour or \"none\"). "
                        "add_shape's own \"polygon\" is always the degenerate two-point "
                        "form (it shares add_shape's p1/p2 shape); add_polygon takes as "
                        "many points as wanted instead, as [{\"x\":.., \"y\":..}, ...] "
                        "in scene coordinates (at least 2), plus \"closed\"; "
                        "set_shape_polygon replaces an existing one's points the same "
                        "way. add_path places a curved shape -- a polygon's points plus, "
                        "per node, an optional \"kind\" (corner, the default; smooth; or "
                        "symmetric) and optional \"inHandle\"/\"outHandle\" bezier "
                        "control points, the same model the pen tool and node-edit mode "
                        "build; set_shape_path_nodes replaces an existing path's nodes. "
                        "set_shape_closed opens or closes a polygon or path (a no-op on "
                        "any other shape). set_shape_polygon/set_shape_path_nodes refuse "
                        "a shape of the wrong kind -- a shape made by add_shape is never "
                        "a valid target for either, and vice versa. A shape's index can "
                        "shift on any edit that moves it, not only an add or delete: "
                        "shapes are listed by current on-folio position, so changing one "
                        "shape's points can reorder it relative to the others -- re-list "
                        "before addressing one by index again if more than one is being "
                        "edited in the same run, or address it by uuid. "
                        "place_element_texts (folio, elements, where: top-left, top, "
                        "top-right, left, center, right, bottom-left, bottom or bottom-right) "
                        "puts each symbol's label and notes as one block at that point, as "
                        "Edit > Place symbol texts does, in one undo step. "
                        "set_table_position/delete_table take a table's index or its uuid, "
                        "and set_element_text/delete_element_text a text field's index or "
                        "its uuid (the field's own, looked up within the op's element) "
                        "-- a uuid still names the right item after an "
                        "earlier one is deleted. "
                        "add_location_frame (folio, left, top, right, bottom, "
                        "designation such as \"+CB\", optional description) draws the "
                        "dash-dot frame round the symbols of one place, with the "
                        "designation and the description under it inside its top-right "
                        "corner, clear of the line. Give the frame room there: symbols "
                        "are not checked. add_text_table (folio, x, y for its top-left "
                        "corner, rows as a list of lists of strings, optional "
                        "column_widths in px, row_height 20, header true) draws a ruled "
                        "table with one text per cell; without column_widths each column "
                        "fits its longest cell, and header puts a heavier rule under the "
                        "first row. Example: {\"op\": \"add_text_table\", \"folio\": 0, "
                        "\"x\": 40, \"y\": 60, \"rows\": [[\"Tag\", \"Part\"], [\"-Q1\", "
                        "\"MCB 1P C10\"]]}. Both return the outer box (left, top, right, "
                        "bottom), draw nothing if it is outside the drawing area or a text "
                        "does not fit, and are several undo steps, one per shape, line "
                        "style and text. "
                        "Tables: add_table places a BOM/nomenclature or summary table "
                        "(kind is \"nomenclature\" or \"summary\") built from a query "
                        "against a project database view -- run qet.query() (the "
                        "query op) against element_nomenclature_view or "
                        "project_summary_view first to find one that returns real "
                        "columns; an empty query is refused, since each query widget "
                        "defaults to zero selected columns and produces a table with "
                        "no rows. Returns an index you can name as \"$id\". Every new "
                        "table lands at the same fixed (50, 50), so a folio getting "
                        "more than one must reposition all but the first with "
                        "set_table_position or they stack exactly on top of each "
                        "other. delete_table removes one; indexes shift afterwards. "
                        "PLC IO: a PLC master (elementData type Master, masterType "
                        "PLC) carries an IO table -- add_plc_io appends a row (type "
                        "is one of entree_digitale, sortie_digitale, "
                        "entree_analogique, sortie_analogique, entree_universelle, "
                        "sortie_universelle) and returns its index as \"$id\"; "
                        "set_plc_io changes one field (type, address, function or "
                        "comment) of an existing row; remove_plc_io deletes one and "
                        "shifts the indexes after it. None of the three are "
                        "undoable -- MasterPropertiesWidget's own PLC IO editor "
                        "isn't either, since it manages PLC linking through the "
                        "table rather than the ordinary link-tree undo path. "
                        "link_plc_io is link_elements plus an io_index: it links a "
                        "PLC slave onto one specific row of a PLC master's IO table "
                        "(io_index into that table, from add_plc_io's return or a "
                        "count of prior add_plc_io calls) rather than leaving which "
                        "row unspecified the way a plain link_elements call would. "
                        "If an op fails the rest are skipped, since they usually "
                        "depend on it.",
                    "items": {"type": "object"},
                },
                "elements_dir": {
                    "type": "string",
                    "description": "the common elements collection, e.g. a checkout's "
                                   "elements/ directory. Required for \"common://\" "
                                   "paths: the sandboxed run has no settings of its "
                                   "own and would not find the collection otherwise. "
                                   "An absolute .elmt path works only for a file "
                                   "inside a collection: this one, the user's or "
                                   "the company's.",
                },
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["project", "output", "operations"],
        },
        "handler": lambda a: tool_edit(a["binary"], a["project"], a["operations"],
                                       a["output"], a.get("elements_dir"),
                                       a.get("timeout", 180)),
    },
    {
        "name": "qet_fluidsim_import",
        "description": "Import FluidSIM 6 circuits (.circ; a folder gives one folio per "
                       "circuit) as a new QElectroTech project. Every part is drawn anew "
                       "with its own graphics after ISO 1219-1 / IEC 60617 (never the "
                       "FluidSIM symbols), with the wires, the valve solenoid and relay "
                       "contact links, the labels, the values FluidSIM shows and the "
                       "GRAFCET charts. Returns the counts and what was not imported. "
                       "Needs QET_ENABLE_SCRIPTING=1.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "circuit": {"type": "string", "description": "a FluidSIM circuit (.circ) or a folder of them"},
                "output": {"type": "string", "description": "the project to write (.qet)"},
                "overwrite": {"type": "boolean", "default": False},
                "timeout": {"type": "integer", "default": 600},
            },
            "required": ["circuit", "output"],
        },
        "handler": lambda a: tool_fluidsim_import(a["binary"], a["circuit"], a["output"],
                                                  a.get("timeout", 600)),
    },
    {
        "name": "qet_query",
        "description": "Run a read-only SQL SELECT against the project's SQLite "
                       "database and get rows back. Prefer the views "
                       "(element_nomenclature_view, project_summary_view, "
                       "wiring_list_view) over the raw tables. Omit sql to list what "
                       "is queryable. Only SELECT and WITH are permitted -- "
                       "QElectroTech enforces this itself, the same way it does for "
                       "the custom-query box in its own interface.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "project": {"type": "string", "description": "the .qet to query; never modified"},
                "sql": {"type": "string",
                        "description": "a single SELECT or WITH...SELECT. "
                                       "Omit to list the tables and views instead."},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["project"],
        },
        "handler": lambda a: tool_query(a["binary"], a["project"], a.get("sql", ""),
                                        a.get("elements_dir"), a.get("timeout", 180)),
    },
    {
        "name": "qet_continuity",
        "description": "Electrical continuity / ERC-style checks against the live "
                       "Terminal/Conductor object graph, not a heuristic read of the "
                       "XML (that is qet_check; the two are complementary). "
                       "unconnected_terminal (info -- routine, not necessarily wrong) "
                       "and potential_mismatch (error -- two conductors on the same "
                       "electrical potential disagreeing on num/colour/section/"
                       "function/bus/cable, which QElectroTech's own edits never "
                       "produce, so it means hand-edited XML, a legacy file, or an "
                       "external tool); and report_link_mismatch (warning -- a "
                       "next_report/previous_report folio-jump pair whose conductors "
                       "disagree, which CAN happen through ordinary use since linking "
                       "two report elements never checks or syncs conductor "
                       "properties -- reproduces qelectrotech/qelectrotech-source-"
                       "mirror#974). Does NOT check pin electrical direction/power "
                       "conflicts or No/Nc/Common contact shorts -- QElectroTech's "
                       "terminal data model carries neither. One QElectroTech "
                       "launch; read-only.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "project": {"type": "string", "description": "the .qet to check; never modified"},
                "folio": {"type": "integer", "description":
                          "check one folio only; omit for the whole project. An index "
                          "counted from 0, like qet_edit: the folio qet_elements calls 1 "
                          "is 0 here. An index with no folio is refused, not reported "
                          "clean. Each finding carries both \"folio\" (this index) and "
                          "\"folio_number\" (counted from 1)."},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["project"],
        },
        "handler": lambda a: tool_continuity(a["binary"], a["project"], a.get("folio"),
                                             a.get("elements_dir"), a.get("timeout", 180)),
    },
    {
        "name": "qet_project_new",
        "description": "Create a new, empty project to start a schematic from: a "
                       "title and any number of folios, written by QElectroTech "
                       "itself and read back to check. qet_edit needs an existing "
                       "project, and the shipped 'blank' example is not blank, so "
                       "this is the way to begin from nothing. Refuses to overwrite "
                       "unless told to.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "output": {"type": "string", "description": "where to write the new .qet"},
                "title": {"type": "string", "description": "the project title"},
                "folios": {"description": "how many empty folios, or a list of folio titles",
                           "oneOf": [{"type": "integer", "minimum": 0, "maximum": 200},
                                     {"type": "array", "items": {"type": "string"}}],
                           "default": 1},
                "author": {"type": "string", "description": "set on every folio's title block"},
                "overwrite": {"type": "boolean", "default": False},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["output", "title"],
        },
        "handler": lambda a: tool_project_new(
            a["binary"], a["output"], a["title"], a.get("folios", 1), a.get("author", ""),
            a.get("overwrite", False), a.get("elements_dir"), a.get("timeout", 180)),
    },
    {
        "name": "qet_element_search",
        "description": "Find a symbol in an element collection by name (any "
                       "language, ignoring case and accents), link type, kind or "
                       "terminal count. Results carry a path that qet_edit's "
                       "add_element takes directly: custom:// in the user "
                       "collection, company:// in the company one, common:// "
                       "in any other directory, which needs that directory "
                       "as qet_edit's elements_dir. Also the terminal "
                       "names in add_conductor's index order (top-to-bottom, then "
                       "left-to-right; not file order). Indexes the "
                       "collection on first use and re-indexes when it changes, so "
                       "a symbol written by qet_element_build is found at once.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "directory": {"type": "string",
                              "description": "the collection root, e.g. a checkout's elements/ directory"},
                "query": {"type": "string",
                          "description": "words to find; every word must match some name, the path "
                                         "or the kind (one or two letters, such as NC, only as a "
                                         "whole word). "
                                         "NO/NC, N/O, NF and \"normally open/closed\" are the same"},
                "link_type": {"type": "string", "enum": list(LINK_TYPES)},
                "kind": {"type": "string", "description": "the element's type information, e.g. coil, protection"},
                "min_terminals": {"type": "integer"},
                "max_terminals": {"type": "integer"},
                "limit": {"type": "integer", "default": 25},
            },
            "required": ["directory"],
        },
        "handler": lambda a: tool_element_search(
            a["directory"], a.get("query", ""), a.get("link_type"),
            a.get("min_terminals"), a.get("max_terminals"), a.get("kind"),
            a.get("limit", 25)),
    },
    {
        "name": "qet_check",
        "description": "Run design-rule checks over a project and report findings by "
                       "severity: duplicate master labels (error), duplicate simple "
                       "labels and unlabelled masters (warning), unnumbered "
                       "conductors, empty folios and masters missing a manufacturer "
                       "reference (info). One QElectroTech launch; read-only. "
                       "These are heuristics tuned against QElectroTech's shipped "
                       "examples, not standards -- each finding carries a note "
                       "saying how far to trust it.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "project": {"type": "string"},
                "checks": {"type": "array", "items": {"type": "string", "enum": sorted(CHECKS)},
                           "description": "which checks to run; omit for all"},
                "sample": {"type": "integer", "default": 10,
                           "description": "how many offending rows to return per check"},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["project"],
        },
        "handler": lambda a: tool_check(a["binary"], a["project"], a.get("checks"),
                                        a.get("sample", 10), a.get("elements_dir"),
                                        a.get("timeout", 180)),
    },
    {
        "name": "qet_layout_check",
        "description": "Score how well a drawing reads, 0-100, and list what spoils it: "
                       "wires that jog because two symbols are a few pixels out of line "
                       "(avoidable_bend), wires with more bends than needed, wires "
                       "running through a symbol, overlapping symbols, symbols off the "
                       "10 px grid, crossings, two of the same symbol side by side "
                       "but a few pixels out of line, "
                       "symbol texts far from their symbol or on another side "
                       "than its label, and what a drawing office would send back: "
                       "anything within 10 px of the frame or in the title block "
                       "(margin), texts (symbol, wire and cable texts) on texts, symbols' drawn lines, wires or frame lines "
                       "(text_overlap), wires a few pixels apart that print as one "
                       "(parallel_wires), symbols from libraries drawn at different "
                       "scales (symbol_scale), devices with a tag but no "
                       "description (missing_function), and wires showing the "
                       "placeholder \"_\". \"fixes\" is the list of "
                       "move_element operations that removes the jogs, off-grid "
                       "symbols and crooked rows, one move per symbol, planned together: pass the whole "
                       "list to one qet_edit call (folio counted from 0, as qet_edit "
                       "counts; findings report \"folio\" counted from 1). Run it "
                       "after drawing, apply \"fixes\", run it again. "
                       "Fixes are tried on a temporary copy first: one that lowered "
                       "the score is taken out (\"fix_dropped\"; planned moves a "
                       "folio at a time, a finding's move with its folio's); one not tried "
                       "(past verify_limit or verify_seconds, or its try failed) is "
                       "marked \"fix_unverified\"; \"fixes_verified\" counts them. "
                       "Read-only, "
                       "nothing is saved; one QElectroTech launch, plus two per fix "
                       "tried: each finding's own fix (up to verify_limit) first, then "
                       "\"fixes\" once, and once a folio when that is worse; two more "
                       "for a file with shapes saved without a uuid (verify_fixes "
                       "false skips them all).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "project": {"type": "string"},
                "folio": {"type": "integer", "description": "only this folio, counted from 1; omit for all"},
                "style": {"type": "string", "enum": LAYOUT_STYLES, "default": "auto",
                          "description": "iec: current paths are columns, wires mostly "
                                         "vertical. nfpa: ladder rungs are rows, wires "
                                         "mostly horizontal. auto: from the drawing"},
                "max_shift": {"type": "number", "default": 40,
                              "description": "the largest move, in pixels, an "
                                             "avoidable_bend fix may suggest; a bigger "
                                             "jog is taken as intended"},
                "limit": {"type": "integer", "default": 50,
                          "description": "how many findings to return; the summary "
                                         "counts them all"},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
                "verify_fixes": {"type": "boolean", "default": True,
                                 "description": "try each fix on a temporary copy "
                                                "and drop those that lower the score"},
                "verify_limit": {"type": "integer", "default": 8,
                                 "description": "the most findings' fixes to try; "
                                                "later ones are marked fix_unverified"},
                "verify_seconds": {"type": "number", "default": 60,
                                   "description": "stop trying findings' own fixes "
                                                  "after this long; the rest are marked "
                                                  "fix_unverified. The planned moves "
                                                  "(\"fixes\") are always tried as a "
                                                  "whole; sorting out which folios' "
                                                  "make it worse stops here too, and "
                                                  "folios left untried lose theirs; "
                                                  "verify_fixes=false skips all tries"},
            },
            "required": ["project"],
        },
        "handler": lambda a: tool_layout_check(a["binary"], a["project"], a.get("folio"),
                                               a.get("style", "auto"),
                                               a.get("max_shift", 40), a.get("limit", 50),
                                               a.get("elements_dir"),
                                               a.get("timeout", 180),
                                               a.get("verify_fixes", True),
                                               a.get("verify_limit", 8),
                                               a.get("verify_seconds", 60)),
    },
    {
        "name": "qet_element_build",
        "description": "Write a .elmt element definition: named in one or more "
                       "languages, drawn from lines, rectangles, ellipses, circles, "
                       "arcs, polygons and text, with terminals to wire it by. "
                       "Computes the width/height/hotspot header so the declared box "
                       "contains the drawing, validates every part against the schema "
                       "the shipped collection uses, and reads the result back. "
                       "Writes the file directly; does not launch QElectroTech.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "output": {"type": "string", "description": "path to write, ending .elmt"},
                "overwrite": {"type": "boolean", "default": False,
                              "description": "replace \"output\" if it already exists; "
                                             "without this an existing file is never clobbered"},
                "names": {"type": "object",
                          "description": 'translated names by language code, e.g. '
                                         '{"en": "Coil", "fr": "Bobine"}. French is '
                                         "QElectroTech's source language; give it if you can."},
                "parts": {
                    "type": "array",
                    "description":
                        'the drawing. Each part is {"type": ...} plus its own keys: '
                        'line x1,y1,x2,y2; rect/ellipse/arc x,y,width,height '
                        "(arc also start,angle); circle x,y,diameter; polygon "
                        'points:[[x,y],...] and closed; text x,y,text with optional '
                        "size, rotation, color. Any part may carry style and antialias, "
                        "and a uuid to name it by; parts without one get a new uuid, "
                        "returned in part_uuids. "
                        "Coordinates are the element's own, with (0,0) at its origin.",
                    "items": {"type": "object"},
                },
                "terminals": {
                    "type": "array",
                    "description": 'where conductors attach: {"x","y","orientation"} '
                                   "with orientation n, s, e or w, plus an optional "
                                   'name such as "A1". Their order here is the order '
                                   "qet_edit indexes terminals by position, not by this order: "
                                   "top to bottom, then left to right. qet_element_build "
                                   "returns the resulting index order.",
                    "items": {"type": "object"},
                },
                "link_type": {"type": "string", "enum": list(LINK_TYPES),
                              "description": "simple for an ordinary symbol, master/slave "
                                             "for a cross-referenced pair, thumbnail for "
                                             "a drawing with no terminals"},
                "informations": {"type": "object",
                                 "description": "kindInformation entries, e.g. {\"type\": \"coil\"}"},
                "uuid": {"type": "string", "description": "reuse an existing uuid; "
                                                          "omit to generate one"},
            },
            "required": ["output", "names", "parts"],
        },
        "handler": lambda a: tool_element_build(
            a["output"], a["names"], a["parts"], a.get("terminals"),
            a.get("link_type", "simple"), a.get("informations"), a.get("uuid")),
    },
    {
        "name": "qet_script_api",
        "description": "List every call a QElectroTech script can make (the global "
                       "'qet'), asked of the QElectroTech that will run it, plus the "
                       "header format that turns a script into a button. Read this "
                       "before writing a script for qet_script_install. One launch; "
                       "needs QET_ENABLE_SCRIPTING=1.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "timeout": {"type": "integer", "default": 120},
            },
        },
        "handler": lambda a: tool_script_api(a["binary"], a.get("timeout", 120)),
    },
    {
        "name": "qet_script_test",
        "description": "Run a script's text on a COPY of a project and return what it "
                       "would change (a qet_diff), what it logged, and any error with "
                       "its line. The project is never modified. Headless there is no "
                       "folio on screen: qet.currentFolio() is the first folio. Also "
                       "says if the header would get no button. Needs "
                       "QET_ENABLE_SCRIPTING=1.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "project": {"type": "string", "description": "the .qet to try it on; never modified"},
                "source": {"type": "string", "description": "the script's full text"},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["project", "source"],
        },
        "handler": lambda a: tool_script_test(a["binary"], a["project"], a["source"],
                                              a.get("elements_dir"), a.get("timeout", 180)),
    },
    {
        "name": "qet_script_install",
        "description": "Store a script so QElectroTech shows it as a button with an "
                       "icon: Project > Scripts, the Scripts toolbar, command search "
                       "and the shortcut bar. A running QElectroTech picks it up "
                       "without a restart. The text must start with a "
                       "// ==QETScript== header (see qet_script_api); the file is "
                       "<id>.js in the user's scripts folder, which this server "
                       "chooses. Give 'icon_svg' to store an icon as <id>.svg (the "
                       "header must then say '// @icon <id>.svg'). Give "
                       "'test_project' to run qet_script_test first and store "
                       "nothing if it fails -- recommended. Does not run the "
                       "script: the user clicks it. Needs QET_ENABLE_SCRIPTING=1.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "id": {"type": "string", "description": "file name without .js: a-z, 0-9, '-', '_'"},
                "source": {"type": "string", "description": "the script's full text, header first"},
                "icon_svg": {"type": "string", "description": "optional SVG for the button, stored as <id>.svg"},
                "overwrite": {"type": "boolean", "default": False},
                "test_project": {"type": "string", "description": "optional .qet to test on first; never modified"},
                "binary": {"type": "string", "description": "the qelectrotech executable for the test; leave it out to use the one this server is configured with"},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["id", "source"],
        },
        "handler": lambda a: tool_script_install(
            a["id"], a["source"], a.get("icon_svg"), bool(a.get("overwrite")),
            a.get("test_project"), a.get("binary"), a.get("elements_dir"),
            a.get("timeout", 180)),
    },
    {
        "name": "qet_script_list",
        "description": "List the stored scripts QElectroTech shows as buttons: each "
                       "one's id, name, icon, tooltip, shortcut and context, and the "
                       "files it ignores with the reason. Reads files only.",
        "inputSchema": {"type": "object", "properties": {}},
        "handler": lambda a: tool_script_list(),
    },
    {
        "name": "qet_script_read",
        "description": "The text (and stored SVG icon, if any) of one stored script, "
                       "to change it and store it again with qet_script_install "
                       "overwrite=true.",
        "inputSchema": {
            "type": "object",
            "properties": {"id": {"type": "string"}},
            "required": ["id"],
        },
        "handler": lambda a: tool_script_read(a["id"]),
    },
    {
        "name": "qet_script_remove",
        "description": "Delete a stored script, and its icon if no other script uses "
                       "it; its button goes from a running QElectroTech. Needs "
                       "QET_ENABLE_SCRIPTING=1.",
        "inputSchema": {
            "type": "object",
            "properties": {"id": {"type": "string"}},
            "required": ["id"],
        },
        "handler": lambda a: tool_script_remove(a["id"]),
    },
    {
        "name": "qet_live_status",
        "description": "LIVE MODE. Ask the QElectroTech the user has open what is on "
                       "screen: the project, the folio shown (index and title), the "
                       "selected elements, the last undo step, the stored scripts, and "
                       "\"projects\": every project open in the window (index, title, "
                       "file, folios, unsaved changes, which is current). "
                       "Works only if the user switched live mode on in QElectroTech "
                       "and accepted its warning at this start; the error says which "
                       "step is missing. Changes nothing.",
        "inputSchema": {"type": "object", "properties": {}},
        "handler": lambda a: tool_live_status(),
    },
    {
        "name": "qet_live_run_script",
        "description": "LIVE MODE. Run script text on the project the user has open, "
                       "in front of them, as one undo step named after 'name'. "
                       "qet.currentFolio() is the folio on screen. Returns what the "
                       "script logged, its error with the line if it threw, and the "
                       "undo step (empty if nothing changed). Try a new script with "
                       "qet_script_test on a copy first when you can. Needs "
                       "QET_ENABLE_SCRIPTING=1 and live mode on in QElectroTech.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "source": {"type": "string", "description": "the script's text"},
                "name": {"type": "string", "description": "what the user sees in the undo step"},
                "timeout": {"type": "integer", "default": 300,
                            "description": "seconds; the user may be reading the script before saying yes"},
            },
            "required": ["source"],
        },
        "handler": lambda a: tool_live_run_script(a["source"], a.get("name", ""),
                                                  a.get("timeout", 300)),
    },
    {
        "name": "qet_live_run_stored",
        "description": "LIVE MODE. Press a stored script's button (see "
                       "qet_script_list) in the QElectroTech the user has open: one "
                       "undo step. Needs QET_ENABLE_SCRIPTING=1 and live mode on in "
                       "QElectroTech.",
        "inputSchema": {
            "type": "object",
            "properties": {"id": {"type": "string"},
                           "timeout": {"type": "integer", "default": 60}},
            "required": ["id"],
        },
        "handler": lambda a: tool_live_run_stored(a["id"], a.get("timeout", 60)),
    },
    {
        "name": "qet_live_command",
        "description": "LIVE MODE. Trigger one editor command in the QElectroTech the "
                       "user has open, by id. Only commands that open no dialog are "
                       "allowed: diagrameditor.select_all, select_nothing, "
                       "select_invert, select_all_conductors, select_all_text_fields, "
                       "zoom_in, zoom_out, zoom_content, zoom_fit, zoom_reset, "
                       "rotate_selection, rotate_texts, snap_selection_to_grid, "
                       "group_selection, ungroup_selection, conductor_reset (all "
                       "prefixed diagrameditor.). Anything else -- saving, deleting, "
                       "exporting -- is refused; use a script for edits.",
        "inputSchema": {
            "type": "object",
            "properties": {"action": {"type": "string"}},
            "required": ["action"],
        },
        "handler": lambda a: tool_live_command(a["action"]),
    },
    {
        "name": "qet_live_show_folio",
        "description": "LIVE MODE. Show another folio of the open project (index "
                       "from 0), so qet.currentFolio() and qet_live_screenshot "
                       "follow it.",
        "inputSchema": {
            "type": "object",
            "properties": {"folio": {"type": "integer"}},
            "required": ["folio"],
        },
        "handler": lambda a: tool_live_show_folio(a["folio"]),
    },
    {
        "name": "qet_live_new_project",
        "description": "LIVE MODE. Create a new project in the QElectroTech the "
                       "user has open, as File > New does (this installation's "
                       "new-folio defaults), and make it the current project: every "
                       "following qet_live_* call works on it. Optional title, number "
                       "of empty folios (pages, 1-100) and an absolute path to save it "
                       "to at once -- never over an existing file. Then, in "
                       "qet_live_run_script: qet.addFolio() / qet.insertFolio(i) add "
                       "pages, qet.setFolioTitle(i, text) names them, and "
                       "qet.linkElements(folioA, a, folioB, b) links across pages -- "
                       "a going folio report arrow to a coming one, or a coil to its "
                       "contacts on another page.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "title": {"type": "string", "description": "the project's title"},
                "folios": {"type": "integer", "default": 1, "minimum": 1, "maximum": 100},
                "path": {"type": "string",
                         "description": "absolute .qet path to save to now; must not exist"},
            },
        },
        "handler": lambda a: tool_live_new_project(a.get("title", ""), a.get("folios", 1),
                                                   a.get("path", "")),
    },
    {
        "name": "qet_live_open_project",
        "description": "LIVE MODE. Open a saved project (.qet, absolute path) in the "
                       "QElectroTech the user has open and make it current, as File > "
                       "Open does but with no dialog; errors come back as text. A "
                       "project already open is only made current. Every following "
                       "qet_live_* call works on it.",
        "inputSchema": {
            "type": "object",
            "properties": {"path": {"type": "string", "description": "absolute .qet path"}},
            "required": ["path"],
        },
        "handler": lambda a: tool_live_open_project(a["path"]),
    },
    {
        "name": "qet_live_switch_project",
        "description": "LIVE MODE. Make another project that is already open the "
                       "current one, by its index in qet_live_status's \"projects\" or "
                       "by its file path. Every following qet_live_* call works on it. "
                       "Changes no project.",
        "inputSchema": {
            "type": "object",
            "properties": {"index": {"type": "integer", "minimum": 0},
                           "path": {"type": "string"}},
        },
        "handler": lambda a: tool_live_switch_project(a.get("index"), a.get("path", "")),
    },
    {
        "name": "qet_live_save_project",
        "description": "LIVE MODE. Save the current project to its own file, or with "
                       "'path' save it as a new file (absolute; never over an existing "
                       "file), which then becomes its file.",
        "inputSchema": {"type": "object",
                        "properties": {"path": {"type": "string"}}},
        "handler": lambda a: tool_live_save_project(a.get("path", "")),
    },
    {
        "name": "qet_live_close_project",
        "description": "LIVE MODE. Close an open project (the current one, or 'index' "
                       "from qet_live_status's \"projects\") -- only when it has no "
                       "unsaved changes: closing never discards work, so save it first.",
        "inputSchema": {"type": "object",
                        "properties": {"index": {"type": "integer", "minimum": 0}}},
        "handler": lambda a: tool_live_close_project(a.get("index")),
    },
    {
        "name": "qet_live_print",
        "description": "LIVE MODE. Print folios of the current project without the "
                       "print dialog: 'folios' is \"all\" (default), \"current\" or a "
                       "list of indexes from 0; 'printer' names a printer, else the "
                       "computer's default printer. QElectroTech always asks the user "
                       "before printing (paper cannot be taken back); \"refused by the "
                       "user\" means they said no. 'output_file' (absolute .pdf, must "
                       "not exist) prints to a PDF file instead, with no question.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "folios": {"oneOf": [{"type": "string", "enum": ["all", "current"]},
                                     {"type": "array", "items": {"type": "integer", "minimum": 0}}]},
                "printer": {"type": "string"},
                "output_file": {"type": "string"},
            },
        },
        "handler": lambda a: tool_live_print(a.get("folios", "all"), a.get("printer", ""),
                                             a.get("output_file", "")),
    },
    {
        "name": "qet_live_changes",
        "description": "LIVE MODE. The current project's undo history: each step's name, "
                       "whether the assistant or the user made it, and whether it is "
                       "undone; 'since' (a step index from an earlier answer, e.g. its "
                       "\"now\") keeps only the later steps -- what changed since then. "
                       "Changes nothing.",
        "inputSchema": {"type": "object",
                        "properties": {"since": {"type": "integer", "minimum": -1}}},
        "handler": lambda a: tool_live_changes(a.get("since")),
    },
    {
        "name": "qet_live_layout_check",
        "description": "LIVE MODE. qet_layout_check on the drawing the user has open, "
                       "as on screen (unsaved changes included), without saving it: "
                       "straight wires, symbols in line and on the grid, overlaps, "
                       "and the house-style rules -- labels over wires, 4-way junction "
                       "dots, side branches out of line -- and the same symbols side "
                       "by side out of line, texts far from their symbol or apart "
                       "from its label. Run it before saying a "
                       "drawing is finished. 'folio': \"current\" (default), \"all\" or "
                       "a number from 1. Apply \"fixes\" with qet_live_run_script "
                       "(qet.moveElement), not qet_edit. Changes nothing.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "folio": {"oneOf": [{"type": "string", "enum": ["current", "all"]},
                                    {"type": "integer", "minimum": 1}]},
                "style": {"type": "string", "enum": list(LAYOUT_STYLES)},
                "max_shift": {"type": "number", "default": 40},
                "limit": {"type": "integer", "default": 50},
                "elements_dir": {"type": "string"},
                "binary": {"type": "string", "description": "the qelectrotech executable "
                           "that runs the check; leave it out to use this server's"},
            },
        },
        "handler": lambda a: tool_live_layout_check(a.get("folio", "current"),
                                                    a.get("style", "auto"),
                                                    a.get("max_shift", 40), a.get("limit", 50),
                                                    a.get("elements_dir"), binary=a.get("binary")),
    },
    {
        "name": "qet_live_undo_last",
        "description": "LIVE MODE. Undo the newest step in the open project, only if "
                       "the assistant made it (its name starts \"Assistant :\"); "
                       "the user's own steps are never undone this way.",
        "inputSchema": {"type": "object", "properties": {}},
        "handler": lambda a: tool_live_undo_last(),
    },
    {
        "name": "qet_live_screenshot",
        "description": "LIVE MODE. An image of the folio on screen in the user's "
                       "QElectroTech, as they see it. Changes nothing.",
        "inputSchema": {"type": "object", "properties": {}},
        "handler": lambda a: tool_live_screenshot(),
    },
    {
        "name": "qet_about",
        "description": "Start here. What QElectroTech last wrote about itself in "
                       "qet-assistant.json: version, every folder (data, settings, "
                       "scripts, element and title block collections), which "
                       "features are on (scripting, live mode), every call a script "
                       "can make, the stored scripts and the ones refused with why, "
                       "whether a live session is open, and house_style -- this "
                       "installation's own drawing conventions, in the user's words, "
                       "if they set any (qet.setHouseStyle()); null if not. Read "
                       "house_style and follow it, the same as any explicit "
                       "instruction, before placing or wiring anything; if it "
                       "is null, read qet_drawing_guide instead, before the "
                       "first add_element. "
                       "Reads one file; changes nothing.",
        "inputSchema": {"type": "object", "properties": {}},
        "handler": lambda a: tool_about(),
    },
    {
        "name": "qet_drawing_guide",
        "description": "How to draw a schematic a drawing office would accept: the "
                       "default standard (IEC 60617 / IEC 61082-1 / ISO 7200) as a "
                       "checklist plus numbers. Read it before the first add_element "
                       "when qet_about shows no house_style; a house style, then "
                       "the project's existing sheets, always win over it. Sections: Checklist, Numbers, Sheet, Rails, "
                       "Symbols, Tags, Wires (colour tables per region), Field "
                       "wiring, Notes page, Title block, Finish. Reads one file; "
                       "does not launch QElectroTech.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "section": {"type": "string",
                            "description": "one section by name, e.g. \"Wires\"; leave "
                                           "it out for the whole guide"},
            },
        },
        "handler": lambda a: tool_drawing_guide(a.get("section")),
    },
    {
        "name": "qet_recording_list",
        "description": "Macro recordings the user made in QElectroTech (Project > "
                       "Scripts > Record a macro), newest first: id, name, "
                       "steps, project. Reads files; changes nothing.",
        "inputSchema": {"type": "object", "properties": {}},
        "handler": lambda a: tool_recording_list(),
    },
    {
        "name": "qet_recording_read",
        "description": "One macro recording as structured changes: each step (its "
                       "name in QElectroTech's undo history, the folio, what was "
                       "selected, and what changed on the folio), and the overall "
                       "change from before to after. Read this to write a script that "
                       "repeats what the user did, in general.",
        "inputSchema": {
            "type": "object",
            "properties": {"id": {"type": "string"}},
            "required": ["id"],
        },
        "handler": lambda a: tool_recording_read(a["id"]),
    },
    {
        "name": "qet_recording_check",
        "description": "Check a script against a recording: run it on a copy of the "
                       "project as it was when recording started -- the same folio "
                       "on screen, the same selection -- and compare the result with "
                       "the project as it was when recording stopped. 'matches' true "
                       "means the script does what the user did; otherwise "
                       "'difference_from_recording' says what is off. Needs "
                       "QET_ENABLE_SCRIPTING=1.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "binary": {"type": "string", "description": "the qelectrotech executable; leave it out to use the one this server is configured with. Any other is refused unless its configuration allows it"},
                "id": {"type": "string"},
                "source": {"type": "string", "description": "the script's text"},
                "elements_dir": {"type": "string"},
                "timeout": {"type": "integer", "default": 180},
            },
            "required": ["id", "source"],
        },
        "handler": lambda a: tool_recording_check(a["binary"], a["id"], a["source"],
                                                  a.get("elements_dir"), a.get("timeout", 180)),
    },
    {
        "name": "qet_recording_remove",
        "description": "Delete one macro recording. Needs QET_ENABLE_SCRIPTING=1.",
        "inputSchema": {
            "type": "object",
            "properties": {"id": {"type": "string"}},
            "required": ["id"],
        },
        "handler": lambda a: tool_recording_remove(a["id"]),
    },
]

_BY_NAME = {t["name"]: t for t in TOOLS}


# --------------------------------------------------------------------------
# Filesystem policy
# --------------------------------------------------------------------------
#
# Every path in a tool call arrives from the model, so without a policy this
# server is a read/write primitive for anything the OS lets the process
# touch: read any .qet or .elmt, export a project's contents somewhere else,
# overwrite an unrelated file, embed an arbitrary local image or PDF. The
# sandboxed HOME each QElectroTech launch gets isolates *settings*, not the
# filesystem.
#
# So data paths are confined to a workspace, and the program the server
# launches is not the client's to choose:
#
#   data          chosen by the client per call -- the projects, directories,
#                 images and outputs below. Confined to the workspace.
#   executable    "binary". Resolved by the server itself (resolve_binary());
#                 a client may name it only when it is that same file or one
#                 whoever configured the server listed in QET_MCP_BINARIES.
#                 It once counted as configuration and went unchecked, but it
#                 is a per-call argument: a model steered by text in a
#                 project could run any program on the machine with it.
#   collection    "elements_dir". Normally outside the workspace (in /usr or
#                 a build tree), so allowed there, in the collection of the
#                 resolved install, or in a directory listed in
#                 QET_MCP_ELEMENTS.
#
# Enforced here, at the dispatcher, because this is the trust boundary --
# the point where model-supplied arguments enter. Calling the tool_* helpers
# directly from Python is not confined and is not meant to be: that is the
# server's own code calling itself.
_DATA_PATHS = {
    "qet_project_info":   {"read": ("path",)},
    "qet_elements":       {"read": ("path",)},
    "qet_items":          {"read": ("path",)},
    "qet_conductors":     {"read": ("path",)},
    "qet_diff":           {"read": ("before", "after")},
    "qet_scan":           {"read": ("directory",)},
    "qet_element_info":   {"read": ("path",)},
    "qet_element_search": {"read": ("directory",)},
    "qet_export":         {"read": ("project",), "write": ("output",)},
    "qet_edit":           {"read": ("project",), "write": ("output",)},
    "qet_query":          {"read": ("project",)},
    "qet_continuity":     {"read": ("project",)},
    "qet_check":          {"read": ("project",)},
    "qet_layout_check":   {"read": ("project",)},
    "qet_project_new":    {"write": ("output",)},
    "qet_fluidsim_import": {"read": ("circuit",), "write": ("output",)},
    # QElectroTech writes this file, but where is the client's choice:
    # held to the same workspace as every other file a tool writes.
    "qet_live_new_project": {"write": ("path",)},
    "qet_live_open_project": {"read": ("path",)},
    "qet_live_switch_project": {"read": ("path",)},
    "qet_live_save_project": {"write": ("path",)},
    "qet_live_print": {"write": ("output_file",)},
    # Runs QElectroTech on a copy QElectroTech writes to a private folder:
    # no client path, but the binary and elements_dir rules apply.
    "qet_live_layout_check": {},
    "qet_element_build":  {"write": ("output",)},
    # The scripts folder is chosen by scripts_dir(), never by the client,
    # so only the project a script is tried on is a data path here.
    "qet_script_api":     {},
    "qet_script_test":    {"read": ("project",)},
    "qet_script_install": {"read": ("test_project",)},
    "qet_recording_check": {},
}

# Tools that launch QElectroTech, and so take "binary" and "elements_dir".
_LAUNCHES_QET = {"qet_export", "qet_edit", "qet_query", "qet_continuity",
                 "qet_check", "qet_layout_check", "qet_project_new", "qet_script_api",
                 "qet_script_test", "qet_recording_check", "qet_live_layout_check",
                 "qet_fluidsim_import"}

# Tools that launch QElectroTech only when given this argument.
_LAUNCHES_QET_WITH = {"qet_script_install": "test_project"}

# Tools whose "overwrite" guards a file the server names itself (the
# stored script, in scripts_dir()), not a client-chosen output path.
_OVERWRITE_OWN_FILE = {"qet_script_install"}
# Tools that create a file and never replace one, whatever the client asks:
# no "overwrite" in their schema, and the flag is ignored if sent anyway.
_NEVER_OVERWRITE = {"qet_live_new_project", "qet_live_save_project", "qet_live_print"}



_WINDOWS = os.name == "nt"

# Stands for "no folder is allowed", as an empty list means no limit: nothing
# is inside the null device.
_NO_FOLDER = Path(os.devnull)


def workspace_roots() -> list:
    """The directories tool calls may read and write.

    QET_MCP_WORKSPACE, os.pathsep-separated, or the process's working
    directory when unset -- a real confinement either way, and the working
    directory is what an MCP host normally starts the server in. Set
    QET_MCP_ALLOW_ANY_PATH=1 to turn confinement off entirely, which is
    equivalent to granting the client local filesystem access with this
    process's privileges; it exists so that is a deliberate, visible choice
    rather than the default.

    Some assistants start their servers in "/": that is no choice of the
    user's, and nothing is allowed then until QET_MCP_WORKSPACE is set.
    """
    if os.environ.get("QET_MCP_ALLOW_ANY_PATH") == "1":
        return []
    raw = os.environ.get("QET_MCP_WORKSPACE", "")
    parts = [p for p in raw.split(os.pathsep) if p.strip()]
    roots = []
    for part in parts or [os.getcwd()]:
        try:
            root = Path(part).expanduser().resolve()
        except (OSError, RuntimeError):
            continue
        if parts or root != root.parent:
            roots.append(root)
    return roots or [_NO_FOLDER]


def _other_share(raw: str, allowed: list) -> bool:
    """True if `raw`, as written, names a shared Windows folder
    (\\\\server\\share) that none of `allowed` is in. Asked for a file there,
    Windows would log in to that server, so it must not even be resolved."""
    if not _WINDOWS:
        return False
    def share(path) -> list:
        name = str(path).replace("\\", "/").lower()
        name = re.sub(r"^//\?/unc/", "//", name)
        return re.sub(r"^//\?/(?=[a-z]:)", "", name).split("/")[:4]
    given = share(raw)
    if given[:2] != ["", ""] or len(given) < 3:
        return False
    # A share can have two names: resolved, a folder may be on another server
    # than the one it was set up with, which is as good
    typed = [os.getcwd(), os.environ.get("QET_BINARY", "").strip()]
    for name in ("QET_MCP_WORKSPACE", "QET_MCP_ELEMENTS", "QET_MCP_BINARIES"):
        typed += os.environ.get(name, "").split(os.pathsep)
    return given not in [share(folder) for folder in [*allowed, *typed]]


def _within_workspace(path: Path, roots: list) -> bool:
    for root in roots:
        if root == _NO_FOLDER:
            continue
        try:
            if path == root or path.is_relative_to(root):
                return True
        except ValueError:
            continue
    return False


def _leads_out(file: Path, folder: Path, allowed: list) -> bool:
    """True if a file found in `folder` is really somewhere else, through a
    link or a Windows junction, and outside the `allowed` folders. Nothing
    allowed means no limit. A link that goes in a circle leads nowhere."""
    if not allowed:
        return False
    try:
        return not _within_workspace(file.resolve(), [folder.resolve(), *allowed])
    except (OSError, RuntimeError):
        return True


def _env_paths(name: str) -> list:
    """An os.pathsep-separated list of paths from the environment, resolved."""
    out = []
    for part in os.environ.get(name, "").split(os.pathsep):
        if part.strip():
            try:
                out.append(Path(part).expanduser().resolve())
            except (OSError, RuntimeError):
                continue
    return out


def _installation() -> tuple | None:
    """(program directory, element collection) of the QElectroTech this
    script was installed with, or None when it runs from anywhere else.

    Two layouts, both put there by QElectroTech's own packaging:
      <prefix>/share/qelectrotech/mcp/  -> <prefix>/bin, <prefix>/share/qelectrotech/elements
                                           (make install: Linux, snap, flatpak, macOS)
      <root>/mcp/                       -> <root>/bin, <root>/elements
                                           (the Windows installers and portable folder)
      <app>/Contents/Resources/mcp/     -> <app>/Contents/MacOS, <app>/Contents/Resources/elements
                                           (the macOS application bundle)
    """
    here = Path(__file__).resolve().parent
    if here.name != "mcp":
        return None
    if here.parent.name == "qelectrotech" and here.parent.parent.name == "share":
        prefix = here.parent.parent.parent
        return prefix / "bin", here.parent / "elements"
    if (here.parent.name == "Resources" and here.parent.parent.name == "Contents"
            and (here.parent.parent / "MacOS").is_dir()):
        return here.parent.parent / "MacOS", here.parent / "elements"
    if (here.parent / "bin").is_dir():
        return here.parent / "bin", here.parent / "elements"
    return None


def resolve_binary() -> Path | None:
    """The QElectroTech this server launches, found without asking the client.

    QET_BINARY first, then the install this script ships in, then
    qelectrotech on PATH. None when there is none; the tools that launch
    QElectroTech then say how to set it.
    """
    env = os.environ.get("QET_BINARY", "").strip()
    if env:
        return Path(env).expanduser().resolve()
    install = _installation()
    if install is not None:
        # The Windows build names it QElectroTech.exe; only a case-sensitive
        # file system tells the spellings apart.
        for name in ("qelectrotech", "qelectrotech.exe", "QElectroTech.exe"):
            cand = install[0] / name
            if cand.is_file():
                return cand.resolve()
    found = shutil.which("qelectrotech")
    return Path(found).resolve() if found else None


def default_elements_dir() -> Path | None:
    """The element collection of the install this script ships in, if any."""
    install = _installation()
    if install is not None and install[1].is_dir():
        return install[1].resolve()
    return None


def _check_binary(arguments: dict) -> None:
    """Fill in "binary", or refuse one that is not the server's own choice."""
    if os.environ.get("QET_MCP_ALLOW_ANY_BINARY") == "1" and arguments.get("binary"):
        return
    default = resolve_binary()
    raw = arguments.get("binary")
    if not raw:
        if default is None:
            raise ValueError(
                "no QElectroTech found: set QET_BINARY to the qelectrotech "
                "executable in the environment this server is started in")
        arguments["binary"] = str(default)
        return
    if not isinstance(raw, str):
        raise ValueError("'binary' must be a path")
    allowed = ([default] if default else []) + _env_paths("QET_MCP_BINARIES")
    given = Path(raw)
    if not _other_share(raw, allowed):
        given = given.expanduser().resolve()
    if given not in allowed:
        raise ValueError(
            f"'binary' is not an allowed QElectroTech: {given}. Leave it out "
            "to use " + (str(default) if default else "QET_BINARY")
            + "; whoever configured this server can list others in "
              "QET_MCP_BINARIES, or set QET_MCP_ALLOW_ANY_BINARY=1 to "
              "disable this check (which lets the client run any program).")
    arguments["binary"] = str(given)


def _collection_roots() -> list:
    """The element collections a call may read outside the workspace:
    those listed in QET_MCP_ELEMENTS and the one of the install."""
    extra = _env_paths("QET_MCP_ELEMENTS")
    default = default_elements_dir()
    if default is not None:
        extra.append(default)
    return extra


# Data paths that name an element collection, not a project: read-only, and
# allowed in the collections elements_dir may name as well as the workspace.
_COLLECTION_READS = {("qet_element_search", "directory")}


def _climbs(path: str) -> bool:
    """True if `path` has a step up in it, or a name like ".. ": Windows
    drops dots and spaces at the end of some names."""
    return any(part not in ("", ".") and not part.strip(" .")
               for part in re.split(r"[/\\]", path))


def _symbol_file(name, elements_dir, roots: list) -> str:
    """The file of a symbol, which may be named as qet_element_search names
    it: common://..., custom://..., company://... The links of an installed
    collection are followed, as the search does."""
    scheme = re.match(r"(common|company|custom)://", name) if isinstance(name, str) else None
    if not scheme:
        return str(_check_path(name, "path", "read", roots and roots + _collection_roots()))
    folder = elements_dir if scheme[1] == "common" else _user_collections().get(scheme[1])
    if not folder:
        raise ValueError(f"this server knows no {scheme[1]}:// collection: {name}"
                         + (". Give the directory you searched as \"elements_dir\"."
                            if scheme[1] == "common" else ""))
    folder = Path(folder).expanduser().resolve()
    rest = name[scheme.end():]
    file = f"{folder}/{rest}"
    if not _climbs(rest) and _within_workspace(folder, _collection_roots()):
        return file
    return str(_check_path(file, "path", "read", roots and roots + _collection_roots()))


def _check_elements_dir(arguments: dict, roots: list) -> None:
    """Fill in "elements_dir" from the install, or confine a given one."""
    raw = arguments.get("elements_dir")
    if not raw:
        default = default_elements_dir()
        if default is not None:
            arguments["elements_dir"] = str(default)
        return
    if not isinstance(raw, str):
        raise ValueError("'elements_dir' must be a path")
    extra = _collection_roots()
    given = Path(raw)
    if not roots or not _other_share(raw, roots + extra):
        given = given.expanduser().resolve()
    if roots and not _within_workspace(given, roots + extra):
        raise ValueError(
            f"'elements_dir' is outside the workspace: {given}. Leave it out "
            "to use the installed collection, or list the directory in "
            "QET_MCP_ELEMENTS.")


def _check_path(raw, arg: str, mode: str, roots: list) -> Path:
    """Resolve one path and refuse it if it leaves the workspace.

    resolve() follows symlinks, so a link planted inside the workspace is
    judged by where it actually points, not by where it sits. A path that
    does not exist yet still resolves (its parents do), which is what makes
    this usable for an output file.
    """
    if not isinstance(raw, str) or not raw:
        raise ValueError(f"{arg!r} must be a non-empty path")
    if _WINDOWS and roots and any(part not in (".", "..") and part.endswith((".", " "))
                                  for part in re.split(r"[/\\]", raw)):
        # Windows drops those at the end of some names: the file would not
        # be the one that was checked
        raise ValueError(f"{arg!r} cannot be followed, as a name in it ends in "
                         f"a dot or a space: {raw}")
    resolved = Path(raw)
    if not roots or not _other_share(raw, roots):
        resolved = resolved.expanduser().resolve()
    if roots and not _within_workspace(resolved, roots):
        raise ValueError(
            f"{arg!r} is outside the workspace: {resolved}. Allowed: "
            + (os.pathsep.join(str(r) for r in roots if r != _NO_FOLDER) or "nothing yet")
            + ". Set QET_MCP_WORKSPACE to widen it, or "
              "QET_MCP_ALLOW_ANY_PATH=1 to disable this check "
              "(which grants this client local filesystem access)."
        )
    return resolved


def _check_symbol(symbol: str, arg: str, elements_dir, roots: list) -> str:
    """A symbol is named by its collection, or by a file: both can lead out."""
    if not roots or re.match(r"(project\d+\+)?embed://", symbol):
        return symbol
    scheme = re.match(r"(common|company|custom|macros)://", symbol)
    if not scheme:
        return str(_check_path(symbol, arg, "read", roots + _collection_roots()))
    # QElectroTech takes the name out wherever it is
    rest = symbol.replace(scheme[0], "")
    out = _climbs(rest)
    if not out and scheme[1] == "common" and elements_dir:
        folder = Path(elements_dir).expanduser().resolve()
        if not _within_workspace(folder, _collection_roots()):
            # a leading \\ would name another computer, and ask it
            out = _leads_out(folder / rest.lstrip("/\\"), folder, roots)
    if out:
        raise ValueError(f"{arg!r} leads out of its collection: {symbol}")
    return symbol


def enforce_path_policy(tool_name: str, arguments: dict) -> None:
    """Apply the workspace, executable and overwrite policy to one tool call.

    For a tool that launches QElectroTech this also fills in "binary" and,
    when the install has one, "elements_dir", so a client need not know them.
    """
    spec = _DATA_PATHS.get(tool_name)
    if spec is None:
        return
    roots = workspace_roots()

    if tool_name == "qet_element_info":
        _check_elements_dir(arguments, roots)
        if "path" in arguments:
            arguments["path"] = _symbol_file(arguments["path"], arguments.get("elements_dir"), roots)
        return

    if tool_name in _LAUNCHES_QET or arguments.get(_LAUNCHES_QET_WITH.get(tool_name, "")):
        _check_binary(arguments)
        _check_elements_dir(arguments, roots)

    for arg in spec.get("read", ()):
        if arg in arguments:
            allowed = roots
            if roots and (tool_name, arg) in _COLLECTION_READS:
                allowed = roots + _collection_roots()
            _check_path(arguments[arg], arg, "read", allowed)

    for arg in spec.get("write", ()):
        if arg not in arguments:
            continue
        out = _check_path(arguments[arg], arg, "write", roots)
        if _climbs(arguments[arg]) and not tool_name.startswith("qet_live_"):
            # Making its folders would make those before the ".." as well,
            # which can be anywhere
            arguments[arg] = str(out)
        # Writing over something that is already there is the one step this
        # server cannot undo, so it is the one step it will not take on its
        # own. qet_project_new already had this flag; the others now match it.
        if out.exists() and tool_name in _NEVER_OVERWRITE:
            raise ValueError(f"{arg!r} already exists: {out}. This tool only "
                             "creates new files; choose another name.")
        if out.exists() and not arguments.get("overwrite"):
            raise ValueError(
                f"{arg!r} already exists: {out}. Pass \"overwrite\": true to "
                "replace it, or choose another name."
            )

    if tool_name == "qet_edit":
        for i, op in enumerate(arguments.get("operations") or []):
            if not isinstance(op, dict):
                continue
            for key in ("path", "file"):
                if key not in op:
                    continue
                arg = f"operations[{i}].{key}"
                # What an earlier operation gave is not known yet
                if roots and isinstance(op[key], str) and op[key].startswith("$"):
                    raise ValueError(f"{arg!r} must be a path, not a reference: {op[key]}")
                if key == "file":
                    op[key] = str(_check_path(op[key], arg, "read", roots))
                elif not isinstance(op[key], str):
                    raise ValueError(f"{arg!r} must be text")
                else:
                    op[key] = _check_symbol(op[key], arg, arguments.get("elements_dir"), roots)


# --------------------------------------------------------------------------
# JSON-RPC / MCP plumbing
# --------------------------------------------------------------------------

def _public(tool: dict) -> dict:
    return {k: v for k, v in tool.items() if k != "handler"}


def _request_meta(msg: dict) -> dict:
    params = msg.get("params")
    meta = params.get("_meta") if isinstance(params, dict) else None
    return meta if isinstance(meta, dict) else {}


def handle(msg: dict) -> dict | None:
    """The reply to one message, None for a notification.

    A request that names its protocol version in _meta is answered by the
    rules of that revision (2026-07-28 on), any other by the older ones."""
    if not isinstance(msg, dict):
        return _err(None, -32600, "a message must be one JSON object")
    if not isinstance(msg.get("params") or {}, dict):
        return (None if msg.get("id") is None
                else _err(msg["id"], -32602, "params must be an object"))
    meta = _request_meta(msg)
    method = msg.get("method")
    modern = method != "initialize" and (
        method == "server/discover" or _META + "protocolVersion" in meta)
    if not modern or msg.get("id") is None:
        return _handle(msg)

    mid = msg["id"]
    version = meta.get(_META + "protocolVersion")
    if not isinstance(version, str):
        return _err(mid, -32602, f"_meta has no {_META}protocolVersion")
    if version not in MODERN_PROTOCOLS:
        reply = _err(mid, -32022, "Unsupported protocol version")
        reply["error"]["data"] = {"supported": MODERN_PROTOCOLS, "requested": version}
        return reply
    if not isinstance(meta.get(_META + "clientCapabilities"), dict):
        return _err(mid, -32602, f"_meta has no {_META}clientCapabilities")

    if method == "server/discover":
        reply = _ok(mid, {"supportedVersions": MODERN_PROTOCOLS,
                          "capabilities": {"tools": {}},
                          "instructions": SERVER_INSTRUCTIONS})
    else:
        # None: a notification of the older protocols, sent with an id
        reply = _handle(msg) or _err(mid, -32601, f"method not found: {method}")
    result = reply.get("result")
    if result is not None:
        result["resultType"] = "complete"
        result["_meta"] = {_META + "serverInfo": {"name": SERVER_NAME,
                                                  "version": SERVER_VERSION}}
        if method in ("server/discover", "tools/list"):
            result["ttlMs"] = _MODERN_TTL_MS
            result["cacheScope"] = "public"
    return reply


def _handle(msg: dict) -> dict | None:
    method = msg.get("method")
    mid = msg.get("id")

    if method == "initialize":
        want = (msg.get("params") or {}).get("protocolVersion")
        # A revision without initialize cannot be agreed on through it
        if want and str(want) >= MODERN_PROTOCOLS[0]:
            want = None
        return _ok(mid, {
            "protocolVersion": want or DEFAULT_PROTOCOL,
            "capabilities": {"tools": {}},
            "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
            "instructions": SERVER_INSTRUCTIONS,
        })

    if method in ("notifications/initialized", "initialized"):
        return None  # notification: no reply

    if method == "ping":
        return _ok(mid, {})

    if method == "tools/list":
        return _ok(mid, {"tools": [_public(t) for t in TOOLS]})

    if method == "tools/call":
        params = msg.get("params") or {}
        name = params.get("name")
        tool = _BY_NAME.get(name) if isinstance(name, str) else None
        if tool is None:
            return _err(mid, -32602, f"unknown tool: {name}")
        try:
            arguments = params.get("arguments") or {}
            enforce_path_policy(name, arguments)
            result = tool["handler"](arguments)
            content = []
            # A tool may return a picture (qet_live_screenshot): sent as an
            # MCP image so the assistant can look at it, not as a string.
            image = result.pop("_image_png_base64", None) if isinstance(result, dict) else None
            if image:
                content.append({"type": "image", "data": image, "mimeType": "image/png"})
            text = json.dumps(result, indent=2, ensure_ascii=False)
            content.append({"type": "text", "text": text})
            return _ok(mid, {"content": content})
        except Exception as exc:  # surfaced to the model, not the transport
            return _ok(mid, {
                "isError": True,
                "content": [{"type": "text",
                             "text": f"{type(exc).__name__}: {exc}"}],
            })

    if mid is None:
        return None
    return _err(mid, -32601, f"method not found: {method}")


def _ok(mid, result):
    return {"jsonrpc": "2.0", "id": mid, "result": result}


def _err(mid, code, message):
    return {"jsonrpc": "2.0", "id": mid, "error": {"code": code, "message": message}}


def _use_utf8(*streams) -> None:
    """MCP is UTF-8 on every system; Windows gives Python's streams the
    computer's code page, which cannot write every symbol name."""
    for stream in streams:
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="backslashreplace")


def _whole_characters(text: str) -> str:
    """text without half characters, which is how Python holds the bytes of a
    file name that is not UTF-8. Strict JSON readers reject everything around
    one, also escaped; JSON has no way to name such a file."""
    return re.sub("[\ud800-\udfff]", "\ufffd", text)


def serve(stdin=sys.stdin, stdout=sys.stdout) -> None:
    for line in stdin:
        line = line.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except (ValueError, RecursionError) as exc:  # also a number too long
            print(json.dumps(_err(None, -32700, f"parse error: {exc}")),
                  file=stdout, flush=True)
            continue
        # No message may end the server: the requests after it would go
        # unanswered.
        if isinstance(msg, dict) and "id" not in msg and isinstance(msg.get("method"), str):
            # A notification is never answered, so no tool is run for one
            # either: nobody would be told what it did
            continue
        try:
            reply = handle(msg)
            line = None if reply is None else json.dumps(reply, ensure_ascii=False)
        except Exception as exc:
            mid = msg.get("id") if isinstance(msg, dict) else None
            if not isinstance(mid, (str, int, float)):
                mid = None  # lists nested too deep to write are one way here
            line = json.dumps(_err(mid, -32603, f"{type(exc).__name__}: {exc}"), ensure_ascii=False)
        if line is not None:
            print(_whole_characters(line), file=stdout, flush=True)


def _code_page(windows: bool = os.name == "nt") -> str:
    """The encoding of the computer. Asked of Windows itself: in Python's
    UTF-8 mode, the default from 3.15, locale only says UTF-8."""
    return "mbcs" if windows else locale.getpreferredencoding(False)


def _read_arguments(stdin) -> str:
    """What was piped to --call: UTF-8, or else the code page of the
    computer, which is what older Windows tools write."""
    raw = getattr(stdin, "buffer", None)
    if raw is None:
        return stdin.read()
    data = raw.read()
    try:
        return data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return data.decode(_code_page(), "replace")


def call_once(argv: list[str], stdin=sys.stdin, stdout=sys.stdout,
              stderr=sys.stderr) -> int:
    """--call <tool> [arguments]: one tools/call, the result's text on stdout.

    arguments is a JSON object, or "-" to read it from stdin (which spares
    the caller from quoting JSON for a shell). Exit status: 0 the tool
    succeeded, 1 the tool reported an error, 2 the call itself was malformed.
    """
    if not argv or len(argv) > 2:
        print("usage: qet_mcp.py --call <tool> ['<json arguments>' | -]",
              file=stderr)
        return 2
    name, raw = argv[0], (argv[1] if len(argv) == 2 else "{}")
    if raw == "-":
        raw = _read_arguments(stdin)
    try:
        arguments = json.loads(raw) if raw.strip() else {}
    except (ValueError, RecursionError) as exc:
        print(f"arguments are not valid JSON: {exc}", file=stderr)
        return 2
    if not isinstance(arguments, dict):
        print("arguments must be a JSON object", file=stderr)
        return 2

    reply = handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                    "params": {"name": name, "arguments": arguments}})
    if "error" in reply:
        print(reply["error"]["message"], file=stderr)
        return 2
    result = reply["result"]
    for part in result["content"]:
        if part.get("type") == "image":
            # A picture has no text; print it whole, as a data: URI a
            # browser or a script can use, rather than drop it.
            print(f"data:{part['mimeType']};base64,{part['data']}", file=stdout)
        else:
            print(_whole_characters(part["text"]), file=stdout)
    return 1 if result.get("isError") else 0


def _edit_table() -> dict:
    """What qet_edit's operations take, for the other server's version of it."""
    return {
        "ops": OPS, "defaults": OP_DEFAULTS, "text_format": TEXT_FORMAT,
        "lists": {
            "align_edges": ALIGN_EDGES, "autonum_kinds": AUTONUM_KINDS,
            "conductor_default_properties": CONDUCTOR_DEFAULT_PROPERTIES,
            "conductor_properties": CONDUCTOR_PROPERTIES,
            "conductor_scopes": CONDUCTOR_SCOPES, "conductor_uuid_ops": CONDUCTOR_UUID_OPS,
            "distribute_axes": DISTRIBUTE_AXES,
            "element_text_properties": ELEMENT_TEXT_PROPERTIES,
            "element_text_sources": ELEMENT_TEXT_SOURCES,
            "folio_border_properties": FOLIO_BORDER_PROPERTIES,
            "folio_making_ops": FOLIO_MAKING_OPS, "folio_presets": FOLIO_PRESETS,
            "folio_properties": FOLIO_PROPERTIES, "place_sides": PLACE_SIDES,
            "route_modes": ROUTE_MODES, "search_replace_kinds": SEARCH_REPLACE_KINDS,
            "shape_properties": SHAPE_PROPERTIES, "shapes": SHAPES,
            "standard_folio_variables": sorted(STANDARD_FOLIO_VARIABLES),
            "text_aligns": TEXT_ALIGNS},
        "limits": {
            "cell_text_clear": CELL_TEXT_CLEAR, "frame_line_pitch": FRAME_LINE_PITCH,
            "frame_text_gap": FRAME_TEXT_GAP, "frame_text_height": FRAME_TEXT_HEIGHT,
            "grid": LAYOUT_GRID, "route_group": ROUTE_GROUP_MAX,
            "table_cells": TABLE_CELLS_MAX, "text_margin": TEXT_MARGIN}}


def _layout_table() -> dict:
    """What qet_layout_check goes by, for the other server's version of it:
    "script" hands each folio it has read to a function emit()."""
    return {
        "script": _LAYOUT_JS, "rules": LAYOUT_RULES, "styles": LAYOUT_STYLES,
        "numbers": {
            "grid": LAYOUT_GRID, "text_gap": LAYOUT_TEXT_GAP, "margin": LAYOUT_MARGIN,
            "parallel": LAYOUT_PARALLEL, "parallel_run": LAYOUT_PARALLEL_RUN,
            "parallel_other": LAYOUT_PARALLEL_OTHER, "scale_ratio": LAYOUT_SCALE_RATIO,
            "route_group": ROUTE_GROUP_MAX, "slack": SLACK,
            "border_margin": BORDER_MARGIN, "border_header": BORDER_HEADER,
            "text_pad": TEXT_PAD, "text_char_w": TEXT_CHAR_W_MIN, "text_line_h": TEXT_LINE_H,
            "text_glyph_h": TEXT_GLYPH_H, "shape_pad": SHAPE_PAD,
            "shape_line_pen": SHAPE_LINE_PEN, "symbol_text_pad": SYMBOL_TEXT_PAD,
            "symbol_body_pad": SYMBOL_BODY_PAD, "line_reach": TEXT_LINE_REACH,
            "line_cross": TEXT_LINE_CROSS}}


def describe() -> str:
    """misc/qet-mcp/tools.json: what "qelectrotech --mcp", the server inside
    QElectroTech, says about itself and its tools. Written from here so that
    the two cannot differ:

        python3 qet_mcp.py --describe > tools.json
    """
    return json.dumps({"version": SERVER_VERSION, "protocol": DEFAULT_PROTOCOL,
                       "instructions": SERVER_INSTRUCTIONS,
                       "script_header": SCRIPT_HEADER_HELP,
                       "edit": _edit_table(),
                       "layout": _layout_table(),
                       "checks": [{"name": n, **c} for n, c in CHECKS.items()],
                       "tools": [_public(t) for t in TOOLS]},
                      indent=1, ensure_ascii=False) + "\n"


def main() -> int:
    _use_utf8(sys.stdin, sys.stdout, sys.stderr)
    if sys.argv[1:] == ["--describe"]:
        # bytes: no carriage returns on Windows
        sys.stdout.buffer.write(describe().encode("utf-8"))
        return 0
    if len(sys.argv) > 1 and sys.argv[1] in ("--list", "-l"):
        for t in TOOLS:
            print(f"{t['name']}\n    {t['description']}\n")
        return 0
    if len(sys.argv) > 1 and sys.argv[1] == "--call":
        return call_once(sys.argv[2:])
    serve()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
