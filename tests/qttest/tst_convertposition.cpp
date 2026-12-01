// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "bordertitleblock.h"
#include "diagram.h"
#include "diagramposition.h"
#include "qetapptest.h"

#include <QtTest>

/**
	BorderTitleBlock::convertPosition(): the column and row of a point
	are the ones drawn around it. draw() places the column headers after
	the row header width and the row headers after the column header
	height, whether that header is shown or not, so hiding the row (or
	column) header must not shift the counted column (or row).
*/
class tst_convertposition : public QObject
{
	Q_OBJECT

	static constexpr qreal header = 50.0;
	static constexpr qreal column_width = 60.0;
	static constexpr qreal row_height = 80.0;

	static void setUp(BorderTitleBlock &border, bool rows, bool columns)
	{
		border.setColumnsWidth(column_width);
		border.setRowsHeight(row_height);
		border.setRowsHeaderWidth(header);
		border.setColumnsHeaderHeight(header);
		border.displayRows(rows);
		border.displayColumns(columns);
	}

		/// The middle of the drawn cell in column 2, row B (see draw()).
	static QPointF middleOfColumn2RowB()
	{
		return QPointF(Diagram::margin + header + 1.5 * column_width,
					   Diagram::margin + header + 1.5 * row_height);
	}

private slots:
	void columnWithHiddenRowHeader()
	{
		BorderTitleBlock border;
		setUp(border, false, true);
		DiagramPosition position = border.convertPosition(middleOfColumn2RowB());
		QCOMPARE(position.number(), 2u);
		QCOMPARE(position.letter(), QStringLiteral("B"));
	}

	void rowWithHiddenColumnHeader()
	{
		BorderTitleBlock border;
		setUp(border, true, false);
		DiagramPosition position = border.convertPosition(middleOfColumn2RowB());
		QCOMPARE(position.number(), 2u);
		QCOMPARE(position.letter(), QStringLiteral("B"));
	}

	void bothHeadersHidden()
	{
		BorderTitleBlock border;
		setUp(border, false, false);
		DiagramPosition position = border.convertPosition(middleOfColumn2RowB());
		QCOMPARE(position.number(), 2u);
		QCOMPARE(position.letter(), QStringLiteral("B"));

			// the strip of the hidden headers belongs to the first cell
		position = border.convertPosition(
			QPointF(Diagram::margin + 1.0, Diagram::margin + 1.0));
		QCOMPARE(position.number(), 1u);
		QCOMPARE(position.letter(), QStringLiteral("A"));
	}

	void headersShownUnchanged()
	{
		BorderTitleBlock border;
		setUp(border, true, true);
		DiagramPosition position = border.convertPosition(middleOfColumn2RowB());
		QCOMPARE(position.number(), 2u);
		QCOMPARE(position.letter(), QStringLiteral("B"));
	}
};

QET_APP_TEST_MAIN(tst_convertposition)
#include "tst_convertposition.moc"
