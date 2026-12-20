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
#include "eseventaddterminal.h"

#include <editor/UndoCommand/addpartcommand.h>
#include <editor/elementscene.h>
#include <editor/graphicspart/partarc.h>
#include <editor/graphicspart/partellipse.h>
#include <editor/graphicspart/partline.h>
#include <editor/graphicspart/partrectangle.h>
#include <editor/graphicspart/partterminal.h>

#include <QObject>

/**
	@brief ESEventAddTerminal::ESEventAddTerminal
	@param scene
	@param style : what is drawn together with the terminal
*/
ESEventAddTerminal::ESEventAddTerminal(ElementScene *scene, Style style) :
	ESEventInterface(scene),
	m_style(style)
{
	newParts(Qet::North, QPointF());
	m_running  = true;
}

/**
	@brief ESEventAddTerminal::newParts
	Create the terminal and what is drawn with it, and add them to the scene.
	@param orientation : orientation of the new terminal
	@param pos : position of the new terminal
*/
void ESEventAddTerminal::newParts(Qet::Orientation orientation, const QPointF &pos)
{
	m_terminal = new PartTerminal(m_editor);
	m_scene -> addItem(m_terminal);
	m_terminal -> setOrientation(orientation);
	m_terminal -> setPos(pos);

	if (m_style == Style::Circle) {
		m_circle = new PartEllipse(m_editor);
		m_scene -> addItem(m_circle);
	} else if (m_style == Style::Pin) {
		m_arc = new PartArc(m_editor);
		m_scene -> addItem(m_arc);
		m_contact = new PartRectangle(m_editor);
		m_contact -> setFilling(CustomElementGraphicPart::BlackFilling);
		m_scene -> addItem(m_contact);
	}
	if (m_style != Style::Plain) {
		m_stroke = new PartLine(m_editor);
		m_scene -> addItem(m_stroke);
	}
	placeParts();
}

/**
	@brief ESEventAddTerminal::placeParts
	Place what is drawn with the terminal, the wire leaving away from it:
	a circle of 8 with the terminal on its edge, or a connector pin, an arc
	of 12 open towards the symbol over a filled contact.
	In both cases a stroke of 5 goes from the terminal outwards.
*/
void ESEventAddTerminal::placeParts()
{
	QPointF away;   // unit vector the wire leaves along
	int angle = 180;
	switch (m_terminal -> orientation()) {
		case Qet::North : away = QPointF(0, -1); angle = 90;  break;
		case Qet::East  : away = QPointF(1, 0);  angle = 0;   break;
		case Qet::South : away = QPointF(0, 1);  angle = 270; break;
		default         : away = QPointF(-1, 0); angle = 180; break;
	}
	const QPointF p = m_terminal -> pos();

	if (m_circle) {
		m_circle -> setPos(p - away * 4);
		m_circle -> setRect(QRectF(-4, -4, 8, 8));
	}
	if (m_arc) {
			//Angles are in 1/16 of degree
		m_arc -> setPos(p - away * 6);
		m_arc -> setRect(QRectF(-6, -6, 12, 12));
		m_arc -> setStartAngle((angle - 90) * 16);
		m_arc -> setSpanAngle(180 * 16);
	}
	if (m_contact) {
		const bool vertical = away.x() == 0;
		const qreal w = vertical ? 6 : 8;
		const qreal h = vertical ? 8 : 6;
		m_contact -> setPos(p - away * 7);
		m_contact -> setRect(QRectF(-w / 2, -h / 2, w, h));
	}
	if (m_stroke) {
			//From the edge, where the terminal stands, outwards
		m_stroke -> setPos(p);
		m_stroke -> setLine(QLineF(QPointF(), away * 5));
	}
}

/**
	@brief ESEventAddTerminal::~ESEventAddTerminal
*/
ESEventAddTerminal::~ESEventAddTerminal()
{
	delete m_terminal;
	delete m_circle;
	delete m_arc;
	delete m_contact;
	delete m_stroke;
}

/**
	@brief ESEventAddTerminal::mouseMoveEvent
	@param event
	@return
*/
bool ESEventAddTerminal::mouseMoveEvent(QGraphicsSceneMouseEvent *event) {
	QPointF pos = m_scene -> snapToGrid(event -> scenePos());
	updateHelpCross(pos);
	m_terminal -> setPos(pos);
	placeParts();
	return true;
}

/**
	@brief ESEventAddTerminal::mouseReleaseEvent
	@param event
	@return
*/
bool ESEventAddTerminal::mouseReleaseEvent(QGraphicsSceneMouseEvent *event) {
	if (event -> button() == Qt::LeftButton) {
			//The terminal and what is drawn with it, in one undo step
		QVector<QGraphicsItem *> parts;
		if (m_circle)  parts << m_circle;
		if (m_arc)     parts << m_arc;
		if (m_contact) parts << m_contact;
		if (m_stroke)  parts << m_stroke;
		parts << m_terminal;
		m_scene -> undoStack().push(new AddPartCommand(QObject::tr("Terminal"), m_scene, parts));

		//Set new terminal with same rotation
		Qet::Orientation ori = m_terminal -> orientation();
		newParts(ori, m_scene -> snapToGrid(event -> scenePos()));

		return true;
	}
	else if (event -> button() == Qt::RightButton) {
		m_running = false;
		return true;
	}

	return false;
}

/**
	@brief ESEventAddTerminal::keyPressEvent
	@param event
	@return
*/
bool ESEventAddTerminal::keyPressEvent(QKeyEvent *event) {
	if (event -> key() == Qt::Key_Space) {
	
		switch (m_terminal->orientation()) {
			case Qet::North :
				m_terminal -> setOrientation(Qet::East);
				break;
			case Qet::East :
				m_terminal -> setOrientation(Qet::South);
				break;
			case Qet::South :
				m_terminal -> setOrientation(Qet::West);
				break;
			case Qet::West :
				m_terminal -> setOrientation(Qet::North);
				break;
			default :
				m_terminal -> setOrientation(Qet::North);
				break;
		}
		placeParts();
		return true;
	}
	return (ESEventInterface::keyPressEvent(event));
}
