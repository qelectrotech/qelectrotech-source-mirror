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
#include "terminalsfollowlabelcommand.h"

#include "../../diagram.h"
#include "../../qetgraphicsitem/element.h"
#include "../../qetproject.h"
#include "../realterminal.h"
#include "../terminalstripbridge.h"
#include "addterminaltostripcommand.h"

#include <QObject>

#include <algorithm>

TerminalsFollowLabelCommand::TerminalsFollowLabelCommand(QETProject *project,
														 QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project)
{
	setText(QObject::tr("Move terminals to the strips of their labels"));
}

TerminalsFollowLabelCommand::~TerminalsFollowLabelCommand()
{
	for (const auto &made : std::as_const(m_made)) {
		const auto &strip = made.first;
		if (strip && m_project && !m_project->terminalStrip().contains(strip)) {
			delete strip.data();
		}
	}
}

/**
 * @brief TerminalsFollowLabelCommand::forRemovedFolio
 * A child of @a parent takes the terminals drawn on @a folio out of their
 * strips, as deleting the symbols does. None is made when there are none.
 */
void TerminalsFollowLabelCommand::forRemovedFolio(QETProject *project,
												  Diagram *folio,
												  QUndoCommand *parent)
{
	QVector<Move> leaving;
	const auto leaves = [&](const QSharedPointer<RealTerminal> &terminal) {
		if (terminal->element() && terminal->element()->diagram() == folio) {
			leaving.append({terminal, nullptr, true});
		}
	};
	for (TerminalStrip *strip : project->terminalStrip()) {
		for (const auto &terminal : strip->realTerminals()) {
			leaves(terminal);
			for (const auto &drawing : terminal->joinedDrawings()) {
				leaves(drawing);
			}
		}
	}
	if (!leaving.isEmpty()) {
		auto command = new TerminalsFollowLabelCommand(project, parent);
		command->m_moves = leaving;
	}
}

/**
 * @brief TerminalsFollowLabelCommand::madeStrip
 * @return the strip this command makes for @a name at that place: the
 * project has it as soon as the command is done. One for terminals of
 * another place, @a around, is another strip
 */
TerminalStrip *TerminalsFollowLabelCommand::madeStrip(const QString &plant,
													  const QString &location,
													  const QString &name,
													  const QString &around)
{
	for (const auto &made : std::as_const(m_made)) {
		const auto &strip = made.first;
		if (strip && strip->name() == name && strip->installation() == plant
			&& strip->location() == location && made.second == around) {
			return strip;
		}
	}
	auto strip = new TerminalStrip(plant, location, name, m_project);
	m_made.append({strip, around});
	return strip;
}

void TerminalsFollowLabelCommand::append(
		const QSharedPointer<RealTerminal> &terminal, TerminalStrip *strip)
{
	m_moves.append({terminal, strip, false});
}

/**
 * @brief TerminalsFollowLabelCommand::remember
 * Keep how @a strip is now, once
 */
void TerminalsFollowLabelCommand::remember(TerminalStrip *strip)
{
	for (const auto &before : std::as_const(m_before)) {
		if (before.strip == strip) {
			return;
		}
	}
	Before before{strip, strip->layout(), {}};
	for (const auto &terminal : strip->realTerminals()) {
		m_stages.append({terminal, terminal->ownStage()});
		for (const auto &drawing : terminal->joinedDrawings()) {
			m_stages.append({drawing, drawing->ownStage()});
		}
		for (const auto &bridge : strip->bridgesOf(terminal))
		{
			const bool known = std::any_of(
				before.bridges.cbegin(), before.bridges.cend(),
				[&bridge](const Bridge &b) {return b.bridge == bridge;});
			if (!known) {
				before.bridges.append({bridge, bridge->realTerminals()});
			}
		}
	}
	m_before.append(before);
}

void TerminalsFollowLabelCommand::redo()
{
	if (!m_project) {
		return;
	}
	m_before.clear();
	m_stages.clear();
	for (const auto &made : std::as_const(m_made)) {
		if (made.first) {
			m_project->addTerminalStrip(made.first);
		}
	}
	for (const auto &move : std::as_const(m_moves))
	{
		if (!move.strip && !move.leaves) {
			continue;
		}
		TerminalStrip *old_strip = move.terminal->parentStrip();
		if (!old_strip) {
			m_stages.append({move.terminal, move.terminal->ownStage()});
		}
		else
		{
			remember(old_strip);
			const auto bridges = old_strip->bridgesOf(move.terminal);
			old_strip->removeDeletedTerminal(move.terminal);
				//A bridge left with one terminal is no bridge any more
			for (const auto &bridge : bridges) {
				if (bridge->realTerminals().size() < 2) {
					old_strip->removeBridge(bridge);
				}
			}
		}
		if (move.leaves) {
			continue;
		}
		remember(move.strip);
		move.strip->addTerminals(
				QVector<QSharedPointer<RealTerminal>>{move.terminal});
	}

	QVector<TerminalStrip *> joined;
	for (const auto &move : std::as_const(m_moves))
	{
		if (!move.strip || joined.contains(move.strip.data())) {
			continue;
		}
		joined.append(move.strip);
		QVector<QSharedPointer<RealTerminal>> added;
		for (const auto &other : std::as_const(m_moves)) {
			if (other.strip == move.strip) {
				added.append(other.terminal);
			}
		}
			//The undo restores the whole layout: what it was is known.
			//Nobody is asked here which wire number stays, as a label is
			//typed: with two of them each stays a terminal of its own
		LabelJoin join;
		join.refuseOtherNumbers(move.strip, added);
		join.join(move.strip, added);
	}
}

void TerminalsFollowLabelCommand::undo()
{
	if (!m_project) {
		return;
	}
		//Every terminal leaves its strip before the first one is put back
	for (const auto &move : std::as_const(m_moves)) {
		if (move.strip) {
			move.strip->removeTerminals(
					QVector<QSharedPointer<RealTerminal>>{move.terminal});
		}
	}
	for (const auto &stage : std::as_const(m_stages)) {
		stage.first->setStage(stage.second);
	}
	for (const auto &before : std::as_const(m_before))
	{
		if (!before.strip) {
			continue;
		}
		before.strip->restoreLayout(before.layout);
		for (const auto &bridge : before.bridges)
		{
			if (bridge.bridge->realTerminals().size() < 2) {
				before.strip->restoreBridge(bridge.bridge);
			}
			bridge.bridge->removeTerminals(bridge.bridge->realTerminals());
			bridge.bridge->addTerminals(bridge.terminals);
		}
	}
	for (const auto &made : std::as_const(m_made)) {
		if (made.first) {
			m_project->removeTerminalStrip(made.first);
		}
	}
}
