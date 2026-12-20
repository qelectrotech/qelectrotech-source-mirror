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
#ifndef SHIELDSHAPEITEM_H
#define SHIELDSHAPEITEM_H

#include <qetgraphicsitem/qetshapeitem.h>

#include <QPointer>
#include <QUuid>

class Diagram;
class Element;
class QETProject;

/**
	@brief The ShieldShapeItem class draws the shield of one cable.

	It is an ordinary ellipse of the drawing -- the dash-dot ring drawn
	around the cable -- plus what makes it a shield: which cable it
	shields, and the connection point (Anschluss) it is wired from, which
	a short line joins to the ring.

	The line is not stored: it is worked out from where the Anschluss
	stands, so dragging that symbol takes the line with it, with no undo
	step of its own -- the same rule as a wire follows its terminal.
*/
class ShieldShapeItem : public QetShapeItem
{
	Q_OBJECT

	public:
		ShieldShapeItem(const QPointF &p1 = QPointF(),
						const QPointF &p2 = QPointF(),
						QGraphicsItem *parent = nullptr);
		~ShieldShapeItem() override;

			///True when @a e is a shape written as a shield: the folio
			///reads one back as a ShieldShapeItem and not as a plain
			///ellipse, the way it tells a structure box
		static bool isShieldXml(const QDomElement &e);
		bool fromXml(const QDomElement &e) override;
		QDomElement toXml(QDomDocument &document) const override;

			///The cable whose conductors this ring surrounds
		QUuid cableUuid() const {return m_cable_uuid;}
		void setCableUuid(const QUuid &uuid);

			///The identity of the connection point the shield is wired
			///from, as saved; the symbol itself once it is found
		QUuid anschlussUuid() const {return m_anschluss_uuid;}
		Element *anschluss() const {return m_anschluss.data();}
			///Takes @a element as the connection point of this shield,
			///or none when it is null. Called by the folio when a symbol
			///arrives or leaves, and by the tool which draws the shield
		void setAnschluss(Element *element);

		QRectF boundingRect() const override;
		QPainterPath shape() const override;
		void paint(QPainter *painter,
				   const QStyleOptionGraphicsItem *option,
				   QWidget *widget) override;

			///Where the line to the Anschluss begins: the point of the
			///ring which faces it, or a null point when there is no
			///Anschluss to draw a line to
		QPointF lineStart() const;
			///Where the line ends: where the Anschluss stands
		QPointF lineEnd() const;
			///The point of the ring @a rect which faces @a towards:
			///where a line coming from there meets the ring, worked out
			///from the ellipse rather than from its bounding box, so it
			///touches the ring wherever the ring is shaped
		static QPointF ringPointTowards(const QRectF &rect, const QPointF &towards);

			///Looks the Anschluss up again, by its uuid and failing that
			///by where this shield last saved it standing -- a pasted
			///symbol carries a new uuid and stands where the shield says
		void resolveAnschluss();
			///The Anschluss of one of @a project's shields goes along
			///when @a moved is moved, the way a wire follows its
			///terminal. Called by Element, where the bridges are called
		static void followAnschluss(QETProject *project, Element *moved);

	signals:
			///The cable or the connection point changed: everything
			///worked out from them, the terminal strip first, says so
		void shieldChanged();

	protected:
		QVariant itemChange(GraphicsItemChange change,
							const QVariant &value) override;

	private:
			///Hears the symbols coming and going of @a diagram, the
			///folio this shield is on, and nothing else
		void watchDiagram(Diagram *diagram);
			///Where the Anschluss stood, from the middle of the ring:
			///saved with the shield, and what finds the symbol again
			///when its uuid is not the one saved
		QPointF anschlussOffset() const;

	private:
		QUuid m_cable_uuid;
		QUuid m_anschluss_uuid;
		QPointer<Element> m_anschluss;
		QPointF m_anschluss_offset;
			///The folio whose symbols this shield hears coming and going
		QPointer<Diagram> m_watched;
			///True from the moment this shield is read in until its
			///connection point is found: the search runs once, and only
			///then may the place it saved say which symbol that is
		bool m_lookup_pending = false;
};

#endif // SHIELDSHAPEITEM_H
