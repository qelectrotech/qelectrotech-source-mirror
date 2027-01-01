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
#include "cable/cable.h"
#include "diagram.h"
#include "project/projectpropertieshandler.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QPaintEngine>
#include <QPainter>
#include <QSignalSpy>

using TerminalStripDrawer::Helpers::CableCell;
using DrawStyle = TerminalStripLayoutPattern::DrawStyle;

namespace
{
		//A painter which draws nothing and keeps the texts it is given,
		//each with the place it takes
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
			QTransform transform;
			QList<QPair<QString, QRectF>> texts;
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

		//The plan on a folio grows with the type typed in later on
	void thePlanFollowsTheCable()
	{
		showTypes(true);
		auto *item = new TerminalStripItem(strip());
		m_project->diagrams().first()->addItem(item);
		const QRectF before = item->boundingRect();
			//The scene finds it at its new end, so it was told of the change
		const auto found = [item](qreal y) {
			return item->scene()->items(item->mapToScene(
						QPointF{item->boundingRect().center().x(), y}),
						Qt::IntersectsItemBoundingRect).contains(item);
		};
		QVERIFY(found(before.bottom() - 2));
		m_cable->setType(QString(60, QLatin1Char('M')));
		const QRectF after = item->boundingRect();
		QVERIFY(after.height() > before.height() + 300);
		QVERIFY(found(after.bottom() - 2));
	}
};

QET_APP_TEST_MAIN(tst_terminalplancabletype)
#include "tst_terminalplancabletype.moc"
