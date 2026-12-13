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
#ifndef REMOVEUNRECONNECTEDWIRESCOMMAND_H
#define REMOVEUNRECONNECTEDWIRESCOMMAND_H

#include <QUndoCommand>
#include <QHash>
#include <QPointer>

#include <diagram.h>

class QETProject;

/**
	@brief The RemoveUnreconnectedWiresCommand class
	Undo/redo support for deleting the wires a folio keeps because it could
	not join them to a terminal (Diagram::keptWireCount(), F127, F128).
	redo() takes those wires out of every folio of the project, so that none
	of them is saved back; undo() puts back every wire it took, as it was,
	so that its folio saves it again and it joins its two terminals on the
	next load, once the definition has them where they were.

	Wires are taken per folio rather than by uuid: a wire whose ends cannot
	be read is kept with no uuid at all, so two of them name one uuid and
	only one of them would be taken.
*/
class RemoveUnreconnectedWiresCommand : public QUndoCommand
{
	public:
		///@param project the project whose folios keep such wires
		RemoveUnreconnectedWiresCommand(QETProject *project, QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		QPointer<QETProject> m_project;
		///what redo() took, by folio: what undo() puts back
		QHash<Diagram *, QList<Diagram::KeptWire>> m_taken;
};

#endif // REMOVEUNRECONNECTEDWIRESCOMMAND_H
