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
#include "circuittype.h"

#include <QRegularExpression>
#include <QSet>

#include <functional>

namespace {
	const QString circuit_item = QStringLiteral("circuititem");

		/// Every element under @p parent, depth first, in document order
	void walk(const QDomElement &parent, const std::function<void(const QDomElement &)> &visit)
	{
		for (QDomElement child = parent.firstChildElement() ; !child.isNull() ;
			 child = child.nextSiblingElement()) {
			visit(child);
			walk(child, visit);
		}
	}

	void valuesToXml(QDomDocument &document, QDomElement &parent,
					 const QList<QPair<QString, QString>> &values)
	{
		for (const auto &[name, value] : values) {
			QDomElement element = document.createElement(QStringLiteral("value"));
			element.setAttribute(QStringLiteral("name"), name);
			element.setAttribute(QStringLiteral("value"), value);
			parent.appendChild(element);
		}
	}

	QList<QPair<QString, QString>> valuesFromXml(const QDomElement &parent)
	{
		QList<QPair<QString, QString>> values;
		for (QDomElement element = parent.firstChildElement(QStringLiteral("value")) ;
			 !element.isNull() ; element = element.nextSiblingElement(QStringLiteral("value"))) {
			values.append({element.attribute(QStringLiteral("name")),
						   element.attribute(QStringLiteral("value"))});
		}
		return values;
	}
}

QString CircuitValueSet::value(const QString &variable, bool *found) const
{
	for (const auto &[name, value] : values) {
		if (name == variable) {
			if (found) *found = true;
			return value;
		}
	}
	if (found) *found = false;
	return QString();
}

void CircuitValueSet::setValue(const QString &variable, const QString &value)
{
	for (auto &pair : values) {
		if (pair.first == variable) {
			pair.second = value;
			return;
		}
	}
	values.append({variable, value});
}

QStringList CircuitType::itemIds() const
{
	QStringList ids;
	walk(content.documentElement(), [&](const QDomElement &element) {
		if (element.hasAttribute(circuit_item)) {
			ids << element.attribute(circuit_item);
		}
	});
	return ids;
}

const CircuitValueSet *CircuitType::valueSet(const QString &name) const
{
	for (const CircuitValueSet &set : value_sets) {
		if (set.name == name) return &set;
	}
	return nullptr;
}

QStringList CircuitType::variablesUsed(const QDomDocument &content)
{
	static const QRegularExpression variable(QStringLiteral("\\$\\{([^}\\s]+)\\}"));
	QStringList names;
	QSet<QString> seen{QStringLiteral("designation")};
	auto scan = [&](const QString &text) {
		auto it = variable.globalMatch(text);
		while (it.hasNext()) {
			const QString name = it.next().captured(1);
			if (!seen.contains(name)) {
				seen.insert(name);
				names << name;
			}
		}
	};
	std::function<void(const QDomNode &)> visit = [&](const QDomNode &node) {
		if (node.isElement()) {
			const QDomNamedNodeMap attributes = node.attributes();
			for (int i = 0 ; i < attributes.count() ; ++i) {
				scan(attributes.item(i).nodeValue());
			}
		} else if (node.isText() || node.isCDATASection()) {
			scan(node.nodeValue());
		}
		for (QDomNode child = node.firstChild() ; !child.isNull() ; child = child.nextSibling()) {
			visit(child);
		}
	};
	visit(content.documentElement());
	return names;
}

QDomElement CircuitType::toXml(QDomDocument &document) const
{
	QDomElement circuit = document.createElement(QStringLiteral("circuit"));
	circuit.setAttribute(QStringLiteral("kind"), QStringLiteral("type"));
	circuit.setAttribute(QStringLiteral("uuid"), uuid.toString());
	circuit.setAttribute(QStringLiteral("name"), name);
	circuit.setAttribute(QStringLiteral("version"), version);

	QDomElement xml_variables = document.createElement(QStringLiteral("variables"));
	for (const CircuitVariable &variable : variables) {
		QDomElement element = document.createElement(QStringLiteral("variable"));
		element.setAttribute(QStringLiteral("name"), variable.name);
		element.setAttribute(QStringLiteral("default"), variable.default_value);
		xml_variables.appendChild(element);
	}
	circuit.appendChild(xml_variables);

	QDomElement xml_sets = document.createElement(QStringLiteral("valuesets"));
	for (const CircuitValueSet &set : value_sets) {
		QDomElement element = document.createElement(QStringLiteral("valueset"));
		element.setAttribute(QStringLiteral("name"), set.name);
		valuesToXml(document, element, set.values);
		xml_sets.appendChild(element);
	}
	circuit.appendChild(xml_sets);

	QDomElement xml_ports = document.createElement(QStringLiteral("ports"));
	for (const CircuitPort &port : ports) {
		QDomElement element = document.createElement(QStringLiteral("port"));
		element.setAttribute(QStringLiteral("name"), port.name);
		element.setAttribute(QStringLiteral("item"), port.item);
		element.setAttribute(QStringLiteral("terminal"), port.terminal.toString());
		element.setAttribute(QStringLiteral("terminal_name"), port.terminal_name);
		xml_ports.appendChild(element);
	}
	circuit.appendChild(xml_ports);

		//The drawing as text, not as elements: QElectroTech finds folios,
		//symbols and wires by searching the whole file for their tags
		//(elementsByTagName("diagram"), "element", "conductor"), this one
		//and older ones alike, and would take the type's drawing for a
		//folio of the project. In CDATA, so the file stays readable; a
		//"]]>" in a text of the drawing ends one section and starts the
		//next, and reading joins them again
	QDomElement xml_content = document.createElement(QStringLiteral("content"));
	if (!content.documentElement().isNull()) {
		const QString drawing = content.toString(-1);
		const QString end = QStringLiteral("]]>");
		qsizetype from = 0;
		for (qsizetype at = drawing.indexOf(end) ; at >= 0 ; at = drawing.indexOf(end, from)) {
				//"]]" in this section, ">" begins the next
			xml_content.appendChild(document.createCDATASection(drawing.mid(from, at + 2 - from)));
			from = at + 2;
		}
		xml_content.appendChild(document.createCDATASection(drawing.mid(from)));
	}
	circuit.appendChild(xml_content);
	return circuit;
}

CircuitType CircuitType::fromXml(const QDomElement &element)
{
	CircuitType type;
	type.uuid = QUuid(element.attribute(QStringLiteral("uuid")));
	type.name = element.attribute(QStringLiteral("name"));
	type.version = qMax(1, element.attribute(QStringLiteral("version"), QStringLiteral("1")).toInt());

	const QDomElement xml_variables = element.firstChildElement(QStringLiteral("variables"));
	for (QDomElement v = xml_variables.firstChildElement(QStringLiteral("variable")) ;
		 !v.isNull() ; v = v.nextSiblingElement(QStringLiteral("variable"))) {
		type.variables.append({v.attribute(QStringLiteral("name")), v.attribute(QStringLiteral("default"))});
	}
	const QDomElement xml_sets = element.firstChildElement(QStringLiteral("valuesets"));
	for (QDomElement s = xml_sets.firstChildElement(QStringLiteral("valueset")) ;
		 !s.isNull() ; s = s.nextSiblingElement(QStringLiteral("valueset"))) {
		type.value_sets.append({s.attribute(QStringLiteral("name")), valuesFromXml(s)});
	}
	const QDomElement xml_ports = element.firstChildElement(QStringLiteral("ports"));
	for (QDomElement p = xml_ports.firstChildElement(QStringLiteral("port")) ;
		 !p.isNull() ; p = p.nextSiblingElement(QStringLiteral("port"))) {
		type.ports.append({p.attribute(QStringLiteral("name")), p.attribute(QStringLiteral("item")),
						   QUuid(p.attribute(QStringLiteral("terminal"))),
						   p.attribute(QStringLiteral("terminal_name"))});
	}
	const QString drawing = element.firstChildElement(QStringLiteral("content")).text();
	if (!drawing.isEmpty() && !type.content.setContent(drawing)) {
		type.content = QDomDocument();
	}
	return type;
}

bool CircuitType::operator==(const CircuitType &other) const
{
	return uuid == other.uuid && name == other.name && version == other.version
			&& variables == other.variables && value_sets == other.value_sets
			&& ports == other.ports
			&& (content == other.content
				|| content.toString(-1) == other.content.toString(-1));
}

QUuid CircuitInstance::itemUuid(const QString &item_id) const
{
	return QUuid::createUuidV5(uuid, item_id);
}

QString CircuitInstance::value(const CircuitType &type, const QString &name) const
{
	if (name == QLatin1String("designation")) {
		return designation;
	}
	for (const auto &[variable, value] : values) {
		if (variable == name) return value;
	}
	if (const CircuitValueSet *set = type.valueSet(value_set)) {
		bool found = false;
		const QString value = set->value(name, &found);
		if (found) return value;
	}
	for (const CircuitVariable &variable : type.variables) {
		if (variable.name == name) return variable.default_value;
	}
	return QString();
}

QDomElement CircuitInstance::toXml(QDomDocument &document) const
{
	QDomElement circuit = document.createElement(QStringLiteral("circuit"));
	circuit.setAttribute(QStringLiteral("kind"), QStringLiteral("instance"));
	circuit.setAttribute(QStringLiteral("uuid"), uuid.toString());
	circuit.setAttribute(QStringLiteral("type"), type.toString());
	circuit.setAttribute(QStringLiteral("version"), type_version);
	circuit.setAttribute(QStringLiteral("valueset"), value_set);
	circuit.setAttribute(QStringLiteral("designation"), designation);
	circuit.setAttribute(QStringLiteral("folio"), folio.toString());
	circuit.setAttribute(QStringLiteral("x"), QString::number(origin.x(), 'g', 17));
	circuit.setAttribute(QStringLiteral("y"), QString::number(origin.y(), 'g', 17));
	valuesToXml(document, circuit, values);
	return circuit;
}

CircuitInstance CircuitInstance::fromXml(const QDomElement &element)
{
	CircuitInstance instance;
	instance.uuid = QUuid(element.attribute(QStringLiteral("uuid")));
	instance.type = QUuid(element.attribute(QStringLiteral("type")));
	instance.type_version = qMax(1, element.attribute(QStringLiteral("version"), QStringLiteral("1")).toInt());
	instance.value_set = element.attribute(QStringLiteral("valueset"));
	instance.designation = element.attribute(QStringLiteral("designation"));
	instance.folio = QUuid(element.attribute(QStringLiteral("folio")));
	instance.origin = QPointF(element.attribute(QStringLiteral("x")).toDouble(),
							  element.attribute(QStringLiteral("y")).toDouble());
	instance.values = valuesFromXml(element);
	return instance;
}

bool CircuitInstance::operator==(const CircuitInstance &other) const
{
	return uuid == other.uuid && type == other.type && type_version == other.type_version
			&& value_set == other.value_set && designation == other.designation
			&& folio == other.folio && origin == other.origin && values == other.values;
}

const CircuitType *CircuitSet::type(const QUuid &uuid) const
{
	for (const CircuitType &t : types) {
		if (t.uuid == uuid) return &t;
	}
	return nullptr;
}

const CircuitInstance *CircuitSet::instance(const QUuid &uuid) const
{
	for (const CircuitInstance &i : instances) {
		if (i.uuid == uuid) return &i;
	}
	return nullptr;
}

QHash<QUuid, QUuid> CircuitSet::itemInstances() const
{
	QHash<QUuid, QUuid> index;
		//Each type's drawing is walked once, not once per instance
	QHash<QUuid, QStringList> ids;
	for (const CircuitType &t : types) ids.insert(t.uuid, t.itemIds());
	for (const CircuitInstance &i : instances) {
		const auto it = ids.constFind(i.type);
		if (it == ids.cend()) continue;
		for (const QString &id : *it) index.insert(i.itemUuid(id), i.uuid);
	}
	return index;
}

QSet<QString> CircuitSet::symbolsUsed() const
{
	QSet<QString> symbols;
	for (const CircuitType &t : types) {
		walk(t.content.documentElement(), [&](const QDomElement &element) {
			if (element.tagName() == QLatin1String("element")) {
				symbols.insert(element.attribute(QStringLiteral("type")));
			}
		});
	}
	return symbols;
}

QDomElement CircuitSet::toXml(QDomDocument &document) const
{
	if (isEmpty()) return QDomElement();
	QDomElement circuits = document.createElement(QStringLiteral("circuits"));
	for (const CircuitType &t : types) circuits.appendChild(t.toXml(document));
	for (const CircuitInstance &i : instances) circuits.appendChild(i.toXml(document));
	return circuits;
}

CircuitSet CircuitSet::fromXml(const QDomElement &circuits)
{
	CircuitSet set;
	for (QDomElement c = circuits.firstChildElement(QStringLiteral("circuit")) ;
		 !c.isNull() ; c = c.nextSiblingElement(QStringLiteral("circuit"))) {
		const QString kind = c.attribute(QStringLiteral("kind"));
		if (kind == QLatin1String("type")) {
			CircuitType t = CircuitType::fromXml(c);
			if (!t.isNull()) set.types.append(t);
		} else if (kind == QLatin1String("instance")) {
			CircuitInstance i = CircuitInstance::fromXml(c);
			if (!i.isNull()) set.instances.append(i);
		}
	}
	return set;
}
