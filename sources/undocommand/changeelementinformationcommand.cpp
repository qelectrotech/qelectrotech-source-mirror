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
#include "changeelementinformationcommand.h"
#include "../TerminalStrip/terminalstripautoimport.h"
#include "../panel/panelfootprint.h"
#include "../qetinformation.h"
#include <qetproject.h>
#include <diagram.h>
#include <qetgraphicsitem/element.h>

#include <QObject>

/**
	@brief ChangeElementInformationCommand::ChangeElementInformationCommand
	Default constructor
	@param elmt : element to change information
	@param old_info : old info of element
	@param new_info : new info of element
	@param parent
*/
ChangeElementInformationCommand::ChangeElementInformationCommand(
		Element *elmt,
		const DiagramContext &old_info,
		const DiagramContext &new_info,
		QUndoCommand *parent) :
	QUndoCommand (parent)
{
	m_map.insert(QPointer<Element>(elmt), qMakePair(old_info, new_info));
	setText(QObject::tr("Edit information of the element : %1")
			.arg(elmt -> name()));
}

ChangeElementInformationCommand::ChangeElementInformationCommand(QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext> > map,
																 QUndoCommand *parent) :
	QUndoCommand(parent),
	m_map(map)
{
	setText(QObject::tr("Edit information for multiple items"));
}

bool ChangeElementInformationCommand::mergeWith(const QUndoCommand *other)
{
	if (id() != other->id())
		return false;

	ChangeElementInformationCommand const *other_undo = static_cast<const ChangeElementInformationCommand*>(other);

		//In case of other undo_undo have the same elements as keys
	if (m_linked_footprints || other_undo->m_linked_footprints) return false;
	if (m_stays != other_undo->m_stays) return false;
	if (m_map.size() == other_undo->m_map.size())
	{
		for (auto key : other_undo->m_map.keys()) {
			if (!m_map.contains(key)) {
				return false;
			}
		}

			//Other_undo will be merged with this undo :
			//Replace the new_info values of this m_map
			//by the new_info values of other_undo's m_map
		for (auto key : other_undo->m_map.keys())
		{
			m_map.insert(key,
						 qMakePair(
							 m_map.value(key).first,
							 other_undo->m_map.value(key).second));
		}
			//From the first label to the last one: a label typed letter by
			//letter names strips on the way nobody asked for
		if (m_strips || other_undo->m_strips)
		{
			if (other_undo->m_strips) other_undo->m_strips->undo();
			if (m_strips) m_strips->undo();
			m_strips = followLabels();
			if (m_strips) m_strips->redo();
			updateProjectDB();
		}
		return true;
	}
	else {
		return false;
	}
}

/**
	@brief ChangeElementInformationCommand::undo
*/
void ChangeElementInformationCommand::undo()
{
	if (m_strips) m_strips->undo();
	QUndoCommand::undo();
	for (auto element : m_map.keys()) {
		if (element) {
			element->setElementInformations(m_map.value(element).first);
			if (m_unlinked_reports.contains(element)) {
				Element *partner = m_unlinked_reports.value(element).data();
				if (partner) {
					element->linkToElement(partner);
				}
			}
		}
	}
	updateProjectDB();
}

/**
	@brief ChangeElementInformationCommand::redo
*/
void ChangeElementInformationCommand::redo()
{
	const bool first_redo = m_first_redo;
	if (m_first_redo) {
		m_first_redo = false;
		m_linked_footprints = PanelFootprint::prepare(m_map, this);
	}
	for (auto element : m_map.keys()) {
		if (element) {
			if (element->linkType() & Element::AllReport) {
				bool label_changed = m_map.value(element).first.value("label").toString() !=
				                     m_map.value(element).second.value("label").toString();
				if (label_changed && element->diagram() && element->diagram()->project() &&
				    element->diagram()->project()->chainedReports()) {
					if (!element->isFree()) {
						Element *partner = element->jumpTarget();
						if (partner) {
							m_unlinked_reports.insert(element, partner);
						}
						element->unlinkAllElements();
					}
				}
			}
			element->setElementInformations(m_map.value(element).second);
		}
	}
	QUndoCommand::redo();
	if (first_redo) m_strips = followLabels();
	if (m_strips) m_strips->redo();
	updateProjectDB();
}

/**
	@brief ChangeElementInformationCommand::followLabels
	@return what moves the terminals to the strips their new labels name,
	null when none is to move
*/
std::unique_ptr<QUndoCommand> ChangeElementInformationCommand::followLabels() const
{
	if (m_stays) return nullptr;
	QHash<Element *, QString> labels;
	for (auto it = m_map.cbegin() ; it != m_map.cend() ; ++it) {
		if (it.key() && it.key()->linkType() == Element::Terminale) {
			labels.insert(it.key(), it.value().first.value(
							  QETInformation::ELMT_LABEL).toString());
		}
	}
	return TerminalStripAutoImport::followLabels(labels);
}

void ChangeElementInformationCommand::updateProjectDB()
{
	auto elmt = m_map.keys().first().data();
	if(elmt && elmt->diagram())
	{
			//need to have a list of element instead of QPointer<Element>
			//for the function elementInfoChange of the database
		QList<Element *> list_;
		for (auto p_elmt : m_map.keys())
			list_ << p_elmt.data();

		elmt->diagram()->project()->dataBase()->elementInfoChanged(list_);
	}
}

ChangeStoredElementInformationCommand::ChangeStoredElementInformationCommand(
		QETProject *project, const QUuid &element, const DiagramContext &old_info,
		const DiagramContext &new_info, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project),
	m_element(element),
	m_old_info(old_info),
	m_new_info(new_info)
{
	setText(QObject::tr("Change the information of the element"));
}

void ChangeStoredElementInformationCommand::undo()
{
	if (childCount()) { QUndoCommand::undo(); return; }
	if (m_project)
		m_project->dataBase()->setPlacedElementInformation(m_element, m_old_info);
}

void ChangeStoredElementInformationCommand::redo()
{
	if (m_first_redo) {
		m_first_redo = false;
		if (m_project && PanelFootprint::enabled() && PanelFootprint::relevant(m_old_info, m_new_info))
			if (auto *element = m_project->buildSymbol(m_element))
				new ChangeElementInformationCommand(element, m_old_info, m_new_info, this);
	}
	if (childCount()) { QUndoCommand::redo(); return; }
	if (m_project)
		m_project->dataBase()->setPlacedElementInformation(m_element, m_new_info);
}
