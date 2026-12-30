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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "workflowdialog.h"

#include "qetapp.h"
#include "qetmessagebox.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

using WorkflowPresets::Kind;

namespace {
	/// Plain enum: Qt takes roles as int
	enum Role {
		PathRole = Qt::UserRole,	///< settings file, or empty
		KindRole,
		AboutRole,
		OwnRole				///< the user saved it
	};
}

WorkflowDialog::WorkflowDialog(QWidget *parent) :
	QDialog(parent),
	m_list(new QListWidget(this)),
	m_about(new QLabel(this))
{
	setWindowTitle(tr("Workflow", "window title"));

	auto *layout = new QVBoxLayout(this);
	auto *intro = new QLabel(tr("Pick how you like to work. You can change "
			"any setting afterwards, and save the result here under a "
			"name of your own."), this);
	intro->setWordWrap(true);
	layout->addWidget(intro);

	m_list->setObjectName(QStringLiteral("workflowList"));
	layout->addWidget(m_list, 1);
	m_about->setObjectName(QStringLiteral("workflowAbout"));
	m_about->setWordWrap(true);
	m_about->setAlignment(Qt::AlignTop | Qt::AlignLeft);
	m_about->setMinimumHeight(3 * fontMetrics().lineSpacing());
	layout->addWidget(m_about);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	m_use = buttons->addButton(tr("Use"), QDialogButtonBox::AcceptRole);
	m_use->setObjectName(QStringLiteral("workflowUse"));
	m_use->setDefault(true);
	auto *save = buttons->addButton(tr("Save current settings as..."),
			QDialogButtonBox::ActionRole);
	save->setObjectName(QStringLiteral("workflowSave"));
	m_delete = buttons->addButton(tr("Delete"), QDialogButtonBox::ActionRole);
	m_delete->setObjectName(QStringLiteral("workflowDelete"));
	layout->addWidget(buttons);

	connect(m_list, &QListWidget::currentRowChanged,
			this, &WorkflowDialog::showPicked);
	connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(save, &QPushButton::clicked, this, &WorkflowDialog::saveCurrent);
	connect(m_delete, &QPushButton::clicked,
			this, &WorkflowDialog::deletePicked);

	fill();
	resize(520, 380);
}

QString WorkflowDialog::path() const
{
	return m_list->currentItem()->data(PathRole).toString();
}

Kind WorkflowDialog::kind() const
{
	return static_cast<Kind>(m_list->currentItem()->data(KindRole).toInt());
}

QString WorkflowDialog::name() const
{
	return m_list->currentItem()->text();
}

bool WorkflowDialog::isOwn() const
{
	return m_list->currentItem()
			&& m_list->currentItem()->data(OwnRole).toBool();
}

/**
	@brief WorkflowDialog::fill
	List the workflows, the user's own @p select selected
*/
void WorkflowDialog::fill(const QString &select)
{
	m_list->clear();
	const auto add = [this](const QString &name, const QString &about) {
		auto *item = new QListWidgetItem(name, m_list);
		item->setData(AboutRole, about);
		return item;
	};
	for (Kind kind : WorkflowPresets::kinds())
		add(WorkflowPresets::name(kind), WorkflowPresets::description(kind)
				+ QLatin1Char(' ')
				+ tr("Your other settings stay as they are."))
			->setData(KindRole, static_cast<int>(kind));
	int row = 0;
	for (const QString &name : WorkflowPresets::saved()) {
		auto *item = add(name, tr("A copy of your settings. To change it, use "
				"it, change your settings, and save them under "
				"the same name."));
		item->setData(PathRole, WorkflowPresets::file(name));
		item->setData(OwnRole, true);
			//Windows and macOS keep the case of the file replaced
		if (name == select || (!row
				&& !name.compare(select, Qt::CaseInsensitive)))
			row = m_list->row(item);
	}
	m_list->setCurrentRow(row);
}

void WorkflowDialog::showPicked()
{
	const auto *item = m_list->currentItem();
	m_use->setEnabled(item);
	m_delete->setEnabled(isOwn());
	m_about->setText(item ? item->data(AboutRole).toString() : QString());
}

void WorkflowDialog::saveCurrent()
{
	const QString saved = QETApp::saveWorkflow(this,
			isOwn() ? name() : QString());
	if (!saved.isEmpty()) fill(saved);
}

void WorkflowDialog::deletePicked()
{
	if (!isOwn() || QET::QetMessageBox::question(this,
			tr("Workflow", "window title"),
			tr("Delete the workflow “%1”?").arg(name()),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::No) != QMessageBox::Yes) return;
	if (!WorkflowPresets::remove(name()))
		QET::QetMessageBox::critical(this,
				tr("Workflow", "window title"),
				tr("Cannot delete “%1”.").arg(path()));
	fill();
}
