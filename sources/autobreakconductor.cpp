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
#include <QHash>
#include <QMap>
#include <QSharedPointer>
#include <algorithm>
#include <cmath>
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

	/// Whether @p terminal looks the way @p direction goes
bool facesAway(const Terminal *terminal, const QPointF &direction)
{
	switch (terminal->orientation()) {
		case Qet::North: return direction.y() <= 0;
		case Qet::South: return direction.y() >= 0;
		case Qet::East:  return direction.x() >= 0;
		case Qet::West:  return direction.x() <= 0;
	}
	return false;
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
	@param shown_cut : if given, receives the wire the question shows
	@return the answer; SplitWireNumbers::Keep when cancelled or when
	there is nothing to ask
*/
QetSettings::SplitWireNumbers askSplitNumbers(
	Diagram *diagram,
	const QString &symbol,
	const QList<BrokenConductor> &broken,
	const QList<Conductor *> &step,
	const QList<Conductor *> &conductors_handled,
	BrokenConductor *shown_cut = nullptr)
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
		if (shown_cut)
			*shown_cut = *shown;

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
	QList<BrokenConductor> *broken)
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

/**
	@brief placeOnWire
	@return how far along @a wire, from its start, the point @a p of the
	folio lies
*/
static qreal placeOnWire(const Conductor *wire, const QPointF &p)
{
	const QPointF point = wire->mapFromScene(p);
	const QPainterPath path = wire->path();
	qreal place = 0, before = 0;
	qreal nearest = std::numeric_limits<qreal>::max();
	for (int i = 0; i < path.elementCount() - 1; ++i)
	{
		const QLineF segment(QPointF(path.elementAt(i)),
				     QPointF(path.elementAt(i + 1)));
		const qreal away = distanceToSegment(point, segment);
		if (away < nearest) {
			nearest = away;
			const qreal along = QLineF(segment.p1(), point).length();
			place = before + qMin(segment.length(),
				std::sqrt(qMax(0.0, along * along - away * away)));
		}
		before += segment.length();
	}
	return place;
}

namespace {

/**
	@brief The Crossing struct
	A symbol a drawn wire runs over: the wire goes in at one terminal and
	out at the other.
*/
struct Crossing
{
	Terminal *in = nullptr;
	Terminal *out = nullptr;
	qreal from = 0;
	qreal to = 0;
};

/**
	@brief crossings
	@return where @a wire runs straight over two terminals of a symbol that
	face away from each other and have no wire yet, in the order of the wire
*/
QList<Crossing> crossings(const Conductor *wire, const Diagram *diagram)
{
	QList<Crossing> found;
	for (Element *element : diagram->elements())
	{
		if (element == wire->terminal1->parentElement()
		    || element == wire->terminal2->parentElement()
		    || element->isPairRepresentation())
			continue;
			//The wire is replaced: its two ends need no more room for it
		QList<Terminal *> free;
		for (Terminal *t : element->terminals())
			if (t->conductors().isEmpty()
			    && t->sameMediumAs(wire->terminal1))
				free << t;
		for (int i = 0; i < free.size(); ++i)
			for (int j = i + 1; j < free.size(); ++j)
			{
				Crossing c;
				c.in = free.at(i);
				c.out = free.at(j);
				const QPointF p1 = c.in->dockConductor();
				const QPointF p2 = c.out->dockConductor();
				if (!Qet::isOpposed(c.in->orientation(),
						    c.out->orientation())
				    || !facesAway(c.in, p1 - p2)
				    || !wirePassesBoth(wire, p1, p2))
					continue;
				c.from = placeOnWire(wire, p1);
				c.to = placeOnWire(wire, p2);
				if (c.from > c.to) {
					qSwap(c.in, c.out);
					qSwap(c.from, c.to);
				}
				found << c;
			}
	}

		//The nearest pairs first: no terminal twice, no symbol in another
	std::stable_sort(found.begin(), found.end(),
			 [](const Crossing &a, const Crossing &b) {
		return a.to - a.from < b.to - b.from;
	});
	QList<Crossing> taken;
	for (const Crossing &c : std::as_const(found))
		if (std::none_of(taken.cbegin(), taken.cend(),
				 [&c](const Crossing &other) {
			return c.in == other.in || c.in == other.out
				|| c.out == other.in || c.out == other.out
				|| (c.from < other.to && other.from < c.to);
		}))
			taken << c;
	std::sort(taken.begin(), taken.end(),
		  [](const Crossing &a, const Crossing &b) {return a.from < b.from;});
	return taken;
}

/**
	@brief The WirePart struct
	The pieces of a drawn wire that are on one potential
*/
struct WirePart
{
	QList<Conductor *> pieces;
		/// On wires that were there before, and one of them is frozen
	bool joined = false;
	bool frozen = false;
		/// Has its number, and the part it took it from: itself if it did
		/// not take it from one beside it
	bool numbered = false;
	int source = -1;
};

	/// Give @a piece what the wire @a other beside it has
void takeProperties(Conductor *piece, const Conductor *other)
{
	ConductorProperties properties = other->properties().withoutBlock();
		//Nor the section a cable gives its core: the new wire is no core
	properties.dropCableSection();
	piece->replaceSequenceNum(other->sequenceNum());
	piece->setProperties(properties);
}

} // anonymous namespace

bool drawThroughSymbols(Conductor *wire, Diagram *diagram)
{
	if (!QetSettings::drawnWireCutBySymbols()
	    || !diagram->project()->autoBreakConductor())
		return false;
	const QList<Crossing> symbols = crossings(wire, diagram);
	if (symbols.isEmpty())
		return false;

	QList<Terminal *> ends {wire->terminal1};
	for (const Crossing &c : symbols)
		ends << c.in << c.out;
	ends << wire->terminal2;
	delete wire;
		//The first side of a cut is the top or the left one, whichever way
		//the wire is drawn
	const QPointF across = ends.last()->dockConductor()
			- ends.first()->dockConductor();
	if ((qAbs(across.x()) > qAbs(across.y()) ? across.x() : across.y()) < 0)
		std::reverse(ends.begin(), ends.end());

	auto *undo = new QUndoCommand();
	QList<Conductor *> pieces;
	for (int i = 0; i < ends.size(); i += 2)
	{
		pieces << new Conductor(ends.at(i), ends.at(i + 1));
		auto *add = new AddGraphicsObjectCommand(
			pieces.last(), diagram, QPointF(), undo);
		if (undo->text().isEmpty())
			undo->setText(add->text());
	}

		//The potentials of the pieces, in the order of the wire. A symbol
		//that carries the potential on leaves its two sides in one
	QList<WirePart> parts;
	QHash<Conductor *, int> part_of;
	for (Conductor *piece : std::as_const(pieces))
	{
		if (part_of.contains(piece))
			continue;
		WirePart part;
		const QSet<Conductor *> potential =
			piece->relatedPotentialConductors() + QSet<Conductor *> {piece};
		for (Conductor *c : std::as_const(pieces))
			if (potential.contains(c)) {
				part.pieces << c;
				part_of.insert(c, int(parts.size()));
			}
		for (const Conductor *c : potential)
			if (!pieces.contains(c)) {
				part.joined = true;
				part.frozen = part.frozen || c->isFreezeLabel();
			}
		parts << part;
	}

		//A piece on a potential that is there already takes its number.
		//The pieces without a number yet are off meanwhile: they would
		//count as wires that say something else
	QSet<Conductor *> waiting;
	for (const WirePart &part : std::as_const(parts))
		if (part.joined)
			waiting += QSet<Conductor *>(part.pieces.cbegin(),
						     part.pieces.cend());
	{
		QHash<Conductor *, QSharedPointer<WiresOff>> off;
		for (Conductor *piece : std::as_const(pieces))
			off.insert(piece, QSharedPointer<WiresOff>::create(
					   QList<Conductor *> {piece}));
		for (bool more = true; more; )
		{
			more = false;
			for (Conductor *piece : std::as_const(pieces))
			{
				if (!waiting.contains(piece))
					continue;
				off.remove(piece);
				if (piece->relatedPotentialConductors().isEmpty()) {
					off.insert(piece, QSharedPointer<WiresOff>::create(
							   QList<Conductor *> {piece}));
					continue;
				}
				const int known = undo->childCount();
				ConductorAutoNumerotation(piece, diagram, undo).numerate();
					//A number the user chose between two is in the step
					//only: the pieces after this one read it on the wires
				for (int i = known; i < undo->childCount(); ++i)
					const_cast<QUndoCommand *>(undo->child(i))->redo();
				waiting.remove(piece);
				parts[part_of.value(piece)].numbered = true;
				more = true;
			}
		}
	}

		//What a function separated terminal lets through says more than
		//the piece beside it. It goes on from part to part: one that got
		//nothing that way says nothing to the others
	QSet<const WirePart *> says;
	for (const WirePart &part : std::as_const(parts))
		if (part.numbered)
			says << &part;
	const auto ask = [&parts, &says](const WirePart &part) {
		QList<Conductor *> silent;
		for (const WirePart &other : std::as_const(parts))
			if (&other != &part && !says.contains(&other))
				silent << other.pieces;
		Conductor *first = part.pieces.first();
		const WiresOff off(silent);
		ConductorProperties properties = first->properties();
		first->applySeparatedNodeProperties(properties);
		first->setProperties(properties);
			//Wires there that say nothing special are an answer too:
			//what no wire has is replaced then
		ConductorProperties probe;
		probe.m_tension_protocol = QStringLiteral("\u0001");
		probe.color = QColor(1, 2, 3);
		probe.cond_size = -1;
		const ConductorProperties nothing = probe;
		first->applySeparatedNodeProperties(probe);
		return probe != nothing;
	};
	const auto sameInPart = [](const WirePart &part) {
		for (Conductor *piece : part.pieces.mid(1))
			takeProperties(piece, part.pieces.first());
	};
	for (bool more = true; more; )
	{
		more = false;
		for (const WirePart &part : std::as_const(parts))
			if (!says.contains(&part) && ask(part)) {
				sameInPart(part);
				says << &part;
				more = true;
			}
	}
		//A wire on no potential yet
	if (std::none_of(parts.cbegin(), parts.cend(),
			 [](const WirePart &part) {return part.numbered;}))
	{
		WirePart &part = parts.first();
		part.numbered = true;
		{
			const WiresOff off(pieces.mid(1));
			part.pieces.first()->applyNextPotentialType();
			ConductorAutoNumerotation(part.pieces.first(), diagram,
						  undo).numerate();
		}
		sameInPart(part);
	}

		//The others take the number of the piece beside them, as the sides
		//of a wire that is cut: the setting says whether they keep it
	for (int i = 0; i < parts.size(); ++i)
		if (parts.at(i).numbered)
			parts[i].source = i;
	QList<BrokenConductor> broken;
	const auto take = [&](int i, int beside) {
		WirePart &part = parts[part_of.value(pieces.at(i))];
		const WirePart &other = parts.at(part_of.value(pieces.at(beside)));
		if (part.numbered || !other.numbered)
			return;
		part.source = other.source;
		takeProperties(part.pieces.first(), pieces.at(beside));
		if (says.contains(&part))
			ask(part);
		part.numbered = true;
		sameInPart(part);
		if (pieces.at(i)->medium() == TerminalData::Electrical)
			broken << BrokenConductor {pieces.at(qMin(i, beside)),
						   pieces.at(qMax(i, beside))};
	};
	for (int i = 1; i < pieces.size(); ++i)
		take(i, i - 1);
	for (int i = int(pieces.size()) - 2; i >= 0; --i)
		take(i, i + 1);

	using Numbers = QetSettings::SplitWireNumbers;
	Numbers numbers = QetSettings::splitWireNumbers();
	const bool asked = numbers == Numbers::Ask;
	BrokenConductor shown {nullptr, nullptr};
	if (broken.isEmpty() || !ConductorAutoNumerotation::isActive(diagram))
		numbers = Numbers::Keep;
	else if (asked)
		numbers = askSplitNumbers(diagram,
					  symbols.first().in->parentElement()->name(),
					  broken, pieces, {}, &shown);
		//The answer is about the two sides the question showed
	int shown_first = -1, shown_second = -1;
	if (shown.side_1 && shown.side_2) {
		const CutSides sides(shown);
		shown_first = part_of.value(sides.first.wire);
		shown_second = part_of.value(sides.second.wire);
	}
		//The circuit of that cut comes first, and the sides the question
		//showed first in it: they get the next numbers, as it said
	QList<int> sources;
	for (int i = 0; i < parts.size(); ++i)
		sources << i;
	if (shown_first >= 0)
		sources.move(parts.at(shown_first).source, 0);
	for (int source : std::as_const(sources))
	{
		QList<int> same;
		for (int i = 0; i < parts.size(); ++i)
			if (parts.at(i).source == source)
				same << i;
			//Nothing was cut off this one
		if (numbers == Numbers::Keep || same.size() < 2)
			continue;
			//Wires that were there keep their number, unless the user
			//has just said something else about them
		const bool second = numbers == Numbers::SecondKeeps;
		int keeps = second ? same.last() : same.first();
		if (parts.at(source).frozen
		    || (parts.at(source).joined && !same.contains(shown_first)))
			keeps = source;
		else if (asked)
			keeps = numbers == Numbers::BothNew
				? -1 : second ? shown_second : shown_first;
		for (int i : {shown_second, shown_first})
			if (same.removeOne(i))
				same.prepend(i);
		for (int i : std::as_const(same))
			if (i != keeps)
				ConductorAutoNumerotation(
					parts.at(i).pieces.first(), diagram, undo)
						.numerateAnew(pieces, {});
	}
	if (diagram->freezeNewConductors() || diagram->project()->isFreezeNewConductors())
		for (Conductor *piece : std::as_const(pieces))
			piece->setFreezeLabel(true);
	diagram->undoStack().push(undo);
	return true;
}
