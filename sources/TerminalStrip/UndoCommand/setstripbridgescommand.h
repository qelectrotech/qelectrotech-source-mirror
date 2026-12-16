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
#ifndef SETSTRIPBRIDGESCOMMAND_H
#define SETSTRIPBRIDGESCOMMAND_H

#include <TerminalStrip/terminalstrip.h>

#include <QHash>
#include <QList>
#include <QPointer>
#include <QSharedPointer>
#include <QUndoCommand>

/**
 * @brief The SetStripBridgesCommand class
 * Bring the bridges drawn on the folios into the terminal blocks: the
 * block the button was pressed in, or every block of the project, with
 * the bridges the blocks hold deleted first when the reader asks for
 * it. One undo takes the whole run back.
 */
class SetStripBridgesCommand : public QUndoCommand
{
	public:
		/// Which blocks the bridges are set in
		enum Scope { OneBlock, EveryBlock };

		SetStripBridgesCommand(TerminalStrip *strip, Scope scope,
							   bool delete_existing, QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		QPointer<TerminalStrip> m_strip;
		Scope m_scope{OneBlock};
		bool m_delete_existing{false};
			//What every block held before, and what the drawing says
			//about it after
		QHash<TerminalStrip *, QVector<QSharedPointer<TerminalStripBridge>>> m_bridges_before;
		QHash<TerminalStrip *, QList<TerminalStrip::DrawingBridge>> m_bridges_after;
};

#endif // SETSTRIPBRIDGESCOMMAND_H
