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
#include <QtTest/QtTest>

#include <QBuffer>
#include <QDomDocument>
#include <QPainter>
#include <QPicture>

#include <editor/graphicspart/elementimage.h>
#include <editor/graphicspart/partimage.h>
#include <factory/elementpicturefactory.h>
#include <elementscollectioncache.h>

namespace {
/// A 20 x 10 PNG: its left half red, its right half blue
QByteArray twoColourPng()
{
	QImage image(20, 10, QImage::Format_ARGB32);
	image.fill(Qt::blue);
	for (int x = 0 ; x < 10 ; ++x)
		for (int y = 0 ; y < 10 ; ++y)
			image.setPixelColor(x, y, Qt::red);
	QByteArray bytes;
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return bytes;
}

QByteArray svgSquare()
{
	return QByteArrayLiteral(
		"<?xml version=\"1.0\"?>\n"
		"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" "
		"height=\"10\"><rect width=\"10\" height=\"10\" fill=\"#00ff00\"/>"
		"</svg>\n");
}

/// The definition of a symbol whose drawing is one <image>
QDomElement definition(QDomDocument &doc, const QString &image_attributes)
{
	const QString xml = QStringLiteral(
		"<definition type=\"element\" width=\"100\" height=\"100\" "
		"hotspot_x=\"50\" hotspot_y=\"50\"><description>"
		"<image %1>%2</image></description></definition>")
			.arg(image_attributes,
				 QString::fromLatin1(twoColourPng().toBase64()));
	doc.setContent(xml);
	return doc.documentElement();
}

/// @a picture drawn on white, its point (0, 0) at (50, 50)
QImage render(const QPicture &picture)
{
	QImage image(100, 100, QImage::Format_ARGB32);
	image.fill(Qt::white);
	QPainter painter(&image);
	painter.translate(50, 50);
	painter.drawPicture(0, 0, picture);
	painter.end();
	return image;
}

/// @return the colour at (@a x, @a y) of the symbol, as render() draws it
QColor at(const QImage &image, int x, int y)
{
	return image.pixelColor(50 + x, 50 + y);
}

/// The corners of a picture as drawn, in scene coordinates, sorted
QList<QPointF> sceneCorners(const PartImage &part)
{
	const QRectF r = part.rect();
	QPolygonF p = ElementImage::boxTransform(r, part.angle(),
											 part.isMirrored())
			.map(QPolygonF({r.topLeft(), r.topRight(), r.bottomRight(),
							r.bottomLeft()}));
	QList<QPointF> list;
	for (const QPointF &point : part.mapToScene(p))
		list << QPointF(qRound(point.x() * 100) / 100.0,
						qRound(point.y() * 100) / 100.0);
	std::sort(list.begin(), list.end(), [](const QPointF &a, const QPointF &b) {
		return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
	});
	return list;
}

/// Where the red half of the picture is drawn, as the centre of its pixels
QPointF redCentre(const PartImage &part)
{
	const QRectF r = part.rect();
	const QPointF left_middle(r.left() + r.width() / 4, r.center().y());
	return part.mapToScene(ElementImage::boxTransform(r, part.angle(),
													  part.isMirrored())
						   .map(left_middle));
}
}

class tst_partimage : public QObject
{
	Q_OBJECT

	private slots:
		void formats()
		{
			QCOMPARE(ElementImage::formatOf(twoColourPng()), QStringLiteral("png"));
			QCOMPARE(ElementImage::formatOf(svgSquare()), QStringLiteral("svg"));
			QCOMPARE(ElementImage::formatOf("GIF89a"), QString());

			const ElementImage png = ElementImage::fromData(twoColourPng());
			QVERIFY(!png.isNull());
			QCOMPARE(png.naturalSize(), QSizeF(20, 10));

			const ElementImage svg = ElementImage::fromData(svgSquare());
			QVERIFY(!svg.isNull());
			QCOMPARE(svg.naturalSize(), QSizeF(10, 10));

			QVERIFY(ElementImage::fromData("not a picture").isNull());
		}

		void drawnInItsBox()
		{
			QDomDocument doc;
			const QDomElement def = definition(
						doc, "x=\"-20\" y=\"-10\" width=\"40\" height=\"20\" "
							 "rotation=\"0\" format=\"png\"");
			const QImage image = render(
						ElementPictureFactory::instance()->pictureFromDefinition(def));
			QCOMPARE(at(image, -10, 0), QColor(Qt::red));
			QCOMPARE(at(image, 10, 0), QColor(Qt::blue));
			QCOMPARE(at(image, -30, 0), QColor(Qt::white));
			QCOMPARE(at(image, 0, -15), QColor(Qt::white));
		}

		void turnedAndMirrored()
		{
			QDomDocument doc;
				//A quarter turn clockwise: the red half goes on top
			QImage image = render(ElementPictureFactory::instance()->pictureFromDefinition(
				definition(doc, "x=\"-20\" y=\"-10\" width=\"40\" height=\"20\" "
								"rotation=\"90\"")));
			QCOMPARE(at(image, 0, -10), QColor(Qt::red));
			QCOMPARE(at(image, 0, 10), QColor(Qt::blue));
			QCOMPARE(at(image, -15, 0), QColor(Qt::white));

				//Mirrored: the red half goes right
			image = render(ElementPictureFactory::instance()->pictureFromDefinition(
				definition(doc, "x=\"-20\" y=\"-10\" width=\"40\" height=\"20\" "
								"mirror=\"true\"")));
			QCOMPARE(at(image, 10, 0), QColor(Qt::red));
			QCOMPARE(at(image, -10, 0), QColor(Qt::blue));

				//Half transparent over white
			image = render(ElementPictureFactory::instance()->pictureFromDefinition(
				definition(doc, "x=\"-20\" y=\"-10\" width=\"40\" height=\"20\" "
								"opacity=\"0.5\"")));
			const QColor half = at(image, -10, 0);
			QVERIFY(half.red() > 240);
			QVERIFY(half.green() > 100 && half.green() < 160);
		}

		void xmlRoundTrip()
		{
			QDomDocument doc;
			const QDomElement def = definition(
						doc, "x=\"-20\" y=\"-10\" width=\"40\" height=\"20\" "
							 "rotation=\"90\" mirror=\"true\" opacity=\"0.75\" "
							 "keep_ratio=\"false\" format=\"png\" "
							 "uuid=\"{11111111-2222-3333-4444-555555555555}\"");
			const QDomElement source = def.firstChildElement("description")
					.firstChildElement("image");

			PartImage part(nullptr);
			part.fromXml(source);
			QVERIFY(!part.isUseless());
			QCOMPARE(part.angle(), 90.0);
			QVERIFY(part.isMirrored());
			QVERIFY(!part.keepRatio());
			QCOMPARE(part.imageOpacity(), 0.75);
			QCOMPARE(part.sceneGeometricRect(), QRectF(-10, -20, 20, 40));

			QDomDocument out;
			const QDomElement saved = part.toXml(out);
			for (const char *name : {"x", "y", "width", "height", "rotation",
									 "mirror", "opacity", "keep_ratio",
									 "format", "uuid"})
				QCOMPARE(saved.attribute(name), source.attribute(name));
			QCOMPARE(saved.text(), source.text());
		}

		void defaultsAreNotWritten()
		{
			QDomDocument doc;
			const QDomElement def = definition(
						doc, "x=\"0\" y=\"0\" width=\"20\" height=\"10\"");
			PartImage part(nullptr);
			part.fromXml(def.firstChildElement("description")
						 .firstChildElement("image"));
			QDomDocument out;
			const QDomElement saved = part.toXml(out);
			QVERIFY(!saved.hasAttribute("mirror"));
			QVERIFY(!saved.hasAttribute("opacity"));
			QVERIFY(!saved.hasAttribute("keep_ratio"));
			QCOMPARE(saved.attribute("rotation"), QStringLiteral("0"));
		}

		void turnsMirrorsAndFlipsWithTheSelection()
		{
			QDomDocument doc;
			const QDomElement image = definition(
						doc, "x=\"10\" y=\"5\" width=\"40\" height=\"20\" "
							 "rotation=\"30\"")
					.firstChildElement("description").firstChildElement("image");

				//A quarter turn about the origin of the element
			PartImage part(nullptr);
			part.fromXml(image);
			QList<QPointF> expected;
			const QTransform quarter = QTransform().rotate(90);
			for (const QPointF &p : sceneCorners(part)) {
				const QPointF q = quarter.map(p);
				expected << QPointF(qRound(q.x() * 100) / 100.0,
									qRound(q.y() * 100) / 100.0);
			}
			std::sort(expected.begin(), expected.end(),
					  [](const QPointF &a, const QPointF &b) {
				return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
			});
			const QPointF red = quarter.map(redCentre(part));
			part.rotateAboutOrigin(90);
			QCOMPARE(sceneCorners(part), expected);
			QVERIFY(QLineF(redCentre(part), red).length() < 0.01);

				//Mirrored about x = 7: the red half follows
			part.fromXml(image);
			QPointF before = redCentre(part);
			part.mirror(7);
			QVERIFY(QLineF(redCentre(part),
						   QPointF(14 - before.x(), before.y())).length() < 0.01);
			part.mirror(7);
			QVERIFY(QLineF(redCentre(part), before).length() < 0.01);

				//Flipped about y = -3
			part.fromXml(image);
			before = redCentre(part);
			part.flip(-3);
			QVERIFY(QLineF(redCentre(part),
						   QPointF(before.x(), -6 - before.y())).length() < 0.01);
		}

		void restoreRatio()
		{
			QDomDocument doc;
			PartImage part(nullptr);
			part.fromXml(definition(doc, "x=\"0\" y=\"0\" width=\"30\" height=\"30\"")
						 .firstChildElement("description").firstChildElement("image"));
			part.restoreRatio();
			QCOMPARE(part.rect().size(), QSizeF(30, 15));
			QCOMPARE(part.rect().center(), QPointF(15, 15));
		}

			/// A preview cached by a version that does not draw pictures
			/// must not be shown for an element with a picture
		void cachedApartWithAPicture()
		{
			const char *uuid = "{a45ed1a0-1dac-4cce-979f-8b500076b638}";
			const QString without = QStringLiteral(
						"<definition><uuid uuid=\"%1\"/><description>"
						"<line x1=\"0\" y1=\"0\" x2=\"10\" y2=\"0\"/>"
						"</description></definition>").arg(uuid);
			QString with = without;
			with.replace(QStringLiteral("</description>"),
						 QStringLiteral("<image x=\"0\" y=\"0\" width=\"5\""
										" height=\"5\"/></description>"));

			pugi::xml_document plain, pictured;
			QVERIFY(plain.load_string(without.toUtf8().constData()));
			QVERIFY(pictured.load_string(with.toUtf8().constData()));
			const QUuid plain_key = ElementsCollectionCache::cacheUuid(
						plain.document_element());
			const QUuid pictured_key = ElementsCollectionCache::cacheUuid(
						pictured.document_element());
			QCOMPARE(plain_key, QUuid(uuid));
			QVERIFY(pictured_key != plain_key);
			QVERIFY(!pictured_key.isNull());
			QCOMPARE(pictured_key, ElementsCollectionCache::cacheUuid(
						 pictured.document_element()));
		}
};

QTEST_MAIN(tst_partimage)
#include "tst_partimage.moc"
