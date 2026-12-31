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
#include "trueterminalstrip.h"
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/terminalstripbridge.h>
#include <devicetype/devicetypecheck.h>
#include <project/projectpropertieshandler.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/qetgraphicsitem.h>
#include <qetproject.h>

#include <algorithm>

#include "terminalstripdrawer.h"

namespace TerminalStripDrawer
{
	/**
	 * @brief TrueTerminalStrip::TrueTerminalStrip
	 * Constructor, this class don't take ownership of @a strip
	 * @param strip
	 * @param plan : the item which draws the strip, if any
	 */
	TrueTerminalStrip::TrueTerminalStrip(TerminalStrip *strip,
										 const QetGraphicsItem *plan) :
		m_strip { strip },
		m_plan_item { plan }
	{}


	QString TrueTerminalStrip::installation() const
	{
		if (m_strip) {
			return m_strip->installation();
		} else {
			return QString();
		}
	}

	QString TrueTerminalStrip::location() const
	{
		if (m_strip) {
			return m_strip->location();
		} else {
			return QString();
		}
	}

	QString TrueTerminalStrip::name() const
	{
			//A connector says what it is in the header of its plan
		if (m_strip && m_strip->isConnector()) {
			return ConnectorPinPlan::ofStrip(m_strip).header();
		} else if (m_strip) {
			return m_strip->name();
		} else {
			return QString();
		}
	}

	/**
	 * @brief TrueTerminalStrip::levelsReversed
	 * @return whether the project asks for the levels of a multi-level
	 * terminal to be drawn highest first, from the left
	 */
	bool TrueTerminalStrip::levelsReversed() const
	{
		return m_strip && m_strip->project()
				&& m_strip->project()->projectPropertiesHandler()
				.terminalStripLayoutHandler().reverseLevels();
	}

	QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> TrueTerminalStrip::physicalTerminal() const
	{
		QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> vector_;
			//The order the levels of a block are drawn in is a setting
			//of the project, read here so that a change takes effect at
			//the next drawing rather than at the next opening
		const bool reverse_ = levelsReversed();
		const Diagram *seen_from_ = m_plan_item ? m_plan_item->diagram()
												: nullptr;
			//A connector is drawn with the pins of its device type
			//which are drawn nowhere, as spare rows after its terminals
		if (m_strip && m_strip->isConnector()) {
			for (const auto &row : ConnectorPinPlan::ofStrip(m_strip).rows) {
				if (row.physical) {
					vector_.append(QSharedPointer<AbstractPhysicalTerminalInterface>{ new TruePhysicalTerminal(row.physical, reverse_, seen_from_) });
				} else {
					vector_.append(QSharedPointer<AbstractPhysicalTerminalInterface>{ new PinPlanRowPhysicalTerminal(row, seen_from_) });
				}
			}
		} else if (m_strip) {
			for (const auto &phy : m_strip->physicalTerminal()) {
				vector_.append(QSharedPointer<AbstractPhysicalTerminalInterface>{ new TruePhysicalTerminal(phy, reverse_, seen_from_) });
			}
		}

		return vector_;
	}

	DevicePinPlanStrip::DevicePinPlanStrip(Element *head,
										   const QetGraphicsItem *plan) :
		m_head { head },
		m_plan_item { plan }
	{}

	QString DevicePinPlanStrip::installation() const {
		return QString();
	}

	QString DevicePinPlanStrip::location() const {
		return QString();
	}

	QString DevicePinPlanStrip::name() const {
		return plan().header();
	}

		//Worked out once for the many calls of a paint: it reads the whole project
	const ConnectorPinPlan::Plan &DevicePinPlanStrip::plan() const
	{
			//Working the plan out asks the scene for the items at a place, which
			//asks this item for its size, which asks for the plan : the answer
			//of the moment (the last plan) is good enough for that one
		if (!m_plan_valid && !m_working) {
			m_working = true;
			m_plan = m_head ? ConnectorPinPlan::ofDevice(DeviceTypeCheck::checkDevice(m_head))
							: ConnectorPinPlan::Plan();
			m_working = false;
			m_plan_valid = true;
		}
		return m_plan;
	}

	void DevicePinPlanStrip::refresh() {
		m_plan_valid = false;
	}

	QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> DevicePinPlanStrip::physicalTerminal() const
	{
		QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> vector_;
		const Diagram *seen_from_ = m_plan_item ? m_plan_item->diagram()
												: nullptr;
		for (const auto &row : plan().rows) {
			vector_.append(QSharedPointer<AbstractPhysicalTerminalInterface>{ new PinPlanRowPhysicalTerminal(row, seen_from_) });
		}
		return vector_;
	}

	TruePhysicalTerminal::TruePhysicalTerminal(QSharedPointer<PhysicalTerminal> physical,
											   bool reverse_levels,
											   const Diagram *seen_from) :
		m_physical { physical },
		m_reverse_levels { reverse_levels },
		m_seen_from { seen_from }
	{}

	QVector<QSharedPointer<AbstractRealTerminalInterface>> TruePhysicalTerminal::realTerminals() const
	{
		QVector<QSharedPointer<AbstractRealTerminalInterface>> vector_;
		if (m_physical) {
			for (const auto &real_ : m_physical->realTerminals()) {
				vector_.append(QSharedPointer<AbstractRealTerminalInterface> { new TrueRealTerminal{ real_, m_seen_from }});
			}
				//The project may ask for the levels of a block to be
				//drawn highest first, from the left: they are handed
				//over in that order then, and every drawing of them --
				//the plan, its cables, its wires -- goes along with it
			if (m_reverse_levels) {
				std::reverse(vector_.begin(), vector_.end());
			}
		}

		return vector_;
	}

	/**
	 * @brief TruePhysicalTerminal::physical
	 * @return the physical terminal this stands for
	 */
	QSharedPointer<PhysicalTerminal> TruePhysicalTerminal::physical() const
	{
		return m_physical;
	}

	TrueRealTerminal::TrueRealTerminal(QSharedPointer<RealTerminal> real,
									   const Diagram *seen_from) :
		m_real { real },
		m_seen_from { seen_from }
	{}

	QString TrueRealTerminal::label() const
	{
		if (m_real) {
			return m_real->label();
		} else {
			return QString();
		}
	}

	bool TrueRealTerminal::isBridged() const
	{
		if (m_real) {
			return m_real->isBridged();
		} else {
			return false;
		}
	}

		//Return a raw pointer, the pointer is not managed by this class
	AbstractBridgeInterface* TrueRealTerminal::bridge() const
	{
		return new TrueBridge(m_real->bridge());
	}

	QString TrueRealTerminal::xref() const
	{
		if (m_real && m_real->isElement()) {
			return m_real->Xref(m_seen_from);
		} else {
			return QString{};
		}
	}

	ElementData::TerminalType TrueRealTerminal::type() const
	{
		return m_real ? m_real->type() : ElementData::TTGeneric;
	}

	bool TrueRealTerminal::isLed() const
	{
		return m_real ? m_real->isLed() : false;
	}

	QString TrueRealTerminal::cable() const
	{
		return m_real ? m_real->cable() : QString();
	}

	bool TrueTerminalStrip::cableAbove(const QString &key) const
	{
		return m_strip && m_strip->cableAbove(key);
	}

	ShieldedCables TrueTerminalStrip::shieldsOf() const
	{
		return m_strip ? m_strip->shieldsOf() : ShieldedCables();
	}

	QVector<CableConnection> TrueRealTerminal::cableConnections() const
	{
		return m_real ? m_real->cableConnections() : QVector<CableConnection>();
	}

	QString TrueRealTerminal::cableWire() const
	{
		return m_real ? m_real->cableWire() : QString();
	}

	QStringList TrueRealTerminal::cableCoreTargets(
		const QString &name, const QUuid &uuid, int slot) const
	{
		return m_real ? m_real->cableCoreTargets(name, uuid, slot) : QStringList();
	}

	QStringList TrueRealTerminal::cableDetails(const QUuid &uuid) const
	{
		return m_real ? m_real->cableDetails(uuid) : QStringList();
	}

	bool TrueRealTerminal::isShield() const
	{
		return m_real ? m_real->isShield() : false;
	}

	QVector<QString> TrueRealTerminal::cableTarget() const
	{
		return m_real ? m_real->cableTarget() : QVector<QString>();
	}

	QVector<QString> TrueRealTerminal::cableTarget(const QUuid &uuid) const
	{
		return m_real ? m_real->cableTarget(uuid) : QVector<QString>();
	}

	QVector<TrueRealTerminal::Wire> TrueRealTerminal::wires() const
	{
		QVector<Wire> result;
		if (!m_real) {
			return result;
		}
		for (const auto &entry : m_real->clampedWires(m_seen_from)) {
			result.append({entry.target, entry.definition, entry.clamping_point,
						   entry.side == RealTerminal::Side::Automatic
								? Edge::Automatic
								: entry.side == RealTerminal::Side::External
									? Edge::Bottom : Edge::Top,
						   entry.place});
		}
		return result;
	}

	int TrueRealTerminal::clampingPointCount() const
	{
		return m_real ? m_real->clampingPointCount() : 0;
	}

	bool TrueRealTerminal::usesEdges() const
	{
		return m_real && m_real->usesSides();
	}

	bool TrueRealTerminal::hasWire() const
	{
		return m_real && m_real->hasWire();
	}

	QColor TrueRealTerminal::color() const
	{
		return m_real ? m_real->color() : QColor();
	}

	QColor TrueRealTerminal::stripeColor() const
	{
		return m_real ? m_real->stripeColor() : QColor();
	}

	qreal TrueRealTerminal::widthMm() const
	{
		return m_real ? m_real->widthMm() : 0;
	}

	int TrueRealTerminal::stage() const
	{
		return m_real ? m_real->stage() : 0;
	}

	ElementData::TerminalForm TrueRealTerminal::form() const
	{
		return m_real ? m_real->form() : ElementData::TFormNone;
	}

	QString TrueRealTerminal::catalogEntry() const
	{
		return m_real ? m_real->catalogEntry() : QString();
	}

	bool TrueRealTerminal::hasSeparatorAfter() const
	{
		return m_real ? m_real->hasSeparatorAfter() : false;
	}

	bool TrueRealTerminal::hasEndStopAfter() const
	{
		return m_real ? m_real->hasEndStopAfter() : false;
	}

	QVector<AbstractBridgeInterface *> TrueRealTerminal::bridges() const
	{
		QVector<AbstractBridgeInterface *> list;
		const auto real_t = m_real;
		TerminalStrip *strip = real_t ? real_t->parentStrip() : nullptr;
		if (!strip) {
			return list;
		}
		for (const auto &bridge : strip->bridgesOf(real_t)) {
			list << new TrueBridge(bridge);
		}
		return list;
	}

	PinPlanRowTerminal::PinPlanRowTerminal(const ConnectorPinPlan::Row &row,
										   const Diagram *seen_from) :
		m_row { row },
		m_seen_from { seen_from }
	{}

	QString PinPlanRowTerminal::label() const {
		return m_row.label;
	}

	bool PinPlanRowTerminal::isBridged() const {
		return false;
	}

	AbstractBridgeInterface* PinPlanRowTerminal::bridge() const {
		return nullptr;
	}

	QString PinPlanRowTerminal::xref() const {
		return m_row.symbol ? RealTerminal::planXref(m_row.symbol, m_seen_from)
							: m_row.xref;
	}

	QVector<PinPlanRowTerminal::Wire> PinPlanRowTerminal::wires() const
	{
		QVector<Wire> result;
		for (const auto &wire : m_row.wires) {
			result.append({wire.first, wire.second});
		}
		return result;
	}

	int PinPlanRowTerminal::clampingPointCount() const {
		return 0;
	}

	bool PinPlanRowTerminal::hasWire() const {
		return !m_row.wires.isEmpty();
	}

	PinPlanRowPhysicalTerminal::PinPlanRowPhysicalTerminal(const ConnectorPinPlan::Row &row,
														   const Diagram *seen_from) :
		m_row { row },
		m_seen_from { seen_from }
	{}

	QVector<QSharedPointer<AbstractRealTerminalInterface>> PinPlanRowPhysicalTerminal::realTerminals() const
	{
		return QVector<QSharedPointer<AbstractRealTerminalInterface>> {
			QSharedPointer<AbstractRealTerminalInterface> { new PinPlanRowTerminal{ m_row, m_seen_from } }};
	}

    TrueBridge::TrueBridge(QSharedPointer<TerminalStripBridge> bridge) :
        m_bridge { bridge }
    {}

	QUuid TrueBridge::uuid() const
	{
		if (m_bridge) {
			return m_bridge->uuid();
		} else {
			return QUuid();
		}
	}

	int TrueBridge::track() const
	{
		return m_bridge ? m_bridge->track() : 1;
	}
}
