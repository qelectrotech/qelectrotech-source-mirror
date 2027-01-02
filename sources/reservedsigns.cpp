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
#include "reservedsigns.h"

#include "utils/qetsettings.h"

#include <QMessageBox>

QString ReservedSigns::in(const QString &id, bool terminal)
{
	QString text = id.trimmed();
	if (text.startsWith(QLatin1Char('-'))) text.remove(0, 1);
	if (terminal) {
		const int colon = text.lastIndexOf(QLatin1Char(':'));
		if (colon > 0) text.remove(colon, 1);
	}
	static const QString signs = QStringLiteral("#=+-^/:~.@");
	for (const QChar sign : std::as_const(text))
		if (sign.isSpace() || signs.contains(sign)) return sign;
	return QString();
}

QString ReservedSigns::refusal(const QString &id, bool terminal)
{
	if (!QetSettings::refuseReservedSigns()) return QString();
	const QString sign = in(id, terminal);
	if (sign.isEmpty()) return QString();
	if (sign.at(0).isSpace())
		//: %1 is the label typed for a device
		return tr("The label %1 holds a space. An ID may not hold a space or "
				  "one of # = + - ^ / : ~ . @").arg(id.trimmed());
	//: %1 is the label typed for a device, %2 the sign in it
	return tr("The label %1 holds the sign %2. An ID may not hold a space or "
			  "one of # = + - ^ / : ~ . @").arg(id.trimmed(), sign);
}

bool ReservedSigns::accepts(const QString &id, bool terminal, QWidget *parent)
{
	const QString why = refusal(id, terminal);
	if (why.isEmpty()) return true;
	QMessageBox::warning(parent, parent ? parent->windowTitle() : QString(), why);
	return false;
}
