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
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramevent/diagrameventaddpaste.h"
#include "diagramview.h"
#include "elementsmover.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/projectconfigpages.h"
#include "undocommand/alignselectioncommand.h"
#include "undocommand/branchlayoutcommand.h"
#include "undocommand/keepwireroutescommand.h"
#include "undocommand/rotateselectioncommand.h"
#include "wireroute.h"

#include <QetGraphicsItemModeler/qetgraphicshandleritem.h>

#include <QCheckBox>
#include <QGraphicsSceneMouseEvent>
#include <QTemporaryDir>
#include <QUndoStack>

/**
	The project setting "Keep the route of a wire when a symbol moves"
	(QETProject::keepsWireRoutes()): a shaped wire changes only next to the
	symbol that moved, and an end that comes back finds the same route.
*/
class tst_wireroutes : public QObject
{
	Q_OBJECT

	using Points = QList<QPointF>;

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
				"<terminal x=\"10\" y=\"0\" orientation=\"n\" "
				"uuid=\"{6d2a0e43-7b51-4a8e-9a5f-0c1f2d3e4a01}\"/>"
				"<terminal x=\"10\" y=\"20\" orientation=\"s\" "
				"uuid=\"{6d2a0e43-7b51-4a8e-9a5f-0c1f2d3e4a02}\"/>"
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

	static Terminal *top(Element *element)
	{
		for (Terminal *terminal : element->terminals())
			if (terminal->orientation() == Qet::North) return terminal;
		return nullptr;
	}

	static Terminal *bottom(Element *element)
	{
		for (Terminal *terminal : element->terminals())
			if (terminal->orientation() == Qet::South) return terminal;
		return nullptr;
	}

		/// A wire from the top of a symbol up, over, down, over and down to
		/// the top of another: four corners
	struct Shaped {
		Element *first = nullptr, *second = nullptr;
		Conductor *wire = nullptr;
		Points route;
	};
	static Shaped shaped(QETProject &project, Diagram *diagram)
	{
		Shaped s;
		s.first = place(project, diagram, {100, 300});
		s.second = place(project, diagram, {400, 300});
		if (!s.first || !s.second) return s;
		s.wire = new Conductor(top(s.first), top(s.second));
		diagram->addItem(s.wire);
		const QPointF a = top(s.first)->dockConductor(), b = top(s.second)->dockConductor();
		s.route = {a, {a.x(), 100}, {250, 100}, {250, 180}, {b.x(), 180}, b};
		if (!s.wire->setPathPoints(s.route)) s.wire = nullptr;
		return s;
	}
	static Points drawn(const Conductor *wire)
	{
		Points points;
		for (const QPointF &p : wire->pathPoints()) points << wire->mapToScene(p);
		return points;
	}
		/// As the mouse does: several steps, then the drop, one undo step
	static void drag(Diagram *diagram, const QList<Element *> &elements, const QPointF &by)
	{
		diagram->clearSelection();
		for (Element *element : elements) element->setSelected(true);
		ElementsMover mover;
		mover.beginMovement(diagram);
		for (int i = 0 ; i < 4 ; ++i) mover.continueMovement(by / 4);
		mover.endMovement();
	}

		/// One symbol above another and a straight wire between them
	static Shaped straight(QETProject &project, Diagram *diagram)
	{
		Shaped s;
		s.first = place(project, diagram, {100, 100});
		s.second = place(project, diagram, {100, 200});
		if (!s.first || !s.second) return s;
		s.wire = new Conductor(bottom(s.first), top(s.second));
		diagram->addItem(s.wire);
		s.route = {{110, 120}, {110, 150}, {110, 200}};
		if (!s.wire->setPathPoints(s.route)) s.wire = nullptr;
		return s;
	}
		/// A wire up from a symbol and to the left to one that is turned
	static Shaped corner(QETProject &project, Diagram *diagram)
	{
		Shaped s;
		s.first = place(project, diagram, {100, 300});
		s.second = place(project, diagram, {60, 90});
		if (!s.first || !s.second) return s;
			//Turned, it is no longer the one that faces up
		Terminal *end = top(s.second);
		s.second->setRotation(90);
		s.wire = new Conductor(top(s.first), end);
		diagram->addItem(s.wire);
		s.route = {{110, 300}, {110, 290}, {110, 100}, {70, 100}, {60, 100}};
		if (!s.wire->setPathPoints(s.route)) s.wire = nullptr;
		return s;
	}
	static bool endsAtItsTerminals(const Conductor *wire)
	{
		const Points points = drawn(wire);
		return points.size() > 1
				&& QLineF(points.first(), wire->terminal1->dockConductor()).length() < 0.01
				&& QLineF(points.last(), wire->terminal2->dockConductor()).length() < 0.01;
	}
	static Points shifted(Points points, const QPointF &by)
	{
		for (QPointF &point : points) point += by;
		return points;
	}
		/// The points where the wire turns, and its ends
	static Points turns(const Points &points)
	{
		Points kept;
		for (int i = 0 ; i < points.size() ; ++i) {
			const bool between = i && i + 1 < points.size()
					&& (qAbs(points.at(i - 1).x() - points.at(i + 1).x()) < 0.01
						|| qAbs(points.at(i - 1).y() - points.at(i + 1).y()) < 0.01);
			if (!between) kept << points.at(i);
		}
		return kept;
	}

private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }

	void onlyThePartNextToTheEndChanges_data()
	{
		QTest::addColumn<Points>("route");
		QTest::addColumn<int>("o1");
		QTest::addColumn<int>("o2");
		QTest::addColumn<QPointF>("moved1");
		QTest::addColumn<QPointF>("moved2");
		QTest::addColumn<Points>("expected");
		const int n = Qet::North, e = Qet::East, s = Qet::South, w = Qet::West;
		const Points stairs {{0, 0}, {50, 0}, {50, 40}, {90, 40}, {90, 80}, {200, 80}};
		const QPointF none;

		QTest::newRow("nothing moved") << stairs << e << w << none << none << stairs;
			//One after the other: moved together, the whole route goes along
			//(Conductor::translateRoute()) and neither end has moved
		QTest::newRow("both alike") << stairs << e << w << QPointF(7, 9) << QPointF(7, 9)
				<< Points{{7, 9}, {50, 9}, {50, 40}, {90, 40}, {90, 89}, {207, 89}};
		QTest::newRow("first end") << stairs << e << w << QPointF(-20, 10) << none
				<< Points{{-20, 10}, {50, 10}, {50, 40}, {90, 40}, {90, 80}, {200, 80}};
		QTest::newRow("last end") << stairs << e << w << none << QPointF(30, 20)
				<< Points{{0, 0}, {50, 0}, {50, 40}, {90, 40}, {90, 100}, {230, 100}};
		QTest::newRow("each its own way") << stairs << e << w << QPointF(0, 10) << QPointF(0, -5)
				<< Points{{0, 10}, {50, 10}, {50, 40}, {90, 40}, {90, 75}, {200, 75}};
			//Past its corner: the line after it is pushed ahead
		QTest::newRow("past the corner") << stairs << e << w << QPointF(60, 0) << none
				<< Points{{60, 0}, {70, 0}, {70, 40}, {90, 40}, {90, 80}, {200, 80}};
			//A terminal that does not face its line has no side to be on
		QTest::newRow("not facing") << stairs << n << w << QPointF(60, 0) << none
				<< Points{{60, 0}, {50, 0}, {50, 40}, {90, 40}, {90, 80}, {200, 80}};
			//The short line out of a terminal goes along with it
		QTest::newRow("line out of the terminal")
				<< Points{{0, 0}, {0, 10}, {0, 60}, {80, 60}, {80, 90}} << s << n
				<< QPointF(5, 5) << none
				<< Points{{5, 5}, {5, 15}, {5, 60}, {80, 60}, {80, 90}};
		QTest::newRow("one corner") << Points{{0, 0}, {60, 0}, {60, 50}} << e << n
				<< QPointF(0, 10) << QPointF(20, 0) << Points{{0, 10}, {80, 10}, {80, 50}};
		QTest::newRow("one corner, passed") << Points{{0, 0}, {60, 0}, {60, 50}} << e << n
				<< QPointF(80, 0) << none << Points{};

		const Points line {{0, 0}, {100, 0}};
		QTest::newRow("straight, longer") << line << e << w << QPointF(-30, 0) << none
				<< Points{{-30, 0}, {100, 0}};
		QTest::newRow("straight, first end aside") << line << e << w << QPointF(0, 20) << none
				<< Points{{0, 20}, {10, 20}, {10, 0}, {100, 0}};
		QTest::newRow("straight, last end aside") << line << e << w << none << QPointF(0, 20)
				<< Points{{0, 0}, {90, 0}, {90, 20}, {100, 20}};
		QTest::newRow("straight, passed") << line << e << w << QPointF(150, 0) << none << Points{};
			//Points between the end and its corner do not pass it
		QTest::newRow("point on the line, one corner")
				<< Points{{0, 0}, {40, 0}, {60, 0}, {60, 50}} << e << n
				<< QPointF(30, 0) << none << Points{{30, 0}, {60, 0}, {60, 50}};
		QTest::newRow("point on the line")
				<< Points{{0, 0}, {40, 0}, {50, 0}, {50, 40}, {90, 40}} << e << w
				<< QPointF(20, 5) << none << Points{{20, 5}, {50, 5}, {50, 40}, {90, 40}};
			//Imported ends may lie a little off the line: that is no move
		QTest::newRow("ends off the grid") << Points{{0, 0.4}, {100, 0.4}} << e << w
				<< QPointF(-10, 0) << none << Points{{-10, 0.4}, {100, 0.4}};
			//Whichever end the wire was drawn from
		QTest::newRow("point on the line, other end")
				<< Points{{0, 0}, {40, 0}, {60, 0}, {60, 50}} << e << n
				<< none << QPointF(-30, 0) << Points{{0, 0}, {30, 0}, {30, 50}};
		QTest::newRow("ends meet, straight")
				<< Points{{0, 0}, {30, 0}, {80, 0}} << e << w
				<< QPointF(80, 0) << none << Points{};
		QTest::newRow("ends meet, one corner")
				<< Points{{0, 200}, {0, 0}, {-50, 0}} << n << e
				<< none << QPointF(50, 200) << Points{};
			//The next line keeps its points between its corners
		const Points level {{0, 0}, {0, 40}, {90, 40}, {200, 40}, {200, 140}};
		QTest::newRow("corner passes a point") << level << s << n
				<< QPointF(130, 0) << none
				<< Points{{130, 0}, {130, 40}, {200, 40}, {200, 140}};
		QTest::newRow("corner passes the next one") << level << s << n
				<< QPointF(250, 0) << none
				<< Points{{250, 0}, {250, 40}, {200, 40}, {200, 140}};
			//No line goes back over the one before it
		QTest::newRow("no tail")
				<< Points{{0, 0}, {50, 0}, {50, 40}, {20, 40}, {20, 100}, {200, 100}} << e << w
				<< QPointF(0, 40) << none
				<< Points{{0, 40}, {20, 40}, {20, 100}, {200, 100}};
		QTest::newRow("no tail through the symbol")
				<< Points{{0, 0}, {0, 80}, {200, 80}, {200, 0}} << s << s
				<< none << QPointF(-200, -100) << Points{};
		QTest::newRow("on its corner, through the symbol")
				<< Points{{0, 0}, {90, 0}, {90, -70}, {0, -70}, {0, -110}} << e << s
				<< QPointF(90, -70) << none << Points{};
			//A shape of before QET took the tail at a terminal out: the
			//line stays where it was dragged to, past the terminal
		QTest::newRow("a tail at the terminal")
				<< Points{{0, 0}, {0, -10}, {0, 50}, {140, 50}, {140, -100}, {300, -100}, {300, 0}}
				<< n << n << none << QPointF(20, 0)
				<< Points{{0, 0}, {0, 50}, {140, 50}, {140, -100}, {320, -100}, {320, 0}};
		QTest::newRow("its corner twice")
				<< Points{{0, 0}, {0, -40}, {0, -40}, {-80, -40}} << n << e
				<< QPointF(40, 20) << QPointF(-70, -60)
				<< Points{{40, 20}, {40, -100}, {-150, -100}};
			//One line between both ends
		QTest::newRow("no room between the ends")
				<< Points{{0, 0}, {0, 30}, {0, 80}, {100, 80}, {100, 180}} << s << n
				<< none << QPointF(60, -150) << Points{};
		QTest::newRow("pushed by both")
				<< Points{{0, 0}, {0, 20}, {100, 20}, {100, 0}} << s << s
				<< QPointF(0, 30) << QPointF(0, 35)
				<< Points{{0, 30}, {0, 45}, {100, 45}, {100, 35}};
		QTest::newRow("no length") << Points{{5, 5}, {5, 5}} << e << w
				<< QPointF(10, 0) << none << Points{};
	}
	void onlyThePartNextToTheEndChanges()
	{
		QFETCH(Points, route); QFETCH(int, o1); QFETCH(int, o2);
		QFETCH(QPointF, moved1); QFETCH(QPointF, moved2); QFETCH(Points, expected);
		const auto a = Qet::Orientation(o1), b = Qet::Orientation(o2);
		QCOMPARE(WireRoute::followEnds(route, a, b, moved1, moved2), expected);
			//The same seen from the other end
		std::reverse(route.begin(), route.end());
		std::reverse(expected.begin(), expected.end());
		QCOMPARE(WireRoute::followEnds(route, b, a, moved2, moved1), expected);
	}

		/// Off by default, written only when on, kept in both formats
	void theSettingIsSaved()
	{
		QTemporaryDir dir;
		QETProject project;
		project.addNewDiagram();
		QVERIFY(!project.keepsWireRoutes());
		QVERIFY(!project.toXml().toString().contains(QLatin1String("wire_routes")));
		project.setKeepsWireRoutes(true);
		for (const QString &name : {QStringLiteral("a.qet"), QStringLiteral("a.qetdb")}) {
			project.setFilePath(dir.filePath(name));
			QVERIFY2(project.write().isOk(), qPrintable(name));
			QETProject reopened(project.filePath());
			QVERIFY2(reopened.keepsWireRoutes(), qPrintable(name));
			QCOMPARE(reopened.toXml().toString().count(QLatin1String("<wire_routes")), 1);
		}
	}

		/// A symbol dropped where the wire is left without any length
	void theEndsMeet()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = straight(project, diagram);
		QVERIFY(s.wire);
		drag(diagram, {s.first}, {0, 80});
		QVERIFY(endsAtItsTerminals(s.wire));
		project.undoStack()->undo();
		QCOMPARE(turns(drawn(s.wire)), turns(s.route));

			//Both, some steps down and up again
		for (const qreal by : {80, 80, 80, 80, -80, -80, -80, -80}) {
			const Points before = drawn(s.wire);
			drag(diagram, {s.first, s.second}, {0, by});
			QCOMPARE(turns(drawn(s.wire)), turns(shifted(before, {0, by})));
		}

		Element *third = place(project, diagram, {400, 300});
		Element *fourth = place(project, diagram, {350, 100});
		QVERIFY(third && fourth);
		auto *wire = new Conductor(top(third), top(fourth));
		diagram->addItem(wire);
		QVERIFY(wire->setPathPoints({{410, 300}, {410, 100}, {360, 100}}));
		drag(diagram, {fourth}, {50, 200});
		QVERIFY(endsAtItsTerminals(wire));
	}

		/// Turned and moved, so that there is no route left to look at
	void aTurnedSymbolIsMoved()
	{
		{
			QETProject project;
			project.setKeepsWireRoutes(true);
			Diagram *diagram = project.addNewDiagram();
			const Shaped s = corner(project, diagram);
			QVERIFY(s.wire);
			s.second->setRotation(270);
			drag(diagram, {s.second}, {80, 0});
			QVERIFY(endsAtItsTerminals(s.wire));
		}
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = corner(project, diagram);
		QVERIFY(s.wire);
		diagram->clearSelection();
		s.first->setSelected(true);
		s.second->setSelected(true);
		project.undoStack()->push(new RotateSelectionCommand(diagram, 90, nullptr, true));
		QVERIFY(endsAtItsTerminals(s.wire));
		project.undoStack()->undo();
		QCOMPARE(turns(drawn(s.wire)), turns(s.route));
	}

		/// A wire that lost its corner can still be shaped with the mouse
	void aWireWithoutCornersIsTakenHoldOf()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = corner(project, diagram);
		QVERIFY(s.wire);
		drag(diagram, {s.second}, {50, 0});
		const Points before = drawn(s.wire);
		QCOMPARE(turns(before).size(), 2);
		diagram->clearSelection();
		s.wire->setSelected(true);
		QList<QGraphicsItem *> handles;
		for (QGraphicsItem *item : diagram->items())
			if (item->type() == QetGraphicsHandlerItem::Type) handles << item;
		QVERIFY(!handles.isEmpty());
		QGraphicsItem *handle = *std::min_element(handles.cbegin(), handles.cend(),
				[](QGraphicsItem *a, QGraphicsItem *b) {
			const QPointF middle(110, 195);
			return QLineF(a->scenePos(), middle).length() < QLineF(b->scenePos(), middle).length();
		});
		const QPointF from = handle->scenePos();
		const auto send = [diagram, handle](QEvent::Type type, const QPointF &pos) {
			QGraphicsSceneMouseEvent event(type);
			event.setScenePos(pos);
			event.setButton(type == QEvent::GraphicsSceneMouseMove ? Qt::NoButton : Qt::LeftButton);
			event.setButtons(type == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::LeftButton);
			diagram->sendEvent(handle, &event);
		};
		send(QEvent::GraphicsSceneMousePress, from);
		send(QEvent::GraphicsSceneMouseMove, from + QPointF(-40, 0));
		send(QEvent::GraphicsSceneMouseRelease, from + QPointF(-40, 0));
		QVERIFY(endsAtItsTerminals(s.wire));
		QVERIFY(turns(drawn(s.wire)).size() >= 4);
		project.undoStack()->undo();
		QCOMPARE(turns(drawn(s.wire)), turns(before));
	}

		/// The one symbol, then the other by the same amount: two moves of
		/// one end each, the corners between them stay
	void oneAfterTheOther()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		drag(diagram, {s.first}, {20, 20});
		drag(diagram, {s.second}, {20, 20});
		Points expected = s.route;
		expected[0] += QPointF(20, 20);
		expected[1] += QPointF(20, 0);
		expected[4] += QPointF(20, 0);
		expected[5] += QPointF(20, 20);
		QCOMPARE(drawn(s.wire), expected);
	}

		/// Aligned on a third symbol, both move by the same amount
	void alignedTogether()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		Element *third = place(project, diagram, {700, 260});
		QVERIFY(third);
		diagram->clearSelection();
		for (Element *element : {s.first, s.second, third}) element->setSelected(true);
		QUndoStack *stack = project.undoStack();
		stack->push(new AlignSelectionCommand(diagram, AlignSelectionCommand::AlignTop,
											  nullptr, third));
		QCOMPARE(drawn(s.wire), shifted(s.route, {0, -40}));
		stack->undo();
		QCOMPARE(drawn(s.wire), s.route);
		stack->redo();
		QCOMPARE(drawn(s.wire), shifted(s.route, {0, -40}));
			//Moved on from there
		drag(diagram, {s.first}, {-20, 0});
		QCOMPARE(drawn(s.wire).mid(2), shifted(s.route, {0, -40}).mid(2));
	}

		/// Branches spread evenly: a whole branch goes sideways
	void aBranchIsMoved()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		Shaped s;
		s.first = place(project, diagram, {100, 100});
		s.second = place(project, diagram, {100, 260});
		QVERIFY(s.first && s.second);
		s.wire = new Conductor(bottom(s.first), top(s.second));
		diagram->addItem(s.wire);
		s.route = {{110, 120}, {110, 140}, {150, 140}, {150, 220}, {110, 220}, {110, 260}};
		QVERIFY(s.wire->setPathPoints(s.route));
		diagram->clearSelection();
		s.first->setSelected(true);
		s.second->setSelected(true);
		SelectionBranches branches(diagram);
		QUndoCommand *command = branches.spreadCommand({50});
		QVERIFY(command);
		project.undoStack()->push(command);
		QCOMPARE(s.first->pos(), QPointF(150, 100));
		QCOMPARE(s.second->pos(), QPointF(150, 260));
		QCOMPARE(drawn(s.wire), shifted(s.route, {50, 0}));
		project.undoStack()->undo();
		QCOMPARE(drawn(s.wire), s.route);
	}

		/// Duplicated and pasted: the copy has the shape of the original,
		/// also after its next move
	void aCopyHasTheSameRoute()
	{
		Diagram *diagram = QetAppTest::diagram();
		DiagramView *view = QetAppTest::view();
		QVERIFY(diagram && view);
		QETProject &project = *diagram->project();
		project.setKeepsWireRoutes(true);
		const auto off = qScopeGuard([&project] {project.setKeepsWireRoutes(false);});
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);

		const auto select = [&] {
			diagram->clearSelection();
			s.first->setSelected(true);
			s.second->setSelected(true);
			s.wire->setSelected(true);
		};
		QList<Conductor *> known = diagram->conductors();
		const auto copy = [&]() -> Conductor * {
			for (Conductor *wire : diagram->conductors())
				if (!known.contains(wire)) return wire;
			return nullptr;
		};
		const auto check = [&](Conductor *wire) {
			const QPointF by = wire->terminal1->dockConductor()
					- s.wire->terminal1->dockConductor();
			QVERIFY(!by.isNull());
			QCOMPARE(drawn(wire), shifted(s.route, by));
			drag(diagram, {wire->terminal1->parentElement()}, {-20, 0});
			QCOMPARE(drawn(wire).mid(2), shifted(s.route, by).mid(2));
		};

		select();
		view->duplicate(QPoint(3, 5));
		Conductor *wire = copy();
		QVERIFY(wire);
		check(wire);
		if (QTest::currentTestFailed()) return;

		known = diagram->conductors();
		select();
		view->copy();
		auto *paste = new DiagramEventAddPaste(diagram, {300, 400},
											   DiagramEventAddPaste::UnderCursor);
		diagram->setEventInterface(paste);
		for (const QPointF &pos : {QPointF(350, 420), QPointF(500, 480)}) {
			QGraphicsSceneMouseEvent move(QEvent::GraphicsSceneMouseMove);
			move.setScenePos(pos);
			paste->mouseMoveEvent(&move);
		}
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setScenePos({500, 480});
		release.setButton(Qt::LeftButton);
		paste->mouseReleaseEvent(&release);
		wire = copy();
		QVERIFY(wire);
		check(wire);
	}

		/// The same on a folio which was not built when it was switched
	void switchedBeforeTheFolioWasBuilt()
	{
		QTemporaryDir dir;
		const QString file = dir.filePath(QStringLiteral("two.qet"));
		{
			QETProject project;
			project.addNewDiagram();
			QVERIFY(shaped(project, project.addNewDiagram()).wire);
			project.setFilePath(file);
			QVERIFY(project.write().isOk());
		}
		QETProject project(file);
		if (!project.unloadedFolioCount()) QSKIP("All folios are built at once");
		QUndoStack *stack = project.undoStack();
		stack->push(new KeepWireRoutesCommand(&project, true));
		QVERIFY(project.unloadedFolioCount());
		Diagram *diagram = project.diagrams().last();
		QCOMPARE(diagram->conductors().size(), 1);
		Conductor *wire = diagram->conductors().first();
		const Points first = drawn(wire);
		drag(diagram, {wire->terminal1->parentElement()}, {600, 0});
		QVERIFY(wire->moveSegment(2, 30, 0));
		const Points last = drawn(wire);
		for (int times = 0 ; times < 2 ; ++times) {
			for (int i = 0 ; i < 3 ; ++i) stack->undo();
			QCOMPARE(drawn(wire), first);
			for (int i = 0 ; i < 3 ; ++i) stack->redo();
			QCOMPARE(drawn(wire), last);
		}
	}

		/// Switched on, dragged to the other side and shaped there: all
		/// undone and done again, the last shape is still the last
	void switchedAgainAShapeStaysTheLast()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		QUndoStack *stack = project.undoStack();
		stack->push(new KeepWireRoutesCommand(&project, true));
		drag(diagram, {s.first}, {600, 0});
		QVERIFY(s.wire->moveSegment(2, 30, 0));
		const Points last = drawn(s.wire);
		for (int i = 0 ; i < 3 ; ++i) stack->undo();
		for (int i = 0 ; i < 3 ; ++i) stack->redo();
		QCOMPARE(drawn(s.wire), last);
		drag(diagram, {s.second}, {0, 20});
		QCOMPARE(drawn(s.wire).mid(0, 4), last.mid(0, 4));
	}

		/// Off, the change is shared among the lines, as it always was
	void offSharesTheChange()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		drag(diagram, {s.first}, {-40, 40});
		QVERIFY(drawn(s.wire).at(2) != s.route.at(2));
	}

	void aDraggedSymbolLeavesTheFarCorners()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		QCOMPARE(drawn(s.wire), s.route);

		drag(diagram, {s.first}, {-40, 40});
		Points expected = s.route;
		expected[0] += QPointF(-40, 40);
		expected[1] += QPointF(-40, 0);
		QCOMPARE(drawn(s.wire), expected);

			//Both symbols: the wire goes along as it is
		drag(diagram, {s.first, s.second}, {20, 60});
		const Points one = expected;
		for (QPointF &p : expected) p += QPointF(20, 60);
		QCOMPARE(drawn(s.wire), expected);

			//Then the other one
		const Points both = expected;
		drag(diagram, {s.second}, {80, 0});
		expected[5] += QPointF(80, 0);
		expected[4] += QPointF(80, 0);
		QCOMPARE(drawn(s.wire), expected);

		QUndoStack *stack = project.undoStack();
		stack->undo();
		QCOMPARE(drawn(s.wire), both);
		stack->undo();
		QCOMPARE(drawn(s.wire), one);
		stack->undo();
		QCOMPARE(drawn(s.wire), s.route);
		for (int i = 0 ; i < 3 ; ++i) stack->redo();
		QCOMPARE(drawn(s.wire), expected);
	}

		/// Far away and back, through every side of the other symbol
	void comingBackGivesTheSameRoute()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		for (const QPointF &by : {QPointF(600, 0), QPointF(600, -280), QPointF(0, -280), QPointF(40, 40)}) {
			drag(diagram, {s.first}, by);
			QCOMPARE(drawn(s.wire).first(), s.route.first() + by);
			QCOMPARE(drawn(s.wire).last(), s.route.last());
			drag(diagram, {s.first}, -by);
			QCOMPARE(drawn(s.wire), s.route);
		}
	}

		/// A move given up half way
	void aCancelledMoveChangesNothing()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		for (const QList<Element *> &elements : {QList<Element *>{s.first}, QList<Element *>{s.first, s.second}}) {
			diagram->clearSelection();
			for (Element *element : elements) element->setSelected(true);
			ElementsMover mover;
			mover.beginMovement(diagram);
			mover.continueMovement({30, 30});
			QVERIFY(drawn(s.wire) != s.route);
			mover.cancelMovement();
			for (Terminal *t : s.first->terminals()) t->updateConductor();
			QCOMPARE(drawn(s.wire), s.route);
		}
		drag(diagram, {s.second}, {0, 20});
		QCOMPARE(drawn(s.wire).at(2), s.route.at(2));
	}

		/// A wire shaped again after a move, both undone; Reset conductors
		/// and its undo
	void shapingAndResetAreUndone()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		QUndoStack *stack = project.undoStack();
		drag(diagram, {s.first}, {-40, 40});
		const Points moved = drawn(s.wire);
		QVERIFY(s.wire->moveSegment(2, 30, 0));
		const Points reshaped = drawn(s.wire);
		QVERIFY(reshaped != moved);
		drag(diagram, {s.second}, {0, 20});
		QCOMPARE(drawn(s.wire).at(2), reshaped.at(2));
		stack->undo();
		QCOMPARE(drawn(s.wire), reshaped);
		stack->undo();
		QCOMPARE(drawn(s.wire), moved);
		stack->undo();
		QCOMPARE(drawn(s.wire), s.route);

		QHash<Conductor *, ConductorProfilesGroup> profiles {{s.wire, s.wire->profiles()}};
		stack->push(new ResetConductorCommand(profiles));
		QVERIFY(drawn(s.wire) != s.route);
		stack->undo();
		QCOMPARE(drawn(s.wire), s.route);
	}

		/// Switched in the project settings after a move: undone, the wire is
		/// back in every shape it had
	void switchingIsAnUndoStep()
	{
		for (const bool keep : {true, false}) {
			QETProject project;
			project.setKeepsWireRoutes(!keep);
			Diagram *diagram = project.addNewDiagram();
			const Shaped s = shaped(project, diagram);
			QVERIFY(s.wire);
			QUndoStack *stack = project.undoStack();
			drag(diagram, {s.first}, {-40, -20});
			const Points moved = drawn(s.wire);
			QVERIFY(moved != s.route);
			ProjectMainConfigPage page(&project);
			page.findChild<QCheckBox *>(QStringLiteral("keepWireRoutes"))->setChecked(keep);
			page.applyProjectConf();
			QCOMPARE(project.keepsWireRoutes(), keep);
			QCOMPARE(drawn(s.wire), moved);
			drag(diagram, {s.second}, {30, 10});
			const Points last = drawn(s.wire);
			stack->undo();
			QCOMPARE(drawn(s.wire), moved);
			stack->undo();
			QCOMPARE(project.keepsWireRoutes(), !keep);
			QCOMPARE(drawn(s.wire), moved);
			stack->undo();
			QCOMPARE(drawn(s.wire), s.route);
			for (int i = 0 ; i < 3 ; ++i) stack->redo();
			QCOMPARE(project.keepsWireRoutes(), keep);
			QCOMPARE(drawn(s.wire), last);
		}
	}

		/// Replacing a symbol gives the new wire its shape before it is on
		/// the folio
	void aShapeGivenBeforeTheFolioIsKept()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		const ConductorProfilesGroup profiles = s.wire->profiles();
		diagram->removeItem(s.wire);
		s.first->setPos(s.first->pos() + QPointF(-40, 40));
		auto *wire = new Conductor(top(s.first), top(s.second));
		wire->setProfiles(profiles);
		diagram->addItem(wire);
		Points expected = s.route;
		expected[0] += QPointF(-40, 40);
		expected[1] += QPointF(-40, 0);
		QCOMPARE(drawn(wire), expected);
		delete s.wire;
	}

		/// Shaped, moved, shaped again and that undone, all while off: it is
		/// routed automatically then, and stays so when the setting comes on
	void anOldShapeIsNotTakenUpAgain()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		drag(diagram, {s.first}, {500, -80});
		const Points automatic = drawn(s.wire);
		QVERIFY(s.wire->moveSegment(1, 0, -30));
		QVERIFY(drawn(s.wire) != automatic);
		project.undoStack()->undo();
		const Points now = drawn(s.wire);
		project.setKeepsWireRoutes(true);
		s.wire->updatePath();
		QCOMPARE(drawn(s.wire), now);
	}

		/// A line a little off level, as imported ones may be, is no upright
	void aLineALittleOffLevelIsKept()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		s.route[2].ry() += 0.005;
		if (!s.wire->setPathPoints(s.route)) QSKIP("such a route is not taken");
		drag(diagram, {s.second}, {60, 0});
		Points expected = s.route;
		expected[4] += QPointF(60, 0);
		expected[5] += QPointF(60, 0);
		const Points now = drawn(s.wire);
		QCOMPARE(now.size(), expected.size());
		for (int i = 0 ; i < now.size() ; ++i)
			QVERIFY2(QLineF(now.at(i), expected.at(i)).length() < 0.02, qPrintable(QString::number(i)));
	}

		/// Turned, the symbol has its connection below: not through it
	void aTurnedSymbolIsNotCrossed()
	{
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		s.first->setRotation(180);
		s.wire->updatePath();
		const Points turned = drawn(s.wire);
		QCOMPARE(turned.first(), s.wire->terminal1->dockConductor());
		QVERIFY(turned.at(1).y() > turned.at(0).y());
		s.first->setRotation(0);
		s.wire->updatePath();
		QCOMPARE(drawn(s.wire), s.route);
	}

		/// Saved, opened, moved: what is drawn is what the file says
	void aReopenedWireKeepsItsRoute()
	{
		QTemporaryDir dir;
		QETProject project;
		project.setKeepsWireRoutes(true);
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		drag(diagram, {s.first}, {-40, 40});
		const Points saved = drawn(s.wire);
		project.setFilePath(dir.filePath(QStringLiteral("w.qet")));
		QVERIFY(project.write().isOk());

		QETProject reopened(project.filePath());
		Diagram *folio = reopened.diagrams().first();
		QCOMPARE(folio->conductors().size(), 1);
		Conductor *wire = folio->conductors().first();
		QCOMPARE(drawn(wire), saved);
		drag(folio, {wire->terminal2->parentElement()}, {60, 0});
		QCOMPARE(drawn(wire).mid(0, 4), saved.mid(0, 4));
	}

		/// Switched on or off after moves: nothing jumps
	void switchingDrawsNothingDifferently()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		const Shaped s = shaped(project, diagram);
		QVERIFY(s.wire);
		for (bool keep : {true, false, true}) {
				//Up: below the other symbol, a wire that is not kept is routed anew
			drag(diagram, {s.first}, {-20, -20});
			const Points now = drawn(s.wire);
			project.setKeepsWireRoutes(keep);
			s.wire->updatePath();
			QCOMPARE(drawn(s.wire), now);
		}
		const Points now = drawn(s.wire);
		drag(diagram, {s.first}, {-20, 0});
		QCOMPARE(drawn(s.wire).mid(2), now.mid(2));
	}

		/// A wire nobody shaped is routed anew, as before
	void anAutomaticWireIsRoutedAsBefore()
	{
		Points routes[2];
		for (int keep = 0 ; keep < 2 ; ++keep) {
			QETProject project;
			project.setKeepsWireRoutes(keep);
			Diagram *diagram = project.addNewDiagram();
			Element *first = place(project, diagram, {100, 300});
			Element *second = place(project, diagram, {400, 200});
			QVERIFY(first && second);
			auto *wire = new Conductor(top(first), top(second));
			diagram->addItem(wire);
			drag(diagram, {first}, {40, -160});
			routes[keep] = drawn(wire);
		}
		QCOMPARE(routes[1], routes[0]);
	}
};

QET_APP_TEST_MAIN(tst_wireroutes)
#include "tst_wireroutes.moc"
