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
#include "xlsxexportdialog.h"

#include "xlsxexport.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>

QString XlsxExport::savePath(QWidget *parent, const QString &path,
							 const QString &selected_filter)
{
	const QString result = withSuffix(path, selected_filter);
		//The dialog asked about replacing the name typed, not this one
	if (result != path && QFile::exists(result)
			&& QMessageBox::question(
				parent, QCoreApplication::translate("XlsxExport", "Replace file"),
				QCoreApplication::translate("XlsxExport", "%1 already exists.\nDo you want to replace it?")
					.arg(QDir::toNativeSeparators(result)))
			!= QMessageBox::Yes) {
		return QString();
	}
	return result;
}
