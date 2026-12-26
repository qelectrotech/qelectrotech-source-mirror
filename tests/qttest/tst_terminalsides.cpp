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
/*
	The internal and the external side of a terminal: a project option, off
	by default, makes the terminal list and the plans follow the side each
	connection point of a terminal is on. With it off, the sides are kept
	and nothing reads them.

	The fixture is a strip X1 of four terminals between a relay K1 and a
	motor M1, with the option on:
	X1:1  internal: wire to K1:1            external: core of W1 to M1:1
	X1:2  internal: core of W2 to K1:2      external: wire to M1:2
	X1:3  internal: wire to K1:3            jumper: wire to X1:4
	X1:4  no side: core of W2 to K1:4       jumper: wire to X1:3
*/
#include "qetapptest.h"

#include "TerminalStrip/GraphicsItem/properties/terminalstriplayoutpattern.h"
#include "TerminalStrip/GraphicsItem/terminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/terminalstripdrawerhelpers.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "diagram.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagramcontext.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetapp.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetresult.h"
#include "replacesymbols.h"
#include "terminallist/terminallistmodel.h"
#include "terminallist/terminallistrows.h"
#include "ui/configpage/projectconfigpages.h"
#include "ui/elementpropertieswidget.h"
#include "ui/elementterminalswidget.h"
#include "utils/qetsettings.h"

#include <QElapsedTimer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDomDocument>
#include <QFile>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPaintEngine>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QtTest>

using Side = RealTerminal::Side;
using DrawStyle = TerminalStripLayoutPattern::DrawStyle;

/// A paint device which only notes where every text is written
class TextRecorder : public QPaintDevice
{
	class Engine : public QPaintEngine
	{
	public:
		Engine() : QPaintEngine(QPaintEngine::AllFeatures) {}
		bool begin(QPaintDevice *) override { return true; }
		bool end() override { return true; }
		void updateState(const QPaintEngineState &) override {}
		void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override {}
		void drawPolygon(const QPointF *, int, PolygonDrawMode) override {}
		Type type() const override { return User; }
		void drawTextItem(const QPointF &at, const QTextItem &item) override
		{
			const QRectF rect{at.x(), at.y() - item.ascent(), item.width(),
							  item.ascent() + item.descent()};
			texts.append({item.text(),
						  painter()->combinedTransform().mapRect(rect)});
		}
		QList<QPair<QString, QRectF>> texts;
	};
	mutable Engine m_engine;

public:
	QPaintEngine *paintEngine() const override { return &m_engine; }
	QList<QPair<QString, QRectF>> texts() const { return m_engine.texts; }

protected:
	int metric(PaintDeviceMetric metric) const override
	{
		switch (metric) {
			case PdmWidth: case PdmHeight: return 4000;
			case PdmWidthMM: case PdmHeightMM: return 1000;
			case PdmDevicePixelRatio: return 1;
			case PdmDevicePixelRatioScaled:
				return int(devicePixelRatioFScale());
			case PdmDepth: return 32;
			default: return 96;
		}
	}
};

class tst_terminalsides : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	QTemporaryDir m_dir;

	QSharedPointer<RealTerminal> terminal(int number) const
	{
		return m_project->terminalStrip().first()->realTerminals().value(number - 1);
	}

	void setSides(int number, const QString &sides) const
	{
		Element *element = terminal(number)->element();
		DiagramContext infos = element->elementInformations();
		infos.remove(RealTerminal::sidesInfoKey());
		if (!sides.isEmpty()) {
			infos.addValue(RealTerminal::sidesInfoKey(), sides);
		}
		element->setElementInformations(infos);
	}

	QString sides(int number) const
	{
		return sides(terminal(number)->element());
	}

		///The side given to each point, from the first one on
	static QString sides(const Element *element)
	{
		QStringList words;
		for (const Terminal *pin : element->terminals()) {
			switch (RealTerminal::givenSide(pin)) {
				case Side::Internal: words << QStringLiteral("internal"); break;
				case Side::External: words << QStringLiteral("external"); break;
				case Side::Jumper:   words << QStringLiteral("jumper"); break;
				default:             words << QString();
			}
		}
		return words.join(QLatin1Char(','));
	}

		///A new symbol @p name on the first folio, its points as given:
		///"n:-20:<uuid>" for one looking up at y = -20
	Element *symbol(const QString &name, const QString &link_type,
					const QStringList &points, const QPointF &at,
					const QString &kinds = QString())
	{
		QString pins;
		for (const QString &point : points) {
			pins += QStringLiteral("<terminal x=\"0\" y=\"%1\" orientation=\"%2\" uuid=\"%3\"/>")
					.arg(point.section(QLatin1Char(':'), 1, 1),
						 point.section(QLatin1Char(':'), 0, 0),
						 point.section(QLatin1Char(':'), 2, 2));
		}
		QDomDocument definition;
		definition.setContent(QStringLiteral(
			"<definition type=\"element\" link_type=\"%1\" uuid=\"%2\" width=\"20\" "
			"height=\"80\" hotspot_x=\"10\" hotspot_y=\"40\"><names><name lang=\"en\">%3"
			"</name></names><kindInformations><kindInformation name=\"type\">generic"
			"</kindInformation>%5</kindInformations><description><circle x=\"-4\" y=\"-4\" "
			"diameter=\"8\"/>%4</description></definition>")
				.arg(link_type, QUuid::createUuid().toString(), name, pins, kinds));
		auto *collection = m_project->embeddedElementCollection();
		const QString file = QStringLiteral("import/%1.elmt").arg(name);
		if (!collection->exist(file)
			&& !collection->addElementDefinition(QStringLiteral("import"), name,
												 definition.documentElement()))
			return nullptr;
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://") + file, m_project), nullptr, &state);
		if (state || !element) return nullptr;
		m_project->diagrams().first()->addItem(element);
		element->setPos(at);
		return element;
	}

	Element *labelled(const QString &label) const
	{
		for (Element *element : m_project->diagrams().first()->elements())
			if (element->actualLabel() == label) return element;
		return nullptr;
	}

	Conductor *wire(Terminal *from, Terminal *to) const
	{
		auto *conductor = new Conductor(from, to);
		m_project->diagrams().first()->addItem(conductor);
		return conductor;
	}

		///A wire which is the core @p slot of the cable W@p number
	Conductor *core(Terminal *from, Terminal *to, int number, int slot) const
	{
		Conductor *conductor = wire(from, to);
		ConductorProperties properties = conductor->properties();
		properties.m_cable = QStringLiteral("W%1").arg(number);
		properties.m_cable_uuid = cable(number);
		properties.m_cable_slot = slot;
		conductor->setProperties(properties);
		return conductor;
	}

	static QUuid cable(int number)
	{
		return QUuid(QStringLiteral("{b8d1c0de-0200-4c1e-9e57-0000000000c%1}").arg(number));
	}

		///Make the terminal the one the shield of W@p number lands on
	void setShield(int terminal_number, int number) const
	{
		Element *element = terminal(terminal_number)->element();
		ElementData data = element->elementData();
		data.m_informations.addValue(RealTerminal::shieldInfoKey(), QStringLiteral("true"));
		data.m_informations.addValue(RealTerminal::shieldCableInfoKey(),
									 cable(number).toString());
		element->setElementData(data);
	}

	static void unwire(Terminal *pin)
	{
		for (Conductor *conductor : pin->conductors()) {
			conductor->diagram()->removeItem(conductor);
			delete conductor;
		}
	}

		///One column of the terminal list, by terminal
	QStringList column(const QString &key) const
	{
		QStringList values;
		for (const auto &row : TerminalList::rows(m_project)) {
			values << row.value(key);
		}
		return values;
	}

		///The plan of the strip in @p style, drawn on @p room when given
	QImage plan(DrawStyle style, QRectF *room = nullptr) const
	{
		QSharedPointer<TerminalStripLayoutPattern> layout(new TerminalStripLayoutPattern);
		QSharedPointer<TerminalStripDrawer::AbstractTerminalStripInterface> strip(
				new TerminalStripDrawer::TrueTerminalStrip(m_project->terminalStrip().first()));
		TerminalStripDrawer::TerminalStripDrawer drawer(strip, layout);
		drawer.setDrawStyle(style);
		const QRectF rect = drawer.boundingRect();
		if (room) {
			*room = rect;
		}
		QImage image((rect.size() + QSizeF(20, 20)).toSize(), QImage::Format_ARGB32);
		image.fill(Qt::white);
		QPainter painter(&image);
		painter.translate(QPointF(10, 10) - rect.topLeft());
		drawer.paint(&painter);
		return image;
	}

		///Whether nothing is drawn outside the room the plan asks for
	static bool staysInside(const QImage &image)
	{
		for (int y = 0 ; y < image.height() ; ++y) {
			for (int x = 0 ; x < image.width() ; ++x) {
				if ((x < 8 || y < 8 || x >= image.width() - 8 || y >= image.height() - 8)
					&& image.pixelColor(x, y) != QColor(Qt::white)) {
					return false;
				}
			}
		}
		return true;
	}

	static QComboBox *sideBox(const QWidget &widget, int row)
	{
		auto *table = widget.findChild<QTableWidget *>();
		return table ? qobject_cast<QComboBox *>(table->cellWidget(row, 4)) : nullptr;
	}

  private slots:
	void init()
	{
		QVERIFY(m_dir.isValid());
		const QString fixture = QFINDTESTDATA("fixtures/terminal_sides.qet");
		QVERIFY(!fixture.isEmpty());
		m_project = new QETProject(fixture);
		QCOMPARE(m_project->state(), QETProject::Ok);
		m_project->loadFolios();
		QCOMPARE(m_project->terminalStrip().size(), 1);
		QCOMPARE(m_project->terminalStrip().first()->realTerminals().size(), 4);
		QVERIFY(m_project->terminalSides());
		QetSettings::setStripWiresShown(true);
	}

	void cleanup()
	{
		QetSettings::setStripWiresShown(false);
		QetSettings::setStripWireClampingPointsShown(false);
		delete m_project;
		m_project = nullptr;
	}

	void theTextIsReadAndWritten()
	{
		using Sides = QHash<QUuid, Side>;
		const Element *element = terminal(1)->element();
		const QUuid a = element->terminals().at(0)->stableUuid();
		const QUuid b = element->terminals().at(1)->stableUuid();
		QCOMPARE(RealTerminal::parseSides(QString(), element), Sides());
		QCOMPARE(RealTerminal::parseSides(QStringLiteral(" internal ,external"), element),
				 (Sides{{a, Side::Internal}, {b, Side::External}}));
			//A word a later version may write is no side here
		QCOMPARE(RealTerminal::parseSides(QStringLiteral(",jumper,other"), element),
				 (Sides{{b, Side::Jumper}}));
		QCOMPARE(RealTerminal::sidesText({}), QString());
		QCOMPARE(RealTerminal::sidesText({{a, Side::Automatic}}), QString());
		const Sides both{{b, Side::External}, {a, Side::Jumper}};
		const QString text = RealTerminal::sidesText(both);
		QVERIFY(text.contains(b.toString(QUuid::WithoutBraces)
							  + QStringLiteral("=external")));
		QCOMPARE(RealTerminal::parseSides(text, element), both);
			//It has a column of its own: no custom property
		QVERIFY(QETInformation::elementCustomInfoKeys({RealTerminal::sidesInfoKey()}).isEmpty());
	}

	void aPinHasTheSideItWasGiven()
	{
		const auto pins = terminal(1)->element()->terminals();
		QCOMPARE(pins.size(), 2);
		QCOMPARE(RealTerminal::sideOf(pins.at(0)), Side::Internal);
		QCOMPARE(RealTerminal::sideOf(pins.at(1)), Side::External);
		setSides(1, QString());
		QCOMPARE(RealTerminal::sideOf(pins.at(0)), Side::Automatic);
		QCOMPARE(RealTerminal::sideOf(nullptr), Side::Automatic);
	}

		//Wires and cable cores alike go by the side of their point
	void theListGoesBySide()
	{
		QCOMPARE(column(QStringLiteral("wire_target")),
				 QStringList({"K1:1", "K1:2", "K1:3", ""}));
			//X1:4 has no side on its first point: a core is external
		QCOMPARE(column(QStringLiteral("external_target")),
				 QStringList({"M1:1", "M1:2", "", "K1:4"}));
		QCOMPARE(column(QStringLiteral("jumper_target")),
				 QStringList({"", "", "X1:4", "X1:3"}));
	}

		//Picked by hand: a list made before them keeps its columns
	void theNewColumnsArePickedByHand()
	{
		for (const QString &key : {QStringLiteral("external_target"),
								   QStringLiteral("jumper_target")}) {
			QVERIFY(!TerminalList::labelOf(key).isEmpty());
			QVERIFY(!TerminalList::defaultKeys().contains(key));
		}
	}

		//Off, the list says what it always did: the plain wires
	void offTheListIsWhatItWas()
	{
		m_project->setTerminalSides(false);
		QCOMPARE(column(QStringLiteral("wire_target")),
				 QStringList({"K1:1", "M1:2", "K1:3, X1:4", "X1:3"}));
		QCOMPARE(column(QStringLiteral("external_target")), QStringList({"", "", "", ""}));
		QCOMPARE(column(QStringLiteral("jumper_target")), QStringList({"", "", "", ""}));
	}

		//A jumper goes from terminal to terminal: a jumper point wired to
		//a device is internal
	void aJumperPointToADeviceIsInternal()
	{
		setSides(1, QStringLiteral("jumper,external"));
		QCOMPARE(terminal(1)->ownSideTargets().internal, QStringList({"K1:1"}));
		QVERIFY(terminal(1)->ownSideTargets().jumper.isEmpty());
	}

		//A side belongs to its point: one more above it moves nothing
	void aPointMoreMovesNoSide()
	{
		{
			ElementTerminalsWidget tab(terminal(1)->element());
			tab.setLiveEdit(true);
			sideBox(tab, 0)->setCurrentText(QStringLiteral("Jumper"));
		}
		const QString key = RealTerminal::sidesInfoKey();
		const QString text = terminal(1)->element()->elementInformations().value(key).toString();
		Element *edited = symbol(QStringLiteral("edited"), QStringLiteral("terminal"), {
				QStringLiteral("n:-30:{b8d1c0de-0200-4c1e-9e57-0000000000aa}"),
				QStringLiteral("n:-20:{b8d1c0de-0200-4c1e-9e57-000000000001}"),
				QStringLiteral("s:20:{b8d1c0de-0200-4c1e-9e57-000000000002}")}, {900, 300});
		QVERIFY(edited);
		DiagramContext infos = edited->elementInformations();
		infos.addValue(key, text);
		edited->setElementInformations(infos);
		QCOMPARE(sides(edited), QStringLiteral(",jumper,external"));
	}

		//Replaced by another symbol, each point has the side it had
	void replacingTheSymbolKeepsTheSides()
	{
		QVERIFY(symbol(QStringLiteral("other"), QStringLiteral("terminal"), {
				QStringLiteral("n:-30:{b8d1c0de-0200-4c1e-9e57-0000000000ba}"),
				QStringLiteral("n:-20:{b8d1c0de-0200-4c1e-9e57-0000000000bb}"),
				QStringLiteral("s:20:{b8d1c0de-0200-4c1e-9e57-0000000000bc}")}, {900, 300}));
		Element *old = terminal(1)->element();
			//The project is found by its name when a symbol is imported
		QVERIFY(QETApp::registerProject(m_project));
		const auto gone = qScopeGuard([this]() {QETApp::unregisterProject(m_project);});
			//One point has no wire
		unwire(old->terminals().at(0));
		const auto result = ReplaceSymbols::build(
				old->diagram(), {old},
				ElementsLocation(QStringLiteral("embed://import/other.elmt"), m_project));
		QVERIFY2(result.command, qPrintable(result.problem));
		old->diagram()->undoStack().push(result.command);
		Element *replaced = labelled(QStringLiteral("X1:1"));
		QVERIFY(replaced && replaced != old);
		QCOMPARE(sides(replaced), QStringLiteral(",internal,external"));
	}

		//A jumper through a junction, or to a report leading nowhere
	void aJumperThroughAConnectionIsAJumper()
	{
		Terminal *from = terminal(3)->element()->terminals().at(1);
		Terminal *to = terminal(4)->element()->terminals().at(1);
		unwire(from);
		Element *junction = symbol(QStringLiteral("dot"), QStringLiteral("junction"), {
				QStringLiteral("n:-1:{b8d1c0de-0200-4c1e-9e57-0000000000ca}"),
				QStringLiteral("s:1:{b8d1c0de-0200-4c1e-9e57-0000000000cb}"),
				QStringLiteral("e:0:{b8d1c0de-0200-4c1e-9e57-0000000000cc}")}, {900, 300});
		QVERIFY(junction && (junction->linkType() & Element::Junction));
		{
			DiagramContext named = junction->elementInformations();
			named.addValue(QStringLiteral("label"), QStringLiteral("DOT"));
			junction->setElementInformations(named);
		}
		const auto ways = junction->terminals();
		wire(from, ways.at(0));
		wire(to, ways.at(1));
		wire(terminal(2)->element()->terminals().at(1), ways.at(2));
		QCOMPARE(terminal(3)->ownSideTargets().internal, QStringList({"K1:3"}));
			//the core of a cable too
		unwire(from);
		core(from, ways.at(0), 1, 1);
		QCOMPARE(terminal(3)->ownSideTargets().internal, QStringList({"K1:3"}));
		QCOMPARE(terminal(3)->ownSideTargets().jumper.size(), 1);

		unwire(from);
		Element *report = symbol(QStringLiteral("away"), QStringLiteral("next_report"),
			{QStringLiteral("n:-10:{b8d1c0de-0200-4c1e-9e57-0000000000cd}")}, {960, 300});
		QVERIFY(report);
		DiagramContext infos = report->elementInformations();
		infos.addValue(QStringLiteral("label"), QStringLiteral("AWAY"));
		report->setElementInformations(infos);
		wire(from, report->terminals().first());
		QCOMPARE(terminal(3)->ownSideTargets().internal, QStringList({"K1:3"}));
		QCOMPARE(terminal(3)->ownSideTargets().jumper, QStringList({"AWAY"}));
	}

		//Through a corner a jumper point goes to what is behind it
	void aCornerIsWalkedPast()
	{
		Element *corner = symbol(QStringLiteral("bend"), QStringLiteral("terminal"), {
				QStringLiteral("n:-1:{b8d1c0de-0200-4c1e-9e57-0000000000fa}"),
				QStringLiteral("e:0:{b8d1c0de-0200-4c1e-9e57-0000000000fb}")}, {900, 300},
			QStringLiteral("<kindInformation name=\"corner\">true</kindInformation>"));
		QVERIFY(corner && corner->isCorner());
		Terminal *from = terminal(3)->element()->terminals().at(1);
		unwire(from);
		core(from, corner->terminals().at(0), 1, 1);
		Conductor *on = core(corner->terminals().at(1),
							 labelled(QStringLiteral("M1"))->terminals().at(2), 1, 1);
		QCOMPARE(terminal(3)->ownSideTargets().internal, QStringList({"K1:3", "M1:3"}));
		QVERIFY(terminal(3)->ownSideTargets().jumper.isEmpty());
			//and to a terminal it is a jumper
		on->diagram()->removeItem(on);
		delete on;
		core(corner->terminals().at(1), terminal(4)->element()->terminals().at(1), 1, 1);
		QCOMPARE(terminal(3)->ownSideTargets().internal, QStringList({"K1:3"}));
		QCOMPARE(terminal(3)->ownSideTargets().jumper, QStringList({"X1:4"}));
	}

		//Each way past a junction has the side of what is there
	void eachWayPastAJunctionHasItsSide()
	{
		const QString pin = QStringLiteral("{b8d1c0de-0200-4c1e-9e57-0000000000f%1}");
		Element *junction = symbol(QStringLiteral("chain"), QStringLiteral("junction"), {
				QStringLiteral("n:-1:") + pin.arg(1), QStringLiteral("s:1:") + pin.arg(2),
				QStringLiteral("e:2:") + pin.arg(3)}, {900, 300},
			QStringLiteral("<kindInformation name=\"junction_source\">%1</kindInformation>"
						   "<kindInformation name=\"junction_target_1\">%2</kindInformation>"
						   "<kindInformation name=\"junction_target_2\">%3</kindInformation>")
				.arg(pin.arg(1), pin.arg(2), pin.arg(3)));
		QVERIFY(junction);
		Terminal *from = terminal(3)->element()->terminals().at(1);
		unwire(from);
		const auto ways = junction->terminals();
		Terminal *ends[] = {terminal(4)->element()->terminals().at(1),
							labelled(QStringLiteral("M1"))->terminals().at(3)};
		for (int first = 0 ; first < 2 ; ++first) {
			wire(from, ways.at(1));
			wire(ends[first], ways.at(0));
			wire(ends[1 - first], ways.at(2));
			QCOMPARE(terminal(3)->ownSideTargets().internal, QStringList({"K1:3", "M1:4"}));
			QCOMPARE(terminal(3)->ownSideTargets().jumper, QStringList({"X1:4"}));
			for (Terminal *way : ways) unwire(way);
		}
	}

		//Two cores through one report, each to its own device pin
	void aCoreKeepsItsWayThroughASharedReport()
	{
		Element *out = symbol(QStringLiteral("out"), QStringLiteral("next_report"),
			{QStringLiteral("n:-10:{b8d1c0de-0200-4c1e-9e57-0000000000da}")}, {900, 300});
		Element *in = symbol(QStringLiteral("in"), QStringLiteral("previous_report"),
			{QStringLiteral("s:10:{b8d1c0de-0200-4c1e-9e57-0000000000db}")}, {900, 500});
		QVERIFY(out && in);
		out->linkToElement(in);
		QCOMPARE(out->linkedElements().size(), 1);
		const auto motor = labelled(QStringLiteral("M1"))->terminals();
		const auto core = [this](Terminal *a, Terminal *b, int slot) {
			Conductor *conductor = wire(a, b);
			ConductorProperties properties = conductor->properties();
			properties.m_cable = QStringLiteral("W2");
			properties.m_cable_uuid = QUuid(QStringLiteral("{b8d1c0de-0200-4c1e-9e57-0000000000c2}"));
			properties.m_cable_slot = slot;
			conductor->setProperties(properties);
		};
		for (int slot = 0 ; slot < 2 ; ++slot) {
			setSides(slot + 1, QStringLiteral("internal,external"));
			Terminal *pin = terminal(slot + 1)->element()->terminals().at(1);
			unwire(pin);
			core(pin, out->terminals().first(), slot);
			core(in->terminals().first(), motor.at(slot + 2), slot);
		}
		QCOMPARE(terminal(1)->ownSideTargets().external, QStringList({"M1:3"}));
		QCOMPARE(terminal(2)->ownSideTargets().external, QStringList({"M1:4"}));
	}

		//A list placed on a folio follows the option
	void aCoreHasItsOwnSideThroughASharedReport()
	{
		Element *out = symbol(QStringLiteral("out"), QStringLiteral("next_report"),
			{QStringLiteral("n:-10:{b8d1c0de-0200-4c1e-9e57-0000000000da}")}, {900, 300});
		Element *in = symbol(QStringLiteral("in"), QStringLiteral("previous_report"),
			{QStringLiteral("s:10:{b8d1c0de-0200-4c1e-9e57-0000000000db}")}, {900, 500});
			//Higher on the folio than the motor
		Element *other = symbol(QStringLiteral("other"), QStringLiteral("terminal"),
			{QStringLiteral("n:-10:{b8d1c0de-0200-4c1e-9e57-0000000000dd}")}, {900, -900});
		QVERIFY(out && in && other && (other->linkType() & Element::Terminale));
		DiagramContext info = other->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("X9"));
		other->setElementInformations(info);
		out->linkToElement(in);
		const QList<Terminal *> ends{labelled(QStringLiteral("M1"))->terminals().at(2),
									 other->terminals().first()};
		for (int slot = 0 ; slot < 2 ; ++slot) {
			setSides(slot + 1, QStringLiteral("internal,jumper"));
			Terminal *pin = terminal(slot + 1)->element()->terminals().at(1);
			unwire(pin);
			core(pin, out->terminals().first(), 2, slot);
			core(in->terminals().first(), ends.at(slot), 2, slot);
		}
		QVERIFY(terminal(1)->ownSideTargets().internal.contains(QStringLiteral("M1:3")));
		QVERIFY(terminal(1)->ownSideTargets().jumper.isEmpty());
		const QStringList jumper = terminal(2)->ownSideTargets().jumper;
		QVERIFY2(jumper.size() == 1 && jumper.first().startsWith(QStringLiteral("X9")),
				 qPrintable(jumper.join(QLatin1Char(' '))));
	}

	void aPlacedListFollowsTheOption()
	{
		TerminalListModel model(m_project);
		QTest::qWait(50);
		QSignalSpy refreshed(&model, &QAbstractItemModel::dataChanged);
		m_project->setTerminalSides(false);
		QTRY_VERIFY(!refreshed.isEmpty());
	}

		//The levels of a terminal end at different heights: the wires
		//under the highest one leave room for what is written on them
	void wiresUnderLevelsAreNotWrittenOver()
	{
		TerminalStrip *strip = m_project->terminalStrip().first();
		QVERIFY(strip->groupTerminals(terminal(1)->physicalTerminal(),
									  {terminal(2), terminal(3), terminal(4)}));
			//and a terminal of one level beside them
		Element *single = symbol(QStringLiteral("single"), QStringLiteral("terminal"), {
				QStringLiteral("n:-20:{b8d1c0de-0200-4c1e-9e57-0000000000ea}"),
				QStringLiteral("s:20:{b8d1c0de-0200-4c1e-9e57-0000000000eb}")}, {900, 300});
		QVERIFY(single && strip->addTerminal(single));
		wire(single->terminals().at(1), labelled(QStringLiteral("M1"))->terminals().at(2));
		QCOMPARE(strip->realTerminals().size(), 5);
		for (int number = 1 ; number <= 5 ; ++number) {
			setSides(number, number == 1 || number == 3
					? QStringLiteral("external,") : QStringLiteral(",external"));
			for (Terminal *pin : terminal(number)->element()->terminals())
				for (Conductor *conductor : pin->conductors()) {
					ConductorProperties properties = conductor->properties();
						//The longest one under the first level
					properties.m_wire_color = number == 1
							? QStringLiteral("black with a long green stripe")
							: QStringLiteral("black");
					properties.m_wire_section = QStringLiteral("1.5");
					conductor->setProperties(properties);
				}
		}
		QSharedPointer<TerminalStripLayoutPattern> layout(new TerminalStripLayoutPattern);
		QSharedPointer<TerminalStripDrawer::AbstractTerminalStripInterface> drawn(
				new TerminalStripDrawer::TrueTerminalStrip(strip));
		TerminalStripDrawer::TerminalStripDrawer drawer(drawn, layout);
		drawer.setDrawStyle(DrawStyle::Schematic);
		TextRecorder device;
		QPainter painter(&device);
		drawer.paint(&painter);
		painter.end();
		const auto texts = device.texts();
		int definitions = 0;
		for (int i = 0 ; i < texts.size() ; ++i) {
			if (!texts.at(i).first.contains(QLatin1String("black"))) continue;
			++definitions;
			for (int j = 0 ; j < texts.size() ; ++j)
					//The target of the same wire, under what it is made of
				if (texts.at(j).first.contains(QLatin1Char(':'))
					&& qAbs(texts.at(j).second.center().x()
							- texts.at(i).second.center().x()) < 1
					&& texts.at(j).second.center().y() > 0
					&& texts.at(i).second.center().y() > 0)
					QVERIFY2(texts.at(j).second.top() > texts.at(i).second.bottom(),
							 qPrintable(texts.at(i).first + QStringLiteral(" over ")
										+ texts.at(j).first));
		}
		QVERIFY(definitions >= 4);
		QVERIFY(staysInside(plan(DrawStyle::Schematic)));
	}

		//Without the option too, wires go down at the clamping points of
		//levels of different depth: the targets start under the lowest one
	void targetsStartUnderTheLowestLevel()
	{
		using TerminalStripDrawer::Helpers::WireCell;
		const auto cells = [](qreal other) {
			return QVector<WireCell>{
				{20, 206, QStringLiteral("M1:1"), {QStringLiteral("black")}, true},
				{60, other, QStringLiteral("M1:2"), {QStringLiteral("black")}, true}};
		};
		const TerminalStripLayoutPattern layout;
		const auto target = [&](qreal other) {
			TextRecorder device;
			QPainter painter(&device);
			TerminalStripDrawer::Helpers::drawWires(&painter, cells(other), layout);
			painter.end();
			for (const auto &text : device.texts())
				if (text.first == QLatin1String("M1:1")) return text.second.top();
			return qreal(0);
		};
		QVERIFY(target(206) > 206);
		QCOMPARE(target(156), target(206));
		QCOMPARE(TerminalStripDrawer::Helpers::wiresBottom(cells(156), layout),
				 TerminalStripDrawer::Helpers::wiresBottom(cells(206), layout));
	}

	void thePlanGetsTheEdges()
	{
		using TerminalStripDrawer::Edge;
		const auto edges = [this](int number) {
			const TerminalStripDrawer::TrueRealTerminal drawn(terminal(number));
			QVector<Edge> result;
			for (const auto &wire : drawn.wires()) result << wire.edge;
			for (const auto &cable : drawn.cableConnections()) result << cable.edge;
			return result;
		};
		QCOMPARE(edges(1), (QVector<Edge>{Edge::Top, Edge::Bottom}));
		QCOMPARE(edges(2), (QVector<Edge>{Edge::Bottom, Edge::Top}));
		QCOMPARE(edges(3), (QVector<Edge>{Edge::Top, Edge::Top}));
		QCOMPARE(edges(4), (QVector<Edge>{Edge::Top, Edge::Automatic}));

		m_project->setTerminalSides(false);
		QCOMPARE(edges(1), (QVector<Edge>{Edge::Automatic, Edge::Automatic}));
	}

		//One cable with a core on each side is drawn on both; a core with
		//no side goes where *Cable sides* puts its cable
	void aCableCanBeOnBothSides()
	{
		const TerminalStripDrawer::TrueTerminalStrip strip(m_project->terminalStrip().first());
		const auto above = [&strip, this](int number) {
			return TerminalStripDrawer::Helpers::upperCableCount(
					strip, TerminalStripDrawer::TrueRealTerminal(terminal(number)));
		};
		QCOMPARE(above(1), 0);
		QCOMPARE(above(2), 1);
		QCOMPARE(above(4), 0);
	}

		//The shield of a cable is drawn on the side of its cores
	void theShieldStaysWithItsCores()
	{
		using TerminalStripDrawer::Edge;
		setShield(4, 1);
		const auto shield = [this]() {
			for (const auto &connection : terminal(4)->cableConnections())
				if (connection.shield) return connection.edge;
			return Edge::Automatic;
		};
		QCOMPARE(shield(), Edge::Bottom);
		setSides(1, QStringLiteral("internal,internal"));
		QCOMPARE(shield(), Edge::Top);
			//A core with no side is drawn below, with one which has that side
		setSides(4, QStringLiteral("internal,internal"));
		setSides(1, QStringLiteral("internal,external"));
		unwire(terminal(2)->element()->terminals().at(1));
		setSides(2, QString());
		core(terminal(2)->element()->terminals().at(1),
			 labelled(QStringLiteral("M1"))->terminals().at(2), 1, 1);
		QCOMPARE(terminal(2)->cableConnections().first().edge, Edge::Automatic);
		QCOMPARE(shield(), Edge::Bottom);
		unwire(terminal(2)->element()->terminals().at(1));
		setSides(4, QString());
			//With no core on the strip its own points say it, when all agree
		unwire(terminal(1)->element()->terminals().at(1));
		QCOMPARE(shield(), Edge::Automatic);
		setSides(4, QStringLiteral("external,external"));
		QCOMPARE(shield(), Edge::Bottom);
		m_project->setTerminalSides(false);
		QCOMPARE(shield(), Edge::Automatic);
	}

		//One core on both points of a terminal, by a report, is on both sides
	void aCoreOnBothPointsIsOnBothSides()
	{
		using TerminalStripDrawer::Edge;
		Element *report = symbol(QStringLiteral("both"), QStringLiteral("previous_report"),
			{QStringLiteral("s:10:{b8d1c0de-0200-4c1e-9e57-0000000000dc}")}, {900, 500});
		QVERIFY(report);
		const auto pins = terminal(1)->element()->terminals();
		for (Terminal *pin : pins) {
			unwire(pin);
			core(pin, report->terminals().first(), 1, 0);
		}
		QList<Edge> edges;
		for (const auto &connection : terminal(1)->cableConnections()) edges << connection.edge;
		QCOMPARE(edges, QList<Edge>({Edge::Top, Edge::Bottom}));
			//but one core, named once
		QCOMPARE(terminal(1)->cableWire(), QStringLiteral("1"));
		QCOMPARE(column(QStringLiteral("cable")).first(), QStringLiteral("W1:1"));
		m_project->setTerminalSides(false);
		QCOMPARE(terminal(1)->cableConnections().size(), 1);
	}

		//The name of a cable stands past the wires and before its ring,
		//also when its shield lands on no terminal of the strip
	void theNameLeavesRoomForTheRing()
	{
		TerminalStripDrawer::Helpers::CableCell cell;
		cell.x = 100;
		cell.bottom = 200;
		cell.cable = QStringLiteral("A cable with quite a long name");
		cell.cable_uuid = QUuid::createUuid();
		cell.name_past_wires = true;
		const auto name = [&cell]() {
			TextRecorder device;
			QPainter painter(&device);
			const TerminalStripLayoutPattern layout;
			TerminalStripDrawer::Helpers::drawCables(&painter, {cell}, layout, false, 330);
			painter.end();
			for (const auto &text : device.texts())
				if (text.first == cell.cable) return text.second;
			return QRectF();
		};
		QVERIFY(name().top() >= 330);
		cell.shielded = true;
		QVERIFY2(name().top() >= 330, qPrintable(QString::number(name().top())));
	}

		/// The names are measured once and not once for every terminal:
		/// that took seconds here
	void aBigStripIsDrawnSoon()
	{
		QVector<TerminalStripDrawer::Helpers::CableCell> cells(2000);
		for (int i = 0 ; i < cells.size() ; ++i) {
			cells[i].x = 20 * i;
			cells[i].bottom = 206;
			cells[i].cable = QStringLiteral("W%1").arg(i);
			cells[i].name_past_wires = true;
		}
		const TerminalStripLayoutPattern layout;
		QElapsedTimer timer;
		timer.start();
		QVERIFY(TerminalStripDrawer::Helpers::cableBoxesExtraDepth(cells, layout, 400) > 0);
		QVERIFY(!TerminalStripDrawer::Helpers::upperCableBounds(cells, layout, 400).isEmpty());
		QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
	}

		//Cable sides has no say for a cable whose points all have a side
	void cableSidesShowsWhatItDecides()
	{
		TerminalStripEditor editor(m_project);
		editor.setCurrentStrip(m_project->terminalStrip().first());
		auto *button = editor.findChild<QPushButton *>(QStringLiteral("m_cable_sides_pb"));
		QVERIFY(button);
		for (const bool on : {true, false}) {
			m_project->setTerminalSides(on);
			QList<bool> enabled;
			bool help = false;
			QTimer::singleShot(0, &editor, [&]() {
				auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				if (!dialog) return;
				for (const auto *side : dialog->findChildren<QComboBox *>())
					enabled << side->isEnabled();
				for (const auto *label : dialog->findChildren<QLabel *>())
					help |= label->text().contains(QLatin1String("grey"));
				dialog->reject();
			});
			button->click();
				//W1 has a side on its only core, W2 on one of two
			QCOMPARE(enabled, QList<bool>({!on, true}));
			QCOMPARE(help, on);
		}
	}

	void thePlansAreDrawnWhole_data()
	{
		QTest::addColumn<int>("style");
		QTest::addColumn<bool>("points");
		QTest::newRow("schematic") << int(DrawStyle::Schematic) << false;
		QTest::newRow("push-in") << int(DrawStyle::RealisticPushIn) << false;
		QTest::newRow("schematic, clamping points") << int(DrawStyle::Schematic) << true;
		QTest::newRow("push-in, clamping points") << int(DrawStyle::RealisticPushIn) << true;
	}

	void noTextIsWrittenOverAnother_data()
	{
		thePlansAreDrawnWhole_data();
	}

		/// With a wire next to a cable on one edge, the name of the cable
		/// was written over the target of the wire
	void noTextIsWrittenOverAnother()
	{
		QFETCH(int, style);
		QFETCH(bool, points);
		QetSettings::setStripWireClampingPointsShown(points);
		QSharedPointer<TerminalStripLayoutPattern> layout(new TerminalStripLayoutPattern);
		QSharedPointer<TerminalStripDrawer::AbstractTerminalStripInterface> strip(
				new TerminalStripDrawer::TrueTerminalStrip(m_project->terminalStrip().first()));
		TerminalStripDrawer::TerminalStripDrawer drawer(strip, layout);
		drawer.setDrawStyle(static_cast<DrawStyle>(style));
		TextRecorder device;
		QPainter painter(&device);
		drawer.paint(&painter);
		painter.end();
		const auto texts = device.texts();
		int cables = 0;
		for (const auto &text : texts)
			cables += text.first == QLatin1String("W1") || text.first == QLatin1String("W2");
		QCOMPARE(cables, 3);
		for (int i = 0 ; i < texts.size() ; ++i)
			for (int j = 0 ; j < i ; ++j)
				QVERIFY2(!texts.at(i).second.adjusted(1, 1, -1, -1).intersects(
							 texts.at(j).second.adjusted(1, 1, -1, -1)),
						 qPrintable(texts.at(i).first + QStringLiteral(" over ")
									+ texts.at(j).first));
	}

		//The room of the plan holds what is drawn on both sides, and a
		//side changes the drawing only while the option is on
	void thePlansAreDrawnWhole()
	{
		QFETCH(int, style);
		QFETCH(bool, points);
		QetSettings::setStripWireClampingPointsShown(points);
		const auto style_ = static_cast<DrawStyle>(style);

		const QImage on = plan(style_);
		QVERIFY(staysInside(on));
		m_project->setTerminalSides(false);
		const QImage off = plan(style_);
		QVERIFY(on != off);
		for (int number = 1 ; number <= 4 ; ++number) {
			setSides(number, QString());
		}
		QCOMPARE(plan(style_), off);
	}

		//A box named wider than its terminal is inside the room too,
		//whatever the width of the letters
	void aLongNameStaysInThePlan_data()
	{
		QTest::addColumn<int>("style");
		QTest::newRow("schematic") << int(DrawStyle::Schematic);
		QTest::newRow("push-in") << int(DrawStyle::RealisticPushIn);
	}

	void aLongNameStaysInThePlan()
	{
		QFETCH(int, style);
		for (Diagram *folio : m_project->diagrams()) {
			for (Element *element : folio->elements()) {
				DiagramContext infos = element->elementInformations();
				if (infos.value(QStringLiteral("label")).toString()
						== QLatin1String("K1")) {
					infos.addValue(QStringLiteral("label"),
								   QStringLiteral("K1 of the main cabinet"));
					element->setElementInformations(infos);
				}
			}
		}
		QVERIFY(staysInside(plan(static_cast<DrawStyle>(style))));
	}

		//Without the wires on the plan nothing asks their edge
	void withoutTheWiresOnlyTheCablesMove()
	{
		QetSettings::setStripWiresShown(false);
		QRectF room;
		const QImage on = plan(DrawStyle::Schematic, &room);
		QVERIFY(staysInside(on));
		QVERIFY(room.top() < 0);
	}

		//Written only when on; the sides themselves are always kept
	void theOptionIsSaved()
	{
		const auto saved = [this](const QString &name) {
			const QString path = m_dir.filePath(name);
			m_project->setFilePath(path);
			if (!m_project->write().isOk()) return QByteArray();
			QFile file(path);
			return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
		};
		const QByteArray on = saved(QStringLiteral("on.qet"));
		QVERIFY(on.contains("<terminal_sides used=\"true\"/>"));
		{
			QETProject reopened(m_dir.filePath(QStringLiteral("on.qet")));
			QVERIFY(reopened.terminalSides());
		}
		m_project->setTerminalSides(false);
		const QByteArray off = saved(QStringLiteral("off.qet"));
		QVERIFY(!off.isEmpty());
		QVERIFY(!off.contains("<terminal_sides"));
		QVERIFY(off.contains(">internal,external<"));
		QETProject reopened(m_dir.filePath(QStringLiteral("off.qet")));
		QVERIFY(!reopened.terminalSides());
	}

	void aNewProjectHasItOff()
	{
		QETProject fresh;
		QVERIFY(!fresh.terminalSides());
	}

	void theProjectPageHasTheOption()
	{
		ProjectMainConfigPage page(m_project);
		auto *box = page.findChild<QCheckBox *>(QStringLiteral("terminalSides"));
		QVERIFY(box);
		QVERIFY(box->isChecked());
		box->setChecked(false);
		page.applyProjectConf();
		QVERIFY(!m_project->terminalSides());
	}

	void theTabHasASideColumn()
	{
		Element *element = terminal(1)->element();
		QUndoStack &stack = element->diagram()->undoStack();
		ElementTerminalsWidget tab(element);
		tab.setLiveEdit(true);
		auto *table = tab.findChild<QTableWidget *>();
		QCOMPARE(table->columnCount(), 5);
			//Drawn beside the name
		QCOMPARE(table->horizontalHeader()->visualIndex(4), 2);
		QCOMPARE(sideBox(tab, 0)->currentText(), QStringLiteral("Internal"));
		QCOMPARE(sideBox(tab, 1)->currentText(), QStringLiteral("External"));

		const int before = stack.index();
		sideBox(tab, 1)->setCurrentText(QStringLiteral("Jumper"));
		QCOMPARE(sides(1), QStringLiteral("internal,jumper"));
		QCOMPARE(stack.index(), before + 1);
			//The rows follow an undo made on the drawing
		stack.undo();
		QCOMPARE(sides(1), QStringLiteral("internal,external"));
		QCOMPARE(sideBox(tab, 1)->currentText(), QStringLiteral("External"));
		stack.redo();
		QCOMPARE(sideBox(tab, 1)->currentText(), QStringLiteral("Jumper"));

		sideBox(tab, 0)->setCurrentText(QStringLiteral("Automatic"));
		sideBox(tab, 1)->setCurrentText(QStringLiteral("Automatic"));
		QVERIFY(!terminal(1)->element()->elementInformations()
						.contains(RealTerminal::sidesInfoKey()));
	}

		//The button takes the side back with the name, in one step
	void resetTakesTheSideBack()
	{
		Element *element = terminal(1)->element();
		ElementTerminalsWidget tab(element);
		tab.setLiveEdit(true);
		auto *name = qobject_cast<QLineEdit *>(
				tab.findChild<QTableWidget *>()->cellWidget(1, 1));
		QVERIFY(name);
		name->setText(QStringLiteral("9"));
		const int before = element->diagram()->undoStack().index();
		qobject_cast<QPushButton *>(
				tab.findChild<QTableWidget *>()->cellWidget(1, 3))->click();
		QCOMPARE(sides(1), QStringLiteral("internal,"));
		QVERIFY(element->terminals().at(1)->name().isEmpty());
		QCOMPARE(element->diagram()->undoStack().index(), before + 1);
		element->diagram()->undoStack().undo();
		QCOMPARE(sides(1), QStringLiteral("internal,external"));
		QCOMPARE(element->terminals().at(1)->name(), QStringLiteral("9"));
	}

	void theColumnIsOnlyThereForATerminalWithTheOptionOn()
	{
		Element *relay = nullptr;
		for (Element *element : m_project->diagrams().first()->elements()) {
			if (!(element->linkType() & Element::Terminale)) relay = element;
		}
		QVERIFY(relay);
		ElementTerminalsWidget of_relay(relay);
		QCOMPARE(of_relay.findChild<QTableWidget *>()->columnCount(), 4);
		m_project->setTerminalSides(false);
		ElementTerminalsWidget of_terminal(terminal(1)->element());
		auto *table = of_terminal.findChild<QTableWidget *>();
		QCOMPARE(table->columnCount(), 4);
			//It comes and goes with the option, always in its place
		for (int times = 0 ; times < 2 ; ++times) {
			m_project->setTerminalSides(true);
			QCOMPARE(table->horizontalHeader()->visualIndex(4), 2);
			QVERIFY(sideBox(of_terminal, 0));
			m_project->setTerminalSides(false);
			QCOMPARE(table->columnCount(), 4);
		}
	}

		//Several terminals at once: only the row chosen changes, one undo
	void severalTerminalsAtOnce()
	{
		ElementPropertiesWidget dialog(QList<Element *>{
				terminal(1)->element(), terminal(3)->element()});
		auto *tab = dialog.findChild<ElementTerminalsWidget *>();
		QVERIFY(tab);
		QCOMPARE(sideBox(*tab, 0)->currentText(), QStringLiteral("Internal"));
		QCOMPARE(sideBox(*tab, 1)->currentText(), QStringLiteral("..."));
		sideBox(*tab, 0)->setCurrentText(QStringLiteral("External"));
		dialog.apply();
		QCOMPARE(sides(1), QStringLiteral("external,external"));
		QCOMPARE(sides(3), QStringLiteral("external,jumper"));
		terminal(1)->element()->diagram()->undoStack().undo();
		QCOMPARE(sides(1), QStringLiteral("internal,external"));
		QCOMPARE(sides(3), QStringLiteral("internal,jumper"));
	}
};

QET_APP_TEST_MAIN(tst_terminalsides)
#include "tst_terminalsides.moc"
