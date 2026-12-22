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
#ifndef BRANCHLAYOUT_H
#define BRANCHLAYOUT_H

#include <QList>
#include <QRectF>
#include <QSet>
#include <QtMath>

#include <algorithm>

/**
	The geometry behind "Straighten branches" and "Spread branches evenly",
	kept free of any scene so it can be tested on its own.

	A branch is what hangs together by wires running down the sheet: a
	fuse, the contactor below it and the motor below that. Wires between
	two terminals facing the same way, such as the supply that joins the
	tops of all the fuses, do not make one branch out of several.
*/
namespace BranchLayout
{
	/**
		One symbol, or one group of items, which moves as one piece.
	*/
	struct Node {
		qreal top = 0;    ///< y of its highest terminal
		qreal bottom = 0; ///< y of its lowest terminal
		qreal ref = 0;    ///< x of its origin, the point that goes on the grid
		QRectF footprint; ///< all it covers, texts included
	};

	/**
		One wire from a terminal facing down to a terminal below it, facing up.
	*/
	struct Link {
		int upper = 0;
		qreal upper_x = 0;
		int lower = 0;
		qreal lower_x = 0;
	};

	struct Branch {
		QList<int> nodes;
			/// It feeds several other branches, so it has no place among them
		bool feeder = false;
	};

	/**
		@return the nodes that can be reached from @a start over @a links,
		itself included, without passing through @a barrier or using the
		wires below one of @a cut.
	*/
	inline QSet<int> reachable(int start, const QList<Link> &links,
							   const QSet<int> &cut, int barrier = -1)
	{
		QSet<int> seen{start};
		QList<int> todo{start};
		while (!todo.isEmpty())
		{
			const int node = todo.takeLast();
			for (const Link &link : links)
			{
				if (cut.contains(link.upper))
					continue;
				int next = -1;
				if (link.upper == node) next = link.lower;
				else if (link.lower == node) next = link.upper;
				if (next < 0 || next == barrier || seen.contains(next))
					continue;
				seen << next;
				todo << next;
			}
		}
		return seen;
	}

	/**
		@return true if several branches start below @a node: a main switch
		over the motor circuits of the sheet. Its wires then fan out wider
		than the node, to parts that meet nowhere else, at least two of
		them more than one symbol. A contactor over three single terminals,
		or over two contactors that share a motor, is not a feeder.
	*/
	inline bool isFeeder(int node, const QList<Node> &nodes, const QList<Link> &links)
	{
		QSet<int> below;
		QList<qreal> up_x, low_x;
		for (const Link &link : links)
			if (link.upper == node) {
				below << link.lower;
				up_x << link.upper_x;
				low_x << link.lower_x;
			}
		if (below.size() < 2)
			return false;

		const auto up = std::minmax_element(up_x.cbegin(), up_x.cend());
		const auto low = std::minmax_element(low_x.cbegin(), low_x.cend());
		if (*low.second - *low.first
				<= qMax(*up.second - *up.first, nodes.at(node).footprint.width()))
			return false;

		int chains = 0;
		QSet<int> done;
		for (int start : std::as_const(below))
		{
			if (done.contains(start))
				continue;
			const QSet<int> part = reachable(start, links, {}, node);
			done.unite(part);
			if (part.size() > 1)
				++chains;
		}
		return chains > 1;
	}

	/**
		@return the branches @a nodes make up, from left to right.
	*/
	inline QList<Branch> branches(const QList<Node> &nodes, const QList<Link> &links)
	{
		QSet<int> feeders;
		for (int i = 0 ; i < nodes.size() ; ++i)
			if (isFeeder(i, nodes, links))
				feeders << i;

		QList<Branch> result;
		QSet<int> done;
		for (int i = 0 ; i < nodes.size() ; ++i)
		{
			if (done.contains(i))
				continue;
			const QSet<int> part = reachable(i, links, feeders);
			done.unite(part);
			Branch branch;
			branch.nodes = part.values();
			std::sort(branch.nodes.begin(), branch.nodes.end(), [&nodes](int a, int b) {
				const Node &na = nodes.at(a), &nb = nodes.at(b);
				if (na.top != nb.top) return na.top < nb.top;
				if (na.ref != nb.ref) return na.ref < nb.ref;
				return a < b;
			});
			branch.feeder = part.intersects(feeders);
			result << branch;
		}
		std::stable_sort(result.begin(), result.end(), [&nodes](const Branch &a, const Branch &b) {
			return nodes.at(a.nodes.first()).ref < nodes.at(b.nodes.first()).ref;
		});
		return result;
	}

	/**
		@return the movement along x of each node of @a branch, in the
		order of its nodes, that makes the wires between them straight. The
		highest one stays where it is, and nodes side by side, such as three
		single terminals, move by the same amount and keep their distances.
		When the terminals above and below are not equally far apart, the
		middle wire is the straight one.
	*/
	inline QList<qreal> straighten(const QList<Node> &nodes, const QList<Link> &links,
								   const Branch &branch)
	{
			//Rows, from the top: nodes whose terminals are at the same height
		QList<QList<int>> rows;
		qreal row_bottom = 0;
		for (int i = 0 ; i < branch.nodes.size() ; ++i)
		{
			const Node &node = nodes.at(branch.nodes.at(i));
			const bool beside = !rows.isEmpty()
					&& (node.top < row_bottom - 0.5
						|| qAbs(node.top - nodes.at(branch.nodes.at(rows.last().first())).top) < 0.5);
			if (beside) {
				rows.last() << i;
				row_bottom = qMax(row_bottom, node.bottom);
			} else {
				rows << QList<int>{i};
				row_bottom = node.bottom;
			}
		}

		QList<qreal> offsets(branch.nodes.size(), 0);
		QSet<int> placed;
		for (const QList<int> &row : std::as_const(rows))
		{
			QSet<int> members;
			for (int i : row)
				members << branch.nodes.at(i);

			QList<qreal> wanted;
			for (const Link &link : links)
				if (members.contains(link.lower) && placed.contains(link.upper))
					wanted << link.upper_x + offsets.at(branch.nodes.indexOf(link.upper))
							  - link.lower_x;
			placed.unite(members);
			if (wanted.isEmpty())
				continue;

				//The movement most wires agree on
			std::sort(wanted.begin(), wanted.end());
			int most = 0;
			QList<qreal> best;
			for (int i = 0 ; i < wanted.size() ; )
			{
				int j = i;
				while (j < wanted.size() && wanted.at(j) - wanted.at(i) < 0.5) ++j;
				if (j - i > most) {
					most = j - i;
					best.clear();
				}
				if (j - i == most)
					best << wanted.at(i);
				i = j;
			}
			qreal offset = best.at(best.size() / 2);
			if (best.size() % 2 == 0 && qAbs(best.at(best.size() / 2 - 1)) < qAbs(offset))
				offset = best.at(best.size() / 2 - 1);
			for (int i : row)
				offsets[i] = offset;
		}
		return offsets;
	}

	/**
		What one branch takes up along x, and the point that goes on the grid.
	*/
	struct Span {
		qreal left = 0;
		qreal ref = 0;
		qreal right = 0;
		qreal top = 0;
		qreal bottom = 0;
	};

	inline Span span(const QList<Node> &nodes, const Branch &branch)
	{
		Span s;
		s.ref = nodes.at(branch.nodes.first()).ref;
		s.left = s.right = s.ref;
		s.top = nodes.at(branch.nodes.first()).footprint.top();
		s.bottom = nodes.at(branch.nodes.first()).footprint.bottom();
		for (int i : branch.nodes) {
			s.left = qMin(s.left, nodes.at(i).footprint.left());
			s.right = qMax(s.right, nodes.at(i).footprint.right());
			s.top = qMin(s.top, nodes.at(i).footprint.top());
			s.bottom = qMax(s.bottom, nodes.at(i).footprint.bottom());
		}
		return s;
	}

	/**
		@return @a spans in rows: those one above the other are in different
		rows, those side by side, reaching down the sheet over the same
		heights, in the same one. Rows from the top, each from left to right.
	*/
	inline QList<QList<int>> rows(const QList<Span> &spans)
	{
		QList<int> row(spans.size());
		for (int i = 0 ; i < spans.size() ; ++i)
			row[i] = i;
		const auto root = [&row](int i) {
			while (row.at(i) != i)
				i = row.at(i);
			return i;
		};
		for (int i = 0 ; i < spans.size() ; ++i)
			for (int j = i + 1 ; j < spans.size() ; ++j)
				if (spans.at(i).top < spans.at(j).bottom && spans.at(j).top < spans.at(i).bottom)
					row[root(j)] = root(i);

		QList<QList<int>> result;
		QList<int> roots;
		for (int i = 0 ; i < spans.size() ; ++i)
		{
			const int r = roots.indexOf(root(i));
			if (r < 0) {
				roots << root(i);
				result << QList<int>{i};
			} else {
				result[r] << i;
			}
		}
		for (QList<int> &r : result)
			std::sort(r.begin(), r.end(), [&spans](int a, int b) {
				return spans.at(a).ref < spans.at(b).ref;
			});
		const auto top = [&spans](const QList<int> &r) {
			qreal t = spans.at(r.first()).top;
			for (int i : r)
				t = qMin(t, spans.at(i).top);
			return t;
		};
		std::stable_sort(result.begin(), result.end(), [&top](const QList<int> &a, const QList<int> &b) {
			return top(a) < top(b);
		});
		return result;
	}

	/**
		@return the movement along x of each of @a spans, which are in order
		from left to right, that puts the same distance between one and the
		next, all of them between @a from and @a to and on a grid of
		@a grid; or an empty list when they do not fit there without
		covering each other.
		@param margins : leave half a distance free at both ends, as for a
		whole sheet, if they fit that way. Otherwise the first and the last
		go to the ends.
	*/
	inline QList<qreal> spread(const QList<Span> &spans, qreal from, qreal to,
							   int grid, bool margins)
	{
		const int count = spans.size();
		if (count < 2 || grid < 1)
			return {};
		if (from > to)
			std::swap(from, to);
		const qreal slack = 1e-6;
		const qreal first = std::ceil((from + spans.first().ref - spans.first().left) / grid - slack) * grid;

		auto place = [&](qreal start, qreal pitch) {
			QList<qreal> offsets;
			for (int i = 0 ; i < count ; ++i)
				offsets << start + i * pitch - spans.at(i).ref;
			for (int i = 0 ; i < count ; ++i) {
				if (spans.at(i).left + offsets.at(i) < from - slack
						|| spans.at(i).right + offsets.at(i) > to + slack)
					return QList<qreal>();
				if (i && spans.at(i).left + offsets.at(i)
						< spans.at(i - 1).right + offsets.at(i - 1) - slack)
					return QList<qreal>();
			}
			return offsets;
		};

		if (margins) {
			const qreal pitch = std::floor((to - from) / count / grid + slack) * grid;
			const qreal start = qRound((from + (to - from - (count - 1) * pitch) / 2) / grid) * qreal(grid);
			const QList<qreal> offsets = place(start, pitch);
			if (!offsets.isEmpty())
				return offsets;
		}
		const qreal last = to - (spans.last().right - spans.last().ref);
		return place(first, std::floor((last - first) / (count - 1) / grid + slack) * grid);
	}
}

#endif // BRANCHLAYOUT_H
