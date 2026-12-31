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
#include "changeelementdatacommand.h"
#include "changeelementinformationcommand.h"
#include "../TerminalStrip/terminalstripautoimport.h"
#include "../panel/panelfootprint.h"
#include "../qetinformation.h"
#include <qetgraphicsitem/element.h>

ChangeElementDataCommand::ChangeElementDataCommand(Element *element, ElementData new_data, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_element(element),
	m_old_data(element->elementData()),
	m_new_data(new_data)
{
	setText(QObject::tr("Modify the properties of an element"));
}

void ChangeElementDataCommand::undo() {
	if (m_element) {
		if (m_strips) m_strips->undo();
		m_element.data()->setElementData(m_old_data);
		QUndoCommand::undo();
	}
}

void ChangeElementDataCommand::redo() {
	if (m_element) {
		const bool first_redo = m_first_redo;
		if (m_first_redo && PanelFootprint::enabled()
				&& PanelFootprint::relevant(m_old_data.m_informations, m_new_data.m_informations)) {
			new ChangeElementInformationCommand(m_element, m_old_data.m_informations,
											   m_new_data.m_informations, this);
		}
		m_first_redo = false;
		if (childCount()) {
			// Resolve legacy links while the old designation still identifies
			// the source. Keep a formula-protected designation on reverse edits.
			QUndoCommand::redo();
			auto data = m_new_data;
			data.m_informations = m_element->elementInformations();
			m_element->setElementData(data);
		} else {
			m_element->setElementData(m_new_data);
		}
		if (first_redo) {
			m_strips = TerminalStripAutoImport::followLabels(
				{{m_element.data(), m_old_data.m_informations.value(
						QETInformation::ELMT_LABEL).toString()}});
		}
		if (m_strips) m_strips->redo();
	}
}
