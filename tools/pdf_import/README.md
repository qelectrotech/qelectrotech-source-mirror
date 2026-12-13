# PDF import (vector PDF printed by QElectroTech → .qet)

Turns a vector PDF that QElectroTech exported or printed back into an
editable project (discussion #2124): every page becomes a folio of the
size its frame shows, the elements are placed where they were, turned
and mirrored as they were, and the wires become conductors between the
terminals they end on. Directly:

```
python pdf_to_qet.py <file.pdf> [<target.qet>] [--elements <folder>]... [--index-cache <file.json>]
```

Without a target the project goes to `<folder of the PDF>/QET/<name>.qet`.
Next to it the import writes `<name>_open_questions.txt`: what the PDF
does not say unambiguously, one line per point, with the folio, the
position, what was found and what was assumed. Nothing is dropped
silently: a drawing that no element of the collection makes becomes an
element of the project only, and a line that ends on no terminal a free
line, and both are listed there. A text of the PDF quoted there is put
on one line and cut after 80 characters, with its length. `--elements` adds a folder of elements
(a user or company collection) to look in besides the common one; the
elements found there are embedded in the project. "PROGRESS <percent>
<step>" lines can feed a progress bar; the last line is
"done: <project>". There is no menu entry yet.

Only PDFs whose Creator is QElectroTech are read (`QElectroTech` from
`--export-pdf`, `QElectroTech <version>` from File > Print); any other
PDF is refused with a message and exit code 3.

A PDF exported with the project attached (`--export-pdf --embed-project`,
or "Include the project file" in Export to PDF, #2131) is not read: the
attached `.qet` is written to the target byte for byte, and the output
says so. An attachment whose size or MD5 checksum is not the one it
states, or that is not XML with a `<project>` root, is passed over with
a line in the output, for the next attachment or else the drawing.

Exit codes: 0 done; 1 the PDF cannot be read, or the collection is
missing or holds no element definition; 2 wrong arguments; 3 a PDF
QElectroTech did not make. An error is one line on the standard error,
starting with `error:`, never a traceback.

**Third-party data.** QElectroTech does not provide or host any
manufacturer or third-party data. You are responsible for being allowed to
read and convert the files you import and for the terms of use of their
source; elements built from third-party symbols must not be published or
redistributed unless that source allows it.

The texts drawn with an element are read back (see How it reads a page):
its label, the information and text fields its definition has, and the
other texts as texts of the element; so are the numbers of the wires and
the folio's own texts and the title block. Not read yet: cross
references, folio reports and the links between masters and slaves. They follow in a later step; the open
questions name what was left out per folio.

## Limits

- **Joins with a margin.** A wire end is joined to a terminal within
  0.05 px. Older definitions put their terminals 1 px further out than
  the definition of the collection drawn alike: such an end is joined
  within 1.5 px. An element of the project only gets a terminal where a
  wire touches its drawing or stops up to 6 px short of it (older SFC
  elements have their terminals 5 px off the drawing). Every join made
  with a margin is listed in the open questions. The values are named
  constants at the top of `wires.py`.
- **Off the grid.** An element is put on the 10 px grid only when it lies
  within 0.05 px of it. Elements that Qt wrote in page coordinates may lie
  off the grid; they stay where the PDF has them, since moved they would
  leave the ends of their wires, and they are listed.
- **Elements at one place.** The same drawing several times becomes that
  many elements. Different elements placed at one point share one
  transform and cannot be told apart reliably: they become one element
  of the project only, and a question.
- **Title block on the right.** The folio gets it at the bottom: the
  scripting API cannot set its position. Listed.
- **Single-line conductors.** Their marks (phases, neutral, ground) are
  recognised and listed, but not set: the scripting API has no such
  property.
- **Elements drawn only with texts.** Wires that end on them find no
  terminal; they stay free lines, listed. Their texts are read with the
  element drawn before them in the PDF, which shows no border between
  the two.
- **Which text is the label.** The PDF shows strings, not which field
  drew them. A text standing where the label field of the definition
  starts is the label; otherwise the largest text that looks like a
  label (a word with a letter, not a value such as `63A`, not the name
  of a terminal). On the 27 examples that second rule finds 638 labels
  of the originals and sets 375 that differ or that the original did
  not have; every label it sets is listed, and so is every element
  whose texts gave no label. A slave (a contact) gets no label:
  QElectroTech shows there the label of the master it is linked to,
  and nothing until it is linked, so its text stays a text of the
  element. A field whose text was moved is found again only for the
  label and for user fields that keep their own text.
- **Texts that match no field** become texts of their element where
  the PDF has them, not the information they may stand for (a rating
  such as `0,5A` written as a user text); listed per folio. The texts
  of an element that cannot be placed become texts of the folio, in
  the folio's text size (the scripting API sets no size there);
  listed.
- **Conductor definition marks** in their standard drawing (a stroke and
  the wire's colour and section) are left out and counted; a mark drawn
  with a customised style is not told apart from an element.
- **Terminal elements drawn alike.** The PDF shows the drawing of an
  element, not its type. Where an older definition of a project is drawn
  like a definition of the collection of type terminal (`borne_continuite`,
  `borne_finale`, `terre`), the import takes the collection's, which joins
  its two terminals into one net; the older one, typed simple, did not.
  `--export-nets` then counts fewer nets in the import than in the original
  (`schema_indus`: 49 and 28). Every element placed with a definition of
  type terminal or junction is listed in the open questions, grouped per
  definition and folio, so that such nets can be checked.
- **A PDF from anyone.** The reader checks every count, length and
  nesting the file states before it uses it: a stream inflates to 64 MB
  at most, all the streams of one PDF to 256 MB, never more in memory
  (the 27 examples need 2.5 MB and 4.2 MB), an xref section may not be
  longer than the file (a longer one is ignored and the file is read by
  a scan for its objects, under the same limits), and a damaged
  stream, character map or page size ends in a message. The limits are named
  constants at the top of `pdf_reader.py`.

Requirements:
- Python 3.10 or newer, no packages: the PDF is read with the standard
  library (zlib for Qt's streams).
- A QElectroTech built with scripting (the Qt Qml module, see
  `QET_HAS_SCRIPTING` in CMakeLists.txt): the import has QElectroTech
  make the project through its scripting API, driven by the MCP server
  `misc/qet-mcp/qet_mcp.py`, with `tools/qet_sheet/`. From a shell, set
  `QET_BINARY` and `QET_COMMON_ELEMENTS_DIR`.
- The index of the collections: built on the first run (about a minute
  and a half for the common collection, about 9000 definitions), then
  loaded in about a second; built again when a definition is added,
  removed or changed. It goes to the user's cache folder
  (`%LOCALAPPDATA%\QElectroTech\cache\pdf_import` on Windows,
  `~/Library/Caches/QElectroTech/pdf_import` on macOS,
  `$XDG_CACHE_HOME/qelectrotech/pdf_import` or `~/.cache/...`
  elsewhere), or to the file `--index-cache` names; never into a
  collection.

## How it reads a page

- **Frame**: the border, the column and row headers and the title block
  give the folio's size and the map from the page to QElectroTech's
  scene; hidden headers are assumed at QElectroTech's 60 and 80 px.
- **Elements**: QElectroTech draws an element below a transform of its
  own, in the element's coordinates. That drawing is compared with the
  index exactly, then with a tolerance; the transform gives position,
  rotation and mirror. Several elements at one place share a transform:
  the same drawing k times becomes k elements; different drawings
  together are only asked about. Rectangles that Qt writes in page
  coordinates are matched as rectangles.
- **Definitions drawn alike**: the one whose terminals lie where the
  wires end; then the one whose terminal names the PDF shows by its
  terminals (the names are texts of the element: QElectroTech draws a
  terminal's own name only on request); else the shortest path in the
  collection, and a question. Names by the terminals that no definition
  drawn alike has are asked about.
- **Texts of an element**: QElectroTech draws them after the element,
  below a transform that only moves and turns the element's. Each is
  brought back to where a text field showing it would start (the box of
  a text has a margin of 4 px, and its baseline lies the font's ascent
  below the top). The static texts of the definition are its drawing; a
  text where a text field of the definition starts fills that field (the
  label, an information, a user text); the label is then looked for
  among the others; what is left stays a text of the element, where the
  PDF has it, its size and turn kept.
- **Wires**: a conductor is one stroked polyline of horizontal and
  vertical segments; an end within 0.05 px of a terminal is joined to
  it. Two lines that cross are never joined (a junction dot joins
  conductors only through the terminal they share). A wire that ends on
  the drawing of an element of the project only makes a terminal there.
  Colour, width and dashes are kept.
- **Wire numbers**: QElectroTech draws a conductor's text right after
  the conductor, centred on the middle of the conductor when it runs
  straight, else on the middle of its longest segment, turned 0
  degrees by a horizontal segment and 270 by a vertical one, on either
  side. A text standing so is the number of that conductor. The number
  is set on the whole potential, as QElectroTech's own dialog does
  (through terminal elements and junctions): one potential showing
  different numbers, or a text fitting two conductors, is asked about.
  When every potential of a folio shows its number once, the folio's
  option "one text per potential" is set.
- **Texts of the folio**: a text no element, conductor, title block or
  header drew is placed as a text of the folio, where the PDF has it,
  turned and sized as there (the scripting API places a text in the
  folio's own size; the size is written into the project once
  QElectroTech has saved it). So are the texts of drawings that are no
  element of the collection and have no path, and the numbers the
  import could not give a conductor. Their count is in the header of
  the open questions.
- **Title block**: a template of the collection (`titleblocks/`
  beside the common elements, or `QET_COMMON_TBT_DIR`) is recognised
  when its cells, at the width drawn, are the cells drawn and its
  values give the strings drawn; the folio gets it, and the title,
  author, file name, plant, location, revision and folio number read
  from its cells. A title block drawn by a template of the project, or
  one changed, keeps the default template, with the fields whose label
  ("Author: ...") names one. Dates, the template's own fields, a
  cell read two ways and a cell string longer than 500 characters
  (`MAX_CELL_TEXT`) are not set, and asked about. A cell's strings are
  matched with a template's values in a time linear in their length,
  without backtracking. A template file containing `<!DOCTYPE` or
  `<!ENTITY` (QElectroTech writes neither), larger than 4 MiB or not
  well formed is skipped, and the output names it.
- **Left out**: generated tables (summary, parts list), text frames and
  backgrounds, conductor marks, cross references below elements and the
  texts of folio reports; counted in the open questions.

## Files

| File | Task |
|---|---|
| `pdf_to_qet.py` | the command: reads the PDF, plans the folios (operations of the scripting API), has QElectroTech make the project, writes the open questions |
| `pdf_reader.py` | objects, xref (table, stream, or rebuilt when broken), pages, Info, link annotations, the attached project; the content stream interpreter: strokes, fills, texts, images, each with its CTM |
| `frame.py` | the border, the headers and the title block of a page; the map from the page to the scene |
| `symbol_index.py` | the element collections as QElectroTech draws them into a PDF (Qt's arcs, ellipses, rounded rectangles and line ends), exact keys, samples, terminals; cached as JSON |
| `symbol_match.py` | the elements on a page, and what is left: frame, title block, wires, shapes, texts' frames, references |
| `titleblock.py` | the title block templates of the collection, their cells at a width, the template drawn and the fields its strings give |
| `wires.py` | wires, junctions and free shapes; the terminals of the elements found, the choice between definitions drawn alike; the nets |
| `texts.py` | the texts of an element: its label, information and text fields |
| `pdf_dump.py` | debugging aid: per page a JSON of what was read and an SVG in scene coordinates |
| `tests/` | unit tests, fixtures exported from `examples/` |

## Debugging aids

```
python pdf_dump.py <file.pdf> <folder> [--pages 1,3-5]
python symbol_index.py elements [<other collection>] [--cache <file.json>]
python symbol_match.py <file.pdf> <folder> --elements elements [--elements <other>] [--cache <file.json>] [--pages 1,3-5]
```

`pdf_dump.py` writes per page a JSON and an SVG (border red, header
cells blue, title block green, texts orange). `symbol_match.py` writes
per page `<name>_pNN_symbols.json` and an SVG coloured by how each
element was found: green exact, amber with a tolerance, blue from
rectangles, red element of the project only, grey what is left.

## Tests

```
python -m unittest discover -s tools/pdf_import -p "test_*.py"
```

They need no QElectroTech binary: they read the PDFs in
`tests/fixtures/` and small PDFs the tests write themselves, and check
the plan of operations without running it, and every way the command
ends before QElectroTech is needed (wrong arguments, a PDF refused or
damaged, a collection missing or empty, an attached project). The index
is built from the
definitions the fixture projects embed (`tests/fixtures/elements/`);
all tests run in about five seconds.
