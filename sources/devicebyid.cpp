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
#include "devicebyid.h"

#include "diagram.h"
#include "diagramposition.h"
#include "duplicatelabels.h"
#include "properties/elementdata.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetproject.h"
#include "utils/qetsettings.h"

#include <QHash>
#include <QSqlQuery>

#include <algorithm>

namespace DeviceById
{
	namespace
	{
			/// The information KeptId::own_place is saved as, only when set
		const QString OwnPlaceKey = QStringLiteral("waits_at_own_place");

			/// The information KeptId::full_id is saved as, only when set
		const QString FullIdKey = QStringLiteral("waits_for_full_id");
			/// The information KeptId::waits is saved as, only when set
		const QString WaitsKey = QStringLiteral("waits_for_device");

			/// @p label with its sign: K1 and -K1 are one ID
		QString withSign(const QString &label)
		{
			return label.startsWith(QLatin1Char('-')) ? label : QLatin1Char('-') + label;
		}

			/// Where in the full ID @p id an ID with a place may begin: at
			/// its plant or its location, with or without the == or ++
			/// level above it
		QList<int> beginnings(const QString &id)
		{
			QList<int> found;
			for (const QChar sign : {QLatin1Char('='), QLatin1Char('+')}) {
				const int at = int(id.indexOf(sign));
				if (at < 0) continue;
				found << at;
				if (id.mid(at + 1, 1) == QString(sign)) {
					const int next = int(id.indexOf(sign, at + 2));
					if (next > 0) found << next;
				}
			}
			return found;
		}

			/// The full ID of the label @p label at the place of @p element
		QString idAtPlaceOf(Element *element, const QString &label)
		{
			if (label.isEmpty()) return QString();
			QString place = DuplicateLabels::place(element);
			const QString name = withSign(label);
				//The levels of its boxes are not repeated when the label has
				//them, as in AssignVariables::buildStructureId()
			for (int at = int(place.indexOf(QLatin1Char('-'))) ; at >= 0 ;
				 at = int(place.indexOf(QLatin1Char('-'), at + 1))) {
				const QString end = place.mid(at);
				if (name != end && !name.startsWith(end + QLatin1Char('-'))) continue;
					//Asked only then: it looks through the boxes of the folio
				if (StructureBoxItem::referencePlace(element).product == end) place.truncate(at);
				break;
			}
			return place + name;
		}

			/// The devices the project database has on the folios @p folios,
			/// their number by their uuid
		QList<Device> stored(QETProject *project, const QHash<QString, int> &folios)
		{
			QList<Device> devices;
			const QString plc = ElementData::masterTypeToString(ElementData::PLC);
			QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
				"SELECT device_uuid, folio_uuid, label, structure_id, position, sub_kind "
				"FROM qet_devices WHERE kind = 'master' AND COALESCE(label, '') <> ''"));
			while (query.next()) {
				const int number = folios.value(query.value(1).toString());
				if (!number || query.value(5).toString() == plc) continue;
				Device device;
				device.uuid = QUuid(query.value(0).toString());
				device.label = query.value(2).toString();
				device.id = query.value(3).toString();
				device.folio = number;
				device.position = query.value(4).toString();
				devices << device;
			}
			return devices;
		}
	}

	QString idOf(Element *master)
	{
		return idAtPlaceOf(master, DuplicateLabels::displayedLabel(master).trimmed());
	}

	QList<Device> devicesFor(Element *contact, const QString &id)
	{
		QList<Device> devices;
		Diagram *own_folio = contact ? contact->diagram() : nullptr;
		QETProject *project = own_folio ? own_folio->project() : nullptr;
		if (!project) return devices;

		const QString own_place = DuplicateLabels::place(contact);
		const auto wanted = [&id](const QString &label) {
			return !label.isEmpty() && (id.isEmpty() || endsWithLabel(id, label));
		};
		const auto add = [&](Device device) {
			device.label = DuplicateLabels::identifier(device.label);
			if (!wanted(device.label)) return;
			device.same_place = device.id.compare(own_place + withSign(device.label),
												  Qt::CaseInsensitive) == 0;
			devices << device;
		};

		QHash<QString, int> unbuilt;
		for (Diagram *folio : project->folios()) {
			const int number = folio->folioIndex() + 1;
			if (!folio->isLoaded()) {
				unbuilt.insert(folio->uuid().toString(), number);
				continue;
			}
			for (Element *element : folio->elements()) {
				if (element->linkType() != Element::Master
					|| element->elementData().m_master_type == ElementData::PLC) continue;
				Device device;
				device.uuid = element->uuid();
				device.label = DuplicateLabels::displayedLabel(element);
				if (!wanted(DuplicateLabels::identifier(device.label))) continue;
				device.id = idOf(element);
				device.folio = number;
				device.position = folio->convertPosition(element->scenePos()).toString();
				add(device);
			}
		}

		if (!unbuilt.isEmpty())
			for (Device &device : stored(project, unbuilt)) add(device);

		std::stable_sort(devices.begin(), devices.end(), [](const Device &a, const Device &b) {
			if (a.same_place != b.same_place) return a.same_place;
			return a.folio < b.folio;
		});
		return devices;
	}

	QList<Device> devices(QETProject *project)
	{
		QHash<QString, int> folios;
		for (Diagram *folio : project->folios())
			folios.insert(folio->uuid().toString(), folio->folioIndex() + 1);
		QList<Device> devices;
		for (Device &device : stored(project, folios)) {
			device.label = DuplicateLabels::identifier(device.label);
			if (!device.label.isEmpty()) devices << device;
		}
		std::stable_sort(devices.begin(), devices.end(), [](const Device &a, const Device &b) {
			return a.folio < b.folio;
		});
		return devices;
	}

	QHash<QUuid, Label> labels(QETProject *project)
	{
		QHash<QUuid, Label> labels;
		QSqlQuery query = project->dataBase()->newQuery(QStringLiteral(
			"SELECT e.uuid, ei.label, e.diagram_uuid FROM element e "
			"JOIN element_info ei ON ei.element_uuid = e.uuid WHERE e.type = 'master' "
			"AND COALESCE(ei.label, '') <> '' AND COALESCE(e.sub_type, '') <> '%1'")
				.arg(ElementData::masterTypeToString(ElementData::PLC)));
		while (query.next()) {
			const QString label = DuplicateLabels::identifier(query.value(1).toString());
			if (!label.isEmpty())
				labels.insert(QUuid(query.value(0).toString()), {label, QUuid(query.value(2).toString())});
		}
		return labels;
	}

	bool endsWithLabel(const QString &id, const QString &label)
	{
		return withSign(id.trimmed()).endsWith(withSign(label), Qt::CaseInsensitive);
	}

	bool matches(const Device &device, const QString &typed, Qt::CaseSensitivity sensitivity)
	{
		const QString text = typed.trimmed();
		if (text.isEmpty()) return false;
		if (withSign(text).compare(withSign(device.label), sensitivity) == 0) return true;
			//In a box, with no plant or location: -A1-K1
		if (withSign(text).compare(device.id, sensitivity) == 0) return true;
		for (const int at : beginnings(device.id))
			if (text.compare(QStringView(device.id).mid(at), sensitivity) == 0) return true;
		return false;
	}

	QList<Device> find(const QList<Device> &devices, const QString &typed, bool with_place)
	{
		const Qt::CaseSensitivity sensitivity = QetSettings::duplicateLabelsCaseSensitive()
				? Qt::CaseSensitive : Qt::CaseInsensitive;
		const bool no_place = with_place && beginnings(typed.trimmed()).isEmpty();
		const QString whole = withSign(typed.trimmed());
		QList<Device> found;
		for (const Device &device : devices)
			if (no_place ? device.id.compare(whole, sensitivity) == 0
						 : matches(device, typed, sensitivity)) found << device;
		return found;
	}

	bool canWait(const Element *contact)
	{
		return contact && contact->linkType() == Element::Slave
				&& contact->elementData().m_slave_type != ElementData::PLCSlave
				&& !contact->isPairRepresentation()
				&& contact->diagram() && contact->diagram()->project()
				&& contact->diagram()->project()->contactsFollowId();
	}

	bool isKeptId(const DiagramContext &information)
	{
		const QString id = information.value(WaitsKey).toString();
		return !id.isEmpty() && id == information.value(QStringLiteral("label")).toString();
	}

	bool holdsKeptId(const Element *contact)
	{
		return contact->linkType() == Element::Slave
				&& contact->elementData().m_slave_type != ElementData::PLCSlave
				&& (!waitingLabel(contact).isEmpty()
					|| isKeptId(contact->elementInformations()));
	}

	KeptId keptId(const Element *contact)
	{
		const DiagramContext info = contact->elementInformations();
		return {info.value(QStringLiteral("label")).toString(), keptAtOwnPlace(info),
				info.value(FullIdKey).toString() == QLatin1String("true"),
				isKeptId(info)};
	}

	void setKeptId(Element *contact, const KeptId &id)
	{
		if (keptId(contact) == id) return;
		DiagramContext info = contact->elementInformations();
		if (id.label.isEmpty()) info.remove(QStringLiteral("label"));
		else info.addValue(QStringLiteral("label"), id.label);
		if (id.own_place) info.addValue(OwnPlaceKey, QStringLiteral("true"), false);
		else info.remove(OwnPlaceKey);
		if (id.full_id) info.addValue(FullIdKey, QStringLiteral("true"), false);
		else info.remove(FullIdKey);
		if (id.waits) info.addValue(WaitsKey, id.label, false);
		else info.remove(WaitsKey);
		contact->setElementInformations(info);
		if (contact->diagram() && contact->diagram()->project())
			contact->diagram()->project()->dataBase()->elementInfoChanged(contact);
	}

	KeptId toKeep(const Element *contact, const QString &id)
	{
		const QString text = id.trimmed();
		if (text.isEmpty()) return KeptId();
		if (!contact->diagram() || beginnings(text).isEmpty()) return {text, false, false, true};
			//Typed with all of the contact's place, or from its location on
		const QString place = DuplicateLabels::place(const_cast<Element *>(contact));
		for (const int at : beginnings(place)) {
			const QString before = place.mid(at) + QLatin1Char('-');
			if (text.size() > before.size() && text.startsWith(before, Qt::CaseInsensitive))
				return {text.mid(before.size()), true, false, true};
		}
		return {text, false, true, true};
	}

	bool keptAtOwnPlace(const DiagramContext &information)
	{
		return information.value(OwnPlaceKey).toString() == QLatin1String("true");
	}

	bool keptWithPlace(const DiagramContext &information)
	{
		return keptAtOwnPlace(information)
				|| information.value(FullIdKey).toString() == QLatin1String("true");
	}

	QString waitingLabel(const Element *contact)
	{
			//allLinkedElements(): one linked to a device whose folio is away
			//is not free
		if (!canWait(contact) || !contact->allLinkedElements().isEmpty()) return QString();
		return DuplicateLabels::identifier(
					contact->elementInformations().value(QStringLiteral("label")).toString());
	}

	QString waitingId(const Element *contact)
	{
		const QString label = waitingLabel(contact);
		return label.isEmpty() || !keptAtOwnPlace(contact->elementInformations())
				? label : idAtPlaceOf(const_cast<Element *>(contact), label);
	}

	QSet<QUuid> waitingContacts(const QETProject *project)
	{
		QSet<QUuid> waiting;
		if (!project) return waiting;
			//With the option off, those which waited while it was on
		const QString marked = project->contactsFollowId() ? QString() : QStringLiteral(
			"AND EXISTS(SELECT 1 FROM element_information wi WHERE wi.element_uuid = e.uuid "
			"AND wi.name = '%1' AND wi.value = ei.label) ").arg(WaitsKey);
		QSqlQuery query = const_cast<QETProject *>(project)->dataBase()->newQuery(QStringLiteral(
			"SELECT e.uuid FROM element e JOIN element_info ei ON ei.element_uuid = e.uuid "
			"WHERE e.type = 'slave' AND COALESCE(e.sub_type, '') <> '%1' "
			"AND COALESCE(TRIM(ei.label), '') NOT IN ('', '_') "
			"AND e.uuid NOT IN (SELECT element_uuid FROM link "
			"UNION SELECT linked_uuid FROM link) %2")
				.arg(ElementData::slaveTypeToString(ElementData::PLCSlave), marked));
		while (query.next()) waiting << QUuid(query.value(0).toString());
		return waiting;
	}

	void forgetWait(DiagramContext &information)
	{
		information.remove(OwnPlaceKey);
		information.remove(FullIdKey);
		information.remove(WaitsKey);
	}

	void setWaitingId(Element *contact, const QString &id)
	{
		setKeptId(contact, toKeep(contact, id));
	}

	KeptId idToWaitFor(const Element *contact, Element *master)
	{
		const QString label = DuplicateLabels::identifier(DuplicateLabels::displayedLabel(master));
		if (label.isEmpty() || !contact->diagram()) return KeptId();
		const QHash<QUuid, Label> others = labels(contact->diagram()->project());
		for (auto it = others.cbegin() ; it != others.cend() ; ++it)
			if (it.key() != master->uuid()
				&& withSign(it.value().label).compare(withSign(label), Qt::CaseInsensitive) == 0)
			{
				const QString id = idOf(master);
				const KeptId kept = toKeep(contact, id);
				if (kept.own_place || kept.full_id) return kept;
					//It has no place: K1 alone would be any of them
				return {id == withSign(label) ? label : id, false, true, true};
			}
		return toKeep(contact, label);
	}
}
