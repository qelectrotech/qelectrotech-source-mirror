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
#ifndef LINEWIDTHBOX_H
#define LINEWIDTHBOX_H

#include <QtGlobal>

class QComboBox;
class QDoubleSpinBox;
class QWidget;

/**
	@brief LineWidthBox
	The width field of a property widget (wires, sheet shapes). Widths are
	stored in px; in a project drawn to scale (millimetres) the field shows
	and takes mm with two decimals, with the ISO 128-20 widths as presets
	in a combo box beside it. Anywhere else it is as it always was. The
	functions work on a QDoubleSpinBox, with \p px_per_mm = the project's
	pixels per millimetre (QETProject::paperPxPerMm()) when it is drawn to
	scale, 0 for px.
*/
namespace LineWidthBox {
		/// The least width typed in mm. Not the least of the px range: at
		/// M = 5 that is 0.1 mm, below the 0.13 mm of ISO 128-20
	constexpr qreal minimumMm = 0.1;
		/// Put the combo box of the ISO 128-20 widths beside \p sb, in the
		/// grid it is in; hidden until configure() is given mm. Choosing a
		/// preset types it in \p sb.
	QComboBox *addPresets(QDoubleSpinBox *sb, QWidget *parent);
		/// Range, decimals, step and suffix of \p sb for \p px_per_mm, with
		/// the range \p px_min to \p px_max and \p px_decimals for px;
		/// shows \p presets (may be null) only for mm
	void configure(QDoubleSpinBox *sb, QComboBox *presets, qreal px_per_mm,
				   qreal px_min, qreal px_max, int px_decimals);
		/// Show the width \p px in \p sb
	void setPx(QDoubleSpinBox *sb, qreal px_per_mm, qreal px);
		/// Show that the widths of a selection differ: in mm the box reads
		/// "Various" and holds 0, which apply never uses; in px it shows
		/// the least width, as it always did
	void setMixed(QDoubleSpinBox *sb, qreal px_per_mm);
		/// What \p sb shows for a width of \p px, as a number to compare
	qreal shown(qreal px_per_mm, qreal px);
		/// The width \p sb stands for, in px. A \p stored_px that the box
		/// does not show to the last decimal (1.3 px is 0.325 mm) is kept
		/// as it is until another is typed. 0 for the mixed state.
	qreal px(const QDoubleSpinBox *sb, qreal px_per_mm, qreal stored_px);
}

#endif
