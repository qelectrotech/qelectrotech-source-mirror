# PDF import (vector PDF printed by QElectroTech → .qet) — work in progress

The aim: turn a vector PDF that QElectroTech exported or printed back
into an editable project (discussion #2124). This folder holds the first
parts only: reading the PDF, finding the folio's frame and recognising
the elements drawn on it. Nothing is imported yet and there is no menu
entry.

Only PDFs whose Creator is QElectroTech are read (`QElectroTech` from
`--export-pdf`, `QElectroTech <version>` from File > Print); any other
PDF is refused with a message. The reader uses the Python standard
library only (zlib for Qt's streams); Python 3.10 or newer.

## Files

| File | Task |
|---|---|
| `pdf_reader.py` | objects, xref (table, stream, or rebuilt when broken), pages, Info, link annotations; the content stream interpreter: strokes, fills, texts (located, decoded through ToUnicode), images, each with its CTM |
| `frame.py` | the border, the column and row headers and the title block of a page; the map from the page to QElectroTech's scene coordinates |
| `symbol_index.py` | the element collections as QElectroTech draws them into a PDF: per definition its paths in the element's coordinates (Qt's arcs, ellipses, rounded rectangles and line ends), an exact key, samples for a comparison with a tolerance, terminals, texts, kind; definitions that look the same form one group; cached as JSON |
| `symbol_match.py` | the elements on a page: exact through their own transform, with a tolerance, or from the rectangles Qt writes in page coordinates; the rest kept as elements of the project only, with an open question; every path of the page accounted for |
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

Columns and rows the page does not show (hidden headers) are assumed:
QElectroTech's default 60 and 80 px fitted to the border, and the
assumption is written into the frame's notes.

## Recognising the elements

```
python tools/pdf_import/symbol_index.py elements [<other collection>] [--cache <file.json>]
python tools/pdf_import/symbol_match.py <file.pdf> <folder> --elements elements        [--elements <other collection>] [--cache <file.json>] [--pages 1,3-5]
```

The first builds (or checks) the index; the second writes per page
`<name>_pNN_symbols.json` and an SVG coloured by how each element was
found: green exact, amber with a tolerance, blue from rectangles in page
coordinates, red element of the project only, grey what is left (frame,
title block, wires, shapes, text backgrounds, cross references). The
index of the common collection (about 9000 definitions) takes about a
minute to build and a second to load; it is rebuilt when a definition
is added, removed or changed. The cache goes to the temporary folder
unless `--cache` names a file; it is never written into the collection.

## Tests

```
python -m unittest discover -s tools/pdf_import -p "test_*.py"
```

They need no QElectroTech binary: they read the PDFs in
`tests/fixtures/` and small PDFs the tests write themselves. The symbol
tests build their index from the definitions the fixture projects
embed (`tests/fixtures/elements/`), not from the whole collection; all
tests run in about two seconds.
