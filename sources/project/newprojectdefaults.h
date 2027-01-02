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
#ifndef NEWPROJECTDEFAULTS_H
#define NEWPROJECTDEFAULTS_H

#include "qetproject.h"

class QSettings;

/**
	@brief The NewProjectDefaults struct
	The options of a project (Project properties > General, and the
	automatic creation of conductors of the Project menu) every new project
	starts with, chosen in Configure QElectroTech > New project. As built,
	they are what a new project had before they could be chosen. A project
	read keeps what its file says.
*/
struct NewProjectDefaults
{
	bool auto_conductor = true;
	bool follow_device_types = false;
	bool contacts_follow_id = false;
	bool plant_and_location_inherited = false;
	bool terminal_sides = false;
		///New wires are numbered 1, 2, 3... (WireNumberPattern::oneCount())
	bool number_wires = false;
		///New cables are numbered W1, W2, W3...
	bool number_cables = false;
	QETProject::DesignationDisplay designation_display = QETProject::DesignationDisplay::Label;
	QETProject::DrawingStandard drawing_standard = QETProject::DrawingStandard::AsBefore;

	static NewProjectDefaults fromSettings(const QSettings &settings);
	void toSettings(QSettings &settings) const;
};

#endif // NEWPROJECTDEFAULTS_H
