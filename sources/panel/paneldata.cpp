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
#include "paneldata.h"

#include <QDomDocument>

namespace {
QString num(double v) {return QString::number(v, 'g', 10);}

double dbl(const QDomElement &e, const char *name, double fallback = 0)
{
	bool ok = false;
	const double v = e.attribute(QLatin1String(name)).toDouble(&ok);
	return ok ? v : fallback;
}
}

QDomElement PanelHole::toXml(QDomDocument &document, const QString &tag) const
{
	QDomElement e = document.createElement(tag);
	e.setAttribute(QStringLiteral("type"), int(type));
	e.setAttribute(QStringLiteral("d1"), num(d1));
	if (d2 != 0) e.setAttribute(QStringLiteral("d2"), num(d2));
	if (r != 0) e.setAttribute(QStringLiteral("r"), num(r));
	if (x != 0) e.setAttribute(QStringLiteral("x"), num(x));
	if (y != 0) e.setAttribute(QStringLiteral("y"), num(y));
	if (angle != 0) e.setAttribute(QStringLiteral("angle"), num(angle));
	return e;
}

PanelHole PanelHole::fromXml(const QDomElement &e)
{
	PanelHole h;
	if (e.isNull()) return h;
	const int type = e.attribute(QStringLiteral("type"), QStringLiteral("1")).toInt();
	h.type = type >= Drill && type <= Slot ? Type(type) : Drill;
	h.d1 = dbl(e, "d1");
	h.d2 = dbl(e, "d2");
	h.r = dbl(e, "r");
	h.x = dbl(e, "x");
	h.y = dbl(e, "y");
	h.angle = dbl(e, "angle");
	return h;
}

QString PanelHole::kindName() const
{
	const auto n = [](double v) {return QString::number(v, 'g', 6);};
	switch (type) {
		case Thread:    return QStringLiteral("M%1").arg(n(d1));
		case Rectangle: return QStringLiteral("R%1x%2").arg(n(d1), n(d2));
		case Slot:      return QStringLiteral("L%1x%2").arg(n(d1), n(d2));
		default:        return QStringLiteral("D%1").arg(n(d1));
	}
}

bool PanelHole::operator==(const PanelHole &o) const
{
	return type == o.type && d1 == o.d1 && d2 == o.d2 && r == o.r
		&& x == o.x && y == o.y && angle == o.angle;
}

PanelPattern PanelPattern::fromXml(const QDomElement &e)
{
	PanelPattern p;
	p.variant = e.attribute(QStringLiteral("variant"));
	p.din_rail = e.attribute(QStringLiteral("din_rail")) == QLatin1String("1");
	for (QDomElement h = e.firstChildElement(QStringLiteral("hole")); !h.isNull();
		 h = h.nextSiblingElement(QStringLiteral("hole")))
		p.holes << PanelHole::fromXml(h);
	return p;
}

QString PanelData::roleName(Role role)
{
	switch (role) {
		case Surface: return QStringLiteral("surface");
		case DinRail: return QStringLiteral("din_rail");
		case Duct:    return QStringLiteral("duct");
		case Cutout:  return QStringLiteral("cutout");
		case Keepout: return QStringLiteral("keepout");
		default:      return QString();
	}
}

PanelData::Role PanelData::roleFromName(const QString &name)
{
	for (Role r : {Surface, DinRail, Duct, Cutout, Keepout})
		if (roleName(r) == name) return r;
	return None;
}

/**
	@brief PanelData::defaults
	The values a new part starts with. The profile of a 35 mm DIN rail
	(35 x 7.5 mm) is the one of EN 60715; how a rail or a duct is fixed is
	not standardised, so the fixing rows are only starting values, set in
	the dialog and in the properties of each part.
*/
PanelData PanelData::defaults(Role role)
{
	PanelData d;
	d.role = role;
	switch (role) {
		case DinRail:
			d.depth = 7.5;
			d.fixing.type = PanelHole::Thread;
			d.fixing.d1 = 5;
			d.spacing = 100;
			d.end_distance = 25;
			break;
		case Duct:
			d.depth = 60;
			d.fixing.type = PanelHole::Thread;
			d.fixing.d1 = 4;
			d.spacing = 250;
			d.end_distance = 30;
			break;
		case Cutout:
			d.cutout.type = PanelHole::Drill;
			d.cutout.d1 = 22.5;
			break;
		default:
			break;
	}
	return d;
}

bool PanelData::operator==(const PanelData &o) const
{
	return role == o.role && designation == o.designation && article == o.article
		&& mm_per_unit == o.mm_per_unit && thickness == o.thickness && origin == o.origin
		&& depth == o.depth && fixing == o.fixing && spacing == o.spacing
		&& end_distance == o.end_distance && rows == o.rows && cutout == o.cutout;
}

QDomElement PanelData::toXml(QDomDocument &document) const
{
	QDomElement e = document.createElement(QStringLiteral("panel"));
	e.setAttribute(QStringLiteral("role"), roleName(role));
	if (!designation.isEmpty()) e.setAttribute(QStringLiteral("designation"), designation);
	if (!article.isEmpty()) e.setAttribute(QStringLiteral("article"), article);
	switch (role) {
		case Surface:
			e.setAttribute(QStringLiteral("mm_per_unit"), num(mm_per_unit));
			e.setAttribute(QStringLiteral("thickness"), num(thickness));
			e.setAttribute(QStringLiteral("origin"), origin);
			break;
		case DinRail:
		case Duct:
			e.setAttribute(QStringLiteral("depth"), num(depth));
			e.setAttribute(QStringLiteral("spacing"), num(spacing));
			e.setAttribute(QStringLiteral("end_distance"), num(end_distance));
			e.setAttribute(QStringLiteral("rows"), rows);
			e.appendChild(fixing.toXml(document, QStringLiteral("fixing")));
			break;
		case Cutout:
			e.appendChild(cutout.toXml(document, QStringLiteral("cutout")));
			break;
		default:
			break;
	}
	return e;
}

PanelData PanelData::fromXml(const QDomElement &e)
{
	PanelData d;
	if (e.isNull() || e.tagName() != QLatin1String("panel")) return d;
	d.role = roleFromName(e.attribute(QStringLiteral("role")));
	if (d.role == None) return d;
	d.designation = e.attribute(QStringLiteral("designation"));
	d.article = e.attribute(QStringLiteral("article"));
	d.mm_per_unit = dbl(e, "mm_per_unit", d.mm_per_unit);
	if (d.mm_per_unit <= 0) d.mm_per_unit = PanelData().mm_per_unit;
	d.thickness = dbl(e, "thickness", d.thickness);
	d.origin = qBound(0, e.attribute(QStringLiteral("origin"), QStringLiteral("0")).toInt(), 3);
	d.depth = dbl(e, "depth");
	d.spacing = qMax(0.0, dbl(e, "spacing"));
	d.end_distance = qMax(0.0, dbl(e, "end_distance"));
	d.rows = qBound(1, e.attribute(QStringLiteral("rows"), QStringLiteral("1")).toInt(), 2);
	d.fixing = PanelHole::fromXml(e.firstChildElement(QStringLiteral("fixing")));
	d.cutout = PanelHole::fromXml(e.firstChildElement(QStringLiteral("cutout")));
	return d;
}
