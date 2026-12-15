"""Part helpers for the ZW1 import: manufacturer names, category, main part of a function.

Symbols come only from the EPLAN symbol library embedded in the archive and are embedded in the generated
project."""
import re

# EPLAN manufacturer short name (22007) -> manufacturer folder name
HERSTELLER = {"SIE": "Siemens", "WEI": "Weidmüller", "RIT": "Rittal", "PXC": "Phoenix Contact",
              "MURR": "Murrelektronik", "P&O": "Petzold&Otto", "CYB": "Cybelec", "HAR": "HARTING",
              "HELU": "Helukabel", "RuH": "RuH", "Schmer": "Schmersal", "IFM": "ifm", "FIN": "Finder",
              "FIES": "Fiessler", "K&N": "Kraus und Naimer", "IRT": "IRT", "LAZ": "LazerSafe",
              "MCT": "METZ CONNECT", "LAPP": "Lapp", "SICK": "SICK", "BOS": "Bosch Rexroth",
              "SEW": "SEW-EURODRIVE", "WAG": "WAGO", "ELM": "Elmeko"}
# function definition (efc5) of the main function -> category
KATEGORIE = {100: "Klemmen", 101: "Klemmen", 102: "Klemmen", 201: "Befehlsgeräte", 202: "Befehlsgeräte",
             203: "Befehlsgeräte", 204: "Befehlsgeräte", 300: "Steuerungen", 301: "Schutzeinrichtungen",
             302: "Schutzeinrichtungen", 303: "Schutzeinrichtungen", 400: "Kabel", 500: "Steckverbinder",
             501: "Steckverbinder", 502: "Schaltgeräte", 1302: "Geräte", 1303: "Geräte", 1305: "Geräte"}


ZUBEHOER = re.compile(r"verbindungsbaustein|kennzeichnung|schild|halter|kabelverschraubung|verschraubung|adapter|"
                      r"abdeckung|endplatte|endhalter|brücke|querverbinder|beschriftung|gegenmutter|zubehör|betätiger|klemmenblock|klemmenabdeckung|hilfsschalterblock", re.I)


def kategorie(fd):
    if fd in KATEGORIE:
        return KATEGORIE[fd]
    return {1: "Klemmen", 2: "Befehlsgeräte", 3: "Steuerungen"}.get((fd or 0) // 100, "Sonstiges")


def hauptartikel(arts):
    """With several parts on one function: the device, not the accessory."""
    for a in arts:
        if a.get("Bestellnummer (22003)") and not ZUBEHOER.search(a.get("Bezeichnung 1 (22004)", "")):
            return a
    return None


def norm(nr):
    return re.sub(r"[\s.\-/]", "", (nr or "").upper())
