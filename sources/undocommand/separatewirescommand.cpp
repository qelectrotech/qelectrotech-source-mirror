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
#include "separatewirescommand.h"

#include "../diagram.h"
#include "../foliogrid.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"
#include "../wirelanes.h"

#include <QSettings>
#include <QUndoStack>

namespace {

/// Does a wire leave its terminal the way the terminal points?
bool leaves(const Terminal *terminal, const QPointF &towards)
{
	const QPointF d = towards - terminal->dockConductor();
	switch (terminal->orientation()) {
		case Qet::North: return d.y() < 0;
		case Qet::South: return d.y() > 0;
		case Qet::West:  return d.x() < 0;
		case Qet::East:  return d.x() > 0;
	}
	return true;
}

bool coversAnother(const QList<WireLanes::Wire> &wires, int wire)
{
	const QList<QPointF> &mine = wires.at(wire).points;
	for (const WireLanes::Wire &other : wires)
		if (other.potential != wires.at(wire).potential)
			for (int i = 0; i + 1 < mine.size(); ++i)
				for (int k = 0; k + 1 < other.points.size(); ++k)
					if (WireLanes::onTop(WireLanes::run(mine, i), WireLanes::run(other.points, k)))
						return true;
	return false;
}

/// Lanes for those of @a conductors that are in @a movable; with
/// @a overlapping only, of those only the ones on top of another wire
SeparateWires::Outcome lanes(Diagram *diagram, const QList<Conductor *> &conductors,
							 const QSet<Conductor *> &movable, bool overlapping,
							 QHash<int, QList<QPointF>> &moved)
{
	QHash<Conductor *, int> potentials;
	QList<WireLanes::Wire> wires;
	for (Conductor *conductor : conductors) {
		if (!potentials.contains(conductor)) {
			const int number = potentials.size();
			potentials.insert(conductor, number);
			for (Conductor *other : conductor->relatedPotentialConductors(false))
				potentials.insert(other, number);
		}
		WireLanes::Wire wire;
		wire.points = WireLanes::corners(conductor->scenePoints());
		wire.potential = potentials.value(conductor);
		wire.movable = movable.contains(conductor);
		wires << wire;
	}
		//Not chosen one by one: a wire clear of the others stays as it is
	if (overlapping) {
		QList<int> clear;
		for (int i = 0; i < wires.size(); ++i)
			if (wires.at(i).movable && !coversAnother(wires, i))
				clear << i;
		for (int i : std::as_const(clear))
			wires[i].movable = false;
	}

		//A path pressed flat on its own terminal has no piece left that
		//could go to another lane: start from the one the wire finds
	QHash<int, QList<QPointF>> anew;
	for (int i = 0; i < wires.size(); ++i) {
		const QList<QPointF> &points = wires.at(i).points;
		Conductor *conductor = conductors.at(i);
		if (wires.at(i).movable && points.size() > 1 && coversAnother(wires, i)
			&& (!leaves(conductor->terminal1, points.at(1))
				|| !leaves(conductor->terminal2, points.at(points.size() - 2)))) {
			const QList<QPointF> path = conductor->automaticScenePoints();
			if (WireLanes::corners(path) != points)
				anew.insert(i, path);
		}
	}

	QList<QRectF> symbols;
	for (QGraphicsItem *item : diagram->items())
		if (auto *element = qgraphicsitem_cast<Element *>(item))
			symbols << element->mapRectToScene(element->boundingRect());
	const QSettings settings;
	const qreal grid_x = FolioGrid::step(settings.value(FolioGrid::x_key), Diagram::xGrid);
	const qreal grid_y = FolioGrid::step(settings.value(FolioGrid::y_key), Diagram::yGrid);

	QList<WireLanes::Wire> after;
	forever {
		QList<WireLanes::Wire> start = wires;
		for (auto it = anew.cbegin(); it != anew.cend(); ++it)
			start[it.key()].points = WireLanes::corners(it.value());
			//On the grid symbols and wires snap to, see Diagram::snapToGrid()
		moved = WireLanes::separate(start, symbols, diagram->border_and_titleblock.insideBorderRect(),
									10, grid_x, grid_y).moved;
		for (auto it = anew.cbegin(); it != anew.cend(); ++it)
			if (!moved.contains(it.key()))
				moved.insert(it.key(), it.value());
			//What the wire does not take is not to count as moved
		moved.removeIf([&conductors](const std::pair<const int &, QList<QPointF> &> &wire) {
			return !conductors.at(wire.first)->canSetPathPoints(wire.second);
		});
		after = wires;
		for (auto it = moved.cbegin(); it != moved.cend(); ++it)
			after[it.key()].points = WireLanes::corners(it.value());

			//A new path that does not get clear of the others either is not
			//worth the change: once more, with the path the wire has
		const qsizetype before = anew.size();
		for (int i : anew.keys())
			if (!moved.contains(i) || coversAnother(after, i))
				anew.remove(i);
		if (anew.size() == before)
			break;
	}

		//Each wire counts once: still on another one, or moved
	SeparateWires::Outcome outcome;
	for (int i = 0; i < after.size(); ++i) {
		if (after.at(i).movable && coversAnother(after, i))
			++outcome.left;
		else if (moved.contains(i))
			++outcome.moved;
	}
	return outcome;
}

} // namespace

SeparateWires::Outcome SeparateWires::run(Diagram *diagram)
{
	Outcome outcome;
	if (!diagram || diagram->isReadOnly())
		return outcome;

	const QList<Conductor *> conductors = diagram->conductors();
	const QList<QGraphicsItem *> selection = diagram->selectedItems();
	QSet<Conductor *> movable = diagram->selectedConductors();
	const bool chosen = !movable.isEmpty();
	if (!chosen) {
		QSet<Element *> elements;
		for (QGraphicsItem *item : selection)
			if (auto *element = qgraphicsitem_cast<Element *>(item))
				elements << element;
		for (Conductor *conductor : conductors)
			if (selection.isEmpty() || elements.contains(conductor->terminal1->parentElement())
				|| elements.contains(conductor->terminal2->parentElement()))
				movable << conductor;
	}
		//Pipes and signal lines have no potential: wires keep clear of
		//them, and they stay where they are
	movable.removeIf([](const Conductor *conductor) {
		return conductor->medium() != TerminalData::Electrical;
	});
	if (movable.isEmpty()) {
		outcome.no_wires = !selection.isEmpty();
		return outcome;
	}

	QHash<int, QList<QPointF>> moved;
	outcome = lanes(diagram, conductors, movable, !chosen, moved);
	if (moved.isEmpty())
		return outcome;

	QUndoStack &stack = diagram->undoStack();
	stack.beginMacro(QObject::tr("Separate %n wires", "undo caption", moved.size()));
		//In the order of the folio, not of the hash
	for (int i = 0; i < conductors.size(); ++i)
		if (moved.contains(i))
			conductors.at(i)->setPathPoints(moved.value(i));
	stack.endMacro();
	return outcome;
}
