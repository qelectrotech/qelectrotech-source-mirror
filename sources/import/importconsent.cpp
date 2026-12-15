/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#include "importconsent.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

QString ImportConsent::title(Source source)
{
	switch (source) {
		case Source::Wscad:
			return tr("Warning — Importing a WSCAD project");
		case Source::Splan:
			return tr("Warning — Importing an sPlan schematic (.spl8)");
		case Source::EplanProject:
			return tr("Warning — Importing an EPLAN project (.zw1, .epdz)");
	}
	return QString();
}

QString ImportConsent::text(Source source)
{
	QString what;
	switch (source) {
		case Source::Wscad:
			what = tr("QElectroTech reads the WSCAD project you choose and "
				  "converts it into a QElectroTech project, with "
				  "elements built from its symbols.");
			break;
		case Source::Splan:
			what = tr("QElectroTech reads the sPlan schematic you choose "
				  "and converts it into a QElectroTech project, with "
				  "elements built from its parts.");
			break;
		case Source::EplanProject:
			what = tr("QElectroTech reads the EPLAN project (.zw1 or .epdz) "
				  "you choose and converts it into a QElectroTech project, "
				  "with elements built from its symbols.");
			break;
	}
	return what + QLatin1Char('\n')
		+ tr("QElectroTech cannot determine the origin of the file you "
		     "are importing, nor the terms and conditions that apply "
		     "to it.\n"
		     "By importing this file, you confirm that:\n"
		     "• it is your own project, or a project you have the right "
		     "to use, and you are allowed to read and convert it;\n"
		     "• you will not publish or redistribute elements built from "
		     "third-party symbols unless their source allows it;\n"
		     "• this import is carried out at your own risk and "
		     "responsibility;\n"
		     "• neither QElectroTech, nor its maintainers, nor its "
		     "contributors can be held liable for any unauthorised use of "
		     "this data.");
}

QDialog *ImportConsent::dialog(QWidget *parent, Source source)
{
	QDialog *dialog = new QDialog(parent);
	dialog->setWindowTitle(title(source));
	dialog->setMinimumWidth(480);

	QLabel *label = new QLabel(text(source), dialog);
	label->setWordWrap(true);

	QCheckBox *accept_box = new QCheckBox(
		tr("I have read and accept these terms and conditions."), dialog);

	QDialogButtonBox *buttons = new QDialogButtonBox(
		QDialogButtonBox::Cancel, dialog);
	QPushButton *import_button = buttons->addButton(
		tr("Import"), QDialogButtonBox::AcceptRole);
	import_button->setDefault(true);
	import_button->setObjectName(QStringLiteral("import_consent_accept"));
	import_button->setEnabled(false);

	QObject::connect(accept_box, &QCheckBox::toggled,
		import_button, &QPushButton::setEnabled);
	QObject::connect(buttons, &QDialogButtonBox::accepted,
		dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected,
		dialog, &QDialog::reject);

	QVBoxLayout *layout = new QVBoxLayout(dialog);
	layout->addWidget(label);
	layout->addWidget(accept_box);
	layout->addWidget(buttons);
	return dialog;
}

bool ImportConsent::confirm(QWidget *parent, Source source)
{
	QDialog *notice = dialog(parent, source);
	const bool accepted = notice->exec() == QDialog::Accepted;
	delete notice;
	return accepted;
}
