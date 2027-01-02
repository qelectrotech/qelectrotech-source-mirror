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
#include "potentialtypetoolbutton.h"

#include "diagram.h"
#include "diagramview.h"
#include "projectview.h"
#include "properties/potentialtypes.h"
#include "qetdiagrameditor.h"
#include "qetproject.h"

#include <QIcon>
#include <QMenu>
#include <QPixmap>
#include <QStyleOptionToolButton>
#include <QStylePainter>

namespace {

	/// The colour @p type is drawn in, as in the conductor properties
QIcon swatch(const PotentialType &type)
{
	QPixmap pixmap(24, 12);
	pixmap.fill(type.color);
	return QIcon(pixmap);
}

	/// Height of the line that shows the colour of the chosen type
constexpr int color_line = 4;
	/// Room left free on each side of the name
constexpr int side_margin = 3;

} // namespace

/**
	@brief PotentialTypeToolButton::PotentialTypeToolButton
	@param editor : the diagram editor this button acts on
	@param parent
*/
PotentialTypeToolButton::PotentialTypeToolButton(QETDiagramEditor *editor,
		QWidget *parent) :
	QToolButton(parent),
	m_editor(editor)
{
	setPopupMode(QToolButton::InstantPopup);
	setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	setStatusTip(tr("Used when the project draws conductors from their "
		"potential type, chosen on each conductor", "status bar tip"));
	setMenu(new QMenu(this));
	connect(menu(), &QMenu::aboutToShow,
		this, &PotentialTypeToolButton::rebuildMenu);
	updateState();
}

/**
	@brief PotentialTypeToolButton::updateState
	Follow the current project: show the type chosen in it, and be greyed
	out when it does not let a conductor choose its type, is read-only, or
	has no folio to draw on.
*/
void PotentialTypeToolButton::updateState()
{
	ProjectView *view = m_editor ? m_editor->currentProjectView() : nullptr;
	QETProject *project = view ? view->project() : nullptr;
	if (project != m_project) {
		if (m_project) {
			disconnect(m_project, &QETProject::settingsChanged,
				this, &PotentialTypeToolButton::updateState);
		}
		m_project = project;
		if (m_project) {
			connect(m_project, &QETProject::settingsChanged,
				this, &PotentialTypeToolButton::updateState);
		}
	}

	DiagramView *folio = view ? view->currentDiagram() : nullptr;
	setEnabled(project && folio && !folio->diagram()->isReadOnly()
		&& project->potentialTypes().mode()
			== PotentialTypes::Mode::PerWire);

		//One width whatever the types are called and whatever the language
		//is, or a long name would take the room of other buttons and those
		//after this one would move. "None" is not translated here for that
		//reason. A name too long for it is cut by shownText(). The height is
		//that of a button with an icon, or the line would touch the name
	setIcon(swatch(PotentialType()));
	setText(QStringLiteral("None"));
	const QSize size = sizeHint();
	setFixedWidth(size.width());
	setMinimumHeight(size.height());
	setIcon(QIcon());

	PotentialType type;
	if (project && project->potentialTypes().find(
			project->nextPotentialType(), &type)) {
		m_color = type.color;
		setText(type.name);
	} else {
		m_color = QColor();
		setText(tr("None"));
	}
	update();
	setToolTip(tr("Potential type of the next conductors drawn") + QLatin1Char('\n')
		+ nextConductorText(project));
}

/**
	@brief PotentialTypeToolButton::shownFont
	@return the font of the name: one size below the font of the toolbar,
	so that a voltage and its AC or DC fit
*/
QFont PotentialTypeToolButton::shownFont() const
{
	QFont small = font();
	if (small.pointSizeF() > 1) {
		small.setPointSizeF(small.pointSizeF() - 1);
	} else if (small.pixelSize() > 1) {
		small.setPixelSize(small.pixelSize() - 1);
	}
	return small;
}

/**
	@brief PotentialTypeToolButton::shownText
	@return the name of the type as the button shows it, cut when it is
	too long; the tooltip tells it whole
*/
QString PotentialTypeToolButton::shownText() const
{
	return QFontMetrics(shownFont(), this).elidedText(text(),
		Qt::ElideRight, width() - 2 * side_margin);
}

/**
	@brief PotentialTypeToolButton::paintEvent
	The button of the style, with the name of the type over a line of its
	colour. The arrow of the menu is drawn here too, above that line: the
	style would put it behind.
*/
void PotentialTypeToolButton::paintEvent(QPaintEvent *)
{
	QStylePainter painter(this);
	QStyleOptionToolButton option;
	initStyleOption(&option);
	option.text.clear();
	option.features &= ~QStyleOptionToolButton::HasMenu;
	painter.drawComplexControl(QStyle::CC_ToolButton, option);

	const int raise = color_line / 2;
	painter.setFont(shownFont());
	painter.drawItemText(rect().adjusted(side_margin, 0, -side_margin, -raise),
		Qt::AlignCenter, palette(), isEnabled(), shownText(),
		QPalette::ButtonText);

	QStyleOption arrow;
	arrow.initFrom(this);
	arrow.rect = QStyle::visualRect(layoutDirection(), rect(),
		QRect(width() - 9, height() - 9 - raise, 7, 7));
	painter.drawPrimitive(QStyle::PE_IndicatorArrowDown, arrow);

	if (m_color.isValid()) {
		if (!isEnabled()) {
			painter.setOpacity(0.4);
		}
		painter.fillRect(2, height() - 2 - color_line, width() - 4,
			color_line, m_color);
	}
}

/**
	@brief PotentialTypeToolButton::nextConductorText
	@param project : may be null
	@return the type the next conductors of @p project are drawn with and,
	when the project keeps them (@see PotentialTypes::showCores()), the
	conductor colour, section and type it gives them; one line for each
*/
QString PotentialTypeToolButton::nextConductorText(const QETProject *project)
{
	PotentialType type;
	if (!project || !project->potentialTypes().find(
			project->nextPotentialType(), &type)) {
		return tr("Potential type: None");
	}
	QStringList lines{tr("Potential type: %1").arg(type.name)};
	if (project->potentialTypes().showCores()) {
		if (!type.wire_color.isEmpty()) {
			lines << tr("Conductor colour: %1").arg(type.wire_color);
		}
		if (!type.wire_section.isEmpty()) {
			lines << tr("Conductor section: %1").arg(type.wire_section);
		}
		if (!type.conductor_type.isEmpty()) {
			lines << tr("Conductor type: %1").arg(type.conductor_type);
		}
	}
	return lines.join(QLatin1Char('\n'));
}

/**
	@brief PotentialTypeToolButton::rebuildMenu
	List the types the project has now, the chosen one ticked.
*/
void PotentialTypeToolButton::rebuildMenu()
{
	menu()->clear();
	if (!m_project) {
		return;
	}
	const QString chosen = m_project->nextPotentialType();
	const auto add = [this, &chosen](const QIcon &icon,
			const QString &text, const QString &name) {
		QAction *action = menu()->addAction(icon, text);
		action->setCheckable(true);
		action->setChecked(name == chosen);
		connect(action, &QAction::triggered,
			this, [this, name]() { choose(name); });
	};
	add(QIcon(), tr("Potential type: None"), QString());
	for (const PotentialType &type : m_project->potentialTypes().types()) {
		add(swatch(type), type.name, type.name);
	}
}

/**
	@brief PotentialTypeToolButton::choose
	@param name : the type of the next conductors, empty for none
*/
void PotentialTypeToolButton::choose(const QString &name)
{
	if (m_project) {
		m_project->setNextPotentialType(name);
	}
	updateState();
}
