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
#include "branchlayout.h"

#include <QtTest>

using namespace BranchLayout;

/**
	The geometry of "Straighten branches" and "Spread branches evenly":
	what counts as one branch, where its symbols go, and where the
	branches go on the sheet. No scene involved.
*/
class tst_branchlayout : public QObject
{
		Q_OBJECT

	private:
		QList<Node> m_nodes;
		QList<Link> m_links;

			//A symbol with terminals 20 above and below y
		int symbol(qreal x, qreal y, qreal half_width = 30)
		{
			m_nodes << Node{y - 20, y + 20, x, QRectF(x - half_width, y - 30, 2 * half_width, 60)};
			return m_nodes.size() - 1;
		}
			//Three wires, the terminals as far apart as given
		void wire(int upper, int lower, qreal up = 20, qreal low = 20)
		{
			for (int i : {-1, 0, 1})
				m_links << Link{upper, m_nodes.at(upper).ref + i * up,
								lower, m_nodes.at(lower).ref + i * low};
		}
		QList<int> motorBranch(qreal fuse, qreal contactor, qreal motor, qreal y = 130)
		{
			const int f = symbol(fuse, y), k = symbol(contactor, y + 150), m = symbol(motor, y + 320);
			wire(f, k);
			wire(k, m);
			return {f, k, m};
		}

	private slots:
		void init() { m_nodes.clear(); m_links.clear(); }

		void chainIsOneBranch()
		{
			const auto b = motorBranch(290, 260, 300);
			const auto a = motorBranch(130, 170, 120);
			const auto found = branches(m_nodes, m_links);
			QCOMPARE(found.size(), 2);
			QCOMPARE(found.at(0).nodes, a);
			QCOMPARE(found.at(1).nodes, b);
			QVERIFY(!found.at(0).feeder);
		}

		void straightenPutsAllUnderTheFirst()
		{
			motorBranch(130, 170, 120);
			const auto branch = branches(m_nodes, m_links).first();
			QCOMPARE(straighten(m_nodes, m_links, branch), (QList<qreal>{0, -40, 10}));
		}

		void straightBranchStays()
		{
			motorBranch(130, 130, 130);
			const auto branch = branches(m_nodes, m_links).first();
			QCOMPARE(straighten(m_nodes, m_links, branch), (QList<qreal>{0, 0, 0}));
		}

		void middleWireStraightWhenTerminalsDiffer()
		{
			const int f = symbol(100, 100), k = symbol(150, 250);
			wire(f, k, 10, 20);
			const auto branch = branches(m_nodes, m_links).first();
			QCOMPARE(straighten(m_nodes, m_links, branch), (QList<qreal>{0, -50}));
		}

		void singleTerminalsKeepTheirDistances()
		{
			const int k = symbol(100, 100);
			QList<int> x;
			for (int i : {-1, 0, 1}) {
				x << symbol(140 + i * 20, 250, 8);
				m_links << Link{k, 100.0 + i * 20, x.last(), 140.0 + i * 20};
			}
			const int m = symbol(90, 400);
			for (int i : {0, 1, 2})
				m_links << Link{x.at(i), 120.0 + i * 20, m, 70.0 + i * 20};
			const auto found = branches(m_nodes, m_links);
			QCOMPARE(found.size(), 1);
			QCOMPARE(straighten(m_nodes, m_links, found.first()), (QList<qreal>{0, -40, -40, -40, 10}));
		}

		void reversingContactorsStayBesideEachOther()
		{
			const int f = symbol(100, 100), k1 = symbol(120, 250), k2 = symbol(220, 250), m = symbol(90, 400);
			wire(f, k1); wire(f, k2); wire(k1, m); wire(k2, m);
			const auto found = branches(m_nodes, m_links);
			QCOMPARE(found.size(), 1);
			QCOMPARE(straighten(m_nodes, m_links, found.first()), (QList<qreal>{0, -20, -20, 10}));
		}

		void mainSwitchIsNoBranchOfItsOwn()
		{
			motorBranch(130, 130, 130, 300);
			motorBranch(290, 290, 290, 300);
			const int q = symbol(60, 100);
			wire(q, 0);
			wire(q, 3);
			const auto found = branches(m_nodes, m_links);
			QCOMPARE(found.size(), 3);
			QCOMPARE(found.at(0).nodes, QList<int>{q});
			QVERIFY(found.at(0).feeder);
			QVERIFY(!found.at(1).feeder);
			QCOMPARE(found.at(1).nodes.size(), 3);
		}

		void singleTerminalsBelowAreNoBranches()
		{
			const int k = symbol(100, 100);
			for (int i : {-1, 0, 1}) {
				const int a = symbol(100 + i * 20, 250, 8), b = symbol(100 + i * 20, 400, 8);
				m_links << Link{k, 100.0 + i * 20, a, 100.0 + i * 20}
						<< Link{a, 100.0 + i * 20, b, 100.0 + i * 20};
			}
			QCOMPARE(branches(m_nodes, m_links).size(), 1);
		}

		void spreadOverTheSheet()
		{
			const QList<Span> s{{100, 130, 190}, {260, 290, 350}, {440, 470, 530}, {610, 640, 700}};
			const auto offsets = spread(s, 20, 1040, 10, true);
			QCOMPARE(offsets.size(), 4);
			for (int i = 1 ; i < 4 ; ++i)
				QCOMPARE(s.at(i).ref + offsets.at(i) - s.at(i - 1).ref - offsets.at(i - 1), 250.0);
			QCOMPARE(s.first().ref + offsets.first(), 160.0);
		}

		void spreadInsideTheLine()
		{
			const QList<Span> s{{100, 130, 190}, {260, 290, 350}, {440, 470, 530}, {610, 640, 700}};
				//Drawn from right to left gives the same
			QCOMPARE(spread(s, 703, 97, 10, false), spread(s, 97, 703, 10, false));
			const auto offsets = spread(s, 97, 703, 10, false);
			QCOMPARE(offsets.size(), 4);
			QVERIFY(s.first().left + offsets.first() >= 97);
			QVERIFY(s.last().right + offsets.last() <= 703);
			for (int i = 0 ; i < 4 ; ++i)
				QCOMPARE(std::fmod(s.at(i).ref + offsets.at(i), 10.0), 0.0);
			for (int i = 1 ; i < 4 ; ++i)
				QCOMPARE(s.at(i).ref + offsets.at(i) - s.at(i - 1).ref - offsets.at(i - 1), 170.0);
		}

		void branchesOneAboveTheOtherAreRows()
		{
			QList<Span> s;
			for (qreal y : {100.0, 500.0})
				for (qreal x : {700.0, 100.0, 500.0, 300.0})
					s << Span{x - 30, x, x + 30, y, y + 300};
			const auto r = rows(s);
			QCOMPARE(r.size(), 2);
			QCOMPARE(r.at(0), (QList<int>{1, 3, 2, 0}));
			QCOMPARE(r.at(1), (QList<int>{5, 7, 6, 4}));
				//One reaching down over both rows joins them
			s << Span{870, 900, 930, 150, 650};
			QCOMPARE(rows(s).size(), 1);
		}

		void tooShortALineMovesNothing()
		{
			const QList<Span> s{{100, 130, 190}, {260, 290, 350}, {440, 470, 530}};
			QVERIFY(spread(s, 100, 300, 10, false).isEmpty());
			QVERIFY(spread(s, 100, 100, 10, false).isEmpty());
			QVERIFY(spread(s, 100, 370, 10, false).size() == 3);
		}
};

QTEST_APPLESS_MAIN(tst_branchlayout)

#include "tst_branchlayout.moc"
