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
#ifndef TERMINALSTRIPTREEDOCKWIDGET_H
#define TERMINALSTRIPTREEDOCKWIDGET_H

#include <QDockWidget>
#include <QSet>
#include <QPointer>
#include <QHash>
#include <QUuid>

#include <functional>

class QETProject;
class QLineEdit;
class QTreeWidgetItem;
class TerminalStrip;
class RealTerminal;
class QMimeData;

namespace Ui {
	class TerminalStripTreeDockWidget;
}

class TerminalStripTreeDockWidget : public QDockWidget
{
		Q_OBJECT
	private:
		enum TreeWidgetType{
			Root,
			Terminal,
			FreeTerminal,
			Installation,
			Location,
			Strip
		};
			//Role used for data in QTreeWidgetItem
		static constexpr int UUID_USER_ROLE{Qt::UserRole + 1};

	public:
		explicit TerminalStripTreeDockWidget(QETProject *project, QWidget *parent = nullptr);
		~TerminalStripTreeDockWidget();

        void setProject(QETProject *project = nullptr);
		void reload();
		bool currentIsStrip() const;
		TerminalStrip* currentStrip() const;
		QString currentInstallation() const;
		QString currentLocation() const;
		void setSelectedStrip(TerminalStrip *strip);
		QSharedPointer<RealTerminal> currentRealTerminal() const;
		bool currentIsFreeTerminals() const;
		void setDropCheck(std::function<bool()> check);
		void expandAll();
		void collapseAll();

	protected:
		bool eventFilter(QObject *watched, QEvent *event) override;

	signals:
		void currentStripChanged(TerminalStrip *strip);

	private slots:
		void on_m_tree_view_currentItemChanged(QTreeWidgetItem *current, QTreeWidgetItem *previous);

	private:
		void buildTree();
		void applyFilter();
		QString itemKey(const QTreeWidgetItem *item) const;
		QSet<QString> expandedItems() const;
		void expandOnly(const QSet<QString> &items);
		void followSettings();
		bool isFiltering() const;
		QTreeWidgetItem* addTerminalStrip(TerminalStrip *terminal_strip);
		void addFreeTerminal();
		void setCurrentStrip(TerminalStrip *strip);
		TerminalStrip *stripAt(const QPoint &pos) const;
		QVector<QSharedPointer<RealTerminal>> freeTerminals(const QMimeData *mime_data) const;
		bool dropAllowed(const QMimeData *mime_data, const QPoint &pos) const;

	private:
		Ui::TerminalStripTreeDockWidget *ui;
		QPointer<QETProject> m_project;
		QPointer<TerminalStrip> m_current_strip;
			//The folded and unfolded items, kept over a reload; empty
			//before the first one, which unfolds everything
		QSet<QString> m_expanded;
		bool m_built_once = false;
			///What the strips listed must match
			///(QetSettings::stripListFiltered()), nullptr without it
		QLineEdit *m_plant_filter = nullptr;
		QLineEdit *m_location_filter = nullptr;
		QLineEdit *m_name_filter = nullptr;
			///What was unfolded before something was typed in them
		QSet<QString> m_unfolded_before;
		bool m_was_filtering = false;

        QHash<QTreeWidgetItem *, QPointer<TerminalStrip>> m_item_strip_H;
		QHash<QUuid, QSharedPointer<RealTerminal>> m_uuid_terminal_H;
		QHash<QUuid, QPointer<TerminalStrip>> m_uuid_strip_H;
		QVector<QMetaObject::Connection> m_strip_changed_connection;
        bool m_current_is_free_terminal{false};
        QMetaObject::Connection m_project_destroy_connection;
		std::function<bool()> m_drop_check;
		QPoint m_drag_start_pos;
		QUuid m_drag_uuid;
};

#endif // TERMINALSTRIPTREEDOCKWIDGET_H
