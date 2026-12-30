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
#include "qetgraphicsitem.h"

#include "../panel/panelsnap.h"

#include <diagram.h>
#include <drawinglayers/drawinglayers.h>
#include "element.h"
#include <diagramevent/diagrameventaddpaste.h>

/**
	@brief QetGraphicsItem::QetGraphicsItem
	Default constructor
	@param parent : Parent Item
*/
void QetGraphicsItem::showItem(QetGraphicsItem *item)
{
	if (item && item->diagram())
	{
		item->diagram()->showMe();
		item->setSelected(true);

			//Zoom to the item
		for(QGraphicsView *view : item->scene()->views())
		{
			QRectF fit = item->sceneBoundingRect();
			fit.adjust(-200, -200, 200, 200);
			view->fitInView(fit, Qt::KeepAspectRatioByExpanding);
		}

			//Mark where the jump landed
		if (Element *element = dynamic_cast<Element *>(item))
			element->showAsJumpTarget();
	}
}

QetGraphicsItem::QetGraphicsItem(QGraphicsItem *parent):
	QGraphicsObject(parent),
	is_movable_(true),
	m_first_move(true),
	snap_to_grid_(true)
{
	setAcceptHoverEvents(true);
}

QetGraphicsItem::~QetGraphicsItem()
{}

/**
	@brief QetGraphicsItem::diagram
 *return the diagram of this item
*/
Diagram* QetGraphicsItem::diagram() const{
	return(qobject_cast<Diagram *>(scene()));
}

/**
	@brief QetGraphicsItem::setPos
 *set the position of the item to p
	@param p the new position of item
*/
void QetGraphicsItem::setPos(const QPointF &p) {
	QPointF pp = Diagram::snapToGrid(p);
	if (pp == pos() || !is_movable_)
		return;
	QGraphicsItem::setPos(pp);
}

/**
	@brief QetGraphicsItem::setPos
 *set the position of the item
	@param x new abscisse of item
	@param y new ordonne of item
*/
void QetGraphicsItem::setPos(qreal x, qreal y) {
	setPos(QPointF(x, y));
}

bool QetGraphicsItem::isHovered() const {
	return m_hovered;
}

QPointF QetGraphicsItem::hoverMousePos() const
{
	return m_mouse_hover_pos;
}

/**
	@brief QetGraphicsItem::state
	@return the current state of this item 
*/
QET::GraphicsItemState QetGraphicsItem::state() const
{
	return m_state;
}

/**
	@brief QetGraphicsItem::mousePressEvent
 *handle the mouse click
	@param event
*/
void QetGraphicsItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
	{
		m_first_move = true;
		m_deselect_on_release = false;
		if (event->modifiers() & Qt::ControlModifier) {
				//When a Ctrl drag copies, a selected item stays selected
				//until the release, so the drag can still copy it
			if (isSelected() && DiagramEventAddPaste::ctrlDragCopies())
				m_deselect_on_release = true;
			else
				setSelected(!isSelected());
		}
	}

	if (DrawingLayers::isLocked(this))
	{
		event->ignore();
		return;
	}

	QGraphicsItem::mousePressEvent(event);
}

/**
	@brief QetGraphicsItem::mouseDoubleClickEvent
 *handle the mouse double click
	@param event
*/
void QetGraphicsItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
	if (DrawingLayers::isLocked(this))
	{
		event->ignore();
		return;
	}
	editProperty();
	event->accept();
}

/**
	@brief QetGraphicsItem::mouseMoveEvent
 *handle mouse movement
	@param event
*/
void QetGraphicsItem::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
	if (isSelected() && event->buttons() & Qt::LeftButton)
	{
			//Dragged with Ctrl held: a copy of the selection follows the
			//mouse from here and is put down at the release, the
			//selection itself stays where it is
		if (diagram() && m_first_move && (event->modifiers() & Qt::ControlModifier)
			&& DiagramEventAddPaste::ctrlDragCopies() && !diagram()->isReadOnly())
		{
			m_first_move = false;
			m_deselect_on_release = false;
			const QString fragment = diagram()->selectionFragment().toString();
			ungrabMouse();
			diagram()->setEventInterface(new DiagramEventAddPaste(
				diagram(), event->buttonDownScenePos(Qt::LeftButton),
				DiagramEventAddPaste::InPlace, fragment));
			event->accept();
			return;
		}
			//Item is moving
		if(diagram() && m_first_move) {
				//It's the first movement, we signal it to parent diagram
			diagram()->elementsMover().beginMovement(diagram(), this);
		}
		if (diagram() && diagram()->elementsMover().holds(this)) {
			m_first_move = false;
			event->accept();
			return;
		}

			//we apply the mouse movement
		QPointF old_pos = pos();
		if (m_first_move) {
			m_mouse_to_origin_movement = old_pos - event -> buttonDownScenePos(Qt::LeftButton);
			PanelSnap::begin(this);
		}
		QPointF expected_pos = event->scenePos() + m_mouse_to_origin_movement;
			//A device of a cabinet layout may stop at its neighbour or on
			//a rail, off the grid
		QPointF snapped_pos;
		if (is_movable_ && PanelSnap::snap(expected_pos, &snapped_pos))
			QGraphicsItem::setPos(snapped_pos);
		else
			setPos(expected_pos); // setPos() will snap the expected position to the grid

			//we calculate the real movement applied by setPos()
		QPointF effective_movement = pos() - old_pos;
		if (diagram()) {
				//we signal the real movement apply to diagram,
				//who he apply to other selected item
			diagram()->elementsMover().continueMovement(effective_movement);
		}
		event->accept();
	}
	else {
		event->ignore();
	}

	if (m_first_move) {
		m_first_move = false;
	}
}

/**
	@brief QetGraphicsItem::mouseReleaseEvent
	handle mouse release click
	@param event
*/
void QetGraphicsItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
	if (m_deselect_on_release && m_first_move)
		setSelected(false);
	m_deselect_on_release = false;
	PanelSnap::end();
	if (diagram()) {
		diagram()->elementsMover().endMovement();
		event->accept();
	}
}

void QetGraphicsItem::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
	m_hovered = true;
	QGraphicsObject::hoverEnterEvent(event);
}

void QetGraphicsItem::hoverMoveEvent(QGraphicsSceneHoverEvent *event)
{
	QGraphicsObject::hoverMoveEvent(event);
	m_mouse_hover_pos = event->pos();
}

void QetGraphicsItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
	m_hovered = false;
	QGraphicsObject::hoverLeaveEvent(event);
}
