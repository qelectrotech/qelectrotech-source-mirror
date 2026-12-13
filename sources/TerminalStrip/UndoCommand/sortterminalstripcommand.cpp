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
#include "sortterminalstripcommand.h"

#include <bridge/bridgemanager.h>
#include <qetproject.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <diagram.h>
#include <positionorder.h>
#include <qetgraphicsitem/element.h>
#include <utils/qetutils.h>
#include <utils/qetsettings.h>

SortTerminalStripCommand::SortTerminalStripCommand(TerminalStrip *strip, bool rebuild_bridges, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_strip(strip)
{
	setText(QObject::tr("Sort terminal block %1").arg(m_strip->name()));
	m_old_order = m_strip->physicalTerminal();
	m_new_order = m_strip->physicalTerminal();
	sort();

		//The rebuild the button was asked for: the bridges the strip
		//has now are kept to come back on undo -- the ones set in the
		//editor by hand among them, which the sorting never touches
	if (rebuild_bridges) {
		m_rebuild_bridges = true;
		m_saved_bridges = m_strip->bridges();
	}

		//The bridges of the drawing come with the sorting -- and with
		//every strip of the project at once: the hand pressing the
		//button wants the plan in step everywhere, not only where it
		//happened to stand. One undo takes all of it back.
	if (m_strip->project()) {
		const auto strips = m_strip->project()->terminalStrip();
		for (TerminalStrip *strip : strips) {
			if (!strip) {
				continue;
			}
			m_bridges_before.insert(strip, strip->automaticBridges());
			m_bridges_after.insert(strip, BridgeManager::bridgesForStrip(m_strip->project(), strip));
		}
	}
}

void SortTerminalStripCommand::undo()
{
	if (m_strip) {
		m_strip->setOrderTo(m_old_order);
		if (m_rebuild_bridges) {
				//The bridges the strip had come back whole: the
				//hand-set ones the rebuild took away are among them
			m_strip->setBridges(m_saved_bridges);
		}
		for (auto it = m_bridges_before.constBegin() ; it != m_bridges_before.constEnd() ; ++it) {
			if (m_rebuild_bridges && it.key() == m_strip) {
				continue;
			}
			if (it.key()) {
				it.key()->setAutomaticBridges(it.value());
			}
		}
	}
}

void SortTerminalStripCommand::redo()
{
	if (m_strip) {
		m_strip->setOrderTo(m_new_order);
		if (m_rebuild_bridges) {
				//What the strip has goes once, and the sorting brings
				//the bridges of the drawing in their place
			m_strip->setBridges({});
		}
		for (auto it = m_bridges_after.constBegin() ; it != m_bridges_after.constEnd() ; ++it) {
			if (it.key()) {
				it.key()->setAutomaticBridges(it.value());
			}
		}
	}
}

void SortTerminalStripCommand::sort()
{
		//The plan position of a physical terminal is the position of the
		//level that sits on a folio; a terminal whose levels are all
		//spares has no position and is ordered by label only.
	auto position_of = [](const QSharedPointer<PhysicalTerminal> &t_) -> QSharedPointer<RealTerminal>
	{
		if (!t_) {
			return {};
		}
		for (const auto &real_ : t_->realTerminals()) {
			if (real_ && real_->element()) {
				return real_;
			}
		}
		return t_->realTerminalCount() ? t_->realTerminals().constFirst()
									   : QSharedPointer<RealTerminal>();
	};

		//The rule is read once, not for every comparison
	const bool by_label_ = QetSettings::stripSortedByLabel();
	std::stable_sort(m_new_order.begin(), m_new_order.end(),
			[&position_of, by_label_](const QSharedPointer<PhysicalTerminal> &arg1,
						const QSharedPointer<PhysicalTerminal> &arg2)
	{
		return by_label_ ? labelOrderLessThan(position_of(arg1), position_of(arg2))
						 : planOrderLessThan(position_of(arg1), position_of(arg2));
	});
}

/**
	@brief SortTerminalStripCommand::planOrderLessThan
	Order two real terminals the way the plan is drawn : folio by folio,
	then left to right. Terminals with no folio position (spares) come
	last, and the label only breaks ties, so the result stays stable and
	predictable whatever the labels look like ("X1:N" and "X1:PE" stand
	where they are drawn, not at the end).
	Both the auto import and sort() use this, so the two orders of the
	same strip can never fight each other.
	@a a_ terminal to compare
	@a b_ other terminal to compare
	@return true if @a a_ comes before @a b_
*/
bool SortTerminalStripCommand::planOrderLessThan(
		const QSharedPointer<RealTerminal> &a_,
		const QSharedPointer<RealTerminal> &b_)
{
	if (!a_ || !b_) {
		return a_ && !b_;		//a missing terminal goes last
	}

	const Element *ea = a_->element();
	const Element *eb = b_->element();
	auto folio_of = [](const Element *e_) -> int
	{
		return (e_ && e_->diagram()) ? e_->diagram()->folioIndex() : -1;
	};

	const int fa = folio_of(ea);
	const int fb = folio_of(eb);
	if (fa != fb) {
			//A terminal with no folio has no place in the plan order
		if (fa < 0) {
			return false;
		}
		if (fb < 0) {
			return true;
		}
		return fa < fb;
	}
	if (fa >= 0 && ea->pos() != eb->pos()) {
		return PositionOrder::roundedXThenY(ea->pos(), eb->pos());
	}
	return QETUtils::naturalLessThan(a_->label(), b_->label());
}

/**
	@brief SortTerminalStripCommand::labelOrderLessThan
	Order two real terminals by label, in natural order ("X1:2" before
	"X1:10", whatever the case). Two terminals of the same label, as the
	top and bottom of one terminal drawn twice, keep the plan order, so
	the result stays stable. A missing terminal goes last.
	@a a_ terminal to compare
	@a b_ other terminal to compare
	@return true if @a a_ comes before @a b_
*/
bool SortTerminalStripCommand::labelOrderLessThan(
		const QSharedPointer<RealTerminal> &a_,
		const QSharedPointer<RealTerminal> &b_)
{
	if (!a_ || !b_) {
		return a_ && !b_;		//a missing terminal goes last
	}

	const auto label_a = a_->label();
	const auto label_b = b_->label();
	if (QETUtils::naturalLessThan(label_a, label_b)) {
		return true;
	}
	if (QETUtils::naturalLessThan(label_b, label_a)) {
		return false;
	}
	return planOrderLessThan(a_, b_);
}

