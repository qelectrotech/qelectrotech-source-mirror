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
#ifndef CIRCUITTYPE_H
#define CIRCUITTYPE_H

#include <QDomDocument>
#include <QHash>
#include <QList>
#include <QPair>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUuid>

/**
	Type and instance circuits (IEC 61082-1 11.2, discussion #2207,
	CIRCUIT-MACROS-SCOPE.md design D): a circuit drawn once as a type and
	used many times as instances. The project keeps the types and the
	instances; each instance's drawing is also on its folio, as ordinary
	symbols and wires, so the parts list, the wiring list, the exports and
	an older QElectroTech all go on reading it.

	An instance finds its drawing by uuid: each item of the type has an id
	of its own in the type (circuititem), and the item an instance draws
	from it gets the uuid made of the instance's uuid and that id. Nothing
	is written on the items themselves.
*/

/// A name a type's texts use as ${name}, with the value it has when a value set gives none
struct CircuitVariable
{
	QString name;
	QString default_value;
	bool operator==(const CircuitVariable &other) const
	{return name == other.name && default_value == other.default_value;}
};

/// A named set of values for a type's variables ("400 V direct-on-line"):
/// part numbers and quantities are variables like any other
struct CircuitValueSet
{
	QString name;
	QList<QPair<QString, QString>> values; ///< variable, value
	QString value(const QString &variable, bool *found = nullptr) const;
	void setValue(const QString &variable, const QString &value);
	bool operator==(const CircuitValueSet &other) const
	{return name == other.name && values == other.values;}
};

/// A terminal of the type that connects to the outside
struct CircuitPort
{
	QString name;
	QString item;     ///< the circuititem of the symbol it is on
	QUuid terminal;   ///< the terminal's uuid in the symbol's definition
	QString terminal_name;
	bool operator==(const CircuitPort &other) const
	{return name == other.name && item == other.item && terminal == other.terminal
				&& terminal_name == other.terminal_name;}
};

class CircuitType
{
	public:
		QUuid uuid;
		QString name;
		int version = 1;
		QList<CircuitVariable> variables;
		QList<CircuitValueSet> value_sets;
		QList<CircuitPort> ports;
			/// The drawing, a <diagram> as a copy writes it, each item
			/// carrying its circuititem attribute; saved as text in
			/// <content> (toXml())
		QDomDocument content;

		bool isNull() const {return uuid.isNull();}
			/// The circuititem of every item of the drawing, in their order
		QStringList itemIds() const;
		const CircuitValueSet *valueSet(const QString &name) const;

		QDomElement toXml(QDomDocument &document) const;
		static CircuitType fromXml(const QDomElement &element);
		bool operator==(const CircuitType &other) const;
		bool operator!=(const CircuitType &other) const {return !(*this == other);}

			/// The variables named in @p content as ${name}, in the order
			/// first met; "designation" is not one of them: every instance
			/// has its own
		static QStringList variablesUsed(const QDomDocument &content);
};

class CircuitInstance
{
	public:
		QUuid uuid;
		QUuid type;
		int type_version = 1;
		QString value_set;
		QString designation;
		QUuid folio;
		QPointF origin;
		QList<QPair<QString, QString>> values; ///< typed for this instance, over the value set's

		bool isNull() const {return uuid.isNull();}
			/// The uuid of the item this instance draws for the type's item @p item_id
		QUuid itemUuid(const QString &item_id) const;
			/// What ${name} stands for in this instance: its own value,
			/// else its value set's, else the variable's default
		QString value(const CircuitType &type, const QString &name) const;

		QDomElement toXml(QDomDocument &document) const;
		static CircuitInstance fromXml(const QDomElement &element);
		bool operator==(const CircuitInstance &other) const;
		bool operator!=(const CircuitInstance &other) const {return !(*this == other);}
};

/// The types and instances of a project, as it saves them in <circuits>
struct CircuitSet
{
	QList<CircuitType> types;
	QList<CircuitInstance> instances;

	bool isEmpty() const {return types.isEmpty() && instances.isEmpty();}
	const CircuitType *type(const QUuid &uuid) const;
	const CircuitInstance *instance(const QUuid &uuid) const;
		/// The instance @p item_uuid was drawn by, if any, among @p types' items
	const CircuitInstance *instanceOfItem(const QUuid &item_uuid) const;
		/// Every item an instance draws, by uuid, with its instance's
		/// uuid: built once for a whole selection
	QHash<QUuid, QUuid> itemInstances() const;
		/// The symbols the types' drawings use ("embed://..."), read once
		/// for them all
	QSet<QString> symbolsUsed() const;

		/// <circuits>, one <circuit kind="type|instance"> each; null when empty
	QDomElement toXml(QDomDocument &document) const;
	static CircuitSet fromXml(const QDomElement &circuits);
	bool operator==(const CircuitSet &other) const
	{return types == other.types && instances == other.instances;}
	bool operator!=(const CircuitSet &other) const {return !(*this == other);}
};

#endif // CIRCUITTYPE_H
