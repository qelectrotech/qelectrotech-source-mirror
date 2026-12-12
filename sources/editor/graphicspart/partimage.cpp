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
#include "partimage.h"

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <QetGraphicsItemModeler/qetgraphicshandleritem.h>
#include <editor/elementscene.h>
#include <qet.h>

#include <QDomElement>
#include <QGraphicsSceneMouseEvent>
#include <QPainter>
#include <QStyleOptionGraphicsItem>

#include <cmath>

namespace {
/// @return @a value rounded to two decimals, as the other parts save them
qreal round2(qreal value)
{
	return qRound(value * 100.0) / 100.0;
}

/// @return @a angle in [0, 360)
qreal normalized(qreal angle)
{
	qreal a = std::fmod(angle, 360.0);
	if (a < 0) a += 360.0;
	if (qFuzzyCompare(a + 1.0, 361.0)) a = 0;
	return round2(a);
}

/// The four corners of @a r, clockwise from the top left
QVector<QPointF> corners(const QRectF &r)
{
	return {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
}
}

PartImage::PartImage(QETElementEditor *editor, QGraphicsItem *parent) :
	CustomElementGraphicPart(editor, parent)
{}

PartImage::~PartImage()
{
	removeHandler();
}

/**
	@brief PartImage::paint
	Draws the picture, a red outline when selected, and a crossed box when
	there is no picture to draw.
*/
void PartImage::paint(QPainter *painter,
					  const QStyleOptionGraphicsItem *options,
					  QWidget *widget)
{
	Q_UNUSED(options)
	Q_UNUSED(widget)

	if (m_image.isNull()) {
		QPen pen(Qt::gray, 0, Qt::DashLine);
		painter->setPen(pen);
		painter->drawPolygon(outline());
		const QPolygonF o = outline();
		painter->drawLine(o.at(0), o.at(2));
		painter->drawLine(o.at(1), o.at(3));
	} else {
		m_image.draw(*painter, m_rect, m_angle, m_mirrored, m_opacity);
	}

	if (isSelected()) {
		QPen pen(Qt::red, 0, Qt::DashLine);
		painter->setPen(pen);
		painter->setBrush(Qt::NoBrush);
		painter->drawPolygon(outline());
		drawCross(m_rect.center(), painter);
	}

	if (m_hovered)
		drawShadowShape(painter);
}

/**
	@brief PartImage::toXml
	@return the <image> element of this picture, its bytes in base64 as its
	text
*/
const QDomElement PartImage::toXml(QDomDocument &document) const
{
	QDomElement e = document.createElement(xmlName());
	const QPointF top_left = mapToScene(m_rect.topLeft());
	e.setAttribute(QStringLiteral("x"), QString::number(round2(top_left.x())));
	e.setAttribute(QStringLiteral("y"), QString::number(round2(top_left.y())));
	e.setAttribute(QStringLiteral("width"),
				   QString::number(round2(m_rect.width())));
	e.setAttribute(QStringLiteral("height"),
				   QString::number(round2(m_rect.height())));
	e.setAttribute(QStringLiteral("rotation"), QString::number(m_angle));
	if (m_mirrored)
		e.setAttribute(QStringLiteral("mirror"), QStringLiteral("true"));
	if (m_opacity < 1.0)
		e.setAttribute(QStringLiteral("opacity"),
					   QString::number(round2(m_opacity)));
	if (!m_keep_ratio)
		e.setAttribute(QStringLiteral("keep_ratio"), QStringLiteral("false"));
	e.setAttribute(QStringLiteral("format"), m_image.format());
	e.setAttribute(QStringLiteral("uuid"), uuid().toString());
	e.appendChild(document.createTextNode(m_image.base64()));
	return e;
}

/**
	@brief PartImage::fromXml
	Reads this picture from an <image> element, see toXml()
*/
void PartImage::fromXml(const QDomElement &e)
{
		//Reads the uuid; an <image> has no style of its own
	stylesFromXml(e);

	setPos(mapFromScene(e.attribute(QStringLiteral("x"), "0").toDouble(),
						e.attribute(QStringLiteral("y"), "0").toDouble()));
	setRect(QRectF(0, 0,
				   e.attribute(QStringLiteral("width"), "0").toDouble(),
				   e.attribute(QStringLiteral("height"), "0").toDouble())
			.normalized());
	setAngle(e.attribute(QStringLiteral("rotation"), "0").toDouble());
	setMirrored(e.attribute(QStringLiteral("mirror")) == QLatin1String("true"));
	setKeepRatio(e.attribute(QStringLiteral("keep_ratio"))
				 != QLatin1String("false"));
	setImageOpacity(e.attribute(QStringLiteral("opacity"), "1").toDouble());

	m_image = ElementImage::fromXml(e);
	update();
	emit imageChanged();
}

void PartImage::setRect(const QRectF &rect)
{
	if (rect == m_rect) return;
	prepareGeometryChange();
	m_rect = rect;
	adjustHandlerPos();
	emit rectChanged();
}

void PartImage::setAngle(qreal angle)
{
	const qreal a = normalized(angle);
	if (qFuzzyCompare(a + 1.0, m_angle + 1.0)) return;
	prepareGeometryChange();
	m_angle = a;
	adjustHandlerPos();
	emit angleChanged();
}

void PartImage::setMirrored(bool mirrored)
{
	if (mirrored == m_mirrored) return;
	m_mirrored = mirrored;
	update();
	emit mirroredChanged();
}

void PartImage::setKeepRatio(bool keep)
{
	if (keep == m_keep_ratio) return;
	m_keep_ratio = keep;
	emit keepRatioChanged();
}

void PartImage::setImageOpacity(qreal opacity)
{
	const qreal o = qBound(0.0, opacity, 1.0);
	if (qFuzzyCompare(o + 1.0, m_opacity + 1.0)) return;
	m_opacity = o;
	update();
	emit imageOpacityChanged();
}

/**
	@brief PartImage::setImageData
	Replaces the picture by the file @a data (PNG, JPEG or SVG); the box
	stays as it is.
*/
void PartImage::setImageData(const QByteArray &data)
{
	if (data == m_image.data()) return;
	m_image = ElementImage::fromData(data);
	update();
	emit imageChanged();
}

/**
	@brief PartImage::rotateAboutOrigin
	Turns the picture by @a degrees clockwise about the origin of the
	element, as the other parts turn with the selection.
*/
void PartImage::rotateAboutOrigin(qreal degrees)
{
	const QPointF center = mapToScene(m_rect.center());
	moveCenterTo(QTransform().rotate(degrees).map(center));
	setAngle(m_angle + degrees);
}

/**
	@brief PartImage::mirror
	Mirrors the picture left to right about the vertical line @a axis_x
*/
void PartImage::mirror(qreal axis_x)
{
	const QPointF center = mapToScene(m_rect.center());
	moveCenterTo(QPointF(2 * axis_x - center.x(), center.y()));
	setMirrored(!m_mirrored);
	setAngle(-m_angle);
}

/**
	@brief PartImage::flip
	Mirrors the picture top to bottom about the horizontal line @a axis_y:
	the same as mirroring it left to right and turning it half a turn.
*/
void PartImage::flip(qreal axis_y)
{
	const QPointF center = mapToScene(m_rect.center());
	moveCenterTo(QPointF(center.x(), 2 * axis_y - center.y()));
	setMirrored(!m_mirrored);
	setAngle(180 - m_angle);
}

/**
	@brief PartImage::restoreRatio
	Gives the box the proportions of the picture, keeping its centre and
	its longest side.
*/
void PartImage::restoreRatio()
{
	const QSizeF natural = m_image.naturalSize();
	if (natural.isEmpty() || m_rect.isEmpty()) return;
	const qreal longest = qMax(m_rect.width(), m_rect.height());
	QSizeF size = natural.scaled(longest, longest, Qt::KeepAspectRatio);
	QRectF r(QPointF(), size);
	r.moveCenter(m_rect.center());
	setRect(r);
}

QRectF PartImage::sceneGeometricRect() const
{
	return mapToScene(outline()).boundingRect();
}

QPainterPath PartImage::shape() const
{
	QPainterPath path;
	path.addPolygon(outline());
	path.closeSubpath();
	return path;
}

QPainterPath PartImage::shadowShape() const
{
	QPainterPath path;
	path.addPolygon(outline());
	path.closeSubpath();
	QPainterPathStroker pps;
	pps.setWidth(1);
	return pps.createStroke(path);
}

QRectF PartImage::boundingRect() const
{
	const qreal adjust = SHADOWS_HEIGHT / 2 + 1;
	return outline().boundingRect().adjusted(-adjust, -adjust,
											 adjust, adjust);
}

bool PartImage::isUseless() const
{
	return m_image.isNull() || m_rect.isEmpty();
}

/**
	@brief PartImage::startUserTransformation
	Keeps the centre and the size of the picture before the selection it is
	in is resized.
*/
void PartImage::startUserTransformation(const QRectF &rect)
{
	Q_UNUSED(rect)
	m_saved_center = mapToScene(m_rect.center());
	m_saved_size = m_rect.size();
}

/**
	@brief PartImage::handleUserTransformation
	Moves the centre of the picture with the selection and resizes it as
	much as the selection; a picture turned by a quarter takes the width of
	the selection as its height.
*/
void PartImage::handleUserTransformation(const QRectF &initial_rect,
										 const QRectF &new_rect)
{
	if (initial_rect.width() == 0 || initial_rect.height() == 0) return;
	const QPointF center = mapPoints(initial_rect, new_rect,
									 {m_saved_center}).first();
	qreal sx = new_rect.width() / initial_rect.width();
	qreal sy = new_rect.height() / initial_rect.height();
	const int quarter = qRound(m_angle / 90.0);
	if (quarter % 2) std::swap(sx, sy);

	QRectF r(QPointF(),
			 QSizeF(m_saved_size.width() * sx, m_saved_size.height() * sy));
	r.moveCenter(mapFromScene(center));
	setRect(r);
}

/**
	@brief PartImage::addHandler
	A handler at each corner of the picture
*/
void PartImage::addHandler()
{
	if (!m_handler_vector.isEmpty() || !scene()) return;

	const QTransform t = ElementImage::boxTransform(m_rect, m_angle,
													m_mirrored);
	m_handler_vector = QetGraphicsHandlerItem::handlerForPoint(
				mapToScene(t.map(QPolygonF(corners(m_rect)))));
	for (QetGraphicsHandlerItem *handler : std::as_const(m_handler_vector)) {
		handler->setColor(Qt::blue);
		scene()->addItem(handler);
		handler->installSceneEventFilter(this);
		handler->setZValue(zValue() + 1);
	}
}

void PartImage::removeHandler()
{
	qDeleteAll(m_handler_vector);
	m_handler_vector.clear();
}

QVariant PartImage::itemChange(GraphicsItemChange change,
							   const QVariant &value)
{
	if (change == ItemPositionHasChanged)
		adjustHandlerPos();
	else if (change == ItemSceneChange)
		setSelected(false);
	return QGraphicsItem::itemChange(change, value);
}

bool PartImage::sceneEventFilter(QGraphicsItem *watched, QEvent *event)
{
	if (watched->type() != QetGraphicsHandlerItem::Type) return false;
	auto handler = qgraphicsitem_cast<QetGraphicsHandlerItem *>(watched);
	const int index = m_handler_vector.indexOf(handler);
	if (index == -1) return false;

	if (event->type() == QEvent::GraphicsSceneMousePress) {
		m_vector_index = index;
		m_old_rect = m_rect;
		return true;
	}
	if (event->type() == QEvent::GraphicsSceneMouseMove) {
		handlerMouseMoveEvent(static_cast<QGraphicsSceneMouseEvent *>(event));
		return true;
	}
	if (event->type() == QEvent::GraphicsSceneMouseRelease) {
		handlerMouseReleaseEvent();
		return true;
	}
	return false;
}

/**
	@brief PartImage::outline
	@return the four corners of the picture as it is drawn, in item
	coordinates
*/
QPolygonF PartImage::outline() const
{
	return ElementImage::boxTransform(m_rect, m_angle, m_mirrored)
			.map(QPolygonF(corners(m_rect)));
}

/**
	@brief PartImage::moveCenterTo
	Moves the box so that its centre is @a scene_center
*/
void PartImage::moveCenterTo(const QPointF &scene_center)
{
	QRectF r = m_rect;
	r.moveCenter(mapFromScene(scene_center));
	setRect(r);
}

void PartImage::adjustHandlerPos()
{
	if (m_handler_vector.size() != 4) return;
	const QTransform t = ElementImage::boxTransform(m_rect, m_angle,
													m_mirrored);
	const QVector<QPointF> c = corners(m_rect);
	for (int i = 0 ; i < 4 ; ++i)
		m_handler_vector.at(i)->setPos(mapToScene(t.map(c.at(i))));
}

/**
	@brief PartImage::handlerMouseMoveEvent
	Drags the corner of the handler and keeps the opposite one where it is,
	in the proportions of the box if keepRatio(). Snaps to the grid unless
	Ctrl is held.
*/
void PartImage::handlerMouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
	if (m_vector_index < 0) return;

	QPointF pos = event->scenePos();
	if (event->modifiers() != Qt::ControlModifier)
		pos = elementScene()->snapToGrid(pos);

		//Into the coordinates of the box before it is turned
	const QTransform old_t = ElementImage::boxTransform(m_old_rect, m_angle,
														m_mirrored);
	const QPointF local = old_t.inverted().map(mapFromScene(pos));
	const QPointF anchor = corners(m_old_rect).at((m_vector_index + 2) % 4);

	qreal dx = local.x() - anchor.x();
	qreal dy = local.y() - anchor.y();
	if (m_keep_ratio && m_old_rect.height() > 0) {
		const qreal ratio = m_old_rect.width() / m_old_rect.height();
		qreal w = std::abs(dx);
		qreal h = std::abs(dy);
		if (w / ratio > h) h = w / ratio;
		else w = h * ratio;
		dx = std::copysign(w, dx);
		dy = std::copysign(h, dy);
	}
	QRectF r = QRectF(anchor, anchor + QPointF(dx, dy)).normalized();
	if (r.width() < 1 || r.height() < 1) return;

		//Turned about its own centre, the box moved its anchor: put it back
	const QPointF anchor_before = old_t.map(anchor);
	const QPointF anchor_after = ElementImage::boxTransform(r, m_angle,
															m_mirrored)
			.map(anchor);
	r.translate(anchor_before - anchor_after);
	setRect(r);
}

void PartImage::handlerMouseReleaseEvent()
{
	if (m_vector_index >= 0 && m_old_rect != m_rect) {
		auto undo = new QPropertyUndoCommand(this, "rect",
											 QVariant(m_old_rect),
											 QVariant(m_rect));
		undo->setText(tr("Resize an image"));
		undo->setAnimated(true, false);
		elementScene()->undoStack().push(undo);
	}
	m_vector_index = -1;
}
