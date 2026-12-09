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
#include "diagramevent/diagrameventaddelement.h"
#include "factory/elementfactory.h"
#include "plc/plcchannelplacement.h"
#include "properties/elementdata.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "ui/plcchanneldialog.h"
#include "undocommand/linkelementcommand.h"

#include <QApplication>
#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTreeWidget>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>

/**
	IEC 61082-1, 7.4.7: Project > Place a PLC channel... places the
	channel symbol of a free entry of a PLC card where the user clicks,
	linked to the entry in the same undo step, and then the next free
	entry of the card.
*/
class tst_plcchannelplacement : public QObject
{
	Q_OBJECT

		/// A PLC card (master), a PLC point (slave) or a coil (master)
	static bool define(QETProject &project, const QString &name,
					   const QString &link_type, const QString &type)
	{
		auto *collection = project.embeddedElementCollection();
		if (collection->exist(QStringLiteral("import/%1.elmt").arg(name))) return true;
		QDomDocument definition;
		definition.setContent(QString(
			R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations><kindInformation name="type">%4</kindInformation></kindInformations>
<description><rect x="-10" y="-10" width="20" height="20"/>
<terminal x="0" y="-30" orientation="n" uuid="%5"/></description></definition>)")
			.arg(link_type, QUuid::createUuid().toString(), name, type,
				 QUuid::createUuid().toString()));
		return collection->addElementDefinition(QStringLiteral("import"), name,
												definition.documentElement());
	}

	static ElementsLocation location(QETProject &project, const QString &name)
	{
		return ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), &project);
	}

	static Element *place(Diagram *diagram, const QString &name, QPointF at)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			location(*diagram->project(), name), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		return element;
	}

		/// A card -A1 of three digital inputs on @p diagram
	Element *card(QETProject &project, Diagram *diagram)
	{
		if (!define(project, QStringLiteral("card"), QStringLiteral("master"), QStringLiteral("plc"))
			|| !define(project, QStringLiteral("point"), QStringLiteral("slave"), QStringLiteral("plc")))
			return nullptr;
		Element *card = place(diagram, QStringLiteral("card"), {100, 100});
		if (!card) return nullptr;
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		for (int i = 0 ; i < 3 ; ++i) {
			ElementData::PlcIO io;
			io.type = ElementData::EntreeDigitale;
			io.address = QStringLiteral("I0.%1").arg(i);
			io.functionText = QStringLiteral("F%1").arg(i + 1);
			plc.ios << io;
		}
		data.setPlcMasterData(plc);
		card->setElementData(data);
		DiagramContext info = card->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("-A1"));
		card->setElementInformations(info);
		return card;
	}

	static void click(Diagram *diagram, QPointF at)
	{
		auto *placing = qobject_cast<DiagramEventAddElement *>(diagram->eventInterface());
		QVERIFY(placing);
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setScenePos(at);
		placing->mouseReleaseEvent(&release);
	}

	static void rightClick(Diagram *diagram)
	{
		auto *placing = qobject_cast<DiagramEventAddElement *>(diagram->eventInterface());
		QVERIFY(placing);
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::RightButton);
		placing->mouseReleaseEvent(&release);
	}

		/// The next entry follows after the double click time
	static void waitForNext()
	{
		QTest::qWait(QApplication::doubleClickInterval() + 100);
	}

	static Element *slaveAt(Element *card, int index)
	{
		return card->linkedSlaveForIo(index);
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void freeEntriesAndSymbols()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		QVERIFY(define(project, QStringLiteral("coil"), QStringLiteral("master"), QStringLiteral("coil")));
		QCOMPARE(PlcChannelPlacement::freeEntries(a1), QList<int>({0, 1, 2}));
		const auto cards = PlcChannelPlacement::cardsWithFreeEntries(&project);
		QCOMPARE(cards.size(), 1);
		QCOMPARE(cards.first().first, a1);
		QCOMPARE(cards.first().second, QList<int>({0, 1, 2}));
		QVERIFY(PlcChannelPlacement::isChannelSymbol(location(project, QStringLiteral("point"))));
		QVERIFY(!PlcChannelPlacement::isChannelSymbol(location(project, QStringLiteral("coil"))));
		QVERIFY(!PlcChannelPlacement::isChannelSymbol(location(project, QStringLiteral("card"))));
	}

		/// Dropped where clicked, linked to the entry, in one undo step
	void placedAndLinked()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		DiagramEventAddElement *placing = PlcChannelPlacement::begin(
			a1, 1, location(project, QStringLiteral("point")), second, {300, 300});
		QVERIFY(placing);
		second->setEventInterface(placing);
		click(second, {300, 300});
		Element *channel = slaveAt(a1, 1);
		QVERIFY(channel);
		QCOMPARE(channel->diagram(), second);
		QCOMPARE(channel->elementInformations().value(QStringLiteral("plc_address")).toString(),
				 QStringLiteral("I0.1"));
		QCOMPARE(PlcChannelPlacement::freeEntries(a1), QList<int>({0, 2}));
			// Taken: it cannot be placed again
		QVERIFY(!PlcChannelPlacement::begin(a1, 1, location(project, QStringLiteral("point")),
											second, {300, 300}));

		second->undoStack().undo();
		QVERIFY(!slaveAt(a1, 1));
		QVERIFY(!second->elements().contains(channel));
		second->undoStack().redo();
		QCOMPARE(slaveAt(a1, 1), channel);
	}

		/// One after the other: the next free entry follows, until the
		/// user gives up
	void oneAfterTheOther()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		QHash<int, ElementsLocation> symbols{
			{int(ElementData::EntreeDigitale), location(project, QStringLiteral("point"))}};
		auto *sequence = new PlcChannelSequence(a1, 0, symbols, diagram, {300, 300}, true);
		QSignalSpy finished(sequence, &PlcChannelSequence::finished);
		QVERIFY(sequence->start());
		click(diagram, {300, 300});
		QCoreApplication::processEvents();
		QVERIFY(slaveAt(a1, 0));
			// Not straight away: a second click there is no double click
		QCOMPARE(diagram->eventInterface(), nullptr);
		waitForNext();
		click(diagram, {400, 300});
		QCoreApplication::processEvents();
		QVERIFY(slaveAt(a1, 1));
		waitForNext();
		rightClick(diagram);
		QCoreApplication::processEvents();
		QCOMPARE(finished.count(), 1);
		QCOMPARE(finished.first().at(0).toInt(), 2);
			// Given up, not run out: nothing is said to be left out
		QCOMPARE(finished.first().at(1).toInt(), 0);
		QVERIFY(!slaveAt(a1, 2));
		QCOMPARE(diagram->eventInterface(), nullptr);
	}

		/// Without going on, one channel only
	void oneOnly()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		QHash<int, ElementsLocation> symbols{
			{int(ElementData::EntreeDigitale), location(project, QStringLiteral("point"))}};
		auto *sequence = new PlcChannelSequence(a1, 2, symbols, diagram, {300, 300}, false);
		QSignalSpy finished(sequence, &PlcChannelSequence::finished);
		QVERIFY(sequence->start());
		click(diagram, {300, 300});
		QCoreApplication::processEvents();
		QVERIFY(slaveAt(a1, 2));
		QCOMPARE(finished.count(), 1);
		QCOMPARE(finished.first().at(0).toInt(), 1);
		QCOMPARE(finished.first().at(1).toInt(), 0);
	}

		/// A card of inputs and outputs: going on takes each type's
		/// symbol; an entry with none is left, and said
	void mixedTypes()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		ElementData data = a1->elementData();
		auto plc = data.plcMasterData();
		plc.ios[1].type = ElementData::SortieDigitale;
		plc.ios[2].type = ElementData::EntreeAnalogique;
		data.setPlcMasterData(plc);
		a1->setElementData(data);
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		const ElementsLocation point = location(project, QStringLiteral("point"));
		QHash<int, ElementsLocation> symbols{
			{int(ElementData::EntreeDigitale), point},
			{int(ElementData::SortieDigitale), point}};
		auto *sequence = new PlcChannelSequence(a1, 0, symbols, diagram, {300, 300}, true);
		QSignalSpy finished(sequence, &PlcChannelSequence::finished);
		QVERIFY(sequence->start());
		click(diagram, {300, 300});
		QCoreApplication::processEvents();
		waitForNext();
		QVERIFY(diagram->eventInterface());
		click(diagram, {400, 300});
		QCoreApplication::processEvents();
		QVERIFY(slaveAt(a1, 0) && slaveAt(a1, 1));
			// The analogue entry has no symbol: the sequence ends, and says so
		waitForNext();
		QCOMPARE(finished.count(), 1);
		QCOMPARE(finished.first().at(0).toInt(), 2);
		QCOMPARE(finished.first().at(1).toInt(), 1);
		QVERIFY(!slaveAt(a1, 2));
	}

		/// Another tool takes the folio: the sequence ends with it
	void anotherToolEndsIt()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		QHash<int, ElementsLocation> symbols{
			{int(ElementData::EntreeDigitale), location(project, QStringLiteral("point"))}};
		QPointer<PlcChannelSequence> sequence =
				new PlcChannelSequence(a1, 0, symbols, diagram, {300, 300}, true);
		QSignalSpy finished(sequence.data(), &PlcChannelSequence::finished);
		QVERIFY(sequence->start());
		diagram->clearEventInterface();
		QCoreApplication::processEvents();
		QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
		QCOMPARE(finished.count(), 1);
		QCOMPARE(finished.first().at(0).toInt(), 0);
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QVERIFY(!sequence);
	}

		/// A tool the hand took while the next channel waited is not
		/// taken from it
	void toolTakenWhileWaiting()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		const ElementsLocation point = location(project, QStringLiteral("point"));
		QHash<int, ElementsLocation> symbols{
			{int(ElementData::EntreeDigitale), point}};
		auto *sequence = new PlcChannelSequence(a1, 0, symbols, diagram, {300, 300}, true);
		QSignalSpy finished(sequence, &PlcChannelSequence::finished);
		QVERIFY(sequence->start());
		click(diagram, {300, 300});
		QCoreApplication::processEvents();
		QVERIFY(slaveAt(a1, 0));
			// Another tool, started while the next channel waits
		auto *other = PlcChannelPlacement::begin(a1, 2, point, diagram, {500, 300}, nullptr);
		QVERIFY(other);
		diagram->setEventInterface(other);
		waitForNext();
		QVERIFY(diagram->eventInterface() == other);
		QVERIFY(!slaveAt(a1, 1));
		QCOMPARE(finished.count(), 1);
		QCOMPARE(finished.first().at(0).toInt(), 1);
	}

		/// The dialog lists the free entries; without a channel symbol
		/// in the collection it asks for one before placing
	void theDialog()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *a1 = card(project, diagram);
		QVERIFY(a1);
		PlcChannelDialog dialog(&project);
		auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("plcEntries"));
		QVERIFY(tree);
		QCOMPARE(tree->topLevelItemCount(), 1);
		QCOMPARE(tree->topLevelItem(0)->childCount(), 3);
		QCOMPARE(tree->topLevelItem(0)->text(0), QStringLiteral("-A1 (folio 1)"));
		QCOMPARE(tree->currentItem(), tree->topLevelItem(0)->child(0));
		if (!PlcChannelPlacement::librarySymbol(ElementData::EntreeDigitale).exist()) {
			dialog.findChild<QPushButton *>(QStringLiteral("plcPlace"))->click();
			QCOMPARE(dialog.result(), int(QDialog::Rejected));
			QVERIFY(!dialog.card());
		}
	}
};

QET_APP_TEST_MAIN(tst_plcchannelplacement)
#include "tst_plcchannelplacement.moc"
