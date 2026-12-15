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
#include <QQuaternion>
#include <QStringList>
#include <QVector3D>

class Diagram;
class DiagramContext;
class Element;

/**
	@brief How the STEP model of a device stands on its footprint: a
	turn of the model into the axes of the layout (never a mirror) and a
	shift in millimetres.

	Kept in element informations: a turn in steps of 90 degrees as
	step_orientation, such as "+x+z-y" (x of the layout is +x of the
	model, y is +z, z is -y); any other turn as step_rotation, the
	angles in degrees about x, then y, then z of the layout, such as
	"0 0 12.5"; and step_offset, such as "0 -2.5 0" (x, y, z in mm).
	Without either turn the model is turned automatically to fit its
	footprint, as before.
*/
struct Panel3DPlacement
{
	bool automatic = true;     ///< turned to fit the footprint
	QQuaternion rotation;      ///< from the axes of the model to the layout
	QVector3D offset;          ///< added after the fit, in mm

		/// @p v of the model in the axes of the layout
	QVector3D map(const QVector3D &v) const;
		/// the turn takes every axis onto an axis (steps of 90 degrees)
	bool isQuarter() const;
		/// turned by @p degrees about the layout axis @p about (0 x, 1 y,
		/// 2 z), right-handed; no longer automatic. A result within
		/// 0.01 degrees of a step of 90 degrees is put on it exactly.
	Panel3DPlacement rotated(int about, double degrees) const;
	Panel3DPlacement turned(int about, int quarters) const {return rotated(about, 90.0 * quarters);}
		/// the angles about x, then y, then z of the layout, in degrees
		/// from -180 to 180 (y from -90 to 90)
	QVector3D angles() const;
	static QQuaternion fromAngles(const QVector3D &degrees);
		/// "+x+z-y"; empty when the turn is not in steps of 90 degrees
	QString orientationText() const;
		/// "0 0 12.5", rounded to 0.01 degrees
	QString rotationText() const;
		/// "0 -2.5 0", rounded to 0.1 mm
	QString offsetText() const;
		/// false and @p p unchanged when @p text is not a turn
	static bool parseOrientation(const QString &text, Panel3DPlacement *p);
	static bool parseRotation(const QString &text, Panel3DPlacement *p);
	static bool parseOffset(const QString &text, QVector3D *offset);

	bool operator==(const Panel3DPlacement &other) const;
	bool operator!=(const Panel3DPlacement &other) const {return !(*this == other);}
};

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
	PanelMesh model;                ///< a STEP model as read, before it is placed
	QVector3D footprint_min,        ///< the box the model is placed in
			  footprint_max;
	Panel3DPlacement placement;     ///< how the model is placed (an automatic
									///< one with the axes it chose)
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
			/// the element informations holding how the model is turned
			/// and shifted (see Panel3DPlacement)
		static QString orientationKey();
		static QString rotationKey();
		static QString offsetKey();
			/// how the STEP model of @p element is placed; automatic and not
			/// shifted when it says nothing or something unreadable
		static Panel3DPlacement placementOf(Element *element);
			/// @p info with @p p written into it: an automatic placement
			/// removes step_orientation and step_rotation, no shift
			/// removes step_offset
		static void setPlacement(DiagramContext &info, const Panel3DPlacement &p);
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
			/// @p mesh turned as @p p says (or automatically, like fitMesh)
			/// and moved into the box: centred in x and y, its back on the
			/// bottom, then shifted by the offset of @p p. @p used gets the
			/// placement with the axes that were used.
		static PanelMesh placeMesh(const PanelMesh &mesh, const QVector3D &lo, const QVector3D &hi,
								   const Panel3DPlacement &p, Panel3DPlacement *used = nullptr);
			/// @p p turned so the face whose outward normal is @p normal (in
			/// the layout; within a degree of an axis counts as that axis)
			/// looks along @p towards (+z: to the front, -z: onto the
			/// plate), then about that axis by the quarter turn that fits
			/// @p model best to a footprint of @p width x @p height. The
			/// shift is kept.
		static Panel3DPlacement faceTowards(const Panel3DPlacement &p, const QVector3D &normal,
											const QVector3D &towards, const PanelMesh &model,
											float width, float height);

			/// the scene as binary glTF 2.0, in metres with y up
		static QByteArray glb(const QList<Panel3DBody> &bodies);
		static bool writeGlb(const QList<Panel3DBody> &bodies, const QString &path,
							 QString *error = nullptr);
};

#endif // PANEL3D_H
