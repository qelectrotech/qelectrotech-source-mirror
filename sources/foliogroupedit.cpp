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
#include "foliogroupedit.h"

#include "diagram.h"

#include <QCoreApplication>
#include <QUndoCommand>

namespace
{
	/**
		@brief One folio's share of a group edit. Unlike
		ChangeTitleBlockCommand it does not show the folio, so a group
		edit, its undo and its redo leave the user on the folio they
		were on.
	*/
	class GroupFolioCommand : public QUndoCommand
	{
		public:
			GroupFolioCommand(Diagram *folio,
					  const TitleBlockProperties &before,
					  const TitleBlockProperties &after,
					  QUndoCommand *parent) :
				QUndoCommand(parent),
				m_folio(folio),
				m_before(before),
				m_after(after)
			{}
			void undo() override { set(m_before); }
			void redo() override { set(m_after); }

		private:
			void set(const TitleBlockProperties &tb)
			{
				m_folio -> border_and_titleblock.importTitleBlock(tb);
				m_folio -> invalidate(
					m_folio -> border_and_titleblock.borderAndTitleBlockRect());
			}
			Diagram *m_folio;
			TitleBlockProperties m_before;
			TitleBlockProperties m_after;
	};
}

namespace FolioGroupEdit
{

QList<Field> fields()
{
	return {Field::HigherPlant, Field::Plant, Field::HigherLocation,
		Field::Location, Field::DocumentKind, Field::Group, Field::Subgroup};
}

QString value(const TitleBlockProperties &tb, Field field)
{
	switch (field) {
		case Field::HigherPlant:    return tb.higher_plant;
		case Field::Plant:          return tb.plant;
		case Field::HigherLocation: return tb.higher_location;
		case Field::Location:       return tb.locmach;
		case Field::DocumentKind:   return tb.document_kind;
		case Field::Group:          return tb.folio_group;
		case Field::Subgroup:       return tb.folio_subgroup;
	}
	return {};
}

void setValue(TitleBlockProperties &tb, Field field, const QString &value)
{
	switch (field) {
		case Field::HigherPlant:    tb.higher_plant = value; break;
		case Field::Plant:          tb.plant = value; break;
		case Field::HigherLocation: tb.higher_location = value; break;
		case Field::Location:       tb.locmach = value; break;
		case Field::DocumentKind:   tb.document_kind = value; break;
		case Field::Group:          tb.folio_group = value; break;
		case Field::Subgroup:       tb.folio_subgroup = value; break;
	}
}

State state(const QList<TitleBlockProperties> &folios, Field field)
{
	QStringList values;  // in order of first folio
	QList<int> counts;
	for (const TitleBlockProperties &tb : folios) {
		const QString v = value(tb, field);
		const int i = values.indexOf(v);
		if (i < 0) {
			values << v;
			counts << 1;
		} else {
			++ counts[i];
		}
	}
	State s;
	int best = 0;
	for (int i = 0 ; i < values.size() ; ++ i) {
		if (counts.at(i) > best) {
			best = counts.at(i);
			s.value = values.at(i);
		}
	}
	s.own = folios.size() - best;
	return s;
}

QList<TitleBlockProperties> apply(const QList<TitleBlockProperties> &folios,
				  const QList<Change> &changes,
				  bool change_own)
{
	QList<TitleBlockProperties> result = folios;
	for (TitleBlockProperties &tb : result) {
		for (const Change &change : changes) {
			if (change_own || value(tb, change.field) == change.from)
				setValue(tb, change.field, change.to);
		}
	}
	return result;
}

QUndoCommand *command(const QList<Diagram *> &folios,
		      const QList<Change> &changes, bool change_own)
{
	QList<TitleBlockProperties> before;
	for (Diagram *folio : folios)
		before << folio -> border_and_titleblock.exportTitleBlock();
	const QList<TitleBlockProperties> after = apply(before, changes, change_own);

	QUndoCommand *parent = nullptr;
	int changed = 0;
	for (int i = 0 ; i < folios.size() ; ++ i) {
			//operator!= is not const
		TitleBlockProperties old_tb = before.at(i);
		if (!(old_tb != after.at(i)))
			continue;
		if (!parent)
			parent = new QUndoCommand();
		new GroupFolioCommand(folios.at(i), before.at(i), after.at(i), parent);
		++ changed;
	}
	if (parent)
		parent -> setText(QCoreApplication::translate(
			"FolioGroupEdit", "change the properties of %n folio(s)",
			"undo caption", changed));
	return parent;
}

}
