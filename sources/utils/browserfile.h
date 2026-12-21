// SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef BROWSERFILE_H
#define BROWSERFILE_H

#include <QByteArray>
#include <QFile>
#include <QString>

/**
	A file the browser (WebAssembly) handed to QElectroTech.

	In the browser the file dialog gives a "weblocalfile:/n/name.ext" path.
	QFile reads it and writes it where the browser allows it (Chrome,
	Edge), but QSaveFile cannot: it needs a temporary file beside it.
	(SQLite cannot open it either: QetDbFile works on a copy, LocalPath.)
*/
namespace BrowserFile
{
		/// @p path is a file the browser handed over
	inline bool isBrowserPath(const QString &path)
	{
		return path.startsWith(QLatin1String("weblocalfile:"));
	}

		/// Write @p bytes over @p browser_path, a file the browser handed
		/// over. The browser's own writable stream (Chrome, Edge) puts the
		/// new content in place only when it is closed, so the file is never
		/// left half written. False, and @p error, where it cannot be written
	inline bool write(const QString &browser_path, const QByteArray &bytes, QString *error = nullptr)
	{
		QFile out(browser_path);
		if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			if (error) *error = out.errorString();
			return false;
		}
		if (out.write(bytes) != bytes.size()) {
			if (error) *error = out.errorString();
			return false;
		}
			//The browser puts the content in place here, and may refuse
		out.close();
		if (out.error() != QFileDevice::NoError) {
			if (error) *error = out.errorString();
			return false;
		}
		return true;
	}
}

#endif // BROWSERFILE_H
