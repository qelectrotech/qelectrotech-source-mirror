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
#include "autoconnect.h"
#include "diagram.h"
#include "diagramevent/diagrameventaddelement.h"
#include "factory/elementfactory.h"
#include "conductorautonumerotation.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "utils/qetsettings.h"
#include "wiringrules.h"

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>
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

	bool add(const QString &name, const QString &terminals,
			 const char *type = "simple")
	{
		QDomDocument doc;
		doc.setContent(QStringLiteral(
			R"(<definition type="element" link_type="%3" width="80" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">%1</name></names><description>
<rect x="-5" y="-5" width="10" height="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>%2
</description></definition>)").arg(name, terminals, QLatin1String(type)));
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

		/// Wires number themselves: W1, W2, ...
	void number()
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), QStringLiteral("W"));
		rule.addValue(QStringLiteral("unit"), 1, 1, 1);
		m_project->addConductorAutoNum(QStringLiteral("wires"), rule);
		m_project->setCurrentConductorAutoNum(QStringLiteral("wires"));
		m_diagram->setConductorsAutonumName(QStringLiteral("wires"));
	}

		/// A wire already there with the number @p text, left pin to right
	Conductor *numbered(Element *left, Element *right, const QString &text)
	{
		Conductor *c = wire(left, right);
		ConductorProperties properties = c->properties();
		properties.text = text;
		c->setProperties(properties);
		return c;
	}

	static QString text(Terminal *pin)
	{
		return pin->conductors().isEmpty()
				? QString() : pin->conductors().first()->properties().text;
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
		QVERIFY(add(QStringLiteral("block"), pin(-10, 0, "w") + pin(10, 0, "e")
					+ pin(0, 10, "s"), "terminal"));
		QVERIFY(add(QStringLiteral("valve"),
					pin(-10, 0, "w").replace(QLatin1String("name=\"\""), QLatin1String("name=\"\" medium=\"pipe\""))
					+ pin(10, 0, "e").replace(QLatin1String("name=\"\""), QLatin1String("name=\"\" medium=\"pipe\""))));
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
		QetSettings::setSplitWireNumbers(QetSettings::SplitWireNumbers::Keep);
		m_project->setAutoConductor(false);
		m_project->setLiveAutoConnect(false);
		m_project->setWiringRules(WiringRules::Settings());
		m_project->setCurrentConductorAutoNum(QString());
		m_diagram->setConductorsAutonumName(QString());
	}

	void offItStaysAsItIs()
	{
		QetSettings::setSymbolTurnsToWire(false);
		wire(put(QStringLiteral("lying"), {100, m_y}),
			 put(QStringLiteral("lying"), {500, m_y}));
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 0.0);
	}

		/// A wire the symbol will not be joined to does not turn it
	void itTurnsOnlyToAWireItIsJoinedTo()
	{
		m_project->setAutoBreakConductor(false);
		Conductor *c = wire(put(QStringLiteral("lying"), {100, m_y}),
							put(QStringLiteral("lying"), {500, m_y}));
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 0.0);
		m_project->setLiveAutoConnect(true);
		QCOMPARE(hand.move({320, m_y}), 0.0);
		c->setAutomatic(true);
		QCOMPARE(hand.move({300, m_y}), 90.0);
	}

		/// Dragged to place a row, it stands as the user chose
	void aRowIsPlacedAsChosen()
	{
		m_project->setAutoConductor(true);
		AutoConnect::setDragPlacesWithAutoConductor(true);
		wire(put(QStringLiteral("lying"), {100, m_y}),
			 put(QStringLiteral("lying"), {500, m_y}));
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 90.0);
		QGraphicsSceneMouseEvent press(QEvent::GraphicsSceneMousePress);
		press.setButton(Qt::LeftButton);
		press.setScenePos({300, m_y});
		hand.tool.mousePressEvent(&press);
		QGraphicsSceneMouseEvent drag(QEvent::GraphicsSceneMouseMove);
		drag.setButtons(Qt::LeftButton);
		drag.setScenePos({360, m_y});
		hand.tool.mouseMoveEvent(&drag);
		const qreal dragged = hand.rotation();
		AutoConnect::setDragPlacesWithAutoConductor(false);
		QCOMPARE(dragged, 0.0);
	}

		/// Where only the turned symbol finds places along the drag, it
		/// stays turned: one on each of three automatic wires
	void aRowOnWiresStaysTurned()
	{
		m_project->setLiveAutoConnect(true);
		QList<QPointer<Element>> lefts;
		for (int i = 0 ; i < 3 ; ++i) {
			lefts << put(QStringLiteral("lying"), {100, m_y + 40 * i});
			wire(lefts.last(), put(QStringLiteral("lying"), {500, m_y + 40 * i}))
					->setAutomatic(true);
		}
		const auto before = m_diagram->elements();
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 90.0);
		QGraphicsSceneMouseEvent press(QEvent::GraphicsSceneMousePress);
		press.setButton(Qt::LeftButton);
		press.setScenePos({300, m_y});
		hand.tool.mousePressEvent(&press);
		QGraphicsSceneMouseEvent drag(QEvent::GraphicsSceneMouseMove);
		drag.setButtons(Qt::LeftButton);
		drag.setScenePos({300, m_y + 80});
		hand.tool.mouseMoveEvent(&drag);
		QCOMPARE(hand.rotation(), 90.0);
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setScenePos({300, m_y + 80});
		hand.tool.mouseReleaseEvent(&release);
			//The one in the hand and three placed
		QCOMPARE(m_diagram->elements().size(), before.size() + 4);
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

		/// One wire on each terminal is room enough: the wire drawn is not
		/// one more
	void oneWireOnEachTerminal()
	{
		WiringRules::Settings rules;
		rules.own = true;
		rules.max_wires = 1;
		m_project->setWiringRules(rules);
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		Element *middle = put(QStringLiteral("lying"), {300, m_y});
		Element *right = put(QStringLiteral("lying"), {500, m_y});
		QCOMPARE(left->terminals().at(1)->wireLimit(), 1);
		draw(left->terminals().at(1), right->terminals().at(0));
		QCOMPARE(across(left->terminals().at(1)),
				 QList<Terminal *>{middle->terminals().at(0)});
		QCOMPARE(across(middle->terminals().at(1)),
				 QList<Terminal *>{right->terminals().at(0)});
	}

		/// A pipe goes through a valve: a nozzle has room for one pipe
	void aPipeIsCutByAValve()
	{
		Element *left = put(QStringLiteral("valve"), {100, m_y});
		Element *middle = put(QStringLiteral("valve"), {300, m_y});
		Element *right = put(QStringLiteral("valve"), {500, m_y});
		draw(left->terminals().at(1), right->terminals().at(0));
		QCOMPARE(across(left->terminals().at(1)),
				 QList<Terminal *>{middle->terminals().at(0)});
		QCOMPARE(across(middle->terminals().at(1)),
				 QList<Terminal *>{right->terminals().at(0)});
	}

		/// Through the first pole of a breaker to a load beside it: out at
		/// the pin under the one it went in at
	void theWireLeavesAtItsOwnPole()
	{
		Element *top = put(QStringLiteral("end"), {300, m_y});
		Element *breaker = put(QStringLiteral("breaker"), {300, m_y + 50});
		Element *load = put(QStringLiteral("upright"), {360, m_y + 120});
		draw(top->terminals().first(), load->terminals().at(0));
		Terminal *in = across(top->terminals().first()).value(0);
		Terminal *out = across(load->terminals().at(0)).value(0);
		QVERIFY(in && out);
		QCOMPARE(in->parentElement(), breaker);
		QCOMPARE(out->parentElement(), breaker);
		QCOMPARE(in->dockConductor().x(), 300.0);
		QCOMPARE(out->dockConductor().x(), 300.0);
	}

		/// Between two numbered circuits each side takes its own number,
		/// with no question, and the circuits keep theirs
	void twoCircuitsKeepTheirNumbers()
	{
		number();
		QetSettings::setSplitWireNumbers(
					QetSettings::SplitWireNumbers::FirstKeeps);
		const auto lying = [this](int x) {
			return put(QStringLiteral("lying"), {qreal(x), m_y});
		};
		Element *left = lying(200), *middle = lying(300), *right = lying(400);
		Conductor *five = numbered(lying(100), left, QStringLiteral("5"));
		Conductor *six = numbered(right, lying(500), QStringLiteral("6"));
		bool asked = false;
		QTimer closer;
		connect(&closer, &QTimer::timeout, this, [&asked]() {
			if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
				asked = true;
				d->reject();
			}
		});
		closer.start(20);
		draw(left->terminals().at(0), right->terminals().at(1));
		QVERIFY(!asked);
		QCOMPARE(five->properties().text, QStringLiteral("5"));
		QCOMPARE(six->properties().text, QStringLiteral("6"));
		QCOMPARE(text(middle->terminals().at(0)), QStringLiteral("5"));
		QCOMPARE(text(middle->terminals().at(1)), QStringLiteral("6"));
	}

		/// The circuit already there keeps its number whichever side it is
		/// on; only the new side gets one
	void theCircuitThereKeepsItsNumber()
	{
		using Numbers = QetSettings::SplitWireNumbers;
		for (const auto numbers : {Numbers::FirstKeeps, Numbers::SecondKeeps,
								   Numbers::BothNew})
		for (const bool on_the_right : {true, false})
		{
			number();
			QetSettings::setSplitWireNumbers(numbers);
			const auto lying = [this](int x) {
				return put(QStringLiteral("lying"), {qreal(x), m_y});
			};
			Element *left = lying(200), *middle = lying(300), *right = lying(400);
			Conductor *five = on_the_right
					? numbered(right, lying(500), QStringLiteral("5"))
					: numbered(lying(100), left, QStringLiteral("5"));
			if (on_the_right)
				draw(right->terminals().at(1), left->terminals().at(1));
			else
				draw(left->terminals().at(0), right->terminals().at(0));
			QCOMPARE(five->properties().text, QStringLiteral("5"));
			QCOMPARE(text(middle->terminals().at(on_the_right ? 1 : 0)),
					 QStringLiteral("5"));
			QCOMPARE(text(middle->terminals().at(on_the_right ? 0 : 1)),
					 QStringLiteral("W1"));
			m_y += 40;
		}
	}

		/// The numbers run on along the wire, whichever symbol was placed
		/// first and whichever way it is drawn
	void theNumbersRunAlongTheWire()
	{
		QetSettings::setSplitWireNumbers(
					QetSettings::SplitWireNumbers::FirstKeeps);
		for (const bool backwards : {false, true})
		{
			number();
			Element *left = put(QStringLiteral("lying"), {100, m_y});
			Element *one = put(QStringLiteral("lying"), {200, m_y});
			Element *two = put(QStringLiteral("lying"), {350, m_y});
			Element *right = put(QStringLiteral("lying"), {500, m_y});
			Terminal *from = left->terminals().at(1);
			Terminal *to = right->terminals().at(0);
			backwards ? draw(to, from) : draw(from, to);
			QCOMPARE(text(from), QStringLiteral("W1"));
			QCOMPARE(text(one->terminals().at(1)), QStringLiteral("W2"));
			QCOMPARE(text(two->terminals().at(1)), QStringLiteral("W3"));
			m_y += 40;
		}
	}

		/// "Both new" gives both sides a new number, as its window shows;
		/// a circuit it did not ask about keeps its own
	void bothNewIsWhatTheWindowSays()
	{
		const auto answer = [this](Terminal *from, Terminal *to) {
			bool given = false;
			QTimer timer;
			connect(&timer, &QTimer::timeout, this, [&given]() {
				auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				if (!d) return;
				for (auto *button : d->findChildren<QRadioButton *>())
					if (button->text().contains(QLatin1String("new"), Qt::CaseInsensitive)) {
						button->setChecked(true);
						given = true;
					}
				given ? d->accept() : d->reject();
			});
			timer.start(20);
			draw(from, to);
			return given;
		};
		const auto lying = [this](int x) {
			return put(QStringLiteral("lying"), {qreal(x), m_y});
		};
		number();
		QetSettings::setSplitWireNumbers(QetSettings::SplitWireNumbers::Ask);
		Element *left = lying(100);
		lying(200);
		Element *right = lying(300);
		QVERIFY(answer(left->terminals().at(1), right->terminals().at(0)));
		QCOMPARE(text(left->terminals().at(1)), QStringLiteral("W2"));
		QCOMPARE(text(right->terminals().at(0)), QStringLiteral("W3"));

		m_y += 40;
		number();
		left = lying(200);
		Element *one = lying(300), *two = lying(400);
		right = lying(500);
		Conductor *five = numbered(lying(100), left, QStringLiteral("5"));
		Conductor *six = numbered(right, lying(600), QStringLiteral("6"));
		QVERIFY(answer(left->terminals().at(0), right->terminals().at(1)));
		QCOMPARE(six->properties().text, QStringLiteral("6"));
		QCOMPARE(text(two->terminals().at(1)), QStringLiteral("6"));
		QCOMPARE(five->properties().text, text(one->terminals().at(0)));
		QVERIFY(five->properties().text != QStringLiteral("5"));
		QVERIFY(text(one->terminals().at(1)) != five->properties().text);
	}

		/// Over a terminal block that joins two circuits, then over a
		/// contact: the number chosen is on all its wires
	void theNumberChosenIsOnAllTheWires()
	{
		const auto lying = [this](int x) {
			return put(QStringLiteral("lying"), {qreal(x), m_y});
		};
		Element *left = lying(200);
		numbered(lying(100), left, QStringLiteral("5"));
		Element *block = put(QStringLiteral("block"), {300, m_y});
		Element *contact = lying(400), *right = lying(500);
		Element *load = put(QStringLiteral("upright"), {300, m_y + 60});
		Conductor *six = new Conductor(block->terminals().at(2),
									   load->terminals().at(0));
		m_diagram->addItem(six);
		ConductorProperties properties = six->properties();
		properties.text = QStringLiteral("6");
		six->setProperties(properties);
		bool asked = false;
		QTimer timer;
		connect(&timer, &QTimer::timeout, this, [&asked]() {
			auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			if (!d) return;
			asked = true;
			if (auto *button = d->findChildren<QRadioButton *>().value(0))
				button->click();
			if (auto *box = d->findChild<QDialogButtonBox *>())
				if (auto *ok = box->button(QDialogButtonBox::Ok)) ok->click();
			if (d->isVisible()) d->reject();
		});
		timer.start(20);
		draw(left->terminals().at(0), right->terminals().at(0));
		QVERIFY(asked);
		const QString chosen = six->properties().text;
		QCOMPARE(text(left->terminals().at(0)), chosen);
		QCOMPARE(text(block->terminals().at(0)), chosen);
		QCOMPARE(text(block->terminals().at(1)), chosen);
		QCOMPARE(text(contact->terminals().at(0)), chosen);
	}

		/// What a function separated terminal at the far end lets through
		/// reaches the piece that ends there
	void aSeparatedTerminalGivesItsVoltage()
	{
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		Element *middle = put(QStringLiteral("lying"), {200, m_y});
		Element *block = put(QStringLiteral("block"), {300, m_y});
		DiagramContext info = block->elementInformations();
		info.addValue(QStringLiteral("potential_isolating"), true);
		block->setElementInformations(info);
		Element *load = put(QStringLiteral("lying"), {400, m_y});
		Conductor *live = wire(block, load);
		ConductorProperties properties = live->properties();
		properties.m_tension_protocol = QStringLiteral("24 V");
		properties.color = Qt::blue;
		live->setProperties(properties);
		draw(left->terminals().at(1), block->terminals().at(0));
		const auto at = [](Terminal *pin) {
			return pin->conductors().value(0)->properties();
		};
		QCOMPARE(at(middle->terminals().at(1)).m_tension_protocol,
				 QStringLiteral("24 V"));
		QCOMPARE(at(middle->terminals().at(1)).color, QColor(Qt::blue));
		QCOMPARE(at(middle->terminals().at(0)).m_tension_protocol, QString());
	}

		/// Asked, there is one question for the whole wire
	void oneQuestionForTheWire()
	{
		number();
		QetSettings::setSplitWireNumbers(QetSettings::SplitWireNumbers::Ask);
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		put(QStringLiteral("lying"), {200, m_y});
		Element *two = put(QStringLiteral("lying"), {350, m_y});
		Element *right = put(QStringLiteral("lying"), {500, m_y});
		int count = 0;
		QTimer closer;
		connect(&closer, &QTimer::timeout, this, [&count]() {
			if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
				++count;
				d->reject();
			}
		});
		closer.start(20);
		draw(left->terminals().at(1), right->terminals().at(0));
		QCOMPARE(count, 1);
		QCOMPARE(text(two->terminals().at(1)), QStringLiteral("W1"));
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
		/// "The right side keeps it" over a terminal block on a circuit: no
		/// two of the parted circuits have one number
	void theRightSideKeepsItAlone()
	{
		const auto lying = [this](int x) {
			return put(QStringLiteral("lying"), {qreal(x), m_y});
		};
		number();
		QetSettings::setSplitWireNumbers(QetSettings::SplitWireNumbers::Ask);
		Element *left = lying(100);
		lying(200);
		Element *block = put(QStringLiteral("block"), {300, m_y});
		lying(400);
		Element *right = lying(500);
		Element *load = put(QStringLiteral("upright"), {300, m_y + 60});
		Conductor *five = new Conductor(block->terminals().at(2), load->terminals().at(0));
		m_diagram->addItem(five);
		ConductorProperties p = five->properties();
		p.text = QStringLiteral("5");
		five->setProperties(p);
		QTimer timer;
		connect(&timer, &QTimer::timeout, this, []() {
			auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			if (!d) return;
			auto b = d->findChildren<QRadioButton *>();
						if (b.size() > 1) { b.at(1)->setChecked(true); d->accept(); } else d->reject();
		});
		timer.start(20);
		draw(left->terminals().at(1), right->terminals().at(0));
		const QSet<QString> texts {text(left->terminals().at(1)),
			five->properties().text, text(right->terminals().at(0))};
		QCOMPARE(texts.size(), 3);
		QCOMPARE(text(right->terminals().at(0)), QStringLiteral("5"));
	}

		/// Space has the last word in a drag too
	void spaceTurnsARow()
	{
		m_project->setLiveAutoConnect(true);
		for (int i = 0 ; i < 3 ; ++i)
			wire(put(QStringLiteral("lying"), {100, m_y + 40 * i}),
				 put(QStringLiteral("lying"), {500, m_y + 40 * i}))->setAutomatic(true);
		Hand hand(location(QStringLiteral("upright")), m_diagram);
		QCOMPARE(hand.move({300, m_y}), 90.0);
		QGraphicsSceneMouseEvent press(QEvent::GraphicsSceneMousePress);
		press.setButton(Qt::LeftButton);
		press.setScenePos({300, m_y});
		hand.tool.mousePressEvent(&press);
		QGraphicsSceneMouseEvent drag(QEvent::GraphicsSceneMouseMove);
		drag.setButtons(Qt::LeftButton);
		drag.setScenePos({300, m_y + 80});
		hand.tool.mouseMoveEvent(&drag);
		QList<qreal> r {hand.rotation()};
		for (int i = 0; i < 4; ++i) { hand.space(); r << hand.rotation(); }
		QCOMPARE(r.at(1), 180.0);
	}

		/// A function separated terminal on the way gives nothing of a
		/// piece that has nothing yet
	void aSeparatedTerminalOnTheWay()
	{
		Element *left = put(QStringLiteral("lying"), {200, m_y});
		Conductor *live = wire(put(QStringLiteral("lying"), {100, m_y}), left);
		ConductorProperties p = live->properties();
		p.m_tension_protocol = QStringLiteral("24 V");
		p.color = Qt::blue;
		live->setProperties(p);
		Element *contact = put(QStringLiteral("lying"), {300, m_y});
		Element *block = put(QStringLiteral("block"), {400, m_y});
		DiagramContext info = block->elementInformations();
		info.addValue(QStringLiteral("potential_isolating"), true);
		block->setElementInformations(info);
		Element *right = put(QStringLiteral("lying"), {500, m_y});
		draw(left->terminals().at(0), right->terminals().at(0));
		const auto at = [](Terminal *pin) {
			const auto p = pin->conductors().value(0)->properties();
			return p.m_tension_protocol + p.color.name();
		};
		QCOMPARE(at(contact->terminals().at(1)), QStringLiteral("24 V#0000ff"));
	}

		/// All pieces of one potential take what it lets through
	void thePiecesOfAPotentialAreTheSame()
	{
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		put(QStringLiteral("block"), {200, m_y});
		Element *block = put(QStringLiteral("block"), {300, m_y});
		DiagramContext info = block->elementInformations();
		info.addValue(QStringLiteral("potential_isolating"), true);
		block->setElementInformations(info);
		Conductor *live = wire(block, put(QStringLiteral("lying"), {400, m_y}));
		ConductorProperties p = live->properties();
		p.m_tension_protocol = QStringLiteral("24 V");
		p.color = Qt::blue;
		live->setProperties(p);
		draw(left->terminals().at(1), block->terminals().at(0));
		const auto at = [](Terminal *pin) {
			const auto p = pin->conductors().value(0)->properties();
			return p.m_tension_protocol + p.color.name();
		};
		QCOMPARE(at(left->terminals().at(1)), at(block->terminals().at(0)));
	}

		/// The answer is about the cut the window shows: as proposed, a
		/// circuit on the way keeps its number, and so does a second one
		/// the window does not show
	void theAnswerProposedLeavesTheCircuits()
	{
		const auto circuit = [this](int x, const QString &number, Element **block) {
			*block = put(QStringLiteral("block"), {qreal(x), m_y});
			Conductor *c = new Conductor(
					(*block)->terminals().at(2),
					put(QStringLiteral("upright"), {qreal(x), m_y + 60})->terminals().at(0));
			m_diagram->addItem(c);
			ConductorProperties p = c->properties();
			p.text = number;
			c->setProperties(p);
			return c;
		};
		for (const bool two : {false, true})
		{
			number();
			QetSettings::setSplitWireNumbers(QetSettings::SplitWireNumbers::Ask);
			Element *left = put(QStringLiteral("lying"), {100, m_y});
			put(QStringLiteral("lying"), {200, m_y});
			Element *block = nullptr;
			Conductor *five = circuit(300, QStringLiteral("5"), &block);
			put(QStringLiteral("lying"), {400, m_y});
			Conductor *seven = nullptr;
			if (two) {
				seven = circuit(500, QStringLiteral("7"), &block);
				put(QStringLiteral("lying"), {600, m_y});
			}
			Element *right = put(QStringLiteral("lying"), {700, m_y});
			int count = 0;
			QTimer timer;
			connect(&timer, &QTimer::timeout, this, [&count]() {
				if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
					++count;
					d->accept();
				}
			});
			timer.start(20);
			draw(left->terminals().at(1), right->terminals().at(0));
			QCOMPARE(count, 1);
			QCOMPARE(five->properties().text, QStringLiteral("5"));
				//The window showed W1 for the piece on the right, beside 5,
				//or beside 7 when there are two
			QCOMPARE(text(right->terminals().at(0)), QStringLiteral("W1"));
			if (seven)
				QCOMPARE(seven->properties().text, QStringLiteral("7"));
			QSet<QString> texts {text(left->terminals().at(1)),
				QStringLiteral("5"), text(right->terminals().at(0))};
			if (seven) texts << QStringLiteral("7");
			QCOMPARE(texts.size(), two ? 4 : 3);
			m_y += 120;
		}
	}

		/// A plain wire behind a function separated terminal counts too: the
		/// piece there is like it, not like the circuit it was cut from
	void aPlainWireBehindASeparatedTerminal()
	{
		Element *left = put(QStringLiteral("lying"), {200, m_y});
		Conductor *live = wire(put(QStringLiteral("lying"), {100, m_y}), left);
		ConductorProperties p = live->properties();
		p.m_tension_protocol = QStringLiteral("24 V");
		p.color = Qt::blue;
		live->setProperties(p);
		Element *contact = put(QStringLiteral("lying"), {300, m_y});
		Element *block = put(QStringLiteral("block"), {400, m_y});
		DiagramContext info = block->elementInformations();
		info.addValue(QStringLiteral("potential_isolating"), true);
		block->setElementInformations(info);
		Conductor *plain = wire(block, put(QStringLiteral("lying"), {500, m_y}));
		draw(left->terminals().at(0), block->terminals().at(0));
		const auto at = [](Terminal *pin) {
			return pin->conductors().value(0)->properties();
		};
		QCOMPARE(at(contact->terminals().at(0)).color, QColor(Qt::blue));
		QCOMPARE(at(contact->terminals().at(1)).color, plain->properties().color);
		QCOMPARE(at(contact->terminals().at(1)).m_tension_protocol, QString());
	}

		/// Through two function separated terminals in a row too, with a
		/// plain terminal block between them or not
	void aVoltageGoesThroughTwoSeparatedTerminals_data()
	{
		QTest::addColumn<bool>("plain");
		QTest::newRow("next to each other") << false;
		QTest::newRow("with a plain one between") << true;
	}

	void aVoltageGoesThroughTwoSeparatedTerminals()
	{
		QFETCH(bool, plain);
		if (plain)
			put(QStringLiteral("block"), {250, m_y});
		Element *left = put(QStringLiteral("lying"), {100, m_y});
		QList<Element *> blocks;
		for (int x : {200, 300}) {
			blocks << put(QStringLiteral("block"), {qreal(x), m_y});
			DiagramContext info = blocks.last()->elementInformations();
			info.addValue(QStringLiteral("potential_isolating"), true);
			blocks.last()->setElementInformations(info);
		}
		Conductor *live = wire(blocks.last(), put(QStringLiteral("lying"), {400, m_y}));
		ConductorProperties p = live->properties();
		p.m_tension_protocol = QStringLiteral("24 V");
		p.color = Qt::blue;
		live->setProperties(p);
		draw(left->terminals().at(1), blocks.last()->terminals().at(0));
		for (Terminal *pin : {left->terminals().at(1), blocks.last()->terminals().at(0)}) {
			QCOMPARE(pin->conductors().value(0)->properties().m_tension_protocol,
					 QStringLiteral("24 V"));
			QCOMPARE(pin->conductors().value(0)->properties().color, QColor(Qt::blue));
		}
	}
};

QET_APP_TEST_MAIN(tst_symbolonwire)
#include "tst_symbolonwire.moc"
