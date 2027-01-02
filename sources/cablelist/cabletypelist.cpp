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
#include "cabletypelist.h"

#include <cable/cable.h>
#include <materiallist/materiallist.h>
#include <qetinformation.h>

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <utility>

namespace {

/**
	@brief The columns of a cable type file -- the whole catalogue, and
	the only ones the program reads anything from.

	Three of them: the name of the type, how many cores it has and the
	colour of each of them. In that order they are written into a brand
	new file, and a label line is matched against them so that a
	catalogue read back never depends on the wording of its first line.

	The material file the pattern was copied from holds more columns
	(section, sheath colour, manufacturer and so on); they were never
	read here and are not listed. A file which has them anyway loses
	nothing: a header cell outside this list keeps its own name and its
	own data, it carries no meaning, and the machine header line is
	recognized by its shape rather than by this list, so an extra
	column there never turns that line into a record of cables.
*/
const QStringList &canonicalColumns()
{
	static const QStringList columns = {
		QStringLiteral("designation"),
		QStringLiteral("cores"),
		QStringLiteral("core_colors")
	};
	return columns;
}

/**
	@brief Tell whether a cell of the machine header can be a column key.

	A key is one plain lowercase word -- core_colors and
	manufacturer_reference are typical -- written the same whichever
	language the file is read in, which is exactly why it can sit under
	the label line. A key the program doesn't know is still a key : its
	column is kept and shown the way it is written, it carries no
	meaning. What the shape really protects is the other side: a cable
	("H07V-K 3G1,5") never looks like this, so a line of cables is
	never mistaken for a header.
	@param cell
	@return true when the cell can be part of the machine header line
*/
bool isMachineKey(const QString &cell)
{
	if (cell.isEmpty()) {
		return false;
	}
	for (const QChar c : cell)
	{
		const ushort u = c.unicode();
		const bool key = (u >= 'a' && u <= 'z')
						  || (u >= '0' && u <= '9')
						  || u == '_';
		if (!key) {
			return false;
		}
	}
		//A key starts with a letter, so that a row of numbers can never
		//pass for one.
	return cell.at(0).unicode() >= 'a' && cell.at(0).unicode() <= 'z';
}

/**
	@brief Decode a csv file content.
	The cable type file is written in utf-8 with a BOM, the same way the
	material file is, so spreadsheets open it with the right encoding. A
	file written by hand in the local encoding is still decodable:
	fromUtf8() is only used when the bytes are valid utf-8.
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

} // namespace

/**
	@brief CableTypeList::settingsKey
	@return the QSettings key holding the path of the cable type file
*/
QString CableTypeList::settingsKey()
{
	return QStringLiteral("cable-management/cable-type-list-path");
}

/**
	@brief CableTypeList::configuredPath
	@return the path of the cable type file as chosen in the preferences,
	or a null QString when the user never set one.
*/
QString CableTypeList::configuredPath()
{
	QSettings settings;
	const QString path = settings.value(settingsKey(), QStringLiteral("default")).toString();
	if (path.isEmpty() || path == QLatin1String("default")) {
		return QString();
	}
	return path;
}

/**
	@brief CableTypeList::setConfiguredPath
	Store the path of the cable type file in the preferences.
	@param path
*/
void CableTypeList::setConfiguredPath(const QString &path)
{
	QSettings settings;
	settings.setValue(settingsKey(), path.isEmpty() ? QStringLiteral("default") : path);
}

QString CableTypeList::useMaterialListSettingsKey()
{
	return QStringLiteral("cable-management/use-material-list");
}

bool CableTypeList::usesMaterialList()
{
	return QSettings().value(useMaterialListSettingsKey(), false).toBool();
}

void CableTypeList::setUsesMaterialList(bool use)
{
	QSettings().setValue(useMaterialListSettingsKey(), use);
}

QString CableTypeList::materialListCableCategorySettingsKey()
{
	return QStringLiteral("cable-management/material-list-cable-category");
}

QString CableTypeList::defaultMaterialListCableCategory()
{
	return QStringLiteral("Cable");
}

QString CableTypeList::materialListCableCategory()
{
	const QString cat = QSettings().value(
		materialListCableCategorySettingsKey(),
		defaultMaterialListCableCategory()).toString().trimmed();
	return cat.isEmpty() ? defaultMaterialListCableCategory() : cat;
}

void CableTypeList::setMaterialListCableCategory(const QString &category)
{
	const QString clean = category.trimmed();
	QSettings().setValue(
		materialListCableCategorySettingsKey(),
		clean.isEmpty() ? defaultMaterialListCableCategory() : clean);
}

QString CableTypeList::activePath()
{
	if (usesMaterialList()) {
		const QString mat = MaterialList::configuredPath();
		return mat.isEmpty() ? MaterialList::defaultPath() : mat;
	}
	const QString path = configuredPath();
	return path.isEmpty() ? defaultPath() : path;
}

/**
	@brief CableTypeList::defaultFileName
	@return the file name used when the cable type file is created without
	an explicit location.
*/
QString CableTypeList::defaultFileName()
{
	return QStringLiteral("qet_cable_types.csv");
}

/**
	@brief CableTypeList::defaultPath
	@return where the cable type file is created when no path is
	configured yet : the standard documents folder.
*/
QString CableTypeList::defaultPath()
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
	@brief CableTypeList::savedHeaderState
	@param columns how many columns the type file has now
	@return the saved column layout of the selection window, empty when the
	window was never opened, the layout could not be read back, or it was
	saved for another number of columns : a layout of five columns says
	nothing about where the columns of a ten column file stand.
*/
QByteArray CableTypeList::savedHeaderState(int columns)
{
	QSettings settings;
	const QByteArray saved = settings.value(QStringLiteral("cable-management/cable-type-list-header")).toByteArray();

	QDataStream stream(saved);
	qint32 saved_columns = 0;
	QByteArray state;
	stream >> saved_columns >> state;
	if (stream.status() != QDataStream::Ok) {
		return QByteArray();
	}
	return saved_columns == columns ? state : QByteArray();
}

/**
	@brief CableTypeList::saveHeaderState
	Remember the column layout of the selection window, together with how
	many columns it was laid out for.
	@param state the header state as saved by QHeaderView::saveState()
	@param columns how many columns the type file has
*/
void CableTypeList::saveHeaderState(const QByteArray &state, int columns)
{
	QByteArray saved;
	QDataStream stream(&saved, QIODevice::WriteOnly);
	stream << qint32(columns) << state;

	QSettings settings;
	settings.setValue(QStringLiteral("cable-management/cable-type-list-header"), saved);
}

/**
	@brief CableTypeList::savedDialogSize
	@return the size the selection window had the last time it was closed,
	an invalid size when it was never opened.
*/
QSize CableTypeList::savedDialogSize()
{
	QSettings settings;
	const QSize size(settings.value(QStringLiteral("cable-management/cable-type-list-width")).toInt(),
					 settings.value(QStringLiteral("cable-management/cable-type-list-height")).toInt());
		//A size which was never written reads back as 0x0, which Qt still
		//counts as valid : it must not be handed to resize().
	return size.isEmpty() ? QSize() : size;
}

/**
	@brief CableTypeList::saveDialogSize
	Remember the size of the selection window.
	@param size
*/
void CableTypeList::saveDialogSize(const QSize &size)
{
	if (size.isEmpty()) {
		return;
	}
	QSettings settings;
	settings.setValue(QStringLiteral("cable-management/cable-type-list-width"), size.width());
	settings.setValue(QStringLiteral("cable-management/cable-type-list-height"), size.height());
}

/**
	@brief CableTypeList::defaultColumns
	@return the columns of a brand new cable type file, in writing order.
*/
QStringList CableTypeList::defaultColumns()
{
	return withManufacturerColumns(canonicalColumns());
}

// The entry form always offers both fields. Extend an existing file only
// for values actually entered, keeping its separator and custom columns.
QStringList CableTypeList::withManufacturerColumns(QStringList columns,
		const CableTypeRecord *filled)
{
	for (const auto &key : {QStringLiteral("manufacturer"),
							QStringLiteral("manufacturer_reference")}) {
		if (!columns.contains(key) && (!filled || !filled->value(key).isEmpty()))
			columns.append(key);
	}
	return columns;
}

/**
	@brief CableTypeList::translatedColumn
	@param column a column of the cable type file
	@return that column named the way it is shown to the user, in the
	current language. A column QElectroTech doesn't know is returned as it
	is, since it can only have been named by the user.
*/
QString CableTypeList::translatedColumn(const QString &column)
{
	//The columns which are specific to a cable keep their own wording,
	//the ones shared with the material file reuse the element
	//information wording, so both catalogues read the same. The type
	//column is the exception: it is called Designation here, the way
	//the cable form calls it, and not "Article number", which is
	//what an element means by it.
	static const QMap<QString, QString> own = {
		{QStringLiteral("designation"),
		 QCoreApplication::translate("CableTypeList", "Designation")},
		{QStringLiteral("cores"),
		 QCoreApplication::translate("CableTypeList", "Number of cores")},
		{QStringLiteral("core_colors"),
		 QCoreApplication::translate("CableTypeList", "Core colors")},
		{QStringLiteral("section"),
		 QCoreApplication::translate("CableTypeList", "Cable section")},
		{QStringLiteral("color"),
		 QCoreApplication::translate("CableTypeList", "Sheath color")}
	};

	const auto it = own.constFind(column);
	if (it != own.constEnd()) {
		return it.value();
	}

	const QString translated = QETInformation::translatedInfoKey(column);
	return translated.isEmpty() ? column : translated;
}

/**
	@brief CableTypeList::translatedHeader
	The label line of a cable type file : the columns the way the user
	reads them, in the current language.
	@param columns
	@return
*/
QStringList CableTypeList::translatedHeader(const QStringList &columns)
{
	QStringList header;
	header.reserve(columns.size());
	for (const QString &column : columns) {
		header.append(translatedColumn(column));
	}
	return header;
}

/**
	@brief CableTypeList::designation
	@param record
	@return the type name of that cable, the way it shows in the
	selection list and on the drawing
*/
QString CableTypeList::designation(const CableTypeRecord &record)
{
	return record.value(QStringLiteral("designation"));
}

/**
	@brief CableTypeList::typeName
	Return the cable type name for a record. In unified material-list
	mode, "description" holds the cable designation/description (avoiding
	duplication with the article number in "designation"), falling back
	to "designation" when "description" is empty. With the setting
	typeIsPartNumber() the maker's part number goes
	first, when the line has one.
*/
QString CableTypeList::typeName(const CableTypeRecord &record, bool unified)
{
	if (unified) {
		if (typeIsPartNumber()) {
			const QString part = manufacturerReference(record).trimmed();
			if (!part.isEmpty()) {
				return part;
			}
		}
		const QString desc = record.value(QStringLiteral("description")).trimmed();
		if (!desc.isEmpty()) {
			return desc;
		}
	}
	return record.value(QStringLiteral("designation")).trimmed();
}

bool CableTypeList::typeIsPartNumber()
{
	return QSettings().value(QStringLiteral("cable/type_is_part_number"), false).toBool();
}

void CableTypeList::setTypeIsPartNumber(bool part_number)
{
	QSettings().setValue(QStringLiteral("cable/type_is_part_number"), part_number);
}

/**
	@brief CableTypeList::coreCount
	Tell how many cores a cable type holds.
	@param record
	@return the number of cores, or 0 when the file doesn't say. 0 means
	"unknown", which the selection window treats as usable : a file which
	says nothing is no reason to refuse a type.
*/
int CableTypeList::coreCount(const CableTypeRecord &record)
{
	bool ok = false;
	const int cores = record.value(QStringLiteral("cores")).trimmed().toInt(&ok);
	return (ok && cores > 0) ? cores : 0;
}

/**
	@brief CableTypeList::coreColors
	The colours of the cores, in the order they are written in the file,
	which is the order they are given to the cores of a drawn cable.
	@param record
	@return

	The cell holds the colours separated by |, ; or ,. Writing always
	uses | because it can't appear in a colour name and never needs
	quoting, reading accepts the three so a hand written file works too.
*/
QStringList CableTypeList::coreColors(const CableTypeRecord &record)
{
	QStringList colors;
	const QString cell = record.value(QStringLiteral("core_colors"));
	for (const QString &raw : cell.split(QLatin1Char('|'), Qt::SkipEmptyParts))
	{
		for (const QString &part : raw.split(QLatin1Char(';'), Qt::SkipEmptyParts))
		{
			for (const QString &color : part.split(QLatin1Char(','), Qt::SkipEmptyParts))
			{
				const QString trimmed = color.trimmed();
				if (!trimmed.isEmpty()) {
					colors.append(trimmed);
				}
			}
		}
	}
	return colors;
}

/**
	@brief CableTypeList::manufacturer
	@param record
	@return who makes that cable, from the manufacturer column -- the
	column the material file uses for the same thing -- or an empty
	string when the file has no such column or leaves the cell empty
*/
QString CableTypeList::manufacturer(const CableTypeRecord &record)
{
	return record.value(QETInformation::ELMT_MANUFACTURER).trimmed();
}

/**
	@brief CableTypeList::manufacturerReference
	@param record
	@return the part number that cable is ordered by, from the
	manufacturer_reference column, like the material file; empty when
	the file says nothing
*/
QString CableTypeList::manufacturerReference(const CableTypeRecord &record)
{
	return record.value(QETInformation::ELMT_MANUFACTURER_REF).trimmed();
}

/**
	@brief CableTypeList::fillPart
	Give a cable what this type is bought as
	@param record
	@param unified true for a line of the material file. Its designation
	column is the article number; in the file of cable types it is the
	name of the type, and there is no article number.
	@param properties the manufacturer, the three numbers, the supplier and
	the EAN are written, empty where the file says nothing
*/
void CableTypeList::fillPart(const CableTypeRecord &record, bool unified,
							 CableProperties *properties)
{
	properties->manufacturer = manufacturer(record);
	properties->manufacturer_reference = manufacturerReference(record);
	properties->article_number = unified
			? record.value(QETInformation::ELMT_DESIGNATION).trimmed() : QString();
	properties->machine_manufacturer_reference =
			record.value(QETInformation::ELMT_MACHINE_MANUFACTURER_REF).trimmed();
	properties->supplier = record.value(QETInformation::ELMT_SUPPLIER).trimmed();
	properties->ean = MaterialList::ean(record.values);
}

namespace {

bool isCableCategoryName(const QString &category)
{
	const QString clean = category.trimmed().toLower();
	if (clean.isEmpty()) {
		return false;
	}
	if (clean == CableTypeList::materialListCableCategory().trimmed().toLower()) {
		return true;
	}
	if (clean == QCoreApplication::translate("CableTypeList", "Cables").trimmed().toLower()) {
		return true;
	}
	static const QStringList known = {
		QStringLiteral("cable"),
		QStringLiteral("cables"),
		QStringLiteral("kabel"),
		QStringLiteral("kabeln"),
		QStringLiteral("câble"),
		QStringLiteral("câbles"),
		QStringLiteral("cavo"),
		QStringLiteral("cavi"),
		QStringLiteral("kable"),
		QStringLiteral("kabely")
	};
	return known.contains(clean);
}

} // namespace

bool CableTypeList::isCableRecord(const CableTypeRecord &record)
{
	return !record.value(QStringLiteral("cores")).trimmed().isEmpty()
		|| !record.value(QStringLiteral("core_colors")).trimmed().isEmpty()
		|| isCableCategoryName(record.value(QStringLiteral("category")));
}

/**
	@brief CableTypeList::headerAliasMap
	@return every accepted header cell of a cable type file, lowercased,
	mapped to the canonical column it means.

	Beside the key itself, a header may use the translated name of the
	column ("Nombre d'âmes" for cores), or the name and translation of an
	element information, so a catalogue sharing columns with the material
	file is understood in both.
*/
QMap<QString, QString> CableTypeList::headerAliasMap()
{
	QMap<QString, QString> map;

	for (const QString &key : canonicalColumns())
	{
		map.insert(key.toLower(), key);
		const QString translated = translatedColumn(key);
		if (!translated.isEmpty()) {
			map.insert(translated.toLower(), key);
		}
			//The element information spells the same column another way
			//("Article number" for designation); both are accepted, so
			//that a file written with either wording reads the same.
		const QString info_key = QETInformation::translatedInfoKey(key);
		if (!info_key.isEmpty() && info_key != translated) {
			map.insert(info_key.toLower(), key);
		}
	}

		//Every element information is an acceptable column name, so that
		//columns copied over from the material file keep their meaning.
	const QStringList keys = QETInformation::elementInfoKeys();
	for (const QString &key : keys)
	{
		if (map.contains(key.toLower())) {
			continue;
		}
		map.insert(key.toLower(), key);
		const QString translated = QETInformation::translatedInfoKey(key);
		if (!translated.isEmpty()) {
			map.insert(translated.toLower(), key);
		}
	}

		//The wording older files were written with : these French names
		//were the ones the label line carried before the interface text
		//became English, and a catalogue written with them must keep
		//reading, so each of them still means its column here.
	static const QMap<QString, QString> older_wording = {
		{QStringLiteral("désignation"),         QStringLiteral("designation")},
		{QStringLiteral("nombre d'âmes"),       QStringLiteral("cores")},
		{QStringLiteral("couleurs des âmes"),   QStringLiteral("core_colors")},
		{QStringLiteral("section du câble"),    QStringLiteral("section")},
		{QStringLiteral("couleur du fourreau"), QStringLiteral("color")}
	};
	for (auto it = older_wording.constBegin(); it != older_wording.constEnd(); ++it)
	{
		if (!map.contains(it.key())) {
			map.insert(it.key(), it.value());
		}
	}

	return map;
}

/**
	@brief CableTypeList::canonicalColumn
	Turn one header cell into a canonical column name.
	@param header_cell
	@param already_used the names chosen for the previous cells, to keep
	the header free of duplicates
	@param alias_map lowercased alias -> canonical name
	@return
*/
QString CableTypeList::canonicalColumn(const QString &header_cell,
									   const QStringList &already_used,
									   const QMap<QString, QString> &alias_map)
{
	const QString raw = header_cell.trimmed();

	if (raw.isEmpty()) {
		//A nameless column keeps its data and its place, it just can't be
		//matched to anything.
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
	@brief CableTypeList::isMachineHeaderLine
	Tell whether the second line of a cable type file is the machine
	header QElectroTech writes under the label line : the canonical
	column names, kept so that a file written in one language is still
	understood in another one.
	@param label_line the first line of the file, the one the user reads
	@param candidate the line which may be the machine header
	@param alias_map lowercased alias -> canonical name
	@return true when candidate must not be read as a record
*/
bool CableTypeList::isMachineHeaderLine(const QStringList &label_line,
										const QStringList &candidate,
										const QMap<QString, QString> &alias_map)
{
	if (candidate.isEmpty() || candidate.size() != label_line.size()) {
		return false;
	}

		//At least one cell the program really knows : a line made only
		//of key shaped words nobody here gave a meaning to is far more
		//likely to be a cable than a header.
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
			//An unknown key is still a key : the column comes back as
			//it was written, its data is never thrown away.
		if (isMachineKey(cell)) {
			continue;
		}
		return false;
	}

	return has_known_column;
}

/**
	@brief CableTypeList::load
	Read a cable type file.
	@param path
	@param data receives the columns and the records
	@param error receives a message when the file can't be read
	@return true on success
*/
bool CableTypeList::load(const QString &path, CableTypeListData *data, QString *error)
{
	if (error) {
		error->clear();
	}
	if (!data) {
		if (error) {
			*error = QCoreApplication::translate("CableTypeList", "No receiver for the cable types file.");
		}
		return false;
	}

	data->columns.clear();
	data->records.clear();
	data->separator = QLatin1Char(';');

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		if (error) {
			*error = file.errorString();
		}
		return false;
	}
	const QByteArray raw = file.readAll();
	file.close();

	const QString content = decode(raw);
	if (content.trimmed().isEmpty()) {
		return true;
	}

	const int eol = content.indexOf(QLatin1Char('\n'));
	data->separator = MaterialList::detectSeparator(eol < 0 ? content : content.left(eol));

	QList<QStringList> rows = MaterialList::parseCsv(content, data->separator);
	if (rows.isEmpty()) {
		return true;
	}

	const QStringList header = rows.takeFirst();
	const QMap<QString, QString> alias_map = headerAliasMap();

		//The label line is followed by the machine header QElectroTech
		//writes itself : the canonical names, so that the file is read
		//the same way whatever the language it was written in.
	QStringList machine_line;
	if (!rows.isEmpty() && isMachineHeaderLine(header, rows.first(), alias_map)) {
		machine_line = rows.takeFirst();
	}

	QStringList used;
	for (int i = 0; i < header.size(); ++i)
	{
		QString cell = header.at(i);
		if (i < machine_line.size() && !machine_line.at(i).isEmpty()) {
			cell = machine_line.at(i);
		}
		const QString column = canonicalColumn(cell, used, alias_map);
		used.append(column);
		data->columns.append(column);
	}

	for (const QStringList &row : std::as_const(rows))
	{
		CableTypeRecord record;
		bool empty = true;
		for (int i = 0; i < data->columns.size(); ++i)
		{
			const QString value = i < row.size() ? row.at(i) : QString();
			if (!value.isEmpty()) {
				empty = false;
			}
			record.setValue(data->columns.at(i), value);
		}
			//Cells written past the header are not thrown away : they are
			//written back the way they were read.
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
	@brief CableTypeList::writeFile
	Write a whole cable type file atomically : a crash or a full disk
	never leaves a half written catalogue behind.
	@param path
	@param data
	@param error receives a message when the file can't be written
	@return true on success
*/
bool CableTypeList::writeFile(const QString &path, const CableTypeListData &data, QString *error)
{
	if (error) {
		error->clear();
	}

	QList<QStringList> rows;
	rows.reserve(data.records.size());
	for (const CableTypeRecord &record : data.records)
	{
		QStringList row;
		row.reserve(data.columns.size());
		for (const QString &column : data.columns) {
			row.append(record.value(column));
		}
		row.append(record.extra);
		rows.append(row);
	}

	QList<QStringList> header_lines;
	header_lines.append(translatedHeader(data.columns));
	header_lines.append(data.columns);
	const QByteArray content = MaterialList::serializeCsv(header_lines, rows, data.separator);

		//The folder may not be there yet: a fresh profile has no
		//documents folder, and a path typed into the settings may name a
		//folder which was never created. QSaveFile cannot write into a
		//folder which does not exist, so without this the whole write
		//fails and the message says nothing about the real reason.
	const QString folder = QFileInfo(path).absolutePath();
	if (!folder.isEmpty() && !QDir(folder).exists() && !QDir().mkpath(folder))
	{
		if (error) {
			*error = QCoreApplication::translate(
				"CableTypeList",
				"Cannot create the folder %1 for the cable types file.").arg(folder);
		}
		return false;
	}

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
	@brief CableTypeList::appendRecord
	Add one cable type at the end of a cable type file.
	The file is read again first: changes the user just saved from his
	spreadsheet are part of what gets rewritten, never dropped.
	@param path
	@param record
	@param error receives a message when the file can't be written
	@return true on success
*/
bool CableTypeList::appendRecord(const QString &path, const CableTypeRecord &record, QString *error)
{
	if (error) {
		error->clear();
	}

	CableTypeListData data;
	if (hasContent(path))
	{
		if (!load(path, &data, error)) {
			return false;
		}
		if (data.columns.isEmpty())
		{
			if (error) {
				*error = QCoreApplication::translate("CableTypeList", "The file contains no header: missing columns.");
			}
			return false;
		}
	}
	else
	{
		data.columns = defaultColumns();
		data.separator = QLatin1Char(';');
	}

	data.columns = withManufacturerColumns(data.columns, &record);
	data.records.append(record);
	return writeFile(path, data, error);
}

/**
	@brief CableTypeList::updateRecord
	Rewrite one line of a cable type file, the way a spreadsheet saves a
	row he just edited: the line is found as it stands at this moment,
	replaced by what the user left, and the whole file is written again
	-- so the changes he saved from his spreadsheet in the meantime are
	part of it rather than being thrown away.
	@param path the file to write
	@param before the line as it stands in the file right now
	@param after the line as the user left it
	@param error receives a message when the file can't be written, or
	when the line he started from is no longer in it
	@return true on success
*/
bool CableTypeList::updateRecord(const QString &path,
								 const CableTypeRecord &before,
								 const CableTypeRecord &after,
								 QString *error)
{
	if (error) {
		error->clear();
	}

	CableTypeListData data;
	if (!load(path, &data, error)) {
		return false;
	}
	if (data.columns.isEmpty())
	{
		if (error) {
			*error = QCoreApplication::translate("CableTypeList", "The file contains no header: missing columns.");
		}
		return false;
	}

	int row = -1;
	for (int i = 0; i < data.records.size(); ++i)
	{
		if (data.records.at(i) == before) {
			row = i;
			break;
		}
	}
	if (row < 0)
	{
			//The line he started from is gone: rewriting whatever stands
			//there now would overwrite somebody else's work.
		if (error) {
			*error = QCoreApplication::translate("CableTypeList",
												 "This entry no longer exists in the file: it may have been modified in the meantime.");
		}
		return false;
	}

	data.columns = withManufacturerColumns(data.columns, &after);
	data.records[row] = after;
	return writeFile(path, data, error);
}

/**
	@brief CableTypeList::createFile
	Create an empty cable type file holding only the header lines.
	@param path
	@param error receives a message when the file can't be written
	@return true on success
*/
bool CableTypeList::createFile(const QString &path, QString *error)
{
	if (error) {
		error->clear();
	}

	if (hasContent(path))
	{
		if (error) {
			*error = QCoreApplication::translate("CableTypeList", "The file already exists and is not empty.");
		}
		return false;
	}

	CableTypeListData data;
	data.columns = defaultColumns();
	data.separator = QLatin1Char(';');
	return writeFile(path, data, error);
}

/**
	@brief CableTypeList::isEmptyFile
	@param path
	@return true when no file, or an empty one, exists at path
*/
bool CableTypeList::isEmptyFile(const QString &path)
{
	return !hasContent(path);
}

bool CableTypeList::loadFromMaterialList(const QString &path, CableTypeListData *data, QString *error)
{
	if (error) {
		error->clear();
	}
	if (!data) {
		if (error) {
			*error = QCoreApplication::translate("CableTypeList", "No receiver for the cable types file.");
		}
		return false;
	}

	data->columns.clear();
	data->records.clear();
	data->separator = QLatin1Char(';');

	MaterialListData mat;
	if (!MaterialList::loadAll(path, &mat, error)) {
		return false;
	}

	data->separator = mat.separator;
	static const QStringList preferred_columns = {
		QStringLiteral("description"),
		QStringLiteral("cores"),
		QStringLiteral("core_colors"),
		QStringLiteral("designation"),
		QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference"),
		QStringLiteral("machine_manufacturer_reference"),
		QStringLiteral("supplier"),
		QStringLiteral("ean"),
			//The EAN too, see MaterialList::ean()
		QStringLiteral("GTIN"),
		QStringLiteral("gtin"),
		QStringLiteral("unity"),
		QStringLiteral("unit_price"),
		QStringLiteral("notes")
	};
	for (const QString &col : preferred_columns) {
		if (col == QLatin1String("description")
			|| col == QLatin1String("cores")
			|| col == QLatin1String("core_colors")
			|| col == QLatin1String("designation")
			|| mat.columns.contains(col)) {
			data->columns.append(col);
		}
	}

	for (const MaterialRecord &mrec : std::as_const(mat.records)) {
		CableTypeRecord crec;
		crec.values = mrec.values;
		crec.extra = mrec.extra;
		crec.other_list = mrec.other_list;
		if (isCableRecord(crec)) {
			data->records.append(crec);
		}
	}
	return true;
}

bool CableTypeList::appendRecordToMaterialList(const QString &path,
											   const CableTypeRecord &record,
											   QString *error)
{
	if (error) {
		error->clear();
	}

	MaterialListData mat;
	if (hasContent(path)) {
		if (!MaterialList::load(path, &mat, error)) {
			return false;
		}
		if (mat.columns.isEmpty()) {
			if (error) {
				*error = QCoreApplication::translate("CableTypeList", "The file contains no header: missing columns.");
			}
			return false;
		}
	} else {
		mat.columns = MaterialList::defaultColumns();
		mat.separator = QLatin1Char(';');
	}

	for (const QString &col : {QStringLiteral("designation"),
							   QStringLiteral("cores"),
							   QStringLiteral("core_colors")}) {
		if (!mat.columns.contains(col)) {
			mat.columns.append(col);
		}
	}
	for (auto it = record.values.cbegin(); it != record.values.cend(); ++it) {
		if (!it.value().trimmed().isEmpty() && !mat.columns.contains(it.key())) {
			mat.columns.append(it.key());
		}
	}

	MaterialRecord mrec;
	mrec.values = record.values;
	mrec.extra = record.extra;
	if (mat.columns.contains(QStringLiteral("category"))
		&& mrec.value(QStringLiteral("category")).trimmed().isEmpty()) {
		mrec.setValue(QStringLiteral("category"), materialListCableCategory());
	}
	mat.records.append(mrec);
	return MaterialList::writeFile(path, mat, error);
}

bool CableTypeList::updateRecordInMaterialList(const QString &path,
											   const CableTypeRecord &before,
											   const CableTypeRecord &after,
											   QString *error)
{
	if (error) {
		error->clear();
	}

	MaterialListData mat;
	if (!MaterialList::load(path, &mat, error)) {
		return false;
	}
	if (mat.columns.isEmpty()) {
		if (error) {
			*error = QCoreApplication::translate("CableTypeList", "The file contains no header: missing columns.");
		}
		return false;
	}

	int row = -1;
	for (int i = 0; i < mat.records.size(); ++i) {
		if (mat.records.at(i).values == before.values) {
			row = i;
			break;
		}
	}
	if (row < 0) {
		for (int i = 0; i < mat.records.size(); ++i) {
			const MaterialRecord &cand = mat.records.at(i);
			if (cand.value(QStringLiteral("description")) == before.value(QStringLiteral("description"))
				&& cand.value(QStringLiteral("designation")) == before.value(QStringLiteral("designation"))
				&& cand.value(QStringLiteral("cores")) == before.value(QStringLiteral("cores"))
				&& cand.value(QStringLiteral("core_colors")) == before.value(QStringLiteral("core_colors"))
				&& cand.value(QStringLiteral("manufacturer")) == before.value(QStringLiteral("manufacturer"))
				&& cand.value(QStringLiteral("manufacturer_reference")) == before.value(QStringLiteral("manufacturer_reference"))) {
				row = i;
				break;
			}
		}
	}
	if (row < 0) {
		if (error) {
			*error = QCoreApplication::translate(
				"CableTypeList",
				"This entry no longer exists in the file: it may have been modified in the meantime.");
		}
		return false;
	}

	for (const QString &col : {QStringLiteral("cores"), QStringLiteral("core_colors")}) {
		if (!mat.columns.contains(col)) {
			mat.columns.append(col);
		}
	}
	for (auto it = after.values.cbegin(); it != after.values.cend(); ++it) {
		if (!it.value().trimmed().isEmpty() && !mat.columns.contains(it.key())) {
			mat.columns.append(it.key());
		}
		mat.records[row].setValue(it.key(), it.value());
	}
	mat.records[row].extra = after.extra;
	return MaterialList::writeFile(path, mat, error);
}

bool CableTypeList::importIntoMaterialList(const QString &cable_path,
										   const QString &material_path,
										   int *imported_count,
										   int *skipped_count,
										   QString *error,
										   const QString &category_override)
{
	if (imported_count) {
		*imported_count = 0;
	}
	if (skipped_count) {
		*skipped_count = 0;
	}
	if (error) {
		error->clear();
	}

	CableTypeListData cable_data;
	if (!load(cable_path, &cable_data, error)) {
		return false;
	}
	if (cable_data.records.isEmpty()) {
		return true;
	}

	MaterialListData mat;
	if (hasContent(material_path)) {
		if (!MaterialList::load(material_path, &mat, error)) {
			return false;
		}
		if (mat.columns.isEmpty()) {
			if (error) {
				*error = QCoreApplication::translate("CableTypeList", "The file contains no header: missing columns.");
			}
			return false;
		}
	} else {
		mat.columns = MaterialList::defaultColumns();
		mat.separator = QLatin1Char(';');
	}

	for (const QString &col : {QStringLiteral("description"),
							   QStringLiteral("cores"),
							   QStringLiteral("core_colors")}) {
		if (!mat.columns.contains(col)) {
			mat.columns.append(col);
		}
	}

	const QString cable_category = category_override.trimmed().isEmpty()
		? materialListCableCategory()
		: category_override.trimmed();

	int imported = 0;
	int skipped = 0;
	for (const CableTypeRecord &crec : std::as_const(cable_data.records)) {
		const QString cable_desig = crec.value(QStringLiteral("designation")).trimmed();
		const QString cable_desc = crec.value(QStringLiteral("description")).trimmed();
		// Move the separate cable list's Designation into MaterialList's description
		// when no description is present yet, so the text is not duplicated in
		// both Article number and Description.
		const QString target_desc = cable_desc.isEmpty() ? cable_desig : cable_desc;
		const QString target_art = cable_desc.isEmpty() ? QString() : cable_desig;
		const QString cores = crec.value(QStringLiteral("cores")).trimmed();
		const QString colors = crec.value(QStringLiteral("core_colors")).trimmed();
		const QString mfr = crec.value(QStringLiteral("manufacturer")).trimmed();
		const QString ref = crec.value(QStringLiteral("manufacturer_reference")).trimmed();

		bool duplicate = false;
		for (const MaterialRecord &existing : std::as_const(mat.records)) {
			const QString ex_desc = existing.value(QStringLiteral("description")).trimmed();
			const QString ex_art = existing.value(QStringLiteral("designation")).trimmed();
			const bool same_text = (!target_desc.isEmpty()
									&& (ex_desc.compare(target_desc, Qt::CaseInsensitive) == 0
										|| ex_art.compare(target_desc, Qt::CaseInsensitive) == 0))
								   || (target_desc.isEmpty() && ex_desc.isEmpty() && ex_art.isEmpty());
			if (same_text
				&& existing.value(QStringLiteral("cores")).trimmed() == cores
				&& existing.value(QStringLiteral("core_colors")).trimmed() == colors
				&& existing.value(QStringLiteral("manufacturer")).trimmed() == mfr
				&& existing.value(QStringLiteral("manufacturer_reference")).trimmed() == ref) {
				duplicate = true;
				break;
			}
		}
		if (duplicate) {
			++skipped;
			continue;
		}

		MaterialRecord mrec;
		for (auto it = crec.values.cbegin(); it != crec.values.cend(); ++it) {
			if (it.key() == QLatin1String("designation") || it.key() == QLatin1String("description")) {
				continue;
			}
			if (!it.value().trimmed().isEmpty() && !mat.columns.contains(it.key())) {
				mat.columns.append(it.key());
			}
			mrec.setValue(it.key(), it.value());
		}
		if (!target_desc.isEmpty()) {
			mrec.setValue(QStringLiteral("description"), target_desc);
		}
		if (!target_art.isEmpty()) {
			mrec.setValue(QStringLiteral("designation"), target_art);
		}
		mrec.extra = crec.extra;
		if (mat.columns.contains(QStringLiteral("category"))
			&& mrec.value(QStringLiteral("category")).trimmed().isEmpty()) {
			mrec.setValue(QStringLiteral("category"), cable_category);
		}
		mat.records.append(mrec);
		++imported;
	}

	if (imported_count) {
		*imported_count = imported;
	}
	if (skipped_count) {
		*skipped_count = skipped;
	}

	if (imported == 0) {
		return true;
	}
	return MaterialList::writeFile(material_path, mat, error);
}
