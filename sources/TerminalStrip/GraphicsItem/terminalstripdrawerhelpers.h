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
#ifndef TERMINALSTRIPDRAWERHELPERS_H
#define TERMINALSTRIPDRAWERHELPERS_H

#include "terminalstripdrawer.h"

class QPainter;

/**
 * Functions shared by the drawing styles of a terminal strip
 * (schematic style in terminalstripdrawer.cpp, realistic style in realisticterminalstripdrawer.cpp).
 */
namespace TerminalStripDrawer
{
	namespace Helpers
	{
			//Width (mm) of the reference terminal (2.5 mm2), used when the width of a terminal is unknown
		qreal referenceTerminalWidthMm();
			//Fill color and stripe color (can be invalid) of a terminal
		void terminalColors(const QSharedPointer<AbstractRealTerminalInterface> &real_t,
							QColor &fill, QColor &stripe);
			//Black or white, the more readable on background
		QColor contrastColor(const QColor &background);
			//Number of a terminal : "1" for "XAUZ1:1"
		QString terminalNumber(const QString &label);
			//Symbol of the type of the terminal (fuse, diode, led...) scaled to fit in box
		void drawTypeSymbol(QPainter *painter, const QRectF &box,
							ElementData::TerminalType type, bool led);
			//How the wire entries of a terminal are shared between the top and
			//the bottom of its body, by its form: a 2-conductor through terminal
			//has one hole on each side (the drawing as it has always been), a
			//3-conductor two above and one under, a 4-conductor and the
			//sensor/actuator terminal two and two, the pluggable terminal one
			//and one (the opening under it is drawn as a rectangle)
		QPair<int, int> entryRowsForForm(ElementData::TerminalForm form);
			//The part a terminal draws, worked out of its form: a fuse terminal
			//draws the fuse holder and a sectionable one the disconnect knife
			//even when their function says nothing about it, and for those two
			//the form wins over the function
		ElementData::TerminalType effectiveType(ElementData::TerminalType type,
											 ElementData::TerminalForm form);
			//What is needed to draw the cable under a terminal
		struct CableCell
		{
			qreal x{0};          ///< x of the middle of the terminal, in the strip coordinates
			qreal bottom{0};     ///< outward coordinate of the terminal edge
			QString cable;       ///< name of the cable (hose)
			QString type;        ///< type of the cable, "NYM-J 3x1,5"
			QString wire;        ///< color / number of the wire
			bool shield{false};  ///< true if the terminal is the shield of the cable
				///true when a shield is drawn for this cable: the strip
				///draws a ring around it whatever the shield's other end
				///lands on
			bool shielded{false};
				///true when that shield lands on no terminal at all: the
				///strip draws the PE symbol beside the ring
			bool shield_to_pe{false};
			QSharedPointer<AbstractRealTerminalInterface> terminal; ///< to ask where the cable goes
			QUuid cable_uuid;
			int cable_slot{-1};
				///Both edges of the strip carry wires and cables (the
				///sides of its terminals are used): the name of the cable
				///is written past the writing of the wires next to it
			bool name_past_wires{false};
			QString key() const { return CableConnection{cable_uuid, cable, {}}.key(); }
		};
		int upperCableCount(const AbstractTerminalStripInterface &strip,
							const AbstractRealTerminalInterface &terminal);
			///The room the PE symbol needs past the right edge of the
			///strip: the ring of a shield which goes to PE stands at its
			///cable, and that cable can be the last one of the strip
		constexpr qreal pe_symbol_room{16};
			///@a shields : the cables of the project with a shield drawn
			///-- worked out once by the caller, not once by terminal
		void appendCableCells(QVector<CableCell> &cells,
							  const AbstractTerminalStripInterface &strip,
							  const QSharedPointer<AbstractRealTerminalInterface> &terminal,
							  const QRectF &terminal_rect, bool above,
							  int wire_places = -1,
							  const ShieldedCables &shields = {});
			//Draw the cables under the terminals, whichever style draws them :
			//consecutive terminals with the same cable share one cable, which ends
			//together in a short stub and a box naming where it goes (see drawCables()
			//in terminalstripdrawer.cpp for the whole drawing).
			//minimum_box_depth keeps every box clear of the wires on the
			//same side: above the strip, a distance up from its top edge
			//(-wiresTop()); under it, the y wiresBottom() gives
		void drawCables(QPainter *painter, const QVector<CableCell> &cells,
						const TerminalStripLayoutPattern &pattern, bool above = false,
						qreal minimum_box_depth = 0);
		QRectF upperCableBounds(const QVector<CableCell> &cells,
							   const TerminalStripLayoutPattern &pattern,
							   qreal minimum_box_depth);
			//How much deeper than the end zone (m_cable_end_length) the boxes of
			//the cables need: a box reaching into another one is set lower than
			//the others, and the strip must reserve the room for it or the lower
			//box is cut off. The same rule the drawing uses, worked out of the
			//same cells, so the two can never disagree.
			//minimum_box_depth: no box higher than this y, so the boxes
			//clear the wires leaving the strip at its bottom edge
		qreal cableBoxesExtraDepth(const QVector<CableCell> &cells,
								   const TerminalStripLayoutPattern &pattern,
								   qreal minimum_box_depth = 0);
			//The boxes under the strip which can stand out at its ends:
			//those of the cores, and all of them in a project which uses
			//the sides of its terminals. And the types of the cables, when
			//they are written. Empty otherwise.
		QRectF coreTargetBoxBounds(const QVector<CableCell> &cells,
								   const TerminalStripLayoutPattern &pattern,
								   qreal minimum_box_depth = 0);
			//What is needed to draw the wire of a terminal above the strip
		struct WireCell
		{
			qreal x{0};             ///< x of the middle of the terminal, in the strip coordinates
			qreal top{0};           ///< y of the top edge of the strip -- of its bottom edge when below
			QString target;         ///< what the other end of the wire is called ("12K1:A1")
			QStringList definition; ///< what the wire is made of, type, colour, section
			bool below{false};      ///< leaves the strip at its bottom edge, going down (issue #2136)
		};
			//Draw the wires above the terminals, whichever style draws them:
			//one stub per terminal which has a wire of its own, going up from
			//the strip, naming where it lands at its top and saying what it
			//is made of in a gap in the middle -- the gap grows with every
			//value which has something to say (see drawWires() in
			//terminalstripdrawer.cpp for the whole drawing)
		void drawWires(QPainter *painter, const QVector<WireCell> &cells,
					   const TerminalStripLayoutPattern &pattern);
			//The y of the highest point those wires reach, in the strip's own
			//coordinates: the drawing has to reserve the room above its top
			//for it or the top of a wire is cut off. The same rule the drawing
			//uses, worked out of the same cells, so the two can never disagree.
		qreal wiresTop(const QVector<WireCell> &cells,
					   const TerminalStripLayoutPattern &pattern);
			//Whether the wires are drawn at all, off by default so that the
			//projects drawn before it existed look the same
		bool wiresShown();
		void setWiresShown(bool shown);
			//Where the wires of one terminal stand across the width it has
			//for them, [x, x + width): the first @p cables places are the
			//cables drawn above the strip. Spread evenly, in the order of
			//@p wires; or, when the clamping points are drawn
			//(QetSettings::stripWireClampingPointsShown()), one place per
			//clamping point of the block -- @p point_count of them -- each
			//wire at its own, a free one left empty (issue #2136)
		QVector<qreal> wireXs(qreal x, qreal width, int cables,
							  const QVector<AbstractRealTerminalInterface::Wire> &wires,
							  int point_count);
			//What the top of the stub of @p wire says: where it lands,
			//after its clamping point ("3: B3:1") when the wires of its
			//terminal, @p wires on a block of @p point_count points, stand
			//at their clamping points (wiresByClampingPoint()); spread
			//evenly instead, they carry no number. For a terminal drawn by
			//several joined symbols, followed by where the wire is drawn,
			//"B3:1 (12-C4)", when QetSettings::stripWirePlacesShown()
		QString wireTarget(const AbstractRealTerminalInterface::Wire &wire,
						   const QVector<AbstractRealTerminalInterface::Wire> &wires,
						   int point_count);
			//The wires of a terminal shared between the top and the bottom
			//edge of the strip, by the entries of its form or by the
			//sides of its connection points
		struct WireSplit
		{
			using Wires = QVector<AbstractRealTerminalInterface::Wire>;
			bool split{false};
			Wires top, bottom; ///< as the terminal gives them
			Wires top_places, bottom_places; ///< numbered within their side
			int top_count{0}, bottom_count{0};

				///The places the wires take on one side, after the cables:
				///-1 when not split, which leaves the cables as before; 0
				///on a side with no wire, so a cable there keeps its whole
				///width
			int places(bool above) const
			{
				if (!split) {
					return -1;
				}
				return above ? (top.isEmpty() ? 0 : top_count)
							 : (bottom.isEmpty() ? 0 : bottom_count);
			}
		};
			//The wires split by the edge each gives, one with none at the
			//top as before; not split when the project does not use the
			//sides of its terminals, or no wire of this one has a side
		WireSplit splitByEdge(const AbstractRealTerminalInterface &terminal,
							  const WireSplit::Wires &wires);
			//One cell per wire of @p split, drawn on @p rect, the body of
			//the terminal: the top ones after @p upper_cables cables, the
			//bottom ones after @p lower_cables
		void appendSplitWires(QVector<WireCell> &cells, const WireSplit &split,
							  const WireSplit::Wires &wires, const QRectF &rect,
							  int upper_cables, int lower_cables,
							  int point_count);
			//Whether @p cable is drawn above the strip: by the side of its
			//connection point, else as *Cable sides* says of the cable
		bool cableIsAbove(const AbstractTerminalStripInterface &strip,
						  const CableConnection &cable);
			//The y of the lowest point the wires leaving the strip at its
			//bottom edge reach (WireCell::below); 0 when there are none
		qreal wiresBottom(const QVector<WireCell> &cells,
						  const TerminalStripLayoutPattern &pattern);
			//How many places after the cables wireXs() shares the width
			//into: one per wire, or one per clamping point when they are
			//drawn -- the cables above the strip take the same width
		int wirePlaceCount(
			const QVector<AbstractRealTerminalInterface::Wire> &wires,
			int point_count);
			//Whether the wires stand at their clamping points: the setting
			//is on and every wire has a clamping point the block has
		bool wiresByClampingPoint(
			const QVector<AbstractRealTerminalInterface::Wire> &wires,
			int point_count);
	}
}

#endif // TERMINALSTRIPDRAWERHELPERS_H
