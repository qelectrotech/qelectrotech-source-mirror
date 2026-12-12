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

/**
	@brief RemoveUnreconnectedWiresCommand::RemoveUnreconnectedWiresCommand
	@param wires the uuids of the wires each folio keeps because it could
	not join them to a terminal, by folio
	@param parent
*/
RemoveUnreconnectedWiresCommand::RemoveUnreconnectedWiresCommand(
		const QHash<Diagram *, QSet<QUuid>> &wires, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_wires(wires)
{
	setText(QObject::tr("Delete conductors that could not be reconnected",
						"undo command text"));
}

/**
	@brief RemoveUnreconnectedWiresCommand::redo
	Take the wires this command was given out of their folio, so that none
	of them is written back with the folio. What is taken is kept here, so
	that undo() can put the very same wire back.
*/
void RemoveUnreconnectedWiresCommand::redo()
{
	for (auto it = m_wires.constBegin() ; it != m_wires.constEnd() ; ++it) {
		Diagram *folio = it.key();
		if (!folio) continue;
		QList<Diagram::KeptWire> taken;
		for (const QUuid &wire : it.value()) {
			Diagram::KeptWire kept;
			if (folio->takeKeptWire(wire, kept))
				taken.append(kept);
		}
			//Replaces what an earlier redo() took: undo() put it back first
		m_taken.insert(folio, taken);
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
		Diagram *folio = it.key();
		if (!folio) continue;
		for (const Diagram::KeptWire &kept : it.value())
			folio->restoreKeptWire(kept);
	}
}
