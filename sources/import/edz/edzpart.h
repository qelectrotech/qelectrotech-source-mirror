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
#ifndef EDZPART_H
#define EDZPART_H

#include <QString>
#include <QList>
#include <QMap>

class QDomElement;

/** One physical connection of an EPLAN part (a pin/terminal). */
struct EdzPin {
	QString designation;   ///< terminal id, e.g. "1", "PE"
	QString description;   ///< function label, e.g. "L+"
	QString group;         ///< connector group: terminalNr if present, else functiondefinition
	/// EPLAN function definition category.group.id, e.g. 300.1.2 = PLC
	/// connection, digital input (0 when the part data names none)
	int def_category = 0, def_group = 0, def_id = 0;
	QString channel;       ///< channel designation (idx1), e.g. "Channel 1"
};

/**
	@brief What a connection point of a part takes, from the
	connectionpoints.xml of an EDZ: wire cross-section, torque and tool.
*/
struct EdzConnectionPoint {
	QString name;           ///< connection designation, e.g. "A1"
	double min_section = 0; ///< mm2, 0: not given
	double max_section = 0; ///< mm2, 0: not given
	double torque = 0;      ///< Nm, 0: not given
	QString screwdriver;    ///< e.g. "PH3"
	int max_wires = 0;
};

/**
	@brief The portable data of an EPLAN part, read from its part.xml.

	Mirrors the fields the standalone edz2qet.py prototype maps: identity and
	metadata, localized names (2-letter language -> text) and the connection
	list. Geometry from the EPLAN macro is intentionally ignored — the importer
	generates a generic symbol from the pin list instead.
*/
class EdzPart
{
	public:
		bool parse(const QString &part_xml_path);
		/// the same from memory: an EPLAN.PartsManagement document, of
		/// which the first <part> is read
		bool parse(const QByteArray &part_xml);
		QString errorString() const { return m_error; }

		QString partNumber()   const { return m_part_number; }
		QString manufacturer() const { return m_manufacturer; }
		/// the display name instead of EPLAN's short code ("BEC" -> "Beckhoff")
		void setManufacturer(const QString &name) { m_manufacturer = name; }
		QString orderNumber()  const { return m_order_number; }
		QString typeNumber()   const { return m_type_number; }
		QString description()  const { return m_description; }
		QString comment()      const { return m_comment; }
		QString picture()      const { return m_picture; }
		QMap<QString, QString> names() const { return m_names; }
		QList<EdzPin> pins()   const { return m_pins; }
		/// an attribute of the <part> as it is, e.g. "P_ARTICLE_WEIGHT"
		QString attribute(const QString &name) const { return m_attributes.value(name); }
		/// the texts of the free properties (product line, series ...)
		QStringList freeTexts() const { return m_free_texts; }

		/// one language of an EPLAN multilingual text: Turkish, else
		/// English, else the first one
		static QString text(const QString &multilingual);
		/// the connection points of a connectionpoints.xml
		static QList<EdzConnectionPoint> connectionPoints(const QByteArray &xml);
		/// the long name of the manufacturer of a manufacturer.xml ("INOVANCE")
		static QString manufacturerName(const QByteArray &xml);

	private:
		bool parsePart(const QDomElement &part);

		QString m_error;
		QString m_part_number;
		QString m_manufacturer;
		QString m_order_number;
		QString m_type_number;
		QString m_description;   ///< DESCR1, preferred English (for element-info)
		QString m_comment;       ///< DESCR2, preferred English
		QString m_picture;       ///< picture file name, if any
		QMap<QString, QString> m_names;   ///< 2-letter lang -> localized name
		QList<EdzPin> m_pins;
		QMap<QString, QString> m_attributes;
		QStringList m_free_texts;
};

#endif // EDZPART_H
