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
#include "symboltextplacement.h"

#include "QPropertyUndoCommand/qpropertyundocommand.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/elementtextitemgroup.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDomElement>
#include <QFontMetricsF>
#include <QLineF>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QUndoCommand>

namespace {

	/// How the lines of the block line up, for a block placed at @a where
Qt::Alignment linesFor(Qt::Alignment where)
{
	if (where & Qt::AlignLeft)  return Qt::AlignRight;
	if (where & Qt::AlignRight) return Qt::AlignLeft;
	return Qt::AlignHCenter;
}

	/// One line of the block: a text, or a group of texts
struct Line
{
	QObject *object;		///< for its properties
	QGraphicsItem *item;	///< for where it stands
	QPointF old_pos;
	QVariant old_alignment;
		/// For a group, where its texts lay: a new alignment lays them out
		/// anew, and undoing it to AlignJustify lays out nothing
	QList<QPair<DynamicElementTextItem *, QPointF>> old_texts;
};

	/// The drawing of @a element without the leads to its terminals, in its
	/// own coordinates: a straight line from a terminal in its direction is
	/// where the wire goes on, not the body of the symbol. The whole drawing
	/// when nothing else is drawn.
QRectF bodyRect(Element *element)
{
	const QDomElement description = element->location().xml()
			.firstChildElement(QStringLiteral("description"));
	struct Lead { QPointF at; bool vertical; };
	QList<Lead> leads;
	for (QDomElement t = description.firstChildElement(QStringLiteral("terminal"));
		 !t.isNull(); t = t.nextSiblingElement(QStringLiteral("terminal")))
	{
		const QString orientation = t.attribute(QStringLiteral("orientation"));
		leads.append({QPointF(t.attribute(QStringLiteral("x")).toDouble(),
							  t.attribute(QStringLiteral("y")).toDouble()),
					  orientation == QLatin1String("n") || orientation == QLatin1String("s")});
	}
	auto onLead = [&](const QPointF &end, const QPointF &other) {
		for (const Lead &lead : leads)
			if (QLineF(end, lead.at).length() < 0.5
				&& qAbs(lead.vertical ? end.x() - other.x() : end.y() - other.y()) < 0.5)
				return true;
		return false;
	};

	qreal left = 0, top = 0, right = 0, bottom = 0;
	bool any = false;
	auto add = [&](const QPointF &p) {
		left   = any ? qMin(left, p.x())   : p.x();
		right  = any ? qMax(right, p.x())  : p.x();
		top    = any ? qMin(top, p.y())    : p.y();
		bottom = any ? qMax(bottom, p.y()) : p.y();
		any = true;
	};
	auto addSegment = [&](const QPointF &a, const QPointF &b) {
		const bool a_lead = onLead(a, b), b_lead = onLead(b, a);
		if (!a_lead) add(a);
		if (!b_lead) add(b);
	};
	auto real = [](const QDomElement &e, const QString &name) {
		return e.attribute(name).toDouble();
	};
	for (QDomElement e = description.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
	{
		const QString tag = e.tagName();
		if (tag == QLatin1String("line"))
			addSegment(QPointF(real(e, "x1"), real(e, "y1")), QPointF(real(e, "x2"), real(e, "y2")));
		else if (tag == QLatin1String("polygon"))
		{
			QList<QPointF> points;
			for (int i = 1; e.hasAttribute(QStringLiteral("x%1").arg(i)); ++i)
				points << QPointF(real(e, QStringLiteral("x%1").arg(i)), real(e, QStringLiteral("y%1").arg(i)));
			if (points.size() == 1)
				add(points.first());
			for (int i = 1; i < points.size(); ++i)
				addSegment(points[i - 1], points[i]);
			if (points.size() > 2 && e.attribute(QStringLiteral("closed")) != QLatin1String("false"))
				addSegment(points.last(), points.first());
		}
		else if (tag == QLatin1String("rect") || tag == QLatin1String("ellipse") || tag == QLatin1String("arc"))
		{
			add(QPointF(real(e, "x"), real(e, "y")));
			add(QPointF(real(e, "x") + real(e, "width"), real(e, "y") + real(e, "height")));
		}
		else if (tag == QLatin1String("circle"))
		{
			add(QPointF(real(e, "x"), real(e, "y")));
			add(QPointF(real(e, "x") + real(e, "diameter"), real(e, "y") + real(e, "diameter")));
		}
	}
	return any ? QRectF(QPointF(left, top), QPointF(right, bottom)) : element->drawingRect();
}

	/// Where the letters of @a item stand in the folio: from the top of the
	/// capitals of its first line to the baseline of its last, without the
	/// room the font keeps above and below them
QRectF lettersRect(QGraphicsItem *item)
{
	if (auto *group = dynamic_cast<ElementTextItemGroup *>(item))
	{
		QRectF letters;
		for (DynamicElementTextItem *text : group->texts())
			if (text->isVisible())
				letters |= lettersRect(text);
		return letters.isNull() ? item->sceneBoundingRect() : letters;
	}
	if (auto *text = dynamic_cast<DynamicElementTextItem *>(item))
	{
		const QFontMetricsF metrics(text->font());
		const QRectF written = text->writtenRect().adjusted(
					1, 1 + metrics.ascent() - metrics.capHeight(), -1, -1 - metrics.descent());
		return text->mapRectToScene(written);
	}
	return item->sceneBoundingRect();
}

	/// Move @a item so that the top left of its box in the folio is at @a to
void moveTo(QGraphicsItem *item, const QPointF &to)
{
	const QPointF by = to - item->sceneBoundingRect().topLeft();
	QGraphicsItem *parent = item->parentItem();
	const QPointF step = parent ? parent->mapFromScene(by) - parent->mapFromScene(QPointF(0, 0))
								: by;
	item->setPos(item->pos() + step);
}

bool placeOne(Element *element, Qt::Alignment where, QUndoCommand *parent)
{
	const Qt::Alignment lines_alignment = linesFor(where);

		//A text written as it is -- a terminal's number, a marking drawn
		//into the symbol -- belongs where the symbol has it; only the
		//texts telling about the symbol make the block
	QList<Line> lines;
	for (DynamicElementTextItem *text : element->dynamicTextItems())
		if (!text->parentGroup() && text->isVisible()
		    && text->textFrom() != DynamicElementTextItem::UserText)
			lines.append({text, text, text->pos(), text->property("alignment"), {}});
	for (ElementTextItemGroup *group : element->textGroups())
		if (group->isVisible())
		{
			Line line {group, group, group->pos(), group->property("alignment"), {}};
			for (DynamicElementTextItem *text : group->texts())
				line.old_texts.append({text, text->pos()});
			lines.append(line);
		}
	if (lines.isEmpty())
		return false;

		//The lines first take the alignment of the block: a group lays its
		//texts out anew, and later changes of a text keep that side.
	for (const Line &line : lines)
	{
		Qt::Alignment a = line.old_alignment.value<Qt::Alignment>();
		if (qobject_cast<ElementTextItemGroup *>(line.object))
			a = lines_alignment == Qt::AlignHCenter ? Qt::AlignVCenter : lines_alignment;
		else
			a = (a & Qt::AlignVertical_Mask) | lines_alignment;
		line.object->setProperty("alignment", QVariant::fromValue(a));
	}

	QRectF block, letters;
	for (const Line &line : lines)
	{
		block |= line.item->sceneBoundingRect();
		letters |= lettersRect(line.item);
	}

	const QRectF body = element->mapRectToScene(element->drawingRect());
	const qreal gap = SymbolTextPlacement::gap;
	QRectF to = block;
	if (where & Qt::AlignLeft)        to.moveRight(body.left() - gap);
	else if (where & Qt::AlignRight)  to.moveLeft(body.right() + gap);
	else                              to.moveLeft(body.center().x() - block.width() / 2);
		//Beside the symbol, a corner is level with the top or bottom of its
		//body, the leads to its terminals left out: the capitals of the
		//first line on its top, the baseline of the last on its bottom.
		//Above and below it, the block stands clear of the drawing.
	const bool beside = where & (Qt::AlignLeft | Qt::AlignRight);
	const QRectF core = element->mapRectToScene(bodyRect(element));
	if (where & Qt::AlignTop)         beside ? to.moveTop(core.top() - (letters.top() - block.top()))
											 : to.moveBottom(body.top() - gap);
	else if (where & Qt::AlignBottom) beside ? to.moveBottom(core.bottom() + (block.bottom() - letters.bottom()))
											 : to.moveTop(body.bottom() + gap);
	else                              to.moveTop(body.center().y() - block.height() / 2);

	for (const Line &line : lines)
	{
		const QRectF box = line.item->sceneBoundingRect();
		const qreal y = to.top() + box.top() - block.top();
		const qreal x = lines_alignment == Qt::AlignRight ? to.right() - box.width()
					  : lines_alignment == Qt::AlignLeft  ? to.left()
					  : to.center().x() - box.width() / 2;
		moveTo(line.item, QPointF(x, y));

		const QVariant alignment = line.object->property("alignment");
		if (alignment != line.old_alignment)
			new QPropertyUndoCommand(line.object, "alignment", line.old_alignment, alignment, parent);
		if (line.item->pos() != line.old_pos)
			new QPropertyUndoCommand(line.object, "pos", line.old_pos, line.item->pos(), parent);
			//The group's texts too: undoing its alignment to AlignJustify
			//would leave them where the new alignment put them
		for (const auto &text : line.old_texts)
			if (text.first->pos() != text.second)
				new QPropertyUndoCommand(text.first, "pos", text.second, text.first->pos(), parent);
	}
	return true;
}

} // namespace

QUndoCommand *SymbolTextPlacement::place(const QList<Element *> &elements, Qt::Alignment where)
{
	auto *undo = new QUndoCommand(
				QCoreApplication::translate("SymbolTextPlacement", "Place symbol texts"));
	const bool any = placeInto(elements, where, undo);
	if (!any || !undo->childCount()) {
		delete undo;
		return nullptr;
	}
	return undo;
}

bool SymbolTextPlacement::placeInto(const QList<Element *> &elements,
									Qt::Alignment where, QUndoCommand *parent)
{
	bool any = false;
	for (Element *element : elements)
		any |= placeOne(element, where, parent);
	return any;
}

QIcon SymbolTextPlacement::icon(Qt::Alignment where)
{
	const Qt::Alignment lines = linesFor(where);
	const QPalette palette = QApplication::palette();
	QIcon icon;
	for (int size : {16, 22, 24, 32, 48})
	{
		QPixmap pixmap(size, size);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.scale(size / 24.0, size / 24.0);

			//The symbol, taller than the two lines, so that a corner beside
			//it (level with its top or bottom) differs from halfway up
		painter.setPen(Qt::NoPen);
		painter.setBrush(palette.color(QPalette::Mid));
		painter.drawRect(QRectF(8, 6.8, 8, 10.4));

			//Two lines of text, a long one over a short one
		const bool beside = where & (Qt::AlignLeft | Qt::AlignRight);
		const qreal right = (where & Qt::AlignLeft) ? 6.8 : (where & Qt::AlignRight) ? 24 : 19;
		const qreal left = (where & Qt::AlignLeft) ? 0 : (where & Qt::AlignRight) ? 17.2 : 5;
		const qreal top = (where & Qt::AlignTop)    ? (beside ? 6.8 : 0)
						: (where & Qt::AlignBottom) ? (beside ? 10.4 : 17.2)
						: 8.6;
		painter.setBrush(palette.color(QPalette::WindowText));
		for (int i = 0; i < 2; ++i)
		{
			const qreal width = i == 0 ? right - left : (right - left) * 0.6;
			const qreal x = lines == Qt::AlignRight ? right - width
						  : lines == Qt::AlignLeft  ? left
						  : (left + right - width) / 2;
			painter.drawRect(QRectF(x, top + i * 3.8, width, 3));
		}
		painter.end();
		icon.addPixmap(pixmap);
	}
	return icon;
}
