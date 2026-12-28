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
#ifndef PHYSICALTERMINAL_H
#define PHYSICALTERMINAL_H

#include <QSharedPointer>
#include <QDomElement>
#include <QPointer>
#include <QUuid>
#include <QVector>

class RealTerminal;
class TerminalStrip;

/**
 * @brief The PhysicalTerminal class
 * Represent a physical terminal.
 * A physical terminal is composed a least by one RealTerminal.
 * When a physical terminal have more than one real terminal
 * that mean the physical terminal have levels (one by real terminal).
 * The index of real terminals returned by the function terminals()
 * is the same as the real level of the real terminal, the index are from back to front.
 *
 * Example for a 3 levels terminal.
 * index 0 = back (mounting plate)
 * index 1 = middle
 * index 2 = front (electrical cabinet door)
 *
 *	m
 *	o	  _
 *	u	 | |
 *	n	 | | _
 *	t	 | || |
 *	i	 | || | _
 *	n	 | || || |   d
 *	g	 |0||1||2|   o
 *		 | || ||_|   o
 *	p	 | || |      r
 *	l	 | ||_|
 *	a	 | |
 *	t	 |_|
 *	e
 *
 *
 */
class PhysicalTerminal
{
		friend class TerminalStrip;
		friend class RealTerminal;
		friend class DeleteQGraphicsItemCommand;

	private:
		PhysicalTerminal(TerminalStrip *parent_strip, QVector<QSharedPointer<RealTerminal>> terminals);
		QSharedPointer<PhysicalTerminal> sharedRef();
		QWeakPointer<PhysicalTerminal> weakRef();

		QDomElement toXml(QDomDocument &parent_document) const;

		void setTerminals(const QVector<QSharedPointer<RealTerminal>> &terminals);
		void addTerminal(const QSharedPointer<RealTerminal> &terminal);
			///Take @p terminal out of this block. A level's own terminal
			///takes its joined drawings out with it, unless @p keep_level:
			///the level then stays, drawn by its next drawing -- what
			///deleting its symbol from a folio does (issue #2136)
		bool removeTerminal(const QSharedPointer<RealTerminal> &terminal,
				bool keep_level = false);

		bool setLevelOf(const QSharedPointer<RealTerminal> &terminal, int level);
		void sortByStage();

		void setParentStrip(TerminalStrip *strip);

			///Join @p drawing to the level of @p head: one more drawing of
			///that level of this block, on another folio (issue #2136)
		bool joinDrawing(const QSharedPointer<RealTerminal> &head,
						 const QSharedPointer<RealTerminal> &drawing);
		bool unjoinDrawing(const QSharedPointer<RealTerminal> &drawing);
			///The symbols of this block show where its other drawings are:
			///called when one was joined or left
		void updateDrawingTexts() const;

	public:
			///One further drawing of a level of this block: @a drawing
			///shows the same terminal as @a head, the level's own
		struct JoinedDrawing
		{
			QSharedPointer<RealTerminal> head;
			QSharedPointer<RealTerminal> drawing;
				///The stage @a drawing had when it was joined, given back
				///to it when an undo joins it again
			int own_stage{-1};
		};

		PhysicalTerminal(){}
		~PhysicalTerminal();

		TerminalStrip* terminalStrip() const;
		int levelCount() const;
		int levelOf(const QSharedPointer<RealTerminal> &terminal) const;
		QVector<QSharedPointer<RealTerminal>> realTerminals() const;
		QSharedPointer<RealTerminal> realTerminal(int pos) const;
		QUuid uuid() const;
		int pos() const;
		int realTerminalCount() const;

			///The further drawings joined to the levels of this block;
			///realTerminals() gives only the level's own, so whatever
			///counts levels is not changed by a join
		QVector<JoinedDrawing> joinedDrawings() const { return m_joined; }
		void setJoinedDrawings(const QVector<JoinedDrawing> &joined);
		QVector<QSharedPointer<RealTerminal>> joinedDrawingsOf(
				const QSharedPointer<RealTerminal> &head) const;
		bool isJoinedDrawing(
				const QSharedPointer<RealTerminal> &terminal) const;
			///The level's own terminal of @p terminal: itself, or the
			///head it is a joined drawing of
		QSharedPointer<RealTerminal> headOf(
				const QSharedPointer<RealTerminal> &terminal) const;

		static QString xmlTagName();
		static QString drawingOfXmlAttribute();

	private:
		QPointer<TerminalStrip> m_parent_terminal_strip;
		QVector<QSharedPointer<RealTerminal>> m_real_terminal;
		QVector<JoinedDrawing> m_joined;
		QUuid m_uuid = QUuid::createUuid();
		QWeakPointer<PhysicalTerminal> m_this_weak;
};

#endif // PHYSICALTERMINAL_H
