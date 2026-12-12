"""Read the connection point logic of the function definitions from the archive (x/FctDefLib.fdb/FctDef.eod).

Read from the archives (PLC target tracking):
- FctDef.eod: records of class 60, function definition = efc5/efc6/efc7 (category, group, number) as on the
  function; ee86 = one connection point object (class 16) per connection point, in connection point order.
- zlib overflow lies in FctDefLib.fdb/Blob.eod in 256-byte blocks: header 11 bytes (table u16 BE, object ID u32 BE,
  block number u16 BE, block count u16 BE, flag), payload up to byte 255; the last byte of a block and of the record
  is not part of the stream (checked with the Adler-32 checksum of the zlib stream, all 1160 records readable).
- Connection point (columns of the connection point logic in the EPLAN dialog "Function definition", mapping checked
  against the values in the archives): eb01 connection point designation, eb02 connection type, eb03 pass potential
  on to, eb04 potential type, eb05 consumer/source to, eb06 signal type, eb07 target tracking (PLC) to, 1-based, eb0f
  target tracking as text (reference to another function), eb08 number of targets, eb09 number of jumpers.
- Signal type (EPLAN API documentation, Pin.SignalType): 0 neutral, 1 sensor, 2 actuator, 3 connection supply,
  4 device supply, 5 source, 6 DI, 7 DO, 8 AI, 9 AO, 10 bus source, 11 bus input, 12 bus output, 13 pressure,
  14 suction port, 15 bus end.
"""
import collections
import json
import os
import struct
import zlib

import eodlib
from autodetect import detect
from eod_trace import load_types

SIGNAL_SENSOR, SIGNAL_AKTOR = 1, 2
SIGNAL_EINGANG, SIGNAL_AUSGANG = (6, 8), (7, 9)       # DI/AI look for sensors, DO/AO for actuators


def _typen():
    t = load_types()
    seed = {int(k, 16): v for k, v in json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                                   "daten_typen", "seed.json"))).items()}
    t2 = dict(t)
    t2.update({0xee71: "str", 0xee72: "str"})       # names of the definition (multilingual)
    return (t2, t, seed)


FCTDEF = "FctDefLib.fdb/FctDef.eod"                 # key in daten_typen/klassentypen.json


def _saetze(ordner, name):
    pfad = os.path.join(ordner, name)
    t = detect(pfad) if os.path.exists(pfad) else None
    if t is None:
        return
    rs, pin, pz, _ = t
    blob = open(os.path.join(ordner, "Blob.eod"), "rb").read() if os.path.exists(os.path.join(ordner, "Blob.eod")) else b""
    bloecke = collections.defaultdict(dict)
    for k in range(0, len(blob) - 255, 256):
        tab, oid, nr, anz, _f = struct.unpack(">HIHHB", blob[k:k + 11])
        bloecke[(oid, anz, tab)][nr] = blob[k + 11:k + 255]
    d = open(pfad, "rb").read()
    for ix in range(len(d) // rs):
        r = d[ix * rs:(ix + 1) * rs]
        rid = struct.unpack(">I", r[0:4])[0]
        cls = struct.unpack(">H", r[4:6])[0]
        key = b"\x61\xea" + struct.pack("<H", cls) + struct.pack("<I", rid)
        if r[pin:pin + 8] == key:
            yield rid, cls, r[pin:], 8
            continue
        csz = struct.unpack("<I", r[pz - 4:pz])[0]
        try:
            yield rid, cls, zlib.decompress(r[pz:pz + csz]), 0
            continue
        except zlib.error:
            pass
        teil = r[pz:-1]
        for (oid, anz, _tab), ch in bloecke.items():
            if oid != rid or len(ch) != anz:
                continue
            z = zlib.decompressobj()
            try:
                strom = z.decompress(teil + b"".join(ch[i] for i in range(anz)))
            except zlib.error:
                continue
            if z.eof:
                yield rid, cls, strom, 0
                break


# Text fields of the connection point (dialog "Connection point logic"). A single character is byte-identical to a
# 2-byte number ("1" = 49); eb0f ("target tracking as text") only holds such values in all known archives - returned
# as text.
TEXTFELDER = {0xeb01, 0xeb03, 0xeb0f}


def _text(pid, wert):
    if pid in TEXTFELDER and isinstance(wert, int) and 32 <= wert < 0x7f:
        return chr(wert)
    return wert


def anschlusslogik(arbeit):
    """{(efc5, efc6, efc7): [ {property: value} per connection point ]} from FctDefLib.fdb of the archive. Empty dict
    if the archive holds no function definitions."""
    from eod_lauf import archivordner
    ordner = os.path.join(archivordner(arbeit), "FctDefLib.fdb")
    erg, nicht_lesbar = {}, 0
    typen = _typen()
    for rid, cls, strom, tail in _saetze(ordner, "FctDef.eod") or []:
        props = None
        for ty in ({**typen[0], **eodlib.klassentypen(FCTDEF, cls)},) + typen:
            try:
                props, _ = eodlib.parse_stream(strom, ty, learn=True, tail=tail, budget=50000)
                break
            except (eodlib.Fail, eodlib.Budget):
                continue
        if props is None:
            nicht_lesbar += 1
            continue
        g = {p: v for p, t, v in props if p in (0xefc5, 0xefc6, 0xefc7)}
        erg[(g.get(0xefc5), g.get(0xefc6), g.get(0xefc7))] = \
            [dict((a, _text(a, b)) for a, _, b in v[1]) for p, t, v in props if p == 0xee86 and t == "obj"]
    erg["_nicht_lesbar"] = nicht_lesbar
    return erg
