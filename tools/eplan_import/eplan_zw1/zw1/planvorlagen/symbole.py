"""Symbols of the collections: path -> file, terminals with position, name and UUID.

Building blocks place symbols by an anchor terminal ("terminal 3 of this symbol lies at x/y") so that
conductors run without bends. Conductors attach to the terminal UUID (unique, even for equal names).

"company://" here is only the element folder of one import run (COMPANY, set by zw1_nach_qet.py), which
QElectroTech uses as its company collection for that run; never a collection of the user.
"""
import functools
import os
import xml.etree.ElementTree as ET

COMPANY = ""
COMMON = ""


def datei(pfad):
    if pfad.startswith("company://"):
        if not COMPANY:
            raise RuntimeError("element folder of the import not set (symbole.COMPANY)")
        return os.path.join(COMPANY, pfad[len("company://"):])
    return pfad


class Anschluss:
    __slots__ = ("name", "x", "y", "richtung", "uuid", "index")

    def __init__(self, name, x, y, richtung, uuid, index):
        self.name, self.x, self.y, self.richtung, self.uuid, self.index = name, x, y, richtung, uuid, index


class Symbol:
    def __init__(self, pfad):
        self.pfad = pfad
        root = ET.parse(datei(pfad)).getroot()
        self.link_type = root.get("link_type") or "simple"
        # centre of the symbol relative to the insertion point (for texts centred below boxes)
        self.mitte_x = float(root.get("width", 0)) / 2 - float(root.get("hotspot_x", 0))
        roh = [(a.get("name") or "", float(a.get("x")), float(a.get("y")), a.get("orientation"), a.get("uuid"))
               for a in root.iter("terminal") if a.get("x") is not None]   # not <plcIO><terminal> of the PLC card
        # QET's index order: top -> bottom, then left -> right
        roh.sort(key=lambda a: (round(a[2], 1), round(a[1], 1)))
        self.anschluesse = [Anschluss(n, x, y, o, u, i) for i, (n, x, y, o, u) in enumerate(roh)]
        # index of the texts in file order (as QET's set_element_text counts them): user fields and device tag
        dyn = list(root.iter("dynamic_text"))
        self.feld_index = [i for i, t in enumerate(dyn) if t.get("text_from") == "UserText"]
        self.feld_vorgabe = [(t.findtext("text") or "") for t in dyn if t.get("text_from") == "UserText"]
        self.felder = len(self.feld_index)
        self.label_index = next((i for i, t in enumerate(dyn) if t.get("text_from") == "ElementInfo"
                                 and (t.findtext("info_name") or "") == "label"), 0)
        # position of the device tag (for moving it clear automatically in Blatt.setze): x, y, font size, alignment
        lab = dyn[self.label_index] if dyn and self.label_index < len(dyn) else None
        if lab is not None and lab.get("text_from") == "ElementInfo":
            import re as _re
            g = _re.search(r",([\d.]+),", lab.get("font") or "")
            self.label_lage = (float(lab.get("x", 0)), float(lab.get("y", 0)), float(g.group(1)) if g else 9.0,
                               lab.get("Halignment") or "AlignLeft")
        else:
            self.label_lage = None

    def anschluss(self, wer):
        """wer: name ('A1', '3'), index (int) or ('name', n) for the n-th one of that name."""
        if isinstance(wer, int):
            return self.anschluesse[wer]
        if isinstance(wer, tuple):
            name, n = wer
            return [a for a in self.anschluesse if a.name == name][n]
        treffer = [a for a in self.anschluesse if a.name == wer]
        if not treffer:
            raise KeyError(f"{self.pfad}: no terminal {wer!r} (has {[a.name for a in self.anschluesse]})")
        return treffer[0]


@functools.lru_cache(maxsize=None)
def symbol(pfad):
    return Symbol(pfad)


U = "company://"
# the import's own basic elements (elemente/ZW1-Import), copied into the element folder of every run
KOMMEND = U + "ZW1-Import/pfeil_kommend.elmt"                 # previous_report, terminal on the right
GEHEND = U + "ZW1-Import/pfeil_gehend.elmt"                   # next_report, terminal on the left
KOMMEND_S = U + "ZW1-Import/pfeil_kommend_senkrecht.elmt"     # from above
GEHEND_S = U + "ZW1-Import/pfeil_gehend_senkrecht.elmt"       # downwards
ANSCHLUSSPUNKT = U + "ZW1-Import/anschlusspunkt.elmt"
