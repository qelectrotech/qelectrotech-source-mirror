/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#include "removeunreconnectedwirescommand.h"

#include <diagram.h>
#include <qetproject.h>

/**
	@brief RemoveUnreconnectedWiresCommand::RemoveUnreconnectedWiresCommand
	@param project the project whose folios keep wires they could not join
	to a terminal
	@param parent
*/
RemoveUnreconnectedWiresCommand::RemoveUnreconnectedWiresCommand(QETProject *project, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project)
{
	setText(QObject::tr("Delete conductors that could not be reconnected",
						"undo command text"));
}

/**
	@brief RemoveUnreconnectedWiresCommand::redo
	Take out of every folio of the project the wires it keeps because it
	could not join them to a terminal, so that none of them is written back
	with the folio. What is taken is kept here, so that undo() can put the
very same wires back.
*/
void RemoveUnreconnectedWiresCommand::redo()
{
	if (!m_project) return;
		//A folio not built keeps its wires in the file as it was and cannot
		//hand them over: diagrams() builds those (lazy folios)
	for (Diagram *folio : m_project->diagrams()) {
		if (!folio->keptWireCount()) continue;
			//Replaces what an earlier redo() took: undo() put it back first
		m_taken.insert(folio, folio->takeKeptWires());
	}
}

/**
	@brief RemoveUnreconnectedWiresCommand::undo
	Put back every wire redo() took, as it was, so that its folio saves it
	again.
*/
void RemoveUnreconnectedWiresCommand::undo()
{
	for (auto it = m_taken.constBegin() ; it != m_taken.constEnd() ; ++it) {
		if (it.key())
			it.key()->restoreKeptWires(it.value());
	}
}
