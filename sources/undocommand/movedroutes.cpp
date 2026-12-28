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
#include "movedroutes.h"

#include "../diagram.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetproject.h"

#include <QSet>

void MovedRoutes::add(Element *element, const QPointF &offset)
{
	m_offsets.insert(element, offset);
}

void MovedRoutes::follow(bool back) const
{
		//A wire between two terminals of one symbol is listed twice
	QSet<Conductor *> done;
	for (auto it = m_offsets.cbegin() ; it != m_offsets.cend() ; ++it) {
		for (Conductor *conductor : it.key()->conductors()) {
				//Once for each wire: from its first terminal
			if (conductor->terminal1->parentElement() != it.key()
				|| done.contains(conductor)) continue;
			done.insert(conductor);
			const auto other = m_offsets.constFind(
						conductor->terminal2->parentElement());
			if (other == m_offsets.cend()
				|| (other.value() - it.value()).manhattanLength() > 0.01) continue;
			conductor->translateRoute(back ? -it.value() : it.value());
			const Diagram *diagram = conductor->diagram();
			if (diagram && diagram->project()->keepsWireRoutes())
				conductor->updatePath();
		}
	}
}
