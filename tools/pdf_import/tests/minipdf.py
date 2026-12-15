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
"""Small PDFs the tests write themselves: the cases the exported
examples do not cover (another creator, a broken xref, encryption,
hidden headers, a title block on the right, transforms baked in, an
attached project, files made to hang or fill the memory)."""

import hashlib
import math
import re
import zlib


def utf16(text):
    return b"(" + b"\xfe\xff" + text.encode("utf-16-be") + b")"


def build(content, creator="QElectroTech", media=(0, 0, 781, 533), encrypt=False,
          break_xref=False, filter_name=b"/FlateDecode", resources=b"<< >>", extra=None,
          names_object=False, packed=None):
    """A one-page PDF with @p content as its content stream (@p packed:
    the bytes of the stream as they are, instead). @p names_object: the
    catalog names an empty name dictionary of its own, object 6, as Qt
    writes it (@p extra then starts at object 7)."""
    if packed is not None:
        data = packed
    else:
        data = zlib.compress(content) if filter_name == b"/FlateDecode" else content
    objs = [
        b"<< /Title () /Creator " + utf16(creator) + b" /Producer " + utf16("Qt 6.12.1") + b" >>",
        b"<< /Type /Catalog /Pages 3 0 R" + (b" /Names 6 0 R" if names_object else b"") + b" >>",
        b"<< /Type /Pages /Kids [4 0 R] /Count 1 >>",
        b"<< /Type /Page /Parent 3 0 R /Contents 5 0 R /Resources " + resources
        + b" /MediaBox [" + " ".join(str(v) for v in media).encode() + b"] >>",
        b"<< /Length " + str(len(data)).encode() + b" /Filter " + filter_name
        + b" >>\nstream\n" + data + b"\nendstream",
    ]
    if names_object:
        objs.append(b"<< >>")
    objs += extra or []
    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = []
    for i, body in enumerate(objs, 1):
        offsets.append(len(out))
        out += f"{i} 0 obj\n".encode() + body + b"\nendobj\n"
    xref = len(out)
    out += f"xref\n0 {len(objs) + 1}\n0000000000 65535 f \n".encode()
    for off in offsets:
        out += f"{off:010d} 00000 n \n".encode()
    trailer = f"trailer\n<< /Size {len(objs) + 1} /Root 2 0 R /Info 1 0 R".encode()
    if encrypt:
        trailer += b" /Encrypt << /Filter /Standard /V 1 /R 2 >>"
    out += trailer + b" >>\n"
    out += b"startxref\n" + str(xref + (777 if break_xref else 0)).encode() + b"\n%%EOF\n"
    return bytes(out)


def folio(cols=17, colsize=60, rows=8, rowsize=80, show_cols=True, show_rows=True,
          titleblock="bottom", tb_size=50, baked=False, scale=1.0, elements=(), wires=(),
          dots=(), wire_texts=(), texts=()):
    """The content stream of a folio drawn the way QElectroTech's export
    draws it: the page matrix, the scene fitted below a cm, the border at
    (5, 5), the header cells, the title block and one element at (100, 90)
    (a line and a circle). With @p baked the scene transform is applied
    to the coordinates instead (as a program rewriting the PDF would).
    @p elements: more elements, as (matrix in the scene, subpaths in
    symbol_index's form), each drawn below a cm of its own. @p wires:
    conductors, polylines in scene coordinates drawn at the scene's level
    as QElectroTech draws them; @p dots: junction dots (x, y) of 3 px.
    An element may have a third item: its texts, drawn after it below its
    own cm as text fields are (field_text()), in the font text_font()
    names /F2. @p wire_texts: {wire index: [wire_text(...)]}, drawn right
    after their wire as a conductor's texts are; @p texts: texts of the
    folio (wire_text(...) too), drawn last."""
    hw = hh = 20
    w, h = hw + cols * colsize, hh + rows * rowsize
    fw = w + (tb_size if titleblock == "right" else 0)
    fh = h + (tb_size if titleblock == "bottom" else 0)
    page_h = (fh + 1) * 0.75
    s = scale
    ops = []
    base = (0.75, 0, 0, -0.75, 0, page_h)
    fit = (s, 0, 0, s, -5 * s, -5 * s)

    def mat(m, n):
        a, b, c, d, e, f = m
        A, B, C, D, E, F = n
        return (a * A + b * C, a * B + b * D, c * A + d * C, c * B + d * D,
                e * A + f * C + E, e * B + f * D + F)

    def cm(m):
        return " ".join(f"{v:.6f}" for v in m) + " cm"

    scene = mat(fit, base)

    def rect(x, y, rw, rh, under=None):
        if not baked:
            return f"{x} {y} {rw} {rh} re S"
        m = mat(under, scene) if under else scene
        pts = [(x, y), (x + rw, y), (x + rw, y + rh), (x, y + rh)]
        pts = [(m[0] * px + m[2] * py + m[4], m[1] * px + m[3] * py + m[5]) for px, py in pts]
        return (f"{pts[0][0]:.4f} {pts[0][1]:.4f} m " + " ".join(f"{p[0]:.4f} {p[1]:.4f} l" for p in pts[1:])
                + " h S")

    ops.append("/CSp cs /CSp CS")
    if not baked:
        ops.append(cm(base))
        ops.append("q " + cm(fit) + " 1 1 1 rg 5 5 %d %d re f Q" % (fw + 1, fh + 1))
        ops.append("q " + cm(fit) + " 0 0 0 RG 1 w 2 J 2 j [] 0 d")
    else:
        ops.append("q 0 0 0 RG 0.75 w")
    ops.append(rect(5, 5, w, h))
    if show_cols or show_rows:
        ops.append(rect(5, 5, hw, hh))
    if show_cols:
        for i in range(cols):
            ops.append(rect(5 + hw + i * colsize, 5, colsize, hh))
            if not baked:
                ops.append(f"BT /F1 12 Tf 1 0 0 -1 0 0 Tm {5 + hw + i * colsize + 26} -19 Td <00{i + 1:02X}> Tj ET")
    if show_rows:
        for i in range(rows):
            ops.append(rect(5, 5 + hh + i * rowsize, hw, rowsize))
    ops.append("Q")
    # the title block, drawn in its own coordinates
    if titleblock == "bottom":
        tb = (1, 0, 0, 1, 5, 5 + h)
        cells = [(0, 0, w // 3, tb_size), (w // 3, 0, w - w // 3, tb_size)]
    else:
        tb = (0, -1, 1, 0, 5 + w, 5 + h)     # turned by -90 degrees
        cells = [(0, 0, h // 2, tb_size), (h // 2, 0, h - h // 2, tb_size)]
    if not baked:
        ops.append("q " + cm(mat(tb, fit)) + " 0 0 0 RG 1 w")
        ops += [rect(*c) for c in cells]
        ops.append("Q")
    else:
        ops.append("q 0 0 0 RG")
        ops += [rect(*c, under=tb) for c in cells]
        ops.append("Q")
    # an element at (100, 90): a line and a circle of radius 2.5
    el = (1, 0, 0, 1, 100, 90)
    k = 1.38071187
    if not baked:
        ops.append("q " + cm(mat(el, fit)) + " 0 0 0 RG 1 w [4 2] 0 d 0 0 m 0 20 l S [] 0 d "
                   f"2.5 0 m 2.5 {k} {k} 2.5 0 2.5 c -{k} 2.5 -2.5 {k} -2.5 0 c "
                   f"-2.5 -{k} -{k} -2.5 0 -2.5 c {k} -2.5 2.5 -{k} 2.5 0 c h B* Q")
    for m, subpaths, *more in elements:
        if baked:
            continue
        body = []
        for start, segs, closed in subpaths:
            body.append(f"{start[0]:.4f} {start[1]:.4f} m")
            for seg in segs:
                pts = " ".join(f"{x:.4f} {y:.4f}" for x, y in seg[2:])
                body.append(pts + (" l" if seg[0] == "L" else " c"))
            if closed:
                body.append("h")
        ops.append("q " + cm(mat(m, fit)) + " 0 0 0 RG 1 w " + " ".join(body) + " S Q")
        for x, y, text, size, angle in (more[0] if more else ()):
            ops.append(_text_op(cm(mat(m, fit)), x, y, text, size, angle))
    if not baked:
        for i, points in enumerate(wires):
            path = f"{points[0][0]} {points[0][1]} m " + " ".join(f"{x} {y} l" for x, y in points[1:])
            ops.append("q " + cm(fit) + " 0 0 0 RG 1 w 2 J 0 j " + path + " S Q")
            for t in dict(wire_texts).get(i, ()):
                ops.append(_text_op(cm(fit), *t))
        for x, y in dots:
            r, k = 1.5, 1.5 * 0.5522847498
            ops.append("q " + cm(fit) + " 0 0 0 rg "
                       f"{x + r} {y} m {x + r} {y + k} {x + k} {y + r} {x} {y + r} c "
                       f"{x - k} {y + r} {x - r} {y + k} {x - r} {y} c "
                       f"{x - r} {y - k} {x - k} {y - r} {x} {y - r} c "
                       f"{x + k} {y - r} {x + r} {y - k} {x + r} {y} c h f Q")
        for t in texts:
            ops.append(_text_op(cm(fit), *t))
    return " \n".join(ops).encode()


def _text_op(under, x, y, text, size, angle):
    a = math.radians(angle)
    tm = (size * math.cos(a), size * math.sin(a), size * math.sin(a), -size * math.cos(a), x, y)
    hexa = "".join(f"{ord(c):04X}" for c in text)
    return ("q " + under + " 0 0 0 rg BT /F2 1 Tf " + " ".join(f"{v:.6f}" for v in tm)
            + f" Tm <{hexa}> Tj ET Q")


def wire_text(cx, cy, text, size_pt=9, angle=0):
    """A text of the scene whose glyphs are centred on (@p cx, @p cy),
    along its baseline, in the font text_font() names (every glyph 0.556
    em wide): (baseline start, text, size in px, angle)."""
    size = size_pt / 0.75
    half = len(text) * 0.556 * size / 2
    a = math.radians(angle)
    return cx - half * math.cos(a), cy - half * math.sin(a), text, size, angle


def _hex_string(raw):
    return b"<" + raw.hex().upper().encode() + b">"


def _text_string(text):
    return _hex_string(b"\xfe\xff" + text.encode("utf-16-be"))


def attach(pdf, name, data, size=None, checksum=None, params=True, more=()):
    """@p pdf (from build()) with @p data attached as QElectroTech attaches
    a project (sources/pdf_links.cpp, embedFile()): an incremental update
    with the embedded file, its file specification (/AFRelationship
    /Source) and the catalog anew, with /AF and /Names /EmbeddedFiles
    (in its name dictionary when it has one of its own). @p size and
    @p checksum: other values to state than the true ones; @p params
    False: no /Params at all. @p more: further attachments after this
    one, as dictionaries of these same arguments."""
    files = [dict(name=name, data=data, size=size, checksum=checksum, params=params)]
    files += [dict(dict(size=None, checksum=None, params=True), **f) for f in more]
    xref = int(re.search(rb"startxref\s+(\d+)\s+%%EOF\s*$", pdf).group(1))
    trailer = pdf[pdf.index(b"trailer", xref):pdf.rindex(b"startxref")].strip()
    count = int(re.search(rb"/Size (\d+)", trailer).group(1))
    rows = pdf.index(b"\n", xref + 5) + 1

    def dictionary(num):
        at = int(pdf[rows + 20 * num:rows + 20 * num + 10])
        return pdf[pdf.index(b"<<", at):pdf.index(b"endobj", at)].strip()

    for k, f in enumerate(files):
        f["file"], f["spec"] = count + 2 * k, count + 2 * k + 1
        f["ref"] = f"{f['spec']} 0 R".encode()
    embedded = (b"/EmbeddedFiles << /Names ["
                + b" ".join(_text_string(f["name"]) + b" " + f["ref"] for f in files) + b"] >>\n")
    catalog = dictionary(2)
    changed = {}
    names = re.search(rb"/Names (\d+) 0 R", catalog)
    if names:
        changed[int(names.group(1))] = dictionary(int(names.group(1)))[:-2] + embedded + b">>"
    else:
        catalog = catalog[:-2] + b"/Names << " + embedded + b">>\n>>"
    changed[2] = catalog[:-2] + b"/AF [" + b" ".join(f["ref"] for f in files) + b"]\n>>"
    update = bytearray(b"" if pdf.endswith(b"\n") else b"\n")
    offsets = {}

    def obj(num, body):
        offsets[num] = len(pdf) + len(update)
        update.extend(f"{num} 0 obj\n".encode() + body + b"\nendobj\n")

    for f in files:
        packed = zlib.compress(f["data"], 9)
        md5 = hashlib.md5(f["data"]).digest() if f["checksum"] is None else f["checksum"]
        stated = len(f["data"]) if f["size"] is None else f["size"]
        params = (b"\n/Params << /Size " + str(stated).encode() + b" /CheckSum "
                  + _hex_string(md5) + b" >>") if f["params"] else b""
        obj(f["file"], b"<<\n/Type /EmbeddedFile\n/Subtype /application#2Fxml\n/Filter "
            b"/FlateDecode\n/Length " + str(len(packed)).encode() + params
            + b"\n>>\nstream\n" + packed + b"\nendstream")
        obj(f["spec"], b"<<\n/Type /Filespec\n/F "
            + _hex_string(f["name"].encode("ascii", "replace"))
            + b"\n/UF " + _text_string(f["name"]) + b"\n/Desc "
            + _text_string("QElectroTech project")
            + b"\n/AFRelationship /Source\n/EF << /F " + f"{f['file']} 0 R".encode() + b" /UF "
            + f"{f['file']} 0 R".encode() + b" >>\n>>")
    for num in sorted(changed):
        obj(num, changed[num])
    new_xref = len(pdf) + len(update)
    update += b"xref\n"
    for num in sorted(offsets):
        update += f"{num} 1\n{offsets[num]:010d} 00000 n \n".encode()
    trailer = re.sub(rb"/Size \d+", f"/Size {count + 2 * len(files)}".encode(), trailer)
    update += trailer[:-2] + f"/Prev {xref}\n>>".encode()
    update += b"\nstartxref\n" + str(new_xref).encode() + b"\n%%EOF\n"
    return pdf + bytes(update)


def deflate_zeros(size, chunk=1 << 20):
    """@p size zero bytes deflated, made a piece at a time: a few kB that
    inflate to @p size (a "zip bomb")."""
    z = zlib.compressobj(9)
    out = bytearray()
    block = bytes(min(chunk, size))
    left = size
    while left > 0:
        out += z.compress(block[:min(chunk, left)])
        left -= chunk
    return bytes(out + z.flush())


ASCENT = 0.905      # em, Liberation Sans


def field_text(x, y, text, size_pt, angle=0):
    """A text of an element as QElectroTech draws a text field whose pos
    is (@p x, @p y) in the element: (baseline start, text, size in px,
    angle) for folio(elements=[(m, subpaths, [field_text(...)])])."""
    size = size_pt / 0.75
    a = math.radians(angle)
    dx, dy = 4.0, 4.0 + ASCENT * size
    return (x + dx * math.cos(a) - dy * math.sin(a), y + dx * math.sin(a) + dy * math.cos(a),
            text, size, angle)


def text_font():
    """Resources naming /F2, a Type0 font whose codes are the Unicode
    code points of the ASCII characters, with a font descriptor stating
    its ascent: objects 6, 7 and 8, for build(extra=)."""
    cmap = b"1 beginbfrange\n<0020> <007E> <0020>\nendbfrange"
    res = b"<< /Font << /F2 6 0 R >> >>"
    extra = [
        b"<< /Type /Font /Subtype /Type0 /BaseFont /LiberationSans /Encoding /Identity-H "
        b"/DescendantFonts [8 0 R] /ToUnicode 7 0 R >>",
        b"<< /Length " + str(len(cmap)).encode() + b" >>\nstream\n" + cmap + b"\nendstream",
        b"<< /Type /Font /Subtype /CIDFontType2 /BaseFont /LiberationSans /DW 556 "
        b"/FontDescriptor << /Type /FontDescriptor /Ascent " + str(ASCENT * 1000).encode()
        + b" /Descent -212 >> >>",
    ]
    return res, extra


def font_resources(cmap, widths=b"[0 [500 500]]"):
    """Resources naming /F1, a Type0 font with @p cmap as its ToUnicode
    map and @p widths as its /W: objects 6, 7 and 8, for build(extra=)."""
    res = b"<< /Font << /F1 6 0 R >> >>"
    extra = [
        b"<< /Type /Font /Subtype /Type0 /BaseFont /LiberationSans /Encoding /Identity-H "
        b"/DescendantFonts [8 0 R] /ToUnicode 7 0 R >>",
        b"<< /Length " + str(len(cmap)).encode() + b" >>\nstream\n" + cmap + b"\nendstream",
        b"<< /Type /Font /Subtype /CIDFontType2 /BaseFont /LiberationSans /DW 1000 /W "
        + widths + b" >>",
    ]
    return res, extra
