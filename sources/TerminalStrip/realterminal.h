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
#ifndef REALTERMINAL_H
#define REALTERMINAL_H

#include <QSharedPointer>
#include <QColor>
#include <QDomElement>
#include <QHash>
#include <QPair>
#include <QStringList>
#include <QVector>
#include <QUuid>
#include <properties/elementdata.h>

class TerminalStrip;
class Cable;
class Diagram;
class Element;
class Terminal;
class TerminalElement;
class PhysicalTerminal;
class TerminalStripBridge;
namespace TerminalStripDrawer { struct CableConnection; enum class Edge; }

/**
 * @brief The RealTerminal class
 * Represent a real terminal.
 * A real terminal can be a drawn terminal in a folio
 * or a terminal set by user but not present
 * on any folio (for example a reserved terminal).
 *
 * When create a new instance of RealTerminal you must
 * call sharedRef() and only use the returned QSharedPointer
 * instead of the raw pointer
 */
class RealTerminal
{
		friend class TerminalElement;
		friend class PhysicalTerminal;
		friend class TerminalStrip;

	private:
		RealTerminal(Element *element);

		QSharedPointer<RealTerminal> sharedRef();
		QSharedPointer<RealTerminal> sharedRef() const;
		QWeakPointer<RealTerminal> weakRef();

		void setPhysicalTerminal(const QSharedPointer<PhysicalTerminal> &phy_t);

			///Where the wires of a cable land, worked out from the project:
			///empty when no cable lands on a piece worth naming (cableTarget()
			///then falls back on the text typed in by hand).
		QVector<QString> automaticCableTarget(QUuid cable_uuid = {}) const;
			///The piece the wires of the cable land on, worked out from
			///the project the way automaticCableTarget() does it; nullptr
			///when no cable lands on a piece worth naming
		Element *automaticTargetElement(QUuid cable_uuid = {}) const;

	public:
		~RealTerminal();
		static QSharedPointer<RealTerminal> createSpare(const ElementData &data, const QUuid &uuid = QUuid());
		static QSharedPointer<RealTerminal> spareFromXml(const QDomElement &xml_element);
		bool isSpare() const;
		ElementData spareData() const;
		void setSpareData(const ElementData &data);
		ElementData terminalData() const;
		TerminalStrip *parentStrip() const noexcept;
		QSharedPointer<PhysicalTerminal> physicalTerminal() const noexcept;

		QDomElement toXml(QDomDocument &parent_document) const;

		int level() const;
			///The stage of the terminal within its block: 0 is the one at
			///the foot of the block (the PE of a multi-level one), the ones
			///above count up. -1 when none was chosen: the number is then
			///the position of the terminal in its block (@sa level())
		int stage() const;
			///True when a stage was chosen for this terminal, false when
			///the number of its position is all there is
		bool hasStage() const;
		void setStage(int stage);
			///The stage chosen for this very symbol, -1 for none: what
			///is saved. stage() of a joined drawing is its level's
		int ownStage() const { return m_stage; }
		QString label() const;
			///Where the symbol @p element is, the way the plans of its
			///project write it (TerminalStripLayoutPattern::m_xref_label).
			///@p seen_from is the folio it is written on, none for a
			///dialog: %sf and %sF are left out on the very same folio
		static QString planXref(const Element *element,
								const Diagram *seen_from = nullptr);
		QString Xref(const Diagram *seen_from = nullptr) const;
			///The place in the form "3-B2", as the symbols show it on
			///another folio: a folio without a number is named by its
			///place in the project
		QString drawingPlace() const;
		QString cable() const;
		QString cableWire() const;
		QStringList cableCoreTargets(const QString &cable_name,
									 const QUuid &cable_uuid = {},
									 int slot = -1) const;
			///What to know to fit that cable (Cable::details())
		QStringList cableDetails(const QUuid &cable_uuid) const;
		QVector<TerminalStripDrawer::CableConnection> cableConnections() const;
		QVector<TerminalStripDrawer::CableConnection>
				ownCableConnections() const;
		bool cableIsAutomatic() const;
		bool isShield() const;
		QUuid shieldCableUuid() const;
		Cable *shieldCable() const;
		QVector<QString> cableTarget(const QUuid &cable_uuid = {}) const;
			///The same target as cableTarget(), but field by field rather
			///than line by line: the plant (installation) first, the
			///location second, the label (BMK) third, each empty when the
			///target has nothing for it -- which cableTarget() cannot say,
			///since it leaves the empty fields out of its lines. Three
			///entries always, so every field has a place of its own.
		QStringList cableTargetFields(const QUuid &cable_uuid = {}) const;
			///True when cableTarget() is worked out from the project (read only),
			///false when it is the text typed in by hand (which may be edited)
		bool cableTargetIsAutomatic() const;
			///One entry per wire of this terminal which is no core of a
			///cable: (what the other end is called -- "12K1:A1" --, what
			///the wire is made of in the order type, colour and section
			///with the empty ones left out). A terminal with a twin
			///sleeve carries two wires and gets two entries.
		QVector<QPair<QString, QStringList>> wires() const;
			///The side of its strip a connection point of a terminal is
			///on (QETProject::terminalSides()). Automatic: nobody said, a
			///plain wire is then internal and a cable external.
		enum class Side { Automatic, Internal, External, Jumper };
			///The side of @p pin: what this copy of the symbol was given
			///(sidesInfoKey()), else what the symbol says of the pin
		static Side sideOf(const Terminal *pin);
			///The side this copy of the symbol gives @p pin
		static Side givenSide(const Terminal *pin);
			///The sides a sidesInfoKey() text of @p element names, by
			///Terminal::stableUuid(); a word not known is Automatic
		static QHash<QUuid, Side> parseSides(const QString &text,
											 const Element *element);
			///The text parseSides() reads, empty when all are Automatic
		static QString sidesText(const QHash<QUuid, Side> &sides);
			///Key of the sides of a terminal symbol's connection points,
			///"uuid=internal" for each point given one
		static QString sidesInfoKey() { return QStringLiteral(
				"terminal_sides"); }
			///Whether the project of this terminal reads the sides
		bool usesSides() const;
			///Where the wires and the cable cores of this drawing alone
			///go, by the side of the point each is on
		struct SideTargets
		{
			QStringList internal;
			QStringList external;
			QStringList jumper;
		};
		SideTargets ownSideTargets() const;

			///One wire of wires(), with the clamping point of the
			///terminal block it lands on (issue #2136)
		struct ClampedWire
		{
				///1 for the first connection point of the symbol, counted
				///top to bottom then left to right; 0 when unknown
			int clamping_point{0};
			QString target;
			QStringList definition;
				///Automatic when the project does not use the sides
			Side side{Side::Automatic};
				///Where the symbol the wire is drawn on is ("12-C4"), for
				///a level drawn by several joined symbols; else empty
			QString place;
		};
			///The wires of wires(), in the same order, each with the
			///clamping point it lands on. The places are written as
			///seen from the folio @p seen_from (@sa planXref())
		QVector<ClampedWire> clampedWires(
				const Diagram *seen_from = nullptr) const;
			///The clamping point @p pin is: the entry of the symbol's
			///*Clamping points* property (clampingPointsInfoKey()) for its
			///place among the connection points of its symbol (a list
			///shorter than the pins goes on counting from its last point),
			///else that place itself, counted from 1 top to bottom then left to
			///right -- the order %{conductor_text_N} counts in. 0 for a
			///pin of no symbol.
		static int clampingPointOf(const Terminal *pin);
		static int clampingPointAt(int place, const QVector<int> &points);
			///The clamping points a *Clamping points* property names, in
			///the order of the pins: "3" or "1,3" or "3-4"; empty when
			///@p text names none, or one that is not a number from 1
		static QVector<int> parseClampingPoints(const QString &text);
			///Key of the symbol's *Clamping points* property: which
			///clamping points of its terminal block its pins are, so two
			///symbols drawing one block on two folios share them out
			///(issue #2136)
		static QString clampingPointsInfoKey() { return QStringLiteral(
				"terminal_clamping_points"); }

			///True when this terminal is a further drawing of a level of
			///its block, on another folio (issue #2136): the level's own
			///terminal is then blockHead()
		bool isJoinedDrawing() const;
			///The level's own terminal: this one, or the one it is a
			///further drawing of
		QSharedPointer<RealTerminal> blockHead() const;
			///The further drawings joined to this terminal's level
		QVector<QSharedPointer<RealTerminal>> joinedDrawings() const;
			///How many clamping points this terminal has: the connection
			///points of its symbol, 0 for a spare terminal
		int clampingPointCount() const;
			///The same for one terminal @p pin of any symbol: the wires
			///of a pin of a connector drawn as a head with its pins
		static QVector<QPair<QString, QStringList>> wiresOfPin(Terminal *pin);
			///Whether this terminal has a wire of its own at all
		bool hasWire() const;
		QColor color() const;
		QColor stripeColor() const;
		qreal section() const;
		qreal widthMm() const;
		QString catalogEntry() const;
		bool hasSeparatorAfter() const;
		bool hasEndStopAfter() const;

		//Keys used to store the cable data in the element informations
		static QString cableInfoKey()     { return QStringLiteral("terminal_cable"); }
		static QString cableWireInfoKey() { return QStringLiteral("terminal_cable_wire"); }
			//Target typed in by hand, only read when the cables give none
		static QString cableTargetInfoKey() { return QStringLiteral("terminal_cable_target"); }
		static QString shieldCableInfoKey() { return QStringLiteral("terminal_cable_uuid"); }
		static QString shieldInfoKey()    { return QStringLiteral("terminal_shield"); }
		//Keys used to store the color and the section (mm2) of the terminal
		static QString colorInfoKey()     { return QStringLiteral("terminal_color"); }

			/// The plant (first) and location (second) of @p element as
			/// the terminal strips see it: the place its labels show, so
			/// the one of its structure box or folio when its project
			/// says so (QETProject::plantAndLocationInherited()), else its
			/// own values only, as before.
		static QPair<QString, QString> placeOf(const Element *element);
		static QString sectionInfoKey()   { return QStringLiteral("terminal_section"); }
		//Key used to store the width (mm) of the terminal, drawn in the terminal strip
		static QString widthInfoKey()     { return QStringLiteral("terminal_width"); }
		//Key used to store the terminal chosen in the catalog (TerminalCatalog::WidthEntry::label)
		static QString catalogEntryInfoKey() { return QStringLiteral("terminal_catalog_entry"); }
		//Key used to store if a separator plate is mounted after the terminal
		static QString separatorInfoKey() { return QStringLiteral("terminal_separator"); }
		//Key used to store if an end stop is mounted after the terminal
		static QString endStopInfoKey() { return QStringLiteral("terminal_end_stop"); }

		static void applyCatalogEntry(DiagramContext &informations, const QString &entry_label);

		QString conductor() const;

		ElementData::TerminalType type() const;
		ElementData::TerminalFunction function() const;
		ElementData::TerminalForm form() const;

		bool isLed() const;
		bool isElement() const;
		bool isBridged() const;

		QSharedPointer<TerminalStripBridge> bridge() const;

		Element* element() const;
		QUuid elementUuid() const;

		static QString xmlTagName();

			///clampedWires() of this drawing alone
		QVector<ClampedWire> ownClampedWires() const;

	private :
		bool hasData() const;
		QVector<Element *> wiredElements() const;
		QVector<TerminalStripDrawer::CableConnection> connectionsOf(
				QVector<TerminalStripDrawer::CableConnection> cores) const;
		TerminalStripDrawer::Edge shieldEdge(const QUuid &cable) const;
			///The highest clamping point the pins of this drawing alone are
		int ownClampingPointCount() const;

		QPointer<Element> m_element;
			//A spare terminal has no element : it is on no folio, its data are its own
		bool m_spare = false;
		QUuid m_spare_uuid;
		ElementData m_spare_data;
		int m_stage = -1;
		QWeakPointer<RealTerminal> m_this_weak;
		QSharedPointer<PhysicalTerminal> m_physical_terminal;
};

#endif // REALTERMINAL_H
