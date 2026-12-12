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
#ifndef ELEMENTIMAGE_H
#define ELEMENTIMAGE_H

#include <QByteArray>
#include <QImage>
#include <QRectF>
#include <QSharedPointer>
#include <QString>
#include <QTransform>

class QDomElement;
class QPainter;
class QSvgRenderer;

/**
	@brief The ElementImage class
	The picture of an <image> part of an element definition: the bytes of
	a PNG, JPEG or SVG file, kept as they are and written in base64 as the
	text of the <image> element. Shared by the part of the element editor
	(PartImage) and by the drawing of the element (ElementPictureFactory),
	so that both draw it the same way.

	The geometry of an <image> part:
	- x, y, width, height: the box of the picture before it is turned, in
	  the coordinates of the element; the picture is stretched to it;
	- rotation: degrees, clockwise, about the centre of the box;
	- mirror: "true" to show the picture mirrored left to right, before it
	  is turned;
	- opacity: 0 to 1.
*/
class ElementImage
{
	public:
		ElementImage() = default;

		static ElementImage fromData(const QByteArray &data);
		static ElementImage fromXml(const QDomElement &image);
		static QString formatOf(const QByteArray &data);
		static QByteArray shrunk(const QByteArray &data, int max_side);
		static QTransform boxTransform(const QRectF &box, qreal angle,
									   bool mirrored);

		bool isNull() const;
		QString format() const;
		QByteArray data() const;
		QString base64() const;
		QSizeF naturalSize() const;
		void draw(QPainter &painter, const QRectF &box, qreal angle = 0,
				  bool mirrored = false, qreal opacity = 1.0) const;

	private:
		QByteArray m_data;
		QString m_format;
		QImage m_raster;
		QSharedPointer<QSvgRenderer> m_svg;
};

#endif // ELEMENTIMAGE_H
