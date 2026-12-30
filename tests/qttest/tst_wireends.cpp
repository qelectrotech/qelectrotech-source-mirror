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
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/projectconfigpages.h"
#include "undocommand/wiresturnatterminalscommand.h"

#include <QCheckBox>
#include <QTemporaryDir>
#include <QUndoStack>

/**
	A wire routed automatically runs one grid step straight out of each
	terminal before it turns. With the project setting
	wiresTurnAtTerminals() it turns right at the terminal instead: two
	terminals side by side are joined by a straight line. Off by default,
	and a wire reshaped by hand keeps its shape either way.
*/
class tst_wireends : public QObject
{
	Q_OBJECT

		/// A 20 x 20 symbol with a connection in the middle of each side
	static Element *place(QETProject &project, Diagram *diagram, const QPointF &pos)
	{
		auto *collection = project.embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/box.elmt"))) {
			QDomDocument document;
			document.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"simple\" width=\"20\" height=\"20\" "
				"hotspot_x=\"10\" hotspot_y=\"10\"><names><name lang=\"en\">box</name></names>"
				"<description><rect x=\"0\" y=\"0\" width=\"20\" height=\"20\" "
				"style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
				"<terminal x=\"10\" y=\"0\" orientation=\"n\"/>"
				"<terminal x=\"20\" y=\"10\" orientation=\"e\"/>"
				"<terminal x=\"10\" y=\"20\" orientation=\"s\"/>"
				"<terminal x=\"0\" y=\"10\" orientation=\"w\"/>"
				"</description></definition>"));
			collection->addElementDefinition(QStringLiteral("import"), QStringLiteral("box"),
											 document.documentElement());
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/box.elmt"), &project),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

	static Terminal *facing(Element *element, Qet::Orientation orientation)
	{
		for (Terminal *terminal : element->terminals())
			if (terminal->orientation() == orientation) return terminal;
		return nullptr;
	}

		/// A wire between a connection of a symbol at (100, 100) and one of
		/// a symbol at @p second
	static Conductor *wire(QETProject &project, Diagram *diagram, const QPointF &second,
						   Qet::Orientation o1 = Qet::North, Qet::Orientation o2 = Qet::North)
	{
		Element *from = place(project, diagram, QPointF(100, 100));
		Element *to = place(project, diagram, second);
		if (!from || !to || !facing(from, o1) || !facing(to, o2)) return nullptr;
		auto *conductor = new Conductor(facing(from, o1), facing(to, o2));
		diagram->addItem(conductor);
		return conductor;
	}

		/// The points the wire is seen to go through, on the folio: its path
		/// without the points it stands on twice
	static QList<QPointF> drawn(Conductor *conductor)
	{
		QList<QPointF> points;
		for (const QPointF &point : conductor->pathPoints()) {
			const QPointF p = conductor->mapToScene(point);
			if (points.isEmpty() || points.last() != p) points << p;
		}
		return points;
	}

	static bool hasLength(const ConductorSegment *segment)
	{
		return segment->firstPoint() != segment->secondPoint();
	}

		/// From one connection to the other, by horizontal and vertical
		/// segments that never run back over the one before
	static void checkSound(Conductor *conductor)
	{
		const QList<QPointF> points = drawn(conductor);
		QVERIFY(points.size() >= 2);
		QCOMPARE(points.first(), conductor->terminal1->dockConductor());
		QCOMPARE(points.last(), conductor->terminal2->dockConductor());
		for (int i = 1; i < points.size(); ++i) {
			const QPointF a = points.at(i) - points.at(i - 1);
			QVERIFY(a.x() == 0 || a.y() == 0);
			if (i > 1) {
				const QPointF b = points.at(i - 1) - points.at(i - 2);
				QVERIFY(QPointF::dotProduct(a, b) >= 0);
			}
		}
	}

	private slots:
		/// Off by default: up, across and down between two connections side
		/// by side, and nothing about it in the project file
	void offByDefault()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(!project.wiresTurnAtTerminals());
		Conductor *conductor = wire(project, diagram, QPointF(200, 100));
		QVERIFY(conductor);
		const QPointF a = conductor->terminal1->dockConductor();
		const QPointF b = conductor->terminal2->dockConductor();
		const QList<QPointF> points = drawn(conductor);
		QCOMPARE(points.size(), 4);
		QCOMPARE(points.at(1), a + QPointF(0, -10));
		QCOMPARE(points.at(2), b + QPointF(0, -10));
		QVERIFY(!project.toXml().toString().contains(QLatin1String("wire_ends")));
	}

	void sideBySideIsAStraightLine()
	{
		QETProject project;
		project.setWiresTurnAtTerminals(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, QPointF(200, 100));
		QVERIFY(conductor);
		QCOMPARE(drawn(conductor), QList<QPointF>({conductor->terminal1->dockConductor(),
												   conductor->terminal2->dockConductor()}));
	}

		/// Whichever way the two connections face and wherever the second
		/// symbol is, the wire is sound, turns at the connections and has
		/// a fixed segment of no length at each end, for the editing handles
	void everyDirection_data()
	{
		QTest::addColumn<QPointF>("second");
		QTest::addColumn<int>("o1");
		QTest::addColumn<int>("o2");
		const QList<QPointF> places {
			QPointF(300, 200), QPointF(300, 20), QPointF(20, 200), QPointF(20, 20)};
		for (const QPointF &second : places)
			for (int o1 = 0; o1 < 4; ++o1)
				for (int o2 = 0; o2 < 4; ++o2)
					QTest::addRow("%g,%g %d-%d", second.x(), second.y(), o1, o2)
						<< second << o1 << o2;
	}
	void everyDirection()
	{
		QFETCH(QPointF, second);
		QFETCH(int, o1);
		QFETCH(int, o2);
		QETProject project;
		project.setWiresTurnAtTerminals(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, second,
									static_cast<Qet::Orientation>(o1),
									static_cast<Qet::Orientation>(o2));
		QVERIFY(conductor);
		checkSound(conductor);
		const QList<ConductorSegment *> segments = conductor->segmentsList();
		QVERIFY(segments.size() >= 3);
		QVERIFY(!hasLength(segments.first()));
		QVERIFY(!hasLength(segments.last()));
		for (int i = 1; i < segments.size() - 1; ++i)
			QVERIFY(hasLength(segments.at(i)));
	}

		/// From the top of a symbol to a connection right below it, the
		/// straight line would cross the symbol: the wire goes round it, the
		/// way it does with the setting off
	void aWireGoesRoundItsOwnSymbol()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, QPointF(90, 200),
									Qet::North, Qet::East);
		QVERIFY(conductor);
		QCOMPARE(conductor->terminal1->dockConductor().x(),
				 conductor->terminal2->dockConductor().x());
		const QList<QPointF> round = drawn(conductor);
		project.setWiresTurnAtTerminals(true);
		QCOMPARE(drawn(conductor), round);
		checkSound(conductor);
	}

		/// Ticking the box draws the wires of the project again, and
		/// unticking it gives back what was there
	void theSettingRedrawsTheWires()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, QPointF(200, 100));
		QVERIFY(conductor);
		const QList<QPointF> before = drawn(conductor);
		project.setWiresTurnAtTerminals(true);
		QCOMPARE(drawn(conductor).size(), 2);
		project.setWiresTurnAtTerminals(false);
		QCOMPARE(drawn(conductor), before);
	}

	void aReshapedWireKeepsItsShape()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, QPointF(200, 100));
		QVERIFY(conductor);
		const QPointF a = conductor->terminal1->dockConductor();
		const QPointF b = conductor->terminal2->dockConductor();
		QVERIFY(conductor->setPathPoints({a, a + QPointF(0, -40), b + QPointF(0, -40), b}));
		const QList<QPointF> reshaped = drawn(conductor);
		project.setWiresTurnAtTerminals(true);
		QCOMPARE(drawn(conductor), reshaped);
	}

		/// A shape given to a wire counts only while its symbols stand the
		/// way they did then: drawn automatically meanwhile, it follows the
		/// setting. In a project that keeps wire routes it always counts.
	void aShapeForAnotherWayDoesNotCount()
	{
		for (const bool keeps_routes : {false, true}) {
			QETProject project;
			project.setKeepsWireRoutes(keeps_routes);
			Diagram *diagram = project.addNewDiagram();
			Conductor *conductor = wire(project, diagram, QPointF(200, 100));
			QVERIFY(conductor);
			QVERIFY(conductor->moveSegment(1, 0, -30));
			Element *element = conductor->terminal2->parentElement();
			element->setPos(QPointF(20, 100));
			for (Terminal *terminal : element->terminals()) terminal->updateConductor();
			const QList<QPointF> before = drawn(conductor);
			QCOMPARE(before.size(), 4);
			project.setWiresTurnAtTerminals(true);
			if (keeps_routes) QCOMPARE(drawn(conductor), before);
			else QCOMPARE(drawn(conductor).size(), 2);
		}
	}

		/// A straight wire can still be dragged away from its connections,
		/// and undo puts it back
	void aStraightWireCanBeDragged()
	{
		QETProject project;
		project.setWiresTurnAtTerminals(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, QPointF(200, 100));
		QVERIFY(conductor);
		const QPointF a = conductor->terminal1->dockConductor();
		const QPointF b = conductor->terminal2->dockConductor();
		for (const qreal dy : {-30.0, 30.0}) {
			QVERIFY(conductor->moveSegment(1, 0, dy));
			QCOMPARE(drawn(conductor), QList<QPointF>({a, a + QPointF(0, dy),
													   b + QPointF(0, dy), b}));
			diagram->undoStack().undo();
			QCOMPARE(drawn(conductor), QList<QPointF>({a, b}));
		}
	}

		/// The wire follows a symbol that moves, whether reshaped or not
	void theWireFollowsItsSymbol()
	{
		for (const bool reshaped : {false, true}) {
			QETProject project;
			project.setWiresTurnAtTerminals(true);
			Diagram *diagram = project.addNewDiagram();
			Conductor *conductor = wire(project, diagram, QPointF(200, 100));
			QVERIFY(conductor);
			if (reshaped) QVERIFY(conductor->moveSegment(1, 0, -30));
			Element *element = conductor->terminal2->parentElement();
			for (const QPointF &move : {QPointF(0, 40), QPointF(60, 0), QPointF(0, -20)}) {
				element->setPos(element->pos() + move);
				for (Terminal *terminal : element->terminals()) terminal->updateConductor();
				checkSound(conductor);
			}
		}
	}

		/// A project that keeps wire shapes has the former path of each
		/// wire: it is drawn the new way all the same
	void savedPathsAreRoutedAgain()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("kept.qet"));
		{
			QETProject project;
			project.setKeepsWireShapes(true);
			Diagram *diagram = project.addNewDiagram();
			QVERIFY(wire(project, diagram, QPointF(200, 100)));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject project(path);
		QVERIFY(project.keepsWireShapes());
		project.setWiresTurnAtTerminals(true);
		QCOMPARE(project.diagrams().size(), 1);
		const QList<Conductor *> wires = project.diagrams().first()->conductors();
		QCOMPARE(wires.size(), 1);
		QVERIFY(!wires.first()->hasRoutedPath());
		QCOMPARE(drawn(wires.first()).size(), 2);
	}

	void theSettingIsSaved_data()
	{
		QTest::addColumn<QString>("file");
		for (const char *ext : {"qet", "qetz", "qetdb"})
			QTest::newRow(ext) << QStringLiteral("wires.") + QLatin1String(ext);
	}
	void theSettingIsSaved()
	{
		QFETCH(QString, file);
		QTemporaryDir dir;
		const QString path = dir.filePath(file);
		{
			QETProject project;
			project.setWiresTurnAtTerminals(true);
			Diagram *diagram = project.addNewDiagram();
			QVERIFY(wire(project, diagram, QPointF(200, 100)));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QVERIFY(again.wiresTurnAtTerminals());
		again.buildFolios(again.diagrams());
		QCOMPARE(again.diagrams().size(), 1);
		const QList<Conductor *> wires = again.diagrams().first()->conductors();
		QCOMPARE(wires.size(), 1);
		QCOMPARE(drawn(wires.first()).size(), 2);
		again.setWiresTurnAtTerminals(false);
		QVERIFY(!again.toXml().toString().contains(QLatin1String("wire_ends")));
	}

		/// Project properties > General
	void theProjectPageHasTheTick()
	{
		QETProject project;
		project.addNewDiagram();
		ProjectMainConfigPage page(&project);
		auto *box = page.findChild<QCheckBox *>(QStringLiteral("wiresTurnAtTerminals"));
		QVERIFY(box);
		QVERIFY(!box->isChecked());
		box->setChecked(true);
		page.applyProjectConf();
		QVERIFY(project.wiresTurnAtTerminals());
	}

		/// Ticked or unticked in the project properties, between two other
		/// steps: undo and redo give back the setting and the wires
	void switchingIsAnUndoStep()
	{
		for (const bool turn : {true, false}) {
			QETProject project;
			project.setWiresTurnAtTerminals(!turn);
			Diagram *diagram = project.addNewDiagram();
			Conductor *automatic = wire(project, diagram, QPointF(200, 100));
			Conductor *reshaped = wire(project, diagram, QPointF(300, 200));
			QVERIFY(automatic && reshaped);
			QUndoStack *stack = project.undoStack();
			QVERIFY(reshaped->moveSegment(1, 0, -30));
			const QList<QPointF> before = drawn(automatic);
			const QList<QPointF> shape = drawn(reshaped);
			ProjectMainConfigPage page(&project);
			page.findChild<QCheckBox *>(QStringLiteral("wiresTurnAtTerminals"))->setChecked(turn);
			const int steps = stack->count();
			page.applyProjectConf();
			QCOMPARE(stack->count(), steps + 1);
			const QList<QPointF> after = drawn(automatic);
			QVERIFY(after != before);
			QVERIFY(automatic->moveSegment(1, 0, -50));
			const QList<QPointF> last = drawn(automatic);
			for (int i = 0; i < 2; ++i) {
				stack->undo();
				QCOMPARE(drawn(automatic), after);
				stack->undo();
				QCOMPARE(project.wiresTurnAtTerminals(), !turn);
				QCOMPARE(drawn(automatic), before);
				QCOMPARE(drawn(reshaped), shape);
				stack->redo();
				QCOMPARE(project.wiresTurnAtTerminals(), turn);
				QCOMPARE(drawn(automatic), after);
				QCOMPARE(drawn(reshaped), shape);
				stack->redo();
				QCOMPARE(drawn(automatic), last);
			}
		}
	}

		/// A text moved by hand that the wire goes away from follows it.
		/// Undo puts it back where it was, still as moved by hand
	void undoGivesBackAMovedText()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, QPointF(200, 100));
		QVERIFY(conductor);
		const QPainterPath near_before = conductor->nearShape();
		project.setWiresTurnAtTerminals(true);
		const QPainterPath near_after = conductor->nearShape();
		project.setWiresTurnAtTerminals(false);
		const QRectF bounds = near_before.boundingRect();
		QPointF place(bounds.center().x(), bounds.top());
		while (place.y() < bounds.bottom()
			   && (!near_before.contains(place) || near_after.contains(place)))
			place.ry() += 0.5;
		QVERIFY(place.y() < bounds.bottom());
		ConductorTextItem *text = conductor->textItem();
		text->setPos(place);
		text->forceMovedByUser(true);
		QUndoStack *stack = project.undoStack();
		stack->push(new WiresTurnAtTerminalsCommand(&project, true));
		const QPointF followed = text->pos();
		QVERIFY(followed != place);
		stack->undo();
		QCOMPARE(text->pos(), place);
		QVERIFY(text->wasMovedByUser());
		stack->redo();
		QCOMPARE(text->pos(), followed);
	}

	void undoGivesBackASavedPath_data()
	{
		QTest::addColumn<QString>("file");
		for (const char *ext : {"qet", "qetz", "qetdb"})
			QTest::newRow(ext) << QStringLiteral("path.") + QLatin1String(ext);
	}
		/// A project that keeps wire shapes draws a wire as an earlier
		/// version saved it. Undo gives that path back, and either is what
		/// a save writes
	void undoGivesBackASavedPath()
	{
		QFETCH(QString, file);
		QTemporaryDir dir;
		const QString path = dir.filePath(file);
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram, QPointF(200, 100));
		QVERIFY(conductor);
		const QPointF a = conductor->terminal1->dockConductor();
		const QPointF b = conductor->terminal2->dockConductor();
		const QList<QPointF> saved {a, a + QPointF(0, -70), b + QPointF(0, -70), b};
		conductor->restoreSavedRoute({saved, a, b, conductor->terminal1->orientation(),
									  conductor->terminal2->orientation()});
		QCOMPARE(drawn(conductor), saved);
		project.setFilePath(path);
		const auto reopened = [&path] {
			QETProject again(path);
			again.buildFolios(again.diagrams());
			const QList<Conductor *> wires = again.diagrams().first()->conductors();
			return wires.size() == 1 ? drawn(wires.first()) : QList<QPointF>();
		};
		QUndoStack *stack = project.undoStack();
		stack->push(new WiresTurnAtTerminalsCommand(&project, true));
		for (int i = 0; i < 2; ++i) {
			QCOMPARE(drawn(conductor), QList<QPointF>({a, b}));
			QVERIFY(project.write().isOk());
			QCOMPARE(reopened(), QList<QPointF>({a, b}));
			stack->undo();
			QCOMPARE(drawn(conductor), saved);
			QVERIFY(project.write().isOk());
			QCOMPARE(reopened(), saved);
			stack->redo();
		}
	}
};

QET_APP_TEST_MAIN(tst_wireends)
#include "tst_wireends.moc"
