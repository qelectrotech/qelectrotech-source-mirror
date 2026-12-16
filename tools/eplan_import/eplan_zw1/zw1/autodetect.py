"""Record layout of an EPLAN table (.eod): (record length, offset of inline stream, offset of zlib stream, count).

Record length: in the header of the index file <name>.eox (signature fe 53), bytes 0x0D-0x0E (big endian) + 5 -
confirmed on all tables of seven test projects (e.g. Connection 963+5 = 968, Instance 210+5 = 215,
Function 1316+5 = 1321, Plc 859+5 = 864). The former search for the smallest fitting record length went wrong with
few records or empty records at the start (one test project: Plc 3480 = 4 x 870, losing 15 of 20 records) - it
remains only as a fallback without .eox. The inline stream starts with 61 ea <class LE> <id LE>; the zlib stream
lies exactly 8 bytes behind it in all tables.
"""
import struct, os
from collections import Counter


def satzlaenge(path):
    eox = os.path.splitext(path)[0] + ".eox"
    if os.path.exists(eox):
        k = open(eox, "rb").read(16)
        if len(k) >= 15 and k[:2] == b"\xfe\x53":
            return struct.unpack(">H", k[13:15])[0] + 5
    return None


def loeschmarke(path, rs):
    """Offset of the record status byte in the record (= record length from .eox), or None if not confirmed.

    EPLAN stores every table as a D-ISAM file (C-ISAM layout): record = payload (record length from .eox)
    + 1 status byte + 4 bytes. Status byte 0x0A = record valid, 0x00 = record deleted/free (C-ISAM convention; in
    the archives exactly the record numbers of the free list in the .eox header 0x19 are 0). Applies only if the record spacing comes from the .eox header (else None, nothing
    filtered)."""
    r = satzlaenge(path)
    return r - 5 if r and r == rs else None


def _suche(d):
    L = len(d)
    for r in range(16, min(L, 20000) + 1):
        if L % r:
            continue
        n = L // r; ok = 0; chk = min(n, 50)
        for i in range(chk):
            rr = d[i*r:(i+1)*r]
            k = b'\x61\xea' + rr[4:6][::-1] + rr[0:4][::-1]
            if rr.find(k) >= 0 or b'\x78\xda' in rr:
                ok += 1
        if ok == chk:
            return r
    return None


def detect(path):
    d = open(path, 'rb').read(); L = len(d)
    if L < 16:
        return None
    r = satzlaenge(path)
    if not r or L % r:
        r = _suche(d)
    if not r:
        return None
    pc = Counter(); zc = Counter()
    for i in range(L // r):
        rr = d[i*r:(i+1)*r]
        k = b'\x61\xea' + rr[4:6][::-1] + rr[0:4][::-1]
        p = rr.find(k)
        if p >= 0:
            pc[p] += 1
        else:
            # zlib header: 78 DA (up to EPLAN 2026) or 78 9C (EPLAN 2027 test project), 78 01/5E for completeness
            zs = [z for z in (rr.find(h) for h in (b'\x78\xda', b'\x78\x9c', b'\x78\x01', b'\x78\x5e')) if z >= 0]
            if zs:
                zc[min(zs)] += 1
    pin = pc.most_common(1)[0][0] if pc else None
    pz = zc.most_common(1)[0][0] if zc else None
    if pin is not None:
        pz = pin + 8                      # confirmed: zlib stream always 8 bytes behind the inline offset
    elif pz is not None:
        pin = pz - 8
    if pin is None:
        return None                       # table without a readable record (all empty/deleted)
    return r, pin, pz, L // r


if __name__ == '__main__':
    import sys
    base = sys.argv[1]
    for f in ['Connection.eod','Function.eod','Page.eod','Article.eod','ArticleRef.eod','IPoint.eod','Relation.eod','Potential.eod','Plc.eod','Location.eod','Instance.eod']:
        print(f, detect(os.path.join(base, f)))
