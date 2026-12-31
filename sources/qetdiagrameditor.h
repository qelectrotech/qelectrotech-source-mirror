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
#ifndef QET_DIAGRAM_EDITOR_H
#define QET_DIAGRAM_EDITOR_H

#include "SearchAndReplace/ui/searchandreplacewidget.h"
#include "dataBase/qetdbfile.h"
#include "dataBase/workingcopyrecovery.h"
#include "diagramcontext.h"
#include "projectlock.h"
#include "qetmainwindow.h"

#include <QActionGroup>
#include <QCloseEvent>
#include <QDir>
#include <QMdiArea>
#include <QPointer>
#include <QSignalMapper>
#include <QUndoGroup>
#include <memory>

class QToolButton;
class QLabel;

class QMdiSubWindow;
class QETProject;
class QETResult;
class ProjectView;
class ConductorColorToolButton;
class PotentialTypeToolButton;
class CustomElement;
class DiagramBgColorToolButton;
class Diagram;
class DiagramView;
class Element;
class ElementsPanelWidget;
class ElementsLocation;
class RecentFiles;
class DiagramPropertiesEditorDockWidget;
class ElementsCollectionWidget;
class ElementPickerPopup;
class CommandSearchPopup;
class AutoNumberingDockWidget;
class DeviceNavigatorDockWidget;
class CheckPanelDockWidget;
class CabinetLayoutDockWidget;
class PartsPanelDockWidget;
struct MaterialRecord;
class TerminalNumberingDialog;

class KAutoSaveFile;
/**
	This class represents the main window of the QElectroTech diagram editor and,
	ipso facto, the most important part of the QElectroTech user interface.
*/
class QETDiagramEditor : public QETMainWindow
{
	Q_OBJECT

        friend class TerminalStripEditorWindow;
        friend class LiveServer;
        friend class MacroRecorder;
        friend class PanelMenu;
	
	public:
			/// Warn about what lies outside the sheet (Settings > General)
		static bool warnsOutsideSheet();
		static void setWarnsOutsideSheet(bool on);
		static QStringList outsideSheetReport(const QList<Diagram *> &folios);
		static bool confirmOutsideSheet(QWidget *parent, const QList<Diagram *> &folios);
		static QString outsideSheetSaveHint(QETProject *project);
		QETDiagramEditor(
				const QStringList & = QStringList(),
				QWidget * = nullptr);
		~QETDiagramEditor() override;
		void                 closeEvent        (QCloseEvent *) override;
		QList<ProjectView *> openedProjects    () const;
		void                 addProjectView    (ProjectView *);
		bool                 openAndAddProject (const QString &, bool = true);
		enum class LockChoice {ReadOnly, OpenAnyway, Cancel};
		LockChoice           askAboutLock (const QString &, const ProjectLock::Holder &);
		QList<QString>       editedFiles       () const;
		ProjectView         *viewForFile       (const QString &) const;
		ProjectView *currentProjectView() const;
		QETProject *currentProject() const;
		void templateSaved(const ElementsLocation &location);
		bool drawGrid() const;
		void openBackupFiles (QList<KAutoSaveFile *> backup_files);
		void openWorkingCopies(const QList<WorkingCopyRecovery::LeftWorkingCopy> &copies);
			/// Start or stop checking while drawing, as the settings say,
			/// and show what it found
		void updateLiveCheck();

	  protected:
		bool event(QEvent *) override;
	private:
		bool offerToRecover(const QString &filepath, const QString &reason);
		QetDbFile::OutsideEdit askOutsideEdit(const QString &filepath, const QetDbFile::Repair &repair,
											   bool can_go_back);
		void tellRepair(QETProject *project);
		bool openAsRecovered(const QString &source, const QString &original);
		static QString recoveredPath(const QString &filepath, const QString &suffix);
		void reloadElementDrawings(QETProject *project, bool adopt_frame,
								   const QString &title, const QString &intro,
								   bool follow_moved_origin = false);
		// Declared first so it is initialised before any member whose
		// constructor may dispatch a Qt event calling event() (e.g. the
		// QActionGroup members below trigger QObject::setParent events).
		bool m_first_show = true;

		QETDiagramEditor(const QETDiagramEditor &);
		void setUpElementsPanel ();
		void setUpElementsCollectionWidget();
		void setUpUndoStack     ();
		void setUpSelectionPropertiesEditor();
		void setUpAutonumberingWidget();
		void setUpDeviceNavigatorDock();
		void setUpCheckPanelDock();
		void setUpCabinetLayoutDock();
		void updateCabinetLayoutDock();
		void setUpPartsPanelDock();
		void fillLiveCheckMenu();
		void fillUnfinishedMenu();
		void setUpActions       ();
		void setUpToolBar       ();
		void setUpMenu          ();
		
		bool addProject(QETProject *, bool = true);
			/**
				Checked while the cable tool is about to start, when the
				project has no numbering rule for its cables. He is then
				asked whether one should be defined now (the window which
				opens goes straight to the cable page of the automatic
				numbering) or not -- and having answered no, he is not
				asked again, whatever he draws from then on. A project
				which does number its cables is never asked at all, and
				one which lost the rule again is.
				@return true when the cable tool may start.
			*/
			bool cableNumberingGate(Diagram *diagram);
		DiagramView *currentDiagramView() const;
		Element *currentElement() const;
		ProjectView *findProject(DiagramView *) const;
		ProjectView *findProject(Diagram *) const;
		ProjectView *findProject(QETProject *) const;
		ProjectView *findProject(const QString &) const;
		QMdiSubWindow *subWindowForWidget(QWidget *) const;
		void updateUsageTrackersActiveState();
		void updateWindowModifiedState();
		void showOutsideSheetAfterSave(QETProject *project);

	signals:
		void syncElementsPanel();

	public slots:
		void save();
		void saveAs();
		bool newProject();
		bool newAutoConnectProject();
		bool newProjectFromTemplate();
		bool newProjectFromTemplateFile(const QString &path);
		bool openProject();
		bool openRecentFile(const QString &);
		bool closeProject(ProjectView *);
		bool closeProject(QETProject *);
		void zoomGroupTriggered      (QAction *action);
		void selectGroupTriggered    (QAction *action);
		void addItemGroupTriggered   (QAction *action);
		void selectionGroupTriggered (QAction *action);
		void alignGroupTriggered     (QAction *action);
		void arrangeBranches         (Diagram *diagram, bool spread);
		void separateWires           (Diagram *diagram);
		void rowColumnGroupTriggered (QAction *action);
		void slot_updateActions();
		void updateZoomLabel();
		void updateItemInfo();
		void slot_updateUndoStack();
		void slot_updateModeActions();
		void slot_updateComplexActions();
		void showSelectedAsDot(bool dot);
		void slot_updatePasteAction();
		void pasteElementInformations();
		void updatePasteElementInfoAction();
		void slot_updateWindowsMenu();
		void slot_updateAutoNumDock();
		void insertElementFromCollection(const ElementsLocation &location);
		void placePart(const MaterialRecord &part);
		void insertLastElement();
		void placeConnectionSymbol(int kind);
		void rememberPlacedElement(const ElementsLocation &location);
		void rememberPlacedPart(const MaterialRecord &part);
		void showElementPicker();
		void showShortcutBar();
		void rebuildToolBars();
		bool repeatLastCommand();
		void generateTerminalBlock();
		void setWindowedMode();
		void setTabbedMode();
		void readSettings();
		void readSettingsState();
		void writeSettings();
		void activateProject(QETProject *);
		void activateProject(ProjectView *);
		void activateWidget(QWidget *);
		void projectWasClosed(ProjectView *);
		void editProjectProperties(ProjectView *);
		void editProjectProperties(QETProject *);
		void showProjectHistory();
		void exportForDelivery();
		bool openProjectRevision(QETProject *project, qint64 number);
		void showProjectChanges(QETProject *project, qint64 from, qint64 to, QWidget *parent);
		void slot_terminalNumbering();
		void slot_cableNumbering();
		void slot_reloadElementDrawings();
		void slot_updateElementsFromCollections();
		void slot_resetSymbolTexts();
#ifdef QET_HAS_SCRIPTING
		void slot_runScript();
		void rebuildScriptActions();
		void updateScriptActions();
		bool ensureScriptingEnabled(const QString &title);
		void runStoredScript(const QString &path, const QString &name);
		void setUpLiveIndicator();
		void setUpMacroRecorder();
		void macroRecorded(const QJsonObject &recording);
#endif
		void editDiagramProperties(DiagramView *);
		void editDiagramProperties(Diagram *);
		void addDiagramToProject(QETProject *);
		void addDiagramToProjectAt(QETProject *, int);
		void removeDiagram(Diagram *);
		void removeDiagrams(const QList<Diagram *> &diagrams);
		void removeDiagramFromProject();
		void moveDiagramUp(const QList<Diagram *> &diagrams);
		void moveDiagramDown(const QList<Diagram *> &diagrams);
		void moveDiagramUpTop(const QList<Diagram *> &diagrams);
		void moveDiagramUpx10(const QList<Diagram *> &diagrams);
		void moveDiagramDownx10(const QList<Diagram *> &diagrams);
		void moveDiagramUpx100(const QList<Diagram *> &diagrams);
		void moveDiagramDownx100(const QList<Diagram *> &diagrams);
		void reloadOldElementPanel();
		void diagramWasAdded(DiagramView *);
		void findElementInPanel(const ElementsLocation &);
		void showError(const QETResult &);
		void showError(const QString &);
		void subWindowActivated(QMdiSubWindow *subWindows);
		void copyTextFormat();
		void applyTextFormat();
		void placeSymbolTexts(Qt::Alignment where);
		void replaceSelectedSymbols();
		void placeOnCabinetLayout();
		void joinSelectedTerminal();
		void updateJoinTerminalAction();
			/// Circuit types and instances (IEC 61082-1 11.2, #2207)
		void makeCircuitType();
		void insertCircuitInstance();
		void editCircuitTypes();
		void detachCircuitInstances();

	private slots:
		void updateTextGridButton();
		void updateGridStepButton();
		void updateSelectionFilterButton();
		void populateLayersStatusMenu();
		void updateShownKinds();
		void selectionChanged();

	public:
		QAction
		*m_edit_diagram_properties, ///< Show a dialog to edit diagram properties
		*m_conductor_reset,         ///< Reset paths of selected conductors
		*m_cut,                     ///< Cut selection to clipboard
		*m_copy,                    ///< Copy selection to clipboard
		*m_paste_element_info,      ///< Copy the information of the copied element onto the selected elements (#1375)
		*m_insert_last_element = nullptr, ///< Place the last placed element again
		*m_copy_text_format = nullptr,  ///< Copy label/text formatting template
		*m_apply_text_format = nullptr, ///< Apply label/text formatting template
		*m_place_texts = nullptr,	///< Place the texts of the selected symbols at one of nine points
		*m_text_destination = nullptr,	///< Choose the folio a selected free text leads to
		*m_text_clearance = nullptr,	///< Move texts off the wires they sit on
		*m_show_as_dot = nullptr,	///< Draw the selected T-junctions as a dot
		*m_replace_symbols = nullptr,	///< Replace the selected symbols by one from a collection
		*m_join_terminal = nullptr,	///< Join the selected terminal symbol to a terminal block
		*m_make_circuit_type = nullptr,	///< A circuit type made of the selection
		*m_insert_circuit_instance = nullptr,	///< An instance of a circuit type put on the folio
		*m_edit_circuit_types = nullptr,	///< The project's circuit types: value sets, ports
		*m_detach_circuit_instance = nullptr,	///< The selected instances become ordinary drawing
		*m_add_pin_table = nullptr,	///< Add a table of the selected symbol's terminals (IEC 61082-1 11.2)
		*m_place_on_cabinet_layout = nullptr,	///< Place a box of the selected device on a cabinet layout sheet
		*m_select_same_symbols = nullptr;	///< Select the symbols of the same kind as a selected one
		
		QActionGroup
		m_row_column_actions_group, /// Action related to add/remove rows/column in diagram
		m_selection_actions_group,  ///Action related to edit a selected item
		m_align_actions_group,      ///Action related to align the selected items
		*m_depth_action_group = nullptr;

		QMenu
		*m_add_item_menu = nullptr,   ///< Submenu of m_add_item_actions_group
		*m_align_menu = nullptr,      ///< Submenu of m_align_actions_group
		*m_row_column_menu = nullptr; ///< Submenu of m_row_column_actions_group
	
	private:
		QActionGroup
		*grp_visu_sel,            ///< Action group for visualisation vs edition mode
		*m_group_view_mode,       ///< Action group for project
		m_add_item_actions_group, ///Action related to adding (add text image shape...)
		m_zoom_actions_group,     ///Action related to zoom for diagram
		m_select_actions_group,   ///Action related to global selections
		m_file_actions_group;     ///Actions related to file (open, close, save...)
		
		QAction* m_find_duplicate_labels = nullptr;
		QAction* m_check_potentials = nullptr;
		QAction *m_check_project = nullptr;
		QAction* m_check_open_wire_ends = nullptr;
		QAction *m_check_device_types = nullptr;
		QAction *m_device_types = nullptr;
		QAction *m_layers = nullptr;
		QAction *m_manage_material_list = nullptr;
		QAction *m_part_types = nullptr;
			/// Place a channel of a PLC card (IEC 61082-1, 7.4.7)
		QAction *m_place_plc_channel = nullptr;
		QAction *m_reports = nullptr;
		QAction *m_plants_locations = nullptr;
		QAction* m_project_languages = nullptr;

		QAction
		*m_tabbed_view_mode,		///< Display projects as tabs
		*m_windowed_view_mode,		///< Display projects as windows
		*m_mode_selection,		///< Set edition mode
		*m_mode_visualise,		///< Set visualisation mode
		*m_export_to_images,		///< Export diagrams of the current project as imagess
		*m_export_to_pdf = nullptr, ///< Export project to pdf.
		*m_print,			///< Print diagrams of the current project
		*m_quit_editor,			///< Quit the diagram editor
		*undo,				///< Cancel the latest action
		*redo,				///< Redo the latest cancelled operation
		*m_paste,			///< Paste clipboard content on the current diagram
		*m_paste_origin,		///< Same, at the copied position, cursor warped to the origin (Ctrl+Shift+V)
		*m_paste_lock_x = nullptr,	///< Lock X axis while placing a paste
		*m_paste_lock_y = nullptr,	///< Lock Y axis while placing a paste
		*m_duplicate,			///< Copy selection, offset by the configured step (#991)
		*m_configure_duplicate,		///< Reopen the duplicate offset/direction dialog (#991)
		*m_auto_conductor,		///< Enable/Disable the use of auto conductor
		*m_auto_break_conductor,	///< Enable/Disable the use of auto break conductor
		*m_terminal_strip_labels = nullptr,	///< Show each strip's label at its first terminal
		*m_terminal_strip_bridges = nullptr,	///< Draw the strips' bridges between their terminals
		*m_bridges_join_potential = nullptr,	///< Bridged terminals are one potential (#2048)
		*m_terminals_join_by_label = nullptr,	///< Same-label terminals are one block (#2136)
		*m_joined_terminals_one_circuit = nullptr,	///< Joined terminals are one potential (#2136)
		*m_crosshair,			///< Show the folio-wide crosshair
		*m_live_auto_connect,		///< Keep automatic wires up to date (AutoConnect)
		*m_connect_aligned,		///< Connect the aligned free terminals of the folio
		*m_add_cable = nullptr,		///< Draw the trunk line of a cable
		*m_add_dimension_linear = nullptr,  ///< Add linear dimension
		*m_add_dimension_chain = nullptr,   ///< Add chain dimension
		*m_add_bridge = nullptr,	///< Draw a bridge over terminals
		*m_add_shield = nullptr,	///< Draw the shield of a cable
		*m_draw_grid,			///< Switch the background grid display or not
		*m_draw_guides = nullptr,	///< Switch the custom guides display or not
		*m_cell_rulers = nullptr,	///< Keep the folio column/row headers in sight or not
		*m_cell_lines = nullptr,	///< Draw the folio column/row limits across the drawing or not
		*m_revision_changes = nullptr,	///< Mark the items edited in the open revision (#2069)
		*m_project_edit_properties,	///< Edit the properties of the current project.
		*m_project_history,	///< The saves the current project's .qetdb keeps
		*m_export_delivery,	///< A copy of the current .qetdb without its history
		*m_project_add_diagram,		///< Add a diagram to the current project.
		*m_remove_diagram_from_project,	///< Delete a diagram from the current project
		*m_clean_project,		///< Clean the content of the current project by removing useless items
		*m_csv_export,			///< generate nomenclature
		*m_add_nomenclature,		///< Add nomenclature graphics item;
		*m_add_summary,			///<Add summary graphics item
		*m_terminal_strip_dialog = nullptr, ///<Launch terminal strip dialog
		*m_project_terminalBloc,	///< generate terminal block
		*m_project_export_conductor_num,///<Export the wire num to csv
		*m_project_export_label_lists,///<Export device, terminal, cable or wire labels for a printer
		*m_project_export_wiring_list, ///< Action to export the wiring list
		*m_project_wiring_list_view,   ///< Action to show the wiring list read from the project database
		*m_terminal_numbering,         ///< Action to launch terminal numbering
		*m_device_renumbering,         ///< Action to number the devices again by their labels, with its setting
		*m_cable_numbering,            ///< Action to open the cable numbering window (rule + numbering of every cable)
		*m_add_cable_list,             ///< Add a cable list graphics item
		*m_add_revision_table,         ///< Add a table of the project's revision history
		*m_add_device_list,            ///< Add a table of the project's devices
		*m_add_wiring_table,           ///< Add a table of the project's wires
		*m_add_plc_list,               ///< Add a table of the PLC I/O
		*m_add_signal_list,            ///< Add a table of the signals (potentials)
		*m_add_terminal_list,          ///< Add a terminal list graphics item
		*m_export_cable_list,          ///< Export the cable list of the project to CSV
		*m_export_terminal_list,        ///< Export the terminal list of the project to CSV
		*m_reload_element_drawings,    ///< Action to redraw every placed element from its current definition
		*m_update_elements_from_collections, ///< Action to replace embedded elements changed in their collection
		*m_reset_symbol_texts, ///< Action to lay the symbol texts out as their symbol does
#ifdef QET_HAS_SCRIPTING
		*m_run_script,                 ///< Action to run a JavaScript macro against the current project
		*m_open_scripts_folder,        ///< Action to open the folder stored scripts are read from
		*m_manage_scripts,             ///< Action to open the script manager
		*m_record_macro,               ///< Action to start / stop recording a macro
#endif
		*m_export_project_db,		///Export to file the internal database of the current project
		*m_tile_window,			///< Show MDI subwindows as tile
		*m_cascade_window,		///< Show MDI subwindows as cascade
		*m_previous_window,		///< Switch to the previous document
		*m_next_window,			///< Switch to the next document
		*m_edit_selection,		///< To edit selected item
		*m_delete_selection,		///< Delete selection
		*m_rotate_selection,		///< Rotate selected elements and text items by 90 degrees
		*m_rotate_group_selection = nullptr, ///< Rotate the selection as a whole around its shared center, instead of each item in place
		*m_rotate_texts,		///< Direct selected text items to a specific angle
		*m_mirror_horizontal = nullptr, ///< Mirror the selected elements, left and right swap (#1335)
		*m_mirror_vertical = nullptr,   ///< Mirror the selected elements, top and bottom swap (#1335)
		*m_find_element,		///< Find the selected element in the panel
		*m_contact_display = nullptr,	///< Choose how the selected relay shows its contacts
		*m_group_selected_texts = nullptr,
		*m_group_selection = nullptr,   ///< Group the selected items (#1070)
		*m_ungroup_selection = nullptr, ///< Ungroup the selected groups
		*m_scale_group = nullptr,       ///< Scale the selected group (setting, off by default)
		*m_symbol_to_picture = nullptr, ///< Symbols without terminals to pictures (same setting)
		*m_close_file,			///< Close current project file
		*m_save_file,			///< Save current project
		*m_save_file_as,		///< Save current project as a specific file
		*m_save_copy_for_older,	///< Write a .qet copy for an older QElectroTech
		*m_find = nullptr,
		*m_jump_to_element = nullptr;	///< Open the "jump to element" quick-open popup

		///< One-click conductor colour, in the "Schéma" toolbar
		ConductorColorToolButton *m_conductor_color_button = nullptr;
		///< Potential type of the next conductors, beside their colour
		PotentialTypeToolButton *m_potential_type_button = nullptr;
		///< Diagram background color picker, in the "Affichage" toolbar
		DiagramBgColorToolButton *m_background_color_button = nullptr;
		QMenu *m_text_grid_menu = nullptr;		///< Snap step used when dragging texts
		QAction *m_grid_snap = nullptr;			///< Snap to the grid, on or off
		QMenu *m_grid_step_menu = nullptr;		///< Fine, medium or coarse grid
		QToolButton *m_grid_step_button = nullptr;
		QMenu *m_layers_status_menu = nullptr;		///< Status bar: quick layer visibility toggles and settings
		QToolButton *m_layers_status_button = nullptr;	///< Status bar: Layers button beside the selection filter
		QToolButton *m_unfinished_button = nullptr;	///< Status bar: what the drawing still lacks (LiveCheck::unfinished()), hidden when nothing
		QToolButton *m_live_check_button = nullptr;	///< Status bar: what the last edits brought in (LiveCheck), hidden when nothing
		QMenu *m_selection_filter_menu = nullptr;	///< What a click, a selection rectangle and Select All pick
		QToolButton *m_selection_filter_button = nullptr;	///< Status bar: the selection filter, with the same menu
		QToolButton *m_grid_status_button = nullptr;	///< Status bar: the grid step, with the same menu
		QToolButton *m_snap_status_button = nullptr;	///< Status bar: snapping on or off, a magnet
		QToolButton *m_text_grid_button = nullptr;
		QMenu *m_shown_kinds_menu = nullptr;		///< View > Show, kinds of items (#301)
		QLabel *m_hidden_kinds_label = nullptr;	///< Status bar: how many kinds are hidden
		QLabel *m_item_info_label = nullptr;	///< Status bar, left: what the mouse points at, or what is selected
		QToolButton *m_zoom_button = nullptr;	///< Status bar: the zoom of the folio on screen, fixed steps on a click

		QList <QAction *> m_zoom_action_toolBar; ///Only zoom action must displayed in the toolbar

		void removeDiagramSilent(Diagram *diagram);

		QMdiArea m_workspace;
		QSignalMapper windowMapper;
		QDir open_dialog_dir; /// Directory to use for file dialogs such as File > save

		QDockWidget
		*qdw_pa, /// Dock for the elements panel
		*m_qdw_elmt_collection,
		*qdw_undo; /// Dock for the undo list

		ElementPickerPopup *elementPicker();
		QAction *m_show_element_picker = nullptr;
		QAction *m_show_shortcut_bar = nullptr;
		QAction *m_repeat_last_command = nullptr;
			/// What Enter on the folio repeats
		QPointer<QAction> m_last_command;
		void setLastCommand(QAction *action);
		ElementPickerPopup *m_element_picker = nullptr; ///< Built on first use
		QAction *m_command_search = nullptr;
		CommandSearchPopup *m_command_search_popup = nullptr; ///< Built on first use
		ElementsCollectionWidget *m_element_collection_widget;
			/// Last element placed from the collection, for "insert last"
		ElementsLocation m_last_inserted_element;
			/// Set instead when a part of the materials lists came last
		std::unique_ptr<MaterialRecord> m_last_inserted_part;
			
		DiagramPropertiesEditorDockWidget *m_selection_properties_editor;
			/// Information of the one element on the clipboard, read when
			/// the clipboard changes; see slot_updatePasteAction()
		DiagramContext m_clipboard_element_info;
		bool m_clipboard_has_element = false;
			/// Elements panel
		ElementsPanelWidget *pa;
		QMenu *windows_menu;
		
		QToolBar
		*main_tool_bar       = nullptr,
		*view_tool_bar       = nullptr,
		*diagram_tool_bar    = nullptr,
		*m_add_item_tool_bar = nullptr,
		*m_depth_tool_bar    = nullptr,
		*m_connections_tool_bar = nullptr,	///< Symbols on the wires (ConnectionSymbols)
		*m_align_tool_bar    = nullptr,	///< The commands of the Align menu
		*m_scripts_tool_bar  = nullptr;	///< One button per stored script
			/// Toolbars the user added (DiagramToolbarSettings)
		QList<QToolBar *> m_custom_tool_bars;
			/// The toolbar buttons that are widgets, by DiagramToolbarSettings id
		QHash<QString, QAction *> m_toolbar_widgets;
			/// One per ConnectionSymbols::Kind
		QHash<int, QAction *> m_connection_actions;
		void updateConnectionAction(int kind);
#ifdef QET_HAS_SCRIPTING
		QMenu *m_scripts_menu = nullptr;
		QList<QAction *> m_script_actions;	///< One per stored script, rebuilt when the folder changes
		bool m_had_scripts = false;
		QPointer<QDialog> m_script_manager;
#endif
		
		QUndoGroup undo_group;
		AutoNumberingDockWidget *m_autonumbering_dock;
		DeviceNavigatorDockWidget *m_device_navigator_dock = nullptr;
		CheckPanelDockWidget *m_check_panel_dock = nullptr;
		CabinetLayoutDockWidget *m_cabinet_layout_dock = nullptr;
		PartsPanelDockWidget *m_parts_panel_dock = nullptr;
		int activeSubWindowIndex;
		SearchAndReplaceWidget m_search_and_replace_widget;
};
#endif
