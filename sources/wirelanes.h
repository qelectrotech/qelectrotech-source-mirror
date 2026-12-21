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
#ifndef WIRELANES_H
#define WIRELANES_H

#include <QHash>
#include <QList>
#include <QPair>
#include <QPointF>
#include <QRectF>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

/**
	Wires of different potentials that run on top of each other, and the
	lanes that take them apart. Every wire finds its way on its own, so
	the wires between two rows of terminals share one line: which of them
	goes where cannot be read any more.

	Only an inner segment of a wire can go to another lane, the first and
	the last one are held by their terminal. Segments of one potential on
	one line, such as a bus from symbol to symbol, go together, and wires
	of one potential may run on top of each other. Two that leave the same
	terminal and run side by side, or on from it, are put on one lane.
*/
namespace WireLanes {

struct Wire {
		/// Corners from terminal to terminal, in scene coordinates
	QList<QPointF> points;
		/// Wires with the same number are of one potential
	int potential = 0;
		/// false: an obstacle, stays as it is
	bool movable = true;
};

struct Result {
		/// New points of the wires that change, by their index
	QHash<int, QList<QPointF>> moved;
		/// How many movable wires still run on top of another one
	int left = 0;
};

constexpr qreal tolerance = 0.5;

/// @p points without repeated ones and without those on a straight run
inline QList<QPointF> corners(const QList<QPointF> &points)
{
	QList<QPointF> result;
	const auto same = [](qreal a, qreal b) { return std::abs(a - b) < 0.05; };
	for (const QPointF &p : points) {
		if (!result.isEmpty() && same(result.last().x(), p.x()) && same(result.last().y(), p.y()))
			continue;
		if (result.size() > 1) {
			const QPointF a = result.at(result.size() - 2), b = result.last();
			if ((same(a.x(), b.x()) && same(b.x(), p.x())) || (same(a.y(), b.y()) && same(b.y(), p.y())))
				result.removeLast();
		}
		result << p;
	}
	return result;
}

inline bool isOrthogonal(const QList<QPointF> &points)
{
	for (int i = 1; i < points.size(); ++i)
		if (std::abs(points.at(i).x() - points.at(i - 1).x()) > 0.05
			&& std::abs(points.at(i).y() - points.at(i - 1).y()) > 0.05)
			return false;
	return true;
}

/// @p points with the piece of @p length at each terminal as a segment of
/// its own, as in a path the wire finds itself: its handles are in between
inline QList<QPointF> withStubs(QList<QPointF> points, qreal length)
{
	const auto stub = [length](const QPointF &from, const QPointF &to) {
		const QPointF d = to - from;
		return from + d * (length / d.manhattanLength());
	};
	const auto isLong = [length](const QPointF &from, const QPointF &to) {
		return (to - from).manhattanLength() > length + 1;
	};
	if (points.size() < 2)
		return points;
	if (isLong(points.at(0), points.at(1)))
		points.insert(1, stub(points.at(0), points.at(1)));
	const int n = points.size();
	if (isLong(points.at(n - 1), points.at(n - 2)))
		points.insert(n - 1, stub(points.at(n - 1), points.at(n - 2)));
	return points;
}

/// A segment as a line across (coordinate @c at) from @c low to @c high
struct Run {
	bool horizontal;
	qreal at, low, high;
};

inline Run run(const QList<QPointF> &points, int segment)
{
	const QPointF a = points.at(segment), b = points.at(segment + 1);
	if (std::abs(a.y() - b.y()) <= std::abs(a.x() - b.x()))
		return {true, a.y(), std::min(a.x(), b.x()), std::max(a.x(), b.x())};
	return {false, a.x(), std::min(a.y(), b.y()), std::max(a.y(), b.y())};
}

/// Do they lie on each other, or meet end to end so that they look like one?
inline bool onTop(const Run &a, const Run &b)
{
	return a.horizontal == b.horizontal && std::abs(a.at - b.at) < 1
		&& std::min(a.high, b.high) - std::max(a.low, b.low) > -tolerance;
}

class Separation
{
	public:
		Separation(const QList<Wire> &wires, const QList<QRectF> &symbols,
				   const QRectF &area, qreal step, qreal grid_x, qreal grid_y) :
			m_wires(wires), m_symbols(symbols), m_area(area), m_step(step),
			m_grid_x(grid_x > 0 ? grid_x : step), m_grid_y(grid_y > 0 ? grid_y : step)
		{
			for (Wire &wire : m_wires) {
				wire.points = corners(wire.points);
				wire.movable = wire.movable && isOrthogonal(wire.points);
			}
			m_original = m_wires;
		}

		Result result()
		{
				//Moving a segment makes its neighbours longer or shorter, so
				//a new look is needed until nothing more changes.
			for (int round = 0; round < 4 && improve(); ++round) {}

			Result result;
			for (int w = 0; w < m_wires.size(); ++w) {
				if (!m_wires.at(w).movable)
					continue;
				if (m_wires.at(w).points != m_original.at(w).points)
					result.moved.insert(w, withStubs(m_wires.at(w).points, m_step));
				for (int s = 0; s + 1 < m_wires.at(w).points.size(); ++s)
					if (isCovered(w, s)) {
						++result.left;
						break;
					}
			}
			return result;
		}

	private:
		using Segment = QPair<int, int>;	//wire, segment

			//Segments of one potential on one line: they share their lane
		struct Unit {
			QList<Segment> segments;
			bool horizontal = true;
			qreal base = 0, at = 0, low = 0, high = 0;
				/// It runs on a wire of another potential
			bool covered = false;
		};

		Run runOf(const Segment &s) const { return run(m_wires.at(s.first).points, s.second); }

		bool isCovered(int wire, int segment) const
		{
			const Run mine = run(m_wires.at(wire).points, segment);
			for (int o = 0; o < m_wires.size(); ++o) {
				if (m_wires.at(o).potential == m_wires.at(wire).potential)
					continue;
				for (int s = 0; s + 1 < m_wires.at(o).points.size(); ++s)
					if (onTop(mine, run(m_wires.at(o).points, s)))
						return true;
			}
			return false;
		}

		bool isInner(int wire, int segment) const
		{
			return segment > 0 && segment + 2 < m_wires.at(wire).points.size();
		}

			//Of one potential, and from the same terminal
		bool isKin(int wire, int other) const
		{
			const QList<QPointF> &a = m_wires.at(wire).points, &b = m_wires.at(other).points;
			const auto same = [](const QPointF &p, const QPointF &q) {
				return (p - q).manhattanLength() < tolerance;
			};
			return wire != other && m_wires.at(wire).potential == m_wires.at(other).potential
				&& !a.isEmpty() && !b.isEmpty()
				&& (same(a.first(), b.first()) || same(a.first(), b.last())
					|| same(a.last(), b.first()) || same(a.last(), b.last()));
		}

			//Side by side, or one going on where the other one ends
		static bool sideBySide(const Run &a, const Run &b)
		{
			return a.horizontal == b.horizontal
				&& std::min(a.high, b.high) - std::max(a.low, b.low) > -tolerance;
		}

			//The lanes of the wires segment could share one with
		QList<qreal> kinLanes(const Segment &segment) const
		{
			QList<qreal> lanes;
			const Run mine = runOf(segment);
			for (int o = 0; o < m_wires.size(); ++o)
				if (isKin(segment.first, o))
					for (int k = 1; k + 2 < m_wires.at(o).points.size(); ++k) {
						const Run its = run(m_wires.at(o).points, k);
						if (!m_waiting.contains(Segment(o, k)) && sideBySide(mine, its))
							lanes << its.at;
					}
			return lanes;
		}

		bool hasKinLane(const Unit &unit, bool elsewhere) const
		{
			QSet<int> members;
			for (const Segment &s : unit.segments)
				members << s.first;
			for (const Segment &s : unit.segments)
				for (int o = 0; o < m_wires.size(); ++o)
					if (isKin(s.first, o) && (elsewhere || !members.contains(o)))
						for (int k = 1; k + 2 < m_wires.at(o).points.size(); ++k) {
							const Run its = run(m_wires.at(o).points, k);
							if (!m_waiting.contains(Segment(o, k)) && sideBySide(runOf(s), its)
								&& (std::abs(its.at - unit.at) >= 1) == elsewhere)
								return true;
						}
			return false;
		}

		QList<Unit> conflicts() const
		{
			QList<Segment> segments;
			for (int w = 0; w < m_wires.size(); ++w)
				if (m_wires.at(w).movable)
					for (int s = 1; s + 2 < m_wires.at(w).points.size(); ++s)
						segments << Segment(w, s);

			QList<Unit> units;
			while (!segments.isEmpty()) {
				Unit unit;
				unit.segments << segments.takeFirst();
				for (int i = 0; i < unit.segments.size(); ++i) {
					const Segment member = unit.segments.at(i);
					for (int k = segments.size() - 1; k >= 0; --k)
						if (m_wires.at(segments.at(k).first).potential == m_wires.at(member.first).potential
							&& onTop(runOf(segments.at(k)), runOf(member)))
							unit.segments << segments.takeAt(k);
				}
				const Run first = runOf(unit.segments.first());
				unit.horizontal = first.horizontal;
				unit.base = unit.at = first.at;
				unit.low = first.low;
				unit.high = first.high;
				for (const Segment &s : std::as_const(unit.segments)) {
					unit.low = std::min(unit.low, runOf(s).low);
					unit.high = std::max(unit.high, runOf(s).high);
					unit.covered = unit.covered || isCovered(s.first, s.second);
				}
				if (unit.covered || hasKinLane(unit, true))
					units << unit;
			}
				//First those with a lane already, the longest goes to the
				//others. Then, with nothing else to choose by, the rightmost
				//(lowest) one stays nearest to the terminals
			std::stable_sort(units.begin(), units.end(), [](const Unit &a, const Unit &b) {
				if (a.covered != b.covered)
					return b.covered;
				if (!a.covered)
					return a.high - a.low > b.high - b.low;
				return a.low > b.low;
			});
			return units;
		}

		void put(Unit &unit, qreal at)
		{
			unit.at = at;
			for (const Segment &s : std::as_const(unit.segments))
				for (int p : {s.second, s.second + 1}) {
					QPointF &point = m_wires[s.first].points[p];
					unit.horizontal ? point.setY(at) : point.setX(at);
				}
		}

			//The neighbours keep their direction, and the wire a visible
			//piece at each terminal
		bool isValid(const Unit &unit) const
		{
			for (const Segment &s : unit.segments)
				for (int n : {s.second - 1, s.second + 1}) {
					const auto length = [&](const QList<Wire> &wires) {
						const QPointF d = wires.at(s.first).points.at(n + 1) - wires.at(s.first).points.at(n);
						return unit.horizontal ? d.y() : d.x();
					};
					const qreal before = length(m_original), now = length(m_wires);
					if (before * now <= 0 || std::abs(now) < std::min(std::abs(before), m_step) - 0.01)
						return false;
				}
			return true;
		}

		static qreal distanceCost(const Unit &unit, qreal at) { return 0.1 * std::abs(at - unit.base); }

		qreal gridOf(const Unit &unit) const { return unit.horizontal ? m_grid_y : m_grid_x; }

		static bool isOn(qreal grid, qreal at) { return std::abs(at - std::round(at / grid) * grid) < 0.01; }

			//Two wires of one potential side by side instead of on one lane
		qreal doubled(int wire, int segment, const Run &mine) const
		{
			if (!isInner(wire, segment))
				return 0;
			qreal sum = 0;
			for (int o = 0; o < m_wires.size(); ++o)
				if (isKin(wire, o))
					for (int k = 1; k + 2 < m_wires.at(o).points.size(); ++k) {
						const Run its = run(m_wires.at(o).points, k);
						if (!isWaiting(o, k) && sideBySide(mine, its) && std::abs(mine.at - its.at) >= 1)
							sum += 150;
					}
			return sum;
		}

			//Neither a segment without a lane yet nor the ones it ends
		bool isWaiting(int wire, int segment) const
		{
			return !m_waiting.isEmpty()
				&& (m_waiting.contains(Segment(wire, segment)) || m_waiting.contains(Segment(wire, segment - 1))
					|| m_waiting.contains(Segment(wire, segment + 1)));
		}

		static QRectF bounds(const QList<QPointF> &points)
		{
			qreal left = points.first().x(), right = left, top = points.first().y(), bottom = top;
			for (const QPointF &p : points) {
				left = std::min(left, p.x());
				right = std::max(right, p.x());
				top = std::min(top, p.y());
				bottom = std::max(bottom, p.y());
			}
			return QRectF(QPointF(left, top), QPointF(right, bottom));
		}

			//What speaks against the wires of unit as they are now; as soon
			//as it is more than limit, how much more does not matter
		qreal cost(const Unit &unit, qreal limit = std::numeric_limits<qreal>::max()) const
		{
				//To the lane of its own potential no way is too far
			qreal sum = hasKinLane(unit, false) ? 0 : distanceCost(unit, unit.at);
			if (!isOn(gridOf(unit), unit.at))
				sum += 50;
			QSet<int> members;
			for (const Segment &s : unit.segments)
				members << s.first;
			for (int w : std::as_const(members)) {
				const QList<QPointF> &mine = m_wires.at(w).points;
				const int last = mine.size() - 2;
				const QRectF near = bounds(mine).adjusted(-m_step, -m_step, m_step, m_step);
				QList<int> others;
				for (int o = 0; o < m_wires.size(); ++o)
					if (m_wires.at(o).potential != m_wires.at(w).potential && m_wires.at(o).points.size() > 1
						&& near.intersects(bounds(m_wires.at(o).points).adjusted(-1, -1, 1, 1)))
						others << o;
				for (int i = 0; i <= last; ++i) {
					if (sum > limit)
						return sum;
					if (isWaiting(w, i))
						continue;
					const Run a = run(mine, i);
					sum += doubled(w, i, a);
					for (int o : std::as_const(others))
						for (int k = 0; k + 1 < m_wires.at(o).points.size(); ++k)
							if (!isWaiting(o, k))
								sum += against(a, run(m_wires.at(o).points, k));
					const QRectF box = a.horizontal ? QRectF(a.low, a.at, a.high - a.low, 0.01)
													: QRectF(a.at, a.low, 0.01, a.high - a.low);
					if (!m_area.isNull() && !m_area.contains(box))
						sum += 500;
					for (const QRectF &symbol : m_symbols) {
							//Its own symbol, where it ends
						if ((i == 0 && symbol.contains(mine.first())) || (i == last && symbol.contains(mine.last())))
							continue;
						if (symbol.adjusted(2, 2, -2, -2).intersects(box))
							sum += 200;
					}
				}
			}
			return sum;
		}

		qreal against(const Run &a, const Run &b) const
		{
			if (a.horizontal == b.horizontal) {
				if (onTop(a, b))
					return 1000;
				const bool beside = std::min(a.high, b.high) - std::max(a.low, b.low) > tolerance;
				return beside && std::abs(a.at - b.at) < m_step - 0.01 ? 100 : 0;
			}
			if (b.at < a.low - tolerance || b.at > a.high + tolerance
				|| a.at < b.low - tolerance || a.at > b.high + tolerance)
				return 0;
				//A corner or an end on the other wire looks like a junction
			const auto atEnd = [](const Run &r, qreal at) {
				return std::abs(at - r.low) <= tolerance || std::abs(at - r.high) <= tolerance;
			};
			return atEnd(a, b.at) || atEnd(b, a.at) ? 300 : 10;
		}

		bool place(Unit &unit)
		{
			const qreal from = unit.at;
			qreal best_at = from, best = cost(unit);
			const auto attempt = [&](qreal at) {
				put(unit, at);
				if (!isValid(unit))
					return;
				const qreal c = cost(unit, best);
				if (c < best - 0.001) {
					best = c;
					best_at = at;
				}
			};
			QList<qreal> lanes;
			for (const Segment &s : std::as_const(unit.segments))
				lanes << kinLanes(s);
			for (qreal at : std::as_const(lanes))
				attempt(at);
				//On the grid, from near to far, until the distance alone
				//costs more. A grid finer than half a step only makes more
				//of the same places.
			const qreal grid = gridOf(unit);
			const qreal by = grid >= m_step / 2 ? grid : grid * std::ceil(m_step / grid);
			const qreal middle = std::round(unit.base / by) * by;
			for (int k = 0; k * by <= 20 * m_step && distanceCost(unit, unit.base + (k - 1) * by) < best; ++k)
				for (int side : {-1, 1})
					attempt(middle + side * k * by);
			put(unit, best_at);
			return best_at != from;
		}

		bool swap(Unit &a, Unit &b)
		{
			if (a.horizontal != b.horizontal || a.at == b.at
				|| std::min(a.high, b.high) < std::max(a.low, b.low))
				return false;
			const qreal at_a = a.at, at_b = b.at, before = cost(a) + cost(b);
			if (before < 0.001)
				return false;
			put(a, at_b);
			put(b, at_a);
			if (isValid(a) && isValid(b) && cost(a, before) + cost(b, before) < before - 0.001)
				return true;
			put(a, at_a);
			put(b, at_b);
			return false;
		}

		bool improve()
		{
			QList<Unit> units = conflicts();
			if (units.isEmpty())
				return false;

			const QList<Wire> start = m_wires;
				//One after the other, as if those still to come were not there
			for (const Unit &unit : std::as_const(units))
				if (unit.covered)
					for (const Segment &s : unit.segments)
						m_waiting << s;
			for (Unit &unit : units) {
				for (const Segment &s : std::as_const(unit.segments))
					m_waiting.remove(s);
				place(unit);
			}
				//Then each against all the others
			bool changed = true;
			for (int pass = 0; pass < 10 && changed; ++pass) {
				changed = false;
				for (int i = 0; i < units.size(); ++i) {
					changed = place(units[i]) || changed;
					for (int k = i + 1; k < units.size(); ++k)
						changed = swap(units[i], units[k]) || changed;
				}
			}
			for (int w = 0; w < m_wires.size(); ++w)
				if (m_wires.at(w).points != start.at(w).points)
					return true;
			return false;
		}

		QList<Wire> m_wires, m_original;
		QList<QRectF> m_symbols;
		QRectF m_area;
		qreal m_step, m_grid_x, m_grid_y;
		QSet<Segment> m_waiting;
};

/**
	Give the movable ones of @p wires lanes of their own, @p step apart,
	where they run on top of a wire of another potential: near where they
	were, on the grid (@p step if none is given), with few crossings,
	clear of @p symbols and inside @p area. Wires of one potential from
	one terminal share their lane. All others keep their way.
*/
inline Result separate(const QList<Wire> &wires, const QList<QRectF> &symbols,
					   const QRectF &area, qreal step, qreal grid_x = 0, qreal grid_y = 0)
{
	return Separation(wires, symbols, area, step, grid_x, grid_y).result();
}

} // namespace WireLanes

#endif // WIRELANES_H
