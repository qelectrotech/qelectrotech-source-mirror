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
#ifndef CONTACTDIRECTION_H
#define CONTACTDIRECTION_H

#include <QPoint>

class Element;

/**
	@brief The ContactDirection namespace
	IEC 61082-1, 7.4.4.4: a contact operates from left to right on a
	vertical line, and from bottom to top on a horizontal one.

	A contact is a slave symbol whose file gives it a state (NO, NC,
	changeover), with two terminals or more, the PLC channels left out. A symbol of the collection is drawn the IEC
	way: one whose terminals are above and below it operates from left to
	right, one whose terminals are on its sides from bottom to top. Where
	it operates on the folio comes from that, its mirrors (about its own
	axes, before it is turned: Element::setMirror()) and its rotation.
*/
namespace ContactDirection
{
		/// Whether @p element is a contact
	bool isContact(const Element *element);

		/// The way @p element operates on the folio, a unit step: (1, 0)
		/// left to right, (0, -1) bottom to top; (0, 0) for a symbol
		/// that is no contact or has no terminal to tell its line
	QPoint operatesTo(const Element *element);

		/// The way a contact drawn as @p element operates once turned
		/// @p quarters quarter turns clockwise, with its mirrors
	QPoint operatesToTurned(const Element *element, int quarters);

		/// Whether @p element is a contact operating from right to left
		/// or from top to bottom
	bool misplaced(const Element *element);

		/// Whether @p step (operatesTo()) is from right to left or from
		/// top to bottom
	bool wrongWay(QPoint step);

		/// The rotation, in degrees, Space gives a contact being placed
		/// whose rotation is @p rotation when the project asks for the
		/// IEC way: from operating left to right on a vertical line to
		/// operating upwards on a horizontal one, and back
	qreal nextIecRotation(const Element *element, qreal rotation);
}

#endif // CONTACTDIRECTION_H
