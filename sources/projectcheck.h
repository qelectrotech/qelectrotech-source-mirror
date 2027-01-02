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
#ifndef PROJECTCHECK_H
#define PROJECTCHECK_H

#include <QCoreApplication>
#include <QGraphicsObject>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QVector>

#include <optional>

class QETProject;

/**
	@brief The ProjectCheck class
	The checks of a project, run one after the other for the Check panel
	(#1878 B1). Each check is the one QElectroTech already has; this only
	gives their findings one shape: a finding is a line of text and the
	places it is about, each of which can be shown on its folio.

	Duplicate labels, device types and the two drawing rules (clearances
	and texts on wires, step 8 of docs/mm-scale.md) read the built folios: the caller
	builds the lazy ones first. The others read the project database only.
	A check reports; it changes nothing in the project.

	The checks from UnlinkedContacts on are the panel's own: links, labels,
	PLC channels, terminals and cables read on the built folios, and the
	circuit read as a graph of its potentials (CircuitCheck). Some findings
	have a correction of one undo step: CheckFixes.
*/
class ProjectCheck
{
	Q_GADGET
	Q_DECLARE_TR_FUNCTIONS(ProjectCheck)

	public:
			/// The name of each kind is its id in a project file
			/// (CheckSettings, #1878 B8): never rename one
		enum class Kind {
			DuplicateLabels,   ///< DuplicateLabels::find()
			PotentialTypes,    ///< projectDataBase::potentialTypeMismatches()
			OpenWireEnds,      ///< projectDataBase::openWireEnds()
			UnwiredSymbols,    ///< symbols none of whose terminals has a wire
			TerminalBranches,  ///< projectDataBase::terminalBranches()
			DeviceTypes,       ///< DeviceTypeCheck::check()
			WiresPerTerminal,  ///< terminals with more wires than WiringRules::limit()
			TerminalNames,     ///< symbols with two terminals of one name (TerminalNameCheck)
			WireInTwoCables,   ///< a wire that is a core of two cables
			NoPartNumber,      ///< symbols the parts list holds, with no part number
			UnansweredPrompts, ///< labels and texts still holding a ? or a ?name
			ConductorClearance, ///< parallel wires closer than 1 M (IEC 61082-1 7.1.3.4)
			TextOnLines,       ///< texts crossing a wire of another (IEC 61082-1 7.1.3.5)
			LineWidths,        ///< wire and shape widths off the series of ISO 128-20, or too close together
			DesignationSide,   ///< designation right of or below its symbol (IEC 61082-1 7.1.6.1)
			ContactDirection,  ///< contact operating right to left or downwards (IEC 61082-1 7.4.4.4)
			PlcLooseEnds,      ///< PLC entries with no channel, channels with no card (IEC 61082-1 7.4.7)
			UnlinkedContacts,  ///< contacts linked to no master
			UnlabelledDevices, ///< main functions (masters) with no label
			PlcChannels,       ///< PLC channels with no card or no address
			LooseTerminals,    ///< strip terminals in no terminal strip
			ClampingPoints,    ///< clamping points used twice or not on the block (#2136)
			CableTargets,      ///< cables with no label or a core on no wire
			UnconnectedTerminals, ///< free terminals of a wired symbol
			ControlCircuit,    ///< interlocks and self-holding (CircuitCheck)
			WireProtection,    ///< In of a protective device above Iz of its wires
			ResidualCurrent,   ///< RCDs in series, socket-outlets with no RCD
			CableCoreColors,   ///< PE on a core not green-yellow, or the reverse (#2043)
			SeveralNumbers,    ///< DuplicateLabels::severalNumbers()
			PlcAddressTwice,   ///< one PLC address on several channels
			TitleFieldsEmpty,  ///< title block fields left empty (TitleBlockCheck)
			TitleFieldsDiffer, ///< title block fields that say different things
			EmptyFolios,       ///< folios with nothing drawn on them
			MotorCircuits,     ///< motors with no protective device, or nothing to switch them
			FolioNumbers       ///< several folios with one number
		};
		Q_ENUM(Kind)

			/// How much a finding of a check matters: the panel lists the
			/// gravest first
		enum class Severity {
			Error,   ///< the circuit is wrong or unsafe, or two things are one
			Warning, ///< something is likely missing or wrong
			Notice   ///< how it is drawn, or data still to fill in
		};
		Q_ENUM(Severity)

			/// Where a finding is. One of item, element, wires or diagram says what
			/// to show; a place with none of them is a line of detail only.
		struct Place {
			QString text;                    ///< what is there: a label, a part
			QString folio;                   ///< "3 — Power", empty if not known
			QString cell;                    ///< "B4", empty if not known
			QPointer<QGraphicsObject> item;  ///< a built item
			QUuid element;                   ///< a symbol, when item is not given
			QUuid drawing;                   ///< a free text of the folio, found
											 ///< on the folio diagram
			QUuid diagram;                   ///< the symbol's folio; alone, the folio itself
			QList<QUuid> wires;              ///< wires, found when shown, on
											 ///< the folio diagram if given
			int thing = 0;                   ///< places of one thing (a coil
											 ///< and its contacts, the wires of
											 ///< one potential) share a number
			bool canShow() const {return item || !element.isNull() || !drawing.isNull()
									 || !wires.isEmpty() || !diagram.isNull();}
		};

		struct Finding {
			QString text;
			QList<Place> places;
				/// Further lasting ids of what the finding is about (a
				/// terminal's uuid), when its places alone do not tell
				/// it from another finding: CheckSettings::findingId()
			QStringList ids;
				/// Whether ids alone tell the finding: findingId()
				/// then leaves the places out, which may change (the
				/// wire met first of a potential) while it stays
			bool ids_only = false;
				/// What is wrong, piece by piece (the types that meet, the
				/// cables), and how many are too many: for LiveCheck, to
				/// tell a finding that got worse. Without them the text says
			QStringList what;
			int count = 0;
				/// Of a duplicate: the label they share, and how each is
				/// written, with the formula where it has one: "%f-K1" is
				/// the same on whatever folio
			QString label;
			QStringList written;
				/// Wires any one of which names what the finding is about,
				/// sorted: accepted by the first, it stays accepted while
				/// that wire is there, whichever others come or go
			QList<QUuid> one_of;
				/// When it matters less or more than severity() of its check
			std::optional<Severity> severity;
				/// Whether it is accepted place by place, under the id each
				/// would have alone: what joins the group later is not.
				/// The check keeps the accepted places apart from the others
			bool each_place = false;
		};

		struct Result {
			Kind kind = Kind::DuplicateLabels;
				/// Why the check found nothing to check (switched off for
				/// the project, no limit set); empty when it ran
			QString note;
				/// What the check ran on but could not evaluate, one
				/// short line each ("7 devices not checked"). The panel
				/// shows them as information, never as findings
			QStringList unchecked;
			QVector<Finding> findings;
		};

			/// Every check, in the order the panel lists them
		static QList<Kind> kinds();
		static QString title(Kind kind);
			/// The id of @p kind in a project file: its name, "OpenWireEnds"
		static QString id(Kind kind);
		static bool kindFromId(const QString &id, Kind *kind);
			/// Where the check's own window is, with its options
		static QString toolTip(Kind kind);
		static Severity severity(Kind kind);
			/// Whether @p kind is a rule of the millimetre scale: off in
			/// a project until it is drawn to scale (CheckSettings)
		static bool onlyForScale(Kind kind);
			/// Whether @p kind is off in every project until it is
			/// switched on there (CheckSettings)
		static bool offByDefault(Kind kind);
		static Result run(QETProject *project, Kind kind);
			/// A place for a built item: its folio and the cell its middle
			/// is in
		static Place itemPlace(QETProject *project, QGraphicsObject *item,
							   const QString &text);

	private:
		static Result duplicateLabels(QETProject *project);
		static Result potentialTypes(QETProject *project);
		static Result openWireEnds(QETProject *project);
		static Result unwiredSymbols(QETProject *project);
		static Result terminalBranches(QETProject *project);
		static Result deviceTypes(QETProject *project);
		static Result wiresPerTerminal(QETProject *project);
		static Result terminalNames(QETProject *project);
		static Result wireInTwoCables(QETProject *project);
		static Result noPartNumber(QETProject *project);
		static Result unansweredPrompts(QETProject *project);
		static Result conductorClearance(QETProject *project);
		static Result textOnLines(QETProject *project);
		static Result lineWidths(QETProject *project);
		static Result designationSide(QETProject *project);
		static Result contactDirection(QETProject *project);
		static Result plcLooseEnds(QETProject *project);
		static Result unlinkedContacts(QETProject *project);
		static Result unlabelledDevices(QETProject *project);
		static Result plcChannels(QETProject *project);
		static Result looseTerminals(QETProject *project);
		static Result clampingPoints(QETProject *project);
		static Result cableTargets(QETProject *project);
		static Result cableCoreColors(QETProject *project);
		static Result severalNumbers(QETProject *project);
		static Result plcAddressTwice(QETProject *project);
		static Result unconnectedTerminals(QETProject *project);
};

#endif // PROJECTCHECK_H
