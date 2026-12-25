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
#include "keepwireroutescommand.h"

#include "../conductorprofile.h"
#include "../diagram.h"
#include "../qetproject.h"

#include <algorithm>

/**
	@brief KeepWireRoutesCommand::KeepWireRoutesCommand
	@param project
	@param keep : whether the wires keep their route from now on
	@param parent
*/
KeepWireRoutesCommand::KeepWireRoutesCommand(QETProject *project, bool keep, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project),
	m_keep(keep)
{
	setText(keep ? QObject::tr("Keep the routes of wires", "undo caption")
				 : QObject::tr("Do not keep the routes of wires", "undo caption"));
}

void KeepWireRoutesCommand::redo()
{
	m_before.clear();
	for (Diagram *diagram : m_project->builtFolios()) {
		for (Conductor *conductor : diagram->conductors()) {
			const ConductorProfilesGroup profiles = conductor->profiles();
			if (std::any_of(profiles.cbegin(), profiles.cend(),
							[](const ConductorProfile &profile) {return !profile.isNull();}))
				m_before.append({conductor, profiles});
		}
	}
	m_project->setKeepsWireRoutes(m_keep);
		//Done again, the wires get the shapes they took the first time:
		//taken anew they would count as newer than those of the steps after
		//this one, which are still to be done again
	if (m_done) {
		for (const auto &[conductor, profiles] : std::as_const(m_after))
			if (conductor) conductor->restoreProfiles(profiles);
		return;
	}
	m_done = true;
	for (const auto &wire : std::as_const(m_before))
		if (wire.first) m_after.append({wire.first, wire.first->profiles()});
}

void KeepWireRoutesCommand::undo()
{
	m_project->setKeepsWireRoutes(!m_keep);
	for (const auto &[conductor, profiles] : std::as_const(m_before))
		if (conductor) conductor->restoreProfiles(profiles);
}
