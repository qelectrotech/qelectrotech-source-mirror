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
#include "panelstep.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QThread>

#ifdef QET_WITH_OCCT
#include <BRepBndLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <OSD.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <csignal>
#ifdef _WIN32
#include <float.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <utility>
#endif

namespace {

struct CachedMesh
{
	QDateTime modified;
	qint64 size = 0;
	PanelMesh mesh;
};

QHash<QString, CachedMesh> &cache()
{
	static QHash<QString, CachedMesh> c;
	return c;
}

#ifdef QET_WITH_OCCT
	// the signals OSD::SetSignal() takes over (Open CASCADE 7.9, OSD_signal.cxx)
#ifdef _WIN32
const int kOcctSignals[] = {SIGSEGV, SIGILL, SIGFPE};
#else
const int kOcctSignals[] = {SIGFPE, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGBUS, SIGSYS, SIGSEGV};
#endif
const int kOcctSignalCount = int(sizeof(kOcctSignals) / sizeof(kOcctSignals[0]));

/**
	Open CASCADE's signal handling for the lifetime of the object, on the
	thread that creates it.

	The STEP translator relies on Open CASCADE turning access violations
	inside it into exceptions it catches itself; without its handlers some
	files crash QElectroTech. But OSD::SetSignal() installs them for the
	whole process: on Windows the unhandled-exception filter, signal() for
	SIGSEGV, SIGILL and SIGFPE and a console control handler; elsewhere
	sigaction() for the signals above. That would replace QElectroTech's
	crash handler (logging/crashhandler.cpp) for the rest of the session.
	OSD::SetThreadLocalSignal() alone is not enough: it only sets the
	floating point flags (and _set_se_translator() with MSVC).

	So the handlers in place are kept, Open CASCADE's are set for the read,
	then taken away again (OSD_SignalMode_Unset, which also removes its
	console control handler) and the kept ones put back. load() waits for
	the read, so only a crash on another thread during the read would be
	handled by Open CASCADE instead of QElectroTech.
*/
class OcctSignalScope
{
	public:
		OcctSignalScope()
		{
#ifdef _WIN32
			m_filter = ::SetUnhandledExceptionFilter(nullptr);
			::SetUnhandledExceptionFilter(m_filter);
			for (int i = 0; i < kOcctSignalCount; ++i) {
				m_handlers[i] = std::signal(kOcctSignals[i], SIG_DFL);
				std::signal(kOcctSignals[i], m_handlers[i]);
			}
#else
			for (int i = 0; i < kOcctSignalCount; ++i)
				sigaction(kOcctSignals[i], nullptr, &m_actions[i]);
#endif
				// floating point exceptions stay masked
			OSD::SetSignal(OSD_SignalMode_Set, Standard_False);
		}
		~OcctSignalScope()
		{
			OSD::SetSignal(OSD_SignalMode_Unset, Standard_False);
#ifdef _WIN32
			::SetUnhandledExceptionFilter(m_filter);
			for (int i = 0; i < kOcctSignalCount; ++i)
				std::signal(kOcctSignals[i], m_handlers[i]);
#else
			for (int i = 0; i < kOcctSignalCount; ++i)
				sigaction(kOcctSignals[i], &m_actions[i], nullptr);
#endif
		}
		OcctSignalScope(const OcctSignalScope &) = delete;
		OcctSignalScope &operator=(const OcctSignalScope &) = delete;

	private:
#ifdef _WIN32
		LPTOP_LEVEL_EXCEPTION_FILTER m_filter = nullptr;
		void (*m_handlers[sizeof(kOcctSignals) / sizeof(kOcctSignals[0])])(int) = {};
#else
		struct sigaction m_actions[sizeof(kOcctSignals) / sizeof(kOcctSignals[0])];
#endif
};

/**
	Read @p path with Open CASCADE and mesh every face (chord tolerance
	about a 500th of the model size, at least 0.1 mm). Runs on the
	thread load() starts for it.
*/
PanelMesh readStep(const QString &path, QString *error)
{
	PanelMesh mesh;
	try {
		STEPControl_Reader reader;
		if (reader.ReadFile(QFile::encodeName(path).constData()) != IFSelect_RetDone) {
			if (error) *error = QCoreApplication::translate("PanelStep", "Not a readable STEP file: %1").arg(path);
			return mesh;
		}
		reader.TransferRoots();
		const TopoDS_Shape shape = reader.OneShape();
		if (shape.IsNull()) {
			if (error) *error = QCoreApplication::translate("PanelStep", "The STEP file holds no shape: %1").arg(path);
			return mesh;
		}
		Bnd_Box box;
		BRepBndLib::Add(shape, box);
		double x0, y0, z0, x1, y1, z1;
		box.Get(x0, y0, z0, x1, y1, z1);
		const double size = QVector3D(float(x1 - x0), float(y1 - y0), float(z1 - z0)).length();
		BRepMesh_IncrementalMesh mesher(shape, qMax(0.1, size / 500.0), false, 0.5);
		Q_UNUSED(mesher)

		QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
		for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next())
		{
			const TopoDS_Face face = TopoDS::Face(ex.Current());
			TopLoc_Location location;
			const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, location);
			if (tri.IsNull()) continue;
			const gp_Trsf trsf = location.Transformation();
			const bool reversed = face.Orientation() == TopAbs_REVERSED;
			for (int i = 1; i <= tri->NbTriangles(); ++i)
			{
				int n[3];
				tri->Triangle(i).Get(n[0], n[1], n[2]);
				if (reversed) std::swap(n[1], n[2]);
				QVector3D p[3];
				for (int k = 0; k < 3; ++k) {
					const gp_Pnt q = tri->Node(n[k]).Transformed(trsf);
					p[k] = QVector3D(float(q.X()), float(q.Y()), float(q.Z()));
					for (int a = 0; a < 3; ++a) {
						lo[a] = qMin(lo[a], p[k][a]);
						hi[a] = qMax(hi[a], p[k][a]);
					}
				}
				const QVector3D normal = QVector3D::normal(p[0], p[1], p[2]);
				for (int k = 0; k < 3; ++k) {
					mesh.vertices << p[k];
					mesh.normals << normal;
				}
			}
		}
		mesh.min = lo;
		mesh.max = hi;
		if (mesh.isEmpty() && error)
			*error = QCoreApplication::translate("PanelStep", "The STEP file has no faces to show: %1").arg(path);
	} catch (const Standard_Failure &failure) {
		if (error)
			*error = QCoreApplication::translate("PanelStep", "Open CASCADE could not read %1: %2")
						 .arg(path, QString::fromUtf8(failure.GetMessageString()));
		mesh = PanelMesh();
	}
	return mesh;
}
#endif

} // namespace

bool PanelStep::available()
{
#ifdef QET_WITH_OCCT
	return true;
#else
	return false;
#endif
}

/**
	@brief PanelStep::load
	Read the STEP file @p path and return its faces as triangles in
	millimetres. An empty mesh says it could not be read; @p error says
	why. The mesh is kept as long as the file keeps its time and size.
*/
PanelMesh PanelStep::load(const QString &path, QString *error)
{
	const QFileInfo info(path);
	if (!info.isFile()) {
		if (error) *error = QCoreApplication::translate("PanelStep", "File not found: %1").arg(path);
		return PanelMesh();
	}
	const QString key = info.absoluteFilePath();
	const auto it = cache().constFind(key);
	if (it != cache().constEnd() && it->modified == info.lastModified() && it->size == info.size())
		return it->mesh;

	PanelMesh mesh;
#ifdef QET_WITH_OCCT
		// The STEP reader recurses deeply on big assemblies; the stack of
		// the main thread is too small for some models. Read on a thread
		// of its own with a large stack.
	QString thread_error;
	QThread *thread = QThread::create([&]() {
			// Open CASCADE's signal handling only while it reads: see
			// OcctSignalScope
		const OcctSignalScope signal_scope;
#ifdef _WIN32
		_clearfp();
		_controlfp(_MCW_EM, _MCW_EM);
#endif
		mesh = readStep(key, &thread_error);
	});
	thread->setStackSize(256u * 1024u * 1024u);
	thread->start();
	thread->wait();
	delete thread;
	if (error) *error = thread_error;
#else
	if (error)
		*error = QCoreApplication::translate("PanelStep", "This QElectroTech was built without Open CASCADE: "
					"%1 is shown as a box.").arg(info.fileName());
#endif
	if (!mesh.isEmpty()) {
		CachedMesh entry;
		entry.modified = info.lastModified();
		entry.size = info.size();
		entry.mesh = mesh;
		cache().insert(key, entry);
	}
	return mesh;
}
