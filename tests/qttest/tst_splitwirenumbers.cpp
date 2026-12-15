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

		/// Answer the question when it comes; @p asked counts it
	void answer(int *asked, bool accept, bool both = false,
		    bool remember = false)
	{
		QTimer::singleShot(0, this, [=]() {
			auto *dialog = qobject_cast<SplitWireNumbersDialog *>(
				QApplication::activeModalWidget());
			if (!dialog)
				return;
			++*asked;
			if (both)
				dialog->findChild<QRadioButton *>(
					QStringLiteral("m_both_sides_rb"))->setChecked(true);
			if (remember)
				dialog->findChild<QCheckBox *>(
					QStringLiteral("m_remember_cb"))->setChecked(true);
			accept ? dialog->accept() : dialog->reject();
		});
	}

	bool add(const QString &name, const QString &link_type, int poles)
	{
		QString terminals;
		for (const char *side : {"n", "s"})
			for (int i = 0 ; i < poles ; ++i)
				terminals += QStringLiteral(
					R"(<terminal x="%1" y="%2" orientation="%3" name="%4"/>)")
					.arg(20 * i).arg(*side == 'n' ? -10 : 10)
					.arg(QLatin1String(side))
					.arg(QLatin1String(side) + QString::number(i));
		QDomDocument doc;
		doc.setContent(QStringLiteral(
			R"(<definition type="element" link_type="%1" width="70" height="20" hotspot_x="5" hotspot_y="10">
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
		const int steps = m_diagram->undoStack().count();
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(m_diagram->undoStack().count(), steps + 1);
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
		QTest::newRow("one side") << "fuse" << int(Numbers::OneSide)
					  << "W1" << "W2" << "3";
		QTest::newRow("both sides") << "fuse" << int(Numbers::BothSides)
					    << "W2" << "W3" << "4";
		QTest::newRow("a block, one side") << "block"
			<< int(Numbers::OneSide) << "W1" << "W1" << "2";
		QTest::newRow("a block, both sides") << "block"
			<< int(Numbers::BothSides) << "W1" << "W1" << "2";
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

		//The side still joined to another wire keeps the number, though
		//it is the bottom one
	void theJoinedSideKeeps()
	{
		QetSettings::setSplitWireNumbers(Numbers::OneSide);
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
		QCOMPARE(at(bottom, 0), QStringList({QStringLiteral("W1"),
						     QStringLiteral("W1")}));
	}

		//The other wires of a side that gets a new number follow it, and
		//get theirs back with the undo
	void theOtherWiresFollow()
	{
		QetSettings::setSplitWireNumbers(Numbers::BothSides);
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

			//A frozen number stays, with its side
		m_diagram->undoStack().undo();
		branch->setFreezeLabel(true);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("W2")));
		QCOMPARE(at(bottom, 0), QStringList({QStringLiteral("W1"),
						     QStringLiteral("W1")}));
	}

		//Three wires cut by one symbol: one question, a number each
	void threePoles()
	{
		QetSettings::setSplitWireNumbers(Numbers::Ask);
		Element *top = put(QStringLiteral("breaker"), {m_x, 100});
		Element *bottom = put(QStringLiteral("breaker"), {m_x, 500});
		QVERIFY(top && bottom);
		for (int i = 0 ; i < 3 ; ++i)
			number(wire(top, bottom, i), i + 1);
		setCounter(4);
		int asked = 0;
		answer(&asked, true);
		place(QStringLiteral("breaker"), {m_x, 300});
		QCOMPARE(asked, 1);
		QStringList above, below;
		for (int i = 0 ; i < 3 ; ++i) {
			above << at(top, 3 + i);
			below << at(bottom, i);
		}
		QCOMPARE(above, QStringList({QStringLiteral("W1"),
			QStringLiteral("W2"), QStringLiteral("W3")}));
		below.sort();
		QCOMPARE(below, QStringList({QStringLiteral("W4"),
			QStringLiteral("W5"), QStringLiteral("W6")}));
		QCOMPARE(counter(), QStringLiteral("7"));
		m_diagram->undoStack().undo();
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
		answer(&asked, true, true, true);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(asked, 2);
		QCOMPARE(at(top, 1) + at(bottom, 0),
			 QStringList({QStringLiteral("W2"), QStringLiteral("W3")}));
		QCOMPARE(QetSettings::splitWireNumbers(), Numbers::BothSides);

		m_diagram->undoStack().undo();
		answer(&asked, false);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCoreApplication::processEvents();
		QCOMPARE(asked, 2);
		QCOMPARE(at(top, 1) + at(bottom, 0),
			 QStringList({QStringLiteral("W2"), QStringLiteral("W3")}));
	}

		//A symbol moved onto a wire splits it as one placed there does
	void movedOntoAWire()
	{
		QetSettings::setSplitWireNumbers(Numbers::OneSide);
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
		QetSettings::setSplitWireNumbers(Numbers::BothSides);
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

		QetSettings::setSplitWireNumbers(Numbers::OneSide);
		place(QStringLiteral("fuse"), {m_x, 300});
		QCOMPARE(at(top, 1), QStringList(QStringLiteral("P1")));
		QCOMPARE(at(bottom, 0), QStringList(QStringLiteral("P2")));
	}

		//The settings page shows the choice and stores it
	void settingsPage()
	{
		const QString name = QStringLiteral("m_split_wire_numbers_cb");
		GeneralConfigurationPage page;
		auto *cb = page.findChild<QComboBox *>(name);
		QVERIFY(cb);
		QCOMPARE(cb->count(), 4);
		QCOMPARE(cb->currentData().toInt(), int(Numbers::Keep));
		for (Numbers numbers : {Numbers::Ask, Numbers::OneSide,
					Numbers::BothSides, Numbers::Keep}) {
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
