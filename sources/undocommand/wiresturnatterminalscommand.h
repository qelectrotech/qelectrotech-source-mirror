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
#ifndef WIRESTURNATTERMINALSCOMMAND_H
#define WIRESTURNATTERMINALSCOMMAND_H

#include "../qetgraphicsitem/conductor.h"

#include <QPointer>
#include <QUndoCommand>

class QETProject;

/**
	@brief The WiresTurnAtTerminalsCommand class
	Switch whether the wires of a project routed automatically may turn at
	a terminal (QETProject::setWiresTurnAtTerminals()), which routes them
	again. A wire then forgets the path it was saved with, and a text moved
	by hand follows a wire that went away from it: undo gives both back.
	A wire on a folio built only later is routed again by undo, but what it
	was before is not known.
*/
class WiresTurnAtTerminalsCommand : public QUndoCommand
{
	public:
		WiresTurnAtTerminalsCommand(QETProject *project, bool turn,
			QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
			/// What a wire was before it was routed again
		struct Wire {
			QPointer<Conductor> conductor;
			Conductor::SavedRoute route;
			QPointF text_pos;
		};

		QETProject *m_project;
		bool m_turn;
		QList<Wire> m_before;
};

#endif // WIRESTURNATTERMINALSCOMMAND_H
