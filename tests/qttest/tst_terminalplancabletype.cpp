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
	The type of the cables on the terminal plans, at the other side of the
	line than the name: a setting of the project, off by default.
*/
#include "qetapptest.h"

#include "TerminalStrip/GraphicsItem/terminalstripdrawerhelpers.h"
#include "TerminalStrip/GraphicsItem/terminalstripitem.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/ConfigPage/terminalstripprojectconfigpage.h"
#include "cable/addcablecommand.h"
#include "cable/cable.h"
#include "cable/cablepart.h"
#include "diagram.h"
#include "project/projectpropertieshandler.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QGraphicsView>
#include <QPaintEngine>
#include <QPainter>
#include <QSignalSpy>
#include <QUndoStack>

#include <functional>

using TerminalStripDrawer::Helpers::CableCell;
using DrawStyle = TerminalStripLayoutPattern::DrawStyle;

namespace
{
		//A painter which draws nothing and keeps the texts and the lines it
		//is given, each with the place it takes
	class Recorder : public QPaintEngine
	{
		public:
			Recorder() : QPaintEngine(QPaintEngine::AllFeatures) {}
			bool begin(QPaintDevice *) override {return true;}
			bool end() override {return true;}
			void updateState(const QPaintEngineState &state) override {
				if (state.state() & DirtyTransform) transform = state.transform();
			}
			void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override {}
			void drawPolygon(const QPointF *, int, PolygonDrawMode) override {}
			Type type() const override {return User;}
			void drawTextItem(const QPointF &at, const QTextItem &item) override {
				texts.append({item.text().trimmed(), transform.mapRect(
					QRectF{at.x(), at.y() - item.ascent(), item.width(),
						   item.ascent() + item.descent()})});
			}
			void drawLines(const QLineF *drawn, int count) override {
				for (int i = 0 ; i < count ; ++i)
					lines << transform.map(drawn[i]);
			}
			void drawEllipse(const QRectF &rect) override {
				rings << transform.mapRect(rect);
			}
			QTransform transform;
			QList<QPair<QString, QRectF>> texts;
			QList<QLineF> lines;
			QList<QRectF> rings;
	};

	class Recording : public QPaintDevice
	{
		public:
			QPaintEngine *paintEngine() const override {return &m_engine;}
			QRectF place(const QString &text) const
			{
				for (const auto &drawn : m_engine.texts)
					if (drawn.first == text) return drawn.second;
				return {};
			}
			mutable Recorder m_engine;
		protected:
			int metric(PaintDeviceMetric metric) const override
			{
				switch (metric) {
					case PdmWidth: case PdmHeight: return 2000;
					case PdmDepth: return 32;
					case PdmDevicePixelRatio: return 1;
					case PdmDpiX: case PdmDpiY:
					case PdmPhysicalDpiX: case PdmPhysicalDpiY: return 96;
					default: return QPaintDevice::metric(metric);
				}
			}
	};

		//A plan which counts how often it is drawn
	class CountedPlan : public TerminalStripItem
	{
		public:
			using TerminalStripItem::TerminalStripItem;
			void paint(QPainter *painter, const QStyleOptionGraphicsItem *option,
					   QWidget *widget) override
			{
				++drawn;
				TerminalStripItem::paint(painter, option, widget);
			}
			int drawn{0};
	};

	const QString cable_type = QStringLiteral("NYM-J 3x1,5");
}

class tst_terminalplancabletype : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	Cable *m_cable = nullptr;

	TerminalStripLayoutsHandler &handler() const {
		return m_project->projectPropertiesHandler().terminalStripLayoutHandler();
	}
	TerminalStrip *strip() const {return m_project->terminalStrip().first();}
	void showTypes(bool shown) const
	{
		handler().defaultLayout()->m_cable_type_shown = shown;
		emit handler().changed();
	}
	TerminalStripDrawer::TerminalStripDrawer drawer(DrawStyle style) const
	{
		TerminalStripDrawer::TerminalStripDrawer drawer{
			QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>::create(strip()),
			handler().defaultLayout()};
		drawer.setDrawStyle(style);
		return drawer;
	}
	static CableCell cell(qreal x, const QString &name, const QString &type)
	{
		CableCell cell;
		cell.x = x;
		cell.bottom = 200;
		cell.cable = name;
		cell.type = type;
		cell.cable_uuid = QUuid::createUuid();
		return cell;
	}

private slots:
		//A wire of the first strip becomes the core of a cable
	void init()
	{
		const QString fixture = QFINDTESTDATA("fixtures/every_feature.qet");
		QVERIFY(!fixture.isEmpty());
		m_project = new QETProject(fixture);
		QCOMPARE(m_project->state(), QETProject::Ok);
		Conductor *wire = nullptr;
		for (const auto &real : strip()->realTerminals()) {
			if (!real->element()) continue;
			for (auto *terminal : real->element()->terminals())
				if (!wire && !terminal->conductors().isEmpty())
					wire = terminal->conductors().first();
		}
		QVERIFY(wire);
		m_cable = m_project->newCable();
		m_cable->setDesignation(QStringLiteral("W1"));
		m_cable->setCoreCount(3);
		CableCore core;
		core.core = 0;
		core.conductor = wire->uuid();
		m_cable->setCores({core});
		m_cable->setType(cable_type);
		QVERIFY(!handler().defaultLayout()->m_cable_type_shown);
	}

	void cleanup()
	{
		delete m_project;
		m_project = nullptr;
	}

	void drawnOnlyWhenAsked_data()
	{
		QTest::addColumn<int>("style");
		QTest::addColumn<bool>("above");
		for (const bool above : {false, true}) {
			const char *side = above ? "above" : "below";
			QTest::addRow("schematic, %s", side) << int(DrawStyle::Schematic) << above;
			QTest::addRow("push-in, %s", side) << int(DrawStyle::RealisticPushIn) << above;
			QTest::addRow("screw, %s", side) << int(DrawStyle::RealisticScrew) << above;
		}
	}
	void drawnOnlyWhenAsked()
	{
		QFETCH(int, style);
		QFETCH(bool, above);
		auto data = strip()->data();
		data.setCableAbove(m_cable->uuid().toString(), above);
		strip()->setData(data);
		QCOMPARE(strip()->cableAbove(m_cable->uuid().toString()), above);

		const auto draw = [&](Recording &device) {
			auto plan = drawer(static_cast<DrawStyle>(style));
			QPainter painter(&device);
			plan.paint(&painter);
			painter.end();
			return plan.boundingRect();
		};
		Recording off;
		draw(off);
		QVERIFY(!off.place(QStringLiteral("W1")).isNull());
		QVERIFY(off.place(cable_type).isNull());

		showTypes(true);
		Recording on;
		const QRectF bounds = draw(on);
		const QRectF name = on.place(QStringLiteral("W1"));
		const QRectF type = on.place(cable_type);
		QVERIFY(!type.isNull());
			//The line of the cable is between the two
		QVERIFY(name.right() < type.left());
		QVERIFY(bounds.contains(type));

			//Without a type there is nothing more to write
		m_cable->setType(QString());
		Recording none;
		draw(none);
		QCOMPARE(none.place(QStringLiteral("W1")), off.place(QStringLiteral("W1")));
	}

		//A cable too short for its type is drawn longer, and its box with it
	void theCableIsAsLongAsItsType()
	{
		TerminalStripLayoutPattern layout;
		layout.m_cable_length = 10;
		auto one = cell(100, QStringLiteral("W1"),
						QStringLiteral("A cable type with quite a long name"));
		const auto depth = [&] {
			return TerminalStripDrawer::Helpers::cableBoxesExtraDepth({one}, layout);
		};
		QCOMPARE(depth(), 0.);
		layout.m_cable_type_shown = true;
		for (const bool shielded : {false, true}) {
			one.shielded = shielded;
			Recording device;
			QPainter painter(&device);
			painter.setFont(layout.font());
			TerminalStripDrawer::Helpers::drawCables(&painter, {one}, layout);
			painter.end();
			const QRectF type = device.place(one.type);
			const qreal start = one.bottom + layout.m_cable_wire_length;
			QVERIFY(type.top() >= start);
			QVERIFY(type.bottom() <= start + layout.m_cable_length + depth()
									 - (shielded ? 18 : 0));
		}
	}

		//Two cables side by side: no text is written over another one
	void closeCables()
	{
		TerminalStripLayoutPattern layout;
		layout.m_cable_type_shown = true;
		const QString other_type = QStringLiteral("H07RN-F 4G1,5");
		for (const bool above : {false, true}) {
			for (const qreal distance : {24, 30, 60}) {
				auto other = cell(100 + distance, QStringLiteral("W1234"), other_type);
				other.bottom = 190;
				Recording device;
				QPainter painter(&device);
				painter.setFont(layout.font());
				TerminalStripDrawer::Helpers::drawCables(&painter,
					{cell(100, QStringLiteral("W1"), cable_type), other}, layout, above);
				painter.end();
				const auto &texts = device.m_engine.texts;
				QCOMPARE(texts.size(), 4);
				for (int i = 0 ; i < texts.size() ; ++i)
					for (int j = 0 ; j < i ; ++j)
						QVERIFY2(!texts.at(i).second.intersects(texts.at(j).second),
								 qPrintable(QStringLiteral("%1 over %2, %3 apart")
									.arg(texts.at(i).first, texts.at(j).first)
									.arg(distance)));
			}
		}
	}

		//However close the cables are and wherever they end, no line of any
		//cable runs through a type, nor the ring of a shield
	void noLineThroughAType_data()
	{
		QTest::addColumn<qreal>("distance");
		QTest::addColumn<qreal>("lower");
		QTest::addColumn<int>("length");
		for (const qreal distance : {10, 14, 20, 24, 40})
			for (const qreal lower : {-30, 0, 30})
				for (const int length : {10, 60, 130})
					QTest::addRow("%g apart, %g lower, %d long",
								  distance, lower, length)
						<< distance << lower << length;
	}
	void noLineThroughAType()
	{
		QFETCH(qreal, distance);
		QFETCH(qreal, lower);
		QFETCH(int, length);
		TerminalStripLayoutPattern layout;
		layout.m_cable_type_shown = true;
		layout.m_cable_length = length;
			//One wire, then three and their shield, then one which is shielded
		QVector<CableCell> cells{cell(100, QStringLiteral("W1"), cable_type)};
		auto core = cell(0, QStringLiteral("W2"), QStringLiteral("LiYCY 3x1"));
		core.bottom += lower;
		for (int i = 1 ; i <= 4 ; ++i) {
			core.x = 100 + i * distance;
			core.shield = i == 4;
			cells << core;
		}
		cells << cell(100 + 5 * distance, QStringLiteral("W3"), cable_type);
		cells.last().shielded = true;
		cells << cell(100 + 6 * distance, QStringLiteral("W4"), QString());

		for (const bool above : {false, true}) {
			for (const qreal wires_depth : {0, 300}) {
				Recording device;
				QPainter painter(&device);
				painter.setFont(layout.font());
				TerminalStripDrawer::Helpers::drawCables(
					&painter, cells, layout, above, wires_depth);
				painter.end();
				const auto &drawn = device.m_engine;
				QCOMPARE(drawn.rings.size(), 2);
				int types = 0;
				for (const auto &type : drawn.texts) {
					if (type.first.startsWith(QLatin1Char('W'))) continue;
					++types;
						//The smallest writing is still a little higher than
						//the room in the closest cables
					const QRectF place = type.second.adjusted(0, 0, -0.5, 0);
					for (const auto &line : drawn.lines)
						QVERIFY2(!place.intersects(QRectF{line.p1(), line.p2()}
									.normalized().adjusted(-.1, -.1, .1, .1)),
								 qPrintable(type.first));
					for (const auto &ring : drawn.rings)
						QVERIFY2(!place.intersects(ring), qPrintable(type.first));
					for (const auto &text : drawn.texts)
						QVERIFY2(&text == &type || !place.intersects(text.second),
								 qPrintable(type.first + text.first));
						//Past the writing of the wires at this side
					QVERIFY((above ? -place.bottom() : place.top()) > wires_depth);
				}
				QCOMPARE(types, 3);
			}
		}
	}

		//A cable above the strip starts at the top of its terminal, which is
		//under the top of the strip for a low one: not longer because of it,
		//nor because of a terminal without a cable
	void notLongerAboveTheStrip()
	{
		TerminalStripLayoutPattern layout;
		layout.m_cable_length = 10;
		layout.m_cable_type_shown = true;
		auto one = cell(100, QStringLiteral("W1"), cable_type);
		const auto depth = [&](const QVector<CableCell> &cells) {
			return TerminalStripDrawer::Helpers::cableBoxesExtraDepth(cells, layout);
		};
		const qreal below = depth({one});
		QVERIFY(below > 0);
		one.bottom = -30;
		QCOMPARE(depth({one}), below);
		QCOMPARE(depth({CableCell{}, one}), below);
	}

		//No wire length, no cable: nor any room for its type
	void noRoomWithoutCables()
	{
		handler().defaultLayout()->m_cable_wire_length = 0;
		for (const bool above : {false, true}) {
			auto data = strip()->data();
			data.setCableAbove(m_cable->uuid().toString(), above);
			strip()->setData(data);
			for (const auto style : {DrawStyle::Schematic,
									 DrawStyle::RealisticPushIn,
									 DrawStyle::RealisticScrew}) {
				showTypes(false);
				const QRectF without = drawer(style).boundingRect();
				showTypes(true);
				QCOMPARE(drawer(style).boundingRect(), without);
			}
		}
		TerminalStripLayoutPattern layout;
		layout.m_cable_type_shown = true;
		layout.m_cable_wire_length = 0;
		QVERIFY(TerminalStripDrawer::Helpers::coreTargetBoxBounds(
			{cell(100, QStringLiteral("W1"), cable_type)}, layout).isNull());
	}

	void savedAndLoaded()
	{
		const auto written = [this] {
			QDomDocument document;
			auto root = document.createElement(QStringLiteral("project"));
			document.appendChild(root);
			handler().toXml(root);
			return document;
		};
			//A project which does not use it says nothing of it
		QVERIFY(!written().toString().contains(QStringLiteral("cable_type_shown")));
		TerminalStripLayoutsHandler loaded;
		const QDomDocument without = written();
		showTypes(true);
		loaded.fromXml(written().documentElement());
		QVERIFY(loaded.defaultLayout()->m_cable_type_shown);
		QVERIFY(loaded.connectorLayout()->m_cable_type_shown);
		loaded.fromXml(without.documentElement());
		QVERIFY(!loaded.defaultLayout()->m_cable_type_shown);
		QVERIFY(!loaded.connectorLayout()->m_cable_type_shown);
	}

	void theCheckBoxOfTheProject()
	{
		TerminalStripProjectConfigPage page(m_project);
		auto *box = page.findChild<QCheckBox *>(QStringLiteral("m_cable_type_cb"));
		QVERIFY(box && !box->isChecked());
		m_project->setModified(false);
		QSignalSpy changed(&handler(), &TerminalStripLayoutsHandler::changed);
		box->click();
		QVERIFY(handler().defaultLayout()->m_cable_type_shown);
		QCOMPARE(changed.size(), 1);
		QVERIFY(m_project->projectOptionsWereModified());

		TerminalStripProjectConfigPage again(m_project);
		box = again.findChild<QCheckBox *>(QStringLiteral("m_cable_type_cb"));
		QVERIFY(box && box->isChecked());
	}

		//A plan on an open folio is drawn again when the type of a cable
		//changes, and when a drawn cable is undone and redone
	void thePlanFollowsTheCable()
	{
			//A folio of its own: nothing else there has it drawn again
		auto *folio = m_project->addNewDiagram();
		auto *plan = new CountedPlan(strip());
		folio->addItem(plan);
		QGraphicsView view(folio);
		view.resize(800, 600);
		view.show();
		view.centerOn(plan);
		QVERIFY(QTest::qWaitForWindowExposed(&view));
		QTRY_VERIFY(plan->drawn > 0);

		const auto drawnAgain = [plan](const std::function<void()> &change) {
			QTest::qWait(50);
			plan->drawn = 0;
			change();
			return QTest::qWaitFor([plan] { return plan->drawn > 0; }, 1000);
		};
		const auto retype = [this] {
			m_cable->setType(QString(60, QLatin1Char('M')));
		};
			//Without the types it stays as it was
		m_cable->setType(QString());
		QVERIFY(!drawnAgain([this] { m_cable->setType(cable_type); }));

		showTypes(true);
		const QRectF before = plan->boundingRect();
		QVERIFY(drawnAgain(retype));
		QVERIFY(plan->boundingRect().height() > before.height() + 300);

			//The cable as the tool leaves it on the folio
		auto *diagram = m_project->diagrams().first();
		CablePartData data;
		data.uuid = QUuid::createUuid();
		data.diagram = diagram->uuid();
		data.p2 = QPointF{100, 0};
		m_cable->addPart(data);
		auto *line = new CablePart(data);
		line->setCable(m_cable);
		diagram->addItem(line);
		auto &undo = diagram->undoStack();
		undo.push(new AddCableCommand(m_cable, line, diagram, true));
		const QRectF with_cable = plan->boundingRect();
		QVERIFY(drawnAgain([&undo] { undo.undo(); }));
		QVERIFY(plan->boundingRect().height() < with_cable.height());
		QVERIFY(drawnAgain([&undo] { undo.redo(); }));
		QCOMPARE(plan->boundingRect(), with_cable);
	}
};

QET_APP_TEST_MAIN(tst_terminalplancabletype)
#include "tst_terminalplancabletype.moc"
