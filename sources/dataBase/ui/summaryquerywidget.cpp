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
#include "summaryquerywidget.h"

#include <factory/ui/tablevariables.h>
#include <qetapp.h>
#include <qetinformation.h>
#include "ui_summaryquerywidget.h"
#include <qetgraphicsitem/ViewItem/projectdbmodel.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QListWidgetItem>

/**
	@brief SummaryQueryWidget::SummaryQueryWidget
	@param parent
*/
SummaryQueryWidget::SummaryQueryWidget(QWidget *parent) :
	QWidget(parent),
	ui(new Ui::SummaryQueryWidget)
{
	ui->setupUi(this);

	setUpItems();
	fillSavedQuery();

	m_group_headings_cb = new QCheckBox(
		tr("A heading row before each folio group and sub-group"), this);
	m_group_headings_cb->setObjectName(QStringLiteral("m_group_headings_cb"));
	m_group_headings_cb->setToolTip(
		tr("The summary reads as a contents page: the name of each folio "
		   "group, then of each sub-group, on a row of its own above its "
		   "folios. Not for a query written by hand that reads more than "
		   "the folio list."));
	if (auto box = qobject_cast<QBoxLayout *>(layout())) {
		box->insertWidget(box->count() - 1, m_group_headings_cb);
	} else if (layout()) {
		layout()->addWidget(m_group_headings_cb);
	}

	connect(ui->m_config_gb, &ConfigSaveLoaderWidget::saveClicked, this, &SummaryQueryWidget::saveConfig);
	connect(ui->m_config_gb, &ConfigSaveLoaderWidget::loadClicked, this, &SummaryQueryWidget::loadConfig);
}

bool SummaryQueryWidget::groupHeadings() const
{
	return m_group_headings_cb->isChecked();
}

void SummaryQueryWidget::setGroupHeadings(bool on)
{
	m_group_headings_cb->setChecked(on);
}

/**
	@brief SummaryQueryWidget::~SummaryQueryWidget
*/
SummaryQueryWidget::~SummaryQueryWidget()
{
	delete ui;
}

/**
	@brief SummaryQueryWidget::queryStr
	@return The current query string
*/
QString SummaryQueryWidget::queryStr() const
{
		//User define is own query
	if (ui->m_edit_sql_query_cb->isChecked()) {
		return ui->m_user_query_le->text();
	}
	return queryStr(QStringList());
}

/**
	@brief SummaryQueryWidget::queryStr
	@param columns the columns the query reads, rather than the chosen
	ones: every column of the list when it is empty. Built from the
	list's own query rather than from one typed by hand, so that a
	sheet title can read a column a hand-written query left out or
	renamed; the rows come back ordered the way queryStr() orders them
	@return The current query string
*/
QString SummaryQueryWidget::queryStr(const QStringList &columns) const
{
		//Made a string list with the columns (keys) choosen by the user
	const QStringList keys = selectedKeys();
	const QStringList read = columns.isEmpty() ? keys : columns;

	QString select ="SELECT ";

	QString column;
	bool first = true;
	for (const QString &key : read) {
		if (first) {
			first = false;
		} else {
			column += ", ";
		}
		column += key;
	}

	QString from = " FROM project_summary_view";

		//Always ordered by the folio's own position, never by the columns
		//the user happened to choose to display. This is a table of
		//contents: it lists the folios of the project and its order is the
		//project's order. Ordering by the displayed columns instead meant
		//that choosing, say, Title as the first column silently sorted the
		//summary alphabetically (bugtracker #238).
		//
		//project_summary_view exposes the position as "pos", from
		//diagram.pos, which is an INTEGER -- so this sorts numerically and
		//folio 10 does not land between folio 1 and folio 2. One row per
		//folio means pos fully determines the order and no secondary key is
		//needed.
		//
		//A user who wants a different order can still write the query by
		//hand; that path returns above, untouched.
	QString order_by = " ORDER BY pos";

	QString q(select + column + from + order_by);
	return q;
}

/**
	@brief SummaryQueryWidget::setQuery
	@param query
	set the current query to query.
	If it's possible, rebuild the state of the widget from the query
*/
void SummaryQueryWidget::setQuery(const QString &query)
{
	if (query.startsWith("SELECT"))
	{
		reset();
		ui->m_edit_sql_query_cb->setChecked(false);
		ui->m_user_query_le->setText(query);

		QString select = query;
		select.remove(0,7); //remove SELECT
		select.truncate(select.indexOf("FROM")); //Truncate at FROM
		select.replace(" ",""); //Remove white

			//Get the select -> the item in the right list
		QStringList split = select.split(",");
		for (auto str : split)
		{
			for (auto item : m_items_list)
			{
				if (item->data(Qt::UserRole).toString() == str) {
					ui->m_available_list->takeItem(ui->m_available_list->row(item));
					ui->m_choosen_list->addItem(item);
					continue;
				}
			}
		}

			//If the query this widget would build from the columns just
			//parsed above does not match the query as loaded byte-for-byte,
			//the user wrote it by hand (a join, a subquery, a different
			//view) and accepting the dialog unmodified must not silently
			//replace it with a generated one (bugtracker #885).
		const bool custom_query = query != queryStr();
		m_custom_query = custom_query ? query : QString();
		ui->m_edit_sql_query_cb->setChecked(custom_query);
		ui->m_user_query_le->setEnabled(custom_query);
		ui->m_info_widget->setDisabled(custom_query);
	}
}

/**
	@brief SummaryQueryWidget::setUpItems
*/
void SummaryQueryWidget::setUpItems()
{
	for (auto key : QETInformation::diagramInfoKeys())
	{
		if (key == "filename" || key == "display_folio") {
			continue;
		}
		auto item = new QListWidgetItem(QETInformation::translatedInfoKey(key), ui->m_available_list);
		item->setData(Qt::UserRole, key);
		m_items_list << item;
	}
		//Columns of project_summary_view that are not stored folio
		//information: the folio's group, else its plant and location
	for (const QString &key : {QETInformation::DIA_FOLIO_GROUP,
							   QETInformation::DIA_FOLIO_SUBGROUP})
	{
		auto item = new QListWidgetItem(QETInformation::translatedInfoKey(key), ui->m_available_list);
		item->setData(Qt::UserRole, key);
		m_items_list << item;
	}
	auto item = new QListWidgetItem(tr("Position"), ui->m_available_list);
	item->setData(Qt::UserRole, "pos");
	m_items_list << item;
		//One column per revision of the project, X where it changed the
		//folio (#2069): a revision added is a column added
	item = new QListWidgetItem(tr("Revisions"), ui->m_available_list);
	item->setData(Qt::UserRole, ProjectDBModel::revisionMarksKey());
	item->setToolTip(tr("One column per revision, headed by its index, "
						"with an X on every sheet that revision changed"));
	m_items_list << item;
}

/**
	@brief SummaryQueryWidget::fillSavedQuery
	Fill the combo box of the saved query
*/
void SummaryQueryWidget::fillSavedQuery()
{
	QFile file(QETApp::configDir() % "/summary.json");
	if (file.open(QFile::ReadOnly))
	{
		QJsonDocument jsd(QJsonDocument::fromJson(file.readAll()));
		QJsonObject jso = jsd.object();

		for (auto it = jso.begin() ; it != jso.end() ; ++it) {
			ui->m_config_gb->addItem(it.key());
		}
	}
}

/**
	@brief SummaryQueryWidget::updateQueryLine
*/
void SummaryQueryWidget::updateQueryLine()
{
	ui->m_user_query_le->setText(queryStr());
}

/**
	@brief SummaryQueryWidget::selectedKeys
	@return
*/
QStringList SummaryQueryWidget::selectedKeys() const
{
		//Made a string list with the columns (keys) choosen by the user
	QStringList keys;
	int row = 0;
	while (auto *item = ui->m_choosen_list->item(row))
	{
		keys.append(item->data(Qt::UserRole).toString());
		++row;
	}

	return keys;
}

/**
	@brief SummaryQueryWidget::availableKeys
	@return the key of every column this list can show, the chosen ones
	as much as the others: what a folio title may name as a variable
*/
QStringList SummaryQueryWidget::availableKeys() const
{
	QStringList keys;
	for (const auto item : std::as_const(m_items_list)) {
		keys.append(item->data(Qt::UserRole).toString());
	}

	return keys;
}

/**
	@brief SummaryQueryWidget::titleVariables
	@return every information this list holds, with the name it shows
	and the variable reading it in a sheet title
*/
QVector<TableVariables::Variable> SummaryQueryWidget::titleVariables() const
{
	QVector<TableVariables::Variable> variables;
	for (const auto item : std::as_const(m_items_list)) {
		variables << TableVariables::Variable{item->text(),
											  item->data(Qt::UserRole).toString()};
	}

	return variables;
}

/**
	@brief SummaryQueryWidget::on_m_available_list_itemDoubleClicked
	@param item
*/
void SummaryQueryWidget::on_m_available_list_itemDoubleClicked(QListWidgetItem *item)
{
	Q_UNUSED(item)
	on_m_add_pb_clicked();
}

/**
	@brief SummaryQueryWidget::on_m_choosen_list_itemDoubleClicked
	@param item
*/
void SummaryQueryWidget::on_m_choosen_list_itemDoubleClicked(QListWidgetItem *item)
{
	Q_UNUSED(item)
	on_m_remove_pb_clicked();
}

/**
	@brief SummaryQueryWidget::on_m_up_pb_clicked
*/
void SummaryQueryWidget::on_m_up_pb_clicked()
{
	auto row = ui->m_choosen_list->currentRow();
	if(row <= 0) {
		return;
	}

	auto *item = ui->m_choosen_list->takeItem(row);
	ui->m_choosen_list->insertItem(row-1, item);
	ui->m_choosen_list->setCurrentItem(item);

	updateQueryLine();
}

/**
	@brief SummaryQueryWidget::on_m_add_pb_clicked
*/
void SummaryQueryWidget::on_m_add_pb_clicked()
{
	if (auto *item = ui->m_available_list->takeItem(ui->m_available_list->currentRow())) {
		ui->m_choosen_list->addItem(item);
	}

	updateQueryLine();
}

/**
	@brief SummaryQueryWidget::on_m_remove_pb_clicked
*/
void SummaryQueryWidget::on_m_remove_pb_clicked()
{
	if (auto *item = ui->m_choosen_list->takeItem(ui->m_choosen_list->currentRow())) {
		ui->m_available_list->addItem(item);
	}

	updateQueryLine();
}

/**
	@brief SummaryQueryWidget::on_m_down_pb_clicked
*/
void SummaryQueryWidget::on_m_down_pb_clicked()
{
	auto row = ui->m_choosen_list->currentRow();
	if (row == -1) {
		return;
	}

	auto *item = ui->m_choosen_list->takeItem(row);
	ui->m_choosen_list->insertItem(row+1, item);
	ui->m_choosen_list->setCurrentItem(item);

	updateQueryLine();
}

/**
	@brief SummaryQueryWidget::on_m_edit_sql_query_cb_clicked
*/
void SummaryQueryWidget::on_m_edit_sql_query_cb_clicked()
{
	ui->m_user_query_le->setEnabled(ui->m_edit_sql_query_cb->isChecked());
	ui->m_info_widget->setDisabled(ui->m_edit_sql_query_cb->isChecked());

	if (ui->m_edit_sql_query_cb->isChecked() && !m_custom_query.isEmpty())
	{
		ui->m_user_query_le->setText(m_custom_query);
	}
	else if (!ui->m_edit_sql_query_cb->isChecked())
	{
		m_custom_query = ui->m_user_query_le->text();
		updateQueryLine();
	}
}

/**
	@brief SummaryQueryWidget::reset
	Clear this widget aka set to initial state
*/
void SummaryQueryWidget::reset()
{
		//Ugly hack to force to remove all selected infos
	while (auto item = ui->m_choosen_list->takeItem(0)) {
		ui->m_available_list->addItem(item);
	}
	ui->m_user_query_le->clear();
}

/**
	@brief SummaryQueryWidget::saveConfig
*/
void SummaryQueryWidget::saveConfig()
{
	QFile file_(QETApp::configDir() % "/summary.json");

	if (file_.open(QFile::ReadWrite))
	{
		QJsonDocument doc_(QJsonDocument::fromJson(file_.readAll()));
		QJsonObject root_object;

		if (!doc_.isEmpty())
		{
			root_object = doc_.object();
			if (root_object.contains(ui->m_config_gb->text())) {
				root_object.remove(ui->m_config_gb->text());
			}
		}

		QJsonObject object_;
		object_.insert("query", queryStr());
		object_.insert("group_headings", groupHeadings());
		root_object[ui->m_config_gb->text()] = object_;

		doc_.setObject(root_object);
		file_.resize(0);
		file_.write(doc_.toJson());
	}
}

/**
	@brief SummaryQueryWidget::loadConfig
*/
void SummaryQueryWidget::loadConfig()
{
	auto name = ui->m_config_gb->selectedText();
	if (name.isEmpty()) {
		return;
	}

	QFile file_(QETApp::configDir() % "/summary.json");
	if (!file_.open(QFile::ReadOnly)) {
		return;
	}

	QJsonDocument doc_(QJsonDocument::fromJson(file_.readAll()));
	QJsonObject object_ = doc_.object();

	auto value = object_.value(name);
	if (!value.isObject()) {
		return;
	}

	auto value_object = value.toObject();
	if (value_object.value("query").isString()) {
		setQuery(value_object.value("query").toString());
	}
		//a configuration saved before the tick box: off
	setGroupHeadings(value_object.value("group_headings").toBool());
}
