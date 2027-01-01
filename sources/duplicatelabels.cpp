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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "duplicatelabels.h"

#include "devicetype/devicetypecheck.h"
#include "devicebyid.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripbridge.h"
#include "autoNum/assignvariables.h"
#include "diagram.h"
#include "panel/panellayout.h"
#include "qet.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"

#include <QMap>
#include <QSet>
#include <algorithm>

namespace DuplicateLabels
{

	QString identifier(const QString& label)
	{
		const QString text = label.trimmed();
		return text == QLatin1String("_") ? QString() : text;
	}

	QString key(const QString& label, Qt::CaseSensitivity sensitivity)
	{
		const QString text = identifier(label);
		return sensitivity == Qt::CaseSensitive ? text : text.toCaseFolded();
	}

	QString displayedLabel(const Conductor* wire)
	{
		if (! wire->diagram()) return wire->properties().text;
		return displayedLabel(
			wire,
			wire->properties(),
			folioVariables(wire->diagram()));
	}

	autonum::FormulaContext folioVariables(Diagram* folio)
	{
		// As AssignVariables::formulaToLabel() reads them from a diagram.
		autonum::FormulaContext variables;
		const auto&				border = folio->border_and_titleblock;
		variables.folio				   = border.folio();
		variables.folio_title		   = border.title();
		variables.folio_index		   = folio->folioIndex();
		variables.folio_total		   = border.folioTotal();
		variables.plant				   = border.plant();
		variables.locmach			   = border.locmach();
		variables.title_block_fields   = border.additionalFields();
		variables.project_properties   = folio->project()->projectProperties();
		return variables;
	}

	namespace
	{

		// The text the wire's formula gives on a folio.
		QString formulaLabel(
			const Conductor*			   wire,
			const ConductorProperties&	   properties,
			const autonum::FormulaContext& folio)
		{
			autonum::FormulaContext variables	= folio;
			variables.has_conductor				= true;
			variables.wire_function				= properties.m_function;
			variables.wire_tension_protocol		= properties.m_tension_protocol;
			variables.wire_color				= properties.m_wire_color;
			variables.wire_section				= properties.m_wire_section;
			variables.wire_type	 = properties.m_conductor_type;
			variables.wire_cable = properties.m_cable;
			autonum::sequentialNumbers sequence = wire->sequenceNum();
			return autonum::AssignVariables::formulaToLabel(
				properties.m_formula,
				sequence,
				variables);
		}

	} // namespace

	QString displayedLabel(
		const Conductor*			   wire,
		const ConductorProperties&	   properties,
		const autonum::FormulaContext& folio)
	{
		// Mirrors Conductor::refreshText(), without storing the result: the
		// stored text is only refreshed by some folio changes.
		if (wire->isFreezeLabel() || properties.m_formula.isEmpty())
			return properties.text;
		return formulaLabel(wire, properties, folio);
	}

	QString displayedLabel(Element* element)
	{
		// The stored "label" keeps the folio it was computed on; the texts
		// showing it follow actualLabel() unless the label is frozen.
		if (element->isFreezeLabel())
			return element->elementInformations()
				.value(QStringLiteral("label"))
				.toString();
		return element->actualLabel();
	}

	namespace
	{
	QString placeWith(Element* element, const StructureBoxItem::Place& reference)
	{
		const auto info	   = element->elementInformations();
		QString	   plant =
			info.value(QStringLiteral("plant")).toString().trimmed();
		QString location =
			info.value(QStringLiteral("location")).toString().trimmed();
		// Else the structure box it is in, else its folio: the place its
		// texts and the parts list give it (%{plant}, %{location}).
		if (plant.isEmpty()) plant = reference.plant.trimmed();
		if (location.isEmpty()) location = reference.location.trimmed();
		// QET stores bare names; the prefixes keep a plant apart from a
		// location of the same name.
		if (! plant.isEmpty() && ! plant.startsWith(QLatin1Char('=')))
			plant.prepend(QLatin1Char('='));
		if (! location.isEmpty() && ! location.startsWith(QLatin1Char('+')))
			location.prepend(QLatin1Char('+'));
			// The product levels its boxes give it: -K1 in box -A1 and -K1
			// in box -B2 are two devices
			// and the folio's == and ++ levels: -K1 under ==A1 and -K1
			// under ==A2 are two devices too
			// A symbol's own == and ++ go over them
		const QString own_higher_plant = info.value(QStringLiteral("higher_plant")).toString().trimmed();
		const QString own_higher_location = info.value(QStringLiteral("higher_location")).toString().trimmed();
		return autonum::AssignVariables::withHigherLevel(
					QLatin1Char('='), own_higher_plant.isEmpty() ? reference.higher_plant : own_higher_plant, plant)
				+ autonum::AssignVariables::withHigherLevel(
					QLatin1Char('+'), own_higher_location.isEmpty() ? reference.higher_location : own_higher_location,
					location)
				+ reference.product;
	}
	} // namespace

	QString place(Element* element)
	{
		return placeWith(element, StructureBoxItem::referencePlace(element));
	}

	QString place(
		Element*							  element,
		const QList<const StructureBoxItem*>& folio_boxes)
	{
		return placeWith(
			element,
			StructureBoxItem::referencePlace(element, folio_boxes));
	}

	Diagram* diagramOf(const QGraphicsObject* item)
	{
		return item ? qobject_cast<Diagram*>(item->scene()) : nullptr;
	}

	namespace
	{

		using Labels = QMap<QString, QVector<Occurrence>>;

		// What two components must share to clash: their place and key().
		QString componentKey(
			const QString&		place,
			const QString&		label,
			Qt::CaseSensitivity sensitivity)
		{
			return (sensitivity == Qt::CaseSensitive ? place :
													   place.toCaseFolded())
				   + QChar(0x1F) + key(label, sensitivity);
		}

		// Terminal blocks a strip bridge joins: one potential, although no
		// wire is drawn between them.
		QList<Terminal*> bridgedTerminals(const Terminal* terminal)
		{
			QList<Terminal*> joined;
			auto*			 block =
				qobject_cast<TerminalElement*>(terminal->parentElement());
			const auto real =
				block ? block->realTerminal() : QSharedPointer<RealTerminal>();
			TerminalStrip* strip = real ? real->parentStrip() : nullptr;
			if (! strip) return joined;
			// A symbol joined to a terminal is in that terminal's bridges,
			// and a bridged terminal brings its joined symbols (#2136).
			for (const auto& bridge : strip->bridgesOf(real->blockHead()))
			{
				for (const auto& other : bridge->realTerminals())
				{
					if (! other) continue;
					QList<Element*> drawings {other->element()};
					for (const auto& drawing : other->joinedDrawings())
						if (drawing) drawings.append(drawing->element());
					for (Element* element : std::as_const(drawings))
						if (element && element != block)
							joined.append(element->terminals());
				}
			}
			return joined;
		}

		bool isElectrical(const Conductor* wire)
		{
			return wire->medium() == TerminalData::Electrical;
		}

		// Floods one potential from wire, numbering its terminals id. With
		// as_joined, strip bridges join only when the project says so.
		QSet<Conductor*> connectedConductors(
			Conductor*			   wire,
			const QSet<Diagram*>&  diagrams,
			int					   id,
			QHash<Terminal*, int>& potential_of,
			bool				   as_joined = false)
		{
			QSet<Conductor*> connected;
			QSet<Terminal*>	 visited;
			QList<Terminal*> pending {wire->terminal1, wire->terminal2};
			while (! pending.isEmpty())
			{
				Terminal* terminal = pending.takeLast();
				if (visited.contains(terminal)
					|| ! diagrams.contains(terminal->diagram()))
					continue;
				visited.insert(terminal);
				potential_of.insert(terminal, id);
				// Reuse QET's terminal/report and function-separation rules,
				// but never cross a folio parked in the undo history.
				pending.append(relatedPotentialTerminal(terminal, true));
				if (! as_joined)
					pending.append(bridgedTerminals(terminal));
				for (Conductor* part : terminal->conductors())
				{
					// A potential is electrical: a pipe or a signal
					// line is never part of one, even on the same terminal.
					if (! isElectrical(part)) continue;
					if (connected.contains(part)
						|| ! diagrams.contains(part->diagram()))
						continue;
					connected.insert(part);
					pending.append(part->terminal1);
					pending.append(part->terminal2);
				}
			}
			return connected;
		}

		void appendGroups(
			QVector<Group>&						result,
			Kind								kind,
			const Labels&						labels,
			QETProject*							project,
			const QHash<QString, QStringList>* parts = nullptr)
		{
			for (auto it = labels.cbegin(); it != labels.cend(); ++it)
			{
				QSet<int>	entities;
				QStringList spellings, places;
				for (const Occurrence& occurrence : it.value())
				{
					entities.insert(occurrence.entity);
					if (! spellings.contains(occurrence.label))
						spellings.append(occurrence.label);
					if (! places.contains(occurrence.place))
						places.append(occurrence.place);
				}
				if (entities.size() < 2) continue;
				std::sort(spellings.begin(), spellings.end());
				std::sort(places.begin(), places.end());
				Group group {
					kind,
					spellings.join(QStringLiteral(", ")),
					places.join(QStringLiteral(", ")),
					it.value(),
					int(entities.size()),
					parts ? parts->value(it.key()) : QStringList()};
				std::sort(
					group.occurrences.begin(),
					group.occurrences.end(),
					[project](const Occurrence& a, const Occurrence& b)
					{
						const int af = project->folioIndex(diagramOf(a.item));
						const int bf = project->folioIndex(diagramOf(b.item));
						if (af != bf) return af < bf;
						const QPointF ap = a.item->sceneBoundingRect().center();
						const QPointF bp = b.item->sceneBoundingRect().center();
						if (ap.y() != bp.y()) return ap.y() < bp.y();
						if (ap.x() != bp.x()) return ap.x() < bp.x();
						return a.entity < b.entity;
					});
				result.append(group);
			}
		}

		// A device drawn again on a cabinet layout is the device of the
		// schematic: its drawing there takes the entity of the one wired
		// device of that label. Not when another
		// symbol of the label is on a schematic too, nor when one layout
		// shows the label twice, nor when the part numbers differ.
		void joinLayoutViews(
			QVector<Occurrence>& occurrences,
			const QSet<int>&	 wired_devices,
			const QSet<int>&	 views)
		{
			QSet<int>			 entities;
			QHash<Diagram*, int> view_on;
			QString				 part;
			int					 drawn = 0;
			for (const Occurrence& occurrence : std::as_const(occurrences))
			{
				if (! occurrence.part.isEmpty())
				{
					if (! part.isEmpty() && part != occurrence.part) return;
					part = occurrence.part;
				}
				if (views.contains(occurrence.entity))
				{
					Diagram* folio = diagramOf(occurrence.item);
					if (view_on.value(folio, occurrence.entity)
						!= occurrence.entity)
						return;
					view_on.insert(folio, occurrence.entity);
					continue;
				}
				entities.insert(occurrence.entity);
				drawn = occurrence.entity;
			}
			// A terminal block on a potential (negative) is wired
			if (entities.size() != 1
				|| (drawn > 0 && ! wired_devices.contains(drawn)))
				return;
			for (Occurrence& occurrence : occurrences) occurrence.entity = drawn;
		}

		// The cabinet layout of a folio: all of it when the folio is marked
		// as one, else its mounting surfaces.
		struct Layout
		{
			bool				 whole = false;
			QList<QetShapeItem*> surfaces;

			bool holds(Element* symbol) const
			{
				if (whole) return true;
				for (QetShapeItem* surface : surfaces)
					if (surface->sceneBoundingRect().contains(
							PanelLayout::deviceRect(
								symbol,
								surface->panelData().mm_per_unit)
								.center()))
						return true;
				return false;
			}
		};

	} // namespace

	QVector<Group> find(
		QETProject*			project,
		Qt::CaseSensitivity sensitivity,
		ComponentRule		rule,
		SignalScope			scope)
	{
		QVector<Group> result;
		if (! project) return result;

		// Build every folio first: both report links and device relationships
		// may point at symbols on a folio which has never been displayed.
		const auto			  diagrams = project->diagrams();
		const QSet<Diagram*>  active_diagrams(diagrams.begin(), diagrams.end());
		Labels				  signal_labels, components;
		QSet<Conductor*>	  visited_wires;
		QSet<Element*>		  visited_elements;
		QHash<Terminal*, int> potential_of;
		int					  potential = 0, device = 0;
		struct TerminalSymbol
		{
			Occurrence occurrence;
			QList<int> potentials;
			// The terminal it draws, when several symbols draw it.
			RealTerminal* block = nullptr;
		};
		QHash<QString, QVector<TerminalSymbol>>	 terminal_symbols;
		QHash<Diagram*, autonum::FormulaContext> folio_variables;
		QHash<Diagram*, QList<const StructureBoxItem*>> folio_boxes;
		// The devices with a wire, and those without, wholly on cabinet layouts
		QSet<int>				wired_devices, views;
		QHash<Diagram*, Layout> layouts;
		for (Diagram* diagram : diagrams)
			layouts.insert(
				diagram,
				{diagram->cabinetLayoutEnabled(),
				 PanelLayout::surfaces(diagram)});
		const auto placeOf = [&folio_boxes](Element* symbol)
		{
			Diagram* folio = symbol->diagram();
			auto	 boxes = folio_boxes.constFind(folio);
			if (boxes == folio_boxes.constEnd())
				boxes = folio_boxes.insert(folio, StructureBoxItem::boxesOf(folio));
			return place(symbol, *boxes);
		};
		for (Diagram* diagram : diagrams)
		{
			for (Conductor* wire : diagram->conductors())
			{
				// The number of a pipe line is shared by its pipes: no wire
				// number, never a duplicate.
				if (! isElectrical(wire)) continue;
				if (visited_wires.contains(wire)) continue;
				++potential;
				// QET follows actual terminals, function separation and linked
				// folio-report arrows; the name alone never connects two
				// signals.
				const auto connected = connectedConductors(
					wire,
					active_diagrams,
					potential,
					potential_of);
				visited_wires.unite(connected);
				for (Conductor* part : connected)
				{
					const ConductorProperties properties = part->properties();
					if (properties.type != ConductorProperties::Multi) continue;
					Diagram* folio = part->diagram();
					if (! folio_variables.contains(folio))
						folio_variables.insert(folio, folioVariables(folio));
					const QString label = identifier(displayedLabel(
						part,
						properties,
						folio_variables.value(folio)));
					if (label.isEmpty()) continue;
						// Per plant: the number is the folio's plant's, as a
						// symbol's place is its plant and location
					QString plant;
					if (scope == SignalScope::Plant) {
						plant = folio_variables.value(folio).plant.trimmed();
						if (! plant.isEmpty() && ! plant.startsWith(QLatin1Char('=')))
							plant.prepend(QLatin1Char('='));
					}
					signal_labels[plant + QLatin1Char('\x1f') + key(label, sensitivity)]
						.append({part, label, potential, plant});
				}
			}
			for (Element* element : diagram->elements())
			{
				if (visited_elements.contains(element)) continue;
				++device;
				bool wired = false, on_layout = true;
				// A linked device is where its master is, whichever folio
				// shows its contacts.
				QString				device_place = placeOf(element);
				QVector<Occurrence> parts;
				QList<Element*>		pending {element};
				while (! pending.isEmpty())
				{
					Element* part = pending.takeLast();
					if (visited_elements.contains(part)
						|| ! active_diagrams.contains(part->diagram()))
						continue;
					visited_elements.insert(part);
					pending.append(part->linkedElements());
					on_layout = on_layout
						&& layouts.value(part->diagram()).holds(part);
					wired |= ! part->conductors().isEmpty();
					if (part->linkType() & Element::Master)
						device_place = placeOf(part);
					// Traverse even excluded masters: their contacts still
					// represent one device. Only the excluded symbol's own
					// occurrence is omitted.
					if (part->linkType()
						& (Element::AllReport | Element::ConductorDefinition))
						continue;
					const auto info = part->elementInformations();
					if (QET::infoFlagIsTrue(
							info.value(QStringLiteral("exclude_from_bom"))
								.toString()))
						continue;
						//The ID of the device it waits for, not one of its own
					if (DeviceById::holdsKeptId(part)) continue;
					const QString label = identifier(displayedLabel(part));
					if (label.isEmpty()) continue;
					if (part->linkType() & Element::Terminale)
					{
						QList<int> potentials;
						for (Terminal* terminal : part->terminals())
							if (potential_of.contains(terminal))
								potentials.append(potential_of.value(terminal));
						// The symbols joined as one terminal (#2136) are one
						// component, wired or not.
						auto*	   symbol = qobject_cast<TerminalElement*>(part);
						const auto real	  = symbol ? symbol->realTerminal() :
													 QSharedPointer<RealTerminal>();
						const auto head	  = real ? real->blockHead() : real;
						RealTerminal* block =
							head && ! head->joinedDrawings().isEmpty() ?
								head.data() :
								nullptr;
						if (block && potentials.isEmpty())
							potentials.append(++potential);
						if (! potentials.isEmpty())
						{
							const QString where = placeOf(part);
							terminal_symbols
								[componentKey(where, label, sensitivity)]
									.append(
										{{part, label, 0, where},
										 potentials,
										 block});
							continue;
						}
					}
					parts.append(
						{part,
						 label,
						 device,
						 QString(),
						 info.value(QStringLiteral("manufacturer_reference"))
							 .toString()
							 .trimmed()});
				}
				if (wired) wired_devices.insert(device);
				else if (on_layout) views.insert(device);
				for (Occurrence& occurrence : parts)
				{
					occurrence.place = device_place;
					components[componentKey(
								   device_place,
								   occurrence.label,
								   sensitivity)]
						.append(occurrence);
				}
			}
		}
		// A terminal block, splice or earth symbol drawn several times names
		// a connection point: its drawings sharing a potential are one
		// component. A terminal with function separation spans the potentials
		// of its sides; only drawings with the same label are joined.
		for (auto it = terminal_symbols.cbegin(); it != terminal_symbols.cend();
			 ++it)
		{
			QHash<int, int> parent;
			const auto		root = [&parent](int id)
			{
				while (parent.value(id, id) != id) id = parent.value(id);
				return id;
			};
			QHash<RealTerminal*, int> block_of;
			for (const TerminalSymbol& symbol : it.value())
			{
				for (int id : symbol.potentials)
					parent.insert(root(id), root(symbol.potentials.first()));
				if (! symbol.block) continue;
				const int id = symbol.potentials.first();
				if (block_of.contains(symbol.block))
					parent.insert(root(id), root(block_of.value(symbol.block)));
				else
					block_of.insert(symbol.block, id);
			}
			for (TerminalSymbol symbol : it.value())
			{
				// Negative: never equal to a device number.
				symbol.occurrence.entity = -1 - root(symbol.potentials.first());
				components[it.key()].append(symbol.occurrence);
			}
		}
		// Symbols each drawing another part of one device type are one
		// device: a lit button and its lamp. Two drawing the same part, or
		// naming different part numbers, still clash. The types are looked
		// at only when labels clash and a symbol has one.
		QVector<DeviceTypeCheck::Device> devices;
		bool							 devices_read = false;
		for (auto it = components.begin(); it != components.end(); ++it)
		{
			QSet<int> entities;
			bool	  typed = false;
			for (const Occurrence& occurrence : std::as_const(it.value()))
			{
				entities.insert(occurrence.entity);
				auto* symbol = qobject_cast<Element*>(occurrence.item.data());
				typed = typed
						|| (symbol
							&& ! DeviceTypeCheck::typeNameOf(
									 symbol->elementInformations())
									 .isEmpty());
			}
			if (entities.size() < 2 || ! typed) continue;
			if (! devices_read) devices = DeviceTypeCheck::checkBuilt(project);
			devices_read = true;
			for (const DeviceTypeCheck::Device& device :
				 std::as_const(devices))
			{
				QSet<int>	  same;
				QSet<int>	  beyond;
				QSet<QString> parts;
				for (const Occurrence& occurrence : std::as_const(it.value()))
				{
					const int i = device.symbols.indexOf(
						qobject_cast<Element*>(occurrence.item.data()));
					if (i < 0 || occurrence.entity < 0) continue;
					// A second coil is a second contactor, whatever its
					// contacts draw; an added contact block is not
					if (device.drawn.value(i) == DeviceTypeCheck::Beyond
						&& device.symbols.at(i)->linkType() != Element::Slave)
						beyond.insert(occurrence.entity);
					if (device.drawn.value(i, -1) < 0) continue;
					same.insert(occurrence.entity);
					if (! occurrence.part.isEmpty())
						parts.insert(occurrence.part);
				}
				same.subtract(beyond);
				if (same.size() < 2 || parts.size() > 1) continue;
				const int first = *std::min_element(same.cbegin(), same.cend());
				for (Occurrence& occurrence : it.value())
					if (same.contains(occurrence.entity))
						occurrence.entity = first;
			}
		}
		// One designation, one device: the drawings nothing links agree to
		// be one, unless two of them name different part numbers. Terminal
		// blocks (negative entities) keep their potentials.
		QHash<QString, QStringList> disagreeing;
		if (rule == ComponentRule::SameDesignation)
		{
			for (auto it = components.begin(); it != components.end(); ++it)
			{
				QStringList parts;
				int			first = 0;
				for (const Occurrence& occurrence : it.value())
				{
					if (occurrence.entity < 0) continue;
					if (! first) first = occurrence.entity;
					if (! occurrence.part.isEmpty()
						&& ! parts.contains(occurrence.part))
						parts.append(occurrence.part);
				}
				if (parts.size() > 1)
				{
					std::sort(parts.begin(), parts.end());
					disagreeing.insert(it.key(), parts);
					continue;
				}
				for (Occurrence& occurrence : it.value())
					if (occurrence.entity >= 0) occurrence.entity = first;
			}
		}
		else
			for (auto it = components.begin(); it != components.end(); ++it)
				joinLayoutViews(it.value(), wired_devices, views);
		appendGroups(result, Kind::Signal, signal_labels, project);
		appendGroups(result, Kind::Component, components, project, &disagreeing);
		return result;
	}

	namespace
	{

		// A wire of a potential and the number it shows, as key() gives it
		struct Numbered
		{
			Conductor*			wire;
			ConductorProperties properties;
			QString				shown;
		};

		// The numbers of a potential whose wires do not all show the same,
		// as they are written; empty when they are one number after all:
		// one formula reads on every wire's folio what that wire shows.
		QStringList writtenNumbers(
			const QVector<Numbered>&						numbered,
			const QHash<Diagram*, autonum::FormulaContext>& folios,
			Qt::CaseSensitivity								sensitivity)
		{
			// A folio which leaves its own variables as they are written
			autonum::FormulaContext no_folio;
			no_folio.folio		 = QStringLiteral("%F");
			no_folio.folio_title = QStringLiteral("%T");
			no_folio.folio_index = -1000;
			no_folio.folio_total = -1000;
			no_folio.plant		 = QStringLiteral("%M");
			no_folio.locmach	 = QStringLiteral("%LM");
			no_folio.project_properties =
				folios.value(numbered.first().wire->diagram())
					.project_properties;

			// Each formula once, by its text with the wire's own variables
			QMap<QString, const Numbered*>	formulas;
			QSet<QPair<QString, Diagram*>>	used;
			QHash<Conductor*, QString>		own;
			for (const Numbered& number : numbered)
			{
				if (number.properties.m_formula.isEmpty()) continue;
				const QString formula = key(
					formulaLabel(number.wire, number.properties, no_folio),
					sensitivity);
				formulas.insert(formula, &number);
				used.insert({formula, number.wire->diagram()});
				own.insert(number.wire, formula);
			}

			QHash<QPair<QString, Diagram*>, QString> texts;
			const auto reads = [&](const QString&  formula,
								   const Numbered& number)
			{
				const auto on_folio =
					qMakePair(formula, number.wire->diagram());
				// A typed number is the formula's where a wire of that
				// formula shows it too, not where one would show it
				if (number.properties.m_formula.isEmpty()
					&& ! used.contains(on_folio))
					return false;
				auto text = texts.constFind(on_folio);
				if (text == texts.constEnd())
				{
					const Numbered* of = formulas.value(formula);
					text			   = texts.insert(
						  on_folio,
						  key(formulaLabel(
								  of->wire,
								  of->properties,
								  folios.value(on_folio.second)),
							  sensitivity));
				}
				return *text == number.shown;
			};

			QSet<QString> written;
			for (const Numbered& number : numbered)
			{
				// Its own formula first: which others read the same there
				// depends on how the folios are numbered
				QStringList candidates = formulas.keys();
				const auto	own_one	   = own.constFind(number.wire);
				if (own_one != own.constEnd()) candidates.prepend(*own_one);
				QString as = number.shown;
				for (const QString& formula : std::as_const(candidates))
					if (reads(formula, number))
					{
						// No typed text starts with this character
						as = QChar(0x1F) + formula;
						break;
					}
				written.insert(as);
			}
			for (auto it = formulas.cbegin(); it != formulas.cend(); ++it)
				if (std::all_of(
						numbered.cbegin(),
						numbered.cend(),
						[&](const Numbered& number)
						{ return reads(it.key(), number); }))
					return {};
			QStringList sorted(written.cbegin(), written.cend());
			std::sort(sorted.begin(), sorted.end());
			return sorted;
		}

	} // namespace

	QVector<Group> severalNumbers(
		QETProject*			project,
		Qt::CaseSensitivity sensitivity)
	{
		QVector<Group> result;
		if (! project) return result;

		const auto			   diagrams = project->diagrams();
		const QSet<Diagram*>   active_diagrams(diagrams.begin(), diagrams.end());
		QSet<Conductor*>	   visited_wires;
		QHash<Terminal*, int>  potential_of;
		QHash<Diagram*, autonum::FormulaContext> folio_variables;
		int										 potential = 0;
		for (Diagram* diagram : diagrams)
			folio_variables.insert(diagram, folioVariables(diagram));

		for (Diagram* diagram : diagrams)
		{
			for (Conductor* wire : diagram->conductors())
			{
				if (visited_wires.contains(wire) || ! isElectrical(wire))
					continue;
				const auto connected = connectedConductors(
					wire,
					active_diagrams,
					++potential,
					potential_of,
					true);
				visited_wires.unite(connected);

				QStringList			numbers;
				QVector<Occurrence> occurrences;
				QHash<QString, int> wires_of;
				QList<QUuid>		uuids;
				QVector<Numbered>	numbered;
				QSet<QString>		shown_keys;
				for (Conductor* part : connected)
				{
					uuids.append(part->uuid());
					const ConductorProperties properties = part->properties();
					if (properties.type != ConductorProperties::Multi) continue;
					const QString label = identifier(displayedLabel(
						part, properties, folio_variables[part->diagram()]));
					if (label.isEmpty()) continue;
					numbered.append(
						{part, properties, key(label, sensitivity)});
					shown_keys.insert(numbered.last().shown);
					occurrences.append(
						{part, label, potential, QString(), QString()});
					++wires_of[label];
				}
				if (shown_keys.size() < 2) continue;
				const QStringList written = writtenNumbers(
					numbered, folio_variables, sensitivity);
				if (written.isEmpty()) continue;

				std::sort(
					occurrences.begin(),
					occurrences.end(),
					[project, &wires_of](const Occurrence& a, const Occurrence& b)
					{
							// The number on the fewest wires is the one
							// to look at: it leads a supply of 30 folios
						const int an = wires_of.value(a.label);
						const int bn = wires_of.value(b.label);
						if (an != bn) return an < bn;
						const int af = project->folioIndex(diagramOf(a.item));
						const int bf = project->folioIndex(diagramOf(b.item));
						if (af != bf) return af < bf;
						const QPointF ap = a.item->sceneBoundingRect().center();
						const QPointF bp = b.item->sceneBoundingRect().center();
						if (ap.y() != bp.y()) return ap.y() < bp.y();
						return ap.x() < bp.x();
					});
				Group group {Kind::Signal, QString(), QString(), {}, 1, {}};
				QSet<QString> shown;
				for (const Occurrence& occurrence : std::as_const(occurrences))
				{
					if (! numbers.contains(occurrence.label))
						numbers.append(occurrence.label);
					const QString once =
						QString::number(project->folioIndex(
							diagramOf(occurrence.item)))
						+ QChar(0x1F) + occurrence.label;
					if (shown.contains(once)) continue;
					shown.insert(once);
					group.occurrences.append(occurrence);
				}
				std::sort(numbers.begin(), numbers.end());
				group.label = numbers.join(QStringLiteral(", "));
				std::sort(uuids.begin(), uuids.end());
				group.wires	  = uuids;
				group.written = written;
				result.append(group);
			}
		}
		return result;
	}

} // namespace DuplicateLabels
