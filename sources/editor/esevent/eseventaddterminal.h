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
#ifndef ESEVENTADDTERMINAL_H
#define ESEVENTADDTERMINAL_H

#include "eseventinterface.h"
#include <qet.h>

class ElementScene;
class PartArc;
class PartEllipse;
class PartLine;
class PartRectangle;
class PartTerminal;
class QGraphicsSceneMouseEvent;

/**
	@brief The ESEventAddTerminal class
	This ESEvent manage creation of terminal in an ElementScene.
	According to its Style, the terminal can be created together with a
	drawing (a circle or a connector pin) in one undo step.
*/
class ESEventAddTerminal : public ESEventInterface
{
	public:
			/// What is drawn with the terminal, placed together with it
		enum class Style { Plain, Circle, Pin };

		ESEventAddTerminal(ElementScene *scene, Style style = Style::Plain);
		~ESEventAddTerminal() override;

		bool mouseMoveEvent    (QGraphicsSceneMouseEvent *event) override;
		bool mouseReleaseEvent (QGraphicsSceneMouseEvent *event) override;
		bool keyPressEvent     (QKeyEvent *event) override;

	private:
		void newParts(Qet::Orientation orientation, const QPointF &pos);
		void placeParts();

		PartTerminal  *m_terminal = nullptr;
			/// The circle the terminal stands on (Style::Circle)
		PartEllipse   *m_circle   = nullptr;
			/// The arc and the filled contact of a connector pin (Style::Pin)
		PartArc       *m_arc      = nullptr;
		PartRectangle *m_contact  = nullptr;
			/// The stroke the wire leaves along (Style::Circle and Style::Pin)
		PartLine      *m_stroke   = nullptr;
		Style          m_style    = Style::Plain;
};

#endif // ESEVENTADDTERMINAL_H
