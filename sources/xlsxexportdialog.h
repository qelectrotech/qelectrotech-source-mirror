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
#ifndef XLSXEXPORTDIALOG_H
#define XLSXEXPORTDIALOG_H

#include <QString>

class QWidget;

/**
	The save dialog helper of the workbook export (#1990), apart from the
	writer (xlsxexport.h) so that the writer needs no Qt Widgets
*/
namespace XlsxExport
{
		/// withSuffix(), asking first when that changed the name to one
		/// of a file which exists (the dialog only asked about the name
		/// typed); empty when the user said no
	QString savePath(QWidget *parent, const QString &path,
					 const QString &selected_filter);
}

#endif // XLSXEXPORTDIALOG_H
