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
#include "realterminal.h"
#include "shield/shieldshapeitem.h"
#include "GraphicsItem/terminalstripdrawer.h"
#include "terminalstrip.h"
#include <qetgraphicsitem/terminalelement.h>
#include "physicalterminal.h"
#include "terminalstriplabels.h"
#include <diagram.h>
#include "terminalcolor.h"
#include "terminalcatalog.h"
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminal.h>
#include <qetinformation.h>
#include <diagram.h>
#include <cable/cable.h>
#include <cable/cablemanager.h>
#include <connectionsymbols.h>
#include <qetproject.h>
#include <qetgraphicsitem/structureboxitem.h>

#include <QHash>
#include <QSettings>
#include <QSet>
#include <algorithm>

namespace
{
	Terminal *reachedPin(Terminal *terminal, QSet<Terminal *> &visited);
	QList<Terminal *> coreEnds(Terminal *start, const Conductor *first);

		/// A symbol a wire only runs through: a corner or a connection dot
	bool isPassedThrough(const Element *element)
	{
		return element->isCorner() || element->isShownAsDot()
				|| ConnectionSymbols::isJunction(element->location());
	}

		/**
		 * The side @p conductor is on at the connection point @p pin of a
		 * terminal. A jumper goes from terminal to terminal: a jumper
		 * point wired to a device alone is on the internal side. A
		 * junction or a report it ends at, leading nowhere sure, is no
		 * device.
		 * @param far : where @p conductor ends, when it is the wire past
		 * a junction and not one at the pin itself
		 */
	RealTerminal::Side sideAt(Terminal *pin, const Conductor *conductor,
							  Terminal *far = nullptr)
	{
		const auto side = RealTerminal::sideOf(pin);
		if (side != RealTerminal::Side::Jumper) {
			return side;
		}
			//A core goes where it is named by, also through a report which
			//several cores share
		const auto core = conductor->ownProperties();
		const bool is_core = !core.m_cable_uuid.isNull() && core.m_cable_slot >= 0;
		const auto ends = is_core && !far ? coreEnds(pin, conductor)
										  : QList<Terminal *>();
		if (!ends.isEmpty()) {
			bool device = false;
			for (Terminal *end : ends) {
					//Past a junction symbol of one's own, as the name goes
				QSet<Terminal *> visited;
				const auto type = reachedPin(end, visited)
						->parentElement()->linkType();
				if (type & Element::Terminale) {
					return side;
				}
				device = device || !(type & (Element::Junction | Element::AllReport));
			}
			return device ? RealTerminal::Side::Internal : side;
		}
		if (!far) {
			far = conductor->terminal1 == pin ? conductor->terminal2
											  : conductor->terminal1;
		}
		bool device = false;
		QSet<const Element *> passed;
			//The pin reached, and the wire it was reached by
		QList<QPair<Terminal *, const Conductor *>> pending{{far, conductor}};
		while (!pending.isEmpty()) {
			const auto [pin_, by] = pending.takeFirst();
			QSet<Terminal *> visited;
			Terminal *end = reachedPin(pin_, visited);
			const Element *reached = end ? end->parentElement() : nullptr;
			if (!reached || passed.contains(reached)) {
				continue;
			}
			if (!isPassedThrough(reached)) {
				if (reached->linkType() & Element::Terminale) {
					return side;
				}
				device = device || !(reached->linkType()
						& (Element::Junction | Element::AllReport));
				continue;
			}
			passed.insert(reached);
			for (Terminal *exit : reached->terminals()) {
				for (const Conductor *next : exit->conductors()) {
					const auto other = next->ownProperties();
						//Not back the way it came, which past a report is
						//known by its pin only. Another core of the cable
						//is another wire
					if (next == by || (end != pin_ && exit == end)
						|| (!core.m_cable_uuid.isNull()
							&& !other.m_cable_uuid.isNull()
							&& (other.m_cable_uuid != core.m_cable_uuid
								|| other.m_cable_slot != core.m_cable_slot))) {
						continue;
					}
					pending.append({next->terminal1 == exit
										? next->terminal2 : next->terminal1,
									next});
				}
			}
		}
		return device ? RealTerminal::Side::Internal : side;
	}

		/// The edge of the drawn strip a side leaves at
	TerminalStripDrawer::Edge edgeOf(RealTerminal::Side side)
	{
		switch (side) {
			case RealTerminal::Side::Automatic:
				return TerminalStripDrawer::Edge::Automatic;
			case RealTerminal::Side::External:
				return TerminalStripDrawer::Edge::Bottom;
			default:
				return TerminalStripDrawer::Edge::Top;
		}
	}

		/**
		 * The cable cores wired to one terminal element, worked out from
		 * the cables of the project (PR #1438). A core knows its
		 * conductor, and CableManager::refreshLabels() writes the cable
		 * and the core into the properties of that conductor, so reading
		 * the conductors of the element is enough.
		 * Each pair is (cable designation, core colour or number).
		 */
	QVector<TerminalStripDrawer::CableConnection> wiredCores(Element *element)
	{
		QVector<TerminalStripDrawer::CableConnection> cores;
		if (!element || !element->diagram()) {
			return cores;
		}
		const auto project = element->diagram()->project();
		for (const auto terminal : element->terminals())
		{
			for (const auto conductor : terminal->conductors())
			{
				const auto properties = conductor->ownProperties();
				const auto cable = CableManager::cableByUuid(project, properties.m_cable_uuid);
				if (!cable || cable->designation().isEmpty()) {
					continue;
				}
				auto wire = cable->colorOfCore(properties.m_cable_slot);
				if (wire.isEmpty() && properties.m_cable_slot >= 0) {
					wire = QString::number(properties.m_cable_slot + 1);
				}
				const auto edge = project->terminalSides()
						? edgeOf(sideAt(terminal, conductor))
						: TerminalStripDrawer::Edge::Automatic;
				const auto duplicate = std::any_of(cores.cbegin(), cores.cend(),
					[cable, &properties, edge](const auto &core) {
						return core.uuid == cable->uuid()
							&& core.slot == properties.m_cable_slot
							&& core.edge == edge;
					});
				if (!duplicate) {
					cores.append({cable->uuid(), cable->designation(), wire,
								  properties.m_cable_slot, false, edge});
				}
			}
		}
		return cores;
	}

		/**
		 * The cable cores wired to the symbols @p elements, each core
		 * once: those of a level and of the symbols joined to it
		 * (issue #2136)
		 */
	QVector<TerminalStripDrawer::CableConnection> wiredCores(
			const QVector<Element *> &elements)
	{
		QVector<TerminalStripDrawer::CableConnection> cores;
		for (Element *element : elements)
		{
			for (const auto &core : wiredCores(element))
			{
				const auto duplicate = std::any_of(cores.cbegin(), cores.cend(),
					[&core](const auto &other) {
						return other.uuid == core.uuid
								&& other.slot == core.slot
								&& other.edge == core.edge;
					});
				if (!duplicate) {
					cores.append(core);
				}
			}
		}
		return cores;
	}

		/**
		 * The name of the device @p element belongs to, as the folio
		 * shows it: its own label, or -- for a slave, whose label is a
		 * copy of its master's -- that master's, read live through
		 * actualLabel() (@sa Element::actualLabel()).
		 * A contact which keeps no copy of its own shows the
		 * label of the coil it is linked to: the very name its
		 * text shows on the folio (#2063).
		 *
		 * A coil on a folio not built yet (lazy folios) is not linked to
		 * the contact until its folio is built: its label is then read
		 * from the project database, without building it.
		 */
	QString deviceLabel(const Element *element)
	{
		if (!element) {
			return QString();
		}
		const QString own = element->actualLabel();
		if (!own.isEmpty() || element->linkType() != Element::Slave) {
			return own;
		}

		const auto masters = element->linkedElements();
		if (!masters.isEmpty()) {
			return masters.first()->actualLabel();
		}

			//Only a coil which is not built: one which is, and is not
			//linked, was unlinked, and the link rows may not say so yet
		Diagram *diagram = element->diagram();
		QETProject *project = diagram ? diagram->project() : nullptr;
		if (!project || !project->unloadedFolioCount()) {
			return own;
		}
		projectDataBase *data_base = project->dataBase();
		const auto saved = data_base->linkedSymbols(element->uuid());
		if (saved.isEmpty() || !data_base->unbuiltSymbols().contains(saved.first())) {
			return own;
		}
		return data_base->elementLabel(saved.first());
	}

		/**
		 * The pins a wire ending at @p terminal reaches past the folio
		 * reports (cross-references) it runs through: where it really
		 * goes. A dead-end report is left out -- a name of one's own is
		 * no destination, and the way on is looked for at the other
		 * wires of the point. @p visited holds the pins already walked,
		 * so a chain of reports leading back where it came from ends
		 * rather than runs in a circle.
		 */
	void destinationPins(Terminal *terminal, QSet<Terminal *> &visited, QList<Terminal *> &found)
	{
		visited.insert(terminal);
		for (Terminal *pin : linkedReportTerminals(terminal))
		{
			if (!pin || visited.contains(pin)) {
				continue;
			}
			visited.insert(pin);
			for (const Conductor *wire : pin->conductors())
			{
				if (!wire || !wire->terminal1 || !wire->terminal2
					|| wire->medium() != TerminalData::Electrical) {
					continue;
				}
				Terminal *far = wire->terminal1 == pin ? wire->terminal2 : wire->terminal1;
				if (!far || !far->parentElement()) {
					continue;
				}
				if (far->parentElement()->linkType() & Element::AllReport) {
						//The wire runs on into a second report: follow
						//it the same way, to where it really goes
					destinationPins(far, visited, found);
					continue;
				}
				found << far;
			}
		}
	}

		/**
		 * The pin a wire ending at @p terminal really goes to: @p terminal
		 * itself, or what is reached past the junctions and the folio
		 * reports it runs through -- the pin endDesignation() names.
		 * @p visited holds the pins already reached, so a chain of reports
		 * leading back where it came from ends rather than runs in a
		 * circle.
		 */
	Terminal *reachedPin(Terminal *terminal, QSet<Terminal *> &visited)
	{
		Element *element = terminal ? terminal->parentElement() : nullptr;
		if (!element) {
			return terminal;
		}

		if (element->linkType() & Element::AllReport) {
			QList<Terminal *> found;
			destinationPins(terminal, visited, found);
			if (!found.isEmpty()) {
					//One device names the wire, and the first one in the
					//drawing -- the topmost, then the leftmost -- rather
					//than the first one in the file: the name stays the
					//same when the file is written again
				std::stable_sort(found.begin(), found.end(),
								 [](const Terminal *a, const Terminal *b) {
					const QPointF pa{a->scenePos()}, pb{b->scenePos()};
					return pa.y() != pb.y() ? pa.y() < pb.y() : pa.x() < pb.x();
				});
				return reachedPin(found.first(), visited);
			}
				//Nothing at the far side -- not linked, or linked to a
				//symbol which carries no wire of its own: the report is
				//named by what it is, as it always was
		}

		if (element->linkType() & Element::Junction) {
			const auto reached = endsPastJunctions(terminal);
				//Where the chain says the wire goes on to, and on through
				//a second junction in the way: every wire on that one
				//connection is the same node, so the first of them names
				//it. Nothing comes back when the chain does not say -- a
				//junction with more than one way on and no source set --
				//and then the junction is named by what it is rather than
				//by a guess (#1500)
			if (!reached.isEmpty()) {
				return reachedPin(reached.first(), visited);
			}
		}
		return terminal;
	}

		/**
		 * What the far end of a wire standing at @p terminal is called:
		 * a terminal of a strip by its strip and its position on it
		 * ("X1:7"), anything else by its element and its terminal
		 * ("K1:A1").
		 *
		 * A wire ending on a junction is named by what the junction leads
		 * to instead: the junction is a connection point on the wire, so it
		 * is never where the wire is going (#1500). The same holds for a
		 * folio report (cross-reference): the wire is named by what it
		 * reaches at the far side of the linked report, the first device
		 * in the drawing there (reachedPin()).
		 */
	QString endDesignation(Terminal *terminal)
	{
		QSet<Terminal *> visited;
		terminal = reachedPin(terminal, visited);
		if (!terminal) {
			return QString();
		}
		Element *element = terminal->parentElement();
		if (!element) {
			return QString();
		}

		auto *terminal_element = qobject_cast<TerminalElement *>(element);
		if (terminal_element)
		{
				//A terminal says it in its own label -- the very number
				//the strip draws on it ("X3:29"). The position it stands
				//at is a different numbering, which runs out of step with
				//the labels as soon as one of them is reordered, so it is
				//only used for a terminal which has no label at all.
				//Taken as it stands: it is the very thing the strip
				//writes in the box of this terminal, so the two can
				//never disagree about which terminal is meant
			const QString own = element->actualLabel();
			if (!own.isEmpty()) {
				return own;
			}

			if (TerminalStrip *strip = terminal_element->parentTerminalStrip())
			{
				const auto real = terminal_element->realTerminal();
				const auto physical = real ? real->physicalTerminal() : nullptr;
				const QString number = physical
					? QString::number(physical->pos() + 1) : QString();
				if (!strip->name().isEmpty() && !number.isEmpty()) {
					return strip->name() + QLatin1Char(':') + number;
				}
				if (!number.isEmpty()) {
					return number;
				}
			}
		}

		const QString name = terminal->name();
		QString label = deviceLabel(element);
		if (label.isEmpty()) {
			return name;
		}
		if (name.isEmpty()) {
			return label;
		}
		return label + QLatin1Char(':') + name;
	}

	// Follow a core past reports and wire junctions, stopping at devices.
	// A report shared by several cores must keep its cable and slot.
	// Returns the pins it ends at.
	QList<Terminal *> coreEnds(Terminal *start, const Conductor *first)
	{
		QList<Terminal *> ends;
		const auto reference = first->ownProperties();
		struct Step {
			Terminal *pin;
			bool through_report;
		};
		QList<Step> pending;
		QSet<Terminal *> visited{start};
		QSet<const Conductor *> walked;
		const auto cross = [&](const Conductor *wire, Terminal *pin) {
			if (walked.contains(wire)) return;
			walked.insert(wire);
			auto *other = wire->terminal1 == pin ? wire->terminal2
												: wire->terminal1;
			if (other) pending.append({other, false});
		};
		cross(first, start);
		while (!pending.isEmpty()) {
			const auto step = pending.takeLast();
			auto *pin = step.pin;
			auto *element = pin->parentElement();
			if (!element || visited.contains(pin)) continue;
			visited.insert(pin);

			const bool report = element->linkType() & Element::AllReport;
			if (report && !step.through_report) {
				for (auto *other : linkedReportTerminals(pin)) {
					pending.append({other, true});
				}
				continue;
			}
			if (!report && !element->isCorner() && !element->isShownAsDot()
				&& !ConnectionSymbols::isJunction(element->location())) {
				ends.append(pin);
				continue;
			}

			const auto exits = report ? QList<Terminal *>{pin}
									  : element->terminals();
			for (auto *exit : exits) {
				for (auto *wire : exit->conductors()) {
					if (wire->medium() != TerminalData::Electrical) continue;
					const auto properties = wire->ownProperties();
					const bool same_core = !reference.m_cable_uuid.isNull()
						&& properties.m_cable_uuid == reference.m_cable_uuid
						&& reference.m_cable_slot >= 0
						&& properties.m_cable_slot == reference.m_cable_slot;
					const bool ordinary_wire = properties.m_cable_uuid.isNull()
						&& properties.m_cable.isEmpty();
					if (same_core || (!report && ordinary_wire)) {
						cross(wire, exit);
					}
				}
			}
		}
		return ends;
	}
	QStringList namesOf(const QList<Terminal *> &ends)
	{
		QStringList names;
		for (auto *end : ends) {
			const QString target = endDesignation(end);
			if (!target.isEmpty() && !names.contains(target)) {
				names.append(target);
			}
		}
		names.sort();
		return names;
	}

	// The devices a core goes to. Not back into the wiring of strip.
	QStringList coreDestinations(Terminal *start, const Conductor *first,
								 const TerminalStrip *strip)
	{
		auto ends = coreEnds(start, first);
		ends.removeIf([strip](const Terminal *end) {
			const auto *terminal = qobject_cast<const TerminalElement *>(
						end->parentElement());
			return terminal && strip && terminal->parentTerminalStrip() == strip;
		});
		return namesOf(ends);
	}


		/**
		 * Whether @p properties says the conductor is a core of a cable:
		 * the reference the cable gave it, or -- in the projects saved
		 * before that reference existed -- the text of the cable field,
		 * which is generated from the cable and never typed in.
		 */
	bool isCableCore(const ConductorProperties &properties)
	{
		return !properties.m_cable_uuid.isNull()
			|| !properties.m_cable.isEmpty();
	}

		/**
		 * Whether @p conductor is a wire of its own: electrical, and no
		 * core of a cable. A signal line drawn to a terminal is no wire
		 * of the strip.
		 */
	bool isOwnWire(const Conductor *conductor)
	{
		return conductor->medium() == TerminalData::Electrical
			&& !isCableCore(conductor->ownProperties());
	}

		/**
		 * The wires of @p element which are no core of a cable: a cable
		 * says where its cores go and what they are made of itself, and
		 * is drawn under the strip with the rest of the cable. Every
		 * terminal of the element may carry one, so a terminal with a
		 * twin sleeve comes back with two of them.
		 */
	QList<Conductor *> ownWiresOf(Element *element)
	{
		QList<Conductor *> wires;
		if (!element) {
			return wires;
		}
		for (const auto terminal : element->terminals())
		{
			for (const auto conductor : terminal->conductors())
			{
				if (isOwnWire(conductor)) {
					wires << conductor;
				}
			}
		}
		return wires;
	}

		/**
		 * What @p conductor is made of, in the order type, colour and
		 * section, the empty ones left out.
		 */
	QStringList definitionOf(const Conductor *conductor)
	{
		const ConductorProperties properties = conductor->ownProperties();
		QStringList definition;
		for (const QString &value : {properties.m_conductor_type,
					     properties.m_wire_color,
					     properties.m_wire_section})
		{
			if (!value.isEmpty()) {
				definition << value;
			}
		}
		return definition;
	}
}

/**
 * @brief RealTerminal
 * @param parent_strip : parent terminal strip
 * @param terminal : terminal element (if any) in a folio
 */
RealTerminal::RealTerminal(Element *terminal) :
	m_element(terminal)
{}

/**
 * @brief RealTerminal::createSpare
 * Create a spare terminal (a reserved terminal) : a terminal of a strip
 * which is not drawn on any folio. Its data (label, type, section,
 * width...) are its own, stored with the terminal strip.
 * @param data : the data of the terminal, only the terminal type,
 * function, led and the informations are used.
 * @param uuid : the uuid of the spare terminal
 * @return the new spare terminal, not yet added to a strip
 */
QSharedPointer<RealTerminal> RealTerminal::createSpare(const ElementData &data, const QUuid &uuid)
{
	auto raw_ = new RealTerminal(nullptr);
	raw_->m_spare = true;
	raw_->m_spare_uuid = uuid.isNull() ? QUuid::createUuid() : uuid;
	raw_->m_spare_data.m_type = ElementData::Terminal;
	raw_->m_spare_data.setTerminalType(data.terminalType());
	raw_->m_spare_data.setTerminalFunction(data.terminalFunction());
	raw_->m_spare_data.setTerminalLED(data.terminalLed());
	raw_->m_spare_data.m_informations = data.m_informations;
	return raw_->sharedRef();
}

/**
 * @brief RealTerminal::spareFromXml
 * @param xml_element : a real terminal saved by toXml()
 * @return the spare terminal saved in @a xml_element,
 * or a null pointer if @a xml_element is not a spare terminal.
 */
QSharedPointer<RealTerminal> RealTerminal::spareFromXml(const QDomElement &xml_element)
{
	if (xml_element.tagName() != xmlTagName() ||
		!xml_element.hasAttribute(QStringLiteral("spare_uuid"))) {
		return QSharedPointer<RealTerminal>();
	}

	ElementData data_;
	data_.setTerminalType(ElementData::terminalTypeFromString(
							  xml_element.attribute(QStringLiteral("type"))));
	data_.setTerminalFunction(ElementData::terminalFunctionFromString(
								  xml_element.attribute(QStringLiteral("function"))));
	data_.setTerminalLED(QET::infoFlagIsTrue(xml_element.attribute(QStringLiteral("led"))));
	data_.m_informations.fromXml(xml_element.firstChildElement(QStringLiteral("informations")),
								 QStringLiteral("information"));

	return createSpare(data_, QUuid(xml_element.attribute(QStringLiteral("spare_uuid"))));
}

/**
 * @brief RealTerminal::isSpare
 * @return true if this terminal is a spare terminal, not drawn on any folio
 * @sa createSpare
 */
bool RealTerminal::isSpare() const {
	return m_spare;
}

/**
 * @brief RealTerminal::spareData
 * @return the data of this spare terminal, an empty ElementData
 * if this terminal is not a spare terminal.
 */
ElementData RealTerminal::spareData() const {
	return m_spare_data;
}

/**
 * @brief RealTerminal::setSpareData
 * Set the data of this spare terminal (nothing is done if this terminal
 * is not a spare terminal) and tell the strip, so that it is redrawn.
 * @param data
 */
void RealTerminal::setSpareData(const ElementData &data)
{
	if (!m_spare) {
		return;
	}
	m_spare_data.setTerminalType(data.terminalType());
	m_spare_data.setTerminalFunction(data.terminalFunction());
	m_spare_data.setTerminalLED(data.terminalLed());
	m_spare_data.m_informations = data.m_informations;

	if (auto strip_ = parentStrip()) {
		strip_->terminalDataChanged();
	}
}

/**
 * @brief RealTerminal::hasData
 * @return true if this terminal has data : it is linked to an element,
 * or it is a spare terminal.
 */
bool RealTerminal::hasData() const {
	return m_spare || !m_element.isNull();
}

/**
 * @brief RealTerminal::terminalData
 * @return the data of this terminal : the data of its element,
 * or its own data if it is a spare terminal.
 */
ElementData RealTerminal::terminalData() const
{
	if (m_spare) {
		return m_spare_data;
	}
	if (m_element) {
		return m_element->elementData();
	}
	return ElementData();
}

RealTerminal::~RealTerminal()
{
	if (m_physical_terminal) {
		m_physical_terminal->removeTerminal(sharedRef());
	}
}

/**
 * @brief RealTerminal::sharedRef
 * @return a QSharedPointer of this
 */
QSharedPointer<RealTerminal> RealTerminal::sharedRef()
{
	QSharedPointer<RealTerminal> this_shared(this->weakRef());
	if (this_shared.isNull())
	{
		this_shared = QSharedPointer<RealTerminal>(this);
		m_this_weak = this_shared.toWeakRef();
	}

	return this_shared;
}

/**
 * @brief RealTerminal::sharedRef
 * @return a shared reference of this, not that because
 * this method is const, the shared reference can be null if not already
 * used in another part of the code.
 */
QSharedPointer<RealTerminal> RealTerminal::sharedRef() const {
	return QSharedPointer<RealTerminal>(m_this_weak);
}

/**
 * @brief RealTerminal::weakRef
 * @return a QWeakPointer of this, weak pointer can be bull
 */
QWeakPointer<RealTerminal> RealTerminal::weakRef() {
	return m_this_weak;
}

/**
 * @brief toXml
 * @param parent_document
 * @return this real terminal to xml
 */
QDomElement RealTerminal::toXml(QDomDocument &parent_document) const
{
	auto root_elmt = parent_document.createElement(this->xmlTagName());
	if (m_spare)
	{
			//A spare terminal is on no folio : its data are saved here
		root_elmt.setAttribute(QStringLiteral("spare_uuid"), m_spare_uuid.toString());
		root_elmt.setAttribute(QStringLiteral("type"), ElementData::terminalTypeToString(m_spare_data.terminalType()));
		root_elmt.setAttribute(QStringLiteral("function"), ElementData::terminalFunctionToString(m_spare_data.terminalFunction()));
		if (m_spare_data.terminalLed()) {
			root_elmt.setAttribute(QStringLiteral("led"), QStringLiteral("true"));
		}
		auto xml_info = parent_document.createElement(QStringLiteral("informations"));
		m_spare_data.m_informations.toXml(xml_info, QStringLiteral("information"));
		root_elmt.appendChild(xml_info);
	}
	else if (m_element) {
		root_elmt.setAttribute(QStringLiteral("element_uuid"), m_element->uuid().toString());
	}

		//The stage chosen by hand, when there is one: terminals written
		//before it existed keep the number of their position
	if (m_stage >= 0) {
		root_elmt.setAttribute(QStringLiteral("stage"), QString::number(m_stage));
	}

	return root_elmt;
}

/**
 * @brief RealTerminal::setPhysicalTerminal
 * Set the parent physical terminal of this real terminal
 * @param phy_t
 */
void RealTerminal::setPhysicalTerminal(const QSharedPointer<PhysicalTerminal> &phy_t) {
	m_physical_terminal = phy_t;
		//Every way into or out of a strip comes here: the terminal may now
		//head, or no longer head, a strip on its folio
	if (m_element && m_element->diagram())
		TerminalStripLabels::schedule(m_element->diagram());
	if (auto *terminal = qobject_cast<TerminalElement *>(m_element.data()))
		terminal->terminalStripChanged();
}

/**
* @brief parentStrip
* @return parent terminal strip or nullptr
*/
TerminalStrip *RealTerminal::parentStrip() const noexcept {
	if (m_physical_terminal) {
		return m_physical_terminal->terminalStrip();
	} else {
		return nullptr;
	}
}

/**
 * @brief RealTerminal::physicalTerminal
 * @return The parent physical terminal of this terminal.
 * The returned QSharedPointer can be null
 */
QSharedPointer<PhysicalTerminal> RealTerminal::physicalTerminal() const noexcept{
	return m_physical_terminal;
}

/**
 * @brief RealTerminal::level
 * @return
 */
int RealTerminal::level() const
{
	if (m_physical_terminal &&
		sharedRef()) {
			//A further drawing of a level is on that level
		return m_physical_terminal->levelOf(blockHead());
	}

	return -1;
}

/**
 * @brief RealTerminal::stage
 * @return the stage of the terminal within its block, or its position
 * in the block when no stage was chosen yet. A further drawing of a
 * level is at the stage of that level.
 */
int RealTerminal::stage() const
{
	if (isJoinedDrawing()) {
		return blockHead()->stage();
	}
	return m_stage >= 0 ? m_stage : level();
}

/**
 * @brief RealTerminal::setStage
 * Give the terminal its \p stage within its block
 * @param stage : -1 takes the stage away, the position is the number again
 */
void RealTerminal::setStage(int stage)
{
	m_stage = stage;
}

/**
 * @brief RealTerminal::hasStage
 * @return true when a stage was chosen for this terminal
 */
bool RealTerminal::hasStage() const
{
	return m_stage >= 0;
}

/**
 * @brief label
 * @return the label of this real terminal
 */
QString RealTerminal::label() const {
	if (m_spare) {
		return m_spare_data.m_informations.value(QStringLiteral("label")).toString();
	} else if (!m_element.isNull()) {
		return m_element->actualLabel();
	} else {
		return QLatin1String();
	}
}

/**
 * @brief planXrefLabel
 * @param folio
 * @return the label the project of @a folio has set for the
 * cross-references of its terminal plans, empty for none
 */
static QString planXrefLabel(const Diagram *folio)
{
	return folio && folio->project()
			? folio->project()->projectPropertiesHandler()
			  .terminalStripLayoutHandler().defaultLayout()->m_xref_label
			: QString();
}

/**
 * @brief RealTerminal::planXref
 * @param element
 * @param seen_from the folio the text is written on, nullptr for none
 * @return the cross-reference to @a element as the terminal plans of its
 * project write it: with the label set for them, else as "3-B2"
 */
QString RealTerminal::planXref(const Element *element, const Diagram *seen_from)
{
	Diagram *folio = element ? element->diagram() : nullptr;
	if (!folio) {
		return QString();
	}
	const QString label = planXrefLabel(folio);
	if (label.isEmpty()) {
		return autonum::AssignVariables::genericXref(element);
	}
	autonum::sequentialNumbers no_numbers;
	return autonum::AssignVariables::formulaToLabel(
				label, no_numbers, folio, element, nullptr, seen_from);
}

/**
 * @brief RealTerminal::Xref
 * @param seen_from the folio the text is written on, nullptr for none
 * @return Convenient method to get the XRef
 * formatted to string (@sa planXref())
 */
QString RealTerminal::Xref(const Diagram *seen_from) const
{
	return planXref(m_element.data(), seen_from);
}

/**
 * @brief RealTerminal::drawingPlace
 * @return where the symbol of this terminal is, to be shown on another
 * folio: "3-B2", but a folio whose number is left empty is named by its
 * place in the project, as a position alone says nothing there. Empty
 * for a spare terminal, and on a folio taken out of the project (which an
 * undo keeps).
 */
QString RealTerminal::drawingPlace() const
{
	const Diagram *folio = m_element ? m_element->diagram() : nullptr;
	const int index = folio ? folio->folioIndex() : -1;
	if (index < 0) {
		return QString();
	}
	const bool by_number = QSettings().value(
				QStringLiteral("genericpanel/folio"), true).toBool();
	if (by_number && folio->border_and_titleblock.finalfolio().isEmpty()) {
		return QString::number(index + 1)
				+ autonum::AssignVariables::genericXref(m_element.data());
	}
	return autonum::AssignVariables::genericXref(m_element.data());
}

/**
 * @brief RealTerminal::cable
 * @return The name of the cable (hose) connected to this terminal.
 * The value is stored in the informations of the element.
 */
QString RealTerminal::cable() const
{
	const auto cores = wiredCores(wiredElements());
	if (!cores.isEmpty())
	{
		QStringList cables;
		for (const auto &core : cores) {
			if (!cables.contains(core.name)) {
				cables.append(core.name);
			}
		}
		return cables.join(QStringLiteral(", "));
	}

	if (const auto *screen = shieldCable()) return screen->designation();
	if (hasData()) {
		return terminalData().m_informations.value(cableInfoKey()).toString();
	}
	return QString();
}

/**
 * @brief RealTerminal::cableIsAutomatic
 * @return true when the cable and the core of this terminal come from
 * a cable of the project wired to it, false when they are the values
 * typed in by the user in the terminal strip editor.
 */
bool RealTerminal::cableIsAutomatic() const {
	return !wiredCores(wiredElements()).isEmpty();
}

/**
 * @brief RealTerminal::cableWire
 * @return The color / number of the wire of the cable, connected to this terminal.
 */
QString RealTerminal::cableWire() const
{
	const auto cores = wiredCores(wiredElements());
	if (!cores.isEmpty())
	{
		QStringList wires;
		QList<QPair<QUuid, int>> named;
		for (const auto &core : cores) {
				//A core on two sides is one core
			if (named.contains({core.uuid, core.slot})) {
				continue;
			}
			named.append({core.uuid, core.slot});
			wires.append(core.wire);
		}
		return wires.join(QStringLiteral(", "));
	}

	if (shieldCable()) return {};
	if (hasData()) {
		return terminalData().m_informations.value(cableWireInfoKey()).toString();
	}
	return QString();
}

QStringList RealTerminal::cableDetails(const QUuid &cable_uuid) const
{
	auto *strip = parentStrip();
	if (cable_uuid.isNull() || !strip || !strip->project()) {
		return {};
	}
	const auto *cable = CableManager::cableByUuid(strip->project(), cable_uuid);
	return cable ? cable->details() : QStringList();
}

QStringList RealTerminal::cableCoreTargets(const QString &cable_name,
										  const QUuid &cable_uuid,
										  int slot) const
{
	QStringList lines;
	auto *strip = parentStrip();
	if (!m_element || !strip || !strip->project()) return lines;
	QVector<Terminal *> pins;
	for (Element *element : wiredElements()) {
		pins.append(element->terminals().toVector());
	}
	for (auto *pin : std::as_const(pins)) {
		for (auto *wire : pin->conductors()) {
			const auto properties = wire->ownProperties();
			const auto *cable = CableManager::cableByUuid(
				strip->project(), properties.m_cable_uuid);
			if (!cable || (cable_uuid.isNull()
				? cable->designation() != cable_name
				: cable->uuid() != cable_uuid)
				|| (slot >= 0 && properties.m_cable_slot != slot)) continue;

			QString core = cable->colorOfCore(properties.m_cable_slot);
			if (core.isEmpty() && properties.m_cable_slot >= 0) {
				core = QString::number(properties.m_cable_slot + 1);
			}
			if (core.isEmpty()) continue;
			for (const auto &target : coreDestinations(pin, wire, strip)) {
				const QString line = QStringLiteral("%1 \u2192 %2").arg(core, target);
				if (!lines.contains(line)) lines.append(line);
			}
		}
	}
	return lines;
}

QVector<TerminalStripDrawer::CableConnection> RealTerminal::cableConnections() const
{
	return connectionsOf(wiredCores(wiredElements()));
}

/**
 * @brief RealTerminal::ownCableConnections
 * @return cableConnections() of this symbol alone, not of the symbols
 * joined to it
 */
QVector<TerminalStripDrawer::CableConnection>
RealTerminal::ownCableConnections() const
{
	return connectionsOf(wiredCores(m_element.data()));
}

/**
 * @brief RealTerminal::wiredElements
 * @return the symbols whose wires are this terminal's: its own, and on
 * a level drawn on several folios the joined ones too (issue #2136)
 */
QVector<Element *> RealTerminal::wiredElements() const
{
	QVector<Element *> elements_;
	if (m_element) {
		elements_.append(m_element.data());
	}
	if (!isJoinedDrawing()) {
		for (const auto &drawing_ : joinedDrawings()) {
			if (drawing_ && drawing_->element()) {
				elements_.append(drawing_->element());
			}
		}
	}
	return elements_;
}

QVector<TerminalStripDrawer::CableConnection> RealTerminal::connectionsOf(
		QVector<TerminalStripDrawer::CableConnection> cores) const
{
	if (cores.isEmpty() && hasData()) {
		if (const auto *screen = shieldCable())
			return {{screen->uuid(), screen->designation(), {}, -1, true,
					 shieldEdge(screen->uuid())}};
		const auto info = terminalData().m_informations;
		const auto name = info.value(cableInfoKey()).toString();
		if (!name.isEmpty()) {
				//A terminal named by hand as the shield of a cable has
				//no shield cable to say so: the name is all there is
			cores.append({QUuid(), name,
						  info.value(cableWireInfoKey()).toString(), -1,
						  isShield()});
		}
	}
		//A terminal which has its own wires and is also the shield of a
		//cable shows both: the wires, and the stub the shield comes down
		//by. A shield lands on a terminal which is wired too -- without
		//this the ring was only ever drawn for a terminal whose shield
		//cable was all it had
	if (const auto *screen = shieldCable()) {
		const QUuid shield_uuid = screen->uuid();
		bool already = false;
		for (const auto &connection : cores) {
			if (connection.uuid == shield_uuid) {
				already = true;
				break;
			}
		}
		if (!already)
			cores.append({shield_uuid, screen->designation(), {}, -1, true,
						  shieldEdge(shield_uuid)});
	}
	return cores;
}

/**
 * @brief RealTerminal::shieldEdge
 * @param cable : the cable whose shield lands on this terminal
 * @return the edge of the drawn strip the shield comes in at: the one of
 * the cores of that cable on this strip, as they are one cable. With none
 * there, or some on each edge, the side all points of this terminal have.
 */
TerminalStripDrawer::Edge RealTerminal::shieldEdge(const QUuid &cable) const
{
	using TerminalStripDrawer::Edge;
	if (!usesSides()) {
		return Edge::Automatic;
	}
	QList<Edge> edges_;
	if (const auto *strip_ = parentStrip()) {
		for (const auto &terminal_ : strip_->realTerminals()) {
			for (const auto &core_ : wiredCores(terminal_->wiredElements())) {
				if (core_.uuid != cable) {
					continue;
				}
					//With no side it is drawn where *Cable sides* says
				const Edge edge_ = core_.edge != Edge::Automatic ? core_.edge
						: strip_->cableAbove(core_.key()) ? Edge::Top
														  : Edge::Bottom;
				if (!edges_.contains(edge_)) {
					edges_ << edge_;
				}
			}
		}
	}
	if (edges_.size() == 1) {
		return edges_.first();
	}
	edges_.clear();
	for (const Element *element_ : wiredElements()) {
		for (const Terminal *pin_ : element_->terminals()) {
			const Edge edge_ = edgeOf(sideOf(pin_));
			if (!edges_.contains(edge_)) {
				edges_ << edge_;
			}
		}
	}
	return edges_.size() == 1 ? edges_.first() : Edge::Automatic;
}

QUuid RealTerminal::shieldCableUuid() const
{
	const auto *cable = shieldCable();
	return cable ? cable->uuid() : QUuid();
}

Cable *RealTerminal::shieldCable() const
{
	if (!isShield()) return nullptr;
	const QUuid id = terminalData().m_informations
			.value(shieldCableInfoKey()).toUuid();
	if (id.isNull()) return nullptr;
	auto *strip = parentStrip();
	auto *project = strip ? strip->project() : nullptr;
	if (!project && m_element && m_element->diagram()) project = m_element->diagram()->project();
	return CableManager::cableByUuid(project, id);
}

/**
 * @brief RealTerminal::isShield
 * @return true if this terminal is the shield of the cable
 * and not one of its wires.
 */
bool RealTerminal::isShield() const {
	if (hasData()) {
		return QET::infoFlagIsTrue(
			terminalData().m_informations.value(shieldInfoKey()).toString());
	}
	return false;
}

/**
 * @brief RealTerminal::cableTarget
 * Where the cable of this terminal goes at its far end: the lines to
 * write in the box under the cable. What the project itself says when
 * a cable lands on a piece (see automaticCableTarget()), and the text
 * typed in by hand when none does -- the Target cell of the terminal
 * strip editor is read only in the first case, so a target the drawing
 * cannot work out is still worth naming by hand. A text typed in is
 * written one line per field, Installation, Location and Label (BMK),
 * the way the cell shows them: only a line break breaks it into fields.
 * A "/" written inside a field (a name like "ASP/01") is part of that
 * field and never breaks anything.
 * @return the lines to write in the box under the cable
 */
QVector<QString> RealTerminal::cableTarget(const QUuid &cable_uuid) const
{
	const auto automatic_{automaticCableTarget(cable_uuid)};
	if (!automatic_.isEmpty()) {
		return automatic_;
	}

	if (hasData())
	{
		const auto typed_{terminalData().m_informations
						  .value(cableTargetInfoKey()).toString()};
		if (!typed_.isEmpty())
		{
				//One line by field, and only a line break breaks the text
				//into fields : a "/" written inside a field stays where it is
			QString text_{typed_};
			text_.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
			text_.replace(QLatin1Char('\r'), QLatin1Char('\n'));

			QVector<QString> lines_;
			for (const QString &field_
				 : text_.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
				lines_ << field_;
			}
			return lines_;
		}
	}
	return QVector<QString>();
}

namespace {
	/**
	 * What to write beside the stub of @a at, whose wire ends on a
	 * junction: the connections of the chain the junction's definition
	 * gives, in the order the wiring list writes them -- what it comes
	 * from first, then where it goes on to. A connection with a wire on
	 * both sides of the chain comes back with two entries, and the stub
	 * writes one line each, the same way a terminal with two wires of its
	 * own already does.
	 *
	 * A junction whose definition says nothing gives nothing: the stub is
	 * left unnamed rather than named by a guess (#1500).
	 *
	 * @return one entry per way the wire continues from @a at, empty when
	 * there is none to name
	 */
	struct ChainEnd {
		QString label;
		const Conductor *wire;	///< the one which goes on from the junction
		Terminal *far;			///< and where it ends
	};

	static QList<ChainEnd> junctionChainEnds(Terminal *at)
	{
			//The chain, read by the reader the cable list and the target
			//cell use too, so the three can never disagree about which way
			//a wire runs (#1500)
		const auto neighbours = junctionChainNeighbours(at);
		if (!neighbours.first && !neighbours.second) {
				//Not a junction, no role in the chain, or no source set
			return {};
		}

		QList<ChainEnd> ends;
			//What the wire is called at the far end of @a connection
		const auto addEndAt = [&ends](Terminal *connection) {
			if (!connection) {
				return;
			}
			for (const Conductor *conductor : connection->conductors())
			{
				if (!conductor || !conductor->terminal1 || !conductor->terminal2
					|| conductor->medium() != TerminalData::Electrical) {
					continue;
				}
				Terminal *far = conductor->terminal1 == connection
						? conductor->terminal2 : conductor->terminal1;
				if (far) {
					const QString label = endDesignation(far);
					if (!label.isEmpty()) {
						ends.append({label, conductor, far});
					}
					return;
				}
			}
		};

			//What it comes from first, where it goes on to next
		addEndAt(neighbours.first);
		addEndAt(neighbours.second);
		return ends;
	}
}

/**
 * @brief RealTerminal::wires
 * @return one entry per wire of this terminal which is no core of a
 * cable: (what the other end is called, what the wire is made of).
 * A terminal with a twin sleeve carries two wires and comes back with
 * two entries; empty when there is none.
 */
QVector<QPair<QString, QStringList>> RealTerminal::wires() const
{
	QVector<QPair<QString, QStringList>> result;
	for (const ClampedWire &wire : clampedWires()) {
		result.append({wire.target, wire.definition});
	}
	return result;
}

/**
 * @brief RealTerminal::clampingPointOf
 * @param pin : a connection point of a symbol
 * @return the place of @p pin among the connection points of its symbol,
 * from 1. A symbol keeps its connection points sorted top to bottom, then
 * left to right (Element::addTerminal), so this is the order
 * %{conductor_text_N} counts in, and a feed-through block with two
 * clamping points on top and two at the bottom numbers them 1 and 2 on
 * top, 3 and 4 at the bottom. 0 for a pin of no symbol.
 */
int RealTerminal::clampingPointOf(const Terminal *pin)
{
	if (!pin || !pin->parentElement()) {
		return 0;
	}
	const Element *element_ = pin->parentElement();
	const auto pins = element_->terminals();
	const int place_ =
			static_cast<int>(pins.indexOf(const_cast<Terminal *>(pin))) + 1;
	if (place_ < 1) {
		return 0;
	}
		//The symbol's *Clamping points* property, when it names one for
		//this pin: a symbol drawing part of a block on its own folio
	return clampingPointAt(place_, parseClampingPoints(
			element_->elementInformations()[clampingPointsInfoKey()]
					.toString()));
}

/**
 * @brief RealTerminal::clampingPointAt
 * @param place : the place of a connection point in its symbol, from 1
 * @param points : what the *Clamping points* property of the symbol names
 * @return the clamping point that connection point is
 */
int RealTerminal::clampingPointAt(int place, const QVector<int> &points)
{
	if (place <= points.size()) {
		return points.at(place - 1);
	}
		//A list shorter than the pins goes on counting from its last
		//point: "3" on a symbol of two pins is 3 and 4
	if (!points.isEmpty()) {
		return points.last() + place - static_cast<int>(points.size());
	}
	return place;
}

/**
 * @brief RealTerminal::parseClampingPoints
 * @param text : the *Clamping points* property of a symbol, such as "3",
 * "1,3" or "3-4" (a range counts up from its first number to its last).
 * A point above 999, or more than 64 points in all, is not understood.
 * @return the clamping points it names, in the order of the pins; empty
 * when @p text is empty or not understood, so the pins keep their place
 */
QVector<int> RealTerminal::parseClampingPoints(const QString &text)
{
	QVector<int> points_;
	const QString trimmed_ = text.trimmed();
	if (trimmed_.isEmpty()) {
		return points_;
	}
	for (const QString &part_
			: trimmed_.split(QLatin1Char(','), Qt::KeepEmptyParts))
	{
		const QStringList range_ = part_.split(QLatin1Char('-'));
		bool ok_first = false, ok_last = false;
		const int first_ = range_.value(0).trimmed().toInt(&ok_first);
		const int last_ = range_.size() == 2
				? range_.at(1).trimmed().toInt(&ok_last) : first_;
		if (!ok_first || range_.size() > 2 || (range_.size() == 2 && !ok_last)
			|| first_ < 1 || last_ < first_ || last_ > 999
			|| points_.size() + (last_ - first_ + 1) > 64) {
			return {};
		}
		for (int point_ = first_ ; point_ <= last_ ; ++point_) {
			points_.append(point_);
		}
	}
	return points_;
}

/**
 * @brief RealTerminal::isJoinedDrawing
 * @return true when this terminal is a further drawing of a level of its block
 */
bool RealTerminal::isJoinedDrawing() const
{
	return m_physical_terminal
			&& m_physical_terminal->isJoinedDrawing(sharedRef());
}

/**
 * @brief RealTerminal::blockHead
 * @return the level's own terminal: this one, or the one it is a further
 * drawing of
 */
QSharedPointer<RealTerminal> RealTerminal::blockHead() const
{
	if (m_physical_terminal) {
		if (const auto head_ = m_physical_terminal->headOf(sharedRef())) {
			return head_;
		}
	}
	return sharedRef();
}

/**
 * @brief RealTerminal::joinedDrawings
 * @return the further drawings joined to the level of this terminal
 */
QVector<QSharedPointer<RealTerminal>> RealTerminal::joinedDrawings() const
{
	if (m_physical_terminal) {
		return m_physical_terminal->joinedDrawingsOf(blockHead());
	}
	return {};
}

/**
 * @brief RealTerminal::clampingPointCount
 * @return the number of connection points of the symbol of this
 * terminal, which is the number of its clamping points; 0 for a spare
 * terminal
 */
int RealTerminal::clampingPointCount() const
{
	int count_ = ownClampingPointCount();
		//A level drawn on several folios has the clamping points of all
		//its drawings
	if (!isJoinedDrawing()) {
		for (const auto &drawing_ : joinedDrawings()) {
			if (drawing_) {
				count_ = std::max(count_, drawing_->ownClampingPointCount());
			}
		}
	}
	return count_;
}

/**
 * @brief RealTerminal::ownClampingPointCount
 * @return the highest clamping point a connection point of this drawing
 * alone is; 0 for a spare terminal
 */
int RealTerminal::ownClampingPointCount() const
{
	if (m_spare || m_element.isNull()) {
		return 0;
	}
	int count_ = 0;
	for (const Terminal *pin_ : m_element->terminals()) {
		count_ = std::max(count_, clampingPointOf(pin_));
	}
	return count_;
}

/**
 * @brief RealTerminal::clampedWires
 * @return the wires of wires(), in the same order, each with the clamping
 * point (clampingPointOf()) of the connection point it is on
 * @param seen_from the folio the places are written on, nullptr for none
 */
QVector<RealTerminal::ClampedWire> RealTerminal::clampedWires(
		const Diagram *seen_from) const
{
	QVector<ClampedWire> result = ownClampedWires();
		//A level drawn on several folios carries the wires of all its
		//drawings, each at its own clamping point
	if (isJoinedDrawing()) {
		return result;
	}
	const auto drawings_ = joinedDrawings();
	if (drawings_.isEmpty()) {
		return result;
	}
		//The label set for the plans, where the project has one
	const auto written_place_ = [seen_from](const RealTerminal *drawing_) {
		const QString place_ = drawing_->drawingPlace();
		return place_.isEmpty()
				|| planXrefLabel(drawing_->m_element->diagram()).isEmpty()
				? place_ : drawing_->Xref(seen_from);
	};
	const QString own_place_ = written_place_(this);
	int in_project_ = drawingPlace().isEmpty() ? 0 : 1;
	for (auto &wire_ : result) {
		wire_.place = own_place_;
	}
	for (const auto &drawing_ : drawings_)
	{
		if (!drawing_) {
			continue;
		}
		auto wires_ = drawing_->ownClampedWires();
		const QString place_ = written_place_(drawing_.data());
		for (auto &wire_ : wires_) {
			wire_.place = place_;
		}
		result.append(wires_);
		if (!drawing_->drawingPlace().isEmpty()) {
			++in_project_;
		}
	}
		//The folios of the others are out of the project (an undo keeps
		//them): it is drawn once there, and needs no place
	if (in_project_ < 2) {
		for (auto &wire_ : result) {
			wire_.place.clear();
		}
	}
	return result;
}

/**
 * @brief RealTerminal::ownClampedWires
 * @return the wires of this drawing alone, each with its clamping point
 */
QVector<RealTerminal::ClampedWire> RealTerminal::ownClampedWires() const
{
	QVector<ClampedWire> result;
	if (m_spare || m_element.isNull()) {
		return result;
	}
	const bool sides = usesSides();
		//Pin by pin, in the order of ownWiresOf(): each wire is read from
		//the pin it was found on, so a wire with both ends on this block
		//(a bridge from one clamping point to another) comes back once
		//from each end, each with its own clamping point
	for (Terminal *attached : m_element->terminals())
	{
		for (const Conductor *conductor : attached->conductors())
		{
			if (!isOwnWire(conductor)
				|| !conductor->terminal1 || !conductor->terminal2) {
				continue;
			}
				//The wire of a shield is the shield's stub, drawn
				//under the strip together with its ring: it is no wire
				//of this terminal and is not drawn above as one
			if (ShieldShapeItem::isShieldWire(conductor))
				continue;
				//The other end is the far end the wire is named by
			Terminal *far_end = attached == conductor->terminal1
				? conductor->terminal2 : conductor->terminal1;
			const int point = clampingPointOf(attached);
			const Side side = sides ? sideAt(attached, conductor)
									: Side::Automatic;

				//A wire ending on a junction goes on through it and is named
				//by the chain it runs in: one stub per way it continues, the
				//way a terminal with two wires of its own writes one stub each
				//(#1500). No source set leaves the stub unnamed rather than
				//named by a guess.
			if (far_end && far_end->parentElement()
				&& (far_end->parentElement()->linkType() & Element::Junction))
			{
					//The junction end, not this terminal's own: the chain is
					//read from the junction the wire ends on
				const auto chain = junctionChainEnds(far_end);
				if (chain.isEmpty())
				{
					result.append({point, QString(), definitionOf(conductor), side});
				}
				else
				{
						//Every stub of the chain carries the same wire, so
						//every one of them says what that wire is made of --
						//the way the two stubs of a terminal with two wires of
						//its own each do
					const QStringList definition = definitionOf(conductor);
					for (const ChainEnd &end : chain)
					{
						result.append({point, end.label, definition,
									   sides ? sideAt(attached, end.wire, end.far)
											 : side});
					}
				}
				continue;
			}
			result.append({point, endDesignation(far_end), definitionOf(conductor), side});
		}
	}
	return result;
}

/**
 * @brief RealTerminal::parseSides
 * @param text : what sidesInfoKey() holds: "point=side" for each point
 * given one, by the uuid of the point (Terminal::stableUuid()). A word
 * alone, as in "internal,external", is the side of the point at its place.
 * @param element : the terminal symbol @p text belongs to
 * @return the side of each point given one, by the uuid of the point
 */
QHash<QUuid, RealTerminal::Side> RealTerminal::parseSides(
		const QString &text, const Element *element)
{
	QHash<QUuid, Side> sides_;
	if (!element || text.trimmed().isEmpty()) {
		return sides_;
	}
	const auto pins_ = element->terminals();
	const auto parts_ = text.split(QLatin1Char(','));
	for (int i = 0 ; i < parts_.size() ; ++i) {
		const QString word_ = parts_.at(i).section(QLatin1Char('='), -1).trimmed();
		const Side side_ = word_ == QLatin1String("internal") ? Side::Internal
						 : word_ == QLatin1String("external") ? Side::External
						 : word_ == QLatin1String("jumper") ? Side::Jumper
						 : Side::Automatic;
		const QUuid point_ = parts_.at(i).contains(QLatin1Char('='))
				? QUuid(parts_.at(i).section(QLatin1Char('='), 0, 0).trimmed())
				: i < pins_.size() ? pins_.at(i)->stableUuid() : QUuid();
		if (side_ != Side::Automatic && !point_.isNull()) {
			sides_.insert(point_, side_);
		}
	}
	return sides_;
}

/**
 * @brief RealTerminal::sidesText
 * @param sides : the side of each connection point, by its uuid
 * @return the text parseSides() reads back, always in the same order:
 * empty when no point has a side
 */
QString RealTerminal::sidesText(const QHash<QUuid, Side> &sides)
{
	QStringList words_;
	for (auto it = sides.cbegin() ; it != sides.cend() ; ++it) {
		if (it.value() == Side::Automatic) {
			continue;
		}
		words_ << it.key().toString(QUuid::WithoutBraces) + QLatin1Char('=')
				+ (it.value() == Side::Internal ? QStringLiteral("internal")
				 : it.value() == Side::External ? QStringLiteral("external")
				 : QStringLiteral("jumper"));
	}
	words_.sort();
	return words_.join(QLatin1Char(','));
}

/**
 * @brief RealTerminal::givenSide
 * @param pin : a connection point of a terminal symbol
 * @return the side this copy of the symbol gives it
 */
RealTerminal::Side RealTerminal::givenSide(const Terminal *pin)
{
	const Element *element_ = pin ? pin->parentElement() : nullptr;
	if (!element_) {
		return Side::Automatic;
	}
	return parseSides(element_->elementInformations()
			[sidesInfoKey()].toString(), element_)
		.value(pin->stableUuid(), Side::Automatic);
}

/**
 * @brief RealTerminal::sideOf
 * @param pin : a connection point of a terminal symbol
 * @return the side this copy of the symbol gives it, else the one the
 * symbol itself does: the type *Internal* or *External terminal block*
 * chosen for the pin in the symbol editor. Automatic when neither says.
 */
RealTerminal::Side RealTerminal::sideOf(const Terminal *pin)
{
	if (!pin) {
		return Side::Automatic;
	}
	const Side given_ = givenSide(pin);
	if (given_ != Side::Automatic) {
		return given_;
	}
	switch (pin->terminalType()) {
		case TerminalData::Inner: return Side::Internal;
		case TerminalData::Outer: return Side::External;
		default:                  return Side::Automatic;
	}
}

/**
 * @brief RealTerminal::usesSides
 * @return true when the project of this terminal reads the sides of the
 * terminals (QETProject::terminalSides())
 */
bool RealTerminal::usesSides() const
{
	const auto *diagram_ = m_element ? m_element->diagram() : nullptr;
	return diagram_ && diagram_->project()
			&& diagram_->project()->terminalSides();
}

/**
 * @brief RealTerminal::ownSideTargets
 * @return what the wires and the cable cores of this drawing alone go
 * to, by side. With no side given a wire is internal and a core external.
 */
RealTerminal::SideTargets RealTerminal::ownSideTargets() const
{
	SideTargets targets_;
	if (m_spare || m_element.isNull()) {
		return targets_;
	}
		//The wires as the plan names them, one entry per way a wire goes
		//on past a junction
	const auto wires_ = ownClampedWires();
	for (const auto &wire_ : wires_) {
		if (!wire_.target.isEmpty()) {
			(wire_.side == Side::External ? targets_.external
				: wire_.side == Side::Jumper ? targets_.jumper
				: targets_.internal) << wire_.target;
		}
	}
	for (Terminal *pin_ : m_element->terminals()) {
		for (const Conductor *core_ : pin_->conductors()) {
			if (!isCableCore(core_->ownProperties())
				|| !core_->terminal1 || !core_->terminal2) {
				continue;
			}
				//The core itself, through a report several cores share
			QStringList names_ = coreDestinations(pin_, core_, parentStrip());
				//only to a terminal of this strip
			if (names_.isEmpty()) {
				names_ = namesOf(coreEnds(pin_, core_));
			}
			if (names_.isEmpty()) {
				names_ << endDesignation(pin_ == core_->terminal1
						? core_->terminal2 : core_->terminal1);
			}
			names_.removeAll(QString());
			const Side side_ = sideAt(pin_, core_);
			(side_ == Side::Internal ? targets_.internal
				: side_ == Side::Jumper ? targets_.jumper
				: targets_.external) << names_;
		}
	}
	return targets_;
}

/**
 * @brief RealTerminal::wiresOfPin
 * @param pin : a terminal of a symbol
 * @return one entry per wire of @p pin which is no core of a cable, as
 * wires() gives them: (what the far end is called, what the wire is made of)
 */
QVector<QPair<QString, QStringList>> RealTerminal::wiresOfPin(Terminal *pin)
{
	QVector<QPair<QString, QStringList>> result;
	if (!pin) {
		return result;
	}
	for (const Conductor *conductor : pin->conductors())
	{
		if (!isOwnWire(conductor) || !conductor->terminal1 || !conductor->terminal2) {
			continue;
		}
		Terminal *far_end = conductor->terminal1 == pin ? conductor->terminal2 : conductor->terminal1;
		result.append({endDesignation(far_end), definitionOf(conductor)});
	}
	return result;
}

/**
 * @brief RealTerminal::hasWire
 * @return true when this terminal has a wire of its own which is no core
 * of a cable -- a cable is drawn under the strip with the rest of itself
 */
bool RealTerminal::hasWire() const
{
	return !ownWiresOf(m_element.data()).isEmpty();
}

/**
 * @brief RealTerminal::cableTargetIsAutomatic
 * @return true when the target of this terminal is worked out from the
 * project -- one of its cables lands on a piece worth naming -- and
 * false when only a text typed in by hand is there to show.
 */
bool RealTerminal::cableTargetIsAutomatic() const
{
	return !automaticCableTarget().isEmpty();
}

/**
 * @brief RealTerminal::automaticTargetElement
 * The piece the wires of the cable land on, worked out from the
 * project: past the strip's own terminals, in plan order, never a
 * report and never a junction the cable only runs through -- the
 * first piece of automaticCableTarget(), on its own so that a caller
 * can read the fields of the target apart (cableTargetFields()).
 *
 * The cable is the one the wires drawn to this terminal carry; a
 * cable name typed by hand, with no wire behind it, is looked up by
 * its name among the cables of the project.
 * @return the piece the cable lands on, nullptr when it lands on
 * nothing worth naming
 */
Element *RealTerminal::automaticTargetElement(QUuid cable_uuid_) const
{
	if (m_spare || m_element.isNull()) {
		return nullptr;
	}
		//The project the wires belong to: the strip's when this terminal
		//sits in one, the folio's own when it stands alone -- a terminal
		//on no strip says where its cable lands the same way (the
		//terminal list reads it there)
	TerminalStrip *strip_ = parentStrip();
	QETProject *project_ = strip_ ? strip_->project() : nullptr;
	if (!project_ && m_element->diagram()) {
		project_ = m_element->diagram()->project();
	}
	if (!project_) {
		return nullptr;
	}

		//The cable the wires drawn to this terminal are part of
	QVector<Terminal *> pins_;
	for (Element *element_ : wiredElements()) {
		pins_.append(element_->terminals().toVector());
	}
	if (cable_uuid_.isNull())
	{
		for (Terminal *terminal_ : std::as_const(pins_))
		{
			if (!terminal_) {
				continue;
			}
			for (Conductor *conductor_ : terminal_->conductors())
			{
				if (conductor_ && !conductor_->properties().m_cable_uuid.isNull()) {
					cable_uuid_ = conductor_->properties().m_cable_uuid;
					break;
				}
			}
			if (!cable_uuid_.isNull()) {
				break;
			}
		}
	}
	if (cable_uuid_.isNull()) cable_uuid_ = shieldCableUuid();
	if (cable_uuid_.isNull())
	{
			//A cable name typed by hand, no wire behind it: the first
			//cable of the project drawn under that name
		const auto name_{cable()};
		if (name_.isEmpty()) {
			return nullptr;
		}
		for (Cable *cable_ : project_->cables())
		{
			if (cable_ && cable_->designation() == name_) {
				cable_uuid_ = cable_->uuid();
				break;
			}
		}
		if (cable_uuid_.isNull()) {
			return nullptr;
		}
	}

		//The own side: never the target. Every terminal of the strip is
		//out of it, and a terminal on no strip takes itself out alone
	QSet<QUuid> own_;
	if (strip_)
	{
		for (const auto &physical_ : strip_->physicalTerminal())
		{
			if (!physical_) {
				continue;
			}
			for (const auto &real_ : physical_->realTerminals()) {
				if (real_ && real_->element()) {
					own_.insert(real_->element()->uuid());
				}
			}
				//The further drawings of its terminals are the strip too
				//(issue #2136)
			for (const auto &joined_ : physical_->joinedDrawings()) {
				if (joined_.drawing && joined_.drawing->element()) {
					own_.insert(joined_.drawing->element()->uuid());
				}
			}
		}
	}
	else if (m_element) {
		own_.insert(m_element->uuid());
	}

		//Where the wires of the cable land: one piece whatever the
		//number of its cores, never a report (the cable continues on
		//the sheet the report points to) and never the strip's own
		//terminals. Same rule as the cable list (cablelistrows.cpp).
	QHash<QUuid, Element *> landed_;
	for (Diagram *diagram_ : project_->diagrams())
	{
		for (Conductor *conductor_ : diagram_->conductors())
		{
			if (!conductor_ || conductor_->properties().m_cable_uuid != cable_uuid_) {
				continue;
			}
			Terminal *ends_[2] = {conductor_->terminal1, conductor_->terminal2};
			for (Terminal *terminal_ : ends_)
			{
				if (!terminal_) {
					continue;
				}
				Element *element_ = terminal_->parentElement();
				if (!element_ || (element_->linkType() & Element::AllReport)) {
					continue;
				}
				if (own_.contains(element_->uuid())) {
					continue;
				}
				//A junction the cable runs through is not where it
				//lands: it is a connection point on the wire rather
				//than a piece of its own. endsPastJunctions() says where
				//the chain leads -- through another junction in the way,
				//when the run goes on through two of them -- the same
				//rule the cable list applies, so the strip and the list
				//can never disagree (#1500)
				if (element_->linkType() & Element::Junction) {
					for (Terminal *reached : endsPastJunctions(terminal_)) {
						if (!reached || !reached->parentElement()) {
							continue;
						}
						Element *reached_element = reached->parentElement();
						if ((reached_element->linkType() & Element::AllReport)
							|| own_.contains(reached_element->uuid())) {
							continue;
						}
						landed_.insert(reached_element->uuid(), reached_element);
					}
					continue;
				}
				landed_.insert(element_->uuid(), element_);
			}
		}
	}
	if (!strip_ && m_element)
	{
			//A terminal on no strip has no strip to keep its own
			//terminals out of the target: the terminals of the same
			//terminal strip -- the part of the label before the last
			//colon, the very piece the list orders and breaks pages
			//by -- stand on the same side and are no target either.
			//Without this the other terminals of the same cable would
			//be taken for where it lands, and the nearest of them,
			//which is the start rather than the other side
		const QString own_label = m_element->actualLabel();
		const int own_colon = own_label.lastIndexOf(QLatin1Char(':'));
		const QString own_strip = own_colon > 0
				? own_label.left(own_colon) : own_label;
		for (auto it = landed_.begin(); it != landed_.end(); )
		{
			Element *landed = it.value();
			const QString label = landed ? landed->actualLabel() : QString();
			const int colon = label.lastIndexOf(QLatin1Char(':'));
			const QString strip = colon > 0 ? label.left(colon) : label;
			if (!own_strip.isEmpty() && strip == own_strip) {
				it = landed_.erase(it);
			} else {
				++it;
			}
		}
	}
	if (landed_.isEmpty()) {
		return nullptr;
	}

		//The first piece in plan order is the target, as the cable
		//list chooses it
	Element *target_{nullptr};
	for (Element *element_ : std::as_const(landed_)) {
		if (!target_ || comparPos(element_, target_)) {
			target_ = element_;
		}
	}
	return target_;
}

/**
 * @brief RealTerminal::automaticCableTarget
 * Where the cable of this terminal goes at its far end: the
 * Installation, Location and Label (BMK) of the first piece the
 * wires of the cable land on, past the strip's own terminals, in
 * plan order -- the same three fields the cable list shows for a
 * target, in the same order. An empty field is left out; a terminal
 * with no cable, or a cable which lands on nothing else, gives no
 * lines at all.
 * @return the lines to write in the box under the cable
 */
QVector<QString> RealTerminal::automaticCableTarget(QUuid cable_uuid_) const
{
	Element *target_ = automaticTargetElement(cable_uuid_);
	if (!target_) {
		return QVector<QString>();
	}

	const DiagramContext informations_{target_->elementInformations()};
	const auto place_{placeOf(target_)};
	const auto installation_{place_.first};
	const auto location_{place_.second};
	auto label_{informations_.value(QETInformation::ELMT_LABEL).toString()};
	if (label_.isEmpty()) {
		label_ = deviceLabel(target_);
	}

	QVector<QString> lines_;
	if (!installation_.isEmpty()) {
		lines_ << installation_;
	}
	if (!location_.isEmpty()) {
		lines_ << location_;
	}
	if (!label_.isEmpty()) {
		lines_ << label_;
	}
	return lines_;
}

/**
 * @brief RealTerminal::cableTargetFields
 * The same target cableTarget() gives, but field by field instead of
 * line by line: the plant (installation) first, the location second,
 * the label (BMK) third, each empty when the target has nothing for
 * it. cableTarget() leaves the empty fields out of its lines, so its
 * lines alone cannot say which field is which -- which is what a list
 * with a column per field needs.
 *
 * Read from the project when a cable lands on a piece worth naming,
 * else from the text typed in by hand, where one line is one field in
 * the same order (the tooltip of the cell in the terminal strip
 * manager says so).
 * @param cable_uuid the cable to follow, the terminal's own when none
 * is given
 * @return the three fields, in that order, empty strings where the
 * target has none
 */
QStringList RealTerminal::cableTargetFields(const QUuid &cable_uuid) const
{
	if (Element *target_ = automaticTargetElement(cable_uuid))
	{
		const auto place_{placeOf(target_)};
		const auto label_{target_->elementInformations()
						   .value(QETInformation::ELMT_LABEL).toString()};
			//A target which names nothing is no target at all: the
			//text typed in by hand is read then, as cableTarget()
			//does it
		if (!place_.first.isEmpty() || !place_.second.isEmpty()
			|| !label_.isEmpty()) {
			return QStringList{place_.first, place_.second, label_};
		}
	}

	if (hasData())
	{
		QString text_{terminalData().m_informations
					  .value(cableTargetInfoKey()).toString()};
		if (!text_.isEmpty())
		{
			text_.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
			text_.replace(QLatin1Char('\r'), QLatin1Char('\n'));

				//One line by field, in the order Installation,
				//Location, Label (BMK). Every line is taken, the
				//empty ones among them: a field left out must keep
				//its place, or the fields after it would be read
				//into the wrong column
			const QStringList lines_{text_.split(QLatin1Char('\n'))};
			QStringList fields_;
			for (int index_ = 0; index_ < 3; ++index_) {
				fields_ << (index_ < lines_.size()
							? lines_.at(index_) : QString());
			}
			return fields_;
		}
	}
	return QStringList{QString(), QString(), QString()};
}

/**
 * @brief RealTerminal::color
 * @return The color set by the user for this terminal, drawn in the
 * terminal strip. An invalid color mean that the user did not set a color.
 * The value is stored in the informations of the element.
 * @sa stripeColor
 */
QColor RealTerminal::color() const
{
	QColor main_, stripe_;
	if (hasData()) {
		TerminalColor::parse(terminalData().m_informations.value(colorInfoKey()).toString(),
							 &main_, &stripe_);
	}
	return main_;
}

/**
 * @brief RealTerminal::stripeColor
 * @return The second color of a two-tone color (green/yellow for example)
 * or an invalid color if the color of this terminal is plain or not set.
 */
QColor RealTerminal::stripeColor() const
{
	QColor main_, stripe_;
	if (hasData()) {
		TerminalColor::parse(terminalData().m_informations.value(colorInfoKey()).toString(),
							 &main_, &stripe_);
	}
	return stripe_;
}

/**
 * @brief RealTerminal::section
 * @return The section in mm2 set by the user for this terminal
 * or 0 if no section was set.
 * The value is stored in the informations of the element,
 * with the dot as decimal separator, whatever the locale.
 */
qreal RealTerminal::section() const
{
	if (hasData())
	{
		bool ok_ = false;
		const auto section_ = terminalData().m_informations.value(sectionInfoKey()).toString().toDouble(&ok_);
		if (ok_ && section_ > 0) {
			return section_;
		}
	}
	return 0;
}

/**
 * @brief RealTerminal::widthMm
 * @return The width in mm of this terminal (the width of the terminal
 * sold by the manufacturer), set by the user, or 0 if no width was set.
 * The value is stored in the informations of the element,
 * with the dot as decimal separator, whatever the locale.
 */
qreal RealTerminal::widthMm() const
{
	if (hasData())
	{
		bool ok_ = false;
		const auto width_ = terminalData().m_informations.value(widthInfoKey()).toString().toDouble(&ok_);
		if (ok_ && width_ > 0) {
			return width_;
		}
	}
	return 0;
}

/**
 * @brief RealTerminal::catalogEntry
 * @return the label of the terminal chosen in the catalog
 * (TerminalCatalog::WidthEntry::label), for example "Phoenix Contact ST 4",
 * or an empty string if the width was typed or not set.
 * Several terminals of the catalog can have the same width,
 * the width alone doesn't say which one was chosen.
 */
QString RealTerminal::catalogEntry() const
{
	if (hasData()) {
		return terminalData().m_informations.value(catalogEntryInfoKey()).toString();
	}
	return QString();
}

/**
 * @brief RealTerminal::applyCatalogEntry
 * Store in @a informations the terminal chosen in the catalog,
 * and write its manufacturer and its reference in the manufacturer and
 * manufacturer reference informations (used by the bill of materials).
 * These two informations are only written when they are empty,
 * or when they still hold what the previous entry of the catalog wrote :
 * a value typed by the user is never overwritten.
 * @param informations : the informations of the element
 * @param entry_label : label of an entry of the catalog,
 * an empty string (or a label unknown by the catalog) removes the entry.
 */
void RealTerminal::applyCatalogEntry(DiagramContext &informations, const QString &entry_label)
{
	const auto *old_entry = TerminalCatalog::entryByLabel(
				informations.value(catalogEntryInfoKey()).toString());
	const auto *new_entry = TerminalCatalog::entryByLabel(entry_label);

	if (new_entry) {
		informations.addValue(catalogEntryInfoKey(), QString::fromUtf8(new_entry->label));
	} else if (informations.contains(catalogEntryInfoKey())) {
		informations.remove(catalogEntryInfoKey());
	}

	const auto update_ = [&informations](const QString &key, const QString &old_value, const QString &new_value)
	{
		const auto current_ = informations.value(key).toString();
		if (!current_.isEmpty() && current_ != old_value) {
			return;	//Typed by the user, keep it
		}
		if (!new_value.isEmpty()) {
			informations.addValue(key, new_value);
		} else if (!current_.isEmpty()) {
			informations.addValue(key, QString());
		}
	};

	update_(QETInformation::ELMT_MANUFACTURER,
			old_entry ? QString::fromUtf8(old_entry->manufacturer) : QString(),
			new_entry ? QString::fromUtf8(new_entry->manufacturer) : QString());
	update_(QETInformation::ELMT_MANUFACTURER_REF,
			old_entry ? TerminalCatalog::modelName(*old_entry) : QString(),
			new_entry ? TerminalCatalog::modelName(*new_entry) : QString());
}

/**
 * @brief RealTerminal::hasSeparatorAfter
 * @return true if a separator plate (partition plate) is mounted
 * after this terminal, between this terminal and the next one of the strip.
 * Used to separate groups of terminals (voltages, functions...).
 */
bool RealTerminal::hasSeparatorAfter() const {
	if (hasData()) {
		return QET::infoFlagIsTrue(
			terminalData().m_informations.value(separatorInfoKey()).toString());
	}
	return false;
}

/**
 * @brief RealTerminal::hasEndStopAfter
 * @return true if an end stop is mounted after this terminal, between
 * this terminal and the next one of the strip: it holds a group of
 * terminals in place on the rail, as the end stops at both ends of the
 * strip do (issue #2136).
 */
bool RealTerminal::hasEndStopAfter() const {
	if (hasData()) {
		return QET::infoFlagIsTrue(
			terminalData().m_informations.value(endStopInfoKey()).toString());
	}
	return false;
}

/**
 * @brief RealTerminal::conductor
 * @return the number of the first wire of this terminal
 */
QString RealTerminal::conductor() const {
	if (m_element)
	{
		const auto conductors_{m_element->conductors()};
		for (const Conductor *conductor_ : conductors_) {
			if (conductor_->medium() == TerminalData::Electrical) {
				return conductor_->properties().text;
			}
		}
	}
	return QString();
}

/**
 * @brief RealTerminal::type
 * @return
 */
ElementData::TerminalType RealTerminal::type() const {
	if (hasData()) {
		return terminalData().terminalType();
	} else {
		return ElementData::TTGeneric;
	}
}

/**
 * @brief RealTerminal::function
 * @return
 */
ElementData::TerminalFunction RealTerminal::function() const {
	if (hasData()) {
		return terminalData().terminalFunction();
	} else {
		return ElementData::TFGeneric;
	}
}

/**
 * @brief RealTerminal::form
 * @return what the terminal is built as (feed-through, multi-level...)
 * or TFormNone when there is no data behind it
 */
ElementData::TerminalForm RealTerminal::form() const {
	if (hasData()) {
		return terminalData().terminalForm();
	} else {
		return ElementData::TFormNone;
	}
}

/**
 * @brief RealTerminal::isLed
 * @return
 */
bool RealTerminal::isLed() const {
	if (hasData()) {
		return terminalData().terminalLed();
	} else {
		return false;
	}
}

/**
 * @brief isElement
 * @return true if this real terminal is linked to a terminal element
 */
bool RealTerminal::isElement() const {
	return m_element.isNull() ? false : true;
}

/**
 * @brief RealTerminal::isBridged
 * @return true if is bridged.
 * @sa TerminalStrip::isBridged
 */
bool RealTerminal::isBridged() const
{
	if (parentStrip()) {
		return !parentStrip()->isBridged(m_this_weak.toStrongRef()).isNull();
	} else {
		return false;
	}
}

/**
 * @brief RealTerminal::bridge
 * @return
 */
QSharedPointer<TerminalStripBridge> RealTerminal::bridge() const
{
	if (parentStrip()) {
		return parentStrip()->isBridged(m_this_weak.toStrongRef());
	} else {
		return QSharedPointer<TerminalStripBridge>();
	}
}

/**
 * @brief element
 * @return the element linked to this real terminal
 * or nullptr if not linked to an Element.
 */
Element *RealTerminal::element() const {
	return m_element.data();
}

/**
 * @brief elementUuid
 * @return if this real terminal is an element
 * in a folio, return the uuid of the element
 * else return a null uuid.
 */
QUuid RealTerminal::elementUuid() const {
	if (m_spare) {
		return m_spare_uuid;	//Used to find the terminal (bridges...) like an element uuid
	}
	if (!m_element.isNull()) {
		return m_element->uuid();
	} else {
		return QUuid();
	}
}

/**
 * @brief RealTerminal::RealTerminal::xmlTagName
 * @return
 */
QString RealTerminal::RealTerminal::xmlTagName() {
	return QStringLiteral("real_terminal");
}

/**
 * @brief RealTerminal::placeOf
 * The plant and location of @p element as the terminal strips see it :
 * what its labels show (%{plant}, %{location}). With the project's
 * "inherited" setting that is the place it takes from its structure box
 * or folio when it has none of its own (StructureBoxItem::placeOf()),
 * without it its own values only, so a project saved before looks as it
 * always did.
 * @param element
 * @return the plant first, the location second
 */
QPair<QString, QString> RealTerminal::placeOf(const Element *element)
{
	if (!element) {
		return {};
	}
	const auto diagram_{element->diagram()};
	if (diagram_ && diagram_->project()
		&& diagram_->project()->plantAndLocationInherited())
	{
		const auto place_{StructureBoxItem::placeOf(element)};
		return {place_.plant.trimmed(), place_.location.trimmed()};
	}
	const auto &informations_{element->elementData().m_informations};
	return {informations_.value(QETInformation::ELMT_PLANT).toString().trimmed(),
			informations_.value(QETInformation::ELMT_LOCATION).toString().trimmed()};
}
