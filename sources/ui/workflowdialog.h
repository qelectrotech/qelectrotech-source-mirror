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
#ifndef WORKFLOWDIALOG_H
#define WORKFLOWDIALOG_H

#include "workflow/workflowpresets.h"

#include <QDialog>

class QButtonGroup;
class QComboBox;
class QLabel;
class QPushButton;
class QTreeWidget;

/**
	@brief The WorkflowDialog class
	Settings > Workflow: choose a way of working, see each setting it
	changes, then apply it or not.
*/
class WorkflowDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit WorkflowDialog(QWidget *parent = nullptr);

	private:
		void pick();
		void showChanges();
		bool picked() const;
		WorkflowPresets::Kind kind() const;
		QETProject::DrawingStandard standard() const;

		QButtonGroup *m_kinds;
		QComboBox *m_standard;
		QLabel *m_summary;
		QTreeWidget *m_changes;
		QPushButton *m_apply;
		int m_last_kind = -1;
		bool m_standard_chosen = false;
};

#endif // WORKFLOWDIALOG_H
