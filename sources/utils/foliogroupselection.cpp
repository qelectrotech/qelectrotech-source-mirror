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

#include <QRegularExpression>

#include <functional>

namespace FolioGroupSelection
{

QStringList levels(const QString &name)
{
	static const QRegularExpression separator(QStringLiteral("\\s+/\\s+"));
	QStringList list;
	for (const QString &level : name.split(separator))
		if (!level.trimmed().isEmpty())
			list << level.trimmed();
	return list;
}

QString Choice::text() const
{
	return has_subgroup
		? QStringLiteral("%1 / %2").arg(group, subgroup)
		: group;
}

QString Choice::name() const
{
	const QStringList l = levels(has_subgroup ? subgroup : group);
	return l.isEmpty() ? QString() : l.last();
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

namespace {

	/// @p prefix is the first levels of @p list
bool startsWith(const QStringList &list, const QStringList &prefix)
{
	if (prefix.size() > list.size())
		return false;
	for (int i = 0 ; i < prefix.size() ; ++ i)
		if (list.at(i) != prefix.at(i))
			return false;
	return true;
}

	/// A node of the tree of groups, then sub-groups
struct Node
{
	Choice choice;
	QList<int> children;  // indexes in the node list, in order of first folio
};

}

QList<Choice> choices(const QList<Place> &places)
{
		//The tree of every group and sub-group prefix, in the order of
		//its first folio; node 0 is the root, which is not offered
	QList<Node> nodes {Node{}};
	auto child = [&nodes](int parent, const Choice &c) {
		for (int n : nodes.at(parent).children)
			if (nodes.at(n).choice == c)
				return n;
		nodes << Node{c, {}};
		nodes[parent].children << int(nodes.size() - 1);
		return int(nodes.size() - 1);
	};
	for (const Place &place : places) {
		const QStringList g = levels(place.group);
		if (g.isEmpty())
			continue;
		int at = 0;
		for (int i = 0 ; i < g.size() ; ++ i) {
			at = child(at, Choice{g.mid(0, i + 1).join(QStringLiteral(" / ")),
					      QString(), false, 0, 0});
			++ nodes[at].choice.count;
		}
		const QString group = g.join(QStringLiteral(" / "));
		const QStringList s = levels(place.subgroup);
		for (int i = 0 ; i < s.size() ; ++ i) {
			at = child(at, Choice{group, s.mid(0, i + 1).join(QStringLiteral(" / ")),
					      true, 0, 0});
			++ nodes[at].choice.count;
		}
	}

		//Depth first. A level holding all the folios of the one above
		//picks nothing more: it is left out, its own levels are not
	QList<Choice> list;
	std::function<void(int, int, int)> walk = [&](int n, int depth, int parent_count) {
		for (int c : nodes.at(n).children) {
			Choice choice = nodes.at(c).choice;
			const bool shown = n == 0 || choice.count != parent_count;
			if (shown) {
				choice.depth = depth;
				list << choice;
			}
			walk(c, shown ? depth + 1 : depth, choice.count);
		}
	};
	walk(0, 0, 0);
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
	const QStringList group = levels(place.group);
	const QStringList want = levels(choice.group);
		//a blank name (" ", "/ ") has no levels: it picks nothing, not all
	if (want.isEmpty())
		return false;
	if (!choice.has_subgroup)
		return !group.isEmpty() && startsWith(group, want);
	const QStringList want_sub = levels(choice.subgroup);
	return !want_sub.isEmpty() && group == want
		&& startsWith(levels(place.subgroup), want_sub);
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
