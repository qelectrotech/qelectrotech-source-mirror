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
#include "qetapptest.h"
#include "panel/panel3d.h"
#include "panel/panel3dview.h"
#include "panel/panelbuilder.h"
#include "panel/panellayout.h"
#include "panel/panelmenu.h"
#include "panel/panelstep.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetproject.h"
#include "scripting/qetscriptapi.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QtEndian>

#ifdef QET_WITH_OCCT
#include <BRepPrimAPI_MakeBox.hxx>
#include <STEPControl_Writer.hxx>
#include <csignal>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
	// stand-ins for QElectroTech's crash handler: still in place after a
	// STEP model was read?
void testSignalHandler(int) {}
#ifdef _WIN32
LONG WINAPI testExceptionFilter(EXCEPTION_POINTERS *) {return EXCEPTION_CONTINUE_SEARCH;}
#endif
}
#endif

/**
	The cabinet layout in 3D: the bodies made from the sizes of the
	surfaces, rails, ducts and devices, the glTF file, the picture of the
	view, and a STEP model assigned to a device (read only when built with
	Open CASCADE; the test writes its own model). Every value is made up
	by the test.
*/
class tst_panel3d : public QObject
{
	Q_OBJECT

	Diagram *m_folio = nullptr;

	QETProject *project() const {return m_folio->project();}

		/// a mounting surface of 600 x 800 mm, 2 mm thick, with a DIN rail
		/// across it (centre 400 mm up), a duct along the top and three
		/// devices on the rail
	QetShapeItem *layout()
	{
		PanelData data = PanelData::defaults(PanelData::Surface);
		data.designation = QStringLiteral("-MP1");
		data.mm_per_unit = 1;
		data.thickness = 2;
		QetShapeItem *plate = PanelBuilder::addSurface(m_folio, 600, 800, data);
		const PanelLayout l(plate);
		PanelBuilder::addPart(m_folio, l.toSceneRect(QRectF(50, 400 - 17.5, 500, 35)),
							  PanelData::defaults(PanelData::DinRail), QStringLiteral("rail"));
		PanelBuilder::addPart(m_folio, l.toSceneRect(QRectF(20, 740, 560, 40)),
							  PanelData::defaults(PanelData::Duct), QStringLiteral("duct"));
		QList<PanelBuilder::Candidate> devices;
		for (int i = 1; i <= 3; ++i) {
			PanelBuilder::Candidate c;
			c.label = QStringLiteral("-Q%1").arg(i);
			c.width_mm = 18 * i;
			c.height_mm = 90;
			devices << c;
		}
		PanelBuilder::placeDevices(plate, devices);
		return plate;
	}

	static Element *device(QetShapeItem *plate, const QString &label)
	{
		for (const PanelDevice &d : PanelLayout(plate).devices())
			if (d.designation == label) return d.element;
		return nullptr;
	}

	static void setInfo(Element *element, const QString &key, const QVariant &value)
	{
		DiagramContext info = element->elementInformations();
		info.addValue(key, value);
		element->setElementInformations(info);
	}

	static const Panel3DBody *body(const QList<Panel3DBody> &bodies, const QString &name)
	{
		for (const Panel3DBody &b : bodies)
			if (b.name == name) return &b;
		return nullptr;
	}

	static bool about(float a, float b) {return qAbs(a - b) < 1e-3f;}
	static bool about(const QVector3D &a, const QVector3D &b) {return (a - b).length() < 1e-3f;}

	static quint32 u32(const QByteArray &data, int offset)
	{
		return qFromLittleEndian<quint32>(data.constData() + offset);
	}

		/// the JSON chunk of a .glb, after checking its header
	static QJsonObject glbJson(const QByteArray &glb)
	{
		if (glb.size() < 20) return QJsonObject();
		if (u32(glb, 0) != 0x46546C67 || u32(glb, 4) != 2 || u32(glb, 8) != quint32(glb.size()))
			return QJsonObject();
		if (u32(glb, 16) != 0x4E4F534A) return QJsonObject();
		return QJsonDocument::fromJson(glb.mid(20, int(u32(glb, 12)))).object();
	}

private slots:
	void initTestCase()
	{
		QVERIFY(QetAppTest::editor());
		QVERIFY(QetAppTest::diagram());
	}

	void init()
	{
		m_folio = QetAppTest::diagram()->project()->addNewDiagram();
		QVERIFY(m_folio);
	}

	void boxesFromSizes()
	{
		QetShapeItem *plate = layout();
		Element *q1 = device(plate, QStringLiteral("-Q1"));
		QVERIFY(q1);
		setInfo(q1, QStringLiteral("depth_mm"), QStringLiteral("75"));

		QStringList notes;
		const QList<Panel3DBody> bodies = Panel3D::build(m_folio, &notes);
		QCOMPARE(bodies.size(), 6);   // plate, rail, duct, three devices

		const Panel3DBody &p = bodies.first();
		QCOMPARE(p.kind, Panel3DBody::Surface);
		QVERIFY(about(p.min, QVector3D(0, 0, -2)));
		QVERIFY(about(p.max, QVector3D(600, 800, 0)));
		QCOMPARE(p.item.data(), static_cast<QObject *>(plate));
		QCOMPARE(p.holes.size(), PanelLayout(plate).holes().size());
		QVERIFY(!p.holes.isEmpty());

		int rails = 0, ducts = 0;
		for (const Panel3DBody &b : bodies) {
			if (b.kind == Panel3DBody::DinRail) {
				++rails;
				QVERIFY(about(b.min, QVector3D(50, 382.5f, 0)));
				QVERIFY(about(b.max, QVector3D(550, 417.5f, 7.5f)));
			} else if (b.kind == Panel3DBody::Duct) {
				++ducts;
				QVERIFY(about(b.min, QVector3D(20, 740, 0)));
				QVERIFY(about(b.max, QVector3D(580, 780, 60)));
			}
		}
		QCOMPARE(rails, 1);
		QCOMPARE(ducts, 1);

			// devices stand on the rail, with their own depth or 60 mm
		const Panel3DBody *b1 = body(bodies, QStringLiteral("-Q1"));
		const Panel3DBody *b2 = body(bodies, QStringLiteral("-Q2"));
		QVERIFY(b1 && b2);
		QCOMPARE(b1->kind, Panel3DBody::Device);
		QVERIFY(about(b1->max.x() - b1->min.x(), 18));
		QVERIFY(about(b1->max.y() - b1->min.y(), 90));
		QVERIFY(about(b1->min.z(), 7.5f));
		QVERIFY(about(b1->max.z(), 7.5f + 75));
		QVERIFY(about((b1->min.y() + b1->max.y()) / 2, 400));
		QVERIFY(about(b2->max.x() - b2->min.x(), 36));
		QVERIFY(about(b2->max.z() - b2->min.z(), float(Panel3D::kDefaultDepthMm)));
		QCOMPARE(b1->item.data(), static_cast<QObject *>(q1));
		bool told = false;
		for (const QString &n : notes) told = told || n.startsWith(QStringLiteral("-Q2"));
		QVERIFY(told);
		for (const QString &n : notes) QVERIFY2(!n.startsWith(QStringLiteral("-Q1")), qPrintable(n));
	}

	void twoSurfacesSideBySide()
	{
		PanelData data = PanelData::defaults(PanelData::Surface);
		data.mm_per_unit = 1;
		data.designation = QStringLiteral("-MP1");
		PanelBuilder::addSurface(m_folio, 300, 400, data);
		data.designation = QStringLiteral("-MP2");
		PanelBuilder::addSurface(m_folio, 200, 400, data);
		const QList<Panel3DBody> bodies = Panel3D::build(m_folio);
		QCOMPARE(bodies.size(), 2);
		QVERIFY(bodies.at(1).min.x() >= bodies.at(0).max.x());
		QVERIFY(about(bodies.at(1).max.x() - bodies.at(1).min.x(),
					 float(PanelLayout(PanelLayout::surfaces(m_folio).at(1)).widthMm())));
	}

	void boxMesh()
	{
		const PanelMesh m = Panel3D::boxMesh(QVector3D(0, 0, 0), QVector3D(10, 20, 30));
		QCOMPARE(m.vertices.size(), 36);
		QCOMPARE(m.normals.size(), 36);
		QCOMPARE(m.min, QVector3D(0, 0, 0));
		QCOMPARE(m.max, QVector3D(10, 20, 30));
			// every face's triangles turn outwards
		for (int i = 0; i < 36; i += 3) {
			const QVector3D n = QVector3D::normal(m.vertices.at(i), m.vertices.at(i + 1), m.vertices.at(i + 2));
			QCOMPARE(n, m.normals.at(i));
		}
	}

	void fitMeshTurnsToTheBox()
	{
			// lying 40 wide, 10 high, 20 deep; the box wants 10 x 40 x 20
		const PanelMesh lying = Panel3D::boxMesh(QVector3D(0, 0, 0), QVector3D(40, 10, 20));
		const PanelMesh fitted = Panel3D::fitMesh(lying, QVector3D(100, 200, 5), QVector3D(110, 240, 25));
		const QVector3D size = fitted.max - fitted.min;
		QVERIFY(about(size.x(), 10));
		QVERIFY(about(size.y(), 40));
		QVERIFY(about(size.z(), 20));
		QVERIFY(about(fitted.min.x(), 100));
		QVERIFY(about(fitted.min.y(), 200));
		QVERIFY(about(fitted.min.z(), 5));
			// the odd axis order and the x flip together are a rotation:
			// every triangle still turns outwards, the way its normal points
		for (int i = 0; i + 2 < fitted.vertices.size(); i += 3) {
			const QVector3D n = QVector3D::normal(fitted.vertices.at(i), fitted.vertices.at(i + 1),
												  fitted.vertices.at(i + 2));
			QVERIFY2(QVector3D::dotProduct(n, fitted.normals.at(i)) > 0.99f, qPrintable(QString::number(i)));
		}
	}

	void fitMeshKeepsTheFileOrderOnANearTie()
	{
			// a motor protection breaker: 45 wide, 97.4 high, 96.9 deep in
			// the file, the layout gives it 45 x 96.9; swapping height and
			// depth would fit 0.5 mm better but tip the device onto its back
		const PanelMesh model = Panel3D::boxMesh(QVector3D(0, 0, 0), QVector3D(45, 97.4f, 96.9f));
		const PanelMesh fitted = Panel3D::fitMesh(model, QVector3D(0, 0, 0), QVector3D(45, 96.9f, 0));
		const QVector3D got = fitted.max - fitted.min;
		QVERIFY(about(got.x(), 45));
		QVERIFY(about(got.y(), 97.4f));
		QVERIFY(about(got.z(), 96.9f));
	}

	void fitMeshKeepsTheWinding_data()
	{
		QTest::addColumn<QVector3D>("size");
			// one model size per axis order fitMesh can choose
		QTest::newRow("xyz") << QVector3D(10, 40, 20);
		QTest::newRow("xzy") << QVector3D(10, 20, 40);
		QTest::newRow("yxz") << QVector3D(40, 10, 20);
		QTest::newRow("yzx") << QVector3D(20, 10, 40);
		QTest::newRow("zxy") << QVector3D(40, 20, 10);
		QTest::newRow("zyx") << QVector3D(20, 40, 10);
	}

	void fitMeshKeepsTheWinding()
	{
		QFETCH(QVector3D, size);
		const PanelMesh model = Panel3D::boxMesh(QVector3D(0, 0, 0), size);
		const PanelMesh fitted = Panel3D::fitMesh(model, QVector3D(0, 0, 0), QVector3D(10, 40, 20));
		const QVector3D got = fitted.max - fitted.min;
		QVERIFY(about(got.x(), 10));
		QVERIFY(about(got.y(), 40));
		QVERIFY(about(got.z(), 20));
		for (int i = 0; i + 2 < fitted.vertices.size(); i += 3) {
			const QVector3D n = QVector3D::normal(fitted.vertices.at(i), fitted.vertices.at(i + 1),
												  fitted.vertices.at(i + 2));
			QVERIFY2(QVector3D::dotProduct(n, fitted.normals.at(i)) > 0.99f, qPrintable(QString::number(i)));
				// and the normal points away from the middle of the box
			const QVector3D centre = (fitted.vertices.at(i) + fitted.vertices.at(i + 1) + fitted.vertices.at(i + 2)) / 3;
			QVERIFY(QVector3D::dotProduct(fitted.normals.at(i), centre - QVector3D(5, 20, 10)) > 0);
		}
	}

	void glb()
	{
		layout();
		const QList<Panel3DBody> bodies = Panel3D::build(m_folio);
		const QByteArray data = Panel3D::glb(bodies);
		QCOMPARE(data.size() % 4, 0);
		const QJsonObject json = glbJson(data);
		QVERIFY(!json.isEmpty());
		QCOMPARE(json.value(QStringLiteral("asset")).toObject().value(QStringLiteral("version")).toString(),
				 QStringLiteral("2.0"));
		const QJsonArray nodes = json.value(QStringLiteral("nodes")).toArray();
		QCOMPARE(nodes.size(), bodies.size());
		QCOMPARE(json.value(QStringLiteral("meshes")).toArray().size(), bodies.size());
		QCOMPARE(nodes.at(0).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("-MP1"));

			// the plate in metres: 0.6 x 0.8 x 0.002
		const QJsonArray accessors = json.value(QStringLiteral("accessors")).toArray();
		const QJsonObject mesh = json.value(QStringLiteral("meshes")).toArray().at(0).toObject();
		const int position = mesh.value(QStringLiteral("primitives")).toArray().at(0).toObject()
								 .value(QStringLiteral("attributes")).toObject()
								 .value(QStringLiteral("POSITION")).toInt();
		const QJsonObject a = accessors.at(position).toObject();
		QCOMPARE(a.value(QStringLiteral("count")).toInt(), 36);
		const QJsonArray lo = a.value(QStringLiteral("min")).toArray();
		const QJsonArray hi = a.value(QStringLiteral("max")).toArray();
		QVERIFY(qAbs(hi.at(0).toDouble() - lo.at(0).toDouble() - 0.6) < 1e-6);
		QVERIFY(qAbs(hi.at(1).toDouble() - lo.at(1).toDouble() - 0.8) < 1e-6);
		QVERIFY(qAbs(hi.at(2).toDouble() - lo.at(2).toDouble() - 0.002) < 1e-6);

			// the binary chunk holds every vertex and normal
		const int json_size = int(u32(data, 12));
		const int bin_size = int(u32(data, 20 + json_size));
		QCOMPARE(u32(data, 24 + json_size), quint32(0x004E4942));
		int floats = 0;
		for (const QJsonValue &v : accessors) floats += v.toObject().value(QStringLiteral("count")).toInt() * 3;
		QCOMPARE(bin_size, floats * 4);
		QCOMPARE(json.value(QStringLiteral("buffers")).toArray().at(0).toObject()
					 .value(QStringLiteral("byteLength")).toInt(), bin_size);

		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("layout.glb"));
		QVERIFY(Panel3D::writeGlb(bodies, path));
		QFile file(path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QCOMPARE(file.readAll(), data);
	}

	void glbOfNothing()
	{
		const QJsonObject json = glbJson(Panel3D::glb({}));
		QVERIFY(!json.isEmpty());
		QVERIFY(json.value(QStringLiteral("nodes")).toArray().isEmpty());
			// but no file of it: glTF does not allow a scene without nodes
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("nothing.glb"));
		QString error;
		QVERIFY(!Panel3D::writeGlb({}, path, &error));
		QVERIFY(!error.isEmpty());
		QVERIFY(!QFile::exists(path));
	}

	void picture()
	{
		layout();
		const QImage image = Panel3DWidget::render(Panel3D::build(m_folio), QSize(320, 240));
		QCOMPARE(image.size(), QSize(320, 240));
			// the plate is lighter than the dark background in the middle
		const QColor centre = image.pixelColor(160, 120);
		const QColor corner = image.pixelColor(2, 238);
		QVERIFY2(centre.lightness() > corner.lightness() + 40,
				 qPrintable(QStringLiteral("%1 %2").arg(centre.name(), corner.name())));
	}

	void dialog()
	{
		layout();
		Panel3DDialog dialog(m_folio);
		QCOMPARE(dialog.view()->bodies().size(), 6);
	}

	void stepModel()
	{
		QetShapeItem *plate = layout();
		Element *q3 = device(plate, QStringLiteral("-Q3"));
		QVERIFY(q3);
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("model.step"));
#ifdef QET_WITH_OCCT
		QVERIFY(PanelStep::available());
			// a model of 54 x 90 x 70 mm, lying on its side
		{
			STEPControl_Writer writer;
			QCOMPARE(writer.Transfer(BRepPrimAPI_MakeBox(90.0, 70.0, 54.0).Shape(), STEPControl_AsIs),
					 IFSelect_RetDone);
			QCOMPARE(writer.Write(QFile::encodeName(path).constData()), IFSelect_RetDone);
		}
		QString error;
			// reading the model leaves the crash handler in place
#ifdef _WIN32
		const LPTOP_LEVEL_EXCEPTION_FILTER old_filter = ::SetUnhandledExceptionFilter(testExceptionFilter);
		const auto old_segv = std::signal(SIGSEGV, testSignalHandler);
#else
		struct sigaction test_segv {}, old_segv {};
		test_segv.sa_handler = testSignalHandler;
		sigemptyset(&test_segv.sa_mask);
		sigaction(SIGSEGV, &test_segv, &old_segv);
#endif
		const PanelMesh mesh = PanelStep::load(path, &error);
#ifdef _WIN32
		const LPTOP_LEVEL_EXCEPTION_FILTER filter_after = ::SetUnhandledExceptionFilter(old_filter);
		const auto segv_after = std::signal(SIGSEGV, old_segv);
		QVERIFY(filter_after == testExceptionFilter);
		QVERIFY(segv_after == testSignalHandler);
#else
		struct sigaction segv_after {};
		sigaction(SIGSEGV, &old_segv, &segv_after);
		QVERIFY(!(segv_after.sa_flags & SA_SIGINFO));
		QVERIFY(segv_after.sa_handler == testSignalHandler);
#endif
		QVERIFY2(!mesh.isEmpty(), qPrintable(error));
		QVERIFY(about(mesh.max.x() - mesh.min.x(), 90));
		QVERIFY(about(mesh.max.z() - mesh.min.z(), 54));
		QVERIFY(PanelStep::load(dir.filePath(QStringLiteral("missing.step")), &error).isEmpty());
		QVERIFY(!error.isEmpty());
#else
		QVERIFY(!PanelStep::available());
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("ISO-10303-21;\nEND-ISO-10303-21;\n");
		file.close();
#endif
		setInfo(q3, Panel3D::modelKey(), path);
		QCOMPARE(Panel3D::modelPath(q3), path);
		QStringList notes;
		const QList<Panel3DBody> bodies = Panel3D::build(m_folio, &notes);
		const Panel3DBody *b = body(bodies, QStringLiteral("-Q3"));
		QVERIFY(b);
#ifdef QET_WITH_OCCT
			// stood up to fit the footprint of 54 x 90, 70 deep, on the rail
		QVERIFY(!b->mesh.isEmpty());
		QVERIFY(about(b->max.x() - b->min.x(), 54));
		QVERIFY(about(b->max.y() - b->min.y(), 90));
		QVERIFY(about(b->max.z() - b->min.z(), 70));
		QVERIFY(about(b->min.z(), 7.5f));
		const QJsonObject json = glbJson(Panel3D::glb(bodies));
		bool found = false;
		for (const QJsonValue &a : json.value(QStringLiteral("accessors")).toArray())
			found = found || a.toObject().value(QStringLiteral("count")).toInt() == b->mesh.vertices.size();
		QVERIFY(found);
#else
			// without Open CASCADE: a box, and a note saying why
		QVERIFY(b->mesh.isEmpty());
		QVERIFY(about(b->max.x() - b->min.x(), 54));
		bool told = false;
		for (const QString &n : notes) told = told || n.contains(QStringLiteral("Open CASCADE"));
		QVERIFY(told);
#endif
	}

	void scriptApi()
	{
		layout();
		const int folio = int(project()->folios().indexOf(m_folio));
		QVERIFY(folio >= 0);
		QetScriptApi api(project());
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("layout.glb"));
		QVERIFY(api.exportPanel3D(folio, path));
		QFile file(path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QCOMPARE(glbJson(file.readAll()).value(QStringLiteral("nodes")).toArray().size(), 6);
			// a folio without a surface writes nothing
		Diagram *empty = project()->addNewDiagram();
		const QString none = dir.filePath(QStringLiteral("none.glb"));
		QVERIFY(!api.exportPanel3D(int(project()->folios().indexOf(empty)), none));
		QVERIFY(!QFile::exists(none));
		QVERIFY(!api.exportPanel3D(-1, none));
	}

	void menu()
	{
		auto *menu = QetAppTest::editor()->findChild<PanelMenu *>(QStringLiteral("cabinet_layout_menu"));
		QVERIFY(menu);
		QVERIFY(menu->findChild<QAction *>(QStringLiteral("panel_3d_view")));
		QVERIFY(menu->findChild<QAction *>(QStringLiteral("panel_assign_model")));
	}
};

QET_APP_TEST_MAIN(tst_panel3d)
#include "tst_panel3d.moc"
