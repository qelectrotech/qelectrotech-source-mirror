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
#ifndef XLSXEXPORT_H
#define XLSXEXPORT_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

/**
	@brief The XlsxExport namespace
	Writes a list export as an Excel workbook (.xlsx) instead of a CSV
	file (#1990).

	Excel opening a CSV file guesses what each cell is: a label such as
	-K1 or +A1-Q2 becomes a formula (shown as 0 or an error), 1-2 a date,
	01 loses its zero and 1E3 becomes 1000. Saved again from Excel, the
	file keeps the wrong value. In a workbook every cell says what it is,
	so these stay text. A cell is written as a number only when Excel
	would show it exactly as written (12, 0.5, -3; 11 characters at most,
	so a code such as an EAN stays text), and only in a column where every
	cell under the heading is one, so quantities and prices can still be
	added up while terminal numbers 1, 2, 10 next to 1a all stay text.
	Prices and totals are computed with a point (12.5) in every language.

	An export whose CSV quotes its fields (BomExport::csvRecord()) hands
	over those bytes (writeFromCsv()), so the two files always hold the
	same rows. One that writes its fields unquoted (the wiring list, the
	wire numbers) hands over its rows (writeRows()): read back, a ';' or
	a line break inside one of its fields would split the cell.

	The dialog helper savePath() is in xlsxexportdialog.h, so that this
	writer needs no Qt Widgets.
*/
namespace XlsxExport
{
		/// The CSV list exports of this program, read back into rows:
		/// ';' between fields, quoted or not, "" inside quotes, an
		/// optional byte order mark. An unquoted field holding ';' or a
		/// line break cannot be told apart from two fields or two rows:
		/// such an export uses writeRows() instead
	QList<QStringList> parseCsv(const QByteArray &csv);

		/// True when Excel shows @p value as a number exactly as written
	bool isPlainNumber(const QString &value);

		/// The worksheet (xl/worksheets/sheet1.xml) holding @p rows
	QByteArray sheetXml(const QList<QStringList> &rows);

	bool write(const QString &path, const QList<QStringList> &rows,
			   const QString &sheet_name, QString *error = nullptr);
		/// write() with the file's name as the sheet name
	bool writeRows(const QString &path, const QList<QStringList> &rows,
				   QString *error = nullptr);
	bool writeFromCsv(const QString &path, const QByteArray &csv,
					  QString *error = nullptr);

		/// True when @p path names a workbook (ends in .xlsx)
	bool isXlsxPath(const QString &path);

		/// The filter of a save dialog for workbooks
	QString fileFilter();
		/// @p csv_filter, then the workbook filter, for a save dialog
	QString fileFilters(const QString &csv_filter);
		/// @p path with the extension of the filter picked in the save
		/// dialog, when the name typed has none or the other one
	QString withSuffix(const QString &path, const QString &selected_filter);
}

#endif // XLSXEXPORT_H
