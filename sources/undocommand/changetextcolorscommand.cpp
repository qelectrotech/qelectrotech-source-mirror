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
#include "changetextcolorscommand.h"

#include "../qetproject.h"

ChangeTextColorsCommand::ChangeTextColorsCommand(
		QETProject *project, const TextColors &colors, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project),
	m_before(project->textColors()),
	m_after(colors)
{
	setText(QObject::tr("Change the text colors", "undo caption"));
}

void ChangeTextColorsCommand::undo()
{
	m_project->setTextColors(m_before);
}

void ChangeTextColorsCommand::redo()
{
	m_project->setTextColors(m_after);
}
