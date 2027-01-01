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
#ifndef CABINETLAYOUTREFERENCEITEM_H
#define CABINETLAYOUTREFERENCEITEM_H

#include "qetgraphicsitem.h"

#include <QFont>
#include <QPen>
#include <QPixmap>
#include <QPointer>
#include <QScopedPointer>
#include <QUuid>

class QETProject;
class QSvgRenderer;
class Element;

/**
	@brief The CabinetLayoutReferenceItem class
	A box on a cabinet layout folio (Diagram::cabinetLayoutEnabled()) that
	stands for a device drawn elsewhere in the project: its front view
	(width x height) or its side view (depth x height), at the folio's
	scale (Diagram::cabinetLayoutScale()). The sizes come from the
	device's "width", "height" and "depth" informations, in mm; the
	picture, if the device's symbol has one, from its layout picture
	(ElementData::m_layout_reference).

	The box keeps the uuid of its device and links to it once the project
	is loaded (linkToSource()). It then follows the device: its label and
	sizes. The last label and sizes it saw are saved with the box, so a
	box whose device is gone still shows what it was. Such a box is an
	orphan (isOrphaned()), drawn in red: the device was deleted, or is
	not in this project.

	Based on the work of IBSYSLevi in pull request #1400.
*/
class CabinetLayoutReferenceItem : public QetGraphicsItem
{
	Q_OBJECT

	Q_PROPERTY(QPen pen READ pen WRITE setPen NOTIFY changed)
	Q_PROPERTY(QBrush brush READ brush WRITE setBrush NOTIFY changed)
	Q_PROPERTY(qreal textRotation READ textRotation WRITE setTextRotation NOTIFY changed)
	Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY changed)
	Q_PROPERTY(QString displayedInfoKey READ displayedInfoKey WRITE setDisplayedInfoKey NOTIFY changed)
	Q_PROPERTY(QUuid sourceElementUuid READ sourceElementUuid WRITE setSourceElementUuid NOTIFY changed)

	public:
		explicit CabinetLayoutReferenceItem(const QUuid &source_element_uuid = QUuid(),
											bool is_side_view = false,
											QGraphicsItem *parent = nullptr);
		~CabinetLayoutReferenceItem() override;

		enum { Type = UserType + 1026 };
		int type() const override { return Type; }

		void setPos(const QPointF &p) override;
		QRectF boxRect() const;
		QRectF boundingRect() const override;
		void paint(QPainter *painter,
				   const QStyleOptionGraphicsItem *options,
				   QWidget *widget = nullptr) override;

		QDomElement toXml(QDomDocument &document) const;
		bool fromXml(const QDomElement &dom_element);

		QUuid uuid() const { return m_uuid; }
		void setUuid(const QUuid &uuid);
		void newUuid() { setUuid(QUuid::createUuid()); }

		QUuid sourceElementUuid() const { return m_source_element_uuid; }
		void setSourceElementUuid(const QUuid &uuid);
		bool isSideView() const { return m_is_side_view; }
		bool isOrphaned() const;
		QString label() const { return m_label; }
			/// The size of the device the box shows, in mm; 0 if unknown
		qreal realWidthMm() const { return m_real_width_mm; }
		qreal realHeightMm() const { return m_real_height_mm; }
		Element *sourceElement() const { return m_source_element.data(); }

		QPen pen() const { return m_box_pen; }
		void setPen(const QPen &pen);
		QBrush brush() const { return m_box_brush; }
		void setBrush(const QBrush &brush);
		qreal textRotation() const { return m_text_rotation; }
		void setTextRotation(qreal angle);
		QFont font() const { return m_font; }
		void setFont(const QFont &font);
		QString displayedInfoKey() const { return m_displayed_info_key; }
		void setDisplayedInfoKey(const QString &key);
		bool hasLayoutPicture() const;

		void paintForExport(QPainter *painter) const;
		void fitFontSizeToBox();
		void recomputeBoxSize();
		void linkToSource(QETProject *project);
		void jumpToSource() const;

		static Element *sourceElement(QETProject *project, const QUuid &source_element_uuid);
		static bool hasSize(const Element *element, bool is_side_view);
		static bool existsReferenceFor(QETProject *project,
									   const QUuid &source_element_uuid,
									   bool is_side_view,
									   const CabinetLayoutReferenceItem *except = nullptr);
		static void sourceSceneChanged(QETProject *project, const Element *element);
		static void foliosChanged(QETProject *project);
		static QList<CabinetLayoutReferenceItem *> boxesFor(QETProject *project,
															const QUuid &source_element_uuid);

	signals:
		void uuidChanged();
			/// Anything saved of the box changed, but its position
		void changed();

	protected:
		void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override;
		QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

	private:
		void onSourceInfoChanged();
		void applyElementData(const Element *element);
		void applyLayoutPicture(const Element *element);
		void drawBox(QPainter *painter) const;
		void drawLabel(QPainter *painter) const;
		QRectF labelRect() const;
		static QList<Diagram *> layoutFolios(QETProject *project);
		qreal paperPxPerMm() const;

		QUuid m_uuid;
		QUuid m_source_element_uuid;
		bool m_is_side_view = false;

		QPointer<Element> m_source_element;

			//What was last seen of the device, saved for an orphan
		QString m_label;
		qreal m_real_width_mm  = 0.0;
		qreal m_real_height_mm = 0.0;

		qreal m_box_width  = 20;
		qreal m_box_height = 20;

		QPen m_box_pen { QColor(Qt::black), 1.0 };
		QBrush m_box_brush { QColor(200, 200, 200, 65) };
		qreal m_text_rotation = 0;
		QString m_displayed_info_key = QStringLiteral("label");
		QFont m_font { QStringLiteral("Sans Serif"), 7 };

			//The layout picture of the device's symbol: one or the other
		QScopedPointer<QSvgRenderer> m_layout_svg_renderer;
		QPixmap m_layout_pixmap;
};

#endif // CABINETLAYOUTREFERENCEITEM_H
