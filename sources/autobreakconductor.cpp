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
#include "autobreakconductor.h"

#include "diagram.h"
#include "qetproject.h"
#include "conductorautonumerotation.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetgraphicsitem/conductor.h"
#include "ui/splitwirenumbersdialog.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "utils/qetsettings.h"

#include <QGraphicsView>
#include <QPainterPath>
#include <QMap>
#include <limits>

namespace {

/**
	@brief distanceToSegment
	@param point : point to measure from
	@param segment : the finite segment (not the infinite line through it)
	@return the distance from @a point to the closest point actually on
	@a segment.  Unlike QET::orthogonalProjection(), which reports a hit
	for any point on the segment's infinite extension, this clamps the
	projection to the segment itself: a point collinear with a wire but
	past its actual drawn end is correctly reported as far away, not "on"
	the wire.
*/
qreal distanceToSegment(const QPointF &point, const QLineF &segment)
{
	const QPointF a = segment.p1();
	const QPointF b = segment.p2();
	const QPointF ab = b - a;
	const qreal len2 = QPointF::dotProduct(ab, ab);

	if (len2 <= 0.0)
		return QLineF(point, a).length();

	qreal t = QPointF::dotProduct(point - a, ab) / len2;
	t = qBound(0.0, t, 1.0);
	return QLineF(point, a + t * ab).length();
}

/**
	@brief The WiresOff class
	Takes wires off their terminals while it lives. The old wires of a
	step go only when it is pushed: until then they join the two sides
	of each cut.
*/
class WiresOff
{
	public:
		explicit WiresOff(const QList<Conductor *> &wires) :
			m_wires(wires)
		{
			for (Conductor *wire : m_wires) {
				wire->terminal1->removeConductor(wire);
				wire->terminal2->removeConductor(wire);
			}
		}
		~WiresOff()
		{
			for (Conductor *wire : m_wires) {
				wire->terminal1->addConductor(wire);
				wire->terminal2->addConductor(wire);
			}
		}
		Q_DISABLE_COPY(WiresOff)

	private:
		const QList<Conductor *> m_wires;
};

/**
	@brief acrossCut
	@return from the far end of the first side of @a cut to the one of the
	second: the end of the old wire is terminal1 of both
*/
QPointF acrossCut(const BrokenConductor &cut)
{
	return cut.side_2->terminal1->dockConductor()
		- cut.side_1->terminal1->dockConductor();
}

/**
	@brief splitNumber
	@return the number both sides of @a cut carry, empty if there is none
	or if they are one potential. The old wires must be off.
*/
QString splitNumber(const BrokenConductor &cut)
{
	const ConductorProperties properties = cut.side_1->properties();
	const QString text = properties.text;
	if (properties.type != ConductorProperties::Multi
	    || text.isEmpty() || text == QLatin1String("_")
	    || text != cut.side_2->properties().text
	    || cut.side_1->relatedPotentialConductors().contains(cut.side_2))
		return QString();
	return text;
}

/**
	@brief sidesToNumber
	@return the sides of @a cut that get a new number, the top or left
	one first. With @a both false the side still joined to other wires
	keeps its number; if both or neither are, the top or left one. A
	side with a frozen number always keeps it. The old wires must be off.
*/
QList<Conductor *> sidesToNumber(const BrokenConductor &cut, bool both)
{
	struct Side { Conductor *wire; bool joined; bool frozen; };
	auto side = [](Conductor *wire) {
		Side s {wire, false, false};
			//The wires of the step are not on the folio yet
		for (Conductor *c : wire->relatedPotentialConductors()) {
			if (!c->diagram())
				continue;
			s.joined = true;
			s.frozen = s.frozen || c->isFreezeLabel();
		}
		return s;
	};
	Side first = side(cut.side_1);
	Side second = side(cut.side_2);
	const QPointF to_second = acrossCut(cut);
	if ((qAbs(to_second.y()) >= qAbs(to_second.x())
	     ? to_second.y() : to_second.x()) < 0)
		qSwap(first, second);

	bool keep_first = first.frozen;
	bool keep_second = second.frozen;
	if (!both && !keep_first && !keep_second) {
		keep_second = second.joined && !first.joined;
		keep_first = !keep_second;
	}
	QList<Conductor *> sides;
	if (!keep_first)
		sides << first.wire;
	if (!keep_second)
		sides << second.wire;
	return sides;
}

} // anonymous namespace

/**
	@brief autoBreakConductors
	For each terminal of @a element, check if its dock point lies on an
	existing conductor.  If so, break the conductor and reconnect through
	the element's terminal.  Broken conductors from the same circuit
	(sharing the same far-end endpoint) are broken together; independent
	crossing conductors are left untouched.
*/
QSet<Terminal *> autoBreakConductors(
	Diagram *diagram,
	Element *element,
	QUndoCommand *parent,
	QList<Conductor *> &conductors_handled,
	QSet<Terminal *> &used_terminals,
	QList<BrokenConductor> *broken)
{
	QSet<Terminal *> broken_endpoints;

	if (!diagram->project()->autoBreakConductor())
		return broken_endpoints;

	foreach (Terminal *t, element->terminals())
	{
		if (used_terminals.contains(t))
			continue;

		QPointF t_dock = t->dockConductor();

		struct ConductorMatch {
			Conductor *conductor;
			Terminal *connect_to;
			Terminal *other;
		};
		QList<ConductorMatch> all_matches;

		foreach (Conductor *c, diagram->conductors())
		{
			if (conductors_handled.contains(c) ||
			    c->terminal1->parentElement() == element ||
			    c->terminal2->parentElement() == element)
				continue;

			QPointF local_dock = c->mapFromScene(t_dock);
			bool point_on_conductor = false;
			QPainterPath path = c->path();
			for (int i = 0; i < path.elementCount() - 1; ++i)
			{
				const QPainterPath::Element &e1 = path.elementAt(i);
				const QPainterPath::Element &e2 = path.elementAt(i + 1);
				QLineF segment(QPointF(e1.x, e1.y), QPointF(e2.x, e2.y));
				if (distanceToSegment(local_dock, segment) < 5.0)
				{
					point_on_conductor = true;
					break;
				}
			}

			if (!point_on_conductor)
				continue;

			Terminal *c1 = c->terminal1;
			Terminal *c2 = c->terminal2;
			QPointF c1_dock = c1->dockConductor();
			QPointF c2_dock = c2->dockConductor();

			Terminal *connect_to = nullptr;
			Terminal *other = nullptr;

			switch (t->orientation()) {
				case Qet::North:
					if (c1_dock.y() < t_dock.y()) { connect_to = c1; other = c2; }
					else if (c2_dock.y() < t_dock.y()) { connect_to = c2; other = c1; }
					break;
				case Qet::South:
					if (c1_dock.y() > t_dock.y()) { connect_to = c1; other = c2; }
					else if (c2_dock.y() > t_dock.y()) { connect_to = c2; other = c1; }
					break;
				case Qet::East:
					if (c1_dock.x() > t_dock.x()) { connect_to = c1; other = c2; }
					else if (c2_dock.x() > t_dock.x()) { connect_to = c2; other = c1; }
					break;
				case Qet::West:
					if (c1_dock.x() < t_dock.x()) { connect_to = c1; other = c2; }
					else if (c2_dock.x() < t_dock.x()) { connect_to = c2; other = c1; }
					break;
			}

			if (!connect_to) {
				qreal d1 = QLineF(t_dock, c1_dock).length();
				qreal d2 = QLineF(t_dock, c2_dock).length();
				if (d1 <= d2) { connect_to = c1; other = c2; }
				else { connect_to = c2; other = c1; }
			}

			all_matches.append({c, connect_to, other});
		}

		if (all_matches.isEmpty())
			continue;

		QMap<Terminal *, QList<ConductorMatch>> groups;
		for (const auto &m : all_matches) {
			groups[m.other].append(m);
		}
		Terminal *best_other = nullptr;
		int best_count = 0;
		for (auto it = groups.constBegin(); it != groups.constEnd(); ++it) {
			if (it.value().size() > best_count) {
				best_count = it.value().size();
				best_other = it.key();
			}
		}

		const QList<ConductorMatch> &matches = groups[best_other];

		used_terminals.insert(t);

		DiagramContent content;
		for (const auto &m : matches) {
			content.m_other_conductors.append(m.conductor);
			conductors_handled.append(m.conductor);
		}
		new DeleteQGraphicsItemCommand(diagram, content, parent);

		Conductor *first_side = nullptr;
		for (const auto &m : matches) {
			Conductor *new_c = new Conductor(m.connect_to, t);
			new AddGraphicsObjectCommand(new_c, diagram, QPointF(), parent);
			new_c->applySeparatedNodePropertiesIfEmpty();
			ConductorAutoNumerotation can(new_c, diagram, parent);
			can.numerate();
			if (diagram->freezeNewConductors() || diagram->project()->isFreezeNewConductors())
				new_c->setFreezeLabel(true);
			if (!first_side)
				first_side = new_c;

			broken_endpoints.insert(m.connect_to);
		}

		QPointF other_dock = best_other->dockConductor();
		Terminal *other_terminal = nullptr;
		qreal best_dist = std::numeric_limits<qreal>::max();
		foreach (Terminal *ot, element->terminals())
		{
			if (used_terminals.contains(ot))
				continue;

			QPointF ot_dock = ot->dockConductor();
			bool orientation_ok = false;
			switch (ot->orientation()) {
				case Qet::North: orientation_ok = other_dock.y() < ot_dock.y(); break;
				case Qet::South: orientation_ok = other_dock.y() > ot_dock.y(); break;
				case Qet::East:  orientation_ok = other_dock.x() > ot_dock.x(); break;
				case Qet::West:  orientation_ok = other_dock.x() < ot_dock.x(); break;
			}
			if (!orientation_ok)
				continue;

			qreal dist = QLineF(ot_dock, other_dock).length();
			if (dist < best_dist) {
				best_dist = dist;
				other_terminal = ot;
			}
		}

		if (other_terminal) {
			Conductor *new_c2 = new Conductor(best_other, other_terminal);
			new AddGraphicsObjectCommand(new_c2, diagram, QPointF(), parent);
			new_c2->applySeparatedNodePropertiesIfEmpty();
			ConductorAutoNumerotation can2(new_c2, diagram, parent);
			can2.numerate();
			if (diagram->freezeNewConductors() || diagram->project()->isFreezeNewConductors())
				new_c2->setFreezeLabel(true);
			if (broken)
				broken->append(BrokenConductor {first_side, new_c2});

			broken_endpoints.insert(best_other);
			used_terminals.insert(other_terminal);
		}
	}

	return broken_endpoints;
}

void numberBrokenConductors(
	Diagram *diagram,
	const QString &symbol,
	const QList<BrokenConductor> &broken,
	const QList<Conductor *> &conductors_handled,
	QUndoCommand *parent)
{
	using Numbers = QetSettings::SplitWireNumbers;

	Numbers numbers = QetSettings::splitWireNumbers();
	if (numbers == Numbers::Keep || broken.isEmpty()
	    || !ConductorAutoNumerotation::isActive(diagram))
		return;

		//The wires of the step: their numbers are taken too
	QList<Conductor *> step;
	for (const BrokenConductor &cut : broken)
		step << cut.side_1 << cut.side_2;

	if (numbers == Numbers::Ask)
	{
			//One question for the step, showing its first cut
		SplitWireNumbersDialog::Example example;
		{
			const WiresOff off(conductors_handled);
			for (const BrokenConductor &cut : broken)
			{
				const QString number = splitNumber(cut);
				if (number.isEmpty())
					continue;
				const QList<Conductor *> one = sidesToNumber(cut, false);
				const QList<Conductor *> both = sidesToNumber(cut, true);
				if (both.isEmpty())
					continue;
				if (++example.wires > 1)
					continue;

				const QPointF across = acrossCut(cut);
				example.horizontal = qAbs(across.x()) > qAbs(across.y());
				const bool swapped = (example.horizontal
						      ? across.x() : across.y()) < 0;
				Conductor *first = swapped ? cut.side_2 : cut.side_1;
				Conductor *second = swapped ? cut.side_1 : cut.side_2;
				auto texts = [&](const QList<Conductor *> &sides) {
					const QStringList next = ConductorAutoNumerotation
						::nextTexts(diagram, sides, step,
							    conductors_handled);
					return QPair<QString, QString>(
						next.value(sides.indexOf(first), number),
						next.value(sides.indexOf(second), number));
				};
				example.symbol = symbol;
				example.number = number;
				example.one_side = texts(one);
				example.both_sides = texts(both);
			}
		}
		if (!example.wires)
			return;
		numbers = SplitWireNumbersDialog::ask(
			example, diagram->views().value(0));
		if (numbers == Numbers::Keep)
			return;
	}

	const WiresOff off(conductors_handled);
	for (const BrokenConductor &cut : broken)
	{
			//The sides of an earlier cut may be these sides too
		if (splitNumber(cut).isEmpty())
			continue;
		for (Conductor *side
		     : sidesToNumber(cut, numbers == Numbers::BothSides))
			ConductorAutoNumerotation(side, diagram, parent)
				.numerateAnew(step, conductors_handled);
	}
}
