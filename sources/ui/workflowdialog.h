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

class QLabel;
class QListWidget;
class QPushButton;

/**
	@brief The WorkflowDialog class
	Settings > Workflow: the list of saved settings, to use one, save the
	current settings as one, or delete one of the user's.
*/
class WorkflowDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit WorkflowDialog(QWidget *parent = nullptr);

			/// What was picked: the settings file, empty for one that
			/// comes with QElectroTech, which is then kind()
		QString path() const;
		WorkflowPresets::Kind kind() const;
		QString name() const;

	private:
		void fill(const QString &select = QString());
		void showPicked();
		void saveCurrent();
		void deletePicked();
		bool isOwn() const;

		QListWidget *m_list;
		QLabel *m_about;
		QPushButton *m_use, *m_delete;
};

#endif // WORKFLOWDIALOG_H
