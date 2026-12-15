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
#include "conductorautonumerotation.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "undocommand/addgraphicsobjectcommand.h"

#include <QtTest>

/**
	Several wires or symbols numbered in one step -- the wires automatic
	connection lays when a symbol with several terminals is dropped, the
	symbols "insert n x" places -- each take a number of their own, and
	the counter goes on by as many. One undo puts the counter back where
	it was.
*/
class tst_autonumonestep : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	Diagram *m_diagram = nullptr;

	Element *place(const QString &name, const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name),
					 m_project),
			nullptr, &state);
		if (state || !element)
			return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		//"W" then a unit counter starting at 1
	void wireNumbering()
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), QStringLiteral("W"));
		rule.addValue(QStringLiteral("unit"), 1, 1, 1);
		m_project->addConductorAutoNum(QStringLiteral("wires"), rule);
		m_project->setCurrentConductorAutoNum(QStringLiteral("wires"));
		m_diagram->setConductorsAutonumName(QStringLiteral("wires"));
	}

		//The wires between the four terminals of @p top and of @p bottom,
		//numbered in one step under @p step
	QList<Conductor *> wires(Element *top, Element *bottom, QUndoCommand *step)
	{
		QList<Conductor *> list;
		for (int i = 0 ; i < 4 ; ++i)
		{
			auto *conductor = new Conductor(top->terminals().at(i),
							bottom->terminals().at(i));
			new AddGraphicsObjectCommand(conductor, m_diagram, QPointF(), step);
			ConductorAutoNumerotation can(conductor, m_diagram, step);
			can.numerate();
			list << conductor;
		}
		return list;
	}

	QString counter()
	{
		return m_project->conductorAutoNum(QStringLiteral("wires")).itemAt(1).at(1);
	}

	static QStringList texts(const QList<Conductor *> &list)
	{
		QStringList out;
		for (const Conductor *c : list)
			out << c->properties().text;
		return out;
	}

private slots:
	void initTestCase()
	{
		m_diagram = QetAppTest::diagram();
		QVERIFY(m_diagram);
		m_project = m_diagram->project();
		QDomDocument doc;
		doc.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" width="40" height="20" hotspot_x="0" hotspot_y="10">
<names><name lang="en">four</name></names><description>
<rect x="0" y="-10" width="40" height="20" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="5" y="10" orientation="s" name="1"/><terminal x="15" y="10" orientation="s" name="2"/>
<terminal x="25" y="10" orientation="s" name="3"/><terminal x="35" y="10" orientation="s" name="4"/>
</description></definition>)"));
		QVERIFY(m_project->embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"), QStringLiteral("four"), doc.documentElement()));
		QDomDocument block;
		block.setContent(QStringLiteral(
			R"(<definition type="element" link_type="terminal" width="10" height="20" hotspot_x="5" hotspot_y="10">
<names><name lang="en">block</name></names><description>
<circle x="0" y="-5" diameter="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="5" y="-10" orientation="n" name="1"/><terminal x="5" y="10" orientation="s" name="2"/>
</description></definition>)"));
		QVERIFY(m_project->embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"), QStringLiteral("block"), block.documentElement()));
		wireNumbering();
	}

		//Four wires laid in one step take W1 to W4, and the counter
		//stands at 5 after it
	void wiresOfOneStep()
	{
		Element *top = place(QStringLiteral("four"), QPointF(100, 100));
		Element *bottom = place(QStringLiteral("four"), QPointF(100, 300));
		QVERIFY(top && bottom);
		QCOMPARE(counter(), QStringLiteral("1"));

		auto *step = new QUndoCommand();
		const QList<Conductor *> list = wires(top, bottom, step);
		m_diagram->undoStack().push(step);
		QCOMPARE(texts(list), QStringList({QStringLiteral("W1"), QStringLiteral("W2"),
						   QStringLiteral("W3"), QStringLiteral("W4")}));
		QCOMPARE(counter(), QStringLiteral("5"));

			//One undo puts the counter back, the redo on again
		m_diagram->undoStack().undo();
		QCOMPARE(counter(), QStringLiteral("1"));
		m_diagram->undoStack().redo();
		QCOMPARE(counter(), QStringLiteral("5"));
	}

		//A terminal block put between two symbols, its two wires laid in
		//one step: the second wire is on the potential of the first
		//through the block, and takes its number, not an empty text
	void wiresThroughABlock()
	{
		Element *top = place(QStringLiteral("four"), QPointF(1000, 100));
		Element *block = place(QStringLiteral("block"), QPointF(1000, 300));
		Element *bottom = place(QStringLiteral("four"), QPointF(1000, 500));
		QVERIFY(top && block && bottom);

		auto *step = new QUndoCommand();
		QList<Conductor *> list;
		const QList<QPair<Terminal *, Terminal *>> ends {
			{top->terminals().at(0), block->terminals().at(0)},
			{block->terminals().at(1), bottom->terminals().at(0)}};
		for (const auto &end : ends)
		{
			auto *conductor = new Conductor(end.first, end.second);
			new AddGraphicsObjectCommand(conductor, m_diagram, QPointF(), step);
			ConductorAutoNumerotation can(conductor, m_diagram, step);
			can.numerate();
			list << conductor;
		}
		m_diagram->undoStack().push(step);
		QCOMPARE(texts(list), QStringList({QStringLiteral("W5"), QStringLiteral("W5")}));
		QCOMPARE(counter(), QStringLiteral("6"));

		m_diagram->undoStack().undo();
		QCOMPARE(counter(), QStringLiteral("5"));
		m_diagram->undoStack().redo();
		QCOMPARE(texts(list), QStringList({QStringLiteral("W5"), QStringLiteral("W5")}));
	}

		//Three symbols placed in one step, as "insert n x" places them,
		//take K1 to K3, and the counter stands at 4 after it; one undo
		//puts it back
	void symbolsOfOneStep()
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), QStringLiteral("K"));
		rule.addValue(QStringLiteral("unit"), 1, 1, 1);
		m_project->addElementAutoNum(QStringLiteral("symbols"), rule);
		m_project->setCurrrentElementAutonum(QStringLiteral("symbols"));

		auto *step = new QUndoCommand();
		QList<Element *> list;
		for (int i = 0 ; i < 3 ; ++i)
		{
			Element *element = place(QStringLiteral("four"),
						 QPointF(500 + 100 * i, 100));
			QVERIFY(element);
			new AddGraphicsObjectCommand(element, m_diagram, element->pos(), step);
			element->setUpFormula(true, step);
			list << element;
		}
		m_diagram->undoStack().push(step);
		QStringList labels;
		for (const Element *element : list)
			labels << element->actualLabel();
		QCOMPARE(labels, QStringList({QStringLiteral("K1"), QStringLiteral("K2"),
					      QStringLiteral("K3")}));
		const auto symbolCounter = [this]() {
			return m_project->elementAutoNum(QStringLiteral("symbols")).itemAt(1).at(1);
		};
		QCOMPARE(symbolCounter(), QStringLiteral("4"));
		m_diagram->undoStack().undo();
		QCOMPARE(symbolCounter(), QStringLiteral("1"));
	}
};

QET_APP_TEST_MAIN(tst_autonumonestep)
#include "tst_autonumonestep.moc"
