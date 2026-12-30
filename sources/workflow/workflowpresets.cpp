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
#include "workflowpresets.h"

#include "conductorproperties.h"
#include "diagramview.h"
#include "project/newprojectdefaults.h"
#include "properties/reportproperties.h"
#include "properties/xrefproperties.h"
#include "qetdiagrameditor.h"
#include "ui/configpage/projectconfigpages.h"
#include "ui/duplicatelabelsdialog.h"

#include <QCoreApplication>
#include <QMap>
#include <QMetaEnum>
#include <QSettings>

#include <algorithm>
#include <functional>

using WorkflowPresets::Kind;
using LabelShows = QETProject::DesignationDisplay;
using Standard = QETProject::DrawingStandard;

namespace {
	const QString undo_key = QStringLiteral("workflow/undo");
	const QString help_lines_key =
			QStringLiteral("diagrameditor/terminal_help_lines");

	/// A setting of the table: on or off, kept in the settings under key
	struct Row {
		const char *key;
		bool standard, free_drawing, structured, parts_driven;
		bool new_projects;
		std::function<QString()> label;

		bool value(Kind kind) const
		{
			switch (kind) {
				case Kind::Standard:    return standard;
				case Kind::FreeDrawing: return free_drawing;
				case Kind::Structured:  return structured;
				case Kind::PartsDriven: return parts_driven;
			}
			return standard;
		}
	};

	/// The words of Configure QElectroTech > General, with their
	/// translations: it is the same setting
	QString general(const char *text)
	{
		return QCoreApplication::translate("GeneralConfigurationPage", text);
	}

	/**
		The table. Standard is what the setting is when never changed.
		The columns are: standard, free drawing, structured, parts-driven,
		and whether only new projects follow it.
	*/
	const QList<Row> &rows()
	{
		static const QList<Row> table{
			{"diagrameditor/context_toolbar", true, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Show commands near the selection")); }},
			{"diagrameditor/mouse_gestures", true, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Right-button mouse gestures")); }},
			{"diagrameditor/terminal_help_lines", true, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Help lines from the terminals of a dragged symbol")); }},
			{"diagramcommands/autonumber-pasted-elements", true, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Automatically number pasted or duplicated elements that follow a numbering")); }},
			{"diagrameditor/ask_label_and_part_placing_symbol", false, false, false, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Ask the label and the part of a symbol when it is placed")); }},
			{"diagrameditor/ask_labels_placing_macro", false, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Ask for the device labels when placing a macro")); }},
			{"diagrameditor/ask_parts_after_head", false, false, false, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"After placing a device's head, ask how to place the parts of its device type")); }},
			{"diagrameditor/sync_panel_footprints", false, false, false, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Keep 2D cabinet footprints in sync with their schematic devices")); }},
			{"check_panel/while_drawing", false, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Check the project while drawing")); }},
			{"duplicate_labels/by_designation", false, false, true, false, false, [] {
				return DuplicateLabelsDialog::tr(
					"One designation is one device; report different part numbers"); }},
			{"diagrameditor/folios_listed_by_group", false, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"List folios by group and sub-group in the Projects panel")); }},
			{"diagrameditor/new_folio_takes_previous_group", false, false, true, false, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"A new folio takes the group and sub-group of the folio before it")); }},
			{"diagrameditor/structure_box_ask_place", false, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Ask for the place of a structure box when it is drawn")); }},
			{"cable/cores_by_role", false, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Give cable cores to wires by color and role")); }},
			{"diagrameditor/conductor_properties_panel", false, false, true, true, false, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Show the properties of a selected conductor in the Selection properties panel")); }},
			{"diagrameditor/auto_break_conductor", false, false, true, true, true, [] {
				return QETDiagramEditor::tr(
					"Automatic disconnection of conductor(s)",
					"Tool tip of auto break conductor"); }},
			{"project/enable-chained-reports", false, false, true, true, true, [] {
				return general(QT_TRANSLATE_NOOP("GeneralConfigurationPage",
					"Enable chained folio reports for report elements")); }},
			{"project/bridges-join-potential", false, false, true, true, true, [] {
				return ProjectMainConfigPage::tr(
					"Bridges join the circuit", "checkbox label"); }},
		};
		return table;
	}

	/// The options of NewProjectDefaults, but for the drawing standard
	NewProjectDefaults projectOptions(Kind kind, Standard standard)
	{
		NewProjectDefaults d;
		d.drawing_standard = standard;
		switch (kind) {
			case Kind::Standard:
				break;
			case Kind::FreeDrawing:
				d.auto_conductor = false;
				break;
			case Kind::Structured:
				d.contacts_follow_id = true;
				d.plant_and_location_inherited = true;
				d.terminal_sides = true;
				d.designation_display = LabelShows::Short;
				break;
			case Kind::PartsDriven:
				d.follow_device_types = true;
				d.contacts_follow_id = true;
				d.plant_and_location_inherited = true;
				break;
		}
		return d;
	}

	QString shown(bool on)
	{
		return on ? QCoreApplication::translate("WorkflowPresets", "On")
			  : QCoreApplication::translate("WorkflowPresets", "Off");
	}

	QString shown(LabelShows display)
	{
		switch (display) {
			case LabelShows::Short:
				return QCoreApplication::translate("WorkflowPresets",
						"Short designation (=+-)");
			case LabelShows::Full:
				return QCoreApplication::translate("WorkflowPresets",
						"Full designation (=+-)");
			case LabelShows::Label: break;
		}
		return QCoreApplication::translate("WorkflowPresets", "Label only");
	}

	QString shown(Standard standard)
	{
		switch (standard) {
			case Standard::Iec:
				return ProjectMainConfigPage::tr("IEC", "drawing standard");
			case Standard::Nfpa:
				return ProjectMainConfigPage::tr("NFPA", "drawing standard");
			case Standard::AsBefore: break;
		}
		return ProjectMainConfigPage::tr("As before", "drawing standard");
	}

	/// What the New project page does when a standard is picked there: the
	/// labels and wire text sides still as the other standard gives them
	void followStandard(QSettings &settings, bool iec)
	{
		const auto xrefs = XRefProperties::defaultProperties();
		for (auto it = xrefs.cbegin() ; it != xrefs.cend() ; ++it) {
			XRefProperties followed = it.value();
			if (!followed.followDrawingStandard(iec)) continue;
			const QString prefix =
					QStringLiteral("diagrameditor/defaultxref") + it.key();
			settings.setValue(prefix + QStringLiteral("master_label"),
					  followed.masterLabel());
			settings.setValue(prefix + QStringLiteral("slave_label"),
					  followed.slaveLabel());
		}

		const QString report = ReportProperties::defaultProperties();
		const QString followed_report =
				ReportProperties::followDrawingStandard(report, iec);
		if (followed_report != report)
			settings.setValue(QStringLiteral("diagrameditor/defaultreportlabel"),
					  followed_report);

		ConductorProperties wire = ConductorProperties::defaultProperties();
		if (wire.followDrawingStandard(iec)) {
			const QMetaEnum sides = QMetaEnum::fromType<Qt::Alignment>();
			const QString prefix =
					QStringLiteral("diagrameditor/defaultconductor");
			settings.setValue(prefix + QStringLiteral("horizontal-alignment"),
					  sides.valueToKey(wire.m_horizontal_alignment));
			settings.setValue(prefix + QStringLiteral("vertical-alignment"),
					  sides.valueToKey(wire.m_vertical_alignment));
		}
	}

	/// What followStandard() would change, as the user knows it
	void addFollowing(QList<WorkflowPresets::Change> &list, bool iec)
	{
		const auto add = [&list, iec](const char *key, const QString &label,
				const QString &as_before, const QString &as_iec) {
			list << WorkflowPresets::Change{QLatin1String(key), label,
					iec ? as_before : as_iec,
					iec ? as_iec : as_before, true};
		};
		const QString before = QStringLiteral("3-B2");
		const QString in_iec = QStringLiteral("/3.B2");

		const auto xrefs = XRefProperties::defaultProperties();
		if (std::any_of(xrefs.cbegin(), xrefs.cend(), [iec](XRefProperties p) {
				return p.followDrawingStandard(iec); }))
			add("xrefs", QCoreApplication::translate("WorkflowPresets",
				"Cross-references are written"), before, in_iec);

		const QString report = ReportProperties::defaultProperties();
		if (ReportProperties::followDrawingStandard(report, iec) != report)
			add("reports", QCoreApplication::translate("WorkflowPresets",
				"Sheet references are written"), before, in_iec);

			//Each side follows alone: one the user chose stays
		const ConductorProperties wire = ConductorProperties::defaultProperties();
		ConductorProperties followed = wire;
		followed.followDrawingStandard(iec);
		if (followed.m_horizontal_alignment != wire.m_horizontal_alignment)
			add("wiretexts-horizontal", QCoreApplication::translate(
				"WorkflowPresets", "Text of a horizontal wire"),
			    QCoreApplication::translate("WorkflowPresets", "Below"),
			    QCoreApplication::translate("WorkflowPresets", "Above"));
		if (followed.m_vertical_alignment != wire.m_vertical_alignment)
			add("wiretexts-vertical", QCoreApplication::translate(
				"WorkflowPresets", "Text of a vertical wire"),
			    QCoreApplication::translate("WorkflowPresets", "Right"),
			    QCoreApplication::translate("WorkflowPresets", "Left"));
	}

	QMap<QString, QVariant> snapshot(const QSettings &settings)
	{
		QMap<QString, QVariant> all;
		const QStringList keys = settings.allKeys();
		for (const QString &key : keys)
			if (!key.startsWith(undo_key)) all.insert(key, settings.value(key));
		return all;
	}

	/// The views keep this one in memory
	void refreshHelpLines(QSettings &settings)
	{
		const bool stored = settings.contains(help_lines_key);
		DiagramView::setTerminalHelpLinesShown(
				settings.value(help_lines_key, true).toBool());
		if (!stored) settings.remove(help_lines_key);
	}
}

QList<Kind> WorkflowPresets::kinds()
{
	return {Kind::FreeDrawing, Kind::Structured, Kind::PartsDriven, Kind::Standard};
}

QString WorkflowPresets::name(Kind kind)
{
	switch (kind) {
		case Kind::FreeDrawing:
			return QCoreApplication::translate("WorkflowPresets", "Free drawing");
		case Kind::Structured:
			return QCoreApplication::translate("WorkflowPresets", "Structured");
		case Kind::PartsDriven:
			return QCoreApplication::translate("WorkflowPresets", "Parts-driven");
		case Kind::Standard: break;
	}
	return QCoreApplication::translate("WorkflowPresets", "Standard settings");
}

QString WorkflowPresets::description(Kind kind)
{
	switch (kind) {
		case Kind::FreeDrawing:
			return QCoreApplication::translate("WorkflowPresets",
				"Draw first: no automatic wires and no tools that pop up.");
		case Kind::Structured:
			return QCoreApplication::translate("WorkflowPresets",
				"Plants, locations and references first, checked while you draw.");
		case Kind::PartsDriven:
			return QCoreApplication::translate("WorkflowPresets",
				"Pick the part when you place a symbol; its contacts follow the device type.");
		case Kind::Standard: break;
	}
	return QCoreApplication::translate("WorkflowPresets",
		"These settings as they are when QElectroTech is installed.");
}

QStringList WorkflowPresets::keys()
{
	QStringList keys;
	for (const Row &row : rows()) keys << QLatin1String(row.key);
	return keys;
}

/**
	@brief WorkflowPresets::drawingStandard
	@return the drawing standard new projects start with now
*/
Standard WorkflowPresets::drawingStandard()
{
	return NewProjectDefaults::fromSettings(QSettings()).drawing_standard;
}

/**
	@brief WorkflowPresets::suggestedStandard
	@return the drawing standard to propose with @p kind: IEC with
	Structured, whose designations are those of IEC 81346, the one of the
	settings with the others
*/
Standard WorkflowPresets::suggestedStandard(Kind kind)
{
	switch (kind) {
		case Kind::Structured: return Standard::Iec;
		case Kind::Standard:   return Standard::AsBefore;
		default:               return drawingStandard();
	}
}

/**
	@brief WorkflowPresets::changes
	@return what apply() would change, in the order of the table
*/
QList<WorkflowPresets::Change> WorkflowPresets::changes(Kind kind, Standard standard)
{
	const QSettings settings;
	QList<Change> list;
	for (const Row &row : rows()) {
		const QString key = QLatin1String(row.key);
		const bool now = settings.value(key, row.standard).toBool();
		if (now != row.value(kind))
			list << Change{key, row.label(), shown(now),
				       shown(row.value(kind)), row.new_projects};
	}

	const NewProjectDefaults now = NewProjectDefaults::fromSettings(settings);
	const NewProjectDefaults then = projectOptions(kind, standard);
	const auto add = [&list](const char *key, const QString &label,
			auto before, auto after) {
		if (before != after)
			list << Change{QLatin1String(key), label, shown(before),
				       shown(after), true};
	};
	add("autoConductor", QETDiagramEditor::tr(
			"Automatic creation conductor (s)", "Tool tip of auto conductor"),
	    now.auto_conductor, then.auto_conductor);
	add("followDeviceTypes", ProjectMainConfigPage::tr(
			"Follow device types when placing and linking", "checkbox label"),
	    now.follow_device_types, then.follow_device_types);
	add("contactsFollowId", ProjectMainConfigPage::tr(
			"Contacts wait for the device of their ID", "checkbox label"),
	    now.contacts_follow_id, then.contacts_follow_id);
	add("plantAndLocationInherited", ProjectMainConfigPage::tr(
			"Elements without their own plant or location show those of "
			"their structure box or folio", "checkbox label"),
	    now.plant_and_location_inherited, then.plant_and_location_inherited);
	add("terminalSides", ProjectMainConfigPage::tr(
			"Terminals have an internal and an external side", "checkbox label"),
	    now.terminal_sides, then.terminal_sides);
	add("designationDisplay", ProjectMainConfigPage::tr(
			"Element labels show:", "label when configuring"),
	    now.designation_display, then.designation_display);
	add("drawingStandard", ProjectMainConfigPage::tr(
			"Drawing standard:", "label when configuring"),
	    now.drawing_standard, then.drawing_standard);
	if (now.drawing_standard != then.drawing_standard)
		addFollowing(list, then.drawing_standard == Standard::Iec);
	return list;
}

/**
	@brief WorkflowPresets::apply
	Give the settings the values of @p kind, and new projects the drawing
	standard @p standard. What changed is noted for undo(), in place of
	what an earlier call noted; nothing is when nothing changes.
*/
void WorkflowPresets::apply(Kind kind, Standard standard)
{
	if (changes(kind, standard).isEmpty()) return;

	QSettings settings;
	const QMap<QString, QVariant> before = snapshot(settings);
	for (const Row &row : rows()) {
		const QString key = QLatin1String(row.key);
		if (settings.value(key, row.standard).toBool() != row.value(kind))
			settings.setValue(key, row.value(kind));
	}
	const bool other_standard = drawingStandard() != standard;
	projectOptions(kind, standard).toSettings(settings);
	if (other_standard) followStandard(settings, standard == Standard::Iec);
	refreshHelpLines(settings);
	const QMap<QString, QVariant> after = snapshot(settings);

	QStringList changed;
	for (auto it = after.cbegin() ; it != after.cend() ; ++it)
		if (!before.contains(it.key()) || before.value(it.key()) != it.value())
			changed << it.key();
	for (auto it = before.cbegin() ; it != before.cend() ; ++it)
		if (!after.contains(it.key())) changed << it.key();

	settings.remove(undo_key);
	settings.beginWriteArray(undo_key, int(changed.size()));
	for (int i = 0 ; i < changed.size() ; ++i) {
		const QString &key = changed.at(i);
		settings.setArrayIndex(i);
		settings.setValue(QStringLiteral("key"), key);
		if (before.contains(key))
			settings.setValue(QStringLiteral("before"), before.value(key));
		if (after.contains(key))
			settings.setValue(QStringLiteral("after"), after.value(key));
	}
	settings.endArray();
}

bool WorkflowPresets::canUndo()
{
	return QSettings().value(undo_key + QStringLiteral("/size"), 0).toInt() > 0;
}

/**
	@brief WorkflowPresets::undo
	Put back what the last apply() changed. A setting changed again since
	is the user's own and stays.
*/
void WorkflowPresets::undo()
{
	struct Step { QString key; QVariant before, after; };
	QList<Step> steps;
	QSettings settings;
	const int size = settings.beginReadArray(undo_key);
	for (int i = 0 ; i < size ; ++i) {
		settings.setArrayIndex(i);
		steps << Step{settings.value(QStringLiteral("key")).toString(),
			      settings.value(QStringLiteral("before")),
			      settings.value(QStringLiteral("after"))};
	}
	settings.endArray();

	for (const Step &step : std::as_const(steps)) {
			//As text: true reads back as "true" from a settings file
		if (step.key.isEmpty()
			|| settings.contains(step.key) != step.after.isValid()
			|| settings.value(step.key).toString() != step.after.toString())
			continue;
		if (step.before.isValid()) settings.setValue(step.key, step.before);
		else settings.remove(step.key);
	}
	settings.remove(undo_key);
	refreshHelpLines(settings);
}
