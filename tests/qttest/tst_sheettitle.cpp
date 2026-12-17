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

#include <QCheckBox>
#include <QComboBox>
#include <QDomDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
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
	}

	/**
		The Content tab offers the variables beside the sheet title
		field: one entry per information of the list, the name the
		table gives it and the -- never translated -- variable, in a
		dropdown which the checkbox switches on. The list of
		informations itself keeps its names as they were: they are for
		reading, the variables are for the field.
	*/
	void theContentTabOffersTheVariables()
	{
		AddTableDialog dialog(new PlcQueryWidget());
		auto *check = dialog.findChild<QCheckBox *>(
					QStringLiteral("m_insert_variable_cb"));
		auto *combo = dialog.findChild<QComboBox *>(
					QStringLiteral("m_folio_title_variables"));
		QVERIFY2(check, "the checkbox which switches the variables on");
		QVERIFY2(combo, "the dropdown of the variables");
			//Nothing offered until the checkbox asks for it
		QVERIFY2(!combo->isEnabled(), "the variables are offered unchecked");
		check->setChecked(true);
		QVERIFY2(combo->isEnabled(), "the checkbox does not switch them on");

		QVERIFY(combo->count() > 0);
		for (int row = 0 ; row < combo->count() ; ++row) {
			const QString text = combo->itemText(row);
			QVERIFY2(text.contains(QStringLiteral("(%{")), qPrintable(text));
			QVERIFY2(!text.section(QStringLiteral("  ("), 0, 0).isEmpty(),
					 qPrintable(text));
			QVERIFY2(!combo->itemData(row).toString().isEmpty(), qPrintable(text));
		}

			//The list of informations keeps its names as they were
		const auto lists = dialog.findChildren<QListWidget *>();
		QVERIFY(!lists.isEmpty());
		for (const auto *list : lists) {
			for (int row = 0 ; row < list->count() ; ++row) {
				QVERIFY2(!list->item(row)->text().contains(QStringLiteral("(%{")),
						 qPrintable(list->item(row)->text()));
			}
		}

			//A list with no picker of its own names its variables all
			//the same, with the names the table gives its columns
		AddTableDialog fixed(new ListQueryWidget(ListQueryWidget::Device));
		auto *fixed_combo = fixed.findChild<QComboBox *>(
					QStringLiteral("m_folio_title_variables"));
		QVERIFY(fixed_combo);
		QVERIFY2(fixed_combo->count() > 0, "the device list offers no variable");
		for (int row = 0 ; row < fixed_combo->count() ; ++row) {
			const QString text = fixed_combo->itemText(row);
			QVERIFY2(!text.section(QStringLiteral("  ("), 0, 0).isEmpty(),
					 qPrintable(text));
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
		Picking a variable out of the dropdown writes it into the
		field, behind the text already there, and leaves the dropdown
		with nothing chosen so that the same variable can be picked
		again.
	*/
	void pickingAVariableWritesItIntoTheField()
	{
		AddTableDialog dialog(new PlcQueryWidget());
		auto *check = dialog.findChild<QCheckBox *>(
					QStringLiteral("m_insert_variable_cb"));
		auto *combo = dialog.findChild<QComboBox *>(
					QStringLiteral("m_folio_title_variables"));
		auto *field = dialog.findChild<QLineEdit *>(
					QStringLiteral("m_folio_title_le"));
		QVERIFY(check);
		QVERIFY(combo);
		QVERIFY(field);
		check->setChecked(true);
		QVERIFY(combo->count() > 1);

		const QString first = combo->itemData(0).toString();
		QVERIFY(!first.isEmpty());
			//What a click on an entry of the dropdown does
		QVERIFY(QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection,
										  Q_ARG(int, 0)));
		QCOMPARE(field->text(), TableVariables::name(first));
		QCOMPARE(combo->currentIndex(), -1);

			//And behind the text already there, with a space in front
		field->setText(QStringLiteral("IO list"));
		field->end(false);
		const QString second = combo->itemData(1).toString();
		QVERIFY(!second.isEmpty());
		QVERIFY(QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection,
										  Q_ARG(int, 1)));
		QCOMPARE(field->text(),
				 QStringLiteral("IO list ") + TableVariables::name(second));
	}

	/**
		A variable this list does not have says so in the dialog at
		now, rather than leaving the text back on the sheet without a
		word about it.
	*/
	void anUnknownVariableIsSaidOutLoud()
	{
		AddTableDialog dialog(new PlcQueryWidget());
		auto *field = dialog.findChild<QLineEdit *>(QStringLiteral("m_folio_title_le"));
		auto *warning = dialog.findChild<QLabel *>(
					QStringLiteral("m_folio_title_warning"));
		QVERIFY(field);
		QVERIFY(warning);
		QVERIFY2(warning->isHidden(), "a warning before anything is typed");

		field->setText(QStringLiteral("IO list %{nonesuch}"));
		QVERIFY2(!warning->isHidden(), "an unknown variable is not said out");
		QVERIFY2(warning->text().contains(QStringLiteral("%{nonesuch}")),
				 qPrintable(warning->text()));

			//One this list does have, and one with no variable in it
		field->setText(QStringLiteral("IO list %{label}"));
		QVERIFY2(warning->isHidden(), qPrintable(warning->text()));
		field->setText(QStringLiteral("IO list"));
		QVERIFY2(warning->isHidden(), qPrintable(warning->text()));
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
		A dialog exactly as it opens: no column chosen yet, so the
		table's own query comes back with nothing at all. The variable
		of the sheet title is read from a query beside it all the
		same -- what the dialog a person really opens is.
	*/
	void titleResolvesOnAFreshDialog()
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
		QVERIFY2(widget->selectedKeys().isEmpty(),
				 "this test is about a dialog nothing was chosen in");
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		dialog.setFolioTitle(QStringLiteral("SPS-Liste %{label}"));
		QetGraphicsTableFactory::create(folio, &dialog);

		QCOMPARE(folio->border_and_titleblock.title(),
				 QStringLiteral("SPS-Liste A01"));
	}

	/**
		A table whose columns come from a query typed by hand -- one
		which renames them, printf(label) BMK and so on -- does not
		keep a sheet title from reading the information behind those
		columns: the query read beside the table's own is built from
		the list rather than from the one typed, and is only read
		alongside it when it comes back with the same rows in the same
		order.
	*/
	void aHandWrittenQueryDoesNotKeepTheTitle()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		TitleBlockProperties tb = folio->border_and_titleblock.exportTitleBlock();
		tb.plant = QStringLiteral("FACTORY");
		tb.locmach = QStringLiteral("CP1");
		folio->border_and_titleblock.importTitleBlock(tb);
		QVERIFY(setCard(symbol(folio, {100, 100}), QStringLiteral("A01"), 2));
		QVERIFY(setCard(symbol(folio, {100, 400}), QStringLiteral("A02"), 2));
		project.dataBase()->updateDB();

		AddTableDialog dialog(new PlcQueryWidget());
		auto *widget = dynamic_cast<PlcQueryWidget *>(dialog.contentWidget());
		QVERIFY(widget);
			//The columns renamed the way a person renames them by hand
		widget->setQuery(QStringLiteral(
			"SELECT printf(label) BMK, manufacturer, designation, description, "
			"printf(plc_type) Typ, printf(plc_address) Adresse, plc_function, "
			"plc_comment, printf(plc_crossref) Verweis FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(true);
		dialog.setFolioTitle(QStringLiteral("SPS-Liste %{label}"));
		QetGraphicsTableFactory::create(folio, &dialog);

		QCOMPARE(folio->border_and_titleblock.title(),
				 QStringLiteral("SPS-Liste A01"));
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
