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
#include "qgraphicsitemutility.h"

#include <diagram.h>
#include "element.h"
#include "../palettegraphicsview.h"

#include <QDebug>
#include <QGraphicsItem>
#include <QSettings>

namespace QGIUtility
{

/**
	@brief centerToParentBottom
	Center the item at the bottom of is parent.
	@param item item to center
	@return true if centered else false (item have not parent)
*/
bool centerToParentBottom(QGraphicsItem *item) {
	if (! item->parentItem()) {
		qDebug() << "Qet::centerToParentBottom : item have not parent";
		return false;
	}

	QPointF p = item -> parentItem() -> boundingRect().center();
	p.ry() +=   item -> parentItem() -> boundingRect().height()/2;
	p.rx() -=  (item -> boundingRect().width()/2 + item->boundingRect().left()); //< we add boundingrect.left because this value can be négative

	item -> setPos(p);
	return true;
}

/**
	@brief centerToBottomDiagram
	Set item pos to the bottom of diagram and centered vertically to element_to_follow, and add offset.
	@param item_to_center
	@param element_to_follow
	@param offset
	@return true if element is centered else false (element_to_follow have not diagram)
*/
bool centerToBottomDiagram (QGraphicsItem *item_to_center, Element *element_to_follow, qreal offset)
{
	if (! element_to_follow -> diagram())
	{
		qDebug() << "qgraphicsitemutility centerAtBottomDiagram : Element_to_follow have not diagram";
		return false;
	}
	
	QRectF  border = element_to_follow -> diagram() -> border_and_titleblock.insideBorderRect();
	QPointF point  = element_to_follow -> sceneBoundingRect().center();
	
	point.setY(border.bottom() - item_to_center -> boundingRect().height() - offset );
	point.rx() -= (item_to_center -> boundingRect().width()/2);
	
		//Apply the difference between the pos() of item and its bounding rect
	QPointF tl = item_to_center->boundingRect().topLeft();
	point.rx() -= tl.x();
	point.ry() -= tl.y();
	
	item_to_center -> setPos(0,0);	  //Due to a weird behavior or bug, before setting the new position and rotation,
	item_to_center -> setRotation(0); //we must set the position and rotation to 0.
		//Same for the mirror that keeps it readable on a mirrored element,
		//given back below
	item_to_center -> resetTransform();
	
	item_to_center->setPos(item_to_center->mapFromScene(point));
	
	qreal rot = item_to_center->rotation();
	QGraphicsItem *parent = item_to_center->parentItem();
	while (parent) {
		rot += parent->rotation();
		parent = parent->parentItem();
	}
	if(rot != 0) {
		item_to_center->setRotation(item_to_center->rotation() - rot);
	}
	element_to_follow->keepReadable(item_to_center);

		//On a mirrored element the item's box extends from its pos() the
		//mirrored way, so it is not where the lines above meant. Put it
		//there: centred on the element, its top at the same height.
	if (element_to_follow->isMirrored() && item_to_center->parentItem())
	{
		const QRectF placed = item_to_center->sceneBoundingRect();
		const QPointF wanted(
					element_to_follow->sceneBoundingRect().center().x()
					- placed.width() / 2,
					border.bottom() - item_to_center->boundingRect().height() - offset);
		QGraphicsItem *parent = item_to_center->parentItem();
		item_to_center->setPos(parent->mapFromScene(
								   parent->mapToScene(item_to_center->pos())
								   + wanted - placed.topLeft()));
	}

	return true;
}

namespace {
	int s_strong_selection = -1;
	const QString strong_selection_key = QStringLiteral("diagrameditor/strong_selection_frame");

	int s_pick_nearest_symbol = -1;
	const QString pick_nearest_symbol_key = QStringLiteral("diagrameditor/pick_nearest_symbol");
}

bool strongSelection()
{
	if (s_strong_selection < 0)
		s_strong_selection = QSettings().value(strong_selection_key, false).toBool() ? 1 : 0;
	return s_strong_selection == 1;
}

void setStrongSelection(bool strong)
{
	s_strong_selection = strong ? 1 : 0;
	QSettings().setValue(strong_selection_key, strong);
}

bool pickNearestSymbol()
{
	if (s_pick_nearest_symbol < 0)
		s_pick_nearest_symbol = QSettings().value(pick_nearest_symbol_key, false).toBool() ? 1 : 0;
	return s_pick_nearest_symbol == 1;
}

void setPickNearestSymbol(bool nearest)
{
	s_pick_nearest_symbol = nearest ? 1 : 0;
	QSettings().setValue(pick_nearest_symbol_key, nearest);
}

void drawBoundingRectSelection(QGraphicsItem *item, QPainter *painter)
{
	const bool strong = item->isSelected() && strongSelection();
	const int radius = selectionFrameRadius();
	if (!PaletteGraphicsView::deferSelectionFrame(painter, item->boundingRect(), strong, radius))
		PaletteGraphicsView::drawSelectionFrame(painter, item->boundingRect(), strong, false, radius);
}

namespace {
int s_frame_radius = -1;
}

/**
	@brief selectionFrameRadius
	@return the corner radius of the frame drawn around a selected or
	highlighted symbol, 0 to 10; the setting
	"diagrameditor/selection_frame_radius", 10 when it is not set
*/
int selectionFrameRadius()
{
	if (s_frame_radius < 0)
		s_frame_radius = qBound(0, QSettings().value(QStringLiteral("diagrameditor/selection_frame_radius"), 10).toInt(), 10);
	return s_frame_radius;
}

void setSelectionFrameRadius(int radius)
{
	s_frame_radius = qBound(0, radius, 10);
	QSettings().setValue(QStringLiteral("diagrameditor/selection_frame_radius"), s_frame_radius);
}

}

