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
#ifndef CABINETLAYOUTDOCKWIDGET_H
#define CABINETLAYOUTDOCKWIDGET_H

#include <QDockWidget>
#include <QPointer>
#include <QSet>
#include <QStandardItemModel>
#include <QUuid>

class Diagram;
class QETProject;
class QLineEdit;
class QSortFilterProxyModel;
class QTimer;
class QTreeView;

/**
	@brief The CabinetLayoutDeviceModel class
	The devices of a project that can have a box on a cabinet layout: the
	ones with a height and a width or a depth, by folio. Read from the
	project database in one query, so the folios not built yet (lazy
	folios) are listed without being built.

	A device which cannot go on the active folio is shown grey and cannot
	be dragged: it lacks the size of the folio's view (width for the
	front view, depth for the side view), or it already has a box in that
	view. Part 3 of the cabinet layout of pull request #1400.
*/
class CabinetLayoutDeviceModel : public QStandardItemModel
{
	Q_OBJECT

	public:
			/// The drag of a device: its uuid
		static const QString MimeType;
			/// The roles of a device row
		enum Role {
			UuidRole = Qt::UserRole + 1,
			PlaceableRole,
			FolioRole
		};

		explicit CabinetLayoutDeviceModel(QObject *parent = nullptr);

		void setProject(QETProject *project);
		QETProject *project() const { return m_project; }
		void setActiveFolio(Diagram *folio);
		void reload();

		static QUuid device(const QMimeData *data);

		QStringList mimeTypes() const override;
		QMimeData *mimeData(const QModelIndexList &indexes) const override;

	private:
		QPointer<QETProject> m_project;
		QPointer<Diagram> m_active_folio;
};

/**
	@brief The CabinetLayoutDockWidget class
	The dock "Cabinet layout": the devices of the current project, to drag
	onto a cabinet layout folio, where each becomes a box of its size.
	Hidden until it is asked for (Display menu); it reads the project
	only while it is shown.
*/
class CabinetLayoutDockWidget : public QDockWidget
{
	Q_OBJECT

	public:
		explicit CabinetLayoutDockWidget(QWidget *parent = nullptr);

		void setProject(QETProject *project);
		void setActiveFolio(Diagram *folio);
		CabinetLayoutDeviceModel *model() const { return m_model; }

	private:
		void scheduleReload();
		void reloadNow();
		void applyExpansion();
		QModelIndex proxyIndexOf(const QUuid &uuid, int role) const;

		CabinetLayoutDeviceModel *m_model = nullptr;
		QSortFilterProxyModel *m_proxy = nullptr;
		QTreeView *m_tree = nullptr;
		QLineEdit *m_filter = nullptr;
		QTimer *m_reload_timer = nullptr;
		QPointer<QETProject> m_project;
		QList<QMetaObject::Connection> m_project_connections;
		bool m_dirty = true;
			//The folios the user collapsed, kept across reloads
		QSet<QUuid> m_collapsed;
		bool m_restoring = false;
};

#endif // CABINETLAYOUTDOCKWIDGET_H
