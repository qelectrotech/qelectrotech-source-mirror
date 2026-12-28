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
#include "autoNum/elementautonumschemecommand.h"
#include "conductorautonumerotation.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramcontent.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "undocommand/removediagramcommand.h"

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

	Element *place(const QString &name, const QPointF &pos, Diagram *folio = nullptr)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name),
					 m_project),
			nullptr, &state);
		if (state || !element)
			return nullptr;
		(folio ? folio : m_diagram)->addItem(element);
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

		//A symbol numbered per folio, placed in one undo step
	Element *placeNumbered(int x)
	{
		auto *step = new QUndoCommand();
		Element *element = place(QStringLiteral("four"), QPointF(x, 700));
		new AddGraphicsObjectCommand(element, m_diagram, element->pos(), step);
		element->setUpFormula(true, step);
		m_diagram->undoStack().push(step);
		return element;
	}

	void removeSymbols(const QList<Element *> &elements)
	{
		DiagramContent content;
		content.m_elements = elements;
		m_diagram->undoStack().push(
			new DeleteQGraphicsItemCommand(m_diagram, content));
	}

		//A rule counting per folio, under the name @p name
	void folioRule(const QString &name)
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), name);
		rule.addValue(QStringLiteral("unitfolio"), 1, 1, 1);
		m_diagram->undoStack().push(
			ElementAutoNumSchemeCommand::create(m_project, name, rule));
	}

		//The rule @p name counts twice per folio, the second time from 5
	void editToTwoParts(const QString &name)
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), name);
		rule.addValue(QStringLiteral("unitfolio"), 1, 1, 1);
		rule.addValue(QStringLiteral("string"), QStringLiteral("."));
		rule.addValue(QStringLiteral("unitfolio"), 5, 1, 5);
		m_diagram->undoStack().push(ElementAutoNumSchemeCommand::edit(
			m_project, name, name, rule));
	}

		//What the folio has handed out of @p name: the value it numbers
		//from and the one saved with the project, which must agree
	QStringList folioCounter(const QString &name)
	{
		const QStringList saved = m_project->dataBase()->folioCounterValues(
			m_diagram->uuid(), QStringLiteral("element"),
			QStringLiteral("unitfolio"), name);
		const QStringList used = m_diagram->m_elmt_unitfolio_max.value(name);
		return used == saved ? used : QStringList(QStringLiteral("used and saved differ"));
	}

private slots:
		//Undoing a placement gives its number back to the folio
	void folioCounterFollowsUndo()
	{
		const QString name = QStringLiteral("U");
		folioRule(name);
		QCOMPARE(placeNumbered(100)->actualLabel(), QStringLiteral("U1"));
		QCOMPARE(placeNumbered(200)->actualLabel(), QStringLiteral("U2"));
		m_diagram->undoStack().undo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("1")));
		m_diagram->undoStack().redo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
		m_diagram->undoStack().undo();
		m_diagram->undoStack().undo();
		QCOMPARE(folioCounter(name), QStringList());
		QCOMPARE(placeNumbered(300)->actualLabel(), QStringLiteral("U1"));
	}

		//A counter the user sets in the numbering panel, which is not on the
		//undo stack, is not lost to the undo of what came before it
	void folioCounterSetByHandStays()
	{
		const QString name = QStringLiteral("H");
		folioRule(name);
		placeNumbered(1400);
		const auto set = [&](const QString &value) {
			m_diagram->setFolioSeqValues(QStringLiteral("element"),
				QStringLiteral("unitfolio"), name, {value});
		};
		set(QStringLiteral("49"));
		m_diagram->undoStack().undo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("49")));
		m_diagram->undoStack().redo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("49")));
		QCOMPARE(placeNumbered(1500)->actualLabel(), QStringLiteral("H50"));

			//The rule goes and comes back with it
		m_diagram->undoStack().undo();
		m_diagram->undoStack().undo();
		m_diagram->undoStack().undo();
		QCOMPARE(folioCounter(name), QStringList());
		m_diagram->undoStack().redo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("49")));
	}

		//Opening a folio which has handed out nothing writes a value for
		//it: a redo after that still moves the counter
	void folioCounterRedoAfterOpening()
	{
		const QString name = QStringLiteral("O");
		folioRule(name);
		placeNumbered(1600);
		m_diagram->undoStack().undo();
		m_diagram->loadElmtFolioSeq();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("0")));
		m_diagram->undoStack().redo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("1")));
	}

		//Set by hand on a folio which has handed out nothing, below what a
		//redo gives: it stays. Only the value opening a folio writes, a step
		//below the rule's start, is taken for "nothing handed out".
	void folioCounterSetLowByHandStays()
	{
		const QString name = QStringLiteral("L");
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), name);
		rule.addValue(QStringLiteral("unitfolio"), 7, 2, 7);
		m_diagram->undoStack().push(
			ElementAutoNumSchemeCommand::create(m_project, name, rule));
		placeNumbered(1700);
		const QStringList given = folioCounter(name);
		QCOMPARE(given, QStringList(QStringLiteral("7")));

		m_diagram->undoStack().undo();
		m_diagram->loadElmtFolioSeq();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("5")));
		m_diagram->undoStack().redo();
		QCOMPARE(folioCounter(name), given);

		m_diagram->undoStack().undo();
		m_diagram->setFolioSeqValues(QStringLiteral("element"),
			QStringLiteral("unitfolio"), name, {QStringLiteral("2")});
		m_diagram->undoStack().redo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
	}

		//A rule changed from one number per folio to two: the folio has only
		//one stored, the second starts where the rule says
	void folioCounterGetsASecondPart()
	{
		const QString name = QStringLiteral("S");
		folioRule(name);
		Element *first = placeNumbered(1800);
		Element *second = placeNumbered(1900);
		QCOMPARE(second->actualLabel(), QStringLiteral("S2"));

		editToTwoParts(name);
		QCOMPARE(first->actualLabel(), QStringLiteral("S1.5"));
		QCOMPARE(second->actualLabel(), QStringLiteral("S2.6"));
		QCOMPARE(folioCounter(name), QStringList({"2", "6"}));
		QCOMPARE(placeNumbered(2000)->actualLabel(), QStringLiteral("S3.7"));

		m_diagram->undoStack().undo();
		m_diagram->undoStack().undo();
		QCOMPARE(second->actualLabel(), QStringLiteral("S2"));
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
	}

		//The same on a folio with no symbol left to number again: it keeps
		//its one stored number, and is opened with that
	void folioCounterOpenedWithASecondPart()
	{
		const QString name = QStringLiteral("T");
		folioRule(name);
		removeSymbols({placeNumbered(2100)});
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("1")));

		editToTwoParts(name);
		m_diagram->loadElmtFolioSeq();
		const NumerotationContext next = m_project->elementAutoNum(name);
		QCOMPARE(next.itemAt(1).at(1), QStringLiteral("2"));
		QCOMPARE(next.itemAt(3).at(1), QStringLiteral("5"));
		QCOMPARE(placeNumbered(2200)->actualLabel(), QStringLiteral("T2.5"));
		QCOMPARE(folioCounter(name), QStringList({"2", "5"}));
	}

		//Undoing a paste gives the numbers of the copies back to the folio
	void folioCounterFollowsPaste()
	{
		const QString name = QStringLiteral("P");
		folioRule(name);
		Element *source = placeNumbered(1200);
		QCOMPARE(source->actualLabel(), QStringLiteral("P1"));

		Element *copy = place(QStringLiteral("four"), QPointF(1300, 700));
		copy->setElementInformations(source->elementInformations());
		DiagramContent content;
		content.m_elements << copy;
		m_diagram->undoStack().push(new PasteDiagramCommand(m_diagram, content));
		QCOMPARE(copy->actualLabel(), QStringLiteral("P2"));
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
		m_diagram->undoStack().undo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("1")));
		m_diagram->undoStack().redo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
	}

		//Renumbering moves the folio's counter when it is done, not when
		//it is prepared, and undoing it puts the counter back
	void folioCounterFollowsRenumber()
	{
		const QString name = QStringLiteral("R");
		folioRule(name);
		placeNumbered(400);
		Element *second = placeNumbered(500);
		placeNumbered(600);
		removeSymbols({second});
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("3")));

		QVector<Element *> frozen;
		auto *command = ElementAutoNumSchemeCommand::renumber(
			m_project, name, &frozen, QStringLiteral("Renumber"));
		QVERIFY(command);
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("3")));
		command->redo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
		command->undo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("3")));
		delete command;
	}

		//A new definition of a rule numbers its symbols again: undoing it
		//puts the folio's counter back, under the old name
	void folioCounterFollowsEdit()
	{
		const QString name = QStringLiteral("E");
		folioRule(name);
		placeNumbered(700);
		placeNumbered(800);
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), QStringLiteral("E"));
		rule.addValue(QStringLiteral("tenfolio"), 1, 1, 1);
		m_diagram->undoStack().push(ElementAutoNumSchemeCommand::edit(
			m_project, name, QStringLiteral("E new"), rule));
		QCOMPARE(m_diagram->m_elmt_tenfolio_max.value(QStringLiteral("E new")),
			 QStringList(QStringLiteral("02")));
		m_diagram->undoStack().undo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
		QVERIFY(!m_diagram->m_elmt_tenfolio_max.contains(name));
		QVERIFY(!m_diagram->m_elmt_tenfolio_max.contains(QStringLiteral("E new")));
	}

		//Deleting a rule forgets its folio counters, undoing gives them back
	void folioCounterGoesWithTheRule()
	{
		const QString name = QStringLiteral("D");
		folioRule(name);
		Element *first = placeNumbered(900);
		Element *second = placeNumbered(1000);
		QCOMPARE(second->actualLabel(), QStringLiteral("D2"));
		removeSymbols({first, second});

		auto *remove = ElementAutoNumSchemeCommand::remove(m_project, name);
		QVERIFY(remove);
		m_diagram->undoStack().push(remove);
		QCOMPARE(folioCounter(name), QStringList());
		m_diagram->undoStack().undo();
		QCOMPARE(folioCounter(name), QStringList(QStringLiteral("2")));
		m_diagram->undoStack().redo();

		folioRule(name);
		QCOMPARE(placeNumbered(1100)->actualLabel(), QStringLiteral("D1"));
	}

		//A folio deleted before the rule comes back with its counter
	void folioCounterOfADeletedFolio()
	{
		const QString name = QStringLiteral("F");
		folioRule(name);
		Diagram *folio = m_project->addNewDiagram();
		QVERIFY(folio);
		auto *step = new QUndoCommand();
		Element *element = place(QStringLiteral("four"), QPointF(100, 100), folio);
		new AddGraphicsObjectCommand(element, folio, element->pos(), step);
		element->setUpFormula(true, step);
		m_project->undoStack()->push(step);
		const auto saved = [&]() {
			return m_project->dataBase()->folioCounterValues(
				folio->uuid(), QStringLiteral("element"),
				QStringLiteral("unitfolio"), name);
		};
		QCOMPARE(saved(), QStringList(QStringLiteral("1")));

		m_project->undoStack()->push(new RemoveDiagramCommand(m_project, folio));
		auto *remove = ElementAutoNumSchemeCommand::remove(m_project, name);
		QVERIFY(remove);
		m_project->undoStack()->push(remove);
		m_project->undoStack()->undo();
		m_project->undoStack()->undo();
		QCOMPARE(saved(), QStringList(QStringLiteral("1")));
		QCOMPARE(folio->m_elmt_unitfolio_max.value(name), saved());
	}
};

QET_APP_TEST_MAIN(tst_autonumonestep)
#include "tst_autonumonestep.moc"
