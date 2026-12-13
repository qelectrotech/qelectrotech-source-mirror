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
#ifndef EDZPACKAGE_H
#define EDZPACKAGE_H

#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <QVector>

/**
	@brief One part of an EPLAN Data Portal package (.edz), as its
	manifest.xml lists it. Paths are relative to the root of the archive,
	with '/'.
*/
struct EdzPackagePart
{
	QString key;                ///< part number, e.g. "INO.GL20-1600END-INT"
	QString part_xml;           ///< items/partxml/<key>.part.xml
	QString connection_points;  ///< items/partxml/<key>.connectionpoints.xml, may be empty
	QString manufacturer_xml;   ///< items/partxml/<short name>.manufacturer.xml, may be empty
	QStringList macros;         ///< 2D macros (schematic, overview ...): items/macro/...
	QStringList macros_3d;      ///< 3D macros ("graphicmacro", "*_3D.ema"): may hold the panel layout
	QString picture;            ///< product picture, may be empty
	QStringList documents;      ///< data sheets and manuals (PDF ...)
};

/**
	@brief The table of contents of an EPLAN Data Portal package (.edz).

	An .edz is a 7-Zip archive with a manifest.xml that lists its parts:
	the part itself and, for a PLC or a drive, its accessories (expansion
	cards ...), each with its part data, connection points, EPLAN macros,
	picture and documents. EdzPackage reads that list, either from the
	archive itself (without unpacking anything else) or from an unpacked
	manifest.xml. A package without manifest is described from the names
	of its files.
*/
class EdzPackage
{
	Q_DECLARE_TR_FUNCTIONS(EdzPackage)

	public:
		bool readArchive(const QString &edz_path);
		bool readManifest(const QByteArray &manifest);
		void readFileNames(const QStringList &names);

		QVector<EdzPackagePart> parts() const { return m_parts; }
		/// every file of the archive with its unpacked size
		QVector<QPair<QString, quint64>> files() const { return m_files; }
		quint64 sizeOf(const QString &name) const;
		QString errorString() const { return m_error; }

	private:
		QVector<EdzPackagePart> m_parts;
		QVector<QPair<QString, quint64>> m_files;
		QString m_error;
};

#endif // EDZPACKAGE_H
