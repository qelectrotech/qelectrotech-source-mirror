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
#include "partspaneldockwidget.h"

#include "../materiallist/partcategory.h"
#include "../materiallist/partplacement.h"
#include "../materiallist/partsearch.h"

#include <QComboBox>
#include <QDrag>
#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QMimeData>
#include <QPalette>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

void PartsPanelModel::setParts(const QList<MaterialRecord> &parts)
{
	beginResetModel();
	m_parts = parts;
	endResetModel();
}

MaterialRecord PartsPanelModel::part(const QModelIndex &index) const
{
	return m_parts.value(index.isValid() ? index.row() : -1);
}

bool PartsPanelModel::hasType(const MaterialRecord &record)
{
	return !record.value(QStringLiteral("device_type")).trimmed().isEmpty();
}

int PartsPanelModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : int(m_parts.size());
}

int PartsPanelModel::columnCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : int(ColumnCount);
}

QVariant PartsPanelModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() >= m_parts.size()) return QVariant();
	const MaterialRecord &record = m_parts.at(index.row());
	switch (role) {
		case Qt::DisplayRole:
			switch (index.column()) {
				case Number: return PartSearch::partNumber(record);
				case Description: return record.value(QStringLiteral("description"));
				case Manufacturer: return record.value(QStringLiteral("manufacturer"));
			}
			return QVariant();
		case Qt::ForegroundRole:
			if (!hasType(record))
				return QPalette().brush(QPalette::Disabled, QPalette::Text);
			return QVariant();
		case Qt::ToolTipRole: {
			QStringList lines{PartPlacement::tip(record)};
			if (!hasType(record))
				lines << tr("No device type, so no symbol to place");
			if (!record.other_list.isEmpty())
				lines << tr("List: %1").arg(MaterialList::listName(record.other_list));
			return lines.join(QLatin1Char('\n'));
		}
		default:
			return QVariant();
	}
}

QVariant PartsPanelModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
	switch (section) {
		case Number: return tr("Part number");
		case Description: return tr("Description");
		case Manufacturer: return tr("Manufacturer");
		default: return QVariant();
	}
}

Qt::ItemFlags PartsPanelModel::flags(const QModelIndex &index) const
{
	Qt::ItemFlags flags = QAbstractTableModel::flags(index);
	const MaterialRecord record = part(index);
	if (hasType(record) && !PartPlacement::idOf(record).isEmpty())
		flags |= Qt::ItemIsDragEnabled;
	return flags;
}

QStringList PartsPanelModel::mimeTypes() const
{
	return {QString::fromLatin1(PartPlacement::MimeType)};
}

QMimeData *PartsPanelModel::mimeData(const QModelIndexList &indexes) const
{
	if (indexes.isEmpty()) return nullptr;
	const MaterialRecord record = part(indexes.first());
	auto *mime = new QMimeData;
	mime->setData(QString::fromLatin1(PartPlacement::MimeType),
				  PartPlacement::idOf(record).toUtf8());
		//Dropped in a text field, it is the part's number
	mime->setText(PartSearch::partNumber(record));
	return mime;
}

void PartsPanelView::startDrag(Qt::DropActions)
{
	const QModelIndex index = currentIndex();
	if (!index.isValid() || !(index.flags() & Qt::ItemIsDragEnabled)) return;
	auto *drag = new QDrag(this);
	drag->setMimeData(model()->mimeData({index}));
	if (auto *parts = qobject_cast<PartsPanelModel *>(model())) {
		const QIcon icon = PartPlacement::icon(parts->part(index));
		if (!icon.isNull()) drag->setPixmap(icon.pixmap(QSize(48, 48)));
	}
	drag->exec(Qt::CopyAction);
}

PartsPanelDockWidget::PartsPanelDockWidget(QWidget *parent) :
	QDockWidget(tr("Parts"), parent)
{
	setObjectName(QStringLiteral("parts_panel"));
	auto *content = new QWidget(this);
	auto *layout = new QVBoxLayout(content);
	layout->setContentsMargins(4, 4, 4, 4);

	m_search = new QLineEdit(content);
	m_search->setObjectName(QStringLiteral("partsPanelSearch"));
	m_search->setClearButtonEnabled(true);
	m_search->setPlaceholderText(tr("Part number, description, manufacturer..."));
	m_search->installEventFilter(this);
	layout->addWidget(m_search);

	m_category = new QComboBox(content);
	m_category->setObjectName(QStringLiteral("partsPanelCategory"));
	m_category->setToolTip(tr("Show the parts of one category"));
	layout->addWidget(m_category);

	m_model = new PartsPanelModel(this);
	m_view = new PartsPanelView(content);
	m_view->setObjectName(QStringLiteral("partsPanelList"));
	m_view->setModel(m_model);
	m_view->setRootIsDecorated(false);
	m_view->setUniformRowHeights(true);
	m_view->setAlternatingRowColors(true);
	m_view->setSelectionMode(QAbstractItemView::SingleSelection);
	m_view->setDragEnabled(true);
	m_view->setDragDropMode(QAbstractItemView::DragOnly);
	m_view->setContextMenuPolicy(Qt::CustomContextMenu);
	m_view->setColumnWidth(PartsPanelModel::Number, 110);
	m_view->setColumnWidth(PartsPanelModel::Description, 190);
	layout->addWidget(m_view, 1);

	m_count = new QLabel(content);
	m_count->setObjectName(QStringLiteral("partsPanelCount"));
	m_count->setWordWrap(true);
	layout->addWidget(m_count);
	setWidget(content);

		//A long list is searched once the typing pauses
	m_timer = new QTimer(this);
	m_timer->setSingleShot(true);
	m_timer->setInterval(200);
	connect(m_timer, &QTimer::timeout, this, &PartsPanelDockWidget::search);
	connect(m_search, &QLineEdit::textChanged, m_timer, qOverload<>(&QTimer::start));
	connect(m_category, &QComboBox::activated, this, &PartsPanelDockWidget::search);
	connect(m_view, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex &index) {
		emit placeRequested(m_model->part(index));
	});
	connect(m_view, &QWidget::customContextMenuRequested,
			this, &PartsPanelDockWidget::showContextMenu);
	connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
		if (visible) refresh();
	});
		//The lists may have changed in a window just closed, or in a
		//spreadsheet
	if (parent) parent->installEventFilter(this);
}

/**
	Read the lists again if they changed, and show what the search finds
*/
void PartsPanelDockWidget::refresh()
{
	QString path = MaterialList::configuredPath();
	if (path.isEmpty()) path = MaterialList::defaultPath();
	const QString stamp = MaterialList::filesStamp(path);
	if (stamp == m_stamp) return;
	m_stamp = stamp;

	m_categories.clear();
	for (const MaterialRecord &record : PartPlacement::parts().records)
		m_categories << PartCategory::categoryOf(record);
	fillCategories();
	search();
}

/**
	The categories the lists have, by name, with their number of parts; the one chosen stays chosen while it has some
*/
void PartsPanelDockWidget::fillCategories()
{
	QMap<QString, int> counts;
	for (const QString &category : std::as_const(m_categories)) counts[category]++;
	const QString chosen = m_category->currentData().toString();
	const QSignalBlocker blocker(m_category);
	m_category->clear();
	m_category->addItem(tr("All categories"), QString());
	QStringList keys = counts.keys();
	std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) {
		return PartCategory::translated(a).localeAwareCompare(PartCategory::translated(b)) < 0;
	});
	for (const QString &key : std::as_const(keys))
		//: %1 is a category of parts, %2 how many there are
		m_category->addItem(tr("%1 (%2)").arg(PartCategory::translated(key))
							.arg(counts.value(key)), key);
	m_category->setCurrentIndex(qMax(0, m_category->findData(chosen)));
}

void PartsPanelDockWidget::search()
{
	m_timer->stop();
		//A list changed meanwhile: its categories go with its parts
	QString path = MaterialList::configuredPath();
	if (path.isEmpty()) path = MaterialList::defaultPath();
	if (MaterialList::filesStamp(path) != m_stamp) {
		refresh();
		return;
	}
	const QList<MaterialRecord> &all = PartPlacement::parts().records;
	const QString category = m_category->currentData().toString();
	QList<MaterialRecord> found;
	for (int row : PartSearch::rank(all, m_search->text()))
		if (category.isEmpty() || m_categories.value(row) == category)
			found << all.at(row);
	m_model->setParts(found);
	m_count->setText(all.isEmpty()
		? tr("No parts yet: choose your materials lists in the settings, General > Collections.")
		: tr("%1 of %2 parts").arg(found.size()).arg(all.size()));
}

void PartsPanelDockWidget::showContextMenu(const QPoint &pos)
{
	const QModelIndex index = m_view->indexAt(pos);
	if (!index.isValid()) return;
	const MaterialRecord part = m_model->part(index);
	QMenu menu(this);
	menu.addAction(tr("Place on drawing"), this, [this, part]() {emit placeRequested(part);});
	PartPlacement::addPinAction(&menu, part);
	menu.exec(m_view->viewport()->mapToGlobal(pos));
}

/**
	The main window becomes active: the lists are read again if they changed.
	The up and down keys of the search line move in the list, Enter places
	the part.
*/
bool PartsPanelDockWidget::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_search && event->type() == QEvent::KeyPress) {
		const int key = static_cast<QKeyEvent *>(event)->key();
		if (key == Qt::Key_Down || key == Qt::Key_Up) {
			const int row = m_view->currentIndex().isValid()
					? m_view->currentIndex().row() + (key == Qt::Key_Down ? 1 : -1) : 0;
			if (row >= 0 && row < m_model->rowCount())
				m_view->setCurrentIndex(m_model->index(row, 0));
			return true;
		}
		if (key == Qt::Key_Return || key == Qt::Key_Enter) {
			if (m_timer->isActive()) search();
			const QModelIndex index = m_view->currentIndex().isValid()
					? m_view->currentIndex() : m_model->index(0, 0);
			if (index.isValid()) emit placeRequested(m_model->part(index));
			return true;
		}
	} else if (watched == parent() && event->type() == QEvent::WindowActivate && isVisible()) {
		refresh();
	}
	return QDockWidget::eventFilter(watched, event);
}
