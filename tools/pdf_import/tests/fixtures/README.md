# Fixtures of the PDF import tests

PDFs exported from the example projects in `examples/` with

```
qelectrotech --export-pdf examples/<name>.qet <name>.pdf
```

by QElectroTech 0.200.1-dev (r12932, Qt 6.12.1). They are the project's
own examples, under the same licence as the examples themselves.

| File | Why |
|---|---|
| `schema_indus.pdf` | one standard folio (17 × 60 px columns, 8 × 80 px rows), the example the discussion of the import measured |
| `Easysolar-16Sbattery.pdf` | unusual cell sizes (10 × 112 px columns, 5 × 158 px rows) |
| `ArduinoLCD.pdf` | three folios of two different sizes in one file |

`expected.json` holds, per page:
- from the `.qet`: `cols`, `colsize`, `rows`, `rowsize`, and positions of
  elements (`x`, `y`) whose drawing carries their own transform;
- from `qelectrotech --info`: `folio_px`, the folio size in pixels;
- read once from the PDF, as regression values: the number of strokes,
  fills, texts, images and links, and the first texts.
- from the `.qet`, under `symbols`: every element that has a drawing,
  with its definition, position, rotation and mirror, as the symbol
  tests must find it.
- under `nets`: the terminals joined by conductors, each net as the list
  of their positions in the scene. Written once by a script outside the
  repository: QElectroTech 0.200.1-dev saved each `.qet` again
  (`--resave`, so the conductors are those QElectroTech reads), then the
  terminals of every conductor were placed with their element's
  position and orientation and joined.

`elements/<example>/` holds the definitions those three projects embed,
copied out of their `.qet` unchanged, so that the symbol tests build a
small index of their own instead of indexing the whole collection. Like
the PDFs, they come from the project's own examples and keep the licence
those carry (the elements of the collection: `ELEMENTS.LICENSE`).

All fixtures together take about 0.5 MB.
