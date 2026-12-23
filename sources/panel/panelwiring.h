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
#ifndef PANELWIRING_H
#define PANELWIRING_H

#include <QCoreApplication>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

class Element;
class PanelLayout;
class QetShapeItem;

/**
	@brief How full one cable duct gets: the wires through its fullest
	stretch against the room inside it.
*/
struct PanelDuctFill
{
	QetShapeItem *duct = nullptr;
	QString name;
	double width_mm = 0, depth_mm = 0;
	double inner_mm2 = 0;      ///< room inside, see PanelWiring::innerArea()
	double used_mm2 = 0;       ///< the wires at the fullest stretch, d² each
	int wires = 0;             ///< wires through the fullest stretch
	double percent() const {return inner_mm2 > 0 ? 100 * used_mm2 / inner_mm2 : 0;}
};

/**
	@brief One wire of the wire list of a mounting surface: from one
	device to another, its cross-section and its length through the ducts.
*/
struct PanelWireRun
{
	int order = 0;              ///< 1, 2 ... over the surface
	QString wire;               ///< the text of the conductors of the potential, empty when none
	QString from, to;           ///< labels of the two devices
	double section_mm2 = 0;
	bool known_diameter = true; ///< false: no outer diameter known for the cross-section, not in the fill
	double length_mm = 0;       ///< device to device, without a reserve
	bool in_duct = true;        ///< false: no duct joins the two devices
		/// the length with @p reserve_mm at each end, rounded up to 10 mm
	double cutLength(double reserve_mm) const;
};

/**
	@brief The wires of a mounting surface, routed the simple way through
	its cable ducts, worked out from the schematic only:

	- the schematic says which devices of the surface one potential joins
	  (conductors, junctions and folio reports followed; a contact belongs
	  to its master, a terminal to its terminal strip). A device on the
	  layout stands for the schematic device of its label (information
	  panel_of), a terminal strip for the strip of its name;
	- a potential joining n devices needs n - 1 wires, the shortest ones
	  (minimum spanning tree, Prim, over the lengths through the ducts);
	- a wire leaves its device into the nearest duct, runs along the duct
	  centre lines to where ducts meet, the shortest way (Dijkstra), and
	  leaves into the duct nearest the other device;
	- its cross-section is the largest one written on the conductors of
	  the potential. A wire whose cross-section has no outer diameter in
	  outerDiameter() (none written, or a size the table lacks) counts in
	  no duct fill and is a warning.

	A wire no duct joins is listed with the right-angled distance of the
	two device centres and counts in no duct. Wires to devices off this
	surface (motors, field devices) and cables are not counted.
*/
class PanelWiring
{
	Q_DECLARE_TR_FUNCTIONS(PanelWiring)

	public:
		QString surface;            ///< the name of the mounting surface
		QList<PanelDuctFill> ducts;
		QList<PanelWireRun> runs;   ///< every wire, in the order the tree grows
		int in_ducts = 0;           ///< wires routed through ducts
		int outside = 0;            ///< wires no duct joins
		int unknown_diameter = 0;   ///< wires without a known outer diameter, not in the fill
		double length_mm = 0;       ///< all wires together, device to device

			/// one finding per duct filled to @p limit_percent or above
		QStringList warnings(double limit_percent = kDefaultLimitPercent) const;
		QString summary() const;
		QJsonObject toJson(double limit_percent = kDefaultLimitPercent) const;
			/// the wire list, one row per wire, ; separated, with a header
		QString wireListCsv(double reserve_mm = 0) const;

		static PanelWiring route(const PanelLayout &layout);
			/// The room inside a duct of @p width_mm x @p depth_mm: 2 mm
			/// less on each side wall, on the bottom and under the cover
		static double innerArea(double width_mm, double depth_mm);
			/// the outer diameter of a single core PVC wire of @p section_mm2
			/// (H05V-K / H07V-K, from a manufacturer's data sheet, see
			/// panelwiring.cpp), mm; 0 for a cross-section not in the table
		static double outerDiameter(double section_mm2);
			/// the cross-section written on a conductor ("1,5", "2.5 mm²",
			/// "3x1,5" or "3G1,5" -> the part after the x or G); 0 when none
		static double sectionOf(const QString &text);
			/// the device that carries the part of @p e: the master of a
			/// linked contact, else @p e itself
		static Element *partHolder(Element *e);

			/// a duct this full is a finding unless the user sets another
			/// limit (see the source in panelwiring.cpp)
		static constexpr double kDefaultLimitPercent = 70;
};

#endif // PANELWIRING_H
