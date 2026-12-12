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
"""The wires of a page read by pdf_reader, after symbol_match.

QElectroTech draws a conductor as one stroked polyline of horizontal and
vertical segments, in scene coordinates (or below a transform of its own
when it was moved as a whole), from the terminal of one element to the
terminal of another. Where conductors that start at the same terminal
part, it adds a filled dot of 3 px (or 3 x the conductor's width). A
conductor never ends on another one: two lines that cross, with or
without a dot, are joined only through the terminals at their ends.

So a wire here is such a polyline, and it becomes a conductor when each
of its ends lies on a terminal (within END_TOLERANCE):
- the terminals of the elements found in the index, placed with their
  position, rotation and mirror;
- for an element found with a tolerance (an older definition) a terminal
  within MOVED_TOLERANCE, with an open question;
- for an element of the project only, whose terminals the PDF does not
  show: a wire end that touches its drawing makes a terminal there, with
  an open question.
A polyline with an end on no terminal, and one with bends that are not
right angles or with curves, is a free shape, listed in the questions.
"""

import math
import re

import symbol_index as SI
import symbol_match as M

# How near a wire end must lie to be joined. Every join made with more
# than END_TOLERANCE is written into the open questions.
END_TOLERANCE = 0.05     # px: a wire end on a terminal of the definition found
NEAR_TOLERANCE = 1.5     # px: an element found exactly, whose definition in
                         # the collection is a newer one drawn alike: older
                         # definitions put their terminals 1 px further out
MOVED_TOLERANCE = 5.0    # px: an element found only with a tolerance (its
                         # drawing differs a little from the definition's)
TOUCH = 1.5              # px: a wire end touching the drawing of an element of
                         # the project only makes a terminal there
REACH = 6.0              # px: ... or a wire that stops this short of its
                         # drawing, going on in its direction (older SFC
                         # elements have their terminals 5 px off the drawing)
MARK_SIZE = 16.0         # px: the most a single-line mark spans
NAME_DISTANCE = 12.0     # px from a terminal to a text that names it
NAME_LENGTH = 4          # characters at most of a terminal's name (A1, 13, PE)
ORIENT = {"n": (0, -1), "e": (1, 0), "s": (0, 1), "w": (-1, 0)}


def _turn(orientation, rotation, mirrored):
    """A terminal's orientation after the element's mirror and rotation."""
    (x, y), = M._variant([ORIENT.get(orientation, (0, -1))], rotation, mirrored)
    return min(ORIENT, key=lambda k: (ORIENT[k][0] - x) ** 2 + (ORIENT[k][1] - y) ** 2)


class Terminal:
    """A terminal of a placed element: owner (the Match), number (in the
    owner's list), position in the scene, orientation in the scene, and
    the definition's own position, orientation, name and uuid."""
    __slots__ = ("owner", "number", "x", "y", "orientation", "local", "name", "uuid",
                 "deduced")

    def __init__(self, owner, number, x, y, orientation, local, name="", uuid="",
                 deduced=False):
        self.owner, self.number, self.x, self.y = owner, number, x, y
        self.orientation, self.local, self.name, self.uuid = orientation, local, name, uuid
        self.deduced = deduced


class Wire:
    """A conductor drawn on the page: its points in the scene, from end
    a to end b, its pen, and the terminals at its ends (None while
    unknown)."""
    __slots__ = ("points", "color", "width", "dashed", "path", "a", "b", "marks", "moved")

    def __init__(self, points, color, width, dashed, path):
        self.points, self.color, self.width, self.dashed = points, color, width, dashed
        self.path, self.a, self.b = path, None, None
        self.marks = []     # paths of the single-line symbols drawn on it
        self.moved = False  # drawn below a transform of its own (or a shape)


class Shape:
    """A free line, rectangle, ellipse or polyline of the folio."""
    __slots__ = ("kind", "points", "closed", "color", "width", "dashed", "fill", "path", "why")

    def __init__(self, kind, points, closed, path, why=""):
        self.kind, self.points, self.closed, self.path, self.why = kind, points, closed, path, why
        self.color = path.color if path is not None else None
        self.width = (path.width / M.R.scale_of(path.ctm) if path is not None and path.width
                      else 1.0)
        self.dashed = bool(path is not None and path.dash and path.dash[0])
        self.fill = path.fill_color if path is not None and path.fill else None


class PageWires:
    def __init__(self):
        self.terminals = {}     # id(Match) -> [Terminal]
        self.choice = {}        # id(Match) -> record number chosen among the candidates
        self.wires = []         # Wire, both ends on terminals
        self.shapes = []        # Shape
        self.junctions = []     # (x, y)
        self.questions = []

    def nets(self):
        """Lists of terminals joined by wires, each list sorted."""
        parent = {}

        def find(t):
            parent.setdefault(t, t)
            while parent[t] is not t:
                parent[t] = parent[parent[t]]
                t = parent[t]
            return t
        for w in self.wires:
            parent[find(w.a)] = find(w.b)
        groups = {}
        for t in parent:
            groups.setdefault(find(t), []).append(t)
        return list(groups.values())


def _scene_points(fr, sp):
    """A subpath of a PathItem in scene coordinates: (points, closed,
    has curves)."""
    start = fr.scene(*sp.start)
    pts, curves = [start], False
    for seg in sp.segments:
        if seg[0] == "C":
            curves = True
        pts.append(fr.scene(*seg[-1]))
    # Qt repeats points (a move to the same place, a closing line)
    clean = [pts[0]]
    for p in pts[1:]:
        if math.hypot(p[0] - clean[-1][0], p[1] - clean[-1][1]) > 1e-6:
            clean.append(p)
    return clean, sp.closed, curves




def _length(points):
    return sum(math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(points, points[1:]))


def _carrier(fr, p, lines):
    """The wire a small path is drawn across (a single-line symbol), or None."""
    pts = [fr.scene(*sp.start) for sp in p.subpaths]
    pts += [fr.scene(*seg[-1]) for sp in p.subpaths for seg in sp.segments]
    b = SI.bbox_of(pts)
    if b is None or max(b[2] - b[0], b[3] - b[1]) > MARK_SIZE:
        return None
    cx, cy = (b[0] + b[2]) / 2, (b[1] + b[3]) / 2
    best, best_d = None, MARK_SIZE / 2
    for w in lines:
        for (x1, y1), (x2, y2) in zip(w.points, w.points[1:]):
            if abs(y1 - y2) < 1e-3 and min(x1, x2) <= cx <= max(x1, x2):
                d = abs(cy - y1)
            elif abs(x1 - x2) < 1e-3 and min(y1, y2) <= cy <= max(y1, y2):
                d = abs(cx - x1)
            else:
                continue
            if d < best_d:
                best, best_d = w, d
    return best


def _orthogonal(points):
    return all(abs(a[0] - b[0]) < 1e-3 or abs(a[1] - b[1]) < 1e-3 for a, b in zip(points, points[1:]))


def _is_dot(fr, p):
    if not p.fill or len(p.subpaths) != 1:
        return None
    pts, closed, curves = _scene_points(fr, p.subpaths[0])
    if not curves:
        return None
    b = SI.bbox_of(pts)
    if 2.5 <= b[2] - b[0] <= 15 and abs((b[2] - b[0]) - (b[3] - b[1])) < 0.1:
        return ((b[0] + b[2]) / 2, (b[1] + b[3]) / 2)
    return None


def shape_of(fr, p, why=""):
    """A Shape for the PathItem @p p (its first subpath), or several for a
    path of several subpaths."""
    out = []
    for sp in p.subpaths:
        pts, closed, curves = _scene_points(fr, sp)
        if len(pts) < 2 and not curves:
            continue
        b = SI.bbox_of(pts)
        if curves and len(sp.segments) in (4, 5) and closed:
            out.append(Shape("ellipse", [(b[0], b[1]), (b[2], b[3])], True, p, why))
        elif sp.is_rect or (closed and len(pts) in (4, 5) and _orthogonal(pts + [pts[0]])
                            and len({round(x, 2) for x, _ in pts}) == 2):
            out.append(Shape("rectangle", [(b[0], b[1]), (b[2], b[3])], True, p, why))
        elif len(pts) == 2 and not closed:
            out.append(Shape("line", pts, False, p, why))
        else:
            if curves:
                pts = [fr.scene(*q) for q in sp.polyline(0.1)]
            out.append(Shape("polygon", pts, closed, p, why))
    return out


class WireFinder:
    def __init__(self, index):
        self.index = index

    # -- terminals ---------------------------------------------------------
    def _placed_terminals(self, m, record):
        out = []
        for n, t in enumerate(self.index.records[record]["terminals"]):
            (dx, dy), = M._variant([(t["x"], t["y"])], m.rotation, m.mirrored)
            out.append(Terminal(m, n, m.position[0] + dx, m.position[1] + dy,
                                _turn(t["orientation"], m.rotation, m.mirrored),
                                (t["x"], t["y"], t["orientation"]), t["name"], t["uuid"]))
        return out

    def _names_by(self, m, record, fr):
        """For each named terminal of @p record placed as @p m: the texts
        of the element drawn within NAME_DISTANCE of it that could be a
        terminal's name, {terminal number: [string, ...]}."""
        texts = []
        for t in m.texts:
            s = (t.text or "").strip()
            if s and len(s) <= NAME_LENGTH:
                a = M.R.apply(fr.to_scene, *t.origin)
                b = M.R.apply(fr.to_scene, *t.end)
                texts.append((s, a, b))
        out = {}
        for t in self._placed_terminals(m, record):
            near = [s for s, a, b in texts if _to_segment(t.x, t.y, a, b) <= NAME_DISTANCE]
            if near:
                out[t.number] = near
        return out

    def _named(self, m, record, fr):
        """How many terminals of @p record have their name drawn by them."""
        names = self._names_by(m, record, fr)
        terms = self.index.records[record]["terminals"]
        return sum(1 for n, near in names.items() if terms[n]["name"] and terms[n]["name"] in near)

    def _choose(self, m, ends, fr=None):
        """The candidate whose terminals meet the most wire ends; among
        equals the one with the most terminal names the PDF shows by its
        terminals, then the shortest collection path, then the first by
        name. The second value says when the rule decided between equals."""
        if len(m.candidates) == 1:
            return m.candidates[0], False

        def hits(i):
            n = 0
            for t in self._placed_terminals(m, i):
                if any(abs(t.x - x) <= END_TOLERANCE and abs(t.y - y) <= END_TOLERANCE
                       for x, y in ends):
                    n += 1
            return n
        def named(i):
            return self._named(m, i, fr) if fr is not None and m.texts else 0
        scored = sorted(((-hits(i), -named(i), len(self.index.records[i]["path"]),
                          self.index.records[i]["path"], i) for i in m.candidates))
        best = scored[0]
        tied = [s for s in scored if s[:2] == best[:2]]
        # several definitions that also meet the same wires: the rule decides
        return best[4], len(tied) > 1

    def _other_names(self, m, record, fr):
        """[(name of the terminal, text)] for the named terminals of the
        chosen @p record by which the PDF shows another name, when
        the definition draws none of these texts itself (empty when one
        of the terminals has its own name drawn by it)."""
        if not m.texts:
            return []
        rec = self.index.records[record]
        names = self._names_by(m, record, fr)
        terms = rec["terminals"]
        if any(terms[n]["name"] in near for n, near in names.items()):
            return []
        own = {(t["text"] or "").strip() for t in rec["texts"]}
        out = []
        for n, near in sorted(names.items()):
            if not terms[n]["name"]:
                # a terminal without a name: its number is a text of the folio
                continue
            shown = [s for s in near if s not in own and _terminal_like(s)]
            if len(shown) == 1:
                out.append((terms[n]["name"], shown[0]))
        # one name by one terminal says little: a label stands there too
        return out if len(out) >= 2 else []

    # -- the page ----------------------------------------------------------
    def page(self, ps, fr):
        out = PageWires()
        self._samples = {}
        if fr.to_scene is None:
            return out
        lines, odd = [], []
        for p in ps.left["wires"]:
            dot = _is_dot(fr, p)
            if dot:
                out.junctions.append(dot)
                continue
            if p.fill or not p.stroke:
                odd.append((p, "a filled path among the wires"))
                continue
            for sp in p.subpaths:
                pts, closed, curves = _scene_points(fr, sp)
                if len(pts) < 2:
                    continue
                if curves or closed or not _orthogonal(pts):
                    odd.append((p, "not a conductor's polyline"))
                    break
                scale = M.R.scale_of(p.ctm)
                lines.append(Wire(pts, p.color, (p.width or scale) / scale,
                                  bool(p.dash and p.dash[0]), p))
        # the symbols of a single-line conductor (phases, neutral, ground)
        # lie across one of its segments
        for p, why in odd:
            w = _carrier(fr, p, lines)
            if w is not None:
                w.marks.append(p)
            else:
                out.shapes += [x for x in shape_of(fr, p, why) if x.points]
        for p in ps.left["shapes"]:
            # a conductor moved as a whole has a transform of its own and
            # may lie far from its origin: open lines of right angles are
            # tried as wires first
            sps = [_scene_points(fr, sp) for sp in p.subpaths]
            if (p.stroke and not p.fill and len(sps) == 1 and len(sps[0][0]) >= 2
                    and not sps[0][1] and not sps[0][2] and _orthogonal(sps[0][0])):
                scale = M.R.scale_of(p.ctm)
                lines.append(Wire(sps[0][0], p.color, (p.width or scale) / scale,
                                  bool(p.dash and p.dash[0]), p))
                lines[-1].moved = True
                continue
            out.shapes += shape_of(fr, p, "drawn by itself")
        ends = [w.points[0] for w in lines] + [w.points[-1] for w in lines]

        # the terminals of the elements found
        for m in ps.elements:
            if not m.candidates:
                continue
            record, tied = self._choose(m, ends, fr)
            out.choice[id(m)] = record
            if tied:
                names = sorted(self.index.records[i]["path"] for i in m.candidates)
                out.questions.append(
                    f"element at ({m.position[0]:.0f}, {m.position[1]:.0f}) is drawn alike by "
                    f"{len(names)} definitions; took {self.index.records[record]['path']} "
                    f"(the shortest path), the others: {', '.join(n for n in names if n != self.index.records[record]['path'])}")
            other = self._other_names(m, record, fr)
            if other:
                out.questions.append(
                    f"element at ({m.position[0]:.0f}, {m.position[1]:.0f}): the PDF shows "
                    + ", ".join(f"{s} by terminal {n}" for n, s in other)
                    + f" of {self.index.records[record]['path']}; no definition drawn alike "
                      f"names its terminals so")
            out.terminals[id(m)] = self._placed_terminals(m, record)

        # every wire end on a terminal
        for w in lines:
            for end in ("a", "b"):
                p = w.points[0] if end == "a" else w.points[-1]
                setattr(w, end, self._terminal_at(out, ps, p, w, end))
        # a wire that ends on the drawing of an element found in the index
        # where none of its definitions has a terminal: the element on the
        # folio is another one drawn alike, kept as the project's own
        if self._unlike(out, ps, fr, lines):
            for w in lines:
                for end in ("a", "b"):
                    if getattr(w, end) is None:
                        p = w.points[0] if end == "a" else w.points[-1]
                        setattr(w, end, self._terminal_at(out, ps, p, w, end))
        loose = []
        for w in lines:
            if w.a is not None and w.b is not None and w.a is not w.b:
                out.wires.append(w)
            else:
                loose.append(w)
        # a short line on no terminal across a conductor: a single-line mark
        for w in list(loose):
            if _length(w.points) <= MARK_SIZE:
                carrier = _carrier(fr, w.path, out.wires)
                if carrier is not None:
                    carrier.marks.append(w.path)
                    loose.remove(w)
        for w in out.wires:
            if w.marks:
                out.questions.append(
                    f"wire from ({w.points[0][0]:.0f}, {w.points[0][1]:.0f}) to "
                    f"({w.points[-1][0]:.0f}, {w.points[-1][1]:.0f}) is drawn as a single-line "
                    f"conductor ({len(w.marks)} marks): its phases, neutral and ground are not set")
        for w in loose:
            free = [p for p, t in ((w.points[0], w.a), (w.points[-1], w.b)) if t is None]
            out.shapes.append(Shape("polygon", w.points, False, w.path))
            out.questions.append(
                "wire from ({:.0f}, {:.0f}) to ({:.0f}, {:.0f}): {} on no terminal; kept as a "
                "free line".format(w.points[0][0], w.points[0][1], w.points[-1][0], w.points[-1][1],
                                   " and ".join(f"the end at ({x:.0f}, {y:.0f})" for x, y in free)
                                   or "both ends on the same terminal"))
        for s in out.shapes:
            if s.why:
                out.questions.append(f"{s.kind} at ({s.points[0][0]:.0f}, {s.points[0][1]:.0f}): "
                                     f"{s.why}; kept as a free shape")
        return out

    def _unlike(self, out, ps, fr, lines):
        moved = False
        for w in lines:
            if w.moved:
                # only a conductor QElectroTech drew in the scene says so
                continue
            for end in ("a", "b"):
                if getattr(w, end) is not None:
                    continue
                x, y = w.points[0] if end == "a" else w.points[-1]
                q = w.points[1] if end == "a" else w.points[-2]
                for m in list(ps.elements):
                    if not m.paths or abs(m.position[0] - x) > 200 or abs(m.position[1] - y) > 200:
                        continue
                    try:
                        local = []
                        back = M.R.inverse(m.paths[0].ctm)
                        for p in m.paths:
                            local.extend(M._map_subpaths(back, p.subpaths))
                    except M.R.PdfError:
                        continue
                    m.local = local
                    if _reach(x, y, q, _scene_segments(m)) is None:
                        m.local = None
                        continue
                    names = sorted(self.index.records[i]["path"].rsplit("/", 1)[-1]
                                   for i in m.candidates)
                    ps.elements.remove(m)
                    ps.project.append(m)
                    out.terminals.pop(id(m), None)
                    out.choice.pop(id(m), None)
                    m.method, m.candidates = "project", []
                    # the wires already joined to its former terminals are
                    # joined again to the terminals made on its drawing
                    for other in lines:
                        for e in ("a", "b"):
                            t = getattr(other, e)
                            if t is not None and t.owner is m:
                                setattr(other, e, None)
                    m.note = "drawn like " + ", ".join(names)
                    out.questions.append(
                        f"element at ({m.position[0]:.0f}, {m.position[1]:.0f}) is drawn like "
                        f"{', '.join(names)}, but a wire ends on it where none of these has a "
                        f"terminal: kept as an element of the project only")
                    moved = True
                    break
        return moved

    def _terminal_at(self, out, ps, p, wire, end):
        x, y = p
        best, best_d = None, None
        for m in ps.elements:
            for t in out.terminals.get(id(m), ()):
                d = math.hypot(t.x - x, t.y - y)
                # an older definition drawn alike may have its terminals 1 px
                # further out (0.2 and before): joined, with a question
                limit = NEAR_TOLERANCE if m.method in ("exact", "fallback") else MOVED_TOLERANCE
                if d <= limit and (best_d is None or d < best_d):
                    best, best_d = t, d
        if best is not None:
            if best_d > END_TOLERANCE:
                out.questions.append(
                    f"wire end at ({x:.1f}, {y:.1f}) joined to terminal {best.name or best.number + 1} "
                    f"of the element at ({best.owner.position[0]:.0f}, {best.owner.position[1]:.0f}), "
                    f"{best_d:.1f} px away (the element's definition differs from the drawing)")
            return best
        # an element of the project only: a terminal where the wire touches it
        for m in ps.project:
            if not m.local:
                continue
            segments = self._samples.get(id(m))
            if segments is None:
                segments = self._samples[id(m)] = _scene_segments(m)
            if not segments:
                continue
            q = wire.points[1] if end == "a" else wire.points[-2]
            reach = _reach(x, y, q, segments)
            if reach is None:
                continue
            ts = out.terminals.setdefault(id(m), [])
            for t in ts:
                if abs(t.x - x) <= END_TOLERANCE and abs(t.y - y) <= END_TOLERANCE:
                    return t
            # the wire leaves the terminal in the terminal's direction
            dx, dy = q[0] - x, q[1] - y
            orient = ("e" if dx > 0 else "w") if abs(dx) >= abs(dy) else ("s" if dy > 0 else "n")
            t = Terminal(m, len(ts), x, y, orient, None, deduced=True)
            ts.append(t)
            out.questions.append(
                f"element of the project only at ({m.position[0]:.0f}, {m.position[1]:.0f}): "
                f"terminal assumed where a wire "
                + ("meets it" if reach <= TOUCH else f"stops {reach:.0f} px before it")
                + f", at ({x:.0f}, {y:.0f})")
            return t
        return None


def _terminal_like(s):
    """A terminal's name: a number, or letters then a number (13, A1, X2,
    L3), or PE."""
    return bool(re.match(r"^([A-Z]{0,2}\d{1,3}|PE|N)$", s))


def _scene_segments(m):
    """The drawing of a project element as straight segments in the
    scene (curves cut into 8)."""
    a, b, c, d = _matrix(m)

    def scene(p):
        return (m.position[0] + a * p[0] + c * p[1], m.position[1] + b * p[0] + d * p[1])
    out = []
    for start, segments, closed in m.local:
        pts = [start]
        for seg in segments:
            if seg[0] == "C":
                p0, c1, c2, p3 = pts[-1], seg[-3], seg[-2], seg[-1]
                for k in range(1, 9):
                    t = k / 8
                    u = 1 - t
                    pts.append(tuple(u ** 3 * p0[i] + 3 * u * u * t * c1[i] + 3 * u * t * t * c2[i]
                                     + t ** 3 * p3[i] for i in (0, 1)))
            else:
                pts.append(seg[-1])
        if closed:
            pts.append(start)
        pts = [scene(p) for p in pts]
        out += list(zip(pts, pts[1:]))
    return out


def _reach(x, y, q, segments):
    """How far beyond the wire end (x, y), going on away from its last
    point q, the drawing of an element starts (at most REACH), or None.
    Older definitions put their terminals a few pixels off the drawing."""
    if min(_to_segment(x, y, a, b) for a, b in segments) <= TOUCH:
        return 0.0
    n = math.hypot(x - q[0], y - q[1])
    if n == 0:
        return None
    ux, uy = (x - q[0]) / n, (y - q[1]) / n
    step = 0.5
    k = step
    while k <= REACH:
        px, py = x + ux * k, y + uy * k
        if min(_to_segment(px, py, a, b) for a, b in segments) <= 0.25:
            return k
        k += step
    return None


def _to_segment(x, y, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    n = dx * dx + dy * dy
    t = 0.0 if n == 0 else max(0.0, min(1.0, ((x - a[0]) * dx + (y - a[1]) * dy) / n))
    return math.hypot(x - a[0] - t * dx, y - a[1] - t * dy)


def _matrix(m):
    """The linear part that takes a project element's own coordinates to
    the scene (mirror, then turn clockwise)."""
    (a, b), (c, d) = M._variant([(1, 0), (0, 1)], m.rotation, m.mirrored)
    return a, b, c, d


def local_of(m, x, y):
    """Scene point -> the element's own coordinates."""
    a, b, c, d = _matrix(m)
    det = a * d - b * c
    px, py = x - m.position[0], y - m.position[1]
    return ((d * px - c * py) / det, (-b * px + a * py) / det)
