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
#include "textcolors.h"

#include <QDomDocument>
#include <QDomElement>

namespace {

	///The attribute each color is saved in
struct Entry { const char *name; QColor TextColors::*color; };
const Entry entries[] = {
	{"cable_designation", &TextColors::cable_designation},
	{"cable_texts",       &TextColors::cable_texts},
	{"cable_cores",       &TextColors::cable_cores},
	{"strip_label",       &TextColors::strip_label}};

} // namespace

/**
	@brief TextColors::chosen
	@return @p color as it is kept: opaque, and invalid for black
*/
QColor TextColors::chosen(const QColor &color)
{
	if (!color.isValid() || color.rgb() == QColor(Qt::black).rgb())
		return QColor();
	return QColor(color.rgb());
}

/**
	@brief TextColors::shown
	@return the color a text kept as @p color is drawn with
*/
QColor TextColors::shown(const QColor &color)
{
	return color.isValid() ? color : QColor(Qt::black);
}

/**
	@brief TextColors::toXml
	Add these colors to @p parent as a <text_colors> child, only the ones
	chosen; nothing when none is.
*/
void TextColors::toXml(QDomElement &parent) const
{
	if (*this == TextColors())
		return;
	QDomElement colors = parent.ownerDocument()
			.createElement(QStringLiteral("text_colors"));
	for (const Entry &entry : entries) {
		const QColor color = this->*entry.color;
		if (color.isValid())
			colors.setAttribute(QLatin1String(entry.name), color.name());
	}
	parent.appendChild(colors);
}

/**
	@brief TextColors::fromXml
	@return the colors of the <text_colors> child of @p parent; one that is
	missing or is no color is black
*/
TextColors TextColors::fromXml(const QDomElement &parent)
{
	const QDomElement xml =
			parent.firstChildElement(QStringLiteral("text_colors"));
	TextColors colors;
	for (const Entry &entry : entries)
		colors.*entry.color =
				chosen(QColor(xml.attribute(QLatin1String(entry.name))));
	return colors;
}

bool TextColors::operator==(const TextColors &other) const
{
	for (const Entry &entry : entries)
		if (this->*entry.color != other.*entry.color)
			return false;
	return true;
}
