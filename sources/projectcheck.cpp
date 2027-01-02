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
#include "projectcheck/circuitcheck.h"
#include "projectcheck/clearancecheck.h"
#include "ElementsCollection/elementslocation.h"
#include "materiallist/partplacement.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "cable/cable.h"
#include "cable/cablecoreroles.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetgraphicsitem/terminalelement.h"
#include "shownkinds.h"
#include "panel/paneldata.h"
#include "panel/panellayout.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetinformation.h"
#include "qetunits.h"
#include "projectcheck/contactdirection.h"
#include "projectcheck/designationside.h"
#include "projectcheck/titleblockcheck.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "ui/openwireendsdialog.h"
#include "utils/qetsettings.h"
#include "wiringrules.h"

#include <QHash>
#include <QMap>
#include <QSet>
#include <algorithm>
#include <QMetaEnum>
#include <QRegularExpression>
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
			Kind::DesignationSide, Kind::ContactDirection, Kind::PlcLooseEnds,
			Kind::UnlinkedContacts, Kind::UnlabelledDevices, Kind::PlcChannels,
			Kind::LooseTerminals, Kind::ClampingPoints,
			Kind::CableTargets, Kind::UnconnectedTerminals,
			Kind::ControlCircuit, Kind::WireProtection, Kind::ResidualCurrent,
			Kind::CableCoreColors, Kind::SeveralNumbers,
			Kind::PlcAddressTwice, Kind::TitleFieldsEmpty,
			Kind::TitleFieldsDiffer, Kind::EmptyFolios,
			Kind::MotorCircuits,
			Kind::FolioNumbers};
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
		case Kind::UnlinkedContacts: return tr("Contacts without their device");
		case Kind::UnlabelledDevices: return tr("Devices without a label");
		case Kind::PlcChannels: return tr("PLC channels without an address");
		case Kind::LooseTerminals: return tr("Terminals in no terminal strip");
		case Kind::ClampingPoints: return tr("Clamping points of terminal blocks");
		case Kind::CableTargets: return tr("Cables without a target");
		case Kind::UnconnectedTerminals: return tr("Unconnected terminals");
		case Kind::ControlCircuit: return tr("Interlocks and self-holding");
		case Kind::WireProtection: return tr("Wires too thin for their protection");
		case Kind::ResidualCurrent: return tr("Residual current devices");
		case Kind::CableCoreColors: return tr("Cable core colors");
		case Kind::SeveralNumbers: return tr("Potentials with several wire numbers");
		case Kind::PlcAddressTwice: return tr("PLC addresses used twice");
		case Kind::TitleFieldsEmpty: return tr("Empty title block fields");
		case Kind::TitleFieldsDiffer: return tr("Title block fields that differ");
		case Kind::EmptyFolios: return tr("Empty folios");
		case Kind::MotorCircuits: return tr("Motors without protection or control");
		case Kind::FolioNumbers: return tr("Folio numbers used twice");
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
			return tr("Project > Check > Find duplicate signals and components... has the options of this check.");
		case Kind::PotentialTypes:
			return tr("Wires of different potential types joined on one potential. "
					  "Project > Check > Check potential types... lists them too.");
		case Kind::OpenWireEnds:
			return tr("Wires that run to an unlinked folio report, into a junction "
					  "on one side only, or reach one symbol terminal. "
					  "Project > Check > Check open wire ends... lists them too.");
		case Kind::UnwiredSymbols:
			return tr("Symbols none of whose terminals has a wire. Folio reports "
					  "are never listed; Options chooses what else is left out.");
		case Kind::TerminalBranches:
			return tr("Junctions with three wires or more, and no chain set in their "
					  "symbol, on a wire between two terminal strip terminals. A wire "
					  "cannot be split between two terminals: make the branch on a terminal.");
		case Kind::DeviceTypes:
			return QetSettings::checkPartsFitDeviceTypes()
				? tr("Devices not drawn the way their device type says, and those with "
					 "a part number the materials lists give another device type. "
					 "Project > Check > Check device types... can place the missing parts.")
				: tr("Devices not drawn the way their device type says. "
					 "Project > Check > Check device types... can place the missing parts.");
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
					  "reports, junctions, symbols set to be left out of the bill of "
					  "materials and the contacts a device type brings with its part "
					  "are not listed.");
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
		case Kind::UnlinkedContacts:
			return tr("Contacts linked to no coil or main function: their "
					  "cross-reference is missing. The contacts Device types already "
					  "lists are left out, and PLC channels, which PLC channels lists.");
		case Kind::UnlabelledDevices:
			return tr("Main functions (coils, protective devices, PLC cards...) with no "
					  "label: no contact can point to them, and no list can name them.");
		case Kind::PlcChannels:
			return tr("PLC channels linked to a card but to none of its channels, and "
					  "channels of a card that are used but have no address.");
		case Kind::LooseTerminals:
			return tr("Strip terminals which are in no terminal strip: the terminal "
					  "strip editor and its lists leave them out.");
		case Kind::ClampingPoints:
			return tr("Terminal blocks drawn by several symbols, or whose symbol has "
					  "Clamping points filled in: a clamping point wired in more than "
					  "one place, one the form of the block does not have, and joined "
					  "symbols with a different type, function or form. A symbol "
					  "without Clamping points has its points from 1 on. Off until it "
					  "is switched on in Project properties.");
		case Kind::CableTargets:
			return tr("Cables with no label, with no core on a wire, with a core on a "
					  "wire that no longer exists, or with a core ending at a symbol "
					  "with no label.");
		case Kind::UnconnectedTerminals:
			return tr("Terminals left free on a symbol that has wires, and strip terminals "
					  "wired on one side only. A spare contact is often free on purpose: "
					  "off until it is switched on in Project properties.");
		case Kind::ControlCircuit:
			return tr("The control circuit read as a graph of its potentials. Contactors "
					  "whose main contacts short-circuit the supply when both are closed "
					  "(reversing, star-delta) must be interlocked by normally closed "
					  "contacts of each other (IEC 60204-1, 9.3.4); a self-holding contact "
					  "needs a contact that can switch it off; a circuit needs a stable "
					  "state. The supply is found from the functions of the wires "
					  "(L+, M, N...) or from the protective devices in front.");
		case Kind::WireProtection:
			return tr("Wires behind a protective device whose rated current In is above "
					  "the current-carrying capacity Iz of the wire (IEC 60364-4-43, "
					  "433.1). Iz is taken for PVC insulated copper, single cores in a "
					  "duct (reference method B1), three loaded conductors, 40 °C: "
					  "IEC 60364-5-52 table B.52.4 times 0.87 of table B.52.14. In is the "
					  "current rating of the device, else read from its designation "
					  "(C16, 10 A). Off until it is switched on in Project properties: "
					  "another installation method gives another Iz.");
		case Kind::ResidualCurrent:
			return tr("Residual current devices in series that are not selective (the one "
					  "in front must be of type S, with at least three times the rated "
					  "residual current of the other), and socket-outlets with no RCD of "
					  "at most 30 mA in front (IEC 60364-4-41, 411.3.3). Read from the "
					  "names and texts of the symbols. Off until it is switched on in "
					  "Project properties: a machine or an installation for skilled "
					  "persons may need no such protection.");
		case Kind::CableCoreColors:
			return tr("Cable cores on the wrong wire: a protective wire (PE, PEN) on a core "
					  "that is not green-yellow, or a green-yellow core on a wire that is "
					  "something else (IEC 60445). What a wire is comes from its potential "
					  "type, its function or a text such as PE or N; a wire that says "
					  "nothing is not checked. Off until it is switched on in Project "
					  "properties.");
		case Kind::SeveralNumbers:
			return tr("Wires joined on one potential that carry different numbers, such "
					  "as 101 and 102: two signals joined by mistake, or a number not "
					  "changed everywhere. Wires with no number are not listed. Off "
					  "until it is switched on in Project properties.");
		case Kind::PlcAddressTwice:
			return tr("One address, such as I0.0, given to several channels of the PLC "
					  "cards. An address with no digit, such as SPARE, is left out. Two PLCs that each have an I0.0 are listed too, unless "
					  "each is in its own plant and the option \"Duplicates: a wire "
					  "number is unique within its plant (=)\" is on. Off until it is "
					  "switched on in Project properties.");
		case Kind::TitleFieldsEmpty:
			return tr("Fields the title block of a folio shows and that have no "
					  "value, such as the author. Which fields must be filled in "
					  "is chosen in Project properties; the revision rows are "
					  "left out until ticked there. Off until it is switched on "
					  "there.");
		case Kind::TitleFieldsDiffer:
			return tr("Title block fields that should say the same on every folio "
					  "and do not, such as the author. Which fields is chosen in "
					  "Project properties. Off until it is switched on there.");
		case Kind::EmptyFolios:
			return tr("Folios with no symbol, wire, text, shape, picture or table. "
					  "Off until it is switched on in Project properties.");
		case Kind::MotorCircuits:
			return tr("Motors with no fuse or circuit-breaker between them and the "
					  "supply, or with nothing to switch them: no contactor, no drive "
					  "and no switch of their own. The latter is only a notice, "
					  "whatever protects the motor. The wires "
					  "are followed through strip terminals and linked folio reports. "
					  "Read from the names of the symbols and their folder in the "
					  "collection. Off until it is switched on in Project properties.");
		case Kind::FolioNumbers:
			return tr("Several folios of one plant (=) with the same number in "
					  "their title blocks, even in different locations. Folios "
					  "with no number are not listed. Off until it is switched "
					  "on in Project properties, or for every project in the "
					  "settings.");
	}
	return QString();
}

bool ProjectCheck::onlyForScale(Kind kind)
{
	return kind == Kind::ConductorClearance || kind == Kind::TextOnLines
		|| kind == Kind::LineWidths;
}

/**
	@brief ProjectCheck::severity
	No default: a new check has to choose.
*/
ProjectCheck::Severity ProjectCheck::severity(Kind kind)
{
	switch (kind) {
		case Kind::DuplicateLabels:
		case Kind::PotentialTypes:
		case Kind::WireInTwoCables:
		case Kind::ControlCircuit:
		case Kind::WireProtection:
		case Kind::ResidualCurrent:
		case Kind::PlcAddressTwice:
		case Kind::MotorCircuits:
			return Severity::Error;
		case Kind::OpenWireEnds:
		case Kind::UnwiredSymbols:
		case Kind::TerminalBranches:
		case Kind::DeviceTypes:
		case Kind::WiresPerTerminal:
		case Kind::TerminalNames:
		case Kind::PlcLooseEnds:
		case Kind::UnlinkedContacts:
		case Kind::UnlabelledDevices:
		case Kind::PlcChannels:
		case Kind::ClampingPoints:
		case Kind::CableTargets:
		case Kind::UnconnectedTerminals:
		case Kind::CableCoreColors:
		case Kind::SeveralNumbers:
			return Severity::Warning;
		case Kind::NoPartNumber:
		case Kind::UnansweredPrompts:
		case Kind::ConductorClearance:
		case Kind::TextOnLines:
		case Kind::LineWidths:
		case Kind::DesignationSide:
		case Kind::ContactDirection:
		case Kind::LooseTerminals:
		case Kind::TitleFieldsEmpty:
		case Kind::TitleFieldsDiffer:
		case Kind::EmptyFolios:
			return Severity::Notice;
	}
	return Severity::Warning;
}

bool ProjectCheck::offByDefault(Kind kind)
{
	return kind == Kind::DesignationSide || kind == Kind::ContactDirection
			|| kind == Kind::ClampingPoints
			|| kind == Kind::PlcLooseEnds || kind == Kind::UnconnectedTerminals
			|| kind == Kind::WireProtection || kind == Kind::ResidualCurrent
			|| kind == Kind::CableCoreColors || kind == Kind::SeveralNumbers
			|| kind == Kind::PlcAddressTwice || kind == Kind::TitleFieldsEmpty
			|| kind == Kind::TitleFieldsDiffer || kind == Kind::EmptyFolios
			|| kind == Kind::MotorCircuits
			|| (kind == Kind::FolioNumbers
				&& !QetSettings::checkFolioNumbers());
}

ProjectCheck::Place ProjectCheck::itemPlace(QETProject *project, QGraphicsObject *item,
											const QString &text)
{
	return ::itemPlace(project, item, text);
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
		case Kind::UnlinkedContacts: return unlinkedContacts(project);
		case Kind::UnlabelledDevices: return unlabelledDevices(project);
		case Kind::PlcChannels: return plcChannels(project);
		case Kind::LooseTerminals: return looseTerminals(project);
		case Kind::ClampingPoints: return clampingPoints(project);
		case Kind::CableTargets: return cableTargets(project);
		case Kind::UnconnectedTerminals: return unconnectedTerminals(project);
		case Kind::ControlCircuit: return CircuitCheck::controlCircuit(project);
		case Kind::WireProtection: return CircuitCheck::wireProtection(project);
		case Kind::ResidualCurrent: return CircuitCheck::residualCurrent(project);
		case Kind::CableCoreColors: return cableCoreColors(project);
		case Kind::SeveralNumbers: return severalNumbers(project);
		case Kind::PlcAddressTwice: return plcAddressTwice(project);
		case Kind::TitleFieldsEmpty: return TitleBlockCheck::emptyFields(project);
		case Kind::TitleFieldsDiffer: return TitleBlockCheck::differentFields(project);
		case Kind::EmptyFolios: return TitleBlockCheck::emptyFolios(project);
		case Kind::MotorCircuits: return CircuitCheck::motors(project);
		case Kind::FolioNumbers: return TitleBlockCheck::sameNumbers(project);
	}
	return Result();
}

/**
	@brief writtenLabel
	@return the formula of the label of @p item, or @p shown when it has
	none or it is frozen
*/
static QString writtenLabel(QGraphicsObject *item, const QString &shown)
{
	QString formula;
	if (const auto *wire = qobject_cast<Conductor *>(item)) {
		if (!wire->isFreezeLabel()) formula = wire->properties().m_formula;
	} else if (const auto *element = qobject_cast<Element *>(item)) {
		if (!element->isFreezeLabel())
			formula = element->elementInformations()
					  .value(QStringLiteral("formula")).toString();
	}
	return formula.trimmed().isEmpty() ? shown : formula;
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
			//What they share, however it is written and wherever they are
		if (!group.occurrences.isEmpty())
			finding.label = DuplicateLabels::key(group.occurrences.first().label,
												 Qt::CaseInsensitive);
		for (const QString &part : group.parts)
			finding.what << QStringLiteral("part:") + part;
		if (!group.parts.isEmpty())
			//: %1 is the finding above, %2 the part numbers, "A9, B1".
			finding.text = tr("%1 — different part numbers: %2")
						   .arg(finding.text, group.parts.join(QStringLiteral(", ")));
		for (const auto &occurrence : group.occurrences)
			if (occurrence.item) {
				finding.written << DuplicateLabels::key(
					writtenLabel(occurrence.item, occurrence.label),
					Qt::CaseInsensitive);
				finding.places << itemPlace(project, occurrence.item, occurrence.label);
				finding.places.last().thing = occurrence.entity;
			}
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
		finding.what = mismatch.types;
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

namespace
{
		/// The device types the materials lists give each part number, for
		/// a part number in lower case; those without a type are left out
	QHash<QString, QStringList> typesOfParts()
	{
		QHash<QString, QStringList> types;
		for (const MaterialRecord &record : PartPlacement::parts().records) {
			const QString number = record.value(QStringLiteral("manufacturer_reference")).trimmed();
			const QString type = record.value(QStringLiteral("device_type")).trimmed();
			if (!number.isEmpty() && !type.isEmpty()) types[number.toLower()] << type;
		}
		return types;
	}
}

/**
	@brief ProjectCheck::deviceTypes
	DeviceTypeCheck::check(): the devices not drawn the way their type
	says, those with more contacts than it has, and the contacts linked to
	no master. A complete device is not a finding. With
	QetSettings::checkPartsFitDeviceTypes(), also the devices with a part
	number the materials lists give another device type.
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
	const QHash<QString, QStringList> types_of_parts =
			QetSettings::checkPartsFitDeviceTypes() ? typesOfParts()
													: QHash<QString, QStringList>();
	for (const auto &device : devices) {
		QStringList numbers;
		for (const auto &symbol : device.symbols) {
			if (types_of_parts.isEmpty() || !symbol) continue;
			const QString number = symbol->elementInformations()
					.value(QETInformation::ELMT_MANUFACTURER_REF).toString().trimmed();
			const QStringList types = types_of_parts.value(number.toLower());
			if (types.isEmpty() || numbers.contains(number)
				|| types.contains(device.typeName.trimmed(), Qt::CaseInsensitive)) continue;
			numbers << number;
			Finding finding;
			//: %1 is the device, such as "=P1+CP1-K12"; %2 its part number;
			//: %3 the device type of that part, %4 the one the device has
			finding.text = tr("%1: part %2 has the device type %3, the device has %4")
						   .arg(device.designation, number, types.first(), device.typeName);
				//Another finding of the same symbol may be accepted alone
			finding.ids << QStringLiteral("part:") + number;
			finding.places << itemPlace(project, symbol.data(), device.designation);
			result.findings << finding;
		}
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
	one from a project made elsewhere. A pipe or a signal line is no wire.
	Read from the conductor table.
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
		"WITH wires AS (SELECT * FROM conductor WHERE uuid NOT IN ("
		" SELECT conductor_uuid FROM conductor_properties WHERE name = 'medium' AND NOT %1)), "
		"ends AS ("
		" SELECT terminal1_uuid AS tu, terminal1_element_uuid AS eu FROM wires"
		" UNION ALL SELECT terminal2_uuid, terminal2_element_uuid FROM wires) "
		"SELECT e.uuid, e.diagram_uuid, e.pos, e.type, i.label, t.name, t.terminal_index, "
		" COUNT(*) AS wires, ends.tu "
		"FROM ends JOIN element e ON e.uuid = ends.eu "
		"LEFT JOIN terminal t ON t.uuid = ends.tu AND t.element_uuid = ends.eu "
		"LEFT JOIN element_info i ON i.element_uuid = e.uuid "
		"WHERE t.terminal_index IS NOT NULL "
		"GROUP BY ends.eu, ends.tu HAVING COUNT(*) > 1 "
		"ORDER BY (SELECT pos FROM diagram WHERE uuid = e.diagram_uuid), e.pos, i.label")
		.arg(projectDataBase::electricalWireSql(QStringLiteral("value"))));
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
		finding.what << QStringLiteral("wires");
		finding.count = wires;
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
			//The wires of qet_cable_cores, without the rest of that view:
			//it lists every core of every cable, with both ends
		"WITH core AS (SELECT DISTINCT w.value AS wire_uuid, k.cable_uuid, k.designation "
		" FROM cable_value w "
		" JOIN cable_value i ON i.cable_uuid = w.cable_uuid AND i.section = w.section "
		"  AND i.ord = w.ord AND i.name = 'index' "
		" JOIN qet_cables k ON k.cable_uuid = w.cable_uuid "
		"  AND CAST(i.value AS INTEGER) BETWEEN 0 AND k.cores - 1 "
		" WHERE w.section = 'cable/core' AND w.name = 'conductor') "
		"SELECT s.wire_uuid, c.diagram_uuid, c.text, "
		" (SELECT group_concat(designation, ', ') FROM "
		"  (SELECT DISTINCT k.designation FROM core k "
		"   WHERE k.wire_uuid = s.wire_uuid ORDER BY k.designation)) AS cables, "
		" (SELECT group_concat(DISTINCT cable_uuid) FROM core k "
		"   WHERE k.wire_uuid = s.wire_uuid) AS cable_uuids "
		"FROM (SELECT wire_uuid FROM core "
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
		finding.what = query.value(4).toString().split(QLatin1Char(','));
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
	A contact is left out when its device has a part number and a device
	type which draws it: it comes with that part. Without a type, or beyond
	it, it may be a contact block ordered apart (discussion #847). So is another
	symbol of such a device: the lamp of a lit button.

	One finding for the symbols of one label and one kind in one plant and
	location, for the terminals of a strip, and for a device with its
	contacts, which are where it is: each symbol is a place of it. Symbols
	with no label go by their kind alone. They are accepted symbol by symbol:
	one added later to an accepted strip is listed. A project may leave out the linked contacts, and take an article
	number for a part number (CheckSettings).
*/
ProjectCheck::Result ProjectCheck::noPartNumber(QETProject *project)
{
	Result result;
	result.kind = Kind::NoPartNumber;
	using CheckSettings::Option;
	QString skipped;
	if (CheckSettings::value(project, Option::PartNumberSkipContacts))
		skipped += QStringLiteral("AND NOT (e.type = 'slave' AND m.uuid IS NOT NULL) ");
	if (CheckSettings::value(project, Option::PartNumberOrArticle))
		skipped += QStringLiteral("AND TRIM(COALESCE(ei.designation, '')) = '' ");
	QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
		"SELECT e.uuid, e.diagram_uuid, e.pos, e.definition, ei.label, e.type, "
		"m.definition, mi.label, m.uuid, ei.device_type, "
		"TRIM(COALESCE(mi.device_type, '')) <> '' "
		"AND TRIM(COALESCE(mi.manufacturer_reference, '')) <> '' "
		"FROM element e JOIN element_info ei ON ei.element_uuid = e.uuid "
		//The device of a contact, one row even for an odd second link
		"LEFT JOIN element m ON e.type = 'slave' AND m.uuid = ("
		"SELECT l.linked_uuid FROM link l JOIN element d ON d.uuid = l.linked_uuid "
		"WHERE l.element_uuid = e.uuid AND d.type = 'master' ORDER BY l.ord LIMIT 1) "
		"LEFT JOIN element_info mi ON mi.element_uuid = m.uuid "
		"WHERE e.type IN ('simple', 'master', 'slave', 'terminal') "
		"AND TRIM(COALESCE(ei.manufacturer_reference, '')) = '' "
		"AND COALESCE(LOWER(TRIM(ei.exclude_from_bom)), '') NOT IN ('true', '1', 'yes', 'on') "
		//The parts list's junctionFilter(): a terminal-type symbol with no
		//label, designation, manufacturer or EAN is a dot where wires branch
		"AND NOT (e.type = 'terminal' AND IFNULL(ei.label, '') = '' "
		"AND IFNULL(ei.designation, '') = '' AND IFNULL(ei.manufacturer, '') = '' "
		"AND IFNULL(ei.ean, '') = '') %1"
		"ORDER BY (SELECT pos FROM diagram WHERE uuid = e.diagram_uuid), e.pos").arg(skipped));
	QHash<QString, QString> names;
	FolioTexts folios(project);
	const auto accepted = CheckSettings::acceptedFindings(project);
		// Where each symbol is, as its full ID has it: its own plant and
		// location, else its structure box's, else its folio's
	QHash<QString, QString> place_of;
	QSqlQuery devices = project->dataBase()->newQuery(QStringLiteral(
		"SELECT device_uuid, structure_id, label FROM qet_devices"));
	while (devices.next()) {
		QString place = devices.value(1).toString();
		const QString label = devices.value(2).toString();
		if (!label.isEmpty() && place.endsWith(label)) {
			place.chop(label.size());
			if (!label.startsWith(QLatin1Char('-')) && place.endsWith(QLatin1Char('-')))
				place.chop(1);
		}
		place_of.insert(devices.value(0).toString(), place);
	}
	QHash<QString, int> finding_of;
		// The places of one label and kind, and the texts with the place
	QHash<QString, QSet<QString>> places_of;
	QVector<std::pair<QString, QString>> placed;
		//The symbols which come with the part of their device: read when a
		//symbol of a typed device is met, most projects have none
	QSet<QUuid> supplied, beyond;
	bool read = false;
	const auto comes_with_part = [&](const QUuid &symbol, bool contact_of_part) {
		if (!read) {
			read = true;
			for (const auto &device : DeviceTypeCheck::check(project)) {
				bool part = false;
				for (const auto &drawing : device.symbols)
					part = part || (drawing && drawing->linkType() != Element::Slave
							&& !drawing->elementInformations()
								.value(QETInformation::ELMT_MANUFACTURER_REF)
								.toString().trimmed().isEmpty());
				if (!device.known()) continue;
				for (int i = 0 ; i < device.symbols.size() ; ++i) {
					if (!device.symbols.at(i)) continue;
					if (device.drawn.value(i) == DeviceTypeCheck::Beyond)
						beyond << device.symbols.at(i)->uuid();
					else if (part)
						supplied << device.symbols.at(i)->uuid();
				}
			}
		}
			//Of a contactor without a label nothing tells which are beyond
		return contact_of_part ? !beyond.contains(symbol) : supplied.contains(symbol);
	};
	while (query.next()) {
		const QString own = query.value(4).toString().trimmed();
		const bool typed = !query.value(9).toString().trimmed().isEmpty()
				|| query.value(10).toBool();
			//The terminals of a strip are each checked
		if (typed && query.value(5).toString() != QLatin1String("terminal")
				&& comes_with_part(QUuid(query.value(0).toString()), query.value(10).toBool()))
			continue;
			// The contacts of a device go under it
		const bool contact = !query.value(6).toString().isEmpty();
		const QString definition = query.value(contact ? 6 : 3).toString();
		auto name = names.constFind(definition);
		if (name == names.constEnd())
			name = names.insert(definition,
								DeviceTypeCheck::symbolLocation(definition, project).name());
		QString label = contact ? query.value(7).toString().trimmed() : own;
			// The terminals of a strip are one line: "X1:1" and "X1:2"
		if (query.value(5).toString() == QLatin1String("terminal"))
			label = label.section(QLatin1Char(':'), 0, 0);
		const QString place = label.isEmpty()
			? QString() : place_of.value(query.value(contact ? 8 : 0).toString());
		Finding one;
		one.each_place = true;
		one.text = label.isEmpty()
			? name.value()
			//: %1 is the symbol's label, %2 its name, such as "QF1: Circuit breaker"
			: tr("%1: %2").arg(label, name.value());
		one.places << symbolPlace(folios, QUuid(query.value(0).toString()),
								  QUuid(query.value(1).toString()),
								  query.value(2).toString(), own);
		const QString device = label + QChar(0x1F) + definition;
		QString key = device + QChar(0x1F) + place;
			// The accepted ones are apart, those of one note together
		const auto note = accepted.constFind(CheckSettings::findingId(result.kind, one));
		if (note != accepted.constEnd()) key += QChar(0x1F) + note.value();
		const auto known = finding_of.constFind(key);
		if (known == finding_of.constEnd()) {
			finding_of.insert(key, int(result.findings.size()));
			result.findings << one;
			places_of[device].insert(place);
			placed.append({device, place.isEmpty() ? one.text
				//: %1 is where a device is, %2 its label, %3 its symbol's name,
				//: such as "=P1+A1-K1: Contactor"
				: tr("%1-%2: %3").arg(place, label.startsWith(QLatin1Char('-'))
									  ? label.mid(1) : label, name.value())});
		} else
			result.findings[known.value()].places << one.places;
	}
	for (int i = 0 ; i < result.findings.size() ; ++i) {
		Finding &finding = result.findings[i];
			// One label in two places: the lines say which is which
		if (places_of.value(placed.at(i).first).size() > 1) finding.text = placed.at(i).second;
		if (finding.places.size() > 1)
			//: %1 is a device or a kind of symbol, such as "X1: Terminal"
			finding.text = tr("%1 (%n symbols)", nullptr, int(finding.places.size()))
						   .arg(finding.text);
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

namespace {
		/// The label a symbol shows, its name when it has none
	QString shownOf(Element *element)
	{
		const QString label = DuplicateLabels::displayedLabel(element).simplified();
		return label.isEmpty() ? element->name() : label;
	}

		/// The folios of the schematic: not those of a cabinet layout
	QList<Diagram *> schematicFolios(QETProject *project)
	{
		QList<Diagram *> folios;
		for (Diagram *diagram : project->diagrams())
			if (PanelLayout::surfaces(diagram).isEmpty()) folios << diagram;
		return folios;
	}

		/// A symbol of the schematic: not a part of a cabinet layout, a
		/// thumbnail or a wire definition
	bool isSchematicSymbol(Element *element)
	{
		const ElementData::Type type = element->elementData().m_type;
		return type != ElementData::Thumbnail && type != ElementData::ConductorDefinition
				&& element->elementInformations()
					.value(QStringLiteral("panel_of")).toString().isEmpty();
	}

		/// The row of the card's IO table @p channel is linked to, -1 if none
	int plcRow(Element *card, Element *channel)
	{
		const int row = card->groupIndexForElement(channel);
		return row >= 0 ? row : channel->groupIndexForElement(card);
	}

		/// The name of the terminal @p index of a symbol, "#2" when it has none
	QString terminalName(Terminal *terminal, int index)
	{
		const QString name = terminal->name().trimmed();
		return name.isEmpty() ? QStringLiteral("#%1").arg(index + 1) : name;
	}
}

/**
	@brief ProjectCheck::unlinkedContacts
	The contacts linked to no master (coil or main function): their
	cross-reference is empty. The contacts DeviceTypeCheck::check()
	already lists, when the project follows device types, are left out,
	and so are the PLC channels: plcLooseEnds() lists those linked to no
	card. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::unlinkedContacts(QETProject *project)
{
	Result result;
	result.kind = Kind::UnlinkedContacts;
	QList<Element *> by_types;
	DeviceTypeCheck::check(project, &by_types);
	const QSet<Element *> listed(by_types.cbegin(), by_types.cend());
	for (Diagram *diagram : schematicFolios(project))
		for (Element *element : diagram->elements()) {
			if (element->linkType() != Element::Slave || !element->isFree()
				|| listed.contains(element) || !isSchematicSymbol(element)
				|| element->elementData().m_slave_type == ElementData::PLCSlave)
				continue;
			const QString shown = shownOf(element);
			Finding finding;
			//: %1 is the contact's label or name
			finding.text = tr("%1: contact linked to no coil or main function").arg(shown);
			finding.places << itemPlace(project, element, shown);
			result.findings << finding;
		}
	return result;
}

/**
	@brief ProjectCheck::unlabelledDevices
	The masters (coils, protective devices, commutators, PLC cards) with no
	label: a contact linked to one shows no reference, and no list can
	name it. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::unlabelledDevices(QETProject *project)
{
	Result result;
	result.kind = Kind::UnlabelledDevices;
	for (Diagram *diagram : schematicFolios(project))
		for (Element *element : diagram->elements()) {
			if (element->linkType() != Element::Master || !isSchematicSymbol(element)) continue;
			if (!DuplicateLabels::displayedLabel(element).trimmed().isEmpty()) continue;
			Finding finding;
			//: %1 is the symbol's name, such as "Coil"
			finding.text = tr("%1: device with no label").arg(element->name());
			finding.places << itemPlace(project, element, element->name());
			result.findings << finding;
		}
	return result;
}

/**
	@brief ProjectCheck::plcChannels
	The PLC channels linked to a card but to none of its channels, the
	linked channels whose row of the card has no address, and the rows of
	a card used by a cross-reference alone (no linked channel) with no
	address. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::plcChannels(QETProject *project)
{
	Result result;
	result.kind = Kind::PlcChannels;
	for (Diagram *diagram : schematicFolios(project))
		for (Element *element : diagram->elements()) {
			if (!isSchematicSymbol(element)) continue;
			const ElementData data = element->elementData();
			const QString shown = shownOf(element);
			if (data.m_type == ElementData::Slave && data.m_slave_type == ElementData::PLCSlave
				&& !element->isFree()) {
				Element *card = element->linkedElements().first();
				const int row = plcRow(card, element);
				const auto ios = card->elementData().plcMasterData().ios;
				Finding finding;
				if (row < 0 || row >= ios.count()) {
					if (ios.isEmpty()) continue;
					//: %1 is the channel, %2 the PLC card
					finding.text = tr("%1: PLC channel linked to %2 but to none of its channels")
								   .arg(shown, shownOf(card));
				} else if (ios.at(row).address.trimmed().isEmpty()) {
					//: %1 is the channel, %2 its row in the card, %3 the card
					finding.text = tr("%1: PLC channel with no address (channel %2 of %3)")
								   .arg(shown, QString::number(row + 1), shownOf(card));
				} else {
					continue;
				}
				finding.places << itemPlace(project, element, shown);
				result.findings << finding;
				continue;
			}
			if (data.m_type != ElementData::Master || data.m_master_type != ElementData::PLC)
				continue;
				// Rows with a linked channel are listed at the channel
			const auto ios = data.plcMasterData().ios;
			QSet<int> linked_rows;
			for (Element *channel : element->linkedElements()) {
				const int row = plcRow(element, channel);
				if (row >= 0) linked_rows << row;
			}
			for (int row = 0 ; row < ios.count() ; ++row) {
				if (ios.at(row).crossRef.trimmed().isEmpty() || linked_rows.contains(row)
					|| !ios.at(row).address.trimmed().isEmpty())
					continue;
				Finding finding;
				//: %1 is the PLC card, %2 the channel's row in it
				finding.text = tr("%1: channel %2 is used but has no address")
							   .arg(shown, QString::number(row + 1));
				finding.places << itemPlace(project, element, shown);
				finding.ids << QStringLiteral("row:%1").arg(row);
				result.findings << finding;
			}
		}
	return result;
}

/**
	@brief ProjectCheck::plcAddressTwice
	The addresses given to more than one channel of the project's PLC
	cards, or of the cards of one plant when the project compares its
	wire numbers plant by plant (an option of the duplicate check). Each is
	shown at its channel symbols, at the card when it has none.

	Compared without letter case, spaces and the % of IEC 61131-3. An
	address with no letter (1.0) does not say what it is of: it is
	compared among the channels of one type only, as the first input and
	the first output are both 1.0. A number of one or two digits (3, DI3)
	is the channel's place on its card, compared within the card. An
	address still to be answered (?) is none, nor is one with no digit
	(SPARE). Plants and labels are compared with the letter case only when
	the project's duplicate check does. A card drawn on several
	folios has its channels once: two drawings of it show one channel
	unless its type or its function differs. A card with no label yet is
	a card of its own. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::plcAddressTwice(QETProject *project)
{
	Result result;
	result.kind = Kind::PlcAddressTwice;
	const bool by_plant = CheckSettings::value(
				project, CheckSettings::Option::DuplicatesSignalsByPlant);
	const bool with_case = CheckSettings::value(
				project, CheckSettings::Option::DuplicatesCaseSensitive);
	const auto compared = [with_case](const QString &text) {
		return with_case ? text : text.toCaseFolded();
	};

	struct Channel {
		QString device;
		int row = 0;   ///< its row in the drawing with the most rows
		int rows = 0;  ///< how many that drawing has
		QString name;  ///< "-A1, channel 3"
		int type = 0;
		QString function;
		QSet<Element *> cards;  ///< the drawings of the card showing it
	};
	struct Use {
		QString address;
		QStringList ids;
		QList<Channel> channels;
		QList<Place> places;
	};
	QStringList order;
	QHash<QString, Use> uses;
	static const QRegularExpression spaces(QStringLiteral("\\s"));
	static const QRegularExpression letter(QStringLiteral("\\p{L}"));
	static const QRegularExpression digit(QStringLiteral("\\d"));
	static const QRegularExpression on_card(
				QStringLiteral("^(?:[DA][IOQ]|IN|OUT|CH)?\\d{1,2}$"));
	for (Diagram *diagram : schematicFolios(project))
		for (Element *card : diagram->elements()) {
			if (!isSchematicSymbol(card)) continue;
			const ElementData data = card->elementData();
			if (data.m_type != ElementData::Master || data.m_master_type != ElementData::PLC)
				continue;
			const auto ios = data.plcMasterData().ios;
			const QString shown = shownOf(card);
			const QString label = DuplicateLabels::identifier(DuplicateLabels::displayedLabel(card));
			const QString device = label.isEmpty() || MacroLabels::holdsPrompt(label)
					? card->uuid().toString()
					: compared(DuplicateLabels::place(card) + QLatin1Char('\x1f') + label);
			QString plant;
			if (by_plant) {
					// "P1" and "=P1" are one plant, ==A1=P1 and ==A2=P1 two
				StructureBoxItem::Place place = StructureBoxItem::placeOf(card);
				place.plant = place.plant.trimmed();
				if (place.plant.isEmpty())   //its own was only spaces
					place.plant = StructureBoxItem::referencePlace(card).plant.trimmed();
				if (!place.plant.isEmpty() && !place.plant.startsWith(QLatin1Char('=')))
					place.plant.prepend(QLatin1Char('='));
				plant = compared(place.plantPart());
			}
			QHash<int, QList<Element *>> symbols;
			for (Element *channel : card->linkedElements())
				symbols[plcRow(card, channel)] << channel;

			for (int row = 0 ; row < ios.count() ; ++row) {
				const auto &io = ios.at(row);
				QString address = io.address.toUpper().remove(spaces);
				if (address.startsWith(QLatin1Char('%'))) address.remove(0, 1);
				if (!address.contains(digit) || MacroLabels::holdsPrompt(address))
					continue;
				const QString type = address.contains(letter)
						? QString() : QString::number(int(io.type));
				const QString key = QStringList({
						plant, type, address,
						address.contains(on_card) ? device : QString()})
						.join(QLatin1Char('\x1f'));
				if (!uses.contains(key)) order << key;
				Use &use = uses[key];
				if (use.address.isEmpty()) {
					use.address = io.address.trimmed();
					use.ids << QStringLiteral("address:%1#%2").arg(address, type);
				}
				//: %1 is the PLC card, %2 the channel's row in it
				const QString name = tr("%1, channel %2").arg(shown, QString::number(row + 1));
				const QString function = io.functionText.simplified();
				auto same = std::find_if(use.channels.begin(), use.channels.end(),
										 [&](const Channel &channel) {
					return channel.device == device && channel.type == int(io.type)
						&& !channel.cards.contains(card)
						&& (function.isEmpty() || channel.function.isEmpty()
							|| channel.function.compare(function, Qt::CaseInsensitive) == 0);
				});
				if (same == use.channels.end()) {
					use.channels << Channel{
							device, row, int(ios.count()), name,
							int(io.type), function, {card}};
				} else {
					same->cards.insert(card);
					const int rows = int(ios.count());
					if (rows > same->rows || (rows == same->rows && row < same->row)) {
						same->row = row;
						same->rows = rows;
					}
					if (same->function.isEmpty()) same->function = function;
				}
				const QList<Element *> drawn = symbols.value(row);
				for (Element *channel : drawn)
					use.places << itemPlace(project, channel, name);
				if (drawn.isEmpty())
					use.places << itemPlace(project, card, name);
			}
		}

	for (const QString &key : std::as_const(order)) {
		const Use use = uses.value(key);
		if (use.channels.size() < 2) continue;
		QStringList names;
		for (const Channel &channel : use.channels) names << channel.name;
		Finding finding;
		//: %1 is the address, such as "I0.0", %2 the channels that have
		//: it, such as "-A1, channel 1; -A2, channel 1"
		finding.text = tr("PLC address %1 is used several times: %2")
					   .arg(use.address, names.join(QStringLiteral("; ")));
		finding.places = use.places;
			// Accepted, it is this address on these channels: one more
			// channel is another finding, a symbol drawn for one is not.
			// The card is its label, whichever drawing is read first; two
			// channels may have both label and row the same: numbered
		finding.ids = use.ids;
		QHash<QString, int> met;
		for (const Channel &channel : use.channels) {
			const QString id = QStringLiteral("channel:%1#%2")
							   .arg(channel.device).arg(channel.row);
			finding.ids << id + QStringLiteral("#%1").arg(++met[id]);
		}
		finding.ids_only = true;
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::looseTerminals
	The strip terminals in no terminal strip, one finding for each strip
	label (X1 of X1:4): the terminal strip editor and its lists leave them
	out. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::looseTerminals(QETProject *project)
{
	Result result;
	result.kind = Kind::LooseTerminals;
	QStringList order;
	QHash<QString, QList<Element *>> by_strip;
	for (Diagram *diagram : schematicFolios(project))
		for (Element *element : diagram->elements()) {
			auto *terminal = qobject_cast<TerminalElement *>(element);
			if (!terminal || !isSchematicSymbol(element)) continue;
			const auto real = terminal->realTerminal();
			if (real && real->parentStrip()) continue;
			const QString strip = DuplicateLabels::displayedLabel(element)
					.trimmed().section(QLatin1Char(':'), 0, 0);
			if (!by_strip.contains(strip)) order << strip;
			by_strip[strip] << element;
		}
	for (const QString &strip : std::as_const(order)) {
		const QList<Element *> terminals = by_strip.value(strip);
		Finding finding;
		finding.text = strip.isEmpty()
			? tr("%n terminal(s) with no label in no terminal strip", nullptr, int(terminals.size()))
			//: %1 is the strip's label, such as "X1"
			: tr("%1: %n terminal(s) in no terminal strip", nullptr, int(terminals.size())).arg(strip);
		for (Element *element : terminals)
			finding.places << itemPlace(project, element, shownOf(element));
		result.findings << finding;
	}
	return result;
}

namespace {
		/// How many clamping points a block of @p form has; 0 when the form
		/// does not say
	int clampingPointsOf(ElementData::TerminalForm form)
	{
		switch (form) {
			case ElementData::TFormFeedThrough2: return 2;
			case ElementData::TFormFeedThrough3: return 3;
			case ElementData::TFormFeedThrough4: return 4;
			default: return 0;
		}
	}
}

/**
	@brief ProjectCheck::clampingPoints
	The levels of terminal blocks which are drawn by several joined symbols,
	or whose symbol names its clamping points (#2136): any other terminal is
	left alone, its pins are its clamping points. Three findings a level can
	have: a clamping point wired in more than one place, clamping points the
	form of the block does not have, and symbols of one level which
	contradict each other. A type, function or form left at its default says
	nothing, so it contradicts nothing. Reads the built folios.
*/
ProjectCheck::Result ProjectCheck::clampingPoints(QETProject *project)
{
	Result result;
	result.kind = Kind::ClampingPoints;

	const auto check = [&](const QVector<QSharedPointer<RealTerminal>> &drawings) {
		QList<Element *> symbols;
		QMap<int, QList<Element *>> wired;   //by clamping point, one per pin
		QMap<int, QList<Element *>> named;   //by clamping point
		QMap<int, QString> types, functions, forms;   //by their number
		for (const auto &drawing : drawings) {
			Element *element = drawing ? drawing->element() : nullptr;
			if (!element) continue;
			symbols << element;
			for (int point : RealTerminal::parseClampingPoints(
					 element->elementInformations()
						 .value(RealTerminal::clampingPointsInfoKey()).toString()))
				named[point] << element;
			for (Terminal *pin : element->terminals())
				if (!pin->conductors().isEmpty())
					wired[RealTerminal::clampingPointOf(pin)] << element;
			if (drawing->type() != ElementData::TTGeneric)
				types.insert(drawing->type(),
							 ElementData::translatedTerminalType(drawing->type()));
			if (drawing->function() != ElementData::TFGeneric)
				functions.insert(drawing->function(),
								 ElementData::translatedTerminalFunction(drawing->function()));
			if (drawing->form() != ElementData::TFormNone)
				forms.insert(drawing->form(),
							 ElementData::translatedTerminalForm(drawing->form()));
		}
		if (symbols.isEmpty() || (symbols.size() < 2 && named.isEmpty())) return;

		const QString shown = shownOf(symbols.first());
		const auto places = [&](const QList<Element *> &elements) {
			QList<Place> list;
			QSet<Element *> seen;
			for (Element *element : elements) {
				if (seen.contains(element)) continue;
				seen << element;
				list << itemPlace(project, element, shownOf(element));
			}
			return list;
		};

		for (auto it = wired.constBegin() ; it != wired.constEnd() ; ++it) {
			if (it.value().size() < 2) continue;
			Finding finding;
			//: %1 is the terminal block, such as "X2:3"; %2 numbers one of its clamping points
			finding.text = tr("%1: clamping point %2 is wired in %n places", nullptr,
							  int(it.value().size()))
						   .arg(shown, QString::number(it.key()));
			finding.places = places(it.value());
				//Accepted, it is this number of wired pins
			finding.ids << QStringLiteral("clamping_point:%1#%2")
						   .arg(it.key()).arg(it.value().size());
			result.findings << finding;
		}

			//A block of several forms has no number of points to hold to
		const int count = forms.size() == 1
				? clampingPointsOf(ElementData::TerminalForm(forms.firstKey())) : 0;
		if (count > 0) {
				//The symbols wired there first, then those naming it
			QMap<int, QList<Element *>> used = wired;
			for (auto it = named.constBegin() ; it != named.constEnd() ; ++it)
				used[it.key()] << it.value();
			for (auto it = used.constBegin() ; it != used.constEnd() ; ++it) {
				const int point = it.key();
				if (point <= count) continue;
				Finding finding;
				//: %1 is the terminal block, such as "X2:3"; %2 numbers a clamping point; %3 is how many the block has; %4 is its form
				finding.text = tr("%1: clamping point %2 is used, the block has %3 (%4)")
							   .arg(shown, QString::number(point),
									QString::number(count), forms.first());
				finding.places = places(it.value());
				finding.ids << QStringLiteral("clamping_point_beyond:%1").arg(point);
				result.findings << finding;
			}
		}

		QStringList differ;
		QString what;   //the same in every language
		for (const auto &[name, values] : {std::make_pair(tr("type"), types),
										   std::make_pair(tr("function"), functions),
										   std::make_pair(tr("form"), forms)}) {
			what += QLatin1Char('#');
			if (values.size() < 2) continue;
			//: %1 is "type", "function" or "form"; %2 lists them
			differ << tr("%1: %2").arg(
				name, QStringList(values.values()).join(QStringLiteral(" / ")));
			for (auto it = values.constBegin() ; it != values.constEnd() ; ++it)
				what += QString::number(it.key()) + QLatin1Char(',');
		}
		if (!differ.isEmpty()) {
			Finding finding;
			//: %1 is the terminal block, such as "X2:3"; %2 says what differs, such as "form: 2-conductor / 4-conductor"
			finding.text = tr("%1: its joined symbols differ (%2)")
						   .arg(shown, differ.join(QStringLiteral(", ")));
			finding.places = places(symbols);
			finding.ids << QStringLiteral("clamping_block_differs") + what;
			result.findings << finding;
		}
	};

	for (TerminalStrip *strip : project->terminalStrip())
		for (const auto &block : strip->physicalTerminal())
			for (const auto &level : block->realTerminals())
				check(QVector<QSharedPointer<RealTerminal>>{level}
					  + block->joinedDrawingsOf(level));
		//Those in no terminal strip are joined to none
	for (Diagram *diagram : schematicFolios(project))
		for (Element *element : diagram->elements()) {
			auto *terminal = qobject_cast<TerminalElement *>(element);
			if (!terminal || !isSchematicSymbol(element)) continue;
			const auto real = terminal->realTerminal();
			if (real && !real->parentStrip()) check({real});
		}
	return result;
}

/**
	@brief ProjectCheck::cableTargets
	The cables with no label, with no core on a wire, with a core on a wire
	no folio holds any more, or with a core ending at a symbol with no
	label (a cable list could not say where it goes). Reads the built
	folios.
*/
ProjectCheck::Result ProjectCheck::cableTargets(QETProject *project)
{
	Result result;
	result.kind = Kind::CableTargets;
	QHash<QUuid, Conductor *> wires;
	for (Diagram *diagram : project->diagrams())
		for (Conductor *wire : diagram->conductors()) wires.insert(wire->uuid(), wire);

	for (Cable *cable : project->cables()) {
		const QString name = cable->designation().trimmed();
		const QString shown = name.isEmpty() ? cable->type() : name;
		const QList<CableCore> cores = cable->usedCores();
		QList<Place> places;
		for (const CableCore &core : cores)
			if (Conductor *wire = wires.value(core.conductor)) {
				const QString number = wire->properties().text.trimmed();
				places << itemPlace(project, wire, number.isEmpty()
									? tr("Wire") : tr("Wire %1").arg(number));
			}
		if (places.isEmpty())
			for (const CablePartData &part : cable->parts()) {
				Diagram *diagram = project->diagramByUuid(part.diagram);
				if (!diagram) continue;
				Place place;
				place.text = shown;
				place.folio = folioText(project, diagram);
				places << place;
				break;
			}
			// One cable may have several findings: each its own id
		const auto add = [&](const char *what, const QString &text) {
			Finding finding;
			finding.text = text;
			finding.places = places;
			finding.ids << QStringLiteral("cable:%1:%2")
						   .arg(cable->uuid().toString(QUuid::WithoutBraces), QLatin1String(what));
			result.findings << finding;
		};
		if (name.isEmpty())
			//: %1 is the cable's type
			add("label", tr("%1: cable with no label").arg(shown));
		if (cores.isEmpty()) {
			//: %1 is the cable
			add("cores", tr("%1: none of its %n core(s) is on a wire", nullptr, cable->coreCount()).arg(shown));
			continue;
		}
		QStringList gone, unlabelled;
		for (const CableCore &core : cores) {
			const QString color = cable->colorOfCore(core.core);
			const QString core_name = color.isEmpty()
				? QString::number(core.core + 1)
				: QStringLiteral("%1 (%2)").arg(core.core + 1).arg(color);
			Conductor *wire = wires.value(core.conductor);
			if (!wire) {
				gone << core_name;
				continue;
			}
			for (Terminal *end : {wire->terminal1, wire->terminal2}) {
				Element *element = end ? end->parentElement() : nullptr;
				if (!element || (element->linkType() & Element::AllReport)) continue;
				if (DuplicateLabels::displayedLabel(element).trimmed().isEmpty()) {
					unlabelled << core_name;
					break;
				}
			}
		}
		if (!gone.isEmpty())
			//: %1 is the cable, %2 its cores, such as "1 (BK), 2 (BU)"
			add("gone", tr("%1: core(s) %2 on a wire that no longer exists")
				.arg(shown, gone.join(QStringLiteral(", "))));
		if (!unlabelled.isEmpty())
			//: %1 is the cable, %2 its cores, such as "1 (BK), 2 (BU)"
			add("unlabelled", tr("%1: core(s) %2 end at a symbol with no label")
				.arg(shown, unlabelled.join(QStringLiteral(", "))));
	}
	return result;
}

/**
	@brief ProjectCheck::cableCoreColors
	The cores of a cable on the wrong wire (#2043): a protective wire on
	a core that is not green-yellow, or a green-yellow core on a wire
	known to be something else (CableCoreRoles::mismatch()). Reads the
	built folios: a core's own colour is gone, what the wire is comes
	from its potential type, function or text.
*/
ProjectCheck::Result ProjectCheck::cableCoreColors(QETProject *project)
{
	Result result;
	result.kind = Kind::CableCoreColors;
	QHash<QUuid, Conductor *> wires;
	for (Diagram *diagram : project->diagrams())
		for (Conductor *wire : diagram->conductors()) wires.insert(wire->uuid(), wire);

	for (Cable *cable : project->cables()) {
		const QString name = cable->designation().trimmed();
		const QString shown = name.isEmpty() ? cable->type() : name;
		bool has_protective = false;
		for (const QString &colour : cable->coreColors())
			has_protective = has_protective || CableCoreRoles::isProtectiveColour(colour);
		for (const CableCore &core : cable->usedCores()) {
			Conductor *wire = wires.value(core.conductor);
			if (!wire) continue;
			const QString colour = cable->colorOfCore(core.core);
			const QString why = CableCoreRoles::mismatch(colour, has_protective,
														 CableCoreRoles::properties(wire));
			if (why.isEmpty()) continue;
			const QString number = wire->properties().text.trimmed();
			Finding finding;
			//: %1 is the cable, %2 the core, such as "4 (GY)", %3 what is wrong
			finding.text = tr("%1, core %2: %3")
				.arg(shown,
					 colour.isEmpty() ? QString::number(core.core + 1)
									  : QStringLiteral("%1 (%2)").arg(core.core + 1).arg(colour),
					 why);
			finding.what << why;
			finding.places << itemPlace(project, wire, number.isEmpty()
										? tr("Wire") : tr("Wire %1").arg(number));
			finding.ids << QStringLiteral("cable:%1:core:%2")
						   .arg(cable->uuid().toString(QUuid::WithoutBraces))
						   .arg(core.core);
			result.findings << finding;
		}
	}
	return result;
}

/**
	@brief ProjectCheck::severalNumbers
	One potential, two wire numbers: DuplicateLabels::severalNumbers()
	with the letter case option of the duplicate check. Reads the built
	folios.
*/
ProjectCheck::Result ProjectCheck::severalNumbers(QETProject *project)
{
	Result result;
	result.kind = Kind::SeveralNumbers;
	const auto groups = DuplicateLabels::severalNumbers(
		project,
		CheckSettings::value(project, CheckSettings::Option::DuplicatesCaseSensitive)
			? Qt::CaseSensitive : Qt::CaseInsensitive);
	for (const auto &group : groups) {
		Finding finding;
		//: %1 is the wire numbers, such as "101, 102"
		finding.text = tr("One potential with several wire numbers: %1").arg(group.label);
		for (const auto &occurrence : group.occurrences)
			finding.places << itemPlace(project, occurrence.item,
										tr("Wire %1").arg(occurrence.label));
			// Accepted, it is these numbers on this potential: another
			// number is another finding, a wire added or a folio numbered
			// differently is not
		for (const QString &number : group.written)
			finding.ids << QStringLiteral("number:") + number;
		finding.ids_only = true;
		finding.one_of = group.wires;
		result.findings << finding;
	}
	return result;
}

/**
	@brief ProjectCheck::unconnectedTerminals
	The terminals left free on a symbol that has wires: a strip terminal
	wired on one side only, or a terminal of a device that nothing reaches.
	A symbol with no wire at all is listed by unwiredSymbols(); folio
	reports and junctions by openWireEnds(). A terminal of another medium
	is not looked at: a tank has nozzles left free on purpose. Reads the
	built folios.
*/
ProjectCheck::Result ProjectCheck::unconnectedTerminals(QETProject *project)
{
	Result result;
	result.kind = Kind::UnconnectedTerminals;
	for (Diagram *diagram : schematicFolios(project))
		for (Element *element : diagram->elements()) {
			if (!isSchematicSymbol(element)) continue;
			const ElementData::Type type = element->elementData().m_type;
			if ((type & ElementData::AllReport) || type == ElementData::Junction) continue;
			const QList<Terminal *> terminals = element->terminals();
			QStringList open;
			bool wired = false;
			for (int i = 0 ; i < terminals.count() ; ++i) {
				if (terminals.at(i)->medium() != TerminalData::Electrical) continue;
				if (terminals.at(i)->conductors().isEmpty())
					open << terminalName(terminals.at(i), i);
				else
					wired = true;
			}
			if (!wired || open.isEmpty()) continue;
			const QString shown = shownOf(element);
			Finding finding;
			finding.text = type == ElementData::Terminal
				//: %1 is the strip terminal, %2 its free terminals
				? tr("%1: strip terminal wired on one side only, %2 free")
					  .arg(shown, open.join(QStringLiteral(", ")))
				//: %1 is the symbol, %2 its free terminals, such as "13, 14"
				: tr("%1: %n terminal(s) not connected: %2", nullptr, int(open.size()))
					  .arg(shown, open.join(QStringLiteral(", ")));
			finding.places << itemPlace(project, element, shown);
			result.findings << finding;
		}
	return result;
}
