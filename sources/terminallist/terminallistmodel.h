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
#ifndef TERMINALLISTMODEL_H
#define TERMINALLISTMODEL_H

#include <QAbstractTableModel>
#include <QDomElement>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QStringList>
#include <QVector>

class QETProject;

/**
	@brief The TerminalListModel class

	The rows of a terminal list, shown by QetGraphicsTableItem the way the
	cable list is shown -- and shaped after CableListModel on purpose:
	same roles, same header behaviour, same way of saving itself to the
	project file, so that the table on the sheet treats this model exactly
	like any other.

	Whereas CableListModel asks the cables of the project, this model asks
	TerminalList::rows(), straight from the terminal symbols of the
	project -- so it works whether or not the terminal strip manager was
	ever used. It refreshes itself whenever anything those rows are
	worked out from changes: the data of one of the symbols (the label,
	the stage, the manufacturer's details), a bridge drawn over one of
	them, a strip one of them sits in, a folio renamed, a folio added or
	removed, the folios reordered, or a symbol placed on a folio or
	taken off one after the list was made. Refreshes which arrive
	together are worked out once for all of them, at the next turn of
	the event loop (scheduleRefresh()).

	Its second job is the one the project database does for the lists it
	answers: the terminal strip each row names, so that a table of this
	model breaks its pages at the strips (#groupValues()).
*/
class TerminalListModel : public QAbstractTableModel
{
	Q_OBJECT

	public:
		explicit TerminalListModel(QETProject *project, QObject *parent = nullptr);
		TerminalListModel(const TerminalListModel &other_model);

		int rowCount(const QModelIndex &parent = QModelIndex()) const override;
		int columnCount(const QModelIndex &parent = QModelIndex()) const override;
		bool setHeaderData(int section,
				   Qt::Orientation orientation,
				   const QVariant &value,
				   int role = Qt::EditRole) override;
		QVariant headerData(int section,
				    Qt::Orientation orientation,
				    int role = Qt::DisplayRole) const override;
		bool setData(const QModelIndex &index,
			     const QVariant &value,
			     int role = Qt::EditRole) override;
		QVariant data(const QModelIndex &index,
			      int role = Qt::DisplayRole) const override;

			/// The columns this table shows, in order: keys of TerminalList
		void setFields(const QStringList &fields);
		QStringList fields() const {return m_fields;}
			/// @return the value of @a key on @a row: a column this
			/// table shows as much as one it does not. Invalid when the
			/// list has no such column or no such row -- an empty value
			/// is still a value
		QVariant valueAt(int row, const QString &key) const;
			/// The same, joined the way the project file stores it
		QString queryString() const;
		void setIdentifier(const QString &identifier) {m_identifier = identifier;}
		QString identifier() const {return m_identifier;}
		QETProject *project() const;

			/// Order the rows the way the plan is drawn -- folio by
			/// folio, then left to right, the order the terminal strip
			/// manager sorts with -- rather than terminal strip by
			/// terminal strip. Chosen in the dialog the table is made
			/// with, and kept with the table
		void setSortByPlan(bool by_plan);
		bool sortByPlan() const {return m_sort_by_plan;}

			/// The terminal strip each row names, one value per row:
			/// what a table of this model breaks its pages at, so that
			/// a strip which does not fit on one sheet carries on to
			/// the next and the strip after it begins on a sheet of
			/// its own
		QVector<QString> groupValues() const {return m_groups;}

		QDomElement toXml(QDomDocument &document) const;
		void fromXml(const QDomElement &element);
		static QString xmlTagName() {return QStringLiteral("terminal_list_model");}

	public slots:
			/// Work the rows out again and tell whoever shows them
		void refresh();

	private:
			/// Watch everything the rows are worked out from
		void connectProject();
			/// Take up the watchers of the strips and folios again
		void connectWatchers();
			/// Work the rows and their strips out again
		void fillRows();
			/// The same as refresh(), but at the next turn of the
			/// event loop and only once for all the signals which
			/// arrive in this one: a folio read in adds its elements
			/// one signal at a time, and a list made over a big
			/// project rebuilt its rows for every new folio it made
		void scheduleRefresh();
			/// Whether a refresh is already waiting for the event loop
		bool m_refresh_pending = false;

		QPointer<QETProject> m_project;
		QStringList m_fields;
		QVector<QMap<QString, QString>> m_rows;
			/// The strip of each row of m_rows, built with them
		QVector<QString> m_groups;
		//First int = section, second int = Qt::role, QVariant = value
		QHash<int, QHash<int, QVariant>> m_header_data;
		QHash<int, QVariant> m_index_0_0_data;
		QString m_identifier = QStringLiteral("terminal_list");
		bool m_sort_by_plan = false;
		/// The current watchers of this model, dropped and taken
		/// again on every refresh
		QList<QMetaObject::Connection> m_watchers;
};

#endif // TERMINALLISTMODEL_H
