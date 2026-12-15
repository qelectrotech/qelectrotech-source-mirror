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
#ifndef PANELFOOTPRINT_H
#define PANELFOOTPRINT_H

#include "../diagramcontext.h"

#include <QMap>
#include <QPointer>
#include <QTransform>

class Element;
class QDomElement;
class QUndoCommand;

namespace PanelFootprint
{
	using Changes = QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>>;

	bool enabled();
	void setEnabled(bool enabled);
	bool relevant(const DiagramContext &before, const DiagramContext &after);
	QTransform sizeTransform(const DiagramContext &info);
	void bind(Element *view, Element *source);
	void describeArticle(QDomElement definition, const DiagramContext &article);
	QList<Element *> numberingViews(Element *source);
	void followNumber(Element *source, const QList<Element *> &views, QUndoCommand *parent);
	/// Extend one undo step with the edits to the other representations.
	bool prepare(Changes &changes, QUndoCommand *parent);
}
#endif
