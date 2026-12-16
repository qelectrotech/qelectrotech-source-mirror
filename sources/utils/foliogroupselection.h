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
#ifndef FOLIOGROUPSELECTION_H
#define FOLIOGROUPSELECTION_H

#include <QList>
#include <QString>
#include <QStringList>

class Diagram;

/**
	@brief The FolioGroupSelection namespace
	Picks the folios of one folio group, or of one sub-group of a group,
	to print or export them alone (issue #730). A folio's group and
	sub-group are the ones its title block shows: its own, else its plant
	(=) and location (+), as %{folio_group} and %{folio_subgroup}.
*/
namespace FolioGroupSelection
{
	/**
		The levels of a group or sub-group name: "PlantA / LocationX" is
		two levels, PlantA then LocationX. Levels are split at a slash
		with spaces on both sides, so "I/O lists" stays one name. Empty
		levels are left out.
	*/
	QStringList levels(const QString &name);

	/// A group, or a sub-group of a group, that folios can be picked by.
	/// A group picks the folios of its levels below too: "PlantA" picks
	/// the folios of "PlantA / LocationX".
	struct Choice
	{
		QString group;
		QString subgroup;
		bool has_subgroup = false;  ///< false: every folio of the group
		int count = 0;              ///< how many folios it picks
		int depth = 0;              ///< how many levels above it are listed

		/// The last level of the name, as listed under the one above
		QString name() const;

		/// "Group" or "Group / Sub-group"
		QString text() const;
		bool operator==(const Choice &other) const;
	};

	/// The resolved group and sub-group of a folio.
	struct Place
	{
		QString group;
		QString subgroup;
	};

	Place placeOf(const Diagram *folio);

	/**
		Every group with a name, each followed by its named sub-groups,
		in the order their first folio comes in @p places. Folios with
		no group are not offered: "All folios" picks those.
	*/
	QList<Choice> choices(const QList<Place> &places);
	QList<Choice> choices(const QList<Diagram *> &folios);

	/// Whether a folio at @p place belongs to @p choice.
	bool matches(const Place &place, const Choice &choice);

	/// The folios of @p folios that belong to @p choice, in their order.
	QList<Diagram *> select(const QList<Diagram *> &folios,
				const Choice &choice);
}

#endif // FOLIOGROUPSELECTION_H
