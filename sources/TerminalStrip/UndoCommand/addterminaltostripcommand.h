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
#ifndef ADDTERMINALTOSTRIPCOMMAND_H
#define ADDTERMINALTOSTRIPCOMMAND_H

#include <QUndoCommand>
#include <TerminalStrip/terminalstrip.h>
#include <QPointer>
#include <QVector>
#include <QSharedPointer>
#include <properties/elementdata.h>

class TerminalElement;
class TerminalStrip;
class RealTerminal;
class PhysicalTerminal;

/**
 * @brief The LabelJoin class
 * What "Join terminals with the same label" (issue #2136) does to the
 * terminals a command puts in a strip, and its undo
 */
class LabelJoin
{
	public:
		static bool asksForNumbers(const TerminalStrip *strip);
		void ask(TerminalStrip *strip,
				 const QVector<QSharedPointer<RealTerminal>> &added,
				 QWidget *widget);
			///Without asking: what would need the question is not joined
		void refuseOtherNumbers(TerminalStrip *strip,
				const QVector<QSharedPointer<RealTerminal>> &added);
		void join(TerminalStrip *strip,
				  const QVector<QSharedPointer<RealTerminal>> &added);
		void undo(TerminalStrip *strip);
			///The labels the terminals had which the strip gave another:
			///they join each other only where these were the same
		void setFormerLabels(const QHash<RealTerminal *, QString> &labels)
		{m_former = labels;}

	private:
		QHash<RealTerminal *, QString> m_former;
			//The strip before the terminals were joined
		TerminalStrip::Layout m_layout;
		bool m_joined = false;
			//Those whose number question was cancelled: not joined
		QVector<QSharedPointer<RealTerminal>> m_refused;
			//The wire numbers chosen; null when nothing was asked
		QSharedPointer<QUndoCommand> m_numbers;
};

/**
 * @brief The AddTerminalToStripCommand class
 * Add a terminal element to a terminal strip
 * Two cases are handled :
 * Add free terminal to strip,
 * Move terminal from strip to another strip
 */
class AddTerminalToStripCommand : public QUndoCommand
{
	public:
		AddTerminalToStripCommand(QSharedPointer<RealTerminal> terminal, TerminalStrip *strip, QUndoCommand *parent = nullptr);
		AddTerminalToStripCommand(QVector<QSharedPointer<RealTerminal>> terminals, TerminalStrip *strip, QUndoCommand *parent = nullptr);
		~AddTerminalToStripCommand() override;

			///false: the terminals added are not joined to those with
			///their label; the caller joins them itself, later
		void setJoinByLabel(bool join) {m_join_by_label = join;}
			///Ask, before the command is pushed, which wire number each
			///terminal joined by its label keeps when joined terminals
			///are one circuit. Not called by a script: it opens no
			///dialog, and Check project tells of numbers that differ
		void askForNumbers(QWidget *widget);
			///The place the terminals go in the strip; -1 (default) at its end
		void setPosition(int pos) {m_pos = pos;}

		void undo() override;
		void redo() override;

	private:
		QVector<QSharedPointer<RealTerminal>> m_terminal;
		int m_pos = -1;
		QPointer<TerminalStrip> m_new_strip;
		LabelJoin m_label_join;
		bool m_join_by_label = true;
		bool m_first_redo = true;
};

/**
 * @brief The RemoveTerminalFromStripCommand class
 * Remove a terminal from a terminal strip.
 * The removed terminal become free.
 */
class RemoveTerminalFromStripCommand : public QUndoCommand
{
	public:
		RemoveTerminalFromStripCommand (QSharedPointer<PhysicalTerminal> terminal, TerminalStrip *strip, QUndoCommand *parent = nullptr);
		RemoveTerminalFromStripCommand (const QVector<QSharedPointer<PhysicalTerminal>> &phy_t_vector, TerminalStrip *strip, QUndoCommand *parent = nullptr);
		~RemoveTerminalFromStripCommand() override {}

		void undo() override;
		void redo() override;

	private:
		void setCommandTitle();

	private:
		QVector<QVector<QSharedPointer<RealTerminal>>> m_terminals;
			///Where every terminal was before the redo, when some had
			///further drawings joined to them: the undo puts the joins
			///back (issue #2136)
		TerminalStrip::Layout m_layout;
		bool m_had_joins = false;
		QPointer<TerminalStrip> m_strip;
};

class MoveTerminalCommand : public QUndoCommand
{
	public:
		MoveTerminalCommand (QSharedPointer<PhysicalTerminal> terminal, TerminalStrip *old_strip,
							 TerminalStrip *new_strip, QUndoCommand *parent = nullptr);
		MoveTerminalCommand (QVector<QSharedPointer<PhysicalTerminal>> terminals, TerminalStrip *old_strip,
							 TerminalStrip *new_strip, QUndoCommand *parent = nullptr);

			///false: the terminals added are not joined to those with
			///their label; the caller joins them itself, later
		void setJoinByLabel(bool join) {m_join_by_label = join;}
			///Ask, before the command is pushed, which wire number each
			///terminal joined by its label keeps when joined terminals
			///are one circuit. Not called by a script: it opens no
			///dialog, and Check project tells of numbers that differ
		void askForNumbers(QWidget *widget);
			///The place the terminals go in the strip; -1 (default) at its end
		void setPosition(int pos) {m_pos = pos;}

		void undo() override;
		void redo() override;

	private:
		const QVector<QSharedPointer<PhysicalTerminal>> m_terminal;
		int m_pos = -1;
		QPointer<TerminalStrip> m_old_strip, m_new_strip;
		QVector<QSharedPointer<RealTerminal>> movedTerminals() const;
		LabelJoin m_label_join;
		bool m_join_by_label = true;
		bool m_first_redo = true;

};

/**
 * @brief The AddSpareTerminalsCommand class
 * Insert spare terminals (on no folio) in a terminal strip,
 * at a position of the strip.
 */
class AddSpareTerminalsCommand : public QUndoCommand
{
	public:
		AddSpareTerminalsCommand(TerminalStrip *strip, int pos,
								 const QVector<QSharedPointer<RealTerminal>> &spare_terminals,
								 QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		QPointer<TerminalStrip> m_strip;
		int m_pos = -1;
		QVector<QSharedPointer<RealTerminal>> m_spare_terminals;
		QVector<QSharedPointer<PhysicalTerminal>> m_physical_terminals;
};

/**
 * @brief The ChangeSpareTerminalDataCommand class
 * Change the data (label, type, section...) of a spare terminal
 */
class ChangeSpareTerminalDataCommand : public QUndoCommand
{
	public:
		ChangeSpareTerminalDataCommand(const QSharedPointer<RealTerminal> &spare_terminal,
									   const ElementData &new_data,
									   QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		QSharedPointer<RealTerminal> m_spare_terminal;
		ElementData m_old_data, m_new_data;
};

#endif // ADDTERMINALTOSTRIPCOMMAND_H
