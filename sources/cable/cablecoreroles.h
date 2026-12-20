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
#ifndef CABLECOREROLES_H
#define CABLECOREROLES_H

#include <QList>
#include <QString>
#include <QStringList>

class Conductor;
class ConductorProperties;

/**
	@brief Which core of a cable suits which wire (#2043).

	A wire says what it is by its own colour (IEC 60757 code, before it
	becomes a core: a core's colour is the cable's), by the potential
	type of its potential, by its function, or by a text such as PE or
	N. A core says what it is by the colour the cable type gives it.
	IEC 60445 keeps green-yellow for the protective conductor and blue
	for the neutral.

	Nothing here changes anything: the cable dialog asks assign() which
	core goes to which wire, the project check and the core table ask
	mismatch() whether a core sits on the wrong wire.
*/
namespace CableCoreRoles
{
	enum class Role {
		Unknown,    ///< nothing tells what the wire is
		Protective, ///< PE, PEN, PEL, PEM
		Neutral,    ///< N
		Other       ///< something else is known: L1, 24V, a colour
	};

		/// What @p wire is, from its colour, potential type, function
		/// and text, in that order
	Role role(const ConductorProperties &wire);
		/// What a name says: PE, PEN, PEL, PEM protective, N neutral, the usual names
		/// of a supply (L1, L+, M, 24V, 0V) something else, any other
		/// name nothing
	Role roleOfName(const QString &name);
		/// The properties of @p conductor, with the potential type it
		/// takes from its source when the project gives types at the
		/// source and the wire has none of its own
	ConductorProperties properties(Conductor *conductor);
		/// The IEC 60757 code of a core or wire colour ("gnge" gives
		/// GNYE), empty when it is none
	QString code(const QString &colour);
		/// Whether @p colour is green-yellow
	bool isProtectiveColour(const QString &colour);
		/// The core colour @p wire asks for: its own colour code, else
		/// GNYE for a protective wire and BU for a neutral one
	QString wantedCode(const ConductorProperties &wire);

	/**
		Give each wire a core.
		@param free_cores the core numbers which can be handed out, in
		the order the cable lists them
		@param core_colors the colour of every core of the cable, by
		core number
		@param wires the wires, in the order the line crosses them
		@return the core for each wire, -1 when none is left
	*/
	QList<int> assign(const QList<int> &free_cores,
					  const QStringList &core_colors,
					  const QList<ConductorProperties> &wires);

	/**
		@param core_color the colour of the core the wire is
		@param cable_has_protective whether the cable has a green-yellow
		core at all
		@param wire the wire's properties
		@return why that core does not suit that wire, empty when it does
		or when nothing tells
	*/
	QString mismatch(const QString &core_color,
					 bool cable_has_protective,
					 const ConductorProperties &wire);
}

#endif // CABLECOREROLES_H
