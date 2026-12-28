// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "bridge/bridge.h"
#include "bridge/bridgepart.h"
#include "bridge/bridgemanager.h"
#include "diagram.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetproject.h"

#include <QUndoStack>

/**
	A field of a folio report shows what hangs on it: the wire the report
	reads (DynamicElementTextItem::setPotentialConductor), the wire of
	the report it is linked to, or the wire behind a bridge landed on it.

	The function is the field which takes the wire behind the bridge when
	those say nothing of it: it never crossed a bridge at all before, so a
	report stayed empty however much the bridge carried. The voltage,
	colour, section and type keep the rule they had -- they are read from
	the watched wire alone, which tst_bridgetool holds the other half of.
	Neither has anything to do with what the project says about chaining
	its reports: the chaining only decides whether there is a partner to
	read at all.

	fixtures/bridge_tracks.qet holds a folio report going to the next
	folio with a wire of its own, one coming from the previous folio
	without any wire, and terminal blocks a bridge may land on -- the
	symbols a bridge really runs across in a cabinet.
*/
class tst_reporttextsource : public QObject
{
	Q_OBJECT

	static QString fixture()
	{
		return QFINDTESTDATA("fixtures/bridge_tracks.qet");
	}

	/// Every folio report of @p project
	static QList<Element *> reportElements(QETProject &project)
	{
		QList<Element *> found;
		for (Diagram *diagram : project.diagrams())
			for (Element *element : diagram->elements())
				if (element->linkType() & Element::AllReport)
					found << element;
		return found;
	}

	/// A folio report of @p project with (or without) a wire on its own
	static Element *reportWithWire(QETProject &project, bool wired)
	{
		for (Element *report : reportElements(project)) {
			const auto pins = report->terminals();
			const bool has_wire = !pins.isEmpty()
				&& !pins.first()->conductors().isEmpty();
			if (has_wire == wired) return report;
		}
		return nullptr;
	}

	/// The folio report of @p project which is not @p one
	static Element *otherReport(QETProject &project, Element *one)
	{
		for (Element *report : reportElements(project))
			if (report != one) return report;
		return nullptr;
	}

	/// Every wire of @p element
	static QList<Conductor *> wiresOf(Element *element)
	{
		QList<Conductor *> wires;
		for (Terminal *pin : element->terminals()) {
			for (Conductor *wire : pin->conductors()) {
				if (wire) {
					wires << wire;
				}
			}
		}
		return wires;
	}

	/// Whether any wire of @p element ends on one of @p reports
	static bool wiredToReport(
			Element *element, const QList<Element *> &reports)
	{
		for (Conductor *wire : wiresOf(element)) {
			Element *first = wire->terminal1->parentElement();
			Element *second = wire->terminal2->parentElement();
			for (Element *end : {first, second}) {
				if (reports.contains(end)) {
					return true;
				}
			}
		}
		return false;
	}

	/// A symbol a bridge may land on which has a wire of its own: a
	/// terminal block of the drawing, the thing a bridge runs across.
	/// A block wired straight to a folio report is left out, so that a
	/// test always gives the bridge a wire of its own to carry
	static Element *bridgeableWithWire(QETProject &project)
	{
		const QList<Element *> reports = reportElements(project);
		for (Diagram *diagram : project.diagrams())
			for (Element *element : diagram->elements()) {
				if (element->linkType() != Element::Terminale
					|| element->terminals().isEmpty()) {
					continue;
				}
				if (wiredToReport(element, reports)) {
					continue;
				}
				if (!wiresOf(element).isEmpty()) {
					return element;
				}
			}
		return nullptr;
	}

	/// Give every wire of @p element the function @p function
	static bool setFunction(Element *element, const QString &function)
	{
		const QList<Conductor *> wires = wiresOf(element);
		for (Conductor *wire : wires) {
			ConductorProperties properties = wire->properties();
			properties.m_function = function;
			wire->setProperties(properties);
		}
		return !wires.isEmpty();
	}

	/// Give every wire of @p element the voltage / protocol @p tension
	static bool setTension(Element *element, const QString &tension)
	{
		const QList<Conductor *> wires = wiresOf(element);
		for (Conductor *wire : wires) {
			ConductorProperties properties = wire->properties();
			properties.m_tension_protocol = tension;
			wire->setProperties(properties);
		}
		return !wires.isEmpty();
	}

	/// The text of @p report which shows the function of the wire it
	/// reads -- the field a user sees filling in
	static DynamicElementTextItem *functionText(Element *report)
	{
		auto *text = new DynamicElementTextItem(report);
		text->setTextFrom(DynamicElementTextItem::ElementInfo);
		text->setInfoName(QETInformation::COND_FUNCTION);
		report->addDynamicTextItem(text);
		return text;
	}

	/// The text of @p report which shows the voltage of the wire it
	/// reads -- the field which keeps the rule it always had
	static DynamicElementTextItem *tensionText(Element *report)
	{
		auto *text = new DynamicElementTextItem(report);
		text->setTextFrom(DynamicElementTextItem::ElementInfo);
		text->setInfoName(QETInformation::COND_TENSION_PROTOCOL);
		report->addDynamicTextItem(text);
		return text;
	}

	/// A bridge landed on @p report the way dragging one onto it leaves
	/// it: on @p carrier, which carries a wire, and on the connection of
	/// the report itself
	static Bridge *landBridge(QETProject &project,
							  Element *report,
							  Element *carrier)
	{
		if (!report || !carrier || report->terminals().isEmpty()
			|| carrier->terminals().isEmpty()) {
			return nullptr;
		}
		Bridge *bridge = project.newBridge();

		Terminal *carrier_pin = carrier->terminals().first();
		BridgeTerminal on_carrier;
		on_carrier.element = carrier->uuid();
		on_carrier.terminal = carrier_pin->stableUuid().toString();
		bridge->addTerminal(on_carrier);

		Terminal *report_pin = report->terminals().first();
		BridgeTerminal on_report;
		on_report.element = report->uuid();
		on_report.terminal = report_pin->stableUuid().toString();
		on_report.reference = true;
		bridge->addTerminal(on_report);

		Diagram *folio = report->diagram();
		bridge->addPart(BridgePartData{
			QUuid::createUuid(), folio->uuid(),
			carrier->scenePos(), report->scenePos()});
		return bridge;
	}

private slots:

	/// The report has no wire of its own and a partner which says
	/// nothing either: what the bridge carries is all there is to show,
	/// with the chaining off
	void bridgeFillsAFieldTheLinkLeavesEmpty()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Element *report = reportWithWire(project, false);
		Element *partner = otherReport(project, report);
		Element *carrier = bridgeableWithWire(project);
		QVERIFY(report && partner && carrier);
		QVERIFY(setFunction(partner, QString()));
		QVERIFY(setFunction(carrier, QStringLiteral("L1")));

		DynamicElementTextItem *text = functionText(report);
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QString());

		QVERIFY(landBridge(project, report, carrier));
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("L1"));
	}

	/// The same report in a project chaining its reports by the wire
	/// function -- the option which must not decide whether a value
	/// reaches the field
	void bridgeFillsAFieldTheChainingLeavesEmpty()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Element *report = reportWithWire(project, false);
		Element *partner = otherReport(project, report);
		Element *carrier = bridgeableWithWire(project);
		QVERIFY(report && partner && carrier);
		QVERIFY(setFunction(partner, QString()));
		QVERIFY(setFunction(carrier, QStringLiteral("L1")));

		project.setChainedReportsKey(
					QETProject::ReportLinkKey::Function);
		project.setChainedReports(true);

		DynamicElementTextItem *text = functionText(report);
		QTest::qWait(150);

		QVERIFY(landBridge(project, report, carrier));
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("L1"));
	}

	/// The report has a wire of its own which says nothing at all: the
	/// wire behind the bridge is what the field takes
	void bridgeFillsAFieldAnEmptyOwnWireLeavesEmpty()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Element *report = reportWithWire(project, true);
		Element *carrier = bridgeableWithWire(project);
		QVERIFY(report && carrier);
		report->unlinkAllElements();
		QTRY_VERIFY(report->isFree());
		QVERIFY(setFunction(report, QString()));
		QVERIFY(setFunction(carrier, QStringLiteral("L1")));

		DynamicElementTextItem *text = functionText(report);
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QString());

		QVERIFY(landBridge(project, report, carrier));
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("L1"));
	}

	/// A wire which says something keeps the field: a bridge never
	/// takes a value the report already has
	void ownWireWithAFunctionIsWhatTheFieldSays()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Element *report = reportWithWire(project, true);
		Element *carrier = bridgeableWithWire(project);
		QVERIFY(report && carrier);
		QVERIFY(setFunction(report, QStringLiteral("K1")));
		QVERIFY(setFunction(carrier, QStringLiteral("L1")));

		DynamicElementTextItem *text = functionText(report);
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("K1"));

		QVERIFY(landBridge(project, report, carrier));
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("K1"));
	}

	/// The same for the wire of the report it is linked to
	void partnerWithAFunctionIsWhatTheFieldSays()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Element *report = reportWithWire(project, false);
		Element *partner = otherReport(project, report);
		Element *carrier = bridgeableWithWire(project);
		QVERIFY(report && partner && carrier);
		QVERIFY(setFunction(partner, QStringLiteral("K1")));
		QVERIFY(setFunction(carrier, QStringLiteral("L1")));

		DynamicElementTextItem *text = functionText(report);
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("K1"));

		QVERIFY(landBridge(project, report, carrier));
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("K1"));
	}

	/// A report with nothing of its own at all reads the wire behind
	/// the bridge: that part already works and must stay working
	void reportWithNothingToReadReadsTheBridge()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Element *report = reportWithWire(project, false);
		Element *carrier = bridgeableWithWire(project);
		QVERIFY(report && carrier);
		report->unlinkAllElements();
		QTRY_VERIFY(report->isFree());
		QVERIFY(setFunction(carrier, QStringLiteral("L1")));

		DynamicElementTextItem *text = functionText(report);
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QString());

		QVERIFY(landBridge(project, report, carrier));
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QStringLiteral("L1"));
	}

	/// The voltage keeps the rule it had: it is read from the wire the
	/// text watches alone, and a wire behind a bridge never fills it --
	/// the other half of what tst_bridgetool holds, where the voltage
	/// the bridge wrote is taken back with one undo
	void voltageIsReadFromTheWatchedWireAlone()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Element *report = reportWithWire(project, false);
		Element *partner = otherReport(project, report);
		Element *carrier = bridgeableWithWire(project);
		QVERIFY(report && partner && carrier);
			//The report reads its partner: that is the wire the
			//field is filled from, and no other may take its place
		QVERIFY2(!report->isFree(), "the fixture's reports are linked");
		QVERIFY(setTension(partner, QString()));
		QVERIFY(setTension(carrier, QStringLiteral("400V")));

		DynamicElementTextItem *text = tensionText(report);
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QString());

		QVERIFY(landBridge(project, report, carrier));
		QTest::qWait(150);
		QCOMPARE(text->toPlainText(), QString());
	}
};

QET_APP_TEST_MAIN(tst_reporttextsource)
#include "tst_reporttextsource.moc"
