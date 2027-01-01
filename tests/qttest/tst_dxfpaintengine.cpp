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
#include "createdxf.h"
#include "dxfpaintdevice.h"

#include <QFile>
#include <functional>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>
#include <QtTest>

/**
	DxfPaintEngine, which writes what an item paints as DXF entities
	(review of #2380): a fill without outline is kept, an open path stays
	open, and setColor() gives every entity the drawing layer's colour.
*/
class tst_dxfpaintengine : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	int m_file = 0;

		/// What @p draw paints, as DXF entities
	QByteArray paint(const std::function<void(QPainter &)> &draw,
					 const QColor &color = QColor())
	{
		const QString path = m_dir.filePath(QStringLiteral("%1.dxf").arg(++m_file));
		{
			DxfPaintDevice device(path);
			device.setColor(color);
			device.setOutlineFills(true);
			QPainter painter(&device);
			draw(painter);
		}
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	static int count(const QByteArray &dxf, const char *entity)
	{
		return dxf.count(QByteArray("\r\n") + entity + "\r\n");
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		Createdxf::sheetHeight = 1000;
		Createdxf::xScale = 1;
		Createdxf::yScale = 1;
	}

	void fillWithoutOutlineIsKept()
	{
		const auto fill_only = [](QPainter &painter) {
			painter.setPen(Qt::NoPen);
			painter.setBrush(Qt::red);
			painter.drawRect(QRectF(0, 0, 50, 20));
			QPainterPath triangle;
			triangle.moveTo(0, 0);
			triangle.lineTo(40, 0);
			triangle.lineTo(20, 30);
			painter.drawPath(triangle);
		};
		const QByteArray dxf = paint(fill_only);
		QCOMPARE(count(dxf, "POLYLINE"), 2);
			//Both closed: 4 corners and 3 points, each back to the first
		QCOMPARE(count(dxf, "VERTEX"), 5 + 4);

			//Neither pen nor brush: nothing
		const QByteArray none = paint([](QPainter &painter) {
			painter.setPen(Qt::NoPen);
			painter.setBrush(Qt::NoBrush);
			painter.drawRect(QRectF(0, 0, 50, 20));
		});
		QCOMPARE(count(none, "POLYLINE"), 0);
	}

	void openPathStaysOpen()
	{
		const QByteArray open = paint([](QPainter &painter) {
			painter.setPen(Qt::black);
			QPainterPath path;
			path.moveTo(0, 0);
			path.lineTo(40, 0);
			path.lineTo(40, 30);
			painter.drawPath(path);
		});
		QCOMPARE(count(open, "POLYLINE"), 1);
		QCOMPARE(count(open, "VERTEX"), 3);

		const QByteArray closed = paint([](QPainter &painter) {
			painter.setPen(Qt::black);
			QPainterPath path;
			path.moveTo(0, 0);
			path.lineTo(40, 0);
			path.lineTo(40, 30);
			path.closeSubpath();
			painter.drawPath(path);
		});
		QCOMPARE(count(closed, "VERTEX"), 4);
	}

	void setColorGivesEveryEntityTheColour()
	{
		const auto draw = [](const QColor &pen) {
			return [pen](QPainter &painter) {
				painter.setPen(pen);
				painter.drawLine(QLineF(0, 0, 40, 0));
				painter.drawRect(QRectF(0, 0, 50, 20));
				painter.drawText(QPointF(5, 15), QStringLiteral("K1"));
			};
		};
		const QByteArray red = paint(draw(Qt::red));
		const QByteArray layer = paint(draw(Qt::black), Qt::red);
		const QByteArray own = paint(draw(Qt::black));
		QCOMPARE(layer, red);
		QVERIFY(own != red);
	}
};

QTEST_MAIN(tst_dxfpaintengine)
#include "tst_dxfpaintengine.moc"
