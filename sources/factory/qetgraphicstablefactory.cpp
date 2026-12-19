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
#include "ui/tablevariables.h"
#include <undocommand/changetitleblockcommand.h>
#include <qetproject.h>
#include <qetmessagebox.h>
#include <QApplication>
#include <QDialog>
#include <QLocale>
#include <QSqlQuery>
#include <QSqlRecord>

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

	/// Whether @p list holds @p key, whatever case it was written in:
	/// a person typing a variable by hand may write it in capitals
	bool holds(const QStringList &list, const QString &key)
	{
		for (const QString &candidate : list) {
			if (candidate.compare(key, Qt::CaseInsensitive) == 0) {
				return true;
			}
		}
		return false;
	}

		/// What a query sorts its rows by, as it is written: two
		/// queries are only read side by side when they come back in
		/// the same order, or a title reads the row of another
	QString orderByOf(const QString &statement)
	{
		const int at = statement.lastIndexOf(QLatin1String("ORDER BY"),
											 Qt::CaseInsensitive);
		return at < 0 ? QString() : statement.mid(at).simplified().toLower();
	}

		/// The content widget of @p dialog as the dialog which chooses
		/// the columns of its list: the key of every column it knows.
		/// Nothing for a list whose columns are fixed -- its model
		/// holds them all already
	QStringList knownKeys(AddTableDialog *dialog)
	{
		if (!dialog) {
			return {};
		}
		if (auto *widget = dynamic_cast<ElementQueryWidget *>(dialog->contentWidget())) {
			return widget->availableKeys();
		}
		if (auto *widget = dynamic_cast<SummaryQueryWidget *>(dialog->contentWidget())) {
			return widget->availableKeys();
		}
		if (auto *widget = dynamic_cast<PlcQueryWidget *>(dialog->contentWidget())) {
			return widget->availableKeys();
		}
		return {};
	}

		/// The query reading @p columns of the list of @p dialog, its
		/// rows in the order the table shows them. Empty when the list
		/// chooses no columns of its own -- its model reads them all
		/// already -- or when a second query would not come back with
		/// the table's own rows
	QString valueQuery(AddTableDialog *dialog, const QStringList &columns)
	{
		if (!dialog) {
			return {};
		}
		if (auto *widget = dynamic_cast<ElementQueryWidget *>(dialog->contentWidget())) {
			return widget->queryStr(columns);
		}
		if (auto *widget = dynamic_cast<SummaryQueryWidget *>(dialog->contentWidget())) {
				//A summary with a heading row before each folio group
				//works those rows out of its own query: a query beside
				//it would come back without them, and its rows would
				//not line up with the table's
			return widget->groupHeadings() ? QString() : widget->queryStr(columns);
		}
		if (auto *widget = dynamic_cast<PlcQueryWidget *>(dialog->contentWidget())) {
			return widget->queryStr(columns);
		}
		return {};
	}

	/**
		@brief The values a sheet title reads its variables from
		One value per column a title names and per row of the table:
		every column of the list, whether the table shows it or not. The
		columns the table shows are read from its model, the ones it
		left out from a query beside it, built by the dialog the table
		is made with and reading the same rows in the same order.
		Nothing at all when the title names no variable: then this
		costs nothing and the insert is what it has always been.
	*/
	class TitleValues
	{
		public:
			TitleValues(AddTableDialog *dialog, const QAbstractItemModel *model,
						const QString &title);
			/// @return @p title as it reads on the sheet whose first
			/// row is @p row: every variable replaced by what that row
			/// holds, the ones nothing answers left as they were typed
			QString resolve(int row) const;
			/// @return the variables of the title this dialog offers
			/// but has nothing to answer them from on @p row -- the
			/// text would stay on the sheet, with no word about why
		QStringList unanswered(int row) const;
			/// @return true when there is a title to put on the sheets
			bool needed() const {return !m_title.isEmpty();}

		private:
			/// @return what answers @p key on @p row, invalid when
			/// nothing does -- an empty value is still a value
			QVariant valueOf(int row, const QString &key) const;

		private:
			QString m_title;
			QStringList m_offered;
			const QAbstractItemModel *m_model = nullptr;
			QVector<QHash<QString, QString>> m_rows;
	};

	TitleValues::TitleValues(AddTableDialog *dialog, const QAbstractItemModel *model,
							 const QString &title)
		: m_title(title), m_model(model)
	{
		m_offered = dialog ? dialog->offeredVariableKeys() : QStringList();
		const QStringList keys = TableVariables::keysIn(title);
		if (keys.isEmpty()) {
			return;
		}

		const auto *db = dynamic_cast<const ProjectDBModel *>(model);
		if (!db || !db->project() || !db->project()->dataBase()) {
			return;
		}
			//The columns the title names and the table does not show:
			//the ones the dialog knows and the model does not hold
		const QStringList known = knownKeys(dialog);
		const QStringList shown = db->columnKeys();
		QStringList read;
		for (const QString &key : keys) {
			if (holds(known, key) && !holds(shown, key)) {
				read << key;
			}
		}
		if (read.isEmpty()) {
			return;
		}
		const QString statement = db->effectiveQuery(valueQuery(dialog, read));
		if (statement.isEmpty()
			|| statement == db->effectiveQuery(db->queryString())) {
				//There is no such query, or the model runs it already
			return;
		}
		QString error;
		QSqlQuery query = db->project()->dataBase()->newQuery(statement, &error);
		if (!error.isEmpty()) {
			return;
		}
		const QSqlRecord record = query.record();
		while (query.next())
		{
			if (m_rows.size() >= projectDataBase::MaxResultRows) {
				break;
			}
			QHash<QString, QString> values;
			for (int i = 0 ; i < record.count() ; ++i) {
				const QVariant value = query.value(i);
				const QDate date = value.toDate();
				values.insert(record.fieldName(i).toLower(),
							  date.isNull() ? value.toString()
											: QLocale::system().toString(date, QLocale::ShortFormat));
			}
			m_rows << values;
		}
			//Only kept when it comes back with the table's own rows: a
			//query typed by hand may filter them or order them
			//differently, and a sheet title reading the wrong row is
			//worse than one keeping its variable. A table whose own
			//query came back with nothing at all -- no column chosen
			//yet, a query the database rejects -- has nothing to be
			//compared with, and is what this query reads in its place
		if (!db->columnKeys().isEmpty()
			&& (m_rows.size() != db->rowCount()
				|| orderByOf(statement) != orderByOf(db->queryString()))) {
			m_rows.clear();
		}
	}

	QVariant TitleValues::valueOf(int row, const QString &key) const
	{
			//A query reading the columns the table left out answers first
		if (row >= 0 && row < m_rows.size()) {
			const auto &values = m_rows.at(row);
			const auto it = values.constFind(key.toLower());
			if (it != values.constEnd()) {
				return it.value();
			}
		}
			//Else the table's own model, which holds the columns it shows
		if (auto *db = dynamic_cast<const ProjectDBModel *>(m_model)) {
			return db->valueAt(row, key);
		}
		if (auto *cables = dynamic_cast<const CableListModel *>(m_model)) {
			return cables->valueAt(row, key);
		}
		if (auto *terminals = dynamic_cast<const TerminalListModel *>(m_model)) {
			return terminals->valueAt(row, key);
		}
		return QVariant();
	}

	QString TitleValues::resolve(int row) const
	{
		if (m_title.isEmpty()) {
			return QString();
		}
			//What each variable of the title reads on that row. A
			//variable nothing answers is left out of the values, so
			//that it stays as it was typed
		QHash<QString, QString> values;
		for (const QString &key : TableVariables::keysIn(m_title)) {
			const QVariant value = valueOf(row, key);
			if (value.isValid()) {
				values.insert(key, value.toString());
			}
		}
		return TableVariables::resolve(m_title, values);
	}

	QStringList TitleValues::unanswered(int row) const
	{
		QStringList keys;
		for (const QString &key : TableVariables::keysIn(m_title)) {
				//A variable the dialog does not offer is said out
				//loud there already: this is the one it offers and
				//nothing answers
			if (!holds(m_offered, key)) {
				continue;
			}
			if (!valueOf(row, key).isValid()) {
				keys << TableVariables::name(key);
			}
		}
		return keys;
	}

		/// Put the sheet title the dialog asks for on the sheet @a
		/// table stands on, its variables read from the first row @a
		/// table shows. Nothing when the dialog asks for no title, and
		/// no command at all when the sheet already carries this very
		/// title
	void setSheetTitle(QetGraphicsTableItem *table, const TitleValues &values)
	{
		if (!values.needed() || !table || !table->diagram()) {
			return;
		}
		const auto previous = table->previousTable();
		const int first_row = previous ? previous->displayNRowOffset() : 0;
		const QString title = values.resolve(first_row);
		if (title.isEmpty()) {
			return;
		}
		Diagram *folio = table->diagram();
		const TitleBlockProperties before =
				folio->border_and_titleblock.exportTitleBlock();
		if (before.title == title) {
			return;
		}
		TitleBlockProperties after = before;
		after.title = title;
		folio->undoStack().push(new ChangeTitleBlockCommand(folio, before, after));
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
		//A title typed in the dialog is put on every sheet the table
		//lands on, its variables read from the first row of each of
		//them, and goes back with those sheets in one undo step. With
		//no title there is nothing of the kind, and the insert is what
		//it has always been
	const TitleValues values(dialog, table_->model(), dialog->folioTitle());
	if (values.needed()) {
		diagram->undoStack().beginMacro(
					QObject::tr("Add a table and the sheet titles"));
	}

	const QVector<QString> groups = dialog->addNewTableToNewDiagram()
			? groupValues(diagram, dialog, table_->model()) : QVector<QString>();
	if (dialog->adjustTableToFolio()) {
		QetGraphicsTableItem::adjustTableToFolio(table_);
		fitToGroupBoundaries(table_, groups);
	}
	pushAdded(table_);
	setSheetTitle(table_, values);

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
			setSheetTitle(table_, values);
				//Update some variable for the next loop
			already_displayed_rows += table_->displayNRow();
			previous_table = table_;
			++table_number;
		}
	}

		//The chain is whole: the one check for the whole of it, made
		//here rather than once per table while it was built
	QetGraphicsTableItem::setBuildInProgress(false);

		//Every table and every sheet title of this insert is one step
		//back: Ctrl+Z takes the whole of it, rather than one title
		//after another
	if (values.needed()) {
		diagram->undoStack().endMacro();
	}

		//The chain is whole: the one check for the whole of it, made
		//here rather than once per table while it was built. After the
		//step is closed, so that its message box opens outside of it
	QetGraphicsTableItem::checkInsufficientRowsCount(table_);

		//Whatever of the title nothing answered keeps its text on the
		//sheet: say why here, rather than leave a person wondering
		//which of the two it was. Only where there is someone to tell
		//-- a script putting a table on a sheet of its own has no view
		//to click
	const QStringList kept = TableVariables::keysIn(values.resolve(0));
	if (!kept.isEmpty()) {
		QStringList no_row, no_column;
		const QStringList unanswered = values.unanswered(0);
		for (const QString &key : kept) {
			const QString token = TableVariables::name(key);
			(unanswered.contains(token) ? no_row : no_column) << token;
		}
		QString why;
		if (!no_row.isEmpty()) {
			why = QObject::tr("The sheet title keeps %1: this list has no row "
							  "to read it from.")
					.arg(no_row.join(QStringLiteral(", ")));
		}
		if (!no_column.isEmpty()) {
			if (!why.isEmpty()) {
				why += QLatin1Char('\n');
			}
			why += QObject::tr("The sheet title keeps %1: this list has no "
							   "information reading as it.")
					.arg(no_column.join(QStringLiteral(", ")));
		}
		QWidget *parent = table_ && table_->diagram()
				&& !table_->diagram()->views().isEmpty()
				? table_->diagram()->views().first() : nullptr;
		if (parent && !why.isEmpty()) {
			QET::QetMessageBox::information(
						parent, QObject::tr("Sheet title"), why);
		}
	}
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
