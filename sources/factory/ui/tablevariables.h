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
#include <QVector>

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
	/// One variable a sheet title takes: the name of the information
	/// it reads, as the table shows it, and the variable itself
	struct Variable
	{
		QString name;
		QString key;
	};

	/// @return the variable reading the information @a key, written
	/// %{key}
	QString name(const QString &key);

	/// @return the keys written as %{key} in @p title, in the order
	/// they appear and without a key twice
	QStringList keysIn(const QString &title);

	/// @return @p title with every variable it names replaced by what
	/// @p values holds for it -- matched without regard to case, so
	/// that %{plc} and %{PLC} read the same -- and every variable
	/// nothing holds left as it was typed
	QString resolve(const QString &title, const QHash<QString, QString> &values);
}

/**
	@brief The TitleVariablesSource interface
	What a content widget of the "Add a table" dialog hands to its
	sheet title field: the variables of every information it holds, so
	that the field offers them beside it instead of making a person
	write them from a list on another tab. Only that dialog asks: the
	same widgets pick the columns of a CSV export and of the
	properties of a table already on a sheet, where a sheet title
	variable means nothing.
*/
class TitleVariablesSource
{
	public:
		virtual ~TitleVariablesSource() = default;

			/// @return every information this widget holds, in the
			/// order it offers them: the name the table shows for it
			/// and the variable reading it
		virtual QVector<TableVariables::Variable> titleVariables() const = 0;
};

#endif // TABLEVARIABLES_H
