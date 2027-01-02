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
#include "terminalstriplayoutshandler.h"

#include <QDomDocument>
#include <QObject>

TerminalStripLayoutsHandler::TerminalStripLayoutsHandler() :
	QObject()
{

	m_default_layout = QSharedPointer<TerminalStripLayoutPattern>::create();
	m_default_layout->m_name = QObject::tr("Default layout");
}

QSharedPointer<TerminalStripLayoutPattern> TerminalStripLayoutsHandler::defaultLayout()
{
	return m_default_layout;
}

/**
 * @brief TerminalStripLayoutsHandler::connectorLayout
 * The default layout of the plan of a connector (a plug or a socket).
 * It is the default layout with a wider header, which says the name, the
 * kind and the device type of the connector, one on each line. It is worked
 * out, never saved: only its font follows the default layout's.
 * @return the layout shared by the plans of the connectors
 */
QSharedPointer<TerminalStripLayoutPattern> TerminalStripLayoutsHandler::connectorLayout()
{
	if (m_connector_layout.isNull()) {
		m_connector_layout = QSharedPointer<TerminalStripLayoutPattern>::create();
		m_connector_layout->m_name = QObject::tr("Connector layout");
		m_connector_layout->m_header_rect = QRectF{0, 30, 110, 146};
	}
	m_connector_layout->setFont(m_default_layout->font());
	return m_connector_layout;
}

/**
 * @brief TerminalStripLayoutsHandler::stripBreakEnabled
 * @return whether a strip too long for stripBreakWidth() is drawn in
 * several parts when it is placed on a folio
 */
bool TerminalStripLayoutsHandler::stripBreakEnabled() const
{
	return m_strip_break_enabled;
}

/**
 * @brief TerminalStripLayoutsHandler::stripBreakWidth
 * @return the width, in pixels, a drawn part of a strip does not exceed.
 * Only read when the break is enabled.
 */
int TerminalStripLayoutsHandler::stripBreakWidth() const
{
	return m_strip_break_width;
}

/**
 * @brief TerminalStripLayoutsHandler::setStripBreak
 * @param enabled : break a long strip at placement
 * @param width : the width in pixels a drawn part does not exceed
 */
void TerminalStripLayoutsHandler::setStripBreak(bool enabled, int width)
{
		//The width of a break which is off is no change: it is not
		//read until the break is on, and the width shown in the
		//settings is not the width stored. Pressing OK there with the
		//break off said "changed" every time for nothing.
	if (m_strip_break_enabled == enabled
		&& (!enabled || m_strip_break_width == width)) {
		return;
	}
	m_strip_break_enabled = enabled;
	if (enabled) {
		m_strip_break_width = width;
	}
		//The project stores what this handler holds
	emit changed();
}

/**
 * @brief TerminalStripLayoutsHandler::reverseLevels
 * @return whether the levels of a multi-level terminal are drawn
 * highest first, from the left, rather than foot first
 */
bool TerminalStripLayoutsHandler::reverseLevels() const
{
	return m_reverse_levels;
}

/**
 * @brief TerminalStripLayoutsHandler::setReverseLevels
 * @param reverse : draw the levels of a multi-level terminal highest
 * first, from the left
 */
void TerminalStripLayoutsHandler::setReverseLevels(bool reverse)
{
	if (m_reverse_levels == reverse) {
		return;
	}
	m_reverse_levels = reverse;
		//The project stores what this handler holds
	emit changed();
}

/**
 * @brief TerminalStripLayoutsHandler::planSheet
 * @return the format and the title block of the sheets made for the
 * terminal plans, nothing when they are as every other new sheet
 */
std::optional<TerminalPlanSheet> TerminalStripLayoutsHandler::planSheet() const
{
	return m_plan_sheet;
}

/**
 * @brief TerminalStripLayoutsHandler::setPlanSheet
 * @param sheet : the sheets made for the terminal plans, nothing to make
 * them as every other new sheet
 */
void TerminalStripLayoutsHandler::setPlanSheet(
		const std::optional<TerminalPlanSheet> &sheet)
{
	if (!sheet && !m_plan_sheet) {
		return;
	}
	if (sheet && m_plan_sheet && m_plan_sheet->border == sheet->border
		&& m_plan_sheet->title_block == sheet->title_block) {
		return;
	}
	m_plan_sheet = sheet;
		//The project stores what this handler holds
	emit changed();
}

/**
 * @brief TerminalStripLayoutsHandler::toXml
 * Append the default layout (font included) as a child of @a parent_element
 * @param parent_element
 */
void TerminalStripLayoutsHandler::toXml(QDomElement &parent_element) const
{
	auto document = parent_element.ownerDocument();
	parent_element.appendChild(m_default_layout->toXml(document));

		//The break of the strips is only written when it is set, so a
		//project which never turned it on saves exactly as it did before
	if (m_strip_break_enabled) {
		auto break_element = document.createElement(QStringLiteral("strip_break"));
		break_element.setAttribute(QStringLiteral("width"), m_strip_break_width);
		parent_element.appendChild(break_element);
	}

		//The order of the levels is only written when it is reversed,
		//so a project which never asked for it saves exactly as it did
		//before
	if (m_reverse_levels) {
		parent_element.appendChild(document.createElement(QStringLiteral("reverse_levels")));
	}

		//And so are the sheets of the terminal plans, when they have a
		//format of their own
	if (m_plan_sheet) {
		auto sheet_element = document.createElement(QStringLiteral("terminal_plan_sheet"));
		auto border_element = document.createElement(QStringLiteral("border"));
		m_plan_sheet->border.toXml(border_element);
		sheet_element.appendChild(border_element);
		auto title_element = document.createElement(QStringLiteral("inset"));
		m_plan_sheet->title_block.toXml(title_element);
		sheet_element.appendChild(title_element);
		parent_element.appendChild(sheet_element);
	}
}

/**
 * @brief TerminalStripLayoutsHandler::fromXml
 * Load the default layout from the child of @a parent_element, if any.
 * The existing layout object is modified in place because the terminal
 * strip items share it.
 * @param parent_element
 */
void TerminalStripLayoutsHandler::fromXml(const QDomElement &parent_element)
{
	m_default_layout->fromXml(
		parent_element.firstChildElement(TerminalStripLayoutPattern::xmlTagName()));

		//A file from before the break knew it does not have the element,
		//and the break stays off: the strips are drawn as they always were
	const auto break_element = parent_element.firstChildElement(QStringLiteral("strip_break"));
	m_strip_break_enabled = !break_element.isNull();
	m_strip_break_width = break_element.attribute(QStringLiteral("width")).toInt();

		//The same for the order of the levels: no element, and they are
		//drawn foot first the way every older file draws them
	m_reverse_levels = !parent_element
			.firstChildElement(QStringLiteral("reverse_levels")).isNull();

	m_plan_sheet.reset();
	const auto sheet_element = parent_element.firstChildElement(
			QStringLiteral("terminal_plan_sheet"));
	if (!sheet_element.isNull()) {
		TerminalPlanSheet sheet;
		auto border_element = sheet_element.firstChildElement(QStringLiteral("border"));
		sheet.border.fromXml(border_element);
		sheet.title_block.fromXml(sheet_element.firstChildElement(QStringLiteral("inset")));
		m_plan_sheet = sheet;
	}
}
