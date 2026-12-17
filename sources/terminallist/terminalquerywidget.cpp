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
#include "terminalquerywidget.h"

#include "terminallistrows.h"
#include <factory/ui/tablevariables.h>
#include <qetapp.h>
#include <ui/configsaveloaderwidget.h>
#include <utils/qetsettings.h>

#include <QCheckBox>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include <QStringBuilder>

/**
	@brief TerminalQueryWidget::TerminalQueryWidget
	@param parent
*/
TerminalQueryWidget::TerminalQueryWidget(QWidget *parent) :
	QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);

	auto *lists = new QHBoxLayout;

	auto *left = new QVBoxLayout;
	left->addWidget(new QLabel(tr("Available columns"), this));
	m_available_list = new QListWidget(this);
	left->addWidget(m_available_list);

	auto *buttons = new QVBoxLayout;
	buttons->addStretch();
	auto make_button = [this](QStyle::StandardPixmap icon, const QString &tip) {
		auto *button = new QPushButton(this);
		button->setIcon(style()->standardIcon(icon));
		button->setToolTip(tip);
		return button;
	};
	auto *add_pb = make_button(QStyle::SP_ArrowRight, tr("Add the selected column"));
	auto *remove_pb = make_button(QStyle::SP_ArrowLeft, tr("Remove the selected column"));
	auto *up_pb = make_button(QStyle::SP_ArrowUp, tr("Move the selected column up"));
	auto *down_pb = make_button(QStyle::SP_ArrowDown, tr("Move the selected column down"));
	buttons->addWidget(add_pb);
	buttons->addWidget(remove_pb);
	buttons->addWidget(up_pb);
	buttons->addWidget(down_pb);
	buttons->addStretch();

	auto *right = new QVBoxLayout;
	right->addWidget(new QLabel(tr("Table columns"), this));
	m_choosen_list = new QListWidget(this);
	right->addWidget(m_choosen_list);

	lists->addLayout(left);
	lists->addLayout(buttons);
	lists->addLayout(right);
	layout->addLayout(lists);

		//The order the rows come in: the plan as it is drawn, or
		//terminal strip by terminal strip the way a fresh dialog has
		//it. Kept with the table, like the columns above, and the next
		//dialog starts where the last one was left
	m_plan_box = new QCheckBox(tr("Sort in plan order"), this);
	m_plan_box->setChecked(QetSettings::terminalListSortByPlan());
	layout->addWidget(m_plan_box);
		//Only a click of the user's: opening a dialog to look at a
		//table which was made the other way must not change what the
		//next one starts with
	connect(m_plan_box, &QCheckBox::clicked,
			this, &TerminalQueryWidget::rememberSortByPlan);

		//The saved column sets, one per name, the same way the cable
		//list and the summary keep theirs: a set of columns picked//once and given back under a name rather than picked again
	m_config_gb = new ConfigSaveLoaderWidget(this);
	layout->addWidget(m_config_gb);

	setMinimumSize(QSize(520, 420));

		//A fresh dialog opens with every column on the left, the way
		//the other lists do: what a table or an export starts with
		//when nothing has been picked is the default set of columns,
		//applied where the table or the file is made
	setUpItems();
	fillSavedQuery();

	connect(m_config_gb, &ConfigSaveLoaderWidget::saveClicked,
			this, &TerminalQueryWidget::saveConfig);
	connect(m_config_gb, &ConfigSaveLoaderWidget::loadClicked,
			this, &TerminalQueryWidget::loadConfig);

	connect(add_pb, &QPushButton::clicked, this, &TerminalQueryWidget::addField);
	connect(remove_pb, &QPushButton::clicked, this, &TerminalQueryWidget::removeField);
	connect(up_pb, &QPushButton::clicked, this, &TerminalQueryWidget::moveFieldUp);
	connect(down_pb, &QPushButton::clicked, this, &TerminalQueryWidget::moveFieldDown);

	connect(m_available_list, &QListWidget::itemDoubleClicked,
			this, &TerminalQueryWidget::onAvailableItemDoubleClicked);
	connect(m_choosen_list, &QListWidget::itemDoubleClicked,
			this, &TerminalQueryWidget::onChosenItemDoubleClicked);
}

/**
	@brief TerminalQueryWidget::~TerminalQueryWidget
*/
TerminalQueryWidget::~TerminalQueryWidget()
{
}

/**
	@brief TerminalQueryWidget::selectedKeys
	@return the chosen columns, in order
*/
QStringList TerminalQueryWidget::selectedKeys() const
{
	QStringList keys;
	int row = 0;
	while (auto *item = m_choosen_list->item(row))
	{
		keys.append(item->data(Qt::UserRole).toString());
		++row;
	}

	return keys;
}

/**
	@brief TerminalQueryWidget::setFields
	Put exactly these columns in the right list, in that order. Keys
	this list does not know are ignored, which is what keeps a file
	coming from a newer program readable here.
	@param fields
*/
void TerminalQueryWidget::setFields(const QStringList &fields)
{
		//Ugly hack to force to remove all chosen columns, the same way
		//SummaryQueryWidget::reset() does it
	while (auto *item = m_choosen_list->takeItem(0)) {
		m_available_list->addItem(item);
	}

	for (const QString &key : fields)
	{
		for (int row = 0; row < m_available_list->count(); ++row)
		{
			QListWidgetItem *item = m_available_list->item(row);
			if (item->data(Qt::UserRole).toString() == key) {
				m_available_list->takeItem(row);
				m_choosen_list->addItem(item);
				break;
			}
		}
	}
}

/**
	@brief TerminalQueryWidget::setSortByPlan
	@param by_plan true to have the rows follow the plan rather than the
	terminal strips
*/
void TerminalQueryWidget::setSortByPlan(bool by_plan)
{
	m_plan_box->setChecked(by_plan);
}

/**
	@brief TerminalQueryWidget::sortByPlan
	@return true when the rows should follow the plan
*/
bool TerminalQueryWidget::sortByPlan() const
{
	return m_plan_box->isChecked();
}

/**
	@brief TerminalQueryWidget::rememberSortByPlan
	Keep what the checkbox was left at, so that the next dialog which
	makes or edits such a list starts the way this one was left
*/
void TerminalQueryWidget::rememberSortByPlan()
{
	QetSettings::setTerminalListSortByPlan(m_plan_box->isChecked());
}

/**
	@brief TerminalQueryWidget::fillSavedQuery
	Fill the combo box of the saved configurations out of the file the
	other lists keep theirs in
*/
void TerminalQueryWidget::fillSavedQuery()
{
	QFile file(QETApp::configDir() % QStringLiteral("/terminal_list.json"));
	if (file.open(QFile::ReadOnly))
	{
		QJsonDocument jsd(QJsonDocument::fromJson(file.readAll()));
		QJsonObject jso = jsd.object();

		for (auto it = jso.begin() ; it != jso.end() ; ++it) {
			m_config_gb->addItem(it.key());
		}
	}
}

/**
	@brief TerminalQueryWidget::saveConfig
	Write the chosen columns under the name in the box, beside the
	sets saved before -- the same way CableQueryWidget::saveConfig()
	does it, so that one save never throws the other names away
*/
void TerminalQueryWidget::saveConfig()
{
	QFile file_(QETApp::configDir() % QStringLiteral("/terminal_list.json"));

	if (file_.open(QFile::ReadWrite))
	{
		QJsonDocument doc_(QJsonDocument::fromJson(file_.readAll()));
		QJsonObject root_object;

		if (!doc_.isEmpty())
		{
			root_object = doc_.object();
			if (root_object.contains(m_config_gb->text())) {
				root_object.remove(m_config_gb->text());
			}
		}

		QJsonObject object_;
		object_.insert(QStringLiteral("fields"),
					   selectedKeys().join(QLatin1Char(',')));
		root_object[m_config_gb->text()] = object_;

		doc_.setObject(root_object);
		file_.resize(0);
		file_.write(doc_.toJson());
	}
}

/**
	@brief TerminalQueryWidget::loadConfig
	Put the columns of the selected configuration back in the right
	list, in the order they were saved in
*/
void TerminalQueryWidget::loadConfig()
{
	auto name = m_config_gb->selectedText();
	if (name.isEmpty()) {
		return;
	}

	QFile file_(QETApp::configDir() % QStringLiteral("/terminal_list.json"));
	if (!file_.open(QFile::ReadOnly)) {
		return;
	}

	QJsonDocument doc_(QJsonDocument::fromJson(file_.readAll()));
	QJsonObject object_ = doc_.object();

	auto value = object_.value(name);
	if (!value.isObject()) {
		return;
	}

	auto fields = value.toObject().value(QStringLiteral("fields"));
	if (fields.isString()) {
		setFields(fields.toString().split(QLatin1Char(','), Qt::SkipEmptyParts));
	}
}

/**
	@brief TerminalQueryWidget::setUpItems
	Fill the available list with every column the list offers and leave
	them there: what a table or an export starts with when nothing has
	been picked is the default set of columns, applied where the table or
	the file is made.
*/
void TerminalQueryWidget::setUpItems()
{
	for (const TerminalList::Column &column : TerminalList::allColumns())
	{
		auto *item = new QListWidgetItem(column.label, m_available_list);
		item->setData(Qt::UserRole, column.key);
	}
}

/**
	@brief TerminalQueryWidget::showTitleVariables
	Write the variable of every column this list holds behind its name,
	so that a person typing a sheet title knows what to write. Only the
	"Add a table" dialog asks for it: the same list picks the columns
	of a CSV export, where the variable means nothing.
*/
void TerminalQueryWidget::showTitleVariables()
{
	for (QListWidget *list : {m_available_list, m_choosen_list}) {
		for (int row = 0 ; row < list->count() ; ++row) {
			auto *item = list->item(row);
			TableVariables::annotate(item, item->data(Qt::UserRole).toString());
		}
	}
}

/**
	@brief TerminalQueryWidget::onAvailableItemDoubleClicked
	@param item
*/
void TerminalQueryWidget::onAvailableItemDoubleClicked(QListWidgetItem *item)
{
	Q_UNUSED(item)
	addField();
}

/**
	@brief TerminalQueryWidget::onChosenItemDoubleClicked
	@param item
*/
void TerminalQueryWidget::onChosenItemDoubleClicked(QListWidgetItem *item)
{
	Q_UNUSED(item)
	removeField();
}

/**
	@brief TerminalQueryWidget::addField
*/
void TerminalQueryWidget::addField()
{
	if (auto *item = m_available_list->takeItem(m_available_list->currentRow())) {
		m_choosen_list->addItem(item);
	}
}

/**
	@brief TerminalQueryWidget::removeField
*/
void TerminalQueryWidget::removeField()
{
	if (auto *item = m_choosen_list->takeItem(m_choosen_list->currentRow())) {
		m_available_list->addItem(item);
	}
}

/**
	@brief TerminalQueryWidget::moveFieldUp
*/
void TerminalQueryWidget::moveFieldUp()
{
	auto row = m_choosen_list->currentRow();
	if (row <= 0) {
		return;
	}

	auto *item = m_choosen_list->takeItem(row);
	m_choosen_list->insertItem(row - 1, item);
	m_choosen_list->setCurrentItem(item);
}

/**
	@brief TerminalQueryWidget::moveFieldDown
*/
void TerminalQueryWidget::moveFieldDown()
{
	auto row = m_choosen_list->currentRow();
	if (row == -1) {
		return;
	}

	auto *item = m_choosen_list->takeItem(row);
	m_choosen_list->insertItem(row + 1, item);
	m_choosen_list->setCurrentItem(item);
}
