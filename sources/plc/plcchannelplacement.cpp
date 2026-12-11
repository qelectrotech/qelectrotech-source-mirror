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
#include "plcchannelplacement.h"

#include "../diagram.h"
#include "../diagramevent/diagrameventaddelement.h"
#include "../qetgraphicsitem/element.h"
#include "../qetproject.h"
#include "../undocommand/linkelementcommand.h"

#include <QApplication>
#include <QTimer>

#include <algorithm>

namespace {
		/// Where the split PLC symbols are in the collection
	const QString library_folder = QStringLiteral(
		"common://10_electric/10_allpole/395_electronics_semiconductors/"
		"41_PLC_controllers/10_split_plc/");

	bool isCard(const Element *element)
	{
		return element && element->linkType() == Element::Master
				&& element->elementData().m_master_type == ElementData::PLC;
	}
}

QList<int> PlcChannelPlacement::freeEntries(const Element *card)
{
	QList<int> entries;
	if (!isCard(card)) return entries;
	const int count = card->elementData().plcMasterData().ios.size();
	for (int i = 0 ; i < count ; ++i)
		if (!card->linkedSlaveForIo(i)) entries << i;
	return entries;
}

QList<QPair<Element *, QList<int>>> PlcChannelPlacement::cardsWithFreeEntries(
		QETProject *project)
{
	QList<QPair<Element *, QList<int>>> cards;
	if (!project) return cards;
	for (Diagram *diagram : project->diagrams()) {
		for (Element *element : diagram->elements()) {
			if (!isCard(element)) continue;
			const QList<int> free = freeEntries(element);
			if (!free.isEmpty()) cards.append({element, free});
		}
	}
	return cards;
}

ElementsLocation PlcChannelPlacement::librarySymbol(
		ElementData::PlcIOType type)
{
	QString name;
	switch (type) {
		case ElementData::EntreeDigitale:
		case ElementData::EntreeUniverselle:
			name = QStringLiteral("plc_channel_di");
			break;
		case ElementData::SortieDigitale:
		case ElementData::SortieUniverselle:
			name = QStringLiteral("plc_channel_do");
			break;
		case ElementData::EntreeAnalogique:
			name = QStringLiteral("plc_channel_ai");
			break;
		case ElementData::SortieAnalogique:
			name = QStringLiteral("plc_channel_ao");
			break;
	}
	const ElementsLocation location(
			library_folder + name + QStringLiteral(".elmt"));
	if (!location.exist() || !isChannelSymbol(location))
		return ElementsLocation();
	return location;
}

bool PlcChannelPlacement::isChannelSymbol(const ElementsLocation &location)
{
	if (!location.isElement() || !location.exist()) return false;
	ElementData data;
	data.fromXml(location.xml());
	return data.m_type == ElementData::Slave
			&& data.m_slave_type == ElementData::PLCSlave;
}

DiagramEventAddElement *PlcChannelPlacement::begin(Element *card, int index,
		const ElementsLocation &symbol, Diagram *diagram, QPointF pos,
		std::function<void(Element *)> dropped)
{
	if (!diagram || diagram->isReadOnly() || !isCard(card)
		|| !freeEntries(card).contains(index) || !isChannelSymbol(symbol))
		return nullptr;
	ElementsLocation location = symbol;
	auto *placing = new DiagramEventAddElement(location, diagram, pos);
	QPointer<Element> target = card;
	placing->placeOnce([target, index, dropped]
					   (Element *placed, QUndoCommand *undo) {
		if (!target || !placed) return;
			//Linked in the undo step of the placing: one undo takes the
			//channel away, link and all
		auto *link = new LinkElementCommand(placed, undo);
		link->setLink(target.data());
		link->setGroupIndex(index);
		if (dropped) dropped(placed);
	});
	return placing;
}

PlcChannelSequence::PlcChannelSequence(Element *card, int first,
		const QHash<int, ElementsLocation> &symbols, Diagram *diagram,
		QPointF pos, bool go_on, QObject *parent) :
	QObject(parent),
	m_card(card),
	m_entry(first),
	m_symbols(symbols),
	m_diagram(diagram),
	m_pos(Diagram::snapToGrid(pos)),
	m_go_on(go_on)
{}

bool PlcChannelSequence::start()
{
	return placeEntry(m_entry);
}

bool PlcChannelSequence::placeEntry(int index)
{
	if (!m_card || !m_diagram) return false;
	const auto ios = m_card->elementData().plcMasterData().ios;
	if (index < 0 || index >= ios.size()) return false;
	const ElementsLocation symbol =
			m_symbols.value(int(ios.at(index).type));
		//Told whether the channel was dropped, or the placing given up
	QPointer<PlcChannelSequence> self = this;
	DiagramEventAddElement *placing = PlcChannelPlacement::begin(
				m_card, index, symbol, m_diagram, m_pos,
				[self](Element *placed) {
		if (!self) return;
		self->m_dropped = true;
		self->m_pos = placed->pos();
	});
	if (!placing) return false;
	m_entry = index;
	m_dropped = false;
	m_ended = false;
		//The folio deletes a placing when it ends, and when another
		//tool takes its place without it ending
	connect(placing, &QObject::destroyed, this,
			&PlcChannelSequence::placingEnded, Qt::QueuedConnection);
	m_diagram->setEventInterface(placing);
	return true;
}

/**
	@brief PlcChannelSequence::nextEntry
	@return the next free entry of the card after the last one placed,
	else the first free one, which has a symbol for its type; -1 when
	none has
*/
int PlcChannelSequence::nextEntry() const
{
	if (!m_card) return -1;
	const auto ios = m_card->elementData().plcMasterData().ios;
	QList<int> free = PlcChannelPlacement::freeEntries(m_card);
	std::stable_partition(free.begin(), free.end(),
						  [this](int entry) {return entry > m_entry;});
	for (int entry : std::as_const(free))
		if (m_symbols.value(int(ios.at(entry).type)).exist())
			return entry;
	return -1;
}

/**
	@brief PlcChannelSequence::skippedEntries
	@return the free entries of the card left because there is no
	symbol for their type
*/
int PlcChannelSequence::skippedEntries() const
{
	if (!m_card) return 0;
	const auto ios = m_card->elementData().plcMasterData().ios;
	int skipped = 0;
	for (int entry : PlcChannelPlacement::freeEntries(m_card))
		if (!m_symbols.value(int(ios.at(entry).type)).exist())
			++skipped;
	return skipped;
}

void PlcChannelSequence::placingEnded()
{
	if (m_ended) return;
	m_ended = true;
	if (m_dropped) ++m_placed;
	if (m_dropped && m_go_on && m_diagram) {
		const int next = nextEntry();
			//Nothing more to place: entries left have no symbol
		m_ran_out = next < 0;
		if (next >= 0) {
				//After the double click time: a second click on the
				//channel just dropped is not taken for a double click,
				//which would end the next placing
			QTimer::singleShot(QApplication::doubleClickInterval(), this,
							   [this, next]() {
					//The hand may have taken another tool, or gone to
					//another folio, while the next channel waited: it is
					//not placed over that
				if (!m_diagram || m_diagram->eventInterfaceIsRunning()
						|| !folioShown() || !placeEntry(next)) {
					finish();
				}
			});
			return;
		}
	}
	finish();
}

/**
	@brief PlcChannelSequence::folioShown
	@return false if the folio has views and none is on show (its tab was
	left); a folio with no view at all counts as shown
*/
bool PlcChannelSequence::folioShown() const
{
	const auto views = m_diagram->views();
	if (views.isEmpty()) return true;
	for (QGraphicsView *view : views) {
		if (view->isVisible()) return true;
	}
	return false;
}

void PlcChannelSequence::finish()
{
	emit finished(m_placed, m_ran_out ? skippedEntries() : 0);
	deleteLater();
}
