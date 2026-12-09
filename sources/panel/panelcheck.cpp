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
#include "panelcheck.h"

#include "panelbuilder.h"
#include "panellayout.h"
#include "panelwiring.h"
#include "../TerminalStrip/terminalstrip.h"
#include "../diagram.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"

#include <QHash>
#include <QLineF>
#include <QSet>

#include <cmath>

namespace {

QString num(double v)
{
	return QString::number(v, 'f', 1);
}

	/// the outline of a rail or a duct on its surface, mm
QRectF profileRect(const PanelProfile &p)
{
	const double half = p.width_mm / 2;
	const QPointF s = p.start_mm, e = p.end_mm;
	const bool horizontal = qAbs(e.x() - s.x()) >= qAbs(e.y() - s.y());
	return horizontal
			? QRectF(QPointF(qMin(s.x(), e.x()), s.y() - half), QPointF(qMax(s.x(), e.x()), s.y() + half))
			: QRectF(QPointF(s.x() - half, qMin(s.y(), e.y())), QPointF(s.x() + half, qMax(s.y(), e.y())));
}

	/// two outlines share more than a hair (0.5 mm) in both directions
bool clash(const QRectF &a, const QRectF &b)
{
	const QRectF i = a.normalized().intersected(b.normalized());
	return i.width() > 0.5 && i.height() > 0.5;
}

	/// the gap between two rectangles, 0 when they touch or overlap
double gap(const QRectF &a, const QRectF &b)
{
	const double dx = qMax(0.0, qMax(a.left() - b.right(), b.left() - a.right()));
	const double dy = qMax(0.0, qMax(a.top() - b.bottom(), b.top() - a.bottom()));
	return std::hypot(dx, dy);
}

QString overlap(const QRectF &a, const QRectF &b)
{
	const QRectF i = a.normalized().intersected(b.normalized());
	return QStringLiteral("%1 x %2 mm").arg(num(i.width()), num(i.height()));
}

QString partOf(const QString &warning)
{
	return warning.section(QLatin1Char(':'), 0, 0).trimmed();
}

} // namespace

/**
	@brief PanelCheck::check
	@param fill_limit_percent a duct filled to this or more is a finding
*/
QList<PanelFinding> PanelCheck::check(const PanelLayout &layout, double fill_limit_percent)
{
	QList<PanelFinding> out;
	auto add = [&out](const QString &part, const QString &text) {out << PanelFinding{part, text};};
	for (const QString &w : layout.warnings()) add(partOf(w), w);

	const QList<PanelDevice> devices = layout.devices();
	QList<QRectF> rails, ducts;
	QStringList duct_names;
	for (const PanelProfile &p : layout.profiles()) {
		if (p.data.role == PanelData::DinRail) {
			rails << profileRect(p);
		} else if (p.data.role == PanelData::Duct) {
			ducts << profileRect(p);
			duct_names << (p.data.designation.isEmpty() ? tr("cable duct") : p.data.designation);
		}
	}

		// the clearance a device asks for: its own information, else the
		// one of the schematic device it stands for
	QHash<QString, double> schematic_clearance;
	if (QetShapeItem *surface = layout.surface())
		if (auto *diagram = qobject_cast<Diagram *>(surface->scene()); diagram && diagram->project())
			for (Diagram *folio : diagram->project()->diagrams()) {
				if (!PanelLayout::surfaces(folio).isEmpty()) continue;
				for (Element *e : folio->elements()) {
					const double c = PanelLayout::infoNumber(e, QStringLiteral("clearance_mm"));
					const QString label = e->actualLabel().trimmed();
					if (c > 0 && !label.isEmpty() && !schematic_clearance.contains(label))
						schematic_clearance.insert(label, c);
				}
			}
	QList<double> clearance;
	for (const PanelDevice &d : devices) {
		double c = PanelLayout::infoNumber(d.element, QStringLiteral("clearance_mm"));
		if (c <= 0 && d.element) {
			const QString of = d.element->elementInformations().value(QStringLiteral("panel_of")).toString();
			c = schematic_clearance.value(of.isEmpty() ? d.designation : of);
		}
		clearance << c;
	}

	const QRectF area(0, 0, layout.widthMm(), layout.heightMm());
	for (int i = 0; i < devices.size(); ++i) {
		const PanelDevice &a = devices.at(i);
		const QRectF ra = a.rect_mm.normalized();
		const QString name = a.designation.isEmpty() ? tr("(no label)") : a.designation;
		if (a.element) {
			const QString pending = a.element->elementInformations().value("panel_pending_reference").toString();
			if (!pending.isEmpty()) add(name, tr("%1: check the 2D footprint for %2").arg(name, pending));
		}
		if (ra.isEmpty()) continue;
		if (!area.adjusted(-0.5, -0.5, 0.5, 0.5).contains(ra))
			add(a.designation, tr("%1: reaches beyond the mounting surface").arg(name));

		for (int j = i + 1; j < devices.size(); ++j) {
			const PanelDevice &b = devices.at(j);
			const QRectF rb = b.rect_mm.normalized();
			const QString other = b.designation.isEmpty() ? tr("(no label)") : b.designation;
				// parts of one device (a module in its frame) may overlap
			if (!a.designation.isEmpty() && a.designation == b.designation) continue;
			if (clash(ra, rb)) {
				add(a.designation, tr("%1: lies on %2 (%3)").arg(name, other, overlap(ra, rb)));
				continue;
			}
			const double need = qMax(clearance.at(i), clearance.at(j));
			const double g = gap(ra, rb);
			if (need > 0 && g < need - 0.05)
				add(a.designation, tr("%1: %2 mm from %3, %4 mm needed")
									  .arg(name, num(g), other, num(need)));
		}
		for (int k = 0; k < ducts.size(); ++k) {
			if (clash(ra, ducts.at(k))) {
				add(a.designation, tr("%1: lies in %2 (%3)").arg(name, duct_names.at(k), overlap(ra, ducts.at(k))));
				continue;
			}
			const double g = gap(ra, ducts.at(k));
			if (clearance.at(i) > 0 && g < clearance.at(i) - 0.05)
				add(a.designation, tr("%1: %2 mm from %3, %4 mm needed")
									  .arg(name, num(g), duct_names.at(k), num(clearance.at(i))));
		}

			// how it is held
		bool touches_rail = false;
		for (const QRectF &r : std::as_const(rails)) touches_rail |= r.intersects(ra);
		bool has_rail_pattern = false, has_holes = false;
		for (const PanelPattern &p : a.patterns) {
			has_rail_pattern |= p.din_rail;
			if (p.variant == a.variant) has_holes = !p.holes.isEmpty();
		}
		if (touches_rail && !a.patterns.isEmpty() && !has_rail_pattern)
			add(a.designation, tr("%1: lies on a DIN rail but cannot be mounted on one").arg(name));
		else if (touches_rail && !a.on_rail && !a.variant.isEmpty())
			add(a.designation, tr("%1: screwed to the surface (\"%2\") but lies on a DIN rail").arg(name, a.variant));
		else if (!touches_rail && !has_holes)
			add(a.designation, tr("%1: neither on a DIN rail nor with a drilling pattern").arg(name));
	}

		// holes cutting into each other (round ones; the nominal size of a
		// tapped hole, so the check errs on the safe side)
	const QList<PanelHole> holes = layout.holes();
	for (int i = 0; i < holes.size(); ++i) {
		const PanelHole &a = holes.at(i);
		if (a.type != PanelHole::Drill && a.type != PanelHole::Thread) continue;
		for (int j = i + 1; j < holes.size(); ++j) {
			const PanelHole &b = holes.at(j);
			if (b.type != PanelHole::Drill && b.type != PanelHole::Thread) continue;
			if (QLineF(a.x, a.y, b.x, b.y).length() < (a.d1 + b.d1) / 2 - 1e-6) {
				add(b.source, tr("%1: hole %2 at (%3 | %4) cuts into a hole of %5")
								  .arg(b.source, b.kindName(), num(b.x), num(b.y), a.source));
				break;
			}
		}
	}

	for (const QString &w : PanelWiring::route(layout).warnings(fill_limit_percent)) add(partOf(w), w);
	return out;
}

QStringList PanelCheck::notPlaced(Diagram *diagram)
{
	QStringList out;
	for (const PanelBuilder::Candidate &c : PanelBuilder::candidates(diagram))
		if (!c.placed) out << c.label;
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project) return out;
	QSet<QString> placed;
	for (Diagram *folio : project->diagrams())
		if (!PanelLayout::surfaces(folio).isEmpty())
			for (Element *e : folio->elements())
				placed << e->elementInformations().value(QStringLiteral("panel_of")).toString();
	for (TerminalStrip *s : project->terminalStrip())
		if (s && !s->isConnector() && s->physicalTerminalCount() > 0
			&& !placed.contains(QStringLiteral("strip:") + s->name()))
			out << s->name();
	return out;
}
