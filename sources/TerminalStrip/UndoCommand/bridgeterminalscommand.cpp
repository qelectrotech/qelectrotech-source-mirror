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
#include "bridgeterminalscommand.h"
#include <TerminalStrip/terminalstripbridge.h>

CreateStripBridgeCommand::CreateStripBridgeCommand(TerminalStrip *strip, const Members &members,
		int track, const QColor &color, QUndoCommand *parent) :
	QUndoCommand(QObject::tr("Create terminal strip bridge"), parent),
	m_strip(strip), m_members(members), m_track(track), m_color(color)
{}

void CreateStripBridgeCommand::redo()
{
	if (!m_strip) return;
	if (m_bar)
		m_strip->restoreIndependentBridge(m_bar);
	else
		m_bar = m_strip->createIndependentBridge(m_members, m_track, m_color);
}

QUuid CreateStripBridgeCommand::bridgeUuid() const
{
	return m_bar ? m_bar->uuid() : QUuid();
}

void CreateStripBridgeCommand::undo()
{
	if (m_strip && m_bar) m_strip->removeIndependentBridge(m_bar);
}

EditBridgeMembersCommand::EditBridgeMembersCommand(TerminalStrip *strip,
		const QSharedPointer<TerminalStripBridge> &bar, const Members &members,
		QUndoCommand *parent) :
	QUndoCommand(QObject::tr("Edit terminal strip bridge"), parent),
	m_strip(strip), m_bar(bar), m_before(bar->realTerminals()), m_after(members)
{}

void EditBridgeMembersCommand::redo()
{
	if (m_strip) m_strip->setBridgeMembers(m_bar, m_after);
}

void EditBridgeMembersCommand::undo()
{
	if (m_strip) m_strip->setBridgeMembers(m_bar, m_before);
}

BridgeTerminalsCommand::BridgeTerminalsCommand(TerminalStrip *strip,
											   QVector<QSharedPointer<RealTerminal>> real_terminal,
											   QUndoCommand *parent):
	QUndoCommand(parent),
	m_strip(strip),
	m_real_terminal_vector(real_terminal)
{
	setText(QObject::tr("Bridging terminals together"));
}

void BridgeTerminalsCommand::undo()
{
	if (m_strip) {
		m_strip->unBridge(m_real_terminal_vector);
	}
}

void BridgeTerminalsCommand::redo()
{
	if (m_strip)
	{
		if (m_bridge) {
			m_strip->setBridge(m_bridge, m_real_terminal_vector);
		} else {
			m_strip->setBridge(m_real_terminal_vector);
			m_bridge = m_strip->isBridged(m_real_terminal_vector.first());
		}
	}
}

UnBridgeTerminalsCommand::UnBridgeTerminalsCommand(TerminalStrip *strip,
												   QVector<QSharedPointer<RealTerminal>> real_terminal,
												   QUndoCommand *parent):
	QUndoCommand(parent),
	m_strip(strip)
{
	setText(QObject::tr("Delete terminal bridges"));

	if (strip->canUnBridge(real_terminal))
	{
		m_bridge = strip->isBridged(real_terminal.first());

			//If bridge have one more terminals than @real_terminal
			//that mean every terminals of the bridge must be unbridged by this undo command,
			//else the single terminal who's not umbridged by this undo command
			//continue to have a bridge (to nothing) and this nowhere bridge is visible
			//in the terminal strip graphic item and terminal strip editor dialog.
		if (m_bridge->realTerminals().size() == real_terminal.size() + 1) {
			m_terminals = m_bridge->realTerminals();
		} else {
			m_terminals = real_terminal;
		}
	}
}

void UnBridgeTerminalsCommand::undo()
{
	if (m_strip && m_bridge) {
		m_strip->setBridge(m_bridge, m_terminals);
	}
}

void UnBridgeTerminalsCommand::redo()
{
	if (m_strip) {
		m_strip->unBridge(m_terminals);
	}
}
