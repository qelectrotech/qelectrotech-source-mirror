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

#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "factory/elementpicturefactory.h"
#include "qetgraphicsitem/element.h"
#include "ElementsCollection/elementslocation.h"
#include "qetproject.h"
#include "qetresult.h"
#include "qetunits.h"

#include <QDomDocument>
#include <QTemporaryDir>
#include <QImage>
#include <QPainter>

/**
	Discussion #1971, row 5.10: a project drawn to scale that asks for it
	(Project properties > General) draws the line weights of its symbols at
	the ISO 128-20 widths in mm: normal 0.25, hight 0.5, eleve 1.0, as thin
	is 0.18. Otherwise, and in a project in px, they are 1, 2, 5 and 0.5 px.
	The low-zoom picture keeps 1, 2 and 5 px.
*/
class tst_symbolweightsmm : public QObject
{
	Q_OBJECT

	static qreal thinAt(qreal module)
	{
		return ElementPictureFactory::thinPx(QetUnits::pxPerMmFor(module));
	}

	static const QDomDocument &heavyDefinition()
	{
		static QDomDocument doc;
		if (doc.isNull())
			doc.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"simple\" version=\"0.80\""
				" width=\"100\" height=\"20\" hotspot_x=\"50\" hotspot_y=\"10\">"
				"<uuid uuid=\"{3a1c0a4e-6f0b-4b8e-9d52-7a1d0c2f9e21}\"/>"
				"<names><name lang=\"en\">heavy</name></names><description>"
				"<line x1=\"-40\" y1=\"0\" x2=\"40\" y2=\"0\" end1=\"none\" end2=\"none\""
				" length1=\"1.5\" length2=\"1.5\""
				" style=\"line-style:normal;line-weight:eleve;filling:none;color:black\"/>"
				"<terminal x=\"0\" y=\"0\" orientation=\"n\"/>"
				"</description></definition>"));
		return doc;
	}

	static Element *heavy(QETProject &project, Diagram *diagram)
	{
		if (!project.embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"), QStringLiteral("heavy"),
				heavyDefinition().documentElement()))
			return nullptr;
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/heavy.elmt"), &project),
			nullptr, &state);
		if (!element || state)
			return nullptr;
		diagram->addItem(element);
		return element;
	}

		/// Ink of a picture drawn as it is: the sum of the alpha
	static qint64 pictureInk(const QPicture &picture)
	{
		QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.translate(400, 400);
		painter.scale(8, 8);
		painter.drawPicture(0, 0, picture);
		painter.end();
		qint64 sum = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				sum += qAlpha(image.pixel(x, y));
		return sum;
	}

	/// Ink of the element drawn 8 times larger: the sum of the alpha
	static qint64 ink(Element *element)
	{
		QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.translate(400, 400);
		painter.scale(8, 8);
		element->paint(&painter, nullptr, nullptr);
		painter.end();
		qint64 sum = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				sum += qAlpha(image.pixel(x, y));
		return sum;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void pixelProject()
	{
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("thin"), 0), 0.5);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("normal"), 0), 1.0);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("hight"), 0), 2.0);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("eleve"), 0), 5.0);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("none"), 0), 0.0);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("other"), 0), 0.0);
	}

		/// A project drawn to scale that does not ask: thin only, as before
	void millimetreProjectWithoutTheOption()
	{
		const qreal thin_px = thinAt(2.5);
		QVERIFY(qAbs(ElementPictureFactory::weightWidth(QStringLiteral("thin"), thin_px) - 0.72) < 1e-9);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("normal"), thin_px), 1.0);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("hight"), thin_px), 2.0);
		QCOMPARE(ElementPictureFactory::weightWidth(QStringLiteral("eleve"), thin_px), 5.0);
	}

	void widthsInMm_data()
	{
		QTest::addColumn<qreal>("module");
		QTest::addColumn<qreal>("thin");
		QTest::addColumn<qreal>("normal");
		QTest::addColumn<qreal>("hight");
		QTest::addColumn<qreal>("eleve");
		QTest::newRow("M 2.5") << 2.5 << 0.72 << 1.0 << 2.0 << 4.0;
		QTest::newRow("M 5") << 5.0 << 0.36 << 0.5 << 1.0 << 2.0;
	}

	void widthsInMm()
	{
		QFETCH(qreal, module);
		QFETCH(qreal, thin);
		QFETCH(qreal, normal);
		QFETCH(qreal, hight);
		QFETCH(qreal, eleve);
		const qreal thin_px = thinAt(module);
		const qreal px_per_mm = QetUnits::pxPerMmFor(module);
		auto width = [thin_px, px_per_mm](const char *weight) {
			return ElementPictureFactory::weightWidth(QLatin1String(weight), thin_px, px_per_mm);
		};
		QVERIFY(qAbs(width("thin") - thin) < 1e-9);
		QVERIFY(qAbs(width("normal") - normal) < 1e-9);
		QVERIFY(qAbs(width("hight") - hight) < 1e-9);
		QVERIFY(qAbs(width("eleve") - eleve) < 1e-9);
		QCOMPARE(width("none"), 0.0);
	}

		/// A drawn symbol follows the option and the module: the ink of a
		/// line is its width
	void drawnWeightsFollowTheProject()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *element = heavy(project, diagram);
		QVERIFY(element);

		const qint64 px_ink = ink(element); // 5 px
		QVERIFY(px_ink > 0);
		QVERIFY(!project.symbolIsoWidths());
			// In mm without the option: as in px
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(2.5);
		QCOMPARE(project.symbolWeightsPxPerMm(), 0.0);
		QCOMPARE(ink(element), px_ink);
		project.setModuleMm(5.0);
		QCOMPARE(ink(element), px_ink);

			// Asked for, and redrawn as the project changes
		project.setSymbolIsoWidths(true);
		QVERIFY(project.symbolIsoWidths());
		QVERIFY2(qAbs(double(ink(element)) / px_ink - 2.0 / 5.0) < 0.05, "M 5: 2 px");
		project.setModuleMm(2.5);
		QVERIFY2(qAbs(double(ink(element)) / px_ink - 4.0 / 5.0) < 0.05, "M 2.5: 4 px");
		project.setSymbolIsoWidths(false);
		QCOMPARE(ink(element), px_ink);
		project.setSymbolIsoWidths(true);

			// In px the option means nothing
		project.setScale(QETProject::Scale::Px);
		QCOMPARE(project.symbolWeightsPxPerMm(), 0.0);
		QCOMPARE(ink(element), px_ink);

		diagram->removeItem(element);
		delete element;
	}

		/// The low-zoom picture is drawn with a cosmetic pen, whose width is
		/// in device px: it keeps 1, 2 and 5 px, and its key is its own
	void lowZoomKeepsPixelWidths()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *element = heavy(project, diagram);
		QVERIFY(element);
		const ElementsLocation location(QStringLiteral("embed://import/heavy.elmt"), &project);
		const qreal px_per_mm = QetUnits::pxPerMmFor(5.0);
		const qreal thin_px = ElementPictureFactory::thinPx(px_per_mm);
		auto *factory = ElementPictureFactory::instance();
		QPicture plain, plain_low, iso, iso_low, off, off_low;
		factory->getPictures(location, plain, plain_low);
		factory->getPictures(location, off, off_low, thin_px);
		factory->getPictures(location, iso, iso_low, thin_px, QColor(), px_per_mm);
		QVERIFY(!iso.isNull());
		QCOMPARE(pictureInk(off), pictureInk(plain));
		QVERIFY(pictureInk(iso) < pictureInk(plain) * 0.5);
		QCOMPARE(pictureInk(iso_low), pictureInk(plain_low));
		QCOMPARE(pictureInk(off_low), pictureInk(plain_low));
		diagram->removeItem(element);
		delete element;
	}

		/// Stored only when on, and kept by a save and a load
	void savedWhenOn()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("weights.qet"));
		{
			QETProject project;
			project.addNewDiagram();
			project.setScale(QETProject::Scale::Mm);
			QVERIFY(!project.toXml().toString().contains(QETProject::symbolIsoWidthsKey()));
			project.setSymbolIsoWidths(true);
			QVERIFY(project.toXml().toString().contains(QETProject::symbolIsoWidthsKey()));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		{
			QETProject loaded(path);
			QVERIFY(loaded.symbolIsoWidths());
			QCOMPARE(loaded.symbolWeightsPxPerMm(), QetUnits::defaultPxPerMm);
			loaded.setSymbolIsoWidths(false);
			QVERIFY(!loaded.toXml().toString().contains(QETProject::symbolIsoWidthsKey()));
		}
			// A project that never had it writes nothing new
		QETProject before;
		before.addNewDiagram();
		const QString xml = before.toXml().toString();
		before.setSymbolIsoWidths(true);
		before.setSymbolIsoWidths(false);
		QCOMPARE(before.toXml().toString(), xml);
	}
};

QET_APP_TEST_MAIN(tst_symbolweightsmm)
#include "tst_symbolweightsmm.moc"
