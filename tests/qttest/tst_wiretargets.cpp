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

#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetgraphicsitem/terminal.h"
#include "factory/elementfactory.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "qetproject.h"
#include "diagram.h"

#include <QDomDocument>
#include <QtTest>

/**
	What a wire which is no core of a cable is named by: what it
	reaches past the folio reports (cross-references) it runs into.
	The plan of a terminal strip and the lists both name a wire by it.
*/
class tst_wiretargets : public QObject
{
	Q_OBJECT

	/// The fixture: one report going to the next folio and one coming
	/// from the previous, each beside a terminal to wire it to
	static QString fixture()
	{
		return QFINDTESTDATA("fixtures/chained_report_keys.qet");
	}

	/// The report of the fixture which goes to the next folio and the one
	/// which comes from the previous
	QPair<Element *, Element *> reports(QETProject &project)
	{
		Element *go = nullptr, *come = nullptr;
		for (Diagram *diagram : project.diagrams())
			for (Element *element : diagram->elements()) {
				if (element->linkType() == Element::NextReport) go = element;
				else if (element->linkType() == Element::PreviousReport)
					come = element;
			}
		return qMakePair(go, come);
	}

	/// Give @p element the label the reports are chained by
	static void setLabel(Element *element, const QString &label)
	{
		DiagramContext infos = element->elementInformations();
		infos.addValue(QStringLiteral("label"), label);
		element->setElementInformations(infos);
	}

	/// A terminal symbol of its own on @p diagram, named @p label
	static Element *terminal(Diagram *diagram, const QString &label,
							 const QPointF &pos = QPointF(100, 150))
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/terminal.elmt"))) {
			QDomDocument definition;
			if (!definition.setContent(QString(
					R"(<definition type="element" link_type="terminal" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test terminal</name></names>
<kindInformations><kindInformation name="type">generic</kindInformation><kindInformation name="function">generic</kindInformation></kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString())))
				return nullptr;
			if (!collection->addElementDefinition(QStringLiteral("import"), QStringLiteral("terminal"),
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/terminal.elmt"), diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
		return element;
	}

	/// A report of the fixture's own kind, linked to nothing and
	/// carrying no wire of its own
	static Element *deadReport(Diagram *diagram, const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/10_electric/10_allpole/"
											"100_folio_referencing/02going_arrow.elmt"),
							 diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

	/// A wire between the two pins
	static Conductor *wire(Terminal *one, Terminal *other)
	{
		Diagram *diagram = one->parentElement()->diagram();
		if (!diagram) return nullptr;
		auto *conductor = new Conductor(one, other);
		diagram->addItem(conductor);
		return conductor;
	}

	/// The wires of @p element's first pin, as (what the far end is
	/// called, what the wire is made of)
	static QVector<QPair<QString, QStringList>> wiresOf(Element *element)
	{
		auto *terminal_element = qobject_cast<TerminalElement *>(element);
		if (!terminal_element) return {};
		const auto real = terminal_element->realTerminal();
		return real ? real->wires() : QVector<QPair<QString, QStringList>>();
	}

  private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }

		//A wire which runs into a folio report is named by what it
		//reaches at the far side of the report, not by the report
	void aWireToAReportNamesWhatIsBeyondIt()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		const auto pair = reports(project);
		QVERIFY(pair.first && pair.second);

		Element *from = terminal(pair.first->diagram(), QStringLiteral("X1:1"));
		Element *to = terminal(pair.second->diagram(), QStringLiteral("12K1:A1"));
		QVERIFY(from && to);
		QVERIFY(wire(from->terminals().first(), pair.first->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), to->terminals().first()));

			//What chains the two reports: their label
		setLabel(pair.first, QStringLiteral("K1"));
		setLabel(pair.second, QStringLiteral("K1"));
		project.setChainedReportsKey(QETProject::ReportLinkKey::Label);
		project.setChainedReports(true);
		QTRY_VERIFY(!pair.first->isFree());

		const auto wires = wiresOf(from);
		QCOMPARE(wires.size(), 1);
		QCOMPARE(wires.first().first, QStringLiteral("12K1:A1"));
	}

		//A report which is linked to nothing says nothing to go on to:
		//the wire is named by the report itself, as it always was
	void anUnlinkedReportNamesItself()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		const auto pair = reports(project);
		QVERIFY(pair.first && pair.second);

		Element *from = terminal(pair.first->diagram(), QStringLiteral("X1:1"));
		Element *to = terminal(pair.second->diagram(), QStringLiteral("12K1:A1"));
		QVERIFY(from && to);
		QVERIFY(wire(from->terminals().first(), pair.first->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), to->terminals().first()));
		QVERIFY(pair.first->isFree());

		const auto wires = wiresOf(from);
		QCOMPARE(wires.size(), 1);
			//The name of the fixture's report pin: the report carries no
			//label of its own, so it is named by what it is
		QCOMPARE(wires.first().first, QStringLiteral("1"));
	}

		//One wire is named by one target: the first thing it meets past
		//the report, never the whole bus of devices hanging there
	void aWireToABusNamesOneTarget()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		const auto pair = reports(project);
		QVERIFY(pair.first && pair.second);

		Element *from = terminal(pair.first->diagram(), QStringLiteral("X1:1"));
		Element *one = terminal(pair.second->diagram(), QStringLiteral("12K1:A1"));
		Element *two = terminal(pair.second->diagram(), QStringLiteral("12K1:A2"));
		QVERIFY(from && one && two);
		QVERIFY(wire(from->terminals().first(), pair.first->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), one->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), two->terminals().first()));

		setLabel(pair.first, QStringLiteral("K1"));
		setLabel(pair.second, QStringLiteral("K1"));
		project.setChainedReportsKey(QETProject::ReportLinkKey::Label);
		project.setChainedReports(true);
		QTRY_VERIFY(!pair.first->isFree());

		const auto wires = wiresOf(from);
		QCOMPARE(wires.size(), 1);
		QCOMPARE(wires.first().first, QStringLiteral("12K1:A1"));
	}

		//A report with nothing beyond it is no destination: the wire is
		//named by the device it reaches past it, although the dead end
		//comes first in the file
	void aDeadEndReportDoesNotEndTheSearch()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		const auto pair = reports(project);
		QVERIFY(pair.first && pair.second);

		Element *from = terminal(pair.first->diagram(), QStringLiteral("X1:1"));
		Element *dead = deadReport(pair.second->diagram(), QPointF(300, 150));
		Element *to = terminal(pair.second->diagram(), QStringLiteral("12K1:A1"));
		QVERIFY(from && dead && to);
		QVERIFY(wire(from->terminals().first(), pair.first->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), dead->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), to->terminals().first()));
		QVERIFY(dead->isFree());

		setLabel(pair.first, QStringLiteral("K1"));
		setLabel(pair.second, QStringLiteral("K1"));
		project.setChainedReportsKey(QETProject::ReportLinkKey::Label);
		project.setChainedReports(true);
		QTRY_VERIFY(!pair.first->isFree());

		const auto wires = wiresOf(from);
		QCOMPARE(wires.size(), 1);
		QCOMPARE(wires.first().first, QStringLiteral("12K1:A1"));
	}

		//Which device names the wire is the first one in the drawing,
		//not the first wire in the file
	void theFirstDeviceInTheDrawingNamesTheWire()
	{
		QETProject project(fixture());
		QCOMPARE(project.state(), QETProject::Ok);
		const auto pair = reports(project);
		QVERIFY(pair.first && pair.second);

		Element *from = terminal(pair.first->diagram(), QStringLiteral("X1:1"));
		Element *low = terminal(pair.second->diagram(), QStringLiteral("12K1:A2"), QPointF(100, 300));
		Element *high = terminal(pair.second->diagram(), QStringLiteral("12K1:A1"), QPointF(100, 100));
		QVERIFY(from && low && high);
		QVERIFY(wire(from->terminals().first(), pair.first->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), low->terminals().first()));
		QVERIFY(wire(pair.second->terminals().first(), high->terminals().first()));

		setLabel(pair.first, QStringLiteral("K1"));
		setLabel(pair.second, QStringLiteral("K1"));
		project.setChainedReportsKey(QETProject::ReportLinkKey::Label);
		project.setChainedReports(true);
		QTRY_VERIFY(!pair.first->isFree());

		const auto wires = wiresOf(from);
		QCOMPARE(wires.size(), 1);
		QCOMPARE(wires.first().first, QStringLiteral("12K1:A1"));
	}
};

QET_APP_TEST_MAIN(tst_wiretargets)
#include "tst_wiretargets.moc"
