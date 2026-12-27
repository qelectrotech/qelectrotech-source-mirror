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
#include "replacesymbols.h"

#include "diagram.h"
#include "conductorprofile.h"
#include "diagramcontent.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "TerminalStrip/realterminal.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "qgimanager.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "undocommand/linkelementcommand.h"

#include <QHash>
#include <QUuid>
#include <QLineF>
#include <QUndoCommand>

namespace {
	/**
		Take the old symbols and their wires off the folio, and put them
		back on undo. Not DeleteQGraphicsItemCommand: that one joins the
		wires of a removed terminal to keep their potential, and here the
		wires come back on the new symbol instead.
	*/
	class RemoveItemsCommand : public QUndoCommand
	{
		public:
			RemoveItemsCommand(Diagram *diagram, const QList<QGraphicsObject *> &items,
							   QUndoCommand *parent) :
				QUndoCommand(parent), m_diagram(diagram), m_items(items)
			{
				for (QGraphicsObject *item : std::as_const(m_items))
					m_diagram->qgiManager().manage(item);
			}
			~RemoveItemsCommand() override
			{
				for (QGraphicsObject *item : std::as_const(m_items))
					m_diagram->qgiManager().release(item);
			}
				/// Wires first, so no wire is left without its symbol
			void redo() override
			{
				for (QGraphicsObject *item : std::as_const(m_items))
					m_diagram->removeItem(item);
			}
			void undo() override
			{
				for (auto it = m_items.crbegin(); it != m_items.crend(); ++it)
					m_diagram->addItem(*it);
			}

		private:
			Diagram *m_diagram;
			QList<QGraphicsObject *> m_items;
	};

		/// What says which symbol it is in the plan, kept from the old one
	const QStringList kept_informations {
		QStringLiteral("label"), QStringLiteral("formula"), QStringLiteral("formula_id"),
		QStringLiteral("plant"), QStringLiteral("location"),
		QStringLiteral("function"), QStringLiteral("comment"),
			//How a contact keeps the ID it waits for (DeviceById::KeptId)
		QStringLiteral("waits_at_own_place"), QStringLiteral("waits_for_full_id"),
		QStringLiteral("waits_for_device")};

	/**
		@return the name a terminal is matched by when a symbol is
		replaced: the name its definition gives it, so a name this placed
		symbol was given afterwards (@see Element::terminalLabels())
		cannot stop the new definition from being matched. A terminal
		which was given nothing keeps matching by the name it reads, as
		it always did -- the master's for one which takes it from there.
	*/
	QString matchingName(const Terminal *terminal)
	{
		return terminal->labelIsOverridden()
				? terminal->baseName()
				: terminal->name();
	}

	/**
		@return for each terminal of @a old_element, the terminal of
		@a new_element that takes its wires (wired terminals only): first the one on the same
		point, so the wires stay where they are; then, for those left,
		the one with the same name. A terminal with neither is missing.
	*/
	QHash<Terminal *, Terminal *> terminalMap(Element *old_element, Element *new_element)
	{
		QHash<Terminal *, Terminal *> map;
		QList<Terminal *> free_terminals = new_element->terminals();
		QList<Terminal *> left;
		for (Terminal *old_terminal : old_element->terminals()) {
				//Only a wired terminal needs a place: a free one would
				//take a point another wire may want by name
			if (old_terminal->conductors().isEmpty())
				continue;
			Terminal *found = nullptr;
			for (Terminal *t : std::as_const(free_terminals))
				if (QLineF(t->dockConductor(), old_terminal->dockConductor()).length() < 0.5)
					found = t;
			if (found) {
				map.insert(old_terminal, found);
				free_terminals.removeOne(found);
			} else {
				left << old_terminal;
			}
		}
		for (Terminal *old_terminal : std::as_const(left)) {
			const QString name = matchingName(old_terminal);
			if (name.isEmpty())
				continue;
			for (Terminal *t : std::as_const(free_terminals))
				if (matchingName(t) == name) {
					map.insert(old_terminal, t);
					free_terminals.removeOne(t);
					break;
				}
		}
		return map;
	}

	/**
		@return the sides of a strip the points of @a old_element were
		given (RealTerminal::sidesInfoKey()), for the points of
		@a new_element: the one that takes the wires of the old point
		(@a map), and for a point with no wire the one at the same place,
		else of the same name. Empty when none was given.
	*/
	QString sidesFor(const Element *new_element, const Element *old_element,
					 const QHash<Terminal *, Terminal *> &map)
	{
		QHash<QUuid, RealTerminal::Side> sides;
		QList<Terminal *> free_terminals = new_element->terminals();
		for (Terminal *taken : map)
			free_terminals.removeOne(taken);
		QList<Terminal *> left;
		for (Terminal *old_terminal : old_element->terminals()) {
			if (RealTerminal::givenSide(old_terminal) == RealTerminal::Side::Automatic)
				continue;
			Terminal *found = map.value(old_terminal);
			for (Terminal *t : std::as_const(free_terminals))
				if (!found && old_terminal->conductors().isEmpty()
					&& QLineF(t->dockConductor(), old_terminal->dockConductor()).length() < 0.5)
					found = t;
			if (found) {
				sides.insert(found->stableUuid(), RealTerminal::givenSide(old_terminal));
				free_terminals.removeOne(found);
			} else if (old_terminal->conductors().isEmpty()) {
				left << old_terminal;
			}
		}
		for (Terminal *old_terminal : std::as_const(left)) {
			const QString name = matchingName(old_terminal);
			for (Terminal *t : std::as_const(free_terminals))
				if (!name.isEmpty() && matchingName(t) == name) {
					sides.insert(t->stableUuid(), RealTerminal::givenSide(old_terminal));
					free_terminals.removeOne(t);
					break;
				}
		}
		return RealTerminal::sidesText(sides);
	}
}

/**
	@brief ReplaceSymbols::build
	@param diagram : the folio of @a elements
	@param elements : the symbols to replace
	@param location : the symbol that replaces them, in a collection; it
	is imported into the project as placing it would
	@return the undo step and what it could not keep, see Result
*/
ReplaceSymbols::Result ReplaceSymbols::build(Diagram *diagram, const QList<Element *> &elements,
											 const ElementsLocation &location)
{
	Result result;
	if (!diagram || elements.isEmpty() || !location.isElement())
		return result;

	DiagramContent removed;
	removed.m_elements = elements;
	QList<Conductor *> wires;
	for (Element *element : elements)
		for (Conductor *conductor : element->conductors())
			if (!wires.contains(conductor))
				wires << conductor;
	removed.m_conductors_to_update = wires;
	if (DeleteQGraphicsItemCommand::hasNonDeletableTerminal(removed)) {
		result.problem = QObject::tr("A terminal to replace is bridged or belongs to a "
									 "multi-level terminal.");
		return result;
	}

	ElementsLocation source = location;
	const ElementsLocation imported = diagram->project()->importElement(source);
	if (!imported.exist()) {
		result.problem = QObject::tr("The symbol could not be added to the project.");
		return result;
	}

	auto *undo = new QUndoCommand(QObject::tr("Replace %n symbol(s)", "", elements.size()));
	QList<QGraphicsObject *> gone;
	for (Conductor *wire : std::as_const(wires))
		gone << wire;
	for (Element *element : elements)
		gone << element;
		//The contacts of a device wait for the symbol which takes its place
	for (Element *element : elements)
		LinkElementCommand::leaveWaiting(element, undo, elements);
	new RemoveItemsCommand(diagram, gone, undo);

	QHash<Terminal *, Terminal *> terminals;
	for (Element *old_element : elements) {
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(imported.projectCollectionPath()), nullptr, &state);
		if (state || !element) {
			delete element;
			delete undo;
			result.problem = QObject::tr("The symbol could not be loaded.");
			return result;
		}
		element->setPos(old_element->pos());
		element->setRotation(old_element->rotation());
		element->setHorizontalMirror(old_element->hasHorizontalMirror());
		element->setVerticalMirror(old_element->hasVerticalMirror());
		DiagramContext informations = element->elementInformations();
		const DiagramContext old_informations = old_element->elementInformations();
		for (const QString &key : kept_informations)
			if (old_informations.contains(key))
				informations.addValue(key, old_informations.value(key));
		const auto map = terminalMap(old_element, element);
		const QString sides = sidesFor(element, old_element, map);
		if (!sides.isEmpty())
			informations.addValue(RealTerminal::sidesInfoKey(), sides);
		element->setElementInformations(informations);
		new AddGraphicsObjectCommand(element, diagram, old_element->pos(), undo);
		terminals.insert(map);
	}

		//The wires again, on the new terminals; a wire between two
		//replaced symbols is one wire and comes back once
	for (Conductor *conductor : std::as_const(wires)) {
		const bool from_old_1 = elements.contains(conductor->terminal1->parentElement());
		const bool from_old_2 = elements.contains(conductor->terminal2->parentElement());
		Terminal *a = from_old_1 ? terminals.value(conductor->terminal1) : conductor->terminal1;
		Terminal *b = from_old_2 ? terminals.value(conductor->terminal2) : conductor->terminal2;
			//Nor a line which would join two media: refused by hand, not
			//made here either. One which did already, from an older
			//version, is kept
		if (!a || !b || a == b
				|| (!a->sameMediumAs(b)
					&& conductor->terminal1->sameMediumAs(conductor->terminal2))) {
			++result.lost_wires;
			continue;
		}
		auto *wire = new Conductor(a, b);
			//The section a cable gives its core stays with the core:
			//the cable lists the old wire, not this one
		ConductorProperties properties = conductor->properties();
		properties.dropCableSection();
		wire->setProperties(properties);
		wire->setProfiles(conductor->profiles());
		new AddGraphicsObjectCommand(wire, diagram, QPointF(), undo);
	}

	result.command = undo;
	return result;
}
