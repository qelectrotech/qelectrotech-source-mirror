/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef MAINWINDOWSTATE_H
#define MAINWINDOWSTATE_H

#include <QByteArray>

class QMainWindow;

/**
	Restore the docks and toolbars of a main window that opens.
	Wayland and X11 map a maximized window at a small size first and
	maximize it a moment later; Wayland may also make another window small
	for a moment. The docks are squeezed and keep that size: the saved
	state is applied again when the window grows, during its first seconds.
*/
namespace MainWindowState
{
	bool restore(QMainWindow *window, const QByteArray &state);
}

#endif // MAINWINDOWSTATE_H
