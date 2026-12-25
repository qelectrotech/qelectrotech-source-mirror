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
#ifndef CUTPASTE_H
#define CUTPASTE_H

#include <QUuid>

class QDomDocument;
class QETProject;

/**
	Cut then paste in the same project moves the symbols: they keep their
	label and their links, instead of landing as a new copy (discussion
	#1174). A preference, off by default.

	A cut writes a mark of its own on the clipboard, and the project
	remembers the mark of its last cut. The paste of that cut takes the mark
	away, so a second paste is a copy; undoing the paste gives it back, and
	undoing the cut takes it away too.
*/
namespace CutPaste
{
	/// Settings > General: cut and paste keeps the label and the links
	bool keepsLinks();
	void setKeepsLinks(bool keeps);

	void mark(QDomDocument &fragment, const QUuid &cut, QETProject *project);
	bool isMove(QETProject *project, const QDomDocument &fragment);
}

#endif // CUTPASTE_H
