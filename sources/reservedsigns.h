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
#ifndef RESERVEDSIGNS_H
#define RESERVEDSIGNS_H

#include <QCoreApplication>
#include <QString>

class QWidget;

/**
	@brief The ReservedSigns class
	The signs an ID typed by the user may not hold, with
	QetSettings::refuseReservedSigns(): = + - / : and others separate the
	plant, the location, the device and its terminals in a full ID, so that
	one of them in K1 itself makes the ID mean something else.
*/
class ReservedSigns
{
	Q_DECLARE_TR_FUNCTIONS(ReservedSigns)

	public:
			/// The first such sign in @p id, empty when there is none. The
			/// - put before an ID is not part of it, nor is the : between
			/// strip and number of a @p terminal, X1:3
		static QString in(const QString &id, bool terminal);
			/// Why @p id is refused, naming the sign; empty when it may be
			/// used, or without the setting
		static QString refusal(const QString &id, bool terminal);
			/// Whether @p id may be used; else @p parent says why not
		static bool accepts(const QString &id, bool terminal, QWidget *parent);
};

#endif // RESERVEDSIGNS_H
