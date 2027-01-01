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
#ifndef PARTSPANELDOCKWIDGET_H
#define PARTSPANELDOCKWIDGET_H

#include "../materiallist/materiallist.h"

#include <QAbstractTableModel>
#include <QDockWidget>
#include <QTreeView>

class QComboBox;
class QLabel;
class QLineEdit;
class QTimer;

/**
	@brief The PartsPanelModel class
	The parts found in the lists in use, one per row: number, description,
	manufacturer. A row carries the part's name (PartPlacement::idOf()) when
	dragged. The parts which say no device type, so have no symbol, are
	greyed out and cannot be dragged.
*/
class PartsPanelModel : public QAbstractTableModel
{
		Q_OBJECT

	public:
		enum Column {Number, Description, Manufacturer, ColumnCount};

		explicit PartsPanelModel(QObject *parent = nullptr) : QAbstractTableModel(parent) {}

		void setParts(const QList<MaterialRecord> &parts);
		MaterialRecord part(const QModelIndex &index) const;

		int rowCount(const QModelIndex &parent = QModelIndex()) const override;
		int columnCount(const QModelIndex &parent = QModelIndex()) const override;
		QVariant data(const QModelIndex &index, int role) const override;
		QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
		Qt::ItemFlags flags(const QModelIndex &index) const override;
		QStringList mimeTypes() const override;
		QMimeData *mimeData(const QModelIndexList &indexes) const override;

	private:
		static bool hasType(const MaterialRecord &record);

		QList<MaterialRecord> m_parts;
};

/**
	@brief The PartsPanelView class
	The list of the panel; the symbol of a part shows under the mouse while
	it is dragged.
*/
class PartsPanelView : public QTreeView
{
		Q_OBJECT

	public:
		using QTreeView::QTreeView;

	protected:
		void startDrag(Qt::DropActions actions) override;
};

/**
	@brief The PartsPanelDockWidget class
	The parts of the materials lists beside the drawing, which stays usable:
	search, then drag a part onto the folio, or double-click it to have its
	symbol follow the mouse.
*/
class PartsPanelDockWidget : public QDockWidget
{
		Q_OBJECT

	public:
		explicit PartsPanelDockWidget(QWidget *parent = nullptr);

		void refresh();

	signals:
		void placeRequested(const MaterialRecord &part);

	protected:
		bool eventFilter(QObject *watched, QEvent *event) override;

	private:
		void search();
		void fillCategories();
		void showContextMenu(const QPoint &pos);

		QLineEdit *m_search = nullptr;
		QComboBox *m_category = nullptr;
		QLabel *m_count = nullptr;
		PartsPanelView *m_view = nullptr;
		PartsPanelModel *m_model = nullptr;
		QTimer *m_timer = nullptr;
			/// The files as they were when last read, and the category of
			/// each part
		QString m_stamp;
		QStringList m_categories;
};

#endif // PARTSPANELDOCKWIDGET_H
