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
#include "eseventmeasure.h"
#include "elementmeasureitem.h"
#include <editor/elementscene.h>
#include <editor/ui/qetelementeditor.h>
#include <qetproject.h>

#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QStatusBar>
#include <QAction>
#include <QLineF>

ESEventMeasure::ESEventMeasure(ElementScene *scene, QAction *action) :
	ESEventInterface(scene),
	m_action(action),
	m_current_measure(nullptr),
	m_in_first_click(true)
{
	m_running = true;
		//One scale for the whole session, the measures already shown too:
		//the project's scale or the symbol's place may have changed since
	m_px_per_mm = projectPxPerMm();
	if (m_scene) {
		for (ElementMeasureItem *item : m_scene->measureItems()) {
			item->setPxPerMm(m_px_per_mm);
		}
	}
	if (m_editor && m_editor->statusBar()) {
		m_editor->statusBar()->showMessage(
			tr("Tape measure: Click to set the first reference point (P1), Esc to exit"));
	}
}

ESEventMeasure::~ESEventMeasure()
{
	if (m_current_measure) {
		if (m_current_measure->scene()) {
			m_current_measure->scene()->removeItem(m_current_measure);
		}
		delete m_current_measure;
		m_current_measure = nullptr;
	}
}

/**
	@brief ESEventMeasure::pxPerMmFor
	@param project : the project the edited symbol belongs to, or nullptr
	@return how many pixels make a millimetre: the project's (10 / M) when
	it is drawn to scale, else the 2 px/mm of a project in pixels, as the
	dimensions on a folio (DimensionItem::pxPerMm())
*/
qreal ESEventMeasure::pxPerMmFor(const QETProject *project)
{
	const qreal px_per_mm = project ? project->paperPxPerMm() : 0;
	return px_per_mm > 0 ? px_per_mm : 2.0;
}

/**
	@brief ESEventMeasure::projectPxPerMm
	@return pxPerMmFor() the project of the symbol being edited
*/
qreal ESEventMeasure::projectPxPerMm() const
{
	return pxPerMmFor(m_editor ? m_editor->location().project() : nullptr);
}

void ESEventMeasure::updateStatusMessage(const QPointF &p1, const QPointF &p2)
{
	if (!m_editor || !m_editor->statusBar()) return;

	QLineF line(p1, p2);
	const qreal px_per_mm = m_px_per_mm;

	QString msg = tr("Tape measure: %1 mm (%2 px at %3 px/mm) | ΔX: %4 mm | ΔY: %5 mm | Angle: %6°")
		.arg(ElementMeasureItem::mmText(line.length() / px_per_mm))
		.arg(QString::number(line.length(), 'f', 0))
		.arg(ElementMeasureItem::numberText(px_per_mm, 'g', 3))
		.arg(ElementMeasureItem::mmText(qAbs(p2.x() - p1.x()) / px_per_mm))
		.arg(ElementMeasureItem::mmText(qAbs(p2.y() - p1.y()) / px_per_mm))
		.arg(ElementMeasureItem::numberText(line.angle(), 'f', 1));

	m_editor->statusBar()->showMessage(msg);
}

bool ESEventMeasure::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
	if (event->button() == Qt::LeftButton) {
		QPointF pos = m_scene->snapToGrid(event->scenePos());

		if (m_in_first_click) {
			m_current_measure = new ElementMeasureItem(pos, pos);
			m_current_measure->setPxPerMm(m_px_per_mm);
			m_scene->addItem(m_current_measure);
			m_in_first_click = false;

			if (m_editor && m_editor->statusBar()) {
				m_editor->statusBar()->showMessage(
					tr("Tape measure: Click to set the second reference point (P2)"));
			}
			return true;
		} else {
			if (m_current_measure) {
				m_current_measure->setP2(pos);
				m_current_measure->setFinished(true);
				updateStatusMessage(m_current_measure->p1(), pos);
				m_current_measure = nullptr;
			}
			m_in_first_click = true;
			return true;
		}
	} else if (event->button() == Qt::RightButton) {
		if (!m_in_first_click && m_current_measure) {
			m_scene->removeItem(m_current_measure);
			delete m_current_measure;
			m_current_measure = nullptr;
			m_in_first_click = true;

			if (m_editor && m_editor->statusBar()) {
				m_editor->statusBar()->showMessage(
					tr("Tape measure: Click to set the first reference point (P1), Esc to exit"));
			}
			return true;
		} else if (m_scene && m_scene->hasMeasureItems()) {
			m_scene->clearMeasureItems();
			if (m_editor && m_editor->statusBar()) {
				m_editor->statusBar()->showMessage(tr("Measurements cleared"));
			}
			return true;
		} else {
			if (m_editor && m_editor->statusBar()) {
				m_editor->statusBar()->clearMessage();
			}
			if (m_action) {
				m_action->setChecked(false);
			}
			m_running = false;
			m_abort = true;
			return true;
		}
	}

	return false;
}

bool ESEventMeasure::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
	updateHelpCross(event->scenePos());

	if (!m_in_first_click && m_current_measure) {
		QPointF pos = m_scene->snapToGrid(event->scenePos());
		m_current_measure->setP2(pos);
		updateStatusMessage(m_current_measure->p1(), pos);
		return true;
	}

	return false;
}

bool ESEventMeasure::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape) {
		if (!m_in_first_click && m_current_measure) {
			m_scene->removeItem(m_current_measure);
			delete m_current_measure;
			m_current_measure = nullptr;
			m_in_first_click = true;

			if (m_editor && m_editor->statusBar()) {
				m_editor->statusBar()->showMessage(
					tr("Tape measure: Click to set the first reference point (P1), Esc to exit"));
			}
			return true;
		} else if (m_scene && m_scene->hasMeasureItems()) {
			m_scene->clearMeasureItems();
			if (m_editor && m_editor->statusBar()) {
				m_editor->statusBar()->showMessage(
					tr("Measurements cleared. Press Esc again to exit"));
			}
			return true;
		} else {
			if (m_editor && m_editor->statusBar()) {
				m_editor->statusBar()->clearMessage();
			}
			if (m_action) {
				m_action->setChecked(false);
			}
			m_running = false;
			m_abort = true;
			return true;
		}
	}

	return false;
}

bool ESEventMeasure::isFinish() const
{
	return !m_running || m_abort;
}
