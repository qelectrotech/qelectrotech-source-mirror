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
#include "wireroute.h"

#include <algorithm>

namespace {
		/// Two coordinates nearer than this are the same
	constexpr qreal same = 0.01;
		/// How far a wire leaves a symbol before a corner put in for it
	constexpr qreal stub = 10;

	bool equal(qreal a, qreal b) { return qAbs(a - b) < same; }

		/// The coordinate along the first line of a route, and across it
	qreal along(const QPointF &p, bool horizontal) { return horizontal ? p.x() : p.y(); }
	qreal across(const QPointF &p, bool horizontal) { return horizontal ? p.y() : p.x(); }
	void setAlong(QPointF &p, bool horizontal, qreal value)
	{
		if (horizontal) p.setX(value); else p.setY(value);
	}
	void setAcross(QPointF &p, bool horizontal, qreal value) { setAlong(p, !horizontal, value); }

	/**
		The straight line a route starts with, seen from its first point:
		from there to the corner, or to its last point
	*/
	struct Run {
		bool horizontal = true;
		int corner = 0;       ///< index of the corner, the last point if none
		qreal way = 1;        ///< 1 to the right or down, -1 to the left or up
		bool faced = false;   ///< the terminal faces that way
	};

	Run runOf(const QList<QPointF> &route, Qet::Orientation orientation)
	{
		Run run;
		int i = 1;
		while (i < route.size() && equal(route.at(i).x(), route.at(0).x())
			   && equal(route.at(i).y(), route.at(0).y()))
			++i;
		if (i >= route.size()) return run;
		run.horizontal = qAbs(route.at(i).x() - route.at(0).x())
				>= qAbs(route.at(i).y() - route.at(0).y());
		run.corner = i;
		while (run.corner + 1 < route.size()
			   && equal(across(route.at(run.corner + 1), run.horizontal),
						across(route.at(run.corner), run.horizontal)))
			++run.corner;
		run.way = along(route.at(i), run.horizontal) < along(route.at(0), run.horizontal) ? -1 : 1;
		run.faced = orientation == (run.horizontal ? (run.way > 0 ? Qet::East : Qet::West)
												   : (run.way > 0 ? Qet::South : Qet::North));
		return run;
	}

		/// Whether the line of @p run now goes back over its own terminal
	bool folds(const QList<QPointF> &points, const Run &run)
	{
		return run.faced
				&& run.way * (along(points.at(run.corner), run.horizontal)
							  - along(points.at(run.corner - 1), run.horizontal)) < -same;
	}

		/// The points between the end and @p place on its line do not go past
		/// it, unless the end itself does
	void stopAt(QList<QPointF> &points, const Run &run, qreal place)
	{
		if (run.way * (place - along(points.first(), run.horizontal)) < -same) return;
		for (int i = 1 ; i < run.corner ; ++i)
			if (run.way * (place - along(points.at(i), run.horizontal)) < 0)
				setAlong(points[i], run.horizontal, place);
	}

		/// A point that came to lie on the next one is left out
	QList<QPointF> withoutDoubles(const QList<QPointF> &points)
	{
		QList<QPointF> kept;
		for (const QPointF &point : points)
			if (kept.isEmpty() || !equal(point.x(), kept.last().x())
				|| !equal(point.y(), kept.last().y()))
				kept << point;
		return kept;
	}

		/// The first end moved by @p moved: its line goes along, and its
		/// corner slides on the line after it
	void moveFirstEnd(QList<QPointF> &points, const Run &run, const QPointF &moved)
	{
		for (int i = 0 ; i < run.corner ; ++i) points[i] += moved;
		QPointF &corner = points[run.corner];
		setAcross(corner, run.horizontal,
				  across(corner, run.horizontal) + across(moved, run.horizontal));
	}

		/// The end came past its corner: the line after the corner is pushed
		/// ahead of it, unless the other end pushed it further already.
		/// False if that line ends in the other terminal
	bool pushCorner(QList<QPointF> &points, const QList<QPointF> &route, const Run &run)
	{
		const qreal line = along(route.at(run.corner), run.horizontal);
		int last = run.corner;
		while (last + 1 < route.size() && equal(along(route.at(last + 1), run.horizontal), line))
			++last;
		if (last == route.size() - 1) return false;
		const qreal ahead = along(points.at(run.corner - 1), run.horizontal)
				+ (run.corner == 1 ? run.way * stub : 0);
		if (run.way * (ahead - along(points.at(run.corner), run.horizontal)) > 0)
			for (int i = run.corner ; i <= last ; ++i)
				setAlong(points[i], run.horizontal, ahead);
		return true;
	}

		/// The points on a line of @p route stay between its two corners
		/// where these are now, and in their order from one to the other
	void keepBetween(QList<QPointF> &points, const QList<QPointF> &route)
	{
		for (int from = 0 ; from < route.size() ; ) {
			const Run run = runOf(route.mid(from), Qet::North);
			if (!run.corner) return;
			const int to = from + run.corner;
			const qreal a = along(points.at(from), run.horizontal);
			const qreal b = along(points.at(to), run.horizontal);
			QList<qreal> places;
			for (int i = from + 1 ; i < to ; ++i)
				places << qBound(std::min(a, b), along(points.at(i), run.horizontal), std::max(a, b));
			std::sort(places.begin(), places.end());
			if (a > b) std::reverse(places.begin(), places.end());
			for (int i = from + 1 ; i < to ; ++i)
				setAlong(points[i], run.horizontal, places.at(i - from - 1));
			from = to;
		}
	}

		/// The first point where @p points goes back over the line it came
		/// by, 0 if there is none
	int turnsBack(const QList<QPointF> &points)
	{
		for (int i = 1 ; i + 1 < points.size() ; ++i) {
			const QPointF in = points.at(i) - points.at(i - 1);
			const QPointF out = points.at(i + 1) - points.at(i);
			if ((equal(in.x(), 0) && equal(out.x(), 0) && in.y() * out.y() < 0)
				|| (equal(in.y(), 0) && equal(out.y(), 0) && in.x() * out.x() < 0))
				return i;
		}
		return 0;
	}

		/// @p points with no point twice in a row and no line which goes
		/// back over the one before it
	QList<QPointF> withoutTails(const QList<QPointF> &points)
	{
		QList<QPointF> kept = withoutDoubles(points);
		while (const int tail = turnsBack(kept)) {
			kept.removeAt(tail);
			kept = withoutDoubles(kept);
		}
		return kept;
	}

	QList<QPointF> reversed(QList<QPointF> points)
	{
		std::reverse(points.begin(), points.end());
		return points;
	}

		/// A straight wire: it stays straight if it can, else it gets its
		/// two corners next to the first end
	QList<QPointF> followStraight(const QList<QPointF> &route, const Run &run,
								  const QPointF &moved1, const QPointF &moved2)
	{
		const QPointF first = route.first() + moved1;
		const QPointF last = route.last() + moved2;
		if (equal(across(moved1, run.horizontal), across(moved2, run.horizontal))) {
			QList<QPointF> points = route;
			for (int i = 0 ; i < points.size() ; ++i)
				points[i] += i < (points.size() + 1) / 2 ? moved1 : moved2;
			stopAt(points, run, along(points.last(), run.horizontal));
			for (int i = 1 ; i < points.size() ; ++i)
				if (run.way * (along(points.at(i), run.horizontal)
							   - along(points.at(i - 1), run.horizontal)) < -same)
					return {};
			points = withoutDoubles(points);
			return points.size() < 2 ? QList<QPointF>() : points;
		}
		QPointF corner1 = first, corner2 = last;
		const qreal place = along(first, run.horizontal) + run.way * stub;
		setAlong(corner1, run.horizontal, place);
		setAlong(corner2, run.horizontal, place);
		if (run.way * (along(last, run.horizontal) - place) < stub - same) return {};
		return {first, corner1, corner2, last};
	}
}

/**
	@brief WireRoute::followEnds
	@param shape the points of the wire as it was shaped, each line
	horizontal or vertical
	@param orientation1 @param orientation2 where its terminals face
	@param moved1 @param moved2 how far each end moved since
	@return the route between the ends where they are now. Empty if the wire
	is better routed anew: a straight wire or one with a single corner whose
	symbol came to the other side of it, or one that would go through its
	symbol.
*/
QList<QPointF> WireRoute::followEnds(const QList<QPointF> &shape,
									 Qet::Orientation orientation1,
									 Qet::Orientation orientation2,
									 const QPointF &moved1, const QPointF &moved2)
{
	if (shape.size() < 2) return {};
	const auto stands = [](const QPointF &moved) {
		return equal(moved.x(), 0) && equal(moved.y(), 0);
	};
	if (stands(moved1) && stands(moved2)) return shape;

		//A line dragged past its terminal left the short line out of it
		//as a tail, before QET took that out
	const QList<QPointF> route = withoutTails(shape);
	if (route.size() < 2) return {};
	QList<QPointF> points = route;
	const QList<QPointF> back = reversed(route);
	const Run run1 = runOf(route, orientation1);
	const Run run2 = runOf(back, orientation2);
	if (!run1.corner) return {};
	if (run1.corner == route.size() - 1) {
		if (qAbs(across(moved1, run1.horizontal)) >= qAbs(across(moved2, run1.horizontal)))
			return followStraight(route, run1, moved1, moved2);
		return reversed(followStraight(back, run2, moved2, moved1));
	}

	moveFirstEnd(points, run1, moved1);
	points = reversed(points);
	moveFirstEnd(points, run2, moved2);
		//Not before both ends are moved: a single corner goes with each
	stopAt(points, run2, along(points.at(run2.corner), run2.horizontal));
	points = reversed(points);
	stopAt(points, run1, along(points.at(run1.corner), run1.horizontal));
	points = reversed(points);
		//Both are looked at before either is pushed, for the same route from
		//whichever end the wire was drawn
	const bool push2 = folds(points, run2), push1 = folds(reversed(points), run1);
	if (push2 && !pushCorner(points, back, run2)) return {};
	points = reversed(points);
	if (push1 && !pushCorner(points, route, run1)) return {};
		//The line pushed ahead of one end may be the last one of the other
	if (folds(points, run1) || folds(reversed(points), run2)) return {};
	keepBetween(points, route);
		//Where the line between two others has no length any more they are
		//one now, without a loose tail
	points = withoutTails(points);
		//Not through a symbol the wire did not go through before
	if ((run1.faced && leavesBackwards(points, orientation1))
		|| (run2.faced && leavesBackwards(reversed(points), orientation2)))
		return {};
		//The ends stand on each other: there is no line left to draw
	return points.size() < 2 ? QList<QPointF>() : points;
}

/**
	@brief WireRoute::withEndLines
	@param route
	@return @p route with a short line out of each terminal of its own, if
	it has fewer than three lines: the first and the last one of a wire
	cannot be dragged, so there would be nothing to take hold of
*/
QList<QPointF> WireRoute::withEndLines(const QList<QPointF> &route)
{
	if (route.size() < 2 || route.size() > 3) return route;
		//A straight wire is shared by both: a third of it at most
	const auto out = [&route](const QPointF &from, const QPointF &to) {
		const qreal length = qAbs(to.x() - from.x()) + qAbs(to.y() - from.y());
		if (length < same) return from;
		const qreal part = std::min(stub, length / (route.size() == 2 ? 3 : 2));
		return from + (to - from) * (part / length);
	};
	QList<QPointF> points = route;
	points.insert(points.size() - 1, out(route.last(), route.at(route.size() - 2)));
	points.insert(1, out(route.first(), route.at(1)));
	return points;
}

/**
	@brief WireRoute::leavesBackwards
	@return true if @p route starts away from where its terminal faces, by
	@p orientation : through the symbol the terminal is on
*/
bool WireRoute::leavesBackwards(const QList<QPointF> &route, Qet::Orientation orientation)
{
	const Run run = runOf(route, orientation);
	return run.corner
			&& orientation == (run.horizontal ? (run.way > 0 ? Qet::West : Qet::East)
											  : (run.way > 0 ? Qet::North : Qet::South));
}
