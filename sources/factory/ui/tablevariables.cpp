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
#include "tablevariables.h"

#include <QCoreApplication>
#include <QListWidgetItem>
#include <QRegularExpression>

/**
	@brief TableVariables::name
	@param key the information a list holds, as its column is named in
	the project database
	@return the variable reading that information, e.g. %{address}
*/
QString TableVariables::name(const QString &key)
{
	return QStringLiteral("%{%1}").arg(key);
}

/**
	@brief TableVariables::annotate
	Write the variable of @a key behind what @a item already shows, so
	that the list of the informations a table can take says which
	variable reads which one. The parentheses and the variable are not
	translated: they are what a person types in the sheet title field.
	@param item the entry of @a key in the list of informations
	@param key the information that entry stands for
*/
void TableVariables::annotate(QListWidgetItem *item, const QString &key)
{
	if (!item) {
		return;
	}
		//Once written, written once: a dialog which asks again does
		//not write the variable twice behind the same name
	if (item->text().contains(QStringLiteral("  (%{"))) {
		return;
	}
	item->setText(item->text() + QStringLiteral("  (")
				  + name(key) + QLatin1Char(')'));
}

/**
	@brief TableVariables::nameOf
	@param entry an entry of a list of informations, annotated or not
	@return the name of the information on its own, with the variable
	annotate() wrote behind it taken off, or the entry as it stands
	when it carries no variable
*/
QString TableVariables::nameOf(const QString &entry)
{
	const qsizetype at = entry.lastIndexOf(QStringLiteral("  (%{"));
	return at < 0 ? entry : entry.left(at);
}

/**
	@brief TableVariables::line
	@param keys the informations a list holds
	@return one line naming the variable of each of them, for a list
	whose dialog shows a text rather than a list to annotate. Empty
	when there is no variable to name
*/
QString TableVariables::line(const QStringList &keys)
{
	if (keys.isEmpty()) {
		return QString();
	}
	QStringList names;
	for (const QString &key : keys) {
		names << name(key);
	}
	return QCoreApplication::translate(
				"TableVariables", "Available in the sheet title: %1")
			.arg(names.join(QStringLiteral(", ")));
}

/**
	@brief TableVariables::keysIn
	@param title a sheet title as it was typed
	@return the keys written %{key} in @p title, in the order they
	appear and without a key twice. Text without a variable in it gives
	no key at all
*/
QStringList TableVariables::keysIn(const QString &title)
{
	QStringList keys;
	static const QRegularExpression pattern(
				QStringLiteral("%\\{([A-Za-z0-9_]+)\\}"));
	auto matches = pattern.globalMatch(title);
	while (matches.hasNext()) {
		const QString key = matches.next().captured(1);
		if (!keys.contains(key)) {
			keys << key;
		}
	}
	return keys;
}

/**
	@brief TableVariables::resolve
	@param title a sheet title as it was typed
	@param values what each variable reads, by key
	@return @p title with every variable it names replaced by what
	@p values holds for it, and every variable nothing holds left as it
	was typed -- an information the list has none of is no reason to
	lose the rest of the title. A variable is matched without regard to
	case, so that %{plc} and %{PLC} read the same, and one pass is made
	over the title: a value which happens to look like a variable is a
	value, not a variable of its own.
*/
QString TableVariables::resolve(const QString &title, const QHash<QString, QString> &values)
{
	const QStringList keys = keysIn(title);
	if (keys.isEmpty()) {
		return title;
	}
	QStringList patterns;
	for (const QString &key : keys) {
		patterns << QRegularExpression::escape(name(key));
	}
	const QRegularExpression pattern(patterns.join(QLatin1Char('|')),
									 QRegularExpression::CaseInsensitiveOption);

	QString result;
	qsizetype last = 0;
	auto matches = pattern.globalMatch(title);
	while (matches.hasNext()) {
		const auto match = matches.next();
		result += title.mid(last, match.capturedStart() - last);
		const QString token = match.captured(0);
			//The key as %{key} was written, braces taken off
		const QString key = token.mid(2, token.size() - 3);
		QString value;
		bool answered = false;
		for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
			if (it.key().compare(key, Qt::CaseInsensitive) == 0) {
				value = it.value();
				answered = true;
				break;
			}
		}
		result += answered ? value : token;
		last = match.capturedEnd();
	}
	result += title.mid(last);
	return result;
}
