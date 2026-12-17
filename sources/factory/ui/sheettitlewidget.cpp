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
#include "sheettitlewidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

/**
	@brief SheetTitleWidget::SheetTitleWidget
	@param parent
*/
SheetTitleWidget::SheetTitleWidget(QWidget *parent) :
	QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	auto *row = new QHBoxLayout;
	auto *label = new QLabel(tr("Sheet title:"), this);
	const QString tip = tr("The title of every sheet this is put on, in the "
						   "sheet's properties. Leave it empty to leave the "
						   "titles as they are.");
	label->setToolTip(tip);

	m_title_le = new QLineEdit(this);
	m_title_le->setObjectName(QStringLiteral("m_folio_title_le"));
	m_title_le->setToolTip(tip);

	m_insert_variable_cb = new QCheckBox(tr("Insert variable"), this);
	m_insert_variable_cb->setObjectName(QStringLiteral("m_insert_variable_cb"));

	m_variable_cb = new QComboBox(this);
	m_variable_cb->setObjectName(QStringLiteral("m_folio_title_variables"));
	m_variable_cb->setToolTip(tr("The variables take the value of the first row "
								 "of the sheet they are read on."));
	m_variable_cb->setEnabled(false);
	m_variable_cb->setSizeAdjustPolicy(QComboBox::AdjustToContents);

	m_warning = new QLabel(this);
	m_warning->setObjectName(QStringLiteral("m_folio_title_warning"));
	m_warning->setWordWrap(true);
	m_warning->setVisible(false);

	row->addWidget(label);
	row->addWidget(m_title_le, 1);
	row->addWidget(m_insert_variable_cb);
	row->addWidget(m_variable_cb);
	layout->addLayout(row);
	layout->addWidget(m_warning);

	connect(m_insert_variable_cb, &QCheckBox::toggled,
			m_variable_cb, &QComboBox::setEnabled);
	connect(m_variable_cb, &QComboBox::activated, this, [this](int index) {
		const QString key = m_variable_cb->itemData(index).toString();
		if (!key.isEmpty()) {
			insertVariable(TableVariables::name(key));
		}
			//Nothing chosen, so that the same variable can be picked
			//again
		m_variable_cb->setCurrentIndex(-1);
	});
	connect(m_title_le, &QLineEdit::textChanged,
			this, &SheetTitleWidget::checkVariables);
}

/**
	@brief SheetTitleWidget::title
	@return the sheet title as it was typed, without the spaces around
	it: an empty string means the sheets keep the title they have
*/
QString SheetTitleWidget::title() const
{
	return m_title_le ? m_title_le->text().trimmed() : QString();
}

/**
	@brief SheetTitleWidget::setTitle
	@param title
*/
void SheetTitleWidget::setTitle(const QString &title)
{
	if (m_title_le) {
		m_title_le->setText(title);
	}
}

/**
	@brief SheetTitleWidget::setVariables
	Offer @p variables in the dropdown: the names the table gives
	those informations, translated, and the variables reading them,
	never translated -- they are what a person types.
	@param variables
*/
void SheetTitleWidget::setVariables(const QVector<TableVariables::Variable> &variables)
{
	m_variable_cb->clear();
	m_offered_keys.clear();
	for (const auto &variable : variables) {
		const QString token = TableVariables::name(variable.key);
		m_variable_cb->addItem(variable.name.isEmpty()
							   ? token
							   : variable.name + QStringLiteral("  (")
								 + token + QLatin1Char(')'),
							   variable.key);
		m_offered_keys << variable.key;
	}
	const bool offered = !m_offered_keys.isEmpty();
	m_insert_variable_cb->setVisible(offered);
	m_variable_cb->setVisible(offered);
		//Nothing chosen: a dropdown which shows its first entry looks
		//as though that one was picked, and nothing happens until a
		//person actually clicks an entry
	m_variable_cb->setCurrentIndex(-1);
	m_variable_cb->setPlaceholderText(tr("No variable"));
}

/**
	@brief SheetTitleWidget::insertVariable
	Write @p variable into the field at the cursor, with a space in
	front of it when the text before the cursor needs one.
	@param variable
*/
void SheetTitleWidget::insertVariable(const QString &variable)
{
	if (!m_title_le) {
		return;
	}
	const QString text = m_title_le->text();
	const int at = m_title_le->cursorPosition();
	const bool space = at > 0 && !text.at(at - 1).isSpace();
	m_title_le->insert((space ? QStringLiteral(" ") : QString()) + variable);
}

/**
	@brief SheetTitleWidget::checkVariables
	Say which variable of @p title this list does not have, so that a
	person typing one by hand sees at once that nothing will read it,
	rather than finding the text back on the sheet.
	@param title what the field holds now
*/
void SheetTitleWidget::checkVariables(const QString &title)
{
	if (!m_warning) {
		return;
	}
	QString unknown;
	for (const QString &key : TableVariables::keysIn(title)) {
		if (!m_offered_keys.contains(key, Qt::CaseInsensitive)) {
			unknown = TableVariables::name(key);
			break;
		}
	}
	m_warning->setVisible(!unknown.isEmpty());
	m_warning->setText(unknown.isEmpty()
					   ? QString()
					   : tr("%1 is not one of this list's informations.")
						 .arg(unknown));
}
