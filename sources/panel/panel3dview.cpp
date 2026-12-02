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

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QGraphicsView>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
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

} // namespace

Panel3DWidget::Panel3DWidget(QWidget *parent) :
	QWidget(parent)
{
	setMinimumSize(320, 240);
	setFocusPolicy(Qt::StrongFocus);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setToolTip(tr("Drag: turn, right drag: move, wheel: zoom, click: select on the folio"));
}

void Panel3DWidget::setBodies(const QList<Panel3DBody> &bodies)
{
	m_bodies = bodies;
	m_selected = -1;
	fit();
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

void Panel3DWidget::mousePressEvent(QMouseEvent *event)
{
	m_last = m_press = event->position().toPoint();
}

void Panel3DWidget::mouseMoveEvent(QMouseEvent *event)
{
	const QPoint p = event->position().toPoint();
	const QPoint d = p - m_last;
	m_last = p;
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
	if ((event->position().toPoint() - m_press).manhattanLength() > 3) return;
	m_selected = pick(event->position().toPoint());
	update();
	emit picked(m_selected >= 0 ? m_bodies.at(m_selected).item.data() : nullptr);
}

void Panel3DWidget::wheelEvent(QWheelEvent *event)
{
	const float steps = event->angleDelta().y() / 120.0f;
	m_distance = qBound(20.0f, m_distance * float(qPow(0.85, steps)), 50000.0f);
	update();
}

int Panel3DWidget::pick(const QPoint &pos) const
{
	const QMatrix4x4 inv = (projectionMatrix(size()) * viewMatrix()).inverted();
	const float x = 2.0f * pos.x() / qMax(1, width()) - 1.0f;
	const float y = 1.0f - 2.0f * pos.y() / qMax(1, height());
	const QVector3D a = inv.map(QVector3D(x, y, -1));
	const QVector3D b = inv.map(QVector3D(x, y, 1));
	const QVector3D dir = (b - a).normalized();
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
	resize(1000, 720);

	m_view = new Panel3DWidget(this);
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
	button(tr("Refresh"), tr("Read the layout of the folio again"), [this]() {reload();});
	button(tr("Export glTF..."), tr("Save the scene as glTF (.glb) for a 3D viewer or a CAD program"),
		   [this]() {exportGlb();});
	row->addStretch();
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	row->addWidget(buttons);

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(m_view, 1);
	layout->addWidget(m_status);
	layout->addLayout(row);

		// a click on a body selects its item on the folio
	connect(m_view, &Panel3DWidget::picked, this, [this](QObject *object) {
		auto *item = dynamic_cast<QGraphicsItem *>(object);
		if (!m_diagram || !item || item->scene() != m_diagram.data()) return;
		m_diagram->clearSelection();
		item->setSelected(true);
		for (QGraphicsView *v : m_diagram->views()) v->ensureVisible(item);
	});
	reload();
}

void Panel3DDialog::reload()
{
	QStringList notes;
	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	const QList<Panel3DBody> bodies = Panel3D::build(m_diagram, &notes);
	QGuiApplication::restoreOverrideCursor();
	m_view->setBodies(bodies);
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
