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
#include "conductorautonumerotation.h"
#include "qetproject.h"
#include "QPropertyUndoCommand/qpropertyundocommand.h"
#include "autoNum/assignvariables.h"
#include "autoNum/numerotationcontextcommands.h"
#include "autoNum/wirenumberpattern.h"
#include "diagram.h"
#include "qet.h"
#include "qetdiagrameditor.h"
#include "ui/potentialselectordialog.h"
#include "undocommand/setautonumcontextcommand.h"
#include "utils/conductorcreator.h"

#include <QSet>
#include <optional>

/// @return true if a part of @p numbering counts per folio
static bool countsPerFolio(const NumerotationContext &numbering)
{
	const autonum::sequentialNumbers parts =
			autonum::sequenceOf(numbering);
	return !parts.unit_folio.isEmpty() || !parts.ten_folio.isEmpty()
			|| !parts.hundred_folio.isEmpty();
}

/**
	@brief textsInUse
	@param diagram
	@param numbering : the numbering a number is wanted from
	@param also : wires which are not on the folio yet
	@param besides : a wire which does not count
	@return the numbers the wires of @p diagram have. Those given by
	@p numbering are there as firstFree() reads them too: what it shows
	of the wire itself, its colour say, is not worked out, as the wire to
	number may not exist yet. Nothing for a numbering which has no part
	counting per folio: it passes over no number.
*/
static QSet<QString> textsInUse(
		Diagram *diagram,
		const NumerotationContext &numbering,
		const QList<Conductor *> &also = {},
		const Conductor *besides = nullptr)
{
	QSet<QString> texts;
	if (!countsPerFolio(numbering))
		return texts;
	const QString formula =
			autonum::numerotationContextToFormula(numbering);
	const QList<Conductor *> wires = diagram->conductors() + also;
	for (const Conductor *wire : wires)
	{
			//The text of a pipe or a signal is no wire number
		if (wire == besides
				|| wire->medium() != TerminalData::Electrical)
			continue;
		const ConductorProperties properties = wire->properties();
		texts << properties.text;
		if (properties.m_formula == formula)
		{
			autonum::sequentialNumbers numbers = wire->sequenceNum();
			texts << autonum::AssignVariables::formulaToLabel(
					formula, numbers, diagram);
		}
	}
	return texts;
}

/**
	@brief firstFree
	@return @p context, gone on to the first number which is not one of
	@p used. A numbering which cannot go on stays as it is, as does one
	with no part counting per folio: its count is the project's, and is
	put back by hand to give numbers again.
*/
static NumerotationContext firstFree(
		NumerotationContext context,
		Diagram *diagram,
		const QSet<QString> &used)
{
	if (!countsPerFolio(context))
		return context;
	const QString formula = autonum::numerotationContextToFormula(context);
	const NumerotationContext first = context;
	QSet<QString> seen;
	while (true)
	{
		autonum::sequentialNumbers numbers = autonum::sequenceOf(context);
		const QString text = autonum::AssignVariables::formulaToLabel(
				formula, numbers, diagram);
		if (!used.contains(text))
			return context;
			//Come round: a fixed text, or a cycle with no number left
		if (seen.contains(text))
			return first;
		seen << text;
		context = NumerotationContextCommands(context, diagram).next();
	}
}

/**
	@brief takeNumber
	Take the next number of the numbering @p scheme on @p diagram: the
	parts counting per folio go on from that folio's own counter, whatever
	folio was numbered since, and the counter moves with them
	@param context : the numbering; gets the values of the number taken
	@param numbers : receives the numbers taken
	@param used : the numbers not to give again
	@return the folio's counter before and after, for the undo command;
	nothing for a numbering with no part counting per folio
*/
static std::optional<autonum::FolioCounterChange> takeNumber(
		NumerotationContext &context,
		autonum::sequentialNumbers &numbers,
		Diagram *diagram,
		const QString &scheme,
		const QSet<QString> &used)
{
	constexpr auto owner = autonum::FolioCounterOwner::Conductor;
		//Plant counters continue the count of the folio's plant
	QETProject *project = diagram->project();
	const QString plant = diagram->border_and_titleblock.plant();
	context = autonum::plantCounters(context, project, plant, scheme);
	context = autonum::folioCounters(context, diagram, scheme, owner);
	context = firstFree(context, diagram, used);
	autonum::storePlantCounters(project, plant, scheme, context);

	autonum::FolioCounterChange change;
	change.before = autonum::folioCounterState(diagram, scheme, owner);
	autonum::setSequential(autonum::numerotationContextToFormula(context),
			       numbers, context, diagram, scheme, owner);
	const autonum::sequentialNumbers given = autonum::folioNumbersBefore(
				NumerotationContextCommands(context, diagram).next());
	if (given.unit_folio.isEmpty() && given.ten_folio.isEmpty()
			&& given.hundred_folio.isEmpty()) {
		return std::nullopt;
	}
	autonum::storeFolioSequential(diagram, scheme, given, owner);
	change.after = autonum::folioCounterState(diagram, scheme, owner);
	return change;
}

/**
	@brief ConductorAutoNumerotation::ConductorAutoNumerotation
	Constructor of autonum, after create a class,
	call numerate to apply the autonum.
	When autonum is applyed,
	they do with an undo command added to the stack of diagram.
	If you give a parent_undo at constructor,
	the undo command create in this class have parent_undo for parent,
	and wasn't added to the stack of diagram
	(it's the responsabillty of the parent_undo)
	@param conductor   : the conductor to apply automatic numerotation
	@param diagram     : the diagram of conductor
	@param parent_undo : parent undo command
*/
ConductorAutoNumerotation::ConductorAutoNumerotation(
		Conductor *conductor,
		Diagram *diagram,
		QUndoCommand *parent_undo) :
	m_diagram      (diagram),
	m_conductor     (conductor),
	conductor_list (conductor -> relatedPotentialConductors().values()),
	m_parent_undo  (parent_undo)
{}

/**
	@brief ConductorAutoNumerotation::numerate
	execute the automatic numerotation
*/
void ConductorAutoNumerotation::numerate()
{
	if (!m_conductor) return;
		//A wire number is for a wire: a pipe or a signal gets none
	if (m_conductor->medium() != TerminalData::Electrical) return;
	if (conductor_list.size() >= 1 ) numeratePotential();
	else if (m_conductor -> properties().type == ConductorProperties::Multi)
		numerateNewConductor();
}

/**
	@brief ConductorAutoNumerotation::isActive
	@return true if a new wire drawn on @p diagram gets a number: by the
	pattern of the project, or by the numbering chosen for the folio
*/
bool ConductorAutoNumerotation::isActive(Diagram *diagram)
{
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project)
		return false;
	if (WireNumberPattern::settings(project).active)
		return true;
	const QString name = diagram->conductorsAutonumName();
	return !name.isEmpty() && !project->conductorAutoNum(name).isEmpty();
}

/**
	@brief ConductorAutoNumerotation::nextTexts
	@param diagram
	@param wires : wires of different potentials
	@param step : the other wires of the step being made, not on the
	folio yet, whose numbers are taken
	@param leaving : wires still on the folio that go with the step; no
	number they have is given again
	@return the numbers @p wires would get one after the other, each for
	its whole potential. Nothing is changed and no counter goes on.
*/
QStringList ConductorAutoNumerotation::nextTexts(
		Diagram *diagram,
		const QList<Conductor *> &wires,
		const QList<Conductor *> &step,
		const QList<Conductor *> &leaving)
{
	QStringList texts;
	QETProject *project = diagram->project();
	const WireNumberPattern::Settings pattern =
		WireNumberPattern::settings(project);
	if (pattern.active)
	{
			//The pattern gives a number to the potentials without
			//one: take theirs away for as long as it looks
		struct Before {
			Conductor *wire;
			ConductorProperties properties;
			bool frozen;
		};
		QList<Before> before;
		for (Conductor *wire : wires)
		{
			QSet<Conductor *> potential =
				wire->relatedPotentialConductors();
			potential.insert(wire);
			for (Conductor *c : std::as_const(potential))
			{
				before << Before {c, c->properties(),
						  c->isFreezeLabel()};
				ConductorProperties cp = c->properties();
				cp.text.clear();
				cp.m_formula.clear();
				c->setFreezeLabel(false);
				c->setProperties(cp);
			}
		}
		QList<Conductor *> drawn = wires;
		for (Conductor *c : step)
			if (!drawn.contains(c))
				drawn << c;
		const WireNumberPattern::Plan plan =
			WireNumberPattern::plan(project, pattern, drawn, leaving);
		for (const Before &b : std::as_const(before))
		{
			b.wire->setProperties(b.properties);
			b.wire->setFreezeLabel(b.frozen);
		}
		for (Conductor *wire : wires)
		{
			QString text;
			for (const WireNumberPattern::Change &change : plan.changes)
				if (change.wires.contains(wire))
					text = change.new_text;
			texts << text;
		}
		return texts;
	}

	const QString scheme = diagram->conductorsAutonumName();
	NumerotationContext context = autonum::folioCounters(
		autonum::plantCounters(
			project->conductorAutoNum(scheme),
			project,
			diagram->border_and_titleblock.plant(),
			scheme),
		diagram, scheme, autonum::FolioCounterOwner::Conductor);
	const QString formula = autonum::numerotationContextToFormula(context);
		//The numbers given here, which the wires do not have yet
	QSet<QString> given;
	for (const Conductor *wire : wires)
	{
		context = firstFree(context, diagram,
				    textsInUse(diagram, context, step, wire)
				    + given);
		autonum::sequentialNumbers numbers = autonum::sequenceOf(context);
		texts << autonum::AssignVariables::formulaToLabel(
				formula, numbers, diagram);
		given << texts.last();
		context = NumerotationContextCommands(context, diagram).next();
	}
	return texts;
}

/**
	@brief ConductorAutoNumerotation::numerateAnew
	Give the conductor, and every wire of its potential, the next number
	in place of the one they have. Needs the parent undo command.
	@param step : the other wires of the step being made
	@param leaving : the wires that go with it (@see nextTexts)
*/
void ConductorAutoNumerotation::numerateAnew(
		const QList<Conductor *> &step,
		const QList<Conductor *> &leaving)
{
	if (!m_conductor || !m_parent_undo || !isActive(m_diagram)) return;
		//A wire number is for a wire, as in numerate()
	if (m_conductor->medium() != TerminalData::Electrical) return;

	const QList<Conductor *> others = conductor_list;
	ConductorProperties number;
	if (WireNumberPattern::settings(m_diagram->project()).active)
	{
		number.text = nextTexts(m_diagram, {m_conductor},
					step, leaving).first();
		if (number.text.isEmpty()) return;
		setNumber(m_conductor, number, m_conductor->sequenceNum());
	}
	else
	{
			//As a wire on no potential yet, whose number the others
			//then take with its formula and its counters
		conductor_list.clear();
		m_conductor->replaceSequenceNum(autonum::sequentialNumbers());
		numerateNewConductor(step);
		conductor_list = others;
		number = m_conductor->properties();
	}
	for (Conductor *other : others)
		setNumber(other, number, m_conductor->sequenceNum());
}

/**
	@brief ConductorAutoNumerotation::setNumber
	Give @p wire the text and the formula of @p number and the counters
	@p sequence, under the parent undo command and at once
*/
void ConductorAutoNumerotation::setNumber(
		Conductor *wire,
		const ConductorProperties &number,
		const autonum::sequentialNumbers &sequence)
{
	const ConductorProperties old_properties = wire->properties();
	ConductorProperties new_properties = old_properties;
	new_properties.text = number.text;
	new_properties.m_formula = number.m_formula;

		//The text is worked out from the formula with the counters:
		//they are set before the properties, and after them too, which
		//is before them for the undo. A wire whose number was frozen
		//since then does not work its text out on the counters alone
	QVariant old_sequence, new_sequence, old_value, new_value;
	old_sequence.setValue(wire->sequenceNum());
	new_sequence.setValue(sequence);
	old_value.setValue(old_properties);
	new_value.setValue(new_properties);
	new QPropertyUndoCommand(wire, "sequenceNum", old_sequence,
				 new_sequence, m_parent_undo);
	new QPropertyUndoCommand(wire, "properties", old_value,
				 new_value, m_parent_undo);
	new QPropertyUndoCommand(wire, "sequenceNum", old_sequence,
				 new_sequence, m_parent_undo);
	wire->replaceSequenceNum(sequence);
	wire->setProperties(new_properties);
}

/**
	@brief ConductorAutoNumerotation::applyText
	apply the text t to conductor_
	and all conductors at the same potential
	@param t : Conductor text
*/
void ConductorAutoNumerotation::applyText(const QString& t)
{
	if (!m_conductor) return;

	QVariant old_value, new_value;
	ConductorProperties cp = m_conductor -> properties();
	old_value.setValue(cp);
	cp.text = t;
	new_value.setValue(cp);

	QUndoCommand *undo = nullptr;

	if (m_parent_undo)
	{
		new QPropertyUndoCommand(
					m_conductor,
					"properties",
					old_value,
					new_value,
					m_parent_undo);
		undo = m_parent_undo;
			//The parent is pushed only once the whole step is made:
			//the next wire of the same step, on this potential, takes
			//its text from this one and must find it already there
		m_conductor->setProperties(cp);
	}
	else
	{
		undo = new QUndoCommand();
		new QPropertyUndoCommand(
					m_conductor,
					"properties",
					old_value,
					new_value,
					undo);
		undo->setText(
			QObject::tr(
				"Edit conductor properties",
				"undo caption"));
	}

	if (!conductor_list.isEmpty())
	{
		if (!m_parent_undo)
			undo->setText(
				QObject::tr(
					"Edit the properties of several conductors",
					"undo caption"));

		foreach (Conductor *cond, conductor_list)
		{
			ConductorProperties cp2 = cond -> properties();
			old_value.setValue(cp2);
			cp2.text = t;
			new_value.setValue(cp2);
			new QPropertyUndoCommand(
						cond,
						"properties",
						old_value,
						new_value,
						undo);
			if (m_parent_undo)
				cond->setProperties(cp2);
		}
	}

	if (!m_parent_undo)
		m_diagram->undoStack().push(undo);
}

/**
	@brief ConductorAutoNumerotation::newProperties
	Create a new properties according to the current autonum rule of diagram
	@param diagram : Diagram class
	@param cp : ConductorProperties
	@param seq : sequentialNumbers
*/
void ConductorAutoNumerotation::newProperties(
		Diagram *diagram,
		ConductorProperties &cp,
		autonum::sequentialNumbers &seq)
{	
		//The numbering the folio follows, not the one chosen last
	const QString autoNum_name = diagram->conductorsAutonumName();
	NumerotationContext context =
			diagram->project()->conductorAutoNum(autoNum_name);
	if (context.isEmpty()) {
		return;
	}

	cp.m_formula = autonum::numerotationContextToFormula(context);
	const auto counters = takeNumber(context, seq, diagram, autoNum_name,
					 textsInUse(diagram, context));

	NumerotationContextCommands ncc (context, diagram);
	NumerotationContext new_context = ncc.next();

	QETProject *project = diagram->project();
	auto *undo = new SetAutoNumContextCommand(
			[project](const QString &k, const NumerotationContext &c) {project->addConductorAutoNum(k, c);},
			autoNum_name,
			context,
			new_context);
	if (counters) undo->setFolioCounters(*counters);
	undo->setText(QObject::tr("Automatically number a conductor", "undo caption"));
	diagram->undoStack().push(undo);
}

/**
	@brief ConductorAutoNumerotation::numeratePotential
	Numerate a conductor on an existing potential
*/
void ConductorAutoNumerotation::numeratePotential()
{
	ConductorProperties cp = conductor_list.first()->properties();
	bool properties_equal = true;
	foreach (const Conductor *conductor, conductor_list)
	{
			//The block marks one wire and never travels: it may not
			//keep the wires of a potential from counting as the same
		if (!conductor->properties().sameValuesAs(cp))
			properties_equal = false;
	}
	// Every properties of the potential is equal,
	// so we apply it to m_conductor
	if (properties_equal)
	{
			//m_conductor is a wire being created: it takes the
			//properties of the potential, never the block one of
			//them may carry
		ConductorProperties inherited = cp.withoutBlock();
			//Nor the section a cable gives its core: the new wire is no core
		inherited.dropCableSection();
		m_conductor->setProperties(inherited);
		m_conductor->replaceSequenceNum(conductor_list.first()->sequenceNum());
		return;
	}

	QStringList text_list;
	QStringList formula_list;
	foreach (const Conductor *cc, conductor_list)
	{
		ConductorProperties cp = cc->properties();
		text_list << cp.text;
		formula_list << cp.m_formula;
	}


		//the texts is identicals
	if (QET::eachStrIsEqual(text_list) && QET::eachStrIsEqual(formula_list))
	{
		QList<ConductorProperties> cp_list;
		foreach(Conductor *c, conductor_list)
			cp_list<<c->properties();

		ConductorProperties cp = m_conductor->properties();
		cp.applyForEqualAttributes(cp_list);
		m_conductor->replaceSequenceNum(conductor_list.first()->sequenceNum());
		m_conductor->setProperties(cp);
	}
		//the texts isn't identicals
	else
	{
		PotentialSelectorDialog psd(
					m_conductor,
					m_parent_undo,
					m_conductor->diagramEditor());
		if (psd.hasChoice()) {
			psd.exec();
		}
			//On one potential only, whose wires do not all say the same (a
			//star numbered folio by folio): the number of the nearest one
		else if (const Conductor *nearest = psd.nearestWire()) {
			m_conductor->setProperties(ConductorCreator::inheritedProperties(nearest));
			m_conductor->replaceSequenceNum(nearest->sequenceNum());
		}
	}
}

/**
	@brief ConductorAutoNumerotation::numerateNewConductor
	create and apply a new numerotation to m_conductor
	@param step : the other wires of the step being made, whose numbers
	are taken
*/
void ConductorAutoNumerotation::numerateNewConductor(
		const QList<Conductor *> &step)
{
	if (!m_conductor) {
		return;
	}

		//The project numbers its wires by a pattern (WireNumberPattern)
	if (QETProject *project = m_diagram ? m_diagram->project() : nullptr)
	{
		const WireNumberPattern::Settings pattern =
			WireNumberPattern::settings(project);
		if (pattern.active)
		{
			const WireNumberPattern::Plan plan = WireNumberPattern::plan(
				project, pattern, {m_conductor});
			if (m_parent_undo)
			{
				WireNumberPattern::command(plan, m_parent_undo);
					//The parent is pushed only once the whole step
					//is made: the next wire of the same step must
					//find this number already there
				for (const WireNumberPattern::Change &change : plan.changes)
					for (Conductor *wire : change.wires)
					{
						ConductorProperties cp = wire->properties();
						cp.text = change.new_text;
						cp.m_formula.clear();
						wire->setProperties(cp);
					}
			}
			else if (QUndoCommand *undo = WireNumberPattern::command(plan))
				m_diagram->undoStack().push(undo);
			return;
		}
	}

	if (!m_diagram->conductorsAutonumName().isEmpty())
	{
			//The numbering the folio follows, not the one chosen last
		const QString autoNum_name = m_diagram->conductorsAutonumName();
		NumerotationContext context =
				m_diagram->project()->conductorAutoNum(autoNum_name);
		if (context.isEmpty())
			return;

		const QString formula =
				autonum::numerotationContextToFormula(context);
		const QSet<QString> used = textsInUse(
				m_diagram, context, step, m_conductor);
		ConductorProperties cp = m_conductor -> properties();
		cp.m_formula = formula;
		m_conductor->setProperties(cp);

		autonum::sequentialNumbers numbers = m_conductor->sequenceNum();
		const auto counters = takeNumber(
					context, numbers, m_diagram, autoNum_name, used);
		m_conductor->replaceSequenceNum(numbers);

		NumerotationContextCommands ncc (context, m_diagram);
		NumerotationContext new_context = ncc.next();

		QETProject *project = m_diagram->project();
		auto setter = [project](const QString &k, const NumerotationContext &c) {project->addConductorAutoNum(k, c);};

		if (m_parent_undo)
		{
			auto *undo = new SetAutoNumContextCommand(
						setter, autoNum_name,
						context, new_context, m_parent_undo);
			if (counters) undo->setFolioCounters(*counters);
				//The parent is pushed only once the whole step is
				//made: the next wire of the same step must find the
				//counter already gone on, or it takes the same number
			setter(autoNum_name, new_context);
		}
		else
		{
			auto *undo = new SetAutoNumContextCommand(
						setter, autoNum_name,
						context, new_context);
			if (counters) undo->setFolioCounters(*counters);
			undo->setText(QObject::tr("Automatically number a conductor", "undo caption"));
			m_diagram->undoStack().push(undo);
		}
	}

	autonum::sequentialNumbers numbers = m_conductor->sequenceNum();
	applyText(autonum::AssignVariables::formulaToLabel(
		m_conductor->properties().m_formula,
		numbers,
		m_diagram));
}
