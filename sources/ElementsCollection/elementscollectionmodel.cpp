/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#include "elementscollectionmodel.h"

#include <qetapp.h>
#include <qetproject.h>
#include "elementcollectionhandler.h"
#include "elementcollectionitem.h"
#include "fileelementcollectionitem.h"
#include "xmlelementcollection.h"
#include "xmlprojectelementcollectionitem.h"


#include <QCoreApplication>
#ifdef Q_OS_WASM
#include <QElapsedTimer>
#include <QTimer>
#else
#include <QtConcurrentMap>
#endif

/**
	@brief ElementsCollectionModel::ElementsCollectionModel
	Constructor
	@param parent
*/
ElementsCollectionModel::ElementsCollectionModel(QObject *parent) :
	QStandardItemModel(parent)
{
		//The loading threads of loadCollections() must not outlive the
		//application object: onGuiThread() (elementcollectionitem.cpp)
		//reads it from a worker. Stop and wait here, as the destructor
		//does, while the application still exists (#1689). The context
		//object ends the connection with the model.
	if (QCoreApplication::instance())
		connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
				this, [this]()
		{
			m_future.cancel();
			m_future.waitForFinished();
		});
}

/**
	@brief ElementsCollectionModel::~ElementsCollectionModel
	Destructor. loadCollections() may still have background threads
	(via QtConcurrent::map()) running setUpData() on this model's items
	when the model is destroyed (e.g. the user cancels the dialog before
	loading finishes). Wait for them here so QStandardItemModel's
	destructor doesn't free items out from under them, which used to
	crash the whole application (bugtracker #291).
*/
ElementsCollectionModel::~ElementsCollectionModel()
{
	// Without cancel(), the wait below runs the whole queued
	// QtConcurrent::map() to completion, so closing this dialog on a
	// large collection blocks until every remaining item has been
	// processed -- a visible hang on the button pressed precisely to
	// stop the work. cancel() drops the not-yet-started items so the
	// wait that follows (still needed, so an in-flight item can't
	// dereference this object after it's gone) is short.
	m_future.cancel();
	m_future.waitForFinished();
}

/**
	@brief ElementsCollectionModel::data
	Reimplemented from QStandardItemModel
	@param index
	@param role
	@return
*/
QVariant ElementsCollectionModel::data(const QModelIndex &index, int role) const
{
	if (role == Qt::DecorationRole) {
		QStandardItem *item = itemFromIndex(index);
		if (!item) return QStandardItemModel::data(index, role);

		if (item->type() == FileElementCollectionItem::Type)
			static_cast<FileElementCollectionItem*>(item)->setUpIcon();
		else if (item->type() == XmlProjectElementCollectionItem::Type)
			static_cast<XmlProjectElementCollectionItem*>(item)->setUpIcon();
	}

	return QStandardItemModel::data(index, role);
}

/**
	@brief ElementsCollectionModel::mimeData
	Reimplemented from QStandardItemModel
	@param indexes
	@return
*/
QMimeData *ElementsCollectionModel::mimeData(
		const QModelIndexList &indexes) const
{
	QModelIndex index = indexes.first();
	if (index.isValid())
	{
		ElementCollectionItem *item = static_cast<ElementCollectionItem*>(itemFromIndex(index));

		QMimeData *mime_data = new QMimeData();
		mime_data->setText(item->collectionPath());

		if (item->isElement())
			mime_data->setData("application/x-qet-element-uri", item->collectionPath().toLatin1());
		else
			mime_data->setData("application/x-qet-category-uri", item->collectionPath().toLatin1());

		return mime_data;
	}
	else
		return new QMimeData();
}

/**
	@brief ElementsCollectionModel::mimeTypes
	Reimplemented from QStandardItemModel
	@return
*/
QStringList ElementsCollectionModel::mimeTypes() const
{
	QStringList mime_list = QAbstractItemModel::mimeTypes();
	mime_list << "application/x-qet-element-uri"
		  << "application/x-qet-category-uri";
	return mime_list;
}

/**
	@brief ElementsCollectionModel::canDropMimeData
	Reimplemented from QStandardItemModel
	@param data
	@param action
	@param row
	@param column
	@param parent
	@return
*/
bool ElementsCollectionModel::canDropMimeData(const QMimeData *data,
						  Qt::DropAction action,
						  int row,
						  int column,
						  const QModelIndex &parent) const
{
	if (!(QStandardItemModel::canDropMimeData(data,
						  action,
						  row,
						  column,
						  parent) && parent.isValid()))
		return false;

	QStandardItem *qsi = itemFromIndex(parent.QModelIndex::model()->index(
						   row, column));
	if (!qsi)
		qsi = itemFromIndex(parent);

		//Drop in the common collection is forbidden
	if (qsi->type() == FileElementCollectionItem::Type)
		if (static_cast<FileElementCollectionItem *>(qsi)->isCommonCollection())
			return false;

	ElementCollectionItem *eci = static_cast<ElementCollectionItem *>(qsi);

	if (data->hasFormat("application/x-qet-element-uri")
			|| data->hasFormat("application/x-qet-category-uri"))
	{
		//Return false if user try to drop a item from a folder to the same folder
		ElementsLocation drop_location(data->text());
		for (int i=0 ; i<eci->rowCount() ; i++)
			if (static_cast<ElementCollectionItem *>(eci->child(i))->collectionPath()
					== drop_location.collectionPath())
				return false;

		return true;
	}
	else
		return false;
}

/**
	@brief ElementsCollectionModel::dropMimeData
	Reimplemented from QStandardItemModel
	@param data
	@param action
	@param row
	@param column
	@param parent
	@return
*/
bool ElementsCollectionModel::dropMimeData(const QMimeData *data,
					   Qt::DropAction action,
					   int row,
					   int column,
					   const QModelIndex &parent)
{
	Q_UNUSED(action)

	const QAbstractItemModel* qaim = parent.QModelIndex::model();
	if (! qaim) return false;

	QStandardItem* qsi = itemFromIndex(qaim->index(row, column));
	if (! qsi) qsi = itemFromIndex(parent);

	if (qsi->type() == FileElementCollectionItem::Type)
	{
		FileElementCollectionItem *feci = static_cast<FileElementCollectionItem *>(qsi);

		if (feci->isCommonCollection())
			return false;

		if (feci->isElement() && feci->parent() && feci->parent()->type()
				== FileElementCollectionItem::Type)
			feci = static_cast<FileElementCollectionItem *>(feci->parent());

		ElementCollectionHandler ech;

		ElementsLocation source(data->text());
		ElementsLocation destination(feci->fileSystemPath());
		ElementsLocation location = ech.copy(source, destination);

		if (location.exist())
		{
				//If feci have a child with the same path of location,
				//we remove the existing child before insert new child
			for (int i=0 ; i<feci->rowCount() ; i++) {
				if (static_cast<FileElementCollectionItem *>(
							feci->child(i))->collectionPath()
						== location.collectionPath())
					feci->removeRow(i);
			}
			feci->addChildAtPath(location.fileName());
			return true;
		}

		return false;
	}
	else if (qsi->type() == XmlProjectElementCollectionItem::Type) {
		XmlProjectElementCollectionItem *xpeci = static_cast<XmlProjectElementCollectionItem*>(qsi);

		if (xpeci->isElement() && xpeci->parent() && xpeci->parent()->type()
				== XmlProjectElementCollectionItem::Type)
			xpeci = static_cast<XmlProjectElementCollectionItem *>(xpeci->parent());

		/* before do the copy, we get all collection path of xpeci child,
		 * for remove it
		 * if the copied item have the same path of an existing child.
		 * We can't do this after the copy,
		 * because at the copy
		 * if the xml collection have a DomElement with the same path,
		 * he was removed before the new xml DomElement is inserted
		 * So the existing child of this will return a null QString
		 * when call collectionPath(), because the item
		 * doesn't exist anymore in the xml collection.
		 */
		QList <QString> child_path_list;
		for (int i=0 ; i<xpeci->rowCount() ; i++)
			child_path_list.append(
					static_cast<XmlProjectElementCollectionItem *>(
							xpeci->child(i, 0))->collectionPath());

		ElementCollectionHandler ech;

		ElementsLocation source(data->text());
		ElementsLocation destination(xpeci->collectionPath());
		ElementsLocation location = ech.copy(source, destination);

		return location.exist();
	}

	return false;
}

/**
	@brief ElementsCollectionModel::loadCollections
	Load the several collections in this model.
	Prefer use this method instead of addCommonCollection,
	addCustomCollection and addProject,
	because it use multithreading to speed up the loading.
	This method emit loadingProgressRangeChanged(int, int)
	for know the minimu and maximum progress value
	This method emit loadingProgressValueChanged(int)
	for know the current progress value
	This method emit loadingFinished for know when loading finished.
	@param common_collection : true for load the common collection
	@param custom_collection : true for load the custom collection
	@param projects : list of projects to load
*/
void ElementsCollectionModel::loadCollections(bool common_collection,
											  bool company_collection,
											  bool custom_collection,
											  QList<QETProject *> projects)
{
	clear();

	m_items_list_to_setUp.clear();

	if (common_collection)
		addCommonCollection(false);
	if (company_collection)
		addCompanyCollection(false);
	if (custom_collection)
		addCustomCollection(false);

	if (common_collection || company_collection || custom_collection)
		m_items_list_to_setUp.append(items());

	for (QETProject *project : projects)
	{
		addProject(project, false);
		m_items_list_to_setUp.append(projectItems(project));
	}

#ifdef Q_OS_WASM
		//In a browser, on the main thread, a few items at a time: a worker
		//thread asks the main thread for each file it reads, and the main
		//thread must never wait for a worker. The page stays usable.
	m_set_up_count = 0;
	if (!m_set_up_timer) {
		m_set_up_timer = new QTimer(this);
		connect(m_set_up_timer, &QTimer::timeout,
				this, &ElementsCollectionModel::setUpNextItems);
	}
	emit loadingProgressRangeChanged(0, int(m_items_list_to_setUp.size()));
	m_set_up_timer->start(0);
#else
	auto *watcher = new QFutureWatcher<void>();
	connect(watcher, &QFutureWatcher<void>::progressValueChanged,
			this, &ElementsCollectionModel::loadingProgressValueChanged);
	connect(watcher, &QFutureWatcher<void>::progressRangeChanged,
			this, &ElementsCollectionModel::loadingProgressRangeChanged);
		//setUpData() ran on worker threads, which only kept the values on
		//the items (ElementCollectionItem::setData()): apply them here, on
		//the GUI thread, before anyone is told the loading is finished.
	connect(watcher, &QFutureWatcher<void>::finished, this, [this]()
	{
		for (ElementCollectionItem *eci : std::as_const(m_items_list_to_setUp))
			eci->applyDeferredData();
		emit loadingFinished();
	});
	connect(watcher, &QFutureWatcher<void>::finished, watcher, &QFutureWatcher<void>::deleteLater);


	m_future = QtConcurrent::map(m_items_list_to_setUp, setUpData);
	watcher->setFuture(m_future);
#endif
}

#ifdef Q_OS_WASM
/**
	@brief ElementsCollectionModel::setUpNextItems
	Set up the next items of m_items_list_to_setUp for some 30 ms, then
	let the browser breathe. See loadCollections().
*/
void ElementsCollectionModel::setUpNextItems()
{
	QElapsedTimer timer;
	timer.start();
	while (m_set_up_count < m_items_list_to_setUp.size() && timer.elapsed() < 30)
		m_items_list_to_setUp.at(m_set_up_count++)->setUpData();

	emit loadingProgressValueChanged(int(m_set_up_count));
	if (m_set_up_count >= m_items_list_to_setUp.size()) {
		m_set_up_timer->stop();
		emit loadingFinished();
	}
}
#endif

/**
 * @brief ElementsCollectionModel::loadMacrosCollection
 * Load the macros collection synchronously to avoid thread-collisions.
 */
void ElementsCollectionModel::loadMacrosCollection()
{
	m_items_list_to_setUp.clear();
	addMacrosCollection(true);
}

/**
 * @brief ElementsCollectionModel::addMacrosCollection
 * Add the user macros collection to this model
 * @param set_data
 */
void ElementsCollectionModel::addMacrosCollection(bool set_data)
{
	QString macrosPath = QETApp::userMacrosDir();
	if (macrosPath.endsWith("/")) {
		macrosPath.remove(macrosPath.length() - 1, 1);
	}

	FileElementCollectionItem *feci = new FileElementCollectionItem();
	if (feci->setRootPath(macrosPath,
		set_data,
		m_hide_element)) {
		invisibleRootItem()->appendRow(feci);
	if (set_data)
		feci->setUpData();
		}
		else
			delete feci;
}

/**
	@brief ElementsCollectionModel::addCommonCollection
	Add the common elements collection to this model
	@param set_data
*/
void ElementsCollectionModel::addCommonCollection(bool set_data)
{
	FileElementCollectionItem *feci = new FileElementCollectionItem();
	if (feci->setRootPath(QETApp::commonElementsDirN(),
				  set_data,
				  m_hide_element)) {
		invisibleRootItem()->appendRow(feci);
		if (set_data)
			feci->setUpData();
	}
	else
		delete feci;
}

/**
	@brief ElementsCollectionModel::addCompanyCollection
	Add the company elements collection to this model
	@param set_data
*/
void ElementsCollectionModel::addCompanyCollection(bool set_data)
{
	FileElementCollectionItem *feci = new FileElementCollectionItem();
	if (feci->setRootPath(QETApp::companyElementsDirN(),
				  set_data,
				  m_hide_element)) {
		invisibleRootItem()->appendRow(feci);
		if (set_data)
			feci->setUpData();
	}
	else
		delete feci;
}

/**
	@brief ElementsCollectionModel::addCustomCollection
	Add the custom elements collection to this model
	@param set_data
*/
void ElementsCollectionModel::addCustomCollection(bool set_data)
{
	FileElementCollectionItem *feci = new FileElementCollectionItem();
	if (feci->setRootPath(QETApp::customElementsDirN(),
				  set_data,
				  m_hide_element)) {
		invisibleRootItem()->appendRow(feci);
		if (set_data)
			feci->setUpData();
	}
	else
		delete feci;
}

/**
 * @brief ElementsCollectionModel::addLocation
 * Add the element or directory to this model.
 * If the location is already managed by this model, do nothing.
 * @param location
 */
void ElementsCollectionModel::addLocation(const ElementsLocation& location)
{
	QModelIndex index = indexFromLocation(location);
	if (index.isValid())
		return;

	ElementCollectionItem *last_item = nullptr;
	QString collection_name;

	if (location.isProject()) {
		QETProject *project = location.project();

		if (project) {
			XmlProjectElementCollectionItem *xpeci =
			m_project_hash.value(project);

			last_item = xpeci->lastItemForPath(
				location.collectionPath(false),
											   collection_name);
		}
	}
	// Macros and Custom Collection are handled here
	else if (location.isCustomCollection() || location.isMacrosCollection()) {
		QList <ElementCollectionItem *> child_list;

		for (int i=0 ; i<rowCount() ; i++)
			child_list.append(static_cast<ElementCollectionItem *>(item(i)));

		foreach(ElementCollectionItem *eci, child_list) {

			if (eci->type() == FileElementCollectionItem::Type) {
				FileElementCollectionItem *feci =
				static_cast<FileElementCollectionItem *>(eci);

				// Wir prüfen explizit, ob es Custom ODER Macros ist, und weisen es richtig zu.
				if ((location.isCustomCollection() && feci->isCustomCollection()) ||
					(location.isMacrosCollection() && feci->isMacrosCollection())) {

					last_item = feci->lastItemForPath(
						location.collectionPath(false),
													  collection_name);
					if(last_item)
						break;
					}
			}
		}
	}

	if (last_item)
		last_item->addChildAtPath(collection_name);
}

/**
	@brief ElementsCollectionModel::addProject
	Add project to this model
	@param project : project to add.
	@param set_data :
	if true, setUpData is called for every ElementCollectionItem of project
*/
void ElementsCollectionModel::addProject(QETProject *project, bool set_data)
{
	if (m_project_list.contains(project))
		return;

	m_project_list.append(project);
	int row = m_project_list.indexOf(project);
	XmlProjectElementCollectionItem *xpeci = new XmlProjectElementCollectionItem();
	m_project_hash.insert(project, xpeci);

	xpeci->setProject(project, set_data);
	insertRow(row, xpeci);
	if (set_data)
		xpeci->setUpData();
	connect(project->embeddedElementCollection(),
		&XmlElementCollection::elementAdded,
		this, &ElementsCollectionModel::elementIntegratedToCollection);
	connect(project->embeddedElementCollection(),
		&XmlElementCollection::elementChanged,
		this, &ElementsCollectionModel::updateItem);
	connect(project->embeddedElementCollection(),
		&XmlElementCollection::elementRemoved,
		this, &ElementsCollectionModel::itemRemovedFromCollection);
	connect(project->embeddedElementCollection(),
		&XmlElementCollection::directoryRemoved,
		this, &ElementsCollectionModel::itemRemovedFromCollection);
	connect(project, &QETProject::projectTitleChanged,
		this, &ElementsCollectionModel::projectNameChanged);
	connect(project, &QETProject::projectFilePathChanged,
		this, &ElementsCollectionModel::projectNameChanged);
}

/**
	@brief ElementsCollectionModel::removeProject
	Remove project from this model
	@param project
*/
void ElementsCollectionModel::removeProject(QETProject *project)
{
	if (!m_project_list.contains(project))
		return;

		//A loading may be setting up this project's items on worker
		//threads: let it end, and keep the items about to be deleted out of
		//the list applied when it is finished.
	m_future.waitForFinished();
	for (ElementCollectionItem *eci : projectItems(project))
	{
#ifdef Q_OS_WASM
			//One already set up: the next to set up moves down with it
		const qsizetype index = m_items_list_to_setUp.indexOf(eci);
		if (index >= 0 && index < m_set_up_count)
			--m_set_up_count;
#endif
		m_items_list_to_setUp.removeOne(eci);
	}

	int row = m_project_list.indexOf(project);
	if (removeRows(row, 1, QModelIndex())) {
		m_project_list.removeOne(project);
		m_project_hash.remove(project);
		disconnect(project->embeddedElementCollection(),
			   &XmlElementCollection::elementAdded,
			   this,
			   &ElementsCollectionModel::elementIntegratedToCollection);
		disconnect(project->embeddedElementCollection(),
			   &XmlElementCollection::elementChanged,
			   this, &ElementsCollectionModel::updateItem);
		disconnect(project->embeddedElementCollection(),
			   &XmlElementCollection::elementRemoved,
			   this,
			   &ElementsCollectionModel::itemRemovedFromCollection);
		disconnect(project->embeddedElementCollection(),
			   &XmlElementCollection::directoryRemoved,
			   this,
			   &ElementsCollectionModel::itemRemovedFromCollection);
		disconnect(project, &QETProject::projectTitleChanged,
			   this, &ElementsCollectionModel::projectNameChanged);
		disconnect(project, &QETProject::projectFilePathChanged,
			   this, &ElementsCollectionModel::projectNameChanged);
	}
}

/**
	@brief ElementsCollectionModel::project
	@return every project added to this model
*/
QList<QETProject *> ElementsCollectionModel::project() const
{
	return m_project_list;
}

/**
	@brief ElementsCollectionModel::highlightUnusedElement
	Highlight every unused element of managed project.
	@see QETProject::unusedElements()
*/
void ElementsCollectionModel::highlightUnusedElement()
{
		//Reset only the items currently highlighted in red, so elements that
		//are no longer unused lose the highlight. Scoping to the red
		//Dense4Pattern avoids touching other backgrounds (e.g. the amber
		//"show this dir" highlight) and avoids needless updates on big
		//collections (issue #159).
	for (ElementCollectionItem *eci : items())
		if (eci->background().style() == Qt::Dense4Pattern &&
		    eci->background().color() == Qt::red)
			eci->setBackground(QBrush());

	QList <ElementsLocation> unused;

	foreach (QETProject *project, m_project_list)
		unused.append(project->unusedElements());

	QBrush brush;
	brush.setStyle(Qt::Dense4Pattern);
	brush.setColor(Qt::red);

	foreach (ElementsLocation location, unused) {
		QModelIndex index = indexFromLocation(location);
		if (index.isValid()) {
			QStandardItem *qsi = itemFromIndex(index);
			if (qsi)
				qsi->setBackground(brush);
		}
	}
}

/**
	@brief ElementsCollectionModel::items
	@return every ElementCollectionItem owned by this model
*/
QList <ElementCollectionItem *> ElementsCollectionModel::items() const
{
	QList <ElementCollectionItem *> list;

	for (int i=0 ; i<rowCount() ; i++) {
		ElementCollectionItem *eci = static_cast<ElementCollectionItem *>(item(i));
		list.append(eci);
		list.append(eci->items());
	}

	return list;
}

/**
	@brief ElementsCollectionModel::projectItems
	@param project
	@return return all items for project. the list can be empty
*/
QList<ElementCollectionItem *> ElementsCollectionModel::projectItems(
		QETProject *project) const
{
	QList <ElementCollectionItem *> list;

	if (m_project_list.contains(project)) {
		ElementCollectionItem *eci = m_project_hash.value(project);
		list.append(eci);
		list.append(eci->items());
	}

	return list;
}

/**
	@brief ElementsCollectionModel::hideElement
	Hide element in this model, only directory is managed
*/
void ElementsCollectionModel::hideElement()
{
	m_hide_element = true;
	foreach(ElementCollectionItem *eci, items()) {
		if (eci->isElement()) {
			removeRow(eci->row(), indexFromItem(eci).parent());
		}
	}
}

/**
 * @brief ElementsCollectionModel::indexFromLocation
 * Return the index who represent location.
 * Index can be non valid
 * @param location
 * @return
 */
QModelIndex ElementsCollectionModel::indexFromLocation(
	const ElementsLocation &location)
{
	QList <ElementCollectionItem *> child_list;

	for (int i=0 ; i<rowCount() ; i++){
		child_list.append(static_cast<ElementCollectionItem *>(item(i)));
	}

	foreach(ElementCollectionItem *eci, child_list) {

		ElementCollectionItem *match_eci = nullptr;

		if (eci->type() == FileElementCollectionItem::Type) {
			if (FileElementCollectionItem *feci = static_cast<FileElementCollectionItem *>(eci)) {

				// Macro check added so the model finds the path in the tree
				if ( (location.isCommonCollection() && feci->isCommonCollection()) ||
					(location.isCompanyCollection() && feci->isCompanyCollection()) ||
					(location.isMacrosCollection() && feci->isMacrosCollection()) ||
					(location.isCustomCollection() && feci->isCustomCollection()) ) {

					match_eci = feci->itemAtPath(location.collectionPath(false));
					}
			}
		}
		else if (eci->type() == XmlProjectElementCollectionItem::Type) {
			if (XmlProjectElementCollectionItem *xpeci = static_cast<XmlProjectElementCollectionItem *>(eci)) {
				match_eci = xpeci->itemAtPath(location.collectionPath(false));
			}
		}

		if (match_eci)
			return indexFromItem(match_eci);
	}

	return QModelIndex();
}

/**
	@brief ElementsCollectionModel::elementIntegratedToCollection
	When an element is added to embedded collection of a project,
	this method create and display the new element
	@param path :
	-The path of the new element in the embedded collection of a project
*/
void ElementsCollectionModel::elementIntegratedToCollection(const QString& path)
{
	QObject *object = sender();
	XmlElementCollection *collection = static_cast<XmlElementCollection *> (object);
	if (!collection)
		return;

	QETProject *project = nullptr;

		//Get the owner project of the collection
	foreach (QETProject *prj, m_project_list) {
		if (prj->embeddedElementCollection() == collection) {
			project = prj;
		}
	}

	if (project) {
		XmlProjectElementCollectionItem *xpeci = m_project_hash.value(project);

		QString collection_name;
		ElementCollectionItem *eci = xpeci->lastItemForPath(
					path,
					collection_name);
		if (!eci)
			return;

		eci->addChildAtPath(collection_name);
	}
}

/**
	@brief ElementsCollectionModel::itemRemovedFromCollection
	This method must be called by a signal, to get a sender.
	@param path
*/
void ElementsCollectionModel::itemRemovedFromCollection(const QString& path)
{
	QObject *object = sender();
	XmlElementCollection *collection = static_cast<XmlElementCollection *> (object);
	if (!collection)
		return;

	QETProject *project = nullptr;

		//Get the owner project of the collection
	foreach (QETProject *prj, m_project_list) {
		if (prj->embeddedElementCollection() == collection) {
			project = prj;
		}
	}

	if (project) {
		QModelIndex index = indexFromLocation(
					ElementsLocation(path, project));
		if (index.isValid())
			removeRow(index.row(), index.parent());
	}
}

/**
	@brief ElementsCollectionModel::updateItem
	Update the item at path
	@param path
*/
void ElementsCollectionModel::updateItem(const QString& path)
{
	QObject *object = sender();
	XmlElementCollection *collection = static_cast<XmlElementCollection *> (object);
	if (!collection)
		return;

	QETProject *project = nullptr;

		//Get the owner project of the collection
	foreach (QETProject *prj, m_project_list) {
		if (prj->embeddedElementCollection() == collection) {
			project = prj;
		}
	}

	if (project) {
		ElementCollectionItem *eci = m_project_hash.value(project)->itemAtPath(path);
		if (!eci)
			return;

		eci->clearData();
		eci->setUpData();
	}
}

/**
	@brief ElementsCollectionModel::projectNameChanged
	Update the displayed name of the collection of project,
	when its title or its file path changed.
	@param project
*/
void ElementsCollectionModel::projectNameChanged(QETProject *project)
{
	if (XmlProjectElementCollectionItem *xpeci = m_project_hash.value(project))
		xpeci->updateProjectName();
}
