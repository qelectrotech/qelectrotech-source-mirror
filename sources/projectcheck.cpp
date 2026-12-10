/*
	Copyright 2006-2026 The QElectroTech Team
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
#include "projectcheck.h"

#include "dataBase/projectdatabase.h"
#include "diagramevent/macrolabels.h"
#include "devicetype/devicetypecheck.h"
#include "diagram.h"
#include "duplicatelabels.h"
#include "editor/terminalnamecheck.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/clearancecheck.h"
#include "ElementsCollection/elementslocation.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "shownkinds.h"
#include "panel/paneldata.h"
#include "qetproject.h"
#include "qetunits.h"
#include "projectcheck/contactdirection.h"
#include "projectcheck/designationside.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "ui/openwireendsdialog.h"
#include "utils/qetsettings.h"
#include "wiringrules.h"

#include <QHash>
#include <algorithm>
#include <QMetaEnum>
#include <QSqlQuery>

namespace {

	/// "A-03 — Power": the folio as its title block numbers it (as the
	/// device navigator shows it), else its place in the project, and its
	/// title
	QString folioText(QETProject *project, Diagram *diagram)
	{
		if (!project || !diagram) return QString();
		QString folio = diagram->border_and_titleblock.finalfolio().trimmed();
		if (folio.isEmpty())
			folio = QString::number(project->folioIndex(diagram) + 1);
		return QStringLiteral("%1 — %2").arg(folio, diagram->title());
	}

	/// folioText() of the folios read from the database, once each
	class FolioTexts
	{
		public:
			explicit FolioTexts(QETProject *project) : m_project(project) {}
			QString operator()(const QUuid &diagram)
			{
				auto found = m_texts.constFind(diagram);
				if (found == m_texts.constEnd())
					found = m_texts.insert(diagram, folioText(m_project, m_project->diagramByUuid(diagram)));
				return found.value();
			}
		private:
			QETProject *m_project;
			QHash<QUuid, QString> m_texts;
	};

	/// A place for a built item: its folio and the cell its middle is in
	ProjectCheck::Place itemPlace(QETProject *project, QGraphicsObject *item,
								  const QString &text)
	{
		ProjectCheck::Place place;
		place.text = text;
		place.item = item;
		if (Diagram *diagram = DuplicateLabels::diagramOf(item)) {
			place.folio = folioText(project, diagram);
			place.cell = diagram->convertPosition(
							 item->sceneBoundingRect().center()).toString();
		}
		return place;
	}

	/// A place for a symbol read from the database, built or not
	ProjectCheck::Place symbolPlace(FolioTexts &folios, const QUuid &element,
									const QUuid &diagram, const QString &cell,
									const QString &text)
	{
		ProjectCheck::Place place;
		place.text = text;
		place.element = element;
		place.diagram = diagram;
		place.folio = folios(diagram);
		place.cell = cell;
		return place;
	}

	/// A line of detail, which shows nothing when opened
	ProjectCheck::Place detail(const QString &text)
	{
		ProjectCheck::Place place;
		place.text = text;
		return place;
	}
}

QList<ProjectCheck::Kind> ProjectCheck::kinds()
{
	return {Kind::DuplicateLabels, Kind::PotentialTypes, Kind::OpenWireEnds,
			Kind::UnwiredSymbols, Kind::TerminalBranches, Kind::DeviceTypes,
			Kind::WiresPerTerminal, Kind::TerminalNames, Kind::WireInTwoCables,
			Kind::NoPartNumber, Kind::UnansweredPrompts,
			Kind::ConductorClearance, Kind::TextOnLines, Kind::LineWidths,
			Kind::DesignationSide, Kind::ContactDirection, Kind::PlcLooseEnds};
}

QString ProjectCheck::title(Kind kind)
{
	switch (kind) {
		case Kind::DuplicateLabels: return tr("Duplicate signals and components");
		case Kind::PotentialTypes: return tr("Potential types");
		case Kind::OpenWireEnds: return tr("Open wire ends");
		case Kind::UnwiredSymbols: return tr("Symbols with no wire");
		case Kind::TerminalBranches: return tr("Branches between strip terminals");
		case Kind::DeviceTypes: return tr("Device types");
		case Kind::WiresPerTerminal: return tr("Wires per terminal");
		case Kind::TerminalNames: return tr("Terminal names");
		case Kind::WireInTwoCables: return tr("Wires in two cables");
		case Kind::NoPartNumber: return tr("Symbols with no part number");
		case Kind::UnansweredPrompts: return tr("Unanswered prompts");
		case Kind::ConductorClearance: return tr("Wire clearances");
		case Kind::TextOnLines: return tr("Texts on wires");
		case Kind::LineWidths: return tr("Line widths");
		case Kind::DesignationSide: return tr("Designation side");
		case Kind::ContactDirection: return tr("Contact direction");
		case Kind::PlcLooseEnds: return tr("PLC channels");
	}
	return QString();
}

QString ProjectCheck::id(Kind kind)
{
	return QString::fromLatin1(QMetaEnum::fromType<Kind>().valueToKey(int(kind)));
}

bool ProjectCheck::kindFromId(const QString &id, Kind *kind)
{
	bool ok = false;
	const int value = QMetaEnum::fromType<Kind>().keyToValue(id.toLatin1().constData(), &ok);
	if (ok && kind) *kind = Kind(value);
	return ok;
}

QString ProjectCheck::toolTip(Kind kind)
{
	switch (kind) {
		case Kind::DuplicateLabels:
			return tr("Project > Find duplicate signals and components... has the options of this check.");
		case Kind::PotentialTypes:
			return tr("Wires of different potential types joined on one potential. "
					  "Project > Check potential types... lists them too.");
		case Kind::OpenWireEnds:
			return tr("Wires that run to an unlinked folio report, into a junction "
					  "on one side only, or reach one symbol terminal. "
					  "Project > Check open wire ends... lists them too.");
		case Kind::UnwiredSymbols:
			return tr("Symbols none of whose terminals has a wire. Folio reports "
					  "are never listed; Options chooses what else is left out.");
		case Kind::TerminalBranches:
			return tr("Junctions with three wires or more, and no chain set in their "
					  "symbol, on a wire between two terminal strip terminals. A wire "
					  "cannot be split between two terminals: make the branch on a terminal.");
		case Kind::DeviceTypes:
			return tr("Devices not drawn the way their device type says. "
					  "Project > Check device types... can place the missing parts.");
		case Kind::WiresPerTerminal:
			return tr("Terminals with more wires than the limit set in "
					  "Project properties > Wiring.");
		case Kind::TerminalNames:
			return tr("Symbols of the project with two terminals of one name, "
					  "which a wiring list cannot tell apart.");
		case Kind::WireInTwoCables:
			return tr("Wires set as a core of more than one cable. A wire runs in one "
					  "cable: the cable core list would show it twice.");
		case Kind::NoPartNumber:
			return tr("Symbols the parts list holds that have no part number. Folio "
					  "reports, junctions and symbols set to be left out of the bill "
					  "of materials are not listed.");
		case Kind::UnansweredPrompts:
			return tr("Labels and texts of symbols, wires and folios that still hold a "
					  "question mark or a ?name: what a macro asks for when it is placed, "
					  "left unanswered.");
		case Kind::ConductorClearance:
			return tr("Parallel wires of a folio closer than 1 M where they run "
					  "side by side, or closer than 2 M (twice the height of "
					  "the text if more) with a text between them "
					  "(IEC 61082-1, 7.1.3.4). Off until the project is drawn to scale: "
					  "switch it on in Project properties.");
		case Kind::TextOnLines:
			return tr("Wire texts and free texts that cross a wire other than their own "
					  "(IEC 61082-1, 7.1.3.5). Off until the project is drawn to scale: "
					  "switch it on in Project properties.");
		case Kind::LineWidths:
			return tr("Wire and sheet shape widths that are not in the series of "
					  "ISO 128-20 (0.13, 0.18, 0.25, 0.35, 0.5, 0.7, 1.0, 1.4, 2.0 mm), "
					  "and folios where a thick width is not at least twice a thin one: "
					  "two steps apart in that series, or 2:1 for a width off it. "
					  "Only for a project drawn to scale; it changes nothing.");
		case Kind::DesignationSide:
			return tr("Symbols whose designation stands to their right on a vertical "
					  "line, or below them on a horizontal one: it goes to the left, or "
					  "above (IEC 61082-1, 7.1.6.1). Off until switched on in Project "
					  "properties.");
		case Kind::ContactDirection:
			return tr("Contacts that operate from right to left on a vertical line, "
					  "or from top to bottom on a horizontal one: they operate from "
					  "left to right, or upwards (IEC 61082-1, 7.4.4.4). Off until "
					  "switched on in Project properties.");
		case Kind::PlcLooseEnds:
			return tr("Entries of a PLC card's I/O table with no channel symbol "
					  "linked to them, and PLC channel symbols linked to no card "
					  "(IEC 61082-1, 7.4.7). Off until switched on in Project "
					  "properties.");
	}
	return QString();
}

bool ProjectCheck::onlyForScale(Kind kind)
{
	return kind == Kind::ConductorClearance || kind == Kind::TextOnLines
		|| kind == Kind::LineWidths;
}

bool ProjectCheck::offByDefault(Kind kind)
{
	return kind == Kind::DesignationSide || kind == Kind::ContactDirection
			|| kind == Kind::PlcLooseEnds;
}

ProjectCheck::Result ProjectCheck::run(QETProject *project, Kind kind)
{
	if (!project) {
		Result result;
		result.kind = kind;
		return result;
	}
	switch (kind) {
		case Kind::DuplicateLabels: return duplicateLabels(project);
		case Kind::PotentialTypes: return potentialTypes(project);
		case Kind::OpenWireEnds: return openWireEnds(project);
		case Kind::UnwiredSymbols: return unwiredSymbols(project);
		case Kind::TerminalBranches: return terminalBranches(project);
		case Kind::DeviceTypes: return deviceTypes(project);
		case Kind::WiresPerTerminal: return wiresPerTerminal(project);
		case Kind::TerminalNames: return terminalNames(project);
		case Kind::WireInTwoCables: return wireInTwoCables(project);
		case Kind::NoPartNumber: return noPartNumber(project);
		case Kind::UnansweredPrompts: return unansweredPrompts(project);
		case Kind::ConductorClearance: return conductorClearance(project);
		case Kind::TextOnLines: return textOnLines(project);
		case Kind::LineWidths: return lineWidths(project);
		case Kind::DesignationSide: return designationSide(project);
		case Kind::ContactDirection: return contactDirection(project);
		case Kind::PlcLooseEnds: return plcLooseEnds(project);
	}
	return Result();
}

/**
	@brief ProjectCheck::duplicateLabels
	DuplicateLabels::find() with the options last chosen in its window, or
	the project's own (CheckSettings).
*/
ProjectCheck::Result ProjectCheck::duplicateLabels(QETProject *project)
{
	Result result;
	result.kind = Kind::DuplicateLabels;
	using CheckSettings::Option;
	const auto groups = DuplicateLabels::find(
		project,
		CheckSettings::value(project, Option::DuplicatesCaseSensitive)
			? Qt::CaseSensitive : Qt::CaseInsensitive,
		CheckSettings::value(project, Option::DuplicatesByDesignation)
			? DuplicateLabels::ComponentRule::SameDesignation
			: DuplicateLabels::ComponentRule::LinkedOnly,
		CheckSettings::value(project, Option::DuplicatesSignalsByPlant)
			? DuplicateLabels::SignalScope::Plant
			: DuplicateLabels::SignalScope::Project);
	for (const auto &group : groups) {
		Finding finding;
		const bool signal = group.kind == DuplicateLabels::Kind::Signal;
		if (group.place.isEmpty())
			finding.text = signal ? tr("Duplicate signal: %1").arg(group.label)
								  : tr("Duplicate component: %1").arg(group.label);
		else
			//: %2 is the plant, or the plant and location, such as "=P1+UV1".
			finding.text = signal ? tr("Duplicate signal: %1 in %2").arg(group.label, group.place)
								  : tr("Duplicate component: %1 in %2").arg(group.label, group.place);
		if (!group.parts.isEmpty())
			//: %1 is the finding above, %2 the part numbers, "A9, B1".
			finding.text = tr("%1 — different part numbers: %2")
						   .arg(finding.text, group.parts.join(QStringLiteral(", ")));
		for (const auto &occurrence : group.occurrences)
			if (occurrence.item)
				finding.places << itemPlace(project, occurrence.item, occurrence.label);
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::potentialTypes
	projectDataBase::potentialTypeMismatches(): read from the database, the
	wires are found on their folios when the finding is opened.
*/
ProjectCheck::Result ProjectCheck::potentialTypes(QETProject *project)
{
	Result result;
	result.kind = Kind::PotentialTypes;
	const auto mismatches = project->dataBase()->potentialTypeMismatches();
	if (mismatches.isEmpty() && !project->potentialTypes().isEnabled()) {
		result.note = tr("Potential types are off for this project.");
		return result;
	}
	for (const auto &mismatch : mismatches) {
		Finding finding;
		//: %1 is the potential types, such as "L1 / N"
		finding.text = tr("One potential with wires of types %1")
					   .arg(mismatch.types.join(QStringLiteral(" / ")));
		Place place;
		place.text = tr("%n wire(s)", nullptr, int(mismatch.wires.size()));
		place.wires = mismatch.wires;
		finding.places << place;
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::openWireEnds
	projectDataBase::openWireEnds() (#1878 B2), worded as its own window
	words it. Read from the database: the report, junction or symbol and
	the wires on its folio are found when the finding is opened.
*/
ProjectCheck::Result ProjectCheck::openWireEnds(QETProject *project)
{
	Result result;
	result.kind = Kind::OpenWireEnds;
	FolioTexts folios(project);
	for (const auto &end : project->dataBase()->openWireEnds()) {
		Finding finding;
		finding.text = OpenWireEndsDialog::problemText(end);
		const QString what = end.terminal.isEmpty()
			? end.label
			: QStringLiteral("%1:%2").arg(end.label, end.terminal);
		if (!what.isEmpty())
			//: %1 is the problem, %2 the report, junction or symbol terminal
			finding.text = tr("%1: %2").arg(finding.text, what);
		Place place = symbolPlace(folios, end.element, end.folio, end.position, what);
		place.wires = end.wires;
		finding.places << place;
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::unwiredSymbols
	The symbols with terminals none of which has a wire (#1878 B3): drawn
	over a wire without joining it, or left behind. Folio reports are never
	listed (a report without a wire is not wired yet, not misdrawn), nor a
	symbol with no terminal (a frame, a title); the unwiredSymbolsSkip...
	options (the project's own or the application's, CheckSettings) leave
	out more. Read from the database:
	the terminals of each symbol from its definition, once, since the
	terminal table has a row only for a terminal a wire ends on.
*/
ProjectCheck::Result ProjectCheck::unwiredSymbols(QETProject *project)
{
	Result result;
	result.kind = Kind::UnwiredSymbols;

	using CheckSettings::Option;
	QStringList skipped_types{QStringLiteral("next_report"), QStringLiteral("previous_report")};
	if (CheckSettings::value(project, Option::UnwiredSkipStripTerminals))
		skipped_types << QStringLiteral("terminal");
	if (CheckSettings::value(project, Option::UnwiredSkipContacts))
		skipped_types << QStringLiteral("slave");
	const QString wireless = CheckSettings::value(project, Option::UnwiredSkipWirelessFolios)
		? QStringLiteral("AND e.diagram_uuid IN (SELECT diagram_uuid FROM conductor) ")
		: QString();

	QSqlQuery query = project->dataBase()->newQuery();
	query.prepare(QStringLiteral(
		"WITH wired(uuid) AS (SELECT terminal1_element_uuid FROM conductor "
		"UNION SELECT terminal2_element_uuid FROM conductor) "
		"SELECT e.uuid, e.diagram_uuid, e.pos, e.definition, i.label "
		"FROM element e "
		"LEFT JOIN wired w ON w.uuid = e.uuid "
		"LEFT JOIN element_info i ON i.element_uuid = e.uuid "
		"WHERE w.uuid IS NULL AND e.definition <> '' "
		"AND COALESCE(e.type, '') NOT IN ('%1') %2"
		"ORDER BY (SELECT pos FROM diagram WHERE uuid = e.diagram_uuid), e.pos")
		.arg(skipped_types.join(QStringLiteral("', '")), wireless));
	if (!query.exec()) return result;

		// A definition's name, empty when it has no terminal
	QHash<QString, QString> names;
	FolioTexts folios(project);
	while (query.next()) {
		const QString definition = query.value(3).toString();
		auto name = names.constFind(definition);
		if (name == names.constEnd()) {
			const ElementsLocation location = DeviceTypeCheck::symbolLocation(definition, project);
			const bool has_terminal = !location.xml()
				.elementsByTagName(QStringLiteral("terminal")).isEmpty();
			name = names.insert(definition, has_terminal ? location.name() : QString());
		}
		if (name.value().isEmpty()) continue;
		const QString label = query.value(4).toString();
		Finding finding;
		finding.text = label.isEmpty()
			? name.value()
			//: %1 is the symbol's label, %2 its name, such as "QF1: Circuit breaker"
			: tr("%1: %2").arg(label, name.value());
		finding.places << symbolPlace(folios, QUuid(query.value(0).toString()),
									  QUuid(query.value(1).toString()),
									  query.value(2).toString(), label);
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::terminalBranches
	projectDataBase::terminalBranches() (#1878 B4): a junction on a wire
	between two strip terminals, with a third wire going off it. Read from
	the database: the junction, the strip terminals and the wires are found
	on their folios when the finding is opened.
*/
ProjectCheck::Result ProjectCheck::terminalBranches(QETProject *project)
{
	Result result;
	result.kind = Kind::TerminalBranches;
	FolioTexts folios(project);
	for (const auto &branch : project->dataBase()->terminalBranches()) {
		QStringList terminals;
		for (const auto &end : branch.terminals)
			terminals << (end.label.isEmpty() ? tr("a terminal") : end.label);
		Finding finding;
		//: %1 lists the strip terminals, such as "X1:1, X2:4"
		finding.text = tr("Branch between %1").arg(terminals.join(QStringLiteral(", ")));
		if (!branch.label.isEmpty())
			//: %1 is the junction, %2 the finding above
			finding.text = tr("%1: %2").arg(branch.label, finding.text);
		Place junction = symbolPlace(folios, branch.junction, branch.folio, branch.position,
									 branch.label.isEmpty() ? tr("Junction") : branch.label);
		junction.wires = branch.wires;
		finding.places << junction;
		for (const auto &end : branch.terminals)
			finding.places << symbolPlace(folios, end.element, end.folio, end.position,
										  end.label.isEmpty() ? tr("a terminal") : end.label);
		if (branch.others)
			finding.places << detail(tr("%n other terminal(s) on the same wire", nullptr,
										branch.others));
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::deviceTypes
	DeviceTypeCheck::check(): the devices not drawn the way their type
	says, those with more contacts than it has, and the contacts linked to
	no master. A complete device is not a finding.
*/
ProjectCheck::Result ProjectCheck::deviceTypes(QETProject *project)
{
	Result result;
	result.kind = Kind::DeviceTypes;
	QList<Element *> unlinked;
	const auto devices = DeviceTypeCheck::check(project, &unlinked);
	if (devices.isEmpty() && unlinked.isEmpty()) {
		result.note = tr("No device of the project has a device type.");
		return result;
	}
	for (const auto &device : devices) {
		const int extra = DeviceTypeCheck::extraContacts(device);
		if (device.complete() && !extra) continue;
		Finding finding;
		Element *head = device.symbols.isEmpty() ? nullptr : device.symbols.first().data();
		if (head) finding.places << itemPlace(project, head, device.designation);
		if (!device.known()) {
			//: %1 is the device, such as "=P1+CP1-K12"; %2 its device type
			finding.text = tr("%1: the project has no device type %2")
						   .arg(device.designation, device.typeName);
			result.findings << finding;
			continue;
		}
		if (device.connector) {
			int pins = 0;
			for (int part : DeviceTypeCheck::pinParts(device.type))
				pins += int(DeviceTypeCheck::pinsOf(device.type.parts.at(part)).size());
			//: %1 is the connector, such as "=P1+CP1-X1"
			finding.text = tr("%1: %2 of %n pins drawn", nullptr, pins)
						   .arg(device.designation,
								QString::number(pins - DeviceTypeCheck::freePins(device).size()));
			for (const QString &pin : DeviceTypeCheck::freePins(device))
				finding.places << detail(tr("Free pin: %1").arg(pin));
		} else {
			const int parts = int(device.type.parts.size());
			//: %1 is the device, such as "=P1+CP1-K12"
			finding.text = tr("%1: %2 of %n parts drawn", nullptr, parts)
						   .arg(device.designation, QString::number(parts - device.missing.size()));
			for (int part : device.missing)
				//: %1 describes the part, such as "simple NO 13 14"
				finding.places << detail(tr("Not drawn: %1")
						.arg(DeviceTypeCheck::partText(device.type.parts.at(part))));
		}
		if (extra)
			finding.places << detail(tr("%n contact(s) more than the device type has", nullptr, extra));
		for (int i = 0 ; i < device.symbols.size() ; ++i) {
			if (device.drawn.at(i) != DeviceTypeCheck::Beyond) continue;
			Element *symbol = device.symbols.at(i).data();
			if (!symbol) continue;
			const QString pin = device.connector ? device.pinNames.value(i) : QString();
			QString text;
			if (device.connector && device.doubled.contains(pin))
				text = tr("Pin %1 is drawn twice").arg(pin);
			else if (device.connector && !pin.isEmpty())
				//: %1 is a connector, such as "X1", %2 a pin name, such as "7"
				text = tr("%1 has no pin %2").arg(device.label, pin);
			else if (device.connector)
				text = tr("%1: a terminal drawn without a pin name").arg(device.label);
			else
				text = tr("Beyond the type: %1").arg(symbol->name());
			finding.places << itemPlace(project, symbol, text);
		}
		result.findings << finding;
	}
	if (!unlinked.isEmpty()) {
		Finding finding;
		finding.text = tr("%n contact(s) linked to no master", nullptr, int(unlinked.size()));
		for (Element *symbol : unlinked) {
			const QString label = symbol->elementInformations()
					.value(QStringLiteral("label")).toString();
			//: %1 is the symbol's name, %2 its label
			finding.places << itemPlace(project, symbol, label.isEmpty()
						? symbol->name() : tr("%1 %2").arg(symbol->name(), label));
		}
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::wiresPerTerminal
	The terminals which already have more wires than WiringRules::limit():
	the limit refuses a new wire, but not one drawn before it was set, nor
	one from a project made elsewhere. Read from the conductor table.
*/
ProjectCheck::Result ProjectCheck::wiresPerTerminal(QETProject *project)
{
	Result result;
	result.kind = Kind::WiresPerTerminal;
	const auto rules = project->wiringRules();
	const bool master = WiringRules::masterEnabled();
	if (!master) {
		result.note = tr("The wiring rules are switched off in Settings > Configure QElectroTech.");
		return result;
	}
	const int limit = WiringRules::limit(rules, master, false);
	const int report_limit = WiringRules::limit(rules, master, true);
	if (limit <= 0 && report_limit <= 0) {
		result.note = tr("No limit is set for the wires of a terminal.");
		return result;
	}

		// Two terminals at one point which their symbol gives no uuid
		// have one id (Terminal::stableUuid()) and so one row: their wires
		// cannot be told apart, and terminal_index is NULL for them. The
		// limit counts each terminal's own wires, so they are left out
		// rather than counted together. terminal_index counts from 0.
	FolioTexts folios(project);
	QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
		"WITH ends AS ("
		" SELECT terminal1_uuid AS tu, terminal1_element_uuid AS eu FROM conductor"
		" UNION ALL SELECT terminal2_uuid, terminal2_element_uuid FROM conductor) "
		"SELECT e.uuid, e.diagram_uuid, e.pos, e.type, i.label, t.name, t.terminal_index, "
		" COUNT(*) AS wires, ends.tu "
		"FROM ends JOIN element e ON e.uuid = ends.eu "
		"LEFT JOIN terminal t ON t.uuid = ends.tu AND t.element_uuid = ends.eu "
		"LEFT JOIN element_info i ON i.element_uuid = e.uuid "
		"WHERE t.terminal_index IS NOT NULL "
		"GROUP BY ends.eu, ends.tu HAVING COUNT(*) > 1 "
		"ORDER BY (SELECT pos FROM diagram WHERE uuid = e.diagram_uuid), e.pos, i.label"));
	while (query.next()) {
		const QString type = query.value(3).toString();
		const bool report = type == QLatin1String("next_report")
							|| type == QLatin1String("previous_report");
		const int max = report ? report_limit : limit;
		const int wires = query.value(7).toInt();
		if (max <= 0 || wires <= max) continue;
		QString terminal = query.value(5).toString().trimmed();
		if (terminal.isEmpty())
			//: %1 numbers the terminals of a symbol, from 1
			terminal = tr("terminal %1").arg(query.value(6).toInt() + 1);
		const QString label = query.value(4).toString().trimmed();
		Finding finding;
		//: %1 is the symbol's label and terminal, such as "-K1:A1"; %2 and %3 count wires
		finding.text = tr("%1: %2 wires, the limit is %3")
					   .arg(label.isEmpty() ? terminal : label + QLatin1Char(':') + terminal,
							QString::number(wires), QString::number(max));
		finding.places << symbolPlace(folios, QUuid(query.value(0).toString()),
									  QUuid(query.value(1).toString()),
									  query.value(2).toString(), label);
			// Two terminals of one symbol are two findings: the terminal's
			// uuid, and its place in the symbol's definition
		finding.ids << QStringLiteral("t:%1/%2").arg(
						   QUuid(query.value(8).toString()).toString(QUuid::WithoutBraces),
						   query.value(6).toString());
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::terminalNames
	The symbols placed in the project whose definition gives two terminals
	one name: TerminalNameCheck::repeatedNames(), which the symbol editor
	warns about on saving. Read from each symbol's definition once, since
	the terminal table has a row only for a terminal a wire ends on.
*/
ProjectCheck::Result ProjectCheck::terminalNames(QETProject *project)
{
	Result result;
	result.kind = Kind::TerminalNames;
	QSqlQuery definitions = project->dataBase()->newQuery(QStringLiteral(
		"SELECT DISTINCT definition FROM element WHERE definition <> '' ORDER BY definition"));
	FolioTexts folios(project);
	while (definitions.next()) {
		const QString definition = definitions.value(0).toString();
		const ElementsLocation location = DeviceTypeCheck::symbolLocation(definition, project);
		const QDomNodeList terminals = location.xml().elementsByTagName(QStringLiteral("terminal"));
		QStringList names;
		for (int i = 0 ; i < terminals.count() ; ++i)
			names << terminals.at(i).toElement().attribute(QStringLiteral("name"));
		const auto repeated = TerminalNameCheck::repeatedNames(names);
		if (repeated.isEmpty()) continue;
		Finding finding;
		//: %1 is the symbol's name; %2 the names, such as "L (2), N (2)"
		finding.text = tr("%1: terminals of one name: %2")
					   .arg(location.name(), TerminalNameCheck::describe(repeated));
			// Every placed copy of the symbol, in folio order
		QSqlQuery placed = project->dataBase()->newQuery();
		placed.prepare(QStringLiteral(
			"SELECT e.uuid, e.diagram_uuid, e.pos, i.label "
			"FROM element e LEFT JOIN element_info i ON i.element_uuid = e.uuid "
			"WHERE e.definition = :definition "
			"ORDER BY (SELECT pos FROM diagram WHERE uuid = e.diagram_uuid), e.pos"));
		placed.bindValue(QStringLiteral(":definition"), definition);
		if (placed.exec())
			while (placed.next())
				finding.places << symbolPlace(folios, QUuid(placed.value(0).toString()),
											  QUuid(placed.value(1).toString()),
											  placed.value(2).toString(),
											  placed.value(3).toString());
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::wireInTwoCables
	The wires that are a core of two cables or more (#1878 B5): a wire runs
	in one cable, so the cable core list would show it twice. Read from
	qet_cable_cores; the wire is found on its folio when the finding is
	opened.
*/
ProjectCheck::Result ProjectCheck::wireInTwoCables(QETProject *project)
{
	Result result;
	result.kind = Kind::WireInTwoCables;
	QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
		"SELECT s.wire_uuid, c.diagram_uuid, c.text, "
		" (SELECT group_concat(designation, ', ') FROM "
		"  (SELECT DISTINCT k.designation FROM qet_cable_cores k "
		"   WHERE k.wire_uuid = s.wire_uuid ORDER BY k.designation)) AS cables "
		"FROM (SELECT wire_uuid FROM qet_cable_cores WHERE wire_uuid IS NOT NULL "
		"      GROUP BY wire_uuid HAVING COUNT(DISTINCT cable_uuid) > 1) s "
		"JOIN conductor c ON c.uuid = s.wire_uuid "
		"ORDER BY (SELECT pos FROM diagram WHERE uuid = c.diagram_uuid), c.text, s.wire_uuid"));
	FolioTexts folios(project);
	while (query.next()) {
		const QString number = query.value(2).toString().trimmed();
		const QString cables = query.value(3).toString();
		Finding finding;
		//: %1 is the wire's number, %2 the cables, such as "W1, W2"
		finding.text = number.isEmpty()
			? tr("A wire is a core of two cables: %1").arg(cables)
			: tr("Wire %1 is a core of two cables: %2").arg(number, cables);
		Place place;
		place.text = number.isEmpty() ? tr("Wire") : number;
		place.diagram = QUuid(query.value(1).toString());
		place.folio = folios(place.diagram);
		place.wires = {QUuid(query.value(0).toString())};
		finding.places << place;
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::noPartNumber
	The symbols the parts list (BomExport::defaultQuery()) holds that have
	no part number (#1878 B6): the manufacturer reference field the list
	counts by. Left out are what the list leaves out: folio reports, the
	junctions drawn as terminals (BomExport::junctionFilter()) and the
	symbols set to be excluded from the bill of materials (#785). A terminal
	strip has no part number of its own, so its terminals are each checked.
*/
ProjectCheck::Result ProjectCheck::noPartNumber(QETProject *project)
{
	Result result;
	result.kind = Kind::NoPartNumber;
	QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
		"SELECT e.uuid, e.diagram_uuid, e.pos, e.definition, ei.label "
		"FROM element e JOIN element_info ei ON ei.element_uuid = e.uuid "
		"WHERE e.type IN ('simple', 'master', 'slave', 'terminal') "
		"AND TRIM(COALESCE(ei.manufacturer_reference, '')) = '' "
		"AND COALESCE(LOWER(TRIM(ei.exclude_from_bom)), '') NOT IN ('true', '1', 'yes', 'on') "
		//The parts list's junctionFilter(): a terminal-type symbol with no
		//label, designation or manufacturer is a dot where wires branch
		"AND NOT (e.type = 'terminal' AND IFNULL(ei.label, '') = '' "
		"AND IFNULL(ei.designation, '') = '' AND IFNULL(ei.manufacturer, '') = '') "
		"ORDER BY (SELECT pos FROM diagram WHERE uuid = e.diagram_uuid), e.pos"));
	QHash<QString, QString> names;
	FolioTexts folios(project);
	while (query.next()) {
		const QString definition = query.value(3).toString();
		auto name = names.constFind(definition);
		if (name == names.constEnd())
			name = names.insert(definition,
								DeviceTypeCheck::symbolLocation(definition, project).name());
		const QString label = query.value(4).toString().trimmed();
		Finding finding;
		finding.text = label.isEmpty()
			? name.value()
			//: %1 is the symbol's label, %2 its name, such as "QF1: Circuit breaker"
			: tr("%1: %2").arg(label, name.value());
		finding.places << symbolPlace(folios, QUuid(query.value(0).toString()),
									  QUuid(query.value(1).toString()),
									  query.value(2).toString(), label);
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::unansweredPrompts
	The labels and texts still holding a question mark or a ?name (#1878
	B7): what a macro asks for when it is placed (MacroLabels::holdsPrompt()),
	left unanswered. Looked for in the information of each symbol, the texts
	typed into a symbol, the texts of each wire and the free texts of the
	folios, as the macro asks for them; the label formula is not one. Read
	from the database: the item is found on its folio when the finding is
	opened.
*/
ProjectCheck::Result ProjectCheck::unansweredPrompts(QETProject *project)
{
	Result result;
	result.kind = Kind::UnansweredPrompts;
	QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
		"SELECT * FROM ("
		"SELECT 'element' AS kind, e.uuid AS item, e.diagram_uuid AS diagram, e.pos AS pos, "
		" i.value AS text, ei.label AS label "
		" FROM element_information i JOIN element e ON e.uuid = i.element_uuid "
		" LEFT JOIN element_info ei ON ei.element_uuid = e.uuid "
		" WHERE i.name <> 'formula' AND i.value LIKE '%?%' "
		"UNION ALL SELECT 'element', e.uuid, e.diagram_uuid, e.pos, t.value, ei.label "
		" FROM element_text_value t JOIN element e ON e.uuid = t.element_uuid "
		" LEFT JOIN element_info ei ON ei.element_uuid = e.uuid "
		" WHERE t.name = '#text' AND t.section LIKE 'dynamic_texts/dynamic_elmt_text%/text' "
		" AND t.value LIKE '%?%' "
		"UNION ALL SELECT 'wire', c.uuid, c.diagram_uuid, NULL, c.text, c.text FROM conductor c "
		" WHERE c.text LIKE '%?%' "
		"UNION ALL SELECT 'wire', c.uuid, c.diagram_uuid, NULL, p.value, c.text "
		" FROM conductor_properties p JOIN conductor c ON c.uuid = p.conductor_uuid "
		" WHERE p.name IN ('function', 'tension_protocol', 'conductor_color', "
		" 'conductor_section', 'bus') AND p.value LIKE '%?%' "
		"UNION ALL SELECT 'text', uuid, diagram_uuid, pos, text, '' FROM independent_text "
		" WHERE text LIKE '%?%') "
		"ORDER BY (SELECT pos FROM diagram WHERE uuid = diagram), pos, item"));
	FolioTexts folios(project);
	QSet<QString> seen;
	while (query.next()) {
		const QString text = query.value(4).toString();
		if (!MacroLabels::holdsPrompt(text)) continue;
		const QString kind = query.value(0).toString();
		const QString item = query.value(1).toString();
			// One finding for each item, whatever number of its texts ask
		if (seen.contains(item)) continue;
		seen.insert(item);
		const QString shown = text.simplified();
		const QString label = query.value(5).toString().trimmed();
		Finding finding;
		if (kind == QLatin1String("element"))
			//: %1 is the symbol's label, %2 the text that still asks, such as "-K?"
			finding.text = label.isEmpty() ? tr("Unanswered: %1").arg(shown)
										   : tr("%1: unanswered %2").arg(label, shown);
		else if (kind == QLatin1String("wire"))
			//: %1 is the wire's text that still asks, such as "?wire"
			finding.text = tr("Wire: unanswered %1").arg(shown);
		else
			//: %1 is the folio text that still asks
			finding.text = tr("Text: unanswered %1").arg(shown);
		Place place;
		place.text = kind == QLatin1String("wire") ? tr("Wire") : (label.isEmpty() ? shown : label);
		place.diagram = QUuid(query.value(2).toString());
		place.folio = folios(place.diagram);
		place.cell = query.value(3).toString();
		if (kind == QLatin1String("element")) place.element = QUuid(item);
		else if (kind == QLatin1String("wire")) place.wires = {QUuid(item)};
		else place.drawing = QUuid(item);
		finding.places << place;
		result.findings << finding;
	}
	return result;
}

namespace {
	/// What a wire is called in a finding: its number, else "Wire"
	QString wireName(Conductor *conductor)
	{
		const QString text = conductor->properties().text.trimmed();
		return text.isEmpty() ? ProjectCheck::tr("Wire") : text;
	}

	/// The finding that says a folio has more findings than are listed
	ProjectCheck::Finding notListed(QETProject *project, Diagram *diagram, int omitted)
	{
		ProjectCheck::Finding finding;
		const QString folio = folioText(project, diagram);
		//: %1 is the number of findings left out, %2 the folio ("3 - Power")
		finding.text = ProjectCheck::tr("%1 more on folio %2 are not listed")
					   .arg(omitted).arg(folio);
		ProjectCheck::Place place;
		place.text = folio;
		place.folio = folio;
		finding.places << place;
		return finding;
	}

	QString millimetres(qreal px, qreal px_per_mm, int decimals = 1)
	{
		return QString::number(QetUnits::pxToMm(px, px_per_mm), 'f',
							   decimals);
	}

		/// 1 M or 2 M in mm, such as "2.5", of the module M of the project
	QString modulesMillimetres(const QETProject *project, int modules)
	{
		return QString::number(modules * project->moduleMm(), 'f', 1);
	}
}

/**
	@brief ProjectCheck::conductorClearance
	IEC 61082-1 7.1.3.4 (ClearanceCheck::clearances()), folio by folio: wires
	run side by side at less than 1 M, or less than 2 M (twice the
	height of the text if more) with a text between them. Reads the
	built folios.
*/
ProjectCheck::Result ProjectCheck::conductorClearance(QETProject *project)
{
	Result result;
	result.kind = Kind::ConductorClearance;
	for (Diagram *diagram : project->diagrams()) {
		int omitted = 0;
		for (const auto &found : ClearanceCheck::clearances(diagram, &omitted)) {
			Finding finding;
			const QString first = wireName(found.first);
			const QString second = wireName(found.second);
				//Two equal numbers say nothing: a hundredth tells them apart
			const qreal per_mm = project->pxPerMm();
			const int decimals = millimetres(found.distance, per_mm)
				== millimetres(found.required, per_mm) ? 2 : 1;
			finding.text = found.byTextHeight
				//: %1 and %2 are the wires' numbers, %3 the distance in mm, such as "5.5", %4 twice the height of the text between them in mm, such as "6.0"
				? tr("%1 and %2 are %3 mm apart with a text between them, less than twice its height (%4 mm)")
				  .arg(first, second,
					   millimetres(found.distance, per_mm, decimals),
					   millimetres(found.required, per_mm, decimals))
				: found.text
				//: %1 and %2 are the wires' numbers, %3 the distance in mm, such as "2.5", %4 two modules M in mm, such as "5.0"
				? tr("%1 and %2 are %3 mm apart with a text between them, less than 2 M (%4 mm)")
				  .arg(first, second, millimetres(found.distance, project->pxPerMm()),
					   modulesMillimetres(project, 2))
				//: %1 and %2 are the wires' numbers, %3 the distance in mm, such as "1.5", %4 one module M in mm, such as "2.5"
				: tr("%1 and %2 are %3 mm apart, less than 1 M (%4 mm)")
				  .arg(first, second, millimetres(found.distance, project->pxPerMm()),
					   modulesMillimetres(project, 1));
			finding.places << itemPlace(project, found.first, first)
						   << itemPlace(project, found.second, second);
			result.findings << finding;
		}
		if (omitted > 0) result.findings << notListed(project, diagram, omitted);
	}
	return result;
}

/**
	@brief ProjectCheck::textOnLines
	IEC 61082-1 7.1.3.5 (ClearanceCheck::textsOnLines()), folio by folio: a
	wire's text or a free text over a wire other than its own. Reads the
	built folios.
*/
ProjectCheck::Result ProjectCheck::textOnLines(QETProject *project)
{
	Result result;
	result.kind = Kind::TextOnLines;
	for (Diagram *diagram : project->diagrams()) {
		int omitted = 0;
		for (const auto &found : ClearanceCheck::textsOnLines(diagram, &omitted)) {
			Finding finding;
			const QString text = found.text->toPlainText().simplified();
			const QString wire = wireName(found.conductor);
			//: %1 is the text, %2 the wire's number
			finding.text = tr("Text \"%1\" crosses %2").arg(text, wire);
			finding.places << itemPlace(project, found.text, text)
						   << itemPlace(project, found.conductor, wire);
				// The text and the potential it crosses (by its wire with
				// the lowest uuid, which may be on another folio): a text
				// over two potentials is two findings
			const QString crossed = found.potential->uuid().toString(QUuid::WithoutBraces);
			if (auto *own = qobject_cast<ConductorTextItem *>(found.text)) {
				if (own->parentConductor())
					finding.ids << QStringLiteral("x:%1/%2").arg(
						own->parentConductor()->uuid().toString(QUuid::WithoutBraces),
						crossed);
			}
			else if (auto *free = qobject_cast<IndependentTextItem *>(found.text))
				finding.ids << QStringLiteral("x:%1/%2").arg(
					free->uuid().toString(QUuid::WithoutBraces), crossed);
				// The wire under the text, in the places, is the first met
				// of the potential, which a sweep in another order or a
				// moved wire changes: the id does not depend on it
			finding.ids_only = !finding.ids.isEmpty();
			result.findings << finding;
		}
		if (omitted > 0) result.findings << notListed(project, diagram, omitted);
	}
	return result;
}

namespace {
		/// How far a width may be from one of the series and still be it, in mm
	constexpr qreal lineWidthToleranceMm = 0.01;

		/// A wire or a sheet shape and the width of its line, in mm
	struct DrawnWidth
	{
		QGraphicsObject *item;
		bool wire;
		qreal mm;
		int group = 0;
	};

		/// The widths of a folio that are one: sorted, each within the
		/// tolerance of the one before it joins its group, so the groups
		/// do not depend on the order of the items. The group of each
		/// item is set; returns the mean of each group, thin to thick.
	QList<qreal> groupWidths(QList<DrawnWidth> &drawn)
	{
		QList<qreal> sorted;
		for (const DrawnWidth &width : drawn)
			sorted << width.mm;
		std::sort(sorted.begin(), sorted.end());
		QList<qreal> first, last, sum;
		QList<int> count;
		for (qreal mm : sorted) {
			if (!last.isEmpty() && mm - last.last() <= lineWidthToleranceMm) {
				last.last() = mm;
				sum.last() += mm;
				++count.last();
			} else {
				first << mm;
				last << mm;
				sum << mm;
				count << 1;
			}
		}
		QList<qreal> means;
		for (int i = 0; i < sum.size(); ++i)
			means << sum.at(i) / count.at(i);
		for (DrawnWidth &width : drawn)
			for (int i = 0; i < first.size(); ++i)
				if (width.mm >= first.at(i) && width.mm <= last.at(i))
					width.group = i;
		return means;
	}

		/// Whether the shape is on the printed drawing: visible, on a layer
		/// that is shown and printed, and not a surface or duct of a
		/// cabinet layout, which are drawn to the cabinet's own size
	bool shownOnPrint(const QETProject *project, const QetShapeItem *shape)
	{
		if (!shape->isVisible() || ShownKinds::isHidden(shape))
			return false;
		const QString layer = shape->layer();
		if (!project->drawingLayers().isVisible(layer)
				|| !project->drawingLayers().isPrintable(layer))
			return false;
		const PanelData::Role role = shape->panelData().role;
		return role != PanelData::Surface && role != PanelData::Duct;
	}
}

/**
	@brief ProjectCheck::lineWidths
	ISO 128-20, folio by folio, over the wires and the sheet shapes of a
	project drawn to scale: a width that is not in the series, and two
	widths in use on a folio that are too close (a thick line must be at
	least twice a thin one: two steps of the series, which goes up by about
	1.4 each, or 2:1 when one of them is off it). The widths of symbols are
	not looked at, nor are shapes the printed drawing does not show. A wire
	is taken at the width it is drawn at (Conductor::drawnWidth()).
	Nothing is changed. A project in px has no widths in mm: no findings.
	Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::lineWidths(QETProject *project)
{
	Result result;
	result.kind = Kind::LineWidths;
	if (project->scale() != QETProject::Scale::Mm)
		return result;
	const qreal px_per_mm = project->pxPerMm();
	const QList<qreal> series = QetUnits::isoLineSeriesMm();
		//The place of a width in the series, -1 when it is none of them
	auto seriesIndex = [&series](qreal mm) {
		for (int i = 0; i < series.size(); ++i)
			if (qAbs(mm - series.at(i)) <= lineWidthToleranceMm)
				return i;
		return -1;
	};
	auto text = [](qreal mm) { return QString::number(mm, 'f', 2); };

	for (Diagram *diagram : project->diagrams()) {
		QList<DrawnWidth> drawn;
		for (Conductor *conductor : diagram->conductors()) {
			const qreal mm = QetUnits::pxToMm(conductor->drawnWidth(), px_per_mm);
			if (mm > 0)
				drawn << DrawnWidth{conductor, true, mm};
		}
		for (QGraphicsItem *item : diagram->items()) {
			auto *shape = qgraphicsitem_cast<QetShapeItem *>(item);
			if (!shape || shape->pen().style() == Qt::NoPen
					|| !shownOnPrint(project, shape))
				continue;
			const qreal mm = QetUnits::pxToMm(shape->pen().widthF(), px_per_mm);
			if (mm > 0)
				drawn << DrawnWidth{shape, false, mm};
		}
		if (drawn.isEmpty())
			continue;
		const QList<qreal> groups = groupWidths(drawn);

			//Not in the series: one finding for each kind of item and
			//width, the items in its places
		QHash<QString, int> found;
		for (const DrawnWidth &width : drawn) {
			const qreal mm = groups.at(width.group);
			if (seriesIndex(mm) >= 0)
				continue;
			const QString key = QStringLiteral("%1/%2").arg(width.wire).arg(width.group);
			if (!found.contains(key)) {
				found.insert(key, result.findings.size());
				Finding finding;
				finding.text = width.wire
					//: %1 is a width in mm, such as "0.30"
					? tr("Wire width %1 mm is not an ISO 128-20 width").arg(text(mm))
					//: %1 is a width in mm, such as "0.30"
					: tr("Shape width %1 mm is not an ISO 128-20 width").arg(text(mm));
				result.findings << finding;
			}
			const QString name = width.wire
				? wireName(static_cast<Conductor *>(width.item)) : tr("Shape");
			result.findings[found.value(key)].places << itemPlace(project, width.item, name);
		}

			//Two widths too close: the closest pair of the folio. Two in
			//the series are two steps apart at least; otherwise 2:1
		int thin = -1;
		qreal closest = 0;
		for (int i = 1; i < groups.size(); ++i) {
			const qreal ratio = groups.at(i) / groups.at(i - 1);
			const int low = seriesIndex(groups.at(i - 1));
			const int high = seriesIndex(groups.at(i));
			const bool apart = low >= 0 && high >= 0
				? high - low >= 2 : ratio >= 2 - 1e-6;
			if (!apart && (thin < 0 || ratio < closest)) {
				thin = i - 1;
				closest = ratio;
			}
		}
		if (thin >= 0) {
			Finding finding;
			//: %1 and %2 are widths in mm, such as "0.25" and "0.35"
			finding.text = tr("Line widths %1 mm and %2 mm: thick lines must be at least twice thin ones (ISO 128-20)")
				.arg(text(groups.at(thin)), text(groups.at(thin + 1)));
			for (const DrawnWidth &width : drawn) {
				if (width.group == thin || width.group == thin + 1) {
					const QString name = width.wire
						? wireName(static_cast<Conductor *>(width.item)) : tr("Shape");
					finding.places << itemPlace(project, width.item, name);
				}
			}
			result.findings << finding;
		}
	}
	return result;
}

/**
	@brief ProjectCheck::designationSide
	IEC 61082-1 7.1.6.1 (DesignationSide::misplaced()), folio by folio: a
	symbol on a vertical line whose designation stands to its right, or on
	a horizontal line below it. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::designationSide(QETProject *project)
{
	Result result;
	result.kind = Kind::DesignationSide;
	for (Diagram *diagram : project->diagrams()) {
		for (Element *element : diagram->elements()) {
			const DesignationSide::Line line = DesignationSide::misplaced(element);
			if (line == DesignationSide::Line::None) continue;
			const bool vertical = line == DesignationSide::Line::Vertical;
				// The label, else what the designation shows: one written
				// with %{structure_id} only has no label of its own
			QString label = element->actualLabel().trimmed();
			for (const auto *text : DesignationSide::designationTexts(element)) {
				if (!label.isEmpty()) break;
				label = text->toPlainText().simplified();
			}
			Finding finding;
			finding.text = vertical
				//: %1 is the symbol's label
				? tr("%1: designation to the right of a symbol on a vertical line").arg(label)
				//: %1 is the symbol's label
				: tr("%1: designation below a symbol on a horizontal line").arg(label);
			finding.places << itemPlace(project, element, label);
			result.findings << finding;
		}
	}
	return result;
}

/**
	@brief ProjectCheck::plcLooseEnds
	The loose ends of the PLC cards (IEC 61082-1 7.4.7), folio by folio:
	an entry of a card's I/O table no channel symbol is linked to, and a
	PLC channel symbol linked to no card. Reads the built folios: the
	panel builds them all before it runs.
*/
ProjectCheck::Result ProjectCheck::plcLooseEnds(QETProject *project)
{
	Result result;
	result.kind = Kind::PlcLooseEnds;
	for (Diagram *diagram : project->diagrams()) {
		for (Element *element : diagram->elements()) {
			const Element::kind link = element->linkType();
			if (link != Element::Master && link != Element::Slave) continue;
			const ElementData data = element->elementData();
			if (link == Element::Master
				&& data.m_master_type == ElementData::PLC) {
				const QString label = element->actualLabel().trimmed();
				const QString name = label.isEmpty() ? element->name() : label;
				const auto ios = data.plcMasterData().ios;
				QHash<QString, int> addresses;
				for (const auto &io : ios)
					++addresses[io.address.trimmed()];
				for (int i = 0 ; i < ios.size() ; ++i) {
					if (element->linkedSlaveForIo(i)) continue;
					const auto &io = ios.at(i);
					const QString what = QStringList({io.address, io.functionText})
							.join(QLatin1Char(' ')).simplified();
					Finding finding;
					finding.text = what.isEmpty()
						//: %1 is the card's label, or its name; %2 the
						//: number of the entry
						? tr("%1, entry %2: no channel symbol")
							.arg(name, QString::number(i + 1))
						//: %1 is the card's label, or its name; %2 the
						//: number of the entry, %3 its address and function
						: tr("%1, entry %2 (%3): no channel symbol")
							.arg(name, QString::number(i + 1), what);
					finding.places << itemPlace(project, element, name);
						// Known by its address, which stays when entries
						// are added or moved; by its place without one,
						// or when another entry of the card has the same
						// (accepting one must not accept the other). A
						// positional id is lost when rows are added above
						// it; its prefix differs so that it never equals
						// the id of an entry known by an address
					const QString address = io.address.trimmed();
					finding.ids << (address.isEmpty() || addresses.value(address) > 1
						? QStringLiteral("iopos:%1#%2").arg(address).arg(i)
						: QStringLiteral("io:") + address);
					result.findings << finding;
				}
			}
			else if (link == Element::Slave
					 && data.m_slave_type == ElementData::PLCSlave
					 && element->linkedElements().isEmpty()) {
				const QString label = element->actualLabel().trimmed();
				const QString name = label.isEmpty() ? element->name() : label;
				Finding finding;
				//: %1 is the symbol's label, or its name
				finding.text = tr("%1: PLC channel symbol linked to no card").arg(name);
				finding.places << itemPlace(project, element, name);
				result.findings << finding;
			}
		}
	}
	return result;
}

/**
	@brief ProjectCheck::contactDirection
	IEC 61082-1 7.4.4.4 (ContactDirection::misplaced()), folio by folio:
	a contact operating from right to left on a vertical line, or from
	top to bottom on a horizontal one. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::contactDirection(QETProject *project)
{
	Result result;
	result.kind = Kind::ContactDirection;
	for (Diagram *diagram : project->diagrams()) {
		for (Element *element : diagram->elements()) {
			if (element->linkType() != Element::Slave) continue;
			const QPoint step = ContactDirection::operatesTo(element);
			if (!ContactDirection::wrongWay(step)) continue;
			const bool vertical_line = step.x() != 0;
				// A contact shows its coil's label: named by it
			QString label = element->actualLabel().trimmed();
			const QList<Element *> coils = element->linkedElements();
			if (label.isEmpty() && !coils.isEmpty() && coils.first())
				label = coils.first()->actualLabel().trimmed();
			const QString name = label.isEmpty() ? element->name() : label;
			Finding finding;
			finding.text = vertical_line
				//: %1 is the contact's label, or its name
				? tr("%1: contact operating from right to left on a vertical line")
					.arg(name)
				//: %1 is the contact's label, or its name
				: tr("%1: contact operating downwards on a horizontal line")
					.arg(name);
			finding.places << itemPlace(project, element, name);
			result.findings << finding;
		}
	}
	return result;
}
