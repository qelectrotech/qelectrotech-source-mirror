// SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef TABLEVARIABLES_H
#define TABLEVARIABLES_H

#include <QHash>
#include <QString>
#include <QStringList>

class QListWidgetItem;

/**
	@brief The TitleVariablesSource interface
	What a content widget of the "Add a table" dialog does for its
	sheet title field: name the variable of every information it
	holds, behind the name in its list. Only that dialog asks for it:
	the same widgets pick the columns of a CSV export and of the
	properties of a table already on a sheet, where a sheet title
	variable means nothing and would only be in the way.
*/
class TitleVariablesSource
{
	public:
		virtual ~TitleVariablesSource() = default;

			/// Write the variable of every information this widget
			/// holds behind its name
		virtual void showTitleVariables() = 0;
};

/**
	@brief The TableVariables namespace
	What the "Sheet title" field of the "Add a table" dialog takes: one
	variable per information the list beside it knows, so a title typed
	as "IO list %{label}" reads "IO list A01" on the sheet whose first
	row names that device, and "IO list A02" on the sheet after it.
	A variable is never translated: %{label} reads the same in every
	language, the way it does in a symbol's text. Only the words
	around it are.
*/
namespace TableVariables
{
	/// @return the variable reading the information @a key, written
	/// %{key}
	QString name(const QString &key);

	/// Append "  (%{key})" to @a item, so that a list of the
	/// informations a table can show says which variable reads which
	/// one
	void annotate(QListWidgetItem *item, const QString &key);

	/// @return @a entry with the variable annotate() wrote behind it
	/// taken off: the name of the information on its own, or the entry
	/// as it stands when it carries no variable
	QString nameOf(const QString &entry);

	/// @return the line naming every variable of @a keys, for a list
	/// whose dialog has no list of informations to annotate. Empty
	/// when there is no variable to name
	QString line(const QStringList &keys);

	/// @return the keys written as %{key} in @p title, in the order
	/// they appear and without a key twice
	QStringList keysIn(const QString &title);

	/// @return @p title with every variable it names replaced by what
	/// @p values holds for it -- matched without regard to case, so
	/// that %{plc} and %{PLC} read the same -- and every variable
	/// nothing holds left as it was typed
	QString resolve(const QString &title, const QHash<QString, QString> &values);
}

#endif // TABLEVARIABLES_H
