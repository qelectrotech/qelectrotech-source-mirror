"""Plan and folio: grid, parts placed by an anchor terminal, conductors, potential rails, reports, generation.

Grid (A3 landscape, pixels as in QET): 10 columns of 156 px. Horizontal bands from top to bottom:
potential rails (y 80-160) -> protection/switching -> control/PLC -> terminals -> field devices -> function text.
Building blocks get one column (or several) and place their symbols in the bands themselves.

Potential rails are built from their taps: every building block asks `abgriff("L1", x)` and gets a
T-junction on the rail; on generation the junctions are connected from left to right, with an incoming
report arrow on the left and an outgoing one on the right. Rails of the same name on consecutive folios are
linked as real QET folio reports (QET writes the cross reference "/folio.column" itself).
"""
import html
import os
import re

from . import symbole as S

SPALTEN, SPALTE_B, X0 = 10, 156, 20          # column i: X0 + i*156 ... +156 (check X0 on a test folio)
BAND = {"schiene": 80, "schutz": 230, "schalten": 360, "steuer": 470, "klemme": 690, "feld": 800, "text": 985}
SCHIENEN_ABSTAND = 20
# half character width per point of font size (measured: "Druckschalter" at 10 pt = 79 px for 13 characters)
TEXT_HALB = 0.31
GROESSE = {"label": 10, "daten": 7, "funktion": 10, "verweis": 7, "klemme": 7}


def _richtung(von, nach):
    """Terminal of the corner at `von` that points towards the point `nach`."""
    dx, dy = nach[0] - von[0], nach[1] - von[1]
    if abs(dx) >= abs(dy):
        return "E" if dx > 0 else "W"
    return "S" if dy > 0 else "N"


def raster(x):
    """Round to QET's 10 px grid (symbols snap to it, so conductors run straight)."""
    return int(round(x / 10.0)) * 10


def spalte_links(i):
    return raster(X0 + i * SPALTE_B)


def spalte_mitte(i):
    return raster(X0 + i * SPALTE_B + SPALTE_B / 2)


class Teil:
    """A placed part; an(name) returns the terminal, pos(name) its position on the folio."""

    def __init__(self, blatt, ident, pfad, x, y, drehung=0):
        self.blatt, self.ident, self.pfad, self.x, self.y = blatt, ident, pfad, x, y
        self.symbol, self.drehung = S.symbol(pfad), drehung % 360

    @property
    def ref(self):
        return f"${self.ident}"

    def an(self, wer):
        return self.symbol.anschluss(wer)

    def pos(self, wer):
        a = self.an(wer)
        dx, dy = _dreh(a.x, a.y, self.drehung)
        return (round(self.x + dx, 1), round(self.y + dy, 1))


def _dreh(x, y, grad):
    """Position of a terminal after clockwise rotation (QET, y pointing down)."""
    return {0: (x, y), 90: (-y, x), 180: (-x, -y), 270: (y, -x)}[grad % 360]


def _label_frei(sym, label):
    """If the device tag at its default place is in the way of a conductor (conductors reach the terminals
    vertically from above or below), move it to the left of the symbol, clear of all terminals.
    Returns the new (x, y), or None if the default place is free."""
    if not sym.label_lage or sym.label_lage[3] != "AlignLeft" or not sym.anschluesse:
        return None
    lx, ly, g, _ = sym.label_lage
    breite, hoehe = 0.62 * g * len(label) + 4, 1.9 * g
    for a in sym.anschluesse:
        if not lx - 1 <= a.x <= lx + breite:
            continue
        if (a.richtung == "n" and ly < a.y) or (a.richtung == "s" and ly + hoehe > a.y):
            links = min(t.x for t in sym.anschluesse)
            return (round(links - 8 - breite), ly)
    return None


class Schiene:
    def __init__(self, name, y, x1, x2, text="", anfang=None, ende=None):
        self.name, self.y, self.x1, self.x2, self.text = name, y, x1, x2, text
        # arrows at the ends: None = automatic (only if another folio carries the potential),
        # False = none (the rail starts or ends here), True = always
        self.anfang, self.ende = anfang, ende
        self.abgriffe = []                                    # (x, Teil)
        self.kommend = self.gehend = None


class Blatt:
    def __init__(self, plan, folio, titel, anlage, ort, nummer):
        self.plan, self.folio, self.titel = plan, folio, titel
        self.anlage, self.ort, self.nummer = anlage, ort, str(nummer)
        self.ops, self.schienen, self.n, self.funktionen = [], {}, 0, []
        self.kaesten = []          # centres (x) of the PLC channel boxes - function text centred below them
        f = folio
        self.ops += [
            {"op": "set_folio_title", "folio": f, "title": titel},
            *([{"op": "set_folio", "folio": f, "property": "template", "value": plan.schriftfeld}]
              if plan.schriftfeld else []),
            {"op": "set_folio", "folio": f, "property": "plant", "value": anlage},
            {"op": "set_folio", "folio": f, "property": "locmach", "value": ort},
            {"op": "set_folio", "folio": f, "property": "folio", "value": str(nummer)},
            {"op": "set_folio_border", "folio": f, "property": "preset", "value": "a3-landscape"},
            {"op": "set_folio_border", "folio": f, "property": "columns", "value": str(SPALTEN)},
            {"op": "set_folio_border", "folio": f, "property": "column-width", "value": str(SPALTE_B)},
            # 14 rows of 79 = 1106: the A3 page of EPLAN is 297 mm = 1103 high (the preset's 75 cut off the last two
            # lines of the title block: drawn by, checked by, serial number, page)
            {"op": "set_folio_border", "folio": f, "property": "row-height", "value": "79"},
            {"op": "set_folio_border", "folio": f, "property": "display-rows", "value": "false"},
            {"op": "set_conductor_default", "folio": f, "property": "displaytext", "value": "false"}]

    # --- basic building blocks -------------------------------------------------------------------------
    def _id(self, ident=None):
        self.n += 1
        return f"f{self.folio}_{ident or 'e'}_{self.n}"

    def setze(self, pfad, x, y, anker=None, label=None, infos=None, felder=None, ident=None, label_xy=None, dy=0,
              drehung=0, label_pt=None):
        """Place a symbol so that terminal `anker` lies at x/y (without anchor: insertion point at x/y).
        infos: part data {manufacturer, manufacturer_reference, designation, ...} -> set_info.
        felder: texts of the user fields in order (PLC channel: address, symbol, function ...)."""
        sym = S.symbol(pfad)
        if label is not None and not isinstance(label, str):
            label = str(label)
        ex, ey = x, y + dy
        if anker is not None:
            a = sym.anschluss(anker)
            ax, ay = _dreh(a.x, a.y, drehung)
            ex, ey = x - ax, y + dy - ay
        t = Teil(self, self._id(ident), pfad, round(ex, 1), round(ey, 1), drehung)
        if "_Kanal" in pfad or "/lesbar/" in pfad or "_DI-" in pfad or "_DQ-" in pfad:
            self.kaesten.append(ex + sym.mitte_x)
        self.ops.append({"op": "add_element", "folio": self.folio, "path": pfad, "x": t.x, "y": t.y, "id": t.ident})
        if drehung % 360:
            self.ops.append({"op": "rotate_element", "folio": self.folio, "element": t.ref, "angle": drehung % 360})
        self.ops.append({"op": "set_label", "folio": self.folio, "element": t.ref, "label": label or ""})
        for k, v in (infos or {}).items():
            if v:
                self.ops.append({"op": "set_info", "folio": self.folio, "element": t.ref, "key": k, "value": str(v)})
        if sym.felder:
            # user fields by their index in the symbol file; without given values only clear placeholders "..."
            # (coils, for example, carry "A1"/"A2" as user fields)
            for k, (i, vorgabe) in enumerate(zip(sym.feld_index, sym.feld_vorgabe)):
                if felder is not None:
                    wert = felder[k] if k < len(felder) else ""
                elif vorgabe.strip() in ("…", "...", "..", "?"):
                    wert = ""
                else:
                    continue
                self.ops.append({"op": "set_element_text", "folio": self.folio, "element": t.ref, "index": i,
                                 "property": "text", "value": wert})
        if label and label_xy is None and not drehung % 360:
            label_xy = _label_frei(sym, label)
        if label_xy:
            # set only after the links: link_elements would otherwise reset the position of the device tag
            for k, v in zip(("x", "y"), label_xy):
                self.plan.lagen.append({"op": "set_element_text", "folio": self.folio, "element": t.ref,
                                 "index": sym.label_index, "property": k, "value": str(v)})
        if label and label_pt:
            self.plan.lagen.append({"op": "set_element_text", "folio": self.folio, "element": t.ref,
                                    "index": sym.label_index, "property": "size", "value": str(label_pt)})
        return t

    def draht(self, a, an_a, b, an_b, gestrichelt=False):
        self.ops.append({"op": "add_conductor", "folio": self.folio, "from": a.ref, "from_terminal": a.an(an_a).uuid,
                         "to": b.ref, "to_terminal": b.an(an_b).uuid})
        if gestrichelt:
            self.ops.append({"op": "set_conductor", "folio": self.folio, "element": a.ref,
                             "terminal": a.an(an_a).uuid, "property": "style", "value": "dashed"})

    def text(self, s, x, y, groesse="daten", drehung=0):
        """Free text, origin top left; drehung 270 = vertical, read from bottom to top."""
        # per folio and text: the same text may have different sizes on different folios
        self.plan.schrift[(self.folio, s)] = GROESSE[groesse] if isinstance(groesse, str) else groesse
        op = {"op": "add_text", "folio": self.folio, "text": s, "x": round(x, 1), "y": round(y, 1)}
        self.ops.append(op)
        if drehung:
            op["id"] = self._id("t")
            self.ops.append({"op": "rotate_text", "folio": self.folio, "index": f"${op['id']}", "angle": drehung})

    def rechts_text(self, s, x_ende, y, groesse="daten"):
        """Text ending at about x_ende (device tag to the left of a symbol)."""
        g = GROESSE[groesse] if isinstance(groesse, str) else groesse
        # generously estimated width (gap to the symbol), never beyond the left folio border
        self.text(s, max(24, x_ende - 0.78 * g * len(s)), y, groesse)

    def verbinde(self, master, *slaves):
        """Link master/slave (coil -> contacts, circuit breaker -> auxiliary contact), also across folios."""
        for s in slaves:
            self.plan.links.append((s.blatt.folio, s, master.blatt.folio, master))

    def funktion(self, von, bis, zeilen):
        """Function text below the columns von..bis (centred), like the EPLAN path function text."""
        self.funktionen.append((von, bis, zeilen))

    def _schienen_fertig(self, partner=None):
        """partner(name, folio) -> (comes_from_elsewhere, continues): automatic arrows at the ends."""
        for s in self.schienen.values():
            von, weiter = partner(s.name, self.folio) if partner else (True, True)
            mit_anfang = s.anfang if s.anfang is not None else von
            mit_ende = s.ende if s.ende is not None else weiter
            abz = [t for _, t in sorted(s.abgriffe, key=lambda a: a[0])]
            if not abz and not (mit_anfang and mit_ende):
                mit_anfang = mit_ende = True              # rail without taps: at least connect it through
            punkte = [(t, "W", "E") for t in abz]
            if mit_anfang:
                s.kommend = self.setze(S.KOMMEND, s.x1, s.y, anker=0)
                self.plan.ziele.append((self.folio, s.name, s.kommend))
                punkte.insert(0, (s.kommend, 0))
            if mit_ende:
                s.gehend = self.setze(S.GEHEND, s.x2, s.y, anker=0)
                self.plan.quellen.append((self.folio, s.name, s.gehend))
                punkte.append((s.gehend, 0))
            for a, b in zip(punkte, punkte[1:]):
                self.draht(a[0], a[2] if len(a) == 3 else a[1], b[0], b[1])
            # without a start arrow the rail begins at the first junction: name to its right, not on its conductor
            x_links = s.x1 if mit_anfang else (min(x for x, _ in s.abgriffe) + 6 if s.abgriffe else s.x1)
            self.text(s.name, x_links + 8, s.y - 22, "funktion")
            if mit_ende:
                # right: name above the rail before the arrow (QET's folio report "/31/0" stands at the arrow)
                self.text(s.name, s.x2 - 9 * len(s.name) - 14, s.y - 22, "funktion")
            if s.text:
                self.text(s.text, s.x1 - 52, s.y - 20, "verweis")

    def _funktionen_fertig(self):
        g = GROESSE["funktion"]
        for von, bis, zeilen in self.funktionen:
            x1, x2 = spalte_links(von), spalte_links(bis + 1)
            mitte = (x1 + x2) / 2
            # if PLC channel boxes lie in the columns, the text is centred below them (not below the column)
            k = [x for x in self.kaesten if x1 <= x < x2]
            if k:
                mitte = (min(k) + max(k)) / 2
            for i, z in enumerate(zeilen):
                self.text(z, mitte - TEXT_HALB * g * len(z), BAND["text"] + 14 * i, "funktion")


# runs the operations: callable(blank, out, ops, title=, folios=, author=) -> the answer of qet_mcp's tool_edit;
# set by the caller (zw1_nach_qet.py: a headless QElectroTech)
ERZEUGER = None


class Plan:
    def __init__(self, titel, ordner, schriftfeld=None, autor=""):
        self.titel, self.ordner, self.schriftfeld, self.autor = titel, ordner, schriftfeld, autor
        self.blaetter, self.schrift, self.links = [], {}, []
        self.quellen, self.ziele = [], []          # (folio, potential name, part): outgoing / incoming arrows
        self.lagen = []                           # device tag positions, set after the links
        self.sps_links = []                       # (folio, PLC channel, folio, PLC card, channel index on the card)

    def blatt(self, titel, anlage, ort, nummer):
        b = Blatt(self, len(self.blaetter), titel, anlage, ort, nummer)
        self.blaetter.append(b)
        return b

    def pfeilpaare(self):
        """Each outgoing arrow (right rail end) with the next incoming arrow of the same name on a later folio
        (otherwise on an earlier one); each target only once -> [(folio, arrow, folio, arrow)], open ends."""
        paare, frei, offen = [], list(self.ziele), []
        for f, name, q in sorted(self.quellen, key=lambda a: a[0]):
            kand = [z for z in frei if z[1] == name and z[0] != f]
            spaeter = [z for z in kand if z[0] > f]
            wahl = min(spaeter, key=lambda z: z[0]) if spaeter else (min(kand, key=lambda z: -z[0]) if kand else None)
            if wahl is None:
                offen.append((f, name))
                continue
            frei.remove(wahl)
            paare.append((f, q, wahl[0], wahl[2]))
        return paare, offen

    def _verweise(self):
        """Link the page arrows. Plus the master/slave links of the building blocks. Open ends: self.offen (for
        checking)."""
        paare, self.offen = self.pfeilpaare()
        ops = [{"op": "link_elements", "folio": f, "element": q.ref, "to_folio": zf, "to": z.ref}
               for f, q, zf, z in paare]
        for f, slave, mf, master in self.links:
            ops.append({"op": "link_elements", "folio": f, "element": slave.ref, "to_folio": mf, "to": master.ref})
        # PLC channel to a given channel of the card (group_index = row of the channel table; QET copies
        # address, function text, symbolic address and terminals of the channel into the slave)
        for f, slave, mf, master, idx in self.sps_links:
            ops.append({"op": "link_plc_io", "folio": f, "element": slave.ref, "to_folio": mf, "to": master.ref,
                        "io_index": idx})
        return ops

    def erzeuge(self, name):
        """Make the project from the collected operations, run by ERZEUGER. Without a title block template
        (schriftfeld None) the folios keep the default one; the caller replaces it. The failed operations are in
        self.fehl."""
        if ERZEUGER is None:
            raise RuntimeError("no QElectroTech set up to make the project (planvorlagen.blatt.ERZEUGER)")
        ops = [{"op": "embed_title_block_template", "name": self.schriftfeld}] if self.schriftfeld else []
        # which folio carries which potential? Rails and arrows of all folios (for the arrows at the rail ends)
        schienen = {}
        for b in self.blaetter:
            for s in b.schienen.values():
                schienen.setdefault(s.name, []).append((b.folio, s))
        pf_quellen = {(f, n) for f, n, _ in self.quellen}
        pf_ziele = {(f, n) for f, n, _ in self.ziele}

        def partner(name, folio):
            andere = [(f, s) for f, s in schienen.get(name, []) if f != folio]
            von = any(s.ende is not False for _, s in andere) or any(n == name and f != folio for f, n in pf_quellen)
            weiter = any(f > folio and s.anfang is not False for f, s in andere) or                 any(n == name and f != folio for f, n in pf_ziele)
            return von, weiter
        for b in self.blaetter:
            b._schienen_fertig(partner)
            b._funktionen_fertig()
            ops += [o for o in b.ops if o["op"] != "set_conductor"]
        ops += self._verweise()
        # wire data after the links: QElectroTech refuses to link two page arrows whose wires differ
        # an operation for a whole potential gives all its wires every property of the named one: first the
        # colour, then the wire name, and what belongs to a single wire last, over all folios
        leiter = [o for b in self.blaetter for o in b.ops if o["op"] == "set_conductor"]
        ops += sorted(leiter, key=lambda o: 2 if o.get("scope") == "wire" else o["property"] == "num")
        ops += self.lagen
        leer = os.path.join(self.ordner, "_leer_vorlagen.qet")
        out = os.path.join(self.ordner, name)
        # a new project has at most 200 folios; prepend further ones as add_folio (large EPLAN imports)
        if len(self.blaetter) > 200:
            k = 1 if self.schriftfeld else 0
            ops = ops[:k] + [{"op": "add_folio"}] * (len(self.blaetter) - 200) + ops[k:]
        r = ERZEUGER(leer, out, ops, title=self.titel, folios=max(1, min(200, len(self.blaetter))),
                     author=self.autor)
        self.ops_anzahl = len(ops)
        self.fehl = [(o["index"], ops[o["index"]]["op"] if 0 <= o["index"] < len(ops) else "?")
                     for o in r.get("operations", []) if not o.get("succeeded")]
        fehlend = len(ops) - len(r.get("operations", []))
        if fehlend > 0:                                  # never report a stopped run as "one operation failed"
            self.fehl.append((len(r.get("operations", [])), f"{fehlend} operations not run"))
        self._schrift(out)
        return out, r

    def _schrift(self, path):
        """Font sizes of the free texts (the script API sets none)."""
        s = open(path, encoding="utf-8").read()

        teile = re.split(r'(<diagram [^>]*>)', s)        # per folio: folio index = number of headers before it
        folio = -1
        for k, teil in enumerate(teile):
            if teil.startswith("<diagram "):
                folio += 1
                continue
            if folio < 0:
                continue

            def inp(m, f=folio):
                tag = m.group(0)
                t = re.search(r'text-indent:0px;&quot;(?:>|&gt;)(.*?)&lt;/p', tag)
                text = html.unescape(html.unescape(t.group(1))) if t else ""
                size = self.schrift.get((f, text), GROESSE["daten"])
                tag = re.sub(r'font="([^",]+),\d+,', lambda m_: f'font="{m_.group(1)},{size},', tag)
                return re.sub(r'font-size:\d+pt', f'font-size:{size}pt', tag)
            teile[k] = re.sub(r'<input [^<]*', inp, teil)
        s = "".join(teile)
        s = re.sub(r'(master_label|slave_label)="[^"]*"', lambda m: m.group(1) + '="/%F/%c"', s)
        s = re.sub(r'<report label="[^"]*"', '<report label="/%F/%c"', s)
        open(path, "w", encoding="utf-8").write(s)
