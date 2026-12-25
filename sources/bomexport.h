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
#ifndef BOMEXPORT_H
#define BOMEXPORT_H

#include <QByteArray>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariant>

class QSqlQuery;

namespace BomExport
{
	QStringList defaultColumns();
	QString defaultQuery(bool include_slaves = true,
						 bool include_junctions = true);
	QString junctionFilter();

		/// What the grouped parts list shows, see groupedQuery()
	struct GroupedOptions
	{
			/// Add up each part's quantity field; false counts the rows
		bool sum_quantity = true;
			/// A column with the labels of the elements using the part
		bool references = true;
			/// A first column numbering the lines
		bool numbering = true;
			/// The auxiliary blocks of an element are parts of their own
		bool auxiliaries = true;
			/// Unit price, labour time and their totals per part, and a
			/// last line adding them up for the project (#1878 A4)
		bool costing = false;
			/// The name of that last line
		QString total_label = QStringLiteral("Total");
			/// The cables which have an order or an article number are
			/// parts too, one each, read from qet_cables
		bool cables = true;
			/// One line per article number and unit instead of
			/// manufacturer, order number and unit (#2145). A part without an article number is
			/// grouped as before. The list gets a column article_number,
			/// and part_number is named order_number.
		bool by_article_number = false;
	};
	QString groupedQuery(const GroupedOptions &options = GroupedOptions());
		/// One CSV record: every field quoted, ';' between them, '\n'
		/// after -- the format every CSV export of this program writes.
		/// Public so a list which is not read from the project database
		/// (the cable list) writes the same bytes.
	QByteArray csvRecord(const QStringList &values);
		/// @p number_columns, when given, is set to the 0-based columns
		/// of numbers, for writeCsv(): the quantity, number, prices and
		/// times of the parts list, and any the database gave only
		/// numbers for (isNumber())
	QByteArray toCsv(QSqlQuery &query, const QStringList &headers,
					 bool include_headers = true, int *row_count = nullptr,
					 QSet<int> *number_columns = nullptr);
		/// True when @p value, as a query gives it, is a number rather
		/// than text: 2.0 computed by SQL, not '2' stored as a label
	bool isNumber(const QVariant &value);
		/// Writes @p csv to @p file_path; a path ending in .xlsx gets an
		/// Excel workbook of the same rows instead (XlsxExport, #1990),
		/// every cell text but in @p number_columns
	bool writeCsv(const QString &file_path, const QByteArray &csv,
				  QString *error = nullptr,
				  const QSet<int> &number_columns = {});
}

#endif // BOMEXPORT_H
