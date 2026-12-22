# An XML schema and a checker for symbol files (.elmt)

`elmt.xsd` is an XML Schema (XSD 1.0) for QElectroTech symbol files.
`check_elmt.py` checks files against it and adds the checks XSD 1.0 cannot
express. They are for people who write programs that read or write symbols:
generators, database import and export, library synchronisers.

The format itself is described on the wiki:
[The `.elmt` symbol file format](https://github.com/qelectrotech/qelectrotech-source-mirror/wiki/elements_XML).
`misc/definition_element.dtd` is much older (it has `rayon` for the radius of
a circle and `o` for west) and no symbol of today's collection passes it.

## Use

```
python3 check_elmt.py path/to/symbol.elmt           # one file
python3 check_elmt.py path/to/collection/           # a folder, recursively
python3 check_elmt.py --warnings --json collection/ # everything, one JSON object per finding
```

Exit status 0 when no file has an error, 1 when one has. Needs Python 3 only:
it uses `lxml` when it is installed, else the system `libxml2` (both give the
same results). The schema alone works with any validator:

```
xmllint --noout --schema elmt.xsd symbol.elmt
```

## What it accepts

Everything the symbol editor writes today, and the old forms QElectroTech
still reads: `orientation` and `ic` on `definition`, `<input>`, `size` on
`<text>`, `show` on `<kindInformation>`, `font_family` and `font_size` on
`<dynamic_text>`, `breakAfter` on `<plcIO>`.

It is stricter than QElectroTech in two ways, on purpose, because it says what
a program should write:

- **uuids are required** on `definition` and on every `terminal`. Symbols last
  saved by QElectroTech 0.80 or older may have none and still open; saving
  them in the symbol editor adds them. A program must write them: projects
  refer to terminals by uuid, and a symbol without one cannot be told apart
  from another when it is added to a project.
- **unknown tags and attributes are errors.** QElectroTech skips them, so a
  typing mistake (`colour=` for `color=`) is lost without a word.

## What the checker adds

| Severity | Check |
|---|---|
| error | `kindInformation` values QElectroTech knows for the `link_type`: master `type`; slave `type`, `state`; terminal block `type`, `function`, `form`; whole numbers for `max_slaves` and `number` |
| error | polygon points `x1 y1 … xN yN` numbered from 1 with no gap, at least 2 |
| error | two terminals with the same uuid |
| error | a kindInformation value with spaces around it (QElectroTech then uses the default) |
| error | a `<!DOCTYPE>`: symbol files have none, and entities are never loaded |
| error | `<image>` content that is not a PNG, JPEG or SVG in base64 |
| warning | an information key that looks like a misspelt or old known one (`manufacturer-reference`, `provider`) |
| warning | a setting such as `exclude_from_bom` or `drawing_aid` that is not exactly `true` |
| warning | PLC table data in a symbol that is not a PLC master |
| warning | no English name |
| warning | a `<text>` with neither `font` nor `size` |

## Tests

```
python3 test_check_elmt.py
```

A valid symbol must come out clean, 27 kinds of mistake must each be caught,
and 10 old or less common forms (a PLC master, a terminal block with a form,
a nozzle, custom properties, an embedded picture, children in another order)
must pass.
It runs with both `lxml` and `libxml2` when `lxml` is installed.

## Results

[qelectrotech-elements](https://github.com/qelectrotech/qelectrotech-elements)
at `f8489ab`: all 9 028 symbols pass except seven, fixed in
qelectrotech-elements#105. Without that fix: 5 files with errors, 2 with
warnings for old key names. 527 symbols have no English name.

In this repository, the 30 symbols under
`tools/pdf_import/tests/fixtures/elements` fail for missing uuids: they come
from users' projects, last saved by QElectroTech 0.3 to 0.80.
