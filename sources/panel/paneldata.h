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
#ifndef PANELDATA_H
#define PANELDATA_H

#include <QDomElement>
#include <QList>
#include <QString>

class QDomDocument;

/**
	@brief One drilled hole or cut-out of a mounting surface.
	Positions and sizes are in millimetres.
*/
struct PanelHole
{
	enum Type {Drill = 1, Thread = 2, Rectangle = 3, Slot = 4};

	Type type = Drill;
	double d1 = 0;           ///< diameter, nominal thread size (M5: 5) or width
	double d2 = 0;           ///< height of a rectangle or a slot
	double r = 0;            ///< corner radius of a rectangle
	double x = 0, y = 0;     ///< centre
	double angle = 0;        ///< degrees, counter-clockwise
	QString source;          ///< what made the hole; worked out, not saved

	QDomElement toXml(QDomDocument &document, const QString &tag = QStringLiteral("hole")) const;
	static PanelHole fromXml(const QDomElement &element);
	QString kindName() const;    ///< "D5.5", "M5", "R92x92", "L20x8"
	bool operator==(const PanelHole &other) const;
};

/**
	@brief The holes a device leaves in the surface it is screwed to, for
	one way of mounting it. An element may hold such patterns in its
	definition:

	@code
	<drillingpatterns>
		<pattern variant="Screw mounting">
			<hole type="2" d1="4" x="5" y="-5"/>
		</pattern>
		<pattern variant="DIN rail" din_rail="1"/>
	</drillingpatterns>
	@endcode

	x and y are millimetres from the insertion point (the top left corner)
	of the device, x to the right, y up. A pattern for a DIN rail has no
	holes: the device snaps onto the rail.
*/
struct PanelPattern
{
	QString variant;
	bool din_rail = false;
	QList<PanelHole> holes;

	static PanelPattern fromXml(const QDomElement &element);
};

/**
	@brief What a shape of a folio stands for in a cabinet layout, and the
	data the manufacturing needs from it (sizes in millimetres).

	- Surface: a mounting plate (or a door, a wall) drawn to scale; it
	  holds the scale of the drawing and its zero point.
	- DinRail, Duct: parts cut to length lying on a surface, fixed by a
	  row of holes (spacing and end distance).
	- Cutout: a hole or cut-out set by hand.
	- Keepout: an area of the surface where no hole may be drilled.
*/
struct PanelData
{
	enum Role {None = 0, Surface, DinRail, Duct, Cutout, Keepout};

	Role role = None;
	QString designation;      ///< e.g. "-MP1", "-KK1"
	QString article;          ///< free text: what is ordered for it

		//Surface
	double mm_per_unit = 0.5; ///< drawing scale: millimetres per scene unit
	double thickness = 3;     ///< sheet thickness
	int origin = 0;           ///< zero point: 0 bottom left, 1 top left, 2 top right, 3 bottom right

		//DinRail, Duct
	double depth = 0;         ///< height above the surface
	PanelHole fixing;         ///< kind and size of the fixing holes
	double spacing = 0;       ///< distance between two fixing holes, 0: only the end holes
	double end_distance = 0;  ///< first and last hole from the ends
	int rows = 1;             ///< rows of fixing holes across the width (1 or 2)

		//Cutout
	PanelHole cutout;

	bool isNull() const {return role == None;}
	bool isLengthPart() const {return role == DinRail || role == Duct;}
	bool operator==(const PanelData &other) const;
	bool operator!=(const PanelData &other) const {return !(*this == other);}
	QDomElement toXml(QDomDocument &document) const;
	static PanelData fromXml(const QDomElement &element);
	static QString roleName(Role role);
	static Role roleFromName(const QString &name);
		/// a new part of @p role with the values its dialog proposes
	static PanelData defaults(Role role);
};

#endif // PANELDATA_H
