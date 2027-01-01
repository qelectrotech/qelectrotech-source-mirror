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
#include <bordercelllabels.h>
#include "generalconfigurationpage.h"

#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <connectionsymbols.h>
#include <cutpaste.h>
#include <scripting/liveserver.h>
#include <scripting/assistantinfo.h>

#include <qetapp.h>
#include <editor/ui/lengthspinbox.h>
#include <diagramview.h>
#include <ui/dockfold.h>
#include <ui/dockfit.h>
#include <qetdiagrameditor.h>
#include <qeticons.h>
#include "ui_generalconfigurationpage.h"
#include <materiallist/materiallist.h>
#include <materiallist/materialselectiondialog.h>
#include <cablelist/cabletypelist.h>
#include <utils/qetsettings.h>
#include <utils/qetutils.h>
#include <utils/previousversions.h>
#include <qetmessagebox.h>
#include <qetgraphicsitem/qgraphicsitemutility.h>
#include <foliogrid.h>
#include <autoconnect.h>
#include "panel/panelfootprint.h"
#include "panel/panelsnap.h"
#include <textgrid.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminalelement.h>
#include <elementtextpattern.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <wiringrules.h>
#include <QStandardItemModel>
#include <ui/wiringruleswarning.h>
#include <editor/terminalnamecheck.h>
#include <ElementsCollection/qetlabelsfile.h>
#include <drawinglayers/drawinglayers.h>
#include <ui/layersdialog.h>
#include <ui/prefixconfigurationdialog.h>
#ifdef BUILD_WITHOUT_KF
#	include <ui/nokde/kcolorbutton.h>
#else
#	include <KColorButton>
#endif
#include <editor/elementscene.h>
#include <devicetype/devicetypeplacement.h>
#include <diagramevent/diagrameventaddpaste.h>
#include <ElementsCollection/elementslocation.h>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryFile>
#include <QToolButton>
#include <QTreeWidget>

#include <utility>

#include <diagram.h>
#include <qetproject.h>
#include <qetgraphicsitem/terminal.h>

namespace {
	/**
		@brief What one of those font buttons says: the family, the size
		and the style, the way it would read on the sheet.
		@param font the font that text is written with
		@return e.g. "Liberation Sans 8,1 (Regular)"
	*/
	QString fontButtonLabel(const QFont &font)
	{
		QString style = font.styleName();
		if (font.bold()) {
			style = font.italic()
					? QCoreApplication::translate("GeneralConfigurationPage",
												  "Bold italic")
					: QCoreApplication::translate("GeneralConfigurationPage", "Bold");
		} else if (font.italic()) {
			style = QCoreApplication::translate("GeneralConfigurationPage", "Italic");
		} else if (style.isEmpty()) {
			style = QCoreApplication::translate("GeneralConfigurationPage", "Normal");
		}
		return font.family() + QLatin1Char(' ')
				+ QString::number(font.pointSizeF(), 'g', 3)
				+ QLatin1String(" (") + style + QLatin1Char(')');
	}
}

/**
	@brief GeneralConfigurationPage::GeneralConfigurationPage
	@param parent
*/
GeneralConfigurationPage::GeneralConfigurationPage(QWidget *parent) :
	ConfigPage(parent),
	ui(new Ui::GeneralConfigurationPage)
{
	ui->setupUi(this);

		//The box is worded the way the project properties dialog words
		//it, so both are translated together and a translator writes
		//them once (QCoreApplication::translate: this page is not the
		//one those strings belong to, and is not to make them new)
	ui->m_enable_join_potential->setText(QCoreApplication::translate(
			"ProjectMainConfigPage", "Bridges join the circuit", "checkbox label"));
	ui->m_enable_join_potential->setToolTip(QCoreApplication::translate(
			"ProjectMainConfigPage",
			"Terminals joined by a bridge share one potential: one wire number, "
			"and potential-wide edits cross the bridge. Off: a bridge is "
			"documentation only.", "tooltip"));
	
	QSettings settings;
	
		//Appearance tab
	ui->m_hdpi_round_policy_cb->addItem(tr("Rounding up for 0.5 and more"), QLatin1String("Round"));
	ui->m_hdpi_round_policy_cb->addItem(tr("Always top rounding"), QLatin1String("Ceil"));
	ui->m_hdpi_round_policy_cb->addItem(tr("Always rounded down"), QLatin1String("Floor"));
	ui->m_hdpi_round_policy_cb->addItem(tr("Rounding up for 0.75 and more"), QLatin1String("RoundPreferFloor"));
	ui->m_hdpi_round_policy_cb->addItem(tr("No rounding"), QLatin1String("PassThrough"));
	switch (QetSettings::hdpiScaleFactorRoundingPolicy()) {
		case Qt::HighDpiScaleFactorRoundingPolicy::Round:
			ui->m_hdpi_round_policy_cb->setCurrentIndex(0);
			break;
		case Qt::HighDpiScaleFactorRoundingPolicy::Ceil:
			ui->m_hdpi_round_policy_cb->setCurrentIndex(1);
			break;
		case Qt::HighDpiScaleFactorRoundingPolicy::Floor:
			ui->m_hdpi_round_policy_cb->setCurrentIndex(2);
			break;
		case Qt::HighDpiScaleFactorRoundingPolicy::RoundPreferFloor:
			ui->m_hdpi_round_policy_cb->setCurrentIndex(3);
			break;
		default:
			ui->m_hdpi_round_policy_cb->setCurrentIndex(4);
			break;
	}

	ui->grid_startup_cb->setChecked(settings.value("diagrameditor/grid_display_startup", true).toBool());
	ui->m_grid_min_spacing_sb->setRange(FolioGrid::min_dot_spacing_lowest,
					      FolioGrid::min_dot_spacing_highest);
	ui->m_grid_min_spacing_sb->setValue(
				FolioGrid::minDotSpacing(settings.value(FolioGrid::min_dot_spacing_key)));
	ui->guides_startup_cb->setChecked(settings.value("diagrameditor/guides_display_startup", false).toBool());
		//Stored as "inserts" but presented as "edits", so the default (insert)
		//is the unchecked state -- a preference reads better as an opt-out.
	ui->m_collection_dblclick_edits->setChecked(!settings.value("elementscollection/double-click-inserts", true).toBool());
	ui->m_collection_search_flat_cb->setChecked(settings.value("elementscollection/search-flat-list", true).toBool());
	ui->m_context_toolbar_cb->setChecked(settings.value("diagrameditor/context_toolbar", true).toBool());
	ui->m_mouse_gestures_cb->setChecked(settings.value("diagrameditor/mouse_gestures", true).toBool());
	ui->m_pointer_aids_cb->setChecked(DiagramView::pointerAids());
	ui->m_grid_only_placing_cb->setChecked(DiagramView::gridOnlyWhilePlacing());
	ui->m_vertical_texts_from_bottom_cb->setChecked(DynamicElementTextItem::verticalFromBottom());
	ui->m_drag_texts_without_shift_cb->setChecked(DynamicElementTextItem::dragMovesTextAlone());
	ui->m_drag_places_auto_conductor_cb->setChecked(AutoConnect::dragPlacesWithAutoConductor());
	ui->m_ctrl_drag_copies_cb->setChecked(DiagramEventAddPaste::ctrlDragCopies());
	ui->m_duplicate_follows_mouse_cb->setChecked(DiagramEventAddPaste::duplicateFollowsMouse());
	ui->m_sync_panel_footprints_cb->setChecked(PanelFootprint::enabled());
	ui->m_snap_panel_devices_cb->setChecked(PanelSnap::enabled());
	ui->m_ask_parts_after_head_cb->setChecked(DeviceTypePlacement::askAfterHead());
	ui->m_junction_replaces_cb->setChecked(ConnectionSymbols::newJunctionReplacesOld());
	ui->m_structure_box_color_kpb->setColor(StructureBoxItem::newBoxColor());
	ui->m_structure_box_ask_place_cb->setChecked(StructureBoxItem::askPlaceWhenDrawn());
	ui->m_terminal_help_lines_cb->setChecked(DiagramView::terminalHelpLinesShown());
	ui->m_dock_fold_cb->setChecked(DockFold::enabled());
	ui->m_narrow_docks_cb->setChecked(DockFit::enabled());
	ui->m_warn_outside_sheet_cb->setChecked(QETDiagramEditor::warnsOutsideSheet());
	ui->DiagramEditor_xGrid_sb->setValue(settings.value("diagrameditor/Xgrid", 10).toInt());
	ui->DiagramEditor_yGrid_sb->setValue(settings.value("diagrameditor/Ygrid", 10).toInt());
	for (const qreal divisor : TextGrid::divisors)
		ui->DiagramEditor_textGrid_cb->addItem(
					divisor > 0 ? TextGrid::ratioLabel(divisor) : tr("Disabled", "fr: Désactivée"),
					divisor);
	int text_grid_index = ui->DiagramEditor_textGrid_cb->findData(
				settings.value(TextGrid::settings_key, 1).toReal());
	if (text_grid_index < 0)
		text_grid_index = ui->DiagramEditor_textGrid_cb->findData(qreal(1));
	ui->DiagramEditor_textGrid_cb->setCurrentIndex(text_grid_index);
	ui->DiagramEditor_xKeyGrid_sb->setValue(settings.value("diagrameditor/key_Xgrid", 10).toInt());
	ui->DiagramEditor_yKeyGrid_sb->setValue(settings.value("diagrameditor/key_Ygrid", 10).toInt());
		//The arrow keys by the folio's grid step: the fixed steps are then unused
	connect(ui->m_key_follows_grid_cb, &QCheckBox::toggled, ui->DiagramEditor_xKeyGrid_sb, &QWidget::setDisabled);
	connect(ui->m_key_follows_grid_cb, &QCheckBox::toggled, ui->DiagramEditor_yKeyGrid_sb, &QWidget::setDisabled);
	ui->m_key_follows_grid_cb->setChecked(settings.value("diagrameditor/key_follows_grid", false).toBool());
	ui->DiagramEditor_xKeyGridFine_sb->setValue(settings.value("diagrameditor/key_fine_Xgrid", 1).toInt());
	ui->DiagramEditor_yKeyGridFine_sb->setValue(settings.value("diagrameditor/key_fine_Ygrid", 1).toInt());
	ui->DiagramEditor_Grid_PointSize_min_sb->setValue(settings.value("diagrameditor/grid_pointsize_min", 1).toInt());
	ui->DiagramEditor_Grid_PointSize_max_sb->setValue(settings.value("diagrameditor/grid_pointsize_max", 1).toInt());
	ui->m_use_system_color_cb->setChecked(settings.value("usesystemcolors", "true").toBool());
	bool sysColors = ui->m_use_system_color_cb->isChecked();
	ui->m_custom_app_color_kpb->setEnabled(!sysColors);
	if (settings.contains("customapplicationcolor"))
		ui->m_custom_app_color_kpb->setColor(QColor(settings.value("customapplicationcolor").toString()));
	else
		ui->m_custom_app_color_kpb->setColor(QApplication::palette().color(QPalette::Window));
	bool tabbed = settings.value("diagrameditor/viewmode", "tabbed") == "tabbed";
	if(tabbed)
		ui->m_use_tab_mode_rb->setChecked(true);
	else
		ui->m_use_windows_mode_rb->setChecked(true);
	ui->m_selection_rectangle_cb->setCurrentIndex(static_cast<int>(DiagramView::selectionRectangle()));
	ui->m_editor_like_folio_cb->setChecked(ElementScene::likeFolio());
	ui->m_editor_sizes_mm_cb->setChecked(LengthSpinBox::sizesInMm());
	ui->m_edit_collection_source_cb->setChecked(ElementsLocation::findsAndEditsCollectionSource());
	ui->m_update_follows_moved_origin_cb->setChecked(Element::updateFollowsMovedOrigin());
	ui->m_edit_follows_moved_terminals_cb->setChecked(Element::editFollowsMovedTerminals());
	ui->m_selection_frame_radius_sb->setValue(QGIUtility::selectionFrameRadius());
	ui->m_strong_selection_cb->setChecked(QGIUtility::strongSelection());
	ui->m_pick_nearest_symbol_cb->setChecked(QGIUtility::pickNearestSymbol());
	ui->m_zoom_out_beyond_folio->setChecked(settings.value("diagrameditor/zoom-out-beyond-of-folio", false).toBool());
	ui->m_zoom_step_sb->setValue(DiagramView::zoomStep());
	ui->m_jump_zoom_sb->setValue(DiagramView::jumpZoom());
	ui->m_middle_double_click_zoom_fit_cb->setChecked(DiagramView::middleDoubleClickZoomFit());
	ui->m_terminal_conductor_color->setChecked(Terminal::takesConductorColor());
	ui->m_format_painter_terminal_labels_cb->setChecked(ElementTextFormatPattern::copiesTerminalLabels());
	ui->m_outline_light_wires_cb->setChecked(Conductor::outlinesLightWires());
	ui->m_draw_core_colors_cb->setChecked(Conductor::drawsCoreColors());
	ui->m_strip_wires->setChecked(QetSettings::stripWiresShown());
	ui->m_strip_cable_core_targets->setChecked(
		QetSettings::stripCableCoreTargetsShown());
	ui->m_strip_wire_clamping_points->setChecked(
		QetSettings::stripWireClampingPointsShown());
	ui->m_strip_wire_places->setChecked(QetSettings::stripWirePlacesShown());
	ui->m_strip_references_one_line->setChecked(
		QetSettings::stripReferencesOnOneLine());
	ui->m_strip_header_fits->setChecked(
		QetSettings::stripHeaderFitsItsBox());
	ui->m_strip_sort_by_label->setChecked(QetSettings::stripSortedByLabel());
	ui->m_cable_cores_by_role_cb->setChecked(QetSettings::cableCoresByRole());
	ui->m_cable_cores_clear_cb->setChecked(QetSettings::cableCoresClearOfTexts());
	ui->m_cable_type_part_number_cb->setChecked(CableTypeList::typeIsPartNumber());
	ui->m_new_folio_group_cb->setChecked(QetSettings::newFolioTakesPreviousGroup());
	ui->m_folios_by_group_cb->setChecked(QetSettings::foliosListedByGroup());
	ui->m_macro_ask_labels_cb->setChecked(QetSettings::askLabelsPlacingMacro());
	ui->m_symbol_ask_label_part_cb->setChecked(QetSettings::askLabelAndPartPlacingSymbol());
	ui->m_ask_label_part_row_cb->setChecked(QetSettings::askLabelAndPartForRow());
	ui->m_ask_label_part_row_cb->setEnabled(ui->m_symbol_ask_label_part_cb->isChecked());
	connect(ui->m_symbol_ask_label_part_cb, &QCheckBox::toggled,
			ui->m_ask_label_part_row_cb, &QWidget::setEnabled);
	ui->m_ask_label_in_use_cb->setChecked(QetSettings::askLabelInUse());
	ui->m_refuse_signs_cb->setChecked(QetSettings::refuseReservedSigns());
	ui->m_wires_below_first_cb->setChecked(QetSettings::renumberWiresBelowFirst());
	ui->m_symbol_turns_cb->setChecked(QetSettings::symbolTurnsToWire());
	ui->m_drawn_wire_cut_cb->setChecked(QetSettings::drawnWireCutBySymbols());
	ui->m_strip_move_cb->setChecked(QetSettings::stripTerminalsMovedByHand());
	ui->m_strip_part_cb->setChecked(QetSettings::stripTerminalsGivenPart());
	ui->m_strip_filter_cb->setChecked(QetSettings::stripListFiltered());
	ui->m_strip_plan_on_sheet_cb->setChecked(QetSettings::stripPlanKeptOnSheet());
	ui->m_strip_plan_split_cb->setChecked(QetSettings::stripPlanSplitToSheet());
	ui->m_strip_cable_details_cb->setChecked(QetSettings::stripCableDetailsShown());
	ui->m_strip_plan_height_cb->setChecked(QetSettings::stripPlanSplitByHeight());
	ui->m_strip_plan_own_sheet_cb->setChecked(QetSettings::stripPlanOwnSheet());
	ui->m_renumber_devices_cb->setChecked(QetSettings::renumberDevicesByLabel());
	ui->m_ask_unknown_part_cb->setChecked(QetSettings::askUnknownPart());
	ui->m_terminals_placed_with_sides_cb->setChecked(QetSettings::terminalsPlacedWithSides());
	ui->m_terminals_without_pin_cb->setChecked(QetSettings::terminalsWithoutPinInReports());
	ui->m_terminals_join_strip_cb->setChecked(QetSettings::terminalsJoinStripOfLabel());
	ui->m_parts_fit_types_cb->setChecked(QetSettings::checkPartsFitDeviceTypes());
	ui->m_folio_numbers_cb->setChecked(QetSettings::checkFolioNumbers());
	ui->m_copies_get_next_ids_cb->setChecked(QetSettings::copiesGetNextIds());
	ui->m_terminal_label_names_strip_cb->setChecked(QetSettings::terminalLabelNamesStrip());
	ui->m_check_while_drawing_cb->setChecked(QetSettings::checkWhileDrawing());
	ui->m_list_unfinished_cb->setChecked(QetSettings::listUnfinishedWhileDrawing());
	ui->m_list_unfinished_cb->setEnabled(ui->m_check_while_drawing_cb->isChecked());
	connect(ui->m_check_while_drawing_cb, &QCheckBox::toggled,
			ui->m_list_unfinished_cb, &QWidget::setEnabled);
	{
		using Numbers = QetSettings::SplitWireNumbers;
		QComboBox *cb = ui->m_split_wire_numbers_cb;
		cb->addItem(tr("Both sides keep the number"), int(Numbers::Keep));
		cb->addItem(tr("Ask each time"), int(Numbers::Ask));
		cb->addItem(tr("The top or left side keeps it"),
			    int(Numbers::FirstKeeps));
		cb->addItem(tr("The bottom or right side keeps it"),
			    int(Numbers::SecondKeeps));
		cb->addItem(tr("Both sides get new numbers"),
			    int(Numbers::BothNew));
		cb->setCurrentIndex(
			cb->findData(int(QetSettings::splitWireNumbers())));
	}
	ui->m_cell_from_drawn_headers_cb->setChecked(QetSettings::cellFromDrawnHeaders());
	ui->m_conductor_properties_panel->setChecked(settings.value("diagrameditor/conductor_properties_panel", false).toBool());
	ui->m_scale_groups_cb->setChecked(settings.value("diagrameditor/scale_groups", false).toBool());
	ui->m_wiring_rules_cb->setChecked(WiringRules::masterEnabled());
	{
			//The rules every project follows unless it sets its own (#1158)
		const WiringRules::Settings rules = WiringRules::applicationSettings();
		ui->m_wiring_max_wires_sb->setValue(rules.max_wires);
		ui->m_wiring_one_wire_per_report_cb->setChecked(rules.one_wire_per_report);
		auto enable = [this](bool on) {
			ui->m_wiring_max_wires_label->setEnabled(on);
			ui->m_wiring_max_wires_sb->setEnabled(on);
			ui->m_wiring_one_wire_per_report_cb->setEnabled(on);
		};
		enable(ui->m_wiring_rules_cb->isChecked());
		connect(ui->m_wiring_rules_cb, &QCheckBox::toggled, this, enable);
	}
	ui->m_use_gesture_trackpad->setChecked(settings.value("diagramview/gestures", false).toBool());
	ui->m_save_label_paste->setChecked(settings.value("diagramcommands/erase-label-on-copy", true).toBool());
	ui->m_cut_paste_keeps_links_cb->setChecked(CutPaste::keepsLinks());
	ui->m_autonumber_pasted->setChecked(settings.value("diagramcommands/autonumber-pasted-elements", true).toBool());
	ui->m_enable_chained_reports->setChecked(settings.value("project/enable-chained-reports", false).toBool());
	ui->m_enable_join_potential->setChecked(settings.value("project/bridges-join-potential", false).toBool());
	ui->m_remember_last_dir_cb->setChecked(QetSettings::rememberLastDir());
	const QString chained_key =
			settings.value("project/chained-reports-key", "label").toString();
	ui->m_chained_key_function_rb->setChecked(
				QETProject::reportLinkKeyFromString(chained_key)
				== QETProject::ReportLinkKey::Function);
	ui->m_chained_key_label_rb->setChecked(!ui->m_chained_key_function_rb->isChecked());
		//A key says nothing while nothing is chained
	ui->m_chained_key_gb->setEnabled(ui->m_enable_chained_reports->isChecked());
	connect(ui->m_enable_chained_reports, &QCheckBox::toggled,
			ui->m_chained_key_gb, &QWidget::setEnabled,
			Qt::UniqueConnection);
	ui->m_enable_scripting->setChecked(QetSettings::scriptingEnabled());
#ifdef QET_HAS_SCRIPTING
	if (QetSettings::scriptingForcedByEnvironment()) {
			//QET_ENABLE_SCRIPTING wins over the stored value, so let the box
			//say so rather than offer a tick that changes nothing.
		ui->m_enable_scripting->setEnabled(false);
		ui->m_enable_scripting->setToolTip(
					tr("Enabled by the QET_ENABLE_SCRIPTING environment "
					   "variable; this setting has no effect while it is "
					   "set."));
	}
#else
		//Built without Qt Qml: there is no scripting to allow. Disabled as
		//well as hidden, so applyConf() leaves the stored value alone --
		//a hidden box still reports its state, and writing it here would
		//quietly clear a preference set on a build that does have Qml.
	ui->m_enable_scripting->setVisible(false);
	ui->m_enable_scripting->setEnabled(false);
#endif
	ui->m_live_assistant->setChecked(QetSettings::liveAssistantEnabled());
#ifndef QET_HAS_SCRIPTING
	ui->m_live_assistant->setVisible(false);
	ui->m_live_assistant->setEnabled(false);
#endif
	ui->m_use_folio_label->setChecked(settings.value("genericpanel/folio", true).toBool());
	ui->m_border_0->setChecked(settings.value("border-columns_0", BorderCellLabels::defaultColumnsFromZero).toBool());
	ui->m_autosave_sb->setValue(settings.value("diagrameditor/autosave-interval", 0).toInt());
	ui->m_project_lock->setChecked(settings.value("projectlock/enabled", true).toBool());
	ui->m_user_name_le->setText(settings.value(QStringLiteral("general/user_name")).toString());
	ui->m_user_name_le->setPlaceholderText(QETApp::systemUserName());
	ui->m_reopen_projects->setChecked(settings.value("projects/reopen_at_start", false).toBool());
	ui->m_offer_backups->setChecked(settings.value("projects/offer_backups", true).toBool());
	ui->m_working_copy_recovery->setChecked(QetSettings::workingCopyRecovery());
	ui->m_qetdb_enabled->setChecked(QetSettings::qetdbEnabled());
	{
		QComboBox *cb = ui->m_default_format_cb;
		cb->addItem(tr("One database file (.qetdb)"), "qetdb");
		cb->addItem(tr("Zipped project (.qetz)"), "qetz");
		cb->addItem(tr("Project (.qet)"), "qet");
		cb->setCurrentIndex(
			cb->findData(QetSettings::defaultProjectFormat()));
			//.qetdb can be the start only while it is offered. The
			//stored choice is not touched: Save As falls back to .qetz
			//while it is not offered, and the choice is back when it is
		const auto allow_qetdb = [cb](bool offered) {
			auto *model = qobject_cast<QStandardItemModel *>(cb->model());
			const int row = cb->findData("qetdb");
			if (model && row >= 0 && model->item(row))
				model->item(row)->setEnabled(offered);
		};
		allow_qetdb(ui->m_qetdb_enabled->isChecked());
		connect(ui->m_qetdb_enabled, &QCheckBox::toggled, cb, allow_qetdb);
	}
	ui->m_previous_versions_sb->setValue(PreviousVersions::count());
	ui->m_auto_standard_layers_cb->setChecked(DrawingLayers::autoAddStandardLayersToNewProjects());
	
	QString fontInfos = settings.value("diagramitemfont", "Liberation Sans").toString() + " " +
			settings.value("diagramitemsize", "9").toString() + " (" +
			settings.value("diagramitemstyle", "Regular").toString() + ")";
	ui->m_font_pb->setText(fontInfos);


		//Dynamic element text item
	ui->m_dyn_text_rotation_sb->setValue(settings.value("diagrameditor/dynamic_text_rotation", 0).toInt());
	ui->m_dyn_text_width_sb->setValue(settings.value("diagrameditor/dynamic_text_width", -1).toInt());
	if (settings.contains("diagrameditor/dynamic_text_font"))
	{
		QFont font;
		QETUtils::fontFromString(font, settings.value("diagrameditor/dynamic_text_font").toString());

		QString fontInfos = font.family() + " " +
				QString::number(font.pointSize()) + " (" +
				font.styleName() + ")";
		ui->m_dyn_text_font_pb->setText(fontInfos);
	} else { ui->m_dyn_text_font_pb->setText("Liberation Sans 9 (Regular)"); }

		//Independent text item
	ui->m_indi_text_rotation_sb->setValue(settings.value("diagrameditor/independent_text_rotation",0).toInt());
	if (settings.contains("diagrameditor/independent_text_font"))
	{
		QFont font;
		QETUtils::fontFromString(font, settings.value("diagrameditor/independent_text_font").toString());

		QString fontInfos = font.family() + " " +
							QString::number(font.pointSize()) + " (" +
							font.styleName() + ")";
		ui->m_indi_text_font_pb->setText(fontInfos);
	} else { ui->m_indi_text_font_pb->setText("Liberation Sans 9 (Regular)"); }

		//Cable texts: one row for each of the five, since each may be
		//written in a font of its own -- what he leaves alone keeps
		//following the font all five share, which is what an
		//installation which picked one before they were set apart
		//still holds. The colours of the cores come last: all of them
		//together, since they are drawn in one row along the line,
		//but with a row of their own so they may be taken back too.
	m_cable_text_rows = {
		{QStringLiteral("designation"), ui->m_cable_designation_font_pb,
		 ui->m_cable_designation_reset_tb},
		{QStringLiteral("type"), ui->m_cable_type_font_pb,
		 ui->m_cable_type_reset_tb},
		{QStringLiteral("installation"), ui->m_cable_installation_font_pb,
		 ui->m_cable_installation_reset_tb},
		{QStringLiteral("location"), ui->m_cable_location_font_pb,
		 ui->m_cable_location_reset_tb},
		{QStringLiteral("length"), ui->m_cable_length_font_pb,
		 ui->m_cable_length_reset_tb},
		{QStringLiteral("cores"), ui->m_cable_core_font_pb,
		 ui->m_cable_core_reset_tb},
	};
	for (const CableTextRow &row : std::as_const(m_cable_text_rows))
	{
		refreshCableTextRow(row);
		connect(row.font_button, &QPushButton::clicked, this,
				[this, row]() {editCableTextFont(row);});
		connect(row.reset_button, &QToolButton::clicked, this,
				[this, row]() {
			QETApp::clearCableTextFont(row.key);
			refreshCableTextRow(row);
		});
	}

		//Where those texts stop in relation to the beginning of their
		//own line, for the cables which say nothing about it themselves
	const int align_index = int(QETApp::cableTextAlignment()) == int(Qt::AlignLeft) ? 2
							: (int(QETApp::cableTextAlignment()) == int(Qt::AlignHCenter) ? 1 : 0);
	ui->m_cable_align_cb->setCurrentIndex(align_index);
	
	ui->m_highlight_integrated_elements->setChecked(settings.value("diagrameditor/highlight-integrated-elements", true).toBool());
	ui->m_default_elements_info->setPlainText(settings.value("elementeditor/default-informations", "").toString());
	/*
	  Nombre maximum de primitives affichees par la "liste des parties"
	  Au-dela, un petit message est affiche, indiquant que ce nombre a ete depasse
	  et que la liste ne sera donc pas mise a jour.
	*/
	ui->MaxPartsElementEditorList_sb->setValue(settings.value("elementeditor/max-parts-element-editor-list", 200).toInt());
	ui->ElementEditor_Grid_PointSize_min_sb->setValue(settings.value("elementeditor/grid_pointsize_min", 1).toInt());
	ui->ElementEditor_Grid_PointSize_max_sb->setValue(settings.value("elementeditor/grid_pointsize_max", 1).toInt());
	ui->m_check_terminal_names_cb->setChecked(settings.value(TerminalNameCheck::settings_key, true).toBool());

	QString path = settings.value("elements-collections/common-collection-path", "default").toString();
	if (path != "default")
	{
		ui->m_common_elmt_path_cb->blockSignals(true);
		ui->m_common_elmt_path_cb->setCurrentIndex(1);
		ui->m_common_elmt_path_cb->setItemData(1, path, Qt::DisplayRole);
		ui->m_common_elmt_path_cb->blockSignals(false);
	}

	path = settings.value("elements-collections/company-collection-path", "default").toString();
	if (path != "default")
	{
		ui->m_company_elmt_path_cb->blockSignals(true);
		ui->m_company_elmt_path_cb->setCurrentIndex(1);
		ui->m_company_elmt_path_cb->setItemData(1, path, Qt::DisplayRole);
		ui->m_company_elmt_path_cb->blockSignals(false);
	}

	path = settings.value("elements-collections/company-tbt-path", "default").toString();
	if (path != "default")
	{
		ui->m_company_tbt_path_cb->blockSignals(true);
		ui->m_company_tbt_path_cb->setCurrentIndex(1);
		ui->m_company_tbt_path_cb->setItemData(1, path, Qt::DisplayRole);
		ui->m_company_tbt_path_cb->blockSignals(false);
	}

	path = settings.value("elements-collections/custom-collection-path", "default").toString();
	if (path != "default")
	{
		ui->m_custom_elmt_path_cb->blockSignals(true);
		ui->m_custom_elmt_path_cb->setCurrentIndex(1);
		ui->m_custom_elmt_path_cb->setItemData(1, path, Qt::DisplayRole);
		ui->m_custom_elmt_path_cb->blockSignals(false);
	}
	

	path = settings.value("elements-collections/custom-tbt-path", "default").toString();
	if (path != "default")
	{
		ui->m_custom_tbt_path_cb->blockSignals(true);
		ui->m_custom_tbt_path_cb->setCurrentIndex(1);
		ui->m_custom_tbt_path_cb->setItemData(1, path, Qt::DisplayRole);
		ui->m_custom_tbt_path_cb->blockSignals(false);
	}
	
	path = settings.value("elements-collections/macros-path", "default").toString();
	if (path != "default")
	{
		ui->m_user_macros_path_cb->blockSignals(true);
		ui->m_user_macros_path_cb->setCurrentIndex(1);
		ui->m_user_macros_path_cb->setItemData(1, path, Qt::DisplayRole);
		ui->m_user_macros_path_cb->blockSignals(false);
	}

		//MATERIAL FILE
	path = MaterialList::configuredPath();
	ui->m_material_list_path_le->setText(path);
	if (path.isEmpty())
	{
		ui->m_material_list_path_le->setPlaceholderText(
			tr("Not set (default: %1)",
			   "hint shown in the material file field when no file is configured yet")
				.arg(MaterialList::defaultPath()));
	}

	ui->m_other_lists_tw->header()->setSectionResizeMode(
				0, QHeaderView::ResizeToContents);
	const QList<MaterialList::OtherList> other_lists = MaterialList::otherLists();
	for (const MaterialList::OtherList &list : other_lists) {
		addOtherList(list);
	}
	connect(ui->m_other_lists_tw, &QTreeWidget::itemSelectionChanged, this, [this]() {
		ui->m_other_list_remove_pb->setEnabled(
					!ui->m_other_lists_tw->selectedItems().isEmpty());
	});
		//Only the name is typed
	ui->m_other_lists_tw->setEditTriggers(QAbstractItemView::NoEditTriggers);
	connect(ui->m_other_lists_tw, &QTreeWidget::itemDoubleClicked, this,
			[this](QTreeWidgetItem *item) {
		ui->m_other_lists_tw->editItem(item, 0);
	});

		//CABLE TYPE FILE
	path = CableTypeList::configuredPath();
	ui->m_cable_type_list_path_le->setText(path);
	if (path.isEmpty())
	{
		ui->m_cable_type_list_path_le->setPlaceholderText(
			tr("Not set (default: %1)",
			   "hint shown in the cable type file field when no file is configured yet")
				.arg(CableTypeList::defaultPath()));
	}
	const bool use_mat_for_cables = CableTypeList::usesMaterialList();
	ui->m_cable_use_material_list_cb->setChecked(use_mat_for_cables);
	ui->m_cable_category_le->setText(CableTypeList::materialListCableCategory());
	const auto update_cable_path_enabled = [this](bool use_material) {
		ui->m_cable_type_list_path_le->setEnabled(!use_material);
		ui->m_cable_type_list_browse_pb->setEnabled(!use_material);
		ui->m_cable_type_list_create_pb->setEnabled(!use_material);
		ui->m_cable_category_label->setEnabled(use_material);
		ui->m_cable_category_le->setEnabled(use_material);
	};
	update_cable_path_enabled(use_mat_for_cables);
	connect(ui->m_cable_use_material_list_cb, &QCheckBox::toggled,
			this, update_cable_path_enabled);
	connect(ui->m_cable_use_material_list_cb, &QCheckBox::clicked,
			this, [this](bool checked) {
		if (!checked) {
			m_pending_cable_import = false;
			m_pending_cable_import_source.clear();
			m_pending_cable_import_category.clear();
			return;
		}
		QString cable_path = ui->m_cable_type_list_path_le->text().trimmed();
		if (cable_path.isEmpty()) {
			cable_path = CableTypeList::defaultPath();
		}
		QString material_path = ui->m_material_list_path_le->text().trimmed();
		if (material_path.isEmpty()) {
			material_path = MaterialList::defaultPath();
		}
		if (QFileInfo(cable_path).absoluteFilePath() == QFileInfo(material_path).absoluteFilePath()
			|| CableTypeList::isEmptyFile(cable_path)) {
			return;
		}
		CableTypeListData cable_data;
		if (!CableTypeList::load(cable_path, &cable_data) || cable_data.records.isEmpty()) {
			return;
		}
		QDialog import_dialog(this);
		import_dialog.setWindowTitle(tr("Import cable types"));
		auto *dlg_layout = new QVBoxLayout(&import_dialog);
		auto *info_label = new QLabel(
			tr("An existing cable types file was found (%1, %n entry(s)).\n"
			   "Do you want to import its entries into the materials list when saving?\n\n"
			   "The original cable types file will remain unchanged.",
			   "",
			   cable_data.records.size())
				.arg(cable_path),
			&import_dialog);
		info_label->setWordWrap(true);
		dlg_layout->addWidget(info_label);

		auto *form_layout = new QFormLayout();
		auto *category_edit = new QLineEdit(&import_dialog);
		const QString initial_cat = ui->m_cable_category_le->text().trimmed();
		category_edit->setText(initial_cat.isEmpty()
			? CableTypeList::defaultMaterialListCableCategory()
			: initial_cat);
		category_edit->setPlaceholderText(CableTypeList::defaultMaterialListCableCategory());
		category_edit->setClearButtonEnabled(true);
		form_layout->addRow(tr("Cable category:"), category_edit);
		dlg_layout->addLayout(form_layout);

		auto *buttons = new QDialogButtonBox(
			QDialogButtonBox::Yes | QDialogButtonBox::No, &import_dialog);
		buttons->button(QDialogButtonBox::Yes)->setText(tr("Import"));
		buttons->button(QDialogButtonBox::No)->setText(tr("Skip"));
		buttons->button(QDialogButtonBox::Yes)->setDefault(true);
		connect(buttons, &QDialogButtonBox::accepted, &import_dialog, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, &import_dialog, &QDialog::reject);
		dlg_layout->addWidget(buttons);

		category_edit->selectAll();
		category_edit->setFocus();

		if (import_dialog.exec() != QDialog::Accepted) {
			m_pending_cable_import = false;
			return;
		}
		QString cable_category = category_edit->text().trimmed();
		if (cable_category.isEmpty()) {
			cable_category = CableTypeList::defaultMaterialListCableCategory();
		}
		ui->m_cable_category_le->setText(cable_category);
		m_pending_cable_import = true;
		m_pending_cable_import_source = cable_path;
		m_pending_cable_import_category = cable_category;
	});

	fillLang();	
}

GeneralConfigurationPage::~GeneralConfigurationPage()
{
	delete ui;
}

/**
	@brief GeneralConfigurationPage::applyConf
	Write all configuration in settings file
*/
void GeneralConfigurationPage::applyConf()
{
	QSettings settings;
	
		//GLOBAL
	bool was_using_system_colors = settings.value("usesystemcolors", "true").toBool();
	bool must_use_system_colors  = ui->m_use_system_color_cb->isChecked();
	settings.setValue("usesystemcolors", must_use_system_colors);
	if (was_using_system_colors != must_use_system_colors) {
		if (must_use_system_colors) {
			QETApp::instance()->useSystemPalette(true);
		} else {
			QColor custom_color = ui->m_custom_app_color_kpb->color();
			settings.setValue("customapplicationcolor", custom_color.name());
			QETApp::instance()->useCustomPalette(custom_color);
		}
	} else if (!must_use_system_colors) {
		QColor custom_color = ui->m_custom_app_color_kpb->color();
		settings.setValue("customapplicationcolor", custom_color.name());
		QETApp::instance()->useCustomPalette(custom_color);
	}
	settings.setValue("border-columns_0",ui->m_border_0->isChecked());
	settings.setValue("lang", ui->m_lang_cb->itemData(ui->m_lang_cb->currentIndex()).toString());

		//hdpi
	QetSettings::setHdpiScaleFactorRoundingPolicy(ui->m_hdpi_round_policy_cb->currentData().toString());
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(QetSettings::hdpiScaleFactorRoundingPolicy());

		//ELEMENT EDITOR
	settings.setValue("elementeditor/default-informations", ui->m_default_elements_info->toPlainText());
	settings.setValue("elementeditor/max-parts-element-editor-list", ui->MaxPartsElementEditorList_sb->value());
	settings.setValue("elementeditor/grid_pointsize_min", ui->ElementEditor_Grid_PointSize_min_sb->value());
	settings.setValue("elementeditor/grid_pointsize_max", ui->ElementEditor_Grid_PointSize_max_sb->value());
	settings.setValue(TerminalNameCheck::settings_key, ui->m_check_terminal_names_cb->isChecked());

		//DIAGRAM VIEW
	settings.setValue("diagramview/gestures", ui->m_use_gesture_trackpad->isChecked());

		//DIAGRAM COMMAND
	settings.setValue("diagramcommands/erase-label-on-copy", ui->m_save_label_paste->isChecked());
	CutPaste::setKeepsLinks(ui->m_cut_paste_keeps_links_cb->isChecked());
	settings.setValue("diagramcommands/autonumber-pasted-elements", ui->m_autonumber_pasted->isChecked());
	settings.setValue("project/enable-chained-reports", ui->m_enable_chained_reports->isChecked());
	settings.setValue("project/bridges-join-potential", ui->m_enable_join_potential->isChecked());
	QetSettings::setRememberLastDir(ui->m_remember_last_dir_cb->isChecked());
	settings.setValue("project/chained-reports-key",
			QETProject::reportLinkKeyToString(
				ui->m_chained_key_function_rb->isChecked()
				? QETProject::ReportLinkKey::Function
				: QETProject::ReportLinkKey::Label));

		//SCRIPTING
		//Left alone while the environment forces it on: the box is disabled
		//in that case and writing its state would silently clear the user's
		//real preference the first time this dialog is accepted.
	if (ui->m_enable_scripting->isEnabled()) {
		QetSettings::setScriptingEnabled(ui->m_enable_scripting->isChecked());
	}
	if (ui->m_live_assistant->isEnabled()) {
		QetSettings::setLiveAssistantEnabled(ui->m_live_assistant->isChecked());
#ifdef QET_HAS_SCRIPTING
			//Switching it off closes the door now, not at the next start
		if (!ui->m_live_assistant->isChecked()) LiveServer::instance().stop();
#endif
	}
		//GENERIC PANEL
	const bool places_change =
			ui->m_use_folio_label->isChecked() != settings.value("genericpanel/folio", true).toBool()
			|| ui->m_cell_from_drawn_headers_cb->isChecked() != QetSettings::cellFromDrawnHeaders();
	settings.setValue("genericpanel/folio",ui->m_use_folio_label->isChecked());


		//DIAGRAM EDITOR
	QString view_mode = ui->m_use_tab_mode_rb->isChecked() ? "tabbed" : "windowed";
	settings.setValue("diagrameditor/viewmode", view_mode) ;
	settings.setValue("diagrameditor/highlight-integrated-elements", ui->m_highlight_integrated_elements->isChecked());
	DiagramView::setSelectionRectangle(static_cast<DiagramView::SelectionRectangle>(
		ui->m_selection_rectangle_cb->currentIndex()));
	ElementScene::setLikeFolio(ui->m_editor_like_folio_cb->isChecked());
	LengthSpinBox::setSizesInMm(ui->m_editor_sizes_mm_cb->isChecked());
	ElementsLocation::setFindsAndEditsCollectionSource(ui->m_edit_collection_source_cb->isChecked());
	Element::setUpdateFollowsMovedOrigin(ui->m_update_follows_moved_origin_cb->isChecked());
	Element::setEditFollowsMovedTerminals(ui->m_edit_follows_moved_terminals_cb->isChecked());
	QGIUtility::setSelectionFrameRadius(ui->m_selection_frame_radius_sb->value());
	QGIUtility::setStrongSelection(ui->m_strong_selection_cb->isChecked());
	QGIUtility::setPickNearestSymbol(ui->m_pick_nearest_symbol_cb->isChecked());
	settings.setValue("diagrameditor/zoom-out-beyond-of-folio", ui->m_zoom_out_beyond_folio->isChecked());
	DiagramView::setZoomStep(ui->m_zoom_step_sb->value());
	DiagramView::setJumpZoom(ui->m_jump_zoom_sb->value());
	DiagramView::setMiddleDoubleClickZoomFit(ui->m_middle_double_click_zoom_fit_cb->isChecked());
	settings.setValue("diagrameditor/conductor_properties_panel", ui->m_conductor_properties_panel->isChecked());
	settings.setValue("diagrameditor/scale_groups", ui->m_scale_groups_cb->isChecked());
	QetSettings::setNewFolioTakesPreviousGroup(ui->m_new_folio_group_cb->isChecked());
	QetSettings::setFoliosListedByGroup(ui->m_folios_by_group_cb->isChecked());
	QetSettings::setAskLabelsPlacingMacro(ui->m_macro_ask_labels_cb->isChecked());
	QetSettings::setAskLabelAndPartPlacingSymbol(ui->m_symbol_ask_label_part_cb->isChecked());
	QetSettings::setAskLabelAndPartForRow(ui->m_ask_label_part_row_cb->isChecked());
	QetSettings::setAskLabelInUse(ui->m_ask_label_in_use_cb->isChecked());
	QetSettings::setRefuseReservedSigns(ui->m_refuse_signs_cb->isChecked());
	QetSettings::setRenumberWiresBelowFirst(ui->m_wires_below_first_cb->isChecked());
	QetSettings::setSymbolTurnsToWire(ui->m_symbol_turns_cb->isChecked());
	QetSettings::setDrawnWireCutBySymbols(ui->m_drawn_wire_cut_cb->isChecked());
	QetSettings::setStripTerminalsMovedByHand(ui->m_strip_move_cb->isChecked());
	QetSettings::setStripTerminalsGivenPart(ui->m_strip_part_cb->isChecked());
	QetSettings::setStripListFiltered(ui->m_strip_filter_cb->isChecked());
	QetSettings::setStripPlanKeptOnSheet(ui->m_strip_plan_on_sheet_cb->isChecked());
	QetSettings::setStripPlanSplitToSheet(ui->m_strip_plan_split_cb->isChecked());
	QetSettings::setStripCableDetailsShown(ui->m_strip_cable_details_cb->isChecked());
	QetSettings::setStripPlanSplitByHeight(ui->m_strip_plan_height_cb->isChecked());
	QetSettings::setStripPlanOwnSheet(ui->m_strip_plan_own_sheet_cb->isChecked());
	QetSettings::setRenumberDevicesByLabel(ui->m_renumber_devices_cb->isChecked());
	QetSettings::setAskUnknownPart(ui->m_ask_unknown_part_cb->isChecked());
	QetSettings::setTerminalsPlacedWithSides(ui->m_terminals_placed_with_sides_cb->isChecked());
	QetSettings::setTerminalsWithoutPinInReports(ui->m_terminals_without_pin_cb->isChecked());
	QetSettings::setTerminalsJoinStripOfLabel(ui->m_terminals_join_strip_cb->isChecked());
	QetSettings::setCheckPartsFitDeviceTypes(ui->m_parts_fit_types_cb->isChecked());
	QetSettings::setCheckFolioNumbers(ui->m_folio_numbers_cb->isChecked());
	QetSettings::setCopiesGetNextIds(ui->m_copies_get_next_ids_cb->isChecked());
	QetSettings::setTerminalLabelNamesStrip(ui->m_terminal_label_names_strip_cb->isChecked());
	QetSettings::setCheckWhileDrawing(ui->m_check_while_drawing_cb->isChecked());
	QetSettings::setListUnfinishedWhileDrawing(ui->m_list_unfinished_cb->isChecked());
	QetSettings::setSplitWireNumbers(QetSettings::SplitWireNumbers(
		ui->m_split_wire_numbers_cb->currentData().toInt()));
	QetSettings::setCellFromDrawnHeaders(ui->m_cell_from_drawn_headers_cb->isChecked());
	if (places_change) {
			//The texts showing where a terminal is drawn elsewhere
		for (QETProject *project : QETApp::registeredProjects())
			for (Diagram *diagram : project->builtFolios())
				for (Element *element : diagram->elements())
					if (auto *terminal = qobject_cast<TerminalElement *>(element))
						terminal->terminalStripChanged();
	}
	if (ui->m_terminal_conductor_color->isChecked() != Terminal::takesConductorColor()) {
		Terminal::setTakesConductorColor(ui->m_terminal_conductor_color->isChecked());
		for (QETProject *project : QETApp::registeredProjects())
			for (Diagram *diagram : project->builtFolios())
				diagram->update();
	}
	ElementTextFormatPattern::setCopiesTerminalLabels(
		ui->m_format_painter_terminal_labels_cb->isChecked());
	if (ui->m_outline_light_wires_cb->isChecked() != Conductor::outlinesLightWires()) {
		Conductor::setOutlinesLightWires(ui->m_outline_light_wires_cb->isChecked());
		for (QETProject *project : QETApp::registeredProjects())
			for (Diagram *diagram : project->builtFolios())
				diagram->update();
	}
	if (ui->m_draw_core_colors_cb->isChecked() != Conductor::drawsCoreColors()) {
		Conductor::setDrawsCoreColors(ui->m_draw_core_colors_cb->isChecked());
		for (QETProject *project : QETApp::registeredProjects())
			for (Diagram *diagram : project->builtFolios())
				diagram->update();
	}
	const bool core_targets = ui->m_strip_cable_core_targets->isChecked();
	const bool clamping_points = ui->m_strip_wire_clamping_points->isChecked();
	const bool wire_places = ui->m_strip_wire_places->isChecked();
	const bool one_line = ui->m_strip_references_one_line->isChecked();
	const bool header_fits = ui->m_strip_header_fits->isChecked();
	if (ui->m_strip_wires->isChecked() != QetSettings::stripWiresShown()
		|| core_targets != QetSettings::stripCableCoreTargetsShown()
		|| clamping_points != QetSettings::stripWireClampingPointsShown()
		|| wire_places != QetSettings::stripWirePlacesShown()
		|| one_line != QetSettings::stripReferencesOnOneLine()
		|| header_fits != QetSettings::stripHeaderFitsItsBox()) {
		QetSettings::setStripWiresShown(ui->m_strip_wires->isChecked());
		QetSettings::setStripCableCoreTargetsShown(core_targets);
		QetSettings::setStripWireClampingPointsShown(clamping_points);
		QetSettings::setStripWirePlacesShown(wire_places);
		QetSettings::setStripReferencesOnOneLine(one_line);
		QetSettings::setStripHeaderFitsItsBox(header_fits);
		for (QETProject *project : QETApp::registeredProjects())
			for (Diagram *diagram : project->builtFolios())
			{
					//Wire and destination labels can change the strip bounds.
				diagram->refreshTerminalStrips();
				diagram->update();
			}
	}
	QetSettings::setStripSortedByLabel(ui->m_strip_sort_by_label->isChecked());
	QetSettings::setCableCoresByRole(ui->m_cable_cores_by_role_cb->isChecked());
	QetSettings::setCableCoresClearOfTexts(ui->m_cable_cores_clear_cb->isChecked());
	CableTypeList::setTypeIsPartNumber(ui->m_cable_type_part_number_cb->isChecked());
	WiringRules::setMasterEnabled(ui->m_wiring_rules_cb->isChecked());
	{
		const WiringRules::Settings before = WiringRules::applicationSettings();
		WiringRules::Settings rules = before;
		rules.max_wires = ui->m_wiring_max_wires_sb->value();
		rules.one_wire_per_report = ui->m_wiring_one_wire_per_report_cb->isChecked();
		WiringRules::setApplicationSettings(rules);
		if (WiringRules::masterEnabled() && WiringRules::turnsRuleOn(before, rules)) {
			WiringRulesWarning::show(this);
		}
	}
	settings.setValue("diagrameditor/autosave-interval", ui->m_autosave_sb->value());
	settings.setValue("projectlock/enabled", ui->m_project_lock->isChecked());
	settings.setValue(QStringLiteral("general/user_name"), ui->m_user_name_le->text().trimmed());
	settings.setValue("projects/reopen_at_start", ui->m_reopen_projects->isChecked());
	settings.setValue("projects/offer_backups", ui->m_offer_backups->isChecked());
	QetSettings::setWorkingCopyRecovery(ui->m_working_copy_recovery->isChecked());
	QetSettings::setQetdbEnabled(ui->m_qetdb_enabled->isChecked());
	QetSettings::setDefaultProjectFormat(
		ui->m_default_format_cb->currentData().toString());
	PreviousVersions::setCount(ui->m_previous_versions_sb->value());

	settings.setValue("diagrameditor/grid_display_startup", ui->grid_startup_cb->isChecked());
	settings.setValue(FolioGrid::min_dot_spacing_key, ui->m_grid_min_spacing_sb->value());
	settings.setValue("diagrameditor/guides_display_startup", ui->guides_startup_cb->isChecked());
	settings.setValue("elementscollection/double-click-inserts", !ui->m_collection_dblclick_edits->isChecked());
	settings.setValue("elementscollection/search-flat-list", ui->m_collection_search_flat_cb->isChecked());
	settings.setValue("diagrameditor/context_toolbar", ui->m_context_toolbar_cb->isChecked());
	settings.setValue("diagrameditor/mouse_gestures", ui->m_mouse_gestures_cb->isChecked());
	DiagramView::setPointerAids(ui->m_pointer_aids_cb->isChecked());
	DiagramView::setGridOnlyWhilePlacing(ui->m_grid_only_placing_cb->isChecked());
	ConnectionSymbols::setNewJunctionReplacesOld(ui->m_junction_replaces_cb->isChecked());
	StructureBoxItem::setNewBoxColor(ui->m_structure_box_color_kpb->color());
	StructureBoxItem::setAskPlaceWhenDrawn(ui->m_structure_box_ask_place_cb->isChecked());
	if (ui->m_vertical_texts_from_bottom_cb->isChecked() != DynamicElementTextItem::verticalFromBottom())
		DynamicElementTextItem::setVerticalFromBottom(ui->m_vertical_texts_from_bottom_cb->isChecked());
	DynamicElementTextItem::setDragMovesTextAlone(ui->m_drag_texts_without_shift_cb->isChecked());
	AutoConnect::setDragPlacesWithAutoConductor(ui->m_drag_places_auto_conductor_cb->isChecked());
	DiagramEventAddPaste::setCtrlDragCopies(ui->m_ctrl_drag_copies_cb->isChecked());
	DiagramEventAddPaste::setDuplicateFollowsMouse(ui->m_duplicate_follows_mouse_cb->isChecked());
	PanelFootprint::setEnabled(ui->m_sync_panel_footprints_cb->isChecked());
	PanelSnap::setEnabled(ui->m_snap_panel_devices_cb->isChecked());
	DeviceTypePlacement::setAskAfterHead(ui->m_ask_parts_after_head_cb->isChecked());
	DiagramView::setTerminalHelpLinesShown(ui->m_terminal_help_lines_cb->isChecked());
	DockFold::setEnabled(ui->m_dock_fold_cb->isChecked());
	DockFit::setEnabled(ui->m_narrow_docks_cb->isChecked());
	QETDiagramEditor::setWarnsOutsideSheet(ui->m_warn_outside_sheet_cb->isChecked());
		//Grid step and key navigation
	settings.setValue("diagrameditor/Xgrid", ui->DiagramEditor_xGrid_sb->value());
	settings.setValue("diagrameditor/Ygrid", ui->DiagramEditor_yGrid_sb->value());
	settings.setValue(TextGrid::settings_key, ui->DiagramEditor_textGrid_cb->currentData());
	settings.setValue("diagrameditor/key_Xgrid", ui->DiagramEditor_xKeyGrid_sb->value());
	settings.setValue("diagrameditor/key_Ygrid", ui->DiagramEditor_yKeyGrid_sb->value());
	settings.setValue("diagrameditor/key_follows_grid", ui->m_key_follows_grid_cb->isChecked());
	settings.setValue("diagrameditor/key_fine_Xgrid", ui->DiagramEditor_xKeyGridFine_sb->value());
	settings.setValue("diagrameditor/key_fine_Ygrid", ui->DiagramEditor_yKeyGridFine_sb->value());
	settings.setValue("diagrameditor/grid_pointsize_min", ui->DiagramEditor_Grid_PointSize_min_sb->value());
	settings.setValue("diagrameditor/grid_pointsize_max", ui->DiagramEditor_Grid_PointSize_max_sb->value());
		//Dynamic text item
	settings.setValue("diagrameditor/dynamic_text_rotation", ui->m_dyn_text_rotation_sb->value());
	settings.setValue("diagrameditor/dynamic_text_width", ui->m_dyn_text_width_sb->value());
		//Independent text item
	settings.setValue("diagrameditor/independent_text_rotation", ui->m_indi_text_rotation_sb->value());

		//ELEMENTS COLLECTION
	QString path = settings.value("elements-collections/common-collection-path").toString();
	if (ui->m_common_elmt_path_cb->currentIndex() == 1)
	{
		QString path = ui->m_common_elmt_path_cb->currentText();
		QDir dir(path);
		settings.setValue("elements-collections/common-collection-path",
						  dir.exists() ? path : "default");
	}
	else {
		settings.setValue("elements-collections/common-collection-path", "default");
	}
	if (path != settings.value("elements-collections/common-collection-path").toString()) {
		QETApp::resetCollectionsPath();
	}

	path = settings.value("elements-collections/company-collection-path").toString();
	if (ui->m_company_elmt_path_cb->currentIndex() == 1)
	{
		QString path = ui->m_company_elmt_path_cb->currentText();
		QDir dir(path);
		settings.setValue("elements-collections/company-collection-path",
						  dir.exists() ? path : "default");
	}
	else {
		settings.setValue("elements-collections/company-collection-path", "default");
	}
	if (path != settings.value("elements-collections/company-collection-path").toString()) {
		QETApp::resetCollectionsPath();
	}

	path = settings.value("elements-collections/custom-collection-path").toString();
	if (ui->m_custom_elmt_path_cb->currentIndex() == 1)
	{
		QString path = ui->m_custom_elmt_path_cb->currentText();
		QDir dir(path);
		settings.setValue("elements-collections/custom-collection-path",
						  dir.exists() ? path : "default");
	}
	else {
		settings.setValue("elements-collections/custom-collection-path", "default");
	}
	if (path != settings.value("elements-collections/custom-collection-path").toString()) {
		QETApp::resetCollectionsPath();
	}
	
	path = settings.value("elements-collections/company-tbt-path").toString();
	if (ui->m_company_tbt_path_cb->currentIndex() == 1)
	{
		QString path = ui->m_company_tbt_path_cb->currentText();
		QDir dir(path);
		settings.setValue("elements-collections/company-tbt-path",
						  dir.exists() ? path : "default");
	}
	else {
		settings.setValue("elements-collections/company-tbt-path", "default");
	}
	if (path != settings.value("elements-collections/company-tbt-path").toString()) {
		QETApp::resetCollectionsPath();
	}

	path = settings.value("elements-collections/custom-tbt-path").toString();
	if (ui->m_custom_tbt_path_cb->currentIndex() == 1)
	{
		QString path = ui->m_custom_tbt_path_cb->currentText();
		QDir dir(path);
		settings.setValue("elements-collections/custom-tbt-path",
						  dir.exists() ? path : "default");
	}
	else {
		settings.setValue("elements-collections/custom-tbt-path", "default");
	}
	if (path != settings.value("elements-collections/custom-tbt-path").toString()) {
		QETApp::resetCollectionsPath();
	}

	path = settings.value("elements-collections/macros-path").toString();
	if (ui->m_user_macros_path_cb->currentIndex() == 1)
	{
		QString path = ui->m_user_macros_path_cb->currentText();
		QDir dir(path);
		settings.setValue("elements-collections/macros-path",
						  dir.exists() ? path : "default");
	}
	else {
		settings.setValue("elements-collections/macros-path", "default");
	}
	if (path != settings.value("elements-collections/macros-path").toString()) {
		QETApp::resetCollectionsPath();
	}

		//MATERIAL FILE
		//Unlike the collections, the material file is a plain file, it is
		//kept as chosen even when it doesn't exist yet : the user may well
		//point QElectroTech at a file he intends to write later.
	MaterialList::setConfiguredPath(ui->m_material_list_path_le->text().trimmed());
	QList<MaterialList::OtherList> other_lists;
	for (int i = 0; i < ui->m_other_lists_tw->topLevelItemCount(); ++i)
	{
		const QTreeWidgetItem *item = ui->m_other_lists_tw->topLevelItem(i);
		other_lists.append({item->text(1), item->text(0).trimmed(),
							item->checkState(0) == Qt::Checked});
	}
	MaterialList::setOtherLists(other_lists);

		//CABLE TYPE FILE
		//Same rule as the material file : it is a plain file, kept as
		//chosen even when it doesn't exist yet.
	CableTypeList::setConfiguredPath(ui->m_cable_type_list_path_le->text().trimmed());
	CableTypeList::setUsesMaterialList(ui->m_cable_use_material_list_cb->isChecked());
	CableTypeList::setMaterialListCableCategory(ui->m_cable_category_le->text().trimmed());
	if (m_pending_cable_import && ui->m_cable_use_material_list_cb->isChecked()) {
		QString material_path = ui->m_material_list_path_le->text().trimmed();
		if (material_path.isEmpty()) {
			material_path = MaterialList::defaultPath();
		}
		const QString cable_category = ui->m_cable_category_le->text().trimmed().isEmpty()
			? m_pending_cable_import_category
			: ui->m_cable_category_le->text().trimmed();
		int imported = 0;
		int skipped = 0;
		QString error;
		if (!CableTypeList::importIntoMaterialList(
				m_pending_cable_import_source, material_path, &imported, &skipped, &error, cable_category)) {
			QMessageBox::warning(
				this,
				tr("Import cable types"),
				tr("Could not import the cable types file:\n%1").arg(error));
		} else {
			QMessageBox::information(
				this,
				tr("Import cable types"),
				skipped > 0
					? tr("Imported %1 cable type(s) into the materials list (%2 already present).")
						  .arg(imported)
						  .arg(skipped)
					: tr("Imported %1 cable type(s) into the materials list.").arg(imported));
		}
	}
	m_pending_cable_import = false;
	m_pending_cable_import_source.clear();
	m_pending_cable_import_category.clear();
	DrawingLayers::setAutoAddStandardLayersToNewProjects(ui->m_auto_standard_layers_cb->isChecked());

		//The way a cable lines up its texts at the beginning of its
		//line, for every cable which says nothing about it itself --
		//written now, so the sheets drawn again just below show it.
	const int align_index = ui->m_cable_align_cb->currentIndex();
	QETApp::setCableTextAlignment(align_index == 2 ? Qt::AlignLeft
												   : (align_index == 1
													  ? Qt::AlignHCenter
													  : Qt::AlignRight));

		//Every folio is drawn again: the texts of the cables are written
		//from the settings, so that what he just picked reaches the
		//sheets without his having to touch anything on them first.
		//Only the folios built: one not built yet (lazy folios) is drawn
		//with these settings when it is built, building it here would
		//only make the OK button slow on a big project.
	for (QETProject *project : QETApp::registeredProjects())
	{
		for (Diagram *diagram : project->builtFolios()) {
			diagram->update();
		}
	}

		//What an assistant reads about this QElectroTech follows the
		//change. Written last: the collection and title block paths are
		//applied above, and an assistant launching a headless run takes
		//the user and company collections from this file.
	AssistantInfo::write();
}

/**
	@brief GeneralConfigurationPage::title
	@return The title of this page
*/
QString GeneralConfigurationPage::title() const
{
	return(tr("General", "configuration page title"));
}

/**
	@brief GeneralConfigurationPage::icon
	@return The icon of this page
*/
QIcon GeneralConfigurationPage::icon() const
{
	return(QET::Icons::Settings);
}

/**
	@brief GeneralConfigurationPage::fillLang
	fill all available lang
*/
void GeneralConfigurationPage::fillLang()
{
	ui->m_lang_cb->addItem(QET::Icons::translation,	tr("System"), "system");
	ui->m_lang_cb->insertSeparator(1);

		// all lang available on lang directory
	ui->m_lang_cb->addItem(QET::Icons::sa,		tr("Arabic"), "ar");
	ui->m_lang_cb->addItem(QET::Icons::br,		tr("Brazilian"), "pt_BR");
	ui->m_lang_cb->addItem(QET::Icons::catalonia,	tr("Catalan"), "ca");
	ui->m_lang_cb->addItem(QET::Icons::cs,		tr("Czech"), "cs");
	ui->m_lang_cb->addItem(QET::Icons::de,		tr("German"), "de");
	ui->m_lang_cb->addItem(QET::Icons::da,		tr("Danish"), "da");
	ui->m_lang_cb->addItem(QET::Icons::gr,		tr("Greek"), "el");
	ui->m_lang_cb->addItem(QET::Icons::en,		tr("English"), "en");
	ui->m_lang_cb->addItem(QET::Icons::es,		tr("Spanish"), "es");
	ui->m_lang_cb->addItem(QET::Icons::fr,		tr("French"), "fr");
	ui->m_lang_cb->addItem(QET::Icons::hr,		tr("Croatian"), "hr");
	ui->m_lang_cb->addItem(QET::Icons::it,		tr("Italian"), "it");
	ui->m_lang_cb->addItem(QET::Icons::jp,		tr("Japanese"), "ja");
	ui->m_lang_cb->addItem(QET::Icons::ko,		tr("Korean"), "ko");
	ui->m_lang_cb->addItem(QET::Icons::lv,		tr("Latvian"), "lv");
	ui->m_lang_cb->addItem(QET::Icons::pl,		tr("Polish"), "pl");
	ui->m_lang_cb->addItem(QET::Icons::pt,		tr("Portuguese"), "pt");
	ui->m_lang_cb->addItem(QET::Icons::ro,		tr("Romanian"), "ro");
	ui->m_lang_cb->addItem(QET::Icons::ru,		tr("Russian"), "ru");
	ui->m_lang_cb->addItem(QET::Icons::sk,		tr("Slovak"), "sk");
	ui->m_lang_cb->addItem(QET::Icons::sl,		tr("Slovenian"), "sl");
	ui->m_lang_cb->addItem(QET::Icons::nl,		tr("Dutch"), "nl");
	ui->m_lang_cb->addItem(QET::Icons::no,		tr("Norwegian"), "nb");
	ui->m_lang_cb->addItem(QET::Icons::nl_BE,	tr("Belgium-Flemish"), "nl_BE");
	ui->m_lang_cb->addItem(QET::Icons::tr,		tr("Turkish"), "tr");
	ui->m_lang_cb->addItem(QET::Icons::hu,		tr("Hungarian"), "hu");
	ui->m_lang_cb->addItem(QET::Icons::mn,		tr("Mongolian"), "mn");
	ui->m_lang_cb->addItem(QET::Icons::uk,		tr("Ukrainian"), "uk");
	ui->m_lang_cb->addItem(QET::Icons::zh,		tr("Chinese"), "zh");
	ui->m_lang_cb->addItem(QET::Icons::zh,		tr("Chinese (Traditional)"), "zh_TW");
	ui->m_lang_cb->addItem(QET::Icons::se,		tr("Swedish"), "sv");
		//set current index to the lang found in setting file
		//if lang doesn't exist set to system
	QSettings settings;
	for (int i=0; i<ui->m_lang_cb->count(); i++)
	{
		if (ui->m_lang_cb->itemData(i).toString() == settings.value("lang").toString())
		{
			ui->m_lang_cb->setCurrentIndex(i);
			return;
		}
	}
	ui->m_lang_cb->setCurrentIndex(0);
}

/**
	@brief GeneralConfigurationPage::on_m_font_pb_clicked
	Apply font to config
*/
void GeneralConfigurationPage::on_m_font_pb_clicked()
{
	bool ok;
	QSettings settings;
	QFont curFont = QFont(settings.value("diagramitemfont", "Liberation Sans").toString());
	curFont.setPointSizeF(settings.value("diagramitemsize", "9").toInt());
	curFont.setStyleName (settings.value("diagramitemstyle", "Regular").toString());
	QFont font = QFontDialog::getFont(&ok, curFont, this, QString(),
									  QFontDialog::DontUseNativeDialog);
	if (ok)
	{
		settings.setValue("diagramitemfont", font.family());
		settings.setValue("diagramitemsize", font.pointSize());
		settings.setValue("diagramitemweight", font.weight());
		settings.setValue("diagramitemstyle", font.styleName());
		QString fontInfos = settings.value("diagramitemfont").toString() + " " +
				settings.value("diagramitemsize").toString() + " (" +
				settings.value("diagramitemstyle").toString() + ")";
		ui->m_font_pb->setText(fontInfos);
	}
}

/**
	@brief GeneralConfigurationPage::m_dyn_text_font_pb_clicked
	 Apply font to config
*/
void GeneralConfigurationPage::on_m_dyn_text_font_pb_clicked()
{
	bool ok;
	QSettings settings;
	QFont curFont;
	QETUtils::fontFromString(curFont, settings.value("diagrameditor/dynamic_text_font", "Liberation Sans,9,-1,5,50,0,0,0,0,0,Regular").toString());
	QFont font = QFontDialog::getFont(&ok, curFont, this, QString(),
									  QFontDialog::DontUseNativeDialog);
	if (ok)
	{
		settings.setValue("diagrameditor/dynamic_text_font", QETUtils::fontToString(font));
		QString fontInfos = font.family() + " " +
							QString::number(font.pointSize()) + " (" +
							font.styleName() + ")";
		ui->m_dyn_text_font_pb->setText(fontInfos);
	}
}

/**
	@brief GeneralConfigurationPage::refreshCableTextRow
	Say which font one text of a cable is written with by default, and
	whether there is a choice of his own to take back: the reset is
	offered only while there is one, so that a row which follows the
	font all five share shows nothing to undo.
	@param row the row to say it for
*/
void GeneralConfigurationPage::refreshCableTextRow(const CableTextRow &row)
{
	row.font_button->setText(fontButtonLabel(QETApp::cableTextsFont(row.key)));
	row.reset_button->setEnabled(QETApp::hasCableTextFont(row.key));
}

/**
	@brief GeneralConfigurationPage::editCableTextFont
	Let him pick the font one text of a cable is written with by
	default: designation, type, installation, location or length,
	each on its own row, so that a length may be written smaller than
	the designation above it -- or the colours of the cores, which are
	one row for all of them together, the way they are drawn.

	Every cable which has not been given a font of its own for that
	text follows it, from now on: one which has keeps the one it was
	given, which is why those are set on the cable itself rather than
	here. What he does not pick here keeps following the font all five
	share.
	@param row the row whose button was pressed
*/
void GeneralConfigurationPage::editCableTextFont(const CableTextRow &row)
{
	bool ok = false;
	const QFont start = QETApp::cableTextsFont(row.key);
	const bool cores = row.key == QLatin1String("cores");
	const QFont font = QFontDialog::getFont(&ok, start, this,
			cores ? tr("Core colors font") : tr("Cable text font"),
			QFontDialog::DontUseNativeDialog);
	if (!ok) return;

	QETApp::setCableTextFont(row.key, font);
	refreshCableTextRow(row);
}

void GeneralConfigurationPage::on_m_common_elmt_path_cb_currentIndexChanged(int index)
{
	if (index == 1)
	{
		QString path = QFileDialog::getExistingDirectory(this, tr("Path of the Common Collection"), QETApp::lastFileDir(QETApp::documentDir()));
		if (!path.isEmpty()) {
			QETApp::rememberFileDir(path);
			ui->m_common_elmt_path_cb->setItemData(1, path, Qt::DisplayRole);
		}
		else {
			ui->m_common_elmt_path_cb->setCurrentIndex(0);
		}
	}
}

void GeneralConfigurationPage::on_m_company_elmt_path_cb_currentIndexChanged(int index)
{
	if (index == 1)
	{
		QString path = QFileDialog::getExistingDirectory(this, tr("Company collection path"), QETApp::lastFileDir(QETApp::documentDir()));
		if (!path.isEmpty()) {
			QETApp::rememberFileDir(path);
			ui->m_company_elmt_path_cb->setItemData(1, path, Qt::DisplayRole);
		}
		else {
			ui->m_company_elmt_path_cb->setCurrentIndex(0);
		}
	}
}

void GeneralConfigurationPage::on_m_custom_elmt_path_cb_currentIndexChanged(int index)
{
	if (index == 1)
	{
		QString path = QFileDialog::getExistingDirectory(this, tr("User Collection Path"), QETApp::lastFileDir(QETApp::documentDir()));
		if (!path.isEmpty()) {
			QETApp::rememberFileDir(path);
			ui->m_custom_elmt_path_cb->setItemData(1, path, Qt::DisplayRole);
		}
		else {
			ui->m_custom_elmt_path_cb->setCurrentIndex(0);
		}
	}
}

void GeneralConfigurationPage::on_m_company_tbt_path_cb_currentIndexChanged(int index)
{
	if (index == 1)
	{
		QString path = QFileDialog::getExistingDirectory(this, tr("Company title-blocks"), QETApp::lastFileDir(QETApp::documentDir()));
		if (!path.isEmpty()) {
			QETApp::rememberFileDir(path);
			ui->m_company_tbt_path_cb->setItemData(1, path, Qt::DisplayRole);
		}
		else {
			ui->m_company_tbt_path_cb->setCurrentIndex(0);
		}
	}
}

void GeneralConfigurationPage::on_m_custom_tbt_path_cb_currentIndexChanged(int index)
{
	if (index == 1)
	{
		QString path = QFileDialog::getExistingDirectory(this, tr("User Title blocks Path"), QETApp::lastFileDir(QETApp::documentDir()));
		if (!path.isEmpty()) {
			QETApp::rememberFileDir(path);
			ui->m_custom_tbt_path_cb->setItemData(1, path, Qt::DisplayRole);
		}
		else {
			ui->m_custom_tbt_path_cb->setCurrentIndex(0);
		}
	}
}

void GeneralConfigurationPage::on_m_user_macros_path_cb_currentIndexChanged(int index)
{
	if (index == 1)
	{
		QString path = QFileDialog::getExistingDirectory(this, tr("User macro path"), QETApp::lastFileDir(QETApp::documentDir()));
		if (!path.isEmpty()) {
			QETApp::rememberFileDir(path);
			ui->m_user_macros_path_cb->setItemData(1, path, Qt::DisplayRole);
		}
		else {
			ui->m_user_macros_path_cb->setCurrentIndex(0);
		}
	}
}

/**
	@brief GeneralConfigurationPage::on_m_prefix_pb_clicked
	Open the dialog where the prefixes of the user collection folders are
	configured. @see openPrefixDialog()
*/
void GeneralConfigurationPage::on_m_prefix_pb_clicked()
{
	openPrefixDialog(false);
}

/**
	@brief GeneralConfigurationPage::on_m_company_prefix_pb_clicked
	Open the dialog where the prefixes of the company collection folders
	are configured (#1918). @see openPrefixDialog()
*/
void GeneralConfigurationPage::on_m_company_prefix_pb_clicked()
{
	openPrefixDialog(true);
}

void GeneralConfigurationPage::on_m_define_standard_layers_pb_clicked()
{
	StandardLayersDialog dialog(this);
	dialog.exec();
}

/**
	@brief GeneralConfigurationPage::shownCollectionDir
	@return the folder of the user collection, or of the company collection
	when @a company is true, that the page displays, even when the change
	has not been applied yet : QETApp::customElementsDir() and
	companyElementsDir() still answer with the previously saved path,
	which is not what is shown when the combo has been put back on
	"By default".
*/
QString GeneralConfigurationPage::shownCollectionDir(bool company) const
{
	const QComboBox *combo = company ? ui->m_company_elmt_path_cb
									 : ui->m_custom_elmt_path_cb;
	QString directory;
	switch (combo->currentIndex()) {
	case 1:			//"Browse..." : the item itself holds the chosen path
		directory = combo->itemData(1, Qt::DisplayRole).toString();
		break;
	case 0:			//"By default" : where a default collection lives
		directory = QETApp::dataDir()
				+ (company ? QStringLiteral("/elements-company/")
						   : QStringLiteral("/elements/"));
		break;
	default:
		break;
	}
	if (directory.isEmpty()) {
		directory = company ? QETApp::companyElementsDir()
							: QETApp::customElementsDir();
	}
	return QDir::cleanPath(directory);
}

/**
	@brief GeneralConfigurationPage::openPrefixDialog
	Open the dialog where the prefixes of the folders of the user
	collection, or of the company collection when @a company is true, are
	configured, creating the qet_labels.xml of that collection when it
	does not exist yet.
	Nothing is written until that dialog is validated : cancelling it
	leaves the collection exactly as it was.
	A missing user collection folder is created, and so is the default
	company folder. A company folder chosen with "Browse..." is not : it
	may be a shared drive that is not reachable right now, and the
	prefixes must not go to an empty local folder in its place.
*/
void GeneralConfigurationPage::openPrefixDialog(bool company)
{
	const QString directory = shownCollectionDir(company);

	const bool may_create = !company
			|| ui->m_company_elmt_path_cb->currentIndex() == 0;
	if (!may_create) {
		if (!QDir(directory).exists()) {
			QMessageBox::warning(this,
								 tr("Folder not found"),
								 tr("The company collection folder:\n%1\ndoes not exist or cannot be reached.")
								 .arg(directory));
			return;
		}
	} else if (!QDir(directory).exists() && !QDir().mkpath(directory)) {
		QMessageBox::warning(this,
							 tr("Folder not found"),
							 company
							 ? tr("The company collection folder:\n%1\ndoes not exist and could not be created.")
							   .arg(directory)
							 : tr("The user collection folder:\n%1\ndoes not exist and could not be created.")
							   .arg(directory));
		return;
	}

		//A company collection on a shared drive is often read-only. The
		//file is written through QSaveFile, which creates a file in the
		//folder: try that now rather than when OK is pressed, after the
		//prefixes have been typed. A failed save is still reported then.
		//QFileInfo::isWritable() is not asked: on Windows it only reads
		//the read-only attribute, which Windows sets on many folders that
		//can be written, and ignores the access rights of a share.
	if (company) {
		bool writable = false;
		{
			QTemporaryFile probe(QDir(directory).filePath(QStringLiteral("qet_labels-XXXXXX.tmp")));
			writable = probe.open();
		}
		if (!writable) {
			QMessageBox::warning(this,
								 tr("Prefix file cannot be written"),
								 tr("The prefixes of the company collection are kept in:\n%1\n"
									"This folder cannot be written, so the prefixes cannot be changed here. "
									"Ask whoever manages the company collection, or change the file with write access.")
								 .arg(QetLabelsFile::labelsFilePath(directory)));
			return;
		}
	}

	const QList<QStringList> folders = QetLabelsFile::scanFolders(directory);
	if (folders.isEmpty()) {
		QMessageBox::information(this,
								 tr("No subfolder"),
								 company
								 ? tr("The company collection:\n%1\nhas no subfolder, so there is no prefix to configure.")
								   .arg(directory)
								 : tr("The user collection:\n%1\nhas no subfolder, so there is no prefix to configure.")
								   .arg(directory));
		return;
	}

	QetLabelsFile labels;
	if (!labels.load(directory)) {
		QMessageBox::warning(this,
							 tr("Prefix file cannot be read"),
							 labels.errorString());
		return;
	}
	if (labels.isBroken()) {
			//A broken file may only be one forgotten tag away from being
			//perfectly valid : tell what is wrong and let the user decide,
			//rebuilding would drop every prefix the file still holds.
		QMessageBox box(QMessageBox::Warning,
						tr("Prefix file damaged"),
						tr("The file %1 is not a valid XML file:\n%2")
						.arg(labels.filePath(), labels.brokenReason()),
						QMessageBox::NoButton,
						this);
		box.addButton(tr("Fix the file"), QMessageBox::AcceptRole);
		auto *rebuild_button = box.addButton(tr("Rebuild"), QMessageBox::DestructiveRole);
		box.setInformativeText(tr("Nothing has been changed yet.\n"
								  "\n"
								  "“Fix the file”: this window closes without changing anything. Open "
								  "the file in a text editor at the place shown, fix it, then run this "
								  "command again.\n"
								  "\n"
								  "“Rebuild”: the folder tree is made again, but all the current "
								  "prefixes are lost. The current file is kept as qet_labels.xml.bak "
								  "before it is replaced."));
		box.setDetailedText(tr("File: %1").arg(labels.filePath()));
		box.exec();
		if (box.clickedButton() != rebuild_button) {
			return;
		}
	}

		//The prefix lookup reads the user file before the company one:
		//the company dialog shows the folders where that decides
	PrefixConfigurationDialog dialog(labels, folders, this,
									 company ? PrefixConfigurationDialog::CompanyCollection
											 : PrefixConfigurationDialog::UserCollection,
									 company ? QetLabelsFile::labelsFilePath(shownCollectionDir(false))
											 : QString());
	dialog.exec();
}

/**
	@brief GeneralConfigurationPage::on_m_material_list_browse_pb_clicked
	Let the user pick an existing material file.
*/
void GeneralConfigurationPage::on_m_material_list_browse_pb_clicked()
{
	QString start_dir = ui->m_material_list_path_le->text();
	start_dir = start_dir.isEmpty()
			? QETApp::lastFileDir(QETApp::documentDir())
			: QFileInfo(start_dir).absolutePath();

	const QString path = QFileDialog::getOpenFileName(
		this,
		tr("Select the materials list file"),
		start_dir,
		tr("CSV files (*.csv)"));

	if (!path.isEmpty()) {
		QETApp::rememberFileDir(path);
		ui->m_material_list_path_le->setText(path);
	}
}

/**
	@brief GeneralConfigurationPage::on_m_material_list_create_pb_clicked
	Create the material file with its header line, so the columns are
	known before the user fills them from his spreadsheet.
*/
void GeneralConfigurationPage::on_m_material_list_create_pb_clicked()
{
	QString path = ui->m_material_list_path_le->text();
	path = path.isEmpty()
			? MaterialList::defaultPath()
			: QFileInfo(path).absolutePath() + QLatin1Char('/') + MaterialList::defaultFileName();

	path = QFileDialog::getSaveFileName(
		this,
		tr("Create the materials list file"),
		path,
		tr("CSV files (*.csv)"));
	if (path.isEmpty()) {
		return;
	}
	if (QFileInfo(path).suffix().isEmpty()) {
		path += QStringLiteral(".csv");
	}

		//An existing file is kept as it is : this button creates the
		//header, it never overwrites a catalogue.
	if (MaterialList::isEmptyFile(path))
	{
		QString error;
		if (!MaterialList::createFile(path, &error))
		{
			QET::QetMessageBox::critical(this,
										 tr("Cannot create"),
										 tr("Cannot create the file:\n%1\n%2")
											.arg(path, error));
			return;
		}
	}

	ui->m_material_list_path_le->setText(path);
}

/**
	@brief GeneralConfigurationPage::on_m_material_list_manage_pb_clicked
	Open the material list manager for the configured (or default) file.
*/
void GeneralConfigurationPage::on_m_material_list_manage_pb_clicked()
{
	QString path = ui->m_material_list_path_le->text().trimmed();
	if (path.isEmpty()) {
		path = MaterialList::defaultPath();
	}
	if (MaterialList::isEmptyFile(path))
	{
		QString error;
		if (!MaterialList::createFile(path, &error))
		{
			QET::QetMessageBox::critical(
				this,
				tr("Cannot create"),
				tr("Cannot create the file:\n%1\n%2").arg(path, error));
			return;
		}
	}
	MaterialSelectionDialog dialog(path, this);
	dialog.setManageMode(true);
	dialog.exec();
}

/**
	@brief GeneralConfigurationPage::addOtherList
	Show one of the lists searched besides the materials list.
*/
void GeneralConfigurationPage::addOtherList(const MaterialList::OtherList &list)
{
	auto *item = new QTreeWidgetItem(ui->m_other_lists_tw);
	item->setFlags(item->flags() | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
	item->setText(0, list.name);
	item->setCheckState(0, list.used ? Qt::Checked : Qt::Unchecked);
	item->setText(1, list.path);
	item->setToolTip(1, list.path);
}

/**
	@brief GeneralConfigurationPage::on_m_other_list_add_pb_clicked
	Let the user pick lists to search besides his own one. A file already
	there is not added twice.
*/
void GeneralConfigurationPage::on_m_other_list_add_pb_clicked()
{
	const QStringList paths = QFileDialog::getOpenFileNames(
		this,
		tr("Add other materials lists"),
		QETApp::lastFileDir(QETApp::documentDir()),
		tr("CSV files (*.csv)"));

	QString own = ui->m_material_list_path_le->text().trimmed();
	if (own.isEmpty()) {
		own = MaterialList::defaultPath();
	}
	for (const QString &path : paths)
	{
		QETApp::rememberFileDir(path);
		if (QFileInfo(path) == QFileInfo(own)
				|| !ui->m_other_lists_tw->findItems(path, Qt::MatchExactly, 1).isEmpty()) {
			continue;
		}
		addOtherList({path, QFileInfo(path).completeBaseName(), true});
	}
}

/**
	@brief GeneralConfigurationPage::on_m_other_list_remove_pb_clicked
*/
void GeneralConfigurationPage::on_m_other_list_remove_pb_clicked()
{
	qDeleteAll(ui->m_other_lists_tw->selectedItems());
}

/**
	@brief GeneralConfigurationPage::focusMaterialsListSettings
	Switch to the tab holding the materials list path and focus it.
*/
void GeneralConfigurationPage::focusMaterialsListSettings()
{
	for (int i = 0; i < ui->tabWidget->count(); ++i)
	{
		if (ui->tabWidget->widget(i)->isAncestorOf(ui->m_material_list_path_le))
		{
			ui->tabWidget->setCurrentIndex(i);
			break;
		}
	}
	ui->m_material_list_path_le->setFocus();
}

/**
	@brief GeneralConfigurationPage::on_m_cable_type_list_browse_pb_clicked
	Let the user pick an existing cable type file.
*/
void GeneralConfigurationPage::on_m_cable_type_list_browse_pb_clicked()
{
	QString start_dir = ui->m_cable_type_list_path_le->text();
	start_dir = start_dir.isEmpty()
			? QETApp::lastFileDir(QETApp::documentDir())
			: QFileInfo(start_dir).absolutePath();

	const QString path = QFileDialog::getOpenFileName(
		this,
		tr("Select the cable types file"),
		start_dir,
		tr("CSV files (*.csv)"));

	if (!path.isEmpty()) {
		QETApp::rememberFileDir(path);
		ui->m_cable_type_list_path_le->setText(path);
	}
}

/**
	@brief GeneralConfigurationPage::on_m_cable_type_list_create_pb_clicked
	Create the cable type file with its header line, so the columns are
	known before the user fills them from his spreadsheet.
*/
void GeneralConfigurationPage::on_m_cable_type_list_create_pb_clicked()
{
	QString path = ui->m_cable_type_list_path_le->text();
	path = path.isEmpty()
			? CableTypeList::defaultPath()
			: QFileInfo(path).absolutePath() + QLatin1Char('/') + CableTypeList::defaultFileName();

	path = QFileDialog::getSaveFileName(
		this,
		tr("Create the cable types file"),
		path,
		tr("CSV files (*.csv)"));
	if (path.isEmpty()) {
		return;
	}
	if (QFileInfo(path).suffix().isEmpty()) {
		path += QStringLiteral(".csv");
	}

		//An existing file is kept as it is : this button creates the
		//header, it never overwrites a catalogue.
	if (CableTypeList::isEmptyFile(path))
	{
		QString error;
		if (!CableTypeList::createFile(path, &error))
		{
			QET::QetMessageBox::critical(this,
										 tr("Cannot be created"),
										 tr("Cannot create the file:\n%1\n%2")
											.arg(path, error));
			return;
		}
	}

	ui->m_cable_type_list_path_le->setText(path);
}

void GeneralConfigurationPage::on_m_indi_text_font_pb_clicked()
{
	bool ok;
	QSettings settings;
	QFont curFont;
	QETUtils::fontFromString(curFont, settings.value("diagrameditor/independent_text_font", "Liberation Sans,9,-1,5,50,0,0,0,0,0,Regular").toString());
	QFont font = QFontDialog::getFont(&ok, curFont, this, QString(),
									  QFontDialog::DontUseNativeDialog);
	if (ok)
	{
		settings.setValue("diagrameditor/independent_text_font", QETUtils::fontToString(font));
		QString fontInfos = font.family() + " " +
							QString::number(font.pointSize()) + " (" +
							font.styleName() + ")";
		ui->m_indi_text_font_pb->setText(fontInfos);
	}
}

void GeneralConfigurationPage::on_MaxPartsElementEditorList_sb_valueChanged(int value)
{
	if (value > 500) {
		ui->MaxPartsElementEditorList_sb->setToolTip(tr("Values that are too high might cause the application to crash"));
		ui->MaxPartsElementEditorList_sb->setStyleSheet("background-color: orange");
	} else {
		ui->MaxPartsElementEditorList_sb->setToolTip("");
		ui->MaxPartsElementEditorList_sb->setStyleSheet("");
	}
}

/**
	@brief GeneralConfigurationPage::on_DiagramEditor_Grid_PointSize_min_sb_valueChanged
	the min-value of the max-SpinBox has to be limited:
	may not be smaller than current value of min-SpinBox
	@param value - the new value of the min-SpinBox
 */
void GeneralConfigurationPage::on_DiagramEditor_Grid_PointSize_min_sb_valueChanged(int value)
{
	ui->DiagramEditor_Grid_PointSize_max_sb->setMinimum(std::max(1, value));
}

/**
	@brief GeneralConfigurationPage::on_ElementEditor_Grid_PointSize_min_sb_valueChanged
	the min-value of the max-SpinBox has to be limited:
	may not be smaller than current value of min-SpinBox
	@param value - the new value of the min-SpinBox
 */
void GeneralConfigurationPage::on_ElementEditor_Grid_PointSize_min_sb_valueChanged(int value)
{
	ui->ElementEditor_Grid_PointSize_max_sb->setMinimum(std::max(1, value));
}

void GeneralConfigurationPage::on_m_hdpi_round_cb_clicked(bool checked)
{
	if (checked) {
		if (QMessageBox::Cancel == QET::QetMessageBox::warning(
				this,
				tr("Experimental feature"),
				tr("WARNING:\n"
				   "Any setting other than “No rounding” may cause rendering errors in the project, depending on:\n"
				   "\n"
				   "1 - the selected setting \n"
				   "2 - the screen's dpi \n"
				   "3 - editing the project on another computer and/or screen that does not have the same settings as in points 1 "
				   "and 2."),
				QMessageBox::StandardButton::Cancel|QMessageBox::StandardButton::Ok,
				QMessageBox::StandardButton::Cancel
														   )) {
			ui->m_hdpi_round_cb->blockSignals(true);
			ui->m_hdpi_round_cb->setChecked(false);
			ui->m_hdpi_round_cb->blockSignals(false);
			return;
		}
	}
	ui->m_hdpi_round_label->setEnabled(checked);
	ui->m_hdpi_round_policy_cb->setEnabled(checked);
}

/**
	@brief GeneralConfigurationPage::on_m_use_system_color_cb_toggled
	Enable/disable the custom color picker when the system color
	checkbox is toggled.
	@param checked
*/
void GeneralConfigurationPage::on_m_use_system_color_cb_toggled(bool checked)
{
	ui->m_custom_app_color_kpb->setEnabled(!checked);
}

