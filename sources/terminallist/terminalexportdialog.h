/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef TERMINALEXPORTDIALOG_H
#define TERMINALEXPORTDIALOG_H

#include <QCoreApplication>
#include <QDialog>

class QCheckBox;
class QTableView;

class TerminalListModel;
class TerminalQueryWidget;
class QETProject;

/**
	@brief The TerminalExportDialog asks which columns of the terminal
	list are exported and writes them to a CSV file, built the same way
	the CableExportDialog does it for the cable list: the column picker
	the list is built with on top, the layout settings under it, a
	preview of what will be written, and the file asked for when the
	dialog is accepted.
*/
class TerminalExportDialog : public QDialog
{
	Q_DECLARE_TR_FUNCTIONS(TerminalExportDialog)

	public:
		explicit TerminalExportDialog(QETProject *project, QWidget *parent = nullptr);
		int exec() override;

	private:
		QStringList selectedColumns() const;
		void preview();

		QETProject *m_project;
		TerminalQueryWidget *m_query_widget;
		TerminalListModel *m_model;
		QCheckBox *m_include_headers;
		QTableView *m_preview_table;
};

#endif // TERMINALEXPORTDIALOG_H
