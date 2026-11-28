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
#include <elementtextpattern.h>
#include <formatpainter.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <qetgraphicsitem/structureboxitem.h>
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

		void multiObjectFormatApplyAndSingleUndo()
		{
			// Multiple shapes (including StructureBoxItem) applied in one Undo step
			ShapeFormatPattern::clearPattern();
			QetShapeItem srcRect(QPointF(0, 0), QPointF(30, 20), QetShapeItem::Rectangle);
			QPen srcPen(Qt::blue, 2.5, Qt::DotLine);
			QBrush srcBrush(Qt::cyan, Qt::SolidPattern);
			srcRect.setPen(srcPen);
			srcRect.setBrush(srcBrush);

			QetShapeItem r1(QPointF(0, 0), QPointF(20, 20), QetShapeItem::Rectangle);
			QetShapeItem r2(QPointF(30, 0), QPointF(50, 20), QetShapeItem::Rectangle);
			StructureBoxItem box(QPointF(60, 0), QPointF(100, 40));
			const QPen origBoxPen = box.pen();

			ShapeFormatPattern::setCurrentPattern(ShapeFormatPattern::fromShape(&srcRect));
			QUndoStack shapeStack;
			shapeStack.push(new ApplyShapeFormatCommand({&r1, &r2, &box}, ShapeFormatPattern::currentPattern()));
			QCOMPARE(r1.pen(), srcPen);
			QCOMPARE(r2.pen(), srcPen);
			QCOMPARE(box.pen(), srcPen);
			QCOMPARE(r1.brush(), srcBrush);
			QCOMPARE(r2.brush(), srcBrush);
			shapeStack.undo();
			QCOMPARE(box.pen(), origBoxPen);

			// Multiple independent texts applied in one Undo step, preserving text content
			TextFormatPattern::clearPattern();
			QVERIFY(!TextFormatPattern::hasPattern());

			IndependentTextItem srcText(QStringLiteral("PE"));
			QFont srcFont(QStringLiteral("Sans Serif"), 14, QFont::Bold);
			srcText.setFont(srcFont);
			srcText.setColor(Qt::darkGreen);
			srcText.setAlignment(Qt::AlignHCenter);
			srcText.setRotation(90.0);
			srcText.setTextWidth(120.0);

			IndependentTextItem t1(QStringLiteral("L1"));
			IndependentTextItem t2(QStringLiteral("L2"));
			IndependentTextItem t3(QStringLiteral("L3"));
			const QFont origFont = t1.font();
			const QColor origColor = t1.color();

			TextFormatPattern::setCurrentPattern(TextFormatPattern::fromText(&srcText));
			QVERIFY(TextFormatPattern::hasPattern());

			QUndoStack textStack;
			textStack.push(new ApplyTextFormatCommand({&t1, &t2, &t3}, TextFormatPattern::currentPattern()));
			for (const IndependentTextItem *t : {&t1, &t2, &t3}) {
				QCOMPARE(t->font(), srcFont);
				QCOMPARE(t->color(), QColor(Qt::darkGreen));
				QCOMPARE(t->alignment(), Qt::AlignHCenter);
				QCOMPARE(t->rotation(), 90.0);
				QCOMPARE(t->textWidth(), 120.0);
			}
			// Content preserved
			QCOMPARE(t1.toPlainText(), QStringLiteral("L1"));
			QCOMPARE(t2.toPlainText(), QStringLiteral("L2"));
			QCOMPARE(t3.toPlainText(), QStringLiteral("L3"));

			textStack.undo();
			QCOMPARE(t1.font(), origFont);
			QCOMPARE(t1.color(), origColor);
			QCOMPARE(t2.font(), origFont);
			QCOMPARE(t3.font(), origFont);

			// Multiple cables & terminal strips applied in one Undo step
			QETProject project;
			Cable *cSrc = project.newCable();
			Cable *c1 = project.newCable();
			Cable *c2 = project.newCable();
			CableProperties cp = cSrc->properties();
			cp.show_type = false;
			cp.show_length = true;
			cSrc->setProperties(cp);
			CableProperties c1p = c1->properties();
			c1p.designation = QStringLiteral("W10");
			c1->setProperties(c1p);
			CableProperties c2p = c2->properties();
			c2p.designation = QStringLiteral("W11");
			c2->setProperties(c2p);

			CableFormatPattern::setCurrentPattern(CableFormatPattern::fromCable(cSrc));
			QUndoStack cableStack;
			cableStack.push(new ApplyCableFormatCommand({c1, c2}, CableFormatPattern::currentPattern()));
			QCOMPARE(c1->properties().show_type, false);
			QCOMPARE(c2->properties().show_type, false);
			QCOMPARE(c1->properties().designation, QStringLiteral("W10"));
			QCOMPARE(c2->properties().designation, QStringLiteral("W11"));
			cableStack.undo();
			QCOMPARE(c1->properties(), c1p);
			QCOMPARE(c2->properties(), c2p);

			// Clear pattern works for ElementTextFormatPattern
			ElementTextFormatPattern::clearPattern();
			QVERIFY(!ElementTextFormatPattern::hasPattern());
		}
};

QTEST_MAIN(tst_formatpainter)
#include "tst_formatpainter.moc"
