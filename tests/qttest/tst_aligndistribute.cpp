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
#include "qetapptest.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "undocommand/alignselectioncommand.h"

#include <QUndoStack>

/**
	Distribute horizontally and vertically (#1069 stage 3) on a real folio:
	the outer two stay, the ones between are spaced evenly, locked items are
	left out, one undo puts everything back.
*/
class tst_aligndistribute : public QObject
{
	Q_OBJECT

	Diagram *m_diagram = nullptr;
	QList<Element *> m_elements;
	QList<QPointF> m_start;

	Element *place(const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/box.elmt"), m_diagram->project()),
			nullptr, &state);
		if (state || !element)
			return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		m_elements << element;
		m_start << pos;
		return element;
	}

private slots:
	void initTestCase()
	{
		m_diagram = QetAppTest::diagram();
		QVERIFY(m_diagram);
		QDomDocument doc;
		doc.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" width="20" height="30" hotspot_x="10" hotspot_y="15">
<names><name lang="en">box</name></names><description>
<terminal x="0" y="15" orientation="s" name="out"/>
<rect x="-10" y="-15" width="20" height="30"/></description></definition>)"));
		QVERIFY(m_diagram->project()->embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"), QStringLiteral("box"), doc.documentElement()));
		place(QPointF(100, 100));
		place(QPointF(130, 100));
		place(QPointF(140, 100));
		place(QPointF(300, 100));
	}

	void init()
	{
		m_diagram->undoStack().clear();
		m_diagram->clearSelection(); // nothing left over from a test that failed half way
		for (int i = 0 ; i < m_elements.size() ; ++i) {
			m_elements.at(i)->setPos(m_start.at(i));
			m_elements.at(i)->setMovable(true);
			m_elements.at(i)->setSelected(true);
		}
	}

	void spacesTheMiddleOnesAndUndoes()
	{
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::DistributeHorizontally);
		QVERIFY(command->isValid());
		QVERIFY(command->isUneven()); // 200 px, 3 gaps, 10 px grid: 7+7+6 steps
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(0)->pos().x(), 100.0);  // outer two stay
		QCOMPARE(m_elements.at(3)->pos().x(), 300.0);
		QCOMPARE(m_elements.at(1)->pos().x(), 170.0);
		QCOMPARE(m_elements.at(2)->pos().x(), 240.0);
		QCOMPARE(m_elements.at(1)->pos().y(), 100.0);  // along x only
		m_diagram->undoStack().undo();
		for (int i = 0 ; i < 4 ; ++i)
			QCOMPARE(m_elements.at(i)->pos(), m_start.at(i));
	}

	// A locked symbol is left where it is and counted; the rest are spaced
	void aLockedMiddleOneStaysPut()
	{
		m_elements.at(1)->setMovable(false);
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::DistributeHorizontally);
		QCOMPARE(command->lockedCount(), 1);
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(1)->pos(), m_start.at(1));
		QCOMPARE(m_elements.at(2)->pos().x(), 200.0);
	}

	void twoItemsAreNotEnough()
	{
		m_elements.at(2)->setSelected(false);
		m_elements.at(3)->setSelected(false);
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::DistributeHorizontally);
		QVERIFY(!command->isValid());
		QCOMPARE(command->itemCount(), 2);
		delete command;
	}

	void alreadyEvenIsNotAnUndoStep()
	{
		m_elements.at(1)->setPos(170, 100);
		m_elements.at(2)->setPos(240, 100);
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::DistributeHorizontally);
		QVERIFY(!command->isValid());
		delete command;
	}

	// Free texts are spaced by their edges, and the outer two stay put even
	// when they are off the grid (the rounding is for the ones that move)
	void textsKeepTheirOffGridEnds()
	{
		for (Element *e : std::as_const(m_elements))
			e->setSelected(false);
		QList<IndependentTextItem *> texts;
		for (qreal x : {103.0, 150.0, 300.0}) {
			auto *text = new IndependentTextItem(QStringLiteral("T"));
			m_diagram->addItem(text);
			text->setPos(x, 300);
			text->setSelected(true);
			texts << text;
		}
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::DistributeHorizontally);
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(texts.at(0)->pos().x(), 103.0);
		QCOMPARE(texts.at(2)->pos().x(), 300.0);
		QVERIFY(texts.at(1)->pos().x() > 103.0 && texts.at(1)->pos().x() < 300.0);
		m_diagram->undoStack().clear(); // the command holds these items
		qDeleteAll(texts);
	}

	// Two locked out of four leave two pieces: the message must say "at least three"
	void lockedOnesAreNotCounted()
	{
		m_elements.at(1)->setMovable(false);
		m_elements.at(2)->setMovable(false);
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::DistributeHorizontally);
		QVERIFY(!command->isValid());
		QCOMPARE(command->itemCount(), 2);
		QCOMPARE(command->lockedCount(), 2);
		delete command;
	}

	void verticalToo()
	{
		for (int i = 0 ; i < 4 ; ++i)
			m_elements.at(i)->setPos(100, m_start.at(i).x());
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::DistributeVertically);
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(1)->pos().y(), 170.0);
		QCOMPARE(m_elements.at(1)->pos().x(), 100.0);
	}
};

QET_APP_TEST_MAIN(tst_aligndistribute)
#include "tst_aligndistribute.moc"
