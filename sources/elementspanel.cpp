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
#include "elementspanel.h"

#include "diagram.h"
#include "qetapp.h"
#include "qeticons.h"
#include "qetproject.h"
#include "titleblock/templatescollection.h"
#include <QApplication>

/*
	Lorsque le flag ENABLE_PANEL_DND_CHECKS est defini, le panel d'elements
	effectue des verifications lors des drag'n drop d'elements et categories.
	Par exemple, il verifie qu'une categorie cible est accessible en ecriture
	avant d'y autoriser le drop d'un element.
	Supprimer ce flag permet de tester le comportement des fonctions de gestion
	des items (copy, move, etc.).
*/
#define ENABLE_PANEL_DND_CHECKS

/**
	Constructeur
	@param parent Le QWidget parent du panel d'appareils
*/
ElementsPanel::ElementsPanel(QWidget *parent) :
	GenericPanel(parent),
	first_reload_(true)
{
	// selection unique
	setSelectionMode(QAbstractItemView::ExtendedSelection);
	setColumnCount(1);
	setExpandsOnDoubleClick(true);
	setMouseTracking(true);
	
	// drag'n drop autorise
	setDragEnabled(true);
	setAcceptDrops(true);
	setDropIndicatorShown(true);
	setAutoExpandDelay(1000);
	
	// Rows follow the application palette; the icons shown here come from
	// the icon theme, which has a dark variant.
	
		// we handle double click on items ourselves
	connect(this, &ElementsPanel::itemDoubleClicked, this, &ElementsPanel::slot_doubleClick);
	connect(this, &GenericPanel::firstActivated, [this]() {QTimer::singleShot(250, this, &ElementsPanel::reload);});
	connect(this, &ElementsPanel::panelContentChanged, this, &ElementsPanel::panelContentChange);

		// manage signal itemClicked
	connect(this, &ElementsPanel::itemClicked, this, &ElementsPanel::slot_clicked);

		//Emit a signal instead au manage is own context menu
	setContextMenuPolicy(Qt::CustomContextMenu);
}

/**
	Destructeur
*/
ElementsPanel::~ElementsPanel()
{
}

/**
	Gere le debut des drag'n drop
	@param supportedActions Les actions supportees
*/
void ElementsPanel::startDrag(Qt::DropActions supportedActions) {
	Q_UNUSED(supportedActions);
	
	TitleBlockTemplateLocation tbt_location = selectedTemplateLocation();
	if (tbt_location.isValid()) {
		startTitleBlockTemplateDrag(tbt_location);
		return;
	}
}

/**
	Handle the dragging of a title block template
	@param location Location of the dragged template.
*/
void ElementsPanel::startTitleBlockTemplateDrag(const TitleBlockTemplateLocation &location) {
	QString location_string = location.toString();
	
	QMimeData *mime_data = new QMimeData();
	mime_data -> setText(location_string);
	mime_data -> setData("application/x-qet-titleblock-uri", location_string.toLatin1());
	
	QDrag *drag = new QDrag(this);
	drag -> setMimeData(mime_data);
	drag -> setPixmap(QET::Icons::TitleBlock.pixmap(22, 16));
	drag -> exec(Qt::CopyAction);
}

/**
	Ensure the filter is applied again after the panel content has changed.
*/
void ElementsPanel::panelContentChange()
{
	if (!filter_.isEmpty()) {
		filter(filter_);
	}
}

/**
	@brief ElementsPanel::addProject
	Methode permettant d'ajouter un projet au panel d'elements.
	@param project :
	project Projet a inserer dans le panel d'elements
	@param parent_item : Q_UNUSED
	QTreeWidgetItem parent sous lequel sera insere le projet
	@param options : Q_UNUSED
	@return
	Le QTreeWidgetItem insere le plus haut
*/
QTreeWidgetItem *ElementsPanel::addProject(QETProject *project,
										   QTreeWidgetItem *parent_item,
										   PanelOptions options)
{
	Q_UNUSED(parent_item)
	Q_UNUSED(options)

	// 1. Save the current chart before clearing the selection
	Diagram *current_diagram = nullptr;
	if (QTreeWidgetItem *current_qtwi = currentItem()) {
		if (current_qtwi->type() == QET::Diagram) {
			current_diagram = valueForItem<Diagram *>(current_qtwi);
		}
	}

	bool first_add = (first_reload_ || !projects_to_display_.contains(project));
	clearSelection();

	// create the QTreeWidgetItem representing the project
	QTreeWidgetItem *qtwi_project = GenericPanel::addProject(project, nullptr, GenericPanel::All);
	// the project will be inserted right before the common tb templates collection
	invisibleRootItem() -> insertChild(
		indexOfTopLevelItem(common_tbt_collection_item_),
									   qtwi_project
	);

		// the folios' rows, in project order: some may sit under folio
		// group rows (#1878 C9)
	const QList<QTreeWidgetItem *> folio_items =
			childItems(qtwi_project, QET::Diagram, true);

	if (first_add){
		qtwi_project -> setExpanded(true);
			// folio group rows open too: they were made before the
			// project's row was in the tree, where expanding does nothing
		for (QTreeWidgetItem *group_qtwi :
			 childItems(qtwi_project, QET::FolioGroup, true))
			group_qtwi -> setExpanded(true);
		// on adding a project select first diagram, once the project item is attached
		if (qtwi_project -> treeWidget() && !folio_items.isEmpty()) {
			setCurrentItem(folio_items.first());
			folio_items.first()->setSelected(true);
		}
	}
	else {
		// 2. Check whether we can restore the previous selection
		bool restored = false;
		if (current_diagram) {
			// Browse the folios of the project node to find our diagram
			for (QTreeWidgetItem *child : folio_items) {
				if (valueForItem<Diagram *>(child) == current_diagram) {
					setCurrentItem(child);
					child->setSelected(true);
					restored = true;
					break;
				}
			}
		}

		// 3. Fallback: Only if NOTHING could be restored (e.g., actually adding a new page)
		if (!restored && !folio_items.isEmpty()) {
			// on adding an diagram to project select the last diagram
			setCurrentItem(folio_items.last());
			folio_items.last()->setSelected(true);
		}
	}

	if (TitleBlockTemplatesCollection *tbt_collection = project -> embeddedTitleBlockTemplatesCollection()) {
		if (QTreeWidgetItem *tbt_collection_qtwi = itemForTemplatesCollection(tbt_collection)) {
			if (first_add) tbt_collection_qtwi -> setExpanded(true);
		}
	}

	qtwi_project -> setStatusTip(0, tr("Double-click to collapse or expand this project", "Status tip"));

	return(qtwi_project);
}

QTreeWidgetItem *ElementsPanel::updateTemplatesCollectionItem(
		QTreeWidgetItem *tbt_collection_qtwi,
		TitleBlockTemplatesCollection *tbt_collection,
		PanelOptions options,
		bool freshly_created) {
	QTreeWidgetItem *tbtc_qtwi = GenericPanel::
			updateTemplatesCollectionItem(tbt_collection_qtwi,
						      tbt_collection,
						      options,
						      freshly_created);
	if (tbt_collection && tbt_collection -> parentProject()) {
		tbtc_qtwi -> setText(0, tr("Embedded title blocks"));
		tbtc_qtwi -> setStatusTip(0, tr("Double-click to collapse or expand this embedded title blocks collection", "Status tip"));
	}
	return(tbtc_qtwi);
}

QTreeWidgetItem *ElementsPanel::updateTemplateItem(
		QTreeWidgetItem *tb_template_qtwi,
		const TitleBlockTemplateLocation &tb_template,
		PanelOptions options,
		bool freshly_created) {
	QTreeWidgetItem *item = GenericPanel::updateTemplateItem(
				tb_template_qtwi,
				tb_template,
				options,
				freshly_created);
	item -> setStatusTip(
		0,
		tr("Drag and drop this title block template onto a sheet to apply it.",
		   "Status tip displayed when selecting a title block template"
		)
	);
	return(item);
}

/**
	@return true if \a item matches the  filter, false otherwise
*/
bool ElementsPanel::matchesFilter(const QTreeWidgetItem *item,
				  const QString& filter) const {
	if (!item) return(false);
	
	// no filter => we consider the item matches
	if (filter.isEmpty()) return(true);
	
	bool item_matches = item -> text(0).contains(filter,
						     Qt::CaseInsensitive);
	
	return(item_matches);
}

/**
	@brief ElementsPanel::reload
	Reload the elements tree
	@param reload_collections :
	true for read all collections since their sources (files, projects ...)
*/
void ElementsPanel::reload()
{
	QIcon system_icon = QIcon::fromTheme("qet");
	QIcon company_icon = QET::Icons::Company;
	QIcon user_icon = QIcon::fromTheme("go-home");

	// load the common title block templates collection
	TitleBlockTemplatesCollection *common_tbt_collection = QETApp::commonTitleBlockTemplatesCollection();
	common_tbt_collection_item_ = addTemplatesCollection(common_tbt_collection, invisibleRootItem());
	common_tbt_collection_item_ -> setIcon(0, system_icon);
	common_tbt_collection_item_ -> setStatusTip(0, tr("Double-click to collapse or expand the QElectrotech title blocks collection", "Status tip"));
	common_tbt_collection_item_ -> setWhatsThis(0, tr("This is the title blocks collection provided along with QElectroTech. Installed as a system component, you normally cannot customize it.", "\"What's this\" tip"));
	if (first_reload_) common_tbt_collection_item_ -> setExpanded(true);
	
	// load the company title block templates collection
	TitleBlockTemplatesCollection *company_tbt_collection = QETApp::companyTitleBlockTemplatesCollection();
	company_tbt_collection_item_ = addTemplatesCollection(company_tbt_collection, invisibleRootItem());
	company_tbt_collection_item_ -> setIcon(0, company_icon);
	company_tbt_collection_item_ -> setStatusTip(0, tr("Double-click to collapse or expand the title block company collection", "Status tip"));
	company_tbt_collection_item_ -> setWhatsThis(0, tr("This is the title block company collection -- use it to create, store and edit your own title blocks.", "\"What's this\" tip"));
	if (first_reload_) company_tbt_collection_item_ -> setExpanded(true);

	// load the custom title block templates collection
	TitleBlockTemplatesCollection *custom_tbt_collection = QETApp::customTitleBlockTemplatesCollection();
	custom_tbt_collection_item_ = addTemplatesCollection(custom_tbt_collection, invisibleRootItem());
	custom_tbt_collection_item_ -> setIcon(0, user_icon);
	custom_tbt_collection_item_ -> setStatusTip(0, tr("Double-click to collapse or expand your own title blocks collection", "Status tip"));
	custom_tbt_collection_item_ -> setWhatsThis(0, tr("This is your custom title blocks collection -- use it to create, store and edit your own title blocks.", "\"What's this\" tip"));
	if (first_reload_) custom_tbt_collection_item_ -> setExpanded(true);
	
	// add projects
	foreach(QETProject *project, projects_to_display_.values()) {
		addProject(project);
	}
	
	// the first time, expand the first level of collections
	if (first_reload_) first_reload_ = false;
}

/**
 * @brief ElementsPanel::slot_clicked
 * handle click on qtwi
 * @param qtwi item that was clickerd on
 */
void ElementsPanel::slot_clicked(QTreeWidgetItem *clickedItem, int) {
	if (QApplication::keyboardModifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
		return;
	}

	requestForItem(clickedItem);
}

/**
	@brief ElementsPanel::slot_doubleClick
	handle double click on qtwi
	@param qtwi
*/
void ElementsPanel::slot_doubleClick(QTreeWidgetItem *qtwi, int) {
	int qtwi_type = qtwi -> type();
	if (qtwi_type == QET::Project) {
			// open project properties
		emit(requestForProjectPropertiesEdition());
	} else if (qtwi_type == QET::Diagram) {
			// open diagram properties
		emit(requestForDiagramPropertiesEdition());
	} else if (qtwi_type == QET::TitleBlockTemplate) {
		TitleBlockTemplateLocation tbt = valueForItem<TitleBlockTemplateLocation>(qtwi);
		emit(requestForTitleBlockTemplate(tbt));
	}
}

/**
	@brief ElementsPanel::dirPathForItem
	@param item : a QTreeWidgetItem
	@return the directory path of the object represented by \a item
*/
QString ElementsPanel::dirPathForItem(QTreeWidgetItem *item) {
	QString file_path = filePathForItem(item);
	if (!file_path.isEmpty()) {
		QFileInfo path_info(file_path);
		if (path_info.isDir()) {
			return(file_path);
		}
		else {
			return(path_info.canonicalPath());
		}
	}
	return(QString());
}

/**
	@brief ElementsPanel::filePathForItem
	@param item : a QTreeWidgetItem
	@return the filepath of the object represented by \a item
*/
QString ElementsPanel::filePathForItem(QTreeWidgetItem *item) {
	if (!item) return(QString());
	
	TitleBlockTemplateLocation tbt_location = templateLocationForItem(item);
	TitleBlockTemplatesCollection *tbt_collection = tbt_location.parentCollection();
	if (tbt_collection && tbt_collection -> hasFilePath()) {
		return(tbt_collection -> filePath());
	}
	else {
		QETProject *project = projectForItem(item);
		if (project) {
			return(project -> filePath());
		}
	}
	return(QString());
}

/**
	Hide items that do not match the provided string, ensure others are visible
	along with their parent hierarchy. When ending the filtering, restore the tree
	as it was before the filtering (except the current item) and scroll to the
	currently selected item.
	@param m String to be matched
	@param filtering whether to begin/apply/end the filtering
	@see QET::Filtering
*/
void ElementsPanel::filter(const QString &m, QET::Filtering filtering) {
	QList<QTreeWidgetItem *> items = findItems("*", Qt::MatchRecursive | Qt::MatchWildcard);
	const int expanded_role = 42; // magic number? So you consider Douglas Adams wrote about magic?
	
	if (filtering == QET::BeginFilter) {
		foreach (QTreeWidgetItem *item, items) {
			item -> setData(0, expanded_role, item -> isExpanded());
		}
	}
	
	if (filtering != QET::EndFilter) {
		filter_ = m;
		applyCurrentFilter(items);
	} else { // filtering == QET::EndFilter
		filter_ = QString();
		QTreeWidgetItem *current_item = currentItem();
		
		// restore the tree as it was before the filtering
		foreach (QTreeWidgetItem *qtwi, items) {
			qtwi -> setHidden(false);
			qtwi -> setExpanded(qtwi -> data(0, expanded_role).toBool());
		}
		
		// avoid hiding the currently selected item
		if (current_item) {
			ensureHierarchyIsVisible(QList<QTreeWidgetItem *>() << current_item);
			scrollToItem(current_item);
		}
	}
}

/**
	Rajoute un projet au panel d'elements
	@param project Projet ouvert a rajouter au panel
*/
void ElementsPanel::projectWasOpened(QETProject *project) {
	addProject(project);
	projects_to_display_ << project;
	emit(panelContentChanged());
}

/**
	Enleve un projet du panel d'elements
	@param project Projet a enlever du panel
*/
void ElementsPanel::projectWasClosed(QETProject *project) {
		//Stop listening to the project and its sheets: the project still
		//emits while it is torn down (setModified() ->
		//projectInformationsChanged()), which put its item back, with items
		//for sheets about to be freed
	if (project) {
		disconnect(project, nullptr, this, nullptr);
		disconnect(project->embeddedTitleBlockTemplatesCollection(), nullptr, this, nullptr);
	}
	if (QTreeWidgetItem *item_to_remove = itemForProject(project)) {
		for (QTreeWidgetItem *sheet : childItems(item_to_remove, QET::Diagram, true))
			disconnect(valueForItem<Diagram *>(sheet), nullptr, this, nullptr);
			//Opened before the first reload of the panel, the row is not in
			//the tree: addProject() inserts it before a title block
			//collection which is not there yet. One of its folios can be
			//the current item all the same, and the tree would not hear
			//that it is freed: it would read it when the next project is
			//added
		if (!item_to_remove->treeWidget())
			setCurrentItem(nullptr);
		GenericPanel::deleteItem(item_to_remove);
	}
	projects_to_display_.remove(project);
	emit(panelContentChanged());
}

/**
	Build filter list for multiple filter
*/
void ElementsPanel::buildFilterList()
{
	if (filter_.isEmpty()) return;
	filter_list_ = filter_.split( '+' );
	/*
	qDebug() << "*******************";
	foreach( QString filter , filter_list_ )	{
		filter = filter.trimmed();
		qDebug() << filter;
	}
	*/
}

/**
	Apply the current filter to a given item.
*/
void ElementsPanel::applyCurrentFilter(const QList<QTreeWidgetItem *> &items) {
	if (filter_.isEmpty()) return;
	buildFilterList();
	QList<QTreeWidgetItem *> matching_items;

	foreach (QTreeWidgetItem *item, items) {
		bool item_matches = true;

		foreach( QString filter , filter_list_ )	{
			filter = filter.trimmed();
			if ( !filter.isEmpty() )	{
				item_matches &= matchesFilter(item, filter);
			}
		}
		if (item_matches) matching_items << item;
		item -> setHidden(!item_matches);
	}
	ensureHierarchyIsVisible(matching_items);
}

/**
	@param items une liste de QTreeWidgetItem pour lesquels il faut s'assurer
	que eux et leurs parents sont visibles
*/
void ElementsPanel::ensureHierarchyIsVisible(const QList<QTreeWidgetItem *> &items) {
	// remonte l'arborescence pour lister les categories contenant les elements filtres
	QSet<QTreeWidgetItem *> parent_items;
	foreach(QTreeWidgetItem *item, items) {
		for (QTreeWidgetItem *parent_qtwi = item -> parent() ; parent_qtwi ; parent_qtwi = parent_qtwi -> parent()) {
			parent_items << parent_qtwi;
		}
	}
	
	// etend les parents
	foreach(QTreeWidgetItem *parent_qtwi, parent_items) {
		if (!parent_qtwi -> isExpanded()) parent_qtwi -> setExpanded(true);
	}
	
	// affiche les parents
	foreach(QTreeWidgetItem *parent_qtwi, parent_items) {
		if (parent_qtwi -> isHidden()) parent_qtwi -> setHidden(false);
	}
}

/**
 * @brief ElementsPanel::syncTabBars
 * set the project- or diagram Tab corresponding to
 * the selection in the treeView
 */
void ElementsPanel::requestForItem(QTreeWidgetItem *clickedItem)
{
		// activate diagram
	if(clickedItem->type() == QET::Diagram){
		Diagram *diagram = valueForItem<Diagram *>(clickedItem);
			// if we click on diagramItem in annother project we need the other project
		//(its row may sit under a folio group row, not the project's)
		emit(requestForProject(diagram->project()));
			// required for keyPressEvent
			// after emit the focus is on the diagram editor, we put it back to elementsPanel
		this->setFocus();
			// activate diagram
		diagram->showMe();
	}
		// activate project
	else if(clickedItem->type() == QET::Project) {
		QETProject *project = projectForItem(clickedItem);
		emit(requestForProject(project));
		this->setFocus();
	}
}

/**
 *   @brief ElementsPanel::keyPressEvent
 *   @param event
 */
void ElementsPanel::keyPressEvent(QKeyEvent *event)
{
	switch (event->key())
	{
	case Qt::Key_Up:{
			// check if there is another item abbove
		if(!itemAbove(currentItem()))
			break;

		setCurrentItem(itemAbove(currentItem()));
		if (currentItem()->type()==QET::Diagram || currentItem()->type()==QET::Project){
			requestForItem(currentItem());
		}
		break;
	}
	case Qt::Key_Down:{
			// check if there is another item below
		if(!itemBelow(currentItem()))
			break;

		setCurrentItem(itemBelow(currentItem()));
		if (currentItem()->type()==QET::Diagram || currentItem()->type()==QET::Project){
			requestForItem(currentItem());
		}
		break;
	}
	default:
		QTreeView::keyPressEvent(event);
	}
}

/**
 * @brief ElementsPanel::selectedDiagrams
 * @return A list of all currently selected diagrams in the panel.
 */
QList<Diagram *> ElementsPanel::selectedDiagrams() const
{
	QList<Diagram *> diagrams;
	foreach (QTreeWidgetItem *item, selectedItems()) {
		if (item->type() == QET::Diagram) {
			if (Diagram *diagram = valueForItem<Diagram *>(item)) {
				diagrams.append(diagram);
			}
		}
	}
	return diagrams;
}
