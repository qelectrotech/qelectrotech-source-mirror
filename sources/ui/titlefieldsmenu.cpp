// SPDX-License-Identifier: GPL-2.0-or-later
#include "titlefieldsmenu.h"

#include "../diagramcontext.h"
#include "../qetproject.h"

#include <QKeyEvent>

#include <algorithm>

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
	QStringList listed = TitleBlockCheck::shownFields(project) + chosen
			+ TitleBlockCheck::defaultFields(m_which);
	listed.removeDuplicates();
	listed.removeAll(TitleBlockCheck::noField());
	for (const QString &field : std::as_const(listed)) {
		QString name = TitleBlockCheck::fieldName(field);
		QAction *action = addAction(name.replace(QLatin1Char('&'), QLatin1String("&&")));
		action->setData(field);
		action->setCheckable(true);
		action->setChecked(chosen.isEmpty() ? isDefault(field) : chosen.contains(field));
		connect(action, &QAction::toggled, this, &TitleFieldsMenu::fieldsChanged);
	}
}

	/// Whether @p field is ticked while the project makes no choice
bool TitleFieldsMenu::isDefault(const QString &field) const
{
	return m_which == Fields::Filled
			? !TitleBlockCheck::isRevisionField(field)
			: TitleBlockCheck::defaultFields(m_which).contains(field);
}

QStringList TitleFieldsMenu::fields() const
{
	QStringList ticked;
	bool by_default = true;
	const auto all = actions();
	for (const QAction *action : all) {
		const QString field = action->data().toString();
		if (action->isChecked()) ticked << field;
		if (action->isChecked() != isDefault(field)) by_default = false;
	}
	if (by_default) return QStringList();
	return ticked.isEmpty() ? QStringList(TitleBlockCheck::noField()) : ticked;
}

QString TitleFieldsMenu::summary() const
{
	QStringList chosen = fields(), names;
	if (chosen.isEmpty()) chosen = TitleBlockCheck::defaultFields(m_which);
	if (chosen.isEmpty()) {
		const auto all = actions();
		const bool revisions = std::any_of(all.cbegin(), all.cend(), [this](const QAction *action) {
			return !isDefault(action->data().toString());
		});
		return revisions ? tr("Every field but the revision rows") : tr("Every field shown");
	}
	if (chosen.contains(TitleBlockCheck::noField())) return tr("No field");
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
