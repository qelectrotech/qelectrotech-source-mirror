/*
	Copyright 2006-2025 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef CLI_EXPORT_H
#define CLI_EXPORT_H

#include <QStringList>

/**
	@brief Headless command-line export.

	Implements the long-requested batch/headless export
	(qelectrotech.org bugtracker #171, GitHub #309): render a project's
	diagrams to files without opening the GUI.

	Detected and handled in main() before the GUI is created.
*/
namespace CLIExport {

	/**
		@brief True if @p args request a CLI export
		(i.e. contain one of the export options).
	*/
	bool isExportRequest(const QStringList &args);

	/**
		@brief Run the CLI export described by @p args.
		@return process exit code (0 on success).

		Usage:
		  qelectrotech --export-pdf     <project.qet> <output.pdf> [--show-terminals] [--embed-project] [--mark-jump-targets] [--bookmarks] [--link-report-arrows] [--folio-group G [--folio-subgroup S]]
		  qelectrotech --export-png     <project.qet> <output_dir> [--show-terminals]
		  qelectrotech --export-svg     <project.qet> <output_dir> [--show-terminals] [--svg-small-pictures]
		  qelectrotech --export-dxf     <project.qet> <output_dir> [--show-terminals] [--dxf-blocks] [--dxf-attributes]
		  qelectrotech --export-cables  <project.qet> <output.csv|.xlsx>
		  qelectrotech --export-wires   <project.qet> <output.csv|.xlsx>
		  qelectrotech --export-labels  <project.qet> <output.csv|.xlsx> devices|terminals|cables|wires [--full-designation]
		  qelectrotech --export-bom     <project.qet> <output.csv|.xlsx> [--no-slaves] [--no-junctions]
		  qelectrotech --export-wiring  <project.qet> <output.csv|.xlsx>
		  qelectrotech --export-nets    <project.qet> <output.json>  (JSON only: no .xlsx)
		  qelectrotech --export-links   <project.qet> <output.csv|.xlsx>
		  qelectrotech --check-device-types <project.qet> <output.csv>
		  qelectrotech --export-device-types <project.qet> <output.csv>
		  qelectrotech --export-device-types-brief <project.qet> <output.csv>
		  qelectrotech --info           <project.qet> [output.json]
		  qelectrotech --check-elements <element.elmt | directory> [--grid]
		  qelectrotech --export-library <directory> <output.csv>
		  qelectrotech --import-eplan   <package.zip | folder | file.dxf | file.edz | file.dwg | file.aasx> <collection_dir> [--category C] [--manufacturer M --type T] [--edz part.edz] [--wspak part.wspak] [--manufacturer-graphics] [--aasx-element] [--aasx-files] [--force]
		  qelectrotech --import-eplan   <collection_dir> --macro-package <zip | folder> (--type T [--type T2 ...] | --all) [--category C] [--manufacturer-graphics]
		  qelectrotech --resave         <project.qet> <output.qet>
		  qelectrotech --recover        <damaged.qetz> <output.qet>
		  qelectrotech --set-titleblock <project.qet> <output.qet> key=value...
		  qelectrotech --query          <SQL> <project>... [--json]

		PDF: one multi-page document (one diagram per page).
		CSV lists: an output ending in .xlsx is written as an Excel workbook
		with the same rows, so Excel keeps labels like -K1 as text (#1990).
		PNG/SVG/DXF: one file per diagram, named <output_dir>/<NN>_<title>.<ext>.
		DXF: the same file the export dialog writes with its default options
		      (the export settings of the preferences).
		--show-terminals: also paint terminal markers (red stroke + blue
		      docking dot) and terminal names, as the interactive editor
		      does; off by default, matching the GUI export dialog's
		      default. For DXF, draws the terminal markers. Has no effect on
		      the list export modes.
		--embed-project: put the project into the PDF as an attachment, a
		      .qet file, so that it can be read back from the PDF exactly.
		      Anyone who gets the PDF gets the project too.
		--mark-jump-targets: after a jump along a cross-reference link, a
		      red frame blinks around the target for 5 s, as EPLAN does.
		      The PDF then holds form fields and JavaScript.
		--bookmarks: one PDF bookmark per folio, "<folio> <title>", and
		      the PDF opens with the bookmarks shown.
		--link-report-arrows: the arrow of a linked folio report is a link
		      to the report at the other end too, not only its label.
		--dxf-blocks: write each symbol as a DXF block, placed with one
		      INSERT per use, so a CAD program selects it as one object.
		--dxf-attributes: as --dxf-blocks, and a symbol's texts (its label,
		      function...) are attributes of its INSERT. LibreCAD does not
		      show attributes.
		--folio-group G: export only the folios of folio group G (PDF,
		      PNG, SVG, DXF); with --folio-subgroup S, only those of its
		      sub-group S. A folio's group is the one its title block shows:
		      its own, else its plant; its sub-group its own, else its
		      location. A name with " / " is several levels: G picks
		      the folios of its levels below too ("PlantA" picks those
		      of "PlantA / LocationX"). A group with no folio is an
		      error that lists the groups there are. File names keep the
		      folio's number in the project.
		--svg-small-pictures: in an SVG, each picture at most four times the
		      size it is drawn at instead of its full resolution: a much
		      smaller file, still sharp when printed.
		cables: wiring list (one row per conductor) as CSV.
		wires: list of distinct wire numbers as CSV.
		labels: one label per line, no header, for label printer software
		      (the same lists as Project > Export lists > Export labels for printing).
		      devices: one tag per device (terminals left
		      out), in folio order; terminals: the
		      terminal markers strip by strip in strip order, then the
		      terminals on no strip by label; cables: one number per
		      cable, in folio order; wires: as `wires`.
		--full-designation: labels write =plant+location-tag instead of
		      the tag as drawn (not for wires).
		bom: bill of materials (one row per element) as CSV.
		--no-slaves: leave the contact blocks (slave elements) out of the
		      bill of materials.
		--no-junctions: leave the junctions out of the bill of materials:
		      terminal-type elements with no label, designation,
		      manufacturer or manufacturer reference.
		wiring: from-to wiring list (one row per conductor) as CSV, read from
		        the project database. Same logical list as `cables`, which
		        reads the document XML instead; the two are meant to agree,
		        so diffing them checks that the database still describes the
		        project.
		nets: electrical nets (connected-terminal groups) as JSON.
		links: element cross-references (coil/contact) as CSV, with
		       unresolved links flagged.
		info: structural project summary as JSON (stdout, or a file) —
		      per-page element / conductor counts and unconnected terminals.
		check-elements: validate .elmt file(s) against the element schema.
		--grid: check-elements also warns about a symbol that does not line
		      up with the folio grid: its insertion point on no connection
		      point, its frame (hotspot, width, height) or a connection
		      point off the grid of 10.
		export-library: a CSV of every symbol (.elmt) and macro (.qetmak) in
		      a folder and its sub-folders, one row each: name, folder, file,
		      kind, type, class letter (from the nearest qet_labels.xml),
		      terminals and their names, the labels a macro places, and why
		      a file could not be read.
		import-eplan: build elements from manufacturer data in EPLAN and other
		      formats into <collection_dir>/<manufacturer>/<category>/<type>/:
		      a DXF package from the EPLAN Data Portal (ZIP or unpacked
		      folder, manufacturer and type from its commercialdata.csv), or
		      a single DXF or a part in EPLAN format (.edz) with
		      --manufacturer and --type. --edz gives a single DXF its part
		      data. A DWG drawing (e.g. the "Download DWG" of WSCAD Universe)
		      takes manufacturer and type from --wspak, a WSCAD Universe
		      package, where they are not given. By default only the
		      technical data is taken over (manufacturer, order and type
		      number, description, terminals, PLC channels) with a generic
		      symbol; --manufacturer-graphics also reproduces the
		      manufacturer's drawing (DXF, DWG, macro), which is subject to
		      the terms of use of its source.
		      An Asset Administration Shell package (.aasx) names
		      manufacturer and type in its Digital Nameplate; its part
		      data and the license information it states go to
		      manufacturer_data/<maker>/<order>/aasx.json next to
		      <collection_dir>. Only on request: --aasx-element builds
		      the element from its EDZ/DXF/DWG, --aasx-files copies its
		      documents to manufacturer_data/ and its STEP model to 3D/
		      (the user is responsible for the manufacturer's terms of
		      use and must not republish the files unless the source
		      allows it).
		      With --macro-package, articles out of a manufacturer's macro
		      package (a ZIP of EPLAN macros and article data): by type or
		      order number, or --all; an article whose type folder exists
		      already is left as it is. Its macro drawings follow
		      --manufacturer-graphics like the other sources.
		      An element edited since its
		      import is kept; --force overwrites it.
		resave: load and rewrite the project XML (round-trip integrity).
		--ignore-lock: resave and set-titleblock leave a file alone when a lock
		      file beside it (.~<name>.lock, made by a QElectroTech that has
		      the project open) says someone else has it; this writes it
		      anyway. The verbs that only read a project never look at locks,
		      and none of them takes one. A lock made on this machine by a
		      process that is gone is stale and does not count.
		query: run one read-only SELECT on the project database of each
		      project in turn (.qet, .qetz or .qetdb) and print every row,
		      the project it came from first, as CSV (RFC 4180, a header
		      row) or, with --json, as a JSON array of objects. The views
		      qet_folios, qet_devices, qet_wires, qet_links, qet_cables,
		      qet_device_list, qet_terminals, qet_plc_io, qet_cable_cores and
		      qet_locations keep their names and columns from one version to
		      the next. A project that cannot be opened or queried is
		      reported on stderr, the others still run, and the exit code
		      is 1. A .qetdb is read itself, without opening the project:
		      seconds for hundreds.
		      E.g. --query "SELECT label, folio FROM qet_devices
		      WHERE article = 'LC1D09'" *.qet
		set-titleblock: stamp title-block fields onto every folio, then save.
		      Keys: title, author, date (or date=today), plant, location,
		      revision, version, filename; any other key becomes a custom
		      field.  E.g. --set-titleblock in.qet out.qet revision=B date=today
	*/
	int run(const QStringList &args);

}

#endif // CLI_EXPORT_H
