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
#include "elementsmover.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QTemporaryDir>
#include <QUndoStack>

/**
	A wire has a shape for each way its ends can stand to each other. One
	shaped by hand is still that when its symbol went to the other side,
	was shaped there, and all of it is undone.
*/
class tst_shapedwireundo : public QObject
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

private slots:
	void theShapeIsSavedAfterUndo()
	{
		QTemporaryDir dir;
		const QString file = dir.filePath(QStringLiteral("wire.qet"));
		Points route;
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Element *first = place(project, diagram, {100, 300});
			Element *second = place(project, diagram, {400, 300});
			QVERIFY(first && second);
			auto *wire = new Conductor(top(first), top(second));
			diagram->addItem(wire);
			const QPointF a = top(first)->dockConductor(), b = top(second)->dockConductor();
			route = {a, {a.x(), 100}, {250, 100}, {250, 180}, {b.x(), 180}, b};
			QVERIFY(wire->setPathPoints(route));

			QUndoStack *stack = project.undoStack();
			const int before = stack->index();
			drag(diagram, {first}, {600, 0});
			QVERIFY(wire->moveSegment(1, 0, -30));
			QVERIFY(stack->index() > before + 1);
			while (stack->index() > before) stack->undo();
			QCOMPARE(drawn(wire), route);

			project.setFilePath(file);
			QVERIFY(project.write().isOk());
		}
		QETProject project(file);
		project.loadFolios();
		const auto wires = project.diagrams().first()->conductors();
		QCOMPARE(wires.size(), 1);
		QCOMPARE(drawn(wires.first()), route);
	}

		/// Reset where it has no shape, it has the one of the other side again
	void theShapeIsSavedAfterUndoingAReset()
	{
		QTemporaryDir dir;
		const QString file = dir.filePath(QStringLiteral("wire.qet"));
		Points route;
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Element *first = place(project, diagram, {100, 300});
			Element *second = place(project, diagram, {400, 300});
			QVERIFY(first && second);
			auto *wire = new Conductor(top(first), top(second));
			diagram->addItem(wire);
			const QPointF a = top(first)->dockConductor();
			const QPointF b = top(second)->dockConductor();
			route = {a, {a.x(), 100}, {250, 100},
					 {250, 180}, {b.x(), 180}, b};
			QVERIFY(wire->setPathPoints(route));

			QUndoStack *stack = project.undoStack();
			const int before = stack->index();
			drag(diagram, {first}, {600, 0});
			QHash<Conductor *, ConductorProfilesGroup> shapes;
			shapes.insert(wire, wire->profiles());
			stack->push(new ResetConductorCommand(shapes));
			QVERIFY(stack->index() > before + 1);
			while (stack->index() > before) stack->undo();
			QCOMPARE(drawn(wire), route);

			project.setFilePath(file);
			QVERIFY(project.write().isOk());
		}
		QETProject project(file);
		project.loadFolios();
		const auto wires = project.diagrams().first()->conductors();
		QCOMPARE(wires.size(), 1);
		QCOMPARE(drawn(wires.first()), route);
	}

		/// Undone to a wire nobody shaped, it is routed again
	void anUnshapedWireStaysThat()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *first = place(project, diagram, {100, 300});
		Element *second = place(project, diagram, {400, 300});
		QVERIFY(first && second);
		auto *wire = new Conductor(top(first), top(second));
		diagram->addItem(wire);
		const Points before = drawn(wire);
			//The long line between the two
		int line = 0;
		while (line + 1 < before.size()
			   && before.at(line + 1).x() - before.at(line).x() < 100) ++line;
		QVERIFY(line + 1 < before.size());
		QVERIFY(wire->moveSegment(line, 0, -30));
		QVERIFY(drawn(wire) != before);
		project.undoStack()->undo();
		QCOMPARE(drawn(wire), before);
		QDomDocument document;
		QHash<Terminal *, int> ids;
		const QDomElement xml = wire->toXml(document, ids);
		QVERIFY(xml.firstChildElement(QStringLiteral("segment")).isNull());
	}
};

QET_APP_TEST_MAIN(tst_shapedwireundo)
#include "tst_shapedwireundo.moc"
