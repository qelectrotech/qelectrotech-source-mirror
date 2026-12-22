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
#ifndef DEVICEBYID_H
#define DEVICEBYID_H

#include <QList>
#include <QString>
#include <QUuid>

class Element;

/**
	@brief The DeviceById namespace
	Finds the device a contact belongs to by its ID as it is typed: its
	label alone (K1 or -K1), or with its place (+CP1-K1, =F1+CP1-K1).

	The devices are the masters a contact may be linked to: PLC cards are
	left out, a PLC channel is linked to one of their points. Those on
	folios not built yet (lazy folios) are read from the project database:
	nothing is built.
*/
namespace DeviceById
{
	struct Device
	{
		QUuid uuid;           ///< its master, @sa QETProject::buildSymbol()
		QString label;        ///< as the folio shows it
		QString id;           ///< =plant+location-label
		int folio = 0;        ///< the number of its folio, from 1
		QString position;     ///< its row and column there
		bool same_place = false; ///< in the plant and location of the contact
	};

		/// The full ID of @p master, a master on a built folio
	QString idOf(Element *master);
		/// Every device with a label @p contact may be linked to: those of
		/// its own place first, then by folio
	QList<Device> devicesFor(Element *contact);
		/// Whether @p typed is an ID of @p device
	bool matches(const Device &device, const QString &typed, Qt::CaseSensitivity sensitivity);
		/// Those of @p devices with the ID @p typed, letter case as the
		/// check for duplicate labels takes it. More than one when the ID
		/// does not say which: it is up to the user, never guessed.
	QList<Device> find(const QList<Device> &devices, const QString &typed);
}

#endif // DEVICEBYID_H
