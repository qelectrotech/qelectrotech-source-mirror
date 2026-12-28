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
#include "scalegroupcommand.h"

#include "../diagram.h"
#include "../itemgroups.h"
#include "../qetgraphicsitem/diagramimageitem.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/independenttextitem.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../textanchor.h"
#include "groupitemscommand.h"

#include <QPointer>
#include <QSettings>

const char ScaleGroupCommand::settings_key[] = "diagrameditor/scale_groups";

QPointF ScaleGroupCommand::scaled(const QPointF &p, const QPointF &origin, qreal factor)
{
	return origin + (p - origin) * factor;
}

bool ScaleGroupCommand::enabledInSettings()
{
	return QSettings().value(QString::fromLatin1(settings_key), false).toBool();
}

bool ScaleGroupCommand::canScale(Diagram *diagram)
{
	if (!diagram || diagram->isReadOnly()) return false;
	return !ItemGroups::soleWholeGroup(diagram->selectedItems()).isNull();
}

namespace {
	/// @a p of @a shape, local, moved so that its scene point scales
	QPointF local(const QetShapeItem *shape, const QPointF &p, const QPointF &origin, qreal factor)
	{
		return ScaleGroupCommand::scaled(shape->pos() + p, origin, factor) - shape->pos();
	}
}

ScaleGroupCommand::ScaleGroupCommand(const QList<QGraphicsItem *> &items, qreal factor,
				     Diagram *diagram, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_diagram(diagram)
{
	setText(QObject::tr("Scale the group"));
	if (factor <= 0 || qFuzzyCompare(factor, 1.0)) return;

	QRectF box;
	for (QGraphicsItem *item : items)
		if (GroupItemsCommand::isGroupable(item)) box |= item->sceneBoundingRect();
	if (box.isNull()) return;
	const QPointF origin = Diagram::snapToGrid(box.topLeft());

	for (QGraphicsItem *item : items)
	{
		switch (item->type())
		{
			case Element::Type:
			{
				QPointer<Element> o(static_cast<Element *>(item));
				const QPointF before = item->pos();
				if (o->canBeScaled())
				{
						// no terminal, no wire: a panel layout grows or
						// shrinks with the group, about its hotspot
					const qreal scale_before = o->symbolScale();
					const qreal scale_after = qBound(Element::min_symbol_scale,
						scale_before * factor, Element::max_symbol_scale);
					const QPointF after = scaled(before, origin, factor);
					m_steps << Step{[o, before, scale_before] {
							if (!o) return;
							o->setSymbolScale(scale_before);
							o->QGraphicsItem::setPos(before); },
						[o, after, scale_after] {
							if (!o) return;
							o->setSymbolScale(scale_after);
							o->QGraphicsItem::setPos(after); }};
					break;
				}
					// the symbol keeps its size, its place goes back on the
					// grid: the terminals stay on it, the wires straight
				const QPointF after = Diagram::snapToGrid(scaled(before, origin, factor));
				if (after == before) break;
				m_steps << Step{[o, before] { if (o) o->QGraphicsItem::setPos(before); },
						[o, after] { if (o) o->QGraphicsItem::setPos(after); }};
				break;
			}
			case IndependentTextItem::Type:
			{
				QPointer<IndependentTextItem> t(static_cast<IndependentTextItem *>(item));
				const QPointF pos_before = t->pos();
				const QPointF pos_after = scaled(pos_before, origin, factor);
				const QFont font_before = t->font();
				QFont font_after = font_before;
				if (font_before.pointSizeF() > 0)
					font_after.setPointSizeF(qRound(font_before.pointSizeF() * factor * 10) / 10.0);
				else if (font_before.pixelSize() > 0)
					font_after.setPixelSize(qMax(1, qRound(font_before.pixelSize() * factor)));
				const qreal width_before = t->textWidth();
				const qreal width_after = width_before > 0 ? width_before * factor : width_before;
					// a width fitted to the words does not scale with them:
					// the middle or the right edge of the lines is the point
					// of the group that scales, the text is placed from it
				const Qt::Alignment at = t->lineAlignment() | Qt::AlignTop;
				const bool fitted = t->fitsWidth() && width_before <= 0
						&& !(at & Qt::AlignLeft);
				const QPointF anchor_after = scaled(TextAnchor::pos(t, at), origin, factor);
				m_steps << Step{
					[t, pos_before, font_before, width_before] {
						if (!t) return;
						t->setFont(font_before);
						t->setTextWidth(width_before);
						t->setPos(pos_before);
					},
					[t, pos_after, font_after, width_after, fitted, at, anchor_after] {
						if (!t) return;
						t->setFont(font_after);
						t->setTextWidth(width_after);
						t->setPos(fitted ? TextAnchor::itemPosFor(t, at, anchor_after)
								 : pos_after);
					}};
				break;
			}
			case DiagramImageItem::Type:
			{
					// scaled around its pivot, which stays where it is: the
					// pivot then moves as a point of the group
				QPointer<DiagramImageItem> image(static_cast<DiagramImageItem *>(item));
				const QPointF pivot = image->mapToScene(image->pivot());
				const QPointF pos_before = image->pos();
				const QPointF pos_after = pos_before + scaled(pivot, origin, factor) - pivot;
				const qreal x_before = image->scaleFactorX(), y_before = image->scaleFactorY();
				const qreal x_after = x_before * factor, y_after = y_before * factor;
				m_steps << Step{
					[image, pos_before, x_before, y_before] {
						if (!image) return;
						image->setScaleFactorX(x_before);
						image->setScaleFactorY(y_before);
						image->QGraphicsItem::setPos(pos_before);
					},
					[image, pos_after, x_after, y_after] {
						if (!image) return;
						image->setScaleFactorX(x_after);
						image->setScaleFactorY(y_after);
						image->QGraphicsItem::setPos(pos_after);
					}};
				break;
			}
			case QetShapeItem::Type:
			{
				QPointer<QetShapeItem> s(static_cast<QetShapeItem *>(item));
				if (!s->shapeTransform().isIdentity())
				{
						// turned or skewed before: it already carries a
						// <transform>, its scale takes the factor
					const QPointF pivot = s->mapToScene(s->pivot());
					const QPointF pos_before = s->pos();
					const QPointF pos_after = pos_before + scaled(pivot, origin, factor) - pivot;
					const qreal x_before = s->scaleFactorX(), y_before = s->scaleFactorY();
					m_steps << Step{
						[s, pos_before, x_before, y_before] {
							if (!s) return;
							s->setScaleFactorX(x_before);
							s->setScaleFactorY(y_before);
							s->QGraphicsItem::setPos(pos_before);
						},
						[s, pos_after, x_before, y_before, factor] {
							if (!s) return;
							s->setScaleFactorX(x_before * factor);
							s->setScaleFactorY(y_before * factor);
							s->QGraphicsItem::setPos(pos_after);
						}};
					break;
				}
					// the factor in the points themselves: saved as 0.100
					// saves a shape, read the same by every version
				switch (s->shapeType())
				{
					case QetShapeItem::Line:
					{
						const QLineF before = s->line();
						const QLineF after(local(s, before.p1(), origin, factor),
								   local(s, before.p2(), origin, factor));
						m_steps << Step{[s, before] { if (s) s->setLine(before); },
								[s, after] { if (s) s->setLine(after); }};
						break;
					}
					case QetShapeItem::Rectangle:
					case QetShapeItem::Ellipse:
					{
						const QRectF before = s->rect();
						const QRectF after(local(s, before.topLeft(), origin, factor),
								   local(s, before.bottomRight(), origin, factor));
						const qreal rx = s->XRadius(), ry = s->YRadius();
						m_steps << Step{
							[s, before, rx, ry] {
								if (!s) return;
								s->setRect(before);
								s->setXRadius(rx);
								s->setYRadius(ry);
							},
							[s, after, rx, ry, factor] {
								if (!s) return;
								s->setRect(after);
								s->setXRadius(rx * factor);
								s->setYRadius(ry * factor);
							}};
						break;
					}
					case QetShapeItem::Polygon:
					{
						const QPolygonF before = s->polygon();
						QPolygonF after;
						for (const QPointF &p : before) after << local(s, p, origin, factor);
						m_steps << Step{[s, before] { if (s) s->setPolygon(before); },
								[s, after] { if (s) s->setPolygon(after); }};
						break;
					}
					case QetShapeItem::Path:
					{
						const QVector<QetShapeItem::PathNode> before = s->pathNodes();
						QVector<QetShapeItem::PathNode> after = before;
						for (QetShapeItem::PathNode &n : after) {
							n.anchor = local(s, n.anchor, origin, factor);
							if (n.inHandle) n.inHandle = local(s, *n.inHandle, origin, factor);
							if (n.outHandle) n.outHandle = local(s, *n.outHandle, origin, factor);
						}
						m_steps << Step{[s, before] { if (s) s->setPathNodes(before); },
								[s, after] { if (s) s->setPathNodes(after); }};
						break;
					}
				}
				break;
			}
			default:
			{
					// dimensions, structure boxes: moved with the group
				if (!GroupItemsCommand::isGroupable(item)) break;
				QPointer<QGraphicsObject> o(item->toGraphicsObject());
				if (!o) break;
				const QPointF before = item->pos();
				const QPointF after = scaled(before, origin, factor);
				m_steps << Step{[o, before] { if (o) o->QGraphicsItem::setPos(before); },
						[o, after] { if (o) o->QGraphicsItem::setPos(after); }};
				break;
			}
		}
	}
}

void ScaleGroupCommand::undo()
{
	if (m_diagram) m_diagram->showMe();
	for (int i = int(m_steps.size()) - 1; i >= 0; --i) m_steps.at(i).undo();
	QUndoCommand::undo();
}

void ScaleGroupCommand::redo()
{
	if (m_diagram) m_diagram->showMe();
	for (const Step &step : std::as_const(m_steps)) step.redo();
	QUndoCommand::redo();
}
