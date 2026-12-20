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
#ifndef TERMINALQUERYWIDGET_H
#define TERMINALQUERYWIDGET_H

#include <factory/ui/tablevariables.h>

#include <QWidget>

class QListWidget;
class QListWidgetItem;
class QCheckBox;
class ConfigSaveLoaderWidget;

/**
	@brief The TerminalQueryWidget class
	The content tab of the dialog which puts a terminal list on a sheet,
	and the column picker of the dialog which writes the same list to a
	CSV file: which columns the list shows, and in which order. Shaped
	after CableQueryWidget -- two lists with arrows between them, a
	saved configuration per name -- but the columns are chosen out of
	the fixed set of TerminalList instead of out of a SQL query, so
	there is no query line to edit. A fresh dialog opens with every
	column chosen, in the order the rows fill them, which is the list
	itself.
*/
class TerminalQueryWidget : public QWidget, public TitleVariablesSource
{
	Q_OBJECT

	public:
		explicit TerminalQueryWidget(QWidget *parent = nullptr);
		~TerminalQueryWidget();

			/// Every column this list holds, with the name it shows
			/// and the variable reading it in a sheet title: what the
			/// "Add a table" dialog offers beside that field, and no
			/// other dialog asks for
		QVector<TableVariables::Variable> titleVariables() const override;
		static QString modelIdentifier() {return QStringLiteral("terminal_list");}
			/// The chosen columns, in order
		QStringList selectedKeys() const;
			/// Put exactly these columns in the right list, in that
			/// order; keys this list does not know are ignored
		void setFields(const QStringList &fields);
			/// Order the rows the way the plan is drawn rather than
			/// terminal strip by terminal strip -- what the table
			/// keeps with its columns
		void setSortByPlan(bool by_plan);
		bool sortByPlan() const;

	private slots:
		void onAvailableItemDoubleClicked(QListWidgetItem *item);
		void onChosenItemDoubleClicked(QListWidgetItem *item);
		void addField();
		void removeField();
		void moveFieldUp();
		void moveFieldDown();
			/// Keep what the checkbox was left at, for the next dialog
		void rememberSortByPlan();
			/// Write the chosen columns under a name, and read them
			/// back out of the file the other lists keep theirs in
		void saveConfig();
		void loadConfig();

	private:
		void setUpItems();
		void fillSavedQuery();

		QListWidget *m_available_list = nullptr;
		QListWidget *m_choosen_list = nullptr;
		QCheckBox *m_plan_box = nullptr;
		ConfigSaveLoaderWidget *m_config_gb = nullptr;
};

#endif // TERMINALQUERYWIDGET_H
