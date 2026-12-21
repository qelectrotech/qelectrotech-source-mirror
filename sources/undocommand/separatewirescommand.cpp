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
WireLanes::Result lanes(Diagram *diagram, const QList<Conductor *> &conductors,
						const QSet<Conductor *> &movable, bool overlapping)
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

		//A path pressed flat on its own terminal has no piece left that
		//could go to another lane: start from the one the wire finds
	QHash<int, QList<QPointF>> anew;
	for (int i = 0; i < wires.size(); ++i) {
		const QList<QPointF> &points = wires.at(i).points;
		Conductor *conductor = conductors.at(i);
		if (wires.at(i).movable && points.size() > 1 && coversAnother(wires, i)
			&& (!leaves(conductor->terminal1, points.at(1))
				|| !leaves(conductor->terminal2, points.at(points.size() - 2))))
			anew.insert(i, conductor->automaticScenePoints());
	}
	for (auto it = anew.cbegin(); it != anew.cend(); ++it)
		wires[it.key()].points = it.value();
		//Not chosen one by one: a wire clear of the others stays as it is
	if (overlapping)
		for (int i = 0; i < wires.size(); ++i)
			if (wires.at(i).movable && !coversAnother(wires, i))
				wires[i].movable = false;

	QList<QRectF> symbols;
	for (QGraphicsItem *item : diagram->items())
		if (auto *element = qgraphicsitem_cast<Element *>(item))
			symbols << element->mapRectToScene(element->boundingRect());

		//On the grid symbols and wires snap to, see Diagram::snapToGrid()
	const QSettings settings;
	WireLanes::Result result = WireLanes::separate(
				wires, symbols, diagram->border_and_titleblock.insideBorderRect(), 10,
				FolioGrid::step(settings.value(FolioGrid::x_key), Diagram::xGrid),
				FolioGrid::step(settings.value(FolioGrid::y_key), Diagram::yGrid));
	for (auto it = anew.cbegin(); it != anew.cend(); ++it)
		if (!result.moved.contains(it.key()))
			result.moved.insert(it.key(), it.value());
	return result;
}

} // namespace

SeparateWires::Outcome SeparateWires::run(Diagram *diagram)
{
	Outcome outcome;
	if (!diagram || diagram->isReadOnly())
		return outcome;

	const QList<Conductor *> conductors = diagram->conductors();
	QSet<Conductor *> movable = diagram->selectedConductors();
	const bool chosen = !movable.isEmpty();
	if (!chosen) {
		QSet<Element *> elements;
		for (QGraphicsItem *item : diagram->selectedItems())
			if (auto *element = qgraphicsitem_cast<Element *>(item))
				elements << element;
		for (Conductor *conductor : conductors)
			if (elements.isEmpty() || elements.contains(conductor->terminal1->parentElement())
				|| elements.contains(conductor->terminal2->parentElement()))
				movable << conductor;
	}

	const WireLanes::Result result = lanes(diagram, conductors, movable, !chosen);
	outcome.left = result.left;
	if (result.moved.isEmpty())
		return outcome;

	QUndoStack &stack = diagram->undoStack();
	stack.beginMacro(QObject::tr("Separate %n wires", "undo caption", result.moved.size()));
		//In the order of the folio, not of the hash
	for (int i = 0; i < conductors.size(); ++i)
		if (result.moved.contains(i) && conductors.at(i)->setPathPoints(result.moved.value(i)))
			++outcome.moved;
	stack.endMacro();
	return outcome;
}
