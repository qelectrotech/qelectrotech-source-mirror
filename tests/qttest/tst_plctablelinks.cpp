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
#include "properties/xrefproperties.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/crossrefitem.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "qetresult.h"
#include "undocommand/linkelementcommand.h"

#include <QDomDocument>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>

/**
	The table of a PLC card leads to the symbol of each channel: by a
	double click on the folio and by a link in an exported PDF. Both read
	CrossRefItem::hoveredContactsMap(), which has one cell for each channel
	linked, on its row, whatever happened to the card before (issue #2286).
*/
class tst_plctablelinks : public QObject
{
	Q_OBJECT

	static constexpr int CHANNELS = 3;

		/// A PLC card (master) or a channel (slave)
	static Element *symbol(Diagram *diagram, bool master, QPointF at,
						   const QString &more = QString())
	{
		const QString kind = master ? QStringLiteral("plc_card")
									: QStringLiteral("plc_point");
		const QString file = QStringLiteral("import/") + kind
							 + QStringLiteral(".elmt");
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(file)) {
			QDomDocument definition;
			definition.setContent(QString(
				R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations><kindInformation name="type">plc</kindInformation></kindInformations>
<description><line x1="-20" y1="-30" x2="20" y2="-30"/>
<terminal x="0" y="30" orientation="s" uuid="%4"/>%5</description></definition>)")
				.arg(master ? QStringLiteral("master") : QStringLiteral("slave"),
					 QUuid::createUuid().toString(), kind,
					 QUuid::createUuid().toString(), more));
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

	static void giveChannel(Element *point, Element *card, int channel)
	{
		auto *command = new LinkElementCommand(point);
		command->setLink(card);
		command->setGroupIndex(channel);
		card->diagram()->project()->undoStack()->push(command);
	}

		/// A card of CHANNELS + 1 inputs on the first folio, a point
		/// linked to each but the last one on the second. @p more: further
		/// parts of the card's symbol
	struct Linked
	{
		Element *card = nullptr;
		QList<Element *> points;
	};
	static Linked link(QETProject &project, const QString &more = QString())
	{
		Diagram *folio = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		Linked linked;
		linked.card = symbol(folio, true, {100, 100}, more);
		if (!linked.card) return {};
		ElementData data = linked.card->elementData();
		auto plc = data.plcMasterData();
		for (int i = 0 ; i <= CHANNELS ; ++i) {
			ElementData::PlcIO io;
			io.type = ElementData::EntreeDigitale;
			io.address = QStringLiteral("I0.%1").arg(i);
			plc.ios << io;
		}
		data.setPlcMasterData(plc);
		linked.card->setElementData(data);
		for (int i = 0 ; i < CHANNELS ; ++i) {
			Element *point = symbol(second, false, {200.0 + 100 * i, 300});
			if (!point) return {};
			giveChannel(point, linked.card, i);
			linked.points << point;
		}
		return linked;
	}

	static CrossRefItem *tableOf(Element *card)
	{
		for (QGraphicsItem *child : card->childItems())
			if (auto *table = dynamic_cast<CrossRefItem *>(child))
				return table;
		return nullptr;
	}

		/// The row each point's link stands on, -1 for a point which has
		/// no link or more than one
	static QList<int> rows(Element *card, const QList<Element *> &points)
	{
		QList<int> found;
		const auto plc = card->elementData().plcMasterData();
		const qreal header = plc.showHeaders ? plc.rowHeight + 2 : 0;
		CrossRefItem *table = tableOf(card);
		for (Element *point : points) {
			const QList<QRectF> cells = table
				? table->hoveredContactsMap().values(point) : QList<QRectF>();
			found << (cells.size() == 1
					  ? qRound((cells.first().top() - header) / plc.rowHeight)
					  : -1);
		}
		return found;
	}
	static int links(Element *card)
	{
		CrossRefItem *table = tableOf(card);
		return table ? int(table->hoveredContactsMap().size()) : -1;
	}

	template<typename Change>
	static void changeTable(Element *card, Change change)
	{
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		change(plc);
		data.setPlcMasterData(plc);
		card->setElementData(data);
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void oneForEachChannel()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		QCOMPARE(rows(linked.card, linked.points), QList<int>({0, 1, 2}));
		QCOMPARE(links(linked.card), CHANNELS);
	}

		/// Each step of a move lays the table out again
	void aMoveAddsNone()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		for (int x = 210 ; x <= 400 ; x += 10)
			linked.points.first()->setPos(x, 300);
		QCOMPARE(rows(linked.card, linked.points), QList<int>({0, 1, 2}));
		QCOMPARE(links(linked.card), CHANNELS);
	}

		/// A project opened makes each link before it knows its channel
	void afterOpening()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("plc.qet"));
		{
			QETProject project;
			const Linked linked = link(project);
			QVERIFY(linked.card);
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		again.loadFolios();
		Element *card = nullptr;
		QList<Element *> points;
		for (Element *element : again.diagrams().value(0)->elements())
			if (element->linkType() == Element::Master) card = element;
		QVERIFY(card);
		for (int i = 0 ; i < CHANNELS ; ++i)
			points << card->linkedSlaveForIo(i);
		QVERIFY(!points.contains(nullptr));
		QCOMPARE(rows(card, points), QList<int>({0, 1, 2}));
		QCOMPARE(links(card), CHANNELS);
		QVERIFY(!again.projectWasModified());
	}

	void theyFollowTheTable()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		changeTable(linked.card, [](auto &plc) {plc.rowHeight = 20;});
		QCOMPARE(rows(linked.card, linked.points), QList<int>({0, 1, 2}));
		changeTable(linked.card, [](auto &plc) {plc.showHeaders = false;});
		QCOMPARE(rows(linked.card, linked.points), QList<int>({0, 1, 2}));

			//The third entry starts a second block, beside the first
		changeTable(linked.card, [](auto &plc) {plc.breakPositions = {2};});
		QCOMPARE(rows(linked.card, linked.points), QList<int>({0, 1, 0}));

			//Without the column of the cross-references (4) no cell leads
			//anywhere
		changeTable(linked.card, [](auto &plc) {plc.colVisible[4] = false;});
		QCOMPARE(links(linked.card), 0);
		changeTable(linked.card, [](auto &plc) {plc.colVisible[4] = true;});
		QCOMPARE(links(linked.card), CHANNELS);
	}

	void anotherChannel()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		linked.card->setGroupIndexForElement(linked.points.first(), 3);
		QCOMPARE(rows(linked.card, linked.points), QList<int>({3, 1, 2}));
		QCOMPARE(links(linked.card), CHANNELS);
	}

	void unlinked()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		auto *command = new LinkElementCommand(linked.points.at(1));
		command->unlinkAll();
		project.undoStack()->push(command);
		QCOMPARE(rows(linked.card, linked.points), QList<int>({0, -1, 2}));
		QCOMPARE(links(linked.card), CHANNELS - 1);
	}

		/// A label drawn beside the card, with the cross-references of
		/// PLC masters set to stand under the label, has no second table
	void theLabelHasNone()
	{
		QETProject project;
		XRefProperties xrp = project.defaultXRefProperties(QStringLiteral("plc"));
		xrp.setSnapTo(XRefProperties::Label);
		project.setDefaultXRefProperties(QStringLiteral("plc"), xrp);
		const Linked linked = link(project);
		QVERIFY(linked.card);
		auto *label = new DynamicElementTextItem(linked.card);
		linked.card->addDynamicTextItem(label);
		label->setTextFrom(DynamicElementTextItem::ElementInfo);
		label->setInfoName(QStringLiteral("label"));
		linked.points.first()->setPos(200, 400);
		QCoreApplication::processEvents();

		int tables = 0;
		for (QGraphicsItem *item : linked.card->diagram()->items())
			if (dynamic_cast<CrossRefItem *>(item)) ++tables;
		QCOMPARE(tables, 1);
		QCOMPARE(rows(linked.card, linked.points), QList<int>({0, 1, 2}));
	}

		/// Nor does the setting hide the links in the card's table
	void theLabelSettingKeepsThem()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		const QString plc = QStringLiteral("plc");
		for (const auto snap : {XRefProperties::Label, XRefProperties::Bottom,
								XRefProperties::Label}) {
			XRefProperties xrp = project.defaultXRefProperties(plc);
			xrp.setSnapTo(snap);
			project.setDefaultXRefProperties(plc, xrp);
			QVERIFY(tableOf(linked.card)->isVisible());
			QCOMPARE(rows(linked.card, linked.points), QList<int>({0, 1, 2}));
		}
	}

		/// A symbol may show its table twice: each has the links
	void eachTableOfTheSymbol()
	{
		QETProject project;
		const Linked linked = link(project, QStringLiteral(
			R"(<plc_table x="10" y="20"/><plc_table x="10" y="220"/>)"));
		QVERIFY(linked.card);
		QCOMPARE(links(linked.card), 2 * CHANNELS);
		CrossRefItem *table = tableOf(linked.card);
		QCOMPARE(table->pos(), QPointF(10, 20));
		for (Element *point : linked.points) {
			auto cells = table->hoveredContactsMap().values(point);
			QCOMPARE(cells.size(), 2);
			if (cells.at(0).top() > cells.at(1).top()) cells.swapItemsAt(0, 1);
			QCOMPARE(cells.at(1), cells.at(0).translated(0, 200));
			QVERIFY(table->boundingRect().contains(cells.at(1)));
			QVERIFY(table->shape().contains(cells.at(1).center()));
		}
	}

		/// The symbol draws its table mirrored with itself
	void onAMirroredCard()
	{
		QETProject project;
		const Linked linked = link(project,
								   QStringLiteral(R"(<plc_table x="10" y="20"/>)"));
		QVERIFY(linked.card);
		CrossRefItem *table = tableOf(linked.card);
		const auto onTheRows = [&]() {
			for (Element *point : linked.points) {
				const QRectF cell = table->hoveredContactsMap().value(point);
				if (cell.isEmpty()
					|| table->mapRectToScene(cell)
						!= linked.card->mapRectToScene(cell.translated(10, 20)))
					return false;
			}
			return true;
		};
		QVERIFY(onTheRows());
		linked.card->setHorizontalMirror(true);
		QVERIFY(onTheRows());
			//Laid out again while mirrored
		changeTable(linked.card, [](auto &plc) {plc.rowHeight = 20;});
		QVERIFY(onTheRows());
		linked.card->setHorizontalMirror(false);
		QVERIFY(onTheRows());
	}
};

QET_APP_TEST_MAIN(tst_plctablelinks)
#include "tst_plctablelinks.moc"
