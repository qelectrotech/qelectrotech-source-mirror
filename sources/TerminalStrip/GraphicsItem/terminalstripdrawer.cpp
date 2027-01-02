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
#include "terminalstripdrawer.h"
#include "terminalstripdrawerhelpers.h"
#include "realisticterminalstripdrawer.h"
#include "utils/qetsettings.h"

#include <QPainter>
#include <QPolygonF>
#include <QPainterPath>
#include <QFontMetricsF>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <optional>

namespace TerminalStripDrawer {

	//The cells of a cable drawing live with the helpers, so both drawing
	//styles build the same thing and pass it to Helpers::drawCables()
using Helpers::CableCell;

/**
 * @brief TerminalStripDrawer::TerminalStripDrawer
 * @param strip
 * @param pattern
 */
TerminalStripDrawer::TerminalStripDrawer(QSharedPointer<AbstractTerminalStripInterface> strip,
										 QSharedPointer<TerminalStripLayoutPattern> layout) :
	m_strip { strip },
	m_pattern { layout }
{}

void TerminalStripDrawer::setStrip(QSharedPointer<AbstractTerminalStripInterface> strip)
{
	m_strip = strip;
}

namespace {

/*
 * The symbols are described in a box of 20 x 14 units centered on (0,0).
 * The current flow from the top to the bottom, like in the terminal strip.
 * drawTypeSymbol() scale this box to fit the real available area.
 */
constexpr qreal symbol_width{20};
constexpr qreal symbol_height{14};

void drawFuseSymbol(QPainter *painter)
{
	painter->drawLine(QPointF{0, -7}, QPointF{0, 7});
	painter->drawRect(QRectF{-3, -5, 6, 10});
}

void drawSectionalSymbol(QPainter *painter)
{
	painter->drawLine(QPointF{0, -7}, QPointF{0, 7});
	painter->drawLine(QPointF{-4, 2}, QPointF{4, -2});
}

void drawDiodeSymbol(QPainter *painter)
{
	const qreal t{symbol_height / 3};
	const QPointF triangle[3] { {-t, -t}, {t, -t}, {0, t} };
	painter->drawLine(QPointF{0, -7}, QPointF{0, -t});
	painter->drawPolygon(triangle, 3);
	painter->drawLine(QPointF{-t, t}, QPointF{t, t});
	painter->drawLine(QPointF{0, t}, QPointF{0, 7});
}

void drawLedSymbol(QPainter *painter)
{
	drawDiodeSymbol(painter);
	const qreal t{symbol_height / 3};
		//The two rays
	painter->drawLine(QPointF{t + 0.5, -1}, QPointF{t + 3.5, -4});
	painter->drawLine(QPointF{t + 0.5, 2}, QPointF{t + 3.5, -1});
}

void drawGroundSymbol(QPainter *painter)
{
	painter->drawLine(QPointF{0, -7}, QPointF{0, -2});
	painter->drawLine(QPointF{-5, -2}, QPointF{5, -2});
	painter->drawLine(QPointF{-3, 1}, QPointF{3, 1});
	painter->drawLine(QPointF{-1, 4}, QPointF{1, 4});
}

	//Two diodes side by side, wired in anti-parallel between the top and
	//the bottom of the terminal (current flows through the left one from
	//the top to the bottom and through the right one the other way)
void drawAntiParallelDiodesSymbol(QPainter *painter)
{
	painter->drawLine(QPointF{0, -7}, QPointF{0, -5});
	painter->drawLine(QPointF{-5, -5}, QPointF{5, -5});
	painter->drawLine(QPointF{0, 5}, QPointF{0, 7});
	painter->drawLine(QPointF{-5, 5}, QPointF{5, 5});

		//Left diode, anode on top
	const QPointF left_diode[3] { {-8, -3}, {-2, -3}, {-5, 2} };
	painter->drawLine(QPointF{-5, -5}, QPointF{-5, -3});
	painter->drawPolygon(left_diode, 3);
	painter->drawLine(QPointF{-8, 2}, QPointF{-2, 2});
	painter->drawLine(QPointF{-5, 2}, QPointF{-5, 5});

		//Right diode, anode at the bottom
	const QPointF right_diode[3] { {2, 2}, {8, 2}, {5, -3} };
	painter->drawLine(QPointF{5, -5}, QPointF{5, -3});
	painter->drawPolygon(right_diode, 3);
	painter->drawLine(QPointF{2, -3}, QPointF{8, -3});
	painter->drawLine(QPointF{5, 2}, QPointF{5, 5});
}

void drawResistorSymbol(QPainter *painter)
{
	painter->drawLine(QPointF{0, -7}, QPointF{0, -5});
	painter->drawRect(QRectF{-3, -5, 6, 10});
	painter->drawLine(QPointF{0, 5}, QPointF{0, 7});
}

	//A resistor crossed by an oblique line ended by a short bar
void drawVaristorSymbol(QPainter *painter)
{
	drawResistorSymbol(painter);
	painter->drawLine(QPointF{-5, 5}, QPointF{5, -5});
	painter->drawLine(QPointF{5, -5}, QPointF{8, -5});
}

	//A measuring point : the line is interrupted by a small circle
void drawTestSocketSymbol(QPainter *painter)
{
	const qreal r{2.5};
	painter->drawLine(QPointF{0, -7}, QPointF{0, -r});
	painter->drawEllipse(QPointF{0, 0}, r, r);
	painter->drawLine(QPointF{0, r}, QPointF{0, 7});
}

	//Same as the diode, the anode is at the bottom
void drawDiodeReversedSymbol(QPainter *painter)
{
	const qreal t{symbol_height / 3};
	const QPointF triangle[3] { {-t, t}, {t, t}, {0, -t} };
	painter->drawLine(QPointF{0, -7}, QPointF{0, -t});
	painter->drawLine(QPointF{-t, -t}, QPointF{t, -t});
	painter->drawPolygon(triangle, 3);
	painter->drawLine(QPointF{0, t}, QPointF{0, 7});
}

/**
 * @brief drawPeSymbol
 * The symbol of the protective earth: the stem the shield's wire arrives
 * by, ended by the three bars of the earth. Drawn by the strip itself for
 * a shield which comes down onto no terminal of it -- never taken from a
 * collection, so every project and every drawing style shows the same one,
 * even a project which has no PE symbol of its own.
 * The pen must be set, the brush is ignored.
 * @param painter
 * @param height : from the top of the stem, where the wire arrives, down
 * to the lowest bar. Nothing is drawn when it is not positive.
 */
void drawPeSymbol(QPainter *painter, qreal height)
{
	if (!(height > 0)) {
		return;
	}
	const qreal gap{height * 0.18};
	const qreal stem{height - 2 * gap};
	const qreal half{height * 0.62};
	painter->drawLine(QPointF{0, 0}, QPointF{0, stem});
	for (int i = 0 ; i < 3 ; ++i)
	{
		const qreal half_bar{half * (1 - i * 0.3)};
		const qreal bar_y{stem + i * gap};
		painter->drawLine(QPointF{-half_bar, bar_y},
						  QPointF{half_bar, bar_y});
	}
}

/**
 * @brief drawScaled
 * Call @a draw with the painter moved by @a dx and scaled by @a factor.
 * The width of the pen is kept constant.
 */
template<typename Func>
void drawScaled(QPainter *painter, qreal dx, qreal factor, Func draw)
{
	painter->save();
	painter->translate(dx, 0);
	painter->scale(factor, factor);
	auto pen_{painter->pen()};
	pen_.setWidthF(pen_.widthF() / factor);
	painter->setPen(pen_);
	draw(painter);
	painter->restore();
}

/**
 * @brief drawTypeSymbol
 * Draw the symbol of a terminal type in @a box. The symbol is scaled
 * to fit in @a box, so it never overflow on the neighbouring terminal.
 * The painter must have a pen set, the brush is ignored.
 * @param painter
 * @param box : area available for the symbol, in the painter coordinates
 * @param type : type of the terminal, a generic terminal have no symbol
 * @param led : if true a led symbol is drawn. If the terminal have
 * also a type (fuse...), the type symbol and the led are drawn side by side.
 */
void drawTypeSymbol(QPainter *painter, const QRectF &box, ElementData::TerminalType type, bool led)
{
	const bool have_type{type != ElementData::TTGeneric};
	if (!led && !have_type) {
		return;
	}

	const qreal scale_{qMin(box.width() / symbol_width, box.height() / symbol_height)};
	if (scale_ <= 0) {
		return;
	}

	painter->save();
	painter->setBrush(Qt::NoBrush);
	painter->translate(box.center());
	painter->scale(scale_, scale_);
	auto pen_{painter->pen()};
	pen_.setWidthF(pen_.widthF() / scale_);
	painter->setPen(pen_);

	auto draw_type = [type](QPainter *p)
	{
		switch (type)
		{
			case ElementData::TTFuse      : drawFuseSymbol(p); break;
			case ElementData::TTSectional : drawSectionalSymbol(p); break;
			case ElementData::TTDiode     : drawDiodeSymbol(p); break;
			case ElementData::TTGround    : drawGroundSymbol(p); break;
			case ElementData::TTAntiParallelDiodes : drawAntiParallelDiodesSymbol(p); break;
			case ElementData::TTResistor   : drawResistorSymbol(p); break;
			case ElementData::TTVaristor   : drawVaristorSymbol(p); break;
			case ElementData::TTTestSocket : drawTestSocketSymbol(p); break;
			case ElementData::TTDiodeReversed : drawDiodeReversedSymbol(p); break;
			default: break;
		}
	};

	if (led && have_type)
	{
			//Not enough place for two full size symbols, draw them smaller side by side
		drawScaled(painter, -5, 0.7, draw_type);
		drawScaled(painter, 2.5, 0.7, drawLedSymbol);
	}
	else if (led) {
		drawLedSymbol(painter);
	}
	else {
		draw_type(painter);
	}

	painter->restore();
}

/**
 * @brief drawConnections
 * Draw a connection above and, if @a draw_bottom is true, a connection under
 * @a terminal_rect, in the middle of the rect.
 * A connection is a short line, without circle at its end.
 * @param painter
 * @param terminal_rect
 * @param length : the total length of a connection
 * @param draw_top : false when the wire of the terminal is drawn as a stub
 * of its own above the terminal, which takes the place of the connection
 * @param draw_bottom : false if the cable is drawn under the terminal
 */
void drawConnections(QPainter *painter, const QRectF &terminal_rect, qreal length, bool draw_top, bool draw_bottom)
{
	const qreal x{terminal_rect.width() / 2};
	const qreal top{terminal_rect.top()};
	const qreal bottom{terminal_rect.top() + terminal_rect.height()};

	if (draw_top) {
		painter->drawLine(QPointF{x, top}, QPointF{x, top - length});
	}

	if (draw_bottom) {
		painter->drawLine(QPointF{x, bottom}, QPointF{x, bottom + length});
	}
}

/**
	One box at the end of a cable : which terminals the cable has and
	where the box goes. The boxes of a strip are all measured before any
	of them is drawn, so a box reaching into another one can be set
	lower than it instead of being written over it.
*/
struct TargetBox
{
	int first{-1};          ///<First terminal of the cable, in the cells
	QVector<QString> lines; ///<One line per field, empty when there is no box
	bool core_targets{false};
	bool small{false};      ///<All of it written in detailsFont()
	qreal bar_2_y{0};       ///<Cross bar the cable ends on
	qreal end_zone{0};      ///<Where the settings alone would put that bar
	qreal cable_x{0};       ///<Middle of the cable the box hangs on
	qreal min_x{0};         ///<Cross bar the box spans
	qreal max_x{0};
	qreal top{0};           ///<Top of the box, the end of the stub
	qreal width{0};
	qreal height{0};

	qreal bottom() const { return top + height; }

		///True when the two boxes would stand the one over the other, the
		///way two texts written on the same line reach into each other
		///when they are wider than the room between them
	bool reachesInto(const TargetBox &other) const {
		return cable_x - width / 2 < other.cable_x + other.width / 2
			&& cable_x + width / 2 > other.cable_x - other.width / 2
			&& top < other.bottom() && bottom() > other.top;
	}
};

/**
 * @brief boxFont
 * The font of a box naming where a cable goes : the font of the drawing,
 * shrunk only while the lines of the target do not fit the height left
 * for the box. The width never shrinks anything -- a line too long for
 * the cross bar gives a wider box, it never gives a smaller text.
 * @param room : the height left for the box
 * @return the font the lines are written with
 */
QFont boxFont(const QFont &font, const QVector<QString> &lines, qreal room)
{
	QFont box_font{font};
	if (box_font.pixelSize() <= 0 && box_font.pointSizeF() > 0) {
		box_font.setPixelSize(qMax(4, qRound(box_font.pointSizeF() * 96.0 / 72.0)));
	}
	const auto fits_the_height = [&lines, room](const QFont &font_) {
		return QFontMetricsF{font_}.height() * lines.size() + 4 <= room;
	};
	while (!fits_the_height(box_font) && box_font.pixelSize() > 4) {
		box_font.setPixelSize(box_font.pixelSize() - 1);
	}
	return box_font;
}

/**
 * @brief detailsFont
 * The font of the list of the cables under a plan, and of the boxes at the
 * end of the cables with it : smaller than the names of the drawing, so
 * that the plan is about as high with the list as without
 */
QFont detailsFont(const QFont &font)
{
	QFont small{font};
	if (small.pixelSize() <= 0 && small.pointSizeF() > 0) {
		small.setPixelSize(qMax(4, qRound(small.pointSizeF() * 96.0 / 72.0)));
	}
	small.setPixelSize(qMax(4, qRound(small.pixelSize() * 0.65)));
	return small;
}

/**
 * @brief brokenToWidth
 * @return @a lines broken between their words to be at most @a width wide ;
 * a word wider than that is left whole
 */
QStringList brokenToWidth(const QStringList &lines, const QFontMetricsF &metrics,
						  qreal width)
{
	QStringList broken;
	for (const QString &line : lines)
	{
		QString current;
		const auto words = line.simplified().split(QLatin1Char(' '));
		for (const QString &word : words)
		{
			const QString longer = current.isEmpty()
				? word : current + QLatin1Char(' ') + word;
			if (!current.isEmpty() && metrics.horizontalAdvance(longer) > width) {
				broken << current;
				current = word;
			} else {
				current = longer;
			}
		}
		broken << current;
	}
	return broken;
}

/**
 * @brief cableNamesEnd
 * How deep the cables of @a cells reach at least when their names stand
 * past the wires on the same side, which reach @a wires_depth. One depth
 * for all of them, so that their ends stand in a row. 0 when the names
 * do not stand there: nothing in a project which does not use the sides of
 * its terminals. The same for every cell: worked out once for all of them.
 */
qreal cableNamesEnd(const QVector<CableCell> &cells, const QFont &font,
					qreal wires_depth)
{
	if (wires_depth <= 0
		|| std::none_of(cells.cbegin(), cells.cend(), [](const auto &cell) {
				return cell.name_past_wires; })) {
		return 0;
	}
	const QFontMetricsF metrics{font};
	qreal name{0}, shield{0};
	for (const auto &cell : cells) {
		name = qMax(name, metrics.horizontalAdvance(cell.cable));
			//The ellipse of a shield stands between the name and the end
		if (cell.shield || cell.shielded) {
			shield = 18;
		}
	}
	return wires_depth + name + 4 + shield;
}

/**
 * @brief longerCable
 * How much longer than the settings say a cable is drawn to reach
 * @a names_end (cableNamesEnd())
 * @param edge : outward coordinate of the terminals the cable starts at
 */
qreal longerCable(qreal names_end, const TerminalStripLayoutPattern &pattern,
				  qreal edge)
{
	return names_end <= 0 ? 0
		: qMax<qreal>(0, names_end - (edge + pattern.m_cable_wire_length
									  + qMax<qreal>(0, pattern.m_cable_length)));
}

/**
 * @brief targetBoxes
 * Where the boxes naming where the cables go stand, and how big they
 * are. Every box is measured first -- the lines of the target at the
 * font of the drawing, a width of the widest line or of the cross bar
 * the cable ends on, whichever is wider -- and they are then placed
 * from the left to the right : a box which would reach into one
 * already placed is set just low enough to stand clear of it, its stub
 * drawn longer. Two cables of one strip therefore never write their
 * boxes the one over the other, and no text is ever cut down to fit.
 * @return one entry per cable which has something to name at its end
 */
QVector<TargetBox> targetBoxes(const QVector<CableCell> &cells,
							   const TerminalStripLayoutPattern &pattern,
							   const QFont &font,
							   qreal minimum_box_depth = 0)
{
	const qreal names_end{cableNamesEnd(cells, font, minimum_box_depth)};
	QVector<TargetBox> boxes;
	const qreal wire_length{pattern.m_cable_wire_length};
	if (wire_length <= 0) {
		return boxes;
	}
	const qreal cable_length{qMax<qreal>(0, pattern.m_cable_length)};
	const qreal end_length{qMax<qreal>(0, pattern.m_cable_end_length)};
	const qreal stub{qMin<qreal>(6, end_length)};
	if (end_length - stub <= 4) {
		return boxes;
	}
	constexpr qreal box_gap{2};

	auto first{0};
	while (first < cells.size())
	{
		if (cells.at(first).cable.isEmpty()) {
			++first;
			continue;
		}

			//Find the last terminal of the cable, the same groups the
			//drawing makes
		auto last{first};
		while (last + 1 < cells.size() &&
			   cells.at(last + 1).key() == cells.at(first).key()) {
			++last;
		}

		QVector<int> wires, shields;
		qreal max_bottom{cells.at(first).bottom};
		for (auto i = first ; i <= last ; ++i)
		{
			max_bottom = qMax(max_bottom, cells.at(i).bottom);
			if (cells.at(i).shield) {
				shields << i;
			} else {
				wires << i;
			}
		}
			//A cable with only a shield is drawn like a cable with only one wire
		if (wires.isEmpty()) {
			wires = shields;
		}

		const auto &first_wire{cells.at(wires.first())};
		TargetBox box;
		box.first = first;
		box.end_zone = max_bottom + wire_length + cable_length;
		box.bar_2_y = box.end_zone
			+ longerCable(names_end, pattern, max_bottom);
		box.min_x = first_wire.x;
		box.max_x = cells.at(wires.last()).x;
		box.cable_x = (box.min_x + box.max_x) / 2;
		if (QetSettings::stripCableCoreTargetsShown()) {
			QStringList targets;
			for (int i = first; i <= last; ++i) {
				const auto &cell = cells.at(i);
				if (cell.terminal) {
					targets.append(cell.terminal->cableCoreTargets(
						cell.cable, cell.cable_uuid, cell.cable_slot));
				}
			}
			targets.removeDuplicates();
			if (!targets.isEmpty()) {
				box.lines = targets;
				box.core_targets = true;
			}
		}
		if (box.lines.isEmpty() && first_wire.terminal) {
			box.lines = first_wire.terminal->cableTarget(first_wire.cable_uuid);
		}

		box.small = QetSettings::stripCableDetailsShown();
		if (!box.lines.isEmpty())
		{
			const QFontMetricsF metrics{box.small ? detailsFont(font)
				: box.core_targets ? font
				: boxFont(font, box.lines, end_length - stub)};
			box.width = qMax<qreal>(box.max_x - box.min_x, 16);
			for (const QString &line_ : std::as_const(box.lines)) {
				box.width = qMax(box.width, metrics.horizontalAdvance(line_) + 6);
			}
			box.height = metrics.height() * box.lines.size() + 4;
			box.top = box.bar_2_y + stub;
			if (minimum_box_depth > 0) {
				box.top = qMax(box.top, minimum_box_depth + box_gap);
			}
			boxes << box;
		}

		first = last + 1;
	}

		//Place them : a box reaching into one already placed goes just
		//under it, and the boxes set aside settle down again with it
	for (auto i = 0 ; i < boxes.size() ; ++i)
	{
		bool settled{false};
		for (auto guard = 0 ; !settled && guard < boxes.size() + 2 ; ++guard)
		{
			settled = true;
			for (auto j = 0 ; j < i ; ++j)
			{
				if (boxes.at(i).reachesInto(boxes.at(j))
					&& boxes.at(i).top < boxes.at(j).bottom() + box_gap)
				{
					boxes[i].top = boxes.at(j).bottom() + box_gap;
					settled = false;
				}
			}
		}
	}
	return boxes;
}

/**
 * @brief drawCables
 * Draw the cables under the terminals. Consecutive terminals who have the same cable name
 * share the same cable: the wires go down from the terminals and join in the cable.
 * The cable ends together -- a short stub, then a box naming where the cable goes
 * (Installation, Location and Label of the piece it lands on). It does not fan out
 * again after the cable: the wires drawn there suggested each core went its own way
 * towards the target, which said nothing about where that target is.
 * The shield is linked to a dashed ellipse drawn around the cable.
 * @param painter : the pen and the font must be set
 * @param cells : one cell per terminal, in the drawing order
 * @param pattern
 */
void drawCables(QPainter *painter, const QVector<CableCell> &cells,
				const TerminalStripLayoutPattern &pattern, bool above,
				qreal minimum_box_depth)
{
	const qreal names_end{cableNamesEnd(cells, painter->font(),
										minimum_box_depth)};
	const qreal wire_length{pattern.m_cable_wire_length};
	if (wire_length <= 0 || cells.isEmpty()) {
		return;
	}

	const qreal cable_length{qMax<qreal>(0, pattern.m_cable_length)};
	const qreal end_length{qMax<qreal>(0, pattern.m_cable_end_length)};
	const QFontMetricsF font_metrics{painter->font()};
	const qreal text_height{font_metrics.height()};
	const auto y = [above](qreal depth) { return above ? -depth : depth; };
	const auto draw_line = [painter, &y](qreal x1, qreal y1,
									   qreal x2, qreal y2) {
		painter->drawLine(QPointF{x1, y(y1)}, QPointF{x2, y(y2)});
	};

		//Draw a mark (small oblique line) on a wire and the number of the wire next to it.
		//The label reads upwards on both sides, beside the mark. Above the
		//strip its upper end stays at the mark, so longer labels extend
		//towards the terminal. Fit and clip the label to the gap.
	const auto draw_wire_mark = [&](qreal x, qreal mark_y, qreal terminal_bottom, const QString &text)
	{
		draw_line(x - 3, mark_y + 3, x + 3, mark_y - 3);
		if (text.isEmpty()) {
			return;
		}

			//Room left between the mark and the terminal
		const qreal room{mark_y - 4 - (terminal_bottom + 2)};
		if (room <= 0) {
			return;
		}

		QFont text_font{painter->font()};
		if (text_font.pixelSize() <= 0 && text_font.pointSizeF() > 0) {
			text_font.setPixelSize(qMax(4, qRound(text_font.pointSizeF() * 96.0 / 72.0)));
		}
		while (QFontMetricsF{text_font}.horizontalAdvance(text) > room &&
			   text_font.pixelSize() > 4) {
			text_font.setPixelSize(text_font.pixelSize() - 1);
		}

		const QFontMetricsF fitted_metrics{text_font};
		const qreal fitted_width{fitted_metrics.horizontalAdvance(text)};
		const qreal fitted_height{fitted_metrics.height()};
		painter->save();
		painter->setFont(text_font);
			//The clip keeps the text outside the terminal even when a number is
			//so long that the smallest font does not fit it any more
		painter->setClipRect(QRectF{x - 1 - fitted_height,
									above ? y(mark_y - 4) : terminal_bottom + 2,
									fitted_height + 1, room});
		painter->translate(x - 1, y(mark_y - 4));
		painter->rotate(270);
		const QRectF label_rect{above ? -room : 0, -fitted_height,
								above ? room : fitted_width + 2, fitted_height};
		painter->drawText(label_rect,
						  (above ? Qt::AlignRight : Qt::AlignLeft)
							  | Qt::AlignVCenter,
						  text);
		painter->restore();
	};

		//Where every box stands, worked out for the whole strip before
		//any of them is drawn: a box reaching into another one is set
		//lower than it, never written over it
	QHash<int, TargetBox> box_of;
	const auto boxes{targetBoxes(cells, pattern, painter->font(),
								 minimum_box_depth)};
	for (const TargetBox &box_ : boxes) {
		box_of.insert(box_.first, box_);
	}

	auto first{0};
	while (first < cells.size())
	{
		if (cells.at(first).cable.isEmpty()) {
			++first;
			continue;
		}

			//Find the last terminal of the cable
		auto last{first};
		while (last + 1 < cells.size() &&
			   cells.at(last + 1).key() == cells.at(first).key()) {
			++last;
		}

		QVector<CableCell> wires, shields;
		qreal max_bottom{cells.at(first).bottom};
		bool to_pe{false};
		bool shielded{false};
		for (auto i = first ; i <= last ; ++i)
		{
			max_bottom = qMax(max_bottom, cells.at(i).bottom);
			if (cells.at(i).shield) {
				shields << cells.at(i);
			} else {
				wires << cells.at(i);
			}
				//The shield of this cable lands on no terminal at all:
				//it goes to the earth, and the PE symbol is drawn beside
				//the ring
			to_pe = to_pe || cells.at(i).shield_to_pe;
				//And a shield is drawn for this cable, whatever its
				//other end lands on
			shielded = shielded || cells.at(i).shielded;
		}
			//A cable with only a shield is drawn like a cable with only one wire
		const bool only_a_shield{wires.isEmpty()};
		if (wires.isEmpty()) {
			wires = shields;
			shields.clear();
		}
			//The ring goes around a cable whose shield lands on a
			//terminal of this strip, around one which goes to the earth,
			//and around one whose shield lands on a terminal of another
			//strip: the cable is shielded whatever the shield's other
			//end does. A cable which is nothing but its shield keeps
			//being drawn as the one wire it is
		const bool ring{!shields.isEmpty() || (shielded && !only_a_shield)};

		const qreal min_x{wires.first().x};
		const qreal max_x{wires.last().x};
		const qreal cable_x{(min_x + max_x) / 2};
		const qreal bar_1_y{max_bottom + wire_length};
		const qreal longer{longerCable(names_end, pattern, max_bottom)};
		const qreal bar_2_y{bar_1_y + cable_length + longer};

			//Wires between the terminals and the cable
		for (const auto &wire : std::as_const(wires))
		{
			draw_line(wire.x, wire.bottom, wire.x, bar_1_y);
			draw_wire_mark(wire.x, qMax(wire.bottom + 4, bar_1_y - 10), wire.bottom, wire.wire);
		}
		draw_line(min_x, bar_1_y, max_x, bar_1_y);

			//The cable
		draw_line(cable_x, bar_1_y, cable_x, bar_2_y);

			//The bundle stays together at the end: the cross bar, a short
			//stub, and a box naming where the cable goes -- the Installation,
			//Location and Label (BMK) of the piece it lands on, the same
			//three fields the cable list shows. The box spans the cross bar
			//and never shrinks its text down to fit: when its lines are
			//longer than the cross bar, the box is the one which grows. A
			//box standing in the way of another one is set lower instead,
			//its stub drawn longer, so no box is ever written over another.
		draw_line(min_x, bar_2_y, max_x, bar_2_y);
		const qreal stub{qMin<qreal>(6, end_length)};
		const TargetBox box{box_of.value(first)};
		if (box.lines.isEmpty())
		{
			draw_line(cable_x, bar_2_y, cable_x, bar_2_y + stub);
		}
		else
		{
				//The stub goes down to the box, which stands lower than the
				//end zone when another box of this strip was in its way
			draw_line(cable_x, bar_2_y, cable_x, box.top);

				//The font of the drawing, shrunk only while the lines do not
				//fit the height the settings leave for the box
			const QFont box_font{box.small ? detailsFont(painter->font())
				: box.core_targets ? painter->font()
				: boxFont(painter->font(), box.lines, end_length - stub)};
			const QFontMetricsF box_metrics{box_font};
			const QRectF box_rect{cable_x - box.width / 2,
								  above ? y(box.bottom()) : box.top,
								  box.width, box.height};

			painter->save();
			painter->setFont(box_font);
			painter->drawRect(box_rect);
			for (auto i = 0 ; i < box.lines.size() ; ++i)
			{
				painter->drawText(QRectF{box_rect.left() + 3,
										  box_rect.top() + 2 + i * box_metrics.height(),
										  box_rect.width() - 6, box_metrics.height()},
								  Qt::AlignCenter,
								  box.lines.at(i));
			}
			painter->restore();
		}

			//The shield, linked to an ellipse around the cable
		const qreal ellipse_ry{6};
		const qreal ellipse_rx{qMax<qreal>((max_x - min_x) / 2 + 4, 12)};
		const qreal ellipse_y{ring ? qMax(bar_1_y + ellipse_ry, bar_2_y - 12)
								  : bar_2_y};

		if (ring)
		{
			for (const auto &shield : std::as_const(shields))
			{
				draw_line(shield.x, shield.bottom, shield.x, ellipse_y);
				const qreal edge_x{shield.x > cable_x ? cable_x + ellipse_rx : cable_x - ellipse_rx};
				draw_line(shield.x, ellipse_y, edge_x, ellipse_y);
			}

			painter->save();
			auto dashed_pen{painter->pen()};
			dashed_pen.setStyle(Qt::DashLine);
			painter->setPen(dashed_pen);
			painter->drawEllipse(QPointF{cable_x, y(ellipse_y)}, ellipse_rx, ellipse_ry);
			painter->restore();
		}

			//A shield which comes down onto no terminal of the strip
			//leaves the ring for the PE: the symbol of the protective
			//earth, its stem starting at the edge of the ring. Drawn
			//here and never taken from a collection, so every project
			//and every drawing style shows the same one -- and a project
			//without any PE symbol shows it too
		if (to_pe)
		{
			painter->save();
			painter->translate(cable_x + ellipse_rx, y(ellipse_y));
			if (above) {
				painter->scale(1, -1);
			}
			drawPeSymbol(painter, qMin<qreal>(10, cable_length * 0.4));
			painter->restore();
		}

			//Name of the cable, at the left of the cable, above the ellipse,
			//and past the writing of the wires when they share this edge
		const qreal name_width{font_metrics.horizontalAdvance(cells.at(first).cable)};
		const qreal name_top{cells.at(first).name_past_wires
							 ? qMax(bar_1_y, minimum_box_depth) : bar_1_y};
		const qreal name_bottom{ring ? ellipse_y - ellipse_ry : bar_2_y};
		painter->save();
		painter->translate(cable_x - 2, y((name_top + name_bottom) / 2)
						   + name_width / 2);
		painter->rotate(270);
		painter->drawText(QRectF{0, -text_height,
								name_width + 2, text_height},
						  Qt::AlignLeft | Qt::AlignVCenter,
						  cells.at(first).cable);
		painter->restore();

		first = last + 1;
	}
}

/*
 * The wires which end at the strip, drawn above it.
 */

	///Room between the strip and what stands at the foot of its stub,
	///and between one line of writing and the next
constexpr qreal wire_text_gap{3.0};

	///What a line of writing takes along the stub: its length, plus the
	///two units the rectangle it is written in sticks out on each end
qreal textRoom(const QString &text, const QFont &font)
{
	if (text.isEmpty()) {
		return 0;
	}
	return QFontMetricsF(font).horizontalAdvance(text) + 2;
}

	///The room @p index has across its stub: the distance to the closest
	///other stub of the strip, or nothing when it stands alone. The
	///writing is turned along the stub, so its height reaches across it
	///and must not run into the writing of the stub next to it -- the
	///terminals of a strip stand close together, and a twin sleeve puts
	///two stubs in one of them.
qreal roomAcross(const QVector<Helpers::WireCell> &cells, int index)
{
	qreal room{0};
	for (int i = 0 ; i < cells.size() ; ++i)
	{
		if (i == index || cells.at(i).below != cells.at(index).below) {
			continue;
		}
		const qreal distance{qAbs(cells.at(i).x - cells.at(index).x)};
		room = room > 0 ? qMin(room, distance) : distance;
	}
	return room;
}

	///The font the stub @p index writes with: the font of the drawing,
	///shrunk until a line of it is not taller than the room across the
	///stub -- the same rule the strip fits its own terminal text into
	///the width of a terminal (fitTextToCell()), so that the writing of
	///one stub never runs into the writing of the next.
QFont fittedFont(const QFont &font, qreal room)
{
	QFont fitted{font};
	if (room <= 0) {
		return fitted;
	}
	if (fitted.pixelSize() <= 0 && fitted.pointSizeF() > 0) {
		fitted.setPixelSize(qMax(4, qRound(fitted.pointSizeF() * 96.0 / 72.0)));
	}
	const qreal max_height{qMax<qreal>(4, room - 2)};
	while (QFontMetricsF{fitted}.height() > max_height
		   && fitted.pixelSize() > 4) {
		fitted.setPixelSize(fitted.pixelSize() - 1);
	}
	return fitted;
}

	///The font of every stub of the strip, in the order of @p cells
QVector<QFont> fittedFonts(const QVector<Helpers::WireCell> &cells,
						   const QFont &font)
{
	QVector<QFont> fonts;
	fonts.reserve(cells.size());
	for (int i = 0 ; i < cells.size() ; ++i) {
		fonts << fittedFont(font, roomAcross(cells, i));
	}
	return fonts;
}

	///The longest writing of its kind among the wires of the strip, each
	///measured in the font its own stub fits: what decides how long the
	///stubs are, so that all the targets end up at the same height
struct WireRooms
{
	qreal definition{0};
	qreal target{0};
};

WireRooms commonRooms(const QVector<Helpers::WireCell> &cells,
					  const QVector<QFont> &fonts)
{
	WireRooms rooms;
	for (int i = 0 ; i < cells.size() ; ++i)
	{
		rooms.definition = qMax(rooms.definition, textRoom(
			cells.at(i).definition.join(QLatin1Char(' ')), fonts.at(i)));
		rooms.target = qMax(rooms.target, textRoom(cells.at(i).target,
							    fonts.at(i)));
	}
	return rooms;
}

	///The stub every wire of the strip gets: as long as the stub of a
	///cable, plus the room the longest writing among them needs. One
	///size for the whole strip, so that all the targets stand at the
	///same height. The writing is added to the length of the stub, it
	///never eats into it: the stroke keeps the length a cable gets and
	///is only broken where something is written on it.
qreal commonWireStub(const QVector<Helpers::WireCell> &cells,
					 const TerminalStripLayoutPattern &pattern,
					 const WireRooms &rooms)
{
	const qreal base{pattern.m_cable_wire_length};
	if (base <= 0 || cells.isEmpty()) {
		return 0;
	}
	qreal extra{0};
	if (rooms.definition > 0) {
		extra += 2 * wire_text_gap + rooms.definition;
	}
	if (rooms.target > 0) {
		extra += wire_text_gap + rooms.target;
	}
	return base + extra;
}

/**
 * @brief drawWires
 * One stub per wire which ends at the strip, going up from it the way
 * its cables go down: what the wire is made of at the foot of the stub,
 * where it lands at its top, both written along the stub and leaving it
 * drawn in the pieces the writing leaves. The text reads from the strip
 * up, the way the cable's own writing does.
 * @param painter
 * @param cells : the wires which end at the strip, worked out by the
 * style which draws them
 * @param pattern : the layout of the strip
 */
void drawWires(QPainter *painter, const QVector<Helpers::WireCell> &cells,
			   const TerminalStripLayoutPattern &pattern)
{
	const QVector<QFont> fonts{fittedFonts(cells, pattern.font())};
	const WireRooms rooms{commonRooms(cells, fonts)};
	const qreal stub{commonWireStub(cells, pattern, rooms)};
	if (stub <= 0) {
		return;
	}
		//Half of a cable's stub stands on the strip before anything is
		//written on it: the beginning of the stroke is a stroke too
	const qreal foot{pattern.m_cable_wire_length / 2};

		//Every target stands at the same height above the highest of		//the terminals the wires end at
	qreal top_edge{0};
		//and the targets of the wires leaving at the bottom edge at the
		//same depth under the lowest of them (issue #2136)
	qreal bottom_edge{0};
	bool any_below{false};
	for (const Helpers::WireCell &cell : cells) {
		if (cell.below) {
			bottom_edge = any_below ? qMax(bottom_edge, cell.top) : cell.top;
			any_below = true;
		} else {
			top_edge = qMax(top_edge, cell.top);
		}
	}
	const qreal y_top{top_edge - stub};
	const qreal y_bottom{bottom_edge + stub};

	painter->save();
	for (int i = 0 ; i < cells.size() ; ++i)
	{
		const Helpers::WireCell &cell{cells.at(i)};
		const QFont font{fonts.at(i)};
		painter->setFont(font);
		const qreal text_height{QFontMetricsF(font).height()};

		const QString definition{cell.definition.join(QLatin1Char(' '))};
		const qreal def_room{textRoom(definition, font)};
		const qreal def_zone{definition.isEmpty() ? 0
			: 2 * wire_text_gap + def_room};
			//One line for every stroke of the strip to stop at, taken
			//from the longest target among them: the strokes all come
			//out the same length, whatever their own target says
		const qreal tgt_zone{rooms.target > 0
			? wire_text_gap + rooms.target : 0};

		if (cell.below)
		{
				//The same stub, going down from the bottom edge: the
				//writing reads from the strip down
			if (def_zone > 0)
			{
				painter->drawLine(QPointF{cell.x, cell.top},
								  QPointF{cell.x, cell.top + foot});
				painter->drawLine(QPointF{cell.x, cell.top + foot + def_zone},
								  QPointF{cell.x, y_bottom - tgt_zone});
			}
			else
			{
				painter->drawLine(QPointF{cell.x, cell.top},
								  QPointF{cell.x, y_bottom - tgt_zone});
			}
			const auto write_down = [&](const QString &text, qreal near) {
				if (text.isEmpty()) {
					return;
				}
				painter->save();
				painter->translate(cell.x, near);
				painter->rotate(90);
				painter->drawText(QRectF{0, -text_height / 2,
										 textRoom(text, font),
										 text_height},
								  Qt::AlignLeft | Qt::AlignVCenter,
								  text);
				painter->restore();
			};
			write_down(definition, cell.top + foot + wire_text_gap);
			write_down(cell.target, y_bottom - rooms.target);
			continue;
		}

			//The stroke itself: the foot of it stands on the strip, the
			//rest runs up to where the writing at the top begins. What
			//is written in between is what breaks it.
		if (def_zone > 0)
		{
			painter->drawLine(QPointF{cell.x, cell.top},
							  QPointF{cell.x, cell.top - foot});
			painter->drawLine(QPointF{cell.x, cell.top - foot - def_zone},
							  QPointF{cell.x, y_top + tgt_zone});
		}
		else
		{
			painter->drawLine(QPointF{cell.x, cell.top},
							  QPointF{cell.x, y_top + tgt_zone});
		}

			//Written along the stub, centred on it, reading from the
			//strip up like the cable's own writing does
		const auto write = [&](const QString &text, qreal bottom) {
			if (text.isEmpty()) {
				return;
			}
			painter->save();
			painter->translate(cell.x, bottom);
			painter->rotate(270);
			painter->drawText(QRectF{0, -text_height / 2,
									 textRoom(text, font),
									 text_height},
							  Qt::AlignLeft | Qt::AlignVCenter,
							  text);
			painter->restore();
		};
			//What the wire is made of, with air on both sides so that
			//neither the foot of the stroke nor the rest of it runs
			//into it
		write(definition, cell.top - foot - wire_text_gap);
			//Where it lands, its foot on the line every target of the
			//strip stands on: the targets are as long as they are, but
			//they all begin at the same height and the strokes under
			//them are all the same length
		write(cell.target, y_top + rooms.target);
	}
	painter->restore();
}

/**
 * @brief wiresTop
 * @param cells : the wires which end at the strip
 * @param pattern : the layout of the strip
 * @return the y of the highest point those wires reach, in the strip's
 * own coordinates -- negative when they stand above the top of the
 * drawing, which is the room the drawing has to reserve for them
 */
qreal wiresTop(const QVector<Helpers::WireCell> &cells,
			   const TerminalStripLayoutPattern &pattern)
{
	const QVector<QFont> fonts{fittedFonts(cells, pattern.font())};
	const WireRooms rooms{commonRooms(cells, fonts)};
	const qreal stub{commonWireStub(cells, pattern, rooms)};
	if (stub <= 0) {
		return 0;
	}
	qreal top_edge{0};
	bool any_above{false};
	for (const Helpers::WireCell &cell : cells) {
		if (!cell.below) {
			top_edge = qMax(top_edge, cell.top);
			any_above = true;
		}
	}
	return any_above ? top_edge - stub : 0;
}

/**
 * @brief wiresBottom
 * @return the y of the lowest point the wires leaving the strip at its
 * bottom edge reach, in the strip's own coordinates; 0 when no wire
 * leaves there
 */
qreal wiresBottom(const QVector<Helpers::WireCell> &cells,
				  const TerminalStripLayoutPattern &pattern)
{
		//Most strips have no wire going down: nothing to measure
	if (std::none_of(cells.cbegin(), cells.cend(),
					 [](const Helpers::WireCell &cell) { return cell.below; })) {
		return 0;
	}
	const QVector<QFont> fonts{fittedFonts(cells, pattern.font())};
	const WireRooms rooms{commonRooms(cells, fonts)};
	const qreal stub{commonWireStub(cells, pattern, rooms)};
	qreal bottom_edge{0};
	bool any_below{false};
	for (const Helpers::WireCell &cell : cells) {
		if (cell.below) {
			bottom_edge = any_below ? qMax(bottom_edge, cell.top) : cell.top;
			any_below = true;
		}
	}
	return any_below && stub > 0 ? bottom_edge + stub : 0;
}

/*
 * Width and color of a terminal.
 */

/**
 * The width of the terminals of the layout is the width of a terminal
 * of 5.2 mm (the usual width of the terminals of 2.5 mm2).
 * The width set by the user, in mm, is converted according to this reference.
 */
constexpr qreal reference_terminal_width_mm{5.2};

/**
 * @brief terminalRect
 * @param pattern
 * @param index : level of the terminal (0 to 3)
 * @param real_t : can be null
 * @return The rectangle of the terminal : the one of the layout,
 * with the width adapted to the width (in mm) of @a real_t if it is set.
 */
QRectF terminalRect(const TerminalStripLayoutPattern &pattern,
					int index,
					const QSharedPointer<AbstractRealTerminalInterface> &real_t)
{
	auto rect_{pattern.m_terminal_rect[index]};
	if (real_t && real_t->widthMm() > 0) {
		rect_.setWidth(rect_.width() * real_t->widthMm() / reference_terminal_width_mm);
	}
	return rect_;
}

/**
 * @brief levelSlot
 * The slot the level at @p index of a block of @p count levels stands
 * in: counted from the foot of the block, so that the foot keeps its
 * height whichever end of the block is drawn first -- the project may
 * ask for the levels to be handed over highest first, from the left
 * (AbstractTerminalStripInterface::levelsReversed()).
 * @param strip the strip being drawn, which says in which order its
 * levels are handed over
 * @param count how many levels the block has
 * @param index where this level stands in the order they come in
 * @return the slot, 0 to 3
 */
int levelSlot(const AbstractTerminalStripInterface &strip,
			  int count,
			  int index)
{
	const int offset_{4 - count};
	return offset_ + (strip.levelsReversed() ? count - 1 - index : index);
}

/**
 * @brief cableCells
 * The cells the cables are drawn from : one per real terminal of the
 * strip, in the order they stand. The paint loop and the depth the
 * strip reserves under its terminals both work on this list, so a box
 * set lower than the others is never cut off by the drawing area.
 * @param strip
 * @param pattern
 * @return the cells to hand over to Helpers::drawCables()
 */
QVector<CableCell> cableCells(const AbstractTerminalStripInterface &strip,
							  const TerminalStripLayoutPattern &pattern,
							  bool above = false)
{
	QVector<CableCell> cells;
		//Worked out once for the whole strip: which of its cables have
		//a shield drawn, one answer shared by every terminal carrying
		//such a cable
	const auto shields{strip.shieldsOf()};
	qreal x_offset{pattern.m_header_rect.width() + pattern.m_spacer_rect.width()};
	for (const auto &physical_t : strip.physicalTerminal())
	{
		const QVector<QSharedPointer<AbstractRealTerminalInterface>> real_terminal_vector{physical_t->realTerminals()};
		const auto real_t_count{real_terminal_vector.size()};

		for (auto i=0 ; i<real_t_count ; ++i)
		{
			const auto index_ = levelSlot(strip, real_t_count, i);
			if (index_ >= 4) {
				break;
			}

			const auto terminal_rect{terminalRect(pattern, index_,
												 real_terminal_vector[i])};
			const auto size = cells.size();
				//A terminal with wires at both edges shares each edge
				//between its cables and its wires there
			const auto &real_t = real_terminal_vector[i];
			const int places = real_t && real_t->usesEdges()
				? Helpers::splitByEdge(*real_t, real_t->wires()).places(above)
				: -1;
			Helpers::appendCableCells(cells, strip, real_t,
				QRectF{x_offset, terminal_rect.top(), terminal_rect.width(),
					   terminal_rect.height()}, above, places, shields);
			if (cells.size() == size) cells.append(CableCell{});
			x_offset += terminal_rect.width();
		}
	}
	return cells;
}

/**
 * @brief wireCells
 * The cells the wires are drawn from : one per terminal of the strip which
 * has a wire of its own, spread over the width of its body, all of them
 * leaving the strip at its top edge. The paint and the room the strip
 * reserves above it both work on this list, so a wire set longer than
 * another is never cut off by the drawing area.
 */
QVector<Helpers::WireCell> wireCells(const AbstractTerminalStripInterface &strip,
									 const TerminalStripLayoutPattern &pattern)
{
	QVector<Helpers::WireCell> cells;
	qreal x_offset{pattern.m_header_rect.width() + pattern.m_spacer_rect.width()};
	for (const auto &physical_t : strip.physicalTerminal())
	{
		const QVector<QSharedPointer<AbstractRealTerminalInterface>> real_terminal_vector{physical_t->realTerminals()};
		const auto real_t_count{real_terminal_vector.size()};

		for (auto i=0 ; i<real_t_count ; ++i)
		{
			const auto index_ = levelSlot(strip, real_t_count, i);
			if (index_ >= 4) {
				break;
			}
			const auto real_t{real_terminal_vector[i]};
			const auto terminal_rect{terminalRect(pattern, index_, real_t)};
				//Every terminal takes its room in the row, whether it
				//has a wire to draw or not, or the ones after it would
				//be drawn over
			if (real_t)
			{
				const auto wires{real_t->wires()};
					//One stub by wire: a terminal with a twin sleeve
					//carries two, spread over its width the way the
					//levels of a terminal are spread over the body
				const auto cables = Helpers::upperCableCount(strip, *real_t);
				const auto split = Helpers::splitByEdge(*real_t, wires);
				if (split.split)
				{
					Helpers::appendSplitWires(cells, split, wires,
						QRectF{x_offset, terminal_rect.y(),
							   terminal_rect.width(), terminal_rect.height()},
						cables,
						static_cast<int>(real_t->cableConnections().size()) - cables,
						real_t->clampingPointCount());
					x_offset += terminal_rect.width();
					continue;
				}
				const auto xs = Helpers::wireXs(x_offset, terminal_rect.width(), cables,
												wires, real_t->clampingPointCount());
				for (auto w = 0 ; w < wires.size() ; ++w)
				{
					Helpers::WireCell cell;
					cell.x = xs.at(w);
					cell.top = terminal_rect.y();
					cell.target = Helpers::wireTarget(wires.at(w), wires,
													  real_t->clampingPointCount());
					cell.definition = wires.at(w).definition;
					cells.append(cell);
				}
			}
			x_offset += terminal_rect.width();
		}
	}
	return cells;
}

/**
 * @brief The TerminalColors struct
 * Colors used to fill the rectangle of a terminal.
 * An invalid fill color means that the rectangle is not filled.
 * The stripe color (if valid) is drawn as stripes over the fill color.
 */
struct TerminalColors
{
	QColor fill;
	QColor stripe;
};

/**
 * @brief terminalColors
 * @param real_t : can be null
 * @return The colors of the terminal : the color set by the user,
 * else the default color of the type of the terminal.
 */
TerminalColors terminalColors(const QSharedPointer<AbstractRealTerminalInterface> &real_t)
{
	if (!real_t) {
		return {};
	}
	if (real_t->color().isValid()) {
		return {real_t->color(), real_t->stripeColor()};
	}
	switch (real_t->type()) {
		case ElementData::TTGround: return {QColor(255, 216, 0), QColor(46, 158, 46)};	//Green/Yellow
		default: return {QColor(150, 150, 150), QColor()};	//Grey housing, like a real terminal block
	}
}

/**
 * @brief terminalBodyPath
 * @param rect : rectangle of the terminal
 * @return The outline of a terminal block seen from the front : a body of the full width
 * with, at the top and at the bottom, a slightly narrower cap (the wire entry),
 * linked to the body by a small slope.
 * Two neighbouring terminals touch each other by their bodies and leave a small notch between their caps.
 */
QPainterPath terminalBodyPath(const QRectF &rect)
{
	QPainterPath path_;
	if (rect.width() <= 0 || rect.height() <= 0) {
		return path_;
	}

	const qreal inset_ = qMin(qreal(1.0), rect.width() * 0.1);
	const qreal cap_ = qMin(qreal(6.0), rect.height() * 0.06);
	const qreal slope_ = qMin(qreal(2.0), rect.height() * 0.03);
	const qreal l_ = rect.left(), r_ = rect.right(), t_ = rect.top(), b_ = rect.bottom();

	QPolygonF outline_;
	outline_ << QPointF(l_ + inset_, t_)
			 << QPointF(r_ - inset_, t_)
			 << QPointF(r_ - inset_, t_ + cap_)
			 << QPointF(r_, t_ + cap_ + slope_)
			 << QPointF(r_, b_ - cap_ - slope_)
			 << QPointF(r_ - inset_, b_ - cap_)
			 << QPointF(r_ - inset_, b_)
			 << QPointF(l_ + inset_, b_)
			 << QPointF(l_ + inset_, b_ - cap_)
			 << QPointF(l_, b_ - cap_ - slope_)
			 << QPointF(l_, t_ + cap_ + slope_)
			 << QPointF(l_ + inset_, t_ + cap_);
	path_.addPolygon(outline_);
	path_.closeSubpath();
	return path_;
}

/**
 * @brief The Zone struct
 * A vertical zone (relative to the top of a terminal) already used by a text or a symbol.
 */
struct Zone
{
	qreal top{0};
	qreal bottom{0};
};

/**
 * @brief drawTerminalBody Draw a terminal housing seen from the front,
 * like in a terminal line-up diagram : a grey body with wire entries (caps) at both ends,
 * and clamping screws drawn in the free zones of the body.
 * @param painter
 * @param rect : rectangle of the terminal
 * @param used_zones : zones used by the texts and the symbols (in the frame of the strip),
 * the screws are drawn out of them.
 * @param bottom_line : draw the line between the body and the lower wire entry.
 * Must be false if a symbol (fuse, led...) is drawn over this line.
 * The details are deliberately schematic and scale with the terminal width.
 */
void drawTerminalBody(QPainter *painter, const QRectF &rect, const QVector<Zone> &used_zones, bool bottom_line)
{
	if (rect.width() <= 0 || rect.height() <= 0) {
		return;
	}

	painter->drawPath(terminalBodyPath(rect));

	if (rect.width() < 5.0 || rect.height() < 12.0) {
		return;
	}

	const qreal cap_ = qMin(qreal(6.0), rect.height() * 0.06);
	const qreal slope_ = qMin(qreal(2.0), rect.height() * 0.03);
	const qreal body_top_ = rect.top() + cap_ + slope_;
	const qreal body_bottom_ = rect.bottom() - cap_ - slope_;

		//Limit between the body and the wire entries
	painter->drawLine(QPointF(rect.left(), body_top_),
					  QPointF(rect.right(), body_top_));
	if (bottom_line) {
		painter->drawLine(QPointF(rect.left(), body_bottom_),
						  QPointF(rect.right(), body_bottom_));
	}

		//Free zones of the body : what remains when the used zones are removed
	QVector<Zone> free_zones_;
	free_zones_.append(Zone{body_top_, body_bottom_});
	const qreal margin_ = 2.5;
	for (const auto &used_ : used_zones)
	{
		QVector<Zone> new_free_;
		for (const auto &free_ : std::as_const(free_zones_))
		{
			if (used_.bottom + margin_ <= free_.top || used_.top - margin_ >= free_.bottom) {
				new_free_.append(free_);
				continue;
			}
			if (used_.top - margin_ > free_.top) {
				new_free_.append(Zone{free_.top, used_.top - margin_});
			}
			if (used_.bottom + margin_ < free_.bottom) {
				new_free_.append(Zone{used_.bottom + margin_, free_.bottom});
			}
		}
		free_zones_ = new_free_;
	}

		//In each free zone, draw the clamping parts like on a terminal block seen from the front :
		//screw, castle tab, big center circle, castle tab, screw.
		//If the zone is too small, only the center circle or one screw is drawn.
	const qreal screw_r_ = qMin(qreal(5.0), rect.width() * 0.3);
	const qreal center_r_ = qMin(screw_r_ * 1.5, rect.width() * 0.4);
	if (screw_r_ < 1.0) {
		return;
	}
	const qreal screw_h_ = screw_r_ * 2 + 3;
	const qreal center_h_ = center_r_ * 2 + 2;
	const qreal tab_h_ = 4.0;
	const qreal tab_w_ = qMin(rect.width() * 0.3, qreal(5.0));
	const qreal cx_ = rect.center().x();

	auto draw_screw = [&](qreal y_, qreal r_, bool window_)
	{
		const QPointF c_{cx_, y_};
		if (window_) {
			const qreal half_{qMin(r_ + 1.5, rect.width() / 2 - 0.8)};
			if (half_ > r_ + 0.3) {
				painter->drawRoundedRect(QRectF(cx_ - half_, c_.y() - half_, half_ * 2, half_ * 2), 1.0, 1.0);
			}
		}
		painter->drawEllipse(c_, r_, r_);
		painter->drawLine(QPointF(c_.x() - r_ * 0.6, c_.y()), QPointF(c_.x() + r_ * 0.6, c_.y()));
	};
	auto draw_tab = [&](qreal y_)
	{
		painter->drawRect(QRectF(cx_ - tab_w_, y_ - tab_h_ / 2, tab_w_ * 2, tab_h_));
	};

	for (const auto &free_ : std::as_const(free_zones_))
	{
		const qreal h_ = free_.bottom - free_.top;
		if (h_ >= screw_h_ * 2 + center_h_ + tab_h_ * 2 + 2)
		{
			const qreal top_y_ = free_.top + screw_h_ / 2;
			const qreal bottom_y_ = free_.bottom - screw_h_ / 2;
			const qreal middle_y_ = (top_y_ + bottom_y_) / 2;
			draw_screw(top_y_, screw_r_, true);
			draw_tab((top_y_ + screw_h_ / 2 + middle_y_ - center_h_ / 2) / 2);
			draw_screw(middle_y_, center_r_, false);
			draw_tab((middle_y_ + center_h_ / 2 + bottom_y_ - screw_h_ / 2) / 2);
			draw_screw(bottom_y_, screw_r_, true);
		}
		else if (h_ >= center_h_ + 2) {
			draw_screw((free_.top + free_.bottom) / 2, center_r_, false);
		}
		else if (h_ >= screw_h_) {
			draw_screw((free_.top + free_.bottom) / 2, screw_r_, true);
		}
	}
}

/**
 * @brief markerTagLength
 * Like the real marker tags, every tag of a strip have the same size,
 * whatever the text written on it ("1", "10"...).
 * The length is the one needed by the longest number of the strip
 * (at least two digits), limited to the text zone.
 * @param metrics : metrics of the font used to draw the text
 * @param longest_number : the longest number of the strip
 * @param zone_length : length of the text zone, along the text
 * @return the length of the marker tag along the text
 */
qreal markerTagLength(const QFontMetricsF &metrics, const QString &longest_number, qreal zone_length)
{
	const qreal text_ = qMax(metrics.horizontalAdvance(QStringLiteral("00")),
							 metrics.horizontalAdvance(longest_number));
	return qMin(zone_length, text_ + 4.0);
}

/**
 * @brief markerTagZone
 * @return The vertical zone (in the frame of the strip) really covered by the marker tag of a text,
 * which is smaller than the rectangle of the text.
 * @param metrics : metrics of the font used to draw the text
 * @param text_y : y of the rectangle of the text
 * @param text_height : height of the rectangle of the text
 * @param text : text drawn
 * @param option : option used to draw the text
 * @param vertical : true if the text is rotated
 * @param tag_length : length of the marker tags of the strip, along the text
 */
Zone markerTagZone(const QFontMetricsF &metrics, qreal text_y, qreal text_height,
				   const QString &text, const QTextOption &option, bool vertical,
				   qreal tag_length)
{
	if (!vertical)
	{
		const qreal cross_ = qMin(text_height, metrics.height() + 2);
		return Zone{text_y + (text_height - cross_) / 2, text_y + (text_height + cross_) / 2};
	}
	Q_UNUSED(text)
		//Same length for every terminal, so the body of every terminal is drawn the same way
	const qreal along_ = qMin(text_height, tag_length);
	if (option.alignment() & Qt::AlignRight) {
		return Zone{text_y, text_y + along_};
	}
	if (option.alignment() & Qt::AlignHCenter) {
		return Zone{text_y + (text_height - along_) / 2, text_y + (text_height + along_) / 2};
	}
	return Zone{text_y + text_height - along_, text_y + text_height};
}

/**
 * @brief drawMarkerTag
 * Draw the marker tag of a terminal (white, or black and ribbed for an isolating terminal)
 * behind a text. The tag fits the text and follows its alignment.
 * Must be called with the painter in the frame of @a text_rect (the one used to draw the text).
 * @param painter
 * @param text_rect : rectangle used to draw the text
 * @param text : text drawn
 * @param option : option used to draw the text
 * @param vertical : true if the text is rotated
 * @param sectional : true for an isolating terminal
 * @param tag_length : length of the marker tags of the strip, along the text
 */
void drawMarkerTag(QPainter *painter, const QRectF &text_rect, const QString &text,
				   const QTextOption &option, bool vertical, bool sectional,
				   qreal tag_length)
{
	if (text.isEmpty()) {
		return;
	}
	const QFontMetricsF metrics_{painter->font()};
		//Vertical text : fixed length, like a real marker tag.
		//Horizontal text : the tag take the whole width of the terminal.
	const qreal along_ = vertical ? qMin(text_rect.width(), tag_length) : text_rect.width();
	const qreal cross_ = vertical ?
							 text_rect.height() - 2 * qMin(qreal(1.2), text_rect.height() * 0.12) :
							 qMin(text_rect.height(), metrics_.height() + 2);
	qreal x_{text_rect.left()};
	if (option.alignment() & Qt::AlignRight) {
		x_ = text_rect.right() - along_;
	} else if (option.alignment() & Qt::AlignHCenter) {
		x_ = text_rect.left() + (text_rect.width() - along_) / 2;
	}
	const QRectF tag_rect_{x_, text_rect.top() + (text_rect.height() - cross_) / 2, along_, cross_};

	painter->save();
	painter->setBrush(sectional ? Qt::black : Qt::white);
	painter->drawRoundedRect(tag_rect_, 0.8, 0.8);
	if (sectional)
	{
			//Ribbed grip of the isolating terminals
		painter->setPen(QPen(QColor(90, 90, 90), 0));
		for (auto rib_x_ = tag_rect_.left() + 1.5 ; rib_x_ < tag_rect_.right() - 0.5 ; rib_x_ += 1.5) {
			painter->drawLine(QPointF(rib_x_, tag_rect_.top() + 0.5),
							  QPointF(rib_x_, tag_rect_.bottom() - 0.5));
		}
	}
	painter->restore();
	painter->setPen(sectional ? Qt::white : Qt::black);

		//The text is longer than the tag ("100", "PE"...) : reduce the font, like on a real tag.
	const qreal available_ = along_ - 2.0;
	const qreal text_length_ = metrics_.horizontalAdvance(text);
	if (text_length_ > available_ && available_ > 0)
	{
		auto font_{painter->font()};
		const auto size_{font_.pixelSize() > 0 ? qreal(font_.pixelSize()) : font_.pointSizeF()};
		const auto new_size_{std::max<qreal>(3.0, size_ * available_ / text_length_)};
		if (font_.pixelSize() > 0) {
			font_.setPixelSize(std::max(1, static_cast<int>(new_size_)));
		} else {
			font_.setPointSizeF(new_size_);
		}
		painter->setFont(font_);
	}
}

/**
 * @brief shrinkToLength
 * Shrink the font of @p painter until @p text is not longer than @p room.
 * @return false if it is still longer in the smallest size
 */
bool shrinkToLength(QPainter *painter, const QString &text, qreal room)
{
	QFont font_{painter->font()};
	if (QFontMetricsF{font_}.horizontalAdvance(text) <= room) {
		return true;
	}
	if (font_.pixelSize() <= 0 && font_.pointSizeF() > 0) {
		font_.setPixelSize(qMax(4, qRound(font_.pointSizeF() * 96.0 / 72.0)));
	}
	while (QFontMetricsF{font_}.horizontalAdvance(text) > room
		   && font_.pixelSize() > 4) {
		font_.setPixelSize(font_.pixelSize() - 1);
	}
	painter->setFont(font_);
	return QFontMetricsF{font_}.horizontalAdvance(text) <= room;
}

/**
 * @brief shrinkToBox
 * Shrink the font of @p painter until @p text, broken over lines as
 * @p option says, is neither wider nor higher than @p box.
 */
void shrinkToBox(QPainter *painter, const QString &text,
				 const QTextOption &option, const QSizeF &box)
{
		//Measured by the call which draws it: line breaks in the text and
		//the room between the lines count too
	const auto fits = [&](const QFont &font, const QSizeF &room)
	{
		painter->setFont(font);
		const auto size_{painter->boundingRect(QRectF{QPointF{0, 0}, room},
											   text, option).size()};
		return size_.width() <= room.width()
				&& size_.height() <= room.height();
	};

	QFont font_{painter->font()};
	if (fits(font_, box)) {
		return;
	}
	if (font_.pixelSize() <= 0 && font_.pointSizeF() > 0) {
		font_.setPixelSize(qMax(4, qRound(font_.pointSizeF() * 96.0 / 72.0)));
	}
		//Written smaller, it keeps clear of the edges
	while (font_.pixelSize() > 4 && !fits(font_, box - QSizeF{2, 2})) {
		font_.setPixelSize(font_.pixelSize() - 1);
	}
	painter->setFont(font_);
}

/**
 * @brief terminalNumber
 * @param label : label of a terminal, for example "XAUZ1:1"
 * @return The number of the terminal, the part after the last ':' ("1").
 * The strip name is already written in the header of the strip.
 * If the label have no ':', return the label.
 */
QString terminalNumber(const QString &label)
{
	const auto index_ = label.lastIndexOf(QLatin1Char(':'));
	return index_ < 0 ? label : label.mid(index_ + 1).trimmed();
}

/**
 * @brief fitTextToCell
 * The text of a terminal is drawn vertically (or not) inside the width of the terminal.
 * If the font is too big for a narrow terminal, the text overlaps the next ones.
 * Clip the painter to the width of the terminal and reduce the font if needed.
 * Must be called with the painter at the left of the terminal, before any rotation.
 * @param painter
 * @param cell_width : width of the terminal
 * @param text_is_vertical : true if the text is rotated (the height of the font is then along the width of the terminal)
 */
void fitTextToCell(QPainter *painter, qreal cell_width, bool text_is_vertical)
{
	painter->setClipRect(QRectF(0, -100000, cell_width, 200000), Qt::IntersectClip);

	if (!text_is_vertical || cell_width <= 0) {
		return;
	}
	auto font_{painter->font()};
	const auto available_{std::max<qreal>(1.0, cell_width - 1.0)};
	const QFontMetricsF metrics_{font_};
	if (metrics_.height() > available_ && metrics_.height() > 0)
	{
		const auto size_{font_.pixelSize() > 0 ? qreal(font_.pixelSize()) : font_.pointSizeF()};
		const auto new_size_{std::max<qreal>(3.0, size_ * available_ / metrics_.height())};
		if (font_.pixelSize() > 0) {
			font_.setPixelSize(static_cast<int>(new_size_));
		} else {
			font_.setPointSizeF(new_size_);
		}
		painter->setFont(font_);
	}
}

/**
 * @brief drawStripes
 * Draw diagonal stripes of @a color inside @a rect.
 */
void drawStripes(QPainter *painter, const QRectF &rect, const QColor &color)
{
	painter->save();
	painter->setClipPath(terminalBodyPath(rect));
	painter->setPen(Qt::NoPen);
	painter->setBrush(color);

	const auto band_{std::max<qreal>(2, rect.width() / 2)};
	for (auto x = rect.left() - rect.height() ; x < rect.right() ; x += 2 * band_)
	{
		QPolygonF polygon_;
		polygon_ << QPointF(x, rect.bottom())
				 << QPointF(x + band_, rect.bottom())
				 << QPointF(x + band_ + rect.height(), rect.top())
				 << QPointF(x + rect.height(), rect.top());
		painter->drawPolygon(polygon_);
	}
	painter->restore();
}

/**
 * @return The color (black or white) the more readable on @a background.
 * If @a background is invalid, return black.
 */
QColor contrastColor(const QColor &background)
{
	if (!background.isValid()) {
		return Qt::black;
	}
	const auto luminance_{0.299 * background.redF() + 0.587 * background.greenF() + 0.114 * background.blueF()};
	return luminance_ < 0.5 ? QColor(Qt::white) : QColor(Qt::black);
}

} //End anonymous namespace

/*
 * Helpers : give to the other drawing styles access to
 * the functions of the anonymous namespace.
 */
qreal Helpers::referenceTerminalWidthMm() {
	return reference_terminal_width_mm;
}

void Helpers::terminalColors(const QSharedPointer<AbstractRealTerminalInterface> &real_t,
							 QColor &fill, QColor &stripe)
{
	const auto colors_{::TerminalStripDrawer::terminalColors(real_t)};
	fill = colors_.fill;
	stripe = colors_.stripe;
}

QColor Helpers::contrastColor(const QColor &background) {
	return ::TerminalStripDrawer::contrastColor(background);
}

QString Helpers::terminalNumber(const QString &label) {
	return ::TerminalStripDrawer::terminalNumber(label);
}

void Helpers::drawTypeSymbol(QPainter *painter, const QRectF &box,
							 ElementData::TerminalType type, bool led) {
	::TerminalStripDrawer::drawTypeSymbol(painter, box, type, led);
}

/**
 * @brief entryRowsForForm
 * How the wire entries of a terminal are shared between the top and the
 * bottom of its body, by its form (@sa Helpers::entryRowsForForm).
 */
QPair<int, int> Helpers::entryRowsForForm(ElementData::TerminalForm form)
{
	switch (form)
	{
		case ElementData::TFormFeedThrough3:
			return {2, 1};
		case ElementData::TFormFeedThrough4:
		case ElementData::TFormSensorActuator:
			return {2, 2};
		default:
				//One hole on each side, the drawing as it has always been
			return {1, 1};
	}
}

/**
 * @brief effectiveType
 * The part a terminal draws, worked out of its form
 * (@sa Helpers::effectiveType).
 */
ElementData::TerminalType Helpers::effectiveType(ElementData::TerminalType type,
												 ElementData::TerminalForm form)
{
	if (form == ElementData::TFormFuse) {
		return ElementData::TTFuse;
	}
	if (form == ElementData::TFormSectionable) {
		return ElementData::TTSectional;
	}
	return type;
}

void Helpers::drawCables(QPainter *painter, const QVector<CableCell> &cells,
						 const TerminalStripLayoutPattern &pattern, bool above,
						 qreal minimum_box_depth) {
	::TerminalStripDrawer::drawCables(painter, cells, pattern, above,
									minimum_box_depth);
}

bool Helpers::cableIsAbove(const AbstractTerminalStripInterface &strip,
						   const CableConnection &cable)
{
	return cable.edge == Edge::Automatic ? strip.cableAbove(cable.key())
										 : cable.edge == Edge::Top;
}

Helpers::WireSplit Helpers::splitByEdge(
	const AbstractRealTerminalInterface &terminal, const WireSplit::Wires &wires)
{
	WireSplit result;
	if (!terminal.usesEdges()
		|| std::none_of(wires.cbegin(), wires.cend(), [](const auto &wire) {
				return wire.edge != Edge::Automatic; })) {
		return result;
	}
	result.split = true;
	for (const auto &wire : wires) {
		(wire.edge == Edge::Bottom ? result.bottom : result.top) << wire;
	}
		//Drawn at their clamping points, the wires of one side stand in
		//the order of the points used there
	const bool by_point = wiresByClampingPoint(wires,
											   terminal.clampingPointCount());
	const auto places = [by_point](WireSplit::Wires side, int &count) {
		if (!by_point) {
			count = static_cast<int>(side.size());
			return side;
		}
		QList<int> points;
		for (const auto &wire : std::as_const(side)) {
			if (!points.contains(wire.clamping_point)) {
				points << wire.clamping_point;
			}
		}
		std::sort(points.begin(), points.end());
		for (auto &wire : side) {
			wire.clamping_point = static_cast<int>(
					points.indexOf(wire.clamping_point)) + 1;
		}
		count = static_cast<int>(points.size());
		return side;
	};
	result.top_places = places(result.top, result.top_count);
	result.bottom_places = places(result.bottom, result.bottom_count);
	return result;
}

void Helpers::appendSplitWires(QVector<WireCell> &cells, const WireSplit &split,
							   const WireSplit::Wires &wires, const QRectF &rect,
							   int upper_cables, int lower_cables,
							   int point_count)
{
	const auto append = [&](const WireSplit::Wires &side,
							const QVector<qreal> &xs, bool below) {
		for (qsizetype i = 0 ; i < side.size() ; ++i) {
			WireCell cell;
			cell.x = xs.at(i);
			cell.top = below ? rect.bottom() : rect.top();
			cell.below = below;
			cell.target = wireTarget(side.at(i), wires, point_count);
			cell.definition = side.at(i).definition;
			cells.append(cell);
		}
	};
	append(split.top, wireXs(rect.x(), rect.width(), upper_cables,
							 split.top_places, split.top_count), false);
	append(split.bottom, wireXs(rect.x(), rect.width(), lower_cables,
								split.bottom_places, split.bottom_count), true);
}

int Helpers::upperCableCount(const AbstractTerminalStripInterface &strip,
							 const AbstractRealTerminalInterface &terminal)
{
	int count = 0;
	for (const auto &cable : terminal.cableConnections()) {
		if (cableIsAbove(strip, cable)) ++count;
	}
	return count;
}

void Helpers::appendCableCells(
	QVector<CableCell> &cells, const AbstractTerminalStripInterface &strip,
	const QSharedPointer<AbstractRealTerminalInterface> &terminal,
	const QRectF &terminal_rect, bool above, int wire_places,
	const ShieldedCables &shields)
{
	if (!terminal) return;
	auto cables = terminal->cableConnections();
	cables.removeIf([&strip, above](const auto &cable) {
		return cableIsAbove(strip, cable) != above;
	});
	if (cables.isEmpty()) return;
		//The places of the wires on the same side, after the cables:
		//given by the style when it splits them between the top and the
		//bottom of the terminal
	const auto wire_count = wire_places >= 0 ? wire_places
		: above ? wirePlaceCount(terminal->wires(), terminal->clampingPointCount())
				: 0;
	const auto lane = terminal_rect.width() / (cables.size() + wire_count);
	for (qsizetype i = 0; i < cables.size(); ++i) {
		const auto &cable = cables.at(i);
		CableCell cell;
		cell.x = terminal_rect.left() + (i + 0.5) * lane;
		cell.bottom = above ? -terminal_rect.top() : terminal_rect.bottom();
		cell.cable = cable.name;
		cell.wire = cable.wire;
			//Only the stub the shield comes down by is the shield's:
			//the terminal's own wires stay its own, even on a terminal
			//which is the shield of a cable as well
		cell.shield = cable.shield;
			//What the strip draws for this cable: a ring whenever a
			//shield is drawn for it, and the PE symbol beside that ring
			//only when the shield lands on no terminal at all -- one
			//landing on a terminal of another strip is drawn as that
			//terminal's shield, not as earth
		cell.shielded = shields.ring.contains(cable.uuid);
		cell.shield_to_pe = !cell.shield
				&& shields.pe.contains(cable.uuid);
		cell.terminal = terminal;
		cell.cable_uuid = cable.uuid;
		cell.cable_slot = cable.slot;
		cell.name_past_wires = terminal->usesEdges();
		cells.append(cell);
	}
}

QRectF Helpers::upperCableBounds(const QVector<CableCell> &cells,
								const TerminalStripLayoutPattern &pattern,
								qreal minimum_box_depth)
{
	if (pattern.m_cable_wire_length <= 0) return {};
	QRectF bounds;
	const QFontMetricsF metrics(pattern.font());
	const auto length = pattern.m_cable_wire_length
		+ qMax<qreal>(0, pattern.m_cable_length)
		+ qMax<qreal>(0, pattern.m_cable_end_length);
	const auto names_end = ::TerminalStripDrawer::cableNamesEnd(
		cells, pattern.font(), minimum_box_depth);
	for (const auto &cell : cells) {
		if (cell.cable.isEmpty()) continue;
		const auto depth = qMax(length, metrics.horizontalAdvance(cell.cable))
			+ ::TerminalStripDrawer::longerCable(
				names_end, pattern, cell.bottom);
		const auto margin = qMax<qreal>(12, metrics.height() + 4);
		bounds = bounds.united(QRectF{cell.x - margin, -cell.bottom - depth - 8,
									 2 * margin, depth + 8});
	}
	for (const auto &box : ::TerminalStripDrawer::targetBoxes(
			 cells, pattern, pattern.font(), minimum_box_depth)) {
		bounds = bounds.united(QRectF{box.cable_x - box.width / 2,
									 -box.bottom(), box.width, box.height});
	}
	return bounds;
}

void Helpers::drawWires(QPainter *painter, const QVector<WireCell> &cells,
						const TerminalStripLayoutPattern &pattern) {
	::TerminalStripDrawer::drawWires(painter, cells, pattern);
}

qreal Helpers::wiresTop(const QVector<WireCell> &cells,
						const TerminalStripLayoutPattern &pattern)
{
	return ::TerminalStripDrawer::wiresTop(cells, pattern);
}

qreal Helpers::wiresBottom(const QVector<WireCell> &cells,
						   const TerminalStripLayoutPattern &pattern)
{
	return ::TerminalStripDrawer::wiresBottom(cells, pattern);
}

QVector<qreal> Helpers::wireXs(qreal x, qreal width, int cables,
							   const QVector<AbstractRealTerminalInterface::Wire> &wires,
							   int point_count)
{
	QVector<qreal> xs;
	const int count_{static_cast<int>(wires.size())};
	if (!wiresByClampingPoint(wires, point_count)) {
		for (int w = 0 ; w < count_ ; ++w) {
			xs << x + width * (cables + w + 0.5) / (cables + count_);
		}
		return xs;
	}

		//One place per clamping point after the cables; the wires on one
		//clamping point (a twin sleeve, a wire going on through a
		//junction) share its place, side by side
	const qreal place_{width / (cables + point_count)};
	QHash<int, int> on_point_, seen_;
	for (const auto &wire_ : wires) {
		on_point_[wire_.clamping_point]++;
	}
	for (const auto &wire_ : wires) {
		const int point_{wire_.clamping_point};
		const int k_{seen_[point_]++};
		const qreal left_{x + place_ * (cables + point_ - 1)};
		xs << left_ + place_ * (k_ + 0.5) / on_point_.value(point_);
	}
	return xs;
}

bool Helpers::wiresByClampingPoint(const QVector<AbstractRealTerminalInterface::Wire> &wires,
								   int point_count)
{
	if (wires.isEmpty() || point_count < 1
		|| !QetSettings::stripWireClampingPointsShown()) {
		return false;
	}
	for (const auto &wire_ : wires) {
		if (wire_.clamping_point < 1 || wire_.clamping_point > point_count) {
				//A wire with no clamping point the block has: spread
				//them all evenly rather than put that one anywhere
			return false;
		}
	}
	return true;
}

int Helpers::wirePlaceCount(const QVector<AbstractRealTerminalInterface::Wire> &wires,
							int point_count)
{
	return wiresByClampingPoint(wires, point_count)
		? point_count : static_cast<int>(wires.size());
}

QString Helpers::wireTarget(const AbstractRealTerminalInterface::Wire &wire,
							const QVector<AbstractRealTerminalInterface::Wire> &wires,
							int point_count)
{
	QString text_{wire.target};
	if (!wire.place.isEmpty() && QetSettings::stripWirePlacesShown()) {
		if (!text_.isEmpty()) {
			text_ += QLatin1Char(' ');
		}
		text_ += QLatin1Char('(') + wire.place + QLatin1Char(')');
	}
	if (wire.clamping_point < 1 || !wiresByClampingPoint(wires, point_count)) {
		return text_;
	}
	const QString point_{QString::number(wire.clamping_point)};
	return text_.isEmpty() ? point_ : point_ + QStringLiteral(": ") + text_;
}

qreal Helpers::cableBoxesExtraDepth(const QVector<CableCell> &cells,
									const TerminalStripLayoutPattern &pattern,
									qreal minimum_box_depth)
{
	const qreal end_length{qMax<qreal>(0, pattern.m_cable_end_length)};
	qreal extra{0};
	for (const auto &box_ : ::TerminalStripDrawer::targetBoxes(cells, pattern,
															   pattern.font(),
															   minimum_box_depth))
	{
			//How much deeper than the end zone the strip reserves this box
			//stands -- the zone is the room of the box, a box set lower
			//than the others needs room the strip must reserve too
		extra = qMax(extra, box_.bottom() - (box_.end_zone + end_length));
	}
		//A cable with nothing to name at its end has no box, but can be
		//drawn longer too
	const qreal names_end{::TerminalStripDrawer::cableNamesEnd(
		cells, pattern.font(), minimum_box_depth)};
	for (const auto &cell : cells) {
		if (!cell.cable.isEmpty()) {
			extra = qMax(extra, ::TerminalStripDrawer::longerCable(
				names_end, pattern, cell.bottom));
		}
	}
	return qMax<qreal>(0, extra);
}

QRectF Helpers::coreTargetBoxBounds(const QVector<CableCell> &cells,
								   const TerminalStripLayoutPattern &pattern,
								   qreal minimum_box_depth)
{
	QRectF bounds;
	const bool sides = std::any_of(cells.cbegin(), cells.cend(),
			[](const auto &cell) { return cell.name_past_wires; });
	if (!sides && !QetSettings::stripCableCoreTargetsShown()
		&& !QetSettings::stripCableDetailsShown()) return bounds;
	for (const auto &box : ::TerminalStripDrawer::targetBoxes(
			 cells, pattern, pattern.font(), minimum_box_depth)) {
			//A box is wider than its terminal when its text is
		if (box.core_targets || sides || box.small) {
			bounds = bounds.united(QRectF{box.cable_x - box.width / 2,
										 box.top, box.width, box.height});
		}
	}
	return bounds;
}

/**
 * @brief TerminalStripDrawer::paint
 * @param painter
 */
void TerminalStripDrawer::paint(QPainter *painter)
{
	if (m_strip && m_pattern && m_draw_style != TerminalStripLayoutPattern::DrawStyle::Schematic)
	{
			//The realistic styles don't write the xrefs, but each terminal
			//is a clickable zone, like the xref text of the schematic style.
		m_united_xref_text_rect = QRectF();
		m_xref_rects.clear();
		m_hovered_xref = hoverTerminal{};
		Realistic::paint(painter, *m_strip, *m_pattern, m_draw_style, m_preview_draw,
						 m_mouse_hover_pos, &m_xref_rects);
		for (const auto &xref_rect : std::as_const(m_xref_rects))
		{
			m_united_xref_text_rect = m_united_xref_text_rect.isNull() ?
										  xref_rect.rect :
										  m_united_xref_text_rect.united(xref_rect.rect);
			if (m_hovered_xref.physical < 0 && !m_mouse_hover_pos.isNull()
				&& xref_rect.rect.contains(m_mouse_hover_pos)) {
				m_hovered_xref.physical = xref_rect.physical;
				m_hovered_xref.real = xref_rect.real;
			}
		}
		paintCableDetails(painter);
		return;
	}

    if (m_strip && m_pattern)
    {
		m_united_xref_text_rect = QRectF();
		m_xref_rects.clear();
            //To draw text, QPainter need a Qrect. Instead of create an instance
            //for each text, we re-use the same instance of QRect.
        QRect text_rect;
        painter->save();

		auto pen_{painter->pen()};
		pen_.setColor(Qt::black);
		pen_.setWidth(1);

		auto brush_ = painter->brush();
		brush_.setColor(Qt::white);

        painter->setFont(m_pattern->font());

        painter->setPen(pen_);
        painter->setBrush(brush_);

        if (m_preview_draw)
        {
            painter->save();
            painter->setPen(Qt::blue);
            painter->drawRect(boundingRect());
            painter->drawLine(QPointF{boundingRect().left(), boundingRect().center().y()},
                              QPointF{boundingRect().right(), boundingRect().center().y()});
            painter->restore();
        }

			//Draw header
		painter->drawRect(m_pattern->m_header_rect);

			//Draw the header text
		painter->save();

		if (m_pattern->m_header_text_orientation == Qt::Horizontal)
		{
			text_rect.setRect(0,m_pattern->m_header_rect.y(),m_pattern->m_header_rect.width(),m_pattern->m_header_rect.height());
		}
		else
		{
			painter->translate(m_pattern->m_header_rect.bottomLeft());
			painter->rotate(270);
			text_rect.setRect(0,0,m_pattern->m_header_rect.height(),m_pattern->m_header_rect.width());
		}

        const auto text_{m_strip->installation() + " " + m_strip->location() + " " + m_strip->name()};
		if (QetSettings::stripHeaderFitsItsBox()) {
			shrinkToBox(painter, text_, m_pattern->headerTextOption(),
						text_rect.size());
		}
        painter->drawText(text_rect, text_, m_pattern->headerTextOption());
		painter->restore();

            //Move painter pos to next drawing
        painter->translate(m_pattern->m_header_rect.width(),0);
        qreal x_offset{m_pattern->m_header_rect.width()};

			//Draw spacer
		painter->drawRect(m_pattern->m_spacer_rect);
			//Move painter pos to next drawing
		painter->translate(m_pattern->m_spacer_rect.width(),0);
		x_offset += m_pattern->m_spacer_rect.width();

            //Draw terminals
        const auto terminals_text_orientation{m_pattern->m_terminals_text_orientation};
        const auto terminals_text_option{m_pattern->terminalsTextOption()};
        const auto terminals_text_height{m_pattern->m_terminals_text_height};
        const auto terminals_text_y{m_pattern->m_terminals_text_y};
        QRectF terminal_rect;

		const auto xref_text_orientation{m_pattern->m_xref_text_orientation};
		const auto xref_text_option{m_pattern->xrefTextOption()};
			//Written along the terminal, on one line when the user wants it
		const bool xref_one_line{xref_text_orientation == Qt::Vertical
								 && QetSettings::stripReferencesOnOneLine()};
		const auto xref_text_height{m_pattern->m_xref_text_height};
		const auto xref_text_y{m_pattern->m_xref_text_y};
		QRectF xref_rect;

		QHash<QUuid, QVector<QPointF>> bridges_anchor_points;
			//The cells the cables are drawn from, worked out once for the
			//whole strip: the depth the strip reserves under its terminals
			//is built on the same list (boundingRect()), so a box set lower
			//than the others is never cut off
		QVector<CableCell> cable_cells{cableCells(*m_strip, *m_pattern)};
		const auto upper_cables = cableCells(*m_strip, *m_pattern, true);
			//The wires above the strip, worked out of the same terminals
		QVector<Helpers::WireCell> wire_cells{wireCells(*m_strip, *m_pattern)};

		m_hovered_xref = hoverTerminal{};

			//Length of the longest xref of the strip, used to reserve the same
			//zone in the body of every terminal.
		qreal xref_zone_length_{0};
			//and all of them: they are written in one size, which fits the
			//narrowest terminal which has one. One too long in any size is
			//written as without the setting, and counts for neither
		QStringList xrefs_;
		qreal narrowest_{0};
		{
			QFont smallest_{painter->font()};
			smallest_.setPixelSize(4);
			const QFontMetricsF smallest_metrics_{smallest_};
			const QFontMetricsF xref_metrics_{painter->font()};
			for (const auto &physical_t : m_strip->physicalTerminal()) {
				const auto real_terminals_{physical_t->realTerminals()};
				int index_{0};
				for (const auto &real_t : real_terminals_) {
					const auto level_{levelSlot(*m_strip, real_terminals_.size(), index_++)};
					if (!real_t || real_t->xref().isEmpty()) {
						continue;
					}
					xref_zone_length_ = qMax(xref_zone_length_,
											 xref_metrics_.horizontalAdvance(real_t->xref()) + 4.0);
					if (smallest_metrics_.horizontalAdvance(real_t->xref())
							> xref_text_height - 2) {
						continue;
					}
					if (level_ >= 0 && level_ < 4) {
						const auto width_{terminalRect(*m_pattern, level_,
													   real_t).width()};
						narrowest_ = narrowest_ > 0
								? qMin(narrowest_, width_) : width_;
					}
					xrefs_ << real_t->xref();
				}
			}
			xref_zone_length_ = qMin(xref_zone_length_, qreal(xref_text_height));
		}
		QFont xref_font_;
		if (xref_one_line)
		{
			painter->save();
			fitTextToCell(painter, narrowest_, true);
			xref_font_ = painter->font();
			for (const auto &xref_ : std::as_const(xrefs_)) {
				painter->setFont(xref_font_);
				if (shrinkToLength(painter, xref_, xref_text_height - 2)) {
					xref_font_ = painter->font();
				}
			}
			painter->restore();
		}

			//Length of the marker tags of the strip, calibrated on the longest number
		qreal tag_length_{0};
		{
			QString longest_number_;
			const QFontMetricsF tag_metrics_{painter->font()};
			for (const auto &physical_t : m_strip->physicalTerminal()) {
				for (const auto &real_t : physical_t->realTerminals()) {
					if (!real_t) {
						continue;
					}
					const auto number_{terminalNumber(real_t->label())};
					if (tag_metrics_.horizontalAdvance(number_) > tag_metrics_.horizontalAdvance(longest_number_)) {
						longest_number_ = number_;
					}
				}
			}
			tag_length_ = markerTagLength(tag_metrics_, longest_number_, terminals_text_height);
		}

		int physical_index = 0;
            //Loop over physical terminals
        for (const auto &physical_t : m_strip->physicalTerminal())
        {
                //Get the good offset according to how many level have the current physical terminal
            const QVector<QSharedPointer<AbstractRealTerminalInterface>> real_terminal_vector{physical_t->realTerminals()};
            const auto real_t_count{real_terminal_vector.size()};
            const auto offset_{4 - real_t_count};

				//Loop over real terminals
			for (auto i=0 ; i<real_t_count ; ++i)
			{
				const auto index_ = levelSlot(*m_strip, real_t_count, i);
				if (index_ >= 4) {
					break;
				}

                terminal_rect = terminalRect(*m_pattern, index_, real_terminal_vector[i]);

					//A cable replaces the short connection on its side.
				const auto &real = real_terminal_vector[i];
				const auto cables = real && m_pattern->m_cable_wire_length > 0
					? real->cableConnections() : QVector<CableConnection>();
				const bool have_upper_cable = std::any_of(
					cables.cbegin(), cables.cend(), [this](const auto &cable) {
						return Helpers::cableIsAbove(*m_strip, cable);
					});
				const bool have_lower_cable = std::any_of(
					cables.cbegin(), cables.cend(), [this](const auto &cable) {
						return !Helpers::cableIsAbove(*m_strip, cable);
					});
                    //Draw terminal rect, filled with the color of the terminal (if any)
				const auto colors_{terminalColors(real_terminal_vector[i])};
				const auto fill_color_{colors_.fill};
				const auto text_color_{contrastColor(fill_color_)};
				painter->save();
				if (fill_color_.isValid()) {
					painter->setBrush(QBrush(fill_color_));
				}
				QVector<Zone> used_zones_;
				if (real_terminal_vector[i])
				{
					const QFontMetricsF metrics_{painter->font()};
					used_zones_.append(markerTagZone(metrics_, terminals_text_y, terminals_text_height,
													 terminalNumber(real_terminal_vector[i]->label()),
													 terminals_text_option,
													 terminals_text_orientation == Qt::Vertical,
													 tag_length_));
						//The zone of the xref have the length of the longest xref of the strip,
						//so the body of every terminal is drawn the same way.
					if (xref_text_orientation == Qt::Vertical)
					{
						if (xref_text_option.alignment() & Qt::AlignRight) {
							used_zones_.append(Zone{xref_text_y, xref_text_y + xref_zone_length_});
						} else if (xref_text_option.alignment() & Qt::AlignHCenter) {
							used_zones_.append(Zone{xref_text_y + (xref_text_height - xref_zone_length_) / 2,
													xref_text_y + (xref_text_height + xref_zone_length_) / 2});
						} else {
							used_zones_.append(Zone{xref_text_y + xref_text_height - xref_zone_length_,
													xref_text_y + xref_text_height});
						}
					} else {
						const qreal cross_ = qMin(xref_text_height, metrics_.height() + 2);
						used_zones_.append(Zone{xref_text_y + (xref_text_height - cross_) / 2,
												xref_text_y + (xref_text_height + cross_) / 2});
					}
				}
				const bool have_symbol_{m_pattern->m_type_symbol_height > 0 && real_terminal_vector[i]
										&& (real_terminal_vector[i]->type() != ElementData::TTGeneric
											|| real_terminal_vector[i]->isLed())};
				if (have_symbol_) {
					used_zones_.append(Zone{m_pattern->m_type_symbol_y,
											m_pattern->m_type_symbol_y + m_pattern->m_type_symbol_height});
				}
                drawTerminalBody(painter, terminal_rect, used_zones_, !have_symbol_);
				if (colors_.stripe.isValid())
				{
					drawStripes(painter, terminal_rect, colors_.stripe);
					painter->setBrush(Qt::NoBrush);
					drawTerminalBody(painter, terminal_rect, used_zones_, !have_symbol_);	//Draw again the outline and the details, hidden by stripes
				}
				painter->restore();

					//Draw the symbol of the terminal type (fuse, ground, led...)
				if (m_pattern->m_type_symbol_height > 0 && real_terminal_vector[i])
				{
					painter->save();
					if (fill_color_.isValid()) {
						painter->setPen(text_color_);
					}
					drawTypeSymbol(painter,
								   QRectF{0, m_pattern->m_type_symbol_y,
										  terminal_rect.width(), m_pattern->m_type_symbol_height},
								   Helpers::effectiveType(real_terminal_vector[i]->type(),
										   real_terminal_vector[i]->form()),
								   real_terminal_vector[i]->isLed());
					painter->restore();
				}

					//Draw the connections, above and under the terminal
				if (m_pattern->m_connection_length > 0) {
						//The stub of the wire of this terminal is
						//drawn above it and stands where the
						//connection would, so the connection is left
						//out -- with two wires on one terminal the
						//connection would otherwise stick out between
						//their two stubs
					const bool own_stub{QetSettings::stripWiresShown()
						&& real_terminal_vector[i]
						&& real_terminal_vector[i]->hasWire()};
						//Wires leaving at the bottom edge take the place
						//of the connection there instead
					bool upper_stub{own_stub}, lower_stub{false};
					if (own_stub && real->usesEdges())
					{
						const auto split = Helpers::splitByEdge(*real, real->wires());
						if (split.split) {
							upper_stub = !split.top.isEmpty();
							lower_stub = !split.bottom.isEmpty();
						}
					}
						//The cable replace the connection under the terminal
					drawConnections(painter, terminal_rect,
									m_pattern->m_connection_length,
										!upper_stub && !have_upper_cable,
									!lower_stub && !have_lower_cable);
				}
                    //Draw a stronger line if the current terminal have level
                    //and the current level is the first, on the height of the
                    //foot of the block, which may be drawn at the other end
                if (real_t_count > 1 && i == 0)
                {
                    painter->save();
                    pen_ = painter->pen();
                    pen_.setWidth(4);
                    pen_.setCapStyle(Qt::FlatCap);
                    painter->setPen(pen_);
                    const auto &foot_rect { m_pattern->m_terminal_rect.at(qBound(qsizetype(0), offset_, qsizetype(3))) };
                    const QPointF p1 { terminal_rect.x(), foot_rect.y() };
                        //We can't use foot_rect.bottomLeft for p2 because
                        //the returned value deviate from the true value
                        //(see Qt documentation about QRect)
                    const QPointF p2 { p1.x(), p1.y() + foot_rect.height() };
                    painter->drawLine(p1, p2);
                    painter->restore();
                }

				if(m_preview_draw)
                {
                    painter->save();
                    painter->setPen(Qt::yellow);
                    painter->drawLine(QPointF{terminal_rect.x(), terminal_rect.y() + terminal_rect.height()/2},
                                      QPointF{terminal_rect.width(), terminal_rect.y() + terminal_rect.height()/2});
                    painter->restore();
				}

                    //Draw text
                painter->save();
				if (fill_color_.isValid()) {
					painter->setPen(text_color_);
				}
                fitTextToCell(painter, terminal_rect.width(), terminals_text_orientation == Qt::Vertical);
                text_rect.setRect(0, terminals_text_y, terminal_rect.width(), terminals_text_height);
                if (terminals_text_orientation == Qt::Vertical)
                {
                    painter->translate(text_rect.bottomLeft());
                    painter->rotate(270);
                    text_rect.setRect(0, 0, text_rect.height(), text_rect.width());
                }

                const auto shared_real_terminal{real_terminal_vector[i]};
				if (shared_real_terminal && terminal_rect.width() >= 4.0) {
					drawMarkerTag(painter, text_rect, terminalNumber(shared_real_terminal->label()),
								  terminals_text_option, terminals_text_orientation == Qt::Vertical,
								  shared_real_terminal->type() == ElementData::TTSectional,
								  tag_length_);
				}
				painter->drawText(text_rect,
								  shared_real_terminal ? terminalNumber(shared_real_terminal->label()) : QString(),
								  terminals_text_option);

				if (m_preview_draw)
				{
					painter->setPen(Qt::blue);
					painter->drawRect(text_rect);
				}

				painter->restore();

					//Draw xref
				xref_rect.setRect(0, xref_text_y, terminal_rect.width(), xref_text_height);
				painter->save();
				if (fill_color_.isValid()) {
					painter->setPen(text_color_);
				}
				fitTextToCell(painter, terminal_rect.width(), xref_text_orientation == Qt::Vertical);
				auto xref_string = shared_real_terminal->xref();
				auto xref_option_{xref_text_option};
				if (xref_one_line && xrefs_.contains(xref_string)
					&& QFontMetricsF{xref_font_}.horizontalAdvance(xref_string)
							<= xref_text_height - 2) {
					painter->setFont(xref_font_);
					xref_option_.setWrapMode(QTextOption::NoWrap);
				}
				if (xref_text_orientation == Qt::Vertical)
				{
					painter->translate(xref_rect.bottomLeft());
					painter->rotate(270);
					xref_rect.setRect(0, 0, xref_rect.height(), xref_rect.width());
				}

				QTransform transform;
				transform.translate(x_offset, 0);

				if (xref_text_orientation == Qt::Vertical)
				{
					transform.translate(0, xref_text_y + xref_text_height);
					transform.rotate(270);
				}

				const auto mapped_xref_text_rect = transform.mapRect(painter->boundingRect(xref_rect, xref_string, xref_option_));
				if (!xref_string.isEmpty()) {
					m_xref_rects.append({mapped_xref_text_rect, physical_index, i});
				}
				if (m_united_xref_text_rect.isNull()) {
					m_united_xref_text_rect = mapped_xref_text_rect;
				} else {
					m_united_xref_text_rect = m_united_xref_text_rect.united(mapped_xref_text_rect);
				}

					//if mouse hover the xref text, draw it in blue to advise user the xref is clickable.
				if (!m_mouse_hover_pos.isNull() && mapped_xref_text_rect.contains(m_mouse_hover_pos)) {
					painter->setPen(Qt::blue);
					m_hovered_xref.physical = physical_index;
					m_hovered_xref.real = i;
				}

				painter->drawText(xref_rect, xref_string, xref_option_);

				if (m_preview_draw)
				{
					painter->setPen(Qt::blue);
					painter->drawRect(xref_rect);
				}
				painter->restore();

                    //Add bridge anchor
                if (shared_real_terminal->isBridged())
                {
                    painter->save();
						//Every bar lying across this terminal gets its
						//point here: several of them run side by side,
						//one per groove, and asking for "the" bridge of a
						//terminal only ever drew one of them
					const auto bridge_list{shared_real_terminal->bridges()};
					for (auto *bridge_ : bridge_list)
					{
						const QScopedPointer<AbstractBridgeInterface> holder{bridge_};
						if (!bridge_) {
							continue;
						}
                        const auto x_anchor{terminal_rect.width()/2};
							//Which groove the bar sits in is the bridge's
							//own: two bars lying across the same terminals
							//run side by side, one per groove
                        const auto track_ = qBound(1, bridge_->track(), 4) - 1;
                        const auto y_anchor {m_pattern->m_bridge_point_y_offset[track_]};
                        const auto radius_anchor{m_pattern->m_bridge_point_d/2};

						painter->setBrush(Qt::SolidPattern);
						painter->drawEllipse(QPointF(x_anchor, y_anchor),
											 radius_anchor, radius_anchor);

						auto anchor_points{bridges_anchor_points.value(bridge_->uuid())};
						anchor_points.append(QPointF(x_offset + x_anchor, y_anchor));
						bridges_anchor_points.insert(bridge_->uuid(), anchor_points);
					}
					painter->restore();
				}

                    //Move painter pos to next drawing
                painter->translate(terminal_rect.width(),0);
                x_offset += terminal_rect.width();
            }

				//Separator plate after the physical terminal : a thick line
				//on the full height of the terminal, after its last level
			const bool separator_after_ = std::any_of(real_terminal_vector.cbegin(), real_terminal_vector.cend(),
													  [](const QSharedPointer<AbstractRealTerminalInterface> &real_t) {
				return real_t && real_t->hasSeparatorAfter();
			});
			if (separator_after_ && real_t_count > 0 && offset_ >= 0 && offset_ < 4)
			{
				const auto &rect_{m_pattern->m_terminal_rect.at(offset_)};
				painter->save();
				QPen separator_pen_{painter->pen()};
				separator_pen_.setColor(Qt::black);
				separator_pen_.setWidthF(3);
				separator_pen_.setCapStyle(Qt::FlatCap);
				painter->setPen(separator_pen_);
				painter->drawLine(QPointF{0, rect_.top() - 3}, QPointF{0, rect_.top() + rect_.height() + 3});
				painter->restore();
			}

				//End stop after the physical terminal : a black bar, wider
				//and longer than the separator plate, so the two never
				//look alike (issue #2136)
			const bool end_stop_after_ = std::any_of(real_terminal_vector.cbegin(), real_terminal_vector.cend(),
													 [](const QSharedPointer<AbstractRealTerminalInterface> &real_t) {
				return real_t && real_t->hasEndStopAfter();
			});
			if (end_stop_after_ && real_t_count > 0 && offset_ >= 0 && offset_ < 4)
			{
				const auto &rect_{m_pattern->m_terminal_rect.at(offset_)};
				painter->save();
				painter->setPen(Qt::NoPen);
				painter->setBrush(Qt::black);
				painter->drawRect(QRectF{-3, rect_.top() - 4, 6, rect_.height() + 8});
				painter->restore();
			}
			physical_index++;
        }
        painter->restore();

			//Draw the bridges
		for (const auto &points_ : std::as_const(bridges_anchor_points))
		{
			painter->save();
			auto pen_{painter->pen()};
			pen_.setWidth(2);
			painter->setPen(pen_);
			painter->drawPolyline(QPolygonF(points_));
			painter->restore();
		}

			//Draw the cables
		painter->save();
		auto cable_pen{painter->pen()};
		cable_pen.setColor(Qt::black);
		cable_pen.setWidth(1);
		painter->setPen(cable_pen);
		painter->setFont(m_pattern->font());
		painter->setBrush(Qt::NoBrush);
		Helpers::drawCables(painter, cable_cells, *m_pattern, false,
							Helpers::wiresBottom(wire_cells, *m_pattern));
		Helpers::drawCables(painter, upper_cables, *m_pattern, true,
							-Helpers::wiresTop(wire_cells, *m_pattern));
			//The wires which end at the strip are drawn above it, in
			//the same pen the cables are drawn with below it
		Helpers::drawWires(painter, wire_cells, *m_pattern);
		painter->restore();
		paintCableDetails(painter);
	}
}

/**
 * @brief TerminalStripDrawer::cableDetails
 * @param width : the width of the drawing the lines stand under
 * @return the lines written under the plan about its cables, one cable
 * after the other in the order of the terminals and each of them once ;
 * nothing unless the user wants them
 */
QStringList TerminalStripDrawer::cableDetails(qreal width) const
{
	QStringList lines;
	if (!m_strip || !m_pattern || m_pattern->m_cable_wire_length <= 0
		|| !QetSettings::stripCableDetailsShown()) {
		return lines;
	}
	QSet<QString> known;
	for (const auto &physical_t : m_strip->physicalTerminal())
	{
		for (const auto &real_t : physical_t->realTerminals())
		{
			if (!real_t) {
				continue;
			}
			for (const auto &cable : real_t->cableConnections())
			{
				if (known.contains(cable.key())) {
					continue;
				}
				known.insert(cable.key());
				const auto details = real_t->cableDetails(cable.uuid);
				if (!details.isEmpty()) {
					lines << QStringLiteral("%1: %2").arg(
						cable.name, details.join(QStringLiteral(", ")));
				}
			}
		}
	}
		//Wide enough to read under a strip of a few terminals
	constexpr qreal readable{350};
	return brokenToWidth(lines, QFontMetricsF{detailsFont(m_pattern->font())},
						 qMax(width, readable));
}

///Room between a plan and the list of its cables
constexpr qreal cable_details_gap{8};

void TerminalStripDrawer::paintCableDetails(QPainter *painter) const
{
	const QRectF drawing{drawingRect()};
	const auto lines = cableDetails(drawing.width());
	if (lines.isEmpty()) {
		return;
	}
	const QFont font{detailsFont(m_pattern->font())};
	const QFontMetricsF metrics{font};
	painter->save();
	painter->setFont(font);
	painter->setPen(Qt::black);
	QRectF line_rect{drawing.left(), drawing.bottom() + cable_details_gap,
					 0, metrics.height()};
	for (const QString &line : lines)
	{
		line_rect.setWidth(metrics.horizontalAdvance(line) + 2);
		painter->drawText(line_rect, Qt::AlignLeft | Qt::AlignVCenter, line);
		line_rect.translate(0, metrics.height());
	}
	painter->restore();
}

/**
 * @brief TerminalStripDrawer::boundingRect
 * @return the room of the plan, the list of its cables included
 */
QRectF TerminalStripDrawer::boundingRect() const
{
	QRectF rect{drawingRect()};
	const auto lines = cableDetails(rect.width());
	if (!lines.isEmpty())
	{
		const QFontMetricsF metrics{detailsFont(m_pattern->font())};
		qreal width{rect.width()};
		for (const QString &line : lines) {
			width = qMax(width, metrics.horizontalAdvance(line) + 2);
		}
		rect.setWidth(width);
		rect.setHeight(rect.height() + cable_details_gap
					   + lines.size() * metrics.height());
	}
	return rect;
}

QRectF TerminalStripDrawer::drawingRect() const
{
	if (m_pattern && m_draw_style != TerminalStripLayoutPattern::DrawStyle::Schematic) {
		return Realistic::boundingRect(m_strip.data(), *m_pattern);
	}

	QRectF rect_{0, 0, width(), height()};

	if (m_pattern)
	{
		qreal extra_bottom{0};

			//The connections are drawn above and under the terminals
		if (m_pattern->m_connection_length > 0)
		{
			const auto length_{m_pattern->m_connection_length};
			qreal top_{0};
			for (const auto &terminal_rect : std::as_const(m_pattern->m_terminal_rect)) {
				top_ = std::min(top_, terminal_rect.top() - length_);
			}
			rect_.setTop(top_);
			extra_bottom = length_;
		}

			//The cables are drawn under the terminals
		QVector<Helpers::WireCell> wire_cells;
		qreal wires_bottom{0};
		if (m_strip && m_pattern->m_cable_wire_length > 0)
		{
			wire_cells = wireCells(*m_strip, *m_pattern);
			bool have_cable{false};
			for (const auto &physical_t : m_strip->physicalTerminal())
			{
				for (const auto &real_t : physical_t->realTerminals())
				{
					if (real_t && real_t->cableConnections().size()
						> Helpers::upperCableCount(*m_strip, *real_t)) {
						have_cable = true;
						break;
					}
				}
				if (have_cable) {
					break;
				}
			}

				//The boxes of the cables stand past the wires which leave
				//the strip at its bottom edge
			wires_bottom = Helpers::wiresBottom(wire_cells, *m_pattern);
			if (have_cable)
			{
					//4 is the diameter of the circle at the end of the wires.
					//A box standing in the way of another one is drawn lower
					//than the end zone, and the room for it is reserved too
					//(same rule, same cells as the drawing) or it is cut off
				extra_bottom = std::max(extra_bottom,
										m_pattern->m_cable_wire_length
										+ std::max<qreal>(0, m_pattern->m_cable_length)
										+ std::max<qreal>(0, m_pattern->m_cable_end_length)
										+ 4
										+ Helpers::cableBoxesExtraDepth(
											cableCells(*m_strip, *m_pattern),
											*m_pattern, wires_bottom));
			}
			extra_bottom = std::max(extra_bottom,
									wires_bottom - rect_.bottom());
		}

			//The wires are drawn above the terminals : the room they
			//need is reserved above the drawing or their top is cut off
		rect_.setBottom(rect_.bottom() + extra_bottom);
		if (m_strip && m_pattern->m_cable_wire_length > 0)
		{
			const auto top = Helpers::wiresTop(wire_cells, *m_pattern);
			rect_.setTop(qMin(rect_.top(), top));
			rect_ = rect_.united(Helpers::upperCableBounds(
				cableCells(*m_strip, *m_pattern, true), *m_pattern, -top));
		}
		if (m_strip) {
			rect_ = rect_.united(Helpers::coreTargetBoxBounds(
				cableCells(*m_strip, *m_pattern), *m_pattern, wires_bottom));
		}

			//The PE symbol beside a ring which goes to PE stands past
			//the right edge of the strip when that cable is the last
			//one: the room for it, or it is drawn over the border
		if (m_strip)
		{
			for (const auto &cell : cableCells(*m_strip, *m_pattern)) {
				if (cell.shield_to_pe) {
					rect_.setWidth(rect_.width()
								   + Helpers::pe_symbol_room);
					break;
				}
			}
		}
	}

	return rect_;
}

/**
 * @brief TerminalStripDrawer::bodyRect
 * @return the strip itself -- the header and the terminals -- without
 * the room around it for the wires and the cables
 */
QRectF TerminalStripDrawer::bodyRect() const
{
	if (m_pattern && m_draw_style != TerminalStripLayoutPattern::DrawStyle::Schematic) {
		return Realistic::bodyRect(m_strip.data(), *m_pattern);
	}
	return QRectF(0, 0, width(), height());
}

void TerminalStripDrawer::setLayout(QSharedPointer<TerminalStripLayoutPattern> layout)
{
	m_pattern = layout;
}

bool TerminalStripDrawer::haveLayout() const
{
	return !m_pattern.isNull();
}

void TerminalStripDrawer::setPreviewDraw(bool draw) {
	m_preview_draw = draw;
}

/**
 * @brief TerminalStripDrawer::setDrawStyle
 * Set how the terminals are drawn (schematic, realistic...).
 * The values used by each style come from the layout.
 */
void TerminalStripDrawer::setDrawStyle(TerminalStripLayoutPattern::DrawStyle style) {
	m_draw_style = style;
}

TerminalStripLayoutPattern::DrawStyle TerminalStripDrawer::drawStyle() const {
	return m_draw_style;
}

/**
 * @brief TerminalStripDrawer::xrefAt
 * @param pos : position in the coordinates of the item
 * @return the physical and real index of the terminal whose xref zone
 * (drawn by the last call of paint()) contains @a pos, or -1 if none.
 */
hoverTerminal TerminalStripDrawer::xrefAt(const QPointF &pos) const
{
	for (const auto &xref_rect : m_xref_rects) {
		if (xref_rect.rect.contains(pos)) {
			return hoverTerminal{xref_rect.physical, xref_rect.real};
		}
	}
	return hoverTerminal{};
}

void TerminalStripDrawer::setMouseHoverPos(const QPointF &pos)
{
	m_last_mouse_pos_in_xrefs_rect = m_united_xref_text_rect.contains(m_mouse_hover_pos);
	m_mouse_hover_pos = pos;
}

/**
 * @brief TerminalStripDrawer::mouseHoverXref
 * @return True if the mouse position (given through the function setMouseHoverPos)
 * hover the rect of a xref.
 */
bool TerminalStripDrawer::mouseHoverXref() const {
	return m_united_xref_text_rect.contains(m_mouse_hover_pos);
}

bool TerminalStripDrawer::needUpdate()
{
	if (mouseHoverXref()) {
		return true;
	} else if (m_last_mouse_pos_in_xrefs_rect) {
		return true;
	}
	return false;
}

/**
 * @brief TerminalStripDrawer::hoveredXref
 * @return the current terminal hovered by the mouse
 * in the xref bounding rectangle
 */
hoverTerminal TerminalStripDrawer::hoveredXref() const
{
	return m_hovered_xref;
}

/**
 * @brief TerminalStripDrawer::xrefRects
 * @return the rectangle of every xref text drawn by the last call
 * of paint(), in the coordinates of the painter.
 */
QVector<XrefRect> TerminalStripDrawer::xrefRects() const
{
	return m_xref_rects;
}

qreal TerminalStripDrawer::height() const
{
	if (m_pattern)
	{
		auto height_{m_pattern->m_header_rect.y() + m_pattern->m_header_rect.height()};

		height_ = std::max(height_, m_pattern->m_spacer_rect.y() + m_pattern->m_spacer_rect.height());

		for (const auto &rect : m_pattern->m_terminal_rect) {
			height_ = std::max(height_, rect.y() + rect.height());
		}

		return height_;
	}

	return 0;
}

qreal TerminalStripDrawer::width() const
{
    if (m_pattern)
    {
        qreal width_{m_pattern->m_header_rect.width() + m_pattern->m_spacer_rect.width()};

		if (m_strip)
		{
			//Loop over physical terminals
			for (const auto &physical_t : m_strip->physicalTerminal())
			{
				//Get the good offset according to how many level have the current physical terminal
				const QVector<QSharedPointer<AbstractRealTerminalInterface>> real_terminal_vector{physical_t->realTerminals()};
				const auto real_t_count{real_terminal_vector.size()};

				//Loop over real terminals
				for (auto i=0 ; i<real_t_count ; ++i)
				{
					const auto index_ = levelSlot(*m_strip, real_t_count, i);
					if (index_ >= 4) {
						break;
					}

					width_ += terminalRect(*m_pattern, index_, real_terminal_vector[i]).width();
				}
			}
		}

		return width_;
	}

	return 0;
}

/**
 * @brief SectionStrip::SectionStrip
 * @param strip : the strip whose terminals are read
 * @param first : index of the first physical terminal of the part
 * @param count : how many terminals the part holds, -1 for all of them
 */
SectionStrip::SectionStrip(const QSharedPointer<AbstractTerminalStripInterface> &strip,
						   int first, int count) :
	m_strip(strip),
	m_first(first),
	m_count(count)
{}

QString SectionStrip::installation() const
{
	return m_strip ? m_strip->installation() : QString();
}

QString SectionStrip::location() const
{
	return m_strip ? m_strip->location() : QString();
}

QString SectionStrip::name() const
{
	return m_strip ? m_strip->name() : QString();
}

bool SectionStrip::cableAbove(const QString &key) const
{
	return m_strip ? m_strip->cableAbove(key) : false;
}

/**
 * @brief SectionStrip::shieldsToPe
 * The cables of the whole strip whose shield goes to PE: the cells of a
 * cable all fall into one part, so the answer is the same in every part
 * and only the cells which stand in this part are marked with it.
 * @return the cables of the strip whose shield does not land on a
 * terminal of it
 */
ShieldedCables SectionStrip::shieldsOf() const
{
	return m_strip ? m_strip->shieldsOf() : ShieldedCables();
}

/**
 * @brief SectionStrip::levelsReversed
 * @return whether the strip this part is cut from asks for the levels
 * of a multi-level terminal to be drawn highest first, from the left
 */
bool SectionStrip::levelsReversed() const
{
	return m_strip && m_strip->levelsReversed();
}

/**
 * @brief SectionStrip::physicalTerminal
 * The terminals of the part, taken from the strip in the order they
 * stand: nothing when the part stands past the end of the strip.
 * @return the terminals this part of the strip is drawn with
 */
QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> SectionStrip::physicalTerminal() const
{
	QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> vector_;
	if (!m_strip) {
		return vector_;
	}

	const auto all_{m_strip->physicalTerminal()};
	const int first_{std::max(m_first, 0)};
	const int count_{m_count < 0 ? int(all_.size()) - first_ : m_count};
	for (int i = first_ ; i < first_ + count_ && i < all_.size() ; ++i) {
		vector_ << all_.at(i);
	}

	return vector_;
}

namespace {

/**
 * @brief The KnownTerminal class
 * A terminal which answers each question about its wires and cables once
 * from the project and then from memory: they are looked for through the
 * drawing, and finding where a long strip breaks asks for them again for
 * every number of terminals tried.
 */
class KnownTerminal : public AbstractRealTerminalInterface
{
	public:
		explicit KnownTerminal(
				const QSharedPointer<AbstractRealTerminalInterface> &real) :
			m_real{real}
		{}

		QString label() const override {return m_real->label();}
		bool isBridged() const override {return m_real->isBridged();}
		AbstractBridgeInterface *bridge() const override
		{return m_real->bridge();}
		QVector<AbstractBridgeInterface *> bridges() const override
		{return m_real->bridges();}
		ElementData::TerminalType type() const override
		{return m_real->type();}
		ElementData::TerminalForm form() const override
		{return m_real->form();}
		bool isLed() const override {return m_real->isLed();}
		bool isShield() const override {return m_real->isShield();}
		QColor color() const override {return m_real->color();}
		QColor stripeColor() const override {return m_real->stripeColor();}
		qreal widthMm() const override {return m_real->widthMm();}
		QString catalogEntry() const override {return m_real->catalogEntry();}
		bool hasSeparatorAfter() const override
		{return m_real->hasSeparatorAfter();}
		bool hasEndStopAfter() const override
		{return m_real->hasEndStopAfter();}
		int stage() const override {return m_real->stage();}

		QString xref() const override
		{return once(m_xref, [this] {return m_real->xref();});}
		QString cable() const override
		{return once(m_cable, [this] {return m_real->cable();});}
		QString cableWire() const override
		{return once(m_cable_wire, [this] {return m_real->cableWire();});}
		QVector<CableConnection> cableConnections() const override
		{
			return once(m_connections,
						[this] {return m_real->cableConnections();});
		}
		QVector<QString> cableTarget() const override
		{return once(m_target, [this] {return m_real->cableTarget();});}
		QVector<QString> cableTarget(const QUuid &uuid) const override
		{
			return once(m_targets[uuid],
						[&] {return m_real->cableTarget(uuid);});
		}
		QStringList cableCoreTargets(const QString &name, const QUuid &uuid,
									 int slot) const override
		{
			return once(m_core_targets[{{name, uuid}, slot}], [&] {
				return m_real->cableCoreTargets(name, uuid, slot);
			});
		}
		QStringList cableDetails(const QUuid &uuid) const override
		{
			return once(m_details[uuid],
						[&] {return m_real->cableDetails(uuid);});
		}
		QVector<Wire> wires() const override
		{return once(m_wires, [this] {return m_real->wires();});}
		int clampingPointCount() const override
		{return once(m_points, [this] {return m_real->clampingPointCount();});}
		bool hasWire() const override
		{return once(m_has_wire, [this] {return m_real->hasWire();});}
		bool usesEdges() const override
		{return once(m_uses_edges, [this] {return m_real->usesEdges();});}

	private:
		template<typename T, typename Ask>
		static T once(std::optional<T> &known, const Ask &ask)
		{
			if (!known) {
				known = ask();
			}
			return *known;
		}

		QSharedPointer<AbstractRealTerminalInterface> m_real;
		mutable std::optional<QString> m_xref, m_cable, m_cable_wire;
		mutable std::optional<QVector<CableConnection>> m_connections;
		mutable std::optional<QVector<QString>> m_target;
		mutable QHash<QUuid, std::optional<QVector<QString>>> m_targets;
		mutable QHash<QPair<QPair<QString, QUuid>, int>,
					  std::optional<QStringList>> m_core_targets;
		mutable QHash<QUuid, std::optional<QStringList>> m_details;
		mutable std::optional<QVector<Wire>> m_wires;
		mutable std::optional<int> m_points;
		mutable std::optional<bool> m_has_wire, m_uses_edges;
};

///A block of KnownTerminal
class KnownPhysicalTerminal : public AbstractPhysicalTerminalInterface
{
	public:
		explicit KnownPhysicalTerminal(
				const QSharedPointer<AbstractPhysicalTerminalInterface> &block)
		{
			for (const auto &real_ : block->realTerminals()) {
				m_terminals << (real_
						? QSharedPointer<AbstractRealTerminalInterface>(
							new KnownTerminal(real_))
						: real_);
			}
		}
		QVector<QSharedPointer<AbstractRealTerminalInterface>>
		realTerminals() const override {return m_terminals;}

	private:
		QVector<QSharedPointer<AbstractRealTerminalInterface>> m_terminals;
};

///The strip as it is now, made of KnownTerminal: for one piece of work,
///never kept
class KnownStrip : public AbstractTerminalStripInterface
{
	public:
		explicit KnownStrip(
				const QSharedPointer<AbstractTerminalStripInterface> &strip) :
			m_strip{strip},
			m_shields{strip->shieldsOf()},
			m_reversed{strip->levelsReversed()}
		{
			for (const auto &block_ : strip->physicalTerminal()) {
				m_blocks << QSharedPointer<AbstractPhysicalTerminalInterface>(
								new KnownPhysicalTerminal(block_));
			}
		}
		QString installation() const override
		{return m_strip->installation();}
		QString location() const override {return m_strip->location();}
		QString name() const override {return m_strip->name();}
		bool cableAbove(const QString &key) const override
		{
			const auto it_ = m_above.constFind(key);
			return it_ != m_above.constEnd()
					? *it_ : *m_above.insert(key, m_strip->cableAbove(key));
		}
		ShieldedCables shieldsOf() const override {return m_shields;}
		bool levelsReversed() const override {return m_reversed;}
		QVector<QSharedPointer<AbstractPhysicalTerminalInterface>>
		physicalTerminal() const override {return m_blocks;}

	private:
		QSharedPointer<AbstractTerminalStripInterface> m_strip;
		ShieldedCables m_shields;
		bool m_reversed;
		mutable QHash<QString, bool> m_above;
		QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> m_blocks;
};

} //End anonymous namespace

/**
 * @brief sizeOfPart
 * The size the drawing of the terminals [@p first, @p first + @p count)
 * of @p strip takes in the given style, header and texts included. The
 * list of the cables counts in the height only : its lines are broken to
 * the width of the drawing, but not narrower than they can be read, and
 * fewer terminals would not make them so.
 */
static QSizeF sizeOfPart(const QSharedPointer<AbstractTerminalStripInterface> &strip,
						 const QSharedPointer<TerminalStripLayoutPattern> &pattern,
						 TerminalStripLayoutPattern::DrawStyle style,
						 int first, int count)
{
	const auto part_{QSharedPointer<SectionStrip>::create(strip, first, count)};
	TerminalStripDrawer drawer_{part_, pattern};
	drawer_.setDrawStyle(style);
	return {drawer_.drawingRect().width(), drawer_.boundingRect().height()};
}

/**
 * @brief countForHeight
 * @return how many of the @p count terminals from @p first on are drawn
 * together to be at most @p max_height high. Cut as near the middle as
 * both halves fit, else as late as the first part fits. A part has no
 * less than a third of the terminals, or few_terminals of a long strip:
 * cables close together can be too high however few they are, and then all
 * of @p count stay together.
 */
static int countForHeight(const QSharedPointer<AbstractTerminalStripInterface> &strip,
						  const QSharedPointer<TerminalStripLayoutPattern> &pattern,
						  TerminalStripLayoutPattern::DrawStyle style,
						  int first, int count, qreal max_height)
{
	const auto fits_ = [&](int from_, int size_) {
		return sizeOfPart(strip, pattern, style, from_, size_).height()
				<= max_height;
	};
	if (count < 2 || fits_(first, count)) {
		return count;
	}
	constexpr int few_terminals{5};
	const int third_{qMax(1, (count + 2) / 3)};
	const int least_{qMin(third_, few_terminals)};
	const int middle_{(count + 1) / 2};
	if (fits_(first, middle_) && fits_(first + middle_, count - middle_)) {
		return middle_;
	}
	int most_{least_};
	if (fits_(first, least_))
	{
			//More terminals are seldom lower: halving finds the most
			//which fit in a few tries, where trying each number takes
			//seconds for a strip of some hundred terminals
		for (int past_{count - third_ + 1} ; past_ - most_ > 1 ;)
		{
			const int size_{most_ + (past_ - most_) / 2};
			(fits_(first, size_) ? most_ : past_) = size_;
		}
	}
	else
	{
			//They can be: the list of the cables has fewer lines under a
			//wider part
		const int step_{qMax(1, count / 64)};
		most_ = count - third_;
		while (most_ > least_ && !fits_(first, most_)) {
			most_ -= step_;
		}
		if (most_ <= least_) {
			return count;
		}
	}
	if (most_ < third_ || !fits_(first + most_, count - most_)) {
		return most_;
	}
		//Two parts do: the fewest in the first of them, then as near the
		//middle as that
	int fewest_{most_};
	for (int below_{third_ - 1} ; fewest_ - below_ > 1 ;)
	{
		const int size_{below_ + (fewest_ - below_) / 2};
		(fits_(first + size_, count - size_) ? fewest_ : below_) = size_;
	}
	const int half_{qBound(fewest_, middle_, most_)};
	return fits_(first, half_) && fits_(first + half_, count - half_)
			? half_ : most_;
}

/**
 * @brief calculateSections
 * @param strip : the strip to break into parts
 * @param pattern : the layout the parts are drawn with
 * @param style : the drawing style the width is worked out for
 * @param max_width : the width a part does not exceed, in pixels
 * @param max_height : the height a part does not exceed when fewer
 * terminals help (countForHeight()), 0 when the height does not count
 * @param first : the first terminal the parts are made of
 * @param count : how many terminals from there on, -1 for all of them
 * @return how the terminals of @a strip fall into parts: the break
 * falls after the last whole terminal which fits, and a terminal wider
 * than @a max_width gets a part of its own. A strip which fits is one
 * part of all its terminals.
 */
QVector<StripSection> calculateSections(
		const QSharedPointer<AbstractTerminalStripInterface> &strip,
		const QSharedPointer<TerminalStripLayoutPattern> &pattern,
		TerminalStripLayoutPattern::DrawStyle style,
		qreal max_width, qreal max_height, int first, int count)
{
	QVector<StripSection> sections_;
	if (!strip || !pattern) {
		return sections_;
	}

		//The end of the terminals the parts are made of
	const int known_count_{int(strip->physicalTerminal().size())};
	const int total_{count < 0 ? known_count_
							   : qMin(known_count_, first + count)};
	if (total_ <= first) {
		return sections_;
	}
	if (max_width <= 0 && max_height <= 0) {
			//No break asked for: one part of all of them
		sections_ << StripSection{first, total_ - first};
		return sections_;
	}

	const QSharedPointer<AbstractTerminalStripInterface> known_{
		new KnownStrip(strip)};
	int first_{first};
	while (first_ < total_)
	{
		int count_{max_width > 0 ? 1 : total_ - first_};
		while (first_ + count_ < total_
			   && sizeOfPart(known_, pattern, style, first_, count_ + 1).width()
				  <= max_width) {
			++count_;
		}
		if (max_height > 0) {
			count_ = countForHeight(known_, pattern, style, first_, count_,
									max_height);
		}
		sections_ << StripSection{first_, count_};
		first_ += count_;
	}

	return sections_;
}

} //End namespace TerminalStripDrawer
