// SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef CIRCUITBUILDER_H
#define CIRCUITBUILDER_H

#include "circuittype.h"

#include <QList>

class Diagram;
class DiagramContent;
class QGraphicsItem;

/**
	Making a circuit type out of a drawing, and the drawing of an instance
	out of its type (CIRCUIT-MACROS-SCOPE.md 4.1, 4.2).
*/
namespace CircuitBuilder
{
		/// A type made of the items selected on @p diagram, named @p name:
		/// their drawing as a copy writes it, an id per item, the
		/// variables its texts name as ${name}, and a port for every
		/// terminal of a selected symbol with no wire to another selected
		/// one. Null when no symbol is selected.
	CircuitType makeType(Diagram *diagram, const QString &name);

		/// The drawing of @p instance: the type's, each ${name} replaced
		/// by the instance's value, each item given the uuid the instance
		/// draws it with, and the wires and links inside the type pointed
		/// at those uuids
	QDomDocument instanceContent(const CircuitType &type, const CircuitInstance &instance);

		/// Put the drawing of @p instance on @p diagram, its top left
		/// corner at the instance's origin. @p content gets what was added.
		/// Nothing goes on the undo stack: see InsertCircuitInstanceCommand.
	bool place(Diagram *diagram, const CircuitType &type, const CircuitInstance &instance,
			   DiagramContent *content);

		/// The items of @p diagram that @p instance drew and that are still there
	QList<QGraphicsItem *> items(Diagram *diagram, const CircuitType &type,
								 const CircuitInstance &instance);

		/// @p text with each ${name} replaced by what @p instance gives it
	QString substitute(const QString &text, const CircuitType &type,
					   const CircuitInstance &instance);
}

#endif // CIRCUITBUILDER_H
