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
#include <qetapp.h>
#include <qetproject.h>
#include <ui/borderpropertieswidget.h>
#include <ui/titleblockpropertieswidget.h>
#include <utils/qetsettings.h>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QTabWidget>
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
		//and the user is asked to save it when the project is closed
	connect(m_layout_editor, &TerminalStripLayoutEditor::layoutEdited,
			this, [this] { project()->setModified(true); });

	auto &handler_ = project()->projectPropertiesHandler().terminalStripLayoutHandler();

		//A strip longer than the width below is drawn in several parts
		//when it is placed on a folio
	m_break_check = new QCheckBox(tr("Break the terminal strip"), this);
	m_break_check->setObjectName(QStringLiteral("m_break_check"));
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

		//The levels of a multi-level terminal are drawn foot first,
		//the way they are numbered: the project may ask for the other
		//order, the highest level at the left
	m_reverse_check = new QCheckBox(tr("Reverse the level order"), this);
	m_reverse_check->setObjectName(QStringLiteral("m_reverse_check"));
	m_reverse_check->setChecked(handler_.reverseLevels());
	m_reverse_check->setToolTip(tr(
		"Draw the levels of a multi-level terminal highest first, from "
		"the left, rather than foot first. The height of a level does "
		"not change with it: the foot of the block keeps its size and "
		"stands at the other end then."));
	auto reverse_layout_ = new QHBoxLayout;
	reverse_layout_->addWidget(m_reverse_check);
	reverse_layout_->addStretch();

	if (!QetSettings::stripPlanOwnSheet())
	{
		auto v_layout = new QVBoxLayout { this };
		v_layout->addLayout(break_layout_);
		v_layout->addLayout(reverse_layout_);
		v_layout->addWidget(m_layout_editor);
		setLayout(v_layout);
		return;
	}

	auto *drawing_ = new QWidget(this);
	auto *drawing_layout_ = new QVBoxLayout(drawing_);
	drawing_layout_->addLayout(break_layout_);
	drawing_layout_->addLayout(reverse_layout_);
	drawing_layout_->addWidget(m_layout_editor);

	auto *tabs_ = new QTabWidget(this);
	tabs_->addTab(drawing_, tr("Drawing"));
	tabs_->addTab(planSheetTab(), tr("Sheets"));
	auto *page_layout_ = new QVBoxLayout(this);
	page_layout_->addWidget(tabs_);
}

/**
 * @brief TerminalStripProjectConfigPage::setPaperPxPerMm
 * @param px_per_mm : pixels per millimetre, 0 for 96 dpi
 */
void TerminalStripProjectConfigPage::setPaperPxPerMm(qreal px_per_mm)
{
	if (m_plan_border) {
		m_plan_border->setPxPerMm(px_per_mm);
	}
}

/**
 * @brief TerminalStripProjectConfigPage::planSheetTab
 * @return the tab of the format and the title block of the sheets made for
 * the terminal plans. Without one of their own, it starts out with those
 * of every new sheet of the project.
 */
QWidget *TerminalStripProjectConfigPage::planSheetTab()
{
	const auto sheet_ = project()->projectPropertiesHandler()
			.terminalStripLayoutHandler().planSheet();

	m_plan_sheet_check = new QCheckBox(
			tr("Give the new sheets of the terminal plans their own format"), this);
	m_plan_sheet_check->setObjectName(QStringLiteral("m_plan_sheet_check"));
	m_plan_sheet_check->setChecked(sheet_.has_value());

	m_plan_border = new BorderPropertiesWidget(
			sheet_ ? sheet_->border : project()->defaultBorderProperties());
	const qreal px_per_mm_ = project()->paperPxPerMm();
	if (px_per_mm_ > 0) {
		m_plan_border->setPxPerMm(px_per_mm_);
	}
	auto title_block_ = sheet_ ? sheet_->title_block
							   : project()->defaultTitleBlockProperties();
		//The template comes from the project once it is in there: the
		//collection it was taken from can be missing on this computer
	if (project()->embeddedTitleBlockTemplatesCollection()->templates()
			.contains(title_block_.template_name)) {
		title_block_.collection = QET::Embedded;
	}
	m_plan_title_block = new TitleBlockPropertiesWidget(
			QList<TitleBlockTemplatesCollection *>{
				QETApp::commonTitleBlockTemplatesCollection(),
				QETApp::companyTitleBlockTemplatesCollection(),
				QETApp::customTitleBlockTemplatesCollection(),
				project()->embeddedTitleBlockTemplatesCollection()},
			title_block_, true, project());
		//The numberings are edited on another page
	if (auto *numbering_ = m_plan_title_block->findChild<QWidget *>(
				QStringLiteral("m_edit_autofolionum_pb"))) {
		numbering_->hide();
	}
	const auto show_size_ = [this] {
		m_plan_border->setTitleBlockSize(
				m_plan_title_block->currentTitleBlockHeight(),
				m_plan_title_block->currentTitleBlockEdge(),
				m_plan_title_block->currentTitleBlockAlign());
	};
	show_size_();
	connect(m_plan_title_block, &TitleBlockPropertiesWidget::titleBlockSizeChanged,
			m_plan_border, &BorderPropertiesWidget::setTitleBlockSize);

	auto *variables_ = new QLabel(tr(
			"The title, and the values of the title block, can name the plan "
			"of the sheet: %1").arg(QStringLiteral(
			"%{strip}, %{installation}, %{location}, %{label}")), this);
	variables_->setWordWrap(true);

	auto *format_ = new QWidget(this);
	format_->setEnabled(m_plan_sheet_check->isChecked());
	connect(m_plan_sheet_check, &QCheckBox::toggled,
			format_, &QWidget::setEnabled);
	auto *layout_ = new QVBoxLayout(format_);
	layout_->setContentsMargins(0, 0, 0, 0);
	layout_->addWidget(m_plan_border);
	layout_->addWidget(m_plan_title_block, 1);
	layout_->addWidget(variables_);

	auto *tab_ = new QWidget(this);
	auto *tab_layout_ = new QVBoxLayout(tab_);
	tab_layout_->addWidget(m_plan_sheet_check);
	tab_layout_->addWidget(format_, 1);
	return tab_;
}

/**
 * @brief TerminalStripProjectConfigPage::applyProjectConf
 * Write the break of the strips, and the sheets of their plans, back to
 * the project
 */
void TerminalStripProjectConfigPage::applyProjectConf()
{
	auto &handler_ = project()->projectPropertiesHandler().terminalStripLayoutHandler();

		//What this page writes into the project is an edit of it:
		//without saying so the project is not seen as changed when it
		//is closed, the question about saving never comes and the
		//setting is lost without a warning (review of #2319). The
		//break of the strips had the same fault before this page got
		//the order of the levels, so both are covered here.
	const bool break_was_ = handler_.stripBreakEnabled();
	const int width_was_ = handler_.stripBreakWidth();
	const bool order_was_ = handler_.reverseLevels();

	handler_.setStripBreak(m_break_check->isChecked(), m_break_width_spin->value());
	handler_.setReverseLevels(m_reverse_check->isChecked());

		//The width of a break which is off is no change: it is not
		//read until the break is on (see setStripBreak())
	const bool width_changed_ = handler_.stripBreakEnabled()
			&& handler_.stripBreakWidth() != width_was_;
	if (handler_.stripBreakEnabled() != break_was_
		|| width_changed_
		|| handler_.reverseLevels() != order_was_) {
		project()->setModified(true);
	}

	if (m_plan_sheet_check)
	{
		const auto was_ = handler_.planSheet();
		std::optional<TerminalPlanSheet> sheet_;
		if (m_plan_sheet_check->isChecked()) {
			sheet_ = TerminalPlanSheet{m_plan_border->properties(),
									   m_plan_title_block->properties()};
		}
		const bool same_ = sheet_ && was_
				? BorderProperties(was_->border) == sheet_->border
				  && TitleBlockProperties(was_->title_block) == sheet_->title_block
				: sheet_.has_value() == was_.has_value();
		if (!same_)
		{
			if (sheet_ && !sheet_->title_block.template_name.isEmpty())
			{
				auto &title_block_ = sheet_->title_block;
				const QString name_ = project()->integrateTitleBlock(title_block_);
				if (!name_.isEmpty()) {
					title_block_.template_name = name_;
					title_block_.collection = QET::Embedded;
				} else {
						//The user kept it out of the project: the
						//template stays the one it was
					const auto before_ = was_ ? was_->title_block
						: project()->defaultTitleBlockProperties();
					title_block_.template_name = before_.template_name;
					title_block_.collection = before_.collection;
				}
			}
			handler_.setPlanSheet(sheet_);
			project()->setModified(true);
		}
	}
}
