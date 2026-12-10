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
#ifndef BORDERCELLLABELS_H
#define BORDERCELLLABELS_H

#include <QString>

/// The labels the border of a folio writes on its rows and columns, shared
/// by BorderTitleBlock::draw() and the cell rulers of DiagramView so the
/// two cannot disagree. Header-only so it can be unit-tested directly --
/// see tests/qttest/tst_bordercelllabels.cpp.
namespace BorderCellLabels {

	/// Default of the "border-columns_0" setting (number the columns from 0),
	/// read by the sheet, the rulers, the positions and the settings page, so
	/// that a fresh install draws what the settings page shows.
	inline constexpr bool defaultColumnsFromZero = false;

	/// @return the letters rows are labelled with: all 26, or without I and
	/// O when \a skip_i_and_o (IEC 61082-1 5.7.3.4: they read like 1 and 0).
	inline QLatin1String rowLetters(bool skip_i_and_o)
	{
		return skip_i_and_o ? QLatin1String("ABCDEFGHJKLMNPQRSTUVWXYZ")
				    : QLatin1String("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
	}

	/// @return the label of row \a row, counted from 1: A..Z, then AA, AB...
	/// (the sequence BorderTitleBlock::incrementLetters() walks through).
	/// When \a skip_i_and_o, no label holds an I or an O: H, J... Z, AA, AB...,
	/// which incrementLetters() does not know.
	inline QString rowLabel(int row, bool skip_i_and_o = false)
	{
		const QLatin1String letters = rowLetters(skip_i_and_o);
		const int base = int(letters.size());
		QString label;
		while (row > 0) {
			--row;
			label.prepend(QChar(letters.at(row % base)));
			row /= base;
		}
		return label;
	}

	/// @return the row \a label names, counted from 1: the reverse of
	/// rowLabel(), case ignored. 0 when \a label is not one rowLabel() can
	/// write, or names a row past \a max_row.
	inline int rowNumber(const QString &label, bool skip_i_and_o = false,
			     int max_row = 1000000)
	{
		const QLatin1String letters = rowLetters(skip_i_and_o);
		int row = 0;
		for (const QChar c : label) {
			const int digit = int(letters.indexOf(c.toUpper())) + 1;
			if (digit == 0)
				return 0;
			row = row * int(letters.size()) + digit;
			if (row > max_row)
				return 0;
		}
		return row;
	}

	/// @return the label of column \a column, counted from 1. When
	/// \a starts_at_zero (the "border-columns_0" setting) the first column
	/// is labelled 0.
	inline QString columnLabel(int column, bool starts_at_zero)
	{
		return QString::number(starts_at_zero ? column - 1 : column);
	}
}

#endif // BORDERCELLLABELS_H
