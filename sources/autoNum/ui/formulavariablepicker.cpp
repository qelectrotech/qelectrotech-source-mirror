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
#include "formulavariablepicker.h"

#include <QAction>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace autonum;

namespace
{
		/// "fx", drawn in the field's own text colour so a dark theme works
	QIcon fxIcon(const QWidget *widget)
	{
		const qreal ratio = widget->devicePixelRatioF();
		const int size = 16;
		QPixmap pixmap(QSize(size, size) * ratio);
		pixmap.setDevicePixelRatio(ratio);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::TextAntialiasing);
		painter.setPen(widget->palette().color(QPalette::Text));
		QFont font = widget->font();
		font.setItalic(true);
		font.setBold(true);
		font.setPixelSize(12);
		painter.setFont(font);
		painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter,
						 QStringLiteral("fx"));
		return QIcon(pixmap);
	}
}

/**
	@brief FormulaVariablePicker::attach
	@param edit the formula field
	@param use what the formula is for, which decides what is listed
*/
void FormulaVariablePicker::attach(QLineEdit *edit, FormulaUse use)
{
	if (!edit) {
		return;
	}
	QAction *action = edit->addAction(fxIcon(edit), QLineEdit::TrailingPosition);
	action->setToolTip(tr("Choose a variable, and see what the formula gives"));
	QPointer<FormulaVariablePicker> open;
	connect(action, &QAction::triggered, edit, [edit, use, open]() mutable {
		if (!open) {
			open = new FormulaVariablePicker(edit, use, edit->window());
			open->setAttribute(Qt::WA_DeleteOnClose);
		}
		open->show();
		open->raise();
		open->activateWindow();
	});
}

FormulaVariablePicker::FormulaVariablePicker(QLineEdit *target,
											 FormulaUse use,
											 QWidget *parent) :
	QDialog(parent, Qt::Tool),
	m_target(target),
	m_use(use),
	m_variables(formulaVariables(use))
{
	setWindowTitle(tr("Variables"));

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(new QLabel(
		tr("Variables that work in %1. Double-click one to add it to the "
		   "formula at the cursor.").arg(formulaUseName(use)), this));
	static_cast<QLabel *>(layout->itemAt(0)->widget())->setWordWrap(true);

	m_tree = new QTreeWidget(this);
	m_tree->setColumnCount(3);
	m_tree->setHeaderLabels({tr("Name"), tr("Type"), tr("Gives, for example")});
	m_tree->setRootIsDecorated(true);
	m_tree->setUniformRowHeights(true);
	QTreeWidgetItem *group_item = nullptr;
	QString group;
	for (int i = 0; i < m_variables.size(); ++i) {
		const FormulaVariable &v = m_variables.at(i);
		if (!group_item || v.group != group) {
			group = v.group;
			group_item = new QTreeWidgetItem(m_tree, {group});
			QFont font = group_item->font(0);
			font.setBold(true);
			group_item->setFont(0, font);
			group_item->setFlags(Qt::ItemIsEnabled);
		}
		auto *item = new QTreeWidgetItem(
					group_item,
					{v.label, v.numbered ? v.token + QStringLiteral("N") : v.token, v.example});
		item->setData(0, Qt::UserRole, i);
		item->setToolTip(0, v.description);
		item->setToolTip(1, v.description);
	}
	m_tree->expandAll();
	m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	m_tree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
	layout->addWidget(m_tree, 1);

	m_description = new QLabel(this);
	m_description->setWordWrap(true);
	m_description->setMinimumHeight(fontMetrics().height() * 2);
	layout->addWidget(m_description);

	auto *number_row = new QHBoxLayout;
	m_number_label = new QLabel(tr("Counter number in the numbering rule:"), this);
	m_number = new QSpinBox(this);
	m_number->setRange(1, 99);
	number_row->addWidget(m_number_label);
	number_row->addWidget(m_number);
	number_row->addStretch();
	m_insert = new QPushButton(tr("Insert"), this);
	m_insert->setDefault(true);
	number_row->addWidget(m_insert);
	layout->addLayout(number_row);

	auto *line = new QFrame(this);
	line->setFrameShape(QFrame::HLine);
	line->setFrameShadow(QFrame::Sunken);
	layout->addWidget(line);

	m_formula = new QLabel(this);
	m_formula->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_result = new QLabel(this);
	m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_warning = new QLabel(this);
	m_warning->setWordWrap(true);
	m_warning->setStyleSheet(QStringLiteral("color: #c0392b;"));
	layout->addWidget(m_formula);
	layout->addWidget(m_result);
	layout->addWidget(m_warning);

	connect(m_tree, &QTreeWidget::itemSelectionChanged,
			this, &FormulaVariablePicker::updateSelection);
	connect(m_tree, &QTreeWidget::itemDoubleClicked,
			this, [this](QTreeWidgetItem *item) {
		m_tree->setCurrentItem(item);
		insertSelected();
	});
	connect(m_insert, &QPushButton::clicked,
			this, &FormulaVariablePicker::insertSelected);
	if (m_target) {
			// the field can go away while the picker is open (a docked
			// panel is rebuilt when the selection changes)
		connect(m_target, &QObject::destroyed, this, &QWidget::close);
		connect(m_target, &QLineEdit::textChanged,
				this, &FormulaVariablePicker::updatePreview);
	}
	updateSelection();
	updatePreview();
	resize(620, 520);
}

const FormulaVariable *FormulaVariablePicker::selectedVariable() const
{
	const auto items = m_tree->selectedItems();
	if (items.isEmpty()) {
		return nullptr;
	}
	const QVariant index = items.first()->data(0, Qt::UserRole);
	return index.isValid() ? &m_variables.at(index.toInt()) : nullptr;
}

void FormulaVariablePicker::updateSelection()
{
	const FormulaVariable *v = selectedVariable();
	m_description->setText(v ? v->description : QString());
	m_insert->setEnabled(v != nullptr);
	m_number_label->setVisible(v && v->numbered);
	m_number->setVisible(v && v->numbered);
}

void FormulaVariablePicker::insertSelected()
{
	const FormulaVariable *v = selectedVariable();
	if (!v || !m_target || !m_target->isEnabled()) {
		return;
	}
	m_target->insert(v->text(m_number->value()));
	m_target->setFocus();
}

void FormulaVariablePicker::updatePreview()
{
	const QString formula = m_target ? m_target->text() : QString();
	m_formula->setText(tr("Formula: %1").arg(formula.isEmpty() ? tr("(empty)") : formula));
	m_result->setText(formula.isEmpty()
					  ? QString()
					  : tr("Gives, with example values: %1")
						.arg(previewFormula(formula, m_use)));

	const QStringList misplaced = misplacedVariables(formula, m_use);
	QStringList lines;
	for (const QString &text : misplaced) {
			// the number of a counter does not change where it works
		QString where;
		for (const FormulaVariable &v : formulaVariables()) {
			QString token = text;
			if (v.numbered) {
				while (!token.isEmpty() && token.at(token.size() - 1).isDigit()) {
					token.chop(1);
				}
			}
			if (v.token == token) {
				QStringList names;
				for (FormulaUse use : {FormulaUse::ElementLabel,
									   FormulaUse::WireText,
									   FormulaUse::Reference,
									   FormulaUse::FolioNumber}) {
					if (v.worksIn(use)) {
						names << formulaUseName(use);
					}
				}
				where = names.join(tr(", "));
				break;
			}
		}
		lines << tr("%1 does not work here: it works in %2.").arg(text, where);
	}
	m_warning->setText(lines.join(QLatin1Char('\n')));
	m_warning->setVisible(!lines.isEmpty());
}
