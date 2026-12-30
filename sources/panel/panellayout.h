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
#ifndef PANELLAYOUT_H
#define PANELLAYOUT_H

#include "paneldata.h"

#include <QCoreApplication>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>

class Diagram;
class Element;
class QetShapeItem;

/**
	@brief A DIN rail or a duct seen from its surface: where its centre
	line runs and how long and wide it is, in millimetres.
*/
struct PanelProfile
{
	QetShapeItem *shape = nullptr;
	PanelData data;
	QPointF start_mm, end_mm;
	double length_mm = 0;
	double width_mm = 0;
};

/**
	@brief A device (an element) lying on a surface.
*/
struct PanelDevice
{
	Element *element = nullptr;
	QString designation;
	QPointF pos_mm;               ///< insertion point
	double angle = 0;
	double width_mm = 0, height_mm = 0, depth_mm = 0;
	QRectF rect_mm;               ///< outline on the surface
	bool on_rail = false;         ///< held by a DIN rail: leaves no holes
	QString variant;              ///< the drilling pattern in use
	QList<PanelPattern> patterns;
};

/**
	@brief Everything on one mounting surface the manufacturing needs:
	the surface, the rails, ducts and devices on it, and the holes they
	leave, in millimetres from the surface's zero point.

	A cabinet layout is drawn on an ordinary folio: a rectangle is a
	mounting surface, a DIN rail, a duct, a cut-out or a keep-out area by
	its PanelData; a part belongs to the surface its centre lies on.
	A device is an element; its size comes from its informations width_mm,
	height_mm (and depth_mm), else from its drawing.
*/
class PanelLayout
{
	Q_DECLARE_TR_FUNCTIONS(PanelLayout)

	public:
			/// the smallest spacing of a fixing row; a smaller one counts as 0
		static constexpr double kMinSpacingMm = 1;

		explicit PanelLayout(QetShapeItem *surface);

			/// the mounting surfaces of @p diagram, top to bottom, left to right
		static QList<QetShapeItem *> surfaces(Diagram *diagram);
			/// the drilling patterns in the definition of @p element
		static QList<PanelPattern> patternsOf(Element *element);
			/// the scene rectangle of a device: its informations width_mm
			/// and height_mm at @p mm_per_unit from its insertion point,
			/// turned with it, else its drawing
		static QRectF deviceRect(Element *element, double mm_per_unit);
			/// a number of an element information ("12,5" or "12.5"), 0 if none
		static double infoNumber(Element *element, const QString &key);

		QetShapeItem *surface() const {return m_surface;}
		PanelData surfaceData() const {return m_data;}
		QString name() const;
		double widthMm() const {return m_width;}
		double heightMm() const {return m_height;}
		double mmPerUnit() const {return m_data.mm_per_unit;}
		QRectF sceneRect() const {return m_scene_rect;}

			/// scene point to millimetres from the zero point (x along the
			/// zero edge, y away from it) and back
		QPointF toMm(const QPointF &scene) const;
		QPointF toScene(const QPointF &mm) const;
		QRectF toSceneRect(const QRectF &mm) const;

		QList<PanelProfile> profiles() const {return m_profiles;}
		QList<PanelDevice> devices() const {return m_devices;}
		QList<PanelHole> holes() const {return m_holes;}
		QList<QRectF> keepouts() const {return m_keepouts;}
		QStringList warnings() const {return m_warnings;}

			/// one line per kind of rail and duct: pieces and their lengths
		QStringList cutList() const;

	private:
		void collect();
		void addProfileHoles(const PanelProfile &profile);
		void addDeviceHoles(const PanelDevice &device);
		void addHole(PanelHole hole);

		QetShapeItem *m_surface = nullptr;
		PanelData m_data;
		QRectF m_scene_rect;
		double m_width = 0, m_height = 0;
		QList<PanelProfile> m_profiles;
		QList<PanelDevice> m_devices;
		QList<PanelHole> m_holes;
		QList<QRectF> m_keepouts;
		QStringList m_warnings;
};

#endif // PANELLAYOUT_H
