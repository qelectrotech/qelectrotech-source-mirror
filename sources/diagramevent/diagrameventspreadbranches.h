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
#ifndef DIAGRAMEVENTSPREADBRANCHES_H
#define DIAGRAMEVENTSPREADBRANCHES_H

#include "../undocommand/branchlayoutcommand.h"
#include "diagrameventinterface.h"

class QUndoCommand;
class SpreadPreview;

/**
	@brief The DiagramEventSpreadBranches class
	Asks where to spread the selected branches: along a horizontal line
	drawn with the mouse, or, with a single click or Enter, over the whole
	sheet. The places they will go to are shown all the while. Escape or a
	right click leaves everything as it is.

	The line is a measure only, nothing is added to the sheet. If the
	branches do not fit along it, or would cover other symbols, texts or
	wires there, nothing moves and another can be drawn. Nothing moves
	either when the branches are wired to each other across the sheet, see
	SelectionBranches::tangles(). Branches one above
	the other are spread each in their own row.
*/
class DiagramEventSpreadBranches : public DiagramEventInterface
{
		Q_OBJECT

	public:
			/// Read @a branches off the selection first: a tool clears it
		DiagramEventSpreadBranches(Diagram *diagram, const SelectionBranches &branches);
		~DiagramEventSpreadBranches() override;

		void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
		void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
		void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;
		void keyPressEvent(QKeyEvent *event) override;
		void init() override;

	private:
		bool isLine(qreal x) const;
		qreal boundedX(const QPointF &scene_pos) const;
		void update(qreal x);
		void apply();
		void leave(const QString &message);
		void showMessage(const QString &message) const;

	private:
		SelectionBranches m_branches;
		QList<QPointer<QGraphicsObject>> m_selection;
		SpreadPreview *m_preview = nullptr;
		QList<qreal> m_offsets;
		bool m_blocked = false;
		QPointF m_start;
		bool m_pressed = false;
};

#endif // DIAGRAMEVENTSPREADBRANCHES_H
