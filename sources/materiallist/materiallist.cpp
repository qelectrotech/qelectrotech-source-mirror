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
#include "materiallist.h"

#include <qetinformation.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace {

/**
	@brief Decode a csv file content.
	The material file is written in utf-8 with a BOM, the same way the bill
	of material export does, so spreadsheets open it with the right
	encoding. A file written by hand in the local encoding is still
	decodable: fromUtf8() is only used when the bytes are valid utf-8.
	@param raw
	@return
*/
QString decode(const QByteArray &raw)
{
	if (raw.startsWith("\xEF\xBB\xBF")) {
		return QString::fromUtf8(raw.constData() + 3, raw.size() - 3);
	}

	const QByteArray utf8 = QString::fromUtf8(raw).toUtf8();
	if (utf8 == raw) {
		return QString::fromUtf8(raw);
	}
	return QString::fromLocal8Bit(raw);
}

/**
	@brief Tell whether a file exists and holds something.
	An existing but empty file is the same as no file at all: it can be
	filled with the template without losing anything.
	@param path
	@return
*/
bool hasContent(const QString &path)
{
	const QFileInfo info(path);
	return info.exists() && info.isFile() && info.size() > 0;
}

	//The array of the preferences holding the other lists
const QLatin1String OtherListsKey("elements-collections/material-other-lists");

} // namespace

/**
	@brief MaterialList::settingsKey
	@return the QSettings key holding the path of the material file
*/
QString MaterialList::settingsKey()
{
	return QStringLiteral("elements-collections/material-list-path");
}

/**
	@brief MaterialList::configuredPath
	@return the path of the material file as chosen in the preferences,
	or a null QString when the user never set one.
*/
QString MaterialList::configuredPath()
{
	QSettings settings;
	const QString path = settings.value(settingsKey(), QStringLiteral("default")).toString();
	if (path.isEmpty() || path == QLatin1String("default")) {
		return QString();
	}
	return path;
}

/**
	@brief MaterialList::setConfiguredPath
	Store the path of the material file in the preferences.
	@param path
*/
void MaterialList::setConfiguredPath(const QString &path)
{
	QSettings settings;
	settings.setValue(settingsKey(), path.isEmpty() ? QStringLiteral("default") : path);
}

/**
	@brief MaterialList::otherLists
	@return the lists searched besides the user's own one, those turned off
	included, in the order of the preferences.
*/
QList<MaterialList::OtherList> MaterialList::otherLists()
{
	QList<OtherList> lists;
	QSettings settings;
	const int size = settings.beginReadArray(OtherListsKey);
	for (int i = 0; i < size; ++i)
	{
		settings.setArrayIndex(i);
		OtherList list;
		list.path = settings.value(QStringLiteral("path")).toString();
		list.name = settings.value(QStringLiteral("name")).toString();
		list.used = settings.value(QStringLiteral("used"), true).toBool();
		if (!list.path.isEmpty()) {
			lists.append(list);
		}
	}
	settings.endArray();
	return lists;
}

/**
	@brief MaterialList::usedOtherLists
	@return the other lists which are turned on
*/
QList<MaterialList::OtherList> MaterialList::usedOtherLists()
{
	QList<OtherList> lists = otherLists();
	lists.removeIf([](const OtherList &list) {return !list.used;});
	return lists;
}

/**
	@brief MaterialList::setOtherLists
	Store the other lists in the preferences.
	@param lists
*/
void MaterialList::setOtherLists(const QList<OtherList> &lists)
{
	QSettings settings;
	settings.remove(OtherListsKey);
	if (lists.isEmpty()) {
		return;
	}
	settings.beginWriteArray(OtherListsKey, int(lists.size()));
	for (int i = 0; i < lists.size(); ++i)
	{
		settings.setArrayIndex(i);
		settings.setValue(QStringLiteral("path"), lists.at(i).path);
		settings.setValue(QStringLiteral("name"), lists.at(i).name);
		settings.setValue(QStringLiteral("used"), lists.at(i).used);
	}
	settings.endArray();
}

/**
	@brief MaterialList::listName
	@param other_list MaterialRecord::other_list
	@return the name to show for the list a record comes from
*/
QString MaterialList::listName(const QString &other_list)
{
	if (other_list.isEmpty()) {
		return QCoreApplication::translate("MaterialList", "My list");
	}
	const QList<OtherList> lists = otherLists();
	for (const OtherList &list : lists) {
		if (list.path == other_list && !list.name.trimmed().isEmpty()) {
			return list.name.trimmed();
		}
	}
	return QFileInfo(other_list).completeBaseName();
}

/**
	@brief MaterialList::defaultFileName
	@return the file name used when the material file is created without an
	explicit location.
*/
QString MaterialList::defaultFileName()
{
	return QStringLiteral("qet_material_list.csv");
}

/**
	@brief MaterialList::defaultPath
	@return where the material file is created when no path is configured
	yet : the standard documents folder.
*/
QString MaterialList::defaultPath()
{
	QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
	while (dir.endsWith(QLatin1Char('/'))) {
		dir.chop(1);
	}
	if (dir.isEmpty()) {
		dir = QDir::currentPath();
	}
	return dir + QLatin1Char('/') + defaultFileName();
}

/**
	@brief MaterialList::savedHeaderState
	@return the saved column layout of the selection window, empty when the
	window was never opened or the layout could not be read back.
*/
QByteArray MaterialList::savedHeaderState()
{
	QSettings settings;
	return settings.value(QStringLiteral("elements-collections/material-list-header")).toByteArray();
}

/**
	@brief MaterialList::saveHeaderState
	Remember the column layout of the selection window.
	@param state the header state as saved by QHeaderView::saveState()
*/
void MaterialList::saveHeaderState(const QByteArray &state)
{
	QSettings settings;
	settings.setValue(QStringLiteral("elements-collections/material-list-header"), state);
}

/**
	@brief MaterialList::savedDialogSize
	@return the size the selection window had the last time it was closed,
	an invalid size when it was never opened.
*/
QSize MaterialList::savedDialogSize()
{
	QSettings settings;
	const QSize size(settings.value(QStringLiteral("elements-collections/material-list-width")).toInt(),
					 settings.value(QStringLiteral("elements-collections/material-list-height")).toInt());
		//A size which was never written reads back as 0x0, which Qt still
		//counts as valid : it must not be handed to resize().
	return size.isEmpty() ? QSize() : size;
}

/**
	@brief MaterialList::saveDialogSize
	Remember the size of the selection window.
	@param size
*/
void MaterialList::saveDialogSize(const QSize &size)
{
	if (size.isEmpty()) {
		return;
	}
	QSettings settings;
	settings.setValue(QStringLiteral("elements-collections/material-list-width"), size.width());
	settings.setValue(QStringLiteral("elements-collections/material-list-height"), size.height());
}

/**
	@brief MaterialList::defaultColumns
	@return the columns of a brand new material file, in writing order.
	It is every information of the main article (everything but label and
	formula, which QElectroTech computes itself) plus the one column that
	describes an auxiliary block and the one that names the main articles
	an accessory goes with (main_article, see fitsMainArticle()).
*/
QStringList MaterialList::defaultColumns()
{
	QStringList columns = columnsForBlock(0);
	columns << QStringLiteral("auxiliary") << QStringLiteral("main_article");
	return columns;
}

/**
	@brief MaterialList::fitsMainArticle
	Tell whether an accessory goes with a main article.
	@param main_articles the main_article cell of the accessory: article
	numbers separated by commas, each one may hold * for any characters
	("3RV2*, 3RT201*")
	@param article_number the article number (designation) or the order
	number (manufacturer_reference) of the main article
	@return true when one of @p main_articles matches @p article_number,
	case ignored; false when either is empty
*/
bool MaterialList::fitsMainArticle(const QString &main_articles, const QString &article_number)
{
	const QString article = article_number.trimmed();
	if (article.isEmpty()) {
		return false;
	}
	for (const QString &item : main_articles.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		const QString pattern = item.trimmed();
		if (pattern.isEmpty()) {
			continue;
		}
			//Not wildcardToRegularExpression(): its * stops at a slash,
			//which article numbers may hold
		const QRegularExpression expression(
			QRegularExpression::anchoredPattern(
				QRegularExpression::escape(pattern)
					.replace(QLatin1String("\\*"), QLatin1String(".*"))),
			QRegularExpression::CaseInsensitiveOption);
		if (expression.match(article).hasMatch()) {
			return true;
		}
	}
	return false;
}

/**
	@brief MaterialList::columnsForBlock
	Columns of the material file that can be transferred to a block of the
	element informations.
	@param block 0 for the main article, 1 to 4 for an auxiliary article
	@return
*/
QStringList MaterialList::columnsForBlock(int block)
{
	static const QStringList main_columns = {
		QStringLiteral("description"),
		QStringLiteral("designation"),
		QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference"),
		QStringLiteral("machine_manufacturer_reference"),
		QStringLiteral("supplier"),
		QStringLiteral("quantity"),
		QStringLiteral("unity"),
		QStringLiteral("function"),
		QStringLiteral("comment"),
		QStringLiteral("notes"),
		QStringLiteral("model"),
			//A part may name its device type; not article-bound: a part
			//without one leaves the device's type as it is
		QStringLiteral("device_type"),
		QStringLiteral("category"),
		QStringLiteral("voltage_rating"),
		QStringLiteral("current_rating"),
		QStringLiteral("plant"),
		QStringLiteral("location"),
		QStringLiteral("width"),
		QStringLiteral("height"),
		QStringLiteral("depth"),
		QStringLiteral("rail_axis"),
		QStringLiteral("unit_price"),
		QStringLiteral("labour_time"),
		QStringLiteral("ean")
	};

	static const QStringList auxiliary_columns = {
		QStringLiteral("description"),
		QStringLiteral("designation"),
		QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference"),
		QStringLiteral("machine_manufacturer_reference"),
		QStringLiteral("supplier"),
		QStringLiteral("quantity"),
		QStringLiteral("unity"),
		QStringLiteral("auxiliary")
	};

	if (block <= 0) {
		return main_columns;
	}
	if (block > 4) {
		return QStringList();
	}
	return auxiliary_columns;
}

/**
	@brief MaterialList::elementInfoKey
	Tell which element information a column of the material file feeds
	when it is applied to a block.
	@param column a column of the material file
	@param block 0 for the main article, 1 to 4 for an auxiliary article
	@return the element information key, or a null QString when that column
	does not belong to that block
*/
QString MaterialList::elementInfoKey(const QString &column, int block)
{
	if (!columnsForBlock(block).contains(column)) {
		return QString();
	}

	if (block <= 0) {
		return column;
	}

	//Every auxiliary column carries the same name as its main counterpart,
	//only the suffix tells the block apart. The block description column
	//is the exception: it is named auxiliary in the file and auxiliary1 to
	//auxiliary4 in the element informations.
	if (column == QLatin1String("auxiliary")) {
		return QStringLiteral("auxiliary%1").arg(block);
	}
	return column + QStringLiteral("_auxiliary%1").arg(block);
}

/**
	@brief MaterialList::isArticleBound
	Tell whether a column describes the article itself, rather than what
	the element does or where it stands.

	An empty cell of such a column clears the field it feeds when the
	entry is applied: an element cannot carry the manufacturer of two
	parts at once, so the value of the article picked before has to go.
	Every other column (function, comment, notes, plant, location, and
	quantity and unity, which say how many pieces this element takes and
	in which unit) is left alone by an empty cell, and so is a column the
	file does not hold at all: a file which mentions nothing about a
	field is no reason to empty it.
	@param column a column of the material file
	@return true when an empty cell of that column clears the field
*/
bool MaterialList::isArticleBound(const QString &column)
{
	static const QStringList article_columns = {
		QStringLiteral("description"),
		QStringLiteral("designation"),
		QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference"),
		QStringLiteral("machine_manufacturer_reference"),
		QStringLiteral("supplier"),
		QStringLiteral("model"),
		QStringLiteral("category"),
		QStringLiteral("voltage_rating"),
		QStringLiteral("current_rating"),
		QStringLiteral("width"),
		QStringLiteral("height"),
		QStringLiteral("depth"),
		QStringLiteral("rail_axis"),
		QStringLiteral("unit_price"),
		QStringLiteral("labour_time"),
		QStringLiteral("ean"),
		QStringLiteral("auxiliary")
	};

	return article_columns.contains(column);
}

/**
	@brief MaterialList::ean
	@return the EAN among @p values, a line of a material file. The online
	catalogue and the files made from it keep it in a column of their own,
	GTIN: the same number, read from there when the EAN column says nothing.
*/
QString MaterialList::ean(const QMap<QString, QString> &values)
{
	for (const QString &column : {QETInformation::ELMT_EAN, QStringLiteral("GTIN"),
								  QStringLiteral("gtin")}) {
		const QString value = values.value(column).trimmed();
		if (!value.isEmpty()) {
			return value;
		}
	}
	return QString();
}

/**
	@brief MaterialList::elementInfoFor
	What applying @p record to @p block writes into an element's
	informations: for each column of the block the record holds, the
	element information it feeds. An empty cell is left out unless its
	column is article-bound (see isArticleBound()), and so is whatever
	QElectroTech has no element information for.
	@param record an entry of the material file
	@param block 0 for the main article, 1 to 4 for an auxiliary article
	@return the element information keys with their values
*/
QHash<QString, QString> MaterialList::elementInfoFor(const MaterialRecord &record, int block)
{
	QHash<QString, QString> infos;
	for (const QString &column : columnsForBlock(block)) {
		const bool is_ean = column == QETInformation::ELMT_EAN;
		if (!record.hasColumn(column)
				&& !(is_ean && (record.hasColumn(QStringLiteral("GTIN"))
								|| record.hasColumn(QStringLiteral("gtin"))))) {
			continue;
		}
		const QString value = is_ean ? ean(record.values) : record.value(column);
		if (value.isEmpty() && !isArticleBound(column)) {
			continue;
		}
		const QString key = elementInfoKey(column, block);
		if (key.isEmpty() || !QETInformation::elementInfoKeys().contains(key)) {
			continue;
		}
		infos.insert(key, value);
	}
	return infos;
}

/**
	@brief MaterialList::translatedColumn
	@param column a column of the material file
	@return that column named the way it is shown to the user, in the
	current language. A column QElectroTech doesn't know is returned as it
	is, since it can only have been named by the user.
*/
QString MaterialList::translatedColumn(const QString &column)
{
	if (column == QLatin1String("auxiliary")) {
		return QCoreApplication::translate("MaterialList", "Auxiliary block");
	}
	if (column == QLatin1String("main_article")) {
		return QCoreApplication::translate("MaterialList", "Main article");
	}
	if (column == QLatin1String("cores")) {
		return QCoreApplication::translate("CableTypeList", "Number of cores");
	}
	if (column == QLatin1String("core_colors")) {
		return QCoreApplication::translate("CableTypeList", "Core colors");
	}

	const QString translated = QETInformation::translatedInfoKey(column);
	return translated.isEmpty() ? column : translated;
}

/**
	@brief MaterialList::translatedHeader
	The label line of a material file : the columns the way the user reads
	them, in the current language.
	@param columns
	@return
*/
QStringList MaterialList::translatedHeader(const QStringList &columns)
{
	QStringList header;
	header.reserve(columns.size());
	for (const QString &column : columns) {
		header.append(translatedColumn(column));
	}
	return header;
}

/**
	@brief MaterialList::headerAliasMap
	@return every accepted header cell of a material file, lowercased,
	mapped to the canonical column it means.
	Beside the key itself, a header may use the translated name of the
	information ("Artikelbeschreibung" for description), so a file written
	by hand in the user's language is understood as well as the canonical
	one. The English names are understood whatever the language: they are
	the ones of the online catalogue.
*/
QMap<QString, QString> MaterialList::headerAliasMap()
{
	QMap<QString, QString> map;
	const QStringList keys = QETInformation::elementInfoKeys();

	for (const QString &key : keys)
	{
		map.insert(key.toLower(), key);
		const QString translated = QETInformation::translatedInfoKey(key);
		if (!translated.isEmpty()) {
			map.insert(translated.toLower(), key);
		}
	}

	map.insert(QStringLiteral("gtin"), QETInformation::ELMT_EAN);
	map.insert(QStringLiteral("ean"), QETInformation::ELMT_EAN);
	map.insert(QStringLiteral("gtin/ean"), QETInformation::ELMT_EAN);
	map.insert(QStringLiteral("gtin / ean"), QETInformation::ELMT_EAN);

	map.insert(QStringLiteral("auxiliary"), QStringLiteral("auxiliary"));
	const QString auxiliary_label = QCoreApplication::translate("MaterialList", "Auxiliary block").toLower();
	map.insert(auxiliary_label, QStringLiteral("auxiliary"));
	map.insert(QStringLiteral("main_article"), QStringLiteral("main_article"));
	map.insert(QCoreApplication::translate("MaterialList", "Main article").toLower(),
			   QStringLiteral("main_article"));

	map.insert(QStringLiteral("cores"), QStringLiteral("cores"));
	map.insert(QCoreApplication::translate("CableTypeList", "Number of cores").toLower(), QStringLiteral("cores"));
	map.insert(QStringLiteral("core_colors"), QStringLiteral("core_colors"));
	map.insert(QCoreApplication::translate("CableTypeList", "Core colors").toLower(), QStringLiteral("core_colors"));

		//Written as they are in QETInformation::translatedInfoKey(), except
		//the names which are the key itself (Manufacturer, Quantity...)
	static const QMap<QString, QString> english_names = {
		{QStringLiteral("textual description"), QStringLiteral("description")},
		{QStringLiteral("article number"),      QStringLiteral("designation")},
		{QStringLiteral("order number"),        QStringLiteral("manufacturer_reference")},
		{QStringLiteral("internal number"),     QStringLiteral("machine_manufacturer_reference")},
		{QStringLiteral("annotation"),          QStringLiteral("comment")},
		{QStringLiteral("device type"),         QStringLiteral("device_type")},
		{QStringLiteral("rated voltage"),       QStringLiteral("voltage_rating")},
		{QStringLiteral("rated current"),       QStringLiteral("current_rating")},
		{QStringLiteral("plant (=)"),           QStringLiteral("plant")},
		{QStringLiteral("location (+)"),        QStringLiteral("location")},
		{QStringLiteral("width [mm]"),          QStringLiteral("width")},
		{QStringLiteral("height [mm]"),         QStringLiteral("height")},
		{QStringLiteral("depth [mm]"),          QStringLiteral("depth")},
		{QStringLiteral("rail axis [mm]"),      QStringLiteral("rail_axis")},
		{QStringLiteral("unit price"),          QStringLiteral("unit_price")},
		{QStringLiteral("labour time [h]"),     QStringLiteral("labour_time")},
		{QStringLiteral("auxiliary block"),     QStringLiteral("auxiliary")},
		{QStringLiteral("main article"),        QStringLiteral("main_article")},
		{QStringLiteral("number of cores"),     QStringLiteral("cores")},
		{QStringLiteral("core colors"),         QStringLiteral("core_colors")}
	};
	for (auto it = english_names.cbegin(); it != english_names.cend(); ++it)
	{
			//A name of the current language comes first
		if (!map.contains(it.key())) {
			map.insert(it.key(), it.value());
		}
	}

	return map;
}

/**
	@brief MaterialList::canonicalColumn
	Turn one header cell into a canonical column name.
	@param header_cell
	@param already_used the names chosen for the previous cells, to keep
	the header free of duplicates
	@param alias_map lowercased alias -> canonical name
	@return
*/
QString MaterialList::canonicalColumn(const QString &header_cell,
									  const QStringList &already_used,
									  const QMap<QString, QString> &alias_map)
{
	const QString raw = header_cell.trimmed();

	if (raw.isEmpty()) {
		//A nameless column keeps its data and its place, it just can't be
		//matched to an element information.
		QString name = QStringLiteral("column_%1").arg(already_used.size() + 1);
		int i = already_used.size() + 1;
		while (already_used.contains(name)) {
			name = QStringLiteral("column_%1").arg(++i);
		}
		return name;
	}

	const auto it = alias_map.constFind(raw.toLower());
	if (it != alias_map.constEnd() && !already_used.contains(it.value())) {
		return it.value();
	}

	//Either an unknown name, or a second cell meaning something which is
	//already used : the cell is kept as it is written, its data is never
	//thrown away.
	QString name = raw;
	int i = 2;
	while (already_used.contains(name)) {
		name = raw + QStringLiteral("_%1").arg(i++);
	}
	return name;
}

/**
	@brief MaterialList::isMachineHeaderLine
	Tell whether the second line of a material file is the machine header
	QElectroTech writes under the label line : the canonical column names,
	kept so that a file written in one language is still understood in
	another one.

	The check is deliberately strict about what it recognises and lenient
	about the rest : every cell is either a known column name, or the very
	same text as the label above it (which is how an unknown column shows
	up in both lines). A data row holding free text never passes.
	@param label_line the first line of the file, the one the user reads
	@param candidate the line which may be the machine header
	@param alias_map lowercased alias -> canonical name
	@return true when candidate must not be read as a record
*/
bool MaterialList::isMachineHeaderLine(const QStringList &label_line,
									   const QStringList &candidate,
									   const QMap<QString, QString> &alias_map)
{
	if (candidate.isEmpty() || candidate.size() != label_line.size()) {
		return false;
	}

	bool has_known_column = false;
	for (int i = 0; i < candidate.size(); ++i)
	{
		const QString cell = candidate.at(i).trimmed();
		if (cell.isEmpty()) {
			continue;
		}
		if (alias_map.contains(cell.toLower()))
		{
			has_known_column = true;
			continue;
		}
		if (cell == label_line.at(i).trimmed()) {
			continue;
		}
		return false;
	}

	return has_known_column;
}

/**
	@brief MaterialList::detectSeparator
	Tell which separator a csv text uses. Spreadsheets of the german
	region write a semicolon, the english ones a comma, some tools a tab.
	@param first_line the header line
	@return
*/
QChar MaterialList::detectSeparator(const QString &first_line)
{
	const int semicolons = first_line.count(QLatin1Char(';'));
	const int tabs = first_line.count(QLatin1Char('\t'));
	const int commas = first_line.count(QLatin1Char(','));

	if (semicolons == 0 && tabs == 0 && commas == 0) {
			//A header holding no separator character at all is a file of a
			//single column : falling back on the semicolon is deliberate,
			//it is the one QElectroTech writes itself, and such a file
			//needs no detection anyway. Leave this alone.
		return QLatin1Char(';');
	}
	if (tabs >= semicolons && tabs >= commas && tabs > 0) {
		return QLatin1Char('\t');
	}
	if (commas > semicolons) {
		return QLatin1Char(',');
	}
	return QLatin1Char(';');
}

/**
	@brief MaterialList::parseCsv
	Split a csv text into rows. Quoted fields may contain the separator
	and line breaks, doubled quotes mean one quote.
	@param content
	@param separator
	@return
*/
QList<QStringList> MaterialList::parseCsv(const QString &content, QChar separator)
{
	QList<QStringList> rows;
	QStringList row;
	QString field;
	bool quoted = false;

	for (int i = 0; i < content.size(); ++i)
	{
		const QChar c = content.at(i);

		if (quoted)
		{
			if (c == QLatin1Char('"'))
			{
				if (i + 1 < content.size() && content.at(i + 1) == QLatin1Char('"')) {
					field += QLatin1Char('"');
					++i;
				} else {
					quoted = false;
				}
			} else {
				field += c;
			}
		}
		else if (c == QLatin1Char('"') && field.isEmpty())
		{
			quoted = true;
		}
		else if (c == separator)
		{
			row.append(field);
			field.clear();
		}
		else if (c == QLatin1Char('\n'))
		{
			row.append(field);
			field.clear();
			rows.append(row);
			row.clear();
		}
		else if (c != QLatin1Char('\r'))
		{
			field += c;
		}
	}

	if (!field.isEmpty() || !row.isEmpty()) {
		row.append(field);
		rows.append(row);
	}

	//A trailing line break produces a last, empty row : without this it
	//would show up as a blank line in the selection dialog.
	while (!rows.isEmpty() && rows.last().size() == 1 && rows.last().first().isEmpty()) {
		rows.removeLast();
	}

	return rows;
}

/**
	@brief MaterialList::serializeCsv
	Build the content of a csv file : utf-8 BOM, quoted fields, one line
	per record. Same dialect as the bill of material export.
	The file opens with two header lines : the columns the way the user
	reads them, then the canonical names QElectroTech matches against the
	element informations.
	@param header_lines the header lines, in writing order
	@param rows
	@param separator
	@return
*/
QByteArray MaterialList::serializeCsv(const QList<QStringList> &header_lines, const QList<QStringList> &rows, QChar separator)
{
	//Helpers duplicated from the bill of material export : every field is
	//quoted, so a semicolon inside a value is never read as a separator.
	auto escape = [](QString value) {
		value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
		return QLatin1Char('"') + value + QLatin1Char('"');
	};

	auto line = [&](const QStringList &values) {
		QStringList escaped;
		escaped.reserve(values.size());
		for (const QString &value : values) {
			escaped.append(escape(value));
		}
		return escaped.join(separator) + QLatin1Char('\n');
	};

	QByteArray out("\xEF\xBB\xBF");
	for (const QStringList &header_line : header_lines) {
		out += line(header_line).toUtf8();
	}
	for (const QStringList &row : rows) {
		out += line(row).toUtf8();
	}
	return out;
}

namespace {

	/**
		A large file read by MaterialList::load(). Several windows read the
		same catalogue, each time they open: it is parsed again only when its
		date or size changes. The copies share their data.
	*/
	struct LoadedFile
	{
		QDateTime mtime;
		qint64 size = -1;
		MaterialListData data;
	};

		//By path: the last file read, and the other lists in use
	QHash<QString, LoadedFile> &loadedFiles()
	{
		static QHash<QString, LoadedFile> loaded;
		return loaded;
	}

	/**
		@return what tells one product from another: its maker and its order
		number, or its article number without one. Empty when it has neither.
	*/
	QString productKey(const MaterialRecord &record)
	{
		QString number = record.value(
					QStringLiteral("manufacturer_reference")).trimmed();
		if (number.isEmpty()) {
			number = record.value(QStringLiteral("designation")).trimmed();
		}
		if (number.isEmpty()) {
			return QString();
		}
		return (record.value(QStringLiteral("manufacturer")).trimmed()
				+ QLatin1Char('\n') + number).toCaseFolded();
	}

		//A smaller file is read fast enough not to be kept in memory
	constexpr qint64 KeptFileSize = 1024 * 1024;

	/**
		@return the canonical column a header cell means, or an empty string.
		"description_2" means description: it is the name given to a second
		description column by canonicalColumn(), and written to the file.
	*/
	QString columnMeantBy(const QString &header_cell, const QMap<QString, QString> &alias_map)
	{
		const QString name = header_cell.trimmed();
		const QString column = alias_map.value(name.toLower());
		if (!column.isEmpty()) {
			return column;
		}
		static const QRegularExpression second_re(QStringLiteral("^(.+)_[0-9]+$"));
		const QRegularExpressionMatch match = second_re.match(name);
		if (match.hasMatch() && alias_map.value(match.captured(1)) == match.captured(1)) {
			return match.captured(1);
		}
		return QString();
	}

	/**
		Move the cells of the column @p doubled into the column @p kept, which
		means the same, and remove it. Nothing is changed when one line holds
		two different values: none of them may be lost.
		@return true when the column was removed
	*/
	bool mergeColumn(QList<QStringList> *rows, int doubled, int kept)
	{
		for (const QStringList &row : std::as_const(*rows))
		{
			if (doubled >= row.size()) {
				continue;
			}
			const QString value = row.at(doubled).trimmed();
			const QString kept_value = row.at(kept).trimmed();
			if (!value.isEmpty() && !kept_value.isEmpty() && value != kept_value) {
				return false;
			}
		}

		for (QStringList &row : *rows)
		{
			if (doubled >= row.size()) {
				continue;
			}
			if (row.at(kept).trimmed().isEmpty()) {
				row[kept] = row.at(doubled);
			}
			row.removeAt(doubled);
		}
		return true;
	}

} // namespace

/**
	@brief MaterialList::load
	Read a material file. A large one is kept in memory, see LoadedFile.
	@param path
	@param data receives the columns and the records
	@param error receives a message when the file can't be read
	@return true on success
*/
bool MaterialList::load(const QString &path, MaterialListData *data, QString *error)
{
	if (error) {
		error->clear();
	}
	if (!data) {
		if (error) {
			*error = QCoreApplication::translate("MaterialList", "Nothing to receive the materials list.");
		}
		return false;
	}

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		data->columns.clear();
		data->records.clear();
		data->separator = QLatin1Char(';');
		if (error) {
			*error = file.errorString();
		}
		return false;
	}

		//Asked before reading: if the file is changed meanwhile, the date
		//kept is the old one and the file is read again next time
	const QFileInfo info(path);
	const QDateTime mtime = info.lastModified();
	const qint64 size = info.size();
	QHash<QString, LoadedFile> &loaded = loadedFiles();
	const auto kept = loaded.constFind(path);
	if (size >= KeptFileSize && kept != loaded.constEnd()
			&& kept->mtime == mtime && kept->size == size) {
		*data = kept->data;
		return true;
	}

	const QByteArray raw = file.readAll();
	file.close();

	if (!loadFromBytes(raw, data, error)) {
		return false;
	}
	if (size >= KeptFileSize) {
		const QList<OtherList> used = usedOtherLists();
		const QString own = configuredPath().isEmpty() ? defaultPath()
													   : configuredPath();
		loaded.removeIf([&](const QHash<QString, LoadedFile>::iterator &it) {
			return it.key() != own
					&& std::none_of(used.cbegin(), used.cend(),
									[&it](const OtherList &list) {
				return list.path == it.key();
			});
		});
		loaded.insert(path, {mtime, size, *data});
	} else {
		loaded.remove(path);
	}
	return true;
}

/**
	@brief MaterialList::loadAll
	Read the user's own list, then the other lists in use. The records of
	the own list come first, at the rows they have in their file. A product
	already read from a list before is left out: the entry of the user wins
	over the one of a shared list.
	@param own_path the user's own list. It may be missing when another list
	is in use: he may only choose parts, and never write one.
	@param data receives the columns and the records of all the lists
	@param error receives a message when the own list can't be read
	@param unread receives the names of the other lists which can't be read
	@return true when the own list was read, or is not needed
*/
bool MaterialList::loadAll(const QString &own_path, MaterialListData *data,
						   QString *error, QStringList *unread)
{
	if (unread) {
		unread->clear();
	}
	bool ok = load(own_path, data, error);
	const QList<OtherList> others = usedOtherLists();
	if (!data || others.isEmpty()) {
		return ok;
	}
	if (!ok && !QFileInfo::exists(own_path))
	{
		ok = true;
		if (error) {
			error->clear();
		}
	}

	QSet<QString> known;
	const auto remember = [&known, data](qsizetype from) {
		for (qsizetype i = from; i < data->records.size(); ++i) {
			known.insert(productKey(data->records.at(i)));
		}
		known.remove(QString());
	};
	remember(0);

	const QString own_file = QFileInfo(own_path).absoluteFilePath();
	for (const OtherList &list : others)
	{
		if (QFileInfo(list.path).absoluteFilePath() == own_file) {
			continue;
		}
		MaterialListData other;
		if (!load(list.path, &other))
		{
			if (unread) {
				unread->append(listName(list.path));
			}
			continue;
		}
		for (const QString &column : std::as_const(other.columns)) {
			if (!data->columns.contains(column)) {
				data->columns.append(column);
			}
		}
		const qsizetype from = data->records.size();
		for (const MaterialRecord &record : std::as_const(other.records))
		{
			if (known.contains(productKey(record))) {
				continue;
			}
			data->records.append(record);
			data->records.last().other_list = list.path;
		}
		remember(from);
	}
	return ok;
}

/**
	@brief MaterialList::filesStamp
	@param own_path
	@return a text which changes with the files loadAll() reads: another
	file, date or size.
*/
QString MaterialList::filesStamp(const QString &own_path)
{
	QStringList paths{own_path};
	const QList<OtherList> others = usedOtherLists();
	for (const OtherList &list : others) {
		paths.append(list.path);
	}
	QString stamp;
	for (const QString &path : std::as_const(paths))
	{
		const QFileInfo info(path);
		stamp += path + QLatin1Char('\n');
		if (info.isFile()) {
			stamp += QString::number(info.lastModified().toMSecsSinceEpoch())
					+ QLatin1Char(' ') + QString::number(info.size());
		}
		stamp += QLatin1Char('\n');
	}
	return stamp;
}

/**
	@brief MaterialList::loadFromBytes
	Parse a material CSV directly from raw bytes in memory.
	@param raw raw CSV file content
	@param data receives the columns and the records
	@param error receives a message on failure
	@return true on success
*/
bool MaterialList::loadFromBytes(const QByteArray &raw, MaterialListData *data, QString *error)
{
	if (error) {
		error->clear();
	}
	if (!data) {
		if (error) {
			*error = QCoreApplication::translate("MaterialList", "Nothing to receive the materials list.");
		}
		return false;
	}

	data->columns.clear();
	data->records.clear();
	data->separator = QLatin1Char(';');

	const QString content = decode(raw);
	if (content.trimmed().isEmpty()) {
		return true;
	}

	const int eol = content.indexOf(QLatin1Char('\n'));
	data->separator = detectSeparator(eol < 0 ? content : content.left(eol));

	QList<QStringList> rows = parseCsv(content, data->separator);
	if (rows.isEmpty()) {
		return true;
	}

	const QStringList header = rows.takeFirst();
	const QMap<QString, QString> alias_map = headerAliasMap();

		//The label line is followed by the machine header QElectroTech
		//writes itself : the canonical names, so that the file is read the
		//same way whatever the language it was written in. That machine
		//line is the one naming the columns when it is there : the label
		//line above it may be written in another language than the one
		//running now, and would then match nothing. The label line stays
		//on disk, it is only what the user reads.
	QStringList machine_line;
	if (!rows.isEmpty() && isMachineHeaderLine(header, rows.first(), alias_map)) {
		machine_line = rows.takeFirst();
	}

	QStringList used;
	QMap<int, int> doubled_columns;	// a column -> the one before it with the same meaning
	for (int i = 0; i < header.size(); ++i)
	{
			//An empty machine cell means the column is named by the label
			//above it (a column added by hand shows up in both lines).
		QString cell = header.at(i);
		if (i < machine_line.size() && !machine_line.at(i).isEmpty()) {
			cell = machine_line.at(i);
		}
		const QString meant = columnMeantBy(cell, alias_map);
		if (!meant.isEmpty() && used.contains(meant)) {
			doubled_columns.insert(i, int(used.indexOf(meant)));
		}
		const QString column = canonicalColumn(cell, used, alias_map);
		used.append(column);
		data->columns.append(column);
	}

		//A file may hold the same column twice, once under its English name
		//and once under its key, when the first one was not understood in the
		//language of the user. From the last one to the first: the columns
		//still to merge keep their place.
	const QList<int> doubled = doubled_columns.keys();
	for (auto it = doubled.crbegin(); it != doubled.crend(); ++it)
	{
		if (mergeColumn(&rows, *it, doubled_columns.value(*it))) {
			data->columns.removeAt(*it);
		}
	}

		//The cells are stored in the order of the map, each one at its end:
		//no search for the place of each of them
	QList<int> sorted_columns;
	sorted_columns.reserve(data->columns.size());
	for (int i = 0; i < data->columns.size(); ++i) {
		sorted_columns.append(i);
	}
	std::sort(sorted_columns.begin(), sorted_columns.end(), [data](int a, int b) {
		return data->columns.at(a) < data->columns.at(b);
	});

	for (const QStringList &row : std::as_const(rows))
	{
		MaterialRecord record;
		record.file_columns = data->columns;
		bool empty = true;
		for (int i : std::as_const(sorted_columns))
		{
			if (i >= row.size() || row.at(i).isEmpty()) {
				continue;
			}
			empty = false;
			record.values.insert(record.values.cend(), data->columns.at(i), row.at(i));
		}
			//Cells written past the header are not thrown away : they are
			//written back the way they were read, and they are content too,
			//so a line only they fill is kept as well.
		for (int i = data->columns.size(); i < row.size(); ++i)
		{
			if (!row.at(i).isEmpty()) {
				empty = false;
			}
			record.extra.append(row.at(i));
		}
		if (!empty) {
			data->records.append(record);
		}
	}

	return true;
}

/**
	@brief MaterialList::writeFile
	Write a whole material file atomically : a crash or a full disk never
	leaves a half written catalogue behind.
	@param path
	@param data
	@param error receives a message when the file can't be written
	@return true on success
*/
bool MaterialList::writeFile(const QString &path, const MaterialListData &data, QString *error)
{
	if (error) {
		error->clear();
	}

	QList<QStringList> rows;
	rows.reserve(data.records.size());
	for (const MaterialRecord &record : data.records)
	{
		QStringList row;
		row.reserve(data.columns.size());
		for (const QString &column : data.columns) {
			row.append(record.value(column));
		}
			//The cells the file holds past the header, if any, follow the
			//columns : a line wider than the header stays that wide.
		row.append(record.extra);
		rows.append(row);
	}

	QList<QStringList> header_lines;
	header_lines.append(translatedHeader(data.columns));
	header_lines.append(data.columns);
	const QByteArray content = serializeCsv(header_lines, rows, data.separator);

	loadedFiles().remove(path);

	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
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

/**
	@brief MaterialList::appendRecord
	Add one article at the end of a material file.
	The file is read again first: changes the user just saved from his
	spreadsheet are part of what gets rewritten, never dropped.
	@param path
	@param record
	@param error receives a message when the file can't be written
	@return true on success
*/
bool MaterialList::appendRecord(const QString &path, const MaterialRecord &record, QString *error)
{
	if (error) {
		error->clear();
	}

	MaterialListData data;
	if (hasContent(path))
	{
		if (!load(path, &data, error)) {
			return false;
		}
		if (data.columns.isEmpty())
		{
			if (error) {
				*error = QCoreApplication::translate("MaterialList", "The file has no header: columns are missing.");
			}
			return false;
		}
	}
	else
	{
		data.columns = defaultColumns();
		data.separator = QLatin1Char(';');
	}

	for (const QString &col : defaultColumns())
	{
		if (!data.columns.contains(col) && !record.value(col).isEmpty()) {
			data.columns.append(col);
		}
	}
		//A part copied from another list may have columns of that list
	for (auto it = record.values.cbegin(); it != record.values.cend(); ++it)
	{
		if (!data.columns.contains(it.key()) && !it.value().isEmpty()) {
			data.columns.append(it.key());
		}
	}
	data.records.append(record);
	return writeFile(path, data, error);
}

/**
	@brief MaterialList::updateRecord
	Replace an existing article in a material file.
	The file is read again first so external spreadsheet changes to other
	rows are preserved.
	@param path
	@param row expected 0-based index of the record in the file
	@param original record as it was loaded before editing
	@param updated replacement record
	@param error receives a message when the file can't be updated
	@return true on success
*/
bool MaterialList::updateRecord(const QString &path, int row,
								const MaterialRecord &original,
								const MaterialRecord &updated,
								QString *error)
{
	if (error) {
		error->clear();
	}

	MaterialListData data;
	if (!load(path, &data, error)) {
		return false;
	}
	if (data.columns.isEmpty())
	{
		if (error) {
			*error = QCoreApplication::translate("MaterialList", "The file has no header: columns are missing.");
		}
		return false;
	}

	int target_row = -1;
	if (row >= 0 && row < data.records.size() && data.records.at(row) == original) {
		target_row = row;
	} else {
		for (int i = 0; i < data.records.size(); ++i)
		{
			if (data.records.at(i) == original)
			{
				target_row = i;
				break;
			}
		}
	}

	if (target_row < 0)
	{
		if (error) {
			*error = QCoreApplication::translate("MaterialList", "The entry to edit no longer exists in the file.");
		}
		return false;
	}

	MaterialRecord replacement = updated;
	if (replacement.extra.isEmpty() && !data.records.at(target_row).extra.isEmpty()) {
		replacement.extra = data.records.at(target_row).extra;
	}
	for (const QString &col : defaultColumns())
	{
		if (!data.columns.contains(col) && !replacement.value(col).isEmpty()) {
			data.columns.append(col);
		}
	}
		//A column of another list, filled in for this part
	for (auto it = replacement.values.cbegin(); it != replacement.values.cend(); ++it)
	{
		if (!data.columns.contains(it.key()) && !it.value().isEmpty()) {
			data.columns.append(it.key());
		}
	}
	data.records[target_row] = replacement;
	return writeFile(path, data, error);
}

/**
	@brief MaterialList::removeRecords
	Remove one or more existing entries from a material file.
*/
bool MaterialList::removeRecords(const QString &path,
								 const QList<int> &rows,
								 const QList<MaterialRecord> &originals,
								 QString *error)
{
	if (error) {
		error->clear();
	}
	if (rows.size() != originals.size() || rows.isEmpty()) {
		return false;
	}

	MaterialListData data;
	if (!load(path, &data, error)) {
		return false;
	}
	if (data.columns.isEmpty())
	{
		if (error) {
			*error = QCoreApplication::translate("MaterialList", "The file has no header: columns are missing.");
		}
		return false;
	}

	QList<int> to_remove;
	for (int k = 0; k < rows.size(); ++k)
	{
		const int row = rows.at(k);
		const MaterialRecord &original = originals.at(k);
		int target_row = -1;
		if (row >= 0 && row < data.records.size()
			&& !to_remove.contains(row)
			&& data.records.at(row) == original)
		{
			target_row = row;
		}
		else
		{
			for (int i = 0; i < data.records.size(); ++i)
			{
				if (!to_remove.contains(i) && data.records.at(i) == original)
				{
					target_row = i;
					break;
				}
			}
		}
		if (target_row >= 0) {
			to_remove.append(target_row);
		}
	}

	if (to_remove.isEmpty())
	{
		if (error) {
			*error = QCoreApplication::translate("MaterialList", "The selected entry no longer exists in the file.");
		}
		return false;
	}

	std::sort(to_remove.begin(), to_remove.end(), std::greater<int>());
	for (int idx : std::as_const(to_remove)) {
		data.records.removeAt(idx);
	}
	return writeFile(path, data, error);
}

namespace {
int findByDesignation(const MaterialListData &data, const QString &designation)
{
	const QString needle = designation.trimmed();
	if (needle.isEmpty()) {
		return -1;
	}
	for (int i = 0; i < data.records.size(); ++i)
	{
		if (data.records.at(i).value(QStringLiteral("designation")).trimmed()
				.compare(needle, Qt::CaseInsensitive) == 0)
		{
			return i;
		}
	}
	return -1;
}
} // namespace

/**
	@brief MaterialList::countImportConflicts
	Count how many records in @a incoming share a non-empty article number
	(designation) with an existing record that has different field values.
*/
int MaterialList::countImportConflicts(const MaterialListData &existing,
									   const MaterialListData &incoming)
{
	int conflicts = 0;
	for (const MaterialRecord &rec : incoming.records)
	{
		const int idx = findByDesignation(existing, rec.value(QStringLiteral("designation")));
		if (idx >= 0 && !(existing.records.at(idx) == rec)) {
			++conflicts;
		}
	}
	return conflicts;
}

/**
	@brief MaterialList::importFromFile
	Merge records from @a source_path into @a target_path according to @a policy.
*/
bool MaterialList::importFromFile(const QString &target_path,
								  const QString &source_path,
								  ImportConflictPolicy policy,
								  ImportResult *result,
								  QString *error)
{
	if (error) {
		error->clear();
	}
	if (result) {
		*result = ImportResult{};
	}

	MaterialListData incoming;
	if (!load(source_path, &incoming, error)) {
		return false;
	}

	MaterialListData target;
	if (hasContent(target_path))
	{
		if (!load(target_path, &target, error)) {
			return false;
		}
	}
	else
	{
		target.columns = incoming.columns.isEmpty() ? defaultColumns() : incoming.columns;
		target.separator = incoming.separator;
	}

	for (const QString &col : std::as_const(incoming.columns))
	{
		if (!target.columns.contains(col)) {
			target.columns.append(col);
		}
	}

	ImportResult counts;
	for (const MaterialRecord &rec : std::as_const(incoming.records))
	{
		if (target.records.contains(rec))
		{
			++counts.skipped;
			continue;
		}

		const int match_idx = findByDesignation(target, rec.value(QStringLiteral("designation")));
		if (match_idx >= 0)
		{
			if (policy == ImportConflictPolicy::SkipExisting)
			{
				++counts.skipped;
				continue;
			}
			if (policy == ImportConflictPolicy::UpdateExisting)
			{
				MaterialRecord merged = target.records.at(match_idx);
					//An empty cell of the source empties the one it updates
				for (const QString &column : rec.file_columns) {
					merged.values.remove(column);
				}
				for (auto it = rec.values.constBegin(); it != rec.values.constEnd(); ++it) {
					merged.values.insert(it.key(), it.value());
				}
				if (!rec.extra.isEmpty()) {
					merged.extra = rec.extra;
				}
				target.records[match_idx] = merged;
				++counts.updated;
				continue;
			}
		}

		target.records.append(rec);
		++counts.added;
	}

	if (!writeFile(target_path, target, error)) {
		return false;
	}
	if (result) {
		*result = counts;
	}
	return true;
}

/**
	@brief MaterialList::createFile
	Create an empty material file holding only the header line.
	@param path
	@param error receives a message when the file can't be written
	@return true on success
*/
bool MaterialList::createFile(const QString &path, QString *error)
{
	if (error) {
		error->clear();
	}

	if (hasContent(path))
	{
		if (error) {
			*error = QCoreApplication::translate("MaterialList", "The file already exists and is not empty.");
		}
		return false;
	}

	MaterialListData data;
	data.columns = defaultColumns();
	data.separator = QLatin1Char(';');
	return writeFile(path, data, error);
}

/**
	@brief MaterialList::isEmptyFile
	@param path
	@return true when no file, or an empty one, exists at path
*/
bool MaterialList::isEmptyFile(const QString &path)
{
	return !hasContent(path);
}

/**
	@brief MaterialList::nextDuplicateDesignation
	Compute the next free copy designation with a " (1)", " (2)", ... suffix.
*/
QString MaterialList::nextDuplicateDesignation(const QList<MaterialRecord> &records,
											   const QString &designation)
{
	static const QRegularExpression suffix_re(QStringLiteral("\\s*\\(\\d+\\)$"));
	QString base = designation.trimmed();
	base.remove(suffix_re);
	base = base.trimmed();

	QSet<QString> existing;
	existing.reserve(records.size());
	for (const MaterialRecord &rec : records) {
		existing.insert(rec.value(QStringLiteral("designation")).trimmed().toLower());
	}

	int index = 1;
	while (true) {
		const QString candidate = base.isEmpty()
			? QStringLiteral("(%1)").arg(index)
			: QStringLiteral("%1 (%2)").arg(base).arg(index);
		if (!existing.contains(candidate.toLower())) {
			return candidate;
		}
		++index;
	}
}
