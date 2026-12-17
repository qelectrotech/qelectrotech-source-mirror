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
#include "branchlayoutcommand.h"

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <diagram.h>
#include <diagramcontent.h>
#include <foliogrid.h>
#include <itemgroups.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/diagramimageitem.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/elementtextitemgroup.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <qetgraphicsitem/terminal.h>

#include <QHash>
#include <QPainterPath>
#include <QSettings>

namespace {
	/**
		Moves items by their position, as one undo step, and shows the
		sheet it happens on.
	*/
	class MoveCommand : public QUndoCommand
	{
		public:
			explicit MoveCommand(Diagram *diagram) : m_diagram(diagram) {}

			void move(QGraphicsObject *item, qreal dx)
			{
				if (qAbs(dx) > 1e-6)
					new QPropertyUndoCommand(item, "pos", item->pos(),
											 item->pos() + QPointF(dx, 0), this);
			}
			void undo() override
			{
				if (m_diagram) m_diagram->showMe();
				QUndoCommand::undo();
			}
			void redo() override
			{
				if (m_diagram) m_diagram->showMe();
				QUndoCommand::redo();
			}

		private:
			QPointer<Diagram> m_diagram;
	};

	/**
		@return what @a element covers, with the texts shown beside it
	*/
	QRectF footprintOf(const Element *element)
	{
		QRectF rect = element->sceneBoundingRect();
		auto add = [&rect](const DynamicElementTextItem *text) {
			if (text->isVisible() && !text->toPlainText().isEmpty())
				rect = rect.united(text->sceneBoundingRect());
		};
		for (const DynamicElementTextItem *text : element->dynamicTextItems())
			add(text);
		for (const ElementTextItemGroup *group : element->textGroups())
			for (const DynamicElementTextItem *text : group->texts())
				add(text);
		return rect;
	}

	/**
		@return the parts of @a item that should stay readable: a symbol
		and its texts, each on its own, or a free text. The margin is the
		empty edge around them.
	*/
	QList<QRectF> partsOf(const QGraphicsItem *item)
	{
		QList<QRectF> parts;
		auto add = [&parts](const QGraphicsItem *part) {
			const QRectF rect = part->sceneBoundingRect().adjusted(3, 3, -3, -3);
			if (rect.isValid())
				parts << rect;
		};
		add(item);
		if (const auto *element = dynamic_cast<const Element *>(item))
		{
			auto addText = [&add](const DynamicElementTextItem *text) {
				if (text->isVisible() && !text->toPlainText().isEmpty())
					add(text);
			};
			for (const DynamicElementTextItem *text : element->dynamicTextItems())
				addText(text);
			for (const ElementTextItemGroup *group : element->textGroups())
				for (const DynamicElementTextItem *text : group->texts())
					addText(text);
		}
		return parts;
	}

	/**
		@return true if a wire drawn as @a path crosses @a rect. (What
		QPainterPath::intersects() tests is the area the path encloses.)
	*/
	bool runsOver(const QPainterPath &path, const QRectF &rect)
	{
		for (int i = 1 ; i < path.elementCount() ; ++i)
			if (path.elementAt(i).isLineTo()
					&& QRectF(QPointF(path.elementAt(i - 1)), QPointF(path.elementAt(i)))
						.normalized().adjusted(-0.5, -0.5, 0.5, 0.5).intersects(rect))
				return true;
		return false;
	}

	struct Piece {
		QGraphicsObject *item;
		QRectF rect;
	};

	/**
		@return @a command, or nothing when it has nothing to move
	*/
	QUndoCommand *orNothing(MoveCommand *command)
	{
		if (command->childCount())
			return command;
		delete command;
		return nullptr;
	}
}

/**
	@brief SelectionBranches::SelectionBranches
	@param diagram : diagram whose selection is looked at
*/
SelectionBranches::SelectionBranches(Diagram *diagram) :
	m_diagram(diagram)
{
	const DiagramContent content(diagram);

		//Nodes: every symbol with terminals, a group with one in it as a whole
	QHash<QUuid, int> group_nodes;
	QHash<const Element *, int> node_of;
	QSet<int> locked;
	QList<Piece> loose;

	auto groupNode = [&group_nodes](const QGraphicsItem *item) {
		const QUuid group = ItemGroups::groupOf(item);
		return group.isNull() ? -1 : group_nodes.value(group, -1);
	};

	for (Element *element : content.m_elements)
	{
		const QList<Terminal *> terminals = element->terminals();
		if (terminals.isEmpty())
			continue;
		BranchLayout::Node node;
		node.ref = element->pos().x();
		node.footprint = footprintOf(element);
		node.top = node.bottom = terminals.first()->dockConductor().y();
		for (const Terminal *terminal : terminals) {
			node.top = qMin(node.top, terminal->dockConductor().y());
			node.bottom = qMax(node.bottom, terminal->dockConductor().y());
		}

		int index = groupNode(element);
		if (index < 0) {
			index = m_nodes.size();
			m_nodes << node;
			m_node_items << QList<QGraphicsObject *>{element};
			const QUuid group = ItemGroups::groupOf(element);
			if (!group.isNull())
				group_nodes.insert(group, index);
		} else {
			BranchLayout::Node &known = m_nodes[index];
			known.top = qMin(known.top, node.top);
			known.bottom = qMax(known.bottom, node.bottom);
			known.footprint = known.footprint.united(node.footprint);
			m_node_items[index] << element;
		}
		node_of.insert(element, index);
		if (!element->isMovable())
			locked << index;
	}

		//The rest joins its group's node, or goes along with a branch
	auto addOther = [&](QGraphicsObject *item, const QRectF &rect, bool movable) {
		const int index = groupNode(item);
		if (index >= 0) {
			m_nodes[index].footprint = m_nodes[index].footprint.united(rect);
			m_node_items[index] << item;
			if (!movable)
				locked << index;
		} else if (movable) {
			loose << Piece{item, rect};
		} else {
			++m_locked_count;
		}
	};
	for (Element *element : content.m_elements)
		if (!node_of.contains(element))
			addOther(element, footprintOf(element), element->isMovable());
	for (IndependentTextItem *text : content.m_text_fields)
		addOther(text, text->sceneBoundingRect(), text->flags().testFlag(QGraphicsItem::ItemIsMovable));
	for (DiagramImageItem *image : content.m_images)
		addOther(image, image->mapRectToScene(image->imageRect()), image->isMovable());
	for (QetShapeItem *shape : content.m_shapes)
		addOther(shape, shape->sceneOutlineRect(), shape->isMovable());

		//Wires down the sheet, each taken once, from its upper end
	for (auto it = node_of.cbegin() ; it != node_of.cend() ; ++it)
	{
		for (const Terminal *upper : it.key()->terminals())
		{
			if (upper->orientation() != Qet::South)
				continue;
			for (const Conductor *conductor : upper->conductors())
			{
				const Terminal *lower = conductor->terminal1 == upper ? conductor->terminal2
																	  : conductor->terminal1;
				if (!lower || lower->orientation() != Qet::North
						|| lower->dockConductor().y() <= upper->dockConductor().y())
					continue;
				const int below = node_of.value(lower->parentElement(), -1);
				if (below < 0 || below == it.value())
					continue;
				m_links << BranchLayout::Link{it.value(), upper->dockConductor().x(),
											  below, lower->dockConductor().x()};
			}
		}
	}

	const QList<BranchLayout::Branch> found = BranchLayout::branches(m_nodes, m_links);
	for (const BranchLayout::Branch &branch : found)
	{
		if (branch.feeder)
			continue;
		const bool is_locked = std::any_of(branch.nodes.cbegin(), branch.nodes.cend(),
										   [&locked](int i) { return locked.contains(i); });
		if (is_locked)
			++m_locked_count;
		else
			m_branches << branch;
	}
	m_followers.resize(m_branches.size());

		//A loose item goes with the branch it is nearest to
	QList<BranchLayout::Span> spans;
	for (const BranchLayout::Branch &branch : std::as_const(m_branches))
		spans << BranchLayout::span(m_nodes, branch);
	for (const Piece &piece : std::as_const(loose))
	{
		int nearest = -1, touched = 0;
		qreal best = 0;
		for (int i = 0 ; i < spans.size() ; ++i)
		{
			if (piece.rect.left() < spans.at(i).right && piece.rect.right() > spans.at(i).left)
				++touched;
			const qreal x = piece.rect.center().x();
			const qreal distance = qMax(qreal(0), qMax(spans.at(i).left - x, x - spans.at(i).right));
			if (nearest < 0 || distance < best) {
				nearest = i;
				best = distance;
			}
		}
		if (nearest >= 0 && touched < 2)
			m_followers[nearest] << piece.item;
	}
}

/**
	@return every item that moves with the branch number @a branch
*/
QList<QGraphicsObject *> SelectionBranches::items(int branch) const
{
	QList<QGraphicsObject *> result;
	for (int node : m_branches.at(branch).nodes)
		result << m_node_items.at(node);
	return result << m_followers.at(branch);
}

/**
	@return what the branch number @a branch covers, texts included
*/
QRectF SelectionBranches::footprint(int branch) const
{
	QRectF rect;
	for (int node : m_branches.at(branch).nodes)
		rect = rect.united(m_nodes.at(node).footprint);
	return rect;
}

/**
	Is the sheet tidier with @a moves, or is it a drawing of another kind
	that only looks like crooked branches?
	@param placed : how far symbols have been moved along x so far
	@param moves : the same after the movement in question
	@return true if more wires are straight, every straight one still is, no
	wire has to turn back to its terminal and nothing is covered
*/
bool SelectionBranches::improves(const QHash<QGraphicsItem *, qreal> &placed,
								 const QHash<QGraphicsItem *, qreal> &moves) const
{
	const auto shift = [&](QGraphicsItem *item) { return moves.value(item) - placed.value(item); };
	const auto dock = [](const Terminal *terminal, const QHash<QGraphicsItem *, qreal> &by) {
		return terminal->dockConductor() + QPointF(by.value(terminal->parentElement()), 0);
	};

	int gained = 0;
	const QList<Conductor *> conductors = m_diagram->conductors();
	for (const Conductor *conductor : conductors)
	{
		const Terminal *a = conductor->terminal1, *b = conductor->terminal2;
		if (qAbs(shift(a->parentElement()) - shift(b->parentElement())) < 0.5)
			continue;
		const QPointF before = dock(b, placed) - dock(a, placed);
		const QPointF after = dock(b, moves) - dock(a, moves);
		if (qAbs(before.x()) < 0.5)
			return false;
		if (qAbs(after.x()) < 0.5)
			++gained;
		for (const Terminal *terminal : {a, b})
		{
			const int out = terminal->orientation() == Qet::East ? 1
						  : terminal->orientation() == Qet::West ? -1 : 0;
			const int way = terminal == a ? out : -out;
			if (before.x() * way > 0 && after.x() * way <= 0)
				return false;
		}
	}
	if (!gained)
		return false;

	QList<QGraphicsItem *> items;
	for (QGraphicsItem *item : m_diagram->items())
		if (!item->parentItem() && item->isVisible()
				&& (dynamic_cast<Element *>(item) || dynamic_cast<IndependentTextItem *>(item)))
			items << item;
		//Symbols side by side may touch already: covering more is what counts
	const auto covered = [](const QList<QRectF> &ours, qreal our_x, const QList<QRectF> &theirs, qreal their_x) {
		qreal area = 0;
		for (const QRectF &rect : ours)
			for (const QRectF &other : theirs) {
				const QRectF both = rect.translated(our_x, 0) & other.translated(their_x, 0);
				area += both.width() * both.height();
			}
		return area;
	};
	for (auto it = moves.cbegin() ; it != moves.cend() ; ++it)
	{
		if (qAbs(shift(it.key())) < 0.5)
			continue;
		const QList<QRectF> ours = partsOf(it.key());
		for (QGraphicsItem *item : std::as_const(items))
		{
			if (item == it.key() || qAbs(shift(item) - shift(it.key())) < 0.5)
				continue;
			const QList<QRectF> theirs = partsOf(item);
			if (covered(ours, moves.value(it.key()), theirs, moves.value(item))
					> covered(ours, placed.value(it.key()), theirs, placed.value(item)) + 1)
				return false;
		}

			//Nor may it land on a wire that has nothing to do with it
		if (!dynamic_cast<Element *>(it.key()))
			continue;
		const QRectF symbol = ours.value(0);
		for (const Conductor *conductor : conductors)
		{
			const Element *a = conductor->terminal1->parentElement(), *b = conductor->terminal2->parentElement();
			if (a == it.key() || b == it.key()
					|| moves.value(conductor->terminal1->parentElement()) != 0
					|| moves.value(conductor->terminal2->parentElement()) != 0)
				continue;
			const QPainterPath path = conductor->mapToScene(conductor->path());
			if (runsOver(path, symbol.translated(it.value(), 0))
					&& !runsOver(path, symbol.translated(placed.value(it.key()), 0)))
				return false;
		}
	}
	return true;
}

/**
	@return the command that lines up each branch below its highest symbol,
	or nullptr when there is nothing to do. The caller owns it.
	@param left : set to the number of branches that are not straight but
	left as they are, because moving them would not tidy them, see improves()
*/
QUndoCommand *SelectionBranches::straighten(int *left) const
{
	auto *command = new MoveCommand(m_diagram);
	int changed = 0, skipped = 0;
	QHash<QGraphicsItem *, qreal> placed;
	for (const BranchLayout::Branch &branch : m_branches)
	{
		const QList<qreal> offsets = BranchLayout::straighten(m_nodes, m_links, branch);
		QHash<QGraphicsItem *, qreal> moves = placed;
		bool any = false;
		for (int i = 0 ; i < branch.nodes.size() ; ++i)
			if (qAbs(offsets.at(i)) > 1e-6) {
				any = true;
				for (QGraphicsObject *item : m_node_items.at(branch.nodes.at(i)))
					moves.insert(item, offsets.at(i));
			}
		if (!any)
			continue;
		if (!improves(placed, moves)) {
			++skipped;
			continue;
		}
		placed = moves;
		++changed;
		for (int i = 0 ; i < branch.nodes.size() ; ++i)
			for (QGraphicsObject *item : m_node_items.at(branch.nodes.at(i)))
				command->move(item, offsets.at(i));
	}
	if (left)
		*left = skipped;
	command->setText(QObject::tr("Straighten %n branches", "", changed));
	return orNothing(command);
}

/**
	@return the movement of each branch that spreads them evenly between
	@a from and @a to, see BranchLayout::spread(); empty if they do not fit
*/
QList<qreal> SelectionBranches::spread(qreal from, qreal to, bool margins) const
{
	QList<BranchLayout::Span> spans;
	for (const BranchLayout::Branch &branch : m_branches)
		spans << BranchLayout::span(m_nodes, branch);
	const int grid = FolioGrid::step(QSettings().value(FolioGrid::x_key), Diagram::xGrid);
	return BranchLayout::spread(spans, from, to, grid, margins);
}

/**
	@return the command that moves each branch by its own of @a offsets, or
	nullptr when none of them moves. The caller owns it.
*/
QUndoCommand *SelectionBranches::spreadCommand(const QList<qreal> &offsets) const
{
	auto *command = new MoveCommand(m_diagram);
	for (int i = 0 ; i < m_branches.size() && i < offsets.size() ; ++i)
		for (QGraphicsObject *item : items(i))
			command->move(item, offsets.at(i));
	command->setText(QObject::tr("Spread %n branches evenly", "", m_branches.size()));
	return orNothing(command);
}
