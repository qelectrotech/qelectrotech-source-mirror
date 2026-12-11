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
#include "panelwiring.h"

#include "panellayout.h"
#include "../TerminalStrip/realterminal.h"
#include "../TerminalStrip/terminalstrip.h"
#include "../conductorproperties.h"
#include "../diagram.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetgraphicsitem/terminalelement.h"
#include "../qetproject.h"

#include <QHash>
#include <QJsonArray>
#include <QLineF>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>

/*
	Sources of the numbers:

	- Outer diameter: the nominal outer diameters of single core PVC
	  wires with flexible conductor (EN 50525-2-31) as one manufacturer's
	  data sheets print them: Lapp, "Power and control cables - Control
	  Cabinet Applications", ÖLFLEX catalogue Asia FY20/21, page 59
	  "H05V-K <VDE>" (0.5 to 1 mm²) and page 60 "H07V-K <VDE>" (1.5 to
	  240 mm²), PDF of 23 July 2020, lappapac.lappgroup.com. Only these
	  sizes; for any other cross-section the diameter is not known and
	  the wire is left out of the fill with a warning.
	- Room a wire takes in a duct: the square of its outer diameter, d².
	  Round wires lying side by side and on each other in a square
	  packing each fill their square, the gaps between them included; a
	  closer packing fills less, so d² errs on the safe side.
	- Fill of a duct = sum of d² of the wires through its fullest stretch
	  / room inside the duct. The room inside is the duct's width and
	  height less 2 mm for each wall, the bottom and the cover; a duct's
	  real inner size is in its data sheet.
	- Limit: 70 % leaves 30 % of the room for wires added later. This is
	  a planning value (FORMELN.md W5), not one of a standard; the user
	  sets another one in the layout check.
*/

namespace {

const double kInf = std::numeric_limits<double>::infinity();

QString num(double v, int decimals = 0)
{
	return QString::number(v, 'f', decimals);
}

	/// the nearest points of two segments
QLineF nearest(const QLineF &a, const QLineF &b)
{
	auto onto = [](const QPointF &p, const QLineF &s) {
		const QPointF d = s.p2() - s.p1();
		const double l2 = d.x() * d.x() + d.y() * d.y();
		if (l2 <= 0) return s.p1();
		const double t = qBound(0.0, ((p.x() - s.x1()) * d.x() + (p.y() - s.y1()) * d.y()) / l2, 1.0);
		return s.p1() + t * d;
	};
	QPointF cross;
	if (a.intersects(b, &cross) == QLineF::BoundedIntersection) return QLineF(cross, cross);
	QLineF best(a.p1(), onto(a.p1(), b));
	for (const QLineF &c : {QLineF(a.p2(), onto(a.p2(), b)), QLineF(onto(b.p1(), a), b.p1()),
							QLineF(onto(b.p2(), a), b.p2())})
		if (c.length() < best.length()) best = c;
	return best;
}

	/// the gap between two rectangles, 0 when they touch or overlap
double gap(const QRectF &a, const QRectF &b)
{
	const double dx = qMax(0.0, qMax(a.left() - b.right(), b.left() - a.right()));
	const double dy = qMax(0.0, qMax(a.top() - b.bottom(), b.top() - a.bottom()));
	return std::hypot(dx, dy);
}

	/// the route network: points on the duct centre lines, joined along
	/// each duct (a stretch) and where ducts meet; devices hang on it
struct Graph
{
	struct Edge {int to; double w; int stretch;};   // stretch -1: not inside a duct
	QList<QPointF> points;
	QList<QList<Edge>> edges;
	int add(const QPointF &p) {points << p; edges << QList<Edge>(); return int(points.size()) - 1;}
	void join(int a, int b, double w, int stretch)
	{
		edges[a] << Edge{b, w, stretch};
		edges[b] << Edge{a, w, stretch};
	}
		/// shortest distances from @p from, and the edge each point is reached by
	void dijkstra(int from, QVector<double> &dist, QVector<int> &prev_point, QVector<int> &prev_stretch) const
	{
		const int n = int(points.size());
		dist.fill(kInf, n);
		prev_point.fill(-1, n);
		prev_stretch.fill(-1, n);
		using Item = std::pair<double, int>;
		std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
		dist[from] = 0;
		queue.push({0, from});
		while (!queue.empty()) {
			const auto [d, u] = queue.top();
			queue.pop();
			if (d > dist[u]) continue;
			for (const Edge &e : edges.at(u)) {
				const double nd = d + e.w;
				if (nd < dist[e.to]) {
					dist[e.to] = nd;
					prev_point[e.to] = u;
					prev_stretch[e.to] = e.stretch;
					queue.push({nd, e.to});
				}
			}
		}
	}
};

} // namespace

/* ------------------------------------------------------------------ */

double PanelWireRun::cutLength(double reserve_mm) const
{
	return std::ceil((length_mm + 2 * qMax(0.0, reserve_mm)) / 10.0) * 10.0;
}

double PanelWiring::innerArea(double width_mm, double depth_mm)
{
	return qMax(0.0, width_mm - 4) * qMax(0.0, depth_mm - 4);
}

double PanelWiring::outerDiameter(double s)
{
		// mm² -> mm, nominal outer diameter as printed in the data sheets
		// named at the top of this file: H05V-K page 59 (0.5 to 1 mm²),
		// H07V-K page 60 (1.5 to 240 mm²). No value between or beyond
		// them is made up.
	static const double table[][2] = {
		{0.5, 2.2}, {0.75, 2.3}, {1.0, 2.5},
		{1.5, 3.2}, {2.5, 3.6}, {4, 4.6}, {6, 5.3}, {10, 6.3}, {16, 7.4}, {25, 9.2},
		{35, 10.5}, {50, 12.5}, {70, 14.4}, {95, 16.6}, {120, 18.3}, {150, 20.6},
		{185, 22.8}, {240, 26.0}};
	for (const auto &row : table)
		if (qAbs(row[0] - s) < 1e-6) return row[1];
	return 0;
}

double PanelWiring::sectionOf(const QString &text)
{
	static const QRegularExpression times(QStringLiteral("[xX×]"));
	static const QRegularExpression value(QStringLiteral("[0-9]+(?:[.,][0-9]+)?"));
	QString t = text.trimmed();
	const int x = int(t.lastIndexOf(times));
	if (x >= 0) t = t.mid(x + 1);
	const QRegularExpressionMatch m = value.match(t);
	return m.hasMatch() ? m.captured(0).replace(QLatin1Char(','), QLatin1Char('.')).toDouble() : 0;
}

Element *PanelWiring::partHolder(Element *e)
{
	if (e && (e->linkType() & Element::Slave) && !e->linkedElements().isEmpty())
		return e->linkedElements().first();
	return e;
}

PanelWiring PanelWiring::route(const PanelLayout &layout)
{
	PanelWiring out;
	out.surface = layout.name();
	QetShapeItem *surface = layout.surface();
	auto *diagram = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!diagram || !diagram->project()) return out;

		// the ducts: centre line and outline
	struct Duct {QLineF line; QRectF rect;};
	QList<Duct> ducts;
	for (const PanelProfile &p : layout.profiles()) {
		if (p.data.role != PanelData::Duct) continue;
		PanelDuctFill f;
		f.duct = p.shape;
		f.name = p.data.designation.isEmpty() ? tr("Cable duct") : p.data.designation;
		f.width_mm = p.width_mm;
		f.depth_mm = p.data.depth;
		f.inner_mm2 = innerArea(f.width_mm, f.depth_mm);
		out.ducts << f;
		const QLineF line(p.start_mm, p.end_mm);
		const double half = p.width_mm / 2;
		const QRectF r = QRectF(p.start_mm, p.end_mm).normalized();
		ducts << Duct{line, qAbs(line.dx()) >= qAbs(line.dy()) ? r.adjusted(0, -half, 0, half)
															 : r.adjusted(-half, 0, half, 0)};
	}

		// the devices of this surface by what they stand for
	const QList<PanelDevice> devices = layout.devices();
	QHash<QString, int> by_key;
	for (int i = 0; i < devices.size(); ++i) {
		const PanelDevice &d = devices.at(i);
		if (!d.element) continue;
		QString of = d.element->elementInformations().value(QStringLiteral("panel_of")).toString().trimmed();
		if (of.isEmpty()) of = d.designation.trimmed();
		if (!of.isEmpty() && !by_key.contains(of)) by_key.insert(of, i);
	}
	auto deviceOf = [&](Element *e) -> int {
		if (auto *te = dynamic_cast<TerminalElement *>(e)) {
			const QSharedPointer<RealTerminal> real = te->realTerminal();
			if (real && real->parentStrip())
				return by_key.value(QStringLiteral("strip:") + real->parentStrip()->name(), -1);
		}
		Element *holder = partHolder(e);
		return holder ? by_key.value(holder->actualLabel().trimmed(), -1) : -1;
	};

		// the potentials of the schematic: terminals joined by conductors,
		// junctions and folio reports (union-find)
	QHash<Terminal *, Terminal *> parent;
	std::function<Terminal *(Terminal *)> root = [&](Terminal *t) -> Terminal * {
		Terminal *p = parent.value(t, t);
		if (p == t) return t;
		Terminal *r = root(p);
		parent.insert(t, r);
		return r;
	};
	auto unite = [&](Terminal *a, Terminal *b) {
		if (!a || !b) return;
		Terminal *ra = root(a), *rb = root(b);
		if (ra != rb) parent.insert(ra, rb);
	};
	QList<Conductor *> conductors;
	QList<QPair<Element *, int>> members;   // schematic elements and their layout device
	for (Diagram *folio : diagram->project()->diagrams()) {
		if (!PanelLayout::surfaces(folio).isEmpty()) continue;
		for (Conductor *c : folio->conductors()) {
			unite(c->terminal1, c->terminal2);
			conductors << c;
		}
		for (Element *e : folio->elements()) {
			const int kind = e->linkType();
			if (kind & (Element::AllReport | Element::Junction)) {
				const QList<Terminal *> own = e->terminals();
				for (int i = 1; i < own.size(); ++i) unite(own.first(), own.at(i));
				if (kind & Element::AllReport)
					for (Element *other : e->linkedElements())
						if (!own.isEmpty() && !other->terminals().isEmpty())
							unite(own.first(), other->terminals().first());
				continue;
			}
			if (kind & (Element::Thumbnail | Element::ConductorDefinition)) continue;
			const int i = deviceOf(e);
			if (i >= 0) members << qMakePair(e, i);
		}
	}
	QHash<Terminal *, QList<int>> net_devices;
	QList<Terminal *> net_order;   // first seen first: the same list on every run
	for (const auto &m : std::as_const(members))
		for (Terminal *t : m.first->terminals()) {
			Terminal *r = root(t);
			if (!net_devices.contains(r)) net_order << r;
			QList<int> &list = net_devices[r];
			if (!list.contains(m.second)) list << m.second;
		}
	QHash<Terminal *, QString> net_text;
	QHash<Terminal *, double> net_section;
	for (Conductor *c : std::as_const(conductors)) {
		Terminal *r = root(c->terminal1);
		const ConductorProperties p = c->properties();
		const QString text = p.text.trimmed();
		if (!text.isEmpty() && text != QLatin1String("_") && !net_text.contains(r)) net_text.insert(r, text);
		net_section[r] = qMax(net_section.value(r), sectionOf(p.m_wire_section));
	}

		// the route network
	Graph g;
	QList<QList<QPair<double, int>>> on_duct(ducts.size());   // position along the duct, point
	auto place = [&](int k, const QPointF &p) {
		const int id = g.add(p);
		on_duct[k] << qMakePair(QLineF(ducts.at(k).line.p1(), p).length(), id);
		return id;
	};
	for (int a = 0; a < ducts.size(); ++a)
		for (int b = a + 1; b < ducts.size(); ++b) {
			if (!ducts.at(a).rect.adjusted(-2, -2, 2, 2).intersects(ducts.at(b).rect)) continue;
			const QLineF n = nearest(ducts.at(a).line, ducts.at(b).line);
			g.join(place(a, n.p1()), place(b, n.p2()), n.length(), -1);
		}
	QHash<int, int> device_point;   // layout device -> its point
	auto entry = [&](int i) {
		if (device_point.contains(i)) return device_point.value(i);
		const QRectF r = devices.at(i).rect_mm.normalized();
		int best = -1;
		double best_gap = kInf;
			// a device as far from two ducts, as between the ducts of a
			// grid, takes the first in reading order: a strict comparison
			// let the rounding of the positions in the saved file pick the
			// other one after reopening
		for (int k = 0; k < ducts.size(); ++k) {
			const double d = gap(r, ducts.at(k).rect);
			if (d < best_gap - 0.5) {best_gap = d; best = k;}
		}
		const QLineF to = nearest(QLineF(r.center(), r.center()), ducts.at(best).line);
		const int dev = g.add(r.center());
		g.join(dev, place(best, to.p2()), to.length(), -1);
		device_point.insert(i, dev);
		return dev;
	};
	struct Net {QList<int> devices; double s; bool known; double mm2; QString text;};
	QList<Net> nets;
	for (Terminal *r : std::as_const(net_order)) {
		const QList<int> &list = net_devices.value(r);
		if (list.size() < 2) continue;
		Net n;
		n.devices = list;
		n.s = net_section.value(r);
		const double d = n.s > 0 ? outerDiameter(n.s) : 0;
		n.known = d > 0;
		n.mm2 = d * d;
		n.text = net_text.value(r);
		nets << n;
		if (!ducts.isEmpty()) for (int i : list) entry(i);
	}
	QList<int> stretch_duct;
	for (int k = 0; k < ducts.size(); ++k) {
		auto &list = on_duct[k];
		const double len = ducts.at(k).line.length();
		list << qMakePair(0.0, -1) << qMakePair(len, -1);
		for (auto &p : list)
			if (p.second < 0) p.second = g.add(ducts.at(k).line.pointAt(p.first / qMax(1e-9, len)));
		std::sort(list.begin(), list.end(), [](const auto &x, const auto &y) {return x.first < y.first;});
		for (int j = 1; j < list.size(); ++j) {
			stretch_duct << k;
			g.join(list.at(j - 1).second, list.at(j).second, list.at(j).first - list.at(j - 1).first,
				   int(stretch_duct.size()) - 1);
		}
	}

		// each potential: its shortest wires (Prim over the route lengths)
	QHash<int, QVector<double>> dist;
	QHash<int, QVector<int>> prev_point, prev_stretch;
	auto from = [&](int point) {
		if (!dist.contains(point)) g.dijkstra(point, dist[point], prev_point[point], prev_stretch[point]);
	};
	QVector<double> used(stretch_duct.size(), 0);
	QVector<int> count(stretch_duct.size(), 0);
	auto addRun = [&](const Net &n, int a, int b, double length, bool in_duct) {
		PanelWireRun run;
		run.order = int(out.runs.size()) + 1;
		run.wire = n.text;
		run.from = devices.at(a).designation;
		run.to = devices.at(b).designation;
		run.section_mm2 = n.s;
		run.known_diameter = n.known;
		run.length_mm = length;
		run.in_duct = in_duct;
		out.runs << run;
		out.length_mm += length;
		if (!n.known) ++out.unknown_diameter;
		if (in_duct) ++out.in_ducts; else ++out.outside;
	};
	for (const Net &n : std::as_const(nets)) {
		QList<int> in_tree{n.devices.first()};
		QList<int> left = n.devices.mid(1);
		while (!ducts.isEmpty() && !left.isEmpty()) {
			double best = kInf;
			int bi = -1, bt = -1, bd = -1;
			for (int t : std::as_const(in_tree)) {
				const int tp = device_point.value(t);
				from(tp);
				for (int j = 0; j < left.size(); ++j) {
					const double d = dist[tp].at(device_point.value(left.at(j)));
					if (d < best) {best = d; bi = j; bt = tp; bd = t;}
				}
			}
			if (bi < 0) break;
			const int target = left.takeAt(bi);
			in_tree << target;
			addRun(n, bd, target, best, true);
			for (int p = device_point.value(target); p != bt && p >= 0; p = prev_point[bt].at(p)) {
				const int s = prev_stretch[bt].at(p);
				if (s >= 0 && n.known) {used[s] += n.mm2; ++count[s];}
			}
		}
			// what no duct joins: the right-angled way between the centres
		while (!left.isEmpty()) {
			double best = kInf;
			int bi = -1, bt = -1;
			for (int t : std::as_const(in_tree))
				for (int j = 0; j < left.size(); ++j) {
					const QPointF a = devices.at(t).rect_mm.center(), b = devices.at(left.at(j)).rect_mm.center();
					const double d = qAbs(a.x() - b.x()) + qAbs(a.y() - b.y());
					if (d < best) {best = d; bi = j; bt = t;}
				}
			const int target = left.takeAt(bi);
			in_tree << target;
			addRun(n, bt, target, best, false);
		}
	}
	for (int s = 0; s < stretch_duct.size(); ++s) {
		PanelDuctFill &f = out.ducts[stretch_duct.at(s)];
		if (used.at(s) > f.used_mm2) {f.used_mm2 = used.at(s); f.wires = count.at(s);}
	}
	return out;
}

QString PanelWiring::wireListCsv(double reserve_mm) const
{
	const auto cell = [](QString s) {
		s.replace(QLatin1Char('"'), QStringLiteral("\"\""));
		return QStringLiteral("\"%1\"").arg(s);
	};
	QString out = QStringList{tr("Order"), tr("Wire"), tr("From"), tr("To"), tr("Cross-section mm²"),
							  tr("Length mm"), tr("Cut length mm"), tr("Way")}.join(QLatin1Char(';'))
				  + QLatin1Char('\n');
	for (const PanelWireRun &r : runs) {
		const QString section = r.section_mm2 > 0 ? QString::number(r.section_mm2, 'g', 4) : QString();
		out += QStringList{QString::number(r.order), cell(r.wire), cell(r.from), cell(r.to), section,
						   num(r.length_mm), num(r.cutLength(reserve_mm)),
						   r.in_duct ? tr("duct") : tr("no duct")}.join(QLatin1Char(';'))
			   + QLatin1Char('\n');
	}
	return out;
}

QStringList PanelWiring::warnings(double limit_percent) const
{
	QStringList list;
	for (const PanelDuctFill &f : ducts)
		if (f.inner_mm2 <= 0 && f.used_mm2 > 0)
			list << tr("%1: the duct has no room inside (width %2 mm, height %3 mm)")
						.arg(f.name, num(f.width_mm, 1), num(f.depth_mm, 1));
		else if (f.used_mm2 > 0 && f.percent() >= limit_percent)
			list << tr("%1: filled to %2 % (%n wire(s), %3 of %4 mm², limit %5 %)", nullptr, f.wires)
						.arg(f.name, num(f.percent()), num(f.used_mm2), num(f.inner_mm2), num(limit_percent));
	if (unknown_diameter)
		list << tr("%1: %n wire(s) without a known outer diameter, not counted in the duct fill",
				   nullptr, unknown_diameter).arg(surface);
	return list;
}

QString PanelWiring::summary() const
{
	if (runs.isEmpty()) return QString();
	QStringList parts;
	parts << tr("%n wire(s), %1 m", nullptr, int(runs.size())).arg(num(length_mm / 1000, 1));
	const PanelDuctFill *full = nullptr;
	for (const PanelDuctFill &f : ducts)
		if (!full || f.percent() > full->percent()) full = &f;
	if (full && full->used_mm2 > 0)
		parts << tr("fullest duct %1 at %2 %").arg(full->name, num(full->percent()));
	if (outside) parts << tr("%n not joined by a duct", nullptr, outside);
	return tr("Wiring: %1").arg(parts.join(QStringLiteral(", ")));
}

QJsonObject PanelWiring::toJson(double limit_percent) const
{
	const auto round1 = [](double v) {return qRound(v * 10) / 10.0;};
	QJsonArray list;
	for (const PanelDuctFill &f : ducts)
		list.append(QJsonObject{{QStringLiteral("name"), f.name},
								{QStringLiteral("width_mm"), round1(f.width_mm)},
								{QStringLiteral("depth_mm"), round1(f.depth_mm)},
								{QStringLiteral("inner_mm2"), round1(f.inner_mm2)},
								{QStringLiteral("used_mm2"), round1(f.used_mm2)},
								{QStringLiteral("wires"), f.wires},
								{QStringLiteral("percent"), round1(f.percent())}});
	QJsonArray wire_runs;
	for (const PanelWireRun &r : runs)
		wire_runs.append(QJsonObject{{QStringLiteral("order"), r.order},
									 {QStringLiteral("wire"), r.wire},
									 {QStringLiteral("from"), r.from},
									 {QStringLiteral("to"), r.to},
									 {QStringLiteral("section_mm2"), r.section_mm2},
									 {QStringLiteral("known_diameter"), r.known_diameter},
									 {QStringLiteral("length_mm"), qRound(r.length_mm)},
									 {QStringLiteral("in_duct"), r.in_duct}});
	return QJsonObject{{QStringLiteral("ducts"), list},
					   {QStringLiteral("runs"), wire_runs},
					   {QStringLiteral("in_ducts"), in_ducts},
					   {QStringLiteral("outside"), outside},
					   {QStringLiteral("unknown_diameter"), unknown_diameter},
					   {QStringLiteral("length_mm"), qRound(length_mm)},
					   {QStringLiteral("limit_percent"), limit_percent},
					   {QStringLiteral("warnings"), QJsonArray::fromStringList(warnings(limit_percent))}};
}
