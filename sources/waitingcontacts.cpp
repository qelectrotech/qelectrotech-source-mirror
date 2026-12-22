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
#include "waitingcontacts.h"

#include "devicebyid.h"
#include "devicetype/devicetypelink.h"
#include "diagram.h"
#include "properties/elementdata.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/masterelement.h"
#include "qetproject.h"
#include "undocommand/linkelementcommand.h"

#include <QApplication>
#include <QLineEdit>
#include <QPointer>
#include <QSet>
#include <QSqlQuery>
#include <QTimer>
#include <QUndoStack>

#include <algorithm>

WaitingContacts::WaitingContacts(QETProject *project) :
	QObject(project),
	m_project(project),
	m_stack(project->undoStack())
{
	connect(m_stack, &QUndoStack::indexChanged, this, &WaitingContacts::stackMoved);
	readDevices();
}

WaitingContacts::~WaitingContacts()
{
	for (const Links &links : std::as_const(m_links)) qDeleteAll(links.made);
}

void WaitingContacts::readDevices()
{
	m_labels.clear();
	m_ids.clear();
	m_placed.clear();
	m_moved.clear();
	m_known = false;
		//With no contact waiting there is nothing to compare: they are read
		//after the step which makes one wait
	if (!m_project->contactsFollowId()) return;
	QHash<QUuid, DeviceById::Label> labels;
	const QHash<QUuid, QString> waiting = waitingContacts(&labels);
	if (!waiting.isEmpty()) readDevices(waiting, labels);
}

/**
	@brief WaitingContacts::readDevices
	Read the devices anew, their @p labels, for the contacts @p waiting. This is done after
	each step while a contact waits: the full ID, slow to work out, is read
	only where one waits for a label with its place, and on built folios
	(one not built changes with its label only).
	@return those whose ID is not the one read before, which a contact may
	wait for
*/
QSet<QUuid> WaitingContacts::readDevices(const QHash<QUuid, QString> &waiting,
										 const QHash<QUuid, DeviceById::Label> &labels)
{
	const QHash<QUuid, QString> labels_before = m_labels, ids_before = m_ids;
	m_labels.clear();
	m_ids.clear();
	m_known = true;
	const QStringList all_ids = waiting.values();
	const QSet<QString> ids(all_ids.begin(), all_ids.end());
	QHash<QUuid, QSet<QUuid>> placed;
	QSet<QUuid> fresh;
	for (auto it = labels.cbegin() ; it != labels.cend() ; ++it) {
		m_labels.insert(it.key(), it.value().label);
		for (const QString &id : ids) {
			if (!DeviceById::endsWithLabel(id, it.value().label)) continue;
			if (labels_before.value(it.key()) != it.value().label) fresh << it.key();
			if (id.startsWith(QLatin1Char('=')) || id.startsWith(QLatin1Char('+')))
				placed[it.value().folio] << it.key();
		}
	}
	if (placed.isEmpty()) return fresh;
	for (Diagram *folio : m_project->folios()) {
		if (!folio->isLoaded() || !placed.contains(folio->uuid())) continue;
		const QSet<QUuid> wanted = placed.value(folio->uuid());
		for (Element *element : folio->elements()) {
			if (!wanted.contains(element->uuid())) continue;
			const QString id = DeviceById::idOf(element);
			m_ids.insert(element->uuid(), id);
			if (ids_before.contains(element->uuid()) && ids_before.value(element->uuid()) != id)
				fresh << element->uuid();
		}
	}
	return fresh;
}

/**
	@brief WaitingContacts::stackMoved
	The undo stack is at @p index: after a new step, or after steps undone
	or redone, several at once when the user picks one in the undo list
*/
void WaitingContacts::stackMoved(int index)
{
	if (m_following) return;
	const int from = m_index;
	const bool redone = index > from && index <= m_stack->count()
			&& m_undone.contains(m_stack->command(index - 1));
	const bool undone = index < from;
	forgetGoneSteps();
	if ((undone && from <= m_stack->count()) || redone) followSteps(from, index);
	m_index = index;
	m_undone.clear();
	for (int i = index ; i < m_stack->count() ; ++i) m_undone << m_stack->command(i);

	if (!m_project->contactsFollowId()) return;
		//What undo and redo give back was linked, or not, when it was done
	if (undone || redone || !m_stack->count()) {
		disconnect(m_typing);
		readDevices();
	} else if (!waitForTyping()) {
		linkContacts();
	} else if (!m_known) {
			//The first contact waiting: the devices as they are now. The
			//field may be gone without a word, with the window it is in
		readDevices();
	}
}

/**
	@brief WaitingContacts::forgetGoneSteps
	The links of the steps which are not in the stack any more
*/
void WaitingContacts::forgetGoneSteps()
{
	if (m_links.isEmpty()) return;
	QSet<const QUndoCommand *> steps;
	for (int i = 0 ; i < m_stack->count() ; ++i) steps << m_stack->command(i);
	for (int i = int(m_links.size()) - 1 ; i >= 0 ; --i) {
		if (steps.contains(m_links.at(i).step)) continue;
		qDeleteAll(m_links.at(i).made);
		m_links.removeAt(i);
	}
}

/**
	@brief WaitingContacts::followSteps
	Undo and redo the links made by the steps from @p from to @p to, which
	the stack has just undone or redone. The links of a step come after it,
	and what other steps do with those contacts depends on them: when there
	are any, the steps are gone through again one by one, each with its links
*/
void WaitingContacts::followSteps(int from, int to)
{
	bool any = false;
	for (int i = std::min(from, to) ; i < std::max(from, to) && !any ; ++i)
		for (const Links &links : std::as_const(m_links))
			any |= links.step == m_stack->command(i);
	if (!any) return;

	m_following = true;
	if (to < from) {
		for (int i = to ; i < from ; ++i) {
			m_stack->redo();
			redoLinks(i);
		}
		for (int i = from - 1 ; i >= to ; --i) {
			undoLinks(i);
			m_stack->undo();
		}
	} else if (to == from + 1) {
		redoLinks(from);
	} else {
		for (int i = to - 1 ; i >= from ; --i) m_stack->undo();
		for (int i = from ; i < to ; ++i) {
			m_stack->redo();
			redoLinks(i);
		}
	}
	m_following = false;
}

void WaitingContacts::undoLinks(int place)
{
	for (const Links &links : std::as_const(m_links))
		if (links.step == m_stack->command(place))
			for (auto it = links.made.crbegin() ; it != links.made.crend() ; ++it) (*it)->undo();
}

void WaitingContacts::redoLinks(int place)
{
	for (const Links &links : std::as_const(m_links))
		if (links.step == m_stack->command(place))
			for (LinkElementCommand *link : links.made) link->redo();
}

/**
	@brief WaitingContacts::waitForTyping
	A label typed in the properties panel is a step at each key: K1 on the
	way to K12 is no ID yet
	@return whether a field is being typed in; the contacts are then linked
	when it is entered or left
*/
bool WaitingContacts::waitForTyping()
{
	disconnect(m_typing);
	auto *field = qobject_cast<QLineEdit *>(QApplication::focusWidget());
	if (!field || !field->isModified()) return false;
	m_typing = connect(field, &QLineEdit::editingFinished, this, [this]() {
		disconnect(m_typing);
		if (m_project->contactsFollowId() && m_index > 0) linkContacts();
	});
	return true;
}

/**
	@brief WaitingContacts::linkContacts
	Link the contacts waiting for an ID that a device has since the last
	step, and has alone; or whose own place gives them such an ID since
*/
void WaitingContacts::linkContacts()
{
	QHash<QUuid, DeviceById::Label> labels;
	const QHash<QUuid, QString> waiting = waitingContacts(&labels);
	if (waiting.isEmpty() || !m_known) {
		readDevices();
		return;
	}
	const QSet<QUuid> changed = readDevices(waiting, labels);
	const QSet<QUuid> moved = m_moved;
	if (changed.isEmpty() && moved.isEmpty()) return;
	const QList<DeviceById::Device> devices = DeviceById::devices(m_project);
	QList<DeviceById::Device> fresh;
	for (const DeviceById::Device &device : devices)
		if (changed.contains(device.uuid)) fresh << device;

	QList<LinkElementCommand *> made;
	QList<QPointer<Element>> typed_parts;
	QList<QUuid> contacts = waiting.keys();
	std::sort(contacts.begin(), contacts.end());
	for (const QUuid &uuid : std::as_const(contacts)) {
		const QString id = waiting.value(uuid);
		if (!moved.contains(uuid) && DeviceById::find(fresh, id).isEmpty()) continue;
		const QList<DeviceById::Device> found = DeviceById::find(devices, id);
		if (found.size() != 1) continue;
		Element *contact = m_project->buildSymbol(uuid);
		Element *master = m_project->buildSymbol(found.first().uuid);
		if (!contact || !master || DeviceById::waitingId(contact) != id
			|| !LinkElementCommand::isLinkable(contact, master)) continue;
		const bool limited = DeviceTypeLink::limits(master);
		const auto *device = qobject_cast<MasterElement *>(master);
		if (limited ? DeviceTypeLink::refuses(master, contact) : device && device->isFull()) continue;
		if (!master->elementData().m_slave_contact_groups.isEmpty()) continue;
		auto *link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setQuiet(true);
		link->redo();
		made << link;
		if (limited) typed_parts << contact;
	}
	if (made.isEmpty()) return;

	const QUndoCommand *step = m_stack->command(m_index - 1);
	auto same = std::find_if(m_links.begin(), m_links.end(),
							 [step](const Links &links) {return links.step == step;});
	if (same != m_links.end()) same->made << made;
	else m_links << Links{step, made};

		//The terminals of its device type are a step of their own, after
		//this one, as when it is linked by hand
	if (!typed_parts.isEmpty())
		QTimer::singleShot(0, this, [typed_parts]() {
			for (const QPointer<Element> &contact : typed_parts)
				if (contact && !contact->linkedElements().isEmpty())
					DeviceTypeLink::takeNextFreePart(contact);
		});
}

/**
	@brief WaitingContacts::waitingContacts
	@param labels : gets the labels of the devices, when a contact waits
	@return the ID each contact waits for by the contact's uuid, on folios
	built or not. The place of one waiting at its own is slow to work out:
	it is added only where a device has the label.
*/
QHash<QUuid, QString> WaitingContacts::waitingContacts(QHash<QUuid, DeviceById::Label> *labels)
{
	QHash<QUuid, QString> waiting;
	QHash<QUuid, QUuid> at_own_place;
		//The kind of a contact placed since the project was opened is not
		//in the database: linkContacts() asks the contact itself
	QSqlQuery query = m_project->dataBase()->newQuery(QStringLiteral(
		"SELECT e.uuid, ei.label, e.diagram_uuid FROM element_info ei JOIN element e ON e.uuid = ei.element_uuid "
		"WHERE COALESCE(TRIM(ei.label), '') NOT IN ('', '_') AND e.type = 'slave' AND COALESCE(e.sub_type, '') <> '%1' "
		"AND e.uuid NOT IN (SELECT element_uuid FROM link UNION SELECT linked_uuid FROM link)")
			.arg(ElementData::slaveTypeToString(ElementData::PLCSlave)));
	while (query.next()) {
		const QUuid uuid(query.value(0).toString());
		waiting.insert(uuid, query.value(1).toString().trimmed());
		if (DeviceById::keptAtOwnPlace(m_project->dataBase()->elementInformation(uuid)))
			at_own_place.insert(uuid, QUuid(query.value(2).toString()));
	}
	const QHash<QUuid, QPair<QString, QString>> placed_before = m_placed;
	m_placed.clear();
	m_moved.clear();
	if (waiting.isEmpty()) return waiting;
	*labels = DeviceById::labels(m_project);
	if (at_own_place.isEmpty()) return waiting;

	const auto folded = [](const QString &label) {
		return (label.startsWith(QLatin1Char('-')) ? label : QLatin1Char('-') + label).toCaseFolded();
	};
	QSet<QString> known;
	for (const DeviceById::Label &label : std::as_const(*labels)) known << folded(label.label);
	at_own_place.removeIf([&](QHash<QUuid, QUuid>::iterator it) {
			//A1-K1 may be K1 in the box -A1
		const QString label = folded(waiting.value(it.key()));
		for (int at = 0 ; at >= 0 ; at = int(label.indexOf(QLatin1Char('-'), at + 1)))
			if (known.contains(label.mid(at))) return false;
		return true;
	});
	const QHash<QUuid, QString> ids = idsAtOwnPlace(at_own_place);
	for (auto it = ids.cbegin() ; it != ids.cend() ; ++it) {
		const QString label = waiting.value(it.key());
		m_placed.insert(it.key(), {label, it.value()});
		const auto before = placed_before.constFind(it.key());
		if (before != placed_before.cend() && before->first == label && before->second != it.value())
			m_moved << it.key();
		waiting.insert(it.key(), it.value());
	}
	return waiting;
}

/**
	@brief WaitingContacts::idsAtOwnPlace
	@param contacts : contacts waiting at their own place, with their folio
	@return their full ID; no folio is built for it
*/
QHash<QUuid, QString> WaitingContacts::idsAtOwnPlace(const QHash<QUuid, QUuid> &contacts) const
{
	QHash<QUuid, QString> ids;
	if (contacts.isEmpty()) return ids;
	const QList<QUuid> on = contacts.values();
	const QSet<QUuid> folios(on.begin(), on.end());
	for (Diagram *folio : m_project->folios()) {
		if (!folios.contains(folio->uuid())) continue;
		const QList<Element *> elements = folio->isLoaded() ? folio->elements() : folio->partialElements().values();
		for (Element *element : elements)
			if (contacts.contains(element->uuid()))
				ids.insert(element->uuid(), DeviceById::waitingId(element));
	}
	QStringList stored;
	for (auto it = contacts.cbegin() ; it != contacts.cend() ; ++it)
		if (!ids.contains(it.key())) stored << QLatin1Char('\'') + it.key().toString() + QLatin1Char('\'');
	if (stored.isEmpty()) return ids;
	QSqlQuery query = m_project->dataBase()->newQuery(QStringLiteral(
		"SELECT device_uuid, structure_id FROM qet_devices WHERE device_uuid IN (%1)").arg(stored.join(QLatin1Char(','))));
	while (query.next())
		ids.insert(QUuid(query.value(0).toString()), query.value(1).toString());
	return ids;
}
