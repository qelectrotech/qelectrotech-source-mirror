# Part import (manufacturer data in EPLAN formats)

**File > Import > Import part…** and `qelectrotech --import-eplan` build
QElectroTech elements from manufacturer data that the user has obtained
himself in EPLAN formats:

- a DXF package from the EPLAN Data Portal (`MAC_<part>.zip` or its
  unpacked folder: `commercialdata.csv` and one DXF per variant);
- a single DXF of a manufacturer, optionally with the part data of an
  `.edz`;
- a part in EPLAN format (`.edz`).

The elements are written to
`<collection>/<manufacturer>/<category>/<type>/`.

## Two kinds of import

**Technical data (default).** Only the technical data is taken over:
manufacturer, order and type number, description, the terminals with their
designations and connection descriptions, and the PLC channels. The symbol
is a generic one drawn by QElectroTech (a rectangle with the terminals on
its sides, `EplanElementBuilder::genericSymbol()`). Drawings without
terminals (overview, single-line, panel layout) are skipped.

**Manufacturer graphics (option, off by default).** The check box *Also
reproduce the manufacturer's drawing (DXF, macro)* in the dialog, or
`--manufacturer-graphics` on the command line, reproduces the drawing of
the manufacturer as well: the DXF geometry, the schematic and the panel
layout of an EPLAN macro. The dialog shows a warning when it is chosen,
the command line prints one. These drawings are works of their owner.

```
qelectrotech --import-eplan <package.zip | folder | file.dxf | file.edz> <collection_dir>
             [--category C] [--manufacturer M --type T] [--edz part.edz]
             [--manufacturer-graphics] [--force]
```

## Terms of use and responsibility

Manufacturer data, from the EPLAN Data Portal, a manufacturer's website or
any other source, is subject to the terms of use of that source and to the
rights of its owners. Converting it for one's own use does not change
that. Before the import the user confirms in the dialog that

- he is responsible for complying with the terms of use of the source, and
- the imported elements must not be redistributed or published unless
  the source allows it.

Whether a use is allowed depends on the agreement between the user, the
operator of the source and the manufacturer. If in doubt, ask them.

## QElectroTech ships and hosts no manufacturer data

QElectroTech only provides the converter. It ships and hosts no
manufacturer data:

- no imported manufacturer element, no `.edz`, `.ema`, DXF package or other
  manufacturer file, and no sample made from one, in this repository;
- none in the official element collection;
- none on the QElectroTech website.

The tests (`tests/qttest/tst_eplanpartimport.cpp`) generate their own
data: a few lines of ASCII DXF, a made-up `commercialdata.csv` and a small
macro written in the test itself.

## Origin of the code

The code of this import was written for QElectroTech and is licensed like
QElectroTech under the GNU GPL, version 2 or later (see the header of each
file). It uses Qt, the C++ standard library and the libraries QElectroTech
already bundles (miniz, the public-domain LZMA SDK of the `.edz` import).
It contains no code of EPLAN software and uses no EPLAN SDK, API or
library. The readers parse the files as plain text (DXF) and XML (`.ema`,
`.edz` part data).

## Trademarks

EPLAN is a trademark of its owner. The name is used here only to describe
the data formats the import reads ("data in EPLAN formats"). This project
is not affiliated with, endorsed or sponsored by the owner of EPLAN, and
the import is not an EPLAN product or interface. Manufacturer names are
trademarks of their respective owners.
