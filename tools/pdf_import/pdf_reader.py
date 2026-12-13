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
"""Reader of the vector PDFs QElectroTech writes (Qt's PDF engine).

Only the Python standard library: zlib inflates Qt's streams.

    doc = PdfDocument.open("project.pdf")
    check_creator(doc)                 # raises NotQElectroTechError
    for page in doc.pages():
        content = page.content()       # strokes, fills, texts, images
        page.links()                   # link annotations, raw

What Qt writes (QElectroTech 0.200, Qt 6): PDF 1.4, a classic xref
table, no object streams, every stream FlateDecode, text as Type0 fonts
(Identity-H) with a ToUnicode map, one content stream per page. The
painter's transforms come as "cm" inside q/Q: an element is drawn in its
own coordinates below a cm that places it. The reader also takes xref
streams and object streams, and falls back to scanning for "n 0 obj"
when the xref table is broken, so that a PDF passed through another
program still opens.

Coordinates: everything the interpreter returns is in PDF user space of
the page (points, y up), with the CTM of each item kept beside it, so
that frame.py can go back to QElectroTech's scene coordinates.

A PDF may come from anyone: every count, length and nesting the file
states is checked against the size of the file or a named limit before it
is used, so that a crafted file ends in a PdfError, not in a loop or in
all the memory.
"""

import hashlib
import math
import re
import zlib


class PdfError(Exception):
    """A PDF this reader cannot read; the message is for the user."""


class NotQElectroTechError(PdfError):
    """A readable PDF that QElectroTech did not write."""


# Limits of what a PDF may make the reader hold. The largest stream of the
# 27 examples inflates to 2.5 MB (perceuse, one folio) and the largest
# example project is 3.5 MB (an attached project, #2131, is one stream);
# all the streams of one example come to 4.2 MB at most (industrial).
MAX_STREAM_BYTES = 64 * 1024 * 1024      # one stream, inflated
MAX_INFLATED_BYTES = 256 * 1024 * 1024   # all the streams of a document
MAX_NESTING = 64                         # arrays and dictionaries in one another,
                                         # levels of the page tree
MAX_CODES = 0x10000                      # entries of a font's character map or widths:
                                         # one per character code (two bytes at most)


# ---------------------------------------------------------------------------
# objects

class Name(str):
    """A PDF name (/Type), kept apart from strings."""

    def __repr__(self):
        return "/" + str(self)


class Ref:
    __slots__ = ("num", "gen")

    def __init__(self, num, gen=0):
        self.num, self.gen = num, gen

    def __eq__(self, other):
        return isinstance(other, Ref) and (self.num, self.gen) == (other.num, other.gen)

    def __hash__(self):
        return hash((self.num, self.gen))

    def __repr__(self):
        return f"{self.num} {self.gen} R"


class Operator(str):
    """A keyword of a content stream (m, l, Tj...)."""


class Stream:
    __slots__ = ("dict", "raw", "_data")

    def __init__(self, dictionary, raw):
        self.dict, self.raw, self._data = dictionary, raw, None

    def data(self, doc=None):
        """The decoded bytes; PdfError for a filter this reader lacks."""
        if self._data is None:
            self._data = _decode(self.dict, self.raw, doc)
        return self._data


def _as_list(value):
    if value is None:
        return []
    return value if isinstance(value, list) else [value]


def inflate(data, limit=None, past=None):
    """@p data inflated by zlib, at most @p limit (MAX_STREAM_BYTES) bytes:
    PdfError past it, @p past as its message when given. A stream cut
    short gives what inflates. A stream damaged midway is a PdfError, not
    the part before the damage: zlib gives none of it back (nor did this
    reader before it had limits), and a folio read in part would lose
    some of its drawing without a word."""
    limit = MAX_STREAM_BYTES if limit is None else limit
    try:
        out = zlib.decompressobj().decompress(data, limit + 1)
    except zlib.error as e:
        raise PdfError(f"A compressed stream of the PDF is damaged ({e}).")
    if len(out) > limit:
        raise PdfError(past or f"A compressed stream of the PDF inflates to more than "
                               f"{limit // (1024 * 1024)} MB; this import does not read it.")
    return out


def _decode(dictionary, raw, doc):
    resolve = doc.resolve if doc else (lambda v: v)
    filters = [resolve(f) for f in _as_list(resolve(dictionary.get("Filter")))]
    params = [resolve(p) for p in _as_list(resolve(dictionary.get("DecodeParms")))]
    data = raw
    for i, name in enumerate(filters):
        p = params[i] if i < len(params) and isinstance(params[i], dict) else {}
        if name in ("FlateDecode", "Fl"):
            if doc is None:
                data = inflate(data)
            else:
                # what is left of the document's limit bounds this stream
                # as well, so that the memory never holds more than it
                left = MAX_INFLATED_BYTES - doc.inflated
                past = (f"The streams of the PDF inflate to more than "
                        f"{MAX_INFLATED_BYTES // (1024 * 1024)} MB; this import "
                        f"does not read it.")
                data = inflate(data, left, past) if left < MAX_STREAM_BYTES else inflate(data)
                doc.inflated += len(data)
            predictor = resolve(p.get("Predictor", 1))
            if predictor and predictor >= 10:
                columns = resolve(p.get("Columns", 1))
                if type(columns) is not int or columns < 1:
                    raise PdfError("The PDF is damaged (a predictor without its columns).")
                data = _png_unpredict(data, columns)
            elif predictor and predictor != 1:
                raise PdfError(f"The PDF uses a predictor this import cannot read ({predictor}).")
        else:
            raise PdfError(f"The PDF uses a stream filter this import cannot read ({name}).")
    return data


def _png_unpredict(data, columns):
    row = columns + 1
    out, prev = bytearray(), bytearray(columns)
    for k in range(0, len(data), row):
        kind, line = data[k], bytearray(data[k + 1:k + row])
        for i in range(len(line)):
            left = line[i - 1] if i else 0
            if kind == 1:
                line[i] = (line[i] + left) & 255
            elif kind == 2:
                line[i] = (line[i] + prev[i]) & 255
            elif kind == 3:
                line[i] = (line[i] + (left + prev[i]) // 2) & 255
            elif kind == 4:
                up, ul = prev[i], prev[i - 1] if i else 0
                pa, pb, pc = abs(up - ul), abs(left - ul), abs(left + up - 2 * ul)
                pr = left if pa <= pb and pa <= pc else (up if pb <= pc else ul)
                line[i] = (line[i] + pr) & 255
        out += line
        prev = line
    return bytes(out)


# ---------------------------------------------------------------------------
# lexer and parser (files and content streams)

WHITE = b" \t\r\n\f\0"
DELIM = b"()<>[]{}/%"
_NUMBER = re.compile(rb"[+-]?(\d+\.?\d*|\.\d+)")
_ESCAPES = {ord("n"): 10, ord("r"): 13, ord("t"): 9, ord("b"): 8, ord("f"): 12,
            ord("("): 40, ord(")"): 41, ord("\\"): 92}


class Lexer:
    def __init__(self, data, pos=0):
        self.data, self.pos = data, pos

    def skip_space(self):
        d, n = self.data, len(self.data)
        while self.pos < n:
            c = d[self.pos]
            if c in WHITE:
                self.pos += 1
            elif c == 37:  # % comment
                while self.pos < n and d[self.pos] not in b"\r\n":
                    self.pos += 1
            else:
                break

    def token(self):
        """The next token: a value, an Operator, or b"[", b"]", b"<<",
        b">>"; None at the end."""
        self.skip_space()
        d = self.data
        if self.pos >= len(d):
            return None
        c = d[self.pos]
        if c == 47:  # /Name
            end = self.pos + 1
            while end < len(d) and d[end] not in WHITE and d[end] not in DELIM:
                end += 1
            raw = d[self.pos + 1:end]
            self.pos = end
            raw = re.sub(rb"#([0-9A-Fa-f]{2})", lambda m: bytes([int(m.group(1), 16)]), raw)
            return Name(raw.decode("latin-1"))
        if c == 40:
            return self._literal()
        if c == 60:
            if d[self.pos:self.pos + 2] == b"<<":
                self.pos += 2
                return b"<<"
            end = d.find(b">", self.pos)
            if end < 0:
                raise PdfError("The PDF is damaged (an unterminated hex string).")
            hexa = re.sub(rb"[^0-9A-Fa-f]", b"", d[self.pos + 1:end])
            self.pos = end + 1
            if len(hexa) % 2:
                hexa += b"0"
            return bytes.fromhex(hexa.decode())
        if c == 62 and d[self.pos:self.pos + 2] == b">>":
            self.pos += 2
            return b">>"
        if c in b"[]{}":
            self.pos += 1
            return bytes([c])
        if c == 41 or c == 62:  # stray ) or >
            self.pos += 1
            return self.token()
        m = _NUMBER.match(d, self.pos)
        if m and (m.end() >= len(d) or d[m.end()] in WHITE or d[m.end()] in DELIM):
            self.pos = m.end()
            text = m.group(0)
            # no PDF number has 19 digits: a longer one is read as a float,
            # which int() would refuse past 4300 digits
            return float(text) if b"." in text or len(text) > 18 else int(text)
        end = self.pos
        while end < len(d) and d[end] not in WHITE and d[end] not in DELIM:
            end += 1
        if end == self.pos:
            end += 1
        word = d[self.pos:end]
        self.pos = end
        if word == b"true":
            return True
        if word == b"false":
            return False
        if word == b"null":
            return None
        return Operator(word.decode("latin-1"))

    def _literal(self):
        d, i, depth = self.data, self.pos + 1, 1
        out = bytearray()
        while i < len(d):
            c = d[i]
            if c == 92:  # backslash
                i += 1
                if i >= len(d):
                    break
                e = d[i]
                if e in _ESCAPES:
                    out.append(_ESCAPES[e])
                elif 48 <= e <= 55:
                    j = i
                    while j < i + 3 and j < len(d) and 48 <= d[j] <= 55:
                        j += 1
                    out.append(int(d[i:j], 8) & 255)
                    i = j - 1
                elif e == 13:
                    if i + 1 < len(d) and d[i + 1] == 10:
                        i += 1
                elif e != 10:
                    out.append(e)
            elif c == 40:
                depth += 1
                out.append(c)
            elif c == 41:
                depth -= 1
                if depth == 0:
                    self.pos = i + 1
                    return bytes(out)
                out.append(c)
            else:
                out.append(c)
            i += 1
        raise PdfError("The PDF is damaged (an unterminated string).")

    def parse(self, tok=None, depth=0):
        """The next object, with arrays, dictionaries and n g R."""
        if tok is None:
            tok = self.token()
        if tok in (b"[", b"<<") and depth >= MAX_NESTING:
            raise PdfError("The PDF is damaged (arrays or dictionaries nested too deep).")
        if tok == b"[":
            items = []
            while True:
                t = self.token()
                if t is None:
                    raise PdfError("The PDF is damaged (an unterminated array).")
                if t == b"]":
                    break
                items.append(self.parse(t, depth + 1))
            return _refs(items)
        if tok == b"<<":
            items = []
            while True:
                t = self.token()
                if t is None:
                    raise PdfError("The PDF is damaged (an unterminated dictionary).")
                if t == b">>":
                    break
                items.append(self.parse(t, depth + 1))
            items = _refs(items)
            return {str(items[k]): items[k + 1] if k + 1 < len(items) else None
                    for k in range(0, len(items), 2) if isinstance(items[k], Name)}
        return tok


def _refs(items):
    """Folds "n g R" in a list into Ref objects."""
    out = []
    for t in items:
        if (isinstance(t, Operator) and t == "R" and len(out) >= 2
                and type(out[-1]) is int and type(out[-2]) is int):
            gen = out.pop()
            out.append(Ref(out.pop(), gen))
        else:
            out.append(t)
    return out


# ---------------------------------------------------------------------------
# document

_OBJ = re.compile(rb"(?<![0-9])(\d+)\s+(\d+)\s+obj\b")


class PdfDocument:
    def __init__(self, data):
        self.data = data
        self.offsets = {}        # num -> byte offset of "n g obj"
        self.in_objstm = {}      # num -> (stream num, index)
        self.cache = {}
        self.trailer = {}
        self.repaired = False    # True when the xref had to be rebuilt
        self.inflated = 0        # bytes inflated so far (MAX_INFLATED_BYTES)
        if not data.lstrip()[:5] == b"%PDF-":
            raise PdfError("The file is not a PDF.")
        try:
            self._read_xref()
            self.root
        except (PdfError, ValueError, IndexError, KeyError, TypeError, OverflowError):
            self._scan()
        if self.trailer.get("Encrypt") is not None:
            raise PdfError("The PDF is encrypted; QElectroTech's PDFs are not, "
                           "so this import cannot read it.")
        if not isinstance(self.root, dict):
            raise PdfError("The PDF is damaged (no document catalog).")

    @classmethod
    def open(cls, path):
        with open(path, "rb") as f:
            return cls(f.read())

    # -- xref
    def _read_xref(self):
        d = self.data
        k = d.rfind(b"startxref")
        if k < 0:
            raise PdfError("no startxref")
        pos = int(Lexer(d, k + 9).token())
        seen = set()
        while pos is not None and pos not in seen:
            seen.add(pos)
            lx = Lexer(d, pos)
            lx.skip_space()
            if d.startswith(b"xref", lx.pos):
                trailer = self._xref_table(lx)
            else:
                trailer = self._xref_stream(lx)
            for key, value in trailer.items():
                self.trailer.setdefault(key, value)
            prev = trailer.get("Prev")
            pos = prev if isinstance(prev, int) else None

    def _xref_table(self, lx):
        lx.pos += 4
        while True:
            t = lx.token()
            if t == Operator("trailer"):
                return lx.parse()
            first, count = t, lx.token()
            if type(first) is not int or type(count) is not int or first < 0 or count < 0:
                raise PdfError("bad xref")
            lx.skip_space()
            # 20 bytes an entry, 19 with some writers: more entries than
            # the rest of the file holds is a damaged table, not a loop; the
            # table is then ignored and the file read by _scan(), under the
            # same limits
            if count > (len(lx.data) - lx.pos) // 19 + 1:
                raise PdfError(f"The PDF is damaged (an xref section of {count} entries is "
                               f"longer than the file).")
            for i in range(count):
                line = lx.data[lx.pos:lx.pos + 20]
                off, _gen, kind = line[:10], line[11:16], line[17:18]
                lx.pos += 20
                if kind == b"n":
                    self.offsets.setdefault(first + i, int(off))
                lx.skip_space()

    def _xref_stream(self, lx):
        lx.token(), lx.token(), lx.token()        # n g obj
        obj = self._read_body(lx)
        if not isinstance(obj, Stream) or obj.dict.get("Type") != "XRef":
            raise PdfError("bad xref stream")
        data = obj.data(self)
        widths = obj.dict["W"]
        index = obj.dict.get("Index", [0, obj.dict["Size"]])
        if (not isinstance(widths, list) or not all(type(w) is int and 0 <= w <= 8 for w in widths)
                or not isinstance(index, list) or not all(type(v) is int and v >= 0 for v in index)):
            raise PdfError("bad xref stream")
        if len(index) % 2:
            raise PdfError("The PDF is damaged (an xref stream /Index of odd length).")
        row, at = sum(widths), 0
        if sum(index[1::2]) * max(1, row) > len(data):
            raise PdfError("The PDF is damaged (an xref stream lists more entries than it "
                           "holds).")
        for s in range(0, len(index), 2):
            for num in range(index[s], index[s] + index[s + 1]):
                fields, p = [], at
                for w in widths:
                    fields.append(int.from_bytes(data[p:p + w], "big") if w else None)
                    p += w
                at += row
                kind = 1 if fields[0] is None else fields[0]
                if kind == 1:
                    self.offsets.setdefault(num, fields[1])
                elif kind == 2:
                    self.in_objstm.setdefault(num, (fields[1], fields[2]))
        return obj.dict

    def _scan(self):
        """Rebuilds the table from every "n g obj" in the file: the last
        one of a number wins, as with incremental updates."""
        self.repaired = True
        self.offsets, self.in_objstm, self.cache = {}, {}, {}
        for m in _OBJ.finditer(self.data):
            self.offsets[int(m.group(1))] = m.start()
        trailer = {}
        for m in re.finditer(rb"trailer\s*<<", self.data):
            try:
                t = Lexer(self.data, m.end() - 2).parse()
                trailer.update({k: v for k, v in t.items() if v is not None})
            except PdfError:
                pass
        for num in list(self.offsets):
            try:
                obj = self.get(num)
            except PdfError:
                continue
            if isinstance(obj, Stream) and obj.dict.get("Type") == "ObjStm":
                for i, inner in enumerate(self._objstm_numbers(obj)):
                    self.in_objstm.setdefault(inner, (num, i))
            if isinstance(obj, Stream) and obj.dict.get("Type") == "XRef":
                trailer.update({k: v for k, v in obj.dict.items()
                                if k in ("Root", "Info", "Encrypt", "ID")})
        if "Root" not in trailer:
            for num in self.offsets:
                obj = self.get(num)
                if isinstance(obj, dict) and obj.get("Type") == "Catalog":
                    trailer["Root"] = Ref(num)
        self.trailer = trailer
        if "Root" not in trailer:
            raise PdfError("The PDF is damaged: no document catalog was found.")

    def _objstm_pairs(self, stream):
        """The numbers and offsets an object stream starts with."""
        data = stream.data(self)
        n = stream.dict.get("N")
        # each pair takes four bytes at least ("1 0 ")
        if type(n) is not int or n < 0 or 4 * n > len(data):
            raise PdfError("The PDF is damaged (an object stream lists more objects than it "
                           "holds).")
        lx = Lexer(data)
        return [lx.token() for _ in range(2 * n)]

    def _objstm_numbers(self, stream):
        return self._objstm_pairs(stream)[0::2]

    def _read_body(self, lx):
        obj = lx.parse()
        save = lx.pos
        t = lx.token()
        if t == Operator("stream") and isinstance(obj, dict):
            d = self.data
            start = lx.pos
            if d[start:start + 2] == b"\r\n":
                start += 2
            elif d[start:start + 1] in (b"\n", b"\r"):
                start += 1
            length = obj.get("Length")
            if isinstance(length, Ref):
                try:
                    length = self.get(length.num)
                except PdfError:
                    length = None
            end = start + length if isinstance(length, int) else -1
            if not (0 <= end <= len(d)) or d.find(b"endstream", end, end + 40) < 0:
                end = d.find(b"endstream", start)
                if end < 0:
                    raise PdfError("The PDF is damaged (a stream without its end).")
                while end > start and d[end - 1] in b"\r\n":
                    end -= 1
            return Stream(obj, d[start:end])
        lx.pos = save
        return obj

    def get(self, num):
        if num in self.cache:
            return self.cache[num]
        if num in self.in_objstm:
            snum, index = self.in_objstm[num]
            stream = self.get(snum)
            if not isinstance(stream, Stream):
                raise PdfError(f"The PDF is damaged (object {num} is in a missing stream).")
            pairs = self._objstm_pairs(stream)
            first = stream.dict["First"]
            obj = Lexer(stream.data(self), first + pairs[2 * index + 1]).parse()
        elif num in self.offsets:
            lx = Lexer(self.data, self.offsets[num])
            n, g, kw = lx.token(), lx.token(), lx.token()
            if n != num or kw != Operator("obj"):
                raise PdfError(f"The PDF is damaged (object {num} is not where the xref says).")
            obj = self._read_body(lx)
        else:
            obj = None
        self.cache[num] = obj
        return obj

    def resolve(self, value):
        depth = 0
        while isinstance(value, Ref):
            value = self.get(value.num)
            depth += 1
            if depth > 32:
                raise PdfError("The PDF is damaged (a loop of references).")
        return value

    @property
    def root(self):
        return self.resolve(self.trailer.get("Root"))

    def info(self):
        """Creator, Producer, Title... of the Info dictionary, as text."""
        info = self.resolve(self.trailer.get("Info")) or {}
        return {k: text_string(self.resolve(v)) for k, v in info.items()
                if isinstance(self.resolve(v), bytes)}

    def pages(self):
        out, seen = [], set()

        def walk(node, inherited, depth=0):
            node_d = self.resolve(node)
            if not isinstance(node_d, dict) or id(node_d) in seen:
                return
            if depth > MAX_NESTING:
                raise PdfError("The PDF is damaged (its page tree is nested too deep).")
            seen.add(id(node_d))
            attrs = dict(inherited)
            for key in ("Resources", "MediaBox", "CropBox", "Rotate"):
                if key in node_d:
                    attrs[key] = self.resolve(node_d[key])
            if node_d.get("Type") == "Pages" or "Kids" in node_d:
                kids = self.resolve(node_d.get("Kids")) or []
                for kid in kids if isinstance(kids, list) else []:
                    walk(kid, attrs, depth + 1)
            else:
                out.append(Page(self, node_d, attrs, len(out)))

        walk(self.root.get("Pages"), {})
        return out


def text_string(raw):
    """A PDF text string: UTF-16 with a byte order mark, else
    PDFDocEncoding (close enough to Latin-1 for names)."""
    if raw[:2] == b"\xfe\xff":
        return raw[2:].decode("utf-16-be", "replace")
    if raw[:2] == b"\xff\xfe":
        return raw[2:].decode("utf-16-le", "replace")
    if raw[:3] == b"\xef\xbb\xbf":
        return raw[3:].decode("utf-8", "replace")
    return raw.decode("latin-1")


# ---------------------------------------------------------------------------
# the creator check

CREATOR = "QElectroTech"


def is_qelectrotech(doc):
    """True when the Creator of @p doc says QElectroTech: "QElectroTech"
    from --export-pdf, "QElectroTech <version>" from File > Print."""
    creator = doc.info().get("Creator", "").strip()
    return creator == CREATOR or creator.startswith(CREATOR + " ")


def check_creator(doc):
    """Raises NotQElectroTechError with a message for the user when
    @p doc was not written by QElectroTech."""
    if is_qelectrotech(doc):
        return
    info = doc.info()
    creator = info.get("Creator") or info.get("Producer") or "an unknown program"
    raise NotQElectroTechError(
        f"This PDF was not made by QElectroTech (it was made by {creator}). "
        "Only PDFs exported or printed from QElectroTech can be turned back "
        "into a project; place any other PDF on a folio as a picture.")


# ---------------------------------------------------------------------------
# the project attached by --export-pdf --embed-project (#2131)

PROJECT_SUFFIX = ".qet"


def _name_tree(doc, node, depth=0):
    """The (key, value) pairs of a name tree (/Names and /Kids)."""
    node = doc.resolve(node)
    if not isinstance(node, dict) or depth > MAX_NESTING:
        return []
    out = []
    names = doc.resolve(node.get("Names"))
    if isinstance(names, list):
        out += [(doc.resolve(names[k]), names[k + 1]) for k in range(0, len(names) - 1, 2)]
    kids = doc.resolve(node.get("Kids"))
    for kid in kids if isinstance(kids, list) else []:
        out += _name_tree(doc, kid, depth + 1)
    return out


def _file_name(doc, spec):
    for key in ("UF", "F"):
        v = doc.resolve(spec.get(key))
        if isinstance(v, bytes):
            return text_string(v)
    return ""


_XML_PROLOG = re.compile(rb"(\xef\xbb\xbf)?\s*(<\?[^>]*\?>\s*|<!--.*?-->\s*)*<project[\s/>]",
                         re.S)


def looks_like_project(data):
    """True when @p data is XML whose root is <project ...>, as
    QElectroTech writes a .qet, with its end tag: the least to ask of an
    attached project that states neither its size nor its checksum."""
    if _XML_PROLOG.match(data) is None:
        return False
    return b"</project>" in data[-4096:] or data.rstrip().endswith(b"/>")


def _attached(doc, spec, name):
    """The bytes of the project @p spec names; PdfError when they cannot
    be taken as they are."""
    ef = doc.resolve(spec.get("EF"))
    stream = doc.resolve((ef or {}).get("UF") or (ef or {}).get("F")) \
        if isinstance(ef, dict) else None
    if not isinstance(stream, Stream):
        raise PdfError(f"The project attached to the PDF ({name}) has no content.")
    data = stream.data(doc)
    params = doc.resolve(stream.dict.get("Params"))
    params = params if isinstance(params, dict) else {}
    size, checksum = doc.resolve(params.get("Size")), doc.resolve(params.get("CheckSum"))
    if isinstance(size, int) and size != len(data):
        raise PdfError(f"The project attached to the PDF ({name}) is damaged: "
                       f"{len(data)} bytes where it states {size}.")
    if isinstance(checksum, bytes) and hashlib.md5(data).digest() != checksum:
        raise PdfError(f"The project attached to the PDF ({name}) is damaged: "
                       f"its MD5 checksum is not the one it states.")
    if not looks_like_project(data):
        raise PdfError(f"The file attached to the PDF as {name} is not a QElectroTech "
                       f"project (no <project> root).")
    return data


def attached_project(doc, passed_over=None):
    """The project QElectroTech attached to the PDF (Export to PDF,
    "Include the project file", or --export-pdf --embed-project):
    (file name, the bytes of the .qet), or None when there is none.
    An attachment that cannot be taken as it is (its stream is damaged,
    its size or MD5 checksum is not the one it states, or it is not XML
    with a <project> root) is passed over for the next one, its reason
    added to the list @p passed_over; PdfError, with the first reason,
    when no attachment can be taken.

    The attachment is a file specification with /AFRelationship /Source,
    named in the catalog's /AF and in its /Names /EmbeddedFiles, whose
    /EF /F stream is the .qet "Save a copy for older versions" writes,
    with /Params /Size and /CheckSum (sources/pdf_links.cpp, embedFile())."""
    root = doc.root
    specs = []
    af = doc.resolve(root.get("AF"))
    for spec in af if isinstance(af, list) else []:
        specs.append(doc.resolve(spec))
    names = doc.resolve(root.get("Names"))
    if isinstance(names, dict):
        specs += [doc.resolve(v) for _, v in _name_tree(doc, names.get("EmbeddedFiles"))]
    seen, errors = set(), []
    for spec in specs:
        # /AF and /EmbeddedFiles name the same specification
        if not isinstance(spec, dict) or id(spec) in seen:
            continue
        seen.add(id(spec))
        name = _file_name(doc, spec)
        if (doc.resolve(spec.get("AFRelationship")) != "Source"
                or not name.lower().endswith(PROJECT_SUFFIX)):
            continue
        try:
            data = _attached(doc, spec, name)
        except PdfError as e:
            errors.append(str(e))
            continue
        if passed_over is not None:
            passed_over += errors
        return name, data
    if errors:
        raise PdfError(errors[0] if len(errors) == 1 else
                       f"{errors[0]} ({len(errors) - 1} more attached project(s) passed "
                       f"over as well.)")
    return None


# ---------------------------------------------------------------------------
# geometry

IDENTITY = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def mul(m, n):
    """The matrix m then n (PDF order: m x n)."""
    a, b, c, d, e, f = m
    A, B, C, D, E, F = n
    return (a * A + b * C, a * B + b * D, c * A + d * C, c * B + d * D,
            e * A + f * C + E, e * B + f * D + F)


def apply(m, x, y):
    return (m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5])


def inverse(m):
    a, b, c, d, e, f = m
    det = a * d - b * c
    if abs(det) < 1e-12:
        raise PdfError("The PDF has a degenerate transformation.")
    return (d / det, -b / det, -c / det, a / det,
            (c * f - d * e) / det, (b * e - a * f) / det)


def scale_of(m):
    """The linear scale of @p m (for line widths)."""
    return math.sqrt(abs(m[0] * m[3] - m[1] * m[2]))


def flatten_cubic(p0, p1, p2, p3, tolerance):
    """Points after p0 along the cubic Bézier, within @p tolerance."""
    out = []

    def flat(a, b, c, d):
        ux = 3 * b[0] - 2 * a[0] - d[0]
        uy = 3 * b[1] - 2 * a[1] - d[1]
        vx = 3 * c[0] - a[0] - 2 * d[0]
        vy = 3 * c[1] - a[1] - 2 * d[1]
        return max(ux * ux, vx * vx) + max(uy * uy, vy * vy) <= 16 * tolerance * tolerance

    def split(a, b, c, d, depth):
        if depth > 16 or flat(a, b, c, d):
            out.append(d)
            return
        ab = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
        bc = ((b[0] + c[0]) / 2, (b[1] + c[1]) / 2)
        cd = ((c[0] + d[0]) / 2, (c[1] + d[1]) / 2)
        abc = ((ab[0] + bc[0]) / 2, (ab[1] + bc[1]) / 2)
        bcd = ((bc[0] + cd[0]) / 2, (bc[1] + cd[1]) / 2)
        m = ((abc[0] + bcd[0]) / 2, (abc[1] + bcd[1]) / 2)
        split(a, ab, abc, m, depth + 1)
        split(m, bcd, cd, d, depth + 1)

    split(p0, p1, p2, p3, 0)
    return out


class Subpath:
    """Segments in page coordinates: ("L", p0, p1) or
    ("C", p0, c1, c2, p3)."""
    __slots__ = ("start", "segments", "closed", "is_rect")

    def __init__(self, start):
        self.start, self.segments, self.closed, self.is_rect = start, [], False, False

    @property
    def current(self):
        return self.segments[-1][-1] if self.segments else self.start

    def polyline(self, tolerance=0.1):
        pts = [self.start]
        for seg in self.segments:
            if seg[0] == "L":
                pts.append(seg[2])
            else:
                pts.extend(flatten_cubic(seg[1], seg[2], seg[3], seg[4], tolerance))
        if self.closed and pts[-1] != pts[0]:
            pts.append(pts[0])
        return pts

    def has_curves(self):
        return any(seg[0] == "C" for seg in self.segments)

    def bbox(self):
        pts = [self.start] + [p for seg in self.segments for p in seg[1:]]
        xs, ys = [p[0] for p in pts], [p[1] for p in pts]
        return (min(xs), min(ys), max(xs), max(ys))


class PathItem:
    """One painted path: a stroke, a fill, or both (B, b).

    subpaths    page coordinates; Bézier curves kept as control points
    stroke      True when stroked; width is the effective width in page
                units (line width x scale of the CTM); color (r, g, b)
    fill        None, "nonzero" or "evenodd"; fill_color (r, g, b)
    dash        (array, phase) in page units, None for a solid line
    ctm         the CTM the path was built under (back to the drawing's
                own coordinates: inverse(ctm))
    index       order of painting on the page
    group       the q/Q nesting path of the item (id of each open q)
    """
    __slots__ = ("subpaths", "stroke", "fill", "width", "color", "fill_color",
                 "dash", "ctm", "index", "group", "line_width")

    def __init__(self, **kw):
        for k in self.__slots__:
            setattr(self, k, kw.get(k))

    def polylines(self, tolerance=0.1):
        return [sp.polyline(tolerance) for sp in self.subpaths]

    def bbox(self):
        boxes = [sp.bbox() for sp in self.subpaths]
        return (min(b[0] for b in boxes), min(b[1] for b in boxes),
                max(b[2] for b in boxes), max(b[3] for b in boxes))


class TextItem:
    """The text of one BT ... ET block (Qt writes one drawText per block,
    one Tj per glyph).

    origin      page coordinates of the baseline start of the first glyph
    end         page coordinates of the baseline end of the last glyph
    size        font size in page units (vertical scale)
    direction   unit vector of the baseline in page coordinates
    font        the resource name (/F11) and base_font (LiberationSans...)
    ascent      the font's ascent in em (its descriptor), None without one
    raw         the bytes of the shown strings, concatenated
    text        decoded through the font's ToUnicode map, None without one
    color       fill color; ctm, index, group as PathItem
    """
    __slots__ = ("origin", "end", "size", "direction", "font", "base_font", "ascent",
                 "raw", "text", "color", "ctm", "index", "group")

    def __init__(self, **kw):
        for k in self.__slots__:
            setattr(self, k, kw.get(k))


class ImageItem:
    """An image XObject: the corners of its unit square on the page."""
    __slots__ = ("name", "corners", "width", "height", "ctm", "index", "group")

    def __init__(self, **kw):
        for k in self.__slots__:
            setattr(self, k, kw.get(k))


class PageContent:
    """What a page paints. base_ctm is the CTM in force when the first
    q of the page opens: Qt's page matrix (points, y up, 72/96), below
    which it writes what it has transformed itself."""

    def __init__(self):
        self.paths, self.texts, self.images, self.clips = [], [], [], 0
        self.base_ctm = None

    @property
    def strokes(self):
        return [p for p in self.paths if p.stroke]

    @property
    def fills(self):
        return [p for p in self.paths if p.fill]


class Link:
    """A link annotation, kept raw for the cross references (PR 3)."""
    __slots__ = ("rect", "dest", "action", "uri")

    def __init__(self, rect, dest, action, uri):
        self.rect, self.dest, self.action, self.uri = rect, dest, action, uri


# ---------------------------------------------------------------------------
# fonts

class Font:
    def __init__(self, doc, font_dict):
        self.base_font = str(doc.resolve(font_dict.get("BaseFont")) or "")
        self.two_byte = doc.resolve(font_dict.get("Subtype")) == "Type0"
        self.to_unicode = {}
        self.widths = {}
        self.default_width = 1000 if self.two_byte else 0
        self.ascent = None
        cmap = doc.resolve(font_dict.get("ToUnicode"))
        if isinstance(cmap, Stream):
            try:
                self._read_cmap(cmap.data(doc))
            except PdfError:
                # a damaged map: the texts are left undecoded (text None)
                self.to_unicode = {}
        if self.two_byte:
            desc = doc.resolve((doc.resolve(font_dict.get("DescendantFonts")) or [None])[0])
            if isinstance(desc, dict):
                self._read_ascent(doc, desc)
                self.default_width = doc.resolve(desc.get("DW", 1000))
                w = [doc.resolve(v) for v in doc.resolve(desc.get("W")) or []]
                k = 0
                try:
                    while k + 1 < len(w):
                        if isinstance(w[k + 1], list):
                            for i, v in enumerate(w[k + 1][:MAX_CODES]):
                                self.widths[w[k] + i] = doc.resolve(v)
                            k += 2
                        else:
                            # a range wider than the codes there are is damaged
                            if not 0 <= w[k + 1] - w[k] < MAX_CODES:
                                break
                            for code in range(w[k], w[k + 1] + 1):
                                self.widths[code] = w[k + 2]
                            k += 3
                        if len(self.widths) > MAX_CODES:
                            break
                except (TypeError, IndexError):
                    pass       # damaged widths: the rest take the default
        else:
            self._read_ascent(doc, font_dict)
            first = doc.resolve(font_dict.get("FirstChar", 0))
            for i, v in enumerate(doc.resolve(font_dict.get("Widths")) or []):
                self.widths[first + i] = doc.resolve(v)

    def _read_ascent(self, doc, font_dict):
        """The ascent of the font descriptor, in em: where Qt puts the
        baseline below the top of a text's box."""
        desc = doc.resolve(font_dict.get("FontDescriptor"))
        ascent = doc.resolve(desc.get("Ascent")) if isinstance(desc, dict) else None
        if isinstance(ascent, (int, float)) and 0 < ascent < 4000:
            self.ascent = ascent / 1000.0

    def _read_cmap(self, data):
        """The bfchar and bfrange entries of a ToUnicode map; PdfError
        for a damaged one (odd hex digits, a range backwards or wider than
        the codes there are, more entries than codes)."""
        def code(b):
            return int.from_bytes(b, "big")

        def uni(b):
            return b.decode("utf-16-be", "replace")

        def hexa(h):
            if len(h) % 2:
                raise PdfError("The PDF is damaged (a character map entry of odd length).")
            return bytes.fromhex(h.decode())

        def put(c, text):
            self.to_unicode[c] = text
            if len(self.to_unicode) > MAX_CODES:
                raise PdfError("The PDF is damaged (a character map longer than the codes "
                               "there are).")

        for block in re.findall(rb"beginbfchar(.*?)endbfchar", data, re.S):
            for src, dst in re.findall(rb"<([0-9A-Fa-f]+)>\s*<([0-9A-Fa-f]+)>", block):
                put(code(hexa(src)), uni(hexa(dst)))
        for block in re.findall(rb"beginbfrange(.*?)endbfrange", data, re.S):
            for lo, hi, dst in re.findall(
                    rb"<([0-9A-Fa-f]+)>\s*<([0-9A-Fa-f]+)>\s*(<[0-9A-Fa-f]+>|\[[^\]]*\])", block):
                lo, hi = code(hexa(lo)), code(hexa(hi))
                if not 0 <= hi - lo < MAX_CODES:
                    raise PdfError("The PDF is damaged (a character map range backwards or "
                                   "wider than the codes there are).")
                if dst.startswith(b"["):
                    for i, d in enumerate(re.findall(rb"<([0-9A-Fa-f]+)>", dst)[:hi - lo + 1]):
                        put(lo + i, uni(hexa(d)))
                else:
                    base = hexa(dst[1:-1])
                    last = code(base[-2:]) if len(base) >= 2 else code(base)
                    for i in range(hi - lo + 1):
                        # the last byte pair counts up; past 0xFFFF it is damaged
                        if last + i > 0xFFFF:
                            raise PdfError("The PDF is damaged (a character map range runs "
                                           "past its last code).")
                        put(lo + i, uni(base[:-2] + (last + i).to_bytes(2, "big")))

    def codes(self, raw):
        if self.two_byte:
            return [int.from_bytes(raw[i:i + 2], "big") for i in range(0, len(raw) - 1, 2)]
        return list(raw)

    def decode(self, raw):
        if not self.to_unicode:
            return None
        return "".join(self.to_unicode.get(c, "�") for c in self.codes(raw))

    def width(self, c):
        return self.widths.get(c, self.default_width) / 1000.0


# ---------------------------------------------------------------------------
# pages and the content interpreter

class Page:
    def __init__(self, doc, dictionary, attrs, index):
        self.doc, self.dict, self.index = doc, dictionary, index
        self.resources = attrs.get("Resources") or {}
        box = attrs.get("MediaBox") or [0, 0, 612, 792]
        box = [doc.resolve(v) for v in box] if isinstance(box, list) else []
        if (len(box) != 4 or not all(isinstance(v, (int, float)) and not isinstance(v, bool)
                                     and math.isfinite(v) for v in box)
                or box[0] == box[2] or box[1] == box[3]):
            raise PdfError(f"The PDF is damaged (page {index + 1} has no valid MediaBox).")
        self.media_box = tuple(float(v) for v in box)
        self.rotate = attrs.get("Rotate") or 0

    def content_bytes(self):
        contents = self.doc.resolve(self.dict.get("Contents"))
        parts = contents if isinstance(contents, list) else [contents]
        out = []
        for part in parts:
            s = self.doc.resolve(part)
            if isinstance(s, Stream):
                out.append(s.data(self.doc))
        return b"\n".join(out)

    def content(self, tolerance=0.1):
        return Interpreter(self.doc).run(self.content_bytes(), self.resources)

    def links(self):
        out = []
        for a in self.doc.resolve(self.dict.get("Annots")) or []:
            a = self.doc.resolve(a)
            if not isinstance(a, dict) or a.get("Subtype") != "Link":
                continue
            rect = tuple(float(self.doc.resolve(v)) for v in self.doc.resolve(a.get("Rect")) or [])
            action = self.doc.resolve(a.get("A"))
            dest = self.doc.resolve(a.get("Dest"))
            uri = None
            if isinstance(action, dict):
                if dest is None:
                    dest = self.doc.resolve(action.get("D"))
                u = self.doc.resolve(action.get("URI"))
                uri = text_string(u) if isinstance(u, bytes) else None
            out.append(Link(rect, dest, action, uri))
        return out


class _State:
    __slots__ = ("ctm", "line_width", "stroke", "fill", "dash", "font",
                 "font_size", "char_spacing", "word_spacing", "hscale",
                 "leading", "rise")

    def __init__(self):
        self.ctm = IDENTITY
        self.line_width = 1.0
        self.stroke = (0.0, 0.0, 0.0)
        self.fill = (0.0, 0.0, 0.0)
        self.dash = None
        self.font = None
        self.font_size = 0.0
        self.char_spacing = self.word_spacing = self.rise = self.leading = 0.0
        self.hscale = 1.0

    def copy(self):
        s = _State()
        for k in self.__slots__:
            setattr(s, k, getattr(self, k))
        return s


def _color(args):
    nums = [a for a in args if isinstance(a, (int, float))]
    if len(nums) == 1:
        return (float(nums[0]),) * 3
    if len(nums) == 3:
        return tuple(float(v) for v in nums)
    if len(nums) == 4:
        c, m, y, k = nums
        return ((1 - c) * (1 - k), (1 - m) * (1 - k), (1 - y) * (1 - k))
    return None   # a pattern: keep the previous colour


class Interpreter:
    MAX_DEPTH = 12

    def __init__(self, doc):
        self.doc = doc
        self.fonts = {}

    def run(self, data, resources):
        self.out = PageContent()
        self.counter = 0
        self.group_counter = 0
        self._run(data, resources, _State(), [], 0)
        return self.out

    def _font(self, resources, name):
        fonts = self.doc.resolve(resources.get("Font")) or {}
        ref = fonts.get(str(name))
        key = (id(fonts), str(name))
        if key not in self.fonts:
            fd = self.doc.resolve(ref)
            self.fonts[key] = Font(self.doc, fd) if isinstance(fd, dict) else None
        return self.fonts[key], str(name)

    def _run(self, data, resources, state, groups, depth):
        lx = Lexer(data)
        stack = []           # graphic states saved by q
        args = []
        path = []            # subpaths being built
        current = None       # current subpath
        clip_pending = False
        text = None          # (tm, tlm, item fields) inside BT
        out = self.out

        def emit_path(stroke, fill):
            nonlocal path, current
            if clip_pending:
                out.clips += 1
            if (stroke or fill) and path:
                scale = scale_of(state.ctm)
                dash = None
                if state.dash and state.dash[0]:
                    dash = ([v * scale for v in state.dash[0]], state.dash[1] * scale)
                width = state.line_width * scale
                out.paths.append(PathItem(
                    subpaths=[sp for sp in path if sp.segments or sp.closed],
                    stroke=stroke, fill=fill, width=width, line_width=state.line_width,
                    color=state.stroke, fill_color=state.fill if fill else None,
                    dash=dash, ctm=state.ctm, index=self.counter, group=tuple(groups)))
                if not out.paths[-1].subpaths:
                    out.paths.pop()
                else:
                    self.counter += 1
            path, current = [], None

        def show(strings):
            nonlocal text
            font, fname = state.font if state.font else (None, None)
            tm = text["tm"]
            fs, hs = state.font_size, state.hscale
            for s in strings:
                if isinstance(s, (int, float)):
                    tx = -s / 1000.0 * fs * hs
                    tm = mul((1, 0, 0, 1, tx, 0), tm)
                    continue
                trm = mul((fs * hs, 0, 0, fs, 0, state.rise), mul(tm, state.ctm))
                origin = apply(trm, 0, 0)
                codes = font.codes(s) if font else list(s)
                adv = 0.0
                for c in codes:
                    w = font.width(c) if font else 0.5
                    adv += (w * fs + state.char_spacing
                            + (state.word_spacing if c == 32 and not (font and font.two_byte) else 0)) * hs
                tm_end = mul((1, 0, 0, 1, adv, 0), tm)
                end = apply(mul((fs * hs, 0, 0, fs, 0, state.rise), mul(tm_end, state.ctm)), 0, 0)
                if text["item"] is None:
                    vx, vy = apply(trm, 1, 0)
                    dx, dy = vx - origin[0], vy - origin[1]
                    n = math.hypot(dx, dy) or 1.0
                    up = apply(trm, 0, 1)
                    size = math.hypot(up[0] - origin[0], up[1] - origin[1])
                    text["item"] = TextItem(
                        origin=origin, end=end, size=size, direction=(dx / n, dy / n),
                        font=fname, base_font=font.base_font if font else None,
                        ascent=font.ascent if font else None,
                        raw=b"", text="" if font and font.to_unicode else None,
                        color=state.fill, ctm=state.ctm, index=self.counter,
                        group=tuple(groups))
                    self.counter += 1
                item = text["item"]
                item.raw += s
                item.end = end
                if item.text is not None:
                    item.text += font.decode(s) or ""
                tm = tm_end
            text["tm"] = tm

        def close_text():
            if text and text["item"] is not None:
                out.texts.append(text["item"])
                text["item"] = None

        while True:
            try:
                tok = lx.token()
            except PdfError:
                break
            if tok is None:
                break
            if not isinstance(tok, Operator):
                if tok in (b"[", b"<<"):
                    tok = lx.parse(tok)
                args.append(tok)
                continue
            op = str(tok)
            a = args
            args = []
            try:
                if op == "q":
                    if depth == 0 and not stack and out.base_ctm is None:
                        out.base_ctm = state.ctm
                    stack.append(state.copy())
                    self.group_counter += 1
                    groups.append(self.group_counter)
                elif op == "Q":
                    if stack:
                        state = stack.pop()
                        groups.pop()
                elif op == "cm" and len(a) >= 6:
                    state.ctm = mul(tuple(float(v) for v in a[-6:]), state.ctm)
                elif op == "w" and a:
                    state.line_width = float(a[-1])
                elif op == "d" and len(a) >= 2:
                    arr = [float(v) for v in a[-2]] if isinstance(a[-2], list) else []
                    state.dash = (arr, float(a[-1])) if arr else None
                elif op in ("RG", "G", "K", "SC", "SCN"):
                    c = _color(a)
                    if c:
                        state.stroke = c
                elif op in ("rg", "g", "k", "sc", "scn"):
                    c = _color(a)
                    if c:
                        state.fill = c
                elif op == "m" and len(a) >= 2:
                    current = Subpath(apply(state.ctm, a[-2], a[-1]))
                    path.append(current)
                elif op == "l" and len(a) >= 2 and current is not None:
                    p = apply(state.ctm, a[-2], a[-1])
                    current.segments.append(("L", current.current, p))
                elif op in ("c", "v", "y") and current is not None:
                    nums = [float(v) for v in a]
                    p0 = current.current
                    if op == "c" and len(nums) >= 6:
                        c1 = apply(state.ctm, nums[-6], nums[-5])
                        c2 = apply(state.ctm, nums[-4], nums[-3])
                        p3 = apply(state.ctm, nums[-2], nums[-1])
                    elif op == "v" and len(nums) >= 4:
                        c1 = p0
                        c2 = apply(state.ctm, nums[-4], nums[-3])
                        p3 = apply(state.ctm, nums[-2], nums[-1])
                    elif op == "y" and len(nums) >= 4:
                        c1 = apply(state.ctm, nums[-4], nums[-3])
                        p3 = apply(state.ctm, nums[-2], nums[-1])
                        c2 = p3
                    else:
                        continue
                    current.segments.append(("C", p0, c1, c2, p3))
                elif op == "h" and current is not None:
                    if current.current != current.start:
                        current.segments.append(("L", current.current, current.start))
                    current.closed = True
                elif op == "re" and len(a) >= 4:
                    x, y, w, h = (float(v) for v in a[-4:])
                    pts = [apply(state.ctm, *p) for p in
                           ((x, y), (x + w, y), (x + w, y + h), (x, y + h))]
                    sp = Subpath(pts[0])
                    for i in range(4):
                        sp.segments.append(("L", pts[i], pts[(i + 1) % 4]))
                    sp.closed = sp.is_rect = True
                    path.append(sp)
                    current = Subpath(pts[0])
                    path.append(current)
                elif op in ("S", "s", "f", "F", "f*", "B", "B*", "b", "b*", "n"):
                    if op in ("s", "b", "b*") and current is not None:
                        if current.current != current.start:
                            current.segments.append(("L", current.current, current.start))
                        current.closed = True
                    stroke = op in ("S", "s", "B", "B*", "b", "b*")
                    fill = None
                    if op in ("f", "F", "B", "b"):
                        fill = "nonzero"
                    elif op in ("f*", "B*", "b*"):
                        fill = "evenodd"
                    emit_path(stroke, fill)
                    clip_pending = False
                elif op in ("W", "W*"):
                    clip_pending = True
                elif op == "BT":
                    text = {"tm": IDENTITY, "tlm": IDENTITY, "item": None}
                elif op == "ET":
                    close_text()
                    text = None
                elif op == "Tf" and len(a) >= 2:
                    state.font = self._font(resources, a[-2])
                    state.font_size = float(a[-1])
                elif op == "Tc" and a:
                    state.char_spacing = float(a[-1])
                elif op == "Tw" and a:
                    state.word_spacing = float(a[-1])
                elif op == "Tz" and a:
                    state.hscale = float(a[-1]) / 100.0
                elif op == "TL" and a:
                    state.leading = float(a[-1])
                elif op == "Ts" and a:
                    state.rise = float(a[-1])
                elif text is not None and op in ("Td", "TD") and len(a) >= 2:
                    if op == "TD":
                        state.leading = -float(a[-1])
                    text["tlm"] = mul((1, 0, 0, 1, float(a[-2]), float(a[-1])), text["tlm"])
                    text["tm"] = text["tlm"]
                elif text is not None and op == "Tm" and len(a) >= 6:
                    text["tlm"] = text["tm"] = tuple(float(v) for v in a[-6:])
                elif text is not None and op == "T*":
                    text["tlm"] = mul((1, 0, 0, 1, 0, -state.leading), text["tlm"])
                    text["tm"] = text["tlm"]
                elif text is not None and op == "Tj" and a:
                    show([a[-1]])
                elif text is not None and op == "TJ" and a and isinstance(a[-1], list):
                    show(a[-1])
                elif text is not None and op in ("'", '"') and a:
                    if op == '"' and len(a) >= 3:
                        state.word_spacing, state.char_spacing = float(a[-3]), float(a[-2])
                    text["tlm"] = mul((1, 0, 0, 1, 0, -state.leading), text["tlm"])
                    text["tm"] = text["tlm"]
                    show([a[-1]])
                elif op == "Do" and a:
                    self._do(resources, a[-1], state, groups, depth)
                elif op == "BI":
                    self._skip_inline_image(lx)
            except (TypeError, ValueError, IndexError):
                continue   # operands of the wrong kind: skip the operator
        if text:
            close_text()

    def _skip_inline_image(self, lx):
        end = re.compile(rb"\sEI(?=[\s/]|$)")
        m = end.search(lx.data, lx.pos)
        lx.pos = m.end() if m else len(lx.data)

    def _do(self, resources, name, state, groups, depth):
        xobjects = self.doc.resolve(resources.get("XObject")) or {}
        xo = self.doc.resolve(xobjects.get(str(name)))
        if not isinstance(xo, Stream):
            return
        subtype = self.doc.resolve(xo.dict.get("Subtype"))
        if subtype == "Image":
            corners = [apply(state.ctm, *p) for p in ((0, 0), (1, 0), (1, 1), (0, 1))]
            self.out.images.append(ImageItem(
                name=str(name), corners=corners, width=self.doc.resolve(xo.dict.get("Width")),
                height=self.doc.resolve(xo.dict.get("Height")), ctm=state.ctm,
                index=self.counter, group=tuple(groups)))
            self.counter += 1
        elif subtype == "Form" and depth < self.MAX_DEPTH:
            inner = state.copy()
            matrix = self.doc.resolve(xo.dict.get("Matrix"))
            if isinstance(matrix, list) and len(matrix) == 6:
                inner.ctm = mul(tuple(float(self.doc.resolve(v)) for v in matrix), inner.ctm)
            res = self.doc.resolve(xo.dict.get("Resources")) or resources
            self.group_counter += 1
            self._run(xo.data(self.doc), res, inner, groups + [self.group_counter], depth + 1)
