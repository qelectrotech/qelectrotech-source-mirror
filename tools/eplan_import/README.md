# EPLAN project import (.zw1, .epdz -> QElectroTech)

Turns an EPLAN export archive (`.epdz`, the archive EPLAN writes for EPLAN eVIEW / eBUILD) into an
editable QElectroTech project: one folio per page, every EPLAN symbol as a part with its terminals,
conductors where EPLAN drew them, interruption points as linked report arrows, coils and their
contacts as linked masters and slaves, and the page frame and the other graphics as folio graphics.

The same dialog also reads EPLAN project archives (`.zw1`, the archive EPLAN writes when it backs up
a project): see [EPLAN project archives (.zw1)](#eplan-project-archives-zw1) below.

In QElectroTech: **File > Import > Import EPLAN project (.zw1, .epdz)…**. Without Python 3, or in a build without
scripting, the dialog still imports an export archive, with each page as a picture (`EpdzImport`); a
project archive needs the import program.

**Third-party data.** QElectroTech does not provide or host any manufacturer or third-party data. You
are responsible for being allowed to read and convert the files you import and for the terms of use of
their source; elements built from third-party symbols must not be published or redistributed unless that
source allows it.

## Layout

- `eplan_zw1/epdz_nach_qet.py` - the import program (reading the archive, translating it).
- `eplan_zw1/eplan_grafik.py` - EPLAN drawing primitives -> QElectroTech element files and folio graphics.
- `eplan_zw1/qet_plan.py` - a project as a list of edit operations, made by a headless QElectroTech.
- `eplan_zw1/qet_backend.py` - finds QElectroTech, `misc/qet-mcp/qet_mcp.py` and 7-Zip.
- `eplan_zw1/tests/` - tests on an export archive the test builds itself.
- `eplan_zw1/zw1_nach_qet.py` and `eplan_zw1/zw1/` - the import program for project archives (.zw1), see
  below.

## Running it

```
python3 eplan_zw1/epdz_nach_qet.py <export.epdz> [target.qet] [--unpacked DIR] [--pdf] [--no-collection]
python3 eplan_zw1/epdz_nach_qet.py --check
```

The program writes no `.qet` by hand: it lets QElectroTech carry out a list of edit operations through
the scripting API (`qet_mcp.tool_project_new` / `tool_edit`), then adds the folio graphics to the saved
file. It prints `PROGRESS <percent> <step>` for each step and `done: <project>` at the end.

Beside the project it writes `<name>_devices.csv`, `<name>_connections.csv`, the folder `<name>_3D` with
the `.e3d` installation spaces and, in `<name>_import_report.txt`, what was translated. Like the project
they are written anew on every import, replacing older ones. The working folder `_epdz_import_<name>` is
removed at the end. Pictures on the pages are taken only from inside the archive. Every report arrow's
own label is left empty: EPLAN's page text beside the arrow already names its target. EPLAN's frame
brings its own column and row numbering, so QElectroTech's column and row headers are switched off on
every folio. Cancel in the
dialog closes the program's input (`--stop-on-eof`), and the program then stops the QElectroTech runs it
started.

Requirements: Python 3.9 or later (standard library only), a QElectroTech built with scripting. Optional:
fontTools and the Tahoma font for exact text widths, PyMuPDF for pictures that are not PNG, 7-Zip when the
program unpacks the archive itself (QElectroTech's dialog unpacks it and passes `--unpacked`).

| Variable | Meaning |
|---|---|
| `QET_BINARY` | the QElectroTech to run (the dialog sets it) |
| `QET_ENABLE_SCRIPTING` | `1`: the headless runs need scripting (the dialog sets it for them) |
| `QET_CUSTOM_ELEMENTS_DIR` | the user collection; the parts made from the EPLAN symbols go to `EPLAN_import/EPDZ` in it, or with `--no-collection` into the work folder only |
| `QET_MCP` | `qet_mcp.py`, when it is neither beside the install nor in the source tree |
| `SEVENZIP` | a 7-Zip program, when the archive is not unpacked already |
| `EPLAN_FONT` | the font of the texts (default Tahoma) |

## Tests

```
python3 tools/eplan_import/eplan_zw1/tests/test_epdz_nach_qet.py
```

The import tests run when `QET_BINARY` names a QElectroTech built with scripting; ctest
(`tst_epdzimportpython`) sets it.

## EPLAN project archives (.zw1)

```
python3 eplan_zw1/zw1_nach_qet.py <project.zw1> [target.qet] [--unpacked DIR] [--pdf] [--collection]
python3 eplan_zw1/zw1_nach_qet.py --check
```

A `.zw1` is a 7-Zip archive with the EPLAN project database: one record file per kind of object
(`Function.eod`, `Page.eod`, `Connection.eod`, `IPoint.eod`, `Article.eod`, ...), the symbol libraries
the project uses, its function definitions, forms and settings. The import makes one folio per page,
each function with the symbol of the EPLAN symbol library in the archive as an element with its
terminals, conductors where EPLAN connected them, interruption points as linked report arrows, coils
linked to their contacts, device and PLC boxes, the page frame and the other page graphics as folio
graphics, and terminal diagrams, cable overview and parts list as table folios.

How the records are laid out and which value type each EPLAN property has is learned from archives
only: `zw1/daten_typen/` holds the types of the property ids (`votes_*.json`, `seed*.json`) and the
types that differ per record class (`klassentypen.json`, made with
`python3 eplan_zw1/zw1/lerne_klassentypen.py <archives or folder>`). Property numbers and their meaning
are those of the EPLAN help and the EPLAN API documentation. Archives whose page or function records
cannot be read are refused with a message; no project is written then.

- The elements made from the EPLAN symbols live only in the project (QElectroTech embeds them). Only
  `--collection` (in the dialog the box *Keep the parts made from the EPLAN symbols in the user
  collection*) also writes them to `EPLAN_import/ZW1` in the user collection.
- The dialog unpacks the archive itself and passes `--unpacked`. Run on its own, the program unpacks it
  with its own 7z reader (`zw1/sieben_z.py`, standard library: LZMA, LZMA2, Deflate, BZip2, BCJ, Delta;
  names, sizes and CRCs checked) and uses 7-Zip (`SEVENZIP` or on `PATH`) only for other packing
  methods.
- All intermediate files lie in a temporary folder that is removed at the end. Beside the project the
  program writes `<name>_import_report.txt`: the readable records, what the project holds and what was
  left out (connections without end point, pictures, failed operations).
- The wire name of a net is EPLAN's connection designation (31011), else its potential name (33000), as
  stored. Only where EPLAN stores neither, a number typed beside the wire is taken; the import report
  lists these names, to be checked.
- Requirements: Python 3.9 or later, standard library only. The text widths come from the Tahoma font
  file of the system, read with the standard library (`zw1/ttf_breiten.py`); without it a mean width is
  used and the report says so. `EPLAN_SCHRIFT` names the font of the texts (default Tahoma).
