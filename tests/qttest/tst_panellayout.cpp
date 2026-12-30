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
#include "panel/panelassistant.h"
#include "panel/panelbuilder.h"
#include "panel/panelfootprint.h"
#include "editor/ui/qetelementeditor.h"
#include "editor/elementscene.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "undocommand/changeelementinformationcommand.h"
#include "undocommand/changeelementdatacommand.h"
#include "autoNum/renumberelementscommand.h"
#include <QScopeGuard>
#include "ui/elementarticleswidget.h"
#include "ui/elementinfopartwidget.h"
#include "ui/elementinfowidget.h"
#include "panel/panelcheck.h"
#include "panel/panelclimate.h"
#include "panel/panelcommands.h"
#include "panel/paneldxf.h"
#include "panel/panellayout.h"
#include "panel/panelmenu.h"
#include "panel/panelshapewidget.h"
#include "panel/panelsnap.h"
#include "panel/panelwiring.h"
#include "conductorproperties.h"
#include "diagramcontext.h"
#include "factory/elementfactory.h"
#include "factory/propertieseditorfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "projectview.h"
#include "qetdiagrameditor.h"
#include "qetresult.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "scripting/qetscriptapi.h"
#include "TerminalStrip/terminalstrip.h"

#include <QComboBox>
#include <QDomDocument>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsSceneMouseEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QListWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QUndoStack>

/**
	The 2D cabinet layout: shapes of a folio standing for a mounting
	surface, DIN rails, ducts, cut-outs and keep-out areas, devices and
	terminal strips as rectangles of their size, the holes they leave and
	the DXF of the drilling pattern, the heat balance of the enclosure.
	Every value is made up by the test.
*/
class tst_panellayout : public QObject
{
	Q_OBJECT

	Diagram *m_folio = nullptr;

	QETProject *project() const {return m_folio->project();}

		/// a mounting surface of w x h mm at 1 mm per scene unit
	QetShapeItem *surface(double w = 600, double h = 800, int origin = 0)
	{
		PanelData data = PanelData::defaults(PanelData::Surface);
		data.designation = QStringLiteral("-MP1");
		data.mm_per_unit = 1;
		data.origin = origin;
		return PanelBuilder::addSurface(m_folio, w, h, data);
	}

		/// a horizontal rail or duct along x from @p x0 to @p x1, its centre
		/// line @p y mm from the bottom edge
	QetShapeItem *profile(QetShapeItem *plate, PanelData data, double x0, double x1, double y, double width)
	{
		const PanelLayout layout(plate);
		return PanelBuilder::addPart(m_folio, layout.toSceneRect(QRectF(x0, y - width / 2, x1 - x0, width)),
									 data, QStringLiteral("profile"));
	}

	static QList<QPointF> holePoints(const PanelLayout &layout)
	{
		QList<QPointF> out;
		for (const PanelHole &h : layout.holes()) out << QPointF(h.x, h.y);
		return out;
	}

		/// a device of @p w x @p h mm on the layout, its top left corner at
		/// (@p x | @p y) mm of @p plate, standing for the schematic device
		/// of the same label
	Element *device(QetShapeItem *plate, const QString &label, double x, double y, double w = 50, double h = 50)
	{
		QDomDocument doc;
		const QDomElement def = PanelBuilder::deviceDefinition(doc, label, label, w, h, 0, 1, label);
		return PanelBuilder::addDevice(m_folio, def, label, PanelLayout(plate).toScene(QPointF(x, y)));
	}

		/// a schematic symbol with two terminals, top and bottom
	static Element *symbol(Diagram *folio, const QString &label, const QPointF &pos)
	{
		auto *collection = folio->project()->embeddedElementCollection();
		const QString name = QStringLiteral("test_panel_wiring");
		if (!collection->exist(QStringLiteral("import/%1.elmt").arg(name))) {
			QDomDocument definition;
			definition.setContent(
				QString(R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), name, definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), folio->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(pos);
		DiagramContext info = element->elementInformations();
		info.addValue(QETInformation::ELMT_LABEL, label);
		element->setElementInformations(info);
		return element;
	}

		/// a conductor between terminal @p ta of @p a and @p tb of @p b
	static Conductor *wire(Element *a, int ta, Element *b, int tb, const QString &section)
	{
		auto *c = new Conductor(a->terminals().at(ta), b->terminals().at(tb));
		a->diagram()->addItem(c);
		ConductorProperties p = c->properties();
		p.m_wire_section = section;
		c->setProperties(p);
		return c;
	}

	static bool hasFinding(const QList<PanelFinding> &list, const QString &part, const QString &text)
	{
		for (const PanelFinding &f : list)
			if (f.part == part && f.text.contains(text)) return true;
		return false;
	}

	static bool near(double a, double b) {return qAbs(a - b) < 1e-6;}

private slots:
	void initTestCase()
	{
		QVERIFY(QetAppTest::editor());
		QVERIFY(QetAppTest::diagram());
	}

	void init()
	{
		m_folio = QetAppTest::diagram()->project()->addNewDiagram();
		QVERIFY(m_folio);
	}

	void linkedFootprints_data()
	{
		QTest::addColumn<QString>("format");
		QTest::newRow("project") << QString("qet");
		QTest::newRow("database") << QString("qetdb");
	}

	void linkedFootprints()
	{
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(true);
		QTemporaryDir directory;
		QFETCH(QString, format);
		const QString path = directory.filePath("linked." + format);
		QUuid sourceId, viewId;
		QString newDrawing;
		QPointF position;
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		auto *plate = surface(600, 800);
		auto *first = symbol(schematic, "D-A", {50, 50});
		auto *second = symbol(schematic, "D-A", {100, 50});
		QVERIFY(first && second);
		auto setArticle = [](Element *e, const QString &number, int width) {
			auto info = e->elementInformations();
			info.addValue("manufacturer", "Example");
			info.addValue("manufacturer_reference", number);
			info.addValue("width_mm", QString::number(width));
			info.addValue("height_mm", "40");
			e->setElementInformations(info);
		};
		setArticle(first, "Narrow", 20);
		setArticle(second, "Wide", 70);
		const auto candidates = PanelBuilder::candidates(m_folio);
		QCOMPARE(candidates.size(), 2);
		QCOMPARE(PanelBuilder::placeDevices(plate, candidates), 2);
		Element *view = nullptr, *donor = nullptr;
		for (Element *e : m_folio->elements()) {
			const QUuid id(e->elementInformations().value("panel_source_uuid").toString());
			if (id == first->uuid()) view = e;
			if (id == second->uuid()) donor = e;
		}
		QVERIFY(view && donor);
		for (const auto &candidate : PanelBuilder::candidates(m_folio)) QVERIFY(candidate.placed);
		auto change = [&](Element *device, const QString &key, const QString &text) {
			auto old = device->elementInformations();
			auto next = old;
			next.addValue(key, text);
			project.undoStack()->push(new ChangeElementInformationCommand(device, old, next));
		};
		auto *secondView = device(plate, "D-A", 140, 400, 20, 40);
		QVERIFY(secondView);
		PanelFootprint::bind(secondView, first);
		const QString privateDrawing = secondView->location().path();
		auto editField = [](AbstractElementPropertiesEditorWidget &editor,
							const QString &key, const QString &text) {
			editor.setLiveEdit(false);
			for (auto *field : editor.findChildren<ElementInfoPartWidget *>()) {
				if (field->key() != key) continue;
				field->setText(text);
				editor.apply();
				return true;
			}
			return false;
		};
		{
			ElementInfoWidget mechanical(view);
			QVERIFY(editField(mechanical, "label", "D-B"));
		}
		QCOMPARE(first->actualLabel(), QString("D-B"));
		QCOMPARE(secondView->actualLabel(), QString("D-B"));
		QCOMPARE(view->elementInformations().value("panel_of").toString(), QString("D-B"));
		QCOMPARE(second->actualLabel(), QString("D-A"));
		PanelFootprint::setEnabled(false);
		project.undoStack()->undo();
		QCOMPARE(first->actualLabel(), QString("D-A"));
		project.undoStack()->redo();
		QCOMPARE(secondView->actualLabel(), QString("D-B"));
		change(view, "label", "Local");
		QCOMPARE(first->actualLabel(), QString("D-B"));
		project.undoStack()->undo();
		PanelFootprint::setEnabled(true);
		{
			ElementInfoWidget electrical(first);
			QVERIFY(editField(electrical, "label", "D-C"));
		}
		QCOMPARE(view->actualLabel(), QString("D-C"));
		QCOMPARE(secondView->actualLabel(), QString("D-C"));
		const auto oldDrawing = view->location();
		const auto oldSize = view->size();
		newDrawing = donor->location().path();
		view->setRotation(90);
		position = view->pos();
		sourceId = first->uuid();
		viewId = view->uuid();
		{
			ElementArticlesWidget article(first);
			QVERIFY(editField(article, "manufacturer_reference", "Wide"));
		}
		QCOMPARE(view->location().path(), newDrawing);
		QCOMPARE(secondView->location().path(), newDrawing);
		QCOMPARE(view->size(), donor->size());
		QCOMPARE(PanelLayout::infoNumber(view, "width_mm"), 70.);
		QCOMPARE(view->pos(), position);
		QCOMPARE(view->rotation(), 90.);
		QCOMPARE(view->uuid(), viewId);
		project.undoStack()->undo();
		QCOMPARE(view->location().path(), oldDrawing.path());
		QCOMPARE(view->size(), oldSize);
		project.undoStack()->redo();
		// Editing one placement must not turn its size into another
		// catalogue drawing for all devices of the same article.
		change(first, "width", "35");
		QCOMPARE(view->size().width(), 35);
		QCOMPARE(donor->size().width(), 70);
		change(first, "manufacturer_reference", "Narrow");
		QCOMPARE(view->size(), oldSize);
		change(first, "manufacturer_reference", "Wide");
		QCOMPARE(view->size(), donor->size());
		QCOMPARE(view->rotation(), 90.);
		change(first, "manufacturer_reference", "Unknown");
		QCOMPARE(view->location().path(), newDrawing);
		QVERIFY(hasFinding(PanelCheck::check(PanelLayout(plate), 100), "D-C", "Unknown"));
		project.undoStack()->undo();
		QVERIFY(!view->elementInformations().contains("panel_pending_reference"));
		project.setFilePath(path);
		QVERIFY(project.write().isOk());

		QETProject back(path);
		QCOMPARE(back.state(), QETProject::Ok);
		const auto previousArticle = ElementsLocation(privateDrawing, &back).xml().firstChildElement("panel_article");
		QCOMPARE(previousArticle.attribute("manufacturer_reference"), QString("Narrow"));
		auto *saved = back.buildSymbol(viewId);
		QVERIFY(saved);
		QCOMPARE(saved->location().path(), newDrawing);
		QCOMPARE(saved->actualLabel(), QString("D-C"));
		QCOMPARE(QUuid(saved->elementInformations().value("panel_source_uuid").toString()), sourceId);
		QCOMPARE(saved->pos(), position);
		QCOMPARE(saved->rotation(), 90.);
		auto *savedSource = back.buildSymbol(sourceId);
		QVERIFY(savedSource);
		auto info = savedSource->elementInformations();
		auto narrow = info;
		narrow.addValue("manufacturer_reference", "Narrow");
		back.undoStack()->push(new ChangeElementInformationCommand(savedSource, info, narrow));
		QCOMPARE(saved->size(), oldSize);
		QCOMPARE(PanelLayout::infoNumber(saved, "width_mm"), 20.);
		QVERIFY(saved->location().path() != newDrawing);
	}

	void resizedFootprint_data() { linkedFootprints_data(); }

	void resizedFootprint()
	{
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(true);
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		auto *plate = surface();
		auto *source = symbol(schematic, "K1", {20, 20});
		auto *view = device(plate, "K1", 150, 200, 20, 40);
		auto *second = device(plate, "K1", 300, 200, 20, 40);
		auto *other = device(plate, "K2", 400, 200, 20, 40);
		QVERIFY(source && view && second && other);
		QVERIFY(other->setFootprintDrawing(view->location()));
		auto data = source->elementInformations();
		data.addValue("width", "20");
		data.addValue("height", "40");
		source->setElementInformations(data);
		auto candidates = PanelBuilder::candidates(m_folio);
		QCOMPARE(candidates.size(), 1);
		QCOMPARE(candidates.first().width_mm, 20.);
		QCOMPARE(candidates.first().height_mm, 40.);
		PanelFootprint::bind(view, source);
		PanelFootprint::bind(second, source);
		view->setRotation(90);
		const auto pos = view->pos();
		const auto original = view->drawingRect();
		const auto shared = other->drawingRect();
		const auto id = view->uuid();
		auto apply = [&](const QString &field, const QString &value) {
			ElementArticlesWidget widget(source);
			widget.setLiveEdit(false);
			for (auto *part : widget.findChildren<ElementInfoPartWidget *>())
				if (part->key() == field) {
					part->setText(value);
					widget.apply();
					return true;
				}
			return false;
		};
		QVERIFY(apply("width", "30"));
		const auto wider = QTransform::fromScale(1.5, 1).mapRect(original);
		QCOMPARE(view->drawingRect(), wider);
		QCOMPARE(second->size(), QSize(30, 40));
		QCOMPARE(other->drawingRect(), shared);
		QVERIFY(apply("height", "20"));
		const auto resized = QTransform::fromScale(1.5, .5).mapRect(original);
		QCOMPARE(view->drawingRect(), resized);
		QCOMPARE(view->pos(), pos);
		QCOMPARE(view->rotation(), 90.);
		project.undoStack()->undo();
		QCOMPARE(view->drawingRect(), wider);
		QCOMPARE(PanelLayout::infoNumber(source, "height"), 40.);
		project.undoStack()->undo();
		QCOMPARE(view->drawingRect(), original);
		QCOMPARE(second->size(), QSize(20, 40));
		project.undoStack()->redo();
		project.undoStack()->redo();
		QCOMPARE(view->drawingRect(), resized);
		PanelFootprint::setEnabled(false);
		QVERIFY(apply("width", "60"));
		QCOMPARE(view->drawingRect(), resized);
		project.undoStack()->undo();
		QTemporaryDir directory;
		QFETCH(QString, format);
		project.setFilePath(directory.filePath("resized." + format));
		QVERIFY(project.write().isOk());
		QETProject reopened(project.filePath());
		QCOMPARE(reopened.state(), QETProject::Ok);
		auto *saved = reopened.buildSymbol(id);
		QVERIFY(saved);
		QCOMPARE(saved->drawingRect(), resized);
		QCOMPARE(saved->pos(), pos);
		QCOMPARE(saved->rotation(), 90.);
		QCOMPARE(saved->elementInformations().value("panel_source_uuid").toString(),
				 source->uuid().toString());
	}

		// Place devices takes the sizes of the main article (Parts tab)
		// when a device has no width_mm, height_mm or depth_mm (#2214)
	void sizesFromArticle_data()
	{
		QTest::addColumn<bool>("sync");
		QTest::newRow("sync off") << false;
		QTest::newRow("sync on") << true;
	}

	void sizesFromArticle()
	{
		QFETCH(bool, sync);
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(sync);
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		surface();
		auto *article_only = symbol(schematic, "K1", {20, 20});
		auto *both = symbol(schematic, "K2", {80, 20});
		auto *own_only = symbol(schematic, "K3", {140, 20});
		auto *part_own = symbol(schematic, "K4", {200, 20});
		auto *unusable_own = symbol(schematic, "K5", {260, 20});
		QVERIFY(article_only && both && own_only && part_own && unusable_own);
		auto set = [](Element *e, const QHash<QString, QString> &values) {
			auto info = e->elementInformations();
			for (auto it = values.cbegin(); it != values.cend(); ++it) info.addValue(it.key(), it.value());
			e->setElementInformations(info);
		};
		set(article_only, {{"width", "45"}, {"height", "57,5"}, {"depth", "73"},
						   {"rail_axis", "30"}});
		set(both, {{"width", "45"}, {"height", "57.5"}, {"depth", "73"}, {"rail_axis", "30"},
				   {"width_mm", "20"}, {"height_mm", "40"}, {"depth_mm", "60"},
				   {"rail_axis_mm", "25"}});
		set(own_only, {{"width_mm", "20"}, {"height_mm", "40"}, {"depth_mm", "60"},
					   {"rail_axis", "30"}});
		set(part_own, {{"width", "45"}, {"height", "57.5"}, {"width_mm", "20"}});
		set(unusable_own, {{"width", "45"}, {"height", "57.5"}, {"width_mm", " "}, {"height_mm", "0"}});
		const auto candidates = PanelBuilder::candidates(m_folio);
		QCOMPARE(candidates.size(), 5);
		QCOMPARE(candidates.at(0).label, QString("K1"));
		QCOMPARE(candidates.at(0).width_mm, 45.);
		QCOMPARE(candidates.at(0).height_mm, 57.5);
		QCOMPARE(candidates.at(0).depth_mm, 73.);
		QCOMPARE(candidates.at(0).rail_axis_mm, 30.);
			// a device's own sizes stay, unless keeping footprints in sync
			// prefers the article; all three from the same place
		QCOMPARE(candidates.at(1).width_mm, sync ? 45. : 20.);
		QCOMPARE(candidates.at(1).height_mm, sync ? 57.5 : 40.);
		QCOMPARE(candidates.at(1).depth_mm, sync ? 73. : 60.);
		QCOMPARE(candidates.at(1).rail_axis_mm, sync ? 30. : 25.);
		QCOMPARE(candidates.at(2).width_mm, 20.);
		QCOMPARE(candidates.at(2).height_mm, 40.);
		QCOMPARE(candidates.at(2).depth_mm, 60.);
			// the rail axis comes from where the sizes come from
		QCOMPARE(candidates.at(2).rail_axis_mm, 0.);
			// never the width of one and the height of the other
		QCOMPARE(candidates.at(3).width_mm, sync ? 45. : 20.);
		QCOMPARE(candidates.at(3).height_mm, sync ? 57.5 : 0.);
			// a blank or zero size of its own does not hide the article
		QCOMPARE(candidates.at(4).width_mm, 45.);
		QCOMPARE(candidates.at(4).height_mm, 57.5);
	}

	void deletedDeviceFootprint_data()
	{
		linkedFootprints_data();
	}

	void deletedDeviceFootprint()
	{
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(true);
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		auto *plate = surface();
		auto *source = symbol(schematic, "K1", {20, 20});
		auto *other = symbol(schematic, "K1", {80, 20});
		auto *view = device(plate, "K1", 10, 100);
		QVERIFY(source && other && view);
		PanelFootprint::bind(view, source);
		DiagramContent removed;
		removed.m_elements << source;
		project.undoStack()->push(new DeleteQGraphicsItemCommand(schematic, removed));
		QVERIFY(!project.buildSymbol(source->uuid()));
		auto rename = [&](const QString &name) {
			const auto info = view->elementInformations();
			auto next = info;
			next.addValue("label", name);
			project.undoStack()->push(new ChangeElementInformationCommand(view, info, next));
		};
		rename("Local");
		QCOMPARE(other->actualLabel(), QString("K1"));
		QCOMPARE(view->actualLabel(), QString("Local"));
		const auto binding = source->uuid().toString();
		QCOMPARE(view->elementInformations().value("panel_source_uuid").toString(), binding);
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		QFETCH(QString, format);
		project.setFilePath(directory.filePath("local." + format));
		QVERIFY(project.write().isOk());
		QETProject reopened(project.filePath());
		QCOMPARE(reopened.state(), QETProject::Ok);
		auto *saved = reopened.buildSymbol(view->uuid());
		QVERIFY(saved);
		QCOMPARE(saved->actualLabel(), QString("Local"));
		QCOMPARE(saved->elementInformations().value("panel_source_uuid").toString(), binding);
		project.undoStack()->undo();
		QCOMPARE(view->actualLabel(), QString("K1"));
		project.undoStack()->undo();
		QCOMPARE(project.buildSymbol(source->uuid()), source);
		project.undoStack()->redo();
		project.undoStack()->redo();
		QCOMPARE(view->actualLabel(), QString("Local"));
		project.undoStack()->undo();
		project.undoStack()->undo();
		rename("K2");
		QCOMPARE(source->actualLabel(), QString("K2"));
		QCOMPARE(other->actualLabel(), QString("K1"));
	}

	void editRememberedFootprint_data()
	{
		linkedFootprints_data();
	}

	void editRememberedFootprint()
	{
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(true);
		QTemporaryDir directory;
		QFETCH(QString, format);
		const auto path = directory.filePath("edited." + format);
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		auto *plate = surface();
		auto *source = symbol(schematic, "K1", {20, 20});
		auto *view = device(plate, "K1", 10, 200, 20, 40);
		auto *donor = device(plate, "K2", 100, 200, 70, 40);
		QVERIFY(source && view && donor);
		auto info = source->elementInformations();
		info.addValue("manufacturer", "Example");
		info.addValue("manufacturer_reference", "Narrow");
		source->setElementInformations(info);
		PanelFootprint::bind(view, source);
		auto wide = info;
		wide.addValue("manufacturer_reference", "Wide");
		auto donorInfo = donor->elementInformations();
		donorInfo.addValue("manufacturer", "Example");
		donorInfo.addValue("manufacturer_reference", "Wide");
		donor->setElementInformations(donorInfo);
		const auto drawing = view->location();
		project.undoStack()->push(new ChangeElementInformationCommand(source, info, wide));
		QCOMPARE(view->location(), donor->location());
		QCOMPARE(drawing.xml().firstChildElement("panel_article")
				.attribute("manufacturer_reference"), QString("Narrow"));
		project.setFilePath(path);
		QVERIFY(project.write().isOk());

		QETElementEditor editor;
		editor.fromLocation(drawing);
		// The schematic can remember another article while the editor is open.
		auto alternative = info;
		alternative.addValue("manufacturer_reference", "Alternate");
		PanelFootprint::describeArticle(drawing.xml(), alternative);
		auto data = editor.elementScene()->elementData();
		data.m_drawing_information = QStringLiteral("Edited drawing");
		editor.elementScene()->setElementData(data);
		QVERIFY(editor.toLocation(drawing));
		QVERIFY(project.projectWasModified());
		const auto copy = directory.filePath("drawing.elmt");
		QVERIFY(editor.toFile(copy));
		QETElementEditor fileEditor;
		fileEditor.fromFile(copy);
		QVERIFY(fileEditor.toFile(copy));
		fileEditor.elementScene()->reset();
		QFile file(copy);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QDomDocument exported;
		QVERIFY(exported.setContent(&file));
		QCOMPARE(exported.elementsByTagName("panel_article").count(), 2);
		editor.elementScene()->reset();
		QVERIFY(project.write().isOk());
		QETProject reopened(path);
		QCOMPARE(reopened.state(), QETProject::Ok);
		const auto definition = ElementsLocation(drawing.path(), &reopened).xml();
		QCOMPARE(definition.firstChildElement("informations").text(), QString("Edited drawing"));
		QCOMPARE(definition.firstChildElement("panel_article")
				.attribute("manufacturer_reference"), QString("Narrow"));
		const auto next = definition.firstChildElement("panel_article")
				.nextSiblingElement("panel_article");
		QCOMPARE(next.attribute("manufacturer_reference"), QString("Alternate"));
		QCOMPARE(next.attribute("manufacturer"), QString("Example"));
		auto *restored = reopened.buildSymbol(source->uuid());
		auto *footprint = reopened.buildSymbol(view->uuid());
		QVERIFY(restored && footprint);
		reopened.undoStack()->push(new ChangeElementInformationCommand(restored, wide, info));
		QCOMPARE(footprint->location().path(), drawing.path());
		QCOMPARE(PanelLayout::infoNumber(footprint, "width_mm"), 20.);
	}

	void uncertainFootprint()
	{
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(true);
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		auto *plate = surface(600, 800);
		auto *source = symbol(schematic, "Demo1", {20, 20});
		QVERIFY(source);
		auto *view = device(plate, "Demo1", 10, 200);
		QVERIFY(view);
		auto change = [&](Element *device, const QString &key, const QString &text) {
			auto info = device->elementInformations();
			auto next = info;
			next.addValue(key, text);
			project.undoStack()->push(new ChangeElementInformationCommand(device, info, next));
		};
		// Earlier versions placed cabinet_layout views with only panel_of.
		change(source, "label", "Demo2");
		QCOMPARE(view->actualLabel(), QString("Demo2"));
		QCOMPARE(QUuid(view->elementInformations().value("panel_source_uuid").toString()), source->uuid());
		project.undoStack()->undo();
		QCOMPARE(view->actualLabel(), QString("Demo1"));
		auto data = source->elementData();
		data.m_informations.addValue("label", "Demo2");
		project.undoStack()->push(new ChangeElementDataCommand(source, data));
		QCOMPARE(view->actualLabel(), QString("Demo2"));
		project.undoStack()->undo();
		RenumberElementsCommand::ElementChange numbered;
		numbered.element = source;
		numbered.old_infos = source->elementInformations();
		numbered.new_infos = data.m_informations;
		project.undoStack()->push(new RenumberElementsCommand(&project, {numbered}, {}, {}, "Renumber"));
		QCOMPARE(view->actualLabel(), QString("Demo2"));
		project.undoStack()->undo();
		QCOMPARE(view->actualLabel(), QString("Demo1"));
		project.undoStack()->redo();
		QCOMPARE(view->actualLabel(), QString("Demo2"));
		auto info = source->elementInformations();
		info.addValue("formula", "Demo2");
		info.addValue("manufacturer", "Example");
		source->setElementInformations(info);
		change(view, "label", "Demo9");
		QCOMPARE(source->actualLabel(), QString("Demo2"));
		QCOMPARE(view->actualLabel(), QString("Demo2"));
		QCOMPARE(source->elementInformations().value("formula").toString(), QString("Demo2"));

		for (int width : {30, 60}) {
			auto *drawing = device(plate, QString::number(width), 100 + width, 200, width, 40);
			QVERIFY(drawing);
			auto article = drawing->elementInformations();
			article.addValue("manufacturer", "Example");
			article.addValue("manufacturer_reference", "Ambiguous");
			drawing->setElementInformations(article);
		}
		const auto original = view->location().path();
		change(source, "manufacturer_reference", "Ambiguous");
		QCOMPARE(view->location().path(), original);
		QVERIFY(hasFinding(PanelCheck::check(PanelLayout(plate), 100), "Demo2", "Ambiguous"));
		m_folio = project.addNewDiagram();
		auto *otherPlate = surface();
		auto plateData = otherPlate->panelData();
		plateData.mm_per_unit = 2;
		otherPlate->setPanelData(plateData);
		auto *otherView = device(otherPlate, "Demo3", 100, 200);
		QVERIFY(otherView);
		auto offScale = otherView->elementInformations();
		offScale.addValue("manufacturer", "Example");
		offScale.addValue("manufacturer_reference", "Other scale");
		otherView->setElementInformations(offScale);
		change(source, "manufacturer_reference", "Other scale");
		QCOMPARE(view->location().path(), original);
		QVERIFY(hasFinding(PanelCheck::check(PanelLayout(plate), 100), "Demo2", "Other scale"));

		auto orphan = view->elementInformations();
		orphan.addValue("panel_source_uuid", "invalid-source-id", false);
		view->setElementInformations(orphan);
		change(view, "label", "Other");
		QCOMPARE(view->actualLabel(), QString("Demo2"));
		QCOMPARE(source->actualLabel(), QString("Demo2"));
	}

	void keepExtraPanelData()
	{
		QDomDocument input;
		QVERIFY(input.setContent(QStringLiteral(
			"<panel role='surface' designation='Plate'>"
			"<extra mount='left'><point x='35'>datum</point></extra>"
			"<extra mount='right'/></panel>")));
		auto panel = PanelData::fromXml(input.documentElement());
		panel.designation = QStringLiteral("Renamed plate");
		QDomDocument output;
		const auto saved = panel.toXml(output);
		QCOMPARE(saved.attribute("designation"), panel.designation);
		const auto first = saved.firstChildElement("extra");
		QCOMPARE(first.attribute("mount"), QString("left"));
		QCOMPARE(first.firstChildElement("point").attribute("x"), QString("35"));
		QCOMPARE(first.firstChildElement("point").text(), QString("datum"));
		QCOMPARE(first.nextSiblingElement("extra").attribute("mount"), QString("right"));
		QVERIFY(PanelData::fromXml(saved) == panel);
	}

	void dataRoundTrip_data()
	{
		QTest::addColumn<int>("role");
		for (PanelData::Role r : {PanelData::Surface, PanelData::DinRail, PanelData::Duct,
								  PanelData::Cutout, PanelData::Keepout})
			QTest::newRow(qPrintable(PanelData::roleName(r))) << int(r);
	}

	void dataRoundTrip()
	{
		QFETCH(int, role);
		PanelData data = PanelData::defaults(PanelData::Role(role));
		data.designation = QStringLiteral("-X1");
		data.article = QStringLiteral("free text");
		if (data.role == PanelData::Surface) {
			data.mm_per_unit = 2.5;
			data.origin = 2;
			data.thickness = 2;
		}
		if (data.isLengthPart()) data.rows = 2;
		if (data.role == PanelData::Cutout) {
			data.cutout.type = PanelHole::Rectangle;
			data.cutout.d1 = 92;
			data.cutout.d2 = 45;
			data.cutout.r = 3;
		}
		QDomDocument doc;
		const PanelData back = PanelData::fromXml(data.toXml(doc));
		QVERIFY(back == data);

			// kept by the shape in the project file
		QetShapeItem *shape = PanelBuilder::addPart(m_folio, QRectF(0, 0, 100, 50), data, QString());
		QVERIFY(shape);
		auto *copy = new QetShapeItem(QPointF(), QPointF(10, 10));
		m_folio->addItem(copy);
		QVERIFY(copy->fromXml(shape->toXml(doc)));
		QVERIFY(copy->panelData() == data);
	}

	void unknownRoleIsNoPart()
	{
		QDomDocument doc;
		QVERIFY(doc.setContent(QStringLiteral("<panel role=\"something\"/>")));
		QVERIFY(PanelData::fromXml(doc.documentElement()).isNull());
		auto *shape = new QetShapeItem(QPointF(), QPointF(10, 10));
		m_folio->addItem(shape);
		QVERIFY(!shape->isPanelPart());
		QVERIFY(shape->toXml(doc).firstChildElement(QStringLiteral("panel")).isNull());
	}

	void zeroPoints_data()
	{
		QTest::addColumn<int>("origin");
		QTest::addColumn<QPointF>("corner");   // where (0,0) lies: 0 left/top, 1 right/bottom
		QTest::newRow("bottom left") << 0 << QPointF(0, 1);
		QTest::newRow("top left") << 1 << QPointF(0, 0);
		QTest::newRow("top right") << 2 << QPointF(1, 0);
		QTest::newRow("bottom right") << 3 << QPointF(1, 1);
	}

	void zeroPoints()
	{
		QFETCH(int, origin);
		QFETCH(QPointF, corner);
		QetShapeItem *plate = surface(600, 800, origin);
		const PanelLayout layout(plate);
		QCOMPARE(layout.widthMm(), 600.0);
		QCOMPARE(layout.heightMm(), 800.0);
		const QRectF r = layout.sceneRect();
		const QPointF zero(r.left() + corner.x() * r.width(), r.top() + corner.y() * r.height());
		QCOMPARE(layout.toScene(QPointF(0, 0)), zero);
		QCOMPARE(layout.toMm(zero), QPointF(0, 0));
		for (const QPointF &p : {QPointF(10, 20), QPointF(599, 1), QPointF(300, 400)})
			QCOMPARE(layout.toMm(layout.toScene(p)), p);
	}

	void fittingScale()
	{
			// a plate larger than the folio is drawn smaller
		const double k = PanelBuilder::fittingScale(m_folio, 2000, 2000);
		const QRectF area = m_folio->border_and_titleblock.insideBorderRect();
		QVERIFY(2000 / k <= area.width());
		QVERIFY(2000 / k <= area.height());
		QVERIFY(PanelBuilder::fittingScale(m_folio, 100, 100) <= k);
	}

	void railFixingRow()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		rail.spacing = 100;
		rail.end_distance = 25;
		rail.fixing.type = PanelHole::Thread;
		rail.fixing.d1 = 5;
		profile(plate, rail, 50, 550, 400, 35);
		const PanelLayout layout(plate);
		QCOMPARE(layout.profiles().size(), 1);
		QCOMPARE(layout.profiles().first().length_mm, 500.0);
		QCOMPARE(layout.profiles().first().width_mm, 35.0);
		const QList<QPointF> expected = {QPointF(75, 400), QPointF(175, 400), QPointF(275, 400),
										 QPointF(375, 400), QPointF(475, 400), QPointF(525, 400)};
		QCOMPARE(holePoints(layout), expected);
		for (const PanelHole &h : layout.holes()) {
			QCOMPARE(h.kindName(), QStringLiteral("M5"));
			QCOMPARE(h.source, QStringLiteral("DIN rail"));
		}
		QVERIFY(layout.warnings().isEmpty());
	}

	void shortPartHasOneHole()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		rail.end_distance = 25;
		profile(plate, rail, 100, 140, 200, 35);
		QCOMPARE(holePoints(PanelLayout(plate)), QList<QPointF>{QPointF(120, 200)});
	}

	void onlyEndHolesWithoutSpacing()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		rail.spacing = 0;
		rail.end_distance = 10;
		profile(plate, rail, 100, 400, 200, 35);
		QCOMPARE(holePoints(PanelLayout(plate)), (QList<QPointF>{QPointF(110, 200), QPointF(390, 200)}));
	}

	void tooSmallSpacing()
	{
			// a spacing near 0 from a file or a script: the end holes only,
			// not one hole every micrometre
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		rail.spacing = 1e-6;
		rail.end_distance = 10;
		QetShapeItem *shape = profile(plate, rail, 100, 400, 200, 35);
		const PanelLayout layout(plate);
		QCOMPARE(holePoints(layout), (QList<QPointF>{QPointF(110, 200), QPointF(390, 200)}));
		QCOMPARE(layout.warnings().size(), 1);
			// the smallest spacing still counts: 10, 11, ..., 290 mm along the rail
		rail.spacing = PanelLayout::kMinSpacingMm;
		project()->undoStack()->push(new ChangePanelDataCommand(shape, rail));
		const PanelLayout fine(plate);
		QCOMPARE(fine.holes().size(), 281);
		QVERIFY(fine.warnings().isEmpty());
	}

	void ductTwoRows()
	{
		QetShapeItem *plate = surface();
		PanelData duct = PanelData::defaults(PanelData::Duct);
		duct.rows = 2;
		duct.spacing = 0;
		duct.end_distance = 20;
		duct.fixing.type = PanelHole::Drill;
		duct.fixing.d1 = 4.5;
		profile(plate, duct, 0, 600, 700, 40);
		const QList<QPointF> points = holePoints(PanelLayout(plate));
		QCOMPARE(points.size(), 4);
		QVERIFY(points.contains(QPointF(20, 690)));
		QVERIFY(points.contains(QPointF(20, 710)));
		QVERIFY(points.contains(QPointF(580, 690)));
		QVERIFY(points.contains(QPointF(580, 710)));
		QCOMPARE(PanelLayout(plate).holes().first().kindName(), QStringLiteral("D4.5"));
	}

	void verticalProfile()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		rail.spacing = 0;
		rail.end_distance = 25;
		QVERIFY(PanelBuilder::addProfile(plate, rail, false, 400, 35, 100));
		const PanelLayout layout(plate);
		QCOMPARE(layout.profiles().first().length_mm, 400.0);
		QCOMPARE(holePoints(layout), (QList<QPointF>{QPointF(100, 225), QPointF(100, 575)}));
	}

	void keepoutAndOutside()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		rail.spacing = 100;
		rail.end_distance = 25;
		profile(plate, rail, 50, 550, 400, 35);
		QVERIFY(PanelBuilder::addKeepout(plate, QRectF(150, 350, 50, 100)));
		PanelHole hole;
		hole.d1 = 8;
		hole.x = 300;
		hole.y = 795;   // reaches beyond the edge, its centre inside
		QVERIFY(PanelBuilder::addCutout(plate, hole, QStringLiteral("-H1")));
		const PanelLayout layout(plate);
		QCOMPARE(layout.keepouts().size(), 1);
		QVERIFY(!holePoints(layout).contains(QPointF(175, 400)));
		QCOMPARE(layout.holes().size(), 6);   // 5 of the rail, 1 cut-out
		QCOMPARE(layout.warnings().size(), 1);
		QVERIFY(layout.warnings().first().contains(QStringLiteral("M5")));
	}

	void cutoutSizes()
	{
		QetShapeItem *plate = surface();
		PanelHole rect;
		rect.type = PanelHole::Rectangle;
		rect.d1 = 92;
		rect.d2 = 45;
		rect.x = 200;
		rect.y = 300;
		QetShapeItem *shape = PanelBuilder::addCutout(plate, rect, QString());
		QVERIFY(shape);
		QCOMPARE(shape->rect().normalized().size(), QSizeF(92, 45));
		PanelHole round;
		round.d1 = 22.5;
		round.x = 400;
		round.y = 300;
		QetShapeItem *circle = PanelBuilder::addCutout(plate, round, QString());
		QCOMPARE(circle->shapeType(), QetShapeItem::Ellipse);
		const PanelLayout layout(plate);
		QCOMPARE(layout.holes().size(), 2);
		QStringList kinds;
		for (const PanelHole &h : layout.holes()) kinds << h.kindName();
		kinds.sort();
		QCOMPARE(kinds, (QStringList{QStringLiteral("D22.5"), QStringLiteral("R92x45")}));
	}

	void devicesOnRails()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		profile(plate, rail, 50, 550, 400, 35);
		const int holes_of_rail = PanelLayout(plate).holes().size();

		QList<PanelBuilder::Candidate> devices;
		for (int i = 1; i <= 3; ++i) {
			PanelBuilder::Candidate c;
			c.label = QStringLiteral("-Q%1").arg(i);
			c.width_mm = 18 * i;
			c.height_mm = 90;
			devices << c;
		}
		PanelBuilder::Candidate no_size;
		no_size.label = QStringLiteral("-K9");
		devices << no_size;
		QStringList report;
		QCOMPARE(PanelBuilder::placeDevices(plate, devices, &report), 3);
		QCOMPARE(report.size(), 1);
		QVERIFY(report.first().contains(QStringLiteral("-K9")));

		const PanelLayout layout(plate);
		QCOMPARE(layout.devices().size(), 3);
		double x = 55;   // 5 mm after the start of the rail, then side by side
		for (const PanelDevice &d : layout.devices()) {
			QVERIFY(d.on_rail);
			QCOMPARE(d.rect_mm.left(), x);
			QCOMPARE(d.rect_mm.center().y(), 400.0);
			QCOMPARE(d.rect_mm.height(), 90.0);
			x += d.rect_mm.width();
			QCOMPARE(d.element->elementInformations().value(QStringLiteral("panel_of")).toString(), d.designation);
		}
		QCOMPARE(layout.holes().size(), holes_of_rail);
			// one undo step for all
		project()->undoStack()->undo();
		QCOMPARE(PanelLayout(plate).devices().size(), 0);
		project()->undoStack()->redo();
		QCOMPARE(PanelLayout(plate).devices().size(), 3);
	}

		// a device with a rail axis hangs on the rail by its clip; without
		// one, or when the clip would leave it too close to the rail below,
		// it is centred on the rail as before
	void devicesOnRailAxis()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		profile(plate, rail, 50, 550, 400, 35);
		profile(plate, rail, 50, 550, 270, 35);   // the middle between them is 65 mm away

		const auto device = [](const QString &label, double w, double h, double axis) {
			PanelBuilder::Candidate c;
			c.label = label;
			c.width_mm = w;
			c.height_mm = h;
			c.rail_axis_mm = axis;
			return c;
		};
		const QList<PanelBuilder::Candidate> devices{
			device(QStringLiteral("-Q1"), 18, 90, 0),
			device(QStringLiteral("-K1"), 45, 90, 30),
			device(QStringLiteral("-K2"), 45, 150, 10),
			device(QStringLiteral("-K3"), 45, 90, 90)};
		QStringList report;
		QCOMPARE(PanelBuilder::placeDevices(plate, devices, &report), 4);
			// the two whose axis was not used are named, not the one without
		QCOMPARE(report, QStringList{QStringLiteral("Rail axis does not fit, centred on the rail: -K2, -K3")});

		QHash<QString, QRectF> rects;
		for (const PanelDevice &d : PanelLayout(plate).devices()) {
			QVERIFY(d.on_rail);
			rects.insert(d.designation, d.rect_mm);
		}
		QCOMPARE(rects.size(), 4);
		QCOMPARE(rects.value(QStringLiteral("-Q1")).center().y(), 400.0);
			// the top 30 mm above the middle of the rail
		QCOMPARE(rects.value(QStringLiteral("-K1")).bottom(), 430.0);
		QCOMPARE(rects.value(QStringLiteral("-K1")).top(), 340.0);
			// 140 mm under the rail do not fit: centred
		QCOMPARE(rects.value(QStringLiteral("-K2")).center().y(), 400.0);
			// an axis not inside the device is no axis
		QCOMPARE(rects.value(QStringLiteral("-K3")).center().y(), 400.0);
	}

		// towards the next rail, which has devices of its own, a device
		// hung by its clip reaches half way at most
	void railAxisLeavesTheNextRailItsHalf()
	{
		QetShapeItem *plate = surface();
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		profile(plate, rail, 50, 550, 400, 35);
		profile(plate, rail, 50, 550, 300, 35);

		QList<PanelBuilder::Candidate> devices(2);
		devices[0].label = QStringLiteral("-K1");
		devices[0].rail_axis_mm = 30;   // 60 mm below the rail: past the middle
		devices[1].label = QStringLiteral("-K2");
		devices[1].rail_axis_mm = 60;   // 30 mm below it, 60 on the free side
		for (auto &device : devices) {
			device.width_mm = 45;
			device.height_mm = 90;
		}
		QStringList report;
		QCOMPARE(PanelBuilder::placeDevices(plate, devices, &report), 2);
		QCOMPARE(report, QStringList{QStringLiteral("Rail axis does not fit, centred on the rail: -K1")});
		for (const PanelDevice &d : PanelLayout(plate).devices())
			QCOMPARE(d.rect_mm.bottom(), d.designation == QStringLiteral("-K1") ? 445.0 : 460.0);
	}

		/// A device too tall to be centred on the rail is hung by its rail
		/// axis when that fits; without one the rail has no room for it
	void railAxisFitsWhereCentringDoesNot()
	{
		QetShapeItem *plate = surface();
		profile(plate, PanelData::defaults(PanelData::DinRail), 50, 550, 400, 35);
		const PanelData duct = PanelData::defaults(PanelData::Duct);
		profile(plate, duct, 50, 550, 457.5, 40);   // 20 mm above the rail
		profile(plate, duct, 50, 550, 262.5, 40);   // 100 mm below it

		QList<PanelBuilder::Candidate> devices(2);
		devices[0].label = QStringLiteral("-K1");
		devices[0].rail_axis_mm = 30;
		devices[1].label = QStringLiteral("-K2");
		for (auto &device : devices) {
			device.width_mm = 45;
			device.height_mm = 90;
		}
		QStringList report;
		PanelBuilder::placeDevices(plate, devices, &report);
		QVERIFY2(!report.join(QString()).contains(QStringLiteral("-K1")), qPrintable(report.join(QLatin1Char('\n'))));
		int hung = 0;
		for (const PanelDevice &d : PanelLayout(plate).devices()) {
			if (d.designation != QStringLiteral("-K1")) continue;
			QCOMPARE(d.rect_mm.bottom(), 430.0);
			QVERIFY(d.on_rail);
			++hung;
		}
		QCOMPARE(hung, 1);
	}

	void screwedDeviceDrillingPattern()
	{
		QetShapeItem *plate = surface();
		QDomDocument patterns_doc;
		QVERIFY(patterns_doc.setContent(QStringLiteral(
			"<drillingpatterns>"
			"<pattern variant=\"Screws\"><hole type=\"2\" d1=\"4\" x=\"5\" y=\"-5\"/>"
			"<hole type=\"2\" d1=\"4\" x=\"45\" y=\"-75\"/></pattern>"
			"<pattern variant=\"Rail\" din_rail=\"1\"/>"
			"</drillingpatterns>")));
		QDomDocument doc;
		const QDomElement def = PanelBuilder::deviceDefinition(doc, QStringLiteral("-A1"), QStringLiteral("-A1"),
															   50, 80, 30, 1, QStringLiteral("-A1"),
															   patterns_doc.documentElement());
		const PanelLayout empty(plate);
		const QPointF at = empty.toScene(QPointF(100, 700));   // top left corner of the device
		Element *device = PanelBuilder::addDevice(m_folio, def, QStringLiteral("-A1"), at);
		QVERIFY(device);
		const PanelLayout layout(plate);
		QCOMPARE(layout.devices().size(), 1);
		const PanelDevice d = layout.devices().first();
		QVERIFY(!d.on_rail);
		QCOMPARE(d.variant, QStringLiteral("Screws"));
		QCOMPARE(d.depth_mm, 30.0);
		QCOMPARE(d.rect_mm, QRectF(100, 620, 50, 80));
		QCOMPARE(holePoints(layout), (QList<QPointF>{QPointF(105, 695), QPointF(145, 625)}));
	}

	void terminalStrip()
	{
		QetShapeItem *plate = surface();
		profile(plate, PanelData::defaults(PanelData::DinRail), 50, 550, 400, 35);
		Element *strip = PanelBuilder::placeTerminalStrip(plate, QStringLiteral("X1"), {5.2, 5.2, 6.2}, 50);
		QVERIFY(strip);
		const PanelLayout layout(plate);
		QCOMPARE(layout.devices().size(), 1);
		QVERIFY(qAbs(layout.devices().first().rect_mm.width() - 16.6) < 1e-6);
		QCOMPARE(layout.devices().first().rect_mm.height(), 50.0);
		QCOMPARE(strip->elementInformations().value(QStringLiteral("panel_of")).toString(), QStringLiteral("strip:X1"));
			// a line between two terminals
		const QDomElement description = strip->location().xml().firstChildElement(QStringLiteral("description"));
		QCOMPARE(description.elementsByTagName(QStringLiteral("line")).size(), 2);
			// too long for the rail
		QVERIFY(!PanelBuilder::placeTerminalStrip(plate, QStringLiteral("X2"), QList<double>(100, 6), 50));
			// a strip of the project without terminals has no widths
		TerminalStrip *empty_strip = project()->newTerminalStrip(QString(), QString(), QStringLiteral("X3"));
		QVERIFY(empty_strip);
		QVERIFY(PanelBuilder::terminalWidths(empty_strip).isEmpty());
	}

	void gridAsOneUndoStep()
	{
		QetShapeItem *plate = surface(600, 800);
		const int before = project()->undoStack()->index();
		QCOMPARE(PanelBuilder::addGrid(plate, 2, 40), 7);   // 2 side ducts, 3 across, 2 rails
		QCOMPARE(project()->undoStack()->index(), before + 1);
		const PanelLayout layout(plate);
		int rails = 0, ducts = 0;
		for (const PanelProfile &p : layout.profiles()) {
			if (p.data.role == PanelData::DinRail) {
				++rails;
				QCOMPARE(p.width_mm, 35.0);
			} else {
				++ducts;
			}
		}
		QCOMPARE(rails, 2);
		QCOMPARE(ducts, 5);
		QCOMPARE(layout.cutList().size(), 2);
		project()->undoStack()->undo();
		QCOMPARE(PanelLayout(plate).profiles().size(), 0);
			// too small for a row
		QCOMPARE(PanelBuilder::addGrid(surface(200, 100), 2, 40), 0);
	}

	void changeDataUndo()
	{
		QetShapeItem *plate = surface();
		QetShapeItem *rail = profile(plate, PanelData::defaults(PanelData::DinRail), 50, 550, 400, 35);
		PanelData changed = rail->panelData();
		changed.designation = QStringLiteral("-R1");
		changed.spacing = 50;
		project()->undoStack()->push(new ChangePanelDataCommand(rail, changed));
		QVERIFY(rail->panelData() == changed);
		project()->undoStack()->undo();
		QCOMPARE(rail->panelData().designation, QString());
		QCOMPARE(rail->panelData().spacing, 100.0);
		project()->undoStack()->redo();
		QCOMPARE(rail->panelData().designation, QStringLiteral("-R1"));
	}

	void propertiesPanel()
	{
		QetShapeItem *plate = surface();
		QetShapeItem *rail = profile(plate, PanelData::defaults(PanelData::DinRail), 50, 550, 400, 35);
		PropertiesEditorWidget *editor = PropertiesEditorFactory::propertiesEditor(
					QList<QGraphicsItem *>{rail}, nullptr, nullptr);
		auto *widget = qobject_cast<PanelShapePropertiesWidget *>(editor);
		QVERIFY(widget);
		QCOMPARE(widget->item(), rail);
		const QList<QDoubleSpinBox *> boxes = widget->findChildren<QDoubleSpinBox *>();
		QDoubleSpinBox *length = nullptr;
		for (QDoubleSpinBox *b : boxes)
			if (near(b->value(), 500)) length = b;
		QVERIFY(length);
		length->setValue(300);
		QCOMPARE(PanelLayout(plate).profiles().first().length_mm, 300.0);
		project()->undoStack()->undo();
		QCOMPARE(PanelLayout(plate).profiles().first().length_mm, 500.0);
		auto *designation = widget->findChildren<QLineEdit *>().first();
		designation->setText(QStringLiteral("-R2"));
		emit designation->editingFinished();
		QCOMPARE(rail->panelData().designation, QStringLiteral("-R2"));
		delete widget;
	}

	void dxf()
	{
		QetShapeItem *plate = surface(600, 800);
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		rail.spacing = 0;
		rail.end_distance = 25;
		profile(plate, rail, 50, 550, 400, 35);
		PanelHole slot;
		slot.type = PanelHole::Slot;
		slot.d1 = 20;
		slot.d2 = 8;
		slot.x = 300;
		slot.y = 100;
		PanelBuilder::addCutout(plate, slot, QStringLiteral("-S1"));
		const PanelLayout layout(plate);
		PanelDxf::Options options;
		options.labels = true;
		const QString text = PanelDxf::text(layout, options);
		QVERIFY(text.contains(QStringLiteral("$ACADVER\n1\nAC1009\n")));
		QVERIFY(text.contains(QStringLiteral("2\nTHREAD_M5\n")));
		QVERIFY(text.contains(QStringLiteral("2\nPLATE\n")));
		QVERIFY(text.contains(QStringLiteral("2\nLABEL\n")));
		QCOMPARE(text.count(QStringLiteral("\nCIRCLE\n")), 2);
		QCOMPARE(text.count(QStringLiteral("\nPOLYLINE\n")), 2);   // plate and slot
		QVERIFY(text.contains(QStringLiteral("40\n2.5000\n")));     // M5: radius of the nominal size
		options.thread_core = true;
		QVERIFY(PanelDxf::text(layout, options).contains(QStringLiteral("40\n2.1000\n")));   // core drill 4.2
		QVERIFY(text.endsWith(QStringLiteral("0\nEOF\n")));
		for (const QString &line : text.split(QLatin1Char('\n')))
			for (const QChar c : line) QVERIFY(c.unicode() < 128);
			// written to a file
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("plate.dxf"));
		QVERIFY(PanelDxf::write(layout, path, options));
		QFile file(path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QVERIFY(file.size() > 0);
	}

	void cutoutKindChange()
	{
			// round -> rectangular: the folio shows what the DXF holds
		QetShapeItem *plate = surface();
		PanelHole round;
		round.d1 = 22.5;
		round.x = 300;
		round.y = 300;
		QetShapeItem *shape = PanelBuilder::addCutout(plate, round, QStringLiteral("-H1"));
		QVERIFY(shape);
		QCOMPARE(shape->shapeType(), QetShapeItem::Ellipse);
		const QPointF centre = shape->mapToScene(shape->rect().normalized().center());
		PanelData data = shape->panelData();
		data.cutout.type = PanelHole::Rectangle;
		data.cutout.d1 = 92;
		data.cutout.d2 = 45;
		QUndoCommand *cmd = PanelBuilder::changeData(shape, data, 1);
		QVERIFY(cmd);
		project()->undoStack()->push(cmd);
		QCOMPARE(shape->shapeType(), QetShapeItem::Rectangle);
		QCOMPARE(shape->rect().normalized().size(), QSizeF(92, 45));
		QCOMPARE(shape->mapToScene(shape->rect().normalized().center()), centre);
		QVERIFY(shape->panelData() == data);
		QCOMPARE(PanelLayout(plate).holes().first().kindName(), QStringLiteral("R92x45"));
		project()->undoStack()->undo();
		QCOMPARE(shape->shapeType(), QetShapeItem::Ellipse);
		QCOMPARE(shape->rect().normalized().size(), QSizeF(22.5, 22.5));
		QCOMPARE(shape->panelData().cutout.type, PanelHole::Drill);
		project()->undoStack()->redo();
		QCOMPARE(shape->shapeType(), QetShapeItem::Rectangle);
			// and back to round through the properties panel
		PropertiesEditorWidget *editor = PropertiesEditorFactory::propertiesEditor(
					QList<QGraphicsItem *>{shape}, nullptr, nullptr);
		auto *widget = qobject_cast<PanelShapePropertiesWidget *>(editor);
		QVERIFY(widget);
		QComboBox *cut_kind = nullptr;
		for (QComboBox *box : widget->findChildren<QComboBox *>())
			if (box->findData(int(PanelHole::Slot)) >= 0) cut_kind = box;
		QVERIFY(cut_kind);
		cut_kind->setCurrentIndex(cut_kind->findData(int(PanelHole::Drill)));
		QCOMPARE(shape->shapeType(), QetShapeItem::Ellipse);
		QCOMPARE(shape->panelData().cutout.type, PanelHole::Drill);
		delete widget;
			// nothing to change: no command
		QVERIFY(!PanelBuilder::changeData(shape, shape->panelData(), 1));
	}

	void dxfLabelOnOneLine()
	{
			// a designation of two lines must not break the group codes
		QetShapeItem *plate = surface();
		PanelHole hole;
		hole.d1 = 8;
		hole.x = 100;
		hole.y = 100;
		QVERIFY(PanelBuilder::addCutout(plate, hole, QStringLiteral("-H1\nsecond\tline")));
		PanelDxf::Options options;
		options.labels = true;
		const QString text = PanelDxf::text(PanelLayout(plate), options);
		QVERIFY(text.contains(QStringLiteral("\n1\n-H1 second line ")));
			// still pairs of a group code and a value
		const QStringList lines = text.split(QLatin1Char('\n'));
		for (int i = 0; i + 1 < lines.size(); i += 2) {
			bool ok = false;
			lines.at(i).trimmed().toInt(&ok);
			QVERIFY2(ok, qPrintable(QStringLiteral("line %1: %2").arg(i).arg(lines.at(i))));
		}
	}

	void dxfFileNames()
	{
		QCOMPARE(PanelDxf::fileNames({QStringLiteral("-MP1"), QStringLiteral("-MP1"), QStringLiteral("-mp1"),
									  QString(), QStringLiteral("a b"), QStringLiteral("a_b"),
									  QStringLiteral("-MP1_2")}),
				 (QStringList{QStringLiteral("-MP1.dxf"), QStringLiteral("-MP1_2.dxf"), QStringLiteral("-mp1_3.dxf"),
							  QStringLiteral("surface4.dxf"), QStringLiteral("a_b.dxf"), QStringLiteral("a_b_2.dxf"),
							  QStringLiteral("-MP1_2_2.dxf")}));

			// two surfaces without a designation: two files, not one
		const int folio = int(project()->folios().indexOf(m_folio));
		QetScriptApi api(project());
		QVERIFY(api.addPanelSurface(folio, 600, 800) >= 0);
		QVERIFY(api.addPanelSurface(folio, 300, 300) >= 0);
		QTemporaryDir dir;
		const QStringList files = api.exportPanelDxf(folio, dir.path());
		QCOMPARE(files.size(), 2);
		QVERIFY(files.at(0) != files.at(1));
		for (const QString &f : files) QVERIFY2(QFileInfo::exists(f), qPrintable(f));
		QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("*.dxf")}).size(), 2);
	}

	void undoLeavesNoElement()
	{
			// a placed device leaves no definition behind when undone
		QetShapeItem *plate = surface();
		XmlElementCollection *collection = project()->embeddedElementCollection();
		QDomDocument doc;
		const QDomElement def = PanelBuilder::deviceDefinition(doc, QStringLiteral("-A7"), QStringLiteral("-A7"),
															   50, 80, 0, 1, QStringLiteral("-A7"));
		Element *device = PanelBuilder::addDevice(m_folio, def, QStringLiteral("-A7"),
												  PanelLayout(plate).toScene(QPointF(100, 700)));
		QVERIFY(device);
		const QString path = device->location().collectionPath(false);
		QVERIFY(collection->exist(path));
		project()->undoStack()->undo();
		QVERIFY(!collection->exist(path));
		QVERIFY(!m_folio->elements().contains(device));
		project()->undoStack()->redo();
		QVERIFY(collection->exist(path));
		QVERIFY(m_folio->elements().contains(device));
		QCOMPARE(PanelLayout(plate).devices().size(), 1);
	}

	void wireSizes()
	{
			// the data sheet values, nothing in between or beyond
		QCOMPARE(PanelWiring::outerDiameter(0.5), 2.2);
		QCOMPARE(PanelWiring::outerDiameter(1.5), 3.2);
		QCOMPARE(PanelWiring::outerDiameter(2.5), 3.6);
		QCOMPARE(PanelWiring::outerDiameter(240), 26.0);
		QCOMPARE(PanelWiring::outerDiameter(0.25), 0.0);
		QCOMPARE(PanelWiring::outerDiameter(2), 0.0);
		QCOMPARE(PanelWiring::outerDiameter(300), 0.0);
		QCOMPARE(PanelWiring::sectionOf(QStringLiteral("1,5")), 1.5);
		QCOMPARE(PanelWiring::sectionOf(QStringLiteral("2.5 mm²")), 2.5);
		QCOMPARE(PanelWiring::sectionOf(QStringLiteral("3x1,5")), 1.5);
		QCOMPARE(PanelWiring::sectionOf(QStringLiteral("3G1,5")), 1.5);
		QCOMPARE(PanelWiring::sectionOf(QStringLiteral("H07RN-F 5 g 2.5 mm²")), 2.5);
		QCOMPARE(PanelWiring::sectionOf(QStringLiteral("16 mm² grey")), 16.0);
		QCOMPARE(PanelWiring::sectionOf(QString()), 0.0);
		QCOMPARE(PanelWiring::innerArea(40, 60), 36.0 * 56.0);
		QCOMPARE(PanelWiring::innerArea(3, 60), 0.0);
		PanelWireRun run;
		run.length_mm = 451;
		QCOMPARE(run.cutLength(0), 460.0);
		QCOMPARE(run.cutLength(15), 490.0);
	}

	void wiringThroughDucts()
	{
		QetShapeItem *plate = surface(600, 800);
		PanelData duct = PanelData::defaults(PanelData::Duct);
		duct.designation = QStringLiteral("-KK1");
		QetShapeItem *duct_shape = profile(plate, duct, 0, 600, 700, 40);
		QVERIFY(device(plate, QStringLiteral("-WA1"), 100, 650));
		QVERIFY(device(plate, QStringLiteral("-WA2"), 400, 650));

		Diagram *schematic = project()->addNewDiagram();
		Element *a1 = symbol(schematic, QStringLiteral("-WA1"), QPointF(100, 100));
		Element *a2 = symbol(schematic, QStringLiteral("-WA2"), QPointF(300, 100));
		Element *off = symbol(schematic, QStringLiteral("-WM9"), QPointF(500, 100));
		QVERIFY(a1 && a2 && off);
		wire(a1, 1, a2, 1, QStringLiteral("2,5"));
		wire(a2, 1, off, 0, QString());   // a device off the plate: no wire on it

		PanelWiring w = PanelWiring::route(PanelLayout(plate));
		QCOMPARE(w.runs.size(), 1);
		const PanelWireRun run = w.runs.first();
		QCOMPARE(QSet<QString>({run.from, run.to}), QSet<QString>({QStringLiteral("-WA1"), QStringLiteral("-WA2")}));
		QVERIFY(run.in_duct);
		QVERIFY(run.known_diameter);
		QCOMPARE(run.section_mm2, 2.5);
			// centre (125 | 625) up into the duct, 300 mm along it, down to (425 | 625)
		QVERIFY(near(run.length_mm, 75 + 300 + 75));
		QCOMPARE(w.ducts.size(), 1);
		QCOMPARE(w.ducts.first().wires, 1);
		QVERIFY(near(w.ducts.first().used_mm2, 3.6 * 3.6));
		QVERIFY(near(w.ducts.first().percent(), 100 * 3.6 * 3.6 / (36.0 * 56.0)));
		QVERIFY(w.warnings().isEmpty());
		QCOMPARE(w.warnings(0.5).size(), 1);
		QVERIFY(w.warnings(0.5).first().startsWith(QStringLiteral("-KK1:")));
		const QString csv = w.wireListCsv(15);
		QCOMPARE(csv.count(QLatin1Char('\n')), 2);
		QVERIFY2(csv.contains(QStringLiteral(";450;480;")), qPrintable(csv));

			// a second potential without a cross-section: listed, not in
			// the fill, a warning
		wire(a1, 0, a2, 0, QString());
		w = PanelWiring::route(PanelLayout(plate));
		QCOMPARE(w.runs.size(), 2);
		QCOMPARE(w.unknown_diameter, 1);
		QCOMPARE(w.ducts.first().wires, 1);
		QVERIFY(near(w.ducts.first().used_mm2, 3.6 * 3.6));
		QCOMPARE(w.warnings().size(), 1);
		QVERIFY(w.warnings().first().startsWith(QStringLiteral("-MP1:")));
		QVERIFY(hasFinding(PanelCheck::check(PanelLayout(plate), 70), QStringLiteral("-MP1"),
						   QStringLiteral("without a known outer diameter")));

			// without a duct: the right-angled way between the centres
		project()->undoStack()->push(new ChangePanelDataCommand(duct_shape, PanelData()));
		w = PanelWiring::route(PanelLayout(plate));
		QCOMPARE(w.outside, 2);
		QCOMPARE(w.in_ducts, 0);
		QVERIFY(near(w.runs.first().length_mm, 300));
		QVERIFY(!w.runs.first().in_duct);
	}

	void layoutCheck()
	{
		QetShapeItem *plate = surface(600, 800);
		PanelData duct = PanelData::defaults(PanelData::Duct);
		duct.designation = QStringLiteral("-KK1");
		profile(plate, duct, 0, 600, 700, 40);
		profile(plate, PanelData::defaults(PanelData::DinRail), 50, 550, 400, 35);
		QVERIFY(device(plate, QStringLiteral("-CA1"), 100, 445, 18, 90));     // on the rail
		QVERIFY(device(plate, QStringLiteral("-CA2"), 110, 445, 18, 90));     // on -CA1
		QVERIFY(device(plate, QStringLiteral("-CA3"), 300, 715, 40, 40));     // in the duct
		QVERIFY(device(plate, QStringLiteral("-CA4"), 580, 200, 40, 40));     // beyond the edge
		QVERIFY(device(plate, QStringLiteral("-CA5"), 300, 200, 40, 40));     // nothing holds it
		Element *close = device(plate, QStringLiteral("-CA6"), 400, 445, 18, 90);
		QVERIFY(close);
		QVERIFY(device(plate, QStringLiteral("-CA7"), 428, 445, 18, 90));     // 10 mm right of -CA6
		DiagramContext info = close->elementInformations();
		info.addValue(QStringLiteral("clearance_mm"), QStringLiteral("20"));
		close->setElementInformations(info);
		PanelHole h = PanelData::defaults(PanelData::Cutout).cutout;
		h.x = 300;
		h.y = 100;
		QVERIFY(PanelBuilder::addCutout(plate, h, QStringLiteral("-CO1")));
		h.x = 310;
		QVERIFY(PanelBuilder::addCutout(plate, h, QStringLiteral("-CO2")));

		const QList<PanelFinding> f = PanelCheck::check(PanelLayout(plate), 70);
		QStringList texts;
		for (const PanelFinding &x : f) texts << x.part + QStringLiteral(" | ") + x.text;
		const QByteArray all = texts.join(QLatin1Char('\n')).toUtf8();
		QVERIFY2(hasFinding(f, QStringLiteral("-CA1"), QStringLiteral("lies on -CA2")), all.constData());
		QVERIFY2(hasFinding(f, QStringLiteral("-CA3"), QStringLiteral("lies in -KK1")), all.constData());
		QVERIFY2(hasFinding(f, QStringLiteral("-CA4"), QStringLiteral("beyond the mounting surface")), all.constData());
		QVERIFY2(hasFinding(f, QStringLiteral("-CA5"), QStringLiteral("neither on a DIN rail")), all.constData());
		QVERIFY2(hasFinding(f, QStringLiteral("-CA6"), QStringLiteral("10.0 mm from -CA7, 20.0 mm needed")), all.constData());
		QVERIFY2(hasFinding(f, QStringLiteral("-CO2"), QStringLiteral("cuts into a hole of -CO1"))
				 || hasFinding(f, QStringLiteral("-CO1"), QStringLiteral("cuts into a hole of -CO2")), all.constData());
			// a device on the rail with room around it is fine
		QVERIFY2(!hasFinding(f, QStringLiteral("-CA7"), QString()), all.constData());
		QVERIFY2(!hasFinding(f, QStringLiteral("-CA1"), QStringLiteral("neither")), all.constData());

			// a device of the schematic not on a layout yet
		Diagram *schematic = project()->addNewDiagram();
		QVERIFY(symbol(schematic, QStringLiteral("-NP1"), QPointF(100, 100)));
		QVERIFY(PanelCheck::notPlaced(m_folio).contains(QStringLiteral("-NP1")));
		QVERIFY(!PanelCheck::notPlaced(m_folio).contains(QStringLiteral("-CA1")));
	}

	void checkDock()
	{
		QetShapeItem *plate = surface(600, 800);
		QVERIFY(device(plate, QStringLiteral("-DK1"), 100, 200, 40, 40));
		QVERIFY(device(plate, QStringLiteral("-DK2"), 110, 200, 40, 40));
		PanelCheckDock dock;
		Diagram *folio = m_folio;
		dock.setDiagramSource([folio]() {return folio;});
		dock.refresh();
		const int expected = int(PanelCheck::check(PanelLayout(plate), PanelCheckDock::fillLimit()).size());
		QVERIFY(expected >= 1);
		QCOMPARE(dock.findings(), expected);
		QVERIFY(dock.list()->count() >= expected);
			// a click selects the part
		QListWidgetItem *item = nullptr;
		for (int i = 0; i < dock.list()->count() && !item; ++i)
			if (dock.list()->item(i)->text().startsWith(QStringLiteral("-DK1: lies on"))) item = dock.list()->item(i);
		QVERIFY(item);
		m_folio->clearSelection();
		emit dock.list()->itemClicked(item);
		QCOMPARE(m_folio->selectedItems().size(), 1);
	}

	void assistant()
	{
		PanelAssistant::Actions actions;
		Diagram *folio = m_folio;
		actions.current = [folio]() {return folio;};
		PanelAssistant a(m_folio, actions);
		QCOMPARE(a.states().size(), 6);
		QCOMPARE(a.states().first(), QStringLiteral("Not yet."));
		QetShapeItem *plate = surface(600, 800);
		QVERIFY(a.states().first() != QStringLiteral("Not yet."));   // follows the undo stack
		QCOMPARE(a.states().at(1), QStringLiteral("Not yet."));
		PanelBuilder::addGrid(plate, 2, 40);
		QVERIFY(a.states().at(1).contains(QLatin1Char('7')));
		QVERIFY(device(plate, QStringLiteral("-AS1"), 100, 200, 40, 40));
		QVERIFY(a.states().at(2).contains(QLatin1Char('1')));
	}

	void scriptApi()
	{
		const int folio = int(project()->folios().indexOf(m_folio));
		QVERIFY(folio >= 0);
		QetScriptApi api(project());
		const int index = api.addPanelSurface(folio, 600, 800, QStringLiteral("-MP1"), 1);
		QVERIFY(index >= 0);
		QVERIFY(api.shapePanel(folio, index).contains(QStringLiteral("role=\"surface\"")));
		QCOMPARE(api.addPanelGrid(folio, 2, 40), 7);
		const QJsonArray report = QJsonDocument::fromJson(api.panelReport(folio).toUtf8()).array();
		QCOMPARE(report.size(), 1);
		const QJsonObject s = report.first().toObject();
		QCOMPARE(s.value(QStringLiteral("name")).toString(), QStringLiteral("-MP1"));
		QCOMPARE(s.value(QStringLiteral("width_mm")).toDouble(), 600.0);
		QVERIFY(!s.value(QStringLiteral("holes")).toArray().isEmpty());
		QCOMPARE(s.value(QStringLiteral("cut_list")).toArray().size(), 2);
			// a shape made a keep-out area and back
		const int shape = api.addShape(folio, QStringLiteral("rectangle"), 0, 0, 10, 10);
		QVERIFY(shape >= 0);
		QVERIFY(api.setShapePanel(folio, shape, QStringLiteral("<panel role=\"keepout\"/>")));
		QVERIFY(!api.setShapePanel(folio, shape, QStringLiteral("<panel role=\"unknown\"/>")));
		QVERIFY(api.setShapePanel(folio, shape, QString()));
		QVERIFY(api.shapePanel(folio, shape).isEmpty());
		QTemporaryDir dir;
		const QStringList files = api.exportPanelDxf(folio, dir.path());
		QCOMPARE(files.size(), 1);
		QVERIFY(files.first().endsWith(QStringLiteral("-MP1.dxf")));
		QVERIFY(!api.placePanelTerminalStrip(folio, QStringLiteral("no such strip")));
			// the check, the wiring and the wire list
		const QJsonObject check = QJsonDocument::fromJson(api.panelCheck(folio).toUtf8()).object();
		QCOMPARE(check.value(QStringLiteral("surfaces")).toArray().size(), 1);
		QVERIFY(check.value(QStringLiteral("not_placed")).isArray());
		const QJsonArray wiring = QJsonDocument::fromJson(api.panelWiring(folio).toUtf8()).array();
		QCOMPARE(wiring.size(), 1);
		QCOMPARE(wiring.first().toObject().value(QStringLiteral("ducts")).toArray().size(), 5);
		const QString csv = dir.filePath(QStringLiteral("wires.csv"));
		QVERIFY(api.exportPanelWireList(folio, csv, 10));
		QVERIFY(QFileInfo(csv).size() > 0);
		QVERIFY(!api.exportPanelWireList(int(project()->folios().size()), csv));
	}

		/// a saved project reopened with lazy folios: the wiring, the wire
		/// list and the clearance read the schematic folios, which are not
		/// built yet when they are asked first
	void afterReopening()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("panel.qet"));
		{
			QETProject source;
			Diagram *const keep = m_folio;
			m_folio = source.addNewDiagram();
			QetShapeItem *plate = surface(600, 800);
			PanelData duct = PanelData::defaults(PanelData::Duct);
			duct.designation = QStringLiteral("-KK1");
			profile(plate, duct, 0, 600, 700, 40);
			QVERIFY(device(plate, QStringLiteral("-RA1"), 100, 650));
			QVERIFY(device(plate, QStringLiteral("-RA2"), 160, 650));   // 10 mm right of -RA1
			Diagram *schematic = source.addNewDiagram();
			m_folio = keep;
			Element *a1 = symbol(schematic, QStringLiteral("-RA1"), QPointF(100, 100));
			Element *a2 = symbol(schematic, QStringLiteral("-RA2"), QPointF(300, 100));
			QVERIFY(a1 && a2);
			DiagramContext info = a1->elementInformations();
			info.addValue(QStringLiteral("clearance_mm"), QStringLiteral("20"));
			a1->setElementInformations(info);
			wire(a1, 1, a2, 1, QStringLiteral("2,5"));
			source.setFilePath(path);
			QVERIFY(source.write().isOk());
		}
		qunsetenv("QET_EAGER_FOLIOS");
		QVERIFY(QETProject::lazyFolios());

			// the wiring asked first
		{
			QETProject back(path);
			QCOMPARE(back.state(), QETProject::Ok);
			QCOMPARE(back.folios().size(), 2);
			QVERIFY(!back.folios().at(1)->isLoaded());
			const QJsonArray wiring = QJsonDocument::fromJson(QetScriptApi(&back).panelWiring(0).toUtf8()).array();
			QCOMPARE(wiring.size(), 1);
			const QJsonArray runs = wiring.first().toObject().value(QStringLiteral("runs")).toArray();
			QCOMPARE(runs.size(), 1);
			QCOMPARE(runs.first().toObject().value(QStringLiteral("section_mm2")).toDouble(), 2.5);
			QCOMPARE(wiring.first().toObject().value(QStringLiteral("ducts")).toArray()
					 .first().toObject().value(QStringLiteral("wires")).toInt(), 1);
		}
			// the wire list asked first
		{
			QETProject back(path);
			QVERIFY(!back.folios().at(1)->isLoaded());
			const QString csv = dir.filePath(QStringLiteral("wires.csv"));
			QVERIFY(QetScriptApi(&back).exportPanelWireList(0, csv, 10));
			QFile file(csv);
			QVERIFY(file.open(QIODevice::ReadOnly));
			QCOMPARE(file.readAll().count('\n'), 2);   // the header and the wire
		}
			// the layout check asked first: the clearance of the schematic device
		{
			QETProject back(path);
			back.buildFolioToShow(back.folios().at(0));
			QVERIFY(!back.folios().at(1)->isLoaded());
			const QList<QetShapeItem *> plates = PanelLayout::surfaces(back.folios().at(0));
			QCOMPARE(plates.size(), 1);
			const QList<PanelFinding> f = PanelCheck::check(PanelLayout(plates.first()), 70);
			QStringList texts;
			for (const PanelFinding &x : f) texts << x.part + QStringLiteral(" | ") + x.text;
			QVERIFY2(hasFinding(f, QStringLiteral("-RA1"), QStringLiteral("10.0 mm from -RA2, 20.0 mm needed")),
					 texts.join(QLatin1Char('\n')).toUtf8().constData());
		}
	}

		/// devices on the rails of a grid lie as far from the duct above as
		/// from the one below; the positions saved in the file are rounded,
		/// which must not send them into the other duct after reopening
	void sameLengthAfterReopening()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("grid.qet"));
		double before = 0;
		{
			QETProject source;
			source.addNewDiagram();
			Diagram *schematic = source.addNewDiagram();
			QetScriptApi api(&source);
			QVERIFY(api.addPanelSurface(0, 600, 900, QStringLiteral("-MP1"), 0) >= 0);
			QVERIFY(api.addPanelGrid(0, 3, 40) > 0);
			QList<Element *> symbols;
			for (int i = 0; i < 40; ++i) {
				Element *e = symbol(schematic, QStringLiteral("-K%1").arg(i), QPointF(50 + (i % 10) * 60, 100 + (i / 10) * 100));
				QVERIFY(e);
				DiagramContext info = e->elementInformations();
				info.addValue(QStringLiteral("width_mm"), QString::number(18 + (i % 3) * 9));
				info.addValue(QStringLiteral("height_mm"), QStringLiteral("90"));
				e->setElementInformations(info);
				symbols << e;
			}
			for (int i = 0; i + 1 < 40; ++i) wire(symbols.at(i), 1, symbols.at(i + 1), 0, QStringLiteral("1,5"));
			for (int i = 0; i < 40; i += 3) wire(symbols.at(i), 0, symbols.at((i * 7 + 5) % 40), 1, QStringLiteral("2,5"));
			QCOMPARE(api.placePanelDevices(0), 40);
			const PanelWiring w = PanelWiring::route(PanelLayout(PanelLayout::surfaces(source.diagrams().at(0)).first()));
			QVERIFY(w.runs.size() > 40);
			before = w.length_mm;
			source.setFilePath(path);
			QVERIFY(source.write().isOk());
		}
		QETProject back(path);
		QCOMPARE(back.state(), QETProject::Ok);
		const PanelWiring w = PanelWiring::route(PanelLayout(PanelLayout::surfaces(back.diagrams().at(0)).first()));
		QVERIFY2(qAbs(w.length_mm - before) < 1, qPrintable(QStringLiteral("%1 mm, %2 mm before").arg(w.length_mm).arg(before)));
	}

		/// the heat balance of an enclosure of the given size with
		/// devices of the given power loss, nothing from a layout
	static PanelClimate climateOf(double w_mm, double h_mm, double d_mm, const QList<double> &watts,
								  const PanelClimateSettings &settings = PanelClimateSettings())
	{
		PanelClimate c;
		c.settings = settings;
		c.width_mm = w_mm;
		c.height_mm = h_mm;
		c.depth_mm = d_mm;
		for (double w : watts) {
			PanelClimate::Device d;
			d.watts = w;
			c.devices << d;
		}
		c.evaluate();
		return c;
	}

	static bool close(double a, double b, double tolerance = 1e-3) {return qAbs(a - b) < tolerance;}

	void climateSurfaceFactors_data()
	{
			// the effective surface of the seven installations written out
			// face by face with the surface factors of IEC/TR 60890 (top
			// 1.4 or covered 0.7, side free 0.9 or covered 0.5, no floor),
			// B width, H height, T depth
		QTest::addColumn<int>("installation");
		QTest::addColumn<double>("expected");
		const double b = 0.6, h = 0.8, t = 0.3;
		QTest::newRow("1 single, free") << 1 << 1.8 * h * (b + t) + 1.4 * b * t;
		QTest::newRow("2 single, wall") << 2 << 1.4 * b * (h + t) + 1.8 * t * h;
		QTest::newRow("3 end of row, free") << 3 << 1.4 * t * (h + b) + 1.8 * b * h;
		QTest::newRow("4 end of row, wall") << 4 << 1.4 * h * (b + t) + 1.4 * b * t;
		QTest::newRow("5 middle, free") << 5 << 1.8 * b * h + 1.4 * b * t + t * h;
		QTest::newRow("6 middle, wall") << 6 << 1.4 * b * (h + t) + t * h;
		QTest::newRow("7 middle, wall, top covered") << 7 << 1.4 * b * h + 0.7 * b * t + t * h;
	}

	void climateSurfaceFactors()
	{
		QFETCH(int, installation);
		QFETCH(double, expected);
		QVERIFY(close(PanelClimate::effectiveArea(installation, 0.6, 0.8, 0.3), expected, 1e-9));
	}

	void climateAirFactor()
	{
			// dry air of ISO 2533 at 25 °C: rho = 101325 / (287.05287 * 298.15)
			// = 1.18390 kg/m³, c_p = 1.4 * 287.05287 / 0.4 = 1004.685 J/(kg K),
			// f = 3600 / (rho * c_p) = 3.0266 m³ K / (W h); at 35 °C 3.1281
		QVERIFY(close(PanelClimate::airFactor(25), 3.0266));
		QVERIFY(close(PanelClimate::airFactor(35), 3.1281));
	}

	void climateExample()
	{
			// worked out by hand: 600 x 800 x 300 mm, single and free,
			// A_e = 1.4 * 0.6 * 0.3 + 1.8 * 0.6 * 0.8 + 1.8 * 0.3 * 0.8
			// = 0.252 + 0.864 + 0.432 = 1.548 m²; k = 3.85, k * A_e = 5.9598 W/K;
			// P = 100 + 50 = 150 W, dT = 150 / 5.9598 = 25.169 K, 50.169 °C inside;
			// to keep 35 °C at 25 °C outside: 150 - 5.9598 * 10 = 90.402 W,
			// fan 3.0266 * 90.402 / 10 = 27.361 m³/h, exchanger 9.0402 W/K
		const PanelClimate c = climateOf(600, 800, 300, {100, 50});
		QVERIFY(close(c.area_m2, 1.548));
		QVERIFY(close(c.wall_w_k, 5.9598));
		QVERIFY(close(c.power_w, 150));
		QVERIFY(close(c.rise_k, 25.169));
		QVERIFY(close(c.inside_c, 50.169));
		QVERIFY(c.needsCooling());
		QVERIFY(close(c.cooling_w, 90.402));
		QVERIFY(close(c.fan_m3h, 27.361));
		QVERIFY(close(c.exchanger_w_k, 9.0402));
		QVERIFY(!c.needsHeating());

			// half of it at the same time, 20 W of wiring: P = 75 + 20
		PanelClimateSettings s;
		s.simultaneity = 0.5;
		s.extra_w = 20;
		QVERIFY(close(climateOf(600, 800, 300, {100, 50}, s).power_w, 95));
	}

	void climateEdgeCases()
	{
			// no power loss: nothing to cool, inside as warm as outside
		const PanelClimate none = climateOf(600, 800, 300, {0, 0});
		QCOMPARE(none.without_loss, 2);
		QCOMPARE(none.power_w, 0.0);
		QCOMPARE(none.rise_k, 0.0);
		QCOMPARE(none.inside_c, 25.0);
		QVERIFY(!none.needsCooling());
		QCOMPARE(none.fan_m3h, 0.0);

			// inside allowed as warm as outside: all of P to take away, by
			// a cooling unit only (no fan, no division by zero)
		PanelClimateSettings same;
		same.ambient_c = same.inside_c = 35;
		const PanelClimate equal = climateOf(600, 800, 300, {100, 50}, same);
		QVERIFY(close(equal.cooling_w, 150));
		QCOMPARE(equal.fan_m3h, 0.0);
		QCOMPARE(equal.exchanger_w_k, 0.0);

			// outside warmer than allowed inside: the walls bring heat in,
			// 150 + 5.9598 * 5 = 179.799 W
		PanelClimateSettings hot;
		hot.ambient_c = 40;
		QVERIFY(close(climateOf(600, 800, 300, {100, 50}, hot).cooling_w, 179.799));

			// heating with the devices off: 5.9598 * (5 - (-10)) = 89.397 W
		PanelClimateSettings cold;
		cold.ambient_min_c = -10;
		const PanelClimate heated = climateOf(600, 800, 300, {100, 50}, cold);
		QVERIFY(heated.needsHeating());
		QVERIFY(close(heated.heating_w, 89.397));

			// no size: no surface, no division by zero
		const PanelClimate empty = climateOf(0, 0, 0, {});
		QCOMPARE(empty.area_m2, 0.0);
		QCOMPARE(empty.rise_k, 0.0);
	}

	void climateSettingsRoundTrip()
	{
		PanelClimateSettings s;
		QDomDocument doc;
		QVERIFY(PanelClimateSettings::fromXml(s.toXml(doc)) == s);
		s.installation = 6;
		s.ambient_c = 30.5;
		s.inside_c = 40;
		s.ambient_min_c = -15;
		s.inside_min_c = 10;
		s.k = 5.5;
		s.simultaneity = 0.8;
		s.extra_w = 12.5;
		s.width_mm = 800;
		s.height_mm = 2000;
		s.depth_mm = 600;
		QVERIFY(PanelClimateSettings::fromXml(s.toXml(doc)) == s);
			// only a surface keeps it, and only when not the default
		PanelData plate = PanelData::defaults(PanelData::Surface);
		QVERIFY(plate.toXml(doc).firstChildElement(QStringLiteral("climate")).isNull());
		plate.climate = s;
		QVERIFY(!plate.toXml(doc).firstChildElement(QStringLiteral("climate")).isNull());
		QVERIFY(PanelData::fromXml(plate.toXml(doc)) == plate);
	}

	void climateSavedUnchanged()
	{
			// a project written, opened and written again keeps <climate>
			// as it was, attribute for attribute
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		auto climateText = [](const QString &path) {
			QFile f(path);
			if (!f.open(QIODevice::ReadOnly)) return QString();
			const QString text = QString::fromUtf8(f.readAll());
			const int start = int(text.indexOf(QLatin1String("<climate")));
			if (start < 0) return QString();
			return text.mid(start, text.indexOf(QLatin1Char('>'), start) - start + 1);
		};
		PanelClimateSettings s;
		s.installation = 4;
		s.ambient_c = 28;
		s.ambient_min_c = -5;
		s.k = 4.5;
		s.extra_w = 10;
		s.width_mm = 600;
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			PanelData data = PanelData::defaults(PanelData::Surface);
			data.designation = QStringLiteral("-MP1");
			data.climate = s;
			QVERIFY(PanelBuilder::addSurface(folio, 500, 700, data));
			project.setFilePath(dir.filePath(QStringLiteral("first.qet")));
			QVERIFY(project.write().isOk());
		}
		const QString first = climateText(dir.filePath(QStringLiteral("first.qet")));
		QVERIFY(first.startsWith(QLatin1String("<climate")));
		{
			QETProject project(dir.filePath(QStringLiteral("first.qet")));
			QCOMPARE(project.state(), QETProject::Ok);
			QCOMPARE(project.diagrams().size(), 1);
			const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(project.diagrams().first());
			QCOMPARE(surfaces.size(), 1);
			QVERIFY(surfaces.first()->panelData().climate == s);
			project.setFilePath(dir.filePath(QStringLiteral("second.qet")));
			QVERIFY(project.write().isOk());
		}
		QCOMPARE(climateText(dir.filePath(QStringLiteral("second.qet"))), first);
	}

	void climateFromLayout()
	{
		QetShapeItem *plate = surface(600, 800);
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		profile(plate, rail, 50, 550, 400, 35);
		QList<PanelBuilder::Candidate> devices;
		for (int i = 1; i <= 3; ++i) {
			PanelBuilder::Candidate c;
			c.label = QStringLiteral("-Q%1").arg(i);
			c.width_mm = 18;
			c.height_mm = 90;
			c.depth_mm = 70 + 10 * i;
			devices << c;
		}
		QCOMPARE(PanelBuilder::placeDevices(plate, devices), 3);
		QHash<QString, Element *> placed;
		for (const PanelDevice &d : PanelLayout(plate).devices()) placed.insert(d.designation, d.element);
		QVERIFY(placed.value(QStringLiteral("-Q1")));
		QVERIFY(placed.value(QStringLiteral("-Q2")));
		QVERIFY(placed.value(QStringLiteral("-Q3")));
		auto setLoss = [](Element *e, const QString &value) {
			DiagramContext info = e->elementInformations();
			info.addValue(QStringLiteral("power_loss_w"), value);
			e->setElementInformations(info);
		};
		setLoss(placed.value(QStringLiteral("-Q1")), QStringLiteral("12.5"));
		setLoss(placed.value(QStringLiteral("-Q3")), QStringLiteral("3,5"));

			// -Q2 carries nothing; its device in the schematic has 7 W
		Diagram *schematic = project()->addNewDiagram();
		const int index = int(project()->folios().indexOf(schematic));
		QetScriptApi api(project());
		const QString uuid = api.addElement(index, placed.value(QStringLiteral("-Q2"))->location().toString(), 100, 100);
		QVERIFY(!uuid.isEmpty());
		QVERIFY(api.setElementLabel(index, uuid, QStringLiteral("-Q2")));
		QVERIFY(api.setElementInfo(index, uuid, QStringLiteral("power_loss_w"), QStringLiteral("7")));

		const PanelClimate c = PanelClimate::compute(plate);
		QCOMPARE(c.devices.size(), 3);
		QHash<QString, PanelClimate::Device> by_name;
		for (const PanelClimate::Device &d : c.devices) by_name.insert(d.designation, d);
		QCOMPARE(by_name.value(QStringLiteral("-Q1")).watts, 12.5);
		QCOMPARE(by_name.value(QStringLiteral("-Q2")).watts, 7.0);
		QCOMPARE(by_name.value(QStringLiteral("-Q3")).watts, 3.5);
		QCOMPARE(by_name.value(QStringLiteral("-Q1")).source, PanelClimate::tr("layout"));
		QCOMPARE(by_name.value(QStringLiteral("-Q2")).source, PanelClimate::tr("schematic"));
		QCOMPARE(c.without_loss, 0);
		QCOMPARE(c.device_w, 23.0);
			// no size given: the plate and 50 mm on every side, the deepest
			// device (100 mm) and 100 mm, at least 300 mm
		QVERIFY(c.size_estimated);
		QCOMPARE(c.width_mm, 700.0);
		QCOMPARE(c.height_mm, 900.0);
		QCOMPARE(c.depth_mm, 300.0);
	}

	void climateLeavesTerminalStripsOut()
	{
		QetShapeItem *plate = surface(600, 800);
		PanelData rail = PanelData::defaults(PanelData::DinRail);
		profile(plate, rail, 50, 550, 400, 35);
		PanelBuilder::Candidate c;
		c.label = QStringLiteral("-K1");
		c.width_mm = 45;
		c.height_mm = 90;
		QCOMPARE(PanelBuilder::placeDevices(plate, {c}), 1);
		Element *strip = PanelBuilder::placeTerminalStrip(plate, QStringLiteral("-X1"), {5.2, 5.2}, 50);
		QVERIFY(strip);
		QCOMPARE(PanelLayout(plate).devices().size(), 2);
		const PanelClimate climate = PanelClimate::compute(plate);
		QCOMPARE(climate.devices.size(), 1);
		QCOMPARE(climate.devices.first().designation, QStringLiteral("-K1"));
	}

	void climateDialog()
	{
		QetShapeItem *plate = surface(600, 800);
		PanelBuilder::Candidate c;
		c.label = QStringLiteral("-K1");
		c.width_mm = 45;
		c.height_mm = 90;
		QCOMPARE(PanelBuilder::placeDevices(plate, {c}), 1);
		Element *device = PanelLayout(plate).devices().first().element;
		const int steps = project()->undoStack()->index();

		PanelClimateDialog dialog(plate);
		auto *table = dialog.findChild<QTableWidget *>();
		QVERIFY(table);
		QCOMPARE(table->rowCount(), 1);
		QCOMPARE(dialog.current().without_loss, 1);
		QVERIFY(table->item(0, 1)->text().isEmpty());
		table->item(0, 1)->setText(QStringLiteral("20"));
		QCOMPARE(dialog.current().device_w, 20.0);
		QCOMPARE(dialog.current().without_loss, 0);
		auto *installation = dialog.findChild<QComboBox *>();
		QVERIFY(installation);
		installation->setCurrentIndex(1);
		QCOMPARE(dialog.current().settings.installation, 2);
		dialog.accept();

			// the conditions on the plate, the power loss on the device, one step
		QCOMPARE(plate->panelData().climate.installation, 2);
		QCOMPARE(PanelLayout::infoNumber(device, QStringLiteral("power_loss_w")), 20.0);
		QCOMPARE(project()->undoStack()->index(), steps + 1);
		QCOMPARE(PanelClimate::compute(plate).device_w, 20.0);
		project()->undoStack()->undo();
		QCOMPARE(plate->panelData().climate.installation, 1);
		QCOMPARE(PanelLayout::infoNumber(device, QStringLiteral("power_loss_w")), 0.0);
	}

		/// a layout device -Q2 on @p folio's surface @p plate, standing for
		/// a device -Q2 of the schematic that has 7 W
	static Element *deviceWithSchematicLoss(QETProject *project, Diagram *folio, QetShapeItem *plate)
	{
		const PanelLayout layout(plate);
		PanelBuilder::addPart(folio, layout.toSceneRect(QRectF(50, 400 - 17.5, 500, 35)),
							  PanelData::defaults(PanelData::DinRail), QStringLiteral("profile"));
		PanelBuilder::Candidate c;
		c.label = QStringLiteral("-Q2");
		c.width_mm = 18;
		c.height_mm = 90;
		if (PanelBuilder::placeDevices(plate, {c}) != 1) return nullptr;
		Element *device = PanelLayout(plate).devices().first().element;
		Diagram *schematic = project->addNewDiagram();
		const int index = int(project->folios().indexOf(schematic));
		QetScriptApi api(project);
		const QString uuid = api.addElement(index, device->location().toString(), 100, 100);
		if (uuid.isEmpty()) return nullptr;
		api.setElementLabel(index, uuid, QStringLiteral("-Q2"));
		api.setElementInfo(index, uuid, QStringLiteral("power_loss_w"), QStringLiteral("7"));
		return device;
	}

	void climateZeroPowerLoss()
	{
			// a device valued by the schematic set to 0 W in the dialog
			// stays at 0 W; clearing the cell brings the 7 W back
		QetShapeItem *plate = surface(600, 800);
		Element *device = deviceWithSchematicLoss(project(), m_folio, plate);
		QVERIFY(device);
		const PanelClimate before = PanelClimate::compute(plate);
		QCOMPARE(before.devices.size(), 1);
		QCOMPARE(before.devices.first().watts, 7.0);
		QCOMPARE(before.devices.first().source, PanelClimate::tr("schematic"));
		QVERIFY(!before.devices.first().own);
		const int steps = project()->undoStack()->index();
		{
			PanelClimateDialog dialog(plate);
			auto *table = dialog.findChild<QTableWidget *>();
			QVERIFY(table);
			QCOMPARE(table->item(0, 1)->text(), QStringLiteral("7"));
			table->item(0, 1)->setText(QStringLiteral("0"));
			QCOMPARE(dialog.current().device_w, 0.0);
			QCOMPARE(dialog.current().without_loss, 0);
			QCOMPARE(table->item(0, 2)->text(), PanelClimate::tr("layout"));
			dialog.accept();
		}
		QCOMPARE(project()->undoStack()->index(), steps + 1);
		QCOMPARE(device->elementInformations().value(QStringLiteral("power_loss_w")).toString(), QStringLiteral("0"));
		const PanelClimate zero = PanelClimate::compute(plate);
		QCOMPARE(zero.devices.first().watts, 0.0);
		QVERIFY(zero.devices.first().own);
		QCOMPARE(zero.devices.first().source, PanelClimate::tr("layout"));
		QCOMPARE(zero.devices.first().fallback_watts, 7.0);
		QCOMPARE(zero.device_w, 0.0);
		QCOMPARE(zero.without_loss, 0);
		{
				// opened again: 0 shown, OK records nothing
			PanelClimateDialog dialog(plate);
			auto *table = dialog.findChild<QTableWidget *>();
			QCOMPARE(table->item(0, 1)->text(), QStringLiteral("0"));
			QCOMPARE(dialog.current().device_w, 0.0);
			dialog.accept();
		}
		QCOMPARE(project()->undoStack()->index(), steps + 1);
		{
				// cleared: the schematic's 7 W again, the information gone
			PanelClimateDialog dialog(plate);
			auto *table = dialog.findChild<QTableWidget *>();
			table->item(0, 1)->setText(QString());
			QCOMPARE(table->item(0, 1)->text(), QStringLiteral("7"));
			QCOMPARE(table->item(0, 2)->text(), PanelClimate::tr("schematic"));
			QCOMPARE(dialog.current().device_w, 7.0);
			dialog.accept();
		}
		QCOMPARE(project()->undoStack()->index(), steps + 2);
		QVERIFY(!device->elementInformations().contains(QStringLiteral("power_loss_w")));
		QCOMPARE(PanelClimate::compute(plate).device_w, 7.0);
		project()->undoStack()->undo();
		QCOMPARE(PanelClimate::compute(plate).device_w, 0.0);
	}

	void climateZeroPowerLossSaved()
	{
			// 0 W on the layout device written and read back is still 0 W
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("zero.qet"));
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			PanelData data = PanelData::defaults(PanelData::Surface);
			data.designation = QStringLiteral("-MP1");
			data.mm_per_unit = 1;
			QetShapeItem *plate = PanelBuilder::addSurface(folio, 600, 800, data);
			QVERIFY(plate);
			Element *device = deviceWithSchematicLoss(&project, folio, plate);
			QVERIFY(device);
			DiagramContext info = device->elementInformations();
			info.addValue(QStringLiteral("power_loss_w"), QStringLiteral("0"), false);
			device->setElementInformations(info);
			QCOMPARE(PanelClimate::compute(plate).device_w, 0.0);
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject project(path);
		QCOMPARE(project.state(), QETProject::Ok);
		QetShapeItem *plate = nullptr;
		for (Diagram *folio : project.diagrams())
			if (!PanelLayout::surfaces(folio).isEmpty()) plate = PanelLayout::surfaces(folio).first();
		QVERIFY(plate);
		const PanelClimate c = PanelClimate::compute(plate);
		QCOMPARE(c.devices.size(), 1);
		QVERIFY(c.devices.first().own);
		QCOMPARE(c.devices.first().watts, 0.0);
		QCOMPARE(c.devices.first().fallback_watts, 7.0);
		QCOMPARE(c.device_w, 0.0);
	}

	void climateDialogKeepsUnstoredRounding()
	{
			// values the spin boxes round or clamp: OK without a change
			// records nothing and keeps them as they are
		QetShapeItem *plate = surface(600, 800);
		PanelData data = plate->panelData();
		data.climate.ambient_c = 30.55;
		data.climate.k = 0.05;
		data.climate.simultaneity = 0.875;
		plate->setPanelData(data);
		const PanelClimateSettings stored = plate->panelData().climate;
		const int steps = project()->undoStack()->index();
		{
			PanelClimateDialog dialog(plate);
			QVERIFY(dialog.current().settings == stored);
			dialog.accept();
		}
		QCOMPARE(project()->undoStack()->index(), steps);
		QVERIFY(plate->panelData().climate == stored);
		{
				// a box changed by the user: that value, the others kept
			PanelClimateDialog dialog(plate);
			QDoubleSpinBox *ambient = nullptr;
			for (QDoubleSpinBox *b : dialog.findChildren<QDoubleSpinBox *>())
				if (qAbs(b->value() - 30.6) < 1e-9 || qAbs(b->value() - 30.5) < 1e-9) ambient = b;
			QVERIFY(ambient);
			ambient->setValue(31);
			dialog.accept();
		}
		QCOMPARE(project()->undoStack()->index(), steps + 1);
		QCOMPARE(plate->panelData().climate.ambient_c, 31.0);
		QCOMPARE(plate->panelData().climate.k, 0.05);
		QCOMPARE(plate->panelData().climate.simultaneity, 0.875);
	}

	void sizesMovedToTheParts()
	{
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		surface();
		auto *old = symbol(schematic, "K1", {20, 20});
		auto *both = symbol(schematic, "K2", {80, 20});
		auto *parts = symbol(schematic, "K3", {140, 20});
		auto *emptied = symbol(schematic, "K4", {200, 20});
		QVERIFY(old && both && parts && emptied);
		const auto set = [](Element *e, const QHash<QString, QString> &values) {
			auto info = e->elementInformations();
			for (auto it = values.cbegin(); it != values.cend(); ++it) info.addValue(it.key(), it.value());
			e->setElementInformations(info);
		};
		set(old, {{"width_mm", "20"}, {"height_mm", "57,5"}, {"rail_axis_mm", "25"}, {"depth", "73"}});
		set(both, {{"width_mm", "45"}, {"height_mm", "57.5"}, {"depth_mm", "60"},
				   {"width", "45"}, {"height", "90"}, {"depth", "70"}});
		set(parts, {{"width", "18"}, {"height", "90,0"}});
		set(emptied, {{"width_mm", "20"}, {"height_mm", "40"}});

		auto list = PanelBuilder::candidates(m_folio);
		QCOMPARE(list.size(), 4);
			// where the sizes come from
		QVERIFY(!list.at(1).from_parts);
		QVERIFY(list.at(1).information != list.at(1).parts);
		QCOMPARE(list.at(1).information.height_mm, 57.5);
		QCOMPARE(list.at(1).parts.height_mm, 90.);
		QVERIFY(list.at(2).from_parts);
		QVERIFY(list.at(2).information.isNull());

			// K2: the sizes of the Parts tab are picked; K4: all emptied
		list[1].width_mm = 45;
		list[1].height_mm = 90;
		list[1].depth_mm = 70;
		list[3].width_mm = list[3].height_mm = 0;
		const auto before_old = old->elementInformations(), before_both = both->elementInformations(),
				before_parts = parts->elementInformations(), before_emptied = emptied->elementInformations();
		const int steps = project.undoStack()->index();
		QCOMPARE(PanelBuilder::moveSizesToParts(m_folio, list), 2);
		QCOMPARE(project.undoStack()->index(), steps + 1);

		const auto info = [](Element *e, const char *key) {
			return e->elementInformations().value(QLatin1String(key)).toString();
		};
		for (Element *e : {old, both})
			for (const char *key : {"width_mm", "height_mm", "depth_mm", "rail_axis_mm"})
				QVERIFY2(!e->elementInformations().contains(QLatin1String(key)), key);
		QCOMPARE(info(old, "width"), QString("20"));
		QCOMPARE(info(old, "height"), QString("57.5"));
		QCOMPARE(info(old, "rail_axis"), QString("25"));
			// a size the informations do not have stays in the Parts tab
		QCOMPARE(info(old, "depth"), QString("73"));
		QCOMPARE(info(both, "height"), QString("90"));
		QCOMPARE(info(both, "depth"), QString("70"));
		QVERIFY(parts->elementInformations() == before_parts);
		QVERIFY(emptied->elementInformations() == before_emptied);
		QVERIFY(PanelBuilder::candidates(m_folio).at(0).from_parts);

		project.undoStack()->undo();
		QVERIFY(old->elementInformations() == before_old);
		QVERIFY(both->elementInformations() == before_both);
		project.undoStack()->redo();
		QCOMPARE(info(old, "width"), QString("20"));

			// nothing left to move: no undo step
		const int moved = project.undoStack()->index();
		auto rest = PanelBuilder::candidates(m_folio);
		rest.removeLast();
		QCOMPARE(PanelBuilder::moveSizesToParts(m_folio, rest), 0);
		QCOMPARE(project.undoStack()->index(), moved);
	}

	void placeDevicesDialogSaysWhereSizesComeFrom()
	{
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(false);
		QETDiagramEditor *editor = QetAppTest::editor();
		surface();
		auto *schematic = m_folio->project()->addNewDiagram();
		auto *both = symbol(schematic, "ZZ1", {20, 20});
		auto *parts = symbol(schematic, "ZZ2", {80, 20});
		auto *gap = symbol(schematic, "ZZ3", {140, 20});
		auto *chosen = symbol(schematic, "ZZ4", {200, 20});
		QVERIFY(both && parts && gap && chosen);
		const auto set = [](Element *e, const QHash<QString, QString> &values) {
			auto info = e->elementInformations();
			for (auto it = values.cbegin(); it != values.cend(); ++it) info.addValue(it.key(), it.value());
			e->setElementInformations(info);
		};
		set(both, {{"width_mm", "45"}, {"height_mm", "57.5"}, {"depth_mm", "60"},
				   {"width", "45"}, {"height", "90"}});
		set(gap, {{"width_mm", "20"}, {"height_mm", "40"}, {"width", "20"}, {"depth", "70"}});
		set(chosen, {{"width_mm", "20"}, {"height_mm", "40"}, {"width", "22"}, {"height", "44"}});
		const auto before = both->elementInformations();
		bool untouched = false;
		set(parts, {{"width", "18"}, {"height", "80"}});
		editor->currentProjectView()->showDiagram(m_folio);
		auto *menu = editor->findChild<PanelMenu *>(QStringLiteral("cabinet_layout_menu"));
		auto *action = menu ? menu->findChild<QAction *>(QStringLiteral("panel_place_devices")) : nullptr;
		QVERIFY(action);

		QStringList seen;
		QTimer::singleShot(0, menu, [&] {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			if (!dialog) return;
			auto *table = dialog->findChild<QTableWidget *>();
			auto *move = dialog->findChild<QPushButton *>(QStringLiteral("move_sizes_btn"));
			auto *differing = dialog->findChild<QLabel *>(QStringLiteral("differing_sizes_label"));
			const auto row = [table](const QString &label) {
				for (int i = 0; i < table->rowCount(); ++i)
					if (table->item(i, 0)->text() == label) return i;
				return -1;
			};
			const int a = row("ZZ1"), b = row("ZZ2"), c = row("ZZ3"), d = row("ZZ4");
			if (qMin(qMin(a, b), qMin(c, d)) >= 0 && move && differing) {
				const auto choice = [&](int r) {return qobject_cast<QComboBox *>(table->cellWidget(r, 5));};
				const auto say = [&](int r) {
					seen << (choice(r) ? choice(r)->currentText() : table->item(r, 5)->text())
						 << table->item(r, 1)->text() + "x" + table->item(r, 2)->text();
				};
				const auto pick = [&](int r, int index) {
					if (!choice(r)) return;
					choice(r)->setCurrentIndex(index);
					emit choice(r)->activated(index);
				};
				say(a); say(b); say(c); say(d);
				pick(d, 1);
				say(d);
				table->item(b, 1)->setText(QStringLiteral("19"));
				move->click();
					// ZZ1 not picked: left alone, still to move
				say(a); say(b); say(c); say(d);
				seen << (differing->isHidden() ? "none left" : "to pick")
					 << (move->isHidden() ? "hidden" : "shown");
				untouched = both->elementInformations() == before;
				pick(a, 0);
				move->click();
				say(a);
				seen << (differing->isHidden() ? "none left" : "to pick")
					 << (move->isHidden() ? "hidden" : "shown");
			}
			dialog->reject();
		});
		action->trigger();
		QCOMPARE(seen, QStringList({
			"Information (45 x 57.5)", "45x57.5", "Parts tab", "18x80",
			"Information", "20x40", "Information (20 x 40)", "20x40",
			"Parts tab (22 x 44)", "22x44",
			"Information (45 x 57.5)", "45x57.5", "Parts tab", "19x80",
			"Parts tab", "20x40", "Parts tab", "22x44", "to pick", "shown",
			"Parts tab", "45x57.5", "none left", "hidden"}));
		QVERIFY(untouched);
		const auto info = [](Element *e, const char *key) {
			return e->elementInformations().value(QLatin1String(key)).toString();
		};
		for (Element *e : {both, gap, chosen})
			QVERIFY(!e->elementInformations().contains(QStringLiteral("height_mm")));
		QCOMPARE(info(both, "height"), QString("57.5"));
		QCOMPARE(info(both, "depth"), QString("60"));
		QCOMPARE(info(gap, "height"), QString("40"));
		QCOMPARE(info(gap, "depth"), QString("70"));
		QCOMPARE(info(chosen, "height"), QString("44"));
	}

	void movingSizesLosesNone()
	{
		QETProject project;
		auto *schematic = project.addNewDiagram();
		m_folio = project.addNewDiagram();
		surface();
		auto *e = symbol(schematic, "K1", {20, 20});
		auto *axis = symbol(schematic, "K2", {80, 20});
		auto *own_text = symbol(schematic, "K3", {140, 20});
		auto *article_text = symbol(schematic, "K4", {200, 20});
		QVERIFY(e && axis && own_text && article_text);
		const auto edited = [](Element *of, const QHash<QString, QString> &values) {
			auto info = of->elementInformations();
			for (auto it = values.cbegin(); it != values.cend(); ++it) info.addValue(it.key(), it.value());
			return info;
		};
		e->setElementInformations(edited(e, {{"width_mm", "45"}, {"height_mm", "57.5"},
											 {"rail_axis_mm", "25"}, {"height", "90"}}));
		axis->setElementInformations(edited(axis, {{"rail_axis_mm", "25"}, {"width", "45"},
												   {"height", "90"}, {"rail_axis", "30"}}));
			// sizes that are no plain numbers: neither lost nor overwritten
		own_text->setElementInformations(edited(own_text, {{"width_mm", "20"}, {"height_mm", "57,5 mm"}}));
		article_text->setElementInformations(edited(article_text, {{"height_mm", "57.5"}, {"height", "90 mm"}}));
		const auto before_own = own_text->elementInformations(),
				before_article = article_text->elementInformations();
			// an edit of the same device just before: the move is not merged
			// into it
		const auto after_edit = edited(e, {{"comment", "x"}});
		project.undoStack()->push(new ChangeElementInformationCommand(
				e, e->elementInformations(), after_edit));

		auto list = PanelBuilder::candidates(m_folio);
		QCOMPARE(list.size(), 4);
		QVERIFY(!list.at(0).unreadable && list.at(2).unreadable && list.at(3).unreadable);
		QVERIFY(list.at(0).sizesDiffer());
			// a rail axis alone is no place to choose
		QVERIFY(!list.at(1).sizesDiffer());
			// the Parts tab is picked: it has the height alone
		list[0].width_mm = 0;
		list[0].height_mm = 90;
		list[0].rail_axis_mm = 0;
		const int steps = project.undoStack()->index();
		QCOMPARE(PanelBuilder::moveSizesToParts(m_folio, list), 1);
		QCOMPARE(project.undoStack()->index(), steps + 1);
		const auto info = [e](const char *key) {
			return e->elementInformations().value(QLatin1String(key)).toString();
		};
		QCOMPARE(info("width"), QString("45"));
		QCOMPARE(info("height"), QString("90"));
		QCOMPARE(info("rail_axis"), QString("25"));
		QVERIFY(!e->elementInformations().contains(QStringLiteral("width_mm")));
		QVERIFY(own_text->elementInformations() == before_own);
		QVERIFY(article_text->elementInformations() == before_article);
		project.undoStack()->undo();
		QVERIFY(e->elementInformations() == after_edit);
	}

	void onlyWhatWasTypedCountsAsPicked()
	{
		const bool previous = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] { PanelFootprint::setEnabled(previous); });
		PanelFootprint::setEnabled(false);
		QETDiagramEditor *editor = QetAppTest::editor();
		surface();
		auto *schematic = m_folio->project()->addNewDiagram();
		auto *digits = symbol(schematic, "YY1", {20, 20});
		auto *other_cell = symbol(schematic, "YY2", {80, 20});
		auto *deep = symbol(schematic, "YY3", {140, 20});
		auto *typed = symbol(schematic, "YY4", {200, 20});
		auto *emptied = symbol(schematic, "YY5", {260, 20});
		auto *kept = symbol(schematic, "YY6", {320, 20});
		QVERIFY(digits && other_cell && deep && typed && emptied && kept);
		const auto set = [](Element *e, const QHash<QString, QString> &values) {
			auto info = e->elementInformations();
			for (auto it = values.cbegin(); it != values.cend(); ++it) info.addValue(it.key(), it.value());
			e->setElementInformations(info);
		};
		set(digits, {{"width_mm", "45"}, {"height_mm", "177.7999"}, {"width", "45"}, {"height", "200"}});
		set(other_cell, {{"width_mm", "45"}, {"height_mm", "57.5"}, {"width", "45"}, {"height", "90"}});
		set(deep, {{"width_mm", "45"}, {"height_mm", "90"}, {"depth_mm", "60"}, {"rail_axis_mm", "25"},
				   {"width", "45"}, {"height", "90"}, {"depth", "70"}, {"rail_axis", "30"}});
		set(typed, {{"width_mm", "45"}, {"height_mm", "57.5"}, {"width", "45"}, {"height", "90"}});
		for (Element *e : {emptied, kept})
			set(e, {{"width_mm", "45"}, {"height_mm", "57.5"}, {"width", "45"}, {"height", "90"}});
		const auto before_digits = digits->elementInformations(),
				before_other = other_cell->elementInformations(),
				before_emptied = emptied->elementInformations();
		editor->currentProjectView()->showDiagram(m_folio);
		auto *menu = editor->findChild<PanelMenu *>(QStringLiteral("cabinet_layout_menu"));
		auto *action = menu ? menu->findChild<QAction *>(QStringLiteral("panel_place_devices")) : nullptr;
		QVERIFY(action);

		QStringList choices;
		QTimer::singleShot(0, menu, [&] {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			if (!dialog) return;
			auto *table = dialog->findChild<QTableWidget *>();
			auto *move = dialog->findChild<QPushButton *>(QStringLiteral("move_sizes_btn"));
			for (int i = 0; table && move && i < table->rowCount(); ++i) {
				const QString label = table->item(i, 0)->text();
				if (label == QLatin1String("YY2")) table->item(i, 4)->setText(QStringLiteral("30"));
				if (label == QLatin1String("YY4")) table->item(i, 2)->setText(QStringLiteral("80"));
				auto *choice = qobject_cast<QComboBox *>(table->cellWidget(i, 5));
				if (label == QLatin1String("YY5")) table->item(i, 2)->setText(QString());
				if (label == QLatin1String("YY6") && choice) {
					table->item(i, 4)->setText(QStringLiteral("30"));
					choice->setCurrentIndex(1);
					emit choice->activated(1);
				}
				if (label == QLatin1String("YY3") && choice)
					choices << choice->itemText(0) << choice->itemText(1);
			}
			if (move) move->click();
			dialog->reject();
		});
		action->trigger();
		QCOMPARE(choices, QStringList({"Information (45 x 90 x 60, rail axis 25)",
									   "Parts tab (45 x 90 x 70, rail axis 30)"}));
			// a height with more digits than its cell shows was not typed
		QVERIFY(digits->elementInformations() == before_digits);
			// a rail axis typed says nothing about the two heights
		QVERIFY(other_cell->elementInformations() == before_other);
			// an emptied cell is no choice between the two heights
		QVERIFY(emptied->elementInformations() == before_emptied);
			// picking a place keeps the rail axis typed before
		QCOMPARE(kept->elementInformations().value(QStringLiteral("height")).toString(), QString("90"));
		QCOMPARE(kept->elementInformations().value(QStringLiteral("rail_axis")).toString(), QString("30"));
			// the height that differed was typed
		QCOMPARE(typed->elementInformations().value(QStringLiteral("height")).toString(), QString("80"));
		QVERIFY(!typed->elementInformations().contains(QStringLiteral("height_mm")));
	}

	void dragSnapsToNeighboursAndRail()
	{
		const bool previous = PanelSnap::enabled(), previous_sync = PanelFootprint::enabled();
		const auto restore = qScopeGuard([&] {
			PanelSnap::setEnabled(previous);
			PanelFootprint::setEnabled(previous_sync);
		});
		QVERIFY(!previous);    // off by default
		PanelFootprint::setEnabled(false);
		auto *plate = surface();
		const QRectF p = plate->mapToScene(plate->rect()).boundingRect();
		auto *rail = PanelBuilder::addProfile(plate, PanelData::defaults(PanelData::DinRail), true, 500, 35, 403);
		QVERIFY(rail);
		const double middle = rail->mapToScene(rail->rect()).boundingRect().center().y();
		auto *schematic = m_folio->project()->addNewDiagram();
		auto *source = symbol(schematic, "SN2", {20, 20});
		auto info = source->elementInformations();
		info.addValue(QETInformation::ELMT_WIDTH, "45");
		info.addValue(QETInformation::ELMT_HEIGHT, "90");
		info.addValue(QETInformation::ELMT_RAIL_AXIS, "30");
		source->setElementInformations(info);

		const auto put = [&](const QString &label, double w, double h, const QPointF &pos) {
			QDomDocument doc;
			return PanelBuilder::addDevice(m_folio, PanelBuilder::deviceDefinition(
				doc, label, label, w, h, 0, 1, label), label, pos);
		};
			// 17.6 mm wide, centred on the rail: its right edge off the grid
		auto *fixed = put("SN1", 17.6, 80, QPointF(p.left() + 100, middle - 40));
		auto *moved = put("SN2", 45, 90, QPointF(p.left() + 300, p.top() + 100));
		QVERIFY(fixed && moved);
		const QPointF start = moved->pos();
		const double edge = fixed->pos().x() + 17.6;

			// dragged with the mouse until its corner should be at @p to;
			// the lines shown just before the release, and gone after it
		QList<QLineF> guides;
		bool gone = false;
		const auto drag = [&](const QPointF &to) {
			m_folio->clearSelection();
			moved->setSelected(true);
			const QPointF grip = moved->pos() + QPointF(5, 5);
			const auto send = [&](QEvent::Type type, const QPointF &at, Qt::MouseButton button, Qt::MouseButtons held) {
				QGraphicsSceneMouseEvent event(type);
				event.setScenePos(at);
				event.setPos(moved->mapFromScene(at));
				event.setButtonDownScenePos(Qt::LeftButton, grip);
				event.setButton(button);
				event.setButtons(held);
				m_folio->sendEvent(moved, &event);
			};
			send(QEvent::GraphicsSceneMousePress, grip, Qt::LeftButton, Qt::LeftButton);
			send(QEvent::GraphicsSceneMouseMove, grip + (to - moved->pos()) / 2, Qt::NoButton, Qt::LeftButton);
			send(QEvent::GraphicsSceneMouseMove, to + QPointF(5, 5), Qt::NoButton, Qt::LeftButton);
			guides = PanelSnap::guides();
			send(QEvent::GraphicsSceneMouseRelease, to + QPointF(5, 5), Qt::LeftButton, Qt::NoButton);
			gone = PanelSnap::guides().isEmpty();
		};
		const auto undo = [&] {
			m_folio->undoStack().undo();
			QTRY_VERIFY(near(moved->pos().x(), start.x()) && near(moved->pos().y(), start.y()));
		};

			// setting off: the grid, as before
		const QPointF aim(edge + 3, middle - 30 + 4);
		drag(aim);
		QCOMPARE(moved->pos(), Diagram::snapToGrid(aim));
		QVERIFY(guides.isEmpty());
		undo();

			// edge to edge, 30 mm below its top on the middle of the rail
		PanelSnap::setEnabled(true);
		drag(aim);
		QVERIFY(near(moved->pos().x(), edge));
		QVERIFY(near(moved->pos().y(), middle - 30));
			// one line on the rail, one between the two devices
		QCOMPARE(guides.size(), 2);
		QVERIFY(near(guides.at(0).y1(), middle) && near(guides.at(0).y2(), middle));
		QVERIFY(near(guides.at(1).x1(), edge) && near(guides.at(1).x2(), edge));
		QVERIFY(gone);
		undo();
		m_folio->undoStack().redo();
		QTRY_VERIFY(near(moved->pos().x(), edge) && near(moved->pos().y(), middle - 30));
		undo();

			// the same with the sizes in its informations
		info.addValue("width_mm", "45");
		info.addValue("height_mm", "90");
		source->setElementInformations(info);
		drag(aim);
		QVERIFY(near(moved->pos().y(), middle - 30));
		undo();

			// its right edge at the left one of the neighbour
		drag(QPointF(fixed->pos().x() - 45 - 9, middle - 30));
		QVERIFY(near(moved->pos().x(), fixed->pos().x() - 45));
		undo();

			// out of reach of the neighbour: still on the rail, else the grid
		drag(QPointF(edge + 42, middle - 28));
		QVERIFY(near(moved->pos().x(), Diagram::snapToGrid(QPointF(edge + 42, 0)).x()));
		QVERIFY(near(moved->pos().y(), middle - 30));
		undo();
		const QPointF far(edge + 142, p.top() + 151);
		drag(far);
		QCOMPARE(moved->pos(), Diagram::snapToGrid(far));
		undo();

			// anywhere on the rail holds it, beside it no longer does
		drag(QPointF(edge + 3, middle - 30 + 25));
		QVERIFY(near(moved->pos().y(), middle - 30));
		undo();
		drag(QPointF(edge + 3, middle - 30 - 25));
		QVERIFY(near(moved->pos().y(), middle - 30));
		undo();
		const QPointF beside(edge + 42, middle - 30 + 33);
		drag(beside);
		QCOMPARE(moved->pos(), Diagram::snapToGrid(beside));
		QVERIFY(guides.isEmpty());
		undo();

			// no rail axis: its middle on the rail
		info.remove(QETInformation::ELMT_RAIL_AXIS);
		source->setElementInformations(info);
		drag(QPointF(edge + 3, middle - 45 + 4));
		QVERIFY(near(moved->pos().y(), middle - 45));
		undo();

			// deleted with the button still down: no release comes, the
			// lines go with the device
		PanelSnap::begin(moved);
		QPointF at;
		QVERIFY(PanelSnap::snap(QPointF(edge + 3, middle - 45 + 4), &at));
		QVERIFY(!PanelSnap::guides().isEmpty());
		m_folio->removeItem(moved);
		QVERIFY(PanelSnap::guides().isEmpty());
		QVERIFY(!PanelSnap::snap(QPointF(edge + 3, middle - 45 + 4), &at));
		m_folio->addItem(moved);
	}

		/// The first drag builds the folio of the device dragged, if it is
		/// not built yet, and no other: with its uuid and with its label
	void dragBuildsOneFolio()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("lazy.qet"));
		QUuid by_uuid, by_label;
		{
			QETProject project;
			m_folio = project.addNewDiagram();
			auto *plate = surface();
			QVERIFY(plate);
			const auto put = [&](const QString &label, const QUuid &source, double x) {
				QDomDocument doc;
				auto *e = PanelBuilder::addDevice(m_folio, PanelBuilder::deviceDefinition(
					doc, label, label, 45, 90, 0, 1, label), label, QPointF(x, 100));
				if (!e) return QUuid();
				auto info = e->elementInformations();
				if (!source.isNull()) info.addValue("panel_source_uuid", source.toString());
				e->setElementInformations(info);
				return e->uuid();
			};
			for (int i = 0; i < 4; ++i) {
				auto *device = symbol(project.addNewDiagram(), QStringLiteral("LZ%1").arg(i), {20, 20});
				QVERIFY(device);
				auto info = device->elementInformations();
				info.addValue(QETInformation::ELMT_WIDTH, "45");
				info.addValue(QETInformation::ELMT_HEIGHT, "90");
				info.addValue(QETInformation::ELMT_RAIL_AXIS, QString::number(20 + i));
				device->setElementInformations(info);
				if (i == 1) by_uuid = put(QStringLiteral("LZ1"), device->uuid(), 100);
				if (i == 2) by_label = put(QStringLiteral("LZ2"), QUuid(), 200);
			}
			QVERIFY(!by_uuid.isNull() && !by_label.isNull());
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		m_folio = nullptr;
		const QByteArray eager = qgetenv("QET_EAGER_FOLIOS");
		const auto restore = qScopeGuard([&] { if (!eager.isNull()) qputenv("QET_EAGER_FOLIOS", eager); });
		qunsetenv("QET_EAGER_FOLIOS");
		QETProject project(path);
		Element *first = project.buildSymbol(by_uuid), *second = project.buildSymbol(by_label);
		QVERIFY(first && second);
		const int unbuilt = project.unloadedFolioCount();
		QVERIFY(unbuilt >= 3);
		const auto axis = [](Element *e) {
			const auto surfaces = PanelSnap::surfacesFor(e);
			return surfaces.isEmpty() ? 0. : surfaces.first().axis - surfaces.first().device.top();
		};
		QCOMPARE(axis(first), 21.);
		QCOMPARE(project.unloadedFolioCount(), unbuilt - 1);
		QCOMPARE(axis(second), 22.);
		QCOMPARE(project.unloadedFolioCount(), unbuilt - 2);
	}

	void menu()
	{
		auto *menu = QetAppTest::editor()->findChild<PanelMenu *>(QStringLiteral("cabinet_layout_menu"));
		QVERIFY(menu);
		for (const char *name : {"panel_insert_surface", "panel_insert_din_rail", "panel_insert_duct",
								 "panel_insert_grid", "panel_place_devices", "panel_place_terminal_strips",
								 "panel_insert_cutout", "panel_insert_keepout", "panel_drilling_view",
								 "panel_export_dxf", "panel_build_assistant", "panel_export_wire_list",
								 "panel_layout_check", "panel_heat_balance"})
			QVERIFY2(menu->findChild<QAction *>(QLatin1String(name)), name);
	}
};

QET_APP_TEST_MAIN(tst_panellayout)
#include "tst_panellayout.moc"
