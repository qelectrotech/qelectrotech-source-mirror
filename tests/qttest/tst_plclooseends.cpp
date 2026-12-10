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
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "properties/elementdata.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "undocommand/linkelementcommand.h"

#include <QDomDocument>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>

/**
	IEC 61082-1, 7.4.7: the loose ends of the PLC cards. The check PLC
	channels (off until switched on) lists each entry of a card's I/O
	table no channel symbol is linked to, and each PLC channel symbol
	linked to no card.
*/
class tst_plclooseends : public QObject
{
	Q_OBJECT

	using Kind = ProjectCheck::Kind;

	Element *symbol(Diagram *diagram, bool master, QPointF at)
	{
		const QString kind = master ? QStringLiteral("plc_card") : QStringLiteral("plc_point");
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/") + kind + QStringLiteral(".elmt"))) {
			QDomDocument definition;
			definition.setContent(QString(
				R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations><kindInformation name="type">plc</kindInformation></kindInformations>
<description><line x1="-20" y1="-30" x2="20" y2="-30"/>
<terminal x="0" y="30" orientation="s" uuid="%4"/></description></definition>)")
				.arg(master ? QStringLiteral("master") : QStringLiteral("slave"),
					 QUuid::createUuid().toString(), kind, QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), kind,
												 definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/") + kind + QStringLiteral(".elmt"),
							 diagram->project()), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		return element;
	}

	static void setCard(Element *card, const QString &label, const QStringList &functions)
	{
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		plc.ios.clear();
		for (int i = 0 ; i < functions.size() ; ++i) {
			ElementData::PlcIO io;
			io.type = ElementData::EntreeDigitale;
			io.address = QStringLiteral("I0.%1").arg(i);
			io.functionText = functions.at(i);
			plc.ios << io;
		}
		data.setPlcMasterData(plc);
		card->setElementData(data);
		DiagramContext info = card->elementInformations();
		if (!label.isEmpty()) info.addValue(QStringLiteral("label"), label);
		card->setElementInformations(info);
	}

	static void link(QETProject &project, Element *point, Element *card, int entry)
	{
		auto *command = new LinkElementCommand(point);
		command->setLink(card);
		command->setGroupIndex(entry);
		project.undoStack()->push(command);
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void offUntilSwitchedOn()
	{
		QETProject project;
		project.addNewDiagram();
		QVERIFY(ProjectCheck::kinds().contains(Kind::PlcLooseEnds));
		QVERIFY(ProjectCheck::offByDefault(Kind::PlcLooseEnds));
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::PlcLooseEnds));
		project.setScale(QETProject::Scale::Mm);
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::PlcLooseEnds));
		CheckSettings::setRuleEnabled(&project, Kind::PlcLooseEnds, true);
		QVERIFY(CheckSettings::ruleEnabled(&project, Kind::PlcLooseEnds));
	}

		/// A card of three entries, the second linked; a point linked to
		/// nothing; a second card with every entry linked
	void looseEndsAreListed()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *card = symbol(folio, true, {100, 100});
		Element *linked = symbol(folio, false, {400, 100});
		Element *loose = symbol(folio, false, {400, 300});
		Element *full = symbol(folio, true, {100, 400});
		Element *full_point = symbol(folio, false, {600, 400});
		QVERIFY(card && linked && loose && full && full_point);
		setCard(card, QStringLiteral("-A1"),
				{QStringLiteral("PUMP RUNNING"), QStringLiteral("LEVEL HIGH"), QString()});
		setCard(full, QStringLiteral("-A2"), {QStringLiteral("FAN")});
		link(project, linked, card, 1);
		link(project, full_point, full, 0);
		DiagramContext info = loose->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("-B9"));
		loose->setElementInformations(info);

		const auto result = ProjectCheck::run(&project, Kind::PlcLooseEnds);
		QStringList texts;
		for (const auto &finding : result.findings) {
			QCOMPARE(finding.places.size(), 1);
			texts << finding.text;
		}
		texts.sort();
		QCOMPARE(texts, QStringList({
			QStringLiteral("-A1, entry 1 (I0.0 PUMP RUNNING): no channel symbol"),
			QStringLiteral("-A1, entry 3 (I0.2): no channel symbol"),
			QStringLiteral("-B9: PLC channel symbol linked to no card")}));

			// Each finding has an id of its own, so each can be accepted
		QSet<QString> ids;
		for (const auto &finding : result.findings)
			ids << CheckSettings::findingId(Kind::PlcLooseEnds, finding);
		QCOMPARE(ids.size(), result.findings.size());
	}

		/// A card with no label is named by its symbol's name
	void anUnlabelledCardIsNamed()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *card = symbol(folio, true, {100, 100});
		QVERIFY(card);
		setCard(card, QString(), {QStringLiteral("PUMP")});
		const auto result = ProjectCheck::run(&project, Kind::PlcLooseEnds);
		QCOMPARE(result.findings.size(), 1);
		QCOMPARE(result.findings.first().text,
				 QStringLiteral("plc_card, entry 1 (I0.0 PUMP): no channel symbol"));
	}

		/// An entry accepted as a spare stays accepted when a row is
		/// added above it: it is known by its address
	void anEntryIsKnownByItsAddress()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *card = symbol(folio, true, {100, 100});
		QVERIFY(card);
		setCard(card, QStringLiteral("-A1"), {QStringLiteral("SPARE")});
		const auto before = ProjectCheck::run(&project, Kind::PlcLooseEnds);
		QCOMPARE(before.findings.size(), 1);
		const QString id = CheckSettings::findingId(Kind::PlcLooseEnds, before.findings.first());

		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		ElementData::PlcIO added;
		added.type = ElementData::EntreeDigitale;
		added.address = QStringLiteral("I1.0");
		plc.ios.prepend(added);
		data.setPlcMasterData(plc);
		card->setElementData(data);

		QStringList ids;
		for (const auto &finding : ProjectCheck::run(&project, Kind::PlcLooseEnds).findings)
			ids << CheckSettings::findingId(Kind::PlcLooseEnds, finding);
		QCOMPARE(ids.size(), 2);
		QVERIFY(ids.contains(id));
	}

		/// Two entries of a card with the same address are two findings:
		/// accepting one does not accept the other
	void twoEntriesWithTheSameAddress()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *card = symbol(folio, true, {100, 100});
		QVERIFY(card);
		setCard(card, QStringLiteral("-A1"),
				{QStringLiteral("PUMP"), QStringLiteral("FAN")});
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		plc.ios[1].address = plc.ios[0].address;
		data.setPlcMasterData(plc);
		card->setElementData(data);
		const auto result = ProjectCheck::run(&project, Kind::PlcLooseEnds);
		QCOMPARE(result.findings.size(), 2);
		QVERIFY(CheckSettings::findingId(Kind::PlcLooseEnds, result.findings.at(0))
				!= CheckSettings::findingId(Kind::PlcLooseEnds, result.findings.at(1)));
	}

		/// An address that looks like a positional id does not collide with one
	void anAddressLikeAPositionalIdDoesNotCollide()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *card = symbol(folio, true, {100, 100});
		QVERIFY(card);
		setCard(card, QStringLiteral("-A1"),
				{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")});
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		plc.ios[0].address = QStringLiteral("A");
		plc.ios[1].address = QStringLiteral("A");
		plc.ios[2].address = QStringLiteral("A#1");
		data.setPlcMasterData(plc);
		card->setElementData(data);
		const auto result = ProjectCheck::run(&project, Kind::PlcLooseEnds);
		QCOMPARE(result.findings.size(), 3);
		QSet<QString> ids;
		for (const auto &finding : result.findings)
			ids << CheckSettings::findingId(Kind::PlcLooseEnds, finding);
		QCOMPARE(ids.size(), 3);
	}

		/// A % in a label stays as it is
	void aPercentInALabelStays()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *card = symbol(folio, true, {100, 100});
		QVERIFY(card);
		setCard(card, QStringLiteral("A%3"), {QStringLiteral("PUMP")});
		const auto result = ProjectCheck::run(&project, Kind::PlcLooseEnds);
		QCOMPARE(result.findings.size(), 1);
		QCOMPARE(result.findings.first().text,
				 QStringLiteral("A%3, entry 1 (I0.0 PUMP): no channel symbol"));
	}

		/// Linking the last loose ends leaves nothing
	void nothingWhenAllIsLinked()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *card = symbol(folio, true, {100, 100});
		Element *point = symbol(folio, false, {400, 100});
		QVERIFY(card && point);
		setCard(card, QStringLiteral("-A1"), {QStringLiteral("PUMP")});
		link(project, point, card, 0);
		QVERIFY(ProjectCheck::run(&project, Kind::PlcLooseEnds).findings.isEmpty());
	}
};

QET_APP_TEST_MAIN(tst_plclooseends)
#include "tst_plclooseends.moc"
