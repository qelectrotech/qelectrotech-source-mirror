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
#ifndef SUMMARYQUERYWIDGET_H
#define SUMMARYQUERYWIDGET_H

#include <factory/ui/tablevariables.h>

#include <QWidget>

class QCheckBox;
class QListWidgetItem;

namespace Ui {
class SummaryQueryWidget;
}

class SummaryQueryWidget : public QWidget, public TitleVariablesSource
{
	Q_OBJECT

	public:
		explicit SummaryQueryWidget(QWidget *parent = nullptr);
		~SummaryQueryWidget();

			/// Every information this list holds, with the name it
			/// shows and the variable reading it in a sheet title:
			/// what the "Add a table" dialog offers beside that field,
			/// and no other dialog asks for
		QVector<TableVariables::Variable> titleVariables() const override;
		static QString modelIdentifier() {return "summary";}
		QString queryStr() const;
			/// @return the query reading @a columns rather than the
			/// chosen ones: every column of the list when @a columns is
			/// empty
		QString queryStr(const QStringList &columns) const;
			/// @return the key of every column this list can show
		QStringList availableKeys() const;
		void setQuery(const QString &query);
		bool groupHeadings() const;
		void setGroupHeadings(bool on);

	private:
		void setUpItems();
		void fillSavedQuery();
		void updateQueryLine();
		QStringList selectedKeys() const;

	private slots:
		void on_m_available_list_itemDoubleClicked(QListWidgetItem *item);
		void on_m_choosen_list_itemDoubleClicked(QListWidgetItem *item);
		void on_m_up_pb_clicked();
		void on_m_add_pb_clicked();
		void on_m_remove_pb_clicked();
		void on_m_down_pb_clicked();
		void on_m_edit_sql_query_cb_clicked();
		void reset();
		void saveConfig();
		void loadConfig();

	private:
		Ui::SummaryQueryWidget *ui;
			///A heading row before each folio group (#730)
		QCheckBox *m_group_headings_cb = nullptr;
		QList <QListWidgetItem *> m_items_list;
		QString m_custom_query;
};

#endif // SUMMARYQUERYWIDGET_H
