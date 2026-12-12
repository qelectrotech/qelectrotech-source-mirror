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
#ifndef PART_IMAGE_H
#define PART_IMAGE_H

#include "customelementgraphicpart.h"
#include "elementimage.h"

class QetGraphicsHandlerItem;

/**
	@brief The PartImage class
	A picture (PNG, JPEG or SVG) in the drawing of an element, saved in the
	element definition as an <image> part, see ElementImage for its format.
	m_rect is the box of the picture before it is turned, in item
	coordinates; the item itself is never turned, the picture is.
*/
class PartImage : public CustomElementGraphicPart
{
		Q_OBJECT

		Q_PROPERTY(QRectF rect READ rect WRITE setRect NOTIFY rectChanged)
		Q_PROPERTY(qreal angle READ angle WRITE setAngle NOTIFY angleChanged)
		Q_PROPERTY(bool mirrored READ isMirrored WRITE setMirrored NOTIFY mirroredChanged)
		Q_PROPERTY(bool keepRatio READ keepRatio WRITE setKeepRatio NOTIFY keepRatioChanged)
		Q_PROPERTY(qreal imageOpacity READ imageOpacity WRITE setImageOpacity NOTIFY imageOpacityChanged)
		Q_PROPERTY(QByteArray imageData READ imageData WRITE setImageData NOTIFY imageChanged)

	public:
		PartImage(QETElementEditor *editor, QGraphicsItem *parent = nullptr);
		~PartImage() override;

	private:
		PartImage(const PartImage &);

	signals:
		void rectChanged();
		void angleChanged();
		void mirroredChanged();
		void keepRatioChanged();
		void imageOpacityChanged();
		void imageChanged();

	public:
		enum { Type = UserType + 1111 };
		int type() const override { return Type; }
		void paint(QPainter *painter, const QStyleOptionGraphicsItem *options,
				   QWidget *widget = nullptr) override;
		QString name() const override {
			return QObject::tr("image", "element part name");
		}
		QString xmlName() const override { return QStringLiteral("image"); }
		const QDomElement toXml(QDomDocument &document) const override;
		void fromXml(const QDomElement &element) override;

		QRectF rect() const { return m_rect; }
		void setRect(const QRectF &rect);
		qreal angle() const { return m_angle; }
		void setAngle(qreal angle);
		bool isMirrored() const { return m_mirrored; }
		void setMirrored(bool mirrored);
		bool keepRatio() const { return m_keep_ratio; }
		void setKeepRatio(bool keep);
		qreal imageOpacity() const { return m_opacity; }
		void setImageOpacity(qreal opacity);
		QByteArray imageData() const { return m_image.data(); }
		void setImageData(const QByteArray &data);
		const ElementImage &image() const { return m_image; }

		void rotateAboutOrigin(qreal degrees);
		void mirror(qreal axis_x = 0);
		void flip(qreal axis_y = 0);
		void restoreRatio();

		QRectF sceneGeometricRect() const override;
		QPainterPath shape() const override;
		QPainterPath shadowShape() const override;
		QRectF boundingRect() const override;
		bool isUseless() const override;

		void startUserTransformation(const QRectF &rect) override;
		void handleUserTransformation(const QRectF &initial_rect,
									  const QRectF &new_rect) override;

		void addHandler() override;
		void removeHandler() override;

	protected:
		QVariant itemChange(GraphicsItemChange change,
							const QVariant &value) override;
		bool sceneEventFilter(QGraphicsItem *watched, QEvent *event) override;

	private:
		QPolygonF outline() const;
		void moveCenterTo(const QPointF &scene_center);
		void adjustHandlerPos();
		void handlerMouseMoveEvent(QGraphicsSceneMouseEvent *event);
		void handlerMouseReleaseEvent();

		ElementImage m_image;
		QRectF m_rect;
		QRectF m_old_rect;
		qreal m_angle = 0;
		bool m_mirrored = false;
		bool m_keep_ratio = true;
		qreal m_opacity = 1.0;
		QPointF m_saved_center;
		QSizeF m_saved_size;
		int m_vector_index = -1;
		QVector<QetGraphicsHandlerItem *> m_handler_vector;
};

#endif // PART_IMAGE_H
