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
#ifndef ESEVENTADDIMAGE_H
#define ESEVENTADDIMAGE_H

#include "eseventinterface.h"

#include <QByteArray>

class ElementScene;
class PartImage;
class QGraphicsSceneMouseEvent;

/**
	@brief The ESEventAddImage class
	Places a picture, already read from a file, in an ElementScene: the
	picture follows the mouse and a left click puts it down. A right click
	or Escape gives up.
*/
class ESEventAddImage : public ESEventInterface
{
	public:
		ESEventAddImage(ElementScene *scene, const QByteArray &data);
		~ESEventAddImage() override;

		bool mouseMoveEvent    (QGraphicsSceneMouseEvent *event) override;
		bool mouseReleaseEvent (QGraphicsSceneMouseEvent *event) override;

	private:
		PartImage *m_image = nullptr;
};

#endif // ESEVENTADDIMAGE_H
