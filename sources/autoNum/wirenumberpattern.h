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
#ifndef WIRENUMBERPATTERN_H
#define WIRENUMBERPATTERN_H

#include <QList>
#include <QString>

#include <functional>

class Conductor;
class DiagramContext;
class QETProject;
class QUndoCommand;

/**
	@brief The WireNumberPattern namespace
	Wire numbers from a pattern one can read, beside the numberings of
	the autonumbering dock (NumerotationContext): "{page}.{n:2}" gives
	200.01, 200.02 ... on folio 200.

	Fields of a pattern:
	- {page}      the folio number: the title block field "folio" up
	              to a "/", so that "%id/%total" gives 1, not 1/3
	- {column}    the column of the start of the wire
	- {row}       the row letter of the start of the wire
	- {location}  the location of the folio (+), without the +
	- {plant}     the plant of the folio (=), without the =
	- {n}         the counter; {n:3} at least 3 digits (001), 9 at
	              most; {n:A} or {n:a} in letters (A ... Z, AA ...)

	The counter starts again on each folio, in each location, or runs
	over the whole project (Scope). A reserve leaves numbers free after
	each folio, so that a wire drawn later on folio 1 still gets a
	number of folio 1 while the next folios keep theirs. A folio is
	numbered by columns (left to right, then top down) or by rows.

	Fixed mode keeps every number a wire has and gives the wires without
	one the first free number of their folio. Recalculate gives every
	wire its number anew, in order; a text that the pattern cannot give
	on the folios of the project (typed by hand: "L1", "+24V", "PE"), a
	counter below the first number and a frozen wire are kept. A
	pattern of fields only (counterStandsAlone(), such as {n:A}) cannot
	tell its numbers from such names: the dialog says so.

	A new wire (ConductorAutoNumerotation) takes the first free number
	of its folio in both modes; no other wire changes.

	One number per potential: the wires joined through terminals,
	junctions and folio reports carry one number. The settings are kept
	with the project, as project properties "wire_number_pattern*"; a
	project that never used them has none and saves as before.
*/
namespace WireNumberPattern
{
	enum class Scope { Folio, Location, Project };
	enum class Order { Columns, Rows };
	enum class Mode { Fixed, Recalculate };

	struct Settings {
			/// New wires take their number from the pattern
		bool active = false;
		QString pattern = QStringLiteral("{page}.{n:2}");
		Scope scope = Scope::Folio;
			/// Numbers kept free after each folio
		int reserve = 0;
		Order order = Order::Columns;
		Mode mode = Mode::Fixed;
			/// The first number of a counter
		int start = 1;

		bool operator==(const Settings &other) const;
		bool operator!=(const Settings &other) const
		{ return !(*this == other); }
	};

	Settings settings(QETProject *project);
	void setSettings(QETProject *project, const Settings &settings);
	void write(DiagramContext &properties, const Settings &settings);
	Settings oneCount();
	bool isKey(const QString &key);

		/// What is written where the fields of a pattern stand
	struct Context {
		QString page, column, row, location, plant;
	};
	QString format(const QString &pattern, const Context &context, int n);
	QString letters(int n);
	QString problem(const QString &pattern);
	bool counterStandsAlone(const QString &pattern);

		/// One potential and the number it gets
	struct Change {
		QList<Conductor *> wires;
		QString old_text;
		QString new_text;
	};
	struct Plan {
		QList<Change> changes;
			/// Potentials looked at
		int potentials = 0;
			/// Potentials that keep their number
		int kept = 0;
	};
	Plan plan(QETProject *project, const Settings &settings,
		  const QList<Conductor *> &drawn = {},
		  const QList<Conductor *> &leaving = {});
		/// Tells whether the pattern can have given a text in @p project;
		/// any other was typed by hand (L1, +24V, PE)
	std::function<bool (const QString &)> givenTexts(QETProject *project,
							 const Settings &settings);
	QUndoCommand *command(const Plan &plan, QUndoCommand *parent = nullptr);
}

#endif // WIRENUMBERPATTERN_H
