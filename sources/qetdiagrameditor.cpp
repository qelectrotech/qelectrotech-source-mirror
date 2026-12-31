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
#include "qetdiagrameditor.h"
#include <TerminalStrip/UndoCommand/jointerminalscommand.h>
#include <TerminalStrip/terminalstrip.h>
#include "plc/plcchannelplacement.h"
#include "ui/plcchanneldialog.h"
#include "panel/panelmenu.h"
#include "itemdescription.h"
#include "container/qetcontainer.h"
#include "container/qetzip.h"
#include "utils/browserfile.h"
#include "utils/previousversions.h"
#include "utils/projecttemplates.h"
#include "shownkinds.h"
#include "symboltextplacement.h"
#include "ui/textclearancedialog.h"
#include "autoconnect.h"
#include "qetpalette.h"
#if QT_CONFIG(process)
#include "import/fluidsim/fluidsimimport.h"
#endif
#include "import/importconsent.h"
#ifdef QET_HAS_SCRIPTING
#include "scripting/qetscripting.h"
#include "scripting/scriptlibrary.h"
#include "scripting/scriptmanagerdialog.h"
#include "scripting/liveserver.h"
#include "scripting/macrorecorder.h"
#include "scripting/assistantinfo.h"
#endif
#include <QDomDocument>
#include <QInputDialog>
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QToolButton>
#include <QCheckBox>
#include <QScrollArea>
#include <QWidgetAction>
#include <QGridLayout>
#include "ElementsCollection/elementscollectionwidget.h"
#if QT_CONFIG(process)
#include "import/splan/splanimportdialog.h"
#endif
#include "ElementsCollection/elementpickerpopup.h"
#include "shortcutbarsettings.h"
#include "diagramtoolbarsettings.h"
#include "connectionsymbols.h"
#include "qetgraphicsitem/conductor.h"
#include "itemgroups.h"
#include "commandsearchpopup.h"
#include "QWidgetAnimation/qwidgetanimation.h"
#include "autoNum/ui/autonumberingdockwidget.h"
#include "ui/devicenavigatordockwidget.h"
#include "projectcheck/livecheck.h"
#include "ui/checkpaneldockwidget.h"
#include "ui/cabinetlayoutdockwidget.h"
#include "ui/partspaneldockwidget.h"
#include "ui/wirenumberpatterndialog.h"
#include "ui/toolmenu.h"
#include "conductornumexport.h"
#include "labellistexport.h"
#include "diagramcommands.h"
#include "diagramcontent.h"
#include "diagramevent/diagrameventaddimage.h"
#if QT_CONFIG(process)
#include "import/eplanproject/eplanprojectimportdialog.h"
#endif
#ifdef QET_HAS_QTPDF
#include "diagramevent/diagrameventaddpdf.h"
#endif
#include "diagramevent/diagrameventaddshape.h"
#include "diagramevent/diagrameventadddimension.h"
#include "diagramevent/diagrameventaddcabinetlayoutreference.h"
#include "qetgraphicsitem/cabinetlayoutreferenceitem.h"
#include "diagramevent/diagrameventaddpath.h"
#include "diagramevent/diagrameventaddcable.h"
#include "diagramevent/diagrameventaddbridge.h"
#include "diagramevent/diagrameventaddshield.h"
#include "diagramevent/diagrameventspreadbranches.h"
#include "diagramevent/diagrameventfillet.h"
#include "diagramevent/diagrameventaddstructurebox.h"
#include "diagramevent/diagrameventaddtext.h"
#include "cable/cablepart.h"
#include "cable/editcablecommand.h"
#include "bridge/bridgepart.h"
#include "bridge/bridgeundocommands.h"
#include "diagramevent/diagrameventaddpaste.h"
#include "diagramview.h"
#include "elementtextpattern.h"
#include "elementspanelwidget.h"
#include "import/eplandxf/eplanimportdialog.h"
#include "import/macropackage/macropackagedialog.h"
#include "factory/elementpicturefactory.h"
#include "factory/qetgraphicstablefactory.h"
#include "factory/ui/listquerywidget.h"
#include "print/projectprintwindow.h"
#include "project/projectpropertieshandler.h"
#include "ui/multielementinfowidget.h"
#include "ui/projectlanguagesdialog.h"
#include "ui/textdestinationdialog.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "QPropertyUndoCommand/qpropertyundocommand.h"
#include "ui/projectpropertiesdialog.h"
#include "projectview.h"
#include "qetproject.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qeticons.h"
#include "ui/dockfold.h"
#include "ui/dockfit.h"
#include "qetmessagebox.h"
#include "recentfiles.h"
#include "textgrid.h"
#include "shortcutmanager.h"
#include "cablelist/cableexportdialog.h"
#include "terminallist/terminalexportdialog.h"
#include "ui/bomexportdialog.h"
#include "ui/conductorcolortoolbutton.h"
#include "ui/potentialtypetoolbutton.h"
#include "ui/diagrambgcolorbutton.h"
#include "ui/duplicatelabelsdialog.h"
#include "ui/devicetypecheckdialog.h"
#include "ui/devicetypesdialog.h"
#include "drawinglayers/drawinglayers.h"
#include "undocommand/drawinglayerscommand.h"
#include "ui/layersdialog.h"
#include "materiallist/materiallist.h"
#include "materiallist/partsearch.h"
#include "materiallist/materialselectiondialog.h"
#include "ui/parttypesdialog.h"
#include "ui/reportsdialog.h"
#include "ui/resourceusagelabel.h"
#include "ui/plantslocationsdialog.h"
#include "ui/potentialcheckdialog.h"
#include "ui/openwireendsdialog.h"
#include "ui/duplicateoffsetdialog.h"
#include "ui/jumptoelementdialog.h"
#include "ui/diagrampropertieseditordockwidget.h"
#include "ui/backupdialog.h"
#include "ui/dialogwaiting.h"
#include "undocommand/addelementtextcommand.h"
#include "undocommand/changeelementinformationcommand.h"
#include "qetinformation.h"
#include "utils/mainwindowstate.h"
#include "utils/qetsettings.h"
#include "utils/qetutils.h"
#include "undocommand/groupitemscommand.h"
#include "undocommand/scalegroupcommand.h"
#include "undocommand/symboltopicturecommand.h"
#include "undocommand/alignselectioncommand.h"
#include "undocommand/branchlayoutcommand.h"
#include "undocommand/separatewirescommand.h"
#include "undocommand/mirrorselectioncommand.h"
#include "undocommand/resetsymboltextscommand.h"
#include "undocommand/rotateselectioncommand.h"
#include "undocommand/rotatetextscommand.h"
#include "diagram.h"
#include "TerminalStrip/ui/terminalstripeditorwindow.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "formatpainter.h"
#include "ui/diagrameditorhandlersizewidget.h"
#include "TerminalStrip/ui/addterminalstripitemdialog.h"
#include "TerminalStrip/ui/jointerminaldialog.h"
#include "qetgraphicsitem/terminalelement.h"
#include "wiringlistexport.h"
#include "ui/wiringlistdialog.h"
#include "ui/terminalnumberingdialog.h"
#include "ui/cablenumberingdialog.h"
#include "ui/devicerenumberdialog.h"
#include "toolbarsettings.h"
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDesktopServices>
#include <QScreen>
#include <QTimer>
#include <QGuiApplication>
#include <QPushButton>
#include <QMessageBox>
#include <QClipboard>
#include <QPainter>
#include <QJsonArray>
#include <QVBoxLayout>
#include <QListWidget>
#include <QTreeWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include "dataBase/qetdbfile.h"
#include "dataBase/projectdatabase.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/crossrefitem.h"
#include "undocommand/changeelementdatacommand.h"
#include "ui/xrefdisplaydialog.h"
#include <QSqlQuery>
#include <QCheckBox>
#include <QFileDialog>
#include <QSpinBox>
#include <QDataStream>
#include <QDockWidget>
#include <QJsonObject>
#include <QTime>
#include <QStatusBar>
#include <QHBoxLayout>
#include <QLabel>
#include <QUrl>
#include <algorithm>
#include "foliogrid.h"
#include "replacesymbols.h"
#include "circuits/circuitbuilder.h"
#include "circuits/circuitcommands.h"
#include "circuits/circuitdialogs.h"
#include "elementdialog.h"

namespace {
	/**
		@return the one master relay (not a PLC) selected in @p diagram, or
		whose label is, or nullptr when there is none or more than one
	*/
	Element *selectedContactMaster(Diagram *diagram)
	{
		if (!diagram)
			return nullptr;
		Element *found = nullptr;
		for (QGraphicsItem *item : diagram->selectedItems())
		{
			for (QGraphicsItem *parent = item; parent; parent = parent->parentItem())
			{
				auto *element = dynamic_cast<Element *>(parent);
				if (!element)
					continue;
				if (element->linkType() != Element::Master
					|| element->elementData().m_master_type == ElementData::PLC)
					return nullptr;
				if (found && found != element)
					return nullptr;
				found = element;
				break;
			}
		}
		return found;
	}

	/**
		The icon of View > Snap to the grid: a grid of dots and a pointer
		whose tip sits on the middle one, in the palette's text color.
	*/
	QIcon gridSnapIcon()
	{
		QIcon icon;
		const QColor ink = QApplication::palette().color(QPalette::WindowText);
		for (int size : {16, 22, 32, 48})
		{
			QPixmap pixmap(size, size);
			pixmap.fill(Qt::transparent);
			QPainter painter(&pixmap);
			painter.setRenderHint(QPainter::Antialiasing);
			painter.scale(size / 24.0, size / 24.0);
			painter.setPen(Qt::NoPen);
			painter.setBrush(ink);
			for (int x : {4, 12, 20})
				for (int y : {4, 12, 20})
					painter.drawEllipse(QPointF(x, y), 1.4, 1.4);
				//The pointer, its tip on the middle dot
			painter.setPen(QPen(ink, 1.2));
			painter.setBrush(QApplication::palette().color(QPalette::Window));
			painter.drawPolygon(QPolygonF({{12, 12}, {12, 23}, {14.8, 20.3}, {16.8, 24}, {18.6, 23.1}, {16.6, 19.4}, {20.5, 19.4}}));
			painter.setPen(Qt::NoPen);
			painter.setBrush(ink);
			painter.drawEllipse(QPointF(12, 12), 2.4, 2.4);
			painter.end();
			icon.addPixmap(pixmap);
		}
		return icon;
	}

	/**
		A horseshoe magnet, for snapping to the grid: red with its poles
		when on, a grey outline when off
	*/
	QIcon magnetIcon()
	{
		QIcon icon;
		const QColor ink = QApplication::palette().color(QPalette::WindowText);
		for (int size : {16, 22, 32})
			for (const bool on : {true, false})
			{
				QPixmap pixmap(size, size);
				pixmap.fill(Qt::transparent);
				QPainter painter(&pixmap);
				painter.setRenderHint(QPainter::Antialiasing);
				painter.scale(size / 24.0, size / 24.0);
					//The bow, opening downwards, and its two legs
				QPainterPath bow;
				bow.moveTo(4, 20);
				bow.lineTo(4, 11);
				bow.arcTo(QRectF(4, 3, 16, 16), 180, -180);
				bow.lineTo(20, 20);
				const QColor body = on ? QColor(200, 30, 30) : QColor(140, 140, 140);
				painter.setBrush(Qt::NoBrush);
				painter.setPen(QPen(body, 5, Qt::SolidLine, Qt::FlatCap));
				painter.drawPath(bow);
					//The poles
				painter.setPen(QPen(on ? ink : QColor(140, 140, 140), 5, Qt::SolidLine, Qt::FlatCap));
				painter.drawLine(QPointF(4, 18), QPointF(4, 22));
				painter.drawLine(QPointF(20, 18), QPointF(20, 22));
				painter.end();
				icon.addPixmap(pixmap, QIcon::Normal, on ? QIcon::On : QIcon::Off);
			}
		return icon;
	}
}
#ifdef BUILD_WITHOUT_KF
#	include "ui/nokde/kautosavefile.h"
#else
#	include <KAutoSaveFile>
#endif

/**
	@brief QETDiagramEditor::QETDiagramEditor
	Constructor
	@param files : list of files to open
	@param parent : parent widget
*/
QETDiagramEditor::QETDiagramEditor(const QStringList &files, QWidget *parent) :
	QETMainWindow(parent),
	m_row_column_actions_group (this),
	m_selection_actions_group  (this),
	m_align_actions_group      (this),
	m_add_item_actions_group   (this),
	m_zoom_actions_group       (this),
	m_select_actions_group     (this),
	m_file_actions_group       (this),
	open_dialog_dir            (QETApp::documentDir())
{
		//With the setting, the docked panels can be made narrow: their
		//texts wrap, and what cannot wrap scrolls sideways
	DockFit::install();

		//Trivial property use to set the graphics handler size
	setProperty("graphics_handler_size", 10);

	activeSubWindowIndex = 0;

	QSplitter *splitter_ = new QSplitter(this);
	splitter_->setChildrenCollapsible(false);
	splitter_->setOrientation(Qt::Vertical);
	splitter_->addWidget(&m_workspace);
	splitter_->addWidget(&m_search_and_replace_widget);
	setCentralWidget(splitter_);
	m_search_and_replace_widget.setEditor(this);

	QList<int> s;
	s << m_workspace.maximumHeight() << m_search_and_replace_widget.minimumSizeHint().height();
	splitter_->setSizes(s); //Force the size of the search and replace widget, force have a good animation the first time he is showed

	auto anim = new QWidgetAnimation(&m_search_and_replace_widget, Qt::Vertical, QWidgetAnimation::lastSize, 250);
	anim->setObjectName("search and replace animator");
	m_search_and_replace_widget.setHidden(true);
	anim->setLastShowSize(m_search_and_replace_widget.minimumSizeHint().height());

		//Set object name to be retrieved by the stylesheets
	m_workspace.setBackground(QBrush(Qt::NoBrush));
	m_workspace.setObjectName("mdiarea");
	m_workspace.setTabsClosable(true);

		//Set the signal mapper
	connect(&windowMapper, &QSignalMapper::mappedObject, this, [this](QObject *object) { activateWidget(qobject_cast<QWidget *>(object)); });

	setWindowTitle(tr("QElectroTech", "window title"));
	setWindowIcon(QET::Icons::QETLogo);
		//Left, where the status tips show: hidden while one does. Added
		//before any message: one added while a message shows is hidden
		//for good
	m_item_info_label = new QLabel(this);
	m_item_info_label->setObjectName(QStringLiteral("item_info_label"));
	m_item_info_label->setToolTip(tr("What the mouse points at, or else what is selected"));
	statusBar()->addWidget(m_item_info_label, 1);

	setUpElementsPanel();
	setUpElementsCollectionWidget();
	setUpUndoStack();
	setUpSelectionPropertiesEditor();
	setUpAutonumberingWidget();
	setUpDeviceNavigatorDock();
	setUpCheckPanelDock();
	setUpCabinetLayoutDock();
	setUpPartsPanelDock();

	setUpActions();
	setUpToolBar();
	setUpMenu();

	tabifyDockWidget(qdw_undo, qdw_pa);

		//By default the windows is maximised
	setMinimumSize(QSize(500, 350));
	setWindowState(Qt::WindowMaximized);

	connect(&m_workspace, &QMdiArea::subWindowActivated, this, &QETDiagramEditor::subWindowActivated);
	connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &QETDiagramEditor::slot_updatePasteAction);

	readSettings();  // restoreGeometry before show()
	show();
	readSettingsState();  // restoreState() must be called after show() in Qt6
		//For a moment only: while a message shows, the status bar hides
		//what stands on its left -- what is visible then, so only once the
		//window is shown
	statusBar() -> showMessage(tr("QElectroTech", "status bar message"), 3000);
	ToolbarSettings::applyTo(this);
#ifdef QET_HAS_SCRIPTING
	setUpLiveIndicator();
	setUpMacroRecorder();
		//Live mode asks once per run, from the first window to open, and
		//only once that window is on screen to anchor its warning.
	QTimer::singleShot(0, this, [this]() { LiveServer::instance().askAndStart(this); });
		//A toolbar saved as shown while there were scripts stays out of
		//the way while there are none.
	if (m_script_actions.isEmpty()) m_scripts_tool_bar->hide();
#endif
		//A bar at each side of the drawing folds its docks away, also
		//from Display > Panels
	auto *fold_right = new DockFold(this, Qt::RightDockWidgetArea);
	auto *fold_left = new DockFold(this, Qt::LeftDockWidgetArea);
	fold_right->action()->setData(QStringLiteral("fold_right_docks"));
	fold_left->action()->setData(QStringLiteral("fold_left_docks"));
	ShortcutManager::instance().registerAction(
		fold_right->action(), "diagrameditor.fold_right_docks",
		tr("Diagram editors"), Qt::CTRL | Qt::Key_F5);
	ShortcutManager::instance().registerAction(
		fold_left->action(), "diagrameditor.fold_left_docks",
		tr("Diagram editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_F5);
		//The processor and the memory QElectroTech uses, hidden by default
	auto *resource_usage = new ResourceUsageLabel(this);
	statusBar()->addPermanentWidget(resource_usage);
	resource_usage->setVisible(resource_usage->action()->isChecked());
	ShortcutManager::instance().registerAction(
		resource_usage->action(), "diagrameditor.resource_usage",
		tr("Diagram editors"), QKeySequence());
	if (auto *panels_menu = findChild<QMenu *>(QStringLiteral("panels_menu"))) {
		panels_menu->addSeparator();
		panels_menu->addAction(fold_left->action());
		panels_menu->addAction(fold_right->action());
		panels_menu->addSeparator();
		panels_menu->addAction(resource_usage->action());
	}
#ifdef Q_OS_WASM
		//A tablet or a phone: the panels of the right side one behind the
		//other instead of one above the other, and both sides folded, so
		//the drawing has the page. Not over a layout the user has saved.
	if (screen()->availableGeometry().width() < 1300
		&& !QSettings().contains(QStringLiteral("diagrameditor/state")))
	{
		tabifyDockWidget(m_qdw_elmt_collection, m_selection_properties_editor);
		tabifyDockWidget(m_selection_properties_editor, m_autonumbering_dock);
		m_qdw_elmt_collection->raise();
			//Once the docks have their place
		QTimer::singleShot(200, this, [fold_left, fold_right]() {
			for (DockFold *fold : {fold_left, fold_right})
				if (!fold->isFolded())
					fold->toggle();
		});
	}
#endif

		//If valid file path is given as arguments
	uint opened_projects = 0;
	if (files.count())
	{
			//So we open this files
		foreach(QString file, files)
			if (openAndAddProject(file))
				++ opened_projects;
	}

	slot_updateActions();
}

/**
	Destructeur
*/
QETDiagramEditor::~QETDiagramEditor()
{
}

/**
	@brief QETDiagramEditor::setUpElementsPanel
	Setup the element panel and element panel widget
*/
void QETDiagramEditor::setUpElementsPanel()
{
	//Add the element panel as a QDockWidget
	qdw_pa = new QDockWidget(tr("Projects", "dock title"), this);

	qdw_pa -> setObjectName   ("projects panel");
	qdw_pa -> setAllowedAreas (Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	qdw_pa -> setFeatures     (
				QDockWidget::DockWidgetClosable
				|QDockWidget::DockWidgetMovable
				|QDockWidget::DockWidgetFloatable);
	qdw_pa -> setMinimumWidth (160);
	qdw_pa -> setWidget       (pa = new ElementsPanelWidget(qdw_pa));

	addDockWidget(Qt::LeftDockWidgetArea, qdw_pa);

	connect(pa, &ElementsPanelWidget::requestForProject, this, qOverload<QETProject*>(&QETDiagramEditor::activateProject));
	connect(pa, &ElementsPanelWidget::requestForProjectClosing, this, qOverload<QETProject*>(&QETDiagramEditor::closeProject));
	connect(pa, &ElementsPanelWidget::requestForProjectPropertiesEdition, this, qOverload<QETProject*>(&QETDiagramEditor::editProjectProperties));
	connect(pa, &ElementsPanelWidget::requestForNewDiagram, this, &QETDiagramEditor::addDiagramToProject);
	connect(pa, &ElementsPanelWidget::requestForNewDiagramAt, this, &QETDiagramEditor::addDiagramToProjectAt);
	connect(pa, &ElementsPanelWidget::requestForDiagramPropertiesEdition, this, qOverload<Diagram*>(&QETDiagramEditor::editDiagramProperties));
	connect(pa, &ElementsPanelWidget::requestForDiagramsDeletion, this, &QETDiagramEditor::removeDiagrams);
	connect(pa, &ElementsPanelWidget::requestForDiagramMoveUp, this, &QETDiagramEditor::moveDiagramUp);
	connect(pa, &ElementsPanelWidget::requestForDiagramMoveDown, this, &QETDiagramEditor::moveDiagramDown);
	connect(pa, &ElementsPanelWidget::requestForDiagramMoveUpTop, this, &QETDiagramEditor::moveDiagramUpTop);
	connect(pa, &ElementsPanelWidget::requestForDiagramMoveUpx10, this, &QETDiagramEditor::moveDiagramUpx10);
	connect(pa, &ElementsPanelWidget::requestForDiagramMoveDownx10, this, &QETDiagramEditor::moveDiagramDownx10);
	connect(pa, &ElementsPanelWidget::requestForDiagramMoveUpx100, this, &QETDiagramEditor::moveDiagramUpx100);
	connect(pa, &ElementsPanelWidget::requestForDiagramMoveDownx100, this, &QETDiagramEditor::moveDiagramDownx100);
}

/**
	@brief QETDiagramEditor::setUpElementsCollectionWidget
	Set up the dock widget of element collection
*/
void QETDiagramEditor::setUpElementsCollectionWidget()
{
	m_qdw_elmt_collection = new QDockWidget(tr("Collections"), this);
	m_qdw_elmt_collection->setObjectName("elements_collection_widget");
	m_qdw_elmt_collection->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	m_qdw_elmt_collection->setFeatures(
				QDockWidget::DockWidgetClosable
				|QDockWidget::DockWidgetMovable
				|QDockWidget::DockWidgetFloatable);

	m_element_collection_widget = new ElementsCollectionWidget(m_qdw_elmt_collection);
	m_qdw_elmt_collection->setWidget(m_element_collection_widget);
	m_element_collection_widget->expandFirstItems();

		//The widget does not know which view should receive the element -- it
		//is also used by the picker popup, which has no editor ancestor -- so
		//the host decides.
	connect(m_element_collection_widget,
		&ElementsCollectionWidget::insertElementRequested,
		this, &QETDiagramEditor::insertElementFromCollection);

	addDockWidget(Qt::RightDockWidgetArea, m_qdw_elmt_collection);
}

/**
	@brief QETDiagramEditor::setUpUndoStack
	Setup the undostack and undo stack widget
*/
void QETDiagramEditor::setUpUndoStack()
{

	QUndoView *undo_view = new QUndoView(&undo_group, this);

	undo_view -> setEmptyLabel (tr("No modification"));
	undo_view -> setStatusTip  (tr("Click an action to get back in the changes you made to your diagram", "Status tip"));
	undo_view -> setWhatsThis  (tr("This panel lists the various changes applied to the current sheet. Clicking a change gets the sheet back to its state right after it was applied.", "\"What's this\" tip"));

	qdw_undo  = new QDockWidget(tr("Undo", "dock title"), this);
	qdw_undo -> setObjectName("diagram_undo");

	qdw_undo -> setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	qdw_undo -> setFeatures(
				QDockWidget::DockWidgetClosable
				|QDockWidget::DockWidgetMovable
				|QDockWidget::DockWidgetFloatable);
	qdw_undo -> setMinimumWidth(160);
	qdw_undo -> setWidget(undo_view);

	addDockWidget(Qt::LeftDockWidgetArea, qdw_undo);
}

/**
	@brief QETDiagramEditor::setUpSelectionPropertiesEditor
	Setup the dock for edit the current selection
*/
void QETDiagramEditor::setUpSelectionPropertiesEditor()
{
	m_selection_properties_editor = new DiagramPropertiesEditorDockWidget(this);
	m_selection_properties_editor -> setObjectName("diagram_properties_editor_dock_widget");
	addDockWidget(Qt::RightDockWidgetArea, m_selection_properties_editor);
}

/**
	@brief QETDiagramEditor::setUpAutonumberingWidget
	Setup the dock for AutoNumbering Selection
*/
void QETDiagramEditor::setUpAutonumberingWidget()
{
	m_autonumbering_dock = new AutoNumberingDockWidget(this);
	m_autonumbering_dock -> setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	m_autonumbering_dock -> setFeatures(
				QDockWidget::DockWidgetClosable
				|QDockWidget::DockWidgetMovable
				|QDockWidget::DockWidgetFloatable);
	addDockWidget(Qt::RightDockWidgetArea, m_autonumbering_dock);
}

/**
	@brief QETDiagramEditor::setUpDeviceNavigatorDock
	Set up the device navigator dock widget
*/
void QETDiagramEditor::setUpDeviceNavigatorDock()
{
	m_device_navigator_dock = new DeviceNavigatorDockWidget(this);
	m_device_navigator_dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	m_device_navigator_dock->setFeatures(
		QDockWidget::DockWidgetClosable |
		QDockWidget::DockWidgetMovable |
		QDockWidget::DockWidgetFloatable);
	addDockWidget(Qt::LeftDockWidgetArea, m_device_navigator_dock);
	tabifyDockWidget(qdw_pa, m_device_navigator_dock);
	m_device_navigator_dock->hide();

	connect(m_device_navigator_dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
		if (visible && currentProject() && m_device_navigator_dock) {
			m_device_navigator_dock->setProject(currentProject());
		}
	});
}

/**
	@brief QETDiagramEditor::setUpCheckPanelDock
	The Check panel (#1878 B1), below the folios, hidden until it is asked
	for: Project > Check > Check project, or Display > Panels.
*/
void QETDiagramEditor::setUpCheckPanelDock()
{
	m_check_panel_dock = new CheckPanelDockWidget(this);
	m_check_panel_dock->setAllowedAreas(Qt::AllDockWidgetAreas);
	m_check_panel_dock->setFeatures(
		QDockWidget::DockWidgetClosable |
		QDockWidget::DockWidgetMovable |
		QDockWidget::DockWidgetFloatable);
	addDockWidget(Qt::BottomDockWidgetArea, m_check_panel_dock);
	m_check_panel_dock->hide();

	connect(m_check_panel_dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
		if (visible && m_check_panel_dock) {
			m_check_panel_dock->setProject(currentProject());
		}
	});
}

/**
	@brief QETDiagramEditor::setUpCabinetLayoutDock
	The Cabinet layout dock: the devices of the project, to drag onto a
	cabinet layout folio (part 3 of pull request #1400). Hidden until it
	is asked for from the Display menu; hidden, it reads nothing.
*/
void QETDiagramEditor::setUpCabinetLayoutDock()
{
	m_cabinet_layout_dock = new CabinetLayoutDockWidget(this);
	m_cabinet_layout_dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	m_cabinet_layout_dock->setFeatures(
		QDockWidget::DockWidgetClosable |
		QDockWidget::DockWidgetMovable |
		QDockWidget::DockWidgetFloatable);
	addDockWidget(Qt::RightDockWidgetArea, m_cabinet_layout_dock);
	m_cabinet_layout_dock->hide();
}

/**
	@brief QETDiagramEditor::updateCabinetLayoutDock
	Tells the Cabinet layout dock the project and the folio shown
*/
void QETDiagramEditor::updateCabinetLayoutDock()
{
	if (!m_cabinet_layout_dock) return;
	m_cabinet_layout_dock->setProject(currentProject());
	DiagramView *dv = currentDiagramView();
	m_cabinet_layout_dock->setActiveFolio(dv ? dv->diagram() : nullptr);
}

/**
	@brief QETDiagramEditor::setUpPartsPanelDock
	The parts of the materials lists, to be dragged onto the folio: behind
	the collections, hidden until it is asked for in the Display menu.
*/
void QETDiagramEditor::setUpPartsPanelDock()
{
	m_parts_panel_dock = new PartsPanelDockWidget(this);
	m_parts_panel_dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	addDockWidget(Qt::RightDockWidgetArea, m_parts_panel_dock);
	tabifyDockWidget(m_qdw_elmt_collection, m_parts_panel_dock);
	m_parts_panel_dock->hide();
	connect(m_parts_panel_dock, &PartsPanelDockWidget::placeRequested,
			this, &QETDiagramEditor::placePart);
		//Asked for, it comes in front of the collections
	connect(m_parts_panel_dock->toggleViewAction(), &QAction::triggered, this, [this](bool on) {
		if (on) m_parts_panel_dock->raise();
	});
}

/**
	@brief QETDiagramEditor::updateLiveCheck
	Check while drawing (LiveCheck): start or stop it for the current
	project as the setting says, and show in the status bar how many
	findings the last edits brought in.
*/
void QETDiagramEditor::updateLiveCheck()
{
	QETProject *project = currentProject();
	const bool on = QetSettings::checkWhileDrawing();
	auto *check = project
			? project->findChild<LiveCheck *>(QString(), Qt::FindDirectChildrenOnly)
			: nullptr;
	if (on && project && !check) {
		check = new LiveCheck(project);
	}
	if (check) {
		connect(check, &LiveCheck::newsChanged, this,
				&QETDiagramEditor::updateLiveCheck, Qt::UniqueConnection);
		connect(check, &LiveCheck::unfinishedChanged, this,
				&QETDiagramEditor::updateLiveCheck, Qt::UniqueConnection);
		check->setListsUnfinished(QetSettings::listUnfinishedWhileDrawing());
		check->setActive(on);
	}
	if (!m_live_check_button) return;
	const int count = check ? int(check->news().size()) : 0;
	m_live_check_button->setVisible(count > 0);
	m_live_check_button->setText(tr("%n new finding(s)", nullptr, count));
	int left = 0;
	if (check)
		for (const auto &one : check->unfinished()) left += LiveCheck::countOf(one.finding);
	m_unfinished_button->setVisible(left > 0);
	m_unfinished_button->setText(tr("%n to finish", nullptr, left));
}

/**
	@brief QETDiagramEditor::fillUnfinishedMenu
	What the drawing still lacks, a submenu for each check; a click shows
	the place on its folio
*/
void QETDiagramEditor::fillUnfinishedMenu()
{
	QMenu *menu = m_unfinished_button->menu();
		//clear() keeps the menus inside it
	qDeleteAll(menu->findChildren<QMenu *>(QString(), Qt::FindDirectChildrenOnly));
	menu->clear();
	QPointer<QETProject> project = currentProject();
	auto *check = project
			? project->findChild<LiveCheck *>(QString(), Qt::FindDirectChildrenOnly)
			: nullptr;
	if (!check) return;
	constexpr int listed = 15;
	for (const auto kind : LiveCheck::unfinishedKinds()) {
		QMenu *sub = nullptr;
		int count = 0, findings = 0;
		const auto add = [this, project](QMenu *in, QStringList parts, const ProjectCheck::Place &place) {
			parts.removeAll(QString());
			QString text = parts.join(QStringLiteral(", "));
			text.replace(QLatin1Char('&'), QLatin1String("&&"));
			connect(in->addAction(text), &QAction::triggered, this, [this, project, place]() {
				if (project) CheckPanelDockWidget::showPlace(project, place, this);
			});
		};
		for (const auto &one : check->unfinished()) {
			if (one.kind != kind) continue;
			if (!sub) sub = menu->addMenu(QString());
			count += LiveCheck::countOf(one.finding);
			if (++findings > listed) continue;
			QList<ProjectCheck::Place> places;
			for (const auto &p : one.finding.places)
				if (p.canShow()) places << p;
			if (one.finding.each_place && places.size() > 1) {
				QString title = one.finding.text;
				QMenu *each = sub->addMenu(title.replace(QLatin1Char('&'), QLatin1String("&&")));
				for (const auto &p : places.mid(0, listed)) add(each, {p.text, p.folio, p.cell}, p);
				if (places.size() > listed)
					each->addAction(tr("%n more", nullptr, int(places.size()) - listed))->setEnabled(false);
				continue;
			}
			const ProjectCheck::Place place = places.value(0);
			QStringList parts {one.finding.text};
			for (const QString &part : {place.folio, place.cell})
				if (!part.isEmpty() && !one.finding.text.contains(part)) parts << part;
			add(sub, parts, place);
		}
		if (!sub) continue;
			//: %1 is a check, such as "Symbols with no wire", %2 how many
		sub->setTitle(tr("%1: %2").arg(ProjectCheck::title(kind)).arg(count));
		if (findings > listed)
			sub->addAction(tr("%n more", nullptr, findings - listed))->setEnabled(false);
	}
	menu->addSeparator();
	menu->addAction(m_check_project);
}

/**
	@brief QETDiagramEditor::fillLiveCheckMenu
	The findings of the last edits, each shown on its folio at a click;
	one with several places (two symbols of one label) lists them
*/
void QETDiagramEditor::fillLiveCheckMenu()
{
	QMenu *menu = m_live_check_button->menu();
		//clear() keeps the menus inside it
	qDeleteAll(menu->findChildren<QMenu *>(QString(), Qt::FindDirectChildrenOnly));
	menu->clear();
	QPointer<QETProject> project = currentProject();
	auto *check = project
			? project->findChild<LiveCheck *>(QString(), Qt::FindDirectChildrenOnly)
			: nullptr;
	if (!check) return;
	constexpr int listed = 15;
	const auto news = check->news();
	const auto more = [](QMenu *in, int count) {
		if (count > listed)
			in->addAction(tr("%n more", nullptr, count - listed))->setEnabled(false);
	};
	const auto add = [this, project](QMenu *in, QString text,
									 const ProjectCheck::Place &place) {
		text.replace(QLatin1Char('&'), QLatin1String("&&"));
		connect(in->addAction(text), &QAction::triggered, this, [this, project, place]() {
			if (project) CheckPanelDockWidget::showPlace(project, place, this);
		});
	};
	for (int i = 0 ; i < qMin(listed, int(news.size())) ; ++i) {
		const auto &finding = news.at(i).finding;
		QList<ProjectCheck::Place> places;
		for (const auto &place : finding.places)
			if (place.canShow()) places << place;
		if (places.size() < 2) {
			add(menu, finding.text, places.value(0));
			continue;
		}
		QString title = finding.text;
		QMenu *sub = menu->addMenu(title.replace(QLatin1Char('&'), QLatin1String("&&")));
		for (const auto &place : places.mid(0, listed)) {
			QStringList parts {place.text, place.folio, place.cell};
			parts.removeAll(QString());
			add(sub, parts.join(QStringLiteral(", ")), place);
		}
		more(sub, int(places.size()));
	}
	more(menu, int(news.size()));
	menu->addSeparator();
	QPointer<LiveCheck> asked = check;
	connect(menu->addAction(tr("Do not report these again")), &QAction::triggered,
			this, [asked]() {if (asked) asked->dismiss();});
	menu->addAction(m_check_project);
}

/**
	@brief QETDiagramEditor::setUpActions
	Set up all Qaction
*/
void QETDiagramEditor::setUpActions()
{
		//Export to another file type (jpeg, dxf etc...)
	m_export_to_images = new QAction(QET::Icons::DocumentExport,  tr("&Export"), this);
	ShortcutManager::instance().registerAction(m_export_to_images, "diagrameditor.export_to_images", tr("Diagram editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_X);
	m_export_to_images->setStatusTip(tr("Exports the current sheet to another format", "status bar tip"));
	connect(m_export_to_images, &QAction::triggered, [this]() {
		ProjectView *current_project = currentProjectView();
		if (current_project) {
			current_project -> exportProject();
		}
	});

		//Print
	m_print = new QAction(QET::Icons::DocumentPrint,   tr("Print"),  this);
	ShortcutManager::instance().registerAction(m_print, "diagrameditor.print", tr("Diagram editors"), QKeySequence::Print);
	m_print->setStatusTip(tr("Prints one or more sheet of the current project", "status bar tip"));
	connect(m_print, &QAction::triggered, [this]() {
		auto project = currentProject();
		if (project) {
			ProjectPrintWindow::launchDialog(project, QPrinter::NativeFormat ,this);
		}
	});

		//export to pdf
	m_export_to_pdf = new QAction(QET::Icons::PDF, tr("Export in pdf"), this);
	ShortcutManager::instance().registerAction(m_export_to_pdf, "diagrameditor.export_to_pdf", tr("Diagram editors"), QKeySequence());
	m_export_to_pdf->setStatusTip(tr("Export one or more sheets of the current project", "status bar tip"));
	connect(m_export_to_pdf, &QAction::triggered, [this] () {
		auto project = currentProject();
		if (project) {
			ProjectPrintWindow::launchDialog(project, QPrinter::PdfFormat, this);
		}
	});

		//Quit editor
	m_quit_editor = new QAction(QET::Icons::ApplicationExit, tr("&Quit"),  this);
	ShortcutManager::instance().registerAction(m_quit_editor, "diagrameditor.quit", tr("Diagram editors"), Qt::CTRL | Qt::Key_Q);
	m_quit_editor->setStatusTip(tr("Closes QElectroTech", "status bar tip"));
	connect(m_quit_editor, &QAction::triggered, this, &QETDiagramEditor::close);

		//Undo
	undo = undo_group.createUndoAction(this, tr("Undo"));
	undo->setIcon(QET::Icons::EditUndo);
	ShortcutManager::instance().registerAction(undo, "diagrameditor.undo", tr("Diagram editors"), QKeySequence::Undo);
	undo->setStatusTip(tr("Undoes the previous action", "status bar tip"));
		//Redo
	redo = undo_group.createRedoAction(this, tr("Redo"));
	redo->setIcon(QET::Icons::EditRedo);
	ShortcutManager::instance().registerAction(redo, "diagrameditor.redo", tr("Diagram editors"), QKeySequence::Redo);
	redo->setStatusTip(tr("Restores the undone action", "status bar tip"));

		//cut copy past
	m_cut   = new QAction(QET::Icons::EditCut,   tr("Cu&t"), this);
	m_copy  = new QAction(QET::Icons::EditCopy,  tr("&Copy"), this);
	m_paste = new QAction(QET::Icons::EditPaste, tr("&Paste"), this);
	m_paste_origin = new QAction(QET::Icons::EditPaste, tr("Paste at the original position"), this);
	m_paste_element_info = new QAction(QET::Icons::EditPaste, tr("Paste element information"), this);

	ShortcutManager::instance().registerAction(m_cut, "diagrameditor.cut", tr("Diagram editors"), QKeySequence::Cut);
	ShortcutManager::instance().registerAction(m_copy, "diagrameditor.copy", tr("Diagram editors"), QKeySequence::Copy);
	ShortcutManager::instance().registerAction(m_paste, "diagrameditor.paste", tr("Diagram editors"), QKeySequence::Paste);
	ShortcutManager::instance().registerAction(m_paste_origin, "diagrameditor.paste_origin", tr("Diagram editors"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V));
		//No default shortcut: Ctrl+Shift+V is taken by m_paste_origin.
	ShortcutManager::instance().registerAction(m_paste_element_info, "diagrameditor.paste_element_info", tr("Diagram editors"), QKeySequence());

	m_paste_lock_x = new QAction(tr("Lock X axis (paste mode)"), this);
	m_paste_lock_x->setStatusTip(tr("Locks the X coordinate while positioning a paste, so items move only along Y", "status bar tip"));
	m_paste_lock_x->setEnabled(false);
	ShortcutManager::instance().registerAction(
		m_paste_lock_x, "diagrameditor.paste_lock_x",
		tr("Diagram editors"), QKeySequence(Qt::Key_X));

	m_paste_lock_y = new QAction(tr("Lock Y axis (paste mode)"), this);
	m_paste_lock_y->setStatusTip(tr("Locks the Y coordinate while positioning a paste, so items move only along X", "status bar tip"));
	m_paste_lock_y->setEnabled(false);
	ShortcutManager::instance().registerAction(
		m_paste_lock_y, "diagrameditor.paste_lock_y",
		tr("Diagram editors"), QKeySequence(Qt::Key_Y));

	m_cut   -> setStatusTip(tr("Puts selected elements into the clipboard", "status bar tip"));
	m_copy  -> setStatusTip(tr("Copies selected elements", "status bar tip"));
	m_paste -> setStatusTip(tr("Pastes elements from the clipboard into the sheet", "status bar tip"));
	m_paste_origin -> setStatusTip(tr("Places the clipboard's items at their original position and moves the cursor to that point", "status bar tip"));
	m_paste_element_info -> setStatusTip(tr("Copies the filled-in information of the element on the clipboard to the selected elements", "status bar tip"));
	m_paste_element_info -> setEnabled(false);

	connect(m_cut, &QAction::triggered, [this]() {
		if (currentDiagramView())
			currentDiagramView()->cut();
	});
	connect(m_copy, &QAction::triggered, [this]() {
		if (currentDiagramView())
			currentDiagramView()->copy();
	});

		//Both paste shortcuts share one starter; they differ only in the
		//placement mode handed to DiagramEventAddPaste.
	const auto start_paste = [this](DiagramEventAddPaste::PastePlacement placement) {
		auto *dv = currentDiagramView();
		if (!dv || !dv->diagram()) return;

			//Paste as a placement rather than dropping the items straight
			//down. Pasting in place put the copy exactly on top of the
			//original, where it was easy to miss entirely; now it appears
			//under the cursor and follows it until a click, Return, or Escape
			//to cancel -- the same interaction as placing a new element.
			//
			//dv->lastMousePos() (an ordinary Qt mouse-move position), not
			//QCursor::pos() (a global, OS-level cursor query): several
			//window managers and compositors -- Wayland in particular --
			//silently refuse that query, returning a stale or wrong
			//position, which is exactly what made the pasted content land
			//far from the cursor instead of under it.
		const QPoint last_pos = dv->lastMousePos();
		const QPoint view_pos = (last_pos.x() >= 0 && dv->viewport()->rect().contains(last_pos))
				? last_pos
				: dv->viewport()->rect().center();
		const QPointF start_pos = dv->mapToScene(view_pos);

			//A paste still on the mouse is taken away first: its symbols have
			//the uuids of those cut, and the new paste would take them for
			//symbols still in place and make a copy (CutPaste::isMove())
		dv->diagram()->clearEventInterface();
		dv->diagram()->setEventInterface(
					new DiagramEventAddPaste(dv->diagram(), start_pos, placement));
		dv->setFocus(Qt::OtherFocusReason);
	};
	connect(m_paste, &QAction::triggered, [start_paste]() {
		start_paste(DiagramEventAddPaste::UnderCursor);
	});
	connect(m_paste_origin, &QAction::triggered, [start_paste]() {
		start_paste(DiagramEventAddPaste::AtOrigin);
	});
	connect(m_paste_element_info, &QAction::triggered,
			this, &QETDiagramEditor::pasteElementInformations);

	//Format painter actions
	m_copy_text_format  = new QAction(QET::Icons::CopyElementTextFormat,  tr("Copy text format"), this);
	m_apply_text_format = new QAction(QET::Icons::ApplyElementTextFormat, tr("Apply text format"), this);

	ShortcutManager::instance().registerAction(m_copy_text_format, "diagrameditor.copy_text_format", tr("Diagram editors"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_C));
	ShortcutManager::instance().registerAction(m_apply_text_format, "diagrameditor.apply_text_format", tr("Diagram editors"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_V));

	m_copy_text_format  -> setStatusTip(tr("Copy the text format of the selected element as a template", "status bar tip"));
	m_apply_text_format -> setStatusTip(tr("Apply the copied text format to the selected elements", "status bar tip"));

	connect(m_copy_text_format,  &QAction::triggered, this, &QETDiagramEditor::copyTextFormat);
	connect(m_apply_text_format, &QAction::triggered, this, &QETDiagramEditor::applyTextFormat);

		//The texts of the selected symbols, label and notes, as one block at
		//one of nine points around the symbol: the nine points of the text
		//alignment dialog. A click places them at the point chosen last.
	const auto chosen_point = []() {
		return Qt::Alignment(QSettings().value(QStringLiteral("diagrameditor/place_texts_point"),
											   int(Qt::AlignLeft | Qt::AlignVCenter)).toInt());
	};
		//The button shows where its click will put the texts
	m_place_texts = new QAction(SymbolTextPlacement::icon(chosen_point()), tr("Place symbol texts"), this);
	m_place_texts->setStatusTip(tr("Place the label and the notes of the selected symbols as one block beside them", "status bar tip"));
	ShortcutManager::instance().registerAction(m_place_texts, "diagrameditor.place_symbol_texts", tr("Diagram editors"), QKeySequence());
	{
		auto *menu = new QMenu(this);
		auto *grid_widget = new QWidget(menu);
		auto *grid = new QGridLayout(grid_widget);
		grid->setContentsMargins(6, 6, 6, 6);
		grid->setSpacing(2);
		const struct { Qt::Alignment where; const char *tip; } points[] = {
			{Qt::AlignLeft | Qt::AlignTop,        QT_TR_NOOP("Above, left")},
			{Qt::AlignHCenter | Qt::AlignTop,     QT_TR_NOOP("Above")},
			{Qt::AlignRight | Qt::AlignTop,       QT_TR_NOOP("Above, right")},
			{Qt::AlignLeft | Qt::AlignVCenter,    QT_TR_NOOP("Left")},
			{Qt::AlignCenter,                     QT_TR_NOOP("On the symbol")},
			{Qt::AlignRight | Qt::AlignVCenter,   QT_TR_NOOP("Right")},
			{Qt::AlignLeft | Qt::AlignBottom,     QT_TR_NOOP("Below, left")},
			{Qt::AlignHCenter | Qt::AlignBottom,  QT_TR_NOOP("Below")},
			{Qt::AlignRight | Qt::AlignBottom,    QT_TR_NOOP("Below, right")}};
		int n = 0;
		for (const auto &point : points)
		{
			auto *button = new QToolButton(grid_widget);
			button->setIcon(SymbolTextPlacement::icon(point.where));
			button->setIconSize(QSize(32, 32));
			button->setToolTip(tr(point.tip));
			button->setObjectName(QStringLiteral("place_texts_%1").arg(n));
			button->setFixedSize(38, 38);
			button->setAutoRaise(true);
			const Qt::Alignment where = point.where;
			connect(button, &QToolButton::clicked, this, [this, menu, where]() {
				menu->close();
				QSettings().setValue(QStringLiteral("diagrameditor/place_texts_point"), int(where));
				m_place_texts->setIcon(SymbolTextPlacement::icon(where));
				placeSymbolTexts(where);
			});
			grid->addWidget(button, n / 3, n % 3);
			++n;
		}
		auto *grid_action = new QWidgetAction(menu);
		grid_action->setDefaultWidget(grid_widget);
		menu->addAction(grid_action);
		m_place_texts->setMenu(menu);
	}
	connect(m_place_texts, &QAction::triggered, this, [this, chosen_point]() {
		placeSymbolTexts(chosen_point());
	});

	m_text_destination = new QAction(tr("Reference destination..."), this);
	m_text_destination->setStatusTip(tr("Make the selected free texts links to a folio: Ctrl-click opens it, and a PDF export keeps the link", "status bar tip"));
	ShortcutManager::instance().registerAction(m_text_destination, "diagrameditor.text_destination", tr("Diagram editors"), QKeySequence());
	connect(m_text_destination, &QAction::triggered, this, [this]() {
		DiagramView *dv = currentDiagramView();
		if (!dv || !dv->diagram() || dv->diagram()->isReadOnly() || !dv->diagram()->project()) return;
		QList<IndependentTextItem *> texts;
		const auto selected = dv->diagram()->selectedItems();
		for (QGraphicsItem *item : selected)
			if (auto *text = dynamic_cast<IndependentTextItem *>(item)) texts << text;
		if (texts.isEmpty()) return;
		TextDestinationDialog dialog(dv->diagram()->project(), texts.first()->destination(), this);
		if (dialog.exec() != QDialog::Accepted) return;
		auto *undo = new QUndoCommand(dialog.destination().isNull() ? tr("Remove reference destination")
																	 : tr("Assign reference destination"));
		for (IndependentTextItem *text : std::as_const(texts))
			if (text->destination() != dialog.destination())
				new QPropertyUndoCommand(text, "destination", QVariant::fromValue(text->destination()),
										 QVariant::fromValue(dialog.destination()), undo);
		if (undo->childCount()) dv->diagram()->undoStack().push(undo);
		else delete undo;
	});

	m_show_as_dot = new QAction(tr("Show as a dot"), this);
	m_show_as_dot->setCheckable(true);
	m_show_as_dot->setStatusTip(tr("Draws the selected T-junctions as their lines and a dot where they meet", "status bar tip"));
	ShortcutManager::instance().registerAction(m_show_as_dot, "diagrameditor.show_as_dot", tr("Diagram editors"), QKeySequence());
	connect(m_show_as_dot, &QAction::triggered, this, &QETDiagramEditor::showSelectedAsDot);

	m_text_clearance = new QAction(tr("Keep texts clear of wires..."), this);
	m_text_clearance->setStatusTip(tr("Move the texts that sit on a wire off it, in one undo step", "status bar tip"));
	ShortcutManager::instance().registerAction(m_text_clearance, "diagrameditor.text_clearance", tr("Diagram editors"), QKeySequence());
	connect(m_text_clearance, &QAction::triggered, this, [this]() {
		DiagramView *dv = currentDiagramView();
		if (!dv || !dv->diagram() || dv->diagram()->isReadOnly()) return;
		TextClearanceDialog dialog(dv->diagram(), this);
		if (dialog.exec() != QDialog::Accepted) return;
		if (QUndoCommand *undo = TextClearance::command(dialog.plan()))
			dv->diagram()->undoStack().push(undo);
	});

	m_replace_symbols = new QAction(QET::Icons::Element, tr("Replace the symbols..."), this);
	m_replace_symbols->setStatusTip(tr("Replaces the selected symbols by a symbol from a collection, keeping their place, label and wires", "status bar tip"));
	ShortcutManager::instance().registerAction(m_replace_symbols, "diagrameditor.replace_symbols", tr("Diagram editors"), QKeySequence());
	connect(m_replace_symbols, &QAction::triggered, this, &QETDiagramEditor::replaceSelectedSymbols);

	m_join_terminal = new QAction(QET::Icons::TerminalStrip, tr("Join to a terminal block..."), this);
	m_join_terminal->setStatusTip(tr("Makes the selected terminal symbol one more drawing of a terminal block of a terminal strip", "status bar tip"));
	ShortcutManager::instance().registerAction(m_join_terminal, "diagrameditor.join_terminal", tr("Diagram editors"), QKeySequence());
	connect(m_join_terminal, &QAction::triggered, this, &QETDiagramEditor::joinSelectedTerminal);
		//The terminal strips say whether there is a block to join, and they
		//change with the selection left as it is: an undo, their editor
	connect(&undo_group, &QUndoGroup::indexChanged,
			this, &QETDiagramEditor::updateJoinTerminalAction, Qt::QueuedConnection);

		//Circuit types and instances: a circuit drawn once and used many
		//times (IEC 61082-1 11.2, discussion #2207)
	m_make_circuit_type = new QAction(QET::Icons::Element, tr("Make circuit type..."), this);
	m_make_circuit_type->setStatusTip(tr("Makes a circuit type of the selection, to insert as instances", "status bar tip"));
	ShortcutManager::instance().registerAction(m_make_circuit_type, "diagrameditor.make_circuit_type", tr("Diagram editors"), QKeySequence());
	connect(m_make_circuit_type, &QAction::triggered, this, &QETDiagramEditor::makeCircuitType);
	m_insert_circuit_instance = new QAction(QET::Icons::Element, tr("Insert circuit instance..."), this);
	m_insert_circuit_instance->setStatusTip(tr("Puts an instance of a circuit type on the folio, with its designation and value set", "status bar tip"));
	ShortcutManager::instance().registerAction(m_insert_circuit_instance, "diagrameditor.insert_circuit_instance", tr("Diagram editors"), QKeySequence());
	connect(m_insert_circuit_instance, &QAction::triggered, this, &QETDiagramEditor::insertCircuitInstance);
	m_edit_circuit_types = new QAction(QET::Icons::Element, tr("Circuit types..."), this);
	m_edit_circuit_types->setStatusTip(tr("Edits the value sets and ports of the project's circuit types. Instances already placed keep the drawing and values they were inserted with", "status bar tip"));
	ShortcutManager::instance().registerAction(m_edit_circuit_types, "diagrameditor.edit_circuit_types", tr("Diagram editors"), QKeySequence());
	connect(m_edit_circuit_types, &QAction::triggered, this, &QETDiagramEditor::editCircuitTypes);
	m_detach_circuit_instance = new QAction(QET::Icons::Element, tr("Detach from circuit instance"), this);
	m_detach_circuit_instance->setStatusTip(tr("The selected circuit instances become ordinary drawing", "status bar tip"));
	ShortcutManager::instance().registerAction(m_detach_circuit_instance, "diagrameditor.detach_circuit_instance", tr("Diagram editors"), QKeySequence());
	connect(m_detach_circuit_instance, &QAction::triggered, this, &QETDiagramEditor::detachCircuitInstances);

		//Duplicate: copy the selection and place it at a configured,
		//grid-step offset immediately -- no interactive follow-the-
		//cursor step, unlike Ctrl+V above. That is deliberate (#991):
		//the point of a duplicate shortcut is repeatable, unattended
		//stamping (configure the offset once, then tap Ctrl+D to lay
		//out a row), which an interactive placement would interrupt on
		//every press.
	m_duplicate = new QAction(QET::Icons::EditCopy, tr("&Duplicate"), this);
	ShortcutManager::instance().registerAction(m_duplicate, "diagrameditor.duplicate", tr("Diagram editors"), Qt::CTRL | Qt::Key_D);
	m_duplicate->setStatusTip(tr("Copies the selection, offset by the configured spacing", "status bar tip"));
	connect(m_duplicate, &QAction::triggered, [this]() {
		auto *dv = currentDiagramView();
		if (!dv || !dv->diagram()) return;

			//The copy on the mouse, put down with a click, when so set
			//(Settings > General, off by default)
		if (DiagramEventAddPaste::duplicateFollowsMouse()) {
			if (dv->diagram()->isReadOnly() || dv->diagram()->selectedItems().isEmpty()) return;
			const QPoint last_pos = dv->lastMousePos();
			const QPoint view_pos = (last_pos.x() >= 0 && dv->viewport()->rect().contains(last_pos))
					? last_pos
					: dv->viewport()->rect().center();
			dv->diagram()->setEventInterface(new DiagramEventAddPaste(
				dv->diagram(), dv->mapToScene(view_pos), DiagramEventAddPaste::UnderCursor,
				dv->diagram()->selectionFragment().toString()));
			return;
		}

			//Ask the first time only -- every later press reuses whatever
			//was confirmed then, so the shortcut can be tapped repeatedly
			//without an interruption each time. m_configure_duplicate
			//below is the deliberate way back into this dialog.
		if (!DuplicateOffsetDialog::hasSavedStepOffset()) {
			DuplicateOffsetDialog dialog(this);
			if (dialog.exec() != QDialog::Accepted) return;
			dialog.save();
		}
			//A setting, off by default: the offset is then learned from
			//the move given to the copy just made, not the spacing
		if (DuplicateOffsetDialog::savedRepeatsMove())
			dv->duplicateRepeatingMove();
		else
			dv->duplicate(DuplicateOffsetDialog::savedStepOffset());
	});

		//Reopens the dialog above on demand, to change the spacing or
		//direction a later Ctrl+D should use. Enabled unconditionally
		//(see slot_updateComplexActions()): it only ever writes a
		//setting, so it does not need a diagram open or anything
		//selected the way m_duplicate itself does. Ctrl+Shift+D, beside
		//Ctrl+D: it only opens the dialog, it does not duplicate.
	m_configure_duplicate = new QAction(tr("Configure duplication..."), this);
	ShortcutManager::instance().registerAction(m_configure_duplicate, "diagrameditor.configure_duplicate", tr("Diagram editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_D);
	m_configure_duplicate->setStatusTip(tr("Choose the spacing and direction used by Duplicate", "status bar tip"));
	connect(m_configure_duplicate, &QAction::triggered, [this]() {
		DuplicateOffsetDialog dialog(this);
		if (dialog.exec() == QDialog::Accepted) {
			dialog.save();
		}
	});

		//Reset conductor path
	m_conductor_reset = new QAction(QET::Icons::ConductorSettings,     tr("Reset conductors"),        this);
	ShortcutManager::instance().registerAction(m_conductor_reset, "diagrameditor.conductor_reset", tr("Diagram editors"), Qt::CTRL | Qt::Key_K);
	m_conductor_reset->setStatusTip(tr("Reset the conductors path ignoring the user changes", "status bar tip"));
	connect(m_conductor_reset, &QAction::triggered, [this]() {
		if (DiagramView *dv = currentDiagramView())
			dv->resetConductors();
	});

		//AutoConductor
	m_auto_conductor = new QAction   (QET::Icons::Autoconnect, tr("Automatic creation conductor (s)","Tool tip of auto conductor"), this);
	m_auto_conductor->setStatusTip (tr("Using the automatic creation of conductor (s) when possible", "Status tip of auto conductor"));
	m_auto_conductor->setCheckable (true);
	connect(m_auto_conductor, &QAction::triggered, [this](bool ac) {
		if (ProjectView *pv = currentProjectView())
			pv->project()->setAutoConductor(ac);
	});
		//Registered with no default sequence on purpose. This is a
		//setting some people toggle constantly and others never touch,
		//so it earns a place in the Shortcuts page rather than a key of
		//its own taken from the ones still free. Asked for on the forum
		//(viewtopic.php?pid=23296): "est il possible dans les raccourcis
		//d'ajouter un pour création automatique de conducteur ?"
	ShortcutManager::instance().registerAction(m_auto_conductor, "diagrameditor.auto_conductor", tr("Diagram editors"), QKeySequence());

		//AutoBreakConductor
	m_auto_break_conductor = new QAction   (QET::Icons::Conductor, tr("Automatic disconnection of conductor(s)","Tool tip of auto break conductor"), this);
	ShortcutManager::instance().registerAction(m_auto_break_conductor, "diagrameditor.auto_break_conductor", tr("Diagram editors"), QKeySequence());
	m_auto_break_conductor->setStatusTip (tr("Automatically cut existing conductors when placing an element", "Status tip of auto break conductor"));
	m_auto_break_conductor->setCheckable (true);
	{
		QSettings settings;
		m_auto_break_conductor->setChecked(settings.value("diagrameditor/auto_break_conductor", false).toBool());
	}
	connect(m_auto_break_conductor, &QAction::triggered, [this](bool abc) {
		QSettings settings;
		settings.setValue("diagrameditor/auto_break_conductor", abc);
		if (ProjectView *pv = currentProjectView())
			pv->project()->setAutoBreakConductor(abc);
	});

		//Live AutoConnect: automatic wires are removed and found again as
		//symbols move, see AutoConnect. Chosen once, by File > New project
		//with automatic connections; the entry only shows the project's kind
	m_live_auto_connect = new QAction(QET::Icons::Autoconnect, tr("Automatic connections (chosen when the project is created)"), this);
	m_live_auto_connect->setStatusTip(tr("Terminals in line connect to the next free terminal they face, and are disconnected again when moved out of line"));
	m_live_auto_connect->setCheckable(true);
	m_live_auto_connect->setEnabled(false);

	m_connect_aligned = new QAction(QET::Icons::Autoconnect, tr("Connect aligned terminals on this folio"), this);
	m_connect_aligned->setStatusTip(tr("Connect every free terminal of the folio to the next free terminal it faces"));
	ShortcutManager::instance().registerAction(m_connect_aligned, "diagrameditor.connect_aligned", tr("Diagram editors"), QKeySequence());
	connect(m_connect_aligned, &QAction::triggered, [this]() {
		DiagramView *dv = currentDiagramView();
		if (!dv || !dv->diagram())
			return;
		Diagram *diagram = dv->diagram();
		auto *undo = new QUndoCommand(tr("Connect aligned terminals"));
		if (AutoConnect::connectWholeDiagram(diagram, undo))
			diagram->undoStack().push(undo);
		else
			delete undo;
	});

		//The label of each terminal strip at its first terminal, as in EPLAN
	m_terminal_strip_labels = new QAction(QET::Icons::TerminalStrip, tr("Show terminal strip labels at their first terminal"), this);
	m_terminal_strip_labels->setStatusTip(tr("The label of each terminal strip stands at its first terminal on every folio and moves with it"));
	m_terminal_strip_labels->setCheckable(true);
	ShortcutManager::instance().registerAction(m_terminal_strip_labels, "diagrameditor.terminal_strip_labels", tr("Diagram editors"), QKeySequence());
	connect(m_terminal_strip_labels, &QAction::triggered, [this](bool on) {
		if (ProjectView *pv = currentProjectView())
			pv->project()->setTerminalStripLabelsShown(on);
	});

		//The bridges of the terminal strip editor, drawn between the terminals
	m_terminal_strip_bridges = new QAction(QET::Icons::TerminalStrip, tr("Show terminal strip bridges between their terminals"), this);
	m_terminal_strip_bridges->setStatusTip(tr("Two bridged terminals side by side in a row are joined by a line on every folio"));
	m_terminal_strip_bridges->setCheckable(true);
	ShortcutManager::instance().registerAction(m_terminal_strip_bridges, "diagrameditor.terminal_strip_bridges", tr("Diagram editors"), QKeySequence());
	connect(m_terminal_strip_bridges, &QAction::triggered, [this](bool on) {
		if (ProjectView *pv = currentProjectView())
			pv->project()->setTerminalStripBridgesShown(on);
	});

		//Bridges as electrical connections: one potential, one wire number
	m_bridges_join_potential = new QAction(QET::Icons::TerminalStrip, tr("Bridges join the circuit"), this);
	m_bridges_join_potential->setStatusTip(tr("Terminals joined by a bridge share one potential: one wire number, and potential-wide edits cross the bridge"));
	m_bridges_join_potential->setCheckable(true);
	ShortcutManager::instance().registerAction(m_bridges_join_potential, "diagrameditor.bridges_join_potential", tr("Diagram editors"), QKeySequence());
	connect(m_bridges_join_potential, &QAction::triggered, [this](bool on) {
		if (ProjectView *pv = currentProjectView()) {
			QETProject *project = pv->project();
			if (project->bridgesJoinPotential() == on) return;
				//Ticking it changes what is one potential: one undo step
			auto *undo = new QPropertyUndoCommand(project, "bridgesJoinPotential",
												  !on, on);
			undo->setText(on ? tr("Make bridges join the circuit")
							 : tr("Make bridges documentation only"));
			project->undoStack()->push(undo);
		}
	});

		//The symbols joined as one terminal as one circuit (issue #2136)
	m_joined_terminals_one_circuit =
			new QAction(QET::Icons::TerminalStrip,
			tr("Joined terminals are one circuit"), this);
	m_joined_terminals_one_circuit->setStatusTip(tr(
			"Symbols joined as one terminal share one potential: one wire "
			"number, and potential-wide edits cross from one to the other"));
	m_joined_terminals_one_circuit->setCheckable(true);
	ShortcutManager::instance().registerAction(m_joined_terminals_one_circuit,
			"diagrameditor.joined_terminals_one_circuit",
			tr("Diagram editors"), QKeySequence());
	connect(m_joined_terminals_one_circuit, &QAction::triggered,
			[this](bool on) {
		if (ProjectView *pv = currentProjectView()) {
			QETProject *project = pv->project();
			if (project->joinedTerminalsOneCircuit() == on) return;
			auto *undo = new QPropertyUndoCommand(project,
					"joinedTerminalsOneCircuit", !on, on);
			undo->setText(on ? tr("Make joined terminals one circuit")
							 : tr("Keep the circuits of joined terminals "
								  "apart"));
			project->undoStack()->push(undo);
		}
	});

		//Terminals with the same label as one terminal block drawn on
		//several folios (issue #2136): off by default, joins by hand
	m_terminals_join_by_label =
			new QAction(QET::Icons::TerminalStrip,
			tr("Join terminals with the same label"), this);
	m_terminals_join_by_label->setStatusTip(tr(
			"Terminal symbols with the same label in one terminal strip are "
			"one terminal drawn on several folios"));
	m_terminals_join_by_label->setCheckable(true);
	ShortcutManager::instance().registerAction(m_terminals_join_by_label,
			"diagrameditor.terminals_join_by_label", tr("Diagram editors"),
			QKeySequence());
	connect(m_terminals_join_by_label, &QAction::triggered, [this](bool on) {
		if (ProjectView *pv = currentProjectView()) {
			QETProject *project = pv->project();
			if (project->terminalsJoinByLabel() == on) return;
				//Ticking it joins what it finds, in the same undo step;
				//unticking it joins and unjoins nothing
			QUndoStack *stack = project->undoStack();
			stack->beginMacro(on ? tr("Join terminals with the same label")
								 : tr(
										"Stop joining terminals with the same "
										"label"));
			stack->push(
					new QPropertyUndoCommand(project, "terminalsJoinByLabel",
					!on, on));
			if (on) {
				for (TerminalStrip *strip : project->terminalStrip()) {
					JoinTerminalsCommand::pushSameLabelJoins(strip, stack,
							this);
				}
			}
			stack->endMacro();
		}
	});

		//Diagram background color picker
	m_background_color_button = new DiagramBgColorToolButton(this, this);
	ShortcutManager::instance().registerAction(m_background_color_button->darkModeAction(),
						   "diagrameditor.dark_mode", tr("Diagram editors"), QKeySequence());

		//Draw or not the background grid
	m_draw_grid = new QAction ( QET::Icons::Grid, tr("Display the grid"), this);
	ShortcutManager::instance().registerAction(m_draw_grid, "diagrameditor.draw_grid", tr("Diagram editors"), QKeySequence());
	m_draw_grid->setStatusTip(tr("Display or hide the grid of sheet"));
	QSettings settings;
	m_draw_grid->setCheckable(true);
	m_draw_grid->setChecked(settings.value("diagrameditor/grid_display_startup", true).toBool());
	connect(m_draw_grid, &QAction::triggered, [this](bool checked) {
			//The folio's own setting: folios() builds nothing
		foreach (ProjectView *prjv, this->openedProjects())
			foreach (Diagram *d, prjv->project()->folios()) {
				d->setDisplayGrid(checked);
				d->update();
			}
	});

		//A crosshair across the whole folio under the mouse, to see
		//whether symbols and terminals are in line
	m_crosshair = new QAction(tr("Folio-wide crosshair"), this);
	ShortcutManager::instance().registerAction(m_crosshair, "diagrameditor.crosshair", tr("Diagram editors"), QKeySequence());
	m_crosshair->setStatusTip(tr("Show two lines across the whole folio under the mouse, to see whether parts are in line"));
	m_crosshair->setCheckable(true);
	m_crosshair->setChecked(DiagramView::crosshairShown());
	connect(m_crosshair, &QAction::triggered, [this](bool checked) {
		DiagramView::setCrosshairShown(checked);
		for (DiagramView *view : findChildren<DiagramView *>())
			view->viewport()->update();
	});

		//Snap to the grid, on or off: off, the pointer and whatever is
		//moved or placed go to the nearest point, as with Ctrl held
	m_grid_snap = new QAction(gridSnapIcon(), tr("Snap to the grid"), this);
	ShortcutManager::instance().registerAction(m_grid_snap, "diagrameditor.grid_snap", tr("Diagram editors"),
						   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G));
	m_grid_snap->setStatusTip(tr("Snap the pointer and what is moved or placed to the grid; off, they go to the nearest point"));
	m_grid_snap->setCheckable(true);
	m_grid_snap->setChecked(Diagram::gridSnap());
	connect(m_grid_snap, &QAction::triggered, this, [this](bool on) {
		Diagram::setGridSnap(on);
		updateGridStepButton();
	});

		//The grid step, fine, medium or coarse: align blocks on a coarse
		//grid, work them out on a fine one
	m_grid_step_menu = new QMenu(tr("Grid step"), this);
	m_grid_step_menu->setIcon(QET::Icons::Grid);
	m_grid_step_button = new QToolButton(this);
	m_grid_step_button->setMenu(m_grid_step_menu);
	m_grid_step_button->setPopupMode(QToolButton::InstantPopup);
	m_grid_step_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_grid_step_button->setToolTip(tr("The step of the grid that symbols, conductors and the pointer snap to"));
	auto grid_step_group = new QActionGroup(this);
	const struct { const char *id; const char *name; int step; Qt::Key key; } grid_steps[] = {
		{"diagrameditor.grid_step_fine",   QT_TR_NOOP("Fine (5)"),    5, Qt::Key_1},
		{"diagrameditor.grid_step_medium", QT_TR_NOOP("Medium (10)"), 10, Qt::Key_2},
		{"diagrameditor.grid_step_coarse", QT_TR_NOOP("Coarse (20)"), 20, Qt::Key_3},
	};
	for (const auto &grid_step : grid_steps)
	{
		QAction *action = m_grid_step_menu->addAction(tr(grid_step.name));
		ShortcutManager::instance().registerAction(action, grid_step.id, tr("Diagram editors"),
							   QKeySequence(Qt::CTRL | Qt::ALT | grid_step.key));
		action->setCheckable(true);
		action->setData(grid_step.step);
		grid_step_group->addAction(action);
	}
	connect(grid_step_group, &QActionGroup::triggered, this, [this](QAction *action) {
		QSettings settings;
		settings.setValue(FolioGrid::x_key, action->data());
		settings.setValue(FolioGrid::y_key, action->data());
		updateGridStepButton();
		for (DiagramView *view : findChildren<DiagramView *>())
			view->viewport()->update();
	});
	updateGridStepButton();

		//Snap step for dragged texts, as a fraction of the folio grid
	m_text_grid_menu = new QMenu(tr("Text grid"), this);
	m_text_grid_menu->setIcon(QET::Icons::Grid);
	m_text_grid_menu->setToolTipsVisible(true);
	m_text_grid_button = new QToolButton(this);
	m_text_grid_button->setMenu(m_text_grid_menu);
	m_text_grid_button->setPopupMode(QToolButton::InstantPopup);
	m_text_grid_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_text_grid_button->setToolTip(tr("Snap grid for texts moved with the mouse.\n"
									  "Hold Ctrl while moving to place freely."));
	auto text_grid_group = new QActionGroup(this);
	for (const qreal divisor : TextGrid::divisors)
	{
		QAction *action = m_text_grid_menu->addAction(
					divisor > 0 ? TextGrid::ratioLabel(divisor) : tr("Disabled"));
		action->setCheckable(true);
		action->setData(divisor);
		text_grid_group->addAction(action);
	}
	connect(text_grid_group, &QActionGroup::triggered, this, [](QAction *action) {
		QSettings().setValue(TextGrid::settings_key, action->data());
		emit QETApp::instance()->textGridChanged();
	});
	m_text_grid_menu->addSeparator();
	QAction *text_middle = m_text_grid_menu->addAction(tr("Snap the middle of the text"));
	text_middle->setToolTip(tr("Puts the middle of a moved text on the grid instead of the top "
							   "left corner of its frame, e.g. a terminal number centred on a grid line."));
	text_middle->setCheckable(true);
	text_middle->setChecked(QSettings().value(TextGrid::middle_key, false).toBool());
	connect(text_middle, &QAction::toggled, this, [](bool on) {
		QSettings().setValue(TextGrid::middle_key, on);
	});
	connect(QETApp::instance(), &QETApp::textGridChanged,
			this, &QETDiagramEditor::updateTextGridButton);
	updateTextGridButton();

	// Draw or not the custom guides
	m_draw_guides = new QAction ( QIcon::fromTheme("guides"), tr("View the guides"), this);
	ShortcutManager::instance().registerAction(m_draw_guides, "diagrameditor.draw_guides", tr("Diagram editors"), QKeySequence());
	m_draw_guides->setStatusTip(tr("Shows or hides the guides"));
	m_draw_guides->setCheckable(true);
	m_draw_guides->setChecked(settings.value("diagrameditor/guides_display_startup", false).toBool());
	connect(m_draw_guides, &QAction::triggered, [this](bool checked) {
			//The folio's own setting: folios() builds nothing
		foreach (ProjectView *prjv, this->openedProjects())
			foreach (Diagram *d, prjv->project()->folios()) {
				d->setDisplayGuides(checked);
			}
	});

		//Keep the column numbers and row letters of the folio in sight
	m_cell_rulers = new QAction(tr("Keep headers visible"), this);
	ShortcutManager::instance().registerAction(m_cell_rulers, "diagrameditor.cell_rulers", tr("Diagram editors"), QKeySequence());
	m_cell_rulers->setStatusTip(tr("Keeps the sheet's column numbers and row letters visible at the edge of the view"));
	m_cell_rulers->setCheckable(true);
	m_cell_rulers->setChecked(settings.value("diagrameditor/cell_rulers", false).toBool());
	connect(m_cell_rulers, &QAction::triggered, [this](bool checked) {
		QSettings().setValue("diagrameditor/cell_rulers", checked);
		foreach (ProjectView *prjv, this->openedProjects())
			foreach (DiagramView *dv, prjv->diagram_views())
				dv->setCellRulersShown(checked);
	});

		//Draw the limits of the folio columns and rows across the drawing
	m_cell_lines = new QAction(tr("Show cell boundaries"), this);
	ShortcutManager::instance().registerAction(m_cell_lines, "diagrameditor.cell_lines", tr("Diagram editors"), QKeySequence());
	m_cell_lines->setStatusTip(tr("Draws the boundaries of the sheet's columns and rows on the diagram, on screen only"));
	m_cell_lines->setCheckable(true);
	m_cell_lines->setChecked(settings.value("diagrameditor/cell_lines", false).toBool());
	connect(m_cell_lines, &QAction::triggered, [this](bool checked) {
		QSettings().setValue("diagrameditor/cell_lines", checked);
		foreach (ProjectView *prjv, this->openedProjects())
			foreach (DiagramView *dv, prjv->diagram_views())
				dv->setCellLinesShown(checked);
	});

		//The items edited in the open revision, marked on screen (#2069)
	m_revision_changes = new QAction(tr("Mark the changes of the open revision"), this);
	m_revision_changes->setObjectName(QStringLiteral("revisionChanges"));
	ShortcutManager::instance().registerAction(m_revision_changes, "diagrameditor.revision_changes", tr("Diagram editors"), QKeySequence());
	m_revision_changes->setStatusTip(tr("Frames the items edited since the open revision was started, on screen only"));
	m_revision_changes->setCheckable(true);
	m_revision_changes->setChecked(settings.value("diagrameditor/revision_changes", true).toBool());
	connect(m_revision_changes, &QAction::triggered, [this](bool checked) {
		QSettings().setValue("diagrameditor/revision_changes", checked);
		foreach (ProjectView *prjv, this->openedProjects())
			foreach (DiagramView *dv, prjv->diagram_views())
				dv->setRevisionChangesShown(checked);
	});

		//Show or hide whole kinds of items on every folio (bugtracker #301)
	m_shown_kinds_menu = new QMenu(tr("Show"), this);
	const QList<QPair<ShownKinds::Kind, QString>> kinds {
		{ShownKinds::SymbolTexts,     tr("Element texts")},
		{ShownKinds::WireNumbers,     tr("Conductor texts")},
		{ShownKinds::FreeTexts,       tr("Text fields")},
		{ShownKinds::Shapes,          tr("Shapes")},
		{ShownKinds::Pictures,        tr("Pictures")},
		{ShownKinds::Tables,          tr("Tables")},
		{ShownKinds::CrossReferences, tr("Cross-references")},
		{ShownKinds::DrawingAids,     tr("Drawing aids")}};
	for (const auto &kind : kinds)
	{
		QAction *action = m_shown_kinds_menu->addAction(kind.second);
		action->setCheckable(true);
		action->setData(int(kind.first));
		connect(action, &QAction::triggered, this, [kind](bool checked) {
			ShownKinds::setShown(kind.first, checked);
				//Items built later are shown or hidden as they are made
				//(ShownKinds::tag())
			for (QETProject *project : QETApp::registeredProjects())
				for (Diagram *diagram : project->builtFolios())
					ShownKinds::apply(diagram, kind.first);
			emit QETApp::instance()->shownKindsChanged();
		});
	}
	m_hidden_kinds_label = new QLabel(this);
	m_hidden_kinds_label->setToolTip(tr("See Display > Show"));
	statusBar()->addPermanentWidget(m_hidden_kinds_label);
		//The selection filter: what a click, a selection rectangle and
		//Select All pick, e.g. symbols without their texts
	m_selection_filter_menu = new QMenu(tr("Selection filter"), this);
	auto selection_filter_group = new QActionGroup(m_selection_filter_menu);
	const QList<QPair<Diagram::SelectionFilter, QString>> selection_filters {
		{Diagram::SelectionFilter::All,         tr("Everything")},
		{Diagram::SelectionFilter::Automatic,   tr("Automatic: symbols with their texts")},
		{Diagram::SelectionFilter::Symbols,     tr("Symbols")},
		{Diagram::SelectionFilter::Conductors,  tr("Conductors")},
		{Diagram::SelectionFilter::FreeTexts,   tr("Free texts")},
		{Diagram::SelectionFilter::SymbolTexts, tr("Symbol texts")}};
	for (const auto &selection_filter : selection_filters) {
		QAction *action = m_selection_filter_menu->addAction(selection_filter.second);
		action->setCheckable(true);
		action->setData(int(selection_filter.first));
		selection_filter_group->addAction(action);
		connect(action, &QAction::triggered, this, [this, selection_filter] {
			Diagram::setSelectionFilter(selection_filter.first);
			updateSelectionFilterButton();
		});
	}
	m_layers_status_menu = new QMenu(tr("Layers"), this);
	m_layers_status_menu->setObjectName(QStringLiteral("layers_status_menu"));
	connect(m_layers_status_menu, &QMenu::aboutToShow, this, &QETDiagramEditor::populateLayersStatusMenu);
	m_layers_status_button = new QToolButton(this);
	m_layers_status_button->setObjectName(QStringLiteral("layers_status_button"));
	m_layers_status_button->setText(tr("Layers"));
	m_layers_status_button->setMenu(m_layers_status_menu);
	m_layers_status_button->setPopupMode(QToolButton::InstantPopup);
	m_layers_status_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_layers_status_button->setAutoRaise(true);
	m_layers_status_button->setToolTip(tr("Show or hide drawing layers, or open layer settings"));
	statusBar()->addPermanentWidget(m_layers_status_button);
		//Check while drawing: hidden as long as the edits bring in nothing
	m_live_check_button = new QToolButton(this);
	m_live_check_button->setObjectName(QStringLiteral("live_check_button"));
	m_live_check_button->setIcon(style()->standardIcon(QStyle::SP_MessageBoxWarning));
	m_live_check_button->setMenu(new QMenu(m_live_check_button));
	m_live_check_button->setPopupMode(QToolButton::InstantPopup);
	m_live_check_button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_live_check_button->setAutoRaise(true);
	m_live_check_button->setToolTip(tr("What the last edits brought in; a click lists it"));
	connect(m_live_check_button->menu(), &QMenu::aboutToShow,
			this, &QETDiagramEditor::fillLiveCheckMenu);
	statusBar()->addPermanentWidget(m_live_check_button);
	m_live_check_button->hide();
	m_unfinished_button = new QToolButton(this);
	m_unfinished_button->setObjectName(QStringLiteral("unfinished_button"));
	m_unfinished_button->setMenu(new QMenu(m_unfinished_button));
	m_unfinished_button->setPopupMode(QToolButton::InstantPopup);
	m_unfinished_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_unfinished_button->setAutoRaise(true);
	m_unfinished_button->setToolTip(tr("What this drawing still lacks; a click lists it"));
	connect(m_unfinished_button->menu(), &QMenu::aboutToShow,
			this, &QETDiagramEditor::fillUnfinishedMenu);
	statusBar()->addPermanentWidget(m_unfinished_button);
	m_unfinished_button->hide();

	m_selection_filter_button = new QToolButton(this);
	m_selection_filter_button->setMenu(m_selection_filter_menu);
	m_selection_filter_button->setPopupMode(QToolButton::InstantPopup);
	m_selection_filter_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_selection_filter_button->setAutoRaise(true);
	m_selection_filter_button->setToolTip(tr("What a click, a selection rectangle and Select All pick"));
	statusBar()->addPermanentWidget(m_selection_filter_button);
	updateSelectionFilterButton();
		//The grid step beside the zoom, always in sight; a click on it
		//picks another, as on the toolbar
	m_grid_status_button = new QToolButton(this);
	m_grid_status_button->setMenu(m_grid_step_menu);
	m_grid_status_button->setPopupMode(QToolButton::InstantPopup);
	m_grid_status_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_grid_status_button->setAutoRaise(true);
	m_grid_status_button->setToolTip(m_grid_step_button->toolTip());
	statusBar()->addPermanentWidget(m_grid_status_button);
		//Beside it a magnet: snapping on or off, at a click
	m_snap_status_button = new QToolButton(this);
	m_snap_status_button->setIcon(magnetIcon());
	m_snap_status_button->setCheckable(true);
	m_snap_status_button->setChecked(m_grid_snap->isChecked());
	m_snap_status_button->setAutoRaise(true);
	m_snap_status_button->setToolTip(QStringLiteral("%1 (%2)").arg(m_grid_snap->text(),
			m_grid_snap->shortcut().toString(QKeySequence::NativeText)));
		//Not its default action: the button would take the action's icon
	connect(m_snap_status_button, &QToolButton::clicked, m_grid_snap, &QAction::trigger);
	connect(m_grid_snap, &QAction::toggled, m_snap_status_button, &QToolButton::setChecked);
	statusBar()->addPermanentWidget(m_snap_status_button);
	updateGridStepButton();
		//The zoom, and at a click a few fixed ones
	m_zoom_button = new QToolButton(this);
	m_zoom_button->setToolTip(tr("Zoom of the folio on screen; a click offers fixed ones"));
	m_zoom_button->setPopupMode(QToolButton::InstantPopup);
	m_zoom_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_zoom_button->setAutoRaise(true);
	auto zoom_menu = new QMenu(m_zoom_button);
	for (const int percent : {50, 75, 100, 125}) {
		zoom_menu->addAction(tr("%1 %").arg(percent), this, [this, percent] {
			if (DiagramView *dv = currentDiagramView())
				dv->zoom(percent / 100.0 / dv->transform().m11());
		});
	}
	zoom_menu->addSeparator();
	zoom_menu->addAction(tr("Whole folio"), this, [this] {
		if (DiagramView *dv = currentDiagramView())
			dv->zoomFit();
	});
	m_zoom_button->setMenu(zoom_menu);
	statusBar()->addPermanentWidget(m_zoom_button);
	connect(QETApp::instance(), &QETApp::shownKindsChanged,
			this, &QETDiagramEditor::updateShownKinds);
	updateShownKinds();

		//Edit current diagram properties
	m_edit_diagram_properties = new QAction(QET::Icons::DialogInformation, tr("Sheet properties"), this);
	ShortcutManager::instance().registerAction(m_edit_diagram_properties, "diagrameditor.edit_diagram_properties", tr("Diagram editors"), Qt::CTRL | Qt::Key_L);
	m_edit_diagram_properties     -> setStatusTip(tr("Edits the properties of the sheet (size, title block information, conductor properties...)", "status bar tip"));
	connect(m_edit_diagram_properties, &QAction::triggered, [this]() {
		if (ProjectView *project_view = currentProjectView())
		{
			activateProject(project_view);
			project_view->editCurrentDiagramProperties();
		}
	});

		//Edit current project properties
	m_project_edit_properties = new QAction(QET::Icons::ProjectProperties, tr("Project properties"), this);
	ShortcutManager::instance().registerAction(m_project_edit_properties, "diagrameditor.project_edit_properties", tr("Diagram editors"), QKeySequence());
	connect(m_project_edit_properties, &QAction::triggered, [this]() {
		editProjectProperties(currentProjectView());
	});

	// Find duplicate identifiers throughout the current project
	m_find_duplicate_labels =
		new QAction(tr("Find duplicate signals and components..."), this);
	m_find_duplicate_labels->setObjectName(
		QStringLiteral("findDuplicateLabels"));
	ShortcutManager::instance().registerAction(
		m_find_duplicate_labels,
		"diagrameditor.find_duplicate_labels",
		tr("Diagram editors"),
		QKeySequence());
	connect(
		m_find_duplicate_labels,
		&QAction::triggered,
		this,
		[this]()
		{
			if (ProjectView* view = currentProjectView())
			{
				auto* dialog = new DuplicateLabelsDialog(view->project(), this);
				dialog->setAttribute(Qt::WA_DeleteOnClose);
				dialog->show();
			}
		});
	// The device types of the project and of the user's library
	m_device_types = new QAction(tr("Device types..."), this);
	m_device_types->setObjectName(QStringLiteral("deviceTypes"));
	m_device_types->setStatusTip(tr("Make and change the device types of the project and of your library", "status bar tip"));
	ShortcutManager::instance().registerAction(m_device_types, "diagrameditor.device_types", tr("Diagram editors"), QKeySequence());
	connect(m_device_types, &QAction::triggered, this, [this]() {
		if (ProjectView *view = currentProjectView()) {
			DeviceTypesDialog dialog(view->project(), this);
			dialog.exec();
		}
	});
	// Named layers of the free drawing
	m_layers = new QAction(tr("Layers..."), this);
	m_layers->setObjectName(QStringLiteral("projectLayers"));
	m_layers->setStatusTip(tr("Shows and hides the layers of the free drawing, and their groups", "status bar tip"));
	ShortcutManager::instance().registerAction(m_layers, "diagrameditor.layers", tr("Diagram editors"), QKeySequence());
	connect(m_layers, &QAction::triggered, this, [this]() {
		if (ProjectView *view = currentProjectView()) {
			auto *dialog = new LayersDialog(view->project(), this);
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			dialog->show();
		}
	});
	// The project's lists: parts, wires, terminals, cables, PLC
	m_reports = new QAction(QET::Icons::DocumentSpreadsheet, tr("Reports..."), this);
	m_reports->setObjectName(QStringLiteral("projectReports"));
	m_reports->setStatusTip(tr("Shows the project's lists and exports them to CSV or PDF", "status bar tip"));
	ShortcutManager::instance().registerAction(m_reports, "diagrameditor.reports", tr("Diagram editors"), QKeySequence());
	connect(m_reports, &QAction::triggered, this, [this]() {
		if (ProjectView *view = currentProjectView()) {
			auto *dialog = new ReportsDialog(view->project(), this);
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			dialog->show();
		}
	});
	// The project's plants and locations with their counts
	m_plants_locations = new QAction(tr("Plants and locations..."), this);
	m_plants_locations->setObjectName(QStringLiteral("plantsLocations"));
	m_plants_locations->setStatusTip(tr("Lists the project's plants and locations with their symbol and folio counts", "status bar tip"));
	ShortcutManager::instance().registerAction(m_plants_locations, "diagrameditor.plants_locations", tr("Diagram editors"), QKeySequence());
	connect(m_plants_locations, &QAction::triggered, this, [this]() {
		if (ProjectView *view = currentProjectView()) {
			auto *dialog = new PlantsLocationsDialog(view->project(), this);
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			connect(dialog, &PlantsLocationsDialog::showFolio, view, [view](int position) {
				if (!view->project()) return;
				view->showDiagram(view->project()->folios().value(position - 1));
			});
			dialog->show();
		}
	});
	// Direct access to the material list manager
	m_manage_material_list = new QAction(QET::Icons::DocumentSpreadsheet, tr("Manage material list..."), this);
	m_manage_material_list->setObjectName(QStringLiteral("manageMaterialList"));
	m_manage_material_list->setStatusTip(tr("Opens the material list manager to view, edit, import or export parts"));
	ShortcutManager::instance().registerAction(m_manage_material_list, "diagrameditor.manage_material_list", tr("Diagram editors"), QKeySequence());
	connect(m_manage_material_list, &QAction::triggered, this, [this]() {
		QString path = MaterialList::configuredPath();
		if (path.isEmpty()) path = MaterialList::defaultPath();
		if (MaterialList::isEmptyFile(path)) {
			QString error;
			if (!MaterialList::createFile(path, &error)) {
				QET::QetMessageBox::critical(
					this,
					tr("Material list"),
					tr("Cannot create the material list file:\n%1\n%2").arg(path, error));
				return;
			}
		}
		MaterialSelectionDialog dialog(path, this);
		dialog.setManageMode(true);
		DiagramView *dv = currentDiagramView();
		dialog.setPlacing(dv && !dv->diagram()->isReadOnly() ? currentProject() : nullptr);
		dialog.exec();
		if (!dialog.recordToPlace().values.isEmpty())
			placePart(dialog.recordToPlace());
	});
	// Devices not drawn the way their device type says
	m_part_types = new QAction(tr("Parts without a device type..."), this);
	m_part_types->setObjectName(QStringLiteral("partTypes"));
	m_part_types->setStatusTip(tr("Lists the parts of your material list which do not say their device type"));
	ShortcutManager::instance().registerAction(m_part_types, "diagrameditor.part_types", tr("Diagram editors"), QKeySequence());
	connect(m_part_types, &QAction::triggered, this, [this]() {
		QString path = MaterialList::configuredPath();
		if (path.isEmpty()) path = MaterialList::defaultPath();
		PartTypesDialog dialog(currentProject(), path, this);
		dialog.exec();
	});
	// A channel of a PLC card, where it is used (IEC 61082-1, 7.4.7)
	m_place_plc_channel = new QAction(tr("Place a PLC channel..."), this);
	m_place_plc_channel->setObjectName(QStringLiteral("placePlcChannel"));
	m_place_plc_channel->setStatusTip(tr("Places the channel symbol of a free entry of a PLC card on this folio, linked to the entry", "status bar tip"));
	ShortcutManager::instance().registerAction(m_place_plc_channel, "diagrameditor.place_plc_channel", tr("Diagram editors"), QKeySequence());
	connect(m_place_plc_channel, &QAction::triggered, this, [this]() {
		ProjectView *project_view = currentProjectView();
		DiagramView *view = project_view ? project_view->currentDiagram() : nullptr;
		if (!view || !view->diagram()) return;
		if (view->diagram()->isReadOnly()) {
			statusBar()->showMessage(tr("This folio is read-only: no channel can be placed on it."), 5000);
			return;
		}
		PlcChannelDialog dialog(project_view->project(), this);
		if (dialog.exec() != QDialog::Accepted || !dialog.card()) return;
		const QPointF pos = view->mapToScene(view->viewport()->rect().center());
		auto *sequence = new PlcChannelSequence(dialog.card(), dialog.entry(),
												dialog.symbols(), view->diagram(),
												pos, dialog.goOn(), this);
		connect(sequence, &PlcChannelSequence::finished, this,
				[this](int placed, int skipped) {
				//Given up before the first drop: nothing to report
			if (!placed && !skipped) return;
			statusBar()->showMessage(skipped > 0
				? tr("%n PLC channel(s) placed; the other free entries of the card "
					 "have no symbol for their type: place them from Project > "
					 "Devices and parts > Place a PLC channel...", "", placed)
				: tr("%n PLC channel(s) placed.", "", placed), 8000);
		});
		if (!sequence->start()) {
			delete sequence;
			statusBar()->showMessage(tr("This channel cannot be placed."), 5000);
			return;
		}
		view->setFocus();
	});
	m_check_device_types = new QAction(tr("Check device types..."), this);
	m_check_device_types->setObjectName(QStringLiteral("checkDeviceTypes"));
	m_check_device_types->setStatusTip(tr("Lists the parts of each device's type which are not drawn, and the symbols beyond it", "status bar tip"));
	ShortcutManager::instance().registerAction(m_check_device_types, "diagrameditor.check_device_types", tr("Diagram editors"), QKeySequence());
	connect(m_check_device_types, &QAction::triggered, this, [this]() {
		if (ProjectView *view = currentProjectView()) {
			auto *dialog = new DeviceTypeCheckDialog(view->project(), this);
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			dialog->show();
		}
	});
	// Every check at once, in the Check panel
	m_check_project = new QAction(tr("Check project"), this);
	m_check_project->setObjectName(QStringLiteral("checkProject"));
	m_check_project->setStatusTip(tr("Runs every check on the project and lists the findings in the Check panel", "status bar tip"));
	ShortcutManager::instance().registerAction(m_check_project, "diagrameditor.check_project", tr("Diagram editors"), QKeySequence());
	connect(m_check_project, &QAction::triggered, this, [this]() {
		if (!currentProject() || !m_check_panel_dock) return;
		m_check_panel_dock->show();
		m_check_panel_dock->raise();
		m_check_panel_dock->setProject(currentProject());
		m_check_panel_dock->run();
	});
	// Wires that lead nowhere (#1878 B2)
	m_check_open_wire_ends = new QAction(tr("Check open wire ends..."), this);
	m_check_open_wire_ends->setObjectName(QStringLiteral("checkOpenWireEnds"));
	m_check_open_wire_ends->setStatusTip(tr("Lists the wires that run to an unlinked folio report, into a junction on one side only, or reach one symbol terminal", "status bar tip"));
	ShortcutManager::instance().registerAction(m_check_open_wire_ends, "diagrameditor.check_open_wire_ends", tr("Diagram editors"), QKeySequence());
	connect(m_check_open_wire_ends, &QAction::triggered, this, [this]() {
		if (ProjectView *view = currentProjectView()) {
			auto *dialog = new OpenWireEndsDialog(view->project(), this);
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			dialog->show();
		}
	});
	// Mixed potential types on one potential
	m_check_potentials = new QAction(tr("Check potential types..."), this);
	m_check_potentials->setObjectName(QStringLiteral("checkPotentialTypes"));
	ShortcutManager::instance().registerAction(m_check_potentials, "diagrameditor.check_potential_types", tr("Diagram editors"), QKeySequence());
	connect(m_check_potentials, &QAction::triggered, this, [this]() {
		if (ProjectView *view = currentProjectView()) {
			auto *dialog = new PotentialCheckDialog(view->project(), this);
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			dialog->show();
		}
	});
		//The texts of the project in other languages
	m_project_languages = new QAction(tr("Project languages..."), this);
	m_project_languages->setStatusTip(tr("Show the texts of the project in another language"));
	ShortcutManager::instance().registerAction(m_project_languages, "diagrameditor.project_languages", tr("Diagram editors"), QKeySequence());
	connect(m_project_languages, &QAction::triggered, this, [this]() {
		ProjectView *view = currentProjectView();
		if (!view) return;
		QETProject *project = view->project();
		ProjectLanguagesDialog dialog(project->languages(), project->translatableTexts(), this);
		if (dialog.exec() == QDialog::Accepted)
			project->setLanguages(dialog.languages());
	});
		//The saves a .qetdb keeps, and keeping them or not (QETDB-S6-SCOPE.md)
	m_project_history = new QAction(tr("History of saves..."), this);
	ShortcutManager::instance().registerAction(m_project_history, "diagrameditor.project_history", tr("Diagram editors"), QKeySequence());
	connect(m_project_history, &QAction::triggered, this, &QETDiagramEditor::showProjectHistory);
		//A copy of a .qetdb without its history, for a client (S6-6)
	m_export_delivery = new QAction(tr("Export for delivery..."), this);
	m_export_delivery->setStatusTip(tr("Write a copy of the project without the history of its saves"));
	ShortcutManager::instance().registerAction(m_export_delivery, "diagrameditor.export_delivery", tr("Diagram editors"), QKeySequence());
	connect(m_export_delivery, &QAction::triggered, this, &QETDiagramEditor::exportForDelivery);

		//Add new folio to current project
	m_project_add_diagram = new QAction(QET::Icons::DiagramAdd, tr("Add a sheet"), this);
	ShortcutManager::instance().registerAction(m_project_add_diagram, "diagrameditor.project_add_diagram", tr("Diagram editors"), Qt::CTRL | Qt::Key_T);
	connect(m_project_add_diagram, &QAction::triggered, [this]() {
		if (ProjectView *current_project = currentProjectView()) {
			current_project->project()->addNewDiagram();
		}
	});

		//Remove current folio from current project
	m_remove_diagram_from_project = new QAction(QET::Icons::DiagramDelete, tr("Delete this sheet"), this);
	ShortcutManager::instance().registerAction(m_remove_diagram_from_project, "diagrameditor.remove_diagram_from_project", tr("Diagram editors"), QKeySequence());
	connect(m_remove_diagram_from_project, &QAction::triggered, this, &QETDiagramEditor::removeDiagramFromProject);

		//Clean the current project
	m_clean_project         = new QAction(QET::Icons::EditClear,             tr("Clean project"),                   this);
	ShortcutManager::instance().registerAction(m_clean_project, "diagrameditor.clean_project", tr("Diagram editors"), QKeySequence());
	connect(m_clean_project, &QAction::triggered, [this]() {
		if (ProjectView *current_project = currentProjectView()) {
			if (current_project->cleanProject()) {
				pa -> reloadAndFilter();
			}
		}
	});

		//Export nomenclature to CSV
	m_csv_export = new QAction(QET::Icons::DocumentSpreadsheet, tr("Export to CSV"), this);
	ShortcutManager::instance().registerAction(m_csv_export, "diagrameditor.csv_export", tr("Diagram editors"), QKeySequence());
	connect(m_csv_export, &QAction::triggered, [this]() {
		BOMExportDialog bom(currentProjectView()->project(), this);
		bom.exec();
	});

		//Add a nomenclature item
	m_add_nomenclature = new QAction(QET::Icons::TableOfContent, tr("Add a nomenclature"), this);
	ShortcutManager::instance().registerAction(m_add_nomenclature, "diagrameditor.add_nomenclature", tr("Diagram editors"), QKeySequence());
	connect(m_add_nomenclature, &QAction::triggered, this, [this]() {
		if(this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddNomenclature(this->currentDiagramView()->diagram());
		}
	});

		//Add a summary item
	m_add_summary = new QAction(QET::Icons::TableOfContent, tr("Add a summary"), this);
	ShortcutManager::instance().registerAction(m_add_summary, "diagrameditor.add_summary", tr("Diagram editors"), QKeySequence());
	connect(m_add_summary, &QAction::triggered, this, [this]() {
		if(this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddSummary(this->currentDiagramView()->diagram());
		}
	});

	m_terminal_strip_dialog = new QAction(QET::Icons::TerminalStrip, tr("Terminal block manager (DEV)"), this);
	ShortcutManager::instance().registerAction(m_terminal_strip_dialog, "diagrameditor.terminal_strip_dialog", tr("Diagram editors"), QKeySequence());
	connect(m_terminal_strip_dialog, &QAction::triggered, this, [this]()
	{
		if (auto project = this->currentProject())
		{
			TerminalStripEditorWindow::instance(project, this)->show();
		}
	});

		//Launch the plugin of terminal generator
	m_project_terminalBloc = new QAction(QET::Icons::TerminalStrip, tr("Launch the terminal block creation plugin"), this);
	ShortcutManager::instance().registerAction(m_project_terminalBloc, "diagrameditor.terminal_strip_plugin", tr("Diagram editors"), QKeySequence());
	connect(m_project_terminalBloc, &QAction::triggered, this, &QETDiagramEditor::generateTerminalBlock);
#if !QT_CONFIG(process)
		// no external program can be started (WebAssembly)
	m_project_terminalBloc->setVisible(false);
#endif

		//Add a table of the project's revision history (#1295 rule 2)
	m_add_revision_table = new QAction(QET::Icons::TableOfContent, tr("Add a revision table"), this);
	connect(m_add_revision_table, &QAction::triggered, this, [this]() {
		if (this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddRevisionTable(this->currentDiagramView()->diagram());
		}
	});

		//Add a table of the devices (#1878 B9)
	m_add_device_list = new QAction(QET::Icons::TableOfContent, tr("Add a device list"), this);
	connect(m_add_device_list, &QAction::triggered, this, [this]() {
		if (this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddListTable(this->currentDiagramView()->diagram(), ListQueryWidget::Device);
		}
	});

		//Add a table of the wires (#1878 B10)
	m_add_wiring_table = new QAction(QET::Icons::TableOfContent, tr("Add a wiring table"), this);
	connect(m_add_wiring_table, &QAction::triggered, this, [this]() {
		if (this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddListTable(this->currentDiagramView()->diagram(), ListQueryWidget::Wiring);
		}
	});

		//Add a table of the PLC I/O and of the signals (#1878 B11)
	m_add_plc_list = new QAction(QET::Icons::TableOfContent, tr("Add a PLC list"), this);
	connect(m_add_plc_list, &QAction::triggered, this, [this]() {
		if (this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddListTable(this->currentDiagramView()->diagram(), ListQueryWidget::Plc);
		}
	});
	m_add_signal_list = new QAction(QET::Icons::TableOfContent, tr("Add a signal list"), this);
	connect(m_add_signal_list, &QAction::triggered, this, [this]() {
		if (this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddListTable(this->currentDiagramView()->diagram(), ListQueryWidget::Signal);
		}
	});

		//Add a table of one device's terminals: what each is wired to
		//(IEC 61082-1 11.2, #1971). Enabled with one symbol selected
	m_add_pin_table = new QAction(QET::Icons::TableOfContent, tr("Add a pin table"), this);
	m_add_pin_table->setStatusTip(tr("Adds a table of the wires on the selected symbol's terminals and where each goes", "status bar tip"));
	ShortcutManager::instance().registerAction(m_add_pin_table, "diagrameditor.add_pin_table", tr("Diagram editors"), QKeySequence());
	m_place_on_cabinet_layout = new QAction(tr("Place on cabinet layout..."), this);
	m_place_on_cabinet_layout->setStatusTip(tr("Places a box of the selected device, of its size, on a cabinet layout sheet", "status bar tip"));
	ShortcutManager::instance().registerAction(m_place_on_cabinet_layout, "diagrameditor.place_on_cabinet_layout", tr("Diagram editors"), QKeySequence());
	connect(m_place_on_cabinet_layout, &QAction::triggered, this, &QETDiagramEditor::placeOnCabinetLayout);

	connect(m_add_pin_table, &QAction::triggered, this, [this]() {
		DiagramView *view = this->currentDiagramView();
		if (!view) {
			return;
		}
		const DiagramContent content(view->diagram());
		if (content.m_elements.size() == 1) {
			QetGraphicsTableFactory::createAndAddPinTable(view->diagram(), content.m_elements.first());
		}
	});

		//Add a cable list
	m_add_cable_list = new QAction(QET::Icons::TableOfContent, tr("Add a cable list"), this);
	connect(m_add_cable_list, &QAction::triggered, this, [this]() {
		if (this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddCableList(this->currentDiagramView()->diagram());
		}
	});

		//Export the whole cable list to CSV, every column of the list
	m_export_cable_list = new QAction(QET::Icons::DocumentSpreadsheet, tr("Export the cable list to CSV format"), this);
	connect(m_export_cable_list, &QAction::triggered, [this]() {
		QETProject *project = this->currentProject();
		if (!project) {
			return;
		}
			//The same dialog the material list is exported with, only
			//with the columns of the cable list
		CableExportDialog dialog(project, this);
		dialog.exec();
	});

		//Add a terminal list
	m_add_terminal_list = new QAction(QET::Icons::TableOfContent, tr("Add a terminal list"), this);
	connect(m_add_terminal_list, &QAction::triggered, this, [this]() {
		if (this->currentDiagramView()) {
			QetGraphicsTableFactory::createAndAddTerminalList(this->currentDiagramView()->diagram());
		}
	});

		//Export the whole terminal list to CSV: the columns the export
		//is asked for, a preview of them and the file, the same flow the
		//cable list export runs
	m_export_terminal_list = new QAction(QET::Icons::DocumentSpreadsheet, tr("Export the terminal list to CSV format"), this);
	connect(m_export_terminal_list, &QAction::triggered, [this]() {
		QETProject *project = this->currentProject();
		if (!project) {
			return;
		}
		TerminalExportDialog dialog(project, this);
		dialog.exec();
	});

	//Export conductor num to csv
	m_project_export_conductor_num = new QAction(QET::Icons::DocumentSpreadsheet, tr("Export the list of names of wires"), this);
	ShortcutManager::instance().registerAction(m_project_export_conductor_num, "diagrameditor.export_conductor_names", tr("Diagram editors"), QKeySequence());
	connect(m_project_export_conductor_num, &QAction::triggered, [this]() {
		QETProject *project = this->currentProject();
		if (project)
		{
			ConductorNumExport wne(project, this);
			wne.toCsv();
		}
	});
		//Device tags, terminal markers, cable and wire numbers, one per
		//line, for label printer software (#1878 A7)
	m_project_export_label_lists = new QAction(QET::Icons::DocumentSpreadsheet, tr("Export labels for printing..."), this);
	ShortcutManager::instance().registerAction(m_project_export_label_lists, "diagrameditor.export_label_lists", tr("Diagram editors"), QKeySequence());
	connect(m_project_export_label_lists, &QAction::triggered, [this]() {
		QETProject *project = this->currentProject();
		if (project)
		{
			LabelListExportDialog dialog(project, this);
			dialog.exec();
		}
	});
	// Export wiring list to CSV
	m_project_export_wiring_list = new QAction(QET::Icons::DocumentSpreadsheet, tr("Export the wiring diagram"), this);
	ShortcutManager::instance().registerAction(m_project_export_wiring_list, "diagrameditor.export_wiring_list", tr("Diagram editors"), QKeySequence());
	connect(m_project_export_wiring_list, &QAction::triggered, [this]() {
		QETProject *project = this->currentProject();
		if (project)
		{
			WiringListExport wle(project, this);
			wle.toCsv();
		}
	});

	// Show the wiring list read from the project database
	m_project_wiring_list_view = new QAction(QET::Icons::DocumentSpreadsheet, tr("Wiring list (database)"), this);
	ShortcutManager::instance().registerAction(m_project_wiring_list_view, "diagrameditor.wiring_list_view", tr("Diagram editors"), QKeySequence());
	connect(m_project_wiring_list_view, &QAction::triggered, [this]() {
		QETProject *project = this->currentProject();
		if (project)
		{
			WiringListDialog dialog(project, this);
			dialog.exec();
		}
	});

	// Terminal Numbering
	m_terminal_numbering = new QAction(QET::Icons::TerminalStrip, tr("Automatic numbering of terminals"), this);
	ShortcutManager::instance().registerAction(m_terminal_numbering, "diagrameditor.terminal_numbering", tr("Diagram editors"), QKeySequence());
	connect(m_terminal_numbering, &QAction::triggered, this, &QETDiagramEditor::slot_terminalNumbering);

	// Devices numbered again by their labels, with no numbering scheme
	m_device_renumbering = new QAction(QET::Icons::AutoNum, tr("Renumber devices..."), this);
	m_device_renumbering->setStatusTip(
		tr("Numbers the devices of the project again by the letters of "
		   "their labels, in the order they are drawn"));
	ShortcutManager::instance().registerAction(m_device_renumbering, "diagrameditor.device_renumbering", tr("Diagram editors"), QKeySequence());
	connect(m_device_renumbering, &QAction::triggered, this, [this]() {
		DeviceRenumberDialog::run(currentProject(), this);
	});

	// Cable numbering: the rule the project numbers its cables with, and
	// the numbering of every cable of that project at once
	m_cable_numbering = new QAction(QET::Icons::AutoNum, tr("Cable numbering"), this);
	m_cable_numbering->setStatusTip(
		tr("Shows the cable numbering rule of the project and "
		   "renumbers its cables with it"));
	connect(m_cable_numbering, &QAction::triggered, this, &QETDiagramEditor::slot_cableNumbering);

	// Reload element drawings from their current definition (bugtracker #802)
	m_reload_element_drawings = new QAction(QET::Icons::ViewRefresh, tr("Reload element drawings"), this);
	ShortcutManager::instance().registerAction(m_reload_element_drawings, "diagrameditor.reload_element_drawings", tr("Diagram editors"), QKeySequence());
	m_reload_element_drawings->setStatusTip(
		tr("Redraws each placed element from its current definition, without "
		   "having to close and reopen the project (action cannot be undone)"));
	connect(m_reload_element_drawings, &QAction::triggered, this, &QETDiagramEditor::slot_reloadElementDrawings);

	// Replace embedded elements by their newer version from the collections
	m_update_elements_from_collections = new QAction(QET::Icons::ViewRefresh, tr("Update elements from the collections"), this);
	ShortcutManager::instance().registerAction(m_update_elements_from_collections, "diagrameditor.update_elements_from_collections", tr("Diagram editors"), QKeySequence());
	m_update_elements_from_collections->setStatusTip(
		tr("Replaces each element of the project that changed in its collection "
		   "since it was placed, and redraws it (action cannot be undone)"));
	connect(m_update_elements_from_collections, &QAction::triggered, this, &QETDiagramEditor::slot_updateElementsFromCollections);
	m_reset_symbol_texts = new QAction(QET::Icons::ViewRefresh, tr("Lay out the symbol texts as in the symbol"), this);
	ShortcutManager::instance().registerAction(m_reset_symbol_texts, "diagrameditor.reset_symbol_texts", tr("Diagram editors"), QKeySequence());
	m_reset_symbol_texts->setStatusTip(
		tr("Puts the texts of the selected symbols, or of every symbol of the project, where their symbol places them: a placed symbol keeps its own copy of the texts otherwise"));
	connect(m_reset_symbol_texts, &QAction::triggered, this, &QETDiagramEditor::slot_resetSymbolTexts);

#ifdef QET_HAS_SCRIPTING
	// Run a JavaScript macro against the current project (bugtracker #162).
	m_run_script = new QAction(tr("Run a script..."), this);
	ShortcutManager::instance().registerAction(m_run_script, "diagrameditor.run_script", tr("Diagram editors"), QKeySequence());
	m_run_script->setStatusTip(
		tr("Runs a JavaScript script on the current project (see qet.* in "
		   "the script for the available API)"));
	connect(m_run_script, &QAction::triggered, this, &QETDiagramEditor::slot_runScript);

		//Record what the user does, for an assistant to turn into a script
	{
		QPixmap dot(32, 32);
		dot.fill(Qt::transparent);
		QPainter painter(&dot);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(0xd0, 0x30, 0x30));
		painter.drawEllipse(QRectF(6, 6, 20, 20));
		painter.end();
		m_record_macro = new QAction(QIcon(dot), tr("Record a macro"), this);
	}
	m_record_macro->setCheckable(true);
	m_record_macro->setStatusTip(tr("Records what you do on the project, for an AI assistant "
					"to make a script of; click again to stop"));
	connect(m_record_macro, &QAction::triggered, this, [this](bool checked) {
		if (checked) {
			if (!MacroRecorder::instance().start(this)) m_record_macro->setChecked(false);
		} else {
			MacroRecorder::instance().stop();
		}
	});
	ShortcutManager::instance().registerAction(m_record_macro, "diagrameditor.record_macro",
						   tr("Diagram editors"), QKeySequence());

		//Write, try, give an icon to and delete stored scripts
	m_manage_scripts = new QAction(tr("Manage scripts…"), this);
	m_manage_scripts->setStatusTip(tr("Write a script and make it a button with an icon"));
	connect(m_manage_scripts, &QAction::triggered, this, [this]() {
		if (!m_script_manager) {
			m_script_manager = new ScriptManagerDialog(
				[this](const QString &path, const QString &name) {
					runStoredScript(path, name);
				}, this);
		}
		m_script_manager->show();
		m_script_manager->raise();
		m_script_manager->activateWindow();
	});
	ShortcutManager::instance().registerAction(m_manage_scripts, "diagrameditor.manage_scripts",
						   tr("Diagram editors"), QKeySequence());

		//Stored scripts are files in a folder, written by hand, by the
		//script manager or by an assistant: open it to add one.
	m_open_scripts_folder = new QAction(QET::Icons::FolderOpen, tr("Open the scripts folder"), this);
	ShortcutManager::instance().registerAction(m_open_scripts_folder, "diagrameditor.open_scripts_folder", tr("Diagram editors"), QKeySequence());
	m_open_scripts_folder->setStatusTip(
		tr("Every .js file in this folder that starts with a // "
		   "==QETScript== header becomes a button"));
	connect(m_open_scripts_folder, &QAction::triggered, this, []() {
		QDir().mkpath(ScriptLibrary::folder());
		QDesktopServices::openUrl(QUrl::fromLocalFile(ScriptLibrary::folder()));
	});
#endif

	#ifdef QET_EXPORT_PROJECT_DB
		m_export_project_db = new QAction(QET::Icons::DocumentSpreadsheet, tr("Export the internal project database"), this);
		ShortcutManager::instance().registerAction(m_export_project_db, "diagrameditor.export_project_db", tr("Diagram editors"), QKeySequence());
		connect(m_export_project_db, &QAction::triggered, [this]() {
			projectDataBase::exportDb(this->currentProject()->dataBase(), this);
		});
	#endif

		//MDI view style
	m_tabbed_view_mode = new QAction(tr("using tabs"), this);
	ShortcutManager::instance().registerAction(m_tabbed_view_mode, "diagrameditor.tabbed_view_mode", tr("Diagram editors"), QKeySequence());
	m_tabbed_view_mode->setStatusTip(tr("Shows the various opened projects in tabs", "status bar tip"));
	m_tabbed_view_mode->setCheckable(true);
	connect(m_tabbed_view_mode, &QAction::triggered, this, &QETDiagramEditor::setTabbedMode);

	m_windowed_view_mode = new QAction(tr("using windows"), this);
	ShortcutManager::instance().registerAction(m_windowed_view_mode, "diagrameditor.windowed_view_mode", tr("Diagram editors"), QKeySequence());
	m_windowed_view_mode->setStatusTip(tr("Shows the various opened projects in windows", "status bar tip"));
	m_windowed_view_mode->setCheckable(true);
	connect(m_windowed_view_mode, &QAction::triggered, this, &QETDiagramEditor::setWindowedMode);

	m_group_view_mode = new QActionGroup(this);
	m_group_view_mode -> addAction(m_windowed_view_mode);
	m_group_view_mode -> addAction(m_tabbed_view_mode);
	m_group_view_mode -> setExclusive(true);

	m_tile_window = new QAction(tr("&Tile"), this);
	ShortcutManager::instance().registerAction(m_tile_window, "diagrameditor.tile_windows", tr("Diagram editors"), QKeySequence());
	m_tile_window->setStatusTip(tr("Arranges windows in a tile pattern", "status bar tip"));
	connect(m_tile_window, &QAction::triggered, &m_workspace, &QMdiArea::tileSubWindows);

	m_cascade_window = new QAction(tr("&Cascade"), this);
	ShortcutManager::instance().registerAction(m_cascade_window, "diagrameditor.cascade_windows", tr("Diagram editors"), QKeySequence());
	m_cascade_window->setStatusTip(tr("Arranges windows in a cascade pattern", "status bar tip"));
	connect(m_cascade_window, &QAction::triggered, &m_workspace, &QMdiArea::cascadeSubWindows);

		//Switch selection/view mode
	m_mode_selection = new QAction(QET::Icons::PartSelect, tr("Select"), this);
	ShortcutManager::instance().registerAction(m_mode_selection, "diagrameditor.mode_selection", tr("Diagram editors"), QKeySequence());
	m_mode_selection->setStatusTip(tr("Allows to select elements", "status bar tip"));
	m_mode_selection->setCheckable(true);
	m_mode_selection->setChecked(true);
	connect(m_mode_selection, &QAction::triggered, [this]() {
		if (ProjectView *pv = currentProjectView()) {
			for (DiagramView *dv : pv->diagram_views()) {
				dv->setSelectionMode();
			}
		}
	});

	m_mode_visualise = new QAction(QET::Icons::ViewMove, tr("Move"), this);
	ShortcutManager::instance().registerAction(m_mode_visualise, "diagrameditor.mode_visualise", tr("Diagram editors"), QKeySequence());
	m_mode_visualise->setStatusTip(tr("Allows to view the sheet without modifying it", "status bar tip"));
	m_mode_visualise->setCheckable(true);
	connect(m_mode_visualise, &QAction::triggered, [this]() {
		if (ProjectView *pv = currentProjectView()) {
			for(DiagramView *dv : pv->diagram_views()) {
				dv->setVisualisationMode();
			}
		}
	});

	grp_visu_sel = new QActionGroup(this);
	grp_visu_sel->addAction(m_mode_selection);
	grp_visu_sel->addAction(m_mode_visualise);
	grp_visu_sel->setExclusive(true);

		//Navigate next/previous project
	m_next_window = new QAction(tr("Next project"), this);
	ShortcutManager::instance().registerAction(m_next_window, "diagrameditor.next_window", tr("Diagram editors"), QKeySequence::NextChild);
	m_next_window->setStatusTip(tr("Activates the next project", "status bar tip"));
	connect(m_next_window, &QAction::triggered, &m_workspace, &QMdiArea::activateNextSubWindow);

	m_previous_window = new QAction(tr("Previous project"), this);
	ShortcutManager::instance().registerAction(m_previous_window, "diagrameditor.previous_window", tr("Diagram editors"), QKeySequence::PreviousChild);
	m_previous_window->setStatusTip(tr("Activates the previous project", "status bar tip"));
	connect(m_previous_window, &QAction::triggered, &m_workspace, &QMdiArea::activatePreviousSubWindow);

		//Files action
	QAction *new_file  = m_file_actions_group.addAction(QET::Icons::ProjectNew,     tr("&New"));
	QAction *new_auto_file = m_file_actions_group.addAction(QET::Icons::ProjectNew, tr("New project with automatic connections"));
	QAction *new_template_file = m_file_actions_group.addAction(QET::Icons::ProjectNew, tr("New from template..."));
	QAction *open_file = m_file_actions_group.addAction(QET::Icons::DocumentOpen,   tr("&Open"));
	m_save_file        = m_file_actions_group.addAction(QET::Icons::DocumentSave,   tr("&Save"));
	m_save_file_as     = m_file_actions_group.addAction(QET::Icons::DocumentSaveAs, tr("Save as"));
	m_save_copy_for_older = m_file_actions_group.addAction(QET::Icons::DocumentSaveAs,
														   tr("Save a copy for an older QElectroTech"));
	m_close_file       = m_file_actions_group.addAction(QET::Icons::ProjectClose,   tr("&Close"));

	ShortcutManager::instance().registerAction(new_file, "diagrameditor.new_file", tr("Diagram editors"), QKeySequence::New);
	ShortcutManager::instance().registerAction(new_auto_file, "diagrameditor.new_auto_connect_file", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(new_template_file, "diagrameditor.new_from_template", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(open_file, "diagrameditor.open_file", tr("Diagram editors"), QKeySequence::Open);
	ShortcutManager::instance().registerAction(m_close_file, "diagrameditor.close_file", tr("Diagram editors"), QKeySequence::Close);
	ShortcutManager::instance().registerAction(m_save_file, "diagrameditor.save_file", tr("Diagram editors"), QKeySequence::Save);
	ShortcutManager::instance().registerAction(m_save_file_as, "diagrameditor.save_file_as", tr("Diagram editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_S);

	new_file     ->setStatusTip( tr("Creates a new project", "status bar tip") );
	new_auto_file->setStatusTip( tr("Creates a new project in which terminals in line connect by themselves; "
									"a project is of one kind or the other for good", "status bar tip") );
	new_template_file->setStatusTip( tr("Creates a new project from a template: its folios, title block, numbering and properties",
										"status bar tip") );
	open_file    ->setStatusTip( tr("Opens an existing project", "status bar tip") );
	m_close_file ->setStatusTip( tr("Closes the current project", "status bar tip") );
	m_save_file    ->setStatusTip( tr("Saves the current project and all its sheets", "status bar tip") );
	m_save_file_as ->setStatusTip( tr("Saves the current project with a different file name", "status bar tip") );
	m_save_copy_for_older->setStatusTip(tr("Writes a copy of the current project as a .qet file, which "
										   "versions of QElectroTech that cannot open a .qetz open",
										   "status bar tip"));
	ShortcutManager::instance().registerAction(m_save_copy_for_older, "diagrameditor.save_copy_for_older",
											   tr("Diagram editors"), QKeySequence());
	connect(m_save_copy_for_older, &QAction::triggered, this, [this]() {
		if (ProjectView *project_view = currentProjectView()) {
			const QETResult result = project_view->saveCopyForOlderVersions();
			if (!result.isOk()) {
				showError(result);
			}
		}
	});

	connect(m_save_file_as, &QAction::triggered, this, &QETDiagramEditor::saveAs);
	connect(m_save_file,    &QAction::triggered, this, &QETDiagramEditor::save);
	connect(new_file,       &QAction::triggered, this, &QETDiagramEditor::newProject);
	connect(new_auto_file,  &QAction::triggered, this, &QETDiagramEditor::newAutoConnectProject);
	connect(new_template_file, &QAction::triggered, this, [this]() { newProjectFromTemplate(); });
	connect(open_file,      &QAction::triggered, this, &QETDiagramEditor::openProject);
	connect(m_close_file,   &QAction::triggered, [this]() {
		if (ProjectView *project_view = currentProjectView()) {
			closeProject(project_view);
		}
	});

		//Rows and Columns
	QAction *add_column    = m_row_column_actions_group.addAction( QET::Icons::EditTableInsertColumnRight, tr("Add a column") );
	QAction *remove_column = m_row_column_actions_group.addAction( QET::Icons::EditTableDeleteColumn,      tr("Remove a column") );
	QAction *add_row       = m_row_column_actions_group.addAction( QET::Icons::EditTableInsertRowUnder,    tr("Add row", "Add row") );
	QAction *remove_row    = m_row_column_actions_group.addAction( QET::Icons::EditTableDeleteRow,         tr("Remove a row","Remove row") );

	add_column    -> setStatusTip( tr("Add a column to the sheet", "status bar tip"));
	remove_column -> setStatusTip( tr("Remove a column from the sheet", "status bar tip"));
	add_row       -> setStatusTip( tr("Expands the sheet height", "status bar tip"));
	remove_row    -> setStatusTip( tr("Shrinks the sheet height", "status bar tip"));

	add_column   ->setData("add_column");
	remove_column->setData("remove_column");
	add_row      ->setData("add_row");
	remove_row   ->setData("remove_row");

	for (QAction *action : m_row_column_actions_group.actions()) {
		ShortcutManager::instance().registerAction(
			action, "diagrameditor." + action->data().toString(),
			tr("Diagram editors"), QKeySequence());
	}

	connect(&m_row_column_actions_group, &QActionGroup::triggered, this, &QETDiagramEditor::rowColumnGroupTriggered);

		//Selections Actions (related to a selected item)
	m_delete_selection     = m_selection_actions_group.addAction( QET::Icons::EditDelete,        tr("Delete")                 );
	m_rotate_selection     = m_selection_actions_group.addAction( QET::Icons::TransformRotate,   tr("Rotate")                   );
	m_rotate_group_selection = m_selection_actions_group.addAction( QET::Icons::TransformRotate, tr("Rotate the group")         );
	m_rotate_texts         = m_selection_actions_group.addAction( QET::Icons::ObjectRotateRight, tr("Choose texts orientation")       );
	m_mirror_horizontal    = m_selection_actions_group.addAction( QET::Icons::ImageFlipHorizontal, tr("Horizontal mirror")       );
	m_mirror_vertical      = m_selection_actions_group.addAction( QET::Icons::ImageFlipVertical,   tr("Vertical mirror")         );
	m_find_element         = m_selection_actions_group.addAction( QET::Icons::ZoomDraw,          tr("Find in the panel")   );
	m_contact_display      = m_selection_actions_group.addAction( tr("Relay contact display...") );
	m_edit_selection       = m_selection_actions_group.addAction( QET::Icons::ElementEdit,       tr("Edit the selected item") );
	m_group_selected_texts = m_selection_actions_group.addAction( QET::Icons::textGroup,         tr("Group selected texts"));
	m_group_selection      = m_selection_actions_group.addAction( tr("Group", "fr: Grouper") );
	m_ungroup_selection    = m_selection_actions_group.addAction( tr("Ungroup") );
	m_scale_group          = m_selection_actions_group.addAction( tr("Scale the group...") );
	m_symbol_to_picture    = m_selection_actions_group.addAction( tr("Convert to picture") );

	ShortcutManager::instance().registerAction(m_delete_selection, "diagrameditor.delete_selection", tr("Diagram editors"), Qt::Key_Delete);
	ShortcutManager::instance().registerAction(m_rotate_selection, "diagrameditor.rotate_selection", tr("Diagram editors"), Qt::Key_Space);
	ShortcutManager::instance().registerAction(m_rotate_group_selection, "diagrameditor.rotate_group_selection", tr("Diagram editors"), Qt::SHIFT | Qt::Key_Space);
	ShortcutManager::instance().registerAction(m_rotate_texts, "diagrameditor.rotate_texts", tr("Diagram editors"), Qt::CTRL | Qt::Key_Space);
		//M and F, the keys of the same two actions in the element editor
	ShortcutManager::instance().registerAction(m_mirror_horizontal, "diagrameditor.mirror_horizontal", tr("Diagram editors"), Qt::Key_M);
	ShortcutManager::instance().registerAction(m_mirror_vertical, "diagrameditor.mirror_vertical", tr("Diagram editors"), Qt::Key_F);
	ShortcutManager::instance().registerAction(m_find_element, "diagrameditor.find_element", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(m_contact_display, "diagrameditor.contact_display", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(m_group_selected_texts, "diagrameditor.group_selected_texts", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(m_edit_selection, "diagrameditor.edit_selection", tr("Diagram editors"), Qt::CTRL | Qt::Key_E);

		//Re-enter placement mode with the element placed last. Bare A rather
		//than Space: Space already rotates the pending element *inside*
		//placement mode (diagrameventaddelement.cpp), and is taken three times
		//over in this editor besides. A matches KiCad's add-symbol key and
		//reads correctly in the source language ("Ajouter"). ShortcutManager
		//makes it a default, not a commitment -- it appears in the Shortcuts
		//preference page like every other binding.
	m_insert_last_element = new QAction(QET::Icons::ElementNew,
					    tr("Insert the last element"), this);
	m_insert_last_element->setStatusTip(
		tr("Places the last inserted element again", "status bar tip"));
	m_insert_last_element->setData("insert_last_element");
	m_insert_last_element->setEnabled(false);
	ShortcutManager::instance().registerAction(
		m_insert_last_element, "diagrameditor.insert_last_element",
		tr("Diagram editors"), Qt::Key_A);
	connect(m_insert_last_element, &QAction::triggered,
		this, &QETDiagramEditor::insertLastElement);
	addAction(m_insert_last_element);

		//The symbols on the wires, each placed with one click from the
		//Connections toolbar. The button's menu picks the symbol: the one
		//highlighted in the collection, or the default.
	for (ConnectionSymbols::Kind kind : ConnectionSymbols::kinds())
	{
		auto *action = new QAction(ConnectionSymbols::title(kind), this);
		action->setData(ConnectionSymbols::commandId(kind).section('.', 1));
		ShortcutManager::instance().registerAction(
			action, ConnectionSymbols::commandId(kind), tr("Diagram editors"), QKeySequence());
		connect(action, &QAction::triggered, this, [this, kind]() { placeConnectionSymbol(kind); });
		auto *menu = new QMenu(this);
		connect(menu->addAction(tr("Use the symbol highlighted in the collection")), &QAction::triggered,
			this, [this, kind]() {
			const ElementsLocation location = m_element_collection_widget->currentElementLocation();
			if (!location.isElement()) {
				QET::QetMessageBox::information(this, ConnectionSymbols::title(kind),
					tr("Highlight a symbol in the collection first."));
				return;
			}
			ConnectionSymbols::setPath(kind, location.collectionPath());
			for (QETDiagramEditor *editor : QETApp::diagramEditors())
				editor->updateConnectionAction(kind);
		});
		connect(menu->addAction(tr("Default symbol")), &QAction::triggered, this, [kind]() {
			ConnectionSymbols::resetPath(kind);
			for (QETDiagramEditor *editor : QETApp::diagramEditors())
				editor->updateConnectionAction(kind);
		});
		action->setMenu(menu);
		addAction(action);
		m_connection_actions.insert(kind, action);
		updateConnectionAction(kind);
	}
		//Type to find and run any command, as SolidWorks' "Search Commands"
		//and the command palette of many editors. Ctrl+Shift+P, the key those
		//editors use, is taken by the autonumbering dock; M for "menu".
	m_command_search = new QAction(tr("Search for a command…"), this);
	m_command_search->setStatusTip(
		tr("Type part of a command name and press Enter to launch it",
		   "status bar tip"));
	ShortcutManager::instance().registerAction(
		m_command_search, "diagrameditor.command_search",
		tr("Diagram editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_M);
	connect(m_command_search, &QAction::triggered, this, [this]() {
		if (!m_command_search_popup) {
			m_command_search_popup = new CommandSearchPopup(this);
		}
		const QRect area = geometry();
		m_command_search_popup->popUpAt(
			area.contains(QCursor::pos()) ? QCursor::pos()
						      : area.center());
	});
	addAction(m_command_search);

		//Cursor-anchored picker. Insert is unbound anywhere in the tree and
		//reads correctly for the action, which keeps A free for the far more
		//frequent "place the same symbol again".
	m_show_element_picker = new QAction(QET::Icons::Add,
					    tr("Insert an element…"), this);
	m_show_element_picker->setStatusTip(
		tr("Opens the element picker at the cursor position",
		   "status bar tip"));
	m_show_element_picker->setData("show_element_picker");
	ShortcutManager::instance().registerAction(
		m_show_element_picker, "diagrameditor.show_element_picker",
		tr("Diagram editors"), Qt::Key_Insert);
	connect(m_show_element_picker, &QAction::triggered,
		this, &QETDiagramEditor::showElementPicker);
	addAction(m_show_element_picker);

		//The picker with a row of commands above it, chosen by what is
		//selected -- the SolidWorks "S" shortcut bar. S is unbound in this
		//editor.
	m_show_shortcut_bar = new QAction(tr("Shortcut bar"), this);
	m_show_shortcut_bar->setStatusTip(
		tr("Opens, at the cursor position, the commands useful for the selection, and the element picker",
		   "status bar tip"));
	ShortcutManager::instance().registerAction(
		m_show_shortcut_bar, "diagrameditor.show_shortcut_bar",
		tr("Diagram editors"), Qt::Key_S);
	connect(m_show_shortcut_bar, &QAction::triggered,
		this, &QETDiagramEditor::showShortcutBar);
	addAction(m_show_shortcut_bar);

		//Enter on the folio repeats it (DiagramView::keyPressEvent). That is
		//handled by the view rather than bound here, so Enter keeps working
		//in the search fields, the collection tree and every dialog.
	m_repeat_last_command = new QAction(tr("Repeat the last command"), this);
	m_repeat_last_command->setStatusTip(
		tr("Relaunches the last drawing tool or element insertion (Enter on the sheet)",
		   "status bar tip"));
	m_repeat_last_command->setEnabled(false);
	ShortcutManager::instance().registerAction(
		m_repeat_last_command, "diagrameditor.repeat_last_command",
		tr("Diagram editors"), QKeySequence());
	connect(m_repeat_last_command, &QAction::triggered,
		this, &QETDiagramEditor::repeatLastCommand);
	addAction(m_repeat_last_command);

	m_delete_selection->setStatusTip( tr("Removes selected elements from the sheet", "status bar tip"));
	m_rotate_selection->setStatusTip( tr("Rotate selected elements and texts", "status bar tip"));
	m_rotate_group_selection->setStatusTip( tr("Rotates the selection as a group around its centre, rather than each element in place", "status bar tip"));
	m_rotate_texts    ->setStatusTip( tr("Rotate selected texts to a specific angle", "status bar tip"));
	m_mirror_horizontal->setStatusTip( tr("Flips the selected elements from left to right", "status bar tip"));
	m_mirror_vertical ->setStatusTip( tr("Flips the selected elements from top to bottom", "status bar tip"));
	m_find_element    ->setStatusTip( tr("Find the selected item in the panel", "status bar tip"));
	m_contact_display ->setStatusTip( tr("Choose how the contacts of the selected relay are shown", "status bar tip"));

	m_delete_selection    ->setData("delete_selection");
	m_rotate_selection    ->setData("rotate_selection");
	m_rotate_group_selection->setData("rotate_group_selection");
	m_rotate_texts        ->setData("rotate_selected_text");
	m_mirror_horizontal   ->setData("mirror_horizontal");
	m_mirror_vertical     ->setData("mirror_vertical");
	m_find_element        ->setData("find_selected_element");
	m_contact_display     ->setData("contact_display");
	m_edit_selection      ->setData("edit_selected_element");
	m_group_selected_texts->setData("group_selected_texts");
	m_group_selection     ->setData("group_selection");
	m_ungroup_selection   ->setData("ungroup_selection");
	m_scale_group         ->setData("scale_group");
	m_scale_group         ->setVisible(ScaleGroupCommand::enabledInSettings());
	m_symbol_to_picture   ->setData("symbol_to_picture");
	m_symbol_to_picture   ->setVisible(ScaleGroupCommand::enabledInSettings());

		//No default key: Ctrl+G is "jump to element". A user can bind one.
	ShortcutManager::instance().registerAction(m_group_selection, "diagrameditor.group_selection", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(m_ungroup_selection, "diagrameditor.ungroup_selection", tr("Diagram editors"), QKeySequence());
	m_group_selection  ->setStatusTip(tr("Groups the selected elements, texts, shapes and images: they are selected, moved and copied together", "status bar tip"));
	m_ungroup_selection->setStatusTip(tr("Breaks up the selected groups", "status bar tip"));
	m_scale_group->setStatusTip(tr("Scales the selected group: pictures, shapes, free texts and symbols without terminals grow or shrink, other symbols keep their size and only move", "status bar tip"));
	m_symbol_to_picture->setStatusTip(tr("Replaces the selected symbols without terminals, such as panel layouts, by pictures of themselves: they look the same in earlier versions, but are no longer parts in the lists", "status bar tip"));

	connect(&m_selection_actions_group, &QActionGroup::triggered, this, &QETDiagramEditor::selectionGroupTriggered);

		//Align actions. No default shortcut: they are reached from the
		//Edit menu, the selection's context menu and the command search,
		//and a user can bind one if they want.
	QAction *snap_to_grid = m_align_actions_group.addAction(QET::Icons::SnapToGrid, tr("Align to grid"));
	ShortcutManager::instance().registerAction(snap_to_grid, "diagrameditor.snap_selection_to_grid", tr("Diagram editors"), QKeySequence());
	snap_to_grid->setStatusTip(tr("Puts the selected elements, images and texts back on the grid", "status bar tip"));
	snap_to_grid->setData("snap_selection_to_grid");

	const struct {
		const char *id;
		const QIcon &icon;
		QString text;
		QString tip;
	} align_actions[] = {
		{"align_left",    QET::Icons::AlignLeft,    tr("Align left"),        tr("Aligns the left edges of the selected items", "status bar tip")},
		{"align_hcenter", QET::Icons::AlignHCenter, tr("Centre horizontally"), tr("Aligns the selected items on one vertical line, by their origin point for elements", "status bar tip")},
		{"align_right",   QET::Icons::AlignRight,   tr("Align right"),        tr("Aligns the right edges of the selected items", "status bar tip")},
		{"align_top",     QET::Icons::AlignTop,     tr("Align top"),         tr("Aligns the top edges of the selected items", "status bar tip")},
		{"align_vcenter", QET::Icons::AlignVCenter, tr("Centre vertically"),   tr("Aligns the selected items on one horizontal line, by their origin point for elements", "status bar tip")},
		{"align_bottom",  QET::Icons::AlignBottom,  tr("Align bottom"),          tr("Aligns the bottom edges of the selected items", "status bar tip")}
	};
	for (const auto &a : align_actions)
	{
		QAction *action = m_align_actions_group.addAction(a.icon, a.text);
		ShortcutManager::instance().registerAction(action, QStringLiteral("diagrameditor.") + QLatin1String(a.id), tr("Diagram editors"), QKeySequence());
		action->setStatusTip(a.tip);
		action->setData(QString::fromLatin1(a.id));
	}

		//Equal spaces between three or more items
	const struct { const char *id; QString text; QString tip; } distribute_actions[] = {
		{"distribute_horizontally", tr("Distribute horizontally"), tr("Puts equal spaces between the selected items, the outer two staying where they are", "status bar tip")},
		{"distribute_vertically",   tr("Distribute vertically"),   tr("Puts equal spaces between the selected items from top to bottom, the outer two staying where they are", "status bar tip")}
	};
	for (const auto &a : distribute_actions)
	{
		QAction *action = m_align_actions_group.addAction(a.text);
		ShortcutManager::instance().registerAction(action, QStringLiteral("diagrameditor.") + QLatin1String(a.id), tr("Diagram editors"), QKeySequence());
		action->setStatusTip(a.tip);
		action->setData(QString::fromLatin1(a.id));
	}

	QAction *straighten = m_align_actions_group.addAction(QET::Icons::BranchesStraighten, tr("Straighten branches"));
	ShortcutManager::instance().registerAction(straighten, "diagrameditor.straighten_branches", tr("Diagram editors"), QKeySequence());
	straighten->setStatusTip(tr("Lines up the selected symbols wired one below the other, such as fuse, contactor and motor, under the highest one", "status bar tip"));
	straighten->setData("straighten_branches");

	QAction *spread = m_align_actions_group.addAction(QET::Icons::BranchesSpread, tr("Spread branches evenly…"));
	ShortcutManager::instance().registerAction(spread, "diagrameditor.spread_branches", tr("Diagram editors"), QKeySequence());
	spread->setStatusTip(tr("Puts the same distance between the selected branches, over the whole sheet or along a line you draw", "status bar tip"));
	spread->setData("spread_branches");

	QAction *separate = m_align_actions_group.addAction(QET::Icons::WiresSeparate, tr("Separate overlapping wires"));
	ShortcutManager::instance().registerAction(separate, "diagrameditor.separate_wires", tr("Diagram editors"), QKeySequence());
	separate->setStatusTip(tr("Gives wires of different potentials that run on top of each other a lane of their own: the selected ones, or with nothing selected those of the whole sheet", "status bar tip"));
	separate->setData("separate_wires");
	connect(&m_align_actions_group, &QActionGroup::triggered, this, &QETDiagramEditor::alignGroupTriggered);

		//Select Action
	QAction *select_all     = m_select_actions_group.addAction( QET::Icons::EditSelectAll,      tr("Select All") );
	QAction *select_nothing = m_select_actions_group.addAction( QET::Icons::EditSelectNone,     tr("Select none") );
	QAction *select_invert  = m_select_actions_group.addAction( QET::Icons::EditSelectInvert,   tr("Invert selection") );
	QAction *select_all_conductors  = m_select_actions_group.addAction( QET::Icons::Conductor,      tr("Select all conductors") );
	QAction *select_all_text_fields = m_select_actions_group.addAction( QET::Icons::PartTextField,  tr("Select all text fields") );
	m_select_same_symbols = m_select_actions_group.addAction( QET::Icons::Element, tr("Select the same symbols") );

	ShortcutManager::instance().registerAction(select_all, "diagrameditor.select_all", tr("Diagram editors"), QKeySequence::SelectAll);
	ShortcutManager::instance().registerAction(select_nothing, "diagrameditor.select_nothing", tr("Diagram editors"), QKeySequence::Deselect);
	ShortcutManager::instance().registerAction(select_invert, "diagrameditor.select_invert", tr("Diagram editors"), Qt::CTRL | Qt::Key_I);
		//No default sequence for these two: they are menu actions, and the
		//point of registering them is so a user can bind one if they want.
	ShortcutManager::instance().registerAction(select_all_conductors, "diagrameditor.select_all_conductors", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(select_all_text_fields, "diagrameditor.select_all_text_fields", tr("Diagram editors"), QKeySequence());
	ShortcutManager::instance().registerAction(m_select_same_symbols, "diagrameditor.select_same_symbols", tr("Diagram editors"), QKeySequence());

	select_all    ->setStatusTip( tr("Selects all elements on the sheet", "status bar tip") );
	select_nothing->setStatusTip( tr("Deselect all elements on the sheet", "status bar tip") );
	select_invert ->setStatusTip( tr("Inverts selection of elements", "status bar tip") );
	select_all_conductors ->setStatusTip( tr("Selects all conductors on the sheet, deselects the rest", "status bar tip") );
	select_all_text_fields->setStatusTip( tr("Selects all text fields on the sheet, deselects the rest", "status bar tip") );
	m_select_same_symbols ->setStatusTip( tr("Selects every symbol on the sheet of the same kind as a selected one, deselects the rest", "status bar tip") );

	select_all    ->setData("select_all");
	select_nothing->setData("deselect");
	select_invert ->setData("invert_selection");
	select_all_conductors ->setData("select_all_conductors");
	select_all_text_fields->setData("select_all_text_fields");
	m_select_same_symbols ->setData("select_same_symbols");

	connect(&m_select_actions_group, &QActionGroup::triggered, this, &QETDiagramEditor::selectGroupTriggered);

		//Zoom actions
	QAction *zoom_in      = m_zoom_actions_group.addAction( QET::Icons::ZoomIn,       tr("Zoom In"));
	QAction *zoom_out     = m_zoom_actions_group.addAction( QET::Icons::ZoomOut,      tr("Zoom Out"));
	QAction *zoom_content = m_zoom_actions_group.addAction( QET::Icons::ZoomDraw,     tr("Zoom content"));
	QAction *zoom_fit     = m_zoom_actions_group.addAction( QET::Icons::ZoomFitBest,  tr("Fit in view"));
	QAction *zoom_reset   = m_zoom_actions_group.addAction( QET::Icons::ZoomOriginal, tr("Reset zoom"));
	QAction *center_on_cursor = m_zoom_actions_group.addAction(tr("Centre on the cursor"));
	m_zoom_action_toolBar << zoom_content << zoom_fit << zoom_reset;

	ShortcutManager::instance().registerAction(zoom_in, "diagrameditor.zoom_in", tr("Diagram editors"), QKeySequence::ZoomIn);
	ShortcutManager::instance().registerAction(zoom_out, "diagrameditor.zoom_out", tr("Diagram editors"), QKeySequence::ZoomOut);
	ShortcutManager::instance().registerAction(zoom_content, "diagrameditor.zoom_content", tr("Diagram editors"), Qt::CTRL | Qt::Key_8);
	ShortcutManager::instance().registerAction(zoom_fit, "diagrameditor.zoom_fit", tr("Diagram editors"), Qt::CTRL | Qt::Key_9);
	ShortcutManager::instance().registerAction(zoom_reset, "diagrameditor.zoom_reset", tr("Diagram editors"), Qt::CTRL | Qt::Key_0);
	ShortcutManager::instance().registerAction(center_on_cursor, "diagrameditor.center_on_cursor", tr("Diagram editors"), QKeySequence());

	zoom_in     ->setStatusTip(tr("Expand the sheet", "status bar tip"));
	zoom_out    ->setStatusTip(tr("Shrinks the sheet", "status bar tip"));
	zoom_content->setStatusTip(tr("Adjusts the zoom to display all the contents of sheet regardless of context"));
	zoom_fit    ->setStatusTip(tr("Adjusts the zoom on exactly the part of the sheet", "status bar tip"));
	zoom_reset  ->setStatusTip(tr("Restores default zoom level", "status bar tip"));
	center_on_cursor->setStatusTip(tr("Centres the sheet on the point under the mouse cursor, without changing the zoom", "status bar tip"));

	zoom_in     ->setData("zoom_in");
	zoom_out    ->setData("zoom_out");
	zoom_content->setData("zoom_content");
	zoom_fit    ->setData("zoom_fit");
	zoom_reset  ->setData("zoom_reset");
	center_on_cursor->setData("center_on_cursor");

	connect(&m_zoom_actions_group, &QActionGroup::triggered, this, &QETDiagramEditor::zoomGroupTriggered);

		//Adding action (add text, image, shape...)
	// Exclusive (the default) prevents the active action from ever being
	// unchecked by clicking it again -- Qt only lets you switch to a
	// different one. That's exactly why clicking an already-active
	// tool's own icon never actually deactivated it: confirmed by
	// logging every addItemGroupTriggered() call and finding
	// isChecked()==true on *every* click, including the one meant to
	// turn the tool off -- the click-handling code's own "was this an
	// uncheck?" check was correct, its precondition just could never
	// occur. ExclusiveOptional allows exactly one more transition:
	// clicking the currently-checked action unchecks it, leaving none
	// checked, which is required for "click the active tool to turn it
	// off" to mean anything at the QAction level at all.
	m_add_item_actions_group.setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
	QAction *add_text      = m_add_item_actions_group.addAction(QET::Icons::PartTextField, tr("Add a textfield"));
	QAction *add_image	   = m_add_item_actions_group.addAction(QET::Icons::adding_image,  tr("Add a picture"));
#ifdef QET_HAS_QTPDF
	QAction *add_pdf	   = m_add_item_actions_group.addAction(QET::Icons::adding_pdf,   tr("Add a PDF"));
#endif
	QAction *add_line	   = m_add_item_actions_group.addAction(QET::Icons::PartLine,      tr("Add line", "Draw line"));
	QAction *add_rectangle = m_add_item_actions_group.addAction(QET::Icons::PartRectangle, tr("Add a rectangle"));
	QAction *add_ellipse   = m_add_item_actions_group.addAction(QET::Icons::PartEllipse,   tr("Add an ellipse"));
	QAction *add_arc       = m_add_item_actions_group.addAction(QET::Icons::PartArc,       tr("Add an arc"));
	QAction *add_polyline  = m_add_item_actions_group.addAction(QET::Icons::PartPolygon,   tr("Add a polygon"));
	QAction *add_path      = m_add_item_actions_group.addAction(QET::Icons::PartBezier,   tr("Add a curve"));
	QAction *add_fillet    = m_add_item_actions_group.addAction(QET::Icons::DrawFillet,   tr("Add a fillet"));
	QAction *add_terminal_strip = m_add_item_actions_group.addAction(QET::Icons::TerminalStrip, tr("Add a terminal plan"));
	QAction *add_generic_device = m_add_item_actions_group.addAction(QET::Icons::GenericDevice, tr("Add a generic device…"));
		//Not an element of the drawing but a line drawn across the
		//conductors: what it crosses becomes the cores of a cable.
	m_add_cable		   = m_add_item_actions_group.addAction(QET::Icons::Cable,      tr("Draw a cable"));
	m_add_dimension_linear = m_add_item_actions_group.addAction(QET::Icons::DimensionLinear, tr("Add linear dimension"));
	m_add_dimension_chain  = m_add_item_actions_group.addAction(QET::Icons::DimensionChain,  tr("Add chain dimension"));
		//A bridge across terminals: what it crosses becomes the terminals
		//the bridge lands on.
	m_add_bridge	   = m_add_item_actions_group.addAction(QET::Icons::Bridge,     tr("Draw a bridge"));
		//A shield around a cable: the ring, and the connection point
		//it is wired from
	m_add_shield	   = m_add_item_actions_group.addAction(QET::Icons::Shield, tr("Draw a shield"));

	add_text     ->setStatusTip(tr("Adds a text field to the current sheet"));
	add_image    ->setStatusTip(tr("Add an image to the current sheet"));
#ifdef QET_HAS_QTPDF
	add_pdf      ->setStatusTip(tr("Adds a PDF page to the current sheet"));
#endif
	add_line     ->setStatusTip(tr("Add a line to the current sheet"));
	add_rectangle->setStatusTip(tr("Adds a rectangle on the current sheet"));
	add_ellipse  ->setStatusTip(tr("Add an ellipse to the current sheet"));
	add_arc      ->setStatusTip(tr("Adds an arc on the current sheet"));
	add_polyline ->setStatusTip(tr("Adds a polyline to the current sheet"));
	add_path     ->setStatusTip(tr("Adds a Bézier curve to the current sheet"));
	add_fillet   ->setStatusTip(tr("Rounds the corner between two lines of the current sheet"));
	add_terminal_strip->setStatusTip(tr("Adds a terminal plan to the current sheet"));
	add_generic_device->setStatusTip(tr("Makes a box symbol with terminals on any side and places it on the current sheet"));
	m_add_cable     ->setStatusTip(tr("Draws the main line of a cable: every conductor crossed becomes one of its cores"));
	m_add_dimension_linear->setStatusTip(tr("Adds a linear dimension to the current sheet"));
	m_add_dimension_chain ->setStatusTip(tr("Adds a chain dimension to the current sheet"));
	m_add_bridge    ->setStatusTip(tr("Draws a bridge over terminals: every terminal crossed becomes one of its connections"));
	m_add_shield    ->setStatusTip(tr("Draws the shield of a cable: a ring around the cable, wired from a connection point"));
		//A frame with its own =plant +location: the symbols drawn inside it
		//take them (see StructureBoxItem)
	QAction *add_structure_box = m_add_item_actions_group.addAction(QET::Icons::PartRectangle, tr("Add a structure box"));
	add_structure_box->setStatusTip(tr("Adds a structure box (plant, location, prefix) to the current sheet: the symbols inside it take its plant and location"));

	add_text     ->setData(QStringLiteral("text"));
	add_image    ->setData(QStringLiteral("image"));
#ifdef QET_HAS_QTPDF
	add_pdf      ->setData(QStringLiteral("pdf"));
#endif
	add_line     ->setData(QStringLiteral("line"));
	add_rectangle->setData(QStringLiteral("rectangle"));
	add_ellipse  ->setData(QStringLiteral("ellipse"));
	add_arc      ->setData(QStringLiteral("arc"));
	add_polyline ->setData(QStringLiteral("polyline"));
	add_path     ->setData(QStringLiteral("path"));
	add_fillet   ->setData(QStringLiteral("fillet"));
	add_terminal_strip->setData(QStringLiteral("terminal_strip"));
	add_generic_device->setData(QStringLiteral("generic_device"));
	m_add_cable     ->setData(QStringLiteral("cable"));
	m_add_dimension_linear->setData(QStringLiteral("dimension_linear"));
	m_add_dimension_chain ->setData(QStringLiteral("dimension_chain"));
	m_add_bridge    ->setData(QStringLiteral("bridge"));
	m_add_shield    ->setData(QStringLiteral("shield"));
	add_structure_box->setData(QStringLiteral("structure_box"));

	add_text->setCheckable(true);
	add_line->setCheckable(true);
	add_rectangle->setCheckable(true);
	add_ellipse->setCheckable(true);
	add_arc->setCheckable(true);
	add_polyline->setCheckable(true);
	add_path->setCheckable(true);
	m_add_cable->setCheckable(true);
	m_add_bridge->setCheckable(true);
	m_add_shield->setCheckable(true);
	add_fillet->setCheckable(true);
	m_add_dimension_linear->setCheckable(true);
	m_add_dimension_chain->setCheckable(true);
	add_structure_box->setCheckable(true);

	connect(&m_add_item_actions_group, &QActionGroup::triggered, this, &QETDiagramEditor::addItemGroupTriggered);
		//No default key, but an id: they can then be found by the command
		//search, bound in the Shortcuts page and placed on the shortcut bar,
		//like every other command.
	for (QAction *action : m_add_item_actions_group.actions()) {
		ShortcutManager::instance().registerAction(
			action, "diagrameditor.add_" + action->data().toString(),
			tr("Diagram editors"), QKeySequence());
	}

		//Depth action
	m_depth_action_group = QET::depthActionGroup(this);
	m_depth_action_group->setDisabled(true);

	connect(m_depth_action_group, &QActionGroup::triggered, [this](QAction *action) {
		this->currentDiagramView()->diagram()->changeZValue(action->data().value<QET::DepthOption>());
	});

	m_find = new QAction(tr("Search / Replace"), this);
	ShortcutManager::instance().registerAction(m_find, "diagrameditor.find", tr("Diagram editors"), QKeySequence::Find);
	connect(m_find, &QAction::triggered, [this]()
	{
		if (auto animator = m_search_and_replace_widget.findChild<QWidgetAnimation *>("search and replace animator")) {
			animator->setHidden(!m_search_and_replace_widget.isHidden());
		} else {
			this->m_search_and_replace_widget.setHidden(!m_search_and_replace_widget.isHidden());
		}
	});

	m_jump_to_element = new QAction(tr("Navigate to an element"), this);
	ShortcutManager::instance().registerAction(m_jump_to_element, "diagrameditor.jump_to_element", tr("Diagram editors"), Qt::CTRL | Qt::Key_G);
	m_jump_to_element->setStatusTip(tr("Quickly search for and select an element in the sheet", "status bar tip"));
	connect(m_jump_to_element, &QAction::triggered, [this]()
	{
		DiagramView *diagram_view = this->currentDiagramView();
		if (!diagram_view || !diagram_view->diagram()) {
			return;
		}
		JumpToElementDialog dialog(diagram_view->diagram(), this);
		dialog.exec();
	});
}

/**
	@brief QETDiagramEditor::setUpToolBar
*/
void QETDiagramEditor::setUpToolBar()
{
	main_tool_bar = new QToolBar(tr("Tools"), this);
	main_tool_bar -> setObjectName("toolbar");

	view_tool_bar = new QToolBar(tr("Display"), this);
	view_tool_bar -> setObjectName("display");

	diagram_tool_bar = new QToolBar(tr("Diagram"), this);
	diagram_tool_bar -> setObjectName("diagram");

	m_add_item_tool_bar = new QToolBar(tr("Add"), this);
	m_add_item_tool_bar->setObjectName("adding");

	m_depth_tool_bar = new QToolBar(tr("Depth", "toolbar title"));
	m_depth_tool_bar->setObjectName("diagram_depth_toolbar");

	m_connections_tool_bar = new QToolBar(tr("Connections", "toolbar title"), this);
	m_connections_tool_bar->setObjectName("connections");

	m_align_tool_bar = new QToolBar(tr("Align", "toolbar title"), this);
	m_align_tool_bar->setObjectName("align");

		//The toolbar buttons that are widgets, not commands. Each is held by
		//an action of this window, so it survives being taken off a toolbar.
	auto add_widget = [this](const QString &id, QWidget *widget) {
		auto *action = new QWidgetAction(this);
		action->setDefaultWidget(widget);
		action->setText(DiagramToolbarSettings::widgetTitle(id));
		m_toolbar_widgets.insert(id, action);
	};
	add_widget(QStringLiteral("widget:handler_size"), new DiagramEditorHandlerSizeWidget(this));
	add_widget(QStringLiteral("widget:text_grid"), m_text_grid_button);
	add_widget(QStringLiteral("widget:grid_step"), m_grid_step_button);
	add_widget(QStringLiteral("widget:background_color"), m_background_color_button);
		//Sits with the conductor actions it works alongside: it colours
		//the selected conductors and sets the colour of the next one drawn.
	m_conductor_color_button = new ConductorColorToolButton(this, this);
	add_widget(QStringLiteral("widget:conductor_color"), m_conductor_color_button);
	m_potential_type_button = new PotentialTypeToolButton(this, this);
	add_widget(QStringLiteral("widget:potential_type"), m_potential_type_button);

	addToolBar(Qt::TopToolBarArea, main_tool_bar);
	addToolBar(Qt::TopToolBarArea, view_tool_bar);
	addToolBar(Qt::TopToolBarArea, diagram_tool_bar);
	addToolBar(Qt::TopToolBarArea, m_add_item_tool_bar);
	addToolBar(Qt::TopToolBarArea, m_connections_tool_bar);
		//New: hidden until switched on in the toolbars' context menu, so
		//the window looks as before for everyone
	m_connections_tool_bar->hide();
		//Shown from the start, on a row of its own: the first row is full,
		//and its buttons would be hidden behind the extension arrow. The
		//toolbars' context menu hides it.
	addToolBarBreak(Qt::TopToolBarArea);
	addToolBar(Qt::TopToolBarArea, m_align_tool_bar);
	addToolBar(Qt::TopToolBarArea, m_depth_tool_bar);

	DiagramToolbarSettings::markWindow(this);
	rebuildToolBars();

	m_scripts_tool_bar = new QToolBar(tr("Scripts", "toolbar title"), this);
	m_scripts_tool_bar->setObjectName("scripts");
	addToolBar(Qt::TopToolBarArea, m_scripts_tool_bar);
#ifndef QET_HAS_SCRIPTING
	m_scripts_tool_bar->toggleViewAction()->setVisible(false);
	m_scripts_tool_bar->hide();
#endif
}

/**
	@brief QETDiagramEditor::rebuildToolBars
	Fill every toolbar from DiagramToolbarSettings, adding the user's own
	toolbars that this window does not have yet and removing those that
	were deleted. Called when the window is built, when the settings
	change, and when the stored scripts change (a script can be on any
	toolbar).
*/
void QETDiagramEditor::rebuildToolBars()
{
	const QList<DiagramToolbarSettings::Toolbar> custom = DiagramToolbarSettings::customToolbars();
	QStringList custom_names;
	for (const DiagramToolbarSettings::Toolbar &toolbar : custom) {
		custom_names << toolbar.name;
	}
	for (QToolBar *toolbar : m_custom_tool_bars) {
		if (!custom_names.contains(toolbar->objectName())) {
			removeToolBar(toolbar);
			toolbar->deleteLater();
		}
	}
	m_custom_tool_bars.erase(std::remove_if(m_custom_tool_bars.begin(), m_custom_tool_bars.end(),
		[&custom_names](QToolBar *toolbar) { return !custom_names.contains(toolbar->objectName()); }),
		m_custom_tool_bars.end());

	for (const DiagramToolbarSettings::Toolbar &toolbar : custom)
	{
		auto existing = std::find_if(m_custom_tool_bars.cbegin(), m_custom_tool_bars.cend(),
			[&toolbar](QToolBar *t) { return t->objectName() == toolbar.name; });
		if (existing != m_custom_tool_bars.cend()) {
			(*existing)->setWindowTitle(toolbar.title);
			continue;
		}
		auto *new_tool_bar = new QToolBar(toolbar.title, this);
		new_tool_bar->setObjectName(toolbar.name);
		new_tool_bar->setMovable(!ToolbarSettings::locked());
		addToolBar(Qt::TopToolBarArea, new_tool_bar);
		m_custom_tool_bars << new_tool_bar;
	}

	auto resolve = [this](const QString &id) -> QAction * {
		if (DiagramToolbarSettings::isWidget(id)) {
			return m_toolbar_widgets.value(id);
		}
		return ShortcutManager::instance().action(id, this);
	};
	const QList<QToolBar *> built_in {main_tool_bar, view_tool_bar, diagram_tool_bar,
					   m_add_item_tool_bar, m_connections_tool_bar,
					   m_align_tool_bar, m_depth_tool_bar};
	for (QToolBar *toolbar : built_in + m_custom_tool_bars) {
		DiagramToolbarSettings::fill(toolbar, DiagramToolbarSettings::ids(toolbar->objectName()), resolve);
			//A click places the symbol, the arrow beside it chooses it
		for (QAction *action : m_connection_actions)
			if (auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(action)))
				button->setPopupMode(QToolButton::MenuButtonPopup);
	}
}

/**
	@brief QETDiagramEditor::setUpMenu
*/
void QETDiagramEditor::setUpMenu()
{

	QMenu* menu_fichier	  = new QMenu(tr("&File"), this);
	QMenu* menu_edition	  = new QMenu(tr("&Edit"), this);
	QMenu* menu_project	  = new QMenu(tr("&Project"), this);
		//Numbering of everything the project numbers, kept together
		//and sitting right behind the project it belongs to
	QMenu* menu_numbering = new QMenu(tr("Numbering"), this);
	QMenu* menu_lists     = new QMenu(tr("Lists"), this);
	QMenu* menu_affichage = new QMenu(tr("Displ&ay"), this);
	menu_affichage->setObjectName(QStringLiteral("display_menu"));
	// QMenu *menu_outils    = new QMenu(tr("O&utils"), this);
	windows_menu = new QMenu(tr("Wi&ndows"), this);

	insertMenu(settings_menu_, menu_fichier);
	insertMenu(settings_menu_, menu_edition);
	insertMenu(settings_menu_, menu_project);
	insertMenu(settings_menu_, menu_numbering);
	insertMenu(settings_menu_, menu_lists);
	insertMenu(settings_menu_, menu_affichage);
	insertMenu(help_menu_, windows_menu);

		//Every import in one place, File > Import: the projects of other
		//programs first, then the parts which become elements. Part import
		//had a menu of its own on the menu bar for two entries.
	QMenu *menu_import = new QMenu(tr("&Import"), this);
	menu_import->setObjectName(QStringLiteral("import_menu"));
	menu_import->setIcon(QET::Icons::DocumentOpen);
	// Cabinet layout: mounting surfaces, DIN rails, ducts and devices drawn
	// to scale, and their drilling patterns as DXF
	insertMenu(settings_menu_, new PanelMenu(this));

	// File menu
		// Add the RecentFiles menu itself, not a copy of the actions it
		// happened to hold at construction time. RecentFiles::buildMenu()
		// clears that menu and creates fresh QActions every time a file is
		// opened, so a snapshot taken here never gained an entry again and
		// the list only looked right after a restart (bugtracker #97).
		//
		// The menu is an application-wide singleton and several editor
		// windows may exist. QMenu::addMenu() adds the submenu's menuAction()
		// rather than reparenting it, so every window shows the same live
		// menu, which is the intent.
	QMenu *recentfile = QETApp::projectsRecentFiles()->menu();
	recentfile->setTitle(tr("&Latest files"));
	recentfile->setIcon(QET::Icons::DocumentOpenRecent);
	menu_fichier->addMenu(recentfile);
	connect(QETApp::projectsRecentFiles(), &RecentFiles::fileOpeningRequested, this, &QETDiagramEditor::openRecentFile);
	menu_fichier -> addActions(m_file_actions_group.actions());
	menu_fichier -> addSeparator();
#if QT_CONFIG(process)
		//An sPlan 8 schematic (.spl8, Abacom) drawn anew as a project
	QAction *import_splan = menu_import->addAction(
		QET::Icons::DocumentOpen, tr("Import sPlan schematic (.spl8)…"));
	import_splan->setObjectName(QStringLiteral("import_splan"));
	import_splan->setStatusTip(tr("Reads an sPlan 8 schematic and draws it "
				      "anew as a QElectroTech project"));
	connect(import_splan, &QAction::triggered, this, [this]() {
		if (!ImportConsent::confirm(this, ImportConsent::Source::Splan))
			return;
		SplanImportDialog dialog(this);
		QTimer::singleShot(0, &dialog, [&dialog]() {
			dialog.chooseSource();
		});
		if (dialog.exec() != QDialog::Accepted
			|| dialog.resultPath().isEmpty())
			return;
			// with its box ticked, the import keeps its device boxes in
			// the user collection
		if (m_element_collection_widget)
			m_element_collection_widget->reload();
		openAndAddProject(dialog.resultPath());
	});
		//A WSCAD project (a folder with Database/WSCAD6.db and the
		//.wsELD pages) as an editable project; the dialog of the sPlan
		//import in its WSCAD kind
	QAction *import_wscad = menu_import->addAction(
		QET::Icons::DocumentOpen, tr("Import WSCAD project…"));
	import_wscad->setObjectName(QStringLiteral("import_wscad"));
	import_wscad->setStatusTip(tr("Reads a WSCAD project (schematic pages, "
				      "symbols, wires, cross references) as an "
				      "editable QElectroTech project"));
	connect(import_wscad, &QAction::triggered, this, [this]() {
		if (!ImportConsent::confirm(this, ImportConsent::Source::Wscad))
			return;
		SplanImportDialog dialog(this, SplanImportDialog::Kind::Wscad);
		QTimer::singleShot(0, &dialog, [&dialog]() {
			dialog.chooseSource();
		});
		if (dialog.exec() != QDialog::Accepted
			|| dialog.resultPath().isEmpty())
			return;
			// with its box ticked, the import keeps the WSCAD symbols
			// in the user collection
		if (m_element_collection_widget)
			m_element_collection_widget->reload();
		openAndAddProject(dialog.resultPath());
	});
#endif
	menu_import -> addSeparator();
	//menu_fichier -> addAction(import_diagram);
#if QT_CONFIG(process)
		//An EPLAN project archive (.zw1) or export archive (.epdz) as a new
		//QElectroTech project
	QAction *import_eplan_project = menu_import->addAction(
		QET::Icons::DocumentOpen, tr("Import EPLAN project (.zw1, .epdz)…"));
	import_eplan_project->setObjectName(QStringLiteral("import_eplan_project"));
	import_eplan_project->setStatusTip(tr("Reads an EPLAN project archive or export archive and opens it as a QElectroTech project"));
	connect(import_eplan_project, &QAction::triggered, this, [this]() {
		if (!ImportConsent::confirm(this, ImportConsent::Source::EplanProject)) return;
		EplanProjectImportDialog dialog(this);
			// the file dialog over the import dialog: cancelled, the import
			// dialog still takes a dropped file
		QTimer::singleShot(0, &dialog, [&dialog]() { dialog.chooseArchive(); });
		if (dialog.exec() != QDialog::Accepted || dialog.resultPath().isEmpty()) return;
			// the import may have kept parts in the user collection
		if (m_element_collection_widget) m_element_collection_widget->reload();
		openAndAddProject(dialog.resultPath());
	});
#endif
#if defined(QET_HAS_SCRIPTING) && QT_CONFIG(process)
		//FluidSIM 6 circuits (.circ) as a new project, drawn with own graphics;
		//the import program writes it through scripting, so only with it
	QAction *import_fluidsim = menu_import->addAction(
		QET::Icons::DocumentOpen, tr("Import FluidSIM circuit (.circ)…"));
	import_fluidsim->setObjectName(QStringLiteral("import_fluidsim"));
	import_fluidsim->setStatusTip(tr("Reads FluidSIM circuits with their parts, wires, links, values and GRAFCET and opens them as a QElectroTech project"));
	connect(import_fluidsim, &QAction::triggered, this, [this]() {
		const QString result = FluidSimImport::run(this);
		if (!result.isEmpty()) openAndAddProject(result);
	});
#endif
	menu_import -> addSeparator();
	// one entry for every file kind: the dialog tells it by the file
	QAction *import_part = menu_import->addAction(tr("Import part…"));
	import_part->setObjectName(QStringLiteral("import_part"));
	import_part->setStatusTip(tr("Builds elements from manufacturer data: a DXF package from the EPLAN Data Portal, a DXF, a part in EPLAN format (.edz), a DWG or an Asset Administration Shell (.aasx)"));
	connect(import_part, &QAction::triggered, this, [this]() {
		EplanImportDialog dialog(this);
		// the file dialog over the import dialog: cancelled, the import
		// dialog still offers a folder or a dropped file
		QTimer::singleShot(0, &dialog, [&dialog]() { dialog.chooseSource(); });
		if (dialog.exec() == QDialog::Accepted && m_element_collection_widget)
			m_element_collection_widget->reload();
	});
	// all macros of a manufacturer in one download
	QAction *import_macro_package = menu_import->addAction(tr("From a manufacturer macro package (ZIP)…"));
	import_macro_package->setObjectName(QStringLiteral("import_macro_package"));
	connect(import_macro_package, &QAction::triggered, this, [this]() {
		MacroPackageDialog dialog(this);
		dialog.exec();
		if (!m_element_collection_widget) return;
			// a package chosen now: its tab appears in the elements panel
		m_element_collection_widget->updatePackageTab();
		if (!dialog.writtenPaths().isEmpty())
			m_element_collection_widget->reload();
	});
	menu_fichier -> addMenu(menu_import);
	menu_fichier -> addSeparator();
	menu_fichier -> addAction(m_export_to_images);
	menu_fichier -> addAction(m_export_to_pdf);
	menu_fichier -> addAction(m_export_delivery);
	menu_fichier -> addAction(m_print);
	menu_fichier -> addSeparator();
	menu_fichier -> addAction(m_quit_editor);

	// menu Edition
	menu_edition -> addAction(undo);
	menu_edition -> addAction(redo);
	menu_edition -> addSeparator();
	menu_edition -> addAction(m_cut);
	menu_edition -> addAction(m_copy);
	menu_edition -> addAction(m_paste);
		//Kept short (see #1336): the less used kinds of the same command
		//sit one level down, next to the command they belong to. Every
		//action and its shortcut is unchanged.
	QMenu *paste_menu = menu_edition -> addMenu(QET::Icons::EditPaste, tr("Paste special"));
	paste_menu -> addAction(m_paste_origin);
	paste_menu -> addAction(m_paste_element_info);
	menu_edition -> addAction(m_duplicate);
	menu_edition -> addAction(m_configure_duplicate);
	menu_edition -> addSeparator();
		//The same actions the "Ajouter" toolbar holds. They were toolbar-only,
		//which left them unreachable for anyone working without a mouse: a
		//toolbar button has no key, so text fields, images and every drawing
		//shape simply could not be added. m_depth_action_group below has
		//always been in both places; this brings these into line with it.
		//Tool menus: no radio button in front of each tool (see ToolMenu)
		//
		//The Edit menu's Add holds everything put on a sheet: an element,
		//the last element again and the drawing tools
		//(#1336 again: the Edit menu had grown back to thirty entries).
		//The folio's context menu keeps m_add_item_menu, the tools alone,
		//as it lists the two insert entries beside it.
	m_add_item_menu = new ToolMenu(tr("&Add"), menu_edition);
	m_add_item_menu -> setIcon(QET::Icons::Add);
	m_add_item_menu -> addActions(m_add_item_actions_group.actions());
	QMenu *edit_add_menu = new ToolMenu(tr("&Add"), menu_edition);
	edit_add_menu -> setIcon(QET::Icons::Add);
	menu_edition -> addMenu(edit_add_menu);
	edit_add_menu -> addAction(m_show_element_picker);
	edit_add_menu -> addAction(m_insert_last_element);
	edit_add_menu -> addSeparator();
		//The tape measure's two dimensions are among these tools: the
		//"Tape measure" submenu which repeated them has gone
	edit_add_menu -> addActions(m_add_item_actions_group.actions());
	menu_edition -> addSeparator();
		//The menu had grown to over forty entries and no longer fitted on a
		//laptop screen (issue #1336). Whole families now sit one level down,
		//as Ajouter and Aligner already did; every action and its shortcut
		//is unchanged.
	QMenu *select_menu = menu_edition -> addMenu(QET::Icons::EditSelectAll, tr("Selection"));
	select_menu -> addActions(m_select_actions_group.actions());
	select_menu -> addSeparator();
	select_menu -> addMenu(m_selection_filter_menu);
	menu_edition -> addSeparator();
	menu_edition -> addAction(m_edit_selection);
	menu_edition -> addAction(m_delete_selection);
	QMenu *turn_menu = menu_edition -> addMenu(QET::Icons::TransformRotate, tr("Rotate and mirror"));
	turn_menu -> addAction(m_rotate_selection);
	turn_menu -> addAction(m_rotate_group_selection);
	turn_menu -> addSeparator();
	turn_menu -> addAction(m_mirror_horizontal);
	turn_menu -> addAction(m_mirror_vertical);
	QMenu *texts_menu = menu_edition -> addMenu(QET::Icons::PartText, tr("Texts"));
	texts_menu -> addAction(m_rotate_texts);
	texts_menu -> addAction(m_place_texts);
	texts_menu -> addAction(m_text_destination);
	texts_menu -> addAction(m_text_clearance);
	texts_menu -> addSeparator();
	texts_menu -> addAction(m_copy_text_format);
	texts_menu -> addAction(m_apply_text_format);
	QMenu *symbols_menu = menu_edition -> addMenu(QET::Icons::Element, tr("Symbols"));
	symbols_menu -> addAction(m_replace_symbols);
	symbols_menu -> addAction(m_place_on_cabinet_layout);
	symbols_menu -> addAction(m_join_terminal);
	symbols_menu -> addAction(m_show_as_dot);
	symbols_menu -> addAction(m_find_element);
	symbols_menu -> addAction(m_contact_display);
		//Circuit types are symbols drawn once and used many times
	symbols_menu -> addSeparator();
	symbols_menu -> addAction(m_make_circuit_type);
	symbols_menu -> addAction(m_insert_circuit_instance);
	symbols_menu -> addAction(m_detach_circuit_instance);
	symbols_menu -> addAction(m_edit_circuit_types);
	QMenu *group_menu = menu_edition -> addMenu(QET::Icons::textGroup, tr("Group", "fr: Grouper"));
	group_menu -> addAction(m_group_selection);
	group_menu -> addAction(m_ungroup_selection);
	group_menu -> addAction(m_scale_group);
	group_menu -> addAction(m_symbol_to_picture);
	group_menu -> addSeparator();
	group_menu -> addAction(m_group_selected_texts);
	m_align_menu = menu_edition -> addMenu(tr("Align"));
		//In the order setUpActions() adds them, a separator before each block
	const QStringList blocks {
		QStringLiteral("align_left"), QStringLiteral("align_top"),
		QStringLiteral("distribute_horizontally"), QStringLiteral("separate_wires")};
	for (QAction *action : m_align_actions_group.actions()) {
		if (blocks.contains(action->data().toString()))
			m_align_menu -> addSeparator();
		m_align_menu -> addAction(action);
	}
	menu_edition -> addSeparator();
	menu_edition -> addAction(m_conductor_reset);
	menu_edition -> addSeparator();
	menu_edition -> addAction(m_edit_diagram_properties);
		//Shared with the folio's context menu (see
		//DiagramView::contextMenuActions()).
	m_row_column_menu = menu_edition -> addMenu(tr("Rows and columns"));
	m_row_column_menu -> setIcon(QET::Icons::EditTableInsertColumnRight);
	m_row_column_menu -> addActions(m_row_column_actions_group.actions());
	QMenu *depth_menu = menu_edition -> addMenu(QET::Icons::BringForward, tr("Depth"));
	depth_menu -> addActions(m_depth_action_group->actions());
	menu_edition -> addSeparator();
		//Finding things on the sheets, and finding and repeating commands
	QMenu *search_menu = menu_edition -> addMenu(QET::Icons::ZoomDraw, tr("Search"));
	search_menu -> addAction(m_find);
	search_menu -> addAction(m_jump_to_element);
	search_menu -> addSeparator();
	search_menu -> addAction(m_command_search);
	search_menu -> addAction(m_show_shortcut_bar);
	search_menu -> addAction(m_repeat_last_command);

	// menu Projet
		//Thirty-eight entries had grown into a menu two columns wide that
		//covered the screen. Families now sit one level down, as in the
		//Edit menu (#1336); every action and its shortcut is unchanged.
	menu_project -> addAction(m_project_edit_properties);
	menu_project -> addAction(m_project_history);
	menu_project -> addAction(m_project_languages);
	menu_project -> addSeparator();
	menu_project -> addAction(m_project_add_diagram);
	menu_project -> addAction(m_remove_diagram_from_project);
	menu_project -> addAction(m_clean_project);
	menu_project -> addSeparator();
		//The project's settings for how wires and terminals join
	QMenu *wiring_menu = menu_project -> addMenu(QET::Icons::Autoconnect, tr("Wiring rules"));
	wiring_menu -> addAction(m_auto_conductor);
		//Sits beside m_auto_conductor, the setting it pairs with. It was
		//toolbar-only and so had no keyboard route at all.
	wiring_menu -> addAction(m_auto_break_conductor);
	wiring_menu -> addAction(m_live_auto_connect);
	wiring_menu -> addAction(m_connect_aligned);
	wiring_menu -> addSeparator();
	wiring_menu -> addAction(m_terminal_strip_labels);
	wiring_menu -> addAction(m_terminal_strip_bridges);
	wiring_menu -> addAction(m_bridges_join_potential);
	wiring_menu -> addAction(m_terminals_join_by_label);
	wiring_menu -> addAction(m_joined_terminals_one_circuit);
		//Every check at once in the Check panel, then each on its own
	QMenu *check_menu = menu_project -> addMenu(tr("Check"));
	check_menu -> addAction(m_check_project);
	check_menu -> addSeparator();
	check_menu -> addAction(m_find_duplicate_labels);
	check_menu -> addAction(m_check_potentials);
	check_menu -> addAction(m_check_open_wire_ends);
	check_menu -> addAction(m_check_device_types);
	QMenu *parts_menu = menu_project -> addMenu(tr("Devices and parts"));
	parts_menu -> addAction(m_device_types);
	parts_menu -> addAction(m_part_types);
	parts_menu -> addAction(m_manage_material_list);
	parts_menu -> addAction(m_place_plc_channel);
	QMenu *symbols_update_menu = menu_project -> addMenu(QET::Icons::ViewRefresh, tr("Update symbols"));
	symbols_update_menu -> addAction(m_reload_element_drawings);
	symbols_update_menu -> addAction(m_update_elements_from_collections);
	symbols_update_menu -> addAction(m_reset_symbol_texts);
	menu_project -> addSeparator();
	menu_project -> addAction(m_layers);
	menu_project -> addAction(m_plants_locations);
	menu_project -> addAction(m_reports);
	menu_project -> addAction(m_project_wiring_list_view);
		//The CSV and the other file exports of the project's lists
	QMenu *export_menu = menu_project -> addMenu(QET::Icons::DocumentExport, tr("Export lists"));
	export_menu -> addAction(m_csv_export);
	export_menu -> addAction(m_export_cable_list);
		//The terminal list export sits with the other CSV exports
		//too: a person looking for it looks where the cable list
		//export is, not in the menu which makes the table
	export_menu -> addAction(m_export_terminal_list);
	export_menu -> addAction(m_project_export_conductor_num);
	export_menu -> addAction(m_project_export_label_lists);
	export_menu -> addAction(m_project_export_wiring_list);
#ifdef QET_EXPORT_PROJECT_DB
	export_menu -> addSeparator();
	export_menu -> addAction(m_export_project_db);
#endif
#ifdef QET_HAS_SCRIPTING
	menu_project -> addSeparator();
	m_scripts_menu = menu_project -> addMenu(tr("Scripts"));
	rebuildScriptActions();
	connect(&ScriptLibrary::instance(), &ScriptLibrary::changed,
		this, &QETDiagramEditor::rebuildScriptActions);
	AssistantInfo::watch();
#endif

	// menu Numbering
		//Everything the project numbers sits here together: the
		//terminals have come out of the project menu, the cables are
		//the new one, and the wires by a pattern
	WireNumberPatternDialog::addMenu(this, menu_numbering);
	menu_numbering -> addAction(m_terminal_numbering);
	menu_numbering -> addAction(m_device_renumbering);
	menu_numbering -> addAction(m_cable_numbering);
	const auto show_renumbering = [this]() {
		m_device_renumbering->setVisible(QetSettings::renumberDevicesByLabel());
	};
	show_renumbering();
	connect(menu_numbering, &QMenu::aboutToShow, this, show_renumbering);

	// menu Listes
		//Everything which drops a table or a list onto the sheets has
		//come out of the project menu and sits here together: the
		//summary, the material list, the SPS list, the terminal strip
		//tools and the cable list. The CSV exports stay with the other
		//exports in the project menu, the cable list's among them; the
		//terminal list export is there too, and keeps its own entry
		//here as well, beside the entry which makes such a list
	menu_lists -> addAction(m_add_summary);
	menu_lists -> addAction(m_add_nomenclature);
	menu_lists -> addAction(m_add_plc_list);
	menu_lists -> addSeparator();
	menu_lists -> addAction(m_terminal_strip_dialog);
	menu_lists -> addAction(m_project_terminalBloc);
	menu_lists -> addSeparator();
	menu_lists -> addAction(m_add_cable_list);
	menu_lists -> addAction(m_add_revision_table);
	menu_lists -> addAction(m_add_device_list);
	menu_lists -> addAction(m_add_wiring_table);
	menu_lists -> addAction(m_add_signal_list);
	menu_lists -> addAction(m_add_pin_table);
	menu_lists -> addAction(m_add_terminal_list);
	menu_lists -> addAction(m_export_terminal_list);

	main_tool_bar         -> toggleViewAction() -> setStatusTip(tr("Display or hide the main toolbar"));
	view_tool_bar         -> toggleViewAction() -> setStatusTip(tr("Display or hide the Display toolbar"));
	diagram_tool_bar      -> toggleViewAction() -> setStatusTip(tr("Display or hide the Diagram toolbar"));
	qdw_pa           -> toggleViewAction() -> setStatusTip(tr("Show or hide the elements panel"));
	qdw_undo         -> toggleViewAction() -> setStatusTip(tr("Display or hide the undo list"));
	if (m_device_navigator_dock) {
		m_device_navigator_dock->toggleViewAction()->setStatusTip(tr("Show or hide the device navigator"));
	}
	if (m_check_panel_dock) {
		m_check_panel_dock->toggleViewAction()->setStatusTip(tr("Show or hide the Check panel"));
	}
	if (m_cabinet_layout_dock) {
		m_cabinet_layout_dock->toggleViewAction()->setStatusTip(
			tr("Show or hide the devices to drag onto a cabinet layout"));
	}
	if (m_parts_panel_dock) {
		m_parts_panel_dock->toggleViewAction()->setStatusTip(tr("Show or hide the parts of your materials lists, to drag onto the sheet"));
	}


	// menu Affichage
	QMenu *projects_view_mode = menu_affichage -> addMenu(QET::Icons::ConfigureToolbars, tr("Display projects"));
	projects_view_mode -> setTearOffEnabled(true);
	projects_view_mode -> addAction(m_windowed_view_mode);
	projects_view_mode -> addAction(m_tabbed_view_mode);

	menu_affichage -> addSeparator();
	menu_affichage -> addAction(m_mode_selection);
	menu_affichage -> addAction(m_mode_visualise);
	menu_affichage -> addSeparator();
	menu_affichage -> addAction(m_draw_grid);
	menu_affichage -> addAction(m_grid_snap);
		//The rest of the grid and the drawing aids, one level down: the
		//menu had grown taller than a laptop screen
	QMenu *grid_menu = menu_affichage -> addMenu(tr("Grid and guides"));
	grid_menu -> addMenu(m_grid_step_menu);
	grid_menu -> addMenu(m_text_grid_menu);
	grid_menu -> addSeparator();
	grid_menu -> addAction(m_crosshair);
	grid_menu -> addAction(m_draw_guides);
	menu_affichage -> addAction(m_cell_rulers);
	menu_affichage -> addAction(m_cell_lines);
	menu_affichage -> addAction(m_revision_changes);
	menu_affichage -> addMenu(m_shown_kinds_menu);
	menu_affichage -> addMenu(m_background_color_button->menu());
	menu_affichage -> addAction(m_background_color_button->darkModeAction());
		//The panels, and the folding of the docks added in the
		//constructor
	QMenu *panels_menu = menu_affichage -> addMenu(tr("Panels"));
	panels_menu -> setObjectName(QStringLiteral("panels_menu"));
	if (m_device_navigator_dock) {
		panels_menu -> addAction(m_device_navigator_dock->toggleViewAction());
	}
	if (m_check_panel_dock) {
		panels_menu -> addAction(m_check_panel_dock->toggleViewAction());
	}
	if (m_cabinet_layout_dock) {
		panels_menu -> addAction(m_cabinet_layout_dock->toggleViewAction());
	}
	if (m_parts_panel_dock) {
		panels_menu -> addAction(m_parts_panel_dock->toggleViewAction());
	}
	menu_affichage -> addSeparator();
	menu_affichage -> addActions(m_zoom_actions_group.actions());

	// menu Fenetres
	slot_updateWindowsMenu();
}

/**
	Permet de quitter l'application lors de la fermeture de la fenetre principale
	@param qce Le QCloseEvent correspondant a l'evenement de fermeture
*/
void QETDiagramEditor::closeEvent(QCloseEvent *qce)
{
		//The projects open now, for QETApp::reopenLastProjects(), when this
		//is the last window: closing one of several mid-session keeps
		//nothing, and File > Quit records those of every window itself
		//(QETApp::closeEveryEditor())
	QStringList open_here;
		//and the folio each one shows, to show it again
	QVariantMap folio_at_quit = QSettings().value(QStringLiteral("projects/folio_at_quit")).toMap();
	for (ProjectView *project_view : openedProjects()) {
		const QString file = project_view->project()->filePath();
		if (file.isEmpty())
			continue;
		open_here << file;
		if (DiagramView *view = project_view->currentDiagram())
			folio_at_quit.insert(file, project_view->project()->folioIndex(view->diagram()));
	}

	// quitte directement s'il n'y a aucun projet ouvert
	bool can_quit = true;
	if (openedProjects().count()) {
		// s'assure que la fenetre soit visible s'il y a des projets a fermer
		if (!isVisible() || isMinimized()) {
			if (isMaximized()) showMaximized();
			else showNormal();
		}
		// sinon demande la permission de fermer chaque projet
		foreach(ProjectView *project, openedProjects()) {
			if (!closeProject(project)) {
				can_quit = false;
				qce -> ignore();
				break;
			}
		}
	}
	if (can_quit) {
		if (QETApp::diagramEditors().size() <= 1)
			QSettings().setValue(QStringLiteral("projects/open_at_quit"), open_here);
		QSettings().setValue(QStringLiteral("projects/folio_at_quit"), folio_at_quit);
		writeSettings();
		setAttribute(Qt::WA_DeleteOnClose);
		qce -> accept();
	}
}

/**
	@brief QETDiagramEditor::event
	Reimplemented to :
	-Load elements collection when WindowActivate.
	@param e
	@return
*/
bool QETDiagramEditor::event(QEvent *e)
{
	if (m_first_show && e->type() == QEvent::WindowActivate)
	{
		m_first_show = false;
		QTimer::singleShot(250, m_element_collection_widget, &ElementsCollectionWidget::reload);
	}
	if (e->type() == QEvent::ApplicationPaletteChange || e->type() == QEvent::PaletteChange)
	{
		for (ConnectionSymbols::Kind kind : ConnectionSymbols::kinds())
			updateConnectionAction(kind);
		if (m_grid_snap)
			m_grid_snap->setIcon(gridSnapIcon());
		if (m_snap_status_button)
			m_snap_status_button->setIcon(magnetIcon());
	}
	return(QETMainWindow::event(e));
}

/**
	@brief QETDiagramEditor::save
	Ask the current active project to save
*/
void QETDiagramEditor::save()
{
	if (ProjectView *project_view = currentProjectView()) {
		QETResult saved = project_view -> save();

		if (saved.isOk()) {
			//save_file -> setDisabled(true);
			QETApp::projectsRecentFiles() -> fileWasOpened(project_view -> project() -> filePath());

			QString title = (project_view -> project() -> title ());
			if (title.isEmpty()) title = "QElectroTech ";
			QString filePath = (project_view -> project() -> filePath ());
			statusBar()-> showMessage(tr("Project %1 registered in the directory: %2.").arg(title).arg (filePath), 2000);
			m_element_collection_widget->highlightUnusedElement();
			showOutsideSheetAfterSave(project_view->project());
		}
		else {
			showError(saved);
		}
	}
}

/**
	@brief QETDiagramEditor::saveAs
	Ask the current active project to save as
*/
void QETDiagramEditor::saveAs()
{
	if (ProjectView *project_view = currentProjectView()) {
		QETResult save_file = project_view -> saveAs();
		if (save_file.isOk()) {
			QETApp::projectsRecentFiles() -> fileWasOpened(project_view -> project() -> filePath());

			QString title = (project_view -> project() -> title ());
			if (title.isEmpty()) title = "QElectroTech ";
			QString filePath = (project_view -> project() -> filePath ());
			statusBar()->showMessage(tr("Project %1 registered in the directory: %2.").arg(title).arg (filePath), 2000);
			m_element_collection_widget->highlightUnusedElement();
			showOutsideSheetAfterSave(project_view->project());
		}
		else {
			showError(save_file);
		}
	}
}

/**
	@brief QETDiagramEditor::newProject
	Create a new project with an empty diagram
	@return
*/
bool QETDiagramEditor::newProject()
{
	auto new_project = new QETProject(this);
	if (DrawingLayers::autoAddStandardLayersToNewProjects()) {
		DrawingLayers::Set layers = new_project->drawingLayers();
		DrawingLayers::loadStandardPresets(layers);
		new_project->setDrawingLayers(layers);
	}

	// add new diagram
	new_project -> addNewDiagram();

	return addProject(new_project);
}

/**
	@brief QETDiagramEditor::newProjectFromTemplate
	Ask which project template to start from, and open a new project made
	from it (#852).
	@return true if a project was opened
*/
bool QETDiagramEditor::newProjectFromTemplate()
{
	const QList<ProjectTemplates::Entry> templates = ProjectTemplates::list(QETApp::projectTemplateFolders());
	if (templates.isEmpty()) {
		QMessageBox::information(
					this,
					tr("New from template"),
					tr("There is no project template yet. A template is a project saved as a .qet file in the folder %1")
					.arg(QDir::toNativeSeparators(QETApp::customProjectTemplatesDir())));
		return false;
	}

	QStringList names;
	for (const ProjectTemplates::Entry &entry : templates)
		names << tr("%1 (%2)").arg(entry.name, entry.origin);
	bool accepted = false;
	const QString chosen = QInputDialog::getItem(this, tr("New from template"),
												 tr("Start the new project from:"),
												 names, 0, false, &accepted);
	if (!accepted)
		return false;
	return newProjectFromTemplateFile(templates.at(names.indexOf(chosen)).path);
}

/**
	@brief QETDiagramEditor::newProjectFromTemplateFile
	Open a new project made from the template @p path: an untitled copy, with
	a uuid of its own, that Save asks a file name for. A template without a
	folio gets an empty one, as a new project does.
	@return true if a project was opened
*/
bool QETDiagramEditor::newProjectFromTemplateFile(const QString &path)
{
	QTemporaryDir dir;
	QString error;
	const QString copy = dir.filePath(QStringLiteral("template.qet"));
	if (!dir.isValid() || !ProjectTemplates::prepareCopy(path, copy, &error)) {
		QMessageBox::warning(this, tr("New from template"),
							 error.isEmpty() ? tr("Cannot make a copy of the template.") : error);
		return false;
	}

	auto new_project = new QETProject(copy, QString(), this);
	if (new_project->state() != QETProject::Ok) {
		delete new_project;
		QMessageBox::warning(this, tr("New from template"),
							 tr("Cannot open the template %1.").arg(QFileInfo(path).fileName()));
		return false;
	}
	if (new_project->diagrams().isEmpty())
		new_project->addNewDiagram();
	return addProject(new_project);
}

/**
	@brief QETDiagramEditor::newAutoConnectProject
	Create a new project with an empty diagram, in which terminals in line
	connect by themselves (AutoConnect). The kind is fixed for good.
	@return
*/
bool QETDiagramEditor::newAutoConnectProject()
{
	auto new_project = new QETProject(this);
	new_project -> setLiveAutoConnect(true);
	new_project -> addNewDiagram();

	return addProject(new_project);
}

/**
	Slot utilise pour ouvrir un fichier recent.
	Transfere filepath au slot openAndAddDiagram seulement si cet editeur est
	actif
	@param filepath Fichier a ouvrir
	@see openAndAddDiagram
*/
bool QETDiagramEditor::openRecentFile(const QString &filepath)
{
	// small hack to prevent all diagram editors from trying to topen the required
	// recent file at the same time
	if (qApp -> activeWindow() != this) return(false);
	return(openAndAddProject(filepath));
}

/**
	Cette fonction demande un nom de fichier a ouvrir a l'utilisateur
	@return true si l'ouverture a reussi, false sinon
*/
bool QETDiagramEditor::openProject()
{
	// demande un chemin de fichier a ouvrir a l'utilisateur
	QString filepath = QFileDialog::getOpenFileName(
		this,
		tr("Open a file"),
		open_dialog_dir.absolutePath(),
		QETProject::openFileFilter() + ";;" + tr("XML Files (*.xml);;All files (*)")
	);
	if (filepath.isEmpty()) return(false);

	// retient le dossier contenant le dernier projet ouvert
	open_dialog_dir = QDir(filepath);

	// ouvre le fichier
	return(openAndAddProject(filepath));
}

/**
	Ferme un projet
	@param project_view Projet a fermer
	@return true si la fermeture du projet a reussi, false sinon
	Note : cette methode renvoie true si project est nul
*/
bool QETDiagramEditor::closeProject(ProjectView *project_view)
{
	if (project_view) {
		activateProject(project_view);
		if (QMdiSubWindow *sub_window = subWindowForWidget(project_view)){
			return(sub_window -> close());
		}
	}
	return(true);
}

/**
	Ferme un projet
	@param project projet a fermer
	@return true si la fermeture du fichier a reussi, false sinon
	Note : cette methode renvoie true si project est nul
*/
bool QETDiagramEditor::closeProject(QETProject *project)
{
	if (ProjectView *project_view = findProject(project)) {
		return(closeProject(project_view));
	}
	return(true);
}

/**
	@brief QETDiagramEditor::askAboutLock
	Tell the user who has the project @p filepath open and let them choose.
	Read-only is the default: opening anyway can lose the other person's
	work, and a lock left by a crash on another machine cannot be told from
	a live one, which is why the age of the last sign of life is shown.
*/
QETDiagramEditor::LockChoice QETDiagramEditor::askAboutLock(
		const QString &filepath,
		const ProjectLock::Holder &holder)
{
	const QString name = QFileInfo(filepath).fileName();
	QString text;
	if (holder.session == QLatin1String("?")) {
		text = tr("%1 is being opened by another session of QElectroTech.").arg(name);
	} else {
		const QString since = QLocale::system().toString(holder.since.toLocalTime(), QLocale::ShortFormat);
		text = tr("%1 is open by %2 on %3 since %4").arg(name, holder.user, holder.host, since);
		const qint64 minutes = holder.heartbeat.isValid()
				? holder.heartbeat.secsTo(QDateTime::currentDateTimeUtc()) / 60
				: -1;
		if (minutes >= 0) {
			text += minutes < 1
					? tr(" (active just now).")
					: tr(" (active %n minute(s) ago).", nullptr, static_cast<int>(minutes));
		} else {
			text += QLatin1Char('.');
		}
	}

	QMessageBox box(QMessageBox::Warning, tr("Project in use", "message box title"), text, QMessageBox::NoButton, this);
	box.setInformativeText(tr("Open it read-only to look at it without changing it. "
							  "Open it anyway only if you know that session is not "
							  "using it any more: both of you could then save over each other."));
	QPushButton *read_only = box.addButton(tr("Open read-only"), QMessageBox::AcceptRole);
	QPushButton *anyway = box.addButton(tr("Open anyway"), QMessageBox::DestructiveRole);
	box.addButton(QMessageBox::Cancel);
	box.setDefaultButton(read_only);
	box.setEscapeButton(box.button(QMessageBox::Cancel));
	box.exec();
	if (box.clickedButton() == read_only) return LockChoice::ReadOnly;
	if (box.clickedButton() == anyway) return LockChoice::OpenAnyway;
	return LockChoice::Cancel;
}

/**
	@brief QETDiagramEditor::offerToRecover
	@p filepath could not be read (@p reason): say why, and offer its newest
	previous version (PreviousVersions) and, for a .qetz, what can be read
	of it (QetContainer::recover()). Either opens as a new project,
	"<name> (recovered)"; @p filepath is never moved or written.
	@return true if a project was opened
*/
bool QETDiagramEditor::offerToRecover(const QString &filepath, const QString &reason)
{
	const QFileInfo info(filepath);
	QFile file(filepath);
	const bool zip = file.open(QIODevice::ReadOnly) && QetContainer::isZip(file.peek(4));
	file.close();
	const QStringList versions = PreviousVersions::kept(filepath);

	QMessageBox box(QMessageBox::Warning, tr("Cannot open %1").arg(info.fileName()),
					reason.isEmpty()
					? tr("The file %1 cannot be read as a QElectroTech project.").arg(info.fileName())
					: tr("The project file is damaged:\n%1").arg(reason),
					QMessageBox::Cancel, this);
	QAbstractButton *previous = nullptr, *recover = nullptr;
	if (!versions.isEmpty()) {
		const QDateTime saved = QFileInfo(versions.first()).lastModified();
		previous = box.addButton(tr("Open the version saved %1")
								 .arg(QLocale().toString(saved, QLocale::ShortFormat)),
								 QMessageBox::AcceptRole);
	}
	if (zip)
		recover = box.addButton(tr("Recover what can be read"), QMessageBox::AcceptRole);
	if (previous || recover)
		box.setInformativeText(tr("Either opens as a new project, \"%1\"; %2 is left as it is.")
							   .arg(recoveredPath(filepath, info.suffix()).section(QLatin1Char('/'), -1),
									info.fileName()));
	box.exec();

	if (previous && box.clickedButton() == previous)
		return openAsRecovered(versions.first(), filepath);
	if (recover && box.clickedButton() == recover) {
		file.open(QIODevice::ReadOnly);
		QDomDocument document;
		QStringList lost;
		QString error;
		if (!QetContainer::recover(file.readAll(), &document, &lost, &error)) {
			QET::QetMessageBox::warning(this, tr("Cannot open %1").arg(info.fileName()),
										tr("Nothing can be recovered from it:\n%1").arg(error));
			return false;
		}
			//Opened from a .qetz written of it, as the project it replaces
		QTemporaryDir dir;
		const QString read = dir.filePath(info.completeBaseName() + QStringLiteral(".qetz"));
		const QList<QetZip::Entry> parts = QetContainer::split(document, QString(), &error);
		if (!dir.isValid() || parts.isEmpty() || !QetZip::write(read, parts, &error)
				|| !openAsRecovered(read, filepath)) {
			if (!error.isEmpty())
				QET::QetMessageBox::warning(this, tr("Cannot open %1").arg(info.fileName()), error);
			return false;
		}
		if (!lost.isEmpty()) {
			QMessageBox done(QMessageBox::Information, tr("Project recovered"),
							 tr("What could be read of %1 is open as a new project. "
								"Some parts could not be read and were left out: see the details.")
							 .arg(info.fileName()),
							 QMessageBox::Ok, this);
			done.setDetailedText(lost.join(QLatin1Char('\n')));
			done.exec();
		}
		return true;
	}
	return false;
}

/**
	@brief QETDiagramEditor::askOutsideEdit
	@p filepath, a .qetdb, holds content that is not what QElectroTech saved,
	though SQLite's and QElectroTech's other checks pass (@p repair): ask
	whether to open it with that content, or, when it carries repair data,
	another program changed it and @p can_go_back, go back to the saved
	state. Neither writes the file (QETDB-S4C-PLAN.md P5).
	@return the choice; OutsideEdit::Refuse if the user cancelled
*/
QetDbFile::OutsideEdit QETDiagramEditor::askOutsideEdit(const QString &filepath, const QetDbFile::Repair &repair,
													   bool can_go_back)
{
	const QString name = QFileInfo(filepath).fileName();
	QMessageBox box(QMessageBox::Question, tr("%1 was changed").arg(name),
					repair.edited
					? tr("Another program changed %1 since QElectroTech saved it.").arg(name)
					: tr("The content of %1 is not what QElectroTech saved: another program changed it, "
						 "or it is damaged.").arg(name),
					QMessageBox::Cancel, this);
	QAbstractButton *back = nullptr;
	if (repair.parity && repair.edited && can_go_back)
		back = box.addButton(tr("Go back to the saved state"), QMessageBox::AcceptRole);
	QAbstractButton *keep = box.addButton(tr("Open it with its changes"), QMessageBox::AcceptRole);
	box.setInformativeText(back
						   ? tr("Going back rebuilds the project as QElectroTech saved it, from the repair "
								"data the file keeps. The file is written only when you save.")
						   : tr("The file is written only when you save."));
	box.exec();
	if (back && box.clickedButton() == back) return QetDbFile::OutsideEdit::BackToSave;
	if (box.clickedButton() == keep) return QetDbFile::OutsideEdit::KeepChanges;
	return QetDbFile::OutsideEdit::Refuse;
}

/**
	@brief QETDiagramEditor::tellRepair
	@p project was just opened from a .qetdb that was damaged and repaired,
	or brought back to its saved state, or opened with content that is not
	what was saved: it is marked changed, so that saving writes a sound file,
	and the user is told what happened. Nothing for a file opened as saved.
	@p project null: nothing (an open that is not interactive)
*/
void QETDiagramEditor::tellRepair(QETProject *project)
{
	if (!project) return;
	const QetDbFile::Repair repaired = project->qetdbRepair();
	if (!repaired.repaired() && !repaired.kept_changes) return;
	project->setModified(true);
	const QString name = QFileInfo(project->filePath()).fileName();
	if (repaired.kept_changes) {
		statusBar()->showMessage(tr("%1 is open with the changes another program made to it.").arg(name), 30000);
		return;
	}
	QString text;
	if (repaired.back_to_save)
		text = tr("The changes another program made to %1 were undone: it is open as QElectroTech saved it.").arg(name);
	else if (repaired.bad_pages)
		text = tr("%1 was damaged: QElectroTech repaired %n page(s) of it from the repair data the file keeps.",
				  nullptr, repaired.bad_pages).arg(name);
	else if (repaired.header)
		text = tr("%1 was damaged: QElectroTech repaired its header.").arg(name);
	else
		text = tr("The repair data %1 keeps was damaged; the project itself was not.").arg(name);
	QET::QetMessageBox::information(this, tr("Project repaired"),
									text + QLatin1Char(' ') + tr("Save the project to keep it so."));
}

/**
	@brief QETDiagramEditor::recoveredPath
	@return where a project recovered from @p filepath is saved: beside it,
	"<name> (recovered).<suffix>", numbered if that is taken
*/
QString QETDiagramEditor::recoveredPath(const QString &filepath, const QString &suffix)
{
	const QFileInfo info(filepath);
	QString path = info.absoluteDir().filePath(tr("%1 (recovered)").arg(info.completeBaseName())
											   + QLatin1Char('.') + suffix);
	for (int n = 2 ; QFileInfo::exists(path) ; ++n)
		path = info.absoluteDir().filePath(tr("%1 (recovered %2)").arg(info.completeBaseName()).arg(n)
										   + QLatin1Char('.') + suffix);
	return path;
}

/**
	@brief QETDiagramEditor::openAsRecovered
	Open @p source as a new project saved beside @p original, of its type
	(recoveredPath()), not saved yet.
	@return true if it opened
*/
bool QETDiagramEditor::openAsRecovered(const QString &source, const QString &original)
{
	QETProject *project = new QETProject(source);
	if (project->state() != QETProject::Ok) {
		QET::QetMessageBox::warning(this, tr("Cannot open %1").arg(QFileInfo(source).fileName()),
									project->openError());
		delete project;
		return false;
	}
	project->setFilePath(recoveredPath(original, QFileInfo(original).suffix()));
	project->setModified(true);
	addProject(project);
	return true;
}

/**
	Ouvre un projet depuis un fichier et l'ajoute a cet editeur
	@param filepath Chemin du projet a ouvrir
	@param interactive true pour afficher des messages a l'utilisateur, false sinon
	@return true si l'ouverture a reussi, false sinon
*/
bool QETDiagramEditor::openAndAddProject(
		const QString &filepath,
		bool interactive)
{
	if (filepath.isEmpty()) return(false);

	QFileInfo filepath_info(filepath);

	//Check if project is not open in another editor
	if (QETDiagramEditor *diagram_editor = QETApp::diagramEditorForFile(filepath))
	{
		if (diagram_editor == this)
		{
			if (ProjectView *project_view = viewForFile(filepath))
			{
				activateWidget(project_view);
				show();
				activateWindow();
			}
			return(false);
		}
		else
		{
				//Ask to the other editor to display the file
			return(diagram_editor -> openAndAddProject(filepath));
		}
	}

	// check the file exists
	if (!filepath_info.exists())
	{
		if (interactive)
		{
			QET::QetMessageBox::critical(
				this,
				tr("Unable to open file", "message box title"),
				QString(
					tr("It appears the %1 file which you are trying to open does "
					"not exist or does not exist anymore.")
				).arg(filepath)
			);
		}
		return(false);
	}

	//Check if file readable
	if (!filepath_info.isReadable())
	{
		if (interactive) {
			QET::QetMessageBox::critical(
				this,
				tr("Unable to open file", "message box title"),
				tr("The file you try to open does not seem readable and can "
				"not be opened. Please check the file permissions.")
			);
		}
		return(false);
	}

	//Check if file is read only
	if (!filepath_info.isWritable())
	{
		if (interactive) {
			QET::QetMessageBox::warning(
				this,
				tr("Opening the file read-only", "message box title"),
				tr("The project you try to open does not seem writable. It "
				"will be opened read-only.")
			);
		}
	}

		//Is someone else working on this file? Taken before the project is
		//read, so a cancel costs nothing. Never blocks opening: a folder
		//the lock cannot be made in, or the setting off, opens as before.
	std::unique_ptr<ProjectLock> lock;
	bool opened_read_only_by_lock = false;
	if (ProjectLock::mayTake() && filepath_info.isWritable())
	{
		lock = std::make_unique<ProjectLock>();
		if (lock->acquire(filepath) == ProjectLock::Result::Held)
		{
			const ProjectLock::Holder holder = lock->blockingHolder();
			bool take_over = false;
			if (interactive) {
				switch (askAboutLock(filepath, holder)) {
				case LockChoice::Cancel:
					return(false);
				case LockChoice::OpenAnyway:
					take_over = true;
					break;
				case LockChoice::ReadOnly:
					break;
				}
			}
				//Not interactive (an assistant opening it): read-only, which
				//is the safe answer to a question nobody is there to ask
			if (take_over && lock->acquire(filepath, true) == ProjectLock::Result::Acquired) {
				// ours now
			} else if (!take_over) {
				lock.reset();
				opened_read_only_by_lock = true;
			}
		}
	}

	//Create the project
		//A project opened while another is read (its progress dialog lets
		//events through) shares that one's dialog and leaves it up:
		//closing it crashed the other reading (#1978)
	const bool own_waiting = !DialogWaiting::hasInstance();
	DialogWaiting::instance(this);

		//Per-project window for the font counters reported below; the folios
		//(and with them the stored font descriptions) are built between here
		//and the end of addProject(). RAII, because DialogWaiting pumps the
		//event loop during the load: a nested openAndAddProject() gets its
		//own window and this one resumes unharmed.
	QETUtils::FontRestorationScope font_scope;

	QETProject *project = new QETProject(filepath);
		//A .qetdb whose content is not what was saved, though every other
		//check passes (another program changed it): the user goes back to
		//the saved state or opens it with its changes, rather than being
		//locked out of it (QETDB-S4C-PLAN.md P5). Cancel: the choices of a
		//damaged file follow
	for (bool can_go_back = true ; interactive && project->state() == QETProject::XmlParsingFailed
			 && project->qetdbRepair().content_differs ; ) {
		const QetDbFile::OutsideEdit outside = askOutsideEdit(filepath, project->qetdbRepair(), can_go_back);
		if (outside == QetDbFile::OutsideEdit::Refuse) break;
		delete project;
		project = new QETProject(filepath, outside);
		if (outside == QetDbFile::OutsideEdit::BackToSave && project->state() != QETProject::Ok) {
			QET::QetMessageBox::warning(this, tr("Cannot go back to the saved state"),
										tr("The other program rewrote too much of %1 for its repair data "
										   "to rebuild the state QElectroTech saved.")
										.arg(QFileInfo(filepath).fileName()));
			can_go_back = false;
		}
	}
	if (project -> state() != QETProject::Ok)
	{
			//A damaged project: its previous version or what can be read
			//of it, as a new project; the file itself is left as it is
		if (interactive && project->state() == QETProject::XmlParsingFailed
				&& offerToRecover(filepath, project->openError()))
		{
			delete project;
			if (own_waiting) DialogWaiting::dropInstance();
			return(true);
		}
		if (interactive && project -> state() != QETProject::FileOpenDiscard
				&& project -> state() != QETProject::XmlParsingFailed)
		{
			QET::QetMessageBox::warning(
				this,
				tr("Unable to open project", "message box title"),
				QString(
					tr(
						"The file %1 does not appear to be a QElectroTech "
						"project file. Thus it cannot be opened.",
						"message box content"
					)
				).arg(filepath)
			);
		}
		delete project;
		if (own_waiting) DialogWaiting::dropInstance();
		return(false);
	}

	if (opened_read_only_by_lock) project->setOpenedReadOnlyByLock(true);
	if (lock && lock->isHeld()) {
		connect(lock.get(), &ProjectLock::lockTaken, this, [this, project](const ProjectLock::Holder &by) {
			statusBar()->showMessage(
				tr("%1 on %2 has taken over %3. Save your changes with Save As to keep them.")
					.arg(by.user, by.host, QFileInfo(project->filePath()).fileName()),
				30000);
		});
		project->setLock(std::move(lock));
	}

	QETApp::projectsRecentFiles() -> fileWasOpened(filepath);
	addProject(project);
	if (own_waiting) DialogWaiting::dropInstance();
	tellRepair(interactive ? project : nullptr);
	if (!interactive) {
		const QetDbFile::Repair repaired = project->qetdbRepair();
		if (repaired.repaired() || repaired.kept_changes) project->setModified(true);
	}

	if (interactive && project->isFromLaterVersion()) {
		QET::QetMessageBox::warning(
			this,
			tr("Opening the file read-only", "message box title"),
			tr("This project was saved by a later version of QElectroTech. "
			   "It is opened read-only, so that saving it cannot lose what "
			   "this version does not know. Use Save As to keep a copy "
			   "in this version's format."));
	}

		//Report font descriptions which could not be read as-is (written by
		//an incompatible Qt version or corrupted), so the user learns about
		//it from somewhere else than the console. See issue #553.
	const int salvaged_fonts = font_scope.salvaged();
	const int unreadable_fonts = font_scope.unreadable();
	if (salvaged_fonts || unreadable_fonts)
	{
		qInfo().nospace() << "Project font descriptions: "
				  << salvaged_fonts << " salvaged from a foreign format, "
				  << unreadable_fonts << " unreadable (default font applies)";
	}
	if (interactive && (salvaged_fonts || unreadable_fonts))
	{
		QStringList details;
		if (salvaged_fonts) {
			details << tr("%n font descriptions written in a foreign or "
					  "corrupted format have been restored. They will be "
					  "rewritten in a stable format the next time the "
					  "project is saved.",
					  "message box content",
					  salvaged_fonts);
		}
		if (unreadable_fonts) {
			details << tr("%n font descriptions could not be read; the "
					  "default font will be used for these texts.",
					  "message box content",
					  unreadable_fonts);
		}
		QET::QetMessageBox::information(
			this,
			tr("Project fonts", "message box title"),
			details.join("\n\n")
		);
	}

		//Report the elements and wires left out of the load: an element
		//whose definition is missing, a wire whose terminal was not found.
		//They are kept in the file as they were (F127, F128), but are not
		//shown.
	QStringList lost_elements, lost_wires;
	for (Diagram *diagram : project->folios()) {
		if (!diagram->isLoaded()) continue;
		for (const QString &element : diagram->symbolsNotLoaded())
			lost_elements << tr("Sheet %1: %2").arg(diagram->folioIndex() + 1).arg(element);
	}
	for (Diagram *diagram : project->foliosWithWiresNotReconnected()) {
		for (const QString &wire : diagram->wiresNotReconnected()) {
			lost_wires << tr("Sheet %1: %2").arg(diagram->folioIndex() + 1).arg(wire);
		}
	}
	if (interactive && !lost_elements.isEmpty())
	{
		QMessageBox box(QMessageBox::Warning,
						tr("Elements not loaded", "message box title"),
						tr("%n elements could not be loaded: their definition is "
						   "missing from the project and from the collections.\n"
						   "\n"
						   "They are not shown, but they are kept in the file as they "
						   "are, with their conductors, and come back once their "
						   "definition is available again.",
						   "message box content",
						   lost_elements.size()),
						QMessageBox::Ok,
						this);
		box.setDetailedText(lost_elements.join(QLatin1Char('\n')));
		box.exec();
	}
	if (interactive && !lost_wires.isEmpty())
	{
		QMessageBox box(QMessageBox::Warning,
						tr("Conductors not loaded", "message box title"),
						tr("%n conductors could not be joined to their terminals and "
						   "were not loaded. The element's definition is missing, or "
						   "was replaced by another one with different terminals.\n"
						   "\n"
						   "They are not shown, but they are kept in the file as they "
						   "are, and join their terminals again once the definition "
						   "has them where they were.",
						   "message box content",
						   lost_wires.size()),
						QMessageBox::Ok,
						this);
		box.setDetailedText(lost_wires.join(QLatin1Char('\n')));
		box.exec();
	}

		//Not when nobody is there to answer: an assistant opening a
		//project in live mode would wait on a window it cannot see
		//Nor in the browser: QElectroTech may only write the file picked,
		//not another one beside it, and the file picked stays where it is
	BackupDialog backup_dialog(this);
	if (interactive && !BrowserFile::isBrowserPath(filepath)
		&& backup_dialog.exec() == QDialog::Accepted)
	{
		QString backup_path = filepath_info.absolutePath() + QDir::separator() +
			QDateTime::currentDateTime().toString("yyyy-MM-dd-hh-mm") + "_" +
			filepath_info.fileName();
		QFile::copy(filepath, backup_path);
	}

	return true;
}

/**
	Ajoute un projetmoveDiagramUp(
	@param project projet a ajouter
	@param update_panel Whether the elements panel should be warned this
	project has been added. Defaults to true.
*/
bool QETDiagramEditor::addProject(QETProject *project, bool update_panel)
{
	// enregistre le projet
	QETApp::registerProject(project);

	// cree un ProjectView pour visualiser le projet
	ProjectView *project_view = new ProjectView(project);
	addProjectView(project_view);

	undo_group.addStack(project -> undoStack());

	connect(project, &QETProject::projectModified, this, [this](QETProject *modified_project, bool) {
		if (modified_project == currentProject()) {
			updateWindowModifiedState();
		}
	});

	m_element_collection_widget->addProject(project);

	// met a jour le panel d'elements
	if (update_panel) {
		pa -> elementsPanel().projectWasOpened(project);
		if (currentDiagramView() != nullptr)
		m_autonumbering_dock->setProject(project, project_view);
		if (m_device_navigator_dock && m_device_navigator_dock->isVisible()) {
			m_device_navigator_dock->setProject(project);
		}
		if (m_check_panel_dock && m_check_panel_dock->isVisible()) {
			m_check_panel_dock->setProject(project);
		}
	}

	return(true);
}

/**
	@return la liste des projets ouverts dans cette fenetre
*/
QList<ProjectView *> QETDiagramEditor::openedProjects() const
{
	QList<ProjectView *> result;
	QList<QMdiSubWindow *> window_list(m_workspace.subWindowList());
	foreach(QMdiSubWindow *window, window_list) {
		if (ProjectView *project_view = qobject_cast<ProjectView *>(window -> widget())) {
			result << project_view;
		}
	}
	return(result);
}

/**
	@return Le projet actuellement edite (= qui a le focus dans l'interface
	MDI) ou 0 s'il n'y en a pas
*/
ProjectView *QETDiagramEditor::currentProjectView() const
{
	QMdiSubWindow *current_window = m_workspace.activeSubWindow();
	if (!current_window) return(nullptr);

	QWidget *current_widget = current_window -> widget();
	if (!current_widget) return(nullptr);

	if (ProjectView *project_view = qobject_cast<ProjectView *>(current_widget)) {
		return(project_view);
	}
	return(nullptr);
}

/**
	@brief QETDiagramEditor::templateSaved
	List a template saved from a folio in this editor's templates tab.
	@param location : the saved .qetmak file
*/
void QETDiagramEditor::templateSaved(const ElementsLocation &location)
{
	if (m_element_collection_widget)
		m_element_collection_widget->addTemplate(location);
}

/**
	@brief QETDiagramEditor::currentProject
	@return the current edited project.
	This function can return nullptr.
*/
QETProject *QETDiagramEditor::currentProject() const
{
	ProjectView *view = currentProjectView();
	if (view) {
		return view->project();
	}
	else {
		return nullptr;
	}
}

/**
	@return Le schema actuellement edite (= l'onglet ouvert dans le projet
	courant) ou 0 s'il n'y en a pas
*/
DiagramView *QETDiagramEditor::currentDiagramView() const
{
	if (ProjectView *project_view = currentProjectView()) {
		return(project_view -> currentDiagram());
	}
	return(nullptr);
}

/**
	@return the selected element in the current diagram view, or 0 if:
	  * no diagram is being viewed in this editor.
	  * no element is selected
	  * more than one element is selected
*/
Element *QETDiagramEditor::currentElement() const
{
	DiagramView *dv = currentDiagramView();
	if (!dv)
		return(nullptr);

	QList<Element *> selected_elements = DiagramContent(dv->diagram()).m_elements;
	if (selected_elements.count() != 1)
		return(nullptr);

	return(selected_elements.first());
}

/**
	Cette methode permet de retrouver le projet contenant un schema donne.
	@param diagram_view Schema dont il faut retrouver
	@return la vue sur le projet contenant ce schema ou 0 s'il n'y en a pas
*/
ProjectView *QETDiagramEditor::findProject(DiagramView *diagram_view) const
{
	foreach(ProjectView *project_view, openedProjects()) {
		if (project_view -> diagram_views().contains(diagram_view)) {
			return(project_view);
		}
	}
	return(nullptr);
}

/**
	Cette methode permet de retrouver le projet contenant un schema donne.
	@param diagram Schema dont il faut retrouver
	@return la vue sur le projet contenant ce schema ou 0 s'il n'y en a pas
*/
ProjectView *QETDiagramEditor::findProject(Diagram *diagram) const
{
	foreach(ProjectView *project_view, openedProjects()) {
		foreach(DiagramView *diagram_view, project_view -> diagram_views()) {
			if (diagram_view -> diagram() == diagram) {
				return(project_view);
			}
		}
	}
	return(nullptr);
}

/**
	@param project Projet dont il faut trouver la vue
	@return la vue du projet passe en parametre
*/
ProjectView *QETDiagramEditor::findProject(QETProject *project) const
{
	foreach(ProjectView *opened_project, openedProjects()) {
		if (opened_project -> project() == project) {
			return(opened_project);
		}
	}
	return(nullptr);
}

/**
	@param filepath Chemin de fichier d'un projet
	@return le ProjectView correspondant au chemin passe en parametre, ou 0 si
	celui-ci n'a pas ete trouve
*/
ProjectView *QETDiagramEditor::findProject(const QString &filepath) const
{
	foreach(ProjectView *opened_project, openedProjects()) {
		if (QETProject *project = opened_project -> project()) {
			if (project -> filePath() == filepath) {
				return(opened_project);
			}
		}
	}
	return(nullptr);
}

/**
	@param widget Widget a rechercher dans la zone MDI
	@return La sous-fenetre accueillant le widget passe en parametre, ou 0 si
	celui-ci n'a pas ete trouve.
*/
QMdiSubWindow *QETDiagramEditor::subWindowForWidget(QWidget *widget) const
{
	foreach(QMdiSubWindow *sub_window, m_workspace.subWindowList()) {
		if (sub_window -> widget() == widget) {
			return(sub_window);
		}
	}
	return(nullptr);
}

/**
	@param widget Widget a activer
*/
void QETDiagramEditor::activateWidget(QWidget *widget) {
	QMdiSubWindow *sub_window = subWindowForWidget(widget);
	if (sub_window) {
		m_workspace.setActiveSubWindow(sub_window);
	}
}

void QETDiagramEditor::zoomGroupTriggered(QAction *action)
{
	QString value = action->data().toString();
	DiagramView *dv = currentDiagramView();

	if (!dv || value.isEmpty()) return;

	if (value == "zoom_in")
		dv->zoomBy(1);
	else if (value == "zoom_out")
		dv->zoomBy(-1);
	else if (value == "zoom_content")
		dv->zoomContent();
	else if (value == "zoom_fit")
		dv->zoomFit();
	else if (value == "zoom_reset")
		dv->zoomReset();
	else if (value == "center_on_cursor")
		dv->centerOnCursor();
}

/**
	@brief QETDiagramEditor::selectGroupTriggered
	This slot is called when selection need to change.
	@param action : Action that describes what to do.
*/
void QETDiagramEditor::selectGroupTriggered(QAction *action)
{
	if (!currentDiagramView() || !currentDiagramView()->diagram())
		return;

	auto value = action->data().toString();
	if (value.isEmpty())
		return;

	auto diagram = currentDiagramView()->diagram();

	if (value == "select_all")
		diagram->selectAll();
	else if (value == "deselect")
		diagram->deselectAll();
	else if (value == "invert_selection")
		diagram->invertSelection();
	else if (value == "select_all_conductors")
		diagram->selectAllConductors();
	else if (value == "select_all_text_fields")
		diagram->selectAllTextFields();
	else if (value == "select_same_symbols")
		diagram->selectSameSymbols();
}

/**
	@brief QETDiagramEditor::cableNumberingGate
	Decide whether the cable tool may start, asking about the numbering
	rule when the project numbers its cables by no rule at all.

	A project which does have one is asked nothing: the tool starts and
	that rule gives the numbers. A project which has none is asked once
	whether one should be defined now:

	- Oui opens the window where the rule is written, straight onto the
	  cable page of its automatic numbering; whatever he does in there,
	  the tool only starts if a rule really exists by the time that
	  window is closed.
	- Non says no, and says it for good: it is remembered in the program
	  settings so the question does not come up on the next start
	  either. Drawing goes on all the same, with W as the cable's name:
	  no number is worked out where none has been defined.
	- Annuler leaves everything as it was, the tool does not start, and
	  the question comes again the next time he picks the tool up.

	@param diagram the folio the cable would be drawn on
	@return true when the cable tool may start
*/
bool QETDiagramEditor::cableNumberingGate(Diagram *diagram)
{
	if (!diagram || !diagram->project()) return true;
	QETProject *project = diagram->project();
	if (project->hasCableAutoNum()) return true;

		//A read-only project is left alone without a question: there is
		//nowhere to define a rule in it, so asking whether he wants to
		//would be a way to nowhere. Its cables are drawn called W, the
		//same as any project without a rule.
	if (project->isReadOnly()) return true;

		//Whether he has once answered no in THIS project. The answer is
		//kept with the project rather than in the program settings, so
		//one project being answered with no does not stop every other
		//project from being asked.
	if (!project->cableAskNumbering()) {
		return true;
	}

	QMessageBox box(QMessageBox::Question,
					tr("Automatic numbering", "window title"),
					tr("No automatic cable numbering is defined.",
					   "shown when a project has no cable numbering rule"),
					QMessageBox::NoButton,
					this);
	box.setInformativeText(tr(
		"Do you want to define one now?\n\n"
		"You can also number the cables automatically later: the rule "
		"is set at any time in the project properties, on the "
		"\"Auto Numbering\" page.",
		"ask whether a cable numbering rule should be defined now"));
	QPushButton *define_button = box.addButton(tr("Yes", "yes"), QMessageBox::YesRole);
	QPushButton *later_button  = box.addButton(tr("No", "no"),  QMessageBox::NoRole);
	box.addButton(tr("Cancel", "cancel"), QMessageBox::RejectRole);
	box.setDefaultButton(later_button);
	box.exec();

	if (box.clickedButton() == later_button) {
			//With this project only: he has answered once here and
			//should not be asked again every time he picks the tool
			//up in this project -- another project is free to ask.
		project->setCableAskNumbering(false);
		project->setModified(true);
		return true;
	}
	if (box.clickedButton() != define_button) {
		return false;
	}

		//Oui: the window itself, opened where the rule is written. It
		//has to really be there by the time that window is closed --
		//a Cancel in it must not leave the tool running all the same.
	ProjectPropertiesDialog dialog(diagram->project(), this);
	dialog.setCurrentPage(ProjectPropertiesDialog::Autonum);
	dialog.changeToCable();
	dialog.exec();

	return diagram->project()->hasCableAutoNum();
}

/**
	@brief QETDiagramEditor::addItemGroupTriggered
	This slot is called when an item must be added to the current diagram,
	this slot use the DVEventInterface to add item
	@param action : Action that describe the item to add.
*/
void QETDiagramEditor::addItemGroupTriggered(QAction *action)
{
	QString value = action->data().toString();

	if (Q_UNLIKELY (!currentDiagramView() || !currentDiagramView()->diagram() || value.isEmpty())) return;

	Diagram *d = currentDiagramView()->diagram();

	// This action group allows deselecting the currently-active tool by
	// clicking its own icon again, not just switching between tools --
	// that click still fires this slot (QActionGroup::triggered fires on
	// every click in the group, checked-state-changing or not), so
	// without this check it would unconditionally construct *another*
	// instance of the same tool and reactivate it, leaving the tool
	// fully active in the canvas while its own toolbar button shows
	// unchecked -- exactly backwards from what the click was for.
	// Scoped to checkable actions specifically: image/pdf/terminal_strip
	// are one-shot actions (pick a file, open a dialog) with no
	// persistent "active tool" state at all, and aren't even checkable
	// -- isChecked() on them is always false, so without this guard
	// they'd hit the branch above on every single click and never
	// reach their own handling below.
	if (action->isCheckable() && !action->isChecked())
	{
		d->clearEventInterface();
		return;
	}

	setLastCommand(action);

	DiagramEventInterface *diagram_event = nullptr;

	if (value == "line")
		diagram_event = new DiagramEventAddShape (d, QetShapeItem::Line);
	else if (value == "rectangle")
		diagram_event = new DiagramEventAddShape (d, QetShapeItem::Rectangle);
	else if (value == "ellipse")
		diagram_event = new DiagramEventAddShape (d, QetShapeItem::Ellipse);
	else if (value == "arc")
		diagram_event = new DiagramEventAddShape (d, QetShapeItem::Ellipse, true);
	else if (value == "structure_box")
		diagram_event = new DiagramEventAddStructureBox (d);
	else if (value == "polyline")
		diagram_event = new DiagramEventAddShape (d, QetShapeItem::Polygon);
	else if (value == "path")
	{
		diagram_event = new DiagramEventAddPath (d);
	}
	else if (value == "dimension_linear")
	{
		diagram_event = new DiagramEventAddDimension (d, DimensionItem::Linear);
	}
	else if (value == "dimension_chain")
	{
		diagram_event = new DiagramEventAddDimension (d, DimensionItem::Chain);
	}
	else if (value == QLatin1String("cable"))
	{
			//The rule the number comes from -- or the word about there
			//being no rule yet -- comes before anything is drawn.
		if (!cableNumberingGate(d))
		{
				//Nothing is drawn, so the button must not go on looking
				//like a tool which is running, and whichever tool was
				//active before this click must not keep going with its
				//own button unchecked either.
			action->setChecked(false);
			d->clearEventInterface();
			return;
		}
		diagram_event = new DiagramEventAddCable(d);
	}
	else if (value == QLatin1String("bridge"))
	{
		diagram_event = new DiagramEventAddBridge(d);
	}
	else if (value == QLatin1String("shield"))
	{
		diagram_event = new DiagramEventAddShield(d);
	}
	else if (value == "fillet")
		diagram_event = new DiagramEventFillet (d);
	else if (value == "image")
	{
		DiagramEventAddImage *deai = new DiagramEventAddImage(d);
		if (deai->isNull())
		{
			delete deai;
			return;
		}
		else
			diagram_event = deai;
	}
#ifdef QET_HAS_QTPDF
	else if (value == "pdf")
	{
		DiagramEventAddPdf *deap = new DiagramEventAddPdf(d);
		if (deap->isNull())
		{
			delete deap;
			return;
		}
		else
			diagram_event = deap;
	}
#endif
	else if (value == "text")
	{
		diagram_event = new DiagramEventAddText(d);
	}
	else if (value == QLatin1String("generic_device"))
	{
		currentDiagramView()->addGenericDevice();
	}
	else if (value == QLatin1String("terminal_strip"))
	{
		const auto diagram_view{currentDiagramView()};
		if (diagram_view)
		{
			AddTerminalStripItemDialog::openDialog(diagram_view->diagram(), this);
		}
	}

	if (diagram_event)
	{
		d->setEventInterface(diagram_event);
		connect(diagram_event, &DiagramEventInterface::destroyed, [action]() {action->setChecked(false);});
		// Defensive: on this style/theme, the toolbar button bound to an
		// exclusive-group action doesn't reliably repaint its checked
		// appearance after the group briefly had *no* action checked at
		// all (the gap between unchecking one tool and checking one
		// again, even the same one) -- confirmed by tracing a real
		// recording frame by frame: the status bar correctly showed this
		// tool's "before first click" hint (which can only appear from
		// inside a freshly-constructed tool's own constructor, so the
		// action's checked state and the tool's activation were both
		// genuinely correct) while the button itself stayed visually
		// unchecked for a sustained period. Forcing an explicit repaint
		// here makes the button's appearance match its actual state
		// regardless of whether Qt's own change notification fired
		// correctly.
		
		if (DiagramView *dv = currentDiagramView())
			dv->setFocus();  // so the view (and the active tool) actually receives Escape etc

		if (QWidget *button = m_add_item_tool_bar->widgetForAction(action))
			button->update();
	}
}

/**
	@brief QETDiagramEditor::selectionGroupTriggered
	This slot is called when an action should be made on the current selection
	@param action : Action that describe the action to do.
*/
void QETDiagramEditor::selectionGroupTriggered(QAction *action)
{
	QString value = action->data().toString();
	DiagramView *dv = currentDiagramView();
	Diagram *diagram = dv->diagram();
	DiagramContent dc(diagram);

	if (!dv || value.isEmpty()) return;

        if (value == "delete_selection")
        {
				//A terminal held back by a bridge goes when the reader
				//says so: the message is the one it always was, with
				//the question added, and the bridges lose the terminal
				//(DeleteQGraphicsItemCommand). A terminal held back by
				//a level of a multi-level one asks as well -- and the
				//reader may take the whole terminal with its other
				//levels, which may stand on other folios
            bool delete_ = !DeleteQGraphicsItemCommand::hasNonDeletableTerminal(dc);
            bool whole_ = false;
            if (!delete_ && DeleteQGraphicsItemCommand::hasMultiLevelTerminal(dc)) {
                QMessageBox box(QMessageBox::Question,
                                tr("Unable to delete the terminal"),
                                tr("The deletion cannot be performed because the selection contains one or more terminals "
                                   "that are bridged and/or belong to a multi-level terminal.\n"
                                   "Unbridge and/or remove the levels from the affected terminals so that they can be "
                                   "deleted") + QStringLiteral("\n\n") + tr("Delete them?"),
                                QMessageBox::Cancel, this);
                auto *only_ = box.addButton(tr("Delete only the selected terminals"),
                                            QMessageBox::AcceptRole);
                auto *all_ = box.addButton(tr("Delete the whole multi-level terminals"),
                                           QMessageBox::YesRole);
                box.setDefaultButton(QMessageBox::Cancel);
                box.exec();
                if (box.clickedButton() == only_) {
                    delete_ = true;
                } else if (box.clickedButton() == all_) {
                    delete_ = true;
                    whole_ = true;
                }
            } else if (!delete_) {
                delete_ = QET::QetMessageBox::question(
                              this,
                              tr("Unable to delete the terminal"),
                              tr("The deletion cannot be performed because the selection contains one or more terminals "
								 "that are bridged and/or belong to a multi-level terminal.\n"
								 "Unbridge and/or remove the levels from the affected terminals so that they can be "
								 "deleted") + QStringLiteral("\n\n") + tr("Delete the selection anyway?"),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) == QMessageBox::Yes;
            }
            if (delete_) {
				//The other levels of the multi-level terminals: their
				//symbols go with them, wherever they stand. On this
				//folio they join the selection, on the other folios
				//they need a delete command of their own
				QHash<Diagram *, QList<Element *>> others_;
				if (whole_) {
					for (const auto &terminal : dc.m_terminal_elements) {
						if (terminal.isNull() || !terminal->parentTerminalStrip()
							|| !terminal->realTerminal()) {
							continue;
						}
						const auto physical_ = terminal->realTerminal()->physicalTerminal();
						if (!physical_ || physical_->realTerminalCount() < 2) {
							continue;
						}
							//Every drawing of every level, the ones joined to
							//it on other folios too (issue #2136)
						auto drawings_ = physical_->realTerminals();
						for (const auto &joined_
								: physical_->joinedDrawings()) {
							drawings_.append(joined_.drawing);
						}
						for (const auto &level_ : std::as_const(drawings_)) {
							Element *symbol_ = level_ ? level_->element() : nullptr;
							if (!symbol_ || dc.m_elements.contains(symbol_)) {
								continue;
							}
							others_[symbol_->diagram()] << symbol_;
						}
					}
					const auto here_ = others_.take(diagram);
					for (Element *symbol_ : here_) {
						symbol_->setSelected(true);
					}
					if (!here_.isEmpty()) {
						dc += DiagramContent(diagram, true);
					}
					if (!others_.isEmpty()) {
						diagram->undoStack().beginMacro(tr("Delete the terminals"));
					}
				}
					//A cable line is not held by DiagramContent: it is
					//removed by its own command, which also lets the cable
					//it belongs to go when no line of it is left anywhere.
					//A bridge line the same way -- and one takes the whole
					//bridge with it, every line of it.
				QList<CablePart *> cable_parts;
				QList<BridgePart *> bridge_parts;
				for (QGraphicsItem *item : diagram->selectedItems()) {
					if (auto *part = qgraphicsitem_cast<CablePart *>(item)) {
						cable_parts << part;
					}
					if (auto *part = qgraphicsitem_cast<BridgePart *>(item)) {
						bridge_parts << part;
					}
				}
				const bool other_items = dc.hasDeletableItems();

                diagram->clearSelection();

				if (cable_parts.isEmpty() && bridge_parts.isEmpty() && AutoConnect::isOn(diagram)) {
						//The terminals the removed symbols stood between, or
						//were wired to, look for a new partner in the same step
					auto *undo = new QUndoCommand(QObject::tr("Delete"));
					auto *del = new DeleteQGraphicsItemCommand(diagram, dc, undo);
					undo->setText(del->text());
					const QList<Element *> elements = dc.m_elements;
					AutoConnect::update(diagram, {}, {}, undo,
										QSet<Element *>(elements.begin(), elements.end()));
					diagram->undoStack().push(undo);
				} else {
					QList<QUndoCommand *> steps;
					if (other_items || (cable_parts.isEmpty() && bridge_parts.isEmpty())) {
						steps << new DeleteQGraphicsItemCommand(diagram, dc);
					}
					if (!cable_parts.isEmpty()) {
						steps << new RemoveCableCommand(diagram, cable_parts);
					}
					if (!bridge_parts.isEmpty()) {
						steps << new RemoveBridgeCommand(bridge_parts);
					}

						//One single step, so a selection holding both a line
						//and ordinary drawings comes back whole.
					if (steps.size() == 1) {
						diagram->undoStack().push(steps.first());
					} else {
						diagram->undoStack().push(new BatchCommand(steps, tr("Delete")));
					}
				}
					//The other levels on the other folios: a delete
					//command each, in the same undo step as everything
					//else here
				if (whole_ && !others_.isEmpty()) {
					for (auto it = others_.constBegin() ; it != others_.constEnd() ; ++it) {
						for (Element *symbol_ : it.value()) {
							symbol_->setSelected(true);
						}
						DiagramContent other_(it.key(), true);
						it.key()->undoStack().push(new DeleteQGraphicsItemCommand(it.key(), other_));
					}
					diagram->undoStack().endMacro();
				}
                dv->adjustSceneRect();
            }
        }
	else if (value == "rotate_selection")
	{
			//A selection that is exactly one whole group turns as one piece,
			//as "Pivoter le groupe" does, rather than each member in place
			//(discussion #1070). Wires follow their symbols either way.
		QList<QGraphicsItem *> members;
		for (QGraphicsItem *item : diagram->selectedItems()) {
			if (item->type() != Conductor::Type) {
				members << item;
			}
		}
		const bool whole_group = !ItemGroups::soleWholeGroup(members).isNull();
		RotateSelectionCommand *c = new RotateSelectionCommand(diagram, 90, nullptr, whole_group);
		if(c->isValid())
			diagram->undoStack().push(c);
	}
	else if (value == "contact_display")
	{
		if (Element *master = selectedContactMaster(diagram))
		{
			ElementData::XRefDisplay start = master->elementData().m_xref_display;
			bool draws_nothing = false;
			if (!start.enabled)
			{
					//Start from what the project's setting shows now
				const XRefProperties xrp = CrossRefItem::propertiesFor(master);
				start.contacts = xrp.displayHas() == XRefProperties::Contacts;
				draws_nothing = xrp.displayHas() == XRefProperties::Nothing;
				start.position = xrp.snapTo() == XRefProperties::Label
						? ElementData::XRefDisplay::UnderLabel : ElementData::XRefDisplay::Footer;
				start.showUnlinked = xrp.showAllConfiguredSlaves();
			}
			const QRectF body = master->mapRectToScene(master->drawingRect());
			XRefDisplayDialog dialog(start, QPointF(body.left(), body.bottom() + 10) - master->scenePos(), this, draws_nothing);
			if (dialog.exec() == QDialog::Accepted)
			{
				ElementData data = master->elementData();
				data.m_xref_display = dialog.display();
				if (data != master->elementData())
				{
					auto *command = new ChangeElementDataCommand(master, data);
					command->setText(tr("Change relay contact display"));
					diagram->undoStack().push(command);
				}
			}
		}
	}
	else if (value == "mirror_horizontal" || value == "mirror_vertical")
	{
		auto *c = new MirrorSelectionCommand(
					diagram,
					value == "mirror_horizontal" ? Qt::Horizontal : Qt::Vertical);
		if (c->isValid())
			diagram->undoStack().push(c);
		else
			delete c;
	}
	else if (value == "rotate_group_selection")
	{
		RotateSelectionCommand *c = new RotateSelectionCommand(diagram, 90, nullptr, true);
		if(c->isValid())
			diagram->undoStack().push(c);
	}
	else if (value == "rotate_selected_text")
	{
			//Ask for the angle first, then build the command: the command
			//itself no longer opens a dialog. Guarding on the selection keeps
			//the previous behaviour of showing no dialog when there is
			//nothing to rotate.
		if (RotateTextsCommand::hasSelectedTexts(diagram))
		{
			qreal rotation = RotateTextsCommand::currentRotation(diagram);
			if (RotateTextsCommand::askRotation(rotation))
				diagram->undoStack().push(new RotateTextsCommand(diagram, rotation));
		}
	}
	else if (value == "find_selected_element" && currentElement())
		findElementInPanel(currentElement()->location());
	else if (value == "edit_selected_element")
		dv->editSelection();
	else if (value == "scale_group")
	{
		if (ScaleGroupCommand::canScale(diagram))
		{
			bool ok = false;
			const int percent = QInputDialog::getInt(
					this, tr("Scale the group"),
					tr("Size in percent of the current one:\n"
					   "pictures, shapes, free texts and symbols without "
					   "terminals take it,\nsymbols with terminals keep "
					   "their size and only move."),
					100, 10, 1000, 5, &ok);
			if (ok && percent != 100)
			{
				auto *command = new ScaleGroupCommand(
						diagram->selectedItems(), percent / 100.0, diagram);
				if (command->isValid())
					diagram->undoStack().push(command);
				else
					delete command;
			}
		}
	}
	else if (value == "symbol_to_picture")
	{
		if (SymbolToPictureCommand::canConvert(diagram))
		{
			auto *command = new SymbolToPictureCommand(
					SymbolToPictureCommand::convertible(diagram->selectedItems()),
					diagram);
			if (command->isValid())
				diagram->undoStack().push(command);
			else
				delete command;
		}
	}
	else if (value == "group_selection" || value == "ungroup_selection")
	{
		GroupItemsCommand *command = value == "group_selection"
				? GroupItemsCommand::group(diagram)
				: GroupItemsCommand::ungroup(diagram);
		if (command) {
			diagram->undoStack().push(command);
		}
	}
	else if (value == "group_selected_texts")
	{
		QList<DynamicElementTextItem *> deti_list = dc.m_element_texts.values();
		if(deti_list.size() <= 1)
			return;

		diagram->undoStack().push(new AddTextsGroupCommand(deti_list.first()->parentElement(), tr("Group"), deti_list));
	}
}

/**
	@brief QETDiagramEditor::alignGroupTriggered
	Run the align action @a action on the selection of the current diagram,
	and say in the status bar what it did, including when there was nothing
	to do or when locked items were left in place.
	@param action
*/
void QETDiagramEditor::alignGroupTriggered(QAction *action)
{
	DiagramView *dv = currentDiagramView();
	if (!dv)
		return;

	static const QHash<QString, AlignSelectionCommand::Mode> modes {
		{QStringLiteral("snap_selection_to_grid"), AlignSelectionCommand::SnapToGrid},
		{QStringLiteral("align_left"),    AlignSelectionCommand::AlignLeft},
		{QStringLiteral("align_hcenter"), AlignSelectionCommand::AlignHCenter},
		{QStringLiteral("align_right"),   AlignSelectionCommand::AlignRight},
		{QStringLiteral("align_top"),     AlignSelectionCommand::AlignTop},
		{QStringLiteral("align_vcenter"), AlignSelectionCommand::AlignVCenter},
		{QStringLiteral("align_bottom"),  AlignSelectionCommand::AlignBottom},
		{QStringLiteral("distribute_horizontally"), AlignSelectionCommand::DistributeHorizontally},
		{QStringLiteral("distribute_vertically"),   AlignSelectionCommand::DistributeVertically}
	};
	const QString id = action->data().toString();
	if (id == QLatin1String("straighten_branches") || id == QLatin1String("spread_branches")) {
		arrangeBranches(dv->diagram(), id == QLatin1String("spread_branches"));
		return;
	}
	if (id == QLatin1String("separate_wires")) {
		separateWires(dv->diagram());
		return;
	}
	if (!modes.contains(id))
		return;
	const AlignSelectionCommand::Mode mode = modes.value(id);

	Diagram *diagram = dv->diagram();
	auto *command = new AlignSelectionCommand(diagram, mode);
	const int locked = command->lockedCount();

	QString message;
	const bool distribute = mode == AlignSelectionCommand::DistributeHorizontally
				|| mode == AlignSelectionCommand::DistributeVertically;
	if (command->isValid())
	{
		message = mode == AlignSelectionCommand::SnapToGrid
				? tr("%n items put back on the grid", "", command->movedCount())
				: distribute ? (command->isUneven()
					? tr("%n items spaced evenly (the space did not divide evenly on the grid: some gaps are one step wider)", "", command->movedCount())
					: tr("%n items spaced evenly", "", command->movedCount()))
					     : tr("%n items aligned", "", command->movedCount());
		diagram->undoStack().push(command);
	}
	else
	{
		if (mode == AlignSelectionCommand::SnapToGrid)
			message = tr("The selection is already on the grid");
		else if (distribute && command->itemCount() < 3)
			message = tr("Select at least three unlocked elements, images, texts, shapes or groups");
		else if (distribute)
			message = tr("The selection is already evenly spaced, or the outer two are too close together");
		else if (command->itemCount() < 2)
			message = tr("Select at least two unlocked elements, images, texts, shapes or groups");
		else
			message = tr("The selection is already aligned, to the nearest grid step");
		delete command;
	}
	if (locked)
		message += QLatin1Char(' ') + tr("(%n locked objects left in place)", "", locked);

		//Queued, not shown at once: when the action comes from a menu or the
		//command search, closing it queues events that would clear a message
		//shown right now.
	QTimer::singleShot(0, this, [this, message]() {
		statusBar()->showMessage(message, 5000);
	});
}

/**
	@brief QETDiagramEditor::separateWires
	Take the overlapping wires of @a diagram apart, and say in the status
	bar how many moved and how many could not.
	@param diagram
*/
void QETDiagramEditor::separateWires(Diagram *diagram)
{
	const SeparateWires::Outcome outcome = SeparateWires::run(diagram);
	QString message;
	if (outcome.no_wires)
		message = tr("The selection has no wires: select wires or the symbols they end at, or nothing for the whole sheet");
	else if (outcome.moved)
		message = tr("%n wires moved to a lane of their own", "", outcome.moved);
	else if (!outcome.left)
		message = tr("No wires of different potentials run on top of each other");
	if (outcome.left) {
		if (!message.isEmpty())
			message += QLatin1Char(' ');
		message += tr("%n wires still run on top of another one: move a symbol or the wire by hand", "", outcome.left);
	}
		//Queued for the same reason as in alignGroupTriggered()
	QTimer::singleShot(0, this, [this, message]() {
		statusBar()->showMessage(message, 5000);
	});
}

/**
	@brief QETDiagramEditor::arrangeBranches
	Straighten the selected branches of @a diagram, or start the tool that
	spreads them evenly, and say in the status bar what there was to do.
	@param diagram
	@param spread : spread them instead of straightening
*/
void QETDiagramEditor::arrangeBranches(Diagram *diagram, bool spread)
{
	if (diagram->isReadOnly())
		return;
	const SelectionBranches branches(diagram);

	QString message;
	int left = 0;
	if (spread)
	{
		if (branches.count() >= 2) {
			diagram->setEventInterface(new DiagramEventSpreadBranches(diagram, branches));
			return;
		}
		message = tr("Select at least two branches, such as two fuses with what is wired below them");
	}
	else if (QUndoCommand *command = branches.straighten(&left))
	{
		message = command->text();
		diagram->undoStack().push(command);
	}
	else if (!left)
		message = tr("The wires of the selection that run down the sheet are already straight");
	if (left)
		message += (message.isEmpty() ? QString() : QStringLiteral(" "))
				+ tr("(%n left as they are: moving them would bend other wires or cover something)", "", left);
	if (branches.lockedCount())
		message += QLatin1Char(' ') + tr("(%n locked left in place)", "", branches.lockedCount());

		//Queued for the same reason as in alignGroupTriggered()
	QTimer::singleShot(0, this, [this, message]() {
		statusBar()->showMessage(message, 5000);
	});
}

void QETDiagramEditor::rowColumnGroupTriggered(QAction *action)
{
	QString value = action->data().toString();
	DiagramView *dv = currentDiagramView();

	if (!dv || value.isEmpty() || dv->diagram()->isReadOnly()) return;

	Diagram *d = dv->diagram();
	BorderProperties old_bp = d->border_and_titleblock.exportBorder();
	BorderProperties new_bp = d->border_and_titleblock.exportBorder();

	if (value == "add_column")
		new_bp.columns_count += 1;
	else if (value == "remove_column")
		new_bp.columns_count -= 1;
	else if (value == "add_row")
		new_bp.rows_count += 1;
	else if (value == "remove_row")
		new_bp.rows_count -= 1;

	d->undoStack().push(new ChangeBorderCommand(d, old_bp, new_bp));
}

/**
	@brief QETDiagramEditor::slot_updateActions
	Manage actions
*/
void QETDiagramEditor::slot_updateActions()
{
	DiagramView *dv = currentDiagramView();
	ProjectView *pv = currentProjectView();

	bool opened_project = pv;
	bool opened_diagram = dv;
	bool editable_project = (pv && !pv -> project() -> isReadOnly());
	updateZoomLabel();
	updateItemInfo();

	m_close_file->                  setEnabled(opened_project);
	m_save_file->                   setEnabled(opened_project);
	m_save_file_as->                setEnabled(opened_project);
	m_save_copy_for_older->         setEnabled(opened_project);
	m_rotate_texts->                setEnabled(editable_project);
	m_export_to_images->            setEnabled(opened_diagram);
	m_print->                       setEnabled(opened_diagram);
	m_export_to_pdf->               setEnabled(opened_diagram);
	m_edit_diagram_properties->     setEnabled(opened_diagram);
	m_zoom_actions_group.           setEnabled(opened_diagram);
	m_select_actions_group.         setEnabled(opened_diagram);
	m_add_item_actions_group.       setEnabled(editable_project);
	m_insert_last_element->         setEnabled(opened_diagram && editable_project
			&& (m_last_inserted_part || !m_last_inserted_element.isNull()));
	for (QAction *action : std::as_const(m_connection_actions))
		action->setEnabled(opened_diagram && editable_project);
	m_show_element_picker->         setEnabled(opened_diagram && editable_project);
	m_show_shortcut_bar->           setEnabled(opened_diagram && editable_project);
	m_repeat_last_command->         setEnabled(opened_diagram && editable_project
						   && m_last_command && m_last_command->isEnabled());
	m_row_column_actions_group.     setEnabled(editable_project);
	m_background_color_button->    setEnabled(opened_diagram);
	m_draw_grid->                   setEnabled(opened_diagram);
	m_draw_guides->                 setEnabled(opened_diagram);
	m_cell_rulers->                 setEnabled(opened_diagram);
	m_cell_lines->                  setEnabled(opened_diagram);
	m_revision_changes->            setEnabled(opened_diagram);

		//Project menu
	m_project_edit_properties     -> setEnabled(opened_project);
	m_find_duplicate_labels->setEnabled(opened_project);
	m_check_potentials->setEnabled(opened_project);
	m_check_project->setEnabled(opened_project);
	m_check_open_wire_ends->setEnabled(opened_project);
	m_device_types->setEnabled(opened_project);
	m_check_device_types->setEnabled(opened_project);
	m_layers->setEnabled(opened_project);
	if (m_layers_status_button) m_layers_status_button->setEnabled(opened_project);
	m_part_types->setEnabled(opened_project);
	m_place_plc_channel->setEnabled(opened_project && editable_project);
	m_reports->setEnabled(opened_project);
	m_plants_locations->setEnabled(opened_project);
	m_project_languages->setEnabled(opened_project);
	m_project_history             -> setEnabled(opened_project);
	m_export_delivery             -> setEnabled(opened_project);
	m_project_add_diagram         -> setEnabled(editable_project);
	m_remove_diagram_from_project -> setEnabled(editable_project);
	m_clean_project               -> setEnabled(editable_project);
	m_add_summary                 -> setEnabled(editable_project);
	m_add_nomenclature            -> setEnabled(editable_project);
	m_add_plc_list                -> setEnabled(editable_project);
	m_csv_export                  -> setEnabled(editable_project);
	m_project_export_conductor_num-> setEnabled(opened_project);
	m_project_export_label_lists  -> setEnabled(opened_project);
	m_terminal_strip_dialog       -> setEnabled(editable_project);
	m_project_export_wiring_list  -> setEnabled(opened_project);
	m_project_wiring_list_view    -> setEnabled(opened_project);
	m_terminal_numbering          -> setEnabled(editable_project);
	m_cable_numbering             -> setEnabled(editable_project);
	m_device_renumbering          -> setEnabled(editable_project);
	m_add_cable_list              -> setEnabled(editable_project);
	m_add_terminal_list            -> setEnabled(editable_project);
	m_add_revision_table          -> setEnabled(editable_project);
	m_add_device_list             -> setEnabled(editable_project);
	m_add_wiring_table            -> setEnabled(editable_project);
	m_add_signal_list             -> setEnabled(editable_project);
	m_export_cable_list           -> setEnabled(editable_project);
	m_export_terminal_list        -> setEnabled(editable_project);
	m_reload_element_drawings     -> setEnabled(opened_project);
	m_update_elements_from_collections -> setEnabled(editable_project);
	m_reset_symbol_texts -> setEnabled(editable_project);
#ifdef QET_HAS_SCRIPTING
	m_run_script                  -> setEnabled(opened_project);
#endif
#ifdef QET_EXPORT_PROJECT_DB
	m_export_project_db           -> setEnabled(editable_project);
#endif
	m_project_terminalBloc        -> setEnabled(editable_project);


	slot_updateUndoStack();
	slot_updateModeActions();
	slot_updatePasteAction();
	slot_updateComplexActions();
	slot_updateAutoNumDock();
}

/**
	@brief QETDiagramEditor::slot_updateAutoNumDock
	Update Auto Num Dock Widget when changing Project
*/
void QETDiagramEditor::slot_updateAutoNumDock()
{
	if ( m_workspace.subWindowList().indexOf(m_workspace.activeSubWindow()) != activeSubWindowIndex) {
			activeSubWindowIndex = m_workspace.subWindowList().indexOf(m_workspace.activeSubWindow());
			if (currentProjectView() != nullptr && currentDiagramView() != nullptr) {
				m_autonumbering_dock->setProject(currentProjectView()->project(),currentProjectView());
			}
	}
}

/**
	@brief QETDiagramEditor::slot_updateUndoStack
	Update the undo stack view
*/
void QETDiagramEditor::slot_updateUndoStack()
{
	if(currentProjectView())
	{
		QETProject *project = currentProjectView()->project();
			//A closed revision is what it was closed with: Undo and Redo
			//would change it, and the open revision would not see it
			//(#2069)
		undo_group.setActiveStack(project->isRevisionLocked()
								  ? nullptr
								  : project->undoStack());
	}
}

namespace {
/**
	@return the elements of @p diagram's selection which take information
*/
QList<Element *> selectedInformationElements(Diagram *diagram)
{
	QList<Element *> list;
	for (Element *element : DiagramContent(diagram).m_elements) {
		if (MultiElementInfoWidget::takesInformations(element))
			list << element;
	}
	return list;
}
} // namespace

/**
	@brief QETDiagramEditor::slot_updateComplexActions
	Manage the actions that need some conditions to be enabled or not.
	This method does nothing if there is no project opened
*/
void QETDiagramEditor::slot_updateComplexActions()
{
#ifdef QET_HAS_SCRIPTING
	updateScriptActions();
#endif
	DiagramView *dv = currentDiagramView();
	if(!dv)
	{
		QList <QAction *> action_list;
		action_list << m_conductor_reset
			    << m_find_element
			    << m_contact_display
			    << m_cut
			    << m_copy
			    << m_paste_element_info
			    << m_duplicate
			    << m_delete_selection
			    << m_rotate_selection
			    << m_rotate_group_selection
			    << m_mirror_horizontal
			    << m_mirror_vertical
			    << m_edit_selection
			    << m_group_selected_texts
			    << m_group_selection
			    << m_ungroup_selection
			    << m_scale_group
			    << m_symbol_to_picture
			    << m_select_same_symbols
			    << m_show_as_dot
			    << m_replace_symbols
			    << m_join_terminal
			    << m_make_circuit_type
			    << m_insert_circuit_instance
			    << m_edit_circuit_types
			    << m_detach_circuit_instance
			    << m_add_pin_table
			    << m_place_on_cabinet_layout;
		for(QAction *action : action_list)
			action->setEnabled(false);
		m_align_actions_group.setEnabled(false);

		return;
	}

	Diagram *diagram_ = dv->diagram();
	DiagramContent dc(diagram_);
	bool ro = diagram_->isReadOnly();


	//Number of selected conductors
	int selected_conductors_count = diagram_->selectedConductors().count();
	m_conductor_reset->setEnabled(!ro && selected_conductors_count);

	// number of selected elements and dimensions
	int selected_elements_count = dc.count(DiagramContent::Elements);
	int selected_dimensions_count = dc.count(DiagramContent::Dimensions);
	int selected_shapes_count = dc.count(DiagramContent::Shapes);
	int selected_texts_count = dc.count(DiagramContent::TextFields)
	                         + dc.count(DiagramContent::ElementTextFields);
	int selected_cables = 0;
	int selected_bridge_parts = 0;
	for (QGraphicsItem *item : diagram_->selectedItems()) {
		if (!item) continue;
		if (item->type() == CablePart::Type) {
			selected_cables++;
		} else if (item->type() == BridgePart::Type) {
			selected_bridge_parts++;
		}
	}
	m_find_element->setEnabled(selected_elements_count == 1);
	m_contact_display->setEnabled(!ro && selectedContactMaster(diagram_));
	m_copy_text_format->setEnabled(selected_elements_count >= 1
	                               || selected_dimensions_count >= 1
	                               || selected_shapes_count >= 1
	                               || selected_texts_count >= 1
	                               || selected_cables >= 1);
	m_apply_text_format->setEnabled(!ro && ((selected_elements_count >= 1 && ElementTextFormatPattern::hasPattern())
	                                        || (selected_dimensions_count >= 1 && DimensionFormatPattern::hasPattern())
	                                        || (selected_shapes_count >= 1 && ShapeFormatPattern::hasPattern())
	                                        || (selected_texts_count >= 1 && TextFormatPattern::hasPattern())
	                                        || (selected_cables >= 1 && CableFormatPattern::hasPattern())));
	m_place_texts->setEnabled(!ro && selected_elements_count >= 1);
	m_replace_symbols->setEnabled(!ro && selected_elements_count >= 1);
	updateJoinTerminalAction();
	m_make_circuit_type->setEnabled(!ro && selected_elements_count >= 1);
	m_insert_circuit_instance->setEnabled(!ro);
	m_edit_circuit_types->setEnabled(!ro);
	{
		bool in_instance = false;
		if (!ro && diagram_->project() && !diagram_->project()->circuits().instances.isEmpty()) {
			const QHash<QUuid, QUuid> &drawn = diagram_->project()->circuitItemInstances();
			for (Element *element : dc.m_elements) {
				if (drawn.contains(element->uuid())) {
					in_instance = true;
					break;
				}
			}
		}
		m_detach_circuit_instance->setEnabled(in_instance);
	}
	m_select_same_symbols->setEnabled(selected_elements_count >= 1);
	m_add_pin_table->setEnabled(!ro && selected_elements_count == 1);
	m_place_on_cabinet_layout->setEnabled(!ro && selected_elements_count == 1);
	{
		bool any = false, all = true;
		for (Element *element : dc.m_elements)
			if (element->dotPoint()) {
				any = true;
				all &= element->isShownAsDot();
			}
		m_show_as_dot->setEnabled(!ro && any);
		m_show_as_dot->setChecked(any && all);
	}
	m_text_destination->setEnabled(!ro);
	m_text_clearance->setEnabled(!ro);
	m_mirror_horizontal->setEnabled(!ro && selected_elements_count);
	m_mirror_vertical->setEnabled(!ro && selected_elements_count);

	//Actions that need items (elements, conductors, texts...) selected, to be enabled
		//A cable line is drawn on the folio but held by the cable, not
		//by DiagramContent: it counts on its own for deleting and editing.
		//A bridge line the same way: deleting it takes its whole bridge.

		//A drawn cable line is copyable, cuttable and duplicatable on
		//its own, although it belongs to its cable rather than to the
		//folio and DiagramContent never sees it. A bridge line the
		//same way: it travels beside the folio's own XML, and what is
		//pasted is a bridge of its own.
	bool copiable_items  = dc.hasCopiableItems() || selected_cables > 0
			|| selected_bridge_parts > 0;
	bool deletable_items = dc.hasDeletableItems() || selected_cables > 0
			|| selected_bridge_parts > 0;
	m_cut              -> setEnabled(!ro && copiable_items);
	m_copy             -> setEnabled(copiable_items);
	m_duplicate        -> setEnabled(!ro && copiable_items);
	updatePasteElementInfoAction();
	m_delete_selection -> setEnabled(!ro && deletable_items);
	m_rotate_selection -> setEnabled(!ro && diagram_->canRotateSelection());
	m_rotate_group_selection -> setEnabled(!ro && diagram_->canRotateSelection());

		//Action that need selected texts or texts group
	QList<DiagramTextItem *> texts = DiagramContent(diagram_).selectedTexts();
	QList<ElementTextItemGroup *> groups = DiagramContent(diagram_).selectedTextsGroup();
	int selected_texts = texts.count();
	int selected_conductor_texts   = 0;
	for(DiagramTextItem *dti : texts)
	{
		if(dti->type() == ConductorTextItem::Type)
			selected_conductor_texts++;
	}
	int selected_dynamic_elmt_text = 0;
	for(DiagramTextItem *dti : texts)
	{
		if(dti->type() == DynamicElementTextItem::Type)
			selected_dynamic_elmt_text++;
	}
	m_rotate_texts->setEnabled(!ro && (selected_texts || groups.size()));

	//Action that need only element text selected
	QList<DynamicElementTextItem *> deti_list = dc.m_element_texts.values();
	if(deti_list.size() > 1 && dc.count() == deti_list.count())
	{
		Element *elmt = deti_list.first()->parentElement();
		bool ok = true;
		for(DynamicElementTextItem *deti : deti_list)
		{
			if(elmt != deti->parentElement())
				ok = false;
		}
		m_group_selected_texts->setEnabled(!ro && ok);
	}
	else
		m_group_selected_texts->setDisabled(true);

	m_group_selection  ->setEnabled(GroupItemsCommand::canGroup(diagram_));
	m_ungroup_selection->setEnabled(GroupItemsCommand::canUngroup(diagram_));
	m_scale_group->setVisible(ScaleGroupCommand::enabledInSettings());
	m_scale_group->setEnabled(ScaleGroupCommand::canScale(diagram_));
	m_symbol_to_picture->setVisible(ScaleGroupCommand::enabledInSettings());
	m_symbol_to_picture->setEnabled(SymbolToPictureCommand::canConvert(diagram_));

	// actions need only one editable item
	int selected_image = dc.count(DiagramContent::Images);

	int selected_shape = dc.count(DiagramContent::Shapes);
	int selected_editable = selected_elements_count
			+ (selected_texts
			   - selected_conductor_texts
			   - selected_dynamic_elmt_text)
			+ selected_image
			+ selected_shape
			+ selected_conductors_count
			+ selected_cables;

		//Several elements and nothing else: edit their information together (#1439)
	if (!ro && selected_editable > 1 && selected_editable == selected_elements_count
			&& selectedInformationElements(diagram_).size() > 1)
	{
		m_edit_selection -> setEnabled(true);
		m_edit_selection -> setText(tr("Edit the information of the elements",
					       "edit several elements"));
		m_edit_selection -> setIcon(QET::Icons::ElementEdit);
	}
	else if (selected_editable == 1)
	{
		m_edit_selection -> setEnabled(true);
		//edit element
		if (selected_elements_count)
		{
			m_edit_selection -> setText(tr("Edit the element",
						       "edit element"));
			m_edit_selection -> setIcon(QET::Icons::ElementEdit);
		}
		//edit text field
		else if (selected_texts)
		{
			m_edit_selection -> setText(tr("Edit the text field",
						       "edit text field"));
			m_edit_selection -> setIcon(QET::Icons::EditText);
		}
		//edit image
		else if (selected_image)
		{
			m_edit_selection -> setText(tr("Edit the image",
						       "edit image"));
			m_edit_selection -> setIcon(QET::Icons::resize_image);
		}
		//edit cable
		else if (selected_cables)
		{
			m_edit_selection -> setText(tr("Edit the cable",
						       "edit cable"));
			m_edit_selection -> setIcon(QET::Icons::Cable);
		}
		//edit conductor
		else if (selected_conductors_count)
		{
			m_edit_selection -> setText(tr("Edit conductor",
						       "edit conductor"));
			m_edit_selection -> setIcon(QET::Icons::ConductorEdit);
		}
	}
	//not an editable item
	else
	{
		m_edit_selection -> setText(tr("Edit the selected object",
					       "edit selected item"));
		m_edit_selection -> setIcon(QET::Icons::ElementEdit);
		m_edit_selection -> setEnabled(false);
	}

	//Actions for edit Z value
	QList<QGraphicsItem *> list = dc.items(
				DiagramContent::SelectedOnly
				| DiagramContent::Elements
				| DiagramContent::Shapes
				| DiagramContent::Images);
	m_depth_action_group->setEnabled(list.isEmpty()? false : true);

		//Align actions: symbols, pictures, free texts and shapes take part,
		//counted the way the command counts them, a group as one.
		//Snapping needs one of them, lining them up two, spacing them and
		//what works on branches three. Separating wires needs none: with
		//nothing selected it works on the whole sheet.
	const int alignable = AlignSelectionCommand::unitCount(dc);
	m_align_actions_group.setEnabled(!ro);
	for (QAction *action : m_align_actions_group.actions()) {
		const QString id = action->data().toString();
		const int needed = id == QLatin1String("separate_wires") ? 0
				: id == QLatin1String("snap_selection_to_grid") ? 1
				: id.startsWith(QLatin1String("align_")) ? 2 : 3;
		action->setEnabled(!ro && alignable >= needed);
	}
}

/**
	@brief QETDiagramEditor::slot_updateModeActions
	Manage action who need an opened diagram or project to be updated
*/
void QETDiagramEditor::slot_updateModeActions()
{
	DiagramView *dv = currentDiagramView();

	if (!dv)
		grp_visu_sel -> setEnabled(false);
	else
	{
		switch((int)(dv -> dragMode()))
		{
			case QGraphicsView::NoDrag:
				grp_visu_sel -> setEnabled(false);
				break;
			case QGraphicsView::ScrollHandDrag:
				grp_visu_sel -> setEnabled(true);
				m_mode_visualise -> setChecked(true);
				break;
			case QGraphicsView::RubberBandDrag:
				grp_visu_sel -> setEnabled(true);
				m_mode_selection -> setChecked(true);
				break;
		}
	}

	if (ProjectView *pv = currentProjectView())
	{
		m_auto_conductor -> setEnabled (true);
		m_auto_conductor -> setChecked (pv -> project() -> autoConductor());
		m_auto_break_conductor -> setEnabled (true);
		m_auto_break_conductor -> setChecked (pv -> project() -> autoBreakConductor());
		m_live_auto_connect -> setChecked (pv -> project() -> liveAutoConnect());
		m_connect_aligned -> setEnabled (true);
		m_terminal_strip_labels -> setEnabled (true);
		m_terminal_strip_labels -> setChecked (pv -> project() -> terminalStripLabelsShown());
		m_terminal_strip_bridges -> setEnabled (true);
		m_terminal_strip_bridges -> setChecked (pv -> project() -> terminalStripBridgesShown());
		m_bridges_join_potential -> setEnabled (true);
		m_bridges_join_potential -> setChecked (pv -> project() -> bridgesJoinPotential());
		m_terminals_join_by_label -> setEnabled (true);
		m_terminals_join_by_label -> setChecked (
				pv -> project() -> terminalsJoinByLabel());
		m_joined_terminals_one_circuit -> setEnabled (true);
		m_joined_terminals_one_circuit -> setChecked (
				pv -> project() -> joinedTerminalsOneCircuit());
	}
	else
	{
		m_auto_conductor -> setDisabled(true);
		m_terminal_strip_labels -> setDisabled(true);
		m_terminal_strip_bridges -> setDisabled(true);
		m_bridges_join_potential -> setDisabled(true);
		m_terminals_join_by_label -> setDisabled(true);
		m_joined_terminals_one_circuit -> setDisabled(true);
		m_auto_break_conductor -> setDisabled(true);
		m_live_auto_connect -> setChecked(false);
		m_connect_aligned -> setDisabled(true);
	}

	if (m_conductor_color_button) {
		m_conductor_color_button->updateEnabledState();
	}
	if (m_potential_type_button) {
		m_potential_type_button->updateState();
	}
}

/**
	@brief QETDiagramEditor::slot_updatePasteAction
	Gere les actions ayant besoin du presse-papier
*/
void QETDiagramEditor::slot_updatePasteAction()
{
	DiagramView *dv = currentDiagramView();
	bool editable_diagram = (dv && !dv -> diagram() -> isReadOnly());

	// pour coller, il faut un schema ouvert et un schema dans le presse-papier
	const bool may_be_diagram = Diagram::clipboardMayContainDiagram();
	m_paste -> setEnabled(editable_diagram && may_be_diagram);
	m_paste_origin -> setEnabled(editable_diagram && may_be_diagram);

		//Read the clipboard once here rather than on every selection
		//change: it can hold a whole folio.
	m_clipboard_element_info.clear();
	m_clipboard_has_element = false;
	if (may_be_diagram)
	{
		QDomDocument document;
		if (document.setContent(QApplication::clipboard()->text()))
		{
			const QList<QDomElement> elements = QET::findInDomElement(
						document.documentElement(),
						QStringLiteral("elements"),
						QStringLiteral("element"));
			if (elements.size() == 1)
			{
				m_clipboard_element_info.fromXml(
							elements.first().firstChildElement(QStringLiteral("elementInformations")),
							QStringLiteral("elementInformation"));
				m_clipboard_has_element = true;
			}
		}
	}
	updatePasteElementInfoAction();
}

/**
	@brief QETDiagramEditor::updatePasteElementInfoAction
	Enable "paste element information" when the clipboard holds exactly one
	element and the selection of an editable folio has an element to give
	its information to.
*/
void QETDiagramEditor::updatePasteElementInfoAction()
{
	DiagramView *dv = currentDiagramView();
	m_paste_element_info->setEnabled(
				m_clipboard_has_element
				&& dv && dv->diagram() && !dv->diagram()->isReadOnly()
				&& !selectedInformationElements(dv->diagram()).isEmpty());
}

/**
	@brief QETDiagramEditor::pasteElementInformations
	Copy the information of the element on the clipboard onto the selected
	elements, in one undo step (#1375). Every field filled in on the copied
	element replaces the same field; a field it leaves empty is left alone,
	since an empty field is not written to the clipboard and cannot be told
	from one the copied element does not have.
	The label and its formula travel together: one without the other would
	have the formula rebuild a label the user did not copy.
*/
void QETDiagramEditor::pasteElementInformations()
{
	DiagramView *dv = currentDiagramView();
	if (!m_clipboard_has_element || !dv || !dv->diagram()
			|| dv->diagram()->isReadOnly())
		return;

	const DiagramContext &source = m_clipboard_element_info;
	const bool takes_label = source.contains(QETInformation::ELMT_LABEL)
			|| source.contains(QETInformation::ELMT_FORMULA);
		//A numbering scheme id is only kept if it names a scheme of this
		//project; one copied from another project would name nothing.
	QETProject *project = dv->diagram()->project();
	const QUuid scheme_id(source.value(QETInformation::ELMT_FORMULA_ID).toString());
	const bool keep_scheme_id = project && !scheme_id.isNull()
			&& !project->elementAutoNumTitle(scheme_id).isEmpty();

	QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> changes;
	for (Element *element : selectedInformationElements(dv->diagram()))
	{
		const DiagramContext old_info = element->elementInformations();
		DiagramContext new_info = old_info;
		if (takes_label) {
			new_info.remove(QETInformation::ELMT_LABEL);
			new_info.remove(QETInformation::ELMT_FORMULA);
			new_info.remove(QETInformation::ELMT_FORMULA_ID);
		}
		for (const QString &key : source.keys()) {
			if (key == QETInformation::ELMT_FORMULA_ID && !keep_scheme_id
					|| key == "exclude_from_bom")
				continue;
			new_info.addValue(key, source.value(key), source.keyMustShow(key));
		}
		if (new_info != old_info)
			changes.insert(element, qMakePair(old_info, new_info));
	}
	if (changes.isEmpty())
		return;

	auto *undo = new ChangeElementInformationCommand(changes);
	undo->setText(tr("Paste element information"));
	dv->diagram()->undoStack().push(undo);
}

/**
	@brief QETDiagramEditor::addProjectView
	Add a new project view to workspace and build the connection between
	the projectview / project and this QETDiagramEditor.
	@param project_view : project view to add
*/
void QETDiagramEditor::addProjectView(ProjectView *project_view)
{
	if (!project_view) return;

	foreach(DiagramView *dv, project_view -> diagram_views())
		diagramWasAdded(dv);

	//Manage the close event of project
	connect(project_view, &ProjectView::projectClosed, this, &QETDiagramEditor::projectWasClosed);
	//Manage the adding  of diagram
	connect(project_view, qOverload<DiagramView*>(&ProjectView::diagramAdded), this, &QETDiagramEditor::diagramWasAdded);

	if (QETProject *project = project_view -> project())
	{
		connect(project, &QETProject::readOnlyChanged, this, &QETDiagramEditor::slot_updateActions);
		connect(project, &QETProject::readOnlyChanged, this, &QETDiagramEditor::slot_updateUndoStack);
	}

	//Manage request for edit or find element and titleblock
	connect (project_view, &ProjectView::findElementRequired,
		 this, &QETDiagramEditor::findElementInPanel);

	// display error messages sent by the project view
	connect(project_view, &ProjectView::errorEncountered, this, qOverload<const QString&>(&QETDiagramEditor::showError));

		//The folio the Cabinet layout dock's devices are dragged onto
	connect(project_view, &ProjectView::diagramActivated,
			this, &QETDiagramEditor::updateCabinetLayoutDock);

	//Highlight the current page
	connect(project_view, &ProjectView::diagramActivated, this, [this](DiagramView *dv) {
		if (dv && dv->diagram() && pa) {
			// 1. Find the item in the tree that corresponds to this diagram
			QTreeWidgetItem *item = pa->elementsPanel().getItemForDiagram(dv->diagram());

				   // 2. If you find it, select it
			if (item) {
				pa->elementsPanel().setCurrentItem(item);
			}
		}
	});

		//Highlight the current page in projectView on project activation
	connect(this, &QETDiagramEditor::syncElementsPanel, this, [this]() {
		if (pa && currentDiagramView()) {
				// In the tree, find the element that corresponds to the diagram of the selected project.
			QTreeWidgetItem *item = pa->elementsPanel().getItemForDiagram(currentDiagramView()->diagram());
			if (item) {
					// select the diagram
				pa->elementsPanel().setCurrentItem(item);
			}
		}
	});

	//We maximise the new window if the current window is inexistent or maximized
	QWidget *current_window = m_workspace.activeSubWindow();
	bool maximise = ((!current_window)
			 || (current_window -> windowState()
			     & Qt::WindowMaximized));

		//Add the new window
	QMdiSubWindow *sub_window = m_workspace.addSubWindow(project_view);
	sub_window -> setWindowIcon(project_view -> windowIcon());
	sub_window -> systemMenu() -> clear();

	//By default QMdiSubWindow have a QAction "close" with shortcut QKeySequence::Close
	//But the QAction m_close_file of this class have the same shortcut too.
	//We remove the shortcut of the QAction of QMdiSubWindow for avoid conflic
	for(QAction *act : sub_window->actions())
	{
		if(act->shortcut() == QKeySequence::Close)
			act->setShortcut(QKeySequence());
	}

		//Display the new window
	if (maximise) project_view -> showMaximized();
	else          project_view -> show();
}

/**
	@return la liste des fichiers edites par cet editeur de schemas
*/
QList<QString> QETDiagramEditor::editedFiles() const
{
	QList<QString> edited_files_list;
	foreach (ProjectView *project_view, openedProjects()) {
		QString diagram_file(project_view -> project() -> filePath());
		if (!diagram_file.isEmpty()) {
			edited_files_list << QFileInfo(diagram_file).canonicalFilePath();
		}
	}
	return(edited_files_list);
}

/**
	@param filepath Un chemin de fichier
	Note : si filepath est une chaine vide, cette methode retourne 0.
	@return le ProjectView editant le fichier filepath, ou 0 si ce fichier n'est
	pas edite par cet editeur de schemas.
*/
ProjectView *QETDiagramEditor::viewForFile(const QString &filepath) const
{
	if (filepath.isEmpty()) return(nullptr);

	QString searched_can_file_path = QFileInfo(filepath).canonicalFilePath();
	if (searched_can_file_path.isEmpty()) {
		// QFileInfo returns an empty path for non-existent files
		return(nullptr);
	}
	foreach (ProjectView *project_view, openedProjects()) {
		QString project_can_file_path = QFileInfo(project_view -> project() -> filePath()).canonicalFilePath();
		if (project_can_file_path == searched_can_file_path) {
			return(project_view);
		}
	}
	return(nullptr);
}

/**
	@brief QETDiagramEditor::drawGrid
	@return true if the grid of folio must be displayed
*/
bool QETDiagramEditor::drawGrid() const
{
	return m_draw_grid->isChecked();
}

/**
	@brief QETDiagramEditor::openBackupFiles
	@param backup_files
*/
void QETDiagramEditor::openBackupFiles(QList<KAutoSaveFile *> backup_files)
{
	for (KAutoSaveFile *file : backup_files)
	{
			//Create the project
		const bool own_waiting = !DialogWaiting::hasInstance();
		DialogWaiting::instance(this);

			//QETProject takes ownership of file and deletes it, whether or not it opens
		const QString file_name = file->managedFile().fileName();
		QETProject *project = new QETProject(file, this);
		if (project->state() != QETProject::Ok)
		{
			if (project -> state() != QETProject::FileOpenDiscard)
			{
				QET::QetMessageBox::warning(
					this,
					tr("Unable to open project", "message box title"),
					QString(tr(
						"An error occurred while opening file %1.",
						"message box content")).arg(file_name));
			}
			delete project;
			if (own_waiting) DialogWaiting::dropInstance();
			continue;
		}
		addProject(project);
		if (own_waiting) DialogWaiting::dropInstance();
	}
}
/**
	@brief QETDiagramEditor::openWorkingCopies
	Open the projects the working copies @p copies left by a QElectroTech
	that did not close normally (QET-SQL-FORMAT S3z3): each is written as
	a .qet, which is opened as the project it was, unsaved, as a project
	reopened from a recovery file. The working copies are deleted.
	@param copies
*/
void QETDiagramEditor::openWorkingCopies(const QList<WorkingCopyRecovery::LeftWorkingCopy> &copies)
{
	for (const auto &copy : copies)
	{
		const bool own_waiting = !DialogWaiting::hasInstance();
		DialogWaiting::instance(this);
		QETProject *project = nullptr;
		QTemporaryDir dir;
		const QString recovered = dir.filePath(QStringLiteral("recovered.qet"));
		QString error;
		if (dir.isValid() && projectDataBase::writeWorkingCopy(copy.path, recovered, &error))
		{
			project = new QETProject(recovered, copy.project_file, this);
			if (project->state() != QETProject::Ok) {
				delete project;
				project = nullptr;
			}
		}
		else {
			qWarning() << "Working copy" << copy.path << "not recovered:" << error;
		}
		WorkingCopyRecovery::remove(copy.path);
		if (own_waiting) DialogWaiting::dropInstance();
		if (!project)
		{
			QET::QetMessageBox::warning(
				this,
				tr("Unable to open project", "message box title"),
				QString(tr(
					"An error occurred while opening file %1.",
					"message box content")).arg(
						copy.project_file.isEmpty() ? copy.path
													: QFileInfo(copy.project_file).fileName()));
			continue;
		}
		addProject(project);
	}
}

/**
	met a jour le menu "Fenetres"
*/
void QETDiagramEditor::slot_updateWindowsMenu()
{
	// nettoyage du menu
	foreach(QAction *a, windows_menu -> actions()) windows_menu -> removeAction(a);

	// actions de fermeture
	windows_menu -> addAction(m_close_file);
	//windows_menu -> addAction(closeAllAct);

	// actions de reorganisation des fenetres
	windows_menu -> addSeparator();
	windows_menu -> addAction(m_tile_window);
	windows_menu -> addAction(m_cascade_window);

	// actions de deplacement entre les fenetres
	windows_menu -> addSeparator();
	windows_menu -> addAction(m_next_window);
	windows_menu -> addAction(m_previous_window);

	// liste des fenetres
	QList<ProjectView *> windows = openedProjects();

	m_tile_window    -> setEnabled(!windows.isEmpty() && m_workspace.viewMode() == QMdiArea::SubWindowView);
	m_cascade_window -> setEnabled(!windows.isEmpty() && m_workspace.viewMode() == QMdiArea::SubWindowView);
	m_next_window    -> setEnabled(windows.count() > 1);
	m_previous_window    -> setEnabled(windows.count() > 1);

	if (!windows.isEmpty()) windows_menu -> addSeparator();
	QActionGroup *windows_actions = new QActionGroup(this);
	foreach(ProjectView *project_view, windows) {
		QString pv_title = project_view -> windowTitle();
		QAction *action  = windows_menu -> addAction(pv_title);
		windows_actions -> addAction(action);
		action -> setStatusTip(QString(tr("Activates the project « %1 »")).arg(pv_title));
		action -> setCheckable(true);
		action -> setChecked(project_view == currentProjectView());
		connect(action, &QAction::triggered, &windowMapper, qOverload<>(&QSignalMapper::map));		
		windowMapper.setMapping(action, project_view);
	}
}

/**
	Edite les proprietes du schema diagram
	@param diagram_view schema dont il faut editer les proprietes
*/
void QETDiagramEditor::editDiagramProperties(DiagramView *diagram_view)
{
	if (ProjectView *project_view = findProject(diagram_view)) {
		activateProject(project_view);
		project_view -> editDiagramProperties(diagram_view);
	}
}

/**
	Edite les proprietes du schema diagram
	@param diagram schema dont il faut editer les proprietes
*/
void QETDiagramEditor::editDiagramProperties(Diagram *diagram)
{
	if (ProjectView *project_view = findProject(diagram)) {
		activateProject(project_view);
		project_view -> editDiagramProperties(diagram);
	}
}

/**
	Affiche les projets dans des fenetres.
*/
void QETDiagramEditor::setWindowedMode()
{
	m_workspace.setViewMode(QMdiArea::SubWindowView);
	m_windowed_view_mode -> setChecked(true);
	slot_updateWindowsMenu();
}

/**
	Affiche les projets dans des onglets.
*/
void QETDiagramEditor::setTabbedMode()
{
	m_workspace.setViewMode(QMdiArea::TabbedView);
	m_tabbed_view_mode -> setChecked(true);
	slot_updateWindowsMenu();
}

/**
	@brief QETDiagramEditor::readSettings
	Read the settings
*/
void QETDiagramEditor::readSettings()
{
	QSettings settings;

	// dimensions et position de la fenetre
		//In the browser (WebAssembly) the window fills the page: a saved
		//size would leave it in a corner of the page
#ifndef Q_OS_WASM
	QVariant geometry = settings.value("diagrameditor/geometry");
	if (geometry.isValid()) restoreGeometry(geometry.toByteArray());
#endif

	// gestion des projets (onglets ou fenetres)
	bool tabbed = settings.value("diagrameditor/viewmode", "tabbed") == "tabbed";
	if (tabbed) {
		setTabbedMode();
	} else {
		setWindowedMode();
	}
}

/**
	@brief QETDiagramEditor::readSettingsState
	Restore the window state (docks, toolbars).
	Must be called AFTER show() in Qt6 for restoreState() to work correctly.
*/
void QETDiagramEditor::readSettingsState()
{
	QSettings settings;

	// etat de la fenetre (barres d'outils, docks...)
	QVariant state = settings.value("diagrameditor/state");
	if (state.isValid()) {
		if (!MainWindowState::restore(this, state.toByteArray())) {
			settings.remove("diagrameditor/state");
		}
			//A layout saved before the Parts panel existed does not say
			//where it goes: behind the collections, not squeezed below
		QByteArray panel;
		QDataStream stream(&panel, QIODevice::WriteOnly);
		stream << m_parts_panel_dock->objectName();
		if (!state.toByteArray().contains(panel)) {
			const bool shown = m_parts_panel_dock->isVisible();
			tabifyDockWidget(m_qdw_elmt_collection, m_parts_panel_dock);
			m_parts_panel_dock->setVisible(shown);
		}
	}
}

/**
	@brief QETDiagramEditor::writeSettings
	Write the settings
*/
void QETDiagramEditor::writeSettings()
{
	QSettings settings;
	settings.setValue("diagrameditor/geometry", saveGeometry());
	settings.setValue("diagrameditor/state", saveState());
}

/**
	Active le projet passe en parametre
	@param project Projet a activer
*/
void QETDiagramEditor::activateProject(QETProject *project)
{
	activateProject(findProject(project));
}

/**
	Active le projet passe en parametre
	@param project_view Projet a activer
*/
void QETDiagramEditor::activateProject(ProjectView *project_view)
{
	if (!project_view) return;
	activateWidget(project_view);
}

/**
	@brief QETDiagramEditor::projectWasClosed
	Manage the close of a project.
	@param project_view
*/
void QETDiagramEditor::projectWasClosed(ProjectView *project_view)
{
	QETProject *project = project_view -> project();
	if (project)
	{
		pa -> elementsPanel().projectWasClosed(project);
		m_element_collection_widget->removeProject(project);
		undo_group.removeStack(project -> undoStack());
		QETApp::unregisterProject(project);
	}
	//When project is closed, a lot of signals are emitted, notably if there is an item selected in a diagram.
	//In some special case, since signal/slot connection can be direct or queued, some signals are handled after QObject is deleted, and crash qet
	//notably in the function Diagram::elements when it calls items() (I don't know exactly why).
	//set nullptr to "m_selection_properties_editor->setDiagram()" fixes this crash
	m_selection_properties_editor->setDiagram(nullptr);
	project_view -> deleteLater();
	project -> deleteLater();
}

/**
	Edite les proprietes du projet project_view.
	@param project_view Vue sur le projet dont il faut editer les proprietes
*/
void QETDiagramEditor::editProjectProperties(ProjectView *project_view)
{
	if (!project_view) return;
	activateProject(project_view);
	project_view -> editProjectProperties();
}

/**
	Edite les proprietes du projet project.
	@param project Projet dont il faut editer les proprietes
*/
void QETDiagramEditor::editProjectProperties(QETProject *project)
{
	editProjectProperties(findProject(project));
}

/**
	@brief QETDiagramEditor::addDiagramToProject
	Add a diagram to project
	@param project
*/
void QETDiagramEditor::addDiagramToProject(QETProject *project)
{
	if (!project) {
		return;
	}

	if (ProjectView *project_view = findProject(project))
	{
		activateProject(project);
		project_view->project()->addNewDiagram();
	}
}

/**
	@brief QETDiagramEditor::addDiagramToProjectAt
	Add a diagram to project, inserted at a specific position.
	@param project
	@param pos
*/
void QETDiagramEditor::addDiagramToProjectAt(QETProject *project, int pos)
{
	if (!project) {
		return;
	}

	if (ProjectView *project_view = findProject(project))
	{
		activateProject(project);
		project_view->project()->addNewDiagram(pos);
	}
}
/**
 * @brief QETDiagramEditor::removeDiagram
 * Wrapper für einzelne Diagramme, um Abwärtskompatibilität zu erhalten.
 */
void QETDiagramEditor::removeDiagram(Diagram *diagram)
{
	if (!diagram) return;
	QList<Diagram *> list;
	list << diagram;
	removeDiagrams(list);
}

/**
 * @brief QETDiagramEditor::removeDiagrams
 * Deletes a list of folios with a single query.
 */
void QETDiagramEditor::removeDiagrams(const QList<Diagram *> &diagrams)
{
	if (diagrams.isEmpty()) return;

	if (diagrams.count() == 1) {
		QMessageBox::StandardButton reply;
		reply = QMessageBox::question(this, tr("Delete this sheet"),
									  tr("Are you sure you want to delete this sheet?"),
									  QMessageBox::Yes | QMessageBox::No);
		if (reply == QMessageBox::No) return;
	} else {
		QMessageBox::StandardButton reply;
		reply = QMessageBox::question(this, tr("Delete the sheets"),
									  tr("Are you sure you want to delete the selected %1 sheets ?").arg(diagrams.count()),
									  QMessageBox::Yes | QMessageBox::No);
		if (reply == QMessageBox::No) return;
	}

	ProjectView *project_view = nullptr;
	QETProject *project = diagrams.first()->project();
	if (project) {
		project_view = findProject(project);
	}

	if (project_view) project_view->setUpdatesEnabled(false);
	if (pa) pa->setUpdatesEnabled(false);

	if (project) {
		project->undoStack()->beginMacro(diagrams.count() == 1
			? tr("Delete this sheet")
			: tr("Delete %1 sheets").arg(diagrams.count()));
	}

	foreach (Diagram *diagram, diagrams) {
		removeDiagramSilent(diagram);
	}

	if (project) project->undoStack()->endMacro();

	if (pa) pa->setUpdatesEnabled(true);
	if (project_view) project_view->setUpdatesEnabled(true);

	emit syncElementsPanel();
}

/**
	Supprime un schema de son projet
	@param diagram Schema a supprimer
*/
void QETDiagramEditor::removeDiagramSilent(Diagram *diagram)
{
	if (!diagram) return;

	if (QETProject *diagram_project = diagram -> project()) {
		if (ProjectView *project_view = findProject(diagram_project)) {

			// supprime le schema
			project_view -> removeDiagram(diagram, true);
		}
	}
}
void QETDiagramEditor::moveDiagramUp(const QList<Diagram *> &diagrams) {
	if (diagrams.isEmpty()) return;
	QList<Diagram *> safeDiagrams = diagrams;
	if (QETProject *diagram_project = safeDiagrams.first()->project()) {
		if (!diagram_project->isReadOnly()) {
			if (ProjectView *project_view = findProject(diagram_project)) {
				// Forward loop for moving up
				diagram_project->undoStack()->beginMacro(tr("Move the sheets"));
				for (int i = 0; i < safeDiagrams.size(); ++i) {
					project_view->moveDiagramUp(safeDiagrams.at(i));
					QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
				}
				diagram_project->undoStack()->endMacro();
			}
		}
	}
}

void QETDiagramEditor::moveDiagramDown(const QList<Diagram *> &diagrams) {
	if (diagrams.isEmpty()) return;
	QList<Diagram *> safeDiagrams = diagrams;
	if (QETProject *diagram_project = safeDiagrams.first()->project()) {
		if (!diagram_project->isReadOnly()) {
			if (ProjectView *project_view = findProject(diagram_project)) {
				// Backward loop for moving down
				diagram_project->undoStack()->beginMacro(tr("Move the sheets"));
				for (int i = safeDiagrams.size() - 1; i >= 0; --i) {
					project_view->moveDiagramDown(safeDiagrams.at(i));
					QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
				}
				diagram_project->undoStack()->endMacro();
			}
		}
	}
}

void QETDiagramEditor::moveDiagramUpTop(const QList<Diagram *> &diagrams) {
	if (diagrams.isEmpty()) return;
	QList<Diagram *> safeDiagrams = diagrams;
	if (QETProject *diagram_project = safeDiagrams.first()->project()) {
		if (!diagram_project->isReadOnly()) {
			if (ProjectView *project_view = findProject(diagram_project)) {
				// Backward loop to preserve relative order of the selected items when moving to top
				diagram_project->undoStack()->beginMacro(tr("Move the sheets"));
				for (int i = safeDiagrams.size() - 1; i >= 0; --i) {
					project_view->moveDiagramUpTop(safeDiagrams.at(i));
					QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
				}
				diagram_project->undoStack()->endMacro();
			}
		}
	}
}

void QETDiagramEditor::moveDiagramUpx10(const QList<Diagram *> &diagrams) {
	if (diagrams.isEmpty()) return;
	QList<Diagram *> safeDiagrams = diagrams;
	if (QETProject *diagram_project = safeDiagrams.first()->project()) {
		if (!diagram_project->isReadOnly()) {
			if (ProjectView *project_view = findProject(diagram_project)) {
				// Forward loop for moving up
				diagram_project->undoStack()->beginMacro(tr("Move the sheets"));
				for (int i = 0; i < safeDiagrams.size(); ++i) {
					project_view->moveDiagramUpx10(safeDiagrams.at(i));
					QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
				}
				diagram_project->undoStack()->endMacro();
			}
		}
	}
}

void QETDiagramEditor::moveDiagramDownx10(const QList<Diagram *> &diagrams) {
	if (diagrams.isEmpty()) return;
	QList<Diagram *> safeDiagrams = diagrams;
	if (QETProject *diagram_project = safeDiagrams.first()->project()) {
		if (!diagram_project->isReadOnly()) {
			if (ProjectView *project_view = findProject(diagram_project)) {
				// Backward loop for moving down
				diagram_project->undoStack()->beginMacro(tr("Move the sheets"));
				for (int i = safeDiagrams.size() - 1; i >= 0; --i) {
					project_view->moveDiagramDownx10(safeDiagrams.at(i));
					QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
				}
				diagram_project->undoStack()->endMacro();
			}
		}
	}
}

void QETDiagramEditor::moveDiagramUpx100(const QList<Diagram *> &diagrams) {
	if (diagrams.isEmpty()) return;
	QList<Diagram *> safeDiagrams = diagrams;
	if (QETProject *diagram_project = safeDiagrams.first()->project()) {
		if (!diagram_project->isReadOnly()) {
			if (ProjectView *project_view = findProject(diagram_project)) {
				// Forward loop for moving up
				diagram_project->undoStack()->beginMacro(tr("Move the sheets"));
				for (int i = 0; i < safeDiagrams.size(); ++i) {
					project_view->moveDiagramUpx100(safeDiagrams.at(i));
					QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
				}
				diagram_project->undoStack()->endMacro();
			}
		}
	}
}

void QETDiagramEditor::moveDiagramDownx100(const QList<Diagram *> &diagrams) {
	if (diagrams.isEmpty()) return;
	QList<Diagram *> safeDiagrams = diagrams;
	if (QETProject *diagram_project = safeDiagrams.first()->project()) {
		if (!diagram_project->isReadOnly()) {
			if (ProjectView *project_view = findProject(diagram_project)) {
				// Backward loop for moving down
				diagram_project->undoStack()->beginMacro(tr("Move the sheets"));
				for (int i = safeDiagrams.size() - 1; i >= 0; --i) {
					project_view->moveDiagramDownx100(safeDiagrams.at(i));
					QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
				}
				diagram_project->undoStack()->endMacro();
			}
		}
	}
}

void QETDiagramEditor::reloadOldElementPanel()
{
	pa->reloadAndFilter();
}

/**
	Supprime le schema courant du projet courant
*/
void QETDiagramEditor::removeDiagramFromProject()
{
	if (ProjectView *current_project = currentProjectView()) {
		if (DiagramView *current_diagram = current_project -> currentDiagram()) {
			current_project -> removeDiagram(current_diagram);
		}
	}
}

/**
	@brief QETDiagramEditor::diagramWasAdded
	Manage the adding of diagram view in a project
	@param dv : added diagram view
*/
void QETDiagramEditor::diagramWasAdded(DiagramView *dv)
{
	connect(dv->diagram(),
		&QGraphicsScene::selectionChanged,
		this,
		&QETDiagramEditor::selectionChanged,
		Qt::DirectConnection);
		//Grouping leaves the selection as it is, so without this Group
		//and Ungroup would keep the state from before (#1144)
	connect(dv->diagram(),
		&Diagram::itemGroupChanged,
		this,
		&QETDiagramEditor::slot_updateComplexActions);
	connect(dv, &DiagramView::modeChanged, this, &QETDiagramEditor::slot_updateModeActions);
	connect(dv, &DiagramView::elementPlacementStarted, this, &QETDiagramEditor::rememberPlacedElement);
	connect(dv, &DiagramView::partPlacementStarted, this, &QETDiagramEditor::rememberPlacedPart);
	connect(dv, &DiagramView::zoomChanged, this, &QETDiagramEditor::updateZoomLabel);
	connect(dv, &DiagramView::pointedItemChanged, this, &QETDiagramEditor::updateItemInfo);
}

/**
	@brief QETDiagramEditor::updateItemInfo
	Say in the status bar what the mouse points at on the folio shown, or
	else what is selected on it: a symbol, a text of a symbol, a free
	text, a shape... which are hard to tell apart on the folio.
*/
void QETDiagramEditor::updateItemInfo()
{
	if (!m_item_info_label)
		return;
	DiagramView *dv = currentDiagramView();
	QString text;
	if (dv) {
		text = dv->pointedItemDescription();
		if (text.isEmpty() && dv->diagram())
			text = ItemDescription::ofSelection(dv->diagram()->selectedItems());
	}
	m_item_info_label->setText(text);
}

/**
	@brief QETDiagramEditor::updateZoomLabel
	Show the zoom of the folio on screen in the status bar, nothing when
	no folio is shown.
*/
void QETDiagramEditor::updateZoomLabel()
{
	if (!m_zoom_button)
		return;
	DiagramView *dv = currentDiagramView();
		//Four digits, not rounded to a whole percent: the grid's cutoff
		//(Settings > General) compares the exact zoom, so 77.6 % shows as
		//such, not as 78 %
	m_zoom_button->setText(dv ? tr("Zoom %1 %").arg(QLocale().toString(dv->transform().m11() * 100, 'g', 4))
				 : QString());
}

/**
	@brief QETDiagramEditor::findElementInPanel
	Find the item for location in the element panel
	@param location
*/
void QETDiagramEditor::findElementInPanel(const ElementsLocation &location)
{
	m_element_collection_widget->setCurrentLocation(location);
}

/**
	Show the error message contained in \a result.
*/
void QETDiagramEditor::showError(const QETResult &result)
{
	if (result.isOk()) return;
	showError(result.errorMessage());
}

/**
	Show the \a error message.
*/
void QETDiagramEditor::showError(const QString &error)
{
	if (error.isEmpty()) return;
	QET::QetMessageBox::critical(this, tr("Error", "message box title"), error);
}

/**
	@brief QETDiagramEditor::subWindowActivated
	Slot used to update menu and undo stack when subwindows of MDIarea was activated
	@param subWindows
*/
void QETDiagramEditor::subWindowActivated(QMdiSubWindow *subWindows)
{
	Q_UNUSED(subWindows)

	slot_updateActions();
	slot_updateWindowsMenu();
	emit syncElementsPanel();
	updateUsageTrackersActiveState();
	updateWindowModifiedState();
	if (m_device_navigator_dock && m_device_navigator_dock->isVisible()) {
		m_device_navigator_dock->setProject(currentProject());
	}
	if (m_check_panel_dock && m_check_panel_dock->isVisible()) {
		m_check_panel_dock->setProject(currentProject());
	}
	updateCabinetLayoutDock();
	updateLiveCheck();
}

/**
	@brief QETDiagramEditor::updateUsageTrackersActiveState
	Mark the currently active project's usage tracker (time spent on this
	project) as active, and every other opened project's tracker as
	inactive. Called whenever the current MDI subwindow changes.

	Known limitation: this only accounts for tab switches within this
	QETDiagramEditor window. If the same project were ever shown as the
	active tab in two different windows at once, its tracked time could be
	double-counted -- today QETApp only ever gives a project one ProjectView,
	so this doesn't happen in practice.
*/
void QETDiagramEditor::updateUsageTrackersActiveState()
{
	QETProject *active_project = currentProject();
	const QList<ProjectView *> project_views = openedProjects();
	for (ProjectView *project_view : project_views) {
		if (QETProject *project = project_view->project()) {
			project->projectPropertiesHandler().usageTracker().setActive(project == active_project);
		}
	}
}

/**
	@brief QETDiagramEditor::updateWindowModifiedState
	Reflect the currently active project's unsaved-changes state in the
	main window's title and native "document modified" indicator (e.g.
	the dot in the close button on macOS). Called whenever the active
	project changes, or whenever the active project's own modified state
	changes.

	The window title's "[*]" placeholder is Qt's own convention: combined
	with setWindowModified(), it lets each platform render the modified
	indicator its own way (or not at all, on platforms without one)
	without QET having to draw anything itself.
*/
void QETDiagramEditor::updateWindowModifiedState()
{
	if (QETProject *project = currentProject()) {
		setWindowTitle(QString("%1[*] - %2").arg(
			project->pathNameTitle(),
			tr("QElectroTech", "window title")));
		setWindowModified(project->projectWasModified());
	} else {
		setWindowTitle(tr("QElectroTech", "window title"));
		setWindowModified(false);
	}
}

/**
	@brief QETDiagramEditor::selectionChanged
	This slot is called when a diagram selection was changed.
*/
void QETDiagramEditor::selectionChanged()
{
	slot_updateComplexActions();

	DiagramView *dv = currentDiagramView();
	if (dv && dv->diagram())
		m_selection_properties_editor->setDiagram(dv->diagram());
	updateItemInfo();
}


/**
	@brief QETDiagramEditor::insertElementFromCollection
	Place @a location on the current folio using the interactive placement
	mode -- the same mode a drag and drop ends in, entered without the drag.
	@param location
*/
void QETDiagramEditor::insertElementFromCollection(const ElementsLocation &location)
{
	DiagramView *dv = currentDiagramView();
	if (dv && dv->startElementPlacement(location, dv->defaultPlacementPos())) {
		return;
	}

		//Nowhere to place it: no folio open, or a read-only project. Do what
		//a double click did before it placed, rather than nothing.
	m_element_collection_widget->editLocation(location);
}

/**
	@brief QETDiagramEditor::placePart
	Place @a part, of the materials lists, on the current folio: the symbol
	of its device type follows the mouse.
	@param part
*/
void QETDiagramEditor::placePart(const MaterialRecord &part)
{
	if (DiagramView *dv = currentDiagramView()) {
		dv->startPartPlacement(part, dv->defaultPlacementPos());
	} else {
		QET::QetMessageBox::information(this, tr("Place on drawing"),
			tr("Open a folio to place parts on."));
	}
}

/**
	@brief QETDiagramEditor::placeConnectionSymbol
	Place the symbol chosen for @a kind (ConnectionSymbols::Kind) on the
	current folio, as a symbol taken from the collection is placed: it
	follows the mouse.
*/
void QETDiagramEditor::placeConnectionSymbol(int kind)
{
	const auto k = static_cast<ConnectionSymbols::Kind>(kind);
	const ElementsLocation location = ConnectionSymbols::location(k);
	if (!location.exist()) {
		QET::QetMessageBox::information(this, ConnectionSymbols::title(k),
			tr("No symbol is chosen for this button. Highlight one in the collection, "
			   "then choose \"Use the symbol highlighted in the collection\" from the "
			   "arrow beside the button."));
		return;
	}
	DiagramView *dv = currentDiagramView();
	if (dv)
		dv->startElementPlacement(location, dv->defaultPlacementPos());
}

/**
	@brief QETDiagramEditor::updateConnectionAction
	Show on the button of @a kind the symbol it places, its icon and name.
*/
void QETDiagramEditor::updateConnectionAction(int kind)
{
	QAction *action = m_connection_actions.value(kind);
	if (!action)
		return;
	const auto k = static_cast<ConnectionSymbols::Kind>(kind);
	const ElementsLocation location = ConnectionSymbols::location(k);
	const bool chosen = location.exist();
	QIcon icon = chosen ? location.icon() : QET::Icons::ElementNew;
	if (chosen && !icon.isNull() && QET::Palette::isDark(palette()))
	{
		QIcon adapted;
		const QList<QSize> sizes = icon.availableSizes();
		if (!sizes.isEmpty()) {
			for (const QSize &sz : sizes)
				adapted.addPixmap(QET::Palette::forPalette(icon.pixmap(sz), palette()));
		} else {
			adapted.addPixmap(QET::Palette::forPalette(icon.pixmap(32, 32), palette()));
		}
		if (!adapted.isNull())
			icon = adapted;
	}
	action->setIcon(icon);
	const QString tip = chosen
		? tr("%1: place \"%2\". The arrow beside it chooses the symbol.").arg(ConnectionSymbols::title(k), location.name())
		: tr("%1: no symbol chosen yet. The arrow beside it chooses one.").arg(ConnectionSymbols::title(k));
	action->setToolTip(tip);
	action->setStatusTip(tip);
}

/**
	@brief QETDiagramEditor::rememberPlacedElement
	Remember @a location for "insert last element". Connected to every view,
	so an element placed by drag and drop counts as well as one placed from
	the collection without a drag. Macros never reach here: the view does not
	report them, since re-entering their placement mode from a shortcut has
	not been thought through.
	@param location
*/
void QETDiagramEditor::rememberPlacedElement(const ElementsLocation &location)
{
	m_last_inserted_part.reset();
	m_last_inserted_element = location;
	m_insert_last_element->setEnabled(true);
	setLastCommand(m_insert_last_element);
}

/**
	@brief QETDiagramEditor::rememberPlacedPart
	As rememberPlacedElement(), for a part of the materials lists: it is
	placed again as that part.
	@param part
*/
void QETDiagramEditor::rememberPlacedPart(const MaterialRecord &part)
{
	m_last_inserted_part = std::make_unique<MaterialRecord>(part);
	m_insert_last_element->setEnabled(true);
	setLastCommand(m_insert_last_element);
}

/**
	@brief QETDiagramEditor::setLastCommand
	Remember @a action as the command Enter repeats, and name it in the
	Édition menu entry so it is clear what will happen.
*/
void QETDiagramEditor::setLastCommand(QAction *action)
{
	m_last_command = action;
	m_repeat_last_command->setText(
		action == m_insert_last_element
		? tr("Repeat: insert \"%1\"").arg(m_last_inserted_part
			? PartSearch::partNumber(*m_last_inserted_part) : m_last_inserted_element.name())
		: tr("Repeat: %1").arg(action->text().remove(QLatin1Char('&'))));
	slot_updateActions();
}

/**
	@brief QETDiagramEditor::repeatLastCommand
	Run the last drawing or placing command again -- a line, a text field,
	the last element -- as Enter does in SolidWorks.
	@return true if a command was run
*/
bool QETDiagramEditor::repeatLastCommand()
{
	if (!m_last_command || !m_repeat_last_command->isEnabled()) {
		return false;
	}
		//A tool that is still on would be switched off by triggering it
	if (m_last_command->isCheckable() && m_last_command->isChecked()) {
		return false;
	}
	m_last_command->trigger();
	return true;
}

/**
	@brief QETDiagramEditor::insertLastElement
	Re-enter placement mode with the element placed most recently, so a run of
	the same symbol can be dropped without returning to the collection.
*/
void QETDiagramEditor::insertLastElement()
{
	if (m_last_inserted_part) {
			//Placing it sets it anew
		const MaterialRecord part = *m_last_inserted_part;
		placePart(part);
		return;
	}
	if (!m_last_inserted_element.isElement()
	    || !m_last_inserted_element.exist()) {
		return;
	}
	insertElementFromCollection(m_last_inserted_element);
}

/**
	@brief QETDiagramEditor::elementPicker
	@return the element picker, built on first use: most sessions never open
	it, and it holds a list view and a model of its own.
*/
ElementPickerPopup *QETDiagramEditor::elementPicker()
{
	if (!m_element_picker)
	{
		m_element_picker = new ElementPickerPopup(m_element_collection_widget,
							  this);
		connect(m_element_picker, &ElementPickerPopup::elementChosen,
			this, &QETDiagramEditor::insertElementFromCollection);
		connect(m_element_picker, &ElementPickerPopup::partChosen,
			this, &QETDiagramEditor::placePart);
	}
	return m_element_picker;
}

/**
	@brief QETDiagramEditor::showElementPicker
	Open the element picker where the mouse is.
*/
void QETDiagramEditor::showElementPicker()
{
	if (!currentDiagramView()) {
		return;
	}

	elementPicker()->popUpAt(QCursor::pos());
}

/**
	@brief QETDiagramEditor::showShortcutBar
	Open the element picker where the mouse is, with a row of commands above
	it chosen by what is selected: the folio's commands with nothing
	selected, conductor commands when only conductors are, and selection
	commands otherwise. The commands are ShortcutManager ids, listed in
	ShortcutBarSettings and editable in the configuration dialog.
*/
void QETDiagramEditor::showShortcutBar()
{
	DiagramView *dv = currentDiagramView();
	if (!dv) {
		return;
	}

	const ShortcutBarSettings::Context context =
		ShortcutBarSettings::contextFor(dv->diagram()->selectedItems());

	elementPicker()->popUpShortcutBar(QCursor::pos(), context);
}

/**
	@brief QETDiagramEditor::generateTerminalBlock
*/
void QETDiagramEditor::generateTerminalBlock()
{
#ifdef TODO_LIST
#	pragma message("@TODO Merge 'qet_tb_generator' code in to Qet")
#	pragma message("https://github.com/qelectrotech/qet_tb_generator")
#endif

#if QT_CONFIG(process)
	bool success = false;
	QList<QString> exeList;
	QProcess *process = new QProcess(qApp);

#if defined(Q_OS_WIN32) || defined(Q_OS_WIN64)
	exeList << (QETApp::dataDir() + "/binary/qet_tb_generator.exe")
			<< (QDir::currentPath() + "/qet_tb_generator.exe")
			<< QStandardPaths::findExecutable("qet_tb_generator.exe")
			<< "qet_tb_generator.exe"
			<< "qet_tb_generator";    // from original code: missing ".exe" ???
#elif  defined(Q_OS_MACOS)
	exeList << (QETApp::dataDir() + "/binary/qet_tb_generator")
			<< (QDir::currentPath() + "/qet_tb_generator")
			<< QStandardPaths::findExecutable("qet_tb_generator")
			<< (QDir::homePath() + "/.qet/qet_tb_generator.app")
			<< "/Library/Frameworks/Python.framework/Versions/3.11/bin/qet_tb_generator";
#else
	exeList << (QETApp::dataDir() + "/binary/qet_tb_generator")
			<< (QDir::currentPath() + "/qet_tb_generator")
			<< (QDir::homePath() + "/.qet/qet_tb_generator")
			<< QStandardPaths::findExecutable("qet_tb_generator")
			<< "qet_tb_generator";
#endif

		// If launched under control:
		//connect(process, SIGNAL(errorOcurred(int error)), this, SLOT(slot_generateTerminalBlock_error()));
		//process->start("qet_tb_generator");

	qInfo() << " project to use for qet_tb_generator: "
			<< (QETDiagramEditor::currentProjectView()->project()->filePath());

	if (openedProjects().count()) {
		foreach(QString exe, exeList) {
			if ((success == false) && exe.length() && QFile::exists(exe)) {
				success = process->startDetached(exe, {(QETDiagramEditor::currentProjectView()->project()->filePath())});
			}
			if (success == true) {
				qInfo() << " qet_tb_generator found here:" << exe;
				break;
			} else {
				qInfo() << " qet_tb_generator not found :" << exe;
			}
		}
	} else {
		qInfo() << "No project loaded - no need to start \"qet_tb_generator\"";
	}
	process->close();

#if defined(Q_OS_WIN32) || defined(Q_OS_WIN64)
	QString message=QObject::tr(
		"To install the plugin qet_tb_generator"
		"<br>Visit :"
		"<br>"
		"<a href='https://pypi.python.org/pypi/qet-tb-generator'>qet-tb-generator</a>"
		"<br>Requires python 3.5 or above."
		"<br><B><U> First install on Windows</B></U>"
		"<br>1. Install, if required, python 3.5 or above"
		"<br> Visit :"
		"<br>"
		"<a href='https://www.python.org/downloads/'>python.org</a>"
		"<br>2. pip install qet_tb_generator"
		"<br><B><U> Update on Windows</B></U>"
		"<br>python -m pip install --upgrade qet_tb_generator"
		"<br>"
		">>user could launch in a terminal this script in this directory"
		"<br>"
		" C:\\users\\XXXX\\AppData\\Local\\Programs\\Python\\Python36-32\\Scripts   "
		"<br>");
#elif defined(Q_OS_MACOS)
	QString message=QObject::tr(
		"To install the plugin qet_tb_generator"
		"<br>Visit  :"
		"<br>"
		"<a href='https://pypi.python.org/pypi/qet-tb-generator'>qet-tb-generator</a>"
		"<br><B><U> First install on macOSX</B></U>"
		"<br>1. Install, if required, python 3.11 bundle only, "
		"<a href='https://www.python.org/ftp/python/3.11.2/python-3.11.2-macos11.pkg'>python-3.11.2-macos11.pkg</a>"
		"<br>2 Run Profile.command script"
		"<br>"
		"because program use hardcoded PATH for localise qet-tb-generator plugin "
		"<br> Visit :"
		"<br>"
		"<a href='https://qelectrotech.org/forum/viewtopic.php?pid=5674#p5674'>howto</a>"
		"<br>2. pip3 install qet_tb_generator"
		"<br><B><U> Update on macOSX</B></U>"
		"<br> pip3 install --upgrade qet_tb_generator"
		"<br>");
#else
	QString message=QObject::tr(
		"To install the plugin qet_tb_generator"
		"<br>Visit :"
		"<br>"
		"<a href='https://pypi.python.org/pypi/qet-tb-generator'>qet-tb-generator</a>"
		"<br>"
		"<br>Requires python 3.5 or above."
		"<br>"
		"<br><B><U> First install on Linux</B>""</U>"
		"<br>1. check you have pip3 installed: pip3 --version"
		"<br>If not install with: sudo apt-get install python3-pip"
		"<br>2. Install the program: sudo pip3 install qet_tb_generator"
		"<br>3. Run the program: qet_tb_generator"
		"<br>"
		"<br><B>""<U> Update on Linux</B>""</U>"
		"<br>sudo pip3 install --upgrade qet_tb_generator"
		"<br>");
#endif
	if ( !success ) {
		QMessageBox::warning(nullptr,
							 QObject::tr("Error launching qet_tb_generator plugin"),
							 message);
	}
#endif
}

/**
 * @brief QETDiagramEditor::slot_terminalNumbering
 * Opens the dialog for automatic terminal numbering and applies the generated undo command.
 */
void QETDiagramEditor::slot_terminalNumbering() {
	QETProject *project = currentProject();
	if (!project) return;

	TerminalNumberingDialog dialog(this, project);
	if (dialog.exec() == QDialog::Accepted) {
		// Fetch the generated undo command from the dialog logic
		QUndoCommand *macro = dialog.getUndoCommand(project);

		// If changes were made, push them to the global undo stack
		if (macro) {
			undo_group.activeStack()->push(macro);
		}
	}
}

/**
 * @brief QETDiagramEditor::slot_cableNumbering
 * Opens the window holding the numbering rule of the project's cables
 * and the button which numbers every one of them again. The window
 * writes the project and pushes its own undo step itself, so nothing
 * is done with its result here beyond letting it work.
 */
void QETDiagramEditor::slot_cableNumbering() {
	QETProject *project = currentProject();
	if (!project) return;

	CableNumberingDialog dialog(project, this);
	dialog.exec();
}

/**
	@brief QETDiagramEditor::slot_reloadElementDrawings
	Redraw every placed element of the current project from its current
	definition (bugtracker #802): a symbol edited and saved after being
	placed keeps showing its old drawing otherwise, until the whole project
	is closed and reopened.

	Purely visual and not undoable, the way pressing a "refresh" button
	would be: nothing is pushed on the undo stack and the project is not
	marked as modified. A new size or hotspot is taken over -- the element
	editor recomputes both on every save -- but elements whose terminals
	changed are skipped and listed: they must be removed and re-inserted,
	which deletes the conductors already connected to them.
*/
void QETDiagramEditor::slot_reloadElementDrawings() {
	QETProject *project = currentProject();
	if (!project) return;

	reloadElementDrawings(project, true, tr("Reload element drawings"), QString());
}

/**
	@brief QETDiagramEditor::slot_resetSymbolTexts
	Lay the texts of the selected symbols, or with none selected of every
	symbol of the project, out as their symbol does (ResetSymbolTextsCommand).
	One undo step.
*/
void QETDiagramEditor::slot_resetSymbolTexts() {
	QETProject *project = currentProject();
	if (!project) return;

	QList<Element *> elements;
	if (DiagramView *dv = currentDiagramView())
		for (QGraphicsItem *item : dv->diagram()->selectedItems())
			if (item->type() == Element::Type)
				elements << static_cast<Element *>(item);
	const bool whole_project = elements.isEmpty();
	if (whole_project)
		for (Diagram *diagram : project->diagrams())
			elements << diagram->elements();

	auto *command = new ResetSymbolTextsCommand(elements);
	const QString title = tr("Lay out the symbol texts as in the symbol");
	if (!command->count()) {
		delete command;
		QET::QetMessageBox::information(this, title,
			tr("Every symbol text already lies where its symbol places it."));
		return;
	}
	if (whole_project && QET::QetMessageBox::question(this, title,
			tr("%n texts of the project's symbols lie elsewhere than their symbol places them. Lay them out as in the symbol?", "", command->count()),
			QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes) {
		delete command;
		return;
	}
	project->undoStack()->push(command);
}

/**
	@brief QETDiagramEditor::slot_updateElementsFromCollections
	Replace each embedded element of the current project by the element it
	was taken from, when that one changed in its collection since: placing
	an element again from the collection reuses the embedded copy as long as
	both carry the same uuid, so an edited symbol never reaches a project.

	The changed elements are listed and replaced only once the user agrees.
	Placed elements are then redrawn, taking over a new size or hotspot;
	those whose terminals changed keep their old drawing and are listed.
	Not undoable, like importing a newer element over an embedded one.
*/
void QETDiagramEditor::slot_updateElementsFromCollections() {
	QETProject *project = currentProject();
	if (!project) return;

	const QString title = tr("Update elements from the collections");
	const QList<QETProject::OutdatedElement> outdated = project->outdatedElements();
	if (outdated.isEmpty())
	{
		QET::QetMessageBox::information(
			this, title,
			tr("Every element of the project matches the collection it was taken from."));
		return;
	}

	QStringList names;
	for (const QETProject::OutdatedElement &element : outdated)
		names << element.source.toString();

	QMessageBox question(QMessageBox::Question, title,
						 tr("%n elements of the project differ from the collection "
							"they were taken from. Replace them with the version "
							"of the collection?", "", outdated.size())
						 % QStringLiteral("\n\n")
						 % (Element::updateFollowsMovedOrigin()
							? tr("Placed elements are redrawn and keep their conductors, "
								 "as long as their terminals have not moved or moved "
								 "all together with the insertion point: such an element "
								 "is moved back so its terminals stay where they are. "
								 "This action cannot be undone.")
							: tr("Placed elements are redrawn and keep their conductors, "
								 "as long as their terminals have not moved. This "
								 "action cannot be undone.")),
						 QMessageBox::Yes | QMessageBox::Cancel, this);
	question.setDetailedText(names.join(QLatin1Char('\n')));
	if (question.exec() != QMessageBox::Yes) return;

	const bool follow = Element::updateFollowsMovedOrigin();
	for (const QETProject::OutdatedElement &element : outdated)
		project->updateElement(element, follow);
	project->setModified(true);

	reloadElementDrawings(project, true, title,
						  tr("%n elements updated.", "", outdated.size()), follow);
}

/**
	@brief QETDiagramEditor::reloadElementDrawings
	Redraw every placed element of @p project from its current definition
	and report the result.
	@param project : the project to redraw
	@param adopt_frame : take over a changed size and hotspot
	(see Element::reloadPicture())
	@param title : title of the report
	@param intro : first line of the report, may be empty
	@param follow_moved_origin : move an element whose terminals all moved
	with its insertion point, so they stay where they are, and redraw it
	(see Element::followMovedOrigin())
*/
void QETDiagramEditor::reloadElementDrawings(QETProject *project,
											 bool adopt_frame,
											 const QString &title,
											 const QString &intro,
											 bool follow_moved_origin) {
	QList<Element *> elements;
	QSet<QString> dropped_locations;
	for (Diagram *diagram : project->diagrams())
	{
		DiagramContent content(diagram, false);
		for (Element *elmt : content.m_elements)
		{
			elements << elmt;
			const QString key = elmt->location().toString();
			if (!dropped_locations.contains(key))
			{
				ElementPictureFactory::instance()->dropCache(elmt->location());
				dropped_locations.insert(key);
			}
		}
	}

	int reloaded = 0;
	int unavailable = 0;
	int moved = 0;
	QStringList geometry_changed;
	for (Element *elmt : elements)
	{
		Element::ReloadPictureResult result = elmt->reloadPicture(adopt_frame);
		if (result == Element::ReloadPictureResult::GeometryChanged
			&& follow_moved_origin && elmt->followMovedOrigin())
		{
			result = elmt->reloadPicture(adopt_frame);
			if (result == Element::ReloadPictureResult::Reloaded)
				++moved;
		}
		switch (result)
		{
			case Element::ReloadPictureResult::Reloaded:
				++reloaded;
				break;
			case Element::ReloadPictureResult::Unavailable:
				++unavailable;
				break;
			case Element::ReloadPictureResult::GeometryChanged:
			{
				const Diagram *diagram = elmt->diagram();
				const QString folio = diagram
						? tr("sheet %1").arg(project->folioIndex(diagram) + 1)
						: QString();
				geometry_changed << QStringLiteral("%1 (%2)").arg(elmt->name(), folio);
				break;
			}
		}
	}

	QString message = tr("%n elements redrawn.", "", reloaded);
	if (moved)
		message += QStringLiteral(" ")
				% tr("%n of them moved with their insertion point: their terminals "
					 "and conductors stayed where they were.", "", moved);
	if (!intro.isEmpty())
		message = intro % QStringLiteral("\n") % message;

	if (unavailable) {
		message += QStringLiteral("\n\n")
				% tr("%n elements for which no definition could be found or which "
					  "were illegible: their current design has been retained.", "", unavailable);
	}

	if (geometry_changed.isEmpty())
	{
		QET::QetMessageBox::information(this, title, message);
		return;
	}

	message += QStringLiteral("\n\n")
			% (adopt_frame
			   ? tr("%n elements not redrawn: their terminals have changed (a "
					"terminal was added, removed or moved).",
					"", geometry_changed.size())
			   : tr("%n elements not redrawn: their size, grip point or terminals have "
					"changed (a terminal was added, removed or moved).",
					"", geometry_changed.size()))
			% QStringLiteral("\n\n")
			% tr("To update them, they must be deleted then reinserted. Warning: "
				  "this operation removes the conductors already connected to these "
				  "elements, which will need to be redrawn.");

		//The full list goes in the expandable, scrollable details area
		//so the dialog stays readable on large projects.
	QMessageBox box(QMessageBox::Warning,
					title,
					message,
					QMessageBox::Ok,
					this);
	box.setDetailedText(geometry_changed.join(QLatin1Char('\n')));
	box.exec();
}

#ifdef QET_HAS_SCRIPTING
/**
	@brief QETDiagramEditor::slot_runScript
	Run a JavaScript macro against the current project (bugtracker #162).
	See QetScriptApi for what a script can do -- read-mostly: folio/element/
	conductor counts and the same export operations the --export-* CLI
	flags provide. Export/save calls inside the script act on this
	project's file on disk, so unsaved edits in the open editor are not
	visible to the script; save first if that matters.
*/
void QETDiagramEditor::slot_runScript() {
	QETProject *project = currentProject();
	if (!project) return;

	if (!ensureScriptingEnabled(tr("Run a script"))) return;

	const QString script_path = QFileDialog::getOpenFileName(
		this,
		tr("Run a script"),
		QETApp::lastFileDir(QString()),
		tr("JavaScript scripts (*.js);;All files (*)")
	);
	if (script_path.isEmpty()) return;
	QETApp::rememberFileDir(script_path);

	QetScripting::runOnProject(script_path, project, currentDiagramView());
}

/**
	@brief QETDiagramEditor::ensureScriptingEnabled
	@return true if scripts may run, asking to switch them on if they are
	off. Shared by "Run a script..." and the stored script buttons, so
	there is one prompt to keep right.
*/
bool QETDiagramEditor::ensureScriptingEnabled(const QString &title)
{
	// Scripting is off until somebody says otherwise, so the first use has
	// to ask. Asking here rather than greying the action out keeps the
	// feature discoverable: a disabled menu entry tells a user that
	// something exists and nothing about how to have it.
	if (!QetSettings::scriptingEnabled()) {
		const QMessageBox::StandardButton answer = QET::QetMessageBox::question(
			this,
			title,
			tr("Scripts are disabled.\n"
			   "\n"
			   "A script runs with your permissions: it can read and "
			   "modify the open project and write files. Only run "
			   "scripts whose origin you know.\n"
			   "\n"
			   "Enable scripts? This setting can be changed in "
			   "Configure QElectroTech > General > Projects."),
			QMessageBox::Yes | QMessageBox::Cancel,
			QMessageBox::Cancel);
		if (answer != QMessageBox::Yes) {
			return false;
		}
		QetSettings::setScriptingEnabled(true);
	}
	return true;
}

/**
	@brief QETDiagramEditor::runStoredScript
	Run the stored script at @a path on the current project, as one undo
	step named after the script. The file is read again on every run, so
	an edit to it takes effect on the next click.
*/
void QETDiagramEditor::runStoredScript(const QString &path, const QString &name)
{
	QETProject *project = currentProject();
	if (!project) return;
	if (!ensureScriptingEnabled(name)) return;
	QetScripting::runOnProject(path, project, currentDiagramView(), name);
}

/**
	@brief QETDiagramEditor::rebuildScriptActions
	One action per stored script, in the Projet > Scripts menu and on the
	Scripts toolbar, registered with ShortcutManager under
	diagrameditor.script.<file name>: that one registration is what lists
	it in the shortcut settings, the shortcut bar (S) and command search.
	Rebuilt from scratch whenever the scripts folder changes.
*/
void QETDiagramEditor::rebuildScriptActions()
{
	for (QAction *action : std::as_const(m_script_actions)) {
		ShortcutManager::instance().unregisterAction(
			action, action->property("qet_script_action_id").toString());
		delete action;
	}
	m_script_actions.clear();
	m_scripts_menu->clear();
	m_scripts_tool_bar->clear();

	const ScriptLibrary &library = ScriptLibrary::instance();
	for (const ScriptLibrary::Script &script : library.scripts()) {
		const ScriptHeader &h = script.header;
		auto *action = new QAction(ScriptLibrary::icon(script), h.name, this);
		action->setStatusTip(h.tooltip);
		action->setToolTip(h.tooltip.isEmpty() ? h.name : h.name + QLatin1Char('\n') + h.tooltip);
		action->setProperty("qet_script_action_id", ScriptLibrary::actionId(h.id));
		action->setProperty("qet_script_context", h.context);
		connect(action, &QAction::triggered, this, [this, path = script.path, name = h.name]() {
			runStoredScript(path, name);
		});
		ShortcutManager::instance().registerAction(action, ScriptLibrary::actionId(h.id),
							   tr("Scripts"),
							   QKeySequence::fromString(h.shortcut));
		m_scripts_menu->addAction(action);
		m_scripts_tool_bar->addAction(action);
		m_script_actions << action;
	}

		//A script with a header that cannot be used gets no button: say
		//which file and why, where its author will look for the button.
	const QStringList errors = library.errors();
	if (!errors.isEmpty()) {
		m_scripts_menu->addSeparator();
		for (const QString &error : errors) {
			QAction *ignored = m_scripts_menu->addAction(QET::Icons::DialogInformation,
								     tr("Ignored: %1").arg(error));
			ignored->setEnabled(false);
		}
	}

	m_scripts_menu->addSeparator();
	m_scripts_menu->addAction(m_record_macro);
	m_scripts_menu->addAction(m_manage_scripts);
	m_scripts_menu->addAction(m_run_script);
	m_scripts_menu->addAction(m_open_scripts_folder);

		//Show the toolbar when the first script arrives, hide it when the
		//last one goes; in between it is the user's to show or hide.
	const bool has_scripts = !m_script_actions.isEmpty();
	if (has_scripts != m_had_scripts) m_scripts_tool_bar->setVisible(has_scripts);
	m_had_scripts = has_scripts;

	rebuildToolBars();
	updateScriptActions();
}

/**
	@brief QETDiagramEditor::setUpMacroRecorder
	While recording: the action checked, and "● Enregistrement : N étapes"
	with Arrêter on the status bar. At the end, where it was saved and the
	request to paste into the assistant.
*/
void QETDiagramEditor::setUpMacroRecorder()
{
	auto *box = new QWidget(this);
	auto *layout = new QHBoxLayout(box);
	layout->setContentsMargins(0, 0, 0, 0);
	auto *label = new QLabel(box);
	label->setStyleSheet(QStringLiteral("color: #d03030; font-weight: bold"));
	auto *stop = new QToolButton(box);
	stop->setText(tr("Stop"));
	stop->setToolTip(tr("Stop recording the macro"));
	layout->addWidget(label);
	layout->addWidget(stop);
	statusBar()->addPermanentWidget(box);
	box->hide();
	connect(stop, &QToolButton::clicked, this, []() { MacroRecorder::instance().stop(); });

	connect(&MacroRecorder::instance(), &MacroRecorder::stateChanged, box,
		[this, box, label](bool recording, int steps) {
		box->setVisible(recording);
		label->setText(tr("● Recording: %n steps", nullptr, steps));
		const QSignalBlocker blocker(m_record_macro);
		m_record_macro->setChecked(recording);
		updateScriptActions();
	});
	connect(&MacroRecorder::instance(), &MacroRecorder::finished, this,
		[this](const QJsonObject &recording, QETDiagramEditor *editor) {
		if (editor == this) macroRecorded(recording);
	});
}

void QETDiagramEditor::macroRecorded(const QJsonObject &recording)
{
	const int steps = recording.value(QStringLiteral("steps")).toArray().size();
	const QString dir = recording.value(QStringLiteral("folder")).toString();
	QMessageBox box(QMessageBox::Information, tr("Macro recorded"),
			tr("“%1”: %n steps.\n"
			   "\n"
			   "To make a script of it, ask your AI assistant: the button below "
			   "copies the request, just paste it into its window.", nullptr, steps)
			.arg(recording.value(QStringLiteral("name")).toString()),
			QMessageBox::NoButton, this);
	box.setInformativeText(QDir::toNativeSeparators(dir)
			       + (recording.value(QStringLiteral("complete")).toBool()
				  ? QString() : QStringLiteral("\n") + recording.value(QStringLiteral("note")).toString()));
	QPushButton *copy = box.addButton(tr("&Copy the request for the assistant"), QMessageBox::AcceptRole);
	QPushButton *open = box.addButton(tr("&Open the folder"), QMessageBox::ActionRole);
	box.addButton(tr("&Close"), QMessageBox::RejectRole);
	box.setDefaultButton(copy);
	box.exec();
	if (box.clickedButton() == copy) {
		QGuiApplication::clipboard()->setText(MacroRecorder::assistantRequest(recording));
		statusBar()->showMessage(tr("Request copied: paste it into the assistant's window"), 8000);
	} else if (box.clickedButton() == open) {
		QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
	}
}

/**
	@brief QETDiagramEditor::setUpLiveIndicator
	"Assistant connecté" and a Stop button on the status bar, shown
	whenever live mode is open, so it is never on without being seen.
*/
void QETDiagramEditor::setUpLiveIndicator()
{
	auto *box = new QWidget(this);
	auto *layout = new QHBoxLayout(box);
	layout->setContentsMargins(0, 0, 0, 0);
	auto *label = new QLabel(box);
	auto *stop = new QToolButton(box);
	stop->setText(tr("Stop"));
	stop->setToolTip(tr("Close the assistant's connection for the rest of the session"));
	layout->addWidget(label);
	layout->addWidget(stop);
	statusBar()->addPermanentWidget(box);
	connect(stop, &QToolButton::clicked, this, []() { LiveServer::instance().stop(); });

	auto update = [box, label](LiveServer::State state) {
		box->setVisible(state != LiveServer::Off);
		label->setText(state == LiveServer::Connected
			       ? tr("Live mode: assistant connected")
			       : tr("Live mode: waiting for an assistant"));
		label->setStyleSheet(state == LiveServer::Connected
				     ? QStringLiteral("font-weight: bold") : QString());
	};
	connect(&LiveServer::instance(), &LiveServer::stateChanged, box, update);
	update(LiveServer::instance().state());

		//The Assistant dock: every action, and whether to be asked first
	auto *dock = new QDockWidget(tr("Assistant"), this);
	dock->setObjectName(QStringLiteral("assistant_dock"));
	auto *content = new QWidget(dock);
	auto *dock_layout = new QVBoxLayout(content);
	auto *ask = new QCheckBox(tr("Ask before running a script the assistant wrote"), content);
	ask->setChecked(LiveServer::instance().askFirst());
	ask->setToolTip(tr("Remembered after a restart"));
	auto *log = new QListWidget(content);
	log->setWordWrap(true);
	dock_layout->addWidget(ask);
	dock_layout->addWidget(log);
	dock->setWidget(content);
	addDockWidget(Qt::RightDockWidgetArea, dock);
	dock->hide();
	connect(ask, &QCheckBox::toggled, &LiveServer::instance(), &LiveServer::setAskFirst);
	connect(&LiveServer::instance(), &LiveServer::askFirstChanged, ask, &QCheckBox::setChecked);
	connect(&LiveServer::instance(), &LiveServer::stateChanged, dock,
		[dock](LiveServer::State state) {
		if (state == LiveServer::Waiting) dock->show();
		else if (state == LiveServer::Off) dock->hide();
	});
	connect(&LiveServer::instance(), &LiveServer::handled, log,
		[log](const QJsonObject &request, const QJsonObject &answer) {
		const QString cmd = request.value(QStringLiteral("cmd")).toString();
		if (cmd == QLatin1String("status")) return;
		const bool ok = answer.value(QStringLiteral("ok")).toBool();
		QString what = answer.value(QStringLiteral("undo")).toString();
		for (const char *key : {"name", "script", "action"})
			if (what.isEmpty()) what = request.value(QLatin1String(key)).toString();
		if (what.isEmpty()) what = cmd;
		auto *item = new QListWidgetItem(QStringLiteral("%1  %2  %3")
			.arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")),
			     ok ? QStringLiteral("✓") : QStringLiteral("✗"), what));
		QStringList details;
		if (!ok) details << answer.value(QStringLiteral("error")).toString();
		const QJsonArray lines = answer.value(QStringLiteral("log")).toArray();
		for (const QJsonValue &l : lines) details << l.toString();
		const QString source = request.value(QStringLiteral("source")).toString();
		if (!source.isEmpty()) details << QString() << source;
		item->setToolTip(details.join(QLatin1Char('\n')));
		item->setData(Qt::UserRole, details.join(QLatin1Char('\n')));
		log->insertItem(0, item);
	});
	connect(log, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
		QET::QetMessageBox::information(this, tr("Assistant"),
						item->data(Qt::UserRole).toString());
	});
		//What the assistant just did, where the user is already looking
	connect(&LiveServer::instance(), &LiveServer::handled, box,
		[label](const QJsonObject &request, const QJsonObject &answer) {
		const QString cmd = request.value(QStringLiteral("cmd")).toString();
		if (cmd == QLatin1String("status")) return;
		QString what = answer.value(QStringLiteral("undo")).toString();
		if (what.isEmpty())
			what = request.value(QStringLiteral("name")).toString();
		if (what.isEmpty())
			what = request.value(QStringLiteral("script")).toString();
		if (what.isEmpty())
			what = request.value(QStringLiteral("action")).toString();
		if (what.isEmpty())
			what = cmd;
		label->setText(tr("Live mode: %1 %2 at %3")
			       .arg(answer.value(QStringLiteral("ok")).toBool() ? QStringLiteral("✓")
										  : QStringLiteral("✗"),
				    what, QTime::currentTime().toString(QStringLiteral("HH:mm:ss"))));
		label->setToolTip(answer.value(QStringLiteral("error")).toString());
	});
}

/**
	@brief QETDiagramEditor::updateScriptActions
	Enable each script for what its header's @context asks for: always
	(canvas), with something selected (selection), or with a conductor
	selected (conductor). None without an open project.
*/
void QETDiagramEditor::updateScriptActions()
{
	DiagramView *dv = currentDiagramView();
	Diagram *diagram = dv ? dv->diagram() : nullptr;
	const bool selection = diagram && !diagram->selectedItems().isEmpty();
	const bool conductor = diagram && !diagram->selectedConductors().isEmpty();
	m_record_macro->setEnabled(currentProject() || MacroRecorder::instance().isRecording());
	for (QAction *action : std::as_const(m_script_actions)) {
		const QString context = action->property("qet_script_context").toString();
		bool enabled = currentProject() != nullptr;
		if (context == QLatin1String("selection")) enabled = enabled && selection;
		else if (context == QLatin1String("conductor")) enabled = enabled && conductor;
		action->setEnabled(enabled);
	}
}
#endif

/**
	@brief QETDiagramEditor::updateShownKinds
	Tick the kinds shown in View > Show, and say in the status bar how many
	are hidden, so that a hidden kind is never forgotten.
*/
void QETDiagramEditor::updateShownKinds()
{
	for (QAction *action : m_shown_kinds_menu->actions())
		action->setChecked(ShownKinds::isShown(ShownKinds::Kind(action->data().toInt())));

	const int hidden = ShownKinds::hiddenCount();
	m_hidden_kinds_label->setText(tr("%n kinds of items hidden", "", hidden));
	m_hidden_kinds_label->setVisible(hidden > 0);
}

/**
	@brief QETDiagramEditor::updateGridStepButton
	Show the current grid step on its toolbar button and in the status
	bar, and check it in its menu; a step set in the settings that the
	menu does not offer shows as its number.
*/
void QETDiagramEditor::updateGridStepButton()
{
	QSettings settings;
	const int x_step = FolioGrid::step(settings.value(FolioGrid::x_key), Diagram::xGrid);
	const int y_step = FolioGrid::step(settings.value(FolioGrid::y_key), Diagram::yGrid);
	for (QAction *action : m_grid_step_menu->actions())
		action->setChecked(x_step == y_step && action->data().toInt() == x_step);
	const QString text = x_step == y_step ? tr("Grid %1").arg(x_step)
					      : tr("Grid %1 × %2").arg(x_step).arg(y_step);
	m_grid_step_button->setText(text);
	if (m_grid_status_button)
		m_grid_status_button->setText(text);
}

/**
	@brief QETDiagramEditor::updateSelectionFilterButton
	Check the selection filter in use in its menu, and name it on the
	status bar button.
*/
void QETDiagramEditor::updateSelectionFilterButton()
{
	const int filter = int(Diagram::selectionFilter());
	QString name;
	for (QAction *action : m_selection_filter_menu->actions()) {
		action->setChecked(action->data().toInt() == filter);
		if (action->isChecked()) {
			name = action->text().section(QLatin1Char(':'), 0, 0);
		}
	}
	m_selection_filter_button->setText(tr("Select: %1").arg(name));
}

/**
	@brief QETDiagramEditor::populateLayersStatusMenu
	Rebuild the status-bar Layers popup with live visibility checkboxes
	for every layer of the active project and a button to open LayersDialog.
*/
void QETDiagramEditor::populateLayersStatusMenu()
{
	if (!m_layers_status_menu) return;
	m_layers_status_menu->clear();

	ProjectView *view = currentProjectView();
	QETProject *project = view ? view->project() : nullptr;
	if (!project) return;

	const DrawingLayers::Set &layers_set = project->drawingLayers();

	auto *list_widget = new QWidget(m_layers_status_menu);
	auto *list_layout = new QVBoxLayout(list_widget);
	list_layout->setContentsMargins(6, 4, 6, 4);
	list_layout->setSpacing(2);

	QPointer<QETProject> proj_ptr(project);
	for (const DrawingLayers::Layer &l : layers_set.layers) {
		auto *row_widget = new QWidget(list_widget);
		auto *row_layout = new QHBoxLayout(row_widget);
		row_layout->setContentsMargins(2, 1, 2, 1);
		row_layout->setSpacing(6);

		auto *swatch = new QLabel(row_widget);
		swatch->setFixedSize(12, 12);
		const QColor c = l.color.isValid() ? l.color : QColor(Qt::black);
		swatch->setStyleSheet(
			QStringLiteral("background-color: %1; border: 1px solid #666666; border-radius: 2px;")
				.arg(c.name()));
		row_layout->addWidget(swatch);

		const QString label = l.description.isEmpty()
			? l.name
			: QStringLiteral("%1 - %2").arg(l.name, l.description);
		auto *cb = new QCheckBox(label, row_widget);
		cb->setChecked(l.visible);
		const QString layer_name = l.name;
		connect(cb, &QCheckBox::toggled, this, [proj_ptr, layer_name](bool checked) {
			if (!proj_ptr) return;
			DrawingLayers::Set set = proj_ptr->drawingLayers();
			for (auto &layer : set.layers) {
				if (layer.name == layer_name) {
					layer.visible = checked;
					break;
				}
			}
			if (set != proj_ptr->drawingLayers()) {
				proj_ptr->undoStack()->push(new DrawingLayersCommand(proj_ptr, set));
			}
		});
		row_layout->addWidget(cb, 1);
		list_layout->addWidget(row_widget);
	}

	auto *widget_action = new QWidgetAction(m_layers_status_menu);
	if (layers_set.layers.size() > 12) {
		auto *scroll = new QScrollArea(m_layers_status_menu);
		scroll->setFrameShape(QFrame::NoFrame);
		scroll->setWidgetResizable(true);
		scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		scroll->setWidget(list_widget);
		scroll->setFixedHeight(300);
		scroll->setMinimumWidth(list_widget->sizeHint().width() + 24);
		widget_action->setDefaultWidget(scroll);
	} else {
		widget_action->setDefaultWidget(list_widget);
	}
	m_layers_status_menu->addAction(widget_action);

	m_layers_status_menu->addSeparator();
	QAction *settings_action = m_layers_status_menu->addAction(tr("Layer settings..."));
	connect(settings_action, &QAction::triggered, this, [this]() {
		if (m_layers) m_layers->trigger();
	});
}

/**
	@brief QETDiagramEditor::updateTextGridButton
	Show the current text grid on its toolbar button and check it in its menu.
*/
void QETDiagramEditor::updateTextGridButton()
{
	const qreal divisor = QSettings().value(TextGrid::settings_key, 1).toReal();
	for (QAction *action : m_text_grid_menu->actions())
	{
			//The divisors only, not the middle switch below them
		if (action->actionGroup() && qFuzzyCompare(action->data().toReal() + 1, divisor + 1))
		{
			action->setChecked(true);
			m_text_grid_button->setText(tr("Texts %1").arg(action->text()));
			return;
		}
	}
		//A divisor the menu does not offer, set by hand in the config file
	m_text_grid_button->setText(tr("Texts %1").arg(TextGrid::ratioLabel(divisor)));
}
/**
 * @brief QETDiagramEditor::copyTextFormat
 * Copies the text/label layout and formatting from the currently selected element as a template.
 */
void QETDiagramEditor::copyTextFormat()
{
	DiagramView *dv = currentDiagramView();
	if (!dv || !dv->diagram()) return;

	DimensionItem *sourceDim = nullptr;
	Element *sourceElmt = nullptr;
	QetShapeItem *sourceShape = nullptr;
	CablePart *sourceCable = nullptr;
	DiagramTextItem *sourceText = nullptr;

	for (QGraphicsItem *item : dv->diagram()->selectedItems()) {
		if (DimensionItem *dim = qgraphicsitem_cast<DimensionItem *>(item)) {
			sourceDim = dim;
		} else if (Element *elmt = qgraphicsitem_cast<Element *>(item)) {
			sourceElmt = elmt;
		} else if (QetShapeItem *shape = dynamic_cast<QetShapeItem *>(item)) {
			sourceShape = shape;
		} else if (CablePart *cable = qgraphicsitem_cast<CablePart *>(item)) {
			sourceCable = cable;
		} else if (auto *iti = qgraphicsitem_cast<IndependentTextItem *>(item)) {
			sourceText = iti;
		} else if (auto *deti = qgraphicsitem_cast<DynamicElementTextItem *>(item)) {
			sourceText = deti;
		}
	}

	auto clearAllPatterns = []() {
		DimensionFormatPattern::clearPattern();
		ElementTextFormatPattern::clearPattern();
		ShapeFormatPattern::clearPattern();
		CableFormatPattern::clearPattern();
		TextFormatPattern::clearPattern();
	};

	if (sourceDim) {
		clearAllPatterns();
		DimensionFormatPattern::setCurrentPattern(sourceDim->properties());
		slot_updateComplexActions();
		statusBar()->showMessage(tr("Dimension format copied"), 3000);
		return;
	}

	if (sourceElmt) {
		ElementTextFormatPattern pattern = ElementTextFormatPattern::fromElement(sourceElmt);
		if (pattern.isValid()) {
			clearAllPatterns();
			ElementTextFormatPattern::setCurrentPattern(pattern);
			slot_updateComplexActions();
			statusBar()->showMessage(tr("Text format of \"%1\" copied").arg(sourceElmt->name()), 3000);
		}
		return;
	}

	if (sourceCable && sourceCable->cable()) {
		clearAllPatterns();
		CableFormatPattern::setCurrentPattern(CableFormatPattern::fromCable(sourceCable->cable()));
		slot_updateComplexActions();
		statusBar()->showMessage(tr("Cable format copied"), 3000);
		return;
	}

	if (sourceShape) {
		clearAllPatterns();
		ShapeFormatPattern::setCurrentPattern(ShapeFormatPattern::fromShape(sourceShape));
		slot_updateComplexActions();
		statusBar()->showMessage(tr("Shape format copied"), 3000);
		return;
	}

	if (sourceText) {
		clearAllPatterns();
		TextFormatPattern::setCurrentPattern(TextFormatPattern::fromText(sourceText));
		slot_updateComplexActions();
		statusBar()->showMessage(tr("Text format copied"), 3000);
	}
}

/**
	@brief QETDiagramEditor::showSelectedAsDot
	Draw the selected T-junctions as a dot, or as their own drawing
	again, in one undo step.
*/
void QETDiagramEditor::showSelectedAsDot(bool dot)
{
	DiagramView *dv = currentDiagramView();
	if (!dv || dv->diagram()->isReadOnly())
		return;
	auto *command = new QUndoCommand(dot ? tr("Show as a dot") : tr("Show the T-junction symbol"));
	for (Element *element : DiagramContent(dv->diagram()).m_elements)
		if (element->dotPoint() && element->isShownAsDot() != dot)
			new QPropertyUndoCommand(element, "shownAsDot", element->isShownAsDot(), dot, command);
	if (command->childCount())
		dv->diagram()->undoStack().push(command);
	else
		delete command;
}

/**
	@brief QETDiagramEditor::updateJoinTerminalAction
	Offer to join the selected symbol when it is one terminal and there is
	a terminal block it may be joined to
*/
void QETDiagramEditor::updateJoinTerminalAction()
{
	DiagramView *dv = currentDiagramView();
	Diagram *diagram = dv ? dv->diagram() : nullptr;
	bool can_join = false;
	if (diagram && !diagram->isReadOnly()) {
		const QList<Element *> elements = DiagramContent(diagram).m_elements;
		can_join = elements.size() == 1
			&& JoinTerminalDialog::canJoin(qobject_cast<TerminalElement *>(elements.first()));
	}
	m_join_terminal->setEnabled(can_join);
}

/**
	@brief QETDiagramEditor::joinSelectedTerminal
	Ask which terminal block the selected terminal symbol is one more
	drawing of, and join it, in one undo step (JoinTerminalDialog).
*/
void QETDiagramEditor::joinSelectedTerminal()
{
	DiagramView *dv = currentDiagramView();
	if (!dv || !dv->diagram() || dv->diagram()->isReadOnly())
		return;
	Diagram *diagram = dv->diagram();
	const QList<Element *> elements = DiagramContent(diagram).m_elements;
	auto *symbol = elements.size() == 1
			? qobject_cast<TerminalElement *>(elements.first()) : nullptr;
	if (!symbol || !JoinTerminalDialog::canJoin(symbol))
		return;
	JoinTerminalDialog dialog(symbol, this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	if (QUndoCommand *undo = dialog.command())
		diagram->undoStack().push(undo);
	slot_updateComplexActions();
}

/**
 * @brief QETDiagramEditor::applyTextFormat
 * Applies the stored text formatting template to all selected elements in the active diagram.
 */
/**
	@brief QETDiagramEditor::placeOnCabinetLayout
	Places a box of the one selected device on a cabinet layout sheet of
	its project: the sheet is shown and the box follows the mouse until a
	click puts it down. A device has one box per view; it needs a width
	(front view) or a depth (side view), and a height. Part 2 of the
	cabinet layout of pull request #1400.
*/
void QETDiagramEditor::placeOnCabinetLayout()
{
	DiagramView *dv = currentDiagramView();
	if (!dv || !dv->diagram() || !dv->diagram()->project()) return;
	const QList<Element *> elements = DiagramContent(dv->diagram()).m_elements;
	if (elements.size() != 1) return;
	Element *element = elements.first();
	QETProject *project = dv->diagram()->project();
	const QString title = tr("Place on cabinet layout");

	QList<Diagram *> layouts;
		//folios(), not diagrams(): that would build every folio
	for (Diagram *folio : project->folios())
		if (folio->cabinetLayoutEnabled() && !folio->isReadOnly())
			layouts << folio;
	if (layouts.isEmpty()) {
		QET::QetMessageBox::information(this, title,
			tr("No sheet of this project is a cabinet layout. "
			   "Make one in the properties of a sheet."));
		return;
	}
	Diagram *layout = layouts.first();
	if (layouts.size() > 1) {
		QStringList names;
		for (Diagram *folio : std::as_const(layouts))
			names << QStringLiteral("%1 - %2").arg(project->folioIndex(folio) + 1).arg(folio->title());
		bool ok = false;
		const QString name = QInputDialog::getItem(this, title, tr("Cabinet layout sheet:"),
												   names, 0, false, &ok);
		if (!ok) return;
		layout = layouts.at(names.indexOf(name));
	}

	const bool side = layout->cabinetLayoutView() == Diagram::CabinetLayoutSide;
	if (!CabinetLayoutReferenceItem::hasSize(element, side)) {
		QET::QetMessageBox::information(this, title, side
			? tr("%1 has no depth and height. Enter them in its properties, in mm.").arg(element->actualLabel())
			: tr("%1 has no width and height. Enter them in its properties, in mm.").arg(element->actualLabel()));
		return;
	}
	if (CabinetLayoutReferenceItem::existsReferenceFor(project, element->uuid(), side)) {
		QET::QetMessageBox::information(this, title, side
			? tr("%1 is already placed in side view.").arg(element->actualLabel())
			: tr("%1 is already placed in front view.").arg(element->actualLabel()));
		return;
	}

	layout->showMe();
	const QRectF visible = layout->views().isEmpty()
			? layout->sceneRect()
			: layout->views().first()->mapToScene(
				  layout->views().first()->viewport()->rect()).boundingRect();
	auto *event = new DiagramEventAddCabinetLayoutReference(
					  layout, element->uuid(), side, visible.center());
	if (!event->isRunning()) {
		delete event;
		return;
	}
	layout->setEventInterface(event);
}

/**
	@brief QETDiagramEditor::replaceSelectedSymbols
	Ask for a symbol in the collections and put it in place of each
	selected symbol, in one undo step (see ReplaceSymbols). Wires that
	find no terminal on the new symbol are removed, and the user is told.
*/
void QETDiagramEditor::replaceSelectedSymbols()
{
	DiagramView *dv = currentDiagramView();
	if (!dv || !dv->diagram() || dv->diagram()->isReadOnly())
		return;
	Diagram *diagram = dv->diagram();
	const QList<Element *> elements = DiagramContent(diagram).m_elements;
	if (elements.isEmpty())
		return;
		//What fits: the kind they share, if they share one
	ElementDialog::Fit fit;
	fit.link_type = elements.first()->elementData().typeToString();
	for (Element *element : elements)
		if (element->elementData().typeToString() != fit.link_type)
			fit.link_type.clear();
	const ElementsLocation location = ElementDialog::getReplacementLocation(fit, this);
	if (!location.isElement())
		return;

	const ReplaceSymbols::Result result = ReplaceSymbols::build(diagram, elements, location);
	if (!result.command) {
		if (!result.problem.isEmpty())
			QET::QetMessageBox::information(this, tr("Replace the symbols"), result.problem);
		return;
	}
	diagram->clearSelection();
	diagram->undoStack().push(result.command);
	if (result.lost_wires)
		QET::QetMessageBox::information(this, tr("Replace the symbols"),
			tr("%n wire(s) found no terminal on the new symbol and were removed. "
			   "Undo brings them back.", "", result.lost_wires));
}

/**
	@brief QETDiagramEditor::placeSymbolTexts
	Place the texts of the selected symbols as one block at @a where,
	one of nine points around each symbol, in one undo step.
	@param where : see SymbolTextPlacement::place()
*/
void QETDiagramEditor::placeSymbolTexts(Qt::Alignment where)
{
	DiagramView *dv = currentDiagramView();
	if (!dv || !dv->diagram() || dv->diagram()->isReadOnly()) return;

	QList<Element *> elements;
	for (QGraphicsItem *item : dv->diagram()->selectedItems())
		if (Element *element = qgraphicsitem_cast<Element *>(item))
			elements.append(element);
	if (elements.isEmpty()) return;

	if (QUndoCommand *undo = SymbolTextPlacement::place(elements, where))
		dv->diagram()->undoStack().push(undo);
}

void QETDiagramEditor::applyTextFormat()
{
	DiagramView *dv = currentDiagramView();
	if (!dv || !dv->diagram() || dv->diagram()->isReadOnly()) return;

	bool applied = false;

	if (DimensionFormatPattern::hasPattern()) {
		QList<DimensionItem *> targetDimensions;
		for (QGraphicsItem *item : dv->diagram()->selectedItems()) {
			if (DimensionItem *dim = qgraphicsitem_cast<DimensionItem *>(item)) {
				targetDimensions.append(dim);
			}
		}
		if (!targetDimensions.isEmpty()) {
			const DimensionProperties &pattern = DimensionFormatPattern::currentPattern();
			dv->diagram()->undoStack().push(new ApplyDimensionFormatCommand(targetDimensions, pattern));
			statusBar()->showMessage(tr("Dimension format applied to %n dimension(s)", "", targetDimensions.size()), 3000);
			applied = true;
		}
	}

	if (ElementTextFormatPattern::hasPattern()) {
		QList<Element *> targetElements;
		for (QGraphicsItem *item : dv->diagram()->selectedItems()) {
			if (Element *elmt = qgraphicsitem_cast<Element *>(item)) {
				targetElements.append(elmt);
			}
		}
		if (!targetElements.isEmpty()) {
			const ElementTextFormatPattern &pattern = ElementTextFormatPattern::currentPattern();
			dv->diagram()->undoStack().push(new ApplyElementTextFormatCommand(targetElements, pattern));
			if (!applied) {
				statusBar()->showMessage(tr("Text format applied to %n element(s)", "", targetElements.size()), 3000);
			}
			applied = true;
		}
	}

	if (ShapeFormatPattern::hasPattern()) {
		QList<QetShapeItem *> targetShapes;
		for (QGraphicsItem *item : dv->diagram()->selectedItems()) {
			if (QetShapeItem *shape = dynamic_cast<QetShapeItem *>(item)) {
				targetShapes.append(shape);
			}
		}
		if (!targetShapes.isEmpty()) {
			const ShapeFormatPattern &pattern = ShapeFormatPattern::currentPattern();
			dv->diagram()->undoStack().push(new ApplyShapeFormatCommand(targetShapes, pattern));
			if (!applied) {
				statusBar()->showMessage(tr("Shape format applied to %n shape(s)", "", targetShapes.size()), 3000);
			}
			applied = true;
		}
	}

	if (TextFormatPattern::hasPattern()) {
		QList<DiagramTextItem *> targetTexts;
		for (QGraphicsItem *item : dv->diagram()->selectedItems()) {
			if (auto *iti = qgraphicsitem_cast<IndependentTextItem *>(item)) {
				targetTexts.append(iti);
			} else if (auto *deti = qgraphicsitem_cast<DynamicElementTextItem *>(item)) {
				targetTexts.append(deti);
			}
		}
		if (!targetTexts.isEmpty()) {
			const TextFormatPattern &pattern = TextFormatPattern::currentPattern();
			dv->diagram()->undoStack().push(new ApplyTextFormatCommand(targetTexts, pattern));
			if (!applied) {
				statusBar()->showMessage(tr("Text format applied to %n text(s)", "", targetTexts.size()), 3000);
			}
			applied = true;
		}
	}

	if (CableFormatPattern::hasPattern()) {
		QList<Cable *> targetCables;
		for (QGraphicsItem *item : dv->diagram()->selectedItems()) {
			if (CablePart *part = qgraphicsitem_cast<CablePart *>(item)) {
				if (part->cable() && !targetCables.contains(part->cable())) {
					targetCables.append(part->cable());
				}
			}
		}
		if (!targetCables.isEmpty()) {
			const CableFormatPattern &pattern = CableFormatPattern::currentPattern();
			dv->diagram()->undoStack().push(new ApplyCableFormatCommand(targetCables, pattern));
			if (!applied) {
				statusBar()->showMessage(tr("Cable format applied to %n cable(s)", "", targetCables.size()), 3000);
			}
			applied = true;
		}
	}
}

/**
	@brief QETDiagramEditor::showProjectHistory
	The saves the current project's .qetdb keeps, newest first: when, who,
	and what each changed; and whether the file keeps them (off unless
	switched on: names and history travel with every copy, #1512).
*/
void QETDiagramEditor::showProjectHistory()
{
	QETProject *project = currentProject();
	if (!project) return;

	QDialog dialog(this);
	dialog.setWindowTitle(tr("History of saves"));
	auto *layout = new QVBoxLayout(&dialog);
	auto *keep = new QCheckBox(tr("Keep a history of saves in this file"), &dialog);
	auto *limit_row = new QHBoxLayout();
	auto *limit = new QSpinBox(&dialog);
	limit->setRange(0, 9999);
	limit->setSpecialValueText(tr("all"));
	limit->setToolTip(tr("The oldest saves are dropped from the history at each save beyond this number"));
	limit_row->addWidget(new QLabel(tr("Saves to keep:"), &dialog));
	limit_row->addWidget(limit);
	limit_row->addStretch();
	auto *note = new QLabel(&dialog);
	note->setWordWrap(true);
	auto *list = new QTreeWidget(&dialog);
	list->setHeaderLabels({tr("No."), tr("Saved"), tr("By"), tr("Changes")});
	list->setRootIsDecorated(false);
	list->setSelectionMode(QAbstractItemView::ExtendedSelection);
	list->header()->setStretchLastSection(true);
	layout->addWidget(keep);
	layout->addLayout(limit_row);
	layout->addWidget(note);
	layout->addWidget(list);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	auto *open = buttons->addButton(tr("Open as it was"), QDialogButtonBox::ActionRole);
	open->setToolTip(tr("Open the project as it was after the selected save, read-only"));
	auto *compare = buttons->addButton(tr("Compare"), QDialogButtonBox::ActionRole);
	compare->setToolTip(tr("What the selected save changed, or what changed between two selected saves"));
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
		//The numbers of the selected saves, oldest first
	const auto selected = [list]() {
		QList<qint64> numbers;
		for (const QTreeWidgetItem *item : list->selectedItems())
			numbers << item->text(0).toLongLong();
		std::sort(numbers.begin(), numbers.end());
		return numbers;
	};
	const auto enable = [=]() {
		const QList<qint64> numbers = selected();
		open->setEnabled(numbers.size() == 1);
		compare->setEnabled(numbers.size() == 2 || (numbers.size() == 1 && numbers.first() > 1));
	};
	connect(list, &QTreeWidget::itemSelectionChanged, &dialog, enable);
	connect(open, &QPushButton::clicked, &dialog, [=, &dialog]() {
		if (openProjectRevision(project, selected().first()))
			dialog.accept();
	});
	connect(compare, &QPushButton::clicked, &dialog, [=, &dialog]() {
		const QList<qint64> numbers = selected();
		showProjectChanges(project, numbers.size() == 2 ? numbers.first() : numbers.first() - 1,
						   numbers.last(), &dialog);
	});

	const bool database = QetDbFile::isDatabasePath(project->filePath())
			&& QFileInfo::exists(project->filePath());
	const auto refresh = [&]() {
		list->clear();
		QString error;
		const QStringList lines = database ? QetDbFile::history(project->filePath(), &error) : QStringList();
		const QSignalBlocker blocker(keep);
		keep->setChecked(!lines.isEmpty());
		keep->setEnabled(database);
		const QSignalBlocker limit_blocker(limit);
		limit->setValue(lines.isEmpty() ? 0 : QetDbFile::historyLimit(project->filePath()));
		limit->setEnabled(!lines.isEmpty());
		note->setText(!database ? tr("A history is kept only in a project saved as .qetdb (File > Save as).")
								: lines.isEmpty() ? tr("This file keeps no history. Switched on, each save "
													   "records who saved, when and what changed.")
												  : tr("Each save records who saved, when and what changed. "
													   "Copies of the file carry this history: use "
													   "File > Export for delivery to send a project without it."));
			//"ord  time  who@host  kind: changes", newest first
		for (auto it = lines.crbegin() ; it != lines.crend() ; ++it) {
			const QString &line = *it;
			const QString what = line.section(QStringLiteral("  "), 3);
			auto *item = new QTreeWidgetItem(list, {line.section(QStringLiteral("  "), 0, 0),
													line.section(QStringLiteral("  "), 1, 1),
													line.section(QStringLiteral("  "), 2, 2),
													what == QLatin1String("import") ? tr("History started")
																					: what.section(QStringLiteral(": "), 1)});
			item->setToolTip(3, what);
		}
		for (int i = 0 ; i < 3 ; ++i) list->resizeColumnToContents(i);
		enable();
	};
	connect(keep, &QCheckBox::toggled, &dialog, [&](bool on) {
		if (!on && QMessageBox::question(&dialog, tr("History of saves"),
										 tr("Delete the history this file keeps? It cannot be undone."))
				!= QMessageBox::Yes) {
			refresh();
			return;
		}
		QString error;
		if (!project->setKeepHistory(on, &error))
			QMessageBox::warning(&dialog, tr("History of saves"),
								 tr("The history could not be changed: %1").arg(error));
		refresh();
	});
	connect(limit, &QSpinBox::editingFinished, &dialog, [&]() {
		const int saves = limit->value() == 1 ? 2 : limit->value();
		if (saves == QetDbFile::historyLimit(project->filePath())) {
			refresh();
			return;
		}
		QString error;
		if (!project->setHistoryLimit(saves, &error))
			QMessageBox::warning(&dialog, tr("History of saves"),
								 tr("The history could not be changed: %1").arg(error));
		refresh();
	});
	refresh();
	dialog.resize(720, 420);
	dialog.exec();
}

/**
	@brief QETDiagramEditor::exportForDelivery
	Write a copy of the current project's .qetdb without the history of
	its saves: for a client, who should get the drawings, not who changed
	them and when (QET-SQL-FORMAT-SCOPE.md 6.5). Made from the file, so
	unsaved changes are saved first.
*/
void QETDiagramEditor::exportForDelivery()
{
	ProjectView *view = currentProjectView();
	if (!view) return;
	QETProject *project = view->project();
	if (!QetDbFile::isDatabasePath(project->filePath()) || !QFileInfo::exists(project->filePath())) {
		QMessageBox::information(this, tr("Export for delivery"),
								 tr("Only a project saved as .qetdb keeps a history to leave out "
									"(File > Save as)."));
		return;
	}
	if (project->projectWasModified()) {
		if (QMessageBox::question(this, tr("Export for delivery"),
								  tr("The copy is made from the saved file. Save the project first?"),
								  QMessageBox::Save | QMessageBox::Cancel) != QMessageBox::Save
				|| !view->save().isOk())
			return;
	}
	const QFileInfo info(project->filePath());
	QString path = QFileDialog::getSaveFileName(
				this, tr("Export for delivery"),
				info.dir().filePath(tr("%1 - delivery.qetdb").arg(info.completeBaseName())),
				tr("QElectroTech project (*.qetdb)"));
	if (path.isEmpty()) return;
	if (!QetDbFile::isDatabasePath(path)) path += QStringLiteral(".qetdb");
	if (QFileInfo(path).absoluteFilePath() == info.absoluteFilePath()) {
		QMessageBox::warning(this, tr("Export for delivery"),
							 tr("Choose another file than the project's own."));
		return;
	}
	QString error;
	if (!QetDbFile::exportDelivery(project->filePath(), path, &error)) {
		QMessageBox::warning(this, tr("Export for delivery"),
							 tr("The copy could not be written: %1").arg(error));
		return;
	}
	statusBar()->showMessage(tr("Copy without history written to %1").arg(QDir::toNativeSeparators(path)), 5000);
}

/**
	@brief QETDiagramEditor::openProjectRevision
	Open @p project as it was after its save @p number: written from the
	history its .qetdb keeps to a file of its own in the temporary folder,
	and opened read-only beside it (QETDB-S6-SCOPE.md S6-3).
	@return true if it was opened
*/
bool QETDiagramEditor::openProjectRevision(QETProject *project, qint64 number)
{
	const QDir folder(QDir::temp().filePath(QStringLiteral("QElectroTech saves")));
	if (!folder.exists() && !QDir().mkpath(folder.path())) return false;
	const QString path = folder.filePath(tr("%1 - save %2.qetdb")
										 .arg(QFileInfo(project->filePath()).completeBaseName())
										 .arg(number));
		//Already open: shown again as it is
	if (QETApp::diagramEditorForFile(path)) return openAndAddProject(path);
	if (QFile::exists(path)) {
		QFile::setPermissions(path, QFile::permissions(path) | QFile::WriteOwner);
		QFile::remove(path);
	}
	QString error;
	if (!QetDbFile::writeRevision(project->filePath(), number, path, &error)) {
		QMessageBox::warning(this, tr("History of saves"),
							 tr("Save %1 could not be written again: %2").arg(number).arg(error));
		return false;
	}
	QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther);
	if (!openAndAddProject(path, false)) return false;
	if (ProjectView *view = viewForFile(path))
		view->project()->setReadOnly(true);
	return true;
}

/**
	@brief QETDiagramEditor::showProjectChanges
	What changed in @p project's .qetdb from its save @p from to its save
	@p to: each symbol, wire and folio, named as the project now names it;
	a double click shows it on its folio (QETDB-S6-SCOPE.md S6-4).
*/
void QETDiagramEditor::showProjectChanges(QETProject *project, qint64 from, qint64 to, QWidget *parent)
{
	QString error;
	const QStringList lines = QetDbFile::historyDiff(project->filePath(), from, to, &error);
	if (lines.isEmpty()) {
		QMessageBox::warning(parent, tr("History of saves"),
							 tr("The saves could not be compared: %1").arg(error));
		return;
	}
		//Names as the project database has them now (not the folios'
		//items: a folio need not be built to be named)
	QHash<QUuid, QPair<QString, QString>> names;	// uuid -> folio, name
	QHash<QUuid, QUuid> folio_of;
	const auto read = [&](const QString &sql) {
		QSqlQuery query = project->dataBase()->newQuery(sql);
		if (!query.exec()) return;
		while (query.next()) {
			const QUuid uuid(query.value(0).toString());
			names.insert(uuid, {query.value(1).toString(), query.value(2).toString()});
			folio_of.insert(uuid, QUuid(query.value(3).toString()));
		}
	};
	read(QStringLiteral("SELECT device_uuid, folio, label, folio_uuid FROM qet_devices"));
	read(QStringLiteral("SELECT wire_uuid, folio, coalesce(nullif(wire_number, ''), "
						"from_device || ':' || from_terminal || ' - ' || to_device || ':' || to_terminal), "
						"folio_uuid FROM qet_wires"));
	read(QStringLiteral("SELECT folio_uuid, folio, title, folio_uuid FROM qet_folios"));

	QDialog dialog(parent);
	dialog.setWindowTitle(tr("Changes from save %1 to save %2").arg(from).arg(to));
	auto *layout = new QVBoxLayout(&dialog);
	auto *summary = new QLabel(lines.first().section(QStringLiteral(": "), 1), &dialog);
	summary->setWordWrap(true);
	auto *list = new QTreeWidget(&dialog);
	list->setHeaderLabels({tr("Kind"), tr("Folio"), tr("Name"), tr("Change")});
	list->setRootIsDecorated(false);
	list->setSortingEnabled(true);
	layout->addWidget(summary);
	layout->addWidget(list);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);

	const QHash<QString, QString> kinds{{QStringLiteral("symbol"), tr("Symbol")},
										{QStringLiteral("wire"), tr("Wire")},
										{QStringLiteral("folio"), tr("Folio")},
										{QStringLiteral("drawn item"), tr("Drawn item")}};
	const QHash<QString, QString> changes{{QStringLiteral("added"), tr("added")},
										  {QStringLiteral("removed"), tr("removed")},
										  {QStringLiteral("changed"), tr("changed")}};
		//"<kind> <uuid>: <change>"
	for (const QString &line : lines.mid(1)) {
		const QString kind = line.section(QLatin1Char(' '), 0, -3).trimmed();
		const QUuid uuid(line.section(QLatin1Char(' '), -2, -2).chopped(1));
		const QString change = line.section(QStringLiteral(": "), -1);
		const auto name = names.value(uuid);
		auto *item = new QTreeWidgetItem(list, {kinds.value(kind, kind), name.first,
												name.second.isEmpty() ? uuid.toString() : name.second,
												changes.value(change, change)});
		item->setData(0, Qt::UserRole, uuid);
		item->setData(1, Qt::UserRole, folio_of.value(uuid));
		if (!names.contains(uuid))
			item->setToolTip(2, tr("Not in the project now"));
	}
	list->sortByColumn(1, Qt::AscendingOrder);
	for (int i = 0 ; i < 3 ; ++i) list->resizeColumnToContents(i);
	connect(list, &QTreeWidget::itemDoubleClicked, &dialog, [project](QTreeWidgetItem *item) {
		const QUuid uuid = item->data(0, Qt::UserRole).toUuid();
		Diagram *diagram = project->diagramByUuid(item->data(1, Qt::UserRole).toUuid());
		if (!diagram) return;
		diagram->showMe();
		diagram->clearSelection();
			//Only this folio's items, to select the one named
		for (QGraphicsItem *graphics : diagram->items()) {
			const auto *element = qgraphicsitem_cast<Element *>(graphics);
			const auto *conductor = qgraphicsitem_cast<Conductor *>(graphics);
			if ((element && element->uuid() == uuid) || (conductor && conductor->uuid() == uuid)) {
				graphics->setSelected(true);
				for (QGraphicsView *view : diagram->views())
					view->centerOn(graphics);
				break;
			}
		}
	});
	dialog.resize(640, 420);
	dialog.exec();
}

/**
	@brief QETDiagramEditor::warnsOutsideSheet
	@return true when printing, exporting and saving warn about what lies
	outside the sheet; on by default
*/
bool QETDiagramEditor::warnsOutsideSheet()
{
	return QSettings().value(QStringLiteral("diagrameditor/warn_outside_sheet"), true).toBool();
}

/**
	@brief QETDiagramEditor::setWarnsOutsideSheet
	@param on : see warnsOutsideSheet(); kept in the settings
*/
void QETDiagramEditor::setWarnsOutsideSheet(bool on)
{
	QSettings().setValue(QStringLiteral("diagrameditor/warn_outside_sheet"), on);
}

/**
	@brief QETDiagramEditor::outsideSheetReport
	@return one line per folio of @a folios with something outside the
	sheet, named as in the Projects panel: "5 - Kitchen: -K1, a text";
	empty when there is nothing or the warning is off
*/
QStringList QETDiagramEditor::outsideSheetReport(const QList<Diagram *> &folios)
{
	QStringList lines;
	if (!warnsOutsideSheet())
		return lines;
	for (Diagram *folio : folios)
	{
		const QStringList names = folio->itemsOutsideSheet();
		if (names.isEmpty())
			continue;
		QStringList shown = names.mid(0, 5);
		if (names.size() > 5)
			shown << tr("%n more", "", int(names.size()) - 5);
		QString title = folio->title();
		if (title.isEmpty())
			title = tr("Untitled sheet", "Fallback label when a diagram has no title");
		const QString number = QSettings().value(QStringLiteral("genericpanel/folio"), true).toBool()
				? folio->border_and_titleblock.finalfolio()
				: QString::number(folio->folioIndex() + 1);
		lines << tr("%1 - %2: %3").arg(number, title, shown.join(QStringLiteral(", ")));
	}
	return lines;
}

/**
	@brief QETDiagramEditor::confirmOutsideSheet
	Before the folios @a folios are printed or exported: when something
	lies outside a sheet, it would be cut off or left out, so ask whether
	to go on. The folios are built first, as printing builds them anyway.
	@return true to go on
*/
bool QETDiagramEditor::confirmOutsideSheet(QWidget *parent, const QList<Diagram *> &folios)
{
	if (!warnsOutsideSheet() || folios.isEmpty())
		return true;
	folios.first()->project()->buildFolios(folios);
	QStringList lines = outsideSheetReport(folios);
	if (lines.isEmpty())
		return true;
	const int more = lines.size() - 10;
	if (more > 0) {
		lines = lines.mid(0, 10);
		lines << tr("... and %n more folio(s)", "", more);
	}
	const auto answer = QET::QetMessageBox::question(
				parent, tr("Outside the sheet"),
				tr("These items lie outside the sheet and are cut off or left out:\n\n%1\n\nGo on anyway?")
				.arg(lines.join(QLatin1Char('\n'))),
				QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
	return answer == QMessageBox::Yes;
}

/**
	@brief QETDiagramEditor::outsideSheetSaveHint
	@return what the status bar says after @a project is saved when some
	of its folios have something outside the sheet, or an empty string.
	Only folios already built are looked at, so saving does not build the
	others (#1461). Only a hint: items may be parked beside the sheet on
	purpose while a folio is worked on.
*/
QString QETDiagramEditor::outsideSheetSaveHint(QETProject *project)
{
	if (!project)
		return QString();
	const QStringList lines = outsideSheetReport(project->builtFolios());
	if (lines.isEmpty())
		return QString();
	return tr("Project saved; %n folio(s) with items outside the sheet, "
		  "named when printing or exporting", "", int(lines.size()));
}

/**
	@brief QETDiagramEditor::showOutsideSheetAfterSave
	Show outsideSheetSaveHint() for @a project in the status bar
*/
void QETDiagramEditor::showOutsideSheetAfterSave(QETProject *project)
{
	const QString hint = outsideSheetSaveHint(project);
	if (!hint.isEmpty())
		statusBar()->showMessage(hint, 5000);
}

/**
	@brief QETDiagramEditor::makeCircuitType
	A circuit type made of the selection (discussion #2207):
	its drawing, the ${name} variables its texts use and its ports. The
	selection stays as it was, ordinary drawing; instances of the type
	are inserted with insertCircuitInstance().
*/
void QETDiagramEditor::makeCircuitType()
{
	DiagramView *view = currentDiagramView();
	if (!view || !view->diagram() || view->diagram()->isReadOnly()) return;
	Diagram *diagram = view->diagram();
	QETProject *project = diagram->project();
	if (!project) return;

	QSet<QString> taken;
	for (const CircuitType &existing : project->circuits().types) taken.insert(existing.name);
	int number = int(project->circuits().types.size()) + 1;
	while (taken.contains(tr("Circuit %1").arg(number))) ++number;

	bool ok = false;
	const QString name = QInputDialog::getText(
				this, tr("Make circuit type"),
				tr("Name of the circuit type (texts written ${name} become its variables, "
				   "${designation} the instance's designation):"),
				QLineEdit::Normal,
				tr("Circuit %1").arg(number), &ok).trimmed();
	if (!ok || name.isEmpty()) return;
	if (taken.contains(name)) {
		QMessageBox::information(this, tr("Make circuit type"),
								 tr("The project already has a circuit type named %1.").arg(name));
		return;
	}

	const CircuitType type = CircuitBuilder::makeType(diagram, name);
	if (type.isNull()) {
		QMessageBox::information(this, tr("Make circuit type"),
								 tr("Select at least one symbol to make a circuit type of."));
		return;
	}
	const CircuitSet before = project->circuits();
	CircuitSet after = before;
	after.types.append(type);
	auto *command = new CircuitSetCommand(project, before, after);
	command->setText(tr("make circuit type %1").arg(name));
	project->undoStack()->push(command);
	statusBar()->showMessage(tr("Circuit type %1 made: %n variable(s), %2 port(s).", nullptr,
								int(type.variables.size()))
							 .arg(name).arg(type.ports.size()), 8000);
}

/**
	@brief QETDiagramEditor::insertCircuitInstance
	An instance of one of the project's circuit types, placed where the
	mouse is when it is over the folio, else in the middle of the view
*/
void QETDiagramEditor::insertCircuitInstance()
{
	DiagramView *view = currentDiagramView();
	if (!view || !view->diagram() || view->diagram()->isReadOnly()) return;
	Diagram *diagram = view->diagram();
	QETProject *project = diagram->project();
	if (!project) return;
	if (project->circuits().types.isEmpty()) {
		QMessageBox::information(this, tr("Insert circuit instance"),
								 tr("The project has no circuit type yet: select part of a folio "
									"and use Make circuit type."));
		return;
	}
	CircuitInstanceDialog dialog(project->circuits(), this);
	if (dialog.exec() != QDialog::Accepted || !dialog.type()) return;
	CircuitInstance instance = dialog.instance();
	const QPoint cursor = view->viewport()->mapFromGlobal(QCursor::pos());
	const QPoint at = view->viewport()->rect().contains(cursor) ? cursor : view->viewport()->rect().center();
	instance.origin = Diagram::snapToGrid(view->mapToScene(at));
	if (!InsertCircuitInstanceCommand::insert(diagram, *dialog.type(), instance)) {
		QMessageBox::warning(this, tr("Insert circuit instance"),
							 tr("The drawing of this circuit type could not be placed. A symbol "
								"it uses may be missing from the project's collection."));
	}
}

/**
	@brief QETDiagramEditor::editCircuitTypes
	The value sets and the ports of the project's circuit types. What is
	changed counts for instances inserted from now on: rebuilding those
	already drawn is the next stage (M3).
*/
void QETDiagramEditor::editCircuitTypes()
{
	DiagramView *view = currentDiagramView();
	QETProject *project = view && view->diagram() ? view->diagram()->project() : currentProject();
	if (!project || project->isReadOnly()) return;
	CircuitTypesDialog dialog(project->circuits(), this);
	if (dialog.exec() != QDialog::Accepted) return;
	const CircuitSet after = dialog.circuits();
	if (after == project->circuits()) return;
	auto *command = new CircuitSetCommand(project, project->circuits(), after);
	command->setText(tr("edit circuit types"));
	project->undoStack()->push(command);
}

/**
	@brief QETDiagramEditor::detachCircuitInstances
	Each circuit instance a selected symbol belongs to stops being one:
	its drawing stays on the folio as ordinary drawing (question 2
	of discussion #2207)
*/
void QETDiagramEditor::detachCircuitInstances()
{
	DiagramView *view = currentDiagramView();
	if (!view || !view->diagram() || view->diagram()->isReadOnly()) return;
	QETProject *project = view->diagram()->project();
	if (!project) return;
	const CircuitSet before = project->circuits();
	QSet<QUuid> detached;
	const QHash<QUuid, QUuid> &drawn = project->circuitItemInstances();
	for (Element *element : DiagramContent(view->diagram()).m_elements) {
		if (drawn.contains(element->uuid())) {
			detached.insert(drawn.value(element->uuid()));
		}
	}
	if (detached.isEmpty()) return;
	CircuitSet after = before;
	after.instances.erase(std::remove_if(after.instances.begin(), after.instances.end(),
										 [&](const CircuitInstance &i) {return detached.contains(i.uuid);}),
						  after.instances.end());
	auto *command = new CircuitSetCommand(project, before, after);
	command->setText(tr("detach %n circuit instance(s)", nullptr, int(detached.size())));
	project->undoStack()->push(command);
}
