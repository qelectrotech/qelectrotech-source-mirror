"""Conductor paths as EPLAN draws them, and wire numbers typed beside the wires.

EPLAN stores no path with a connection: its autoconnecting lines run from each connection point straight on to the
next connection point that faces it, through corner and T symbols (page Instance class 42) and through definition
points. The same rule applied here gives the corners for QElectroTech's set_conductor_path."""
import collections
import heapq
import math
import re

HOCH, RECHTS, RUNTER, LINKS = 1, 2, 4, 8
VEKTOR = {HOCH: (0, 1), RECHTS: (1, 0), RUNTER: (0, -1), LINKS: (-1, 0)}
GEGEN = {HOCH: RUNTER, RUNTER: HOCH, LINKS: RECHTS, RECHTS: LINKS}
TOL = 0.02                       # mm: two points on one line


class Netz:
    """Connection points of one page (mm, y up) and what they see."""

    def __init__(self):
        self.punkte = []         # (x, y, direction, key, via): via = corner/branch point the path runs through
        self.nach_schluessel = collections.defaultdict(list)
        self.gruppen = collections.defaultdict(list)
        self._nachbar = None

    def anschluss(self, schluessel, x, y, richtung):
        """A connection point of a device: a path starts or ends here."""
        self.nach_schluessel[schluessel].append(len(self.punkte))
        self.punkte.append((x, y, richtung, schluessel, None))

    def durchgang(self, ident, mitte, anschluesse):
        """A corner, branch or definition point: paths run through its centre."""
        for x, y, r in anschluesse:
            self.gruppen[ident].append(len(self.punkte))
            self.punkte.append((x, y, r, None, (ident, mitte)))

    def _sicht(self):
        zeilen, spalten = collections.defaultdict(list), collections.defaultdict(list)
        for i, (x, y, r, _, _) in enumerate(self.punkte):
            (spalten if r in (HOCH, RUNTER) else zeilen)[round(x if r in (HOCH, RUNTER) else y, 1)].append(i)
        nb = {}
        for karte, laengs, quer in ((spalten, 1, 0), (zeilen, 0, 1)):
            for wert, idx in karte.items():
                kand = [j for d in (-0.1, 0.0, 0.1) for j in karte.get(round(wert + d, 1), [])]
                for i in idx:
                    p, best = self.punkte[i], None
                    s = VEKTOR.get(p[2], (0, 0))[laengs]
                    if not s:
                        continue
                    for j in kand:
                        q = self.punkte[j]
                        if j == i or q[2] != GEGEN[p[2]] or abs(q[quer] - p[quer]) > TOL:
                            continue
                        a = (q[laengs] - p[laengs]) * s
                        if p[4] and q[4] and p[4][0] == q[4][0]:
                            continue
                        if a <= TOL and p[3] and q[3] and p[3][0] == q[3][0]:
                            continue                 # both sides of one page arrow lie on the same point
                        if a >= -TOL and (best is None or a < best[0]):
                            best = (a, j)
                    if best:
                        nb[i] = best
        return nb

    def _an(self, schluessel):
        """Points of a connection end: also the others of the same object on the same spot (page arrow)."""
        eigene = self.nach_schluessel.get(schluessel, [])
        orte = [self.punkte[i][:2] for i in eigene]
        return [i for i, p in enumerate(self.punkte) if p[3] and p[3][0] == schluessel[0] and p[:2] in orte]

    def weg(self, a, b):
        """Points (mm) the line from a to b runs through, both ends included; None when EPLAN's rule finds none."""
        if self._nachbar is None:
            self._nachbar = self._sicht()
        ziel, start = set(self._an(b)), self._an(a)
        halde = [(0.0, i, ()) for i in start]
        gesehen = set()
        while halde:
            laenge, i, pfad = heapq.heappop(halde)
            if i in gesehen:
                continue
            gesehen.add(i)
            n = self._nachbar.get(i)
            if not n:
                continue
            j = n[1]
            if j in ziel:
                p, q = self.punkte[start[0] if not pfad else pfad[0][0]], self.punkte[j]
                anfang = self.punkte[pfad[0][0]] if pfad else self.punkte[i]
                return [anfang[:2]] + [m for _, m in pfad] + [q[:2]]
            via = self.punkte[j][4]
            if via is None:
                continue
            for k in self.gruppen[via[0]]:
                if k != j and k not in gesehen:
                    s = pfad if pfad else ()
                    s = s + ((pfad[0][0] if pfad else i, via[1]),)
                    heapq.heappush(halde, (laenge + n[0] + 0.01, k, s))
        return None


def ecken_px(weg, px, von, nach):
    """Corners for set_conductor_path ("x,y;x,y") from path points in mm; the ends are the terminals' own pixel
    positions, so every piece stays exactly horizontal or vertical. "" = straight, None = cannot be drawn so."""
    # merge pieces that go the same way
    pts = [weg[0]]
    arten = []
    for p in weg[1:]:
        dx, dy = abs(p[0] - pts[-1][0]), abs(p[1] - pts[-1][1])
        if dx <= 0.05 and dy <= 0.05:
            continue
        if min(dx, dy) > 0.05:
            return None
        art = "H" if dx > dy else "V"
        if arten and arten[-1] == art:
            pts[-1] = p
        else:
            pts.append(p)
            arten.append(art)
    if len(pts) < 2:
        return None
    if len(arten) == 1:
        return "" if (von[1] == nach[1] if arten[0] == "H" else von[0] == nach[0]) else None
    aus = [list(px(p)) for p in pts]
    aus[0], aus[-1] = list(von), list(nach)
    n = len(aus)
    # first piece takes the start's coordinate, last piece the end's
    aus[1][1 if arten[0] == "H" else 0] = von[1 if arten[0] == "H" else 0]
    aus[n - 2][1 if arten[-1] == "H" else 0] = nach[1 if arten[-1] == "H" else 0]
    for i, art in enumerate(arten):                 # inner pieces: both ends share the coordinate
        q = 1 if art == "H" else 0
        if 0 < i < len(arten) - 1:
            aus[i + 1][q] = aus[i][q]
    # pieces must be exactly axis-parallel now
    for i, art in enumerate(arten):
        q = 1 if art == "H" else 0
        if aus[i][q] != aus[i + 1][q]:
            return None
    return ";".join(f"{x:g},{y:g}" for x, y in aus[1:-1])


# digits followed by V or A are a voltage or a rating (24V, 16A), not a wire number
NUMMER = re.compile(r"^[A-Z]{0,3}\d{2,5}(?![VA])[A-Z]{0,2}$")


def nummern_zuordnen(texte, wege, breite):
    """Wire numbers typed as text beside a line -> {wire index: number}, conflicts, texts without a wire.
    texte: dicts t, x, y, h, ang, ausr (mm, EPLAN alignment); wege: {wire index: (net, [points mm])}."""
    treffer, frei = collections.defaultdict(list), []
    for t in texte:
        s = t["t"].strip()
        if not NUMMER.match(s):
            continue
        b, h = breite(s, t["h"]), t["h"]
        a = t["ausr"] or 7
        lx = b * (0.5, 0.0, -0.5)[(a - 1) % 3]
        ly = -h / 2 if a in (1, 2, 3) else 0.0 if a in (4, 5, 6) else h / 2
        c, sn = math.cos(t["ang"]), math.sin(t["ang"])
        mx, my = t["x"] + lx * c - ly * sn, t["y"] + lx * sn + ly * c
        quer = abs(sn) > 0.7                           # text runs vertically
        kand = {}
        for i, (netz, pts) in wege.items():
            for p, q in zip(pts, pts[1:]):
                senkrecht = abs(p[0] - q[0]) < abs(p[1] - q[1])
                if senkrecht != quer:
                    continue
                l, m, n = (my, mx, p[0]) if senkrecht else (mx, my, p[1])
                lo, hi = sorted((p[1], q[1]) if senkrecht else (p[0], q[0]))
                if not lo - 0.5 <= l <= hi + 0.5:
                    continue
                # EPLAN's habit (and IEC 61082): text above a horizontal line, left of a vertical one
                d = (n - m) if senkrecht else (m - n)
                if -0.3 * h <= d <= 1.6 * h + 0.6 and d < kand.get(netz, (9e9,))[0]:
                    kand[netz] = (d, i)
        folge = sorted(kand.values())
        if not folge or (len(folge) > 1 and folge[1][0] - folge[0][0] < 0.4 * h):
            frei.append(s)
            continue
        treffer[wege[folge[0][1]][0]].append(s)
    nummern, konflikte = {}, []
    for netz, z in treffer.items():
        if len(set(z)) == 1:
            nummern[netz] = z[0]
        else:
            konflikte.append((netz, sorted(set(z))))
    return nummern, konflikte, frei
