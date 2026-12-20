/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef PROJECTDBMODEL_H
#define PROJECTDBMODEL_H

#include <QAbstractTableModel>
#include <QPointer>
#include <QDomElement>

class QETProject;

/**
	@brief The ProjectDBModel class
	This model is intended to be use with the class projectDataBase
	and is designed to be displayed by the class QetGraphicsTableItem
	(but can be use by other view class since it inherit from QAbstractTableModel).
	This class should be sufficient to display the content of
	the project data base from a query set by the method
	void ProjectDBModel::setQuery(const QString &query).
	The indentifier method is used by widget editor to retrieve
	the good widget for edit the query.
	By default identifer returns the string 'unknow'.
	You should use setIdentfier method to set your custom identifier.
	At the time this sentence is written, there is two identifier :
	nomenclature
	summary
*/
class ProjectDBModel : public QAbstractTableModel
{
	Q_OBJECT

	public:
		explicit ProjectDBModel(QETProject *project, QObject *parent = nullptr);
		explicit ProjectDBModel (const ProjectDBModel &other_model);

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
		void setQuery(const QString &setQuery);
		QString queryString() const;
			/// The query as the model runs it: @a query with
			/// revision_marks replaced by one column per revision of
			/// the project, and :this_folio by the table's own folio.
			/// A query a folio title reads its variables beside must go
			/// through it, or its rows do not line up with the table's
		QString effectiveQuery(const QString &query) const;
			/// @return the name of every column the model holds, in the
			/// order its rows fill them
		QStringList columnKeys() const {return m_column_keys;}
			/// @return the value of @a key on @a row: an information
			/// the table shows as much as one it does not. Invalid when
			/// the model has no such column or no such row -- an empty
			/// value is still a value
		QVariant valueAt(int row, const QString &key) const;
			/// @return the name the table shows for the column @a field
			/// of the query of @a identifier -- a list table, the
			/// project's revision history -- empty for a table or a
			/// column it does not name. A sheet title writes the
			/// variable reading that column behind this name
		static QString listHeader(const QString &identifier, const QString &field);
		QETProject *project() const;
		static QString shownText(const QAbstractItemModel *model, const QString &source);

		QDomElement toXml(QDomDocument &document) const;
		void fromXml(const QDomElement &element);
		void setIdentifier(const QString &identifier);
		QString identifier() const {return m_identifier;}
		static QString xmlTagName() {return QString("project_data_base_model");}
		void folioBuilt();
		void setFolio(const QString &folio);
		QString folio() const {return m_folio;}
		static QString revisionMarksKey() {return QStringLiteral("revision_marks");}
		static QString thisFolioKey() {return QStringLiteral(":this_folio");}
		void setGroupHeadings(bool on);
		bool groupHeadings() const {return m_group_headings;}
		static QString headingQuery(const QString &query,
					    const QString &as_saved = QString());

	private:
		void dataBaseUpdated();
		void setHeaderString();
		void fillValue();
		QString effectiveQuery() const;
		QStringList revisionHeaders() const;

	private:
		QPointer<QETProject> m_project;
		bool m_fill_when_built = false;
		QString m_query;
			///A summary: a heading row before each folio group (#730)
		bool m_group_headings = false;
			/// The folio of the table showing this model, as QUuid::toString()
		QString m_folio;
		QVector<QStringList> m_record;
		//First int = section, second int = Qt::role, QVariant = value
		QHash<int, QHash<int, QVariant>> m_header_data;
		QHash<int, QVariant> m_index_0_0_data;
		QString m_identifier = "unknow";
			/// The revision indexes the summary's revision columns were
			/// last headed with: headed again only when they change
		QStringList m_revision_headers;
			/// The name of each column of the query, in order: what a
			/// folio title names its variables after
		QStringList m_column_keys;
};

#endif // PROJECTDBMODEL_H
