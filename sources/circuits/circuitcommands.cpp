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
#include "circuitcommands.h"

#include "circuitbuilder.h"
#include "diagram.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "qgimanager.h"

#include <QCoreApplication>

CircuitSetCommand::CircuitSetCommand(QETProject *project, const CircuitSet &before,
									 const CircuitSet &after, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project),
	m_before(before),
	m_after(after)
{}

void CircuitSetCommand::undo()
{
	if (m_project) m_project->setCircuits(m_before);
	QUndoCommand::undo();
}

void CircuitSetCommand::redo()
{
	if (m_project) m_project->setCircuits(m_after);
	QUndoCommand::redo();
}

InsertCircuitInstanceCommand::InsertCircuitInstanceCommand(Diagram *diagram, const DiagramContent &content,
														   const CircuitSet &before, const CircuitSet &after,
														   QUndoCommand *parent) :
	QUndoCommand(parent),
	m_diagram(diagram),
	m_content(content),
	m_filter(DiagramContent::Elements | DiagramContent::TextFields | DiagramContent::Images
			 | DiagramContent::ConductorsToMove | DiagramContent::Shapes | DiagramContent::Dimensions)
{
	setText(QCoreApplication::translate("InsertCircuitInstanceCommand", "insert a circuit instance"));
	new CircuitSetCommand(diagram ? diagram->project() : nullptr, before, after, this);
	if (m_diagram) m_diagram->qgiManager().manage(m_content.items(m_filter));
}

InsertCircuitInstanceCommand::~InsertCircuitInstanceCommand()
{
	if (m_diagram) m_diagram->qgiManager().release(m_content.items(m_filter));
}

void InsertCircuitInstanceCommand::undo()
{
	QUndoCommand::undo();
	if (!m_diagram) return;
	m_diagram->showMe();
	for (QGraphicsItem *item : m_content.items(m_filter)) {
		m_diagram->removeItem(item);
	}
}

void InsertCircuitInstanceCommand::redo()
{
	if (m_diagram) {
		if (m_first_redo) {
			m_first_redo = false;
				//The links inside the type, between the instance's own
				//symbols (CircuitBuilder::instanceContent() pointed them)
			for (Element *element : std::as_const(m_content.m_elements)) {
				element->initLink(m_content.m_elements);
			}
		} else {
			m_diagram->showMe();
			for (QGraphicsItem *item : m_content.items(m_filter)) {
				m_diagram->addItem(item);
			}
		}
	}
	QUndoCommand::redo();
}

bool InsertCircuitInstanceCommand::insert(Diagram *diagram, const CircuitType &type,
										  const CircuitInstance &instance)
{
	if (!diagram || !diagram->project()) return false;
	QETProject *project = diagram->project();
	DiagramContent content;
	if (!CircuitBuilder::place(diagram, type, instance, &content) || !content.count()) {
		return false;
	}
	const CircuitSet before = project->circuits();
	CircuitSet after = before;
	CircuitInstance placed = instance;
	placed.folio = diagram->uuid();
	placed.type_version = type.version;
	after.instances.append(placed);
	diagram->clearSelection();
	for (QGraphicsItem *item : content.items(DiagramContent::All)) {
		item->setSelected(true);
	}
	diagram->undoStack().push(new InsertCircuitInstanceCommand(diagram, content, before, after));
	return true;
}
