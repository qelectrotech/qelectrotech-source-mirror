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
#include "panellayout.h"

#include "../ElementsCollection/elementslocation.h"
#include "../diagram.h"
#include "../diagramcontext.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"

#include <QCoreApplication>
#include <QLineF>
#include <QMap>
#include <QTransform>
#include <QtMath>

#include <algorithm>

namespace {
QRectF sceneRectOf(QetShapeItem *shape)
{
	return shape->mapToScene(shape->rect().normalized()).boundingRect();
}

QString mm(double v)
{
	return QString::number(v, 'f', 1);
}
}

/**
	@brief PanelLayout::PanelLayout
	@param surface a shape whose role is PanelData::Surface
*/
PanelLayout::PanelLayout(QetShapeItem *surface) :
	m_surface(surface)
{
	if (!m_surface) return;
	m_data = m_surface->panelData();
	if (m_data.mm_per_unit <= 0) m_data.mm_per_unit = PanelData().mm_per_unit;
	m_scene_rect = sceneRectOf(m_surface);
	m_width = m_scene_rect.width() * m_data.mm_per_unit;
	m_height = m_scene_rect.height() * m_data.mm_per_unit;
	collect();
}

QList<QetShapeItem *> PanelLayout::surfaces(Diagram *diagram)
{
	QList<QetShapeItem *> out;
	if (!diagram) return out;
	for (QGraphicsItem *item : diagram->items())
		if (auto *shape = dynamic_cast<QetShapeItem *>(item))
			if (shape->panelData().role == PanelData::Surface)
				out << shape;
	std::sort(out.begin(), out.end(), [](QetShapeItem *a, QetShapeItem *b) {
		const QRectF ra = sceneRectOf(a), rb = sceneRectOf(b);
		return qFuzzyCompare(ra.top(), rb.top()) ? ra.left() < rb.left() : ra.top() < rb.top();
	});
	return out;
}

QList<PanelPattern> PanelLayout::patternsOf(Element *element)
{
	QList<PanelPattern> out;
	if (!element) return out;
	const QDomElement patterns = element->location().xml().firstChildElement(QStringLiteral("drillingpatterns"));
	for (QDomElement p = patterns.firstChildElement(QStringLiteral("pattern")); !p.isNull();
		 p = p.nextSiblingElement(QStringLiteral("pattern")))
		out << PanelPattern::fromXml(p);
	return out;
}

double PanelLayout::infoNumber(Element *element, const QString &key)
{
	if (!element) return 0;
	return element->elementInformations().value(key).toString()
			.replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
}

QRectF PanelLayout::deviceRect(Element *element, double k)
{
	const double w = infoNumber(element, QStringLiteral("width_mm"));
	const double h = infoNumber(element, QStringLiteral("height_mm"));
	if (w <= 0 || h <= 0 || k <= 0) return element->sceneBoundingRect();
	QTransform t;
	t.translate(element->scenePos().x(), element->scenePos().y());
	t.rotate(element->rotation());
	return t.mapRect(QRectF(0, 0, w / k, h / k));
}

QString PanelLayout::name() const
{
	return m_data.designation.isEmpty() ? tr("Mounting surface") : m_data.designation;
}

QPointF PanelLayout::toMm(const QPointF &scene) const
{
	const double k = m_data.mm_per_unit;
	const QRectF r = m_scene_rect;
	switch (m_data.origin) {
		case 1:  return QPointF((scene.x() - r.left()) * k, (scene.y() - r.top()) * k);
		case 2:  return QPointF((r.right() - scene.x()) * k, (scene.y() - r.top()) * k);
		case 3:  return QPointF((r.right() - scene.x()) * k, (r.bottom() - scene.y()) * k);
		default: return QPointF((scene.x() - r.left()) * k, (r.bottom() - scene.y()) * k);
	}
}

QPointF PanelLayout::toScene(const QPointF &mm) const
{
	const double k = m_data.mm_per_unit;
	const QRectF r = m_scene_rect;
	switch (m_data.origin) {
		case 1:  return QPointF(r.left() + mm.x() / k, r.top() + mm.y() / k);
		case 2:  return QPointF(r.right() - mm.x() / k, r.top() + mm.y() / k);
		case 3:  return QPointF(r.right() - mm.x() / k, r.bottom() - mm.y() / k);
		default: return QPointF(r.left() + mm.x() / k, r.bottom() - mm.y() / k);
	}
}

QRectF PanelLayout::toSceneRect(const QRectF &mm) const
{
	return QRectF(toScene(mm.topLeft()), toScene(mm.bottomRight())).normalized();
}

/**
	@brief PanelLayout::collect
	Gather what lies on the surface and work out the holes: the fixing
	rows of rails and ducts, the drilling patterns of the screwed devices
	and the cut-outs.
*/
void PanelLayout::collect()
{
	auto *diagram = qobject_cast<Diagram *>(m_surface->scene());
	if (!diagram) return;
	const double k = m_data.mm_per_unit;

	QList<QetShapeItem *> cutouts;
	for (QGraphicsItem *item : diagram->items())
	{
		auto *shape = dynamic_cast<QetShapeItem *>(item);
		if (!shape || shape == m_surface) continue;
		const PanelData data = shape->panelData();
		if (data.isNull() || data.role == PanelData::Surface) continue;
		const QRectF r = sceneRectOf(shape);
		if (!m_scene_rect.contains(r.center())) continue;

		if (data.isLengthPart()) {
			PanelProfile p;
			p.shape = shape;
			p.data = data;
			const bool horizontal = r.width() >= r.height();
			const QPointF a = horizontal ? QPointF(r.left(), r.center().y()) : QPointF(r.center().x(), r.bottom());
			const QPointF b = horizontal ? QPointF(r.right(), r.center().y()) : QPointF(r.center().x(), r.top());
			p.start_mm = toMm(a);
			p.end_mm = toMm(b);
			p.length_mm = QLineF(p.start_mm, p.end_mm).length();
			p.width_mm = (horizontal ? r.height() : r.width()) * k;
			m_profiles << p;
		} else if (data.role == PanelData::Cutout) {
			cutouts << shape;
		} else if (data.role == PanelData::Keepout) {
			m_keepouts << QRectF(toMm(r.topLeft()), toMm(r.bottomRight())).normalized();
		}
	}
	std::sort(m_profiles.begin(), m_profiles.end(), [](const PanelProfile &a, const PanelProfile &b) {
		if (qAbs(a.start_mm.y() - b.start_mm.y()) > 0.5) return a.start_mm.y() > b.start_mm.y();
		return a.start_mm.x() < b.start_mm.x();
	});

	for (QGraphicsItem *item : diagram->items())
	{
		auto *element = dynamic_cast<Element *>(item);
		if (!element || element->parentItem()) continue;
		QRectF r = element->sceneBoundingRect();
		if (!m_scene_rect.contains(r.center())) continue;

		PanelDevice d;
		d.element = element;
		d.designation = element->actualLabel();
		d.pos_mm = toMm(element->scenePos());
		d.angle = element->rotation();
		d.width_mm = infoNumber(element, QStringLiteral("width_mm"));
		d.height_mm = infoNumber(element, QStringLiteral("height_mm"));
		d.depth_mm = infoNumber(element, QStringLiteral("depth_mm"));
		r = deviceRect(element, k);
		d.rect_mm = QRectF(toMm(r.topLeft()), toMm(r.bottomRight())).normalized();
		if (d.width_mm <= 0 || d.height_mm <= 0) {
			d.width_mm = d.rect_mm.width();
			d.height_mm = d.rect_mm.height();
		}
		d.patterns = patternsOf(element);

		for (const PanelProfile &p : std::as_const(m_profiles))
			if (p.data.role == PanelData::DinRail && sceneRectOf(p.shape).intersects(r)) {
				d.on_rail = true;
				break;
			}
			// the pattern in use: the one named in the information
			// mount_variant, else the DIN rail one on a rail, else the
			// first one with holes
		const QString chosen = element->elementInformations().value(QStringLiteral("mount_variant")).toString();
		int use = -1;
		for (int i = 0; i < d.patterns.size() && use < 0; ++i)
			if (!chosen.isEmpty() && d.patterns.at(i).variant == chosen) use = i;
		for (int i = 0; i < d.patterns.size() && use < 0; ++i)
			if (d.patterns.at(i).din_rail == d.on_rail) use = i;
		if (use >= 0) {
			d.variant = d.patterns.at(use).variant;
			d.on_rail = d.patterns.at(use).din_rail;
		}
		m_devices << d;
	}
		// reading order: top to bottom, left to right
	std::sort(m_devices.begin(), m_devices.end(), [](const PanelDevice &a, const PanelDevice &b) {
		if (qAbs(a.rect_mm.bottom() - b.rect_mm.bottom()) > 1) return a.rect_mm.bottom() > b.rect_mm.bottom();
		return a.rect_mm.left() < b.rect_mm.left();
	});

	for (const PanelProfile &p : std::as_const(m_profiles)) addProfileHoles(p);
	for (const PanelDevice &d : std::as_const(m_devices)) addDeviceHoles(d);
	for (QetShapeItem *shape : std::as_const(cutouts))
	{
		const PanelData data = shape->panelData();
		const QRectF r = sceneRectOf(shape);
		PanelHole h = data.cutout;
		const QPointF c = toMm(r.center());
		h.x = c.x();
		h.y = c.y();
			// without sizes of its own: the size it is drawn at
		if (h.d1 <= 0) h.d1 = r.width() * k;
		if ((h.type == PanelHole::Rectangle || h.type == PanelHole::Slot) && h.d2 <= 0) h.d2 = r.height() * k;
		h.source = data.designation.isEmpty() ? tr("Cut-out") : data.designation;
		addHole(h);
	}
}

/**
	@brief PanelLayout::addProfileHoles
	The fixing row of a rail or a duct: a hole at the end distance from
	each end and between them one every spacing, measured from the start;
	a part not longer than twice the end distance gets one hole in its
	middle. Two rows lie a quarter of the width either side of the centre
	line. A spacing below kMinSpacingMm (from a file or a script) is taken
	as 0, with a warning, instead of a hole every hair's breadth.
*/
void PanelLayout::addProfileHoles(const PanelProfile &p)
{
	const double L = p.length_mm;
	if (L <= 0 || p.data.fixing.d1 <= 0) return;
	const QString source = !p.data.designation.isEmpty() ? p.data.designation
						 : p.data.role == PanelData::DinRail ? tr("DIN rail") : tr("Cable duct");
	const double e = p.data.end_distance;
	double s = p.data.spacing;
	if (s > 0 && s < kMinSpacingMm) {
		m_warnings << tr("%1: a hole spacing of %2 mm is too small, only the end holes are drilled")
					  .arg(source, QString::number(s, 'g', 6));
		s = 0;
	}
	QList<double> ts;
	if (L <= 2 * e + 1e-6) {
		ts << L / 2;
	} else {
		ts << e;
		if (s > 0)
			for (double t = e + s; t < L - e - 1e-6; t += s) ts << t;
		ts << L - e;
	}
	const QPointF dir = (p.end_mm - p.start_mm) / L;
	const QPointF normal(-dir.y(), dir.x());
	QList<double> offsets;
	if (p.data.rows >= 2) offsets << -p.width_mm / 4 << p.width_mm / 4;
	else offsets << 0;
	for (double t : std::as_const(ts))
		for (double o : std::as_const(offsets)) {
			PanelHole h = p.data.fixing;
			const QPointF c = p.start_mm + dir * t + normal * o;
			h.x = c.x();
			h.y = c.y();
			h.angle = 0;
			h.source = source;
			addHole(h);
		}
}

/**
	@brief PanelLayout::addDeviceHoles
	The holes of the drilling pattern in use, turned with the device; a
	device held by a DIN rail leaves none.
*/
void PanelLayout::addDeviceHoles(const PanelDevice &d)
{
	if (d.on_rail || !d.element) return;
	const double k = m_data.mm_per_unit;
	for (const PanelPattern &p : d.patterns)
	{
		if (p.variant != d.variant) continue;
		const double rad = qDegreesToRadians(d.angle);
		const double c = qCos(rad), s = qSin(rad);
		for (PanelHole h : p.holes)
		{
				// pattern: y up; scene: y down, turned clockwise
			const double lx = h.x / k, ly = -h.y / k;
			const QPointF scene = d.element->scenePos() + QPointF(lx * c - ly * s, lx * s + ly * c);
			const QPointF at = toMm(scene);
			h.x = at.x();
			h.y = at.y();
			h.angle -= d.angle;
			h.source = d.designation;
			addHole(h);
		}
		return;
	}
}

void PanelLayout::addHole(PanelHole hole)
{
	const QString where = QStringLiteral("%1 (%2 | %3)").arg(hole.kindName(), mm(hole.x), mm(hole.y));
	if (hole.x < -1e-6 || hole.y < -1e-6 || hole.x > m_width + 1e-6 || hole.y > m_height + 1e-6) {
		m_warnings << tr("%1: hole %2 is outside the surface and is left out").arg(hole.source, where);
		return;
	}
	for (const QRectF &r : std::as_const(m_keepouts))
		if (r.contains(QPointF(hole.x, hole.y))) {
			m_warnings << tr("%1: hole %2 is in a keep-out area and is left out").arg(hole.source, where);
			return;
		}
	m_holes << hole;
}

QStringList PanelLayout::cutList() const
{
	QMap<QString, QList<double>> pieces;
	for (const PanelProfile &p : m_profiles)
	{
		QString kind = p.data.role == PanelData::DinRail
				? tr("DIN rail %1 mm").arg(mm(p.width_mm))
				: tr("Cable duct %1 x %2 mm").arg(mm(p.width_mm), mm(p.data.depth));
		if (!p.data.article.isEmpty()) kind += QStringLiteral(" (%1)").arg(p.data.article);
		pieces[kind] << p.length_mm;
	}
	QStringList out;
	for (auto it = pieces.cbegin(); it != pieces.cend(); ++it)
	{
		QList<double> lengths = it.value();
		std::sort(lengths.begin(), lengths.end(), std::greater<double>());
		QStringList parts;
		double total = 0;
		for (double l : lengths) {parts << mm(l); total += l;}
		out << tr("%1: %2 piece(s), %3 mm, total %4 mm")
				   .arg(it.key()).arg(lengths.size()).arg(parts.join(QStringLiteral(", ")), mm(total));
	}
	return out;
}
