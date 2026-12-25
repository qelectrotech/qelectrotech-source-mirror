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
#ifndef DIAGRAMEVENTADDSHAPE_H
#define DIAGRAMEVENTADDSHAPE_H

#include <qetgraphicsitem/qetshapeitem.h>
#include "diagrameventinterface.h"

class QGraphicsEllipseItem;
class QUndoCommand;

/**
	@brief The DiagramEventAddShape class
	This event manage the creation of a shape.
*/
class DiagramEventAddShape : public DiagramEventInterface
{
		Q_OBJECT

	public:
		DiagramEventAddShape(Diagram *diagram, QetShapeItem::ShapeType shape_type, bool half_arc = false);

		~DiagramEventAddShape() override;
		void mousePressEvent       (QGraphicsSceneMouseEvent *event) override;
		void mouseMoveEvent        (QGraphicsSceneMouseEvent *event) override;
		void mouseReleaseEvent     (QGraphicsSceneMouseEvent *event) override;
		void mouseDoubleClickEvent (QGraphicsSceneMouseEvent *event) override;
		void keyPressEvent         (QKeyEvent *event) override;
		void keyReleaseEvent       (QKeyEvent *event) override;
		void init() override;

	private:
		void updateHelpCross (const QPointF &p);
		void applyPosition (const QPointF &pos, Qt::KeyboardModifiers mods);
		void updateCreationHint () const;
		void showCenterMarker (const QPointF &scenePos);
		void hideCenterMarker ();
		void reapplyLastPosition (QKeyEvent *event);

	protected:
		//Factory hook so a subclass can create a different QetShapeItem
		//subclass (e.g. StructureBoxItem) while reusing all the mouse
		//handling below unchanged.
		virtual QetShapeItem *createShapeItem(QPointF p1, QPointF p2, QetShapeItem::ShapeType shape_type);
			/**
				Called once the shape is drawn, right before it is added.
				@return the undo step to push, holding the add of the
				shape: the plain add of it, which is what a shape gets by
				default, or a step a subclass has built for what else it
				made with this shape -- a symbol, a wire -- so that one
				undo takes all of it away. Null refuses the shape: it
				comes off the folio again and nothing is added, for a
				subclass which decides against it once it knows what the
				shape surrounds.
			*/
		virtual QUndoCommand *shapeDrawn(QetShapeItem *shape);
			/**
				@return the hint shown before the first click: what this
				tool wants the user to do first. Overridden by a tool
				whose first click means something else than the shape's
				own corner.
			*/
		virtual QString beforeClickHint() const;
			/**
				@return the hint shown after the first click: what this
				tool wants the user to do to finish.
			*/
		virtual QString afterClickHint() const;

		QetShapeItem::ShapeType  m_shape_type;
		bool                     m_half_arc = false;   // Ellipse only: draw a half arc whose chord is the first click's height (the Arc tool)
		QetShapeItem            *m_shape_item;
		QGraphicsLineItem       *m_help_horiz, *m_help_verti;
		QPointF                  m_anchor_point;   // the shape's first-click point -- meaningful once m_shape_item exists
		QGraphicsEllipseItem    *m_center_marker = nullptr;   // shown only while Ctrl-anchoring is actually in effect, so it doubles as confirmation that it is
		bool                     m_center_anchored = false;   // re-decided live on every applyPosition() call, from current Ctrl state
		QPointF                  m_last_mouse_scene_pos;      // raw, unsnapped -- lets a modifier-only change re-snap correctly when reapplied
};

#endif // DIAGRAMEVENTADDSHAPE_H
