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
#include "diagrameventaddshield.h"

#include <cable/cable.h>
#include <cable/cablemanager.h>
#include <diagram.h>
#include <foliogrid.h>
#include <itemgroups.h>
#include <qet.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <qetproject.h>
#include <shield/shieldconnection.h>
#include <shield/shieldshapeitem.h>
#include <undocommand/addgraphicsobjectcommand.h>

#include <QGraphicsLineItem>
#include <QInputDialog>
#include <QMessageBox>
#include <QSettings>

/**
	@brief DiagramEventAddShield::DiagramEventAddShield
	@param diagram : the folio the shield is drawn on
*/
DiagramEventAddShield::DiagramEventAddShield(Diagram *diagram) :
	DiagramEventAddShape(diagram, QetShapeItem::Ellipse)
{
}

DiagramEventAddShield::~DiagramEventAddShield()
{
	clearLinePreview();
}

/**
	@brief DiagramEventAddShield::mousePressEvent
	The click is where the mouse stands, which is what the ring is
	worked out from; then the shape's own handling, which draws the ring
	or ends it.
*/
void DiagramEventAddShield::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
	m_last_mouse_scene_pos = event->scenePos();
	DiagramEventAddShape::mousePressEvent(event);
		//A click which ended the shield left no shape in progress: the
		//shield draws its own line now, and the preview is gone with
		//shapeDrawn(). Only a click which started one has work here.
	if (m_shape_item) {
		finishGeometry();
		updateLinePreview();
	}
}

/**
	@brief DiagramEventAddShield::mouseMoveEvent
	The ring follows the mouse, one grid step out from the first click,
	and the line to the connection point is drawn with it.
*/
void DiagramEventAddShield::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
	DiagramEventAddShape::mouseMoveEvent(event);
	finishGeometry();
	updateLinePreview();
}

/**
	@brief DiagramEventAddShield::keyPressEvent
	Shift or Control re-applies the last mouse position, so the ring has
	to be worked out again after it. Nothing is touched for any other
	key: Escape ends this event, and the code after the call would be
	the code of an object which no longer exists.
*/
void DiagramEventAddShield::keyPressEvent(QKeyEvent *event)
{
	const bool reapply = event->key() == Qt::Key_Shift
			|| event->key() == Qt::Key_Control;
	DiagramEventAddShape::keyPressEvent(event);
	if (reapply && m_shape_item) {
		finishGeometry();
		updateLinePreview();
	}
}

QetShapeItem *DiagramEventAddShield::createShapeItem(
		QPointF p1, QPointF p2, QetShapeItem::ShapeType shape_type)
{
	Q_UNUSED(shape_type)
		//Always an ellipse: the ring around the cable, whatever the
		//shape the session last drew
	return new ShieldShapeItem(p1, p2);
}

/**
	@brief DiagramEventAddShield::finishGeometry
	Put the ring one grid step away from the first click, so that first
	step stays the line to the connection point, and draw the ring the
	way a shield is drawn.

	The ring is drawn straight across or straight up -- whichever axis
	the mouse travels furthest along is its long side, so it never comes
	out diagonal -- and it is one grid field wide across that long side,
	centred on the line it is drawn along. That is what makes it a ring
	round the cable rather than a line beside it: dragging to the side
	along a cable gives a ring as wide as the drag and a grid field
	high, and nothing needs to be dragged diagonally to get one.

	The whole ring is worked out from the anchor and the mouse alone,
	never from what the ring holds at the moment: calling this again
	after the shape tool has had its say changes nothing, and calling it
	again after that changes nothing either. Ctrl stays free positioning
	(the snap honours it) and Shift has no square to lock here; the
	centre marker the shape tool shows for Ctrl has no meaning for a
	ring which grows away from its anchor, so it is taken back within the
	same event, before anything could be drawn with it.
*/
void DiagramEventAddShield::finishGeometry()
{
	if (!m_shape_item)
		return;

		//Drawn as a shield is drawn: dash-dot, and with no filling --
		//the ring only marks the cable. Reasserted here because the
		//session's last used pen and brush are put on a new shape the
		//moment it is created.
	QPen pen = m_shape_item->pen();
	if (pen.style() != Qt::DashDotLine) {
		pen.setStyle(Qt::DashDotLine);
		m_shape_item->setPen(pen);
	}
	if (m_shape_item->brush().style() != Qt::NoBrush)
		m_shape_item->setBrush(Qt::NoBrush);

	m_center_anchored = false;
	if (m_center_marker) {
		delete m_center_marker;
		m_center_marker = nullptr;
	}

	const QPointF anchor = m_anchor_point;
	const QPointF cursor = Diagram::snapToGrid(m_last_mouse_scene_pos);
	const QPointF drag = cursor - anchor;
	if (drag.isNull())
		return;

	QSettings settings;
	const int step_x = FolioGrid::step(settings.value(FolioGrid::x_key),
										Diagram::xGrid);
	const int step_y = FolioGrid::step(settings.value(FolioGrid::y_key),
										Diagram::yGrid);

		//Across or up: never diagonal, whatever direction the mouse went
	const bool across = qAbs(drag.x()) >= qAbs(drag.y());
	const bool forwards = across ? drag.x() >= 0 : drag.y() >= 0;
	const int major_step = across ? step_x : step_y;
	const int minor_step = across ? step_y : step_x;
	const qreal direction = forwards ? 1.0 : -1.0;

		//The first grid step of the drag is the line to the connection
		//point: the ring begins where that step ends
	const qreal near_edge = (across ? anchor.x() : anchor.y())
			+ direction * major_step;
		//A drag which stops before the ring has a grid field of its own
		//still draws one, rather than nothing at all
	qreal far_edge = across ? cursor.x() : cursor.y();
	if ((far_edge - near_edge) * direction < major_step)
		far_edge = near_edge + direction * major_step;

		//One grid field across the long side, centred on the line the
		//ring is drawn along, so the line from the connection point
		//reaches it straight and the cable lies inside it
	const qreal minor_centre = across ? anchor.y() : anchor.x();
	const qreal minor_low = minor_centre - minor_step / 2.0;
	const qreal minor_high = minor_centre + minor_step / 2.0;

	const QRectF ring = across
			? QRectF(QPointF(qMin(near_edge, far_edge), minor_low),
					 QPointF(qMax(near_edge, far_edge), minor_high))
			: QRectF(QPointF(minor_low, qMin(near_edge, far_edge)),
					 QPointF(minor_high, qMax(near_edge, far_edge)));
	m_shape_item->setRect(ring);
}

/**
	@brief DiagramEventAddShield::updateLinePreview
	Draw the line from the first click -- where the connection point
	will stand -- to the ring, while the ring is being drawn. The shield
	draws this line itself once the connection point exists; until then
	it is only this preview, with no undo step of its own, and it goes
	away with the drawing.
*/
void DiagramEventAddShield::updateLinePreview()
{
	if (!m_shape_item) {
		clearLinePreview();
		return;
	}

	const QPointF start = m_anchor_point;
	const QPointF end = ShieldShapeItem::ringPointTowards(
				m_shape_item->rect(), start);
	if ((end - start).isNull()) {
		clearLinePreview();
		return;
	}

	if (!m_line_preview) {
		m_line_preview = new QGraphicsLineItem();
		QPen pen(m_shape_item->pen());
		pen.setStyle(Qt::DashDotLine);
		m_line_preview->setPen(pen);
		m_line_preview->setZValue(m_shape_item->zValue());
		m_diagram->addItem(m_line_preview);
	}
	m_line_preview->setLine(QLineF(start, end));
}

void DiagramEventAddShield::clearLinePreview()
{
	delete m_line_preview;
	m_line_preview = nullptr;
}

/**
	@brief DiagramEventAddShield::cablesUnder
	@return one entry for each cable the conductors inside @a ring
	belong to, in the order they are found. A conductor which belongs to
	no cable says nothing about the ring and is left out; a cable with
	many conductors under the ring is one entry, since it is one cable.
*/
QVector<QUuid> DiagramEventAddShield::cablesUnder(Diagram *diagram, const QRectF &ring)
{
	QVector<QUuid> found;
	if (!diagram)
		return found;

	for (Conductor *conductor : diagram->conductors()) {
		if (!conductor || !ring.intersects(conductor->sceneBoundingRect()))
			continue;
		const QUuid id = conductor->properties().m_cable_uuid;
		if (!id.isNull() && !found.contains(id))
			found.append(id);
	}
	return found;
}

/**
	@brief DiagramEventAddShield::workOutCable
	Work out which cable the ring shields, from the conductors it
	surrounds: one is it, none is asked about -- an internal connection
	may well need a shield with no cable of its own -- and several is
	asked about too, because one shield is the shield of one cable.
	@return false when the shield is refused after all
*/
bool DiagramEventAddShield::workOutCable()
{
	m_cable_uuid = QUuid();
	if (!m_shape_item)
		return false;

	const QVector<QUuid> found = cablesUnder(m_diagram, m_shape_item->rect().normalized());

	QWidget *parent = m_diagram->views().isEmpty()
			? nullptr : m_diagram->views().first();
	auto name_of = [this](const QUuid &id) {
		const Cable *cable = CableManager::cableByUuid(m_diagram->project(), id);
		return cable ? cable->designation() : QString();
	};

	if (found.isEmpty()) {
		return QMessageBox::question(
					parent,
					tr("No cable"),
					tr("No cable is assigned to the conductors this shield surrounds.\n\n"
					   "Draw the shield anyway, for an internal connection?"),
					QMessageBox::Yes | QMessageBox::No,
					QMessageBox::No) == QMessageBox::Yes;
	}
	if (found.size() == 1) {
		m_cable_uuid = found.first();
		return true;
	}

	const auto go_on = QMessageBox::question(
				parent,
				tr("Several cables"),
				tr("%1 cables stand under this shield. Electrically that is not "
				   "possible: one shield is the shield of one cable.\n\n"
				   "Choose which cable it shields?").arg(found.size()),
				QMessageBox::Yes | QMessageBox::No,
				QMessageBox::Yes);
	if (go_on != QMessageBox::Yes)
		return false;

		//One entry per cable, and a cable whose name another one shares
		//says which of the two it is, so the two never read as one
	QHash<QString, int> names;
	for (const QUuid &id : found)
		++names[name_of(id)];
	QStringList labels;
	for (const QUuid &id : found) {
		QString label = name_of(id);
		if (label.isEmpty())
			label = tr("Cable");
		if (names.value(label) > 1)
			label += QStringLiteral(" [%1]").arg(
						id.toString(QUuid::Id128).left(8));
		labels.append(label);
	}

	bool ok = false;
	const QString chosen = QInputDialog::getItem(
				parent, tr("Shield of which cable?"), tr("Cable"),
				labels, 0, false, &ok);
	if (!ok)
		return false;
	const int row = labels.indexOf(chosen);
	if (row < 0)
		return false;
	m_cable_uuid = found.at(row);
	return true;
}

int DiagramEventAddShield::connection_pointOrientation() const
{
	if (!m_shape_item)
		return Qet::North;
	const QRectF ring = m_shape_item->rect().normalized();
		//Drawn across the cable: the connection point's terminal faces
		//upwards, off the ring. Drawn along it: to the left. The symbol
		//is turned again by hand when the wire goes some other way
	return ring.width() >= ring.height() ? Qet::North : Qet::West;
}

/**
	@brief DiagramEventAddShield::shapeDrawn
	The ring is finished and its cables are worked out: now the shield
	becomes a thing of its own -- ring, cable and connection point in one
	undo step -- or it does not become one at all.
	@return the step to push, or null when the shield is refused
*/
QUndoCommand *DiagramEventAddShield::shapeDrawn(QetShapeItem *shape)
{
	auto *shield = static_cast<ShieldShapeItem *>(shape);

		//The click which ends the shield may be the first mouse event
		//this shape sees: work the ring out here too, so what the cables
		//are read from is the ring which is drawn
	finishGeometry();
	clearLinePreview();

	if (!workOutCable())
		return nullptr;

	auto *step = new QUndoCommand(tr("Draw a shield"));
	shield->setCableUuid(m_cable_uuid);
	Element *connection_point = ShieldConnection::place(
				m_diagram->project(), m_diagram, m_anchor_point,
				connection_pointOrientation(), step);
	if (connection_point) {
		shield->setConnectionPoint(connection_point);
			//One thing to the user: one group selects, moves, turns,
			//copies and deletes the ring and the connection point it is
			//wired from together, and turns them about one pivot
			//(discussion #1070)
		const QUuid group = QUuid::createUuid();
		ItemGroups::setGroup(shield, group);
		ItemGroups::setGroup(connection_point, group);
	}
	new AddGraphicsObjectCommand(shield, m_diagram, QPointF(), step);
		//If the connection point found its wire above, the terminal it
		//lands on is marked in the same step: one undo takes the shield
		//and everything worked out from it away together
	ShieldShapeItem::settleStripFlags(m_diagram->project(), step);
	return step;
}

QString DiagramEventAddShield::beforeClickHint() const
{
	return tr("Left click: place the connection point of the shield "
			  "(Ctrl = free position)");
}

QString DiagramEventAddShield::afterClickHint() const
{
	return tr("Left click: draw the ring around the cable -- the first grid "
			  "step is the line to the connection point; right click: cancel");
}
