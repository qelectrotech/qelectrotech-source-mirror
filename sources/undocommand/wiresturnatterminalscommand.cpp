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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wiresturnatterminalscommand.h"

#include "../diagram.h"
#include "../qetgraphicsitem/conductortextitem.h"
#include "../qetproject.h"

/**
	@brief WiresTurnAtTerminalsCommand::WiresTurnAtTerminalsCommand
	@param project
	@param turn : whether the wires may turn at a terminal from now on
	@param parent
*/
WiresTurnAtTerminalsCommand::WiresTurnAtTerminalsCommand(
		QETProject *project, bool turn, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project),
	m_turn(turn)
{
	setText(turn
			? QObject::tr("Stop wires extending from terminals", "undo caption")
			: QObject::tr("Extend wires from terminals", "undo caption"));
}

void WiresTurnAtTerminalsCommand::redo()
{
		//The setting builds every folio of such a project, to route the
		//wires saved with their path: build them first, to know that path
	if (m_project->keepsWireShapes())
		m_project->buildFolios(m_project->folios());
	m_before.clear();
	for (Diagram *diagram : m_project->builtFolios()) {
		for (Conductor *conductor : diagram->conductors()) {
			m_before.append({conductor, conductor->savedRoute(),
							 conductor->textItem()->pos()});
		}
	}
	m_project->setWiresTurnAtTerminals(m_turn);
}

void WiresTurnAtTerminalsCommand::undo()
{
	m_project->setWiresTurnAtTerminals(!m_turn);
	for (const Wire &wire : std::as_const(m_before)) {
		if (wire.conductor && wire.route.points.size() >= 2)
			wire.conductor->restoreSavedRoute(wire.route);
	}
		//Once every wire is back: drawing one may move the text of another
	for (const Wire &wire : std::as_const(m_before)) {
		if (wire.conductor)
			wire.conductor->textItem()->setPos(wire.text_pos);
	}
}
