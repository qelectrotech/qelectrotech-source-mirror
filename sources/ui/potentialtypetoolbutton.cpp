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
	setToolTip(tr("Potential type of the next conductors drawn"));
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

		//As wide as its widest choice, or the buttons after this one
		//would move each time another is made
	setIcon(QIcon());
	setText(tr("None"));
	int width = sizeHint().width();
	if (project) {
		for (const PotentialType &type : project->potentialTypes().types()) {
			setIcon(swatch(type));
			setText(type.name);
			width = qMax(width, sizeHint().width());
		}
	}
	setMinimumWidth(width);

	const QString name = project ? project->nextPotentialType() : QString();
	PotentialType type;
	if (!name.isEmpty() && project->potentialTypes().find(name, &type)) {
		setIcon(swatch(type));
		setText(type.name);
	} else {
		setIcon(QIcon());
		setText(tr("None"));
	}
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
