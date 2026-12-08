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
#include "designationside.h"

#include "../qet.h"
#include "../qetgraphicsitem/dynamicelementtextitem.h"
#include "../diagram.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/elementtextitemgroup.h"
#include "../qetproject.h"
#include "../qetgraphicsitem/terminal.h"
#include "../shownkinds.h"
#include "../symboltextplacement.h"

namespace {
		/// The line @p element is on when one of its designations stands
		/// on the wrong side; an empty designation counts when
		/// @p empty_too, by the box it has before it is written
	DesignationSide::Line wrongSide(const Element *element, bool empty_too)
	{
		using DesignationSide::Line;
		const Line line = DesignationSide::lineOf(element);
		if (line == Line::None) return Line::None;
		const QRectF body = element->mapRectToScene(element->drawingRect());
		const QPointF middle = body.center();
		const auto texts = DesignationSide::designationTexts(element);
		for (const DynamicElementTextItem *text : texts) {
			const bool empty = text->toPlainText().trimmed().isEmpty();
			if (empty && !empty_too) continue;
			const QRectF at = text->mapRectToScene(
						empty ? text->boundingRect() : text->writtenRect());
				//Level with the body: one above or below a vertical
				//symbol (beside a horizontal one) is not on its right
			const bool level = line == Line::Vertical
					? at.bottom() > body.top() && at.top() < body.bottom()
					: at.right() > body.left() && at.left() < body.right();
			if (level && (line == Line::Vertical ? at.left() > middle.x()
												 : at.top() > middle.y()))
				return line;
		}
		return Line::None;
	}
}

DesignationSide::Line DesignationSide::lineOf(const Element *element)
{
	if (!element) return Line::None;
	bool north_south = false, east_west = false;
	for (const Terminal *terminal : element->terminals()) {
		if (Qet::isHorizontal(terminal->orientation()))
			east_west = true;
		else
			north_south = true;
	}
	if (north_south == east_west) return Line::None;
	return north_south ? Line::Vertical : Line::Horizontal;
}

QList<DynamicElementTextItem *> DesignationSide::designationTexts(
		const Element *element)
{
	QList<DynamicElementTextItem *> found;
	if (!element || (element->linkType() & Element::AllReport))
		return found;
	QList<DynamicElementTextItem *> texts = element->dynamicTextItems();
	for (const ElementTextItemGroup *group : element->textGroups())
		texts << group->texts();
	for (DynamicElementTextItem *text : texts) {
		if (!ShownKinds::wantsVisible(text))
			continue;
		bool designation = false;
		if (text->textFrom() == DynamicElementTextItem::ElementInfo) {
			designation = text->infoName() == QLatin1String("label");
		}
		else if (text->textFrom() == DynamicElementTextItem::CompositeText) {
			const QString composite = text->compositeText();
			designation = composite.contains(QLatin1String("%{label}"))
					|| composite.contains(QLatin1String("%{structure_id}"))
					|| composite.contains(
						QLatin1String("%{structure_id_full}"));
		}
		if (designation) found << text;
	}
	return found;
}

DesignationSide::Line DesignationSide::misplaced(const Element *element)
{
	return wrongSide(element, false);
}

bool DesignationSide::moveToSide(Element *element, QUndoCommand *parent)
{
	const Line line = wrongSide(element, true);
	if (line == Line::None) return false;
		//Place symbol texts moves the texts it sees: a designation hidden
		//by View > Show would stay, and the others go without it
	for (const DynamicElementTextItem *text : designationTexts(element))
		if (!text->isVisible()) return false;
	const Qt::Alignment where = line == Line::Vertical
			? Qt::AlignLeft | Qt::AlignVCenter
			: Qt::AlignTop | Qt::AlignHCenter;
	return SymbolTextPlacement::placeInto({element}, where, parent);
}

bool DesignationSide::onPlacing(Element *element, QUndoCommand *parent)
{
	if (!element || !element->diagram() || !element->diagram()->project()
		|| !element->diagram()->project()->designationLeftOrAbove())
		return false;
	return moveToSide(element, parent);
}
