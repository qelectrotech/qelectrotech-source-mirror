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
#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/numerotationcontext.h"
#include "autoNum/wirenumberpattern.h"
#include "diagram.h"
#include "diagramevent/diagrameventaddelement.h"
#include "elementsmover.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "ui/splitwirenumbersdialog.h"
#include "utils/qetsettings.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGraphicsSceneMouseEvent>
#include <QRadioButton>
#include <QtTest>

using Numbers = QetSettings::SplitWireNumbers;

/**
	A symbol put on a numbered wire cuts it in two. Which numbers the two
	sides carry is a setting; by default both keep the one of the wire, as
	before. A terminal block, which parts no potential, never changes it.
*/
class tst_splitwirenumbers : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	Diagram *m_diagram = nullptr;
		/// Each test draws in a column of its own
	qreal m_x = 0;
		/// A row of its own for each horizontal wire
	qreal m_row = 1000;
		/// What the last question had ticked, and what could be ticked
	QString m_ticked;
	QStringList m_enabled;

	ElementsLocation location(const QString &name) const
	{
		return ElementsLocation(
			QStringLiteral("embed://import/%1.elmt").arg(name), m_project);
	}

	Element *put(const QString &name, const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			location(name), nullptr, &state);
		if (state || !element)
			return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		/// A wire from the south side of @p top to the north of @p bottom
	Conductor *wire(Element *top, Element *bottom, int pole = 0)
	{
		const int poles = top->terminals().size() / 2;
		auto *c = new Conductor(top->terminals().at(poles + pole),
					bottom->terminals().at(pole));
		m_diagram->addItem(c);
		number(c, 1);
		return c;
	}

		/// The number @p n, as the numbering would have given it
	void number(Conductor *c, int n)
	{
		ConductorProperties cp = c->properties();
		cp.type = ConductorProperties::Multi;
		autonum::sequentialNumbers sequence;
		sequence.unit << QString::number(n);
		c->replaceSequenceNum(sequence);
		cp.m_formula = QStringLiteral("W%sequ_1");
		cp.text = QStringLiteral("W%1").arg(n);
		c->setProperties(cp);
	}

		/// Click with the placing tool, as the user does
	void place(const QString &name, const QPointF &pos)
	{
		ElementsLocation symbol = location(name);
		DiagramEventAddElement tool(symbol, m_diagram);
		const auto send = [&](QEvent::Type type) {
			QGraphicsSceneMouseEvent event(type);
			event.setButton(Qt::LeftButton);
			event.setScenePos(pos);
			if (type == QEvent::GraphicsSceneMouseMove)
				tool.mouseMoveEvent(&event);
			else if (type == QEvent::GraphicsSceneMousePress)
				tool.mousePressEvent(&event);
			else
				tool.mouseReleaseEvent(&event);
		};
		send(QEvent::GraphicsSceneMouseMove);
		send(QEvent::GraphicsSceneMousePress);
		send(QEvent::GraphicsSceneMouseRelease);
	}

		/// The numbers of the wires at a terminal
	static QStringList at(Element *element, int terminal)
	{
		QStringList out;
		for (const Conductor *c : element->terminals().at(terminal)->conductors())
			out << c->properties().text;
		out.sort();
		return out;
	}

	QString counter() const
	{
		return m_project->conductorAutoNum(QStringLiteral("wires"))
				.itemAt(1).at(1);
	}

	void setCounter(int next)
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), QStringLiteral("W"));
		rule.addValue(QStringLiteral("unit"), next, 1, 1);
		m_project->addConductorAutoNum(QStringLiteral("wires"), rule);
	}

		/// Answer the question when it comes: tick @p button (none: what
		/// is proposed), then accept, or cancel. @p asked counts it
	void answer(int *asked, bool accept, const QString &button = {},
		    bool remember = false)
	{
		QTimer::singleShot(0, this, [=]() {
			auto *dialog = qobject_cast<SplitWireNumbersDialog *>(
				QApplication::activeModalWidget());
			if (!dialog)
				return;
			++*asked;
			m_ticked.clear();
			m_enabled.clear();
			for (auto *rb : dialog->findChildren<QRadioButton *>()) {
				if (rb->objectName() == button)
					rb->setChecked(true);
				if (rb->isChecked())
					m_ticked = rb->objectName();
				if (rb->isEnabled())
					m_enabled << rb->objectName();
			}
			if (remember)
				dialog->findChild<QCheckBox *>(
					QStringLiteral("m_remember_cb"))->setChecked(true);
			accept ? dialog->accept() : dialog->reject();
		});
	}

	bool add(const QString &name, const QString &link_type, int poles,
		 bool horizontal = false)
	{
		QString terminals;
		if (horizontal)
			terminals = QStringLiteral(
				R"(<terminal x="-10" y="0" orientation="w" name="w"/>)"
				R"(<terminal x="10" y="0" orientation="e" name="e"/>)");
		else for (const char *side : {"n", "s"})
			for (int i = 0 ; i < poles ; ++i)
				terminals += QStringLiteral(
					R"(<terminal x="%1" y="%2" orientation="%3" name="%4"/>)")
					.arg(20 * i).arg(*side == 'n' ? -10 : 10)
					.arg(QLatin1String(side))
					.arg(QLatin1String(side) + QString::number(i));
		QDomDocument doc;
		doc.setContent(QStringLiteral(
			R"(<definition type="element" link_type="%1" width="80" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">%2</name></names><description>
<rect x="-5" y="-5" width="10" height="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>%3
</description></definition>)").arg(link_type, name, terminals));
		return m_project->embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"), name, doc.documentElement());
	}

private slots:
	void initTestCase()
	{
		m_diagram = QetAppTest::diagram();
		QVERIFY(m_diagram);
		m_project = m_diagram->project();
		QVERIFY(add(QStringLiteral("fuse"), QStringLiteral("simple"), 1));
		QVERIFY(add(QStringLiteral("breaker"), QStringLiteral("simple"), 3));
		QVERIFY(add(QStringLiteral("block"), QStringLiteral("terminal"), 1));
		QVERIFY(add(QStringLiteral("lying"), QStringLiteral("simple"), 1, true));
		m_project->setAutoBreakConductor(true);
		m_project->setAutoConductor(false);
		setCounter(2);
		m_project->setCurrentConductorAutoNum(QStringLiteral("wires"));
		m_diagram->setConductorsAutonumName(QStringLiteral("wires"));
	}

	void init()
	{
		m_x += 100;
		setCounter(2);
		WireNumberPattern::setSettings(m_project, {});
		QSettings().remove(QStringLiteral("diagrameditor/split_wire_numbers"));
	}

		//Nothing set: as before, both sides keep the number
	void byDefaultBothKeep()
	{
		QCOMPARE(QetSettings::splitWireNumbers(), Numbers::Keep);
		Element *top = put(QStringLiteral("fuse"), {m_x, 100});
		Element *bottom = put(QStringLiteral("fuse"), {m_x, 500});
		QVERIFY(top && bottom);
		wire(top, bottom);
		const int steps = m_diagram->undoStack().index();
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(m_diagram->undoStack().index(), steps + 1);
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("W1")));
		QCOMPARE(at(bottom, 0), QStringList(QStringLiteral("W1")));
		QCOMPARE(counter(), QStringLiteral("2"));
	}

	void numbers_data()
	{
		QTest::addColumn<QString>("symbol");
		QTest::addColumn<int>("setting");
		QTest::addColumn<QString>("top");
		QTest::addColumn<QString>("bottom");
		QTest::addColumn<QString>("next");
		QTest::newRow("top keeps") << "fuse" << int(Numbers::FirstKeeps)
					   << "W1" << "W2" << "3";
		QTest::newRow("bottom keeps") << "fuse" << int(Numbers::SecondKeeps)
					      << "W2" << "W1" << "3";
		QTest::newRow("both new") << "fuse" << int(Numbers::BothNew)
					  << "W2" << "W3" << "4";
		QTest::newRow("a block, top keeps") << "block"
			<< int(Numbers::FirstKeeps) << "W1" << "W1" << "2";
		QTest::newRow("a block, bottom keeps") << "block"
			<< int(Numbers::SecondKeeps) << "W1" << "W1" << "2";
		QTest::newRow("a block, both new") << "block"
			<< int(Numbers::BothNew) << "W1" << "W1" << "2";
		QTest::newRow("a block never asks") << "block"
			<< int(Numbers::Ask) << "W1" << "W1" << "2";
	}

		//The top side first; one undo takes the numbers back with the
		//symbol, a redo gives the same ones
	void numbers()
	{
		QFETCH(QString, symbol);
		QFETCH(int, setting);
		QFETCH(QString, top);
		QFETCH(QString, bottom);
		QFETCH(QString, next);
		QetSettings::setSplitWireNumbers(Numbers(setting));
		int asked = 0;
		answer(&asked, false);

		Element *above = put(QStringLiteral("fuse"), {m_x, 100});
		Element *below = put(QStringLiteral("fuse"), {m_x, 500});
		QVERIFY(above && below);
		wire(above, below);
		place(symbol, {m_x, 300});
		QCOMPARE(at(above, 1), QStringList(top));
		QCOMPARE(at(below, 0), QStringList(bottom));
		QCOMPARE(counter(), next);

		m_diagram->undoStack().undo();
		QCOMPARE(at(above, 1), QStringList(QStringLiteral("W1")));
		QCOMPARE(above->terminals().at(1)->conductors(),
			 below->terminals().at(0)->conductors());
		QCOMPARE(counter(), QStringLiteral("2"));
		m_diagram->undoStack().redo();
		QCOMPARE(at(above, 1), QStringList(top));
		QCOMPARE(at(below, 0), QStringList(bottom));
		QCOMPARE(counter(), next);
		QCoreApplication::processEvents();
		QCOMPARE(asked, 0);
	}

		//The same for a horizontal wire: the first side is the left one,
		//however the wire was drawn
	void horizontal_data()
	{
		QTest::addColumn<bool>("backwards");
		QTest::addColumn<int>("setting");
		QTest::addColumn<QString>("left");
		QTest::addColumn<QString>("right");
		for (bool backwards : {false, true}) {
			const QByteArray way = backwards ? ", drawn from the right" : "";
			QTest::newRow("left keeps" + way) << backwards
				<< int(Numbers::FirstKeeps) << "W1" << "W2";
			QTest::newRow("right keeps" + way) << backwards
				<< int(Numbers::SecondKeeps) << "W2" << "W1";
			QTest::newRow("both new" + way) << backwards
				<< int(Numbers::BothNew) << "W2" << "W3";
		}
	}

	void horizontal()
	{
		QFETCH(bool, backwards);
		QFETCH(int, setting);
		QFETCH(QString, left);
		QFETCH(QString, right);
		QetSettings::setSplitWireNumbers(Numbers(setting));
		m_row += 50;
		Element *a = put(QStringLiteral("lying"), {100, m_row});
		Element *b = put(QStringLiteral("lying"), {500, m_row});
		QVERIFY(a && b);
		Terminal *from = a->terminals().at(1);
		Terminal *to = b->terminals().at(0);
		auto *c = backwards ? new Conductor(to, from)
				    : new Conductor(from, to);
		m_diagram->addItem(c);
		number(c, 1);
		place(QStringLiteral("lying"), {300, m_row});
		QCOMPARE(at(a, 1), QStringList(left));
		QCOMPARE(at(b, 0), QStringList(right));
		m_diagram->undoStack().undo();
		QCOMPARE(at(a, 1), QStringList(QStringLiteral("W1")));
		QCOMPARE(counter(), QStringLiteral("2"));
	}

		//The side still joined to another wire is proposed to keep the
		//number, though it is the bottom one; the answer decides
	void theJoinedSideIsProposed()
	{
		QetSettings::setSplitWireNumbers(Numbers::Ask);
		Element *top = put(QStringLiteral("fuse"), {m_x, 100});
		Element *bottom = put(QStringLiteral("fuse"), {m_x, 500});
		Element *other = put(QStringLiteral("fuse"), {m_x + 50, 700});
		QVERIFY(top && bottom && other);
		wire(top, bottom);
		auto *branch = new Conductor(bottom->terminals().at(0),
					     other->terminals().at(0));
		m_diagram->addItem(branch);
		number(branch, 1);
		int asked = 0;
		answer(&asked, true);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(asked, 1);
		QCOMPARE(m_ticked, QStringLiteral("m_second_keeps_rb"));
		QCOMPARE(m_enabled.size(), 3);
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("W2")));
		QCOMPARE(at(bottom, 0), QStringList({QStringLiteral("W1"),
						     QStringLiteral("W1")}));

		m_diagram->undoStack().undo();
		answer(&asked, true, QStringLiteral("m_first_keeps_rb"));
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(asked, 2);
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("W1")));
		QCOMPARE(at(bottom, 0), QStringList({QStringLiteral("W2"),
						     QStringLiteral("W2")}));
	}

		//The other wires of a side that gets a new number follow it, and
		//get theirs back with the undo
	void theOtherWiresFollow()
	{
		QetSettings::setSplitWireNumbers(Numbers::BothNew);
		Element *top = put(QStringLiteral("fuse"), {m_x, 100});
		Element *bottom = put(QStringLiteral("fuse"), {m_x, 500});
		Element *other = put(QStringLiteral("fuse"), {m_x + 50, 700});
		QVERIFY(top && bottom && other);
		wire(top, bottom);
		auto *branch = new Conductor(bottom->terminals().at(0),
					     other->terminals().at(0));
		m_diagram->addItem(branch);
		number(branch, 1);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("W2")));
		QCOMPARE(at(bottom, 0), QStringList({QStringLiteral("W3"),
						     QStringLiteral("W3")}));
		m_diagram->undoStack().undo();
		QCOMPARE(branch->properties().text, QStringLiteral("W1"));
		QCOMPARE(branch->sequenceNum().unit, QStringList(QStringLiteral("1")));
		m_diagram->undoStack().redo();
		QCOMPARE(branch->properties().text, QStringLiteral("W3"));

			//A frozen number stays, with its side, whatever the setting;
			//asked, the answers it forbids cannot be ticked
		branch->setFreezeLabel(true);
		int asked = 0;
		for (Numbers numbers : {Numbers::FirstKeeps, Numbers::SecondKeeps,
					Numbers::BothNew, Numbers::Ask}) {
			m_diagram->undoStack().undo();
			QetSettings::setSplitWireNumbers(numbers);
			if (numbers == Numbers::Ask)
				answer(&asked, true);
			place(QStringLiteral("fuse"), {m_x, 300});
			QCOMPARE(at(top, 1), QStringList(QStringLiteral("W2")));
			QCOMPARE(at(bottom, 0), QStringList({QStringLiteral("W1"),
							     QStringLiteral("W1")}));
		}
		QCOMPARE(asked, 1);
		QCOMPARE(m_enabled,
			 QStringList(QStringLiteral("m_second_keeps_rb")));
	}

		//Three wires cut by one symbol: one question, whose answer goes
		//the same way for all three; one undo
	void threePoles_data()
	{
		QTest::addColumn<QString>("button");
		QTest::addColumn<QStringList>("top");
		QTest::addColumn<QStringList>("bottom");
		QTest::addColumn<QString>("next");
		const QStringList old {QStringLiteral("W1"), QStringLiteral("W2"),
				       QStringLiteral("W3")};
		const QStringList fresh {QStringLiteral("W4"), QStringLiteral("W5"),
					 QStringLiteral("W6")};
		QTest::newRow("top keeps") << "m_first_keeps_rb"
					   << old << fresh << "7";
		QTest::newRow("bottom keeps") << "m_second_keeps_rb"
					      << fresh << old << "7";
		QTest::newRow("both new") << "m_both_new_rb"
			<< QStringList({QStringLiteral("W4"), QStringLiteral("W6"),
					QStringLiteral("W8")})
			<< QStringList({QStringLiteral("W5"), QStringLiteral("W7"),
					QStringLiteral("W9")}) << "10";
	}

	void threePoles()
	{
		QFETCH(QString, button);
		QFETCH(QStringList, top);
		QFETCH(QStringList, bottom);
		QFETCH(QString, next);
		QetSettings::setSplitWireNumbers(Numbers::Ask);
		Element *above = put(QStringLiteral("breaker"), {m_x, 100});
		Element *below = put(QStringLiteral("breaker"), {m_x, 500});
		QVERIFY(above && below);
		for (int i = 0 ; i < 3 ; ++i)
			number(wire(above, below, i), i + 1);
		setCounter(4);
		int asked = 0;
		answer(&asked, true, button);
		const int steps = m_diagram->undoStack().index();
		place(QStringLiteral("breaker"), {m_x, 300});
		QCOMPARE(asked, 1);
		QCOMPARE(m_diagram->undoStack().index(), steps + 1);
		const auto texts = [&](Element *element, int first) {
			QStringList list;
			for (int i = 0 ; i < 3 ; ++i)
				list << at(element, first + i);
			return list;
		};
		QCOMPARE(texts(above, 3), top);
		QCOMPARE(texts(below, 0), bottom);
		QCOMPARE(counter(), next);
		m_diagram->undoStack().undo();
		QCOMPARE(texts(above, 3), QStringList({QStringLiteral("W1"),
			QStringLiteral("W2"), QStringLiteral("W3")}));
		QCOMPARE(counter(), QStringLiteral("4"));
	}

		//Cancel keeps the number on both sides; a remembered answer is
		//not asked again
	void asking()
	{
		QetSettings::setSplitWireNumbers(Numbers::Ask);
		Element *top = put(QStringLiteral("fuse"), {m_x, 100});
		Element *bottom = put(QStringLiteral("fuse"), {m_x, 500});
		QVERIFY(top && bottom);
		wire(top, bottom);
		int asked = 0;
		answer(&asked, false);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(asked, 1);
		QCOMPARE(at(top, 1) + at(bottom, 0),
			 QStringList({QStringLiteral("W1"), QStringLiteral("W1")}));
		QCOMPARE(counter(), QStringLiteral("2"));
		QCOMPARE(QetSettings::splitWireNumbers(), Numbers::Ask);

		m_diagram->undoStack().undo();
		answer(&asked, true, QStringLiteral("m_second_keeps_rb"), true);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(asked, 2);
		QCOMPARE(at(top, 1) + at(bottom, 0),
			 QStringList({QStringLiteral("W2"), QStringLiteral("W1")}));
		QCOMPARE(QetSettings::splitWireNumbers(), Numbers::SecondKeeps);

		m_diagram->undoStack().undo();
		answer(&asked, false);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCoreApplication::processEvents();
		QCOMPARE(asked, 2);
		QCOMPARE(at(top, 1) + at(bottom, 0),
			 QStringList({QStringLiteral("W2"), QStringLiteral("W1")}));
	}

		//A symbol moved onto a wire splits it as one placed there does
	void movedOntoAWire()
	{
		QetSettings::setSplitWireNumbers(Numbers::FirstKeeps);
		Element *top = put(QStringLiteral("fuse"), {m_x, 100});
		Element *bottom = put(QStringLiteral("fuse"), {m_x, 500});
		Element *moved = put(QStringLiteral("fuse"), {m_x + 50, 300});
		QVERIFY(top && bottom && moved);
		wire(top, bottom);
		m_diagram->clearSelection();
		moved->setSelected(true);
		ElementsMover &mover = m_diagram->elementsMover();
		mover.beginMovement(m_diagram);
		mover.continueMovement(QPointF(-50, 0));
		mover.endMovement();
		m_diagram->clearSelection();
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("W1")));
		QCOMPARE(at(bottom, 0), QStringList(QStringLiteral("W2")));
		m_diagram->undoStack().undo();
		QCOMPARE(at(bottom, 0), QStringList(QStringLiteral("W1")));
		QCOMPARE(counter(), QStringLiteral("2"));
	}

		//The numbers of a pattern: the first free ones, not the one of
		//the old wire
	void byPattern()
	{
		WireNumberPattern::Settings pattern;
		pattern.active = true;
		pattern.pattern = QStringLiteral("P{n}");
		WireNumberPattern::setSettings(m_project, pattern);
		QetSettings::setSplitWireNumbers(Numbers::BothNew);
		Element *top = put(QStringLiteral("fuse"), {m_x, 100});
		Element *bottom = put(QStringLiteral("fuse"), {m_x, 500});
		QVERIFY(top && bottom);
		Conductor *c = wire(top, bottom);
		ConductorProperties cp = c->properties();
		cp.m_formula.clear();
		cp.text = QStringLiteral("P1");
		c->setProperties(cp);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("P2")));
		QCOMPARE(at(bottom, 0), QStringList(QStringLiteral("P3")));
		m_diagram->undoStack().undo();
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("P1")));

		QetSettings::setSplitWireNumbers(Numbers::FirstKeeps);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("P1")));
		QCOMPARE(at(bottom, 0), QStringList(QStringLiteral("P2")));
	}

		//The wires one symbol makes at once are not on the folio yet when
		//they are numbered: each still gets a number of its own
	void severalWiresAtOnce()
	{
		WireNumberPattern::setSettings(m_project, WireNumberPattern::oneCount());
		QetSettings::setSplitWireNumbers(Numbers::FirstKeeps);
		m_project->setAutoConductor(true);
			//Away from the wires of the other tests
		const qreal x = 3000;
		Element *top = put(QStringLiteral("breaker"), {x, 100});
		QVERIFY(top);
		const auto numbers = [](Element *element, int first) {
			QStringList out;
			for (int i = 0 ; i < 3 ; ++i) out << at(element, first + i);
			return out;
		};
		place(QStringLiteral("breaker"), {x, 300});
		const QStringList given = numbers(top, 3);
		QCOMPARE(given.size(), 3);
		QCOMPARE(QSet<QString>(given.cbegin(), given.cend()).size(), 3);
		QVERIFY(!given.contains(QString()) && !given.contains(QStringLiteral("_")));
		m_diagram->undoStack().undo();
		QCOMPARE(numbers(top, 3), QStringList());
		m_diagram->undoStack().redo();
		QCOMPARE(numbers(top, 3), given);

			//Cut between the two: the upper halves keep their numbers
		place(QStringLiteral("breaker"), {x, 200});
		m_project->setAutoConductor(false);
		QCOMPARE(numbers(top, 3), given);
		QSet<QString> all;
		int wires = 0;
		for (const Conductor *c : m_diagram->conductors())
			if (c->terminal1->scenePos().x() >= x) {
				all << c->properties().text;
				++wires;
			}
		QCOMPARE(wires, 6);
		QCOMPARE(all.size(), 6);
	}

		//The settings page shows the choice and stores it
	void settingsPage()
	{
		const QString name = QStringLiteral("m_split_wire_numbers_cb");
		GeneralConfigurationPage page;
		auto *cb = page.findChild<QComboBox *>(name);
		QVERIFY(cb);
		QCOMPARE(cb->count(), 5);
		QCOMPARE(cb->currentData().toInt(), int(Numbers::Keep));
		for (Numbers numbers : {Numbers::Ask, Numbers::FirstKeeps,
					Numbers::SecondKeeps, Numbers::BothNew,
					Numbers::Keep}) {
			cb->setCurrentIndex(cb->findData(int(numbers)));
			page.applyConf();
			QCOMPARE(QetSettings::splitWireNumbers(), numbers);
			GeneralConfigurationPage again;
			QCOMPARE(again.findChild<QComboBox *>(name)
					 ->currentData().toInt(), int(numbers));
		}
	}
};

QET_APP_TEST_MAIN(tst_splitwirenumbers)
#include "tst_splitwirenumbers.moc"
