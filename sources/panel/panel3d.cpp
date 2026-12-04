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
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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

QString Panel3D::modelKey()
{
	return QStringLiteral("step_file");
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
	if (in.isEmpty()) return in;
	const QVector3D want = hi - lo;
	const QVector3D have = in.max - in.min;
		// the axis order that makes the model's extents closest to the box
	static const std::array<std::array<int, 3>, 6> perms = {{
		{{0, 1, 2}}, {{0, 2, 1}}, {{1, 0, 2}}, {{1, 2, 0}}, {{2, 0, 1}}, {{2, 1, 0}}}};
	std::array<float, 6> errs{};
	float min_err = 1e30f;
	for (int p = 0; p < 6; ++p) {
		float err = 0;
		for (int k = 0; k < 3; ++k) {
				// a box without depth: only the width and height decide
			if (k == 2 && want.z() <= 0.01f) continue;
			err += qAbs(have[perms[p][k]] - want[k]);
		}
		errs[p] = err;
		min_err = qMin(min_err, err);
	}
		// when several orders fit about equally well (a device whose
		// height and depth differ by a millimetre), keep the order the
		// file has: manufacturers model devices in their mounting position
	const float tol = qMax(2.0f, 0.03f * (want.x() + want.y()));
	int best = 0;
	while (best < 5 && errs[best] > min_err + tol) ++best;
	const auto &pm = perms[best];
		// an odd permutation mirrors the model: flip x back
	const bool odd = (best == 1 || best == 2 || best == 5);
	auto map = [&](const QVector3D &v) {
		QVector3D r(v[pm[0]], v[pm[1]], v[pm[2]]);
		if (odd) r.setX(-r.x());
		return r;
	};
	PanelMesh out;
	out.vertices.reserve(in.vertices.size());
	out.normals.reserve(in.normals.size());
	QVector3D mlo(1e30f, 1e30f, 1e30f), mhi(-1e30f, -1e30f, -1e30f);
	for (const QVector3D &v : in.vertices) {
		const QVector3D r = map(v);
		out.vertices << r;
		for (int k = 0; k < 3; ++k) {
			mlo[k] = qMin(mlo[k], r[k]);
			mhi[k] = qMax(mhi[k], r[k]);
		}
	}
	for (const QVector3D &n : in.normals) out.normals << map(n);
	const QVector3D shift((lo.x() + hi.x()) / 2 - (mlo.x() + mhi.x()) / 2,
						  (lo.y() + hi.y()) / 2 - (mlo.y() + mhi.y()) / 2,
						  lo.z() - mlo.z());
	for (QVector3D &v : out.vertices) v += shift;
	out.min = mlo + shift;
	out.max = mhi + shift;
		// Only a mirroring map turns the triangles the other way round.
		// An odd axis order mirrors, and so does the x flip: together they
		// are a rotation, so the order stays as it is. Swap it only if the
		// map's determinant is negative.
	const float det = QVector3D::dotProduct(
		QVector3D::crossProduct(map(QVector3D(1, 0, 0)), map(QVector3D(0, 1, 0))),
		map(QVector3D(0, 0, 1)));
	if (det < 0)
		for (int i = 0; i + 2 < out.vertices.size(); i += 3) {
			std::swap(out.vertices[i + 1], out.vertices[i + 2]);
			if (i + 2 < out.normals.size()) std::swap(out.normals[i + 1], out.normals[i + 2]);
		}
	return out;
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
						// the footprint decides how the model stands; its depth
						// is the model's own
					b.mesh = fitMesh(mesh, b.min, QVector3D(b.max.x(), b.max.y(), b.min.z()));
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
