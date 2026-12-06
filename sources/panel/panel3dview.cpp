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
#include "panel3dview.h"

#include "../diagram.h"
#include "../qetgraphicsitem/element.h"
#include "../undocommand/changeelementinformationcommand.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsView>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMessageBox>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QVector4D>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>
#include <utility>

namespace {

	/// ray / box test (slab method): the distance along the ray, or -1
float hitBox(const QVector3D &o, const QVector3D &d, const QVector3D &lo, const QVector3D &hi)
{
	float t0 = -1e30f, t1 = 1e30f;
	for (int i = 0; i < 3; ++i) {
		if (qAbs(d[i]) < 1e-9f) {
			if (o[i] < lo[i] || o[i] > hi[i]) return -1;
			continue;
		}
		float a = (lo[i] - o[i]) / d[i], b = (hi[i] - o[i]) / d[i];
		if (a > b) std::swap(a, b);
		t0 = qMax(t0, a);
		t1 = qMin(t1, b);
		if (t0 > t1) return -1;
	}
	return t1 < 0 ? -1 : qMax(t0, 0.0f);
}

	/// a face ready to be painted
struct Face
{
	QPolygonF outline;
	QColor fill;
	float depth = 0;   ///< distance from the eye, larger is farther
};

	/// the light of a face with the normal @p n (in view space)
QColor shade(const QColor &c, const QVector3D &n)
{
	static const QVector3D key = QVector3D(-0.45f, 0.75f, 0.85f).normalized();
	static const QVector3D fill = QVector3D(0.75f, -0.25f, 0.6f).normalized();
		// both sides lit: STEP faces may point either way
	const float d = qAbs(QVector3D::dotProduct(n, key));
	const float f = qAbs(QVector3D::dotProduct(n, fill));
	const float l = qBound(0.0f, 0.38f + 0.62f * d + 0.18f * f, 1.25f);
	return QColor::fromRgbF(qMin(1.0f, float(c.redF()) * l), qMin(1.0f, float(c.greenF()) * l),
							qMin(1.0f, float(c.blueF()) * l));
}


	/// the colour of the ring and the buttons of an axis: x, y, z
QColor axisColour(int axis)
{
	static const QColor colours[3] = {QColor(226, 76, 76), QColor(86, 184, 96), QColor(76, 128, 236)};
	return colours[qBound(0, axis, 2)];
}

	/// two directions across @p axis, the second a quarter turn on from
	/// the first (right-handed), for the ring about that axis
void ringBasis(int axis, QVector3D *u, QVector3D *w)
{
	static const QVector3D e[3] = {QVector3D(1, 0, 0), QVector3D(0, 1, 0), QVector3D(0, 0, 1)};
	*u = e[(axis + 1) % 3];
	*w = e[(axis + 2) % 3];
}

	/// distance from @p p to the segment @p a @p b, in the picture
qreal segmentDistance(const QPointF &p, const QPointF &a, const QPointF &b)
{
	const QPointF ab = b - a;
	const qreal len = QPointF::dotProduct(ab, ab);
	const qreal t = len > 0 ? qBound(0.0, QPointF::dotProduct(p - a, ab) / len, 1.0) : 0.0;
	const QPointF d = p - (a + t * ab);
	return qSqrt(QPointF::dotProduct(d, d));
}

	/// a ring with an arrow head, turning the way a quarter turn about
	/// the axis turns (@p positive) or the other way, for a button
QIcon turnIcon(const QColor &colour, bool positive)
{
	QPixmap pixmap(64, 64);
	pixmap.fill(Qt::transparent);
	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing);
	if (!positive) painter.setTransform(QTransform(-1, 0, 0, 1, 64, 0));
	painter.setPen(QPen(colour, 6, Qt::SolidLine, Qt::RoundCap));
	const QRectF r(12, 12, 40, 40);
		// counterclockwise on the screen from the right, three quarters
	painter.drawArc(r, -30 * 16, 270 * 16);
	const qreal a = qDegreesToRadians(240.0);
	const QPointF end(32 + 20 * qCos(a), 32 - 20 * qSin(a));
	const QPointF along(qSin(a), qCos(a));   // the way the arc goes on
	const QPointF across(qCos(a), -qSin(a));
	painter.setPen(Qt::NoPen);
	painter.setBrush(colour);
	painter.drawPolygon(QPolygonF() << end + along * 13 << end + across * 10 << end - across * 10);
	return QIcon(pixmap);
}

	/// the turn of the model as it may be written in the panel
QString orientationLabel(const Panel3DPlacement &p)
{
	const QString turn = p.isQuarter() ? p.orientationText()
									   : Panel3DDialog::tr("%1°", "angles about x, y, z").arg(p.rotationText());
	return p.automatic ? Panel3DDialog::tr("automatic (%1)").arg(turn) : turn;
}

	/// a size in mm as the panel shows it
QString mm(float v)
{
	return QString::number(double(qRound(double(v) * 10)) / 10.0, 'g', 10);
}

} // namespace

Panel3DWidget::Panel3DWidget(QWidget *parent) :
	QWidget(parent)
{
	setMinimumSize(320, 240);
	setFocusPolicy(Qt::StrongFocus);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setToolTip(tr("Drag: turn, right drag: move, wheel: zoom, click: select on the folio"));
}

void Panel3DWidget::setBodies(const QList<Panel3DBody> &bodies, bool keep_view)
{
	const QObject *picked = keep_view && m_selected >= 0 && m_selected < m_bodies.size()
							? m_bodies.at(m_selected).item.data() : nullptr;
	m_bodies = bodies;
	m_selected = -1;
	if (picked)
		for (int i = 0; i < m_bodies.size(); ++i)
			if (m_bodies.at(i).item.data() == picked) m_selected = i;
	m_hover_ring = m_press_ring = -1;
	m_dragging_model = m_dragging_ring = false;
	setFacePick(FacePick::None);
	clearHistory();
	if (!keep_view) fit();
	update();
}

void Panel3DWidget::fit()
{
	QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
	for (const Panel3DBody &b : std::as_const(m_bodies))
		for (int k = 0; k < 3; ++k) {
			lo[k] = qMin(lo[k], b.min[k]);
			hi[k] = qMax(hi[k], b.max[k]);
		}
	if (m_bodies.isEmpty()) {
		lo = QVector3D(0, 0, 0);
		hi = QVector3D(600, 400, 100);
	}
	m_centre = (lo + hi) / 2;
	m_pan = QVector3D();
	m_distance = qMax(200.0f, (hi - lo).length() * 1.6f);
}

void Panel3DWidget::viewFit()   {fit(); update();}
void Panel3DWidget::viewFront() {m_yaw = 0; m_pitch = 0; fit(); update();}
void Panel3DWidget::viewTop()   {m_yaw = 0; m_pitch = 89; fit(); update();}
void Panel3DWidget::viewIso()   {m_yaw = -25; m_pitch = 20; fit(); update();}

QMatrix4x4 Panel3DWidget::viewMatrix() const
{
	QMatrix4x4 m;
	m.translate(0, 0, -m_distance);
	m.rotate(m_pitch, 1, 0, 0);
	m.rotate(m_yaw, 0, 1, 0);
	m.translate(-(m_centre + m_pan));
	return m;
}

QMatrix4x4 Panel3DWidget::projectionMatrix(const QSize &size) const
{
	QMatrix4x4 m;
	m.perspective(35.0f, size.height() > 0 ? float(size.width()) / float(size.height()) : 1.0f,
				  qMax(1.0f, m_distance / 100.0f), m_distance * 20.0f);
	return m;
}

QImage Panel3DWidget::render(const QList<Panel3DBody> &bodies, const QSize &size)
{
	Panel3DWidget w;
	w.setBodies(bodies);
	w.viewIso();
	QImage image(size, QImage::Format_ARGB32_Premultiplied);
	QPainter painter(&image);
	w.draw(painter, size);
	return image;
}

void Panel3DWidget::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	draw(painter, size());
	drawAlignment(painter, size());
	painter.setPen(QColor(225, 228, 232, 165));
	if (m_bodies.isEmpty())
		painter.drawText(rect(), Qt::AlignCenter, tr("Nothing to show"));
}

/**
	Paint the scene: the bodies from the farthest to the nearest, each
	with its own faces from the back to the front. A mounting surface lies
	under everything on it and is painted first (last when seen from
	behind).
*/
void Panel3DWidget::draw(QPainter &painter, const QSize &size) const
{
	QLinearGradient background(0, 0, 0, size.height());
	background.setColorAt(0, QColor(55, 59, 66));
	background.setColorAt(1, QColor(19, 21, 24));
	painter.fillRect(QRect(QPoint(0, 0), size), background);

	const QMatrix4x4 view = viewMatrix();
	const QMatrix4x4 projection = projectionMatrix(size);
	const QVector3D eye = view.inverted().map(QVector3D(0, 0, 0));
	const float near_z = -qMax(1.0f, m_distance / 100.0f);
	const float sw = float(size.width()), sh = float(size.height());

		// view space point to the picture; false when behind the eye
	auto project = [&](const QVector3D &v, QPointF *p) {
		if (v.z() > near_z) return false;
		const QVector4D c = projection * QVector4D(v, 1.0f);
		if (qFuzzyIsNull(c.w())) return false;
		*p = QPointF((c.x() / c.w() + 1.0f) * 0.5f * sw, (1.0f - c.y() / c.w()) * 0.5f * sh);
		return true;
	};

	QList<int> order;
	for (int i = 0; i < m_bodies.size(); ++i) order << i;
	const bool from_front = eye.z() >= 0;
	std::sort(order.begin(), order.end(), [&](int a, int b) {
		const Panel3DBody &ba = m_bodies.at(a), &bb = m_bodies.at(b);
		const bool sa = ba.kind == Panel3DBody::Surface, sb = bb.kind == Panel3DBody::Surface;
		if (sa != sb) return from_front ? sa : sb;
		const float da = (((ba.min + ba.max) / 2) - eye).lengthSquared();
		const float db = (((bb.min + bb.max) / 2) - eye).lengthSquared();
		return da > db;
	});

	const QObject *selected = m_selected >= 0 ? m_bodies.at(m_selected).item.data() : nullptr;
	for (int i : std::as_const(order))
	{
		const Panel3DBody &b = m_bodies.at(i);
		QColor colour = b.colour.isValid() ? b.colour : QColor(128, 128, 128);
		if (i == m_selected || (selected && b.item == selected)) colour = QColor(240, 130, 40);
		const bool box = b.mesh.isEmpty();
		const PanelMesh mesh = box ? Panel3D::boxMesh(b.min, b.max) : b.mesh;

		QList<Face> faces;
		faces.reserve(int(mesh.vertices.size() / 3));
			// a box as six quads (two triangles each), a mesh as triangles
		const int step = box ? 6 : 3;
		for (int t = 0; t + step - 1 < mesh.vertices.size(); t += step)
		{
			QVector3D v[4];
			const int corners = box ? 4 : 3;
			if (box) {
				v[0] = view.map(mesh.vertices.at(t));
				v[1] = view.map(mesh.vertices.at(t + 1));
				v[2] = view.map(mesh.vertices.at(t + 2));
				v[3] = view.map(mesh.vertices.at(t + 5));
			} else {
				for (int k = 0; k < 3; ++k) v[k] = view.map(mesh.vertices.at(t + k));
			}
			const QVector3D n = QVector3D::normal(v[0], v[1], v[2]);
				// a box is closed: its faces turned away are hidden
			if (box && QVector3D::dotProduct(n, v[0]) >= 0) continue;
			Face f;
			bool visible = true;
			float depth = 0;
			for (int k = 0; k < corners && visible; ++k) {
				QPointF p;
				visible = project(v[k], &p);
				f.outline << p;
				depth -= v[k].z();
			}
			if (!visible) continue;
			f.depth = depth / corners;
			f.fill = shade(colour, n);
			faces << f;
		}
		if (!box)
			std::sort(faces.begin(), faces.end(), [](const Face &a, const Face &c) {return a.depth > c.depth;});

		painter.setRenderHint(QPainter::Antialiasing, box);
		for (const Face &f : std::as_const(faces)) {
				// a mesh: the outline in the face's own colour closes the
				// gaps between its triangles
			painter.setPen(box ? QPen(colour.darker(185), 0) : QPen(f.fill, 0));
			painter.setBrush(f.fill);
			painter.drawPolygon(f.outline);
		}

			// the holes, on the face of the surface
		if (b.kind == Panel3DBody::Surface && from_front && !b.holes.isEmpty()) {
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setPen(Qt::NoPen);
			painter.setBrush(QColor(26, 26, 31));
			for (const QPolygonF &hole : b.holes) {
				QPolygonF outline;
				bool visible = true;
				for (const QPointF &p : hole) {
					QPointF q;
					visible = visible && project(view.map(QVector3D(float(p.x()), float(p.y()), b.max.z() + 0.05f)), &q);
					outline << q;
				}
				if (visible) painter.drawPolygon(outline);
			}
		}
	}
}

double Panel3DWidget::snapTurn(double turned, double distance, double *step)
{
	double s = 0;
	if (distance >= 1.0 / 3.0 && distance <= 2.0 / 3.0) s = 45;
	else if (distance >= 1.0 && distance <= 1.1) s = 5;
	if (step) *step = s;
	return s > 0 ? qRound(turned / s) * s : qRound(turned * 10) / 10.0;
}

void Panel3DWidget::setAlignmentEnabled(bool on)
{
	m_align = on;
	setMouseTracking(on);
	if (!on) setFacePick(FacePick::None);
	update();
}

void Panel3DWidget::setFacePick(FacePick pick)
{
	if (!m_align || !alignable()) pick = FacePick::None;
	if (pick == m_face_pick) return;
	m_face_pick = pick;
	setCursor(pick != FacePick::None ? Qt::CrossCursor : Qt::ArrowCursor);
	update();
	emit facePickChanged(pick);
}

void Panel3DWidget::setSelectedIndex(int index)
{
	m_selected = index >= 0 && index < m_bodies.size() ? index : -1;
	m_hover_ring = -1;
	setFacePick(FacePick::None);
	update();
}

void Panel3DWidget::setPlacement(int index, const Panel3DPlacement &p)
{
	if (index < 0 || index >= m_bodies.size()) return;
	Panel3DBody &b = m_bodies[index];
	if (b.model.isEmpty()) return;
	b.mesh = Panel3D::placeMesh(b.model, b.footprint_min, b.footprint_max, p, &b.placement);
	b.min = b.mesh.min;
	b.max = b.mesh.max;
	update();
}

void Panel3DWidget::changePlacement(int index, const Panel3DPlacement &p)
{
	if (index < 0 || index >= m_bodies.size() || m_bodies.at(index).model.isEmpty()) return;
	const Panel3DPlacement before = m_bodies.at(index).placement;
	setPlacement(index, p);
	const Panel3DPlacement after = m_bodies.at(index).placement;
	if (after == before) return;
	m_undo << Step{m_bodies.at(index).item, before, after};
	m_redo.clear();
	emit placementChanged(index);
}

void Panel3DWidget::turnSelected(int about, int quarters)
{
	rotateSelected(about, 90.0 * quarters);
}

void Panel3DWidget::rotateSelected(int about, double degrees)
{
	const Panel3DBody *b = alignable();
	if (!b) return;
	changePlacement(m_selected, b->placement.rotated(about, degrees));
}

void Panel3DWidget::shiftSelected(const QVector3D &by)
{
	const Panel3DBody *b = alignable();
	if (!b) return;
	Panel3DPlacement p = b->placement;
	p.offset += by;
	changePlacement(m_selected, p);
}

void Panel3DWidget::undo()
{
	while (!m_undo.isEmpty()) {
		const Step step = m_undo.takeLast();
		for (int i = 0; i < m_bodies.size(); ++i)
			if (step.item && m_bodies.at(i).item == step.item) {
				setPlacement(i, step.before);
				m_redo << step;
				emit placementChanged(i);
				return;
			}
	}
}

void Panel3DWidget::redo()
{
	while (!m_redo.isEmpty()) {
		const Step step = m_redo.takeLast();
		for (int i = 0; i < m_bodies.size(); ++i)
			if (step.item && m_bodies.at(i).item == step.item) {
				setPlacement(i, step.after);
				m_undo << step;
				emit placementChanged(i);
				return;
			}
	}
}

void Panel3DWidget::clearHistory()
{
	m_undo.clear();
	m_redo.clear();
}

const Panel3DBody *Panel3DWidget::alignable() const
{
	if (m_selected < 0 || m_selected >= m_bodies.size()) return nullptr;
	const Panel3DBody &b = m_bodies.at(m_selected);
	return b.model.isEmpty() ? nullptr : &b;
}

bool Panel3DWidget::ringFrame(QVector3D *centre, float *radius) const
{
	const Panel3DBody *b = alignable();
	if (!m_align || !b) return false;
	*centre = (b->min + b->max) / 2;
	const QVector3D extent = b->max - b->min;
	*radius = 0.5f * qMax(extent.x(), qMax(extent.y(), extent.z())) + 0.08f * extent.length();
	return true;
}

bool Panel3DWidget::ringPosition(int axis, const QPoint &pos, double *angle, double *distance) const
{
	QVector3D centre;
	float radius;
	if (!ringFrame(&centre, &radius)) return false;
	QVector3D o, d;
	ray(pos, &o, &d);
	QVector3D n, u, w;
	ringBasis(axis, &u, &w);
	n[axis] = 1;
	const float dn = QVector3D::dotProduct(d, n);
		// the ring seen on edge: no angle to read
	if (qAbs(dn) < 0.02f) return false;
	const float t = QVector3D::dotProduct(centre - o, n) / dn;
	const QVector3D p = o + t * d - centre;
	*angle = qAtan2(double(QVector3D::dotProduct(p, w)), double(QVector3D::dotProduct(p, u)));
	*distance = double(p.length()) / double(radius);
	return true;
}

QList<QPolygonF> Panel3DWidget::rings(const QSize &size) const
{
	QList<QPolygonF> out;
	QVector3D centre;
	float radius;
	if (!ringFrame(&centre, &radius)) return out;
	const QMatrix4x4 view = viewMatrix();
	const QMatrix4x4 projection = projectionMatrix(size);
	const float near_z = -qMax(1.0f, m_distance / 100.0f);
	for (int axis = 0; axis < 3; ++axis) {
		QVector3D u, w;
		ringBasis(axis, &u, &w);
		QPolygonF ring;
		const int n = 72;
		for (int i = 0; i <= n; ++i) {
			const float t = float(i) * 2.0f * float(M_PI) / n;
			const QVector3D v = view.map(centre + radius * (qCos(t) * u + qSin(t) * w));
			if (v.z() > near_z) {ring.clear(); break;}
			const QVector4D c = projection * QVector4D(v, 1.0f);
			ring << QPointF((c.x() / c.w() + 1.0f) * 0.5f * size.width(),
							(1.0f - c.y() / c.w()) * 0.5f * size.height());
		}
		out << ring;
	}
	return out;
}

int Panel3DWidget::ringAt(const QPoint &pos) const
{
	const QList<QPolygonF> all = rings(size());
	int best = -1;
	qreal best_d = 7;   // pixels
	for (int axis = 0; axis < all.size(); ++axis) {
		const QPolygonF &ring = all.at(axis);
		for (int i = 0; i + 1 < ring.size(); ++i) {
			const qreal d = segmentDistance(pos, ring.at(i), ring.at(i + 1));
			if (d < best_d) {
				best_d = d;
				best = axis;
			}
		}
	}
	return best;
}

/**
	The help to align the model picked, on top of the scene: its
	footprint on the layout and the three rings with arrows the way a
	click turns it. While a ring is dragged: only that ring, the circles
	of a third and two thirds of its radius (between them the turn snaps
	to 45 degrees), a scale every 5 degrees just outside it (on it the
	turn snaps to 5 degrees), the angle turned so far and its value.
	While a face is to be clicked, a line saying so.
*/
void Panel3DWidget::drawAlignment(QPainter &painter, const QSize &size) const
{
	const Panel3DBody *b = alignable();
	if (!m_align || !b) return;
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);

	const QMatrix4x4 view = viewMatrix();
	const QMatrix4x4 projection = projectionMatrix(size);
	const float near_z = -qMax(1.0f, m_distance / 100.0f);
	auto project = [&](const QVector3D &world, QPointF *p) {
		const QVector3D v = view.map(world);
		if (v.z() > near_z) return false;
		const QVector4D c = projection * QVector4D(v, 1.0f);
		*p = QPointF((c.x() / c.w() + 1.0f) * 0.5f * size.width(), (1.0f - c.y() / c.w()) * 0.5f * size.height());
		return true;
	};

		// the footprint the model belongs on
	const float z = b->footprint_min.z() + 0.3f;
	const QVector3D corners[4] = {
		QVector3D(b->footprint_min.x(), b->footprint_min.y(), z), QVector3D(b->footprint_max.x(), b->footprint_min.y(), z),
		QVector3D(b->footprint_max.x(), b->footprint_max.y(), z), QVector3D(b->footprint_min.x(), b->footprint_max.y(), z)};
	QPolygonF footprint;
	for (const QVector3D &c : corners) {
		QPointF p;
		if (!project(c, &p)) {footprint.clear(); break;}
		footprint << p;
	}
	if (!footprint.isEmpty()) {
		painter.setBrush(QColor(240, 130, 40, 45));
		painter.setPen(QPen(QColor(255, 196, 120, 230), 1.5, Qt::DashLine));
		painter.drawPolygon(footprint);
	}

	QVector3D centre;
	float radius = 0;
	ringFrame(&centre, &radius);
	auto circle = [&](int axis, float r, double from, double to, int steps) {
		QVector3D u, w;
		ringBasis(axis, &u, &w);
		QPolygonF line;
		for (int i = 0; i <= steps; ++i) {
			const double t = from + (to - from) * i / steps;
			QPointF p;
			if (!project(centre + r * (float(qCos(t)) * u + float(qSin(t)) * w), &p)) return QPolygonF();
			line << p;
		}
		return line;
	};

	if (m_dragging_ring) {
		const int axis = m_press_ring;
		const QColor c = axisColour(axis);
		QVector3D u, w;
		ringBasis(axis, &u, &w);
			// the angle turned, as a slice from where the drag began
		const double from = m_ring_from, to = m_ring_from + qDegreesToRadians(m_ring_snapped);
		const int steps = qMax(2, int(qAbs(to - from) / (M_PI / 90)));
		QPolygonF slice = circle(axis, radius, from, to, steps);
		QPointF mid;
		if (!slice.isEmpty() && project(centre, &mid)) {
			slice.prepend(mid);
			QColor fill = c;
			fill.setAlpha(70);
			painter.setPen(Qt::NoPen);
			painter.setBrush(fill);
			painter.drawPolygon(slice);
		}
			// the bands where the turn snaps
		painter.setBrush(Qt::NoBrush);
		QColor band = c;
		band.setAlpha(m_ring_step == 45 ? 230 : 120);
		painter.setPen(QPen(band, m_ring_step == 45 ? 2.0 : 1.2, Qt::DashLine));
		for (float k : {1.0f / 3.0f, 2.0f / 3.0f}) painter.drawPolyline(circle(axis, k * radius, 0, 2 * M_PI, 72));
		for (int i = 0; i < 72; ++i) {
			const double t = i * 2 * M_PI / 72;
			const bool long_tooth = i % 9 == 0;
			const QVector3D dir = float(qCos(t)) * u + float(qSin(t)) * w;
			QPointF p0, p1;
			if (!project(centre + radius * dir, &p0)
				|| !project(centre + radius * (long_tooth ? 1.1f : 1.05f) * dir, &p1))
				continue;
			QColor tick = c;
			tick.setAlpha(m_ring_step == 5 ? 255 : 150);
			painter.setPen(QPen(tick, long_tooth ? 2.0 : 1.0));
			painter.drawLine(p0, p1);
		}
		painter.setPen(QPen(c.lighter(120), 4, Qt::SolidLine, Qt::RoundCap));
		painter.drawPolyline(circle(axis, radius, 0, 2 * M_PI, 72));

			// the value, by the mouse
		const QString text = QStringLiteral("%1: %2°").arg(QLatin1Char("XYZ"[axis]))
								 .arg(QLocale().toString(m_ring_snapped, 'f', m_ring_step > 0 ? 0 : 1));
		const QString snap = m_ring_step == 45 ? tr("snaps to 45°") : m_ring_step == 5 ? tr("snaps to 5°") : tr("free");
		QFont f = painter.font();
		f.setBold(true);
		painter.setFont(f);
		const QFontMetrics fm(f);
		const QString all = text + QStringLiteral("  ") + snap;
		QRectF r(QPointF(m_ring_mouse) + QPointF(16, 14), QSizeF(fm.horizontalAdvance(all) + 16, fm.height() + 8));
		if (r.right() > size.width()) r.moveRight(m_ring_mouse.x() - 12);
		if (r.bottom() > size.height()) r.moveBottom(m_ring_mouse.y() - 10);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(20, 22, 26, 220));
		painter.drawRoundedRect(r, 6, 6);
		painter.setPen(Qt::white);
		painter.drawText(r.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
		painter.setPen(QColor(200, 200, 200));
		painter.drawText(r.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignRight, snap);
		painter.restore();
		return;
	}

		// the rings, the one under the mouse wider
	const QList<QPolygonF> all = rings(size);
	for (int axis = 0; axis < all.size(); ++axis) {
		const QPolygonF &ring = all.at(axis);
		if (ring.size() < 2) continue;
		const bool hot = axis == m_hover_ring;
		QColor c = axisColour(axis);
		if (hot) c = c.lighter(125);
		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(QColor(0, 0, 0, 110), hot ? 6.5 : 4.5, Qt::SolidLine, Qt::RoundCap));
		painter.drawPolyline(ring);
		painter.setPen(QPen(c, hot ? 4 : 2.4, Qt::SolidLine, Qt::RoundCap));
		painter.drawPolyline(ring);
			// arrow heads the way a click turns
		painter.setPen(Qt::NoPen);
		painter.setBrush(c);
		const int n = int(ring.size()) - 1;
		for (int k = 0; k < 4; ++k) {
			const int i = (k * n) / 4 + n / 8;
			const QPointF tip = ring.at((i + 2) % n), from = ring.at(i);
			QPointF d = tip - from;
			const qreal len = qSqrt(QPointF::dotProduct(d, d));
			if (len < 1) continue;
			d /= len;
			const QPointF across(-d.y(), d.x());
			const qreal s = hot ? 9 : 7;
			painter.drawPolygon(QPolygonF() << tip + d * s << tip + across * s * 0.6 << tip - across * s * 0.6);
		}
			// the name of the axis
		const QPointF at = ring.at(n / 6);
		QFont f = painter.font();
		f.setBold(true);
		painter.setFont(f);
		painter.setPen(c);
		painter.drawText(QRectF(at + QPointF(6, -18), QSizeF(20, 16)), Qt::AlignLeft | Qt::AlignVCenter,
						 QString(QLatin1Char("XYZ"[axis])));
	}

	if (m_face_pick != FacePick::None) {
		const QString text = m_face_pick == FacePick::Front
								 ? tr("Click the face of the model that looks to the front (Esc: cancel)")
								 : tr("Click the face of the model that lies on the mounting plate (Esc: cancel)");
		QFont f = painter.font();
		f.setBold(true);
		painter.setFont(f);
		const QFontMetrics fm(f);
		QRectF r(0, 0, fm.horizontalAdvance(text) + 28, fm.height() + 14);
		r.moveCenter(QPointF(size.width() / 2.0, 14 + r.height() / 2));
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(240, 130, 40, 225));
		painter.drawRoundedRect(r, 8, 8);
		painter.setPen(Qt::white);
		painter.drawText(r, Qt::AlignCenter, text);
	}
	painter.restore();
}

void Panel3DWidget::mousePressEvent(QMouseEvent *event)
{
	m_last = m_press = event->position().toPoint();
	m_press_ring = -1;
	m_dragging_model = m_dragging_ring = false;
	if (!m_align || event->button() != Qt::LeftButton || m_face_pick != FacePick::None) return;
	m_press_ring = ringAt(m_press);
	const Panel3DBody *b = alignable();
	if (m_press_ring < 0 && b && (event->modifiers() & Qt::ControlModifier) && pick(m_press) == m_selected
		&& planeHit(m_press, (b->min.z() + b->max.z()) / 2, &m_drag_from)) {
		m_dragging_model = true;
		m_drag_offset = b->placement.offset;
		m_ring_start = b->placement;
		setCursor(Qt::ClosedHandCursor);
	}
}

void Panel3DWidget::mouseMoveEvent(QMouseEvent *event)
{
	const QPoint p = event->position().toPoint();
	const QPoint d = p - m_last;
	m_last = p;
	if (m_dragging_model) {
		const Panel3DBody *b = alignable();
		QVector3D hit;
		if (b && planeHit(p, m_drag_from.z(), &hit)) {
				// in steps of 0.5 mm, in the plane of the layout
			const QVector3D by = hit - m_drag_from;
			Panel3DPlacement q = b->placement;
			q.offset = m_drag_offset + QVector3D(qRound(by.x() * 2) / 2.0f, qRound(by.y() * 2) / 2.0f, 0);
			if (q != b->placement) {
				setPlacement(m_selected, q);
				emit placementChanged(m_selected);
			}
		}
		return;
	}
	if (event->buttons() == Qt::NoButton) {
		if (m_align && m_face_pick == FacePick::None) {
			const int ring = ringAt(p);
			if (ring != m_hover_ring) {
				m_hover_ring = ring;
				setCursor(ring >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
				update();
			}
		}
		return;
	}
	if (m_press_ring >= 0 && (event->buttons() & Qt::LeftButton)) {
		const Panel3DBody *b = alignable();
		double angle = 0, distance = 0;
		if (!m_dragging_ring) {
				// a drag, not a click: from here on the ring turns the model
			if ((p - m_press).manhattanLength() <= 3 || !b
				|| !ringPosition(m_press_ring, m_press, &m_ring_from, &distance))
				return;
			m_dragging_ring = true;
			m_ring_start = b->placement;
			m_ring_last = m_ring_from;
			m_ring_turned = m_ring_snapped = 0;
			setCursor(Qt::ClosedHandCursor);
		}
		m_ring_mouse = p;
		if (b && ringPosition(m_press_ring, p, &angle, &distance)) {
				// unwound, so turning past half a turn goes on
			double step = angle - m_ring_last;
			while (step > M_PI) step -= 2 * M_PI;
			while (step < -M_PI) step += 2 * M_PI;
			m_ring_turned += qRadiansToDegrees(step);
			m_ring_last = angle;
			m_ring_snapped = snapTurn(m_ring_turned, distance, &m_ring_step);
			setPlacement(m_selected, m_ring_start.rotated(m_press_ring, m_ring_snapped));
			emit placementChanged(m_selected);
		}
		update();
		return;
	}
	if (m_press_ring >= 0) return;
	if (event->buttons() & Qt::LeftButton) {
		m_yaw += d.x() * 0.4f;
		m_pitch = qBound(-89.0f, m_pitch + d.y() * 0.4f, 89.0f);
		update();
	} else if (event->buttons() & (Qt::RightButton | Qt::MiddleButton)) {
			// move in the plane of the view: undo its rotation
		QMatrix4x4 r;
		r.rotate(-m_yaw, 0, 1, 0);
		r.rotate(-m_pitch, 1, 0, 0);
		const float s = m_distance / qMax(1, height()) * 0.7f;
		m_pan += r.map(QVector3D(-d.x() * s, d.y() * s, 0));
		update();
	}
}

void Panel3DWidget::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton) return;
	const QPoint pos = event->position().toPoint();
	if (m_dragging_model || m_dragging_ring) {
			// the whole drag is one step to undo
		const Panel3DBody *b = alignable();
		if (b && b->placement != m_ring_start) {
			m_undo << Step{b->item, m_ring_start, b->placement};
			m_redo.clear();
			emit placementChanged(m_selected);
		}
		m_dragging_model = m_dragging_ring = false;
		m_press_ring = -1;
		setCursor(Qt::ArrowCursor);
		update();
		return;
	}
	if ((pos - m_press).manhattanLength() > 3) return;
	if (m_press_ring >= 0) {
		const int ring = m_press_ring;
		m_press_ring = -1;
		if (ringAt(pos) == ring)
			turnSelected(ring, (event->modifiers() & Qt::ShiftModifier) ? -1 : 1);
		return;
	}
	if (m_face_pick != FacePick::None) {
		const Panel3DBody *b = alignable();
		QVector3D normal;
		if (b && faceAt(pos, &normal)) {
			const QVector3D size = b->footprint_max - b->footprint_min;
			const QVector3D towards(0, 0, m_face_pick == FacePick::Front ? 1.0f : -1.0f);
			setFacePick(FacePick::None);
			changePlacement(m_selected, Panel3D::faceTowards(b->placement, normal, towards, b->model,
															 size.x(), size.y()));
		}
		return;
	}
	m_selected = pick(pos);
	m_hover_ring = -1;
	update();
	emit picked(m_selected >= 0 ? m_bodies.at(m_selected).item.data() : nullptr);
}

void Panel3DWidget::wheelEvent(QWheelEvent *event)
{
	const float steps = event->angleDelta().y() / 120.0f;
	m_distance = qBound(20.0f, m_distance * float(qPow(0.85, steps)), 50000.0f);
	update();
}

/**
	With a model to align: the arrow keys shift it across the layout,
	Page Up and Page Down towards the front and back (1 mm, Shift 10 mm,
	Ctrl 0.1 mm), X, Y and Z turn it by 90 degrees (Shift the other way),
	F asks for the face that lies on the plate, Ctrl+Z and Ctrl+Y (or
	Ctrl+Shift+Z) take a step back and forth, Esc leaves the picking of a
	face.
*/
void Panel3DWidget::keyPressEvent(QKeyEvent *event)
{
	if (m_face_pick != FacePick::None && event->key() == Qt::Key_Escape) {
		setFacePick(FacePick::None);
		event->accept();
		return;
	}
	const Qt::KeyboardModifiers mods = event->modifiers();
	if (m_align && (mods & Qt::ControlModifier)
		&& (event->key() == Qt::Key_Z || event->key() == Qt::Key_Y)) {
		if (event->key() == Qt::Key_Y || (mods & Qt::ShiftModifier)) redo();
		else undo();
		event->accept();
		return;
	}
	if (!m_align || !alignable()) {
		QWidget::keyPressEvent(event);
		return;
	}
	const float step = (mods & Qt::ShiftModifier) ? 10.0f : (mods & Qt::ControlModifier) ? 0.1f : 1.0f;
	const int turn = (mods & Qt::ShiftModifier) ? -1 : 1;
	switch (event->key()) {
		case Qt::Key_Left:     shiftSelected(QVector3D(-step, 0, 0)); break;
		case Qt::Key_Right:    shiftSelected(QVector3D(step, 0, 0)); break;
		case Qt::Key_Down:     shiftSelected(QVector3D(0, -step, 0)); break;
		case Qt::Key_Up:       shiftSelected(QVector3D(0, step, 0)); break;
		case Qt::Key_PageDown: shiftSelected(QVector3D(0, 0, -step)); break;
		case Qt::Key_PageUp:   shiftSelected(QVector3D(0, 0, step)); break;
		case Qt::Key_X:        turnSelected(0, turn); break;
		case Qt::Key_Y:        turnSelected(1, turn); break;
		case Qt::Key_Z:        turnSelected(2, turn); break;
		case Qt::Key_F:        setFacePick(FacePick::Plate); break;
		default:
			QWidget::keyPressEvent(event);
			return;
	}
	event->accept();
}

void Panel3DWidget::leaveEvent(QEvent *event)
{
	if (m_hover_ring >= 0) {
		m_hover_ring = -1;
		update();
	}
	QWidget::leaveEvent(event);
}

void Panel3DWidget::ray(const QPoint &pos, QVector3D *origin, QVector3D *dir) const
{
	const QMatrix4x4 inv = (projectionMatrix(size()) * viewMatrix()).inverted();
	const float x = 2.0f * pos.x() / qMax(1, width()) - 1.0f;
	const float y = 1.0f - 2.0f * pos.y() / qMax(1, height());
	const QVector3D a = inv.map(QVector3D(x, y, -1));
	const QVector3D b = inv.map(QVector3D(x, y, 1));
	*origin = a;
	*dir = (b - a).normalized();
}

bool Panel3DWidget::planeHit(const QPoint &pos, float z, QVector3D *hit) const
{
	QVector3D o, d;
	ray(pos, &o, &d);
	if (qAbs(d.z()) < 1e-6f) return false;
	const float t = (z - o.z()) / d.z();
	if (t < 0) return false;
	*hit = o + t * d;
	return true;
}

bool Panel3DWidget::faceAt(const QPoint &pos, QVector3D *normal) const
{
	const Panel3DBody *b = alignable();
	if (!b) return false;
	QVector3D o, d;
	ray(pos, &o, &d);
	float best = 1e30f;
	bool found = false;
		// Moeller-Trumbore, every triangle of the model
	const QVector<QVector3D> &v = b->mesh.vertices;
	for (int i = 0; i + 2 < v.size(); i += 3) {
		const QVector3D e1 = v.at(i + 1) - v.at(i), e2 = v.at(i + 2) - v.at(i);
		const QVector3D h = QVector3D::crossProduct(d, e2);
		const float det = QVector3D::dotProduct(e1, h);
		if (qAbs(det) < 1e-9f) continue;
		const QVector3D s = o - v.at(i);
		const float u = QVector3D::dotProduct(s, h) / det;
		if (u < 0 || u > 1) continue;
		const QVector3D q = QVector3D::crossProduct(s, e1);
		const float w = QVector3D::dotProduct(d, q) / det;
		if (w < 0 || u + w > 1) continue;
		const float t = QVector3D::dotProduct(e2, q) / det;
		if (t <= 0 || t >= best) continue;
		QVector3D n = QVector3D::crossProduct(e1, e2).normalized();
			// the side seen: STEP faces may point either way
		if (QVector3D::dotProduct(n, d) > 0) n = -n;
		best = t;
		*normal = n;
		found = true;
	}
	return found;
}

int Panel3DWidget::pick(const QPoint &pos) const
{
	QVector3D a, dir;
	ray(pos, &a, &dir);
	int best = -1;
	float best_t = 1e30f;
	for (int i = 0; i < m_bodies.size(); ++i) {
		const Panel3DBody &body = m_bodies.at(i);
		if (!body.item) continue;
		const float t = hitBox(a, dir, body.min, body.max);
			// the surface lies under everything: picked only when nothing else is
		const float bias = body.kind == Panel3DBody::Surface ? 1e6f : 0;
		if (t >= 0 && t + bias < best_t) {
			best_t = t + bias;
			best = i;
		}
	}
	return best;
}

/* ------------------------------------------------------------------ */

Panel3DDialog::Panel3DDialog(Diagram *diagram, QWidget *parent) :
	QDialog(parent),
	m_diagram(diagram)
{
	setObjectName(QStringLiteral("panel_3d_dialog"));
	setWindowTitle(tr("3D view of the cabinet layout"));
	resize(1240, 760);

	m_view = new Panel3DWidget(this);
	m_view->setAlignmentEnabled(true);
	m_status = new QLabel(this);
	m_status->setWordWrap(true);

	auto *row = new QHBoxLayout;
	auto button = [&](const QString &text, const QString &tip, auto slot) {
		auto *b = new QPushButton(text, this);
		b->setToolTip(tip);
		b->setAutoDefault(false);
		connect(b, &QPushButton::clicked, this, slot);
		row->addWidget(b);
		return b;
	};
	button(tr("Iso"), tr("Isometric view"), [this]() {m_view->viewIso();});
	button(tr("Front"), tr("View from the front"), [this]() {m_view->viewFront();});
	button(tr("Top"), tr("View from above"), [this]() {m_view->viewTop();});
	button(tr("Fit"), tr("Show the whole scene"), [this]() {m_view->viewFit();});
	row->addSpacing(12);
	button(tr("Refresh"), tr("Read the layout of the folio again"), [this]() {
		if (settlePending()) reload(true);
	});
	button(tr("Export glTF..."), tr("Save the scene as glTF (.glb) for a 3D viewer or a CAD program"),
		   [this]() {exportGlb();});
	row->addStretch();
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	row->addWidget(buttons);

	auto *top = new QHBoxLayout;
	top->addWidget(m_view, 1);
	top->addWidget(buildAlignPanel());

	auto *layout = new QVBoxLayout(this);
	layout->addLayout(top, 1);
	layout->addWidget(m_status);
	layout->addLayout(row);

		// a click on a body selects its item on the folio
	connect(m_view, &Panel3DWidget::picked, this, [this](QObject *object) {
		updateAlignPanel();
		auto *item = dynamic_cast<QGraphicsItem *>(object);
		if (!m_diagram || !item || item->scene() != m_diagram.data()) return;
		m_diagram->clearSelection();
		item->setSelected(true);
		for (QGraphicsView *v : m_diagram->views()) v->ensureVisible(item);
	});
	connect(m_view, &Panel3DWidget::placementChanged, this, [this]() {updateAlignPanel();});
	connect(m_view, &Panel3DWidget::facePickChanged, this, [this](Panel3DWidget::FacePick pick) {
		const QSignalBlocker block_front(m_front), block_plate(m_plate);
		m_front->setChecked(pick == Panel3DWidget::FacePick::Front);
		m_plate->setChecked(pick == Panel3DWidget::FacePick::Plate);
	});
		// undone or redone in the editor: shown here at once, unless
		// something here is not applied yet
	if (m_diagram)
		connect(&m_diagram->undoStack(), &QUndoStack::indexChanged, this, [this]() {
			if (!m_applying && !pendingCount()) reload(true);
		});
	reload();
}

/**
	The panel beside the view to align the STEP model of the device
	picked: turn it by 90 degrees about each axis, pick the face that
	looks to the front, shift it, back to the automatic fit, and apply or
	discard what was changed.
*/
QWidget *Panel3DDialog::buildAlignPanel()
{
	auto *frame = new QFrame(this);
	frame->setObjectName(QStringLiteral("panel_3d_align"));
	frame->setFrameShape(QFrame::StyledPanel);
	frame->setFixedWidth(290);
	auto *outer = new QVBoxLayout(frame);
	outer->setContentsMargins(0, 0, 0, 0);
		// the tools scroll when the window is low; Apply stays in sight
	auto *scroll = new QScrollArea(frame);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *panel = new QWidget(scroll);
	scroll->setWidget(panel);
	outer->addWidget(scroll, 1);
	auto *v = new QVBoxLayout(panel);

	auto *heading = new QLabel(tr("Align STEP model"), panel);
	QFont bold = heading->font();
	bold.setBold(true);
	bold.setPointSizeF(bold.pointSizeF() * 1.15);
	heading->setFont(bold);
	v->addWidget(heading);

	m_align_title = new QLabel(panel);
	m_align_title->setWordWrap(true);
	m_align_title->setTextInteractionFlags(Qt::TextSelectableByMouse);
	v->addWidget(m_align_title);

	m_align_hint = new QLabel(panel);
	m_align_hint->setWordWrap(true);
	QPalette hint_palette = m_align_hint->palette();
	QColor hint_colour = hint_palette.color(QPalette::WindowText);
	hint_colour.setAlpha(175);
	hint_palette.setColor(QPalette::WindowText, hint_colour);
	m_align_hint->setPalette(hint_palette);
	v->addWidget(m_align_hint);

	m_align_tools = new QWidget(panel);
	auto *tools = new QVBoxLayout(m_align_tools);
	tools->setContentsMargins(0, 0, 0, 0);

	auto *turn_label = new QLabel(tr("Turn by 90°"), m_align_tools);
	turn_label->setFont(QFont(turn_label->font().family(), turn_label->font().pointSize(), QFont::Bold));
	tools->addWidget(turn_label);
	auto *grid = new QGridLayout;
	const QString names[3] = {tr("X"), tr("Y"), tr("Z")};
	const QString about[3] = {tr("across the layout"), tr("up the layout"), tr("out of the layout, towards you")};
	for (int axis = 0; axis < 3; ++axis) {
		auto *name = new QLabel(names[axis], m_align_tools);
		name->setAlignment(Qt::AlignCenter);
		name->setFixedSize(26, 26);
		name->setStyleSheet(QStringLiteral("QLabel{background:%1;color:white;border-radius:13px;font-weight:bold;}")
								.arg(axisColour(axis).name()));
		name->setToolTip(tr("The %1 axis: %2").arg(names[axis], about[axis]));
		grid->addWidget(name, axis, 0);
		for (int k = 0; k < 2; ++k) {
			const bool positive = k == 1;
			auto *b = new QToolButton(m_align_tools);
			b->setIcon(turnIcon(axisColour(axis), positive));
			b->setIconSize(QSize(22, 22));
			b->setText(positive ? tr("+90°") : tr("−90°"));
			b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
			b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
			b->setToolTip(positive ? tr("Turn the model about %1 the way the arrows of its ring point (key %1)").arg(names[axis])
								   : tr("Turn the model about %1 against the arrows of its ring (Shift+%1)").arg(names[axis]));
			b->setObjectName(QStringLiteral("panel_3d_turn_%1%2").arg(QLatin1Char("xyz"[axis])).arg(positive ? '+' : '-'));
			connect(b, &QToolButton::clicked, this, [this, axis, positive]() {
				m_view->turnSelected(axis, positive ? 1 : -1);
			});
			grid->addWidget(b, axis, 1 + k);
		}
	}
	tools->addLayout(grid);

	m_front = new QPushButton(tr("Pick the front face"), m_align_tools);
	m_front->setObjectName(QStringLiteral("panel_3d_front_face"));
	m_front->setCheckable(true);
	m_front->setAutoDefault(false);
	m_front->setToolTip(tr("Then click the face of the model that should look to the front of the cabinet: "
						   "the model is turned so, and about the front so it fits its footprint best"));
	connect(m_front, &QPushButton::toggled, this, [this](bool on) {
		m_view->setFacePick(on ? Panel3DWidget::FacePick::Front : Panel3DWidget::FacePick::None);
		if (on) m_view->setFocus();
	});
	tools->addWidget(m_front);
	m_plate = new QPushButton(tr("Place face on plate (F)"), m_align_tools);
	m_plate->setObjectName(QStringLiteral("panel_3d_plate_face"));
	m_plate->setCheckable(true);
	m_plate->setAutoDefault(false);
	m_plate->setToolTip(tr("Then click the face of the model that lies on the mounting plate or the DIN rail: "
						   "the model is turned so, and about it so it fits its footprint best"));
	connect(m_plate, &QPushButton::toggled, this, [this](bool on) {
		m_view->setFacePick(on ? Panel3DWidget::FacePick::Plate : Panel3DWidget::FacePick::None);
		if (on) m_view->setFocus();
	});
	tools->addWidget(m_plate);

	tools->addSpacing(8);
	auto *angle_label = new QLabel(tr("Rotation"), m_align_tools);
	angle_label->setFont(turn_label->font());
	tools->addWidget(angle_label);
	auto *angles = new QGridLayout;
	for (int k = 0; k < 3; ++k) {
		auto *name = new QLabel(names[k], m_align_tools);
		name->setStyleSheet(QStringLiteral("QLabel{color:%1;font-weight:bold;}").arg(axisColour(k).name()));
		angles->addWidget(name, k, 0);
		m_angle[k] = new QDoubleSpinBox(m_align_tools);
		m_angle[k]->setObjectName(QStringLiteral("panel_3d_angle_%1").arg(QLatin1Char("xyz"[k])));
		m_angle[k]->setRange(-180, 180);
		m_angle[k]->setDecimals(1);
		m_angle[k]->setSingleStep(1);
		m_angle[k]->setWrapping(true);
		m_angle[k]->setSuffix(QStringLiteral("°"));
		m_angle[k]->setAccelerated(true);
		m_angle[k]->setToolTip(tr("The turn about %1 of the layout; the model is turned about x first, then y, then z")
								   .arg(names[k]));
		connect(m_angle[k], &QDoubleSpinBox::valueChanged, this, [this]() {
			if (m_updating) return;
			const int i = m_view->selectedIndex();
			if (i < 0) return;
			Panel3DPlacement p = m_view->bodies().at(i).placement;
			p.automatic = false;
			p.rotation = Panel3DPlacement::fromAngles(
				QVector3D(float(m_angle[0]->value()), float(m_angle[1]->value()), float(m_angle[2]->value())));
				// a step of 90 degrees put on it exactly
			p = p.rotated(0, 0);
			m_view->changePlacement(i, p);
			updateAlignPanel();
		});
		angles->addWidget(m_angle[k], k, 1);
	}
	tools->addLayout(angles);
	auto *drag = new QLabel(tr("Drag a ring to turn freely: between the dashed circles it snaps to 45°, "
							   "on the scale just outside the ring to 5°."), m_align_tools);
	drag->setWordWrap(true);
	drag->setPalette(hint_palette);
	tools->addWidget(drag);

	tools->addSpacing(8);
	auto *shift_label = new QLabel(tr("Shift"), m_align_tools);
	shift_label->setFont(turn_label->font());
	tools->addWidget(shift_label);
	auto *shift = new QGridLayout;
	for (int k = 0; k < 3; ++k) {
		auto *name = new QLabel(names[k], m_align_tools);
		name->setStyleSheet(QStringLiteral("QLabel{color:%1;font-weight:bold;}").arg(axisColour(k).name()));
		shift->addWidget(name, k, 0);
		m_shift[k] = new QDoubleSpinBox(m_align_tools);
		m_shift[k]->setObjectName(QStringLiteral("panel_3d_shift_%1").arg(QLatin1Char("xyz"[k])));
		m_shift[k]->setRange(-1000, 1000);
		m_shift[k]->setDecimals(1);
		m_shift[k]->setSingleStep(0.5);
		m_shift[k]->setSuffix(tr(" mm"));
		m_shift[k]->setAccelerated(true);
		connect(m_shift[k], &QDoubleSpinBox::valueChanged, this, [this, k](double value) {
			if (m_updating) return;
			const int i = m_view->selectedIndex();
			if (i < 0) return;
			Panel3DPlacement p = m_view->bodies().at(i).placement;
			p.offset[k] = float(value);
			m_view->changePlacement(i, p);
			updateAlignPanel();
		});
		shift->addWidget(m_shift[k], k, 1);
	}
	tools->addLayout(shift);
	auto *keys = new QLabel(tr("Or Ctrl + drag the model, or the arrow keys and Page Up/Down "
							   "(Shift: 10 mm, Ctrl: 0.1 mm)."), m_align_tools);
	keys->setWordWrap(true);
	keys->setPalette(hint_palette);
	tools->addWidget(keys);

	tools->addSpacing(8);
	m_align_sizes = new QLabel(m_align_tools);
	m_align_sizes->setWordWrap(true);
	m_align_sizes->setTextFormat(Qt::RichText);
	tools->addWidget(m_align_sizes);

	v->addWidget(m_align_tools);
	v->addStretch();

		// always in sight, under the tools that scroll: the way back
		// and the way out
	auto *line = new QFrame(frame);
	line->setFrameShape(QFrame::HLine);
	line->setFrameShadow(QFrame::Sunken);
	outer->addWidget(line);
	auto *fixed = new QVBoxLayout;
	fixed->setContentsMargins(9, 0, 9, 0);
	m_automatic = new QPushButton(tr("Automatic"), frame);
	m_automatic->setObjectName(QStringLiteral("panel_3d_automatic"));
	m_automatic->setAutoDefault(false);
	m_automatic->setToolTip(tr("Turn the model to fit its footprint again and take the shift away"));
	connect(m_automatic, &QPushButton::clicked, this, [this]() {
		const int i = m_view->selectedIndex();
		if (i < 0) return;
		m_view->changePlacement(i, Panel3DPlacement());
		updateAlignPanel();
	});

	auto *history = new QHBoxLayout;
	m_undo = new QToolButton(frame);
	m_undo->setObjectName(QStringLiteral("panel_3d_undo"));
	m_undo->setText(tr("Undo"));
	m_undo->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));
	m_undo->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_undo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	m_undo->setToolTip(tr("Take back the last turn or shift made here (Ctrl+Z in the view)"));
	connect(m_undo, &QToolButton::clicked, this, [this]() {m_view->undo(); updateAlignPanel();});
	m_redo = new QToolButton(frame);
	m_redo->setObjectName(QStringLiteral("panel_3d_redo"));
	m_redo->setText(tr("Redo"));
	m_redo->setIcon(style()->standardIcon(QStyle::SP_ArrowForward));
	m_redo->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_redo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	m_redo->setToolTip(tr("Make the step taken back again (Ctrl+Y in the view)"));
	connect(m_redo, &QToolButton::clicked, this, [this]() {m_view->redo(); updateAlignPanel();});
	history->addWidget(m_undo);
	history->addWidget(m_redo);
	fixed->addLayout(history);
	fixed->addWidget(m_automatic);
	outer->addLayout(fixed);

	auto *bottom = new QHBoxLayout;
	bottom->setContentsMargins(9, 0, 9, 9);
	m_discard = new QPushButton(tr("Discard"), frame);
	m_discard->setObjectName(QStringLiteral("panel_3d_discard"));
	m_discard->setAutoDefault(false);
	m_discard->setToolTip(tr("Show every model as the project has it again"));
	connect(m_discard, &QPushButton::clicked, this, &Panel3DDialog::discardAlignment);
	m_apply = new QPushButton(tr("Apply"), frame);
	m_apply->setObjectName(QStringLiteral("panel_3d_apply"));
	m_apply->setAutoDefault(false);
	m_apply->setToolTip(tr("Keep the alignment in the project (step_orientation or step_rotation, and step_offset), one undo step"));
	connect(m_apply, &QPushButton::clicked, this, &Panel3DDialog::applyAlignment);
	bottom->addWidget(m_discard);
	bottom->addWidget(m_apply);
	outer->addLayout(bottom);
	return frame;
}

void Panel3DDialog::updateAlignPanel()
{
	if (!m_align_title) return;
	m_updating = true;
	const int i = m_view->selectedIndex();
	const Panel3DBody *b = i >= 0 ? &m_view->bodies().at(i) : nullptr;
	if (!b || b->model.isEmpty()) {
		m_align_tools->setVisible(false);
		if (b && !b->name.isEmpty() && b->kind == Panel3DBody::Device)
			m_align_title->setText(tr("%1 has no STEP model.").arg(b->name));
		else
			m_align_title->clear();
		m_align_hint->setText(PanelStep::available()
								  ? tr("Click a device with a STEP model in the view to turn and shift its model. "
									   "Cabinet layout > Assign STEP model... gives a device one.")
								  : tr("This build reads no STEP models (built without Open CASCADE)."));
	} else {
		m_align_tools->setVisible(true);
		const auto *element = dynamic_cast<Element *>(b->item.data());
		const QString file = element ? QFileInfo(Panel3D::modelPath(const_cast<Element *>(element))).fileName()
									 : QString();
		m_align_title->setText(file.isEmpty() ? b->name : tr("%1 – %2").arg(b->name, file));
		m_align_hint->setText(tr("Click a ring to turn the model by 90° the way its arrows point, "
								 "Shift + click the other way."));
		for (int k = 0; k < 3; ++k) m_shift[k]->setValue(double(b->placement.offset[k]));
		const QVector3D a = b->placement.angles();
		for (int k = 0; k < 3; ++k) m_angle[k]->setValue(double(a[k]));

		const QVector3D model = b->mesh.max - b->mesh.min;
		const QVector3D foot = b->footprint_max - b->footprint_min;
		const float tol = qMax(1.0f, 0.01f * (foot.x() + foot.y()));
		const bool fits = qAbs(model.x() - foot.x()) <= tol && qAbs(model.y() - foot.y()) <= tol;
		QString text = tr("Model: %1 × %2 × %3 mm<br>Footprint: %4 × %5 mm<br>Orientation: %6")
						   .arg(mm(model.x()), mm(model.y()), mm(model.z()), mm(foot.x()), mm(foot.y()),
								orientationLabel(b->placement).toHtmlEscaped());
		if (!fits)
			text += QStringLiteral("<br><span style=\"color:#e8913a\">")
					+ tr("Width and height do not match the footprint: turn the model, or check width_mm and height_mm.")
					+ QStringLiteral("</span>");
		m_align_sizes->setText(text);
	}
	const int pending = pendingCount();
	m_apply->setEnabled(pending > 0 && m_diagram);
	m_discard->setEnabled(pending > 0);
	m_apply->setText(pending > 1 ? tr("Apply (%1)").arg(pending) : tr("Apply"));
	m_undo->setEnabled(m_view->canUndo());
	m_automatic->setEnabled(b && !b->model.isEmpty());
	m_redo->setEnabled(m_view->canRedo());
	m_updating = false;
}

int Panel3DDialog::pendingCount() const
{
	int n = 0;
	for (const Panel3DBody &b : m_view->bodies())
		if (!b.model.isEmpty() && b.item && m_stored.contains(b.item.data())
			&& b.placement != m_stored.value(b.item.data()))
			++n;
	return n;
}

void Panel3DDialog::applyAlignment()
{
	if (!m_diagram) return;
	QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> changes;
	for (const Panel3DBody &b : m_view->bodies()) {
		if (b.model.isEmpty() || !b.item || !m_stored.contains(b.item.data())) continue;
		if (b.placement == m_stored.value(b.item.data())) continue;
		auto *element = dynamic_cast<Element *>(b.item.data());
		if (!element) continue;
		const DiagramContext old_info = element->elementInformations();
		DiagramContext new_info = old_info;
		Panel3D::setPlacement(new_info, b.placement);
		m_stored.insert(b.item.data(), b.placement);
		if (new_info != old_info) changes.insert(element, qMakePair(old_info, new_info));
	}
	if (!changes.isEmpty()) {
		auto *undo = new ChangeElementInformationCommand(changes);
		undo->setText(tr("Align %n STEP model(s)", nullptr, int(changes.size())));
		m_applying = true;
		m_diagram->undoStack().push(undo);
		m_applying = false;
	}
	updateAlignPanel();
}

void Panel3DDialog::discardAlignment()
{
	const QList<Panel3DBody> &bodies = m_view->bodies();
	for (int i = 0; i < bodies.size(); ++i) {
		const Panel3DBody &b = bodies.at(i);
		if (b.model.isEmpty() || !b.item || !m_stored.contains(b.item.data())) continue;
		if (b.placement != m_stored.value(b.item.data()))
			m_view->setPlacement(i, m_stored.value(b.item.data()));
	}
	m_view->clearHistory();
	updateAlignPanel();
}

bool Panel3DDialog::settlePending()
{
	const int pending = pendingCount();
	if (!pending) return true;
	QMessageBox box(QMessageBox::Question, tr("Align STEP model"),
					tr("The alignment of %n STEP model(s) is not applied yet.", nullptr, pending),
					QMessageBox::Cancel, this);
	QPushButton *apply = box.addButton(tr("Apply"), QMessageBox::AcceptRole);
	QPushButton *discard = box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
	box.setDefaultButton(apply);
	box.exec();
	if (box.clickedButton() == apply) applyAlignment();
	else if (box.clickedButton() == discard) discardAlignment();
	else return false;
	return true;
}

void Panel3DDialog::done(int result)
{
	if (!settlePending()) return;
	QDialog::done(result);
}

void Panel3DDialog::reload(bool keep_view)
{
	QStringList notes;
	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	const QList<Panel3DBody> bodies = Panel3D::build(m_diagram, &notes);
	QGuiApplication::restoreOverrideCursor();
	m_stored.clear();
	for (const Panel3DBody &b : bodies)
		if (!b.model.isEmpty() && b.item)
			m_stored.insert(b.item.data(), Panel3D::placementOf(dynamic_cast<Element *>(b.item.data())));
	m_view->setBodies(bodies, keep_view);
	updateAlignPanel();
	QString text;
	if (bodies.isEmpty())
		text = tr("This folio has no mounting surface (Cabinet layout > Insert mounting surface).");
	else
		text = tr("%n bodies; a click selects the part on the folio.", nullptr, int(bodies.size()));
	notes.removeDuplicates();
	const int shown = 6;
	if (!notes.isEmpty()) text += QLatin1Char('\n') + notes.mid(0, shown).join(QLatin1Char('\n'));
	if (notes.size() > shown) text += QLatin1Char('\n') + tr("... and %n more", nullptr, int(notes.size() - shown));
	m_status->setText(text);
}

void Panel3DDialog::exportGlb()
{
	const QList<Panel3DBody> bodies = Panel3D::build(m_diagram);
		// like qet.exportPanel3D: a folio without a mounting surface gives
		// no file (glTF does not allow a scene without nodes)
	if (bodies.isEmpty()) {
		QMessageBox::information(this, tr("Export 3D view"),
								 tr("This folio has no mounting surface: there is nothing to export."));
		return;
	}
	QString path = QFileDialog::getSaveFileName(this, tr("Export 3D view"), QString(),
												tr("glTF binary (*.glb)"));
	if (path.isEmpty()) return;
	if (!path.endsWith(QLatin1String(".glb"), Qt::CaseInsensitive)) path += QStringLiteral(".glb");
	QString error;
	if (!Panel3D::writeGlb(bodies, path, &error))
		QMessageBox::warning(this, tr("Export 3D view"), error);
}
