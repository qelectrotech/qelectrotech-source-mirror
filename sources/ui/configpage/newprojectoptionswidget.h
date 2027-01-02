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
#ifndef NEWPROJECTOPTIONSWIDGET_H
#define NEWPROJECTOPTIONSWIDGET_H

#include "project/newprojectdefaults.h"

#include <QWidget>

class QCheckBox;
class QComboBox;

/**
	@brief The NewProjectOptionsWidget class
	The Options tab of Configure QElectroTech > New project: the options of
	Project properties > General a new project starts with.
*/
class NewProjectOptionsWidget : public QWidget
{
	Q_OBJECT

	public:
		explicit NewProjectOptionsWidget(const NewProjectDefaults &defaults,
						 QWidget *parent = nullptr);
		NewProjectDefaults defaults() const;

	signals:
			/// The user picked a drawing standard, by its stored name
		void drawingStandardChosen(const QString &name);

	private:
		QComboBox *m_drawing_standard_cb = nullptr;
		QComboBox *m_designation_display_cb = nullptr;
		QCheckBox *m_auto_conductor_cb = nullptr;
		QCheckBox *m_plant_location_cb = nullptr;
		QCheckBox *m_follow_device_types_cb = nullptr;
		QCheckBox *m_contacts_follow_id_cb = nullptr;
		QCheckBox *m_terminal_sides_cb = nullptr;
		QCheckBox *m_number_wires_cb = nullptr;
		QCheckBox *m_number_cables_cb = nullptr;
};

#endif // NEWPROJECTOPTIONSWIDGET_H
