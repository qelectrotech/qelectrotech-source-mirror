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
#include <QSet>
#include <QUuid>

#include <diagram.h>

/**
	@brief The RemoveUnreconnectedWiresCommand class
	Undo/redo support for deleting the wires a folio keeps because it could
	not join them to a terminal (Diagram::keptWireUuids(), F127, F128).
	redo() takes such wires out of the folios, so that none of them is
	saved back; undo() puts back every wire it took, as it was, so the folio
	saves it again and it joins its two terminals on the next load, once
	the definition has them where they were.
*/
class RemoveUnreconnectedWiresCommand : public QUndoCommand
{
	public:
		///@param wires the uuids of the wires each folio keeps, by folio
		RemoveUnreconnectedWiresCommand(const QHash<Diagram *, QSet<QUuid>> &wires,
										QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		///the wires each folio keeps, by folio: what redo() takes
		QHash<Diagram *, QSet<QUuid>> m_wires;
		///what redo() took, by folio: what undo() puts back
		QHash<Diagram *, QList<Diagram::KeptWire>> m_taken;
};

#endif // REMOVEUNRECONNECTEDWIRESCOMMAND_H
