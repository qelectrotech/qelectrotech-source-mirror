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

#include <QCheckBox>
#include <QDoubleSpinBox>

class tst_shapepropertiesdialog : public QObject
{
	Q_OBJECT

	static QDoubleSpinBox *dim1Box(ShapeGraphicsItemPropertiesWidget &w)
	{
		return w.findChild<QDoubleSpinBox *>(QStringLiteral("m_geom_dim1_dsb"));
	}

	static QDoubleSpinBox *dim2Box(ShapeGraphicsItemPropertiesWidget &w)
	{
		return w.findChild<QDoubleSpinBox *>(QStringLiteral("m_geom_dim2_dsb"));
	}

	static QDoubleSpinBox *angleBox(ShapeGraphicsItemPropertiesWidget &w)
	{
		return w.findChild<QDoubleSpinBox *>(QStringLiteral("m_geom_angle_dsb"));
	}

	static QCheckBox *closeBox(ShapeGraphicsItemPropertiesWidget &w)
	{
		return w.findChild<QCheckBox *>(QStringLiteral("m_close_polygon"));
	}

	static QDoubleSpinBox *sizeBox(ShapeGraphicsItemPropertiesWidget &w)
	{
		return w.findChild<QDoubleSpinBox *>(QStringLiteral("m_size_dsb"));
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void rectangleResizeInDialogMode()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(10, 20), QPointF(110, 170), QetShapeItem::Rectangle);
		diagram->addItem(shape);

		ShapeGraphicsItemPropertiesWidget widget(shape);
		QVERIFY(!widget.isLiveEdit());
		QCOMPARE(dim1Box(widget)->value(), 100.0);
		QCOMPARE(dim2Box(widget)->value(), 150.0);

		dim1Box(widget)->setValue(240.0);
		dim2Box(widget)->setValue(320.0);
		// Dialog mode must not mutate the shape before Apply is clicked
		QCOMPARE(shape->rect().normalized().size(), QSizeF(100.0, 150.0));

		widget.apply();
		QCOMPARE(shape->rect().normalized().topLeft(), QPointF(10, 20));
		QCOMPARE(shape->rect().normalized().size(), QSizeF(240.0, 320.0));

		diagram->undoStack().undo();
		QCOMPARE(shape->rect().normalized().size(), QSizeF(100.0, 150.0));
	}

	void rectangleAngleInDialogMode()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(100, 50), QetShapeItem::Rectangle);
		diagram->addItem(shape);

		ShapeGraphicsItemPropertiesWidget widget(shape);
		angleBox(widget)->setValue(45.0);
		QCOMPARE(shape->rotation(), 0.0);

		widget.apply();
		QCOMPARE(shape->rotation(), 45.0);

		diagram->undoStack().undo();
		QCOMPARE(shape->rotation(), 0.0);
	}

	void ellipseRadiiInDialogMode()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(80, 40), QetShapeItem::Ellipse);
		diagram->addItem(shape);

		ShapeGraphicsItemPropertiesWidget widget(shape);
		QCOMPARE(dim1Box(widget)->value(), 40.0);
		QCOMPARE(dim2Box(widget)->value(), 20.0);

		dim1Box(widget)->setValue(60.0);
		dim2Box(widget)->setValue(35.0);
		widget.apply();
		QCOMPARE(shape->rect().normalized().size(), QSizeF(120.0, 70.0));
	}

	void lineLengthInDialogMode()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(100, 0), QetShapeItem::Line);
		diagram->addItem(shape);

		ShapeGraphicsItemPropertiesWidget widget(shape);
		QCOMPARE(dim1Box(widget)->value(), 100.0);

		dim1Box(widget)->setValue(250.0);
		QCOMPARE(shape->line().length(), 100.0);

		widget.apply();
		QVERIFY(qAbs(shape->line().length() - 250.0) < 1e-6);
	}

	void polygonCloseInDialogMode()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 0), QetShapeItem::Polygon);
		shape->setPolygon(QPolygonF() << QPointF(0, 0) << QPointF(50, 0) << QPointF(50, 50));
		diagram->addItem(shape);

		ShapeGraphicsItemPropertiesWidget widget(shape);
		QVERIFY(!shape->isClosed());
		closeBox(widget)->setChecked(true);
		QVERIFY(!shape->isClosed());

		widget.apply();
		QVERIFY(shape->isClosed());

		diagram->undoStack().undo();
		QVERIFY(!shape->isClosed());
	}

	void diagonalLineThicknessOnlyPreservesEndpoints()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(300, 300), QPointF(500, 500), QetShapeItem::Line);
		diagram->addItem(shape);

		ShapeGraphicsItemPropertiesWidget widget(shape);
		const int undo_before = diagram->undoStack().count();
		sizeBox(widget)->setValue(3.0);
		widget.apply();

		QCOMPARE(shape->pen().widthF(), 3.0);
		QCOMPARE(shape->line().p1(), QPointF(300, 300));
		QCOMPARE(shape->line().p2(), QPointF(500, 500));
		QCOMPARE(diagram->undoStack().count(), undo_before + 1);
		QCOMPARE(diagram->undoStack().command(undo_before)->childCount(), 1);
	}

	void subPrecisionRectanglePreservedWhenUntouched()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(100.333, 200.0), QetShapeItem::Rectangle);
		diagram->addItem(shape);

		ShapeGraphicsItemPropertiesWidget widget(shape);
		const int undo_before = diagram->undoStack().count();
		// Changing only pen thickness must keep 100.333 untouched
		sizeBox(widget)->setValue(2.5);
		widget.apply();
		QCOMPARE(shape->pen().widthF(), 2.5);
		QCOMPARE(shape->rect().normalized().width(), 100.333);
		QCOMPARE(shape->rect().normalized().height(), 200.0);
		QCOMPARE(diagram->undoStack().count(), undo_before + 1);
		QCOMPARE(diagram->undoStack().command(undo_before)->childCount(), 1);

		// Changing only height must still keep 100.333 untouched
		dim2Box(widget)->setValue(250.0);
		widget.apply();
		QCOMPARE(shape->rect().normalized().width(), 100.333);
		QCOMPARE(shape->rect().normalized().height(), 250.0);
	}

	void cancelDoesNotApplyPenChange()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(100, 50), QetShapeItem::Rectangle);
		diagram->addItem(shape);
		const qreal original_width = shape->pen().widthF();

		ShapeGraphicsItemPropertiesWidget widget(shape);
		QVERIFY(!widget.isLiveEdit());
		const int undo_before = diagram->undoStack().count();
		sizeBox(widget)->setValue(4.0);

		// Dialog mode must not apply pen edits before Apply (covers setUpEditConnection guard)
		QCOMPARE(shape->pen().widthF(), original_width);
		QCOMPARE(diagram->undoStack().count(), undo_before);

		// Simulate Cancel button (PropertiesEditorDialog calls reset())
		widget.reset();
		QCOMPARE(sizeBox(widget)->value(), original_width);
		QCOMPARE(shape->pen().widthF(), original_width);
		QCOMPARE(diagram->undoStack().count(), undo_before);
	}
};

QET_APP_TEST_MAIN(tst_shapepropertiesdialog)
#include "tst_shapepropertiesdialog.moc"
