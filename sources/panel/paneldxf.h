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
#ifndef PANELDXF_H
#define PANELDXF_H

#include <QString>
#include <QStringList>

class PanelLayout;

/**
	@brief The drilling pattern of one mounting surface as a DXF file for
	the workshop: millimetres, the surface's zero point at (0,0), written
	as DXF R12 (AC1009), which every CAD and CAM program reads.

	Layers: PLATE (outline of the surface), DRILL_D<d> (drilled holes),
	THREAD_M<d> (tapped holes, a circle of the nominal size or of the core
	drill), CUTOUT (rectangles and slots as closed polylines), LABEL
	(optional: what made each hole).
*/
class PanelDxf
{
	public:
		struct Options {
			bool labels = false;       ///< write the LABEL texts
			bool thread_core = false;  ///< tapped holes as their core drill, not the nominal size
		};

		static bool write(const PanelLayout &layout, const QString &path,
						  const Options &options, QString *error = nullptr);
		static QString text(const PanelLayout &layout, const Options &options);
			/// the file names (with ".dxf") for surfaces named @p names, in
			/// that order: what a file name may not hold becomes '_', an
			/// empty name "surface<n>", and a name already given (compared
			/// without case) gets "_2", "_3", ... so no file overwrites another
		static QStringList fileNames(const QStringList &names);
			/// core drill of a metric ISO coarse thread (ISO 2306); the
			/// nominal size for a size the table does not hold
		static double coreDiameter(double thread);
};

#endif // PANELDXF_H
