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
#include "dataBase/projectdatabase.h"
#include "dataBase/ui/elementquerywidget.h"
#include "dataBase/ui/plcquerywidget.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "factory/qetgraphicstablefactory.h"
#include "factory/ui/addtabledialog.h"
#include "factory/ui/listquerywidget.h"
#include "factory/ui/revisionquerywidget.h"
#include "factory/ui/tablevariables.h"
#include "qetapptest.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "titleblockproperties.h"
#include "utils/qetutils.h"

#include <QDomDocument>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStandardItemModel>
#include <QUuid>
#include <QtTest>

/**
	The sheet title of the "Add a table" dialog: the text it asks for on
	every sheet the table lands on -- the sheet the table is put on as
	much as the sheets added for the rows which do not fit -- with the
	variables of the Content tab read from the first row of each of
	those sheets, so that a title written "IO list %{label}" reads
	"IO list A01" on the sheet whose first row names A01 and "IO list
	A02" on the next one. Nothing at all when no title is asked for.
*/
class tst_sheettitle : public QObject
{
	Q_OBJECT

	Element *symbol(Diagram *diagram, QPointF at)
	{
		const QString kind = QStringLiteral("plc_card");
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/") + kind + QStringLiteral(".elmt"))) {
			QDomDocument definition;
			definition.setContent(QString(
				R"(<definition type="element" link_type="master" uuid="%1" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">Card</name></names>
<kindInformations><kindInformation name="type">plc</kindInformation></kindInformations>
<description><line x1="-20" y1="-30" x2="20" y2="-30"/>
<terminal x="0" y="30" orientation="s" uuid="%2"/></description></definition>)")
				.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString()));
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

	/// A card of @p count digital inputs, drawn under @p label
	static bool setCard(Element *card, const QString &label, int count)
	{
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		plc.ios.clear();
		for (int i = 0 ; i < count ; ++i) {
			ElementData::PlcIO io;
			io.type = ElementData::EntreeDigitale;
			io.address = QStringLiteral("I:%1/%2").arg(count).arg(i);
			io.functionText = QStringLiteral("FUNCTION %1").arg(i + 1);
			io.terminalCount = 1;
			plc.ios << io;
		}
		data.setPlcMasterData(plc);
		card->setElementData(data);

		DiagramContext info = card->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		card->setElementInformations(info);
		return true;
	}

	static QStringList columnValues(QETProject &project, const QString &sql,
									QString *error = nullptr)
	{
		QString local_error;
		QSqlQuery query = project.dataBase()->newQuery(sql, &local_error);
		if (error) *error = local_error;
		QStringList list;
		while (query.next()) {
			list << query.value(0).toString();
		}
		return list;
	}

	/// How many rows one sheet of the table of @p dialog takes,
	/// measured the way create() measures it
	static int rowsPerSheet(Diagram *folio, AddTableDialog *dialog)
	{
		QStandardItemModel probe_model(1, 1);
		probe_model.setData(probe_model.index(0, 0), dialog->tableFont(), Qt::FontRole);
		probe_model.setData(probe_model.index(0, 0),
							QETUtils::marginsToString(dialog->headerMargins()),
							Qt::UserRole + 1);
		QetGraphicsTableItem probe_table;
		probe_table.setModel(&probe_model);
		folio->addItem(&probe_table);
		QetGraphicsTableItem::adjustTableToFolio(&probe_table);
		const int fit = probe_table.displayNRow();
		folio->removeItem(&probe_table);
		return fit;
	}

	/// The tables of the chain an insert made, first to last
	static QList<QetGraphicsTableItem *> chainOf(Diagram *folio)
	{
		QetGraphicsTableItem *first = nullptr;
		for (QGraphicsItem *item : folio->items()) {
			if (auto *table = qgraphicsitem_cast<QetGraphicsTableItem *>(item)) {
				if (!table->previousTable()) {
					first = table;
					break;
				}
			}
		}
		QList<QetGraphicsTableItem *> chain;
		for (auto *table = first ; table ; table = table->nextTable().data()) {
			chain << table;
		}
		return chain;
	}

	/// A project whose one sheet holds @p entries rows at most, and a
	/// list of @p masters cards of @p entries channels each: more rows
	/// than a sheet takes, so that the list needs pages of its own.
	/// The BMK of each card is A01, A02... in the order the list shows
	/// them, which is what a title naming the master reads.
	struct LongList
	{
		QETProject project;
		Diagram *folio = nullptr;
		QStringList bmk;
		int fit = 0;
	};

	bool fillLongList(LongList *filled, int entries = 0)
	{
		filled->folio = filled->project.addNewDiagram();
		TitleBlockProperties tb =
				filled->folio->border_and_titleblock.exportTitleBlock();
		tb.plant = QStringLiteral("FACTORY");
		tb.locmach = QStringLiteral("CP1");
		filled->folio->border_and_titleblock.importTitleBlock(tb);

		AddTableDialog dialog(new PlcQueryWidget());
		dialog.setTableName(QStringLiteral("SPS"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		filled->fit = rowsPerSheet(filled->folio, &dialog);
		if (filled->fit <= 0) {
			return false;
		}
		if (entries <= 0) {
			entries = qBound(2, filled->fit / 2, 40);
		}
		const int masters = (2 * filled->fit) / entries + 3;
		for (int i = 1 ; i <= masters ; ++i) {
			Element *card = symbol(filled->folio, {100.0 + 40 * i, 100});
			if (!card || !setCard(card, QStringLiteral("A%1").arg(i, 2, 10, QChar('0')),
								  entries)) {
				return false;
			}
		}
		filled->project.dataBase()->updateDB();
		QString error;
		filled->bmk = columnValues(filled->project, QStringLiteral(
			"SELECT label FROM qet_plc_list ORDER BY structure_id, plc_uuid, entry"),
			&error);
		return error.isEmpty() && filled->bmk.size() > filled->fit;
	}

private slots:
	/**
		The variables a sheet title takes: one per information of the
		list, written %{key} as the key is named in the project
		database, and found in a title whatever their case.
	*/
	void variablesAreNamedAfterTheColumns()
	{
		QCOMPARE(TableVariables::name(QStringLiteral("plc_address")),
				 QStringLiteral("%{plc_address}"));
		QCOMPARE(TableVariables::keysIn(QStringLiteral("IO list %{label} + %{address}")),
				 QStringList({QStringLiteral("label"), QStringLiteral("address")}));
			//A key named twice is one variable, and text without a
			//variable in it takes none
		QCOMPARE(TableVariables::keysIn(QStringLiteral("%{a} %{a}")),
				 QStringList({QStringLiteral("a")}));
		QCOMPARE(TableVariables::keysIn(QStringLiteral("IO list")), QStringList());
		QCOMPARE(TableVariables::keysIn(QStringLiteral("list {of} things")), QStringList());

		QListWidgetItem item(QStringLiteral("Address"));
		TableVariables::annotate(&item, QStringLiteral("plc_address"));
		QCOMPARE(item.text(), QStringLiteral("Address  (%{plc_address})"));
			//And the name of the information reads without the variable
		QCOMPARE(TableVariables::nameOf(item.text()), QStringLiteral("Address"));
		QCOMPARE(TableVariables::nameOf(QStringLiteral("Address")),
				 QStringLiteral("Address"));
	}

	/**
		The Content tab says which variable reads which information:
		every entry of a list of informations carries its own, and a
		list which shows a text rather than a list names them in a line
		of their own. Only in this dialog: the same widgets pick the
		columns of a CSV export and the properties of a table already
		on a sheet, where a sheet title variable means nothing.
	*/
	void theContentTabNamesTheVariables()
	{
		{
			AddTableDialog dialog(new PlcQueryWidget());
			const auto lists = dialog.findChildren<QListWidget *>();
			QVERIFY2(!lists.isEmpty(), "the lists of the SPS informations");
			bool named = false;
			for (const auto *list : lists) {
				for (int row = 0 ; row < list->count() ; ++row) {
					named = named || list->item(row)->text().contains(QStringLiteral("(%{"));
				}
			}
			QVERIFY2(named, "no information of the list names its variable");
		}
		{
			AddTableDialog dialog(new ListQueryWidget(ListQueryWidget::Device));
			const auto *line = dialog.findChild<QLabel *>(
						QStringLiteral("m_folio_title_variables"));
			QVERIFY(line);
			QVERIFY2(line->text().contains(QStringLiteral("%{device}")),
					 qPrintable(line->text()));
		}
			//The same widget on its own, as a CSV export builds it:
			//columns to pick, with no sheet title to write a variable
			//for
		ElementQueryWidget plain;
		auto *list = plain.findChild<QListWidget *>(QStringLiteral("m_var_list"));
		QVERIFY2(list, "the list of the exportable columns");
		QVERIFY(list->count() > 0);
		for (int row = 0 ; row < list->count() ; ++row) {
			QVERIFY2(!list->item(row)->text().contains(QStringLiteral("(%{")),
					 qPrintable(list->item(row)->text()));
		}
	}

	/**
		The variables a list with no column picker offers are the
		columns its query reads: one per column, no more and no fewer,
		so that a title never names a variable nothing answers.
	*/
	void fixedListsOfferTheColumnsTheirQueryReads()
	{
		QETProject project;
		QString error;
		for (int kind = ListQueryWidget::Device ; kind <= ListQueryWidget::Signal ; ++kind)
		{
			const auto list_kind = static_cast<ListQueryWidget::Kind>(kind);
			QSqlQuery query = project.dataBase()->newQuery(
						ListQueryWidget::queryStr(list_kind), &error);
			QVERIFY2(error.isEmpty(), qPrintable(error));
			QStringList read;
			const QSqlRecord record = query.record();
			for (int i = 0 ; i < record.count() ; ++i) {
				read << record.fieldName(i);
			}
			QStringList offered = ListQueryWidget::availableKeys(list_kind);
			offered.sort();
			read.sort();
			QCOMPARE(read, offered);
		}

		QSqlQuery revisions = project.dataBase()->newQuery(
					RevisionQueryWidget::queryStr(), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList read;
		const QSqlRecord record = revisions.record();
		for (int i = 0 ; i < record.count() ; ++i) {
			read << record.fieldName(i);
		}
		QStringList offered = RevisionQueryWidget::availableKeys();
		offered.sort();
		read.sort();
		QCOMPARE(read, offered);
	}

	/**
		No title in the dialog: the sheets keep the titles they have,
		every one of them, and the insert is what it has always been.
	*/
	void noTitleLeavesTheSheetsAlone()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		TitleBlockProperties tb = folio->border_and_titleblock.exportTitleBlock();
		tb.title = QStringLiteral("Kept");
		folio->border_and_titleblock.importTitleBlock(tb);
		QVERIFY(setCard(symbol(folio, {100, 100}), QStringLiteral("A01"), 2));
		project.dataBase()->updateDB();

		AddTableDialog dialog(new PlcQueryWidget());
		auto *widget = dynamic_cast<PlcQueryWidget *>(dialog.contentWidget());
		QVERIFY(widget);
		widget->setQuery(QStringLiteral(
			"SELECT label, plc_address FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		QVERIFY(dialog.folioTitle().isEmpty());

		const int before = project.undoStack()->count();
		QetGraphicsTableFactory::create(folio, &dialog);

		QCOMPARE(folio->border_and_titleblock.title(), QStringLiteral("Kept"));
		QCOMPARE(project.undoStack()->count(), before + 1);
		QCOMPARE(chainOf(folio).size(), 1);
	}

	/**
		A title with no variable in it: the same text on every sheet
		the table lands on, the sheet it was put on as much as the ones
		added for the rows which do not fit.
	*/
	void plainTitleOnEverySheet()
	{
		LongList list;
		QVERIFY2(fillLongList(&list), "no list long enough to need a second sheet");

		AddTableDialog dialog(new PlcQueryWidget());
		auto *widget = dynamic_cast<PlcQueryWidget *>(dialog.contentWidget());
		QVERIFY(widget);
		widget->setQuery(QStringLiteral(
			"SELECT label, plc_address FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		dialog.setFolioTitle(QStringLiteral("IO list"));
		QetGraphicsTableFactory::create(list.folio, &dialog);

		const auto chain = chainOf(list.folio);
		QVERIFY2(chain.size() > 1, "the list did not need a second sheet");
		for (const auto *table : chain) {
			QVERIFY2(table->diagram(), "a table of the chain stands on no sheet");
			QCOMPARE(table->diagram()->border_and_titleblock.title(),
					 QStringLiteral("IO list"));
		}
	}

	/**
		A title naming a variable: the value of the first row of each
		sheet it is put on -- the BMK of the master a page of the SPS
		list starts with -- and a variable nothing answers stays as it
		was typed.
	*/
	void variableReadsTheFirstRowOfEachSheet()
	{
		LongList list;
		QVERIFY2(fillLongList(&list), "no list long enough to need a second sheet");

		AddTableDialog dialog(new PlcQueryWidget());
		auto *widget = dynamic_cast<PlcQueryWidget *>(dialog.contentWidget());
		QVERIFY(widget);
		widget->setQuery(QStringLiteral(
			"SELECT label, plc_address FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		dialog.setFolioTitle(QStringLiteral("IO list %{label}"));
		QetGraphicsTableFactory::create(list.folio, &dialog);

		const auto chain = chainOf(list.folio);
		QVERIFY2(chain.size() > 1, "the list did not need a second sheet");
		int start = 0;
		int page = 0;
		for (const auto *table : chain) {
			QVERIFY2(start < list.bmk.size(), "a page starts past the last row");
			QCOMPARE(table->diagram()->border_and_titleblock.title(),
					 QStringLiteral("IO list ") + list.bmk.at(start));
			start += table->displayNRow();
			++page;
		}
		QCOMPARE(start, list.bmk.size());
		QVERIFY2(page > 1, "one sheet took every row, the variable was read once only");

			//Writing the same variable in any case reads the same
		LongList other;
		QVERIFY(fillLongList(&other));
		AddTableDialog other_dialog(new PlcQueryWidget());
		auto *other_widget = dynamic_cast<PlcQueryWidget *>(other_dialog.contentWidget());
		QVERIFY(other_widget);
		other_widget->setQuery(QStringLiteral(
			"SELECT label, plc_address FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		other_dialog.setAdjustTableToFolio(true);
		other_dialog.setAddNewTableToNewDiagram(true);
		other_dialog.setFolioTitle(QStringLiteral("IO list %{LABEL}"));
		QetGraphicsTableFactory::create(other.folio, &other_dialog);
		const auto other_chain = chainOf(other.folio);
		QVERIFY(!other_chain.isEmpty());
		QCOMPARE(other_chain.first()->diagram()->border_and_titleblock.title(),
				 QStringLiteral("IO list ") + other.bmk.at(0));

			//A variable no column of the list answers keeps the text
			//it was written in
		LongList unknown;
		QVERIFY(fillLongList(&unknown));
		AddTableDialog unknown_dialog(new PlcQueryWidget());
		auto *unknown_widget = dynamic_cast<PlcQueryWidget *>(unknown_dialog.contentWidget());
		QVERIFY(unknown_widget);
		unknown_widget->setQuery(QStringLiteral(
			"SELECT label, plc_address FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		unknown_dialog.setAdjustTableToFolio(true);
		unknown_dialog.setAddNewTableToNewDiagram(true);
		unknown_dialog.setFolioTitle(QStringLiteral("IO list %{nonesuch}"));
		QetGraphicsTableFactory::create(unknown.folio, &unknown_dialog);
		QCOMPARE(unknown.folio->border_and_titleblock.title(),
				 QStringLiteral("IO list %{nonesuch}"));
	}

	/**
		A variable for a column the table does not show: read all the
		same, from a query of its own beside the table's own.
	*/
	void variableReadsAColumnTheTableDoesNotShow()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		TitleBlockProperties tb = folio->border_and_titleblock.exportTitleBlock();
		tb.plant = QStringLiteral("FACTORY");
		tb.locmach = QStringLiteral("CP1");
		folio->border_and_titleblock.importTitleBlock(tb);
		QVERIFY(setCard(symbol(folio, {100, 100}), QStringLiteral("A01"), 2));
		project.dataBase()->updateDB();

		AddTableDialog dialog(new PlcQueryWidget());
		auto *widget = dynamic_cast<PlcQueryWidget *>(dialog.contentWidget());
		QVERIFY(widget);
			//The table shows the address alone, the title names the
			//master's BMK: a column the table does not show
		widget->setQuery(QStringLiteral(
			"SELECT plc_address FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		dialog.setFolioTitle(QStringLiteral("IO list %{label}"));
		QetGraphicsTableFactory::create(folio, &dialog);

		QCOMPARE(folio->border_and_titleblock.title(),
				 QStringLiteral("IO list A01"));
	}

	/**
		One step back takes the tables and the sheet titles of the
		insert together, the sheets added for it included.
	*/
	void oneUndoTakesTheTitlesWithTheTables()
	{
		LongList list;
		QVERIFY2(fillLongList(&list), "no list long enough to need a second sheet");
		TitleBlockProperties tb = list.folio->border_and_titleblock.exportTitleBlock();
		tb.title = QStringLiteral("Kept");
		list.folio->border_and_titleblock.importTitleBlock(tb);

		AddTableDialog dialog(new PlcQueryWidget());
		auto *widget = dynamic_cast<PlcQueryWidget *>(dialog.contentWidget());
		QVERIFY(widget);
		widget->setQuery(QStringLiteral(
			"SELECT label, plc_address FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		dialog.setFolioTitle(QStringLiteral("IO list %{label}"));
		QetGraphicsTableFactory::create(list.folio, &dialog);

		const int sheets = list.project.folios().size();
		QVERIFY2(sheets > 1, "the list did not need a second sheet");
		QCOMPARE(list.folio->border_and_titleblock.title(),
				 QStringLiteral("IO list ") + list.bmk.at(0));

		list.project.undoStack()->undo();

		QCOMPARE(list.project.folios().size(), 1);
		QCOMPARE(list.folio->border_and_titleblock.title(), QStringLiteral("Kept"));
		QVERIFY2(chainOf(list.folio).isEmpty(), "the table is still on the sheet");
	}
};

QET_APP_TEST_MAIN(tst_sheettitle)
#include "tst_sheettitle.moc"
