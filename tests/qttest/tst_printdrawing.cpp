// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "print/printdrawing.h"

#include <QBuffer>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QImage>
#include <QSvgGenerator>
#include <QSvgRenderer>
#include <QApplication>
#include <QtTest>

/**
	A symbol drawn as Element::paint() draws one: a recorded picture
	played with QPainter::drawPicture(). It is a black square of
	@p size units.
*/
class PictureSymbol : public QGraphicsItem
{
	public:
		explicit PictureSymbol(qreal size) : m_size(size)
		{
			QPainter recorder(&m_picture);
			recorder.fillRect(QRectF(0, 0, m_size, m_size), Qt::black);
		}

		QRectF boundingRect() const override
		{
			return QRectF(0, 0, m_size, m_size);
		}

		void paint(QPainter *painter, const QStyleOptionGraphicsItem *,
			   QWidget *) override
		{
			painter->drawPicture(0, 0, m_picture);
		}

	private:
		qreal m_size;
		QPicture m_picture;
};

/**
	A folio printed or exported to SVG fits its page, and its symbols and
	texts keep their size, whatever the screen's resolution: 96 dpi on most
	screens, 72 on macOS (#1977, #2164, #2215). ctest runs this test twice, with
	QT_FONT_DPI=96 and QT_FONT_DPI=72.
*/
class TestPrintDrawing : public QObject
{
	Q_OBJECT

	private:
		static constexpr int folio_w = 1020;
		static constexpr int folio_h = 710;

		/// A folio filled black from edge to edge.
		static void fillScene(QGraphicsScene &scene)
		{
			scene.setSceneRect(0, 0, folio_w, folio_h);
			scene.addRect(0, 0, folio_w, folio_h, Qt::NoPen, Qt::black);
		}

		static bool isBlack(const QImage &image, int x, int y)
		{
			return qGray(image.pixel(x, y)) < 64;
		}

			/// A 400 unit line above a 20 point text.
		static void textScene(QGraphicsScene &scene)
		{
			scene.setSceneRect(0, 0, 500, 200);
			scene.addLine(50, 50, 450, 50, QPen(Qt::black, 2));
			QFont font;
			font.setPointSizeF(20);
			auto *text = scene.addSimpleText(QStringLiteral("MMMMMMMM"),
							 font);
			text->setPos(50, 100);
		}

			/// The width of the text of textScene() over the width of
			/// its line, as drawn on @p image.
		static qreal textToLine(const QImage &image)
		{
			int line_left = -1;
			int line_right = -1;
			int text_left = image.width();
			int text_right = -1;
			for (int x = 0 ; x < image.width() ; ++x) {
				if (isBlack(image, x, 50)) {
					if (line_left < 0)
						line_left = x;
					line_right = x;
				}
				for (int y = 90 ; y < image.height() ; ++y) {
					if (isBlack(image, x, y)) {
						text_left = qMin(text_left, x);
						text_right = qMax(text_right, x);
					}
				}
			}
			if (line_right <= line_left || text_right < text_left)
				return 0;
			return qreal(text_right - text_left)
				/ (line_right - line_left);
		}

	private slots:
		void screenDpiIsTheOneAskedFor()
		{
			const QByteArray asked = qgetenv("QT_FONT_DPI");
			if (asked.isEmpty())
				QSKIP("run by ctest with QT_FONT_DPI set");
			QCOMPARE(QPicture().logicalDpiX(), asked.toInt());
		}

		void renderFitsAPrinterPage()
		{
			QGraphicsScene scene;
			fillScene(scene);

				//A page at 300 dpi, wider than the folio's shape: the
				//folio fills its height, from x = 0 to 1000 * 1020 / 710.
			QImage page(2000, 1000, QImage::Format_RGB32);
			page.fill(Qt::white);
			page.setDotsPerMeterX(qRound(300 / 0.0254));
			page.setDotsPerMeterY(qRound(300 / 0.0254));
			{
				QPainter painter(&page);
				QetPrint::render(&scene, &painter,
						 QRectF(0, 0, page.width(), page.height()),
						 QRectF(0, 0, folio_w, folio_h));
			}
			const int right = 1000 * folio_w / folio_h;	// 1436
			QVERIFY(isBlack(page, 5, 5));
			QVERIFY(isBlack(page, right - 5, page.height() - 5));
			QVERIFY(!isBlack(page, right + 5, page.height() / 2));
		}

		void printedSymbolKeepsItsSize()
		{
				//A 100 unit symbol at (500, 300), printed at scale 1 on
				//a 300 dpi page. On macOS it was recorded 96 / 72 times
				//too large and left its wires (#2164).
			QGraphicsScene scene;
			scene.setSceneRect(0, 0, folio_w, folio_h);
			auto *symbol = new PictureSymbol(100);
			symbol->setPos(500, 300);
			scene.addItem(symbol);

			QImage page(folio_w, folio_h, QImage::Format_RGB32);
			page.fill(Qt::white);
			page.setDotsPerMeterX(qRound(300 / 0.0254));
			page.setDotsPerMeterY(qRound(300 / 0.0254));
			{
				QPainter painter(&page);
				QetPrint::render(&scene, &painter,
						 QRectF(0, 0, folio_w, folio_h),
						 QRectF(0, 0, folio_w, folio_h));
			}
			QVERIFY(!isBlack(page, 495, 350));
			QVERIFY(isBlack(page, 505, 305));
			QVERIFY(isBlack(page, 595, 395));
			QVERIFY(!isBlack(page, 605, 350));
			QVERIFY(!isBlack(page, 550, 405));
		}

		void svgShowsTheWholeFolio()
		{
				//The same steps as ExportDialog::generateSvg()
				//Only the bottom right corner is black: it is the
				//part a too small view box cuts off.
			QPicture picture;
			{
				QGraphicsScene scene;
				scene.setSceneRect(0, 0, folio_w, folio_h);
				scene.addRect(folio_w - 60, folio_h - 60, 60, 60,
					      Qt::NoPen, Qt::black);
				QPainter painter(&picture);
				scene.render(&painter, QRectF(0, 0, folio_w, folio_h));
			}
			QBuffer svg;
			svg.open(QIODevice::WriteOnly);
			{
				QSvgGenerator generator;
				QetPrint::setUpSvg(generator, QSize(folio_w, folio_h));
				generator.setOutputDevice(&svg);
				QPainter painter(&generator);
				picture.play(&painter);
			}

			QSvgRenderer renderer(svg.data());
			QVERIFY(renderer.isValid());
			QImage image(folio_w / 2, folio_h / 2, QImage::Format_RGB32);
			image.fill(Qt::white);
			{
				QPainter painter(&image);
				renderer.render(&painter);
			}
			QVERIFY(!isBlack(image, 2, 2));
			QVERIFY(isBlack(image, image.width() - 3, image.height() - 3));
			QVERIFY(!isBlack(image, image.width() - 40, image.height() - 40));
		}

		void svgKeepsItsSizeInMillimeters()
		{
				//A 72 dpi SVG, as QET wrote before: 1020 pixels are
				//1020 / 72 inches.
			QBuffer svg;
			svg.open(QIODevice::WriteOnly);
			{
				QSvgGenerator generator;
				QetPrint::setUpSvg(generator, QSize(folio_w, folio_h));
				generator.setOutputDevice(&svg);
				QPainter painter(&generator);
				painter.drawPoint(0, 0);
			}
			const QRegularExpression width(
				QStringLiteral("width=\"([0-9.]+)mm\""));
			const QRegularExpressionMatch match =
				width.match(QString::fromUtf8(svg.data()));
			QVERIFY(match.hasMatch());
			QVERIFY(qAbs(match.captured(1).toDouble()
				     - folio_w * 25.4 / 72) < 0.5);
		}

		void svgTextKeepsItsSize_data()
		{
			QTest::addColumn<bool>("played");
				//ExportDialog::generateSvg() plays a picture of the
				//folio; --export-svg and the symbol editor draw on the
				//SVG.
			QTest::newRow("played") << true;
			QTest::newRow("drawn") << false;
		}

		void svgTextKeepsItsSize()
		{
			QFETCH(bool, played);
			QGraphicsScene scene;
			textScene(scene);
			const QRectF rect = scene.sceneRect();

			QImage screen(rect.size().toSize(), QImage::Format_RGB32);
			screen.fill(Qt::white);
			{
				QPainter painter(&screen);
				scene.render(&painter, rect, rect);
			}

			QBuffer svg;
			svg.open(QIODevice::WriteOnly);
			{
				QSvgGenerator generator;
				QetPrint::setUpSvg(generator, rect.size().toSize());
				generator.setOutputDevice(&svg);
				QPainter painter(&generator);
				if (played) {
					QPicture picture;
					{
						QPainter recorder(&picture);
						scene.render(&recorder, rect, rect);
					}
					picture.play(&painter);
				} else {
					scene.render(&painter, rect, rect);
				}
			}
			QSvgRenderer renderer(svg.data());
			QVERIFY(renderer.isValid());
			QImage image(screen.size(), QImage::Format_RGB32);
			image.fill(Qt::white);
			{
				QPainter painter(&image);
				renderer.render(&painter);
			}

				//At 0.75 of its size before #2215: 0.32 against 0.43
			const qreal expected = textToLine(screen);
			const qreal got = textToLine(image);
			QVERIFY2(qAbs(got - expected) < 0.05 * expected,
				 qPrintable(QStringLiteral("%1 on screen, %2 in SVG")
					    .arg(expected).arg(got)));
		}
};

	//Not QTEST_MAIN: it sets Qt::AA_Use96Dpi, which hides the screen's
	//resolution this test is about.
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	TestPrintDrawing test;
	return QTest::qExec(&test, argc, argv);
}
#include "tst_printdrawing.moc"
