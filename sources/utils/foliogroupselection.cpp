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
#include "utils/foliogroupselection.h"

#include "diagram.h"

namespace FolioGroupSelection
{

QString Choice::text() const
{
	return has_subgroup
		? QStringLiteral("%1 / %2").arg(group, subgroup)
		: group;
}

bool Choice::operator==(const Choice &other) const
{
	return group == other.group
		&& has_subgroup == other.has_subgroup
		&& (!has_subgroup || subgroup == other.subgroup);
}

Place placeOf(const Diagram *folio)
{
		//The rule of TitleBlockProperties::resolvedFolioGroup() and
		//resolvedFolioSubgroup(), read field by field
	const BorderTitleBlock &tb = folio -> border_and_titleblock;
	const QString group = tb.folioGroup();
	const QString subgroup = tb.folioSubgroup();
	return {group.isEmpty() ? tb.plant() : group,
		subgroup.isEmpty() ? tb.locmach() : subgroup};
}

QList<Choice> choices(const QList<Place> &places)
{
	QList<Choice> groups;
	QList<QList<Choice>> subgroups;  // per entry of groups
	for (const Place &place : places) {
		if (place.group.isEmpty())
			continue;
		int g = 0;
		while (g < groups.size() && groups.at(g).group != place.group)
			++ g;
		if (g == groups.size()) {
			groups << Choice{place.group, QString(), false, 0};
			subgroups << QList<Choice>();
		}
		++ groups[g].count;
		if (place.subgroup.isEmpty())
			continue;
		QList<Choice> &subs = subgroups[g];
		int s = 0;
		while (s < subs.size() && subs.at(s).subgroup != place.subgroup)
			++ s;
		if (s == subs.size())
			subs << Choice{place.group, place.subgroup, true, 0};
		++ subs[s].count;
	}

	QList<Choice> list;
	for (int g = 0 ; g < groups.size() ; ++ g) {
		list << groups.at(g);
			// one sub-group holding the whole group picks nothing more
		const QList<Choice> &subs = subgroups.at(g);
		if (subs.size() == 1 && subs.first().count == groups.at(g).count)
			continue;
		list << subs;
	}
	return list;
}

QList<Choice> choices(const QList<Diagram *> &folios)
{
	QList<Place> places;
	places.reserve(folios.size());
	for (const Diagram *folio : folios)
		places << placeOf(folio);
	return choices(places);
}

bool matches(const Place &place, const Choice &choice)
{
	if (place.group != choice.group)
		return false;
	return !choice.has_subgroup || place.subgroup == choice.subgroup;
}

QList<Diagram *> select(const QList<Diagram *> &folios, const Choice &choice)
{
	QList<Diagram *> picked;
	for (Diagram *folio : folios)
		if (matches(placeOf(folio), choice))
			picked << folio;
	return picked;
}

}
