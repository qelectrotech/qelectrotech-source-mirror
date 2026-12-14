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
"""Index of the element collections: what each definition (.elmt)
looks like once QElectroTech has drawn it into a PDF.

    python symbol_index.py <common collection> [<other collection>...]
                           [--cache <file.json>]

ElementPictureFactory draws a definition primitive by primitive through
QPainter, and Qt's PDF engine writes the resulting paths below the
element's own transform. This module draws the same paths the same way
(QPainterPath's arcs and ellipses as cubic Béziers with Qt's constant
and Qt's splitting, rounded rectangles, the ends of lines), in the
element's coordinates, so that a group of the PDF can be looked up
exactly:

- exact key: the segments rounded to 0.01 px, order and direction
  ignored, hashed;
- drawing key: the exact key and the static texts; definitions with
  the same drawing key look the same on paper and form one group of
  candidates;
- samples: points every pixel along the drawing, for the comparison
  with a tolerance.

Terminals, names, link type and kind information are kept for the
later steps (wires, cross references).
"""

import array
import base64
import hashlib
import json
import math
import os
import sys
import tempfile
import time
import xml.etree.ElementTree as ET
import zlib

KAPPA = 0.5522847498            # QT_PATH_KAPPA
INDEX_VERSION = 6
GRID = 100                      # exact key: 0.01 px
SAMPLE_STEP = 1.0               # px between two samples
SAMPLE_UNIT = 10                # samples stored in 0.1 px

# ---------------------------------------------------------------------------
# Qt's paths, in the element's coordinates (y down)


def _fuzzy_null(v):
    return abs(v) <= 1e-12


def _fuzzy_compare(a, b):
    return abs(a - b) * 1e12 <= min(abs(a), abs(b))


def t_for_arc_angle(angle):
    """qt_t_for_arc_angle: the Bézier parameter of an angle in a quadrant."""
    if _fuzzy_null(angle):
        return 0.0
    if _fuzzy_compare(angle, 90.0):
        return 1.0
    radians = math.radians(angle)
    cos_a, sin_a = math.cos(radians), math.sin(radians)
    k = KAPPA
    tc = angle / 90
    for _ in range(2):
        tc -= (((((2 - 3 * k) * tc + 3 * (k - 1)) * tc) * tc + 1 - cos_a)
               / (((6 - 9 * k) * tc + 6 * (k - 1)) * tc))
    ts = tc
    for _ in range(2):
        ts -= (((((3 * k - 2) * ts - 6 * k + 3) * ts + 3 * k) * ts - sin_a)
               / (((9 * k - 6) * ts + 12 * k - 6) * ts + 3 * k))
    return 0.5 * (tc + ts)


def _coefficients(t):
    m_t = 1 - t
    b = m_t * m_t
    c = t * t
    d = c * t
    a = b * m_t
    b *= 3 * t
    c *= 3 * m_t
    return a, b, c, d


def find_ellipse_coords(x, y, w, h, angle, length):
    """qt_find_ellipse_coords: the start and end points of an arc."""
    w2, h2 = w / 2, h / 2
    cx, cy = x + w2, y + h2
    out = []
    for a in (angle, angle + length):
        theta = a - 360 * math.floor(a / 360)
        t = theta / 90
        quadrant = int(t)
        t -= quadrant
        t = t_for_arc_angle(90 * t)
        if quadrant & 1:
            t = 1 - t
        ca, cb, cc, cd = _coefficients(t)
        px, py = ca + cb + cc * KAPPA, cd + cc + cb * KAPPA
        if quadrant in (1, 2):
            px = -px
        if quadrant in (0, 1):
            py = -py
        out.append((cx + w2 * px, cy + h2 * py))
    return out


def _bezier_on_interval(b, t0, t1):
    """QBezier::bezierOnInterval via de Casteljau."""
    def split_at(bz, t):
        p0, p1, p2, p3 = bz
        a = _lerp(p0, p1, t)
        b_ = _lerp(p1, p2, t)
        c = _lerp(p2, p3, t)
        d = _lerp(a, b_, t)
        e = _lerp(b_, c, t)
        f = _lerp(d, e, t)
        return (p0, a, d, f), (f, e, c, p3)
    if t0 == 0 and t1 == 1:
        return b
    right = split_at(b, t0)[1] if t0 > 0 else b
    if t1 < 1:
        tt = (t1 - t0) / (1 - t0) if t0 < 1 else 1
        right = split_at(right, tt)[0]
    return right


def _lerp(p, q, t):
    return (p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t)


def curves_for_arc(x, y, w, h, start_angle, sweep):
    """qt_curves_for_arc: (start point, [(c1, c2, p), ...])."""
    w2, h2 = w / 2, h / 2
    x_mid, y_mid = x + w2, y + h2
    w2k, h2k = w2 * KAPPA, h2 * KAPPA
    pts = [(x + w, y_mid),
           (x + w, y_mid + h2k), (x_mid + w2k, y + h), (x_mid, y + h),
           (x_mid - w2k, y + h), (x, y_mid + h2k), (x, y_mid),
           (x, y_mid - h2k), (x_mid - w2k, y), (x_mid, y),
           (x_mid + w2k, y), (x + w, y_mid - h2k), (x + w, y_mid)]
    sweep = max(-360.0, min(360.0, sweep))
    if start_angle == 0.0:
        if sweep == 360.0:
            seq = [pts[i] for i in range(11, -1, -1)]
            return pts[12], [tuple(seq[i:i + 3]) for i in range(0, 12, 3)]
        if sweep == -360.0:
            seq = [pts[i] for i in range(1, 13)]
            return pts[0], [tuple(seq[i:i + 3]) for i in range(0, 12, 3)]
    start_seg = int(math.floor(start_angle / 90))
    end_seg = int(math.floor((start_angle + sweep) / 90))
    start_t = (start_angle - start_seg * 90) / 90
    end_t = (start_angle + sweep - end_seg * 90) / 90
    delta = 1 if sweep > 0 else -1
    if delta < 0:
        start_t, end_t = 1 - start_t, 1 - end_t
    if _fuzzy_null(start_t - 1):
        start_t = 0
        start_seg += delta
    if _fuzzy_null(end_t):
        end_t = 1
        end_seg -= delta
    start_t = t_for_arc_angle(start_t * 90)
    end_t = t_for_arc_angle(end_t * 90)
    split_start = not _fuzzy_null(start_t)
    split_end = not _fuzzy_null(end_t - 1)
    end = end_seg + delta
    if start_seg == end:
        quadrant = 3 - ((start_seg % 4) + 4) % 4
        j = 3 * quadrant
        return (pts[j + 3] if delta > 0 else pts[j]), []
    start_point, end_point = find_ellipse_coords(x, y, w, h, start_angle, sweep)
    curves = []
    i = start_seg
    while i != end:
        quadrant = 3 - ((i % 4) + 4) % 4
        j = 3 * quadrant
        if delta > 0:
            b = (pts[j + 3], pts[j + 2], pts[j + 1], pts[j])
        else:
            b = (pts[j], pts[j + 1], pts[j + 2], pts[j + 3])
        if start_seg == end_seg and _fuzzy_compare(start_t, end_t):
            return start_point, []
        if i == start_seg:
            if i == end_seg and split_end:
                b = _bezier_on_interval(b, start_t, end_t)
            elif split_start:
                b = _bezier_on_interval(b, start_t, 1)
        elif i == end_seg and split_end:
            b = _bezier_on_interval(b, 0, end_t)
        curves.append([b[1], b[2], b[3]])
        i += delta
    if curves:
        curves[-1][2] = end_point
    return start_point, [tuple(c) for c in curves]


class Path:
    """A QPainterPath reduced to what the PDF shows: subpaths of
    ("L", p0, p1) and ("C", p0, c1, c2, p3) segments."""

    def __init__(self):
        self.subpaths = []        # [start, segments, closed]

    def move_to(self, p):
        self.subpaths.append([p, [], False])

    def _current(self):
        sp = self.subpaths[-1]
        return sp[1][-1][-1] if sp[1] else sp[0]

    def line_to(self, p):
        if not self.subpaths:
            self.move_to(p)
            return
        self.subpaths[-1][1].append(("L", self._current(), p))

    def cubic_to(self, c1, c2, p):
        if not self.subpaths:
            self.move_to(c1)
        self.subpaths[-1][1].append(("C", self._current(), c1, c2, p))

    def close(self):
        if self.subpaths:
            sp = self.subpaths[-1]
            if self._current() != sp[0]:
                sp[1].append(("L", self._current(), sp[0]))
            sp[2] = True

    def arc_move_to(self, x, y, w, h, angle):
        self.move_to(find_ellipse_coords(x, y, w, h, angle, 0)[0])

    def arc_to(self, x, y, w, h, start, sweep):
        start_point, curves = curves_for_arc(x, y, w, h, start, sweep)
        if not self.subpaths:
            self.move_to(start_point)
        elif self._current() != start_point:
            self.line_to(start_point)
        for c1, c2, p in curves:
            self.cubic_to(c1, c2, p)

    def add_ellipse(self, x, y, w, h):
        if w < 0:
            x, w = x + w, -w
        if h < 0:
            y, h = y + h, -h
        start, curves = curves_for_arc(x, y, w, h, 0, -360)
        self.move_to(start)
        for c1, c2, p in curves:
            self.cubic_to(c1, c2, p)
        self.subpaths[-1][2] = True

    def add_rect(self, x, y, w, h):
        self.move_to((x, y))
        self.line_to((x + w, y))
        self.line_to((x + w, y + h))
        self.line_to((x, y + h))
        self.close()

    def add_rounded_rect(self, x, y, w, h, rx, ry):
        if w < 0:
            x, w = x + w, -w
        if h < 0:
            y, h = y + h, -h
        if w == 0 or h == 0:
            return
        hw, hh = w / 2, h / 2
        rx = 100 * min(rx, hw) / hw
        ry = 100 * min(ry, hh) / hh
        if rx <= 0 or ry <= 0:
            self.add_rect(x, y, w, h)
            return
        rxx2, ryy2 = w * rx / 100, h * ry / 100
        self.arc_move_to(x, y, rxx2, ryy2, 180)
        self.arc_to(x, y, rxx2, ryy2, 180, -90)
        self.arc_to(x + w - rxx2, y, rxx2, ryy2, 90, -90)
        self.arc_to(x + w - rxx2, y + h - ryy2, rxx2, ryy2, 0, -90)
        self.arc_to(x, y + h - ryy2, rxx2, ryy2, 270, -90)
        self.close()

    def add_polyline(self, pts, closed=False):
        if not pts:
            return
        self.move_to(pts[0])
        for p in pts[1:]:
            self.line_to(p)
        if closed:
            self.close()


# ---------------------------------------------------------------------------
# the primitives of a definition (ElementPictureFactory::parse*)

WEIGHTS = {"thin": 0.5, "normal": 1.0, "hight": 2.0, "eleve": 5.0}
END_LENGTHS = {"circle": 2, "diamond": 2, "simple": 1, "triangle": 1}


def _f(e, name, default=None):
    try:
        return float(e.get(name))
    except (TypeError, ValueError):
        return default


def _style(e):
    out = {}
    for part in (e.get("style") or "").split(";"):
        k, _, v = part.partition(":")
        if k.strip():
            out[k.strip()] = v.strip()
    return out


def _four_end_points(end, other, length):
    vx, vy = end[0] - other[0], end[1] - other[1]
    n = math.hypot(vx, vy)
    ux, uy = vx / n * length, vy / n * length
    o = (end[0] - ux, end[1] - uy)
    a = (o[0] - ux, o[1] - uy)
    b = (o[0] - uy, o[1] + ux)
    c = (o[0] + uy, o[1] - ux)
    return o, a, b, c


def primitive_paths(e):
    """[(Path, info)] for one primitive of a description; info: kind,
    filled, dashed, width."""
    tag = e.tag
    st = _style(e)
    width = WEIGHTS.get(st.get("line-weight", "normal"), 1.0)
    info = {"kind": tag, "filled": st.get("filling", "none") not in ("none", ""),
            "dashed": st.get("line-style", "normal") not in ("normal", ""),
            "width": width, "invisible": st.get("line-weight") == "none"}
    out = []
    if tag == "line":
        x1, y1, x2, y2 = (_f(e, k) for k in ("x1", "y1", "x2", "y2"))
        if None in (x1, y1, x2, y2):
            return out
        e1, e2 = e.get("end1", "none"), e.get("end2", "none")
        l1, l2 = _f(e, "length1", 1.5), _f(e, "length2", 1.5)
        p1, p2 = (x1, y1), (x2, y2)
        length = math.hypot(x2 - x1, y2 - y1)
        reduced = length - l1 * END_LENGTHS.get(e1, 0)
        draw1 = e1 in END_LENGTHS and reduced >= 0
        if draw1:
            reduced -= l2 * END_LENGTHS.get(e2, 0)
        else:
            reduced = length - l2 * END_LENGTHS.get(e2, 0)
        draw2 = e2 in END_LENGTHS and reduced >= 0
        start, stop = p1, p2
        for which, draw, kind, ln, end, other in ((1, draw1, e1, l1, p1, p2),
                                                  (2, draw2, e2, l2, p2, p1)):
            if not draw:
                continue
            o, a, b, c = _four_end_points(end, other, ln)
            path = Path()
            if kind == "circle":
                path.add_ellipse(o[0] - ln, o[1] - ln, 2 * ln, 2 * ln)
                cut = a
            elif kind == "diamond":
                pts = [a, b, end, c] if which == 1 else [b, end, c, a]
                path.add_polyline(pts, closed=True)
                cut = a
            elif kind == "simple":
                path.add_polyline([c, end, b])
                cut = end
            else:  # triangle
                pts = [o, b, end, c] if which == 1 else [o, b, end, c, o]
                path.add_polyline(pts, closed=True)
                cut = o
            if width and kind in ("simple", "circle") and length:
                if which == 1:
                    t = width / 2.0 / length
                    cut = (cut[0] + (p2[0] - cut[0]) * t, cut[1] + (p2[1] - cut[1]) * t)
                else:
                    seg = math.hypot(cut[0] - p1[0], cut[1] - p1[1])
                    t = (length - width / 2.0) / length
                    cut = (p1[0] + (cut[0] - p1[0]) * t, p1[1] + (cut[1] - p1[1]) * t) if seg else cut
            if which == 1:
                start = cut
            else:
                stop = cut
            out.append((path, dict(info, kind="line-end")))
        path = Path()
        path.add_polyline([start, stop])
        out.append((path, info))
    elif tag == "rect":
        x, y, w, h = (_f(e, k) for k in ("x", "y", "width", "height"))
        if None in (x, y, w, h):
            return out
        rx, ry = _f(e, "rx", 0.0) or 0.0, _f(e, "ry", 0.0) or 0.0
        path = Path()
        if rx <= 0 or ry <= 0:
            # QPainter::drawRoundedRect draws a plain rectangle, flat ones too
            path.add_rect(x, y, w, h)
        else:
            path.add_rounded_rect(x, y, w, h, rx, ry)
        out.append((path, info))
    elif tag in ("ellipse", "circle"):
        x, y = _f(e, "x"), _f(e, "y")
        if tag == "circle":
            w = h = _f(e, "diameter")
        else:
            w, h = _f(e, "width"), _f(e, "height")
        if None in (x, y, w, h):
            return out
        path = Path()
        path.add_ellipse(x, y, w, h)
        out.append((path, info))
    elif tag == "arc":
        x, y, w, h, s, a = (_f(e, k) for k in ("x", "y", "width", "height", "start", "angle"))
        if None in (x, y, w, h, s, a):
            return out
        s16, a16 = int(s * 16), int(a * 16)        # QPainter::drawArc takes 1/16 degrees
        s, a = s16 / 16.0, a16 / 16.0
        path = Path()
        path.arc_move_to(x, y, w, h, s)
        path.arc_to(x, y, w, h, s, a)
        out.append((path, info))
    elif tag == "polygon":
        pts = []
        i = 1
        while _f(e, f"x{i}") is not None and _f(e, f"y{i}") is not None:
            pts.append((_f(e, f"x{i}"), _f(e, f"y{i}")))
            i += 1
        if len(pts) < 2:
            return out
        path = Path()
        path.add_polyline(pts, closed=e.get("closed") != "false")
        out.append((path, info))
    return out


# ---------------------------------------------------------------------------
# keys and samples


# The bins of the exact key are shifted off the round values: a
# definition's 85.725 would otherwise sit on the edge between two bins
# and fall either side of it, depending on the arithmetic that led there.
KEY_SHIFT = 0.2137


def _q(v, grid=GRID):
    return int(math.floor(v * grid + 0.5 + KEY_SHIFT))


def _qp(p, grid=GRID):
    return (_q(p[0], grid), _q(p[1], grid))


def segment_tokens(subpaths, grid=GRID):
    """The tokens of the exact key: one per segment, rounded, its
    direction made canonical; zero-length lines left out."""
    out = []
    for sp in subpaths:
        for seg in sp[1]:
            if seg[0] == "L":
                a, b = _qp(seg[1], grid), _qp(seg[2], grid)
                if a == b:
                    continue
                out.append(("L",) + (a + b if a <= b else b + a))
            else:
                pts = [_qp(p, grid) for p in seg[1:]]
                if len(set(pts)) == 1:
                    continue
                fwd, rev = tuple(pts), tuple(reversed(pts))
                out.append(("C",) + tuple(v for p in min(fwd, rev) for v in p))
    return out


def token_ids(tokens):
    """Short ids of tokens (crc32), for finding definitions whose drawing
    is part of a group's."""
    return [zlib.crc32(repr(t).encode()) for t in tokens]


def pack_ids(ids):
    arr = array.array("I", sorted(ids))
    if sys.byteorder != "little":
        arr.byteswap()
    return base64.b64encode(zlib.compress(arr.tobytes(), 6)).decode("ascii")


def unpack_ids(text):
    arr = array.array("I")
    arr.frombytes(zlib.decompress(base64.b64decode(text)))
    if sys.byteorder != "little":
        arr.byteswap()
    return list(arr)


def tokens_key(tokens):
    h = hashlib.sha1()
    for t in sorted(tokens):
        h.update(repr(t).encode())
    return h.hexdigest()[:20]


def _flatten(seg, tolerance=0.05):
    if seg[0] == "L":
        return [seg[2]]
    out = []

    def rec(a, b, c, d, depth):
        ux = 3 * b[0] - 2 * a[0] - d[0]
        uy = 3 * b[1] - 2 * a[1] - d[1]
        vx = 3 * c[0] - a[0] - 2 * d[0]
        vy = 3 * c[1] - a[1] - 2 * d[1]
        if depth > 12 or max(ux * ux, vx * vx) + max(uy * uy, vy * vy) <= 16 * tolerance ** 2:
            out.append(d)
            return
        ab, bc, cd = _lerp(a, b, .5), _lerp(b, c, .5), _lerp(c, d, .5)
        abc, bcd = _lerp(ab, bc, .5), _lerp(bc, cd, .5)
        m = _lerp(abc, bcd, .5)
        rec(a, ab, abc, m, depth + 1)
        rec(m, bcd, cd, d, depth + 1)

    rec(seg[1], seg[2], seg[3], seg[4], 0)
    return out


def samples_of(subpaths, step=SAMPLE_STEP):
    """Points along the drawing, at most @p step apart."""
    out = []
    for sp in subpaths:
        prev = sp[0]
        out.append(prev)
        for seg in sp[1]:
            for p in _flatten(seg):
                d = math.hypot(p[0] - prev[0], p[1] - prev[1])
                n = max(1, int(math.ceil(d / step)))
                for k in range(1, n + 1):
                    out.append((prev[0] + (p[0] - prev[0]) * k / n, prev[1] + (p[1] - prev[1]) * k / n))
                prev = p
    return out


def pack_samples(points):
    """Samples in 0.1 px as int32, deflated, base64: a twentieth of
    the size of a JSON list, and decoded only for the candidates."""
    arr = array.array("i", (v for p in points for v in (_q(p[0], SAMPLE_UNIT), _q(p[1], SAMPLE_UNIT))))
    if sys.byteorder != "little":
        arr.byteswap()
    return base64.b64encode(zlib.compress(arr.tobytes(), 6)).decode("ascii")


def unpack_samples(text):
    arr = array.array("i")
    arr.frombytes(zlib.decompress(base64.b64decode(text)))
    if sys.byteorder != "little":
        arr.byteswap()
    return [(arr[k] / SAMPLE_UNIT, arr[k + 1] / SAMPLE_UNIT) for k in range(0, len(arr), 2)]


def bbox_of(points):
    if not points:
        return None
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    return (min(xs), min(ys), max(xs), max(ys))


# ---------------------------------------------------------------------------
# definitions


def _names(root):
    out = {}
    names = root.find("names")
    if names is not None:
        for n in names.findall("name"):
            if n.get("lang") and n.text:
                out[n.get("lang")] = n.text.strip()
    return out


def _dynamic_text(e):
    """A text field of a definition (<dynamic_text>), in the order the
    element numbers them: where it starts (its pos), its turn, its size
    in points, and what it shows: "from" UserText (its "text"),
    ElementInfo (the information "info") or CompositeText."""
    try:
        size = float(e.get("font", "").split(",")[1])
    except (IndexError, ValueError):
        size = None
    return {"from": e.get("text_from", "UserText"), "info": (e.findtext("info_name") or "").strip(),
            "text": e.findtext("text") or "", "x": _f(e, "x", 0.0), "y": _f(e, "y", 0.0),
            "rotation": _f(e, "rotation", 0.0), "size": size}


def definition_record(root, path=""):
    """The index record of a <definition> element (an ElementTree
    element), or None when it is not a drawable definition."""
    if root is None or root.tag != "definition":
        return None
    desc = root.find("description")
    subpaths, kinds, texts, terminals, rects, fields = [], {}, [], [], [], []
    filled = dashed = 0
    if desc is not None:
        for e in desc:
            if e.tag == "dynamic_text":
                fields.append(_dynamic_text(e))
                continue
            if e.tag == "text":
                texts.append({"text": e.get("text", ""), "x": _f(e, "x", 0.0), "y": _f(e, "y", 0.0),
                              "rotation": _f(e, "rotation", 0.0), "size": _f(e, "size")})
                continue
            if e.tag == "terminal":
                terminals.append({"x": _f(e, "x", 0.0), "y": _f(e, "y", 0.0),
                                  "orientation": e.get("orientation", "n"),
                                  "name": e.get("name", ""), "uuid": e.get("uuid", ""),
                                  "type": e.get("type", "")})
                continue
            if e.tag == "rect" and not (_f(e, "rx", 0.0) or _f(e, "ry", 0.0)):
                x, y, w, h = (_f(e, k) for k in ("x", "y", "width", "height"))
                if None not in (x, y, w, h):
                    if w < 0:
                        x, w = x + w, -w
                    if h < 0:
                        y, h = y + h, -h
                    st = _style(e)
                    rects.append([x, y, w, h, int(st.get("filling", "none") not in ("none", ""))])
            for p, info in primitive_paths(e):
                kinds[info["kind"]] = kinds.get(info["kind"], 0) + 1
                filled += info["filled"]
                dashed += info["dashed"]
                subpaths.extend(p.subpaths)
    tokens = segment_tokens(subpaths)
    exact = tokens_key(tokens) if tokens else None
    text_key = "|".join(sorted(t["text"].strip() for t in texts if t["text"].strip()))
    samples = samples_of(subpaths)
    kind = {}
    ki = root.find("kindInformations")
    if ki is not None:
        for k in ki.findall("kindInformation"):
            if k.get("name"):
                kind[k.get("name")] = (k.text or "").strip()
    return {
        "path": path,
        "names": _names(root),
        "link_type": root.get("link_type", "simple"),
        "kind": kind,
        "width": _f(root, "width"), "height": _f(root, "height"),
        "hotspot": [_f(root, "hotspot_x"), _f(root, "hotspot_y")],
        "terminals": terminals,
        "texts": texts,
        "fields": fields,
        "primitives": kinds,
        "segments": len(tokens),
        "rects": rects,
        "rect_only": bool(rects) and set(kinds) == {"rect"} and len(rects) == kinds["rect"],
        "filled": filled, "dashed": dashed,
        "exact": exact,
        "tokens": pack_ids(token_ids(tokens)) if tokens else "",
        "drawing": (exact + "#" + text_key) if exact else None,
        "bbox": bbox_of(samples),
        "samples": pack_samples(samples),
    }


def subpaths_of_definition(root):
    """The drawn subpaths of a definition, for drawing or comparing."""
    out = []
    desc = root.find("description") if root is not None else None
    if desc is not None:
        for e in desc:
            for p, _ in primitive_paths(e):
                out.extend(p.subpaths)
    return out


# ---------------------------------------------------------------------------
# the index


def _walk(root):
    for folder, dirs, files in os.walk(root):
        dirs.sort()
        for f in sorted(files):
            if f.endswith(".elmt"):
                yield os.path.join(folder, f)


def signature(roots):
    """Changes when a definition is added, removed or changed."""
    h = hashlib.sha1(f"v{INDEX_VERSION}".encode())
    for prefix, root in roots:
        for f in _walk(root):
            st = os.stat(f)
            h.update(f"{prefix}{os.path.relpath(f, root)}|{st.st_size}|{st.st_mtime_ns}\n".encode())
    return h.hexdigest()


class SymbolIndex:
    """The definitions of one or more collections.

    records     one dict per definition (see definition_record)
    by_exact    exact key -> record numbers
    groups      drawing key -> record numbers (definitions that look the same)
    """

    def __init__(self, records):
        self.records = records
        self.by_exact, self.groups = {}, {}
        for i, r in enumerate(records):
            if r["exact"]:
                self.by_exact.setdefault(r["exact"], []).append(i)
                self.groups.setdefault(r["drawing"], []).append(i)
        self._samples = {}
        self._by_counts = None

    def samples(self, i):
        """The samples of record @p i as (x, y) floats."""
        s = self._samples.get(i)
        if s is None:
            s = unpack_samples(self.records[i]["samples"])
            self._samples[i] = s
        return s

    def _token_tables(self):
        if self._by_counts is not None:
            return
        import collections
        self._by_counts = {}
        for r in self.records:
            if r["exact"] and r.get("tokens"):
                ids = collections.Counter(unpack_ids(r["tokens"]))
                self._by_counts.setdefault(tuple(sorted(ids.items())), r["exact"])

    def repeated(self, ids):
        """(exact key, k) when the token ids @p ids are those of one drawing
        of the index k times over (k >= 2), else None: elements placed at
        the same point share one transform. A cover by different drawings
        is not searched for: on the examples every one found also fitted an
        element the collection lacks, and was wrong."""
        import collections
        import math as _math
        self._token_tables()
        counts = collections.Counter(ids)
        if not counts:
            return None
        g = 0
        for n in counts.values():
            g = _math.gcd(g, n)
        for k in range(g, 1, -1):
            if g % k:
                continue
            key = tuple(sorted((t, n // k) for t, n in counts.items()))
            if key in self._by_counts:
                return self._by_counts[key], k
        return None

    def group_of(self, i):
        r = self.records[i]
        return self.groups.get(r["drawing"], [i])

    @classmethod
    def build(cls, roots):
        """@p roots: [(prefix, folder)], e.g. [("common://", ".../elements")]."""
        records = []
        for prefix, root in roots:
            for f in _walk(root):
                try:
                    tree = ET.parse(f)
                except (ET.ParseError, OSError):
                    continue
                rel = os.path.relpath(f, root).replace(os.sep, "/")
                r = definition_record(tree.getroot(), prefix + rel)
                if r:
                    records.append(r)
        return cls(records)

    @classmethod
    def load_or_build(cls, roots, cache=None):
        """The index of @p roots, from @p cache when it is current;
        (index, seconds, "loaded" or "built")."""
        t = time.time()
        sig = signature(roots)
        if cache and os.path.exists(cache):
            try:
                with open(cache, encoding="utf-8") as f:
                    data = json.load(f)
                if data.get("signature") == sig:
                    return cls(data["records"]), time.time() - t, "loaded"
            except (OSError, ValueError, KeyError):
                pass
        index = cls.build(roots)
        if cache:
            os.makedirs(os.path.dirname(os.path.abspath(cache)), exist_ok=True)
            tmp = cache + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump({"signature": sig, "version": INDEX_VERSION,
                           "records": index.records}, f, separators=(",", ":"))
            os.replace(tmp, cache)
        return index, time.time() - t, "built"


def cache_folder():
    """Where an installed QElectroTech keeps data it can make again: the
    user's cache folder (LOCALAPPDATA on Windows, ~/Library/Caches on
    macOS, XDG_CACHE_HOME or ~/.cache elsewhere), below QElectroTech."""
    if sys.platform.startswith("win"):
        base = os.environ.get("LOCALAPPDATA") or os.path.join(os.path.expanduser("~"),
                                                              "AppData", "Local")
        return os.path.join(base, "QElectroTech", "cache", "pdf_import")
    if sys.platform == "darwin":
        return os.path.join(os.path.expanduser("~"), "Library", "Caches", "QElectroTech",
                            "pdf_import")
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache")
    return os.path.join(base, "qelectrotech", "pdf_import")


def default_cache(roots):
    """One file per set of collections, in cache_folder() (or the
    temporary folder when that cannot be made)."""
    key = hashlib.sha1("|".join(os.path.abspath(r) for _, r in roots).encode()).hexdigest()[:12]
    folder = cache_folder()
    try:
        os.makedirs(folder, exist_ok=True)
    except OSError:
        folder = tempfile.gettempdir()
    return os.path.join(folder, f"index_{key}.json")


def collection_roots(common, others=()):
    roots = [("common://", common)]
    roots += [(f"custom{i or ''}://", o) for i, o in enumerate(others)]
    return roots


def main(argv):
    cache = None
    if "--cache" in argv:
        k = argv.index("--cache")
        cache = argv[k + 1]
        del argv[k:k + 2]
    if not argv:
        print(__doc__.strip().split("\n\n")[1], file=sys.stderr)
        return 2
    roots = collection_roots(argv[0], argv[1:])
    cache = cache or default_cache(roots)
    index, seconds, how = SymbolIndex.load_or_build(roots, cache)
    sizes = [len(g) for g in index.groups.values()]
    print(f"{how} {len(index.records)} definitions in {seconds:.1f} s ({cache})")
    print(f"{len(index.groups)} drawings; {sum(1 for s in sizes if s > 1)} drawn by "
          f"more than one definition ({sum(s for s in sizes if s > 1)} definitions); "
          f"{sum(1 for r in index.records if not r['exact'])} without any line")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
