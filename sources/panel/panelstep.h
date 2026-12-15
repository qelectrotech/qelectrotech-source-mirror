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
#ifndef PANELSTEP_H
#define PANELSTEP_H

#include <QString>
#include <QVector>
#include <QVector3D>

/**
	@brief A triangle mesh in millimetres, for the 3D view of a cabinet
	layout.
*/
struct PanelMesh
{
	QVector<QVector3D> vertices;   ///< three per triangle
	QVector<QVector3D> normals;    ///< one per vertex
	QVector3D min, max;            ///< bounding box
	bool isEmpty() const {return vertices.isEmpty();}
};

/**
	@brief Reads the STEP model the user assigned to a device, when
	QElectroTech is built with Open CASCADE (QET_WITH_OCCT). Without it
	available() is false and load() returns an empty mesh with a reason:
	the 3D view then shows the device as a box of its size.
*/
namespace PanelStep
{
	bool available();
		/// the faces of the STEP file @p path as triangles in millimetres;
		/// empty with @p error when it cannot be read. A file read once is
		/// kept until it changes.
	PanelMesh load(const QString &path, QString *error = nullptr);
}

#endif // PANELSTEP_H
