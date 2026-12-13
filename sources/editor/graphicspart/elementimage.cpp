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
#include "elementimage.h"

#include <QBuffer>
#include <QDomElement>
#include <QImageReader>
#include <QPainter>
#include <QSvgRenderer>

/**
	@brief ElementImage::fromData
	@param data : the bytes of a PNG, JPEG or SVG file
	@return the picture, null if @a data is none of these or cannot be read
*/
ElementImage ElementImage::fromData(const QByteArray &data)
{
	ElementImage image;
	const QString format = formatOf(data);
	if (format.isEmpty()) return image;

	if (format == QLatin1String("svg"))
	{
		auto renderer = QSharedPointer<QSvgRenderer>::create(data);
		if (!renderer->isValid()) return image;
		image.m_svg = renderer;
	}
	else
	{
		QImage raster;
		if (!raster.loadFromData(data, format.toLatin1().constData()))
			return image;
		image.m_raster = raster;
	}
	image.m_data = data;
	image.m_format = format;
	return image;
}

/**
	@brief ElementImage::fromXml
	@param image : an <image> element of an element definition
	@return the picture its text holds in base64, null if it holds none
*/
ElementImage ElementImage::fromXml(const QDomElement &image)
{
	return fromData(QByteArray::fromBase64(image.text().trimmed().toLatin1()));
}

/**
	@brief ElementImage::formatOf
	@return "png", "jpg" or "svg" after the first bytes of @a data, or an
	empty string for any other kind of file
*/
/**
	@brief ElementImage::shrunk
	A PNG or JPEG larger than @a max_side pixels on its longest side,
	made that size, in the same format; anything else as it is. Large
	product pictures are read scaled, so they need not fit in memory at
	their full size.
	@return the picture to keep
*/
QByteArray ElementImage::shrunk(const QByteArray &data, int max_side)
{
	const QString format = formatOf(data);
	if (format != QLatin1String("png") && format != QLatin1String("jpg"))
		return data;

	QBuffer in;
	in.setData(data);
	in.open(QIODevice::ReadOnly);
	QImageReader reader(&in);
	const QSize size = reader.size();
	if (!size.isValid() || qMax(size.width(), size.height()) <= max_side)
		return data;
	reader.setScaledSize(size.scaled(max_side, max_side, Qt::KeepAspectRatio));

		//A photo of a manufacturer can be larger than Qt reads by default
	const int limit = QImageReader::allocationLimit();
	QImageReader::setAllocationLimit(2048);
	QImage image = reader.read();
	QImageReader::setAllocationLimit(limit);
	if (image.isNull())
		return data;
	if (qMax(image.width(), image.height()) > max_side)
		image = image.scaled(max_side, max_side, Qt::KeepAspectRatio,
							 Qt::SmoothTransformation);

	QByteArray out;
	QBuffer buffer(&out);
	buffer.open(QIODevice::WriteOnly);
	const bool jpeg = format == QLatin1String("jpg");
	if (!image.save(&buffer, jpeg ? "JPG" : "PNG", jpeg ? 90 : -1))
		return data;
	return out;
}

QString ElementImage::formatOf(const QByteArray &data)
{
	if (data.startsWith("\x89PNG\r\n\x1a\n"))
		return QStringLiteral("png");
	if (data.startsWith("\xff\xd8\xff"))
		return QStringLiteral("jpg");

	const QByteArray head = data.left(4096).trimmed();
	if (head.startsWith('<') && head.contains("<svg"))
		return QStringLiteral("svg");
	return QString();
}

/**
	@brief ElementImage::boxTransform
	@return the transformation from the box of a picture, as it is before it
	is turned, to where it is drawn: mirrored left to right if @a mirrored,
	then turned by @a angle degrees clockwise, both about the centre of
	@a box.
*/
QTransform ElementImage::boxTransform(const QRectF &box, qreal angle,
									  bool mirrored)
{
	const QPointF c = box.center();
	QTransform t;
	t.translate(c.x(), c.y());
	t.rotate(angle);
	if (mirrored) t.scale(-1, 1);
	t.translate(-c.x(), -c.y());
	return t;
}

bool ElementImage::isNull() const
{
	return m_format.isEmpty();
}

QString ElementImage::format() const
{
	return m_format;
}

QByteArray ElementImage::data() const
{
	return m_data;
}

QString ElementImage::base64() const
{
	return QString::fromLatin1(m_data.toBase64());
}

/**
	@brief ElementImage::naturalSize
	@return the size of the picture in its file: pixels of a PNG or JPEG,
	the default size of an SVG
*/
QSizeF ElementImage::naturalSize() const
{
	if (m_svg) return m_svg->defaultSize();
	return m_raster.size();
}

/**
	@brief ElementImage::draw
	Draws the picture stretched to @a box, turned by @a angle and mirrored
	if @a mirrored (see boxTransform()), with @a opacity.
*/
void ElementImage::draw(QPainter &painter, const QRectF &box, qreal angle,
						bool mirrored, qreal opacity) const
{
	if (isNull() || box.isEmpty()) return;

	painter.save();
	painter.setTransform(boxTransform(box, angle, mirrored), true);
	painter.setOpacity(painter.opacity() * qBound(0.0, opacity, 1.0));
	painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
	if (m_svg) m_svg->render(&painter, box);
	else painter.drawImage(box, m_raster);
	painter.restore();
}
