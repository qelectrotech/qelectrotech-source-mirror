# PDF import (vector PDF printed by QElectroTech → .qet) — work in progress

The aim: turn a vector PDF that QElectroTech exported or printed back
into an editable project (discussion #2124). This folder holds the first
part only: reading the PDF and finding the folio's frame. Nothing is
imported yet and there is no menu entry.

Only PDFs whose Creator is QElectroTech are read (`QElectroTech` from
`--export-pdf`, `QElectroTech <version>` from File > Print); any other
PDF is refused with a message. The reader uses the Python standard
library only (zlib for Qt's streams); Python 3.10 or newer.

## Files

| File | Task |
|---|---|
| `pdf_reader.py` | objects, xref (table, stream, or rebuilt when broken), pages, Info, link annotations; the content stream interpreter: strokes, fills, texts (located, decoded through ToUnicode), images, each with its CTM |
| `frame.py` | the border, the column and row headers and the title block of a page; the map from the page to QElectroTech's scene coordinates |
| `pdf_dump.py` | debugging aid: per page a JSON of what was read and an SVG of it in scene coordinates |
| `tests/` | unit tests, fixtures exported from `examples/` |

## Debugging aid

```
python tools/pdf_import/pdf_dump.py <file.pdf> <folder> [--pages 1,3-5]
```

writes `<name>_pNN.json` and `<name>_pNN.svg` per page into `<folder>`.
In the SVG the detected border is red, the header cells blue and the
title block green; text positions are orange. Compare it with the PNG of
the same folio from `qelectrotech --export-png <project.qet> <folder>`.

## Tests

```
python -m unittest discover -s tools/pdf_import -p "test_*.py"
```

They need no QElectroTech binary: they read the PDFs in
`tests/fixtures/` and small PDFs the tests write themselves.
