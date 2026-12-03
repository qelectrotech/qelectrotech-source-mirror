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
#ifndef PANELASSISTANT_H
#define PANELASSISTANT_H

#include <QDialog>
#include <QDockWidget>
#include <QPointer>

#include <functional>

class Diagram;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QSpinBox;
class QTimer;

/**
	@brief The layout check as a side panel: every finding of every
	mounting surface of the folio shown (PanelCheck), with the wiring and
	the devices not placed yet as grey notes. A click on a finding selects
	the part and shows it; the list follows each change of the folio and
	the folio the editor shows.
*/
class PanelCheckDock : public QDockWidget
{
	Q_OBJECT

	public:
		explicit PanelCheckDock(QWidget *parent = nullptr);
			/// where the panel finds the folio the editor shows
		void setDiagramSource(const std::function<Diagram *()> &source);
		int findings() const {return m_findings;}
		QListWidget *list() const {return m_list;}
			/// the fill of a duct that is a finding, %; kept in the settings
		static double fillLimit();
		static void setFillLimit(double percent);

	public slots:
		void refresh();

	private:
		void follow();
		void showItem(QListWidgetItem *item);

		std::function<Diagram *()> m_source;
		QPointer<Diagram> m_diagram;
		QListWidget *m_list = nullptr;
		QLabel *m_summary = nullptr;
		QDoubleSpinBox *m_limit = nullptr;
		QTimer *m_timer = nullptr;
		QTimer *m_follow = nullptr;
		int m_findings = 0;
};

/**
	@brief "Build cabinet layout...": the cabinet layout in a few guided
	steps instead of single commands: the mounting surface, rails and
	ducts as a grid, the devices and terminal strips of the schematic, the
	check and the manufacturing files. Each step shows whether it is done
	and can be run again; the steps are the commands of the menu.
*/
class PanelAssistant : public QDialog
{
	Q_OBJECT

	public:
		struct Actions {
			std::function<void()> surface;      ///< insert a mounting surface (dialog)
			std::function<void()> devices;      ///< place the devices of the schematic
			std::function<void()> terminals;    ///< place the terminal strips
			std::function<void()> check;        ///< show the layout check
			std::function<void()> dxf;          ///< export the drilling patterns
			std::function<void()> wire_list;    ///< export the wire list
				/// the folio the editor shows: a step may have made a new one
			std::function<Diagram *()> current;
		};
		PanelAssistant(Diagram *diagram, const Actions &actions, QWidget *parent = nullptr);

			/// for the tests: the state text of each step
		QStringList states() const;

	public slots:
		void updateSteps();

	private:
		void follow(Diagram *diagram);

		QPointer<Diagram> m_diagram;
		Actions m_actions;
		QList<QLabel *> m_marks;
		QList<QLabel *> m_states;
		QSpinBox *m_rows = nullptr;
		QDoubleSpinBox *m_duct = nullptr;
		bool m_running = false;   ///< a step is at work
};

#endif // PANELASSISTANT_H
