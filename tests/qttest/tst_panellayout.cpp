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
#include "panel/panelcheck.h"
#include "panel/panelcommands.h"
#include "panel/paneldxf.h"
#include "panel/panellayout.h"
#include "panel/panelmenu.h"
#include "panel/panelshapewidget.h"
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
#include "qetresult.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "scripting/qetscriptapi.h"
#include "TerminalStrip/terminalstrip.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QTemporaryDir>
#include <QUndoStack>

/**
	The 2D cabinet layout: shapes of a folio standing for a mounting
	surface, DIN rails, ducts, cut-outs and keep-out areas, devices and
	terminal strips as rectangles of their size, the holes they leave and
	the DXF of the drilling pattern. Every value is made up by the test.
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

	void menu()
	{
		auto *menu = QetAppTest::editor()->findChild<PanelMenu *>(QStringLiteral("cabinet_layout_menu"));
		QVERIFY(menu);
		for (const char *name : {"panel_insert_surface", "panel_insert_din_rail", "panel_insert_duct",
								 "panel_insert_grid", "panel_place_devices", "panel_place_terminal_strips",
								 "panel_insert_cutout", "panel_insert_keepout", "panel_drilling_view",
								 "panel_export_dxf", "panel_build_assistant", "panel_export_wire_list",
								 "panel_layout_check"})
			QVERIFY2(menu->findChild<QAction *>(QLatin1String(name)), name);
	}
};

QET_APP_TEST_MAIN(tst_panellayout)
#include "tst_panellayout.moc"
