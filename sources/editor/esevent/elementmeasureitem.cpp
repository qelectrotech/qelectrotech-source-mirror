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
#include "elementmeasureitem.h"
#include "qetapp.h"

#include <QPainter>
#include <QFontMetricsF>
#include <QtMath>
#include <QLineF>
#include <QLocale>
#include <QStyleOptionGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>

ElementMeasureItem::ElementMeasureItem(const QPointF &p1, const QPointF &p2, QGraphicsItem *parent) :
	QGraphicsItem(parent),
	m_p1(p1),
	m_p2(p2)
{
	setZValue(1000.0); // Keep on top of element graphics
	setAcceptedMouseButtons(Qt::NoButton);
	setFlag(QGraphicsItem::ItemIsSelectable, false);
	setFlag(QGraphicsItem::ItemIsMovable, false);
	setFlag(QGraphicsItem::ItemIsFocusable, false);
}

void ElementMeasureItem::setP1(const QPointF &p1)
{
	if (m_p1 == p1) return;
	prepareGeometryChange();
	m_p1 = p1;
	update();
}

void ElementMeasureItem::setP2(const QPointF &p2)
{
	if (m_p2 == p2) return;
	prepareGeometryChange();
	m_p2 = p2;
	update();
}

qreal ElementMeasureItem::lengthMM() const
{
	return QLineF(m_p1, m_p2).length() / m_px_per_mm;
}

qreal ElementMeasureItem::deltaXMM() const
{
	return qAbs(m_p2.x() - m_p1.x()) / m_px_per_mm;
}

qreal ElementMeasureItem::deltaYMM() const
{
	return qAbs(m_p2.y() - m_p1.y()) / m_px_per_mm;
}

qreal ElementMeasureItem::angleDeg() const
{
	return QLineF(m_p1, m_p2).angle();
}

/**
	@brief ElementMeasureItem::setPxPerMm
	@param px_per_mm : how many pixels make a millimetre; a value not above
	0 is ignored
*/
void ElementMeasureItem::setPxPerMm(qreal px_per_mm)
{
	if (px_per_mm <= 0 || qFuzzyCompare(m_px_per_mm, px_per_mm)) return;
	prepareGeometryChange();
	m_px_per_mm = px_per_mm;
	update();
}

/**
	@brief ElementMeasureItem::mmText
	@param mm : a length in millimetres
	@return the length with one decimal, written with the decimal separator
	of the language QElectroTech runs in
*/
QString ElementMeasureItem::mmText(qreal mm)
{
	return numberText(mm, 'f', 1);
}

/**
	@brief ElementMeasureItem::numberText
	@return @p value as QLocale::toString() writes it in the language
	QElectroTech runs in (QETApp::interfaceLanguage()), not the system's,
	with no thousands separator: 1234.5, not 1,234.5
*/
QString ElementMeasureItem::numberText(qreal value, char format, int precision)
{
	QLocale locale(QETApp::interfaceLanguage());
	locale.setNumberOptions(QLocale::OmitGroupSeparator);
	return locale.toString(value, format, precision);
}

void ElementMeasureItem::setFinished(bool finished)
{
	m_finished = finished;
	update();
}

QRectF ElementMeasureItem::boundingRect() const
{
	qreal minX = qMin(m_p1.x(), m_p2.x());
	qreal maxX = qMax(m_p1.x(), m_p2.x());
	qreal minY = qMin(m_p1.y(), m_p2.y());
	qreal maxY = qMax(m_p1.y(), m_p2.y());

	qreal margin = 60.0;
	if (scene() && !scene()->views().isEmpty()) {
		if (auto *v = scene()->views().first()) {
			qreal lod = v->transform().m11();
			if (lod > 0.001 && lod < 1.0) {
				margin = 60.0 / lod;
			}
		}
	}
	return QRectF(minX - margin, minY - margin, (maxX - minX) + 2 * margin, (maxY - minY) + 2 * margin);
}

void ElementMeasureItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
	Q_UNUSED(widget)

	painter->save();
	painter->setRenderHint(QPainter::Antialiasing, true);

	QColor cadBlue(0, 120, 215);
	QColor projColor(100, 140, 180, 180);

	qreal lod = option ? option->levelOfDetailFromTransform(painter->worldTransform()) : 1.0;
	if (lod <= 0.001) lod = 1.0;
	qreal invScale = 1.0 / lod;

	// 1. Draw dashed projection lines if diagonal
	qreal dx = qAbs(m_p2.x() - m_p1.x());
	qreal dy = qAbs(m_p2.y() - m_p1.y());
	if (dx > 4.0 && dy > 4.0) {
		QPen projPen(projColor, 1.0, Qt::DashLine);
		projPen.setCosmetic(true);
		painter->setPen(projPen);

		QPointF corner(m_p2.x(), m_p1.y());
		painter->drawLine(m_p1, corner);
		painter->drawLine(corner, m_p2);

		// Small projection labels scaling with zoom
		QString dxStr = QStringLiteral("ΔX: %1 mm").arg(mmText(deltaXMM()));
		QPointF dxMid = (m_p1 + corner) / 2.0;

		painter->save();
		painter->translate(dxMid);
		painter->scale(invScale, invScale);
		QFont projFont = painter->font();
		projFont.setPointSize(7);
		painter->setFont(projFont);
		painter->setPen(projColor);
		painter->drawText(QRectF(-40, -15, 80, 14), Qt::AlignCenter, dxStr);
		painter->restore();

		QString dyStr = QStringLiteral("ΔY: %1 mm").arg(mmText(deltaYMM()));
		QPointF dyMid = (corner + m_p2) / 2.0;

		painter->save();
		painter->translate(dyMid);
		painter->scale(invScale, invScale);
		painter->setFont(projFont);
		painter->setPen(projColor);
		painter->drawText(QRectF(5, -7, 80, 14), Qt::AlignLeft | Qt::AlignVCenter, dyStr);
		painter->restore();
	}

	// 2. Draw main dimension line
	QPen mainPen(cadBlue, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	mainPen.setCosmetic(true);
	painter->setPen(mainPen);
	painter->drawLine(m_p1, m_p2);

	// 3. Draw endpoint ticks perpendicular to line
	QLineF line(m_p1, m_p2);
	qreal angle = line.angle();
	qreal radPerp = qDegreesToRadians(angle + 90.0);
	qreal tickLen = 6.0 * invScale;
	QPointF perpOffset(tickLen * qCos(radPerp), -tickLen * qSin(radPerp));

	painter->drawLine(m_p1 - perpOffset, m_p1 + perpOffset);
	painter->drawLine(m_p2 - perpOffset, m_p2 + perpOffset);

	// Small endpoint anchor markers
	painter->setBrush(cadBlue);
	painter->drawEllipse(m_p1, 2.5 * invScale, 2.5 * invScale);
	painter->drawEllipse(m_p2, 2.5 * invScale, 2.5 * invScale);

	// 4. Draw dimension label badge at midpoint adapting dynamically to zoom
	QString labelText = QStringLiteral("%1 mm").arg(mmText(lengthMM()));

	painter->save();
	QPointF midPoint = (m_p1 + m_p2) / 2.0;
	painter->translate(midPoint);
	painter->scale(invScale, invScale);

	QFont badgeFont = painter->font();
	badgeFont.setPointSize(9);
	badgeFont.setBold(true);
	painter->setFont(badgeFont);

	QFontMetricsF fm(badgeFont);
	QRectF textRect = fm.boundingRect(labelText);
	qreal padH = 6.0;
	qreal padV = 3.0;
	qreal bw = textRect.width() + 2.0 * padH;
	qreal bh = textRect.height() + 2.0 * padV;
	QRectF badgeRect(-bw / 2.0, -bh / 2.0, bw, bh);

	// Draw rounded badge box
	painter->setPen(QPen(cadBlue, 1.0));
	painter->setBrush(QColor(255, 255, 255, 235));
	painter->drawRoundedRect(badgeRect, 3.0, 3.0);

	// Draw badge text
	painter->setPen(QColor(20, 30, 45));
	painter->drawText(badgeRect, Qt::AlignCenter, labelText);

	painter->restore();

	painter->restore();
}

