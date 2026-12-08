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
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"

#include <QtMath>

namespace {
		/// Between the symbol and its designation once moved, in px
	constexpr qreal gap = 4;

		/// The area the designation covers on the folio: the lines written,
		/// or the whole text while nothing is written yet
	QRectF sceneRectOf(const DynamicElementTextItem *text)
	{
		return text->mapRectToScene(text->toPlainText().trimmed().isEmpty()
									? text->boundingRect()
									: text->writtenRect());
	}

	QRectF symbolRectOf(const Element *element)
	{
		return element->mapRectToScene(element->drawingRect());
	}

		/// The alignment of @p text whose anchor is its edge facing the
		/// folio's direction @p toward, centred along the other axis: the
		/// text then grows away from that side when it changes, turned
		/// with its symbol or not
	Qt::Alignment facing(const DynamicElementTextItem *text, const QPointF &toward)
	{
		const QTransform m = text->sceneTransform();
		const QPointF origin = m.map(QPointF(0, 0));
		const QPointF x = m.map(QPointF(1, 0)) - origin;
		const QPointF y = m.map(QPointF(0, 1)) - origin;
		const qreal along_x = QPointF::dotProduct(x, toward);
		const qreal along_y = QPointF::dotProduct(y, toward);
		if (qAbs(along_x) >= qAbs(along_y))
			return (along_x > 0 ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter;
		return (along_y > 0 ? Qt::AlignBottom : Qt::AlignTop) | Qt::AlignHCenter;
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

QList<DynamicElementTextItem *> DesignationSide::designationTexts(const Element *element)
{
	QList<DynamicElementTextItem *> found;
	if (!element || (element->linkType() & Element::AllReport)) return found;
	for (DynamicElementTextItem *text : element->dynamicTextItems()) {
		if (!text->isVisible()) continue;
		bool designation = false;
		if (text->textFrom() == DynamicElementTextItem::ElementInfo)
			designation = text->infoName() == QLatin1String("label");
		else if (text->textFrom() == DynamicElementTextItem::CompositeText) {
			const QString composite = text->compositeText();
			designation = composite.contains(QLatin1String("%{label}"))
					|| composite.contains(QLatin1String("%{structure_id}"))
					|| composite.contains(QLatin1String("%{structure_id_full}"));
		}
		if (designation) found << text;
	}
	return found;
}

bool DesignationSide::misplaced(const Element *element)
{
	const Line line = lineOf(element);
	if (line == Line::None) return false;
	const QPointF middle = symbolRectOf(element).center();
	for (const DynamicElementTextItem *text : designationTexts(element)) {
		if (text->toPlainText().trimmed().isEmpty()) continue;
		const QPointF at = sceneRectOf(text).center();
		if (line == Line::Vertical ? at.x() > middle.x() : at.y() > middle.y())
			return true;
	}
	return false;
}

bool DesignationSide::moveToSide(Element *element)
{
	const Line line = lineOf(element);
	if (line == Line::None) return false;
	const QList<DynamicElementTextItem *> texts = designationTexts(element);
	if (texts.isEmpty()) return false;

	const QRectF symbol = symbolRectOf(element);
	QRectF block;
	bool wrong = false;
	for (const DynamicElementTextItem *text : texts) {
		const QRectF rect = sceneRectOf(text);
		block = block.isNull() ? rect : block.united(rect);
		if (line == Line::Vertical ? rect.center().x() > symbol.center().x()
								   : rect.center().y() > symbol.center().y())
			wrong = true;
	}
	if (!wrong) return false;

		//The texts move together, as they stood: the block's edge facing
		//the symbol a gap away from it, centred along the symbol
	const QPointF toward = line == Line::Vertical ? QPointF(1, 0) : QPointF(0, 1);
	const QPointF delta = line == Line::Vertical
			? QPointF(symbol.left() - gap - block.right(),
					  symbol.center().y() - block.center().y())
			: QPointF(symbol.center().x() - block.center().x(),
					  symbol.top() - gap - block.bottom());
	for (DynamicElementTextItem *text : texts) {
		text->setAlignment(facing(text, toward));
		QGraphicsItem *parent = text->parentItem();
		const QPointF local = parent
				? parent->mapFromScene(delta) - parent->mapFromScene(QPointF(0, 0))
				: delta;
		text->setPos(text->pos() + local);
	}
	return true;
}
