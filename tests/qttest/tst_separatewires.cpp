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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"
#include "conductorsegment.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetmessagebox.h"
#include "qetproject.h"
#include "undocommand/separatewirescommand.h"
#include "wirelanes.h"

#include <QUndoStack>

/**
	Edit > Align > Separate overlapping wires, on a real folio: the fuses
	of motor_branches.qet wired pole to pole over the top, as a user pulls
	the wires with the mouse.
*/
class tst_separatewires : public QObject
{
	Q_OBJECT

		//The terminals on top of the fuses, three by three from the left
	static QList<Terminal *> tops(Diagram *folio)
	{
		QList<Terminal *> result;
		qreal highest = 1e9;
		for (Element *element : folio->elements())
			for (Terminal *t : element->terminals())
				highest = qMin(highest, t->dockConductor().y());
		for (Element *element : folio->elements())
			for (Terminal *t : element->terminals())
				if (t->orientation() == Qet::North && t->dockConductor().y() < highest + 5)
					result << t;
		std::sort(result.begin(), result.end(), [](Terminal *a, Terminal *b) {
			return a->dockConductor().x() < b->dockConductor().x();
		});
		return result;
	}

	static QList<Conductor *> wire(Diagram *folio, int from, int to)
	{
		const QList<Terminal *> t = tops(folio);
		QList<Conductor *> result;
		for (int pole = 0; pole < 3; ++pole) {
			auto *conductor = new Conductor(t.value(3 * from + pole), t.value(3 * to + pole));
			folio->addItem(conductor);
			conductor->updatePath();
			result << conductor;
		}
		return result;
	}

		//The height of the long horizontal piece
	static qreal lane(Conductor *conductor)
	{
		qreal y = 0, longest = 0;
		for (ConductorSegment *s : conductor->segmentsList())
			if (s->isHorizontal() && qAbs(s->length()) > longest) {
				longest = qAbs(s->length());
				y = conductor->mapToScene(s->firstPoint()).y();
			}
		return y;
	}

	static QSet<qreal> lanes(const QList<Conductor *> &wires)
	{
		QSet<qreal> result;
		for (Conductor *c : wires)
			result << lane(c);
		return result;
	}

	static QString fixture() { return QFINDTESTDATA("fixtures/motor_branches.qet"); }

private slots:
	void initTestCase()
	{
		QET::QetMessageBox::setNonInteractive(true);
		QVERIFY(QetAppTest::view());
	}

	void wholeSheetInOneUndoStep()
	{
		QETProject project(fixture());
		Diagram *folio = project.diagrams().value(0);
		QVERIFY(folio);
		QCOMPARE(tops(folio).size(), 12);
		const QList<Conductor *> wires = wire(folio, 0, 2);
		QCOMPARE(lanes(wires).size(), 1);
		const QPainterPath before = wires.first()->path();

		const int steps = folio->undoStack().count();
		const SeparateWires::Outcome outcome = SeparateWires::run(folio);
			//The crooked wires further down the branches overlap as well
		QVERIFY(outcome.moved >= 2);
		QCOMPARE(outcome.left, 0);
		QCOMPARE(lanes(wires).size(), 3);
		QCOMPARE(folio->undoStack().count(), steps + 1);
		const QPainterPath after = wires.first()->path();

		folio->undoStack().undo();
		QCOMPARE(lanes(wires).size(), 1);
		QCOMPARE(wires.first()->path(), before);
		folio->undoStack().redo();
		QCOMPARE(lanes(wires).size(), 3);
		QCOMPARE(wires.first()->path(), after);

			//Nothing left to do: no undo step either
		QCOMPARE(SeparateWires::run(folio).moved, 0);
		QCOMPARE(folio->undoStack().count(), steps + 1);
	}

		//With nothing selected only wires on top of another one move: on
		//page 3 of examples/perceuse.qet two of them, and none of the many
		//wires that make room in between
	void wiresClearOfOthersStay()
	{
		const QString path = QFINDTESTDATA("../../examples/perceuse.qet");
		if (path.isEmpty())
			QSKIP("examples/perceuse.qet not found");
		QETProject project(path);
		project.buildFolios(project.diagrams());
		Diagram *folio = project.diagrams().value(2);
		QVERIFY(folio);
		folio->clearSelection();
		const QList<Conductor *> all = folio->conductors();
		QSet<Conductor *> overlapping;
		for (Conductor *c : all) {
			const QList<QPointF> mine = WireLanes::corners(c->scenePoints());
			for (Conductor *other : all)
				if (other != c && !c->relatedPotentialConductors(false).contains(other)) {
					const QList<QPointF> theirs = WireLanes::corners(other->scenePoints());
					for (int i = 0; i + 1 < mine.size(); ++i)
						for (int k = 0; k + 1 < theirs.size(); ++k)
							if (WireLanes::onTop(WireLanes::run(mine, i), WireLanes::run(theirs, k)))
								overlapping << c;
				}
		}
		QHash<Conductor *, QList<QPointF>> before;
		for (Conductor *c : all)
			before.insert(c, c->scenePoints());

		const SeparateWires::Outcome outcome = SeparateWires::run(folio);
		QCOMPARE(outcome.left, 0);
		QVERIFY(outcome.moved > 0);
		for (Conductor *c : all)
			if (!overlapping.contains(c))
				QCOMPARE(c->scenePoints(), before.value(c));
	}

	void onlyTheSelectedWires()
	{
		QETProject project(fixture());
		Diagram *folio = project.diagrams().value(0);
		const QList<Conductor *> wires = wire(folio, 0, 2);
		const qreal shared = lane(wires.first());
		wires.at(1)->setSelected(true);
		SeparateWires::run(folio);
		QCOMPARE(lane(wires.at(0)), shared);
		QCOMPARE(lane(wires.at(2)), shared);
		QVERIFY(lane(wires.at(1)) < shared);
	}

	void aBusKeepsItsLanes()
	{
		QETProject project(fixture());
		Diagram *folio = project.diagrams().value(0);
		const QList<Conductor *> first = wire(folio, 0, 1), second = wire(folio, 1, 3);
		SeparateWires::run(folio);
		QCOMPARE(lanes(first + second).size(), 3);
		for (int pole = 0; pole < 3; ++pole)
			QCOMPARE(lane(first.at(pole)), lane(second.at(pole)));
	}

		//One more breaker wired to the first one later: the same lanes
	void laterWiresJoinTheLanes()
	{
		QETProject project(fixture());
		Diagram *folio = project.diagrams().value(0);
		const QList<Conductor *> first = wire(folio, 0, 2);
		SeparateWires::run(folio);
		const QList<Conductor *> later = wire(folio, 0, 3);
		QCOMPARE(lanes(later).size(), 1);
		QList<qreal> before;
		for (Conductor *c : first)
			before << lane(c);
		SeparateWires::run(folio);
		for (int pole = 0; pole < 3; ++pole) {
			QCOMPARE(lane(first.at(pole)), before.at(pole));
			QCOMPARE(lane(later.at(pole)), before.at(pole));
		}
	}

		//Move symbols as a drag with the mouse does, in steps
	static void move(Diagram *folio, const QList<Element *> &symbols, const QPointF &by)
	{
		folio->clearSelection();
		for (Element *element : symbols)
			element->setSelected(true);
		folio->elementsMover().beginMovement(folio);
		for (int i = 0; i < 10; ++i)
			folio->elementsMover().continueMovement(by / 10);
		folio->elementsMover().endMovement();
		folio->clearSelection();
	}

		//Paths pressed flat on their terminals, as earlier versions left
		//them, come apart again
	void flatWiresComeApart()
	{
		QETProject project(fixture());
		Diagram *folio = project.diagrams().value(0);
		const QList<Conductor *> wires = wire(folio, 0, 2) + wire(folio, 0, 3);
		move(folio, {tops(folio).at(6)->parentElement(), tops(folio).at(9)->parentElement()}, QPointF(0, 40));
		for (Conductor *c : wires) {
			const QPointF a = c->terminal1->dockConductor(), b = c->terminal2->dockConductor();
			QVERIFY(c->setPathPoints({a, a, QPointF(b.x(), a.y()), b}));
		}
		for (Conductor *c : wires)
			c->setSelected(true);
		QCOMPARE(SeparateWires::run(folio).left, 0);
		QCOMPARE(lanes(wires).size(), 3);
		for (int pole = 0; pole < 3; ++pole)
			QCOMPARE(lane(wires.at(pole)), lane(wires.at(pole + 3)));
	}

		//It works on the whole sheet, so it needs no selection
	void enabledWithoutSelection()
	{
		QAction *action = QetAppTest::action("separate_wires");
		QVERIFY(action);
		QetAppTest::diagram()->clearSelection();
		QTest::qWait(300);
		QVERIFY(action->isEnabled());
		QVERIFY(!QetAppTest::action("align_left")->isEnabled());
		QVERIFY(!QetAppTest::action("snap_selection_to_grid")->isEnabled());
	}
};

QET_APP_TEST_MAIN(tst_separatewires)

#include "tst_separatewires.moc"
