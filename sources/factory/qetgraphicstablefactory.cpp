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
#include "qetgraphicstablefactory.h"

#include <cablelist/cablelistmodel.h>
#include <cablelist/cablequerywidget.h>
#include <dataBase/projectdatabase.h>
#include <dataBase/ui/elementquerywidget.h>
#include <dataBase/ui/plcquerywidget.h>
#include <dataBase/ui/summaryquerywidget.h>
#include <diagram.h>
#include <undocommand/addgraphicsobjectcommand.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/ViewItem/projectdbmodel.h>
#include <qetgraphicsitem/ViewItem/qetgraphicsheaderitem.h>
#include <qetgraphicsitem/ViewItem/qetgraphicstableitem.h>
#include <terminallist/terminallistmodel.h>
#include <terminallist/terminallistrows.h>
#include <terminallist/terminalquerywidget.h>
#include <utils/qetutils.h>
#include "ui/addtabledialog.h"
#include "ui/revisionquerywidget.h"
#include "ui/listquerywidget.h"
#include <qetproject.h>
#include <QApplication>
#include <QDialog>
#include <QSqlQuery>

QetGraphicsTableFactory::QetGraphicsTableFactory()
{

}

/**
	@brief QetGraphicsTableFactory::createAndAddNomenclature
	Open a dialog for ask user the config of the table,
	create a nomenclature table and add it to diagram
	@param diagram
*/
void QetGraphicsTableFactory::createAndAddNomenclature(Diagram *diagram)
{
	QScopedPointer<AddTableDialog> d(
				new AddTableDialog(
					new ElementQueryWidget(),
					diagram->views().first()));
	d->setWindowTitle(QObject::tr("Add a nomenclature"));

	if (d->exec()) {
		create(diagram, d.data());
	}
}

/**
	@brief QetGraphicsTableFactory::createAndAddSummary
	Open a dialog for ask user the config of the table,
	create a summary table and add it to diagram
	@param diagram
*/
void QetGraphicsTableFactory::createAndAddSummary(Diagram *diagram)
{
	QScopedPointer<AddTableDialog> d(
				new AddTableDialog(
					new SummaryQueryWidget(),
					diagram->views().first()));
	d->setWindowTitle(QObject::tr("Add a summary"));

	if (d->exec()) {
		create(diagram, d.data());
	}
}

/**
	@brief QetGraphicsTableFactory::createAndAddCableList
	Open a dialog for ask user the config of the table,
	create a cable list table and add it to diagram
	@param diagram
*/
void QetGraphicsTableFactory::createAndAddRevisionTable(Diagram *diagram)
{
	QScopedPointer<AddTableDialog> d(
				new AddTableDialog(
					new RevisionQueryWidget(),
					diagram->views().first()));
	d->setWindowTitle(QObject::tr("Add a revision table"));
	d->setTableName(QObject::tr("Revisions"));

	if (d->exec()) {
		create(diagram, d.data());
	}
}

/**
	@brief QetGraphicsTableFactory::createAndAddCableList
	Open a dialog for ask user the config of the table,
	create a cable list table and add it to diagram
	@param diagram
*/
void QetGraphicsTableFactory::createAndAddCableList(Diagram *diagram)
{
	QScopedPointer<AddTableDialog> d(
				new AddTableDialog(
					new CableQueryWidget(),
					diagram->views().first()));
	d->setWindowTitle(QObject::tr("Add a cable list"));
	d->setTableName(QObject::tr("Cable list"));

	if (d->exec()) {
		create(diagram, d.data());
	}
}

/**
	@brief QetGraphicsTableFactory::createAndAddTerminalList
	Open a dialog for ask user the config of the table,
	create a terminal list table and add it to diagram
	@param diagram
*/
void QetGraphicsTableFactory::createAndAddTerminalList(Diagram *diagram)
{
	QScopedPointer<AddTableDialog> d(
				new AddTableDialog(
					new TerminalQueryWidget(),
					diagram->views().first()));
	d->setWindowTitle(QObject::tr("Add a terminal list"));
	d->setTableName(QObject::tr("Terminal list"));

	if (d->exec()) {
		create(diagram, d.data());
	}
}

/**
	@brief QetGraphicsTableFactory::createAndAddListTable
	Open the usual table dialog for a list of the project database
	(device list, ...) and add the table it makes to @p diagram
	@param diagram
	@param kind which list
*/
void QetGraphicsTableFactory::createAndAddListTable(Diagram *diagram, int kind)
{
	const auto list_kind = static_cast<ListQueryWidget::Kind>(kind);
		//The PLC list is the one list with a content tab of its own:
		//the columns a person chooses out of qet_plc_list, and pages
		//broken at the masters rather than row by row
	QScopedPointer<AddTableDialog> d(
				new AddTableDialog(
					list_kind == ListQueryWidget::Plc
						? static_cast<QWidget *>(new PlcQueryWidget())
						: static_cast<QWidget *>(new ListQueryWidget(list_kind)),
					diagram->views().first()));
	switch (list_kind) {
		case ListQueryWidget::Device:
			d->setWindowTitle(QObject::tr("Add a device list"));
			d->setTableName(QObject::tr("Device list"));
			break;
		case ListQueryWidget::Wiring:
			d->setWindowTitle(QObject::tr("Add a wiring table"));
			d->setTableName(QObject::tr("Wiring table"));
			break;
		case ListQueryWidget::Plc:
			d->setWindowTitle(QObject::tr("Add a PLC list"));
			d->setTableName(QObject::tr("PLC list"));
			break;
		case ListQueryWidget::Signal:
			d->setWindowTitle(QObject::tr("Add a signal list"));
			d->setTableName(QObject::tr("Signal list"));
			break;
		case ListQueryWidget::Pins:
				//Made by createAndAddPinTable(), which names the device
			return;
	}

	if (d->exec()) {
			//The sheets the PLC list needs take seconds each on a large
			//project, and nothing is on screen meanwhile: the cursor says
			//the program is working. Only the SPS list gets it, the
			//other lists are as they were merged
		const bool plc = list_kind == ListQueryWidget::Plc;
		if (plc) QApplication::setOverrideCursor(Qt::WaitCursor);
		create(diagram, d.data());
		if (plc) QApplication::restoreOverrideCursor();
	}
}

/**
	@brief QetGraphicsTableFactory::createAndAddPinTable
	Open the usual table dialog for the pin table of @p element -- one
	row per terminal and wire: terminal, wire number, where the wire
	goes, sheet -- and add the table it makes to @p diagram. The device
	is named in the table's query by its uuid.
	@param diagram
	@param element
*/
void QetGraphicsTableFactory::createAndAddPinTable(Diagram *diagram, Element *element)
{
	if (!diagram || !element || diagram->views().isEmpty()) {
		return;
	}
	QString name = element->actualLabel();
	if (name.isEmpty()) {
		name = element->name();
	}
	auto *widget = new ListQueryWidget(ListQueryWidget::Pins);
	widget->setDevice(element->uuid(), name);
	QScopedPointer<AddTableDialog> d(new AddTableDialog(widget, diagram->views().first()));
	d->setWindowTitle(QObject::tr("Add a pin table"));
	d->setTableName(QObject::tr("Pins of %1").arg(name));
	if (d->exec()) {
		create(diagram, d.data());
	}
}

namespace {
		/// Put @p table on the undo stack of its sheet, where it now stands,
		/// as every other item put on a sheet: Ctrl+Z takes it off again
	void pushAdded(QetGraphicsTableItem *table)
	{
		Diagram *diagram = table->diagram();
		if (!diagram) return;
		const QPointF pos = table->pos();
		diagram->removeItem(table);
		diagram->undoStack().push(new AddGraphicsObjectCommand(table, diagram, pos));
	}

		/// The group -- the master -- each row of the table of @p dialog
		/// belongs to, in the order the table shows them, read with the
		/// query the content widget builds beside its own. Empty when the
		/// list is not grouped, when its query was written by hand, or
		/// when what comes back does not follow the rows of the table:
		/// then no page is broken at a master and the rows are shared
		/// out as any other list's are.
	QVector<QString> groupValues(Diagram *diagram, AddTableDialog *dialog,
								 const QAbstractItemModel *model)
	{
			//The terminal list: its group -- the terminal strip each
			//row names -- travels with the rows, so the model is
			//asked rather than a query beside the dialog. The rows and
			//their strips are built together, which is what keeps a
			//page from breaking in the middle of a strip
		if (auto *terminal_model = dynamic_cast<const TerminalListModel *>(model)) {
			return terminal_model->groupValues();
		}

		auto *widget = dynamic_cast<PlcQueryWidget *>(dialog->contentWidget());
		if (!widget || !diagram || !diagram->project() || !diagram->project()->dataBase()) {
			return {};
		}
		const QString statement = widget->groupQueryStr();
		if (statement.isEmpty()) {
			return {};
		}
		QString error;
		QSqlQuery query = diagram->project()->dataBase()->newQuery(statement, &error);
		if (!error.isEmpty()) {
			return {};
		}
		QVector<QString> groups;
		while (query.next()) {
			groups << query.value(0).toString();
		}
		if (model && int(groups.size()) != model->rowCount()) {
			return {};
		}
		return groups;
	}

		/// How many rows @p table takes of a list whose rows are
		/// grouped: the whole of the master the page starts with, so
		/// that the next page starts with the next master. Left alone
		/// when nothing fits or the rows are all shown.
	void fitToGroupBoundaries(QetGraphicsTableItem *table, const QVector<QString> &groups)
	{
		if (groups.isEmpty() || table->displayNRow() <= 0) {
			return;
		}
		const auto previous = table->previousTable();
		const int start = previous ? previous->displayNRowOffset() : 0;
		const int rows = QetGraphicsTableFactory::rowsOnPage(groups, start, table->displayNRow());
		if (rows > 0 && rows != table->displayNRow()) {
			table->setDisplayNRow(rows);
		}
	}
}

/**
	@brief QetGraphicsTableFactory::refitChain
	Fit the whole chain @p table belongs to the way it was made: every
	table of it to its own sheet and to the group boundaries of the rows
	it shows. Fitting or copying the geometry of one table alone leaves
	the rest of the chain out of step with it -- the rows the next one
	starts with are counted from the one before it -- and a list whose
	pages break where a terminal strip ends cannot have one page's row
	count copied to the others at all.
	@param table any table of the chain
	@return true when the chain was fitted again, false when the list
	has no groups to keep and its tables were left the way they are
*/
bool QetGraphicsTableFactory::refitChain(QetGraphicsTableItem *table)
{
	if (!table || !table->model()) {
		return false;
	}
	const auto *terminal_model =
			dynamic_cast<const TerminalListModel *>(table->model());
	if (!terminal_model || terminal_model->groupValues().isEmpty()) {
		return false;
	}
	const QVector<QString> groups = terminal_model->groupValues();

	auto first = table;
	while (first->previousTable()) {
		first = first->previousTable();
	}
	for (auto current = first; current; current = current->nextTable()) {
		QetGraphicsTableItem::adjustTableToFolio(current);
		fitToGroupBoundaries(current, groups);
	}
	return true;
}

/**
	@brief QetGraphicsTableFactory::rowsOnPage
	How many rows a page of a list whose rows are grouped takes: the
	whole of the group the page starts with, so that a page holds one
	group's rows and the next page starts with the next group -- a new
	master begins on a new page, even when the page before it is not
	full. A group longer than a page takes what fits of it and carries
	on to the next page, which ends it before the next group starts.
	@param groups the group of each row, in the order the table shows them
	@param start the first row of the page
	@param fit how many rows fit on the page
	@return how many rows the page takes, 0 when it starts past the end
*/
int QetGraphicsTableFactory::rowsOnPage(const QVector<QString> &groups, int start, int fit)
{
	if (fit <= 0 || start < 0 || start >= int(groups.size())) {
		return 0;
	}
	int end = start + 1;
	while (end < int(groups.size()) && groups.at(end) == groups.at(start)) {
		++end;
	}
	const int block = end - start;
	return block <= fit ? block : fit;
}

void QetGraphicsTableFactory::create(Diagram *diagram, AddTableDialog *dialog)
{
		//The check for rows which do not fit waits until the chain is
		//whole: made once per table on the way, it would ask about a
		//chain which is not finished yet -- and again for every table
		//added after it
	QetGraphicsTableItem::setBuildInProgress(true);

	auto table_ = newTable(diagram, dialog);
	const QVector<QString> groups = dialog->addNewTableToNewDiagram()
			? groupValues(diagram, dialog, table_->model()) : QVector<QString>();
	if (dialog->adjustTableToFolio()) {
		QetGraphicsTableItem::adjustTableToFolio(table_);
		fitToGroupBoundaries(table_, groups);
	}
	pushAdded(table_);

		//Add new table if needed and option checked
	if (dialog->addNewTableToNewDiagram()
		&& table_->displayNRow() > 0
		&& table_->model()->rowCount() > table_->displayNRow())
	{
		auto already_displayed_rows = table_->displayNRow();
		auto project_ = diagram->project();
		auto actual_diagram = diagram;
		auto previous_table = table_;

		table_->setTableName(dialog->tableName() + QString(" 1"));
		int table_number = 2;
		while (already_displayed_rows < table_->model()->rowCount())
		{
				//Add a new diagram after the current one
			actual_diagram = project_->addNewDiagram(project_->folioIndex(actual_diagram)+1);
			table_ = newTable(actual_diagram, dialog, previous_table);
			table_->setTableName(dialog->tableName() + QString(" %1").arg(table_number));
				//Adjust table
			if (dialog->adjustTableToFolio()) {
				QetGraphicsTableItem::adjustTableToFolio(table_);
				fitToGroupBoundaries(table_, groups);
			}
			pushAdded(table_);
				//Update some variable for the next loop
			already_displayed_rows += table_->displayNRow();
			previous_table = table_;
			++table_number;
		}
	}

		//The chain is whole: the one check for the whole of it, made
		//here rather than once per table while it was built
	QetGraphicsTableItem::setBuildInProgress(false);
	QetGraphicsTableItem::checkInsufficientRowsCount(table_);
}

/**
	@brief QetGraphicsTableFactory::newTable
	Create a new table .
	@param diagram : Diagram where we must add the new table.
	@param dialog : dialog conf, it's used to setup the model.
	@param previous_table : If you know that the new table will have a previous table and you already now the previous table,
	set it now they will improve time needed for creating the new table by avoiding to create a new model.
	@return the new table
*/
QetGraphicsTableItem *QetGraphicsTableFactory::newTable(Diagram *diagram, AddTableDialog *dialog, QetGraphicsTableItem *previous_table)
{
	auto table = new QetGraphicsTableItem();
	table->setTableName(dialog->tableName());

	if (!previous_table)
	{
		QAbstractTableModel *model = nullptr;

		if (auto query_widget = dynamic_cast<ElementQueryWidget *>(dialog->contentWidget())) {
			auto *db_model = new ProjectDBModel(diagram->project(), diagram->project());
			db_model->setIdentifier(query_widget->modelIdentifier());
			db_model->setQuery(query_widget->queryStr());
			model = db_model;
		} else if (auto query_widget = dynamic_cast<SummaryQueryWidget *>(dialog->contentWidget())) {
			auto *db_model = new ProjectDBModel(diagram->project(), diagram->project());
			db_model->setIdentifier(query_widget->modelIdentifier());
			db_model->setQuery(query_widget->queryStr());
			db_model->setGroupHeadings(query_widget->groupHeadings());
			model = db_model;
		} else if (auto query_widget = dynamic_cast<PlcQueryWidget *>(dialog->contentWidget())) {
			auto *db_model = new ProjectDBModel(diagram->project(), diagram->project());
			db_model->setIdentifier(query_widget->modelIdentifier());
			db_model->setQuery(query_widget->queryStr());
			model = db_model;
		} else if (auto revision_widget = dynamic_cast<RevisionQueryWidget *>(dialog->contentWidget())) {
				//The project's revision history (#1295 rule 2)
			auto *db_model = new ProjectDBModel(diagram->project(), diagram->project());
			db_model->setIdentifier(RevisionQueryWidget::modelIdentifier());
			db_model->setQuery(revision_widget->query());
			model = db_model;
		} else if (auto list_widget = dynamic_cast<ListQueryWidget *>(dialog->contentWidget())) {
				//A list the project database answers (#1878 B9-B11)
			auto *db_model = new ProjectDBModel(diagram->project(), diagram->project());
			db_model->setIdentifier(ListQueryWidget::modelIdentifier(list_widget->kind()));
			db_model->setQuery(list_widget->query());
			model = db_model;
		} else if (auto query_widget = dynamic_cast<CableQueryWidget *>(dialog->contentWidget())) {
			auto *cable_model = new CableListModel(diagram->project(), diagram->project());
			cable_model->setIdentifier(CableQueryWidget::modelIdentifier());
				//No entries chosen is no mistake to correct: an empty
				//set of columns makes an empty table, the same grey
				//frame a nomenclature table makes without entries
			cable_model->setFields(query_widget->selectedKeys());
			model = cable_model;
		} else if (auto query_widget = dynamic_cast<TerminalQueryWidget *>(dialog->contentWidget())) {
				//The terminal list, whose rows come from the terminal
				//symbols of the project the way the terminal strip
				//manager reads them, rather than from the project
				//database. No entries chosen is no mistake to correct:
				//an empty set of columns makes an empty table, the same
				//grey frame a nomenclature table makes without entries
			auto *terminal_model = new TerminalListModel(diagram->project(), diagram->project());
			terminal_model->setIdentifier(TerminalQueryWidget::modelIdentifier());
			terminal_model->setSortByPlan(query_widget->sortByPlan());
			terminal_model->setFields(query_widget->selectedKeys());
			model = terminal_model;
		} else {
				//A content widget this factory does not know leaves an
				//empty database model behind, which is what it has
				//always done
			model = new ProjectDBModel(diagram->project(), diagram->project());
		}

		model->setData(model->index(0,0), int(dialog->tableAlignment()), Qt::TextAlignmentRole);
		model->setData(model->index(0,0), dialog->tableFont(), Qt::FontRole);
		model->setData(model->index(0,0), QETUtils::marginsToString(dialog->headerMargins()), Qt::UserRole+1);
		model->setHeaderData(0, Qt::Horizontal, int(dialog->headerAlignment()), Qt::TextAlignmentRole);
		model->setHeaderData(0, Qt::Horizontal, dialog->headerFont(), Qt::FontRole);
		model->setHeaderData(0, Qt::Horizontal, QETUtils::marginsToString(dialog->headerMargins()), Qt::UserRole+1);
		table->setModel(model);
	}
	else {
		table->setPreviousTable(previous_table);
	}

	diagram->addItem(table);
	table->setPos(50,50);

	return table;
}
