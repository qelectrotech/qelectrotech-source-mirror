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

/**
	@brief The DesignationSide namespace
	IEC 61082-1, 7.1.6.1: the designation of a symbol stands to the left of
	it on a vertical line, and above it on a horizontal one, never to the
	right (where the mechanical links and the cross references go).

	Which line a symbol is on is read from its terminals as they face on
	the folio: all north or south, a vertical line; all east or west, a
	horizontal one. A symbol with terminals both ways, or none, is on no
	line, and nothing here concerns it. Its designation is each visible
	text of its own (not in a group) that shows its label: the label
	field, or a composite text with %{label}, %{structure_id} or
	%{structure_id_full}. A folio report has none: its text is where its
	other end is.

	misplaced() is the check (ProjectCheck::Kind::DesignationSide);
	moveToSide() is what a symbol placed gets when
	QETProject::designationLeftOrAbove() is on.
*/
namespace DesignationSide
{
	enum class Line { None, Vertical, Horizontal };

		/// The line @p element is on, from its terminals
	Line lineOf(const Element *element);

		/// The texts showing the designation of @p element
	QList<DynamicElementTextItem *> designationTexts(const Element *element);

		/// The designation of @p element stands to the right of it on a
		/// vertical line, or below it on a horizontal one
	bool misplaced(const Element *element);

		/// Move the designation of @p element to the left of it on a
		/// vertical line, or above it on a horizontal one, set to grow
		/// away from the symbol. A designation already there, or a symbol
		/// on no line, is left as it is. Returns whether a text moved.
	bool moveToSide(Element *element);
}

#endif // DESIGNATIONSIDE_H
