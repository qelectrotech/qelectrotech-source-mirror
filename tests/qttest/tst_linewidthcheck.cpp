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
#include "diagram.h"
#include "drawinglayers/drawinglayers.h"
#include "properties/potentialtypes.h"
#include "factory/elementfactory.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"

/**
	Discussion #1971, row 5.10: the project check "Line widths" of a project
	drawn to scale. A wire or sheet shape width off the series of ISO 128-20
	is a finding; so are two widths of one folio closer than 2:1.
*/
class tst_linewidthcheck : public QObject
{
	Q_OBJECT

	using Kind = ProjectCheck::Kind;

	static QString pass()
	{
		return QStringLiteral(
			"<definition type=\"element\" link_type=\"simple\" width=\"20\" height=\"20\" "
			"hotspot_x=\"0\" hotspot_y=\"10\"><names><name lang=\"en\">pass</name></names>"
			"<description><rect x=\"0\" y=\"0\" width=\"20\" height=\"20\" "
			"style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
			"<terminal x=\"0\" y=\"10\" orientation=\"w\"/>"
			"<terminal x=\"20\" y=\"10\" orientation=\"e\"/>"
			"</description></definition>");
	}

	static Element *place(QETProject &project, Diagram *diagram, const QPointF &pos)
	{
		auto *collection = project.embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/pass.elmt"))) {
			QDomDocument document;
			document.setContent(pass());
			collection->addElementDefinition(QStringLiteral("import"), QStringLiteral("pass"),
											 document.documentElement());
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/pass.elmt"), &project),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		/// A wire at height @p y (a multiple of 10) of @p width_mm
	static Conductor *wire(QETProject &project, Diagram *diagram, int y, qreal width_mm)
	{
		Element *left = place(project, diagram, QPointF(100, y));
		Element *right = place(project, diagram, QPointF(400, y));
		if (!left || !right) return nullptr;
		Terminal *from = left->terminals().at(0)->scenePos().x() > left->terminals().at(1)->scenePos().x()
			? left->terminals().at(0) : left->terminals().at(1);
		Terminal *to = right->terminals().at(0)->scenePos().x() < right->terminals().at(1)->scenePos().x()
			? right->terminals().at(0) : right->terminals().at(1);
		auto *conductor = new Conductor(from, to);
		diagram->addItem(conductor);
		ConductorProperties properties = conductor->properties();
		properties.cond_size = width_mm * project.pxPerMm();
		conductor->setProperties(properties);
		return conductor;
	}

	static ProjectCheck::Result run(QETProject &project)
	{
		return ProjectCheck::run(&project, Kind::LineWidths);
	}

	static QETProject *millimetreProject()
	{
		auto *project = new QETProject;
		project->setScale(QETProject::Scale::Mm);
		project->setModuleMm(2.5);
		return project;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void ofTheKind()
	{
		QVERIFY(ProjectCheck::kinds().contains(Kind::LineWidths));
		QVERIFY(ProjectCheck::onlyForScale(Kind::LineWidths));
		QCOMPARE(ProjectCheck::title(Kind::LineWidths), QStringLiteral("Line widths"));
		QVERIFY(!ProjectCheck::toolTip(Kind::LineWidths).isEmpty());
		Kind kind;
		QVERIFY(ProjectCheck::kindFromId(ProjectCheck::id(Kind::LineWidths), &kind));
		QCOMPARE(kind, Kind::LineWidths);
	}

		/// A project in px is not offered the check and has no findings
	void pixelProject()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(wire(project, diagram, 100, 0.3));
		QVERIFY(wire(project, diagram, 200, 0.35));
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::LineWidths));
		QVERIFY(run(project).findings.isEmpty());
	}

	void isoWidthsAtTwoToOne()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		QVERIFY(CheckSettings::ruleEnabled(project.data(), Kind::LineWidths));
		Diagram *diagram = project->addNewDiagram();
		QVERIFY(wire(*project, diagram, 100, 0.25));
		QVERIFY(wire(*project, diagram, 200, 0.5));
		QVERIFY(wire(*project, diagram, 300, 0.25));
		QVERIFY(run(*project).findings.isEmpty());
	}

	void widthOffTheSeries()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *diagram = project->addNewDiagram();
		QVERIFY(wire(*project, diagram, 100, 0.25));
		QVERIFY(wire(*project, diagram, 200, 0.3));
		QVERIFY(wire(*project, diagram, 300, 0.3));
		const auto result = run(*project);
			// 0.25 and 0.30 are also closer than 2:1
		QCOMPARE(result.findings.size(), 2);
		const auto &finding = result.findings.first();
		QCOMPARE(finding.text, QStringLiteral("Wire width 0.30 mm is not an ISO 128-20 width"));
		QCOMPARE(finding.places.size(), 2);
		QVERIFY(finding.places.first().canShow());
	}

	void shapeOffTheSeries()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *diagram = project->addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 30), QetShapeItem::Rectangle);
		diagram->addItem(shape);
		QPen pen = shape->pen();
		pen.setWidthF(0.4 * project->pxPerMm());
		shape->setPen(pen);
		const auto result = run(*project);
		QCOMPARE(result.findings.size(), 1);
		QCOMPARE(result.findings.first().text,
				 QStringLiteral("Shape width 0.40 mm is not an ISO 128-20 width"));
		pen.setWidthF(0.5 * project->pxPerMm());
		shape->setPen(pen);
		QVERIFY(run(*project).findings.isEmpty());
	}

	void widthsCloserThanTwoToOne()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *diagram = project->addNewDiagram();
		QVERIFY(wire(*project, diagram, 100, 0.25));
		QVERIFY(wire(*project, diagram, 200, 0.35));
		const auto result = run(*project);
		QCOMPARE(result.findings.size(), 1);
		QCOMPARE(result.findings.first().text, QStringLiteral(
			"Line widths 0.25 mm and 0.35 mm: thick lines must be at least twice thin ones (ISO 128-20)"));
		QCOMPARE(result.findings.first().places.size(), 2);
	}

	static QetShapeItem *shapeOf(Diagram *diagram, qreal width_mm, qreal px_per_mm)
	{
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 30), QetShapeItem::Rectangle);
		diagram->addItem(shape);
		QPen pen = shape->pen();
		pen.setWidthF(width_mm * px_per_mm);
		shape->setPen(pen);
		return shape;
	}

		/// ISO 128-20 steps by about 1.4 and rounds: 0.18 and 0.35, 0.13
		/// and 0.25 are thin and thick lines of the standard. 0.25 and
		/// 0.35 are one step apart; off the series it is 2:1
	void nominalPairs_data()
	{
		QTest::addColumn<qreal>("first");
		QTest::addColumn<qreal>("second");
		QTest::addColumn<int>("findings");
		QTest::newRow("0.18 0.35") << 0.18 << 0.35 << 0;
		QTest::newRow("0.13 0.25") << 0.13 << 0.25 << 0;
		QTest::newRow("0.25 0.5") << 0.25 << 0.5 << 0;
		QTest::newRow("0.25 0.35") << 0.25 << 0.35 << 1;
		QTest::newRow("0.18 0.25") << 0.18 << 0.25 << 1;
		QTest::newRow("0.3 0.5: off, and 1.67:1") << 0.3 << 0.5 << 2;
		QTest::newRow("0.3 0.7: off only") << 0.3 << 0.7 << 1;
		QTest::newRow("0.7 1.4") << 0.7 << 1.4 << 0;
	}

	void nominalPairs()
	{
		QFETCH(qreal, first);
		QFETCH(qreal, second);
		QFETCH(int, findings);
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *diagram = project->addNewDiagram();
		QVERIFY(wire(*project, diagram, 100, first));
		QVERIFY(wire(*project, diagram, 200, second));
		QCOMPARE(run(*project).findings.size(), findings);
	}

		/// Widths within 0.01 mm are one, whatever order the items come in
	void groupsDoNotDependOnOrder()
	{
		const QList<QList<qreal>> orders{{0.25, 0.255, 0.26, 0.5}, {0.5, 0.26, 0.25, 0.255},
										 {0.255, 0.5, 0.25, 0.26}};
		QStringList texts;
		for (const auto &widths : orders) {
			QScopedPointer<QETProject> project(millimetreProject());
			Diagram *diagram = project->addNewDiagram();
			int y = 100;
			for (qreal width : widths) {
				QVERIFY(wire(*project, diagram, y, width));
				y += 100;
			}
			const auto result = run(*project);
			texts << QString::number(result.findings.size());
			QCOMPARE(result.findings.size(), 0);
		}
			// Off the series, the three are one width and one finding
		QStringList found;
		for (const auto &widths : QList<QList<qreal>>{{0.4, 0.405, 0.41}, {0.41, 0.4, 0.405}}) {
			QScopedPointer<QETProject> project(millimetreProject());
			Diagram *diagram = project->addNewDiagram();
			int y = 100;
			for (qreal width : widths) {
				QVERIFY(wire(*project, diagram, y, width));
				y += 100;
			}
			const auto result = run(*project);
			QCOMPARE(result.findings.size(), 1);
			QCOMPARE(result.findings.first().places.size(), 3);
			found << result.findings.first().text;
		}
		QCOMPARE(found.first(), found.last());
	}

		/// A wire is taken at the width it is drawn at: its potential type's
	void potentialTypedWire()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *diagram = project->addNewDiagram();
		Conductor *typed = wire(*project, diagram, 100, 0.3); // its own width is off
		QVERIFY(typed);
		QVERIFY(wire(*project, diagram, 200, 0.5));
		QCOMPARE(run(*project).findings.size(), 2); // 0.30 off, and 1.67:1
		PotentialTypes types;
		types.setEnabled(true);
		types.setTypes({{QStringLiteral("N"), QColor(0, 0, 255), Qt::SolidLine, 2.0}}); // 0.5 mm
		project->setPotentialTypes(types);
		ConductorProperties properties = typed->properties();
		properties.m_potential_type = QStringLiteral("N");
		typed->setProperties(properties);
		QVERIFY(qAbs(typed->drawnWidth() - 2.0) < 1e-9);
		QVERIFY(run(*project).findings.isEmpty());
			// and the other way round: its own width is fine, its type's is not
		properties.cond_size = 0.5 * project->pxPerMm();
		typed->setProperties(properties);
		types.setTypes({{QStringLiteral("N"), QColor(0, 0, 255), Qt::SolidLine, 1.2}}); // 0.3 mm
		project->setPotentialTypes(types);
		const auto result = run(*project);
		QVERIFY(!result.findings.isEmpty());
		QCOMPARE(result.findings.first().text,
				 QStringLiteral("Wire width 0.30 mm is not an ISO 128-20 width"));
	}

		/// The same off-series shape width on two folios is two findings
		/// to accept, not one
	void shapeFindingsHaveTheirOwnIds()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *a = project->addNewDiagram();
		Diagram *b = project->addNewDiagram();
		shapeOf(a, 0.4, project->pxPerMm());
		shapeOf(b, 0.4, project->pxPerMm());
		const auto result = run(*project);
		QCOMPARE(result.findings.size(), 2);
		QCOMPARE(result.findings.at(0).text, result.findings.at(1).text);
		const QString first = CheckSettings::findingId(Kind::LineWidths, result.findings.at(0));
		const QString second = CheckSettings::findingId(Kind::LineWidths, result.findings.at(1));
		QVERIFY(first != second);
			// and does not move between runs
		QCOMPARE(CheckSettings::findingId(Kind::LineWidths, run(*project).findings.at(0)), first);
	}

		/// Shapes the printed drawing does not show are not looked at: a
		/// hidden one, one on a layer that is off or not printed, the
		/// surface and the duct of a cabinet layout
	void shapesNotPrintedAreSkipped()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *diagram = project->addNewDiagram();
		const qreal ppm = project->pxPerMm();
		DrawingLayers::Set layers = project->drawingLayers();
		layers.layers << DrawingLayers::Layer(QStringLiteral("not printed"), QString(), true, false);
		layers.layers << DrawingLayers::Layer(QStringLiteral("hidden layer"), QString(), false, true);
		project->setDrawingLayers(layers);

		QetShapeItem *shown = shapeOf(diagram, 0.4, ppm);
		QCOMPARE(run(*project).findings.size(), 1);

		QetShapeItem *hidden = shapeOf(diagram, 0.45, ppm);
		hidden->setVisible(false);
		QetShapeItem *unprinted = shapeOf(diagram, 0.45, ppm);
		unprinted->setLayer(QStringLiteral("not printed"));
		QetShapeItem *off = shapeOf(diagram, 0.45, ppm);
		off->setLayer(QStringLiteral("hidden layer"));
		for (PanelData::Role role : {PanelData::Surface, PanelData::Duct}) {
			QetShapeItem *panel = shapeOf(diagram, 0.45, ppm);
			PanelData data = panel->panelData();
			data.role = role;
			panel->setPanelData(data);
		}
		const auto result = run(*project);
		QCOMPARE(result.findings.size(), 1);
		QCOMPARE(result.findings.first().places.size(), 1);
		QCOMPARE(result.findings.first().places.first().item.data(),
				 static_cast<QGraphicsObject *>(shown));
		// A DIN rail is on the drawing as it is
		QetShapeItem *rail = shapeOf(diagram, 0.45, ppm);
		PanelData data = rail->panelData();
		data.role = PanelData::DinRail;
		rail->setPanelData(data);
		QVERIFY(run(*project).findings.size() > 1);
	}

		/// The widths of another folio do not count
	void foliosAreApart()
	{
		QScopedPointer<QETProject> project(millimetreProject());
		Diagram *a = project->addNewDiagram();
		Diagram *b = project->addNewDiagram();
		QVERIFY(wire(*project, a, 100, 0.25));
		QVERIFY(wire(*project, b, 100, 0.35));
		QVERIFY(run(*project).findings.isEmpty());
	}
};

QET_APP_TEST_MAIN(tst_linewidthcheck)
#include "tst_linewidthcheck.moc"
