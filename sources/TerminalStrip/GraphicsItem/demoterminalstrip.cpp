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
#include "demoterminalstrip.h"

#include <autoNum/assignvariables.h>

namespace TerminalStripDrawer
{

/*========= DemoBridge =========*/
	class DemoBridge : public AbstractBridgeInterface
	{
		public:
			DemoBridge(const QUuid &uuid) :
				m_uuid { uuid } {}

			QUuid uuid() const override {
				return m_uuid;
			}

		private:
			const QUuid m_uuid;
	};

    class DemoRealTerminal : public AbstractRealTerminalInterface
    {
        public:
			DemoRealTerminal(const QString &label, const QString &xref, const QUuid &bridge,
							 ElementData::TerminalType type = ElementData::TTGeneric, bool led = false,
							 const QString &cable = QString(), const QString &wire = QString(), bool shield = false) :
				m_label { label },
				m_xref{ xref },
				m_bridge { bridge },
				m_type { type },
				m_led { led },
				m_cable { cable },
				m_wire { wire },
				m_shield { shield }
            {}

			QString label() const override {
				return m_label;
			}

			bool isBridged() const override {
				return true;
			}

			DemoBridge *bridge() const override {
				return new DemoBridge { m_bridge };
			}

			QString xref() const override {
				return m_xref;
			}

			ElementData::TerminalType type() const override {
				return m_type;
			}

			bool isLed() const override {
				return m_led;
			}

			QString cable() const override {
				return m_cable;
			}

			QString cableWire() const override {
				return m_wire;
			}

			QVector<CableConnection> cableConnections() const override
			{
				auto cables = AbstractRealTerminalInterface::cableConnections();
				for (auto &cable : cables) {
					cable.type = QStringLiteral("NYM-J 3x1,5");
				}
				return cables;
			}

			bool isShield() const override {
				return m_shield;
			}

        private:
			QString m_label, m_xref;
            QUuid m_bridge;
			ElementData::TerminalType m_type;
			bool m_led;
			QString m_cable, m_wire;
			bool m_shield;
    };

	class DemoPhysicalTerminal : public AbstractPhysicalTerminalInterface
	{
		public:
			DemoPhysicalTerminal(QVector<QSharedPointer<AbstractRealTerminalInterface>> real_terminals) :
				m_real_terminals { real_terminals}
			{}

			QVector<QSharedPointer<AbstractRealTerminalInterface>> realTerminals() const override {
				return m_real_terminals;
			}

		private:
			QVector<QSharedPointer<AbstractRealTerminalInterface>> m_real_terminals;
	};



/*========= DemoTerminalStrip =========*/

	/**
	 * @brief DemoTerminalStrip::DemoTerminalStrip
	 */
	DemoTerminalStrip::DemoTerminalStrip()
	{
		build();
	}

	QVector<QSharedPointer<AbstractPhysicalTerminalInterface> > DemoTerminalStrip::physicalTerminal() const
	{
		return m_physical_terminal;
	}

	void DemoTerminalStrip::setXrefLabel(const QString &label)
	{
		if (m_xref_label == label) {
			return;
		}
		m_xref_label = label;
		m_physical_terminal.clear();
		build();
	}

	/**
	 * @brief DemoTerminalStrip::xref
	 * @param folio : number of the example folio
	 * @param column : column on it, in the row A
	 * @return the example cross-reference to that place
	 */
	QString DemoTerminalStrip::xref(int folio, unsigned int column) const
	{
		if (m_xref_label.isEmpty()) {
			return QStringLiteral("%1_A%2").arg(folio).arg(column);
		}
		autonum::FormulaContext context;
		context.folio = QString::number(folio);
		context.folio_title = QObject::tr("Title");
		context.folio_index = folio - 1;
		context.folio_total = 3;
		context.plant = QStringLiteral("INST");
		context.locmach = QStringLiteral("LOC");
		context.has_element = true;
		context.element_position = DiagramPosition(QStringLiteral("A"), column);
		autonum::sequentialNumbers no_numbers;
		return autonum::AssignVariables::formulaToLabel(
					m_xref_label, no_numbers, context);
	}

	void DemoTerminalStrip::build()
	{
		QUuid lvl_1 = QUuid::createUuid();
		QUuid lvl_2 = QUuid::createUuid();
		QUuid lvl_3 = QUuid::createUuid();
		QUuid lvl_4 = QUuid::createUuid();

		QVector <QSharedPointer<AbstractRealTerminalInterface>> real_terminals_vector;

		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("24vdc"),
																									xref(1, 1),
																									lvl_1, ElementData::TTFuse, false, QStringLiteral("9W2"), QStringLiteral("1"), false)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("0vdc"),
																									xref(1, 2),
																									lvl_2, ElementData::TTSectional, false, QStringLiteral("9W2"), QStringLiteral("2"), false)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("signal"),
																									xref(1, 3),
																									lvl_3, ElementData::TTDiode, false, QStringLiteral("9W2"), QStringLiteral("3"), false)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("teach"),
																									xref(1, 4),
																									lvl_4, ElementData::TTGround, false, QStringLiteral("9W2"), QStringLiteral(""), true)};
		m_physical_terminal << QSharedPointer<AbstractPhysicalTerminalInterface> {
																				 new DemoPhysicalTerminal {real_terminals_vector}};

        real_terminals_vector.clear();
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("24vdc"),
																									xref(2, 1),
																									lvl_1, ElementData::TTGeneric, true)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("0vdc"),
																									xref(2, 2),
																									lvl_2, ElementData::TTFuse, true)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("signal"),
																									xref(2, 3),
																									lvl_3)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("teach"),
																									xref(2, 4),
																									lvl_4)};
		m_physical_terminal << QSharedPointer<AbstractPhysicalTerminalInterface> {
																				 new DemoPhysicalTerminal {real_terminals_vector}};


        real_terminals_vector.clear();
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("24vdc"),
																									xref(3, 1),
																									lvl_1)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("0vdc"),
																									xref(3, 2),
																									lvl_2)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("signal"),
																									xref(3, 3),
																									lvl_3)};
		real_terminals_vector << QSharedPointer<AbstractRealTerminalInterface> {
																			   new DemoRealTerminal( QStringLiteral("teach"),
																									xref(3, 4),
																									lvl_4)};
		m_physical_terminal << QSharedPointer<AbstractPhysicalTerminalInterface> {
																				 new DemoPhysicalTerminal {real_terminals_vector}};
    }
}
