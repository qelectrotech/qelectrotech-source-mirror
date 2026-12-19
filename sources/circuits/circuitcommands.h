// SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef CIRCUITCOMMANDS_H
#define CIRCUITCOMMANDS_H

#include "circuittype.h"
#include "diagramcontent.h"

#include <QPointer>
#include <QUndoCommand>

class Diagram;
class QETProject;

/**
	The project's circuit types and instances go from one set to another:
	a type made, changed or deleted, an instance detached
*/
class CircuitSetCommand : public QUndoCommand
{
	public:
		CircuitSetCommand(QETProject *project, const CircuitSet &before, const CircuitSet &after,
						  QUndoCommand *parent = nullptr);
		void undo() override;
		void redo() override;

	private:
		QPointer<QETProject> m_project;
		CircuitSet m_before;
		CircuitSet m_after;
};

/**
	An instance put on a folio: its drawing, already placed by
	CircuitBuilder::place(), and its row among the project's instances, in
	one step of the undo stack
*/
class InsertCircuitInstanceCommand : public QUndoCommand
{
	public:
		InsertCircuitInstanceCommand(Diagram *diagram, const DiagramContent &content,
									 const CircuitSet &before, const CircuitSet &after,
									 QUndoCommand *parent = nullptr);
		~InsertCircuitInstanceCommand() override;
		void undo() override;
		void redo() override;

			/// Put @p instance of @p type on @p diagram, as one step of
			/// its project's undo stack. False when nothing was drawn.
		static bool insert(Diagram *diagram, const CircuitType &type, const CircuitInstance &instance);

	private:
		QPointer<Diagram> m_diagram;
		DiagramContent m_content;
		int m_filter;
		bool m_first_redo = true;
};

#endif // CIRCUITCOMMANDS_H
