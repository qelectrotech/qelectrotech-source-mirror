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
#include "panel3d.h"

#include "panellayout.h"
#include "../diagram.h"
#include "../diagramcontext.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix3x3>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>
#include <QtMath>

#include <array>
#include <cstring>
#include <utility>

namespace {

	/// space between two surfaces of one folio, side by side in the scene
constexpr float kSurfaceGap = 150;

QRectF sceneRectOf(QetShapeItem *shape)
{
	return shape->mapToScene(shape->rect().normalized()).boundingRect();
}

/**
	A rectangle of the folio (scene units) in the scene of a surface:
	millimetres from its bottom left corner, y up, moved by @p offset_x.
*/
QRectF toScene3D(const QRectF &scene, const QRectF &surface, double k, float offset_x)
{
	return QRectF(QPointF(offset_x + (scene.left() - surface.left()) * k, (surface.bottom() - scene.bottom()) * k),
				  QPointF(offset_x + (scene.right() - surface.left()) * k, (surface.bottom() - scene.top()) * k));
}

QPointF toScene3D(const QPointF &scene, const QRectF &surface, double k, float offset_x)
{
	return QPointF(offset_x + (scene.x() - surface.left()) * k, (surface.bottom() - scene.y()) * k);
}

/// the outline of a hole in the scene of its surface
QPolygonF holeOutline(const PanelHole &hole, const PanelLayout &layout, float offset_x)
{
	const double k = layout.mmPerUnit();
	const QPointF c = toScene3D(layout.toScene(QPointF(hole.x, hole.y)), layout.sceneRect(), k, offset_x);
	QPolygonF outline;
	if (hole.type == PanelHole::Drill || hole.type == PanelHole::Thread) {
		const double r = qMax(0.5, hole.d1 / 2);
		for (int s = 0; s < 16; ++s) {
			const double a = s * M_PI / 8;
			outline << c + QPointF(r * qCos(a), r * qSin(a));
		}
		return outline;
	}
		// rectangle and slot: their outline box, turned with the hole
	const double w = hole.d1 / 2, h = hole.d2 / 2;
	const double a = qDegreesToRadians(hole.angle), ca = qCos(a), sa = qSin(a);
	for (const QPointF &p : {QPointF(-w, -h), QPointF(w, -h), QPointF(w, h), QPointF(-w, h)})
		outline << c + QPointF(p.x() * ca - p.y() * sa, p.x() * sa + p.y() * ca);
	return outline;
}

void appendBox(PanelMesh &m, const QVector3D &lo, const QVector3D &hi)
{
	const QVector3D c[8] = {{lo.x(), lo.y(), lo.z()}, {hi.x(), lo.y(), lo.z()},
							{hi.x(), hi.y(), lo.z()}, {lo.x(), hi.y(), lo.z()},
							{lo.x(), lo.y(), hi.z()}, {hi.x(), lo.y(), hi.z()},
							{hi.x(), hi.y(), hi.z()}, {lo.x(), hi.y(), hi.z()}};
	static const int f[6][4] = {{4, 5, 6, 7}, {1, 0, 3, 2}, {5, 1, 2, 6},
								{0, 4, 7, 3}, {7, 6, 2, 3}, {0, 1, 5, 4}};
	static const QVector3D n[6] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0},
								   {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
	for (int s = 0; s < 6; ++s)
		for (int t : {0, 1, 2, 0, 2, 3}) {
			m.vertices << c[f[s][t]];
			m.normals << n[s];
		}
	m.min = lo;
	m.max = hi;
}

void appendFloats(QByteArray &bin, const QVector3D &v)
{
	for (int k = 0; k < 3; ++k) {
		const float f = v[k];
		quint32 u;
		memcpy(&u, &f, 4);
		u = qToLittleEndian(u);
		bin.append(reinterpret_cast<const char *>(&u), 4);
	}
}

void appendU32(QByteArray &out, quint32 value)
{
	value = qToLittleEndian(value);
	out.append(reinterpret_cast<const char *>(&value), 4);
}

} // namespace

/* ------------------------------------------------------------------ */

namespace {

	/// the turn as a matrix, in double; entries within 1e-4 of -1, 0 or 1
	/// put on them
std::array<std::array<double, 3>, 3> turnMatrix(const QQuaternion &q)
{
	const QMatrix3x3 m = q.normalized().toRotationMatrix();
	std::array<std::array<double, 3>, 3> r{};
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) {
			double v = double(m(i, j));
			for (double whole : {-1.0, 0.0, 1.0})
				if (qAbs(v - whole) < 1e-4) v = whole;
			r[i][j] = v;
		}
	return r;
}

	/// every entry of the matrix is -1, 0 or 1: a step of 90 degrees.
	/// 1e-4 is about 0.006 degrees.
bool isQuarterMatrix(const QQuaternion &q)
{
	const auto m = turnMatrix(q);
	for (const auto &row : m)
		for (double v : row)
			if (v != -1.0 && v != 0.0 && v != 1.0) return false;
	return true;
}

	/// the quaternion of a matrix whose entries are exactly -1, 0 and 1
QQuaternion exactQuarter(const QQuaternion &q)
{
	const auto m = turnMatrix(q);
	QMatrix3x3 e;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) e(i, j) = float(m[i][j]);
	return QQuaternion::fromRotationMatrix(e).normalized();
}

QVector3D axisVector(int axis)
{
	return QVector3D(axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f);
}

} // namespace

QVector3D Panel3DPlacement::map(const QVector3D &v) const
{
	const auto m = turnMatrix(rotation);
	QVector3D r;
	for (int i = 0; i < 3; ++i)
		r[i] = float(m[i][0] * double(v.x()) + m[i][1] * double(v.y()) + m[i][2] * double(v.z()));
	return r;
}

bool Panel3DPlacement::isQuarter() const
{
	return isQuarterMatrix(rotation);
}

Panel3DPlacement Panel3DPlacement::rotated(int about, double degrees) const
{
	Panel3DPlacement p = *this;
	p.automatic = false;
	if (about < 0 || about > 2) return p;
		// about the layout axis: after the turn the model already has
	p.rotation = (QQuaternion::fromAxisAndAngle(axisVector(about), float(degrees)) * rotation).normalized();
	if (isQuarterMatrix(p.rotation)) p.rotation = exactQuarter(p.rotation);
	return p;
}

QVector3D Panel3DPlacement::angles() const
{
		// R = Rz(c) Ry(b) Rx(a): about x first, then y, then z
	const auto m = turnMatrix(rotation);
	double a, b, c;
	if (qAbs(m[2][0]) < 1.0 - 1e-9) {
		b = qAsin(-m[2][0]);
		a = qAtan2(m[2][1], m[2][2]);
		c = qAtan2(m[1][0], m[0][0]);
	} else {
			// y at +-90 degrees: only a + c or a - c is known, put it in c
		b = m[2][0] < 0 ? M_PI / 2 : -M_PI / 2;
		a = 0;
		c = qAtan2(-m[0][1], m[1][1]);
	}
	auto deg = [](double r) {
		double d = qRadiansToDegrees(r);
		if (qAbs(d) < 1e-9) d = 0;
		if (d <= -180.0 + 1e-9) d = 180.0;
		return float(d);
	};
	return QVector3D(deg(a), deg(b), deg(c));
}

QQuaternion Panel3DPlacement::fromAngles(const QVector3D &d)
{
	return (QQuaternion::fromAxisAndAngle(axisVector(2), d.z())
			* QQuaternion::fromAxisAndAngle(axisVector(1), d.y())
			* QQuaternion::fromAxisAndAngle(axisVector(0), d.x())).normalized();
}

QString Panel3DPlacement::orientationText() const
{
	if (!isQuarter()) return QString();
	const auto m = turnMatrix(rotation);
	QString text;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			if (m[i][j] != 0.0) {
				text += QLatin1Char(m[i][j] < 0 ? '-' : '+');
				text += QLatin1Char("xyz"[j]);
			}
	return text;
}

QString Panel3DPlacement::rotationText() const
{
	const QVector3D a = angles();
	QStringList parts;
	for (int k = 0; k < 3; ++k) {
		const double v = qRound(double(a[k]) * 100) / 100.0;
		parts << QString::number(qFuzzyIsNull(v) ? 0.0 : v, 'g', 10);
	}
	return parts.join(QLatin1Char(' '));
}

QString Panel3DPlacement::offsetText() const
{
	QStringList parts;
	for (int k = 0; k < 3; ++k) {
		const double v = qRound(double(offset[k]) * 10) / 10.0;
		parts << QString::number(qFuzzyIsNull(v) ? 0.0 : v, 'g', 10);
	}
	return parts.join(QLatin1Char(' '));
}

bool Panel3DPlacement::parseOrientation(const QString &text, Panel3DPlacement *p)
{
	static const QRegularExpression re(QStringLiteral("^\\s*([+-]?)([xyz])\\s*([+-]?)([xyz])\\s*([+-]?)([xyz])\\s*$"),
									   QRegularExpression::CaseInsensitiveOption);
	const QRegularExpressionMatch m = re.match(text);
	if (!m.hasMatch()) return false;
		// row i of the matrix: the axis of the model x, y or z of the
		// layout is, with its sign
	QMatrix3x3 r;
	r.fill(0);
	int seen = 0;
	for (int i = 0; i < 3; ++i) {
		const int j = m.captured(2 + 2 * i).toLower().at(0).unicode() - 'x';
		r(i, j) = m.captured(1 + 2 * i) == QLatin1String("-") ? -1.0f : 1.0f;
		seen |= 1 << j;
	}
	if (seen != 7) return false;
		// a turn, not a mirror: the determinant is 1
	const double det = double(r(0, 0)) * (double(r(1, 1)) * r(2, 2) - double(r(1, 2)) * r(2, 1))
					   - double(r(0, 1)) * (double(r(1, 0)) * r(2, 2) - double(r(1, 2)) * r(2, 0))
					   + double(r(0, 2)) * (double(r(1, 0)) * r(2, 1) - double(r(1, 1)) * r(2, 0));
	if (det < 0.5) return false;
	if (p) {
		p->automatic = false;
		p->rotation = QQuaternion::fromRotationMatrix(r).normalized();
	}
	return true;
}

bool Panel3DPlacement::parseRotation(const QString &text, Panel3DPlacement *p)
{
	QVector3D a;
	if (!parseOffset(text, &a)) return false;
	if (p) {
		p->automatic = false;
		p->rotation = fromAngles(a);
		if (isQuarterMatrix(p->rotation)) p->rotation = exactQuarter(p->rotation);
	}
	return true;
}

bool Panel3DPlacement::parseOffset(const QString &text, QVector3D *offset)
{
	const QStringList parts = text.split(QRegularExpression(QStringLiteral("[\\s;]+")), Qt::SkipEmptyParts);
	if (parts.size() != 3) return false;
	QVector3D v;
	for (int k = 0; k < 3; ++k) {
		bool ok = false;
		const double d = parts.at(k).toDouble(&ok);
		if (!ok || !qIsFinite(d)) return false;
		v[k] = float(d);
	}
	if (offset) *offset = v;
	return true;
}

bool Panel3DPlacement::operator==(const Panel3DPlacement &other) const
{
	if (automatic != other.automatic) return false;
	if (!automatic) {
		const auto m = turnMatrix(rotation), n = turnMatrix(other.rotation);
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				if (qAbs(m[i][j] - n[i][j]) > 1e-4) return false;
	}
	return (offset - other.offset).length() < 0.05f;
}

/* ------------------------------------------------------------------ */

QString Panel3D::modelKey()
{
	return QStringLiteral("step_file");
}

QString Panel3D::orientationKey()
{
	return QStringLiteral("step_orientation");
}

QString Panel3D::rotationKey()
{
	return QStringLiteral("step_rotation");
}

QString Panel3D::offsetKey()
{
	return QStringLiteral("step_offset");
}

Panel3DPlacement Panel3D::placementOf(Element *element)
{
	Panel3DPlacement p;
	if (!element) return p;
	const DiagramContext info = element->elementInformations();
	const QString orientation = info.value(orientationKey()).toString().trimmed();
	if (orientation.isEmpty() || !Panel3DPlacement::parseOrientation(orientation, &p))
		Panel3DPlacement::parseRotation(info.value(rotationKey()).toString(), &p);
	Panel3DPlacement::parseOffset(info.value(offsetKey()).toString(), &p.offset);
	return p;
}

void Panel3D::setPlacement(DiagramContext &info, const Panel3DPlacement &p)
{
	info.remove(orientationKey());
	info.remove(rotationKey());
	if (!p.automatic) {
		if (p.isQuarter()) info.addValue(orientationKey(), p.orientationText());
		else info.addValue(rotationKey(), p.rotationText());
	}
	if (p.offset.length() < 0.05f) info.remove(offsetKey());
	else info.addValue(offsetKey(), p.offsetText());
}

QString Panel3D::modelPath(Element *element)
{
	if (!element) return QString();
	const QString file = element->elementInformations().value(modelKey()).toString().trimmed();
	if (file.isEmpty() || QFileInfo(file).isAbsolute()) return file;
	QETProject *project = element->diagram() ? element->diagram()->project() : nullptr;
	if (!project || project->filePath().isEmpty()) return file;
	return QDir(QFileInfo(project->filePath()).absolutePath()).filePath(file);
}

PanelMesh Panel3D::boxMesh(const QVector3D &lo, const QVector3D &hi)
{
	PanelMesh m;
	appendBox(m, lo, hi);
	return m;
}

PanelMesh Panel3D::fitMesh(const PanelMesh &in, const QVector3D &lo, const QVector3D &hi)
{
	return placeMesh(in, lo, hi, Panel3DPlacement());
}

PanelMesh Panel3D::placeMesh(const PanelMesh &in, const QVector3D &lo, const QVector3D &hi,
							 const Panel3DPlacement &placement, Panel3DPlacement *used)
{
	Panel3DPlacement p = placement;
	if (in.isEmpty()) {
		if (used) *used = p;
		return in;
	}
	if (p.automatic) {
		const QVector3D want = hi - lo;
		const QVector3D have = in.max - in.min;
			// the axis order that makes the model's extents closest to the box
		static const std::array<std::array<int, 3>, 6> perms = {{
			{{0, 1, 2}}, {{0, 2, 1}}, {{1, 0, 2}}, {{1, 2, 0}}, {{2, 0, 1}}, {{2, 1, 0}}}};
		std::array<float, 6> errs{};
		float min_err = 1e30f;
		for (int i = 0; i < 6; ++i) {
			float err = 0;
			for (int k = 0; k < 3; ++k) {
					// a box without depth: only the width and height decide
				if (k == 2 && want.z() <= 0.01f) continue;
				err += qAbs(have[perms[i][k]] - want[k]);
			}
			errs[i] = err;
			min_err = qMin(min_err, err);
		}
			// when several orders fit about equally well (a device whose
			// height and depth differ by a millimetre), keep the order the
			// file has: manufacturers model devices in their mounting position
		const float tol = qMax(2.0f, 0.03f * (want.x() + want.y()));
		int best = 0;
		while (best < 5 && errs[best] > min_err + tol) ++best;
			// an odd permutation mirrors the model: flip x back
		const bool odd = (best == 1 || best == 2 || best == 5);
		QMatrix3x3 r;
		r.fill(0);
		for (int k = 0; k < 3; ++k) r(k, perms[best][k]) = (k == 0 && odd) ? -1.0f : 1.0f;
		p.rotation = QQuaternion::fromRotationMatrix(r).normalized();
	}

	PanelMesh out;
	out.vertices.reserve(in.vertices.size());
	out.normals.reserve(in.normals.size());
	QVector3D mlo(1e30f, 1e30f, 1e30f), mhi(-1e30f, -1e30f, -1e30f);
	for (const QVector3D &v : in.vertices) {
		const QVector3D r = p.map(v);
		out.vertices << r;
		for (int k = 0; k < 3; ++k) {
			mlo[k] = qMin(mlo[k], r[k]);
			mhi[k] = qMax(mhi[k], r[k]);
		}
	}
		// a turn keeps every triangle turned the way it was
	for (const QVector3D &n : in.normals) out.normals << p.map(n);
	const QVector3D shift = QVector3D((lo.x() + hi.x()) / 2 - (mlo.x() + mhi.x()) / 2,
									  (lo.y() + hi.y()) / 2 - (mlo.y() + mhi.y()) / 2,
									  lo.z() - mlo.z())
							+ p.offset;
	for (QVector3D &v : out.vertices) v += shift;
	out.min = mlo + shift;
	out.max = mhi + shift;
	if (used) *used = p;
	return out;
}

Panel3DPlacement Panel3D::faceTowards(const Panel3DPlacement &p, const QVector3D &normal,
									  const QVector3D &towards, const PanelMesh &model,
									  float width, float height)
{
	QVector3D n = normal.normalized();
	const QVector3D to = towards.normalized();
	if (n.isNull() || to.isNull()) return p;
		// a face within a degree of an axis is meant to be on it
	for (int k = 0; k < 3; ++k) {
		QVector3D e;
		e[k] = n[k] < 0 ? -1.0f : 1.0f;
		if (QVector3D::dotProduct(n, e) > qCos(qDegreesToRadians(1.0))) n = e;
	}
	Panel3DPlacement q = p;
	q.automatic = false;
	const float d = QVector3D::dotProduct(n, to);
	QQuaternion turn;
	if (d < -0.9999f) {
			// the other way round: half a turn about an axis across
		const int across = qAbs(to.x()) < 0.9f ? 0 : 1;
		turn = QQuaternion::fromAxisAndAngle(QVector3D(across == 0, across == 1, 0), 180);
	} else {
		turn = QQuaternion::rotationTo(n, to);
	}
	q.rotation = (turn * q.rotation).normalized();
	if (isQuarterMatrix(q.rotation)) q.rotation = exactQuarter(q.rotation);

	int about = 0;
	for (int k = 1; k < 3; ++k)
		if (qAbs(to[k]) > qAbs(to[about])) about = k;
	const int u = (about + 1) % 3, w = (about + 2) % 3;

		// then about that axis so the edges of the model run along the
		// layout: the turn (within a quarter) that makes the box around it,
		// seen along that axis, smallest; no turn when it is as small
	if (!q.isQuarter() && !model.vertices.isEmpty()) {
		QVector<QPointF> flat;
		flat.reserve(model.vertices.size());
		for (const QVector3D &v : model.vertices) {
			const QVector3D r = q.map(v);
			flat << QPointF(double(r[u]), double(r[w]));
		}
		auto area = [&](double degrees) {
			const double c = qCos(qDegreesToRadians(degrees)), sn = qSin(qDegreesToRadians(degrees));
			double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
			for (const QPointF &f : std::as_const(flat)) {
				const double x = c * f.x() - sn * f.y(), y = sn * f.x() + c * f.y();
				x0 = qMin(x0, x); x1 = qMax(x1, x);
				y0 = qMin(y0, y); y1 = qMax(y1, y);
			}
			return (x1 - x0) * (y1 - y0);
		};
		double best_angle = 0, best_area = area(0);
		const double none = best_area;
		for (double step : {0.5, 0.05, 0.005}) {
			const double from = best_angle;
			const double span = step == 0.5 ? 45.0 : step * 10;
			for (double a = from - span; a <= from + span + 1e-9; a += step) {
				const double v = area(a);
				if (v < best_area) {
					best_area = v;
					best_angle = a;
				}
			}
		}
		if (best_area < none * (1.0 - 1e-4)) q = q.rotated(about, best_angle);
	}

		// last, the quarter turn that fits the footprint best, the fewest
		// on a tie
	Panel3DPlacement best = q;
	float best_err = 1e30f;
	for (int quarters : {0, 1, 3, 2}) {
		const Panel3DPlacement t = q.turned(about, quarters);
		QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
		for (const QVector3D &v : model.vertices) {
			const QVector3D r = t.map(v);
			for (int k = 0; k < 3; ++k) {
				lo[k] = qMin(lo[k], r[k]);
				hi[k] = qMax(hi[k], r[k]);
			}
		}
		const float err = qAbs((hi.x() - lo.x()) - width) + qAbs((hi.y() - lo.y()) - height);
		if (err < best_err - 0.01f) {
			best_err = err;
			best = t;
		}
	}
	return best;
}

/**
	@brief Panel3D::build
	Every mounting surface of @p diagram as a plate of its size and
	thickness with its holes, the DIN rails and ducts on it as boxes of
	their width and depth, the devices as boxes of their width, height and
	depth -- or as the STEP model in their information step_file, fitted
	to their footprint. A device on a DIN rail stands on the rail. Several
	surfaces of one folio are put side by side.
*/
QList<Panel3DBody> Panel3D::build(Diagram *diagram, QStringList *notes)
{
	QList<Panel3DBody> bodies;
	if (!diagram) return bodies;
	float offset_x = 0;
	bool told_no_step = false;
	for (QetShapeItem *surface : PanelLayout::surfaces(diagram))
	{
		const PanelLayout layout(surface);
		const PanelData sd = layout.surfaceData();
		const QRectF rect = layout.sceneRect();
		const double k = layout.mmPerUnit();
		const float w = float(layout.widthMm()), h = float(layout.heightMm());
		const float t = float(qMax(0.5, sd.thickness));

		Panel3DBody plate;
		plate.kind = Panel3DBody::Surface;
		plate.min = QVector3D(offset_x, 0, -t);
		plate.max = QVector3D(offset_x + w, h, 0);
		plate.colour = QColor(200, 200, 196);
		plate.item = surface;
		plate.name = layout.name();
		for (const PanelHole &hole : layout.holes())
			plate.holes << holeOutline(hole, layout, offset_x);
		bodies << plate;

		QList<QPair<QRectF, float>> rails;   // footprint, top
		for (const PanelProfile &p : layout.profiles())
		{
			Panel3DBody b;
			const bool rail = p.data.role == PanelData::DinRail;
			b.kind = rail ? Panel3DBody::DinRail : Panel3DBody::Duct;
			const QRectF r = toScene3D(sceneRectOf(p.shape), rect, k, offset_x);
			float depth = float(p.data.depth);
			if (depth <= 0) depth = float(PanelData::defaults(p.data.role).depth);
			b.min = QVector3D(float(r.left()), float(r.top()), 0);
			b.max = QVector3D(float(r.right()), float(r.bottom()), depth);
			b.colour = rail ? QColor(170, 175, 182) : QColor(150, 152, 156);
			b.item = p.shape;
			b.name = p.data.designation;
			if (rail) rails << qMakePair(r, depth);
			bodies << b;
		}

		for (const PanelDevice &d : layout.devices())
		{
			Panel3DBody b;
			b.kind = Panel3DBody::Device;
			const QRectF r = toScene3D(layout.toSceneRect(d.rect_mm), rect, k, offset_x);
				// on a DIN rail: its back on the top of the rail
			float z0 = 0;
			if (d.on_rail)
				for (const auto &rail : std::as_const(rails))
					if (rail.first.intersects(r)) z0 = qMax(z0, rail.second);
			float depth = float(d.depth_mm);
			const bool no_depth = depth <= 0;
			if (no_depth) depth = float(kDefaultDepthMm);
			b.min = QVector3D(float(r.left()), float(r.top()), z0);
			b.max = QVector3D(float(r.right()), float(r.bottom()), z0 + depth);
			b.colour = QColor(90, 110, 140);
			b.item = d.element;
			b.name = d.designation;

			const QString file = modelPath(d.element);
			if (!file.isEmpty()) {
				QString error;
				const PanelMesh mesh = PanelStep::available() ? PanelStep::load(file, &error) : PanelMesh();
				if (!mesh.isEmpty()) {
						// the footprint decides how the model stands, unless
						// the user turned it; its depth is the model's own
					b.model = mesh;
					b.footprint_min = b.min;
					b.footprint_max = QVector3D(b.max.x(), b.max.y(), b.min.z());
					b.mesh = placeMesh(mesh, b.footprint_min, b.footprint_max, placementOf(d.element),
									   &b.placement);
					b.min = b.mesh.min;
					b.max = b.mesh.max;
					b.colour = QColor(120, 125, 135);
				} else if (notes) {
					if (!PanelStep::available()) {
						if (!told_no_step)
							*notes << tr("Built without Open CASCADE: devices with a STEP model are shown as boxes.");
						told_no_step = true;
					} else {
						*notes << tr("%1: %2").arg(d.designation, error);
					}
				}
			}
			if (b.mesh.isEmpty() && no_depth && notes)
				*notes << tr("%1: no depth given, shown %2 mm deep")
							  .arg(d.designation).arg(kDefaultDepthMm);
			bodies << b;
		}
		offset_x += w + kSurfaceGap;
	}
	return bodies;
}

/**
	@brief Panel3D::glb
	The scene as one binary glTF 2.0 file (.glb), in metres with y up:
	every body one node with one mesh in its colour, its STEP model or its
	box. Holes are left out.
*/
QByteArray Panel3D::glb(const QList<Panel3DBody> &bodies)
{
	QByteArray bin;
	QJsonArray buffer_views, accessors, meshes, nodes, materials, scene_nodes;
	auto append = [&](const QVector<QVector3D> &data, bool positions) {
		const int offset = int(bin.size());
		QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
		for (const QVector3D &v : data) {
			appendFloats(bin, v);
			for (int k = 0; k < 3; ++k) {
				lo[k] = qMin(lo[k], v[k]);
				hi[k] = qMax(hi[k], v[k]);
			}
		}
		buffer_views.append(QJsonObject{{"buffer", 0}, {"byteOffset", offset},
										{"byteLength", int(data.size() * 12)}, {"target", 34962}});
		QJsonObject a{{"bufferView", int(buffer_views.size() - 1)}, {"componentType", 5126},
					  {"count", int(data.size())}, {"type", "VEC3"}};
		if (positions) {
			a.insert("min", QJsonArray{lo.x(), lo.y(), lo.z()});
			a.insert("max", QJsonArray{hi.x(), hi.y(), hi.z()});
		}
		accessors.append(a);
		return int(accessors.size() - 1);
	};
	for (const Panel3DBody &b : bodies)
	{
		const PanelMesh mesh = b.mesh.isEmpty() ? boxMesh(b.min, b.max) : b.mesh;
		QVector<QVector3D> pos, nor;
		pos.reserve(mesh.vertices.size());
		nor.reserve(mesh.vertices.size());
		for (int i = 0; i < mesh.vertices.size(); ++i) {
			pos << mesh.vertices.at(i) / 1000.0f;
			const QVector3D n = mesh.normals.value(i).normalized();
			nor << (n.isNull() ? QVector3D(0, 0, 1) : n);
		}
		if (pos.isEmpty()) continue;
		const int pa = append(pos, true);
		const int na = append(nor, false);
		const QColor c = b.colour.isValid() ? b.colour : QColor(128, 128, 128);
		materials.append(QJsonObject{
			{"pbrMetallicRoughness", QJsonObject{
				{"baseColorFactor", QJsonArray{c.redF(), c.greenF(), c.blueF(), 1.0}},
				{"metallicFactor", 0.1}, {"roughnessFactor", 0.7}}},
			{"doubleSided", true}});
		meshes.append(QJsonObject{{"primitives", QJsonArray{QJsonObject{
			{"attributes", QJsonObject{{"POSITION", pa}, {"NORMAL", na}}},
			{"material", int(materials.size() - 1)}}}}});
		nodes.append(QJsonObject{
			{"mesh", int(meshes.size() - 1)},
			{"name", b.name.isEmpty() ? QStringLiteral("body%1").arg(nodes.size()) : b.name}});
		scene_nodes.append(int(nodes.size() - 1));
	}
	while (bin.size() % 4) bin.append(char(0));
	QJsonObject gltf{
		{"asset", QJsonObject{{"version", "2.0"}, {"generator", "QElectroTech cabinet layout"}}},
		{"scene", 0},
		{"scenes", QJsonArray{QJsonObject{{"nodes", scene_nodes}}}},
		{"nodes", nodes}};
	if (!meshes.isEmpty()) {
		gltf.insert("meshes", meshes);
		gltf.insert("materials", materials);
		gltf.insert("accessors", accessors);
		gltf.insert("bufferViews", buffer_views);
		gltf.insert("buffers", QJsonArray{QJsonObject{{"byteLength", int(bin.size())}}});
	}
	QByteArray json = QJsonDocument(gltf).toJson(QJsonDocument::Compact);
	while (json.size() % 4) json.append(' ');

	QByteArray out;
	const quint32 total = quint32(12 + 8 + json.size() + (bin.isEmpty() ? 0 : 8 + bin.size()));
	appendU32(out, 0x46546C67);   // "glTF"
	appendU32(out, 2);
	appendU32(out, total);
	appendU32(out, quint32(json.size()));
	appendU32(out, 0x4E4F534A);   // "JSON"
	out.append(json);
	if (!bin.isEmpty()) {
		appendU32(out, quint32(bin.size()));
		appendU32(out, 0x004E4942);   // "BIN"
		out.append(bin);
	}
	return out;
}

bool Panel3D::writeGlb(const QList<Panel3DBody> &bodies, const QString &path, QString *error)
{
		// glTF 2.0 does not allow a scene without nodes
	if (bodies.isEmpty()) {
		if (error) *error = tr("There is nothing to export: the folio has no mounting surface.");
		return false;
	}
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly)) {
		if (error) *error = file.errorString();
		return false;
	}
	file.write(glb(bodies));
	if (!file.commit()) {
		if (error) *error = file.errorString();
		return false;
	}
	return true;
}
