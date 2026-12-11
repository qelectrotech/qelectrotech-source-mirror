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
#include "utils/qetsettings.h"

#include <QtTest>

/**
	BorderTitleBlock::convertPosition() and its reverse cellRect().
	draw() places the column headers after the row header width and the
	row headers after the column header height, whether that header is
	shown or not. With QetSettings::cellFromDrawnHeaders() on, the cells
	are counted from there, so hiding a header does not shift the counted
	column (row). Off, the default, they are counted from
	insideBorderRect() as before.
*/
class tst_convertposition : public QObject
{
	Q_OBJECT

	static constexpr qreal header = 50.0;
	static constexpr qreal column_width = 60.0;
	static constexpr qreal row_height = 80.0;
	static constexpr int columns = 4;
	static constexpr int rows = 3;

	static void setUp(BorderTitleBlock &border, bool rows_shown,
			  bool columns_shown)
	{
		border.setColumnsCount(columns);
		border.setRowsCount(rows);
		border.setColumnsWidth(column_width);
		border.setRowsHeight(row_height);
		border.setRowsHeaderWidth(header);
		border.setColumnsHeaderHeight(header);
		border.displayRows(rows_shown);
		border.displayColumns(columns_shown);
	}

		/// The middle of the drawn cell in column 2, row B (see draw()).
	static QPointF middleOfColumn2RowB()
	{
		return QPointF(Diagram::margin + header + 1.5 * column_width,
			       Diagram::margin + header + 1.5 * row_height);
	}

	static QString cellOf(BorderTitleBlock &border, const QPointF &point)
	{
		const DiagramPosition position = border.convertPosition(point);
		return position.letter() + QString::number(position.number());
	}

private slots:
	void cleanup()
	{
		QetSettings::setCellFromDrawnHeaders(false);
	}

	void offByDefault()
	{
		QSettings().remove("diagrameditor/cell_from_drawn_headers");
		QVERIFY(!QetSettings::cellFromDrawnHeaders());
	}

	void middleOfCell_data()
	{
		QTest::addColumn<bool>("drawn");
		QTest::addColumn<bool>("rows_shown");
		QTest::addColumn<bool>("columns_shown");
		QTest::addColumn<QString>("cell");

			// off: the values before the setting existed
		QTest::newRow("off, both shown") << false << true << true << "B2";
		QTest::newRow("off, row header hidden") << false << false << true << "B3";
		QTest::newRow("off, column header hidden") << false << true << false << "C2";
		QTest::newRow("off, both hidden") << false << false << false << "C3";
			// on: the cell drawn around the point
		QTest::newRow("on, both shown") << true << true << true << "B2";
		QTest::newRow("on, row header hidden") << true << false << true << "B2";
		QTest::newRow("on, column header hidden") << true << true << false << "B2";
		QTest::newRow("on, both hidden") << true << false << false << "B2";
	}

	void middleOfCell()
	{
		QFETCH(bool, drawn);
		QFETCH(bool, rows_shown);
		QFETCH(bool, columns_shown);
		QFETCH(QString, cell);

		QetSettings::setCellFromDrawnHeaders(drawn);
		BorderTitleBlock border;
		setUp(border, rows_shown, columns_shown);
		QCOMPARE(cellOf(border, middleOfColumn2RowB()), cell);
	}

		/// The strip of the hidden headers belongs to the first cell.
	void hiddenHeaderStrip()
	{
		const QPointF corner(Diagram::margin + 1.0, Diagram::margin + 1.0);
		BorderTitleBlock border;
		setUp(border, false, false);

		QCOMPARE(cellOf(border, corner), QStringLiteral("A1"));
		QetSettings::setCellFromDrawnHeaders(true);
		QCOMPARE(cellOf(border, corner), QStringLiteral("A1"));
	}

		/// Just inside the right and bottom edge of the border, both
		/// headers hidden.
	void lastCell()
	{
		BorderTitleBlock border;
		setUp(border, false, false);
		const QRectF inside = border.insideBorderRect();
		const QPointF point(inside.right() - 1.0, inside.bottom() - 1.0);

			// off: one past the last column and row, as before
		QCOMPARE(cellOf(border, point), QStringLiteral("D5"));
		QetSettings::setCellFromDrawnHeaders(true);
		QCOMPARE(cellOf(border, point), QStringLiteral("C4"));

			// the last drawn cell ends at the edge of the border
		const QRectF last = border.cellRect(QStringLiteral("C4"));
		QCOMPARE(last.right(), inside.right());
		QCOMPARE(last.bottom(), inside.bottom());
	}

	void cellRectStart()
	{
		BorderTitleBlock border;
		setUp(border, false, false);

		QCOMPARE(border.cellRect(QStringLiteral("A1")).topLeft(),
			 QPointF(Diagram::margin, Diagram::margin));
		QetSettings::setCellFromDrawnHeaders(true);
		QCOMPARE(border.cellRect(QStringLiteral("A1")).topLeft(),
			 QPointF(Diagram::margin + header, Diagram::margin + header));
	}

	void roundTrip_data()
	{
		QTest::addColumn<bool>("drawn");
		QTest::addColumn<bool>("rows_shown");
		QTest::addColumn<bool>("columns_shown");

		for (const bool drawn : {false, true})
			for (const bool rows_shown : {false, true})
				for (const bool columns_shown : {false, true})
					QTest::addRow("%s, rows %s, columns %s",
						      drawn ? "on" : "off",
						      rows_shown ? "shown" : "hidden",
						      columns_shown ? "shown" : "hidden")
						<< drawn << rows_shown << columns_shown;
	}

		/// convertPosition(cellRect(cell).center()) is cell, for every cell.
	void roundTrip()
	{
		QFETCH(bool, drawn);
		QFETCH(bool, rows_shown);
		QFETCH(bool, columns_shown);

		QetSettings::setCellFromDrawnHeaders(drawn);
		BorderTitleBlock border;
		setUp(border, rows_shown, columns_shown);
		for (int row = 0; row < rows; ++row) {
			for (int column = 1; column <= columns; ++column) {
				const QString cell =
					QString(QChar('A' + row)) + QString::number(column);
				const QRectF rect = border.cellRect(cell);
				QVERIFY2(!rect.isNull(), qPrintable(cell));
				QCOMPARE(cellOf(border, rect.center()), cell);
			}
		}
	}

		/// IEC rows have no I and no O (#1971): the ninth row is J, and
		/// a cell named with an I or an O is no cell.
	void rowsWithoutIAndO()
	{
		BorderTitleBlock border;
		setUp(border, true, true);
		border.setRowsCount(30);
		const QPointF ninth_row(Diagram::margin + header + 0.5 * column_width,
					Diagram::margin + header + 8.5 * row_height);

		QCOMPARE(cellOf(border, ninth_row), QStringLiteral("I1"));
		QVERIFY(!border.cellRect(QStringLiteral("I1")).isNull());

		border.setRowLettersSkipIAndO(true);
		QVERIFY(border.rowLettersSkipIAndO());
		QCOMPARE(border.rowLabel(9), QStringLiteral("J"));
		QCOMPARE(cellOf(border, ninth_row), QStringLiteral("J1"));
		QVERIFY(border.cellRect(QStringLiteral("I1")).isNull());
		QVERIFY(border.cellRect(QStringLiteral("O1")).isNull());
		QCOMPARE(border.cellRect(QStringLiteral("j1")).center(), ninth_row);

			// every row, both ways; the last is AF (24 + 6)
		for (int row = 1; row <= 30; ++row) {
			const QString cell = border.rowLabel(row) + QStringLiteral("2");
			const QRectF rect = border.cellRect(cell);
			QVERIFY2(!rect.isNull(), qPrintable(cell));
			QCOMPARE(cellOf(border, rect.center()), cell);
		}
		QCOMPARE(border.rowLabel(30), QStringLiteral("AF"));
		QVERIFY(border.cellRect(QStringLiteral("AG1")).isNull());
	}
};

QET_APP_TEST_MAIN(tst_convertposition)
#include "tst_convertposition.moc"
