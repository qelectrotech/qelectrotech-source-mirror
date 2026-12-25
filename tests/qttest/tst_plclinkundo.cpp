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
#include "properties/elementdata.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/element.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "undocommand/linkelementcommand.h"

#include <QDomDocument>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>

/**
	Undo and redo of a link give each symbol the partner it had and its
	place there: the entry of a PLC card, or the contact group of a coil.
*/
class tst_plclinkundo : public QObject
{
	Q_OBJECT

	static Element *symbol(Diagram *diagram, bool master, bool plc, QPointF at)
	{
		const QString kind = QStringLiteral("%1_%2").arg(
			plc ? QStringLiteral("plc") : QStringLiteral("relay"),
			master ? QStringLiteral("master") : QStringLiteral("slave"));
		const QString file = QStringLiteral("import/") + kind
							 + QStringLiteral(".elmt");
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(file)) {
			QDomDocument definition;
			definition.setContent(QString(
				R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations><kindInformation name="type">%5</kindInformation></kindInformations>
<description><line x1="-20" y1="-30" x2="20" y2="-30"/>
<terminal x="0" y="30" orientation="s" uuid="%4"/></description></definition>)")
				.arg(master ? QStringLiteral("master") : QStringLiteral("slave"),
					 QUuid::createUuid().toString(), kind,
					 QUuid::createUuid().toString(),
					 plc ? QStringLiteral("plc")
						 : master ? QStringLiteral("coil")
								  : QStringLiteral("simple")));
			if (!collection->addElementDefinition(QStringLiteral("import"),
												  kind,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://") + file,
							 diagram->project()), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		return element;
	}

		/// A PLC card with the inputs I0.0 to I0.3
	static Element *card(Diagram *folio)
	{
		Element *card = symbol(folio, true, true, {100, 100});
		if (!card) return nullptr;
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		for (int i = 0 ; i < 4 ; ++i) {
			ElementData::PlcIO io;
			io.type = ElementData::EntreeDigitale;
			io.address = QStringLiteral("I0.%1").arg(i);
			plc.ios << io;
		}
		data.setPlcMasterData(plc);
		card->setElementData(data);
		return card;
	}

	static void push(Element *element, LinkElementCommand *command)
	{
		element->diagram()->project()->undoStack()->push(command);
	}
	static void link(Element *point, Element *master, int entry)
	{
		auto *command = new LinkElementCommand(point);
		command->setLink(master);
		command->setGroupIndex(entry);
		push(point, command);
	}
		/// @p entry is what the PLC tab says, -1 as the other ways do
	static void unlink(Element *element, int entry = -1)
	{
		auto *command = new LinkElementCommand(element);
		if (entry >= 0) command->setGroupIndex(entry);
		command->unlinkAll();
		push(element, command);
	}

		/// The entry @p point stands for and the address it shows
	static QString at(Element *master, Element *point)
	{
		if (!master->linkedElements().contains(point)
			|| !point->linkedElements().contains(master))
			return QStringLiteral("free");
		return QStringLiteral("%1 %2").arg(
			QString::number(master->groupIndexForElement(point)),
			point->elementInformations()
				.value(QETInformation::ELMT_PLC_ADDRESS).toString());
	}

		/// The contact group @p project saves for @p contact on @p coil
	static QString savedGroup(QETProject *project, Element *coil,
							  Element *contact)
	{
		const QDomNodeList links = project->toXml()
			.elementsByTagName(QStringLiteral("link_uuid"));
		for (int i = 0 ; i < links.size() ; ++i) {
			const QDomElement link = links.at(i).toElement();
			const QDomElement symbol = link.parentNode().parentNode()
				.toElement();
			if (symbol.attribute(QStringLiteral("uuid"))
					== coil->uuid().toString()
				&& link.attribute(QStringLiteral("uuid"))
					== contact->uuid().toString())
				return link.attribute(QStringLiteral("group_index"));
		}
		return QStringLiteral("no link");
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void unlinkedFromThePoint_data()
	{
		QTest::addColumn<int>("said");
		QTest::newRow("PLC tab") << 2;
		QTest::newRow("script") << -1;
	}
	void unlinkedFromThePoint()
	{
		QFETCH(int, said);
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *plc = card(folio);
		Element *point = symbol(folio, false, true, {300, 300});
		QVERIFY(plc && point);
		link(point, plc, 2);
		QCOMPARE(at(plc, point), QStringLiteral("2 I0.2"));
		project.undoStack()->clear();

		unlink(point, said);
		QCOMPARE(at(plc, point), QStringLiteral("free"));
		for (int turn = 0 ; turn < 2 ; ++turn) {
			project.undoStack()->undo();
			QCOMPARE(at(plc, point), QStringLiteral("2 I0.2"));
			project.undoStack()->redo();
			QCOMPARE(at(plc, point), QStringLiteral("free"));
		}
	}

		//Linking and unlinking stay two steps
	void linkedAndUnlinked()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *plc = card(folio);
		Element *point = symbol(folio, false, true, {300, 300});
		QVERIFY(plc && point);
		link(point, plc, 1);
		unlink(point);
		project.undoStack()->undo();
		QCOMPARE(at(plc, point), QStringLiteral("1 I0.1"));
		project.undoStack()->undo();
		QCOMPARE(at(plc, point), QStringLiteral("free"));
		project.undoStack()->redo();
		QCOMPARE(at(plc, point), QStringLiteral("1 I0.1"));
	}

		//Unlinked and linked to another entry: one step, with its own entry
		//each way
	void movedToAnotherEntry()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *plc = card(folio);
		Element *point = symbol(folio, false, true, {300, 300});
		QVERIFY(plc && point);
		link(point, plc, 0);
		project.undoStack()->clear();
		unlink(point, 0);
		link(point, plc, 3);
		QCOMPARE(at(plc, point), QStringLiteral("3 I0.3"));
		while (project.undoStack()->canUndo()) project.undoStack()->undo();
		QCOMPARE(at(plc, point), QStringLiteral("0 I0.0"));
		while (project.undoStack()->canRedo()) project.undoStack()->redo();
		QCOMPARE(at(plc, point), QStringLiteral("3 I0.3"));
	}

	void unlinkedFromTheCard()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *plc = card(folio);
		Element *first = symbol(folio, false, true, {300, 300});
		Element *second = symbol(folio, false, true, {400, 300});
		QVERIFY(plc && first && second);
		link(first, plc, 3);
		link(second, plc, 1);
		project.undoStack()->clear();

		unlink(plc);
		QCOMPARE(at(plc, first), QStringLiteral("free"));
		QCOMPARE(at(plc, second), QStringLiteral("free"));
		project.undoStack()->undo();
		QCOMPARE(at(plc, first), QStringLiteral("3 I0.3"));
		QCOMPARE(at(plc, second), QStringLiteral("1 I0.1"));
	}

		//Two contacts linked one after the other from the coil are one
		//step: redo gives both their contact group
	void contactsLinkedFromTheCoil()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *coil = symbol(folio, true, false, {100, 100});
		Element *first = symbol(folio, false, false, {300, 300});
		Element *second = symbol(folio, false, false, {400, 300});
		QVERIFY(coil && first && second);

		auto *command = new LinkElementCommand(coil);
		command->setLink(first);
		command->setGroupIndices({{first, 1}});
		push(coil, command);
		command = new LinkElementCommand(coil);
		command->setLink(QList<Element *>{first, second});
		command->setGroupIndices({{second, 0}});
		push(coil, command);
		QCOMPARE(coil->groupIndexForElement(first), 1);
		QCOMPARE(coil->groupIndexForElement(second), 0);

		while (project.undoStack()->canUndo()) project.undoStack()->undo();
		QVERIFY(coil->isFree());
		while (project.undoStack()->canRedo()) project.undoStack()->redo();
		QCOMPARE(coil->groupIndexForElement(first), 1);
		QCOMPARE(coil->groupIndexForElement(second), 0);
	}

		//The label of a contact is its own, not the coil's: no step on the
		//link takes it away
	void aContactKeepsItsLabel()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *coil = symbol(folio, true, false, {100, 100});
		Element *contact = symbol(folio, false, false, {300, 300});
		QVERIFY(coil && contact);
		DiagramContext info = contact->elementInformations();
		info.addValue(QETInformation::ELMT_LABEL, QStringLiteral("K9"));
		contact->setElementInformations(info);
		const auto label = [contact]() {
			return contact->elementInformations()
				.value(QETInformation::ELMT_LABEL).toString();
		};

		link(contact, coil, 0);
		project.undoStack()->undo();
		QCOMPARE(label(), QStringLiteral("K9"));
		project.undoStack()->redo();
		project.undoStack()->clear();

			//To another contact group and back
		unlink(contact);
		link(contact, coil, 1);
		while (project.undoStack()->canUndo()) project.undoStack()->undo();
		QCOMPARE(coil->groupIndexForElement(contact), 0);
		QCOMPARE(label(), QStringLiteral("K9"));
	}

		//The terminals of the other entry do not stay behind
	void terminalsOfTheEntry()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *plc = card(folio);
		Element *point = symbol(folio, false, true, {300, 300});
		QVERIFY(plc && point);
		ElementData data = plc->elementData();
		auto entries = data.plcMasterData();
		entries.ios[0].terminalCount = 2;
		entries.ios[0].terminals = QStringList{"a1", "a2"};
		entries.ios[1].terminalCount = 4;
		entries.ios[1].terminals = QStringList{"b1", "b2", "b3", "b4"};
		data.setPlcMasterData(entries);
		plc->setElementData(data);
		const auto terminals = [point]() {
			QStringList names;
			for (const QString &key : {QETInformation::ELMT_PLC_T1,
									   QETInformation::ELMT_PLC_T2,
									   QETInformation::ELMT_PLC_T3,
									   QETInformation::ELMT_PLC_T4})
				names << point->elementInformations().value(key).toString();
			return names.join(QLatin1Char('|'));
		};

		link(point, plc, 0);
		project.undoStack()->undo();
		QCOMPARE(terminals(), QStringLiteral("|||"));
		project.undoStack()->redo();
		QCOMPARE(terminals(), QStringLiteral("a1|a2||"));
		project.undoStack()->clear();
		unlink(point, 0);
		link(point, plc, 1);
		QCOMPARE(terminals(), QStringLiteral("b1|b2|b3|b4"));
		while (project.undoStack()->canUndo()) project.undoStack()->undo();
		QCOMPARE(terminals(), QStringLiteral("a1|a2||"));
	}

		//What is saved after an undo is what the drawing has
	void theGroupIsSaved()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *coil = symbol(folio, true, false, {100, 100});
		Element *contact = symbol(folio, false, false, {300, 300});
		QVERIFY(coil && contact);
		link(contact, coil, 0);
		project.undoStack()->clear();
		unlink(contact);
		link(contact, coil, 1);
		QCOMPARE(savedGroup(&project, coil, contact), QStringLiteral("1"));
		while (project.undoStack()->canUndo()) project.undoStack()->undo();
		QCOMPARE(coil->groupIndexForElement(contact), 0);
		QCOMPARE(savedGroup(&project, coil, contact), QStringLiteral("0"));
		while (project.undoStack()->canRedo()) project.undoStack()->redo();
		QCOMPARE(savedGroup(&project, coil, contact), QStringLiteral("1"));
			//Moved while it stays linked, as a script does
		link(contact, coil, 0);
		QCOMPARE(savedGroup(&project, coil, contact), QStringLiteral("0"));
	}

		//Linked again without an entry: redo gives it none either
	void linkedAgainWithoutAnEntry()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *plc = card(folio);
		Element *point = symbol(folio, false, true, {300, 300});
		QVERIFY(plc && point);
		link(point, plc, 3);
		project.undoStack()->clear();
		unlink(point);
		link(point, plc, -1);
		QCOMPARE(at(plc, point), QStringLiteral("-1 "));
		for (int turn = 0 ; turn < 2 ; ++turn) {
			while (project.undoStack()->canUndo()) project.undoStack()->undo();
			QCOMPARE(at(plc, point), QStringLiteral("3 I0.3"));
			while (project.undoStack()->canRedo()) project.undoStack()->redo();
			QCOMPARE(at(plc, point), QStringLiteral("-1 "));
		}
	}
};

QET_APP_TEST_MAIN(tst_plclinkundo)
#include "tst_plclinkundo.moc"
