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
#ifndef ELEMENTPICTUREFACTORY_H
#define ELEMENTPICTUREFACTORY_H

#include <QMutex>
#include <QSharedPointer>
#include <QHash>
#include <QSet>
#include <QPair>
#include <QTransform>
#include <QColor>

class ElementsLocation;
class QPicture;
class QUuid;
class QDomElement;
class QPainter;
class QGraphicsSimpleTextItem;

/**
	@brief The ElementPictureFactory class
	This class is singleton factory, use
	to create and get the picture use by elements
*/
class ElementPictureFactory
{
	public :
		struct primitives
		{
			QList<QLineF> m_lines;
			QList<QRectF> m_rectangles;
			QList<QRectF> m_circles;
			QList<QVector<QPointF>> m_polygons;
			QList<QVector<qreal>> m_arcs;
			QList<QGraphicsSimpleTextItem*> m_texts;
				/// Whether each part above shows on paper: a visible
				/// line or fill. False for a part drawn with no pen
				/// (line-weight none), a white or transparent pen and no
				/// fill, and for a picture's outline. One per part, in
				/// the same order.
			QList<bool> m_lines_drawn;
			QList<bool> m_rectangles_drawn;
			QList<bool> m_circles_drawn;
			QList<bool> m_polygons_drawn;
			QList<bool> m_arcs_drawn;
		};
		
		
		/**
			@brief instance
			@return The instance of the factory
		*/
		static ElementPictureFactory* instance()
		{
			static QMutex mutex;
			if (!m_factory)
			{
				mutex.lock();
				if (!m_factory) {
					m_factory = new ElementPictureFactory();	
				}
				mutex.unlock();
			}
			return m_factory;
		}
		
		/**
			@brief dropInstance
			Drop the instance of factory
		*/
		static void dropInstance()
		{
			static QMutex mutex;
			if (m_factory)
			{
				mutex.lock();
				delete m_factory;
				m_factory = nullptr;
				mutex.unlock();
			}
		}

			/// The "thin" line weight of an element part, in px: 0.5 px as
			/// drawn since always, or @a thin_px (thinPx()) for a folio of
			/// a project drawn to scale; 0 is as always
		static qreal thinWidth(qreal thin_px);
			/// The thin line weight in a project drawn to scale: 0.18 mm
			/// (ISO 128-20 very thin) at @a px_per_mm pixels per mm
		static constexpr qreal thin_line_mm = 0.18;
			/// The other weights of a symbol part in a project drawn to
			/// scale that asks for them, in mm: line groups of ISO 128-20,
			/// thick 0.5 mm being twice thin 0.25 mm, and 1.0 mm for the
			/// extra thick one
		static constexpr qreal normal_line_mm = 0.25;
		static constexpr qreal thick_line_mm = 0.5;
		static constexpr qreal extra_thick_line_mm = 1.0;
		static qreal thinPx(qreal px_per_mm);
			/// The width in px of the line weight @a weight of a symbol
			/// part ("thin", "normal", "hight" or "eleve"), 0 for another
			/// one. @a thin_px (thinPx()) is 0 for the plain drawing:
			/// 0.5, 1, 2 and 5 px. @a iso_px_per_mm is 0 unless the
			/// project is drawn to scale and draws the weights at the
			/// widths of ISO 128-20: then they are in mm at that many px
			/// per mm. Thin follows @a thin_px in both cases.
		static qreal weightWidth(const QString &weight, qreal thin_px, qreal iso_px_per_mm = 0);
			/// @a color : the colour the definition's own colours are
			/// drawn in, for a symbol whose definition says it takes the
			/// colour of its conductors. An invalid colour draws the
			/// definition exactly as it is, which is what every symbol
			/// that does not say so gets.
		void getPictures(const ElementsLocation &location, QPicture &picture, QPicture &low_picture,
						 qreal thin_px = 0, const QColor &color = QColor(),
						 qreal iso_px_per_mm = 0);
		void getReadablePictures(const ElementsLocation &location, const QTransform &texts_transform,
								 QPicture &picture, QPicture &low_picture, qreal thin_px = 0,
								 const QColor &color = QColor(),
								 qreal iso_px_per_mm = 0);
		QPixmap pixmap(const ElementsLocation &location);
		QByteArray getSvg(const ElementsLocation &location);
		ElementPictureFactory::primitives getPrimitives(const ElementsLocation &location);
		void dropCache(const ElementsLocation &location);
		QPicture pictureFromDefinition(const QDomElement &definition) const;

	private:
		ElementPictureFactory() {}
		ElementPictureFactory (const ElementPictureFactory &);
		ElementPictureFactory operator= (const ElementPictureFactory &);
		~ElementPictureFactory();

		static QUuid cacheKey(const ElementsLocation &location);
		static QUuid thinKey(const QUuid &key, qreal thin_px, qreal iso_px_per_mm = 0);
			/// The key of the drawing of a definition whose colours are
			/// @a color, beside the plain one: cached for each colour a
			/// symbol takes from its conductors, see colourKey()
		static QUuid colourKey(const QUuid &key, const QColor &color);
		static QUuid keyFor(const ElementsLocation &location, qreal thin_px, const QColor &color,
						   qreal iso_px_per_mm = 0);
		static int readableKey(const QTransform &texts_transform);
		bool build(const ElementsLocation &location, QPicture *picture=nullptr, QPicture *low_picture=nullptr,
				   const QTransform &texts_transform=QTransform(), qreal thin_px=0,
				   const QColor &color=QColor(), qreal iso_px_per_mm=0);
		void parseElement(const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parseLine   (const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parseRect   (const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parseEllipse(const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parseCircle (const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parseArc    (const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parsePolygon(const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parseText   (const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parseImage  (const QDomElement &dom, QPainter &painter, primitives &prim) const;
		void parsePlcTable(const QDomElement &dom, const QDomElement &plc_data, QPainter &painter) const;
		void setPainterStyle(const QDomElement &dom, QPainter &painter) const;
		static bool drawsSomething(const QPainter &painter, bool filled = true);
			/// @a color, one colour of the definition, in the colour the
			/// drawing takes: itself when there is none to take or when it
			/// is white, which covers what is under it rather than inks it
		QColor buildColor(const QColor &color) const;
		
		QHash<QUuid, QPicture> m_pictures_H;
		QHash<QUuid, QPicture> m_low_pictures_H;
			/// Drawings whose texts read normally once an element has
			/// mirrored or turned them, by element and readableKey(), see
			/// getReadablePictures()
		QHash<QPair<QUuid, int>, QPicture> m_readable_pictures_H;
		QHash<QPair<QUuid, int>, QPicture> m_readable_low_pictures_H;
			/// What build() undoes on each text, read by parseText()
		QTransform m_build_texts_undo;
			/// What build() draws thin lines with, read by setPainterStyle()
		qreal m_build_thin_px = 0;
			/// px per mm of the weights in mm of the build, 0 for 1, 2 and 5 px
		qreal m_build_iso_px_per_mm = 0;
			/// What build() draws the definition's colours in, read by
			/// setPainterStyle() and parseText(); invalid draws it as the
			/// definition has it
		QColor m_build_color;
			/// The thin widths drawings were cached for, see dropCache()
		QSet<QPair<qreal, qreal>> m_thin_widths;
			/// The colours drawings were cached in, so dropCache() can
			/// find their keys again, see colourKey()
		QSet<QRgb> m_colours;
		QHash<QUuid, QPixmap> m_pixmap_H;
		QHash<QUuid, primitives> m_primitives_H;
		static ElementPictureFactory* m_factory;
};

#endif // ELEMENTPICTUREFACTORY_H
