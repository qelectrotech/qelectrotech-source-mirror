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
#ifndef KEEPWIREROUTESCOMMAND_H
#define KEEPWIREROUTESCOMMAND_H

#include "../qetgraphicsitem/conductor.h"

#include <QPointer>
#include <QUndoCommand>

class QETProject;

/**
	@brief The KeepWireRoutesCommand class
	Switch whether the wires of a project keep their route when a symbol
	moves (QETProject::setKeepsWireRoutes()). Each shaped wire then goes on
	from the way it is drawn: undo gives it back the shapes it had, which
	the steps before this one count on. A wire on a folio built only later
	was not changed by it, and undo and redo leave it alone too.
*/
class KeepWireRoutesCommand : public QUndoCommand
{
	public:
		KeepWireRoutesCommand(QETProject *project, bool keep, QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		using Shapes = QList<QPair<QPointer<Conductor>, ConductorProfilesGroup>>;
		Shapes shapes() const;
		static void restore(const Shapes &shapes);

		QETProject *m_project;
		bool m_keep;
		bool m_done = false;
		Shapes m_before;
		Shapes m_after;
};

#endif // KEEPWIREROUTESCOMMAND_H
