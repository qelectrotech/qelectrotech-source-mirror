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
#include "qetresult.h"
#include "titleblockproperties.h"
#include "undocommand/linkelementcommand.h"

#include <QDomDocument>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>

/**
	The check "PLC addresses used twice" (off until switched on): one
	address on several channels of the project's PLC cards.
*/
class tst_plcaddresstwice : public QObject
{
	Q_OBJECT

	using Kind = ProjectCheck::Kind;
	using Io = ElementData::PlcIO;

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

	static Io io(const QString &address, ElementData::PlcIOType type = ElementData::EntreeDigitale)
	{
		Io entry;
		entry.type = type;
		entry.address = address;
		return entry;
	}

	Element *card(Diagram *folio, const QString &label, const QVector<Io> &ios, QPointF at)
	{
		Element *card = symbol(folio, true, at);
		if (!card) return nullptr;
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		plc.ios = ios;
		data.setPlcMasterData(plc);
		card->setElementData(data);
		DiagramContext info = card->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		card->setElementInformations(info);
		return card;
	}

	static Diagram *folioOf(QETProject &project, const QString &plant)
	{
		Diagram *folio = project.addNewDiagram();
		TitleBlockProperties block = folio->border_and_titleblock.exportTitleBlock();
		block.plant = plant;
		folio->border_and_titleblock.importTitleBlock(block);
		return folio;
	}

	static QVector<ProjectCheck::Finding> findings(QETProject &project)
	{
		return ProjectCheck::run(&project, Kind::PlcAddressTwice).findings;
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
		QVERIFY(ProjectCheck::kinds().contains(Kind::PlcAddressTwice));
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::PlcAddressTwice));
		CheckSettings::setRuleEnabled(&project, Kind::PlcAddressTwice, true);
		QVERIFY(CheckSettings::ruleEnabled(&project, Kind::PlcAddressTwice));
	}

		/// On two cards, and twice on one card; shown at the channel
		/// symbol, at the card without one
	void theChannelsOfOneAddressAreListed()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *a1 = card(folio, QStringLiteral("-A1"),
						   {io(QStringLiteral("I0.0")), io(QStringLiteral("I0.1")), io(QString()), io(QString())}, {100, 100});
		Element *a2 = card(folio, QStringLiteral("-A2"),
						   {io(QStringLiteral("I1.0")), io(QStringLiteral("%i0.0 ")),
							io(QStringLiteral("I1.2")), io(QStringLiteral("I1.2"))}, {100, 400});
		Element *point = symbol(folio, false, {400, 100});
		QVERIFY(a1 && a2 && point);
		link(project, point, a1, 0);

		const auto found = findings(project);
		QCOMPARE(found.size(), 2);
		QStringList texts;
		QSet<QString> ids;
		for (const auto &finding : found) {
			texts << finding.text;
			ids << CheckSettings::findingId(Kind::PlcAddressTwice, finding);
			QCOMPARE(finding.places.size(), 2);
			for (const auto &place : finding.places) QVERIFY(place.canShow());
		}
		texts.sort();
		QCOMPARE(texts, QStringList({
			QStringLiteral("PLC address I0.0 is used several times: -A1, channel 1; -A2, channel 2"),
			QStringLiteral("PLC address I1.2 is used several times: -A2, channel 3; -A2, channel 4")}));
		QCOMPARE(ids.size(), 2);
		for (const auto &finding : found)
			if (finding.text.contains(QStringLiteral("I0.0"))) {
				QList<QGraphicsObject *> items;
				for (const auto &place : finding.places) items << place.item.data();
				QVERIFY(items.contains(point));
				QVERIFY(items.contains(a2));
			}
	}

		/// 1.0 of the inputs and 1.0 of the outputs are two addresses
	void anAddressWithNoLetterIsOfItsType()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(card(folio, QStringLiteral("-A1"), {io(QStringLiteral("1.0"))}, {100, 100}));
		QVERIFY(card(folio, QStringLiteral("-A2"),
					 {io(QStringLiteral("1.0"), ElementData::SortieDigitale)}, {100, 400}));
		QVERIFY(findings(project).isEmpty());
		QVERIFY(card(folio, QStringLiteral("-A3"), {io(QStringLiteral("1.0"))}, {500, 400}));
		QCOMPARE(findings(project).size(), 1);
			//With its letter it is one address, whatever the type
		QVERIFY(card(folio, QStringLiteral("-A4"), {io(QStringLiteral("Q2"))}, {700, 100}));
		QVERIFY(card(folio, QStringLiteral("-A5"),
					 {io(QStringLiteral("Q2"), ElementData::SortieDigitale)}, {700, 400}));
		QCOMPARE(findings(project).size(), 2);
	}

		/// "3" is the fourth channel of any card; "40001" is an address
	void aChannelNumberIsOfItsCard()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(card(folio, QStringLiteral("-A1"), {io(QStringLiteral("3")), io(QStringLiteral("4"))}, {100, 100}));
		QVERIFY(card(folio, QStringLiteral("-A2"), {io(QStringLiteral("3")), io(QStringLiteral("5"))}, {100, 400}));
		QVERIFY(findings(project).isEmpty());
		QVERIFY(card(folio, QStringLiteral("-A3"), {io(QStringLiteral("3")), io(QStringLiteral("3"))}, {500, 100}));
		QCOMPARE(findings(project).size(), 1);
		QVERIFY(findings(project).first().text.contains(QStringLiteral("-A3, channel 1; -A3, channel 2")));
		QVERIFY(card(folio, QStringLiteral("-A4"), {io(QStringLiteral("40001"))}, {700, 100}));
		QVERIFY(card(folio, QStringLiteral("-A5"), {io(QStringLiteral("40001"))}, {700, 400}));
		QCOMPARE(findings(project).size(), 2);
	}

		/// Not filled in yet: no address
	void anUnansweredAddressIsNone()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVector<Io> ios;
		for (const char *address : {"?", "?", "_", "_", "-", "-", "I0.?", "I0.?",
									"SPARE", "SPARE"})
			ios << io(QString::fromLatin1(address));
		QVERIFY(card(folio, QStringLiteral("-A1"), ios, {100, 100}));
		QVERIFY(findings(project).isEmpty());
	}

		/// An accepted finding is still accepted after saving
	void anAcceptedFindingIsKeptInTheFile()
	{
		QTemporaryDir dir;
		const QString file = dir.filePath(QStringLiteral("accepted.qet"));
		QString id;
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			QVERIFY(card(folio, QStringLiteral("-A1"), {io(QStringLiteral("1.0")), io(QStringLiteral("1.0"))}, {100, 100}));
			QCOMPARE(findings(project).size(), 1);
			id = CheckSettings::findingId(Kind::PlcAddressTwice, findings(project).first());
			CheckSettings::acceptFinding(&project, id, QStringLiteral("spare"));
			project.setFilePath(file);
			QVERIFY(project.write().isOk());
		}
		QETProject project(file);
		QCOMPARE(project.state(), QETProject::Ok);
		QCOMPARE(CheckSettings::acceptedFindings(&project).value(id), QStringLiteral("spare"));
		QCOMPARE(findings(project).size(), 1);
		QCOMPARE(CheckSettings::findingId(Kind::PlcAddressTwice, findings(project).first()), id);
	}

		/// A card drawn on two folios has its channels once
	void aCardDrawnTwiceIsOneCard()
	{
		QETProject project;
		QVERIFY(card(project.addNewDiagram(), QStringLiteral("-A1"), {io(QStringLiteral("I0.0"))}, {100, 100}));
		QVERIFY(card(project.addNewDiagram(), QStringLiteral("-A1"), {io(QStringLiteral("I0.0"))}, {100, 100}));
		QVERIFY(findings(project).isEmpty());
	}

		/// Accepted on two channels, then used on a third one
	void oneMoreChannelIsAnotherFinding()
	{
		QETProject project;
		Element *a1 = card(project.addNewDiagram(), QStringLiteral("-A1"),
						   {io(QStringLiteral("I1.2")), io(QStringLiteral("I1.2")), io(QString())}, {100, 100});
		QVERIFY(a1);
		const auto id = [&]() {
			return CheckSettings::findingId(Kind::PlcAddressTwice, findings(project).value(0));
		};
		const QString accepted = id();
		ElementData data = a1->elementData();
		auto plc = data.plcMasterData();
		plc.ios[2].address = QStringLiteral("I1.2");
		data.setPlcMasterData(plc);
		a1->setElementData(data);
		QCOMPARE(findings(project).size(), 1);
		QVERIFY(id() != accepted);
	}

		/// Accepted, then one of the cards is drawn once more
	void oneMoreDrawingIsTheSameFinding()
	{
		QETProject project;
		const QVector<Io> ios{io(QStringLiteral("I0.0"))};
		QVERIFY(card(project.addNewDiagram(), QStringLiteral("-A1"), ios, {100, 100}));
		QVERIFY(card(project.addNewDiagram(), QStringLiteral("-A2"), ios, {100, 100}));
		const auto id = [&]() {
			return CheckSettings::findingId(Kind::PlcAddressTwice, findings(project).value(0));
		};
		const QString accepted = id();
		QVERIFY(card(project.addNewDiagram(), QStringLiteral("-A1"), ios, {100, 100}));
		QCOMPARE(findings(project).size(), 1);
		QCOMPARE(id(), accepted);
		QVERIFY(card(project.addNewDiagram(), QStringLiteral("-A3"), ios, {100, 100}));
		QCOMPARE(findings(project).size(), 1);
		QVERIFY(id() != accepted);
	}

		/// Accepted on channel 1 of -A2, the address is given to its
		/// channel 2 instead, then to a card -a1 that is not -A1
	void anotherChannelIsAnotherFinding()
	{
		QETProject project;
		const auto option = CheckSettings::Option::DuplicatesCaseSensitive;
		const bool before = CheckSettings::value(&project, option);
		const auto back = qScopeGuard([&]() {CheckSettings::setValue(&project, option, before);});
		CheckSettings::setValue(&project, option, true);
		Diagram *folio = project.addNewDiagram();
		QVERIFY(card(folio, QStringLiteral("-A1"), {io(QStringLiteral("I0.0"))}, {100, 100}));
		Element *a2 = card(folio, QStringLiteral("-A2"),
						   {io(QStringLiteral("I0.0")), io(QStringLiteral("I0.1"))}, {100, 400});
		QVERIFY(a2);
		QSet<QString> ids;
		const auto look = [&]() {
			const auto found = findings(project);
			for (const auto &finding : found)
				ids << CheckSettings::findingId(Kind::PlcAddressTwice, finding);
			return found.size();
		};
		QCOMPARE(look(), 1);
		ElementData data = a2->elementData();
		auto plc = data.plcMasterData();
		std::swap(plc.ios[0], plc.ios[1]);
		data.setPlcMasterData(plc);
		a2->setElementData(data);
		QCOMPARE(look(), 1);
		QCOMPARE(ids.size(), 2);
		QVERIFY(card(folio, QStringLiteral("-a1"), {io(QStringLiteral("I0.0"))}, {500, 100}));
		QCOMPARE(look(), 1);
		QCOMPARE(ids.size(), 3);

			//From -A1 to the same channel of -a1
		QETProject other;
		CheckSettings::setValue(&other, option, true);
		Diagram *sheet = other.addNewDiagram();
		const QVector<Io> used{io(QStringLiteral("I0.0"))};
		const QVector<Io> unused{io(QStringLiteral("I0.7"))};
		Element *large = card(sheet, QStringLiteral("-A1"), used, {100, 100});
		Element *small = card(sheet, QStringLiteral("-a1"), unused, {100, 400});
		QVERIFY(large && small && card(sheet, QStringLiteral("-A2"), used, {500, 100}));
		const auto id = [&]() {
			return CheckSettings::findingId(Kind::PlcAddressTwice, findings(other).value(0));
		};
		const QString accepted = id();
		for (const auto &[changed, ios] : {std::make_pair(large, unused),
										   std::make_pair(small, used)}) {
			ElementData its = changed->elementData();
			auto rows = its.plcMasterData();
			rows.ios = ios;
			its.setPlcMasterData(rows);
			changed->setElementData(its);
		}
		QCOMPARE(findings(other).size(), 1);
		QVERIFY(id() != accepted);
	}

		/// A card drawn whole and in part, with the address on another row
		/// of each: the same finding whichever folio comes first
	void theOrderOfTheFoliosDoesNotMatter()
	{
		const QVector<Io> whole{io(QStringLiteral("I0.1")), io(QStringLiteral("I0.0"))};
		const QVector<Io> part{io(QStringLiteral("I0.0"))};
		QStringList ids;
		for (const bool whole_first : {true, false}) {
			QETProject project;
			Diagram *first = project.addNewDiagram();
			Diagram *second = project.addNewDiagram();
			QVERIFY(card(first, QStringLiteral("-A1"), whole_first ? whole : part, {100, 100}));
			QVERIFY(card(second, QStringLiteral("-A1"), whole_first ? part : whole, {100, 100}));
			QVERIFY(card(second, QStringLiteral("-A2"), part, {100, 400}));
			QCOMPARE(findings(project).size(), 1);
			ids << CheckSettings::findingId(Kind::PlcAddressTwice, findings(project).first());
		}
		QCOMPARE(ids.first(), ids.last());
	}

		/// -A1 and -a1 are one card, P1 and p1 one plant, unless the
		/// duplicate check compares with the letter case
	void letterCaseAsTheDuplicateCheck()
	{
		QETProject project;
		using Option = CheckSettings::Option;
		QHash<Option, bool> before;
		for (Option option : {Option::DuplicatesCaseSensitive, Option::DuplicatesSignalsByPlant})
			before.insert(option, CheckSettings::value(&project, option));
		const auto back = qScopeGuard([&]() {
			for (auto it = before.cbegin() ; it != before.cend() ; ++it)
				CheckSettings::setValue(&project, it.key(), it.value());
		});
		CheckSettings::setValue(&project, Option::DuplicatesCaseSensitive, false);
		CheckSettings::setValue(&project, Option::DuplicatesSignalsByPlant, false);
		Diagram *large = folioOf(project, QStringLiteral("P1"));
		Diagram *small = folioOf(project, QStringLiteral("p1"));
		const QVector<Io> first{io(QStringLiteral("I0.0"))};
		QVERIFY(card(large, QStringLiteral("-A1"), first, {100, 100}));
		QVERIFY(card(small, QStringLiteral("-a1"), first, {100, 100}));
		QVERIFY(findings(project).isEmpty());

		CheckSettings::setValue(&project, Option::DuplicatesSignalsByPlant, true);
		const QVector<Io> second{io(QStringLiteral("I0.5"))};
		QVERIFY(card(large, QStringLiteral("-A3"), second, {100, 400}));
		QVERIFY(card(small, QStringLiteral("-A4"), second, {100, 400}));
		QCOMPARE(findings(project).size(), 1);

		CheckSettings::setValue(&project, Option::DuplicatesCaseSensitive, true);
		QVERIFY(findings(project).isEmpty());
		CheckSettings::setValue(&project, Option::DuplicatesSignalsByPlant, false);
		QCOMPARE(findings(project).size(), 2);
	}

		/// Two cards still to be named are two cards
	void cardsWithNoLabelYetAreTwo()
	{
		for (const char *label : {"", "_", "-A?"}) {
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			QVERIFY(card(folio, QString::fromLatin1(label), {io(QStringLiteral("I0.0"))}, {100, 100}));
			QVERIFY(card(folio, QString::fromLatin1(label), {io(QStringLiteral("I0.0"))}, {100, 400}));
			QVERIFY2(findings(project).size() == 1, label);
		}
	}

		/// A second drawing with some of the channels shows the same ones;
		/// two halves with one address for two functions do not
	void aCardDrawnInParts()
	{
		const auto named = [](const char *address, const char *function) {
			Io entry = io(QString::fromLatin1(address));
			entry.functionText = QString::fromLatin1(function);
			return entry;
		};
		QETProject project;
		Diagram *first = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		QVERIFY(card(first, QStringLiteral("-A1"),
					 {named("I0.0", "Pump"), named("I0.1", "Fan"), named("I0.3", "Valve")}, {100, 100}));
		QVERIFY(card(second, QStringLiteral("-A1"), {named("I0.3", "Valve")}, {100, 100}));
		QVERIFY(card(second, QStringLiteral("-A1"), {io(QStringLiteral("I0.1"))}, {100, 400}));
		QVERIFY(findings(project).isEmpty());
		QVERIFY(card(second, QStringLiteral("-A1"), {named("I0.0", "Lamp")}, {500, 100}));
		QCOMPARE(findings(project).size(), 1);
		QVERIFY(findings(project).first().text.contains(QStringLiteral("I0.0")));
	}

		/// DI0 is the first input of any card, X10 an address
	void aNamedChannelIsOfItsCard()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(card(folio, QStringLiteral("-A1"), {io(QStringLiteral("DI0")), io(QStringLiteral("DO 1"))}, {100, 100}));
		QVERIFY(card(folio, QStringLiteral("-A2"), {io(QStringLiteral("DI0")), io(QStringLiteral("DO 1"))}, {100, 400}));
		QVERIFY(findings(project).isEmpty());
		QVERIFY(card(folio, QStringLiteral("-A3"), {io(QStringLiteral("DI0")), io(QStringLiteral("DI0"))}, {500, 100}));
		QCOMPARE(findings(project).size(), 1);
		QVERIFY(card(folio, QStringLiteral("-A4"), {io(QStringLiteral("X10"))}, {700, 100}));
		QVERIFY(card(folio, QStringLiteral("-A5"), {io(QStringLiteral("X10"))}, {700, 400}));
		QCOMPARE(findings(project).size(), 2);
	}

		/// "P1" and "=P1" are one plant, ==A1=P1 and ==A2=P1 are two
	void aPlantIsReadAsItIsShown()
	{
		QETProject project;
		const auto option = CheckSettings::Option::DuplicatesSignalsByPlant;
		const bool before = CheckSettings::value(&project, option);
		const auto back = qScopeGuard([&]() {CheckSettings::setValue(&project, option, before);});
		CheckSettings::setValue(&project, option, true);
		Diagram *folio = folioOf(project, QStringLiteral("P1"));
		QVERIFY(card(folio, QStringLiteral("-A1"), {io(QStringLiteral("I0.0"))}, {100, 100}));
		Element *other = card(folio, QStringLiteral("-A2"), {io(QStringLiteral("I0.0"))}, {100, 400});
		QVERIFY(other);
		DiagramContext info = other->elementInformations();
		info.addValue(QStringLiteral("plant"), QStringLiteral("=P1"));
		other->setElementInformations(info);
		QCOMPARE(findings(project).size(), 1);
			//Only spaces: the folio's plant
		info.addValue(QStringLiteral("plant"), QStringLiteral(" "));
		other->setElementInformations(info);
		QCOMPARE(findings(project).size(), 1);
		info.addValue(QStringLiteral("plant"), QStringLiteral("=P1"));
		info.addValue(QStringLiteral("higher_plant"), QStringLiteral("A2"));
		other->setElementInformations(info);
		QVERIFY(findings(project).isEmpty());
	}

		/// Two plants may use one address, when the project says so
	void eachPlantHasItsAddresses()
	{
		QETProject project;
		QVERIFY(card(folioOf(project, QStringLiteral("A")), QStringLiteral("-A1"), {io(QStringLiteral("I0.0"))}, {100, 100}));
		Diagram *b = folioOf(project, QStringLiteral("B"));
		QVERIFY(card(b, QStringLiteral("-A1"), {io(QStringLiteral("I0.0"))}, {100, 100}));
		const auto option = CheckSettings::Option::DuplicatesSignalsByPlant;
		const bool before = CheckSettings::value(&project, option);
		const auto back = qScopeGuard([&]() {CheckSettings::setValue(&project, option, before);});
		CheckSettings::setValue(&project, option, false);
		QCOMPARE(findings(project).size(), 1);
		CheckSettings::setValue(&project, option, true);
		QVERIFY(findings(project).isEmpty());
		QVERIFY(card(b, QStringLiteral("-A2"), {io(QStringLiteral("I0.0"))}, {100, 400}));
		QCOMPARE(findings(project).size(), 1);
	}
};

QET_APP_TEST_MAIN(tst_plcaddresstwice)
#include "tst_plcaddresstwice.moc"
