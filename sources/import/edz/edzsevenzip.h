/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef EDZSEVENZIP_H
#define EDZSEVENZIP_H

#include <QString>
#include <QVector>

#include <functional>

/**
	Extract every entry of the 7-Zip archive at @a archivePath into @a destDir,
	using the bundled (public-domain) LZMA SDK — no external 7-Zip needed;
	a ZIP archive (a zipped .edz) is read with the bundled miniz.
	An entry whose name is absolute, holds a ':', has a part ending in a dot
	or a space, or climbs out of @a destDir with ".." stops the extraction
	with an error; nothing is written outside it.
	@return true on success; on failure @a error explains why.
*/
bool sevenZipExtract(const QString &archivePath, const QString &destDir,
		     QString &error);

/// An entry of a 7-Zip archive, as sevenZipList() gives it
struct SevenZipEntry
{
	QString name;      ///< path inside the archive, with '/'
	quint64 size = 0;  ///< unpacked size in bytes
	bool dir = false;
};

/**
	The entries of the 7-Zip archive at @a archivePath, without unpacking
	anything.
	@return true on success; on failure @a error explains why.
*/
bool sevenZipList(const QString &archivePath, QVector<SevenZipEntry> &entries,
		  QString &error);

/**
	Like sevenZipExtract(), but only the entries @a accept takes (by their
	name inside the archive, with '/'), and at most @a maxBytes unpacked
	bytes in all (0: no limit). Entries left out are not decoded: in an
	archive that is not solid, as EPLAN writes them, that also saves the
	time of unpacking them.
*/
bool sevenZipExtract(const QString &archivePath, const QString &destDir,
		     QString &error,
		     const std::function<bool(const QString &)> &accept,
		     quint64 maxBytes = 0);

#endif // EDZSEVENZIP_H
