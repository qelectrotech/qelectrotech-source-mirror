/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#include "terminallistrows.h"

#include <bomexport.h>
#include <bridge/bridge.h>
#include <cable/cable.h>
#include <cable/cablemanager.h>
#include <diagram.h>
#include <properties/elementdata.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminalelement.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <positionorder.h>
#include <TerminalStrip/GraphicsItem/terminalstripdrawer.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalcolor.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/terminalstripbridge.h>
#include <TerminalStrip/ui/modelTerminalData.h>
#include <utils/qetutils.h>

#include <QColor>
#include <QHash>
#include <QLocale>

#include <algorithm>

namespace {

/**
	@brief TerminalRow
	One row of the list while it is being worked out: the columns of it,
	the bridges the terminal lies under -- still to be drawn into the
	bridge cell once the rows know their order -- and the two facts the
	plan order needs and no column says, which sheet the terminal is on
	and where it stands on it.
*/
struct TerminalRow
{
	QMap<QString, QString> row;
	QVector<QUuid> bridges;
	int folio = -1;
	QPointF position;
};

/**
	@brief bridgeMarks
	What the bridge column of one row says: a dot on every bridge this
	terminal lies under. Every bridge keeps its own place in the cell,
	one to the right of the last, so that several bridges lying side by
	side over the terminals stay apart.
	@param marks what to write at each position of the cell
	@param highest the number of positions the cell has
	@return the cell: one block of equal width per position, its mark at
	the left edge, the empty blocks still taking their room so that a
	mark keeps its place
*/
QString bridgeMarks(const QHash<int, QChar> &marks, int highest)
{
	QString cell;
	const int block = 2;	//one column of room per position
	for (int position = 1; position <= highest; ++position)
	{
		if (marks.contains(position)) {
			cell += marks.value(position);
			cell += QString(block - 1, QLatin1Char(' '));
		} else {
			cell += QString(block, QLatin1Char(' '));
		}
	}
	while (cell.endsWith(QLatin1Char(' '))) {
		cell.chop(1);
	}
	return cell;
}

/**
	@brief joined
	The fields of one cell joined the way every list joins what comes in
	many pieces: one separator, the empty ones left out -- never a line
	break, which a cell of a table on a sheet cannot show and a line of a
	CSV file would break in two.
	@param values the pieces to join
	@return the pieces joined with ", "
*/
QString joined(const QStringList &values)
{
	QStringList kept;
	for (const QString &value : values) {
		if (!value.isEmpty()) {
			kept << value;
		}
	}
	return kept.join(QStringLiteral(", "));
}

/**
	@brief stripOfLabel
	Split a terminal's label into the terminal strip it names and its
	number within it: "-X4:12" is the twelfth terminal of "-X4", and a
	label with no colon at all names a strip of its own and no number
	(the only way a list can order terminals without a strip).
	@param label the label of the terminal
	@param strip receives the part before the last colon
	@param number receives the part behind it, empty when there is none
*/
void stripOfLabel(const QString &label, QString &strip, QString &number)
{
	const int colon = label.lastIndexOf(QLatin1Char(':'));
	if (colon > 0) {
		strip = label.left(colon);
		number = label.mid(colon + 1);
	} else {
		strip = label;
		number.clear();
	}
}

} // namespace

/**
	@brief TerminalList::allColumns
	@return every column of the terminal list, in the order the rows fill
	them, drawn in them and exported
*/
const QList<TerminalList::Column> &TerminalList::allColumns()
{
	static const QList<Column> columns = {
		{QStringLiteral("sheet"),                        tr("Folio")},
		{QStringLiteral("sheet_number"),                 tr("Sheet number")},
		{QStringLiteral("bmk_terminal"),                 tr("Label (terminal)")},
		{QStringLiteral("strip"),                        tr("Terminal strip")},
		{QStringLiteral("number"),                       tr("Terminal number")},
		{QStringLiteral("cable"),                        tr("Cable and core")},
		{QStringLiteral("cable_type"),                   tr("Cable type")},
		{QStringLiteral("bmk_target"),                   tr("Label (target)")},
		{QStringLiteral("location_target"),              tr("Location (target)")},
		{QStringLiteral("installation_target"),          tr("Plant (target)")},
		{QStringLiteral("wire"),                         tr("Wire")},
		{QStringLiteral("wire_target"),                  tr("Internal target")},
		{QStringLiteral("external_target"),              tr("External target")},
		{QStringLiteral("jumper_target"),                tr("Jumper")},
		{QStringLiteral("clamping_point"),               tr("Clamping point")},
		{QStringLiteral("position"),                     tr("Position")},
		{QStringLiteral("stage"),                        tr("Stage")},
		{QStringLiteral("type"),                         tr("Type")},
		{QStringLiteral("form"),                         tr("Form")},
		{QStringLiteral("color"),                        tr("Color")},
		{QStringLiteral("section"),                      tr("Section (mm²)")},
		{QStringLiteral("width"),                        tr("Width (mm)")},
		{QStringLiteral("manufacturer"),                 QETInformation::translatedInfoKey(QETInformation::ELMT_MANUFACTURER)},
		{QStringLiteral("manufacturer_reference"),       QETInformation::translatedInfoKey(QETInformation::ELMT_MANUFACTURER_REF)},
		{QStringLiteral("machine_manufacturer_reference"), QETInformation::translatedInfoKey(QETInformation::ELMT_MACHINE_MANUFACTURER_REF)},
		{QStringLiteral("model"),                        QETInformation::translatedInfoKey(QETInformation::ELMT_MODEL)},
		{QStringLiteral("supplier"),                     QETInformation::translatedInfoKey(QETInformation::ELMT_SUPPLIER)},
		{QStringLiteral("bridge"),                       tr("Bridge")},
		{QStringLiteral("designation"),                  QETInformation::translatedInfoKey(QETInformation::ELMT_DESIGNATION)},
		{QStringLiteral("ean"),                          QETInformation::translatedInfoKey(QETInformation::ELMT_EAN)},
	};
	return columns;
}

/**
	@brief TerminalList::defaultKeys
	@return the columns a fresh terminal list starts with: all of them,
	in the order the rows fill them -- the list a person asked for, with
	nothing left out of a first look at the project
*/
const QStringList &TerminalList::defaultKeys()
{
	static const QStringList keys = []() {
		QStringList list;
		for (const Column &column : allColumns()) {
				//Added after the first lists were made (issues #2136 and
				//#2145): picked by hand, so a list made before them keeps
				//its columns and an export its layout. The two columns of a
				//project whose terminals have an internal and an external
				//side are picked the same way
			if (column.key != QLatin1String("clamping_point")
					&& column.key != QLatin1String("designation")
					&& column.key != QLatin1String("ean")
					&& column.key != QLatin1String("external_target")
					&& column.key != QLatin1String("jumper_target")) {
				list << column.key;
			}
		}
		return list;
	}();
	return keys;
}

/**
	@brief TerminalList::labelOf
	@param key
	@return the header text of that column, empty when the key names no
	column of this list
*/
QString TerminalList::labelOf(const QString &key)
{
	for (const Column &column : allColumns()) {
		if (column.key == key) {
			return column.label;
		}
	}
	return QString();
}

/**
	@brief TerminalList::rows
	Work out one row per terminal symbol of the project, on every folio
	-- a terminal list reads the symbols themselves, so it works whether
	or not the terminal strip manager was ever used, and says the same
	about a terminal either way. What a strip adds to a terminal (its
	position in the strip and the bridges set by hand there) comes along
	when the terminal sits in one.
	@param project the project whose terminals are listed
	@param groups when given, receives the terminal strip each row names
	(one value per row in the same order): what a table breaks its pages
	at, so a strip runs on to the next sheet when it does not fit and the
	strip after it begins on a sheet of its own
	@param plan_order order the rows of each terminal strip the way the
	plan is drawn -- folio by folio, then left to right, the order the
	terminal strip manager sorts a strip with -- rather than by label
	@return the rows, each a map of column key to the value of that column
*/
QVector<QMap<QString, QString>> TerminalList::rows(QETProject *project,
												   QVector<QString> *groups,
												   bool plan_order)
{
	QVector<QMap<QString, QString>> result;
	if (!project) {
		return result;
	}

		//The type of a cable whose name was typed in rather than wired:
		//looked up once here, so that a thousand terminals of the same
		//cable do not walk the cables of the project a thousand times
	QHash<QString, Cable *> by_designation;
	for (Cable *cable : project->cables()) {
		if (!cable->designation().isEmpty() && !by_designation.contains(cable->designation())) {
			by_designation.insert(cable->designation(), cable);
		}
	}

		//The bridges drawn on the sheets, which a terminal sits under:
		//the source the terminal strip manager derives its own bridges
		//from, read here straight from the drawing so that a list says
		//the same about a bridge as the manager does. One entry per
		//terminal symbol, holding the bridges it lies under by their
		//uuid -- the column draws them rather than naming them, and a
		//bridge set by hand in a strip is the same bridge as the one
		//which drew it there
	QHash<QUuid, QVector<QUuid>> drawn_by_terminal;
	for (Bridge *bridge : project->bridges())
	{
		if (!bridge) {
			continue;
		}
		for (const BridgeTerminal &landing : bridge->terminals())
		{
			QVector<QUuid> &ids = drawn_by_terminal[landing.element];
			if (!ids.contains(bridge->uuid())) {
				ids << bridge->uuid();
			}
		}
	}

	QVector<TerminalRow> entries;

	for (Diagram *diagram : project->diagrams())
	{
		const QList<Element *> elements = diagram->elements();
		for (Element *element : elements)
		{
				//Only the symbols which are terminals: the crossing
				//arrows, the cable ends and the shield screws carry a
				//terminal-like drawing but are no Klemme, and have no
				//label of their own to list them under
			if (!(element->linkType() & Element::Terminale)) {
				continue;
			}
			auto *terminal = dynamic_cast<TerminalElement *>(element);
			if (!terminal) {
				continue;
			}
			const QSharedPointer<RealTerminal> real = terminal->realTerminal();
			if (real.isNull()) {
				continue;
			}
				//The same read the terminal strip manager makes, so
				//the list and the manager can never disagree about
				//what one terminal says
			const modelRealTerminalData mrtd = modelRealTerminalData::data(real);

			QMap<QString, QString> row;

				//The sheet the terminal is drawn on: what its title
				//block shows as the folio, and the folio's place in the
				//project
			row.insert(QStringLiteral("sheet"),
					   diagram->border_and_titleblock.finalfolio());
			row.insert(QStringLiteral("sheet_number"),
					   QString::number(project->folioIndex(diagram) + 1));

				//The label whole, and the two pieces a list orders
				//terminals by: the strip it names and its number in it
			const QString label = mrtd.label_;
			QString strip, number;
			stripOfLabel(label, strip, number);
			row.insert(QStringLiteral("bmk_terminal"), label);
			row.insert(QStringLiteral("strip"), strip);
			row.insert(QStringLiteral("number"), number);

				//The cables this terminal is on, each as its label
				//with the core behind a colon ("15W1:br"), and the
				//type of each of them: the wired ones by their uuid,
				//a typed one by the project cable its name matches
				//One row per symbol: its own cables, not those of the
				//symbols joined to it (issue #2136)
			const auto own_cables = real->ownCableConnections();
			QStringList cables, types;
			QList<QPair<QUuid, int>> named;
			for (const TerminalStripDrawer::CableConnection &connection
					: own_cables)
			{
				QString cable_label = connection.name;
				if (!connection.wire.isEmpty()) {
					cable_label += QLatin1Char(':') + connection.wire;
				}
					//A core on two sides of the terminal is one core
				const QPair<QUuid, int> core{connection.uuid, connection.slot};
				const bool repeated = !connection.shield && !core.first.isNull()
						&& named.contains(core);
				if (!connection.shield) {
					named << core;
				}
				if (!cable_label.isEmpty() && !repeated) {
					cables << cable_label;
				}

				Cable *cable = connection.uuid.isNull()
						? by_designation.value(connection.name, nullptr)
						: CableManager::cableByUuid(project, connection.uuid);
				if (cable && !cable->type().isEmpty() && !types.contains(cable->type())) {
					types << cable->type();
				}
			}
			row.insert(QStringLiteral("cable"), joined(cables));
			row.insert(QStringLiteral("cable_type"), joined(types));

				//Where the cable lands past this terminal, one column
				//by field rather than all three on one line: the label
				//(BMK) of the piece it reaches, its location and its
				//plant. The fields come apart here because they cannot
				//be told apart in the lines of cableTarget(), which
				//leaves the empty ones out
			QUuid own_cable;
			for (const auto &connection : own_cables) {
				if (!connection.uuid.isNull()) {
					own_cable = connection.uuid;
					break;
				}
			}
			const bool block_cables_only = own_cables.isEmpty()
					&& !real->isJoinedDrawing()
							&& !real->joinedDrawings().isEmpty();
			const QStringList target_fields = block_cables_only
					? QStringList() : real->cableTargetFields(own_cable);
			row.insert(QStringLiteral("bmk_target"), target_fields.value(2));
			row.insert(QStringLiteral("location_target"), target_fields.value(1));
			row.insert(QStringLiteral("installation_target"), target_fields.value(0));

				//The wire of this terminal which is no core of a
				//cable: what it is made of -- type, colour, section
				//the way the strip draws it over such a wire -- and
				//what its other end is called. A cable's core is not
				//a wire of its own here: where a cable goes is what
				//the three columns above say, and a cable says what
				//its cores are made of itself
				//One row per symbol: its own wires only, not those of
				//the symbols joined to it, which have rows of their own
				//(issue #2136)
			QStringList wire_parts, wire_ends, wire_points;
			for (const auto &entry : real->ownClampedWires())
			{
				for (const QString &part : entry.definition) {
					wire_parts << part;
				}
				if (!entry.target.isEmpty()) {
					wire_ends << entry.target;
				}
					//Where each wire lands on the terminal block, with
					//where it goes: "1: G1:+", "3: B3:1" (issue #2136)
				if (entry.clamping_point > 0) {
					const QString point = QString::number(entry.clamping_point);
					wire_points << (entry.target.isEmpty()
									? point : point + QStringLiteral(": ") + entry.target);
				}
			}
			row.insert(QStringLiteral("wire"), joined(wire_parts));
				//With the sides of the terminals in use, the targets go by
				//side, whether a wire or a cable core leads there
			if (project->terminalSides()) {
				const auto by_side = real->ownSideTargets();
				wire_ends = by_side.internal;
				row.insert(QStringLiteral("external_target"),
						   joined(by_side.external));
				row.insert(QStringLiteral("jumper_target"),
						   joined(by_side.jumper));
			}
			row.insert(QStringLiteral("wire_target"), joined(wire_ends));
			row.insert(QStringLiteral("clamping_point"), joined(wire_points));

				//Where the terminal sits on its sheet, as the sheet
				//numbers it (B4): the very address every other place
				//in this program gives a symbol by
			row.insert(QStringLiteral("position"),
					   diagram->convertPosition(element->scenePos()).toString());

				//The stage of the terminal within its block, read off
				//the symbol itself: one which was never given a stage
				//says nothing rather than -1
			const int stage = real->stage();
			row.insert(QStringLiteral("stage"),
					   stage >= 0 ? QString::number(stage) : QString());

			row.insert(QStringLiteral("type"),
					   ElementData::translatedTerminalType(mrtd.type_));
			row.insert(QStringLiteral("form"),
					   ElementData::translatedTerminalForm(mrtd.form_));
			row.insert(QStringLiteral("color"),
					   TerminalColor::displayName(mrtd.color_, mrtd.stripe_color_));
			row.insert(QStringLiteral("section"),
					   mrtd.section_ > 0
						   ? QLocale().toString(mrtd.section_, 'g', 6)
						   : QString());
			row.insert(QStringLiteral("width"),
					   mrtd.width_mm_ > 0
						   ? QLocale().toString(mrtd.width_mm_, 'g', 6)
						   : QString());

				//The manufacturer's details, what the symbol carries
			const DiagramContext informations = element->elementInformations();
			row.insert(QStringLiteral("manufacturer"),
					   informations.value(QETInformation::ELMT_MANUFACTURER).toString());
			row.insert(QStringLiteral("manufacturer_reference"),
					   informations.value(QETInformation::ELMT_MANUFACTURER_REF).toString());
			row.insert(QStringLiteral("machine_manufacturer_reference"),
					   informations.value(QETInformation::ELMT_MACHINE_MANUFACTURER_REF).toString());
			row.insert(QStringLiteral("model"),
					   informations.value(QETInformation::ELMT_MODEL).toString());
			row.insert(QStringLiteral("supplier"),
					   informations.value(QETInformation::ELMT_SUPPLIER).toString());
			row.insert(QStringLiteral("designation"),
					   informations.value(QETInformation::ELMT_DESIGNATION).toString());
			row.insert(QStringLiteral("ean"),
					   informations.value(QETInformation::ELMT_EAN).toString());

				//The bridges this terminal lies under: those drawn on
				//the sheets first, then the ones set by hand in a strip
				//which no drawing brought there. Several bars may lie
				//across one terminal at once -- they run side by side
				//in the grooves of the rail -- so all of them are taken
				//along, to be drawn into the cell once the rows know
				//their order
			QVector<QUuid> bridge_ids = drawn_by_terminal.value(element->uuid());
			if (TerminalStrip *strip_ = real->parentStrip())
			{
				for (const QSharedPointer<TerminalStripBridge> &bridge_
					 : strip_->bridgesOf(real))
				{
					if (bridge_.isNull()) {
						continue;
					}
						//One the drawing brought here is taken along
						//already: the same bridge, not a second one
					const QUuid source = bridge_->source();
					if (!source.isNull() && bridge_ids.contains(source)) {
						continue;
					}
					if (!bridge_ids.contains(bridge_->uuid())) {
						bridge_ids << bridge_->uuid();
					}
				}
			}

			TerminalRow entry;
			entry.row = row;
			entry.bridges = bridge_ids;
			entry.folio = project->folioIndex(diagram);
			entry.position = element->scenePos();
			entries.append(entry);
		}
	}

		//Terminal strip by terminal strip, and within one strip by
		//label -- or by the plan the strip is drawn in, when the table
		//asks for it, the order the terminal strip manager sorts a
		//strip with. The strip decides first whatever is asked for: a
		//page breaks where a terminal strip ends, and one strip's rows
		//stay together, whether they are then read in label order or
		//the order they are drawn in
	std::sort(entries.begin(), entries.end(),
			  [plan_order](const TerminalRow &left, const TerminalRow &right) {
		const QString left_strip = left.row.value(QStringLiteral("strip"));
		const QString right_strip = right.row.value(QStringLiteral("strip"));
		if (left_strip != right_strip) {
			return left_strip < right_strip;
		}
		if (!plan_order) {
			return left.row.value(QStringLiteral("bmk_terminal"))
					< right.row.value(QStringLiteral("bmk_terminal"));
		}
		if (left.folio != right.folio) {
				//A terminal with no folio has no place in the plan
			if (left.folio < 0) {
				return false;
			}
			if (right.folio < 0) {
				return true;
			}
			return left.folio < right.folio;
		}
		if (PositionOrder::roundedXThenY(left.position, right.position)) {
			return true;
		}
		if (PositionOrder::roundedXThenY(right.position, left.position)) {
			return false;
		}
		return QETUtils::naturalLessThan(
					left.row.value(QStringLiteral("bmk_terminal")),
					right.row.value(QStringLiteral("bmk_terminal")));
	});

		//The bridge cell of every row, now that the rows know their
		//order: a dot on each bridge the terminal lies under, and no
		//more than that -- the dots side by side tell the bridges apart
		//by where they stand, one to the right of the last, the way the
		//terminal strip manager lays its bars out in the grooves of the
		//rail
	QHash<QUuid, int> bridge_place;	//bridge -> its position in the cell
	int places = 0;
	for (const TerminalRow &entry : entries)
	{
		for (const QUuid &id : entry.bridges)
		{
			if (!bridge_place.contains(id)) {
				bridge_place.insert(id, ++places);
			}
		}
	}
	for (TerminalRow &entry : entries)
	{
		QHash<int, QChar> marks;
		for (const QUuid &id : entry.bridges) {
			marks.insert(bridge_place.value(id), QChar(uint(0x2022)));	//a dot
		}
		entry.row.insert(QStringLiteral("bridge"),
						 bridgeMarks(marks, places));
	}

	for (const TerminalRow &entry : entries) {
		result.append(entry.row);
	}

		//The terminal strip each row names is what a page breaks at:
		//a new terminal strip begins on a new sheet, whatever order
		//the rows come in
	if (groups) {
		for (const TerminalRow &entry : entries) {
			groups->append(entry.row.value(QStringLiteral("strip")));
		}
	}

	return result;
}

/**
	@brief TerminalList::toCsv
	@param project the project whose terminals are listed
	@param keys the columns to write, in that order; unknown keys are
	dropped, and a list without a single usable one falls back to the
	default columns rather than writing a blank file
	@param include_headers whether the line of column names is written
	as the first line
	@param plan_order sort the rows the way rows() does
	@return the CSV bytes in the format every CSV export of this program
	writes (UTF-8 BOM, ';', every field quoted)
*/
QByteArray TerminalList::toCsv(QETProject *project, const QStringList &keys,
							  bool include_headers,
							  bool plan_order)
{
	QStringList kept;
	for (const QString &key : keys)
	{
		if (kept.contains(key) || labelOf(key).isEmpty()) {
			continue;
		}
		kept << key;
	}
	if (kept.isEmpty()) {
		kept = defaultKeys();
	}

	QByteArray csv("\xEF\xBB\xBF");
	if (include_headers) {
		QStringList headers;
		for (const QString &key : std::as_const(kept)) {
			headers << labelOf(key);
		}
		csv += BomExport::csvRecord(headers);
	}

	const QVector<QMap<QString, QString>> rows_ = rows(project, nullptr, plan_order);
	for (const QMap<QString, QString> &row : rows_)
	{
		QStringList values;
		for (const QString &key : std::as_const(kept)) {
			values << row.value(key);
		}
		csv += BomExport::csvRecord(values);
	}

	return csv;
}
