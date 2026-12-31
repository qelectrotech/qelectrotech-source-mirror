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
#include "jointerminalscommand.h"
#include <TerminalStrip/realterminal.h>
#include <bridge/bridgemanager.h>

JoinTerminalsCommand::JoinTerminalsCommand(
		TerminalStrip *strip,
		const QSharedPointer<RealTerminal> &head,
		const QVector<QSharedPointer<RealTerminal>> &drawings,
		QUndoCommand *parent) :
	QUndoCommand(parent),
	m_strip(strip),
	m_head(head),
	m_drawings(drawings)
{
	setText(QObject::tr("Join as one terminal block"));
}

JoinTerminalsCommand::JoinTerminalsCommand(
		TerminalStrip *strip,
		const QVector<QSharedPointer<RealTerminal>> &drawings,
		QUndoCommand *parent) :
	QUndoCommand(parent),
	m_strip(strip),
	m_drawings(drawings)
{
	setText(QObject::tr("Unjoin a terminal block"));
}

void JoinTerminalsCommand::undo()
{
	if (m_strip) {
		m_strip->restoreLayout(m_before);
	}
}

void JoinTerminalsCommand::redo()
{
	if (!m_strip) {
		return;
	}
		//Where everything is when the command is first done, not when it
		//was made: the undo goes back to that
	if (!m_done_once) {
		m_before = m_strip->layout();
		m_done_once = true;
	}
	if (m_head) {
		m_strip->joinTerminals(m_head, m_drawings);
	} else {
		m_strip->unjoinTerminals(m_drawings);
	}
}

int JoinTerminalsCommand::pushSameLabelJoins(TerminalStrip *strip,
		QUndoStack *stack, QWidget *widget)
{
	if (!strip || !stack) {
		return 0;
	}
	int joined_ = 0;
	for (const auto &join_ : strip->sameLabelJoins())
	{
		QList<Element *> symbols_ {join_.first->element()};
		for (const auto &drawing_ : join_.second) {
			symbols_ << drawing_->element();
		}
		BridgeManager::JoinedNumber number_;
		if (!BridgeManager::chooseJoinedNumber(strip->project(), symbols_,
				&number_, widget,
				BridgeManager::Joint::OneTerminal)) {
			continue;
		}
		auto *command_ = new QUndoCommand(
				QObject::tr("Join as one terminal block"));
		new JoinTerminalsCommand(strip, join_.first, join_.second, command_);
		BridgeManager::giveJoinedNumber(number_, command_);
		stack->push(command_);
		joined_ += join_.second.size();
	}
	return joined_;
}
