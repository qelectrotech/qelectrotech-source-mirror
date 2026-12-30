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
#ifndef PANELSNAP_H
#define PANELSNAP_H

#include <QLineF>
#include <QList>
#include <QPointF>
#include <QRectF>

class Element;
class QGraphicsItem;

/**
	@brief Dragging a device of a cabinet layout by hand: its left or right
	edge stops at the edge of a neighbour, and its rail axis (its middle
	when it has none) on the middle of a DIN rail, on the grid or not.

	Everything it needs is read once, when the drag starts: only plain
	rectangles are kept, so nothing dangles when the folio changes.
	Holding Ctrl moves freely, as it does with the grid.
*/
class PanelSnap
{
	public:
			/// the setting, off by default
		static bool enabled();
		static void setEnabled(bool on);

			/// how near an edge has to come, in scene units: one step of
			/// the grid a folio starts with. A rail holds a device over its
			/// whole width and as far again beside it
		static constexpr double kReach = 10;

			/// a drag of @p item starts: ready when the setting is on and
			/// @p item is a device on a folio with a mounting surface
		static void begin(QGraphicsItem *item);
			/// @return true when the item dragged to @p expected stops at an
			/// edge or on a rail; @p pos is then its position. What nothing
			/// holds stays on the grid.
			/// Lines show what holds it: along the edges that touch and
			/// along the middle of the rail.
		static bool snap(const QPointF &expected, QPointF *pos);
			/// the drag is over: the lines go
		static void end();
			/// @p item left its folio (deleted during the drag, say): no
			/// release will come, so a drag of it ends here
		static void left(QGraphicsItem *item);
			/// the lines shown now, in the scene; none when nothing holds
		static QList<QLineF> guides();

			/// a mounting surface and what a device can stop at
		struct Surface {
			QRectF rect;               ///< scene, like all of these
			QRectF device;             ///< the device dragged, seen from its position
			double axis = 0;           ///< its rail axis below its position
			bool takes_rail = false;   ///< it can go on a horizontal rail
			QList<QRectF> rails;       ///< the horizontal DIN rails
			QList<QRectF> neighbours;  ///< the devices that stay where they are
		};
			/// what begin() found for @p device
		static QList<Surface> surfacesFor(Element *device);
};

#endif // PANELSNAP_H
