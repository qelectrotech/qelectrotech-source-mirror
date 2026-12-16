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
#include "setstripbridgescommand.h"

#include <bridge/bridgemanager.h>
#include <qetproject.h>
#include <TerminalStrip/terminalstrip.h>

SetStripBridgesCommand::SetStripBridgesCommand(TerminalStrip *strip, Scope scope,
											   bool delete_existing, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_strip(strip),
	m_scope(scope),
	m_delete_existing(delete_existing)
{
	setText(QObject::tr("Set the terminal strip bridges"));
	if (!m_strip || !m_strip->project()) {
		return;
	}

	const auto strips = m_scope == OneBlock ? QList<TerminalStrip *>{m_strip.data()}
											: m_strip->project()->terminalStrip();
	for (TerminalStrip *strip_ : strips) {
		if (!strip_) {
			continue;
		}
			//What the blocks hold now, to put them back on undo, and
			//what the drawing says about them for the run
		m_bridges_before.insert(strip_, strip_->bridges());
		m_bridges_after.insert(strip_, BridgeManager::bridgesForStrip(m_strip->project(), strip_));
	}
}

void SetStripBridgesCommand::redo()
{
	if (m_delete_existing) {
		for (auto it = m_bridges_before.constBegin() ; it != m_bridges_before.constEnd() ; ++it) {
			if (it.key()) {
				it.key()->setBridges({});
			}
		}
	}
	for (auto it = m_bridges_after.constBegin() ; it != m_bridges_after.constEnd() ; ++it) {
		if (it.key()) {
			it.key()->setAutomaticBridges(it.value());
		}
	}
}

void SetStripBridgesCommand::undo()
{
	for (auto it = m_bridges_before.constBegin() ; it != m_bridges_before.constEnd() ; ++it) {
		if (it.key()) {
				//Every block back the way it was: the hand-set ones
				//among the deleted ones included
			it.key()->setBridges(it.value());
		}
	}
}
