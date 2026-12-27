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
#ifndef BRANCHLAYOUTCOMMAND_H
#define BRANCHLAYOUTCOMMAND_H

#include "../branchlayout.h"

#include <QGraphicsObject>
#include <QHash>
#include <QPointer>
#include <QUndoCommand>

class Diagram;

/**
	@brief The SelectionBranches class
	The branches the selection of a diagram makes up, see BranchLayout.
	Symbols with terminals, and the groups they are in, are its nodes. A
	selected text, picture, shape or symbol without terminals, or with no
	wire down to another selected one, goes along with the branch nearest
	to it, together with the other such items it touches, unless they reach
	over several branches of one row.
	A branch with a locked symbol in it is left alone as a whole.
*/
class SelectionBranches
{
	public:
		explicit SelectionBranches(Diagram *diagram);

		int count() const { return m_branches.size(); }
		int lockedCount() const { return m_locked_count; }

		QList<QGraphicsObject *> items(int branch) const;
		QRectF footprint(int branch) const;

		QUndoCommand *straighten(int *left = nullptr) const;
		QList<qreal> spread(qreal from, qreal to, bool margins) const;
		bool covers(const QList<qreal> &offsets) const;
		bool tangles(const QList<qreal> &offsets) const;
		QUndoCommand *spreadCommand(const QList<qreal> &offsets) const;

	private:
		bool improves(const QHash<QGraphicsItem *, qreal> &placed,
					  const QHash<QGraphicsItem *, qreal> &moves) const;
		bool coversMore(const QHash<QGraphicsItem *, qreal> &placed,
						const QHash<QGraphicsItem *, qreal> &moves) const;

		QPointer<Diagram> m_diagram;
		QList<QList<QGraphicsObject *>> m_node_items;
		QList<BranchLayout::Node> m_nodes;
		QList<BranchLayout::Link> m_links;
		QList<BranchLayout::Branch> m_branches;
			/// For each branch, the items without terminals going along
		QList<QList<QGraphicsObject *>> m_followers;
		int m_locked_count = 0;
};

#endif // BRANCHLAYOUTCOMMAND_H
