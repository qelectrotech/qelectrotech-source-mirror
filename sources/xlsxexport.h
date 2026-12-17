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
#include <QSet>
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
	so these stay text, formatted as Text, so a label typed over one in
	Excel (01 over 1) stays text too.

	Every cell is text unless the export says its column holds numbers:
	the quantities and prices the parts list computes, which can then be
	added up. A label that looks like a number (terminal 1, wire 1.5)
	stays as written, in every language. Even in a number column, a cell
	Excel would not show as written (01, 1E3, more than 11 characters)
	stays text.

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

		/// The worksheet (xl/worksheets/sheet1.xml) holding @p rows, the
		/// 0-based @p number_columns as numbers
	QByteArray sheetXml(const QList<QStringList> &rows,
						const QSet<int> &number_columns = {});

		/// Fails, saying why in @p error, past Excel's 1048576 rows or
		/// 16384 columns
	bool write(const QString &path, const QList<QStringList> &rows,
			   const QString &sheet_name, QString *error = nullptr,
			   const QSet<int> &number_columns = {});
		/// write() with the file's name as the sheet name
	bool writeRows(const QString &path, const QList<QStringList> &rows,
				   QString *error = nullptr,
				   const QSet<int> &number_columns = {});
	bool writeFromCsv(const QString &path, const QByteArray &csv,
					  QString *error = nullptr,
					  const QSet<int> &number_columns = {});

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
