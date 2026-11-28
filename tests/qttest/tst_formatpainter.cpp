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
#include <QtTest/QtTest>

#include <QBrush>
#include <QPen>
#include <QUndoStack>

#include <cable/cable.h>
#include <diagram.h>
#include <formatpainter.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <qetproject.h>
#include <TerminalStrip/GraphicsItem/terminalstripitem.h>
#include <TerminalStrip/terminalstrip.h>

class tst_formatpainter : public QObject
{
	Q_OBJECT

	private slots:
		void shapeFormatCopyApplyAndUndo()
		{
			ShapeFormatPattern::clearPattern();
			QVERIFY(!ShapeFormatPattern::hasPattern());

			QetShapeItem srcRect(QPointF(0, 0), QPointF(40, 20), QetShapeItem::Rectangle);
			QPen srcPen(Qt::red, 3.0, Qt::DashLine);
			QBrush srcBrush(Qt::yellow, Qt::SolidPattern);
			srcRect.setPen(srcPen);
			srcRect.setBrush(srcBrush);
			srcRect.setXRadius(6.0);
			srcRect.setYRadius(4.0);

			QetShapeItem dstRect(QPointF(10, 10), QPointF(80, 50), QetShapeItem::Rectangle);
			QetShapeItem dstLine(QPointF(0, 0), QPointF(100, 0), QetShapeItem::Line);
			const QPen origRectPen = dstRect.pen();
			const QBrush origRectBrush = dstRect.brush();
			const QPen origLinePen = dstLine.pen();
			const QBrush origLineBrush = dstLine.brush();

			ShapeFormatPattern::setCurrentPattern(ShapeFormatPattern::fromShape(&srcRect));
			QVERIFY(ShapeFormatPattern::hasPattern());

			QUndoStack stack;
			stack.push(new ApplyShapeFormatCommand({&dstRect, &dstLine}, ShapeFormatPattern::currentPattern()));

			QCOMPARE(dstRect.pen(), srcPen);
			QCOMPARE(dstRect.brush(), srcBrush);
			QCOMPARE(dstRect.XRadius(), 6.0);
			QCOMPARE(dstRect.YRadius(), 4.0);
			// Line receives pen formatting, keeps its brush unchanged
			QCOMPARE(dstLine.pen(), srcPen);
			QCOMPARE(dstLine.brush(), origLineBrush);

			stack.undo();
			QCOMPARE(dstRect.pen(), origRectPen);
			QCOMPARE(dstRect.brush(), origRectBrush);
			QCOMPARE(dstRect.XRadius(), 0.0);
			QCOMPARE(dstRect.YRadius(), 0.0);
			QCOMPARE(dstLine.pen(), origLinePen);
			QCOMPARE(dstLine.brush(), origLineBrush);
		}

		void cableFormatCopyApplyPreservesContentAndUndoes()
		{
			CableFormatPattern::clearPattern();
			QVERIFY(!CableFormatPattern::hasPattern());

			QETProject project;
			Cable *src = project.newCable();
			Cable *dst = project.newCable();

			CableProperties srcProps = src->properties();
			srcProps.designation = QStringLiteral("W1");
			srcProps.type = QStringLiteral("NYM-J 5x1.5");
			srcProps.show_designation = true;
			srcProps.show_type = false;
			srcProps.show_installation = false;
			srcProps.show_location = true;
			srcProps.show_length = true;
			CableTextFormat tf;
			tf.font = QStringLiteral("Sans Serif,12,-1,5,75,0,0,0,0,0");
			tf.alignment = Qt::AlignHCenter;
			srcProps.texts.insert(QStringLiteral("designation"), tf);
			srcProps.text_offset = QPointF(12.0, -8.0);
			srcProps.core_offset = QPointF(4.0, 6.0);
			src->setProperties(srcProps);

			CableProperties dstProps = dst->properties();
			dstProps.designation = QStringLiteral("W2");
			dstProps.type = QStringLiteral("H07RN-F 3G2.5");
			dstProps.comment = QStringLiteral("Motor feeder");
			dst->setProperties(dstProps);

			CableFormatPattern::setCurrentPattern(CableFormatPattern::fromCable(src));
			QVERIFY(CableFormatPattern::hasPattern());

			QUndoStack stack;
			stack.push(new ApplyCableFormatCommand({dst, dst}, CableFormatPattern::currentPattern()));

			const CableProperties applied = dst->properties();
			// Content preserved
			QCOMPARE(applied.designation, QStringLiteral("W2"));
			QCOMPARE(applied.type, QStringLiteral("H07RN-F 3G2.5"));
			QCOMPARE(applied.comment, QStringLiteral("Motor feeder"));
			// Formatting copied
			QCOMPARE(applied.show_type, false);
			QCOMPARE(applied.show_installation, false);
			QCOMPARE(applied.texts.value(QStringLiteral("designation")), tf);
			QCOMPARE(applied.text_offset, QPointF(12.0, -8.0));
			QCOMPARE(applied.core_offset, QPointF(4.0, 6.0));

			stack.undo();
			QCOMPARE(dst->properties(), dstProps);
		}

		void terminalStripFormatCopyApplyAndUndo()
		{
			TerminalStripFormatPattern::clearPattern();
			QVERIFY(!TerminalStripFormatPattern::hasPattern());

			QETProject project;
			Diagram *folio = project.addNewDiagram();
			TerminalStrip *strip1 = project.newTerminalStrip(QStringLiteral("X1"));
			TerminalStrip *strip2 = project.newTerminalStrip(QStringLiteral("X2"));

			auto *item1 = new TerminalStripItem(strip1);
			auto *item2 = new TerminalStripItem(strip2);
			folio->addItem(item1);
			folio->addItem(item2);

			auto customLayout = QSharedPointer<TerminalStripLayoutPattern>::create();
			customLayout->m_realistic_px_per_mm = 6.5;
			customLayout->m_realistic_end_stops = false;
			item1->setLayout(customLayout);
			item1->setDrawStyle(TerminalStripLayoutPattern::DrawStyle::RealisticPushIn);

			QCOMPARE(item2->drawStyle(), TerminalStripLayoutPattern::DrawStyle::Schematic);
			const qreal origPxPerMm = item2->layout()->m_realistic_px_per_mm;

			TerminalStripFormatPattern::setCurrentPattern(
				TerminalStripFormatPattern::fromTerminalStripItem(item1));
			QVERIFY(TerminalStripFormatPattern::hasPattern());

			QUndoStack stack;
			stack.push(new ApplyTerminalStripFormatCommand({item2}, TerminalStripFormatPattern::currentPattern()));

			QCOMPARE(item2->drawStyle(), TerminalStripLayoutPattern::DrawStyle::RealisticPushIn);
			QCOMPARE(item2->layout()->m_realistic_px_per_mm, 6.5);
			QCOMPARE(item2->layout()->m_realistic_end_stops, false);

			stack.undo();
			QCOMPARE(item2->drawStyle(), TerminalStripLayoutPattern::DrawStyle::Schematic);
			QCOMPARE(item2->layout()->m_realistic_px_per_mm, origPxPerMm);
		}
};

QTEST_MAIN(tst_formatpainter)
#include "tst_formatpainter.moc"
