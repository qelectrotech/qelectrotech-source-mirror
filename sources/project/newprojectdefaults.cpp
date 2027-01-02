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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "newprojectdefaults.h"

#include <QSettings>

namespace {
		//They all start with "diagrameditor/default", the prefix of the
		//defaults of a new project in a saved configuration
		//(ConfigProfile::partOf())
	const QString auto_conductor_key = QStringLiteral("diagrameditor/defaultautoconductor");
	const QString device_types_key   = QStringLiteral("diagrameditor/defaultfollowdevicetypes");
	const QString contacts_key       = QStringLiteral("diagrameditor/defaultcontactsfollowid");
	const QString plant_key          = QStringLiteral("diagrameditor/defaultplantlocationinherited");
	const QString sides_key          = QStringLiteral("diagrameditor/defaultterminalsides");
	const QString wires_key          = QStringLiteral("diagrameditor/defaultnumberwires");
	const QString cables_key         = QStringLiteral("diagrameditor/defaultnumbercables");
	const QString designation_key    = QStringLiteral("diagrameditor/defaultdesignationdisplay");
	const QString standard_key       = QStringLiteral("diagrameditor/defaultdrawingstandard");

	QString designationName(QETProject::DesignationDisplay display)
	{
		switch (display) {
			case QETProject::DesignationDisplay::Short: return QStringLiteral("short");
			case QETProject::DesignationDisplay::Full:  return QStringLiteral("full");
			case QETProject::DesignationDisplay::Label: break;
		}
		return QStringLiteral("label");
	}

	QETProject::DesignationDisplay designationFromName(const QString &name)
	{
		if (name == QLatin1String("short")) return QETProject::DesignationDisplay::Short;
		if (name == QLatin1String("full"))  return QETProject::DesignationDisplay::Full;
		return QETProject::DesignationDisplay::Label;
	}

		/// A value as built is not written: the settings only hold choices
	void write(QSettings &settings, const QString &key, const QVariant &value, const QVariant &as_built)
	{
		if (value == as_built)
			settings.remove(key);
		else
			settings.setValue(key, value);
	}
}

/**
	@brief NewProjectDefaults::fromSettings
	@return the options \a settings holds; one it does not hold, or holds
	with a value this QElectroTech does not know, is as built
*/
NewProjectDefaults NewProjectDefaults::fromSettings(const QSettings &settings)
{
	NewProjectDefaults d;
	d.auto_conductor = settings.value(auto_conductor_key, d.auto_conductor).toBool();
	d.follow_device_types = settings.value(device_types_key, d.follow_device_types).toBool();
	d.contacts_follow_id = settings.value(contacts_key, d.contacts_follow_id).toBool();
	d.plant_and_location_inherited = settings.value(plant_key, d.plant_and_location_inherited).toBool();
	d.terminal_sides = settings.value(sides_key, d.terminal_sides).toBool();
	d.number_wires = settings.value(wires_key, d.number_wires).toBool();
	d.number_cables = settings.value(cables_key, d.number_cables).toBool();
	d.designation_display = designationFromName(settings.value(designation_key).toString());
	d.drawing_standard = QETProject::drawingStandardFromName(settings.value(standard_key).toString());
	return d;
}

/**
	@brief NewProjectDefaults::toSettings
	Write the options to \a settings, for the next new project
*/
void NewProjectDefaults::toSettings(QSettings &settings) const
{
	const NewProjectDefaults built;
	write(settings, auto_conductor_key, auto_conductor, built.auto_conductor);
	write(settings, device_types_key, follow_device_types, built.follow_device_types);
	write(settings, contacts_key, contacts_follow_id, built.contacts_follow_id);
	write(settings, plant_key, plant_and_location_inherited, built.plant_and_location_inherited);
	write(settings, sides_key, terminal_sides, built.terminal_sides);
	write(settings, wires_key, number_wires, built.number_wires);
	write(settings, cables_key, number_cables, built.number_cables);
	write(settings, designation_key, designationName(designation_display),
		  designationName(built.designation_display));
	write(settings, standard_key, QETProject::drawingStandardName(drawing_standard),
		  QETProject::drawingStandardName(built.drawing_standard));
}
