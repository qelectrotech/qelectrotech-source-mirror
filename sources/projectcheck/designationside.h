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
#ifndef DESIGNATIONSIDE_H
#define DESIGNATIONSIDE_H

#include <QList>

class DynamicElementTextItem;
class Element;
class QUndoCommand;

/**
	@brief The DesignationSide namespace
	IEC 61082-1, 7.1.6.1: the designation of a symbol stands to the left
	of it on a vertical line, and above it on a horizontal one, never to
	the right (where the mechanical links and the cross references go).

	Which line a symbol is on is read from its terminals as they face on
	the folio: all north or south, a vertical line; all east or west, a
	horizontal one. A symbol with terminals both ways, or none, is on no
	line, and nothing here concerns it.

	Its designation is each text of its own that shows its label, in a
	text group or not: the label field, or a composite text with
	%{label}, %{structure_id} or %{structure_id_full}, unless the user
	hid it (a text hidden only by View > Show still counts). A folio
	report has none: its text says where its other end is.

	A designation is on the wrong side when it stands level with the
	body of the symbol and starts past its middle: its left edge right
	of the middle on a vertical line, its top below the middle on a
	horizontal one. A designation above a vertical symbol, or beside a
	horizontal one, is not reported.
*/
namespace DesignationSide
{
	enum class Line { None, Vertical, Horizontal };

		/// The line @p element is on, from its terminals
	Line lineOf(const Element *element);

		/// The texts showing the designation of @p element
	QList<DynamicElementTextItem *> designationTexts(
			const Element *element);

		/// The line @p element is on when a designation written on it
		/// stands on the wrong side, else Line::None: what the check
		/// (ProjectCheck::Kind::DesignationSide) reports
	Line misplaced(const Element *element);

		/// When a designation of @p element stands on the wrong side --
		/// an empty one too, which fills in where it stands -- place the
		/// texts of the symbol left of it on a vertical line, or above it
		/// on a horizontal one (SymbolTextPlacement), the commands as
		/// children of @p parent. Returns whether it did.
	bool moveToSide(Element *element, QUndoCommand *parent);

		/// moveToSide() for a symbol just placed, when its project asks
		/// for it (QETProject::designationLeftOrAbove()): what every way
		/// of placing a symbol calls
	bool onPlacing(Element *element, QUndoCommand *parent);
}

#endif // DESIGNATIONSIDE_H
