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
#include "qetunits.h"

#include <QFont>
#include <QHash>
#include <QFontMetricsF>

namespace {
	/// CSS pixels per point, as in the em size of a font set in points
	constexpr qreal pxPerPoint = 96.0 / 72.0;
}

/**
	@brief QetUnits::isoLineWidthsMm
	@return the line widths of ISO 128-20 offered as presets, in mm
*/
QList<qreal> QetUnits::isoLineWidthsMm()
{
	return {0.18, 0.25, 0.35, 0.5, 0.7, 1.0};
}

/**
	@brief QetUnits::isoLineSeriesMm
	@return the line widths of the series of ISO 128-20, in mm
*/
QList<qreal> QetUnits::isoLineSeriesMm()
{
	return {0.13, 0.18, 0.25, 0.35, 0.5, 0.7, 1.0, 1.4, 2.0};
}

/**
	@brief QetUnits::capHeightRatio
	Measured on \\p font at a large pixel size, so hinting does not
	round it. The measure builds a font and its metrics, and texts are
	measured in loops, so the ratio is kept for each family, style, weight,
	slant and stretch. Used from the main thread only, like the fonts of
	the drawing: the cache is not locked.
	@param font
	@return the cap height as a fraction of the em, 0.7 if the font has none
*/
qreal QetUnits::capHeightRatio(const QFont &font)
{
	static QHash<QString, qreal> cache;
	const QString key = QStringLiteral("%1|%2|%3|%4|%5")
			.arg(font.family(), font.styleName())
			.arg(int(font.weight()))
			.arg(int(font.style()))
			.arg(font.stretch());
	const auto cached = cache.constFind(key);
	if (cached != cache.constEnd())
		return cached.value();

	constexpr int measure_px = 1000;
	QFont f(font);
	f.setPixelSize(measure_px);
	const qreal measured = QFontMetricsF(f).capHeight() / measure_px;
	const qreal ratio = measured > 0 ? measured : 0.7;
	cache.insert(key, ratio);
	return ratio;
}

/**
	@brief QetUnits::pointsToTextMm
	em_px = pt * 96 / 72, h_mm = em_px * capHeightRatio / px_per_mm
	@param pt
	@param font
	@param px_per_mm : of the project, QETProject::pxPerMm()
	@return h in mm
*/
qreal QetUnits::pointsToTextMm(qreal pt, const QFont &font, qreal px_per_mm)
{
	return pointsToTextPx(pt, font) / px_per_mm;
}

/**
	@brief QetUnits::fontEmPx
	The em of \p font in scene px, at 96 dpi like pointsToTextMm(): its
	point size times 96 / 72, or its pixel size if it is set in px.
	@param font
	@return the em in px, 0 if the font has neither size
*/
qreal QetUnits::fontEmPx(const QFont &font)
{
	if (font.pointSizeF() > 0) return font.pointSizeF() * pxPerPoint;
	return qMax(0, font.pixelSize());
}

/**
	@brief QetUnits::pointsToTextPx
	em_px = pt * 96 / 72, h_px = em_px * capHeightRatio: the text height
	in scene px, which does not depend on the scale of the project.
	@param pt
	@param font
	@return h in px
*/
qreal QetUnits::pointsToTextPx(qreal pt, const QFont &font)
{
	return pt * pxPerPoint * capHeightRatio(font);
}

/**
	@brief QetUnits::textMmToPoints
	The inverse of pointsToTextMm(), not rounded.
	@param mm
	@param font
	@param px_per_mm : of the project, QETProject::pxPerMm()
	@return the point size
*/
qreal QetUnits::textMmToPoints(qreal mm, const QFont &font, qreal px_per_mm)
{
	return mm * px_per_mm / (capHeightRatio(font) * pxPerPoint);
}
