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
#include "devicerenumberdialog.h"

#include "../autoNum/devicerenumber.h"
#include "../autoNum/ui/renumberpreviewdialog.h"
#include "../qetproject.h"
#include "foliobuildprogress.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QRadioButton>
#include <QUndoStack>
#include <QVBoxLayout>

void DeviceRenumberDialog::run(QETProject *project, QWidget *parent)
{
	if (!project || project->isReadOnly()) return;
	const QString title = tr("Renumber devices");

	QDialog dialog(parent);
	dialog.setWindowTitle(title);
	auto *layout = new QVBoxLayout(&dialog);
	auto *help = new QLabel(tr(
		"Numbers the devices of the whole project again from 1, by the "
		"letters of their labels and in each plant and location: K7 and K3 "
		"become K1 and K2. The terminals have their own window, Automatic "
		"numbering of terminals."), &dialog);
	help->setWordWrap(true);
	layout->addWidget(help);
	auto *columns = new QRadioButton(tr("From left to right, each column from the top"), &dialog);
	auto *rows = new QRadioButton(tr("From the top down, each row from the left"), &dialog);
	columns->setObjectName(QStringLiteral("renumberColumns"));
	rows->setObjectName(QStringLiteral("renumberRows"));
	columns->setChecked(true);
	layout->addWidget(columns);
	layout->addWidget(rows);
	auto *buttons = new QDialogButtonBox(
				QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	if (dialog.exec() != QDialog::Accepted) return;

	QET::buildFoliosShowingProgress(project, title, parent);
	const auto plan = DeviceRenumber::plan(project,
			rows->isChecked() ? DeviceRenumber::Order::Rows
							  : DeviceRenumber::Order::Columns);
	QVector<RenumberPreviewDialog::LeftAlone> left;
	for (Element *element : plan.frozen)
		left.append({element, tr("(frozen)")});
	for (Element *element : plan.held)
		left.append({element, tr("(a part of it keeps its label)")});
	for (Element *element : plan.followed)
		left.append({element, tr("(numbered by a formula)")});
	for (Element *element : plan.outside)
		left.append({element, tr("(of a terminal strip, or of a device not drawn)")});
	for (Element *element : plan.unnumbered)
		left.append({element, tr("(no number at the end)")});
	const QString intro = plan.changes.isEmpty()
			? tr("The devices are numbered in order already.")
			: tr("%n symbol(s) get another label.", nullptr, int(plan.changes.size()));
	if (RenumberPreviewDialog::ask(parent, title, intro, plan.changes, left)
			!= RenumberPreviewDialog::Answer::Go) return;
	if (auto *command = DeviceRenumber::command(project, plan))
		project->undoStack()->push(command);
}
