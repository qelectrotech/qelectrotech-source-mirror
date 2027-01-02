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
#include <bridge/bridgemanager.h>
#include <qetproject.h>
#include "../terminalstripautoimport.h"

/**
 * @brief labelJoins
 * @return the terminal of @p strip each of the terminals @p added joins,
 * and the ones that join it
 * @param former : the labels those had which got one of the strip when put
 * in it: X1:2, now X2:2, is not the X2:2 there
 */
static QVector<QPair<QSharedPointer<RealTerminal>,
		QVector<QSharedPointer<RealTerminal>>>> labelJoins(
		const TerminalStrip *strip,
		const QVector<QSharedPointer<RealTerminal>> &added,
		const QHash<RealTerminal *, QString> &former)
{
	QVector<QPair<QSharedPointer<RealTerminal>,
			QVector<QSharedPointer<RealTerminal>>>> joins_;
	for (const auto &join_ : strip->sameLabelJoins())
	{
			//One label now, but several terminals when the labels were
			//others before
		QStringList labels_;
		QVector<QPair<QSharedPointer<RealTerminal>,
				QVector<QSharedPointer<RealTerminal>>>> parts_;
		auto all_ = join_.second;
		all_.prepend(join_.first);
		for (const auto &terminal_ : std::as_const(all_)) {
			const QString label_ = former.value(terminal_.data());
			const auto at_ = labels_.indexOf(label_);
			if (at_ < 0) {
				labels_.append(label_);
				parts_.append({terminal_, {}});
			} else {
				parts_[at_].second.append(terminal_);
			}
		}
		joins_.append(parts_);
	}
	for (auto &join_ : joins_) {
		join_.second.removeIf([&added](const auto &drawing) {
			return !added.contains(drawing);
		});
	}
	joins_.removeIf([](const auto &join) {return join.second.isEmpty();});
	return joins_;
}

/**
 * @brief LabelJoin::asksForNumbers
 * @return true when joining terminals of @p strip by label happens at all
 * and may make one circuit of wires with different numbers
 */
bool LabelJoin::asksForNumbers(const TerminalStrip *strip)
{
	const QETProject *project_ = strip ? strip->project() : nullptr;
	return project_ && project_->terminalsJoinByLabel()
			&& (project_->joinedTerminalsOneCircuit()
				|| project_->bridgesJoinPotential());
}

/**
 * @brief LabelJoin::ask
 * Ask which wire number each terminal of @p strip keeps that some of the
 * terminals @p added, in the strip already, are about to join. One whose
 * question is cancelled is left out of join(). Each join is done before
 * the next is asked about, as two of them may meet on one circuit, and
 * all are undone at the end.
 */
void LabelJoin::ask(TerminalStrip *strip,
					const QVector<QSharedPointer<RealTerminal>> &added,
					QWidget *widget)
{
	const auto before_ = strip->layout();
	m_refused.clear();
	m_numbers = QSharedPointer<QUndoCommand>::create();
	for (const auto &join_ : labelJoins(strip, added, m_former))
	{
		QList<Element *> symbols_ {join_.first->element()};
		for (const auto &drawing_ : join_.second) {
			symbols_ << drawing_->element();
		}
		BridgeManager::JoinedNumber number_;
		if (!BridgeManager::chooseJoinedNumber(strip->project(), symbols_,
				&number_, widget,
				BridgeManager::Joint::OneTerminal)) {
			m_refused.append(join_.second);
			continue;
		}
		strip->joinTerminals(join_.first, join_.second);
		auto *step_ = new QUndoCommand(m_numbers.data());
		BridgeManager::giveJoinedNumber(number_, step_);
		step_->redo();
	}
	m_numbers->undo();
	strip->restoreLayout(before_);
}

/**
 * @brief LabelJoin::refuseOtherNumbers
 * Leave out of join() those of @p added, in @p strip already, whose wires
 * have another number than those of the terminal they would join
 */
void LabelJoin::refuseOtherNumbers(TerminalStrip *strip,
		const QVector<QSharedPointer<RealTerminal>> &added)
{
	m_refused.clear();
	if (!asksForNumbers(strip)) {
		return;
	}
	const auto before_ = strip->layout();
	for (const auto &join_ : labelJoins(strip, added, m_former))
	{
		QList<Element *> symbols_ {join_.first->element()};
		for (const auto &drawing_ : join_.second) {
			symbols_ << drawing_->element();
		}
		if (BridgeManager::joinsSeveralNumbers(strip->project(), symbols_,
				BridgeManager::Joint::OneTerminal)) {
			m_refused.append(join_.second);
		} else {
			strip->joinTerminals(join_.first, join_.second);
		}
	}
	strip->restoreLayout(before_);
}

/**
 * @brief LabelJoin::join
 * With "Join terminals with the same label" set for the project, the
 * terminals @p added to @p strip join the terminal of the strip that has
 * their label
 */
void LabelJoin::join(TerminalStrip *strip,
					 const QVector<QSharedPointer<RealTerminal>> &added)
{
	m_joined = false;
	if (!strip || !strip->project()
		|| !strip->project()->terminalsJoinByLabel()) {
		return;
	}
	const auto layout_ = strip->layout();
	for (auto &join_ : labelJoins(strip, added, m_former))
	{
		join_.second.removeIf([this](const auto &drawing) {
			return m_refused.contains(drawing);
		});
		if (!join_.second.isEmpty()
			&& strip->joinTerminals(join_.first, join_.second)) {
			m_joined = true;
		}
	}
	if (m_joined) {
		m_layout = layout_;
		if (m_numbers) {
			m_numbers->redo();
		}
	}
}

/**
 * @brief LabelJoin::undo
 * Undo what join() did
 */
void LabelJoin::undo(TerminalStrip *strip)
{
	if (!m_joined) {
		return;
	}
	if (m_numbers) {
		m_numbers->undo();
	}
	strip->restoreLayout(m_layout);
	m_joined = false;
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
	QUndoCommand::undo();
	if (m_new_strip) {
		m_label_join.undo(m_new_strip);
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
		if (m_first_redo) {
			m_first_redo = false;
			m_label_join.setFormerLabels(TerminalStripAutoImport::labelsFollowStrip(
						m_terminal, m_new_strip, QString(), this));
		}
		QUndoCommand::redo();
		if (m_join_by_label) {
			m_label_join.join(m_new_strip, m_terminal);
		}
	}
}

void AddTerminalToStripCommand::askForNumbers(QWidget *widget)
{
	if (!m_join_by_label || !LabelJoin::asksForNumbers(m_new_strip)) {
		return;
	}
		//In the strip for the time of the question only
	m_join_by_label = false;
	redo();
	m_label_join.ask(m_new_strip, m_terminal, widget);
	undo();
	m_join_by_label = true;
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
	QUndoCommand::undo();
	if (m_new_strip) {
		m_label_join.undo(m_new_strip);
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
		if (m_first_redo) {
			m_first_redo = false;
			auto labelled_ = movedTerminals();
			for (const auto &physical_ : m_terminal) {
				for (const auto &joined_ : physical_->joinedDrawings()) {
					labelled_.append(joined_.drawing);
				}
			}
			m_label_join.setFormerLabels(TerminalStripAutoImport::labelsFollowStrip(
						labelled_, m_new_strip, QString(), this));
		}
		QUndoCommand::redo();
		if (m_join_by_label) {
			m_label_join.join(m_new_strip, movedTerminals());
		}
	}
}

void MoveTerminalCommand::askForNumbers(QWidget *widget)
{
	if (!m_join_by_label || !LabelJoin::asksForNumbers(m_new_strip)) {
		return;
	}
		//In the new strip for the time of the question only
	m_join_by_label = false;
	redo();
	m_label_join.ask(m_new_strip, movedTerminals(), widget);
	undo();
	m_join_by_label = true;
}

QVector<QSharedPointer<RealTerminal>>
MoveTerminalCommand::movedTerminals() const
{
	QVector<QSharedPointer<RealTerminal>> moved_;
	for (const auto &physical_ : m_terminal) {
		moved_.append(physical_->realTerminals());
	}
	return moved_;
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
