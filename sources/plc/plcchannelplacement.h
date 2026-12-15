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
#ifndef PLCCHANNELPLACEMENT_H
#define PLCCHANNELPLACEMENT_H

#include "../ElementsCollection/elementslocation.h"
#include "../properties/elementdata.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QPointF>

#include <functional>

class Diagram;
class DiagramEventAddElement;
class Element;
class QETProject;

/**
	@brief The PlcChannelPlacement namespace
	IEC 61082-1 (7.4.7, A.5) draws a PLC card once, as an overview of its
	channels, and each channel on the folio where it is used. A channel
	symbol is placed the way a symbol of the collections is, where the
	user clicks, and linked to a free entry of the card's I/O table in
	the same undo step.

	A card is a PLC master (ElementData::PLC); an entry is free when no
	channel symbol is linked to it (Element::linkedSlaveForIo()). A
	channel symbol is a PLC slave (ElementData::PLCSlave).
*/
namespace PlcChannelPlacement
{
		/// The free entries of @p card, in the order of its table
	QList<int> freeEntries(const Element *card);

		/// The PLC cards of the built folios of @p project that have a
		/// free entry, folio by folio, each with its free entries
	QList<QPair<Element *, QList<int>>> cardsWithFreeEntries(
			QETProject *project);

		/// The channel symbol of the collection for an entry of @p type,
		/// when the collection has it (the split PLC symbols of
		/// qelectrotech-elements); an invalid location else
	ElementsLocation librarySymbol(ElementData::PlcIOType type);

		/// Whether @p location is a symbol that can be linked to a card
		/// entry: a PLC slave
	bool isChannelSymbol(const ElementsLocation &location);

		/// The placing of @p symbol on @p diagram, linked to entry
		/// @p index of @p card once dropped, and then given to
		/// @p dropped; nullptr when it cannot be placed (read-only
		/// folio, missing symbol, entry taken)
	DiagramEventAddElement *begin(
			Element *card, int index, const ElementsLocation &symbol,
			Diagram *diagram, QPointF pos,
			std::function<void(Element *)> dropped = {});
}

/**
	@brief The PlcChannelSequence class
	Places the channels of one card one after the other: once one is
	dropped, the next free entry of the card follows the mouse, until
	the user gives up (Escape, right click) or every entry is linked.
*/
class PlcChannelSequence : public QObject
{
	Q_OBJECT
	public:
		PlcChannelSequence(Element *card, int first,
						   const QHash<int, ElementsLocation> &symbols,
						   Diagram *diagram, QPointF pos,
						   bool go_on, QObject *parent = nullptr);
			/// Start placing the first entry; false when it cannot be
		bool start();

	signals:
			/// The sequence is over: @p placed channels were placed;
			/// when it ran out, @p skipped free entries of the card were
			/// left, having no symbol for their type (0 when the user
			/// gave up)
		void finished(int placed, int skipped);

	private:
		bool placeEntry(int index);
		void placingEnded();
		bool folioShown() const;
		void finish();
		int nextEntry() const;
		int skippedEntries() const;

		QPointer<Element> m_card;
		int m_entry = -1;
		QHash<int, ElementsLocation> m_symbols;
		QPointer<Diagram> m_diagram;
		QPointF m_pos;
		bool m_go_on = true;
		bool m_dropped = false;
		bool m_ended = false;
			/// Ended because no free entry has a symbol for its type
		bool m_ran_out = false;
		int m_placed = 0;
};

#endif // PLCCHANNELPLACEMENT_H
