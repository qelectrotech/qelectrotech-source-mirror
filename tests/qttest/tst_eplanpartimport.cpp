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
#include "qetapptest.h"

#include "cli_export.h"
#include "container/miniz/miniz.h"
#include "container/qetzip.h"
#include "import/edz/edzpart.h"
#include "import/elementfingerprint.h"
#include "import/macropackage/macropackagetree.h"
#include "import/macropackage/macropackage.h"
#include "import/aasx/aasxpackage.h"
#include "import/eplandxf/dwgreader.h"
#include "import/eplandxf/eplandxfreader.h"
#include "import/eplandxf/eplanelementbuilder.h"
#include "import/eplandxf/eplanimportdialog.h"
#include "import/eplandxf/eplanmacroreader.h"
#include "import/eplandxf/eplanpartimporter.h"
#include "import/plcchannels.h"

#include <QCheckBox>
#include <QDirIterator>
#include <QDomDocument>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QRegularExpression>

/**
	The part import of manufacturer EPLAN data (File > Import > Import
	part...): an EPLAN Data Portal DXF package, zipped or unpacked, a
	single DXF with black-box frames, the part data of an .edz, and the
	element fingerprint that keeps elements edited since their import.
	All the data is made up here: a few lines of ASCII DXF and a
	commercialdata.csv. By default the import takes over the technical
	data with a generic symbol; the manufacturer's drawing only with
	setManufacturerGraphics(true).
*/
class TstEplanPartImport : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	/// one DXF group code and its value
	static QByteArray code(int c, const QByteArray &value)
	{
		return QByteArray::number(c) + "\n" + value + "\n";
	}

	static QByteArray line(double x1, double y1, double x2, double y2)
	{
		return code(0, "LINE") + code(8, "0")
			+ code(10, QByteArray::number(x1)) + code(20, QByteArray::number(y1))
			+ code(11, QByteArray::number(x2)) + code(21, QByteArray::number(y2));
	}

	static QByteArray attrib(const QByteArray &tag, const QByteArray &text)
	{
		return code(0, "ATTRIB") + code(2, tag) + code(1, text);
	}

	/// an EPLAN connection point: an INSERT with its designation and
	/// connection description
	static QByteArray pin(double x, double y, const QByteArray &name, const QByteArray &function)
	{
		return code(0, "INSERT") + code(2, "CP")
			+ code(10, QByteArray::number(x)) + code(20, QByteArray::number(y))
			+ attrib("Connection_Name", name) + attrib("Connection_Description", function)
			+ code(0, "SEQEND");
	}

	/**
		A device of 16 x 24 mm: its frame, the device tag -KF1 and three
		connection points on its left side, two PLC inputs and their
		reference, as EPLAN exports a schematic macro.
	*/
	static QByteArray deviceDxf()
	{
		QByteArray dxf;
		dxf += code(0, "SECTION") + code(2, "BLOCKS");
		dxf += code(0, "BLOCK") + code(2, "CP") + code(10, "0") + code(20, "0") + code(0, "ENDBLK");
		dxf += code(0, "ENDSEC");
		dxf += code(0, "SECTION") + code(2, "ENTITIES");
		dxf += line(0, 0, 16, 0) + line(16, 0, 16, 24) + line(16, 24, 0, 24) + line(0, 24, 0, 0);
		dxf += pin(0, 20, "1", "DI0") + pin(0, 12, "2", "DI1") + pin(0, 4, "3", "M");
		dxf += code(0, "INSERT") + code(2, "CP") + code(10, "8") + code(20, "28")
			+ attrib("DT_Name", "-KF1") + code(0, "SEQEND");
		dxf += code(0, "ENDSEC") + code(0, "EOF");
		return dxf;
	}

	/**
		Two black-box frames (EPLAN "Symbol14" blocks) side by side, one
		with two inputs, one with two outputs: a single DXF of a device
		in two parts.
	*/
	static QByteArray blackBoxDxf()
	{
		QByteArray dxf;
		dxf += code(0, "SECTION") + code(2, "BLOCKS");
		dxf += code(0, "BLOCK") + code(2, "CP") + code(10, "0") + code(20, "0") + code(0, "ENDBLK");
		dxf += code(0, "BLOCK") + code(2, "Symbol14_box") + code(10, "0") + code(20, "0");
		dxf += line(0, 0, 20, 0) + line(20, 0, 20, 40) + line(20, 40, 0, 40) + line(0, 40, 0, 0);
		dxf += code(0, "ENDBLK");
		dxf += code(0, "ENDSEC");
		dxf += code(0, "SECTION") + code(2, "ENTITIES");
		for (const double x : {0.0, 40.0})
			dxf += code(0, "INSERT") + code(2, "Symbol14_box")
				+ code(10, QByteArray::number(x)) + code(20, "0");
		dxf += pin(0, 32, "1", "DI0") + pin(0, 24, "2", "DI1");
		dxf += pin(40, 32, "11", "DQ0") + pin(40, 24, "12", "DQ1");
		dxf += code(0, "ENDSEC") + code(0, "EOF");
		return dxf;
	}

	/**
		An EPLAN window macro with one multi-line schematic variant: a
		black box of 16 x 24 mm with the letters KF and two connection
		points on its left side.
	*/
	static QByteArray smallMacro()
	{
		return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		       "<EplanPxfRoot Type=\"WindowMacro\" Description=\"en_US@Input module;\">\n"
		       " <MacroVariant MacroFuncType=\"1\" VariantId=\"0\">\n"
		       "  <O17><S40x1201 A762=\"0/0\"/><S89x5 A1651=\"0/0\" A1652=\"16/24\"/>"
		       "<P150 P20013=\"KF\"/></O17>\n"
		       "  <O17 A185=\"1\" A186=\"en_US@DI0;\"><S40x1201 A762=\"0/16\"/></O17>\n"
		       "  <O17 A185=\"2\" A186=\"en_US@DI1;\"><S40x1201 A762=\"0/8\"/></O17>\n"
		       " </MacroVariant>\n"
		       "</EplanPxfRoot>\n";
	}

	/// a drawing without connection points, as a panel layout or a
	/// manufacturer's front view
	static QByteArray drawingOnlyDxf()
	{
		return code(0, "SECTION") + code(2, "ENTITIES")
			+ line(0, 0, 30, 0) + line(30, 0, 30, 50) + line(30, 50, 0, 50) + line(0, 50, 0, 0)
			+ code(0, "ENDSEC") + code(0, "EOF");
	}

	/// deviceDxf() with a text of the manufacturer's drawing in its frame
	static QByteArray deviceDxfWithText()
	{
		QByteArray dxf = deviceDxf();
		const QByteArray text = code(0, "TEXT") + code(8, "0") + code(10, "8") + code(20, "12")
					+ code(40, "2.5") + code(1, "DRAWN-BY-MAKER");
		const QByteArray end = code(0, "ENDSEC") + code(0, "EOF");
		dxf.chop(end.size());
		return dxf + text + end;
	}

	static QByteArray commercialData()
	{
		return "\"Order number\",\"Type number\",\"Manufacturer (full name)\","
		       "\"Description 1\",\"Product group\"\r\n"
		       "\"1234567\",\"TYPE-1\",\"Acme\",\"Input module, 2 channels\",\"PLC\"\r\n";
	}

	/// the files of a Data Portal package, by their path in it
	static QList<QetZip::Entry> packageEntries()
	{
		return {{QStringLiteral("commercialdata.csv"), commercialData()},
			{QStringLiteral("dxf/1234567/1/1234567_A1.dxf"), deviceDxf()}};
	}

	static QDomDocument readXml(const QString &path)
	{
		QDomDocument doc;
		QFile file(path);
		if (file.open(QIODevice::ReadOnly))
			doc.setContent(&file);
		return doc;
	}

	static QString info(const QDomDocument &element, const QString &name)
	{
		const QDomNodeList list = element.elementsByTagName(QStringLiteral("elementInformation"));
		for (int i = 0; i < list.size(); ++i) {
			const QDomElement e = list.at(i).toElement();
			if (e.attribute(QStringLiteral("name")) == name)
				return e.text();
		}
		return QString();
	}

	static QStringList terminalNames(const QDomDocument &element)
	{
		QStringList names;
		const QDomNodeList list = element.elementsByTagName(QStringLiteral("terminal"));
		for (int i = 0; i < list.size(); ++i) {
			const QDomElement t = list.at(i).toElement();
			if (t.hasAttribute(QStringLiteral("x")))
				names << t.attribute(QStringLiteral("name"));
		}
		return names;
	}

	QString writeFile(const QString &relative, const QByteArray &content)
	{
		const QString path = m_dir.filePath(relative);
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly))
			return QString();
		file.write(content);
		return path;
	}

	private slots:
		/// The reader finds the connection points, their descriptions and
		/// the device tag by the EPLAN attribute tags
		void dxfReader()
		{
			EplanDxfReader reader;
			QVERIFY2(reader.read(deviceDxf()), qPrintable(reader.errorString()));
			QCOMPARE(reader.pins().size(), 3);
			QCOMPARE(reader.pins().at(0).name, QStringLiteral("1"));
			QCOMPARE(reader.pins().at(0).function, QStringLiteral("DI0"));
			QCOMPARE(reader.pins().at(0).pos, QPointF(0, 20));
			QCOMPARE(reader.lines().size(), 4);
			QCOMPARE(reader.deviceTag(), QStringLiteral("-KF1"));
			QVERIFY(reader.boxes().isEmpty());

			QVERIFY(!reader.read("no dxf at all\n"));
			QVERIFY(!reader.errorString().isEmpty());
		}

		/// A zipped Data Portal package: manufacturer, product group and
		/// type from commercialdata.csv, one element per variant
		void package()
		{
			const QString zip = m_dir.filePath(QStringLiteral("MAC_1234567.zip"));
			QString error;
			QVERIFY2(QetZip::write(zip, packageEntries(), &error), qPrintable(error));

			const QMap<QString, QString> part = EplanPartImporter::packageInfo(zip, &error);
			QCOMPARE(part.value(QStringLiteral("Type number")), QStringLiteral("TYPE-1"));
			QCOMPARE(part.value(QStringLiteral("Articles")), QStringLiteral("1234567"));

			const QString collection = m_dir.filePath(QStringLiteral("zipped"));
			EplanPartImporter importer;
			QVERIFY2(importer.importPackage(zip, QString(), collection),
				 qPrintable(importer.errorString()));
			const QString element = collection + QStringLiteral("/Acme/PLC/TYPE-1/TYPE-1.elmt");
			QCOMPARE(importer.writtenPaths(), QStringList{element});
			for (const QString &folder : {QStringLiteral("/Acme"), QStringLiteral("/Acme/PLC"),
						      QStringLiteral("/Acme/PLC/TYPE-1")})
				QVERIFY(QFile::exists(collection + folder + QStringLiteral("/qet_directory")));

			const QDomDocument doc = readXml(element);
			QCOMPARE(doc.documentElement().tagName(), QStringLiteral("definition"));
			QCOMPARE(terminalNames(doc), (QStringList{"1", "2", "3"}));
			QCOMPARE(info(doc, QStringLiteral("manufacturer")), QStringLiteral("Acme"));
			QCOMPARE(info(doc, QStringLiteral("manufacturer_reference")), QStringLiteral("1234567"));
			QCOMPARE(info(doc, QStringLiteral("designation")), QStringLiteral("TYPE-1"));
			QCOMPARE(info(doc, QStringLiteral("description")), QStringLiteral("Input module 2 channels"));
			QCOMPARE(ElementFingerprint::state(doc), ElementFingerprint::Unedited);
		}

		/// The unpacked package, a folder, gives the same element
		void unpackedPackage()
		{
			const QString folder = m_dir.filePath(QStringLiteral("unpacked"));
			for (const QetZip::Entry &e : packageEntries())
				QVERIFY(!writeFile(QStringLiteral("unpacked/") + e.name, e.data).isEmpty());
			const QString collection = m_dir.filePath(QStringLiteral("from_folder"));
			EplanPartImporter importer;
			QVERIFY2(importer.importPackage(folder, QStringLiteral("Inputs"), collection),
				 qPrintable(importer.errorString()));
			QCOMPARE(importer.writtenPaths(),
				 QStringList{collection + QStringLiteral("/Acme/Inputs/TYPE-1/TYPE-1.elmt")});
		}

		/// A ZIP without commercialdata.csv is no Data Portal package
		void notAPackage()
		{
			const QString zip = m_dir.filePath(QStringLiteral("other.zip"));
			QVERIFY(QetZip::write(zip, {{QStringLiteral("readme.txt"), "hello"}}));
			EplanPartImporter importer;
			QVERIFY(!importer.importPackage(zip, QString(), m_dir.filePath(QStringLiteral("none"))));
			QVERIFY(importer.errorString().contains(QStringLiteral("commercialdata.csv")));
			QVERIFY(!QFileInfo::exists(m_dir.filePath(QStringLiteral("none"))));
		}

		/// An element nobody touched is written anew and keeps its uuid;
		/// one edited since its import is kept unless forced
		void editedElementKept()
		{
			const QString zip = m_dir.filePath(QStringLiteral("again.zip"));
			QVERIFY(QetZip::write(zip, packageEntries()));
			const QString collection = m_dir.filePath(QStringLiteral("again"));
			const QString element = collection + QStringLiteral("/Acme/PLC/TYPE-1/TYPE-1.elmt");

			EplanPartImporter importer;
			QVERIFY(importer.importPackage(zip, QString(), collection));
			const QString uuid = readXml(element).documentElement()
						     .firstChildElement(QStringLiteral("uuid")).attribute(QStringLiteral("uuid"));
			QVERIFY(!uuid.isEmpty());

			QVERIFY(importer.importPackage(zip, QString(), collection));
			QCOMPARE(importer.writtenPaths(), QStringList{element});
			QCOMPARE(readXml(element).documentElement().firstChildElement(QStringLiteral("uuid"))
					 .attribute(QStringLiteral("uuid")), uuid);

				// edited by hand: another description
			QDomDocument doc = readXml(element);
			QDomElement description = doc.documentElement().firstChildElement(QStringLiteral("description"));
			QDomElement extra = doc.createElement(QStringLiteral("line"));
			for (const char *a : {"x1", "y1", "x2", "y2"})
				extra.setAttribute(QLatin1String(a), QStringLiteral("0"));
			description.appendChild(extra);
			QCOMPARE(ElementFingerprint::state(doc), ElementFingerprint::Edited);
			QFile file(element);
			QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
			file.write(doc.toByteArray(4));
			file.close();
			const QByteArray edited = doc.toByteArray(4);

			QVERIFY(importer.importPackage(zip, QString(), collection));
			QVERIFY(importer.writtenPaths().isEmpty());
			QCOMPARE(importer.keptPaths(), QStringList{element});
			{
				QFile again(element);
				QVERIFY(again.open(QIODevice::ReadOnly));
				QCOMPARE(again.readAll(), edited);
			}

			importer.setForce(true);
			QVERIFY(importer.importPackage(zip, QString(), collection));
			QCOMPARE(importer.writtenPaths(), QStringList{element});
			QCOMPARE(ElementFingerprint::state(readXml(element)), ElementFingerprint::Unedited);
		}

		/// A single DXF with two black-box frames gives an element per
		/// frame, named after what its terminals do
		void singleDxfBlackBoxes()
		{
			const QString dxf = writeFile(QStringLiteral("device.dxf"), blackBoxDxf());
			QVERIFY(!dxf.isEmpty());
			const QString collection = m_dir.filePath(QStringLiteral("single"));
			EplanPartImporter importer;
			QVERIFY2(importer.importDxf(dxf, QString(), QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("CPU-9"), collection),
				 qPrintable(importer.errorString()));
			const QString folder = collection + QStringLiteral("/Acme/PLC/CPU-9/");
			QStringList written = importer.writtenPaths();
			written.sort();
			QCOMPARE(written, (QStringList{folder + QStringLiteral("CPU-9_Inputs.elmt"),
						       folder + QStringLiteral("CPU-9_Outputs.elmt")}));
			QCOMPARE(terminalNames(readXml(folder + QStringLiteral("CPU-9_Inputs.elmt"))),
				 (QStringList{"1", "2"}));
			QCOMPARE(terminalNames(readXml(folder + QStringLiteral("CPU-9_Outputs.elmt"))),
				 (QStringList{"11", "12"}));
			QCOMPARE(info(readXml(folder + QStringLiteral("CPU-9_Inputs.elmt")),
				      QStringLiteral("manufacturer_reference")), QStringLiteral("CPU-9"));
		}

		/// One function template of an EPLAN part lists all connection
		/// points of its function, one per line (a changeover contact)
		void edzConnectionPoints()
		{
			const QString xml = writeFile(
				QStringLiteral("edz/part.xml"),
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<partsmanagement type=\"EPLAN.PartsManagement\">\n"
				" <part P_ARTICLE_PARTNR=\"ACME.R1\" P_ARTICLE_MANUFACTURER=\"ACME\""
				" P_ARTICLE_ORDERNR=\"R1\" P_ARTICLE_TYPENR=\"RELAY-1\""
				" P_ARTICLE_DESCR1=\"en_US@Relay;\">\n"
				"  <functiontemplate connectionDesignation=\"A1&#10;A2\""
				" connectiondescription=\"+&#10;-\" terminalNr=\"X1\"/>\n"
				"  <functiontemplate connectionDesignation=\"12&#10;11&#10;14\""
				" connectiondescription=\"\" terminalNr=\"X2\"/>\n"
				" </part>\n"
				"</partsmanagement>\n");
			QVERIFY(!xml.isEmpty());
			EdzPart part;
			QVERIFY2(part.parse(xml), qPrintable(part.errorString()));
			QCOMPARE(part.orderNumber(), QStringLiteral("R1"));
			QCOMPARE(part.typeNumber(), QStringLiteral("RELAY-1"));
			QStringList designations;
			for (const EdzPin &p : part.pins()) designations << p.designation;
			designations.sort();
			QCOMPARE(designations, (QStringList{"11", "12", "14", "A1", "A2"}));
			for (const EdzPin &p : part.pins())
				if (p.designation == QLatin1String("A2"))
					QCOMPARE(p.description, QStringLiteral("-"));
		}

		/// A function with one connection point keeps its description
		/// whole, also over several lines
		void edzMultiLineDescription()
		{
			const QString xml = writeFile(
				QStringLiteral("edz_descr/part.xml"),
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<partsmanagement type=\"EPLAN.PartsManagement\">\n"
				" <part P_ARTICLE_PARTNR=\"ACME.T1\" P_ARTICLE_MANUFACTURER=\"ACME\""
				" P_ARTICLE_ORDERNR=\"T1\" P_ARTICLE_TYPENR=\"TERM-1\">\n"
				"  <functiontemplate connectionDesignation=\"PE\""
				" connectiondescription=\"Protective&#10;earth\" terminalNr=\"X1\"/>\n"
				" </part>\n"
				"</partsmanagement>\n");
			QVERIFY(!xml.isEmpty());
			EdzPart part;
			QVERIFY2(part.parse(xml), qPrintable(part.errorString()));
			QCOMPARE(part.pins().size(), 1);
			QCOMPARE(part.pins().first().designation, QStringLiteral("PE"));
			QCOMPARE(part.pins().first().description, QStringLiteral("Protective\nearth"));
		}

		/// Folder names from the imported data or the command line that
		/// are "." or ".." would leave the collection: refused, and
		/// nothing is written, neither inside nor above it
		void dotFoldersRefused()
		{
			const QString jail = m_dir.filePath(QStringLiteral("dots/a/b"));
			QVERIFY(QDir().mkpath(jail));
			const QString collection = jail + QStringLiteral("/collection");

			const QString zip = m_dir.filePath(QStringLiteral("dots.zip"));
			const QByteArray csv =
				"\"Order number\",\"Type number\",\"Manufacturer (full name)\","
				"\"Description 1\",\"Product group\"\r\n"
				"\"1234567\",\"..\",\"..\",\"Input module\",\"..\"\r\n";
			QVERIFY(QetZip::write(zip, {{QStringLiteral("commercialdata.csv"), csv},
						    {QStringLiteral("dxf/1234567/1/1234567_A1.dxf"), deviceDxf()}}));
			EplanPartImporter importer;
			QVERIFY(!importer.importPackage(zip, QString(), collection));
			QVERIFY(!importer.errorString().isEmpty());
			QVERIFY(importer.writtenPaths().isEmpty());

			const QString dxf = writeFile(QStringLiteral("dots.dxf"), deviceDxf());
			for (const QStringList &levels : QList<QStringList>{
				     {QStringLiteral(".."), QStringLiteral("PLC"), QStringLiteral("DEV")},
				     {QStringLiteral("Acme"), QStringLiteral(".."), QStringLiteral("..")},
				     {QStringLiteral("Acme"), QStringLiteral("PLC"), QStringLiteral(".")},
				     {QStringLiteral("Acme"), QStringLiteral(" "), QStringLiteral("DEV")},
				     {QStringLiteral("..."), QStringLiteral("PLC"), QStringLiteral("DEV")}}) {
				QVERIFY2(!importer.importDxf(dxf, QString(), levels.at(0), levels.at(1),
							     levels.at(2), collection),
					 qPrintable(levels.join(QLatin1Char('|'))));
				QVERIFY(importer.writtenPaths().isEmpty());
			}
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), dxf, collection,
						 QStringLiteral("--manufacturer"), QStringLiteral(".."),
						 QStringLiteral("--type"), QStringLiteral("..")}), 1);

			QStringList files;
			for (QDirIterator it(m_dir.filePath(QStringLiteral("dots")), QDir::Files | QDir::Hidden,
					     QDirIterator::Subdirectories);
			     it.hasNext();)
				files << it.next();
			QVERIFY2(files.isEmpty(), qPrintable(files.join(QLatin1Char(' '))));
		}

		/// A drawing of one zero-length line has no size: no element, no
		/// crash
		void zeroLengthLine()
		{
			const QByteArray dxf = code(0, "SECTION") + code(2, "ENTITIES") + line(5, 5, 5, 5)
					       + code(0, "ENDSEC") + code(0, "EOF");
			EplanDxfReader reader;
			QVERIFY2(reader.read(dxf), qPrintable(reader.errorString()));
			EplanSymbolData data;
			data.lines = reader.lines();
			QVERIFY(EplanElementBuilder::build(data, {{QStringLiteral("en"), QStringLiteral("x")}}, {})
					.documentElement().isNull());
			QVERIFY(EplanElementBuilder::build(EplanSymbolData(), {}, {}).documentElement().isNull());

			// as the panel layout of a Data Portal package
			const QString zip = m_dir.filePath(QStringLiteral("zero.zip"));
			QVERIFY(QetZip::write(zip, {{QStringLiteral("commercialdata.csv"), commercialData()},
						    {QStringLiteral("dxf/1234567/6/1234567_A6.dxf"), dxf}}));
			const QString collection = m_dir.filePath(QStringLiteral("zero"));
			EplanPartImporter importer;
			QVERIFY(!importer.importPackage(zip, QString(), collection));
			QVERIFY(importer.writtenPaths().isEmpty());
		}

		/// The sweep of an ARC is at most a full turn and its segments are
		/// bounded, whatever the angles and the radius in the file
		void hugeArc()
		{
			for (const QByteArray &radius : {QByteArrayLiteral("10"), QByteArrayLiteral("1e9")}) {
				const QByteArray dxf = code(0, "SECTION") + code(2, "ENTITIES")
					+ code(0, "ARC") + code(8, "0") + code(10, "0") + code(20, "0")
					+ code(40, radius) + code(50, "0") + code(51, "1e10")
					+ code(0, "ENDSEC") + code(0, "EOF");
				QElapsedTimer timer;
				timer.start();
				EplanDxfReader reader;
				QVERIFY2(reader.read(dxf), qPrintable(reader.errorString()));
				QVERIFY(!reader.lines().isEmpty());
				QVERIFY(reader.lines().size() <= 360);
				QVERIFY(timer.elapsed() < 5000);
			}
		}

		/// Block references nested deep and wide are cut off at a total
		/// budget instead of expanding without end
		void insertFanOut()
		{
			QByteArray dxf = code(0, "SECTION") + code(2, "BLOCKS");
			for (int level = 0; level < 8; ++level) {
				dxf += code(0, "BLOCK") + code(2, "B" + QByteArray::number(level))
					+ code(10, "0") + code(20, "0");
				for (int k = 0; k < 20; ++k)
					dxf += code(0, "INSERT") + code(2, "B" + QByteArray::number(level + 1))
						+ code(10, QByteArray::number(k)) + code(20, "0");
				dxf += code(0, "ENDBLK");
			}
			dxf += code(0, "BLOCK") + code(2, "B8") + code(10, "0") + code(20, "0")
				+ line(0, 0, 1, 1) + code(0, "ENDBLK");
			dxf += code(0, "ENDSEC") + code(0, "SECTION") + code(2, "ENTITIES")
				+ code(0, "INSERT") + code(2, "B0") + code(10, "0") + code(20, "0")
				+ code(0, "ENDSEC") + code(0, "EOF");
			QElapsedTimer timer;
			timer.start();
			EplanDxfReader reader;
			QVERIFY(!reader.read(dxf));
			QVERIFY(!reader.errorString().isEmpty());
			QVERIFY(timer.elapsed() < 30000);
		}

		/// Coordinates that are not finite numbers never reach the element
		void notFiniteCoordinates()
		{
			QByteArray dxf;
			dxf += code(0, "SECTION") + code(2, "BLOCKS");
			dxf += code(0, "BLOCK") + code(2, "CP") + code(10, "0") + code(20, "0") + code(0, "ENDBLK");
			dxf += code(0, "ENDSEC");
			dxf += code(0, "SECTION") + code(2, "ENTITIES");
			dxf += line(0, 0, 16, 0) + line(16, 0, 16, 24) + line(16, 24, 0, 24) + line(0, 24, 0, 0);
			dxf += code(0, "LINE") + code(8, "0") + code(10, "nan") + code(20, "0")
				+ code(11, "4") + code(21, "inf");
			dxf += code(0, "CIRCLE") + code(8, "0") + code(10, "8") + code(20, "-inf") + code(40, "2");
			dxf += code(0, "TEXT") + code(8, "0") + code(10, "nan") + code(20, "2") + code(40, "2.5")
				+ code(1, "LOST");
			dxf += pin(0, 20, "1", "DI0") + pin(0, 12, "2", "DI1");
			dxf += code(0, "INSERT") + code(2, "CP") + code(10, "nan") + code(20, "4")
				+ attrib("Connection_Name", "3") + code(0, "SEQEND");
			dxf += code(0, "ENDSEC") + code(0, "EOF");

			EplanDxfReader reader;
			QVERIFY2(reader.read(dxf), qPrintable(reader.errorString()));
			QCOMPARE(reader.lines().size(), 4);
			QVERIFY(reader.circles().isEmpty());
			QCOMPARE(reader.pins().size(), 2);
			for (const EplanDxfText &t : reader.texts())
				QVERIFY(t.text != QLatin1String("LOST"));

			const QString path = writeFile(QStringLiteral("nan.dxf"), dxf);
			const QString collection = m_dir.filePath(QStringLiteral("nan"));
			EplanPartImporter importer;
			QVERIFY2(importer.importDxf(path, QString(), QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("NAN-1"), collection),
				 qPrintable(importer.errorString()));
			QCOMPARE(importer.writtenPaths().size(), 1);
			QFile element(importer.writtenPaths().first());
			QVERIFY(element.open(QIODevice::ReadOnly));
			const QString xml = QString::fromUtf8(element.readAll());
			static const QRegularExpression not_finite(QStringLiteral("=\"[-+]?(nan|inf)"),
								   QRegularExpression::CaseInsensitiveOption);
			QVERIFY2(!xml.contains(not_finite), qPrintable(xml));

			// the builder drops them as well, whatever reader the data comes from
			EplanSymbolData data;
			data.lines = {QLineF(0, 0, 16, 0), QLineF(qQNaN(), 0, 1, 1)};
			data.circles = {{QPointF(qInf(), 0), 1.0}};
			EplanDxfPin good;
			good.pos = QPointF(0, 0);
			good.name = QStringLiteral("1");
			EplanDxfPin bad = good;
			bad.pos = QPointF(qQNaN(), 0);
			bad.name = QStringLiteral("2");
			data.pins = {good, bad};
			const QDomDocument doc = EplanElementBuilder::build(
				data, {{QStringLiteral("en"), QStringLiteral("x")}}, {});
			QVERIFY(!doc.documentElement().isNull());
			QVERIFY2(!doc.toString().contains(not_finite), qPrintable(doc.toString()));
			QCOMPARE(terminalNames(doc), QStringList{"1"});
		}

		/// The schematic of an EPLAN window macro (.ema, as an .edz
		/// carries it): its black box with identifying letters and its
		/// connection points with their descriptions
		void macroReader()
		{
			const QString ema = writeFile(QStringLiteral("macro/module.ema"), smallMacro());
			QVERIFY(!ema.isEmpty());
			QCOMPARE(EplanMacroReader::variantCount(ema), 1);
			EplanMacroReader reader;
			QVERIFY2(reader.read(ema), qPrintable(reader.errorString()));
			QCOMPARE(reader.deviceLetters(), QStringLiteral("KF"));
			QCOMPARE(reader.description(), QStringLiteral("Input module"));
			const QVector<EplanDxfPin> pins = reader.symbol().pins;
			QCOMPARE(pins.size(), 2);
			QCOMPARE(pins.at(0).name, QStringLiteral("1"));
			QCOMPARE(pins.at(0).function, QStringLiteral("DI0"));
			QCOMPARE(pins.at(0).pos, QPointF(0, 16));
			QVERIFY(reader.symbol().lines.size() >= 4);	// the frame
			QVERIFY(!reader.read(ema, 1));	// no second schematic variant
			QVERIFY(!reader.readLayout(ema));	// no panel layout
		}

		/// The channel table makes an element a PLC module, once
		void plcChannels()
		{
			QDomDocument doc;
			QVERIFY(doc.setContent(QByteArray(
				"<definition type=\"element\" link_type=\"simple\">"
				"<elementInformations/><description/></definition>")));
			const QVector<PlcChannels::Channel> channels {
				{QStringLiteral("entree_digitale"), QStringLiteral("DI0"), {QStringLiteral("1"), QStringLiteral("3")}},
				{QStringLiteral("entree_digitale"), QStringLiteral("DI1"), {QStringLiteral("2"), QStringLiteral("3")}}};
			QVERIFY(PlcChannels::setChannels(doc, channels));
			QCOMPARE(doc.documentElement().attribute(QStringLiteral("link_type")), QStringLiteral("master"));
			const QDomElement ios = doc.documentElement().firstChildElement(QStringLiteral("kindInformations"))
							.firstChildElement(QStringLiteral("plcMasterData"))
							.firstChildElement(QStringLiteral("plcIOs"));
			QCOMPARE(ios.elementsByTagName(QStringLiteral("plcIO")).size(), 2);
			QCOMPARE(ios.firstChildElement().attribute(QStringLiteral("address")), QStringLiteral("DI0"));
				// already exactly that
			QVERIFY(!PlcChannels::setChannels(doc, channels));
		}

		/// The fingerprint covers the content, not the indentation
		void fingerprint()
		{
			QDomDocument doc;
			QVERIFY(doc.setContent(QByteArray(
				"<definition type=\"element\"><elementInformations/>"
				"<description><line x1=\"0\" y1=\"0\" x2=\"10\" y2=\"0\"/></description></definition>")));
			QCOMPARE(ElementFingerprint::state(doc), ElementFingerprint::Missing);
			ElementFingerprint::stamp(doc);
			QCOMPARE(ElementFingerprint::state(doc), ElementFingerprint::Unedited);
			QDomDocument reindented;
			QVERIFY(reindented.setContent(doc.toByteArray(1)));
			QCOMPARE(ElementFingerprint::state(reindented), ElementFingerprint::Unedited);
			doc.documentElement().firstChildElement(QStringLiteral("description"))
				.firstChildElement().setAttribute(QStringLiteral("x2"), QStringLiteral("20"));
			QCOMPARE(ElementFingerprint::state(doc), ElementFingerprint::Edited);
		}

		/// By default a package gives generic symbols with the technical
		/// data only: nothing of the manufacturer's drawing, and drawings
		/// without terminals (panel layout) are skipped. The manufacturer
		/// graphics are a choice of their own.
		void genericByDefault()
		{
			const QString zip = m_dir.filePath(QStringLiteral("graphics.zip"));
			QVERIFY(QetZip::write(zip, {{QStringLiteral("commercialdata.csv"), commercialData()},
						    {QStringLiteral("dxf/1234567/1/1234567_A1.dxf"), deviceDxfWithText()},
						    {QStringLiteral("dxf/1234567/6/1234567_A6.dxf"), drawingOnlyDxf()}}));

			const QString generic = m_dir.filePath(QStringLiteral("generic"));
			EplanPartImporter importer;
			QVERIFY(!importer.manufacturerGraphics());
			QVERIFY2(importer.importPackage(zip, QString(), generic), qPrintable(importer.errorString()));
			const QString element = generic + QStringLiteral("/Acme/PLC/TYPE-1/TYPE-1.elmt");
			QCOMPARE(importer.writtenPaths(), QStringList{element});
			const QDomDocument doc = readXml(element);
			const QString xml = doc.toString();
			QVERIFY2(!xml.contains(QStringLiteral("DRAWN-BY-MAKER")), qPrintable(xml));
			QVERIFY(doc.documentElement().firstChildElement(QStringLiteral("informations"))
					.text().startsWith(QStringLiteral("Generic symbol")));
			// the technical data is all there
			QCOMPARE(terminalNames(doc), (QStringList{"1", "2", "3"}));
			QVERIFY(xml.contains(QStringLiteral("text=\"DI0\"")));
			QCOMPARE(info(doc, QStringLiteral("manufacturer")), QStringLiteral("Acme"));
			QCOMPARE(info(doc, QStringLiteral("manufacturer_reference")), QStringLiteral("1234567"));
			QCOMPARE(info(doc, QStringLiteral("designation")), QStringLiteral("TYPE-1"));

			const QString drawn = m_dir.filePath(QStringLiteral("drawn"));
			importer.setManufacturerGraphics(true);
			QVERIFY2(importer.importPackage(zip, QString(), drawn), qPrintable(importer.errorString()));
			QStringList written = importer.writtenPaths();
			written.sort();
			const QString folder = drawn + QStringLiteral("/Acme/PLC/TYPE-1/");
			QCOMPARE(written, (QStringList{folder + QStringLiteral("TYPE-1.elmt"),
						       folder + QStringLiteral("TYPE-1_Panel_layout.elmt")}));
			QVERIFY(readXml(folder + QStringLiteral("TYPE-1.elmt")).toString()
					.contains(QStringLiteral("DRAWN-BY-MAKER")));
		}

		/// A single DXF without connection points is a drawing only: by
		/// default refused, with the manufacturer graphics an element
		void drawingOnlyNeedsGraphics()
		{
			const QString dxf = writeFile(QStringLiteral("front.dxf"), drawingOnlyDxf());
			const QString collection = m_dir.filePath(QStringLiteral("front"));
			EplanPartImporter importer;
			QVERIFY(!importer.importDxf(dxf, QString(), QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("FRONT-1"), collection));
			QVERIFY(importer.errorString().contains(QStringLiteral("manufacturer graphics")));
			QVERIFY(importer.writtenPaths().isEmpty());

			importer.setManufacturerGraphics(true);
			QVERIFY2(importer.importDxf(dxf, QString(), QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("FRONT-1"), collection),
				 qPrintable(importer.errorString()));
			QCOMPARE(importer.writtenPaths(),
				 QStringList{collection + QStringLiteral("/Acme/PLC/FRONT-1/FRONT-1_Panel_layout.elmt")});
		}

		/// The generic symbol: a frame drawn here, the terminals on its
		/// left side, on both sides when there are many, each kept with
		/// its name, function and PLC data
		void genericSymbol()
		{
			QVERIFY(EplanElementBuilder::genericSymbol({}).pins.isEmpty());
			QVector<EplanDxfPin> pins;
			for (int i = 0; i < 20; ++i) {
				EplanDxfPin p;
				p.pos = QPointF(100 + i * 7, -3 * i);	// wherever the drawing had them
				p.name = QString::number(i + 1);
				p.function = QStringLiteral("DI%1").arg(i);
				pins << p;
			}
			const EplanSymbolData data = EplanElementBuilder::genericSymbol(pins);
			QCOMPARE(data.pins.size(), 20);
			QCOMPARE(data.lines.size(), 4);
			QVERIFY(data.texts.isEmpty());
			QVERIFY(data.fields.isEmpty());
			int left = 0, right = 0;
			for (int i = 0; i < data.pins.size(); ++i) {
				QCOMPARE(data.pins.at(i).name, pins.at(i).name);
				QCOMPARE(data.pins.at(i).function, pins.at(i).function);
				if (data.pins.at(i).pos.x() == 0) ++left;
				else ++right;
			}
			QCOMPARE(left, 10);
			QCOMPARE(right, 10);

			const QDomDocument doc = EplanElementBuilder::build(
				data, {{QStringLiteral("en"), QStringLiteral("x")}}, {});
			QCOMPARE(terminalNames(doc).size(), 20);
			const QDomNodeList terminals = doc.elementsByTagName(QStringLiteral("terminal"));
			QStringList sides;
			for (int i = 0; i < terminals.size(); ++i)
				sides << terminals.at(i).toElement().attribute(QStringLiteral("orientation"));
			QCOMPARE(sides.count(QStringLiteral("w")), 10);
			QCOMPARE(sides.count(QStringLiteral("e")), 10);
		}

		/// The dialog: manufacturer graphics off and no warning until they
		/// are chosen; nothing is accepted beforehand
		void dialogDefaults()
		{
			EplanImportDialog dialog;
			auto *graphics = dialog.findChild<QCheckBox *>(QStringLiteral("manufacturer_graphics"));
			auto *warning = dialog.findChild<QLabel *>(QStringLiteral("graphics_warning"));
			auto *terms = dialog.findChild<QCheckBox *>(QStringLiteral("accept_terms"));
			QVERIFY(graphics && warning && terms);
			QVERIFY(!graphics->isChecked());
			QVERIFY(!terms->isChecked());
			QVERIFY(warning->isHidden());
			graphics->setChecked(true);
			QVERIFY(!warning->isHidden());
			graphics->setChecked(false);
			QVERIFY(warning->isHidden());
		}

		/// qelectrotech --import-eplan
		void commandLine()
		{
			const QString zip = m_dir.filePath(QStringLiteral("cli.zip"));
			QVERIFY(QetZip::write(zip, packageEntries()));
			const QString collection = m_dir.filePath(QStringLiteral("cli"));
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), zip, collection}), 0);
			QVERIFY(QFile::exists(collection + QStringLiteral("/Acme/PLC/TYPE-1/TYPE-1.elmt")));

			const QString dxf = writeFile(QStringLiteral("cli.dxf"), deviceDxf());
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), dxf, collection,
						 QStringLiteral("--manufacturer"), QStringLiteral("Acme"),
						 QStringLiteral("--type"), QStringLiteral("DEV-2")}), 0);
			QVERIFY(QFile::exists(collection + QStringLiteral("/Acme/General/DEV-2/DEV-2_Inputs_+_Supply.elmt")));

				//A drawing alone only with --manufacturer-graphics
			const QString front = writeFile(QStringLiteral("cli_front.dxf"), drawingOnlyDxf());
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), front, collection,
						 QStringLiteral("--manufacturer"), QStringLiteral("Acme"),
						 QStringLiteral("--type"), QStringLiteral("FRONT-2")}), 1);
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), front, collection,
						 QStringLiteral("--manufacturer"), QStringLiteral("Acme"),
						 QStringLiteral("--type"), QStringLiteral("FRONT-2"),
						 QStringLiteral("--manufacturer-graphics")}), 0);
			QVERIFY(QFile::exists(collection + QStringLiteral("/Acme/General/FRONT-2/FRONT-2_Panel_layout.elmt")));

				//A single DXF needs manufacturer and type, a collection folder
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), dxf, collection}), 2);
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), zip}), 2);
				//Not a package
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"),
						 m_dir.filePath(QStringLiteral("no_such.zip")), collection}), 1);
		}

		/// The part data of a WSCAD Universe package (.wspak): "ws" in
		/// front of a ZIP whose offsets count that prefix in, entry names
		/// with backslashes
		void wspakPartData()
		{
			const QByteArray json =
				"{\"manufacturerName\": \"Acme\", \"number\": \"9876\", \"typeName\": \"REL-5\","
				" \"translateName\": {\"En\": \"Relay\"}, \"descriptionOne\": \"Relay, 1 changeover\"}";
			mz_zip_archive zip;
			mz_zip_zero_struct(&zip);
			QVERIFY(mz_zip_writer_init_heap(&zip, 2, 0));
			QVERIFY(mz_zip_writer_add_mem(&zip, "Data\\part.json", json.constData(), size_t(json.size()),
						      MZ_DEFAULT_COMPRESSION));
			void *data = nullptr;
			size_t size = 0;
			QVERIFY(mz_zip_writer_finalize_heap_archive(&zip, &data, &size));
			QByteArray bytes(static_cast<const char *>(data), qsizetype(size));
			mz_zip_writer_end(&zip);
			bytes.replace(0, 2, "ws");
			const QString wspak = writeFile(QStringLiteral("part.wspak"), bytes);
			QVERIFY(!wspak.isEmpty());
			const QMap<QString, QString> part = EplanPartImporter::wspakPartInfo(wspak);
			QCOMPARE(part.value(QStringLiteral("manufacturer")), QStringLiteral("Acme"));
			QCOMPARE(part.value(QStringLiteral("order")), QStringLiteral("9876"));
			QCOMPARE(part.value(QStringLiteral("type")), QStringLiteral("REL-5"));
			QCOMPARE(part.value(QStringLiteral("description")), QStringLiteral("Relay"));
			QVERIFY(EplanPartImporter::wspakPartInfo(m_dir.filePath(QStringLiteral("none.wspak"))).isEmpty());

				// a part.json larger than any real one (5 MB of spaces, packed
				// to a few KB) is refused by its declared size, not unpacked
			QByteArray big = json;
			big.append(QByteArray(5 * 1024 * 1024, ' '));
			mz_zip_zero_struct(&zip);
			QVERIFY(mz_zip_writer_init_heap(&zip, 2, 0));
			QVERIFY(mz_zip_writer_add_mem(&zip, "Data\\part.json", big.constData(), size_t(big.size()),
						      MZ_DEFAULT_COMPRESSION));
			data = nullptr;
			size = 0;
			QVERIFY(mz_zip_writer_finalize_heap_archive(&zip, &data, &size));
			QByteArray packed(static_cast<const char *>(data), qsizetype(size));
			mz_zip_writer_end(&zip);
			packed.replace(0, 2, "ws");
			QVERIFY(packed.size() < 1024 * 1024);
			const QString bomb = writeFile(QStringLiteral("big.wspak"), packed);
			QVERIFY(!bomb.isEmpty());
			QVERIFY(EplanPartImporter::wspakPartInfo(bomb).isEmpty());
		}

		/// A DWG of another AutoCAD version, or one cut short, is refused
		/// with a reason, and so is anything else
		void dwgRefused()
		{
			DwgReader reader;
			QByteArray r2000("AC1015");
			r2000.append(QByteArray(200, '\0'));
			QVERIFY(!reader.read(r2000));
			QVERIFY(reader.errorString().contains(QStringLiteral("not supported")));
			QByteArray cut("AC1018");
			cut.append(QByteArray(40, '\0'));
			QVERIFY(!reader.read(cut));
			QVERIFY(!reader.errorString().isEmpty());
				// noise must not crash the reader
			QByteArray noise("AC1032");
			for (int i = 0; i < 4096; ++i) noise.append(char((i * 7919 + 13) % 251));
			QVERIFY(!reader.read(noise));
			QVERIFY(!reader.read(QByteArray()));

			const QString dwg = writeFile(QStringLiteral("broken.dwg"), cut);
			const QString collection = m_dir.filePath(QStringLiteral("dwg"));
			EplanPartImporter importer;
			QVERIFY(!importer.importDwg(dwg, QString(), QStringLiteral("Acme"), QStringLiteral("General"),
						    QStringLiteral("REL-5"), collection));
			QVERIFY(!importer.errorString().isEmpty());
			QVERIFY(!QFileInfo::exists(collection));
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), dwg, collection,
						 QStringLiteral("--manufacturer"), QStringLiteral("Acme"),
						 QStringLiteral("--type"), QStringLiteral("REL-5")}), 1);
		}

		/// An .aasx made here: the OPC relationships naming @p spec as the
		/// AAS file, and @p files beside it under aasx/files/
		bool writeAasx(const QString &path, const QString &spec, const QByteArray &content,
			       const QList<std::pair<QString, QByteArray>> &files)
		{
			const QByteArray rels =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
				"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
				"<Relationship Type=\"http://www.admin-shell.io/aasx/relationships/aasx-origin\""
				" Target=\"/aasx/aasx-origin\" Id=\"r1\"/></Relationships>";
			const QByteArray origin_rels =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
				"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
				"<Relationship Type=\"http://www.admin-shell.io/aasx/relationships/aas-spec\""
				" Target=\"/" + spec.toUtf8() + "\" Id=\"r2\"/></Relationships>";
			QList<QetZip::Entry> entries {
				{QStringLiteral("_rels/.rels"), rels},
				{QStringLiteral("aasx/aasx-origin"), "Intentionally empty."},
				{QStringLiteral("aasx/_rels/aasx-origin.rels"), origin_rels},
				{spec, content}};
			for (const auto &f : files) entries.append({QStringLiteral("aasx/files/") + f.first, f.second});
			return QetZip::write(path, entries);
		}

		static QJsonObject readJson(const QString &path)
		{
			QFile f(path);
			if (!f.open(QIODevice::ReadOnly)) return {};
			return QJsonDocument::fromJson(f.readAll()).object();
		}

		/// An Asset Administration Shell package: the Digital Nameplate
		/// names the part and is all that is taken by default; the element
		/// from its DXF, its STEP model and its documents only on request
		void aasxPackage()
		{
			const QByteArray content =
				"{\"submodels\": [{\"idShort\": \"Nameplate\", \"id\": \"urn:example:nameplate\","
				" \"submodelElements\": ["
				"{\"modelType\": \"MultiLanguageProperty\", \"idShort\": \"ManufacturerName\","
				" \"value\": [{\"language\": \"en\", \"text\": \"Acme GmbH\"}]},"
				"{\"modelType\": \"Property\", \"idShort\": \"OrderCodeOfManufacturer\", \"value\": \"AX-100\"},"
				"{\"modelType\": \"Property\", \"idShort\": \"ManufacturerProductType\", \"value\": \"AX 100\"},"
				"{\"modelType\": \"MultiLanguageProperty\", \"idShort\": \"ManufacturerProductDesignation\","
				" \"value\": [{\"language\": \"en\", \"text\": \"Input module\"}]}]}]}";
			const QString aasx = m_dir.filePath(QStringLiteral("part.aasx"));
			QVERIFY(writeAasx(aasx, QStringLiteral("aasx/json/content.json"), content, {
				{QStringLiteral("AX-100.dxf"), deviceDxf()},
				{QStringLiteral("AX-100.stp"), "ISO-10303-21;\nEND-ISO-10303-21;\n"},
				{QStringLiteral("manual.pdf"), "%PDF-1.4\n"}}));

			AasxPackage package;
			QVERIFY2(package.open(aasx), qPrintable(package.errorString()));
			QCOMPARE(package.manufacturer(), QStringLiteral("Acme GmbH"));
			QCOMPARE(package.orderNumber(), QStringLiteral("AX-100"));
			QCOMPARE(package.typeNumber(), QStringLiteral("AX 100"));
			QCOMPARE(EplanPartImporter::shortManufacturer(package.manufacturer()), QStringLiteral("Acme"));

			QVERIFY(package.licenseInfo().isEmpty());

				//By default only the part data: no element, no document, no 3D model
			const QString nameplate = m_dir.filePath(QStringLiteral("aasx_nameplate"));
			EplanPartImporter importer;
			QVERIFY2(importer.importAasx(aasx, QStringLiteral("PLC"), nameplate + QStringLiteral("/collection")),
				 qPrintable(importer.errorString()));
			const QString summary_path = nameplate + QStringLiteral("/manufacturer_data/Acme/AX-100/aasx.json");
			QCOMPARE(importer.writtenPaths(), QStringList{summary_path});
			QVERIFY(!QFileInfo::exists(nameplate + QStringLiteral("/collection")));
			QVERIFY(!QFileInfo::exists(nameplate + QStringLiteral("/3D")));
			const QJsonObject summary = readJson(summary_path);
			QCOMPARE(summary.value(QStringLiteral("manufacturer")).toString(), QStringLiteral("Acme GmbH"));
			QCOMPARE(summary.value(QStringLiteral("order")).toString(), QStringLiteral("AX-100"));
			QCOMPARE(summary.value(QStringLiteral("type")).toString(), QStringLiteral("AX 100"));
			QCOMPARE(summary.value(QStringLiteral("designation")).toString(), QStringLiteral("Input module"));
			QVERIFY(summary.value(QStringLiteral("license")).toArray().isEmpty());
			QCOMPARE(summary.value(QStringLiteral("element_built")).toBool(), false);
			QCOMPARE(summary.value(QStringLiteral("files_copied")).toBool(), false);
			const QString said = importer.messages().join(QLatin1Char('\n'));
			QVERIFY2(said.contains(QStringLiteral("states no license")), qPrintable(said));
			QVERIFY2(said.contains(QStringLiteral("No element built: 1")), qPrintable(said));
			QVERIFY2(said.contains(QStringLiteral("Not copied: 1 document(s), 1 3D model(s)")), qPrintable(said));

				//On request: the element from its DXF, the documents and the STEP model
			const QString base = m_dir.filePath(QStringLiteral("aasx"));
			const QString collection = base + QStringLiteral("/collection");
			AasxImportOptions all;
			all.build_element = true;
			all.copy_files = true;
			QVERIFY2(importer.importAasx(aasx, QStringLiteral("PLC"), collection, all),
				 qPrintable(importer.errorString()));
			const QString element = collection + QStringLiteral("/Acme/PLC/AX 100/AX_100_Inputs_+_Supply.elmt");
			QVERIFY2(importer.writtenPaths().contains(element), qPrintable(importer.writtenPaths().join('\n')));
			QCOMPARE(info(readXml(element), QStringLiteral("manufacturer")), QStringLiteral("Acme"));
			QVERIFY(QFile::exists(base + QStringLiteral("/3D/Acme/AX-100.stp")));
			QVERIFY(QFile::exists(base + QStringLiteral("/manufacturer_data/Acme/AX-100/manual.pdf")));
			QVERIFY(QFile::exists(base + QStringLiteral("/manufacturer_data/Acme/AX-100/aasx.json")));

				//The command line does the same, the files only with --aasx-files;
				//no Digital Nameplate, no import
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), aasx,
						 m_dir.filePath(QStringLiteral("aasx_cli/collection"))}), 0);
			QVERIFY(QFile::exists(m_dir.filePath(QStringLiteral("aasx_cli/manufacturer_data/Acme/AX-100/aasx.json"))));
			QVERIFY(!QFileInfo::exists(m_dir.filePath(QStringLiteral("aasx_cli/3D"))));
			QVERIFY(!QFileInfo::exists(m_dir.filePath(QStringLiteral("aasx_cli/collection"))));
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), aasx,
						 m_dir.filePath(QStringLiteral("aasx_cli_files/collection")),
						 QStringLiteral("--aasx-files")}), 0);
			QVERIFY(QFile::exists(m_dir.filePath(QStringLiteral("aasx_cli_files/3D/Acme/AX-100.stp"))));
			QVERIFY(QFile::exists(m_dir.filePath(QStringLiteral("aasx_cli_files/manufacturer_data/Acme/AX-100/manual.pdf"))));
			QVERIFY(!QFileInfo::exists(m_dir.filePath(QStringLiteral("aasx_cli_files/collection"))));
			const QString bare = m_dir.filePath(QStringLiteral("bare.aasx"));
			QVERIFY(QetZip::write(bare, {{QStringLiteral("aasx/json/content.json"),
				"{\"submodels\": [{\"idShort\": \"TechnicalData\", \"submodelElements\": []}]}"}}));
			QVERIFY(!importer.importAasx(bare, QStringLiteral("PLC"), collection));
			QVERIFY(!importer.errorString().isEmpty());

				//A nameplate whose manufacturer or order number is ".." writes
				//nothing outside the data folders: it is refused before anything
			for (const auto &names : {std::pair<const char *, const char *>{"..", "AX-100"},
						  std::pair<const char *, const char *>{"Acme", ".."}}) {
				const QByteArray crafted = QByteArray(
					"{\"submodels\": [{\"idShort\": \"Nameplate\", \"submodelElements\": ["
					"{\"modelType\": \"Property\", \"idShort\": \"ManufacturerName\", \"value\": \"")
					+ names.first + "\"},"
					"{\"modelType\": \"Property\", \"idShort\": \"OrderCodeOfManufacturer\", \"value\": \""
					+ names.second + "\"}]}]}";
				const QString root = m_dir.filePath(QStringLiteral("aasx_dots/%1_%2")
								    .arg(qstrlen(names.first)).arg(qstrlen(names.second)));
				QVERIFY(QDir().mkpath(root + QStringLiteral("/inner")));
				const QString evil = root + QStringLiteral("/evil.aasx");
				QVERIFY(QetZip::write(evil, {
					{QStringLiteral("aasx/json/content.json"), crafted},
					{QStringLiteral("aasx/files/AX-100.stp"), "ISO-10303-21;\nEND-ISO-10303-21;\n"},
					{QStringLiteral("aasx/files/manual.pdf"), "%PDF-1.4\n"}}));
				const QString inner = root + QStringLiteral("/inner/collection");
				QVERIFY(!importer.importAasx(evil, QStringLiteral("PLC"), inner, all));
				QVERIFY(!importer.errorString().isEmpty());
				QStringList files;
				QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
				while (it.hasNext()) files << it.next();
				QCOMPARE(files, QStringList{evil});
			}
		}

		/// A manufacturer's macro package: macros sorted by product family
		/// and the article data in EPLAN parts management XML. Of an
		/// article, the generic element from its part data and one element
		/// per macro variant; its PLC channels from the function definitions
		void macroPackage()
		{
			const QByteArray parts =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<partsmanagement type=\"EPLAN.PartsManagement\">\n"
				" <part P_ARTICLE_PARTNR=\"ACME.AX200\" P_ARTICLE_MANUFACTURER=\"ACME\""
				" P_ARTICLE_ORDERNR=\"AX200\" P_ARTICLE_TYPENR=\"AX200\""
				" P_ARTICLE_DESCR1=\"en_US@Input module, 2 channels;\""
				" P_ARTICLE_GROUPSYMBOLMACRO=\"$(MD_MACROS)\\Acme\\IO\\Input Modules ACME AXxxxx\\AX200.ema\">\n"
				"  <functiontemplate connectionDesignation=\"1\" connectiondescription=\"DI0\""
				" functiondefcategory=\"300\" functiondefgroup=\"1\" functiondefid=\"2\" idx1=\"Channel 1\"/>\n"
				"  <functiontemplate connectionDesignation=\"2\" connectiondescription=\"DI1\""
				" functiondefcategory=\"300\" functiondefgroup=\"1\" functiondefid=\"2\" idx1=\"Channel 2\"/>\n"
				" </part>\n"
				"</partsmanagement>\n";
			const QString zip = m_dir.filePath(QStringLiteral("macros.zip"));
			QVERIFY(QetZip::write(zip, {
				{QStringLiteral("Acme/Article_DB.xml"), parts},
				{QStringLiteral("Acme/IO/Input Modules ACME AXxxxx/AX200.ema"), smallMacro()},
				{QStringLiteral("Acme/IO/Input Modules ACME AXxxxx/AX300.ema"), smallMacro()}}));

			MacroPackage package;
			QVERIFY2(package.open(zip), qPrintable(package.errorString()));
			QCOMPARE(package.macroCount(), 2);
				// AX300: a macro no article names, offered by its file name
			QCOMPARE(package.articles().size(), 2);
			const MacroPackageArticle *article = package.article(QStringLiteral("ax 200"));
			QVERIFY(article);
			QCOMPARE(article->order_number, QStringLiteral("AX200"));
			QCOMPARE(article->description, QStringLiteral("Input module, 2 channels"));
			QCOMPARE(article->category, QStringLiteral("Input Modules AXxxxx"));
			QCOMPARE(package.find(QStringLiteral("input 2 channels")).size(), 1);
			QVERIFY(!package.macro(*article).isEmpty());

			EplanMacroReader reader;
			QVERIFY(reader.load(package.macro(*article)));
			QCOMPARE(reader.variants().size(), 1);
			QCOMPARE(reader.variants().first().pins, 2);
			QVERIFY(reader.readVariant(1, 0));
			QCOMPARE(reader.symbol().pins.size(), 2);

			const QString collection = m_dir.filePath(QStringLiteral("package"));
			const QString folder = EplanPartImporter::macroPackageFolder(package, *article, QString(), collection);
			EplanPartImporter importer;
			QVERIFY2(importer.importMacroPackage(package, {QStringLiteral("AX200")}, QString(), collection),
				 qPrintable(importer.errorString()));
			QCOMPARE(importer.importedCount(), 1);
			QStringList written = importer.writtenPaths();
			written.sort();
			QCOMPARE(written, (QStringList{folder + QStringLiteral("/AX200.elmt"),
						       folder + QStringLiteral("/AX200_Schematic.elmt")}));
				// the part data names the PLC channels
			const QDomDocument generic = readXml(folder + QStringLiteral("/AX200.elmt"));
			QCOMPARE(generic.elementsByTagName(QStringLiteral("plcIO")).size(), 2);

				// what is there stays, a type that is not in the package fails
			QVERIFY(importer.importMacroPackage(package, {QStringLiteral("AX200"), QStringLiteral("NOPE")},
							    QString(), collection));
			QCOMPARE(importer.importedCount(), 0);
			QCOMPARE(importer.skippedCount(), 1);
			QCOMPARE(importer.failed().size(), 1);

				//The command line: every article of the package
			const QString cli = m_dir.filePath(QStringLiteral("package_cli"));
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), cli,
						 QStringLiteral("--macro-package"), zip, QStringLiteral("--all")}), 0);
			QVERIFY(QFile::exists(EplanPartImporter::macroPackageFolder(package, *article, QString(), cli)
					      + QStringLiteral("/AX200_Schematic.elmt")));
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), cli,
						 QStringLiteral("--macro-package"), zip}), 2);
		}

		/// A package whose manufacturer and type are ".." neither writes
		/// outside the collection nor removes a folder that was there
		void macroPackageDots()
		{
			const QByteArray parts =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<partsmanagement type=\"EPLAN.PartsManagement\">\n"
				" <part P_ARTICLE_PARTNR=\"X.Y\" P_ARTICLE_MANUFACTURER=\"..\""
				" P_ARTICLE_ORDERNR=\"..\" P_ARTICLE_TYPENR=\"..\""
				" P_ARTICLE_GROUPSYMBOLMACRO=\"$(MD_MACROS)\\Acme\\..\\x.ema\"/>\n"
				"</partsmanagement>\n";
			const QString root = m_dir.filePath(QStringLiteral("package_dots"));
			const QString collection = root + QStringLiteral("/inner/collection");
			QVERIFY(QDir().mkpath(collection));
			const QString keep = root + QStringLiteral("/inner/keep.txt");
			QVERIFY(!writeFile(QStringLiteral("package_dots/inner/keep.txt"), "kept").isEmpty());
			const QString zip = root + QStringLiteral("/dots.zip");
				// the ZIP itself is well-formed: the ".." come from the part data
			QVERIFY(QetZip::write(zip, {{QStringLiteral("Acme/Article_DB.xml"), parts},
						    {QStringLiteral("Acme/IO/x.ema"), smallMacro()}}));
			MacroPackage package;
			if (!package.open(zip) || package.articles().isEmpty())
				return;		// refused already when it is read: nothing to import
			EplanPartImporter importer;
			int dots = 0;
			for (const MacroPackageArticle &a : package.articles()) {
				if (a.type() != QLatin1String("..")) continue;	// the macro "x" on its own is harmless
				++dots;
				QVERIFY(EplanPartImporter::macroPackageFolder(package, a, QString(), collection).isEmpty());
				importer.importMacroPackage(package, {a.type()}, QString(), collection);
				QCOMPARE(importer.importedCount(), 0);
			}
			QCOMPARE(dots, 1);
			QVERIFY(QFile::exists(keep));
			QVERIFY(QFileInfo(collection).isDir());
			QStringList files;
			QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
			while (it.hasNext()) files << it.next();
			files.sort();
			QCOMPARE(files, (QStringList{zip, keep}));
		}

		/// The elements panel has the tab of the macro package
		void macroPackageTab()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			QVERIFY(editor);
			QVERIFY(editor->findChild<MacroPackageTree *>());
			QVERIFY(editor->findChild<QAction *>(QStringLiteral("import_macro_package")));
		}

		/// The XML form of an AAS, metamodel 3.0 and 2.0, written here by
		/// hand: the same nameplate, and the license information of the
		/// package (LicenseModel of IDTA 02005) in the JSON summary
		void aasxXml()
		{
			const QByteArray v3 =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
				"<environment xmlns=\"https://admin-shell.io/aas/3/0\"><submodels>"
				"<submodel><idShort>Nameplate</idShort><id>urn:example:nameplate</id>"
				"<semanticId><type>ExternalReference</type><keys><key><type>GlobalReference</type>"
				"<value>https://admin-shell.io/idta/nameplate/3/0/Nameplate</value></key></keys></semanticId>"
				"<submodelElements>"
				"<multiLanguageProperty><idShort>ManufacturerName</idShort><value>"
				"<langStringTextType><language>de</language><text>Acme GmbH</text></langStringTextType>"
				"</value></multiLanguageProperty>"
				"<property><idShort>OrderCodeOfManufacturer</idShort><valueType>xs:string</valueType>"
				"<value>AX-100</value></property>"
				"<property><idShort>ManufacturerProductType</idShort><valueType>xs:string</valueType>"
				"<value>AX 100</value></property>"
				"<multiLanguageProperty><idShort>ManufacturerProductDesignation</idShort><value>"
				"<langStringTextType><language>en</language><text>Input module</text></langStringTextType>"
				"</value></multiLanguageProperty>"
				"</submodelElements></submodel>"
				"<submodel><idShort>SimulationModels</idShort><id>urn:example:simulation</id>"
				"<submodelElements><submodelElementCollection><idShort>SimulationModel</idShort><value>"
				"<property><idShort>LicenseModel</idShort>"
				"<semanticId><type>ExternalReference</type><keys><key><type>GlobalReference</type>"
				"<value>https://admin-shell.io/idta/SimulationModels/LicenseModel/1/0</value></key></keys></semanticId>"
				"<valueType>xs:string</valueType><value>free</value></property>"
				"</value></submodelElementCollection></submodelElements></submodel>"
				"</submodels></environment>";
			const QByteArray v2 =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
				"<aas:aasenv xmlns:aas=\"http://www.admin-shell.io/aas/2/0\"><aas:submodels>"
				"<aas:submodel><aas:idShort>Nameplate</aas:idShort>"
				"<aas:identification idType=\"IRI\">urn:example:nameplate</aas:identification>"
				"<aas:kind>Instance</aas:kind><aas:submodelElements>"
				"<aas:submodelElement><aas:multiLanguageProperty><aas:idShort>ManufacturerName</aas:idShort>"
				"<aas:value><aas:langString lang=\"EN\">Acme GmbH</aas:langString></aas:value>"
				"</aas:multiLanguageProperty></aas:submodelElement>"
				"<aas:submodelElement><aas:property><aas:idShort>OrderCodeOfManufacturer</aas:idShort>"
				"<aas:valueType>string</aas:valueType><aas:value>AX-100</aas:value></aas:property></aas:submodelElement>"
				"<aas:submodelElement><aas:property><aas:idShort>ManufacturerProductType</aas:idShort>"
				"<aas:valueType>string</aas:valueType><aas:value>AX 100</aas:value></aas:property></aas:submodelElement>"
				"<aas:submodelElement><aas:multiLanguageProperty><aas:idShort>ManufacturerProductDesignation</aas:idShort>"
				"<aas:value><aas:langString lang=\"EN\">Input module</aas:langString></aas:value>"
				"</aas:multiLanguageProperty></aas:submodelElement>"
				"</aas:submodelElements></aas:submodel>"
				"<aas:submodel><aas:idShort>SimulationModels</aas:idShort>"
				"<aas:identification idType=\"IRI\">urn:example:simulation</aas:identification>"
				"<aas:submodelElements><aas:submodelElement><aas:submodelElementCollection>"
				"<aas:idShort>SimulationModel</aas:idShort><aas:value>"
				"<aas:submodelElement><aas:property><aas:idShort>License</aas:idShort>"
				"<aas:semanticId><aas:keys><aas:key type=\"GlobalReference\" local=\"false\" idType=\"IRI\">"
				"https://admin-shell.io/idta/SimulationModels/LicenseModel/1/0</aas:key></aas:keys></aas:semanticId>"
				"<aas:valueType>string</aas:valueType><aas:value>subscription</aas:value></aas:property>"
				"</aas:submodelElement></aas:value></aas:submodelElementCollection></aas:submodelElement>"
				"</aas:submodelElements></aas:submodel>"
				"</aas:submodels></aas:aasenv>";
			const QList<std::pair<QString, QByteArray>> files {
				{QStringLiteral("AX-100.stp"), "ISO-10303-21;\nEND-ISO-10303-21;\n"},
				{QStringLiteral("manual.pdf"), "%PDF-1.4\n"}};
			for (const auto &form : {std::pair<const char *, QByteArray>{"v3", v3},
						 std::pair<const char *, QByteArray>{"v2", v2}}) {
				const QString name = QString::fromLatin1(form.first);
				const QString aasx = m_dir.filePath(QStringLiteral("xml_%1.aasx").arg(name));
				QVERIFY(writeAasx(aasx, QStringLiteral("aasx/xml/content.xml"), form.second, files));
				AasxPackage package;
				QVERIFY2(package.open(aasx), qPrintable(package.errorString()));
				QCOMPARE(package.specPath(), QStringLiteral("aasx/xml/content.xml"));
				QCOMPARE(package.manufacturer(), QStringLiteral("Acme GmbH"));
				QCOMPARE(package.orderNumber(), QStringLiteral("AX-100"));
				QCOMPARE(package.typeNumber(), QStringLiteral("AX 100"));
				QCOMPARE(package.designation(), QStringLiteral("Input module"));
				const QVector<AasxElement> license = package.licenseInfo();
				QCOMPARE(license.size(), 1);
				const QString path = name == QLatin1String("v3")
					? QStringLiteral("SimulationModels/SimulationModel/LicenseModel")
					: QStringLiteral("SimulationModels/SimulationModel/License");
				QCOMPARE(license.first().path, path);
				const QString value = name == QLatin1String("v3") ? QStringLiteral("free")
										    : QStringLiteral("subscription");
				QCOMPARE(license.first().value, value);

					//the license goes into the summary and the messages; nothing copied
				const QString base = m_dir.filePath(QStringLiteral("xml_%1").arg(name));
				EplanPartImporter importer;
				QVERIFY2(importer.importAasx(aasx, QStringLiteral("PLC"), base + QStringLiteral("/collection")),
					 qPrintable(importer.errorString()));
				const QString summary_path = base + QStringLiteral("/manufacturer_data/Acme/AX-100/aasx.json");
				QCOMPARE(importer.writtenPaths(), QStringList{summary_path});
				const QJsonObject summary = readJson(summary_path);
				QCOMPARE(summary.value(QStringLiteral("designation")).toString(), QStringLiteral("Input module"));
				const QJsonArray terms = summary.value(QStringLiteral("license")).toArray();
				QCOMPARE(terms.size(), 1);
				QCOMPARE(terms.first().toObject().value(QStringLiteral("path")).toString(), path);
				QCOMPARE(terms.first().toObject().value(QStringLiteral("value")).toString(), value);
				QCOMPARE(terms.first().toObject().value(QStringLiteral("semanticId")).toString(),
					 QStringLiteral("https://admin-shell.io/idta/SimulationModels/LicenseModel/1/0"));
				const QString said = importer.messages().join(QLatin1Char('\n'));
				QVERIFY2(said.contains(QStringLiteral("License information: %1 = %2").arg(path, value)),
					 qPrintable(said));
				QVERIFY(!said.contains(QStringLiteral("states no license")));
				QVERIFY(!QFileInfo::exists(base + QStringLiteral("/3D")));
				QVERIFY(!QFileInfo::exists(base + QStringLiteral("/manufacturer_data/Acme/AX-100/manual.pdf")));
			}
		}

		/// The import dialog with an .aasx: element and files off, the
		/// license information shown before the import, its own consent
		void aasxDialog()
		{
			const QString aasx = m_dir.filePath(QStringLiteral("xml_v3.aasx"));
			QVERIFY(QFile::exists(aasx));
			EplanImportDialog dialog;
			auto *element = dialog.findChild<QCheckBox *>(QStringLiteral("aasx_build_element"));
			auto *files = dialog.findChild<QCheckBox *>(QStringLiteral("aasx_copy_files"));
			auto *license = dialog.findChild<QLabel *>(QStringLiteral("aasx_license"));
			auto *terms = dialog.findChild<QCheckBox *>(QStringLiteral("accept_terms"));
			auto *terms_text = dialog.findChild<QLabel *>(QStringLiteral("import_terms_text"));
			QVERIFY(element && files && license && terms && terms_text);
			const QString eplan_terms = terms_text->text();
			terms->setChecked(true);
			QVERIFY(dialog.setSource(aasx));
			QVERIFY(!element->isChecked());
			QVERIFY(!files->isChecked());
			QVERIFY(!element->isEnabled());	// no EDZ, DXF or DWG in it
			QVERIFY(files->isEnabled());
			QVERIFY2(license->text().contains(QStringLiteral("free")), qPrintable(license->text()));
			QVERIFY(terms_text->text() != eplan_terms);
			QVERIFY(terms_text->text().contains(QStringLiteral("redistributed")));
			QVERIFY(!terms->isChecked());	// other terms are accepted anew
		}

		/// The editor has the menu entry
		void menuEntry()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			QVERIFY(editor);
			QAction *action = editor->findChild<QAction *>(QStringLiteral("import_part"));
			QVERIFY(action);
			QVERIFY(action->isEnabled());
			QMenu *menu = editor->findChild<QMenu *>(QStringLiteral("import_menu"));	// File > Import
			QVERIFY(menu);
			QVERIFY(menu->actions().contains(action));
		}
};

QET_APP_TEST_MAIN(TstEplanPartImport)
#include "tst_eplanpartimport.moc"
