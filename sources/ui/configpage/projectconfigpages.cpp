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
#include <container/qetcontainer.h>
#include "projectconfigpages.h"

#include "../../QPropertyUndoCommand/qpropertyundocommand.h"
#include <autoNum/autonumschemecommand.h>
#include <autoNum/elementautonumschemecommand.h>
#include <autoNum/ui/counterwarning.h>
#include <autoNum/ui/renumberpreviewdialog.h>
#include <autoNum/numerotationcontext.h>
#include <autoNum/ui/autonumberingmanagementw.h>
#include <autoNum/ui/folioautonumbering.h>
#include <autoNum/ui/formulaautonumberingw.h>
#include <autoNum/ui/selectautonumw.h>
#include <autoNum/wirenumberpattern.h>
#include <project/projectpropertieshandler.h>
#include <qet.h>
#include <qeticons.h>
#include <qetproject.h>
#include <projectcheck/titleblockcheck.h>
#include <undocommand/changetextcolorscommand.h>
#include <undocommand/keepwireroutescommand.h>
#include <undocommand/reportlinkkeycommand.h>
#include <undocommand/wiresturnatterminalscommand.h>
#include <wiringrules.h>
#include <ui/wiringruleswarning.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <diagram.h>
#include <ui/borderpropertieswidget.h>
#include <ui/conductorpropertieswidget.h>
#include <ui/diagramcontextwidget.h>
#include <ui/reportpropertiewidget.h>
#include <ui/titleblockpropertieswidget.h>
#include <ui/titlefieldsmenu.h>
#include <ui/xrefpropertieswidget.h>
#include <projectorigin.h>
#include <drawinglayers/drawinglayers.h>
#include <qetunits.h>

//#include "ui_autonumberingmanagementw.h"

#include <QtWidgets>
#ifdef BUILD_WITHOUT_KF
#	include <ui/nokde/kcolorbutton.h>
#else
#	include <KColorButton>
#endif
#include <optional>

/**
	Constructor
	@param project Project this page is editing.
	@param parent Parent QWidget
*/
ProjectConfigPage::ProjectConfigPage(QETProject *project, QWidget *parent) :
	ConfigPage(parent),
	m_project(project)
{
}

/**
	Destructor
*/
ProjectConfigPage::~ProjectConfigPage()
{
}

/**
	@return the project being edited by this page
*/
QETProject *ProjectConfigPage::project() const
{
	return(m_project);
}

/**
	@brief ProjectConfigPage::setProject
	Set \a new_project as the project being edited by this page.
	@param new_project : True to read values from the project
	into widgets before setting them read only accordingly,
	false otherwise. Defaults to true.
	@param read_values
	@return the former project
*/
QETProject *ProjectConfigPage::setProject(QETProject *new_project,
					  bool read_values) {
	if (new_project == m_project) return(m_project);
	
	QETProject *former_project = m_project;
	m_project = new_project;
	if (m_project && read_values) {
		readValuesFromProject();
		adjustReadOnly();
	}
	return(former_project);
}

/**
	Apply the configuration after user input
*/
void ProjectConfigPage::applyConf()
{
	if (!m_project || m_project -> isReadOnly()) return;
	applyProjectConf();
}

/**
	Initialize the page by calling initWidgets() and initLayout(). Also call
	readValuesFromProject() and adjustReadOnly() if a non-zero project has been
	set. Typically, you should call this function in your subclass constructor.
*/
void ProjectConfigPage::init()
{
	initWidgets();
	initLayout();
	if (m_project) {
		readValuesFromProject();
		adjustReadOnly();
	}
}

//######################################################################################//

/**
	Constructor
	@param project Project this page is editing.
	@param parent Parent QWidget
*/
ProjectMainConfigPage::ProjectMainConfigPage(QETProject *project, QWidget *parent) :
	ProjectConfigPage(project, parent)
{
	init();
}

/**
	Destructor
*/
ProjectMainConfigPage::~ProjectMainConfigPage()
{
}

/**
	@return the title for this page
*/
QString ProjectMainConfigPage::title() const
{
	return(tr("General", "configuration page title"));
}

/**
	@return the icon for this page
*/
QIcon ProjectMainConfigPage::icon() const
{
	return(QET::Icons::Settings);
}

/**
	Apply the configuration after user input
*/
void ProjectMainConfigPage::applyProjectConf()
{
	bool modified_project = false;
	
	QString new_title = title_value_ -> text();
	if (m_project -> title() != new_title) {
		m_project -> setTitle(new_title);
		modified_project = true;
	}
	
	DiagramContext new_properties = project_variables_ -> context();
		//The drawing standard is a project property, chosen in its own
		//list: As before is no property at all, a value this
		//QElectroTech does not know (no data) is kept as it is
	new_properties.remove(QStringLiteral("drawing_standard"));
		//The drawing scale likewise: Pixels is no property at all
	new_properties.remove(QETProject::drawingScaleKey());
		//and the module M: 2.5 mm is no property at all
	new_properties.remove(QETProject::drawingModuleKey());
		//and the ISO 7200 document fields, which have their own boxes,
		//stored as typed. An empty box takes a row of the same name added
		//in the table; failing that it keeps the property empty if the
		//project had it, so its title blocks still show nothing there
		//rather than the placeholder (#973), and is no property otherwise.
	const QStringList document_keys = QETProject::documentFieldKeys();
	for (int i = 0 ; i < document_keys.count() ; ++i) {
		const QString &key = document_keys.at(i);
		QString value = m_document_les.at(i) -> text();
		if (value.isEmpty())
			value = new_properties.value(key).toString();
		new_properties.remove(key);
		if (!value.isEmpty() || m_project -> projectProperties().contains(key))
			new_properties.addValue(key, value);
	}
		//and keeping wire texts off the other wires: off is no property
	new_properties.remove(QETProject::wireTextsClearKey());
	if (m_wire_texts_clear_cb -> isChecked())
		new_properties.addValue(QETProject::wireTextsClearKey(), QStringLiteral("true"));
		//and the symbol line widths: off is no property at all
	new_properties.remove(QETProject::symbolIsoWidthsKey());
		//All three are set before the checks are stored: which checks run by
		//default depends on the scale
	const QVariant standard = m_drawing_standard_cb -> currentData();
	if (!standard.isValid())
		new_properties.addValue(QStringLiteral("drawing_standard"), m_drawing_standard_cb -> currentText());
	else if (!standard.toString().isEmpty())
		new_properties.addValue(QStringLiteral("drawing_standard"), standard.toString());
	const QVariant scale = m_scale_cb -> currentData();
	if (!scale.isValid())
		new_properties.addValue(QETProject::drawingScaleKey(), m_scale_cb -> currentText());
	else if (!scale.toString().isEmpty())
		new_properties.addValue(QETProject::drawingScaleKey(), scale.toString());
	const QVariant module = m_module_cb -> currentData();
	if (!module.isValid())
		new_properties.addValue(QETProject::drawingModuleKey(), m_module_cb -> currentText());
	else if (!QETProject::moduleName(module.toDouble()).isEmpty())
		new_properties.addValue(QETProject::drawingModuleKey(), QETProject::moduleName(module.toDouble()));
	if (m_symbol_iso_widths_cb -> isChecked() && m_symbol_iso_widths_cb -> isEnabled())
		new_properties.addValue(QETProject::symbolIsoWidthsKey(), QStringLiteral("true"));
		//The choices of the checks are project properties too, set below
		//rather than in the table: following the application's stores
		//none of them
	for (const QString &key : new_properties.keys())
		if (CheckSettings::isCheckKey(key)) new_properties.remove(key);
		//The wire number pattern has its own dialog: kept as it is
	for (const QString &key : new_properties.keys())
		if (WireNumberPattern::isKey(key)) new_properties.remove(key);
	for (const QString &key : m_project -> projectProperties().keys())
		if (WireNumberPattern::isKey(key))
			new_properties.addValue(key, m_project -> projectProperties().value(key));
	QHash<CheckSettings::Option, bool> check_options;
	if (!m_check_options_application_cb -> isChecked())
		for (auto it = m_check_option_cbs.cbegin() ; it != m_check_option_cbs.cend() ; ++it)
			check_options.insert(it.key(), it.value() -> isChecked());
	new_properties = CheckSettings::withOptions(new_properties, check_options);
		//The checks switched off, and the findings accepted in the Check
		//panel, which this page keeps as they are
	QList<ProjectCheck::Kind> rules_off;
	for (auto it = m_check_rule_cbs.cbegin() ; it != m_check_rule_cbs.cend() ; ++it)
		if (!it.value() -> isChecked()) rules_off << it.key();
	new_properties = CheckSettings::withPanelState(new_properties, m_project -> projectProperties());
	new_properties = CheckSettings::withRulesOff(new_properties, rules_off);
	new_properties = TitleBlockCheck::withFields(new_properties, TitleBlockCheck::Fields::Filled,
												 m_title_filled_menu -> fields());
	new_properties = TitleBlockCheck::withFields(new_properties, TitleBlockCheck::Fields::Same,
												 m_title_same_menu -> fields());
	if (m_project -> projectProperties() != new_properties) {
		m_project -> setProjectProperties(new_properties);
		modified_project = true;
	}

		//The texts of the existing wires, asked for once: the box is
		//an action, not a property of the project
	if (m_wire_texts_iec_cb -> isChecked() && m_wire_texts_iec_cb -> isEnabled()) {
		QList<Conductor *> conductors;
		for (Diagram *diagram : m_project -> diagrams())
			conductors << diagram -> conductors();
		if (QUndoCommand *undo = Conductor::followDrawingStandard(conductors, true))
			m_project -> undoStack() -> push(undo);
		m_wire_texts_iec_cb -> setChecked(false);
	}

	ProjectUsageTracker &usage_tracker = m_project -> projectPropertiesHandler().usageTracker();
	if (usage_tracker.isEnabled() != usage_enabled_cb_ -> isChecked()) {
		usage_tracker.setEnabled(usage_enabled_cb_ -> isChecked());
		modified_project = true;
	}

	const auto wire_hops = WireHops::fromString(wire_hops_cb_ -> currentData().toString());
	if (m_project -> wireHops() != wire_hops) {
		m_project -> setWireHops(wire_hops);
		modified_project = true;
	}

	const auto project_origin = ProjectOrigin::fromString(origin_cb_->currentData().toString());
	if (m_project->origin() != project_origin)
	{
		m_project->setOrigin(project_origin);
		modified_project = true;
	}

	if (m_missing_layer_policy_cb) {
		DrawingLayers::Set dlayers = m_project->drawingLayers();
		const auto wanted_policy = static_cast<DrawingLayers::MissingLayerPolicy>(
			m_missing_layer_policy_cb->currentData().toInt());
		const QString wanted_fallback =
			(wanted_policy == DrawingLayers::MissingLayerPolicy::UseExisting && m_missing_layer_fallback_cb)
				? m_missing_layer_fallback_cb->currentData().toString()
				: QString();
		if (dlayers.missing_layer_policy != wanted_policy ||
			dlayers.missing_layer_fallback != wanted_fallback) {
			dlayers.missing_layer_policy = wanted_policy;
			dlayers.missing_layer_fallback = wanted_fallback;
			m_project->setDrawingLayers(dlayers);
			modified_project = true;
		}
	}

	if (m_project -> uprightSymbolTexts() != upright_symbol_texts_cb_ -> isChecked()) {
		m_project -> setUprightSymbolTexts(upright_symbol_texts_cb_ -> isChecked());
		modified_project = true;
	}

	if (m_project -> designationLeftOrAbove() != m_designation_side_cb -> isChecked()) {
		m_project -> setDesignationLeftOrAbove(m_designation_side_cb -> isChecked());
		modified_project = true;
	}

	if (m_project -> contactsIecWay() != m_contacts_iec_cb -> isChecked()) {
		m_project -> setContactsIecWay(m_contacts_iec_cb -> isChecked());
		modified_project = true;
	}

	if (m_project -> plantAndLocationInherited() != m_plant_location_cb -> isChecked()) {
		m_project -> setPlantAndLocationInherited(m_plant_location_cb -> isChecked());
		modified_project = true;
	}

	if (m_project -> keepsWireShapes() != m_keep_wire_shapes_cb -> isChecked()) {
		m_project -> setKeepsWireShapes(m_keep_wire_shapes_cb -> isChecked());
		modified_project = true;
	}

	if (m_project -> wiresTurnAtTerminals() != m_wires_turn_at_terminals_cb -> isChecked()) {
		m_project -> undoStack() -> push(new WiresTurnAtTerminalsCommand(
				m_project, m_wires_turn_at_terminals_cb -> isChecked()));
		modified_project = true;
	}

	if (m_project -> keepsWireRoutes() != m_keep_wire_routes_cb -> isChecked()) {
		m_project -> undoStack() -> push(new KeepWireRoutesCommand(
				m_project, m_keep_wire_routes_cb -> isChecked()));
		modified_project = true;
	}

	TextColors text_colors;
	text_colors.cable_designation = TextColors::chosen(m_cable_designation_color_kpb -> color());
	text_colors.cable_texts = TextColors::chosen(m_cable_texts_color_kpb -> color());
	text_colors.cable_cores = TextColors::chosen(m_cable_cores_color_kpb -> color());
	text_colors.strip_label = TextColors::chosen(m_strip_label_color_kpb -> color());
	if (m_project -> textColors() != text_colors) {
		m_project -> undoStack() -> push(new ChangeTextColorsCommand(m_project, text_colors));
		modified_project = true;
	}

	const auto designation_display = static_cast<QETProject::DesignationDisplay>(
				m_designation_display_cb -> currentData().toInt());
	if (m_project -> designationDisplay() != designation_display) {
		m_project -> setDesignationDisplay(designation_display);
		modified_project = true;
	}

	if (m_project -> followDeviceTypes() != m_follow_device_types_cb -> isChecked()) {
		m_project -> setFollowDeviceTypes(m_follow_device_types_cb -> isChecked());
		modified_project = true;
	}

	if (m_project -> contactsFollowId() != m_contacts_follow_id_cb -> isChecked()) {
		m_project -> setContactsFollowId(m_contacts_follow_id_cb -> isChecked());
		modified_project = true;
	}

	if (m_project -> chainedReports() != chained_reports_cb_ -> isChecked()) {
		m_project -> setChainedReports(chained_reports_cb_ -> isChecked());
		modified_project = true;
	}

	if (m_project -> bridgesJoinPotential() != m_bridges_join_cb -> isChecked()) {
		m_project -> setBridgesJoinPotential(m_bridges_join_cb -> isChecked());
		modified_project = true;
	}

	const bool one_circuit = m_joined_one_circuit_cb -> isChecked();
	if (m_project -> joinedTerminalsOneCircuit() != one_circuit) {
			//One undo step, as from the Project menu
		auto *undo = new QPropertyUndoCommand(m_project,
				"joinedTerminalsOneCircuit", !one_circuit, one_circuit);
		undo -> setText(one_circuit
				? tr("Make joined terminals one circuit")
				: tr("Keep the circuits of joined terminals apart"));
		m_project -> undoStack() -> push(undo);
		modified_project = true;
	}

	if (m_project -> terminalSides() != m_terminal_sides_cb -> isChecked()) {
		m_project -> setTerminalSides(m_terminal_sides_cb -> isChecked());
		modified_project = true;
	}

	const bool by_function = chained_key_function_rb_ -> isChecked();
	const QETProject::ReportLinkKey wanted_key = by_function
			? QETProject::ReportLinkKey::Function
			: QETProject::ReportLinkKey::Label;
	if (m_project -> chainedReportsKey() != wanted_key) {
			//The chains this project has were made with the other key:
			//they go and are made again from the new one. One undo step
			//carries the choice and the links it made and took away.
		m_project -> undoStack() -> push(new ChangeReportLinkKeyCommand(m_project, wanted_key));
		modified_project = true;
	}

	if (m_project -> terminalLabelSplit() != terminal_label_split_rb_ -> isChecked()) {
		m_project -> setTerminalLabelSplit(terminal_label_split_rb_ -> isChecked());
		modified_project = true;
	}

	if (m_project -> terminalsNumberOnly() != m_terminals_number_only_cb -> isChecked()) {
		m_project -> setTerminalsNumberOnly(m_terminals_number_only_cb -> isChecked());
		modified_project = true;
	}

		//Following the application's rules stores nothing in the project
	WiringRules::Settings wiring_rules;
	if (!use_application_rules_cb_ -> isChecked()) {
		wiring_rules.own = true;
		wiring_rules.max_wires = max_wires_sb_ -> value();
		wiring_rules.one_wire_per_report = one_wire_per_report_cb_ -> isChecked();
	}
	if (m_project -> projectWiringRules() != wiring_rules) {
		const WiringRules::Settings before = m_project -> wiringRules();
		m_project -> setWiringRules(wiring_rules);
		modified_project = true;
		if (WiringRules::masterEnabled()
			&& WiringRules::turnsRuleOn(before, m_project -> wiringRules())) {
			WiringRulesWarning::show(this);
		}
	}

	if (modified_project) {
		m_project -> setModified(true);
	}
}

/**
	@return the project title entered by the user
*/
QString ProjectMainConfigPage::projectTitle() const
{
	return(title_value_ -> text());
}

/**
	Initialize widgets displayed by the page.
*/
void ProjectMainConfigPage::initWidgets()
{
	title_label_ = new QLabel(tr("Project title :", "label when configuring"));
	title_value_ = new QLineEdit();
	title_information_ = new QLabel(tr("This title is made available to all child sheets as %projecttitle.", "informative label"));
	project_variables_label_ = new QLabel(
		tr(
			"You may define below custom properties that will be made available to all sheets of the project (typically to use within title blocks).",
			 "informative label"
		)
	);
	project_variables_label_ -> setWordWrap(true);
	project_variables_ = new DiagramContextWidget();
	project_variables_ -> setContext(DiagramContext());

		//The ISO 7200 document fields: project variables with their own
		//boxes, read by the title blocks of every folio
	m_document_gb = new QGroupBox(tr("Document (ISO 7200)", "group box title"));
	m_document_gb -> setToolTip(tr("Shown by a title block that uses %{owner}, %{code}, %{type}, %{status} or %{approval}, on every folio that does not set its own value.", "tooltip"));
	const QStringList document_labels {
		tr("Legal owner:", "ISO 7200 field"),
		tr("Document number:", "ISO 7200 field"),
		tr("Document type:", "ISO 7200 field"),
		tr("Document status:", "ISO 7200 field"),
		tr("Approved by:", "ISO 7200 field")
	};
	QFormLayout *document_layout = new QFormLayout(m_document_gb);
	const QStringList document_keys = QETProject::documentFieldKeys();
	for (int i = 0 ; i < document_keys.count() ; ++i) {
		QLineEdit *le = new QLineEdit();
		le -> setObjectName(QStringLiteral("document_") + document_keys.at(i));
		le -> setToolTip(QStringLiteral("%{") + document_keys.at(i) + QStringLiteral("}"));
		m_document_les << le;
		document_layout -> addRow(document_labels.at(i), le);
	}

	usage_label_ = new QLabel(tr("Time spent on this project:", "label when configuring"));
	usage_value_ = new QLabel();
	usage_enabled_cb_ = new QCheckBox(tr("Track the time spent on this project (recorded locally in this file only)", "checkbox label"));
	usage_reset_pb_ = new QPushButton(tr("Reset", "button label"));
	connect(usage_reset_pb_, &QPushButton::clicked, this, &ProjectMainConfigPage::resetUsageTracker);

		//Hops where two conductors cross without being connected (issue #436)
	wire_hops_label_ = new QLabel(tr("Conductor crossings:", "label when configuring"));
	wire_hops_cb_ = new QComboBox();
	wire_hops_cb_ -> addItem(tr("No hop", "wire crossings"),
							 WireHops::toString(WireHops::Mode::None));
	wire_hops_cb_ -> addItem(tr("Hop on horizontal conductors", "wire crossings"),
							 WireHops::toString(WireHops::Mode::Horizontal));
	wire_hops_cb_ -> addItem(tr("Hop on vertical conductors", "wire crossings"),
							 WireHops::toString(WireHops::Mode::Vertical));
	wire_hops_cb_ -> setToolTip(tr("Draws a small arc where two conductors cross without being connected. Only the "
								   "drawing changes: no element is added and no conductor is cut.",
								   "tooltip"));

		//Texts of turned symbols kept horizontal
	upright_symbol_texts_cb_ = new QCheckBox(tr("Keep the texts of rotated elements horizontal",
												"checkbox label"));
	upright_symbol_texts_cb_ -> setToolTip(tr("Texts drawn in an element and the names of its terminals stay readable "
											  "when the element is rotated: their frame turns with the element, not the "
											  "text. Uncheck to make them turn with the element, as before.",
											  "tooltip"));

		//The designation of a symbol placed to its left or above it
	m_designation_side_cb = new QCheckBox(tr("Put the designation of a placed symbol on its left, "
											 "or above it (IEC 61082-1, 7.1.6.1)",
											 "checkbox label"));
	m_designation_side_cb -> setObjectName(QStringLiteral("designationLeftOrAbove"));
	m_designation_side_cb -> setToolTip(tr("A symbol placed on a vertical line gets its designation on "
										   "its left, one on a horizontal line above it, when the symbol "
										   "file puts it on the right or below. Symbols already placed "
										   "do not move: Check lists them under Designation side. Uncheck "
										   "to place symbols as before.",
										   "tooltip"));

		//Space turns a contact being placed the IEC way
	m_contacts_iec_cb = new QCheckBox(tr("Space turns a contact to operate left to right, or "
										 "upwards (IEC 61082-1, 7.4.4.4)",
										 "checkbox label"));
	m_contacts_iec_cb -> setObjectName(QStringLiteral("contactsIecWay"));
	m_contacts_iec_cb -> setToolTip(tr("Space switches a contact being placed, or a contact "
									   "selected on its own, between operating from left to right "
									   "on a vertical line and operating upwards on a horizontal "
									   "one, instead of turning it a quarter clockwise. Check lists "
									   "the contacts placed the other way under Contact direction. "
									   "Uncheck to turn contacts as before.",
									   "tooltip"));

		//%{plant} and %{location} of an element without its own
	m_plant_location_cb = new QCheckBox(tr("Elements without their own plant or location show those of "
										   "their structure box or folio",
										   "checkbox label"));
	m_plant_location_cb -> setObjectName(QStringLiteral("plantAndLocationInherited"));
	m_plant_location_cb -> setToolTip(tr("The variables %{plant} and %{location} of an element that has none of "
										 "its own give the plant and location of the structure box around it, "
										 "else of its folio, as %{structure_id_full} does. Uncheck to show only "
										 "the element's own, as before.",
										 "tooltip"));

		//Wires routed automatically saved with their path
	m_keep_wire_shapes_cb = new QCheckBox(tr("Save the path of wires drawn automatically",
											 "checkbox label"));
	m_keep_wire_shapes_cb -> setObjectName(QStringLiteral("keepWireShapes"));
	m_keep_wire_shapes_cb -> setToolTip(tr("A wire nobody reshaped is saved with the path it is drawn along, so "
										   "that a later version of QElectroTech draws it the same way. Reset "
										   "conductors draws the selected wires again with this version. Uncheck to save such wires as their two ends only, as "
										   "before: each version then draws them its own way.",
										   "tooltip"));

		//Wires routed automatically without the step out of a terminal
	m_wires_turn_at_terminals_cb = new QCheckBox(tr("Disable wires automatically extending from terminals",
													"checkbox label"));
	m_wires_turn_at_terminals_cb -> setObjectName(QStringLiteral("wiresTurnAtTerminals"));
	m_wires_turn_at_terminals_cb -> setToolTip(tr("A wire drawn automatically can turn at the terminal itself, "
												  "instead of first running one grid step straight out of it. "
												  "Two terminals side by side are then joined by a straight line. "
												  "A wire that would cross its own symbol still goes round it. "
												  "Changing this setting redraws the wires of the project, except "
												  "those you reshaped.",
												  "tooltip"));

		//Wires someone shaped, when one of their symbols moves
	m_keep_wire_routes_cb = new QCheckBox(tr("Keep the route of a wire when a symbol moves",
											 "checkbox label"));
	m_keep_wire_routes_cb -> setObjectName(QStringLiteral("keepWireRoutes"));
	m_keep_wire_routes_cb -> setToolTip(tr("Moving a symbol changes a wire shaped by hand, or imported with its "
										   "route, only up to its first corner: the other corners stay where they "
										   "are. Uncheck to share the change among all the lines of the wire, as "
										   "before. A wire nobody shaped is routed anew either way.",
										   "tooltip"));

		//What the label field of an element shows
	m_drawing_standard_label = new QLabel(tr("Drawing standard:", "label when configuring"));
	m_drawing_standard_cb = new QComboBox();
	m_drawing_standard_cb -> setObjectName(QStringLiteral("drawingStandard"));
	m_drawing_standard_cb -> addItem(tr("As before", "drawing standard"), QString());
	m_drawing_standard_cb -> addItem(tr("IEC", "drawing standard"),
			QETProject::drawingStandardName(QETProject::DrawingStandard::Iec));
	m_drawing_standard_cb -> addItem(tr("NFPA", "drawing standard"),
			QETProject::drawingStandardName(QETProject::DrawingStandard::Nfpa));
	m_drawing_standard_cb -> setToolTip(tr("The standard this project is drawn to. With IEC "
			"the rows of the folios are lettered without I and O, which read like 1 and 0. "
			"As before keeps the project exactly as it always was.", "drawing standard tooltip")
			+ QLatin1Char('\n')
			+ tr("Choosing IEC writes cross references and folio reports as /3.B2, and /.B2 "
				 "on the same sheet, where they are still as QElectroTech gives them.",
				 "drawing standard tooltip")
			+ QLatin1Char('\n')
			+ tr("It also puts the text of new wires above a horizontal wire and to the "
				 "left of a vertical one, where it is still below and to the right.",
				 "drawing standard tooltip"));
	m_wire_texts_iec_cb = new QCheckBox(tr("Move the texts of the existing wires there too",
			"checkbox label"));
	m_wire_texts_iec_cb -> setObjectName(QStringLiteral("wireTextsIecSide"));
	m_wire_texts_iec_cb -> setToolTip(tr("With IEC chosen, OK puts the text of every wire of "
			"the project above a horizontal wire and to the left of a vertical one, where "
			"it is still below and to the right, in one step you can undo. Texts you moved "
			"by hand stay where they are.", "wire texts tooltip"));
	m_wire_texts_clear_cb = new QCheckBox(tr("Keep wire texts off other wires",
			"checkbox label"));
	m_wire_texts_clear_cb -> setObjectName(QStringLiteral("wireTextsClear"));
	m_wire_texts_clear_cb -> setToolTip(tr("Where the text of a wire placed by QElectroTech "
			"would cross another wire, slide it along its own wire to the nearest free place "
			"(IEC 61082-1, 7.1.3.5). Texts you moved by hand stay where they are. Off keeps "
			"the text in the middle of the wire, as before.", "wire texts tooltip"));

	m_scale_label = new QLabel(tr("Drawing scale:", "label when configuring"));
	m_scale_cb = new QComboBox();
	m_scale_cb -> setObjectName(QStringLiteral("drawingScale"));
	m_scale_cb -> addItem(tr("As before (pixels)", "drawing scale"), QString());
	m_scale_cb -> addItem(tr("Millimetres (10 px grid = M)", "drawing scale"),
			QETProject::scaleName(QETProject::Scale::Mm));
	m_scale_cb -> setToolTip(tr("What a pixel of the drawing means on paper. It applies "
			"to printing and PDF and DXF export to scale, paper sizes, the widths and "
			"text heights shown in mm, dimensions and the clearance checks. Drawings "
			"already made do not move. As before keeps the project exactly as it "
			"always was.", "drawing scale tooltip"));

	m_module_label = new QLabel(tr("Module M:", "label when configuring"));
	m_module_cb = new QComboBox();
	m_module_cb -> setObjectName(QStringLiteral("drawingModule"));
	for (qreal module : QETProject::modulesMm()) {
		const QString mm = QString::number(module, 'f', 1);
		m_module_cb -> addItem(qFuzzyCompare(module, QetUnits::defaultModuleMm)
				? tr("%1 mm (recommended)", "drawing module").arg(mm)
				: tr("%1 mm", "drawing module").arg(mm), module);
	}
	m_module_cb -> setToolTip(tr("The module M of IEC 61082-1 (5.7.3.2): the length on "
			"paper of the 10 px grid step, which symbols, line widths and clearances "
			"are measured in. 2.5 mm is recommended. Only used when the drawing "
			"scale is Millimetres. The drawing itself is not resized: only what its "
			"pixels mean on paper changes.", "drawing module tooltip"));

	m_symbol_iso_widths_cb = new QCheckBox(tr("Symbol lines at ISO widths (0.25 / 0.5 / 1.0 mm)", "checkbox label"));
	m_symbol_iso_widths_cb -> setObjectName(QStringLiteral("symbolIsoWidths"));
	m_symbol_iso_widths_cb -> setToolTip(tr("Draw the Normal, Strong and High line weights "
			"of the symbols 0.25, 0.5 and 1.0 mm (ISO 128-20), as Thin is 0.18 mm. Only "
			"when the drawing scale is Millimetres. Off keeps them 1, 2 and 5 px, as "
			"before.", "symbol line widths tooltip"));

	m_designation_display_label = new QLabel(tr("Element labels show:", "label when configuring"));
	m_designation_display_cb = new QComboBox();
	m_designation_display_cb -> setObjectName(QStringLiteral("designationDisplay"));
	m_designation_display_cb -> addItem(tr("The label only (K1)", "designation display"),
										static_cast<int>(QETProject::DesignationDisplay::Label));
	m_designation_display_cb -> addItem(tr("Short reference designation, IEC 81346 (=+-), without "
										   "what the folio or structure box already gives",
										   "designation display"),
										static_cast<int>(QETProject::DesignationDisplay::Short));
	m_designation_display_cb -> addItem(tr("Full reference designation, IEC 81346 (=A1+B2-K1)",
										   "designation display"),
										static_cast<int>(QETProject::DesignationDisplay::Full));
	m_designation_display_cb -> setToolTip(tr("What the label field of each element shows. The "
											  "plant and location are the element's own, else those of "
											  "its structure box or folio. Only the drawing changes: the "
											  "label stays as typed, and a text written with %{label} "
											  "still shows the label only.",
											  "tooltip"));

		//The texts that have no color of their own
	m_text_colors_gb = new QGroupBox(tr("Text colors", "group box title"));
	m_text_colors_gb -> setToolTip(tr("The color of these texts on every folio of the project. Black draws them as before.", "tooltip"));
	m_cable_designation_color_kpb = new KColorButton();
	m_cable_designation_color_kpb -> setObjectName(QStringLiteral("cableDesignationColor"));
	m_cable_texts_color_kpb = new KColorButton();
	m_cable_texts_color_kpb -> setObjectName(QStringLiteral("cableTextsColor"));
	m_cable_texts_color_kpb -> setToolTip(tr("Installation, location, type, length and the references to other folios", "tooltip"));
	m_cable_cores_color_kpb = new KColorButton();
	m_cable_cores_color_kpb -> setObjectName(QStringLiteral("cableCoresColor"));
	m_strip_label_color_kpb = new KColorButton();
	m_strip_label_color_kpb -> setObjectName(QStringLiteral("stripLabelColor"));
	m_strip_label_color_kpb -> setToolTip(tr("Drawn with Project > Wiring rules > Show terminal strip labels at their first terminal", "tooltip"));

		//Placing and linking follow the device types
	m_follow_device_types_cb = new QCheckBox(tr("Follow device types when placing and linking",
												"checkbox label"));
	m_follow_device_types_cb -> setObjectName(QStringLiteral("followDeviceTypes"));
	m_follow_device_types_cb -> setToolTip(tr("A contact is linked only to a device whose type has a free part for "
											  "it, and takes that part's terminals; a master symbol placed is asked "
											  "its device type. Uncheck to place and link as before.",
											  "tooltip"));

		//Contacts keep the ID of a device not drawn yet
	m_contacts_follow_id_cb = new QCheckBox(tr("Contacts wait for the device of their ID",
											   "checkbox label"));
	m_contacts_follow_id_cb -> setObjectName(QStringLiteral("contactsFollowId"));
	m_contacts_follow_id_cb -> setToolTip(tr("A contact may be given the ID of a device that is not drawn yet. It "
											 "shows that ID, and is linked when one device gets it. A contact "
											 "whose device is deleted waits for it again. Uncheck to link "
											 "contacts to drawn devices only.",
											 "tooltip"));

	m_bridges_join_cb = new QCheckBox(tr("Bridges join the circuit", "checkbox label"));
	m_bridges_join_cb -> setToolTip(tr("Terminals joined by a bridge share one potential: one wire number, and potential-wide edits cross the bridge. Off: a bridge is documentation only.", "tooltip"));

	m_joined_one_circuit_cb = new QCheckBox(
				tr("Joined terminals are one circuit", "checkbox label"));
	m_joined_one_circuit_cb -> setObjectName(
				QStringLiteral("joinedTerminalsOneCircuit"));
	m_joined_one_circuit_cb -> setToolTip(
				tr("Symbols joined as one terminal share one potential: one "
				   "wire number, and potential-wide edits cross from one to "
				   "the other.", "tooltip"));

	m_terminal_sides_cb = new QCheckBox(tr("Terminals have an internal and an external side", "checkbox label"));
	m_terminal_sides_cb -> setObjectName(QStringLiteral("terminalSides"));
	m_terminal_sides_cb -> setToolTip(tr("The Terminals tab of a terminal says which side each of its connection "
										 "points is on. The terminal list sorts the targets by side, and the "
										 "plans draw the internal side above the strip and the external side "
										 "below it. On the plans, the wires of a terminal stay where they are "
										 "without this option until one of its points has a side.", "tooltip"));

	chained_reports_cb_ = new QCheckBox(tr("Enable chained folio reports for report elements", "checkbox label"));
	chained_reports_cb_ -> setToolTip(tr("Automatically chains folio report elements that share a name in a forward/backward sequence.", "tooltip"));

		//What two folio reports must share to be chained together
	chained_key_gb_ = new QGroupBox(tr("Chain folio report elements by", "group box title"));
	chained_key_gb_ -> setToolTip(tr("What two folio report elements must share to be chained together: "
									 "the label each of them carries, or the function of the wire its "
									 "terminal holds. A report without a value of its own is never "
									 "chained. Changing this dissolves the chains of this project and "
									 "makes them again from the new key.", "tooltip"));
	chained_key_label_rb_ = new QRadioButton(tr("Their label", "radio button label"));
	chained_key_function_rb_ = new QRadioButton(tr("The function of their conductor", "radio button label"));
	QVBoxLayout *chained_key_layout = new QVBoxLayout(chained_key_gb_);
	chained_key_layout -> addWidget(chained_key_label_rb_);
	chained_key_layout -> addWidget(chained_key_function_rb_);
	auto update_chained_key_enabled = [this](bool on) {
		chained_key_gb_ -> setEnabled(on && !(m_project -> isReadOnly()));
	};
	update_chained_key_enabled(chained_reports_cb_ -> isChecked());
	connect(chained_reports_cb_, &QCheckBox::toggled, this, update_chained_key_enabled);

		//How the terminals draw their label: a setting of this project,
		//so the same file draws the same way on every machine which
		//opens it, like every other choice of how the sheets are drawn
	terminal_label_gb_ = new QGroupBox(tr("Display of the terminal labelling", "group box title"));
	terminal_label_combined_rb_ = new QRadioButton(
				tr("Show the label and the terminal number in one field", "radio button label"));
	terminal_label_combined_rb_ -> setToolTip(tr(
			"A terminal's label (X1:1) is drawn as a whole, the way it has always been.",
			"tooltip"));
	terminal_label_split_rb_ = new QRadioButton(tr("Split the label and the terminal number",
												   "radio button label"));
	terminal_label_split_rb_ -> setToolTip(tr(
			"The label (X1) is drawn in one field and the terminal number (1) in another, "
			"which a terminal symbol may place where it wants -- and hide when it must. "
			"A symbol without such a field shows the two, one under the other.",
			"tooltip"));
	m_terminals_number_only_cb = new QCheckBox(tr("Terminals show their number only",
												  "checkbox label"));
	m_terminals_number_only_cb -> setObjectName(QStringLiteral("m_terminals_number_only_cb"));
	m_terminals_number_only_cb -> setToolTip(tr(
			"Every terminal draws its number only, as if its Show name box was unticked. "
			"A terminal whose Show name box was unticked, or ticked while this is on, "
			"keeps that choice. "
			"Available while the label and the terminal number are split.",
			"tooltip"));
	connect(terminal_label_split_rb_, &QRadioButton::toggled,
			m_terminals_number_only_cb, &QCheckBox::setEnabled);
	terminal_label_help_ = new QLabel(tr("Only the drawing changes: what is written in the element, "
										 "the numbering, the sorting and the exports keep the whole label.",
										 "informative label"));
	terminal_label_help_ -> setWordWrap(true);

		//How many wires a terminal may take (discussion #1158)
	wiring_rules_gb_ = new QGroupBox(tr("Conductors per terminal", "group box title"));
	use_application_rules_cb_ = new QCheckBox(tr("Use the application settings", "checkbox label"));
	use_application_rules_cb_ -> setToolTip(tr("The settings in Configure QElectroTech > General apply. Untick to give this "
											   "project its own settings, saved in the project.",
											   "tooltip"));
	connect(use_application_rules_cb_, &QCheckBox::toggled, this, [this](bool use) {
			//Show the values that will apply: the application's, or the
			//application's as a starting point for the project's own
		if (use) {
			const WiringRules::Settings application = WiringRules::applicationSettings();
			max_wires_sb_ -> setValue(application.max_wires);
			one_wire_per_report_cb_ -> setChecked(application.one_wire_per_report);
		}
		updateWiringRulesWidgets();
	});
	max_wires_label_ = new QLabel(tr("Maximum conductors per terminal:", "label when configuring"));
	max_wires_sb_ = new QSpinBox();
	max_wires_sb_ -> setRange(0, 99);
	max_wires_sb_ -> setSpecialValueText(tr("No limit", "wires per terminal"));
	max_wires_sb_ -> setToolTip(tr("A new conductor that would take a terminal past this number is refused. "
								   "Conductors already drawn are not changed. 4 means two twin ferrules, one "
								   "on each side of the screw.",
								   "tooltip"));
	one_wire_per_report_cb_ = new QCheckBox(tr("Only one conductor per sheet reference", "checkbox label"));
	one_wire_per_report_cb_ -> setToolTip(tr("A sheet reference is a virtual point: it takes only one conductor, the "
											 "one that continues on the other sheet.",
											 "tooltip"));
	wiring_rules_off_label_ = new QLabel(tr("These rules are turned off for every project "
											"(Configure QElectroTech > General).",
											"informative label"));
	wiring_rules_off_label_ -> setWordWrap(true);

		//The choices of the checks (#1878 B12): kept in the project, two
		//machines which open it find the same
	m_check_options_gb = new QGroupBox(tr("Checks", "group box title"));
	m_check_options_application_cb = new QCheckBox(tr("Use the application settings", "checkbox label"));
	m_check_options_application_cb -> setObjectName(QStringLiteral("checkOptionsApplication"));
	m_check_options_application_cb -> setToolTip(tr("The options last chosen in the Check panel and in "
			"Find duplicate signals and components apply, and may differ from one computer to "
			"another. Untick to give this project its own, saved in the project.", "tooltip"));
	connect(m_check_options_application_cb, &QCheckBox::toggled, this, [this](bool use) {
			//Show the values that will apply: the application's, or the
			//application's as a starting point for the project's own
		if (use)
			for (auto it = m_check_option_cbs.cbegin() ; it != m_check_option_cbs.cend() ; ++it)
				it.value() -> setChecked(CheckSettings::applicationValue(it.key()));
		updateCheckOptionsWidgets();
	});
	const auto check_option = [this](CheckSettings::Option option, const QString &text) {
		auto *check_box = new QCheckBox(text);
		check_box -> setObjectName(CheckSettings::key(option));
		m_check_option_cbs.insert(option, check_box);
	};
	check_option(CheckSettings::Option::DuplicatesCaseSensitive,
				 tr("Duplicates: case-sensitive comparison", "checkbox label"));
	check_option(CheckSettings::Option::DuplicatesByDesignation,
				 tr("Duplicates: one designation is one device; report different part numbers",
					"checkbox label"));
	check_option(CheckSettings::Option::DuplicatesSignalsByPlant,
				 tr("Duplicates: a wire number is unique within its plant (=)", "checkbox label"));
	check_option(CheckSettings::Option::UnwiredSkipWirelessFolios,
				 tr("Symbols with no wire: leave out folios with no wire", "checkbox label"));
	check_option(CheckSettings::Option::UnwiredSkipStripTerminals,
				 tr("Symbols with no wire: leave out strip terminals", "checkbox label"));
	check_option(CheckSettings::Option::UnwiredSkipContacts,
				 tr("Symbols with no wire: leave out auxiliary contacts", "checkbox label"));
	check_option(CheckSettings::Option::PartNumberSkipContacts,
				 tr("Symbols with no part number: leave out contacts linked to their device",
					"checkbox label"));
	check_option(CheckSettings::Option::PartNumberOrArticle,
				 tr("Symbols with no part number: an article number is enough", "checkbox label"));
		//Each check of the Check panel, on or off for this project (#1878 B8)
	m_check_rules_label = new QLabel(tr("Checks the Check panel runs on this project:",
										"label when configuring"));
	for (ProjectCheck::Kind kind : ProjectCheck::kinds()) {
		auto *check_box = new QCheckBox(ProjectCheck::title(kind));
		check_box -> setObjectName(QStringLiteral("checkRule") + ProjectCheck::id(kind));
		check_box -> setToolTip(ProjectCheck::toolTip(kind));
		m_check_rule_cbs.insert(kind, check_box);
		connect(check_box, &QCheckBox::toggled, this, [this, kind]() {
			m_check_rules_touched.insert(kind);
		});
	}
		//The title block fields two of them look at
	const auto fields_button = [this](TitleFieldsMenu *menu, const QString &name,
									  const QString &tool_tip) {
		auto *button = new QToolButton(this);
		button -> setObjectName(name);
		button -> setToolTip(tool_tip);
		button -> setPopupMode(QToolButton::InstantPopup);
		button -> setToolButtonStyle(Qt::ToolButtonTextOnly);
		button -> setMenu(menu);
		connect(menu, &TitleFieldsMenu::fieldsChanged, button, [button, menu]() {
			button -> setText(menu -> summary().replace(QLatin1Char('&'), QLatin1String("&&")));
		});
		return button;
	};
	m_title_filled_menu = new TitleFieldsMenu(TitleBlockCheck::Fields::Filled, this);
	m_title_filled_tb = fields_button(m_title_filled_menu, QStringLiteral("checkTitleFilled"),
			tr("The title block fields that must be filled in", "tooltip"));
	m_title_same_menu = new TitleFieldsMenu(TitleBlockCheck::Fields::Same, this);
	m_title_same_tb = fields_button(m_title_same_menu, QStringLiteral("checkTitleSame"),
			tr("The title block fields that must say the same on every folio", "tooltip"));
		//A new scale moves the checks the user did not touch to what the
		//project's stored choices give under that scale (the default of
		//the scale, unless the project says otherwise): the boxes show
		//what applying will store, and going back restores what was there
	connect(m_scale_cb, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
		updateModuleEnabled();
		emitPaperPxPerMm();
		DiagramContext stored = m_project ? m_project -> projectProperties() : DiagramContext();
		const QVariant scale = m_scale_cb -> currentData();
		const QString name = scale.isValid() ? scale.toString() : m_scale_cb -> currentText();
		stored.remove(QETProject::drawingScaleKey());
		if (!name.isEmpty()) stored.addValue(QETProject::drawingScaleKey(), name);
		for (auto it = m_check_rule_cbs.cbegin() ; it != m_check_rule_cbs.cend() ; ++it) {
			if (!ProjectCheck::onlyForScale(it.key()) || m_check_rules_touched.contains(it.key()))
				continue;
			const QSignalBlocker blocker(it.value());
			it.value() -> setChecked(CheckSettings::ruleEnabled(stored, it.key()));
		}
	});
	connect(m_module_cb, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, &ProjectMainConfigPage::emitPaperPxPerMm);
		//Picked by the user only, not when the page shows the project's:
		//the labels on the other pages follow a choice, not a load
	connect(m_drawing_standard_cb, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, &ProjectMainConfigPage::updateWireTextsIecEnabled);
	connect(m_drawing_standard_cb, QOverload<int>::of(&QComboBox::activated), this, [this]() {
		emit drawingStandardChosen(m_drawing_standard_cb -> currentData().toString());
	});
	//origin (of a coordinate system) settings
	origin_label_ = new QLabel(tr("Cell numbering starts from:"));
	origin_cb_	  = new QComboBox();
	origin_cb_->addItem(tr("Top-Left", "project origin"),
						ProjectOrigin::toString(ProjectOrigin::Mode::TopLeft));
	origin_cb_->addItem(tr("Top-Right", "project origin"),
						ProjectOrigin::toString(ProjectOrigin::Mode::TopRight));
	origin_cb_->addItem(tr("Bottom-Left", "project origin"),
						ProjectOrigin::toString(ProjectOrigin::Mode::BottomLeft));
	origin_cb_->addItem(tr("Bottom-Right", "project origin"),
						ProjectOrigin::toString(ProjectOrigin::Mode::BottomRight));
	origin_cb_->setToolTip(tr("From which corner to start numbering the cells: "
							  "Top - Left corner(default), Top - Right, "
							  "Bottom - Left, Bottom - Right.",
							  "tooltip"));

	// Policy when placing a symbol whose default layer does not exist in this project
	m_missing_layer_label = new QLabel(tr("Unknown symbol layer:", "label when configuring"));
	m_missing_layer_policy_cb = new QComboBox();
	m_missing_layer_policy_cb->setObjectName(QStringLiteral("missingLayerPolicy"));
	m_missing_layer_policy_cb->addItem(
		tr("Ask every time"),
		static_cast<int>(DrawingLayers::MissingLayerPolicy::Ask));
	m_missing_layer_policy_cb->addItem(
		tr("Create new layer automatically"),
		static_cast<int>(DrawingLayers::MissingLayerPolicy::AutoCreate));
	m_missing_layer_policy_cb->addItem(
		tr("Assign to existing layer:"),
		static_cast<int>(DrawingLayers::MissingLayerPolicy::UseExisting));
	m_missing_layer_policy_cb->addItem(
		tr("Place without a layer"),
		static_cast<int>(DrawingLayers::MissingLayerPolicy::NoLayer));
	m_missing_layer_policy_cb->setToolTip(
		tr("Controls what happens when a symbol with a default layer is placed "
		   "and that layer does not exist in this project yet."));
	m_missing_layer_fallback_cb = new QComboBox();
	m_missing_layer_fallback_cb->setObjectName(QStringLiteral("missingLayerFallback"));
	connect(m_missing_layer_policy_cb, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [this]() {
		const bool use_existing =
			static_cast<DrawingLayers::MissingLayerPolicy>(m_missing_layer_policy_cb->currentData().toInt())
			== DrawingLayers::MissingLayerPolicy::UseExisting;
		m_missing_layer_fallback_cb->setVisible(use_existing);
		m_missing_layer_fallback_cb->setEnabled(use_existing && (!m_project || !m_project->isReadOnly()));
	});
}

/**
	Initialize the layout of this page.
*/
void ProjectMainConfigPage::initLayout()
{
	QVBoxLayout *main_layout0 = new QVBoxLayout();
	QHBoxLayout *title_layout0 = new QHBoxLayout();
	title_layout0 -> addWidget(title_label_);
	title_layout0 -> addWidget(title_value_);
	main_layout0 -> addLayout(title_layout0);
	main_layout0 -> addWidget(title_information_);
	main_layout0 -> addSpacing(10);
	main_layout0 -> addWidget(m_document_gb);
	main_layout0 -> addSpacing(10);
	main_layout0 -> addWidget(project_variables_label_);
	main_layout0 -> addWidget(project_variables_);
	main_layout0 -> addSpacing(10);

	QHBoxLayout *usage_layout0 = new QHBoxLayout();
	usage_layout0 -> addWidget(usage_label_);
	usage_layout0 -> addWidget(usage_value_);
	usage_layout0 -> addStretch();
	usage_layout0 -> addWidget(usage_reset_pb_);
	main_layout0 -> addLayout(usage_layout0);
	main_layout0 -> addWidget(usage_enabled_cb_);
	main_layout0 -> addSpacing(10);

	QHBoxLayout *wire_hops_layout0 = new QHBoxLayout();
	wire_hops_layout0 -> addWidget(wire_hops_label_);
	wire_hops_layout0 -> addWidget(wire_hops_cb_);
	wire_hops_layout0 -> addStretch();
	main_layout0 -> addLayout(wire_hops_layout0);
	main_layout0 -> addWidget(m_keep_wire_shapes_cb);
	main_layout0 -> addWidget(m_wires_turn_at_terminals_cb);
	main_layout0 -> addWidget(m_keep_wire_routes_cb);
	main_layout0 -> addSpacing(10);

	main_layout0 -> addWidget(upright_symbol_texts_cb_);
	main_layout0 -> addWidget(m_designation_side_cb);
	main_layout0 -> addWidget(m_contacts_iec_cb);
	main_layout0 -> addSpacing(10);

	main_layout0 -> addWidget(m_plant_location_cb);
	main_layout0 -> addSpacing(10);

	QHBoxLayout *drawing_standard_layout = new QHBoxLayout();
	drawing_standard_layout -> addWidget(m_drawing_standard_label);
	drawing_standard_layout -> addWidget(m_drawing_standard_cb);
	drawing_standard_layout -> addStretch();
	main_layout0 -> addLayout(drawing_standard_layout);
	main_layout0 -> addWidget(m_wire_texts_iec_cb);
	main_layout0 -> addWidget(m_wire_texts_clear_cb);
	main_layout0 -> addSpacing(10);

	QHBoxLayout *scale_layout = new QHBoxLayout();
	scale_layout -> addWidget(m_scale_label);
	scale_layout -> addWidget(m_scale_cb);
	scale_layout -> addSpacing(10);
	scale_layout -> addWidget(m_module_label);
	scale_layout -> addWidget(m_module_cb);
	scale_layout -> addStretch();
	main_layout0 -> addLayout(scale_layout);
	main_layout0 -> addWidget(m_symbol_iso_widths_cb);
	main_layout0 -> addSpacing(10);

	QHBoxLayout *designation_display_layout = new QHBoxLayout();
	designation_display_layout -> addWidget(m_designation_display_label);
	designation_display_layout -> addWidget(m_designation_display_cb);
	designation_display_layout -> addStretch();
	main_layout0 -> addLayout(designation_display_layout);
	main_layout0 -> addSpacing(10);

	QFormLayout *text_colors_layout = new QFormLayout(m_text_colors_gb);
	text_colors_layout -> setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
	text_colors_layout -> addRow(tr("Cable designation:"), m_cable_designation_color_kpb);
	text_colors_layout -> addRow(tr("Other cable texts:"), m_cable_texts_color_kpb);
	text_colors_layout -> addRow(tr("Cable core names:"), m_cable_cores_color_kpb);
	text_colors_layout -> addRow(tr("Terminal strip label:"), m_strip_label_color_kpb);
	main_layout0 -> addWidget(m_text_colors_gb);
	main_layout0 -> addSpacing(10);

	main_layout0 -> addWidget(m_follow_device_types_cb);
	main_layout0 -> addWidget(m_contacts_follow_id_cb);
	main_layout0 -> addSpacing(10);

	main_layout0 -> addWidget(m_bridges_join_cb);
	main_layout0 -> addWidget(m_joined_one_circuit_cb);
	main_layout0 -> addSpacing(10);

	main_layout0 -> addWidget(m_terminal_sides_cb);
	main_layout0 -> addSpacing(10);

	main_layout0 -> addWidget(chained_reports_cb_);
	main_layout0 -> addSpacing(10);
	main_layout0 -> addWidget(chained_key_gb_);
	main_layout0 -> addSpacing(10);

	QVBoxLayout *terminal_label_layout = new QVBoxLayout(terminal_label_gb_);
	terminal_label_layout -> addWidget(terminal_label_combined_rb_);
	terminal_label_layout -> addWidget(terminal_label_split_rb_);
	terminal_label_layout -> addWidget(m_terminals_number_only_cb);
	terminal_label_layout -> addWidget(terminal_label_help_);
	main_layout0 -> addWidget(terminal_label_gb_);
	main_layout0 -> addSpacing(10);

	QVBoxLayout *wiring_rules_layout = new QVBoxLayout(wiring_rules_gb_);
	wiring_rules_layout -> addWidget(use_application_rules_cb_);
	QHBoxLayout *max_wires_layout = new QHBoxLayout();
	max_wires_layout -> addWidget(max_wires_label_);
	max_wires_layout -> addWidget(max_wires_sb_);
	max_wires_layout -> addStretch();
	wiring_rules_layout -> addLayout(max_wires_layout);
	wiring_rules_layout -> addWidget(one_wire_per_report_cb_);
	wiring_rules_layout -> addWidget(wiring_rules_off_label_);
	main_layout0 -> addWidget(wiring_rules_gb_);
	main_layout0->addSpacing(10);

	QVBoxLayout *check_options_layout = new QVBoxLayout(m_check_options_gb);
	check_options_layout -> addWidget(m_check_options_application_cb);
	for (CheckSettings::Option option : CheckSettings::options())
		check_options_layout -> addWidget(m_check_option_cbs.value(option));
	check_options_layout -> addSpacing(6);
	check_options_layout -> addWidget(m_check_rules_label);
	for (ProjectCheck::Kind kind : ProjectCheck::kinds()) {
		QToolButton *fields = kind == ProjectCheck::Kind::TitleFieldsEmpty ? m_title_filled_tb
				: kind == ProjectCheck::Kind::TitleFieldsDiffer ? m_title_same_tb : nullptr;
		if (!fields) {
			check_options_layout -> addWidget(m_check_rule_cbs.value(kind));
			continue;
		}
			//What it looks at, beside the check it is for
		QHBoxLayout *check_layout = new QHBoxLayout();
		check_layout -> addWidget(m_check_rule_cbs.value(kind));
		check_layout -> addWidget(fields);
		check_layout -> addStretch();
		check_options_layout -> addLayout(check_layout);
	}
	main_layout0 -> addWidget(m_check_options_gb);
	main_layout0 -> addSpacing(10);

	QHBoxLayout* project_origin_layout0 = new QHBoxLayout();
	project_origin_layout0->addWidget(origin_label_);
	project_origin_layout0->addWidget(origin_cb_);
	project_origin_layout0->addStretch();
	main_layout0->addLayout(project_origin_layout0);
	main_layout0->addSpacing(10);

	QHBoxLayout* missing_layer_layout = new QHBoxLayout();
	missing_layer_layout->addWidget(m_missing_layer_label);
	missing_layer_layout->addWidget(m_missing_layer_policy_cb);
	missing_layer_layout->addWidget(m_missing_layer_fallback_cb);
	missing_layer_layout->addStretch();
	main_layout0->addLayout(missing_layer_layout);
	main_layout0->addSpacing(10);

	setLayout(main_layout0);
	this -> setMinimumWidth(680);

}

/**
	@brief ProjectMainConfigPage::emitPaperPxPerMm
	Tell the pages of the dialog what a millimetre of paper is with the
	drawing scale and the module M shown, which are not the project's
	until applied: the paper sizes of the new folios follow them.
*/
void ProjectMainConfigPage::emitPaperPxPerMm()
{
	const QVariant scale = m_scale_cb -> currentData();
	const bool mm = scale.isValid()
			&& QETProject::scaleFromName(scale.toString()) == QETProject::Scale::Mm;
	const QVariant module = m_module_cb -> currentData();
	emit paperPxPerMmChanged(mm && module.isValid() && module.toDouble() > 0
			? QetUnits::pxPerMmFor(module.toDouble()) : 0);
}

/**
	@brief ProjectMainConfigPage::updateModuleEnabled
	The module M means something only in a project drawn to scale: the
	list is enabled when Millimetres is chosen, and the project can be
	edited.
*/
void ProjectMainConfigPage::updateModuleEnabled()
{
	const QVariant scale = m_scale_cb -> currentData();
	const bool mm = scale.isValid()
			&& QETProject::scaleFromName(scale.toString()) == QETProject::Scale::Mm;
	m_module_cb -> setEnabled(mm && m_project && !m_project -> isReadOnly());
	m_symbol_iso_widths_cb -> setEnabled(mm && m_project && !m_project -> isReadOnly());
}

/**
	Read properties from the edited project then fill widgets with them.
*/
void ProjectMainConfigPage::readValuesFromProject()
{
	title_value_ -> setText(m_project -> title());
		//The drawing standard has its own list, not a row of the table
	DiagramContext variables = m_project -> projectProperties();
	variables.remove(QStringLiteral("drawing_standard"));
	variables.remove(QETProject::drawingScaleKey());
	variables.remove(QETProject::drawingModuleKey());
	variables.remove(QETProject::wireTextsClearKey());
	m_wire_texts_clear_cb -> setChecked(m_project -> wireTextsClear());
	variables.remove(QETProject::symbolIsoWidthsKey());
		//The ISO 7200 document fields have their own boxes
	const QStringList document_keys = QETProject::documentFieldKeys();
	for (int i = 0 ; i < document_keys.count() ; ++i) {
		m_document_les.at(i) -> setText(variables.value(document_keys.at(i)).toString());
		variables.remove(document_keys.at(i));
	}
	for (const QString &key : variables.keys())
		if (CheckSettings::isCheckKey(key)
		    || WireNumberPattern::isKey(key)) variables.remove(key);
	project_variables_ -> setContext(variables);
		//A stored value this QElectroTech does not know shows as it is
		//typed, an entry without data, and stays unless another is chosen
	for (int i = m_drawing_standard_cb -> count() - 1 ; i > 2 ; --i)
		m_drawing_standard_cb -> removeItem(i);
	bool known = true;
	const auto standard = QETProject::drawingStandardFromName(m_project -> drawingStandardText(), &known);
	if (known) {
		m_drawing_standard_cb -> setCurrentIndex(qMax(0, m_drawing_standard_cb -> findData(
				QETProject::drawingStandardName(standard))));
	} else {
		m_drawing_standard_cb -> addItem(m_project -> drawingStandardText().trimmed());
		m_drawing_standard_cb -> setCurrentIndex(m_drawing_standard_cb -> count() - 1);
	}
	for (int i = m_scale_cb -> count() - 1 ; i > 1 ; --i)
		m_scale_cb -> removeItem(i);
	bool scale_known = true;
	const auto scale = QETProject::scaleFromName(m_project -> scaleText(), &scale_known);
	if (scale_known) {
		m_scale_cb -> setCurrentIndex(qMax(0, m_scale_cb -> findData(
				QETProject::scaleName(scale))));
	} else {
		m_scale_cb -> addItem(m_project -> scaleText().trimmed());
		m_scale_cb -> setCurrentIndex(m_scale_cb -> count() - 1);
	}
	for (int i = m_module_cb -> count() - 1 ; i >= QETProject::modulesMm().count() ; --i)
		m_module_cb -> removeItem(i);
	bool module_known = true;
	const qreal module = QETProject::moduleFromName(m_project -> moduleText(), &module_known);
	if (module_known) {
		m_module_cb -> setCurrentIndex(qMax(0, m_module_cb -> findData(module)));
	} else {
		m_module_cb -> addItem(m_project -> moduleText().trimmed());
		m_module_cb -> setCurrentIndex(m_module_cb -> count() - 1);
	}
	m_symbol_iso_widths_cb -> setChecked(m_project -> symbolIsoWidths());
	updateModuleEnabled();

	const ProjectUsageTracker &usage_tracker = m_project -> projectPropertiesHandler().usageTracker();
	const qint64 total_seconds = usage_tracker.secondsSpent();
	usage_value_ -> setText(tr("%1 h %2 min", "hours and minutes of time spent on a project")
							 .arg(total_seconds / 3600)
							 .arg((total_seconds % 3600) / 60));
	usage_enabled_cb_ -> setChecked(usage_tracker.isEnabled());

	const int wire_hops_index = wire_hops_cb_ -> findData(WireHops::toString(m_project -> wireHops()));
	wire_hops_cb_ -> setCurrentIndex(qMax(0, wire_hops_index));
	upright_symbol_texts_cb_ -> setChecked(m_project -> uprightSymbolTexts());
	m_designation_side_cb -> setChecked(m_project -> designationLeftOrAbove());
	m_contacts_iec_cb -> setChecked(m_project -> contactsIecWay());
	m_plant_location_cb -> setChecked(m_project -> plantAndLocationInherited());
	m_keep_wire_shapes_cb -> setChecked(m_project -> keepsWireShapes());
	m_wires_turn_at_terminals_cb -> setChecked(m_project -> wiresTurnAtTerminals());
	m_keep_wire_routes_cb -> setChecked(m_project -> keepsWireRoutes());
	const TextColors text_colors = m_project -> textColors();
	m_cable_designation_color_kpb -> setColor(TextColors::shown(text_colors.cable_designation));
	m_cable_texts_color_kpb -> setColor(TextColors::shown(text_colors.cable_texts));
	m_cable_cores_color_kpb -> setColor(TextColors::shown(text_colors.cable_cores));
	m_strip_label_color_kpb -> setColor(TextColors::shown(text_colors.strip_label));
	m_designation_display_cb -> setCurrentIndex(qMax(0, m_designation_display_cb -> findData(
			static_cast<int>(m_project -> designationDisplay()))));
	m_follow_device_types_cb -> setChecked(m_project -> followDeviceTypes());
	m_contacts_follow_id_cb -> setChecked(m_project -> contactsFollowId());
	chained_reports_cb_ -> setChecked(m_project -> chainedReports());
	m_bridges_join_cb -> setChecked(m_project -> bridgesJoinPotential());
	m_joined_one_circuit_cb -> setChecked(
				m_project -> joinedTerminalsOneCircuit());
	m_terminal_sides_cb -> setChecked(m_project -> terminalSides());
	if (m_project -> chainedReportsKey() == QETProject::ReportLinkKey::Function) {
		chained_key_function_rb_ -> setChecked(true);
	} else {
		chained_key_label_rb_ -> setChecked(true);
	}
	if (m_project -> terminalLabelSplit()) {
		terminal_label_split_rb_ -> setChecked(true);
	} else {
		terminal_label_combined_rb_ -> setChecked(true);
	}
	m_terminals_number_only_cb -> setChecked(m_project -> terminalsNumberOnly());
	m_terminals_number_only_cb -> setEnabled(terminal_label_split_rb_ -> isChecked());

	const int project_origin_index = origin_cb_->findData(ProjectOrigin::toString(m_project->origin()));
	origin_cb_->setCurrentIndex(qMax(0, project_origin_index));

	if (m_missing_layer_policy_cb && m_missing_layer_fallback_cb) {
		const DrawingLayers::Set &dlayers = m_project->drawingLayers();
		m_missing_layer_fallback_cb->clear();
		for (const auto &choice : DrawingLayers::availableLayerChoices(dlayers)) {
			const DrawingLayers::FixedKind fk = DrawingLayers::fixedKindOf(choice.first);
			if (fk == DrawingLayers::FixedKind::FrameAndTitleBlock ||
				fk == DrawingLayers::FixedKind::WireNumbers ||
				fk == DrawingLayers::FixedKind::SymbolTexts ||
				fk == DrawingLayers::FixedKind::CrossReferences) {
				continue;
			}
			const QString label = choice.second.isEmpty()
				? choice.first
				: QStringLiteral("%1 - %2").arg(choice.first, choice.second);
			m_missing_layer_fallback_cb->addItem(label, choice.first);
		}
		const int fb_idx = m_missing_layer_fallback_cb->findData(dlayers.missing_layer_fallback);
		if (fb_idx >= 0) m_missing_layer_fallback_cb->setCurrentIndex(fb_idx);

		const int pol_idx = m_missing_layer_policy_cb->findData(
			static_cast<int>(dlayers.missing_layer_policy));
		m_missing_layer_policy_cb->setCurrentIndex(qMax(0, pol_idx));
		const bool use_existing =
			dlayers.missing_layer_policy == DrawingLayers::MissingLayerPolicy::UseExisting;
		m_missing_layer_fallback_cb->setVisible(use_existing);
		m_missing_layer_fallback_cb->setEnabled(use_existing && !m_project->isReadOnly());
	}

		//The rules that apply: the project's own or the application's
	const WiringRules::Settings wiring_rules = m_project -> wiringRules();
	{
		const QSignalBlocker blocker(use_application_rules_cb_);
		use_application_rules_cb_ -> setChecked(!wiring_rules.own);
	}
	max_wires_sb_ -> setValue(wiring_rules.max_wires);
	one_wire_per_report_cb_ -> setChecked(wiring_rules.one_wire_per_report);
	updateWiringRulesWidgets();

		//The options that apply: the project's own or the application's
	{
		const QSignalBlocker blocker(m_check_options_application_cb);
		m_check_options_application_cb -> setChecked(!CheckSettings::hasOwnOptions(m_project));
	}
	for (auto it = m_check_option_cbs.cbegin() ; it != m_check_option_cbs.cend() ; ++it)
		it.value() -> setChecked(CheckSettings::value(m_project, it.key()));
	updateCheckOptionsWidgets();
	for (auto it = m_check_rule_cbs.cbegin() ; it != m_check_rule_cbs.cend() ; ++it)
		it.value() -> setChecked(CheckSettings::ruleEnabled(m_project, it.key()));
	m_check_rules_touched.clear();
	for (TitleFieldsMenu *menu : {m_title_filled_menu, m_title_same_menu}) {
		menu -> fill(m_project);
		emit menu -> fieldsChanged();
	}
}

/**
	@brief ProjectMainConfigPage::updateCheckOptionsWidgets
	Enable the check options only when the project has its own.
*/
void ProjectMainConfigPage::updateCheckOptionsWidgets()
{
	const bool own = !m_check_options_application_cb -> isChecked();
	for (QCheckBox *check_box : std::as_const(m_check_option_cbs))
		check_box -> setEnabled(own);
}

/**
	@brief ProjectMainConfigPage::updateWiringRulesWidgets
	Enable the wiring rule fields only when they can change something: the
	master switch is on and the project sets its own rules.
*/
void ProjectMainConfigPage::updateWiringRulesWidgets()
{
		//The master switch wins over every project: say so rather than
		//let the user set a rule that does nothing.
	const bool master = WiringRules::masterEnabled();
	const bool own = master && !use_application_rules_cb_ -> isChecked();
	wiring_rules_off_label_ -> setVisible(!master);
	use_application_rules_cb_ -> setEnabled(master);
	max_wires_label_ -> setEnabled(own);
	max_wires_sb_ -> setEnabled(own);
	one_wire_per_report_cb_ -> setEnabled(own);
}

/**
	@brief ProjectMainConfigPage::resetUsageTracker
	Reset the accumulated "time spent on this project" counter to zero and
	refresh its displayed value. Applies immediately (not staged behind
	OK/Cancel like the other fields on this page), since it isn't
	destructive to any actual project content.
*/
void ProjectMainConfigPage::resetUsageTracker()
{
	m_project -> projectPropertiesHandler().usageTracker().resetSecondsSpent();
	m_project -> setModified(true);
	usage_value_ -> setText(tr("%1 h %2 min", "hours and minutes of time spent on a project").arg(0).arg(0));
}

/**
	Set the content of this page read only if the project is read only,
	editable if the project is editable.
*/
void ProjectMainConfigPage::adjustReadOnly()
{
	bool is_read_only = m_project -> isReadOnly();
	title_value_ -> setReadOnly(is_read_only);
	for (QLineEdit *le : std::as_const(m_document_les))
		le -> setReadOnly(is_read_only);
	usage_enabled_cb_ -> setDisabled(is_read_only);
	usage_reset_pb_ -> setDisabled(is_read_only);
	wire_hops_cb_ -> setDisabled(is_read_only);
	upright_symbol_texts_cb_ -> setDisabled(is_read_only);
	m_designation_side_cb -> setDisabled(is_read_only);
	m_contacts_iec_cb -> setDisabled(is_read_only);
	m_plant_location_cb -> setDisabled(is_read_only);
	m_keep_wire_shapes_cb -> setDisabled(is_read_only);
	m_wires_turn_at_terminals_cb -> setDisabled(is_read_only);
	m_keep_wire_routes_cb -> setDisabled(is_read_only);
	m_text_colors_gb -> setDisabled(is_read_only);
	m_designation_display_cb -> setDisabled(is_read_only);
	m_drawing_standard_cb -> setDisabled(is_read_only);
	m_wire_texts_clear_cb -> setDisabled(is_read_only);
	updateWireTextsIecEnabled();
	m_scale_cb -> setDisabled(is_read_only);
	updateModuleEnabled();
	m_follow_device_types_cb -> setDisabled(is_read_only);
	m_contacts_follow_id_cb -> setDisabled(is_read_only);
	chained_reports_cb_ -> setDisabled(is_read_only);
	m_bridges_join_cb -> setDisabled(is_read_only);
	m_joined_one_circuit_cb -> setDisabled(is_read_only);
	m_terminal_sides_cb -> setDisabled(is_read_only);
	chained_key_gb_ -> setDisabled(is_read_only || !(chained_reports_cb_ -> isChecked()));
	terminal_label_gb_ -> setDisabled(is_read_only);
	wiring_rules_gb_ -> setDisabled(is_read_only);
	m_check_options_gb -> setDisabled(is_read_only);
	origin_cb_->setDisabled(is_read_only);
	if (m_missing_layer_policy_cb) m_missing_layer_policy_cb->setDisabled(is_read_only);
	if (m_missing_layer_fallback_cb) {
		const bool use_existing = m_missing_layer_policy_cb &&
			static_cast<DrawingLayers::MissingLayerPolicy>(m_missing_layer_policy_cb->currentData().toInt())
			== DrawingLayers::MissingLayerPolicy::UseExisting;
		m_missing_layer_fallback_cb->setDisabled(is_read_only || !use_existing);
	}
}

//######################################################################################//

/**
	@brief ProjectAutoNumConfigPage::ProjectAutoNumConfigPage
	Default constructor
	@param project : project to edit
	@param parent : parent widget
*/
ProjectAutoNumConfigPage::ProjectAutoNumConfigPage (QETProject *project,
						    QWidget *parent) :
	ProjectConfigPage(project, parent)
{
	// Follow the same contract ProjectMainConfigPage's constructor does --
	// init() is documented to be the thing a subclass constructor calls
	// (see ProjectConfigPage::init()'s doc comment). Calling the pieces
	// individually here used to skip both initLayout() and adjustReadOnly(),
	// and called readValuesFromProject() even when m_project was null.
	// buildConnections() itself is invoked from the end of initWidgets()
	// below, in the same relative position it held here.
	init();
}

/**
	@brief ProjectAutoNumConfigPage::title
	Title of this config page
	@return
*/
QString ProjectAutoNumConfigPage::title() const
{
	return tr("Auto Numbering");
}

/**
	@brief ProjectAutoNumConfigPage::icon
	Icon of this config pafe
	@return
*/
QIcon ProjectAutoNumConfigPage::icon() const
{
	return QIcon (QET::Icons::AutoNum);
}

/**
	@brief ProjectAutoNumConfigPage::applyProjectConf
	Save what this page has to save when the window is confirmed.
	The cable rule is written from here as well as by its own Apply
	button: the cable tool asks the project for that rule the moment
	he tries to draw a cable, so filling it in and confirming this
	window only to be asked once more would be a surprise. A rule he
	has not finished filling in is left alone, and a page he has not
	touched leaves the project exactly as it was.
*/
void ProjectAutoNumConfigPage::applyProjectConf()
{
	if (m_saw_cable && m_saw_cable->isModified() && m_saw_cable->isValid()) {
		saveContextCable();
	}
}

namespace {
/**
	A tab of a numbering list over a table of the folios which follow the
	numbering shown
*/
QWidget *schemeTab(SelectAutonumW *saw, QGroupBox *&box, QTableWidget *&table)
{
	auto *tab = new QWidget();
	auto *layout = new QVBoxLayout(tab);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(saw);

	box = new QGroupBox(tab);
	auto *box_layout = new QVBoxLayout(box);
	table = new QTableWidget(0, 2, box);
	table->setHorizontalHeaderLabels({QObject::tr("Sheet"), QObject::tr("Title")});
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->verticalHeader()->setVisible(false);
	table->horizontalHeader()->setStretchLastSection(true);
	table->setAlternatingRowColors(true);
	box_layout->addWidget(table);
	layout->addWidget(box, 1);
	return tab;
}
} // namespace

/**
	@brief ProjectAutoNumConfigPage::initWidgets
	Init some widget of this page
*/
void ProjectAutoNumConfigPage::initWidgets()
{
	QTabWidget *tab_widget = new QTabWidget(this);
	m_tab_widget = tab_widget;
	
		//Management tab
	m_amw = new AutoNumberingManagementW(project());
	tab_widget->addTab(m_amw, tr("Management"));
	
		//Conductor tab
	m_saw_conductor = new SelectAutonumW(1);
	m_saw_conductor->setExplicitNaming();
	tab_widget->addTab(schemeTab(m_saw_conductor, m_conductor_users_box, m_conductor_users), tr("Conductors"));
	
		//Element tab
	m_saw_element = new SelectAutonumW(0);
	m_saw_element->setExplicitNaming();
	auto *element_tab = new QWidget(this);
	auto *element_layout = new QVBoxLayout(element_tab);
	element_layout->setContentsMargins(0, 0, 0, 0);
	element_layout->addWidget(m_saw_element);

		//The elements which follow the numbering shown: what an edit or a
		//renumbering would touch, and which of them stop it
	m_element_users_box = new QGroupBox(element_tab);
	auto *users_layout = new QVBoxLayout(m_element_users_box);
	m_element_users = new QTableWidget(0, 5, m_element_users_box);
	m_element_users->setHorizontalHeaderLabels({tr("No."), tr("Name"), tr("Sheet"), tr("Element"), tr("Frozen")});
	m_element_users->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_element_users->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_element_users->verticalHeader()->setVisible(false);
	m_element_users->horizontalHeader()->setStretchLastSection(true);
	m_element_users->setAlternatingRowColors(true);
	users_layout->addWidget(m_element_users);
	m_assign_number_pb = new QPushButton(tr("Assign a free number…"), m_element_users_box);
	m_assign_number_pb->setToolTip(tr("Give the selected element a number nobody has: it keeps its "
									  "numbering, only its number changes."));
	m_assign_number_pb->setEnabled(false);
	users_layout->addWidget(m_assign_number_pb, 0, Qt::AlignLeft);
	connect(m_assign_number_pb, &QPushButton::clicked, this, &ProjectAutoNumConfigPage::assignFreeNumber);
	connect(m_element_users, &QTableWidget::itemSelectionChanged,
			this, &ProjectAutoNumConfigPage::updateAssignNumberButton);
	element_layout->addWidget(m_element_users_box, 1);
	tab_widget->addTab(element_tab, tr("Elements"));
	
		//Folio Tab
	m_saw_folio = new SelectAutonumW(2);
	m_saw_folio->setExplicitNaming();
	tab_widget->addTab(schemeTab(m_saw_folio, m_folio_users_box, m_folio_users), tr("Sheets"));

		//Cable tab: one rule only, so the row which lists the available
		//numberings stays hidden and there is nothing to choose between.
	m_saw_cable = new SelectAutonumW(3);
	m_saw_cable->setSingleRuleMode(true);
	tab_widget->addTab(m_saw_cable, tr("Cables"));
	
		//AutoNumbering Tab
	m_faw = new FolioAutonumberingW(project());
	tab_widget->addTab(m_faw, tr("Sheet Auto Numbering"));
	
	m_import_pb = new QPushButton(
				tr("Import from another project..."), this);
	m_import_pb->setToolTip(
				tr("Reuse the automatic numbering saved in "
				   "another project"));

	QHBoxLayout *button_layout = new QHBoxLayout();
	button_layout->addStretch();
	button_layout->addWidget(m_import_pb);

	QVBoxLayout *main_layout = new QVBoxLayout();
	main_layout->addWidget(tab_widget);
	main_layout->addLayout(button_layout);
	setLayout(main_layout);

	buildConnections();
}

/**
	@brief ProjectAutoNumConfigPage::readValuesFromProject
	Read value stored on project, and update display
*/
void ProjectAutoNumConfigPage::readValuesFromProject()
{
		// This is called again after an import, so start from an empty
		// combo box instead of appending a second copy of every name.
	m_saw_conductor->contextComboBox()->clear();
	m_saw_element->contextComboBox()->clear();
	m_saw_folio->contextComboBox()->clear();
	m_saw_cable->contextComboBox()->clear();

		//Conductor Tab
	refreshSchemes(SchemeKind::Conductor, m_project->conductorCurrentAutoNum());
	
		//Element Tab
	refreshElementSchemes(m_project->elementCurrentAutoNum());
	
		//Folio Tab
	refreshSchemes(SchemeKind::Folio, QString());   //and the folio autonumbering tab

		//Cable tab: the rule goes straight into the editor, since with the
		//row of available numberings hidden he can never pick it out of
		//the combo box himself. With no rule at all the editor shows an
		//empty one to fill in, exactly like a numbering which has just
		//been opened for the first time.
	const QStringList strlk(m_project->cableAutoNum().keys());
	m_saw_cable->contextComboBox()->addItems(strlk);
	const QString cable_rule = m_project->cableCurrentAutoNum();
	const bool cable_rule_ok = !cable_rule.isEmpty()
			&& !m_project->cableAutoNum(cable_rule).isEmpty();
	if (cable_rule_ok) {
		m_saw_cable->setContext(m_project->cableAutoNum(cable_rule));
	} else {
		m_saw_cable->setContext(NumerotationContext());
	}
		//The button which takes the rule away is only worth showing when
		//there is one, and only clickable when the project allows changes.
	m_saw_cable->setRuleRemovable(cable_rule_ok && !m_project->isReadOnly());
}

/**
	@brief ProjectAutoNumConfigPage::adjustReadOnly
	set this config page disable if project is read only
*/
void ProjectAutoNumConfigPage::adjustReadOnly()
{
	if (m_import_pb && m_project) {
		m_import_pb->setDisabled(m_project->isReadOnly());
	}
		//The button which takes the cable numbering rule away does the
		//same thing as the import button: nothing while the project
		//cannot be written.
	if (m_saw_cable && m_project) {
		const QString title = m_project->cableCurrentAutoNum();
		m_saw_cable->setRuleRemovable(!m_project->isReadOnly()
									  && !title.isEmpty()
									  && !m_project->cableAutoNum(title).isEmpty());
	}
}

/**
	@brief ProjectAutoNumConfigPage::buildConnections
	setup some connections
*/
void ProjectAutoNumConfigPage::buildConnections()
{
		//Management Tab
	connect(m_amw, &AutoNumberingManagementW::applyPressed, this, &ProjectAutoNumConfigPage::applyManagement);

		//Conductor Tab
	connect(m_saw_conductor, &SelectAutonumW::applyPressed,  this, &ProjectAutoNumConfigPage::saveContextConductor);
	connect(m_saw_conductor, &SelectAutonumW::removeClicked, this, &ProjectAutoNumConfigPage::removeContextConductor);
	connect(m_saw_conductor, &SelectAutonumW::newClicked,    this, &ProjectAutoNumConfigPage::newContextConductor);
	connect(m_saw_conductor, &SelectAutonumW::renameClicked, this, &ProjectAutoNumConfigPage::renameContextConductor);
	connect(m_saw_conductor->contextComboBox(), &QComboBox::textActivated, this, &ProjectAutoNumConfigPage::updateContextConductor);

		//Element Tab
	connect(m_saw_element, &SelectAutonumW::applyPressed,  this, &ProjectAutoNumConfigPage::saveContextElement);
	connect(m_saw_element, &SelectAutonumW::removeClicked, this, &ProjectAutoNumConfigPage::removeContextElement);
	connect(m_saw_element, &SelectAutonumW::newClicked,    this, &ProjectAutoNumConfigPage::newContextElement);
	connect(m_saw_element, &SelectAutonumW::renameClicked, this, &ProjectAutoNumConfigPage::renameContextElement);
	connect(m_saw_element->contextComboBox(), &QComboBox::textActivated, this, &ProjectAutoNumConfigPage::updateContextElement);

		//Folio Tab
	connect(m_saw_folio, &SelectAutonumW::applyPressed,  this, &ProjectAutoNumConfigPage::saveContextFolio);
	connect(m_saw_folio, &SelectAutonumW::removeClicked, this, &ProjectAutoNumConfigPage::removeContextFolio);
	connect(m_saw_folio, &SelectAutonumW::newClicked,    this, &ProjectAutoNumConfigPage::newContextFolio);
	connect(m_saw_folio, &SelectAutonumW::renameClicked, this, &ProjectAutoNumConfigPage::renameContextFolio);
	connect(m_saw_folio->contextComboBox(), &QComboBox::textActivated, this, &ProjectAutoNumConfigPage::updateContextFolio);

		//Cable tab: one rule, so there is no name to pick in the hidden
		//combo box -- applying always writes the single rule.
	connect(m_saw_cable, &SelectAutonumW::applyPressed,  this, &ProjectAutoNumConfigPage::saveContextCable);
	connect(m_saw_cable, &SelectAutonumW::removeClicked, this, &ProjectAutoNumConfigPage::removeContextCable);

		//	Auto Folio Numbering
	connect(m_faw, &FolioAutonumberingW::applyPressed, this, &ProjectAutoNumConfigPage::applyAutoNum);

		//Import from another project
	connect(m_import_pb, &QPushButton::clicked, this, &ProjectAutoNumConfigPage::importFromProject);
}

/**
	@brief ProjectAutoNumConfigPage::updateContext_conductor
	Display the current selected context for conductor
	@param str : key of context stored in project
*/
void ProjectAutoNumConfigPage::updateContextConductor(const QString& str) {
	m_saw_conductor->setContext(AutoNumSchemeCommand::contextOf(m_project, SchemeKind::Conductor, str));
	refreshSchemeUsers(SchemeKind::Conductor);
}
void ProjectAutoNumConfigPage::updateContextFolio(const QString& str) {
	m_saw_folio->setContext(AutoNumSchemeCommand::contextOf(m_project, SchemeKind::Folio, str));
	refreshSchemeUsers(SchemeKind::Folio);
	m_faw->setAutoNumSelected(str);
}

/**
	@brief ProjectAutoNumConfigPage::updateContextElement
	Display the current selected context for element
	@param str : key of context stored in project
*/
void ProjectAutoNumConfigPage::updateContextElement(const QString& str)
{
	if (str.isEmpty() || !m_project->elementAutoNum().contains(str))
	{
		m_saw_element->setContext(NumerotationContext());
	}
	else
	{
		m_saw_element->setContext(m_project->elementAutoNum(str));
	}
	refreshElementUsers();
}

/**
	@brief ProjectAutoNumConfigPage::refreshElementUsers
	List, in folio and position order, the elements which follow the
	element numbering shown, with their label and whether it is frozen.
*/
void ProjectAutoNumConfigPage::refreshElementUsers()
{
	if (!m_element_users || !m_element_users_box) {
		return;
	}
	const QString title = m_saw_element->contextComboBox()->currentText();
	QVector<Element *> users = m_project->elementsUsingElementAutoNum(title);
	std::sort(users.begin(), users.end(),
			  [](Element *a, Element *b) { return comparPos(a, b); });

		//With a single sequence of numbers the elements are listed by number,
		//and the numbers no element has between the lowest and the highest
		//are shown too: where an element was deleted or given another number
	using Support = ElementAutoNumSchemeCommand::NumberSupport;
	const Support support = m_project->elementAutoNum().contains(title)
			? ElementAutoNumSchemeCommand::numberSupport(m_project->elementAutoNum().value(title))
			: Support();
	struct Entry {
		int number = 0;
		int to = 0;               ///< the end of a range of free numbers
		Element *element = nullptr;
	};
	QVector<Entry> entries;
	QVector<Entry> unnumbered;
	for (Element *el : std::as_const(users)) {
		const auto number = support.supported ? ElementAutoNumSchemeCommand::numberOf(support, el)
											  : std::nullopt;
		if (support.supported && !number) {
			unnumbered << Entry{0, 0, el};
		} else {
			entries << Entry{number.value_or(0), 0, el};
		}
	}
	if (support.supported) {
		for (const auto &gap : ElementAutoNumSchemeCommand::gapRanges(m_project, title)) {
			entries << Entry{gap.from, gap.to, nullptr};
		}
		std::stable_sort(entries.begin(), entries.end(),
						 [](const Entry &a, const Entry &b) { return a.number < b.number; });
		entries += unnumbered;
	}

	int frozen = 0;
	int gaps = 0;
	m_element_users->setRowCount(0);
	m_element_rows.clear();
	for (const Entry &entry : std::as_const(entries))
	{
		const int row = m_element_users->rowCount();
		m_element_users->insertRow(row);
		m_element_rows << QPointer<Element>(entry.element);

		QStringList cells;
		if (entry.element)
		{
			const bool is_frozen = entry.element->isFreezeLabel();
			if (is_frozen) ++frozen;
			const auto number = support.supported ? ElementAutoNumSchemeCommand::numberOf(support, entry.element)
												  : std::nullopt;
			cells = QStringList{
				number ? QString::number(*number) : QString(),
				entry.element->elementInformations().value(QStringLiteral("label")).toString(),
				entry.element->diagram() ? QString::number(entry.element->diagram()->folioIndex() + 1) : QString(),
				entry.element->name(),
				is_frozen ? tr("frozen") : QString()};
		}
		else
		{
			++gaps;
			cells = QStringList{
				entry.to > entry.number ? QStringLiteral("%1 – %2").arg(entry.number).arg(entry.to)
										: QString::number(entry.number),
				tr("— free —"), QString(),
				tr("no element has this number (deleted or renumbered)"), QString()};
		}
		for (int column = 0 ; column < cells.size() ; ++column) {
			auto *item = new QTableWidgetItem(cells.at(column));
			if (!entry.element) {
				QFont font = item->font();
				font.setItalic(true);
				item->setFont(font);
				item->setForeground(QBrush(Qt::gray));
			}
			m_element_users->setItem(row, column, item);
		}
	}
	m_element_users->setColumnHidden(0, !support.supported);
	m_element_users->resizeColumnsToContents();
	m_element_users_box->setTitle(
				users.isEmpty()
				? tr("No element follows this numbering")
				: tr("%n elements follow this numbering, %1 with a frozen name", "", users.size())
				  .arg(frozen)
				  + (gaps ? tr("; %n numbers without an element", "", gaps) : QString()));
	updateAssignNumberButton();
}

/**
	@brief ProjectAutoNumConfigPage::updateAssignNumberButton
	The button which gives an element a free number needs an element row
	selected, in a numbering whose numbers are one sequence.
*/
void ProjectAutoNumConfigPage::updateAssignNumberButton()
{
	if (!m_assign_number_pb) {
		return;
	}
	const int row = m_element_users->currentRow();
	const Element *element = row >= 0 ? m_element_rows.value(row).data() : nullptr;
	const QString title = m_saw_element->contextComboBox()->currentText();
	const bool supported = m_project->elementAutoNum().contains(title)
			&& ElementAutoNumSchemeCommand::numberSupport(m_project->elementAutoNum().value(title)).supported;
	m_assign_number_pb->setEnabled(element && supported && !m_project->isReadOnly());
	m_assign_number_pb->setToolTip(
				!supported
				? tr("This numbering has several numbers (or one number per sheet): one "
					 "cannot be chosen by hand.")
				: tr("Give the selected element a number nobody has: it keeps its "
					 "numbering, only its number changes."));
}

/**
	@brief ProjectAutoNumConfigPage::assignFreeNumber
	Give the element selected in the table a free number, chosen in the list
	of those which are, each with the label it would give. The element keeps
	following the numbering. One undo step.
*/
void ProjectAutoNumConfigPage::assignFreeNumber()
{
	const int row = m_element_users->currentRow();
	Element *element = row >= 0 ? m_element_rows.value(row).data() : nullptr;
	const QString title = m_saw_element->contextComboBox()->currentText();
	const QString caption = tr("Assign a free number");
	if (!element || m_project->isReadOnly()) {
		return;
	}
	if (element->isFreezeLabel()) {
		QMessageBox::information(this, caption,
								 tr("This element's name is frozen: unfreeze it first."));
		return;
	}
	const QList<int> numbers = ElementAutoNumSchemeCommand::freeNumbers(m_project, title, element);
	if (numbers.isEmpty()) {
		QMessageBox::information(this, caption, tr("No number is free."));
		return;
	}
	QStringList items;
	for (int n : numbers) {
		items << tr("%1  →  %2").arg(n).arg(ElementAutoNumSchemeCommand::labelForNumber(
												m_project, title, element, n));
	}
	bool ok = false;
	const QString chosen = QInputDialog::getItem(
				this, caption,
				tr("Free number for element “%1” (%2):")
				.arg(element->elementInformations().value(QStringLiteral("label")).toString(), element->name()),
				items, 0, false, &ok);
	if (!ok) {
		return;
	}
	QString problem;
	auto *cmd = ElementAutoNumSchemeCommand::assignNumber(
				m_project, element, numbers.at(items.indexOf(chosen)), &problem);
	if (!cmd) {
		QMessageBox::warning(this, caption, problem);
		return;
	}
	m_project->undoStack()->push(cmd);
	updateContextElement(title);   // the counter may have moved; lists the elements again
}

/**
	@brief ProjectAutoNumConfigPage::refreshElementSchemes
	Fill the list of element numberings from the project and show
	@p selected, or the first one if there is no such numbering
*/
void ProjectAutoNumConfigPage::refreshElementSchemes(const QString &selected)
{
	QComboBox *cb = m_saw_element->contextComboBox();
	const QSignalBlocker blocker(cb);
	cb->clear();
	QStringList titles(m_project->elementAutoNum().keys());
	titles.sort(Qt::CaseInsensitive);
	cb->addItems(titles);
	const int index = cb->findText(selected);
	cb->setCurrentIndex(index >= 0 ? index : 0);
	updateContextElement(cb->currentText());
}

/**
	@brief ProjectAutoNumConfigPage::askElementSchemeName
	Ask the user for the name of an element numbering until it is an
	acceptable one or the user gives up.
	@param title : title of the dialog
	@param name : name proposed first
	@param ignored_title : the numbering being renamed, if any
	@return the name, empty if the user cancelled
*/
QString ProjectAutoNumConfigPage::askElementSchemeName(const QString &title,
													   QString name,
													   const QString &ignored_title)
{
	for (;;)
	{
		bool ok = false;
		name = QInputDialog::getText(this, title, tr("Numbering name:"),
									 QLineEdit::Normal, name, &ok);
		if (!ok) {
			return QString();
		}
		const QString problem = ElementAutoNumSchemeCommand::nameProblem(
									m_project, name, ignored_title);
		if (problem.isEmpty()) {
			return QETProject::normalizedAutoNumName(name);
		}
		QMessageBox::warning(this, title, problem);
	}
}

/**
	@brief ProjectAutoNumConfigPage::pushElementSchemeCommand
	Push @p cmd on the project's undo stack, after the user agreed when it
	changes the label of elements.
	@return true if pushed; @p cmd is deleted otherwise
*/
bool ProjectAutoNumConfigPage::pushElementSchemeCommand(ElementAutoNumSchemeCommand *cmd)
{
	if (!cmd) {
		return false;
	}
	if (const int changed = cmd->changedElementCount())
	{
		if (!RenumberPreviewDialog::confirm(
					this,
					tr("Modify numbering"),
					tr("%n elements follow this numbering and will change "
					   "formula and name.", "", changed),
					cmd->changes(), {})) {
			delete cmd;
			return false;
		}
	}
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief ProjectAutoNumConfigPage::newContextElement
	Create an element numbering under a name asked to the user, with a
	default definition, and show it to be defined.
*/
void ProjectAutoNumConfigPage::newContextElement()
{
	if (m_project->isReadOnly()) {
		return;
	}
	const QString name = askElementSchemeName(tr("New numbering"),
											  QString(), QString());
	if (name.isEmpty()) {
		return;
	}
	m_saw_element->setContext(NumerotationContext());
	if (pushElementSchemeCommand(ElementAutoNumSchemeCommand::create(
									 m_project, name,
									 m_saw_element->toNumContext(),
									 QUuid(), false))) {
		refreshElementSchemes(name);
	}
}

/**
	@brief ProjectAutoNumConfigPage::renameContextElement
	Rename the shown element numbering; the elements following it keep
	following it.
*/
void ProjectAutoNumConfigPage::renameContextElement()
{
	const QString old_title = m_saw_element->contextComboBox()->currentText();
	if (m_project->isReadOnly() || !m_project->elementAutoNum().contains(old_title)) {
		return;
	}
	const QString name = askElementSchemeName(tr("Rename numbering"),
											  old_title, old_title);
	if (name.isEmpty() || name == old_title) {
		return;
	}
	if (pushElementSchemeCommand(ElementAutoNumSchemeCommand::edit(
									 m_project, old_title, name,
									 m_project->elementAutoNum(old_title),
									 false))) {
		refreshElementSchemes(name);
	}
}

/**
	@brief ProjectAutoNumConfigPage::saveContextElement
	Save the current displayed Element formula in project
*/
void ProjectAutoNumConfigPage::saveContextElement()
{
	if (m_project->isReadOnly()) {
		return;
	}
	const QString title = m_saw_element->contextComboBox()->currentText();
	ElementAutoNumSchemeCommand *cmd = nullptr;
	QString shown = title;
	if (!m_project->elementAutoNum().contains(title))
	{
			//No numbering yet: the definition needs a name
		shown = askElementSchemeName(tr("New numbering"),
									 QString(), QString());
		if (shown.isEmpty()) {
			return;
		}
		cmd = ElementAutoNumSchemeCommand::create(
				  m_project, shown, m_saw_element->toNumContext());
	}
	else
	{
		const NumerotationContext wanted = m_saw_element->toNumContext();
		if (const int frozen = ElementAutoNumSchemeCommand::editBlockedBy(
					m_project, title, wanted).size())
		{
			QMessageBox::warning(
						this, tr("Modify numbering"),
						tr("The “%1” numbering cannot be modified: %n elements with a "
						   "frozen name follow it.\n"
						   "Unfreeze them first (see the list), or just rename the "
						   "numbering.", "", frozen).arg(title));
			refreshElementSchemes(title);   //Back to the definition the project has
			return;
		}
			//A counter put back on numbers in use: the next elements skip them
		if (!CounterWarning::confirm(this, m_project, title, wanted))
		{
			refreshElementSchemes(title);   //Back to the definition the project has
			return;
		}
		cmd = ElementAutoNumSchemeCommand::edit(
				  m_project, title, title, wanted);
	}
	if (pushElementSchemeCommand(cmd)) {
		refreshElementSchemes(shown);
	}
}

/**
	@brief ProjectAutoNumConfigPage::saveContextCable
	Save the cable numbering rule into the project.

	There is one rule only, and it has no name the user could have typed
	(the row which holds those names is hidden): it always goes in under
	the fixed name, and it is the rule in use from the moment it exists.
*/
void ProjectAutoNumConfigPage::saveContextCable()
{
	if (!m_project || m_project->isReadOnly()) return;

	const QString title = QETProject::cableAutoNumRuleName();
	m_project->addCableAutoNum(title, m_saw_cable->toNumContext());
	m_project->setCurrentCableAutoNum(title);

		//Keep the hidden combo box in step with what the project holds,
		//so the next reading of this page shows the rule just saved.
	if (m_saw_cable->contextComboBox()->findText(title) == -1) {
		m_saw_cable->contextComboBox()->addItem(title);
	}
	m_saw_cable->contextComboBox()->setCurrentText(title);
		//There is a rule now, so there is something to take away again.
	m_saw_cable->setRuleRemovable(true);
		//This is applied straight away rather than at the end of the
		//window, so the project has to say so itself: otherwise the rule
		//would be dropped by a Cancel which comes after it.
	m_project->setModified(true);
}

/**
	@brief ProjectAutoNumConfigPage::removeContextCable
	Take the cable numbering rule out of the project. The project then
	numbers its cables by no rule at all -- they are called W until one
	is defined again -- and the cable tool asks once more whether one
	should be defined.
*/
void ProjectAutoNumConfigPage::removeContextCable()
{
	if (!m_project || m_project->isReadOnly()) return;

	const QString title = m_project->cableCurrentAutoNum();
	if (title.isEmpty()) return;

	m_project->removeCableAutoNum(title);
	const int idx = m_saw_cable->contextComboBox()->findText(title);
	if (idx != -1) {
		m_saw_cable->contextComboBox()->removeItem(idx);
	}
	m_saw_cable->contextComboBox()->setCurrentText(QString());
	m_saw_cable->setContext(NumerotationContext());
		//No rule left, so the button which takes one away goes too. And
		//having just taken the rule away means numbering cables by hand
		//again: the question of defining one comes back the next time a
		//cable is drawn, so it is not held back in this project any more.
	m_saw_cable->setRuleRemovable(false);
	m_project->setCableAskNumbering(true);
	m_project->setModified(true);
}

/**
	@brief ProjectAutoNumConfigPage::importFromProject
	Read the automatic numbering rules stored in another .qet project and
	copy the ones the user selects into this project.

	The source file is parsed as plain XML rather than opened as a
	QETProject: opening it would run the whole load path, including the
	modal dialog raised when the file was written by a different version
	of QElectroTech.
*/
void ProjectAutoNumConfigPage::importFromProject()
{
	if (!m_project || m_project->isReadOnly()) {
		return;
	}

	const QString path = QFileDialog::getOpenFileName(
				this,
				tr("Import numbering from a project"),
				m_project->currentDir(),
				QETProject::openFileFilter());
	if (path.isEmpty()) {
		return;
	}

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		QMessageBox::warning(this, tr("Import not possible"),
					 tr("Unable to open %1").arg(path));
		return;
	}

	QDomDocument doc;
	if (!QetContainer::readDocument(file.readAll(), &doc)) {
		QMessageBox::warning(this, tr("Import not possible"),
					 tr("%1 is not a valid QElectroTech project.")
					 .arg(QFileInfo(path).fileName()));
		return;
	}
	file.close();

	const QDomNodeList newdiagrams =
			doc.elementsByTagName(QStringLiteral("newdiagrams"));
	if (newdiagrams.isEmpty()) {
		QMessageBox::information(this, tr("No numbering"),
					 tr("This project does not contain any automatic numbering."));
		return;
	}
	const QDomElement root = newdiagrams.at(0).toElement();

		// tag of the group, tag of one entry, label shown to the user
	struct Category {
		QString group_tag;
		QString item_tag;
		QString label;
	};
	const QList<Category> categories {
		{QStringLiteral("conductors_autonums"),
		 QStringLiteral("conductor_autonum"), tr("Conductors")},
		{QStringLiteral("element_autonums"),
		 QStringLiteral("element_autonum"), tr("Elements")},
		{QStringLiteral("folio_autonums"),
		 QStringLiteral("folio_autonum"), tr("Sheets")}
	};

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Numbering to import"));
	QVBoxLayout *layout = new QVBoxLayout(&dialog);
	layout->addWidget(new QLabel(
				  tr("Numbering found in %1:")
				  .arg(QFileInfo(path).fileName()), &dialog));

	QListWidget *list = new QListWidget(&dialog);
	layout->addWidget(list);

		// NumerotationContext is not a QVariant type, so the list item
		// carries an index into this instead of the context itself.
	QList<NumerotationContext> contexts;
	for (int i = 0 ; i < categories.count() ; ++i)
	{
		const Category &category = categories.at(i);
		QDomElement group;
		for (QDomNode n = root.firstChild() ; !n.isNull() ; n = n.nextSibling()) {
			if (n.toElement().tagName() == category.group_tag) {
				group = n.toElement();
				break;
			}
		}
		if (group.isNull()) {
			continue;
		}

		for (QDomElement entry : QET::findInDomElement(group, category.item_tag))
		{
			const QString title = entry.attribute(QStringLiteral("title"));
			if (title.isEmpty()) {
				continue;
			}

			bool exists = false;
			switch (i) {
				case 0: exists = m_project->conductorAutoNum().contains(title); break;
				case 1: exists = !m_project->elementAutoNumNameClash(title).isEmpty(); break;
				default: exists = m_project->folioAutoNum().contains(title); break;
			}

			QListWidgetItem *item = new QListWidgetItem(
						exists ? tr("%1: %2 (already exists)")
							 .arg(category.label, title)
					       : QStringLiteral("%1 : %2")
							 .arg(category.label, title),
						list);
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(exists ? Qt::Unchecked : Qt::Checked);
			item->setData(Qt::UserRole, i);
			item->setData(Qt::UserRole + 1, title);
			item->setData(Qt::UserRole + 3, entry.attribute(QStringLiteral("id")));

			NumerotationContext nc;
			nc.fromXml(entry);
			item->setData(Qt::UserRole + 2, contexts.count());
			contexts << nc;
		}
	}

	if (contexts.isEmpty()) {
		QMessageBox::information(this, tr("No numbering"),
					 tr("This project does not contain any automatic numbering."));
		return;
	}

	QCheckBox *overwrite_cb = new QCheckBox(
				tr("Replace numbering with the same name"), &dialog);
	layout->addWidget(overwrite_cb);

	QDialogButtonBox *buttons = new QDialogButtonBox(
				QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

	int imported = 0, skipped = 0, conductors = 0, relabelled = 0, blocked = 0;
	m_project->undoStack()->beginMacro(tr("Import numberings"));
	for (int row = 0 ; row < list->count() ; ++row)
	{
		QListWidgetItem *item = list->item(row);
		if (item->checkState() != Qt::Checked) {
			continue;
		}

		const int category = item->data(Qt::UserRole).toInt();
		const QString title = item->data(Qt::UserRole + 1).toString();

		bool exists = false;
		switch (category) {
			case 0: exists = !AutoNumSchemeCommand::nameClash(m_project, SchemeKind::Conductor, title).isEmpty(); break;
			case 1: exists = !m_project->elementAutoNumNameClash(title).isEmpty(); break;
			default: exists = !AutoNumSchemeCommand::nameClash(m_project, SchemeKind::Folio, title).isEmpty(); break;
		}
		if (exists && !overwrite_cb->isChecked()) {
			++skipped;
			continue;
		}

		const NumerotationContext &nc =
				contexts.at(item->data(Qt::UserRole + 2).toInt());
		switch (category) {
			case 0:
			{
				const QString clash = AutoNumSchemeCommand::nameClash(m_project, SchemeKind::Conductor, title);
				auto *cmd = clash.isEmpty()
						? AutoNumSchemeCommand::create(m_project, SchemeKind::Conductor, title, nc)
						: AutoNumSchemeCommand::edit(m_project, SchemeKind::Conductor, clash, clash, nc);
				if (cmd) m_project->undoStack()->push(cmd);
				++conductors;
				break;
			}
			case 1:
			{
					//Undoable, and an existing numbering is edited, not
					//replaced: the elements following it follow the
					//imported definition. A new one keeps the id it has
					//in the other project when free here, so elements
					//pasted from there follow it too.
				const QString clash = m_project->elementAutoNumNameClash(title);
				if (!clash.isEmpty()
						&& !ElementAutoNumSchemeCommand::editBlockedBy(m_project, clash, nc).isEmpty()) {
						//Elements with a frozen label follow it: kept as it is
					++blocked;
					continue;
				}
				ElementAutoNumSchemeCommand *cmd = clash.isEmpty()
						? ElementAutoNumSchemeCommand::create(
							  m_project, title, nc,
							  QUuid(item->data(Qt::UserRole + 3).toString()), false)
						: ElementAutoNumSchemeCommand::edit(
							  m_project, clash, clash, nc, false);
				if (cmd) {
					relabelled += cmd->changedElementCount();
					m_project->undoStack()->push(cmd);
				}
				break;
			}
			default:
			{
				const QString clash = AutoNumSchemeCommand::nameClash(m_project, SchemeKind::Folio, title);
				auto *cmd = clash.isEmpty()
						? AutoNumSchemeCommand::create(m_project, SchemeKind::Folio, title, nc)
						: AutoNumSchemeCommand::edit(m_project, SchemeKind::Folio, clash, clash, nc);
				if (cmd) m_project->undoStack()->push(cmd);
				break;
			}
		}
		++imported;
	}
	m_project->undoStack()->endMacro();

	readValuesFromProject();
	if (conductors) {
		m_project->conductorAutoNumAdded();
	}

	QMessageBox::information(
				this, tr("Import complete"),
				(skipped ? tr("%1 numbering(s) imported, %2 "
						  "kept unchanged.")
					   .arg(imported).arg(skipped)
					 : tr("%1 numbering(s) imported.").arg(imported))
				+ (blocked ? QStringLiteral("\n")
							 + tr("%n numberings followed by elements with a frozen name were "
								  "not replaced.", "", blocked)
						   : QString())
				+ (relabelled ? QStringLiteral("\n")
								+ tr("%n elements changed formula.", "", relabelled)
							  : QString()));
}

/**
	@brief ProjectAutoNumConfigPage::removeContextElement
	Remove from project the current element numerotation context
*/
void ProjectAutoNumConfigPage::removeContextElement()
{
	const QString title = m_saw_element->contextComboBox()->currentText();
	if (m_project->isReadOnly() || !m_project->elementAutoNum().contains(title)) {
		return;
	}
	if (const int used = m_project->elementsUsingElementAutoNum(title).size())
	{
		QMessageBox::information(
					this, tr("Delete numbering"),
					tr("%n elements follow the “%1” numbering, so it cannot be "
					   "deleted.\n"
					   "Give them another numbering or a fixed name first.", "", used)
					.arg(title));
		return;
	}
	if (pushElementSchemeCommand(ElementAutoNumSchemeCommand::remove(m_project, title))) {
		refreshElementSchemes(m_project->elementCurrentAutoNum());
	}
}

/**
	@brief ProjectAutoNumConfigPage::saveContext_conductor
	Save the current displayed conductor context in project
*/
void ProjectAutoNumConfigPage::saveContextConductor()
{
	saveScheme(SchemeKind::Conductor);
}

/**
	@brief ProjectAutoNumConfigPage::saveContextFolio
	Apply the definition shown to the folio numbering shown
*/
void ProjectAutoNumConfigPage::saveContextFolio()
{
	saveScheme(SchemeKind::Folio);
}

/**
	@brief ProjectAutoNumConfigPage::applyAutoNum
	Apply auto folio numbering, New Folios or Selected Folios
*/
void ProjectAutoNumConfigPage::applyAutoNum()
{

	if (m_faw->newFolios){
		int foliosRemaining = m_faw->newFoliosNumber();
		emit (saveCurrentTbp());
		emit (setAutoNum(m_faw->autoNumSelected()));
		while (foliosRemaining > 0){
			project()->autoFolioNumberingNewFolios();
			foliosRemaining = foliosRemaining-1;
		}
		emit (loadSavedTbp());
	}
	else{
		QString autoNum   = m_faw->autoNumSelected();
		int fromFolio = m_faw->fromFolio();
		int toFolio   = m_faw->toFolio();
		m_project->autoFolioNumberingSelectedFolios(fromFolio,toFolio,autoNum);
	}
		//The numbering shown has gone on, unless it is being edited. The one
		//chosen to number the folios with stays chosen
	if (!m_saw_folio->isModified()) {
		m_saw_folio->setContext(AutoNumSchemeCommand::contextOf(
						m_project, SchemeKind::Folio,
						m_saw_folio->contextComboBox()->currentText()));
		refreshSchemeUsers(SchemeKind::Folio);
	}
}

/**
	@brief ProjectAutoNumConfigPage::applyAutoManagement
	Apply Management Options in Selected Folios
*/
void ProjectAutoNumConfigPage::applyManagement()
{
	//	int from;
	//	int to;
	//	//Apply to Entire Project
	//	if (m_amw->ui->m_apply_project_rb->isChecked()) {
	//		from = 0;
	//		to = project()->diagrams().size() - 1;
	//	}
	//	//Apply to selected Folios
	//	else {
	//		from =
	//m_amw->ui->m_from_folios_cb->itemData(m_amw->ui->m_from_folios_cb->currentIndex()).toInt();
	//		to =
	//m_amw->ui->m_to_folios_cb->itemData(m_amw->ui->m_to_folios_cb->currentIndex()).toInt();
	//	}

	//	//Conductor Autonumbering Update Policy
	//	//Allow Both Existent and New Conductors
	//	if (m_amw->ui->m_both_conductor_rb->isChecked()) {
	//		//Unfreeze Existent and New Conductors
	//		project()->freezeExistentConductorLabel(false, from,to);
	//		project()->freezeNewConductorLabel(false, from,to);
	//		project()->setFreezeNewConductors(false);
	//	}
	//	//Allow Only New
	//	else if (m_amw->ui->m_new_conductor_rb->isChecked()) {
	//		//Freeze Existent and Unfreeze New Conductors
	//		project()->freezeExistentConductorLabel(true, from,to);
	//		project()->freezeNewConductorLabel(false, from,to);
	//		project()->setFreezeNewConductors(false);
	//	}
	//	//Allow Only Existent
	//	else if (m_amw->ui->m_existent_conductor_rb->isChecked()) {
	//		//Freeze Existent and Unfreeze New Conductors
	//		project()->freezeExistentConductorLabel(false, from,to);
	//		project()->freezeNewConductorLabel(true, from,to);
	//		project()->setFreezeNewConductors(true);
	//	}
	//	//Disable
	//	else if (m_amw->ui->m_disable_conductor_rb->isChecked()) {
	//		//Freeze Existent and New Elements, Set Freeze Element Project Wide
	//		project()->freezeExistentConductorLabel(true, from,to);
	//		project()->freezeNewConductorLabel(true, from,to);
	//		project()->setFreezeNewConductors(true);
	//	}

	//	//Element Autonumbering Update Policy
	//	//Allow Both Existent and New Elements
	//	if (m_amw->ui->m_both_element_rb->isChecked()) {
	//		//Unfreeze Existent and New Elements
	//		project()->freezeExistentElementLabel(false, from,to);
	//		project()->freezeNewElementLabel(false, from,to);
	//		project()->setFreezeNewElements(false);
	//	}
	//	//Allow Only New
	//	else if (m_amw->ui->m_new_element_rb->isChecked()) {
	//		//Freeze Existent and Unfreeze New Elements
	//		project()->freezeExistentElementLabel(true, from,to);
	//		project()->freezeNewElementLabel(false, from,to);
	//		project()->setFreezeNewElements(false);
	//	}
	//	//Allow Only Existent
	//	else if (m_amw->ui->m_existent_element_rb->isChecked()) {
	//		//Freeze New and Unfreeze Existent Elements, Set Freeze Element
	//Project Wide 		project()->freezeExistentElementLabel(false, from,to);
	//		project()->freezeNewElementLabel(true, from,to);
	//		project()->setFreezeNewElements(true);
	//	}
	//	//Disable
	//	else if (m_amw->ui->m_disable_element_rb->isChecked()) {
	//		//Freeze Existent and New Elements, Set Freeze Element Project Wide
	//		project()->freezeExistentElementLabel(true, from,to);
	//		project()->freezeNewElementLabel(true, from,to);
	//		project()->setFreezeNewElements(true);
	//	}

	//	//Folio Autonumbering Status
	//	if (m_amw->ui->m_both_folio_rb->isChecked()) {

	//	}
	//	else if (m_amw->ui->m_new_folio_rb->isChecked()) {

	//	}
	//	else if (m_amw->ui->m_existent_folio_rb->isChecked()) {

	//	}
	//	else if (m_amw->ui->m_disable_folio_rb->isChecked()) {

	//	}
}

/**
	@brief ProjectAutoNumConfigPage::removeContext
	Remove from project the current conductor numerotation context
*/
void ProjectAutoNumConfigPage::removeContextConductor()
{
	removeScheme(SchemeKind::Conductor);
}

/**
	@brief ProjectAutoNumConfigPage::removeContextFolio
	Remove from project the folio numerotation context shown
*/
void ProjectAutoNumConfigPage::removeContextFolio()
{
	removeScheme(SchemeKind::Folio);
}

void ProjectAutoNumConfigPage::newContextConductor()    {newScheme(SchemeKind::Conductor);}
void ProjectAutoNumConfigPage::renameContextConductor() {renameScheme(SchemeKind::Conductor);}
void ProjectAutoNumConfigPage::newContextFolio()        {newScheme(SchemeKind::Folio);}
void ProjectAutoNumConfigPage::renameContextFolio()     {renameScheme(SchemeKind::Folio);}

SelectAutonumW *ProjectAutoNumConfigPage::sawFor(SchemeKind kind) const
{
	return kind == SchemeKind::Conductor ? m_saw_conductor : m_saw_folio;
}

/**
	@brief ProjectAutoNumConfigPage::refreshSchemes
	Fill the list of numberings of @p kind from the project and show
	@p selected, or the first one if there is no such numbering
*/
void ProjectAutoNumConfigPage::refreshSchemes(SchemeKind kind, const QString &selected)
{
	QComboBox *cb = sawFor(kind)->contextComboBox();
	{
		const QSignalBlocker blocker(cb);
		cb->clear();
		cb->addItems(AutoNumSchemeCommand::titles(m_project, kind));
		const int index = cb->findText(selected);
		cb->setCurrentIndex(index >= 0 ? index : 0);
	}
	sawFor(kind)->setContext(AutoNumSchemeCommand::contextOf(m_project, kind, cb->currentText()));
	refreshSchemeUsers(kind);
		//The numberings offered to number the folios with are the same, and
		//the one being set up here is the one to number them with
	if (kind == SchemeKind::Folio) {
		m_faw->setContext(AutoNumSchemeCommand::titles(m_project, kind), cb->currentText());
	}
}

/**
	@brief ProjectAutoNumConfigPage::refreshSchemeUsers
	List the folios which follow the numbering of @p kind shown
*/
void ProjectAutoNumConfigPage::refreshSchemeUsers(SchemeKind kind)
{
	QTableWidget *table = kind == SchemeKind::Conductor ? m_conductor_users : m_folio_users;
	QGroupBox *box = kind == SchemeKind::Conductor ? m_conductor_users_box : m_folio_users_box;
	if (!table || !box) {
		return;
	}
	const QString title = sawFor(kind)->contextComboBox()->currentText();
		//A folio numbering is named by the title blocks it numbered, whose
		//folio field holds the number since: they are what is listed
	const QList<Diagram *> users = AutoNumSchemeCommand::usersOf(
				m_project, kind, title, kind == SchemeKind::Folio);

	table->setRowCount(0);
	for (Diagram *d : users) {
		const int row = table->rowCount();
		table->insertRow(row);
		table->setItem(row, 0, new QTableWidgetItem(QString::number(d->folioIndex() + 1)));
		table->setItem(row, 1, new QTableWidgetItem(d->border_and_titleblock.title()));
	}
	table->resizeColumnsToContents();
	if (kind == SchemeKind::Folio) {
		box->setTitle(users.isEmpty()
					  ? tr("No sheet names this numbering")
					  : tr("%n sheets name this numbering", "", users.size()));
	} else {
		box->setTitle(users.isEmpty()
					  ? tr("No sheet follows this numbering")
					  : tr("%n sheets follow this numbering", "", users.size()));
	}
}

QString ProjectAutoNumConfigPage::askSchemeName(SchemeKind kind, const QString &title,
												QString name, const QString &ignored_title)
{
	for (;;)
	{
		bool ok = false;
		name = QInputDialog::getText(this, title, tr("Numbering name:"),
									 QLineEdit::Normal, name, &ok);
		if (!ok) {
			return QString();
		}
		const QString problem = AutoNumSchemeCommand::nameProblem(m_project, kind, name, ignored_title);
		if (problem.isEmpty()) {
			return QETProject::normalizedAutoNumName(name);
		}
		QMessageBox::warning(this, title, problem);
	}
}

/**
	@brief ProjectAutoNumConfigPage::newScheme
	Create a numbering under a name asked to the user, and show it to be defined.
*/
void ProjectAutoNumConfigPage::newScheme(SchemeKind kind)
{
	if (m_project->isReadOnly()) {
		return;
	}
	const QString name = askSchemeName(kind, tr("New numbering"), QString(), QString());
	if (name.isEmpty()) {
		return;
	}
	sawFor(kind)->setContext(NumerotationContext());
	if (auto *cmd = AutoNumSchemeCommand::create(m_project, kind, name,
												 sawFor(kind)->toNumContext(), true)) {
		m_project->undoStack()->push(cmd);
		refreshSchemes(kind, name);
	}
}

/**
	@brief ProjectAutoNumConfigPage::renameScheme
	Rename the numbering shown; the folios which follow it follow it under its new name.
*/
void ProjectAutoNumConfigPage::renameScheme(SchemeKind kind)
{
	const QString old_title = sawFor(kind)->contextComboBox()->currentText();
	if (m_project->isReadOnly() || !AutoNumSchemeCommand::contains(m_project, kind, old_title)) {
		return;
	}
	const QString name = askSchemeName(kind, tr("Rename numbering"), old_title, old_title);
	if (name.isEmpty() || name == old_title) {
		return;
	}
	if (auto *cmd = AutoNumSchemeCommand::edit(
				m_project, kind, old_title, name,
				AutoNumSchemeCommand::contextOf(m_project, kind, old_title))) {
		m_project->undoStack()->push(cmd);
		refreshSchemes(kind, name);
	}
}

/**
	@brief ProjectAutoNumConfigPage::saveScheme
	Give the numbering shown the definition shown; with no numbering yet,
	create one under a name asked to the user. A conductor numbering applied
	becomes the one new conductors take.
*/
void ProjectAutoNumConfigPage::saveScheme(SchemeKind kind)
{
	if (m_project->isReadOnly()) {
		return;
	}
	const QString title = sawFor(kind)->contextComboBox()->currentText();
	const NumerotationContext wanted = sawFor(kind)->toNumContext();
	QString shown = title;
	AutoNumSchemeCommand *cmd = nullptr;
	if (!AutoNumSchemeCommand::contains(m_project, kind, title))
	{
		shown = askSchemeName(kind, tr("New numbering"), QString(), QString());
		if (shown.isEmpty()) {
			return;
		}
		cmd = AutoNumSchemeCommand::create(m_project, kind, shown, wanted, true);
	}
	else
	{
		cmd = AutoNumSchemeCommand::edit(m_project, kind, title, title, wanted, true);
	}
	if (cmd) {
		m_project->undoStack()->push(cmd);
	}
	refreshSchemes(kind, shown);
}

/**
	@brief ProjectAutoNumConfigPage::removeScheme
	Remove the numbering shown, unless a folio still follows it
*/
void ProjectAutoNumConfigPage::removeScheme(SchemeKind kind)
{
	const QString title = sawFor(kind)->contextComboBox()->currentText();
	if (m_project->isReadOnly() || !AutoNumSchemeCommand::contains(m_project, kind, title)) {
		return;
	}
	if (const int used = AutoNumSchemeCommand::usersOf(m_project, kind, title).size())
	{
		QMessageBox::information(
					this, tr("Delete numbering"),
					tr("%n sheets follow the “%1” numbering, so it cannot be deleted.\n"
					   "Give them another numbering first.", "", used)
					.arg(title));
		return;
	}
	if (auto *cmd = AutoNumSchemeCommand::remove(m_project, kind, title)) {
		m_project->undoStack()->push(cmd);
		refreshSchemes(kind, kind == SchemeKind::Conductor ? m_project->conductorCurrentAutoNum() : QString());
	}
}

/**
	@brief ProjectAutoNumConfigPage::changeToTab
	@param i index
	Change to Selected Tab
*/
void ProjectAutoNumConfigPage::changeToTab(int i)
{
	if (m_tab_widget && i >= 0 && i < m_tab_widget->count()) {
		m_tab_widget->setCurrentIndex(i);
	}
}

/**
	@brief ProjectAutoNumConfigPage::changeToCableTab
	Show the cable tab -- the one the cable tool opens when it finds out
	that the project has no numbering rule yet.
*/
void ProjectAutoNumConfigPage::changeToCableTab()
{
		//Tabs in order : Management, Conductors, Elements, Folios, Cables
	changeToTab(4);
}

/**
	@brief ProjectMainConfigPage::updateWireTextsIecEnabled
	The texts of the existing wires can be moved to the IEC side when IEC
	is the standard in the list, in a project that can be edited
*/
void ProjectMainConfigPage::updateWireTextsIecEnabled()
{
	const bool iec = m_drawing_standard_cb -> currentData().toString()
			== QETProject::drawingStandardName(QETProject::DrawingStandard::Iec);
	m_wire_texts_iec_cb -> setEnabled(iec && m_project && !m_project -> isReadOnly());
	if (!m_wire_texts_iec_cb -> isEnabled())
		m_wire_texts_iec_cb -> setChecked(false);
}
