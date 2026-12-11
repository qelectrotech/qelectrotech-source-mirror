"""Parser of the property blocks of the .eod record files of an EPLAN project archive (.zw1), worked out from the
archives themselves.
Record head: [0:4] id (u32 BE), [4:6] class id (u16 BE).
Property block at a position fixed per table:
  inline: bytes from position p (starting with 61 EA <class LE u16> <id LE u32>)
  zlib:   9 byte head (flag, u32, u32 LE = ?, compressed length), then zlib
Property stream: u16 LE property id, value depending on its type; end = id 0x0000.
"""
import struct, zlib, os, sys
MAX_STROM = 64 * 1024 ** 2   # one record stream unpacks to at most 64 MiB (a crafted archive cannot exhaust memory)


def _entpacke(daten):
    """zlib.decompress with an output cap: ValueError when the stream would unpack to more than MAX_STROM."""
    d = zlib.decompressobj()
    out = d.decompress(daten, MAX_STROM)
    if d.unconsumed_tail:
        raise ValueError('record stream larger than %d bytes unpacked' % MAX_STROM)
    if not d.eof:
        raise zlib.error('incomplete or truncated stream')
    return out

sys.setrecursionlimit(100000)

BASE = os.environ.get('EOD_BASE', '.')
TABLES = {  # datei: (satzgroesse, offset inline-start, offset zlib-start)
 'Connection.eod': (980, 375, 383), 'Function.eod': (1333, 328, 336),
 'Page.eod': (1134, 129, 137), 'Article.eod': (1940, 135, 143),
 'ArticleRef.eod': (667, 422, 430), 'IPoint.eod': (518, 173, 181),
 'Relation.eod': (86, 39, 47), 'Potential.eod': (513, 108, 116),
 'Plc.eod': (870, 725, 733), 'Location.eod': (1116, 111, 119),
 'Instance.eod': (215, 60, 68), 'Message.eod': (236, 101, 109),
 'PlaceHolderText.eod': (233, 48, 56),
}

_BLOB = {}
def blob_continue(fname, r, pz, csz):
    """Overflowing zlib data: look for the continuation in Blob.eod of the same folder.
    Candidates = occurrences of the object ID (u32 BE) in the blob; accepted only at zlib EOF with a valid Adler-32."""
    bp = os.path.join(BASE, os.path.dirname(fname), 'Blob.eod')
    if bp not in _BLOB:
        _BLOB[bp] = open(bp, 'rb').read() if os.path.exists(bp) else b''
    blob = _BLOB[bp]
    part = r[pz:len(r)-5]; need = csz - len(part)
    if need <= 0 or not blob: return None
    rid = r[0:4]
    # Variant 1: chained 256-byte blocks: 0A | table u16 BE | ID u32 BE | no. u16 BE | count u16 BE | flag | payload
    chunks = {}; start = 0
    while True:
        h = blob.find(rid, start)
        if h < 0: break
        c = h - 3
        if c >= 0 and h + 9 <= len(blob):
            seq, cnt = struct.unpack_from('>HH', blob, h+4)
            if 0 < cnt <= 64 and seq < cnt and blob[h+8] == 1:
                chunks.setdefault(cnt, {}).setdefault(seq, []).append(blob[c+12:c+256])
        start = h + 1
    import itertools
    for cnt, ch in chunks.items():
        if len(ch) != cnt: continue
        combos = itertools.product(*[ch[i] for i in range(cnt)])
        for n_try, combo in enumerate(combos):
            if n_try > 256: break
            payload = b''.join(combo)
            d = zlib.decompressobj()
            try:
                out = d.decompress(part + payload[:need], MAX_STROM)
                if d.eof and not d.unconsumed_tail: return out
            except Exception: pass
    start = 0
    while True:
        h = blob.find(rid, start)
        if h < 0: return None
        for k in range(4, 24):
            o = h + k; d = zlib.decompressobj()
            try:
                out = d.decompress(part + blob[o:o+need], MAX_STROM)
                if d.eof and not d.unused_data and not d.unconsumed_tail: return out
            except Exception: pass
        start = h + 1

def records(fname):
    if os.environ.get('EOD_AUTO'):
        from autodetect import detect
        t = detect(os.path.join(BASE, fname))
        if t is None:
            return                        # empty table
        rs, pin, pz, _ = t
    else:
        rs, pin, pz = TABLES[fname]
    d = open(os.path.join(BASE, fname), 'rb').read()
    from autodetect import loeschmarke
    marke = loeschmarke(os.path.join(BASE, fname), rs)
    for i in range(len(d) // rs):
        r = d[i*rs:(i+1)*rs]
        if marke is not None and r[marke] == 0:
            continue                      # D-ISAM record deleted (status byte 0, autodetect.loeschmarke)
        rid = struct.unpack('>I', r[0:4])[0]; cls = struct.unpack('>H', r[4:6])[0]
        key = b'\x61\xea' + struct.pack('<H', cls) + struct.pack('<I', rid)
        if r[pin:pin+8] == key:
            stream = r[pin:]; mode = 'inline'
        else:
            csz = struct.unpack('<I', r[pz-4:pz])[0]
            try:
                stream = _entpacke(r[pz:pz+csz]); mode = 'zlib'
            except Exception as e:
                stream = None; mode = 'ERR:' + str(e)
                cont = blob_continue(fname, r, pz, csz)
                if cont is not None: stream = cont; mode = 'zlib+blob'
        yield dict(idx=i, id=rid, cls=cls, raw=r, stream=stream, mode=mode)

CANDS = ['s2', 'str', 'ref', 'b1', 'i4', 'kv', 'obj', 'd8', 'p16', 'rp', 'q32', 'arr2', 'arrd', 'blob']
# For investigation only (EOD_AUSWEICHTYPEN=1): in a Phoenix Contact test archive, Function.eod goes from 673 to 1396
# "readable" records, but 560 of the new ones hold nonsense values (misreads). Confirmed types per property are still
# missing.
AUSWEICHTYPEN = os.environ.get('EOD_AUSWEICHTYPEN', '0') == '1'

# Class-dependent types (daten_typen/klassentypen.json, learned with lerne_klassentypen.py from .zw1 archives): the type
# of an ID is not the same in every class (eb01/eb03 are text in connection point objects of function definitions,
# otherwise 2 bytes). parse_stream(alt=klassentypen(file, class)) uses them as a second attempt.
_KLASSEN_TYP = {}
_p = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'daten_typen', 'klassentypen.json')
if os.path.exists(_p):
    import json as _json
    for _d, _je in _json.load(open(_p, encoding='utf-8'))['typen'].items():
        for _k, _t in _je.items():
            _KLASSEN_TYP[(_d, int(_k))] = {int(i, 16): v for i, v in _t.items()}


def klassentypen(datei, klasse):
    """{ID: type} of the types that differ in this file and record class (empty if none were learned)."""
    return _KLASSEN_TYP.get((datei, klasse), {})


_STRUKTUR = {'dN', 'arrd', 'arr2', 'rp', 'blob'}       # not q32: f412 learns q32, but holds a 3D point (24 bytes)
ABSCHNITTE = int(os.environ.get('EOD_ABSCHNITTE', '6'))   # section separators ff ff per record (formerly fixed at 1)

class Fail(Exception): pass

def rd(buf, pos, t):
    """Read a value of type t; returns (value, new_pos) or raises Fail. obj is handled by the caller."""
    L = len(buf)
    if t == 'b1':
        if pos+1 > L: raise Fail
        return buf[pos], pos+1
    if t == 's2':
        if pos+2 > L: raise Fail
        return struct.unpack_from('<H', buf, pos)[0], pos+2
    if t == 'i4':
        if pos+4 > L: raise Fail
        return struct.unpack_from('<i', buf, pos)[0], pos+4
    if t == 'ref':
        if pos+6 > L: raise Fail
        c, i = struct.unpack_from('<HI', buf, pos); return (c, i), pos+6
    if t == 'i8':
        if pos+8 > L: raise Fail
        return struct.unpack_from('<q', buf, pos)[0], pos+8
    if t == 'rp':
        if pos+10 > L: raise Fail
        c, i, k = struct.unpack_from('<HII', buf, pos); return (c, i, k), pos+10
    if t == 'd8':
        if pos+8 > L: raise Fail
        return struct.unpack_from('<d', buf, pos)[0], pos+8
    if t == 'blob':
        if pos+4 > L: raise Fail
        n = struct.unpack_from('<I', buf, pos)[0]
        if pos+4+n > L: raise Fail
        return buf[pos+4:pos+4+n], pos+4+n
    if t == 'q32':
        if pos+32 > L: raise Fail
        return struct.unpack_from('<4d', buf, pos), pos+32
    if t == 'p16':
        if pos+16 > L: raise Fail
        return struct.unpack_from('<dd', buf, pos), pos+16
    if t == 'h16':                     # checksum/GUID (e.g. ed1b/ed1c): 16 raw bytes
        if pos+16 > L: raise Fail
        return buf[pos:pos+16].hex(), pos+16
    if t == 'p24':                     # point with three doubles (e.g. f413/f414)
        if pos+24 > L: raise Fail
        return struct.unpack_from('<3d', buf, pos), pos+24
    if t == 'str':
        e = buf.find(b'\x00', pos)
        if e < 0: raise Fail
        s = buf[pos:e]
        try: s = s.decode('utf-8')
        except UnicodeDecodeError: raise Fail
        if any(ord(ch) < 32 and ch not in '\t\r\n' for ch in s): raise Fail
        return s, e+1
    if t == 'kv':
        out = []
        while True:
            if pos+2 > L: raise Fail
            k = struct.unpack_from('<H', buf, pos)[0]
            if k == 0xffff: return out, pos+2
            if pos+4 > L: raise Fail
            ix = struct.unpack_from('<H', buf, pos+2)[0]
            s, pos = rd(buf, pos+4, 'str'); out.append((k, ix, s))
    if t == 'arr2':
        out = []
        while True:
            if pos+2 > L: raise Fail
            v = struct.unpack_from('<H', buf, pos)[0]; pos += 2
            if v == 0xffff: return out, pos
            out.append(v)
    if t == 'arrd':
        out = []
        while True:
            if pos+2 > L: raise Fail
            if buf[pos:pos+2] == b'\xff\xff': return out, pos+2
            v, pos = rd(buf, pos, 'd8'); out.append(v)
    raise Fail

class Budget(Exception): pass

def parse_stream(buf, types, learn=True, budget=200000, tail=0, alt=None):
    """Two stages: first exactly the original method (one section separator, learned types only); only if that
    fails, a second attempt with the types @p alt ({ID: type}, usually klassentypen()) and up to ABSCHNITTE
    separators. So every record that was readable before stays bit-identical."""
    alt = alt or {}
    try:
        return _parse_stream(buf, types, learn, budget, tail, erweitert=False, alt=alt)
    except (Fail, Budget):
        if not (alt or ABSCHNITTE > 1):
            raise
        return _parse_stream(buf, types, learn, budget, tail, erweitert=True, alt=alt)


def _parse_stream(buf, types, learn=True, budget=200000, tail=0, erweitert=False, alt=None):
    """Parse a property stream; for unknown IDs a type is searched by backtracking (if learn).
    Returns (props, new_types); props = list of (pid, type, value) with nested obj."""
    steps = [0]
    sep = [0]
    newt = {}
    def T(pid):
        return types.get(pid) or newt.get(pid)
    def seq(pos, term, acc, cont):
        steps[0] += 1
        if steps[0] > budget: raise Budget
        if pos + 2 > len(buf): raise Fail
        pid = struct.unpack_from('<H', buf, pos)[0]
        if pid == term:
            return cont(pos+2, acc)
        if pid == 0xffff and term == 0 and sep[0] < (ABSCHNITTE if erweitert else 1):
            # one section per inheritance level, separated by ff ff (empty ones too: ff ff ff ff); newer classes
            # (Phoenix Contact 170-185) have up to four
            sep[0] += 1
            try:
                return seq(pos+2, term, acc + [(0xffff, 'sep', None)], cont)
            except Fail:
                sep[0] -= 1; raise
        if pid in (0, 0xffff): raise Fail
        if pid < 0xe000 and pid not in (0x0380, 0x0381):
            # property IDs are e000-fffe (every value check below requires that of the next ID); the end of an
            # object is the one place without that check, so a value read as an empty object ("ff ff" = class ffff +
            # end) would otherwise go on with an invented ID from the middle of the value (older archive: page
            # property ee4a = d8 whose bytes begin with ff ff)
            raise Fail
        if pid == 0x0380:
            # array encoding: 80 03 | u32 X | u8 | u32 count | count x null-terminated string
            if pos+11 > len(buf): raise Fail
            x = struct.unpack_from('<I', buf, pos+2)[0]; n = struct.unpack_from('<I', buf, pos+7)[0]
            if n > 512: raise Fail
            p2 = pos+11; vals = []
            for _ in range(n):
                v, p2 = rd(buf, p2, 'str'); vals.append(v)
            return seq(p2, term, acc + [(0x0380, 'arrS', (x, buf[pos+6], vals))], cont)
        if pid == 0x0381:
            # number array, same header as 80 03: 81 03 | u32 X | u8 | u32 count | count x d8
            # (seen in the plot frame record, Form.eod class 21: X = 0x5405, 10 x 42.0 = column widths FN1_001)
            if pos+11 > len(buf): raise Fail
            x = struct.unpack_from('<I', buf, pos+2)[0]; n = struct.unpack_from('<I', buf, pos+7)[0]
            if n > 4096 or pos+11+8*n > len(buf): raise Fail
            vals = list(struct.unpack_from('<%dd' % n, buf, pos+11))
            return seq(pos+11+8*n, term, acc + [(0x0381, 'arrD', (x, buf[pos+6], vals))], cont)
        t = T(pid)
        cands = [t] if t else (CANDS if learn else [])
        e_ = alt.get(pid) if alt else None
        if erweitert and e_ and e_ != t:
            # the type per ID depends on the class: learned global type first, the class-dependent one as second
            # attempt - records readable so far stay unchanged
            cands = [t, e_] if t else [e_] + [c for c in CANDS if c != e_]
        if t and learn and AUSWEICHTYPEN:
            # the type per ID does not hold in every object (Phoenix Contact: eb03 in ee86 connection point objects is
            # text "2,3,4" instead of b1): if the known type fails, try the others. Records readable so far stay the
            # same (known type first).
            cands = [t] + [c for c in CANDS if c != t]
        for c in cands:
            added = False
            if not t:
                newt[pid] = c; added = True
            try:
                if c == 'obj':
                    if pos+4 > len(buf): raise Fail
                    oc = struct.unpack_from('<H', buf, pos+2)[0]
                    if pos+6 <= len(buf):
                        nx = struct.unpack_from('<H', buf, pos+4)[0]
                        if not (nx >= 0xe000 or nx in (0x0380, 0x0381)): raise Fail
                    def after_obj(p2, sub, pid=pid, oc=oc):
                        return seq(p2, term, acc + [(pid, 'obj', (oc, sub))], cont)
                    return seq(pos+4, 0xffff, [], after_obj)
                if c == 'dN':
                    prevn = None
                    if pid == 0xeb1f:
                        for a in acc:
                            if a[0] == 0xeb1e: prevn = len(a[2])
                    ks = [prevn] if prevn is not None else range(0, 33)
                    for k in ks:
                        p2 = pos+2+8*k
                        if p2+2 > len(buf): break
                        nx = struct.unpack_from('<H', buf, p2)[0]
                        if not (nx >= 0xe000 or nx == 0): continue
                        v = list(struct.unpack_from('<%dd' % k, buf, pos+2))
                        if not all(x == 0.0 or abs(x) == float('inf') or 1e-300 < abs(x) < 1e7 or abs(abs(x) - 1.7976931348623204e+52) < 1e40 for x in v):
                            continue
                        try:
                            return seq(p2, term, acc + [(pid, c, v)], cont)
                        except Fail:
                            continue
                    raise Fail
                v, p2 = rd(buf, pos+2, c)
                if p2+2 <= len(buf):
                    nx = struct.unpack_from('<H', buf, p2)[0]
                    if not (nx >= 0xe000 or nx == 0 or nx in (0x0380, 0x0381)): raise Fail
                return seq(p2, term, acc + [(pid, c, v)], cont)
            except Fail:
                if added: del newt[pid]
                continue
        raise Fail
    def done(pos, acc):
        if any(buf[pos:len(buf)-tail]): raise Fail
        return acc
    props = seq(0, 0, [], done)
    return props, dict(newt)
