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
#ifndef POTENTIALSELECTORDIALOG_H
#define POTENTIALSELECTORDIALOG_H

#include <autoNum/assignvariables.h>
#include <conductorproperties.h>

#include <QDialog>
class Conductor;
class QUndoCommand;
class Element;
class Terminal;

class AbstractPotentialSelector
{
	public:
		virtual ~AbstractPotentialSelector() {}
		virtual bool isValid() const = 0;

			/// One of the potentials to be joined: its wires, and what
			/// each of them says, the wire nearest to the join first
		struct Potential
		{
			autonum::sequentialNumbers seq_num;
			QList<ConductorProperties> properties;
			QList<Conductor *> conductors;
		};
		QList<Potential> m_potentials;

	protected:
			/// Add the potential @p terminals are on; none when they have
			/// no wire, or one already added
		void addPotential(const QList<Terminal *> &terminals);
};

namespace Ui {
	class PotentialSelectorDialog;
}

/**
	@brief The PotentialSelectorDialog class
	This dialog is used when user try to connect
	two existing potential together, or more with a star of folio reports.
	The dialog ask to user to make a choice between
	the properties of the existing potentials,
	to apply it for the new potential.

	Each constructor have a QUndoCommand parent_undo for parameter
	If parent_undo isn't null, when user click on OK button,
	the dialog will use the parent-undo
	as parent of the undo command that describe the changes.
	If parent_undo is null, the created undo-command is push
	to the undo stack of the parent diagram of a conductor in potential.
	else we apply the change without a QUndoCommand.

	the static function chosenProperties,
	open a dialog who ask user to make a choice between the given
	properties. If the dialog is cancelled (Cancel button, Escape, or the
	window's close button) and @a cancelled is non-null, *cancelled is set
	to true and an empty ConductorProperties() is returned; callers that
	care about a real cancellation (as opposed to "no properties to choose
	from") should check it rather than relying on the returned value alone.
	@a about, when given, is shown above the question: what it is about,
	when several are asked in a row.
*/
class PotentialSelectorDialog : public QDialog
{
		Q_OBJECT
	
	public:
		static ConductorProperties chosenProperties(
				QList<ConductorProperties> list,
				QWidget *parent = nullptr,
				bool *cancelled = nullptr,
				const QString &about = QString());

	public:
		explicit PotentialSelectorDialog(
				Conductor *conductor,
				QUndoCommand *parent_undo = nullptr,
				QWidget *parent = nullptr);
		explicit PotentialSelectorDialog(
				Element *report,
				QUndoCommand *parent_undo = nullptr,
				QWidget *parent = nullptr,
				const QList<Element *> &added = {});
		~PotentialSelectorDialog() override;
			/// Whether there are several potentials to choose from
		bool hasChoice() const;
			/// The wire nearest to the join, nullptr when there is none
		Conductor *nearestWire() const;
	

	private slots:
		void on_buttonBox_accepted();

	private:
		void buildWidget();

	private:
		Ui::PotentialSelectorDialog *ui;
		Conductor *m_conductor;
		Element *m_report;
		QUndoCommand *m_parent_undo;
		autonum::sequentialNumbers m_sequential_num;
		AbstractPotentialSelector *m_potential_selector;
		QList <ConductorProperties> m_properties_list;
		QList <Conductor *> m_conductors_to_change;
			/// The choices offered, each by the places of its potentials in
			/// m_potentials: those of a star that say the same are one
		QList<QList<int>> m_choices;
		int m_selected = 0;
			/// The wires of every potential, the chosen one's included
		QList <Conductor *> m_all_conductors;
};
#endif // POTENTIALSELECTORDIALOG_H
