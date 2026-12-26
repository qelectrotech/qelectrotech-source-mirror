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
#include "terminallistmodel.h"

#include "terminallistrows.h"

#include <diagram.h>
#include <qetproject.h>
#include <qetxml.h>
#include <TerminalStrip/terminalstrip.h>
#include <utils/qetutils.h>

#include <QFont>
#include <QMetaEnum>
#include <QTimer>

#include <algorithm>
#include <utility>

/**
	@brief TerminalListModel::TerminalListModel
	@param project : project whose terminal strips this model lists
	@param parent : parent QObject
*/
TerminalListModel::TerminalListModel(QETProject *project, QObject *parent) :
	QAbstractTableModel(parent),
	m_project(project)
{
		//Left is what a table starts with and stays with: the factory
		//overwrites it with the alignment chosen in the dialog, and a
		//table which never got that far (no column selected at
		//placement) still draws its cells left rather than from an
		//empty role
	m_index_0_0_data.insert(Qt::TextAlignmentRole, int(Qt::AlignLeft));
		//The same gap between the text and the cell lines the creation
		//dialog offers for the material list, already in place for a
		//table which starts out empty and gets its columns later --
		//the factory overwrites it with the margins chosen in the
		//dialog as soon as the table has a cell to configure
	m_index_0_0_data.insert(Qt::UserRole+1,
							QETUtils::marginsToString(QMargins(5,5,10,5)));
	connectProject();
	setFields(TerminalList::defaultKeys());
		//The rows of a project which is already open watch nothing yet:
		//the watchers of the strips and folios are taken up here and
		//again on every refresh, so that an edit reaches this model
		//without an edit having to reach it first
	connectWatchers();
}

/**
	@brief TerminalListModel::TerminalListModel
	@param other_model
*/
TerminalListModel::TerminalListModel(const TerminalListModel &other_model) :
	QAbstractTableModel(other_model.parent())
{
	setParent(other_model.parent());
	m_project = other_model.m_project;
	m_identifier = other_model.m_identifier;
		//Before the fields are set: setFields() works the rows out,
		//and in the order this flag chooses
	m_sort_by_plan = other_model.m_sort_by_plan;
	connectProject();
	setFields(other_model.m_fields);
	connectWatchers();
	m_header_data = other_model.m_header_data;
	m_index_0_0_data = other_model.m_index_0_0_data;
}

/**
	@brief TerminalListModel::rowCount
	Reimplemented for QAbstractTableModel
	@param parent
	@return
*/
int TerminalListModel::rowCount(const QModelIndex &parent) const
{
	if (parent.isValid())
		return 0;

		//A table built without a single column shows no rows either:
		//the empty frame a nomenclature table makes when it is
		//created without entries, not a list of rows nobody can see
	if (m_fields.isEmpty()) {
		return 0;
	}

	return m_rows.count();
}

/**
	@brief TerminalListModel::columnCount
	Reimplemented for QAbstractTableModel
	@param parent
	@return
*/
int TerminalListModel::columnCount(const QModelIndex &parent) const
{
	if (parent.isValid())
		return 0;

	return m_fields.count();
}

/**
	@brief TerminalListModel::setHeaderData
	Reimplemented from QAbstractTableModel.
	Only horizontal orientation is accepted.
	@param section
	@param orientation
	@param value
	@param role
	@return
*/
bool TerminalListModel::setHeaderData(int section, Qt::Orientation orientation,
									  const QVariant &value, int role)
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
	@brief TerminalListModel::headerData
	Reimplemented for QAbstractTableModel
	@param section
	@param orientation
	@param role
	@return
*/
QVariant TerminalListModel::headerData(int section, Qt::Orientation orientation, int role) const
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
	@brief TerminalListModel::setData
	Only store the data for the index 0.0. An empty table has no cells
	yet -- index(0,0) does not exist without a single column -- but
	its look is still settable: the factory configuring a freshly made
	table must not be thrown away just because the table was placed
	without entries and gains its columns afterwards. The data is read
	as soon as cells exist.
	@param index
	@param value
	@param role
	@return
*/
bool TerminalListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
	if (index.isValid() && (index.row() != 0 || index.column() != 0)) {
		return false;
	}
	m_index_0_0_data.insert(role, value);
	if (index.isValid()) {
		emit dataChanged(index, index, {role});
	}
	return true;
}

/**
	@brief TerminalListModel::data
	Reimplemented for QAbstractTableModel
	@param index
	@param role
	@return
*/
QVariant TerminalListModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid())
		return QVariant();

	if (index.row() == 0 &&
		index.column() == 0 &&
		role != Qt::DisplayRole) {
		return m_index_0_0_data.value(role);
	}

	if (role == Qt::DisplayRole) {
		return m_rows.at(index.row()).value(m_fields.at(index.column()));
	}

	return QVariant();
}

/**
	@brief TerminalListModel::project
	@return the project whose terminal strips this model lists
*/
QETProject *TerminalListModel::project() const
{
	return m_project.data();
}

/**
	@brief TerminalListModel::setFields
	Set which columns this table shows, in that order, and work the rows
	out along the way. Unknown keys are dropped rather than shown as
	empty columns: a file naming a column this program does not know
	would draw a blank header nobody can fill.
	@param fields the keys of TerminalList::allColumns()
*/
void TerminalListModel::setFields(const QStringList &fields)
{
		//A table saved before the target was split into its three
		//fields still names the one column it had: it becomes the
		//three columns it is made of, so nothing such a file showed
		//is dropped as unknown
	QStringList asked = fields;
	const int old_target = asked.indexOf(QStringLiteral("cable_target"));
	if (old_target >= 0) {
		asked.removeAt(old_target);
		asked.insert(old_target, QStringLiteral("bmk_target"));
		asked.insert(old_target + 1, QStringLiteral("location_target"));
		asked.insert(old_target + 2, QStringLiteral("installation_target"));
	}

	QStringList kept;
	for (const QString &field : asked)
	{
		if (kept.contains(field)) {
			continue;
		}
		if (TerminalList::labelOf(field).isEmpty()) {
			continue;
		}
		kept << field;
	}

	beginResetModel();
	m_fields = kept;
		//The columns themselves change, their labels are written again
	//below -- but HOW a header is drawn (font, alignment, margins)
	//belongs to the table, not to the column set, and stays as it
	//is across a column edit. Sections which no longer exist are
	//dropped, so a stale header of an old column cannot linger
	for (auto it = m_header_data.begin(); it != m_header_data.end(); ) {
		if (it.key() >= m_fields.count()) {
			it = m_header_data.erase(it);
		} else {
			++it;
		}
	}
	for (int i = 0; i < m_fields.count(); ++i) {
		m_header_data[i].insert(Qt::DisplayRole, TerminalList::labelOf(m_fields.at(i)));
	}
	fillRows();
	endResetModel();
}

/**
	@brief TerminalListModel::queryString
	@return the fields joined the way the project file stores them
*/
QString TerminalListModel::queryString() const
{
	return m_fields.join(QLatin1Char(','));
}

/**
	@brief TerminalListModel::valueAt
	@param row the row of the table
	@param key the name of a column of TerminalList, shown or not
	@return the value of that column on that row, invalid when the list
	has no such column or no such row -- an empty value is still a
	value. The key is matched without regard to case, the way a person
	may write it in a sheet title
*/
QVariant TerminalListModel::valueAt(int row, const QString &key) const
{
	if (row < 0 || row >= m_rows.size()) {
		return QVariant();
	}
	const auto &values = m_rows.at(row);
	const auto it = values.constFind(key);
	if (it != values.constEnd()) {
		return it.value();
	}
	for (auto other = values.constBegin(); other != values.constEnd(); ++other) {
		if (other.key().compare(key, Qt::CaseInsensitive) == 0) {
			return other.value();
		}
	}
	return QVariant();
}

/**
	@brief TerminalListModel::fillRows
	Work the rows of the terminals out again, and the terminal strip of
	each of them along the way.
*/
void TerminalListModel::fillRows()
{
	m_groups.clear();
	m_rows = m_project ? TerminalList::rows(m_project, &m_groups, m_sort_by_plan)
					   : QVector<QMap<QString, QString>>();
}

/**
	@brief TerminalListModel::setSortByPlan
	Order the rows the way the plan is drawn rather than terminal strip
	by terminal strip, and work them out again along the way -- the
	table shows the new order as soon as the model tells it.
	@param by_plan true to follow the plan, false to follow the strips
*/
void TerminalListModel::setSortByPlan(bool by_plan)
{
	if (m_sort_by_plan == by_plan) {
		return;
	}
	m_sort_by_plan = by_plan;
	beginResetModel();
	fillRows();
	endResetModel();
}

/**
	@brief TerminalListModel::connectWatchers
	Watch everything the rows are worked out from: the terminal symbols
	themselves (their label, their stage, their manufacturer's details),
	a bridge drawn over one of them, a strip one of them sits in, and
	the folio whose title block the sheet column and the position on it
	read.
*/
void TerminalListModel::connectWatchers()
{
	for (const QMetaObject::Connection &connection : std::as_const(m_watchers)) {
		QObject::disconnect(connection);
	}
	m_watchers.clear();

	if (!m_project) {
		return;
	}

		//The strips: a terminal of one shows its position in it and the
		//bridges set by hand there, which all reach this model through
		//the strip's signals
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	for (TerminalStrip *strip : strips)
	{
		m_watchers << connect(strip, &TerminalStrip::dataChanged,
							  this, &TerminalListModel::scheduleRefresh);
		m_watchers << connect(strip, &TerminalStrip::orderChanged,
							  this, &TerminalListModel::scheduleRefresh);
		m_watchers << connect(strip, &TerminalStrip::bridgeChanged,
							  this, &TerminalListModel::scheduleRefresh);
		m_watchers << connect(strip, &TerminalStrip::bridgeColorChanged,
							  this, &TerminalListModel::scheduleRefresh);
	}

	const QList<Diagram *> diagrams = m_project->diagrams();
	for (Diagram *diagram : diagrams)
	{
			//The folio whose title block the sheet column reads
		m_watchers << connect(diagram, &Diagram::diagramInformationChanged,
							  this, &TerminalListModel::scheduleRefresh);

			//A symbol placed on this folio or taken off it after the
			//list was made: without these the list only caught up on
			//reopen or on a strip or folio change
		m_watchers << connect(diagram, &Diagram::elementAdded,
							  this, &TerminalListModel::scheduleRefresh);
		m_watchers << connect(diagram, &Diagram::elementRemoved,
							  this, &TerminalListModel::scheduleRefresh);

			//The terminal symbols of this folio: every value of a row
			//which does not come from the sheet reaches this model
			//through the symbol, the way the cable list watches the
			//symbols its cables are read off
		const QList<Element *> elements = diagram->elements();
		for (Element *element : elements) {
			if (element->linkType() & Element::Terminale) {
				m_watchers << connect(element, &Element::elementInfoChange,
									  this, &TerminalListModel::scheduleRefresh);
			}
		}
	}
}

/**
	@brief TerminalListModel::refresh
	Work the rows out again and tell whoever shows them -- the way the
	project database model tells its tables: a reset only when the
	number of rows changed, a plain change of the cells when the same
	rows say something else now.
	(A reset would make the table check its chain against the rows, and
	while a table is built its chain shows fewer rows than the model
	holds -- the sheets a table goes on to are added one signal at a
	time, and one of them changes what the sheet column says -- so that
	check would open the "table limitation" warning in the middle of
	the very build the signal came from.)
*/
void TerminalListModel::refresh()
{
	connectWatchers();

	const int previous_count = m_rows.size();
	const QVector<QMap<QString, QString>> old_rows = m_rows;
	const QVector<QString> old_groups = m_groups;
	fillRows();

	if (m_rows.size() != previous_count)
	{
			//The table lays its cells out again
		beginResetModel();
		endResetModel();
		return;
	}

	if (m_rows == old_rows && m_groups == old_groups) {
		return;
	}
	if (rowCount() > 0 && columnCount() > 0) {
		emit dataChanged(index(0, 0), index(rowCount() - 1, columnCount() - 1),
						 {Qt::DisplayRole});
	}
}

/**
	@brief TerminalListModel::scheduleRefresh
	Work the rows out again at the next turn of the event loop, and
	only once for every signal which arrives before then: a project
	being read in adds its elements one signal at a time, and a list
	made over a big project hears about every folio it makes itself --
	one reading for the whole burst rather than one per signal, which
	is what made adding the list take 44 s on a 23-folio project.
*/
void TerminalListModel::scheduleRefresh()
{
	if (m_refresh_pending) {
		return;
	}
	m_refresh_pending = true;
	QTimer::singleShot(0, this, [this]() {
		m_refresh_pending = false;
		refresh();
	});
}

/**
	@brief TerminalListModel::connectProject
	Watch the project itself: strips and folios coming and going reach
	this model even though no refresh of ours was running to catch them
	(the rows of a project being read from its file are filled strip by
	strip, one signal at a time), and the sheet numbers all change when
	the folios are reordered.
*/
void TerminalListModel::connectProject()
{
	if (!m_project) {
		return;
	}

	connect(m_project, &QETProject::terminalStripAdded,
			this, &TerminalListModel::scheduleRefresh);
	connect(m_project, &QETProject::terminalStripRemoved,
			this, &TerminalListModel::scheduleRefresh);
	connect(m_project, &QETProject::diagramAdded,
			this, &TerminalListModel::scheduleRefresh);
	connect(m_project, &QETProject::diagramRemoved,
			this, &TerminalListModel::scheduleRefresh);
	connect(m_project, &QETProject::projectDiagramsOrderChanged,
			this, &TerminalListModel::scheduleRefresh);
	connect(m_project, &QETProject::terminalSidesChanged,
			this, &TerminalListModel::scheduleRefresh);
}

/**
	@brief TerminalListModel::toXml
	Save the model to xml: which columns are shown, the look of the
	cells and of the header -- the rows themselves are not saved, they
	are worked out again from the strips whenever the project opens.
	@param document
	@return
*/
QDomElement TerminalListModel::toXml(QDomDocument &document) const
{
	auto dom_element = document.createElement(xmlTagName());

	//Identifier
	auto dom_identifier = document.createElement("identifier");
	auto dom_identifier_text = document.createTextNode(m_identifier);
	dom_identifier.appendChild(dom_identifier_text);
	dom_element.appendChild(dom_identifier);

	//Fields
	auto dom_fields = document.createElement("fields");
	auto dom_fields_text = document.createTextNode(queryString());
	dom_fields.appendChild(dom_fields_text);
	dom_element.appendChild(dom_fields);

		//The order the rows come in, only when it is not the plain one:
		//a table saved the way it always was reads back the way it
		//always did, and saving an untouched project changes nothing
	if (m_sort_by_plan) {
		dom_element.setAttribute(QStringLiteral("sort"), QStringLiteral("plan"));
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
		//We save all data except the display role, because it is
		//generated from the fields above (same reason and same sorted
		//order as ProjectDBModel, so the file stays reproducible)
		auto list = m_header_data.value(key).keys();
		list.removeAll(Qt::DisplayRole);
		std::sort(list.begin(), list.end());

		horizontal_.insert(key, list);
	}

	dom_element.appendChild(QETXML::modelHeaderDataToXml(document, this, horizontal_, QHash<int, QList<int>>()));

	return dom_element;
}

/**
	@brief TerminalListModel::fromXml
	Restore the model from xml
	@param element
*/
void TerminalListModel::fromXml(const QDomElement &element)
{
	if (element.tagName() != xmlTagName())
		return;

	setIdentifier(element.firstChildElement("identifier").text());
		//The order the rows come in, read before the fields: working
		//the rows out is what setFields() does, and it follows this
	m_sort_by_plan = element.attribute(QStringLiteral("sort"))
			== QStringLiteral("plan");
	setFields(element.firstChildElement("fields").text()
			  .split(QLatin1Char(','), Qt::SkipEmptyParts));

	//Index 0,0
	auto index_00 = element.firstChildElement("index00");
	QFont font_;
	QETUtils::fontFromString(font_, index_00.attribute("font"));
	m_index_0_0_data.insert(Qt::FontRole, font_);
	auto me = QMetaEnum::fromType<Qt::Alignment>();
	const int alignment = me.keyToValue(index_00.attribute("alignment")
										 .toStdString().data());
		//A file written without an alignment (an empty or unknown enum
		//key) would restore as -1, whose bits draw every cell right-
		//aligned -- left is the default instead
	m_index_0_0_data.insert(Qt::TextAlignmentRole,
							alignment > 0 ? alignment : int(Qt::AlignLeft));
		//A file saved without cell margins (one written before the
		//look of an empty table was kept) restores with the same
		//default the creation dialog offers, instead of text drawn
		//against the cell lines
	const QString margins_ = index_00.attribute("margins");
	m_index_0_0_data.insert(Qt::UserRole+1,
							margins_.isEmpty()
								? QETUtils::marginsToString(QMargins(5,5,10,5))
								: margins_);

	QETXML::modelHeaderDataFromXml(element.firstChildElement("header_data"), this);
}
