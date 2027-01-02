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

#include "qetsettings.h"
#include <QSettings>
#include <QVariant>
#include <QByteArray>
#include <optional>

namespace QetSettings
{
	/**
	* @brief setHdpiScaleFactorRoundingPolicy
	* Write the value of HdpiScaleFactorRoundingPolicy in
	* QElectroTech settings
	* the value is in form of a string.
	* @a policy can be : Round, Ceil, Floor, RoundPreferFloor, PassThrough
	* In case of wrong policy, PassThrough is use as default value.
	* The value is stored with key : hdpi_scale_factor_rounding_policy
	* @sa Qt::HighDpiScaleFactorRoundingPolicy
	* @param policy
	*/
	void setHdpiScaleFactorRoundingPolicy(const QString &policy_str)
	{
		auto policy = QString("PassThrough");
		if (policy_str == QLatin1String("Round")) {
			policy = "Round";
		} else if (policy_str == QLatin1String("Ceil")) {
			policy = "Ceil";
		} else if (policy_str == QLatin1String("Floor")) {
			policy = "Floor";
		} else if (policy_str == QLatin1String("RoundPreferFloor")) {
			policy = "RoundPreferFloor";
		}
		QSettings settings;
		settings.setValue("hdpi_scale_factor_rounding_policy", policy);
	}

	/**
	* @brief setHdpiScaleFactorRoundingPolicy
	* Overload function
	* @sa void setHdpiScaleFactorRoundingPolicy(const QString &policy_str)
	* @param policy
	*/
	void setHdpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy policy)
	{
		QString policy_str;
		switch (policy) {
			case Qt::HighDpiScaleFactorRoundingPolicy::Round:
				policy_str = "Round";
				break;
			case Qt::HighDpiScaleFactorRoundingPolicy::Ceil:
				policy_str = "Ceil";
				break;
			case Qt::HighDpiScaleFactorRoundingPolicy::Floor:
				policy_str = "Floor";
				break;
			case Qt::HighDpiScaleFactorRoundingPolicy::RoundPreferFloor:
				policy_str = "RoundPreferFloor";
				break;
			default:
				policy_str = "PassThrough";
				break;
		}

		QSettings settings;
		settings.setValue("hdpi_scale_factor_rounding_policy", policy_str);
	}

	/**
	* @brief hdpiScaleFactorRoundingPolicy
	* @param default_policy
	* @return the hdpiScaleFactorRoundingPolicy value stored in current settings.
	* @sa setHdpiScaleFactorRoundingPolicy
	*/
	Qt::HighDpiScaleFactorRoundingPolicy hdpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy default_policy)
	{
		QSettings settings;
		auto value_ = settings.value("hdpi_scale_factor_rounding_policy");

		if (value_ == QLatin1String("Round")) {
			return Qt::HighDpiScaleFactorRoundingPolicy::Round;
		} else if (value_ == QLatin1String("Ceil")) {
			return Qt::HighDpiScaleFactorRoundingPolicy::Ceil;
		} else if (value_ == QLatin1String("Floor")) {
			return Qt::HighDpiScaleFactorRoundingPolicy::Floor;
		} else if (value_ == QLatin1String("RoundPreferFloor")) {
			return Qt::HighDpiScaleFactorRoundingPolicy::RoundPreferFloor;
		} else if (value_ == QLatin1String("PassThrough")) {
			return Qt::HighDpiScaleFactorRoundingPolicy::PassThrough;
		} else {
			return default_policy;
		}
	}

	/**
	* @brief scriptingForcedByEnvironment
	* @return true if QET_ENABLE_SCRIPTING is set to 1 in the environment.
	*
	* The way to turn scripting on where there is nobody to tick a box:
	* a headless run, a CI job, a build server. Those have no settings
	* file worth writing to -- and on a machine whose HOME is created
	* fresh for the run, writing one would not survive anyway.
	*/
	bool scriptingForcedByEnvironment()
	{
		return qgetenv("QET_ENABLE_SCRIPTING") == QByteArray("1");
	}

	/**
	* @brief scriptingEnabled
	* @return whether QElectroTech may run a JavaScript script.
	*
	* Off unless the user turned it on. A script reaches the whole project
	* and the filesystem through the export calls, so it is capability the
	* great majority of users never asked for; leaving it on by default
	* would hand it to them anyway. @sa setScriptingEnabled
	*
	* The environment override wins over the stored value, and is checked
	* first so that a machine with no settings at all still answers.
	*/
	bool scriptingEnabled()
	{
		if (scriptingForcedByEnvironment()) {
			return true;
		}
		QSettings settings;
		return settings.value("scripting/enabled", false).toBool();
	}

	/**
	* @brief setScriptingEnabled
	* Store whether scripting is allowed. @sa scriptingEnabled
	* @param enabled
	*/
	void setScriptingEnabled(bool enabled)
	{
		QSettings settings;
		settings.setValue("scripting/enabled", enabled);
	}

	/**
	* @brief qetdbEnabled
	* @return whether Save As offers a project as one SQLite file, .qetdb
	* (QET-SQL-FORMAT S4a). Off unless the user turned it on, while the
	* format is experimental. Opening a .qetdb does not need it.
	* @sa setQetdbEnabled
	*/
	bool qetdbEnabled()
	{
		QSettings settings;
		return settings.value("qetdb/enabled", false).toBool();
	}

	/**
	* @brief setQetdbEnabled
	* Store whether Save As offers .qetdb. @sa qetdbEnabled
	* @param enabled
	*/
	void setQetdbEnabled(bool enabled)
	{
		QSettings settings;
		settings.setValue("qetdb/enabled", enabled);
	}

	/**
	* @brief defaultProjectFormat
	* @return the file type the user chose for Save As to start on for a
	* project that has no file yet: "qetz" (the default), "qet" or
	* "qetdb". A stored value that is none of the three reads as "qetz".
	* The stored choice is kept as it is even while .qetdb is not
	* offered; use saveAsStartFormat() for what the dialog starts on.
	* @sa setDefaultProjectFormat, saveAsStartFormat
	*/
	QString defaultProjectFormat()
	{
		QSettings settings;
		const QString format = settings.value(
			"projects/default_format", "qetz").toString();
		return format == "qet" || format == "qetdb" ? format : "qetz";
	}

	/**
	* @brief saveAsStartFormat
	* @return the file type the Save As dialog starts on for a project
	* that has no file yet: defaultProjectFormat(), except that "qetdb"
	* becomes "qetz" while .qetdb is not offered (qetdbEnabled()).
	* @sa defaultProjectFormat
	*/
	QString saveAsStartFormat()
	{
		const QString format = defaultProjectFormat();
		return format == "qetdb" && !qetdbEnabled() ? QStringLiteral("qetz")
							    : format;
	}

	/**
	* @brief setDefaultProjectFormat
	* Store the file type Save As starts on for a new project.
	* @sa defaultProjectFormat
	* @param format "qetdb", "qetz" or "qet"; anything else is stored as "qetz"
	*/
	void setDefaultProjectFormat(const QString &format)
	{
		QSettings settings;
		settings.setValue(
			"projects/default_format",
			format == "qet" || format == "qetdb" ? format : "qetz");
	}

	/**
	* @brief workingCopyRecovery
	* @return whether the next start offers, with the recovery files, the
	* working copy of a project that was open when QElectroTech did not
	* close normally: the project as it was after its last edit
	* (QET-SQL-FORMAT S3z3). Off unless the user turned it on, while the
	* .qetdb format is experimental. @sa setWorkingCopyRecovery
	*/
	bool workingCopyRecovery()
	{
		QSettings settings;
		return settings.value("workingcopy/recovery", false).toBool();
	}

	/**
	* @brief setWorkingCopyRecovery
	* Store whether working copies are offered at the next start.
	* @sa workingCopyRecovery
	* @param enabled
	*/
	void setWorkingCopyRecovery(bool enabled)
	{
		QSettings settings;
		settings.setValue("workingcopy/recovery", enabled);
	}

	/**
	* @brief liveAssistantEnabled
	* @return whether an AI assistant may connect to this QElectroTech and
	* act on the open project while the user watches (live mode, see
	* LiveServer). Off unless the user turned it on, and even then every
	* start asks before anything can connect. No environment override:
	* this is a choice made by the person in front of the window.
	*/
	bool liveAssistantEnabled()
	{
		QSettings settings;
		return settings.value("scripting/live_assistant", false).toBool();
	}

	void setLiveAssistantEnabled(bool enabled)
	{
		QSettings settings;
		settings.setValue("scripting/live_assistant", enabled);
			//Turned off and on again: the start warning comes back, so
			//"don't ask again" never outlives the choice it was made for
		if (!enabled) settings.remove("scripting/live_skip_warning");
	}

	/**
	* @brief liveSkipStartWarning
	* @return true when the user ticked "don't ask again" in live mode's
	* start warning: live mode then opens at every start without asking,
	* until it is switched off in the settings. False unless they did.
	*/
	bool liveSkipStartWarning()
	{
		QSettings settings;
		return settings.value("scripting/live_skip_warning", false).toBool();
	}

	void setLiveSkipStartWarning(bool skip)
	{
		QSettings settings;
		settings.setValue("scripting/live_skip_warning", skip);
	}

	/**
	* @brief liveAskFirst
	* @return whether live mode shows each script the assistant wrote and
	* asks before running it. On unless the user chose "always".
	*/
	bool liveAskFirst()
	{
		QSettings settings;
		return settings.value("scripting/live_ask_first", true).toBool();
	}

	void setLiveAskFirst(bool ask)
	{
		QSettings settings;
		settings.setValue("scripting/live_ask_first", ask);
	}

	/**
	* @brief duplicateLabelsByDesignation
	* @return whether symbols with one label in one place are one device
	* when looking for duplicates, clashing only on different part numbers
	* (DuplicateLabels::ComponentRule::SameDesignation). Off by default,
	* so existing users see the same results until they tick the box.
	* @sa setDuplicateLabelsByDesignation
	*/
	bool duplicateLabelsByDesignation()
	{
		QSettings settings;
		return settings.value("duplicate_labels/by_designation", false)
			.toBool();
	}

	void setDuplicateLabelsByDesignation(bool by_designation)
	{
		QSettings settings;
		settings.setValue("duplicate_labels/by_designation", by_designation);
	}

	/**
	* @brief duplicateLabelsCaseSensitive
	* @return whether K1 and k1 are different labels when looking for
	* duplicates. Off by default: schemes rarely tell two devices apart by
	* letter case alone.
	* @sa setDuplicateLabelsCaseSensitive
	*/
	bool duplicateLabelsCaseSensitive()
	{
		QSettings settings;
		return settings.value("duplicate_labels/case_sensitive", false).toBool();
	}

	void setDuplicateLabelsCaseSensitive(bool sensitive)
	{
		QSettings settings;
		settings.setValue("duplicate_labels/case_sensitive", sensitive);
	}

	bool askLabelsPlacingMacro()
	{
		QSettings settings;
		return settings.value("diagrameditor/ask_labels_placing_macro", false).toBool();
	}

	void setAskLabelsPlacingMacro(bool ask)
	{
		QSettings settings;
		settings.setValue("diagrameditor/ask_labels_placing_macro", ask);
	}

	bool askLabelAndPartForRow()
	{
		QSettings settings;
		return settings.value("diagrameditor/ask_label_and_part_for_row", false).toBool();
	}

	void setAskLabelAndPartForRow(bool ask)
	{
		QSettings settings;
		settings.setValue("diagrameditor/ask_label_and_part_for_row", ask);
	}

	bool refuseReservedSigns()
	{
		QSettings settings;
		return settings.value("diagrameditor/refuse_reserved_signs", false).toBool();
	}

	void setRefuseReservedSigns(bool refuse)
	{
		QSettings settings;
		settings.setValue("diagrameditor/refuse_reserved_signs", refuse);
	}

	bool renumberWiresBelowFirst()
	{
		QSettings settings;
		return settings.value("diagrameditor/wires_below_first_number", false).toBool();
	}

	void setRenumberWiresBelowFirst(bool renumber)
	{
		QSettings settings;
		settings.setValue("diagrameditor/wires_below_first_number", renumber);
	}

	bool symbolTurnsToWire()
	{
		QSettings settings;
		return settings.value("diagrameditor/symbol_turns_to_wire", false).toBool();
	}

	void setSymbolTurnsToWire(bool turn)
	{
		QSettings settings;
		settings.setValue("diagrameditor/symbol_turns_to_wire", turn);
	}

	bool drawnWireCutBySymbols()
	{
		QSettings settings;
		return settings.value("diagrameditor/drawn_wire_cut_by_symbols", false).toBool();
	}

	void setDrawnWireCutBySymbols(bool cut)
	{
		QSettings settings;
		settings.setValue("diagrameditor/drawn_wire_cut_by_symbols", cut);
	}

	bool stripTerminalsMovedByHand()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_terminals_moved_by_hand", false).toBool();
	}

	void setStripTerminalsMovedByHand(bool move)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_terminals_moved_by_hand", move);
	}

	bool stripTerminalsGivenPart()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_terminals_given_part", false).toBool();
	}

	void setStripTerminalsGivenPart(bool give)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_terminals_given_part", give);
	}

	bool stripListFiltered()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_list_filtered", false).toBool();
	}

	void setStripListFiltered(bool filter)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_list_filtered", filter);
	}

	bool stripPlanKeptOnSheet()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_plan_kept_on_sheet", false).toBool();
	}

	void setStripPlanKeptOnSheet(bool keep)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_plan_kept_on_sheet", keep);
	}

	bool stripPlanSplitToSheet()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_plan_split_to_sheet", false).toBool();
	}

	void setStripPlanSplitToSheet(bool split)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_plan_split_to_sheet", split);
	}

	bool stripCableDetailsShown()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_cable_details_shown", false).toBool();
	}

	void setStripCableDetailsShown(bool show)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_cable_details_shown", show);
	}

	bool stripPlanSplitByHeight()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_plan_split_by_height", false).toBool();
	}

	void setStripPlanSplitByHeight(bool split)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_plan_split_by_height", split);
	}

	bool stripPlanOwnSheet()
	{
		QSettings settings;
		return settings.value("diagrameditor/strip_plan_own_sheet", false).toBool();
	}

	void setStripPlanOwnSheet(bool own)
	{
		QSettings settings;
		settings.setValue("diagrameditor/strip_plan_own_sheet", own);
	}

	bool renumberDevicesByLabel()
	{
		QSettings settings;
		return settings.value("diagrameditor/renumber_devices_by_label", false).toBool();
	}

	void setRenumberDevicesByLabel(bool renumber)
	{
		QSettings settings;
		settings.setValue("diagrameditor/renumber_devices_by_label", renumber);
	}

	bool askLabelInUse()
	{
		QSettings settings;
		return settings.value("diagrameditor/ask_label_in_use", false).toBool();
	}

	void setAskLabelInUse(bool ask)
	{
		QSettings settings;
		settings.setValue("diagrameditor/ask_label_in_use", ask);
	}

	bool askUnknownPart()
	{
		QSettings settings;
		return settings.value("diagrameditor/ask_unknown_part", false).toBool();
	}

	void setAskUnknownPart(bool ask)
	{
		QSettings settings;
		settings.setValue("diagrameditor/ask_unknown_part", ask);
	}

	bool terminalsPlacedWithSides()
	{
		QSettings settings;
		return settings.value("diagrameditor/terminals_placed_with_sides", false).toBool();
	}

	void setTerminalsPlacedWithSides(bool sides)
	{
		QSettings settings;
		settings.setValue("diagrameditor/terminals_placed_with_sides", sides);
	}

	bool terminalsWithoutPinInReports()
	{
		QSettings settings;
		return settings.value("reports/terminals_without_pin", false).toBool();
	}

	void setTerminalsWithoutPinInReports(bool without)
	{
		QSettings settings;
		settings.setValue("reports/terminals_without_pin", without);
	}

	bool terminalsJoinStripOfLabel()
	{
		QSettings settings;
		return settings.value("diagrameditor/terminals_join_strip_of_label", false).toBool();
	}

	void setTerminalsJoinStripOfLabel(bool join)
	{
		QSettings settings;
		settings.setValue("diagrameditor/terminals_join_strip_of_label", join);
	}

	bool copiesGetNextIds()
	{
		QSettings settings;
		return settings.value("diagramcommands/copies_get_next_ids", false).toBool();
	}

	void setCopiesGetNextIds(bool next)
	{
		QSettings settings;
		settings.setValue("diagramcommands/copies_get_next_ids", next);
	}

	bool terminalLabelNamesStrip()
	{
		QSettings settings;
		return settings.value("diagrameditor/terminal_label_names_strip", false).toBool();
	}

	void setTerminalLabelNamesStrip(bool names)
	{
		QSettings settings;
		settings.setValue("diagrameditor/terminal_label_names_strip", names);
	}

	SplitWireNumbers splitWireNumbers()
	{
		QSettings settings;
		const QString value = settings.value(
			"diagrameditor/split_wire_numbers").toString();
		if (value == QLatin1String("ask"))
			return SplitWireNumbers::Ask;
		if (value == QLatin1String("first"))
			return SplitWireNumbers::FirstKeeps;
		if (value == QLatin1String("second"))
			return SplitWireNumbers::SecondKeeps;
		if (value == QLatin1String("both"))
			return SplitWireNumbers::BothNew;
		return SplitWireNumbers::Keep;
	}

	void setSplitWireNumbers(SplitWireNumbers numbers)
	{
		QString value = QStringLiteral("keep");
		switch (numbers) {
			case SplitWireNumbers::Keep:
				break;
			case SplitWireNumbers::Ask:
				value = QStringLiteral("ask");
				break;
			case SplitWireNumbers::FirstKeeps:
				value = QStringLiteral("first");
				break;
			case SplitWireNumbers::SecondKeeps:
				value = QStringLiteral("second");
				break;
			case SplitWireNumbers::BothNew:
				value = QStringLiteral("both");
				break;
		}
		QSettings settings;
		settings.setValue("diagrameditor/split_wire_numbers", value);
	}

	namespace {
		/**
		* @brief lastDirKey
		* @param which
		* @return the settings key holding the folder the last file of
		* @p which was picked from
		*/
		QString lastDirKey(QetSettings::FileDialog which)
		{
			switch (which) {
				case QetSettings::FileDialog::Picture:
					return "filedialogs/last_picture_dir";
				case QetSettings::FileDialog::Pdf:
					return "filedialogs/last_pdf_dir";
				case QetSettings::FileDialog::File:
					break;
			}
			return "filedialogs/last_file_dir";
		}
	}

	/**
	* @brief rememberLastDir
	* @return whether a dialog that asks for a file or a folder starts in
	* the folder the last one was picked from instead of the pictures or
	* the documents folder (@sa setRememberLastDir), off unless the user
	* turned it on
	*/
	bool rememberLastDir()
	{
		QSettings settings;
		return settings.value("filedialogs/remember_last_dir", false).toBool();
	}

	/**
	* @brief setRememberLastDir
	* Store whether a dialog that asks for a file or a folder starts in
	* the folder the last one was picked from. Turning it off forgets the
	* folders, so that nothing of the user's disk stays in the settings.
	* @sa rememberLastDir
	* @param remember
	*/
	void setRememberLastDir(bool remember)
	{
		QSettings settings;
		settings.setValue("filedialogs/remember_last_dir", remember);
		if (!remember) {
			settings.remove("filedialogs/last_picture_dir");
			settings.remove("filedialogs/last_pdf_dir");
			settings.remove("filedialogs/last_file_dir");
		}
	}

	/**
	* @brief lastDir
	* @param which
	* @return the folder the last file of @p which was picked from, empty
	* when none was picked yet or the setting is off (@sa setLastDir)
	*/
	QString lastDir(FileDialog which)
	{
		if (!rememberLastDir()) return QString();
		QSettings settings;
		return settings.value(lastDirKey(which), QString()).toString();
	}

	/**
	* @brief setLastDir
	* Store the folder the last file of @p which was picked from.
	* Nothing is stored while the setting is off.
	* @sa lastDir
	* @param which
	* @param dir
	*/
	void setLastDir(FileDialog which, const QString &dir)
	{
		if (!rememberLastDir()) return;
		QSettings settings;
		settings.setValue(lastDirKey(which), dir);
	}
	bool askLabelAndPartPlacingSymbol()
	{
		QSettings settings;
		return settings.value("diagrameditor/ask_label_and_part_placing_symbol", false).toBool();
	}

	void setAskLabelAndPartPlacingSymbol(bool ask)
	{
		QSettings settings;
		settings.setValue("diagrameditor/ask_label_and_part_placing_symbol", ask);
	}

		//Read once: asked for every position turned into a cell, twice at
		//each step of sorting linked symbols, and making a QSettings looks
		//at the settings file on disk each time
	static std::optional<bool> cell_from_drawn_headers;

	bool cellFromDrawnHeaders()
	{
		if (!cell_from_drawn_headers)
			cell_from_drawn_headers =
					QSettings().value("diagrameditor/cell_from_drawn_headers", false).toBool();
		return *cell_from_drawn_headers;
	}

	void setCellFromDrawnHeaders(bool drawn)
	{
		cell_from_drawn_headers = drawn;
		QSettings().setValue("diagrameditor/cell_from_drawn_headers", drawn);
	}

	/**
	* @brief stripWiresShown
	* @return whether a terminal strip draws the wires which end at it
	* (@sa setStripWiresShown), off unless the user turned it on
	*/
	bool stripWiresShown()
	{
		QSettings settings;
		return settings.value("terminalstrip/wires_shown", false).toBool();
	}

	/**
	* @brief setStripWiresShown
	* Store whether a terminal strip draws the wires which end at it.
	* @sa stripWiresShown
	* @param shown
	*/
	void setStripWiresShown(bool shown)
	{
		QSettings settings;
		settings.setValue("terminalstrip/wires_shown", shown);
	}

	bool stripCableCoreTargetsShown()
	{
		return QSettings().value("terminalstrip/cable_core_targets_shown", false)
			.toBool();
	}

	void setStripCableCoreTargetsShown(bool shown)
	{
		QSettings().setValue("terminalstrip/cable_core_targets_shown", shown);
	}

	/**
	* @brief stripReferencesOnOneLine
	* @return whether the cross-references written on the terminals of a
	* plan are shrunk until the longest of them fits on one line, instead of
	* being broken over several which the terminal cuts off. Off by
	* default: the plans drawn before it look the same.
	*/
	bool stripReferencesOnOneLine()
	{
		return QSettings().value("terminalstrip/references_on_one_line", false)
			.toBool();
	}

	void setStripReferencesOnOneLine(bool one_line)
	{
		QSettings().setValue("terminalstrip/references_on_one_line", one_line);
	}

	/**
	* @brief stripHeaderFitsItsBox
	* @return whether the installation, location and name written in the
	* header of a plan are shrunk until they fit in its box, instead of
	* a long word being cut off at both sides. Off by default: the plans
	* drawn before it look the same.
	*/
	bool stripHeaderFitsItsBox()
	{
		return QSettings().value("terminalstrip/header_fits_its_box", false)
			.toBool();
	}

	void setStripHeaderFitsItsBox(bool fits)
	{
		QSettings().setValue("terminalstrip/header_fits_its_box", fits);
	}

	/**
	* @brief stripWireClampingPointsShown
	* @return whether the wires a terminal strip draws above itself
	* (stripWiresShown()) stand each at the clamping point of the terminal
	* block it lands on, numbered "3: B3:1", instead of spread evenly over
	* the terminal (issue #2136). Off by default: the plans drawn before
	* it look the same.
	*/
	bool stripWireClampingPointsShown()
	{
		return QSettings().value("terminalstrip/wire_clamping_points_shown", false)
			.toBool();
	}

	void setStripWireClampingPointsShown(bool shown)
	{
		QSettings().setValue("terminalstrip/wire_clamping_points_shown", shown);
	}

	/**
	* @brief stripWirePlacesShown
	* @return whether the wires a terminal strip draws above itself
	* (stripWiresShown()) say where they are drawn, "B3:1 (12-C4)", on a
	* terminal block drawn by several joined symbols (issue #2136). Off by
	* default: the plans drawn before it look the same.
	*/
	bool stripWirePlacesShown()
	{
		return QSettings().value("terminalstrip/wire_places_shown", false)
			.toBool();
	}

	void setStripWirePlacesShown(bool shown)
	{
		QSettings().setValue("terminalstrip/wire_places_shown", shown);
	}

	/**
	* @brief cableCoresByRole
	* @return whether drawing a cable gives each wire the core of its
	* colour or role (#2043). Off by default: the cores are given in the
	* order the cable lists them, as before.
	* @sa setCableCoresByRole
	*/
	bool cableCoresByRole()
	{
		return QSettings().value("cable/cores_by_role", false).toBool();
	}

	void setCableCoresByRole(bool by_role)
	{
		QSettings().setValue("cable/cores_by_role", by_role);
	}

	bool cableCoresClearOfTexts()
	{
		return QSettings().value("cable/cores_clear_of_texts", false).toBool();
	}

	void setCableCoresClearOfTexts(bool clear)
	{
		QSettings().setValue("cable/cores_clear_of_texts", clear);
	}

	/**
	* @brief stripSortedByLabel
	* @return whether a terminal strip is sorted by the label of its
	* terminals rather than by the plan order (@sa setStripSortedByLabel),
	* off unless the user turned it on
	*/
	bool stripSortedByLabel()
	{
		QSettings settings;
		return settings.value("terminalstrip/sort_by_label", false).toBool();
	}

	/**
	* @brief setStripSortedByLabel
	* Store whether a terminal strip is sorted by the label of its
	* terminals rather than by the plan order.
	* @sa stripSortedByLabel
	* @param by_label
	*/
	void setStripSortedByLabel(bool by_label)
	{
		QSettings settings;
		settings.setValue("terminalstrip/sort_by_label", by_label);
	}

	/**
	* @brief terminalListSortByPlan
	* @return whether a terminal list is ordered the way the plan is
	* drawn within each terminal strip rather than by label -- what the
	* checkbox of the dialog which makes or edits such a list was left
	* at (@sa setTerminalListSortByPlan), off unless the user turned
	* it on
	*/
	bool terminalListSortByPlan()
	{
		QSettings settings;
		return settings.value("terminallist/sort_by_plan", false).toBool();
	}

	/**
	* @brief setTerminalListSortByPlan
	* Store what the checkbox of the dialog which makes or edits a
	* terminal list was left at, so that the next list starts the way
	* the last one was made.
	* @sa terminalListSortByPlan
	* @param by_plan
	*/
	void setTerminalListSortByPlan(bool by_plan)
	{
		QSettings settings;
		settings.setValue("terminallist/sort_by_plan", by_plan);
	}

	/**
	* @brief duplicateLabelsSignalsByPlant
	* @return whether the duplicate check takes a wire number to be unique
	* per plant (=) of the wire's folio rather than in the whole project
	* (DuplicateLabels::SignalScope::Plant), as in projects numbered per
	* installation. Off by default: one number, one potential, project-wide.
	* @sa setDuplicateLabelsSignalsByPlant
	*/
	bool duplicateLabelsSignalsByPlant()
	{
		QSettings settings;
		return settings.value("duplicate_labels/signals_by_plant", false).toBool();
	}

	void setDuplicateLabelsSignalsByPlant(bool by_plant)
	{
		QSettings settings;
		settings.setValue("duplicate_labels/signals_by_plant", by_plant);
	}

	/**
	* @brief unwiredSymbolsSkipWirelessFolios
	* @return whether the Check panel's symbols with no wire leaves out
	* the folios that have no wire at all: panel layouts, terminal plans,
	* cover sheets. On by default.
	*/
	bool unwiredSymbolsSkipWirelessFolios()
	{
		QSettings settings;
		return settings.value("check_panel/unwired_skip_wireless_folios", true).toBool();
	}

	void setUnwiredSymbolsSkipWirelessFolios(bool skip)
	{
		QSettings settings;
		settings.setValue("check_panel/unwired_skip_wireless_folios", skip);
	}

	/**
	* @brief unwiredSymbolsSkipStripTerminals
	* @return whether the Check panel's symbols with no wire leaves out
	* strip terminals, since a spare terminal has no wire. On by default.
	*/
	bool unwiredSymbolsSkipStripTerminals()
	{
		QSettings settings;
		return settings.value("check_panel/unwired_skip_strip_terminals", true).toBool();
	}

	void setUnwiredSymbolsSkipStripTerminals(bool skip)
	{
		QSettings settings;
		settings.setValue("check_panel/unwired_skip_strip_terminals", skip);
	}

	/**
	* @brief unwiredSymbolsSkipContacts
	* @return whether the Check panel's symbols with no wire leaves out
	* auxiliary contacts, which may be spares shown for the cross
	* reference. Off by default.
	*/
	bool unwiredSymbolsSkipContacts()
	{
		QSettings settings;
		return settings.value("check_panel/unwired_skip_contacts", false).toBool();
	}

	void setUnwiredSymbolsSkipContacts(bool skip)
	{
		QSettings settings;
		settings.setValue("check_panel/unwired_skip_contacts", skip);
	}

	/**
	* @brief partNumberSkipContacts
	* @return whether the Check panel's symbols with no part number leaves
	* out the contacts linked to their device, whose part numbers are then
	* all kept on the coil or main function. Off by default: a contact
	* block may be ordered on its own.
	*/
	bool partNumberSkipContacts()
	{
		QSettings settings;
		return settings.value("check_panel/part_number_skip_contacts", false).toBool();
	}

	void setPartNumberSkipContacts(bool skip)
	{
		QSettings settings;
		settings.setValue("check_panel/part_number_skip_contacts", skip);
	}

	/**
	* @brief partNumberOrArticle
	* @return whether the Check panel takes a symbol with an article number
	* and no order number as one with a part number. Off by default: the
	* parts list counts by the order number.
	*/
	bool partNumberOrArticle()
	{
		QSettings settings;
		return settings.value("check_panel/part_number_or_article", false).toBool();
	}

	void setPartNumberOrArticle(bool either)
	{
		QSettings settings;
		settings.setValue("check_panel/part_number_or_article", either);
	}

	/**
	* @brief checkWhileDrawing
	* @return whether the quick checks of the Check panel run a moment
	* after each edit, the status bar then telling what the edit brought
	* in (LiveCheck). Off by default.
	* @sa setCheckWhileDrawing
	*/
	bool checkWhileDrawing()
	{
		QSettings settings;
		return settings.value("check_panel/while_drawing", false).toBool();
	}

	void setCheckWhileDrawing(bool check)
	{
		QSettings settings;
		settings.setValue("check_panel/while_drawing", check);
	}

	bool checkPartsFitDeviceTypes()
	{
		QSettings settings;
		return settings.value("check_panel/parts_fit_device_types", false).toBool();
	}

	void setCheckPartsFitDeviceTypes(bool check)
	{
		QSettings settings;
		settings.setValue("check_panel/parts_fit_device_types", check);
	}

	bool checkFolioNumbers()
	{
		QSettings settings;
		return settings.value("check_panel/folio_numbers", false).toBool();
	}

	void setCheckFolioNumbers(bool check)
	{
		QSettings settings;
		settings.setValue("check_panel/folio_numbers", check);
	}

	bool listUnfinishedWhileDrawing()
	{
		QSettings settings;
		return settings.value("check_panel/list_unfinished", false).toBool();
	}

	void setListUnfinishedWhileDrawing(bool list)
	{
		QSettings settings;
		settings.setValue("check_panel/list_unfinished", list);
	}

	/**
	* @brief newFolioTakesPreviousGroup
	* @return whether a new folio starts with the group and sub-group of the
	* folio it comes after (QETProject::addNewDiagram()), so a run of folios
	* of one group is drawn without typing the group on each. Off by
	* default: a new folio then has none, as before.
	* @sa setNewFolioTakesPreviousGroup
	*/
	bool newFolioTakesPreviousGroup()
	{
		QSettings settings;
		return settings.value("diagrameditor/new_folio_takes_previous_group", false).toBool();
	}

	void setNewFolioTakesPreviousGroup(bool takes)
	{
		QSettings settings;
		settings.setValue("diagrameditor/new_folio_takes_previous_group", takes);
	}

	/**
	* @brief foliosListedByGroup
	* @return whether the Projects panel lists a project's folios as a tree,
	* under their group and then their sub-group (GenericPanel::
	* folioGroupPaths(), #1878 C9). Off by default: the folios are then
	* listed flat, as before.
	* @sa setFoliosListedByGroup
	*/
	bool foliosListedByGroup()
	{
		QSettings settings;
		return settings.value("diagrameditor/folios_listed_by_group", false).toBool();
	}

	void setFoliosListedByGroup(bool listed)
	{
		QSettings settings;
		settings.setValue("diagrameditor/folios_listed_by_group", listed);
	}

	/**
	* @brief houseStyle
	* @return this installation's drawing conventions, in the user's own
	* words -- empty when nobody has set any.
	*/
	QString houseStyle()
	{
		QSettings settings;
		return settings.value("assistant/house_style", QString()).toString();
	}

	void setHouseStyle(const QString &text)
	{
		QSettings settings;
		settings.setValue("assistant/house_style", text);
	}

	/**
	* @brief setSheetBackground
	* Store the sheet background last picked in the diagram editor, so the
	* next start opens on it for every project, old or new. @sa sheetBackground
	* @param background
	*/
	void setSheetBackground(const SheetBackground &background)
	{
		QSettings settings;
		//HexRgb, not HexArgb, on purpose: Diagram::background_color is
		//temporarily given an alpha of 0 by the SVG export to make the
		//background transparent, and that transient value must never end
		//up here as a stored transparent sheet.
		settings.setValue(QStringLiteral("diagrameditor/sheet_background_color"),
				  background.color.name(QColor::HexRgb));
		settings.setValue(QStringLiteral("diagrameditor/sheet_background_custom"),
				  background.custom);
		settings.setValue(QStringLiteral("diagrameditor/sheet_colored_ink"),
				  background.colored_ink);
	}

	/**
	* @brief sheetBackground
	* @return the sheet background stored by setSheetBackground(), or the
	* built-in default (white, following the system) when there is none.
	* @sa setSheetBackground
	*/
	SheetBackground sheetBackground()
	{
		QSettings settings;
		SheetBackground background;
		background.custom = settings.value(
				QStringLiteral("diagrameditor/sheet_background_custom"),
				false).toBool();
		const QColor stored(settings.value(
				QStringLiteral("diagrameditor/sheet_background_color"),
				QStringLiteral("#ffffff")).toString());
		background.color = stored.isValid() ? stored : QColor(Qt::white);
		background.colored_ink = background.custom && settings.value(
				QStringLiteral("diagrameditor/sheet_colored_ink"),
				false).toBool();
		return background;
	}

	/**
	* @brief sheetBackgroundRecentColors
	* @return the "recently used" sheet background colours, most recent
	* first. Empty until the user has picked a non-preset colour.
	* @sa setSheetBackgroundRecentColors
	*/
	QStringList sheetBackgroundRecentColors()
	{
		QSettings settings;
		return settings.value(QStringLiteral("diagrameditor/sheet_background_recent")).toStringList();
	}

	/**
	* @brief setSheetBackgroundRecentColors
	* Store the "recently used" sheet background colours, most recent first.
	* @sa sheetBackgroundRecentColors
	* @param colors
	*/
	void setSheetBackgroundRecentColors(const QStringList &colors)
	{
		QSettings settings;
		settings.setValue(QStringLiteral("diagrameditor/sheet_background_recent"), colors);
	}
}
