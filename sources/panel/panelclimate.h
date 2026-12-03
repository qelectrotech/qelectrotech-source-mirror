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
#ifndef PANELCLIMATE_H
#define PANELCLIMATE_H

#include "paneldata.h"

#include <QCoreApplication>
#include <QDialog>
#include <QList>
#include <QPointer>
#include <QString>

class Element;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTableWidget;
class QTableWidgetItem;
class QetShapeItem;

/**
	@brief The heat balance of an enclosure: the power loss of the devices
	on its mounting surface, the heat its walls give off, the temperature
	inside without cooling, and the cooling or heating it needs to keep
	the inside air between the temperatures allowed.

	Each relation names its source where it is worked out (panelclimate.cpp):
	- surface factors b and the effective surface A_e = sum(A_0 * b):
	  IEC/TR 60890;
	- heat through the walls Q = k * A_e * dT, k = 1 / (R_si + R_si):
	  EN ISO 6946;
	- air of a filter fan V = Q / (rho * c_p * dT), rho and c_p of dry air
	  from the constants of the ISO standard atmosphere (ISO 2533).

	The result is a guide value for planning, for an even power loss and
	mixed air inside. It is not the verification of the temperature rise
	of an assembly (IEC 61439-1, 10.10), which IEC/TR 60890 does with its
	own enclosure constants.

	The power loss of a device is its element information power_loss_w
	(W): on the device of the layout, else in its definition (the symbol),
	else on the device of the schematic it stands for (information
	panel_of). A value present counts, 0 included; an empty one is none.
	Terminal strips are left out.
*/
struct PanelClimate
{
	Q_DECLARE_TR_FUNCTIONS(PanelClimate)

	public:
		struct Device {
			Element *element = nullptr;    ///< the device on the layout
			QString designation;
			double watts = 0;
			QString source;                ///< where the value comes from, empty when none
			bool own = false;              ///< watts is the layout device's own power_loss_w (0 included)
				/// the value without the device's own one: its symbol or the
				/// schematic; source empty when there is none
			double fallback_watts = 0;
			QString fallback_source;
		};

		PanelClimateSettings settings;
		QString name;                      ///< the mounting surface
		double width_mm = 0, height_mm = 0, depth_mm = 0;
		bool size_estimated = false;       ///< a size worked out, not given
		QList<Device> devices;
		int without_loss = 0;              ///< devices with no power loss known
		double device_w = 0;               ///< sum of the devices' power loss
		double power_w = 0;                ///< counted: simultaneity * devices + extra
		double area_m2 = 0;                ///< effective surface A_e
		double wall_w_k = 0;               ///< k * A_e, heat through the walls per kelvin
		double rise_k = 0;                 ///< inside temperature rise without cooling
		double inside_c = 0;               ///< inside temperature without cooling
		double cooling_w = 0;              ///< heat to take away (<= 0: none)
		double heating_w = 0;              ///< heat to bring in (<= 0: none)
		double fan_m3h = 0;                ///< filter fan air flow, 0: outside not cooler
		double exchanger_w_k = 0;          ///< air/air heat exchanger, W/K

			/// the results again from the devices, sizes and settings
		void evaluate();
		bool needsCooling() const {return cooling_w > kNegligibleW;}
		bool needsHeating() const {return heating_w > kNegligibleW;}

			/// the heat balance of the enclosure of @p surface, with the
			/// settings the surface keeps or with @p settings
		static PanelClimate compute(QetShapeItem *surface);
		static PanelClimate compute(QetShapeItem *surface, const PanelClimateSettings &settings);
			/// A_e in m² for installation 1..7, sizes in m
		static double effectiveArea(int installation, double width_m, double height_m, double depth_m);
		static QString installationName(int installation);
			/// the power loss in W @p element carries in its information
			/// power_loss_w (@p in_definition false) or in the one of its
			/// definition; false when there is none. 0 is a value.
		static bool powerLoss(Element *element, bool in_definition, double *watts);
			/// m³ K / (W h): air flow of a fan per watt and kelvin, air at @p air_c
		static double airFactor(double air_c);

			/// less than this is no cooling or heating, W
		static constexpr double kNegligibleW = 0.05;
			/// estimated size: the mounting surface plus this on every side, mm
		static constexpr double kMarginMm = 50;
			/// estimated depth: the deepest device plus this, at least kMinDepthMm
		static constexpr double kDepthMarginMm = 100;
		static constexpr double kMinDepthMm = 300;
};

/**
	@brief Cabinet layout > Heat balance of the enclosure...: the
	conditions, the power loss of each device (a value typed in is kept
	by the device on the layout) and the result, worked out again with
	every change. OK keeps the conditions with the mounting surface, as
	one undo step together with the changed power losses.
*/
class PanelClimateDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit PanelClimateDialog(QetShapeItem *surface, QWidget *parent = nullptr);
		void accept() override;
			/// the climate the dialog shows now
		PanelClimate current() const;

	private:
		PanelClimateSettings settings() const;
		void recompute();
		void powerLossEdited(QTableWidgetItem *item);

			/// a row of the table: the device's own value or none (then
			/// the symbol's or the schematic's counts)
		struct Row {
			bool own = false;
			double watts = 0;
		};

		QPointer<QetShapeItem> m_surface;
		PanelClimate m_base;               ///< devices and the sizes worked out
		PanelClimateSettings m_stored;     ///< the conditions as the surface keeps them
		int m_stored_installation = 0;     ///< index of the combo box on opening
		QList<Row> m_rows;
		QComboBox *m_installation = nullptr;
		QDoubleSpinBox *m_ambient = nullptr, *m_inside = nullptr,
			*m_ambient_min = nullptr, *m_inside_min = nullptr, *m_k = nullptr,
			*m_simultaneity = nullptr, *m_extra = nullptr,
			*m_width = nullptr, *m_height = nullptr, *m_depth = nullptr;
		QTableWidget *m_table = nullptr;
		QLabel *m_result = nullptr;
};

#endif // PANELCLIMATE_H
