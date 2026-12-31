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
#include "cabinetlayoutdockwidget.h"

#include "../dataBase/projectdatabase.h"
#include "../diagram.h"
#include "../qetgraphicsitem/cabinetlayoutreferenceitem.h"
#include "../qetproject.h"

#include <QHeaderView>
#include <QLineEdit>
#include <QMimeData>
#include <QScrollBar>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QSqlQuery>
#include <QTimer>
#include <QTreeView>
#include <QUndoStack>
#include <QVBoxLayout>

const QString CabinetLayoutDeviceModel::MimeType =
		QStringLiteral("application/x-qet-cabinet-layout-device");

namespace {
	/// A size in mm read from the database, 0 if there is none
	double mm(const QVariant &value)
	{
		bool ok = false;
		const double number = value.toString().trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
		return ok && number > 0 ? number : 0;
	}
}

/**
	@brief CabinetLayoutDeviceModel::CabinetLayoutDeviceModel
	@param parent
*/
CabinetLayoutDeviceModel::CabinetLayoutDeviceModel(QObject *parent) :
	QStandardItemModel(parent)
{
	setColumnCount(1);
}

/**
	@brief CabinetLayoutDeviceModel::setProject
	Lists the devices of @p project at the next reload()
*/
void CabinetLayoutDeviceModel::setProject(QETProject *project)
{
	m_project = project;
	if (!project) m_active_folio.clear();
}

/**
	@brief CabinetLayoutDeviceModel::setActiveFolio
	The folio a device is dragged onto: its view says which devices can
	go on it, at the next reload(). A folio which is not a cabinet layout
	counts as a front view.
*/
void CabinetLayoutDeviceModel::setActiveFolio(Diagram *folio)
{
	m_active_folio = folio;
}

/**
	@brief CabinetLayoutDeviceModel::reload
	Lists the devices again
*/
void CabinetLayoutDeviceModel::reload()
{
	removeRows(0, rowCount());
	if (!m_project || !m_project->dataBase()) return;

	const bool side = m_active_folio
			&& m_active_folio->project() == m_project
			&& m_active_folio->cabinetLayoutEnabled()
			&& m_active_folio->cabinetLayoutView() == Diagram::CabinetLayoutSide;

		//The devices which have a box in that view already
	QList<Diagram *> layouts;
	for (Diagram *folio : m_project->folios())
		if (folio->cabinetLayoutEnabled()) layouts << folio;
	m_project->buildFolios(layouts);
	QSet<QUuid> placed;
	for (Diagram *folio : std::as_const(layouts))
		for (QGraphicsItem *item : folio->items())
			if (auto *box = qgraphicsitem_cast<CabinetLayoutReferenceItem *>(item))
				if (box->isSideView() == side)
					placed.insert(box->sourceElementUuid());

	QSqlQuery query = m_project->dataBase()->newQuery(QStringLiteral(
		"SELECT e.uuid, ei.label, ei.function, ei.description,"
		" ei.width, ei.height, ei.depth, d.uuid AS folio_uuid, d.pos, di.title"
		" FROM element e"
		" JOIN element_info ei ON ei.element_uuid = e.uuid"
		" JOIN diagram d ON d.uuid = e.diagram_uuid"
		" LEFT JOIN diagram_info di ON di.diagram_uuid = d.uuid"
		" ORDER BY d.pos, ei.label"));
	if (!query.exec()) return;

	QStandardItem *folio_item = nullptr;
	QString folio_uuid;
	while (query.next()) {
		const double width = mm(query.value(4));
		const double height = mm(query.value(5));
		const double depth = mm(query.value(6));
			//Not a device which can have a box in either view
		if (height <= 0 || (width <= 0 && depth <= 0)) continue;

		if (query.value(7).toString() != folio_uuid) {
			folio_uuid = query.value(7).toString();
			const QString title = query.value(9).toString();
			folio_item = new QStandardItem(title.isEmpty()
				? tr("Folio %1").arg(query.value(8).toInt())
				: QStringLiteral("%1 - %2").arg(query.value(8).toInt()).arg(title));
			folio_item->setEditable(false);
			folio_item->setSelectable(false);
			folio_item->setDragEnabled(false);
			folio_item->setData(QUuid(folio_uuid), FolioRole);
			appendRow(folio_item);
		}

		const QUuid uuid(query.value(0).toString());
		const QString label = query.value(1).toString();
		QString text = label.isEmpty() ? tr("(no label)") : label;
		const QString function = query.value(2).toString();
		const QString description = query.value(3).toString();
		if (!function.isEmpty()) text += QStringLiteral(" - ") + function;
		else if (!description.isEmpty()) text += QStringLiteral(" - ") + description;

		const bool sized = side ? depth > 0 : width > 0;
		const bool free = !placed.contains(uuid);
		auto *item = new QStandardItem(text);
		item->setEditable(false);
		item->setData(uuid, UuidRole);
		item->setData(sized && free, PlaceableRole);
		item->setDragEnabled(sized && free);
		const auto size = [](double v) {
			return v > 0 ? QString::number(v) : QStringLiteral("-");
		};
		QString tip = tr("Width %1 mm, height %2 mm, depth %3 mm")
				.arg(size(width), size(height), size(depth));
		if (!sized)
			tip += QLatin1Char('\n') + (side ? tr("No depth: it cannot go in side view.")
											 : tr("No width: it cannot go in front view."));
		else if (!free)
			tip += QLatin1Char('\n') + (side ? tr("Already placed in side view.")
											 : tr("Already placed in front view."));
		item->setToolTip(tip);
		if (!(sized && free))
			item->setForeground(QPalette().brush(QPalette::Disabled, QPalette::Text));
		folio_item->appendRow(item);
	}
}

/**
	@brief CabinetLayoutDeviceModel::device
	@return the device dragged in @p data, a null uuid if it is not the
	drag of a device of this list
*/
QUuid CabinetLayoutDeviceModel::device(const QMimeData *data)
{
	if (!data || !data->hasFormat(MimeType)) return QUuid();
	return QUuid(QString::fromLatin1(data->data(MimeType)));
}

/**
	@brief CabinetLayoutDeviceModel::mimeTypes
*/
QStringList CabinetLayoutDeviceModel::mimeTypes() const
{
	return {MimeType};
}

/**
	@brief CabinetLayoutDeviceModel::mimeData
	The drag carries only the device's uuid: its size and label are read
	from the device when it is dropped
*/
QMimeData *CabinetLayoutDeviceModel::mimeData(const QModelIndexList &indexes) const
{
	for (const QModelIndex &index : indexes) {
		const QUuid uuid = index.data(UuidRole).toUuid();
		if (uuid.isNull() || !index.data(PlaceableRole).toBool()) continue;
		auto *data = new QMimeData();
		data->setData(MimeType, uuid.toString().toLatin1());
		return data;
	}
	return nullptr;
}

/**
	@brief CabinetLayoutDockWidget::CabinetLayoutDockWidget
	@param parent
*/
CabinetLayoutDockWidget::CabinetLayoutDockWidget(QWidget *parent) :
	QDockWidget(tr("Cabinet layout", "dock title"), parent)
{
	setObjectName(QStringLiteral("cabinet_layout_dock"));

	m_model = new CabinetLayoutDeviceModel(this);
	m_proxy = new QSortFilterProxyModel(this);
	m_proxy->setSourceModel(m_model);
	m_proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
	m_proxy->setRecursiveFilteringEnabled(true);

	m_filter = new QLineEdit;
	m_filter->setPlaceholderText(tr("Filter"));
	m_filter->setClearButtonEnabled(true);
	connect(m_filter, &QLineEdit::textChanged, this, [this](const QString &text) {
		m_proxy->setFilterFixedString(text);
		applyExpansion();
	});

	m_tree = new QTreeView;
	m_tree->setModel(m_proxy);
	m_tree->setHeaderHidden(true);
	m_tree->setDragEnabled(true);
	m_tree->setDragDropMode(QAbstractItemView::DragOnly);
	m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
	m_tree->setToolTip(tr("Drag a device onto a cabinet layout folio"));
	connect(m_tree, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
		if (!m_restoring) m_collapsed.insert(index.data(CabinetLayoutDeviceModel::FolioRole).toUuid());
	});
	connect(m_tree, &QTreeView::expanded, this, [this](const QModelIndex &index) {
		if (!m_restoring) m_collapsed.remove(index.data(CabinetLayoutDeviceModel::FolioRole).toUuid());
	});

	auto *content = new QWidget;
	auto *layout = new QVBoxLayout(content);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(m_filter);
	layout->addWidget(m_tree);
	setWidget(content);

		//Several changes at once (an undo of many steps, a database
		//update after each folio built) make one reload
	m_reload_timer = new QTimer(this);
	m_reload_timer->setSingleShot(true);
	m_reload_timer->setInterval(100);
	connect(m_reload_timer, &QTimer::timeout, this, &CabinetLayoutDockWidget::reloadNow);

	connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
		if (visible && m_dirty) scheduleReload();
	});
}

/**
	@brief CabinetLayoutDockWidget::setProject
	Lists the devices of @p project
*/
void CabinetLayoutDockWidget::setProject(QETProject *project)
{
	if (project == m_project) return;
	for (const QMetaObject::Connection &connection : std::as_const(m_project_connections))
		disconnect(connection);
	m_project_connections.clear();
	m_project = project;
	m_model->setProject(project);
	if (project) {
		if (project->dataBase())
			m_project_connections << connect(project->dataBase(), &projectDataBase::dataBaseUpdated,
											 this, &CabinetLayoutDockWidget::scheduleReload);
			//A box placed, deleted or pasted
		if (project->undoStack())
			m_project_connections << connect(project->undoStack(), &QUndoStack::indexChanged,
											 this, &CabinetLayoutDockWidget::scheduleReload);
	}
	scheduleReload();
}

/**
	@brief CabinetLayoutDockWidget::setActiveFolio
	The folio shown: which devices can be dragged onto it
*/
void CabinetLayoutDockWidget::setActiveFolio(Diagram *folio)
{
	m_model->setActiveFolio(folio);
	scheduleReload();
}

/**
	@brief CabinetLayoutDockWidget::scheduleReload
	Reloads soon if the dock is shown, else once it is
*/
void CabinetLayoutDockWidget::scheduleReload()
{
	m_dirty = true;
	if (isVisible()) m_reload_timer->start();
}

/**
	@brief CabinetLayoutDockWidget::reloadNow
*/
void CabinetLayoutDockWidget::reloadNow()
{
	if (!isVisible()) return;
	m_dirty = false;
		//The list is rebuilt: keep the selection and the scroll position
	const QUuid selected = m_tree->currentIndex().data(CabinetLayoutDeviceModel::UuidRole).toUuid();
	const int scroll = m_tree->verticalScrollBar()->value();
	m_model->reload();
	applyExpansion();
	if (!selected.isNull()) {
		const QModelIndex index = proxyIndexOf(selected, CabinetLayoutDeviceModel::UuidRole);
		if (index.isValid()) {
				//Scrolling to it would open its folio again
			const bool scrolls = m_tree->hasAutoScroll();
			m_tree->setAutoScroll(false);
			m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
			m_tree->setAutoScroll(scrolls);
		}
	}
	m_tree->verticalScrollBar()->setValue(scroll);
}

/**
	@brief CabinetLayoutDockWidget::applyExpansion
	Opens the folios, except those the user collapsed. While the list is
	filtered every folio is open, to show what matches.
*/
void CabinetLayoutDockWidget::applyExpansion()
{
	m_restoring = true;
	const bool filtered = !m_filter->text().isEmpty();
	for (int row = 0 ; row < m_proxy->rowCount() ; ++row) {
		const QModelIndex index = m_proxy->index(row, 0);
		const QUuid folio = index.data(CabinetLayoutDeviceModel::FolioRole).toUuid();
		m_tree->setExpanded(index, filtered || !m_collapsed.contains(folio));
	}
	m_restoring = false;
}

/**
	@brief CabinetLayoutDockWidget::proxyIndexOf
	@return the row of the list holding @p uuid in @p role
*/
QModelIndex CabinetLayoutDockWidget::proxyIndexOf(const QUuid &uuid, int role) const
{
	const QModelIndexList found = m_proxy->match(m_proxy->index(0, 0), role, uuid, 1,
		Qt::MatchExactly | Qt::MatchRecursive);
	return found.isEmpty() ? QModelIndex() : found.first();
}
