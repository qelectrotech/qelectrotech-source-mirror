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
#ifndef SHIELDANSCHLUSS_H
#define SHIELDANSCHLUSS_H

#include <QPointF>

class QDomDocument;
class QDomElement;
class Diagram;
class Element;
class ElementsLocation;
class QETProject;
class QUndoCommand;

/**
	@brief The connection point (Anschluss) a shield is wired from.

	It is an ordinary symbol of the project's own collection, built here
	rather than taken from the shared collection so that drawing a shield
	needs nothing installed and no second repository: the definition is
	written into the folder "Shield" of the embedded collection the first
	time a shield needs one, the way a generic device is written there.

	Its single terminal sits on the hotspot, so the symbol's position is
	where the wire attaches and where the line of the shield ends; the
	drawing -- a stem and a ring -- hangs the other way, off the terminal.
	It is no Klemme (link_type simple): it is the point a shield is wired
	from, and it stays out of the terminal lists and the terminal strips.
*/
namespace ShieldAnschluss
{
	///Where the symbol lives in @a project's embedded collection,
	///written there the first time a shield needs one
	ElementsLocation locationIn(QETProject *project);

	///Put one on @a diagram at @a pos, turned by @a orientation quarter
	///turns (0 = its terminal upwards), as part of the undo step @a
	///step: added to the folio and wired up the way a symbol placed by
	///hand is, when the project wires symbols automatically.
	///@return the symbol, or nullptr when it could not be built
	Element *place(QETProject *project, Diagram *diagram,
				   const QPointF &pos, int orientation,
				   QUndoCommand *step);
}

#endif // SHIELDANSCHLUSS_H
