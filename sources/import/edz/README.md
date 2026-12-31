# EPLAN `.edz` part import

Imports a part from the **EPLAN Data Portal** (`.edz`) into a QElectroTech
element collection. The EPLAN Data Portal is the de-facto parts catalogue for
electrical CAD (ifm, Phoenix Contact, Siemens, Rittal, Weidmüller, Schneider…),
and components ship as `.edz`; this lets a QET user drop one straight into a
project.

## Using it

Right-click a writable collection folder in the elements panel →
**Import an EPLAN part (.edz)…** → choose one or more files. The
**Import EPLAN parts** dialog (`EdzImportDialog`) then:

- lists the parts of each package (a PLC with its expansion cards, a drive
  with its options…) with what each one carries; untick the parts you do
  not want; manufacturer and type of a file can be edited (double click),
  they name the folders;
- adds more files, or every `.edz` of a folder and its subfolders;
- lets you choose the elements to make: multi-line schematic, overview,
  single-line, panel layout, and a device split over several symbols also
  as one element;
- has two boxes of their own, both off whenever the dialog opens, each
  with its warning: *Reproduce the manufacturer's drawings (macros)* and
  *Product picture (reduced to 1024 px)*;
- enables **Import** only once *I have read this and take the
  responsibility.* is ticked, under the same terms text as *Part import*;
- **Preview** builds the elements into a temporary folder and shows them;
- **Import** writes them, by default into
  `<manufacturer>/<category>/<type>` below the folder, and shows a report
  that can be saved as a text file. The report says that the elements are
  for the user's own projects, not for the QElectroTech collection.

The menu entry *File > Import > Import part* and the command line
(`--import-eplan <file.edz> <dir> --manufacturer M --type T`) use the same
importer, `EplanPartImporter::importEdz()`. On the command line:
`--manufacturer-graphics`, `--overview`, `--single-line`,
`--no-panel-layout`, `--product-picture`, `--merge-split`, `--part KEY`
(repeatable). `--manufacturer-graphics` and `--product-picture` each print
a warning about the terms of use of the source.

## What is imported

A `.edz` is a 7-Zip archive (one LZMA block per file). Its `manifest.xml`
lists the parts of the package, each with its files below
`items/<partxml|macro|picture|document>/`:

| Item | File | Use |
|------|------|-----|
| `partxml/part` | `<key>.part.xml` | identity, terminals, element information |
| `partxml/connectionpoints` | `<key>.connectionpoints.xml` | wire cross-section, torque, screwdriver (notes) |
| `partxml/manufacturer` | `<short>.manufacturer.xml` | long manufacturer name |
| `macro/groupsymbolmacro` | `<type>.ema` | schematic, overview, single-line |
| `macro/graphicmacro` | `<type>_3D.ema` | 3D; may hold the 2D panel layout |
| `picture` | `.png`/`.jpg` | product picture |
| `document` | `.pdf` | named in the report, never copied |

`EdzPackage` reads the manifest without unpacking anything else (a package
without manifest is described from its file names); `EdzArchive` then
unpacks only the files the chosen options need, refusing paths out of the
archive and more than 1 GB unpacked. A 3D macro (up to 150 MB) is unpacked
for the panel layout and for the schematics, since it may carry the
schematic of an accessory (the base unit of an ET 200SP module); the PDFs
never. A zipped `.edz` is mapped, not read into memory. Reading many files
and importing show a progress dialog with *Cancel*.

Per part:

- **Generic element** from the part data (`EdzElementBuilder`): one terminal
  per connection, element information (manufacturer, order number,
  designation, description, width/height/depth, product line, connection
  data and the data sheet URL in the notes).
- **One element per variant** of each representation type asked for
  (`EplanMacroReader::read(path, index, func_type)`: 1 multi-line,
  2 single-line, 4 overview, 6 panel layout), named
  `<type> Schematic`, `<type> Schematic B (…)`, `<type> Overview`…
  An overview is not wired: its connection points become texts. The 3D
  macros are read first, so a 2D macro of the same name gives the
  schematic that stays; a macro of an accessory, whose name is not the
  part's type or order number, is named after its file instead.
  The *Type* of a file in the dialog names the first part ticked.
- **Split devices**: variants of a macro that share no terminal (a module
  drawn as terminal block A1–A9 and B1–B9) are named with their terminal
  range and "Part n of m"; optionally also merged side by side into one
  element `<type> Schematic (all parts)`.
- **Pictures in macros** (`O91`, a logo or a photo, whose file the macro
  carries as `ExternalFile` in hex or base64) become `<image>` parts.
- **Product picture** as an element of its own, reduced to 1024 px
  (`ElementImage::shrunk()`).
- The report names connection points that no schematic shows.

The geometry of the manufacturer's macros (their lines, texts and the
pictures they carry) is taken over only when *Reproduce the
manufacturer's drawings* is ticked (`--manufacturer-graphics`); otherwise
an element per macro variant keeps only its terminals and their names, on
a generic symbol, and the overview and the panel layout are not made. The
product picture is a choice of its own (`--product-picture`). Both are off
whenever the dialog opens, on the command line and in *Part import*,
unless asked for.

The elements made from an `.edz` are for the user's own projects. They are
not to be added to the QElectroTech collection or redistributed: the
drawings and pictures in them may be protected works of the manufacturer.

## Structure

| File | Role |
|------|------|
| `edzpackage.*` | Table of contents of a package: parts and their files |
| `edzarchive.*` | Unpack the `.edz`, all or only chosen files, into a temp dir |
| `edzsevenzip.*` | List / extract 7-Zip via the bundled LZMA SDK (no external 7-Zip) |
| `edzpart.*` | Parse `part.xml`, connection points and manufacturer |
| `edzelementbuilder.*` | Build the generic `.elmt` from the part data |
| `edzimportdialog.*` | The import dialog (parts, options, preview, report) |
| `edzimporter.*` | The former one-element import, kept for its API |
| `lzma/` | Vendored public-domain LZMA SDK (decode-only subset) |

The macros are read and drawn by `../eplandxf/eplanmacroreader.*` and
`../eplandxf/eplanelementbuilder.*`; `../eplandxf/eplanpartimporter.*`
puts it all together. Tests: `tests/qttest/tst_edzimport.cpp` (made-up
data only).

## Terms of Use / Legal notice

The `.edz` files themselves are downloaded from the **EPLAN Data Portal**
(data.eplan.com), which is operated by EPLAN Software & Service GmbH & Co. KG.
The Data Portal Terms of Use (§ 5.4 at time of writing) restrict use of
downloaded data to EPLAN products.

**QElectroTech does not endorse or encourage violation of those terms.**
Whether use of an `.edz` outside EPLAN products is permitted under your
specific licence depends on the agreement you have with EPLAN and the
individual manufacturer. You are solely responsible for ensuring that your use
of `.edz` data complies with the applicable Terms of Use and any applicable
law. If in doubt, contact EPLAN or the part manufacturer directly.

By default QET's `.edz` reader uses only the portable, factual part data
(pin designations, order numbers, manufacturer names). The manufacturer's
drawings and the product picture are reproduced only when the user asks
for them, each on its own, and nothing is imported before the user accepts
the responsibility for the terms of use of the source.

## Bundled LZMA SDK

`lzma/` contains the decode-only subset of Igor Pavlov's **LZMA SDK** (public
domain — see `lzma/LZMA-SDK-LICENSE.txt`), so a `.edz` can be unpacked without an
external 7-Zip install. A zipped `.edz` (some
manufacturers, such as Lenze, ship them so) is read with the bundled miniz.

## Manufacturer macro packages (`sources/import/macropackage/`)

Some manufacturers are not in the EPLAN Data Portal and offer all their macros as one download instead.
Beckhoff: any product page on beckhoff.com > Documentation and downloads > Macros > "EPLAN macros from 2.7"
(ZIP, 66 MB, myBeckhoff login). The package is not part of this repository. What was found in it (package of
30 Oct 2026, checked with throw-away scripts; counts in brackets):

- **Layout**: `Beckhoff/<area>/<product family>/<name>.ema`, e.g.
  `Beckhoff/IO/EtherCAT Coupler BECKHOFF EKxxxx/EK9300.ema` (1923 macros in the areas Embedded PC, IO, IPC,
  Motion, MX-System, Vision).
- **Macros** are the window macros an `.edz` carries too: XML with the root `EplanPxfRoot`
  (`Type="WindowMacro"`, all 1923), one `MacroVariant` per representation type and variant. `MacroFuncType`
  is 1 = multi-line (8466 variants; the descriptions say "allpolige Darstellung"), 2 = single-line (4249,
  "einpolige Darstellung"), 4 = overview (3263, "Übersichtsmakro"), 8 (2); there is **no** panel layout
  (6) in this package. A PLC card has one multi-line variant per channel, often one more with all channels,
  and the overview (EL3064: A–D = channels 1–4, E = all, overview).
- **Objects of a variant**: functions `O17` (black box with frame `S89x5`; connection point with designation
  `A185`, description `A186`, function definition `A1381/A1382/A1383`, channel `P20407`), free lines `O31`,
  arcs `O32`, texts `O30`, polylines `O34`, rectangles `O89`, and graphics `O5` (sub-objects `S31x5` line,
  `S32x5` arc, `S34x5` polyline, `S89x5` rectangle, `S30x5` text, `S144x5` a further graphic) placed by
  `O144` (`R9` = the graphic). A placement is `S40x1201` (`A762` position) with `S39x761` (`A751..A754`, the
  2x2 matrix column by column; scale and quarter turns occur). In a polyline an empty point lifts the pen.
- **Article data** is EPLAN parts management XML, the format of the `part.xml` of an `.edz`: root
  `partsmanagement type="EPLAN.PartsManagement"`, one `<part>` per article with `P_ARTICLE_PARTNR`
  ("BEC.EK9300"), `P_ARTICLE_ORDERNR`, `P_ARTICLE_TYPENR`, `P_ARTICLE_DESCR1` ("de_DE@…;en_US@…;"),
  `P_ARTICLE_MANUFACTURER` ("BEC"), `P_ARTICLE_PRODUCTGROUP` (a number), width/height/depth, and
  `<functiontemplate>` rows (connection designation and description, `functiondefcategory/-group/-id`,
  channel `idx1`). `Beckhoff/Article_DB.xml` holds 2495 parts; beside most macros lies
  `<macro>_Article_Data.xml` with the parts that use this macro (1 to 433), in MX-System `<type>.xml`;
  168 parts are only in those. A part names its macro in
  `P_ARTICLE_GROUPSYMBOLMACRO="$(MD_MACROS)\Beckhoff\IO\…\EK9300.ema"` (2491 of 2495; all exist);
  several articles share a macro (1724 macros for 2495 parts), 199 macros are named by no article of the
  big file.

`MacroPackage` reads this as an index (2694 entries: every part once, and the macros no part names by their
file name) and keeps it in the cache folder until the ZIP changes. `EplanPartImporter::importMacroPackage()`
then builds, per article asked for, the generic element from the part data (`EdzElementBuilder`) and one
element per macro variant (`EplanMacroReader::readVariant()` + `EplanElementBuilder`), and gives a PLC card
its channel table from the function templates (300.1.x / 300.99.x: 2 DI, 3 DQ, 4 AI, 5 AQ). The collection
folder is manufacturer / product family / type; the Beckhoff folders have short names in
`macropackage.cpp` (`FAMILIES`), any other package keeps its folder names.
