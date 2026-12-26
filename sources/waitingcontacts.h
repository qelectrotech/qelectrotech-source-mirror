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
#ifndef WAITINGCONTACTS_H
#define WAITINGCONTACTS_H

#include "devicebyid.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QUuid>

class LinkElementCommand;
class QETProject;
class QLineEdit;
class QUndoCommand;
class QUndoStack;

/**
	@brief The WaitingContacts class
	Links the contacts of a project which wait for a device
	(DeviceById::waitingId()) when a device gets the ID they wait for,
	in a project where they may (QETProject::contactsFollowId()).

	A device gets its ID in many ways: placed, labelled, numbered, pasted,
	its folio or its structure box given a location... and a contact waiting
	at its own place waits for another one when that changes. So the devices are
	compared after each step of the undo stack, not in each command. What
	a step makes link is undone and redone with it: these links are kept
	here beside the step, they are no step of their own.

	A contact is linked only when one device has the ID, and only as the
	list would without a question: not to a device with all its contacts,
	nor to one whose contact groups are to be chosen from. It then goes on
	waiting, and its Device ID field asks.
*/
class WaitingContacts : public QObject
{
	Q_OBJECT

	public:
		explicit WaitingContacts(QETProject *project);
		~WaitingContacts() override;

			/// Read which devices there are: those which are there already do
			/// not link the contacts which wait, the next ones do
		void readDevices();

	signals:
			/// Contacts were linked after the step which gave the device its
			/// ID, once the field typed in was left: the project may have
			/// been saved between the two
		void linkedAfterStep();

	private:
			/// The links a step made
		struct Links
		{
			const QUndoCommand *step = nullptr;
			QList<LinkElementCommand *> made;
		};

		void stackMoved(int index);
		void forgetGoneSteps();
		void followSteps(int from, int to);
		void undoLinks(int place);
		void redoLinks(int place);
		bool eventFilter(QObject *watched, QEvent *event) override;
		bool waitForTyping();
		void stopTyping();
		void typed();
		bool linkContacts();
			/// The ID a contact waits for, and whether it says the place too
			/// (DeviceById::keptWithPlace())
		struct Wait
		{
			QString id;
			bool with_place = false;
		};
		using Waits = QHash<QUuid, Wait>;
		QSet<QUuid> readDevices(const Waits &waiting,
								const QHash<QUuid, DeviceById::Label> &labels);
		Waits storedWaits(QHash<QUuid, QUuid> *at_own_place = nullptr) const;
		bool anotherWaits() const;
		Waits waitingContacts(QHash<QUuid, DeviceById::Label> *labels);
		QHash<QUuid, QString> idsAtOwnPlace(const QHash<QUuid, QUuid> &contacts) const;

	private:
		QETProject *m_project;
		QUndoStack *m_stack;
		QList<Links> m_links;
			/// The steps undone, which may be redone
		QList<const QUndoCommand *> m_undone;
		int m_index = 0;
		bool m_following = false;
			/// The labels of the devices, when m_known, and the full ID of
			/// those a contact waits for by its label with a place
		QHash<QUuid, QString> m_labels, m_ids;
		bool m_known = false;
			/// The label and the full ID of the contacts waiting at their own
			/// place (DeviceById::KeptId) for a label some device has
		QHash<QUuid, QPair<QString, QString>> m_placed;
			/// Those of them which are at another place since the last step
		QSet<QUuid> m_moved;
			/// The IDs waited for when the devices were read, as they are kept
		QHash<QUuid, QString> m_awaited;
			/// A field being typed in: what it gives is looked at once it is
			/// entered, left or gone
		QPointer<QLineEdit> m_field;
		QList<QMetaObject::Connection> m_typing;
};

#endif // WAITINGCONTACTS_H
