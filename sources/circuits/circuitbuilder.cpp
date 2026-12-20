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
#include "circuitbuilder.h"

#include "diagram.h"
#include "diagramcontent.h"
#include "qet.h"
#include "qgimanager.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/diagramimageitem.h"
#include "qetgraphicsitem/dimensionitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/terminal.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <functional>

namespace {
	const QString circuit_item = QStringLiteral("circuititem");

		/// The items a type keeps, by the list they are written in and the
		/// letter their id starts with. Tables and terminal strip plans
		/// stay out: they show the whole project, not a circuit.
	const QList<QPair<QString, QString>> &kept_lists()
	{
		static const QList<QPair<QString, QString>> lists{
			{QStringLiteral("elements"), QStringLiteral("e")},
			{QStringLiteral("conductors"), QStringLiteral("c")},
			{QStringLiteral("inputs"), QStringLiteral("t")},
			{QStringLiteral("shapes"), QStringLiteral("s")},
			{QStringLiteral("images"), QStringLiteral("i")},
			{QStringLiteral("dimensions"), QStringLiteral("d")}};
		return lists;
	}

	QUuid itemUuid(QGraphicsItem *item)
	{
		if (auto *e = qgraphicsitem_cast<Element *>(item)) return e->uuid();
		if (auto *c = qgraphicsitem_cast<Conductor *>(item)) return c->uuid();
		if (auto *t = qgraphicsitem_cast<IndependentTextItem *>(item)) return t->uuid();
		if (auto *s = qgraphicsitem_cast<QetShapeItem *>(item)) return s->uuid();
		if (auto *i = qgraphicsitem_cast<DiagramImageItem *>(item)) return i->uuid();
		if (auto *d = qgraphicsitem_cast<DimensionItem *>(item)) return d->uuid();
		return QUuid();
	}

		/// The texts inside symbol @p element get the instance's own
		/// uuids too, and its text groups follow them: a text's uuid is
		/// never shared with the drawing the type was made of, or with
		/// the other instances
	void renewTexts(QDomElement element, const CircuitInstance &instance, const QString &id)
	{
		QHash<QString, QString> renewed;
		for (QDomElement texts = element.firstChildElement(QStringLiteral("dynamic_texts")) ;
			 !texts.isNull() ; texts = texts.nextSiblingElement(QStringLiteral("dynamic_texts"))) {
			for (QDomElement text = texts.firstChildElement(QStringLiteral("dynamic_elmt_text")) ;
				 !text.isNull() ; text = text.nextSiblingElement(QStringLiteral("dynamic_elmt_text"))) {
				const QUuid old(text.attribute(QStringLiteral("uuid")));
				if (old.isNull()) continue;
				renewed.insert(old.toString(), instance.itemUuid(
								   id + QStringLiteral(" text ") + old.toString()).toString());
			}
		}
		if (renewed.isEmpty()) return;
			//The texts themselves, and the groups that name them
		std::function<void(QDomElement)> renew = [&](QDomElement e) {
			const QString old = QUuid(e.attribute(QStringLiteral("uuid"))).toString();
			if (renewed.contains(old)) e.setAttribute(QStringLiteral("uuid"), renewed.value(old));
			for (QDomElement child = e.firstChildElement() ; !child.isNull() ;
				 child = child.nextSiblingElement()) {
				if (child.tagName() == QLatin1String("links_uuids")) continue;
				renew(child);
			}
		};
		for (QDomElement child = element.firstChildElement() ; !child.isNull() ;
			 child = child.nextSiblingElement()) {
			if (child.tagName() == QLatin1String("links_uuids")) continue;
			renew(child);
		}
	}

	void substituteAll(QDomNode node, const CircuitType &type, const CircuitInstance &instance)
	{
		if (node.isElement()) {
			QDomElement element = node.toElement();
			const QDomNamedNodeMap attributes = element.attributes();
			QList<QPair<QString, QString>> changed;
			for (int i = 0 ; i < attributes.count() ; ++i) {
				const QDomNode attribute = attributes.item(i);
				if (attribute.nodeValue().contains(QLatin1String("${"))) {
					changed.append({attribute.nodeName(),
									CircuitBuilder::substitute(attribute.nodeValue(), type, instance)});
				}
			}
			for (const auto &[name, value] : changed) {
				element.setAttribute(name, value);
			}
		} else if (node.isText() || node.isCDATASection()) {
			if (node.nodeValue().contains(QLatin1String("${"))) {
				node.setNodeValue(CircuitBuilder::substitute(node.nodeValue(), type, instance));
			}
		}
		for (QDomNode child = node.firstChild() ; !child.isNull() ; child = child.nextSibling()) {
			substituteAll(child, type, instance);
		}
	}
}

QString CircuitBuilder::substitute(const QString &text, const CircuitType &type,
								   const CircuitInstance &instance)
{
	static const QRegularExpression variable(QStringLiteral("\\$\\{([^}\\s]+)\\}"));
	QString result;
	qsizetype last = 0;
	auto it = variable.globalMatch(text);
	while (it.hasNext()) {
		const QRegularExpressionMatch match = it.next();
		result += text.mid(last, match.capturedStart() - last);
		const QString name = match.captured(1);
		bool known = name == QLatin1String("designation");
		for (const CircuitVariable &v : type.variables) known = known || v.name == name;
			//A name the type does not know stays as it was typed
		result += known ? instance.value(type, name) : match.captured(0);
		last = match.capturedEnd();
	}
	result += text.mid(last);
	return result;
}

CircuitType CircuitBuilder::makeType(Diagram *diagram, const QString &name)
{
	CircuitType type;
	if (!diagram) return type;

	const DiagramContent selection(diagram);
	if (selection.m_elements.isEmpty()) return type;

	type.uuid = QUuid::createUuid();
	type.name = name;
	type.content = diagram->toXml(false);
	QDomElement root = type.content.documentElement();

		//What does not belong in a circuit
	for (const QString &tag : {QStringLiteral("tables"), QStringLiteral("terminal_strip_items")}) {
		for (QDomElement list = root.firstChildElement(tag) ; !list.isNull() ;
			 list = root.firstChildElement(tag)) {
			root.removeChild(list);
		}
	}

		//An id per item, by kind and order: e1, e2... c1, c2...
	QHash<QUuid, QString> ids;
	for (const auto &[list_tag, letter] : kept_lists()) {
		int n = 0;
		for (QDomElement list = root.firstChildElement(list_tag) ; !list.isNull() ;
			 list = list.nextSiblingElement(list_tag)) {
			for (QDomElement item = list.firstChildElement() ; !item.isNull() ;
				 item = item.nextSiblingElement()) {
				const QString id = letter + QString::number(++n);
				item.setAttribute(circuit_item, id);
				const QUuid uuid(item.attribute(QStringLiteral("uuid")));
				if (!uuid.isNull()) ids.insert(uuid, id);
			}
		}
	}

		//A port per terminal with no wire to another symbol of the type
	QSet<const Element *> selected;
	for (Element *element : selection.m_elements) selected.insert(element);
	for (Element *element : selection.m_elements) {
		const QString item = ids.value(element->uuid());
		if (item.isEmpty()) continue;
			//The label as the type gives it, without its variables:
			//"${designation}-K1" names the port -K1:A1
		static const QRegularExpression variable(QStringLiteral("\\$\\{[^}]*\\}"));
		QString label = element->actualLabel().remove(variable).trimmed();
		if (label.isEmpty()) label = item;
		for (Terminal *terminal : element->terminals()) {
			bool inside = false;
			for (Conductor *conductor : terminal->conductors()) {
				Terminal *other = conductor->terminal1 == terminal ? conductor->terminal2
																	 : conductor->terminal1;
				if (other && selected.contains(other->parentElement())) {
					inside = true;
					break;
				}
			}
			if (inside) continue;
			const QString terminal_name = terminal->name();
			const int index = int(element->terminals().indexOf(terminal)) + 1;
			type.ports.append({label + QLatin1Char(':')
							   + (terminal_name.isEmpty() ? QString::number(index) : terminal_name),
							   item, terminal->stableUuid(), terminal_name});
		}
	}

	for (const QString &variable : CircuitType::variablesUsed(type.content)) {
		type.variables.append({variable, QString()});
	}
	return type;
}

QDomDocument CircuitBuilder::instanceContent(const CircuitType &type, const CircuitInstance &instance)
{
	QDomDocument document = type.content.cloneNode(true).toDocument();
	QDomElement root = document.documentElement();
	if (root.isNull()) return document;

		//Each item's uuid, from the instance and its id in the type
	QHash<QString, QString> renewed;
	for (const auto &[list_tag, letter] : kept_lists()) {
		Q_UNUSED(letter)
		for (QDomElement list = root.firstChildElement(list_tag) ; !list.isNull() ;
			 list = list.nextSiblingElement(list_tag)) {
			for (QDomElement item = list.firstChildElement() ; !item.isNull() ;
				 item = item.nextSiblingElement()) {
				const QString id = item.attribute(circuit_item);
				if (id.isEmpty()) continue;
				const QString uuid = instance.itemUuid(id).toString();
					//A group of the type is a group of each instance's
					//own: never one shared with the drawing the type was
					//made of, or with the other instances
				const QString group = item.attribute(QStringLiteral("group"));
				if (!group.isEmpty()) {
					item.setAttribute(QStringLiteral("group"),
									  instance.itemUuid(QStringLiteral("group ") + group).toString());
				}
				if (item.hasAttribute(QStringLiteral("uuid"))) {
					renewed.insert(QUuid(item.attribute(QStringLiteral("uuid"))).toString(), uuid);
				}
				item.setAttribute(QStringLiteral("uuid"), uuid);
				if (list_tag == QLatin1String("elements")) renewTexts(item, instance, id);
			}
		}
	}

		//The wires inside the type join the instance's symbols, and a link
		//to a symbol outside the type is not carried into an instance
	for (QDomElement list = root.firstChildElement(QStringLiteral("conductors")) ; !list.isNull() ;
		 list = list.nextSiblingElement(QStringLiteral("conductors"))) {
		for (QDomElement conductor = list.firstChildElement() ; !conductor.isNull() ;
			 conductor = conductor.nextSiblingElement()) {
			for (const QString &end : {QStringLiteral("element1"), QStringLiteral("element2")}) {
				const QString old = QUuid(conductor.attribute(end)).toString();
				if (renewed.contains(old)) conductor.setAttribute(end, renewed.value(old));
			}
		}
	}
	for (QDomElement list = root.firstChildElement(QStringLiteral("elements")) ; !list.isNull() ;
		 list = list.nextSiblingElement(QStringLiteral("elements"))) {
		for (QDomElement element = list.firstChildElement() ; !element.isNull() ;
			 element = element.nextSiblingElement()) {
			QDomElement links = element.firstChildElement(QStringLiteral("links_uuids"));
			if (links.isNull()) continue;
			QList<QDomElement> outside;
			for (QDomElement link = links.firstChildElement(QStringLiteral("link_uuid")) ;
				 !link.isNull() ; link = link.nextSiblingElement(QStringLiteral("link_uuid"))) {
				const QString old = QUuid(link.attribute(QStringLiteral("uuid"))).toString();
				if (renewed.contains(old)) link.setAttribute(QStringLiteral("uuid"), renewed.value(old));
				else outside << link;
			}
			for (QDomElement &link : outside) links.removeChild(link);
		}
	}

	substituteAll(root, type, instance);
	return document;
}

bool CircuitBuilder::place(Diagram *diagram, const CircuitType &type,
						   const CircuitInstance &instance, DiagramContent *content)
{
	if (!diagram || type.isNull()) return false;
	QDomDocument document = instanceContent(type, instance);
	if (document.documentElement().isNull()) return false;
		//fromXml() takes a null point for "where the copy was": the
		//origin is never quite (0, 0) for the translation to happen
	QPointF origin = instance.origin;
	if (origin.isNull()) origin = QPointF(0.0001, 0.0001);
	DiagramContent placed;
	if (!diagram->fromXml(document, origin, false, &placed)) return false;

		//A symbol whose definition is missing from the project is skipped
		//by fromXml(): an instance short of one is not placed at all
	int symbols = 0;
	for (QDomElement element : QET::findInDomElement(
			 document.documentElement(), QStringLiteral("elements"), QStringLiteral("element"))) {
		if (Element::valideXml(element)) ++symbols;
	}
	if (placed.m_elements.size() < symbols) {
		const QList<QGraphicsItem *> items = placed.items(DiagramContent::All);
		diagram->qgiManager().manage(items);
		for (QGraphicsItem *item : items) diagram->removeItem(item);
		diagram->qgiManager().release(items);
		return false;
	}
	if (content) *content = placed;
	return true;
}

QList<QGraphicsItem *> CircuitBuilder::items(Diagram *diagram, const CircuitType &type,
											 const CircuitInstance &instance)
{
	QList<QGraphicsItem *> found;
	if (!diagram) return found;
	QSet<QUuid> uuids;
	for (const QString &id : type.itemIds()) uuids.insert(instance.itemUuid(id));
	for (QGraphicsItem *item : diagram->items()) {
		const QUuid uuid = itemUuid(item);
		if (!uuid.isNull() && uuids.contains(uuid)) found << item;
	}
	return found;
}
