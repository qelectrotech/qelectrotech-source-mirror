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
