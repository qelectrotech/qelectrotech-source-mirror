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
"""Debugging aid of the PDF import: what the reader sees on each page.

    python pdf_dump.py <file.pdf> <folder> [--pages 1,3-5]

Per page it writes <folder>/<name>_pNN.json (the frame, and every
stroke, fill, text and image in scene coordinates) and
<folder>/<name>_pNN.svg, the same geometry drawn in scene coordinates
with the detected frame in colour: border red, header cells blue, title
block green, text positions as orange marks. Open the SVG next to the
PNG that QElectroTech exports for the same folio to see whether the
reading is right.
"""

import json
import math
import os
import sys
from xml.sax.saxutils import escape

import frame as F
import pdf_reader as R


def _pt(fr, p):
    x, y = fr.scene(*p)
    return round(x, 3), round(y, 3)


def _segments(fr, sp):
    out = [["M", *_pt(fr, sp.start)]]
    for seg in sp.segments:
        if seg[0] == "L":
            out.append(["L", *_pt(fr, seg[2])])
        else:
            out.append(["C", *_pt(fr, seg[2]), *_pt(fr, seg[3]), *_pt(fr, seg[4])])
    if sp.closed:
        out.append(["Z"])
    return out


def _svg_d(segments):
    return " ".join(s[0] + " " + " ".join(f"{v:g}" for v in s[1:]) for s in segments)


def _hex(color):
    if not color:
        return "none"
    return "#" + "".join(f"{max(0, min(255, round(c * 255))):02x}" for c in color)


def dump_page(page, fr, content):
    scale = R.scale_of(fr.to_scene) if fr.to_scene else 1.0
    paths = []
    for it in content.paths:
        paths.append({
            "index": it.index, "stroke": bool(it.stroke), "fill": it.fill,
            "width": round(it.width * scale, 3), "color": _hex(it.color),
            "fill_color": _hex(it.fill_color) if it.fill else None,
            "dash": [round(v * scale, 3) for v in it.dash[0]] if it.dash else None,
            "origin": [round(v, 3) for v in fr.origin_of(it.ctm)],
            "group": list(it.group),
            "subpaths": [_segments(fr, sp) for sp in it.subpaths]})
    texts = [{"index": t.index, "text": t.text, "raw": t.raw.hex(), "font": t.font,
              "base_font": t.base_font, "size": round(t.size * scale, 3),
              "at": list(_pt(fr, t.origin)), "end": list(_pt(fr, t.end)),
              "origin": [round(v, 3) for v in fr.origin_of(t.ctm)], "group": list(t.group)}
             for t in content.texts]
    images = [{"index": i.index, "name": i.name, "corners": [list(_pt(fr, c)) for c in i.corners],
               "pixels": [i.width, i.height]} for i in content.images]
    links = [{"rect": [list(_pt(fr, (l.rect[0], l.rect[1]))), list(_pt(fr, (l.rect[2], l.rect[3])))],
              "dest": repr(l.dest), "uri": l.uri} for l in page.links()]
    return {"page": page.index + 1, "media_box": page.media_box, "frame": fr.as_dict(),
            "counts": {"strokes": len(content.strokes), "fills": len(content.fills),
                       "texts": len(texts), "images": len(images), "links": len(links),
                       "clips": content.clips},
            "paths": paths, "texts": texts, "images": images, "links": links}


def svg_page(data, fr):
    if fr.folio:
        x, y, w, h = fr.folio
    else:
        x, y, w, h = 0, 0, 1200, 900
    pad = 10
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{x - pad} {y - pad} {w + 2 * pad} {h + 2 * pad}" '
           f'width="{w + 2 * pad}" height="{h + 2 * pad}">',
           f'<rect x="{x - pad}" y="{y - pad}" width="{w + 2 * pad}" height="{h + 2 * pad}" fill="white"/>']
    for p in data["paths"]:
        d = " ".join(_svg_d(sp) for sp in p["subpaths"])
        fill = p["fill_color"] if p["fill"] else "none"
        rule = ' fill-rule="evenodd"' if p["fill"] == "evenodd" else ""
        stroke = p["color"] if p["stroke"] else "none"
        dash = f' stroke-dasharray="{" ".join(f"{v:g}" for v in p["dash"])}"' if p["dash"] else ""
        out.append(f'<path d="{d}" fill="{fill}"{rule} stroke="{stroke}" '
                   f'stroke-width="{max(p["width"], 0.3):g}"{dash}/>')
    for t in data["texts"]:
        (tx, ty), (ex, ey) = t["at"], t["end"]
        out.append(f'<line x1="{tx}" y1="{ty}" x2="{ex}" y2="{ey}" stroke="orange" stroke-width="0.8"/>')
        out.append(f'<circle cx="{tx}" cy="{ty}" r="1.2" fill="orange"/>')
        if t["text"]:
            angle = math.degrees(math.atan2(ey - ty, ex - tx)) if (ex, ey) != (tx, ty) else 0
            turn = f' transform="rotate({angle:.1f} {tx} {ty})"' if abs(angle) > 0.5 else ""
            out.append(f'<text x="{tx}" y="{ty}" font-size="{t["size"]:g}" fill="#c05000" '
                       f'font-family="sans-serif" opacity="0.8"{turn}>{escape(t["text"])}</text>')
    for im in data["images"]:
        pts = " ".join(f"{a},{b}" for a, b in im["corners"])
        out.append(f'<polygon points="{pts}" fill="none" stroke="purple" stroke-dasharray="4 2"/>')
    # the detected frame
    if fr.border:
        bx, by, bw, bh = fr.border
        out.append(f'<rect x="{bx}" y="{by}" width="{bw}" height="{bh}" fill="none" '
                   f'stroke="red" stroke-width="2" opacity="0.7"/>')
        if fr.col_header_height:
            c, r = fr.row_header_width, fr.col_header_height
            for i in range(fr.cols or 0):
                out.append(f'<rect x="{bx + c + i * fr.colsize}" y="{by}" width="{fr.colsize}" '
                           f'height="{r}" fill="blue" fill-opacity="0.12" stroke="blue" stroke-width="0.8"/>')
            for i in range(fr.rows or 0):
                out.append(f'<rect x="{bx}" y="{by + r + i * fr.rowsize}" width="{c}" '
                           f'height="{fr.rowsize}" fill="blue" fill-opacity="0.12" stroke="blue" stroke-width="0.8"/>')
    if fr.titleblock:
        tx, ty, tw, th = fr.titleblock
        out.append(f'<rect x="{tx}" y="{ty}" width="{tw}" height="{th}" fill="green" '
                   f'fill-opacity="0.1" stroke="green" stroke-width="2"/>')
    out.append("</svg>")
    return "\n".join(out)


def _page_list(spec, count):
    if not spec:
        return list(range(count))
    out = []
    for part in spec.split(","):
        a, _, b = part.partition("-")
        out += list(range(int(a) - 1, int(b or a)))
    return [i for i in out if 0 <= i < count]


def main(argv):
    spec = None
    if "--pages" in argv:
        k = argv.index("--pages")
        spec = argv[k + 1] if k + 1 < len(argv) else None
        del argv[k:k + 2]
    if len(argv) < 2:
        print(__doc__.strip().split("\n\n")[1], file=sys.stderr)
        return 2
    source, folder = argv[0], argv[1]
    try:
        doc = R.PdfDocument.open(source)
        R.check_creator(doc)
    except (OSError, R.PdfError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    os.makedirs(folder, exist_ok=True)
    name = os.path.splitext(os.path.basename(source))[0]
    pages = doc.pages()
    for i in _page_list(spec, len(pages)):
        page = pages[i]
        content = page.content()
        fr = F.detect(content)
        if fr.to_scene is None:     # no frame: draw the page as it is, y down
            fr.to_scene = (1.0, 0.0, 0.0, -1.0, 0.0, page.media_box[3])
        data = dump_page(page, fr, content)
        stem = os.path.join(folder, f"{name}_p{i + 1:02d}")
        with open(stem + ".json", "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False, indent=1)
        with open(stem + ".svg", "w", encoding="utf-8") as f:
            f.write(svg_page(data, fr))
        c = data["counts"]
        print(f"page {i + 1}: frame {fr.method or 'not found'}, cols {fr.cols} x {fr.colsize}, "
              f"rows {fr.rows} x {fr.rowsize}, {c['strokes']} strokes, {c['fills']} fills, "
              f"{c['texts']} texts, {c['images']} images, {c['links']} links")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
