// SPDX-License-Identifier: GPL-2.0-or-later
#include "titlefieldsmenu.h"

#include "../diagramcontext.h"
#include "../qetproject.h"

#include <QKeyEvent>

using Fields = TitleBlockCheck::Fields;

TitleFieldsMenu::TitleFieldsMenu(Fields which, QWidget *parent) :
	QMenu(parent),
	m_which(which)
{
	setTitle(tr("Fields to check"));
}

void TitleFieldsMenu::fill(QETProject *project)
{
	clear();
	const QStringList chosen = project
			? TitleBlockCheck::fields(project->projectProperties(), m_which)
			: TitleBlockCheck::defaultFields(m_which);
	QStringList listed = TitleBlockCheck::shownFields(project) + chosen;
	listed.removeDuplicates();
	for (const QString &field : std::as_const(listed)) {
		QString name = TitleBlockCheck::fieldName(field);
		QAction *action = addAction(name.replace(QLatin1Char('&'), QLatin1String("&&")));
		action->setData(field);
		action->setCheckable(true);
			// no choice made: every field shown must be filled in
		action->setChecked(chosen.isEmpty() || chosen.contains(field));
		connect(action, &QAction::toggled, this, &TitleFieldsMenu::fieldsChanged);
	}
}

QStringList TitleFieldsMenu::fields() const
{
	QStringList ticked;
	const auto all = actions();
	for (const QAction *action : all)
		if (action->isChecked()) ticked << action->data().toString();
	if (m_which == Fields::Filled && ticked.size() == all.size()) return QStringList();
	return ticked;
}

QString TitleFieldsMenu::summary() const
{
	QStringList chosen = fields(), names;
	if (chosen.isEmpty()) chosen = TitleBlockCheck::defaultFields(m_which);
	if (chosen.isEmpty()) return tr("Every field shown");
	for (const QString &field : std::as_const(chosen))
		names << TitleBlockCheck::fieldName(field);
	return names.join(QStringLiteral(", "));
}

	/// Tick or untick the entry under the mouse or the keys, without
	/// closing the menu
bool TitleFieldsMenu::toggleActive()
{
	QAction *action = activeAction();
	if (!action || !action->isEnabled() || !action->isCheckable()) return false;
	action->toggle();
	return true;
}

void TitleFieldsMenu::mouseReleaseEvent(QMouseEvent *event)
{
	if (!actionAt(event->position().toPoint()) || !toggleActive())
		QMenu::mouseReleaseEvent(event);
}

void TitleFieldsMenu::keyPressEvent(QKeyEvent *event)
{
	if (event->key() != Qt::Key_Space || !toggleActive())
		QMenu::keyPressEvent(event);
}
