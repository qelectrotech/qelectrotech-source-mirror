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
"""The texts drawn with an element, read back into its label, its
information and its text fields.

QElectroTech paints an element's texts after its drawing, each under a
transform that only moves and turns the element's own
(symbol_match.Match.texts holds them):

- the static texts of its definition (<text>), part of its drawing;
- its text fields (DynamicElementTextItem): those its definition has
  (<dynamic_text>, in that order) and those added on the folio. A field
  shows a text of its own (UserText), an information of the element
  such as its label (ElementInfo) or a formula (CompositeText).

The PDF shows only the strings, where they stand, turned and sized: not
which field drew them. A field is a QGraphicsTextItem: its pos is the
top left of its box, the box has a margin of 4 px and the baseline lies
the font's ascent below the top of the text, so a field's pos is found
back from the PDF to a fraction of a pixel. A text standing where a
field of the definition starts is taken as that field; the label is
looked for among the others (label_of()); what is left stays a text of
the element, where the PDF has it.
"""

import math
import re

import pdf_reader as R
import wires as W

MARGIN = 4.0            # px: the document margin of a QGraphicsTextItem
PT_PER_PX = 0.75        # a font of 9 pt is 12 px high in the scene
ASCENT = 0.905          # em, when the PDF does not say (Liberation Sans)
REPORTS = ("next_report", "previous_report")
NO_INFO = ("formula", "formula_id")   # informations QElectroTech computes itself
FIELD_DISTANCE = 1.5    # px between a text and where a field starts
# a label away from its field: the largest text that looks like one
# (label_of()); off, only a text where the label field starts is read
LARGEST_LABEL = True
SIZE_SLACK = 0.6        # pt between the size of a text and of a field
# what a label looks like: one word with a letter (Q1, KM12, -X3, 4Q1,
# XE:2, H1.2), not a value with its unit (63A, 230VAC, 400/230V, 2,5mm²)
LABEL = re.compile(r"^[-+=]?[\w.:/+-]{1,12}$")
VALUE = re.compile(r"^[\d.,/]+\s*[µmkM]?(A|V|VA|VAC|VDC|W|Hz|HZ|Ω|mm²|mm2|%)$")


class LocalText:
    """A text drawn with an element, in the element's own coordinates.

    text        the string, stripped
    x, y        where a text field showing it starts (its pos)
    rotation    its turn in the element, degrees clockwise, 0..360
    size        font size in points
    scene       its pos on the folio, and anchor: its baseline start
    item        the pdf_reader.TextItem
    """
    __slots__ = ("text", "x", "y", "rotation", "size", "scene", "anchor", "item")

    def __init__(self, **kw):
        for k in self.__slots__:
            setattr(self, k, kw.get(k))


def _rotate(x, y, degrees):
    a = math.radians(degrees)
    return x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)


def scene_text(fr, t):
    """(anchor, angle, size in px) of a TextItem on the folio: its
    baseline start, its turn (degrees clockwise) and its height."""
    sx, sy = R.apply(fr.to_scene, *t.origin)
    ex, ey = R.apply(fr.to_scene, t.origin[0] + t.direction[0], t.origin[1] + t.direction[1])
    scale = math.hypot(ex - sx, ey - sy) or 1.0
    angle = math.degrees(math.atan2(ey - sy, ex - sx))
    return (sx, sy), angle, t.size * scale


def _box_start(anchor, angle, size_px, ascent):
    """The pos of a text item whose baseline starts at @p anchor."""
    dx, dy = _rotate(MARGIN, MARGIN + ascent * size_px, angle)
    return anchor[0] - dx, anchor[1] - dy


def _turn(degrees):
    r = round(degrees, 1) % 360
    return 0.0 if abs(r - 360) < 0.05 else r


def free_text(fr, t):
    """A LocalText of a text drawn by itself on the folio: x, y and
    rotation in the scene."""
    anchor, angle, size_px = scene_text(fr, t)
    x, y = _box_start(anchor, angle, size_px, t.ascent or ASCENT)
    return LocalText(text=(t.text or "").strip(), x=x, y=y, rotation=_turn(angle),
                     size=round(size_px * PT_PER_PX * 2) / 2, scene=(x, y), anchor=anchor,
                     item=t)


def local_texts(m, fr):
    """The texts of the element @p m (a Match), as LocalText, in the
    order they were drawn; texts without a readable string are left out
    (a font without a character map)."""
    out = []
    for t in m.texts:
        if not (t.text or "").strip():
            continue
        anchor, angle, size_px = scene_text(fr, t)
        a = math.radians(angle)
        lx, ly = W.local_of(m, *anchor)
        lx2, ly2 = W.local_of(m, anchor[0] + math.cos(a), anchor[1] + math.sin(a))
        local_angle = math.degrees(math.atan2(ly2 - ly, lx2 - lx))
        x, y = _box_start((lx, ly), local_angle, size_px, t.ascent or ASCENT)
        out.append(LocalText(text=t.text.strip(), x=x, y=y, rotation=_turn(local_angle),
                             size=round(size_px * PT_PER_PX * 2) / 2,
                             scene=_box_start(anchor, angle, size_px, t.ascent or ASCENT),
                             anchor=anchor, item=t))
    return out


class ElementTexts:
    """What becomes of the texts of one element.

    static      texts its definition draws itself: nothing to do
    label       the LocalText of its label, or None
    infos       information key -> LocalText (the label apart)
    shown       field index -> LocalText: a field showing another text
                (a user text changed, or a formula: made a user text)
    moved       field index -> LocalText: a field drawn elsewhere
    cleared     field indexes: user fields the PDF does not show
    added       LocalTexts left: texts of the element, where the PDF has
                them (the label among them when no field shows it)
    label_added True when the label is the first of added
    label_how   "field" (where its field starts), "moved" (its field
                stands elsewhere) or "added" (the definition has no
                label field), None without a label
    unread      True when the element shows texts but none was taken
                for its label: they stay texts of the element
    references  the texts of a folio report: the position of the report
                it is linked to, which QElectroTech writes once the
                reports are linked again (cross references: not read yet)
    """

    def __init__(self):
        self.static, self.label, self.infos, self.references = [], None, {}, []
        self.shown, self.moved, self.cleared, self.added = {}, {}, [], []
        self.label_added, self.label_how, self.unread = False, None, False


def _nearest(texts, x, y, limit=None, used=()):
    best, bd = None, limit if limit is not None else math.inf
    for t in texts:
        if id(t) in used:
            continue
        d = math.hypot(t.x - x, t.y - y)
        if d <= bd:
            best, bd = t, d
    return best


def looks_like_label(text):
    return (len(text) > 1 and bool(LABEL.match(text)) and any(c.isalpha() for c in text)
            and not VALUE.match(text))


def label_of(texts, field=None, terminals=()):
    """The text taken for the label among @p texts (LocalTexts no field
    of the definition explains), or None: one that looks like a label
    and is no name of the element's @p terminals; of these the largest
    (a label is written larger than the marks of the terminals), then
    with the definition's label @p field the nearest to where it starts,
    else the nearest to the element's origin. A text that does not look
    like a label is never taken, even alone by its element: on the
    examples that guessed as many labels wrong as right."""
    names = {n for n in terminals if n}
    looks = [t for t in texts if looks_like_label(t.text) and t.text not in names]
    if not looks:
        return None
    if field is not None and field.get("size"):
        sized = [t for t in looks if abs(t.size - field["size"]) <= SIZE_SLACK]
        looks = sized or looks
    top = max(t.size for t in looks)
    looks = [t for t in looks if t.size >= top - SIZE_SLACK]
    if field is not None:
        return _nearest(looks, field["x"], field["y"])
    return _nearest(looks, 0.0, 0.0)


def read(record, texts, largest=None):
    """The ElementTexts of an element placed with the index @p record
    (None for an element of the project only) from its @p texts
    (local_texts()). @p largest: whether a label away from its field is
    looked for (LARGEST_LABEL when None).

    A slave (a contact, say) gets no label: QElectroTech shows the label
    of the master it is linked to in its label field, and nothing while
    it is not linked, so the text the PDF shows there stays a text of
    the element until the cross references are read."""
    largest = LARGEST_LABEL if largest is None else largest
    slave = bool(record) and record.get("link_type") == "slave"
    out = ElementTexts()
    used = set()
    statics = record["texts"] if record else []
    fields = record.get("fields", []) if record else []
    for st in statics:
        want = (st["text"] or "").strip()
        if not want:
            continue
        hit = _nearest([t for t in texts if t.text == want], st["x"], st["y"], used=used)
        if hit is not None:
            used.add(id(hit))
            out.static.append(hit)
    if record and record.get("link_type") in REPORTS:
        out.references = [t for t in texts if id(t) not in used]
        return out
    found = {}
    for i, f in enumerate(fields):
        hit = _nearest(texts, f["x"], f["y"], FIELD_DISTANCE, used)
        if hit is not None:
            used.add(id(hit))
            found[i] = hit
    for i, f in enumerate(fields):
        hit = found.get(i)
        if f["from"] == "UserText" and hit is None and f["text"].strip():
            # a user field moved: its own text elsewhere
            hit = _nearest([t for t in texts if t.text == f["text"].strip()], f["x"], f["y"],
                           used=used)
            if hit is not None:
                used.add(id(hit))
                out.moved[i] = hit
            else:
                out.cleared.append(i)
            continue
        if hit is None:
            continue
        if f["from"] == "ElementInfo" and f["info"] and f["info"] not in NO_INFO:
            if f["info"] == "label":
                if slave:
                    used.discard(id(hit))
                else:
                    out.label, out.label_how = hit, "field"
            else:
                out.infos[f["info"]] = hit
        elif f["from"] != "UserText" or hit.text != f["text"].strip():
            # a user text changed, a formula, or an information
            # QElectroTech computes: shown as the PDF has it
            out.shown[i] = hit
    rest = [t for t in texts if id(t) not in used]
    if out.label is None and not slave and largest:
        index = next((i for i, f in enumerate(fields)
                      if f["from"] == "ElementInfo" and f["info"] == "label"
                      and i not in found), None)
        hit = label_of(rest, fields[index] if index is not None else None,
                       [t["name"] for t in record["terminals"]] if record else ())
        if hit is not None:
            rest.remove(hit)
            out.label = hit
            if index is not None:
                out.moved[index], out.label_how = hit, "moved"
            else:
                out.added.append(hit)
                out.label_added, out.label_how = True, "added"
    out.unread = out.label is None and not slave and bool(rest)
    out.added += rest
    return out
