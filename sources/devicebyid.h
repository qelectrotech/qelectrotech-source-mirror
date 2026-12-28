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

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QUuid>

class DiagramContext;
class Element;
class QETProject;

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
		/// Given an @p id, only those with a label which that ID may end
		/// with (endsWithLabel()): their places are slow to work out
	QList<Device> devicesFor(Element *contact, const QString &id = QString());
		/// Every device of @p project with a label, in the order of the
		/// folios, all read from the project database
	QList<Device> devices(QETProject *project);
		/// The label of each device of @p project and the folio it is on, by
		/// its uuid: much quicker than devices(), which works out the places
	struct Label {QString label; QUuid folio;};
	QHash<QUuid, Label> labels(QETProject *project);
		/// Whether the ID @p id ends with the label @p label: only a device
		/// with such a label may have it
	bool endsWithLabel(const QString &id, const QString &label);
		/// Whether @p typed is an ID of @p device
	bool matches(const Device &device, const QString &typed, Qt::CaseSensitivity sensitivity);
		/// Those of @p devices with the ID @p typed, letter case as the
		/// check for duplicate labels takes it. More than one when the ID
		/// does not say which: it is up to the user, never guessed.
		/// With @p with_place an ID without a place is that of a device
		/// which has none (keptWithPlace()).
	QList<Device> find(const QList<Device> &devices, const QString &typed, bool with_place = false);

		/// Whether @p contact may keep the ID of a device not drawn yet: a
		/// contact of a project with QETProject::contactsFollowId(), not a
		/// PLC channel nor a further drawing of a contact
	bool canWait(const Element *contact);
		/// How a contact keeps the ID it waits for: as its own label, which
		/// nothing else draws. An ID at the place of the contact is kept as
		/// the label alone, K1 for +CP1-K1, so that the drawing and the lists
		/// show it as they show a device; its place is then the contact's,
		/// also when that changes. At another place, or for a device which
		/// has none where others share its label, the label is the full ID.
		/// Marked as waiting, to tell the ID from a label the contact had
		/// for itself, also while the project lets no contact wait.
	struct KeptId
	{
		QString label;
		bool own_place = false;
		bool full_id = false;
		bool waits = false;
		bool operator==(const KeptId &other) const
		{return label == other.label && own_place == other.own_place
				&& full_id == other.full_id && waits == other.waits;}
	};
	KeptId keptId(const Element *contact);
		/// KeptId::waits of a contact with @p information: it is marked with
		/// the ID itself, so that a label given to it later is its own
	bool isKeptId(const DiagramContext &information);
		/// Whether the label of @p contact is the ID of a device it waits
		/// for, or waited for before the option was switched off: no label
		/// in use
	bool holdsKeptId(const Element *contact);
		/// KeptId::own_place of a contact with @p information
	bool keptAtOwnPlace(const DiagramContext &information);
		/// Whether the ID a contact with @p information waits for says the
		/// place too, be it none: K1 is not any K1 then
	bool keptWithPlace(const DiagramContext &information);
		/// No undo step: for the commands
	void setKeptId(Element *contact, const KeptId &id);
		/// How @p contact would keep the ID @p id
	KeptId toKeep(const Element *contact, const QString &id);

		/// The ID @p contact waits for, empty when it is linked or waits for
		/// none: with its place when it waits for a device at its own
	QString waitingId(const Element *contact);
		/// The same as the drawing shows it, without the contact's own place
	QString waitingLabel(const Element *contact);
		/// The contacts of @p project which wait, on folios built or not, as
		/// the project database has them; where they may not, those which
		/// waited before (holdsKeptId())
	QSet<QUuid> waitingContacts(const QETProject *project);
		/// Take out of @p information, of a contact which loses its label,
		/// how it kept the ID
	void forgetWait(DiagramContext &information);
		/// Let @p contact wait for the device of the ID @p id, for none when
		/// it is empty. No undo step: for the commands
	void setWaitingId(Element *contact, const QString &id);
		/// The ID by which @p contact would find @p master again: its label
		/// when that is enough, else its full ID
	KeptId idToWaitFor(const Element *contact, Element *master);
}

#endif // DEVICEBYID_H
