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

#include "configpage/projectconfigpages.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QTreeWidget>
#include <QVBoxLayout>

using WorkflowPresets::Kind;
using Standard = QETProject::DrawingStandard;

WorkflowDialog::WorkflowDialog(QWidget *parent) :
	QDialog(parent),
	m_kinds(new QButtonGroup(this)),
	m_standard(new QComboBox(this)),
	m_summary(new QLabel(this)),
	m_changes(new QTreeWidget(this))
{
	setWindowTitle(tr("Workflow", "window title"));

	auto *layout = new QVBoxLayout(this);
	auto *question = new QLabel(tr("How do you like to work? QElectroTech sets "
			"the options that belong together. Your project files are not changed: "
			"what is kept in a project is set for new projects only."), this);
	question->setWordWrap(true);
	layout->addWidget(question);

	for (Kind kind : WorkflowPresets::kinds()) {
		auto *button = new QRadioButton(WorkflowPresets::name(kind), this);
		auto *about = new QLabel(WorkflowPresets::description(kind), this);
		about->setWordWrap(true);
		about->setIndent(24);
		m_kinds->addButton(button, static_cast<int>(kind));
		layout->addWidget(button);
		layout->addWidget(about);
	}

	m_standard->setObjectName(QStringLiteral("workflowStandard"));
	const auto add = [this](const QString &text, Standard standard) {
		m_standard->addItem(text, static_cast<int>(standard));
	};
	add(ProjectMainConfigPage::tr("As before", "drawing standard"), Standard::AsBefore);
	add(ProjectMainConfigPage::tr("IEC", "drawing standard"), Standard::Iec);
		//NFPA changes nothing in a project yet: listed only for who has it
	if (WorkflowPresets::drawingStandard() == Standard::Nfpa)
		add(ProjectMainConfigPage::tr("NFPA", "drawing standard"), Standard::Nfpa);
	m_standard->setCurrentIndex(m_standard->findData(
			static_cast<int>(WorkflowPresets::drawingStandard())));
	auto *form = new QFormLayout();
	form->addRow(tr("Drawing standard for new projects:"), m_standard);
	layout->addLayout(form);

	m_summary->setObjectName(QStringLiteral("workflowSummary"));
	layout->addWidget(m_summary);
	m_changes->setObjectName(QStringLiteral("workflowChanges"));
	m_changes->setHeaderLabels({tr("Setting"), tr("Now"), tr("After")});
	m_changes->setSelectionMode(QAbstractItemView::NoSelection);
	m_changes->header()->setStretchLastSection(false);
	m_changes->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_changes->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	m_changes->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	layout->addWidget(m_changes, 1);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
	m_apply = buttons->addButton(tr("Apply"), QDialogButtonBox::AcceptRole);
	m_apply->setObjectName(QStringLiteral("workflowApply"));
	auto *undo = buttons->addButton(tr("Undo last workflow change"),
			QDialogButtonBox::ActionRole);
	undo->setObjectName(QStringLiteral("workflowUndo"));
	undo->setToolTip(tr("Puts back the settings the last Apply changed. "
			"Those you changed since then stay."));
	undo->setEnabled(WorkflowPresets::canUndo());
	layout->addWidget(buttons);

		//The way of working the settings already match, its drawing standard
		//too: with another one, picking it has something to propose
	for (Kind kind : WorkflowPresets::kinds())
		if (WorkflowPresets::changes(kind,
				WorkflowPresets::suggestedStandard(kind)).isEmpty()) {
			m_kinds->button(static_cast<int>(kind))->setChecked(true);
			break;
		}

	m_last_kind = m_kinds->checkedId();

	connect(m_kinds, &QButtonGroup::idClicked, this, &WorkflowDialog::pick);
		//A standard the user chose is kept whatever way of working follows
	connect(m_standard, QOverload<int>::of(&QComboBox::activated),
			this, [this]() { m_standard_chosen = true; });
	connect(m_standard, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, &WorkflowDialog::showChanges);
	connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
		WorkflowPresets::apply(kind(), standard());
		accept();
	});
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(undo, &QPushButton::clicked, this, [this]() {
		WorkflowPresets::undo();
		accept();
	});

	showChanges();
	resize(760, 680);
}

bool WorkflowDialog::picked() const
{
	return m_kinds->checkedButton();
}

Kind WorkflowDialog::kind() const
{
	return static_cast<Kind>(m_kinds->checkedId());
}

Standard WorkflowDialog::standard() const
{
	return static_cast<Standard>(m_standard->currentData().toInt());
}

/**
	@brief WorkflowDialog::pick
	A way of working was picked: propose its drawing standard, unless the
	user chose one, or picked again the one already shown
*/
void WorkflowDialog::pick()
{
	if (m_kinds->checkedId() == m_last_kind) return;
	m_last_kind = m_kinds->checkedId();
	if (!m_standard_chosen)
		m_standard->setCurrentIndex(m_standard->findData(static_cast<int>(
				WorkflowPresets::suggestedStandard(kind()))));
	showChanges();
}

/**
	@brief WorkflowDialog::showChanges
	List what Apply would change
*/
void WorkflowDialog::showChanges()
{
	m_changes->clear();
	m_standard->setEnabled(picked());
	const auto changes = picked()
			? WorkflowPresets::changes(kind(), standard())
			: QList<WorkflowPresets::Change>();
	m_apply->setEnabled(!changes.isEmpty());
	if (!picked()) {
		m_summary->setText(tr("Choose one to see what it changes."));
		return;
	}
	m_summary->setText(changes.isEmpty()
			? tr("Your settings are already like this.")
			: tr("%n setting(s) will change:", nullptr, int(changes.size())));

	QTreeWidgetItem *program = nullptr, *projects = nullptr;
	for (const auto &change : changes) {
		QTreeWidgetItem *&group = change.new_projects ? projects : program;
		if (!group) {
			group = new QTreeWidgetItem(m_changes, {change.new_projects
					? tr("New projects only") : tr("Every project you open")});
			group->setFirstColumnSpanned(true);
			group->setExpanded(true);
		}
		auto *item = new QTreeWidgetItem(group,
				{change.label, change.before, change.after});
		item->setToolTip(0, change.label);
	}
}
