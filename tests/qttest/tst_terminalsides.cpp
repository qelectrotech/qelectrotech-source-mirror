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
#include "diagram.h"
#include "diagramcontext.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetresult.h"
#include "terminallist/terminallistrows.h"
#include "ui/configpage/projectconfigpages.h"
#include "ui/elementpropertieswidget.h"
#include "ui/elementterminalswidget.h"
#include "utils/qetsettings.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QHeaderView>
#include <QImage>
#include <QLineEdit>
#include <QPaintEngine>
#include <QPainter>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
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
		return terminal(number)->element()->elementInformations()
				.value(RealTerminal::sidesInfoKey()).toString();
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
		QCOMPARE(RealTerminal::parseSides(QString()), QVector<Side>());
		QCOMPARE(RealTerminal::parseSides(QStringLiteral(" internal ,external")),
				 (QVector<Side>{Side::Internal, Side::External}));
			//A word a later version may write is no side here
		QCOMPARE(RealTerminal::parseSides(QStringLiteral(",jumper,other")),
				 (QVector<Side>{Side::Automatic, Side::Jumper, Side::Automatic}));
		QCOMPARE(RealTerminal::sidesText({}), QString());
		QCOMPARE(RealTerminal::sidesText({Side::Automatic, Side::Automatic}), QString());
		QCOMPARE(RealTerminal::sidesText({Side::Automatic, Side::Jumper, Side::Automatic}),
				 QStringLiteral(",jumper"));
		QCOMPARE(RealTerminal::sidesText({Side::Internal, Side::External}),
				 QStringLiteral("internal,external"));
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
		QCOMPARE(sides(1), QStringLiteral("internal"));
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
			of_terminal.updateUi();
			QCOMPARE(table->horizontalHeader()->visualIndex(4), 2);
			QVERIFY(sideBox(of_terminal, 0));
			m_project->setTerminalSides(false);
			of_terminal.updateUi();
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
