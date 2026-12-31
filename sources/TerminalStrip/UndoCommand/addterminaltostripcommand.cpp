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
#include "addterminaltostripcommand.h"
#include <qetgraphicsitem/terminalelement.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <qetproject.h>

/**
 * @brief joinAddedByLabel
 * With "Join terminals with the same label" set for the project, the
 * terminals @p added to @p strip join the terminal of the strip that has
 * their label (issue #2136)
 * @param before : the layout of @p strip before the joins, for the undo
 * @return true when a terminal was joined
 */
static bool joinAddedByLabel(TerminalStrip *strip,
							 const QVector<QSharedPointer<RealTerminal>> &added,
							 TerminalStrip::Layout &before)
{
	if (!strip || !strip->project()
		|| !strip->project()->terminalsJoinByLabel()) {
		return false;
	}
	const auto layout_ = strip->layout();
	bool joined_ = false;
	for (const auto &join_ : strip->sameLabelJoins())
	{
		QVector<QSharedPointer<RealTerminal>> drawings_;
		for (const auto &drawing_ : join_.second) {
			if (added.contains(drawing_)) {
				drawings_.append(drawing_);
			}
		}
		if (!drawings_.isEmpty()
			&& strip->joinTerminals(join_.first, drawings_)) {
			joined_ = true;
		}
	}
	if (joined_) {
		before = layout_;
	}
	return joined_;
}

/**
 * @brief AddTerminalToStripCommand::AddTerminalToStripCommand
 * Add \p terminal to \p strip
 * @param terminal : terminal to add to strip
 * @param strip : terminal strip where terminal must be added
 * @param parent : parent undo command
 */
AddTerminalToStripCommand::AddTerminalToStripCommand(QSharedPointer<RealTerminal> terminal, TerminalStrip *strip, QUndoCommand *parent) :
	QUndoCommand{parent},
	m_terminal{terminal},
	m_new_strip{strip}
{
	const auto t_label = terminal->label();
	const auto ts_name = strip->name();

	QString text;
	if (ts_name.isEmpty()) {
		text = t_label.isEmpty()
			? QObject::tr("Add a terminal to a group of terminals")
			: QObject::tr("Add terminal %1 to a group of terminals").arg(t_label);
	} else {
		text = t_label.isEmpty()
			? QObject::tr("Add a terminal to terminal group %1").arg(ts_name)
			: QObject::tr("Add terminal %1 to terminal group %2").arg(t_label, ts_name);
	}
	setText(text);
}

AddTerminalToStripCommand::AddTerminalToStripCommand(QVector<QSharedPointer<RealTerminal>> terminals, TerminalStrip *strip, QUndoCommand *parent) :
	QUndoCommand{parent},
	m_terminal{terminals},
	m_new_strip{strip}
{
	const auto ts_name = strip->name();
	const auto count = m_terminal.size();

	setText(ts_name.isEmpty()
		? QObject::tr("Add %n terminals to a group of terminals", "", count)
		: QObject::tr("Add %n terminals to terminal group %1", "", count).arg(ts_name));
}


AddTerminalToStripCommand::~AddTerminalToStripCommand()
{}

/**
 * @brief AddTerminalToStripCommand::undo
 * Reimplemented from QUndoCommand
 */
void AddTerminalToStripCommand::undo()
{
	if (m_new_strip) {
		if (m_joined) {
			m_new_strip->restoreLayout(m_join_layout);
		}
		m_new_strip->removeTerminals(m_terminal);
	}
}

/**
 * @brief AddTerminalToStripCommand::redo
 * Reimplemented from QUndoCommand
 */
void AddTerminalToStripCommand::redo()
{
	if (m_new_strip) {
		if (m_pos >= 0) {
			m_new_strip->insertRealTerminals(m_pos, m_terminal);
		} else {
			m_new_strip->addTerminals(m_terminal);
		}
		m_joined = m_join_by_label
				&& joinAddedByLabel(m_new_strip, m_terminal, m_join_layout);
	}
}

/**
 * @brief RemoveTerminalFromStripCommand::RemoveTerminalFromStripCommand
 * @param terminal
 * @param strip
 * @param parent
 */
RemoveTerminalFromStripCommand::RemoveTerminalFromStripCommand(QSharedPointer<PhysicalTerminal> terminal,
															   TerminalStrip *strip,
															   QUndoCommand *parent) :
	QUndoCommand{parent},
	m_strip{strip}
{
	m_terminals.append(terminal->realTerminals());
	setCommandTitle();
}

RemoveTerminalFromStripCommand::RemoveTerminalFromStripCommand(const QVector<QSharedPointer<PhysicalTerminal> > &phy_t_vector,
															   TerminalStrip *strip,
															   QUndoCommand *parent):
	QUndoCommand{parent},
	m_strip{strip}
{
	for (const auto &phy_t : phy_t_vector) {
		m_terminals.append(phy_t->realTerminals());
	}
	setCommandTitle();
}

void RemoveTerminalFromStripCommand::undo()
{
	if (m_strip) {
		m_strip->addAndGroupTerminals(m_terminals);
		if (m_had_joins) {
			m_strip->restoreLayout(m_layout);
		}
	}
}

void RemoveTerminalFromStripCommand::redo()
{
	if (m_strip)
	{
		m_had_joins = m_strip->hasJoinedDrawings();
		m_layout = m_strip->layout();
		QVector<QSharedPointer<RealTerminal>> real_t;
		for (const auto &real_t_vector : std::as_const(m_terminals)) {
			real_t.append(real_t_vector);
		}

		m_strip->removeTerminals(real_t);
	}
}

void RemoveTerminalFromStripCommand::setCommandTitle()
{
	const auto strip_name = m_strip->name();
	const auto count = m_terminals.size();

	setText(strip_name.isEmpty()
		? QObject::tr("Remove %n terminals from a group of terminals", "", count)
		: QObject::tr("Remove %n terminals from terminal group %1", "", count).arg(strip_name));
}

/**
 * @brief MoveTerminalCommand::MoveTerminalCommand
 * @param terminal
 * @param old_strip
 * @param new_strip
 * @param parent
 */
MoveTerminalCommand::MoveTerminalCommand(QSharedPointer<PhysicalTerminal> terminal, TerminalStrip *old_strip,
										 TerminalStrip *new_strip, QUndoCommand *parent) :
	QUndoCommand {parent},
	m_terminal {terminal},
	m_old_strip {old_strip},
	m_new_strip {new_strip}
{
	QString t_label;
	for (auto real_t : terminal->realTerminals()) {
		if (!t_label.isEmpty())
			t_label.append(", ");
		t_label.append(real_t->label());
	}
	const auto strip_name = old_strip->name();
	const auto new_strip_name = new_strip->name();

	QString text;
	if (t_label.isEmpty()) {
		if (strip_name.isEmpty() && new_strip_name.isEmpty())
			text = QObject::tr("Move a terminal from a group of terminals to another group of terminals");
		else if (strip_name.isEmpty())
			text = QObject::tr("Move a terminal from a group of terminals to terminal group %1").arg(new_strip_name);
		else if (new_strip_name.isEmpty())
			text = QObject::tr("Move a terminal from terminal group %1 to another group of terminals").arg(strip_name);
		else
			text = QObject::tr("Move a terminal from terminal group %1 to terminal group %2").arg(strip_name, new_strip_name);
	} else {
		if (strip_name.isEmpty() && new_strip_name.isEmpty())
			text = QObject::tr("Move terminal %1 from a group of terminals to another group of terminals").arg(t_label);
		else if (strip_name.isEmpty())
			text = QObject::tr("Move terminal %1 from a group of terminals to terminal group %2").arg(t_label, new_strip_name);
		else if (new_strip_name.isEmpty())
			text = QObject::tr("Move terminal %1 from terminal group %2 to another group of terminals").arg(t_label, strip_name);
		else
			text = QObject::tr("Move terminal %1 from terminal group %2 to terminal group %3").arg(t_label, strip_name, new_strip_name);
	}
	setText(text);
}

MoveTerminalCommand::MoveTerminalCommand(QVector<QSharedPointer<PhysicalTerminal>> terminals, TerminalStrip *old_strip,
										 TerminalStrip *new_strip, QUndoCommand *parent) :
	QUndoCommand {parent},
	m_terminal {terminals},
	m_old_strip {old_strip},
	m_new_strip {new_strip}

{
	const auto strip_name = old_strip->name();
	const auto new_strip_name = new_strip->name();
	const auto count = m_terminal.size();

	QString text;
	if (strip_name.isEmpty() && new_strip_name.isEmpty())
		text = QObject::tr("Move %n terminals from one group of terminals to another group of terminals", "", count);
	else if (strip_name.isEmpty())
		text = QObject::tr("Move %n terminals from a group of terminals to the %1 group of terminals", "", count).arg(new_strip_name);
	else if (new_strip_name.isEmpty())
		text = QObject::tr("Move %n terminals from terminal group %1 to another terminal group", "", count).arg(strip_name);
	else
		text = QObject::tr("Move %n terminals from terminal group %1 to terminal group %2", "", count).arg(strip_name, new_strip_name);
	setText(text);
}

void MoveTerminalCommand::undo()
{
	if (m_new_strip) {
		if (m_joined) {
			m_new_strip->restoreLayout(m_join_layout);
		}
		m_new_strip->removeTerminals(m_terminal);
	}
	if (m_old_strip) {
		m_old_strip->addTerminals(m_terminal);
	}
}

void MoveTerminalCommand::redo()
{
	if (m_old_strip) {
		m_old_strip->removeTerminals(m_terminal);
	}
	if (m_new_strip) {
		if (m_pos >= 0) {
			m_new_strip->insertTerminals(m_pos, m_terminal);
		} else {
			m_new_strip->addTerminals(m_terminal);
		}
		QVector<QSharedPointer<RealTerminal>> moved_;
		for (const auto &physical_ : m_terminal) {
			moved_.append(physical_->realTerminals());
		}
		m_joined = m_join_by_label
				&& joinAddedByLabel(m_new_strip, moved_, m_join_layout);
	}
}

/**
 * @brief AddSpareTerminalsCommand::AddSpareTerminalsCommand
 * @param strip : the strip where the spare terminals are inserted
 * @param pos : position of the first spare terminal in the strip,
 * -1 to add them at the end of the strip
 * @param spare_terminals : spare terminals made by RealTerminal::createSpare()
 * @param parent : parent undo command
 */
AddSpareTerminalsCommand::AddSpareTerminalsCommand(TerminalStrip *strip, int pos,
												   const QVector<QSharedPointer<RealTerminal>> &spare_terminals,
												   QUndoCommand *parent) :
	QUndoCommand{parent},
	m_strip{strip},
	m_pos{pos},
	m_spare_terminals{spare_terminals}
{
	const auto count = spare_terminals.size();
	const auto strip_name = strip ? strip->name() : QString();
	setText(strip_name.isEmpty()
		? QObject::tr("Add %n spare terminals", "", count)
		: QObject::tr("Add %n spare terminals to terminal group %1", "", count).arg(strip_name));
}

void AddSpareTerminalsCommand::undo()
{
	if (m_strip) {
		m_strip->removeTerminals(m_physical_terminals);
	}
}

void AddSpareTerminalsCommand::redo()
{
	if (!m_strip) {
		return;
	}
		//The first time the physical terminals are made,
		//after an undo the same ones are inserted again
	if (m_physical_terminals.isEmpty()) {
		m_physical_terminals = m_strip->insertSpareTerminals(m_pos, m_spare_terminals);
	} else {
		m_strip->insertTerminals(m_pos, m_physical_terminals);
	}
}

/**
 * @brief ChangeSpareTerminalDataCommand::ChangeSpareTerminalDataCommand
 * @param spare_terminal : the spare terminal to change
 * @param new_data : the new data of the terminal
 * @param parent : parent undo command
 */
ChangeSpareTerminalDataCommand::ChangeSpareTerminalDataCommand(const QSharedPointer<RealTerminal> &spare_terminal,
															   const ElementData &new_data,
															   QUndoCommand *parent) :
	QUndoCommand{parent},
	m_spare_terminal{spare_terminal},
	m_old_data{spare_terminal->spareData()},
	m_new_data{new_data}
{
	setText(QObject::tr("Modify the spare terminal %1").arg(spare_terminal->label()));
}

void ChangeSpareTerminalDataCommand::undo() {
	m_spare_terminal->setSpareData(m_old_data);
}

void ChangeSpareTerminalDataCommand::redo() {
	m_spare_terminal->setSpareData(m_new_data);
}
