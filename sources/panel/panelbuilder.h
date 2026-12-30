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
#ifndef PANELBUILDER_H
#define PANELBUILDER_H

#include "paneldata.h"

#include <QCoreApplication>
#include <QDomElement>
#include <QList>
#include <QRectF>
#include <QString>

class Diagram;
class Element;
class QetShapeItem;
class TerminalStrip;
class QUndoCommand;

/**
	@brief The editing steps of a cabinet layout, without a dialog: the
	menu "Cabinet layout", the script API and the tests use them. Every
	step is one undo step of the folio.
*/
class PanelBuilder
{
	Q_DECLARE_TR_FUNCTIONS(PanelBuilder)

	public:
			/// a part of the layout (surface, rail, duct, cut-out, keep-out
			/// area) as a rectangle -- an ellipse for a round cut-out -- of
			/// @p scene_rect on @p diagram
		static QetShapeItem *addPart(Diagram *diagram, const QRectF &scene_rect,
									 const PanelData &data, const QString &undo_text);
			/// the smallest drawing scale (millimetres per scene unit) of
			/// 0.25, 0.5, 1, 2, 2.5, 5, 10, 20 at which a surface of
			/// @p width_mm x @p height_mm fits into the folio
		static double fittingScale(Diagram *diagram, double width_mm, double height_mm);
			/// a mounting surface of @p width_mm x @p height_mm at the top
			/// left of the folio; @p data.mm_per_unit 0: the fitting scale
		static QetShapeItem *addSurface(Diagram *diagram, double width_mm, double height_mm,
										PanelData data);
			/// a DIN rail or a duct centred along the surface, its centre
			/// line @p centre_mm from the zero edge (horizontal) or from the
			/// side of the zero point (vertical)
		static QetShapeItem *addProfile(QetShapeItem *surface, const PanelData &data, bool horizontal,
										double length_mm, double width_mm, double centre_mm);
			/// ducts along the edges and between @p rows rows, one 35 mm DIN
			/// rail in the middle of each row. Returns the parts added
		static int addGrid(QetShapeItem *surface, int rows, double duct_width_mm);
		static QetShapeItem *addCutout(QetShapeItem *surface, const PanelHole &hole,
									   const QString &designation);
		static QetShapeItem *addKeepout(QetShapeItem *surface, const QRectF &rect_mm);
			/// the undo command that gives @p shape the data @p data (not
			/// pushed); a cut-out is drawn anew at its size around its
			/// centre at @p mm_per_unit, as an ellipse when it is round and
			/// as a rectangle else, so the folio shows what the DXF holds.
			/// nullptr when nothing changes
		static QUndoCommand *changeData(QetShapeItem *shape, const PanelData &data, double mm_per_unit);

			/// the sizes of a device from one of its two places
		struct Sizes {
			double width_mm = 0, height_mm = 0, depth_mm = 0, rail_axis_mm = 0;
				/// no width, height nor depth: a rail axis alone is no size
			bool isNull() const {
				return width_mm <= 0 && height_mm <= 0 && depth_mm <= 0;
			}
				/// width, height, depth, rail axis: 0 to 3
			double at(int i) const {
				return i == 0 ? width_mm : i == 1 ? height_mm : i == 2 ? depth_mm : rail_axis_mm;
			}
			bool operator==(const Sizes &o) const {
				return width_mm == o.width_mm && height_mm == o.height_mm
						&& depth_mm == o.depth_mm && rail_axis_mm == o.rail_axis_mm;
			}
			bool operator!=(const Sizes &o) const {return !(*this == o);}
		};
			/// a device of the schematic that can go on a layout
		struct Candidate {
			Element *element = nullptr;
			QString label;
			double width_mm = 0, height_mm = 0, depth_mm = 0;
				/// from the top of the device to the middle of its DIN rail
				/// clip; 0 when unknown, the device is then centred on the rail
			double rail_axis_mm = 0;
			bool placed = false;    ///< a layout of the project has it already
				/// the two places the sizes above can come from: the
				/// informations width_mm, height_mm... of the symbol and
				/// its main article (Parts tab)
			Sizes information, parts;
			bool from_parts = false;    ///< they come from the main article
				/// a size in one of the two is no plain number ("57,5 mm")
			bool unreadable = false;

			Sizes sizes() const {return {width_mm, height_mm, depth_mm, rail_axis_mm};}
				/// size @p i, in the order of Sizes, is in both places with
				/// two values. A place with a rail axis alone holds no
				/// sizes, so there is nothing to choose from
			bool sizeDiffers(int i) const {
				if (information.isNull() || parts.isNull()) return false;
				const double a = information.at(i), b = parts.at(i);
				return a > 0 && b > 0 && a != b;
			}
			bool sizesDiffer() const {
				return sizeDiffers(0) || sizeDiffers(1) || sizeDiffers(2) || sizeDiffers(3);
			}
		};
			/// the devices of the project (folios without a mounting
			/// surface), one per label, sorted by label
		static QList<Candidate> candidates(Diagram *diagram);
			/// the sizes of @p devices written into their main article (Parts
			/// tab) and their informations width_mm, height_mm, depth_mm and
			/// rail_axis_mm taken away, one undo step on @p diagram. A size
			/// that is 0 leaves the one of the article as it is, and where
			/// the article has none the information is moved: no size is
			/// lost. A device without such informations is left alone, and so
			/// is one with a size that is no plain number.
			/// @return the devices changed
		static int moveSizesToParts(Diagram *diagram, const QList<Candidate> &devices);
			/// the devices as rectangles of their size onto the DIN rails of
			/// @p surface from left to right, what does not fit in rows on
			/// the free surface. Devices without a size are left out.
			/// @return the devices placed; @p report says what was left out
		static int placeDevices(QetShapeItem *surface, const QList<Candidate> &devices,
								QStringList *report = nullptr);

			/// the width of each terminal of @p strip as its terminal strip
			/// editor knows it, the reference width where it has none
		static QList<double> terminalWidths(TerminalStrip *strip);
			/// a terminal strip of terminals of @p widths, @p height_mm
			/// across the rail, onto the first DIN rail of @p surface with
			/// room for it; null when there is none
		static Element *placeTerminalStrip(QetShapeItem *surface, const QString &name,
										   const QList<double> &widths, double height_mm);

			/// the definition of the layout element of a device: a
			/// rectangle of its size at the scale @p mm_per_unit with its
			/// label; it carries the sizes, the device it stands for
			/// (information panel_of) and the drilling patterns
		static QDomElement deviceDefinition(QDomDocument &document, const QString &label,
											const QString &title, double width_mm, double height_mm,
											double depth_mm, double mm_per_unit, const QString &panel_of,
											const QDomElement &patterns = QDomElement(),
											const QList<double> &dividers_mm = QList<double>());

			/// the element of @p definition, kept in the project's embedded
			/// collection, at @p pos; a child of @p parent, else one undo step.
			/// Undoing it takes the definition out of the collection again.
		static Element *addDevice(Diagram *diagram, const QDomElement &definition,
								  const QString &label, const QPointF &pos,
								  QUndoCommand *parent = nullptr);
};

#endif // PANELBUILDER_H
