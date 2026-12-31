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
#include "qetapptest.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "diagramevent/diagrameventaddelement.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "utils/qetsettings.h"

#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QUndoStack>

/**
	A symbol and a wire that meet: the symbol being placed turns to the
	wire under it, and a wire drawn over a symbol is cut by it.
*/
class tst_symbolonwire : public QObject
{
	Q_OBJECT

	Diagram *m_diagram = nullptr;
	QETProject *m_project = nullptr;
	qreal m_y = 0;

	ElementsLocation location(const QString &name) const
	{
		return ElementsLocation(
			QStringLiteral("embed://import/%1.elmt").arg(name), m_project);
	}

	bool add(const QString &name, const QString &terminals)
	{
		QDomDocument doc;
		doc.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" width="80" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">%1</name></names><description>
<rect x="-5" y="-5" width="10" height="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>%2
</description></definition>)").arg(name, terminals));
		return m_project->embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"), name, doc.documentElement());
	}

	static QString pin(int x, int y, const char *way)
	{
		return QStringLiteral(R"(<terminal x="%1" y="%2" orientation="%3" name=""/>)")
				.arg(x).arg(y).arg(QLatin1String(way));
	}

	Element *put(const QString &name, const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			location(name), nullptr, &state);
		if (state || !element) return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		/// The wire from the right pin of @p left to the left of @p right
	Conductor *wire(Element *left, Element *right)
	{
		auto *c = new Conductor(left->terminals().at(1),
								right->terminals().at(0));
		m_diagram->addItem(c);
		return c;
	}

		/// Draw a wire with the mouse, from pin to pin
	void draw(Terminal *from, Terminal *to)
	{
		QGraphicsSceneMouseEvent press(QEvent::GraphicsSceneMousePress);
		press.setButton(Qt::LeftButton);
		press.setScenePos(from->dockConductor());
		m_diagram->sendEvent(from, &press);
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setScenePos(to->dockConductor());
		m_diagram->sendEvent(from, &release);
	}

		/// What a pin is wired to
	static QList<Terminal *> across(Terminal *pin)
	{
		QList<Terminal *> ends;
		for (const Conductor *c : pin->conductors())
			ends << (c->terminal1 == pin ? c->terminal2 : c->terminal1);
		return ends;
	}

		/// The placing tool in the hand of the user
	struct Hand
	{
		ElementsLocation symbol;
		DiagramEventAddElement tool;

		Hand(const ElementsLocation &location, Diagram *diagram) :
			symbol(location), tool(symbol, diagram) {}

		qreal rotation() const
		{return tool.pendingElement()->rotation();}
		void space()
		{
			QKeyEvent event(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
			tool.keyPressEvent(&event);
		}
		qreal move(const QPointF &pos)
		{
			QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMouseMove);
			event.setScenePos(pos);
			tool.mouseMoveEvent(&event);
			return rotation();
		}
		void click(const QPointF &pos)
		{
			move(pos);
			QGraphicsSceneMouseEvent press(QEvent::GraphicsSceneMousePress);
			press.setButton(Qt::LeftButton);
			press.setScenePos(pos);
			tool.mousePressEvent(&press);
			QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
			release.setButton(Qt::LeftButton);
			release.setScenePos(pos);
			tool.mouseReleaseEvent(&release);
		}
	};

private slots:
	void initTestCase()
	{
		m_diagram = QetAppTest::diagram();
		QVERIFY(m_diagram);
		m_project = m_diagram->project();
		QVERIFY(add(QStringLiteral("lying"), pin(-10, 0, "w") + pin(10, 0, "e")));
		QVERIFY(add(QStringLiteral("upright"), pin(0, -10, "n") + pin(0, 10, "s")));
		QVERIFY(add(QStringLiteral("breaker"),
					pin(0, -10, "n") + pin(20, -10, "n") + pin(40, -10, "n")
					+ pin(0, 10, "s") + pin(20, 10, "s") + pin(40, 10, "s")));
		QVERIFY(add(QStringLiteral("end"), pin(0, 10, "s")));
		m_project->setAutoBreakConductor(true);
		m_project->setAutoConductor(false);
	}

	void init()
	{
		m_y += 150;
		QetSettings::setSymbolTurnsToWire(true);
		QetSettings::setDrawnWireCutBySymbols(true);
		m_project->setAutoBreakConductor(true);
	}

	void cleanup()
	{
		QetSettings::setSymbolTurnsToWire(false);
		QetSettings::setDrawnWireCutBySymbols(false);
	}

	void offItStaysAsItIs()
	{
		QetSettings::setSymbolTurnsToWire(false);
		wire(put(QStringLiteral("lying"), {100, m_y}),
			 put(QStringLiteral("lying"), {500, m_y}));
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 0.0);
	}

		/// It turns on the wire, back off it, and once placed the wire
		/// goes to both its pins, in one undo step
	void itTurnsToAHorizontalWire()
	{
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		Element *right = put(QStringLiteral("lying"), {500, m_y});
		Conductor *whole = wire(left, right);
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y + 50}), 0.0);
		QCOMPARE(hand.move({300, m_y}), 90.0);
		QCOMPARE(hand.move({320, m_y}), 90.0);
		QCOMPARE(hand.move({320, m_y + 50}), 0.0);

		const int steps = m_diagram->undoStack().index();
		hand.click({300, m_y});
		QCOMPARE(m_diagram->undoStack().index(), steps + 1);
		QCOMPARE(left->terminals().at(1)->conductors().size(), 1);
		QCOMPARE(right->terminals().at(0)->conductors().size(), 1);
		Conductor *first = left->terminals().at(1)->conductors().first();
		Conductor *second = right->terminals().at(0)->conductors().first();
		QVERIFY(first != second);
		const auto middle = [](Conductor *c, Element *end) {
			return c->terminal1->parentElement() == end
					? c->terminal2->parentElement()
					: c->terminal1->parentElement();
		};
		QCOMPARE(middle(first, left), middle(second, right));
		QCOMPARE(middle(first, left)->rotation(), 90.0);
		m_diagram->undoStack().undo();
		QCOMPARE(left->terminals().at(1)->conductors(),
				 QList<Conductor *>{whole});
	}

		/// Space on the wire has the last word, until the symbol leaves it
	void spaceHasTheLastWord()
	{
		wire(put(QStringLiteral("lying"), {100, m_y}),
			 put(QStringLiteral("lying"), {500, m_y}));
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 90.0);
		hand.space();
		QCOMPARE(hand.rotation(), 180.0);
		QCOMPARE(hand.move({320, m_y}), 180.0);
		QCOMPARE(hand.move({320, m_y + 50}), 180.0);
		QCOMPARE(hand.move({320, m_y}), 270.0);
	}

		/// One turned by hand goes back to how it was drawn, not to
		/// upside down; one that fits as it stands is left alone
	void aTurnedOneStandsUp()
	{
		Element *top = put(QStringLiteral("upright"), {200, m_y});
		Element *bottom = put(QStringLiteral("upright"), {200, m_y + 100});
		wire(top, bottom);
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({200, m_y + 50}), 0.0);
		hand.move({600, m_y + 50});
		hand.space();
		QCOMPARE(hand.rotation(), 90.0);
		QCOMPARE(hand.move({200, m_y + 50}), 0.0);
		QCOMPARE(hand.move({600, m_y + 50}), 90.0);
	}

	void aSymbolWithOnePinDoesNotTurn()
	{
		wire(put(QStringLiteral("lying"), {100, m_y}),
			 put(QStringLiteral("lying"), {500, m_y}));
		Hand hand(location(QStringLiteral("end")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 0.0);
	}

		/// Three poles on three wires: the poles are not taken for the
		/// two sides of the symbol
	void threePolesTurnTogether()
	{
		QList<Element *> lefts;
		for (int i = 0 ; i < 3 ; ++i) {
			lefts << put(QStringLiteral("lying"), {100, m_y + 20 * i});
			wire(lefts.last(), put(QStringLiteral("lying"), {500, m_y + 20 * i}));
		}
		Hand hand(location(QStringLiteral("breaker")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 90.0);
		hand.click({300, m_y});
		QSet<Element *> reached;
		for (Element *left : std::as_const(lefts)) {
			const auto wires = left->terminals().at(1)->conductors();
			QCOMPARE(wires.size(), 1);
			reached << (wires.first()->terminal1->parentElement() == left
						? wires.first()->terminal2
						: wires.first()->terminal1)->parentElement();
		}
		QCOMPARE(reached.size(), 1);
	}

		/// Off, or in a project that cuts no wires, it runs past
	void offTheWireRunsPast()
	{
		for (const bool setting : {true, false}) {
			QetSettings::setDrawnWireCutBySymbols(setting);
			m_project->setAutoBreakConductor(!setting);
			Element *left = put(QStringLiteral("lying"), {100, m_y});
			Element *middle = put(QStringLiteral("lying"), {300, m_y});
			Element *right = put(QStringLiteral("lying"), {500, m_y});
			draw(left->terminals().at(1), right->terminals().at(0));
			QCOMPARE(across(left->terminals().at(1)),
					 QList<Terminal *>{right->terminals().at(0)});
			QVERIFY(middle->terminals().at(0)->conductors().isEmpty());
			m_y += 50;
		}
	}

		/// Two symbols on the way: three wires, one undo step
	void aDrawnWireIsCutByTheSymbolsUnderIt()
	{
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		Element *one = put(QStringLiteral("lying"), {200, m_y});
		Element *two = put(QStringLiteral("lying"), {350, m_y});
		Element *right = put(QStringLiteral("lying"), {500, m_y});
		const auto pin = [](Element *e, int i) {return e->terminals().at(i);};
		const auto before = m_diagram->conductors();
		const int steps = m_diagram->undoStack().index();
			//From the right to the left: the way it is drawn is no matter
		draw(pin(right, 0), pin(left, 1));
		QCOMPARE(m_diagram->undoStack().index(), steps + 1);
		QCOMPARE(across(pin(left, 1)), QList<Terminal *>{pin(one, 0)});
		QCOMPARE(across(pin(one, 1)), QList<Terminal *>{pin(two, 0)});
		QCOMPARE(across(pin(two, 1)), QList<Terminal *>{pin(right, 0)});
		QCOMPARE(m_diagram->conductors().size(), before.size() + 3);
		m_diagram->undoStack().undo();
		QCOMPARE(m_diagram->conductors().size(), before.size());
		QVERIFY(pin(one, 0)->conductors().isEmpty());
		m_diagram->undoStack().redo();
		QCOMPARE(across(pin(one, 1)), QList<Terminal *>{pin(two, 0)});
		QCOMPARE(m_diagram->conductors().size(), before.size() + 3);
	}

		/// A device already wired is left as it is, and so is another
		/// wire over the same symbol
	void whatIsWiredStays()
	{
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		Element *middle = put(QStringLiteral("lying"), {300, m_y});
		Element *right = put(QStringLiteral("lying"), {500, m_y});
		Element *load = put(QStringLiteral("end"), {310, m_y - 60});
		auto *c = new Conductor(load->terminals().first(),
								middle->terminals().at(1));
		m_diagram->addItem(c);
		draw(left->terminals().at(1), right->terminals().at(0));
		QCOMPARE(across(left->terminals().at(1)),
				 QList<Terminal *>{right->terminals().at(0)});
		QCOMPARE(middle->terminals().at(1)->conductors(), QList<Conductor *>{c});

		m_y += 50;
		Element *a = put(QStringLiteral("lying"), {100, m_y});
		Element *b = put(QStringLiteral("lying"), {500, m_y});
		Conductor *old = wire(a, b);
		Element *from = put(QStringLiteral("lying"), {150, m_y});
		Element *under = put(QStringLiteral("lying"), {300, m_y});
		Element *to = put(QStringLiteral("lying"), {450, m_y});
		draw(from->terminals().at(1), to->terminals().at(0));
		QCOMPARE(across(from->terminals().at(1)),
				 QList<Terminal *>{under->terminals().at(0)});
		QVERIFY(a->terminals().at(1)->conductors().contains(old));
	}

		/// A wire across a symbol, not along its pins, is not cut
	void aWireAcrossIsNotCut()
	{
		Element *top = put(QStringLiteral("upright"), {300, m_y});
		Element *middle = put(QStringLiteral("lying"), {300, m_y + 50});
		Element *bottom = put(QStringLiteral("upright"), {300, m_y + 100});
		draw(top->terminals().at(1), bottom->terminals().at(0));
		QCOMPARE(across(top->terminals().at(1)),
				 QList<Terminal *>{bottom->terminals().at(0)});
		QVERIFY(middle->terminals().at(0)->conductors().isEmpty());
	}
};

QET_APP_TEST_MAIN(tst_symbolonwire)
#include "tst_symbolonwire.moc"
