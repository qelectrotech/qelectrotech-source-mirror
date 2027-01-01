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
#ifndef TERMINALSFOLLOWLABELCOMMAND_H
#define TERMINALSFOLLOWLABELCOMMAND_H

#include "../terminalstrip.h"

#include <QPointer>
#include <QSharedPointer>
#include <QUndoCommand>
#include <QVector>

class Diagram;
class QETProject;
class RealTerminal;
class TerminalStripBridge;

/**
 * @brief The TerminalsFollowLabelCommand class
 * Terminals go to the end of the strips their labels name, one terminal of a
 * block at a time: the other levels of the block, and the further drawings
 * joined to it, stay. A strip made for them comes and goes with the command.
 * The undo puts the order, the blocks and the bridges back as they were.
 *
 * It also takes the terminals of a removed folio out of their strips.
 */
class TerminalsFollowLabelCommand : public QUndoCommand
{
	public:
		explicit TerminalsFollowLabelCommand(QETProject *project,
											 QUndoCommand *parent = nullptr);
		~TerminalsFollowLabelCommand() override;

			///The terminals drawn on @p folio leave their strips
		static void forRemovedFolio(QETProject *project, Diagram *folio,
									QUndoCommand *parent);

		TerminalStrip *madeStrip(const QString &plant, const QString &location,
								 const QString &name, const QString &around);
		void append(const QSharedPointer<RealTerminal> &terminal,
					TerminalStrip *strip);
		bool isEmpty() const {return m_moves.isEmpty();}

		void undo() override;
		void redo() override;

	private:
		struct Move
		{
			QSharedPointer<RealTerminal> terminal;
			QPointer<TerminalStrip> strip;
				///It leaves its strip and goes in none
			bool leaves = false;
		};
		struct Bridge
		{
			QSharedPointer<TerminalStripBridge> bridge;
			QVector<QSharedPointer<RealTerminal>> terminals;
		};
		struct Before
		{
			QPointer<TerminalStrip> strip;
			TerminalStrip::Layout layout;
			QVector<Bridge> bridges;
		};
		void remember(TerminalStrip *strip);

		QPointer<QETProject> m_project;
		QVector<Move> m_moves;
			///With the place of the terminals each is made for
		QVector<QPair<QPointer<TerminalStrip>, QString>> m_made;
		QVector<Before> m_before;
			///The stage each terminal had of its own
		QVector<QPair<QSharedPointer<RealTerminal>, int>> m_stages;
};

#endif // TERMINALSFOLLOWLABELCOMMAND_H
