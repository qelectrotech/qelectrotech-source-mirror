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
/*
	A symbol whose definition says it takes the color of its conductors
	is drawn in that color, in the element editor's own checkbox ("Draw
	this symbol in the color of its conductor"): as its definition says
	it otherwise when nothing is connected, or when the wires on it are
	of two colors, and as always for a symbol whose definition does not
	ask for it. Also when it is shown as a dot.
*/
#include "qetapptest.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"

#include <QImage>
#include <QPainter>

class tst_symbolconductorcolor : public QObject
{
	Q_OBJECT

	private:
		Diagram *m_diagram = nullptr;

			/// The definition of a symbol which draws a line above its
			/// two terminals, with @a kind_informations of its own
		static QString definition(const QString &kind_informations)
		{
			return QStringLiteral(
				R"(<definition type="element" link_type="simple" width="30" height="20" hotspot_x="15" hotspot_y="10">
<names><name lang="en">takes color</name></names>%1<description>
<line x1="5" y1="0" x2="25" y2="0" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="5" y="10" orientation="w" name="1"/>
<terminal x="25" y="10" orientation="e" name="2"/></description></definition>)")
				.arg(kind_informations);
		}

		Element *place(const QString &name, const QPointF &pos)
		{
			int state = 0;
			Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), m_diagram->project()),
				nullptr, &state);
			if (state || !element)
				return nullptr;
			m_diagram->addItem(element);
			element->setPos(pos);
			return element;
		}

			/// The terminal of @a element facing @a orientation
		static Terminal *facing(Element *element, Qet::Orientation orientation)
		{
			for (Terminal *terminal : element->terminals())
				if (terminal->orientation() == orientation)
					return terminal;
			return nullptr;
		}

			/// The wire between the two terminals, in @a color
		Conductor *wire(Terminal *first, Terminal *second, const QColor &color)
		{
			auto *conductor = new Conductor(first, second);
			ConductorProperties properties = conductor->properties();
			properties.color = color;
			conductor->setProperties(properties);
			m_diagram->addItem(conductor);
			return conductor;
		}

			/// Pixels black and magenta in the @p size square centred on
			/// @a at on the folio: the color the symbol is drawn in there
		QPair<int, int> ink(const QPointF &at, const QSize &size) const
		{
			const QRectF source(at.x() - size.width() / 2.0,
								at.y() - size.height() / 2.0,
								size.width(), size.height());
			QImage image(size, QImage::Format_ARGB32);
			image.fill(Qt::white);
			QPainter painter(&image);
			m_diagram->render(&painter, QRectF(image.rect()), source);
			painter.end();
			int black = 0, magenta = 0;
			for (int y = 0; y < image.height(); ++y)
				for (int x = 0; x < image.width(); ++x) {
					const QColor c = image.pixelColor(x, y);
						//A line of one pixel lands across two rows, so half
						//of its pixels are the line blended with the sheet:
						//magenta is told apart by its green, which the
						//blends keep low, and a gray line never has it
					if (c.red() > 120 && c.blue() > 120 && c.green() < 100)
						++magenta;
					else if (qGray(c.rgb()) < 100)
						++black;
				}
			return {black, magenta};
		}

			/// The line the symbol draws, 10 above its terminals
		QPointF lineOf(const Element *element) const
		{
			return element->mapToScene(QPointF(15, 0));
		}

	private slots:
		void initTestCase()
		{
			m_diagram = QetAppTest::diagram();
			QVERIFY(m_diagram);
			const QList<QPair<QString, QString>> definitions {
				//Asks for the color of its conductors
				{QStringLiteral("takesColor"), definition(QStringLiteral(
					"<kindInformations><kindInformation name=\"takes_conductor_color\">true</kindInformation></kindInformations>"))},
				//The same symbol, which does not ask for it
				{QStringLiteral("plainColor"), definition(QString())},
				//A T-junction which asks for it, to be shown as a dot
				{QStringLiteral("teeTakesColor"), QStringLiteral(
					R"(<definition type="element" link_type="terminal" width="10" height="20" hotspot_x="0" hotspot_y="10">
<names><name lang="en">tee takes color</name></names>
<kindInformations><kindInformation name="takes_conductor_color">true</kindInformation></kindInformations><description>
<line x1="0" y1="-10" x2="0" y2="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<line x1="0" y1="0" x2="10" y2="0" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="0" y="-10" orientation="n" name="1"/><terminal x="0" y="10" orientation="s" name="2"/>
<terminal x="10" y="0" orientation="e" name="3"/></description></definition>)")},
				//What the wire of the two symbols is drawn to, on the
				//same line as their terminals so the wires stay straight
				{QStringLiteral("plain"), QStringLiteral(
					R"(<definition type="element" link_type="simple" width="20" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">plain</name></names><description>
<terminal x="10" y="10" orientation="w" name="1"/></description></definition>)")}};
			for (const auto &d : definitions) {
				QDomDocument doc;
				doc.setContent(d.second);
				QVERIFY(m_diagram->project()->embeddedElementCollection()->addElementDefinition(
					QStringLiteral("import"), d.first, doc.documentElement()));
			}
		}

			//Without the checkbox the symbol keeps the colors of its
			//definition, whatever the wire is drawn in
		void plainSymbolKeepsItsColor()
		{
			Element *symbol = place(QStringLiteral("plainColor"), QPointF(100, 100));
			Element *other = place(QStringLiteral("plain"), QPointF(200, 100));
			QVERIFY(symbol && other);
			wire(facing(symbol, Qet::West), facing(other, Qet::West), Qt::magenta);
			const QPair<int, int> colors = ink(lineOf(symbol), QSize(24, 8));
			QVERIFY2(colors.first > 0, "the line of the symbol is not drawn");
			QCOMPARE(colors.second, 0);
		}

			//With it: black with nothing connected, the wire's color once
			//a wire of one color is on it
		void takesTheColorOfItsConductor()
		{
			Element *symbol = place(QStringLiteral("takesColor"), QPointF(100, 200));
			Element *other = place(QStringLiteral("plain"), QPointF(200, 200));
			QVERIFY(symbol && other);
			QVERIFY(symbol->takesConductorColor());
			QPair<int, int> colors = ink(lineOf(symbol), QSize(24, 8));
			QVERIFY2(colors.first > 0, "the line of the symbol is not drawn");
			QCOMPARE(colors.second, 0);

			wire(facing(symbol, Qet::West), facing(other, Qet::West), Qt::magenta);
			colors = ink(lineOf(symbol), QSize(24, 8));
			QVERIFY2(colors.second > 0, "the line of the symbol does not take the color of its wire");
			QCOMPARE(colors.first, 0);
		}

			//Wires of two colors leave the symbol with its own: there is
			//no color of its conductors to take
		void twoColorsKeepTheDefinition()
		{
			Element *symbol = place(QStringLiteral("takesColor"), QPointF(100, 300));
			Element *left = place(QStringLiteral("plain"), QPointF(200, 300));
			Element *right = place(QStringLiteral("plain"), QPointF(0, 300));
			QVERIFY(symbol && left && right);
			wire(facing(symbol, Qet::West), facing(left, Qet::West), Qt::magenta);
			wire(facing(symbol, Qet::East), facing(right, Qet::West), Qt::blue);
			const QPair<int, int> colors = ink(lineOf(symbol), QSize(24, 8));
			QVERIFY2(colors.first > 0, "the line of the symbol is not drawn");
			QCOMPARE(colors.second, 0);
		}

			//Shown as a dot, the lines and the dot are drawn in that color
			//too: the symbol's own drawing is not used then
		void dotTakesTheColorOfItsConductor()
		{
			Element *tee = place(QStringLiteral("teeTakesColor"), QPointF(400, 100));
			Element *other = place(QStringLiteral("plain"), QPointF(500, 100));
			QVERIFY(tee && other);
			wire(facing(tee, Qet::East), facing(other, Qet::West), Qt::magenta);
			tee->setShownAsDot(true);

				//Around the point where the three lines meet: the dot and
				//the lines of the symbol, no wire of its own
			const QPair<int, int> colors = ink(tee->mapToScene(QPointF(1, 1)), QSize(8, 8));
			QVERIFY2(colors.second > 0, "the dot of the symbol does not take the color of its wire");
			QCOMPARE(colors.first, 0);
		}
};

QET_APP_TEST_MAIN(tst_symbolconductorcolor)
#include "tst_symbolconductorcolor.moc"
