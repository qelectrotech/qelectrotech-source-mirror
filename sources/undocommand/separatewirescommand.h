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
#ifndef SEPARATEWIRESCOMMAND_H
#define SEPARATEWIRESCOMMAND_H

#include <QList>

class Conductor;
class Diagram;

/**
	Take the wires of a folio apart that run on top of each other, see
	WireLanes. With wires selected only those move, with only symbols
	selected the wires at them, with nothing selected every wire. Pipes
	and signal lines never move.
*/
namespace SeparateWires
{
	struct Outcome {
			/// Moved, and clear of the others now
		int moved = 0;
			/// Still on top of another wire: no room, or held by the terminals
		int left = 0;
			/// Something is selected, but no wire and no symbol with one
		bool no_wires = false;
	};

		/// One undo step, or none if nothing moves
	Outcome run(Diagram *diagram);
}

#endif // SEPARATEWIRESCOMMAND_H
