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
#include "undocommand/alignselectioncommand.h"

#include <QUndoStack>

/**
	"Align to this item" on a real folio: the clicked symbol stays, the
	others line up on it, one undo puts them back.
*/
class tst_alignreference : public QObject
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
		place(QPointF(250, 140));
		place(QPointF(400, 60));
	}

	void init()
	{
		m_diagram->undoStack().clear();
		m_diagram->clearSelection();
		for (int i = 0 ; i < m_elements.size() ; ++i)
			m_elements.at(i)->setPos(m_start.at(i));
		m_diagram->clearSelection();
		for (Element *e : std::as_const(m_elements))
			e->setSelected(true);
	}

	void othersJoinTheMiddleOne()
	{
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::AlignHCenter,
							  nullptr, m_elements.at(1));
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(1)->pos(), m_start.at(1)); // the reference stays
		QCOMPARE(m_elements.at(0)->pos().x(), 250.0);
		QCOMPARE(m_elements.at(2)->pos().x(), 250.0);
		QCOMPARE(m_elements.at(0)->pos().y(), 100.0);     // across only
		m_diagram->undoStack().undo();
		for (int i = 0 ; i < 3 ; ++i)
			QCOMPARE(m_elements.at(i)->pos(), m_start.at(i));
	}

	// Without a reference the same command still meets in the middle
	void noReferenceStillUsesTheSelection()
	{
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::AlignHCenter);
		m_diagram->undoStack().push(command);
		// the mean of 100, 250 and 400 is 250: the outer ones come to it
		QCOMPARE(m_elements.at(0)->pos().x(), 250.0);
		QCOMPARE(m_elements.at(2)->pos().x(), 250.0);
	}

	void referenceIsTheSymbolWhateverItIsAskedAbout()
	{
		// the first symbol as reference, aligning left: the others come to its left edge
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::AlignLeft,
							  nullptr, m_elements.at(0));
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(0)->pos(), m_start.at(0));
		QCOMPARE(m_elements.at(1)->pos().x(), 100.0);
		QCOMPARE(m_elements.at(2)->pos().x(), 100.0);
	}

	// The reference is off the grid: it must not move, and the others must
	// meet it exactly, not the nearest grid point
	void anOffGridReferenceStaysAndIsMetExactly()
	{
		m_elements.at(1)->QGraphicsItem::setPos(253, 140); // Element::setPos would snap it
		QCOMPARE(m_elements.at(1)->pos(), QPointF(253, 140)); // the fixture really is off the grid
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::AlignHCenter,
							  nullptr, m_elements.at(1));
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(1)->pos(), QPointF(253, 140));
		QCOMPARE(m_elements.at(0)->pos().x(), 253.0);
		QCOMPARE(m_elements.at(2)->pos().x(), 253.0);
	}

	// A locked symbol is a fine reference: the others line up on it. It is
	// the left-most one, so the selection's own average (250) is not the answer
	void aLockedReferenceStillCounts()
	{
		m_elements.at(0)->setMovable(false);
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::AlignHCenter,
							  nullptr, m_elements.at(0));
		QCOMPARE(command->lockedCount(), 1);
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(0)->pos(), m_start.at(0));
		QCOMPARE(m_elements.at(1)->pos().x(), 100.0);
		QCOMPARE(m_elements.at(2)->pos().x(), 100.0);
		m_elements.at(0)->setMovable(true);
	}

	// One movable symbol and a locked reference still has something to do
	void oneMovableOneLockedReference()
	{
		m_elements.at(1)->setMovable(false);
		m_elements.at(2)->setSelected(false);
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::AlignHCenter,
							  nullptr, m_elements.at(1));
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(0)->pos().x(), 250.0);
		m_elements.at(1)->setMovable(true);
	}

	// A reference that is not selected is ignored, not a crash
	void aReferenceOutsideTheSelectionIsIgnored()
	{
		m_elements.at(2)->setSelected(false);
		auto *command = new AlignSelectionCommand(m_diagram, AlignSelectionCommand::AlignLeft,
							  nullptr, m_elements.at(2));
		QVERIFY(command->isValid());
		m_diagram->undoStack().push(command);
		QCOMPARE(m_elements.at(2)->pos(), m_start.at(2));
		QCOMPARE(m_elements.at(0)->pos().x(), m_elements.at(1)->pos().x());
	}
};

QET_APP_TEST_MAIN(tst_alignreference)
#include "tst_alignreference.moc"
