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
#include "qetapptest.h"

#include "diagram.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetproject.h"
#include "ui/shapegraphicsitempropertieswidget.h"

#include <QComboBox>
#include <QDoubleSpinBox>

/**
	Discussion #1971, row 5.10: the width of a sheet shape (line, rectangle,
	ellipse, polygon) is shown and typed in mm in a project drawn to scale,
	with the ISO 128-20 widths as presets, and stored in px. A project in px
	is as it was.
*/
class tst_shapewidthmm : public QObject
{
	Q_OBJECT

	static QDoubleSpinBox *sizeBox(ShapeGraphicsItemPropertiesWidget &widget)
	{
		return widget.findChild<QDoubleSpinBox *>(QStringLiteral("m_size_dsb"));
	}

	static QComboBox *presets(ShapeGraphicsItemPropertiesWidget &widget)
	{
		for (QComboBox *box : widget.findChildren<QComboBox *>()) {
			if (box->count() > 1 && box->itemText(0) == QLatin1String("Preset"))
				return box;
		}
		return nullptr;
	}

	static QetShapeItem *rectangle(Diagram *diagram, qreal width_px)
	{
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 30), QetShapeItem::Rectangle);
		diagram->addItem(shape);
		QPen pen = shape->pen();
		pen.setWidthF(width_px);
		shape->setPen(pen);
		return shape;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void pixelProjectShowsPx()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *shape = rectangle(diagram, 1.3);
		ShapeGraphicsItemPropertiesWidget widget(shape);
		QDoubleSpinBox *box = sizeBox(widget);
		QVERIFY(box);
		QVERIFY(box->suffix().isEmpty());
		QCOMPARE(box->decimals(), 1);
		QCOMPARE(box->value(), 1.3);
		QVERIFY(presets(widget));
		QVERIFY(!presets(widget)->isVisibleTo(&widget));
		box->setValue(2.5);
		widget.apply();
		QCOMPARE(shape->pen().widthF(), 2.5);
	}

		/// Applying what was not touched keeps the pen width as it is
	void pixelProjectRoundTrips()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *shape = rectangle(diagram, 1.3);
		ShapeGraphicsItemPropertiesWidget widget(shape);
		widget.apply();
		QCOMPARE(shape->pen().widthF(), 1.3);
	}

	void millimetreProjectShowsMm_data()
	{
		QTest::addColumn<qreal>("module");
		QTest::addColumn<qreal>("preset_px");
		QTest::addColumn<qreal>("shown_mm");
		QTest::newRow("M 2.5") << 2.5 << 2.0 << 0.5;
		QTest::newRow("M 5") << 5.0 << 1.0 << 0.5;
	}

	void millimetreProjectShowsMm()
	{
		QFETCH(qreal, module);
		QFETCH(qreal, preset_px);
		QFETCH(qreal, shown_mm);
		QETProject project;
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(module);
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *shape = rectangle(diagram, 1);
		ShapeGraphicsItemPropertiesWidget widget(shape);
		QDoubleSpinBox *box = sizeBox(widget);
		QVERIFY(box);
		QVERIFY(box->suffix().contains(QLatin1String("mm")));
		QCOMPARE(box->decimals(), 2);
		QCOMPARE(box->singleStep(), 0.05);
		QVERIFY(qAbs(box->value() - 1 / project.pxPerMm()) < 0.005);
		QComboBox *combo = presets(widget);
		QVERIFY(combo);
		QVERIFY(!combo->isHidden());
		const int index = combo->findText(QStringLiteral("0.50 mm"));
		QVERIFY(index > 0);
		combo->setCurrentIndex(index);
		emit combo->activated(index);
		QCOMPARE(box->value(), shown_mm);
		widget.apply();
		QCOMPARE(shape->pen().widthF(), preset_px);
	}

		/// A width that two decimals of mm do not hold is kept when
		/// nothing is typed: 1.3 px at M = 2.5 (4 px per mm) is 0.325 mm, shown 0.33
	void untouchedWidthIsKept()
	{
		QETProject project;
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(2.5);
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *shape = rectangle(diagram, 1.3);
		ShapeGraphicsItemPropertiesWidget widget(shape);
		widget.apply();
		QCOMPARE(shape->pen().widthF(), 1.3);
	}

	void typedMmIsStoredInPx()
	{
		QETProject project;
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(2.5);
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *shape = rectangle(diagram, 1);
		ShapeGraphicsItemPropertiesWidget widget(shape);
		sizeBox(widget)->setValue(0.7);
		widget.apply();
		QVERIFY(qAbs(shape->pen().widthF() - 2.8) < 1e-9);
	}

		/// 0 is no width a drawing can have: Qt draws it as a hairline.
		/// The box stops at 0.1 mm, as the wire box does
	void leastWidthIsKept()
	{
		QETProject project;
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(2.5);
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *shape = rectangle(diagram, 1);
		ShapeGraphicsItemPropertiesWidget widget(shape);
		QDoubleSpinBox *box = sizeBox(widget);
		QCOMPARE(box->minimum(), 0.1);
		box->setValue(0);
		QCOMPARE(box->value(), 0.1);
		widget.apply();
		QVERIFY(qAbs(shape->pen().widthF() - 0.4) < 1e-9);
	}

		/// Different widths read "Various", and applying leaves them alone
	void variousWidthsAreLeftAlone()
	{
		QETProject project;
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(2.5);
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *a = rectangle(diagram, 2);
		QetShapeItem *b = rectangle(diagram, 3);
		ShapeGraphicsItemPropertiesWidget widget(QList<QetShapeItem *>{a, b});
		widget.setLiveEdit(true);
		QDoubleSpinBox *box = sizeBox(widget);
		QVERIFY(!box->specialValueText().isEmpty());
		QCOMPARE(box->value(), 0.0);
		QCOMPARE(box->text(), box->specialValueText());
		if (QUndoCommand *undo = widget.associatedUndo()) {
			undo->redo();
			delete undo;
		}
		QCOMPARE(a->pen().widthF(), 2.0);
		QCOMPARE(b->pen().widthF(), 3.0);
			// A width typed for them all is at least 0.1 mm
		box->setValue(0.05);
		QCOMPARE(box->value(), 0.05);
		if (QUndoCommand *undo = widget.associatedUndo()) {
			undo->redo();
			delete undo;
		}
		QVERIFY(a->pen().widthF() >= 0.4 - 1e-9 && b->pen().widthF() >= 0.4 - 1e-9);
	}

		/// A shape of the selection that is gone is no crash
	void goneShapeOfTheSelection()
	{
		QETProject project;
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(2.5);
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *a = rectangle(diagram, 2);
		QetShapeItem *b = rectangle(diagram, 2);
		ShapeGraphicsItemPropertiesWidget widget(QList<QetShapeItem *>{a, b});
		widget.setLiveEdit(true);
		diagram->removeItem(a);
		delete a;
		sizeBox(widget)->setValue(0.7);
		if (QUndoCommand *undo = widget.associatedUndo()) {
			undo->redo();
			delete undo;
		}
		QVERIFY(qAbs(b->pen().widthF() - 2.8) < 1e-9);
	}

		/// A selection takes its unit from the first shape
	void selectionOfShapes()
	{
		QETProject project;
		project.setScale(QETProject::Scale::Mm);
		project.setModuleMm(2.5);
		Diagram *diagram = project.addNewDiagram();
		QetShapeItem *a = rectangle(diagram, 2);
		QetShapeItem *b = rectangle(diagram, 2);
		ShapeGraphicsItemPropertiesWidget widget(QList<QetShapeItem *>{a, b});
		QCOMPARE(sizeBox(widget)->value(), 0.5);
		QVERIFY(sizeBox(widget)->suffix().contains(QLatin1String("mm")));
	}
};

QET_APP_TEST_MAIN(tst_shapewidthmm)
#include "tst_shapewidthmm.moc"
