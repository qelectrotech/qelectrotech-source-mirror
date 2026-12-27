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

#include "shapegraphicsitempropertieswidget.h"
#include "../drawinglayers/drawinglayers.h"
#include "../qetproject.h"
#include "../qetunits.h"
#include "../utils/linewidthbox.h"
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <diagram.h>
#include <lastusedstyle.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <ui_shapegraphicsitempropertieswidget.h>

#include <QHash>

namespace {

/**
	Return true only when @a box holds a value different from what @a box
	itself displays for @a raw_value (after clamping and rounding to its
	decimal places). Prevents untouched geometry fields from snapping
	diagonal or sub-precision shapes onto rounded values when another
	property is applied.
*/
bool spinBoxDiffersFrom(const QDoubleSpinBox *box, qreal raw_value)
{
	const qreal clamped = qBound(box->minimum(), raw_value, box->maximum());
	const qreal displayed = box->valueFromText(box->textFromValue(clamped));
	return qAbs(box->value() - displayed) > 1e-6;
}

} // namespace

/**
	@brief ShapeGraphicsItemPropertiesWidget::ShapeGraphicsItemPropertiesWidget
	Constructor
	@param item : shape to edit
	@param parent : parent widget
*/
ShapeGraphicsItemPropertiesWidget::ShapeGraphicsItemPropertiesWidget(QetShapeItem *item, QWidget *parent) :
	PropertiesEditorWidget(parent),
	ui(new Ui::ShapeGraphicsItemPropertiesWidget),
	m_shape(nullptr)
{
	ui->setupUi(this);
	auto* layer_box	   = new QGroupBox(tr("Layer"), this);
	auto* layer_layout = new QHBoxLayout(layer_box);
	m_layer_cb		   = new QComboBox(layer_box);
	m_layer_cb->setObjectName(QStringLiteral("shapeLayerComboBox"));
	layer_layout->addWidget(m_layer_cb);
	ui->verticalLayout->addWidget(layer_box);
	m_width_presets = LineWidthBox::addPresets(ui->m_size_dsb, this);
	setItem(item);
}

ShapeGraphicsItemPropertiesWidget::ShapeGraphicsItemPropertiesWidget(QList<QetShapeItem *> items_list, QWidget *parent) :
	PropertiesEditorWidget (parent),
	ui(new Ui::ShapeGraphicsItemPropertiesWidget)
{
	ui->setupUi(this);
	auto* layer_box	   = new QGroupBox(tr("Layer"), this);
	auto* layer_layout = new QHBoxLayout(layer_box);
	m_layer_cb		   = new QComboBox(layer_box);
	m_layer_cb->setObjectName(QStringLiteral("shapeLayerComboBox"));
	layer_layout->addWidget(m_layer_cb);
	ui->verticalLayout->addWidget(layer_box);
	m_width_presets = LineWidthBox::addPresets(ui->m_size_dsb, this);
	setItems(items_list);
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::~ShapeGraphicsItemPropertiesWidget
	Destructor
*/
ShapeGraphicsItemPropertiesWidget::~ShapeGraphicsItemPropertiesWidget()
{
	delete ui;
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::setItem
	Set shape as the current edited item
	@param shape
*/
void ShapeGraphicsItemPropertiesWidget::setItem(QetShapeItem *shape)
{
	if (m_shape != shape) {
		clearEditConnection();
	}
	if (!shape) {
		return;
	}

	m_shape = shape;
	ui->m_close_polygon->setVisible(m_shape->shapeType() == QetShapeItem::Polygon
			|| m_shape->shapeType() == QetShapeItem::Path);
	ui->m_filling_gb->setHidden(m_shape->shapeType() == QetShapeItem::Line);

	updateUi();
	setUpEditConnection();
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::setItems
	Set a list of shapes to be edited
	@param shapes_list
*/
void ShapeGraphicsItemPropertiesWidget::setItems(QList<QetShapeItem *> shapes_list)
{
	clearEditConnection();
	m_shapes_list.clear();
	m_shape = nullptr;

	if (shapes_list.isEmpty()) {
		updateUi();
	}
	else if (shapes_list.size() == 1)
	{
		setItem(shapes_list.first());
	}
	else
	{
		for (QetShapeItem *shape : shapes_list) {
			m_shapes_list.append(QPointer<QetShapeItem>(shape));
		}
		updateUi();
	}
	setUpEditConnection();
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::apply
	Apply the current change, by pushing an undo command to the
	undo stack of the shape diagram.
*/
void ShapeGraphicsItemPropertiesWidget::apply()
{
	Diagram *d = nullptr;

	if (m_shape && m_shape->diagram()) {
		d = m_shape->diagram();
	}
	else if (!m_shapes_list.isEmpty())
	{
		for (QPointer<QetShapeItem> qsi : m_shapes_list)
		{
			if (!qsi)
				continue;
			if (qsi->diagram()) {
				d = qsi->diagram();
				break;
			}
		}
	}

	if (d)
	{
		QUndoCommand *undo = associatedUndo();
		if (undo) {
			d->undoStack().push(undo);
		}
	}
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::reset
	Reset the change
*/
void ShapeGraphicsItemPropertiesWidget::reset()
{
	updateUi();
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::associatedUndo
	@return an undo command that represent the change edited by this widget.
	The returned undo command is a QPropertyUndoCommand with the properties "pen".
	If there isn't change, return nullptr
*/
QUndoCommand* ShapeGraphicsItemPropertiesWidget::associatedUndo() const
{
	if (m_live_edit)
	{
			//One shape is edited
		if (m_shapes_list.isEmpty())
		{
			QPropertyUndoCommand *undo = nullptr;

			//Geometry
			const bool hasGeometry = (m_shape->shapeType() == QetShapeItem::Line
					|| m_shape->shapeType() == QetShapeItem::Rectangle
					|| m_shape->shapeType() == QetShapeItem::Ellipse);
			if (hasGeometry)
			{
				if (m_shape->shapeType() == QetShapeItem::Line)
				{
					const QLineF old_line = m_shape->line();
					if (spinBoxDiffersFrom(ui->m_geom_dim1_dsb, old_line.length()))
					{
						QLineF new_line = old_line;
						new_line.setLength(ui->m_geom_dim1_dsb->value());

						if (new_line != old_line)
						{
							undo = new QPropertyUndoCommand(m_shape, "line", old_line, new_line);
							undo->setText(tr("Change the length of a line"));
						}
					}
				}
				else
				{
					const QRectF old_rect = m_shape->rect().normalized();
					const bool isEllipse = (m_shape->shapeType() == QetShapeItem::Ellipse);
					const qreal old_dim1 = isEllipse ? old_rect.width() / 2.0 : old_rect.width();
					const qreal old_dim2 = isEllipse ? old_rect.height() / 2.0 : old_rect.height();
					const bool dim1_changed = spinBoxDiffersFrom(ui->m_geom_dim1_dsb, old_dim1);
					const bool dim2_changed = spinBoxDiffersFrom(ui->m_geom_dim2_dsb, old_dim2);
					if (dim1_changed || dim2_changed)
					{
						const qreal new_width = dim1_changed
								? (isEllipse ? ui->m_geom_dim1_dsb->value() * 2.0 : ui->m_geom_dim1_dsb->value())
								: old_rect.width();
						const qreal new_height = dim2_changed
								? (isEllipse ? ui->m_geom_dim2_dsb->value() * 2.0 : ui->m_geom_dim2_dsb->value())
								: old_rect.height();
						// Anchored on the shape's own current top-left, not
						// re-centered -- matches how the resize handle itself
						// behaves (the opposite corner stays put while the
						// dragged one moves), so typing a width/height here
						// and dragging a handle agree on what "resizing" means.
						const QRectF new_rect(old_rect.topLeft(), QSizeF(new_width, new_height));

						if (new_rect != old_rect)
						{
							undo = new QPropertyUndoCommand(m_shape, "rect", old_rect, new_rect);
							undo->setText(tr("Change the size of a shape"));
						}
					}
				}

				const qreal old_angle = m_shape->rotation();
				const qreal new_angle = ui->m_geom_angle_dsb->value();
				if (qAbs(old_angle - new_angle) > 0.05)
				{
					if (undo)
						new QPropertyUndoCommand(m_shape, "rotation", old_angle, new_angle, undo);
					else
					{
						undo = new QPropertyUndoCommand(m_shape, "rotation", old_angle, new_angle);
						undo->setText(tr("Change the angle of a shape"));
					}
				}
			}

			QPen old_pen = m_shape->pen();
			QPen new_pen = old_pen;

			new_pen.setStyle(Qt::PenStyle(ui->m_style_cb->currentIndex() + 1));
			new_pen.setWidthF(widthPx());

			if (ui->m_style_cb->currentIndex() ==5) {
				new_pen.setDashPattern( QVector<qreal>() << 10 << 10 );
				new_pen.setStyle( Qt::CustomDashLine );
			}
				//painter.setPen( new_pen );
			new_pen.setColor(ui->m_color_kpb->color());

			if (new_pen != old_pen)
			{
				if (undo)
					new QPropertyUndoCommand(m_shape, "pen", old_pen, new_pen, undo);
				else
				{
					undo = new QPropertyUndoCommand(m_shape, "pen", old_pen, new_pen);
					undo->setText(tr("Edit line of a form"));
				}
				LastUsedStyle::setShapePen(new_pen);
			}

			QBrush old_brush = m_shape->brush();
			QBrush new_brush = old_brush;
			new_brush.setStyle(Qt::BrushStyle(ui->m_brush_style_cb->currentIndex()));
			new_brush.setColor(ui->m_brush_color_kpb->color());

			if (new_brush != old_brush)
			{
				if (undo)
					new QPropertyUndoCommand(m_shape, "brush", old_brush, new_brush, undo);
				else
				{
					undo = new QPropertyUndoCommand(m_shape, "brush", old_brush, new_brush);
					undo->setText(tr("Edit filling a form"));
				}
				LastUsedStyle::setShapeBrush(new_brush);
			}

			if (ui->m_close_polygon->isChecked() != m_shape->isClosed())
			{
				if (undo)
					new QPropertyUndoCommand(m_shape, "close", m_shape->isClosed(), ui->m_close_polygon->isChecked(), undo);
				else
				{
					undo = new QPropertyUndoCommand(m_shape, "close", m_shape->isClosed(), ui->m_close_polygon->isChecked(), undo);
					undo->setText(tr("Close the polygon"));
				}
			}

			if (m_layer_cb && m_shape)
			{
				const QString new_layer = m_layer_cb->currentData().toString();
				if (new_layer != m_shape->layer())
				{
					if (m_shape->diagram() && m_shape->diagram()->project()
						&& ! new_layer.isEmpty())
					{
						m_shape->diagram()->project()->ensureDrawingLayer(
							new_layer);
					}
					if (undo)
						new QPropertyUndoCommand(
							m_shape,
							"layer",
							QVariant(m_shape->layer()),
							QVariant(new_layer),
							undo);
					else
					{
						undo = new QPropertyUndoCommand(
							m_shape,
							"layer",
							QVariant(m_shape->layer()),
							QVariant(new_layer));
						undo->setText(tr("Change the layer of a shape"));
					}
				}
			}
			return undo;
		}
		else if (!m_shapes_list.isEmpty()) //seberal shapes are edited
		{
			QUndoCommand *parent_undo = nullptr;
			QetShapeItem *shape_ = firstShape();
			if (!shape_)
				return nullptr;

				//Pen
			QHash <QetShapeItem *, QPen> pen_H;

			if (ui->m_style_cb->currentIndex() != -1 &&
				Qt::PenStyle(ui->m_style_cb->currentIndex() + 1) != shape_->pen().style())
			{
				for (QPointer<QetShapeItem> qsi : m_shapes_list)
				{
					if (!qsi)
						continue;
					QPen pen = qsi->pen();

					if (ui->m_style_cb->currentIndex() ==5) {
						pen.setDashPattern( QVector<qreal>() << 10 << 10 );
						pen.setStyle( Qt::CustomDashLine );
					} else {
						pen.setStyle(Qt::PenStyle(ui->m_style_cb->currentIndex() + 1));
					}
					pen_H.insert(qsi, pen);
				}
			}

			if (ui->m_size_dsb->value() > 0 &&
				widthPx() != shape_->pen().widthF())
			{
				for (QPointer<QetShapeItem> qsi : m_shapes_list)
				{
					if (!qsi)
						continue;
					QPen pen = pen_H.contains(qsi) ? pen_H.value(qsi) : qsi->pen();
					pen.setWidthF(widthPx());
					pen_H.insert(qsi, pen);
				}
			}

			QColor c =ui->m_color_kpb->color();
			if (c != QPalette().color(QPalette::Button) && shape_->pen().color() != c)
			{
				for (QPointer<QetShapeItem> qsi : m_shapes_list)
				{
					if (!qsi)
						continue;
					QPen pen = pen_H.contains(qsi) ? pen_H.value(qsi) : qsi->pen();
					pen.setColor(c);
					pen_H.insert(qsi, pen);
				}
			}

			for (QPointer<QetShapeItem> qsi : pen_H.keys())
			{
				if (!parent_undo) {
					parent_undo = new QUndoCommand(tr("Modify a simple form"));
				}
				new QPropertyUndoCommand(qsi, "pen", qsi->pen(), pen_H.value(qsi), parent_undo);
			}

				//Brush
			QHash <QetShapeItem *, QBrush> brush_H;
			if (ui->m_brush_style_cb->currentIndex() != -1 &&
				shape_->brush().style() != Qt::BrushStyle(ui->m_brush_style_cb->currentIndex()))
			{
				for (QPointer<QetShapeItem> qsi : m_shapes_list)
				{
					if (!qsi)
						continue;
					QBrush brush = qsi->brush();
					brush.setStyle(Qt::BrushStyle(ui->m_brush_style_cb->currentIndex()));
					brush_H.insert(qsi, brush);
				}
			}

			c = ui->m_brush_color_kpb->color();
			if (c != QPalette().color(QPalette::Button) && shape_->brush().color() != c)
			{
				for (QPointer<QetShapeItem> qsi : m_shapes_list)
				{
					if (!qsi)
						continue;
					QBrush brush = brush_H.contains(qsi) ? brush_H.value(qsi) : qsi->brush();
					brush.setColor(c);
					brush_H.insert(qsi, brush);
				}
			}

			for (QPointer<QetShapeItem> qsi : brush_H.keys())
			{
				if (!parent_undo) {
					parent_undo = new QUndoCommand(tr("Modify a simple form"));
				}

				new QPropertyUndoCommand(qsi, "brush", qsi->brush(), brush_H.value(qsi), parent_undo);
			}

			if (m_layer_cb)
			{
				const QString new_layer = m_layer_cb->currentData().toString();
				Diagram*	  d			= nullptr;
				for (QPointer<QetShapeItem> qsi : m_shapes_list)
				{
					if (qsi && qsi->diagram())
					{
						d = qsi->diagram();
						break;
					}
				}
				if (d && d->project() && ! new_layer.isEmpty())
				{
					d->project()->ensureDrawingLayer(new_layer);
				}
				for (QPointer<QetShapeItem> qsi : m_shapes_list)
				{
					if (qsi && qsi->layer() != new_layer)
					{
						if (! parent_undo)
							parent_undo = new QUndoCommand(
								tr("Change the layer of multiple shapes"));
						new QPropertyUndoCommand(
							qsi.data(),
							"layer",
							QVariant(qsi->layer()),
							QVariant(new_layer),
							parent_undo);
					}
				}
			}
			return parent_undo;
		}
	}
		//In mode not live edit, only one shape can be edited
	else if (m_shapes_list.isEmpty())
	{
		if (!m_shape)
			return nullptr;

		QUndoCommand *undo = new QUndoCommand(tr("Modify the properties of a simple form"));

		//Geometry
		const bool hasGeometry = (m_shape->shapeType() == QetShapeItem::Line
				|| m_shape->shapeType() == QetShapeItem::Rectangle
				|| m_shape->shapeType() == QetShapeItem::Ellipse);
		if (hasGeometry)
		{
			if (m_shape->shapeType() == QetShapeItem::Line)
			{
				const QLineF old_line = m_shape->line();
				if (spinBoxDiffersFrom(ui->m_geom_dim1_dsb, old_line.length()))
				{
					QLineF new_line = old_line;
					new_line.setLength(ui->m_geom_dim1_dsb->value());

					if (new_line != old_line) {
						new QPropertyUndoCommand(m_shape, "line", old_line, new_line, undo);
					}
				}
			}
			else
			{
				const QRectF old_rect = m_shape->rect().normalized();
				const bool isEllipse = (m_shape->shapeType() == QetShapeItem::Ellipse);
				const qreal old_dim1 = isEllipse ? old_rect.width() / 2.0 : old_rect.width();
				const qreal old_dim2 = isEllipse ? old_rect.height() / 2.0 : old_rect.height();
				const bool dim1_changed = spinBoxDiffersFrom(ui->m_geom_dim1_dsb, old_dim1);
				const bool dim2_changed = spinBoxDiffersFrom(ui->m_geom_dim2_dsb, old_dim2);
				if (dim1_changed || dim2_changed)
				{
					const qreal new_width = dim1_changed
							? (isEllipse ? ui->m_geom_dim1_dsb->value() * 2.0 : ui->m_geom_dim1_dsb->value())
							: old_rect.width();
					const qreal new_height = dim2_changed
							? (isEllipse ? ui->m_geom_dim2_dsb->value() * 2.0 : ui->m_geom_dim2_dsb->value())
							: old_rect.height();
					const QRectF new_rect(old_rect.topLeft(), QSizeF(new_width, new_height));

					if (new_rect != old_rect) {
						new QPropertyUndoCommand(m_shape, "rect", old_rect, new_rect, undo);
					}
				}
			}

			const qreal old_angle = m_shape->rotation();
			const qreal new_angle = ui->m_geom_angle_dsb->value();
			if (qAbs(old_angle - new_angle) > 0.05) {
				new QPropertyUndoCommand(m_shape, "rotation", old_angle, new_angle, undo);
			}
		}

		QPen old_pen = m_shape->pen();
		QPen new_pen = old_pen;

		new_pen.setStyle(Qt::PenStyle(ui->m_style_cb->currentIndex() + 1));
		new_pen.setWidthF(widthPx());

		if (ui->m_style_cb->currentIndex() ==5) {
			new_pen.setDashPattern( QVector<qreal>() << 10 << 10 );
			new_pen.setStyle( Qt::CustomDashLine );
		}
			//painter.setPen( new_pen );
		new_pen.setColor(ui->m_color_kpb->color());

		if (new_pen != old_pen) {
			new QPropertyUndoCommand(m_shape, "pen", old_pen, new_pen, undo);
			LastUsedStyle::setShapePen(new_pen);
		}

		QBrush old_brush = m_shape->brush();
		QBrush new_brush = old_brush;
		new_brush.setStyle(Qt::BrushStyle(ui->m_brush_style_cb->currentIndex()));
		new_brush.setColor(ui->m_brush_color_kpb->color());

		if (new_brush != old_brush) {
			new QPropertyUndoCommand(m_shape, "brush", old_brush, new_brush, undo);
			LastUsedStyle::setShapeBrush(new_brush);
		}

		if (ui->m_close_polygon->isChecked() != m_shape->isClosed()) {
			new QPropertyUndoCommand(m_shape, "close", m_shape->isClosed(), ui->m_close_polygon->isChecked(), undo);
		}

		if (m_layer_cb && m_shape)
		{
			const QString new_layer = m_layer_cb->currentData().toString();
			if (new_layer != m_shape->layer())
			{
				if (m_shape->diagram() && m_shape->diagram()->project()
					&& ! new_layer.isEmpty())
				{
					m_shape->diagram()->project()->ensureDrawingLayer(
						new_layer);
				}
				new QPropertyUndoCommand(
					m_shape,
					"layer",
					QVariant(m_shape->layer()),
					QVariant(new_layer),
					undo);
			}
		}
		if (undo->childCount()) {
			return undo;
		} else {
			delete undo;
			return nullptr;
		}
	}
	return nullptr;
}

/**
	@return the shape being edited, the first one of a selection
*/
QetShapeItem *ShapeGraphicsItemPropertiesWidget::firstShape() const
{
	if (m_shape)
		return m_shape;
	for (const QPointer<QetShapeItem> &qsi : m_shapes_list) {
		if (qsi)
			return qsi;
	}
	return nullptr;
}

/**
	@return the pixels per millimetre of the project of the shape(s) being
	edited when it is drawn to scale (the first shape of a selection), 0 for
	a pixel project or a shape that is not on a folio
*/
qreal ShapeGraphicsItemPropertiesWidget::pxPerMm() const
{
	const QetShapeItem *shape = firstShape();
	if (!shape || !shape->diagram() || !shape->diagram()->project())
		return 0;
	return shape->diagram()->project()->paperPxPerMm();
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::setWidthInMm
	In a project drawn to scale the width of the line is shown and typed
	in mm, with the ISO 128-20 series as presets; what is stored stays px
	(10 / M px per mm). Elsewhere it is px as it always was.
	@param px_per_mm : QETProject::paperPxPerMm(), 0 for px
*/
void ShapeGraphicsItemPropertiesWidget::setWidthInMm(qreal px_per_mm)
{
	if (qFuzzyCompare(1 + px_per_mm, 1 + m_px_per_mm))
		return;
	m_px_per_mm = px_per_mm;
	LineWidthBox::configure(ui->m_size_dsb, m_width_presets, px_per_mm, 0.2, 50, 1);
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::showWidth
	@param px : the width of the pen, stored in px
*/
void ShapeGraphicsItemPropertiesWidget::showWidth(qreal px)
{
	LineWidthBox::setPx(ui->m_size_dsb, m_px_per_mm, px);
}

/**
	@return the width typed, in px. The box shows mm with two decimals, so a
	width stored in px that does not fit them (1 px at M = 3 is 0.33 mm) is
	kept as it is until the user types another.
*/
qreal ShapeGraphicsItemPropertiesWidget::widthPx() const
{
	const QetShapeItem *shape = firstShape();
	return LineWidthBox::px(ui->m_size_dsb, m_px_per_mm,
							shape ? shape->pen().widthF() : 0);
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::updateUi
*/
void ShapeGraphicsItemPropertiesWidget::updateUi()
{
	if (!m_shape && m_shapes_list.isEmpty()) {
		return;
	}

		//Disconnect every connections of editor widgets
		//to avoid an unwanted edition (QSpinBox emit valueChanged no matter if changer by user or by program)
	clearEditConnection();
	setWidthInMm(pxPerMm());

	if (m_shape)
	{
		//Geometry
		const bool hasGeometry = (m_shape->shapeType() == QetShapeItem::Line
				|| m_shape->shapeType() == QetShapeItem::Rectangle
				|| m_shape->shapeType() == QetShapeItem::Ellipse);
		ui->m_geometry_gb->setVisible(hasGeometry);
		if (hasGeometry)
		{
			ui->m_geom_angle_dsb->setValue(m_shape->rotation());

			if (m_shape->shapeType() == QetShapeItem::Line)
			{
				ui->m_geom_dim1_label->setText(tr("Length"));
				ui->m_geom_dim1_dsb->setValue(m_shape->line().length());
				ui->m_geom_dim2_label->setVisible(false);
				ui->m_geom_dim2_dsb->setVisible(false);
			}
			else
			{
				const QRectF r = m_shape->rect().normalized();
				const bool isEllipse = (m_shape->shapeType() == QetShapeItem::Ellipse);
				ui->m_geom_dim1_label->setText(isEllipse ? tr("X radius") : tr("Width"));
				ui->m_geom_dim2_label->setText(isEllipse ? tr("Y radius") : tr("Height"));
				ui->m_geom_dim1_dsb->setValue(isEllipse ? r.width() / 2.0 : r.width());
				ui->m_geom_dim2_dsb->setValue(isEllipse ? r.height() / 2.0 : r.height());
				ui->m_geom_dim2_label->setVisible(true);
				ui->m_geom_dim2_dsb->setVisible(true);
			}
		}

		//Pen
		ui->m_style_cb->setCurrentIndex(static_cast<int>(m_shape->pen().style()) - 1);
		showWidth(m_shape->pen().widthF());
		ui->m_color_kpb->setColor(m_shape->pen().color());
		ui->m_color_kpb->setColor(m_shape->pen().color());

		//Brush
		if (m_shape->shapeType() == QetShapeItem::Polygon || m_shape->shapeType() == QetShapeItem::Path)
			ui->m_filling_gb->setVisible(m_shape->isClosed());

		ui->m_brush_style_cb->setCurrentIndex(static_cast<int>(m_shape->brush().style()));
		ui->m_brush_color_kpb->setColor(m_shape->brush().color());

		ui->m_lock_pos_cb->setChecked(!m_shape->isMovable());
		ui->m_close_polygon->setChecked(m_shape->isClosed());
	}
	else if (m_shapes_list.size() >= 2)
	{
		ui->m_geometry_gb->setVisible(false);
		ui->m_close_polygon->setHidden(true);
		bool same = true;
			//Pen
		Qt::PenStyle ps = m_shapes_list.first()->pen().style();
		for (QetShapeItem *qsi : m_shapes_list) {
			if (qsi->pen().style() != ps) {
				same = false;
				break;
			}
		}
		ui->m_style_cb->setCurrentIndex(same ? static_cast<int>(ps) - 1 : -1);

		same = true;
		qreal pw = m_shapes_list.first()->pen().widthF();
		for (QetShapeItem *qsi : m_shapes_list) {
			if (qsi->pen().widthF() != pw) {
				same = false;
				break;
			}
		}
		if (same)
			showWidth(pw);
		else
			LineWidthBox::setMixed(ui->m_size_dsb, m_px_per_mm);

		same = true;
		QColor pc = m_shapes_list.first()->pen().color();
		for (QetShapeItem *qsi : m_shapes_list) {
			if (qsi->pen().color() != pc) {
				same = false;
				break;
			}
		}
		ui->m_color_kpb->setColor(same ? pc : QColor());

			//Brush
		ui->m_filling_gb->setVisible(true);

		same = true;
		Qt::BrushStyle bs = m_shapes_list.first()->brush().style();
		for (QetShapeItem *qsi : m_shapes_list) {
			if (qsi->brush().style() != bs) {
				same = false;
				break;
			}
		}
		ui->m_brush_style_cb->setCurrentIndex(same ? static_cast<int>(bs) : -1);

		same = true;
		QColor bc = m_shapes_list.first()->brush().color();
		for (QetShapeItem *qsi : m_shapes_list) {
			if (qsi->brush().color() != bc) {
				same = false;
				break;
			}
		}
		ui->m_brush_color_kpb->setColor(same ? bc : QColor());

		ui->m_lock_pos_cb->setChecked(false);
		ui->m_close_polygon->setChecked(false);
	}

	if (m_layer_cb)
	{
		m_layer_cb->blockSignals(true);
		m_layer_cb->clear();
		m_layer_cb->addItem(tr("<None>"), QString());
		Diagram*		   d = m_shape ?
								   m_shape->diagram() :
								   (! m_shapes_list.isEmpty() && m_shapes_list.first() ?
										m_shapes_list.first()->diagram() :
										nullptr);
		DrawingLayers::Set dlayers;
		if (d && d->project()) { dlayers = d->project()->drawingLayers(); }
		for (const auto& pair : DrawingLayers::availableLayerChoices(dlayers))
		{
			const QString label =
				pair.second.isEmpty() ?
					pair.first :
					QStringLiteral("%1 - %2").arg(pair.first, pair.second);
			m_layer_cb->addItem(label, pair.first);
		}
		const QString cur_layer =
			m_shape ? m_shape->layer() :
					  (! m_shapes_list.isEmpty() && m_shapes_list.first() ?
						   m_shapes_list.first()->layer() :
						   QString());
		const int idx = m_layer_cb->findData(cur_layer);
		if (idx >= 0) m_layer_cb->setCurrentIndex(idx);
		else
			m_layer_cb->setCurrentIndex(0);
		m_layer_cb->blockSignals(false);
	}
	setUpEditConnection();
}

/**
	@brief ShapeGraphicsItemPropertiesWidget::setLiveEdit
	@param live_edit
	@return always true
*/
bool ShapeGraphicsItemPropertiesWidget::setLiveEdit(bool live_edit)
{
	if (live_edit == m_live_edit) {
		return true;
	}
	m_live_edit = live_edit;

	if (m_live_edit) {
		setUpEditConnection();
	} else {
		clearEditConnection();
	}
	return true;
}

/**
 * @brief ShapeGraphicsItemPropertiesWidget::setUpEditConnection
 * Disconnect the previous connection, and reconnect the connection between
 * the editors widgets and void ShapeGraphicsItemPropertiesWidget::apply function
*/
void ShapeGraphicsItemPropertiesWidget::setUpEditConnection()
{
	clearEditConnection();

	if (!m_live_edit) {
		return;
	}

	if (m_shape || !m_shapes_list.isEmpty())
	{
		m_edit_connection << connect (ui->m_geom_dim1_dsb, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_geom_dim2_dsb, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_geom_angle_dsb, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_style_cb, QOverload<int>::of(&QComboBox::activated),
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_size_dsb, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_color_kpb, &KColorButton::changed,
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_brush_style_cb, QOverload<int>::of(&QComboBox::activated),
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_brush_color_kpb, &KColorButton::changed,
									  this, &ShapeGraphicsItemPropertiesWidget::apply);

		m_edit_connection << connect (ui->m_close_polygon, &QCheckBox::clicked,
									  this, &ShapeGraphicsItemPropertiesWidget::apply);
		if (m_layer_cb)
		{
			m_edit_connection << connect(
				m_layer_cb,
				QOverload<int>::of(&QComboBox::currentIndexChanged),
				this,
				&ShapeGraphicsItemPropertiesWidget::apply);
		}

		if (m_shape)
		{
			m_edit_connection << connect (m_shape, &QetShapeItem::penChanged,
										  this, &ShapeGraphicsItemPropertiesWidget::updateUi);

			m_edit_connection << connect (m_shape, &QetShapeItem::closeChanged,
										  this, &ShapeGraphicsItemPropertiesWidget::updateUi);

			m_edit_connection << connect (m_shape, &QetShapeItem::brushChanged,
										  this, &ShapeGraphicsItemPropertiesWidget::updateUi);

			m_edit_connection << connect (m_shape, &QetShapeItem::geometryChanged,
										  this, &ShapeGraphicsItemPropertiesWidget::updateUi);

			m_edit_connection << connect (m_shape, &QetShapeItem::transformChanged,
										  this, &ShapeGraphicsItemPropertiesWidget::updateUi);
		}

	}
}

void ShapeGraphicsItemPropertiesWidget::clearEditConnection()
{
	for (const auto &c : std::as_const(m_edit_connection)) {
		disconnect(c);
	}
	m_edit_connection.clear();
}

void ShapeGraphicsItemPropertiesWidget::on_m_lock_pos_cb_clicked()
{
	if (m_shape) {
		m_shape->setMovable(!ui->m_lock_pos_cb->isChecked());
	}
	else if (!m_shapes_list.isEmpty()) {
		for (QPointer<QetShapeItem> qsi : m_shapes_list) {
			qsi->setMovable(!ui->m_lock_pos_cb->isChecked());
		}
	}
}
