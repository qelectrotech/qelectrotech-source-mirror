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
#include "removediagramcommand.h"

#include <qetproject.h>
#include <diagram.h>
#include "../TerminalStrip/UndoCommand/terminalsfollowlabelcommand.h"
#include "circuits/circuitcommands.h"
#include "../dataBase/projectdatabase.h"
#include "../qetgraphicsitem/element.h"
#include "linkelementcommand.h"

#include <QSet>
#include <QSqlQuery>
#include <QUuid>

namespace
{
	/// The devices of @p folio with a contact on another folio, and those
	/// contacts: on folios built or not
QSet<QUuid> linkedAcross(QETProject *project, Diagram *folio)
{
	QSet<QUuid> symbols;
	QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
		"SELECT m.uuid, c.uuid FROM element m "
		"JOIN link l ON m.uuid IN (l.element_uuid, l.linked_uuid) "
		"JOIN element c ON c.uuid IN (l.element_uuid, l.linked_uuid) "
		"WHERE m.type = 'master' AND c.type = 'slave' "
		"AND m.diagram_uuid = '%1' AND c.diagram_uuid <> '%1'")
			.arg(folio->uuid().toString()));
	while (query.next())
		symbols << QUuid(query.value(0).toString())
				<< QUuid(query.value(1).toString());
	return symbols;
}
}

/**
	@brief RemoveDiagramCommand::RemoveDiagramCommand
	@param project : project the diagram is removed from
	@param diagram : the diagram to remove, currently part of \p project
	@param parent
*/
RemoveDiagramCommand::RemoveDiagramCommand(QETProject *project, Diagram *diagram, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project),
	m_diagram(diagram),
	m_position(project ? project->folioIndex(diagram) : -1)
{
	setText(QObject::tr("Delete a sheet", "undo command text"));
		//The circuit instances drawn on the folio go with it
	RemoveCircuitInstancesCommand::forRemovedFolio(diagram, this);

	if (!project || !diagram) return;
	TerminalsFollowLabelCommand::forRemovedFolio(project, diagram, &m_leave_strips);

	if (!project->contactsFollowId()) return;
	project->buildFoliosHoldingSymbols(linkedAcross(project, diagram));
	for (Element *element : diagram->elements())
		LinkElementCommand::leaveWaiting(element, &m_leave_waiting, {}, diagram);
}

/**
	@brief RemoveDiagramCommand::~RemoveDiagramCommand
	Destroy the diagram only if it is currently detached from the project
	(i.e. the removal is currently in effect) -- otherwise the project owns
	it and will destroy it itself.
*/
RemoveDiagramCommand::~RemoveDiagramCommand()
{
	if (m_owns_diagram && m_diagram) {
		m_diagram->deleteLater();
	}
}

void RemoveDiagramCommand::redo()
{
	if (!m_project || !m_diagram) {
		return;
	}
	m_leave_waiting.redo();
	m_leave_strips.redo();
	m_project->detachDiagram(m_diagram);
	m_owns_diagram = true;
	QUndoCommand::redo();
}

void RemoveDiagramCommand::undo()
{
	if (!m_project || !m_diagram) {
		return;
	}
	QUndoCommand::undo();
	m_project->addDiagram(m_diagram, m_position);
	m_leave_strips.undo();
	m_leave_waiting.undo();
	m_owns_diagram = false;
}
