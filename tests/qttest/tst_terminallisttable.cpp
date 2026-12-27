/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "bridge/bridge.h"
#include "cable/cable.h"
#include "conductorproperties.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "factory/propertieseditorfactory.h"
#include "factory/qetgraphicstablefactory.h"
#include "factory/ui/addtabledialog.h"
#include "PropertiesEditor/propertieseditorwidget.h"
#include "properties/elementdata.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetresult.h"
#include "terminallist/terminallistmodel.h"
#include "terminallist/terminallistrows.h"
#include "terminallist/terminalquerywidget.h"
#include "utils/qetutils.h"
#include <qetapp.h>
#include <utils/qetsettings.h>

#include <QComboBox>
#include <QDomDocument>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QStandardItemModel>
#include <QtTest>

/**
	The terminal list as a table on a folio (#a list of every terminal
	of every strip): its rows read the strips the way the terminal strip
	manages them, the table follows the project while a terminal is
	edited, its pages break at the strips, it survives a save and an
	open, and the CSV export writes the columns it is asked for.
*/
class tst_terminallisttable : public QObject
{
	Q_OBJECT

	int m_position = 0;

	Element *terminal(Diagram *diagram, const QString &label)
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
		const int position = m_position++;
		element->setPos(100 + 80 * (position % 8), 150 + 100 * (position / 8));
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
		return element;
	}

		/// A strip of @p count terminals named @p name, every terminal
		/// drawn on @p folio, or nullptr when one of them refused
	TerminalStrip *stripOf(QETProject &project, Diagram *folio,
							const QString &name, int count)
	{
		TerminalStrip *strip = project.newTerminalStrip(
					QString(), QString(), name);
		if (!strip) {
			return nullptr;
		}
		for (int i = 0 ; i < count ; ++i)
		{
			Element *element = terminal(
						folio, QStringLiteral("%1:%2").arg(name).arg(i + 1));
			if (!element || !strip->addTerminal(element)) {
				return nullptr;
			}
		}
		return strip;
	}

	static void setLabel(Element *element, const QString &label)
	{
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
	}

	static QetGraphicsTableItem *table(Diagram *diagram)
	{
		for (QGraphicsItem *item : diagram->items())
			if (auto *t = qgraphicsitem_cast<QetGraphicsTableItem *>(item))
				return t;
		return nullptr;
	}

		/// The widget of a fresh dialog: every column to choose from
		/// on the left, nothing chosen yet -- the way the other lists
		/// open, and what a person then fills in
	static TerminalQueryWidget *freshWidget()
	{
		auto *widget = new TerminalQueryWidget();
		Q_ASSERT(widget->selectedKeys().isEmpty());
		return widget;
	}

		/// The terminal list table on @p folio, made the way the menu
		/// makes it after every column was chosen: the table fitted to
		/// the sheet and continued on new sheets when the list does
		/// not fit
	static QetGraphicsTableItem *addList(Diagram *folio, bool newFolios)
	{
		auto *widget = freshWidget();
		widget->setFields(TerminalList::defaultKeys());
		AddTableDialog dialog(widget);
		dialog.setTableName(QStringLiteral("terminal list"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(newFolios);
		QetGraphicsTableFactory::create(folio, &dialog);
		return table(folio);
	}

		/// The same, with nothing chosen in the dialog: what a table
		/// looks like when it is placed without picking a column
	static QetGraphicsTableItem *addListWithoutChoosing(Diagram *folio)
	{
		AddTableDialog dialog(freshWidget());
		dialog.setTableName(QStringLiteral("terminal list"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(false);
		QetGraphicsTableFactory::create(folio, &dialog);
		return table(folio);
	}

	static QStringList column(const QAbstractItemModel *model, int col)
	{
		QStringList list;
		for (int r = 0 ; r < model->rowCount() ; ++r)
			list << model->index(r, col).data().toString();
		return list;
	}

private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }
	void init() { m_position = 0; }

		//The article number and the EAN (#2145) are offered, and left out
		//of a list and an export nobody chose them for
	void theArticleNumberAndTheEanAreChosenByHand()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *x1 = terminal(folio, QStringLiteral("X1:1"));
		QVERIFY(x1);
		auto info = x1->elementInformations();
		info.addValue(QETInformation::ELMT_DESIGNATION, QStringLiteral("100234"));
		info.addValue(QETInformation::ELMT_EAN, QStringLiteral("4006381333931"));
		x1->setElementInformations(info);
		const QStringList keys{QETInformation::ELMT_DESIGNATION, QETInformation::ELMT_EAN};
		QCOMPARE(TerminalList::toCsv(&project, keys, true, false).trimmed(),
				 QByteArray("\xEF\xBB\xBF\"Article number\";\"GTIN / EAN\"\n"
							"\"100234\";\"4006381333931\""));
		for (const QString &key : keys)
			QVERIFY(!TerminalList::defaultKeys().contains(key));
		QVERIFY(!TerminalList::toCsv(&project, QStringList(), true, false).contains("4006381333931"));
	}

		//The rows read the terminal symbols themselves: one row per
		//terminal, its label split into the strip it names and its
		//number in it, its address on the sheet, its cable with its
		//core, its manufacturer's details and the bridge over it
	void rowsReadTheTerminalSymbols()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *x1 = terminal(folio, QStringLiteral("X1:1"));
		Element *x2 = terminal(folio, QStringLiteral("X1:2"));
		QVERIFY(x1 && x2);
		TerminalStrip *strip = project.newTerminalStrip(
					QString(), QString(), QStringLiteral("X1"));
		QVERIFY(strip->addTerminal(x1));
		QVERIFY(strip->addTerminal(x2));

			//What the Terminal page of the symbol stores: the colour
			//and the manufacturer of this terminal
		auto info = x1->elementInformations();
		info.addValue(QStringLiteral("terminal_color"),
					  QStringLiteral("#303030"));
		info.addValue(QETInformation::ELMT_MANUFACTURER,
					  QStringLiteral("Maker A"));
		x1->setElementInformations(info);

			//A cable wired to the terminal, on the first core of it
		auto *cable = new Cable(&project);
		cable->setDesignation(QStringLiteral("15W1"));
		cable->setType(QStringLiteral("INSTR 12PR"));
		project.addCable(cable);
		auto *wire = new Conductor(x1->terminals().at(1), x2->terminals().at(0));
		folio->addItem(wire);
		ConductorProperties properties = wire->ownProperties();
		properties.m_cable_uuid = cable->uuid();
		properties.m_cable_slot = 0;
		wire->setProperties(properties);

			//A bridge over both terminals, of the default colour the
			//strip gives a bridge it makes itself
		QVector<QSharedPointer<RealTerminal>> pair {
			strip->physicalTerminal().at(0)->realTerminals().at(0),
			strip->physicalTerminal().at(1)->realTerminals().at(0)};
		QVERIFY(strip->setBridge(pair));

		QVector<QString> groups;
		const auto rows = TerminalList::rows(&project, &groups);
		QCOMPARE(rows.size(), 2);
		QCOMPARE(groups.size(), 2);
			//The terminal strip the label names is the group: both
			//rows say "X1", which is what lets a page break between
			//two strips and never inside one
		QCOMPARE(groups.at(0), QStringLiteral("X1"));
		QCOMPARE(groups.at(1), QStringLiteral("X1"));

		const QMap<QString, QString> row = rows.at(0);
			//The label whole, and the two pieces the list orders by
		QCOMPARE(row.value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("X1:1"));
		QCOMPARE(row.value(QStringLiteral("strip")), QStringLiteral("X1"));
		QCOMPARE(row.value(QStringLiteral("number")), QStringLiteral("1"));
			//The very address every other place in this program gives
			//a symbol by, not a position in a strip
		QCOMPARE(row.value(QStringLiteral("position")),
				 folio->convertPosition(x1->scenePos()).toString());
		QCOMPARE(row.value(QStringLiteral("stage")), QStringLiteral("0"));
		QCOMPARE(row.value(QStringLiteral("sheet_number")), QStringLiteral("1"));
		QCOMPARE(row.value(QStringLiteral("sheet")),
				 folio->border_and_titleblock.finalfolio());
		QCOMPARE(row.value(QStringLiteral("manufacturer")),
				 QStringLiteral("Maker A"));
		QCOMPARE(row.value(QStringLiteral("color")), QStringLiteral("Black"));
		QCOMPARE(row.value(QStringLiteral("type")),
				 ElementData::translatedTerminalType(
					 x1->elementData().terminalType()));
			//The label of the cable with the core behind a colon, on
			//the first core (the cable names no colours of its own, so
			//the core falls back to its number)
		QCOMPARE(row.value(QStringLiteral("cable")), QStringLiteral("15W1:1"));
		QCOMPARE(row.value(QStringLiteral("cable_type")),
				 QStringLiteral("INSTR 12PR"));
			//The bridge the strip set by hand over this terminal, drawn
			//into its cell as the dot it is
		QCOMPARE(row.value(QStringLiteral("bridge")),
				 QStringLiteral("•"));
	}

		//Klemmen in keiner Leiste: the list reads the symbols, so it
		//says the same about a terminal the terminal strip manager was
		//never told about -- and orders them by the strip their label
		//names, which is also what the pages break at
	void terminalsWithoutAStripAreListed()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
			//Placed in an order the sort has to change
		Element *first = terminal(folio, QStringLiteral("-X4:10"));
		Element *second = terminal(folio, QStringLiteral("-X4:2"));
		Element *third = terminal(folio, QStringLiteral("-X3:1"));
		QVERIFY(first && second && third);

		QVector<QString> groups;
		const auto rows = TerminalList::rows(&project, &groups);
		QCOMPARE(rows.size(), 3);
		QCOMPARE(groups.size(), 3);
			//Terminal strip by terminal strip, and by label within one:
			//"-X3" first, and "-X4:10" before "-X4:2" the way text
			//sorts ("1" in front of "2")
		QCOMPARE(rows.at(0).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X3:1"));
		QCOMPARE(rows.at(1).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X4:10"));
		QCOMPARE(rows.at(2).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X4:2"));
		QCOMPARE(groups.at(0), QStringLiteral("-X3"));
		QCOMPARE(groups.at(1), QStringLiteral("-X4"));
		QCOMPARE(groups.at(2), QStringLiteral("-X4"));

		const QMap<QString, QString> row = rows.at(1);
			//The label split into the strip it names and its number in it
		QCOMPARE(row.value(QStringLiteral("strip")), QStringLiteral("-X4"));
		QCOMPARE(row.value(QStringLiteral("number")), QStringLiteral("10"));
			//The address on the sheet, not a position in a strip
		QCOMPARE(row.value(QStringLiteral("position")),
				 folio->convertPosition(first->scenePos()).toString());
			//No stage was ever given to this terminal: it says nothing
			//rather than -1
		QCOMPARE(row.value(QStringLiteral("stage")), QString());
		QCOMPARE(row.value(QStringLiteral("sheet_number")), QStringLiteral("1"));
	}

		//A bridge drawn on the sheets: the list reads it straight from
		//the drawing, the source the terminal strip manager derives its
		//own bridges from, so every terminal of the bridge says which
		//one lies over it -- several bridges apart as they are drawn
		//A bridge drawn on the sheets: the list draws it into the
		//bridge column rather than naming it -- a dot on each terminal
		//it lies under, in a place of its own, and a bar in each row
		//standing between two of them: the bar is the line which joins
		//the dots. A second bridge keeps a place of its own, one to
		//the right of the first
	void drawnBridgeIsReadFromTheDrawing()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *first = terminal(folio, QStringLiteral("-X1:1"));
		Element *second = terminal(folio, QStringLiteral("-X1:2"));
		Element *third = terminal(folio, QStringLiteral("-X1:3"));
		Element *fourth = terminal(folio, QStringLiteral("-X2:1"));
		QVERIFY(first && second && third && fourth);

		auto landing_of = [](Element *element) {
			BridgeTerminal landing;
			landing.element = element->uuid();
			if (!element->terminals().isEmpty()) {
				landing.terminal = element->terminals().first()->stableUuid().toString();
			}
			return landing;
		};
			//The first bridge crosses the middle terminal: it is no
			//terminal of the bridge, but the line of the bridge runs
			//across it all the same
		Bridge *bridge = project.newBridge();
		bridge->setName(QStringLiteral("2X02:L"));
		bridge->addTerminal(landing_of(first));
		bridge->addTerminal(landing_of(third));

		auto *other = project.newBridge();
		other->setName(QStringLiteral("2X02:N"));
		other->addTerminal(landing_of(fourth));

		const auto rows = TerminalList::rows(&project);
		QCOMPARE(rows.size(), 4);
			//A dot on the terminals of the first bridge, in the first
			//place of the cell; nothing on the terminal standing between
			//them, which the bridge does not reach; a dot of the second
			//bridge in the place beside the first one
		QCOMPARE(rows.at(0).value(QStringLiteral("bridge")),
				 QStringLiteral("•"));
		QCOMPARE(rows.at(1).value(QStringLiteral("bridge")),
				 QString());
		QCOMPARE(rows.at(2).value(QStringLiteral("bridge")),
				 QStringLiteral("•"));
		QCOMPARE(rows.at(3).value(QStringLiteral("bridge")),
				 QStringLiteral("  •"));
	}

		//In plan order the rows of a terminal strip come the way the
		//plan is drawn -- folio by folio, then left to right -- which is
		//not the order of the labels: the checkbox of the dialog asks
		//for it, and a table keeps it with its columns. The strips
		//themselves stay apart whatever is asked for, so that a page
		//still breaks where one strip ends and the next begins
	void planOrderSortsByTheDrawing()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
			//One terminal strip, its terminals placed left to right in
			//an order the labels do not follow
		Element *first_placed = terminal(folio, QStringLiteral("-X1:3"));
		Element *second_placed = terminal(folio, QStringLiteral("-X1:1"));
		Element *third_placed = terminal(folio, QStringLiteral("-X1:2"));
		QVERIFY(first_placed && second_placed && third_placed);

			//The plain order: the labels decide
		const auto plain = TerminalList::rows(&project);
		QCOMPARE(plain.size(), 3);
		QCOMPARE(plain.at(0).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X1:1"));
		QCOMPARE(plain.at(1).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X1:2"));
		QCOMPARE(plain.at(2).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X1:3"));

			//In plan order the placement decides: left to right
		const auto planned = TerminalList::rows(&project, nullptr, true);
		QCOMPARE(planned.size(), 3);
		QCOMPARE(planned.at(0).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X1:3"));
		QCOMPARE(planned.at(1).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X1:1"));
		QCOMPARE(planned.at(2).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("-X1:2"));

			//And the strip of each row is still what a page breaks at
		QVector<QString> groups;
		TerminalList::rows(&project, &groups, true);
		QCOMPARE(groups.size(), 3);
		QCOMPARE(groups.at(0), QStringLiteral("-X1"));
		QCOMPARE(groups.at(2), QStringLiteral("-X1"));
	}

		//The order the rows come in is kept with the table: one made in
		//plan order reads back that way, and one made the plain way
		//writes no order at all -- saving an untouched project changes
		//nothing
	void planOrderIsKeptWithTheTable()
	{
		QDomDocument document;
		TerminalListModel plain(nullptr);
		QVERIFY(!plain.sortByPlan());
		QVERIFY(!plain.toXml(document).hasAttribute(QStringLiteral("sort")));

		plain.setSortByPlan(true);
		QVERIFY(plain.sortByPlan());

		TerminalListModel restored(nullptr);
		restored.fromXml(plain.toXml(document));
		QVERIFY(restored.sortByPlan());
	}

		//The checkbox of the dialog remembers what it was left at, so
		//that the next list is made the way the last one was
	void sortByPlanIsRemembered()
	{
		QetSettings::setTerminalListSortByPlan(false);
		{
			TerminalQueryWidget widget;
			QVERIFY(!widget.sortByPlan());
		}

		QetSettings::setTerminalListSortByPlan(true);
		{
			TerminalQueryWidget widget;
			QVERIFY(widget.sortByPlan());
		}

		QetSettings::setTerminalListSortByPlan(false);
	}

		//The target of a cable is the other side of it, never one of
		//the terminals the cable starts at: with no terminal strip to
		//keep them out of the target, the terminals of the same strip
		//are taken out by their labels instead. It arrives in three
		//columns, one by field, because the three fields of a target
		//cannot be told apart in the lines of one cell
	void targetIsTheOtherSideOfTheCable()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *first = terminal(folio, QStringLiteral("X5:1"));
		Element *second = terminal(folio, QStringLiteral("X5:2"));
		Element *other = terminal(folio, QStringLiteral("14B1"));
		QVERIFY(first && second && other);

			//The piece the cable lands on names a plant and a
			//location too, so that all three columns have something
			//to tell apart
		auto other_info = other->elementInformations();
		other_info.addValue(QStringLiteral("plant"), QStringLiteral("Boiler room"));
		other_info.addValue(QStringLiteral("location"), QStringLiteral("Cellar"));
		other->setElementInformations(other_info);

		auto *cable = new Cable(&project);
		cable->setDesignation(QStringLiteral("W1"));
		project.addCable(cable);

			//Both terminals of the strip are wired to the cable, and
			//the cable lands on the terminal of the other side
		auto wire_of = [&](Element *from, int from_pin,
						   Element *to, int to_pin) {
			auto *wire = new Conductor(from->terminals().at(from_pin),
									   to->terminals().at(to_pin));
			folio->addItem(wire);
			ConductorProperties properties = wire->ownProperties();
			properties.m_cable_uuid = cable->uuid();
			wire->setProperties(properties);
		};
		wire_of(first, 1, other, 0);
		wire_of(second, 1, other, 1);

		const auto rows = TerminalList::rows(&project);
		QCOMPARE(rows.size(), 3);
			//Ordered terminal strip by terminal strip: "14B1" first,
			//then the two of "X5"
		QCOMPARE(rows.at(1).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("X5:1"));
		QCOMPARE(rows.at(2).value(QStringLiteral("bmk_terminal")),
				 QStringLiteral("X5:2"));
			//Both of them say the other side of the cable, not the
			//terminal they are wired to beside themselves -- label,
			//location and plant of that piece, each in its own column
		QCOMPARE(rows.at(1).value(QStringLiteral("bmk_target")),
				 QStringLiteral("14B1"));
		QCOMPARE(rows.at(2).value(QStringLiteral("bmk_target")),
				 QStringLiteral("14B1"));
		QCOMPARE(rows.at(1).value(QStringLiteral("location_target")),
				 QStringLiteral("Cellar"));
		QCOMPARE(rows.at(2).value(QStringLiteral("location_target")),
				 QStringLiteral("Cellar"));
		QCOMPARE(rows.at(1).value(QStringLiteral("installation_target")),
				 QStringLiteral("Boiler room"));
		QCOMPARE(rows.at(2).value(QStringLiteral("installation_target")),
				 QStringLiteral("Boiler room"));
			//A piece which names nothing leaves its column empty
			//rather than shifting the fields after it into it
		QVERIFY(!rows.at(1).value(QStringLiteral("cable")).isEmpty());
	}

		//A wire which is no core of a cable has two columns of its
		//own: what it is made of, and what its other end is called.
		//A cable's core stays out of both -- where a cable goes is
		//what the target columns say, and a cable says what its own
		//cores are made of
	void wireWithoutACableHasItsOwnColumns()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *plain_from = terminal(folio, QStringLiteral("X7:1"));
		Element *plain_to = terminal(folio, QStringLiteral("X7:2"));
		Element *cabled_from = terminal(folio, QStringLiteral("X8:1"));
		Element *cabled_to = terminal(folio, QStringLiteral("X8:2"));
		QVERIFY(plain_from && plain_to && cabled_from && cabled_to);

			//A wire between two terminals with no cable behind it
		auto *wire = new Conductor(plain_from->terminals().at(0),
								   plain_to->terminals().at(0));
		folio->addItem(wire);
		ConductorProperties wire_properties = wire->ownProperties();
		wire_properties.m_conductor_type = QStringLiteral("H05VK");
		wire_properties.m_wire_color = QStringLiteral("blau");
		wire_properties.m_wire_section = QStringLiteral("1.5");
		wire->setProperties(wire_properties);

			//A cable between two other terminals: its cores are no
			//wires of their own, the cable says where they go
		auto *cable = new Cable(&project);
		cable->setDesignation(QStringLiteral("W9"));
		project.addCable(cable);
		auto *core = new Conductor(cabled_from->terminals().at(0),
								   cabled_to->terminals().at(0));
		folio->addItem(core);
		ConductorProperties core_properties = core->ownProperties();
		core_properties.m_cable_uuid = cable->uuid();
		core->setProperties(core_properties);

		const auto rows = TerminalList::rows(&project);
		QCOMPARE(rows.size(), 4);
		auto row_of = [&rows](const QString &label) {
			for (const auto &row : rows) {
				if (row.value(QStringLiteral("bmk_terminal")) == label) {
					return row;
				}
			}
			return QMap<QString, QString>();
		};

			//The wire: what it is made of, in the order the strip
			//draws it, and the label of the terminal at its other end
		const auto plain = row_of(QStringLiteral("X7:1"));
		QCOMPARE(plain.value(QStringLiteral("wire")),
				 QStringLiteral("H05VK, blau, 1.5"));
		QCOMPARE(plain.value(QStringLiteral("wire_target")),
				 QStringLiteral("X7:2"));

			//The cable core: neither column says anything, while the
			//cable is named in its own columns all the same
		const auto cabled = row_of(QStringLiteral("X8:1"));
		QVERIFY2(!cabled.value(QStringLiteral("cable")).isEmpty(),
				 "the terminal should have a cable to prove the "
				 "wire columns are empty because of it, not by chance");
		QVERIFY(cabled.value(QStringLiteral("wire")).isEmpty());
		QVERIFY(cabled.value(QStringLiteral("wire_target")).isEmpty());
	}

		//Making a chain of tables leaves the check for rows which do
		//not fit runnable again: it waits for the build to end, and
		//must not wait for ever
	void theBuildLeavesTheCheckRunnable()
	{
		QVERIFY(!QetGraphicsTableItem::buildInProgress());
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(stripOf(project, folio, QStringLiteral("X1"), 2));
		QVERIFY(addList(folio, true));
		QVERIFY(!QetGraphicsTableItem::buildInProgress());
	}

		//The table follows the project while a terminal of a strip is
		//edited: the strip tells it, which is what the manager relies on
		//too
	void tableFollowsAnEditOfATerminal()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *x1 = terminal(folio, QStringLiteral("X1:1"));
		QVERIFY(x1);
		TerminalStrip *strip = project.newTerminalStrip(
					QString(), QString(), QStringLiteral("X1"));
		QVERIFY(strip && strip->addTerminal(x1));

		QetGraphicsTableItem *t = addList(folio, false);
		QVERIFY(t);
		auto *model = qobject_cast<TerminalListModel *>(t->model());
		QVERIFY(model);
			//The third column is the terminal's label: folio, folio
			//number, label -- the columns the rows fill in order
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("X1:1")}));

		setLabel(x1, QStringLiteral("X9"));
			//The rows are worked out again at the next turn of the
			//event loop, bundled with any other change of this turn:
			//let it turn
		QTest::qWait(1);
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("X9")}));
	}

		//A terminal placed after the list was made reaches it, and one
		//taken off the sheet leaves it: the list follows the symbols
		//themselves, not a snapshot taken when the list was made
	void terminalPlacedAfterTheListIsListed()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *first = terminal(folio, QStringLiteral("X1:1"));
		QVERIFY(first);

		QetGraphicsTableItem *t = addList(folio, false);
		QVERIFY(t);
		auto *model = qobject_cast<TerminalListModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("X1:1")}));

			//Placed after the list exists: its row comes with the
			//next turn of the event loop, the way any change does
		Element *second = terminal(folio, QStringLiteral("X1:2"));
		QVERIFY(second);
		QTest::qWait(1);
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("X1:1"),
												QStringLiteral("X1:2")}));

			//Taken off the sheet again: the row leaves with it
		folio->removeItem(second);
		QTest::qWait(1);
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("X1:1")}));
	}

		//A model copied the way a table split off its chain copies one
		//keeps the order it was told to follow, and saves it too
	void copiedModelKeepsThePlanOrder()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(terminal(folio, QStringLiteral("-X1:3")));
		QVERIFY(terminal(folio, QStringLiteral("-X1:1")));
		QVERIFY(terminal(folio, QStringLiteral("-X1:2")));

		TerminalListModel original(&project);
		original.setSortByPlan(true);
		original.setFields(TerminalList::defaultKeys());

		TerminalListModel copied(original);
		QVERIFY2(copied.sortByPlan(),
				 "the copy lost the order the model it was copied from followed");
		QDomDocument document;
		QVERIFY2(copied.toXml(document).hasAttribute(QStringLiteral("sort")),
				 "the copy saves without sort=\"plan\"");

			//And its rows come in the plan order, the copy works
			//them out again with the flag it kept
		QCOMPARE(column(&copied, 2), QStringList({QStringLiteral("-X1:3"),
												  QStringLiteral("-X1:1"),
												  QStringLiteral("-X1:2")}));
	}

		//The pages of the list break at the strips: a strip which does
		//not fit carries on to the next sheet, and the strip after it
		//begins on a sheet of its own
	void pagesBreakAtTheStrips()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();

		auto *widget = freshWidget();
		widget->setFields(TerminalList::defaultKeys());
		AddTableDialog dialog(widget);
		dialog.setTableName(QStringLiteral("terminal list"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);

			//How many rows one sheet takes, measured the way create()
			//measures it: same margins, same font, same sheet -- and
			//the roles the factory gives the header too, for the header
			//is what is taken off the sheet above the rows
		QStandardItemModel probe_model(1, 1);
		probe_model.setData(probe_model.index(0, 0), dialog.tableFont(), Qt::FontRole);
		probe_model.setData(probe_model.index(0, 0),
							QETUtils::marginsToString(dialog.headerMargins()),
							Qt::UserRole + 1);
		probe_model.setHeaderData(0, Qt::Horizontal, dialog.headerFont(), Qt::FontRole);
		probe_model.setHeaderData(0, Qt::Horizontal,
								  QETUtils::marginsToString(dialog.headerMargins()),
								  Qt::UserRole + 1);
		QetGraphicsTableItem probe_table;
		probe_table.setModel(&probe_model);
		folio->addItem(&probe_table);
		QetGraphicsTableItem::adjustTableToFolio(&probe_table);
		const int fit = probe_table.displayNRow();
		folio->removeItem(&probe_table);
		QVERIFY2(fit > 0, "no row fits on a sheet, nothing to split");

			//A short strip, a strip longer than a sheet and a short one
			//again: the middle one has to carry over, the outer two
			//must each begin on a sheet of their own
		QVERIFY(stripOf(project, folio, QStringLiteral("A"), 2));
		QVERIFY(stripOf(project, folio, QStringLiteral("B"), fit + 3));
		QVERIFY(stripOf(project, folio, QStringLiteral("C"), 2));

		QetGraphicsTableFactory::create(folio, &dialog);
		QVector<QString> groups;
		const auto rows = TerminalList::rows(&project, &groups);
		const int total = rows.size();
		QCOMPARE(total, fit + 7);

		QetGraphicsTableItem *first = nullptr;
		for (QGraphicsItem *item : folio->items()) {
			if (auto *t = qgraphicsitem_cast<QetGraphicsTableItem *>(item)) {
				if (!t->previousTable()) {
					first = t;
					break;
				}
			}
		}
		QVERIFY2(first, "the list put no table on the sheet");

		int pages = 0;
		int start = 0;
		int previous_rows = -1;
		for (QetGraphicsTableItem *table_ = first ; table_ ; table_ = table_->nextTable().data())
		{
			const int rows_of_page = table_->displayNRow();
			QVERIFY2(rows_of_page > 0, "a page of the list shows no row");
			if (pages > 0) {
					//A new strip begins on a new sheet, and only the
					//carry over of a strip whose sheet filled up may
					//start inside the strip the page before it showed
				const bool new_strip = groups.at(start) != groups.at(start - 1);
				const bool carried_on = previous_rows == fit;
				QVERIFY2(new_strip || carried_on,
						 qPrintable(QStringLiteral(
							 "page %1 starts inside a strip without the sheet before it being full")
								 .arg(pages)));
			}
			previous_rows = rows_of_page;
			start += rows_of_page;
			++pages;
		}
		QCOMPARE(start, total);
		QVERIFY2(pages >= 4, qPrintable(QStringLiteral(
				 "the strips were not split into pages (%1 rows, %2 rows per sheet)")
				 .arg(total).arg(fit)));
	}

		//The table is saved as its columns and read back as the same
		//table, with its rows worked out from the strips of the project
		//read from the file
	void tableSurvivesSaveAndOpen()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("terminal_list.qet"));
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			QVERIFY(stripOf(project, folio, QStringLiteral("X1"), 2));
			QVERIFY(addList(folio, false));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject project(path);
		project.loadFolios();
		QetGraphicsTableItem *t = table(project.diagrams().first());
		QVERIFY(t);
		auto *model = qobject_cast<TerminalListModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(model->identifier(), QStringLiteral("terminal_list"));
		QCOMPARE(model->queryString(), TerminalList::defaultKeys().join(QLatin1Char(',')));
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("X1:1"),
												QStringLiteral("X1:2")}));
	}

		//A fresh dialog opens with every column to choose from on the
		//left and nothing chosen yet, the way the other lists do --
		//and a table placed without choosing anything is an empty
		//table, the same grey frame a cable list makes without entries
	void freshDialogStartsWithTheColumnsOnTheLeft()
	{
		//Every column to choose from on the left, nothing chosen yet
		TerminalQueryWidget widget;
		QVERIFY(widget.selectedKeys().isEmpty());

		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(stripOf(project, folio, QStringLiteral("X1"), 2));

		QetGraphicsTableItem *t = addListWithoutChoosing(folio);
		QVERIFY(t);
		auto *model = qobject_cast<TerminalListModel *>(t->model());
		QVERIFY(model);
		QVERIFY(model->queryString().isEmpty());
		QCOMPARE(model->columnCount(), 0);
		QCOMPARE(model->rowCount(), 0);
	}

		//The table's own properties offer the column picker of this
		//list, the way a cable list offers its own: the content area
		//of the table's properties is not left empty
	void tablePropertiesOfferTheirColumns()
	{
		TerminalListModel model(nullptr);
		PropertiesEditorWidget *editor = PropertiesEditorFactory::propertiesEditor(
					&model, nullptr, nullptr);
		QVERIFY(editor);
		delete editor;
	}

		//The CSV export writes the columns it is asked for with the
		//headers of the list, and falls back to the whole list when it
		//is asked for no column it knows
	void csvExportWritesTheChosenColumns()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(stripOf(project, folio, QStringLiteral("X1"), 1));

		const QByteArray chosen = TerminalList::toCsv(
					&project, {QStringLiteral("bmk_terminal")}, true);
		QVERIFY(chosen.startsWith("\xEF\xBB\xBF"));
		QVERIFY(chosen.contains(QByteArray("\"Label (terminal)\"")));
		QVERIFY(chosen.contains(QByteArray("\"X1:1\"")));
		QVERIFY(!chosen.contains(QByteArray("\"Position\"")));

		const QByteArray headerless = TerminalList::toCsv(
					&project, {QStringLiteral("bmk_terminal")}, false);
		QVERIFY(!headerless.contains(QByteArray("\"Label (terminal)\"")));
		QVERIFY(headerless.contains(QByteArray("\"X1:1\"")));

			//A column nobody knows is no file nobody can read: the
			//default columns are written instead
		const QByteArray fallback = TerminalList::toCsv(
					&project, {QStringLiteral("nonsense")}, true);
		QVERIFY(fallback.contains(QByteArray("\"Folio\"")));
		QVERIFY(fallback.contains(QByteArray("\"Bridge\"")));
	}

		//The content tab saves a set of columns under a name and
		//gives it back, the way the cable list and the summary do:
		//a set picked once rather than picked again every time
	void savedColumnSetsLoadBack()
	{
		const QString path = QETApp::configDir()
				+ QStringLiteral("/terminal_list.json");
		QFile::remove(path);

		{
			TerminalQueryWidget widget;
			widget.setFields({QStringLiteral("bmk_terminal"),
							  QStringLiteral("strip")});
			auto *name = widget.findChild<QLineEdit *>(
						QStringLiteral("m_line_edit"));
			QVERIFY(name);
			name->setText(QStringLiteral("strips only"));
			QVERIFY(QMetaObject::invokeMethod(&widget, "saveConfig"));
		}
		{
			TerminalQueryWidget widget;
			widget.setFields({QStringLiteral("bmk_terminal"),
							  QStringLiteral("cable")});
			auto *name = widget.findChild<QLineEdit *>(
						QStringLiteral("m_line_edit"));
			QVERIFY(name);
			name->setText(QStringLiteral("with cable"));
			QVERIFY(QMetaObject::invokeMethod(&widget, "saveConfig"));
		}

			//Both sets are in the file, each under its own name: one
			//save must not throw the name saved before away
		{
			QFile file(path);
			QVERIFY2(file.open(QFile::ReadOnly),
					 qPrintable(file.errorString()));
			const QJsonObject root =
					QJsonDocument::fromJson(file.readAll()).object();
			QCOMPARE(int(root.keys().size()), 2);
			QVERIFY(root.contains(QStringLiteral("strips only")));
			QVERIFY(root.contains(QStringLiteral("with cable")));
		}

			//Each loads back into a widget built after the saves, so
			//that its list of names comes out of the file as it does
			//for a person opening the dialog again
		const QList<QStringList> expected{
			QStringList({QStringLiteral("bmk_terminal"),
						 QStringLiteral("strip")}),
			QStringList({QStringLiteral("bmk_terminal"),
						 QStringLiteral("cable")})};
		const QStringList names{QStringLiteral("strips only"),
								QStringLiteral("with cable")};
		for (int i = 0 ; i < names.size() ; ++i) {
			TerminalQueryWidget loaded;
			auto *combo = loaded.findChild<QComboBox *>();
			QVERIFY(combo);
			combo->setCurrentText(names.at(i));
			QCOMPARE(combo->currentText(), names.at(i));
			QVERIFY(QMetaObject::invokeMethod(&loaded, "loadConfig"));
			QCOMPARE(loaded.selectedKeys(), expected.at(i));
		}

		QFile::remove(path);
	}

		//A table saved before the target was split into three columns
		//keeps the information it had: the one column it was saved
		//with becomes the three it is made of, rather than being
		//dropped as a column this program does not know
	void aSavedTargetColumnBecomesThree()
	{
		TerminalListModel model(nullptr);
		model.setFields({QStringLiteral("bmk_terminal"),
						 QStringLiteral("cable_target"),
						 QStringLiteral("position")});

		QCOMPARE(model.fields(), QStringList({
						QStringLiteral("bmk_terminal"),
						QStringLiteral("bmk_target"),
						QStringLiteral("location_target"),
						QStringLiteral("installation_target"),
						QStringLiteral("position")}));
	}
};

QET_APP_TEST_MAIN(tst_terminallisttable)
#include "tst_terminallisttable.moc"
