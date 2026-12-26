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
#ifndef MOVEDROUTES_H
#define MOVEDROUTES_H

#include <QHash>
#include <QPointF>

class Element;

/**
	@brief The MovedRoutes class
	For an undo step which moves symbols by their position, each by its own
	amount: a wire whose two symbols move by the same amount goes along as it
	is, in a project whose wires keep their route
	(QETProject::keepsWireRoutes()).
*/
class MovedRoutes
{
	public:
		void add(Element *element, const QPointF &offset);
			/// To be called when the symbols have moved, there or back
		void follow(bool back) const;

	private:
		QHash<Element *, QPointF> m_offsets;
};

#endif // MOVEDROUTES_H
