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
#include "terminalstrip.h"
#include <qetproject.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminalelement.h>
#include <elementprovider.h>
#include <qetxml.h>
#include <autoNum/assignvariables.h>
#include "physicalterminal.h"
#include "realterminal.h"
#include "terminalstripbridge.h"
#include "shield/shieldshapeitem.h"
#include <bridge/bridge.h>
#include <limits>

using shared_real_terminal     = QSharedPointer<RealTerminal>;
using shared_physical_terminal = QSharedPointer<PhysicalTerminal>;

/**
 * @brief TerminalStrip::TerminalStrip
 * @param project
 */
TerminalStrip::TerminalStrip(QETProject *project) :
	QObject(project),
	m_project(project)
{}

/**
 * @brief TerminalStrip::TerminalStrip
 * @param installation
 * @param location
 * @param name
 * @param project
 */
TerminalStrip::TerminalStrip(const QString &installation, const QString &location, const QString &name, QETProject *project) :
	QObject(project),
	m_project(project)
{
	m_data.m_installation = installation;
	m_data.m_location     = location;
	m_data.m_name         = name;
}

void TerminalStrip::setInstallation(const QString &installation) {
	m_data.m_installation = installation;
	emit dataChanged();
}

void TerminalStrip::setLocation(const QString &location) {
	m_data.m_location = location;
	emit dataChanged();
}

void TerminalStrip::setName(const QString &name) {
	if (name == m_data.m_name)
		return;
	m_data.m_name = name;
		//The strip's label at its first terminal reads the name
	emit dataChanged();
}

void TerminalStrip::setComment(const QString &comment) {
	m_data.m_comment = comment;
	emit dataChanged();
}

void TerminalStrip::setDescription(const QString &description) {
	m_data.m_description = description;
	emit dataChanged();
}

void TerminalStrip::setKind(TerminalStripData::Kind kind) {
	if (kind == m_data.m_kind)
		return;
	m_data.m_kind = kind;
	emit dataChanged();
}

void TerminalStrip::setDeviceType(const QString &name) {
	if (name == m_data.m_device_type)
		return;
	m_data.m_device_type = name;
	emit dataChanged();
}

/**
 * @brief TerminalStrip::project
 * @return the project of this terminal strip or nullptr
 */
QETProject *TerminalStrip::project() const {
	return m_project.data();
}

/**
 * @brief TerminalStrip::data
 * @return The internal data of this strip
 */
TerminalStripData TerminalStrip::data() const {
	return m_data;
}

/**
 * @brief TerminalStrip::setData
 * Set the internal data of this strip to @a data.
 * the uuid of the new data is set to the uuid
 * of the previous data to keep the uuid
 * of the terminal strip unchanged
 * @param data
 */
void TerminalStrip::setData(const TerminalStripData &data) {
	m_data = data;
	emit dataChanged();
}

/**
 * @brief TerminalStrip::terminalDataChanged
 * Called when the data of the element of one of the terminals of this strip
 * is changed (Element::setElementData(), Element::setElementInformations()) :
 * the items which draw this strip on the folios are redrawn.
 */
void TerminalStrip::terminalDataChanged() {
	emit dataChanged();
}

bool TerminalStrip::addTerminal(QSharedPointer<RealTerminal> real_t)
{
		//Check if terminal is already owned by a strip
		//return if this strip or false if another strip
	if (real_t->parentStrip()) {
		if (real_t->parentStrip() != this)
			return false;
		else
			return true;
	}

		//Create a new single level physical terminal
	auto raw_phy_ptr = new PhysicalTerminal(this, QVector<QSharedPointer<RealTerminal>>{real_t});
	m_physical_terminals.append(raw_phy_ptr->sharedRef());

	emit orderChanged();
	return true;
}

/**
 * @brief TerminalStrip::addTerminals
 * Add terminal in @a real_t_vector to this terminal
 * @param real_t_vector
 */
void TerminalStrip::addTerminals(QVector<QSharedPointer<RealTerminal>> real_t_vector)
{
	bool added_{false};
	for (const auto &real_t : real_t_vector)
	{
		if (real_t->parentStrip()) {
			continue;
		}

		auto raw_phy_ptr = new PhysicalTerminal(this, QVector<QSharedPointer<RealTerminal>>{real_t});
		m_physical_terminals.append(raw_phy_ptr->sharedRef());
		added_ = true;
	}

	if (added_) {
		emit orderChanged();
	}
}

/**
 * @brief TerminalStrip::addAndGroupTerminals
 * For each real terminals of second vector, add it to terminal strip and group
 * them together
 * @param real_t_vector
 */
void TerminalStrip::addAndGroupTerminals(const QVector<QVector<QSharedPointer<RealTerminal>>> &real_t_vector)
{
	QVector<QSharedPointer<RealTerminal>> vector_;
	bool added_{false};

	for (const auto &t_vector : real_t_vector)
	{
		vector_.clear();
		for (const auto &real_t : t_vector)
		{
			if (real_t->parentStrip()) {
				continue;
			}
			vector_.append(real_t);
		}

		auto raw_phy_ptr = new PhysicalTerminal(this, vector_);
		m_physical_terminals.append(raw_phy_ptr->sharedRef());
		added_ = true;
	}

	if (added_) {
		emit orderChanged();
	}
}

bool TerminalStrip::removeDeletedTerminal(QSharedPointer<RealTerminal> real_t)
{
	if (real_t->parentStrip() != this) {
		return false;
	}
	const auto phy_t = real_t->physicalTerminal();
		//A level that stays, drawn by its next drawing, stays in its
		//bridges too: that drawing takes the terminal's place there
	const auto drawings_ = phy_t && !real_t->isJoinedDrawing()
			? phy_t->joinedDrawingsOf(real_t)
			: QVector<QSharedPointer<RealTerminal>>();
	for (const auto &bridge_ : bridgesOf(real_t))
	{
		if (!bridge_) {
			continue;
		}
		if (drawings_.isEmpty()) {
			bridge_->removeTerminal(real_t);
		} else {
			auto terminals_ = bridge_->realTerminals();
			terminals_.replace(terminals_.indexOf(real_t), drawings_.first());
			bridge_->removeTerminals(bridge_->realTerminals());
			bridge_->addTerminals(terminals_);
		}
	}
	if (phy_t)
	{
		phy_t->removeTerminal(real_t, true);
		if (phy_t->realTerminalCount() == 0) {
			m_physical_terminals.removeOne(phy_t);
		}
		emit orderChanged();
		return true;
	}
	return false;
}

bool TerminalStrip::removeTerminal(QSharedPointer<RealTerminal> real_t)
{
	if (real_t->parentStrip() != this) {
		return false;
	}

	if (auto bridge_ = real_t->bridge()) {
		bridge_->removeTerminal(real_t);
	}

	if (auto phy_t = real_t->physicalTerminal())
	{
		phy_t->removeTerminal(real_t);
		if (phy_t->realTerminalCount() == 0) {
			m_physical_terminals.removeOne(phy_t);
		}

		emit orderChanged();
		return true;
	}

	return false;
}

/**
 * @brief TerminalStrip::shieldsOf
 * Which cables of the project have a shield drawn, and of those which
 * go to the earth: a shield which comes down onto a terminal -- one of
 * this strip's or another's -- is drawn as that terminal's shield and
 * never as earth, so only a shield landing on no terminal at all goes
 * in @c pe. QET has no symbol type for an earth to ask, so "no
 * terminal" is the test.
 * @return the cables to ring around, and of those the ones whose
 * shield goes to the earth
 */
TerminalStripDrawer::ShieldedCables TerminalStrip::shieldsOf() const
{
	TerminalStripDrawer::ShieldedCables out;
	QETProject *project_ = m_project.data();
	if (!project_) {
		return out;
	}

	for (auto *shield : ShieldShapeItem::shieldsInProject(project_)) {
		const QUuid cable = shield->cableUuid();
		if (cable.isNull()) {
			continue;
		}
		out.ring << cable;
		Element *landing = shield->landingElement();
			//Only a shield which really goes somewhere, and on no
			//terminal, is drawn as going to the earth: an unwired
			//connection point would claim a grounding which is not
			//there, and one wired to a terminal of another strip is
			//drawn as that terminal's shield
		if (!landing
			|| landing->elementData().m_type == ElementData::Terminal) {
			continue;
		}
		out.pe << cable;
	}
	return out;
}

/**
 * @brief TerminalStrip::removeTerminals
 * Remove terminals in @a real_t_vector from this terminal strip
 * @param real_t_vector
 */
void TerminalStrip::removeTerminals(QVector<QSharedPointer<RealTerminal>> real_t_vector)
{
	bool removed_{false};
	for (const auto &real_t : real_t_vector)
	{
		if (real_t->parentStrip() != this) {
			continue;
		}

		if (auto bridge_ = real_t->bridge()) {
			bridge_->removeTerminal(real_t);
		}

		if (auto phy_t = real_t->physicalTerminal())
		{
			phy_t->removeTerminal(real_t);
			if (phy_t->realTerminalCount() == 0) {
				m_physical_terminals.removeOne(phy_t);
			}
			removed_ = true;
		}
	}

	if (removed_) {
		emit orderChanged();
	}
}

/**
 * @brief TerminalStrip::addTerminal
 * Add terminal to this terminal strip
 * @param terminal
 * @return true if the terminal was successfully added.
 * Return false, if terminal already exist.
 * Return false, if terminal is not a terminal element.
 */
bool TerminalStrip::addTerminal(Element *terminal)
{
	for (const auto &real_t : realTerminals()) {
		if (real_t->element() == terminal) {
			return false;
		}
	}

	if (terminal->elementData().m_type != ElementData::Terminal) {
		return false;
	}

	auto casted_ = static_cast<TerminalElement *>(terminal);

		//Create a new single level physical terminal
	auto raw_phy_ptr = new PhysicalTerminal(this, QVector<QSharedPointer<RealTerminal>>{casted_->realTerminal()});
	m_physical_terminals.append(raw_phy_ptr->sharedRef());
		//Like every other way of adding a terminal: what watches the
		//strip (the project database) hears of it
	emit orderChanged();

	return true;
}

/**
 * @brief TerminalStrip::removeTerminal
 * Remove terminal from this terminal strip
 * @param terminal
 * @return true if terminal was successfully removed
 */
bool TerminalStrip::removeTerminal(Element *terminal)
{
	for (const auto &real_t : realTerminals())
	{
		if (real_t->element() == terminal)
		{
			if (auto physical_t = real_t->physicalTerminal())
			{
				physical_t->removeTerminal(real_t);
				if (physical_t->realTerminalCount() == 0) {
					m_physical_terminals.removeOne(physical_t);
				}
			}

			return true;
		}
	}

	return false;
}

/**
 * @brief TerminalStrip::addTerminal
 * Add @a phy_t in this terminal strip.
 * @param phy_t
 * @return true if successfully added. A terminal can't be added is already
 * belong to another terminal strip.
 */
bool TerminalStrip::addTerminal(QSharedPointer<PhysicalTerminal> phy_t)
{
	if (phy_t->terminalStrip()) {
		if (phy_t->terminalStrip() == this)
			return true;
		else
			return false;
	}

	m_physical_terminals.append(phy_t);
	phy_t->setParentStrip(this);

	emit orderChanged();
	return true;

}

void TerminalStrip::insertRealTerminals(int pos, QVector<QSharedPointer<RealTerminal>> real_t_vector)
{
	QVector<QSharedPointer<PhysicalTerminal>> phy_vector;
	for (const auto &real_t : real_t_vector)
	{
		if (real_t->parentStrip()) {
			continue;
		}
			//Owned by no strip yet: insertTerminals() gives it this one,
			//and would ignore a terminal which already has one
		auto raw_phy_ptr = new PhysicalTerminal(nullptr, QVector<QSharedPointer<RealTerminal>>{real_t});
		phy_vector.append(raw_phy_ptr->sharedRef());
	}
	insertTerminals(pos, phy_vector);
}

void TerminalStrip::addTerminals(QVector<QSharedPointer<PhysicalTerminal> > phy_t_vector)
{
	bool added_{false};
	for (const auto &phy_t : phy_t_vector)
	{
		if (phy_t->terminalStrip()) {
			continue;
		}

		m_physical_terminals.append(phy_t);
		phy_t->setParentStrip(this);
		added_ = true;
	}

	if (added_) {
		emit orderChanged();
	}
}

/**
 * @brief TerminalStrip::removeTerminal
 * Remove @a phy_t from this terminal strip.
 * @param phy_t
 * @return true if successfully removed. Return false if can't be removed
 * because not owned by this strip
 */
bool TerminalStrip::removeTerminal(QSharedPointer<PhysicalTerminal> phy_t)
{
	if (m_physical_terminals.removeOne(phy_t))
	{
		for (const auto &real_t : phy_t->realTerminals()) {
			if (auto bridge_ = real_t->bridge()) {
				bridge_->removeTerminal(real_t);
			}
		}

		phy_t->setParentStrip(nullptr);
		emit orderChanged();
		return true;
	}

	return false;
}

void TerminalStrip::removeTerminals(QVector<QSharedPointer<PhysicalTerminal> > phy_t_vector)
{
	bool removed_{false};
	for (const auto &phy_t : phy_t_vector)
	{
		if (m_physical_terminals.removeOne(phy_t))
		{
			for (const auto &real_t : phy_t->realTerminals()) {
				if (auto bridge_ = real_t->bridge()) {
					bridge_->removeTerminal(real_t);
				}
			}

			phy_t->setParentStrip(nullptr);
			removed_ = true;
		}
	}

	if (removed_) {
		emit orderChanged();
	}
}

/**
 * @brief TerminalStrip::insertSpareTerminals
 * Insert in this strip, at position @a pos, one physical terminal
 * for each spare terminal of @a spare_terminals.
 * @param pos : position of the first inserted terminal,
 * out of range (-1...) to add the terminals at the end of the strip.
 * @param spare_terminals : spare terminals not owned by a strip
 * (RealTerminal::createSpare())
 * @return the inserted physical terminals
 */
QVector<QSharedPointer<PhysicalTerminal>> TerminalStrip::insertSpareTerminals(int pos, const QVector<QSharedPointer<RealTerminal>> &spare_terminals)
{
	QVector<QSharedPointer<PhysicalTerminal>> phy_vector;
	for (const auto &real_t : spare_terminals)
	{
		if (real_t && real_t->isSpare() && !real_t->parentStrip()) {
			auto raw_phy_ptr = new PhysicalTerminal(nullptr, QVector<QSharedPointer<RealTerminal>>{real_t});
			phy_vector.append(raw_phy_ptr->sharedRef());
		}
	}
	insertTerminals(pos, phy_vector);
	return phy_vector;
}

/**
 * @brief TerminalStrip::insertTerminals
 * Insert @a phy_t_vector in this strip at position @a pos, in this order.
 * The physical terminals already owned by a strip are ignored.
 * @param pos : position of the first inserted terminal,
 * out of range (-1...) to add the terminals at the end of the strip.
 * @param phy_t_vector
 */
void TerminalStrip::insertTerminals(int pos, const QVector<QSharedPointer<PhysicalTerminal>> &phy_t_vector)
{
	if (pos < 0 || pos > m_physical_terminals.size()) {
		pos = m_physical_terminals.size();
	}

	bool added_{false};
	for (const auto &phy_t : phy_t_vector)
	{
		if (!phy_t || phy_t->terminalStrip()) {
			continue;
		}
		m_physical_terminals.insert(pos++, phy_t);
		phy_t->setParentStrip(this);
		added_ = true;
	}

	if (added_) {
		emit orderChanged();
	}
}

/**
 * @brief TerminalStrip::pos
 * @param terminal
 * @return the position of the physical terminal
 * or -1 if not found
 */
int TerminalStrip::pos(const QSharedPointer<PhysicalTerminal> &terminal) const {
	return m_physical_terminals.indexOf(terminal);
}

/**
 * @brief TerminalStrip::physicalTerminalCount
 * @return the number of physical terminal.
 * A physical terminal is the representation of a real electrical terminal.
 * Notice that a physical terminal can have level (like in real life)
 */
int TerminalStrip::physicalTerminalCount() const {
	return m_physical_terminals.size();
}

/**
 * @brief TerminalStrip::physicalTerminalData
 * @param index
 * @return The data of the physical terminal at index \p index
 * returned QSharedPointer can be null
 */
QSharedPointer<PhysicalTerminal> TerminalStrip::physicalTerminal(int index) const
{
	if (index < m_physical_terminals.size()) {
		return m_physical_terminals.at(index);
	} else {
		return QSharedPointer<PhysicalTerminal>();
	}
}

/**
 * @brief TerminalStrip::physicalTerminal
 * @param uuid
 * @return the the physicalTerminal with the uuid @a uuid or a empty
 * QSharedPointer if empty.
 */
QSharedPointer<PhysicalTerminal> TerminalStrip::physicalTerminal(const QUuid &uuid) const
{
	for (const auto &phy_t : m_physical_terminals)
	{
		if (phy_t->uuid() == uuid) {
			return phy_t;
		}
	}

	return QSharedPointer<PhysicalTerminal>();
}

/**
 * @brief TerminalStrip::physicalTerminal
 * @return A vector of all physical terminal owned by this terminal strip.
 * The order of the vector is the same as the order of the terminal in the strip
 */
QVector<QSharedPointer<PhysicalTerminal>> TerminalStrip::physicalTerminal() const {
	return m_physical_terminals;
}

/**
 * @brief TerminalStrip::realTerminalForUuid
 * @param uuid
 * @return the real terminal with uuid @a uuid or a null QSharedPointer if not found
 */
QSharedPointer<RealTerminal> TerminalStrip::realTerminalForUuid(const QUuid &uuid) const
{
	for (const auto &t : realTerminals()) {
		if (t->elementUuid() == uuid) {
			return t;
		}
	}

	return QSharedPointer<RealTerminal>();
}

/**
 * @brief TerminalStrip::realTerminals
 * @return All real terminal owned by this strip
 */
QVector<QSharedPointer<RealTerminal>> TerminalStrip::realTerminals() const
{
	QVector<QSharedPointer<RealTerminal>> vector_;
	for (const auto &phy : std::as_const(m_physical_terminals)) {
		vector_.append(phy->realTerminals());
	}
	return vector_;
}


/**
 * @brief TerminalStrip::setSortedTo
 * Sort the physical terminal owned by this strip in the same order
 * as \p sorted_vector.
 * \p sorted_vector must contain exactly the same physical terminal as this strip
 * else this function do nothing.
 *
 * To avoid any mistake, you should call TerminalStrip::physicalTerminal()
 * sort the returned vector and call this function with sorted vector, then you are sure
 * the vector contain the same values, no more no less.
 *
 * @param sorted_vector
 * @return true is successfully sorted.
 */
bool TerminalStrip::setOrderTo(const QVector<QSharedPointer<PhysicalTerminal>> &sorted_vector)
{
	if (sorted_vector.size() != m_physical_terminals.size()) {
		return false;
	}

	QVector<QSharedPointer<PhysicalTerminal>> new_order;
	for (const auto &physical_t : sorted_vector)
	{
		if (physical_t.isNull()) {
			continue;
		}

		if (m_physical_terminals.contains(physical_t)) {
			new_order.append(physical_t);
		} else {
			return false;
		}
	}

	m_physical_terminals = new_order;
	emit orderChanged();
	return true;
}

/**
 * @brief TerminalStrip::groupTerminal
 * Add \p added_terminal to \p receiver_terminal.
 * At the end of this method, if there is physical terminal
 * without any real terminal, they will be removed
 * and \p receiver_terminal become a multi-level terminal.
 * Emit the signal orderChanged();
 * @param added_terminal
 * @param receiver_terminal
 * @return true if success
 */
bool TerminalStrip::groupTerminals(const QSharedPointer<PhysicalTerminal> &receiver_terminal, const QVector<QSharedPointer<RealTerminal>> &added_terminals)
{
	if (receiver_terminal.isNull()) {
		qDebug() << "TerminalStrip::groupTerminal : Arguments terminals don't belong to this strip. Operation aborted.";
		return false;
	}

	bool have_grouped = false;
	for (const auto &added_terminal : added_terminals)
	{
		if (added_terminal.isNull()) {
			continue;
		}

			//Its further drawings go with it (issue #2136)
		QVector<QSharedPointer<RealTerminal>> drawings_;
		if (auto phy_t = added_terminal->physicalTerminal()) {
			drawings_ = phy_t->joinedDrawingsOf(added_terminal);
			phy_t->removeTerminal(added_terminal);
		}
		receiver_terminal->addTerminal(added_terminal);
		for (const auto &drawing_ : std::as_const(drawings_)) {
			receiver_terminal->joinDrawing(added_terminal, drawing_);
		}
		have_grouped = true;
	}

	if (have_grouped)
	{
		const auto vector_ = m_physical_terminals;
		for (const auto &phys : vector_) {
			if (phys->realTerminals().isEmpty()) {
				m_physical_terminals.removeOne(phys);
			}
		}

		emit orderChanged();
	}
	return true;
}

/**
 * @brief TerminalStrip::unGroupTerminals
 * Ungroup all real terminals of \p terminals_to_ungroup
 * @param terminals_to_ungroup
 */
void TerminalStrip::unGroupTerminals(const QVector<QSharedPointer<RealTerminal>> &terminals_to_ungroup)
{
	bool ungrouped = false;
	for (const auto &real_terminal : terminals_to_ungroup)
	{
		if (real_terminal)
		{
			if (auto physical_terminal = real_terminal->physicalTerminal()) //Get the physical terminal
			{
				if (physical_terminal->realTerminals().size() > 1
					//Check if physical have more than one real terminal
					&& !physical_terminal->isJoinedDrawing(real_terminal))
				{
						//Its further drawings go with it (issue #2136)
					const auto drawings_ =
							physical_terminal->joinedDrawingsOf(real_terminal);
					physical_terminal->removeTerminal(real_terminal);
					auto raw_ptr = new PhysicalTerminal(this, QVector<QSharedPointer<RealTerminal>>{real_terminal});
					auto new_block_ = raw_ptr->sharedRef();
					m_physical_terminals.append(new_block_);
					for (const auto &drawing_ : drawings_) {
						new_block_->joinDrawing(real_terminal, drawing_);
					}
					ungrouped = true;
				}
			}
		}
	}

	if (ungrouped) {
		emit orderChanged();
	}
}

/**
 * @brief TerminalStrip::canJoinTerminals
 * @return true when every terminal of @p drawings may be joined to the
 * level of @p head: @p head is a level of a block of this strip, and each
 * drawing is a symbol on a folio that is no level of a bigger block and
 * has no drawing joined to it -- a free one, or a block of its own here
 */
bool TerminalStrip::canJoinTerminals(
		const QSharedPointer<RealTerminal> &head,
		const QVector<QSharedPointer<RealTerminal>> &drawings) const
{
	if (!head || drawings.isEmpty()) {
		return false;
	}
	const auto head_block_ = head->physicalTerminal();
		//A spare terminal is drawn nowhere: it cannot have further drawings
	if (!head_block_ || head_block_->terminalStrip() != this
		|| head_block_->isJoinedDrawing(head) || head->isSpare()) {
		return false;
	}
	for (const auto &drawing_ : drawings)
	{
			//A bridge belongs to the block: one drawn on a drawing that is
			//joined would bridge a terminal it no longer stands for
		if (!drawing_ || drawing_ == head || drawing_->isSpare()
				|| !drawing_->element()
			|| drawing_->isBridged()) {
			return false;
		}
		if (const auto block_ = drawing_->physicalTerminal())
		{
			if (block_->terminalStrip() != this
				|| block_ == head_block_
				|| block_->isJoinedDrawing(drawing_)
				|| block_->levelCount() != 1
				|| !block_->joinedDrawings().isEmpty()) {
				return false;
			}
		}
	}
	return true;
}

/**
 * @brief TerminalStrip::joinTerminals
 * Join @p drawings to the level of @p head (@sa canJoinTerminals)
 * @return true on success
 */
bool TerminalStrip::joinTerminals(
		const QSharedPointer<RealTerminal> &head,
		const QVector<QSharedPointer<RealTerminal>> &drawings)
{
	if (!canJoinTerminals(head, drawings)) {
		return false;
	}
	const auto head_block_ = head->physicalTerminal();
	for (const auto &drawing_ : drawings)
	{
		if (const auto block_ = drawing_->physicalTerminal())
		{
			block_->removeTerminal(drawing_);
			m_physical_terminals.removeOne(block_);
		}
		head_block_->joinDrawing(head, drawing_);
	}
	emit orderChanged();
	return true;
}

/**
 * @brief TerminalStrip::unjoinTerminals
 * Each joined drawing of @p drawings becomes a block of its own again,
 * placed straight after the block it was a drawing of
 * @return true if at least one was unjoined
 */
bool TerminalStrip::unjoinTerminals(
		const QVector<QSharedPointer<RealTerminal>> &drawings)
{
	bool unjoined_ = false;
		//Where the next drawing of each block goes: after the ones of
		//that block placed already, in the order they were joined
	QHash<PhysicalTerminal *, int> next_pos_;
	for (const auto &drawing_ : drawings)
	{
		if (!drawing_) {
			continue;
		}
		const auto block_ = drawing_->physicalTerminal();
		if (!block_ || block_->terminalStrip() != this
			|| !block_->isJoinedDrawing(drawing_)) {
			continue;
		}
		const int pos_ = next_pos_.value(block_.data(),
				static_cast<int>(m_physical_terminals.indexOf(block_)) + 1);
		block_->unjoinDrawing(drawing_);
		auto raw_ptr =
				new PhysicalTerminal(this,
				QVector<QSharedPointer<RealTerminal>>{drawing_});
		m_physical_terminals.insert(pos_, raw_ptr->sharedRef());
		next_pos_.insert(block_.data(), pos_ + 1);
		unjoined_ = true;
	}
	if (unjoined_) {
		emit orderChanged();
	}
	return unjoined_;
}

/**
 * @brief TerminalStrip::sameLabelJoins
 * @return for every label two or more terminals of this strip share, the
 * first of them in the order of the strip and the others that may join it.
 * A level of a multi-level terminal goes before a terminal of one level.
 */
QVector<QPair<QSharedPointer<RealTerminal>,
		QVector<QSharedPointer<RealTerminal>>>>
TerminalStrip::sameLabelJoins() const
{
	QVector<QPair<QSharedPointer<RealTerminal>,
			QVector<QSharedPointer<RealTerminal>>>> joins_;
	QHash<QString, int> index_of_label_;
		//The symbols of the stages of a multi-level terminal share its
		//label: each is a level of its own, never a drawing of another
		//stage
	const auto key_of_ = [](const QSharedPointer<RealTerminal> &real) {
		const QString label_ = real && !real->isSpare() && real->element()
				? real->label().trimmed() : QString();
		return label_.isEmpty() ? QString()
				: label_ + QLatin1Char('\n') + QString::number(real->stage());
	};
		//A level of a bigger block may be joined to, never be a drawing
	for (const auto &block_ : m_physical_terminals)
	{
		if (!block_ || block_->levelCount() < 2) {
			continue;
		}
		for (const auto &real_ : block_->realTerminals()) {
			const QString key_ = key_of_(real_);
			if (!key_.isEmpty() && !index_of_label_.contains(key_)) {
				index_of_label_.insert(key_, static_cast<int>(joins_.size()));
				joins_.append({real_, {}});
			}
		}
	}
	for (const auto &block_ : m_physical_terminals)
	{
		if (!block_ || block_->levelCount() != 1) {
			continue;
		}
		const auto real_ = block_->realTerminal(0);
		const QString key_ = key_of_(real_);
		if (key_.isEmpty()) {
			continue;
		}
		const int index_ = index_of_label_.value(key_, -1);
		if (index_ < 0) {
			index_of_label_.insert(key_, static_cast<int>(joins_.size()));
			joins_.append({real_, {}});
		} else if (canJoinTerminals(joins_.at(index_).first, {real_})) {
			joins_[index_].second.append(real_);
		}
	}
	QVector<QPair<QSharedPointer<RealTerminal>,
			QVector<QSharedPointer<RealTerminal>>>> result_;
	for (const auto &join_ : std::as_const(joins_)) {
		if (!join_.second.isEmpty()) {
			result_.append(join_);
		}
	}
	return result_;
}

/**
 * @brief TerminalStrip::hasJoinedDrawings
 * @return true when a terminal of this strip has further drawings joined
 * to it (issue #2136)
 */
bool TerminalStrip::hasJoinedDrawings() const
{
	for (const auto &block_ : m_physical_terminals) {
		if (block_ && !block_->joinedDrawings().isEmpty()) {
			return true;
		}
	}
	return false;
}

/**
 * @brief TerminalStrip::layout
 * @return where every terminal of this strip is
 */
TerminalStrip::Layout TerminalStrip::layout() const
{
	Layout layout_;
	layout_.order = m_physical_terminals;
	for (const auto &block_ : m_physical_terminals)
	{
		layout_.levels.append(block_->realTerminals());
		QVector<QPair<QSharedPointer<RealTerminal>,
				QSharedPointer<RealTerminal>>> joined_;
		for (const auto &joined : block_->joinedDrawings()) {
			joined_.append({joined.head, joined.drawing});
		}
		layout_.joined.append(joined_);
	}
	return layout_;
}

/**
 * @brief TerminalStrip::layoutOf
 * @param blocks : the levels of every block, in the order wanted
 * @return the layout this strip has once its terminals stand in
 * @p blocks, for restoreLayout(). The strip itself is not changed. The
 * drawings joined to a level go with it, and a terminal @p blocks does
 * not name gets a block of its own at the end.
 */
TerminalStrip::Layout TerminalStrip::layoutOf(
		const QVector<QVector<QSharedPointer<RealTerminal>>> &blocks) const
{
	Layout layout_;
	auto left_ = realTerminals();
	const auto add_ = [&layout_, &left_](
			const QVector<QSharedPointer<RealTerminal>> &wanted_)
	{
		QVector<QSharedPointer<RealTerminal>> levels_;
		QVector<QPair<QSharedPointer<RealTerminal>,
				QSharedPointer<RealTerminal>>> joined_;
		for (const auto &real_ : wanted_)
		{
			if (!left_.removeOne(real_)) {
				continue;
			}
			levels_.append(real_);
			for (const auto &drawing_ :
				 real_->physicalTerminal()->joinedDrawingsOf(real_)) {
				joined_.append({real_, drawing_});
			}
		}
		if (levels_.isEmpty()) {
			return;
		}
		auto raw_ptr_ = new PhysicalTerminal();
		layout_.order.append(raw_ptr_->sharedRef());
		layout_.levels.append(levels_);
		layout_.joined.append(joined_);
	};

	for (const auto &block_ : blocks) {
		add_(block_);
	}
	const auto unnamed_ = left_;
	for (const auto &real_ : unnamed_) {
		add_({real_});
	}
	return layout_;
}

/**
 * @brief TerminalStrip::restoreLayout
 * Put every terminal back where @p layout says. A terminal of the strip
 * that @p layout does not name leaves it.
 */
void TerminalStrip::restoreLayout(const Layout &layout)
{
		//The terminals now in the strip are let go of first: a block
		//dropped here must not take its terminals out of the block the
		//layout puts them back in
	QVector<QSharedPointer<RealTerminal>> now_in_;
	for (const auto &block_ : std::as_const(m_physical_terminals))
	{
		now_in_.append(block_->realTerminals());
		for (const auto &joined : block_->joinedDrawings()) {
			now_in_.append(joined.drawing);
		}
		block_->m_real_terminal.clear();
		block_->m_joined.clear();
	}
	for (const auto &real_t : std::as_const(now_in_)) {
		if (real_t) {
			real_t->setPhysicalTerminal(QSharedPointer<PhysicalTerminal>());
		}
	}

	m_physical_terminals = layout.order;
	for (int i = 0 ; i < layout.order.size() ; ++i)
	{
		const auto &block_ = layout.order.at(i);
		block_->setTerminals(layout.levels.value(i));
		QVector<PhysicalTerminal::JoinedDrawing> joined_;
		for (const auto &pair_ : layout.joined.value(i)) {
			joined_.append({pair_.first, pair_.second,
							pair_.second->ownStage()});
		}
		block_->setJoinedDrawings(joined_);
		block_->setParentStrip(this);
	}
	emit orderChanged();
}

/**
 * @brief TerminalStrip::setLevel
 * @param real_terminal_data
 * @param level
 * @return
 */
bool TerminalStrip::setLevel(const QSharedPointer<RealTerminal> &real_terminal, int level)
{
	if (real_terminal)
	{
		if (auto physical_terminal = real_terminal->physicalTerminal())
		{
			if (physical_terminal)
			{
					//The stage of the terminal is the number the user gave
					//it (@sa RealTerminal::stage): the stages of a block
					//stay in their order, foot first
				real_terminal->setStage(level);
				physical_terminal->sortByStage();
				emit orderChanged();
				return true;
			}
		}
	}

	return false;
}

/**
 * @brief TerminalStrip::isBridgeable
 * Check if all realTerminal in @a real_terminals are bridgeable together.
 * To be bridgeable, each real terminal must belong to this terminal strip
 * be at the same level, be consecutive and not belong to the same physicalTerminal
 * and at least one terminal must be not bridged
 * @param real_terminals : a vector of realterminal
 * @return
 */
bool TerminalStrip::isBridgeable(const QVector<QSharedPointer<RealTerminal>> &real_terminals) const
{
	if (real_terminals.size() < 2) {
		return false;
	}

		// Check if first terminal belong to this strip
	const auto first_real_terminal = real_terminals.first();
	if (!first_real_terminal) {
		return false;
	}

		// Get the level of the first terminal
	const int level_ = first_real_terminal->stage();

		// Get the physical terminal and pos
	auto first_physical_terminal = first_real_terminal->physicalTerminal();
	QVector<shared_physical_terminal> physical_vector{first_physical_terminal};
	QVector<int> pos_vector{static_cast<int>(m_physical_terminals.indexOf(first_physical_terminal))};

	auto bridge_ = isBridged(first_real_terminal);
		//bool to know at the end of this function if at least one terminal is not bridged
	bool no_bridged = bridge_ ? false : true;

			// Check for each terminals
	for (int i=1 ; i<real_terminals.size() ; ++i)
	{
			// If belong to this strip
		const auto real_terminal = real_terminals.at(i);
		if (!real_terminal) {
			return false;
		}

			// at the same level
		if (level_ != real_terminal->stage()) {
			return false;
		}

			// Not to the same physical terminal of a previous checked real terminal
		const auto physical_terminal = real_terminal->physicalTerminal();
		if (physical_vector.contains(physical_terminal)) {
			return false;
		} else {
			physical_vector.append(physical_terminal);
		}

			// Not in another bridge of a previous checked real terminal
		const auto checked_bridge = isBridged(real_terminal);
		if (checked_bridge)
		{
			if (bridge_.isNull()) {
				bridge_ = checked_bridge;
			} else if (checked_bridge != bridge_) {
				return false;
			}
		} else {
			no_bridged = true;
		}

		pos_vector.append(m_physical_terminals.indexOf(physical_terminal));
	}

		// Check if concecutive
	const auto count_ = pos_vector.size();
	const auto min_max = std::minmax_element(pos_vector.constBegin(), pos_vector.constEnd());
	if ((*min_max.second - *min_max.first) + 1 != count_) {
		return false;
	}

	return no_bridged;
}

/**
 * @brief TerminalStrip::isBridgeable
 * Check if all RealTerminal of @a real_terminals can be bridged to
 * the bridge @a bridge.
 * @param real_terminals
 * @return true if can be bridged.
 */
bool TerminalStrip::isBridgeable(QSharedPointer<TerminalStripBridge> bridge, const QVector<QSharedPointer<RealTerminal> > &real_terminals) const
{
	if (real_terminals.isEmpty() ||
		!m_bridge.contains(bridge)) {
		return false;
	}

	auto vector_ = bridge->realTerminals();
	vector_.append(real_terminals);

	return isBridgeable(vector_);
}

/**
 * @brief TerminalStrip::setBridge
 * Set a bridge between all real terminal of @a real_terminals
 * @sa TerminalStrip::isBridgeable
 * @return true if bridge was successfully created
 */
bool TerminalStrip::setBridge(const QVector<QSharedPointer<RealTerminal>> &real_terminals)
{
	if (!isBridgeable(real_terminals)) {
		return false;
	}

	auto bridge = bridgeFor(real_terminals);
	if (bridge.isNull())
	{
		auto br_ = new TerminalStripBridge(this);
		bridge = br_->sharedRef();
		bridge->setTrack(freeTrackFor(real_terminals));
		m_bridge.append(bridge);
	}

	if (bridge->addTerminals(real_terminals))
	{
		emit bridgeChanged();;
		return true;
	}
	return false;
}

/**
 * @brief TerminalStrip::setBridge
 * Bridge the RealTerminal of @a real_terminals_data to @a bridge
 * @param bridge
 * @param real_terminals_data
 * @return true if all RealTerminal was successfully bridged
 */
bool TerminalStrip::setBridge(const QSharedPointer<TerminalStripBridge> &bridge, const QVector<QSharedPointer<RealTerminal>> &real_terminals)
{
	if (bridge)
	{
		if (!isBridgeable(bridge, real_terminals)) {
			return false;
		}

		if (bridge->addTerminals(real_terminals))
		{
			emit bridgeChanged();
			return true;
		}
	}

	return false;
}

/**
 * @brief TerminalStrip::unBridge
 * Unbridge all real terminals of @a real_terminals
 * @sa TerminalStrip::canUnBridge
 * @param real_terminals
 */
void TerminalStrip::unBridge(const QVector<QSharedPointer<RealTerminal>> &real_terminals)
{
	if (canUnBridge(real_terminals))
	{
		auto bridge_ = isBridged(real_terminals.first());
		bridge_->removeTerminals(real_terminals);
		emit bridgeChanged();
	}
}

/**
 * @brief TerminalStrip::canUnBridge
 * @param m_real_terminals
 * @return True if all terminals of @a real_terminals can be unbridged.
 * For this method return True, all terminals must be bridged together,
 * be consecutive and in one or the both extremities of the bridge.
 */
bool TerminalStrip::canUnBridge(const QVector<QSharedPointer<RealTerminal> > &real_terminals) const
{
	if (real_terminals.isEmpty()) {
		return false;
	}

		//Get the bridge of first terminal
	const auto compar_bridge = isBridged(real_terminals.first());
	if (compar_bridge)
	{
			//A bridge the drawing brought here belongs to the drawing:
			//it is changed there or not at all
		if (compar_bridge->automatic()) {
			return false;
		}
		QMap<int, QSharedPointer<RealTerminal>> sorted_terminal;

			//Check if all terminals are bridged and if it's the same bridge.
			//If true insert the terminal in sorted_terminal QMap
			//with for key the position of the parent physical terminal
		for (const auto &real_t : real_terminals) {
			if (compar_bridge != isBridged(real_t)) {
				return false;
			} else {
				sorted_terminal.insert(m_physical_terminals.indexOf(real_t->physicalTerminal()),
									   real_t);
			}
		}

			//Check if consecutive
		const auto count_ = sorted_terminal.size();
		const auto min_max = std::minmax_element(sorted_terminal.keyBegin(), sorted_terminal.keyEnd());
		if ((*min_max.second - *min_max.first) + 1 != count_) {
			return false;
		}

			//Check if first terminal is the begin of bridge
		const auto previous_real_t = previousTerminalInLevel(sorted_terminal.first());
		if (previous_real_t.isNull())
			return true;
		else {
			const auto previous_bridge = isBridged(previous_real_t);
			if (compar_bridge != previous_bridge) {
				return true;
			}
		}

			//Check if last terminal is the end of bridge
		const auto next_real_t = nextTerminalInLevel(sorted_terminal.last());
		if (next_real_t.isNull()) {
			return true;
		} else {
			const auto next_bridge = isBridged(next_real_t);
			if (compar_bridge != next_bridge) {
				return true;
			}
		}
	}

	return false;
}

namespace {
struct BridgeSpan
{
	int first = std::numeric_limits<int>::max();
	int last = -1;
	void include(int pos) {
		first = qMin(first, pos);
		last = qMax(last, pos);
	}
	bool overlaps(int from, int to) const { return last >= from && first <= to; }
};

BridgeSpan spanOf(const QVector<QSharedPointer<RealTerminal>> &members)
{
	BridgeSpan span;
	for (const auto &t : members)
		if (t && t->physicalTerminal()) span.include(t->physicalTerminal()->pos());
	return span;
}
}

QSet<int> TerminalStrip::reservedBridgeTracks(int first, int last) const
{
	QSet<int> tracks;
	bool hasFixedTrack = false;
	for (const auto &bar : m_bridge) {
		if (!bar || !spanOf(bar->realTerminals()).overlaps(first, last)) continue;
		tracks.insert(bar->track());
		hasFixedTrack |= bar->m_fixed_track;
	}
	// Older strip bars were positioned independently of the drawing.
	return hasFixedTrack ? tracks : QSet<int>{};
}

int TerminalStrip::freeTrackFor(const QVector<QSharedPointer<RealTerminal>> &members) const
{
	const auto span = spanOf(members);
	QList<int> tracks{1, 2, 3, 4};
	for (const auto &bar : m_bridge) {
		if (bar && spanOf(bar->realTerminals()).overlaps(span.first, span.last))
			tracks.removeOne(bar->track());
	}
	return tracks.value(0, 1);
}

QList<int> TerminalStrip::availableBridgeTracks(const QVector<QSharedPointer<RealTerminal>> &members,
		const QSharedPointer<TerminalStripBridge> &ignore) const
{
	if (members.isEmpty() || !members.first()) return {};
	const int level = members.first()->stage();
	QSet<int> positions;
	for (const auto &t : members) {
		if (!t || t->parentStrip() != this || !t->physicalTerminal() || t->stage() != level)
			return {};
		const int pos = t->physicalTerminal()->pos();
		if (pos < 0 || positions.contains(pos)) return {};
		positions.insert(pos);
	}
	const auto bounds = std::minmax_element(positions.cbegin(), positions.cend());
	QList<int> available{1, 2, 3, 4};
	for (const auto &bar : m_bridge) {
		if (bar && bar != ignore && spanOf(bar->realTerminals()).overlaps(*bounds.first, *bounds.second))
			available.removeOne(bar->track());
	}
	// A drawing may have changed since the strip was last sorted.
	// Compare element identities, including bridges not yet projected onto the strip.
	if ((!ignore || ignore->m_fixed_track) && m_project && !m_project->bridges().isEmpty()) {
		QHash<QUuid, int> byElement;
		for (const auto &t : realTerminals())
			byElement.insert(t->elementUuid(), t->physicalTerminal()->pos());
			//A symbol joined to a level is at the level's place (#2136)
		for (const auto &physical : m_physical_terminals)
			for (const auto &joined : physical->joinedDrawings())
				byElement.insert(joined.drawing->elementUuid(),
						physical->pos());
		for (auto *drawn : m_project->bridges()) {
			BridgeSpan span;
			for (const auto &landing : drawn->terminals()) {
				const auto pos = byElement.constFind(landing.element);
				if (pos == byElement.cend()) continue;
				span.include(pos.value());
			}
			if (span.overlaps(*bounds.first, *bounds.second)) available.removeOne(drawn->column());
		}
	}
	return available;
}

bool TerminalStrip::canSetBridgeMembers(const QSharedPointer<TerminalStripBridge> &bar,
		const QVector<QSharedPointer<RealTerminal>> &members) const
{
	return bar && m_bridge.contains(bar) && !bar->automatic() && members.size() >= 2
			&& !bar->realTerminals().isEmpty() && members.first()
			&& members.first()->stage() == bar->realTerminals().first()->stage()
			&& availableBridgeTracks(members, bar).contains(bar->track());
}

QSharedPointer<TerminalStripBridge> TerminalStrip::createIndependentBridge(
		const QVector<QSharedPointer<RealTerminal>> &members, int track, const QColor &color)
{
	if (members.size() < 2 || !color.isValid() || !availableBridgeTracks(members).contains(track))
		return {};
	auto bar = (new TerminalStripBridge(this))->sharedRef();
	bar->m_real_terminals = members;
	bar->m_fixed_track = true;
	bar->setTrack(track);
	bar->m_color = color;
	restoreIndependentBridge(bar);
	return bar;
}

void TerminalStrip::restoreIndependentBridge(const QSharedPointer<TerminalStripBridge> &bar)
{
	m_bridge.append(bar);
	emit bridgeChanged();
}

void TerminalStrip::removeIndependentBridge(const QSharedPointer<TerminalStripBridge> &bar)
{
	if (m_bridge.removeOne(bar)) emit bridgeChanged();
}

/**
 * @brief TerminalStrip::removeBridge
 * @param bridge
 */
void TerminalStrip::removeBridge(const QSharedPointer<TerminalStripBridge> &bridge)
{
	removeIndependentBridge(bridge);
}

/**
 * @brief TerminalStrip::restoreBridge
 * @param bridge
 */
void TerminalStrip::restoreBridge(const QSharedPointer<TerminalStripBridge> &bridge)
{
	restoreIndependentBridge(bridge);
}

void TerminalStrip::setBridgeMembers(const QSharedPointer<TerminalStripBridge> &bar,
									 const QVector<QSharedPointer<RealTerminal>> &members)
{
	// Undo also restores an older layout if it already had a track conflict.
	if (!bar || !m_bridge.contains(bar) || bar->automatic()) return;
	bar->m_real_terminals = members;
	emit bridgeChanged();
}

/**
 * @brief TerminalStrip::bridgesOf
 * @param real_terminal
 * @return every bridge this terminal sits in: several bars may lie
 * across the same terminal, one per groove of the rail
 */
QVector<QSharedPointer<TerminalStripBridge>> TerminalStrip::bridgesOf(
		const QSharedPointer<RealTerminal> &real_terminal) const
{
	QVector<QSharedPointer<TerminalStripBridge>> list;
	if (!real_terminal) {
		return list;
	}
	for (const auto &bridge : m_bridge) {
		if (bridge && bridge->realTerminals().contains(real_terminal)) {
			list << bridge;
		}
	}
	return list;
}

/**
 * @brief TerminalStrip::setBridges
 * Replace every bridge of this strip with @p bridges: the way they were
 * handed over, hand-set ones and drawing ones alike.
 * @param bridges
 */
void TerminalStrip::setBridges(const QVector<QSharedPointer<TerminalStripBridge>> &bridges)
{
	m_bridge = bridges;
	emit bridgeChanged();
}

/**
 * @brief TerminalStrip::automaticBridges
 * @return the bridges this strip holds which were brought here by the
 * drawing, as they stand now
 */
QList<TerminalStrip::DrawingBridge> TerminalStrip::automaticBridges() const
{
	QList<DrawingBridge> list;
	for (const auto &bridge : m_bridge)
	{
		if (!bridge || !bridge->automatic()) {
			continue;
		}
		DrawingBridge drawn;
		drawn.source = bridge->source();
		drawn.real_terminals = bridge->realTerminals();
		drawn.color = bridge->color();
		drawn.track = bridge->track();
		list << drawn;
	}
	return list;
}

/**
 * @brief TerminalStrip::setAutomaticBridges
 * Bring the bridges of the drawing into this strip: what the drawing
 * says, these bridges say. A bridge whose line is gone in the drawing
 * goes, a new one comes, and one which stays is changed where it stands
 * -- the bridges he set by hand are never touched.
 * @param bridges what the drawing says, one per drawn bridge
 */
void TerminalStrip::setAutomaticBridges(const QList<DrawingBridge> &bridges)
{
		//What is no longer drawn goes
	for (int i = m_bridge.size() - 1 ; i >= 0 ; --i)
	{
		const auto bridge = m_bridge.at(i);
		if (!bridge || !bridge->automatic()) {
			continue;
		}
		bool stays = false;
		for (const DrawingBridge &wanted : bridges) {
			if (wanted.source == bridge->source()) {
				stays = true;
				break;
			}
		}
		if (!stays) {
			m_bridge.removeAt(i);
		}
	}

	// Sorting can change which spans overlap. Older layouts use the first
	// free groove. At a fixed bar, keep the drawing's column if it fits.
	QList<QPair<BridgeSpan, int>> placed;
	for (const auto &bar : std::as_const(m_bridge)) {
		if (bar && !bar->automatic())
			placed.append({spanOf(bar->realTerminals()), bar->track()});
	}

	QList<DrawingBridge> ordered = bridges;
	std::sort(ordered.begin(), ordered.end(),
			  [](const DrawingBridge &a, const DrawingBridge &b)
	{
		return spanOf(a.real_terminals).first < spanOf(b.real_terminals).first;
	});

		//What is drawn comes
	for (const DrawingBridge &wanted : ordered)
	{
		QSharedPointer<TerminalStripBridge> bridge;
		for (const auto &candidate : std::as_const(m_bridge)) {
			if (candidate && candidate->automatic() && candidate->source() == wanted.source) {
				bridge = candidate;
				break;
			}
		}
		if (!bridge) {
			auto br_ = new TerminalStripBridge(this);
			bridge = br_->sharedRef();
			bridge->setAutomatic(true);
			bridge->setSource(wanted.source);
			m_bridge.append(bridge);
		}

		bridge->setColor(wanted.color);
		bridge->removeTerminals(bridge->realTerminals());
		bridge->addTerminals(wanted.real_terminals);

		const auto span = spanOf(wanted.real_terminals);
		QList<int> free{1, 2, 3, 4};
		for (const auto &[other, track] : std::as_const(placed)) {
			if (other.overlaps(span.first, span.last)) free.removeOne(track);
		}
		const bool fixed = !reservedBridgeTracks(span.first, span.last).isEmpty();
		bridge->setTrack(fixed && free.contains(wanted.track) ? wanted.track : free.value(0, 4));
		placed.append({span, bridge->track()});
	}

	emit bridgeChanged();
}

/**
 * @brief TerminalStrip::isBridged
 * Check if @a real_terminal is bridged
 * @param real_terminal
 * @return a pointer of TerminalStripBridge if bridget or a null QSharedPointer.
 */
QSharedPointer<TerminalStripBridge> TerminalStrip::isBridged(const QSharedPointer<RealTerminal> real_terminal) const
{
	if (real_terminal)
	{
		for (const auto &bridge_ : std::as_const(m_bridge)) {
			if (bridge_->realTerminals().contains(real_terminal))
				return bridge_;
		}
	}
	return QSharedPointer<TerminalStripBridge>();
}

/**
 * @brief TerminalStrip::bridgeFor
 * Return the bridge where at least one terminal of @a terminal_vector belong.
 * If several terminals are bridged but not to the same bridge return
 * a TerminalStripBridge with 0 real_terminals_uuid_vector
 * @sa TerminalStripBridge
 * @param terminal_vector
 * @return
 */
QSharedPointer<TerminalStripBridge> TerminalStrip::bridgeFor(const QVector<QSharedPointer<RealTerminal> > &terminal_vector) const
{
	QSharedPointer<TerminalStripBridge> return_bridge;

	for (const auto &terminal : terminal_vector)
	{
		const auto bridge_ = isBridged(terminal);
		if (!bridge_.isNull())
		{
			if (return_bridge.isNull()) {
				return_bridge = bridge_;
			}
			else if (return_bridge != bridge_) {
				return QSharedPointer<TerminalStripBridge>();
			}
		}
	}

	return return_bridge;
}

/**
 * @brief TerminalStrip::previousTerminalInLevel
 * @param real_terminal
 * @return The previous real terminal at the samne level of @a real_t
 * or a null RealTerminalData if there not a previous real terminal
 */
QSharedPointer<RealTerminal> TerminalStrip::previousTerminalInLevel(const QSharedPointer<RealTerminal> &real_terminal) const
{
	const auto phy_t = real_terminal->physicalTerminal();
	if (real_terminal && phy_t)
	{
		const auto level_ = phy_t->levelOf(real_terminal);
		const auto index = m_physical_terminals.indexOf(phy_t);
		if (index >= 1)
		{
			const auto t_vector = m_physical_terminals.at(index-1)->realTerminals();
			if (t_vector.size() > level_) {
				return t_vector.at(level_);
			}
		}
	}

	return QSharedPointer<RealTerminal>();
}

/**
 * @brief TerminalStrip::nextTerminalInLevel
 * @param real_terminal
 * @return The next real terminal at the same level of @a real_t
 * or a null RealTerminalData if there not a next real terminal
 */
QSharedPointer<RealTerminal> TerminalStrip::nextTerminalInLevel(const QSharedPointer<RealTerminal> &real_terminal) const
{
	const auto phy_t = real_terminal->physicalTerminal();
	if (real_terminal && phy_t)
	{
		const auto level_ = phy_t->levelOf(real_terminal);
		const auto index = m_physical_terminals.indexOf(phy_t);
		if (index < m_physical_terminals.size()-1)
		{
			const auto t_vector = m_physical_terminals.at(index+1)->realTerminals();
			if (t_vector.size() > level_) {
				return t_vector.at(level_);
			}
		}
	}

	return QSharedPointer<RealTerminal>();
}

QSharedPointer<RealTerminal> TerminalStrip::previousRealTerminal(const QSharedPointer<RealTerminal> &real_terminal) const
{
	const auto real_t_vector = realTerminals();
	const auto index = real_t_vector.indexOf(real_terminal);
	if (index) {
		return real_t_vector.at(index-1);
	}
	return QSharedPointer<RealTerminal>();
}

QSharedPointer<RealTerminal> TerminalStrip::nextRealTerminal(const QSharedPointer<RealTerminal> &real_terminal) const
{
	const auto real_t_vector = realTerminals();
	const auto index = real_t_vector.indexOf(real_terminal);
	if (index != real_t_vector.size()-1) {
		return real_t_vector.at(index+1);
	}
	return QSharedPointer<RealTerminal>();
}

/**
 * @brief TerminalStrip::toXml
 * @param parent_document
 * @return
 */
QDomElement TerminalStrip::toXml(QDomDocument &parent_document)
{
	auto root_elmt = parent_document.createElement(this->xmlTagName());

	root_elmt.appendChild(m_data.toXml(parent_document));

		//Undrawed terminals
	auto xml_layout = parent_document.createElement(QStringLiteral("layout"));

	for (auto &phy_t : m_physical_terminals) {
		xml_layout.appendChild(phy_t->toXml(parent_document));
	}
	root_elmt.appendChild(xml_layout);

	for (const auto &bridge_ : std::as_const(m_bridge)) {
		root_elmt.appendChild(bridge_->toXml(parent_document));
	}

	return root_elmt;
}

/**
 * @brief TerminalStrip::fromXml
 * @param xml_element
 * @return Set up this terminal strip from the xml description \p xml_element
 */
/**
 * @brief readStage
 * Give \p real_terminal the stage written in \p xml_real, when the
 * layout has one: terminals written before the stage existed have none
 * and keep the number of their position.
 */
static void readStage(const QDomElement &xml_real,
					  const QSharedPointer<RealTerminal> &real_terminal)
{
	bool ok = false;
	const int stage = xml_real.attribute(QStringLiteral("stage")).toInt(&ok);
	if (ok && real_terminal) {
		real_terminal->setStage(stage);
	}
}

bool TerminalStrip::fromXml(QDomElement &xml_element)
{
	if (xml_element.tagName() != xmlTagName()) {
		return false;
	}

		//Read terminal strip data
	auto xml_data = xml_element.firstChildElement(m_data.xmlTagName());
	if (!xml_data.isNull()) {
		m_data.fromXml(xml_data);
	}

		//Read layout
	auto xml_layout = xml_element.firstChildElement(QStringLiteral("layout"));
		//The level's own terminals gone from the project, with the
		//drawing that took the place of each: a bridge naming one of
		//them is on that drawing (issue #2136)
	QHash<QUuid, shared_real_terminal> lost_heads_;
	if (!xml_layout.isNull())
	{
			//The folios holding its terminals are built (lazy folios):
			//a strip is read with the project, before the database could
			//tell where any symbol is
		QSet<QUuid> terminals;
		const QDomNodeList xml_reals = xml_layout.elementsByTagName(RealTerminal::xmlTagName());
		for (int i = 0 ; i < xml_reals.size() ; ++i) {
				//A spare terminal is on no folio
			const auto element_uuid_ = xml_reals.at(i).toElement().attribute(QStringLiteral("element_uuid"));
			if (!element_uuid_.isEmpty()) {
				terminals.insert(QUuid(element_uuid_));
			}
		}
		m_project->buildFoliosHoldingSymbols(terminals);

			//Get all free elements terminal of the project: its own are on
			//the folios just built
		const ElementProvider ep(m_project->builtFolios());
		auto free_terminals = ep.freeTerminal();

			//Read each physical terminal
		for(auto &xml_physical : QETXML::findInDomElement(xml_layout, PhysicalTerminal::xmlTagName()))
		{
			QVector<shared_real_terminal> real_t_vector;
				//The further drawings of a level, with the uuid of the
				//level's own terminal they name (issue #2136)
			QVector<QPair<QUuid, shared_real_terminal>> drawings_;
				//The levels whose own terminal is gone, by the place they
				//held: a drawing of theirs takes it
			QHash<QUuid, int> lost_levels_;
			QHash<QUuid, QDomElement> lost_xml_;

				//Read each real terminal of the current physical terminal of the loop
			for (auto &xml_real : QETXML::findInDomElement(xml_physical, RealTerminal::xmlTagName()))
			{
				const QString drawing_of_ =
						xml_real.attribute(
						PhysicalTerminal::drawingOfXmlAttribute());
					//A spare terminal (on no folio) has its own data
				if (auto spare_ = RealTerminal::spareFromXml(xml_real)) {
					real_t_vector.append(spare_);
					readStage(xml_real, spare_);
					continue;
				}

				const auto uuid_ = QUuid(xml_real.attribute(QStringLiteral("element_uuid")));
				bool found = false;
				for (auto terminal_elmt : std::as_const(free_terminals))
				{
					if (terminal_elmt->uuid() == uuid_)
					{
						if (drawing_of_.isEmpty()) {
							real_t_vector.append(terminal_elmt->realTerminal());
						} else {
							drawings_.append(
									{QUuid(drawing_of_),
									terminal_elmt->realTerminal()});
						}
						readStage(xml_real, terminal_elmt->realTerminal());
							//Remove the actual terminal element from the vector, they dicrease the size
							//of the vector and so each iteration have less terminal element to check
						free_terminals.removeOne(terminal_elmt);
						found = true;
						break;
					}
				}
				if (!found && drawing_of_.isEmpty()) {
					lost_levels_.insert(uuid_, real_t_vector.size());
					lost_xml_.insert(uuid_, xml_real);
					real_t_vector.append(shared_real_terminal());
				}
				if (!found) {
					qWarning() << "TerminalStrip::fromXml: strip" << name()
							   << "lists terminal" << uuid_.toString()
							   << "but no free terminal symbol has this uuid; it is left out";
				}
			}

				//A level whose own terminal is gone (its folio was deleted)
				//is kept by its first remaining drawing, in its place, and
				//its other drawings stay joined to that one. A drawing whose
				//level is not listed at all becomes a level of its own.
			QVector<QPair<shared_real_terminal, shared_real_terminal>> joins_;
			QHash<QUuid, shared_real_terminal> &new_heads_ = lost_heads_;
			for (const auto &drawing_ : std::as_const(drawings_))
			{
				shared_real_terminal head_ = new_heads_.value(drawing_.first);
				for (int i = 0 ; !head_ && i < real_t_vector.size() ; ++i) {
					if (real_t_vector.at(i)
						&& real_t_vector.at(
								i)->elementUuid() == drawing_.first) {
						head_ = real_t_vector.at(i);
					}
				}
				if (head_) {
					joins_.append({head_, drawing_.second});
				} else if (lost_levels_.contains(drawing_.first)) {
					real_t_vector[lost_levels_.value(drawing_.first)] =
							drawing_.second;
						//The stage is the level's, not the drawing's
					drawing_.second->setStage(-1);
					readStage(lost_xml_.value(drawing_.first),
							  drawing_.second);
					new_heads_.insert(drawing_.first, drawing_.second);
				} else {
					real_t_vector.append(drawing_.second);
					new_heads_.insert(drawing_.first, drawing_.second);
				}
			}
			real_t_vector.removeAll(shared_real_terminal());

            if (!real_t_vector.isEmpty()) {
                auto raw_ptr = new PhysicalTerminal(this, real_t_vector);
                auto physical_ = raw_ptr->sharedRef();
                m_physical_terminals.append(physical_);
                for (const auto &join_ : std::as_const(joins_)) {
                    physical_->joinDrawing(join_.first, join_.second);
                }
            }
		}

	}

		//Read bridges
	const auto bridge_vector = QETXML::directChild(xml_element, TerminalStripBridge::xmlTagName());
	for (const auto &xml_bridge : bridge_vector)
	{
		auto bridge_ = new TerminalStripBridge(this);
		auto shared_bridge = bridge_->sharedRef();
		QDomElement read_bridge_ = xml_bridge;
		if (!lost_heads_.isEmpty())
		{
			read_bridge_ = xml_bridge.cloneNode(true).toElement();
			const auto members_ = QETXML::subChild(read_bridge_,
					QStringLiteral("real_terminals"),
					QStringLiteral("real_terminal"));
			for (auto member_ : members_)
			{
				const auto drawing_ = lost_heads_.value(
						QUuid(member_.attribute(QStringLiteral("uuid"))));
				if (drawing_) {
					member_.setAttribute(QStringLiteral("uuid"),
										 drawing_->elementUuid().toString());
				}
			}
		}
		shared_bridge->fromXml(read_bridge_);
		m_bridge.append(shared_bridge);
	}

	return true;
}
