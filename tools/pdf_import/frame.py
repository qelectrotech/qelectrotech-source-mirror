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
"""The frame of a folio printed by QElectroTech, and the way back from
the PDF page to the folio's own coordinates.

QElectroTech draws a folio (BorderTitleBlock::draw) as:
- the border: a rectangle at scene (5, 5) (Diagram::margin) of
  row header width + cols x colsize by column header height +
  rows x rowsize;
- an empty corner cell, then one cell per column along the top and one
  per row down the left (when shown);
- the title block below the border (or turned, on its right).
The export paints the scene with QGraphicsScene::render(), so the
painter's transform on the page is the scene's: a rectangle drawn at
local (5, 5) is the border or the background, and its CTM is the map
scene -> page. That is the exact way ("ctm"). When the PDF has lost the
painter's transforms (another program wrote it again), the frame is
measured on the page instead ("geometry"): the scale then comes from
the header cells, assuming QElectroTech's default 20 px column header,
and is less certain.

The paper size is never used: print margins and "fit to page" differ
between File > Print and --export-pdf.

All results are in scene pixels (QElectroTech's coordinates, y down);
Frame.to_scene maps page points there.
"""

import statistics

from pdf_reader import apply, inverse

MARGIN = 5.0                 # Diagram::margin
DEFAULT_HEADER = 20.0        # BorderProperties: column header height, row header width
TOL = 0.05                   # px: two edges in the scene are the same edge


class Rect:
    """An axis-aligned rectangle of the page, stroked or filled."""
    __slots__ = ("page", "local", "item", "stroked")

    def __init__(self, page, local, item, stroked):
        self.page, self.local, self.item, self.stroked = page, local, item, stroked


class Frame:
    """What the frame of one page says. Sizes in scene pixels; a field
    the page does not show (hidden headers) is None.

    method          "ctm" (exact), "geometry" (measured), or None
    to_scene        page point -> scene point (an affine matrix)
    to_page         its inverse
    border          (x, y, w, h) of the border
    cols, colsize, rows, rowsize, col_header_height, row_header_width
    titleblock      (x, y, w, h) or None; titleblock_edge "bottom"/"right"
    folio           (x, y, w, h): border and title block together
    notes           what could not be decided, for the open questions
    """

    def __init__(self):
        self.method = None
        self.to_scene = self.to_page = None
        self.border = None
        self.cols = self.colsize = self.rows = self.rowsize = None
        self.col_header_height = self.row_header_width = None
        self.titleblock = None
        self.titleblock_edge = None
        self.folio = None
        self.notes = []

    @property
    def found(self):
        return self.border is not None

    @property
    def titleblock_height(self):
        if not self.titleblock:
            return None
        return self.titleblock[3] if self.titleblock_edge == "bottom" else self.titleblock[2]

    def scene(self, x, y):
        """Scene coordinates of the page point (x, y)."""
        return apply(self.to_scene, x, y)

    def origin_of(self, ctm):
        """Scene coordinates of the local origin of an item painted
        under @p ctm: for an element, its position."""
        return self.scene(ctm[4], ctm[5])

    def as_dict(self):
        return {k: getattr(self, k) for k in (
            "method", "border", "cols", "colsize", "rows", "rowsize",
            "col_header_height", "row_header_width", "titleblock",
            "titleblock_edge", "titleblock_height", "folio", "notes")} | {
            "to_scene": list(self.to_scene) if self.to_scene else None}


def _rect_of(subpath):
    """(x0, y0, x1, y1) when @p subpath is an axis-aligned rectangle."""
    if not subpath.closed or subpath.has_curves():
        return None
    pts = [subpath.start] + [seg[2] for seg in subpath.segments]
    corners = []
    for p in pts:
        if not corners or abs(p[0] - corners[-1][0]) > 1e-6 or abs(p[1] - corners[-1][1]) > 1e-6:
            corners.append(p)
    if len(corners) == 5 and abs(corners[0][0] - corners[-1][0]) < 1e-6 \
            and abs(corners[0][1] - corners[-1][1]) < 1e-6:
        corners.pop()
    if len(corners) != 4:
        return None
    for i in range(4):
        a, b = corners[i], corners[(i + 1) % 4]
        if abs(a[0] - b[0]) > 1e-3 and abs(a[1] - b[1]) > 1e-3:
            return None
    xs, ys = [c[0] for c in corners], [c[1] for c in corners]
    if max(xs) - min(xs) < 1e-6 or max(ys) - min(ys) < 1e-6:
        return None
    return (min(xs), min(ys), max(xs), max(ys))


def _box(m, r):
    pts = [apply(m, r[0], r[1]), apply(m, r[2], r[1]), apply(m, r[2], r[3]), apply(m, r[0], r[3])]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return (min(xs), min(ys), max(xs), max(ys))


def rectangles(content):
    out = []
    for item in content.paths:
        try:
            back = inverse(item.ctm)
        except Exception:
            continue
        for sp in item.subpaths:
            r = _rect_of(sp)
            if r:
                out.append(Rect(r, _box(back, r), item, bool(item.stroke)))
    return out


def _near(a, b, tol=TOL):
    return abs(a - b) <= tol


def _snap(v, tol=0.02):
    r = round(v)
    return float(r) if abs(v - r) <= tol else v


DEFAULT_COLSIZE = 60.0
DEFAULT_ROWSIZE = 80.0


def _fit(length, wanted):
    """(count, size) dividing @p length into the size closest to @p wanted."""
    if length <= 0:
        return None, None
    n = max(1, int(round(length / wanted)))
    best = min((m for m in (n - 1, n, n + 1) if m >= 1), key=lambda m: abs(length / m - wanted))
    return best, round(length / best, 4)


def _default_grid(frame):
    """Columns and rows the page does not show: QElectroTech's defaults
    (60 and 80 px) fitted to the border, which still holds the hidden
    headers (20 px). An assumption, written into the notes."""
    bx, by, bw, bh = frame.border
    rhw = frame.row_header_width if frame.row_header_width is not None else DEFAULT_HEADER
    chh = frame.col_header_height if frame.col_header_height is not None else DEFAULT_HEADER
    if frame.cols is None:
        frame.cols, frame.colsize = _fit(bw - rhw, DEFAULT_COLSIZE)
        if frame.cols:
            exact = "" if abs(frame.colsize - DEFAULT_COLSIZE) < 1e-6 else " (does not divide evenly)"
            frame.notes.append(f"columns assumed: {frame.cols} x {frame.colsize:g} px, the default "
                               f"width {DEFAULT_COLSIZE:g} fitted to the border{exact}")
    if frame.rows is None:
        frame.rows, frame.rowsize = _fit(bh - chh, DEFAULT_ROWSIZE)
        if frame.rows:
            exact = "" if abs(frame.rowsize - DEFAULT_ROWSIZE) < 1e-6 else " (does not divide evenly)"
            frame.notes.append(f"rows assumed: {frame.rows} x {frame.rowsize:g} px, the default "
                               f"height {DEFAULT_ROWSIZE:g} fitted to the border{exact}")


def detect(content):
    """The Frame of a page from its PageContent."""
    frame = Frame()
    rects = rectangles(content)
    if not rects:
        frame.notes.append("no rectangle on the page: no frame")
        return frame

    # 1. the exact way: a rectangle painted at scene (5, 5)
    anchor = next((r for r in rects if _near(r.local[0], MARGIN, 0.01)
                   and _near(r.local[1], MARGIN, 0.01)
                   and r.local[2] - r.local[0] > 50 and r.local[3] - r.local[1] > 10), None)
    if anchor is not None:
        frame.method = "ctm"
        to_page = anchor.item.ctm
        frame.to_page = to_page
        frame.to_scene = inverse(to_page)
    else:
        if not _geometry_transform(frame, rects):
            return frame

    scene = [(_box(frame.to_scene, r.page), r) for r in rects]
    stroked = [(b, r) for b, r in scene if r.stroked]

    # 2. the border: the first stroked rectangle at (5, 5)
    border = next((b for b, r in stroked if _near(b[0], MARGIN, 0.5) and _near(b[1], MARGIN, 0.5)
                   and b[2] - b[0] > 50 and b[3] - b[1] > 10), None)
    if border is None:
        frame.notes.append("no border is drawn (border hidden?): columns, rows "
                           "and the folio size are unknown")
        background = next((b for b, r in scene if not r.stroked and _near(b[0], MARGIN, 0.5)
                           and _near(b[1], MARGIN, 0.5)), None)
        if background:
            frame.folio = _rect(background, shrink=1)
        return frame
    bx, by, bx1, by1 = (_snap(v) for v in border)
    frame.border = (bx, by, bx1 - bx, by1 - by)

    # 3. header cells
    cells = [b for b, r in stroked if b is not border
             and (b[2] - b[0]) < (bx1 - bx) * 0.75 and (b[3] - b[1]) < (by1 - by) * 0.75]
    corner = next((b for b in cells if _near(b[0], bx) and _near(b[1], by)), None)
    if corner is None:
        frame.notes.append("no header cells: the number and size of columns and "
                           "rows are unknown")
    else:
        rhw, chh = _snap(corner[2] - corner[0]), _snap(corner[3] - corner[1])
        frame.row_header_width, frame.col_header_height = rhw, chh
        columns = sorted({round(b[0], 2): b for b in cells
                          if _near(b[1], by) and _near(b[3] - b[1], chh)
                          and b[0] >= bx + rhw - TOL and b[2] <= bx1 + TOL}.values())
        rows = sorted({round(b[1], 2): b for b in cells
                       if _near(b[0], bx) and _near(b[2] - b[0], rhw)
                       and b[1] >= by + chh - TOL and b[3] <= by1 + TOL}.values(),
                      key=lambda b: b[1])
        if columns:
            frame.cols = len(columns)
            frame.colsize = _snap(statistics.median(b[2] - b[0] for b in columns))
            if not _near(bx + rhw + frame.cols * frame.colsize, bx1, 0.5):
                frame.notes.append("the column cells do not fill the border")
        else:
            frame.notes.append("column headers hidden: number and width of columns unknown")
        if rows:
            frame.rows = len(rows)
            frame.rowsize = _snap(statistics.median(b[3] - b[1] for b in rows))
            if not _near(by + chh + frame.rows * frame.rowsize, by1, 0.5):
                frame.notes.append("the row cells do not fill the border")
        else:
            frame.notes.append("row headers hidden: number and height of rows unknown")

    _default_grid(frame)

    # 4. the title block: what is drawn just outside the border
    below = [b for b, _ in stroked if b[1] >= by1 - TOL and b[0] >= bx - TOL and b[2] <= bx1 + TOL]
    right = [b for b, _ in stroked if b[0] >= bx1 - TOL and b[1] >= by - TOL and b[3] <= by1 + TOL]
    if below and (not right or len(below) >= len(right)):
        frame.titleblock_edge = "bottom"
        tb = below
    elif right:
        frame.titleblock_edge = "right"
        tb = right
    else:
        tb = None
        frame.notes.append("no title block drawn")
    if tb:
        x0, y0 = min(b[0] for b in tb), min(b[1] for b in tb)
        x1, y1 = max(b[2] for b in tb), max(b[3] for b in tb)
        frame.titleblock = tuple(_snap(v) for v in (x0, y0, x1 - x0, y1 - y0))
    fx0, fy0 = bx, by
    fx1 = max(bx1, frame.titleblock[0] + frame.titleblock[2]) if tb else bx1
    fy1 = max(by1, frame.titleblock[1] + frame.titleblock[3]) if tb else by1
    frame.folio = (fx0, fy0, _snap(fx1 - fx0), _snap(fy1 - fy0))
    return frame


def _rect(b, shrink=0):
    return (_snap(b[0]), _snap(b[1]), _snap(b[2] - b[0] - shrink), _snap(b[3] - b[1] - shrink))


def _geometry_transform(frame, rects):
    """Scene transform from the shape of the frame alone (the page's
    transforms are lost). The border is the first stroked rectangle; the
    scale comes from the column header, taken to be 20 px high."""
    stroked = [r for r in rects if r.stroked]
    if not stroked:
        frame.notes.append("no stroked rectangle: no frame")
        return False
    first = stroked[0].page
    x0, y0, x1, y1 = first
    corner = next((r.page for r in stroked[1:] if _near(r.page[0], x0, 0.05)
                   and _near(r.page[3], y1, 0.05)
                   and (r.page[2] - r.page[0]) < (x1 - x0) / 4), None)
    if corner is not None:
        k = (corner[3] - corner[1]) / DEFAULT_HEADER
        frame.notes.append("scale measured from the column header, assumed "
                           f"{DEFAULT_HEADER:g} px high: {k:.5f} pt/px")
    else:
        k = 0.75
        frame.notes.append("scale unknown (no header cells): assumed 96 dpi, 0.75 pt/px")
    # page (y up) -> scene (y down), border top-left at (5, 5)
    frame.method = "geometry"
    frame.to_scene = (1 / k, 0.0, 0.0, -1 / k, MARGIN - x0 / k, MARGIN + y1 / k)
    frame.to_page = inverse(frame.to_scene)
    return True
