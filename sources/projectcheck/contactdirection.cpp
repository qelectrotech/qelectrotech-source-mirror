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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "contactdirection.h"

#include "../diagramcontext.h"
#include "../qet.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"

namespace {
		/// The way a contact operates in its own drawing: left to right
		/// when its terminals are above and below it, bottom to top when
		/// they are on its sides; (0, 0) when they are both, or fewer
		/// than two: one terminal does not tell a contact's line
	QPoint drawnTo(const Element *element)
	{
		const QList<Terminal *> terminals = element->terminals();
		if (terminals.size() < 2) return QPoint();
		bool north_south = false, east_west = false;
		for (const Terminal *terminal : terminals) {
			if (Qet::isHorizontal(terminal->definitionOrientation()))
				east_west = true;
			else
				north_south = true;
		}
		if (north_south == east_west) return QPoint();
		return north_south ? QPoint(1, 0) : QPoint(0, -1);
	}

		/// @p step turned @p quarters quarter turns clockwise, on a folio
		/// whose y goes down
	QPoint turned(QPoint step, int quarters)
	{
		for (int i = 0 ; i < ((quarters % 4) + 4) % 4 ; ++i)
			step = QPoint(-step.y(), step.x());
		return step;
	}

		/// @p step with the mirrors of @p element: about the symbol's own
		/// axes, before it is turned -- a horizontal one swaps left and
		/// right, a vertical one up and down
	QPoint mirrored(QPoint step, const Element *element)
	{
		if (element->hasHorizontalMirror()) step.setX(-step.x());
		if (element->hasVerticalMirror()) step.setY(-step.y());
		return step;
	}
}

bool ContactDirection::isContact(const Element *element)
{
	if (!element || element->linkType() != Element::Slave) return false;
		//What the symbol's file says, not the defaults: a slave whose
		//file gives no state (NO is also what one gets without) is not
		//taken for a contact, nor is a PLC channel
	const DiagramContext kind = element->kindInformations();
	if (!kind.contains(QStringLiteral("state"))) return false;
	if (kind.value(QStringLiteral("type")).toString() == QLatin1String("plc"))
		return false;
	const QString state = kind.value(QStringLiteral("state")).toString();
	return state == QLatin1String("NO") || state == QLatin1String("NC")
			|| state == QLatin1String("SW");
}

QPoint ContactDirection::operatesTo(const Element *element)
{
	if (!isContact(element)) return QPoint();
	return turned(mirrored(drawnTo(element), element),
				  element->orientation());
}

QPoint ContactDirection::operatesToTurned(const Element *element, int quarters)
{
	if (!isContact(element)) return QPoint();
	return turned(mirrored(drawnTo(element), element), quarters);
}

bool ContactDirection::misplaced(const Element *element)
{
	return wrongWay(operatesTo(element));
}

bool ContactDirection::wrongWay(QPoint step)
{
	return step == QPoint(-1, 0) || step == QPoint(0, 1);
}

qreal ContactDirection::nextIecRotation(const Element *element, qreal rotation)
{
	if (!isContact(element)) return rotation + 90;
	const QPoint drawn = mirrored(drawnTo(element), element);
	if (drawn.isNull()) return rotation + 90;
	const int quarters = int(QET::correctAngle(rotation, true)) / 90;
	const bool on_vertical_line = turned(drawn, quarters).x() != 0;
		//The quarter turns giving the IEC way on the other line
	for (int next = 0 ; next < 4 ; ++next) {
		const QPoint step = turned(drawn, next);
		if (on_vertical_line ? step == QPoint(0, -1) : step == QPoint(1, 0))
			return next * 90;
	}
	return rotation + 90;
}
