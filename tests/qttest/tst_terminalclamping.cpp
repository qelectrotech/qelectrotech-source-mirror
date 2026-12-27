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
	The clamping point of each wire of a terminal block (issue #2136): a
	wire lands on one connection point of the terminal symbol, numbered
	from 1 top to bottom then left to right. The terminal block manager
	and the terminal list say it, and the plans draw each wire at its own
	clamping point when the setting asks for it -- off by default, so the
	plans drawn before look the same.

	The fixture is the one of tst_stripwires: the strip X1 with the
	elements 891b70f2 and 4861e268, whose wires so far are cores of the
	cable W1 but the wire 4861e268 -> de9ccb25.
*/
#include "qetapptest.h"

#include "TerminalStrip/GraphicsItem/realisticterminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/terminalstripdrawerhelpers.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include "cable/cable.h"
#include "qetinformation.h"
#include "TerminalStrip/GraphicsItem/properties/terminalstriplayoutpattern.h"
#include "diagram.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "terminallist/terminallistrows.h"
#include "utils/qetsettings.h"

#include <QImage>
#include <QPainter>
#include <QtTest>

using Wire = TerminalStripDrawer::AbstractRealTerminalInterface::Wire;

class tst_terminalclamping : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;

		///The first terminal of a strip whose element carries @p uuid
	QSharedPointer<RealTerminal> terminalOf(const QString &uuid) const
	{
		for (TerminalStrip *strip : m_project->terminalStrip()) {
			for (const auto &real : strip->realTerminals()) {
				if (real && real->element()
					&& real->element()->uuid().toString().contains(uuid)) {
					return real;
				}
			}
		}
		return {};
	}

		///A wire from the last connection point of 891b70f2 to the first
		///of 4861e268, a wire of its own, not a core of a cable
	Conductor *wireOnTheLastPoint()
	{
		const auto from = terminalOf(QStringLiteral("891b70f2"));
		const auto to = terminalOf(QStringLiteral("4861e268"));
		if (!from || !to) {
			return nullptr;
		}
		auto *conductor = new Conductor(from->element()->terminals().last(),
										to->element()->terminals().first());
		m_project->diagrams().first()->addItem(conductor);
		return conductor;
	}

	static Wire wire(int point, const QString &target = QString())
	{
		Wire wire_;
		wire_.target = target;
		wire_.clamping_point = point;
		return wire_;
	}

  private slots:
	void initTestCase()
	{
			//A fresh settings folder of its own: nothing has turned it on
		QVERIFY(!QetSettings::stripWireClampingPointsShown());
	}

	void init()
	{
		const QString fixture = QFINDTESTDATA("fixtures/every_feature.qet");
		QVERIFY(!fixture.isEmpty());
		m_project = new QETProject(fixture);
		QCOMPARE(m_project->state(), QETProject::Ok);
	}

	void cleanup()
	{
		QetSettings::setStripWireClampingPointsShown(false);
		QetSettings::setStripCableCoreTargetsShown(false);
		QetSettings::setStripWirePlacesShown(false);
		delete m_project;
		m_project = nullptr;
	}

		//A clamping point is the place of the pin among the connection
		//points of its symbol, from 1
	void theClampingPointIsThePlaceOfThePin()
	{
		const auto real = terminalOf(QStringLiteral("891b70f2"));
		QVERIFY(real);
		const auto pins = real->element()->terminals();
		QVERIFY(pins.size() >= 2);
		QCOMPARE(real->clampingPointCount(), int(pins.size()));
		for (int i = 0 ; i < pins.size() ; ++i) {
			QCOMPARE(RealTerminal::clampingPointOf(pins.at(i)), i + 1);
		}
		QCOMPARE(RealTerminal::clampingPointOf(nullptr), 0);
	}

		//Each wire comes with the clamping point it lands on, and the
		//wires themselves are the same as before
	void eachWireHasItsClampingPoint()
	{
		const auto real = terminalOf(QStringLiteral("891b70f2"));
		QVERIFY(real);
		QVERIFY(real->clampedWires().isEmpty());
		QVERIFY(wireOnTheLastPoint());

		const auto clamped = real->clampedWires();
		const auto plain = real->wires();
		QCOMPARE(clamped.size(), 1);
		QCOMPARE(plain.size(), 1);
		QCOMPARE(clamped.first().clamping_point, real->clampingPointCount());
		QCOMPARE(clamped.first().target, plain.first().first);
		QCOMPARE(clamped.first().definition, plain.first().second);

			//The drawer reads the same through its interface
		const TerminalStripDrawer::TrueRealTerminal drawn(real);
		QCOMPARE(drawn.clampingPointCount(), real->clampingPointCount());
		QCOMPARE(drawn.wires().size(), 1);
		QCOMPARE(drawn.wires().first().clamping_point, real->clampingPointCount());
	}

		//Without the setting the wires are spread evenly, as before
	void withoutTheSettingTheWiresAreSpread()
	{
		using TerminalStripDrawer::Helpers::wireXs;
		using TerminalStripDrawer::Helpers::wireTarget;
		QVERIFY(!QetSettings::stripWireClampingPointsShown());
		const auto xs = wireXs(0, 40, 0, {wire(3), wire(1)}, 4);
		QCOMPARE(xs, (QVector<qreal>{10, 30}));
		QCOMPARE(wireTarget(wire(3, QStringLiteral("K1:A1")), {wire(3)}, 4), QStringLiteral("K1:A1"));
	}

		//With it each wire stands at its own clamping point, a free one is
		//left empty, and the cables keep their places first
	void withTheSettingEachWireStandsAtItsPoint()
	{
		using TerminalStripDrawer::Helpers::wireXs;
		using TerminalStripDrawer::Helpers::wireTarget;
		QetSettings::setStripWireClampingPointsShown(true);

			//Four clamping points of 10 each: point 3 in the middle of
			//[20, 30), point 1 in the middle of [0, 10)
		QCOMPARE(wireXs(0, 40, 0, {wire(3), wire(1)}, 4), (QVector<qreal>{25, 5}));
			//One cable first: five places of 10
		QCOMPARE(wireXs(100, 50, 1, {wire(1)}, 4), (QVector<qreal>{115}));
			//Two wires on one clamping point share its place
		QCOMPARE(wireXs(0, 40, 0, {wire(2), wire(2)}, 4), (QVector<qreal>{12.5, 17.5}));
			//A wire on no clamping point the block has: spread as before
		QCOMPARE(wireXs(0, 40, 0, {wire(5), wire(1)}, 4), (QVector<qreal>{10, 30}));
			//A block of unknown size: spread as before
		QCOMPARE(wireXs(0, 40, 0, {wire(1), wire(2)}, 0), (QVector<qreal>{10, 30}));
			//Two wires on point 1 of a block of two: as many places as
			//wires, and still both on point 1
		QCOMPARE(wireXs(0, 40, 0, {wire(1), wire(1)}, 2), (QVector<qreal>{5, 15}));

		QCOMPARE(wireTarget(wire(3, QStringLiteral("K1:A1")), {wire(3)}, 4),
				 QStringLiteral("3: K1:A1"));
		QCOMPARE(wireTarget(wire(3), {wire(3)}, 4), QStringLiteral("3"));
		QCOMPARE(wireTarget(wire(0, QStringLiteral("K1:A1")), {wire(0)}, 4),
				 QStringLiteral("K1:A1"));
			//Spread evenly because one wire is on no point the block has:
			//no wire of the terminal claims a place by its number
		const QVector<TerminalStripDrawer::AbstractRealTerminalInterface::Wire> spread_{
			wire(1, QStringLiteral("K1")), wire(9, QStringLiteral("K2"))};
		QCOMPARE(wireXs(0, 40, 0, spread_, 3), (QVector<qreal>{10, 30}));
		QCOMPARE(wireTarget(spread_.at(0), spread_, 3), QStringLiteral("K1"));
		QCOMPARE(wireTarget(spread_.at(1), spread_, 3), QStringLiteral("K2"));
	}

		//A wire of a block drawn by several symbols says where it is drawn,
		//only with the setting
	void aWireSaysWhereItIsDrawn()
	{
		using TerminalStripDrawer::Helpers::wireTarget;
		auto wire_ = wire(3, QStringLiteral("K1:A1"));
		wire_.place = QStringLiteral("12-C4");
		QVERIFY(!QetSettings::stripWirePlacesShown());
		QCOMPARE(wireTarget(wire_, {wire_}, 4), QStringLiteral("K1:A1"));
		QetSettings::setStripWirePlacesShown(true);
		QCOMPARE(wireTarget(wire_, {wire_}, 4), QStringLiteral("K1:A1 (12-C4)"));
		QCOMPARE(wireTarget(wire(3, QStringLiteral("K1:A1")), {wire_}, 4),
				 QStringLiteral("K1:A1"));
		QetSettings::setStripWireClampingPointsShown(true);
		QCOMPARE(wireTarget(wire_, {wire_}, 4), QStringLiteral("3: K1:A1 (12-C4)"));
		wire_.target.clear();
		QCOMPARE(wireTarget(wire_, {wire_}, 4), QStringLiteral("3: (12-C4)"));
	}

		//The cables drawn above the strip take places of the same width as
		//the wires, so a wire at its clamping point stays clear of them
	void theCablesTakeTheSamePlaces()
	{
		using TerminalStripDrawer::Helpers::wirePlaceCount;
		QCOMPARE(wirePlaceCount({wire(1)}, 4), 1);
		QetSettings::setStripWireClampingPointsShown(true);
		QCOMPARE(wirePlaceCount({wire(1)}, 4), 4);
		QCOMPARE(wirePlaceCount({wire(5)}, 4), 1);
	}

		//A wire from one clamping point of a block to another of the same
		//block comes back once from each end, each with its own point
	void aBridgeOnOneBlockHasBothPoints()
	{
		const auto real = terminalOf(QStringLiteral("891b70f2"));
		QVERIFY(real);
		const auto pins = real->element()->terminals();
		QVERIFY(pins.size() >= 2);
		auto *bridge = new Conductor(pins.first(), pins.last());
		m_project->diagrams().first()->addItem(bridge);

		QVector<int> points;
		for (const auto &wire_ : real->clampedWires()) {
			points << wire_.clamping_point;
		}
		QCOMPARE(points, (QVector<int>{1, int(pins.size())}));
	}

		//A wire leaving the strip at its bottom edge is drawn going down,
		//and the room it needs is counted under the strip, not above it
	void aWireCanGoDown()
	{
		using TerminalStripDrawer::Helpers::WireCell;
		TerminalStripLayoutPattern pattern;
		WireCell cell;
		cell.x = 20;
		cell.top = 50;
		cell.below = true;
		cell.target = QStringLiteral("3: K1:A1");
		const QVector<WireCell> cells{cell};

		QCOMPARE(TerminalStripDrawer::Helpers::wiresTop(cells, pattern), 0.0);
		const qreal bottom = TerminalStripDrawer::Helpers::wiresBottom(cells, pattern);
		QVERIFY2(bottom > cell.top + pattern.m_cable_wire_length / 2, qPrintable(QString::number(bottom)));

		QImage image(40, 400, QImage::Format_ARGB32);
		image.fill(Qt::white);
		QPainter painter(&image);
		painter.setPen(QPen(Qt::black, 1));
		TerminalStripDrawer::Helpers::drawWires(&painter, cells, pattern);
		painter.end();
		const auto dark = [&image](int y) { return qGray(image.pixel(20, y)) < 200; };
		QVERIFY(dark(55));      //the stroke under the edge
		QVERIFY(!dark(45));     //nothing above it
	}

		//In the realistic plan a wire on a clamping point at the bottom of
		//the terminal leaves from the bottom: the plan grows under the
		//strip, only with the setting on and only when the symbol has as
		//many clamping points as its form has entries
	void theRealisticPlanUsesTheBottomEntries()
	{
		const auto real = terminalOf(QStringLiteral("891b70f2"));
		QVERIFY(real);
		QCOMPARE(real->clampingPointCount(), 3);
		QVERIFY(wireOnTheLastPoint());
		TerminalStripLayoutPattern pattern;
		const TerminalStripDrawer::TrueTerminalStrip strip(real->parentStrip());
		const auto bottom = [&]() {
			return TerminalStripDrawer::Realistic::boundingRect(&strip, pattern).bottom();
		};

			//No form: one entry at the top, one at the bottom, but three
			//clamping points -- every wire stays at the top
		const qreal before = bottom();
		QetSettings::setStripWireClampingPointsShown(true);
		QCOMPARE(bottom(), before);

			//A feed-through terminal of three: points 1 and 2 at the top,
			//3 at the bottom, where the wire is
		auto data = real->element()->elementData();
		data.setTerminalForm(ElementData::TFormFeedThrough3);
		real->element()->setElementData(data);
		QVERIFY2(bottom() > before, qPrintable(QStringLiteral("%1 %2").arg(bottom()).arg(before)));

			//A form of four entries on a symbol of three clamping points:
			//which entry is which cannot be told, so every wire stays at
			//the top, at its point, as with no form
		data.setTerminalForm(ElementData::TFormFeedThrough4);
		real->element()->setElementData(data);
		QCOMPARE(bottom(), before);

			//The setting off: as before
		QetSettings::setStripWireClampingPointsShown(false);
		QCOMPARE(bottom(), before);
	}

		//The cables under the strip are set past the wires going down:
		//their boxes stand under the wires, not over them, so the plan
		//reaches deeper with the cables under the strip than above it
	void theLowerCablesClearTheWiresGoingDown()
	{
		const auto real = terminalOf(QStringLiteral("891b70f2"));
		QVERIFY(real);
		QVERIFY(wireOnTheLastPoint());
		auto data = real->element()->elementData();
		data.setTerminalForm(ElementData::TFormFeedThrough3);
		real->element()->setElementData(data);
		QetSettings::setStripWireClampingPointsShown(true);

			//The wire from the contact -S7 to the first point is a core
			//of a cable, which names the contact in its box
		Element *contact = nullptr;
		for (const auto &item : m_project->diagrams().first()->items()) {
			auto *element_ = qgraphicsitem_cast<Element *>(item);
			if (element_ && element_->uuid().toString().contains(
					QStringLiteral("fc9cc920"))) {
				contact = element_;
			}
		}
		QVERIFY(contact);
		ElementData contact_data{contact->elementData()};
		contact_data.m_informations.addValue(QETInformation::ELMT_LABEL,
											 QStringLiteral("-S7"));
		contact->setElementData(contact_data);
		auto *cable = m_project->newCable();
		cable->setDesignation(QStringLiteral("W100"));
		cable->setCoreCount(1);
		CableCore core;
		core.core = 0;
		core.conductor = QUuid(QStringLiteral("{8bd16d7a-18c4-4fa0-9495-8dab65fd6408}"));
		cable->setCore(core);
		for (const auto &item : m_project->diagrams().first()->items()) {
			auto *conductor_ = qgraphicsitem_cast<Conductor *>(item);
			if (conductor_ && conductor_->uuid() == core.conductor) {
				auto properties = conductor_->properties();
				properties.m_cable_uuid = cable->uuid();
				conductor_->setProperties(properties);
			}
		}

		TerminalStrip *strip_ = real->parentStrip();
		TerminalStripLayoutPattern pattern;
			//Short cables: the zone they keep under the strip is shallower
			//than the wire going down, which a box drawn over the wire
			//would not reach past
		pattern.m_cable_length = 0;
		pattern.m_cable_end_length = 20;
			//and the cable names where each of its cores goes, in a box
		QetSettings::setStripCableCoreTargetsShown(true);
		const TerminalStripDrawer::TrueTerminalStrip strip(strip_);
		const auto bottom = [&]() {
			return TerminalStripDrawer::Realistic::boundingRect(&strip, pattern).bottom();
		};

		const qreal cables_under = bottom();
		auto strip_data = strip_->data();
		int moved = 0;
		for (const auto &terminal : strip_->realTerminals()) {
			for (const auto &cable : terminal->cableConnections()) {
				strip_data.setCableAbove(cable.key(), true);
				++moved;
			}
		}
		QVERIFY(moved > 0);
		strip_->setData(strip_data);
		const qreal cables_above = bottom();

		const qreal box_height = QFontMetricsF(pattern.font()).height();
		QVERIFY2(cables_under >= cables_above + box_height,
				 qPrintable(QStringLiteral("%1 %2").arg(cables_under).arg(cables_above)));
	}

		//The setting is kept
	void theSettingIsKept()
	{
		QetSettings::setStripWireClampingPointsShown(true);
		QVERIFY(QetSettings::stripWireClampingPointsShown());
		QetSettings::setStripWireClampingPointsShown(false);
		QVERIFY(!QetSettings::stripWireClampingPointsShown());
	}

		//The terminal list has a column for it, which a list starts
		//without: lists and exports made before keep their columns
	void theTerminalListHasAColumnForIt()
	{
		QVERIFY(!TerminalList::labelOf(QStringLiteral("clamping_point")).isEmpty());
		QVERIFY(!TerminalList::defaultKeys().contains(QStringLiteral("clamping_point")));
		QVERIFY(TerminalList::defaultKeys().contains(QStringLiteral("wire_target")));

		const auto real = terminalOf(QStringLiteral("891b70f2"));
		QVERIFY(real);
		QVERIFY(wireOnTheLastPoint());
		const auto wire_ = real->clampedWires().first();
		const QString expected = QString::number(wire_.clamping_point)
			+ (wire_.target.isEmpty() ? QString() : QStringLiteral(": ") + wire_.target);

		bool found = false;
		for (const auto &row : TerminalList::rows(m_project)) {
			if (row.value(QStringLiteral("clamping_point")) == expected) {
				found = true;
			}
		}
		QVERIFY2(found, qPrintable(expected));
	}

		//The terminal block manager shows each wire with its clamping point
	void theManagerHasAColumnForIt()
	{
		const auto real = terminalOf(QStringLiteral("891b70f2"));
		QVERIFY(real);
		QVERIFY(wireOnTheLastPoint());
		const auto wire_ = real->clampedWires().first();
		const QString expected = QString::number(wire_.clamping_point)
			+ (wire_.target.isEmpty() ? QString() : QStringLiteral(": ") + wire_.target);

		TerminalStripModel model(real->parentStrip());
		QCOMPARE(model.headerData(TerminalStripModel::ClampingPoints, Qt::Horizontal).toString(),
				 QStringLiteral("Clamping points"));
		bool found = false;
		for (int row = 0 ; row < model.rowCount() ; ++row) {
			const auto index = model.index(row, TerminalStripModel::ClampingPoints);
			QCOMPARE(TerminalStripModel::columnTypeForIndex(index), TerminalStripModel::ClampingPoints);
			QVERIFY(!(model.flags(index) & Qt::ItemIsEditable));
			if (index.data().toString() == expected) {
				found = true;
			}
		}
		QVERIFY2(found, qPrintable(expected));
	}
};

QET_APP_TEST_MAIN(tst_terminalclamping)
#include "tst_terminalclamping.moc"
