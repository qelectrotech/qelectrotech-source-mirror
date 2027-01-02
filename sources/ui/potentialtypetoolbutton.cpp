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
#include <QPainter>
#include <QPixmap>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QToolBar>

namespace {

	/// The colour @p type is drawn in, as in the conductor properties
QIcon swatch(const PotentialType &type)
{
	QPixmap pixmap(24, 12);
	pixmap.fill(type.color);
	return QIcon(pixmap);
}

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
		//One width whatever the types are called, or the buttons after
		//this one would move. The font is fixed with it: a larger one would
		//leave no room for a voltage and its AC or DC. The menu keeps the
		//font of the program
	setFixedWidth(76);
	QFont small = font();
	small.setPixelSize(11);
	setFont(small);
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
	@brief PotentialTypeToolButton::sizeHint
	@return the size of a button with an icon of the toolbar, so that this
	one, which has only a text, is as high as those next to it
*/
QSize PotentialTypeToolButton::sizeHint() const
{
	const auto *bar = qobject_cast<const QToolBar *>(parentWidget());
	QStyleOptionToolButton option;
	initStyleOption(&option);
	return style()->sizeFromContents(QStyle::CT_ToolButton, &option,
		bar ? bar->iconSize() : iconSize(), this);
}

/**
	@brief PotentialTypeToolButton::paintEvent
	The usual button, with a line of the colour of the type along its
	bottom, up to the arrow of the menu.
	@param event
*/
void PotentialTypeToolButton::paintEvent(QPaintEvent *event)
{
	QToolButton::paintEvent(event);
	if (m_color.isValid() && isEnabled()) {
		QPainter(this).fillRect(QStyle::visualRect(layoutDirection(), rect(),
			QRect(2, height() - 6, width() - 13, 4)), m_color);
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
