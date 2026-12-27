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
#include "linkelementcommand.h"

#include "../devicebyid.h"
#include <bridge/bridgemanager.h>

#include <cable/cablemanager.h>
#include <conductorautonumerotation.h>
#include <diagram.h>
#include <diagramposition.h>
#include <qetproject.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminal.h>
#include <ui/potentialselectordialog.h>
#include <qetinformation.h>
#include <properties/elementdata.h>
#include <autoNum/numerotationcontextcommands.h>

#include <algorithm>
#include <QCollator>

static const QString plcTerminalKeys[] = {
	QETInformation::ELMT_PLC_T1,
	QETInformation::ELMT_PLC_T2,
	QETInformation::ELMT_PLC_T3,
	QETInformation::ELMT_PLC_T4
};

/**
	@brief refreshCableLabelsForReport
	A folio report carries a cable core over to the next sheet, so
	making or breaking such a link changes which wires belong to which
	cable. Work the cable fields out again straight away, so the wire
	coming out of the linked arrow shows the cable right after the link
	is made -- and drops it right after the link is taken away.
	@param element the element the link was made or broken on
*/
static void refreshCableLabelsForReport(Element *element)
{
	if (!element || !(element->linkType() & Element::AllReport)) return;
	if (Diagram *diagram = element->diagram()) {
		CableManager::refreshLabels(diagram->project());
	}
}

/**
	@brief fillPlcInformation
	Give @p slave the information of the entry it stands for on a PLC card
	@param master nothing is done when it is no PLC card
	@param slave
	@param group_idx the entry; nothing is done when the card has none such
*/
static void fillPlcInformation(Element *master, Element *slave, int group_idx)
{
	if (master->elementData().m_master_type != ElementData::PLC)
		return;
	const auto &plc_data = master->elementData().plcMasterData();
	if (group_idx < 0 || group_idx >= plc_data.ios.size())
		return;

	const auto &io = plc_data.ios.at(group_idx);
	DiagramContext ctx = slave->elementInformations();
	ctx.addValue(QETInformation::ELMT_PLC_TYPE,
				 ElementData::translatedPlcIOType(io.type));
	ctx.addValue(QETInformation::ELMT_PLC_ADDRESS, io.address);
	ctx.addValue(QETInformation::ELMT_PLC_FUNCTION, io.functionText);
	ctx.addValue(QETInformation::ELMT_PLC_COMMENT, io.comment);
	ctx.addValue(QETInformation::ELMT_PLC_CROSSREF,
				 master->plcCrossRefText(slave->diagram()));
	ctx.addValue(QETInformation::ELMT_LABEL, master->actualLabel());
	ctx.addValue(QETInformation::ELMT_PLC_TC,
				 QString::number(io.terminalCount));
	const QStringList eff_terms = io.effectiveTerminals();
	for (int t = 0; t < 4; ++t)
	{
		if (t < io.terminalCount)
			ctx.addValue(plcTerminalKeys[t], eff_terms.value(t));
		else
			ctx.remove(plcTerminalKeys[t]);
	}
	slave->setElementInformations(ctx);
}

/**
	@brief clearPlcInformation
	Take from @p slave what fillPlcInformation() gave it
	@param slave
*/
static void clearPlcInformation(Element *slave)
{
	DiagramContext ctx = slave->elementInformations();
	for (const QString &key : {QETInformation::ELMT_PLC_TYPE,
							   QETInformation::ELMT_PLC_ADDRESS,
							   QETInformation::ELMT_PLC_FUNCTION,
							   QETInformation::ELMT_PLC_COMMENT,
							   QETInformation::ELMT_PLC_CROSSREF,
							   QETInformation::ELMT_PLC_TC,
							   QETInformation::ELMT_LABEL,
							   QETInformation::ELMT_XREF})
		ctx.remove(key);
	for (const QString &key : plcTerminalKeys)
		ctx.remove(key);
	slave->setElementInformations(ctx);
}

/**
	@brief partnerGroups
	@param element
	@return the partners of @p element, when it is a master or a slave, and
	the contact group, or entry of a PLC card, it has with each, -1 for none
*/
static QMap<Element *, int> partnerGroups(Element *element)
{
	QMap<Element *, int> groups;
	const auto partners = element->allLinkedElements();
	for (Element *partner : partners)
	{
		if (element->linkType() == Element::Slave
			&& partner->linkType() == Element::Master)
			groups.insert(partner, partner->groupIndexForElement(element));
		else if (element->linkType() == Element::Master
				 && partner->linkType() == Element::Slave)
			groups.insert(partner, element->groupIndexForElement(partner));
	}
	return groups;
}

/**
	@brief announceMoves
	A partner which stays linked but goes to another contact group tells
	nobody by itself: say it, or the project saves the group it had.
	@param element
	@param before the partnerGroups() of @p element before the change
*/
static void announceMoves(Element *element, const QMap<Element *, int> &before)
{
	const auto now = partnerGroups(element);
	bool moved = false;
	for (auto it = now.cbegin() ; it != now.cend() ; ++it)
	{
		if (before.value(it.key(), it.value()) == it.value()) continue;
		moved = true;
		emit it.key()->linkedElementChanged();
	}
	if (moved)
		emit element->linkedElementChanged();
}

/**
	@brief LinkElementCommand::LinkElementCommand
	Constructor
	@param element_ : element where we work the link / unlink
	@param parent : parent undo
*/
LinkElementCommand::LinkElementCommand(Element *element_, QUndoCommand *parent):
	QUndoCommand(parent),
	m_element(element_),
	m_first_redo (true)
{
		//undo() has to put back what was really there.
		//linkedElements() leaves out the partners whose folio left the
		//project, so a snapshot of it is empty while the element still
		//keeps one -- and makeLink() with an empty list unlinks
		//everything. m_linked_after is what redo() puts in place: it is
		//rebuilt by setLink() and cut down by unlink(), so it stays the
		//list the element shows.
	m_linked_before = m_element->allLinkedElements();
	m_linked_after = m_element->linkedElements();
	m_groups_before = partnerGroups(m_element);
	setText(QObject::tr("Edit the cross reference", "edite the cross reference"));
}

/**
	@brief LinkElementCommand::mergeWith
	@param other try to merge this command with other
	@return true if merge with success else false
*/
bool LinkElementCommand::mergeWith(const QUndoCommand *other)
{
	if (id() != other->id() || other->childCount()) return false;
	LinkElementCommand const *undo = static_cast<const LinkElementCommand *> (other);
	if (m_element != undo->m_element) return false;
		//From one entry of a PLC card to another is a step of its own: it
		//is undone to the entry before, not to no link at all
	for (auto it = undo->m_groups_before.cbegin() ;
		 it != undo->m_groups_before.cend() ; ++it)
		if (it.value() >= 0
			&& (it.key()->elementData().m_master_type == ElementData::PLC
				|| m_element->elementData().m_master_type == ElementData::PLC))
			return false;
	m_linked_after = undo->m_linked_after;
	m_waiting_id = undo->m_waiting_id;
	for (auto it = undo->m_labels_before.cbegin() ; it != undo->m_labels_before.cend() ; ++it)
		if (!m_labels_before.contains(it.key())) m_labels_before.insert(it.key(), it.value());
		//What redo() links gets the contact group it had last
	m_group_index = undo->m_group_index;
	m_group_indices.insert(undo->m_group_indices);
	m_groups_after = undo->m_groups_after;
	return true;
}

/**
	@brief LinkElementCommand::reportsShareMedium
	@param report_a
	@param report_b
	@return false if the terminals of these two folio reports connect
	different media: a wire does not go on as a pipe on another folio. True
	for a report without a terminal, which says nothing of its medium.
*/
bool LinkElementCommand::reportsShareMedium(const Element *report_a, const Element *report_b)
{
	const QList<Terminal *> terminals_a = report_a->terminals();
	const QList<Terminal *> terminals_b = report_b->terminals();
	return terminals_a.isEmpty() || terminals_b.isEmpty()
			|| terminals_a.first()->sameMediumAs(terminals_b.first());
}

/**
	@brief LinkElementCommand::isLinkable
	@param element_a
	@param element_b
	@param already_linked
	@return true if element_a and element_b can be linked between them.
	There is few condition to be linked :
	1- element_a and element_b must be linkable type. (Ex : A is master and B is slave 'OK', A and B is master 'KO')
	2- For element type slave and report (no matter if element is 'A' or 'B'), the element must be free (not connected to an element)
	3- we can override the section 2 by set already_linked to true. In this case, if slave or report is already
	linked to the other element ('A' or 'B') return true, but if linked to another element (not 'A' or 'B') return false
4- Two reports must connect the same medium (reportsShareMedium()), unless already linked together, with already_linked true
*/
bool LinkElementCommand::isLinkable(Element *element_a, Element *element_b, bool already_linked)
{
		//A star report (@sa Element::isReportStar()) and a report of the
		//other kind it may take: one that is free, or already its own
	const auto starTakes = [already_linked](Element *star, Element *other) {
		if (!star->isReportStar()) return false;
		if (other->isFree()) return true;
		return already_linked && star->linkedElements().contains(other);
	};

	if ((element_a->linkType() & Element::AllReport) && (element_b->linkType() & Element::AllReport)
			&& !reportsShareMedium(element_a, element_b)
			&& !(already_linked && element_a->linkedElements().contains(element_b))) {
		return false;
	}

	switch(element_a->linkType())
	{
		case Element::Simple: return false;

		case Element::NextReport:
		{
				//Type isn't good
			if (element_b->linkType() != Element::PreviousReport) return false;
				//two report is free
			if (element_a->isFree() && element_b->isFree()) return true;
				//Reports aren't free but are already linked between them and and already_linked is true
			if (element_a->linkedElements().contains(element_b) && already_linked) return true;
				//A star takes every free report of the other kind
			if (starTakes(element_a, element_b) || starTakes(element_b, element_a)) return true;

			return false;
		}

		case Element::PreviousReport:
		{
			//Type isn't good
		if (element_b->linkType() != Element::NextReport) return false;
			//two report is free
		if (element_a->isFree() && element_b->isFree()) return true;
			//Reports aren't free but are already linked between them and and already_linked is true
		if (element_a->linkedElements().contains(element_b) && already_linked) return true;
			//A star takes every free report of the other kind
		if (starTakes(element_a, element_b) || starTakes(element_b, element_a)) return true;

		return false;
		}

		case Element::Master:
		{
			//Type isn't good
		if (element_b->linkType() != Element::Slave) return false;

			// PLC master can only link to PLC slave, and vice versa
		{
			const bool master_is_plc = (element_a->elementData().m_master_type == ElementData::PLC);
			const bool slave_is_plc  = (element_b->elementData().m_slave_type == ElementData::PLCSlave);
			if (master_is_plc != slave_is_plc) return false;
		}

			//element_b is free
		if (element_b->isFree()) return true;
			//element_b isn't free but already linked to element_a and already_linked is true
		if (element_a->linkedElements().contains(element_b) && already_linked) return true;

		return false;
		}

		case Element::Slave:
		{
				//Type isn't good
			if (element_b->linkType() != Element::Master) return false;

				// PLC master can only link to PLC slave, and vice versa
			{
				const bool slave_is_plc  = (element_a->elementData().m_slave_type == ElementData::PLCSlave);
				const bool master_is_plc = (element_b->elementData().m_master_type == ElementData::PLC);
				if (slave_is_plc != master_is_plc) return false;
			}

				//Element_a is free
			if (element_a->isFree()) return true;
				//element_a isn't free but already linked to element_b and already_linked is true;
			if (element_b->linkedElements().contains(element_a) && already_linked) return true;

			return false;
		}

		case Element::Terminale: return false;

		default: return false;
	}
}

/**
	@brief LinkElementCommand::setLink
	Replace all linked elements of edited element
	by elements stored in element_list
	This method do several check to know if element can be linked or not.
	@param element_list
*/
void LinkElementCommand::setLink(const QList<Element *>& element_list)
{
	m_linked_after.clear();
	setUpNewLink(element_list, true);

		//What is one bridge carried on over the sheets is one bridge:
		//linking two sheet references joins the bridges they carry in
		//that very moment, as if the new half had been packed onto the
		//existing one by hand. Said here, in the step itself, so it
		//happens wherever a link is made -- one undo step for both.
	if (m_element && m_linked_after.size() == 1
		&& (m_element->linkType() & Element::AllReport))
	{
		QETProject *project = m_element->diagram()
				? m_element->diagram()->project() : nullptr;
		BridgeManager::joinOverLink(project, m_element, m_linked_after.first(), this);
	}
}

/**
	@brief LinkElementCommand::setLink
	This is an overloaded function.
	@param element_
*/
void LinkElementCommand::setLink(Element *element_)
{
	QList<Element *> list;
	list << element_;
	setLink(list);
}

/**
	@brief LinkElementCommand::unlink
	Unlink all elements of element_list from the edited element.
	@param element_list
*/
void LinkElementCommand::unlink(QList<Element *> element_list)
{
	foreach(Element *elmt, element_list)
		m_linked_after.removeAll(elmt);
}

/**
	@brief LinkElementCommand::unlinkAll
	Unlink all element of the edited element
*/
void LinkElementCommand::unlinkAll()
{
	m_linked_after.clear();
}

void LinkElementCommand::setWaitingId(const QString &id)
{
	m_linked_after.clear();
	m_waiting_id = DeviceById::toKeep(m_element, id);
}

void LinkElementCommand::leaveWaiting(Element *device, QUndoCommand *parent,
									  const QList<Element *> &gone,
									  const Diagram *gone_folio)
{
	if (device->linkType() != Element::Master
		|| device->elementData().m_master_type == ElementData::PLC) return;
	for (Element *contact : device->linkedElements()) {
		if (!DeviceById::canWait(contact) || gone.contains(contact)
			|| contact->diagram() == gone_folio) continue;
		auto *command = new LinkElementCommand(contact, parent);
		command->unlinkAll();
		command->m_waiting_id = DeviceById::idToWaitFor(contact, device);
		command->setQuiet(true);
	}
}

/**
	@brief LinkElementCommand::updateWaitingIds
	A contact linked or let go by this command waits for no device any
	more, but the ID it was given (setWaitingId()). Only in a project
	where contacts may wait, or for a contact which waited while they might.
*/
void LinkElementCommand::updateWaitingIds()
{
	QList<Element *> contacts;
	if (m_element->linkType() == Element::Slave) {
		contacts << m_element;
	} else if (m_element->linkType() == Element::Master) {
		for (Element *elmt : std::as_const(m_linked_after))
			if (!m_linked_before.contains(elmt)) contacts << elmt;
		for (Element *elmt : std::as_const(m_linked_before))
			if (!m_linked_after.contains(elmt)) contacts << elmt;
			//Linked and let go by two steps which are one now
		for (auto it = m_labels_before.cbegin() ;
			 it != m_labels_before.cend() ; ++it)
			if (!contacts.contains(it.key())) contacts << it.key();
	}
	for (Element *contact : std::as_const(contacts)) {
			//Where none may wait any more, it forgets the ID it waited for
			//before, but keeps a label of its own
		const bool can_wait = DeviceById::canWait(contact);
		if (!can_wait && !DeviceById::keptId(contact).waits) continue;
		if (!m_labels_before.contains(contact))
			m_labels_before.insert(contact, DeviceById::keptId(contact));
		DeviceById::setKeptId(contact, can_wait && contact == m_element
							  ? m_waiting_id : DeviceById::KeptId());
	}
}

/**
	@brief LinkElementCommand::undo
	Undo this command
*/
void LinkElementCommand::undo()
{
	if(m_element->diagram() && !m_quiet) m_element->diagram()->showMe();
	const auto groups = partnerGroups(m_element);

	//Clear group index for slave elements when undoing
	if (m_element->linkType() == Element::Slave)
	{
		int group_idx = m_group_index;
		if (m_group_indices.contains(m_element))
			group_idx = m_group_indices.value(m_element);

		if (group_idx >= 0)
		{
			// Reset master labels on slave terminals
			QList<Terminal *> slave_terms = m_element->terminals();
			for (Terminal *t : slave_terms)
			{
				t->setUseMasterLabel(false);
				t->setMasterLabelIndex(0);
			}

			// Clear PLC variables on slave when unlinking from PLC master;
			// the label of any other contact is its own
			for (auto it = groups.cbegin() ; it != groups.cend() ; ++it)
				if (it.key()->elementData().m_master_type == ElementData::PLC)
					clearPlcInformation(m_element);

			foreach(Element *elmt, m_element->linkedElements())
			{
				if (elmt->linkType() == Element::Master)
				{
					elmt->setGroupIndexForElement(m_element, -1);
					break;
				}
			}
		}
	}
	else if (m_element->linkType() == Element::Master)
	{
		for (auto it = m_group_indices.constBegin(); it != m_group_indices.constEnd(); ++it)
		{
			Element *slave = it.key();
			if (m_element->linkedElements().contains(slave))
			{
				// Reset master labels on slave terminals
				QList<Terminal *> slave_terms = slave->terminals();
				for (Terminal *t : slave_terms)
				{
					t->setUseMasterLabel(false);
					t->setMasterLabelIndex(0);
				}

				// Clear PLC variables on slave when unlinking from PLC master
				if (m_element->elementData().m_master_type == ElementData::PLC)
					clearPlcInformation(slave);

				m_element->setGroupIndexForElement(slave, -1);
			}
		}
	}

	makeLink(m_linked_before, false);
		//Back with the partners it had: in the contact group, or on the
		//entry of the PLC card, it had there, with the names of that one
	for (auto it = m_groups_before.cbegin() ; it != m_groups_before.cend() ; ++it)
	{
		const bool is_slave = m_element->linkType() == Element::Slave;
		Element *master = is_slave ? it.key() : m_element;
		Element *slave = is_slave ? m_element : it.key();
		master->setGroupIndexForElement(slave, it.value());
		for (Terminal *terminal : slave->terminals())
			terminal->setUseMasterLabel(false);
		master->applyContactGroupLabels(slave, it.value());
		fillPlcInformation(master, slave, it.value());
	}
	for (auto it = m_labels_before.cbegin() ; it != m_labels_before.cend() ; ++it)
		DeviceById::setKeptId(it.key(), it.value());
	announceMoves(m_element, groups);
	refreshCableLabelsForReport(m_element);
	QUndoCommand::undo();
}

/**
	@brief LinkElementCommand::redo
	Redo this command
*/
void LinkElementCommand::redo()
{
	if(m_element->diagram() && !m_quiet) m_element->diagram()->showMe();
	const auto groups = partnerGroups(m_element);
	makeLink(m_linked_after);
	updateWaitingIds();
		//Again after an undo: a channel linked without an entry does not
		//keep the one undo() gave back
	if (m_element->linkType() == Element::Slave)
		for (auto it = m_groups_after.cbegin() ;
			 it != m_groups_after.cend() ; ++it)
			if (it.value() < 0
				&& it.key()->elementData().m_master_type == ElementData::PLC
				&& it.key()->groupIndexForElement(m_element) >= 0)
			{
				it.key()->setGroupIndexForElement(m_element, -1);
				for (Terminal *terminal : m_element->terminals())
					terminal->setUseMasterLabel(false);
				clearPlcInformation(m_element);
			}
	m_groups_after = partnerGroups(m_element);
	announceMoves(m_element, groups);

		//If the action is to link two reports together, and the conductors
		//of the new potential disagree on a property that matters, a
		//dialog asks what to do. See reportLinkNeedsPotentialChoice() for
		//what "disagree" checks and the bug fixed there (bugtracker #974).
	if (m_first_redo && (m_element->linkType() & Element::AllReport) \
		&& !m_linked_after.isEmpty())
	{
			//One report, or those of a star: asked once for all of them,
			//the source having a wire or not. The reports it was linked to
			//before are one potential with it already
		QList<Element *> added = m_linked_after;
		added.removeIf([this](Element *other) {
			return m_linked_before.contains(other);});
		if (std::any_of(added.cbegin(), added.cend(),
						[this](Element *other) {
							return reportLinkNeedsPotentialChoice(m_element, other);}))
		{
			PotentialSelectorDialog psd(m_element, this, nullptr, added);
			if (psd.hasChoice())
				psd.exec();
		}
		m_first_redo = false;
	}
	refreshCableLabelsForReport(m_element);
	QUndoCommand::redo();
}

/**
	@brief LinkElementCommand::reportLinkNeedsPotentialChoice
	Whether linking these two report elements (next_report/previous_report)
	would pop PotentialSelectorDialog -- i.e. whether their conductors (if
	any exist yet, on either side) disagree on a property redo() cares
	about. Exposed as its own static method, rather than left inline in
	redo(), for the same reason ConductorCreator::needsPotentialChoice()
	is: a caller with nobody there to answer a modal dialog (the scripting
	API) can check first and decline, and the condition cannot drift away
	from the one redo() actually applies.

	Bug fixed here (bugtracker #974): the original check built ONE
	combined list from three unrelated fields (tension_protocol,
	wire_color, wire_section) and tested that whole list for equality --
	comparing a tension-protocol string against a wire-colour string is
	never equal even when each field individually matches across every
	conductor, and wire_color/wire_section are ConductorProperties::
	m_wire_color/m_wire_section, a separate free-text documentation pair
	that says nothing about how the wire is actually drawn (that is
	"color"/"style"). Net effect: the dialog could not reliably detect a
	real mismatch, including the exact case #974 reported -- two
	report-linked conductors drawn in different colours -- and could just
	as easily fire on conductors that matched in every way that mattered.
	Comparing each relevant field (text/num, function, tension protocol,
	colour, line style) on its own fixes both.

	@param element_a @param element_b the two elements about to be (or
	already) linked; order does not matter
	@return true if the dialog would (or does) open
*/
bool LinkElementCommand::reportLinkNeedsPotentialChoice(Element *element_a, Element *element_b)
{
	if (!element_a || !element_b) return false;
		//A pipe or a signal has no potential: each side keeps its properties.
		//A report with no wire has the potential of the star it is part of
	const auto wireOf = [](Element *report) {
		Conductor *wire = Conductor::firstWire(report->conductors());
		for (Terminal *own : report->terminals()) {
			if (own->medium() != TerminalData::Electrical) continue;
			for (Terminal *other : relatedPotentialTerminal(own))
				if (!wire) wire = Conductor::firstWire(other->conductors());
		}
		return wire;
	};
	Conductor *wire_a = wireOf(element_a);
	Conductor *wire_b = wireOf(element_b);
	if (!wire_a || !wire_b) return false;

	QSet<Conductor *> c_list;
	for (Conductor *wire : {wire_a, wire_b})
	{
		c_list << wire;
		c_list += wire->relatedPotentialConductors();
	}
	if (c_list.size() < 2) return false;

	QStringList str_txt, str_funct, str_tens, str_color, str_style;
	for (const Conductor *c : std::as_const(c_list))
	{
		str_txt   << c->properties().text;
		str_funct << c->properties().m_function;
		str_tens  << c->properties().m_tension_protocol;
		str_color << c->properties().color.name();
		str_style << QString::number(int(c->properties().style));
	}
	return !QET::eachStrIsEqual(str_txt) || !QET::eachStrIsEqual(str_funct)
		|| !QET::eachStrIsEqual(str_tens) || !QET::eachStrIsEqual(str_color)
		|| !QET::eachStrIsEqual(str_style);
}

/**
	@brief LinkElementCommand::setUpNewLink
	Update the content of m_link_after with the content of element_list.
	Each linkable element (know via the static method isLinkable)
	is added to m_linked_after
	already_link is used for the static method isLinkable.
	@param element_list
	@param already_link
*/
void LinkElementCommand::setUpNewLink(
	const QList<Element *> &element_list, bool already_link)
{
	//m_element is a master we can connect several element to it
	//if m_element isn't master (may be a report or slave) we can connect only one element
	if (m_element->linkType() == Element::Master || m_element->isReportStar()
		|| element_list.size() == 1)
	{
		foreach(Element *elmt, element_list)
			if (isLinkable(m_element, elmt, already_link))
				m_linked_after << elmt;
	}
	else
	{
		qDebug() << "LinkElementCommand::setUpNewLink : try to link several elements to a report element or slave element,"
					" only the first element of the list will be taken to be linked";
		foreach(Element *elmt, element_list)
			if (isLinkable(m_element, elmt, already_link))
			{
				m_linked_after << elmt;
				return;
			}
	}
}

/**
	@brief LinkElementCommand::makeLink
	Make the link between m_element and element_list;
	This method unlinks elements if needed.
	@param element_list
	@param with_groups true to give the slaves the contact groups set for
	this command, false when undo() gives them those they had before
*/
void LinkElementCommand::makeLink(const QList<Element *> &element_list,
								  bool with_groups)
{
	//List is empty, that means m_element must be free, so we unlink all elements
	if (element_list.isEmpty())
	{
		m_element->unlinkAllElements();
		return;
	}

		//A star report lets go of the reports the list leaves out: it keeps
		//every link it is given, so linking alone would not take one back
	if (m_element->isReportStar()) {
		const QList<Element *> linked = m_element->linkedElements();
		for (Element *elmt : linked)
			if (!element_list.contains(elmt))
				m_element->unlinkElement(elmt);
	}

		//We link all element from element_list
	foreach(Element *elmt, element_list)
		m_element->linkToElement(elmt);

	//Set group index for slave-master links
	if (with_groups && m_element->linkType() == Element::Slave)
	{
		int group_idx = m_group_index;

		//Check if we have a per-slave group index
		if (m_group_indices.contains(m_element))
			group_idx = m_group_indices.value(m_element);

		if (group_idx >= 0)
		{
			foreach(Element *elmt, element_list)
			{
				if (elmt->linkType() == Element::Master)
				{
					elmt->setGroupIndexForElement(m_element, group_idx);

					// Set master labels on slave terminals
					elmt->applyContactGroupLabels(m_element, group_idx);
					fillPlcInformation(elmt, m_element, group_idx);

					break;
				}
			}
		}
	}
	else if (with_groups && m_element->linkType() == Element::Master)
	{
		//For master linking to slaves, set group indices for each slave
		for (auto it = m_group_indices.constBegin(); it != m_group_indices.constEnd(); ++it)
		{
			Element *slave = it.key();
			int group_idx = it.value();
			if (group_idx >= 0 && element_list.contains(slave))
			{
				m_element->setGroupIndexForElement(slave, group_idx);

				// Set master labels on slave terminals
				m_element->applyContactGroupLabels(slave, group_idx);

				fillPlcInformation(m_element, slave, group_idx);
			}
		}
	}

	/* At this point there may be unwanted linked elements to m_element.
	 * We must unlink it.
	 * Elements from element_list are wanted so we compare element_list
	 *  to current linked element of m_element
	 */
	QList<Element *> to_unlink = m_element->linkedElements();
	foreach(Element *elmt, element_list)
		to_unlink.removeAll(elmt);

	//All elements stored in to_unlink is unwanted we unlink it from m_element
	if (!to_unlink.isEmpty())
	{
		foreach(Element *elmt, to_unlink)
		{
			// Clear PLC variables on the slave before unlinking
			// The slave is either elmt (if m_element is master) or m_element (if m_element is slave)
			Element *slave = nullptr;
			if (m_element->elementData().m_master_type == ElementData::PLC)
				slave = elmt;
			else if (m_element->linkType() == Element::Slave)
			{
				for (Element *linked : m_element->linkedElements())
				{
					if (linked->elementData().m_master_type == ElementData::PLC)
					{
						slave = m_element;
						break;
					}
				}
			}
			if (slave)
			{
				DiagramContext ctx = slave->elementInformations();
				ctx.remove(QETInformation::ELMT_PLC_TYPE);
				ctx.remove(QETInformation::ELMT_PLC_ADDRESS);
				ctx.remove(QETInformation::ELMT_PLC_FUNCTION);
				ctx.remove(QETInformation::ELMT_PLC_COMMENT);
				ctx.remove(QETInformation::ELMT_PLC_CROSSREF);
				ctx.remove(QETInformation::ELMT_LABEL);
				ctx.remove(QETInformation::ELMT_XREF);
				slave->setElementInformations(ctx);
			}
			m_element->unlinkElement(elmt);
		}
	}
}
