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
#include "newprojectoptionswidget.h"

#include "projectconfigpages.h"
#include "qetdiagrameditor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

/**
	@brief NewProjectOptionsWidget::NewProjectOptionsWidget
	The words are those of Project properties > General, and translated
	with them (ProjectMainConfigPage::tr()): it is the same option.
	@param defaults : the options shown
	@param parent
*/
NewProjectOptionsWidget::NewProjectOptionsWidget(const NewProjectDefaults &defaults, QWidget *parent) :
	QWidget(parent)
{
	auto *intro = new QLabel(tr("New projects start with these options. Projects you already have "
								"do not change, and a project made from a template takes those of "
								"the template."));
	intro->setWordWrap(true);

	m_drawing_standard_cb = new QComboBox();
	m_drawing_standard_cb->setObjectName(QStringLiteral("drawingStandard"));
	m_drawing_standard_cb->addItem(ProjectMainConfigPage::tr("As before", "drawing standard"), QString());
	m_drawing_standard_cb->addItem(ProjectMainConfigPage::tr("IEC", "drawing standard"),
			QETProject::drawingStandardName(QETProject::DrawingStandard::Iec));
	m_drawing_standard_cb->addItem(ProjectMainConfigPage::tr("NFPA", "drawing standard"),
			QETProject::drawingStandardName(QETProject::DrawingStandard::Nfpa));
	m_drawing_standard_cb->setToolTip(tr("The standard new projects are drawn to. With IEC the rows of the "
			"sheets are lettered without I and O. Choosing it here also changes the cross-references, sheet "
			"references and wire text side on the other tabs, where they are still as QElectroTech gives them."));
	m_drawing_standard_cb->setCurrentIndex(qMax(0, m_drawing_standard_cb->findData(
			QETProject::drawingStandardName(defaults.drawing_standard))));
		//Picked by the user only, not when the page shows the settings:
		//the labels on the other tabs follow a choice, not a load
	connect(m_drawing_standard_cb, QOverload<int>::of(&QComboBox::activated), this,
			[this, last = m_drawing_standard_cb->currentIndex()](int index) mutable {
			//The one already shown, picked again, is no change
		if (index == last) return;
		last = index;
		emit drawingStandardChosen(m_drawing_standard_cb->currentData().toString());
	});

	m_designation_display_cb = new QComboBox();
	m_designation_display_cb->setObjectName(QStringLiteral("designationDisplay"));
	m_designation_display_cb->addItem(ProjectMainConfigPage::tr(
			"The label only (K1)",
			"designation display"),
			static_cast<int>(QETProject::DesignationDisplay::Label));
	m_designation_display_cb->addItem(ProjectMainConfigPage::tr(
			"Short reference designation, IEC 81346 (=+-), without "
			"what the folio or structure box already gives",
			"designation display"),
			static_cast<int>(QETProject::DesignationDisplay::Short));
	m_designation_display_cb->addItem(ProjectMainConfigPage::tr(
			"Full reference designation, IEC 81346 (=A1+B2-K1)",
			"designation display"),
			static_cast<int>(QETProject::DesignationDisplay::Full));
	m_designation_display_cb->setToolTip(ProjectMainConfigPage::tr(
			"What the label field of each element shows. The "
			"plant and location are the element's own, else those of "
			"its structure box or folio. Only the drawing changes: the "
			"label stays as typed, and a text written with %{label} "
			"still shows the label only.",
			"tooltip"));
	m_designation_display_cb->setCurrentIndex(qMax(0, m_designation_display_cb->findData(
			static_cast<int>(defaults.designation_display))));

	m_auto_conductor_cb = new QCheckBox(QETDiagramEditor::tr(
			"Automatic creation conductor (s)", "Tool tip of auto conductor"));
	m_auto_conductor_cb->setObjectName(QStringLiteral("autoConductor"));
	m_auto_conductor_cb->setToolTip(tr("Terminals placed in line are joined by a wire. "
			"In an open project, Project > Wiring rules switches it on and off."));
	m_auto_conductor_cb->setChecked(defaults.auto_conductor);

	m_plant_location_cb = new QCheckBox(ProjectMainConfigPage::tr(
			"Elements without their own plant or location show those of "
			"their structure box or folio",
			"checkbox label"));
	m_plant_location_cb->setObjectName(QStringLiteral("plantAndLocationInherited"));
	m_plant_location_cb->setToolTip(ProjectMainConfigPage::tr(
			"The variables %{plant} and %{location} of an element that has none of "
			"its own give the plant and location of the structure box around it, "
			"else of its folio, as %{structure_id_full} does. Uncheck to show only "
			"the element's own, as before.",
			"tooltip"));
	m_plant_location_cb->setChecked(defaults.plant_and_location_inherited);

	m_follow_device_types_cb = new QCheckBox(ProjectMainConfigPage::tr(
			"Follow device types when placing and linking",
			"checkbox label"));
	m_follow_device_types_cb->setObjectName(QStringLiteral("followDeviceTypes"));
	m_follow_device_types_cb->setToolTip(ProjectMainConfigPage::tr(
			"A contact is linked only to a device whose type has a free part for "
			"it, and takes that part's terminals; a master symbol placed is asked "
			"its device type. Uncheck to place and link as before.",
			"tooltip"));
	m_follow_device_types_cb->setChecked(defaults.follow_device_types);

	m_contacts_follow_id_cb = new QCheckBox(ProjectMainConfigPage::tr(
			"Contacts wait for the device of their ID",
			"checkbox label"));
	m_contacts_follow_id_cb->setObjectName(QStringLiteral("contactsFollowId"));
	m_contacts_follow_id_cb->setToolTip(ProjectMainConfigPage::tr(
			"A contact may be given the ID of a device that is not drawn yet. It "
			"shows that ID, and is linked when one device gets it. A contact "
			"whose device is deleted waits for it again. Uncheck to link "
			"contacts to drawn devices only.",
			"tooltip"));
	m_contacts_follow_id_cb->setChecked(defaults.contacts_follow_id);

	m_terminal_sides_cb = new QCheckBox(ProjectMainConfigPage::tr(
			"Terminals have an internal and an external side",
			"checkbox label"));
	m_terminal_sides_cb->setObjectName(QStringLiteral("terminalSides"));
	m_terminal_sides_cb->setToolTip(ProjectMainConfigPage::tr(
			"The Terminals tab of a terminal says which side each of its connection "
			"points is on. The terminal list sorts the targets by side, and the "
			"plans draw the internal side above the strip and the external side "
			"below it. On the plans, the wires of a terminal stay where they are "
			"without this option until one of its points has a side.",
			"tooltip"));
	m_terminal_sides_cb->setChecked(defaults.terminal_sides);

	m_number_wires_cb = new QCheckBox(tr("Number new wires 1, 2, 3... through the project"));
	m_number_wires_cb->setObjectName(QStringLiteral("numberWires"));
	m_number_wires_cb->setToolTip(tr("Each new wire takes the first free number of one count; the wires "
			"joined with it share it. In an open project, Numbering > Wire numbers by pattern... "
			"switches it off or gives another pattern."));
	m_number_wires_cb->setChecked(defaults.number_wires);

	m_number_cables_cb = new QCheckBox(tr("Number new cables W1, W2, W3... through the project"));
	m_number_cables_cb->setObjectName(QStringLiteral("numberCables"));
	m_number_cables_cb->setToolTip(tr("The project starts with this cable numbering rule, so drawing "
			"the first cable does not ask for one. A rule saved as the usual one for new projects "
			"goes first. In an open project, Cable numbering changes it."));
	m_number_cables_cb->setChecked(defaults.number_cables);

	auto *choices = new QFormLayout();
	choices->addRow(ProjectMainConfigPage::tr(
			"Drawing standard:",
			"label when configuring"), m_drawing_standard_cb);
	choices->addRow(ProjectMainConfigPage::tr(
			"Element labels show:",
			"label when configuring"), m_designation_display_cb);

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(intro);
	layout->addLayout(choices);
	layout->addWidget(m_auto_conductor_cb);
	layout->addWidget(m_plant_location_cb);
	layout->addWidget(m_follow_device_types_cb);
	layout->addWidget(m_contacts_follow_id_cb);
	layout->addWidget(m_terminal_sides_cb);
	layout->addWidget(m_number_wires_cb);
	layout->addWidget(m_number_cables_cb);
	layout->addStretch();
}

/**
	@brief NewProjectOptionsWidget::defaults
	@return the options as shown
*/
NewProjectDefaults NewProjectOptionsWidget::defaults() const
{
	NewProjectDefaults d;
	d.drawing_standard = QETProject::drawingStandardFromName(m_drawing_standard_cb->currentData().toString());
	d.designation_display = static_cast<QETProject::DesignationDisplay>(
			m_designation_display_cb->currentData().toInt());
	d.auto_conductor = m_auto_conductor_cb->isChecked();
	d.plant_and_location_inherited = m_plant_location_cb->isChecked();
	d.follow_device_types = m_follow_device_types_cb->isChecked();
	d.contacts_follow_id = m_contacts_follow_id_cb->isChecked();
	d.terminal_sides = m_terminal_sides_cb->isChecked();
	d.number_wires = m_number_wires_cb->isChecked();
	d.number_cables = m_number_cables_cb->isChecked();
	return d;
}
