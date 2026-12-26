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
#include "qetelementeditor.h"
#include "ui_qetelementeditor.h"
#include <editor/elementscene.h>
#include <qeticons.h>
#include <shortcutmanager.h>
#include <editor/elementview.h>
#include <qetmessagebox.h>
#include <qetapp.h>
#include <qetmainwindow.h>
#include <recentfiles.h>
#include <elementscollectioncache.h>
#include <factory/elementpicturefactory.h>
#include <editor/graphicspart/customelementpart.h>
#include <editor/elementitemeditor.h>
#include <editor/styleeditor.h>
#include <editor/esevent/eseventaddline.h>
#include <editor/esevent/eseventaddrect.h>
#include <editor/esevent/eseventaddellipse.h>
#include <editor/esevent/eseventaddpolygon.h>
#include <editor/esevent/eseventaddarc.h>
#include <editor/esevent/eseventaddtext.h>
#include <editor/esevent/eseventaddterminal.h>
#include <editor/esevent/eseventaddimage.h>
#include <editor/esevent/eseventsetorigin.h>
#include <editor/esevent/eseventadddynamictextfield.h>
#include <editor/esevent/eseventmeasure.h>
#include <editor/ui/lengthspinbox.h>
#include <elementdialog.h>
#include <editor/graphicspart/partterminal.h>
#include <editor/terminalnamecheck.h>
#include <editor/arceditor.h>
#include <print/printdrawing.h>
#include "ellipseeditor.h"
#include "lineeditor.h"
#include "polygoneditor.h"
#include "rectangleeditor.h"
#include "terminaleditor.h"
#include "texteditor.h"
#include "dynamictextfieldeditor.h"
#include "imageeditor.h"
#include <newelementwizard.h>
#include <editor/editorcommands.h>
#include <dxf/dxftoelmt.h>
#include <qet_elementscaler/qet_elementscaler.h>
#include <editor/UndoCommand/openelmtcommand.h>
#include <ElementsCollection/elementscollectionwidget.h>
#include "scaleelementdialog.h"
#include <toolbarsettings.h>
#include <utils/mainwindowstate.h>
#include <diagram.h>
#include <qetproject.h>
#include <qetgraphicsitem/element.h>

#include <QSettings>
#include <QActionGroup>
#include <QMenu>
#include <QToolButton>
#include <QFileDialog>
#include <QSvgGenerator>
#include <QHBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QCheckBox>
#include <QSpinBox>
#include <QPainter>

/**
 * @brief terminalToolIcon
 * Draw the icon of the tools which add a terminal together with a drawing.
 * @param color : color of the drawing, so the icon is readable in light and dark themes
 * @param pin : true for a connector pin (an arc over a filled contact),
 * false for a terminal on a circle
 * @return
 */
static QIcon terminalToolIcon(const QColor &color, bool pin)
{
	QPixmap pixmap(32, 32);
	pixmap.fill(Qt::transparent);
	{
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(color, 2.5));
		if (pin) {
			painter.drawArc(QRectF(6, 9, 20, 20), 0, 180 * 16);
			painter.fillRect(QRectF(11, 16, 10, 13), color);
		} else {
			painter.drawEllipse(QRectF(8, 12, 16, 16));
		}
			//The terminal, as in the icon of the plain terminal tool
		painter.setPen(QPen(QColor(0, 90, 200), 2.5));
		painter.drawLine(QPointF(16, pin ? 9 : 12), QPointF(16, pin ? 1 : 2));
	}
	return QIcon(pixmap);
}

/**
 * @brief QETElementEditor::QETElementEditor
 * @param parent
 */
QETElementEditor::QETElementEditor(QWidget *parent) :
	QMainWindow(parent),
	ui(new Ui::QETElementEditor)
{
	ui->setupUi(this);
		// The form's title is the start of every title updateTitle() builds
		// ("QElectroTech - Element Editor - <name>"); without it the window
		// was titled " - <name>"
	m_min_title = windowTitle();
	initGui();
	setupActions();
	setupConnection();

	auto menu = createPopupMenu();
	menu->setTearOffEnabled(true);
	menu->setTitle(tr("Display", "menu entry"));
	menu->setIcon(QET::Icons::ConfigureToolbars);
	ui->m_display_menu->addMenu(menu);
	//ui->m_display_menu->insertMenu(ui->m_zoom_in_action, menu);

	setWindowState(Qt::WindowMaximized);
	readSettings();  // restoreGeometry before show()
	show();
	readSettingsState();  // restoreState() must be called after show() in Qt6
	ToolbarSettings::applyTo(this);
}

/**
 * @brief QETElementEditor::~QETElementEditor
 */
QETElementEditor::~QETElementEditor()
{
	if (m_elmt_scene) {
		m_elmt_scene->clearEventInterface();
	}
	delete ui;
	qDeleteAll(m_editors.begin(), m_editors.end());
}

/**
 * @brief QETElementEditor::contextMenu
 * Display a context menu, with all available action.
 * @param p : the pos of the menu, in screen coordinate
 * @param actions : a list of actions who can be prepended to the context menu.
 */
void QETElementEditor::contextMenu(QPoint p, QList<QAction *> actions)
{
	QMenu menu(this);
	menu.addActions(std::move(actions));
	if (m_elmt_scene && m_elmt_scene->hasMeasureItems() && m_clear_measure_action) {
		menu.addSeparator();
		menu.addAction(m_clear_measure_action);
	}
	menu.addSeparator();
	menu.addAction(m_undo_action);
	menu.addAction(m_redo_action);
	menu.addAction(ui->m_select_all_act);
	menu.addAction(ui->m_deselect_all_action);
	menu.addAction(ui->m_revert_selection_action);
	menu.addSeparator();
	menu.addAction(ui->m_delete_action);
	menu.addAction(ui->m_cut_action);
	menu.addAction(ui->m_copy_action);
	menu.addSeparator();
	menu.addAction((ui->m_mirror_action));
	menu.addAction((ui->m_flip_action));
	menu.addAction((ui->m_rotate_action));
	menu.addSeparator();
	menu.addAction(ui->m_paste_action);
	menu.addAction(ui->m_paste_in_area_action);
	menu.addMenu(ui->m_paste_from_menu);
	menu.addSeparator();
	menu.addActions(m_depth_action_group -> actions());

		//Remove from the context menu the actions which are disabled.
	const QList<QAction *>menu_actions = menu.actions();
	for(QAction *action : menu_actions) {
		if(!action -> isEnabled()) {
			menu.removeAction(action);
		}
	}
	menu.exec(p);
}

/**
 * @brief QETElementEditor::setNames
 * Set the names list of the edited element
 * @param name_list
 */
void QETElementEditor::setNames(const NamesList &name_list)
{
	auto data = m_elmt_scene->elementData();
	data.m_names_list = name_list;
	m_elmt_scene->setElementData(data);
}

/**
 * @brief QETElementEditor::setLocation
 * Set the location to edit
 * @param location
 */
void QETElementEditor::setLocation(const ElementsLocation &location)
{
	m_location = location;
	m_opened_from_file = false;
	setReadOnly(!location.isWritable());
	updateTitle();
		//The fields in mm follow the scale of the new place
	LengthSpinBox::refreshAll(this);

}

/**
 * @brief QETElementEditor::location
 * @return The location of the edited element
 */
ElementsLocation QETElementEditor::location() const {
	return m_location;
}

/**
	@brief QETElementEditor::pxPerMm
	@return how many pixels make a millimetre for the symbol being edited:
	its project's scale when the project is drawn to scale, else 2 px/mm
	(ESEventMeasure::pxPerMmFor()). The tape measure and the fields in
	millimetres use it.
*/
qreal QETElementEditor::pxPerMm() const
{
	return ESEventMeasure::pxPerMmFor(m_location.project());
}

/**
 * @brief QETElementEditor::setFileName
 * Set the file name of the edited element
 * @param file_name
 */
void QETElementEditor::setFileName(const QString &file_name)
{
	m_file_name = file_name;
	m_opened_from_file = true;
	bool must_be_read_only = !QFileInfo(file_name).isWritable();
	if (isReadOnly() != must_be_read_only) {
		setReadOnly(must_be_read_only);
	}
	updateTitle();
}

/**
 * @brief QETElementEditor::fileName
 * @return the file name of this element
 */
QString QETElementEditor::fileName() const {
	return m_file_name;
}

void QETElementEditor::setReadOnly(bool ro)
{
	m_read_only = ro;
	m_view->setInteractive(!ro);
	updateAction();
}

bool QETElementEditor::isReadOnly() const {
	return m_read_only;
}

/**
 * @brief QETElementEditor::fromFile
 * Open an element from @filepath
 * @param filepath
 */
void QETElementEditor::fromFile(const QString &filepath)
{
	bool state_ = true;
	QString error_message;


	QFileInfo infos_file(filepath);
	if (!infos_file.exists() || !infos_file.isFile())
	{
		state_ = false;
		error_message = QString(tr("The file %1 does not exist.", "message box content")).arg(filepath);
	}

	QFile file(filepath);
	if (state_ && !file.open(QIODevice::ReadOnly)) {
		state_ = false;
		error_message = QString(tr("Unable to open the file %1.", "message box content")).arg(filepath);
	}

	QDomDocument document_xml;
	if (state_) {
		if (!document_xml.setContent(&file)) {
			state_ = false;
			error_message = tr("This file is not a valid XML document", "message box content");
		}
		file.close();
	}

	if (!state_) {
		QET::QetMessageBox::critical(this, tr("Error", "toolbar title"), error_message);
		return;
	}

	m_elmt_scene -> fromXml(document_xml);
	fillPartsList();

	if (!infos_file.isWritable())
	{
		QET::QetMessageBox::warning(
			this,
			tr("Read only edition", "message box title"),
			tr("You are not allowed to modify this element. Thus it will be edited read-only.", "message box content")
		);
		setReadOnly(true);
	}
	else {
		setReadOnly(false);
	}

	// memorise le fichier
	m_article_source = document_xml.documentElement();
	setFileName(filepath);
	QETApp::elementsRecentFiles() -> fileWasOpened(filepath);
	updateAction();
}

// Article records belong to the footprint definition, not to its primitives.
// Read them at save time so schematic edits made while drawing are retained.
QDomDocument QETElementEditor::definitionForSave() const
{
	auto document = m_elmt_scene->toXml();
	auto root = document.documentElement();
	if (root.attribute("link_type") == QLatin1String("thumbnail")) {
		for (auto article = m_article_source.firstChildElement("panel_article");
		     !article.isNull(); article = article.nextSiblingElement("panel_article"))
			root.appendChild(document.importNode(article, true));
	}
	return document;
}

/**
 * @brief QETElementEditor::toFile
 * Save to a file the current edited element
 * @param filepath : path of the file
 * @return true if success
 */
bool QETElementEditor::toFile(const QString &filepath)
{
	m_elmt_scene -> clearEventInterface();
	m_elmt_scene -> clearSelection();
	UncheckAddPrimitive();

	QDomDocument element_xml = definitionForSave();
	bool writing = QET::writeXmlFile(element_xml, filepath);
	if (!writing) {
		QET::QetMessageBox::warning(
			this,
			tr("Error", "message box title"),
			tr("Unable to write to this file", "message box content")
		);
	}
	if (writing) m_article_source = element_xml.documentElement();
	return(writing);
}

/**
 * @brief QETElementEditor::fromLocation
 * Location of an element to edit.
 */
void QETElementEditor::fromLocation(const ElementsLocation &location)
{
	if (!location.isElement()) {
		QET::QetMessageBox::critical(this,
									 tr("Non-existent element.", "message box title"),
									 tr("The chosen virtual path does not match an element.", "message box content"));
		return;
	}
	if (!location.exist()) {
		QET::QetMessageBox::critical(this,
									 tr("Non-existent element.", "message box title"),
									 tr("The element does not exist.", "message box content"));
		return;
	}

		//The file must be an xml document
	QDomDocument document_xml;
	m_article_source = location.xml();
	QDomNode node = document_xml.importNode(m_article_source, true);
	document_xml.appendChild(node);

		//Load the element
	m_elmt_scene -> fromXml(document_xml);
	fillPartsList();

		//location is read only
	if (!location.isWritable()) {
		QET::QetMessageBox::warning(this,
									tr("Read only edition", "message box title"),
									tr("You are not allowed to modify this element. Thus it will be edited read-only.", "message box content"));
		setReadOnly(true);
	}
	else {
		setReadOnly(false);
	}

	setLocation(location);
	updateAction();
}

namespace {
/**
	@brief buildFoliosToFollow
	Before the embedded element @p copy is replaced, build the folios not
	opened yet where it is placed, if its placed elements are to follow
	their moved terminals (Element::followMovedTerminals()). Built after,
	they would have the new terminals but the texts as saved, and nothing
	left to tell that they should follow.
	@param now : the definition about to replace the one of @p copy
*/
void buildFoliosToFollow(QETProject *project, const ElementsLocation &copy,
			 const QDomElement &now)
{
	if (!project || !Element::editFollowsMovedTerminals())
		return;
	const auto terminals = [](const QDomElement &definition) {
		QList<QPair<double, double>> places;
		for (const QDomElement &terminal :
			 QET::findInDomElement(definition, QStringLiteral("description"), QStringLiteral("terminal")))
			places << qMakePair(terminal.attribute(QStringLiteral("x")).toDouble(),
					    terminal.attribute(QStringLiteral("y")).toDouble());
		std::sort(places.begin(), places.end());
		return places;
	};
	if (terminals(copy.xml()) != terminals(now))
		project->buildFoliosHoldingElement(copy);
}
}

/**
 * @brief QETElementEditor::toLocation
 * Save the edited element into @location
 * @param location
 * @return true if successfully saved
 */
bool QETElementEditor::toLocation(const ElementsLocation &location)
{
	m_elmt_scene -> clearEventInterface();
	m_elmt_scene -> clearSelection();
	UncheckAddPrimitive();

	if (!m_opened_from_file && location.isProject() && location == m_location)
		m_article_source = location.xml();
	const QDomElement previous = location.xml().cloneNode(true).toElement();
	const QDomDocument definition = definitionForSave();
	if (location.isProject())
		buildFoliosToFollow(location.project(), location, definition.documentElement());
	if (!location.setXml(definition)) {
		QET::QetMessageBox::critical(this,
									 tr("Error", "message box title"),
									 tr("Unable to save the element", "message box content"));
		return(false);
	}

		//setXml() just wrote the new drawing to disk, but the preview shown
		//in the elements panel comes from two caches keyed by path+uuid that
		//nothing here has told about the change: ElementPictureFactory's
		//in-memory picture cache and ElementsCollectionCache's on-disk
		//SQLite cache (see ElementsLocation::icon()). locationWasSaved()
		//(elementscollectionwidget.cpp) re-reads the icon right after this
		//call returns, but both caches still hand back the pre-edit pixmap,
		//so the panel keeps showing the stale preview until the whole
		//collection is reloaded. Drop and rebuild them here.
	ElementPictureFactory::instance()->dropCache(location);
	if (ElementsCollectionCache *cache = QETApp::collectionCache()) {
		if (cache->fetchData(location)) {
			const QUuid uuid = ElementsCollectionCache::cacheUuid(location);
			cache->cacheName(location.toString(), uuid);
			cache->cachePixmap(location.toString(), uuid);
		}
	}

	m_article_source = location.xml();
	if (location.isProject())
		location.project()->setModified(true);
	redrawPlacedElements(location, previous);
	return(true);
}

/**
	@brief QETElementEditor::redrawPlacedElements
	Show a saved element on the folios at once. Saved into a project's own
	copy, the placed elements of that copy are redrawn. Saved into a
	collection, with ElementsLocation::findsAndEditsCollectionSource(),
	every open project that took the element from there gets the new
	version (as "Update elements from the collections" does for it alone)
	and its placed elements are redrawn. A new size or hotspot is taken
	over. An element whose terminals changed keeps its old drawing, unless
	they only moved and Element::editFollowsMovedTerminals() is on: then
	they move on the folio too, with their conductors
	(Element::followMovedTerminals()).
	@param saved : the location just written
	@param previous : what was there before, for the texts of the placed
	elements to follow; may be null
*/
void QETElementEditor::redrawPlacedElements(const ElementsLocation &saved,
					    const QDomElement &previous)
{
	const bool follow = Element::editFollowsMovedTerminals();
	const auto redraw = [follow](QETProject *project, const ElementsLocation &copy,
				     const QDomElement &previous) {
		ElementPictureFactory::instance()->dropCache(copy);
		for (Diagram *diagram : project->builtFolios())
			for (Element *element : diagram->elements())
				if (element->location() == copy
					&& element->reloadPicture(true)
						== Element::ReloadPictureResult::GeometryChanged
					&& follow
					&& element->followMovedTerminals(previous))
					element->reloadPicture(true);
	};

	if (saved.isProject()) {
		if (QETProject *project = saved.project())
			redraw(project, saved, previous);
		return;
	}
	if (!saved.isFileSystem() || !ElementsLocation::findsAndEditsCollectionSource())
		return;

	const QString saved_path = saved.fileSystemPath();
	for (QETProject *project : QETApp::registeredProjects()) {
		if (!project || project->isReadOnly())
			continue;
		for (const QETProject::OutdatedElement &outdated : project->outdatedElements()) {
			if (outdated.source.fileSystemPath() != saved_path)
				continue;
			const QDomElement embedded = outdated.embedded.xml().cloneNode(true).toElement();
			buildFoliosToFollow(project, outdated.embedded, outdated.source.xml());
			project->updateElement(outdated);
			project->setModified(true);
			redraw(project, outdated.embedded, embedded);
		}
	}
}

/**
 * @brief QETElementEditor::isEditing
 * @param location
 * @return true if this editor is currently
 * editing element of location
 */
bool QETElementEditor::isEditing(const ElementsLocation &location)
{
	if (m_opened_from_file)
	{
		auto r = QET::compareCanonicalFilePaths(
					 m_file_name,
					 QETApp::realPath(location.toString()));
		return r;
	}
	else {
		return(location == m_location);
	}
}

/**
 * @brief QETElementEditor::isEditing
 * @param filepath
 * @return true if this editor is currently
 * editing element at filepath.
 */
bool QETElementEditor::isEditing(const QString &filepath)
{
	QString current_filepath;
	if (m_opened_from_file) {
		current_filepath = m_file_name;
	} else {
		current_filepath = QETApp::realPath(m_location.toString());
	}

	auto r = QET::compareCanonicalFilePaths(
				 current_filepath,
				 filepath);
	return r;
}

/**
 * @brief QETElementEditor::elementScene
 * @return
 */
ElementScene *QETElementEditor::elementScene() const {
	return m_elmt_scene;
}

/**
 * @brief QETElementEditor::elementView
 * @return
 */
ElementView *QETElementEditor::elementView() const {
	return m_view;
}

/**
 * @brief QETElementEditor::pasteOffset
 * @return the vertical and horizontal paste offset
 */
QPointF QETElementEditor::pasteOffset()
{
	QPointF paste_offset(5.0, 0.0);
	return(paste_offset);
}

/**
 * @brief QETElementEditor::getOpenElementFileName
 * Ask user to open a file who must be an element.
 * @param parent
 * @param dir
 * @return
 */
QString QETElementEditor::getOpenElementFileName(QWidget *parent, const QString &dir)
{
	QString user_filename = QFileDialog::getOpenFileName(
		parent,
		tr("Open a file", "dialog title"),
		dir.isEmpty() ? QETApp::customElementsDir() : dir,
		tr(
			"QElectroTech elements "
			"(*.elmt);;XML files (*.xml);;All "
			"files (*)",
			"filetypes allowed when opening an element file"
		)
	);
	return(user_filename);
}

/**
 * @brief QETElementEditor::updateTitle
 * Update the title of the windows
 */
void QETElementEditor::updateTitle()
{
	QString title = m_min_title;
	title += " - " + m_elmt_scene->elementData().m_names_list.name() + " ";
	if (!m_file_name.isEmpty() || !m_location.isNull()) {
		if (!m_elmt_scene -> undoStack().isClean()) {
			title += tr("[Changed]", "window title tag");
		}
	}
	if (isReadOnly()) {
		title += tr(" [Read only]", "window title tag");
	}
	setWindowTitle(title);
}

/**
 * @brief QETElementEditor::fillPartsList
 */
void QETElementEditor::fillPartsList()
{
	m_parts_list -> blockSignals(true);
	m_parts_list -> clear();
	QList<QGraphicsItem *> qgis = m_elmt_scene -> zItems();

	QSettings settings;
	int maxParts = settings.value("elementeditor/max-parts-element-editor-list", 200).toInt();
	if (qgis.count() <= maxParts)
	{
		for (int j = qgis.count() - 1 ; j >= 0 ; -- j)
		{
			QGraphicsItem *qgi = qgis[j];
			if (CustomElementPart *cep = dynamic_cast<CustomElementPart *>(qgi))
			{
				QString part_desc = cep -> name();
				if (PartTerminal *terminal = dynamic_cast<PartTerminal *>(qgi)) {
					const auto t_name { terminal->terminalName() } ;
					if (!t_name.isEmpty()) {
						part_desc += QLatin1String(" : ") + t_name;
					}
				}
				QListWidgetItem *qlwi = new QListWidgetItem(part_desc);
					// Qt declares the QGraphicsItem* metatype itself, so this
					// works on Qt 5 and Qt 6 alike. Without the stored pointer
					// the parts list loses its item association and selecting
					// a part no longer selects it on the canvas.
				QVariant v = QVariant::fromValue(qgi);
				qlwi -> setData(42, v);
				m_parts_list -> addItem(qlwi);
				qlwi -> setSelected(qgi -> isSelected());
			}
		}
	}
	else {
		m_parts_list -> addItem(new QListWidgetItem(tr("Too many primitives, list not generated: %1").arg(qgis.count())));
	}
	m_parts_list -> blockSignals(false);
}

/**
 * @brief QETElementEditor::UncheckAddPrimitive
 */
void QETElementEditor::UncheckAddPrimitive() {
	for (auto action : m_add_part_action_grp->actions()) {
		action->setChecked(false);
	}
	if (m_tape_measure_action) {
		m_tape_measure_action->setChecked(false);
	}
}

/**
 * @brief QETElementEditor::updateCurrentPartEditor
 */
void QETElementEditor::updateCurrentPartEditor()
{
	if (!m_tools_dock_stack -> currentIndex()) {
		return;
	}

	if (ElementItemEditor *current_editor = dynamic_cast<ElementItemEditor *>(m_tools_dock_stack -> widget(1))) {
		current_editor -> updateForm();
	}
}

/**
 * @brief QETElementEditor::updateInformations
 * Update the information and editor dock.
 */
void QETElementEditor::updateInformations()
{
	QList<QGraphicsItem *> selected_qgis = m_elmt_scene -> selectedItems();
	if (selected_qgis.isEmpty())
	{
		clearToolsDock();
		m_default_informations -> setText(tr("%n selected parts.",
											 "",
											 selected_qgis.size()));
		m_default_informations -> setAlignment(Qt::AlignHCenter | Qt::AlignTop);
		m_tools_dock_stack -> setCurrentIndex(0);
		return;
	}

	QList<CustomElementPart *> cep_list;

	CustomElementPart* part = dynamic_cast<CustomElementPart *>(selected_qgis.first());
	QString selection_xml_name = part -> xmlName();
	bool same_xml_name = true;
	bool style_editable = true;
	for (QGraphicsItem *qgi: selected_qgis)
	{
		if (CustomElementPart *cep = dynamic_cast<CustomElementPart *>(qgi)) {
			cep_list << cep;
			if (cep -> xmlName() != selection_xml_name) {
				same_xml_name = false;
			}
		}
		else {
			style_editable = false;
			same_xml_name = false;
		}
	}
	if (style_editable) {
		style_editable = StyleEditor::isStyleEditable(cep_list);
	}

	if (same_xml_name)
	{
		if (   selection_xml_name == "text"
			|| selection_xml_name == "dynamic_text"
			|| selection_xml_name == "line"
			|| selection_xml_name == "rect"
			|| selection_xml_name == "ellipse"
			|| selection_xml_name == "arc")
		{
			//We add the editor widget
			ElementItemEditor *editor = static_cast<ElementItemEditor*>(m_editors[selection_xml_name]);
			if (m_tools_dock_stack -> widget(1) != editor) {
				clearToolsDock();
			}

#if TODO_LIST
#pragma message("@TODO Check if it takes longer than setting the parts again to the editor.")
#endif
			// TODO: Check if it takes longer than setting the parts again to the editor.
			bool equal = true;
			QList<CustomElementPart*> parts = editor -> currentParts();
			if (parts.length() == cep_list.length()) {
				for (auto cep: cep_list) {
					bool part_found = false;
					for (auto part: parts) {
						if (part == cep) {
							part_found = true;
							break;
						}
					}
					if (!part_found) {
						equal = false;
						break;
					}
				}
			}
			else {
				equal = false;
			}

			if (editor) {
				bool success = true;
				if (equal == false) {
					success = editor -> setParts(cep_list);
				}
				if (success) {
					if (m_tools_dock_stack -> widget(1) != editor) {
						m_tools_dock_stack -> insertWidget(1, editor);
					}
					m_tools_dock_stack -> setCurrentIndex(1);
				}
				else {
					qDebug() << "Editor refused part.";
					clearToolsDock();
					m_tools_dock_stack->setCurrentIndex(0);
				}
			}
			return;
		}
		else if (cep_list.length() == 1 &&
				 (selection_xml_name == "polygon" || selection_xml_name == "terminal"
				  || selection_xml_name == "image"))
		{
#if TODO_LIST
#pragma message("@TODO maybe allowing multipart edit when number of points is the same?")
#endif
			// multi edit for polygons makes no sense
			// TODO: maybe allowing multipart edit when number of points is the same?
			//We add the editor widget
			ElementItemEditor *editor = static_cast<ElementItemEditor*>(m_editors[selection_xml_name]);
			if (m_tools_dock_stack -> widget(1) != editor) {
				clearToolsDock();
			}
			CustomElementPart* part = editor -> currentPart();
			bool equal = part == cep_list.first();

			if (editor) {
				bool success = true;
				if (equal == false) {
					success = editor -> setPart(cep_list.first());
				}
				if (success) {
					if (m_tools_dock_stack -> widget(1) != editor) {
						m_tools_dock_stack -> insertWidget(1, editor);
					}
					m_tools_dock_stack -> setCurrentIndex(1);
				}
				else {
					qDebug() << "Editor refused part.";
					clearToolsDock();
					m_tools_dock_stack->setCurrentIndex(0);
				}
			}
			return;

		}
		else {
			qDebug() << "Multiedit not supported for: " << cep_list.first() -> xmlName();
		}

	}

	//There's several parts selecteds and all can be edited by style editor.
	if (style_editable) {
		ElementItemEditor *selection_editor = m_editors["style"];
		if (m_tools_dock_stack -> widget(1) != selection_editor) {
			clearToolsDock();
		}
		if (selection_editor) {
			if (selection_editor -> setParts(cep_list)) {
				if (m_tools_dock_stack -> widget(1) != selection_editor) {
					m_tools_dock_stack -> insertWidget(1, selection_editor);
				}
				m_tools_dock_stack -> setCurrentIndex(1);
			}
			else {
				qDebug() << "Editor refused part.";
				clearToolsDock();
				m_tools_dock_stack->setCurrentIndex(0);
			}
		}
	}
	//Else we only display the number of selected items
	else {
		clearToolsDock();
		m_default_informations -> setText(tr("%n selected parts.",
											 "",
											 selected_qgis.size()));
		m_default_informations -> setAlignment(Qt::AlignHCenter | Qt::AlignTop);
		m_tools_dock_stack -> setCurrentIndex(0);
	}
}

/**
 * @brief QETElementEditor::updatePartsList
 */
void QETElementEditor::updatePartsList()
{
	int items_count = m_elmt_scene -> items().count();
	QSettings settings;
  const int maxParts = settings.value("elementeditor/max-parts-element-editor-list", 200).toInt();
	if (m_parts_list -> count() != items_count) {
		fillPartsList();
	}
	else if (items_count <= maxParts) {
		m_parts_list -> blockSignals(true);
		int i = 0;
		QList<QGraphicsItem *> items = m_elmt_scene -> zItems();
		for (int j = items.count() - 1 ; j >= 0 ; -- j) {
			QGraphicsItem *qgi = items[j];
			QListWidgetItem *qlwi = m_parts_list -> item(i);
			if (qlwi) qlwi -> setSelected(qgi -> isSelected());
			++ i;
		}
		m_parts_list -> blockSignals(false);
	}
}

/**
 * @brief QETElementEditor::updateSelectionFromPartsList
 */
void QETElementEditor::updateSelectionFromPartsList()
{
	m_elmt_scene  -> blockSignals(true);
	m_parts_list -> blockSignals(true);
	for (int i = 0 ; i < m_parts_list -> count() ; ++ i) {
		QListWidgetItem *qlwi = m_parts_list -> item(i);
		QGraphicsItem *qgi = qlwi -> data(42).value<QGraphicsItem *>();
		if (qgi) {
			qgi -> setSelected(qlwi -> isSelected());
		}
	}
	m_parts_list -> blockSignals(false);
	m_elmt_scene -> blockSignals(false);
		//selectionChanged was blocked above, so the selection decorator must be
		//updated by hand, otherwise dragging moves only the part under the cursor
	m_elmt_scene -> managePrimitivesGroups();
	updateInformations();
	updateAction();
}

/**
 * @brief QETElementEditor::checkElement
 * Do several check about element
 * @return true if there is no error
 */
bool QETElementEditor::checkElement()
{
		//List of warning and error
	typedef QPair<QString, QString> QETWarning;
	QList<QETWarning> warnings;
	QList<QETWarning> errors;

	// Warning #1: Element does not have (enough) terminals
	// (except for report and conductor definition, because they must have one terminal and this checking is done below)
	// (another exception: "thumbnails" aka "front-views" may/should not have terminals)
	if (!m_elmt_scene -> containsTerminals() &&
		!(m_elmt_scene->elementData().m_type & ElementData::AllReport) &&
		m_elmt_scene->elementData().m_type != ElementData::ConductorDefinition &&
		m_elmt_scene->elementData().m_type != ElementData::Thumbnail) {
		warnings << qMakePair(
			tr("Missing terminal", "warning title"),
							  tr(
								  "<br>Without terminal, the element can not be connected to "
								  "other elements via conductors.",
			"warning description"
							  )
		);
	}

	// Check folio report element
	if (m_elmt_scene->elementData().m_type & ElementData::AllReport)
	{
		int terminal =0;

		for(auto qgi : m_elmt_scene -> items()) {
			if (qgraphicsitem_cast<PartTerminal *>(qgi)) {
				terminal ++;
			}
		}

		//Error folio report must have only one terminal
		if (terminal != 1) {
			errors << qMakePair (tr("Missing terminal"),
								 tr("<br><b>Error</b>:<br>Sheet references must have a single "
								 "terminal.<br><b>Solution</b>:<br>Check that the element "
								 "has only one terminal"));
		}
	}

	// Check conductor definition element
	if (m_elmt_scene->elementData().m_type == ElementData::ConductorDefinition)
	{
		int terminal =0;

		for(auto qgi : m_elmt_scene -> items()) {
			if (qgraphicsitem_cast<PartTerminal *>(qgi)) {
				terminal ++;
			}
		}

		// Error: Conductor definition must have exactly one terminal
		if (terminal != 1) {
			errors << qMakePair (tr("Incorrect number of terminals"),
								 tr("<br><b>Error</b>:<br>Conductor definitions can only have one "
								 "terminal.<br><b>Solution</b>:<br>Verify that the element has only one "
								 "terminal"));
		}
	}

	// Check terminal names: repeated names are an error, missing names a warning
	if (QSettings().value(TerminalNameCheck::settings_key, true).toBool())
	{
		QList<PartTerminal *> terminals;
		QStringList names;
		for (auto qgi : m_elmt_scene -> items()) {
			if (auto terminal = qgraphicsitem_cast<PartTerminal *>(qgi)) {
				terminals << terminal;
				names << terminal -> terminalName();
			}
		}

		const auto repeated = TerminalNameCheck::repeatedNames(names);
		if (!repeated.isEmpty())
		{
			errors << qMakePair (tr("Duplicate terminal names"),
								 tr("<br><b>Error</b>:<br>Several terminals have the same name: "
								 "%1.<br><b>Solution</b>:<br>Give each terminal a unique name, for "
								 "example N.1 and N.2. The terminals concerned are selected.")
								 .arg(TerminalNameCheck::describe(repeated).toHtmlEscaped()));

			m_elmt_scene -> clearSelection();
			for (auto terminal : terminals) {
				for (const auto &entry : repeated) {
					if (terminal -> terminalName().trimmed() == entry.first) {
						terminal -> setSelected(true);
					}
				}
			}
		}

		const int unnamed = TerminalNameCheck::unnamedCount(names);
		if (unnamed &&
			!(m_elmt_scene->elementData().m_type & ElementData::AllReport) &&
			m_elmt_scene->elementData().m_type != ElementData::ConductorDefinition &&
			m_elmt_scene->elementData().m_type != ElementData::Thumbnail)
		{
			warnings << qMakePair (tr("Terminals without a name"),
								   tr("<br>%n terminals without a name. Without unique terminal "
								   "names, the wiring list (what connects to what) cannot "
								   "name each terminal, so it cannot be used to wire the "
								   "cabinet in the workshop.", "", unnamed));
		}
	}

	if (!errors.count() && !warnings.count()) {
		return(true);
	}

		// Display warnings
	QString dialog_message = tr("The verification of this element generated", "message box content");

	if (errors.size()) {
		dialog_message += QString(tr(" %n errors", "errors", errors.size()));
	}

	if (warnings.size()) {
		if (errors.size()) {
			dialog_message += QString (tr(" and"));
		}
		dialog_message += QString (tr(" %n Warnings", "warnings", warnings.size()));
	}
	dialog_message += " :";

	dialog_message += "<ol>";
	QList<QETWarning> total = warnings << errors;
	for(QETWarning warning : total)
	{
		dialog_message += "<li>";
		dialog_message += QString(
							  tr("<b>%1</b> : %2", "warning title: warning description")
							  ).arg(warning.first).arg(warning.second);
		dialog_message += "</li>";
	}
	dialog_message += "</ol>";

	if (errors.size()) {
		QMessageBox::critical(this, tr("Errors"), dialog_message);
	}
	else {
		QMessageBox::warning(this, tr("Warnings"), dialog_message);
	}

		//if error == 0 that means they are only warning, we return true.
	if (errors.count() == 0) {
		return(true);
	}
	return false;
}

/**
 * @brief QETElementEditor::event
 * @param event
 * @return
 */
bool QETElementEditor::event(QEvent *event)
{
	if (m_first_activation && event->type() == QEvent::WindowActivate) {
		m_first_activation = false;
		QTimer::singleShot(250, m_view, &ElementView::zoomFit);
	}

	return QMainWindow::event(event);
}

/**
 * @brief QETElementEditor::openElement
 * OPen an element from @filepath
 * @param filepath
 */
void QETElementEditor::openElement(const QString &filepath)
{
	if (filepath.isEmpty()) {
		return;
	}
		// we have to test the file existence here because QETApp::openElementFiles()
		// will discard non-existent files through QFileInfo::canonicalFilePath()
	if (!QFile::exists(filepath)) {
		QET::QetMessageBox::critical(
			this,
			tr("Unable to open file", "message box title"),
			QString(
				tr("It appears the %1 file which you are trying to open does "
				"not exist or does not exist anymore.")
			).arg(filepath)
		);
	}
	QETApp::instance() -> openElementFiles(QStringList() << filepath);
}

/**
 * @brief QETElementEditor::closeEvent
 * @param qce
 */
void QETElementEditor::closeEvent(QCloseEvent *qce)
{
		//This editor is a plain QMainWindow, not a QETMainWindow, so the
		//guard QETMainWindow::event() applies to the other editors is
		//applied here instead -- before canClose(), which itself opens a
		//modal dialog.
	if (QETMainWindow::refuseCloseWhileModal(qce)) {
		return;
	}
	if (canClose()) {
		writeSettings();
		setAttribute(Qt::WA_DeleteOnClose);
		m_elmt_scene -> reset();
		qce -> accept();
	}
	else {
		qce -> ignore();
	}
}

/**
 * @brief QETElementEditor::canClose
 * @return
 */
bool QETElementEditor::canClose()
{
	if (m_elmt_scene -> undoStack().isClean()) {
		return(true);
	}
		//First ask user to save
	QMessageBox::StandardButton answer = QET::QetMessageBox::question(
		this,
		tr("Save current element?", "dialog title"),
		QString(
			tr(
				"Do you wish to save the element %1?",
				"dialog content - %1 is an element name"
			)
		).arg(m_elmt_scene->elementData().m_names_list.name()),
		QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
		QMessageBox::Cancel
	);

	bool result;
	switch(answer) {
		case QMessageBox::Cancel: {
			result = false;
			break;
		}
		case QMessageBox::Yes: {
			result = on_m_save_action_triggered();
			break;
		}
		default: {
			result = true;
		}
	}
	return(result);
}

/**
 * @brief QETElementEditor::readSettings
 * Read some setting about this widget in the QSetting
 * of qelectrotech
 */
void QETElementEditor::readSettings()
{
	QSettings settings;

		//In the browser (WebAssembly) the window fills the page: a saved
		//size would leave it in a corner of the page
#ifndef Q_OS_WASM
	QVariant geometry = settings.value("elementeditor/geometry");
	if (geometry.isValid()) {
		restoreGeometry(geometry.toByteArray());
	}
#endif

	auto data = m_elmt_scene->elementData();
	data.m_drawing_information = settings.value("elementeditor/default-informations", "").toString();
	m_elmt_scene->setElementData(data);
}

/**
 * @brief QETElementEditor::readSettingsState
 * Restore the window state (docks, toolbars).
 * Must be called AFTER show() in Qt6 for restoreState() to work correctly.
 */
void QETElementEditor::readSettingsState()
{
	QSettings settings;

	QVariant state = settings.value("elementeditor/state");
	if (state.isValid()) {
		if (!MainWindowState::restore(this, state.toByteArray())) {
			settings.remove("elementeditor/state");
		}
	}
}

/**
 * @brief QETElementEditor::writeSettings
 * Write some setting of this widget in the
 * QSetting of qelectrotech
 */
void QETElementEditor::writeSettings() const
{
	QSettings settings;
	settings.setValue("elementeditor/geometry", saveGeometry());
	settings.setValue("elementeditor/state", saveState());
}

/**
 * @brief QETElementEditor::setupActions
 */
void QETElementEditor::setupActions()
{
	m_undo_action = m_elmt_scene -> undoStack().createUndoAction(this, tr("Undo", "fr: Annuler"));
	m_redo_action = m_elmt_scene -> undoStack().createRedoAction(this, tr("Redo"));
	m_undo_action -> setIcon(QET::Icons::EditUndo);
	m_redo_action -> setIcon(QET::Icons::EditRedo);
	ShortcutManager::instance().registerAction(m_undo_action, "elementeditor.undo", tr("Element editors"), QKeySequence::Undo);
	ShortcutManager::instance().registerAction(m_redo_action, "elementeditor.redo", tr("Element editors"), QKeySequence::Redo);
	ui->m_undo_toolbar->addAction(m_undo_action);
	ui->m_undo_toolbar->addAction(m_redo_action);

	ShortcutManager::instance().registerAction(ui->m_new_action, "elementeditor.new", tr("Element editors"), QKeySequence::New);
	ShortcutManager::instance().registerAction(ui->m_open_action, "elementeditor.open", tr("Element editors"), QKeySequence::Open);
	ShortcutManager::instance().registerAction(ui->m_open_from_file_action, "elementeditor.open_from_file", tr("Element editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_O);
	ShortcutManager::instance().registerAction(ui->m_save_action, "elementeditor.save", tr("Element editors"), QKeySequence::Save);
	ShortcutManager::instance().registerAction(ui->m_save_as_file_action, "elementeditor.save_as_file", tr("Element editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_S);
	ShortcutManager::instance().registerAction(ui->m_select_all_act, "elementeditor.select_all", tr("Element editors"), QKeySequence::SelectAll);
	ShortcutManager::instance().registerAction(ui->m_deselect_all_action, "elementeditor.deselect_all", tr("Element editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_A);
	ShortcutManager::instance().registerAction(ui->m_revert_selection_action, "elementeditor.revert_selection", tr("Element editors"), Qt::CTRL | Qt::Key_I);
	ShortcutManager::instance().registerAction(ui->m_cut_action, "elementeditor.cut", tr("Element editors"), QKeySequence::Cut);
	ShortcutManager::instance().registerAction(ui->m_copy_action, "elementeditor.copy", tr("Element editors"), QKeySequence::Copy);
	ShortcutManager::instance().registerAction(ui->m_paste_action, "elementeditor.paste", tr("Element editors"), QKeySequence::Paste);
	ShortcutManager::instance().registerAction(ui->m_paste_in_area_action, "elementeditor.paste_in_area", tr("Element editors"), Qt::CTRL | Qt::SHIFT | Qt::Key_V);
	ShortcutManager::instance().registerAction(ui->m_edit_names_action, "elementeditor.edit_names", tr("Element editors"), Qt::CTRL | Qt::Key_E);
	ShortcutManager::instance().registerAction(ui->m_edit_author_action, "elementeditor.edit_author", tr("Element editors"), Qt::CTRL | Qt::Key_Y);

#ifdef Q_OS_MAC
	ShortcutManager::instance().registerAction(ui->m_delete_action, "elementeditor.delete", tr("Element editors"), Qt::Key_Backspace);
	ShortcutManager::instance().registerAction(ui->m_quit_action, "elementeditor.quit", tr("Element editors"), Qt::CTRL | Qt::Key_W);
#else
	ShortcutManager::instance().registerAction(ui->m_delete_action, "elementeditor.delete", tr("Element editors"), Qt::Key_Delete);
	ShortcutManager::instance().registerAction(ui->m_quit_action, "elementeditor.quit", tr("Element editors"), Qt::CTRL | Qt::Key_Q);
#endif

		//Depth action
	m_depth_action_group = QET::depthActionGroup(this);
	connect(m_depth_action_group, &QActionGroup::triggered, [this](QAction *action) {
		this -> elementScene() -> undoStack().push(
			new ChangeZValueCommand(this -> elementScene(), action -> data().value<QET::DepthOption>()));
		emit(this -> elementScene() -> partsZValueChanged());
	});
	auto depth_toolbar = addToolBar(tr("Depth", "toolbar title"));
	depth_toolbar -> setObjectName("depth_toolbar");
	depth_toolbar -> addActions(m_depth_action_group -> actions());
	addToolBar(Qt::TopToolBarArea, depth_toolbar);

		//Rotate action
	ShortcutManager::instance().registerAction(ui->m_rotate_action, "elementeditor.rotate", tr("Element editors"), Qt::Key_Space);
	connect(ui->m_rotate_action, &QAction::triggered, [this]() {this -> elementScene() -> undoStack().push(new RotateElementsCommand(this->elementScene()));});

		//Rotate Fine action = rotate with smaller inkrement
	ShortcutManager::instance().registerAction(ui->m_rotateFine_action, "elementeditor.rotate_fine", tr("Element editors"), Qt::CTRL | Qt::Key_Space);
	connect(ui->m_rotateFine_action, &QAction::triggered, [this]() {this -> elementScene() -> undoStack().push(new RotateFineElementsCommand(this->elementScene()));});

		//Flip action
	ShortcutManager::instance().registerAction(ui->m_flip_action, "elementeditor.flip", tr("Element editors"), Qt::Key_F);
	connect(ui->m_flip_action, &QAction::triggered, [this]() {this -> elementScene() -> undoStack().push(new FlipElementsCommand(this->elementScene()));});

		//Mirror action
	ShortcutManager::instance().registerAction(ui->m_mirror_action, "elementeditor.mirror", tr("Element editors"), Qt::Key_M);
	connect(ui->m_mirror_action, &QAction::triggered, [this]() {this -> elementScene() -> undoStack().push(new MirrorElementsCommand(this->elementScene()));});

		//Scale the whole element by a factor that keeps its terminals on the grid
	m_scale_element_action = new QAction(tr("Scale the element..."), this);
	ui->m_edit_menu->addAction(m_scale_element_action);
	ShortcutManager::instance().registerAction(m_scale_element_action, "elementeditor.scale_element", tr("Element editors"), QKeySequence());
	connect(m_scale_element_action, &QAction::triggered, this, &QETElementEditor::scaleElement);


		//Zoom action
	ShortcutManager::instance().registerAction(ui->m_zoom_in_action, "elementeditor.zoom_in", tr("Element editors"), QKeySequence::ZoomIn);
	ShortcutManager::instance().registerAction(ui->m_zoom_out_action, "elementeditor.zoom_out", tr("Element editors"), QKeySequence::ZoomOut);
	ShortcutManager::instance().registerAction(ui->m_zoom_fit_best_action, "elementeditor.zoom_fit_best", tr("Element editors"), Qt::CTRL | Qt::Key_9);
	ShortcutManager::instance().registerAction(ui->m_zoom_original_action, "elementeditor.zoom_original", tr("Element editors"), Qt::CTRL | Qt::Key_0);

		//Add primitive actions
	m_add_part_action_grp = new QActionGroup(this);

	auto *add_line               = new QAction(QET::Icons::PartLine,      tr("Add a line"),                m_add_part_action_grp);
	auto *add_rectangle          = new QAction(QET::Icons::PartRectangle, tr("Add a rectangle"),             m_add_part_action_grp);
	auto *add_ellipse            = new QAction(QET::Icons::PartEllipse,   tr("Add an ellipse"),              m_add_part_action_grp);
	auto *add_polygon            = new QAction(QET::Icons::PartPolygon,   tr("Add a polygon"),              m_add_part_action_grp);
	auto *add_text               = new QAction(QET::Icons::PartText,      tr("Add text"),                 m_add_part_action_grp);
	auto *add_arc                = new QAction(QET::Icons::PartArc,       tr("Add an arc"),         m_add_part_action_grp);
	auto *add_terminal           = new QAction(QET::Icons::Terminal,      tr("Add a terminal"),                m_add_part_action_grp);
	auto *add_ring_terminal      = new QAction(terminalToolIcon(palette().windowText().color(), false),
											   tr("Add a terminal on a circle"), m_add_part_action_grp);
	auto *add_pin_terminal       = new QAction(terminalToolIcon(palette().windowText().color(), true),
											   tr("Add a connector pin"),        m_add_part_action_grp);
	auto *add_dynamic_text_field = new QAction(QET::Icons::PartTextField, tr("Add a dynamic text field"), m_add_part_action_grp);
	auto *add_image              = new QAction(QET::Icons::InsertImage,   tr("Add a picture"),
											   m_add_part_action_grp);

	for (auto action : m_add_part_action_grp->actions()) {
		action -> setCheckable(true);
	}

	connect(add_line,      &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddLine(m_elmt_scene));});
	connect(add_rectangle, &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddRect(m_elmt_scene));});
	connect(add_ellipse,   &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddEllipse(m_elmt_scene));});
	connect(add_polygon,   &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddPolygon(m_elmt_scene));});
	connect(add_text,      &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddText(m_elmt_scene));});
	connect(add_arc,       &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddArc(m_elmt_scene));});
	connect(add_terminal,  &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddTerminal(m_elmt_scene));});
	connect(add_ring_terminal, &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddTerminal(m_elmt_scene, ESEventAddTerminal::Style::Circle));});
	connect(add_pin_terminal,  &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddTerminal(m_elmt_scene, ESEventAddTerminal::Style::Pin));});
	connect(add_dynamic_text_field, &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventAddDynamicTextField(m_elmt_scene));});
	connect(add_image, &QAction::triggered, [this]() {
		const QByteArray data = ImageEditor::chooseImageData(this);
		if (data.isEmpty()) {
			UncheckAddPrimitive();
			return;
		}
		m_elmt_scene->setEventInterface(new ESEventAddImage(m_elmt_scene, data));
	});

		//Draw first, then say where the symbol is inserted
	auto *set_origin = new QAction(QET::Icons::HotSpot, tr("Set the insertion point"), m_add_part_action_grp);
	set_origin->setCheckable(true);
	set_origin->setStatusTip(tr("Click a terminal or a corner: it becomes the point the symbol is placed by"));
	connect(set_origin, &QAction::triggered, [this]() {m_elmt_scene->setEventInterface(new ESEventSetOrigin(m_elmt_scene));});
	ShortcutManager::instance().registerAction(set_origin, "elementeditor.set_origin", tr("Element editors"), QKeySequence());

	add_polygon -> setStatusTip(tr("Double-click to finish the shape, Right click to cancel the last point"));
	add_text    -> setStatusTip(tr("Add non-editable element text in diagrams"));
	add_dynamic_text_field -> setStatusTip(tr("Add element text that can be edited in diagrams"));
	add_image -> setStatusTip(tr("Add a PNG, JPEG or SVG picture, saved inside the element"));

	auto parts_toolbar =  addToolBar(tr("Parts", "toolbar title"));
	parts_toolbar -> setAllowedAreas(Qt::AllToolBarAreas);
	parts_toolbar -> setObjectName("parts");
	parts_toolbar -> addActions(m_add_part_action_grp -> actions());

	m_tape_measure_action = new QAction(QET::Icons::DimensionLinear, tr("Tape measure"), this);
	m_tape_measure_action->setCheckable(true);
	m_tape_measure_action->setStatusTip(tr("Measure distance and angle between points"));
	connect(m_tape_measure_action, &QAction::triggered, [this]() {
		if (m_tape_measure_action->isChecked()) {
			for (auto action : m_add_part_action_grp->actions()) {
				action->setChecked(false);
			}
			m_elmt_scene->setEventInterface(new ESEventMeasure(m_elmt_scene, m_tape_measure_action));
		} else {
			m_elmt_scene->clearEventInterface();
		}
	});
	connect(m_add_part_action_grp, &QActionGroup::triggered, [this]() {
		if (m_tape_measure_action) {
			m_tape_measure_action->setChecked(false);
		}
	});

	ShortcutManager::instance().registerAction(m_tape_measure_action, "elementeditor.tape_measure", tr("Element editors"), QKeySequence());
	ui->m_edit_menu->addAction(m_tape_measure_action);

	m_clear_measure_action = new QAction(tr("Clear measurements"), this);
	m_clear_measure_action->setStatusTip(tr("Clear all tape measurements from the editor"));
	connect(m_clear_measure_action, &QAction::triggered, [this]() {
		if (m_elmt_scene) {
			m_elmt_scene->clearMeasureItems();
			if (statusBar()) {
				statusBar()->showMessage(tr("Measurements cleared"), 3000);
			}
		}
	});
	ui->m_edit_menu->addAction(m_clear_measure_action);

	parts_toolbar->addSeparator();
	parts_toolbar->addAction(m_tape_measure_action);
	addToolBar(Qt::LeftToolBarArea, parts_toolbar);

		//Background frame action: a visual-only reference rectangle, never
		//written to the saved .elmt file, to help proportion the drawing
		//against a representative folio surface.
	auto *toggle_background_frame_action = new QAction(QET::Icons::DocumentPrintFrame, tr("Show the background frame"), this);
	toggle_background_frame_action -> setCheckable(true);
	toggle_background_frame_action -> setChecked(m_elmt_scene -> backgroundFrameVisible());
	connect(toggle_background_frame_action, &QAction::toggled, m_elmt_scene, &ElementScene::setBackgroundFrameVisible);
	ShortcutManager::instance().registerAction(toggle_background_frame_action, "elementeditor.toggle_background_frame", tr("Element editors"), QKeySequence());
	ui->m_display_menu->addAction(toggle_background_frame_action);
	ui->m_view_toolbar->addAction(toggle_background_frame_action);

	auto *configure_background_frame_action = new QAction(tr("Background frame size..."), this);
	connect(configure_background_frame_action, &QAction::triggered, this, [this]() {
		QDialog dialog(this);
		dialog.setWindowTitle(tr("Background frame size"));
		auto *layout = new QFormLayout(&dialog);

		auto *width_spin = new QDoubleSpinBox(&dialog);
		width_spin -> setRange(1.0, 100000.0);
		width_spin -> setSuffix(tr(" px"));
		width_spin -> setValue(m_elmt_scene -> backgroundFrameSize().width());
		layout -> addRow(tr("Width"), width_spin);

		auto *height_spin = new QDoubleSpinBox(&dialog);
		height_spin -> setRange(1.0, 100000.0);
		height_spin -> setSuffix(tr(" px"));
		height_spin -> setValue(m_elmt_scene -> backgroundFrameSize().height());
		layout -> addRow(tr("Height"), height_spin);

		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
		connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		layout -> addRow(buttons);

		if (dialog.exec() == QDialog::Accepted) {
			m_elmt_scene -> setBackgroundFrameSize(QSizeF(width_spin -> value(), height_spin -> value()));
		}
	});
	ShortcutManager::instance().registerAction(configure_background_frame_action, "elementeditor.configure_background_frame", tr("Element editors"), QKeySequence());
	ui->m_display_menu->addAction(configure_background_frame_action);

		//The frame of the definition: what a click on the placed symbol
		//hits. Worked out by the editor, or set by hand.
	auto *frame_action = new QAction(tr("Selection frame..."), this);
	frame_action->setStatusTip(tr("The frame a click on the placed symbol hits: worked out from the drawing, or set by hand"));
	connect(frame_action, &QAction::triggered, this, [this]() {
		QDialog dialog(this);
		dialog.setWindowTitle(tr("Selection frame"));
		auto *layout = new QFormLayout(&dialog);
		auto *fixed = new QCheckBox(tr("Set by hand"), &dialog);
		layout->addRow(fixed);
		const QRect current = m_elmt_scene->definitionFrame();
		const auto spin = [&dialog](int value, int minimum) {
			auto *box = new QSpinBox(&dialog);
			box->setRange(minimum, 10000);
			box->setSingleStep(10);
			box->setValue(value);
			return box;
		};
		auto *left = spin(current.left(), -10000);
		auto *top = spin(current.top(), -10000);
		auto *width = spin(current.width(), 10);
		auto *height = spin(current.height(), 10);
		layout->addRow(tr("Left"), left);
		layout->addRow(tr("Top"), top);
		layout->addRow(tr("Width"), width);
		layout->addRow(tr("Height"), height);
		const auto enable = [=](bool on) {
			for (QSpinBox *box : {left, top, width, height})
				box->setEnabled(on);
		};
		connect(fixed, &QCheckBox::toggled, &dialog, enable);
		fixed->setChecked(!m_elmt_scene->fixedFrame().isNull());
		enable(fixed->isChecked());
		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
		connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		layout->addRow(buttons);
		if (dialog.exec() != QDialog::Accepted)
			return;
		const QRect after = fixed->isChecked()
				? QRect(left->value(), top->value(), width->value(), height->value())
				: QRect();
		if (after != m_elmt_scene->fixedFrame())
			m_elmt_scene->undoStack().push(
					new FixedFrameCommand(m_elmt_scene, m_elmt_scene->fixedFrame(), after));
	});
	ShortcutManager::instance().registerAction(frame_action, "elementeditor.selection_frame", tr("Element editors"), QKeySequence());
	ui->m_edit_menu->addAction(frame_action);
}

/**
 * @brief QETElementEditor::updateAction
 * Update actions
 */
void QETElementEditor::updateAction()
{
		//Action disabled if read only
	auto ro_list = m_add_part_action_grp->actions();
	ro_list << ui->m_paste_from_file_action
			<< ui->m_paste_from_element_action
			<< m_scale_element_action;
	for (auto action : std::as_const(ro_list)) {
		action->setDisabled(m_read_only);
	}

		//Changing what is selected does not change the element, so these stay
		//available when it is read only -- otherwise there is no way to pick
		//out the primitive you want to copy out of it.
	ui->m_select_all_act->setEnabled(true);
	ui->m_revert_selection_action->setEnabled(true);

		//Action enabled if a primitive is selected, and no part is being
		//added: Space rotates the part being added, not the selection (#1177)
	auto select_list = m_depth_action_group->actions();
	select_list << ui->m_cut_action
				<< ui->m_delete_action
				<< ui->m_rotate_action
				<< ui->m_rotateFine_action
				<< ui->m_flip_action
				<< ui->m_mirror_action;
	const bool has_selection = m_elmt_scene->selectedItems().count() > 0;
	const bool adding_part = m_elmt_scene->behavior() == ElementScene::AddPart;
	auto items_selected = !m_read_only && has_selection && !adding_part;
	for (auto action : std::as_const(select_list)) {
		action->setEnabled(items_selected);
	}

		//Copying only reads the element -- ElementScene::copy() serialises the
		//selection to the clipboard and touches nothing else -- so it is
		//allowed on a read-only element too. Cut, paste and delete above stay
		//disabled, so the element itself is still protected.
	ui->m_copy_action->setEnabled(has_selection);
	ui->m_deselect_all_action->setEnabled(has_selection);

		//Action about clipboard
	auto clipboard_contain_elmt = !m_read_only && ElementScene::clipboardMayContainElement();
	ui->m_paste_action->setEnabled(clipboard_contain_elmt);
	ui->m_paste_in_area_action->setEnabled(clipboard_contain_elmt);

		//Action about undo stack status
	ui->m_save_action-> setEnabled(!m_read_only && !m_elmt_scene->undoStack().isClean());
	m_undo_action    -> setEnabled(!m_read_only && m_elmt_scene -> undoStack().canUndo());
	m_redo_action    -> setEnabled(!m_read_only && m_elmt_scene -> undoStack().canRedo());

}

/**
 * @brief QETElementEditor::setupConnection
 */
void QETElementEditor::setupConnection()
{
	connect(m_elmt_scene, &ElementScene::partsAdded,          this, &QETElementEditor::UncheckAddPrimitive);
	connect(m_elmt_scene, &ElementScene::partsAdded,          this, &QETElementEditor::fillPartsList);
	connect(m_elmt_scene, &ElementScene::partsRemoved,        this, &QETElementEditor::fillPartsList);
	connect(m_elmt_scene, &ElementScene::partsZValueChanged,  this, &QETElementEditor::fillPartsList);
	connect(m_parts_list, &QListWidget::itemSelectionChanged, this, &QETElementEditor::updateSelectionFromPartsList);
	connect(QApplication::clipboard(),  &QClipboard::dataChanged, this, &QETElementEditor::updateAction);
	connect(m_elmt_scene, &ElementScene::behaviorChanged,     this, &QETElementEditor::updateAction);
	connect(m_elmt_scene, &ElementScene::behaviorChanged,     this, [this]() {
		if (m_elmt_scene && m_elmt_scene->behavior() == ElementScene::Behavior::Normal && m_tape_measure_action) {
			m_tape_measure_action->setChecked(false);
		}
	});

	connect(m_elmt_scene, &ElementScene::selectionChanged, [this]() {
		this->updateInformations();
		this->updateAction();
		this->updatePartsList();
	});

	connect(&(m_elmt_scene -> undoStack()), &QUndoStack::cleanChanged, [this]() {
		this->updateAction();
		this->updateTitle();
	});

	connect(&(m_elmt_scene -> undoStack()), &QUndoStack::indexChanged, [this]() {
		this->updateInformations();
	});
}

/**
 * @brief QETElementEditor::initGui
 */
void QETElementEditor::initGui()
{
	m_editors["arc"]          = new ArcEditor(this);
	m_editors["ellipse"]      = new EllipseEditor(this);
	m_editors["line"]         = new LineEditor(this);
	m_editors["polygon"]      = new PolygonEditor(this);
	m_editors["rect"]         = new RectangleEditor(this);
	m_editors["terminal"]     = new TerminalEditor(this);
	m_editors["text"]         = new TextEditor(this);
	m_editors["style"]        = new StyleEditor(this);
	m_editors["dynamic_text"] = new DynamicTextFieldEditor(this);
	m_editors["image"]        = new ImageEditor(this);

	m_elmt_scene = new ElementScene(this, this);
	m_view = new ElementView(m_elmt_scene, this);
	m_view->setDragMode(QGraphicsView::RubberBandDrag);
	setCentralWidget(m_view);

		//Part dock editor
	m_default_informations = new QLabel(this);
	m_tools_dock_stack = new QStackedWidget(this);
	m_tools_dock_stack->insertWidget(0, m_default_informations);
	ui->m_tools_dock->setWidget(m_tools_dock_stack);

		//Undo dock
	auto undo_view = new QUndoView(&(m_elmt_scene->undoStack()), this);
	undo_view->setEmptyLabel(tr("No modification"));
	ui->m_undo_dock->setWidget(undo_view);

		//parts list dock
	m_parts_list = new QListWidget(this);
	m_parts_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
	tabifyDockWidget(ui->m_undo_dock, ui->m_parts_dock);
	ui->m_parts_dock->setWidget(m_parts_list);

	setUpCollectionDock();

	updateInformations();
	fillPartsList();

	// When the element type changes, update the terminal editor master label visibility
	connect(m_elmt_scene, &ElementScene::elementTypeChanged, this, [this]() {
		auto *te = static_cast<TerminalEditor *>(m_editors["terminal"]);
		if (te) te->refreshMasterLabelVisibility();
	});

		//Live cursor position readout, in the same scene coordinates as the parts' X/Y properties
	m_position_label = new QLabel(this);
	m_position_label->setMinimumWidth(120);
	
	// Layout
	QHBoxLayout *coordDisplayLayout = new QHBoxLayout();
	coordDisplayLayout->setContentsMargins(0, 0, 0, 0);
	coordDisplayLayout->addWidget(m_position_label);
	coordDisplayLayout->addStretch();
	// Widget
	QWidget *coordDisplay = new QWidget;
	coordDisplay->setLayout(coordDisplayLayout);
	
	statusBar()->addPermanentWidget(coordDisplay);
	
	connect(m_elmt_scene, &ElementScene::mouseMoved, this, [this](const QPointF &pos) {
		m_position_label->setText(tr("X: %1  Y: %2")
			.arg(pos.x(), 0, 'f', 1)
			.arg(pos.y(), 0, 'f', 1));
	});

		//As on the folio: what a selection picks, the grid step, the zoom
	auto *filter_button = new QToolButton(this);
	filter_button->setPopupMode(QToolButton::InstantPopup);
	filter_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	filter_button->setAutoRaise(true);
	filter_button->setToolTip(tr("What a click, a selection rectangle and Select All pick"));
	auto *filter_menu = new QMenu(filter_button);
	auto *filter_group = new QActionGroup(filter_menu);
	const QList<QPair<ElementScene::SelectionFilter, QString>> filters {
		{ElementScene::SelectionFilter::All,       tr("Everything")},
		{ElementScene::SelectionFilter::Drawing,   tr("Drawing")},
		{ElementScene::SelectionFilter::Texts,     tr("Texts")},
		{ElementScene::SelectionFilter::Terminals, tr("Terminals")}};
	const auto show_filter = [filter_button, filters] {
		for (const auto &f : filters)
			if (f.first == ElementScene::selectionFilter())
				filter_button->setText(tr("Select: %1").arg(f.second));
	};
	for (const auto &f : filters) {
		QAction *action = filter_menu->addAction(f.second);
		action->setCheckable(true);
		action->setChecked(f.first == ElementScene::selectionFilter());
		filter_group->addAction(action);
		connect(action, &QAction::triggered, this, [this, f, show_filter] {
			ElementScene::setSelectionFilter(f.first);
			m_elmt_scene->applySelectionFilter();
			show_filter();
		});
	}
	filter_button->setMenu(filter_menu);
	show_filter();
	statusBar()->addPermanentWidget(filter_button);

	auto *grid_button = new QToolButton(this);
	grid_button->setPopupMode(QToolButton::InstantPopup);
	grid_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	grid_button->setAutoRaise(true);
	grid_button->setToolTip(tr("The step parts snap to; crosses mark the grid of 10, the folio's"));
	auto *grid_menu = new QMenu(grid_button);
	auto *grid_group = new QActionGroup(grid_menu);
	for (const int step : {0, 10, 5, 2, 1}) {
		QAction *action = grid_menu->addAction(step ? tr("Grid %1").arg(step)
							    : tr("Grid following the zoom"));
		action->setCheckable(true);
		action->setChecked(step == ElementView::gridStep());
		grid_group->addAction(action);
		connect(action, &QAction::triggered, this, [this, step] {
			ElementView::setGridStep(step);
			m_view->viewport()->update();
		});
	}
	grid_button->setMenu(grid_menu);
	statusBar()->addPermanentWidget(grid_button);

	auto *zoom_button = new QToolButton(this);
	zoom_button->setPopupMode(QToolButton::InstantPopup);
	zoom_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	zoom_button->setAutoRaise(true);
	zoom_button->setToolTip(tr("Zoom of the symbol on screen; a click offers fixed ones"));
	auto *zoom_menu = new QMenu(zoom_button);
	for (const int percent : {100, 200, 400, 800, 1600}) {
		zoom_menu->addAction(tr("%1 %").arg(percent), this, [this, percent] {
			m_view->zoom(percent / 100.0 / m_view->transform().m11());
		});
	}
	zoom_menu->addSeparator();
	zoom_menu->addAction(tr("Whole symbol"), this, [this] { m_view->zoomFit(); });
	zoom_button->setMenu(zoom_menu);
	statusBar()->addPermanentWidget(zoom_button);

	const auto show_view_state = [this, grid_button, zoom_button] {
		const int step = m_view->currentGridStep();
		grid_button->setText(ElementView::gridStep() ? tr("Grid %1").arg(step)
							     : tr("Grid %1 (zoom)").arg(step));
		zoom_button->setText(tr("Zoom %1 %").arg(qRound(m_view->transform().m11() * 100)));
	};
	connect(m_view, &ElementView::viewStateChanged, this, show_view_state);
	show_view_state();

	statusBar()->showMessage(tr("Elements Editor", "status bar message"));
}

/**
	@brief QETElementEditor::setUpCollectionDock
	A dock with the collections, hidden until the user shows it (Display
	menu, or Edit > Paste from > The collections panel). An element
	double-clicked in it is pasted where the user then clicks; one dragged
	onto the drawing is pasted where it is dropped (ElementView::dropEvent()).
	The collections are loaded the first time the dock is shown.
*/
void QETElementEditor::setUpCollectionDock()
{
	m_collection_dock = new QDockWidget(tr("Collections"), this);
	m_collection_dock->setObjectName(QStringLiteral("element_editor_collections"));
	m_collection_dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
	m_collection_widget = new ElementsCollectionWidget(m_collection_dock);
	m_collection_dock->setWidget(m_collection_widget);
	addDockWidget(Qt::RightDockWidgetArea, m_collection_dock);
	tabifyDockWidget(ui->m_parts_dock, m_collection_dock);
	m_collection_dock->hide();

	connect(m_collection_dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
		if (visible && !m_collection_loaded) {
			m_collection_loaded = true;
			m_collection_widget->reload();
		}
	});
	connect(m_collection_widget, &ElementsCollectionWidget::insertElementRequested,
			this, &QETElementEditor::pasteElement);

	auto *show_dock = new QAction(tr("The collections panel"), this);
	show_dock->setStatusTip(tr("Shows the collections: double-click an element, or drag it "
							   "onto the drawing, to paste its parts"));
	connect(show_dock, &QAction::triggered, this, [this]() {
		m_collection_dock->show();
		m_collection_dock->raise();
	});
	ui->m_paste_from_menu->addAction(show_dock);
}

/**
	@brief QETElementEditor::pasteElement
	Paste the parts of the element at @p location, where the user then
	clicks. The clipboard is left alone.
*/
void QETElementEditor::pasteElement(const ElementsLocation &location)
{
		//isElement() also holds for a macro, which has no parts to paste
	if (m_read_only || !location.collectionPath().endsWith(QLatin1String(".elmt")) || !location.exist()) {
		return;
	}
	QDomDocument document_xml;
	document_xml.appendChild(document_xml.importNode(location.xml(), true));
	m_view->pasteInArea(document_xml);
}

/**
 * @brief QETElementEditor::clearToolsDock
 * Remove and hide the widget displayed by
 * the dock used to edit primitives
 * @return Return the removed widget or nullptr if there is no widget to remove.
 */
QWidget *QETElementEditor::clearToolsDock()
{
	if (QWidget *previous_widget = m_tools_dock_stack -> widget(1)) {
		m_tools_dock_stack -> removeWidget(previous_widget);
		previous_widget -> hide();
		return(previous_widget);
	}
	return(nullptr);
}

/**
 * @brief QETElementEditor::copyAndPasteXml
 * Copy the content of @xml_document to the clipboard
 * and call pasteInArea method of elementView.
 * @param xml_document
 */
void QETElementEditor::copyAndPasteXml(const QDomDocument &xml_document)
{
	QClipboard *clipboard = QApplication::clipboard();
	QString clipboard_content = xml_document.toString(4);

	if (clipboard -> supportsSelection()) {
		clipboard -> setText(clipboard_content, QClipboard::Selection);
	}
	clipboard -> setText(clipboard_content);

	m_view -> pasteInArea();
}

/**
 * @brief QETElementEditor::on_m_save_action_triggered
 * @return
 */
bool QETElementEditor::on_m_save_action_triggered()
{
	if (checkElement())
	{
		if (m_opened_from_file)
		{
			if (m_file_name.isEmpty()) {
				return(on_m_save_as_action_triggered());
			}

			//Else wa save to the file at filename_ path
			bool result_save = toFile(m_file_name);
			if (result_save) m_elmt_scene -> undoStack().setClean();
			return(result_save);
		}
		else
		{
			if (m_location.isNull()) {
				return(on_m_save_as_action_triggered());
			}

			//Else save to the known location
			bool result_save = toLocation(m_location);
			if (result_save) {
				m_elmt_scene -> undoStack().setClean();
				emit saveToLocation(m_location);
			}
			return(result_save);
		}
	}

	QMessageBox::critical(this, tr("Registration failed"), tr("The recording failed,\nthe conditions are not valid"));
	return false;
}

/**
 * @brief QETElementEditor::on_m_save_as_action_triggered
 * Ask a location to user and save the current edited element
 * to this location
 * @return true is success
 */
bool QETElementEditor::on_m_save_as_action_triggered()
{
	// Check element before writing
	if (checkElement()) {
		//Ask a location to user
		ElementsLocation location = ElementDialog::getSaveElementLocation(this);
		if (location.isNull()) {
			return(false);
		}

		bool result_save = toLocation(location);
		if (result_save) {
			setLocation(location);
			m_elmt_scene -> undoStack().setClean();
			emit saveToLocation(location);
		}

		return(result_save);
	}
	QMessageBox::critical(this, tr("Registration failed"), tr("The recording failed,\nthe conditions are not valid"));
	return (false);
}

void QETElementEditor::on_m_select_all_act_triggered() {
	m_elmt_scene->slot_selectAll();
}

void QETElementEditor::on_m_edit_element_properties_action_triggered() { m_elmt_scene->slot_editProperties(); }

void QETElementEditor::on_m_new_action_triggered()
{
	NewElementWizard new_element_wizard(this);
	new_element_wizard.exec();
}

void QETElementEditor::on_m_open_action_triggered()
{
	ElementsLocation location = ElementDialog::getOpenElementLocation(this);
	if (location.isNull()) {
		return;
	}
	QETApp::instance() -> openElementLocations(QList<ElementsLocation>() << location);
}

void QETElementEditor::on_m_open_from_file_action_triggered()
{
	QString open_dir = m_file_name.isEmpty() ? QETApp::customElementsDir() : QDir(m_file_name).absolutePath();
	QString user_filename = QETElementEditor::getOpenElementFileName(this, open_dir);
	openElement(user_filename);
}

bool QETElementEditor::on_m_save_as_file_action_triggered()
{
	// Check element before writing
	if (checkElement()) {
		//Ask a filename to user, for save the element
		QString fn = QFileDialog::getSaveFileName(
						 this,
						 tr("Save as", "dialog title"),
						 m_file_name.isEmpty() ? QETApp::customElementsDir() : QDir(m_file_name).absolutePath(),
						 tr(
							 "QElectroTech elements (*.elmt)",
							 "filetypes allowed when saving an element file"
		)
						 );

		if (fn.isEmpty()) {
			return(false);
		}

		//If the name doesn't end by .elmt, we add it
		if (!fn.endsWith(".elmt", Qt::CaseInsensitive)) {
			fn += ".elmt";
		}

		bool result_save = toFile(fn);
		//If the save success, the filename is keep
		if (result_save) {
			setFileName(fn);
			QETApp::elementsRecentFiles() -> fileWasOpened(fn);
			m_elmt_scene -> undoStack().setClean();
		}

		return(result_save);
	}
	QMessageBox::critical(this, tr("Registration failed"), tr("The recording failed,\nthe conditions are not valid"));
	return false;
}

/**
	@brief QETElementEditor::on_m_export_svg_action_triggered
	Export the element currently open in this editor to a standalone SVG
	file.

	Renders the live ElementScene directly, the same way
	ExportDialog::generateSvg() renders the live Diagram for the diagram
	editor's own SVG export -- not ElementPictureFactory's cached picture.
	That cache is keyed by the element's saved-to-disk uuid and is never
	invalidated on edit (nothing in this editor ever tells it to), so it
	would silently export stale content for any element already previewed
	once in the elements panel, and nothing at all for one that has never
	been saved. Rendering the scene directly has neither problem and
	always reflects exactly what is currently on screen, saved or not.
	@return true if the file was written
*/
bool QETElementEditor::on_m_export_svg_action_triggered()
{
		//Suggest the element's own filename (without its .elmt extension) as
		//the default export name, per plc-user's review on #637 -- the
		//directory-only default below is unchanged for an element that has
		//never been saved, since there is no filename to derive one from.
	QString suggested_path = QETApp::customElementsDir();
	if (!m_file_name.isEmpty()) {
		QFileInfo file_info(m_file_name);
		suggested_path = QDir(file_info.absolutePath()).filePath(file_info.completeBaseName());
	}

	QString fn = QFileDialog::getSaveFileName(
			this,
			tr("Export as SVG", "dialog title"),
			suggested_path,
			tr("SVG image (*.svg)", "filetypes allowed when exporting an element to SVG"));

	if (fn.isEmpty()) {
		return false;
	}
	if (!fn.endsWith(".svg", Qt::CaseInsensitive)) {
		fn += ".svg";
	}

	QFile file(fn);
	if (!file.open(QIODevice::WriteOnly)) {
		QMessageBox::critical(this, tr("Export failed"),
				      tr("Unable to write to the file « %1 ».").arg(fn));
		return false;
	}

		//Margin-less bounding rect of the element's own drawn content
		//(lines, rects, terminals, text...), excluding the origin cross
		//and other editor-only decoration -- see
		//ElementScene::elementSceneGeometricRect()'s own doc comment.
		//Falls back to itemsBoundingRect() for the rare element made up
		//only of item types that helper deliberately excludes.
	QRectF source_rect = m_elmt_scene->elementSceneGeometricRect();
	if (source_rect.isEmpty()) {
		source_rect = m_elmt_scene->itemsBoundingRect();
	}
	constexpr qreal margin = 5.0;
	source_rect.adjust(-margin, -margin, margin, margin);

	QSize target_size = source_rect.size().toSize();
	if (target_size.isEmpty()) {
		target_size = QSize(1, 1);
	}

	QSvgGenerator svg_engine;
	QetPrint::setUpSvg(svg_engine, target_size);
	svg_engine.setOutputDevice(&file);

	QPainter svg_painter(&svg_engine);
	svg_painter.setRenderHint(QPainter::Antialiasing, true);
	svg_painter.setRenderHint(QPainter::TextAntialiasing, true);

		//The hotspot cross is ElementScene::drawForeground()'s editing aid,
		//drawn unconditionally on every render() call including this one
		//unless told not to -- it is not part of the element being
		//exported.
	m_elmt_scene->setHotspotVisible(false);
	m_elmt_scene->render(&svg_painter, QRectF(QPointF(0, 0), target_size), source_rect);
	m_elmt_scene->setHotspotVisible(true);

	svg_painter.end();

	return true;
}

void QETElementEditor::on_m_reload_action_triggered()
{
	//If user already edit the element, ask confirmation to reload
	if (!m_elmt_scene -> undoStack().isClean()) {
		QMessageBox::StandardButton answer = QET::QetMessageBox::question(this,
																		  tr("Reload element", "dialog title"),
																		  tr("This element has been modified since last save. If you reload it, these changes will be lost. Do you really want to reload this element?", "dialog content"),
																		  QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
																		  QMessageBox::Cancel);
		if (answer != QMessageBox::Yes){
			return;
		}
	}

	//Reload the element
	m_elmt_scene -> reset();
	if (m_opened_from_file) {
		fromFile(m_file_name);
	}
	else {
		fromLocation(m_location);
	}
}

void QETElementEditor::on_m_quit_action_triggered() { close(); }

void QETElementEditor::on_m_deselect_all_action_triggered() { m_elmt_scene->slot_deselectAll(); }

void QETElementEditor::on_m_cut_action_triggered() { m_view->cut(); }

void QETElementEditor::on_m_copy_action_triggered() { m_view->copy(); }

void QETElementEditor::on_m_paste_action_triggered() { m_view->paste(); }

void QETElementEditor::on_m_paste_in_area_action_triggered() { m_view->pasteInArea(); }

void QETElementEditor::on_m_paste_from_file_action_triggered()
{
	QString element_file_path = getOpenElementFileName(this);
	if (element_file_path.isEmpty()) {
		return;
	}

	QString error_message;
	QDomDocument xml_document;
	QFile element_file(element_file_path);
	// le fichier doit etre lisible
	if (!element_file.open(QIODevice::ReadOnly)) {
		error_message = QString(tr("Unable to open the file %1.", "message box content")).arg(element_file_path);
	}
	else {
		// le fichier doit etre un document XML
		if (!xml_document.setContent(&element_file)) {
			error_message = tr("This file is not a valid XML document", "message box content");
		}
		element_file.close();
	}

	if (!error_message.isEmpty()) {
		QET::QetMessageBox::critical(this, tr("Error", "toolbar title"), error_message);
	}
	copyAndPasteXml(xml_document);
}

void QETElementEditor::on_m_paste_from_element_action_triggered()
{
		//Ask for a location
	ElementsLocation location = ElementDialog::getOpenElementLocation(this);
	if (location.isNull()) {
		return;
	}

	if (!location.isElement()) {
		QET::QetMessageBox::critical(this,
									 tr("Non-existent element.", "message box title"),
									 tr("The chosen virtual path does not match an element.", "message box content"));
		return;
	}
	if (!location.exist()) {
		QET::QetMessageBox::critical(this,
									 tr("Non-existent element.", "message box title"),
									 tr("The element does not exist.", "message box content"));
		return;
	}

		//Create an xml document from the location xml
	QDomDocument document_xml;
	QDomNode node = document_xml.importNode(location.xml(), true);
	document_xml.appendChild(node);

	copyAndPasteXml(document_xml);
}

void QETElementEditor::on_m_revert_selection_action_triggered() { m_elmt_scene->slot_invertSelection(); }

void QETElementEditor::on_m_delete_action_triggered() { m_elmt_scene->slot_delete(); }

void QETElementEditor::on_m_edit_names_action_triggered() { m_elmt_scene->slot_editNames(); }

void QETElementEditor::on_m_edit_author_action_triggered() { m_elmt_scene->slot_editAuthorInformations(); }

void QETElementEditor::on_m_zoom_in_action_triggered() { m_view->zoomIn(); }

void QETElementEditor::on_m_zoom_out_action_triggered() { m_view->zoomOut(); }

void QETElementEditor::on_m_zoom_fit_best_action_triggered() { m_view->zoomFit(); }

void QETElementEditor::on_m_zoom_original_action_triggered() { m_view->zoomReset(); }

void QETElementEditor::on_m_about_qet_action_triggered() { QETApp::instance()->aboutQET(); }

void QETElementEditor::on_m_online_manual_triggered() {
	QString link = "https://download.qelectrotech.org/qet/manual_0.7/build/index.html";
	QDesktopServices::openUrl(QUrl(link));
}

void QETElementEditor::on_m_youtube_action_triggered() {
	QString link = "https://www.youtube.com/user/scorpio8101/videos";
	QDesktopServices::openUrl(QUrl(link));
}

void QETElementEditor::on_m_donate_action_triggered() {
	QString link = "https://www.paypal.com/cgi-bin/webscr?cmd=_s-xclick&hosted_button_id=ZZHC9D7C3MDPC";
	QDesktopServices::openUrl(QUrl(link));
}

void QETElementEditor::on_m_about_qt_action_triggered() { qApp->aboutQt(); }

void QETElementEditor::on_m_import_dxf_triggered()
{
	if (dxf2ElmtIsPresent(true, this))
	{
		QString file_path{QFileDialog::getOpenFileName(this,
													   QObject::tr("Import a dxf file"),
													   QETApp::lastFileDir(QETApp::documentDir()),
													   "DXF (*.dxf)")};
		if (file_path.isEmpty()) {
			return;
		}
		QETApp::rememberFileDir(file_path);

		QMessageBox::information(this, tr("Warning"), tr("Importing a large dxf can take time \n"
															   "please wait while importing..."));

		const QByteArray array_{dxfToElmt(file_path)};
		if (array_.isEmpty()) {
			return;
		}
		QDomDocument xml_;
		xml_.setContent(array_);

		m_elmt_scene->undoStack().push(new OpenElmtCommand(xml_, m_elmt_scene));
	}
}

/**
	@brief QETElementEditor::scaleElement
	Ask for a factor that keeps the terminals on the grid,
	then scale the whole element by it.
*/
void QETElementEditor::scaleElement()
{
	QList<QPointF> terminals;
	for (CustomElementPart *part : m_elmt_scene->primitives()) {
		if (auto terminal = qgraphicsitem_cast<PartTerminal *>(part->toItem())) {
			terminals << terminal->scenePos();
		}
	}

	ScaleElementDialog dialog(terminals, this);
	if (dialog.exec() != QDialog::Accepted || dialog.factor() == 1.0) {
		return;
	}
	m_elmt_scene->undoStack().push(
				new ScaleElementCommand(m_elmt_scene, dialog.factor(), dialog.scaleText()));
}

void QETElementEditor::on_m_import_scaled_element_triggered()
{
	if (ElementScalerIsPresent(true, this))
	{
		QString file_path{QFileDialog::getOpenFileName(this,
													   tr("Import an element to resize"),
													   QETApp::lastFileDir(QETApp::documentDir()),
													   tr("QElectroTech elements (*.elmt)"))};
		if (file_path.isEmpty()) {
			return;
		}
		QETApp::rememberFileDir(file_path);

		const QByteArray array_{ElementScaler(file_path, this)};
		if (array_.isEmpty()) {
			return;
		}
		QDomDocument xml_;
		xml_.setContent(array_);

		m_elmt_scene->undoStack().push(new OpenElmtCommand(xml_, m_elmt_scene));
	}
}

