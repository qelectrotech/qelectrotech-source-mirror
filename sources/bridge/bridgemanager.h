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
#ifndef BRIDGEMANAGER_H
#define BRIDGEMANAGER_H

#include "bridge.h"

#include <TerminalStrip/terminalstrip.h>

#include <QLineF>
#include <QList>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QUuid>

#include <conductorproperties.h>
#include <autoNum/assignvariables.h>

class Conductor;
class Diagram;
class Element;
class QETProject;
class QUndoCommand;
class QWidget;

/**
	@brief One place where a drawn bridge line crosses a terminal.
*/
struct BridgeCrossing
{
	Element *element = nullptr;
		///Name of the terminal of that symbol the bridge lands on
	QString terminal;
		///True when the symbol is a sheet reference rather than a
		///Klemme: a bridge carried on to another sheet is no terminal
		///connection
	bool reference = false;
		/// Scene coordinates of the crossing, where the line is drawn
	QPointF position;
};

/**
	@brief The BridgeManager works out everything which follows from the
	bridges of a project, so nothing has to be maintained by hand.

	It detects which terminals a line about to be drawn crosses, which
	parallel track a new bridge takes at those terminals, and what a
	bridge carries as information -- the function and the potential of
	the first terminal it lands on, read live so that the bridge follows
	them the way the cores of a cable follow their wires.
*/
class BridgeManager
{
	public:
			//Drawing
		static QList<BridgeCrossing> crossedTerminals(Diagram *diagram, const QLineF &line);

			//Why what a drawn line crosses cannot become a bridge, or an
			//empty string when it can: a bridge lies at one stage only
		static QString stageProblem(const QList<BridgeCrossing> &crossings);

			//Where a bridge runs at the terminals it crosses
		static int freeColumn(QETProject *project, const QList<BridgeTerminal> &terminals);
		static QSet<QUuid> occupiedTerminals(QETProject *project,
											 const QList<BridgeTerminal> &terminals);

			//Lookup
		static Bridge *bridgeByUuid(QETProject *project, const QUuid &uuid);
		static Element *elementFor(QETProject *project, const BridgeTerminal &terminal);
		static bool bridgeLandsOn(QETProject *project, Element *element);
			/**
				The name of the Klemmleiste that terminal symbol sits
				in -- or what its label says when it sits in none: X1:7
				is of X1. A bridge is the bar across one Klemmleiste.
			*/
		static QString stripNameOf(QETProject *project, Element *element);
			/**
				The Klemmleisten which clash: where the Klemmen on one
				sheet sit in more than one of them. Empty when every
				sheet has its bar in one strip -- a bridge may run over
				the sheets, but on each of them it lies across one
				Klemmleiste. Sheet references are the way to the next
				sheet and are never asked.
			*/
		static QStringList clashingStrips(QETProject *project,
										  const QList<BridgeTerminal> &landings);
			/**
				The wire behind a bridge landing on that symbol: what the
				texts of a sheet reference read when a bridge is plugged
				into it instead of a wire. The bridge carries the voltage
				of those very wires, so the text says the same thing it
				would say about the wire itself.
			*/
		static Conductor *wireOfBridgeAt(QETProject *project, Element *element);
			/**
				The wire one of the *other* symbols a bridge
				lands on is wired to, or nullptr when there
				is none. The own wire is left out: its texts
				read that one first, so asking it again could
				only give back what they already say.
			*/
		static Conductor *wireBehindBridgeAt(
				QETProject *project, Element *element);
		static QString locationOf(QETProject *project, Bridge *bridge);

			/**
				Which pin of the bridge's landings a drawn end stands on,
				empty when it stands on its own. The end is docked to it
				then, and follows it when it is dragged away.
			*/
		static QString dockAt(QETProject *project,
							  Bridge *bridge,
							  const QPointF &point,
							  qreal tolerance = 10.0);
			/**
				The ends docked to the pins of @p moved follow it: a
				sheet reference stuck to the line takes its end along when
				it is dragged, and the line grows or shrinks with it the
				way a wire follows the terminal it is docked to. No undo
				step of its own -- it is the move of the symbol which
				moved the line, the way a wire follows its terminal.
			*/
		static void followDocks(QETProject *project, Element *moved);
			/**
				While a folio reads symbols in -- a file opened, or a
				copy pasted -- nothing is docked to anything: a symbol
				read in carries the identities of the one it was copied
				from for as long as the reading lasts, and an end of a
				bridge would be stolen by it. Nothing is hung differently
				while the reading lasts; afterwards the hand hangs the
				ends as it always did.
			*/
		static void beginReadingSymbols();
		static void endReadingSymbols();
			/** Hands the reading above to the guard: reading symbols
			ends however the reading itself ends. */
		class ReadingGuard {
			public:
				ReadingGuard() { beginReadingSymbols(); }
				~ReadingGuard() { endReadingSymbols(); }
		};
			/**
				Work out again which pins the ends of a drawn line are
				docked to: where one of them stands on a pin of the
				bridge, it sticks to it from now on.
			*/
		static void redock(QETProject *project, Bridge *bridge, const QUuid &part);

			/**
				The sheet references of this bridge find each other: what
				is one bridge carried on over the sheets is one pair of
				linked references, and the cross-reference comes with the
				link. The link goes with whatever was being done (@p
				parent), so it is undone with it -- nobody has to link
				them by hand afterwards.
			*/
			/**The sheet references among those landings say again what
			hangs on them: a bridge come or gone changes it.*/
		static void refreshReferences(QETProject *project,
									  const QList<BridgeTerminal> &landings);

			/**
				The bridge one of those landings would join: a line
				coming to a sheet reference joins the bridge that
				reference is carried on by -- itself, or through the
				reference it is linked to -- the way a line drawn onto
				an existing bridge joins it. What is one bridge carried
				on over the sheets is one unit. nullptr when none of
				the landings reaches another bridge.
			*/
		static Bridge *joinTarget(QETProject *project,
								  const QList<BridgeTerminal> &landings,
								  Bridge *self);
			/**
				The bridge that reference is carried on by, or nullptr.
			*/
		static Bridge *bridgeCarriedBy(QETProject *project, Element *element);
			/**
				Two sheet references linked: what is one bridge carried
				on over the sheets is one unit, so the bridges they carry
				become one in that very moment -- the voltage of the one
				goes around the whole of it, and the limit is the limit
				of all of it. Goes with whatever was being done (@p
				parent), so it is one undo step.
			*/
		static void joinOverLink(QETProject *project,
								 Element *one,
								 Element *other,
								 QUndoCommand *parent);
		static void pairReferences(QETProject *project,
								   Bridge *bridge,
								   QUndoCommand *parent);
		static bool linkJoinsBridgeToWire(QETProject *project,
										  Element *first,
										  Element *second);
			/**
				Linking those two sheet references would join bridges
				whose Klemmen are of two Klemmleisten: one bar lies
				across one of them, whatever sheet it is on. True when
				the link may not be made.
			*/
		static bool linkJoinsDifferentStrips(QETProject *project,
											 Element *first,
											 Element *second);

			/**
				The terminals the bridge lands on at this very moment,
				worked out from its lines as they are drawn now: what a
				line crosses is what it takes, and a line moved onto or
				off a terminal takes it on or drops it again.
			*/
		static QList<BridgeTerminal> terminalsOfBridge(QETProject *project, Bridge *bridge);

			/**
				The symbols which stand on the folios of @p parts which
				are not built at the open (lazy folios): kept in their
				own XML until then, they are no items to ask -- whatever
				a bridge holds naming one of them must be kept from that
				XML instead (review of #1651).
			*/
		static QSet<QUuid> elementsOnUnbuiltFolios(QETProject *project,
												   const QList<BridgePartData> &parts);

			/**
				The bridges which cannot take what a movement would give
				them: a terminal moved onto one of their lines joins the
				bridge, and one which would fill it beyond its limit
				cannot be built in the cabinet.

				The elements are asked at the place they stand right now:
				this is asked after a movement was applied to see what it
				would build, and the answer decides whether it is kept or
				taken back -- the terminal then stays at the mouse and is
				dropped somewhere else.
			*/
		static QList<Bridge *> bridgesOverfilledBy(QETProject *project,
												   const QList<Element *> &moved);

			//What the bridge takes over from its first terminal, read live
		static QString tensionOf(QETProject *project, Bridge *bridge);

			//What one terminal carries as information, and the distinct
			//sets the terminals of a bridge carry: one when they agree,
			//more when the user has to be asked which the bridge takes.
			//Only the voltage/protocol -- a bridge crosses that and
			//nothing else
		static BridgeInformation informationOf(QETProject *project, const BridgeTerminal &terminal);
		static QList<BridgeInformation> informationSets(QETProject *project,
													   const QList<BridgeTerminal> &terminals);

			/**
				The wires a bridge takes an edit to: a bridge sits across
				the terminals it lands on, so changing the voltage of one
				of their wires changes it for every wire of every terminal
				of the bridges over it. Only the voltage and the protocol
				cross a bridge -- never the function, a separated function
				stays separated however many bridges sit across it.
				@param project
				@param edited the wires being edited
				@return the wires the bridges reach from them, once
			*/
		static QList<Conductor *> conductorsOverBridges(QETProject *project,
													   const QList<Conductor *> &edited);

			/**
				What the drawing says about the bridges of @p strip: every
				drawn bridge whose terminals sit in it, as the span it lies
				across. A bridge bar sits on every terminal between its
				ends -- which is exactly why two of them take their own
				track where they run beside each other.
			*/
		static QList<TerminalStrip::DrawingBridge> bridgesForStrip(QETProject *project,
																   TerminalStrip *strip);

			/**
				Give the wires wired to those terminals what the bridge
				carries, so the bridge and the wires it sits on say the
				same thing: one circle, never half of one. A wire which
				already says it is left alone; the rest goes with whatever
				was being done (@p parent), so it is one undo step.
			*/
		/**
				The number a bridge gives the potential it makes (#2048):
				the wires of that potential and the number they all take.
				Empty when there is nothing to give.
			*/
		struct JoinedNumber
		{
			QList<Conductor *> wires;
			ConductorProperties chosen;
			autonum::sequentialNumbers sequence;
			bool isEmpty() const { return wires.isEmpty(); }
		};
			/**
				When the project says bridges join the circuit (#2048) and
				bridging @p blocks would make one potential of wires
				carrying different numbers, ask which number it takes --
				the question a new wire joining two potentials asks -- and
				say it in @p answer, for giveJoinedNumber().
				@p joint: what is about to join @p blocks. Joined as one
				terminal (#2136) they make one potential when the project
				says joined terminals are one circuit, or over the bridge
				one of them is in. A bridge drawn on a folio holds the
				symbol it lands on, a bridge of a strip every symbol of the
				terminal.
				@return false when the user cancelled: then nothing is to
				be built at all
			*/
		enum class Joint {DrawnBridge, StripBridge, OneTerminal};
		static bool chooseJoinedNumber(QETProject *project,
									   const QList<Element *> &blocks,
									   JoinedNumber *answer,
									   QWidget *widget = nullptr,
									   Joint joint = Joint::StripBridge,
									   bool *several = nullptr);
			///Whether chooseJoinedNumber() would ask; nothing is asked
		static bool joinsSeveralNumbers(QETProject *project,
										const QList<Element *> &blocks,
										Joint joint = Joint::StripBridge);
			///Give every wire of @p answer its number, as children of
			///@p parent: the bridge and the numbers are one undo step
		static void giveJoinedNumber(const JoinedNumber &answer, QUndoCommand *parent);

		static void writeInformation(QETProject *project,
									 const QList<BridgeTerminal> &terminals,
									 const BridgeInformation &information,
									 QUndoCommand *parent);
};

#endif // BRIDGEMANAGER_H
