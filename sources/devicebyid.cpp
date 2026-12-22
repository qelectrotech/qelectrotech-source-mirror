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
		const QString label = DuplicateLabels::displayedLabel(master).trimmed();
		if (label.isEmpty()) return QString();
		QString place = DuplicateLabels::place(master);
		const QString name = withSign(label);
			//The levels of its boxes are not repeated when the label has
			//them, as in AssignVariables::buildStructureId()
		for (int at = int(place.indexOf(QLatin1Char('-'))) ; at >= 0 ;
			 at = int(place.indexOf(QLatin1Char('-'), at + 1))) {
			const QString end = place.mid(at);
			if (name != end && !name.startsWith(end + QLatin1Char('-'))) continue;
				//Asked only then: it looks through the boxes of the folio
			if (StructureBoxItem::referencePlace(master).product == end) place.truncate(at);
			break;
		}
		return place + name;
	}

	QList<Device> devicesFor(Element *contact)
	{
		QList<Device> devices;
		Diagram *own_folio = contact ? contact->diagram() : nullptr;
		QETProject *project = own_folio ? own_folio->project() : nullptr;
		if (!project) return devices;

		const QString own_place = DuplicateLabels::place(contact);
		const auto add = [&](Device device) {
			device.label = DuplicateLabels::identifier(device.label);
			if (device.label.isEmpty()) return;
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
		for (const int at : beginnings(device.id))
			if (text.compare(QStringView(device.id).mid(at), sensitivity) == 0) return true;
		return false;
	}

	QList<Device> find(const QList<Device> &devices, const QString &typed)
	{
		const Qt::CaseSensitivity sensitivity = QetSettings::duplicateLabelsCaseSensitive()
				? Qt::CaseSensitive : Qt::CaseInsensitive;
		QList<Device> found;
		for (const Device &device : devices)
			if (matches(device, typed, sensitivity)) found << device;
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

	QString waitingId(const Element *contact)
	{
			//allLinkedElements(): one linked to a device whose folio is away
			//is not free
		if (!canWait(contact) || !contact->allLinkedElements().isEmpty()) return QString();
		return DuplicateLabels::identifier(
					contact->elementInformations().value(QStringLiteral("label")).toString());
	}

	void setWaitingId(Element *contact, const QString &id)
	{
		const QString key = QStringLiteral("label");
		DiagramContext info = contact->elementInformations();
		if (info.value(key).toString() == id) return;
		if (id.isEmpty()) info.remove(key);
		else info.addValue(key, id);
		contact->setElementInformations(info);
		if (contact->diagram() && contact->diagram()->project())
			contact->diagram()->project()->dataBase()->elementInfoChanged(contact);
	}

	QString idToWaitFor(const Element *contact, Element *master)
	{
		const QString label = DuplicateLabels::identifier(DuplicateLabels::displayedLabel(master));
		if (label.isEmpty() || !contact->diagram()) return QString();
		const QHash<QUuid, Label> others = labels(contact->diagram()->project());
		for (auto it = others.cbegin() ; it != others.cend() ; ++it)
			if (it.key() != master->uuid()
				&& withSign(it.value().label).compare(withSign(label), Qt::CaseInsensitive) == 0)
				return idOf(master);
		return label;
	}
}
