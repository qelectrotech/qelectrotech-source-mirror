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
#include "diagramcommands.h"
#include "diagramview.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include <QRegularExpression>
#include "dataBase/projectdatabase.h"

#include <QTemporaryDir>

/**
	Roadmap item 8: a wire routed automatically is saved as its two ends and
	routed again by each version that opens the project, so a change to the
	routing draws it differently (#2201 redrew 144 wires of the test
	projects). With the project setting keepsWireShapes() the path is saved
	too, in a <routed> block with the ends it was routed between, and drawn
	as saved while those ends are the same. The wire stays automatic: moving
	an end, or Reset conductors, routes it again.
*/
class tst_routedwirepath : public QObject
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

		/// A wire from the top of a symbol to the top of another, down-right of it
	static Conductor *wire(QETProject &project, Diagram *diagram)
	{
		Element *first = place(project, diagram, QPointF(100, 100));
		Element *second = place(project, diagram, QPointF(300, 200));
		if (!first || !second || !top(first) || !top(second)) return nullptr;
		auto *conductor = new Conductor(top(first), top(second));
		diagram->addItem(conductor);
		return conductor;
	}

	static QDomElement xmlOf(QDomDocument &document, Conductor *conductor)
	{
		QHash<Terminal *, int> table;
		return conductor->toXml(document, table);
	}

		/// A wire read from @p element in place of @p like, which is removed
		/// first: a terminal takes one wire to the same other terminal only
	static Conductor *readBack(Diagram *diagram, Conductor *like, QDomElement element)
	{
		Terminal *t1 = like->terminal1, *t2 = like->terminal2;
		diagram->removeItem(like);
		delete like;
		auto *conductor = new Conductor(t1, t2);
		if (!conductor->isValid()) return nullptr;
		diagram->addItem(conductor);
		conductor->fromXml(element);
		return conductor;
	}

		/// Replace the segments of @p routed by the same path with a jog of
		/// 40 in its second leg: same ends, another shape
	static void detour(QDomElement routed)
	{
		QList<QDomElement> segments;
		for (QDomElement s = routed.firstChildElement(QStringLiteral("segment")); !s.isNull();
			 s = s.nextSiblingElement(QStringLiteral("segment")))
			segments << s;
		QVERIFY(segments.size() >= 2);
		const bool vertical = segments.at(0).attribute(QStringLiteral("orientation"))
				== QLatin1String("vertical");
		const QString across = vertical ? QStringLiteral("horizontal") : QStringLiteral("vertical");
		auto jog = [&](qreal length) {
			QDomElement s = routed.ownerDocument().createElement(QStringLiteral("segment"));
			s.setAttribute(QStringLiteral("orientation"), across);
			s.setAttribute(QStringLiteral("length"), QString::number(length));
			return s;
		};
		routed.insertAfter(jog(40), segments.at(0));
		routed.insertAfter(jog(-40), segments.at(1));
	}

	public:
		/// A wire read with a detour as its saved path, the plain route
		/// beside it, and the symbol at its second end
	struct Detoured {
		Conductor *read = nullptr;
		QList<QPointF> plain, saved;
		Element *second = nullptr;
	};
	static Detoured detoured(QETProject &project, Diagram *diagram, bool jog = true)
	{
		Detoured d;
		Conductor *conductor = wire(project, diagram);
		if (!conductor) return d;
		d.plain = conductor->pathPoints();
		QDomDocument document;
		QDomElement element = xmlOf(document, conductor);
		if (jog) detour(element.firstChildElement(QStringLiteral("routed")));
		d.read = readBack(diagram, conductor, element);
		if (!d.read) return d;
		d.saved = d.read->pathPoints();
		d.second = d.read->terminal2->parentElement();
		return d;
	}
	static void moveBy(Element *element, const QPointF &by)
	{
		element->setPos(element->pos() + by);
		for (Terminal *terminal : element->terminals()) terminal->updateConductor();
	}

	private slots:
	void routedIsWrittenOnlyWhenKept()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		QVERIFY(xmlOf(document, conductor).firstChildElement(QStringLiteral("routed")).isNull());
		QVERIFY(!project.toXml().toString().contains(QLatin1String("wire_shapes")));

		project.setKeepsWireShapes(true);
		const QDomElement routed = xmlOf(document, conductor).firstChildElement(QStringLiteral("routed"));
		QVERIFY(!routed.isNull());
		QCOMPARE(routed.elementsByTagName(QStringLiteral("segment")).size(),
				 conductor->segmentsList().size());
		QCOMPARE(routed.attribute(QStringLiteral("x1")),
				 QString::number(conductor->terminal1->dockConductor().x()));
			//Nothing that an older version reads as a reshaped wire
		QVERIFY(xmlOf(document, conductor).firstChildElement(QStringLiteral("segment")).isNull());
		QVERIFY(project.toXml().toString().contains(QLatin1String("wire_shapes")));
	}

	void savedPathIsDrawn()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		const int plain_segments = conductor->segmentsList().size();
		QDomElement element = xmlOf(document, conductor);
		detour(element.firstChildElement(QStringLiteral("routed")));
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		QCOMPARE(read->segmentsList().size(), plain_segments + 2);
		QVERIFY(read->hasRoutedPath());
			//Still a wire routed automatically, saved again as it is drawn
		QVERIFY(xmlOf(document, read).firstChildElement(QStringLiteral("segment")).isNull());
		QCOMPARE(xmlOf(document, read).firstChildElement(QStringLiteral("routed"))
				 .elementsByTagName(QStringLiteral("segment")).size(), read->segmentsList().size());
	}

	void savedPathForOtherEndsIsIgnored()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		const QList<QPointF> plain = conductor->pathPoints();
		QDomElement element = xmlOf(document, conductor);
		QDomElement routed = element.firstChildElement(QStringLiteral("routed"));
		detour(routed);
		routed.setAttribute(QStringLiteral("x1"),
							QString::number(conductor->terminal1->dockConductor().x() + 10));
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		QCOMPARE(read->pathPoints(), plain);
		QVERIFY(!read->hasRoutedPath());

			//Nor when an end faces another way
		element = xmlOf(document, read);
		routed = element.firstChildElement(QStringLiteral("routed"));
		detour(routed);
		routed.setAttribute(QStringLiteral("o2"), QString::number(Qet::South));
		read = readBack(diagram, read, element);
		QVERIFY(read);
		QCOMPARE(read->pathPoints(), plain);
	}

	void reshapedPathWins()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		const QList<QPointF> plain = conductor->pathPoints();
		QDomElement element = xmlOf(document, conductor);
		QDomElement routed = element.firstChildElement(QStringLiteral("routed"));
			//The plain path as the <segment> children of a reshaped wire,
			//the detour as <routed>
		for (QDomElement s = routed.firstChildElement(QStringLiteral("segment")); !s.isNull();
			 s = s.nextSiblingElement(QStringLiteral("segment")))
			element.insertBefore(s.cloneNode().toElement(), routed);
		detour(routed);
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		QCOMPARE(read->pathPoints(), plain);
		QVERIFY(!read->hasRoutedPath());
	}

	void movingAnEndRoutesAgain()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		const QList<QPointF> plain = conductor->pathPoints();
		QDomElement element = xmlOf(document, conductor);
		detour(element.firstChildElement(QStringLiteral("routed")));
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		QVERIFY(read->hasRoutedPath());
		Element *second = read->terminal2->parentElement();
		second->setPos(second->pos() + QPointF(0, 10));
			//What dragging a symbol does to the wires on it (ElementsMover)
		for (Terminal *terminal : second->terminals()) terminal->updateConductor();
		QVERIFY(!read->hasRoutedPath());
			//Routed for the new place: the plain shape, without the detour
		QCOMPARE(read->pathPoints().size(), plain.size());
	}

	void savedPathIsReadOnlyWhenKept()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		const QList<QPointF> plain = conductor->pathPoints();
		QDomElement element = xmlOf(document, conductor);
		detour(element.firstChildElement(QStringLiteral("routed")));
			//A project with the setting off routes its wires, as the
			//setting says, whatever its file holds
		project.setKeepsWireShapes(false);
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		QCOMPARE(read->pathPoints(), plain);
		QVERIFY(!read->hasRoutedPath());
	}

	void undoingAMoveGivesBackTheSavedPath()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		QDomElement element = xmlOf(document, conductor);
		detour(element.firstChildElement(QStringLiteral("routed")));
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		const QList<QPointF> saved = read->pathPoints();
		Element *second = read->terminal2->parentElement();
		const QPointF from = second->pos();
		second->setPos(from + QPointF(0, 10));
		for (Terminal *terminal : second->terminals()) terminal->updateConductor();
		QVERIFY(!read->hasRoutedPath());
			//Moved back, as undo does
		second->setPos(from);
		for (Terminal *terminal : second->terminals()) terminal->updateConductor();
		QVERIFY(read->hasRoutedPath());
		QCOMPARE(read->pathPoints(), saved);
	}

	void undoingAReshapeGivesBackTheSavedPath()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		QDomElement element = xmlOf(document, conductor);
		detour(element.firstChildElement(QStringLiteral("routed")));
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		const QList<QPointF> saved = read->pathPoints();
		int movable = -1;
		const QList<ConductorSegment *> segments = read->segmentsList();
		for (int i = 0; i < segments.size() && movable < 0; ++i)
			if (!segments.at(i)->isStatic()) movable = i;
		QVERIFY(movable >= 0);
		QVERIFY(read->moveSegment(movable, 10, 10));
		QVERIFY(!read->hasRoutedPath());
		QVERIFY(read->pathPoints() != saved);
		diagram->undoStack().undo();
		QVERIFY(read->hasRoutedPath());
		QCOMPARE(read->pathPoints(), saved);
	}

	void resetRoutesAgainAndUndoDrawsTheSavedPath()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		QDomDocument document;
		const QList<QPointF> plain = conductor->pathPoints();
		QDomElement element = xmlOf(document, conductor);
		detour(element.firstChildElement(QStringLiteral("routed")));
		Conductor *read = readBack(diagram, conductor, element);
		QVERIFY(read);
		const QList<QPointF> saved = read->pathPoints();
		QVERIFY(saved != plain);

		diagram->undoStack().push(new ResetConductorCommand({{read, read->profiles()}},
															{{read, read->savedRoute()}}));
		QCOMPARE(read->pathPoints(), plain);
		QVERIFY(!read->hasRoutedPath());
		diagram->undoStack().undo();
		QCOMPARE(read->pathPoints(), saved);
		QVERIFY(read->hasRoutedPath());
		diagram->undoStack().redo();
		QCOMPARE(read->pathPoints(), plain);
	}

	void savedPathSurvivesSaveAndReopen()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());

		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		const QList<QPointF> drawn = conductor->pathPoints();
		for (const QString &name : {QStringLiteral("kept.qet"), QStringLiteral("kept.qetz"),
									QStringLiteral("kept.qetdb")}) {
			project.setFilePath(dir.filePath(name));
			QVERIFY2(project.write().isOk(), qPrintable(name));
			QETProject reopened(project.filePath());
			QVERIFY2(reopened.keepsWireShapes(), qPrintable(name));
				//Saved again before its folio is built: the kept XML
			reopened.setFilePath(dir.filePath(QStringLiteral("again-") + name));
			QVERIFY2(reopened.write().isOk(), qPrintable(name));
			QETProject again(reopened.filePath());
			again.buildFolios(again.diagrams());
			const QList<Conductor *> wires = again.diagrams().first()->conductors();
			QCOMPARE(wires.size(), 1);
			QVERIFY2(wires.first()->hasRoutedPath(), qPrintable(name));
			QCOMPARE(wires.first()->pathPoints(), drawn);
		}
	}

	void turningItOnReachesFoliosNotBuilt()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(wire(project, diagram));
		for (const QString &name : {QStringLiteral("plain.qet"), QStringLiteral("plain.qetz"),
									QStringLiteral("plain.qetdb")}) {
			project.setFilePath(dir.filePath(name));
			QVERIFY2(project.write().isOk(), qPrintable(name));
				//Its folio is not built: the save writes its kept text unless
				//the setting marks it stale
			QETProject reopened(project.filePath());
			reopened.setKeepsWireShapes(true);
			reopened.setFilePath(dir.filePath(QStringLiteral("on-") + name));
			QVERIFY2(reopened.write().isOk(), qPrintable(name));
			QETProject again(reopened.filePath());
			again.buildFolios(again.diagrams());
			const QList<Conductor *> wires = again.diagrams().first()->conductors();
			QCOMPARE(wires.size(), 1);
			QVERIFY2(wires.first()->hasRoutedPath(), qPrintable(name));
		}
	}

	void databaseHoldsTheSavedPathFromTheDocument()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		const QUuid uuid = conductor->uuid();
		const ConductorRoutedPath built = project.dataBase()->conductorRouted(uuid);
		QVERIFY(!built.isEmpty());
		QCOMPARE(built, conductor->ownRoutedPath());
			//The rows follow the wire when it is routed again
		Element *second = conductor->terminal2->parentElement();
		second->setPos(second->pos() + QPointF(0, 10));
		for (Terminal *terminal : second->terminals()) terminal->updateConductor();
		QVERIFY(!(conductor->ownRoutedPath() == built));
		QCOMPARE(project.dataBase()->conductorRouted(uuid), conductor->ownRoutedPath());
		second->setPos(second->pos() - QPointF(0, 10));
		for (Terminal *terminal : second->terminals()) terminal->updateConductor();
		QCOMPARE(project.dataBase()->conductorRouted(uuid), built);
		project.setFilePath(dir.filePath(QStringLiteral("rows.qet")));
		QVERIFY(project.write().isOk());

			//Filled from the file, its folio not built (habit 4)
		QETProject reopened(project.filePath());
		QVERIFY(reopened.builtFolios().isEmpty());
		QCOMPARE(reopened.dataBase()->conductorRouted(uuid), built);

			//Turned off: the rows go, built or not, and nothing is built
		reopened.setKeepsWireShapes(false);
		QVERIFY(reopened.dataBase()->conductorRouted(uuid).isEmpty());
		QVERIFY(reopened.builtFolios().isEmpty());
		project.setKeepsWireShapes(false);
		QVERIFY(project.dataBase()->conductorRouted(uuid).isEmpty());
	}

	void databaseSkipsAPathTheWireWouldNotDraw()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *conductor = wire(project, diagram);
		QVERIFY(conductor);
		const QUuid uuid = conductor->uuid();
		const QString path = dir.filePath(QStringLiteral("broken.qet"));
		project.setFilePath(path);
		QVERIFY(project.write().isOk());

		QFile file(path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		const QString text = QString::fromUtf8(file.readAll());
		file.close();
		const QRegularExpression length(QStringLiteral("(<routed[^>]*>\\s*<segment[^>]*length=\")([^\"]+)\""));
		QVERIFY(text.contains(length));
		for (const QString &bad : {QStringLiteral("length"), QStringLiteral("o1")}) {
			QString broken = text;
			if (bad == QLatin1String("length")) {
					//The first segment 1000 longer: it no longer reaches the
					//other end
				const QRegularExpressionMatch m = length.match(text);
				broken.replace(m.capturedStart(2), m.capturedLength(2),
							   QString::number(m.captured(2).toDouble() + 1000));
			} else {
				broken.replace(QRegularExpression(QStringLiteral("(<routed[^>]*) o1=\"[^\"]*\"")),
							   QStringLiteral("\\1 o1=\"up\""));
			}
			QVERIFY2(broken.contains(QStringLiteral("<routed ")), qPrintable(bad));
			QVERIFY2(broken != text, qPrintable(bad));
			QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
			file.write(broken.toUtf8());
			file.close();
			QETProject reopened(path);
			QVERIFY2(reopened.dataBase()->conductorRouted(uuid).isEmpty(), qPrintable(bad));
		}
	}

	void resetForgetsASavedPathNotDrawnNow()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		const Detoured d = detoured(project, diagram);
		QVERIFY(d.read);
		QVERIFY(d.saved != d.plain);
			//Routed again by this version while its symbol is moved away:
			//the saved path is not drawn, but remembered
		moveBy(d.second, QPointF(0, 10));
		QVERIFY(!d.read->hasRoutedPath());
		QVERIFY(d.read->hasSavedRoute());

		DiagramView view(diagram);
		diagram->clearSelection();
		d.read->setSelected(true);
		const int commands = diagram->undoStack().count();
		view.resetConductors();
		QCOMPARE(diagram->undoStack().count(), commands + 1);
		QVERIFY(!d.read->hasSavedRoute());
		moveBy(d.second, QPointF(0, -10));
		QVERIFY(!d.read->hasRoutedPath());
		QCOMPARE(d.read->pathPoints(), d.plain);

			//Undone where the ends are back: the saved path is drawn again
		diagram->undoStack().undo();
		QVERIFY(d.read->hasRoutedPath());
		QCOMPARE(d.read->pathPoints(), d.saved);
	}

	void turningItOffStopsTheSavedPath()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		const Detoured d = detoured(project, diagram);
		QVERIFY(d.read);
		project.setKeepsWireShapes(false);
		moveBy(d.second, QPointF(0, 10));
		moveBy(d.second, QPointF(0, -10));
		QVERIFY(!d.read->hasRoutedPath());
		QCOMPARE(d.read->pathPoints(), d.plain);
	}

	void undoingAResetOfAReshapedWireKeepsItsSavedPath()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
			//No detour: moving a segment of one that doubles back on itself
			//gives a shape no profile can redraw. Whether the saved path
			//is back shows in hasRoutedPath().
		const Detoured d = detoured(project, diagram, false);
		QVERIFY(d.read && d.read->hasRoutedPath());
		QVERIFY(d.read);
		int movable = -1;
		const QList<ConductorSegment *> segments = d.read->segmentsList();
		for (int i = 0; i < segments.size() && movable < 0; ++i)
			if (!segments.at(i)->isStatic()) movable = i;
		QVERIFY(movable >= 0);
		QVERIFY(d.read->moveSegment(movable, 10, 10));
		const QList<QPointF> reshaped = d.read->pathPoints();
		QVERIFY(d.read->hasSavedRoute());

		diagram->undoStack().push(new ResetConductorCommand({{d.read, d.read->profiles()}},
															{{d.read, d.read->savedRoute()}}));
		QVERIFY(!d.read->hasSavedRoute());
		diagram->undoStack().undo();
		QCOMPARE(d.read->pathPoints(), reshaped);
		QVERIFY(!d.read->hasRoutedPath());
			//Then undoing the reshape gives back the saved path
		diagram->undoStack().undo();
		QVERIFY(d.read->hasRoutedPath());
		QCOMPARE(d.read->pathPoints(), d.saved);
	}

		/// Shaped for its symbols standing another way only: the saved path
		/// is drawn where they are now, and is again after undoing a reset
	void undoingAResetOfAWireShapedElsewhereDrawsTheSavedPath()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		const Detoured d = detoured(project, diagram);
		QVERIFY(d.read);
		QVERIFY(d.saved != d.plain);
		moveBy(d.second, QPointF(-400, 0));
		QVERIFY(d.read->moveSegment(1, 0, -30));
		moveBy(d.second, QPointF(400, 0));
		QCOMPARE(d.read->pathPoints(), d.saved);

			//Its number stands by the path drawn, so it comes back too
		const QPointF number = d.read->textItem()->pos();
		diagram->undoStack().push(new ResetConductorCommand(
			{{d.read, d.read->profiles()}}, {{d.read, d.read->savedRoute()}}));
		QCOMPARE(d.read->pathPoints(), d.plain);
		QVERIFY(d.read->textItem()->pos() != number);
		diagram->undoStack().undo();
		QCOMPARE(d.read->pathPoints(), d.saved);
		QCOMPARE(d.read->textItem()->pos(), number);
	}

	void anEndBackGiveOrTakeRoundingDrawsTheSavedPath()
	{
		QETProject project;
		project.setKeepsWireShapes(true);
		Diagram *diagram = project.addNewDiagram();
		const Detoured d = detoured(project, diagram);
		QVERIFY(d.read);
		moveBy(d.second, QPointF(0, 10));
		QVERIFY(!d.read->hasRoutedPath());
			//Back, a rounding error away, as an undo may leave it
		moveBy(d.second, QPointF(1e-9, -10));
		QVERIFY(d.read->hasRoutedPath());
		QCOMPARE(d.read->pathPoints().size(), d.saved.size());
	}
};

QET_APP_TEST_MAIN(tst_routedwirepath)
#include "tst_routedwirepath.moc"
