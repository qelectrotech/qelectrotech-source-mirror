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
#include "symboltopicturecommand.h"

#include "../diagram.h"
#include "../diagramcontent.h"
#include "../itemgroups.h"
#include "../qetgraphicsitem/diagramimageitem.h"
#include "../qetgraphicsitem/element.h"
#include "addgraphicsobjectcommand.h"
#include "deleteqgraphicsitemcommand.h"

#include <QImage>
#include <QPainter>
#include <QStyleOptionGraphicsItem>

#include <algorithm>

namespace {
	/// Paint @p item, then its visible children in stacking order
void paintTree(QPainter &painter, QGraphicsItem *item, const QTransform &to_picture)
{
	if (!item->isVisible())
		return;
	QList<QGraphicsItem *> children = item->childItems();
	std::stable_sort(children.begin(), children.end(),
			 [](QGraphicsItem *a, QGraphicsItem *b) {
				 return a->zValue() < b->zValue(); });
	for (QGraphicsItem *child : std::as_const(children))
		if (child->flags() & QGraphicsItem::ItemStacksBehindParent)
			paintTree(painter, child, to_picture);
	painter.save();
	painter.setTransform(item->sceneTransform() * to_picture);
	QStyleOptionGraphicsItem option;
	option.exposedRect = item->boundingRect();
	option.state = QStyle::State_None;
	item->paint(&painter, &option, nullptr);
	painter.restore();
	for (QGraphicsItem *child : std::as_const(children))
		if (!(child->flags() & QGraphicsItem::ItemStacksBehindParent))
			paintTree(painter, child, to_picture);
}
}

/**
	@brief SymbolToPictureCommand::SymbolToPictureCommand
	@param elements : the symbols to replace, those without terminals
	@param diagram : their folio
	@param parent
*/
SymbolToPictureCommand::SymbolToPictureCommand(
		const QList<Element *> &elements, Diagram *diagram,
		QUndoCommand *parent) :
	QUndoCommand(parent)
{
	setText(QObject::tr("Convert to picture"));
	if (!diagram)
		return;
	DiagramContent removed;
	for (Element *element : elements)
	{
		if (!element || !element->canBeScaled())
			continue;
		QRectF rect;
		const QPixmap pixmap = picture(element, &rect);
		if (pixmap.isNull() || rect.isEmpty())
			continue;
		auto *image = new DiagramImageItem(pixmap);
		const qreal factor = rect.width() / pixmap.width();
		image->setScaleFactorX(factor);
		image->setScaleFactorY(factor);
		image->setZValue(element->zValue());
		ItemGroups::setGroup(image, ItemGroups::groupOf(element));
			// the picture's top left corner where the symbol's was
		const QPointF offset = image->mapToScene(QPointF()) - image->pos();
		new AddGraphicsObjectCommand(image, diagram, rect.topLeft() - offset, this);
		removed.m_elements << element;
	}
	if (!removed.m_elements.isEmpty())
		new DeleteQGraphicsItemCommand(diagram, removed, this);
}

/**
	@brief SymbolToPictureCommand::convertible
	@return the symbols of @p items which can become pictures: those
	without terminals
*/
QList<Element *> SymbolToPictureCommand::convertible(const QList<QGraphicsItem *> &items)
{
	QList<Element *> elements;
	for (QGraphicsItem *item : items)
		if (item->type() == Element::Type
		    && static_cast<Element *>(item)->canBeScaled())
			elements << static_cast<Element *>(item);
	return elements;
}

/**
	@brief SymbolToPictureCommand::canConvert
	@return true if @p diagram can be changed and one of its selected items
	is a symbol without terminals
*/
bool SymbolToPictureCommand::canConvert(Diagram *diagram)
{
	return diagram && !diagram->isReadOnly()
		&& !convertible(diagram->selectedItems()).isEmpty();
}

/**
	@brief SymbolToPictureCommand::picture
	@return @p element and its texts drawn as they are on the folio, not
	selected, on a transparent background, at most max_pixels_per_px
	pixels per folio pixel and max_side pixels on its longest side
	@param scene_rect : set to the folio rectangle the picture covers
*/
QPixmap SymbolToPictureCommand::picture(Element *element, QRectF *scene_rect)
{
	const QRectF rect = element->mapRectToScene(
		element->boundingRect() | element->childrenBoundingRect());
	if (scene_rect)
		*scene_rect = rect;
	if (rect.isEmpty())
		return QPixmap();
	const qreal longest = qMax(rect.width(), rect.height());
	const qreal per_px = qMin(max_pixels_per_px, max_side / longest);
	const QSize size(qMax(1, qRound(rect.width() * per_px)),
			 qMax(1, qRound(rect.height() * per_px)));
	QImage image(size, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);

	const bool selected = element->isSelected();
	if (selected)
		element->setSelected(false);
	{
		QPainter painter(&image);
		painter.setRenderHints(QPainter::Antialiasing
				       | QPainter::TextAntialiasing
				       | QPainter::SmoothPixmapTransform);
		const QTransform to_picture =
			QTransform::fromTranslate(-rect.x(), -rect.y())
			* QTransform::fromScale(size.width() / rect.width(),
						size.height() / rect.height());
		paintTree(painter, element, to_picture);
	}
	if (selected)
		element->setSelected(true);
	return QPixmap::fromImage(image);
}
