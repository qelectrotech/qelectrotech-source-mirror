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
#ifndef TERMINALSTRIPPROJECTCONFIGPAGE_H
#define TERMINALSTRIPPROJECTCONFIGPAGE_H

#include <ui/configpage/projectconfigpages.h>

class QCheckBox;
class QSpinBox;
class TerminalStripLayoutEditor;
class BorderPropertiesWidget;
class TitleBlockPropertiesWidget;

class TerminalStripProjectConfigPage : public ProjectConfigPage
{
		Q_OBJECT
	public:
		TerminalStripProjectConfigPage(QETProject *project, QWidget *parent = nullptr);

		QString title() const override;
		QIcon icon() const override;

		void applyProjectConf() override;

			/// The paper sizes of the sheets follow the drawing scale
			/// picked in the dialog, as those of the new folios
		void setPaperPxPerMm(qreal px_per_mm);

	protected:
		void initWidgets() override;
		void initLayout() override{}
		void readValuesFromProject() override {}
		void adjustReadOnly() override {}

	private:
		QWidget *planSheetTab();

		TerminalStripLayoutEditor *m_layout_editor { nullptr };
		QCheckBox *m_break_check { nullptr };
		QSpinBox *m_break_width_spin { nullptr };
		QCheckBox *m_reverse_check { nullptr };
			/// The sheets of the plans, only with the setting
		QCheckBox *m_plan_sheet_check { nullptr };
		BorderPropertiesWidget *m_plan_border { nullptr };
		TitleBlockPropertiesWidget *m_plan_title_block { nullptr };
};

#endif // TERMINALSTRIPPROJECTCONFIGPAGE_H
