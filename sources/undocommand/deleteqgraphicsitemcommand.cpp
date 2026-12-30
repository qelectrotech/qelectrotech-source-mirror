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
#include "deleteqgraphicsitemcommand.h"
#include <wiringrules.h>

#include <cable/cablemanager.h>
#include <diagram.h>
#include <qetproject.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/terminalstripbridge.h>
#include "addgraphicsobjectcommand.h"
#include <qetdiagrameditor.h>
#include <qetgraphicsitem/ViewItem/qetgraphicstableitem.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/conductortextitem.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/elementtextitemgroup.h>
#include <shownkinds.h>
#include <qetgraphicsitem/terminal.h>
#include "../devicebyid.h"
#include "addelementtextcommand.h"
#include "circuits/circuitcommands.h"
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/physicalterminal.h>

#include <QMetaEnum>

/**
 * @brief deletedSymbols
 * @return the terminal symbols of @p content
 */
static QSet<Element *> deletedSymbols(const DiagramContent &content)
{
	QSet<Element *> symbols_;
	for (const auto &terminal : content.m_terminal_elements) {
		if (!terminal.isNull()) {
			symbols_.insert(terminal.data());
		}
	}
	return symbols_;
}

/**
 * @brief drawnElsewhere
 * @return true when deleting the symbol of @p real, with the symbols
 * @p deleted, takes no level away and leaves no bridge: it is a further
 * drawing of its level, or its level has one that is not deleted and
 * draws it from then on (issue #2136)
 */
static bool drawnElsewhere(const QSharedPointer<RealTerminal> &real,
						   const QSet<Element *> &deleted)
{
	const auto physical_ = real ? real->physicalTerminal()
			: QSharedPointer<PhysicalTerminal>();
	if (!physical_) {
		return false;
	}
	if (physical_->isJoinedDrawing(real)) {
		return true;
	}
	for (const auto &drawing_ : physical_->joinedDrawingsOf(real)) {
		if (drawing_ && !deleted.contains(drawing_->element())) {
			return true;
		}
	}
	return false;
}

/**
	@brief DeleteQGraphicsItemCommand::DeleteQGraphicsItemCommand
	@param diagram : diagram where this undo work
	@param content : content to remove
	@param parent : parent undo
*/
DeleteQGraphicsItemCommand::DeleteQGraphicsItemCommand(
		Diagram *diagram,
		const DiagramContent &content,
		QUndoCommand *parent) :
	QUndoCommand(parent),
	m_removed_contents(content),
	m_diagram(diagram)
{
	//If parent element of a dynamic element text item is also in m_removed_content,
	//we remove it, because when the element will be removed from the scene every child's will also be removed.
	const QSet<DynamicElementTextItem *> elmt_set = m_removed_contents.m_element_texts;
	for(DynamicElementTextItem *deti : elmt_set)
	{
		if (m_removed_contents.m_elements.contains(deti->parentElement()))
			m_removed_contents.m_element_texts.remove(deti);

	}

		//When removing a deti we must know its parent item, for re-adding deti as child of the parent
		//when undoing this command
	for(DynamicElementTextItem *deti : m_removed_contents.m_element_texts)
	{
		if(deti->parentGroup())
			m_grp_texts_hash.insert(deti, deti->parentGroup());
		else
			m_elmt_text_hash.insert(deti, deti->parentElement());
	}

	//If parent element of ElementTextItemGroup is also in m_removed_content,
	//we remove it, because when the element will be removed from the scene every child's will also be removed.
	const QSet<ElementTextItemGroup *> group_set = m_removed_contents.m_texts_groups;
	for(ElementTextItemGroup *group : group_set)
	{
		if(m_removed_contents.m_elements.contains(group->parentElement()))
			m_removed_contents.m_texts_groups.remove(group);
	}

		//The deletion of the groups is not managed by this undo, but by a RemoveTextsGroupCommand
	for(ElementTextItemGroup *group : m_removed_contents.m_texts_groups) {
		new RemoveTextsGroupCommand(group->parentElement(), group, this);
	}

	m_removed_contents.m_texts_groups.clear();
	setPotentialsOfRemovedElements();

		//Get all linkeds table of removed table.
	for (auto table : m_removed_contents.m_tables)
	{
			//Table is already managed, jump to next loop
		if (m_table_scene_hash.contains(table))
			continue;

		auto first_table  = table; //The first table if the table is linked to another
		while(first_table->previousTable())
			first_table = first_table->previousTable();
		auto current_table = first_table;

		m_table_scene_hash.insert(first_table, qobject_cast<Diagram *>(first_table->scene()));
		while (current_table->nextTable())
		{
			current_table = current_table->nextTable();
			m_table_scene_hash.insert(current_table, qobject_cast<Diagram *>(current_table->scene()));
		}
	}

		//The deleted symbols take their terminal with them out of their
		//terminal block, and the bridges they are in lose them: the
		//count of a bridge goes down, and one left with a single
		//terminal is no bridge any more. The undo puts both back the
		//way they were, every terminal in its place.
	const QSet<Element *> deleted_ = deletedSymbols(m_removed_contents);
	for (const auto &terminal : m_removed_contents.m_terminal_elements)
	{
		if (terminal.isNull() || !terminal->parentTerminalStrip()) {
			continue;
		}
		TerminalStrip *strip_ = terminal->parentTerminalStrip();
		const auto real_ = terminal->realTerminal();
		const auto physical_ = real_ ? real_->physicalTerminal() : QSharedPointer<PhysicalTerminal>();
		if (physical_ && physical_->terminalStrip() == strip_) {
			m_left_terminals.append({strip_, physical_, strip_->pos(physical_),
									 physical_->realTerminals(), real_,
									 physical_->joinedDrawings(), false});
		}
		if (!real_) {
			continue;
		}
		for (const auto &bridge_ : strip_->bridgesOf(real_))
		{
			if (!bridge_) {
				continue;
			}
			LeftBridge *record_ = nullptr;
			for (LeftBridge &left_ : m_left_bridges) {
				if (left_.bridge == bridge_) {
					record_ = &left_;
					break;
				}
			}
			if (!record_) {
				m_left_bridges.append({strip_, bridge_, bridge_->realTerminals(), {}, false});
				record_ = &m_left_bridges.last();
			}
				//A level that stays, drawn by its next drawing, stays in
				//the bridge: that drawing takes the terminal's place there
				//(TerminalStrip::removeDeletedTerminal, issue #2136)
			if (drawnElsewhere(real_, deleted_)) {
				continue;
			}
			record_->leaving << real_;
		}
	}

	setText(QString(QObject::tr(
				"delete %1",
				"undo caption - %1 is a sentence listing the removed content"))
		.arg(m_removed_contents.sentence(DiagramContent::All)));
	//Table is now managed by m_table_scene_hash,
	//we clear the tables of m_removed_content
	m_removed_contents.m_tables.clear();
	m_diagram->qgiManager().manage(m_removed_contents.items(DiagramContent::All));
		//A circuit instance whose last symbol goes leaves the project
		//with it
	RemoveCircuitInstancesCommand::forDeletedContent(m_diagram, m_removed_contents, this);
}

DeleteQGraphicsItemCommand::~DeleteQGraphicsItemCommand()
{
	m_diagram->qgiManager().release(m_removed_contents.items(DiagramContent::All));
}

/**
 * @brief DeleteQGraphicsItemCommand::hasNonDeletableTerminal
 * Return true if @content have terminal element which can't be deleted.
 * The reason why a terminal can't be deleted is because they have bridge
 * or belong to a physical terminal with more than one level.
 * @param diagram
 * @param content
 * @param dialog
 * @return
 */
bool DeleteQGraphicsItemCommand::hasNonDeletableTerminal(const DiagramContent &content)
{
    if (!content.m_terminal_elements.isEmpty())
    {
        for (const auto &terminal : content.m_terminal_elements)
        {
            if (!terminal.isNull())
            {
                if (terminal->parentTerminalStrip()
                    && !drawnElsewhere(terminal->realTerminal(),
                                       deletedSymbols(content))
                    && (terminal->realTerminal()->isBridged()
                        || terminal->realTerminal()->physicalTerminal()->levelCount() != 1)) {
                    return true;
                }
            }
        }
    }

    return false;
}

/**
 * @brief DeleteQGraphicsItemCommand::hasMultiLevelTerminal
 * Return true if @a content holds a terminal element which belongs to a
 * physical terminal with more than one level. Such a one is left to the
 * terminal strip editor for now: which level of the terminal goes with
 * the symbol is not decided yet.
 * @param content
 */
bool DeleteQGraphicsItemCommand::hasMultiLevelTerminal(const DiagramContent &content)
{
	for (const auto &terminal : content.m_terminal_elements)
	{
		if (!terminal.isNull()
			&& terminal->parentTerminalStrip()
			&& !drawnElsewhere(terminal->realTerminal(),
							   deletedSymbols(content))
			&& terminal->realTerminal()->physicalTerminal()
			&& terminal->realTerminal()->physicalTerminal()->levelCount() != 1) {
			return true;
		}
	}

	return false;
}

/**
	@brief DeleteQGraphicsItemCommand::setPotentialsOfRemovedElements
	This function creates new conductors (if needed) for conserve the electrical potentials
	present at the terminals of each removed elements.
*/
void DeleteQGraphicsItemCommand::setPotentialsOfRemovedElements()
{
	for (Element *elmt : m_removed_contents.m_elements)
	{
			//a list of terminals who have at least two conductors docked in,
			//each once per medium: the wires left are joined medium by
			//medium, never two media together (the user may have joined
			//them by hand, QElectroTech does not)
		QList<std::pair<Terminal *, TerminalData::Medium>> terminals_list;
		const QMetaEnum media = QMetaEnum::fromType<TerminalData::Medium>();
		for (Terminal *t : elmt->terminals()) {
			if (t->conductors().size() >= 2) {
				for (int i = 0 ; i < media.keyCount() ; ++i) {
					terminals_list.append({t, TerminalData::Medium(media.value(i))});
				}
			}
		}
		if (terminals_list.isEmpty()) {
			continue;
		}

		for (const auto &[t, medium] : terminals_list)
		{
				//All new created conductors will be docked to hub_terminal
			Terminal *hub_terminal = nullptr;
			QList<Terminal *> terminals_to_connect_list;

			for (Conductor *c : t->conductors())
			{
				Terminal *other_terminal = c->terminal1 == t ? c->terminal2 : c->terminal1;

				if (m_removed_contents.items(DiagramContent::Elements).contains(other_terminal->parentElement()))
				{
					other_terminal = terminalInSamePotential(other_terminal, c);
					if (other_terminal == nullptr) {
						continue;
					}
				}
				if (other_terminal->medium() != medium) {
					continue;
				}

				terminals_to_connect_list.append(other_terminal);
				if (hub_terminal == nullptr) {
					hub_terminal = other_terminal;
				}
					//hub_terminal must be the terminal the more at top left of the diagram.
				else if (other_terminal->scenePos().x() < hub_terminal->scenePos().x()) {
					hub_terminal = other_terminal;
				}
				else if (other_terminal->scenePos().x() == hub_terminal->scenePos().x()) {
					if (other_terminal->scenePos().y() < hub_terminal->scenePos().y()) {
						hub_terminal = other_terminal;
					}
				}
			}

			terminals_to_connect_list.removeAll(hub_terminal);
			if (hub_terminal == nullptr || terminals_to_connect_list.isEmpty()) {
				continue;
			}
				//A nozzle takes one pipe: two pipes left become one, more
				//cannot be joined without a tee symbol
			if (medium == TerminalData::Pipe && terminals_to_connect_list.size() > 1) {
				continue;
			}

				//Those of a line of this medium: a wire takes nothing from a
				//pipe on the same terminal
			const QList<Conductor *> docked = hub_terminal->conductors();
			ConductorProperties properties = docked.first()->properties();
			for (const Conductor *c : docked) {
				if (c->medium() == medium) {
					properties = c->properties();
					break;
				}
			}
				//The section a cable gives its core stays with the core:
				//no cable lists the wires made here
			properties.dropCableSection();

				//Every terminal to the hub (a star), or, when the project
				//limits the wires per terminal (discussion #1158), one after
				//another (a chain): a star gives the hub a wire per other
				//terminal, which the limit forbids.
			QList<std::pair<Terminal *, Terminal *>> pairs;
			const QETProject *project = hub_terminal->diagram() ? hub_terminal->diagram()->project() : nullptr;
			if (project && WiringRules::chainsWires(project->wiringRules(), WiringRules::masterEnabled()))
			{
				QList<Terminal *> chain {hub_terminal};
				chain << terminals_to_connect_list;
				QList<QPointF> points;
				for (Terminal *ct : std::as_const(chain)) {
					points << ct->scenePos();
				}
				const QList<int> order = WiringRules::chainOrder(points);
				for (int i = 1 ; i < order.size() ; ++i) {
					pairs.append(std::make_pair(chain.at(order.at(i - 1)), chain.at(order.at(i))));
				}
			}
			else
			{
				for (Terminal *t : std::as_const(terminals_to_connect_list)) {
					pairs.append(std::make_pair(hub_terminal, t));
				}
			}

			for (const auto &new_pair : std::as_const(pairs))
			{
					//If a conductor was already created between these two terminals
					//in this undo command, from another removed element, we do nothing
				bool exist_ = false;
				for (std::pair<Terminal *, Terminal *> pair : m_connected_terminals)
				{
					if  (pair.first == new_pair.first && pair.second == new_pair.second) {
						exist_ = true;
						continue;
					} else if (pair.first == new_pair.second && pair.second == new_pair.first) {
						exist_ = true;
						continue;
					}
				}

				if (exist_ == false)
				{
					m_connected_terminals.append(new_pair);
					qInfo() << "m_connected_terminals" << m_connected_terminals;
					Conductor *new_cond = new Conductor(new_pair.first, new_pair.second);
					new_cond->setProperties(properties);
						//The wire that joins the two left by the removed
						//symbol gets its uuid from its two ends, as a wire
						//saved without one does on load (Diagram::fromXml()):
						//the same deletion then saves the same file every
						//time, not a random uuid each run (F115)
					if (QETProject *wire_project = new_pair.second->diagram()
							? new_pair.second->diagram()->project() : nullptr) {
						auto end = [](const Terminal *t) {
							return t->parentElement()->uuid().toString()
									+ QLatin1Char('/') + t->stableUuid().toString();
						};
						QStringList ends{end(new_pair.first), end(new_pair.second)};
						ends.sort();
						new_cond->setUuid(wire_project->derivedItemUuid(
								QStringLiteral("conductor"), ends.join(QLatin1Char('\n'))));
					}
					new AddGraphicsObjectCommand(new_cond, new_pair.second->diagram(), QPointF(), this);
				}
			}
		}
	}
}

/**
	@brief DeleteQGraphicsItemCommand::terminalInSamePotential
	Return a terminal at the same potential of terminal,
	by traveling through the conductors connected to terminal
	only if the owner element of the terminal
	is not delete by this undo command.
	Return nullptr if a terminal can't be found.
	@param terminal - terminal from search
	@param conductor_to_exclude - a conductor to exlcude from search.
	@return
*/
Terminal *DeleteQGraphicsItemCommand::terminalInSamePotential(
		Terminal *terminal,
		Conductor *conductor_to_exclude)
{
	QList<Conductor *> conductor_list = terminal->conductors();
	conductor_list.removeAll(conductor_to_exclude);
	for(Conductor *c : conductor_list)
	{
		Terminal *other_terminal = c->terminal1 == terminal ? c->terminal2 : c->terminal1;
		if(!m_removed_contents.items(DiagramContent::Elements).contains(other_terminal->parentElement())) {
			return other_terminal;
		}
	}
		//No one of direct conductor of terminal are docked to an element which is not removed
	for(Conductor *c : conductor_list)
	{
		Terminal *other_terminal = c->terminal1 == terminal ? c->terminal2 : c->terminal1;
		Terminal *terminal_to_return = terminalInSamePotential(other_terminal, c);
		if (terminal_to_return != nullptr) {
			return  terminal_to_return;
		}
	}

	return nullptr;
}

/**
	@brief DeleteQGraphicsItemCommand::undo
	Undo this command
*/
void DeleteQGraphicsItemCommand::undo()
{
	m_diagram->showMe();

	for(QGraphicsItem *item : m_removed_contents.items())
		m_diagram->addItem(item);

		//We relink element after every element was added to diagram
	for(Element *e : m_removed_contents.m_elements)
		for(Element *elmt : m_link_hash[e])
				e->linkToElement(elmt);

	for (auto it = m_left_waiting.cbegin() ; it != m_left_waiting.cend() ; ++it)
		DeviceById::setKeptId(it.key(), it.value().first);

	for(DynamicElementTextItem *deti : m_removed_contents.m_element_texts)
	{
		if(m_elmt_text_hash.contains(deti))
			m_elmt_text_hash.value(deti)->addDynamicTextItem(deti);
		else if (m_grp_texts_hash.contains(deti))
		{
			Element *elmt = m_grp_texts_hash.value(deti)->parentElement();
			elmt->addDynamicTextItem(deti);
			elmt->addTextToGroup(deti, m_grp_texts_hash.value(deti));
		}
	}

	for (auto table : m_table_scene_hash.keys())
	{
		if (!m_table_scene_hash.value(table).isNull()) {
			m_table_scene_hash.value(table)->addItem(table);
		}
	}

		//Back on the sheet and linked again: the cables which run over
		//this report claim their wire on the other side once more.
	for (Element *e : m_removed_contents.m_elements) {
		if (e && (e->linkType() & Element::AllReport)) {
			CableManager::refreshLabels(m_diagram->project());
			break;
		}
	}

		//The wires are back on the sheet: a mark of a cable which stood
		//on one of them while they were gone takes that wire again
	if (m_removed_contents.count(DiagramContent::AnyConductor)) {
		CableManager::rebindOrphanCores(m_diagram->project());
	}

		//The terminals the deleted symbols took with them come back to
		//their place in their terminal block: every level of a
		//multi-level terminal in the place it had, the last one first so
		//every one of them finds its place again
	for (auto it = m_left_terminals.crbegin() ; it != m_left_terminals.crend() ; ++it)
	{
		if (!it->strip || !it->physical) {
			continue;
		}
		it->physical->setTerminals(it->levels);
		it->physical->setJoinedDrawings(it->joined);
		if (it->left_strip) {
			it->strip->insertTerminals(it->position, {it->physical});
		}
	}

		//The bridges the deleted terminals left come back the way they
		//were: what stayed is taken off first, so every terminal of a
		//bridge returns in the place it had
	for (const LeftBridge &left_ : m_left_bridges)
	{
		if (left_.dissolved && left_.strip) {
			left_.strip->restoreBridge(left_.bridge);
		}
		if (left_.bridge) {
			left_.bridge->removeTerminals(left_.bridge->realTerminals());
			left_.bridge->addTerminals(left_.terminals);
		}
	}

	QUndoCommand::undo();
}

/**
	@brief DeleteQGraphicsItemCommand::redo
	Redo the delete command
*/
void DeleteQGraphicsItemCommand::redo()
{
	m_diagram -> showMe();

		//The bridges the deleted terminals are in lose them, and one
		//left with a single terminal is no bridge any more
	for (LeftBridge &left_ : m_left_bridges)
	{
		if (left_.bridge) {
			left_.bridge->removeTerminals(left_.leaving);
			if (!left_.dissolved && left_.bridge->realTerminals().size() < 2) {
				left_.dissolved = true;
			}
			if (left_.dissolved && left_.strip) {
				left_.strip->removeBridge(left_.bridge);
			}
		}
	}

		//The deleted symbols take their terminal with them out of their
		//terminal block: what the terminal strip editor shows follows.
		//A block with one level goes with it; a level of a bigger block
		//leaves and the block stays -- until the last level goes, and
		//the block goes with it too.
	for (LeftTerminal &left_ : m_left_terminals)
	{
		if (!left_.strip || !left_.physical || !left_.leaving) {
			continue;
		}
		const auto physical_of_leaving_ = left_.leaving->physicalTerminal();
			//A further drawing of a level only leaves the level, and a
			//level with further drawings stays, drawn by the next one
			//(issue #2136)
		const bool drawn_elsewhere_ = physical_of_leaving_
				&& (physical_of_leaving_->isJoinedDrawing(left_.leaving)
					|| !physical_of_leaving_->joinedDrawingsOf(
							left_.leaving).isEmpty());
		left_.left_strip = !drawn_elsewhere_
			&& (left_.levels.size() <= 1
				|| (physical_of_leaving_
						&& physical_of_leaving_->realTerminalCount() <= 1));
		if (left_.left_strip) {
			left_.strip->removeTerminal(left_.physical);
		} else {
			left_.strip->removeDeletedTerminal(left_.leaving);
		}
	}

	for(Conductor *c : m_removed_contents.conductors(DiagramContent::AnyConductor))
	{
			//If option one text per folio is enable, and the text item of
			//current conductor is visible (that mean the conductor have the single displayed text)
			//We call adjustTextItemPosition to other conductor at the same potential to keep
			//a visible text on this potential.
			//wantsVisible(): also while wire texts are hidden (View > Show)
		if (m_diagram -> defaultConductorProperties.m_one_text_per_folio && ShownKinds::wantsVisible(c -> textItem()))
		{
			QList <Conductor *> conductor_list;
			conductor_list << c -> relatedPotentialConductors(false).values();
			if (conductor_list.count())
				conductor_list.first() -> calculateTextItemPosition();
		}
	}

	for(Element *e : m_removed_contents.m_elements)
	{
			//Get linked element, for relink it at undo
		if (!e->linkedElements().isEmpty())
			m_link_hash.insert(e, e->linkedElements());
	}

		//The contacts of a deleted device wait for it, where they may
		//(QETProject::contactsFollowId()): its ID is read while it is there
	m_left_waiting.clear();
	for (Element *e : m_removed_contents.m_elements)
	{
		if (e->linkType() != Element::Master
			|| e->elementData().m_master_type == ElementData::PLC) continue;
		for (Element *contact : m_link_hash.value(e))
			if (DeviceById::canWait(contact) && !m_removed_contents.m_elements.contains(contact))
				m_left_waiting.insert(contact, {DeviceById::keptId(contact),
												DeviceById::idToWaitFor(contact, e)});
	}

	for(DynamicElementTextItem *deti : m_removed_contents.m_element_texts)
	{
		if(deti->parentGroup() && deti->parentGroup()->parentElement())
			deti->parentGroup()->parentElement()->removeTextFromGroup(deti, deti->parentGroup());

		deti->parentElement()->removeDynamicTextItem(deti);
		deti->setParentItem(nullptr);
	}

	for (auto table : m_table_scene_hash.keys())
	{
		if (!m_table_scene_hash.value(table).isNull()) {
			m_table_scene_hash.value(table)->removeItem(table);
		}
	}

	for(QGraphicsItem *item : m_removed_contents.items())
		m_diagram->removeItem(item);

	for (auto it = m_left_waiting.cbegin() ; it != m_left_waiting.cend() ; ++it)
		DeviceById::setKeptId(it.key(), it.value().second);

		//A folio report carries a cable core over to the next sheet:
		//taking one away (putting it back is undo, below) changes which
		//wires belong to which cable, so the cable fields are worked
		//out again straight away.
	for (Element *e : m_removed_contents.m_elements) {
		if (e && (e->linkType() & Element::AllReport)) {
			CableManager::refreshLabels(m_diagram->project());
			break;
		}
	}

		//The wires are gone, but the marks of the cable cores they were
		//stand on: whichever wire comes to stand on one of them again
		//takes it (CableManager::rebindOrphanCores)
	if (m_removed_contents.count(DiagramContent::AnyConductor)) {
		CableManager::rebindOrphanCores(m_diagram->project());
	}

	QUndoCommand::redo();
}
