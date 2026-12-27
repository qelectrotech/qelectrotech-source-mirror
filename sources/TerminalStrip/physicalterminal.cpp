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
#include "physicalterminal.h"

#include <algorithm>
#include "terminalstriplabels.h"
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminalelement.h>
#include "realterminal.h"
#include "terminalstrip.h"

/**
 * @brief PhysicalTerminal
 * @param parent_strip : Parent terminal strip
 * @param terminals : A vector of real terminals
 * who compose this physical terminal.
 * \p terminals must have at least one terminal
 */
PhysicalTerminal::PhysicalTerminal(TerminalStrip *parent_strip,
								   QVector<QSharedPointer<RealTerminal>> terminals) :
	m_parent_terminal_strip(parent_strip),
	m_real_terminal(terminals)
{
	for (const auto &real_t : m_real_terminal) {
		if (real_t) {
			real_t->setPhysicalTerminal(sharedRef());
		}
	}
}

/**
 * @brief PhysicalTerminal::sharedRef
 * @return a QSharedPointer of this
 */
QSharedPointer<PhysicalTerminal> PhysicalTerminal::sharedRef()
{
	QSharedPointer<PhysicalTerminal> this_shared(this->weakRef());
	if (this_shared.isNull())
	{
		this_shared = QSharedPointer<PhysicalTerminal>(this);
		m_this_weak = this_shared.toWeakRef();
	}

	return this_shared;
}

/**
 * @brief PhysicalTerminal::weakRef
 * @return a QWeakPointer of this, weak pointer can be null
 */
QWeakPointer<PhysicalTerminal> PhysicalTerminal::weakRef() {
	return m_this_weak;
}

/**
 * @brief toXml
 * @param parent_document
 * @return this physical terminal to xml
 */
QDomElement PhysicalTerminal::toXml(QDomDocument &parent_document) const
{
	auto root_elmt = parent_document.createElement(this->xmlTagName());
	for (auto &real_t : m_real_terminal)
	{
		root_elmt.appendChild(real_t->toXml(parent_document));
			//Its further drawings straight after it, each naming it: a
			//version without joins reads them as more levels, so nothing
			//is lost when it opens the project (issue #2136)
		for (const auto &joined : m_joined)
		{
			if (joined.head != real_t || !joined.drawing) {
				continue;
			}
			auto xml_drawing = joined.drawing->toXml(parent_document);
			xml_drawing.setAttribute(drawingOfXmlAttribute(),
									 real_t->elementUuid().toString());
			root_elmt.appendChild(xml_drawing);
		}
	}

	return root_elmt;
}

/**
 * @brief setTerminals
 * Set the RealTerminal who compose this physical terminal.
 * The position of the RealTerminal in @a terminals
 * represent the level of these in this physical terminal.
 * @param terminals
 */
void PhysicalTerminal::setTerminals(const QVector<QSharedPointer<RealTerminal>> &terminals) {
	m_real_terminal = terminals;
	for (const auto &real_t : m_real_terminal) {
		if (real_t) {
			real_t->setPhysicalTerminal(sharedRef());
		}
	}
}

/**
 * @brief addTerminals
 * Append the real terminal @a terminal
 * to this physical terminal.
 * @param terminal
 */
void PhysicalTerminal::addTerminal(const QSharedPointer<RealTerminal> &terminal) {
	m_real_terminal.append(terminal);
	terminal->setPhysicalTerminal(sharedRef());
}

/**
 * @brief removeTerminal
 * Remove @a terminal from the list of real terminal
 * @param terminal
 * @return true if successfully removed
 */
bool PhysicalTerminal::removeTerminal(
		const QSharedPointer<RealTerminal> &terminal, bool keep_level)
{
		//A joined drawing only leaves its level
	if (unjoinDrawing(terminal)) {
		return true;
	}

	const int index_ = m_real_terminal.indexOf(terminal);
	if (index_ < 0) {
		return false;
	}

	const auto drawings_ = joinedDrawingsOf(terminal);
	if (!keep_level) {
			//The terminal leaves with all its drawings
		for (const auto &drawing_ : drawings_) {
			unjoinDrawing(drawing_);
		}
		m_real_terminal.removeAt(index_);
	}
	else if (drawings_.isEmpty()) {
		m_real_terminal.removeAt(index_);
	}
	else
	{
			//The level stays, drawn by its first further drawing: that
			//one becomes the level's own, the others are joined to it
			//The stage is the level's, so it stays too
		const auto new_head_ = drawings_.first();
		new_head_->setStage(terminal->ownStage());
		m_real_terminal[index_] = new_head_;
		QVector<JoinedDrawing> joined_;
		for (const auto &joined : std::as_const(m_joined))
		{
			if (joined.head != terminal) {
				joined_.append(joined);
			} else if (joined.drawing != new_head_) {
				joined_.append({new_head_, joined.drawing,
								joined.own_stage});
			}
		}
		m_joined = joined_;
	}
	terminal->setPhysicalTerminal(QSharedPointer<PhysicalTerminal>());
	updateDrawingTexts();
	return true;
}

/**
 * @brief PhysicalTerminal::joinDrawing
 * Join @p drawing to the level of @p head, which must be a level of
 * this block. @p drawing must belong to no block.
 * @return true on success
 */
bool PhysicalTerminal::joinDrawing(const QSharedPointer<RealTerminal> &head,
								   const QSharedPointer<RealTerminal> &drawing)
{
	if (!head || !drawing || head == drawing
		|| !m_real_terminal.contains(head)
		|| drawing->physicalTerminal()) {
		return false;
	}
	m_joined.append({head, drawing, drawing->ownStage()});
	drawing->setPhysicalTerminal(sharedRef());
	updateDrawingTexts();
	return true;
}

/**
 * @brief PhysicalTerminal::unjoinDrawing
 * Take the joined drawing @p drawing out of this block
 * @return true if @p drawing was a joined drawing of this block
 */
bool PhysicalTerminal::unjoinDrawing(
		const QSharedPointer<RealTerminal> &drawing)
{
	for (int i = 0 ; i < m_joined.size() ; ++i)
	{
		if (m_joined.at(i).drawing == drawing)
		{
			m_joined.removeAt(i);
			drawing->setPhysicalTerminal(QSharedPointer<PhysicalTerminal>());
			updateDrawingTexts();
			return true;
		}
	}
	return false;
}

/**
 * @brief PhysicalTerminal::setJoinedDrawings
 * Replace the joined drawings of this block with @p joined: what an
 * undo puts back. Every head must be a level of this block.
 */
void PhysicalTerminal::setJoinedDrawings(const QVector<JoinedDrawing> &joined)
{
	for (const auto &old_ : std::as_const(m_joined))
	{
		if (old_.drawing && old_.drawing->physicalTerminal().data() == this) {
			old_.drawing->setPhysicalTerminal(
					QSharedPointer<PhysicalTerminal>());
		}
	}
	m_joined.clear();
	for (const auto &joined_ : joined)
	{
		if (joined_.drawing && m_real_terminal.contains(joined_.head))
		{
			m_joined.append(joined_);
			joined_.drawing->setStage(joined_.own_stage);
			joined_.drawing->setPhysicalTerminal(sharedRef());
		}
	}
	updateDrawingTexts();
}

/**
 * @brief PhysicalTerminal::updateDrawingTexts
 * Refresh the texts of the symbols of this block that show where its
 * other drawings are (issue #2136)
 */
void PhysicalTerminal::updateDrawingTexts() const
{
	auto terminals_ = m_real_terminal;
	for (const auto &joined : m_joined) {
		terminals_.append(joined.drawing);
	}
	for (const auto &real_t : std::as_const(terminals_)) {
		if (real_t)
			if (auto *terminal = qobject_cast<TerminalElement *>(real_t->element()))
				terminal->terminalStripChanged();
	}
}

/**
 * @brief PhysicalTerminal::joinedDrawingsOf
 * @return the further drawings joined to the level of @p head
 */
QVector<QSharedPointer<RealTerminal>> PhysicalTerminal::joinedDrawingsOf(
		const QSharedPointer<RealTerminal> &head) const
{
	QVector<QSharedPointer<RealTerminal>> vector_;
	for (const auto &joined : m_joined) {
		if (joined.head == head) {
			vector_.append(joined.drawing);
		}
	}
	return vector_;
}

/**
 * @brief PhysicalTerminal::isJoinedDrawing
 * @return true if @p terminal is a further drawing of a level of this block
 */
bool PhysicalTerminal::isJoinedDrawing(
		const QSharedPointer<RealTerminal> &terminal) const
{
	for (const auto &joined : m_joined) {
		if (joined.drawing == terminal) {
			return true;
		}
	}
	return false;
}

/**
 * @brief PhysicalTerminal::headOf
 * @return the level's own terminal of @p terminal: @p terminal itself for
 * a level of this block, its head for a joined drawing, null otherwise
 */
QSharedPointer<RealTerminal> PhysicalTerminal::headOf(
		const QSharedPointer<RealTerminal> &terminal) const
{
	if (m_real_terminal.contains(terminal)) {
		return terminal;
	}
	for (const auto &joined : m_joined) {
		if (joined.drawing == terminal) {
			return joined.head;
		}
	}
	return QSharedPointer<RealTerminal>();
}

/**
 * @brief setLevelOf
 * Change the level of \p terminal
 * @param terminal
 * @param level
 */
bool PhysicalTerminal::setLevelOf(const QSharedPointer<RealTerminal> &terminal, int level)
{
	const int i = m_real_terminal.indexOf(terminal);
	if (i >= 0)
	{
		m_real_terminal.swapItemsAt(i, std::min<int>(level, static_cast<int>(m_real_terminal.size())-1));
		return true;
	}
	return false;
}

void PhysicalTerminal::setParentStrip(TerminalStrip *strip)
{
	m_parent_terminal_strip = strip;
		//Its terminals now head, or no longer head, a strip on their
		//folio; the symbols joined to its levels too (issue #2136)
	auto terminals_ = m_real_terminal;
	for (const auto &joined : std::as_const(m_joined)) {
		terminals_.append(joined.drawing);
	}
	for (const auto &real_t : std::as_const(terminals_)) {
		if (real_t && real_t->element())
			if (auto *diagram = real_t->element()->diagram())
				TerminalStripLabels::schedule(diagram);
			//...and their texts that show the strip follow it
		if (real_t)
			if (auto *terminal = qobject_cast<TerminalElement *>(real_t->element()))
				terminal->terminalStripChanged();
	}
}

PhysicalTerminal::~PhysicalTerminal()
{
	for (const auto &real_t : m_real_terminal) {
		if (real_t) {
			real_t->setPhysicalTerminal(QSharedPointer<PhysicalTerminal>());
		}
	}
	for (const auto &joined : m_joined) {
		if (joined.drawing) {
			joined.drawing->setPhysicalTerminal(
					QSharedPointer<PhysicalTerminal>());
		}
	}
}

/**
 * @brief PhysicalTerminal::terminalStrip
 * @return The parent terminal strip ornullptr
 */
TerminalStrip *PhysicalTerminal::terminalStrip() const {
	return m_parent_terminal_strip.data();
}

/**
 * @brief levelCount
 * @return the number of level of this terminal
 */
int PhysicalTerminal::levelCount() const {
	return m_real_terminal.size();
}

/**
 * @brief PhysicalTerminal::sortByStage
 * Order the terminals of the block by their stage, foot first
 */
void PhysicalTerminal::sortByStage()
{
	if (m_real_terminal.size() > 1) {
		std::stable_sort(m_real_terminal.begin(), m_real_terminal.end(),
						 [](const QSharedPointer<RealTerminal> &a, const QSharedPointer<RealTerminal> &b)
						 {
							 return a->stage() < b->stage();
						 });
	}
}

/**
 * @brief levelOf
 * @param terminal
 * @return the level of real terminal \p terminal or
 * -1 if \terminal is not a part of this physicalTerminal
 */
int PhysicalTerminal::levelOf(const QSharedPointer<RealTerminal> &terminal) const {
	return m_real_terminal.indexOf(terminal);
}

/**
 * @brief terminals
 * @return A vector of RealTerminal who compose this PhysicalTerminal
 */
QVector<QSharedPointer<RealTerminal>> PhysicalTerminal::realTerminals() const {
	return m_real_terminal;
}

/**
 * @brief PhysicalTerminal::realTerminal
 * @param pos
 * @return the real terminal at position pos.
 * Note that the returned QSharedPointer can be null
 */
QSharedPointer<RealTerminal> PhysicalTerminal::realTerminal(int pos) const
{
	if (pos < m_real_terminal.size()) {
		return m_real_terminal.at(pos);
	}
	else return QSharedPointer<RealTerminal>{};
}

/**
 * @brief uuid
 * @return the uuid of this physical terminal
 */
QUuid PhysicalTerminal::uuid() const {
	return m_uuid;
}

int PhysicalTerminal::pos() const
{
	if (m_parent_terminal_strip) {
		return m_parent_terminal_strip->pos(m_this_weak);
	} else {
		return -1;
	}
}

int PhysicalTerminal::realTerminalCount() const {
	return m_real_terminal.size();
}

QString PhysicalTerminal::xmlTagName() {
	return QStringLiteral("physical_terminal");
}

/**
 * @brief PhysicalTerminal::drawingOfXmlAttribute
 * @return the attribute of a saved real terminal naming the level's own
 * terminal it is a further drawing of (issue #2136)
 */
QString PhysicalTerminal::drawingOfXmlAttribute() {
	return QStringLiteral("drawing_of");
}
