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
#include "wirelanes.h"

#include <QtTest>

using namespace WireLanes;

/**
	The geometry of "Separate overlapping wires": which wires change, and
	that afterwards none lies on one of another potential. No scene
	involved.
*/
class tst_wirelanes : public QObject
{
		Q_OBJECT

	private:
			//As a wire finds its way between two terminals facing up
		static Wire over(qreal x1, qreal y1, qreal x2, qreal y2, int potential)
		{
			const qreal y = std::min(y1, y2) - 10;
			return {{{x1, y1}, {x1, y1 - 10}, {x1, y}, {x2, y}, {x2, y2 - 10}, {x2, y2}}, potential};
		}
			//...and from one facing down to one facing up further down
		static Wire down(qreal x1, qreal y1, qreal x2, qreal y2, int potential)
		{
			const qreal y = std::floor((y1 + y2) / 20) * 10;
			return {{{x1, y1}, {x1, y}, {x2, y}, {x2, y2}}, potential};
		}

		static QList<Wire> after(QList<Wire> wires, const Result &result)
		{
			for (auto it = result.moved.begin(); it != result.moved.end(); ++it)
				wires[it.key()].points = it.value();
			return wires;
		}

		static int overlaps(const QList<Wire> &wires)
		{
			int count = 0;
			for (int a = 0; a < wires.size(); ++a)
				for (int b = a + 1; b < wires.size(); ++b)
					if (wires.at(a).potential != wires.at(b).potential)
						for (int i = 0; i + 1 < wires.at(a).points.size(); ++i)
							for (int k = 0; k + 1 < wires.at(b).points.size(); ++k)
								if (onTop(run(wires.at(a).points, i), run(wires.at(b).points, k)))
									++count;
			return count;
		}

		static int crossings(const QList<Wire> &wires)
		{
			int count = 0;
			for (int a = 0; a < wires.size(); ++a)
				for (int b = a + 1; b < wires.size(); ++b) {
					const QList<QPointF> p = corners(wires.at(a).points), q = corners(wires.at(b).points);
					for (int i = 0; i + 1 < p.size(); ++i)
						for (int k = 0; k + 1 < q.size(); ++k) {
							const Run r = run(p, i), s = run(q, k);
							if (r.horizontal != s.horizontal && s.at > r.low && s.at < r.high
								&& r.at > s.low && r.at < s.high)
								++count;
						}
				}
			return count;
		}

		static bool keepsEnds(const QList<Wire> &before, const QList<Wire> &after)
		{
			for (int i = 0; i < before.size(); ++i)
				if (before.at(i).points.first() != after.at(i).points.first()
					|| before.at(i).points.last() != after.at(i).points.last()
					|| !isOrthogonal(after.at(i).points))
					return false;
			return true;
		}

		static qreal lane(const Wire &wire) { return corners(wire.points).at(1).y(); }

	private slots:
			//Two breakers side by side, pole to pole, over the top
		void breakerToBreaker()
		{
			const QList<Wire> wires {over(500, 510, 930, 670, 1), over(530, 510, 960, 670, 2), over(560, 510, 990, 670, 3)};
			QVERIFY(overlaps(wires));
			const Result result = separate(wires, {}, QRectF(0, 0, 2000, 1000), 10);
			const QList<Wire> now = after(wires, result);
			QCOMPARE(overlaps(now), 0);
			QCOMPARE(result.left, 0);
			QVERIFY(keepsEnds(wires, now));
				//The last one stays, the others go up in order
			QCOMPARE(lane(now.at(2)), 500.0);
			QCOMPARE(lane(now.at(1)), 490.0);
			QCOMPARE(lane(now.at(0)), 480.0);
				//Each pair crosses once whatever the order
			QCOMPARE(crossings(now), 3);
		}

			//Poles the other way round: one inside the other, no crossing
		void nestedWithoutCrossing()
		{
			const QList<Wire> wires {over(500, 510, 990, 510, 1), over(530, 510, 960, 510, 2), over(560, 510, 930, 510, 3)};
			const QList<Wire> now = after(wires, separate(wires, {}, QRectF(), 10));
			QCOMPARE(overlaps(now), 0);
			QCOMPARE(crossings(now), 0);
		}

			//Down to a symbol further right or left: steps, no crossing
		void stepsDownWithoutCrossing()
		{
			for (qreal shift : {100.0, -100.0}) {
				QList<Wire> wires;
				for (int i = 0; i < 4; ++i)
					wires << down(500 + 20 * i, 200, 500 + 20 * i + shift, 400, i);
				const QList<Wire> now = after(wires, separate(wires, {}, QRectF(), 10));
				QCOMPARE(overlaps(now), 0);
				QCOMPARE(crossings(now), 0);
				QVERIFY(keepsEnds(wires, now));
			}
		}

			//A bus from symbol to symbol stays one line per potential
		void busStaysInOneLane()
		{
			QList<Wire> wires;
			for (int from : {0, 1})
				for (int pole = 0; pole < 3; ++pole)
					wires << over(200 + 300 * from + 20 * pole, 300, 500 + 300 * from + 20 * pole, 300, pole);
			const QList<Wire> now = after(wires, separate(wires, {}, QRectF(), 10));
			QCOMPARE(overlaps(now), 0);
			for (int pole = 0; pole < 3; ++pole)
				QCOMPARE(lane(now.at(pole)), lane(now.at(pole + 3)));
		}

			//A third breaker wired to the first: its wires join the lanes
			//the others already have, with no line beside them
		void joinsTheLanesOfItsPotential()
		{
			QList<Wire> wires;
			for (int pole = 0; pole < 3; ++pole) {
				Wire wire = over(70 + 20 * pole, 200, 355 + 20 * pole, 340, pole);
				const qreal y = 70 + 10 * pole;
				wire.points = {wire.points.first(), {wire.points.first().x(), y},
							   {wire.points.last().x(), y}, wire.points.last()};
				wires << wire;
			}
			for (int pole = 0; pole < 3; ++pole)
				wires << over(70 + 20 * pole, 200, 470 + 20 * pole, 335, pole);
			const Result result = separate(wires, {}, QRectF(), 10, 5, 5);
			const QList<Wire> now = after(wires, result);
			QCOMPARE(overlaps(now), 0);
			QCOMPARE(result.moved.size(), 3);
			for (int pole = 0; pole < 3; ++pole) {
				QCOMPARE(lane(now.at(pole)), 70.0 + 10 * pole);
				QCOMPARE(lane(now.at(pole + 3)), 70.0 + 10 * pole);
			}

				//Already apart, but two lines for each potential
			QList<Wire> tangled = now;
			for (int pole = 0; pole < 3; ++pole) {
				const qreal y = QList<qreal>{64, 54, 185}.at(pole);
				Wire &wire = tangled[pole + 3];
				wire.points = {wire.points.first(), {wire.points.first().x(), y},
							   {wire.points.last().x(), y}, wire.points.last()};
			}
			const QList<Wire> joined = after(tangled, separate(tangled, {}, QRectF(), 10, 5, 5));
			for (int pole = 0; pole < 3; ++pole)
				QCOMPARE(lane(joined.at(pole + 3)), lane(joined.at(pole)));
			QCOMPARE(overlaps(joined), 0);
		}

			//Lanes are places other things snap to, whatever the wire had
		void lanesAreOnTheGrid()
		{
			QList<Wire> wires {over(500, 513, 930, 670, 1), over(530, 513, 960, 670, 2), over(560, 513, 990, 670, 3)};
			for (qreal grid : {10.0, 5.0, 2.0, 15.0}) {
				const QList<Wire> now = after(wires, separate(wires, {}, QRectF(), 10, grid, grid));
				QCOMPARE(overlaps(now), 0);
				for (const Wire &wire : now)
					QCOMPARE(std::fmod(lane(wire), grid), 0.0);
				QVERIFY(std::abs(lane(now.at(0)) - lane(now.at(1))) >= 10);
			}
		}

		void onePotentialIsLeftAlone()
		{
			const QList<Wire> wires {over(500, 510, 930, 510, 1), over(500, 510, 1200, 510, 1)};
			const Result result = separate(wires, {}, QRectF(), 10);
			QVERIFY(result.moved.isEmpty());
			QCOMPARE(result.left, 0);
		}

		void onlyTheMovableOnesMove()
		{
			QList<Wire> wires {over(500, 510, 930, 670, 1), over(530, 510, 960, 670, 2), over(100, 510, 300, 670, 3)};
			wires[1].movable = false;
			const Result result = separate(wires, {}, QRectF(), 10);
			QCOMPARE(result.moved.keys(), QList<int>{0});
			QCOMPARE(overlaps(after(wires, result)), 0);
		}

			//No lane across a symbol above, nor off the sheet
		void keepsOffSymbolsAndTheBorder()
		{
			const QList<Wire> wires {over(500, 510, 930, 670, 1), over(530, 510, 960, 670, 2)};
			QList<Wire> now = after(wires, separate(wires, {QRectF(700, 440, 50, 55)}, QRectF(), 10));
			QCOMPARE(overlaps(now), 0);
			for (const Wire &wire : std::as_const(now))
				QVERIFY(lane(wire) == 500 || lane(wire) <= 440);

			const Result result = separate(wires, {}, QRectF(0, 495, 2000, 1000), 10);
			for (const Wire &wire : after(wires, result))
				QVERIFY(lane(wire) >= 495 || result.left == 0);
		}

			//Straight on top of each other: held by the terminals, reported
		void reportsWhatItCannotSolve()
		{
			const QList<Wire> wires {{{{100, 100}, {100, 300}}, 1}, {{{100, 200}, {100, 400}}, 2}};
			const Result result = separate(wires, {}, QRectF(), 10);
			QVERIFY(result.moved.isEmpty());
			QCOMPARE(result.left, 2);
		}

		void secondTimeNothingMoves()
		{
			const QList<Wire> wires {over(500, 510, 930, 670, 1), over(530, 510, 960, 670, 2), over(560, 510, 990, 670, 3)};
			const QList<Wire> now = after(wires, separate(wires, {}, QRectF(), 10));
			QVERIFY(separate(now, {}, QRectF(), 10).moved.isEmpty());
		}
			//A full sheet takes no noticeable time
		void manyWires()
		{
			QList<Wire> wires;
			for (int row = 0; row < 10; ++row)
				for (int i = 0; i < 15; ++i)
					wires << over(100 + 20 * i, 100 + 200 * row, 800 + 20 * i, 100 + 200 * row, wires.size());
			QElapsedTimer timer;
			timer.start();
			const Result result = separate(wires, {}, QRectF(), 10);
			qInfo() << timer.elapsed() << "ms";
			QVERIFY(timer.elapsed() < 10000);
			QCOMPARE(overlaps(after(wires, result)), 0);
		}
};

QTEST_APPLESS_MAIN(tst_wirelanes)

#include "tst_wirelanes.moc"
