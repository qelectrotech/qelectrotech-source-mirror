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
#ifndef COPIEDIDS_H
#define COPIEDIDS_H

#include <QList>

#include <functional>

class Conductor;
class Diagram;
class Element;
class QETProject;
class QUndoCommand;

/**
	@brief The CopiedIds namespace
	With QetSettings::copiesGetNextIds(), copied symbols and wires get IDs
	of their own instead of none: the copy of K1 is K2 when that is the
	next one free, and the symbols which shared a label share the new one
	(a button and its lamp). Terminals get the next free numbers of their
	strip, and wires the next numbers of the project's wire number pattern.
*/
namespace CopiedIds
{
		/// Whether the copy @p element keeps its information until
		/// renumber() gives it its new label: a device or a terminal with
		/// a label, not what names no device of its own (a contact, a
		/// folio report, a footprint)
	bool keepsInformation(const Element *element);
		/// Tells the wires whose copy keeps its text, in a project which
		/// numbers by a pattern: a name typed by hand (L1, +24V),
		/// or none in a wire frozen without. Made once for all the copies,
		/// and asked before their text is erased
	std::function<bool (const Conductor *)> keptWires(QETProject *project);
	void renumber(Diagram *folio, QList<Element *> copies,
				  const QList<Conductor *> &wires, QUndoCommand *parent);
}

#endif // COPIEDIDS_H
