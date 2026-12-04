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
#ifndef PANEL3D_H
#define PANEL3D_H

#include "panelstep.h"

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QList>
#include <QPointer>
#include <QPolygonF>
#include <QStringList>
#include <QVector3D>

class Diagram;
class Element;

/**
	@brief One body of the 3D scene of a cabinet layout, in millimetres:
	x to the right and y up from the bottom left corner of the mounting
	surface, z out of the surface towards the viewer.

	A body is a box from min to max, or the triangles of @p mesh (a STEP
	model the user assigned to a device) fitted into that box.
*/
struct Panel3DBody
{
	enum Kind {Surface, DinRail, Duct, Device};

	Kind kind = Device;
	QVector3D min, max;
	QColor colour;
	PanelMesh mesh;                 ///< empty: the box
	QList<QPolygonF> holes;         ///< outlines of the holes on the top face of a surface
	QPointer<QObject> item;         ///< the shape or element it stands for
	QString name;
};

/**
	@brief The 3D scene of the cabinet layout of a folio and its export as
	glTF. Only what the layout holds is used: the sizes of the surfaces,
	rails, ducts and devices, and a STEP file the user assigned to a
	device in its information step_file.
*/
class Panel3D
{
	Q_DECLARE_TR_FUNCTIONS(Panel3D)

	public:
			/// the element information holding the path of a device's STEP model
		static QString modelKey();
			/// the depth a device without one is shown with
		static constexpr double kDefaultDepthMm = 60;

			/// the bodies of every mounting surface of @p diagram, side by
			/// side; @p notes collects what could not be shown as it is
		static QList<Panel3DBody> build(Diagram *diagram, QStringList *notes = nullptr);
			/// the STEP file of @p element, made absolute against the
			/// folder of its project; empty if it has none
		static QString modelPath(Element *element);

			/// the twelve triangles of a box
		static PanelMesh boxMesh(const QVector3D &lo, const QVector3D &hi);
			/// @p mesh turned so its extents match the box best and moved into
			/// it: centred in x and y, its back on the bottom of the box (a
			/// box without depth keeps the depth of the mesh)
		static PanelMesh fitMesh(const PanelMesh &mesh, const QVector3D &lo, const QVector3D &hi);

			/// the scene as binary glTF 2.0, in metres with y up
		static QByteArray glb(const QList<Panel3DBody> &bodies);
		static bool writeGlb(const QList<Panel3DBody> &bodies, const QString &path,
							 QString *error = nullptr);
};

#endif // PANEL3D_H
