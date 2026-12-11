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
"""Recognition of the elements on a page read by pdf_reader.

    python symbol_match.py <file.pdf> <folder> --elements <collection>
                           [--elements <other collection>] [--cache <file>]
                           [--pages 1,3-5]

writes <name>_pNN_symbols.json (elements, elements of the project only,
paths left over, open questions) and <name>_pNN_symbols.svg, the page
coloured by how each element was found.

QElectroTech paints an element below a cm that places it: position,
rotation and mirror are in that matrix, and below its inverse the paths
are those of the definition, as symbol_index draws them. So:

1. exact: the paths of a group (same CTM) brought back to the
   element's coordinates, keyed like the index, looked up;
2. tolerance: groups without an exact key, compared on samples with the
   definitions of about the same size (an element drawn from an older
   or edited definition);
3. fallback: what Qt has written below the page matrix itself (filled
   rectangles, and strokes it turns into filled outlines): parts of an
   element found above join it; elements made of plain rectangles are
   found as whole rectangles in their 8 orientations;
4. anything else that looks like a symbol becomes an element of the
   project only, made of its own paths, and an open question.

Every path of the page ends up in exactly one place: an element, an
element of the project only, or left over (frame, title block, wires
and other lines for the next step); PageSymbols.balance() adds them up.
"""

import json
import math
import re
import os
import sys

import frame as F
import pdf_reader as R
import symbol_index as SI

KEY_DIGITS = 4
TOLERANCE_MEAN = 0.25        # px: mean distance between drawing and definition
TOLERANCE_COVER = 0.97       # share of samples within COVER_DIST on both sides
COVER_DIST = 1.0             # px
CLUSTER_GAP = 3.0            # px between two paths of one baked element
MAX_LOCAL = 3000.0           # px: farther from its origin a group is no symbol


def _key(m):
    return tuple(round(v, KEY_DIGITS) for v in m)


def _map_subpaths(m, subpaths):
    """PathItem subpaths through matrix @p m, as symbol_index subpaths."""
    out = []
    for sp in subpaths:
        segs = []
        for seg in sp.segments:
            segs.append((seg[0],) + tuple(R.apply(m, *p) for p in seg[1:]))
        out.append([R.apply(m, *sp.start), segs, sp.closed])
    return out


def placement(ctm, to_scene):
    """(rotation in degrees 0/90/180/270, mirrored) of an item painted
    under @p ctm, as QElectroTech's orientation and horizontal mirror."""
    a, b, c, d = R.mul(ctm, to_scene)[:4]
    if a * d - b * c < 0:
        theta = math.degrees(math.atan2(-c, d))
        mirrored = True
    else:
        theta = math.degrees(math.atan2(b, a))
        mirrored = False
    return int(round(theta / 90.0)) % 4 * 90, mirrored


def canonical(orientation, mirror):
    """QElectroTech's orientation (0..3) and mirror attribute as (degrees,
    horizontal mirror): a vertical mirror is a horizontal one turned by
    180 degrees, both mirrors a turn by 180."""
    deg = (int(orientation or 0) % 4) * 90
    if mirror == "vertical":
        return (deg + 180) % 360, True
    if mirror == "both":
        return (deg + 180) % 360, False
    return deg, mirror == "horizontal"


class Match:
    """One element found on the page.

    method      "exact", "tolerance", "fallback" or "project"
    candidates  record numbers of the index that draw it (one drawing,
                several definitions possible); empty for "project"
    position    scene coordinates of the hotspot
    rotation    0, 90, 180 or 270; mirrored: horizontal mirror
    score       0 for exact, else the mean distance in px
    paths       the PathItems used; texts: texts drawn inside it
    local       for "project": its paths in its own coordinates
    """
    __slots__ = ("method", "candidates", "position", "rotation", "mirrored",
                 "score", "paths", "texts", "local", "note")

    def __init__(self, **kw):
        for k in self.__slots__:
            setattr(self, k, kw.get(k))


class PageSymbols:
    def __init__(self):
        self.elements = []          # Match: exact, tolerance, fallback
        self.project = []           # Match: elements of the project only
        self.left = {"frame": [], "titleblock": [], "wires": [], "shapes": [],
                     "text_backgrounds": [], "text_frames": [], "conductor_marks": [],
                     "references": [], "other": []}
        self.reference_texts = []   # TextItems of the cross references left out
        self.questions = []
        self.total = 0

    def balance(self):
        used = sum(len(m.paths) for m in self.elements)
        project = sum(len(m.paths) for m in self.project)
        left = {k: len(v) for k, v in self.left.items()}
        return {"total": self.total, "elements": used, "project": project,
                "left": left, "adds_up": used + project + sum(left.values()) == self.total}


# ---------------------------------------------------------------------------
# comparison on samples

class _Grid:
    def __init__(self, points, cell=1.0):
        self.cell = cell
        self.cells = {}
        for p in points:
            self.cells.setdefault((int(math.floor(p[0] / cell)), int(math.floor(p[1] / cell))), []).append(p)

    def nearest(self, p, limit=3.0):
        cx, cy = int(math.floor(p[0] / self.cell)), int(math.floor(p[1] / self.cell))
        r = int(math.ceil(limit / self.cell))
        best = limit
        for i in range(cx - r, cx + r + 1):
            for j in range(cy - r, cy + r + 1):
                for q in self.cells.get((i, j), ()):
                    d = math.hypot(p[0] - q[0], p[1] - q[1])
                    if d < best:
                        best = d
        return best


def compare(a, b, grid_b=None, limit=3.0):
    """(mean distance, share within COVER_DIST), the worse of both
    directions, between two sample sets."""
    if not a or not b:
        return limit, 0.0
    grid_b = grid_b or _Grid(b)
    grid_a = _Grid(a)
    worst_mean, worst_cover = 0.0, 1.0
    for pts, grid in ((a, grid_b), (b, grid_a)):
        step = max(1, len(pts) // 400)
        sub = pts[::step]
        ds = [grid.nearest(p, limit) for p in sub]
        mean = sum(ds) / len(ds)
        cover = sum(1 for d in ds if d <= COVER_DIST) / len(ds)
        worst_mean = max(worst_mean, mean)
        worst_cover = min(worst_cover, cover)
    return worst_mean, worst_cover


VARIANTS = [(rot, mir) for mir in (False, True) for rot in (0, 90, 180, 270)]


def _variant(points, rot, mirrored):
    """The points of a definition as the element shows them: mirrored
    about its vertical axis first, then turned clockwise (y down)."""
    out = []
    c, s = {0: (1, 0), 90: (0, 1), 180: (-1, 0), 270: (0, -1)}[rot]
    for x, y in points:
        if mirrored:
            x = -x
        out.append((x * c - y * s, x * s + y * c))
    return out


# ---------------------------------------------------------------------------
# the page


class Matcher:
    def __init__(self, index):
        self.index = index
        recs = index.records
        self._by_size = sorted(
            (i for i, r in enumerate(recs) if r["bbox"]),
            key=lambda i: recs[i]["bbox"][2] - recs[i]["bbox"][0])

    # -- candidates by size
    def _sized(self, w, h, slack):
        recs = self.index.records
        out = []
        for i in self._by_size:
            b = recs[i]["bbox"]
            bw, bh = b[2] - b[0], b[3] - b[1]
            if bw > w + slack:
                break
            if abs(bw - w) <= slack and abs(bh - h) <= slack:
                out.append(i)
        return out

    def _by_texts(self, candidates, strings):
        """The candidates whose static texts are drawn, best first."""
        def hits(i):
            wanted = [t["text"].strip() for t in self.index.records[i]["texts"] if t["text"].strip()]
            if not wanted:
                return 0, 0
            found = sum(1 for w in wanted if any(w in s for s in strings))
            return found, len(wanted)
        scored = [(hits(i), i) for i in candidates]
        # every static text of the definition must be on the page
        full = [i for (f, n), i in scored if f == n]
        if not full:
            return candidates
        best = max(f for (f, n), i in scored if f == n)
        return [i for (f, n), i in scored if f == n and f == best]

    def match_local(self, subpaths, strings=()):
        """(method, candidates, score) for paths in an element's own
        coordinates."""
        tokens = SI.segment_tokens(subpaths)
        if tokens:
            found = self.index.by_exact.get(SI.tokens_key(tokens))
            if found:
                return "exact", self._by_texts(found, strings), 0.0
        samples = SI.samples_of(subpaths)
        box = SI.bbox_of(samples)
        if not box:
            return None, [], None
        w, h = box[2] - box[0], box[3] - box[1]
        slack = max(2.0, 0.1 * max(w, h))
        grid = _Grid(samples)
        best = (TOLERANCE_MEAN, None)
        ties = []
        for i in self._sized(w, h, slack):
            b = self.index.records[i]["bbox"]
            if abs(b[0] - box[0]) > slack or abs(b[1] - box[1]) > slack:
                continue
            mean, cover = compare(self.index.samples(i), samples, grid)
            if cover < TOLERANCE_COVER or mean > TOLERANCE_MEAN:
                continue
            if mean < best[0] - 1e-6:
                best, ties = (mean, i), [i]
            elif abs(mean - best[0]) <= 1e-6:
                ties.append(i)
        if best[1] is None:
            return None, [], None
        group = set()
        for i in ties:
            group.update(self.index.group_of(i))
        return "tolerance", self._by_texts(sorted(group), strings), best[0]

    # -- one page
    def page(self, content, fr=None):
        fr = fr or F.detect(content)
        out = PageSymbols()
        out.total = len(content.paths)
        if fr.to_scene is None:
            out.left["other"] = list(content.paths)
            out.questions.append("no frame found: the page was not searched for symbols")
            return out
        scene_key = _key(fr.to_page)
        base_key = _key(content.base_ctm) if content.base_ctm else None
        groups = {}
        order = []
        for p in content.paths:
            k = _key(p.ctm)
            if k not in groups:
                groups[k] = []
                order.append(k)
            groups[k].append(p)
        first_index = sorted((groups[k][0].index, k) for k in order)
        next_start = {k: (first_index[i + 1][0] if i + 1 < len(first_index) else 1 << 30)
                      for i, (_, k) in enumerate(first_index)}
        tb = fr.titleblock
        # a text drawn right after a path of the scene is a conductor's
        # (ConductorTextItem, painted after its conductor), whatever
        # element's paths come before and after it
        self._wire_texts = set()
        last = None
        items = sorted([(p.index, 0, p) for p in content.paths]
                       + [(t.index, 1, t) for t in content.texts], key=lambda x: (x[0], x[1]))
        for _, kind, item in items:
            if kind == 0:
                last = _key(item.ctm)
            elif last == scene_key:
                self._wire_texts.add(id(item))
        # what Qt wrote in page coordinates: parts of elements found below
        # are taken from it, the rest goes to the fallback
        self._baked = [p for p in groups.get(base_key, [])] if base_key in groups else []
        for k in order:
            paths = groups[k]
            if k == scene_key:
                self._scene_level(paths, fr, out)
                continue
            if k == base_key:
                continue
            boxes = [self._scene_box(fr, p) for p in paths]
            if tb and all(_inside(b, tb, 1.0) for b in boxes):
                out.left["titleblock"].extend(paths)
                continue
            self._element_group(paths, content, next_start[k], fr, out)
        if self._baked:
            self._fallback(self._baked, fr, out)
        self._baked = []
        return out

    def _element_group(self, paths, content, next_start, fr, out):
        """Paths drawn under one transform of their own: one element, or
        several placed at the same spot, or a conductor or shape that
        was moved as a whole."""
        ctm = paths[0].ctm
        try:
            back = R.inverse(ctm)
        except R.PdfError:
            out.left["other"].extend(paths)
            return
        local = []
        for p in paths:
            local.extend(_map_subpaths(back, p.subpaths))
        lb = SI.bbox_of([q for sp in local for s in sp[1] for q in s[1:]] + [sp[0] for sp in local])
        if lb is None or max(abs(v) for v in lb) > MAX_LOCAL:
            out.left["other"].extend(paths)
            return
        rot, mir = placement(ctm, fr.to_scene)
        pos = fr.origin_of(ctm)

        def texts_of(first, end):
            return [t for t in content.texts if first <= t.index < end and _related(t.ctm, ctm)
                    and id(t) not in self._wire_texts]

        def add(method, cands, score, members, texts, local=None):
            m = Match(method=method, candidates=cands, position=pos, rotation=rot, mirrored=mir,
                      score=score, paths=members, texts=texts, local=local)
            (out.project if method == "project" else out.elements).append(m)

        texts = texts_of(paths[0].index, next_start)
        strings = [t.text or "" for t in texts]
        if (texts and all(p.fill and not p.stroke and len(p.subpaths) == 1 and p.subpaths[0].is_rect
                          for p in paths)
                and any(t.index == paths[-1].index + 1 and t.ctm == ctm for t in texts)):
            # the background of a text drawn right after it: texts are PR 2's
            out.left["text_backgrounds"].extend(paths)
            return
        tokens = SI.segment_tokens(local)
        found = tokens and self.index.by_exact.get(SI.tokens_key(tokens))
        xrefs = sum(1 for t in texts if XREF.match((t.text or "").strip()))
        # a cross reference's table lists several positions, starts at its
        # origin and runs right and down (a folio report arrow shows one
        # position, a coil's hotspot lies within its drawing); or it is
        # placed at a fraction of a pixel, which an element never is
        if not found and (xrefs >= 2 and lb[0] >= -0.5 and lb[1] >= -0.5
                          or xrefs and any(abs(v - round(v)) > 1e-3 for v in pos)):
            # the contacts and positions a master element shows, placed
            # below it at a fraction of a pixel: PR 3's
            out.left["references"].extend(paths)
            out.reference_texts.extend(texts)
            return
        if not found:
            # parts Qt wrote in page coordinates (filled rectangles, outlines)
            extra, more = self._baked_inside(paths, back, fr)
            if extra:
                tk = SI.segment_tokens(local + more)
                hit = self.index.by_exact.get(SI.tokens_key(tk))
                if hit:
                    taken = set(map(id, extra))
                    self._baked = [p for p in self._baked if id(p) not in taken]
                    add("exact", self._by_texts(hit, strings), 0.0, paths + extra, texts)
                    return
        if found:
            add("exact", self._by_texts(found, strings), 0.0, paths, texts)
            return
        kind = _decoration(paths, local, texts)
        if kind:
            # a frame of a text or the mark of a conductor: PR 2's
            out.left[kind].extend(paths)
            return
        if _wire_like(local):
            # a conductor moved as a whole has a position of its own
            out.left["wires"].extend(paths)
            return
        if (fr.border and (lb[2] - lb[0] > 0.6 * fr.border[2] or lb[3] - lb[1] > 0.6 * fr.border[3])
                and lb[0] >= -0.5 and lb[1] >= -0.5):
            # a generated table: large, drawn from its origin right and down
            # (a large element has its hotspot within its drawing)
            out.left["other"].extend(paths)
            return
        # elements placed at the same spot share their transform: the
        # runs of paths between their texts are split only when every run
        # then belongs to an element of the collection
        runs = []
        for p in paths:
            if runs and p.index == runs[-1][-1].index + 1:
                runs[-1].append(p)
            else:
                runs.append([p])
        parts = self._split(runs, back) if 1 < len(runs) <= 40 else None
        if parts:
            for i, j, hit in parts:
                members = [p for r in runs[i:j] for p in r]
                end = runs[j][0].index if j < len(runs) else next_start
                tx = texts_of(members[0].index, end)
                add("exact", self._by_texts(hit, [t.text or "" for t in tx]), 0.0, members, tx)
            return
        # the same drawing several times under one transform: elements
        # placed at the same point. Different drawings together are not
        # split (a cover found that way also fits an element the collection
        # lacks; on the examples all were wrong): the group stays the
        # project's own, with the question below
        hit = self.index.repeated(SI.token_ids(tokens)) if tokens else None
        if hit:
            key, k = hit
            for n in range(k):
                add("exact", self._by_texts(self.index.by_exact[key], strings), 0.0,
                    paths if n == 0 else [], texts if n == 0 else [])
                out.elements[-1].note = f"one of {k} elements at the same place"
            return
        rest = paths
        method, cands, score = self.match_local(local, strings)
        if method:
            add(method, cands, score, rest, texts)
        elif _far(local):
            # drawn away from its own origin: a shape of the folio, not a symbol
            out.left["shapes"].extend(rest)
        else:
            add("project", [], None, rest, texts, local)
            out.questions.append(
                f"symbol at ({pos[0]:.0f}, {pos[1]:.0f}) matches no element of the "
                f"collection: kept as an element of the project only ({len(rest)} paths"
                + ("; it may be several elements placed at the same point" if len(runs) > 1
                   else "") + ")")

    def _baked_inside(self, paths, back, fr):
        """The paths written in page coordinates that lie within the
        drawing of @p paths, and their rectangles in its coordinates (a
        filled rectangle and the outline of the same rectangle once)."""
        if not self._baked:
            return [], []
        boxes = [self._scene_box(fr, p) for p in paths]
        box = (min(b[0] for b in boxes) - 1.5, min(b[1] for b in boxes) - 1.5,
               max(b[2] for b in boxes) + 1.5, max(b[3] for b in boxes) + 1.5)
        extra, rects = [], {}
        for p in self._baked:
            b = self._scene_box(fr, p)
            if not (b[0] >= box[0] and b[1] >= box[1] and b[2] <= box[2] and b[3] <= box[3]):
                continue
            r = _filled_rect(fr, p) or _outline_rect(fr, p)
            if r is None:
                continue
            extra.append(p)
            rects[_rk(r)] = r
        to_local = R.mul(fr.to_page, back)
        more = []
        for x, y, w, h in rects.values():
            pts = [R.apply(to_local, *q) for q in ((x, y), (x + w, y), (x + w, y + h), (x, y + h))]
            more.append([pts[0], [("L", pts[i], pts[(i + 1) % 4]) for i in range(4)], True])
        return extra, more

    def _split(self, runs, back):
        """[(first run, end run, records)] covering all @p runs with
        exact matches, longest first; None when some run is left."""
        out = []
        i = 0
        while i < len(runs):
            for j in range(len(runs) - (1 if i == 0 else 0), i, -1):
                sub = []
                for r in runs[i:j]:
                    for p in r:
                        sub.extend(_map_subpaths(back, p.subpaths))
                tk = SI.segment_tokens(sub)
                hit = tk and self.index.by_exact.get(SI.tokens_key(tk))
                if hit:
                    out.append((i, j, hit))
                    i = j
                    break
            else:
                return None
        return out

    @staticmethod
    def _scene_box(fr, p):
        b = p.bbox()
        x0, y0 = fr.scene(b[0], b[1])
        x1, y1 = fr.scene(b[2], b[3])
        return (min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1))

    def _scene_level(self, paths, fr, out):
        """Painted at scene level: the border and header cells, the
        background, the wires (and junction dots), free lines."""
        border = fr.border
        for p in paths:
            b = self._scene_box(fr, p)
            on_frame = border and (
                (_near(b[0], border[0]) and _near(b[1], border[1]))
                or (abs(b[1] - border[1]) < 0.05 and b[3] - b[1] <= (fr.col_header_height or 0) + 0.05)
                or (abs(b[0] - border[0]) < 0.05 and b[2] - b[0] <= (fr.row_header_width or 0) + 0.05))
            (out.left["frame"] if on_frame else out.left["wires"]).append(p)

    def _rect_elements(self, paths, fr, out):
        """Elements made of plain rectangles that Qt wrote below the page
        matrix: each filled rectangle is there as itself, each outline
        as the area between two rectangles half a pen width apart. A
        definition is placed where all its rectangles are found, in one
        of its 8 orientations. Returns the paths not used."""
        fills, outlines = {}, {}
        for p in paths:
            r = _filled_rect(fr, p)
            if r:
                fills.setdefault(_rk(r), []).append(p)
                continue
            r = _outline_rect(fr, p)
            if r:
                outlines.setdefault(_rk(r), []).append(p)
        if not fills and not outlines:
            return paths
        by_size = {}
        for table in (fills, outlines):
            for k in table:
                by_size.setdefault((k[2], k[3]), set()).add(k)
        hits = []
        recs = self.index.records
        if not hasattr(self, "_rect_defs"):
            self._rect_defs = sorted((i for i, r in enumerate(recs) if r.get("rect_only") and len(r["rects"]) >= 2),
                                     key=lambda i: -len(recs[i]["rects"]))
        for i in self._rect_defs:
            for rot, mir in VARIANTS:
                rects = [_turn_rect(r, rot, mir) for r in recs[i]["rects"]]
                ax, ay, aw, ah, afill = rects[0]
                for k in by_size.get((_r1(aw), _r1(ah)), ()):
                    tx, ty = k[0] / 10 - ax, k[1] / 10 - ay
                    used = []
                    for x, y, w, h, filled in rects:
                        key = _rk((x + tx, y + ty, w, h))
                        got = (fills if filled else outlines).get(key) or outlines.get(key) or fills.get(key)
                        if not got:
                            break
                        used.append(key)
                    else:
                        hits.append((len(rects), i, rot, mir, (round(tx, 2), round(ty, 2)), used))
        taken = set()
        placed = set()
        for n, i, rot, mir, pos, used in sorted(hits, key=lambda h: -h[0]):
            # an element placed twice at the same spot drew every rectangle
            # twice: each copy takes one fill and one outline per rectangle
            while True:
                members = []
                for key in dict.fromkeys(used):
                    got = [p for p in fills.get(key, []) if id(p) not in taken][:1]
                    got += [p for p in outlines.get(key, []) if id(p) not in taken][:1]
                    if not got:
                        break
                    members += got
                    taken.update(id(p) for p in got)
                else:
                    drawing = recs[i]["exact"]
                    out.elements.append(Match(method="fallback",
                                              candidates=list(self.index.group_of(i)),
                                              position=pos, rotation=rot, mirrored=mir, score=0.0,
                                              paths=members, texts=[], note="rectangles"))
                    placed.add((drawing, pos))
                    continue
                taken.difference_update(id(p) for p in members)
                break
        return [p for p in paths if id(p) not in taken]

    def _fallback(self, paths, fr, out):
        paths = self._rect_elements(paths, fr, out)
        clusters = []
        for p in sorted(paths, key=lambda p: p.index):
            b = self._scene_box(fr, p)
            if clusters and _touch(clusters[-1][1], b, CLUSTER_GAP):
                c = clusters[-1]
                c[0].append(p)
                c[1] = (min(c[1][0], b[0]), min(c[1][1], b[1]), max(c[1][2], b[2]), max(c[1][3], b[3]))
            else:
                clusters.append([[p], b])
        for members, box in clusters:
            if fr.titleblock and _inside(box, fr.titleblock, 1.0):
                out.left["titleblock"].extend(members)
                continue
            if fr.border and box[2] - box[0] > fr.border[2] * 0.6:
                out.left["other"].extend(members)
                continue
            subpaths = []
            for p in members:
                subpaths.extend(_map_subpaths(fr.to_scene, p.subpaths))
            if subpaths and all(_is_junction(sp) for sp in subpaths):
                # junction dots Qt wrote in page coordinates
                out.left["wires"].extend(members)
                continue
            # a comparison on samples found nothing right on the examples
            # and one false element: such a group stays the project's own
            pos = (box[0], box[1])
            local = [[(sp[0][0] - pos[0], sp[0][1] - pos[1]),
                      [(s[0],) + tuple((q[0] - pos[0], q[1] - pos[1]) for q in s[1:]) for s in sp[1]],
                      sp[2]] for sp in subpaths]
            out.project.append(Match(method="project", candidates=[], position=pos, rotation=0,
                                     mirrored=False, score=None, paths=members, texts=[],
                                     local=local, note="drawn without a transform of its own"))
            out.questions.append(
                f"shape at ({pos[0]:.0f}, {pos[1]:.0f}), written by Qt without the element's "
                f"transform, matches no element: kept as an element of the project only")


# a position as cross references write it by default: folio-row column
XREF = re.compile(r"^\d+-[A-Z]{1,2}\d+$")
WIRE_FAR = 30.0              # px: a symbol's hotspot lies on or near its drawing


def _is_junction(sp):
    """A junction dot: four curves about 3 px across (filled, so Qt
    need not close the path)."""
    if len(sp[1]) != 4 or any(s[0] != "C" for s in sp[1]):
        return False
    b = SI.bbox_of([p for s in sp[1] for p in s[1:]])
    return 2.5 <= b[2] - b[0] <= 3.5 * 4 and abs((b[2] - b[0]) - (b[3] - b[1])) < 0.1


def _wire_like(local):
    """Paths in their own coordinates that look like conductors: only
    horizontal and vertical lines and junction dots, far from the origin
    a symbol would have on or next to its drawing."""
    pts = []
    dots = 0
    for sp in local:
        if _is_junction(sp):
            dots += 1
            continue
        for seg in sp[1]:
            if seg[0] != "L":
                return False
            (x0, y0), (x1, y1) = seg[1], seg[2]
            if abs(x0 - x1) > 1e-3 and abs(y0 - y1) > 1e-3:
                return False
            pts += [seg[1], seg[2]]
        pts.append(sp[0])
    if not pts:
        return dots > 0
    return _far(local)


def _decoration(paths, local, texts):
    """"text_frames" for the frame QElectroTech draws round a text with
    frame="true" (a rectangle with rounded corners, nothing else),
    "conductor_marks" for a conductor's definition mark in its standard
    drawing (ConductorDefinitionMark::paint: a stroke from (-4, 4) to
    (4, -4) below the mark's own transform, with the wire's colour and
    section as texts), else None. Called only when no definition draws
    it. A mark drawn with a customised style (definition_mark_style) has
    shapes of the user's choice and is not told apart here."""
    if len(local) != 1:
        return None
    sp = local[0]
    kinds = [s[0] for s in sp[1]]
    if kinds.count("L") == 4 and kinds.count("C") == 4 and not any(p.fill for p in paths):
        return "text_frames"
    if kinds == ["L"] and texts and not any(p.fill for p in paths):
        (x1, y1), (x2, y2) = sp[1][0][1], sp[1][0][2]
        if all(abs(abs(v) - 4) < 0.01 for v in (x1, y1, x2, y2)) and x1 * y1 < 0 and x2 * y2 < 0:
            return "conductor_marks"
    return None


def _far(local):
    """True when no point of the drawing comes near the origin."""
    pts = [q for sp in local for s in sp[1] for q in s[1:]] + [sp[0] for sp in local]
    b = SI.bbox_of(pts)
    dx = max(b[0], -b[2], 0)
    dy = max(b[1], -b[3], 0)
    return math.hypot(dx, dy) > WIRE_FAR


def _r1(v):
    return int(math.floor(v * 10 + 0.5))


def _rk(r):
    return (_r1(r[0]), _r1(r[1]), _r1(r[2]), _r1(r[3]))


def _filled_rect(fr, p):
    """The scene rectangle of a filled path made of one rectangle."""
    if not p.fill or len(p.subpaths) != 1:
        return None
    sp = p.subpaths[0]
    if not (sp.is_rect or (len(sp.segments) in (4, 5) and all(s[0] == "L" for s in sp.segments))):
        return None
    pts = [fr.scene(*q) for s in sp.segments for q in s[1:]]
    if any(abs(a[0] - b[0]) > 1e-3 and abs(a[1] - b[1]) > 1e-3 for a, b in zip(pts, pts[1:])):
        return None
    b = SI.bbox_of(pts)
    return (b[0], b[1], b[2] - b[0], b[3] - b[1])


def _outline_rect(fr, p):
    """The rectangle of a stroke Qt has turned into a filled outline:
    two nested rectangular subpaths."""
    if not p.fill or len(p.subpaths) != 2:
        return None
    boxes = []
    for sp in p.subpaths:
        pts = [fr.scene(*q) for s in sp.segments for q in s[1:]] + [fr.scene(*sp.start)]
        if any(s[0] != "L" for s in sp.segments):
            return None
        boxes.append(SI.bbox_of(pts))
    (a, b) = sorted(boxes, key=lambda b: b[0])
    if not (b[0] >= a[0] and b[2] <= a[2] and b[1] >= a[1] and b[3] <= a[3]):
        return None
    # Qt's outline of a rectangle stroked with square ends: the outer
    # subpath lies half a pen width out, the inner one touches the
    # rectangle at its corners, so its bounding box is the rectangle
    if abs((b[0] - a[0]) - (a[3] - b[3])) > 0.05 or abs((b[1] - a[1]) - (a[2] - b[2])) > 0.05:
        return None
    return (b[0], b[1], b[2] - b[0], b[3] - b[1])


def _turn_rect(r, rot, mirrored):
    x, y, w, h, filled = r
    pts = _variant([(x, y), (x + w, y + h)], rot, mirrored)
    b = SI.bbox_of(pts)
    return (b[0], b[1], b[2] - b[0], b[3] - b[1], filled)


def _near(a, b, tol=0.5):
    return abs(a - b) <= tol


def _inside(b, rect, tol):
    x, y, w, h = rect
    return b[0] >= x - tol and b[1] >= y - tol and b[2] <= x + w + tol and b[3] <= y + h + tol


def _touch(a, b, gap):
    return not (b[0] > a[2] + gap or b[2] < a[0] - gap or b[1] > a[3] + gap or b[3] < a[1] - gap)


def _related(text_ctm, ctm):
    """True when a text drawn under @p text_ctm is placed by the element
    drawn under @p ctm: the same scale, only moved and turned."""
    try:
        rel = R.mul(text_ctm, R.inverse(ctm))
    except R.PdfError:
        return False
    return abs(abs(rel[0] * rel[3] - rel[1] * rel[2]) - 1) < 0.01


# ---------------------------------------------------------------------------
# debugging output

COLOURS = {"exact": "#1a7f37", "tolerance": "#bf8700", "fallback": "#0969da",
           "project": "#cf222e"}
LEFT_COLOUR = "#b0b0b0"


def page_json(index, ps):
    def label(m):
        return [index.records[i]["path"] for i in m.candidates]

    def item(m):
        return {"method": m.method, "candidates": label(m),
                "position": [round(m.position[0], 3), round(m.position[1], 3)],
                "rotation": m.rotation, "mirrored": m.mirrored,
                "score": None if m.score is None else round(m.score, 4),
                "paths": [p.index for p in m.paths],
                "texts": [t.text for t in m.texts], "note": m.note}
    return {"elements": [item(m) for m in ps.elements],
            "project": [item(m) for m in ps.project],
            "left": {k: [p.index for p in v] for k, v in ps.left.items()},
            "balance": ps.balance(), "questions": ps.questions}


def page_svg(index, ps, fr, texts=()):
    x, y, w, h = fr.folio or fr.border
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{x:g} {y:g} {w:g} {h:g}" '
           f'width="{w:g}" height="{h:g}" font-family="sans-serif">',
           f'<rect x="{x:g}" y="{y:g}" width="{w:g}" height="{h:g}" fill="white"/>']

    def path_d(p):
        parts = []
        for sp in _map_subpaths(fr.to_scene, p.subpaths):
            parts.append(f"M{sp[0][0]:.2f} {sp[0][1]:.2f}")
            for seg in sp[1]:
                pts = seg[2:] if seg[0] == "C" else seg[2:]
                parts.append(seg[0] + " ".join(f"{q[0]:.2f} {q[1]:.2f}" for q in pts))
            if sp[2]:
                parts.append("Z")
        return " ".join(parts)

    for k, paths in ps.left.items():
        for p in paths:
            out.append(f'<path d="{path_d(p)}" fill="none" stroke="{LEFT_COLOUR}" stroke-width="0.6"/>')
    for t in texts:
        if t.text:
            tx, ty = fr.scene(*t.origin)
            out.append(f'<text x="{tx:.1f}" y="{ty:.1f}" font-size="5" fill="#999">'
                       f'{_xml(t.text)}</text>')
    for m in ps.elements + ps.project:
        c = COLOURS[m.method]
        for p in m.paths:
            out.append(f'<path d="{path_d(p)}" fill="none" stroke="{c}" stroke-width="1"/>')
        name = index.records[m.candidates[0]]["path"].rsplit("/", 1)[-1] if m.candidates else "project only"
        more = f" +{len(m.candidates) - 1}" if len(m.candidates) > 1 else ""
        px, py = m.position
        out.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="1.5" fill="{c}"/>')
        out.append(f'<text x="{px + 2:.1f}" y="{py - 2:.1f}" font-size="6" fill="{c}">'
                   f'{_xml(name)}{more} {m.rotation}{"m" if m.mirrored else ""}</text>')
    lx, ly = x + 10, y + h - 10
    for i, (k, c) in enumerate(COLOURS.items()):
        out.append(f'<text x="{lx + i * 90:g}" y="{ly:g}" font-size="10" fill="{c}">{k}</text>')
    out.append(f'<text x="{lx + 4 * 90:g}" y="{ly:g}" font-size="10" fill="{LEFT_COLOUR}">left over</text>')
    out.append("</svg>")
    return "\n".join(out)


def _xml(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def main(argv):
    import pdf_dump
    opts = {"--elements": [], "--cache": [], "--pages": []}
    rest = []
    i = 0
    while i < len(argv):
        if argv[i] in opts and i + 1 < len(argv):
            opts[argv[i]].append(argv[i + 1])
            i += 2
        else:
            rest.append(argv[i])
            i += 1
    if len(rest) < 2 or not opts["--elements"]:
        print(__doc__.strip().split("\n\n")[1], file=sys.stderr)
        return 2
    source, folder = rest
    roots = SI.collection_roots(opts["--elements"][0], opts["--elements"][1:])
    cache = opts["--cache"][0] if opts["--cache"] else SI.default_cache(roots)
    try:
        doc = R.PdfDocument.open(source)
        R.check_creator(doc)
    except (OSError, R.PdfError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    index, seconds, how = SI.SymbolIndex.load_or_build(roots, cache)
    print(f"index {how} in {seconds:.1f} s: {len(index.records)} definitions")
    matcher = Matcher(index)
    os.makedirs(folder, exist_ok=True)
    name = os.path.splitext(os.path.basename(source))[0]
    pages = doc.pages()
    for n in pdf_dump._page_list(opts["--pages"][0] if opts["--pages"] else None, len(pages)):
        content = pages[n].content()
        fr = F.detect(content)
        ps = matcher.page(content, fr)
        stem = os.path.join(folder, f"{name}_p{n + 1:02d}_symbols")
        with open(stem + ".json", "w", encoding="utf-8") as f:
            json.dump(page_json(index, ps), f, ensure_ascii=False, indent=1)
        if fr.to_scene is not None:
            with open(stem + ".svg", "w", encoding="utf-8") as f:
                f.write(page_svg(index, ps, fr, content.texts))
        b = ps.balance()
        by = {}
        for m in ps.elements:
            by[m.method] = by.get(m.method, 0) + 1
        print(f"page {n + 1}: {by}, {len(ps.project)} of the project only, "
              f"paths {b['total']} = {b['elements']} + {b['project']} + {sum(b['left'].values())} left")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
