/*
				Copyright 2006-2026 QElectroTech Team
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
#include "projectdbmodel.h"
#include <utils/foliogroupselection.h>

#include <algorithm>

#include <dataBase/legacyelementtypes.h>
#include <dataBase/projectdatabase.h>
#include <qetapp.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <qetxml.h>
#include <utils/qetutils.h>

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlRecord>

/**
	@brief ProjectDBModel::listHeader
	@param identifier the identifier of the table's query: a list table
	(ListQueryWidget), the project's revision history, ...
	@param field a column of that query
	@return the name the table shows for that column, empty for a
	table or a column it does not name. The same name a sheet title
	writes behind the variable reading that column
*/
QString ProjectDBModel::listHeader(const QString &identifier, const QString &field)
{
	static const QStringList lists{QStringLiteral("device_list"), QStringLiteral("wiring_table"),
								   QStringLiteral("plc_list"), QStringLiteral("signal_list"),
								   QStringLiteral("revisions"),
								   QStringLiteral("pin_table")};
	if (!lists.contains(identifier)) {
		return QString();
	}
	using T = QHash<QString, QString>;
	const QHash<QString, T> titles = {
		{QStringLiteral("device_list"), {
			{QStringLiteral("device"), QCoreApplication::translate("ProjectDBModel", "Device")},
			{QStringLiteral("description"), QCoreApplication::translate("ProjectDBModel", "Description")},
			{QStringLiteral("designation"), QCoreApplication::translate("ProjectDBModel", "Designation")},
			{QStringLiteral("articles"), QCoreApplication::translate("ProjectDBModel", "Article")},
			{QStringLiteral("symbols"), QCoreApplication::translate("ProjectDBModel", "Symbols")},
			{QStringLiteral("folio_number"), QCoreApplication::translate("ProjectDBModel", "Sheet")}}},
		{QStringLiteral("wiring_table"), {
			{QStringLiteral("wire_number"), QCoreApplication::translate("ProjectDBModel", "Wire")},
			{QStringLiteral("from_end"), QCoreApplication::translate("ProjectDBModel", "From")},
			{QStringLiteral("to_end"), QCoreApplication::translate("ProjectDBModel", "To")},
			{QStringLiteral("cable"), QCoreApplication::translate("ProjectDBModel", "Cable")},
			{QStringLiteral("core"), QCoreApplication::translate("ProjectDBModel", "Core")},
			{QStringLiteral("folio_number"), QCoreApplication::translate("ProjectDBModel", "Sheet")}}},
		{QStringLiteral("plc_list"), {
			{QStringLiteral("plc"), QCoreApplication::translate("ProjectDBModel", "PLC")},
			{QStringLiteral("address"), QCoreApplication::translate("ProjectDBModel", "Address")},
			{QStringLiteral("io_type"), QCoreApplication::translate("ProjectDBModel", "Type")},
			{QStringLiteral("function"), QCoreApplication::translate("ProjectDBModel", "Function")},
			{QStringLiteral("comment"), QCoreApplication::translate("ProjectDBModel", "Comment")},
			{QStringLiteral("device"), QCoreApplication::translate("ProjectDBModel", "Device")},
			{QStringLiteral("folio_number"), QCoreApplication::translate("ProjectDBModel", "Sheet")}}},
		{QStringLiteral("signal_list"), {
			{QStringLiteral("wire_numbers"), QCoreApplication::translate("ProjectDBModel", "Wire numbers")},
			{QStringLiteral("names"), QCoreApplication::translate("ProjectDBModel", "Names")},
			{QStringLiteral("potential_type"), QCoreApplication::translate("ProjectDBModel", "Type")},
			{QStringLiteral("terminals"), QCoreApplication::translate("ProjectDBModel", "Terminals")},
			{QStringLiteral("wires"), QCoreApplication::translate("ProjectDBModel", "Wires")},
			{QStringLiteral("folio_number"), QCoreApplication::translate("ProjectDBModel", "First sheet")},
			{QStringLiteral("folios"), QCoreApplication::translate("ProjectDBModel", "Sheets")}}},
		{QStringLiteral("revisions"), {
			{QStringLiteral("revision"), QCoreApplication::translate("ProjectDBModel", "Revision")},
			{QStringLiteral("date"), QCoreApplication::translate("ProjectDBModel", "Date")},
			{QStringLiteral("description"), QCoreApplication::translate("ProjectDBModel", "Description")},
			{QStringLiteral("author"), QCoreApplication::translate("ProjectDBModel", "Author")},
			{QStringLiteral("approver"), QCoreApplication::translate("ProjectDBModel", "Approved by")}}},
		{QStringLiteral("pin_table"), {
			{QStringLiteral("terminal"), QCoreApplication::translate("ProjectDBModel", "Terminal")},
			{QStringLiteral("wire_number"), QCoreApplication::translate("ProjectDBModel", "Wire")},
			{QStringLiteral("connected_to"), QCoreApplication::translate("ProjectDBModel", "Connected to")},
			{QStringLiteral("folio_number"), QCoreApplication::translate("ProjectDBModel", "Sheet")}}}
	};
	return titles.value(identifier).value(field);
}

/**
	@brief ProjectDBModel::ProjectDBModel
	@param project :project of this nomenclature
	@param parent : parent QObject
*/
ProjectDBModel::ProjectDBModel(QETProject *project, QObject *parent) :
	QAbstractTableModel(parent),
	m_project(project),
	m_fill_when_built(project->dataBase()->isBuildingFolio())
{
	connect(m_project->dataBase(), &projectDataBase::dataBaseUpdated, this, &ProjectDBModel::dataBaseUpdated);
}

/**
	@brief ProjectDBModel::ProjectDBModel
	@param other_model
*/
ProjectDBModel::ProjectDBModel(const ProjectDBModel &other_model) :
	QAbstractTableModel(other_model.parent())
{
	this->setParent(other_model.parent());
	m_project = other_model.m_project;
	connect(m_project->dataBase(), &projectDataBase::dataBaseUpdated, this, &ProjectDBModel::dataBaseUpdated);
	m_index_0_0_data = other_model.m_index_0_0_data;
		//before the query, which fills the model
	m_group_headings = other_model.m_group_headings;
	setQuery(other_model.queryString());
}

/**
	@brief ProjectDBModel::rowCount
	Reimplemented for QAbstractTableModel
	@param parent
	@return
*/
int ProjectDBModel::rowCount(const QModelIndex &parent) const
{
	if (parent.isValid())
		return 0;
	
	return  m_record.count();
}

/**
	@brief ProjectDBModel::columnCount
	Reimplemented for QAbstractTableModel
	@param parent
	@return
*/
int ProjectDBModel::columnCount(const QModelIndex &parent) const
{
	if (parent.isValid())
		return 0;
	
	if (m_record.count()) {
		return m_record.first().count();
	}
	
	return 0;
}

/**
	@brief ProjectDBModel::setHeaderData
	Reimplemented from QAbstractTableModel.
	Only horizontal orientation is accepted.
	@param section
	@param orientation
	@param value
	@param role
	@return
*/
bool ProjectDBModel::setHeaderData(int section, Qt::Orientation orientation, const QVariant &value, int role)
{
	if (orientation == Qt::Vertical) {
		return false;
	}
	auto hash_ = m_header_data.value(section);
	hash_.insert(role, value);
	m_header_data.insert(section, hash_);
	emit headerDataChanged(orientation, section, section);
	return true;
}

/**
	@brief ProjectDBModel::headerData
	Reimplemented from QAbstractTableModel.
	@param section
	@param orientation
	@param role
	@return
*/
QVariant ProjectDBModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (orientation == Qt::Vertical) {
		return QVariant();
	}
	
	if (m_header_data.contains(section))
	{
		auto hash_ = m_header_data.value(section);
		if (role == Qt::DisplayRole && !hash_.contains(Qt::DisplayRole)) { //special case to have the same behavior as Qt
			return hash_.value(Qt::EditRole);
		}
		return m_header_data.value(section).value(role);
	}
	return QVariant();
}

/**
	@brief ProjectDBModel::setData
	Only store the data for the index 0.0
	@param index
	@param value
	@param role
	@return
*/
bool ProjectDBModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
	if (!index.isValid() || index.row() != 0 || index.column() != 0) {
		return false;
	}
	m_index_0_0_data.insert(role, value);
	emit dataChanged(index, index, {role});
	return true;
}

/**
	@brief ProjectDBModel::data
	Reimplemented for QAbstractTableModel
	@param index
	@param role
	@return
*/
QVariant ProjectDBModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid())
		return QVariant();
	
	if (index.row() == 0 &&
		index.column() == 0 &&
		role != Qt::DisplayRole) {
		return m_index_0_0_data.value(role);
	}
	
	if (role == Qt::DisplayRole) {
		QVariant v(m_record.at(index.row()).at(index.column()));
		return v;
	}
	
	return QVariant();
}

/**
	@brief ProjectDBModel::setQuery
	Query the internal bd with query.
	@param query
*/
void ProjectDBModel::setQuery(const QString &query)
{
	auto rm_ = m_query != query;
	if (rm_) {
		emit beginResetModel();
	}

	m_query = query;
	
	if (m_project)
	{
		if (rm_) {
			disconnect(m_project->dataBase(),
				   &projectDataBase::dataBaseUpdated,
				   this,
				   &ProjectDBModel::dataBaseUpdated);
		}
		m_project->dataBase()->updateDB();
		if (rm_) {
			setHeaderString();
			fillValue();
			connect(m_project->dataBase(),
				&projectDataBase::dataBaseUpdated,
				this,
				&ProjectDBModel::dataBaseUpdated);
		}
	}
	
	if (rm_) {
		emit endResetModel();
	}
}

/**
	@brief ProjectDBModel::queryString
	@return the current query used by this model
*/
QString ProjectDBModel::queryString() const
{
	return m_query;
}

/**
	@brief ProjectDBModel::valueAt
	@param row the row of the table
	@param key the name of a column, as its query names it
	@return the value of that column on that row, invalid when the model
	holds no such column or no such row -- an empty value is still a
	value. The key is matched without regard to case, the way SQL
	matches a column name
*/
QVariant ProjectDBModel::valueAt(int row, const QString &key) const
{
	if (row < 0 || row >= m_record.size()) {
		return QVariant();
	}
	qsizetype section = m_column_keys.indexOf(key);
	if (section < 0) {
			//The key as a person may write it in a sheet title:
			//QStringList::indexOf takes the position before the case
		section = m_column_keys.indexOf(key, 0, Qt::CaseInsensitive);
	}
	const QStringList &values = m_record.at(row);
	if (section < 0 || section >= values.size()) {
		return QVariant();
	}
	return values.at(section);
}

QETProject *ProjectDBModel::project() const
{
	return m_project.data();
}

/**
	@brief ProjectDBModel::shownText
	@param model the model of a table
	@param source a header or cell text as the table holds it
	@return the text in the project's active language, or source when the
	project has no translation for it
*/
QString ProjectDBModel::shownText(const QAbstractItemModel *model, const QString &source)
{
	const auto *db = qobject_cast<const ProjectDBModel *>(model);
	return db && db->m_project ? db->m_project->languages().translate(source) : source;
}

/**
	@brief ProjectDBModel::toXml
	Save the model to xml,since model can have unlimited data we only save few data (only these used by qelectrotech).
	The query, all header data. and some data of index::(0,0). All other data are not saved.
	@param document
	@return
*/
QDomElement ProjectDBModel::toXml(QDomDocument &document) const
{
	auto dom_element = document.createElement(xmlTagName());
	
	//Identifier
	auto dom_identifier = document.createElement("identifier");
	auto dom_identifier_text = document.createTextNode(m_identifier);
	dom_identifier.appendChild(dom_identifier_text);
	dom_element.appendChild(dom_identifier);
	
	//query
	auto dom_query = document.createElement("query");
	auto dom_query_text = document.createTextNode(m_query);
	dom_query.appendChild(dom_query_text);
	dom_element.appendChild(dom_query);
		//Written only when on: a table without headings saves as before
	if (m_group_headings) {
		dom_element.setAttribute(QStringLiteral("group_headings"), QStringLiteral("true"));
	}
	
	//Add index 0,0 data
	auto index_00 = document.createElement("index00");
	index_00.setAttribute("font", QETUtils::fontToString(m_index_0_0_data.value(Qt::FontRole).value<QFont>()));
	auto me = QMetaEnum::fromType<Qt::Alignment>();
	index_00.setAttribute("alignment", me.valueToKey(m_index_0_0_data.value(Qt::TextAlignmentRole).toInt()));
	dom_element.appendChild(index_00);
	index_00.setAttribute("margins", m_index_0_0_data.value(Qt::UserRole+1).toString());
	
	//header data
	QHash<int, QList<int>> horizontal_;
	for (auto key : m_header_data.keys())
	{
		//We save all data except the display role, because he was generated in the fly
		auto list = m_header_data.value(key).keys();
		list.removeAll(Qt::DisplayRole);
			//Sorted: m_header_data's inner container is a QHash too, so its
			//key order is randomised per process. modelHeaderDataToXml()
			//writes the roles of a section in the order given here, so an
			//unsorted list reordered the <data> children of that section on
			//every save and kept the save irreproducible.
		std::sort(list.begin(), list.end());

		horizontal_.insert(key, list);
	}
	
	dom_element.appendChild(QETXML::modelHeaderDataToXml(document, this, horizontal_, QHash<int, QList<int>>()));
	
	return dom_element;
}

/**
	@brief ProjectDBModel::fromXml
	Restore the model from xml
	@param element
*/
void ProjectDBModel::fromXml(const QDomElement &element)
{
	if (element.tagName() != xmlTagName())
		return;
	
	setIdentifier(element.firstChildElement("identifier").text());
	m_group_headings = element.attribute(QStringLiteral("group_headings")) == QLatin1String("true");
		//A query saved before June 2022 names element types the old way
	setQuery(LegacyElementTypes::upgradeQuery(
				 element.firstChildElement("query").text()));
	
	//Index 0,0
	auto index_00 = element.firstChildElement("index00");
	QFont font_;
	QETUtils::fontFromString(font_, index_00.attribute("font"));
	m_index_0_0_data.insert(Qt::FontRole, font_);
	auto me = QMetaEnum::fromType<Qt::Alignment>();
	m_index_0_0_data.insert(Qt::TextAlignmentRole, me.keyToValue(index_00.attribute("alignment").toStdString().data()));
	m_index_0_0_data.insert(Qt::UserRole+1, index_00.attribute("margins"));
	
	QETXML::modelHeaderDataFromXml(element.firstChildElement("header_data"), this);
}

/**
	@brief ProjectDBModel::setIdentifier
	Set the identifier of this model to identifier
	@param identifier
*/
void ProjectDBModel::setIdentifier(const QString &identifier) {
	m_identifier = identifier;
}

/**
	@brief ProjectDBModel::folioBuilt
	The folio of a table made while it was being built (lazy folios)
	is built: read the database, as opening does once it has filled it.
	Nothing for any other model.
*/
void ProjectDBModel::folioBuilt()
{
	if (!m_fill_when_built) {
		return;
	}
	m_fill_when_built = false;
	dataBaseUpdated();
}

/**
	@brief ProjectDBModel::dataBaseUpdated
	slot called when the project database is updated
*/
void ProjectDBModel::dataBaseUpdated()
{
	auto original_record = m_record;
	fillValue();
	auto new_record = m_record;
	m_record = original_record;
		//A revision renamed renames its summary column (#2069); read
		//from the revision list, so that an update which renamed none
		//runs no query for it
	if (m_query.contains(revisionMarksKey())
			&& revisionHeaders() != m_revision_headers) {
		setHeaderString();
	}

		//The database is refreshed for changes this table does not show
		//(a symbol's information, the folios' places...): what its query
		//reads back is then the same rows, and the tables showing this
		//model keep the geometry they already have.
	if (new_record == m_record) {
		return;
	}

	const auto columns = [](const QVector<QStringList> &record) {
		return record.isEmpty() ? 0 : record.first().size();
	};
	if (columns(new_record) != columns(m_record))
	{
			//A summary's revision columns follow the revision list: one
			//revision more is one column more, with its own header
		emit beginResetModel();
		m_record = new_record;
		setHeaderString();
		emit endResetModel();
	}
	else if (new_record.size() != m_record.size())
	{
		emit beginResetModel();
		m_record = new_record;
		emit endResetModel();
	}
	else
	{
		m_record = new_record;
		auto row = m_record.size();
		auto col = row ? m_record.first().count() : 1;
		
		emit dataChanged(this->index(0,0), this->index(row-1, col-1), {Qt::DisplayRole});
	}
}

QStringList ProjectDBModel::revisionHeaders() const
{
	QStringList headers;
	if (m_project) {
		for (const Revision &revision : m_project->revisions().revisions())
			headers << revision.revision;
	}
	return headers;
}

void ProjectDBModel::setHeaderString()
{
	m_revision_headers = revisionHeaders();
	auto q = m_project->dataBase()->newQuery(effectiveQuery());
	auto record = q.record();
	m_column_keys.clear();
	
	for (auto i=0 ; i<record.count() ; ++i)
	{
		auto field_name = record.fieldName(i);
		m_column_keys.append(field_name);
		QString header_name;
		
			//A summary's column of one revision (#2069): headed by
			//the revision's index, A, B..., else its place in the list
		if (field_name.startsWith(QLatin1String("revision_"))
			&& field_name.mid(9).toInt() > 0) {
			const int n = field_name.mid(9).toInt();
			const auto revisions = m_project->revisions().revisions();
			header_name = n <= revisions.size() && !revisions.at(n - 1).revision.isEmpty()
					? revisions.at(n - 1).revision : QString::number(n);
		} else if (field_name == revisionMarksKey()) {
			header_name = tr("Revisions");
		} else if (const QString title = listHeader(m_identifier, field_name); !title.isEmpty()) {
			header_name = title;
		} else if (field_name == "position") {
			header_name = tr("Position");
		} else if (field_name == "diagram_position") {
			header_name = tr("Sheet position");
		} else if (field_name == "plc_type_full") {
				//Only the SPS list's own column can carry this name, so
				//no table that exists today reads any different
			header_name = tr("Type PLC in full");
		} else {
			header_name = QETInformation::translatedInfoKey(field_name);
			if (header_name.isEmpty()) {
				header_name = field_name;
			}
		}
		this->setHeaderData(i, Qt::Horizontal, header_name, Qt::DisplayRole);
	}
}

void ProjectDBModel::fillValue()
{
	m_record.clear();
		//Opening builds a table before the database is filled, and fills
		//it after: a table on a folio built late (lazy folios) does
		//the same, so that it is laid out as it would have been on
		//opening -- empty until its folio is built (folioBuilt())
	if (m_fill_when_built) {
		return;
	}
	
		//Heading rows: the query also reads each row's folio group and
		//sub-group, last, and they are taken off the row again
	const QString heading_query = m_group_headings
			? headingQuery(effectiveQuery(), m_query) : QString();
	const bool headings = !heading_query.isEmpty();
	auto query_ = m_project->dataBase()->newQuery(
				headings ? heading_query : effectiveQuery());
	if (!query_.exec()) {
		qDebug() << "Query error : " << query_.lastError();
	}
	QStringList last_group, last_subgroup;
	bool first_row = true;
	
	while (query_.next())
	{
		//This query text comes out of the project file, so its result is
		//not bounded by anything the project actually contains: a
		//recursive CTE produces rows for as long as anyone reads them.
		//Without this, opening such a file hangs QElectroTech at 100% CPU
		//while m_record grows until memory runs out. @see
		//projectDataBase::MaxResultRows.
		if (m_record.size() >= projectDataBase::MaxResultRows) {
			qWarning().noquote()
				<< "ProjectDBModel: query stopped after"
				<< projectDataBase::MaxResultRows
				<< "rows, which is far more than a folio table can show."
				<< "The table is incomplete. Query:" << m_query;
			break;
		}

		QStringList record_;
		auto i=0;
		while (query_.value(i).isValid())
		{
			auto date = query_.value(i).toDate();
			if (!date.isNull()) {
				record_ << QLocale::system().toString(query_.value(i).toDate(), QLocale::ShortFormat);
			} else {
				record_ << query_.value(i).toString();
			}
			++i;
		}
		if (headings && record_.size() >= 2) {
			const QString subgroup = record_.takeLast();
			const QString group = record_.takeLast();
			const auto heading = [&record_](const QString &text) {
				QStringList row(record_.size());
				if (!row.isEmpty()) {
					row[0] = text;
				}
				return row;
			};
				//A name may be several levels ("PlantA / LocationX"): a
				//heading for each level that changed, each set in under
				//the one above it
			const QStringList group_levels = FolioGroupSelection::levels(group);
			const QStringList subgroup_levels = FolioGroupSelection::levels(subgroup);
			const auto indent = [](int depth) {
				return QString(4 * depth, QLatin1Char(' '));
			};
			int same = 0;   // the first levels as on the row before
			if (!first_row) {
				while (same < group_levels.size() && same < last_group.size()
				       && group_levels.at(same) == last_group.at(same)) {
					++ same;
				}
			}
			const bool new_group = first_row || group_levels != last_group;
			if (new_group && group_levels.isEmpty()) {
				m_record << heading(tr("No group"));
			}
			if (new_group) {
					//A group that is the one above the group before
					//("A" after "A / B") gets its heading again: its
					//folios are not those of the heading before
				if (same == group_levels.size() && same > 0) {
					-- same;
				}
				for (int d = same ; d < group_levels.size() ; ++ d) {
					m_record << heading(indent(d) + group_levels.at(d));
				}
			}
			int same_sub = 0;
			if (!new_group) {
				while (same_sub < subgroup_levels.size() && same_sub < last_subgroup.size()
				       && subgroup_levels.at(same_sub) == last_subgroup.at(same_sub)) {
					++ same_sub;
				}
			}
			if (new_group || subgroup_levels != last_subgroup) {
				for (int d = same_sub ; d < subgroup_levels.size() ; ++ d) {
						//set in under the group, or under "No group"
					m_record << heading(indent(int(qMax<qsizetype>(1, group_levels.size())) + d)
							    + subgroup_levels.at(d));
				}
			}
			last_group = group_levels;
			last_subgroup = subgroup_levels;
			first_row = false;
		}
		m_record << record_;
	}
}

/**
	@brief ProjectDBModel::setGroupHeadings
	A summary with a heading row before the folios of each folio group, and
	of each sub-group, so that it reads as a contents page in two levels
	(issue #730). Saved with the table only when on.
	The groups are the ones the folios' title blocks show
	(%{folio_group}, %{folio_subgroup}: their own, else plant and location).
	Only a summary whose query reads project_summary_view alone can have
	them (@see headingQuery()).
*/
void ProjectDBModel::setGroupHeadings(bool on)
{
	if (on == m_group_headings) {
		return;
	}
	m_group_headings = on;
	if (m_project) {
		emit beginResetModel();
		fillValue();
		emit endResetModel();
	}
}

/**
	@brief ProjectDBModel::headingQuery
	@param query : a summary's query as it is run
	@param as_saved : the same query as saved, before the model added its
	revision columns; null when it is @p query
	@return @p query reading also each row's folio group and sub-group, as
	its two last columns, or an empty string when @p query is not one
	that reads project_summary_view alone (a join, a sub-query, a union,
	or another view): no heading rows then.
*/
QString ProjectDBModel::headingQuery(const QString &query, const QString &as_saved)
{
	static const QRegularExpression from(
		QStringLiteral("\\s+FROM\\s+project_summary_view\\b"),
		QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression other(
		QStringLiteral("\\b(JOIN|UNION|INTERSECT|EXCEPT|DISTINCT|GROUP\\s+BY|HAVING|LIMIT)\\b"
			       "|\\b(count|sum|avg|min|max|total|group_concat)\\s*\\("
			       "|\\(\\s*SELECT\\b|--|/\\*"),
		QRegularExpression::CaseInsensitiveOption);
	if (!query.trimmed().startsWith(QLatin1String("SELECT"), Qt::CaseInsensitive)) {
		return QString();
	}
	const auto matches = from.globalMatch(query);
	QRegularExpressionMatch match;
	int count = 0;
	for (auto it = matches; it.hasNext(); ) {
		match = it.next();
		++count;
	}
		//The summary's revision columns are sub-queries the model adds
		//itself (effectiveQuery()): what the user's query reads is told
		//by the query as saved
	if (count != 1 || (as_saved.isNull() ? query : as_saved).contains(other)) {
		return QString();
	}
	QString result = query;
	result.insert(match.capturedStart(),
		      QStringLiteral(", folio_group AS qet_heading_group, "
				     "folio_subgroup AS qet_heading_subgroup"));
	return result;
}

/**
	@brief ProjectDBModel::setFolio
	The folio of the table showing this model: a query naming
	:this_folio reads it (a revision table showing only its own folio's
	revisions, #2069). Read again when it changes.
	@param folio : the folio's uuid, as QUuid::toString()
*/
void ProjectDBModel::setFolio(const QString &folio)
{
	if (folio == m_folio) {
		return;
	}
	m_folio = folio;
	if (m_project && m_query.contains(thisFolioKey())) {
		dataBaseUpdated();
	}
}

/**
	@brief ProjectDBModel::effectiveQuery
	@return the query as it is run: m_query, with
	- revision_marks, in a summary's columns, replaced by one column per
	revision of the project, revision_1, revision_2... in the order of the
	list, holding X on the folios that revision changed (#2069). A
	revision added is a column added, with nothing to edit;
	- :this_folio replaced by the uuid of the table's folio, quoted.
	The saved query (m_query) keeps the keys.
*/
QString ProjectDBModel::effectiveQuery() const
{
	return effectiveQuery(m_query);
}

/**
	@brief ProjectDBModel::effectiveQuery
	@param source the query to work out: m_query, or a query reading
	other columns beside it -- a folio title reading an information
	which the table does not show must come back with its rows lined up
	with the table's
	@return @p source, worked out the way the overload without
	arguments works m_query out: the two replacements are described
	there
*/
QString ProjectDBModel::effectiveQuery(const QString &source) const
{
	QString query = source;
	if (query.contains(thisFolioKey())) {
		query.replace(thisFolioKey(), QLatin1Char('\'') + m_folio + QLatin1Char('\''));
	}
	static const QRegularExpression marks(QStringLiteral("\\brevision_marks\\b"));
	if (m_project && query.contains(marks))
	{
		const int count = m_project->revisions().revisions().size();
		QStringList columns;
		for (int n = 1 ; n <= count ; ++n) {
			columns << QStringLiteral(
				"(SELECT CASE WHEN instr(r.folios, d.uuid) > 0 THEN 'X' ELSE '' END "
				"FROM qet_revisions r JOIN diagram d ON d.pos = project_summary_view.pos "
				"WHERE r.position = %1) AS revision_%1").arg(n);
		}
		if (columns.isEmpty()) {
				//No revision, no column: the key goes with its comma
			static const QRegularExpression after(QStringLiteral("\\s*,\\s*\\brevision_marks\\b"));
			static const QRegularExpression before(QStringLiteral("\\brevision_marks\\b\\s*,\\s*"));
			if (query.contains(after)) {
				query.replace(after, QString());
			} else if (query.contains(before)) {
				query.replace(before, QString());
			} else {
				query.replace(marks, QStringLiteral("'' AS revision_marks"));
			}
		} else {
			query.replace(marks, columns.join(QStringLiteral(", ")));
		}
	}
	return query;
}
