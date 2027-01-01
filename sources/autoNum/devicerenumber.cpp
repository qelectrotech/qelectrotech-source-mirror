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
#include "devicerenumber.h"

#include "../TerminalStrip/terminalstrip.h"
#include "../devicebyid.h"
#include "../diagram.h"
#include "../diagramevent/macrolabels.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/structureboxitem.h"
#include "../qetinformation.h"
#include "../qetproject.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace
{
		/// The symbols of one device: one label at one place
	struct Device
	{
		QString place, head, number;
		QList<Element *> symbols;
		Element *first = nullptr; ///< its place in the count
	};

	bool hasFormula(const Element *element)
	{
		return element->elementInformations().value(QETInformation::ELMT_FORMULA)
				.toString().contains(QLatin1Char('%'));
	}

		/// What a formula gives is shown, but not always stored
	QString labelOf(const Element *element)
	{
		return hasFormula(element)
				? element->actualLabel().trimmed()
				: element->elementInformations()
						.value(QETInformation::ELMT_LABEL).toString().trimmed();
	}

		/// The sign is not part of the ID, as for MacroLabels::taken()
	QString withoutSign(const QString &label)
	{
		return label.startsWith(QLatin1Char('-')) ? label.mid(1) : label;
	}

	QString placeOf(const Element *element)
	{
		const auto at = StructureBoxItem::placeOf(element);
		return MacroLabels::placeOf(at.plant.trimmed(), at.location.trimmed());
	}

	bool isBefore(const Element *a, const Element *b, DeviceRenumber::Order order)
	{
		const int folio_a = a->diagram()->folioIndex();
		const int folio_b = b->diagram()->folioIndex();
		if (folio_a != folio_b) return folio_a < folio_b;
		const QPointF p = a->scenePos(), q = b->scenePos();
		const bool columns = order == DeviceRenumber::Order::Columns;
		const qreal main_a = columns ? p.x() : p.y();
		const qreal main_b = columns ? q.x() : q.y();
		if (main_a != main_b) return main_a < main_b;
		const qreal other_a = columns ? p.y() : p.x();
		const qreal other_b = columns ? q.y() : q.x();
		if (other_a != other_b) return other_a < other_b;
		return a->uuid() < b->uuid();
	}

		/// A coil names the contactor, wherever its other symbols are
	bool isFirst(const Element *a, const Element *b, DeviceRenumber::Order order)
	{
		const bool master_a = a->linkType() == Element::Master;
		const bool master_b = b->linkType() == Element::Master;
		if (master_a != master_b) return master_a;
		return isBefore(a, b, order);
	}
}

DeviceRenumber::Plan DeviceRenumber::plan(QETProject *project, Order order)
{
	Plan plan;
	if (!project) return plan;

	QHash<QString, Device> devices; // by place and label
	QSet<QString> kept;             // labels no device may get
	QSet<QString> strips;           // those of the terminal strips
	for (const TerminalStrip *strip : project->terminalStrip()) {
		const QString name = withoutSign(strip->name().trimmed());
		if (name.isEmpty()) continue;
		const QString place = MacroLabels::placeOf(strip->installation().trimmed(),
												   strip->location().trimmed());
			// One without a place is the strip of any
		strips << (place == MacroLabels::placeOf(QString(), QString())
				   ? name : place + QLatin1Char('-') + name);
	}
	for (Diagram *diagram : project->diagrams()) {
		for (Element *element : diagram->elements()) {
			const QString label = withoutSign(labelOf(element));
			if (label.isEmpty()) continue;
			const QString place = placeOf(element);
			const QString id = place + QLatin1Char('-') + label;
				// A contact would be linked to a device given that ID
			if (DeviceById::holdsKeptId(element)) {
				kept << id << label;
				continue;
			}
				// X1:1 and X1:2 are of a strip X1, which is no device
			if (element->linkType() == Element::Terminale) {
				strips << place + QLatin1Char('-') + label.section(QLatin1Char(':'), 0, 0);
				continue;
			}
			if (!(element->linkType() & (Element::Master | Element::Simple))
				|| element->elementData().m_type == ElementData::Thumbnail)
				continue;
			Device &device = devices[id];
			device.place = place;
			device.symbols << element;
			if (!device.first || isFirst(element, device.first, order))
				device.first = element;
		}
	}

		// One count for each place and letters
	static const QRegularExpression numbered(QStringLiteral("^(.*?)(\\d+)$"));
	QHash<QString, QList<Device>> counts;
		// X5:3 is a pin of X5, and K5.1 a part of K5 where there is one:
		// they go with it
	struct Part {
		QString id, device, rest;
	};
	QList<Part> parts;
	const auto cutOf = [](const QString &label) {
		const int colon = int(label.lastIndexOf(QLatin1Char(':')));
		return colon >= 0 ? colon : int(label.lastIndexOf(QLatin1Char('.')));
	};
	const auto partOf = [&devices, &cutOf](const QString &id, const Device &device) {
		const QString label = withoutSign(labelOf(device.first));
		const QString place = device.place + QLatin1Char('-');
			// K5.1:2 goes with K5 when there is no K5.1
		for (int cut = cutOf(label) ; cut > 0 ; cut = cutOf(label.left(cut)))
			if (devices.contains(place + label.left(cut)))
				return Part{id, place + label.left(cut), label.mid(cut)};
		const int cut = cutOf(label);
		return cut > 0 && label.at(cut) == QLatin1Char(':')
				? Part{id, place + label.left(cut), label.mid(cut)} : Part();
	};
		// A part that keeps its label keeps that of its device, and a
		// device that is not drawn has its label from its parts
	QSet<QString> held;
	for (auto it = devices.cbegin() ; it != devices.cend() ; ++it) {
		const Device &device = it.value();
		QString label = withoutSign(labelOf(device.first));
		const bool stays = strips.contains(it.key()) || strips.contains(label)
				|| std::any_of(device.symbols.cbegin(), device.symbols.cend(),
				[](const Element *e) {return e->isFreezeLabel() || hasFormula(e);});
		for (int cut = cutOf(label) ; cut > 0 ; cut = cutOf(label)) {
			label.truncate(cut);
			const QString whole = device.place + QLatin1Char('-') + label;
			if (stays) held << whole;
			else if (!devices.contains(whole)) kept << whole;
		}
	}
	kept.unite(held);
	for (auto it = devices.begin() ; it != devices.end() ; ++it) {
		Device &device = it.value();
		const auto any = [&device](auto has) {
			return std::any_of(device.symbols.cbegin(), device.symbols.cend(), has);
		};
		const auto match = numbered.match(withoutSign(labelOf(device.first)));
		QList<Element *> *left = nullptr;
		if (any([](const Element *e) {return e->isFreezeLabel();}))
			left = &plan.frozen;
		else if (any(hasFormula))
			left = &plan.followed;
		else if (held.contains(it.key()))
			left = &plan.held;
		else if (strips.contains(it.key())
				 || strips.contains(withoutSign(labelOf(device.first))))
			left = &plan.outside;
		else if (const Part part = partOf(it.key(), device); !part.id.isEmpty()) {
			if (devices.contains(part.device)) {
				parts << part;
				continue;
			}
			left = &plan.outside;
		}
		else if (!match.hasMatch() || match.captured(1).isEmpty())
			left = &plan.unnumbered;
		if (left) {
			*left << device.first;
			kept << it.key();
			continue;
		}
		device.head = match.captured(1);
		device.number = match.captured(2);
		counts[device.place + QLatin1Char('-') + device.head] << device;
	}

		// What follows the label of each device in those of its parts
	QHash<QString, Part> part_of;
	for (const Part &part : std::as_const(parts)) part_of.insert(part.id, part);
	QHash<QString, QStringList> rests;
	for (const Part &part : std::as_const(parts)) {
		QString rest = part.rest;
		for (Part up = part ; ; rest.prepend(up.rest)) {
			rests[up.device] << rest;
			if (!part_of.contains(up.device)) break;
			up = part_of.value(up.device);
		}
	}
	const auto isTaken = [&kept, &strips](const QString &place, const QString &label) {
		const QString id = place + QLatin1Char('-') + label;
		return kept.contains(id) || kept.contains(label)
				|| strips.contains(id) || strips.contains(label);
	};

	QHash<QString, QString> changed; // the new label of each device
	const auto change = [&plan](const Device &device, const QString &label) {
		for (Element *symbol : device.symbols) {
			const QString old_label = labelOf(symbol);
			if (withoutSign(old_label) == label) continue;
			RenumberElementsCommand::ElementChange change;
			change.element = symbol;
			change.old_infos = symbol->elementInformations();
			change.new_infos = change.old_infos;
			change.new_infos.remove(QETInformation::ELMT_FORMULA);
			change.new_infos.addValue(QETInformation::ELMT_LABEL,
					old_label.startsWith(QLatin1Char('-')) ? QLatin1Char('-') + label : label,
					change.old_infos.keyMustShow(QETInformation::ELMT_LABEL));
			change.old_seq = change.new_seq = symbol->sequenceStruct();
			plan.changes << change;
		}
	};
	for (auto it = counts.begin() ; it != counts.end() ; ++it) {
		auto &list = it.value();
		std::sort(list.begin(), list.end(), [order](const Device &a, const Device &b) {
			return isBefore(a.first, b.first, order);
		});
			// K01 and K02 stay two digits wide
		int width = 0;
		for (const Device &device : std::as_const(list))
			if (device.number.startsWith(QLatin1Char('0')))
				width = std::max(width, int(device.number.size()));
		int number = 0;
		for (const Device &device : std::as_const(list)) {
			const QString id = device.place + QLatin1Char('-') + withoutSign(labelOf(device.first));
			const QStringList with_parts = QStringList(QString()) + rests.value(id);
			QString label;
			do {
				label = device.head + QStringLiteral("%1").arg(++number, width, 10, QLatin1Char('0'));
			} while (std::any_of(with_parts.cbegin(), with_parts.cend(), [&](const QString &rest) {
				return isTaken(device.place, label + rest);
			}));
			change(device, label);
			changed.insert(id, label);
		}
	}

		// The shortest first: X5.1:3 goes with X5.1, which goes with X5
	std::sort(parts.begin(), parts.end(), [](const Part &a, const Part &b) {
		return a.id.size() < b.id.size();
	});
	for (const Part &part : std::as_const(parts)) {
		const QString label = changed.value(part.device);
		if (label.isEmpty()) continue;
		change(devices.value(part.id), label + part.rest);
		changed.insert(part.id, label + part.rest);
	}

	std::sort(plan.changes.begin(), plan.changes.end(), [order](const auto &a, const auto &b) {
		return isBefore(a.element, b.element, order);
	});
	for (auto *left : {&plan.frozen, &plan.held, &plan.followed,
					   &plan.outside, &plan.unnumbered})
		std::sort(left->begin(), left->end(), [order](const Element *a, const Element *b) {
			return isBefore(a, b, order);
		});
	return plan;
}

RenumberElementsCommand *DeviceRenumber::command(QETProject *project, const Plan &plan)
{
	if (!project || project->isReadOnly() || plan.changes.isEmpty()) return nullptr;
	return new RenumberElementsCommand(project, plan.changes, {}, {},
									   QObject::tr("Renumber the devices"));
}
