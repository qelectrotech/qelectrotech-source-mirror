// SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef ELEMENTTERMINALSWIDGET_H
#define ELEMENTTERMINALSWIDGET_H

#include "abstractelementpropertieseditorwidget.h"
#include "properties/terminallabel.h"

#include <QHash>
#include <QList>
#include <QPointer>

class QCheckBox;
class QComboBox;
class QETProject;
class DiagramContext;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class Terminal;

/**
	@brief The ElementTerminalsWidget class
	The "Terminals" tab of a placed symbol's properties: one row per
	terminal of the symbol, whether its name is shown, what the name says
	and how it is drawn.
	Everything a row changes belongs to this copy of the symbol: the
	definition keeps its own values, and so do the other copies, so three
	copies of one symbol can read differently
	(@see Element::terminalLabels()).
*/
class ElementTerminalsWidget : public AbstractElementPropertiesEditorWidget
{
	Q_OBJECT

	public:
		explicit ElementTerminalsWidget(Element *element, QWidget *parent = nullptr);
		explicit ElementTerminalsWidget(const QList<Element *> &elements, QWidget *parent = nullptr);

		void setElement(Element *element) override;
		void setElements(const QList<Element *> &elements);
		bool isMultiEdit() const { return m_elements.size() > 1; }
		void apply() override;
		void reset() override {updateUi();}
		QUndoCommand *associatedUndo() const override;
		QList<QUndoCommand *> associatedUndos() const;
			/// Put the sides changed in the rows into the informations of
			/// each symbol edited together, which the dialog applies
		void applyMultiChanges(QHash<Element *, DiagramContext> &contexts) const;
		QString title() const override;
		bool setLiveEdit(bool live_edit) override;
		void updateUi() override;

	private:
		/// One row of the table: the terminal it edits, the values the
		/// row holds so far, whether the user has changed them since the
		/// row was filled, and the widgets it is made of
		struct Row
		{
			QPointer<Terminal> terminal;
			TerminalLabel label;
			TerminalLabel original_label;
				/// Set when the user changes the row, cleared when it is
				/// filled again: only such a row can change the symbol
			bool touched = false;
			bool show_touched = false;
			bool name_touched = false;
			bool font_touched = false;
			bool reset_touched = false;
			bool mixed_show = false;
			bool mixed_name = false;
			bool mixed_font = false;
			bool any_from_master = false;
			bool side_touched = false;
			bool mixed_side = false;
			QCheckBox *show = nullptr;
			QLineEdit *name = nullptr;
			QPushButton *font = nullptr;
			QComboBox *side = nullptr;
			QPushButton *reset = nullptr;
		};

		void buildUi();
		void buildRow(int row, Terminal *terminal);
		void buildMultiRow(int row, const QList<Terminal *> &terminals);
		void showRowValues(int row);
		void nameChanged(int row);
		void showChanged(int row);
		void fontClicked(int row);
		void resetClicked(int row);
		void sideChanged(int row);
			/// Whether the Side column is there: the symbol is a terminal
			/// and the project uses the sides of its terminals
		bool showsSides() const;
		void showSideColumn(bool shown);
		void buildSide(int row, const QList<Terminal *> &terminals);
			/// The informations of @p element with the sides of the rows
			/// the user changed, @p infos its informations so far
		DiagramContext withSides(Element *element,
								 const DiagramContext &infos) const;
			/// Follow the option of the project of the symbol shown
		void followProject();
			/// The informations changed from outside: an undo of a side
		void elementInfoChange();
			/// The symbol changed from outside: an undo, a redo, the
			/// other properties of it -- show what it has now
		void terminalLabelsChanged();

	private:
		QTableWidget *m_table = nullptr;
		QLabel *m_empty_lb = nullptr;
		QList<Row> m_rows;
		QList<QPointer<Element>> m_elements;
		QPointer<QETProject> m_project;
			/// The sides the rows were filled from
		QString m_shown_sides;
			/// Set while this editor pushes its own step, so the signal
			/// it makes does not rebuild the rows under the typing
		bool m_pushing = false;
};

#endif // ELEMENTTERMINALSWIDGET_H
