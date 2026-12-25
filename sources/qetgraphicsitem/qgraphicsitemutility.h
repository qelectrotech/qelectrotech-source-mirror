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
#ifndef QGRAPHICSITEMUTILITY_H
#define QGRAPHICSITEMUTILITY_H

#include <QtGlobal>

class QGraphicsItem;
class Element;
class QPainter;

namespace QGIUtility
{
	bool centerToParentBottom  (QGraphicsItem *item);
	bool centerToBottomDiagram (QGraphicsItem *item_to_center, Element *element_to_follow, qreal offset = 0 );
	void drawBoundingRectSelection(QGraphicsItem *item, QPainter *painter);
		/// A selected symbol framed in the highlight colour, solid and
		/// wider, on a light fill, rather than the thin grey dashes kept
		/// for the hover. Off by default; kept in the settings.
	bool strongSelection();
	void setStrongSelection(bool strong);
		/// Settings > Mouse and input: where symbols overlap, the mouse
		/// takes the one whose drawing is nearest, not the topmost
	bool pickNearestSymbol();
	void setPickNearestSymbol(bool nearest);
		/// Corner radius of the frame around a selected or highlighted
		/// symbol: 10, as always, by default; 0 draws it square
	int selectionFrameRadius();
	void setSelectionFrameRadius(int radius);
}

#endif // QGRAPHICSITEMUTILITY_H
