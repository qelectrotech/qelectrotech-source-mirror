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
#ifndef DEVICERENUMBERDIALOG_H
#define DEVICERENUMBERDIALOG_H

#include <QCoreApplication>

class QETProject;
class QWidget;

/**
	@brief The DeviceRenumberDialog class
	Numbering > Renumber devices...: asks in which order the devices of the
	project are counted, shows the old and new labels, and numbers them as
	one undo step (DeviceRenumber).
*/
class DeviceRenumberDialog
{
	Q_DECLARE_TR_FUNCTIONS(DeviceRenumberDialog)

	public:
		static void run(QETProject *project, QWidget *parent);
};

#endif // DEVICERENUMBERDIALOG_H
