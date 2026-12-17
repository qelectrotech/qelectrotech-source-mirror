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
	A conductor between two terminals on the same point, as when two
	symbols are placed against each other: it connects them but is not
	drawn, and a click there goes to the symbols. Its path was the two
	terminals' stubs, drawn over both symbols.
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

class tst_touchingconductor : public QObject
{
	Q_OBJECT

	private:
		Diagram *m_diagram = nullptr;

		Element *placeSymbol(const QString &name, const QPointF &pos, const QString &xml)
		{
			QDomDocument definition;
			if (!definition.setContent(xml))
				return nullptr;
			auto *collection = m_diagram->project()->embeddedElementCollection();
			if (!collection->addElementDefinition(QStringLiteral("import"), name, definition.documentElement()))
				return nullptr;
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

		Element *symbol(const QString &name, int x, const QString &facing, const QPointF &pos, int y = 0)
		{
			return placeSymbol(name, pos, QStringLiteral(
				R"(<definition type="element" link_type="simple" width="20" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">%1</name></names>
<description><line x1="0" y1="0" x2="%2" y2="%3" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="%2" y="%3" orientation="%4"/></description></definition>)")
					.arg(name).arg(x).arg(y).arg(facing));
		}

			/// Magenta pixels when the scene's @p rect is drawn (not blue:
			/// the terminals' own colour)
		int magentaIn(const QRectF &rect)
		{
			QImage image(QSize(300, 100), QImage::Format_ARGB32);
			image.fill(Qt::white);
			QPainter painter(&image);
			m_diagram->render(&painter, QRectF(image.rect()), rect);
			painter.end();
			int magenta = 0;
			for (int y = 0; y < image.height(); ++y)
				for (int x = 0; x < image.width(); ++x) {
					const QColor c = image.pixelColor(x, y);
					if (c.red() > 200 && c.blue() > 200 && c.green() < 80)
						++magenta;
				}
			return magenta;
		}

			/// A magenta conductor from @p a's terminal to @p b's
		Conductor *join(Element *a, Element *b)
		{
			auto *conductor = new Conductor(a->terminals().first(), b->terminals().first());
			ConductorProperties properties = conductor->properties();
			properties.color = Qt::magenta;
			properties.cond_size = 2;
			conductor->setProperties(properties);
			m_diagram->addItem(conductor);
			return conductor;
		}

	private slots:
		void initTestCase()
		{
			m_diagram = QetAppTest::diagram();
			QVERIFY(m_diagram);
		}

			//Against each other: connected, not drawn, not clicked
		void touchingIsNotDrawn()
		{
			Element *a = symbol(QStringLiteral("left"), 10, QStringLiteral("e"), QPointF(100, 100));
			Element *b = symbol(QStringLiteral("right"), -10, QStringLiteral("w"), QPointF(120, 100));
			QVERIFY(a && b);
			Conductor *conductor = join(a, b);
			QVERIFY(conductor->endsTouch());
			QVERIFY(a->terminals().first()->conductors().contains(conductor));
			QVERIFY(conductor->shape().isEmpty());
			QCOMPARE(magentaIn(QRectF(80, 90, 60, 20)), 0);
			for (QGraphicsItem *item : m_diagram->items(QPointF(115, 100)))
				QVERIFY(item != conductor);
			delete conductor;
			delete a;
			delete b;
		}

			//Apart: drawn as before
		void apartIsDrawn()
		{
			Element *a = symbol(QStringLiteral("left2"), 10, QStringLiteral("e"), QPointF(100, 200));
			Element *b = symbol(QStringLiteral("right2"), -10, QStringLiteral("w"), QPointF(160, 200));
			QVERIFY(a && b);
			Conductor *conductor = join(a, b);
			QVERIFY(!conductor->endsTouch());
			QVERIFY(!conductor->shape().isEmpty());
			QVERIFY(magentaIn(QRectF(80, 190, 120, 20)) > 0);
			delete conductor;
			delete a;
			delete b;
		}

		void closeFacingTerminalsDoNotOvershoot_data()
		{
			QTest::addColumn<bool>("vertical");
			QTest::addColumn<bool>("reverse");
			QTest::addColumn<int>("spacing");
			QTest::newRow("down") << true << false << 20;
			QTest::newRow("up") << true << true << 20;
			QTest::newRow("right") << false << false << 20;
			QTest::newRow("left") << false << true << 20;
			QTest::newRow("overlap-down") << true << false << 10;
			QTest::newRow("overlap-up") << true << true << 10;
			QTest::newRow("overlap-right") << false << false << 10;
			QTest::newRow("overlap-left") << false << true << 10;
		}

		void closeFacingTerminalsDoNotOvershoot()
		{
			QFETCH(bool, vertical);
			QFETCH(bool, reverse);
			QFETCH(int, spacing);
			const QString tag = QString::fromLatin1(QTest::currentDataTag());
			constexpr int jumpDockOffset = 7;
			const QPointF origin(100, 100);
			const QPoint axis = vertical ? QPoint(0, 1) : QPoint(1, 0);
			const QPoint offset = axis * jumpDockOffset;
			Element *a = symbol(tag + QStringLiteral("_first"), offset.x(),
				vertical ? QStringLiteral("s") : QStringLiteral("e"),
				origin, offset.y());
			Element *b = symbol(tag + QStringLiteral("_last"), -offset.x(),
				vertical ? QStringLiteral("n") : QStringLiteral("w"),
				origin + axis * spacing, -offset.y());
			QVERIFY(a && b);
			if (reverse)
				qSwap(a, b);
			const QPointF first = a->terminals().first()->dockConductor();
			const QPointF last = b->terminals().first()->dockConductor();
			Conductor *conductor = join(a, b);
			const QPainterPath path = conductor->path();
			QVERIFY(path.elementCount() >= 2);
			const QPointF start = path.elementAt(0);
			QCOMPARE(conductor->mapToScene(start), first);
			QCOMPARE(conductor->mapToScene(path.currentPosition()), last);
			const QPointF direction = last - first;
			QPointF previous = start;
			for (int i = 1; i < path.elementCount(); ++i) {
				const QPointF next = path.elementAt(i);
				const QPointF step = next - previous;
				QVERIFY(QPointF::dotProduct(step, direction) > 0);
				QCOMPARE(direction.x() == 0 ? step.x() : step.y(), 0.0);
				previous = next;
			}
			delete conductor;
			delete a;
			delete b;
		}

		void outwardFacingTerminalsStillRouteOutward()
		{
			Element *a = symbol(QStringLiteral("out_top"), 0,
				QStringLiteral("n"), QPointF(100, 100), -7);
			Element *b = symbol(QStringLiteral("out_bottom"), 0,
				QStringLiteral("s"), QPointF(100, 110), 7);
			QVERIFY(a && b);
			Conductor *conductor = join(a, b);
			const QPainterPath path = conductor->path();
			QVERIFY(path.elementCount() >= 2);
			QVERIFY(path.elementAt(1).y < path.elementAt(0).y);
			QVERIFY(path.elementAt(path.elementCount() - 2).y >
				path.currentPosition().y());
			delete conductor;
			delete a;
			delete b;
		}

		void automaticWiringChoosesAdjacentJumps()
		{
			const auto makeJump = [this](const QString &name, int y) {
				return placeSymbol(name, QPointF(200, y), QStringLiteral(R"(
<definition type="element" link_type="simple" width="20" height="30" hotspot_x="10" hotspot_y="15">
<names><name lang="en">%1</name></names>
<description><arc x="-3" y="-3" width="6" height="6" start="270" angle="180" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="0" y="-7" orientation="n"/><terminal x="0" y="7" orientation="s"/>
</description></definition>)").arg(name));
			};
			Element *top = makeJump(QStringLiteral("jump_top"), 100);
			Element *middle = makeJump(QStringLiteral("jump_middle"), 110);
			Element *bottom = makeJump(QStringLiteral("jump_bottom"), 120);
			QVERIFY(top && middle && bottom);
			const auto pairs = middle->AlignedFreeTerminals();
			QCOMPARE(pairs.size(), 2);
			for (const auto &pair : pairs) {
				const bool north = pair.first->orientation() == Qet::North;
				QCOMPARE(pair.second->parentElement(), north ? top : bottom);
				QCOMPARE(pair.second->alignedWithTerminal(), pair.first);
			}
			delete bottom;
			delete middle;
			delete top;
		}
};

QET_APP_TEST_MAIN(tst_touchingconductor)
#include "tst_touchingconductor.moc"
