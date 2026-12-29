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
#ifndef INDEPENDENT_TEXT_ITEM_H
#define INDEPENDENT_TEXT_ITEM_H

#include "diagramtextitem.h"

#include <QUuid>

/**
	This class represents an independent text field on a particular diagram.
	It may be moved, edited, and rotated.
*/
class IndependentTextItem : public DiagramTextItem
{
	Q_OBJECT

	Q_PROPERTY(qreal textWidth READ textWidth WRITE setTextWidth NOTIFY textWidthChanged)
	Q_PROPERTY(QUuid destination READ destination WRITE setDestination NOTIFY destinationChanged)
	Q_PROPERTY(QString layer READ layer WRITE setLayer NOTIFY layerChanged)
		
		// constructors, destructor
	signals:
		void uuidChanged();
		void textWidthChanged(qreal width);
		void destinationChanged();
		void layerChanged();

	public:
		IndependentTextItem();
		IndependentTextItem(const QString &);
		~IndependentTextItem() override;
	
		// attributes
	public:
		enum { Type = UserType + 1005 };
		int type() const override { return Type; }
		
		void fromXml(const QDomElement &) override;
		QDomElement toXml(QDomDocument &) const override;
		QUuid uuid() const {return m_uuid;}
		void setUuid(const QUuid &uuid) {m_uuid = uuid; emit uuidChanged();}
		void newUuid() {setUuid(QUuid::createUuid());}	//create new uuid for this item

			//Hide QGraphicsTextItem::textWidth()/setTextWidth(), which are not
			//virtual: called through a QGraphicsTextItem or DiagramTextItem
			//pointer they would change the document only, and the width would
			//be neither saved nor shown in the properties. Use these, or the
			//"textWidth" property.
		qreal textWidth() const {return m_text_width;}
		void setTextWidth(qreal width);

			//For a centred or right-aligned text of automatic width: it is
			//made as wide as its lines need again when its font or its words
			//change, its middle or its right edge staying in place, and its
			//width is saved. Texts made in the window do not have it.
		bool fitsWidth() const {return m_fits_width;}
		void setFitsWidth(bool fits);
		Qt::Alignment lineAlignment() const;

			//The folio this text leads to (a reference such as /12.3):
			//Ctrl-click follows it, and the PDF export makes it a link.
			//Null for a text which leads nowhere. Navigation only, it does
			//not make an electrical link.
		QUuid destination() const {return m_destination;}
		void setDestination(const QUuid &folio);
		QString layer() const;
		void setLayer(const QString &l);
		
	protected:
		void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
		void focusOutEvent(QFocusEvent *event) override;
		bool textResizeHandlesWanted() const override;
		bool hasUserTextWidth() const override {return m_text_width > 0;}
		void refitWidth(const QRectF &before) override;
		Qt::Alignment keptLineAlignment() const override;

	private:
		void wrapAtWords();
		qreal alignedWidth() const;

		QUuid m_uuid = QUuid::createUuid();
		qreal m_text_width = -1;
		bool m_fits_width = false;
		QUuid m_destination;
};
#endif
