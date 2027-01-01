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
#include "../autoconnect.h"
#include "workflowpresets.h"

#include "conductorproperties.h"
#include "diagramview.h"
#include "project/newprojectdefaults.h"
#include "properties/reportproperties.h"
#include "properties/xrefproperties.h"
#include "qetapp.h"
#include "qetproject.h"
#include "utils/qetsettings.h"

#include <QCoreApplication>
#include <QDir>
#include <QMetaEnum>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QSettings>

#include <algorithm>

using WorkflowPresets::Kind;
using LabelShows = QETProject::DesignationDisplay;
using Standard = QETProject::DrawingStandard;

namespace {
	/// The file of mine(), the same in every language
	const QString mine_file = QStringLiteral("my-settings");
	const QString help_lines_key =
			QStringLiteral("diagrameditor/terminal_help_lines");

	/// A setting of the table, on or off
	struct Row {
		const char *key;
		bool standard;		///< when it was never set
		bool free_drawing, structured, parts_driven;

		bool value(Kind kind) const
		{
			switch (kind) {
				case Kind::FreeDrawing: return free_drawing;
				case Kind::Structured:  return structured;
				case Kind::PartsDriven: return parts_driven;
			}
			return standard;
		}
	};

	/// Each of these is read when it is used: no restart is needed
	const Row rows[] = {
		//key, never set, free drawing, structured, parts-driven
		{"diagrameditor/context_toolbar",
			true, false, true, true},
		{"diagrameditor/mouse_gestures",
			true, false, true, true},
		{"diagrameditor/terminal_help_lines",
			true, false, true, true},
		{"diagramcommands/autonumber-pasted-elements",
			true, false, true, true},
		{"diagramcommands/copies_get_next_ids",
			false, false, false, true},
		{"diagrameditor/ask_label_and_part_placing_symbol",
			false, false, false, true},
		{"diagrameditor/ask_label_and_part_for_row",
			false, false, false, true},
		{"diagrameditor/ask_label_in_use",
			false, false, false, true},
		{"diagrameditor/refuse_reserved_signs",
			false, false, false, true},
		{"diagrameditor/wires_below_first_number",
			false, false, false, true},
		{"diagrameditor/symbol_turns_to_wire",
			false, false, false, true},
		{"diagrameditor/drawn_wire_cut_by_symbols",
			false, false, false, true},
		{"diagrameditor/strip_terminals_moved_by_hand",
			false, false, false, true},
		{"diagrameditor/strip_terminals_given_part",
			false, false, false, true},
		{"diagrameditor/strip_list_filtered",
			false, false, false, true},
		{"terminalstrip/references_on_one_line",
			false, false, false, true},
		{"terminalstrip/header_fits_its_box",
			false, false, false, true},
		{"terminalstrip/cable_core_targets_shown",
			false, false, false, true},
		{"diagrameditor/strip_plan_kept_on_sheet",
			false, false, false, true},
		{"diagrameditor/strip_plan_split_to_sheet",
			false, false, false, true},
		{"diagrameditor/strip_cable_details_shown",
			false, false, false, true},
		{"diagrameditor/strip_plan_split_by_height",
			false, false, false, true},
		{"diagrameditor/strip_plan_own_sheet",
			false, false, false, true},
		{"diagrameditor/renumber_devices_by_label",
			false, false, false, true},
		{"diagrameditor/ask_unknown_part",
			false, false, false, true},
		{"diagrameditor/terminals_placed_with_sides",
			false, false, false, true},
		{"reports/terminals_without_pin",
			false, false, false, true},
		{"diagrameditor/terminals_join_strip_of_label",
			false, false, false, true},
		{"diagrameditor/terminal_label_names_strip",
			false, false, false, true},
		{"diagrameditor/ask_labels_placing_macro",
			false, false, true, true},
		{"diagrameditor/ask_parts_after_head",
			false, false, false, true},
		{"diagrameditor/sync_panel_footprints",
			false, false, false, true},
		{"check_panel/while_drawing",
			false, false, true, true},
		{"check_panel/list_unfinished",
			false, false, false, true},
		{"check_panel/parts_fit_device_types",
			false, false, false, true},
		{"check_panel/folio_numbers",
			false, false, false, true},
		{"duplicate_labels/by_designation",
			false, false, true, false},
		{"diagrameditor/folios_listed_by_group",
			false, false, true, true},
		{"diagrameditor/new_folio_takes_previous_group",
			false, false, true, false},
		{"diagrameditor/structure_box_ask_place",
			false, false, true, true},
		{"cable/cores_by_role",
			false, false, true, true},
		{"cable/cores_clear_of_texts",
			false, false, false, true},
		{"cable/type_is_part_number",
			false, false, false, true},
		{"cable-management/use-material-list",
			false, false, false, true},
		{"diagrameditor/conductor_properties_panel",
			false, false, true, true},
		{"diagrameditor/auto_break_conductor",
			false, false, true, true},
		{"project/enable-chained-reports",
			false, false, true, true},
		{"project/bridges-join-potential",
			false, false, true, true},
	};

	const QString split_key =
			QStringLiteral("diagrameditor/split_wire_numbers");

	const QString drag_key =
			QStringLiteral("diagrameditor/drag_places_auto_conductor");

	/// What these two were before Parts-driven, kept while it is used
	const QString before_key =
			QStringLiteral("diagrameditor/wires_before_parts_driven");

	/// Placing along a drag with automatic wires, and the numbers of a wire
	/// cut by a symbol: two potentials, so two numbers where the wires are
	/// numbered by themselves. Parts-driven sets them; the others put back
	/// what was there before, unless it was changed by hand since.
	void setWires(Kind kind, QSettings &live)
	{
		using Split = QetSettings::SplitWireNumbers;
		const bool drag = AutoConnect::dragPlacesWithAutoConductor();
		const Split split = QetSettings::splitWireNumbers();
		if (kind == Kind::PartsDriven) {
			if (!live.contains(before_key))
				live.setValue(before_key, QStringLiteral("%1 %2").arg(int(drag)).arg(int(split)));
			AutoConnect::setDragPlacesWithAutoConductor(true);
			QetSettings::setSplitWireNumbers(Split::FirstKeeps);
			return;
		}
		const QStringList before = live.value(before_key).toString().split(QLatin1Char(' '));
		live.remove(before_key);
		if (before.size() != 2) return;
		if (drag && before.first() == QLatin1String("0"))
			AutoConnect::setDragPlacesWithAutoConductor(false);
		const int was = before.last().toInt();
		if (split == Split::FirstKeeps && was >= 0 && was <= int(Split::BothNew))
			QetSettings::setSplitWireNumbers(Split(was));
	}

	/// The options of new projects. Only Structured asks for a drawing
	/// standard: the others keep the @p current one.
	NewProjectDefaults projectOptions(Kind kind, Standard current)
	{
		NewProjectDefaults d;
		d.drawing_standard = current;
		switch (kind) {
			case Kind::FreeDrawing:
				d.auto_conductor = false;
				break;
			case Kind::Structured:
				d.contacts_follow_id = true;
				d.plant_and_location_inherited = true;
				d.terminal_sides = true;
				d.designation_display = LabelShows::Short;
				d.drawing_standard = Standard::Iec;
				break;
			case Kind::PartsDriven:
				d.follow_device_types = true;
				d.contacts_follow_id = true;
				d.plant_and_location_inherited = true;
				d.terminal_sides = true;
				d.number_wires = true;
				d.number_cables = true;
				break;
		}
		return d;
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

	/// As text: true reads back as "true" from a settings file
	bool same(const QVariant &a, const QVariant &b)
	{
		if (a == b) return true;
		const QString left = a.toString();
		return !left.isEmpty() && left == b.toString();
	}

	/// The settings loading @p file would change
	QStringList differences(const QSettings &file, const QSettings &live)
	{
		const auto parts = ConfigProfile::partsOf(file);
		QStringList keys = file.allKeys() + live.allKeys();
		keys.removeDuplicates();
		QStringList changed;
		for (const QString &key : std::as_const(keys))
			if (!ConfigProfile::isLocalKey(key)
				&& parts.contains(ConfigProfile::partOf(key))
				&& (file.contains(key) != live.contains(key)
				    || !same(file.value(key), live.value(key))))
				changed << key;
		return changed;
	}

	/// The views keep this one in memory
	void refreshHelpLines(QSettings &settings)
	{
		const bool stored = settings.contains(help_lines_key);
		DiagramView::setTerminalHelpLinesShown(
				settings.value(help_lines_key, true).toBool());
		if (!stored) settings.remove(help_lines_key);
	}

	/// False for a file that is damaged: loading it would remove settings
	/// it no longer lists. Read from a copy: QSettings keeps a file it has
	/// read, and only tells the first time that it is damaged.
	bool isUsable(const QString &path)
	{
		const QTemporaryDir dir;
		const QString copy = dir.filePath(QStringLiteral("copy.conf"));
		if (!QFile::copy(path, copy)) return false;
		const QSettings file(copy, QSettings::IniFormat);
		return file.status() == QSettings::NoError
			&& ConfigProfile::isProfile(file)
			&& !ConfigProfile::partsOf(file).isEmpty();
	}

	/// The first time a workflow is used, the user's settings become one
	/// too, to go back to. An ordinary one: it can be replaced or deleted.
	bool keepMine()
	{
		return WorkflowPresets::hasMine()
			|| WorkflowPresets::save(WorkflowPresets::mine(),
					ConfigProfile::choosableParts());
	}
}

QList<Kind> WorkflowPresets::kinds()
{
	return {Kind::FreeDrawing, Kind::Structured, Kind::PartsDriven};
}

QString WorkflowPresets::name(Kind kind)
{
	switch (kind) {
		case Kind::FreeDrawing:
			return QCoreApplication::translate("WorkflowPresets",
				"Free drawing");
		case Kind::Structured:
			return QCoreApplication::translate("WorkflowPresets",
				"Structured");
		case Kind::PartsDriven: break;
	}
	return QCoreApplication::translate("WorkflowPresets", "Parts-driven");
}

QString WorkflowPresets::description(Kind kind)
{
	switch (kind) {
		case Kind::FreeDrawing:
			return QCoreApplication::translate("WorkflowPresets",
				"Draw first: no automatic wires and no tools "
				"that pop up.");
		case Kind::Structured:
			return QCoreApplication::translate("WorkflowPresets",
				"Plants, locations and references first, "
				"checked while you draw. New projects follow "
				"IEC.");
		case Kind::PartsDriven: break;
	}
	return QCoreApplication::translate("WorkflowPresets",
		"Pick the part when you place a symbol; its contacts follow "
		"the device type.");
}

QStringList WorkflowPresets::keys()
{
	QStringList keys;
	for (const Row &row : rows) keys << QLatin1String(row.key);
	keys << split_key << drag_key << before_key;
	return keys;
}

/**
	@brief WorkflowPresets::use
	Give the settings the values of @p kind and leave all others alone
	@return false, with nothing changed, when the user's settings cannot
	be saved first
*/
bool WorkflowPresets::use(Kind kind)
{
	if (!keepMine()) return false;
	QSettings live;
	for (const Row &row : rows) {
		const QString key = QLatin1String(row.key);
		if (live.value(key, row.standard).toBool() != row.value(kind))
			live.setValue(key, row.value(kind));
	}
	setWires(kind, live);
	const Standard before =
			NewProjectDefaults::fromSettings(live).drawing_standard;
	const NewProjectDefaults then = projectOptions(kind, before);
	then.toSettings(live);
	if (then.drawing_standard != before)
		followStandard(live, then.drawing_standard == Standard::Iec);
	refreshHelpLines(live);
	return true;
}

/**
	@brief WorkflowPresets::mine
	@return the name of the workflow made of the user's own settings
*/
QString WorkflowPresets::mine()
{
	return QCoreApplication::translate("WorkflowPresets", "My settings");
}

bool WorkflowPresets::isMine(const QString &name)
{
	return !name.compare(mine(), Qt::CaseInsensitive)
		|| !name.compare(mine_file, Qt::CaseInsensitive);
}

bool WorkflowPresets::hasMine()
{
		//One that is damaged or holds some parts only is no way back:
		//another is made in its place
	return savedParts(mine()).contains(ConfigProfile::Part::Folders);
}

QString WorkflowPresets::folder()
{
	return QETApp::configDir() + QStringLiteral("/workflows");
}

/**
	@brief WorkflowPresets::saved
	@return the names of the user's workflows, in alphabetical order. A
	file copied in the folder from another computer is one too.
*/
QStringList WorkflowPresets::saved()
{
	QStringList names;
	const auto files = QDir(folder()).entryInfoList(
			{QStringLiteral("*.conf")}, QDir::Files,
			QDir::Name | QDir::IgnoreCase);
	for (const QFileInfo &info : files)
			//The filter takes .CONF too, which file() would not find
		if (info.suffix() == QLatin1String("conf")
			&& isValidName(info.completeBaseName())
			&& isUsable(info.filePath()))
			names << info.completeBaseName();
		//One of some parts only is no way back: see hasMine()
	const bool has_mine = names.contains(mine_file) && hasMine();
		//file() would take another file of that name for it
	names.removeIf([](const QString &name) { return isMine(name); });
	if (has_mine) names.prepend(mine());
	return names;
}

QString WorkflowPresets::file(const QString &name)
{
	return folder() + QLatin1Char('/') + (isMine(name) ? mine_file : name)
			+ QStringLiteral(".conf");
}

/**
	@brief WorkflowPresets::isValidName
	@return true when @p name can name a file on every system
*/
bool WorkflowPresets::isValidName(const QString &name)
{
	static const QRegularExpression refused(QStringLiteral(
			"[\\\\/:*?\"<>|\\x00-\\x1f]|^[. ]|[. ]$"
			"|^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\\.|$)"),
			QRegularExpression::CaseInsensitiveOption);
	return !name.isEmpty() && name.toUtf8().size() <= 200
			&& !name.contains(refused);
}

/**
	@brief WorkflowPresets::isReadyMade
	@return true when @p name is one that comes with QElectroTech
*/
bool WorkflowPresets::isReadyMade(const QString &name)
{
	const auto all = kinds();
	return std::any_of(all.cbegin(), all.cend(), [&name](Kind kind) {
		return !name.compare(WorkflowPresets::name(kind),
				     Qt::CaseInsensitive);
	});
}

/**
	@brief WorkflowPresets::savedParts
	@return the parts the workflow @p name holds, none if there is none
*/
QList<ConfigProfile::Part> WorkflowPresets::savedParts(const QString &name)
{
	if (!isValidName(name) || !isUsable(file(name))) return {};
	return ConfigProfile::partsOf(QSettings(file(name),
						QSettings::IniFormat));
}

/**
	@brief WorkflowPresets::save
	Save @p parts of the settings as the workflow @p name, in place of
	the one of that name if there is one
	@return false when the file cannot be written
*/
bool WorkflowPresets::save(const QString &name,
			   const QList<ConfigProfile::Part> &parts)
{
	if (!isValidName(name) || parts.isEmpty()
		|| (isMine(name) && parts.size()
				< ConfigProfile::choosableParts().size())
		|| !QDir().mkpath(folder())) return false;
		//QSettings would stay in error over a damaged file
	if (QFile::exists(file(name)) && !isUsable(file(name)))
		QFile::remove(file(name));
	QSettings target(file(name), QSettings::IniFormat);
	ConfigProfile::exportTo(QSettings(), target, parts);
	return target.status() == QSettings::NoError;
}

bool WorkflowPresets::remove(const QString &name)
{
	return isValidName(name) && QFile::remove(file(name));
}

/**
	@brief WorkflowPresets::needsRestart
	@return true when using the settings file @p path changes a setting
	that is only read when QElectroTech starts
*/
bool WorkflowPresets::needsRestart(const QString &path)
{
	const QSettings source(path, QSettings::IniFormat);
	const QStringList live_keys = keys();
	const QStringList differing = differences(source, QSettings());
	return std::any_of(differing.cbegin(), differing.cend(),
			   [&live_keys](const QString &key) {
			//These are read by the dialogs they belong to, and the
			//colors by QETApp::chooseWorkflow()
		return !live_keys.contains(key)
			&& !key.startsWith(QLatin1String("print/"))
			&& !key.startsWith(QLatin1String("export/"))
			&& !key.startsWith(QLatin1String("masterpropertieswidget/"))
			&& !key.startsWith(QLatin1String("link-element-widget/"))
			&& key != QLatin1String("color/customColors")
			&& ConfigProfile::partOf(key)
				!= ConfigProfile::Part::NewProject;
	});
}

/**
	@brief WorkflowPresets::canUse
	Save the user's settings if they are not yet
	@return true when use(@p path) will work, to know before closing
	anything
*/
bool WorkflowPresets::canUse(const QString &path)
{
		//keepMine() would save over it
	if (path == file(mine()) && !hasMine()) return false;
	return isUsable(path) && keepMine();
}

/**
	@brief WorkflowPresets::use
	Load the settings file @p path, a workflow of the user
	@return false, with nothing changed, when it cannot be read or the
	user's settings cannot be saved first
*/
bool WorkflowPresets::use(const QString &path)
{
	if (!canUse(path)) return false;
	const QSettings source(path, QSettings::IniFormat);
	QSettings live;
	ConfigProfile::importFrom(source, live);
	refreshHelpLines(live);
	return true;
}
