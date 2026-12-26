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
#include "bomexport.h"

#include "xlsxexport.h"

#include <QSaveFile>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>

#include <utility>

namespace {
QString csvField(QString value)
{
	value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
	return QLatin1Char('"') + value + QLatin1Char('"');
}

}

QByteArray BomExport::csvRecord(const QStringList &values)
{
	QStringList escaped;
	for (const auto &value : values) {
		escaped.append(csvField(value));
	}
	return (escaped.join(QLatin1Char(';')) + QLatin1Char('\n')).toUtf8();
}

QStringList BomExport::defaultColumns()
{
	return {
		QStringLiteral("label"),
		QStringLiteral("designation"),
		QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference"),
		QStringLiteral("model"),
		QStringLiteral("description"),
		QStringLiteral("category"),
		QStringLiteral("quantity"),
		QStringLiteral("voltage_rating"),
		QStringLiteral("current_rating"),
		QStringLiteral("folio"),
		QStringLiteral("notes")
	};
}

/**
	@brief BomExport::junctionFilter
	@return a condition true for every row that is not a junction: a
	terminal-type element with no label and no part data. Some users draw
	the dots and bends where wires branch as their own terminal-type
	symbols, and each one became an empty row of the parts list (#1178).
	A terminal block with a label or a part number is kept.
*/
QString BomExport::junctionFilter()
{
	return QStringLiteral("NOT (element_type = 'terminal' "
						  "AND IFNULL(label, '') = '' "
						  "AND IFNULL(designation, '') = '' "
						  "AND IFNULL(manufacturer, '') = '' "
						  "AND IFNULL(manufacturer_reference, '') = '' "
						  "AND IFNULL(ean, '') = '')");
}

/**
	@brief BomExport::defaultQuery
	@param include_slaves : false leaves out the contact blocks (slave
	elements), which otherwise appear as rows of their own
	@param include_junctions : false leaves out the junctions, see
	junctionFilter()
	@return the query of the parts list
*/
QString BomExport::defaultQuery(bool include_slaves, bool include_junctions)
{
		//Slaves and terminals are included because both are routinely
		//separately orderable hardware. A circuit breaker can carry ten or
		//twenty auxiliary blocks, each with its own order code, and a
		//terminal block is a purchased part in its own right. Neither shares
		//a line with its master: the query is ungrouped, one row per element,
		//so each appears as the distinct item it is.
		//
		//Anything that should not be ordered is kept out by setting
		//exclude_from_bom on the element, which the view already honours --
		//a relay's own auxiliary contact, say.
		//
		//Thumbnails are deliberately left out for now even though ten of
		//them in the shipped examples carry manufacturer and reference data
		//(the assembly-plan mounting-plate symbols), because that has not
		//been asked for and is a separate question. The folio report arrows
		//and the conductor definition stay out because they are not hardware.
		//
		//See discussion #847.
	const QString types = include_slaves
			? QStringLiteral("'simple', 'master', 'slave', 'terminal'")
			: QStringLiteral("'simple', 'master', 'terminal'");
	const QString junctions = include_junctions
			? QString()
			: QStringLiteral(" AND ") + junctionFilter();
	return QStringLiteral("SELECT %1 FROM element_nomenclature_view "
						  "WHERE element_type IN (%2)%3 "
						  "ORDER BY diagram_position, position, label")
			.arg(defaultColumns().join(QStringLiteral(", ")), types, junctions);
}

/**
	@brief BomExport::groupedQuery
	The parts list the way it is ordered: one line per part, however many
	elements use it. Parts are the same when manufacturer, part number and
	unit are. An element with no part number is never merged with another,
	since nothing says they are the same part.
	Elements with no part number, designation or description are not
	parts and stay out, which also keeps out junctions and folio arrows.
	Columns: number (optional), quantity, name, part_number, references
	(optional), manufacturer, unit.
	Idea from PR #1650 by victorienea.

	With options.costing, four more columns: unit_price, total_price,
	labour_time, total_labour, and a last line named options.total_label
	adding up the two totals for the project (#1878 A4). Each element
	counts with its own price and time, times its quantity when
	quantities are added up, so two elements of one part priced
	differently still give the right total; the unit price and time are
	shown only when every element of the part gives the same one. An
	element with no price adds nothing, and an auxiliary block never has
	one (#1883). Written with at most four decimals, like the fields
	themselves.
	@param options
	@return the SQL, to run on element_nomenclature_view (and qet_cables
	when options.cables says so)
*/
QString BomExport::groupedQuery(const GroupedOptions &options)
{
		//The main part and each auxiliary block, as the same set of columns.
		//The row number tells two elements with no part number apart.
		//A price or a time is a number or nothing: an empty field must not
		//count as 0, or a part nobody priced would look free. Nor must text
		//that is no plain number ("€12", "1,234.50"): SQLite's CAST would
		//read it as 0 or 1.234, so it counts as no price.
	const auto number = [](const QString &field) {
		const QString value = QStringLiteral("REPLACE(TRIM(%1), ',', '.')").arg(field);
		return QStringLiteral(
			"CASE WHEN %1 GLOB '*[0-9]*' AND %1 NOT GLOB '*[^0-9.]*' "
			"AND %1 NOT GLOB '*.*.*' THEN CAST(%1 AS REAL) END").arg(value);
	};
		//Only read when asked for, so a list without costing runs on a
		//database which has no price columns.
	const QString costing_columns = options.costing
			? QStringLiteral("%1 AS price, %2 AS labour, ")
				.arg(number(QStringLiteral("unit_price")),
					 number(QStringLiteral("labour_time")))
			: QString();
	const auto part = [&](const QString &suffix) {
		return QStringLiteral(
			"SELECT TRIM(COALESCE(manufacturer%1, '')) AS manufacturer, "
			"TRIM(COALESCE(manufacturer_reference%1, '')) AS article, "
			"%3"
			"COALESCE(NULLIF(TRIM(description%1), ''), designation%1, '') AS name, "
			"label, TRIM(COALESCE(unity%1, '')) AS unit, "
			"CAST(REPLACE(COALESCE(NULLIF(TRIM(quantity%1), ''), '1'), ',', '.') AS REAL) AS qty, "
			"%2"
			"'row:' || CAST(ROW_NUMBER() OVER () AS TEXT) || ':%1' AS item_key "
			"FROM element_nomenclature_view "
			"WHERE TRIM(COALESCE(manufacturer_reference%1, '')) <> '' "
			"OR TRIM(COALESCE(designation%1, '')) <> '' "
			"OR TRIM(COALESCE(description%1, '')) <> ''")
				.arg(suffix,
						//An auxiliary block has no price or time of its own
					 (options.costing && !suffix.isEmpty())
						 ? QStringLiteral("NULL AS price, NULL AS labour, ")
						 : costing_columns,
					 options.by_article_number
						 ? QStringLiteral("TRIM(COALESCE(designation%1, '')) AS article_number, ")
							   .arg(suffix)
						 : QString());
	};
	QString source = part(QString());
	if (options.auxiliaries)
	{
		for (int i = 1 ; i <= 4 ; ++i) {
			source += QStringLiteral(" UNION ALL ")
					+ part(QStringLiteral("_auxiliary%1").arg(i));
		}
	}
		//A cable is bought like any other part: one of it per cable, named
		//by its type, listed under its own designation. Only a cable with an
		//order or an article number is one -- a cable says nothing else about
		//being ordered, and a parts list of every drawn cable with nothing to
		//order it by would only be noise. Its length is free text, so it is not added up.
	if (options.cables)
	{
		source += QStringLiteral(
			" UNION ALL SELECT TRIM(COALESCE(manufacturer, '')) AS manufacturer, "
			"TRIM(COALESCE(article, '')) AS article, ")
			+ (options.by_article_number
			   ? QStringLiteral("TRIM(COALESCE(article_number, '')) AS article_number, ")
			   : QString())
			+ QStringLiteral(
			"COALESCE(NULLIF(TRIM(type), ''), designation, '') AS name, "
			"designation AS label, '' AS unit, 1.0 AS qty, ")
			//A cable has no price or time of its own either
			+ (options.costing ? QStringLiteral("NULL AS price, NULL AS labour, ") : QString())
			+ QStringLiteral("'cable:' || cable_uuid AS item_key "
			"FROM qet_cables WHERE TRIM(COALESCE(article, '')) <> '' "
			"OR TRIM(COALESCE(article_number, '')) <> ''");
	}

		//How many of an element one line counts: its quantity field, or
		//one when the rows are counted rather than added up
	const QString times = options.sum_quantity ? QStringLiteral("qty * ")
											   : QString();
		//The same unit value on every element of the part, or nothing
	const auto same = [](const QString &field) {
		return QStringLiteral(
			"CASE WHEN COUNT(%1) = COUNT(*) AND MIN(%1) = MAX(%1) "
			"THEN ROUND(MIN(%1), 4) END").arg(field);
	};
	const QString grouped_costing = options.costing
			? QStringLiteral(", %1 AS unit_price, ROUND(SUM(%3price), 4) AS total_price, "
							 "%2 AS labour_time, ROUND(SUM(%3labour), 4) AS total_labour")
				.arg(same(QStringLiteral("price")), same(QStringLiteral("labour")), times)
			: QString();

	const QString quantity = options.sum_quantity ? QStringLiteral("SUM(qty)")
												  : QStringLiteral("COUNT(*)");
		//By article number, the manufacturer and the order number only tell
		//about the line: all of them are shown when its parts disagree, and
		//with several manufacturers each order number names its own
	const QString grouped = options.by_article_number
		? QStringLiteral(
			"SELECT p.article_number, "
			"COALESCE(GROUP_CONCAT(DISTINCT NULLIF(p.manufacturer, '')), '') AS manufacturer, "
			"COALESCE(CASE WHEN COUNT(DISTINCT NULLIF(p.manufacturer, '')) > 1 "
			"OR COUNT(DISTINCT CASE WHEN p.article <> '' THEN p.manufacturer END) > 1 "
			"THEN GROUP_CONCAT(DISTINCT CASE WHEN p.article <> '' "
			"THEN TRIM(p.manufacturer || ' ' || p.article) END) "
			"ELSE GROUP_CONCAT(DISTINCT NULLIF(p.article, '')) END, '') AS article, "
			"MIN(p.name) AS name, p.unit AS unit, %1 AS qty, "
			"GROUP_CONCAT(DISTINCT p.label) AS refs%3 FROM (%2) p "
			"GROUP BY p.article_number, p.unit, "
			"CASE WHEN p.article_number = '' THEN p.manufacturer ELSE '' END, "
			"CASE WHEN p.article_number = '' THEN p.article ELSE '' END, "
			"CASE WHEN p.article_number = '' AND p.article = '' "
			"THEN COALESCE(p.label, '') || p.item_key ELSE '' END")
				.arg(quantity, source, grouped_costing)
		: QStringLiteral(
			"SELECT manufacturer, article, MIN(name) AS name, unit, %1 AS qty, "
			"GROUP_CONCAT(DISTINCT label) AS refs%3 FROM (%2) "
			"GROUP BY manufacturer, article, unit, "
			"CASE WHEN TRIM(article) = '' THEN COALESCE(label, '') || item_key ELSE '' END")
				.arg(quantity, source, grouped_costing);
	const QString first_key = options.by_article_number
			? QStringLiteral("article_number, ") : QString();
	const QString number_column = options.by_article_number
			? QStringLiteral("order_number") : QStringLiteral("part_number");

	QStringList columns;
	if (options.numbering) {
		columns << QStringLiteral("ROW_NUMBER() OVER (ORDER BY %1manufacturer, article, name, refs) AS number")
				   .arg(first_key);
	}
	columns << QStringLiteral("qty AS quantity")
			<< QStringLiteral("name");
	if (options.by_article_number) {
		columns << QStringLiteral("article_number");
	}
	columns << QStringLiteral("article AS ") + number_column;
	if (options.references) {
		columns << QStringLiteral("refs AS \"references\"");
	}
	columns << QStringLiteral("manufacturer") << QStringLiteral("unit");

	if (!options.costing) {
		return QStringLiteral("SELECT %1 FROM (%2) ORDER BY %3manufacturer, article, name, refs")
				.arg(columns.join(QStringLiteral(", ")), grouped, first_key);
	}

		//Written out as a plain decimal, at most four places and no
		//trailing zeros: read back as a double, 0.0001 would print as
		//"1e-04" in the file.
	const auto decimal = [](const QString &value) {
		return QStringLiteral(
			"CASE WHEN %1 IS NULL THEN NULL "
			"ELSE RTRIM(RTRIM(PRINTF('%.4f', %1), '0'), '.') END").arg(value);
	};
	columns << decimal(QStringLiteral("unit_price")) + QStringLiteral(" AS unit_price")
			<< decimal(QStringLiteral("total_price")) + QStringLiteral(" AS total_price")
			<< decimal(QStringLiteral("labour_time")) + QStringLiteral(" AS labour_time")
			<< decimal(QStringLiteral("total_labour")) + QStringLiteral(" AS total_labour");
	const QString parts = QStringLiteral(
		"SELECT %1, refs AS sort_refs, 0 AS last_line FROM (%2)")
			.arg(columns.join(QStringLiteral(", ")), grouped);

		//The last line: the same columns, empty but for its name and the
		//two totals. TOTAL() gives 0 rather than nothing when no part has
		//a price, which is the honest sum of no prices.
	QStringList total;
	if (options.numbering) total << QStringLiteral("NULL");
	total << QStringLiteral("NULL")
		  << QStringLiteral("'%1'").arg(QString(options.total_label)
											.replace(QLatin1Char('\''), QStringLiteral("''")))
		  << QStringLiteral("NULL");
	if (options.by_article_number) total << QStringLiteral("NULL");
	if (options.references) total << QStringLiteral("NULL");
	total << QStringLiteral("NULL") << QStringLiteral("NULL")
		  << QStringLiteral("NULL") << decimal(QStringLiteral("TOTAL(total_price)"))
		  << QStringLiteral("NULL") << decimal(QStringLiteral("TOTAL(total_labour)"))
		  << QStringLiteral("NULL") << QStringLiteral("1");
	const QString sum = QStringLiteral("SELECT %1 FROM (%2)")
			.arg(total.join(QStringLiteral(", ")), grouped);

		//The columns again, by name, to leave the sort key out
	QStringList names;
	for (const QString &column : std::as_const(columns)) {
		names << column.section(QStringLiteral(" AS "), -1);
	}
	return QStringLiteral(
		"SELECT %1 FROM (%2 UNION ALL %3) ORDER BY last_line, %4manufacturer, %5, name, sort_refs")
			.arg(names.join(QStringLiteral(", ")), parts, sum, first_key, number_column);
}

bool BomExport::isNumber(const QVariant &value)
{
	switch (value.metaType().id()) {
		case QMetaType::Int: case QMetaType::UInt:
		case QMetaType::LongLong: case QMetaType::ULongLong:
		case QMetaType::Double:
			return true;
		default:
			return false;
	}
}

QByteArray BomExport::toCsv(QSqlQuery &query, const QStringList &headers,
							bool include_headers, int *row_count,
							QSet<int> *number_columns)
{
	QByteArray csv("\xEF\xBB\xBF");
	if (include_headers) {
		csv += csvRecord(headers);
	}
	const int count = query.record().count();
		//A column of numbers is a quantity, price or time of the parts
		//list, or one the database gave only numbers (or nothing) for;
		//never a label
	static const QSet<QString> number_fields {
		QStringLiteral("number"), QStringLiteral("quantity"),
		QStringLiteral("unit_price"), QStringLiteral("total_price"),
		QStringLiteral("labour_time"), QStringLiteral("total_labour")};
	QList<bool> numbers(count, true), any(count, false);
	int rows = 0;
	while (query.next())
	{
		QStringList values;
		for (int i = 0; i < count; ++i) {
			const QVariant value = query.value(i);
			values.append(value.toString());
			if (!query.isNull(i)) {
				any[i] = true;
				numbers[i] = numbers.at(i) && isNumber(value);
			}
		}
		csv += csvRecord(values);
		++rows;
	}
	if (row_count) {
		*row_count = rows;
	}
	if (number_columns) {
		number_columns->clear();
		const QSqlRecord record = query.record();
		for (int i = 0; i < count; ++i) {
			if ((numbers.at(i) && any.at(i))
					|| number_fields.contains(record.fieldName(i))) {
				number_columns->insert(i);
			}
		}
	}
	return csv;
}

bool BomExport::writeCsv(const QString &file_path, const QByteArray &csv,
						 QString *error, const QSet<int> &number_columns)
{
	if (error) {
		error->clear();
	}
	if (XlsxExport::isXlsxPath(file_path)) {
		return XlsxExport::writeFromCsv(file_path, csv, error, number_columns);
	}
	QSaveFile file(file_path);
	if (!file.open(QIODevice::WriteOnly) || file.write(csv) != csv.size())
	{
		if (error) {
			*error = file.errorString();
		}
		file.cancelWriting();
		return false;
	}
	if (!file.commit())
	{
		if (error) {
			*error = file.errorString();
		}
		return false;
	}
	return true;
}
