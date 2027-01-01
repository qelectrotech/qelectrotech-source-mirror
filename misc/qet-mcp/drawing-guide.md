<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Default drawing standard

What a schematic drawn through this server should look like when nobody has
said otherwise: IEC 60617 symbols, IEC 61082-1 layout with vertical current
paths, an ISO 7200 title block.

The user's own words come first, then `house_style` (from `qet_about`), then
the project's existing sheets. This guide fills in what they leave open. It
is drawing practice, not a wiring rule book: the standard in force where the
installation stands decides, above all for wire colours.

## Checklist

1. Read `house_style` and `standard_symbols` in `qet_about`.
2. Plan before placing: list the devices (tag, function, symbol), the
   potentials, and what is in the panel and what is in the field. Give every
   current path a column and every kind of device a row.
3. Set the sheet size and title block first; they fix the drawing area.
4. Place symbols of one family, on the grid, lined up by their terminals.
5. Tag every device and say what it does.
6. Draw each supply rail once, then the current paths, then the rest.
7. Give every wire a number or a colour; none is left showing `_`.
8. Field wiring goes through numbered terminals and named cables.
9. Add location frames and a notes page, and fill in the title block.
10. Run `qet_layout_check`, fix, and look at an exported picture.

## Numbers

Coordinates are pixels, from the top left; x grows right and y down.

| What | Value |
|---|---|
| Grid, for every symbol position | 10 px |
| Clear margin inside the drawing area | 10 px |
| Column pitch, between current paths | 60 px |
| Row pitch, between symbols of one path | 120 px |
| Terminal span of a two-terminal symbol | 60 px |
| Largest terminal span ratio on one sheet | 1.5 |
| Farthest a text sits from its symbol | 40 px |
| Closest two parallel wires run | more than 8 px |
| Clear space between a frame and a wire with text | 30 px |
| Most wires in one `route_conductors` | 12 |
| Target `qet_layout_check` score | 95 |

## Sheet

- A4 landscape for a small circuit, A3 landscape for a panel: `set_folio_border`
  with `preset` `a4-landscape` or `a3-landscape`, after choosing the title
  block, since the preset leaves room for it.
- The drawing area starts at (25, 25). Its size is columns x column width by
  rows x row height, which the preset's note reports. It depends on the
  title block; landscape sheets of a new project end at:

| Title block | A4 | A3 |
|---|---|---|
| default | (1125, 745) | (1591, 1075) |
| `ISO7200_A4_V1` | (1125, 736) | (1591, 1065) |

- Keep the margin free on all four sides. Nothing goes over the row and column
  headers or into the title block.
- Current paths are vertical columns, read left to right in the order things
  happen; inside a path, current flows from top to bottom. Where the texts
  beside a symbol need more room, use two pitches (120 px), not an odd one.
- Devices of one kind share a row: protection at the top, then contacts, then
  coils, lamps and motors at the bottom.
- Split a full sheet by function (power, control, field) rather than squeeze it.

## Rails

- The supply rail (L, L1 to L3 or +24 V) runs across the top, the return (N
  or 0 V) across the bottom. PE is a line of its own.
- One potential, one line. Never draw a rail a second time beside itself.
- A rail is a chain of wires, each from one column's terminal to the next
  column's. After each `add_conductor`, give that wire the rail's own height:
  `set_conductor_path` with corners `x1,rail_y;x2,rail_y`. Every piece then
  lies exactly on one line.
- Name each rail at its left end, with its voltage: `L 230 V AC`, `+24 V DC`.
- Join wires in 3-way T-junctions, never in a 4-way dot.

## Symbols

- Use the user's `standard_symbols` where a role is listed. Otherwise use
  `qet_element_search`, and `qet_element_info` for the terminals.
- One family and one scale per sheet. Prefer the terminal span above. Most
  coils, contacts, lamps and fuses in QElectroTech's own collection span
  40 px instead: then use 40 px for the whole sheet rather than mix the two.
- Terminals must land on the grid. A symbol with a 42 px span cannot do that
  at both ends; look for another one.
- Contacts are drawn at rest: not energised, not operated.
- Link a coil to its contacts with `link_elements`, so both show the
  cross-reference.
- Use `place_element` or `align_terminal` to line terminals up. Do not place
  by eye.

## Tags

- A tag is a hyphen, a class letter from IEC 81346-2 and a number: `-K1`.
  Count per letter, left to right.

| Letter | Devices |
|---|---|
| -Q | contactors, circuit breakers and isolators that switch power |
| -F | fuses, miniature circuit breakers, overload relays, surge protection |
| -K | relays, timers, controllers |
| -M | motors, valve and other actuators |
| -S | push-buttons, selector switches, emergency stops |
| -B | sensors: float, level, limit, pressure, temperature |
| -P | lamps, buzzers, meters |
| -H | lamps and buzzers in older drawings; use -P or -H, not both |
| -T | transformers, power supplies, drives |
| -X | terminals, plugs and sockets |
| -W | cables |

- Keep the tags of an existing project or of the real panel, even where they
  differ from this table.
- Every device says what it does, in plain words, under its tag: `-K1` /
  `Pump run relay`. Set it with `set_info` key `function`, show it with
  `add_element_text` source `info` value `function`, then use
  `place_element_texts` with where `right` to put the block beside the symbol.
- Give the tag with `set_info` key `label`. Contacts linked to a coil take
  their tag from it.
- No text lies on a wire, a symbol or another text.

## Wires

- Every wire shows its number or its colour code, once per potential. A wire
  left at `_` is not finished. For once per potential, set
  `set_conductor_default` `onetextperfolio` `true` on the folio before
  wiring; otherwise every piece of a chained rail repeats it.
- Numbers: `set_conductor` property `num`, or `add_autonum` and
  `use_conductor_autonum` before wiring. Colours: `conductor_color` with the
  code, and `formula` `%wc` to show it. `set_conductor` changes the whole
  potential; with `"scope": "wire"` it changes only the wire named.
- Where a cable prints its core names, hide the texts of just the wires it
  crosses: `displaytext` `false` with `"scope": "wire"`. Without the scope the
  text is hidden on the whole potential, through the terminals, inside the
  panel too. Hide them last: a later `set_conductor` on the whole potential
  gives every wire the look of the wire named, hidden text included.
- On a folio with `onetextperfolio` `true`, `displaytext` `false` does nothing
  to a potential of several wires, with or without the scope: the longest wire
  shows the text whatever its own setting. Set it to `false` there, and hide
  the repeats wire by wire in the same edit. It changes the whole sheet: ask
  first on one you did not draw.
- Use the table of the installation's region if it is known, else IEC 60445.
  Put the one used on the notes page. These are summaries: check the edition
  in force, and never guess a colour on an existing installation.

Codes (IEC 60757): BK black, BN brown, RD red, OG orange, YE yellow, GN
green, BU blue, VT violet, GY grey, WH white, PK pink, TQ turquoise, GNYE
green-yellow.

### IEC 60445 (default)

| Conductor | Colour |
|---|---|
| L1, L2, L3 | BN, BK, GY |
| Single-phase L | BN |
| N | BU |
| PE | GNYE |
| DC + | RD |
| DC - | WH |
| Functional earth | PK |

### Australia and New Zealand (AS/NZS 3000)

| Conductor | Colour |
|---|---|
| L1, L2, L3, fixed wiring | RD, WH, dark BU |
| Single-phase active, fixed wiring | RD |
| Neutral, fixed wiring | BK (or light BU) |
| Earth | GNYE |
| Flexible cord: active, neutral, earth | BN, BU, GNYE |

### Europe, harmonised cable cores (HD 308)

| Cable | Cores |
|---|---|
| 3-core with PE | BN, BU, GNYE |
| 4-core with PE | BN, BK, GY, GNYE |
| 5-core with PE | BN, BK, GY, BU, GNYE |

### North America, industrial machinery (NFPA 79, for reference)

| Conductor | Colour |
|---|---|
| Ungrounded power | BK |
| Ungrounded AC control | RD |
| Ungrounded DC control | BU |
| Grounded AC | WH or GY |
| Grounded DC | WH with BU stripe |
| Equipment ground | GN or GNYE |
| Live with the disconnect off | OG (YE in older editions) |

## Field wiring

- Everything that leaves the panel passes a terminal. Label the terminals
  `-X1:1`, `-X1:2`, and so on, in one row, in number order. Make the strip
  with `add_terminal_strip` and fill it with `add_to_strip`.
- Each cable has a tag, a type and its core colours: `-W1`, `3G1.5`, BN BU
  GNYE. `add_cable` draws a line across the wires, and every wire it crosses
  takes the next core. The line must cross every core of that cable.
- Draw field devices below their terminals, in the same columns, so the
  cables run straight.
- Put a location frame round what is mounted together: `add_location_frame`
  with its `designation` (`+CB` for the control box) and, if useful, a
  `description`. It draws the dash-dot box and writes both inside the top right
  corner, clear of the lines, but does not look for symbols there: leave that
  corner free. Keep the frame's lines off wire texts and
  symbols; only wires that really leave the location cross it.

## Notes page

One folio, the first or the last, with:

- how the system works, in a few numbered sentences: what starts it, what
  stops it, what each alarm means
- supply: voltage, frequency, earthing system, upstream protection
- wire colours or the numbering used, and the abbreviations
- field cables: tag, type, cores, from, to
- devices: tag, function, type, rating
- anything assumed or not verified on site, said plainly

Use ruled tables with a header row, not loose lines of text. `add_table` makes
one from the project database, `add_text_table` one from the `rows` you give
it. Write headings with `add_text`, `bold` `true` and a larger `size`. Never
invent a rating or a part number: write `to be confirmed`.

## Title block

- Unless the user has one, use the ISO 7200 block: `set_folio` property
  `template` value `ISO7200_A4_V1`. If this QElectroTech cannot find it, keep
  the default block and say so.
- `ISO7200_A4_V1` prints QElectroTech's own logo, `qet@lists.tuxfamily.org`
  and `Qelectrotech.org` on every sheet. Tell the user, and how to put
  their own there: right-click the template under the project in the project
  panel, "Edit this template". If they give you a finished template
  (`.titleblock`, XML), `set_title_block_template` puts it in the project; then
  set `template` to its name on every sheet. Do not send the ISO block back
  through it: with its logos it is over 400 KB. If they do not want them at
  all, use `template` value `default`: it has no logo, but no owner,
  drawing number, status or approval either.
- It should state: title, owner, drawing number, drawn / checked / approved,
  revision, status, date, and sheet n of m. Repeat it on every sheet.
- `set_folio` sets title, author, file name, plant, location, revision index
  and folio as `property`, and the block's other fields as `custom`, on each
  sheet: `{"owner": "...", "code": "...", "type": "...", "status": "...",
  "approval": "..."}`. `code` is the drawing number. It also has cells for
  `name` (of the drawing), `department`, `ref` and `country`. Only fill in what
  the user told you. To set the first five once for all sheets, the user has
  Project properties > General > Document (ISO 7200), as "Legal owner",
  "Document number", "Document type", "Document status" and "Approved by"; a
  value on a sheet wins over it. Tell the user which cells are still empty.
- If an older QElectroTech refuses `custom`, tell the user what to fill in:
  Sheet properties > Custom, or Project properties as above.
- `set_folio` cannot set the date. Ask the user to fill it in under Sheet
  properties, on every sheet.
- `ISO7200_A4_V1` has no field for checked: put it on the notes page. Its
  revision cell shows a custom property `rev`, not the revision index: set it
  on every sheet with `custom` `{"rev": "0"}` for a first issue. On an existing
  drawing keep the revision that is there. The fields of a template of the
  user's own are filled the same way.
- Never put a name under checked or approved that the user did not give.
- Keep a revision history: revision, date, what changed, by whom. If the
  block has no room for it, put it on the notes page. A first issue is
  a draft or preliminary until the user says otherwise.

## Finish

1. Run `qet_layout_check`. Apply its `fixes` in one `qet_edit`, check again,
   and keep the result only if the score did not fall.
2. Go on until the score is at least 95 and no warning is left. If one must
   stay, tell the user which and why.
3. Run `qet_check` for double tags, unnumbered wires and empty folios.
   `empty_folios` lists every folio without a symbol, so also the notes page
   and a page with only a table: that is expected, do not delete them.
4. Export with `qet_export` (`png` or `pdf`) and look at it. The score does
   not see everything: check the margins, texts on texts, and frame lines
   through wire texts.
5. Tell the user what you assumed.
