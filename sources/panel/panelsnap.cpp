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
#include "panelsnap.h"

#include "panelbuilder.h"
#include "panelfootprint.h"
#include "panellayout.h"
#include "../diagram.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetinformation.h"

#include <QApplication>
#include <QGraphicsObject>
#include <QPainter>
#include <QPointer>
#include <QSettings>
#include <QTransform>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace {
const QString setting = QStringLiteral("diagrameditor/snap_panel_devices");

	/// the drag under way: the mouse drags one item at a time
QList<PanelSnap::Surface> s_surfaces;
QPointer<Diagram> s_diagram;

/**
	@brief What holds the device dragged: drawn over the folio during the
	drag and never saved with it (a folio writes only the items it knows).
*/
class SnapGuides : public QGraphicsObject
{
	public:
		SnapGuides()
		{
			setZValue(1e6);
			setAcceptedMouseButtons(Qt::NoButton);
		}

		void setLines(const QList<QLineF> &lines)
		{
			prepareGeometryChange();
			m_lines = lines;
			update();
		}
		QList<QLineF> lines() const {return m_lines;}

		QRectF boundingRect() const override
		{
			QRectF r;
			for (const QLineF &l : m_lines)
				r |= QRectF(l.p1(), l.p2()).normalized().adjusted(-3, -3, 3, 3);
			return r;
		}
			// never under the mouse
		QPainterPath shape() const override {return QPainterPath();}

		void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
		{
			QPen pen(QColor(230, 0, 120), 2);
			pen.setCosmetic(true);
			p->setPen(pen);
			p->drawLines(m_lines.toVector());
		}

	private:
		QList<QLineF> m_lines;
};

QPointer<SnapGuides> s_guides;

void showGuides(const QList<QLineF> &lines)
{
	if (lines.isEmpty() || !s_diagram) {
		delete s_guides;
		return;
	}
	if (!s_guides) {
		s_guides = new SnapGuides;
		s_diagram->addItem(s_guides);
	}
	s_guides->setLines(lines);
}

	/// the rail axis of the device of the schematic @p footprint stands for,
	/// from where Place devices takes it; 0 when it has none
double railAxisMm(Element *footprint)
{
	const auto info = footprint->elementInformations();
	const QUuid source(info.value(QStringLiteral("panel_source_uuid")).toString());
	const QString label = info.value(QStringLiteral("panel_of")).toString();
	if (source.isNull() && label.isEmpty()) return 0;
	const bool linked = PanelFootprint::enabled() && !source.isNull();
	for (const PanelBuilder::Candidate &c : PanelBuilder::candidates(footprint->diagram()))
		if (linked ? c.element->uuid() == source : c.label == label)
				// sizes from its informations hide no axis of the Parts tab
			return c.rail_axis_mm > 0 ? c.rail_axis_mm
									  : PanelLayout::infoNumber(c.element, QETInformation::ELMT_RAIL_AXIS);
	return 0;
}

	/// a device drilled onto the mounting plate, not one for a rail
bool isScrewed(Element *device)
{
	const QList<PanelPattern> patterns = PanelLayout::patternsOf(device);
	const QString chosen = device->elementInformations().value(QStringLiteral("mount_variant")).toString();
	for (const PanelPattern &p : patterns)
		if (!chosen.isEmpty() && p.variant == chosen) return !p.din_rail;
	return !patterns.isEmpty()
			&& std::none_of(patterns.cbegin(), patterns.cend(), [](const PanelPattern &p) {return p.din_rail;});
}

	/// keeps in @p best the smaller of two moves within @p reach
void nearer(double move, double reach, double *best, bool *found)
{
	if (std::abs(move) > reach || (*found && std::abs(move) >= std::abs(*best))) return;
	*best = move;
	*found = true;
}
}

bool PanelSnap::enabled()
{
	return QSettings().value(setting, false).toBool();
}

void PanelSnap::setEnabled(bool on)
{
	QSettings().setValue(setting, on);
}

void PanelSnap::begin(QGraphicsItem *item)
{
	end();
	if (!enabled()) return;
	if (auto *device = dynamic_cast<Element *>(item)) {
		s_diagram = device->diagram();
		s_surfaces = surfacesFor(device);
	}
}

void PanelSnap::end()
{
	s_surfaces.clear();
	showGuides({});
	s_diagram.clear();
}

QList<QLineF> PanelSnap::guides()
{
	return s_guides ? s_guides->lines() : QList<QLineF>();
}

QList<PanelSnap::Surface> PanelSnap::surfacesFor(Element *device)
{
	QList<Surface> out;
	Diagram *diagram = device ? device->diagram() : nullptr;
	if (!diagram) return out;
	const QList<QetShapeItem *> plates = PanelLayout::surfaces(diagram);
	if (plates.isEmpty()) return out;

	const double axis_mm = railAxisMm(device);
	const bool screwed = isScrewed(device);
		// upright or upside down: across a horizontal rail
	QTransform turn;
	turn.rotate(device->rotation());
	const bool upright = std::abs(turn.m12()) < 1e-6;

	for (QetShapeItem *plate : plates) {
		const PanelLayout layout(plate);
		const double k = layout.mmPerUnit();
		if (k <= 0) continue;
		Surface s;
		s.rect = layout.sceneRect();
		s.device = PanelLayout::deviceRect(device, k).translated(-device->scenePos());
		s.takes_rail = upright && !screwed;
		s.axis = s.device.center().y();
		const double axis = axis_mm / k;
		if (axis > 0 && axis < s.device.height())
			s.axis = turn.m22() > 0 ? s.device.top() + axis : s.device.bottom() - axis;
		for (const PanelProfile &p : layout.profiles()) {
			if (p.data.role != PanelData::DinRail || !p.shape) continue;
			const QRectF r = p.shape->mapToScene(p.shape->rect().normalized()).boundingRect();
			if (r.width() >= r.height()) s.rails << r;
		}
		for (const PanelDevice &d : layout.devices())
			if (d.element && d.element != device && !d.element->isSelected())
				s.neighbours << PanelLayout::deviceRect(d.element, k);
		out << s;
	}
	return out;
}

bool PanelSnap::snap(const QPointF &expected, QPointF *pos)
{
	if (s_surfaces.isEmpty()) return false;
	if (QApplication::keyboardModifiers().testFlag(Qt::ControlModifier)) {
		showGuides({});
		return false;
	}
	for (const Surface &s : std::as_const(s_surfaces)) {
		QRectF r = s.device.translated(expected);
		if (!s.rect.contains(r.center())) continue;

		double up = 0, along = 0;
		bool on_rail = false, at_edge = false;
		double rail_y = 0;
		if (s.takes_rail)
			for (const QRectF &rail : s.rails)
				if (r.right() > rail.left() && r.left() < rail.right())
					nearer(rail.center().y() - expected.y() - s.axis,
						   rail.height() / 2 + kReach, &up, &on_rail);
		rail_y = expected.y() + s.axis + up;

			// the row the device ends up in: on the rail, else on the grid
		const QPointF grid = Diagram::snapToGrid(expected);
		r.translate(0, on_rail ? up : grid.y() - expected.y());
		for (const QRectF &n : s.neighbours) {
			if (r.bottom() <= n.top() + 1e-6 || r.top() >= n.bottom() - 1e-6) continue;
			nearer(n.right() - r.left(), kReach, &along, &at_edge);
			nearer(n.left() - r.right(), kReach, &along, &at_edge);
		}
		if (!on_rail && !at_edge) break;
		*pos = QPointF(at_edge ? expected.x() + along : grid.x(),
					   on_rail ? expected.y() + up : grid.y());

		const double beyond = 15;
		QList<QLineF> lines;
		r = s.device.translated(*pos);
		if (on_rail) lines << QLineF(r.left() - beyond, rail_y, r.right() + beyond, rail_y);
		if (at_edge)
			for (const QRectF &n : s.neighbours) {
				if (r.bottom() <= n.top() + 1e-6 || r.top() >= n.bottom() - 1e-6) continue;
				for (double x : {r.left(), r.right()})
					if (std::abs(x - (x == r.left() ? n.right() : n.left())) < 1e-6)
						lines << QLineF(x, qMin(r.top(), n.top()) - beyond, x, qMax(r.bottom(), n.bottom()) + beyond);
			}
		showGuides(lines);
		return true;
	}
	showGuides({});
	return false;
}
