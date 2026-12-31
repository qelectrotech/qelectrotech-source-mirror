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
#include "qet.h"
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

	/// A pipe or a signal has no potential to take its properties from, as
	/// numerate() does for a wire: @p piece has those of the line @p cut
void keepLineProperties(Conductor *piece, const Conductor *cut)
{
	if (piece->medium() == TerminalData::Electrical)
		return;
	piece->replaceSequenceNum(cut->sequenceNum());
	piece->setProperties(cut->properties().withoutBlock());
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
	@brief The CutSides class
	The two sides of a cut as the user sees them: the first is the top
	one, or the left one of a horizontal wire. The old wires must be off.
*/
struct CutSides
{
	struct Side {
		Conductor *wire = nullptr;
			/// Joined to wires that were there before the step
		bool joined = false;
			/// One of them has its number frozen
		bool frozen = false;
	};
	Side first, second;
	bool horizontal = false;

	explicit CutSides(const BrokenConductor &cut) :
		first(side(cut.side_1)),
		second(side(cut.side_2))
	{
			//The end of the old wire is terminal1 of both
		const QPointF across = cut.side_2->terminal1->dockConductor()
				- cut.side_1->terminal1->dockConductor();
		horizontal = qAbs(across.x()) > qAbs(across.y());
		if ((horizontal ? across.x() : across.y()) < 0)
			qSwap(first, second);
	}

	static Side side(Conductor *wire)
	{
		Side s;
		s.wire = wire;
			//The wires of the step are not on the folio yet
		for (Conductor *c : wire->relatedPotentialConductors()) {
			if (!c->diagram())
				continue;
			s.joined = true;
			s.frozen = s.frozen || c->isFreezeLabel();
		}
		return s;
	}

	/**
		@return the sides that get a new number by @a numbers, the first
		one first. A side with a frozen number keeps it whatever
		@a numbers says, and the other then gets the new one.
	*/
	QList<Conductor *> toNumber(QetSettings::SplitWireNumbers numbers) const
	{
		using Numbers = QetSettings::SplitWireNumbers;
		bool keep_first = first.frozen;
		bool keep_second = second.frozen;
		if (!keep_first && !keep_second) {
			keep_first = numbers == Numbers::FirstKeeps;
			keep_second = numbers == Numbers::SecondKeeps;
		}
		QList<Conductor *> sides;
		if (!keep_first)
			sides << first.wire;
		if (!keep_second)
			sides << second.wire;
		return sides;
	}

		/// @return true if what @a numbers says can be done here
	bool allows(QetSettings::SplitWireNumbers numbers) const
	{
		using Numbers = QetSettings::SplitWireNumbers;
		return !(first.frozen && numbers != Numbers::FirstKeeps)
			&& !(second.frozen && numbers != Numbers::SecondKeeps);
	}
};

/**
	@brief askSplitNumbers
	Ask which numbers the sides of the wires of @a broken take: one
	question for the step, showing one of its wires, if it can be one
	without a frozen number. The old wires must not be off.
	@return the answer; SplitWireNumbers::Keep when cancelled or when
	there is nothing to ask
*/
QetSettings::SplitWireNumbers askSplitNumbers(
	Diagram *diagram,
	const QString &symbol,
	const QList<BrokenConductor> &broken,
	const QList<Conductor *> &step,
	const QList<Conductor *> &conductors_handled)
{
	using Numbers = QetSettings::SplitWireNumbers;

	SplitWireNumbersDialog::Example example;
	example.symbol = symbol;
	{
		const WiresOff off(conductors_handled);
		const BrokenConductor *shown = nullptr;
		bool shown_frozen = false;
		for (const BrokenConductor &cut : broken)
		{
			if (splitNumber(cut).isEmpty())
				continue;
			const CutSides sides(cut);
			if (sides.first.frozen && sides.second.frozen)
				continue;
			++example.wires;
			const bool frozen = sides.first.frozen || sides.second.frozen;
			if (!shown || (shown_frozen && !frozen)) {
				shown = &cut;
				shown_frozen = frozen;
			}
		}
		if (!shown)
			return Numbers::Keep;

		const CutSides sides(*shown);
		example.number = splitNumber(*shown);
		example.horizontal = sides.horizontal;
			//The side still joined to other wires is proposed to keep
			//the number, the first one if both or neither are
		example.proposed = sides.second.joined && !sides.first.joined
				? Numbers::SecondKeeps : Numbers::FirstKeeps;
		for (Numbers numbers : {Numbers::FirstKeeps, Numbers::SecondKeeps,
					Numbers::BothNew})
		{
			const QList<Conductor *> wires = sides.toNumber(numbers);
			const QStringList next = ConductorAutoNumerotation::nextTexts(
				diagram, wires, step, conductors_handled);
			SplitWireNumbersDialog::Answer answer;
			answer.numbers = numbers;
			answer.possible = sides.allows(numbers);
			answer.first = next.value(wires.indexOf(sides.first.wire),
						  example.number);
			answer.second = next.value(wires.indexOf(sides.second.wire),
						   example.number);
			example.answers << answer;
		}
	}
	return SplitWireNumbersDialog::ask(example, diagram->views().value(0));
}

} // anonymous namespace

bool wirePassesBoth(const Conductor *wire, const QPointF &p1, const QPointF &p2)
{
	const QPointF a = wire->mapFromScene(p1);
	const QPointF b = wire->mapFromScene(p2);
	const QPainterPath path = wire->path();
	const auto point = [&path](int i) {return QPointF(path.elementAt(i));};
	for (int i = 0; i < path.elementCount() - 1; )
	{
			//The path of a straight wire has points in between
		const QPointF start = point(i);
		QPointF end = point(++i);
		while (i < path.elementCount() - 1)
		{
			const QPointF so_far = end - start;
			const QPointF next = point(i + 1) - end;
			if (qAbs(so_far.x() * next.y() - so_far.y() * next.x()) > 0.01
			    || QPointF::dotProduct(so_far, next) < 0)
				break;
			end = point(++i);
		}
		const QLineF stretch(start, end);
		if (distanceToSegment(a, stretch) < 5.0
		    && distanceToSegment(b, stretch) < 5.0)
			return true;
	}
	return false;
}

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
	QList<BrokenConductor> *broken,
	const QSet<Conductor *> *only)
{
	QSet<Terminal *> broken_endpoints;

	if (!diagram->project()->autoBreakConductor())
		return broken_endpoints;

	foreach (Terminal *t, element->terminals())
	{
		if (used_terminals.contains(t))
			continue;
			//A nozzle which has its pipe takes no other
		if (t->medium() == TerminalData::Pipe && !t->hasRoomForWire())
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
			if (only && !only->contains(c))
				continue;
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

				//A wire of another medium is left whole: an automatic
				//wire never joins two media
			if (!t->sameMediumAs(connect_to))
				continue;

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
			//Two pipes one nozzle has from an older file: this one takes one
		if (t->medium() == TerminalData::Pipe && matches.size() > 1)
			continue;

			//The terminal the far side of the cut goes to, sought first: when
			//only a terminal of another medium faces it, the wire is left
			//whole rather than cut with a loose end, as an automatic wire
			//never joins two media
		QPointF other_dock = best_other->dockConductor();
		Terminal *other_terminal = nullptr;
		bool other_medium_faces = false;
		qreal best_dist = std::numeric_limits<qreal>::max();
		foreach (Terminal *ot, element->terminals())
		{
			if (ot == t || used_terminals.contains(ot))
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
				//Nor does a nozzle which has its pipe already take the far side
			if (!best_other->sameMediumAs(ot)
				|| (ot->medium() == TerminalData::Pipe && !ot->hasRoomForWire())) {
				other_medium_faces = true;
				continue;
			}

			qreal dist = QLineF(ot_dock, other_dock).length();
			if (dist < best_dist) {
				best_dist = dist;
				other_terminal = ot;
			}
		}
		if (!other_terminal && other_medium_faces)
			continue;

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
			keepLineProperties(new_c, m.conductor);
			ConductorAutoNumerotation can(new_c, diagram, parent);
			can.numerate();
			if (diagram->freezeNewConductors() || diagram->project()->isFreezeNewConductors())
				new_c->setFreezeLabel(true);
			if (!first_side)
				first_side = new_c;

			broken_endpoints.insert(m.connect_to);
		}

		if (other_terminal) {
			Conductor *new_c2 = new Conductor(best_other, other_terminal);
			new AddGraphicsObjectCommand(new_c2, diagram, QPointF(), parent);
			new_c2->applySeparatedNodePropertiesIfEmpty();
			keepLineProperties(new_c2, matches.first().conductor);
			ConductorAutoNumerotation can2(new_c2, diagram, parent);
			can2.numerate();
			if (diagram->freezeNewConductors() || diagram->project()->isFreezeNewConductors())
				new_c2->setFreezeLabel(true);
				//Only a wire has a number to ask about
			if (broken && new_c2->medium() == TerminalData::Electrical)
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
		numbers = askSplitNumbers(diagram, symbol, broken, step,
					  conductors_handled);
	if (numbers == Numbers::Keep)
		return;

	const WiresOff off(conductors_handled);
	for (const BrokenConductor &cut : broken)
	{
			//The sides of an earlier cut may be these sides too
		if (splitNumber(cut).isEmpty())
			continue;
		const QList<Conductor *> sides = CutSides(cut).toNumber(numbers);
		for (Conductor *side : sides)
			ConductorAutoNumerotation(side, diagram, parent)
				.numerateAnew(step, conductors_handled);
	}
}

void breakDrawnConductor(Conductor *wire)
{
	Diagram *diagram = wire->diagram();
	if (!QetSettings::drawnWireCutBySymbols() || !diagram
	    || !diagram->project()->autoBreakConductor())
		return;

		//Two free terminals facing away from each other: the wire goes in
		//at one and out at the other
	const auto crossed = [wire](const Element *element) {
		QList<Terminal *> free;
		for (Terminal *t : element->terminals())
			if (t->conductors().isEmpty()
			    && t->canBeLinkedTo(wire->terminal1)
			    && t->canBeLinkedTo(wire->terminal2))
				free << t;
		for (int i = 0; i < free.size(); ++i)
			for (int j = i + 1; j < free.size(); ++j)
				if (Qet::isOpposed(free.at(i)->orientation(),
						   free.at(j)->orientation())
				    && wirePassesBoth(wire, free.at(i)->dockConductor(),
						      free.at(j)->dockConductor()))
					return true;
		return false;
	};
	QList<Element *> symbols;
	for (Element *element : diagram->elements())
		if (element != wire->terminal1->parentElement()
		    && element != wire->terminal2->parentElement()
		    && crossed(element))
			symbols << element;

	const QList<Conductor *> drawn_before = diagram->conductors();
	QSet<Conductor *> before(drawn_before.cbegin(), drawn_before.cend());
	before.remove(wire);
	for (Element *symbol : std::as_const(symbols))
	{
			//What is left of the wire after the symbols before this one
		const QList<Conductor *> now = diagram->conductors();
		const QSet<Conductor *> pieces =
			QSet<Conductor *>(now.cbegin(), now.cend()) - before;
		auto *undo = new QUndoCommand();
		QList<Conductor *> handled;
		QSet<Terminal *> used;
		QList<BrokenConductor> broken;
		autoBreakConductors(diagram, symbol, undo, handled, used,
				    &broken, &pieces);
		numberBrokenConductors(diagram, symbol->name(), broken, handled,
				       undo);
		diagram->undoStack().push(undo);
	}
}
