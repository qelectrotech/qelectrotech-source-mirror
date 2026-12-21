// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "circuitdialogs.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
	QTableWidgetItem *readOnly(const QString &text)
	{
		auto *item = new QTableWidgetItem(text);
		item->setFlags(item->flags() & ~Qt::ItemIsEditable);
		return item;
	}
}

CircuitInstanceDialog::CircuitInstanceDialog(const CircuitSet &circuits, QWidget *parent) :
	QDialog(parent),
	m_circuits(circuits),
	m_uuid(QUuid::createUuid())
{
	setWindowTitle(tr("Insert circuit instance"));
	auto *layout = new QVBoxLayout(this);
	auto *form = new QFormLayout();
	m_type = new QComboBox(this);
	m_value_set = new QComboBox(this);
	m_designation = new QLineEdit(this);
	m_designation->setPlaceholderText(tr("for example A3"));
	form->addRow(tr("Circuit type:"), m_type);
	form->addRow(tr("Value set:"), m_value_set);
	form->addRow(tr("Designation:"), m_designation);
	layout->addLayout(form);

	auto *values_label = new QLabel(tr("Values of this instance (written as ${name} in the type's texts):"), this);
	values_label->setWordWrap(true);
	layout->addWidget(values_label);
	m_values = new QTableWidget(0, 2, this);
	m_values->setHorizontalHeaderLabels({tr("Variable"), tr("Value")});
	m_values->horizontalHeader()->setStretchLastSection(true);
	m_values->verticalHeader()->hide();
	layout->addWidget(m_values);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	m_ok = buttons->button(QDialogButtonBox::Ok);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	connect(m_type, &QComboBox::currentIndexChanged, this, &CircuitInstanceDialog::typeChanged);
	connect(m_value_set, &QComboBox::currentIndexChanged, this, &CircuitInstanceDialog::valueSetChanged);
		//A value typed here stays when another value set is picked
	connect(m_values, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
		if (m_filling || item->column() != 1) return;
		if (QTableWidgetItem *name = m_values->item(item->row(), 0)) {
			m_typed.insert(name->text(), item->text());
		}
	});
	fillTypes();
		//What changes from one instance to the next
	m_designation->setFocus();
}

void CircuitInstanceDialog::fillTypes()
{
	m_type->clear();
	for (const CircuitType &type : std::as_const(m_circuits.types)) {
		m_type->addItem(type.name, type.uuid);
	}
	m_ok->setEnabled(m_type->count() > 0);
	typeChanged();
}

const CircuitType *CircuitInstanceDialog::type() const
{
	return m_circuits.type(m_type->currentData().toUuid());
}

void CircuitInstanceDialog::typeChanged()
{
	const QSignalBlocker blocker(m_value_set);
	m_typed.clear();
	m_value_set->clear();
	m_value_set->addItem(tr("(defaults)"), QString());
	if (const CircuitType *t = type()) {
		for (const CircuitValueSet &set : t->value_sets) {
			m_value_set->addItem(set.name, set.name);
		}
		if (m_value_set->count() > 1) m_value_set->setCurrentIndex(1);
	}
	valueSetChanged();
}

void CircuitInstanceDialog::valueSetChanged()
{
	const QScopedValueRollback<bool> filling(m_filling, true);
	m_values->setRowCount(0);
	const CircuitType *t = type();
	if (!t) return;
	CircuitInstance shown;
	shown.value_set = m_value_set->currentData().toString();
	for (const CircuitVariable &variable : t->variables) {
		const int row = m_values->rowCount();
		m_values->insertRow(row);
		m_values->setItem(row, 0, readOnly(variable.name));
		m_values->setItem(row, 1, new QTableWidgetItem(
							  m_typed.contains(variable.name) ? m_typed.value(variable.name)
															  : shown.value(*t, variable.name)));
	}
}

CircuitInstance CircuitInstanceDialog::instance() const
{
	CircuitInstance instance;
	const CircuitType *t = type();
	if (!t) return instance;
	instance.uuid = m_uuid;
	instance.type = t->uuid;
	instance.type_version = t->version;
	instance.value_set = m_value_set->currentData().toString();
	instance.designation = m_designation->text().trimmed();
		//Only what differs from the value set is the instance's own
	for (int row = 0 ; row < m_values->rowCount() ; ++row) {
		const QString name = m_values->item(row, 0)->text();
		const QString value = m_values->item(row, 1)->text();
		if (value != instance.value(*t, name)) {
			instance.values.append({name, value});
		}
	}
	return instance;
}

void CircuitInstanceDialog::setType(const QUuid &type)
{
	const int index = m_type->findData(type);
	if (index >= 0) m_type->setCurrentIndex(index);
}

void CircuitInstanceDialog::setValueSet(const QString &name)
{
	const int index = m_value_set->findData(name);
	if (index >= 0) m_value_set->setCurrentIndex(index);
}

void CircuitInstanceDialog::setDesignation(const QString &designation)
{
	m_designation->setText(designation);
}

void CircuitInstanceDialog::setValue(const QString &variable, const QString &value)
{
	for (int row = 0 ; row < m_values->rowCount() ; ++row) {
		if (m_values->item(row, 0)->text() == variable) {
			m_values->item(row, 1)->setText(value);
		}
	}
}

CircuitTypesDialog::CircuitTypesDialog(const CircuitSet &circuits, QWidget *parent) :
	QDialog(parent),
	m_circuits(circuits)
{
	setWindowTitle(tr("Circuit types"));
	resize(720, 420);
	auto *layout = new QVBoxLayout(this);
	auto *columns = new QHBoxLayout();
	layout->addLayout(columns, 1);

	auto *left = new QVBoxLayout();
	m_types = new QListWidget(this);
	left->addWidget(m_types, 1);
	auto *rename = new QPushButton(tr("Rename..."), this);
	m_delete = new QPushButton(tr("Delete"), this);
	left->addWidget(rename);
	left->addWidget(m_delete);
	columns->addLayout(left);

	auto *right = new QVBoxLayout();
	m_usage = new QLabel(this);
	m_usage->setWordWrap(true);
	right->addWidget(m_usage);
	auto *tabs = new QTabWidget(this);

	auto *sets_page = new QWidget(this);
	auto *sets_layout = new QVBoxLayout(sets_page);
	auto *sets_help = new QLabel(tr("A row per variable, a column per value set. Part numbers "
									 "and quantities are variables like any other."), sets_page);
	sets_help->setWordWrap(true);
	sets_layout->addWidget(sets_help);
	m_sets = new QTableWidget(sets_page);
	m_sets->horizontalHeader()->setStretchLastSection(true);
	sets_layout->addWidget(m_sets, 1);
	auto *set_buttons = new QHBoxLayout();
	auto *add_set = new QPushButton(tr("Add value set..."), sets_page);
	m_remove_set = new QPushButton(tr("Remove value set"), sets_page);
	set_buttons->addWidget(add_set);
	set_buttons->addWidget(m_remove_set);
	set_buttons->addStretch();
	sets_layout->addLayout(set_buttons);
	tabs->addTab(sets_page, tr("Value sets"));

	m_ports = new QTableWidget(0, 2, this);
	m_ports->setHorizontalHeaderLabels({tr("Port"), tr("Symbol terminal")});
	m_ports->horizontalHeader()->setStretchLastSection(true);
	tabs->addTab(m_ports, tr("Ports"));
	right->addWidget(tabs, 1);
	columns->addLayout(right, 1);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
		storeShownType();
		accept();
	});
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	connect(m_types, &QListWidget::currentRowChanged, this, [this](int row) {
		if (m_filling) return;
		storeShownType();
		showType(row);
	});
	connect(rename, &QPushButton::clicked, this, &CircuitTypesDialog::renameType);
	connect(m_delete, &QPushButton::clicked, this, &CircuitTypesDialog::deleteType);
	connect(add_set, &QPushButton::clicked, this, &CircuitTypesDialog::addValueSet);
	connect(m_remove_set, &QPushButton::clicked, this, &CircuitTypesDialog::removeValueSet);
		//Remove value set removes the set whose column is chosen, never
		//one the user did not point at
	connect(m_sets, &QTableWidget::currentCellChanged, this, [this](int, int column) {
		m_remove_set->setEnabled(m_shown >= 0 && column >= 1);
	});
	fillTypeList();
}

CircuitSet CircuitTypesDialog::circuits() const
{
	return m_circuits;
}

void CircuitTypesDialog::fillTypeList()
{
	m_filling = true;
	m_types->clear();
	for (const CircuitType &type : std::as_const(m_circuits.types)) {
		m_types->addItem(type.name);
	}
	m_filling = false;
	m_shown = -1;
	if (m_types->count()) m_types->setCurrentRow(0);
	showType(m_types->currentRow());
}

void CircuitTypesDialog::showType(int row)
{
	m_shown = row;
	m_sets->clear();
	m_sets->setRowCount(0);
	m_sets->setColumnCount(0);
	m_ports->setRowCount(0);
	const bool valid = row >= 0 && row < m_circuits.types.size();
	m_delete->setEnabled(valid);
	m_remove_set->setEnabled(valid && m_sets->columnCount() > 1);
	if (!valid) {
		m_usage->setText(tr("No circuit type yet: select part of a folio and use Make circuit type."));
		return;
	}
	const CircuitType &type = m_circuits.types.at(row);
	int used = 0;
	for (const CircuitInstance &instance : std::as_const(m_circuits.instances)) {
		if (instance.type == type.uuid) ++used;
	}
	m_usage->setText(tr("%1: %n instance(s), version %2.", nullptr, used).arg(type.name).arg(type.version));

	QStringList headers{tr("Default")};
	for (const CircuitValueSet &set : type.value_sets) headers << set.name;
	m_sets->setColumnCount(int(headers.size()));
	m_sets->setHorizontalHeaderLabels(headers);
	QStringList rows;
	for (const CircuitVariable &variable : type.variables) rows << variable.name;
	m_sets->setRowCount(int(rows.size()));
	m_sets->setVerticalHeaderLabels(rows);
	for (int r = 0 ; r < type.variables.size() ; ++r) {
		m_sets->setItem(r, 0, new QTableWidgetItem(type.variables.at(r).default_value));
		for (int c = 0 ; c < type.value_sets.size() ; ++c) {
			m_sets->setItem(r, c + 1, new QTableWidgetItem(
								type.value_sets.at(c).value(type.variables.at(r).name)));
		}
	}
	m_remove_set->setEnabled(m_sets->currentColumn() >= 1);

	for (const CircuitPort &port : type.ports) {
		const int r = m_ports->rowCount();
		m_ports->insertRow(r);
		m_ports->setItem(r, 0, new QTableWidgetItem(port.name));
		m_ports->setItem(r, 1, readOnly(port.item + QLatin1Char(':')
										+ (port.terminal_name.isEmpty() ? port.terminal.toString()
																		: port.terminal_name)));
	}
}

void CircuitTypesDialog::storeShownType()
{
	if (m_shown < 0 || m_shown >= m_circuits.types.size()) return;
	CircuitType &type = m_circuits.types[m_shown];
	for (int r = 0 ; r < type.variables.size() && r < m_sets->rowCount() ; ++r) {
		if (QTableWidgetItem *item = m_sets->item(r, 0)) type.variables[r].default_value = item->text();
		for (int c = 0 ; c < type.value_sets.size() && c + 1 < m_sets->columnCount() ; ++c) {
			if (QTableWidgetItem *item = m_sets->item(r, c + 1)) {
				type.value_sets[c].setValue(type.variables.at(r).name, item->text());
			}
		}
	}
	for (int r = 0 ; r < type.ports.size() && r < m_ports->rowCount() ; ++r) {
		if (QTableWidgetItem *item = m_ports->item(r, 0)) type.ports[r].name = item->text();
	}
}

void CircuitTypesDialog::addValueSet()
{
	if (m_shown < 0) return;
	storeShownType();
	bool ok = false;
	const QString name = QInputDialog::getText(this, tr("Add value set"), tr("Name of the value set:"),
											   QLineEdit::Normal, QString(), &ok).trimmed();
	if (!ok || name.isEmpty()) return;
	CircuitType &type = m_circuits.types[m_shown];
	if (type.valueSet(name)) {
		QMessageBox::information(this, tr("Add value set"), tr("This type already has a value set named %1.").arg(name));
		return;
	}
	CircuitValueSet set;
	set.name = name;
	for (const CircuitVariable &variable : type.variables) set.values.append({variable.name, variable.default_value});
	type.value_sets.append(set);
	showType(m_shown);
}

void CircuitTypesDialog::removeValueSet()
{
	if (m_shown < 0) return;
	storeShownType();
	CircuitType &type = m_circuits.types[m_shown];
	const int column = m_sets->currentColumn() - 1;
	if (column < 0 || column >= type.value_sets.size()) return;
	for (const CircuitInstance &instance : std::as_const(m_circuits.instances)) {
		if (instance.type == type.uuid
				&& instance.value_set == type.value_sets.at(column).name) {
			QMessageBox::information(this, tr("Remove value set"),
									 tr("Instances still use the value set \"%1\". Detach them "
										"first, or keep the set.").arg(type.value_sets.at(column).name));
			return;
		}
	}
	type.value_sets.removeAt(column);
	showType(m_shown);
}

void CircuitTypesDialog::renameType()
{
	if (m_shown < 0) return;
	storeShownType();
	bool ok = false;
	const QString name = QInputDialog::getText(this, tr("Rename circuit type"), tr("Name:"),
											   QLineEdit::Normal, m_circuits.types.at(m_shown).name, &ok).trimmed();
	if (!ok || name.isEmpty()) return;
	for (int i = 0 ; i < m_circuits.types.size() ; ++i) {
		if (i != m_shown && m_circuits.types.at(i).name == name) {
			QMessageBox::information(this, tr("Rename circuit type"),
									 tr("The project already has a circuit type named %1.").arg(name));
			return;
		}
	}
	m_circuits.types[m_shown].name = name;
	m_types->item(m_shown)->setText(name);
	showType(m_shown);
}

void CircuitTypesDialog::deleteType()
{
	if (m_shown < 0) return;
	const QUuid uuid = m_circuits.types.at(m_shown).uuid;
	for (const CircuitInstance &instance : std::as_const(m_circuits.instances)) {
		if (instance.type == uuid) {
			QMessageBox::information(this, tr("Delete circuit type"),
									 tr("Instances of this type are still in the project. Detach "
										"them first: their drawing stays as ordinary drawing."));
			return;
		}
	}
	m_circuits.types.removeAt(m_shown);
	fillTypeList();
}
