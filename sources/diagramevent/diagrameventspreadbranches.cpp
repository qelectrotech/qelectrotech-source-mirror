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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "diagrameventspreadbranches.h"

#include <diagram.h>
#include <factory/elementpicturefactory.h>
#include <qetapp.h>
#include <qetdiagrameditor.h>
#include <qetgraphicsitem/element.h>

#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QKeyEvent>
#include <QPainter>
#include <QPicture>
#include <QStatusBar>
#include <QTimer>
#include <QUndoStack>

/**
	What is seen of the tool: the line being drawn and, pale, the branches
	in their new places.
*/
class SpreadPreview : public QGraphicsItem
{
	public:
		SpreadPreview(const SelectionBranches &branches, const QRectF &sheet) :
			m_sheet(sheet)
		{
			for (int i = 0 ; i < branches.count() ; ++i)
			{
				Ghost ghost;
				ghost.rect = branches.footprint(i);
				for (QGraphicsObject *item : branches.items(i))
				{
					auto *element = qgraphicsitem_cast<Element *>(item);
					if (!element)
						continue;
					QPicture picture, low;
					ElementPictureFactory::instance()->getPictures(element->location(), picture, low);
					ghost.symbols << qMakePair(element->sceneTransform(), picture);
				}
				m_ghosts << ghost;
			}
			setZValue(1000000);
			setAcceptedMouseButtons(Qt::NoButton);
		}

			/// @a blocked : the branches would cover something there
		void set(const QLineF &line, const QList<qreal> &offsets, bool blocked)
		{
			m_line = line;
			m_offsets = offsets;
			m_blocked = blocked;
			QGraphicsItem::update();
		}

		QRectF boundingRect() const override { return m_sheet; }

		void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
		{
			const QColor color = m_offsets.isEmpty() || m_blocked ? QColor(200, 30, 30) : QColor(30, 110, 200);
			for (int i = 0 ; i < m_offsets.size() ; ++i)
			{
				const Ghost &ghost = m_ghosts.at(i);
				painter->save();
				painter->translate(m_offsets.at(i), 0);
				QColor fill = color;
				fill.setAlpha(35);
				painter->fillRect(ghost.rect, fill);
				painter->setOpacity(0.45);
				for (const auto &symbol : ghost.symbols)
				{
					painter->save();
					painter->setTransform(symbol.first, true);
						//As Element::paint() does: a dark theme would give
						//the picture a light default pen
					painter->setPen(QPen());
					painter->setBrush(QBrush());
					painter->drawPicture(0, 0, symbol.second);
					painter->restore();
				}
				painter->restore();
			}

			if (m_line.isNull())
				return;
			QPen pen(color, 2);
			pen.setCosmetic(true);
			painter->setPen(pen);
			painter->drawLine(m_line);
			pen.setStyle(Qt::DashLine);
			pen.setWidth(1);
			painter->setPen(pen);
			for (qreal x : {m_line.x1(), m_line.x2()})
				painter->drawLine(QLineF(x, m_sheet.top(), x, m_sheet.bottom()));
		}

	private:
		struct Ghost {
			QRectF rect;
			QList<QPair<QTransform, QPicture>> symbols;
		};
		QRectF m_sheet;
		QList<Ghost> m_ghosts;
		QList<qreal> m_offsets;
		QLineF m_line;
		bool m_blocked = false;
};

/**
	@brief DiagramEventSpreadBranches::DiagramEventSpreadBranches
	@param diagram : the sheet
	@param branches : the branches to spread, at least two
*/
DiagramEventSpreadBranches::DiagramEventSpreadBranches(Diagram *diagram,
													   const SelectionBranches &branches) :
	DiagramEventInterface(diagram),
	m_branches(branches)
{
	m_running = true;
	for (int i = 0 ; i < m_branches.count() ; ++i)
		for (QGraphicsObject *item : m_branches.items(i))
			m_selection << item;

	m_preview = new SpreadPreview(m_branches, m_diagram->border_and_titleblock.insideBorderRect());
	m_diagram->addItem(m_preview);

		//Undoing, or anything else that changes the sheet meanwhile, makes
		//what was read off the selection worthless
	connect(&m_diagram->undoStack(), &QUndoStack::indexChanged,
			this, [this]() { leave(QString()); });

		//setEventInterface() calls init() only when it replaces a tool
	init();
		//Once the menu is closed and a replaced tool gone: both clear the
		//status bar
	QTimer::singleShot(0, this, [this]() { update(m_start.x()); });
}

DiagramEventSpreadBranches::~DiagramEventSpreadBranches()
{
	if (m_diagram)
	{
		if (m_preview)
			m_diagram->removeItem(m_preview);
		for (QGraphicsView *view : m_diagram->views()) {
			view->setContextMenuPolicy(Qt::DefaultContextMenu);
			view->viewport()->unsetCursor();
		}
		delete m_preview;
	}
	showMessage(QString());
}

void DiagramEventSpreadBranches::init()
{
	if (!m_diagram)
		return;
	for (QGraphicsView *view : m_diagram->views()) {
		view->setContextMenuPolicy(Qt::NoContextMenu);
		view->viewport()->setCursor(Qt::CrossCursor);
	}
	update(m_start.x());
}

/**
	@return true if the mouse, now at @a x, has been drawn far enough from
	where it went down to mean a line and not a click
*/
bool DiagramEventSpreadBranches::isLine(qreal x) const
{
	return m_pressed && qAbs(x - m_start.x()) >= Diagram::xGrid;
}

/**
	@return the x of @a scene_pos, kept on the sheet
*/
qreal DiagramEventSpreadBranches::boundedX(const QPointF &scene_pos) const
{
	const QRectF sheet = m_diagram->border_and_titleblock.insideBorderRect();
	return qBound(sheet.left(), scene_pos.x(), sheet.right());
}

/**
	@brief DiagramEventSpreadBranches::update
	Work out and show where the branches go with the mouse at @a x
*/
void DiagramEventSpreadBranches::update(qreal x)
{
	if (!m_diagram)
		return;
	const bool line = isLine(x);
	const QRectF sheet = m_diagram->border_and_titleblock.insideBorderRect();
	m_offsets = line ? m_branches.spread(m_start.x(), x, false)
					 : m_branches.spread(sheet.left(), sheet.right(), true);
	const bool tangled = !m_offsets.isEmpty() && m_branches.tangles(m_offsets);
	m_blocked = tangled || (!m_offsets.isEmpty() && m_branches.covers(m_offsets));
	m_preview->set(line ? QLineF(m_start, QPointF(x, m_start.y())) : QLineF(), m_offsets, m_blocked);

	if (tangled)
		showMessage(tr("These branches are wired to each other or to other symbols across the sheet: "
					   "spreading them would pull the wires apart; Esc: cancel"));
	else if (m_blocked)
		showMessage(line ? tr("Along this line the branches would cover other symbols, texts or wires: draw another one; Esc: cancel")
						 : tr("Over the whole sheet the branches would cover other symbols, texts or wires: "
							  "hold and drag a line where they fit instead; Esc: cancel"));
	else if (m_offsets.isEmpty())
		showMessage(line ? tr("The branches do not fit along this line: draw a longer one; Esc: cancel")
						 : tr("The branches do not fit on this sheet side by side; Esc: cancel"));
	else if (line)
		showMessage(tr("Release: spread the %n branches along this line; Esc: cancel",
					   "", m_branches.count()));
	else
		showMessage(tr("Hold and drag a horizontal line: spread the %n branches along it; "
					   "single click or Enter: over the whole sheet; Esc: cancel",
					   "", m_branches.count()));
}

/**
	@brief DiagramEventSpreadBranches::apply
	Move the branches to the places shown, if there are any. The tool is
	gone afterwards.
*/
void DiagramEventSpreadBranches::apply()
{
	if (!m_diagram || m_diagram->isReadOnly() || m_offsets.isEmpty() || m_blocked)
		return;
	QUndoCommand *command = m_branches.spreadCommand(m_offsets);
	QString message = command ? tr("%n branches spread evenly", "", m_branches.count())
							  : tr("The branches are already spread evenly");
	if (m_branches.lockedCount())
		message += QLatin1Char(' ') + tr("(%n locked left in place)", "", m_branches.lockedCount());
	if (command)
	{
		disconnect(&m_diagram->undoStack(), nullptr, this, nullptr);
		m_diagram->undoStack().push(command);
	}
	leave(message);
}

/**
	@brief DiagramEventSpreadBranches::leave
	End the tool, with the branches selected as they were before it, and
	say @a message. Nothing may touch a member after this call.
*/
void DiagramEventSpreadBranches::leave(const QString &message)
{
	m_running = false;
	for (const QPointer<QGraphicsObject> &item : std::as_const(m_selection))
		if (item && item->scene() == m_diagram)
			item->setSelected(true);

	QETDiagramEditor *editor = nullptr;
	if (m_diagram && !m_diagram->views().isEmpty())
		editor = QETApp::diagramEditorAncestorOf(m_diagram->views().constFirst());
	if (editor && !message.isEmpty())
		QTimer::singleShot(0, editor, [editor, message]() {
			editor->statusBar()->showMessage(message, 5000);
		});
	emit finish();
}

void DiagramEventSpreadBranches::showMessage(const QString &message) const
{
	if (!m_diagram || m_diagram->views().isEmpty())
		return;
	if (auto *editor = QETApp::diagramEditorAncestorOf(m_diagram->views().constFirst()))
		editor->statusBar()->showMessage(message);
}

void DiagramEventSpreadBranches::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
	if (!m_diagram)
		return;
	if (event->button() == Qt::RightButton)
	{
		event->setAccepted(true);
		leave(QString());
		return;
	}
	if (event->button() != Qt::LeftButton)
		return;
	event->setAccepted(true);
	m_start = QPointF(boundedX(event->scenePos()), event->scenePos().y());
	m_pressed = true;
	update(m_start.x());
}

void DiagramEventSpreadBranches::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
	if (!m_diagram || !m_pressed)
		return;
	update(boundedX(event->scenePos()));
	event->setAccepted(true);
}

void DiagramEventSpreadBranches::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
	if (!m_diagram || event->button() != Qt::LeftButton || !m_pressed)
		return;
	event->setAccepted(true);
	update(boundedX(event->scenePos()));
	m_pressed = false;
	apply();
}

void DiagramEventSpreadBranches::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
	{
		event->setAccepted(true);
		if (!m_pressed)
		{
			update(m_start.x());
			apply();
		}
	}
	else if (event->key() == Qt::Key_Escape)
	{
		event->setAccepted(true);
		leave(QString());
	}
}
