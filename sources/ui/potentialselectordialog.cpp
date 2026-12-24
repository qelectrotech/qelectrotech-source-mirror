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

#include "potentialselectordialog.h"

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <qet.h>
#include <autoNum/assignvariables.h>
#include <diagram.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/reportelement.h>
#include <qetgraphicsitem/terminal.h>
#include <ui_potentialselectordialog.h>
#include <utils/conductorcreator.h>
#include "formulaassistantdialog.h"

#include <QHash>
#include <QRadioButton>

#include <algorithm>

//### BEGIN PRIVATE CLASS ###//

/**
	@brief AbstractPotentialSelector::addPotential
	@param terminals : where to look for a wire. One without a wire of its
	own can be on a potential all the same, through a folio report or the
	other side of a terminal (@see ConductorCreator::existingPotential)
*/
void AbstractPotentialSelector::addPotential(const QList<Terminal *> &terminals)
{
	for (Conductor *wire : ConductorCreator::existingPotential(terminals))
	{
		if (std::any_of(m_potentials.cbegin(), m_potentials.cend(),
						[wire](const Potential &known) {
							return known.conductors.contains(wire);}))
			continue;
		Potential potential;
		potential.seq_num = wire->sequenceNum();
		potential.conductors = wire->relatedPotentialConductors().values();
		potential.conductors.append(wire);
		for (const Conductor *c : std::as_const(potential.conductors))
			potential.properties << c->properties();
		m_potentials << potential;
	}
}

/**
	@brief The NewConductorPotentialSelector class
	Used for getting the conductor properties when two potentials are linked by a conductor
*/
class NewConductorPotentialSelector : public AbstractPotentialSelector
{
	public:
		NewConductorPotentialSelector(Conductor *conductor)
		{
			Terminal *terminal_1 = conductor->terminal1;
			Terminal *terminal_2 = conductor->terminal2;
			//We temporarily remove the conductor of its two terminals,
			//to get the two existing potential
			terminal_1->removeConductor(conductor);
			terminal_2->removeConductor(conductor);

			addPotential({terminal_1});
			addPotential({terminal_2});

				//Re-add conductor to his terminals.
			terminal_1->addConductor(conductor);
			terminal_2->addConductor(conductor);
		}

			//There isn't a potential at terminal 1 or 2.
		bool isValid() const override {return !m_potentials.isEmpty();}
};

/**
	@brief The LinkReportPotentialSelector class
	Use for getting the conductor properties when two potentials are linked with a folio report
*/
class LinkReportPotentialSelector : public AbstractPotentialSelector
{
	public:
		LinkReportPotentialSelector(Element *report)
		{
			if ((report->linkType() & Element::AllReport) && !report->isFree())
			{
				//We temporarily unlink report to get the existing potentials:
				//the one of the report, and the one of what it is linked to. A
				//star is linked to several reports, each with its potential
				const QList<Element *> partners = report->linkedElements();
				report->unlinkAllElements();

				addPotential(report->terminals());
				for (const Element *partner : partners)
					addPotential(partner->terminals());

					//We relink the report
				for (Element *partner : partners)
					report->linkToElement(partner);
			}
		}

		bool isValid() const override {return m_potentials.size() > 1;}
};

//### END PRIVATE CLASS ###//


ConductorProperties PotentialSelectorDialog::chosenProperties(QList<ConductorProperties> list, QWidget *widget, bool *cancelled)
{
	if (cancelled)
		*cancelled = false;

	if (list.isEmpty()) {
		return ConductorProperties() ;
	} else if (list.size() == 1) {
		return list.first();
	}

	QDialog dialog(widget);
	QVBoxLayout layout(widget);
	dialog.setLayout(&layout);
	QLabel label(tr("Please select an electrical potential from the list \n"
					"to use for the new potential"));
	layout.addWidget(&label);

	QHash <QRadioButton *, ConductorProperties> H;
	for (ConductorProperties cp : list)
	{
		QString text;
		if(!cp.text.isEmpty())
			text.append(tr("\nNumber: %1").arg(cp.text));
		if(!cp.m_function.isEmpty())
			text.append(tr("\nFunction : %1").arg(cp.m_function));
		if(!cp.m_tension_protocol.isEmpty())
			text.append(tr("\nVoltage / Protocol : %1").arg(cp.m_tension_protocol));
		if(!cp.m_wire_color.isEmpty())
			text.append(tr("\nConductor color : %1").arg(cp.m_wire_color));
		if(!cp.m_wire_section.isEmpty())
			text.append(tr("\nConductor section : %1").arg(cp.m_wire_section));

		QRadioButton *b = new QRadioButton(text, &dialog);
		layout.addWidget(b);
		H.insert(b, cp);
	}

	// Pre-select the first entry: without this, accepting the dialog without
	// ever touching a radio button silently returned blank properties too,
	// the same failure mode as the missing Cancel button below.
	if (!H.isEmpty())
		H.constBegin().key()->setChecked(true);

	QDialogButtonBox *button_box = new QDialogButtonBox(
				QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	layout.addWidget(button_box);
	connect(button_box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(button_box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

	if (dialog.exec() != QDialog::Accepted) {
		if (cancelled)
			*cancelled = true;
		return ConductorProperties();
	}

	for (QRadioButton *b : H.keys()) {
		if(b->isChecked()) {
			return H.value(b);
		}
	}

	return ConductorProperties();
}

/**
	@brief PotentialSelectorDialog::PotentialSelectorDialog
	Constructor when we link two potentiels together, with a conductor
	@param conductor : the new conductor who connect to existing potential
	@param parent_undo : undo parent to use.
	@param parent : parent widget.
*/
PotentialSelectorDialog::PotentialSelectorDialog(Conductor *conductor,
						 QUndoCommand *parent_undo,
						 QWidget *parent) :
	QDialog(parent),
	ui(new Ui::PotentialSelectorDialog),
	m_conductor(conductor),
	m_report(nullptr),
	m_parent_undo(parent_undo)
{
	ui->setupUi(this);
	QET::trackDialogGeometry(this);
	m_potential_selector = new NewConductorPotentialSelector(conductor);
	buildWidget();
}

/**
	@brief PotentialSelectorDialog::PotentialSelectorDialog
	Constructor when we link two potentiels together, with a folio report.
	@param report : one of the report used to link the potentials
	(report must be linked to another report)
	@param parent_undo : undo parent to use
	@param parent : parent widget
*/
PotentialSelectorDialog::PotentialSelectorDialog(Element *report,
						 QUndoCommand *parent_undo,
						 QWidget *parent) :
	QDialog(parent),
	ui(new Ui::PotentialSelectorDialog),
	m_conductor(nullptr),
	m_report(report),
	m_parent_undo(parent_undo)
{
	ui->setupUi(this);
	QET::trackDialogGeometry(this);
	m_potential_selector = new LinkReportPotentialSelector(report);
	buildWidget();
}

PotentialSelectorDialog::~PotentialSelectorDialog()
{
	delete ui;
	delete m_potential_selector;
}

/**
	@brief PotentialSelectorDialog::hasChoice
	@return whether there are several potentials to choose from: there is
	nothing to ask otherwise
*/
bool PotentialSelectorDialog::hasChoice() const
{
	return m_potential_selector->m_potentials.size() > 1;
}

/**
	@brief PotentialSelectorDialog::buildWidget
	Build the dialog
*/
void PotentialSelectorDialog::buildWidget()
{
	const auto &potentials = m_potential_selector->m_potentials;
		//The potential with the most conductors at first position, checked
	QList<int> order;
	for (int i = 0 ; i < potentials.size() ; ++i) {
		order << i;
		m_all_conductors << potentials.at(i).conductors;
	}
	std::stable_sort(order.begin(), order.end(), [&potentials](int a, int b) {
		return potentials.at(a).conductors.size() > potentials.at(b).conductors.size();
	});

	int position = 0;
	for (const int index : std::as_const(order))
	{
		const auto &potential = potentials.at(index);
		QString text(tr("%n conductors make up the following potential :",
				"",
				int(potential.conductors.size())));
		const ConductorProperties cp = potential.properties.first();
		if(!cp.text.isEmpty())
			text.append(tr("\nNumber: %1").arg(cp.text));
		if(!cp.m_function.isEmpty())
			text.append(tr("\nFunction : %1").arg(cp.m_function));
		if(!cp.m_tension_protocol.isEmpty())
			text.append(tr("\nVoltage / Protocol : %1").arg(cp.m_tension_protocol));
		if(!cp.m_wire_color.isEmpty())
			text.append(tr("\nConductor color : %1").arg(cp.m_wire_color));
		if(!cp.m_wire_section.isEmpty())
			text.append(tr("\nConductor section : %1").arg(cp.m_wire_section));

		auto *button = new QRadioButton(text, this);
		connect(button, &QRadioButton::toggled, this, [this, index](bool checked)
		{
			if (!checked)
				return;
			const auto &all = m_potential_selector->m_potentials;
			m_sequential_num = all.at(index).seq_num;
			m_properties_list = all.at(index).properties;
			m_conductors_to_change.clear();
			for (int i = 0 ; i < all.size() ; ++i)
				if (i != index)
					m_conductors_to_change << all.at(i).conductors;
		});
		ui->verticalLayout->insertWidget(++position, button);
		if (position == 1)
			button->setChecked(true);
	}

#if TODO_LIST
#pragma message("@TODO Add Kabel and Bus to qet")
	QRadioButton *rbk = new QRadioButton(
				tr("Add to cable: %1")
				.arg("wouldn't this be nice?"), this);
	QRadioButton *rbb = new QRadioButton(
				tr("Add to bus: %1")
				.arg("wouldn't this be nice?"), this);
#endif
		//Two choices that do nothing yet are not offered
#if TODO_LIST
	ui->verticalLayout->insertWidget(++position, rbk);
	ui->verticalLayout->insertWidget(++position, rbb);
#endif
}

/**
	@brief PotentialSelectorDialog::on_buttonBox_accepted
	Action when user click on OK button
*/
void PotentialSelectorDialog::on_buttonBox_accepted()
{
	if (!m_potential_selector->isValid())
		return;

	QUndoCommand *undo = nullptr;
	if (m_parent_undo)
		undo = m_parent_undo;
	else
		undo = new QUndoCommand(
				tr("Edit the properties of several conductors",
				   "undo caption"));

	Diagram * diagram = nullptr;

	if (m_report)
	{
		if ((m_report->linkType() & Element::AllReport)
				&& !m_report->isFree())
		{
			if (m_report->diagram())
				diagram = m_report->diagram();

			QVariant old_value, new_value;
			QVariant old_seq, new_seq;
			new_seq.setValue(m_sequential_num);

			//Set the new properties for each conductors of the new potential
			foreach(Conductor *cond, m_conductors_to_change)
			{
				ConductorProperties new_properties = cond->properties();
				new_properties.applyForEqualAttributes(m_properties_list);
				old_value.setValue(cond->properties());
				new_value.setValue(new_properties);
				old_seq.setValue(cond->sequenceNum());
				new QPropertyUndoCommand(cond,
							 "sequenceNum",
							 old_seq,
							 new_seq,
							 undo);
				new QPropertyUndoCommand(cond,
							 "properties",
							 old_value,
							 new_value,
							 undo);
			}

			//Check if formula of the new potential
			// have incompatible variable with folio report
			QRegularExpression rx ("%sequf_|%seqtf_|%seqhf_|%id|%F|%M|%LM");
			foreach(ConductorProperties cp, m_properties_list)
			{
				if (cp.m_formula.contains(rx))
				{
					QStringList forbidden_str;
					forbidden_str << "%sequf_"
						      << "%seqtf_"
						      << "%seqhf_"
						      << "%id"
						      << "%F"
						      << "%M"
						      << "%LM";

					QString text(tr("The new potential formula contains variables incompatible with sheet references.\n"
									"Please enter a compatible formula for this potential.\n"
									"The following variables are incompatible:\n"
									"%sequf_  %seqtf_  %seqhf_  %id  %F  %M  %LM"));
					FormulaAssistantDialog fag(this);
					fag.setForbiddenVariables(forbidden_str);
					fag.setText(text);
					fag.setFormula(cp.m_formula);
					fag.exec();

					QString new_formula = fag.formula();
					foreach(Conductor *cond, m_all_conductors)
					{
						old_value.setValue(cond->properties());
						ConductorProperties new_properties = cond->properties();
						new_properties.m_formula = new_formula;
						new_value.setValue(new_properties);
						new QPropertyUndoCommand(cond,
									 "properties",
									 old_value,
									 new_value,
									 undo);
					}

					break;
				}
			}
		}
	}

	else if (m_conductor)
	{
		if (m_conductor->diagram())
			diagram = m_conductor->diagram();

		ConductorProperties new_properties = m_conductor->properties();
		new_properties.applyForEqualAttributes(m_properties_list);

		QVariant old_value, new_value;
		old_value.setValue(m_conductor->properties());
		new_value.setValue(new_properties);

		QVariant old_seq, new_seq;
		old_seq.setValue(m_conductor->sequenceNum());
		new_seq.setValue(m_sequential_num);

		new QPropertyUndoCommand(m_conductor,
					 "sequenceNum",
					 old_seq,
					 new_seq,
					 undo);
		new QPropertyUndoCommand(m_conductor,
					 "properties",
					 old_value,
					 new_value,
					 undo);

			//Set the new properties for each conductors of the new potential
		foreach(Conductor *cond, m_conductor->relatedPotentialConductors())
		{
			new_properties = cond->properties();
			new_properties.applyForEqualAttributes(m_properties_list);
			old_value.setValue(cond->properties());
			new_value.setValue(new_properties);
			old_seq.setValue(cond->sequenceNum());
			new QPropertyUndoCommand(cond,
						 "sequenceNum",
						 old_seq,
						 new_seq,
						 undo);
			new QPropertyUndoCommand(cond,
						 "properties",
						 old_value,
						 new_value,
						 undo);
		}
	}

	//There is an undo parent, we stop here,
	//the owner of m_parent_undo will push it to an undo stack
	if (m_parent_undo)
		return;
	//There isn't a parent, we push the undo command to diagram undo stack.
	if (diagram)
		diagram->undoStack().push(undo);
}
