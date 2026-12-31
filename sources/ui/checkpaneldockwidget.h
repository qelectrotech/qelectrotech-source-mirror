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
#ifndef CHECKPANELDOCKWIDGET_H
#define CHECKPANELDOCKWIDGET_H

#include "../projectcheck.h"

#include <QDockWidget>
#include <QHash>
#include <QIcon>
#include <QMetaObject>
#include <QPointer>

class QAction;
class QETProject;
class QLabel;
class QMenu;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

/**
	@brief The CheckPanelDockWidget class
	The Check panel (#1878 B1): runs every check of ProjectCheck on the
	current project when asked and lists the findings, grouped by check,
	the gravest first (ProjectCheck::severity()), each group closed. The
	checks with nothing to say share one closed row at the end; what a
	check could not evaluate stays in the list.
	Double-clicking a finding shows it on its folio. A check can be
	switched off for the project, and a finding accepted with a note so
	that it is no longer listed (#1878 B8, CheckSettings). The results are not
	kept up to date while the project is edited: Run checks again.
	Options holds the choices of the checks which have some (what symbols
	with no wire leaves out), kept in the settings, or in the project when
	it has its own (CheckSettings).
	A finding that can be put right in one step (CheckFixes) is shown in
	bold, and its menu offers the correction, one step on the project's
	undo stack; the checks run again after it.
*/
class CheckPanelDockWidget : public QDockWidget
{
	Q_OBJECT

	public:
		explicit CheckPanelDockWidget(QWidget *parent = nullptr);

			/// Follow @p project; the results of another project are cleared
		void setProject(QETProject *project);
		QETProject *project() const {return m_project;}
			/// The number of findings of the last run
		int findingCount() const {return m_finding_count;}
		QTreeWidget *tree() const {return m_tree;}
		QMenu *optionsMenu() const {return m_options;}
			/// The row of a check, after run()
		QTreeWidgetItem *checkRow(ProjectCheck::Kind kind) const;
			/// Show @p place on its folio, in the editor @p window: select
			/// it and zoom on it
			/// @return false when it is no longer in @p project
		static bool showPlace(QETProject *project, const ProjectCheck::Place &place,
							  QWidget *window);

	public slots:
		void run();
		bool showRow(QTreeWidgetItem *row);
		bool setAccepted(QTreeWidgetItem *row, bool accept, const QString &note = QString());
		bool setCheckEnabled(ProjectCheck::Kind kind, bool enabled);
			/// What the correction of the finding of @p row does, empty
			/// when it has none (CheckFixes::label())
		QString fixOf(QTreeWidgetItem *row) const;
			/// Put the finding of @p row right and run the checks again
		bool applyFix(QTreeWidgetItem *row);
			/// The findings of the check @p kind that have a correction,
			/// the accepted ones left out
		QVector<ProjectCheck::Finding> fixable(ProjectCheck::Kind kind) const;
			/// Put them all right, one undo step, and run the checks again
			/// @return how many were put right
		int applyAllFixes(ProjectCheck::Kind kind);

	private:
		void clear(const QString &summary);
		void buildFolios();
		void fillCheck(QTreeWidgetItem *root, ProjectCheck::Kind kind);
		void updateCheck(QTreeWidgetItem *root);
		void placeCheck(QTreeWidgetItem *root);
		void updateOthers();
		void updateSummary();
		void removeFindings(QTreeWidgetItem *root);
		QTreeWidgetItem *checkOf(QTreeWidgetItem *row) const;
		QTreeWidgetItem *findingRow(QTreeWidgetItem *row) const;
			/// What a check's row says, in the order of the list; the
			/// first three are those of ProjectCheck::Severity
		enum class State {Error, Warning, Notice, Unchecked, Clear, Idle, Off};
		State stateOf(QTreeWidgetItem *root) const;
		QIcon stateIcon(State state) const;
		void showMenu(const QPoint &pos);

		QPointer<QETProject> m_project;
			/// While the folios are built (events are processed), a new
			/// project waits here; run() takes it when the build is done
		bool m_building = false;
		bool m_has_pending = false;
		QPointer<QETProject> m_pending;
		QMetaObject::Connection m_destroyed;
		QPushButton *m_run = nullptr;
		QLabel *m_summary = nullptr;
		QMenu *m_options = nullptr;
		QAction *m_show_accepted = nullptr;
		QTreeWidget *m_tree = nullptr;
			/// The row of each check, by kind, after run()
		QHash<int, QTreeWidgetItem *> m_checks;
			/// The rows holding the checks which found nothing, and those
			/// not run: null when there are none
		QTreeWidgetItem *m_clear = nullptr;
		QTreeWidgetItem *m_not_run = nullptr;
		QHash<QTreeWidgetItem *, ProjectCheck::Place> m_places;
			/// The findings of the last run, by check, for their corrections
		QHash<int, QVector<ProjectCheck::Finding>> m_findings;
		int m_finding_count = 0;
};

#endif // CHECKPANELDOCKWIDGET_H
