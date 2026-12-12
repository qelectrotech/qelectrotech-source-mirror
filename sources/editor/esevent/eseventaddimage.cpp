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
#include "eseventaddimage.h"

#include <editor/UndoCommand/addpartcommand.h>
#include <editor/elementscene.h>
#include <editor/graphicspart/partimage.h>

#include <QGraphicsSceneMouseEvent>
#include <QObject>

namespace {
		/// The longest side of a picture when it is put in an element
	const qreal max_side = 100;
}

/**
	@brief ESEventAddImage::ESEventAddImage
	@param scene : the scene of the element
	@param data : the file of the picture, PNG, JPEG or SVG
*/
ESEventAddImage::ESEventAddImage(ElementScene *scene,
								 const QByteArray &data) :
	ESEventInterface(scene)
{
	m_image = new PartImage(m_editor);
	m_image->setImageData(data);

	QSizeF size = m_image->image().naturalSize();
	if (size.isEmpty())
		size = QSizeF(max_side, max_side);
	if (size.width() > max_side || size.height() > max_side)
		size.scale(max_side, max_side, Qt::KeepAspectRatio);
	m_image->setRect(QRectF(QPointF(0, 0), size));

	m_scene->addItem(m_image);
	m_running = true;
}

/**
	@brief ESEventAddImage::~ESEventAddImage
	Deletes the picture if it was not put down
*/
ESEventAddImage::~ESEventAddImage()
{
	delete m_image;
}

/**
	@brief ESEventAddImage::mouseMoveEvent
	The top left corner of the picture follows the mouse, on the grid.
*/
bool ESEventAddImage::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
	const QPointF pos = m_scene->snapToGrid(event->scenePos());
	updateHelpCross(pos);
	if (m_image)
		m_image->setPos(pos);
	return true;
}

/**
	@brief ESEventAddImage::mouseReleaseEvent
	Left click: the picture is added, selected, and the tool ends.
	Right click: the tool ends without adding it.
*/
bool ESEventAddImage::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
	if (event->button() == Qt::LeftButton && m_image) {
		m_image->setPos(m_scene->snapToGrid(event->scenePos()));
		PartImage *image = m_image;
		m_image = nullptr;
		m_scene->undoStack().push(
					new AddPartCommand(QObject::tr("image"), m_scene, image));
		image->setSelected(true);
		m_running = false;
		return true;
	}
	if (event->button() == Qt::RightButton) {
		m_running = false;
		return true;
	}
	return false;
}
