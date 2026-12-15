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
#include "ui/foliogroupdialog.h"

#include "diagram.h"
#include "qetproject.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QUndoCommand>
#include <QUndoStack>
#include <QVBoxLayout>

namespace {

	/// The label of @p field, as in the folio properties
QString labelOf(FolioGroupEdit::Field field)
{
	using F = FolioGroupEdit::Field;
	switch (field) {
		case F::HigherPlant:    return FolioGroupDialog::tr("Higher-level function (==):");
		case F::Plant:          return FolioGroupDialog::tr("Plant:");
		case F::HigherLocation: return FolioGroupDialog::tr("Higher-level location (++):");
		case F::Location:       return FolioGroupDialog::tr("Location:");
		case F::DocumentKind:   return FolioGroupDialog::tr("Document kind (&):");
		case F::Group:          return FolioGroupDialog::tr("Folio group:");
		case F::Subgroup:       return FolioGroupDialog::tr("Folio sub-group:");
	}
	return {};
}

}

FolioGroupDialog::FolioGroupDialog(const QString &name,
				   const QList<Diagram *> &folios,
				   QWidget *parent) :
	QDialog(parent),
	m_folios(folios)
{
	setWindowTitle(tr("Group properties"));
	setObjectName(QStringLiteral("FolioGroupDialog"));

	QList<TitleBlockProperties> blocks;
	for (Diagram *folio : folios)
		blocks << folio -> border_and_titleblock.exportTitleBlock();

	auto layout = new QVBoxLayout(this);
	auto intro = new QLabel(
		tr("Group %1: %n folio(s). A value set here is given to every "
		   "folio of the group that has the group's value.", nullptr,
		   int(folios.size())).arg(name), this);
	intro -> setWordWrap(true);
	layout -> addWidget(intro);

	auto form = new QFormLayout();
	bool any_own = false;
	for (FolioGroupEdit::Field field : FolioGroupEdit::fields()) {
		const FolioGroupEdit::State state = FolioGroupEdit::state(blocks, field);
		m_values.insert(field, state.value);
		m_own.insert(field, state.own);

		auto edit = new QLineEdit(state.value, this);
		m_edits.insert(field, edit);
		auto row = new QHBoxLayout();
		row -> addWidget(edit, 1);
		if (state.own > 0) {
			any_own = true;
			auto own = new QLabel(tr("%n folio(s) with their own value",
						 nullptr, state.own), this);
			own -> setEnabled(false);
			row -> addWidget(own);
		}
		form -> addRow(labelOf(field), row);
	}
	layout -> addLayout(form);

	m_change_own = new QCheckBox(
		tr("Also change the folios that have their own value"), this);
	m_change_own -> setEnabled(any_own);
	layout -> addWidget(m_change_own);

	auto buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout -> addWidget(buttons);
}

QList<FolioGroupEdit::Change> FolioGroupDialog::changes() const
{
	QList<FolioGroupEdit::Change> list;
	for (FolioGroupEdit::Field field : FolioGroupEdit::fields()) {
		const QString to = m_edits.value(field) -> text();
		const QString from = m_values.value(field);
			// with the box ticked, a field left as it is still gives the
			// folios with their own value the group's
		if (to != from || (changeOwn() && m_own.value(field) > 0))
			list << FolioGroupEdit::Change{field, from, to};
	}
	return list;
}

bool FolioGroupDialog::changeOwn() const
{
	return m_change_own -> isChecked();
}

void FolioGroupDialog::edit(const QString &name, const QList<Diagram *> &folios,
			    QWidget *parent)
{
	if (folios.isEmpty())
		return;
	QETProject *project = folios.first() -> project();
	if (!project || project -> isReadOnly())
		return;

		// a folio removed while the dialog is open (a script, the live
		// mode) is left out, the project closed ends it
	QList<QPointer<Diagram>> guarded;
	for (Diagram *folio : folios)
		guarded << folio;
	QPointer<QETProject> guarded_project = project;

	FolioGroupDialog dialog(name, folios, parent);
	if (dialog.exec() != QDialog::Accepted || !guarded_project)
		return;
	QList<Diagram *> still_there;
	for (const QPointer<Diagram> &folio : guarded)
		if (folio)
			still_there << folio.data();
	if (QUndoCommand *command = FolioGroupEdit::command(
		    still_there, dialog.changes(), dialog.changeOwn()))
		guarded_project -> undoStack() -> push(command);
}
