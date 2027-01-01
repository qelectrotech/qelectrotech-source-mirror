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
#ifndef TERMINALSTRIPLAYOUTSHANDLER_H
#define TERMINALSTRIPLAYOUTSHANDLER_H

#include <QDomElement>
#include <QObject>
#include <QSet>
#include <QSharedPointer>

#include "../../../borderproperties.h"
#include "../../../titleblockproperties.h"
#include "terminalstriplayoutpattern.h"

#include <optional>

/**
 * @brief The TerminalPlanSheet struct
 * What the new sheets the terminal plans are placed on look like
 */
struct TerminalPlanSheet
{
	BorderProperties border;
	TitleBlockProperties title_block;
};

/**
 * @brief The TerminalStripLayoutsHandler class
 * Manage and provide TerminalStripLayoutPattern
 */
class TerminalStripLayoutsHandler : public QObject
{
	Q_OBJECT

	public:
		TerminalStripLayoutsHandler();
		QSharedPointer<TerminalStripLayoutPattern> defaultLayout();
		QSharedPointer<TerminalStripLayoutPattern> connectorLayout();

			/// Whether a strip too long for the width below is drawn in
			/// several parts when it is placed on a folio
		bool stripBreakEnabled() const;
			/// The width, in pixels, a drawn part of a strip does not
			/// exceed; only read when the break is enabled
		int stripBreakWidth() const;
		void setStripBreak(bool enabled, int width);

			/// Whether the levels of a multi-level terminal are drawn
			/// highest first, from the left, rather than foot first
		bool reverseLevels() const;
		void setReverseLevels(bool reverse);

			/// The sheets made for the terminal plans, nothing when they
			/// are as every other new sheet of the project
		std::optional<TerminalPlanSheet> planSheet() const;
		void setPlanSheet(const std::optional<TerminalPlanSheet> &sheet);

		void toXml(QDomElement &parent_element) const;
		void fromXml(const QDomElement &parent_element);

	signals:
			//The default layout, or the break of the strips, was edited
		void changed();

	private:
		QSet<QSharedPointer<TerminalStripLayoutPattern>> m_layout_set;
		QSharedPointer<TerminalStripLayoutPattern> m_default_layout;
		QSharedPointer<TerminalStripLayoutPattern> m_connector_layout;
		bool m_strip_break_enabled{false};
		int m_strip_break_width{0};
			/// Draw the levels of a multi-level terminal highest first
		bool m_reverse_levels{false};
		std::optional<TerminalPlanSheet> m_plan_sheet;
};

#endif // TERMINALSTRIPLAYOUTSHANDLER_H
