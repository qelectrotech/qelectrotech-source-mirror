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
#include <QDomDocument>
#include <QPen>
#include <QUndoStack>

#include <ElementsCollection/elementslocation.h>
#include <ElementsCollection/xmlelementcollection.h>
#include <cable/cable.h>
#include <diagram.h>
#include <elementtextpattern.h>
#include <formatpainter.h>
#include <properties/terminallabel.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <qetgraphicsitem/terminal.h>
#include <qetproject.h>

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

			// Multiple cables applied in one Undo step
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

		void elementTerminalLabelFormatCopyApplyAndUndo()
		{
			ElementTextFormatPattern::clearPattern();
			QVERIFY(!ElementTextFormatPattern::hasPattern());

			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			QVERIFY(diagram);

			QDomDocument def2;
			QVERIFY(def2.setContent(QStringLiteral(
				R"(<definition type="element" link_type="simple" width="40" height="40" hotspot_x="20" hotspot_y="20">
<names><name lang="en">two_pin</name></names>
<description><line x1="-10" y1="0" x2="10" y2="0"/>
<terminal x="-10" y="0" orientation="w" name="1" uuid="00000000-0000-4000-8000-000000000011"/>
<terminal x="10" y="0" orientation="e" name="2" uuid="00000000-0000-4000-8000-000000000012"/></description></definition>)")));
			QVERIFY(project.embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"), QStringLiteral("two_pin"), def2.documentElement()));

			QDomDocument def4;
			QVERIFY(def4.setContent(QStringLiteral(
				R"(<definition type="element" link_type="simple" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">four_pin</name></names>
<description><line x1="-10" y1="-10" x2="10" y2="-10"/>
<terminal x="-10" y="-10" orientation="w" name="11" uuid="00000000-0000-4000-8000-000000000021"/>
<terminal x="-10" y="10" orientation="w" name="13" uuid="00000000-0000-4000-8000-000000000022"/>
<terminal x="10" y="-10" orientation="e" name="12" uuid="00000000-0000-4000-8000-000000000023"/>
<terminal x="10" y="10" orientation="e" name="14" uuid="00000000-0000-4000-8000-000000000024"/></description></definition>)")));
			QVERIFY(project.embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"), QStringLiteral("four_pin"), def4.documentElement()));

			auto place = [&](const QString &name) -> Element * {
				int state = 0;
				auto *el = new Element(
					ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), &project),
					nullptr, &state);
				if (state) {
					delete el;
					return nullptr;
				}
				diagram->addItem(el);
				return el;
			};

			Element *src = place(QStringLiteral("two_pin"));
			Element *dstSame = place(QStringLiteral("two_pin"));
			Element *dstFour = place(QStringLiteral("four_pin"));
			QVERIFY(src && dstSame && dstFour);
			QCOMPARE(src->terminals().size(), 2);
			QCOMPARE(dstSame->terminals().size(), 2);
			QCOMPARE(dstFour->terminals().size(), 4);

			// Style source terminals (west & east distinctly)
			QFont westFont(QStringLiteral("Sans Serif"), 11, QFont::Bold);
			QFont eastFont(QStringLiteral("Sans Serif"), 9, QFont::Normal, true);
			{
				Terminal *tw = src->terminals().at(0);
				TerminalLabel lw = tw->label();
				lw.m_show_name = true;
				lw.m_label_font = westFont;
				lw.m_label_color = Qt::darkRed;
				lw.m_label_frame = true;
				lw.m_label_rotation = 90.0;
				lw.m_label_halignment = Qt::AlignRight;
				lw.m_label_valignment = Qt::AlignTop;
				lw.m_label_pos = QPointF(-6.0, -4.0);
				src->setTerminalLabel(tw->stableUuid(), lw);

				Terminal *te = src->terminals().at(1);
				TerminalLabel le = te->label();
				le.m_show_name = true;
				le.m_label_font = eastFont;
				le.m_label_color = Qt::darkBlue;
				le.m_label_frame = false;
				le.m_label_rotation = 0.0;
				le.m_label_pos = QPointF(6.0, 4.0);
				src->setTerminalLabel(te->stableUuid(), le);
			}

			// Give dstSame custom terminal names that must be preserved
			{
				Terminal *t0 = dstSame->terminals().at(0);
				TerminalLabel l0 = t0->label();
				l0.m_name = QStringLiteral("A1");
				dstSame->setTerminalLabel(t0->stableUuid(), l0);

				Terminal *t1 = dstSame->terminals().at(1);
				TerminalLabel l1 = t1->label();
				l1.m_name = QStringLiteral("A2");
				dstSame->setTerminalLabel(t1->stableUuid(), l1);
			}

			const ElementTextFormatPattern pattern = ElementTextFormatPattern::fromElement(src);
			QVERIFY(pattern.isValid());
			QCOMPARE(pattern.terminalLabels().size(), 2);

			QUndoStack stack;
			stack.push(new ApplyElementTextFormatCommand({dstSame, dstFour}, pattern));

			// Same-count target gets 1:1 terminal label formatting while preserving custom names
			const TerminalLabel appliedW = dstSame->terminals().at(0)->label();
			QCOMPARE(appliedW.m_name, QStringLiteral("A1"));
			QCOMPARE(appliedW.m_show_name, true);
			QCOMPARE(appliedW.m_label_font, westFont);
			QCOMPARE(appliedW.m_label_color, QColor(Qt::darkRed));
			QCOMPARE(appliedW.m_label_frame, true);
			QCOMPARE(appliedW.m_label_rotation, 90.0);
			QCOMPARE(appliedW.m_label_halignment, Qt::AlignRight);
			QCOMPARE(appliedW.m_label_valignment, Qt::AlignTop);
			QCOMPARE(appliedW.m_label_pos, QPointF(-6.0, -4.0));

			const TerminalLabel appliedE = dstSame->terminals().at(1)->label();
			QCOMPARE(appliedE.m_name, QStringLiteral("A2"));
			QCOMPARE(appliedE.m_show_name, true);
			QCOMPARE(appliedE.m_label_font, eastFont);
			QCOMPARE(appliedE.m_label_color, QColor(Qt::darkBlue));
			QCOMPARE(appliedE.m_label_pos, QPointF(6.0, 4.0));

			// Different-count target matches by orientation and preserves all 4 terminal names
			auto findTerminalByName = [](Element *el, const QString &name) -> Terminal * {
				for (Terminal *t : el->terminals()) {
					if (t && t->label().m_name == name) {
						return t;
					}
				}
				return nullptr;
			};
			Terminal *t11 = findTerminalByName(dstFour, QStringLiteral("11"));
			Terminal *t13 = findTerminalByName(dstFour, QStringLiteral("13"));
			Terminal *t12 = findTerminalByName(dstFour, QStringLiteral("12"));
			Terminal *t14 = findTerminalByName(dstFour, QStringLiteral("14"));
			QVERIFY(t11 && t13 && t12 && t14);
			QCOMPARE(t11->label().m_label_font, westFont);
			QCOMPARE(t11->label().m_label_pos, QPointF(-6.0, -4.0));
			QCOMPARE(t13->label().m_label_font, westFont);
			QCOMPARE(t13->label().m_label_pos, QPointF(-6.0, -4.0));
			QCOMPARE(t12->label().m_label_font, eastFont);
			QCOMPARE(t12->label().m_label_pos, QPointF(6.0, 4.0));
			QCOMPARE(t14->label().m_label_font, eastFont);
			QCOMPARE(t14->label().m_label_pos, QPointF(6.0, 4.0));

			// Single Undo restores original labels and removes overrides on dstFour
			stack.undo();
			QCOMPARE(dstSame->terminals().at(0)->label().m_name, QStringLiteral("A1"));
			QCOMPARE(dstSame->terminals().at(0)->label().m_show_name, false);
			QCOMPARE(dstSame->terminals().at(1)->label().m_name, QStringLiteral("A2"));
			QCOMPARE(dstSame->terminals().at(1)->label().m_show_name, false);
			QVERIFY(dstFour->terminalLabels().isEmpty());
			QCOMPARE(dstFour->terminals().at(0)->label().m_show_name, false);
		}
};

QTEST_MAIN(tst_formatpainter)
#include "tst_formatpainter.moc"
