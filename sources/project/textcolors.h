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
#ifndef TEXTCOLORS_H
#define TEXTCOLORS_H

#include <QColor>

class QDomElement;

/**
	@brief The TextColors struct
	The colors a project draws the texts with that have no color of their
	own: those of its cables, and the label of a terminal strip at its
	first terminal (Project properties > General). An invalid color is
	black, as these texts always were; black itself is kept as invalid, so
	a project that chose nothing saves as before.
*/
struct TextColors
{
		/// The name of a cable
	QColor cable_designation;
		/// Its other texts: installation, location, type, length and the
		/// references to other folios
	QColor cable_texts;
		/// The names of its cores, not the slashes they stand beside
	QColor cable_cores;
		/// The label of a terminal strip (TerminalStripLabels)
	QColor strip_label;

	static QColor chosen(const QColor &color);
	static QColor shown(const QColor &color);

	void toXml(QDomElement &parent) const;
	static TextColors fromXml(const QDomElement &parent);

	bool operator==(const TextColors &other) const;
	bool operator!=(const TextColors &other) const { return !(*this == other); }
};

#endif // TEXTCOLORS_H
