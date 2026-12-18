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

#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "conductorsegment.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include <QetGraphicsItemModeler/qetgraphicshandleritem.h>
#include "qetproject.h"

/**
	Forum topic 3274: a wire leaves a terminal by a short stub in the
	direction the terminal faces. Dragging a segment level with the
	terminal, or past it, used to leave the wire running out along the
	stub and straight back over it, a dead-end line sticking out of the
	terminal. The stub is taken out of the path in that case.
*/
class tst_conductorstub : public QObject
{
	Q_OBJECT

		/// A 20 x 20 symbol with a connection on its top and on its bottom
	static Element *place(QETProject &project, Diagram *diagram, const QPointF &pos)
	{
		auto *collection = project.embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/coil.elmt"))) {
			QDomDocument document;
			document.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"simple\" width=\"20\" height=\"20\" "
				"hotspot_x=\"10\" hotspot_y=\"10\"><names><name lang=\"en\">coil</name></names>"
				"<description><rect x=\"0\" y=\"0\" width=\"20\" height=\"20\" "
				"style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
				"<terminal x=\"10\" y=\"0\" orientation=\"n\"/>"
				"<terminal x=\"10\" y=\"20\" orientation=\"s\"/>"
				"</description></definition>"));
			collection->addElementDefinition(QStringLiteral("import"), QStringLiteral("coil"),
											 document.documentElement());
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/coil.elmt"), &project),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		/// The north-facing connection of each of two symbols, one up-left of the other
	static Conductor *topToTop(QETProject &project, Diagram *diagram)
	{
		Element *first = place(project, diagram, QPointF(100, 100));
		Element *second = place(project, diagram, QPointF(300, 200));
		if (!first || !second || first->terminals().size() < 2 || second->terminals().size() < 2)
			return nullptr;
		const auto top = [](Element *element) -> Terminal * {
			for (Terminal *terminal : element->terminals())
				if (terminal->orientation() == Qet::North) return terminal;
			return nullptr;
		};
		if (!top(first) || !top(second)) return nullptr;
		auto *conductor = new Conductor(top(first), top(second));
		diagram->addItem(conductor);
		return conductor;
	}

		/// The movable horizontal segment, which the middle handle drags
	static ConductorSegment *horizontalSegment(Conductor *conductor)
	{
		for (ConductorSegment *segment : conductor->segmentsList())
			if (segment->isHorizontal() && !segment->isStatic()) return segment;
		return nullptr;
	}

		/// Drag the middle handle of the horizontal segment down to height
		/// @p y with the mouse: select the wire, press on the handle, move a
		/// grid step at a time, release
	static bool dragDownTo(Diagram *diagram, Conductor *conductor, qreal y)
	{
		const ConductorSegment *horizontal = horizontalSegment(conductor);
		if (!horizontal) return false;
		conductor->setSelected(true);
		const QPointF grab = conductor->mapToScene(horizontal->middle());
		QetGraphicsHandlerItem *handler = nullptr;
		for (QGraphicsItem *item : diagram->items())
			if (item->type() == QetGraphicsHandlerItem::Type
					&& QLineF(item->scenePos(), grab).length() < 1.0)
				handler = static_cast<QetGraphicsHandlerItem *>(item);
		if (!handler) return false;

		const auto send = [diagram, handler](QEvent::Type type, const QPointF &at) {
			QGraphicsSceneMouseEvent event(type);
			event.setScenePos(at);
			event.setButton(Qt::LeftButton);
			event.setButtons(type == QEvent::GraphicsSceneMouseRelease
							 ? Qt::NoButton : Qt::LeftButton);
			diagram->sendEvent(handler, &event);
		};
		QPointF at = grab;
		send(QEvent::GraphicsSceneMousePress, at);
		for (int step = 0; step < 40 && at.y() < y; ++step) {
			at.ry() += qMin<qreal>(10, y - at.y());
			send(QEvent::GraphicsSceneMouseMove, at);
		}
			// The wire answers the first step with a jog by the terminal, so the
			// pointer is a little ahead of it: more moves to the same spot catch up
		for (int again = 0; again < 3; ++again) send(QEvent::GraphicsSceneMouseMove, at);
		send(QEvent::GraphicsSceneMouseRelease, at);
		return true;
	}

		/// Whether the wire runs out of a point and straight back over itself
	static bool doublesBack(Conductor *conductor)
	{
		const QList<ConductorSegment *> segments = conductor->segmentsList();
		for (int i = 1; i < segments.size(); ++i) {
			const QPointF a = segments.at(i - 1)->secondPoint() - segments.at(i - 1)->firstPoint();
			const QPointF b = segments.at(i)->secondPoint() - segments.at(i)->firstPoint();
			if (QPointF::dotProduct(a, b) < 0 && (qFuzzyIsNull(a.x()) == qFuzzyIsNull(b.x())))
				return true;
		}
		return false;
	}

	private slots:
		/// The wire as drawn by default has the stubs, and none doubles back
	void defaultPathKeepsItsStubs()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		QCOMPARE(conductor->segmentsList().size(), 4);
		QVERIFY(!doublesBack(conductor));
	}

		/// Dragged level with the terminal: the wire leaves it sideways
	void dragLevelWithTerminalDropsStub()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		QVERIFY(dragDownTo(diagram, conductor, 100));
		QVERIFY(!doublesBack(conductor));
		const ConductorSegment *first = conductor->segmentsList().first();
		QVERIFY(first->isHorizontal());
		QCOMPARE(first->firstPoint(), conductor->terminal1->dockConductor() - conductor->pos());
	}

		/// Dragged below the terminal: nothing sticks out of the terminal
	void dragPastTerminalDropsStub()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		QVERIFY(dragDownTo(diagram, conductor, 130));
		QVERIFY(!doublesBack(conductor));
		const QList<ConductorSegment *> segments = conductor->segmentsList();
		const QPointF dock = segments.first()->firstPoint();
			// the first segment leaves the terminal downwards, not out along the stub
		QVERIFY(segments.first()->secondPoint().y() > dock.y());
	}

		/// A drag that stays on the terminal's side keeps the stub
	void dragAwayFromTerminalKeepsStub()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		QVERIFY(conductor->moveSegment(conductor->segmentsList().indexOf(horizontalSegment(conductor)), 0, -20));
		const ConductorSegment *first = conductor->segmentsList().first();
		QVERIFY(first->isVertical());
		QVERIFY(first->secondPoint().y() < first->firstPoint().y());
		QVERIFY(!doublesBack(conductor));
	}

		/// One undo puts the wire back as it was, stub and all, and redo
		/// brings the dragged path back
	void undoRestoresTheStub()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		const auto path = [conductor]() {
			QStringList points;
			for (ConductorSegment *segment : conductor->segmentsList())
				points << QStringLiteral("%1,%2-%3,%4").arg(segment->firstPoint().x())
					.arg(segment->firstPoint().y()).arg(segment->secondPoint().x())
					.arg(segment->secondPoint().y());
			return points;
		};
		const QStringList before = path();
		QVERIFY(dragDownTo(diagram, conductor, 130));
		const QStringList dragged = path();
		QVERIFY(dragged != before);
		diagram->undoStack().undo();
		QCOMPARE(path(), before);
		diagram->undoStack().redo();
		QCOMPARE(path(), dragged);
	}

		/// Moving a segment from a script ends the same way
	void scriptedMoveDropsStub()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		for (int step = 0; step < 40 && horizontalSegment(conductor)
				&& horizontalSegment(conductor)->firstPoint().y() < 130; ++step)
			QVERIFY(conductor->moveSegment(conductor->segmentsList().indexOf(
				horizontalSegment(conductor)), 0, 10));
		QVERIFY(!doublesBack(conductor));
	}

		/// A wire that already doubles back, as an older project may have it,
		/// is not rewritten by a move that changes nothing
	void oldDoubledBackWireIsLeftAlone()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		const QPointF from = conductor->terminal1->dockConductor();
		const QPointF to = conductor->terminal2->dockConductor();
		QVERIFY(conductor->setPathPoints({from, from + QPointF(0, -10), from + QPointF(0, 10),
										  QPointF(to.x(), from.y() + 10), to + QPointF(0, -10), to}));
		QVERIFY(doublesBack(conductor));
		const QList<ConductorSegment *> before = conductor->segmentsList();
		QList<QPointF> points;
		for (ConductorSegment *segment : before) points << segment->secondPoint();
		QVERIFY(conductor->moveSegment(2, 0, 0));
		QList<QPointF> after;
		for (ConductorSegment *segment : conductor->segmentsList()) after << segment->secondPoint();
		QCOMPARE(after, points);
	}

		/// Moving the symbol afterwards leaves a sound wire: it still joins the
		/// two connections, with right-angle segments only
	void movingASymbolAfterTheDropKeepsTheWireSound()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = topToTop(project, diagram);
		QVERIFY(conductor);
		QVERIFY(dragDownTo(diagram, conductor, 100));
		for (const QPointF &move : {QPointF(0, 40), QPointF(-60, 0), QPointF(0, -120)}) {
			Element *element = conductor->terminal2->parentElement();
			element->setPos(element->pos() + move);
			const QList<ConductorSegment *> segments = conductor->segmentsList();
			QVERIFY(!segments.isEmpty());
			QCOMPARE(conductor->mapToScene(segments.first()->firstPoint()),
					 conductor->terminal1->dockConductor());
			QCOMPARE(conductor->mapToScene(segments.last()->secondPoint()),
					 conductor->terminal2->dockConductor());
			for (const ConductorSegment *segment : segments)
				QVERIFY(segment->isHorizontal() || segment->isVertical());
			QVERIFY(!doublesBack(conductor));
		}
	}
};

QET_APP_TEST_MAIN(tst_conductorstub)
#include "tst_conductorstub.moc"
