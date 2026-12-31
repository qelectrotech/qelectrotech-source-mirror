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
#ifndef MODELTERMINALDATA_H
#define MODELTERMINALDATA_H

#include <QColor>
#include <QString>
#include <QStringList>
#include <optional>
#include <qetgraphicsitem/element.h>
#include <qetinformation.h>
#include <TerminalStrip/realterminal.h>

struct modelRealTerminalData
{
		///The Installation, Location and Label (BMK) of the piece the cable
		///lands on, one line by field : what the strip draws in the box
		///under its cable (RealTerminal::cableTarget) and what the Target
		///cell shows, both read line by line. A "/" written inside a field
		///is part of that field, never a separator.
		///A target typed in by hand is kept as it was written, and nothing
		///is shown when the cable lands on nothing worth naming and no text
		///was ever written in.
		static QString targetText(const QVector<QString> &target_)
		{
			QStringList fields_;
			for (const QString &field_ : target_)
			{
				if (!field_.isEmpty()) {
					fields_ << field_;
				}
			}
			return fields_.join(QLatin1Char('\n'));
		}

		static modelRealTerminalData data(const QSharedPointer<RealTerminal> &real_t)
		{
			modelRealTerminalData mrtd;
			if (!real_t.isNull())
			{
				mrtd.level_ = real_t->stage();
				mrtd.label_ = real_t->label();
				mrtd.Xref_ = real_t->Xref();
				mrtd.cable_ = real_t->cable();
				mrtd.cable_wire = real_t->cableWire();
				mrtd.cable_target_ = targetText(real_t->cableTarget());
				mrtd.cable_target_auto_ = real_t->cableTargetIsAutomatic();
				mrtd.cable_auto_ = real_t->cableIsAutomatic();
				mrtd.conductor_ = real_t->conductor();
				mrtd.led_ = real_t->isLed();
				mrtd.shield_ = real_t->isShield();
				mrtd.shield_cable_uuid_ = real_t->shieldCableUuid();
				if (!mrtd.cable_auto_ && !mrtd.shield_cable_uuid_.isNull()) {
					mrtd.shield_cable_name_ = mrtd.cable_;
					const auto info = real_t->terminalData().m_informations;
					mrtd.cable_ = info.value(RealTerminal::cableInfoKey()).toString();
					mrtd.cable_wire = info.value(RealTerminal::cableWireInfoKey()).toString();
				}
				mrtd.separator_ = real_t->hasSeparatorAfter();
				mrtd.end_stop_ = real_t->hasEndStopAfter();
				{
						//Each wire with the clamping point it lands on,
						//"1: G1:+, 3: B3:1" (issue #2136)
					QStringList points;
					for (const auto &wire : real_t->clampedWires()) {
						if (wire.clamping_point < 1) {
							continue;
						}
						const QString point = QString::number(wire.clamping_point);
						points << (wire.target.isEmpty()
								   ? point : point + QStringLiteral(": ") + wire.target);
					}
					mrtd.clamping_points_ = points.join(QStringLiteral(", "));
				}
				mrtd.color_ = real_t->color();
				mrtd.stripe_color_ = real_t->stripeColor();
				mrtd.section_ = real_t->section();
				mrtd.width_mm_ = real_t->widthMm();
				mrtd.catalog_entry_ = real_t->catalogEntry();
				mrtd.type_ = real_t->type();
				mrtd.function_ = real_t->function();
				mrtd.form_ = real_t->form();
				mrtd.element_ = real_t->element();
				mrtd.real_terminal = real_t.toWeakRef();
				mrtd.part_number_ = real_t->terminalData().m_informations
						.value(QETInformation::ELMT_MANUFACTURER_REF).toString();
				mrtd.bridged_ = real_t->isBridged();
				mrtd.spare_ = real_t->isSpare();
			}

			return mrtd;
		}

		int level_ = -1;
		QString label_;
		QString Xref_;
		QString cable_;
		QString cable_wire;
			//Where the cable lands, past this strip : Installation / Location / Label
		QString cable_target_;
			//True when cable_target_ comes from the project (read only),
			//false when it is empty or was typed in by hand (editable)
		bool cable_target_auto_ = false;
		bool cable_auto_ = false;	//True when cable_ and cable_wire come from the cables of the project
		QString conductor_;
		bool led_ = false;
		bool shield_ = false;
		QUuid shield_cable_uuid_;
		std::optional<QString> shield_cable_name_;
		bool separator_ = false;	//A separator plate is mounted after the terminal
		bool end_stop_ = false;		//An end stop is mounted after the terminal
		QString clamping_points_;	//The wires with their clamping points, read only
		QColor color_;		//Invalid = no color set by the user
		QColor stripe_color_;	//Second color of a two-tone color, invalid if plain
		qreal section_ = 0;	//In mm2, 0 = no section set by the user
		qreal width_mm_ = 0;	//In mm, 0 = no width set by the user
		QString catalog_entry_;	//Terminal chosen in the catalog, empty if the width was typed
		QString part_number_;	//The part number, read only
		bool bridged_ = false;
		bool spare_ = false;	//Spare terminal, on no folio (RealTerminal::isSpare())

		ElementData::TerminalType type_ = ElementData::TerminalType::TTGeneric;
		ElementData::TerminalForm form_{};
		ElementData::TerminalFunction function_ = ElementData::TerminalFunction::TFGeneric;
		QPointer<Element> element_;

		QWeakPointer<RealTerminal> real_terminal;
};

struct modelPhysicalTerminalData
{
		QVector<modelRealTerminalData> real_data;
		int pos_ = -1;
		QUuid uuid_;
};

inline bool operator == (const modelPhysicalTerminalData &data_1, const modelPhysicalTerminalData &data_2) {
	return data_1.uuid_ == data_2.uuid_;
}

#endif // MODELTERMINALDATA_H
