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
#include "shieldshapeitem.h"

#include <diagram.h>
#include <qetgraphicsitem/element.h>
#include <qetproject.h>

#include <QPainter>
#include <QPainterPath>

#include <cmath>

namespace {
		//Every shield of the session, so the folio can say which one a
		//symbol belongs to without walking every folio of the project
		//each time a symbol is moved
	QList<QPointer<ShieldShapeItem>> &shieldsInSession()
	{
		static QList<QPointer<ShieldShapeItem>> all;
		return all;
	}
}

/**
	@brief ShieldShapeItem::ShieldShapeItem
	Build the ring of one shield: an ellipse drawn dash-dot, the way a
	shield is drawn, with no filling -- the ring only marks the cable.
*/
ShieldShapeItem::ShieldShapeItem(const QPointF &p1, const QPointF &p2, QGraphicsItem *parent) :
	QetShapeItem(p1, p2, QetShapeItem::Ellipse, parent)
{
	QPen dash_dot = pen();
	dash_dot.setStyle(Qt::DashDotLine);
	setPen(dash_dot);
	setBrush(Qt::NoBrush);
	shieldsInSession().append(this);
}

ShieldShapeItem::~ShieldShapeItem()
{
	shieldsInSession().removeAll(QPointer<ShieldShapeItem>(this));
}

/**
	@brief ShieldShapeItem::isShieldXml
	@return true when @a e is a shape written as a shield, so a folio
	reads it back as a ShieldShapeItem and not as a plain ellipse
*/
bool ShieldShapeItem::isShieldXml(const QDomElement &e)
{
	return e.tagName() == QLatin1String("shape")
			&& e.attribute(QStringLiteral("shield")) == QLatin1String("true");
}

/**
	@brief ShieldShapeItem::fromXml
	The geometry, pen, brush, uuid and transform are the shape's own
	(QetShapeItem::fromXml()); the shield only adds what it shields and
	whence it is wired. The connection point itself is looked up once the
	shield is on a folio -- the symbols of that folio may not all be read
	in yet.
*/
bool ShieldShapeItem::fromXml(const QDomElement &e)
{
	if (!QetShapeItem::fromXml(e))
		return false;
	m_cable_uuid = QUuid(e.attribute(QStringLiteral("cable_uuid")));
	m_anschluss_uuid = QUuid(e.attribute(QStringLiteral("anschluss_uuid")));
	m_anschluss_offset = QPointF(
				e.attribute(QStringLiteral("anschluss_x")).toDouble(),
				e.attribute(QStringLiteral("anschluss_y")).toDouble());
	m_anschluss = nullptr;
	m_lookup_pending = true;
	return true;
}

QDomElement ShieldShapeItem::toXml(QDomDocument &document) const
{
	QDomElement result = QetShapeItem::toXml(document);
	result.setAttribute(QStringLiteral("shield"), QStringLiteral("true"));
	if (!m_cable_uuid.isNull())
		result.setAttribute(QStringLiteral("cable_uuid"), m_cable_uuid.toString());
		//The identity of the connection point as it stands now: a symbol
		//read in may have been given a new one since, and the place it
		//stands is what finds it again when the identity means nothing
		//to the folio it is read into
	const QUuid anschluss_id = m_anschluss ? m_anschluss->uuid() : m_anschluss_uuid;
	if (!anschluss_id.isNull())
		result.setAttribute(QStringLiteral("anschluss_uuid"), anschluss_id.toString());
	const QPointF offset = anschlussOffset();
	result.setAttribute(QStringLiteral("anschluss_x"), QString::number(offset.x(), 'f', 1));
	result.setAttribute(QStringLiteral("anschluss_y"), QString::number(offset.y(), 'f', 1));
	return result;
}

void ShieldShapeItem::setCableUuid(const QUuid &uuid)
{
	if (m_cable_uuid == uuid)
		return;
	m_cable_uuid = uuid;
	emit shieldChanged();
}

/**
	@brief ShieldShapeItem::setAnschluss
	Take @a element as the connection point of this shield. The identity
	stays saved even when the symbol goes away, so an undo which brings
	it back finds this shield again.
*/
void ShieldShapeItem::setAnschluss(Element *element)
{
	if (m_anschluss == element)
		return;
	prepareGeometryChange();
	m_anschluss = element;
	if (element) {
		m_anschluss_uuid = element->uuid();
		m_anschluss_offset = anschlussOffset();
	}
	m_lookup_pending = false;
	update();
	emit shieldChanged();
}

QPointF ShieldShapeItem::lineEnd() const
{
	return m_anschluss ? m_anschluss->pos() : QPointF();
}

/**
	@brief ShieldShapeItem::anschlussOffset
	@return where the connection point stands, from the middle of the
	ring: where it stands now when this shield holds it, and where it
	stood when the shield was last saved when it does not -- that place
	is what finds the symbol again in a folio which reads the shield in
	with identities it has never seen, a copy pasted in.
*/
QPointF ShieldShapeItem::anschlussOffset() const
{
	if (!m_anschluss)
		return m_anschluss_offset;
	return m_anschluss->pos() - mapToScene(rect().center());
}

QPointF ShieldShapeItem::ringPointTowards(const QRectF &rect, const QPointF &towards_point)
{
	const QRectF ring = rect.normalized();
	const QPointF middle = ring.center();
	const qreal rx = ring.width() / 2.0;
	const qreal ry = ring.height() / 2.0;
	if (rx <= 0.0 || ry <= 0.0)
		return middle;

	const QPointF towards = towards_point - middle;
	if (towards.isNull())
		return middle;
		//The ellipse point in that direction: scale the direction by the
		//radii so it lands on the ring rather than in its bounding box
	const qreal k = std::hypot(towards.x() / rx, towards.y() / ry);
	if (k <= 0.0)
		return middle;
	return middle + towards / k;
}

/**
	@brief ShieldShapeItem::lineStart
	@return the point of the ring which faces the Anschluss: where the
	line to it begins, worked out from the ellipse rather than saved, so
	the line reaches the ring however the ring is shaped or turned
*/
QPointF ShieldShapeItem::lineStart() const
{
	if (!m_anschluss)
		return QPointF();
	return ringPointTowards(rect(), mapFromScene(lineEnd()));
}

QRectF ShieldShapeItem::boundingRect() const
{
	QRectF bounds = QetShapeItem::boundingRect();
	const QPointF start = lineStart();
	if (start.isNull())
		return bounds;
	return bounds.united(QRectF(start, mapFromScene(lineEnd()))
						 .normalized().adjusted(-6, -6, 6, 6));
}

QPainterPath ShieldShapeItem::shape() const
{
	QPainterPath path = QetShapeItem::shape();
	const QPointF start = lineStart();
	if (start.isNull())
		return path;

	QPainterPath line;
	line.moveTo(start);
	line.lineTo(mapFromScene(lineEnd()));
		//Pickable over its whole length, a little wider than the line
		//itself, so a thin dash-dot line is not a target the user has
		//to aim at
	QPainterPathStroker stroker;
	stroker.setWidth(qMax(pen().widthF(), 4.0) + 4.0);
	stroker.setJoinStyle(Qt::RoundJoin);
	return path.united(stroker.createStroke(line));
}

/**
	@brief ShieldShapeItem::paint
	Draw the ring as the shape always has, then the line from the ring
	to the connection point, in the same pen: what is drawn as one thing
	is drawn in one line style
*/
void ShieldShapeItem::paint(QPainter *painter,
							const QStyleOptionGraphicsItem *option,
							QWidget *widget)
{
	QetShapeItem::paint(painter, option, widget);

	const QPointF start = lineStart();
	if (start.isNull())
		return;
	painter->save();
	painter->setPen(pen());
	painter->drawLine(start, mapFromScene(lineEnd()));
	painter->restore();
}

QVariant ShieldShapeItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
	const QVariant done = QetShapeItem::itemChange(change, value);
	if (change == ItemSceneHasChanged) {
			//On a folio now: hear the symbols coming and going there,
			//and find the one this shield was drawn with
		watchDiagram(diagram());
		resolveAnschluss();
	}
	return done;
}

/**
	@brief ShieldShapeItem::watchDiagram
	Hear the symbols @a diagram gains and loses, so the line to the
	connection point follows it: a symbol brought back by an undo draws
	the line again, a symbol taken away takes the line with it. Only one
	folio at a time -- this shield is on that one.
*/
void ShieldShapeItem::watchDiagram(Diagram *diagram)
{
	if (m_watched == diagram)
		return;
	if (m_watched)
		disconnect(m_watched, nullptr, this, nullptr);
	m_watched = diagram;
	if (!diagram)
		return;

	connect(diagram, &Diagram::elementAdded, this, [this](Element *added) {
		if (m_anschluss || m_anschluss_uuid.isNull() || !added
			|| added->uuid() != m_anschluss_uuid)
			return;
		prepareGeometryChange();
		m_anschluss = added;
		m_anschluss_offset = anschlussOffset();
		m_lookup_pending = false;
		update();
		emit shieldChanged();
	});
	connect(diagram, &Diagram::elementRemoved, this, [this](Element *removed) {
		if (!removed || removed != m_anschluss)
			return;
			//The identity is kept: an undo which brings the symbol back
			//draws the line to it again
		prepareGeometryChange();
		m_anschluss = nullptr;
		update();
		emit shieldChanged();
	});
}

void ShieldShapeItem::resolveAnschluss()
{
	if (m_anschluss || m_anschluss_uuid.isNull())
		return;

	Diagram *fol = diagram();
	if (!fol)
		return;

	for (Element *candidate : fol->elements()) {
		if (candidate && candidate->uuid() == m_anschluss_uuid) {
			prepareGeometryChange();
			m_anschluss = candidate;
			m_anschluss_offset = anschlussOffset();
			m_lookup_pending = false;
			update();
			emit shieldChanged();
			return;
		}
	}

		//A symbol pasted in carries a new identity: the one standing
		//where this shield saved it standing is the same connection
		//point, and it says so from now on. Only asked of a shield just
		//read in, and only once: any other shield without its symbol has
		//lost it, and must not take a stranger for it
	if (!m_lookup_pending)
		return;
	m_lookup_pending = false;

	const QPointF wanted = mapToScene(rect().center()) + m_anschluss_offset;
	for (Element *candidate : fol->elements()) {
		if (candidate && (candidate->pos() - wanted).manhattanLength() <= 4.0) {
			prepareGeometryChange();
			m_anschluss = candidate;
			m_anschluss_uuid = candidate->uuid();
			m_anschluss_offset = anschlussOffset();
			update();
			emit shieldChanged();
			return;
		}
	}
}

void ShieldShapeItem::followAnschluss(QETProject *project, Element *moved)
{
	if (!project || !moved)
		return;
	for (const auto &shield : std::as_const(shieldsInSession())) {
		if (!shield || shield->anschluss() != moved)
			continue;
		if (!shield->diagram() || shield->diagram()->project() != project)
			continue;
			//The line reaches further or not as far: the bounds it was
			//drawn in are not its bounds any more
		shield->prepareGeometryChange();
		shield->update();
	}
}
