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
#ifndef DIAGRAMEVENTADDSHIELD_H
#define DIAGRAMEVENTADDSHIELD_H

#include "diagrameventaddshape.h"

#include <QVector>

class QGraphicsLineItem;

/**
	@brief The DiagramEventAddShield class draws the shield of a cable.

	It reuses DiagramEventAddShape's two-click ellipse handling and adds
	what makes the ellipse a shield:

	The first click places the connection point (Anschluss) the shield is
	wired from. The first grid step from it stays a line -- drawn while
	the ring is drawn -- and the ring begins where that step ends, so the
	gesture is: click where the connection point goes, move towards the
	cable, click again to end the ring around it.

	The second click works out which cable that is, from the conductors
	the ring surrounds: one cable is the shield's cable, none is asked
	about (an internal connection may need a shield with no cable), and
	more than one is refused -- a shield is the shield of one cable. Then
	the ring, the connection point and the cable are added in one undo
	step, and the connection point is wired up the way any symbol placed
	by hand is.
*/
class DiagramEventAddShield : public DiagramEventAddShape
{
		Q_OBJECT

	public:
		explicit DiagramEventAddShield(Diagram *diagram);
		~DiagramEventAddShield() override;

		void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
		void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
		void keyPressEvent(QKeyEvent *event) override;

	protected:
		QetShapeItem *createShapeItem(QPointF p1, QPointF p2,
									  QetShapeItem::ShapeType shape_type) override;
		QUndoCommand *shapeDrawn(QetShapeItem *shape) override;
		QString beforeClickHint() const override;
		QString afterClickHint() const override;

	private:
			///The ring begins one grid step out from the first click:
			///that step stays the line to the connection point. Worked
			///out from the anchor and the mouse alone, so calling it
			///again changes nothing
		void finishGeometry();
			///The line from the connection point to the ring, drawn
			///while the ring is drawn: the shield draws it itself once
			///the connection point exists
		void updateLinePreview();
		void clearLinePreview();
			///The cable the conductors inside the ring belong to, worked
			///out with the user: asked when there is none, chosen when
			///there are several
			///@return false when the shield is refused after all
		bool workOutCable();
			///The quarter turns the connection point is turned by: its
			///terminal upwards for a ring drawn across the cable, to the
			///left for one drawn along it
		int anschlussOrientation() const;
			///The cable the ring shields, none when the user accepted a
			///shield without one
		QUuid m_cable_uuid;
			///The line drawn from the connection point to the ring while
			///the ring is drawn; no undo step of its own, it goes with
			///the drawing
		QGraphicsLineItem *m_line_preview = nullptr;

	public:
			///The cables the conductors inside @a ring belong to, one
			///entry each: what the tool asks the user about, and what a
			///test can check with nobody to ask
		static QVector<QUuid> cablesUnder(Diagram *diagram, const QRectF &ring);
};

#endif // DIAGRAMEVENTADDSHIELD_H
