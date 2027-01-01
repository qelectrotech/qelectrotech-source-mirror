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
#ifndef CIRCUITCHECK_H
#define CIRCUITCHECK_H

#include "../projectcheck.h"

class Element;
class QETProject;

/**
	@brief The CircuitCheck namespace
	The checks of the Check panel that read the schematic as a circuit,
	not symbol by symbol. Wires, junctions, folio reports and the two
	sides of a strip terminal make one potential; every other symbol is a
	device between potentials, with the switching paths its link type and
	terminal names give (EN 50005 / IEC 60947-1: 13-14 make, 11-12 break,
	1-2 a pole).

	- controlCircuit(): the contactor logic as a sum of products for each
	  coil. Contactors whose main contacts short-circuit the supply when
	  both are closed must not be able to pull in together (IEC 60204-1,
	  9.3.4): an interlock missing, in one direction only, or made by
	  push-buttons alone is listed. So is a self-holding contact with no
	  contact in its path to switch it off, and a loop of coils with no
	  stable state.
	- wireProtection(): In of a protective device against Iz of the wires
	  behind it (IEC 60364-4-43, 433.1), Iz for PVC insulated copper,
	  reference method B1, three loaded conductors, 40 °C (IEC 60364-5-52
	  tables B.52.4 and B.52.14).
	- residualCurrent(): RCDs in series that are not selective, and
	  socket-outlets with no RCD of at most 30 mA in front (IEC 60364-4-41,
	  411.3.3).
	- motors(): motors with no fuse or circuit-breaker in front, or with
	  no contactor, drive or switch of their own.

	For wireProtection() and residualCurrent(), the input of a protective device is the side that
	leads to the supply: a source symbol, or a wire from a folio report
	linked to no other. Never its terminal numbers, since a device may be
	fed from below; a device whose supply side is not found is counted
	in the note and in the result's unchecked lines, which the panel
	shows, so that "nothing found" is not read as "checked".

	What cannot be decided from the schematic (no supply found, no rated
	current) is said in the result's note, never assumed. They read the
	built folios: the caller builds the lazy ones first.
*/
namespace CircuitCheck
{
	ProjectCheck::Result controlCircuit(QETProject *project);
	ProjectCheck::Result wireProtection(QETProject *project);
	ProjectCheck::Result residualCurrent(QETProject *project);
	ProjectCheck::Result motors(QETProject *project);

		/// The rated current In of a protective device in A, 0 when not
		/// known: its current rating, else the current written in its
		/// description, designation, comment or label ("C16", "10 A")
	double ratedCurrentOf(Element *element);
		/// The cross-section in mm² written in @p text ("1,5", "2.5 mm²",
		/// "3x1,5", "3G1,5"), 0 when none
	double sectionOf(QString text);
		/// Iz in A of a PVC insulated copper wire of @p mm2, reference
		/// method B1, three loaded conductors, at 40 °C; 0 below 1.5 mm²
		/// or above 120 mm², where the table used ends
	double capacityOf(double mm2);
}

#endif // CIRCUITCHECK_H
