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
#include "edzpackage.h"

#include "edzsevenzip.h"

#include <QDomDocument>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QFile>

namespace {
	/// the folder of the archive an item of the manifest sits in, by its type
	QString folderOf(const QString &type)
	{
		if (type == QLatin1String("partxml")) return QStringLiteral("items/partxml/");
		if (type == QLatin1String("macro")) return QStringLiteral("items/macro/");
		if (type == QLatin1String("picture")) return QStringLiteral("items/picture/");
		if (type == QLatin1String("document")) return QStringLiteral("items/document/");
		return QStringLiteral("items/") + type + QLatin1Char('/');
	}

	bool is3D(const QString &name, const QString &locator)
	{
		return name == QLatin1String("graphicmacro")
			|| QFileInfo(locator).completeBaseName().endsWith(
				   QLatin1String("_3D"), Qt::CaseInsensitive);
	}
}

/**
	@brief EdzPackage::readArchive
	Reads the list of files of the .edz and its manifest.xml; nothing
	else is unpacked.
	@return false if the archive cannot be read
*/
bool EdzPackage::readArchive(const QString &edz_path)
{
	m_parts.clear();
	m_files.clear();
	m_error.clear();

	QVector<SevenZipEntry> entries;
	if (!sevenZipList(edz_path, entries, m_error))
		return false;
	QStringList names;
	for (const SevenZipEntry &e : std::as_const(entries)) {
		if (e.dir) continue;
		m_files.append({e.name, e.size});
		names << e.name;
	}

	const QString manifest = QStringLiteral("manifest.xml");
	if (names.contains(manifest, Qt::CaseInsensitive)) {
		QTemporaryDir dir;
		QString error;
		if (dir.isValid()
				&& sevenZipExtract(edz_path, dir.path(), error,
								   [](const QString &name) {
			return name.compare(QLatin1String("manifest.xml"),
								Qt::CaseInsensitive) == 0;
		}, 16 * 1024 * 1024)) {
			QFile file(dir.filePath(manifest));
			if (file.open(QIODevice::ReadOnly) && readManifest(file.readAll())
					&& !m_parts.isEmpty())
				return true;
		}
	}
	readFileNames(names);
	if (m_parts.isEmpty()) {
		m_error = tr("No part (*.part.xml) found inside the .edz");
		return false;
	}
	return true;
}

/**
	@brief EdzPackage::readManifest
	@param manifest : the content of manifest.xml
	@return false if it is not a manifest
*/
bool EdzPackage::readManifest(const QByteArray &manifest)
{
	m_parts.clear();
	QDomDocument doc;
	if (!doc.setContent(manifest)
			|| doc.documentElement().tagName() != QLatin1String("manifest"))
		return false;

	const QDomNodeList packages = doc.elementsByTagName(QStringLiteral("package"));
	for (int i = 0 ; i < packages.size() ; ++i) {
		const QDomElement package = packages.at(i).toElement();
		if (package.attribute(QStringLiteral("type")) != QLatin1String("part"))
			continue;
		EdzPackagePart part;
		part.key = package.attribute(QStringLiteral("key"),
									 package.attribute(QStringLiteral("name")));
		const QDomNodeList items = package.elementsByTagName(QStringLiteral("item"));
		for (int k = 0 ; k < items.size() ; ++k) {
			const QDomElement item = items.at(k).toElement();
			const QString type = item.attribute(QStringLiteral("type"));
			const QString name = item.attribute(QStringLiteral("name"));
			QString locator = item.attribute(QStringLiteral("locator"));
			locator.replace(QLatin1Char('\\'), QLatin1Char('/'));
			if (locator.isEmpty() || locator.contains(QLatin1String("..")))
				continue;
			const QString path = folderOf(type) + locator;
			if (type == QLatin1String("partxml")) {
				if (name == QLatin1String("part")) part.part_xml = path;
				else if (name == QLatin1String("connectionpoints")) part.connection_points = path;
				else if (name == QLatin1String("manufacturer")) part.manufacturer_xml = path;
			} else if (type == QLatin1String("macro")) {
				if (is3D(name, locator)) part.macros_3d << path;
				else part.macros << path;
			} else if (type == QLatin1String("picture")) {
				if (part.picture.isEmpty()) part.picture = path;
			} else if (type == QLatin1String("document")) {
				part.documents << path;
			}
		}
		if (!part.part_xml.isEmpty())
			m_parts << part;
	}
	return true;
}

/**
	@brief EdzPackage::readFileNames
	Describes a package without manifest from the names of its files: one
	part per *.part.xml, with the macros, picture and connection points
	whose names start like it.
*/
void EdzPackage::readFileNames(const QStringList &names)
{
	m_parts.clear();
	int part_files = 0;
	for (const QString &name : names)
		if (name.endsWith(QLatin1String(".part.xml"), Qt::CaseInsensitive))
			++part_files;
	for (const QString &name : names) {
		if (!name.endsWith(QLatin1String(".part.xml"), Qt::CaseInsensitive))
			continue;
		EdzPackagePart part;
		part.part_xml = name;
		part.key = QFileInfo(name).fileName();
		part.key.chop(int(qstrlen(".part.xml")));
		const QString type = part.key.section(QLatin1Char('.'), 1);
		for (const QString &other : names) {
			const QString base = QFileInfo(other).completeBaseName();
			if (other.endsWith(QLatin1String(".connectionpoints.xml"), Qt::CaseInsensitive)
					&& other.contains(part.key, Qt::CaseInsensitive))
				part.connection_points = other;
			else if (other.endsWith(QLatin1String(".manufacturer.xml"), Qt::CaseInsensitive))
				part.manufacturer_xml = other;
			else if (other.endsWith(QLatin1String(".ema"), Qt::CaseInsensitive)
					 && (part_files == 1 || base.startsWith(type, Qt::CaseInsensitive))) {
				if (is3D(QString(), other)) part.macros_3d << other;
				else part.macros << other;
			}
			else if (other.startsWith(QLatin1String("items/picture/"))
					 && part.picture.isEmpty())
				part.picture = other;
			else if (other.startsWith(QLatin1String("items/document/")))
				part.documents << other;
		}
		m_parts << part;
	}
}

quint64 EdzPackage::sizeOf(const QString &name) const
{
	for (const auto &file : m_files)
		if (file.first == name) return file.second;
	return 0;
}
