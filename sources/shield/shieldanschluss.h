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

	The symbol draws nothing of its own: QET draws the connection point
	itself, as it draws every terminal -- the short stub of the terminal
	in the colour of the wire once one is attached. The terminal sits on
	the origin of the symbol, which is where the shield's line ends and
	what the first click placed, so turning the symbol turns the stub
	while the point itself stays where it was clicked.

	It is no Klemme (link_type simple): it is the point a shield is wired
	from, and it stays out of the terminal lists and the terminal strips.
*/
namespace ShieldAnschluss
{
	///Where the symbol lives in @a project's embedded collection,
	///written there the first time a shield needs one
	ElementsLocation locationIn(QETProject *project);

	///Wire the connection point of @a element the way a symbol placed
	///by hand is wired: the project's automatic wiring when it keeps
	///wires up to date, and otherwise the button which switches the
	///automatic creation of conductors on and off. Everything it does
	///goes to @a step, so the wire leaves and comes back with the step
	///it belongs to.
	void wireConnectionPoint(QETProject *project, Diagram *diagram,
							 Element *element, QUndoCommand *step);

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
