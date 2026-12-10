/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef TERMINALLISTROWS_H
#define TERMINALLISTROWS_H

#include <QByteArray>
#include <QCoreApplication>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

class QETProject;

/**
	@brief The TerminalList class

	The columns and the rows of the terminal list (menu "Lists": the entry
	which puts such a table on a sheet, and the CSV export which writes the
	same table to a file).

	Everything which decides what a terminal list row says lives here, so
	that the table drawn on the sheet and the exported CSV can never
	disagree: one row per terminal symbol of the project, on every folio,
	worked out once and read twice.

	The list reads the symbols themselves, so it works whether or not the
	terminal strip manager was ever used, and says the same about a
	terminal either way; what a strip adds to a terminal (its position in
	the strip, the bridges set by hand there) comes along when the
	terminal sits in one. The values a terminal shows come from the same
	place the manager reads them -- modelRealTerminalData::data() -- so
	the list can never disagree with the manager about what a terminal is.

	The rows are ordered terminal strip by terminal strip -- the part of
	the label before the last colon, "-X4" of "-X4:12" -- and by label
	within one, because that is what lets a table break its pages at the
	strips (#a strip runs over onto the next sheet when it does not fit,
	and the strip after it begins on a sheet of its own).
*/
class TerminalList
{
	Q_DECLARE_TR_FUNCTIONS(TerminalList)

	public:
		struct Column
		{
			/// The name the row hash, the saved file and the CSV use
			QString key;
			/// What the header over the column says
			QString label;
		};

			/// Every column the list can offer, in the order the rows fill it
		static const QList<Column> &allColumns();
			/// The columns a fresh list starts with: all of them
		static const QStringList &defaultKeys();
			/// The header text of one column, empty when the key is not
			/// a column of this list
		static QString labelOf(const QString &key);

			/// One row per terminal symbol of the project, on every
			/// folio, ordered terminal strip by terminal strip and by
			/// label within one. @p groups, when given, receives the
			/// terminal strip each row names (one value per row in the
			/// same order): what a table breaks its pages at, so that a
			/// strip which does not fit on one sheet carries on to the
			/// next and the strip after it begins on a sheet of its own.
			/// With @p plan_order the rows of each strip come in the
			/// order the plan is drawn instead -- folio by folio, then
			/// left to right, the order the terminal strip manager
			/// sorts a strip with -- rather than by label
		static QVector<QMap<QString, QString>> rows(QETProject *project,
													QVector<QString> *groups = nullptr,
													bool plan_order = false);

			/// The whole list as CSV bytes, in the format every CSV
			/// export of this program writes (UTF-8 BOM, ';', every field
			/// quoted): the chosen columns in the given order, the line of
			/// column names included when asked for. Unknown keys are
			/// dropped, and no usable key at all falls back to the default
			/// columns rather than writing a blank file. @p plan_order
			/// sorts the rows the way rows() does
		static QByteArray toCsv(QETProject *project, const QStringList &keys,
								bool include_headers,
								bool plan_order = false);
};

#endif // TERMINALLISTROWS_H
