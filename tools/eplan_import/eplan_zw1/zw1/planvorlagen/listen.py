"""Reports like EPLAN, made from a finished QET project (not from the original):
table of contents, structure identifiers, terminal/plug diagrams, cable overview, parts list,
summarized parts list.

    daten = auswerten("plan.qet")          # folios, devices, terminals with targets, cables
    listen.klemmenplaene(plan, daten, nummer_ab=100)
A plan is therefore built twice: first the schematic (auswerten), then everything including the lists (projekt.py).
"""
import math
import re
import xml.etree.ElementTree as ET
from collections import defaultdict, OrderedDict

from .blatt import SPALTE_B, X0

DURCHLASS = ("Ecke_Plan", "Abzweig_", "/Verweise/", "Querschnitt-Strich")   # conductor passes through
ZEILEN, Y0, ZH = 38, 70, 23


def _info(e, name):
    for i in e.iter("elementInformation"):
        if i.get("name") == name:
            return (i.text or "").strip()
    return ""


def auswerten(qet):
    """Read the project: folios, elements, connection graph (node = (element, terminal)), cables."""
    root = ET.parse(qet).getroot()
    blaetter, elemente = [], {}
    kanten, knoten_je_element, leiter, kabel_adern = defaultdict(set), defaultdict(set), {}, {}
    diagramme = root.findall("diagram")
    for f, d in enumerate(diagramme):
        blaetter.append({"index": f, "uuid": d.get("uuid"), "nr": d.get("folio", ""), "anlage": d.get("plant", ""),
                         "ort": d.get("locmach", ""), "titel": d.get("title", "")})
        for e in d.iter("element"):
            x = float(e.get("x", 0))
            elemente[e.get("uuid")] = {
                "folio": f, "blatt": d.get("folio", ""), "anlage": d.get("plant", ""), "ort": d.get("locmach", ""),
                "typ": e.get("type", ""), "label": _info(e, "label"), "leiste": _info(e, "terminal_strip"),
                "hersteller": _info(e, "manufacturer"), "bestellnr": _info(e, "manufacturer_reference"),
                "bezeichnung": _info(e, "description"), "spalte": max(0, int((x - X0) // SPALTE_B)),
                "links": [lk.get("uuid") for lk in e.iter("link_uuid")], "anschlussnamen": {}}
        for c in d.iter("conductor"):
            a = (c.get("element1"), c.get("terminal1"))
            b = (c.get("element2"), c.get("terminal2"))
            kanten[a].add((b, c.get("uuid")))
            kanten[b].add((a, c.get("uuid")))
            knoten_je_element[a[0]].add(a)
            knoten_je_element[b[0]].add(b)
            leiter[c.get("uuid")] = (a, b)
            for k, nm in ((a, c.get("terminalname1")), (b, c.get("terminalname2"))):
                if k[0] in elemente:
                    elemente[k[0]]["anschlussnamen"][k[1]] = nm or ""
    kabel = []
    for cab in root.iter("cable"):
        adern = [co.get("conductor") for co in cab.findall("core")]
        for a in adern:
            kabel_adern[a] = cab.get("designation", "")
        teil = cab.find("part")
        folio = next((b["index"] for b in blaetter if teil is not None and b["uuid"] == teil.get("diagram")), None)
        kabel.append({"name": cab.get("designation", ""), "typ": cab.get("type", ""), "adern": cab.get("cores", ""),
                      "folio": folio, "leiter": adern})
    return {"blaetter": blaetter, "elemente": elemente, "kanten": kanten, "knoten": knoten_je_element,
            "leiter": leiter, "kabel_adern": kabel_adern, "kabel": kabel}


def _durchlass(e):
    return any(k in e.get("typ", "") for k in DURCHLASS)


def _name(e, anschluss):
    """Target as in the terminal diagram: terminal "-X1:5", device "-K1:A1"."""
    if e.get("leiste"):
        return f"{e['leiste']}:{e.get('label', '')}"
    an = e.get("anschlussnamen", {}).get(anschluss, "")
    return f"{e.get('label', '')}:{an}" if an else e.get("label", "")


def ziele(daten, start, ohne_leiter=None):
    """Direct target as in the EPLAN terminal/cable diagram: the nearest non-pass-through element reachable from
    node `start` over conductors (through corners, junctions and folio reports). Breadth-first search by
    distance: only the targets at the smallest distance count, not the whole potential. Returns (target names,
    cable name of the first cable core or "")."""
    from collections import deque
    el, ka, kn = daten["elemente"], daten["kanten"], daten["knoten"]
    gesehen, offen, treffer, kabel = {start}, deque([(start, 0)]), {}, ""
    beste = None
    e0 = el.get(start[0], {})
    if _durchlass(e0):                      # start on corner/junction/arrow: also its other terminals/partners
        weiter = set(kn.get(start[0], ()))
        for lk in e0.get("links", []):
            weiter |= kn.get(lk, set())
        for k in weiter - gesehen:
            gesehen.add(k)
            offen.append((k, 0))
    while offen:
        knoten, tiefe = offen.popleft()
        if beste is not None and tiefe >= beste:
            break
        for (nach, lt) in ka.get(knoten, ()):
            if lt == ohne_leiter:                     # cable end: not over its own core to the other side
                continue
            kabel = kabel or daten["kabel_adern"].get(lt, "")
            if nach in gesehen:
                continue
            gesehen.add(nach)
            e = el.get(nach[0], {})
            if _durchlass(e):
                weiter = set(kn.get(nach[0], ()))
                for lk in e.get("links", []):
                    weiter |= kn.get(lk, set())
                for k in weiter - gesehen:
                    gesehen.add(k)
                    offen.append((k, tiefe + 1))
            elif nach[0] != start[0]:
                name = _name(e, nach[1])
                if name:
                    treffer[name] = tiefe
                    beste = tiefe + 1 if beste is None else beste
    t = sorted(treffer)
    return t[:2], kabel


# --- table folios ---------------------------------------------------------------------------------
def tabelle(b, spalten, zeilen):
    """spalten: [(title, x_left, width)], zeilen: [[text ...]] - header + rows with lines."""
    x1, x2 = spalten[0][1], spalten[-1][1] + spalten[-1][2]

    def linie(xa, ya, xb, yb):
        b.ops.append({"op": "add_shape", "folio": b.folio, "shape": "line", "x1": xa, "y1": ya, "x2": xb, "y2": yb,
                      "id": b._id("l")})
    for titel, x, w in spalten:
        b.text(titel, x + 4, Y0 + 4, 8)
    linie(x1, Y0, x2, Y0)
    linie(x1, Y0 + ZH, x2, Y0 + ZH)
    for r, z in enumerate(zeilen):
        y = Y0 + ZH * (r + 1)
        for (titel, x, w), wert in zip(spalten, z):
            if wert not in (None, ""):
                b.text(str(wert)[: max(4, int(w / 5.0))], x + 4, y + 5, 7)
        linie(x1, y + ZH, x2, y + ZH)
    y_ende = Y0 + ZH * (len(zeilen) + 1)
    for titel, x, w in spalten:
        linie(x, Y0, x, y_ende)
    linie(x2, Y0, x2, y_ende)


def seiten(plan, titel, anlage, ort, nummer_ab, spalten, zeilen):
    """Distribute rows over folios; returns the next free folio number."""
    n = nummer_ab
    for i in range(0, max(1, len(zeilen)), ZEILEN):
        tabelle(plan.blatt(titel, anlage, ort, n), spalten, zeilen[i:i + ZEILEN])
        n += 1
    return n


def anzahl_seiten(zeilen):
    return max(1, math.ceil(len(zeilen) / ZEILEN))


# table of contents --------------------------------------------------------------------------------
INHALT_SPALTEN = [("Plant", 40, 100), ("Location", 140, 100), ("Folio", 240, 70), ("Page description", 310, 900)]


def inhalt_zeilen(eintraege):
    """eintraege: [(anlage, ort, nr, titel)] in folio order."""
    return [[a and "=" + a, o and "+" + o, n, t] for a, o, n, t in eintraege]


# structure identifiers ---------------------------------------------------------------------------
STRUKTUR_SPALTEN = [("Plant designation", 40, 160), ("Description", 200, 520), ("Location designation", 720, 160),
                    ("Description", 880, 600)]


def struktur_zeilen(anlagen, orte):
    a, o = list(anlagen.items()), list(orte.items())
    return [[(a[i][0] and "=" + a[i][0]) if i < len(a) else "", a[i][1] if i < len(a) else "",
             (o[i][0] and "+" + o[i][0]) if i < len(o) else "", o[i][1] if i < len(o) else ""]
            for i in range(max(len(a), len(o)))]


# terminal and plug diagrams -----------------------------------------------------------------------
KLEMMEN_SPALTEN = [("Target external", 40, 360), ("Cable", 400, 110), ("Terminal", 510, 90), ("Target internal", 600, 700),
                   ("Page/path", 1300, 140)]


def _sortkey(nr):
    m = re.match(r"([A-Za-z]*)(\d*)(.*)", str(nr))
    return (m.group(1), int(m.group(2)) if m.group(2) else 0, m.group(3))


def klemmen_zeilen(daten):
    """Per strip the terminals/pins with targets; external = the side a cable runs over."""
    leisten = defaultdict(list)
    for u, e in daten["elemente"].items():
        if not e.get("leiste"):
            continue
        seiten_ = [ziele(daten, k) for k in sorted(daten["knoten"].get(u, ()))]
        extern = next((s for s in seiten_ if s[1]), ([], ""))
        intern = sorted({z for s in seiten_ if s is not extern for z in s[0]})
        nr = e.get("label", "")
        leisten[e["leiste"]].append((_sortkey(nr), [", ".join(extern[0]), extern[1], nr, ", ".join(intern),
                                                     f"/{e['blatt']}/{e['spalte']}"]))
    return OrderedDict((k, [z for _, z in sorted(v, key=lambda a: a[0])])
                       for k, v in sorted(leisten.items(), key=lambda kv: _sortkey(kv[0].lstrip("-"))))


# cable overview ----------------------------------------------------------------------------------
KABEL_SPALTEN = [("Cable", 40, 120), ("From", 160, 380), ("To", 540, 380), ("Cable type", 920, 300),
                 ("Cores", 1220, 80), ("Page", 1300, 120)]


def kabel_zeilen(daten):
    """One row per cable name (cables drawn on several folios merged): devices at both ends, type,
    number of cores, pages. Ends on potential rails (many targets) do not count as devices."""
    kabel = OrderedDict()
    for k in daten["kabel"]:
        if not k["name"] or k["name"] == "W":
            continue
        z = kabel.setdefault(k["name"], {"enden": [set(), set()], "typ": k["typ"], "adern": 0, "seiten": []})
        z["adern"] += int(k["adern"] or 0)
        if k["folio"] is not None:
            z["seiten"].append(daten["blaetter"][k["folio"]]["nr"])
        for lt in k["leiter"]:
            for seite, knoten in enumerate(daten["leiter"].get(lt, ())):
                e = daten["elemente"].get(knoten[0], {})
                # cable end = the device the core lands on; search further only across corners/junctions
                ziel = [_name(e, knoten[1])] if not _durchlass(e) else ziele(daten, knoten, ohne_leiter=lt)[0]
                if not any(ziel) and re.search(r"PE|terre|Erde", e.get("typ", "")):
                    ziel = ["PE"]                       # core ends on a protective earth/ground symbol
                z.setdefault("paar", {}).setdefault(lt, [set(), set()])[seite].update(
                    n for n in (t.split(":")[0] for t in ziel if t) if n)
    # align the sides per core: conductors are drawn sometimes from device to terminal, sometimes the other way
    for z in kabel.values():
        a_seite, b_seite = z["enden"]
        for x, y in z.pop("paar", {}).values():
            if (x & b_seite) or (y & a_seite):
                x, y = y, x
            a_seite |= x
            b_seite |= y
    zeilen = []
    for name, z in kabel.items():
        a, b = (sorted(e) for e in z["enden"])
        if set(a) & set(b) and len(a) > len(b):          # order the ends: terminal strips first
            a, b = b, a
        zeilen.append((_sortkey(name[1:]), [name, ", ".join(a), ", ".join(b), z["typ"], z["adern"],
                                             ", ".join(f"/{s}" for s in sorted(set(z["seiten"]), key=_sortkey))]))
    return [z for _, z in sorted(zeilen, key=lambda a: a[0])]


# parts lists -------------------------------------------------------------------------------------
STUECK_SPALTEN = [("Device tag", 40, 220), ("Order number", 260, 260), ("Manufacturer", 520, 200),
                  ("Designation", 720, 600), ("Quantity", 1320, 120)]
SUMME_SPALTEN = [("Order number", 40, 300), ("Quantity", 340, 80), ("Manufacturer", 420, 240), ("Designation", 660, 800)]


KANAL = ("_Kanal", "_B1.elmt", "_C1.elmt", "_D1.elmt", "_E1.elmt")   # channel/part macros of a device


# uniform manufacturer names in the lists (part data comes from different sources)
HERSTELLER = {"CYBELEC S.A.": "Cybelec", "SIEMENS": "Siemens", "Phoenix": "Phoenix Contact"}


def stueck_zeilen(daten):
    """One row per device (device tag + order number); terminals/pins not individually. Channels of a module count
    for the module: if the module itself is placed (overview, station), its plant applies, else the first one found."""
    geraete = OrderedDict()
    for e in sorted(daten["elemente"].values(), key=lambda e: (any(k in e.get("typ", "") for k in KANAL),
                                                              e.get("folio", 0))):
        if not e.get("bestellnr") or e.get("leiste"):
            continue
        # split the device tag: "=SB-A3" (channel with plant) and "-A3" on an =SB folio are the same device
        m = re.match(r"^(=[^+\-]+)?(\+[^-]+)?(-.+)?$", e.get("label", "") or "")
        bmk = (m.group(3) if m else "") or ""
        if not bmk:
            continue                                        # no parts list row without a device tag
        anlage = (m.group(1) or "=" + e.get("anlage", ""))[1:]
        ort = (m.group(2) or "+" + e.get("ort", ""))[1:]
        schluessel = (anlage, bmk, e["bestellnr"])
        if schluessel in geraete:
            continue
        geraete[schluessel] = (e, ort)
    zeilen = []
    for (anlage, bmk, nr), (e, ort) in geraete.items():
        zeilen.append((anlage, _sortkey(bmk.lstrip("-")),
                       [f"={anlage}+{ort}{bmk}", nr, HERSTELLER.get(e.get("hersteller", ""), e.get("hersteller", "")),
                        e.get("bezeichnung", ""),
                        f"/{e['blatt']}/{e['spalte']}"]))
    return [z for *_, z in sorted(zeilen, key=lambda a: (a[0], a[1]))]


def summen_zeilen(stueck):
    summe = OrderedDict()
    for z in stueck:
        summe.setdefault((z[1], z[2]), [0, z[3]])
        summe[(z[1], z[2])][0] += 1
    return [[k[0], v[0], k[1], v[1]] for k, v in sorted(summe.items())]
