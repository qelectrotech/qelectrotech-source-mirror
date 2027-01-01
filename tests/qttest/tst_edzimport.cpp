// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include "editor/graphicspart/elementimage.h"
#include "import/edz/edzimportdialog.h"
#include "import/edz/edzpackage.h"
#include "import/edz/edzpart.h"
#include "import/edz/edzsevenzip.h"
#include "container/miniz/miniz.h"
#include "import/eplandxf/eplanelementbuilder.h"
#include "import/eplandxf/eplanimportdialog.h"
#include "import/eplandxf/eplanmacroreader.h"
#include "import/eplandxf/eplanpartimporter.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QImage>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

/**
	The import of EPLAN parts (.edz) in depth: the table of contents of a
	package with several parts, the part data and connection points, the
	representation types of a macro, its pictures and the shrinking of
	product pictures. All data is made up here.
*/
class TstEdzImport : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	/// a PNG of @p w x @p h pixels
	static QByteArray png(int w, int h)
	{
		QImage image(w, h, QImage::Format_RGB32);
		image.fill(Qt::blue);
		QByteArray out;
		QBuffer buffer(&out);
		buffer.open(QIODevice::WriteOnly);
		image.save(&buffer, "PNG");
		return out;
	}

	/// a macro of a device split over two symbols (terminals 1, 2 and
	/// 3, 4), an overview and a logo carried by the macro
	static QByteArray splitMacro()
	{
		const QByteArray logo = png(8, 4).toHex();
		const QByteArray picture =
			"  <O91 A1651=\"0/0\" A1652=\"8/4\" A1671=\"$(IMG)\\logo.png\"/>\n";
		return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		       "<EplanPxfRoot Type=\"WindowMacro\" Description=\"en_US@Module;\">\n"
		       " <MacroVariant MacroFuncType=\"1\" VariantId=\"0\">\n"
		       "  <O26><ExternalFile Path=\"$(IMG)\\logo.png\" Coding=\"Hex\">"
		       + logo + "</ExternalFile></O26>\n"
		       "  <O17><S40x1201 A762=\"0/0\"/><S89x5 A1651=\"0/0\" A1652=\"16/24\"/>"
		       "<P150 P20013=\"KF\"/></O17>\n"
		       "  <O17 A185=\"1\" A186=\"en_US@DI0;\"><S40x1201 A762=\"0/16\"/></O17>\n"
		       "  <O17 A185=\"2\" A186=\"en_US@DI1;\"><S40x1201 A762=\"0/8\"/></O17>\n"
		       + picture +
		       " </MacroVariant>\n"
		       " <MacroVariant MacroFuncType=\"1\" VariantId=\"1\">\n"
		       "  <O17><S40x1201 A762=\"0/0\"/><S89x5 A1651=\"0/0\" A1652=\"16/24\"/>"
		       "<P150 P20013=\"KF\"/></O17>\n"
		       "  <O17 A185=\"3\" A186=\"en_US@DI2;\"><S40x1201 A762=\"0/16\"/></O17>\n"
		       "  <O17 A185=\"4\" A186=\"en_US@DI3;\"><S40x1201 A762=\"0/8\"/></O17>\n"
		       " </MacroVariant>\n"
		       " <MacroVariant MacroFuncType=\"4\" VariantId=\"0\">\n"
		       "  <O17><S40x1201 A762=\"0/0\"/><S89x5 A1651=\"0/0\" A1652=\"20/40\"/>"
		       "<P150 P20013=\"KF\"/></O17>\n"
		       "  <O17 A185=\"1\"><S40x1201 A762=\"20/30\"/></O17>\n"
		       + picture +
		       " </MacroVariant>\n"
		       "</EplanPxfRoot>\n";
	}

	QString writeFile(const QString &relative, const QByteArray &content)
	{
		const QString path = m_dir.filePath(relative);
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly)) return QString();
		file.write(content);
		return path;
	}

	/// A zipped .edz holding @p files (name, content)
	QString zip(const QString &name, const QList<QPair<QByteArray, QByteArray>> &files)
	{
		mz_zip_archive z;
		mz_zip_zero_struct(&z);
		if (!mz_zip_writer_init_heap(&z, 0, 0)) return QString();
		for (const auto &f : files)
			mz_zip_writer_add_mem(&z, f.first.constData(), f.second.constData(),
					      size_t(f.second.size()), MZ_DEFAULT_COMPRESSION);
		void *buf = nullptr;
		size_t size = 0;
		const bool done = mz_zip_writer_finalize_heap_archive(&z, &buf, &size);
		const QByteArray bytes = done ? QByteArray(static_cast<const char *>(buf), qsizetype(size))
					      : QByteArray();
		mz_zip_writer_end(&z);
		return bytes.isEmpty() ? QString() : writeFile(name, bytes);
	}

	/// A zipped .edz of one part, made up, with its product picture
	QString pictureEdz(const QString &name)
	{
		return zip(name,
			{{"manifest.xml",
			  "<manifest version=\"2.0\"><packages>"
			  "<package type=\"part\" key=\"ACM.PLC-1\"><items>"
			  "<item type=\"partxml\" name=\"part\" locator=\"ACM.PLC-1.part.xml\"/>"
			  "<item type=\"picture\" name=\"picturefile\" locator=\"Acme\\plc.png\"/>"
			  "</items></package></packages></manifest>"},
			 {"items\\partxml\\ACM.PLC-1.part.xml",
			  "<partsmanagement type=\"EPLAN.PartsManagement\"><part "
			  "P_ARTICLE_PARTNR=\"ACM.PLC-1\" P_ARTICLE_ORDERNR=\"PLC-1\" "
			  "P_ARTICLE_TYPENR=\"PLC-1\" P_ARTICLE_MANUFACTURER=\"ACM\"/></partsmanagement>"},
			 {"items\\picture\\Acme\\plc.png", png(40, 30)}});
	}

	/// a macro of one multi-line variant with @p pins terminals 1..n
	static QByteArray macro(int pins)
	{
		QByteArray out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
			"<EplanPxfRoot Type=\"WindowMacro\" Description=\"en_US@Module;\">\n"
			" <MacroVariant MacroFuncType=\"1\" VariantId=\"0\">\n"
			"  <O17><S40x1201 A762=\"0/0\"/><S89x5 A1651=\"0/0\" A1652=\"16/40\"/>"
			"<P150 P20013=\"KF\"/></O17>\n";
		for (int i = 1; i <= pins; ++i)
			out += QByteArray("  <O17 A185=\"") + QByteArray::number(i)
			       + "\"><S40x1201 A762=\"0/" + QByteArray::number(i * 8) + "\"/></O17>\n";
		return out + " </MacroVariant>\n</EplanPxfRoot>\n";
	}

	/// part xml of a made-up part @p type of Acme
	static QByteArray partXml(const QByteArray &type)
	{
		return "<partsmanagement type=\"EPLAN.PartsManagement\"><part "
		       "P_ARTICLE_PARTNR=\"ACM." + type + "\" P_ARTICLE_ORDERNR=\"" + type + "\" "
		       "P_ARTICLE_TYPENR=\"" + type + "\" P_ARTICLE_MANUFACTURER=\"ACM\"/></partsmanagement>";
	}

	/// a zipped .edz: part @p type with its macros (file name, pins);
	/// a name with _3D is a graphic macro
	QString macroEdz(const QString &name, const QByteArray &type,
			 const QList<QPair<QByteArray, int>> &macros,
			 const QByteArray &second_type = QByteArray())
	{
		QByteArray manifest = "<manifest version=\"2.0\"><packages>"
			"<package type=\"part\" key=\"ACM." + type + "\"><items>"
			"<item type=\"partxml\" name=\"part\" locator=\"ACM." + type + ".part.xml\"/>";
		QList<QPair<QByteArray, QByteArray>> files;
		for (const auto &m : macros) {
			manifest += QByteArray("<item type=\"macro\" name=\"")
				    + (m.first.contains("_3D") ? "graphicmacro" : "groupsymbolmacro")
				    + "\" locator=\"Acme\\" + m.first + "\"/>";
			files << qMakePair(QByteArray("items\\macro\\Acme\\") + m.first, macro(m.second));
		}
		manifest += "</items></package>";
		files << qMakePair(QByteArray("items\\partxml\\ACM.") + type + ".part.xml", partXml(type));
		if (!second_type.isEmpty()) {
			manifest += "<package type=\"part\" key=\"ACM." + second_type + "\"><items>"
				"<item type=\"partxml\" name=\"part\" locator=\"ACM." + second_type + ".part.xml\"/>"
				"</items></package>";
			files << qMakePair(QByteArray("items\\partxml\\ACM.") + second_type + ".part.xml",
					   partXml(second_type));
		}
		manifest += "</packages></manifest>";
		files.prepend(qMakePair(QByteArray("manifest.xml"), manifest));
		return zip(name, files);
	}

	/// the terminals of the element written as @p base_name, -1 if none
	static int terminalsOf(const QStringList &written, const QString &base_name)
	{
		for (const QString &path : written) {
			if (QFileInfo(path).completeBaseName() != base_name) continue;
			QFile f(path);
			if (!f.open(QIODevice::ReadOnly)) return -1;
			return int(f.readAll().count("<terminal "));
		}
		return -1;
	}

	/// the base names of @p written
	static QStringList names(const QStringList &written)
	{
		QStringList out;
		for (const QString &path : written) out << QFileInfo(path).completeBaseName();
		out.sort();
		return out;
	}

	private slots:
		/// The manifest of a PLC with an expansion card: two parts, each
		/// with its files; a 3D macro apart; no path out of the archive
		void manifest()
		{
			EdzPackage package;
			QVERIFY(!package.readManifest("<other/>"));
			QVERIFY(package.readManifest(
				"<manifest version=\"2.0\"><packages>"
				"<package type=\"part\" key=\"ACM.PLC-1\"><items>"
				"<item type=\"partxml\" name=\"part\" locator=\"ACM.PLC-1.part.xml\"/>"
				"<item type=\"partxml\" name=\"connectionpoints\" locator=\"ACM.PLC-1.connectionpoints.xml\"/>"
				"<item type=\"partxml\" name=\"manufacturer\" locator=\"ACM.manufacturer.xml\"/>"
				"<item type=\"macro\" name=\"groupsymbolmacro\" locator=\"Acme\\PLC-1.ema\"/>"
				"<item type=\"macro\" name=\"graphicmacro\" locator=\"Acme\\PLC-1_3D.ema\"/>"
				"<item type=\"picture\" name=\"picturefile\" locator=\"Acme\\plc.png\"/>"
				"<item type=\"document\" name=\"externalDocument1\" locator=\"Acme\\manual.pdf\"/>"
				"<item type=\"document\" name=\"externalDocument2\" locator=\"..\\..\\evil.pdf\"/>"
				"</items></package>"
				"<package type=\"propertydefinition\" key=\"EDS.X\"><items>"
				"<item type=\"partxml\" name=\"propertydefinition\" locator=\"EDS.X.xml\"/>"
				"</items></package>"
				"<package type=\"part\" key=\"ACM.CARD-4DI\"><items>"
				"<item type=\"partxml\" name=\"part\" locator=\"ACM.CARD-4DI.part.xml\"/>"
				"<item type=\"macro\" name=\"groupsymbolmacro\" locator=\"Acme\\CARD-4DI.ema\"/>"
				"</items></package>"
				"</packages></manifest>"));
			const QVector<EdzPackagePart> parts = package.parts();
			QCOMPARE(parts.size(), 2);
			QCOMPARE(parts.at(0).key, QStringLiteral("ACM.PLC-1"));
			QCOMPARE(parts.at(0).part_xml, QStringLiteral("items/partxml/ACM.PLC-1.part.xml"));
			QCOMPARE(parts.at(0).connection_points,
				 QStringLiteral("items/partxml/ACM.PLC-1.connectionpoints.xml"));
			QCOMPARE(parts.at(0).macros, QStringList{"items/macro/Acme/PLC-1.ema"});
			QCOMPARE(parts.at(0).macros_3d, QStringList{"items/macro/Acme/PLC-1_3D.ema"});
			QCOMPARE(parts.at(0).picture, QStringLiteral("items/picture/Acme/plc.png"));
			QCOMPARE(parts.at(0).documents, QStringList{"items/document/Acme/manual.pdf"});
			QCOMPARE(parts.at(1).key, QStringLiteral("ACM.CARD-4DI"));
			QVERIFY(parts.at(1).picture.isEmpty());
		}

		/// Without manifest: from the names of the files
		void fileNames()
		{
			EdzPackage package;
			package.readFileNames({QStringLiteral("items/partxml/ACM.PLC-1.part.xml"),
					       QStringLiteral("items/macro/Acme/PLC-1.ema"),
					       QStringLiteral("items/macro/Acme/PLC-1_3D.ema")});
			QCOMPARE(package.parts().size(), 1);
			QCOMPARE(package.parts().first().key, QStringLiteral("ACM.PLC-1"));
			QCOMPARE(package.parts().first().macros.size(), 1);
			QCOMPARE(package.parts().first().macros_3d.size(), 1);
		}

		/// Part data beyond the identity, connection points and the long
		/// name of the manufacturer
		void partData()
		{
			EdzPart part;
			QVERIFY2(part.parse(QByteArray(
				"<partsmanagement type=\"EPLAN.PartsManagement\"><part P_ARTICLE_PARTNR=\"ACM.PLC-1\" "
				"P_ARTICLE_TYPENR=\"PLC-1\" P_ARTICLE_WIDTH=\"90\" "
				"P_ARTICLE_DESCR1=\"en_US@Controller;tr_TR@Denetleyici;\">"
				"<freeproperty P_ARTICLE_FREE_DATA_VALUE=\"en_US@Compact PLC;\"/>"
				"</part></partsmanagement>")),
				qPrintable(part.errorString()));
			QCOMPARE(part.attribute(QStringLiteral("P_ARTICLE_WIDTH")), QStringLiteral("90"));
			QCOMPARE(part.freeTexts(), QStringList{"Compact PLC"});
			QCOMPARE(EdzPart::text(QStringLiteral("en_US@Controller;tr_TR@Denetleyici;")),
				 QStringLiteral("Denetleyici"));
			QCOMPARE(EdzPart::text(QStringLiteral("en_US@Controller;")),
				 QStringLiteral("Controller"));

			const QList<EdzConnectionPoint> points = EdzPart::connectionPoints(
				"<connectionpoints><terminal><terminalPosition name=\"1\" "
				"mincrosssection=\"0.5\" maxcrosssection=\"2.5\" maxtorque=\"0.6\" "
				"screwdrives=\"PH1\"/><terminalPosition name=\"2\"/>"
				"<terminalPosition/></terminal></connectionpoints>");
			QCOMPARE(points.size(), 2);
			QCOMPARE(points.at(0).max_section, 2.5);
			QCOMPARE(points.at(0).torque, 0.6);
			QCOMPARE(points.at(0).screwdriver, QStringLiteral("PH1"));
			QCOMPARE(points.at(1).max_section, 0.0);

			QCOMPARE(EdzPart::manufacturerName(
				"<manufacturer><address P_PART_ADDRESS_SHORTNAME=\"ACM\" "
				"P_PART_ADDRESS_LONGNAME=\"Acme Industries\"/></manufacturer>"),
				 QStringLiteral("Acme Industries"));
			QVERIFY(EdzPart::manufacturerName("no xml").isEmpty());
		}

		/// Every representation type of a macro, and the pictures it carries
		void macroRepresentations()
		{
			const QString ema = writeFile(QStringLiteral("split.ema"), splitMacro());
			QVERIFY(!ema.isEmpty());
			QCOMPARE(EplanMacroReader::variantCount(ema), 2);
			QCOMPARE(EplanMacroReader::variantCount(ema, 4), 1);
			QCOMPARE(EplanMacroReader::variantCount(ema, 2), 0);

			EplanMacroReader reader;
			QVERIFY2(reader.read(ema, 0, 1), qPrintable(reader.errorString()));
			QCOMPARE(reader.symbol().pins.size(), 2);
			QCOMPARE(reader.symbol().pictures.size(), 1);
			QCOMPARE(reader.symbol().pictures.first().rect, QRectF(0, 0, 8, 4));
			QCOMPARE(ElementImage::formatOf(reader.symbol().pictures.first().data),
				 QStringLiteral("png"));
			QVERIFY2(reader.read(ema, 1, 1), qPrintable(reader.errorString()));
			QCOMPARE(reader.symbol().pins.first().name, QStringLiteral("3"));
			// the logo file sits in the first variant only
			QCOMPARE(reader.symbol().pictures.size(), 0);
			QVERIFY2(reader.read(ema, 0, 4), qPrintable(reader.errorString()));
			QCOMPARE(reader.symbol().pictures.size(), 1);

			// the builder writes it as an <image> part
			const QDomDocument doc = EplanElementBuilder::build(
				reader.symbol(), {{QStringLiteral("en"), QStringLiteral("x")}}, {});
			const QDomNodeList images = doc.elementsByTagName(QStringLiteral("image"));
			QCOMPARE(images.size(), 1);
			const QDomElement image = images.at(0).toElement();
			QCOMPARE(image.attribute(QStringLiteral("format")), QStringLiteral("png"));
			QCOMPARE(image.attribute(QStringLiteral("width")).toDouble(), 20.0);
			QVERIFY(!image.text().isEmpty());

			QVERIFY(!reader.read(ema, 0, 2));  // no single-line variant
		}

		/// What EPLAN shows of a black box: its frame dashed, one connection
		/// point per name of a function ("485+;485-;GND"), and no part
		/// number the macro does not place
		void blackBox()
		{
			const QString ema = writeFile(QStringLiteral("box.ema"),
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<EplanPxfRoot Type=\"WindowMacro\">\n"
				" <MacroVariant MacroFuncType=\"1\" VariantId=\"0\">\n"
				"  <O17><S40x1201 A762=\"0/40\"/><P11 P20100_1=\"ACM.OTHER-1\"/>"
				"<S89x5 A1651=\"0/-40\" A1652=\"60/0\"/><P150 P20013=\"A\"/></O17>\n"
				"  <O17 A185=\"485+;485-;GND\" A186=\";;\"><S40x1201 A762=\"8/40\"/></O17>\n"
				"  <O17 A185=\"\" A186=\"\"><S40x1201 A762=\"40/40\"/></O17>\n"
				" </MacroVariant>\n"
				"</EplanPxfRoot>\n");
			EplanMacroReader reader;
			QVERIFY2(reader.read(ema, 0, 1), qPrintable(reader.errorString()));
			const EplanSymbolData data = reader.symbol();
			QCOMPARE(data.pins.size(), 4);
			QCOMPARE(data.pins.at(0).name, QStringLiteral("485+"));
			QCOMPARE(data.pins.at(1).name, QStringLiteral("485-"));
			QCOMPARE(data.pins.at(2).name, QStringLiteral("GND"));
			QCOMPARE(data.pins.at(2).pos, QPointF(24, 40));
			QCOMPARE(data.dashed.size(), 4);
			for (const EplanDxfText &t : data.texts)
				QVERIFY(!t.text.contains(QLatin1String("OTHER")));

			const QDomDocument doc = EplanElementBuilder::build(
				data, {{QStringLiteral("en"), QStringLiteral("x")}}, {});
			int dashed = 0;
			const QDomNodeList lines = doc.elementsByTagName(QStringLiteral("line"));
			for (int i = 0; i < lines.size(); ++i)
				if (lines.at(i).toElement().attribute(QStringLiteral("style"))
						.contains(QLatin1String("line-style:dashed")))
					++dashed;
			QCOMPARE(dashed, 4);
			// the unnamed connection point is a terminal, its number not written
			QCOMPARE(doc.elementsByTagName(QStringLiteral("terminal")).size(), 4);
			const QDomNodeList texts = doc.elementsByTagName(QStringLiteral("text"));
			for (int i = 0; i < texts.size(); ++i)
				QVERIFY(texts.at(i).toElement().attribute(QStringLiteral("text"))
					!= QLatin1String("4"));
		}

		/// Large product pictures are made smaller, others kept as they are
		void shrunk()
		{
			const QByteArray big = png(3000, 1000);
			const QByteArray small = ElementImage::shrunk(big, 1024);
			QCOMPARE(ElementImage::fromData(small).naturalSize(), QSizeF(1024, 341));
			const QByteArray tiny = png(100, 50);
			QCOMPARE(ElementImage::shrunk(tiny, 1024), tiny);
			const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" "
					       "width=\"4000\" height=\"10\"/>";
			QCOMPARE(ElementImage::shrunk(svg, 1024), svg);
			QCOMPARE(ElementImage::shrunk("not a picture", 1024),
				 QByteArray("not a picture"));
		}

		/// The old call keeps what the import always took
		void defaultOptions()
		{
			const EdzImportOptions o;
			QVERIFY(o.schematic);
			QVERIFY(o.panel_layout);
			QVERIFY(!o.single_line);
			QVERIFY(!o.overview);
			QVERIFY(!o.product_picture);
			QVERIFY(!o.merge_split);
			QVERIFY(o.parts.isEmpty());
			QVERIFY(o.subfolders);
		}

		/// A panel layout drawn with the page's own objects (Inovance,
		/// Lenze), not with the graphics of a Siemens macro, is read too;
		/// the frame of the part placement is no part of it
		void layoutOfPageObjects()
		{
			const QString ema = writeFile(QStringLiteral("layout.ema"),
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<EplanPxfRoot Type=\"WindowMacro\">\n"
				" <MacroVariant MacroFuncType=\"6\" VariantId=\"0\">\n"
				"  <O4><O26>"
				"<O31 A531=\"0/0\" A532=\"40/0\"/>"
				"<O34 A621=\"0/0;0/80;40/80\" A623=\"0\"/>"
				"<O32 A553=\"0\" A554=\"3.14159265\" A555=\"20/40\" A556=\"5/0\" A557=\"1\"/>"
				"</O26>"
				"<O17><S40x1201 A762=\"0/0\"/><S89x5 A1651=\"0/-200\" A1652=\"300/0\"/></O17>"
				"</O4>\n"
				" </MacroVariant>\n"
				"</EplanPxfRoot>\n");
			EplanMacroReader reader;
			QVERIFY2(reader.readLayout(ema), qPrintable(reader.errorString()));
			const EplanSymbolData data = reader.symbol();
			QVERIFY(data.lines.size() > 3);
			for (const QLineF &l : data.lines) {
				QVERIFY(l.x1() >= -0.01 && l.x1() <= 40.01);
				QVERIFY(l.y1() >= -0.01 && l.y1() <= 80.01);
			}
		}

		/// A zipped .edz (as Lenze ships them) is listed and unpacked like a
		/// 7-Zip one, its backslashes turned; a name leaving the folder stops it
		void zipped()
		{
			const QString good = zip(QStringLiteral("zipped.edz"),
				{{"manifest.xml", "<manifest/>"}, {"items\\part\\x.part.xml", "<part/>"}});
			QVERIFY(!good.isEmpty());
			QString error;
			QVector<SevenZipEntry> entries;
			QVERIFY2(sevenZipList(good, entries, error), qPrintable(error));
			QCOMPARE(entries.size(), 2);
			QCOMPARE(entries.at(1).name, QStringLiteral("items/part/x.part.xml"));
			QCOMPARE(entries.at(1).size, quint64(7));
			QTemporaryDir out;
			QVERIFY2(sevenZipExtract(good, out.path(), error), qPrintable(error));
			QFile part(out.filePath(QStringLiteral("items/part/x.part.xml")));
			QVERIFY(part.open(QIODevice::ReadOnly));
			QCOMPARE(part.readAll(), QByteArray("<part/>"));

			const QString bad = zip(QStringLiteral("climbs.edz"), {{"../out.txt", "x"}});
			QVERIFY(!bad.isEmpty());
			QTemporaryDir out2;
			QVERIFY(!sevenZipExtract(bad, out2.path() + QStringLiteral("/in"), error));
			QVERIFY(!QFile::exists(out2.filePath(QStringLiteral("out.txt"))));
		}

		/// A file that is no .edz is refused, nothing written
		void notAnEdz()
		{
			const QString path = writeFile(QStringLiteral("fake.edz"), "not an archive");
			EplanPartImporter importer;
			QVERIFY(!importer.importEdz(path, QStringLiteral("Acme"), QStringLiteral("General"),
						    QStringLiteral("X"), m_dir.filePath(QStringLiteral("out")),
						    EdzImportOptions()));
			QVERIFY(!importer.errorString().isEmpty());
			QVERIFY(importer.writtenPaths().isEmpty());
		}

		/// A connection point drawn a little inside its box: the terminal
		/// goes to the edge it faces, where the wire ends in QET
		void terminalOnEdge()
		{
			EplanSymbolData data;
			data.lines << QLineF(0, 0, 40, 0) << QLineF(40, 0, 40, 20)
				   << QLineF(40, 20, 0, 20) << QLineF(0, 20, 0, 0);
			EplanDxfPin pin;
			pin.pos = QPointF(20, 16);
			pin.name = QStringLiteral("1A");
			data.pins << pin;
			const QDomDocument doc = EplanElementBuilder::build(
				data, {{QStringLiteral("en"), QStringLiteral("x")}}, {});
			const QDomElement t = doc.elementsByTagName(QStringLiteral("terminal")).at(0).toElement();
			QCOMPARE(t.attribute(QStringLiteral("orientation")), QStringLiteral("n"));
			double top = 1e9;
			const QDomNodeList lines = doc.elementsByTagName(QStringLiteral("line"));
			for (int i = 0; i < lines.size(); ++i)
				top = qMin(top, lines.at(i).toElement().attribute(QStringLiteral("y1")).toDouble());
			QCOMPARE(t.attribute(QStringLiteral("y")).toDouble(), top);
			QCOMPARE(doc.elementsByTagName(QStringLiteral("circle")).size(), 0);
		}

		/// The dialog: the drawings and the picture of the manufacturer off
		/// whenever it opens, whatever was chosen before, each with its
		/// warning once ticked; Import only once a part is ticked and the
		/// terms are accepted
		void dialog()
		{
				// the choice an earlier version remembered
			QSettings().setValue(QStringLiteral("edzimport/graphics"), true);
			QSettings().setValue(QStringLiteral("edzimport/picture"), true);
			EdzImportDialog dialog(m_dir.path());
			QPushButton *import = nullptr;
			for (QPushButton *b : dialog.findChildren<QPushButton *>())
				if (b->text() == QLatin1String("Import")) import = b;
			QVERIFY(import);
			QVERIFY(!import->isEnabled());
			auto *graphics = dialog.findChild<QCheckBox *>(QStringLiteral("manufacturer_graphics"));
			auto *picture = dialog.findChild<QCheckBox *>(QStringLiteral("product_picture"));
			auto *terms = dialog.findChild<QCheckBox *>(QStringLiteral("accept_terms"));
			auto *graphics_warning = dialog.findChild<QLabel *>(QStringLiteral("graphics_warning"));
			auto *picture_warning = dialog.findChild<QLabel *>(QStringLiteral("picture_warning"));
			auto *terms_text = dialog.findChild<QLabel *>(QStringLiteral("import_terms_text"));
			QVERIFY(graphics && picture && terms && graphics_warning && picture_warning && terms_text);
			QVERIFY(!graphics->isChecked());
			QVERIFY(!picture->isChecked());
			QVERIFY(!terms->isChecked());
			QVERIFY(graphics_warning->isHidden());
			QVERIFY(picture_warning->isHidden());
			QVERIFY(terms_text->text().contains(QLatin1String("terms of use")));

			graphics->setChecked(true);
			QVERIFY(!graphics_warning->isHidden());
			QVERIFY(picture_warning->isHidden());
			picture->setChecked(true);
			QVERIFY(!picture_warning->isHidden());

			const QString edz = pictureEdz(QStringLiteral("dialog.edz"));
			QVERIFY(!edz.isEmpty());
			dialog.addFiles({edz});
			QVERIFY(!import->isEnabled());	// a part ticked, the terms not
			terms->setChecked(true);
			QVERIFY(import->isEnabled());
			terms->setChecked(false);
			QVERIFY(!import->isEnabled());
			QSettings().remove(QStringLiteral("edzimport/graphics"));
			QSettings().remove(QStringLiteral("edzimport/picture"));
		}

		/// The product picture is a choice of its own: taken with the
		/// drawings of the manufacturer off, left out when not asked for
		void pictureApartFromDrawings()
		{
			const QString edz = pictureEdz(QStringLiteral("picture.edz"));
			QVERIFY(!edz.isEmpty());
			auto pictures = [&](bool asked) {
				QTemporaryDir out;
				EplanPartImporter importer;
				importer.setManufacturerGraphics(false);
				EdzImportOptions options;
				options.product_picture = asked;
				if (!importer.importEdz(edz, QStringLiteral("Acme"), QStringLiteral("PLC"),
							QStringLiteral("PLC-1"), out.path(), options))
					return -1;
				int count = 0;
				for (const QString &path : importer.writtenPaths())
					if (QFileInfo(path).completeBaseName().contains(
						QLatin1String("Product"), Qt::CaseInsensitive)) ++count;
				return count;
			};
			QCOMPARE(pictures(true), 1);
			QCOMPARE(pictures(false), 0);
		}

		/// The schematic of a part that only its 3D macro carries is
		/// made, without the panel layout and the manufacturer's drawings
		void schematicOf3DMacro()
		{
			const QString edz = macroEdz(QStringLiteral("only3d.edz"), "PLC-1",
						     {{"PLC-1_3D.ema", 2}});
			QVERIFY(!edz.isEmpty());
			QTemporaryDir out;
			EplanPartImporter importer;
			EdzImportOptions options;
			options.panel_layout = false;
			options.subfolders = false;
			QVERIFY2(importer.importEdz(edz, QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("PLC-1"), out.path(), options),
				 qPrintable(importer.errorString()));
			QCOMPARE(terminalsOf(importer.writtenPaths(), QStringLiteral("PLC-1_Schematic")), 2);
		}

		/// The 2D macro of the part wins over its 3D one of the same
		/// name; the macro of an accessory keeps a name of its own
		void macrosKeepTheirNames()
		{
			const QString edz = macroEdz(QStringLiteral("names.edz"), "PLC-1",
						     {{"PLC-1.ema", 2}, {"PLC-1_3D.ema", 3}, {"BASE-1_3D.ema", 4}});
			QVERIFY(!edz.isEmpty());
			QTemporaryDir out;
			EplanPartImporter importer;
			EdzImportOptions options;
			options.subfolders = false;
			QVERIFY2(importer.importEdz(edz, QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("PLC-1"), out.path(), options),
				 qPrintable(importer.errorString()));
			const QStringList written = importer.writtenPaths();
			QCOMPARE(terminalsOf(written, QStringLiteral("PLC-1_Schematic")), 2);
			QVERIFY2(terminalsOf(written, QStringLiteral("BASE-1_Schematic")) == 4,
				 qPrintable(names(written).join(QStringLiteral(", "))));
		}

		/// The type typed in goes to the first part asked for, also when
		/// it is not the first of the package
		void typeOfFirstPartAskedFor()
		{
			const QString edz = macroEdz(QStringLiteral("two.edz"), "PLC-1",
						     {{"PLC-1.ema", 2}}, "CARD-4");
			QVERIFY(!edz.isEmpty());
			QTemporaryDir out;
			EplanPartImporter importer;
			EdzImportOptions options;
			options.parts << QStringLiteral("ACM.CARD-4");
			QVERIFY2(importer.importEdz(edz, QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("MyCard"), out.path(), options),
				 qPrintable(importer.errorString()));
			QVERIFY(!importer.writtenPaths().isEmpty());
			for (const QString &path : importer.writtenPaths())
				QVERIFY2(path.contains(QLatin1String("/MyCard/")), qPrintable(path));

				// no type given: the part's own
			EplanPartImporter own;
			QVERIFY(own.importEdz(edz, QStringLiteral("Acme"), QStringLiteral("PLC"),
					      QString(), out.path(), options));
			for (const QString &path : own.writtenPaths())
				QVERIFY2(path.contains(QLatin1String("/CARD-4/")), qPrintable(path));
		}

		/// The import stops when the progress says so, and says why
		void cancelled()
		{
			const QString edz = macroEdz(QStringLiteral("cancel.edz"), "PLC-1",
						     {{"PLC-1.ema", 2}}, "CARD-4");
			QTemporaryDir out;
			EplanPartImporter importer;
			int calls = 0;
			importer.setProgress([&calls](int part, int parts, const QString &) {
				++calls;
				return !(part == 1 && parts == 2);
			});
			QVERIFY(!importer.importEdz(edz, QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("PLC-1"), out.path(), EdzImportOptions()));
			QCOMPARE(importer.errorString(), QStringLiteral("Cancelled"));
			QVERIFY(calls >= 2);
			QVERIFY(!importer.writtenPaths().isEmpty());	// the first part stays
		}

		/// A zipped .edz in a folder named with letters outside the code
		/// page is read
		void zippedInTurkishFolder()
		{
			QVERIFY(QDir(m_dir.path()).mkpath(QStringLiteral("şı çğ")));
			const QString edz = macroEdz(QStringLiteral("şı çğ/paket.edz"), "PLC-1",
						     {{"PLC-1.ema", 2}});
			QVERIFY(!edz.isEmpty());
			QTemporaryDir out;
			EplanPartImporter importer;
			EdzImportOptions options;
			options.subfolders = false;
			QVERIFY2(importer.importEdz(edz, QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("PLC-1"), out.path(), options),
				 qPrintable(importer.errorString()));
			QCOMPARE(terminalsOf(importer.writtenPaths(), QStringLiteral("PLC-1_Schematic")), 2);
		}

		/// An .edz chosen in File > Import > Import part... is imported in
		/// the dialog of the collection, with its parts and preview
		void partImportUsesEdzDialog()
		{
			const QString edz = zip(QStringLiteral("menu.edz"),
				{{"manifest.xml", "<manifest/>"},
				 {"items\\part\\x.part.xml",
				  "<partsmanagement type=\"EPLAN.PartsManagement\"><part "
				  "P_ARTICLE_PARTNR=\"ACM.PLC-1\" P_ARTICLE_TYPENR=\"PLC-1\" "
				  "P_ARTICLE_MANUFACTURER=\"ACM\"/></partsmanagement>"}});
			QVERIFY(!edz.isEmpty());
			EplanImportDialog dialog;
			auto *terms = dialog.findChild<QCheckBox *>(QStringLiteral("accept_terms"));
			QVERIFY(terms);
			terms->setChecked(true);
			QVERIFY(dialog.setSource(edz));
			QPushButton *import = nullptr;
			for (QPushButton *b : dialog.findChildren<QPushButton *>())
				if (b->text() == QLatin1String("Import")) import = b;
			QVERIFY(import);
			QVERIFY(import->isEnabled());

			QString opened;
			QTimer close;
			close.setInterval(20);
			connect(&close, &QTimer::timeout, &dialog, [&]() {
				QWidget *modal = QApplication::activeModalWidget();
				if (!modal || modal == &dialog) return;
				if (opened.isEmpty()) opened = QString::fromLatin1(modal->metaObject()->className());
				if (auto *d = qobject_cast<QDialog *>(modal)) d->reject();
				else modal->close();
			});
			close.start();
			import->click();
			close.stop();
			QCOMPARE(opened, QStringLiteral("EdzImportDialog"));
			QVERIFY(dialog.result() != QDialog::Accepted);
		}
};

QET_APP_TEST_MAIN(TstEdzImport)
#include "tst_edzimport.moc"
