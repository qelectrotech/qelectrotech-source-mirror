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
#ifndef FOLIOGROUPEDIT_H
#define FOLIOGROUPEDIT_H

#include "titleblockproperties.h"

#include <QList>
#include <QString>

class Diagram;
class QUndoCommand;

/**
	@brief The FolioGroupEdit namespace
	Sets a value once for all the folios of a folio group (issue #730):
	the higher-level function (==), plant (=), higher-level location (++),
	location (+), document kind, group and sub-group.

	The group's value of a field is the one most of its folios have. A
	folio with another value was given it by hand, and keeps it unless the
	user asks otherwise: only the folios that had the group's value get
	the new one.
*/
namespace FolioGroupEdit
{
	enum class Field {
		HigherPlant,
		Plant,
		HigherLocation,
		Location,
		DocumentKind,
		Group,
		Subgroup
	};

	QList<Field> fields();
	QString value(const TitleBlockProperties &tb, Field field);
	void setValue(TitleBlockProperties &tb, Field field, const QString &value);

	/// A field over the folios of a group.
	struct State
	{
		QString value;   ///< the group's value: the one most folios have
		int own = 0;     ///< how many folios have another value
	};
	/**
		The group's value of @p field: the value most of @p folios have;
		on a tie, the one that comes first.
	*/
	State state(const QList<TitleBlockProperties> &folios, Field field);

	/// One change asked for: @p field from @p from to @p to.
	struct Change
	{
		Field field;
		QString from;   ///< the group's value before
		QString to;
	};

	/**
		The title blocks of @p folios once @p changes are made. A folio
		whose value is not @a from keeps it, unless @p change_own.
	*/
	QList<TitleBlockProperties> apply(const QList<TitleBlockProperties> &folios,
					  const QList<Change> &changes,
					  bool change_own);

	/**
		One undo step that makes @p changes to @p folios, or nullptr
		when no folio changes. The caller pushes it on the project's undo
		stack.
	*/
	QUndoCommand *command(const QList<Diagram *> &folios,
			      const QList<Change> &changes, bool change_own);
}

#endif // FOLIOGROUPEDIT_H
