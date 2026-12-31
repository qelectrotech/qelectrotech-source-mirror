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
#ifndef JOINTERMINALSCOMMAND_H
#define JOINTERMINALSCOMMAND_H

#include <QPointer>
#include <QUndoCommand>
#include <QUndoStack>
#include <TerminalStrip/terminalstrip.h>

class RealTerminal;

/**
 * @brief The JoinTerminalsCommand class
 * Join terminal symbols to a level of a terminal block, or take them out
 * of it again: each joined symbol is one more drawing of that terminal,
 * on its own folio (issue #2136). The undo puts every terminal of the
 * strip back where it was.
 */
class JoinTerminalsCommand : public QUndoCommand
{
	public:
			///Join @p drawings to the level of @p head
		JoinTerminalsCommand(
				TerminalStrip *strip,
				const QSharedPointer<RealTerminal> &head,
				const QVector<QSharedPointer<RealTerminal>> &drawings,
				QUndoCommand *parent = nullptr);
			///Take the joined drawings @p drawings out of their block
		JoinTerminalsCommand(
				TerminalStrip *strip,
				const QVector<QSharedPointer<RealTerminal>> &drawings,
				QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

			///Push onto @p stack one join for every label two or more
			///terminals of @p strip share (TerminalStrip::sameLabelJoins()).
			///When joined terminals are one circuit, ask which wire number
			///each keeps; one whose question is cancelled is not joined
			///@return the number of terminals joined
		static int pushSameLabelJoins(TerminalStrip *strip, QUndoStack *stack,
									  QWidget *widget = nullptr);

	private:
		QPointer<TerminalStrip> m_strip;
		QSharedPointer<RealTerminal> m_head;
		QVector<QSharedPointer<RealTerminal>> m_drawings;
		TerminalStrip::Layout m_before;
		bool m_done_once = false;
};

#endif // JOINTERMINALSCOMMAND_H
