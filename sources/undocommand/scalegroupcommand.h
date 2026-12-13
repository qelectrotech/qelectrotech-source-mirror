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
#ifndef SCALEGROUPCOMMAND_H
#define SCALEGROUPCOMMAND_H

#include <QList>
#include <QPointF>
#include <QUndoCommand>

#include <functional>

class Diagram;
class QGraphicsItem;

/**
	@brief The ScaleGroupCommand class
	Scales a group of items on a folio by one factor around the top left
	corner of the group, snapped to the grid:
	- pictures take the factor in their size, around their own pivot;
	- shapes take it in their points and radii, so that they are saved
	  as QElectroTech 0.100 writes them (no <transform>), unless they
	  were turned or skewed before, then in their scale like a picture;
	- free texts take it in their font size and width;
	- a symbol without terminals (a panel layout) takes it in its own
	  scale, Element::setSymbolScale();
	- other symbols, dimensions and structure boxes keep their size: only
	  their place follows the factor, symbols back on the grid, so their
	  terminals stay on it and the wires stay straight.
	No item gets anything an earlier version would not read.
*/
class ScaleGroupCommand : public QUndoCommand
{
	public:
		ScaleGroupCommand(const QList<QGraphicsItem *> &items, qreal factor,
				  Diagram *diagram = nullptr, QUndoCommand *parent = nullptr);
		void undo() override;
		void redo() override;
		bool isValid() const {return !m_steps.isEmpty();}

			/// the point @a p scaled by @a factor around @a origin
		static QPointF scaled(const QPointF &p, const QPointF &origin, qreal factor);
			/// can the selection of @a diagram be scaled as a group?
		static bool canScale(Diagram *diagram);
			/// the setting that shows the command, off unless turned on
		static bool enabledInSettings();
		static const char settings_key[];

	private:
		struct Step {
			std::function<void()> undo;
			std::function<void()> redo;
		};
		QList<Step> m_steps;
		Diagram *m_diagram = nullptr;
};

#endif // SCALEGROUPCOMMAND_H
