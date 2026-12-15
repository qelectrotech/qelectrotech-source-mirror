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
#include "terminalstripprojectconfigpage.h"
#include <qeticons.h>
#include <TerminalStrip/ui/terminalstriplayouteditor.h>
#include <qetproject.h>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

namespace
{
		//The width a drawn part of a strip does not exceed: wide enough
		//for one terminal with its texts, narrow enough to fit a folio
	constexpr int min_break_width{50};
	constexpr int max_break_width{5000};
	constexpr int default_break_width{300};
}

TerminalStripProjectConfigPage::TerminalStripProjectConfigPage(QETProject *project,
															   QWidget *parent) :
	ProjectConfigPage { project, parent }
{
	initWidgets();
}

QString TerminalStripProjectConfigPage::title() const {
	return tr("Terminal plan");
}

QIcon TerminalStripProjectConfigPage::icon() const {
	return QET::Icons::TerminalStrip;
}

void TerminalStripProjectConfigPage::initWidgets()
{
	m_layout_editor = new TerminalStripLayoutEditor{ project()->projectPropertiesHandler().terminalStripLayoutHandler().defaultLayout(),
													this };

		//The project database keeps the layout up to date
	connect(m_layout_editor, &TerminalStripLayoutEditor::layoutEdited,
			&project()->projectPropertiesHandler().terminalStripLayoutHandler(),
			&TerminalStripLayoutsHandler::changed);

	auto &handler_ = project()->projectPropertiesHandler().terminalStripLayoutHandler();

		//A strip longer than the width below is drawn in several parts
		//when it is placed on a folio
	m_break_check = new QCheckBox(tr("Break the terminal strip"), this);
	m_break_check->setToolTip(tr("A strip longer than the width below is placed "
								"as several drawings, each a part of its terminals. "
								"Without it the whole strip is always placed at once."));
	m_break_width_spin = new QSpinBox(this);
	m_break_width_spin->setRange(min_break_width, max_break_width);
	m_break_width_spin->setSuffix(tr(" px", "spinbox suffix of a width in pixels"));
	m_break_width_spin->setToolTip(tr("The width a part of a strip does not exceed. "
									 "The break falls after the last whole terminal "
									 "which fits."));
	m_break_check->setChecked(handler_.stripBreakEnabled());
	m_break_width_spin->setValue(handler_.stripBreakWidth() > 0 ? handler_.stripBreakWidth()
															   : default_break_width);
	m_break_width_spin->setEnabled(m_break_check->isChecked());
	connect(m_break_check, &QCheckBox::toggled,
			m_break_width_spin, &QWidget::setEnabled);

	auto break_layout_ = new QHBoxLayout;
	break_layout_->addWidget(m_break_check);
	break_layout_->addWidget(m_break_width_spin);
	break_layout_->addStretch();

	auto v_layout = new QVBoxLayout { this };
	v_layout->addLayout(break_layout_);
	v_layout->addWidget(m_layout_editor);
	setLayout(v_layout);
}

/**
 * @brief TerminalStripProjectConfigPage::applyProjectConf
 * Write the break of the strips back to the project
 */
void TerminalStripProjectConfigPage::applyProjectConf()
{
	project()->projectPropertiesHandler().terminalStripLayoutHandler().setStripBreak(
				m_break_check->isChecked(),
				m_break_width_spin->value());
}
