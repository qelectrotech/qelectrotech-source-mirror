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
#include "xlsxexport.h"

#include "container/qetzip.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

namespace {

	/// Most characters Excel keeps in one cell
constexpr int MaxCellLength = 32767;
	/// Most rows and columns of one Excel sheet
constexpr int MaxRows = 1048576;
constexpr int MaxColumns = 16384;

	/// Excel's column name of the 0-based column @p index: A, B, ... AA
QString columnName(int index)
{
	QString name;
	for (int n = index + 1; n > 0; n = (n - 1) / 26) {
		name.prepend(QChar(u'A' + (n - 1) % 26));
	}
	return name;
}

	/// @p value escaped for XML text and attributes, without the
	/// characters XML 1.0 cannot hold (control characters, unpaired
	/// surrogates), which would make Excel refuse the whole file
QString xmlText(const QString &value)
{
	QString out;
	out.reserve(value.size());
	for (int i = 0; i < value.size(); ++i)
	{
		const QChar c = value.at(i);
		const char16_t u = c.unicode();
		if (c.isHighSurrogate() && i + 1 < value.size()
				&& value.at(i + 1).isLowSurrogate()) {
			out += c;
			out += value.at(++i);
			continue;
		}
		if (c.isSurrogate() || u == 0xFFFE || u == 0xFFFF
				|| (u < 0x20 && u != u'\t' && u != u'\n')) {
			continue; // '\r' too: the line break is the '\n'
		}
		switch (u) {
			case u'&': out += QLatin1String("&amp;"); break;
			case u'<': out += QLatin1String("&lt;"); break;
			case u'>': out += QLatin1String("&gt;"); break;
			case u'"': out += QLatin1String("&quot;"); break;
			default: out += c;
		}
	}
	return out;
}

	/// A sheet name Excel accepts, from the file name @p base
QString sheetName(QString base)
{
	base.remove(QRegularExpression(QStringLiteral("[\\\\/?*:\\[\\]]")));
	base = base.left(31);
		//No ' at either end, even one a space was hiding (' 'a)
	for (QString before; before != base; ) {
		before = base;
		base = base.trimmed();
		while (base.startsWith(QLatin1Char('\''))) base.remove(0, 1);
		while (base.endsWith(QLatin1Char('\''))) base.chop(1);
	}
	if (base.isEmpty()) return QStringLiteral("Sheet1");
		//Excel keeps this name for itself and calls the file damaged
	if (base.compare(QLatin1String("History"), Qt::CaseInsensitive) == 0) {
		return base + QLatin1Char('_');
	}
	return base;
}

const char xml_declaration[] =
		"<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";

QByteArray contentTypes()
{
	return QByteArray(xml_declaration) +
		"<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
		"<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
		"<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
		"<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
		"<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
		"<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
		"</Types>";
}

QByteArray packageRels()
{
	return QByteArray(xml_declaration) +
		"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
		"<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
		"</Relationships>";
}

QByteArray workbook(const QString &sheet_name)
{
	return QByteArray(xml_declaration) +
		"<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\""
		" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
		"<sheets><sheet name=\"" + xmlText(sheet_name).toUtf8() + "\" sheetId=\"1\" r:id=\"rId1\"/></sheets>"
		"</workbook>";
}

QByteArray workbookRels()
{
	return QByteArray(xml_declaration) +
		"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
		"<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
		"<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
		"</Relationships>";
}

	/// Three cell formats: 0 the default, for numbers; 1 "Text" (format
	/// 49, "@"), for every other cell, so that a label typed over one in
	/// Excel (-K2) stays text too; 2 the same, wrapped, for a cell of
	/// several lines, which Excel would otherwise show on one
QByteArray styles()
{
	return QByteArray(xml_declaration) +
		"<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
		"<fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
		"<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill>"
		"<fill><patternFill patternType=\"gray125\"/></fill></fills>"
		"<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
		"<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
		"<cellXfs count=\"3\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
		"<xf numFmtId=\"49\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
		"<xf numFmtId=\"49\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\""
		" applyAlignment=\"1\"><alignment wrapText=\"1\"/></xf></cellXfs>"
		"<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>"
		"</styleSheet>";
}

}

QList<QStringList> XlsxExport::parseCsv(const QByteArray &csv)
{
	QString text = QString::fromUtf8(csv);
	if (text.startsWith(QChar(0xFEFF))) {
		text.remove(0, 1);
	}

	QList<QStringList> rows;
	QStringList row;
	QString field;
	bool quoted = false;      // inside a quoted field
	bool field_start = true;  // nothing of this field read yet
	bool row_started = false;
	for (int i = 0; i < text.size(); ++i)
	{
		const QChar c = text.at(i);
		if (quoted) {
			if (c == QLatin1Char('"')) {
				if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('"')) {
					field += c;
					++i;
				} else {
					quoted = false;
				}
			} else {
				field += c;
			}
			continue;
		}
			//A quote opens a quoted field only as its first character: the
			//wiring list and the wire numbers write their fields unquoted,
			//and a quote inside one (a 1/2" pipe) is just a character
		if (c == QLatin1Char('"') && field_start) {
			quoted = true;
			field_start = false;
			row_started = true;
		} else if (c == QLatin1Char(';')) {
			row << field;
			field.clear();
			field_start = true;
			row_started = true;
		} else if (c == QLatin1Char('\n')) {
			row << field;
			rows << row;
			row.clear();
			field.clear();
			field_start = true;
			row_started = false;
		} else if (c != QLatin1Char('\r')) {
			field += c;
			field_start = false;
			row_started = true;
		}
	}
		//A last line without its '\n'
	if (row_started) {
		row << field;
		rows << row;
	}
	return rows;
}

bool XlsxExport::isPlainNumber(const QString &value)
{
		//No leading zero (01), no '+', no exponent (1E3), no trailing
		//zero after the point (1.50): Excel would show any of them
		//differently from what is written. 11 characters at most: the
		//General format shows a longer number as 4.01121E+12, and a
		//digit string that long is a code (EAN, part number) anyway.
	static const QRegularExpression number(
			QStringLiteral("^-?(0|[1-9][0-9]*)(\\.[0-9]*[1-9])?$"));
	if (value == QLatin1String("-0") || !number.match(value).hasMatch()) {
		return false;
	}
	return value.size() <= 11;
}

QByteArray XlsxExport::sheetXml(const QList<QStringList> &rows,
								const QSet<int> &number_columns)
{
		//Each column as wide as its longest line, within reason
	QList<int> widths;
	for (const QStringList &row : rows) {
		for (int col = 0; col < row.size(); ++col) {
			if (widths.size() <= col) widths << 0;
			for (const QString &line : row.at(col).split(QLatin1Char('\n'))) {
				widths[col] = std::max(widths.at(col), int(line.size()));
			}
		}
	}

	QString xml;
	xml += QLatin1String(xml_declaration);
	xml += QLatin1String(
			"<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">");
	if (!widths.isEmpty()) {
		xml += QLatin1String("<cols>");
		for (int col = 0; col < widths.size(); ++col) {
			xml += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>")
					.arg(col + 1)
					.arg(std::clamp(widths.at(col) + 2, 8, 60));
		}
		xml += QLatin1String("</cols>");
	}
	xml += QLatin1String("<sheetData>");
	for (int r = 0; r < rows.size(); ++r)
	{
		const QString row_number = QString::number(r + 1);
		xml += QLatin1String("<row r=\"") + row_number + QLatin1String("\">");
		const QStringList &row = rows.at(r);
		for (int col = 0; col < row.size(); ++col)
		{
			const QString &value = row.at(col);
			if (value.isEmpty()) {
				continue;
			}
			const QString ref = columnName(col) + row_number;
				//The heading of a number column stays text
			if (number_columns.contains(col) && isPlainNumber(value)) {
				xml += QLatin1String("<c r=\"") + ref + QLatin1String("\"><v>")
						+ value + QLatin1String("</v></c>");
			} else {
				xml += QLatin1String("<c r=\"") + ref
						+ (value.contains(QLatin1Char('\n')) ? QLatin1String("\" s=\"2\"")
																: QLatin1String("\" s=\"1\""))
						+ QLatin1String(" t=\"inlineStr\"><is><t xml:space=\"preserve\">")
						+ xmlText(value.left(MaxCellLength))
						+ QLatin1String("</t></is></c>");
			}
		}
		xml += QLatin1String("</row>");
	}
	xml += QLatin1String("</sheetData></worksheet>");
	return xml.toUtf8();
}

bool XlsxExport::write(const QString &path, const QList<QStringList> &rows,
					   const QString &sheet_name, QString *error,
					   const QSet<int> &number_columns)
{
	if (error) {
		error->clear();
	}
		//Excel calls a sheet past its limits damaged: say so instead
	int columns = 0;
	for (const QStringList &row : rows) columns = std::max(columns, int(row.size()));
	if (rows.size() > MaxRows || columns > MaxColumns) {
		if (error) {
			*error = QCoreApplication::translate(
					"XlsxExport", "Too many rows or columns for an Excel workbook "
								  "(%1 rows and %2 columns at most); save it as CSV instead.")
					.arg(MaxRows).arg(MaxColumns);
		}
		return false;
	}
	const QList<QetZip::Entry> entries {
		{QStringLiteral("[Content_Types].xml"), contentTypes()},
		{QStringLiteral("_rels/.rels"), packageRels()},
		{QStringLiteral("xl/workbook.xml"), workbook(sheetName(sheet_name))},
		{QStringLiteral("xl/_rels/workbook.xml.rels"), workbookRels()},
		{QStringLiteral("xl/styles.xml"), styles()},
		{QStringLiteral("xl/worksheets/sheet1.xml"), sheetXml(rows, number_columns)}
	};
	return QetZip::write(path, entries, error);
}

bool XlsxExport::writeRows(const QString &path, const QList<QStringList> &rows,
						   QString *error, const QSet<int> &number_columns)
{
	return write(path, rows, QFileInfo(path).completeBaseName(), error, number_columns);
}

bool XlsxExport::writeFromCsv(const QString &path, const QByteArray &csv,
							  QString *error, const QSet<int> &number_columns)
{
	return writeRows(path, parseCsv(csv), error, number_columns);
}

bool XlsxExport::isXlsxPath(const QString &path)
{
	return path.endsWith(QLatin1String(".xlsx"), Qt::CaseInsensitive);
}

QString XlsxExport::fileFilter()
{
	return QCoreApplication::translate("XlsxExport", "Excel workbooks (*.xlsx)");
}

QString XlsxExport::fileFilters(const QString &csv_filter)
{
	return csv_filter + QLatin1String(";;") + fileFilter();
}

QString XlsxExport::withSuffix(const QString &path, const QString &selected_filter)
{
		//By its pattern, not its whole text: some native dialogs give the
		//filter back reworded
	if (path.isEmpty() || !selected_filter.contains(QLatin1String("*.xlsx"), Qt::CaseInsensitive)
			|| isXlsxPath(path)) {
		return path;
	}
	QString result = path;
	if (result.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive)) {
		result.chop(4);
	}
	return result + QLatin1String(".xlsx");
}
