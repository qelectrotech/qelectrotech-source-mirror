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
#ifndef AUTOBREAKCONDUCTOR_H
#define AUTOBREAKCONDUCTOR_H

#include <QSet>
#include <QList>

class Diagram;
class Element;
class Terminal;
class Conductor;
class QPointF;
class QUndoCommand;

/**
	@brief The BrokenConductor struct
	A wire cut in two by a symbol: one of the new wires of each side.
*/
struct BrokenConductor
{
	Conductor *side_1 = nullptr;
	Conductor *side_2 = nullptr;
};

/**
	@brief wirePassesBoth
	@param wire
	@param p1 , @param p2 two points of the folio
	@return true if one straight stretch of @a wire goes over both, as
	near as autoBreakConductors() asks for
*/
bool wirePassesBoth(const Conductor *wire, const QPointF &p1, const QPointF &p2);

/**
	@brief autoBreakConductors
	For each terminal of @a element, check if its dock point lies on an
	existing conductor. If so, break the conductor and reconnect through the
	element's terminal.  Broken conductors from the same circuit (sharing the
	same far-end endpoint) are broken together; independent crossing
	conductors are left untouched.
	@param diagram            the diagram containing the conductors
	@param element            the element whose terminals trigger breaks
	@param parent             undo command under which break/reconnect
	                          sub-commands are created
	@param conductors_handled shared list of conductors already claimed by
	                          a previous call in the same batch (prevents
	                          double-processing when multiple elements are
	                          broken in one pass)
	@param used_terminals     shared set of terminals already used as
	                          connect_to or other_terminal in the same batch
	@param broken             if given, the wires cut in two are added to
	                          it, for numberBrokenConductors()
	@return set of terminals that were connected to a broken conductor's
	        far-end (useful for preventing duplicate auto-connect)
*/
QSet<Terminal *> autoBreakConductors(
	Diagram *diagram,
	Element *element,
	QUndoCommand *parent,
	QList<Conductor *> &conductors_handled,
	QSet<Terminal *> &used_terminals,
	QList<BrokenConductor> *broken = nullptr);

/**
	@brief drawThroughSymbols
	With QetSettings::drawnWireCutBySymbols(): where @a wire, just drawn
	and not on its folio yet, runs straight over two terminals of a symbol
	that have no wire yet, make wires from symbol to symbol in its place,
	in one undo step. A symbol parts the potential unless it is a terminal
	block: each side takes the number of the wires it is joined to.
	@return true if it did, @a wire is deleted then
*/
bool drawThroughSymbols(Conductor *wire, Diagram *diagram);

/**
	@brief numberBrokenConductors
	Number the two sides of the wires autoBreakConductors() has just cut.
	Both have taken the number of the old wire. Where the symbol parts the
	potential (a fuse or a contact, not a terminal block), the user
	setting QetSettings::splitWireNumbers() says whether they keep it.
	Does nothing when no numbering is active, or on a wire without number.
	@param diagram            the diagram containing the conductors
	@param symbol             name of the symbol, to ask about it
	@param broken             the wires cut, all of one step
	@param conductors_handled the old wires, which go with the step
	@param parent             undo command of the step
*/
void numberBrokenConductors(
	Diagram *diagram,
	const QString &symbol,
	const QList<BrokenConductor> &broken,
	const QList<Conductor *> &conductors_handled,
	QUndoCommand *parent);

#endif // AUTOBREAKCONDUCTOR_H
