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

#include "qetproject.h"
#include "devicebyid.h"
#include "waitingcontacts.h"
#include "qetunits.h"
#include "qetgraphicsitem/dimensionitem.h"
#include "qetgraphicsitem/cabinetlayoutreferenceitem.h"
#include "ElementsCollection/terminaluuids.h"
#include "TerminalStrip/terminalstriplabels.h"
#include "container/qetcontainer.h"
#include "container/qetcontainerdb.h"
#include "container/qetzwriter.h"
#include "dataBase/qetdbfile.h"

#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/assignvariables.h"
#include "autoNum/numberfolioscommand.h"
#include "autoNum/numerotationcontext.h"
#include "autoNum/numerotationcontextcommands.h"
#include "autoNum/renumberelementscommand.h"
#include "autoNum/wirenumberpattern.h"
#include "cable/cable.h"
#include "cable/cablemanager.h"
#include "cable/cablepart.h"
#include "bridge/bridge.h"
#include "bridge/bridgepart.h"
#include "autoNum/elementautonumschemecommand.h"
#include "diagram.h"
#include "diagramevent/diagrameventinterface.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/terminal.h"
#include "properties/terminaldata.h"
#include "undocommand/linkelementcommand.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetapp.h"
#include "qetmessagebox.h"
#include "qetresult.h"
#include "titleblock/integrationmovetemplateshandler.h"
#include "titleblock/movetemplateshandler.h"
#include "titleblocktemplate.h"
#include "ui/dialogwaiting.h"
#include "ui/importelementdialog.h"
#include "TerminalStrip/terminalstrip.h"
#include "qetxml.h"
#include "qetinformation.h"
#include "qetversion.h"
#include "undocommand/adddiagramcommand.h"
#include "project/newprojectdefaults.h"
#include "utils/previousversions.h"
#include "utils/qetsettings.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QHash>
#include <QTimer>
#include <QtConcurrentRun>

#include <QtDebug>
#include <algorithm>
#include <utility>

static int BACKUP_INTERVAL = 1200000; //interval in ms of backup = 20min

bool QETProject::m_backup_enabled = true;

void QETProject::setBackupEnabled(bool enabled)
{
	m_backup_enabled = enabled;
}

/**
	@brief QETProject::QETProject
	Create a empty project
	@param parent
*/
QETProject::QETProject(QObject *parent) :
QObject              (parent),
m_titleblocks_collection(this),
m_data_base(this, this),
m_project_properties_handler{this}
{
	setDefaultTitleBlockProperties(TitleBlockProperties::defaultProperties());

	m_elements_collection = new XmlElementCollection(this);
	init();

		//A new project keeps the texts of its turned symbols horizontal; a
		//project saved without the setting is read with it off, so it looks
		//as it always did (readSymbolTextsXml())
	m_upright_symbol_texts = true;

	QSettings settings;

		//Read auto break conductor default from global settings
	setAutoBreakConductor(settings.value(QStringLiteral("diagrameditor/auto_break_conductor"), false).toBool());

		//A new project draws its terminals the way the settings chose it
		//for new projects (Configure QElectroTech > New project), off when
		//they say nothing: the drawing is then the one it always was. Every
		//project saved after that keeps its own choice (readTerminalLabelSplitXml())
	setTerminalLabelSplit(settings.value(QStringLiteral("diagrameditor/defaultterminallabelling"), false).toBool());

		//A new project starts with the potential types the settings chose
		//for new projects (Configure QElectroTech > New project). A
		//project read keeps what its file says (readPotentialTypesXml())
	m_potential_types = PotentialTypes::fromSettings(
			settings, PotentialTypes::settingsKey());

		//Read chained reports default from global settings (enabled for newly created projects when setting is on)
	m_chained_reports = settings.value(QStringLiteral("project/enable-chained-reports"), false).toBool();
	m_has_chained_reports_attribute = true;
		//A new project chains its folio reports by the label each of them
		//carries, or by the function of the wire its terminal holds, as
		//the settings chose it. A project read keeps what its file says
		//(readChainedReportsXml())
	m_chained_reports_key = reportLinkKeyFromString(settings.value(
				QStringLiteral("project/chained-reports-key"),
				QStringLiteral("label")).toString());

		//A new project has its bridges join the circuit when the
		//settings chose it for new projects (Configure QElectroTech >
		//General). A project read keeps what its file says
		//(readDefaultPropertiesXml())
	m_bridges_join_potential = settings.value(
				QStringLiteral("project/bridges-join-potential"),
				false).toBool();

		//The other options the settings chose for new projects (Configure
		//QElectroTech > New project > Options), as they always were when
		//the settings say nothing. A project read keeps what its file says
	const NewProjectDefaults defaults = NewProjectDefaults::fromSettings(settings);
	m_auto_conductor = defaults.auto_conductor;
	m_follow_device_types = defaults.follow_device_types;
	m_contacts_follow_id = defaults.contacts_follow_id;
		//Made in init(), with the option still off
	m_waiting_contacts->readDevices();
	m_plant_location_inherited = defaults.plant_and_location_inherited;
	m_terminal_sides = defaults.terminal_sides;
	m_designation_display = defaults.designation_display;
	if (defaults.number_wires)
		WireNumberPattern::write(m_project_properties,
				WireNumberPattern::oneCount());
	if (defaults.drawing_standard != DrawingStandard::AsBefore) {
		m_project_properties.addValue(drawingStandardKey(),
				drawingStandardName(defaults.drawing_standard));
		refreshScaleCache();
	}

		//A new project draws its definition marks the way the last
		//customized drawing chose it for new projects (the "Use for
		//new projects" box of its editor), the standard drawing when
		//nothing was ever chosen. Every project saved after that
		//keeps its own style (readDefinitionMarkStyleXml())
	m_definition_mark_style.fromSettings(settings, QStringLiteral("diagrameditor/default"));

	int size = settings.beginReadArray(QStringLiteral("diagrameditor/defaultguides"));
	for (int i = 0; i < size; ++i) {
		settings.setArrayIndex(i);
		GuideProperties g;
		g.orientation = settings.value(QStringLiteral("orientation"), 0).toInt();
		g.position = settings.value(QStringLiteral("position"), 0.0).toReal();
		g.color = QColor(settings.value(QStringLiteral("color"), QStringLiteral("#ff0000")).toString());
		m_default_guides.append(g);
	}
	settings.endArray();

		//Load global auto-numbering defaults from QSettings
	{
		auto conductorData = NumerotationContext::loadFromSettings(settings, QStringLiteral("autonum/conductor"));
		for (auto it = conductorData.first.constBegin(); it != conductorData.first.constEnd(); ++it) {
			addConductorAutoNum(it.key(), it.value());
		}
		if (!conductorData.second.isEmpty()) {
			setCurrentConductorAutoNum(conductorData.second);
		}

		auto elementData = NumerotationContext::loadFromSettings(settings, QStringLiteral("autonum/element"));
		for (auto it = elementData.first.constBegin(); it != elementData.first.constEnd(); ++it) {
			addElementAutoNum(it.key(), it.value());
		}
		if (!elementData.second.isEmpty()) {
			setCurrrentElementAutonum(elementData.second);
		}

		auto folioData = NumerotationContext::loadFromSettings(settings, QStringLiteral("autonum/folio"));
		for (auto it = folioData.first.constBegin(); it != folioData.first.constEnd(); ++it) {
			addFolioAutoNum(it.key(), it.value());
		}

			//The cable numbering rule a project starts with, so a project
			//made from these defaults numbers its cables the way the
			//global settings say without having to be opened first.
		auto cableData = NumerotationContext::loadFromSettings(settings, QStringLiteral("autonum/cable"));
		for (auto it = cableData.first.constBegin(); it != cableData.first.constEnd(); ++it) {
			addCableAutoNum(it.key(), it.value());
		}
		if (!cableData.second.isEmpty()) {
			setCurrentCableAutoNum(cableData.second);
		}
			//Without one, W1, W2, W3... when the options say so
		if (defaults.number_cables && !hasCableAutoNum()) {
			NumerotationContext count;
			count.addValue(QStringLiteral("string"), QStringLiteral("W"));
			count.addValue(QStringLiteral("unit"), 1);
			addCableAutoNum(cableAutoNumRuleName(), count);
			setCurrentCableAutoNum(cableAutoNumRuleName());
		}
	}
	storeSettings();
}

ProjectPropertiesHandler &QETProject::projectPropertiesHandler()
{
	return m_project_properties_handler;
}

/**
	@brief QETProject::QETProject
	Construct a project from a .qet file
	@param path : path of the file
	@param parent : parent QObject
*/
QETProject::QETProject(const QString &path, QObject *parent) :
	QETProject(path, QetDbFile::OutsideEdit::Refuse, parent)
{
}

/**
	@brief QETProject::QETProject
	Construct a project from a file, a .qetdb another program wrote to
	since its save opened as @p outside says (QetDbFile::read())
*/
QETProject::QETProject(const QString &path, QetDbFile::OutsideEdit outside, QObject *parent) :
	QObject              (parent),
	m_titleblocks_collection(this),
	m_data_base(this, this),
	m_project_properties_handler{this}
{
	m_outside_edit = outside;
	QFile file(path);
	m_state = openFile(&file);
	if (m_state != ProjectState::Ok) {
		return;
	}

		//The file just read already holds everything a crash could lose, so
		//there is nothing to back up until the project is changed.
	m_backup_needed = false;
	init();

		//The project database as the open leaves it, for comparing two ways
		//of opening (S4x X2: from a .qetdb's tables or from its document)
	const QString dump_path = qEnvironmentVariable("QET_DUMP_DB_STATE");
	if (!dump_path.isEmpty()) {
		m_data_base.updateDB();
		QFile dump(dump_path);
		if (dump.open(QIODevice::WriteOnly | QIODevice::Truncate))
			dump.write(m_data_base.stateDump().toUtf8());
	}
}

/**
	@brief QETProject::QETProject
	@param backup : backup file to open, QETProject take ownership of backup.
	@param parent : parent QObject
*/
QETProject::QETProject(KAutoSaveFile *backup, QObject *parent) :
	QObject              (parent),
	m_titleblocks_collection(this),
	m_data_base(this, this),
	m_project_properties_handler{this}
{
	m_state = openFile(backup);
		//Failed to open from the backup, try to open the crashed
	if (m_state != ProjectState::Ok)
	{
		QFile file(QET::autosaveManagedFilePath(backup->managedFile()));
		m_state = openFile(&file);
		if(m_state != ProjectState::Ok)
		{
			backup->open(QIODevice::ReadWrite);
			delete backup;
			return;
		}
	}
		//Set the real path, instead of the path of the backup.
	setFilePath(QET::autosaveManagedFilePath(backup->managedFile()));
	delete  backup;

		//Set the project to read only mode if the file it.
	QFileInfo fi(m_file_path);
	setReadOnly(!fi.isWritable());

	init();
}

/**
	@brief QETProject::QETProject
	Construct a project recovered from the working copy a QElectroTech
	that did not close normally left (QET-SQL-FORMAT S3z3)
	@param recovered : the .qet written from the working copy
	@param file_path : the file of the project it was, empty if never saved
	@param parent : parent QObject
*/
QETProject::QETProject(const QString &recovered, const QString &file_path, QObject *parent) :
	QObject              (parent),
	m_titleblocks_collection(this),
	m_data_base(this, this),
	m_project_properties_handler{this}
{
	QFile file(recovered);
	m_state = openFile(&file);
	if (m_state != ProjectState::Ok) {
		return;
	}
		//The path of the project, instead of the one written from the copy
	setFilePath(file_path);
	const QFileInfo fi(m_file_path);
	setReadOnly(fi.exists() && !fi.isWritable());

	init();
		//What the file lacks: it has to be saved, as a project reopened
		//from a recovery file. The working copy's first commit, in init(),
		//noted it unmodified: commit again, or a second crash before an
		//edit would leave a copy with nothing to recover.
	setModified(true);
	m_data_base.commitWorkingCopy();
}

/**
	@brief QETProject::~QETProject
	Destructor
*/
QETProject::~QETProject()
{
		//Wait for any in-flight async crash-recovery backup to finish: the worker
		//writes through m_backup_files, a member that would otherwise be destroyed
		//under it (issue #492).
	m_backup_future.waitForFinished();
		//It reads the database after each step, and clearing the stack is one
	delete m_waiting_contacts;
	m_waiting_contacts = nullptr;

		//We block database signal to avoid hundreds of unnecessary emitted signal
		//due to deletion (diagram, item, etc...) and as much update made in the not yet deleted things.
	m_data_base.blockSignals(true);
		//Same reasoning for the rebuild itself : destroying a table relinks
		//the tables that were chained to it, which re-queries the database,
		//which rebuilds it completely -- for a project that is on its way out.
		//Nothing can observe the result : the database is destroyed with it.
	m_data_base.setUpdateBlocked(true);

		//Each time a diagram is deleted we also remove it from m_diagram_list
		//because a lot of thing append during the destructor of a diagram class
		//and one of these thing (not directly in the destructor of the diagram
		//but in another destructor called by the diagram destructor)
		//is to get the diagram list of the project to make some updates @see QList<Diagram *> QETProject::diagrams() const.
		//So we need to remove the freshly deleted diagram from the list
		//in each iteration of the loop to avoid  the use of a dangling pointer.
	const auto diag_list = m_diagrams_list;
	for (const auto &diagram : diag_list)
	{
		delete  diagram;
		m_diagrams_list.removeOne(diagram);
	}

		//A diagram can be detached from this project (detachDiagram(), used by
		//both removeDiagram() and RemoveDiagramCommand::redo()) and scheduled
		//for deferred deletion via deleteLater(), without that deletion having
		//actually run yet -- deleteLater() only fires on the next event-loop
		//iteration, and nothing guarantees one runs before this destructor
		//does. Such a diagram is no longer in m_diagrams_list (so the loop
		//above never touches it) but is still a QObject child of this project
		//(Diagram's constructor passes `project` straight to QGraphicsScene's
		//parent argument). Left alone, it is destroyed later by QObject's own
		//automatic child cleanup in ~QObject(), which runs AFTER m_data_base
		//(a plain value member, destroyed by ordinary C++ member teardown)
		//has already been destroyed -- and Diagram's destructor calls back
		//into dataBase()->removeElement() for each of its elements, so that
		//ordering is a use-after-free (confirmed by crash: SIGSEGV in
		//QSqlResult::exec(), called from Diagram::~Diagram() by way of
		//Diagram::removeItem(), by way of QObjectPrivate::deleteChildren()).
		//Delete any such stragglers now, synchronously, while m_data_base is
		//still alive. The deleteLater() event, if it is ever processed
		//afterward, is a safe no-op on an already-deleted QObject.
	const auto orphaned_diagrams = findChildren<Diagram *>(QString(), Qt::FindDirectChildrenOnly);
	for (Diagram *diagram : orphaned_diagrams) {
		delete diagram;
	}
}

/**
	@brief QETProject::dataBase
	@return The data base of this project
*/
projectDataBase *QETProject::dataBase()
{
	return &m_data_base;
}

/**
	@brief QETProject::uuid
	@return the uuid of this project
*/
QUuid QETProject::uuid() const
{
	return m_uuid;
}

/**
	@brief QETProject::containerPicture
	The folio pictures of a .qetz are kept as bytes beside the document,
	not as base64 text in it (QetContainer::join()), for as long as the
	project is open: a folio built after opening still finds its pictures.
	They cost almost no memory, sharing their bytes with the pictures
	built from them.
	@return the picture in @p file, or an empty array when there is none
*/
QByteArray QETProject::containerPicture(const QString &file) const
{
	return m_container.picture(file);
}

/**
	@brief QETProject::renewedSharedUuid
	While the project opens: the uuid of the @p ordinal -th symbol carrying
	@p uuid on the folio at @p folio_index (in the file's order), when
	other symbols of the project carry the same uuid and this copy is not
	the one keeping it (readDiagramsXml()). Derived from the uuid and the
	folio's uuid, so the same file gives the same uuid on every open.
	@return a null uuid when this symbol keeps its uuid
*/
QUuid QETProject::renewedSharedUuid(int folio_index, int ordinal, const QUuid &uuid,
									const QUuid &folio_uuid)
{
	const auto keeper = m_shared_uuid_keepers.constFind(uuid);
	if (keeper == m_shared_uuid_keepers.constEnd()
			|| (keeper->first == folio_index && keeper->second == ordinal)) {
		return QUuid();
	}
	return derivedItemUuid(QStringLiteral("element-copy"),
						   uuid.toString() + QLatin1Char('\n') + folio_uuid.toString());
}

/**
	@brief QETProject::derivedItemUuid
	A uuid for an item of this project that was saved without one, the same
	on every load of the same file.
	@p key describes the item by what it is, never by its place in the file
	or its folio's index: inserting or moving a folio must not change it.
	Items with the same @p kind and @p key anywhere in the project (a copied
	folio, two identical symbols stacked on one spot) are told apart by a
	counter, in load order among those items alone.

	A derived uuid is never one the file already carries: an item saved with
	a derived uuid and then moved or re-connected keeps it, so a newcomer
	later taking its old place or ends would otherwise derive the same one.
	The file's saved uuids are collected before any folio loads
	(readDiagramsXml()), so the result still depends on the file alone.

	uuids are unique within one project; copies of a project share them, as
	they share every saved uuid. Anything bringing items in from another
	project must renew them, as paste does.
	@return a UUID v5, which cannot collide with the v4 uuids given to new
	items
*/
QUuid QETProject::derivedItemUuid(const QString &kind, const QString &key)
{
	static const QUuid derived_ns(QStringLiteral("{7d1e9c3a-5b2f-4e8a-9c61-2f4b8d0e6a17}"));
	const QString full = kind + QLatin1Char('\n') + key;
	int &n = m_derived_uuid_keys[full];
	QUuid uuid;
	do {
		uuid = QUuid::createUuidV5(derived_ns,
								   n ? full + QLatin1Char('\n') + QString::number(n) : full);
		++n;
	} while (m_saved_item_uuids.contains(uuid));
	return uuid;
}

/**
	@brief QETProject::init
*/
void QETProject::init()
{
	connect(&m_titleblocks_collection, &TitleBlockTemplatesCollection::changed, this, &QETProject::updateDiagramsTitleBlockTemplate);
	connect(&m_titleblocks_collection, &TitleBlockTemplatesCollection::aboutToRemove, this, &QETProject::removeDiagramsTitleBlockTemplate);

		//The default layout of the terminal strips is a setting of the project
	connect(&m_project_properties_handler.terminalStripLayoutHandler(), &TerminalStripLayoutsHandler::changed,
			this, &QETProject::storeSettings);

		//What changes the saved items of folios not built (lazy folios):
		//a folio's position, number or the folio total in their texts,
		//the report and cross-reference settings, a symbol's definition.
		//A folio not built is then built to be saved (writesKeptFolios())
	connect(this, &QETProject::diagramAdded, this, &QETProject::markKeptFoliosStale);
	connect(this, &QETProject::diagramRemoved, this, &QETProject::markKeptFoliosStale);
	connect(this, &QETProject::projectDiagramsOrderChanged, this, &QETProject::markKeptFoliosStale);
	connect(this, &QETProject::reportPropertiesChanged, this, &QETProject::markKeptFoliosStale);
	connect(this, &QETProject::XRefPropertiesChanged, this, &QETProject::markKeptFoliosStale);

	m_undo_stack = new QUndoStack(this);
		//First, so that what it links is part of what the step changed
	m_waiting_contacts = new WaitingContacts(this);
		//Folios not built are saved as read until something is edited
		//(m_edited_since_open, toXml())
	connect(m_undo_stack, &QUndoStack::indexChanged, this, [this]() {m_edited_since_open = true;});
		//An edit may give a folio shown partners not built
	connect(m_undo_stack, &QUndoStack::indexChanged, this, [this]() {m_folios_shown.clear();});
	connect(m_undo_stack, &QUndoStack::cleanChanged, this, &QETProject::undoStackChanged);
		//An edit can change which wires a source reaches
	connect(m_undo_stack, &QUndoStack::indexChanged, this, &QETProject::scheduleDerivedPotentialTypes);

		//What counts as a change for writeBackup(): the undo stack moving,
		//setModified(true), and the embedded collections, which can change
		//without going through either.
	const auto backup_needed = [this]() { m_backup_needed = true; };
	connect(m_undo_stack, &QUndoStack::indexChanged, this, backup_needed);
		//Each step of the undo stack reaches the working copy at once (S3z2):
		//no event loop runs during a --run script. The database is the
		//context: it is gone before the stack's clear() in the teardown.
	connect(m_undo_stack, &QUndoStack::indexChanged, &m_data_base, &projectDataBase::commitWorkingCopy);
		//An open revision ticks the folios each step edits (#2069)
	connect(m_undo_stack, &QUndoStack::indexChanged, this, &QETProject::tickEditedFolios);
	connect(m_undo_stack, &QUndoStack::indexChanged,
			this, &QETProject::undoStackIndexChanged);
		//What contacts linked without a step of their own change is noted
		//as a step is
	connect(m_waiting_contacts, &WaitingContacts::linkedAfterStep, this, [this]() {
		m_edited_since_open = true;
		m_folios_shown.clear();
		setModified(true);
		m_data_base.commitWorkingCopy();
		tickEditedFolios();
	});
	connect(&m_titleblocks_collection, &TitleBlockTemplatesCollection::changed, this, backup_needed);
	connect(&m_titleblocks_collection, &TitleBlockTemplatesCollection::aboutToRemove, this, backup_needed);
	connect(m_elements_collection, &XmlElementCollection::elementAdded, this, backup_needed);
	connect(m_elements_collection, &XmlElementCollection::elementChanged, this, backup_needed);
	connect(m_elements_collection, &XmlElementCollection::elementChanged, this, &QETProject::markKeptFoliosStale);
	connect(m_elements_collection, &XmlElementCollection::elementRemoved, this, backup_needed);
	connect(m_elements_collection, &XmlElementCollection::directorieAdded, this, backup_needed);
	connect(m_elements_collection, &XmlElementCollection::directoryRemoved, this, backup_needed);
		//The project database holds the embedded symbols and templates as
		//saved; a template is removed after aboutToRemove(), so they are
		//written when the database is next read
	const auto collections_changed = [this]() { m_data_base.queueCollections(); };
	connect(&m_titleblocks_collection, &TitleBlockTemplatesCollection::changed, this, collections_changed);
	connect(&m_titleblocks_collection, &TitleBlockTemplatesCollection::aboutToRemove, this, collections_changed);
	connect(m_elements_collection, &XmlElementCollection::elementAdded, this, collections_changed);
	connect(m_elements_collection, &XmlElementCollection::elementChanged, this, collections_changed);
	connect(m_elements_collection, &XmlElementCollection::elementRemoved, this, collections_changed);
	connect(m_elements_collection, &XmlElementCollection::directorieAdded, this, collections_changed);
	connect(m_elements_collection, &XmlElementCollection::directoryRemoved, this, collections_changed);
		//Taken from a .qetdb's tables, they hold the collection this project
		//was read from (S4x X2): comparing it again costs 0.5 s on f2099
	if (!m_data_base.adopted())
		m_data_base.queueCollections();

	m_save_backup_timer.setInterval(BACKUP_INTERVAL);
	connect(&m_save_backup_timer, &QTimer::timeout, this, &QETProject::writeBackup);
	m_save_backup_timer.start();
	writeBackup();

	QSettings settings;
	int autosave_interval = settings.value(QStringLiteral("diagrameditor/autosave-interval"), 0).toInt();
	if(autosave_interval > 0)
	{
		int ms = autosave_interval*60*1000;
		m_autosave_timer.setInterval(ms);
		connect(&m_autosave_timer, &QTimer::timeout, this, [this]()
		{
				//Not while folios are being built (the event loop can run
				//then, see setFolioBuildObserver()) : the next time
			if (this->m_state == ProjectParsingRunning) {
				return;
			}
			if(!this->m_file_path.isEmpty())
			{
					//No one is there to ask: a file changed behind this
					//QET is left alone
				const QETResult result = this->write();
				if (!result.isOk())
					qWarning() << "autosave:" << result.errorMessage();
			}
		});
		m_autosave_timer.start();
	}

		//The project is open: the first commit makes its working copy one
		//to recover after a crash (S3z2)
	m_data_base.workingCopyOpened();
}

/**
	@brief QETProject::derivedUuid
	Name-based (version 5) uuid for a project file that has no uuid yet,
	because it was written before the uuid was persisted.

	A random uuid would do as an identity, but it would make saving an
	unmodified legacy project non-reproducible : every load would invent a
	different one and write it out (see #754). The uuid is therefore derived
	from the content of the file, so the same file always yields the same
	uuid, while two different projects practically never share one.
	Carriage returns are dropped first, so that a checkout with CRLF line
	endings (Windows, git autocrlf) gives the same uuid as one with LF.

	It is computed once, when the file is loaded, and saved from then on :
	editing, renaming or moving the project later does not change it.
	@param content : the raw content of the project file
	@return the derived uuid
*/
QUuid QETProject::derivedUuid(const QByteArray &content)
{
		//Fixed namespace for QElectroTech project uuids, never change it :
		//doing so would change the uuid given to every legacy project.
	static const QUuid project_namespace(
				QStringLiteral("{c8c75719-0fea-4b1c-9f4b-2dd179fb2f0c}"));

		//Same result as QUuid::createUuidV5(project_namespace,
		//"qet-project-legacy\n" + content without '\r'), hashed in place :
		//copying the content twice took 2 s of opening a 263 MB project.
	QCryptographicHash hash(QCryptographicHash::Sha1);
	hash.addData(project_namespace.toRfc4122());
	hash.addData(QByteArrayView("qet-project-legacy\n"));
	const QByteArrayView view(content);
	qsizetype start = 0;
	while (start < view.size()) {
		qsizetype cr = view.indexOf('\r', start);
		if (cr < 0)
			cr = view.size();
		hash.addData(view.sliced(start, cr - start));
		start = cr + 1;
	}
	QByteArray bytes = hash.result().left(16);
	bytes[6] = char((bytes[6] & 0x0F) | 0x50); // version 5
	bytes[8] = char((bytes[8] & 0x3F) | 0x80); // RFC 4122 variant
	return QUuid::fromRfc4122(bytes);
}

static QByteArray diskHash(const QString &path, const QByteArray *content = nullptr);

namespace {
/**
	Keeps the copies still on the mouse off the folios while the project is
	written (DiagramEventInterface::setAside()), and puts them back
*/
class CarriedCopiesAside
{
	public:
		explicit CarriedCopiesAside(const QETProject *project)
		{
			for (Diagram *diagram : project->builtFolios()) {
				DiagramEventInterface *tool = diagram->eventInterface();
				if (tool && tool->setAside()) m_tools << tool;
			}
		}
		~CarriedCopiesAside()
		{
			for (const auto &tool : std::as_const(m_tools))
				if (tool) tool->putBack();
		}
		Q_DISABLE_COPY(CarriedCopiesAside)

	private:
		QList<QPointer<DiagramEventInterface>> m_tools;
};
}

/**
	@brief QETProject::openFile
	@param file
	@return
*/
QETProject::ProjectState QETProject::openFile(QFile *file)
{
	QElapsedTimer load_timer;
	load_timer.start();

	bool opened_here = file->isOpen() ? false : true;
	if (opened_here)
	{
			//A .qetz is a zip and is read as bytes: text mode would turn
			//its CR LF pairs into LF on Windows. A .qet is read as text,
			//as it always was.
		if (!file->open(QIODevice::ReadOnly)) {
			return FileOpenFailed;
		}
			//A .qetdb is read as bytes too
		const QByteArray head = file->peek(16);
		if (!QetContainer::isZip(head.left(4)) && !QetDbFile::isDatabase(head)) {
			file->close();
			if (!file->open(QIODevice::ReadOnly | QIODevice::Text)) {
				return FileOpenFailed;
			}
		}
	}
	QFileInfo fi(*file);
	setFilePath(fi.absoluteFilePath());
		//Saved again unchanged, the file keeps its saved date and path
	m_stamped_path = m_file_path;

		//Extract the content of the xml. The raw bytes are kept : a project
		//file without a persisted uuid derives its uuid from them.
	QByteArray content = file->readAll();
		//A .qetdb (experimental): the project it holds, as a .qet's document,
		//handed over without being written as text. Its state on disk is that
		//of the file itself
		//A .qetdb whose first page is damaged no longer says it is one: its
		//name does, unless it holds XML or a zip (QETDB-S4C-PLAN.md P4)
	const bool database = QetDbFile::isDatabase(content.left(16))
			|| (QetDbFile::isDatabasePath(fi.fileName()) && !content.trimmed().startsWith('<')
				&& !content.startsWith("PK\x03\x04"));
	QDomDocument xml_project;
		//The bytes just read are those of the file: hashed for
		//changedOnDisk() while the open goes on (0.2 s of a 44 MB file)
	QFuture<QByteArray> database_hash;
	if (database) {
		QString error;
		database_hash = QtConcurrent::run([content]() { return diskHash(QString(), &content); });
		content.clear();
			//The project database starts from the file's tables (S4x X2);
			//QET_QETDB_NO_ADOPT=1 fills it from the document instead
			//With lazy folios, each folio's items are read from it when the
			//folio is built (S4x X3)
		const auto adopt = [this](const QString &copy) {
			if (qEnvironmentVariableIntValue("QET_QETDB_NO_ADOPT") == 1) return false;
			QString why;
			if (!m_data_base.adoptFile(copy, &why)) {
				qInfo().noquote() << "Project database not read from the file:" << why;
				return false;
			}
			return lazyFolios();
		};
			//QET_QETDB_OUTSIDE_EDIT=back|keep: the choice the editor asks
			//for, from the command line (tests)
		QetDbFile::OutsideEdit outside = m_outside_edit;
		const QString chosen = qEnvironmentVariable("QET_QETDB_OUTSIDE_EDIT");
		if (chosen == QLatin1String("back")) outside = QetDbFile::OutsideEdit::BackToSave;
		else if (chosen == QLatin1String("keep")) outside = QetDbFile::OutsideEdit::KeepChanges;
		QHash<QString, QByteArray> table_digests;
		if (!QetDbFile::read(fi.absoluteFilePath(), &xml_project, &error, adopt, &m_qetdb_repair, outside,
							 &table_digests)) {
			qWarning().noquote() << "Unable to read" << fi.fileName() << ":" << error;
			m_open_error = error;
			if (opened_here) {
				file->close();
			}
			return XmlParsingFailed;
		}
			//The first save hashes again only the tables written since
		m_data_base.openedDigests(table_digests);
	}
	if (database) {
		const QByteArray hash = database_hash.result();
		rememberDiskState(nullptr, &hash);
	} else {
		rememberDiskState(&content);
	}
		//Each folio's text is kept while it is not built (readDiagramsXml()):
		//from a .qet only, a .qetz is a zip of parts
	if (!content.startsWith("PK\x03\x04"))
		m_opened_content = content;
	// PreserveSpacingOnlyNodes: without it, a text node that is entirely
	// whitespace -- e.g. a title-block custom variable deliberately set to
	// a single space, the only way to give it a value other than blank
	// (bugtracker #973) -- is silently dropped by Qt's default parsing,
	// and QDomElement::text() then returns "" for it exactly as if it had
	// never been set. Confirmed in isolation: <a> </a> parses to text()=="",
	// this option makes it text()==" ". Every place in this codebase that
	// walks a QDomNode's children already filters on isElement() (see
	// QET::findInDomElement()), so the extra whitespace-only text nodes
	// this keeps around are inert everywhere but the two elements that
	// call .text() on themselves -- which is exactly where the bug was.
	// The option exists since Qt 6.5; older Qt always drops such nodes,
	// so there an all-whitespace value still reloads as "".
	// QetContainer::parse() does exactly that, for a .qet and for each part
	// of a .qetz alike.
	QString read_error;
		//A .qetz: its entries are kept, for a save to copy the parts of the
		//folios not built (stage D4)
	if (!database && !m_container.read(content, &xml_project, &read_error))
	{
		qWarning().noquote() << "Unable to read" << fi.fileName() << ":" << read_error;
		m_open_error = read_error;
		if(opened_here) {
			file->close();
		}
		return XmlParsingFailed;
	}
	const qint64 xml_parse_ms = load_timer.elapsed();

		//Restore the persisted project uuid before anything else is built
		//from the file. The project database already got its connection name
		//from the uuid created at construction, it does not depend on this.
	const QDomElement root_elmt = xml_project.documentElement();
	if (root_elmt.tagName() == QLatin1String("project"))
	{
		const QUuid persisted_uuid(root_elmt.attribute(QStringLiteral("uuid")));
		m_uuid = persisted_uuid.isNull() ? derivedUuid(database ? xml_project.toByteArray() : content)
										 : persisted_uuid;
	}

		//Build the project from the xml
	readProjectXml(xml_project);
	m_opened_content.clear();


	const qint64 total_ms = load_timer.elapsed();
	qInfo().nospace().noquote()
			<< "Project \"" << fi.fileName() << "\" ("
			<< fi.size() / 1024 << " KiB) opened in "
			<< total_ms / 1000.0 << " seconds (xml parsing "
			<< xml_parse_ms / 1000.0 << ", content "
			<< (total_ms - xml_parse_ms) / 1000.0 << ")";

		//Written by a later QElectroTech that lets this one read it: saving
		//here would drop what this version does not know
	m_from_later_version = m_container.format() > QetContainer::Format;
	if (!fi.isWritable() || m_from_later_version) {
		setReadOnly(true);
	}
	if (m_from_later_version) {
		qInfo().noquote() << QStringLiteral("Project %1 is of .qetz format %2 (this version writes %3): opened read-only")
							 .arg(fi.fileName()).arg(m_container.format()).arg(QetContainer::Format);
	}
	if(opened_here) {
		file->close();
	}
	return m_state;
}

/**
 * @brief QETProject::refresh
 * Refresh everything in the project.
 * This is notably use when open a project from file.
 */
void QETProject::refresh()
{
	DialogWaiting *dlgWaiting { nullptr };
	if(DialogWaiting::hasInstance())
	{
	dlgWaiting = DialogWaiting::instance();
		dlgWaiting->setModal(true);
		dlgWaiting->show();
	}

		//A folio not built yet is refreshed when it is (folioLoaded())
	for(const auto &diagram : folios())
	{
		if (!diagram->isLoaded()) {
			continue;
		}
		if(dlgWaiting)
		{
			dlgWaiting->setProgressBar(dlgWaiting->progressBarValue()+1);
			dlgWaiting->setDetail(diagram->title());
		}
		diagram->refreshContents();
	}
}

/**
	Cette methode peut etre utilisee pour tester la bonne ouverture d'un projet
	@return l'etat du projet
	@see ProjectState
*/
QETProject::ProjectState QETProject::state() const
{
	return(m_state);
}

/**
	@brief QETProject::openError
	@return why the file could not be read, when state() is
	XmlParsingFailed: "picture ... is missing", say; empty otherwise
*/
QString QETProject::openError() const
{
	return m_open_error;
}

/**
	@brief QETProject::qetdbRepair
	@return what opening a .qetdb found wrong with it and repaired, or why
	it was refused (QETDB-S4C-PLAN.md P5); empty for other files
*/
QetDbFile::Repair QETProject::qetdbRepair() const
{
	return m_qetdb_repair;
}

/**
	@return la liste des schemas de ce projet
*/
QList<Diagram *> QETProject::diagrams() const
{
		//Every caller of diagrams() expects every folio built: those that
		//do not are moved to folios() one by one
	loadFolios();
	return(m_diagrams_list);
}

/**
	@brief QETProject::folios
	@return the folios of this project, whether their items are built yet
	or not (a project opened with lazy folios); see Diagram::isLoaded()
*/
QList<Diagram *> QETProject::folios() const
{
	return(m_diagrams_list);
}

/**
	@brief QETProject::cableLabelFolios
	@return the folios CableManager::refreshLabels() works on, built: every
	folio when the project has cables (a core is followed through folio
	reports to any folio); without cables, the folios built and those not
	built yet holding a wire that still refers to a cable -- the only
	wires the pass changes then, taking the reference away, read from the
	folios' XML.
*/
QList<Diagram *> QETProject::cableLabelFolios()
{
	if (!cables().isEmpty()) {
		return diagrams();
	}
	QList<Diagram *> referring;
		//Opened from a .qetdb's tables: its wires' rows say it, without
		//writing out every folio's items (S4x X3)
	if (m_data_base.adopted()) {
		const QSet<QUuid> with_cables = m_data_base.foliosWithCableWires();
		for (Diagram *d : std::as_const(m_diagrams_list))
			if (!d->isLoaded() && with_cables.contains(d->uuid())) referring << d;
		buildFolios(referring);
		return builtFolios();
	}
	for (Diagram *d : std::as_const(m_diagrams_list)) {
		if (d->isLoaded()) continue;
		for (const QDomElement &wire : QET::findInDomElement(d->deferredXml(), QStringLiteral("conductors"),
															 QStringLiteral("conductor")))
			if (!QUuid(wire.attribute(QStringLiteral("cable_uuid"))).isNull()) {
				referring << d;
				break;
			}
	}
	buildFolios(referring);
	return builtFolios();
}

/**
	@brief QETProject::builtFolios
	@return the folios of this project whose items are built: all of them,
	but for a project opened with lazy folios
*/
QList<Diagram *> QETProject::builtFolios() const
{
	QList<Diagram *> built;
	for (Diagram *d : m_diagrams_list)
		if (d->isLoaded()) built << d;
	return built;
}

/**
	@brief QETProject::unloadedFolioCount
	@return how many folios of this project wait to be built
*/
int QETProject::unloadedFolioCount() const
{
	int n = 0;
	for (const Diagram *d : m_diagrams_list)
		if (!d->isLoaded()) ++n;
	return n;
}

/**
	@brief QETProject::foliosWithWiresNotReconnected
	@return the folios that left out a wire of the file, an end of it not
	being found (Diagram::wiresNotReconnected()). A folio not built yet is
	built only when the database, filled from the document, says it has
	such a wire: the others are not built to find out.
*/
QList<Diagram *> QETProject::foliosWithWiresNotReconnected()
{
	const QSet<QUuid> unjoined = m_data_base.foliosWithUnjoinedWires();
	QList<Diagram *> found;
	for (Diagram *diagram : std::as_const(m_diagrams_list))
	{
		if (!diagram->isLoaded()) {
			if (!unjoined.contains(diagram->uuid())) {
				continue;
			}
			diagram->ensureLoaded();
		}
		if (!diagram->wiresNotReconnected().isEmpty()) {
			found << diagram;
		}
	}
	return found;
}

/**
	@brief QETProject::loadFolios
	Build every folio of this project still waiting to be built.
	QET_LAZY_FOLIOS_TRACE=1 says when it happens, to find the callers that
	still need every folio.
*/
void QETProject::loadFolios() const
{
	const int waiting = unloadedFolioCount();
	if (!waiting) {
		return;
	}
	if (qEnvironmentVariableIntValue("QET_LAZY_FOLIOS_TRACE") == 1) {
		qWarning().noquote() << "lazy folios:" << waiting << "folios built for a caller of diagrams()";
	}
	buildFolios(m_diagrams_list);
}

/**
	@brief QETProject::setFolioBuildObserver
	@p observer is called after each folio built by buildFolios(), with the
	number of folios built so far and the number to build : a long build
	can show its progress, and keep the window system answered by running
	the event loop (without the user input) in @p observer. The autosave
	waits meanwhile. An empty function removes the observer.
*/
void QETProject::setFolioBuildObserver(std::function<void (int, int)> observer) {
	m_folio_build_observer = std::move(observer);
}

/**
	@brief QETProject::buildFolios
	Build those of @p folios still waiting, as opening builds them: all
	first, then what opening does after building (the cross-references of
	each look for symbols on the others), with the project in the state
	opening has, which keeps the texts where the file put them (a text
	aligned right is not moved when its content is set).
*/
void QETProject::buildFolios(const QList<Diagram *> &folios) const
{
	auto *self = const_cast<QETProject *>(this);
	const ProjectState state = m_state;
	self->m_state = ProjectParsingRunning;
		//Batch the database's signals as a paste does
		//(DiagramEventAddPaste): every symbol and wire built would emit
		//dataBaseUpdated(), and every table already built would measure all
		//its rows again each time -- minutes for a save building 40 folios
		//with 10 parts-list folios built. The rows are still written as each
		//item is built: only the signal waits, and is sent once at the end
		//(updateDB() would fill the whole database again, every time).
	const bool signals_were_blocked = self->m_data_base.signalsBlocked();
	self->m_data_base.blockSignals(true);
	QList<Diagram *> built;
	int waiting_ = 0;
	if (m_folio_build_observer) {
		for (Diagram *d : folios)
			if (!d->isLoaded()) ++waiting_;
	}
	for (Diagram *d : folios)
	{
		if (d->buildDeferred())
		{
			built << d;
				//Someone shows the progress (a long build, opening the
				//terminal block manager...)
			if (m_folio_build_observer) {
				m_folio_build_observer(built.size(), waiting_);
			}
		}
	}
	for (Diagram *d : std::as_const(built))
		self->folioLoaded(d);
	self->m_data_base.blockSignals(signals_were_blocked);
	if (!signals_were_blocked && !built.isEmpty()) {
		emit self->m_data_base.dataBaseUpdated();
	}
		//A linked folio report's texts show a wire's properties: the
		//report's own wire, else its partner's. A report built alone
		//first, as a partner (buildPartnerSymbols()), linked before it had
		//wires, and a report elsewhere may watch that partner: both look
		//again now, as opening has them do once every wire exists (an
		//unlinked report keeps its texts, as opening leaves them)
	for (Diagram *d : std::as_const(built))
		for (Element *elmt : d->elements())
			if ((elmt->linkType() & Element::AllReport) && !elmt->linkedElements().isEmpty())
			{
				emit elmt->linkedElementChanged();
				for (Element *partner : elmt->linkedElements())
					if (!built.contains(partner->diagram()))
						emit partner->linkedElementChanged();
			}
		//Likewise a table whose previous table was on a folio not built
	for (Diagram *d : builtFolios())
		for (QGraphicsItem *item : d->items())
			if (item->type() == QetGraphicsTableItem::Type)
				if (auto table = static_cast<QetGraphicsTableItem *>(item);
						table->hasPendingLink())
					table->initLink();
		//The tables just built were filled with nothing, as opening builds
		//them before the database is filled (ProjectDBModel::fillValue()):
		//fill them now, as opening does then
	QSet<ProjectDBModel *> models;
	for (Diagram *d : std::as_const(built))
		for (QGraphicsItem *item : d->items())
			if (item->type() == QetGraphicsTableItem::Type)
				if (auto model = qobject_cast<ProjectDBModel *>(
						static_cast<QetGraphicsTableItem *>(item)->model()))
					models.insert(model);
	for (ProjectDBModel *model : std::as_const(models))
		model->folioBuilt();
	self->m_state = state;
}

/**
	@brief QETProject::buildFoliosHolding
	Build the folios not built yet (lazy folios) holding a symbol of
	one of the kinds @p kinds -- if @p free_only, one which may be linked
	to nothing once built: none of the partners it was saved linked to is
	in the project. What a search for such symbols must build to find
	every one (ElementProvider), and no more.
*/
void QETProject::buildFoliosHolding(ElementData::Types kinds, bool free_only)
{
	QSet<QUuid> holding;
	for (const projectDataBase::FolioSymbol &symbol : unbuiltSymbols(kinds, free_only))
		holding.insert(symbol.folio);
	QList<Diagram *> to_build;
	for (Diagram *d : std::as_const(m_diagrams_list))
		if (!d->isLoaded() && holding.contains(d->uuid()))
			to_build << d;
	if (to_build.isEmpty()) {
		return;
	}
	if (qEnvironmentVariableIntValue("QET_LAZY_FOLIOS_TRACE") == 1) {
		qWarning().noquote() << "lazy folios:" << to_build.size()
							 << "folios built for a search of"
							 << (free_only ? "free" : "") << "symbols of kinds" << int(kinds);
	}
	buildFolios(to_build);
}

/**
	@brief QETProject::unbuiltSymbols
	The symbols on folios not built yet (lazy folios) of one of the kinds
	@p kinds -- if @p free_only, those which may be linked to nothing once
	built: none of the partners they were saved linked to is in the
	project. Read from the project database: nothing is built. The rows a
	list of symbols to link shows for those folios (see
	projectDataBase::linkRows()), and what buildFoliosHolding() builds.
*/
QList<projectDataBase::FolioSymbol> QETProject::unbuiltSymbols(ElementData::Types kinds,
															   bool free_only) const
{
	QList<projectDataBase::FolioSymbol> found;
	if (!unloadedFolioCount()) {
		return found;
	}
	QSet<QUuid> unbuilt;
	QSet<QUuid> placed;
	for (Diagram *d : std::as_const(m_diagrams_list)) {
		if (!d->isLoaded()) {
			unbuilt.insert(d->uuid());
		} else if (free_only) {
			for (Element *element : d->elements())
				placed.insert(element->uuid());
		}
	}
		//A symbol the database has no row for is one building leaves out
	const QHash<QUuid, QString> types = m_data_base.elementTypesOnFolios(unbuilt);
	if (free_only) {
		for (auto it = types.cbegin() ; it != types.cend() ; ++it)
			placed.insert(it.key());
	}
		//The symbols and their links as the database has them
	for (Diagram *d : std::as_const(m_diagrams_list))
	{
		if (d->isLoaded()) {
			continue;
		}
		for (const projectDataBase::FolioSymbol &symbol : m_data_base.symbolsOnFolios({d->uuid()}))
		{
			if (!(kinds & ElementData::typeFromString(symbol.kind))) {
				continue;
			}
			bool linked = false;
			if (free_only) {
				for (const QUuid &link : m_data_base.linkedSymbols(symbol.uuid)) {
					if (placed.contains(link)) {
						linked = true;
						break;
					}
				}
			}
			if (!linked) {
				found << symbol;
			}
		}
	}
	return found;
}

/**
	@brief QETProject::buildSymbol
	@return the symbol @p symbol, its folio built first if it is not yet
	(lazy folios): what a list showing a symbol of a folio not built
	needs once that symbol is chosen. nullptr if the project has none.
*/
Element *QETProject::buildSymbol(const QUuid &symbol)
{
	buildFoliosHoldingSymbols({symbol});
		//Only the folio the database places it on: a large project has
		//many folios built by then
	const QSet<QUuid> folio = m_data_base.folioUuidsOfElements({symbol});
	for (Diagram *d : std::as_const(m_diagrams_list)) {
		if (!d->isLoaded() || (!folio.isEmpty() && !folio.contains(d->uuid()))) {
			continue;
		}
		for (Element *element : d->elements())
			if (element->uuid() == symbol)
				return element;
	}
	return nullptr;
}

/**
	@brief QETProject::buildFoliosHoldingSymbols
	Build the folios not built yet (lazy folios) holding one of the
	symbols @p symbols, found in the project database once it holds the
	folios not built, else in the XML kept for them: what needs those
	symbols while the project is being read, before the database knows
	where they are (a terminal strip's terminals)
*/
void QETProject::buildFoliosHoldingSymbols(const QSet<QUuid> &symbols)
{
	if (symbols.isEmpty() || !unloadedFolioCount()) {
		return;
	}
	QList<Diagram *> to_build;
		//Filled from the document, the database knows where every symbol is
	if (m_data_base.rowsFromDocument()) {
		const QSet<QUuid> folios = m_data_base.folioUuidsOfElements(symbols);
		for (Diagram *d : std::as_const(m_diagrams_list))
			if (!d->isLoaded() && folios.contains(d->uuid()))
				to_build << d;
		buildFolios(to_build);
		return;
	}
	for (Diagram *d : std::as_const(m_diagrams_list))
	{
		if (d->isLoaded()) {
			continue;
		}
		for (const QDomElement &element_xml :
			 QET::findInDomElement(d->deferredXml(),
								   QStringLiteral("elements"),
								   QStringLiteral("element"))) {
			if (symbols.contains(QUuid(element_xml.attribute(QStringLiteral("uuid"))))) {
				to_build << d;
				break;
			}
		}
	}
	if (to_build.isEmpty()) {
		return;
	}
	if (qEnvironmentVariableIntValue("QET_LAZY_FOLIOS_TRACE") == 1) {
		qWarning().noquote() << "lazy folios:" << to_build.size()
							 << "folios built for the symbols asked for by uuid";
	}
	buildFolios(to_build);
}

/**
	@brief QETProject::buildFoliosCopiedIn
	Build the folios not built yet (lazy folios) holding an original of
	something in @p fragment, a copy as Diagram::toXml() writes it. To be
	called before Diagram::fromXml() reads it: until the paste is done the
	copies have the uuids of the originals, and the rows the project database
	keeps under a uuid are left to the original only if it is built, and
	written. Renaming or removing the copy would take them, and the next
	.qetdb would be saved without the original, or with it above the others.
*/
void QETProject::buildFoliosCopiedIn(const QDomElement &fragment)
{
	if (unloadedFolioCount()) {
		QSet<QUuid> copied;
		for (QDomElement list = fragment.firstChildElement() ; !list.isNull() ;
			 list = list.nextSiblingElement())
			for (QDomElement item = list.firstChildElement() ; !item.isNull() ;
				 item = item.nextSiblingElement()) {
				const QUuid uuid(item.attribute(QStringLiteral("uuid")));
				if (!uuid.isNull()) copied.insert(uuid);
			}
		const QSet<QUuid> folios = m_data_base.folioUuidsOfItems(copied);
		QList<Diagram *> to_build;
		for (Diagram *d : std::as_const(m_diagrams_list))
			if (!d->isLoaded() && folios.contains(d->uuid()))
				to_build << d;
		if (!to_build.isEmpty())
			buildFolios(to_build);
	}
		//The rows of the drawn items of a folio built, now or before, may
		//still be queued: written now, they belong to the originals, not to
		//whichever is written first
	m_data_base.flushDrawingItems();
}

/**
	@brief QETProject::symbolsOnUnbuiltFolios
	@return the uuids of the symbols on the folios not built yet
	(lazy folios) that building them places
*/
QSet<QUuid> QETProject::symbolsOnUnbuiltFolios() const
{
	QSet<QUuid> unbuilt;
	for (Diagram *d : m_diagrams_list)
		if (!d->isLoaded()) unbuilt.insert(d->uuid());
	QSet<QUuid> symbols;
	if (unbuilt.isEmpty()) {
		return symbols;
	}
	const QHash<QUuid, QString> types = m_data_base.elementTypesOnFolios(unbuilt);
	for (auto it = types.cbegin() ; it != types.cend() ; ++it)
		symbols.insert(it.key());
	return symbols;
}

/**
	@brief QETProject::tableChainFolios
	@return the folios holding a table chained to one on @p folio, before
	or after it, read from the folios built and the XML kept for the
	others: a chain shares its model and its columns' widths
*/
QSet<Diagram *> QETProject::tableChainFolios(Diagram *folio) const
{
	QHash<QUuid, Diagram *> folio_of;
	QHash<QUuid, QUuid> previous_of;
	for (Diagram *d : m_diagrams_list)
	{
		if (d->isLoaded()) {
			for (QGraphicsItem *item : d->items()) {
				if (item->type() == QetGraphicsTableItem::Type) {
					auto table = static_cast<QetGraphicsTableItem *>(item);
					folio_of.insert(table->uuid(), d);
					previous_of.insert(table->uuid(), table->previousTableUuid());
				}
			}
			continue;
		}
		const QDomNodeList tables = d->deferredXml().elementsByTagName(
					QetGraphicsTableItem::xmlTagName());
		for (int i = 0 ; i < tables.size() ; ++i) {
			const QDomElement table = tables.at(i).toElement();
			const QUuid uuid(table.attribute(QStringLiteral("uuid")));
			folio_of.insert(uuid, d);
			const QDomElement previous = table.firstChildElement(QStringLiteral("previous_table"));
			previous_of.insert(uuid, QUuid(previous.attribute(QStringLiteral("uuid"))));
		}
	}
		//Every table's chain head, then the folios of the heads @p folio has
	auto head = [&previous_of](QUuid uuid) {
		QSet<QUuid> seen;
		while (!previous_of.value(uuid).isNull() && !seen.contains(uuid)) {
			seen.insert(uuid);
			uuid = previous_of.value(uuid);
		}
		return uuid;
	};
	QSet<QUuid> heads;
	for (auto it = folio_of.cbegin() ; it != folio_of.cend() ; ++it)
		if (it.value() == folio)
			heads.insert(head(it.key()));
	QSet<Diagram *> folios;
	if (heads.isEmpty()) {
		return folios;
	}
	for (auto it = folio_of.cbegin() ; it != folio_of.cend() ; ++it)
		if (heads.contains(head(it.key())))
			folios.insert(it.value());
	return folios;
}

/**
	@brief QETProject::buildFolioToShow
	Build @p folio to show it, and the folios holding the partners its
	symbols were saved linked to: a cross-reference or a folio report
	draws what it knows of its partner, which must be built for that.
	Their own partners on folios further away wait until those are built.
*/
void QETProject::buildFolioToShow(Diagram *folio)
{
		//A folio built earlier as another's partner may still have partners
		//of its own waiting: it is looked at again
	if (!folio || !unloadedFolioCount()) {
		return;
	}
		//Asked again with nothing edited (a script reads a folio item by
		//item): the scan below costs a query per symbol, each time
	if (m_folios_shown.contains(folio)) {
		return;
	}
	m_folios_shown.insert(folio);
		//A table chain is built at once: its model is in its first table
	QSet<Diagram *> chained = tableChainFolios(folio);
	chained.insert(folio);
	QList<Diagram *> first;
	for (Diagram *d : std::as_const(m_diagrams_list))
		if (chained.contains(d))
			first << d;
	buildFolios(first);
		//The partners its symbols' rows name, not linked: those on a
		//folio not built are built alone below (the others are built)
	QSet<QUuid> partners;
	for (Element *elmt : folio->elements()) {
		QSet<QUuid> linked;
		for (Element *partner : elmt->linkedElements())
			linked.insert(partner->uuid());
		for (const auto &row : m_data_base.linkRowsOf(elmt->uuid()))
			if (!linked.contains(row.first))
				partners.insert(row.first);
	}
	const QSet<QUuid> folio_uuids = partners.isEmpty()
			? QSet<QUuid>()
			: m_data_base.folioUuidsOfElements(partners);
	QList<Diagram *> to_build;
	for (Diagram *d : std::as_const(m_diagrams_list))
		if (!d->isLoaded() && folio_uuids.contains(d->uuid()))
			to_build << d;
	if (to_build.isEmpty()) {
		return;
	}
	if (qEnvironmentVariableIntValue("QET_LAZY_FOLIOS_TRACE") == 1) {
		qWarning().noquote() << "lazy folios: the partners of folio" << folio->folioIndex() + 1
							 << "built alone, on" << to_build.size() << "folios";
	}
		//The partners alone, not their folios (stage D5b)
	buildPartnerSymbols(to_build, partners);
}

/**
	@brief QETProject::buildPartnerSymbols
	Build on the folios @p folios, not built, the symbols @p partners alone
	(Diagram::buildSymbols()), as opening builds them: linked to the symbols
	built already, their texts refreshed, in the state opening has.
*/
void QETProject::buildPartnerSymbols(const QList<Diagram *> &folios, const QSet<QUuid> &partners)
{
	const ProjectState state = m_state;
	m_state = ProjectParsingRunning;
	QList<Element *> built;
	for (Diagram *d : folios) {
		const QList<Element *> symbols = d->buildSymbols(partners);
		if (!symbols.isEmpty()) {
			built += symbols;
			linkElementsToElementAutoNums(d);
		}
	}
	for (Element *element : std::as_const(built)) {
		element->initLink(this);
		for (auto &text : element->dynamicTextItems())
			text->refreshLabelConnection();
	}
	m_state = state;
}

/**
	@brief QETProject::folioLoaded
	@p folio's items were just built, after the project was opened: do for
	them what opening does for every folio's.
*/
void QETProject::folioLoaded(Diagram *folio)
{
	linkElementsToElementAutoNums(folio);
	folio->refreshContents();
}

/**
	@param diagram Pointer to a Diagram object
	@return the folio number of the given diagram object within the project,
	or -1 if it is not part of this project.
	Note: this returns 0 for the first diagram, not 1
*/
int QETProject::folioIndex(const Diagram *diagram) const
{
	// QList::indexOf returns -1 if no item matched.
	return(m_diagrams_list.indexOf(const_cast<Diagram *>(diagram)));
}

/**
	@brief QETProject::embeddedCollection
	@return The embedded collection
*/
XmlElementCollection *QETProject::embeddedElementCollection() const
{
	return m_elements_collection;
}

/**
	@return the title block templates collection enbeedded within this project
*/
TitleBlockTemplatesProjectCollection *QETProject::embeddedTitleBlockTemplatesCollection()
{
	return(&m_titleblocks_collection);
}

/**
	@return le chemin du fichier dans lequel ce projet est enregistre
*/
QString QETProject::filePath()
{
	return(m_file_path);
}

/**
	@brief QETProject::setFilePath
	Set the filepath of this project file
	Set a file path also create a backup file according to the path.
	If a previous path was set, the previous backup file is deleted and a new one
	is created according to the path.
	@param filepath
*/
void QETProject::setFilePath(const QString &filepath)
{
	if (filepath == m_file_path) {
		return;
	}
		//Don't close/re-point the backup files while a backup is still writing one.
	m_backup_future.waitForFinished();
	const QUrl managed_file = QUrl::fromLocalFile(filepath);
	for (auto &backup_file : m_backup_files) {
		if (backup_file.isOpen()) {
			backup_file.close();
		}
		backup_file.setManagedFile(managed_file);
	}
	m_next_backup_slot = 0;
	m_file_path = filepath;

	QFileInfo fi(m_file_path);
	if (fi.isWritable()) {
		setReadOnly(false);
	}

		//The saved date, time and path of the title block are set by
		//write(), when the project is saved (stampSaved())
	emit projectFilePathChanged(this, m_file_path);
	emit projectInformationsChanged(this);
	updateDiagramsFolioData();
}

/**
	@return the folder containing the project file if it has been saved;
	otherwise, this method returns the location of the user's documents.
	en français:
	@return le dossier contenant le fichier du projet s'il a été enregistré ;
	sinon, cette méthode renvoie l'emplacement des documents de l'utilisateur.
*/
QString QETProject::currentDir() const
{
	QString current_directory;
	if (m_file_path.isEmpty()) {
		current_directory = QETApp::documentDir();
	} else {
		current_directory = QFileInfo(m_file_path).absoluteDir().absolutePath();
	}
	return(current_directory);
}

/**

	@return une chaine de caractere du type "Projet titre du projet".
	Si le projet n'a pas de titre, le nom du fichier est utilise.
	Si le projet n'est pas associe a un fichier, cette methode retourne "Projet
	sans titre".
	De plus, si le projet est en lecture seule, le tag "[lecture seule]" est
	ajoute.
*/
QString QETProject::pathNameTitle() const
{
	QString final_title;

	if (!project_title_.isEmpty()) {
		final_title = QString(
			tr(
				"Project « %1 : %2»",
				"displayed title for a ProjectView - %1 is the project title, -%2 is the project path"
			)
		).arg(project_title_, m_file_path);
	} else if (!m_file_path.isEmpty()) {
		final_title = QString(
			tr(
				"Project %1",
				"displayed title for a title-less project - %1 is the file name"
			)
		).arg(QFileInfo(m_file_path).completeBaseName());
	} else {
		final_title = QString(
			tr(
				"Untitled project",
				"displayed title for a project-less, file-less project"
			)
		);
	}

	if (isRevisionLocked() && !isFileReadOnly()) {
		final_title = tr("%1 [revision %2 closed]",
						 "displayed title for a project whose last revision is closed - "
						 "%1 is a displayable title, %2 the revision")
				.arg(final_title, m_revisions.latest().revision);
	}
	else if (isReadOnly()) {
		final_title = QString(
			tr(
				"%1 [read-only]",
				"displayed title for a read-only project - %1 is a displayable title"
			)
		).arg(final_title);
	}
	// Same condition as projectWasModified(): project-options changeg (m_modified) OR the undo stack sitting away from
	// its clean index. 
	if (m_modified || !m_undo_stack->isClean()) {
		final_title = QString(
			tr(
				"%1 [modified]",
				"displayed title for a modified project - %1 is a displayable title"
			)
		).arg(final_title);
	}

	return(final_title);
}

/**
	@return le titre du projet
*/
QString QETProject::title() const
{
	return(project_title_);
}

/**
	@return la version de QElectroTech declaree dans le fichier projet lorsque
	celui-ci a ete ouvert ; si ce projet n'a jamais ete enregistre / ouvert
	depuis un fichier, cette methode une version nulle.
*/
bool QETProject::savedByNewerVersion() const
{
	return !m_project_qet_version.isNull()
			&& QetVersion::currentVersion() < m_project_qet_version;
}

QVersionNumber QETProject::declaredQElectroTechVersion()
{
	return(m_project_qet_version);
}

/**
	@param title le nouveau titre du projet
*/
void QETProject::setTitle(const QString &title) {
	// ne fait rien si le projet est en lecture seule
	if (isReadOnly()) return;

	// ne fait rien si le titre du projet n'est pas change par l'appel de cette methode
	if (project_title_ == title) return;

	project_title_ = title;
	storeSettings();
	emit projectTitleChanged(this, project_title_);
	emit projectInformationsChanged(this);
	updateDiagramsFolioData();
}

/**
	@return les dimensions par defaut utilisees lors de la creation d'un
	nouveau schema dans ce projet.
*/
BorderProperties QETProject::defaultBorderProperties() const
{
	return(default_border_properties_);
}

/**
	Permet de specifier les dimensions par defaut utilisees lors de la creation
	d'un nouveau schema dans ce projet.
	@param border dimensions d'un schema
*/
void QETProject::setDefaultBorderProperties(const BorderProperties &border) {
	default_border_properties_ = border;
	storeSettings();
}

/**
	@return le cartouche par defaut utilise lors de la creation d'un
	nouveau schema dans ce projet.
*/
TitleBlockProperties QETProject::defaultTitleBlockProperties() const
{
	return(default_titleblock_properties_);
}

QList<GuideProperties> QETProject::defaultGuides() const {
	return m_default_guides;
}

void QETProject::setDefaultGuides(const QList<GuideProperties> &guides) {
	if (m_default_guides != guides) {
		m_default_guides = guides;
		storeSettings();
		setModified(true);

		for (Diagram *diagram : m_diagrams_list) {
			if (diagram) {
				diagram->updateProjectGuides(m_default_guides);
			}
		}
	}
}

/**
	@brief QETProject::setDefaultTitleBlockProperties
	Specify the title block to be used at the creation of a new diagram for this project
	@param titleblock
*/
void QETProject::setDefaultTitleBlockProperties(const TitleBlockProperties &titleblock) {
	default_titleblock_properties_ = titleblock;
	storeSettings();
	integrateTitleBlock(titleblock);
		//One that is in the project already is no change of it
	if (titleblock.template_name.isEmpty()
		|| titleblock.collection != QET::Embedded) {
		emit defaultTitleBlockPropertiesChanged();
	}
}

/**
	@brief QETProject::integrateTitleBlock
	Put the title block template @a titleblock uses in this project
	@param titleblock
	@return the name the template has in this project, which can be another
	one when the user keeps both; empty without a template, or when it was
	not put in the project
*/
QString QETProject::integrateTitleBlock(const TitleBlockProperties &titleblock)
{
	if (!titleblock.template_name.isEmpty())
	{
		TitleBlockTemplatesFilesCollection *collection = nullptr;
		switch (titleblock.collection)
		{
			case QET::Common :
				collection = QETApp::commonTitleBlockTemplatesCollection();
				break;
			case QET::Company :
				collection = QETApp::companyTitleBlockTemplatesCollection();
				break;
			case QET::Custom :
				collection = QETApp::customTitleBlockTemplatesCollection();
				break;
			case QET::Embedded :
				//Titleblock is already embedded to project
				return titleblock.template_name;
		}

		IntegrationMoveTitleBlockTemplatesHandler m_;
		return integrateTitleBlockTemplate(collection -> location(titleblock.template_name), &m_);
	}
	return QString();
}

/**
	@return le type de conducteur par defaut utilise lors de la creation d'un
	nouveau schema dans ce projet.
*/
ConductorProperties QETProject::defaultConductorProperties() const
{
	return(default_conductor_properties_);
}

/**
	Permet de specifier e type de conducteur par defaut utilise lors de la
	creation d'un nouveau schema dans ce projet.
*/
void QETProject::setDefaultConductorProperties(const ConductorProperties &conductor) {
	default_conductor_properties_ = conductor;
	storeSettings();
}

QString QETProject::defaultReportProperties() const
{
	return m_default_report_properties;
}

void QETProject::setDefaultReportProperties(const QString &properties)
{
	QString old = m_default_report_properties;
	m_default_report_properties = properties;
	storeSettings();

	emit reportPropertiesChanged(old, properties);
}

void QETProject::setDefaultXRefProperties(const QString& type, const XRefProperties &properties) {
	m_default_xref_properties.insert(type, properties);
	storeSettings();
	emit XRefPropertiesChanged();
}

void QETProject::setDefaultXRefProperties(QHash<QString, XRefProperties> hash)
{
	m_default_xref_properties.swap(hash);
	storeSettings();
	emit XRefPropertiesChanged();
}

/**
	@brief QETProject::conductorAutoNum
	@return All value of conductor autonum stored in project
*/
QHash <QString, NumerotationContext> QETProject::conductorAutoNum() const
{
	return m_data_base.numberingSchemes(QStringLiteral("conductor"));
}

/**
	@brief QETProject::elementAutoNum
	@return All value of element autonum stored in project
*/
QHash <QString, NumerotationContext> QETProject::elementAutoNum() const
{
	return m_data_base.numberingSchemes(QStringLiteral("element"));
}

/**
	@brief QETProject::cableAutoNum
	@return the cable numerotation stored in the project -- one entry at
	most, since cables are numbered by a single rule
*/
QHash <QString, NumerotationContext> QETProject::cableAutoNum() const
{
	return m_data_base.numberingSchemes(QStringLiteral("cable"));
}

/**
	@brief QETProject::elementAutoNumFormula
	@param key : autonum title
	@return Formula of element autonum stored in element autonum
*/
QString QETProject::elementAutoNumFormula (const QString& key) const
{
	if (m_data_base.hasNumberingScheme(QStringLiteral("element"), key)) {
		return autonum::numerotationContextToFormula(m_data_base.numberingScheme(QStringLiteral("element"), key));
	}

	return QString();
}

/**
	@brief QETProject::elementAutoNumCurrentFormula
	@return current formula being used by project
*/
QString QETProject::elementAutoNumCurrentFormula() const
{
	return elementAutoNumFormula(elementCurrentAutoNum());
}

/**
	@brief QETProject::elementCurrentAutoNum
	@return current element autonum title
*/
QString QETProject::elementCurrentAutoNum () const
{
	return m_data_base.numberingSetting(QStringLiteral("element_current"));
}

/**
	@brief QETProject::setCurrrentElementAutonum
	@param autoNum : set the current element autonum to autonum
*/
void QETProject::setCurrrentElementAutonum(QString autoNum) {
	m_data_base.setNumberingSetting(QStringLiteral("element_current"), autoNum);
}

/**
	@brief QETProject::cableAutoNumFormula
	@param key : autonum title
	@return Formula of the cable numerotation stored with key
*/
QString QETProject::cableAutoNumFormula(const QString& key) const
{
	if (m_data_base.hasNumberingScheme(QStringLiteral("cable"), key)) {
		return autonum::numerotationContextToFormula(m_data_base.numberingScheme(QStringLiteral("cable"), key));
	}

	return QString();
}

/**
	@brief QETProject::hasCableAutoNum
	@return true when a numbering rule for cables is set: a context
	stored under the name which is in use. A project which has never been
	given one answers false, and that is what makes the cable tool ask
	whether one should be defined (see QETDiagramEditor).
*/
bool QETProject::hasCableAutoNum() const
{
	const QString current = cableCurrentAutoNum();
	if (current.isEmpty()) return false;
	return !cableAutoNum(current).isEmpty();
}

/**
	@brief QETProject::cableCurrentAutoNum
	@return title of the cable numerotation in use (one rule only)
*/
QString QETProject::cableCurrentAutoNum() const
{
	return m_data_base.numberingSetting(QStringLiteral("cable_current"));
}

/**
	@brief QETProject::setCurrentCableAutoNum
	@param autoNum : the rule which from now on numbers the cables
*/
void QETProject::setCurrentCableAutoNum(QString autoNum)
{
	m_data_base.setNumberingSetting(QStringLiteral("cable_current"), autoNum);
}

/**
	@brief QETProject::cableAutoNumRuleName
	@return the name the one and only cable numbering rule is kept under
*/
QString QETProject::cableAutoNumRuleName()
{
	return QStringLiteral("Cable");
}

/**
	@brief QETProject::cableXAxisFirst
	@return true when the cables are numbered along the X axis (the
	leftmost first), false when they are numbered along the Y axis (the
	topmost first)
*/
bool QETProject::cableXAxisFirst() const
{
	return m_data_base.numberingFlag(QStringLiteral("cable_x_axis_first"), true);
}

/**
	@brief QETProject::setCableXAxisFirst
	Which axis the whole project numbers its cables along. Stored with
	the rule rather than on its own, since it only means anything while
	a rule is being applied to every cable at once.
	@param x_axis_first
*/
void QETProject::setCableXAxisFirst(bool x_axis_first)
{
	m_data_base.setNumberingFlag(QStringLiteral("cable_x_axis_first"), x_axis_first);
}

/**
	@brief QETProject::cableAskNumbering
	@return true when the cable tool may still ask this project whether
	a numbering rule should be defined. The answer to that question is
	kept with the project rather than in the program settings, so that
	one project being answered with no does not stop every other
	project from asking.
*/
bool QETProject::cableAskNumbering() const
{
	return m_data_base.numberingFlag(QStringLiteral("cable_ask_numbering"), true);
}

/**
	@brief QETProject::setCableAskNumbering
	Take the answer he gave to the numbering question down with the
	project. False means he has said no once here and is not to be
	asked again in this project; taking the rule away puts it back to
	true so the question comes again.
	@param ask
*/
void QETProject::setCableAskNumbering(bool ask)
{
	m_data_base.setNumberingFlag(QStringLiteral("cable_ask_numbering"), ask);
}

/**
	@brief QETProject::renumberElementsBySchemeTitle
	Renumber existing elements by element autonumbering scheme title.

	Elements follow a scheme by its uuid (elementInformations["formula_id"]),
	see elementsUsingElementAutoNum().

	If scheme_title is empty, all schemes are renumbered. Otherwise only that scheme is renumbered.
	The operation is undoable.
*/
void QETProject::renumberElementsBySchemeTitle(const QString &scheme_title)
{
	if (!m_undo_stack) return;

	auto *cmd = ElementAutoNumSchemeCommand::renumber(
				this, scheme_title, nullptr,
				scheme_title.isEmpty() ? tr("Renumber elements")
									   : tr("Renumber elements (%1)").arg(scheme_title));
	if (cmd) {
		m_undo_stack->push(cmd);
	}
}

/**
	@brief QETProject::conductorAutoNumFormula
	@param key : autonum title
	@return Formula of element autonum stored in conductor autonum
*/
QString QETProject::conductorAutoNumFormula (const QString& key) const
{
	if (m_data_base.hasNumberingScheme(QStringLiteral("conductor"), key))
		return autonum::numerotationContextToFormula(m_data_base.numberingScheme(QStringLiteral("conductor"), key));
	else
		return QString();
}

/**
	@brief QETProject::conductorCurrentAutoNum
	@return current conductor autonum title
*/
QString QETProject::conductorCurrentAutoNum () const
{
	return m_data_base.numberingSetting(QStringLiteral("conductor_current"));
}

/**
	@brief QETProject::setCurrentConductorAutoNum
	@param autoNum set the current conductor autonum to autonum
*/
void QETProject::setCurrentConductorAutoNum(QString autoNum) {
	m_data_base.setNumberingSetting(QStringLiteral("conductor_current"), autoNum);
}

/**
	@brief QETProject::folioAutoNum
	@return All value of folio autonum stored in project
*/
QHash <QString, NumerotationContext> QETProject::folioAutoNum() const
{
	return m_data_base.numberingSchemes(QStringLiteral("folio"));
}

/**
	@brief QETProject::addConductorAutoNum
	Add a new conductor numerotation context. If key already exist,
	replace old context with the new context
	@param key
	@param context
*/
void QETProject::addConductorAutoNum(const QString& key, const NumerotationContext& context) {
	m_data_base.setNumberingScheme(QStringLiteral("conductor"), key, context);
	emit autoNumContextUpdated();
}

/**
	@brief QETProject::addElementAutoNum
	Add a new element numerotation context. If key already exist,
	replace old context with the new context
	@param key
	@param context
*/
void QETProject::addElementAutoNum(const QString& key, const NumerotationContext& context)
{
	addElementAutoNum(key, context, QUuid());
}

/**
	@brief QETProject::addElementAutoNum
	Add or replace the element numbering scheme @p key.
	A scheme that already exists keeps its uuid unless @p id is given;
	a new one takes @p id, or a new uuid when @p id is null or already
	used by another scheme.
	@param key : title of the scheme
	@param context : its numerotation context
	@param id : its uuid, null to keep or create one
*/
void QETProject::addElementAutoNum(const QString &key,
								   const NumerotationContext &context,
								   const QUuid &id)
{
	QUuid scheme_id = id;
	if (!scheme_id.isNull()) {
		const QString owner = elementAutoNumTitle(scheme_id);
		if (!owner.isEmpty() && owner != key) {
			scheme_id = QUuid();
		}
	}
	if (scheme_id.isNull()) {
		scheme_id = elementAutoNumId(key);
	}
	if (scheme_id.isNull()) {
		scheme_id = QUuid::createUuid();
	}
	m_data_base.setNumberingScheme(QStringLiteral("element"), key, context, scheme_id);
	emit elementAutoNumAdded(key);
	emit autoNumContextUpdated();
}

/**
	@brief QETProject::elementAutoNumId
	@return the uuid of the element numbering scheme @p title, null if
	there is no such scheme
*/
QUuid QETProject::elementAutoNumId(const QString &title) const
{
	return m_data_base.numberingSchemeUuid(QStringLiteral("element"), title);
}

/**
	@brief QETProject::elementAutoNumTitle
	@return the title of the element numbering scheme with uuid @p id,
	empty if there is none
*/
QString QETProject::elementAutoNumTitle(const QUuid &id) const
{
	return m_data_base.numberingSchemeTitle(QStringLiteral("element"), id);
}

/**
	@brief QETProject::renameElementAutoNum
	Give the element numbering scheme @p old_title the title @p new_title.
	It keeps its uuid, so the elements following it are not touched;
	the folios' per-scheme maxima of folio sequential numbers and the
	project's current scheme follow the new title.
	Not undoable by itself: see ElementAutoNumSchemeCommand.
	@return false if there is no scheme @p old_title or a scheme
	@p new_title already exists
*/
bool QETProject::renameElementAutoNum(const QString &old_title, const QString &new_title)
{
	if (old_title == new_title) {
		return m_data_base.hasNumberingScheme(QStringLiteral("element"), old_title);
	}
	if (!m_data_base.hasNumberingScheme(QStringLiteral("element"), old_title)
			|| m_data_base.hasNumberingScheme(QStringLiteral("element"), new_title)
			|| new_title.isEmpty()) {
		return false;
	}

	m_data_base.renameNumberingScheme(QStringLiteral("element"), old_title, new_title);
	if (elementCurrentAutoNum() == old_title) {
		m_data_base.setNumberingSetting(QStringLiteral("element_current"), new_title);
	}

	for (Diagram *d : std::as_const(m_diagrams_list)) {
		if (!d) continue;
		for (auto *hash : {&d->m_elmt_unitfolio_max,
						   &d->m_elmt_tenfolio_max,
						   &d->m_elmt_hundredfolio_max}) {
			if (hash->contains(old_title)) {
				hash->insert(new_title, hash->take(old_title));
			}
		}
	}
	m_data_base.renameFolioCounterScheme(QStringLiteral("element"), old_title, new_title);

	emit elementAutoNumRemoved(old_title);
	emit elementAutoNumAdded(new_title);
	emit autoNumContextUpdated();
	return true;
}

/**
	@brief QETProject::normalizedAutoNumName
	@return @p name as it is stored as the title of a numbering scheme
*/
QString QETProject::normalizedAutoNumName(const QString &name)
{
	return name.simplified();
}

/**
	@brief QETProject::elementAutoNumNameClash
	Two element numbering schemes may not have the same name, compared
	without regard to case or surrounding white space, so that the name
	alone identifies a scheme for the user and for scripts.
	@param name : the name to check
	@param ignored_title : a scheme not to compare with (the one being
	renamed)
	@return the title of the existing scheme @p name clashes with, empty
	if none
*/
QString QETProject::elementAutoNumNameClash(const QString &name,
											const QString &ignored_title) const
{
	const QString wanted = normalizedAutoNumName(name);
	const QHash<QString, NumerotationContext> schemes = m_data_base.numberingSchemes(QStringLiteral("element"));
	for (auto it = schemes.constBegin(); it != schemes.constEnd(); ++it) {
		if (it.key() == ignored_title) {
			continue;
		}
		if (QString::compare(normalizedAutoNumName(it.key()), wanted,
							 Qt::CaseInsensitive) == 0) {
			return it.key();
		}
	}
	return QString();
}

/**
	@brief QETProject::elementsUsingElementAutoNum
	@return the elements whose label follows the element numbering
	scheme @p title, in no particular order
*/
QVector<Element *> QETProject::elementsUsingElementAutoNum(const QString &title) const
{
	loadFolios(); //walks the folios' symbols
	QVector<Element *> list;
	const QUuid id = elementAutoNumId(title);
	if (id.isNull()) {
		return list;
	}
	for (Diagram *d : m_diagrams_list) {
		if (!d) continue;
		const auto items = d->items();
		for (QGraphicsItem *it : items) {
			auto *el = qgraphicsitem_cast<Element *>(it);
			if (!el) continue;
			const DiagramContext &info = el->elementInformations();
			if (info.value(QETInformation::ELMT_FORMULA).toString().isEmpty()) {
				continue;
			}
			if (QUuid(info.value(QETInformation::ELMT_FORMULA_ID).toString()) == id) {
				list << el;
			}
		}
	}
	return list;
}

/**
	@brief QETProject::linkElementsToElementAutoNums
	Called once the diagrams of a file are loaded. Makes every element's
	ELMT_FORMULA_ID name an element numbering scheme of this project:
	- an id naming one of the schemes is kept;
	- an id naming none (the scheme was renamed by a version of
	QElectroTech that lost the ids, or the element was pasted from
	another project) and, in a file written before the ids existed,
	an element with no id at all, are linked to the one scheme whose
	formula is the element's formula; with no such scheme, or more than
	one, the element is left unlinked.
	The label is not touched: nothing it is built from changes.
*/
void QETProject::linkElementsToElementAutoNums()
{
	for (Diagram *d : std::as_const(m_diagrams_list)) {
		if (d) linkElementsToElementAutoNums(d);
	}
}

/**
	@brief QETProject::linkElementsToElementAutoNums
	linkElementsToElementAutoNums() for the elements of @p folio alone
*/
void QETProject::linkElementsToElementAutoNums(Diagram *folio)
{
	const QHash<QString, QStringList> titles_by_formula = elementAutoNumTitlesByFormula();
	QHash<QUuid, QString> title_cache;
	QHash<QString, QUuid> id_cache;
	{
		const auto items = folio->items();
		for (QGraphicsItem *it : items) {
			auto *el = qgraphicsitem_cast<Element *>(it);
			if (!el) continue;
			if (const auto id = elementAutoNumIdToLink(el->elementInformations(),
													   titles_by_formula,
													   &title_cache, &id_cache)) {
				el->setFormulaSchemeId(*id);
			}
		}
	}
}

/**
	@brief QETProject::elementAutoNumTitlesByFormula
	@return the titles of the element numbering schemes, by their formula
*/
QHash<QString, QStringList> QETProject::elementAutoNumTitlesByFormula() const
{
	QHash<QString, QStringList> titles_by_formula;
	const QHash<QString, NumerotationContext> schemes = m_data_base.numberingSchemes(QStringLiteral("element"));
	for (auto it = schemes.constBegin(); it != schemes.constEnd(); ++it) {
		titles_by_formula[autonum::numerotationContextToFormula(it.value())] << it.key();
	}
	return titles_by_formula;
}

/**
	@brief QETProject::elementAutoNumIdToLink
	The rule of linkElementsToElementAutoNums() for one element, whose
	information is @p information.
	@return the scheme id the element must be given, or nothing when the
	one it has is kept
*/
std::optional<QUuid> QETProject::elementAutoNumIdToLink(
		const DiagramContext &information,
		const QHash<QString, QStringList> &titles_by_formula,
		QHash<QUuid, QString> *title_cache,
		QHash<QString, QUuid> *id_cache) const
{
	const QString formula = information.value(QETInformation::ELMT_FORMULA).toString();
	const bool has_id = information.contains(QETInformation::ELMT_FORMULA_ID);
	const QUuid id(information.value(QETInformation::ELMT_FORMULA_ID).toString());

	if (formula.isEmpty()) {
		if (has_id) return QUuid();
		return std::nullopt;
	}
		//Every symbol following the same scheme repeats the same id/title
		//lookup; a project database query per symbol is the ASan-visible
		//cost (F134-adjacent, 2b-3), so a caller walking many symbols may
		//pass caches that live only for that one walk -- never persisted.
	QString title;
	if (title_cache && title_cache->contains(id)) {
		title = title_cache->value(id);
	} else {
		title = elementAutoNumTitle(id);
		if (title_cache) title_cache->insert(id, title);
	}
	if (!title.isEmpty()) {
		return std::nullopt;
	}
	if (!has_id && !m_legacy_element_autonums) {
		return std::nullopt; //A formula typed by hand
	}
	const QStringList matches = titles_by_formula.value(formula);
	if (matches.size() != 1) {
		return QUuid();
	}
	const QString &match = matches.first();
	if (id_cache) {
		auto it = id_cache->find(match);
		if (it == id_cache->end()) {
			it = id_cache->insert(match, elementAutoNumId(match));
		}
		return it.value();
	}
	return elementAutoNumId(match);
}

/**
	@brief QETProject::symbolNumbering
	@return the numbering of every symbol placed on the folios, read from
	the symbol on a folio built and, on a folio not built yet
	(lazy folios), from what building it would give: its information
	in the project database's store, the scheme it would be linked to,
	its sequential numbers and its kind as the database has them.
*/
QList<QETProject::SymbolNumbering> QETProject::symbolNumbering() const
{
	QList<SymbolNumbering> list;
	QSet<QUuid> unbuilt;
	for (Diagram *d : m_diagrams_list)
	{
		if (!d->isLoaded()) {
			unbuilt.insert(d->uuid());
			continue;
		}
		for (QGraphicsItem *item : d->items()) {
			auto *el = qgraphicsitem_cast<Element *>(item);
			if (!el) continue;
			const DiagramContext &info = el->elementInformations();
			SymbolNumbering symbol;
			symbol.element = el;
			symbol.label = info.value(QETInformation::ELMT_LABEL).toString();
			symbol.formula = info.value(QETInformation::ELMT_FORMULA).toString();
			symbol.scheme = QUuid(info.value(QETInformation::ELMT_FORMULA_ID).toString());
			symbol.sequence = el->sequenceStruct();
			symbol.numbered = el->takesSchemeNumber();
			symbol.waits = DeviceById::holdsKeptId(el);
			list << symbol;
		}
	}
	if (unbuilt.isEmpty()) {
		return list;
	}

		//The symbols of the folios not built, from the database. A symbol
		//it has no row for is one building leaves out (its definition is
		//missing)
	QList<QUuid> unbuilt_in_order;
	for (Diagram *d : m_diagrams_list)
		if (!d->isLoaded()) unbuilt_in_order << d->uuid();
	const QHash<QString, QStringList> titles_by_formula = elementAutoNumTitlesByFormula();
		//Every symbol on an unbuilt folio following the same scheme repeats
		//the same title/id lookup; cache both directions for this one walk
		//(never persisted -- a scheme rename between calls must see it).
	QHash<QUuid, QString> title_cache;
	QHash<QString, QUuid> id_cache;
	const QSet<QUuid> waiting = DeviceById::waitingContacts(this);
	for (const projectDataBase::FolioSymbol &row : m_data_base.symbolsOnFolios(unbuilt_in_order))
	{
		const DiagramContext info = m_data_base.elementInformation(row.uuid);
		SymbolNumbering symbol;
		symbol.label = info.value(QETInformation::ELMT_LABEL).toString();
		symbol.formula = info.value(QETInformation::ELMT_FORMULA).toString();
		const auto linked = elementAutoNumIdToLink(info, titles_by_formula, &title_cache, &id_cache);
		symbol.scheme = linked ? *linked
							   : QUuid(info.value(QETInformation::ELMT_FORMULA_ID).toString());
		symbol.sequence = row.sequence;
		const ElementData::Type kind = ElementData::typeFromString(row.kind);
		symbol.numbered = ElementData::takesSchemeNumber(kind);
		symbol.waits = waiting.contains(row.uuid);
		list << symbol;
	}
	return list;
}

/**
	@brief QETProject::addFolioAutoNum
	Add a new folio numerotation context. If key already exist,
	replace old context with the new context
	@param key
	@param context
*/
void QETProject::addFolioAutoNum(const QString& key, const NumerotationContext& context) {
	m_data_base.setNumberingScheme(QStringLiteral("folio"), key, context);
	emit autoNumContextUpdated();
}

/**
	@brief QETProject::addCableAutoNum
	Store the cable numbering rule. There is room for exactly one: saving
	it under a name drops every other entry, so a project can never end up
	with a list of cable rules to choose from.
	@param key
	@param context
*/
void QETProject::addCableAutoNum(const QString& key, const NumerotationContext& context)
{
	if (!key.isEmpty()) {
		const QStringList others = cableAutoNum().keys();
		for (const QString &other : others) {
			if (other != key) m_data_base.removeNumberingScheme(QStringLiteral("cable"), other);
		}
	}
	m_data_base.setNumberingScheme(QStringLiteral("cable"), key, context);
		//The rule in use must always be one which exists: after a save
		//under another name the old entry is gone, so follow the new one.
	const QString current = cableCurrentAutoNum();
	if (!key.isEmpty() && (current.isEmpty()
						   || !m_data_base.hasNumberingScheme(QStringLiteral("cable"), current))) {
		m_data_base.setNumberingSetting(QStringLiteral("cable_current"), key);
	}
	emit autoNumContextUpdated();
}

/**
	@brief QETProject::removeConductorAutoNum
	Remove Conductor Numerotation Context stored with key
	@param key
*/
void QETProject::removeConductorAutoNum(const QString& key) {
	m_data_base.removeNumberingScheme(QStringLiteral("conductor"), key);
	forgetFolioCounters(key, autonum::FolioCounterOwner::Conductor);
}

/**
	@brief QETProject::removeElementAutonum
	Remove Element Numerotation Context stored with key
	@param key
*/
void QETProject::removeElementAutoNum(const QString& key)
{
	m_data_base.removeNumberingScheme(QStringLiteral("element"), key);
	forgetFolioCounters(key, autonum::FolioCounterOwner::Element);
	emit elementAutoNumRemoved(key);
}

/**
	@brief QETProject::forgetFolioCounters
	The counters the folios keep of @p owner's numbering @p key go, or a
	numbering made later under the same name would go on from them. A folio
	deleted before keeps its own: undoing its deletion comes after undoing
	this one.
*/
void QETProject::forgetFolioCounters(const QString &key,
				     autonum::FolioCounterOwner owner)
{
	for (Diagram *d : std::as_const(m_diagrams_list)) {
		if (!d) continue;
		autonum::FolioCounterState none;
		none.diagram = d;
		none.key = key;
		none.owner = owner;
		autonum::restoreFolioCounters(none);
	}
}

/**
	@brief QETProject::removeFolioAutonum
	Remove Folio Numerotation Context stored with key
	@param key
*/
void QETProject::removeFolioAutoNum(const QString& key) {
	m_data_base.removeNumberingScheme(QStringLiteral("folio"), key);
}

/**
	@brief QETProject::removeCableAutoNum
	Forget the cable numbering rule stored with key
	@param key
*/
void QETProject::removeCableAutoNum(const QString& key)
{
	m_data_base.removeNumberingScheme(QStringLiteral("cable"), key);
	if (cableCurrentAutoNum() == key) {
		const QStringList left = cableAutoNum().keys();
		m_data_base.setNumberingSetting(QStringLiteral("cable_current"),
										left.isEmpty() ? QString() : left.first());
	}
	emit autoNumContextUpdated();
}

/**
	@brief QETProject::conductorAutoNum
	Return conductor numerotation context stored with key.
	If key is not found, return an empty numerotation context
	@param key
*/
NumerotationContext QETProject::conductorAutoNum (const QString &key) const
{
	return m_data_base.numberingScheme(QStringLiteral("conductor"), key);
}

/**
	@brief QETProject::elementAutoNum
	Return element numerotation context stored with key.
	If key is not found, return an empty numerotation context
	@param key
*/
NumerotationContext QETProject::elementAutoNum (const QString &key) {
	return m_data_base.numberingScheme(QStringLiteral("element"), key);
}

/**
	@brief QETProject::folioAutoNum
	Return folio numerotation context stored with key.
	If key is not found, return an empty numerotation context
	@param key
*/
NumerotationContext QETProject::folioAutoNum (const QString &key) const
{
	return m_data_base.numberingScheme(QStringLiteral("folio"), key);
}

/**
	@brief QETProject::cableAutoNum
	Return the cable numerotation context stored with key.
	If key is not found, return an empty numerotation context
	@param key
*/
NumerotationContext QETProject::cableAutoNum(const QString &key) const
{
	return m_data_base.numberingScheme(QStringLiteral("cable"), key);
}

/**
	@brief QETProject::freezeExistentConductorLabel
	Freeze Existent Conductors in the selected folios
	@param freeze
	@param from - first folio index to apply freeze
	@param to - last folio index to apply freeze
*/
void QETProject::freezeExistentConductorLabel(bool freeze, int from, int to) {
	loadFolios(); //walks the folios' wires
	for (int i = from; i <= to; i++) {
		m_diagrams_list.at(i)->freezeConductors(freeze);
	}
}

/**
	@brief QETProject::freezeNewConductorLabel
	Freeze New Conductors in the selected folios
	@param freeze
	@param from - first folio index to apply freeze
	@param to - last folio index to apply freeze
*/
void QETProject::freezeNewConductorLabel(bool freeze, int from, int to) {
	for (int i = from; i <= to; i++) {
		m_diagrams_list.at(i)->setFreezeNewConductors(freeze);
	}
}

/**
	@brief QETProject::isFreezeNewConductors
	@return freeze new conductors Project Wide status
*/
bool QETProject::isFreezeNewConductors()
{
	return m_data_base.numberingFlag(QStringLiteral("freeze_new_conductors"), false);
}

/**
	@brief QETProject::setfreezeNewConductors
	Set Project Wide freeze new conductors
*/
void QETProject::setFreezeNewConductors(bool set) {
	m_data_base.setNumberingFlag(QStringLiteral("freeze_new_conductors"), set);
}

/**
	@brief QETProject::freezeExistentElementLabel
	Freeze Existent Elements in the selected folios
	@param freeze
	@param from - first folio index to apply freeze
	@param to - last folio index to apply freeze
*/
void QETProject::freezeExistentElementLabel(bool freeze, int from, int to) {
	loadFolios(); //walks the folios' symbols
	for (int i = from; i <= to; i++) {
		m_diagrams_list.at(i)->freezeElements(freeze);
	}
}

/**
	@brief QETProject::freezeNewElementLabel
	Freeze New Elements in the selected folios
	@param freeze
	@param from - first folio index to apply freeze
	@param to - last folio index to apply freeze
*/
void QETProject::freezeNewElementLabel(bool freeze, int from, int to) {
	for (int i = from; i <= to; i++) {
		m_diagrams_list.at(i)->setFreezeNewElements(freeze);
	}
}

/**
	@brief QETProject::freezeNewElements
	@return freeze new elements Project Wide status
*/
bool QETProject::isFreezeNewElements()
{
	return m_data_base.numberingFlag(QStringLiteral("freeze_new_elements"), false);
}

/**
	@brief QETProject::setfreezeNewElements
	Set Project Wide freeze new elements
*/
void QETProject::setFreezeNewElements(bool set) {
	m_data_base.setNumberingFlag(QStringLiteral("freeze_new_elements"), set);
}

/**
	@brief QETProject::autoConductor
	@return true if use of auto conductor is authorized.
	See also Q_PROPERTY autoConductor
*/
bool QETProject::autoConductor() const
{
	return m_auto_conductor;
}

/**
	@brief QETProject::setAutoConductor
	@param ac
	Enable the use of auto conductor if true
	See also Q_PROPERTY autoConductor
*/
void QETProject::setAutoConductor(bool ac)
{
	if (ac == m_auto_conductor) {
		return;
	}
	m_auto_conductor = ac;
		//Kept with the project, so that it is not back on at next opening
	storeSettings();
}

/**
	@brief QETProject::wireHops
	@return which wire of a crossing draws a hop (issue #436),
	WireHops::Mode::None when crossings are drawn as plain lines.
*/
WireHops::Mode QETProject::wireHops() const {
	return m_wire_hops;
}

/**
	@brief QETProject::setWireHops
	Set which wire of a crossing draws a hop, and redraw every folio.
	@param mode
*/
void QETProject::setWireHops(WireHops::Mode mode)
{
	if (mode == m_wire_hops) {
		return;
	}
	m_wire_hops = mode;
	storeSettings();
		//A folio not built yet reads the mode when its wires are drawn
	for (Diagram *diagram : folios()) {
		diagram->update();
	}
}

/**
	@brief QETProject::uprightSymbolTexts
	@return true if the texts drawn in a symbol stay horizontal, and read
	normally, when the symbol is turned or mirrored on a folio, instead of
	turning with it. A mirrored symbol always keeps its texts readable.
*/
bool QETProject::uprightSymbolTexts() const {
	return m_upright_symbol_texts;
}

/**
	@brief QETProject::setUprightSymbolTexts
	Set whether the texts drawn in a turned symbol stay horizontal, and
	redraw every symbol of the project.
	@param upright
*/
void QETProject::setUprightSymbolTexts(bool upright)
{
	if (upright == m_upright_symbol_texts) {
		return;
	}
	m_upright_symbol_texts = upright;
	storeSettings();
		//A folio not built yet reads the setting when its symbols are drawn
	for (Diagram *diagram : folios()) {
		for (QGraphicsItem *item : diagram->items()) {
			if (Element *element = qgraphicsitem_cast<Element *>(item)) {
				element->updateSymbolPictures();
			}
		}
	}
}

/**
	@brief QETProject::designationLeftOrAbove
	@return true if the designation of a symbol placed goes to its left on
	a vertical line, and above it on a horizontal one (IEC 61082-1,
	7.1.6.1; DesignationSide::moveToSide()). Off unless the project says
	otherwise: a symbol placed keeps its designation where the symbol
	file puts it, as it always did.
*/
bool QETProject::designationLeftOrAbove() const
{
	return m_designation_left_or_above;
}

/**
	@brief QETProject::setDesignationLeftOrAbove
	Set whether the designation of a symbol placed from now on goes to its
	left or above it. Symbols already placed do not move.
	@param on
*/
void QETProject::setDesignationLeftOrAbove(bool on)
{
	if (on == m_designation_left_or_above) {
		return;
	}
	m_designation_left_or_above = on;
	storeSettings();
	setModified(true);
}

/**
	@brief QETProject::contactsIecWay
	@return true if Space turns a contact being placed, or one selected
	on its own, the IEC way (IEC 61082-1, 7.4.4.4;
	ContactDirection::nextIecRotation()): from
	operating left to right on a vertical line to operating upwards on a
	horizontal one, and back. Off unless the project says otherwise:
	Space turns a contact a quarter clockwise, as it always did.
*/
bool QETProject::contactsIecWay() const
{
	return m_contacts_iec_way;
}

/**
	@brief QETProject::setContactsIecWay
	@param on
*/
void QETProject::setContactsIecWay(bool on)
{
	if (on == m_contacts_iec_way) {
		return;
	}
	m_contacts_iec_way = on;
	storeSettings();
	setModified(true);
}

/**
	@brief QETProject::plantAndLocationInherited
	@return true if %{plant} and %{location} give the plant and location a
	symbol takes: its own, else those of the structure boxes around it,
	else its folio's (StructureBoxItem::placeOf()), as %{structure_id_full}
	does. Off unless the project says otherwise: they then give the
	symbol's own only, so the texts of a project saved without it do not
	change.
*/
bool QETProject::plantAndLocationInherited() const {
	return m_plant_location_inherited;
}

/**
	@brief QETProject::setPlantAndLocationInherited
	Set whether %{plant} and %{location} give the plant and location a
	symbol takes, and work out again the texts of the built folios that use
	them. A folio not built yet reads the setting when its texts are made.
	@param inherited
*/
void QETProject::setPlantAndLocationInherited(bool inherited)
{
	if (inherited == m_plant_location_inherited) {
		return;
	}
	m_plant_location_inherited = inherited;
	storeSettings();
	for (Diagram *diagram : builtFolios()) {
		StructureBoxItem::refreshSymbolTexts(diagram);
	}
}

/**
	@brief QETProject::keepsWireShapes
	@return true if a wire routed automatically is saved with the path it
	is drawn along (Conductor::toXml()), so that a later version whose
	routing differs draws it the same. Off unless the project says
	otherwise: such wires are then saved as their two ends, as before, and
	routed again by each version that opens the project.
*/
bool QETProject::keepsWireShapes() const {
	return m_keep_wire_shapes;
}

/**
	@brief QETProject::setKeepsWireShapes
	Set whether wires routed automatically are saved with their path. The
	next save writes it, or stops writing it, on every folio; nothing is
	drawn differently.
	@param keep
*/
void QETProject::setKeepsWireShapes(bool keep)
{
	if (keep == m_keep_wire_shapes) {
		return;
	}
	m_keep_wire_shapes = keep;
	storeSettings();
		//A folio not built is saved from its text as read: mark them all
		//stale, so that the next save writes every folio with or without
		//the paths. Off, every row goes and nothing needs building. On, a
		//path is known only once its folio is built, and a .qetdb is saved
		//from the rows: build every folio and store each wire's path.
	markKeptFoliosStale();
	if (keep) buildFolios(diagrams());
	else m_data_base.forgetAllConductorRouted();
	QList<Conductor *> wires;
	for (Diagram *diagram : builtFolios()) {
		wires += diagram->conductors();
	}
	m_data_base.storeWirePaths(wires);
}

/**
	@brief QETProject::wiresTurnAtTerminals
	@return true if a wire routed automatically may turn right at a
	terminal (Conductor::generateConductorPath()). Off unless the project
	says otherwise: such a wire first runs one grid step straight out of
	each terminal, as it always did.
*/
bool QETProject::wiresTurnAtTerminals() const {
	return m_wires_turn_at_terminals;
}

/**
	@brief QETProject::setWiresTurnAtTerminals
	Set whether wires routed automatically may turn right at a terminal,
	and route those of the project again. A wire reshaped by hand keeps its
	shape. A folio not built yet reads the setting when its wires are made.
	@param turn
*/
void QETProject::setWiresTurnAtTerminals(bool turn)
{
	if (turn == m_wires_turn_at_terminals) {
		return;
	}
	m_wires_turn_at_terminals = turn;
	storeSettings();
		//A project that keeps wire shapes has the path of each wire as it
		//was drawn before, on the folios not built too: build them all, so
		//that every wire is routed again and saved with its new path.
	if (m_keep_wire_shapes) {
		markKeptFoliosStale();
		buildFolios(diagrams());
	}
	for (Diagram *diagram : builtFolios()) {
		for (Conductor *conductor : diagram->conductors()) {
			conductor->routeAgain();
		}
	}
}

/**
	@brief QETProject::keepsWireRoutes
	@return true if a wire someone shaped keeps its corners when one of its
	symbols moves: only the part next to the symbol changes
	(WireRoute::followEnds()). Off unless the project says otherwise: the
	change is then shared among all the lines of the wire, as before.
*/
bool QETProject::keepsWireRoutes() const {
	return m_keep_wire_routes;
}

/**
	@brief QETProject::setKeepsWireRoutes
	Set whether wires keep their corners when a symbol moves. Nothing is
	drawn differently until one does.
	@param keep
*/
void QETProject::setKeepsWireRoutes(bool keep)
{
	if (keep == m_keep_wire_routes) {
		return;
	}
		//Each wire goes on from the way it is drawn now
	for (Diagram *diagram : builtFolios())
		for (Conductor *conductor : diagram->conductors())
			conductor->takeRoute();
	m_keep_wire_routes = keep;
	storeSettings();
}

/**
	@brief QETProject::setTextColors
	Draw the cable texts and terminal strip labels with @p colors; the
	folios built so far show them at once.
*/
void QETProject::setTextColors(const TextColors &colors)
{
	if (colors == m_text_colors)
		return;
	m_text_colors = colors;
	storeSettings();
	for (Diagram *diagram : builtFolios()) {
		TerminalStripLabels::refresh(diagram);
		diagram->update();
	}
	setModified(true);
}

/**
	@brief QETProject::designationDisplay
	@return what the label field of a symbol shows: its label only, as
	before the setting existed; or its IEC 81346 reference designation,
	short (=plant+location-label without the parts its structure box or
	folio already gives, as %{structure_id}) or full (as
	%{structure_id_full}). A text written with %{label} keeps the label
	only, so a text which builds the designation itself does not show it
	twice. Label only unless the project says otherwise.
*/
QETProject::DesignationDisplay QETProject::designationDisplay() const {
	return m_designation_display;
}

/**
	@brief QETProject::setDesignationDisplay
	Set what the label field of a symbol shows, and work out again the
	texts of the built folios. A folio not built yet reads the setting
	when its texts are made.
	@param display
*/
void QETProject::setDesignationDisplay(DesignationDisplay display)
{
	if (display == m_designation_display) {
		return;
	}
	m_designation_display = display;
	storeSettings();
	for (Diagram *diagram : builtFolios()) {
		StructureBoxItem::refreshSymbolTexts(diagram, true);
	}
}

/**
	@brief QETProject::followDeviceTypes
	@return true if placing and linking follow the device types: a contact
	is linked only to a device whose type has a free part for it, and takes
	that part's terminals; a master placed is asked its device type. Off
	unless the project says otherwise, so a project saved without it
	behaves as it always did.
*/
bool QETProject::followDeviceTypes() const
{
	return m_follow_device_types;
}

/**
	@brief QETProject::setFollowDeviceTypes
	@param follow : whether placing and linking follow the device types
*/
void QETProject::setFollowDeviceTypes(bool follow)
{
	if (follow == m_follow_device_types) {
		return;
	}
	m_follow_device_types = follow;
	storeSettings();
	setModified(true);
}

/**
	@brief QETProject::contactsFollowId
	@return true if a contact may keep the ID of a device which is not
	drawn yet: it shows that ID, and is linked when a device gets it
	(@sa WaitingContacts). Off unless the project says otherwise, so a
	project saved without it draws and links as it always did.
*/
bool QETProject::contactsFollowId() const
{
	return m_contacts_follow_id;
}

/**
	@brief QETProject::setContactsFollowId
	@param follow : whether contacts keep the ID of a device not drawn yet
*/
void QETProject::setContactsFollowId(bool follow)
{
	if (follow == m_contacts_follow_id) {
		return;
	}
	m_contacts_follow_id = follow;
	storeSettings();
	setModified(true);
	m_waiting_contacts->readDevices();
	emit contactsFollowIdChanged();
}

/**
	@brief QETProject::terminalLabelSplit
	@return whether the terminals of this project draw their label split,
	the label ("X1") and the terminal number ("1") each in their own text
	field, instead of the whole label ("X1:1") in one field. Off unless
	the project says otherwise, so a project saved without it draws as it
	always did. This is a setting of the project, not of the application:
	the same file draws the same way on every machine which opens it.
	@sa setTerminalLabelSplit
*/
bool QETProject::terminalLabelSplit() const {
	return m_terminal_label_split;
}

/**
	@brief QETProject::setTerminalLabelSplit
	Set whether the terminals of this project draw their label split, and
	tell the labels of the drawings already open to draw it again.
	@param split
*/
void QETProject::setTerminalLabelSplit(bool split)
{
	if (split == m_terminal_label_split) {
		return;
	}
	m_terminal_label_split = split;
	storeSettings();
	for (Diagram *diagram : diagrams()) {
		for (Element *element : diagram->elements()) {
			element->refreshLabelFields();
		}
	}
	emit terminalLabellingChanged();
}

/**
	@brief QETProject::terminalsNumberOnly
	@return whether the terminals of this project draw their number only,
	as if the "Show name" box of each of them was unticked. A terminal
	which has a choice of its own (its box unticked, or ticked while this
	is on, see Element::labelShown) keeps it. Off unless the project says otherwise,
	so a project saved without it draws as it always did.
	@sa terminalNameHidden
*/
bool QETProject::terminalsNumberOnly() const {
	return m_terminals_number_only;
}

/**
	@brief QETProject::setTerminalsNumberOnly
	Set whether the terminals of this project draw their number only, and
	tell the labels of the drawings already open to draw it again.
	@param number_only
*/
void QETProject::setTerminalsNumberOnly(bool number_only)
{
	if (number_only == m_terminals_number_only) {
		return;
	}
	m_terminals_number_only = number_only;
	storeSettings();
	for (Diagram *diagram : diagrams()) {
		for (Element *element : diagram->elements()) {
			element->refreshLabelFields();
		}
	}
	emit terminalLabellingChanged();
}

/**
	@brief QETProject::terminalNameHidden
	@return whether a terminal without a choice of its own hides its name:
	the setting is on, and the labelling is split. The number only has
	a place of its own once the labelling is split, so with the labelling
	in one field the setting changes nothing.
*/
bool QETProject::terminalNameHidden() const {
	return m_terminals_number_only && m_terminal_label_split;
}

/**
	@brief QETProject::wiringRules
	@return how many wires a terminal of this project may take
	(discussion #1158): the project's own rules when it sets them,
	otherwise the application's (Settings > General).
*/
WiringRules::Settings QETProject::wiringRules() const {
	return WiringRules::effective(m_wiring_rules, WiringRules::applicationSettings());
}

/**
	@brief QETProject::projectWiringRules
	@return the rules as the project stores them: Settings::own false when
	it follows the application's.
*/
WiringRules::Settings QETProject::projectWiringRules() const {
	return m_wiring_rules;
}

/**
	@brief QETProject::setWiringRules
	Set the project's own wiring rules, or (Settings::own false) make it
	follow the application's. Only wires drawn from now on are affected:
	none already drawn is removed.
	@param rules
*/
void QETProject::setWiringRules(const WiringRules::Settings &rules)
{
	m_wiring_rules = rules;
	storeSettings();
}

/**
	@brief QETProject::autoBreakConductor
	@return true if use of auto break conductor is authorized.
	See also Q_PROPERTY autoBreakConductor
*/
bool QETProject::autoBreakConductor() const
{
	return m_data_base.numberingFlag(QStringLiteral("auto_break_conductors"), false);
}

/**
	@brief QETProject::setAutoBreakConductor
	@param abc
	Enable the use of auto break conductor if true
	See also Q_PROPERTY autoBreakConductor
*/
void QETProject::setAutoBreakConductor(bool abc)
{
	m_data_base.setNumberingFlag(QStringLiteral("auto_break_conductors"), abc);
}

/**
	@brief QETProject::liveAutoConnect
	@return true if the project keeps automatic connections up to date,
	see AutoConnect. Chosen when the project is created.
*/
bool QETProject::liveAutoConnect() const
{
	return m_data_base.numberingFlag(QStringLiteral("live_auto_connect"), false);
}

/**
	@brief QETProject::setLiveAutoConnect
	@param on
*/
void QETProject::setLiveAutoConnect(bool on)
{
	m_data_base.setNumberingFlag(QStringLiteral("live_auto_connect"), on);
}

/**
	@brief QETProject::setTerminalStripLabelsShown
	Show the label of each terminal strip at its first terminal on every
	folio, or not; the folios built so far show it at once.
*/
void QETProject::setTerminalStripLabelsShown(bool shown)
{
	if (shown == m_terminal_strip_labels)
		return;
	m_terminal_strip_labels = shown;
	for (Diagram *diagram : builtFolios())
		TerminalStripLabels::refresh(diagram);
	setModified(true);
}

/**
	@brief QETProject::setTerminalStripBridgesShown
	Draw the bridges of the terminal strip editor between their terminals
	on every folio, or not; the folios built so far show them at once.
*/
void QETProject::setTerminalStripBridgesShown(bool shown)
{
	if (shown == m_terminal_strip_bridges)
		return;
	m_terminal_strip_bridges = shown;
	for (Diagram *diagram : builtFolios())
		TerminalStripLabels::refresh(diagram);
	setModified(true);
}

/**
	@brief QETProject::setTerminalsJoinByLabel
	Join the terminals with the same label when they are assigned to a
	strip, or not (issue #2136). Nothing is joined or unjoined here: the
	action that switches it on joins what it finds, in the same undo step.
*/
void QETProject::setTerminalsJoinByLabel(bool join)
{
	if (join == m_terminals_join_by_label)
		return;
	m_terminals_join_by_label = join;
	storeSettings();
	setModified(true);
}

/**
	@brief QETProject::setTerminalSides
	Read the internal and external sides of the terminals, or not. The
	sides given to the terminals stay with them when it is switched off;
	the plans drawn on the folios built so far follow at once.
*/
void QETProject::setTerminalSides(bool sides)
{
	if (sides == m_terminal_sides)
		return;
	m_terminal_sides = sides;
	storeSettings();
	for (Diagram *diagram : builtFolios())
		diagram->refreshTerminalStripPlans();
	emit terminalSidesChanged();
	setModified(true);
}

/**
	@brief QETProject::setJoinedTerminalsOneCircuit
	Make the symbols joined as one terminal one potential, or not (issue
	#2136). As setBridgesJoinPotential(): what is worked out from the
	potential changes, no wire already drawn is renamed.
*/
void QETProject::setJoinedTerminalsOneCircuit(bool one)
{
	if (one == m_joined_terminals_one_circuit)
		return;
	m_joined_terminals_one_circuit = one;
	storeSettings();
	refreshPotentialTexts();
	setModified(true);
}

void QETProject::queuePotentialTexts()
{
	if (!(m_joined_terminals_one_circuit || m_bridges_join_potential)
		|| m_potential_texts_waiting || m_state == ProjectParsingRunning)
		return;
	m_potential_texts_waiting = true;
	QTimer::singleShot(0, this, [this] {refreshPotentialTexts();});
}

void QETProject::refreshPotentialTexts()
{
	m_potential_texts_waiting = false;
	for (Diagram *diagram : builtFolios()) {
		if (!diagram->defaultConductorProperties.m_one_text_per_folio)
			continue;
		const QList<Conductor *> wires = diagram->conductors();
		for (Conductor *wire : wires)
			wire->updateTextVisibility();
		for (Conductor *wire : wires)
			wire->calculateTextItemPosition();
	}
}

/**
	@brief QETProject::setBridgesJoinPotential
	Make the terminals a bridge joins one potential, or not (#2048). Only
	what is worked out from the potential changes -- the numbers and the
	properties of wires drawn or edited from now on, the lists, the checks;
	no wire already drawn is renamed.
*/
void QETProject::setBridgesJoinPotential(bool join)
{
	if (join == m_bridges_join_potential)
		return;
	m_bridges_join_potential = join;
	storeSettings();
		//What is worked out from a potential and shown already follows:
		//the wire texts shown once per folio and per potential
	refreshPotentialTexts();
	setModified(true);
}

/**
	@brief QETProject::autoFolioNumberingNewFolios
	emit Signal to add new Diagram with autonum
	properties
*/
void QETProject::autoFolioNumberingNewFolios()
{
	emit addAutoNumDiagram();
}

/**
	@brief QETProject::autoFolioNumberingSelectedFolios
	Number the folios at @p from up to @p to with the folio numbering
	@p autonum, as one step which can be undone (@sa NumberFoliosCommand)
*/
void QETProject::autoFolioNumberingSelectedFolios(int from,
						  int to,
						  const QString& autonum){
	if (from < 0 || to < from) return;
	if (auto *command = NumberFoliosCommand::create(
				this, m_diagrams_list.mid(from, to - from + 1), autonum)) {
		m_undo_stack->push(command);
	}
}

/**
	@brief QETProject::origin
	@return specifies the origin for the sheet
*/
ProjectOrigin::Mode QETProject::origin() const { return m_origin; }

/**
	@brief QETProject::setOrigin
	Specifies which corner is used as the origin (coordinate system starting point)
	and redraws all project sheets.
	@param mode
*/
void QETProject::setOrigin(ProjectOrigin::Mode mode)
{
	if (mode == m_origin) { return; }
	m_origin = mode;
	storeSettings();
		//Every folio, built if it was not: the database rows of a folio
		//not built keep the cells the document gave them, counted from the
		//old corner (keepUnbuiltFolioRows())
	for (Diagram* diagram : diagrams())
	{
		diagram->refreshContents();
		diagram->border_and_titleblock.setOrigin(mode);
		diagram->update();
	}
	m_data_base.updateDBForce();
}

/**
	@brief QETProject::toXml
	@return un document XML representant le projet
*/
QDomDocument QETProject::toXml(QHash<int, QByteArray> *kept_folios, QStringList *kept_parts)
{
	const CarriedCopiesAside aside(this);
		//With @p kept_parts, for a .qetz: a
		//folio not built is written as <diagram qetz-kept-part="..."/>, its
		//part and its rows copied by QetContainer::split()
		//(stage D4)
		//With @p kept_folios, a folio not built (lazy folios) is
		//written as a placeholder <diagram qet_kept_folio="n"/> and its text
		//as read from the file goes in kept_folios, for
		//spliceKeptFolios() -- when building it would write that same
		//text: the file is this version's and its database rows came from
		//it (m_kept_folios_trusted), and nothing a folio's saved items are
		//made from changed since: the folios' order and number, the
		//project's properties, report and cross-reference settings, a
		//symbol's definition (m_kept_folios_stale). Otherwise every folio is
		//built and written from its items. A folio whose own data changed
		//is built with the folios its links reach, as when it is shown:
		//their saved texts can show its data (a report, its partner's
		//folio label).
	const bool keep = unloadedFolioCount() && !m_kept_folios_stale
			&& ((kept_folios && m_kept_folios_trusted) || (kept_parts && m_kept_parts_trusted));
	if (keep) {
			//Partners built alone and linked or unlinked since: their folio
			//is not what was read
			//and symbols whose information was changed through the project
			//database while their folio was not built: built together
			//-- a .qetz writes those in its database instead, when it can
		const QSet<QUuid> edited = m_data_base.foliosWithUnbuiltEdits();
		QList<Diagram *> changed;
		for (Diagram *diagram : std::as_const(m_diagrams_list)) {
			if (diagram->isLoaded()) continue;
			bool need_build = !kept_parts;
			if (edited.contains(diagram->uuid()) && kept_parts)
				m_data_base.unbuiltEditsOnFolio(diagram->uuid(), &need_build);
			if (diagram->partialChanged() || (edited.contains(diagram->uuid()) && need_build))
				changed << diagram;
		}
		buildFolios(changed);
			//-- unless it changed only in what nothing is computed from (its
			//title, date, revision...): written from its items as read
			//(Diagram::deferredXmlWithHeader())
		for (Diagram *diagram : std::as_const(m_diagrams_list)) {
			if (!diagram->headerChanged()) continue;
			bool edits_need_build = false;
			if (!diagram->isLoaded())
				m_data_base.unbuiltEditsOnFolio(diagram->uuid(), &edits_need_build);
			if (diagram->isLoaded() || !diagram->headerChangeShowsOnly() || edits_need_build)
				buildFolioToShow(diagram);
		}
			//A table filled from the database saves the size its rows
			//give it, which any edit can change
		if (m_edited_since_open)
			for (Diagram *diagram : std::as_const(m_diagrams_list))
				if (!diagram->isLoaded() && unbuiltFolioHasTables(diagram))
					buildFolioToShow(diagram);
			//A built folio is written from its items, which need their
			//partners: a table saves the table before it, and in a .qet a
			//report the position of its partner. Build the folios of every
			//table chain, and for a .qet of every partner still waiting,
			//until none is. A symbol saves the partners it waits for itself
			//(Element::toXml()), and a .qetz keeps no partner's text (D3c):
			//saving a .qetz builds no partner (stage D5a)
		for (int built = -1 ; built != unloadedFolioCount() ; )
		{
			built = unloadedFolioCount();
			QSet<QUuid> waiting;
			QSet<Diagram *> chained;
			const QSet<QUuid> unbuilt = kept_folios ? symbolsOnUnbuiltFolios() : QSet<QUuid>();
			for (Diagram *diagram : builtFolios()) {
				if (kept_folios)
					for (Element *element : diagram->elements())
						waiting.unite(m_data_base.waitingPartners(element->uuid(), unbuilt));
				for (Diagram *other : tableChainFolios(diagram))
					if (!other->isLoaded()) chained.insert(other);
			}
			buildFoliosHoldingSymbols(waiting);
			QList<Diagram *> chain_list;
			for (Diagram *diagram : std::as_const(m_diagrams_list))
				if (chained.contains(diagram) && !diagram->isLoaded())
					chain_list << diagram;
			buildFolios(chain_list);
		}
	} else {
		loadFolios();
	}
		//QET_CHECK_ELEMENT_INFO_STORE=1: say whether the stores of symbol
		//information, folio title blocks and wire properties agree with every placed symbol, folio and
		//wire, at each save. A test and debugging aid; it changes nothing.
	if (qEnvironmentVariableIntValue("QET_CHECK_ELEMENT_INFO_STORE") == 1) {
		const QStringList mismatches = m_data_base.elementInformationMismatches();
		qWarning().noquote() << "element information store:" << mismatches.size() << "differ"
							 << mismatches.mid(0, 5).join(QStringLiteral(", "));
		const QStringList folios = m_data_base.folioTitleBlockMismatches();
		qWarning().noquote() << "folio title block store:" << folios.size() << "differ"
							 << folios.mid(0, 5).join(QStringLiteral(", "));
		const QStringList wires = m_data_base.conductorPropertiesMismatches();
		qWarning().noquote() << "wire properties store:" << wires.size() << "differ"
							 << wires.mid(0, 5).join(QStringLiteral(", "));
	}
	// racine du projet
	QDomDocument xml_doc;
	QDomElement project_root = xml_doc.createElement("project");
	QetVersion::toXmlAttribute(project_root);
	if (project_title_.isEmpty())
	{
		// if project_title_is Empty add title from m_file_path
		// is for project name in Collectie
		setTitle(QFileInfo(m_file_path).completeBaseName());
	}
	project_root.setAttribute("title", project_title_);
		//Persist the project identity, so that the project keeps the same
		//uuid across save/load. Without it every load invents a new one, and
		//nothing outside the running instance (version control, a cloud or
		//key-value store, a lock...) can tell which project a file belongs to.
	project_root.setAttribute(QStringLiteral("uuid"), m_uuid.toString());
	xml_doc.appendChild(project_root);

	// titleblock templates, if any
	if (m_titleblocks_collection.templates().count()) {
		QDomElement titleblocktemplates_elmt = xml_doc.createElement("titleblocktemplates");
			//Sorted, because templates() returns QHash::keys() and Qt
			//randomises hash order per process. Writing them unsorted put the
			//<titleblocktemplate> children in a different order on every save,
			//which is what made a project holding more than one template save
			//irreproducibly.
		QStringList template_names = m_titleblocks_collection.templates();
		template_names.sort();
		for (const QString &template_name : std::as_const(template_names)) {
			QDomElement e = m_titleblocks_collection.getTemplateXmlDescription(template_name);
			titleblocktemplates_elmt.appendChild(xml_doc.importNode(e, true));
		}
		project_root.appendChild(titleblocktemplates_elmt);
	}

	// project-wide properties
	QDomElement project_properties = xml_doc.createElement("properties");
	writeProjectPropertiesXml(project_properties);
	project_root.appendChild(project_properties);

	// local, non-transmitted usage tracking (time spent on this project)
	writeUsageXml(project_root);
	writeWireHopsXml(project_root);
	writeAutoConductorXml(project_root);
	writeSymbolTextsXml(project_root);
	writeDesignationSideXml(project_root);
	writeContactDirectionXml(project_root);
	writePlantLocationXml(project_root);
	writeWireShapesXml(project_root);
	writeWireEndsXml(project_root);
	writeWireRoutesXml(project_root);
	m_text_colors.toXml(project_root);
	writeDesignationDisplayXml(project_root);
	writeDeviceTypeRulesXml(project_root);
	writeContactIdsXml(project_root);
	writeLanguagesXml(project_root);
	writePotentialTypesXml(project_root);
	writeRevisionsXml(project_root);
	writeTerminalLabelSplitXml(project_root);
	writeWiringRulesXml(project_root);
	writeDefinitionMarkStyleXml(project_root);
	writeChainedReportsXml(project_root);
	writeConductorPlantCountersXml(project_root);
	writeDeviceTypesXml(project_root);
	writeDrawingLayersXml(project_root);
	writeOriginXml(project_root);

	// Properties for news diagrams
	QDomElement new_diagrams_properties = xml_doc.createElement("newdiagrams");
	writeDefaultPropertiesXml(new_diagrams_properties);
	project_root.appendChild(new_diagrams_properties);

	// schemas

	qDebug() << "Export XML de" << m_diagrams_list.count() << "schemas";
	int order_num = 1;
	const QList<Diagram *> diagrams_list = m_diagrams_list;
	for(Diagram *diagram : diagrams_list)
	{
		qDebug() << QString("exporting diagram \"%1\""
					).arg(diagram -> title())
			 << "["
			 << diagram
			 << "]";
		if (keep && !diagram->isLoaded() && diagram->headerChanged()) {
			QDomElement xml_diagram = diagram->deferredXmlWithHeader(xml_doc);
				//Its symbols whose information changed while it was not built
			const QHash<QUuid, DiagramContext> edits = m_data_base.unbuiltEditsOnFolio(diagram->uuid());
			for (const QDomElement &list : QET::findInDomElement(xml_diagram, QStringLiteral("elements")))
				for (QDomElement element = list.firstChildElement(QStringLiteral("element")) ; !element.isNull() ;
					 element = element.nextSiblingElement(QStringLiteral("element"))) {
					const auto edit = edits.constFind(QUuid(element.attribute(QStringLiteral("uuid"))));
					if (edit == edits.constEnd()) continue;
					QDomElement information = xml_doc.createElement(QStringLiteral("elementInformations"));
					edit->toXml(information, QStringLiteral("elementInformation"));
					const QDomElement old_information = element.firstChildElement(QStringLiteral("elementInformations"));
					element.replaceChild(information, old_information);   //it has one (unbuiltEditsOnFolio())
				}
				//Its wires whose properties changed
			const QHash<QUuid, ConductorProperties> wire_edits = m_data_base.unbuiltWireEditsOnFolio(diagram->uuid());
			if (!wire_edits.isEmpty())
				for (const QDomElement &list : QET::findInDomElement(xml_diagram, QStringLiteral("conductors")))
					for (QDomElement wire = list.firstChildElement(QStringLiteral("conductor")) ; !wire.isNull() ;
						 wire = wire.nextSiblingElement(QStringLiteral("conductor"))) {
						const auto edit = wire_edits.constFind(QUuid(wire.attribute(QStringLiteral("uuid"))));
						if (edit == wire_edits.constEnd()) continue;
						for (const auto &attribute : edit->attributes())
							wire.setAttribute(attribute.first, attribute.second);
					}
			xml_diagram.setAttribute("order", order_num ++);
			project_root.appendChild(xml_diagram);
			continue;
		}
		if (keep && !diagram->isLoaded() && kept_parts) {
			auto placeholder = xml_doc.createElement(QStringLiteral("diagram"));
			placeholder.setAttribute(QStringLiteral("qetz-kept-part"), diagram->keptPart());
			placeholder.setAttribute(QStringLiteral("uuid"), diagram->uuid().toString());
				//Symbols whose information changed while the folio was
				//not built: the rows QetContainer::split() writes for them
			const QHash<QUuid, DiagramContext> edits = m_data_base.unbuiltEditsOnFolio(diagram->uuid());
			for (auto it = edits.cbegin() ; it != edits.cend() ; ++it) {
				auto symbol = xml_doc.createElement(QStringLiteral("qetz-edited-element"));
				symbol.setAttribute(QStringLiteral("uuid"), it.key().toString());
				auto information = xml_doc.createElement(QStringLiteral("elementInformations"));
				it.value().toXml(information, QStringLiteral("elementInformation"));
				symbol.appendChild(information);
				placeholder.appendChild(symbol);
			}
				//Its wires whose properties changed: what the .qetz database
				//holds of them (only that can change, QetScriptApi)
			const QHash<QUuid, ConductorProperties> wire_edits = m_data_base.unbuiltWireEditsOnFolio(diagram->uuid());
			for (auto it = wire_edits.cbegin() ; it != wire_edits.cend() ; ++it) {
				auto wire = xml_doc.createElement(QStringLiteral("qetz-edited-conductor"));
				wire.setAttribute(QStringLiteral("uuid"), it.key().toString());
				for (const auto &attribute : it.value().attributes())
					wire.setAttribute(attribute.first, attribute.second);
				placeholder.appendChild(wire);
			}
			kept_parts->append(diagram->keptPart());
			project_root.appendChild(placeholder);
			++order_num;
			continue;
		}
		if (keep && !diagram->isLoaded()) {
			auto placeholder = xml_doc.createElement(QStringLiteral("diagram"));
			placeholder.setAttribute(QStringLiteral("qet_kept_folio"), order_num);
			kept_folios->insert(order_num ++, diagram->keptText());
			project_root.appendChild(placeholder);
			continue;
		}
		QDomElement xml_diagram = diagram->toXml().documentElement();
		QDomNode xml_node = xml_doc.importNode(xml_diagram, true);

		QDomNode appended_diagram = project_root.appendChild(xml_node);
		appended_diagram.toElement().setAttribute("order", order_num ++);
	}

		//Write terminal strip to xml
		//What its sheets look like can be chosen before the first strip
	auto &strip_layouts = m_project_properties_handler.terminalStripLayoutHandler();
	if (m_terminal_strip_vector.count() || strip_layouts.planSheet())
		strip_layouts.toXml(project_root);
	if (m_terminal_strip_vector.count())
	{
		auto xml_strip = xml_doc.createElement(QStringLiteral("terminal_strips"));
		for (auto &strip : m_terminal_strip_vector) {
			xml_strip.appendChild(strip->toXml(xml_doc));
		}
		project_root.appendChild(xml_strip);
	}

		//Write the cables to xml. Their sections are written here too,
		//beside the cable they belong to, so a cable and everything drawn
		//for it are read back together and can never come apart.
	if (m_cables.count())
	{
		auto xml_cables = xml_doc.createElement(QStringLiteral("cables"));
		for (auto &cable : m_cables) {
			xml_cables.appendChild(cable->toXml(xml_doc));
		}
		project_root.appendChild(xml_cables);
	}

		//Write the bridges to xml, the same way: their sections are
		//written here too, so a bridge and everything drawn for it are
		//read back together.
	if (m_bridges.count())
	{
		auto xml_bridges = xml_doc.createElement(QStringLiteral("bridges"));
		for (auto &bridge : m_bridges) {
			xml_bridges.appendChild(bridge->toXml(xml_doc));
		}
		project_root.appendChild(xml_bridges);
	}

		//The circuit types and instances, after the folios their drawing
		//is on, where the .qetdb writer puts them too
	{
		const QDomElement circuits = m_circuits.toXml(xml_doc);
		if (!circuits.isNull()) project_root.appendChild(circuits);
	}

	// Write the elements collection.
	project_root.appendChild(m_elements_collection->root().cloneNode(true));
	projectDataBase::appendForeignBlocks(project_root, m_data_base.foreignBlocks(
											 QString::fromLatin1(projectDataBase::project_owner)));

		//QET_CHECK_LINK_ROWS=1: say whether the project database's link rows
		//are the links each placed symbol saves, in its order, once the
		//folios are written. Builds nothing (lazy folios stay as they are):
		//a test and debugging aid; it changes nothing.
	if (qEnvironmentVariableIntValue("QET_CHECK_LINK_ROWS") == 1) {
		const QStringList links = m_data_base.linkRowMismatches();
		qWarning().noquote() << "link rows:" << links.size() << "differ"
							 << links.mid(0, 5).join(QStringLiteral(", "));
	}

	return(xml_doc);
}

/**
	@brief QETProject::spliceKeptFolios
	@return @p text, a project written by toXml() with kept folios, with
	each placeholder line replaced by the folio's text as it was read
*/
QString QETProject::spliceKeptFolios(QString text, const QHash<int, QByteArray> &kept_folios)
{
	for (auto it = kept_folios.cbegin() ; it != kept_folios.cend() ; ++it)
	{
		const QString placeholder = QStringLiteral("<diagram qet_kept_folio=\"%1\"/>").arg(it.key());
		const qsizetype at = text.indexOf(placeholder);
		if (at < 0) {
			continue;
		}
		const qsizetype line_start = text.lastIndexOf(QLatin1Char('\n'), at) + 1;
		qsizetype line_end = text.indexOf(QLatin1Char('\n'), at);
		line_end = line_end < 0 ? text.size() : line_end + 1;
		text.replace(line_start, line_end - line_start, QString::fromUtf8(it.value()));
	}
	return text;
}

/**
	Ferme le projet
*/
bool QETProject::close()
{
	return(true);
}

/**
	@brief QETProject::write
	Save the project in a file
	@see filePath()
	@see setFilePath()
	@return true if the project was successfully saved, else false
*/
/**
	@brief QETProject::isContainerPath
	@return true if @p path names a .qetz file: write() saves it zipped
*/
bool QETProject::isContainerPath(const QString &path)
{
	return path.endsWith(QLatin1String(".qetz"), Qt::CaseInsensitive);
}

/**
	@brief QETProject::openFileFilter
	@return the file-dialog filter for a project to open: .qet, .qetz and
	.qetdb (experimental)
*/
QString QETProject::openFileFilter()
{
	return tr("QElectroTech project (*.qet *.qetz *.qetdb)");
}

/**
	@brief QETProject::writeDatabaseFile
	Write this project to @p path as a .qetdb, a copy: the project's own
	file and what it remembers of it stay as they are. A history the
	project's file keeps goes on in the copy (QETDB-S6-SCOPE.md R4)
*/
bool QETProject::writeDatabaseFile(const QString &path, QString *error)
{
	const CarriedCopiesAside aside(this);
	storeSettings();
	const QString previous = QetDbFile::isDatabasePath(m_disk_path) ? m_disk_path : QString();
	return QetDbFile::save(m_data_base, path, error, nullptr,
						   previous.isEmpty() || previous == path ? QString() : previous);
}

/**
	@brief QETProject::setKeepHistory
	Make this project's .qetdb keep a history of its saves, or drop the one
	it keeps (QETDB-S6-SCOPE.md): written to its file at once, which this
	project then remembers as its own, so the next save sees no change on
	disk. Refused for a project not saved as .qetdb, or whose file someone
	else changed.
*/
bool QETProject::setKeepHistory(bool on, QString *error)
{
	if (!QetDbFile::isDatabasePath(m_file_path) || !QFileInfo::exists(m_file_path)) {
		if (error) *error = tr("a history is kept only in a project saved as .qetdb");
		return false;
	}
	if (changedOnDisk()) {
		if (error) *error = tr("the file was changed on disk since it was opened or saved");
		return false;
	}
	if (!QetDbFile::setHistory(m_file_path, on, error))
		return false;
	rememberDiskState();
	return true;
}

/**
	@brief QETProject::setHistoryLimit
	Make this project's .qetdb keep only its last @p saves revisions, 0 for
	all (QETDB-S6-SCOPE.md S6-6): written to its file at once, as
	setKeepHistory() does.
*/
bool QETProject::setHistoryLimit(int saves, QString *error)
{
	if (!QetDbFile::isDatabasePath(m_file_path) || !QFileInfo::exists(m_file_path)) {
		if (error) *error = tr("a history is kept only in a project saved as .qetdb");
		return false;
	}
	if (changedOnDisk()) {
		if (error) *error = tr("the file was changed on disk since it was opened or saved");
		return false;
	}
	if (!QetDbFile::setHistoryLimit(m_file_path, saves, error))
		return false;
	rememberDiskState();
	return true;
}

/**
	@brief QETProject::writeContainerFile
	Write this project to @p path as a .qetz
*/
bool QETProject::writeContainerFile(const QString &path, QString *error)
{
		//The folios not built, written as they were read, when that is
		//what building them would write (toXml()); every other folio built
	QStringList kept;
	const QDomDocument document = toXml(nullptr, &kept);
	return QetzWriter::write(document, path, error,
							 kept.isEmpty() ? QHash<QString, QByteArray>() : m_container.files());
}

/**
	@brief QETProject::writeCopyForOlderVersions
	Write this project as a .qet at @p path, which a QElectroTech that
	reads no .qetz opens. The project keeps its own file and state.
*/
QETResult QETProject::writeCopyForOlderVersions(const QString &path)
{
	QString error_message;
	if (!QET::writeXmlText(copyForOlderVersions().toUtf8(), path, &error_message))
		return(error_message);
	return(QETResult());
}

/**
	@brief QETProject::copyForOlderVersions
	@return this project as the text of a .qet, the file
	writeCopyForOlderVersions() writes (also the project a PDF export
	can carry, PdfLinks::embedProject())
*/
QString QETProject::copyForOlderVersions()
{
	QHash<int, QByteArray> kept_folios;
	QDomDocument xml_project(toXml(&kept_folios));
	return spliceKeptFolios(xml_project.toString(4), kept_folios);
}

/**
	@brief diskHash
	@return the SHA-1 of @p content, or of the file at @p path when
	@p content is null; empty if the file cannot be read
*/
static QByteArray diskHash(const QString &path, const QByteArray *content)
{
	QCryptographicHash hash(QCryptographicHash::Sha1);
	if (content) {
		hash.addData(*content);
		return hash.result();
	}
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
		return QByteArray();
	return hash.result();
}

/**
	@brief QETProject::rememberDiskState
	Remember the size, modification time and content hash of the project
	file, as this QET has just read or written it. changedOnDisk() compares
	against them.
	@param content the bytes just read or written, if they are at hand:
	they are hashed in another thread, 0.7 s for a file of 62 MB
	@param hash their hash, if already made
*/
void QETProject::rememberDiskState(const QByteArray *content, const QByteArray *hash)
{
	const QFileInfo info(m_file_path);
	m_disk_path = m_file_path;
	m_disk_size = info.exists() ? info.size() : -1;
	m_disk_mtime = info.exists() ? info.lastModified() : QDateTime();
	if (!info.exists())
		m_disk_hash = QFuture<QByteArray>();
	else if (content && !hash)
		m_disk_hash = QtConcurrent::run([bytes = *content]() {
			return diskHash(QString(), &bytes);
		});
	else
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
		m_disk_hash = QtFuture::makeReadyValueFuture(
					hash ? *hash : diskHash(m_file_path));
#else
		m_disk_hash = QtFuture::makeReadyFuture(
					hash ? *hash : diskHash(m_file_path));
#endif
}

/**
	@brief QETProject::changedOnDisk
	@param when set to the modification time of the file now on disk
	@return true if the file write() would replace is not the one this QET
	last read or wrote: another user, another program or another QET saved
	it since. A file that does not exist yet, or one this QET never read
	or wrote (Save As to another name), is not a change.
	A different size or time alone is not enough: right after a save, a
	network share (CIFS with its attribute cache, #1579) can report the size
	and time from before the server settled them. The file is a change only
	if its content differs from what this QET read or wrote.
*/
bool QETProject::changedOnDisk(QDateTime *when) const
{
	const QString target = m_file_path;
	if (target.isEmpty() || target != m_disk_path || m_disk_size < 0)
		return false;
	const QFileInfo info(target);
	if (!info.exists())
		return false;
	if (info.size() == m_disk_size && info.lastModified() == m_disk_mtime)
		return false;
	const QByteArray known = m_disk_hash.isValid() ? m_disk_hash.result()
												   : QByteArray();
	if (!known.isEmpty() && diskHash(target) == known)
		return false;
	if (when)
		*when = info.lastModified();
	return true;
}

/**
	@brief QETProject::stampSaved
	Set the title block variables of the save (saveddate, saveddate-eu,
	saveddate-us, savedtime, savedfilename, savedfilepath) to now and to
	the file being written, when there is something new to save: the
	project changed since it was opened or last saved, or it is written to
	another file. Otherwise they keep what the file holds, so saving an
	unchanged project gives an identical file (F124).
	@return true if they were set
*/
bool QETProject::stampSaved()
{
	const bool changed = m_modified || m_undo_stack->index() != m_stamped_undo_index;
	if (!changed && m_file_path == m_stamped_path) {
		return false;
	}
	m_project_properties.addValue("saveddate",     QLocale::system().toString(QDate::currentDate(), QLocale::ShortFormat));
	m_project_properties.addValue("saveddate-eu",  QDate::currentDate().toString("dd-MM-yyyy"));
	m_project_properties.addValue("saveddate-us",  QDate::currentDate().toString("yyyy-MM-dd"));
	m_project_properties.addValue("savedtime",     QDateTime::currentDateTime().toString("HH:mm"));
	m_project_properties.addValue("savedfilename", QFileInfo(filePath()).completeBaseName());
	m_project_properties.addValue("savedfilepath", filePath());
	emit projectInformationsChanged(this);
	updateDiagramsFolioData();
	return true;
}

/**
	@brief QETProject::write
	Save the project in a file.
	If the file was changed on disk since this QET read or wrote it, nothing
	is written and the result says so: the interactive save asks the user
	first (ProjectView) and calls again with @p overwrite_changed; scripts,
	the command line, autosave and MCP have no one to ask and keep the
	refusal. Setting QET_OVERWRITE_CHANGED=1 in the environment overwrites
	without asking, for a script that means to.
	@param overwrite_changed write even if the file changed on disk
*/
QETResult QETProject::write(bool overwrite_changed)
{
		// this operation requires a filepath
	if (m_file_path.isEmpty())
		return(QString("unable to save project to file: no filepath was specified"));

		//Another session holds this file: it was opened read-only for that
	if (!m_locked_out_path.isEmpty() && m_locked_out_path == m_file_path)
		return(tr("%1 was opened read-only because someone else has it open. Use Save As to keep your changes in another file.").arg(m_file_path));

		//Saved in the format it was opened in: a .qet stays a .qet, and
		//only Save As changes it (#1512)
	const auto failed = [this](const QString &error) {
		return(QETResult(tr("Cannot save %1: %2").arg(m_file_path, error)));
	};

		// If the project was opened read-only, only refuse when the target
		// really can't be written: an existing file that is not writable, or a
		// new file (e.g. "Save As" to another location) whose directory is not
		// writable.  A non-existent file reports isWritable() == false, so the
		// old check wrongly blocked saving a read-only project elsewhere.
	if (isFileReadOnly()) {
		const QFileInfo file_info(m_file_path);
		const bool can_write = file_info.exists()
			? file_info.isWritable()
			: QFileInfo(file_info.absolutePath()).isWritable();
		if (!can_write)
			return(QString("the file %1 was opened read-only and thus will not be written").arg(m_file_path));
	}

		//QET_QETDB_SAVE_TIMES=1: how long each step of the save took, in ms
	QElapsedTimer save_timer;
	save_timer.start();
	QStringList save_times;
	const auto save_lap = [&save_timer, &save_times](const char *step) {
		save_times << QStringLiteral("%1 %2").arg(QLatin1String(step)).arg(save_timer.restart());
	};
	if (!overwrite_changed && qEnvironmentVariableIntValue("QET_OVERWRITE_CHANGED") == 0) {
		QDateTime when;
		if (changedOnDisk(&when))
			return(failed(tr("someone else changed the file on disk at %1 since it was opened, "
							 "and saving would overwrite that. Save to another name, or "
							 "set QET_OVERWRITE_CHANGED=1 to overwrite it.")
						  .arg(QLocale::system().toString(when, QLocale::ShortFormat))));
	}

		//The file as it was goes among its previous versions first
		//(Settings > General > Projects); a copy that fails does not stop
		//the save
	save_lap("changed on disk");
	QString backup_error;
	if (!PreviousVersions::keep(m_file_path, PreviousVersions::count(), &backup_error))
		qWarning().noquote() << "Previous version of" << m_file_path << "not kept:" << backup_error;
	save_lap("previous version");

		//A copy not dropped yet is not on its folio
	const CarriedCopiesAside aside(this);

		//The saved date, time and path go into the file being written, and
		//only when there is something new to save: an unchanged project
		//saves to an identical file (F124, a project kept in git). A
		//failed write puts the previous values back.
	const DiagramContext stamped_before = m_project_properties;
	const bool stamped = stampSaved();
	save_lap("stamp");
	const auto failed_stamped = [&](const QString &error) {
		if (stamped) {
			m_project_properties = stamped_before;
			refreshScaleCache();
			emit projectInformationsChanged(this);
			updateDiagramsFolioData();
		}
		return failed(error);
	};

	QString error_message;
		//The SHA-1 of a .qetdb written, made by its save (rememberDiskState())
	QByteArray saved_hash;
		//The text of a .qet written
	QByteArray saved_text;
	if (QetDbFile::isDatabasePath(m_file_path))
	{
			//Written from the project database, the saved date and path
			//above included (experimental, QET-SQL-FORMAT S4a)
		storeSettings();
		save_lap("settings");
			//After Save As, the history goes on from the file it was
			//(QETDB-S6-SCOPE.md R4)
		const QString previous = QetDbFile::isDatabasePath(m_disk_path) && m_disk_path != m_file_path
				? m_disk_path : QString();
		if (!QetDbFile::save(m_data_base, m_file_path, &error_message, &saved_hash, previous)) {
			const QETResult result = failed_stamped(error_message);
			storeSettings();
			return result;
		}
		save_lap("file");
		if (qEnvironmentVariableIntValue("QET_QETDB_SAVE_TIMES") == 1)
			qInfo().noquote() << "QETProject::write (ms):" << save_times.join(QStringLiteral(", "));
	}
	else if (isContainerPath(m_file_path))
	{
			//A container is written from the whole document: every folio
			//built (stage D4 writes it from the database)
		if (!writeContainerFile(m_file_path, &error_message))
			return(failed_stamped(error_message));
	}
	else
	{
			//Folios not built (lazy folios) written as read when that
			//is what building them would write (toXml())
		QHash<int, QByteArray> kept_folios;
		QDomDocument xml_project(toXml(&kept_folios));
		saved_text = spliceKeptFolios(xml_project.toString(4), kept_folios).toUtf8();
		if (!QET::writeXmlText(saved_text, m_file_path, &error_message))
			return(failed_stamped(error_message));
	}

	if (!saved_text.isEmpty())
		rememberDiskState(&saved_text);
	else if (saved_hash.isEmpty())
		rememberDiskState();
	else
		rememberDiskState(nullptr, &saved_hash);

		// The project has just been written to a writable file (e.g. saved to
		// a new location with "Save As"), so it is no longer read-only.
	if (isFileReadOnly())
		setReadOnly(false);

		//The file may be a new one (Save As): the lock
		//follows it. A project that had none (new, or opened read-only for
		//another's lock) takes one now. Never stops the save: it is done.
	if (ProjectLock::mayTake()) {
		if (!m_lock) m_lock = std::make_unique<ProjectLock>();
		if (!m_lock->isHeld() || m_lock->projectPath() != m_file_path) {
			if (m_lock->isHeld()) m_lock->moveTo(m_file_path);
			else m_lock->acquire(m_file_path);
		}
	}

	m_stamped_path = m_file_path;
	m_stamped_undo_index = m_undo_stack->index();
	setModified(false);
		//The working copy now says it matches the file
	m_data_base.commitWorkingCopy();
	return(QETResult());
}

/**
	@brief QETProject::isReadOnly
	@return true si le projet est en mode readonly, false sinon
*/
bool QETProject::isReadOnly() const
{
	return isFileReadOnly() || isRevisionLocked();
}

bool QETProject::isFileReadOnly() const
{
	return(m_read_only && read_only_file_path_ == m_file_path);
}

/**
	@brief QETProject::isRevisionLocked
	@return true when the project's last revision was closed
	(Project properties > Revisions > Close the revision) and none is
	open: every edit waits for a revision started or reopened. A
	revision without a state (typed in, or from an older project) never
	locks.
*/
bool QETProject::isRevisionLocked() const
{
	return !m_revisions.isEmpty() && m_revisions.openIndex() < 0
			&& m_revisions.latest().state == Revision::State::Closed;
}

/**
	@brief QETProject::setLock
	Hand the lock sidecar taken for this project's file to the project: it
	is released when the project is closed.
*/
void QETProject::setLock(std::unique_ptr<ProjectLock> lock)
{
	m_lock = std::move(lock);
}

/**
	@brief QETProject::setOpenedReadOnlyByLock
	Open this project read-only because another session has it: write()
	does not write to this file (Save As to another file is allowed).
*/
void QETProject::setOpenedReadOnlyByLock(bool by_lock)
{
	m_locked_out_path = by_lock ? m_file_path : QString();
	if (by_lock) setReadOnly(true);
}

/**
	@brief QETProject::setReadOnly
	Set this project to read only if read_only = true
	@param read_only
*/
void QETProject::setReadOnly(bool read_only)
{
	if (m_read_only != read_only)
	{
			//keep the file to which this project is read-only
		read_only_file_path_ = m_file_path;
		m_read_only = read_only;
		emit readOnlyChanged(this, read_only);
	}
}

/**
	@return true si le projet peut etre considere comme vide, c'est-a-dire :
	  - soit avec une collection embarquee vide
	  - soit avec uniquement des schemas consideres comme vides
	  - soit avec un titre de projet
*/
bool QETProject::isEmpty() const
{
	loadFolios(); //asks the folios whether they hold anything
	// si le projet a un titre, on considere qu'il n'est pas vide
	if (!project_title_.isEmpty()) return(false);

#if TODO_LIST
#pragma message("@TODO check if the embedded element collection is empty")
#endif
	//@TODO check if the embedded element collection is empty

	// compte le nombre de schemas non vides
	int pertinent_diagrams = 0;
	foreach(Diagram *diagram, m_diagrams_list) {
		if (!diagram -> isEmpty()) ++ pertinent_diagrams;
	}

	return(pertinent_diagrams > 0);
}

/**
	@brief QETProject::importElement
	Import the element represented by location
	to the embedded collection of this project
	@param location
	@return the location of the imported element, location can be null.
*/
ElementsLocation QETProject::importElement(ElementsLocation &location)
{
	//Location isn't an element or doesn't exist
	if (! (location.isElement() && location.exist()) ) {
		return ElementsLocation();
	}

	//Get the path where the element must be imported
	QString import_path;
	if (location.isFileSystem()) {
		import_path = "import/" % location.collectionPath(false);
	}
	else if (location.isProject()) {
		if (location.project() == this) {
			return location;
		}

		import_path = location.collectionPath(false);
	}

	//Element already exist in the embedded collection, we ask what to do to user
	if (m_elements_collection->exist(import_path)) {
		ElementsLocation existing_location(import_path, this);

		//existing_location and location have the same uuid, so it is the same element
		if (existing_location.uuid() == location.uuid()) {
			return existing_location;
		}

		ImportElementDialog ied;
		if (ied.exec() == QDialog::Accepted) {
			QET::Action action = ied.action();

			//Use the exisiting element
			if (action == QET::Ignore) {
				return existing_location;
			}
			//Erase the existing element, and use the newer instead
			else if (action == QET::Erase) {
				// Warn if the new element introduces slave contact groups
				QDomElement new_kind = location.xml().firstChildElement("kindInformations");
				if (!new_kind.firstChildElement("slaveContactGroups").isNull()) {
					QMessageBox::StandardButton answer = QET::QetMessageBox::warning(nullptr,
						tr("Modified contact system"),
						tr("The new element defines slave contact groups.\n"
						   "Existing slave elements will not be automatically assigned. "
						   "You will need to link the slaves manually and assign the "
						   "contact groups.\n"
						   "\n"
						   "Do you wish to continue?"),
						QMessageBox::Yes | QMessageBox::No,
						QMessageBox::Yes);
					if (answer == QMessageBox::No) {
						return ElementsLocation();
					}
				}
				ElementsLocation parent_loc = existing_location.parent();
				return m_elements_collection->copy(location, parent_loc);
			}
			//Add the new element with an other name.
			else if (action == QET::Rename) {
				int a = 0;
				QString parent_path = existing_location.parent().projectCollectionPath();
				QString name_ = existing_location.fileName();
				name_.remove(".elmt");

				ElementsLocation loc;
				do
				{
					a++;
					QString new_path = parent_path % "/" % name_ % QString::number(a) % ".elmt";
					loc = ElementsLocation (new_path);
				} while (loc.exist());

				ElementsLocation parent_loc = existing_location.parent();
				return m_elements_collection->copy(location, parent_loc, loc.fileName());
			}
			else {
				return ElementsLocation();
			}
		}
		else {
			return ElementsLocation();
		}
	}
	//Element doesn't exist in the collection, we just import it
	else {
		ElementsLocation loc(m_elements_collection->addElement(
						 location), this);

		if (!loc.exist()) {
			qDebug() << "failed to import location. "
				 << location;
			return ElementsLocation();
		}
		else {
			return loc;
		}
	}
}

/**
	@brief QETProject::integrateTitleBlockTemplate
	Integrate a title block template into this project.
	@param src_tbt The location of the title block template
	to be integrated into this project
	@param handler
	@return the name of the template after integration,
	or an empty QString if a problem occurred.
*/
QString QETProject::integrateTitleBlockTemplate(const TitleBlockTemplateLocation &src_tbt, MoveTitleBlockTemplatesHandler *handler) {
	TitleBlockTemplateLocation dst_tbt(src_tbt.name(), &m_titleblocks_collection);

	// check whether a TBT having the same name already exists within this project
	QString target_name = dst_tbt.name();
	while (m_titleblocks_collection.templates().contains(target_name))
	{
		QET::Action action = handler -> templateAlreadyExists(src_tbt, dst_tbt);
		if (action == QET::Retry) {
			continue;
		} else if (action == QET::Erase) {
			break;
		} else if (action == QET::Abort || action == QET::Ignore) {
			return(QString());
		} else if (action == QET::Rename) {
			target_name = handler -> nameForRenamingOperation();
		} else if (action == QET::Managed) {
			return(target_name);
		}
	}

	if (!m_titleblocks_collection.setTemplateXmlDescription(target_name, src_tbt.getTemplateXmlDescription()))
	{
		handler -> errorWithATemplate(src_tbt, tr("An error occurred during the template integration.", "error message"));
		target_name = QString();
	}
	return(target_name);
}

/**
	Permet de savoir si un element est utilise dans un projet
	@param location Emplacement d'un element
	@return true si l'element location est utilise sur au moins un des schemas
	de ce projet, false sinon
*/
bool QETProject::usesElement(const ElementsLocation &location) const
{
	foreach(Diagram *diagram, builtFolios()) {
		if (diagram -> usesElement(location)) {
			return(true);
		}
	}
		//A circuit type's drawing needs its symbols for the next
		//instance, whether or not one is drawn
	if (m_circuit_symbols.contains(location.path())) {
		return true;
	}
	return(unbuiltFolioElements().contains(location));
}

/**
	@brief QETProject::folioXml
	@return the built folio @p folio written as saving writes it: its
	symbols' links are their link rows, partners on folios not built yet
	(lazy folios) included (Element::toXml())
*/
QDomDocument QETProject::folioXml(Diagram *folio)
{
	return folio->toXml();
}

/**
	@brief QETProject::buildFoliosHoldingElement
	Build the folios not built yet (lazy folios) where the embedded
	element @p location is placed: what a change to every placed one of
	it needs, and no more
*/
void QETProject::buildFoliosHoldingElement(const ElementsLocation &location)
{
	const auto same = [this, &location](const QString &type) {
		return ElementsLocation(type, this) == location;
	};
	const bool from_database = m_data_base.rowsFromDocument();
	QList<Diagram *> to_build;
	for (Diagram *d : std::as_const(m_diagrams_list))
	{
		if (d->isLoaded()) {
			continue;
		}
		QSet<QString> types;
		if (from_database) {
			for (const projectDataBase::FolioSymbol &symbol : m_data_base.symbolsOnFolios({d->uuid()}))
				types.insert(symbol.location);
		} else {
			for (const QDomElement &element_xml :
				 QET::findInDomElement(d->deferredXml(),
									   QStringLiteral("elements"),
									   QStringLiteral("element")))
				types.insert(element_xml.attribute(QStringLiteral("type")));
		}
		if (std::any_of(types.cbegin(), types.cend(), same))
			to_build << d;
	}
	if (to_build.isEmpty()) {
		return;
	}
	if (qEnvironmentVariableIntValue("QET_LAZY_FOLIOS_TRACE") == 1) {
		qWarning().noquote() << "lazy folios:" << to_build.size() << "folios built for an edited element";
	}
	buildFolios(to_build);
}

/**
	@brief QETProject::buildFoliosHoldingTables
	Build the folios not built yet (lazy folios) that hold a drawn
	table: what a list of the project's tables needs, and no more
*/
void QETProject::buildFoliosHoldingTables()
{
	QList<Diagram *> to_build;
	for (Diagram *d : std::as_const(m_diagrams_list))
		if (!d->isLoaded() && unbuiltFolioHasTables(d))
			to_build << d;
	if (to_build.isEmpty()) {
		return;
	}
	if (qEnvironmentVariableIntValue("QET_LAZY_FOLIOS_TRACE") == 1) {
		qWarning().noquote() << "lazy folios:" << to_build.size() << "folios built for their tables";
	}
	buildFolios(to_build);
}

/**
	@brief QETProject::folioHoldsTablesOrSymbols
	@return true if @p folio, built or not, has a drawn table or a symbol
*/
bool QETProject::folioHoldsTablesOrSymbols(Diagram *folio) const
{
	if (!folio->isLoaded()) {
		const QDomElement xml = folio->deferredXml();
		return !xml.elementsByTagName(QetGraphicsTableItem::xmlTagName()).isEmpty()
			|| !xml.elementsByTagName(QStringLiteral("element")).isEmpty();
	}
	for (QGraphicsItem *item : folio->items())
		if (item->type() == QetGraphicsTableItem::Type || item->type() == Element::Type)
			return true;
	return false;
}

/**
	@brief QETProject::unbuiltFolioHasTables
	@return true if @p folio, not built yet (lazy folios), has a drawn
	table, read from its XML
*/
bool QETProject::unbuiltFolioHasTables(Diagram *folio) const
{
	return !folio->deferredXml().elementsByTagName(QetGraphicsTableItem::xmlTagName()).isEmpty();
}

/**
	@brief QETProject::unbuiltFolioElements
	@return the locations of the symbols placed on the folios not built yet
	(lazy folios), each once, read from the project database once it
	holds those folios, else from the XML kept for them as building them
	reads it (Diagram::fromXml())
*/
QList<ElementsLocation> QETProject::unbuiltFolioElements() const
{
	QSet<QString> types;
	if (m_data_base.rowsFromDocument()) {
		QList<QUuid> unbuilt;
		for (Diagram *diagram : m_diagrams_list)
			if (!diagram->isLoaded()) unbuilt << diagram->uuid();
		for (const projectDataBase::FolioSymbol &symbol : m_data_base.symbolsOnFolios(unbuilt))
			types.insert(symbol.location);
	} else {
		for (Diagram *diagram : m_diagrams_list) {
			if (diagram->isLoaded()) {
				continue;
			}
			for (const QDomElement &element_xml :
				 QET::findInDomElement(diagram->deferredXml(),
									   QStringLiteral("elements"),
									   QStringLiteral("element"))) {
				types.insert(element_xml.attribute(QStringLiteral("type")));
			}
		}
	}
	QList<ElementsLocation> locations;
	auto *self = const_cast<QETProject *>(this);
	for (const QString &type : std::as_const(types)) {
		locations << (type.startsWith(QStringLiteral("embed://"))
					  ? ElementsLocation(type, self)
					  : ElementsLocation(type));
	}
	return locations;
}

namespace {
/**
	@brief sameDefinition
	@return true if @p a and @p b describe the same element: same tags,
	attributes and texts, whatever the indentation and comments. The uuids of the terminals are left out: an
	embedded element gets missing ones filled in, and keeps its own when it
	is replaced (see TerminalUuids).
*/
bool sameDefinition(const QDomElement &a, const QDomElement &b)
{
	if (a.tagName() != b.tagName()) return false;

	QDomNamedNodeMap a_attributes = a.attributes();
	QDomNamedNodeMap b_attributes = b.attributes();
	const bool terminal = a.tagName() == QLatin1String("terminal");
	const auto counted = [terminal](const QDomNamedNodeMap &attributes) {
		int count = attributes.count();
		if (terminal && attributes.contains(QStringLiteral("uuid"))) --count;
		return count;
	};
	if (counted(a_attributes) != counted(b_attributes)) return false;
	for (int i = 0 ; i < a_attributes.count() ; ++i)
	{
		const QDomAttr attribute = a_attributes.item(i).toAttr();
		if (terminal && attribute.name() == QLatin1String("uuid")) continue;
		if (!b.hasAttribute(attribute.name())
			|| b.attribute(attribute.name()) != attribute.value()) {
			return false;
		}
	}

		//The indentation between tags is no part of the element: a copy
		//embedded in a project keeps it as text, the file it came from
		//may not, or be indented otherwise
	const auto significant = [](QDomNode node) {
		while (!node.isNull()
			   && (node.isComment()
				   || (node.isText() && node.nodeValue().trimmed().isEmpty())))
			node = node.nextSibling();
		return node;
	};
	QDomNode a_child = significant(a.firstChild());
	QDomNode b_child = significant(b.firstChild());
	for ( ; !a_child.isNull() && !b_child.isNull() ;
		  a_child = significant(a_child.nextSibling()), b_child = significant(b_child.nextSibling()))
	{
		if (a_child.nodeType() != b_child.nodeType()) return false;
		if (a_child.isElement()) {
			if (!sameDefinition(a_child.toElement(), b_child.toElement())) return false;
		}
		else if (a_child.nodeValue() != b_child.nodeValue()) {
			return false;
		}
	}
	return a_child.isNull() && b_child.isNull();
}
}

/**
	@brief QETProject::outdatedElements
	An element placed from a collection is embedded in the project under
	"import/" and its path in that collection. Placing it again reuses the
	embedded copy as long as both carry the same uuid (importElement()), so
	an element edited in its collection afterwards never reaches the project.
	@return the embedded elements that differ from the element at the same
	path in the user, company or common collection (the first that has one)
*/
QList<QETProject::OutdatedElement> QETProject::outdatedElements() const
{
	QList<OutdatedElement> outdated;
	const QString import_dir = QStringLiteral("import/");
	for (const ElementsLocation &embedded : m_elements_collection->elementsLocation())
	{
		if (!embedded.isElement()) continue;
		const QString path = embedded.collectionPath(false);
		if (!path.startsWith(import_dir)) continue;

		const QString relative = path.mid(import_dir.size());
		for (const QString &protocol : {QStringLiteral("custom://"),
										QStringLiteral("company://"),
										QStringLiteral("common://")})
		{
			ElementsLocation source(protocol % relative);
			if (!source.exist()) continue;
			if (!sameDefinition(embedded.xml(), source.xml()))
				outdated << OutdatedElement{embedded, source};
			break;
		}
	}
	return outdated;
}

/**
	@brief QETProject::updateElement
	Replace the embedded element of @p element by its source, keeping the
	uuids of the terminals that did not move. Placed elements keep their
	old drawing until they are reloaded (Element::reloadPicture()).

	With @p follow_moved_origin, a source drawn the same but moved as a
	whole (its insertion point moved, TerminalUuids::commonOffset()) gives
	each terminal the uuid of the one it was moved from instead, for the
	placed symbols moved with it (Element::followMovedOrigin()).
*/
void QETProject::updateElement(const OutdatedElement &element, bool follow_moved_origin)
{
	ElementsLocation source = element.source;
	ElementsLocation parent = element.embedded.parent();
	const QDomElement old_definition = follow_moved_origin
			? element.embedded.xml().cloneNode(true).toElement()
			: QDomElement();
	m_elements_collection->copy(source, parent);

	if (!follow_moved_origin)
		return;
	QDomElement new_definition = element.embedded.xml();
	QPointF offset;
	if (TerminalUuids::commonOffset(old_definition, new_definition, &offset)
		&& !offset.isNull())
		TerminalUuids::keepShifted(old_definition, new_definition, offset);
}

/**
	@brief QETProject::unusedElements
	@return the list of unused element (exactly her location)
	An unused element, is an element present in the embedded collection but not present in a diagram of this project.
	Be aware that an element can be not present in a diagram,
	but managed by an undo command (delete an element), so an unused element can be used after an undo.
*/
QList<ElementsLocation> QETProject::unusedElements() const
{
	QList <ElementsLocation> unused_list;
	const QList<Diagram *> built = builtFolios();
	const QList<ElementsLocation> unbuilt = unbuiltFolioElements();

	foreach(ElementsLocation location, m_elements_collection->elementsLocation())
	{
		if (!location.isElement() || unbuilt.contains(location)) {
			continue;
		}
		bool used = false;
		for (Diagram *diagram : built) {
			if (diagram->usesElement(location)) {
				used = true;
				break;
			}
		}
		if (!used) {
			unused_list << location;
		}
	}

	return unused_list;
}

/**
	@param location Location of a title block template
	@return true if the provided template is used by at least one diagram
	within this project, or by the sheets its terminal plans get, false
	otherwise
*/
bool QETProject::usesTitleBlockTemplate(const TitleBlockTemplateLocation &location) {
	// a diagram can only use a title block template embedded within its parent project
	if (location.parentProject() != this) return(false);

		//The template is the folio's own data: folios() builds nothing
	foreach (Diagram *diagram, folios()) {
		if (diagram -> usesTitleBlockTemplate(location.name())) {
			return(true);
		}
	}
	const auto plan_sheet = m_project_properties_handler
			.terminalStripLayoutHandler().planSheet();
	return plan_sheet
			&& plan_sheet->title_block.template_name == location.name();
}

/**
	@brief QETProject::addNewDiagram
	Add a new diagram in project at position pos.
	This is pushed as an undoable AddDiagramCommand: use undoStack()->undo()
	to remove it again.
	@param pos
	@return the new created diagram
*/
Diagram *QETProject::addNewDiagram(int pos)
{
	TitleBlockProperties titleblock = defaultTitleBlockProperties();
	if (QetSettings::newFolioTakesPreviousGroup())
	{
			//The folio the new one comes after: at @p pos - 1, or the last
			//one when it is added at the end. Its own group only: one that
			//is just its plant leaves the new folio its own plant's.
		const int count = m_diagrams_list.count();
		const int before = (pos < 0 || pos > count) ? count - 1 : pos - 1;
		if (before >= 0)
		{
			const BorderTitleBlock &previous =
					m_diagrams_list.at(before)->border_and_titleblock;
			titleblock.folio_group = previous.folioGroup();
			titleblock.folio_subgroup = previous.folioSubgroup();
				//The == and ++ levels span many folios, as groups do
			titleblock.higher_plant = previous.higherPlant();
			titleblock.higher_location = previous.higherLocation();
		}
	}
	return addNewDiagramWith(defaultBorderProperties(), titleblock, pos);
}

/**
	@brief QETProject::addNewDiagramWith
	addNewDiagram() with another format and title block than the ones of
	the project's new diagrams. Undoable the same way.
	@param border
	@param titleblock
	@param pos
	@return the new created diagram, nullptr in a read only project
*/
Diagram *QETProject::addNewDiagramWith(const BorderProperties &border,
									   const TitleBlockProperties &titleblock,
									   int pos)
{
	if (isReadOnly()) {
		return(nullptr);
	}

	Diagram *diagram = new Diagram(this);

	diagram->border_and_titleblock.importBorder(border);
	diagram->border_and_titleblock.importTitleBlock(titleblock);
	diagram->defaultConductorProperties = defaultConductorProperties();
	diagram->queueValuesStore();

	m_undo_stack->push(new AddDiagramCommand(this, diagram, pos));
	return(diagram);
}

/**
	@brief QETProject::removeDiagram
	Remove diagram from project immediately (not undoable). UI code should
	generally go through ProjectView::removeDiagram() instead, which pushes
	an undoable RemoveDiagramCommand.
	@param diagram
*/
void QETProject::removeDiagram(Diagram *diagram)
{
	if (isReadOnly() ||
		!diagram || !m_diagrams_list.contains(diagram)) {
		return;
	}

	detachDiagram(diagram);
		//The circuit instances drawn on it go with it
	CircuitSet circuits = m_circuits;
	circuits.instances.erase(std::remove_if(circuits.instances.begin(), circuits.instances.end(),
											[&](const CircuitInstance &i) {return i.folio == diagram->uuid();}),
							 circuits.instances.end());
	setCircuits(circuits);
	diagram->deleteLater();
}

/**
	Gere le fait que l'ordre des schemas ait change
	@param old_index ancien indice du schema deplace
	@param new_index nouvel indice du schema deplace
	Si l'ancien ou le nouvel index est negatif ou superieur au nombre de schemas
	dans le projet, cette methode ne fait rien.
	Les index vont de 0 a "nombre de schemas - 1"
*/
void QETProject::diagramOrderChanged(int old_index, int new_index) {
	if (old_index < 0 || new_index < 0) return;

	int diagram_max_index = m_diagrams_list.size() - 1;
	if (old_index > diagram_max_index || new_index > diagram_max_index) return;

	m_diagrams_list.move(old_index, new_index);
	updateDiagramsFolioData();
	setModified(true);
	emit projectDiagramsOrderChanged(this, old_index, new_index);
}

/**
	Mark this project as modified and emit the projectModified() signal.
*/
void QETProject::setModified(bool modified) {
	if (modified) {
		m_backup_needed = true;
	}
	if (m_modified != modified) {
		m_modified = modified;
		emit projectModified(this, m_modified);
		emit projectInformationsChanged(this);
	}
}

/**
	@brief QETProject::readProjectXml
	Read and make the project from an xml description
	@param xml_project : the description of the project from an xml
*/
void QETProject::readProjectXml(QDomDocument &xml_project)
{
	QDomElement root_elmt = xml_project.documentElement();
	m_state = ProjectParsingRunning;

	//The roots of the xml document must be a "project" element
	if (root_elmt.tagName() == QLatin1String("project"))
	{
		//Normal opening mode
		m_project_qet_version = QetVersion::fromXmlAttribute(root_elmt);
		if (!m_project_qet_version.isNull())
		{
			if (QetVersion::currentVersion() < m_project_qet_version)
			{
				int ret = QET::QetMessageBox::warning(
							nullptr,
							tr("Warning",
							   "message box title"),
							tr("This document appears to have been saved with version %1\n"
							   " which is later than your version ! \n"
							   "You are currently using QElectroTech in version %2")
							.arg(root_elmt.attribute(QStringLiteral("version")), QetVersion::currentVersion().toString() %
							tr(".\n"
							   " It is then possible that the opening of all or part of this "
							   "document fails.\n"
							   "What do you wish to do ?"),
							   "message box content"),
							  QMessageBox::Open | QMessageBox::Cancel
							  );

				if (ret == QMessageBox::Cancel)
				{
					m_state = FileOpenDiscard;
					return;
				}
			}

				//Since QElectrotech 0.9 the compatibility with project made with
				//Qet 0.6 or lower is break;
			if (m_project_qet_version <= QetVersion::versionZeroDotSix())
			{
				auto ret = QET::QetMessageBox::warning(
							nullptr,
							tr("Warning ", "message box title"),
							tr("The project you are trying to open is partially "
							   "compatible with your version %1 of QElectroTech.\n")
							.arg(QetVersion::currentVersion().toString()) %
							tr("In order to make it fully compatible please open this same project with "
							   "version 0.8, or 0.80 of QElectroTech and save the project and open it "
							   "again with this version.\n"
							   "What do you wish to do ?"),
							   QMessageBox::Open | QMessageBox::Cancel
							  );

				if (ret == QMessageBox::Cancel)
				{
					m_state = FileOpenDiscard;
					return;
				}
			}
		}
		setTitle(root_elmt.attribute(QStringLiteral("title")));
	}
	else
	{
		m_state = ProjectParsingFailed;
		return;
	}

	m_data_base.blockSignals(true);
		//Blocking the signals is not enough : every table model built below
		//re-queries the database, and each of those queries used to trigger a
		//complete rebuild of it. The content being loaded is the same for all
		//of them, so a single rebuild once everything is in place is enough.
	m_data_base.setUpdateBlocked(true);
		//The symbols read link from their files' lists until the fill
		//below writes the link rows (Element::initLink())
	m_data_base.forgetLinks();

		//Load the project-wide properties
	readProjectPropertiesXml(xml_project);

		//Load the local, non-transmitted usage tracking
	readUsageXml(xml_project);
	readWireHopsXml(xml_project);
	readAutoConductorXml(xml_project);
	readSymbolTextsXml(xml_project);
	readDesignationSideXml(xml_project);
	readContactDirectionXml(xml_project);
	readPlantLocationXml(xml_project);
	readWireShapesXml(xml_project);
	readWireEndsXml(xml_project);
	readWireRoutesXml(xml_project);
	m_text_colors = TextColors::fromXml(xml_project.documentElement());
	readDesignationDisplayXml(xml_project);
	readDeviceTypeRulesXml(xml_project);
	readContactIdsXml(xml_project);
	readLanguagesXml(xml_project);
	readPotentialTypesXml(xml_project);
	readRevisionsXml(xml_project);
	readTerminalLabelSplitXml(xml_project);
	readWiringRulesXml(xml_project);
	readDefinitionMarkStyleXml(xml_project);
	readChainedReportsXml(xml_project);
	readConductorPlantCountersXml(xml_project);
	readDeviceTypesXml(xml_project);
	readDrawingLayersXml(xml_project);
	readOriginXml(xml_project);

		//What this QET does not know of the project, kept for every format
	m_data_base.storeForeignBlocks(QString::fromLatin1(projectDataBase::project_owner),
								   projectDataBase::foreignChildren(xml_project.documentElement(), false));

		//Load the default properties for the new diagrams
	readDefaultPropertiesXml(xml_project);
	storeSettings();

		//load the embedded titleblock templates
	m_titleblocks_collection.fromXml(xml_project.documentElement());

		/* Timings of the phases below are logged so the cost of opening a
		 * project can be attributed. Reading the XML and building the objects
		 * is mostly independent of the Qt version, while refreshing the
		 * diagrams is graphics-scene work -- keeping them apart is what makes
		 * the numbers comparable between builds.
		 */
	QElapsedTimer phase_timer;
	phase_timer.start();

		//Load the embedded elements collection
	readElementsCollectionXml(xml_project);
	const qint64 elements_ms = phase_timer.restart();

		//Load the layout of the terminal strip (font, size of cells...),
		//before the diagrams because the terminal strip items use it
	m_project_properties_handler.terminalStripLayoutHandler().fromXml(xml_project.documentElement());
	storeSettings();

		//An older file's folios and wires get the uuids building them
		//would give, so that the database can be filled from it
	if (lazyFolios())
		fillDerivedUuids(xml_project);
	renewSharedTableUuids(xml_project);

		//The stores of symbol information, folio title blocks and wire
		//properties are filled from the document before the folios are
		//built
	m_data_base.prefillFromDocument(xml_project);

		//Folios are left to be built when needed (lazyFolios()) only
		//when the database can be filled from the document: otherwise
		//filling it from the folios builds every one of them anyway, late
		//and more slowly than reading them now
	m_lazy_open = lazyFolios();
	if (m_lazy_open) {
		const QString why = projectDataBase::documentRefusal(xml_project);
		if (!why.isEmpty()) {
			qInfo().noquote() << "Project opened with every folio built:" << why;
			m_lazy_open = false;
		}
	}

		//Load the diagrams
	readDiagramsXml(xml_project);
	const qint64 diagrams_ms = phase_timer.restart();

		//Tie the elements to the numbering schemes they follow
	linkElementsToElementAutoNums();

		//Load the terminal strip
	readTerminalStripXml(xml_project);
	const qint64 strips_ms = phase_timer.restart();

		//Load the cables, after the diagrams their sections are drawn on
	readCableXml(xml_project);
		//The bridges the same way: their sections are drawn on the folios
	readBridgeXml(xml_project);
	const qint64 cables_ms = phase_timer.restart();
		//The circuit types and instances: data only, their drawing is
		//on the folios already
	m_circuits = CircuitSet::fromXml(
			xml_project.documentElement().firstChildElement(QStringLiteral("circuits")));
	m_circuit_items = m_circuits.itemInstances();
	m_circuit_symbols = m_circuits.symbolsUsed();
	m_data_base.queueCircuits();

		//Now that all are loaded we refresh content of the project.
	refresh();
	const qint64 refresh_ms = phase_timer.restart();

		//refresh() above resolved the folio report links for the first
		//time (refreshContents() -> initLink). The cable label pass at
		//the end of readCableXml() ran before that, while no element
		//knew its partners yet, so a core running through a report could
		//not be carried over there -- it was even cleared off the far
		//wire again. Run the pass once more now that the links exist:
		//it recomputes everything from the project as it now stands.
	CableManager::refreshLabels(this);

	if (m_chained_reports) {
		autoLinkReportElements();
	}

		//The wires placed their texts with the folios, before the strips
		//told which symbols are one terminal, and the bridges what they join
	if (m_joined_terminals_one_circuit || m_bridges_join_potential) {
		refreshPotentialTexts();
	}

	m_data_base.blockSignals(false);
	m_data_base.setUpdateBlocked(false);
	m_data_base.updateDB(xml_project);
	m_data_base.endPrefill(unloadedFolioCount() > 0);
		//The types wires take from the sources, once the database holds
		//the whole project: worked out earlier, during the load's event
		//processing, they would come from half-filled tables
	scheduleDerivedPotentialTypes();
		//The link rows now hold the partners on folios not built: a
		//symbol keeps no list of its own (QETZ-DB-FIRST stage 2a-3)
	for (Diagram *diagram : builtFolios())
		for (Element *element : diagram->elements())
			element->dropSavedLinks();
		//Saving may write the folios not built as they were read, when
		//building them would write the same: a file written by this
		//version, whose database rows came from it (toXml()). A .qet does
		//not say which program wrote it, and one with this version's
		//number can hold what a save rewrites (tst_freetextnonfinite,
		//tst_foliofreezeflags): only with QET_LAZY_SAVE_KEPT=1, until a
		//.qetz, whose manifest names its writer, does it
	m_kept_folios_trusted = qEnvironmentVariableIntValue("QET_LAZY_SAVE_KEPT") == 1
			&& unloadedFolioCount() > 0
			&& m_project_qet_version == QetVersion::currentVersion()
			&& m_data_base.rowsFromDocument();
	for (Diagram *diagram : std::as_const(m_diagrams_list))
		if (!diagram->isLoaded() && diagram->keptText().isEmpty())
			m_kept_folios_trusted = false;
	m_kept_parts_trusted = !m_container.folioParts().isEmpty() && unloadedFolioCount() > 0
			&& m_project_qet_version == QetVersion::currentVersion()
			&& m_data_base.rowsFromDocument()
			&& QetContainerDb::currentFormat(m_container.file(QStringLiteral("project.sqlite")));
	for (Diagram *diagram : std::as_const(m_diagrams_list))
		if (!diagram->isLoaded() && diagram->keptPart().isEmpty())
			m_kept_parts_trusted = false;
	m_kept_folios_stale = false;
	m_edited_since_open = false;
		//Reading the folios is no edit for an open revision to tick
	m_data_base.takeEditedFolios();
	m_data_base.takeEditedItems();
	m_folio_being_edited.clear();
	if (m_kept_folios_trusted || m_kept_parts_trusted)
		for (Diagram *diagram : std::as_const(m_diagrams_list))
			diagram->rememberHeader();
	if (qEnvironmentVariableIntValue("QET_LAZY_FOLIOS_TRACE") == 1)
		qWarning().noquote() << "lazy folios: opened with" << unloadedFolioCount() << "of" << m_diagrams_list.size() << "folios not built";
	if (qEnvironmentVariableIntValue("QET_CHECK_ELEMENT_INFO_STORE") == 1)
		qWarning().noquote() << "filled before building:" << m_data_base.prefillReport();
	const qint64 database_ms = phase_timer.elapsed();

	qInfo().nospace()
			<< "Project content built in "
			<< (elements_ms + diagrams_ms + strips_ms + cables_ms
				+ refresh_ms + database_ms) / 1000.0
			<< " seconds (elements collection " << elements_ms / 1000.0
			<< ", diagrams " << diagrams_ms / 1000.0
			<< ", terminal strips " << strips_ms / 1000.0
			<< ", cables " << cables_ms / 1000.0
			<< ", refresh " << refresh_ms / 1000.0
			<< ", database " << database_ms / 1000.0 << ")";

	m_state = Ok;
		//Not there yet while the constructor opens the file: it reads the
		//devices itself
	if (m_waiting_contacts) m_waiting_contacts->readDevices();
}

/**
	@brief QETProject::lazyFolios
	@see the declaration
*/
bool QETProject::lazyFolios()
{
	return qEnvironmentVariableIntValue("QET_EAGER_FOLIOS") != 1;
}

/**
	@return the folios of @p document, in the order of the file.
	Taken once: a QDomNodeList reads the whole document again for its size
	or an item after any change to the document, and both users of this list
	change it folio by folio.
*/
static QList<QDomElement> folioElements(const QDomDocument &document)
{
	const QDomNodeList nodes = document.elementsByTagName(QStringLiteral("diagram"));
	QList<QDomElement> folios;
	for (int i = 0, count = nodes.size() ; i < count ; ++i)
		folios << nodes.at(i).toElement();
	return folios;
}

/**
	@brief QETProject::fillDerivedUuids
	A file from an older QElectroTech has no folio uuids, and often no wire
	uuids: the project database cannot be filled from it, so every folio
	is built at once (projectDataBase::documentRefusal()), slowly. Write
	into @p xml_project the uuids building the folios gives them: a
	folio's from its place and title (Diagram::derivedUuid()), a wire's
	from the symbol and terminal uuids that name its ends
	(Diagram::fromXml()). They are saved from then on either way.
	A wire whose ends are named the older way, by a number each symbol's
	saved terminal carries, is named by the symbol's and the terminal's
	uuid instead, as its next save names it: the terminal is the one of
	the symbol's definition at the saved terminal's place, the last if
	several are there, as Element::fromXml() pairs them. A symbol with a
	saved terminal at no terminal's place (moved since:
	Element::matchMovedTerminals()), and a folio whose symbols number their
	terminals alike, are left to their folio. So are the wires of a
	project whose symbols lack uuids or share one: those are renewed when
	their folio is built.
	A symbol whose label follows a numbering scheme gets the scheme's id
	(formula_id) as linkElementsToElementAutoNums() gives a built one, and
	a text, picture, shape, dimension line or terminal strip plan saved
	without a uuid the one Diagram::fromXml() derives from its folio's.
*/
void QETProject::fillDerivedUuids(QDomDocument &xml_project)
{
	const QString project_title = xml_project.documentElement().attribute(QStringLiteral("title"));
	const QList<QDomElement> diagram_nodes = folioElements(xml_project);
	QList<QUuid> folios;
	const auto used = [&folios](const QUuid &uuid) { return folios.contains(uuid); };
	for (int i = 0 ; i < diagram_nodes.size() ; ++i) {
		QDomElement folio = diagram_nodes.at(i);
		const QUuid persisted(folio.attribute(QStringLiteral("uuid")));
		QUuid uuid = persisted;
		if (persisted.isNull())
			uuid = Diagram::derivedUuid(QStringLiteral("legacy"), project_title, i,
										folio.attribute(QStringLiteral("title")), used);
		else if (used(persisted))
			uuid = Diagram::derivedUuid(QStringLiteral("duplicate ") + persisted.toString(),
										project_title, i, folio.attribute(QStringLiteral("title")), used);
		if (uuid != persisted)
			folio.setAttribute(QStringLiteral("uuid"), uuid.toString());
		folios << uuid;

			//As Diagram::fromXml()'s settle_uuid, in its order
		QSet<QUuid> used;
		for (const auto &[list, item] : {std::pair{QStringLiteral("inputs"), QStringLiteral("input")},
										 std::pair{QStringLiteral("images"), QStringLiteral("image")},
										 std::pair{QStringLiteral("shapes"), QStringLiteral("shape")},
										 std::pair{QStringLiteral("dimensions"), QStringLiteral("dimension")},
										 std::pair{QStringLiteral("layout_boxes"), QStringLiteral("layout_box")},
										 std::pair{QStringLiteral("terminal_strip_items"), QStringLiteral("terminal_strip_item")}}) {
			int index = 0;
			for (QDomElement xml : QET::findInDomElement(folio, list, item)) {
				const QUuid saved(xml.attribute(QStringLiteral("uuid")));
				QUuid given = saved;
				if (saved.isNull() || used.contains(saved)) {
					given = QUuid::createUuidV5(uuid, QStringLiteral("%1\n%2\n%3")
												.arg(item).arg(index).arg(saved.toString()));
					xml.setAttribute(QStringLiteral("uuid"), given.toString());
				}
				used.insert(given);
				++index;
			}
		}
	}

		//The numbering scheme each symbol's label follows
	const QHash<QString, QStringList> titles_by_formula = elementAutoNumTitlesByFormula();
	QHash<QUuid, QString> title_cache;
	QHash<QString, QUuid> id_cache;
	const QString formula_id = QStringLiteral("formula_id");
	for (int i = 0 ; i < diagram_nodes.size() ; ++i)
		for (QDomElement element : QET::findInDomElement(diagram_nodes.at(i),
														  QStringLiteral("elements"), QStringLiteral("element"))) {
			if (!Element::valideXml(element))
				continue;
			QDomElement informations = element.firstChildElement(QStringLiteral("elementInformations"));
			DiagramContext information;
			information.fromXml(informations, QStringLiteral("elementInformation"));
			const auto id = elementAutoNumIdToLink(information, titles_by_formula, &title_cache, &id_cache);
			if (!id)
				continue;
			QDomElement before;
			for (QDomElement info = informations.firstChildElement(QStringLiteral("elementInformation")) ;
				 !info.isNull() ; ) {
				const QDomElement next = info.nextSiblingElement(QStringLiteral("elementInformation"));
				if (info.attribute(QStringLiteral("name")) == formula_id)
					informations.removeChild(info);
				else if (before.isNull() && info.attribute(QStringLiteral("name")) > formula_id)
					before = info;
				info = next;
			}
			if (id->isNull())
				continue;
			if (informations.isNull())
				informations = element.appendChild(
						xml_project.createElement(QStringLiteral("elementInformations"))).toElement();
			QDomElement info = xml_project.createElement(QStringLiteral("elementInformation"));
			info.setAttribute(QStringLiteral("show"), QStringLiteral("0"));
			info.setAttribute(QStringLiteral("name"), formula_id);
			info.appendChild(xml_project.createTextNode(id->toString()));
			informations.insertBefore(info, before);
		}

	QSet<QUuid> elements;
	for (int i = 0 ; i < diagram_nodes.size() ; ++i)
		for (QDomElement element : QET::findInDomElement(diagram_nodes.at(i),
														  QStringLiteral("elements"), QStringLiteral("element"))) {
			if (!Element::valideXml(element))
				continue;
			const QUuid uuid(element.attribute(QStringLiteral("uuid")));
			if (uuid.isNull() || elements.contains(uuid))
				return;
			elements.insert(uuid);
		}

		//Wire ends named the older way
	const QHash<QString, QDomElement> definitions = m_data_base.embeddedDefinitions();
	QHash<QString, QList<TerminalData *>> definition_terminals;
	const auto terminalsOf = [&](const QString &type) -> const QList<TerminalData *> & {
		auto known = definition_terminals.find(type);
		if (known != definition_terminals.end())
			return known.value();
		QList<TerminalData *> terminals;
		const QDomElement definition = definitions.value(type);
		for (QDomElement d = definition.firstChildElement(QStringLiteral("description")) ;
			 !d.isNull() ; d = d.nextSiblingElement(QStringLiteral("description")))
			for (QDomElement t = d.firstChildElement(QStringLiteral("terminal")) ;
				 !t.isNull() ; t = t.nextSiblingElement(QStringLiteral("terminal"))) {
				auto data = new TerminalData();
				if (data->fromXml(t) && !data->m_uuid.isNull()) terminals << data;
				else delete data;
			}
		return definition_terminals.insert(type, terminals).value();
	};
	for (int i = 0 ; i < diagram_nodes.size() ; ++i) {
		const QDomElement folio = diagram_nodes.at(i);
			//saved terminal number -> symbol uuid, terminal uuid
		QHash<int, std::pair<QString, QString>> ends;
		QSet<int> numbers;
		bool clash = false;
		for (QDomElement element : QET::findInDomElement(folio, QStringLiteral("elements"),
														  QStringLiteral("element"))) {
			if (!Element::valideXml(element))
				continue;
			QList<QDomElement> records;
			for (QDomElement record : QET::findInDomElement(element, QStringLiteral("terminals"),
															 QStringLiteral("terminal")))
				if (Terminal::valideXml(record)) records << record;
			for (const QDomElement &record : std::as_const(records)) {
				const int number = record.attribute(QStringLiteral("id")).toInt();
				clash = clash || numbers.contains(number);
				numbers.insert(number);
			}
			const QList<TerminalData *> &terminals = terminalsOf(element.attribute(QStringLiteral("type")));
			QHash<int, QString> paired;
			bool exact = !terminals.isEmpty();
			for (const QDomElement &record : std::as_const(records)) {
				const TerminalData *match = nullptr;
				for (const TerminalData *t : terminals) {
					QPointF dock = t->m_pos;
					switch (t->m_orientation) {
						case Qet::North: dock += QPointF(0, Terminal::terminalSize); break;
						case Qet::East : dock += QPointF(-Terminal::terminalSize, 0); break;
						case Qet::West : dock += QPointF(Terminal::terminalSize, 0); break;
						case Qet::South: dock += QPointF(0, -Terminal::terminalSize); break;
					}
					if (qFuzzyCompare(record.attribute(QStringLiteral("x")).toDouble(), dock.x())
						&& qFuzzyCompare(record.attribute(QStringLiteral("y")).toDouble(), dock.y())
						&& record.attribute(QStringLiteral("orientation")).toInt() == t->m_orientation)
						match = t;
				}
				exact = exact && match;
				if (!exact)
					break;
				paired.insert(record.attribute(QStringLiteral("id")).toInt(), match->m_uuid.toString());
			}
			if (!exact)
				continue;
			const QString uuid = QUuid(element.attribute(QStringLiteral("uuid"))).toString();
			for (auto it = paired.cbegin() ; it != paired.cend() ; ++it)
				ends.insert(it.key(), {uuid, it.value()});
		}
		if (clash)
			continue;
		for (QDomElement wire : QET::findInDomElement(folio, QStringLiteral("conductors"),
													   QStringLiteral("conductor"))) {
			if (wire.hasAttribute(QStringLiteral("element1")) || wire.hasAttribute(QStringLiteral("element2"))
					|| !Conductor::valideXml(wire))
				continue;
			const int one = wire.attribute(QStringLiteral("terminal1")).toInt();
			const int two = wire.attribute(QStringLiteral("terminal2")).toInt();
			if (!ends.contains(one) || !ends.contains(two))
				continue;
			wire.setAttribute(QStringLiteral("element1"), ends.value(one).first);
			wire.setAttribute(QStringLiteral("terminal1"), ends.value(one).second);
			wire.setAttribute(QStringLiteral("element2"), ends.value(two).first);
			wire.setAttribute(QStringLiteral("terminal2"), ends.value(two).second);
		}
	}
	for (const QList<TerminalData *> &terminals : std::as_const(definition_terminals))
		qDeleteAll(terminals);

		//As readDiagramsXml() does, before deriving any
	for (const QString &tag : {QStringLiteral("element"), QStringLiteral("conductor")}) {
		const QDomNodeList nodes = xml_project.elementsByTagName(tag);
		for (int i = 0; i < nodes.size(); ++i) {
			const QUuid saved(nodes.at(i).toElement().attribute(QStringLiteral("uuid")));
			if (!saved.isNull())
				m_saved_item_uuids.insert(saved);
		}
	}
	for (int i = 0 ; i < diagram_nodes.size() ; ++i)
		for (QDomElement wire : QET::findInDomElement(diagram_nodes.at(i),
													   QStringLiteral("conductors"), QStringLiteral("conductor"))) {
			if (!QUuid(wire.attribute(QStringLiteral("uuid"))).isNull() || !Conductor::valideXml(wire)
					|| !wire.hasAttribute(QStringLiteral("element1"))
					|| !wire.hasAttribute(QStringLiteral("element2")))
				continue;
			QStringList ends;
			for (const QString n : {QStringLiteral("1"), QStringLiteral("2")})
				ends << QUuid(wire.attribute(QStringLiteral("element") + n)).toString()
						+ QLatin1Char('/') + QUuid(wire.attribute(QStringLiteral("terminal") + n)).toString();
			ends.sort();
			wire.setAttribute(QStringLiteral("uuid"),
							  derivedItemUuid(QStringLiteral("conductor"), ends.join(QLatin1Char('\n'))).toString());
		}
}

/**
	@brief QETProject::renewSharedTableUuids
	Versions that did not give a copied table a uuid of its own saved two
	tables with one, and a .qetdb keeps one table per uuid. Write into
	@p xml_project a uuid of its own for each table but the first: a copied
	folio comes after its source, so a table naming the one before it still
	names the source. Derived from the folio's uuid, so the same file gives
	the same uuids on every open.
*/
void QETProject::renewSharedTableUuids(QDomDocument &xml_project)
{
	QSet<QUuid> used;
	for (const QDomElement &folio : folioElements(xml_project)) {
		const QUuid folio_uuid(folio.attribute(QStringLiteral("uuid")));
		for (QDomElement table : QETXML::subChild(folio, QStringLiteral("tables"),
												  QetGraphicsTableItem::xmlTagName())) {
			const QUuid saved(table.attribute(QStringLiteral("uuid")));
			if (saved.isNull()) continue;
			QUuid uuid = saved;
			for (int n = 0 ; used.contains(uuid) ; ++n)
				uuid = QUuid::createUuidV5(folio_uuid, QStringLiteral("table\n%1\n%2")
										   .arg(n).arg(saved.toString()));
			if (uuid != saved)
				table.setAttribute(QStringLiteral("uuid"), uuid.toString());
			used.insert(uuid);
		}
	}
}

/**
	@brief QETProject::readDiagramsXml
	Load the diagrams from the xml description of the project.
	Note a project can have 0 diagram
	@param xml_project
*/
void QETProject::readDiagramsXml(QDomDocument &xml_project)
{
#if TODO_LIST
#pragma message("@TODO try to solve a weird bug (dialog is black) since port to Qt5 with the DialogWaiting")
#endif
	//@TODO try to solve a weird bug (dialog is black) since port to Qt5 with the DialogWaiting
	//show DialogWaiting
	DialogWaiting *dlgWaiting = nullptr;
	if(DialogWaiting::hasInstance())
	{
		dlgWaiting = DialogWaiting::instance();
		dlgWaiting -> setModal(true);
		dlgWaiting -> show();
		dlgWaiting -> setTitle(tr("<p align=\"center\"><b>Opening the project "
					  "...</b><br/>Creation of sheets</p>"));
	}

	//Search the diagrams in the project
	const QList<QDomElement> diagram_nodes = folioElements(xml_project);

		//Every symbol and wire uuid the file already carries, on any folio,
		//before a folio derives one for an item saved without: see
		//derivedItemUuid().
	for (const QString &tag : {QStringLiteral("element"), QStringLiteral("conductor")}) {
		const QDomNodeList nodes = xml_project.elementsByTagName(tag);
		for (int i = 0; i < nodes.size(); ++i) {
			const QUuid saved(nodes.at(i).toElement().attribute(QStringLiteral("uuid")));
			if (!saved.isNull())
				m_saved_item_uuids.insert(saved);
		}
	}

		//Symbols sharing a uuid (copies made by older versions, F100): the
		//project database, links and wires name a symbol by its uuid, so
		//each copy but one gets its own (renewedSharedUuid()). The copy
		//that keeps it is the first one linked to another symbol (a
		//partner's link names the uuid), else the first. The folios with
		//a copy to renew are built now, also with lazy folios, so the
		//whole project has one uuid per symbol from the start.
	m_shared_uuid_keepers.clear();
	QSet<int> build_now;
	{
		QHash<QUuid, QList<std::tuple<int, int, bool>>> copies;
		for (int i = 0 ; i < diagram_nodes.length() ; ++i) {
			const QDomElement elements = diagram_nodes.at(i)
					.firstChildElement(QStringLiteral("elements"));
			QHash<QUuid, int> ordinal;
			for (QDomElement e = elements.firstChildElement(QStringLiteral("element"));
				 !e.isNull() ; e = e.nextSiblingElement(QStringLiteral("element"))) {
				const QUuid uuid(e.attribute(QStringLiteral("uuid")));
				if (uuid.isNull()) continue;
				const bool linked = !e.firstChildElement(QStringLiteral("links_uuids"))
						.firstChildElement(QStringLiteral("link_uuid")).isNull();
				copies[uuid].append({i, ordinal[uuid]++, linked});
			}
		}
		for (auto it = copies.cbegin() ; it != copies.cend() ; ++it) {
			if (it.value().size() < 2) continue;
			auto keeper = it.value().first();
			for (const auto &copy : it.value())
				if (std::get<2>(copy)) { keeper = copy; break; }
			m_shared_uuid_keepers.insert(it.key(), {std::get<0>(keeper), std::get<1>(keeper)});
			for (const auto &copy : it.value())
				if (copy != keeper) build_now.insert(std::get<0>(copy));
		}
	}

	if(dlgWaiting)
		dlgWaiting->setProgressBarRange(0, diagram_nodes.length()*3);

		//Where each line of the file starts, for a folio's text: lines
		//[its start, the next element's start) (QETProject::toXml())
	QList<qsizetype> line_starts;
	if (m_lazy_open && !m_opened_content.isEmpty()) {
		line_starts << 0;
		for (qsizetype i = 0 ; i < m_opened_content.size() ; ++i)
			if (m_opened_content.at(i) == '\n') line_starts << i + 1;
	}
	auto folio_text = [this, &line_starts](const QDomElement &folio) {
		const int first = folio.lineNumber();
		const QDomElement next = folio.nextSiblingElement();
		int last = next.isNull() ? -1 : next.lineNumber();
		if (last < 0) {
				//The last folio: up to the project's closing tag
			const qsizetype end = m_opened_content.lastIndexOf("</project>");
			last = end < 0 ? -1 : int(std::upper_bound(line_starts.cbegin(), line_starts.cend(), end)
									  - line_starts.cbegin());
		}
		if (first < 1 || last <= first || last > line_starts.size()) {
			return QByteArray();
		}
		const QByteArray text = m_opened_content.mid(line_starts.at(first - 1),
													 line_starts.at(last - 1) - line_starts.at(first - 1));
			//One folio, whole: else it is built to be saved
		const QByteArray trimmed = text.trimmed();
		if (!trimmed.startsWith("<diagram ") || text.count("<diagram ") != 1
				|| !(trimmed.endsWith("</diagram>") || (trimmed.endsWith("/>") && !text.contains("</diagram>")))) {
			return QByteArray();
		}
		return text;
	};

	m_reading_folios = true;
	m_reading_autonum_folio = false;
	for (int i = 0 ; i < diagram_nodes.length() ; ++ i)
	{
		if(dlgWaiting)
			dlgWaiting->setProgressBar(i+1);

		QDomElement diagram_xml_element = diagram_nodes.at(i);
		auto diagram = new Diagram(this);
		m_diagrams_list << diagram;

		connect(&diagram->border_and_titleblock, &BorderTitleBlock::needFolioData,
				this, &QETProject::updateDiagramsFolioData);
		connect(diagram, &Diagram::usedTitleBlockTemplateChanged,
				this, &QETProject::usedTitleBlockTemplateChanged);

		m_deferring_folios = m_lazy_open && !build_now.contains(i);
		diagram->initFromXml(diagram_xml_element);
		m_deferring_folios = false;
		if (!diagram->isLoaded() && !line_starts.isEmpty())
			diagram->setKeptText(folio_text(diagram_xml_element));
		if (!diagram->isLoaded() && m_container.folioParts().size() == diagram_nodes.length())
			diagram->setKeptPart(m_container.folioParts().at(i));
		m_data_base.placeFolio(diagram);
		if(dlgWaiting)
			dlgWaiting->setDetail(diagram->title());
	}

	m_reading_folios = false;
	m_shared_uuid_keepers.clear();
	updateDiagramsFolioData();

		//Initialise links between elements in this project
		//and refresh the text of conductor
	if(dlgWaiting)
	{
		dlgWaiting->setTitle( tr("<p align=\"center\"><b>Opening the project "
								 "...</b><br/>Setting up cross references</p>"));
	}
}

/**
	@brief QETProject::readElementsCollectionXml
	Load the diagrams from the xml description of the project
	@param xml_project : the xml description of the project
*/
void QETProject::readElementsCollectionXml(QDomDocument &xml_project)
{
		//Get the embedded elements collection of the project
	QDomNodeList collection_roots = xml_project.elementsByTagName(QStringLiteral("collection"));
	QDomElement collection_root;

	if (!collection_roots.isEmpty())
	{
			//Only the first found collection is take
		collection_root = collection_roots.at(0).toElement();
	}
		//Make an empty collection
	if (collection_root.isNull())  {
		m_elements_collection = new XmlElementCollection(this);
	}
		//Read the collection
	else {
		m_elements_collection = new XmlElementCollection(collection_root, this);
	}
}

/**
	@brief QETProject::readProjectPropertiesXml
	Load project properties from the XML description of the project
	@param xml_project : the xml description of the project
*/
void QETProject::readProjectPropertiesXml(QDomDocument &xml_project)
{
	for (const auto &dom_elmt : QET::findInDomElement(xml_project.documentElement(), QStringLiteral("properties")))
		m_project_properties.fromXml(dom_elmt);
	refreshScaleCache();
}

/**
	@brief QETProject::readUsageXml
	Load the local, non-transmitted usage tracking (time spent on this
	project) from the XML description of the project.
	@param xml_project : the xml description of the project
*/
void QETProject::readUsageXml(QDomDocument &xml_project)
{
	m_project_properties_handler.usageTracker().fromXml(xml_project.documentElement());
}

/**
	@brief QETProject::readWireHopsXml
	Read the <wire_crossings> element of the project, if any.
	A project without it draws no hop.
	@param xml_project : the xml description of the project
*/
void QETProject::readWireHopsXml(QDomDocument &xml_project)
{
	const QDomElement crossings = xml_project.documentElement()
			.firstChildElement(QStringLiteral("wire_crossings"));
	m_wire_hops = crossings.isNull()
			? WireHops::Mode::None
			: WireHops::fromString(crossings.attribute(QStringLiteral("hop")));
}

/**
	@brief QETProject::readAutoConductorXml
	Read the <auto_conductor> element of the project, if any.
	A project without it keeps the automatic creation of conductors on.
	@param xml_project : the xml description of the project
*/
void QETProject::readAutoConductorXml(QDomDocument &xml_project)
{
	const QDomElement auto_conductor = xml_project.documentElement()
			.firstChildElement(QStringLiteral("auto_conductor"));
	m_auto_conductor = auto_conductor.isNull()
			|| auto_conductor.attribute(QStringLiteral("enabled"), QStringLiteral("1")) != QLatin1String("0");
}

/**
	@brief QETProject::readOriginXml
	Read the <style> element and "origin" attribute of the project, if any.
	A project without it draws origin top-left.
	@param xml_project : the xml description of the project
*/
void QETProject::readOriginXml(QDomDocument& xml_project)
{
	const QDomElement style =
		xml_project.documentElement().firstChildElement(
			QStringLiteral("cell_origin"));
	m_origin = style.isNull() 
		    ? ProjectOrigin::Mode::TopLeft 
			: ProjectOrigin::fromString(style.attribute(QStringLiteral("corner")));
}

/**
	@brief QETProject::readSymbolTextsXml
	Read the <symbol_texts> element of the project, if any. A project
	without it was saved before the setting existed, or with it off, and
	keeps the texts of its turned symbols turned.
	@param xml_project : the xml description of the project
*/
void QETProject::readSymbolTextsXml(QDomDocument &xml_project)
{
	const QDomElement texts = xml_project.documentElement()
			.firstChildElement(QStringLiteral("symbol_texts"));
	m_upright_symbol_texts = !texts.isNull()
			&& texts.attribute(QStringLiteral("upright")) == QLatin1String("true");
}

/**
	@brief QETProject::readDesignationSideXml
	Read the <designation_side> element of the project, if any. A project
	without it was saved before the setting existed, or with it off.
	@param xml_project : the xml description of the project
*/
void QETProject::readDesignationSideXml(QDomDocument &xml_project)
{
	const QDomElement side = xml_project.documentElement()
			.firstChildElement(QStringLiteral("designation_side"));
	m_designation_left_or_above = !side.isNull()
			&& side.attribute(QStringLiteral("on_placing")) == QLatin1String("left_or_above");
}

/**
	@brief QETProject::readContactDirectionXml
	Read the <contact_direction> element of the project, if any. A
	project without it was saved before the setting existed, or with it
	off.
	@param xml_project : the xml description of the project
*/
void QETProject::readContactDirectionXml(QDomDocument &xml_project)
{
	const QDomElement contacts = xml_project.documentElement()
			.firstChildElement(QStringLiteral("contact_direction"));
	m_contacts_iec_way = !contacts.isNull()
			&& contacts.attribute(QStringLiteral("on_placing")) == QLatin1String("iec");
}

/**
	@brief QETProject::readPlantLocationXml
	Read the <plant_location> element of the project, if any. A project
	without it was saved before the setting existed, or with it off: its
	%{plant} and %{location} give a symbol's own values only.
	@param xml_project : the xml description of the project
*/
void QETProject::readPlantLocationXml(QDomDocument &xml_project)
{
	const QDomElement place = xml_project.documentElement()
			.firstChildElement(QStringLiteral("plant_location"));
	m_plant_location_inherited = !place.isNull()
			&& place.attribute(QStringLiteral("inherited")) == QLatin1String("true");
}

/**
	@brief QETProject::readWireShapesXml
	Read the <wire_shapes> element of the project, if any. A project
	without it was saved before the setting existed, or with it off: its
	wires routed automatically are saved as their two ends only.
	@param xml_project : the xml description of the project
*/
void QETProject::readWireShapesXml(QDomDocument &xml_project)
{
	const QDomElement shapes = xml_project.documentElement()
			.firstChildElement(QStringLiteral("wire_shapes"));
	m_keep_wire_shapes = !shapes.isNull()
			&& shapes.attribute(QStringLiteral("kept")) == QLatin1String("true");
}

/**
	@brief QETProject::readWireEndsXml
	Read the <wire_ends> element of the project, if any. A project without
	it was saved before the setting existed, or with it off: its wires
	routed automatically run straight out of each terminal first.
	@param xml_project : the xml description of the project
*/
void QETProject::readWireEndsXml(QDomDocument &xml_project)
{
	const QDomElement ends = xml_project.documentElement()
			.firstChildElement(QStringLiteral("wire_ends"));
	m_wires_turn_at_terminals = !ends.isNull()
			&& ends.attribute(QStringLiteral("turn_at_terminal")) == QLatin1String("true");
}

/**
	@brief QETProject::readWireRoutesXml
	Read the <wire_routes> element of the project, if any. A project
	without it was saved before the setting existed, or with it off.
	@param xml_project : the xml description of the project
*/
void QETProject::readWireRoutesXml(QDomDocument &xml_project)
{
	const QDomElement routes = xml_project.documentElement()
			.firstChildElement(QStringLiteral("wire_routes"));
	m_keep_wire_routes = !routes.isNull()
			&& routes.attribute(QStringLiteral("kept")) == QLatin1String("true");
}

/**
	@brief QETProject::readDesignationDisplayXml
	Read the <designation_display> element of the project, if any. A
	project without it was saved before the setting existed, or with the
	label only, and its symbols show their label only.
	@param xml_project : the xml description of the project
*/
void QETProject::readDesignationDisplayXml(QDomDocument &xml_project)
{
	const QString shown = xml_project.documentElement()
			.firstChildElement(QStringLiteral("designation_display"))
			.attribute(QStringLiteral("shown"));
	if (shown == QLatin1String("full")) {
		m_designation_display = DesignationDisplay::Full;
	} else if (shown == QLatin1String("short")) {
		m_designation_display = DesignationDisplay::Short;
	} else {
		m_designation_display = DesignationDisplay::Label;
	}
}

/**
	@brief QETProject::readDeviceTypeRulesXml
	Read the <devicetype_rules> element of the project, if any: a project
	without it does not follow the device types (followDeviceTypes()).
	@param xml_project : the xml description of the project
*/
void QETProject::readDeviceTypeRulesXml(QDomDocument &xml_project)
{
	const QDomElement rules = xml_project.documentElement()
			.firstChildElement(QStringLiteral("devicetype_rules"));
	m_follow_device_types = !rules.isNull()
			&& rules.attribute(QStringLiteral("follow")) == QLatin1String("true");
}

/**
	@brief QETProject::readContactIdsXml
	Read the <contact_ids> element of the project, if any: in a project
	without it a contact keeps no ID (contactsFollowId()).
	@param xml_project : the xml description of the project
*/
void QETProject::readContactIdsXml(QDomDocument &xml_project)
{
	m_contacts_follow_id = xml_project.documentElement()
			.firstChildElement(QStringLiteral("contact_ids"))
			.attribute(QStringLiteral("follow")) == QLatin1String("true");
}

/**
	@brief QETProject::readTerminalLabelSplitXml
	Read the <terminal_labelling> element of the project, if any. A
	project without it was saved before the setting existed, or with it
	off, and draws the whole label of each terminal in one field.
	@param xml_project : the xml description of the project
*/
void QETProject::readTerminalLabelSplitXml(QDomDocument &xml_project)
{
	const QDomElement labelling = xml_project.documentElement()
			.firstChildElement(QStringLiteral("terminal_labelling"));
	m_terminal_label_split = !labelling.isNull()
			&& labelling.attribute(QStringLiteral("split")) == QLatin1String("true");
	m_terminals_number_only = !labelling.isNull()
			&& labelling.attribute(QStringLiteral("number_only")) == QLatin1String("true");
}

/**
	@brief QETProject::readWiringRulesXml
	Read the <wiring_rules> element of the project, if any.
	A project without it sets no rule.
	@param xml_project : the xml description of the project
*/
void QETProject::readWiringRulesXml(QDomDocument &xml_project)
{
	m_wiring_rules = WiringRules::fromXml(xml_project.documentElement());
}

/**
	@brief QETProject::readDefaultPropertiesXml
	load default properties for new diagram, found in the xml of this project
	or by default find in the QElectroTech global conf
	@param xml_project : the xml description of the project
*/
void QETProject::readDefaultPropertiesXml(QDomDocument &xml_project)
{
		// Find xml element where is stored properties for new diagram
	QDomNodeList newdiagrams_nodes = xml_project.elementsByTagName(QStringLiteral("newdiagrams"));
	if (newdiagrams_nodes.isEmpty()) return;

	QDomElement newdiagrams_elmt = newdiagrams_nodes.at(0).toElement();
	m_terminal_strip_labels = newdiagrams_elmt.firstChildElement(QStringLiteral("terminal_strip_labels"))
			.attribute(QStringLiteral("at_first_terminal")) == QLatin1String("true");
	m_terminal_strip_bridges = newdiagrams_elmt.firstChildElement(QStringLiteral("terminal_strip_bridges"))
			.attribute(QStringLiteral("between_terminals")) == QLatin1String("true");
	m_bridges_join_potential = newdiagrams_elmt.firstChildElement(QStringLiteral("bridge_potential"))
			.attribute(QStringLiteral("join")) == QLatin1String("true");
	m_terminals_join_by_label =
			newdiagrams_elmt.firstChildElement(QStringLiteral("terminal_join"))
			.attribute(QStringLiteral("by_label")) == QLatin1String("true");
	m_terminal_sides =
			newdiagrams_elmt.firstChildElement(QStringLiteral("terminal_sides"))
			.attribute(QStringLiteral("used")) == QLatin1String("true");
	m_joined_terminals_one_circuit =
			newdiagrams_elmt.firstChildElement(QStringLiteral("terminal_join"))
			.attribute(QStringLiteral("one_circuit")) == QLatin1String("true");

		// By default, use value find in the global conf of QElectroTech
	default_border_properties_	   = BorderProperties::    defaultProperties();
	default_titleblock_properties_ = TitleBlockProperties::defaultProperties();
	default_conductor_properties_  = ConductorProperties:: defaultProperties();
	m_default_report_properties	   = ReportProperties::    defaultProperties();
	m_default_xref_properties	   = XRefProperties::      defaultProperties();

		//Read values indicate in project
	QDomElement border_elmt, titleblock_elmt, conductors_elmt, report_elmt, xref_elmt, conds_autonums, folio_autonums, element_autonums, cable_autonums, guides_elmt;

	for (QDomNode child = newdiagrams_elmt.firstChild() ; !child.isNull() ; child = child.nextSibling())
	{
		QDomElement child_elmt = child.toElement();
		if (child_elmt.isNull()) continue;

		if (child_elmt.tagName() == QLatin1String("border"))
			border_elmt = child_elmt;
		else if (child_elmt.tagName() == QLatin1String("inset"))
			titleblock_elmt = child_elmt;
		else if (child_elmt.tagName() == QLatin1String("conductors"))
			conductors_elmt = child_elmt;
		else if (child_elmt.tagName() == QLatin1String("report"))
			report_elmt = child_elmt;
		else if (child_elmt.tagName() == QLatin1String("xrefs"))
			xref_elmt = child_elmt;
		else if (child_elmt.tagName() == QLatin1String("conductors_autonums"))
			conds_autonums = child_elmt;
		else if (child_elmt.tagName()== QLatin1String("folio_autonums"))
			folio_autonums = child_elmt;
		else if (child_elmt.tagName()== QLatin1String("element_autonums"))
			element_autonums = child_elmt;
		else if (child_elmt.tagName()== QLatin1String("cable_autonums"))
			cable_autonums = child_elmt;
		else if (child_elmt.tagName() == QLatin1String("guides"))
			guides_elmt = child_elmt;
	}

		// size, titleblock, conductor, report, conductor autonum, folio autonum, element autonum
	if (!border_elmt.isNull())	   default_border_properties_.fromXml(border_elmt);
	if (!titleblock_elmt.isNull()) default_titleblock_properties_.fromXml(titleblock_elmt);
	if (!conductors_elmt.isNull()) default_conductor_properties_.fromXml(conductors_elmt);
	if (!report_elmt.isNull())	   setDefaultReportProperties(report_elmt.attribute(QStringLiteral("label")));
	if (!xref_elmt.isNull())
	{
		for (const auto &elmt : QET::findInDomElement(xref_elmt, QStringLiteral("xref")))
		{
			XRefProperties xrp;
			xrp.fromXml(elmt);
			m_default_xref_properties.insert(elmt.attribute(QStringLiteral("type")), xrp);
		}
	}
		//The numbering read here goes to the project database, its only
		//home (QETZ-DB-FIRST stage 2b-3), in one go once it is all read
	QHash<QString, NumerotationContext> conductor_autonum = conductorAutoNum();
	QHash<QString, NumerotationContext> folio_autonum = folioAutoNum();
	QHash<QString, NumerotationContext> element_autonum = elementAutoNum();
	QHash<QString, QUuid> element_autonum_id;
	for (auto it = element_autonum.cbegin() ; it != element_autonum.cend() ; ++it) {
		element_autonum_id.insert(it.key(), elementAutoNumId(it.key()));
	}
	QHash<QString, NumerotationContext> cable_autonum = cableAutoNum();
	projectDataBase::Numbering numbering;
	numbering.current_conductor = conductorCurrentAutoNum();
	numbering.current_element = elementCurrentAutoNum();
	numbering.current_cable = cableCurrentAutoNum();
	numbering.freeze_new_conductors = isFreezeNewConductors();
	numbering.freeze_new_elements = isFreezeNewElements();
	numbering.auto_break_conductors = autoBreakConductor();
	numbering.live_auto_connect = liveAutoConnect();
	numbering.cable_x_axis_first = cableXAxisFirst();
	numbering.cable_ask_numbering = cableAskNumbering();
	auto element_title = [&element_autonum_id](const QUuid &id) {
		return id.isNull() ? QString() : element_autonum_id.key(id);
	};

	if (!conds_autonums.isNull())
	{
		numbering.current_conductor = conds_autonums.attribute(QStringLiteral("current_autonum"));
		numbering.freeze_new_conductors = conds_autonums.attribute(QStringLiteral("freeze_new_conductors")) == QLatin1String("true");
		numbering.auto_break_conductors = conds_autonums.attribute(QStringLiteral("auto_break_conductors")) == QLatin1String("true");
		numbering.live_auto_connect = conds_autonums.attribute(QStringLiteral("live_auto_connect")) == QLatin1String("true");
		for (auto elmt : QET::findInDomElement(conds_autonums, QStringLiteral("conductor_autonum")))
		{
			NumerotationContext nc;
			nc.fromXml(elmt);
			conductor_autonum.insert(elmt.attribute("title"), nc);
		}
	}
	if (!folio_autonums.isNull())
	{
		for (auto elmt : QET::findInDomElement(folio_autonums, QStringLiteral("folio_autonum")))
		{
			NumerotationContext nc;
			nc.fromXml(elmt);
			folio_autonum.insert(elmt.attribute(QStringLiteral("title")), nc);
		}
	}
	if (!element_autonums.isNull())
	{
		numbering.current_element = element_autonums.attribute(QStringLiteral("current_autonum"));
		numbering.freeze_new_elements = element_autonums.attribute(QStringLiteral("freeze_new_elements")) == QLatin1String("true");
		for (auto elmt : QET::findInDomElement(element_autonums, QStringLiteral("element_autonum")))
		{
			NumerotationContext nc;
			nc.fromXml(elmt);
			const QString title = elmt.attribute(QStringLiteral("title"));
			QUuid id(elmt.attribute(QStringLiteral("id")));
			if (id.isNull() || !element_title(id).isEmpty()) {
					//Saved before schemes had an id: derive one, the
					//same on every load of the file.
				m_legacy_element_autonums = true;
					//Of this project: another project may have a numbering of the
					//same name, which is not the same numbering
				id = derivedItemUuid(QStringLiteral("element_autonum"),
									 m_uuid.toString() + QLatin1Char('\n') + title);
			}
			element_autonum.insert(title, nc);
			element_autonum_id.insert(title, id);
		}
			//The id is authoritative, the title is kept for older versions
		const QString current_title = element_title(
					QUuid(element_autonums.attribute(QStringLiteral("current_autonum_id"))));
		if (!current_title.isEmpty()) {
			numbering.current_element = current_title;
		}
	}
	if (!cable_autonums.isNull())
	{
		numbering.current_cable = cable_autonums.attribute(QStringLiteral("current_autonum"));
			//Which axis the cables are numbered along. A file written
			//before this existed has no say in it and stays with the
			//axis the terminals have always started from.
		numbering.cable_x_axis_first = cable_autonums.attribute(
			QStringLiteral("axis_priority"), QStringLiteral("x"))
			!= QLatin1String("y");
			//Whether the numbering question was already answered with
			//no in this project. A file which does not hold the answer
			//yet asks again rather than staying silent: it is his own
			//answer per project which is kept, not a default saying no.
		numbering.cable_ask_numbering = cable_autonums.attribute(
			QStringLiteral("ask_numbering_rule"), QStringLiteral("true"))
			!= QLatin1String("false");
		for (auto elmt : QET::findInDomElement(cable_autonums, QStringLiteral("cable_autonum")))
		{
			NumerotationContext nc;
			nc.fromXml(elmt);
			if (elmt.attribute(QStringLiteral("title")).isEmpty()) continue;
			cable_autonum.insert(elmt.attribute(QStringLiteral("title")), nc);
		}
			//A file written by hand, or written before this rule existed,
			//may name a rule which is not in the list: the numbering must
			//never be left pointing at something which is not there.
		if (!cable_autonum.contains(numbering.current_cable)) {
			numbering.current_cable = cable_autonum.isEmpty()
					? QString() : cable_autonum.keys().first();
		}
	}
	auto add = [&numbering](const QString &kind, const QHash<QString, NumerotationContext> &schemes,
							const QHash<QString, QUuid> &ids) {
		for (auto it = schemes.cbegin() ; it != schemes.cend() ; ++it)
			numbering.schemes << projectDataBase::NumberingScheme{kind, it.key(), ids.value(it.key()), it.value()};
	};
	add(QStringLiteral("conductor"), conductor_autonum, {});
	add(QStringLiteral("folio"), folio_autonum, {});
	add(QStringLiteral("element"), element_autonum, element_autonum_id);
	add(QStringLiteral("cable"), cable_autonum, {});
	m_data_base.setNumbering(numbering);

	// Read guides from XML (if missing, e.g. in old projects, list stays empty)
	m_default_guides.clear();

	if (!guides_elmt.isNull()) {
		for (auto elmt : QET::findInDomElement(guides_elmt, QStringLiteral("guide"))) {
			GuideProperties g;
			g.orientation = elmt.attribute(QStringLiteral("orientation"), QStringLiteral("0")).toInt();
			g.position = elmt.attribute(QStringLiteral("position"), QStringLiteral("0.0")).toDouble();
			g.color = QColor(elmt.attribute(QStringLiteral("color"), QStringLiteral("#ff0000")));
			m_default_guides.append(g);
		}
	}
}

/**
 * @brief QETProject::readTerminalStripXml
 * Read the terminal strips of this project
 * @param xml_project
 */
void QETProject::readTerminalStripXml(const QDomDocument &xml_project)
{
	auto xml_elmt = xml_project.documentElement();
	auto xml_strips = xml_elmt.firstChildElement(QStringLiteral("terminal_strips"));
	if (!xml_strips.isNull())
	{
		for (auto xml_strip : QETXML::findInDomElement(xml_strips, TerminalStrip::xmlTagName()))
		{
			auto terminal_strip = new TerminalStrip(this);
			terminal_strip->fromXml(xml_strip);
			addTerminalStrip(terminal_strip);
		}
			//A strip reads its terminals before its bridges: the labels
			//and bridges of the folios built so far are worked out again
			//with the bridges known
		for (Diagram *diagram : builtFolios())
			TerminalStripLabels::refresh(diagram);
	}
}

/**
 * @brief QETProject::readCableXml
 * Read the cables of the project, and draw a section for each of them on
 * the folio it belongs to.
 *
 * The diagrams have already been read at this point, which is what makes
 * it possible to put the sections back where they were: a folio is
 * identified by its uuid, so reordering or renumbering pages never moves
 * a cable onto the wrong one.
 * @param xml_project
 */
void QETProject::readCableXml(const QDomDocument &xml_project)
{
	auto xml_elmt = xml_project.documentElement();
	auto xml_cables = xml_elmt.firstChildElement(QStringLiteral("cables"));
	if (xml_cables.isNull()) return;

	for (auto xml_cable = xml_cables.firstChildElement(QStringLiteral("cable"));
		 !xml_cable.isNull();
		 xml_cable = xml_cable.nextSiblingElement(QStringLiteral("cable")))
	{
		auto cable = new Cable(this);
		cable->fromXml(xml_cable);
		addCable(cable);

		for (const CablePartData &part_data : cable->parts())
		{
			Diagram *diagram = diagramByUuid(part_data.diagram);
			if (!diagram)
			{
					//The folio this section was drawn on has been removed:
					//the section goes with it, and so do the cores which
					//were only ever shown on it.
				cable->removePart(part_data.uuid);
				continue;
			}

			auto part = new CablePart(part_data);
			part->setCable(cable);
			diagram->addItem(part);
		}
	}

		//The file holds the generated cable field of every conductor as
		//well as the cables themselves; working it out again here makes
		//sure the two agree even if a file was edited by hand.
	CableManager::refreshLabels(this);
}

/**
 * @brief QETProject::readBridgeXml
 * Read the bridges of the project, and draw a section for each of them
 * on the folio it belongs to -- the same rule as the cables: a folio is
 * identified by its uuid, so reordering or renumbering pages never
 * moves a bridge onto the wrong one.
 * @param xml_project
 */
void QETProject::readBridgeXml(const QDomDocument &xml_project)
{
	auto xml_elmt = xml_project.documentElement();
	auto xml_bridges = xml_elmt.firstChildElement(QStringLiteral("bridges"));
	if (xml_bridges.isNull()) return;

	for (auto xml_bridge = xml_bridges.firstChildElement(Bridge::xmlTagName());
		 !xml_bridge.isNull();
		 xml_bridge = xml_bridge.nextSiblingElement(Bridge::xmlTagName()))
	{
		auto bridge = new Bridge(this);
		bridge->fromXml(xml_bridge);
		addBridge(bridge);

		for (const BridgePartData &part_data : bridge->parts())
		{
			Diagram *diagram = diagramByUuid(part_data.diagram);
			if (!diagram)
			{
					//The folio this section was drawn on has been removed:
					//the section goes with it.
				bridge->removePart(part_data.uuid);
				continue;
			}

			auto part = new BridgePart(part_data);
			part->setBridge(bridge);
			diagram->addItem(part);
		}
	}
}

/**
	Export project properties under the \a xml_element XML element.
*/
void QETProject::writeProjectPropertiesXml(QDomElement &xml_element) {
	m_project_properties.toXml(xml_element);
}

/**
	@brief QETProject::writeUsageXml
	Export the local, non-transmitted usage tracking (time spent on this
	project) as a <usage> child of \a xml_element.
*/
void QETProject::writeUsageXml(QDomElement &xml_element) {
	m_project_properties_handler.usageTracker().toXml(xml_element);
}

/**
	@brief QETProject::writeWireHopsXml
	Export which wire of a crossing hops as a <wire_crossings> child of
	\a xml_element. Written only when hops are on, so a project that never
	used them saves exactly as before.
*/
void QETProject::writeWireHopsXml(QDomElement &xml_element)
{
	if (m_wire_hops == WireHops::Mode::None) {
		return;
	}
	QDomElement crossings = xml_element.ownerDocument()
			.createElement(QStringLiteral("wire_crossings"));
	crossings.setAttribute(QStringLiteral("hop"), WireHops::toString(m_wire_hops));
	xml_element.appendChild(crossings);
}

/**
	@brief QETProject::writeAutoConductorXml
	Export the automatic creation of conductors as an <auto_conductor> child
	of \a xml_element. Written only when it is off, so a project that never
	turned it off saves exactly as before.
*/
void QETProject::writeAutoConductorXml(QDomElement &xml_element)
{
	if (m_auto_conductor) {
		return;
	}
	QDomElement auto_conductor = xml_element.ownerDocument()
			.createElement(QStringLiteral("auto_conductor"));
	auto_conductor.setAttribute(QStringLiteral("enabled"), QStringLiteral("0"));
	xml_element.appendChild(auto_conductor);
}

/**
	@brief QETProject::writeOriginXml
	Export information regarding which corner is used as the origin (the reference
	point for the coordinate system) as a child `<style>` element within
	`xml_element`. This data is recorded only if a setting other than "Top-left" is
	selected; consequently, for projects where this feature has never been used,
	nothing will change.
*/
void QETProject::writeOriginXml(QDomElement& xml_element)
{
	if (m_origin == ProjectOrigin::Mode::TopLeft){
		return; 
	}
	QDomElement style = xml_element.ownerDocument().createElement(
		QStringLiteral("cell_origin"));
	style.setAttribute(
		QStringLiteral("corner"),
		ProjectOrigin::toString(m_origin));
	xml_element.appendChild(style);
}

/**
	@brief QETProject::setLanguages
	Set the texts in other languages and the language the folios are shown
	in, and redraw the folios built.
	@param languages
*/
void QETProject::setLanguages(const ProjectLanguages &languages)
{
	if (languages == m_languages) {
		return;
	}
	m_languages = languages;
	storeSettings();
	setModified(true);
	for (Diagram *diagram : folios()) {
		diagram->update();
	}
}

/**
	@brief QETProject::translatableTexts
	@return the texts drawn in the project that are words (not references or
	values), read from the project database
*/
QStringList QETProject::translatableTexts()
{
		//Independent texts, the texts typed into a symbol's text, and the
		//words symbols carry (comment, function, description)
	static const QString sql = QStringLiteral(
			"SELECT text FROM independent_text "
			"UNION SELECT value FROM element_text_value "
			"WHERE name = '#text' AND section LIKE 'dynamic_texts/dynamic_elmt_text%/text' "
			"UNION SELECT value FROM element_information "
			"WHERE name IN ('comment', 'function', 'description', 'designation')");
	QSet<QString> found;
	const auto collect = [&found](const QString &text) {
		if (ProjectLanguages::isTranslatable(text)) {
			found.insert(text);
		}
	};
	QSqlQuery query = m_data_base.newQuery(sql);
	while (query.next()) {
		collect(query.value(0).toString());
	}
		//The title block of each folio: its title and additional fields
	for (Diagram *diagram : folios()) {
		const TitleBlockProperties title_block = diagram->border_and_titleblock.exportTitleBlock();
		collect(title_block.title);
		for (const QString &key : title_block.context.keys()) {
			collect(title_block.context[key].toString());
		}
	}
		//The fields of the project, which the title blocks can show
	const DiagramContext properties = projectProperties();
	for (const QString &key : properties.keys()) {
		collect(properties[key].toString());
	}
	QStringList result(found.cbegin(), found.cend());
	result.sort();
	return result;
}

/**
	@brief QETProject::readLanguagesXml
	Read the <languages> element of the project, if any. A project without
	it is shown as drawn.
	@param xml_project : the xml description of the project
*/
void QETProject::readLanguagesXml(QDomDocument &xml_project)
{
	m_languages = ProjectLanguages::fromXml(xml_project.documentElement()
			.firstChildElement(QStringLiteral("languages")));
}

/**
	@brief QETProject::writeLanguagesXml
	Write the <languages> element, only when the project has any.
	@param xml_element : the <project> element
*/
void QETProject::writeLanguagesXml(QDomElement &xml_element)
{
	if (m_languages.isEmpty()) {
		return;
	}
	QDomDocument document = xml_element.ownerDocument();
	xml_element.appendChild(m_languages.toXml(document));
}

/**
	@brief QETProject::readPotentialTypesXml
	Read the <potentialtypes> element of the project, if any. A project
	without it keeps drawing its conductors from their own style.
	@param xml_project : the xml description of the project
*/
void QETProject::readPotentialTypesXml(QDomDocument &xml_project)
{
	m_potential_types = PotentialTypes::fromXml(xml_project.documentElement()
			.firstChildElement(QStringLiteral("potentialtypes")));
}

/**
	@brief QETProject::writePotentialTypesXml
	Write the <potentialtypes> element, only when the project has turned
	the feature on or changed the list, so any other project saves exactly
	as before.
	@param xml_element : the <project> element
*/
void QETProject::writePotentialTypesXml(QDomElement &xml_element)
{
	if (m_potential_types.isDefault()) {
		return;
	}
	QDomDocument document = xml_element.ownerDocument();
	xml_element.appendChild(m_potential_types.toXml(document));
}

/**
	@brief QETProject::readRevisionsXml
	Read the <revisions> element of the project, if any: its revision
	history (#1295, rule 2)
*/
void QETProject::readRevisionsXml(QDomDocument &xml_project)
{
	m_revisions = RevisionList::fromXml(xml_project.documentElement()
			.firstChildElement(QStringLiteral("revisions")));
	const int open = m_revisions.openIndex();
	const QStringList open_items = open < 0 ? QStringList() : m_revisions.revisions().at(open).items;
	m_open_revision_items = QSet<QString>(open_items.cbegin(), open_items.cend());
}

/**
	@brief QETProject::writeRevisionsXml
	Write the <revisions> element, only when the project has revisions,
	so any other project saves exactly as before
	@param xml_element : the <project> element
*/
void QETProject::writeRevisionsXml(QDomElement &xml_element)
{
	if (m_revisions.isEmpty()) {
		return;
	}
	QDomDocument document = xml_element.ownerDocument();
	xml_element.appendChild(m_revisions.toXml(document));
}

/**
	@brief QETProject::setRevisions
	Set the project's revision history
*/
void QETProject::setRevisions(const RevisionList &revisions)
{
	if (revisions == m_revisions) {
		return;
	}
	const bool open_changed = revisions.openIndex() != m_revisions.openIndex();
		//The items a revision marks are in no table: an edit that only
		//adds some refreshes none of them
	bool only_items = revisions.revisions().size() == m_revisions.revisions().size();
	if (only_items) {
		QList<Revision> without = revisions.revisions();
		const QList<Revision> current = m_revisions.revisions();
		for (int i = 0 ; i < without.size() ; ++i) {
			without[i].items = current.at(i).items;
		}
		only_items = without == current;
	}
	const bool was_locked = isRevisionLocked();
	m_revisions = revisions;
		//A revision started, reopened or closed: what was edited before
		//is not its to tick (a drag cancelled, an edit while none was
		//open)
	if (open_changed) {
		m_data_base.takeEditedFolios();
		m_data_base.takeEditedItems();
		m_folio_being_edited.clear();
	}
	const int open = m_revisions.openIndex();
	const QStringList open_items = open < 0 ? QStringList() : m_revisions.revisions().at(open).items;
	m_open_revision_items = QSet<QString>(open_items.cbegin(), open_items.cend());
	storeSettings();
	setModified(true);
	emit revisionsChanged();
		//Closing the last revision locks the project, starting or
		//reopening one unlocks it: the editors follow as they do a
		//project read-only (#2069)
	if (isRevisionLocked() != was_locked) {
		emit readOnlyChanged(this, isReadOnly());
		emit projectInformationsChanged(this);
	}
		//A revision table on a folio reads qet_revisions: tell it, as
		//nothing else changed in the database to do so
	if (!only_items) {
		emit m_data_base.dataBaseUpdated();
	}
}

/**
	@brief QETProject::folioAboutToBeEdited
	@p folio asked for the undo stack (Diagram::undoStack()), most often
	to push a command that edits it: when the stack moves before the
	event loop runs again, an open revision ticks @p folio
	(tickEditedFolios()). The folios a command edits outside the folio
	shown (search and replace, a script) come from the database, which
	sees their items change.
*/
void QETProject::folioAboutToBeEdited(Diagram *folio)
{
	m_folio_being_edited = folio;
	if (m_forget_folio_scheduled) {
		return;
	}
	m_forget_folio_scheduled = true;
	QTimer::singleShot(0, this, [this]() {
		m_folio_being_edited.clear();
		m_forget_folio_scheduled = false;
	});
}

/**
	@brief QETProject::tickEditedFolios
	A step of the undo stack: the folios it edited are ticked on the open
	revision, if there is one (#2069). Undone, a step edits its folios
	again: they stay ticked.
*/
void QETProject::tickEditedFolios()
{
	QSet<QUuid> folios = m_data_base.takeEditedFolios();
	const QSet<QString> items = m_data_base.takeEditedItems();
	if (m_folio_being_edited) {
		folios.insert(m_folio_being_edited->uuid());
	}
	m_folio_being_edited.clear();
	const int open = m_revisions.openIndex();
	if (open < 0 || folios.isEmpty() || isReadOnly()) {
		return;
	}
	QList<Revision> revisions = m_revisions.revisions();
	Revision &revision = revisions[open];
	const Revision before = revision;
		//In the project's order, whatever the order of the edits
	for (Diagram *diagram : std::as_const(m_diagrams_list)) {
		if (folios.contains(diagram->uuid())) {
			revision.setChanged(diagram->uuid().toString(), true);
		}
	}
		//The items, sorted so that a save is the same for the same edits
	QStringList new_items(items.cbegin(), items.cend());
	std::sort(new_items.begin(), new_items.end());
	QSet<QString> known(revision.items.cbegin(), revision.items.cend());
	for (const QString &item : std::as_const(new_items)) {
		if (!known.contains(item)) {
			known.insert(item);
			revision.items << item;
		}
	}
		//Who edited it: its author first, then everyone else who did
	const QString user = QETApp::userName();
	if (!user.isEmpty()) {
		QStringList names = revision.author.split(QStringLiteral(", "), Qt::SkipEmptyParts);
		if (!names.contains(user)) {
			names << user;
			revision.author = names.join(QStringLiteral(", "));
		}
	}
	if (revision == before) {
		return;
	}
	RevisionList list;
	list.setRevisions(revisions);
	setRevisions(list);
}

/**
	@brief QETProject::setPotentialTypes
	Set the potential types and whether conductors are drawn from them,
	and redraw the folios built.
	@param potential_types
*/
void QETProject::setPotentialTypes(const PotentialTypes &potential_types)
{
	if (potential_types == m_potential_types) {
		return;
	}
	m_potential_types = potential_types;
	storeSettings();
	setModified(true);
	for (Diagram *diagram : folios()) {
		diagram->update();
	}
	scheduleDerivedPotentialTypes();
}

/**
	@brief QETProject::nextPotentialType
	@return the name of the type new wires are drawn with; empty for none,
	in a project whose conductors do not choose their own type, and when
	the project does not list the chosen type any more
*/
QString QETProject::nextPotentialType() const
{
	if (m_potential_types.mode() != PotentialTypes::Mode::PerWire
			|| !m_potential_types.find(m_next_potential_type)) {
		return QString();
	}
	return m_next_potential_type;
}

/**
	@brief QETProject::setNextPotentialType
	Choose the type of the wires drawn from now on. This is a choice of
	the drawing tool, not a change to the project: nothing is saved, and
	there is nothing to undo.
	@param name : a type of potentialTypes(), or empty for none
*/
void QETProject::setNextPotentialType(const QString &name)
{
	m_next_potential_type = name;
}

/**
	@brief QETProject::applyNextPotentialType
	Give @p properties the type new wires are drawn with and, when the
	project keeps them (@see PotentialTypes::showCores()), its conductor
	colour, section and type, as choosing it in the properties of a
	conductor does.
	@param properties : the properties of a wire being created
	@return false, with @p properties unchanged, when no type is chosen
*/
bool QETProject::applyNextPotentialType(ConductorProperties &properties) const
{
	const QString name = nextPotentialType();
	PotentialType type;
	if (name.isEmpty() || !m_potential_types.find(name, &type)) {
		return false;
	}
	properties.m_potential_type = type.name;
	if (m_potential_types.showCores()) {
		properties.m_wire_color = type.wire_color;
		properties.m_wire_section = type.wire_section;
		properties.m_conductor_type = type.conductor_type;
	}
	return true;
}

QString QETProject::derivedPotentialType(const QUuid &wire)
{
	if (m_potential_types.mode() != PotentialTypes::Mode::AtSource)
		return QString();
	if (m_derived_potential_types_due)
		refreshDerivedPotentialTypes();
	return m_derived_potential_types.value(wire);
}

void QETProject::scheduleDerivedPotentialTypes()
{
	if (m_potential_types.mode() != PotentialTypes::Mode::AtSource) {
		if (!m_derived_potential_types.isEmpty()) {
			m_derived_potential_types.clear();
			for (Diagram *diagram : folios())
				diagram->update();
		}
		m_derived_potential_types_due = false;
		return;
	}
	if (m_derived_potential_types_due)
		return;
	m_derived_potential_types_due = true;
		//Several edits in a row (a paste, a script) are worked out once
	QTimer::singleShot(0, this, [this]() {
		if (m_derived_potential_types_due)
			refreshDerivedPotentialTypes();
	});
}

/**
	@brief QETProject::refreshDerivedPotentialTypes
	One pass over the project database (projectDataBase::derivedPotentialTypes()),
	never over the folios; the folios built are drawn again only when a
	wire's derived type changed.
*/
void QETProject::refreshDerivedPotentialTypes()
{
	m_derived_potential_types_due = false;
	if (m_potential_types.mode() != PotentialTypes::Mode::AtSource)
		return;
	QHash<QUuid, QString> derived = m_data_base.derivedPotentialTypes().type_of;
	if (derived == m_derived_potential_types)
		return;
	m_derived_potential_types.swap(derived);
	for (Diagram *diagram : folios())
		if (diagram->isLoaded())
			diagram->update();
}

/**
	@brief QETProject::writeSymbolTextsXml
	Export whether the texts of turned symbols stay horizontal, as a
	<symbol_texts> child of \a xml_element. Written only when on, so a
	project with it off saves exactly as before.
*/
void QETProject::writeSymbolTextsXml(QDomElement &xml_element)
{
	if (!m_upright_symbol_texts) {
		return;
	}
	QDomElement texts = xml_element.ownerDocument()
			.createElement(QStringLiteral("symbol_texts"));
	texts.setAttribute(QStringLiteral("upright"), QStringLiteral("true"));
	xml_element.appendChild(texts);
}

/**
	@brief QETProject::writeDesignationSideXml
	Export whether the designation of a symbol placed goes to its left or
	above it, as a <designation_side> child of \a xml_element. Written
	only when on, so a project with it off saves exactly as before.
*/
void QETProject::writeDesignationSideXml(QDomElement &xml_element)
{
	if (!m_designation_left_or_above) {
		return;
	}
	QDomElement side = xml_element.ownerDocument()
			.createElement(QStringLiteral("designation_side"));
	side.setAttribute(QStringLiteral("on_placing"), QStringLiteral("left_or_above"));
	xml_element.appendChild(side);
}

/**
	@brief QETProject::writeContactDirectionXml
	Export whether Space turns a contact being placed the IEC way, as a
	<contact_direction> child of \a xml_element. Written only when on,
	so a project with it off saves exactly as before.
*/
void QETProject::writeContactDirectionXml(QDomElement &xml_element)
{
	if (!m_contacts_iec_way) {
		return;
	}
	QDomElement contacts = xml_element.ownerDocument()
			.createElement(QStringLiteral("contact_direction"));
	contacts.setAttribute(QStringLiteral("on_placing"), QStringLiteral("iec"));
	xml_element.appendChild(contacts);
}

/**
	@brief QETProject::readDefinitionMarkStyleXml
	Read the <definition_mark_style> element of the project, if any. A
	project without it was saved before the customized drawing existed:
	its definition marks are drawn the way they always were.
	@param xml_project : the xml description of the project
*/
void QETProject::readDefinitionMarkStyleXml(QDomDocument &xml_project)
{
	m_definition_mark_style.fromXml(xml_project.documentElement()
			.firstChildElement(QStringLiteral("definition_mark_style")));
}

/**
	@brief QETProject::writeDefinitionMarkStyleXml
	Export how the definition marks are drawn, as a
	<definition_mark_style> child of \a xml_element. Written only when
	the project turned the customized drawing on, so a project that draws
	them the standard way saves exactly as before.
*/
void QETProject::writeDefinitionMarkStyleXml(QDomElement &xml_element)
{
	if (m_definition_mark_style.isStandard()) {
		return;
	}
	QDomDocument document = xml_element.ownerDocument();
	QDomElement style = document.createElement(QStringLiteral("definition_mark_style"));
	m_definition_mark_style.toXml(style);
	xml_element.appendChild(style);
}

/**
	@brief QETProject::setDefinitionMarkStyle
	Set how the definition marks of this project's conductors are drawn,
	and redraw them.
	@param style
*/
void QETProject::setDefinitionMarkStyle(const DefinitionMarkStyle &style)
{
	if (style == m_definition_mark_style) {
		return;
	}
	m_definition_mark_style = style;
	storeSettings();
	setModified(true);
	emit definitionMarkStyleChanged();
}

/**
	@brief QETProject::writePlantLocationXml
	Export whether %{plant} and %{location} give the plant and location a
	symbol takes, as a <plant_location> child of \a xml_element. Written
	only when on, so a project with it off saves exactly as before.
*/
void QETProject::writePlantLocationXml(QDomElement &xml_element)
{
	if (!m_plant_location_inherited) {
		return;
	}
	QDomElement place = xml_element.ownerDocument()
			.createElement(QStringLiteral("plant_location"));
	place.setAttribute(QStringLiteral("inherited"), QStringLiteral("true"));
	xml_element.appendChild(place);
}

/**
	@brief QETProject::writeWireShapesXml
	Export whether wires routed automatically are saved with their path,
	as a <wire_shapes> child of \a xml_element. Written only when on, so a
	project with it off saves exactly as before.
*/
void QETProject::writeWireShapesXml(QDomElement &xml_element)
{
	if (!m_keep_wire_shapes) {
		return;
	}
	QDomElement shapes = xml_element.ownerDocument()
			.createElement(QStringLiteral("wire_shapes"));
	shapes.setAttribute(QStringLiteral("kept"), QStringLiteral("true"));
	xml_element.appendChild(shapes);
}

/**
	@brief QETProject::writeWireEndsXml
	Export whether wires routed automatically may turn right at a terminal,
	as a <wire_ends> child of \a xml_element. Written only when on, so a
	project with it off saves exactly as before.
*/
void QETProject::writeWireEndsXml(QDomElement &xml_element)
{
	if (!m_wires_turn_at_terminals) {
		return;
	}
	QDomElement ends = xml_element.ownerDocument()
			.createElement(QStringLiteral("wire_ends"));
	ends.setAttribute(QStringLiteral("turn_at_terminal"), QStringLiteral("true"));
	xml_element.appendChild(ends);
}

/**
	@brief QETProject::writeWireRoutesXml
	Export whether wires keep their corners when a symbol moves, as a
	<wire_routes> child of \a xml_element. Written only when on, so a
	project with it off saves exactly as before.
*/
void QETProject::writeWireRoutesXml(QDomElement &xml_element)
{
	if (!m_keep_wire_routes) {
		return;
	}
	QDomElement routes = xml_element.ownerDocument()
			.createElement(QStringLiteral("wire_routes"));
	routes.setAttribute(QStringLiteral("kept"), QStringLiteral("true"));
	xml_element.appendChild(routes);
}

/**
	@brief QETProject::writeDesignationDisplayXml
	Export what the label field of a symbol shows, as a
	<designation_display> child of \a xml_element. Written only when it is
	not the label only, so such a project saves exactly as before.
*/
void QETProject::writeDesignationDisplayXml(QDomElement &xml_element)
{
	if (m_designation_display == DesignationDisplay::Label) {
		return;
	}
	QDomElement display = xml_element.ownerDocument()
			.createElement(QStringLiteral("designation_display"));
	display.setAttribute(QStringLiteral("shown"),
						 m_designation_display == DesignationDisplay::Full
						 ? QStringLiteral("full") : QStringLiteral("short"));
	xml_element.appendChild(display);
}

/**
	@brief QETProject::writeDeviceTypeRulesXml
	Export whether placing and linking follow the device types, as a
	<devicetype_rules> child of \a xml_element. Written only when on, so a
	project with it off saves exactly as before.
*/
void QETProject::writeDeviceTypeRulesXml(QDomElement &xml_element)
{
	if (!m_follow_device_types) {
		return;
	}
	QDomElement rules = xml_element.ownerDocument()
			.createElement(QStringLiteral("devicetype_rules"));
	rules.setAttribute(QStringLiteral("follow"), QStringLiteral("true"));
	xml_element.appendChild(rules);
}

/**
	@brief QETProject::writeContactIdsXml
	Export whether contacts keep the ID of a device not drawn yet, as a
	<contact_ids> child of \a xml_element. Written only when on, so a
	project with it off saves exactly as before.
*/
void QETProject::writeContactIdsXml(QDomElement &xml_element)
{
	if (!m_contacts_follow_id) {
		return;
	}
	QDomElement ids = xml_element.ownerDocument()
			.createElement(QStringLiteral("contact_ids"));
	ids.setAttribute(QStringLiteral("follow"), QStringLiteral("true"));
	xml_element.appendChild(ids);
}

/**
	@brief QETProject::writeTerminalLabelSplitXml
	Export whether the terminals draw their label split, as a
	<terminal_labelling> child of \a xml_element. Written only when on,
	so a project with it off saves exactly as before.
*/
void QETProject::writeTerminalLabelSplitXml(QDomElement &xml_element)
{
	if (!m_terminal_label_split && !m_terminals_number_only) {
		return;
	}
	QDomElement labelling = xml_element.ownerDocument()
			.createElement(QStringLiteral("terminal_labelling"));
	if (m_terminal_label_split) {
		labelling.setAttribute(QStringLiteral("split"), QStringLiteral("true"));
	}
	if (m_terminals_number_only) {
		labelling.setAttribute(QStringLiteral("number_only"), QStringLiteral("true"));
	}
	xml_element.appendChild(labelling);
}

/**
	@brief QETProject::writeWiringRulesXml
	Export the project's wiring rules as a <wiring_rules> child of
	\a xml_element, only when one is set.
*/
void QETProject::writeWiringRulesXml(QDomElement &xml_element)
{
	WiringRules::toXml(m_wiring_rules, xml_element);
}

/**
	@brief QETProject::readChainedReportsXml
	Read the <chained_reports> element of the project, if any.
	A project without it was saved before this feature existed.
	The key attribute, when it is missing, says the label of the reports:
	a project saved before this choice chains as it always did.
	@param xml_project : the xml description of the project
*/
void QETProject::readChainedReportsXml(QDomDocument &xml_project)
{
	const QDomElement cr_elmt = xml_project.documentElement()
			.firstChildElement(QStringLiteral("chained_reports"));
	if (!cr_elmt.isNull()) {
		m_has_chained_reports_attribute = true;
		m_chained_reports = (cr_elmt.attribute(QStringLiteral("enabled"), QStringLiteral("false")) == QLatin1String("true"));
		m_chained_reports_key = reportLinkKeyFromString(
					cr_elmt.attribute(QStringLiteral("key")));
	} else {
		m_has_chained_reports_attribute = false;
		m_chained_reports = false;
		m_chained_reports_key = ReportLinkKey::Label;
	}
}

/**
	@brief QETProject::writeChainedReportsXml
	Save the chained reports setting into the project XML.
	The key is written only when it is not the label: a project which
	chains by label keeps the element it always had.
	@param xml_element : the root project element
*/
void QETProject::writeChainedReportsXml(QDomElement &xml_element)
{
	if (!m_has_chained_reports_attribute && !m_chained_reports) {
		return;
	}
	QDomElement cr_elmt = xml_element.ownerDocument()
			.createElement(QStringLiteral("chained_reports"));
	cr_elmt.setAttribute(QStringLiteral("enabled"), m_chained_reports ? QStringLiteral("true") : QStringLiteral("false"));
	if (m_chained_reports_key == ReportLinkKey::Function) {
		cr_elmt.setAttribute(QStringLiteral("key"),
							 reportLinkKeyToString(m_chained_reports_key));
	}
	xml_element.appendChild(cr_elmt);
}

/**
	@brief QETProject::conductorPlantCounter
	@return the values the plant counters ("number format 1 - Plant") of the
	conductor numbering @p scheme last gave in @p plant, in the order of the
	parts; empty when it has numbered nothing there yet
*/
QStringList QETProject::conductorPlantCounter(const QString &scheme, const QString &plant) const
{
	return m_conductor_plant_counters.value(scheme).value(plant);
}

/**
	@brief QETProject::setConductorPlantCounter
	Keep @p values as what the plant counters of @p scheme last gave in
	@p plant, saved with the project.
*/
void QETProject::setConductorPlantCounter(const QString &scheme, const QString &plant,
										  const QStringList &values)
{
	if (m_conductor_plant_counters.value(scheme).value(plant) == values)
		return;
		//None: the plant has not been counted (undoing a renumbering)
	if (values.isEmpty()) {
		m_conductor_plant_counters[scheme].remove(plant);
		if (m_conductor_plant_counters.value(scheme).isEmpty())
			m_conductor_plant_counters.remove(scheme);
	} else {
		m_conductor_plant_counters[scheme].insert(plant, values);
	}
	storeSettings();
	setModified(true);
}

/**
	@brief QETProject::renameConductorPlantCounters
	The plant counters of the conductor numbering @p from are @p to's now.
*/
void QETProject::renameConductorPlantCounters(const QString &from, const QString &to)
{
	if (!m_conductor_plant_counters.contains(from) || from == to)
		return;
	m_conductor_plant_counters.insert(to, m_conductor_plant_counters.take(from));
	storeSettings();
}

/**
	@brief QETProject::readConductorPlantCountersXml
	Read <conductor_plant_counters>: one <counter scheme= plant= values=>
	per conductor numbering and plant, values separated by ';'.
*/
void QETProject::readConductorPlantCountersXml(QDomDocument &xml_project)
{
	m_conductor_plant_counters.clear();
	const QDomElement counters = xml_project.documentElement()
			.firstChildElement(QStringLiteral("conductor_plant_counters"));
	for (QDomElement c = counters.firstChildElement(QStringLiteral("counter")) ; !c.isNull()
		 ; c = c.nextSiblingElement(QStringLiteral("counter")))
		m_conductor_plant_counters[c.attribute(QStringLiteral("scheme"))]
				.insert(c.attribute(QStringLiteral("plant")),
						c.attribute(QStringLiteral("values")).split(QLatin1Char(';')));
}

/**
	@brief QETProject::writeConductorPlantCountersXml
	Write <conductor_plant_counters>, only when a plant counter has numbered
	something: a project without them is saved as before.
*/
void QETProject::writeConductorPlantCountersXml(QDomElement &xml_element)
{
	if (m_conductor_plant_counters.isEmpty())
		return;
	QDomElement counters = xml_element.ownerDocument()
			.createElement(QStringLiteral("conductor_plant_counters"));
	QStringList schemes = m_conductor_plant_counters.keys();
	schemes.sort();
	for (const QString &scheme : std::as_const(schemes)) {
		const QHash<QString, QStringList> &plants = m_conductor_plant_counters.value(scheme);
		QStringList names = plants.keys();
		names.sort();
		for (const QString &plant : std::as_const(names)) {
			QDomElement c = xml_element.ownerDocument().createElement(QStringLiteral("counter"));
			c.setAttribute(QStringLiteral("scheme"), scheme);
			c.setAttribute(QStringLiteral("plant"), plant);
			c.setAttribute(QStringLiteral("values"), plants.value(plant).join(QLatin1Char(';')));
			counters.appendChild(c);
		}
	}
	xml_element.appendChild(counters);
}

/**
	@brief QETProject::setDeviceType
	Keep @p type in the project, in place of one of the same name.
*/
void QETProject::setDeviceType(const DeviceType &type)
{
	if (type.isNull() || m_device_types.value(type.name) == type)
		return;
	m_device_types.insert(type.name, type);
	storeSettings();
	setModified(true);
}

void QETProject::removeDeviceType(const QString &name)
{
	if (!m_device_types.remove(name))
		return;
	storeSettings();
	setModified(true);
}

/**
	@brief QETProject::readDeviceTypesXml
	Read <devicetypes>: the device types the project keeps.
*/
void QETProject::readDeviceTypesXml(QDomDocument &xml_project)
{
	m_device_types.clear();
	const QDomElement types = xml_project.documentElement()
			.firstChildElement(QStringLiteral("devicetypes"));
	for (QDomElement t = types.firstChildElement(QStringLiteral("devicetype")) ; !t.isNull()
		 ; t = t.nextSiblingElement(QStringLiteral("devicetype"))) {
		const DeviceType type = DeviceType::fromXml(t);
		if (!type.isNull())
			m_device_types.insert(type.name, type);
	}
}

/**
	@brief QETProject::writeDeviceTypesXml
	Write <devicetypes>, only when the project keeps one: a project without
	device types is saved as before.
*/
void QETProject::writeDeviceTypesXml(QDomElement &xml_element)
{
	if (m_device_types.isEmpty())
		return;
	QDomDocument document = xml_element.ownerDocument();
	QDomElement types = document.createElement(QStringLiteral("devicetypes"));
	for (const DeviceType &type : std::as_const(m_device_types))
		types.appendChild(type.toXml(document));
	xml_element.appendChild(types);
}

/**
	@brief QETProject::setDrawingLayers
	Keep @p layers, and show the items of the folios built as they say.
	A folio built later applies them when it is read.
*/
void QETProject::setDrawingLayers(const DrawingLayers::Set &layers)
{
	const bool changed = layers != m_drawing_layers;
	m_drawing_layers = layers;
	for (Diagram *folio : folios())
		DrawingLayers::applyTo(folio, m_drawing_layers);
	if (changed) storeSettings();
}

void QETProject::ensureDrawingLayer(const QString &name)
{
	if (DrawingLayers::ensureLayer(m_drawing_layers, name))
	{
		for (Diagram *folio : folios())
			DrawingLayers::applyTo(folio, m_drawing_layers);
		storeSettings();
	}
}

void QETProject::readDrawingLayersXml(QDomDocument &xml_project)
{
	m_drawing_layers = DrawingLayers::Set::fromXml(
				xml_project.documentElement().firstChildElement(QStringLiteral("layers")));
}

void QETProject::writeDrawingLayersXml(QDomElement &xml_element)
{
	if (m_drawing_layers.isEmpty())
		return;
	QDomDocument document = xml_element.ownerDocument();
	xml_element.appendChild(m_drawing_layers.toXml(document));
}

bool QETProject::chainedReports() const
{
	return m_chained_reports;
}

void QETProject::setChainedReports(bool enable)
{
	if (enable == m_chained_reports && m_has_chained_reports_attribute) {
		return;
	}
	m_chained_reports = enable;
	m_has_chained_reports_attribute = true;
	storeSettings();
	if (m_chained_reports) {
		autoLinkReportElements();
	}
}

bool QETProject::hasChainedReportsAttribute() const
{
	return m_has_chained_reports_attribute;
}

/**
	@brief QETProject::chainedReportsKey
	@return what two folio reports must share to be chained together
	(ReportLinkKey)
*/
QETProject::ReportLinkKey QETProject::chainedReportsKey() const
{
	return m_chained_reports_key;
}

/**
	@brief QETProject::setChainedReportsKey
	Change what two folio reports must share to be chained together.
	Only the choice is stored here: the chains it takes away and makes
	again belong to ChangeReportLinkKeyCommand, which undoes them
	together with it.
	@param key the new key
*/
void QETProject::setChainedReportsKey(ReportLinkKey key)
{
	if (key == m_chained_reports_key) {
		return;
	}
	m_chained_reports_key = key;
	storeSettings();
}

/**
	@brief QETProject::reportLinkKeyToString
	@return what a project writes in the file for this key: "function",
	or "label" for the key a project has when it says nothing
*/
QString QETProject::reportLinkKeyToString(ReportLinkKey key)
{
	return key == ReportLinkKey::Function ? QStringLiteral("function")
										  : QStringLiteral("label");
}

/**
	@brief QETProject::reportLinkKeyFromString
	@return the key a project chains its folio reports by, read from the
	word its file or the settings keep for it
*/
QETProject::ReportLinkKey QETProject::reportLinkKeyFromString(const QString &name)
{
	return name == QLatin1String("function") ? ReportLinkKey::Function
											 : ReportLinkKey::Label;
}

/**
	@brief QETProject::chainsByWireFunction
	@return true when this project chains its folio reports by the
	function of the wire each of them holds (ReportLinkKey::Function)
*/
bool QETProject::chainsByWireFunction() const
{
	return m_chained_reports && m_chained_reports_key == ReportLinkKey::Function;
}

/**
	@brief QETProject::dissolveReportLinksOfPotential
	Take away every folio report link of the potential @p conductor is
	in. A name written over a potential (Conductor::setPropertyToPotential)
	stays on the folio it is written on: the wires a folio report joins
	are one wire, but they need not carry the same name, and the chaining
	makes the links again with the new name once the name is written
	(QETProject::reportKeySourceChanged).
	Nothing in a project chaining by the label of its reports, or not at
	all: the links of such a project are made by hand and are nobody's to
	take away, and nothing would make them again.
	@param conductor the wire whose potential is walked
*/
void QETProject::dissolveReportLinksOfPotential(Conductor *conductor)
{
	if (!chainsByWireFunction() || !conductor) {
		return;
	}
	const auto links = reportLinksOfPotential({conductor});
	for (const auto &link : links) {
		if (link.first && !link.first->isFree()) {
			link.first->unlinkAllElements();
		}
	}
}

/**
	@brief QETProject::reportLinksOfPotential
	@return the folio report links of the potentials of @p wires: each
	pair of reports a link joins, once. A report keeps one partner, so a
	pair is all a link is (ReportElement::linkToElement)
*/
QList<QPair<Element *, Element *>> QETProject::reportLinksOfPotential(
		const QList<Conductor *> &wires) const
{
	QList<QPair<Element *, Element *>> links;
	QSet<Conductor *> potential;
	QSet<Element *> done;
	for (Conductor *conductor : wires) {
		if (!conductor) {
			continue;
		}
		potential.insert(conductor);
		potential.unite(conductor->relatedPotentialConductors());
	}
	for (Conductor *wire : std::as_const(potential))
	{
		for (Terminal *terminal : {wire->terminal1, wire->terminal2})
		{
			Element *elmt = terminal ? terminal->parentElement() : nullptr;
			if (!elmt || done.contains(elmt)) {
				continue;
			}
			done.insert(elmt);
			if ((elmt->linkType() & ElementData::AllReport) && !elmt->isFree()) {
				Element *partner = elmt->linkedElements().value(0);
				if (partner) {
					links.append(qMakePair(elmt, partner));
				}
			}
		}
	}
	return links;
}

/**
	@brief QETProject::writeDefaultPropertiesXml
	Export all defaults properties used by a new diagram and his content
	size of border
	content of titleblock
	default conductor
	defaut folio report
	default Xref
	@param xml_element : xml element to use to store default properties.
*/
void QETProject::writeDefaultPropertiesXml(QDomElement &xml_element)
{
	QDomDocument xml_document = xml_element.ownerDocument();

	// export size of border
	QDomElement border_elmt = xml_document.createElement("border");
	default_border_properties_.toXml(border_elmt);
	xml_element.appendChild(border_elmt);

	// export content of titleblock
	QDomElement titleblock_elmt = xml_document.createElement("inset");
	default_titleblock_properties_.toXml(titleblock_elmt);
	xml_element.appendChild(titleblock_elmt);

	// exporte default conductor
	QDomElement conductor_elmt = xml_document.createElement("conductors");
	default_conductor_properties_.toXml(conductor_elmt);
	xml_element.appendChild(conductor_elmt);

	// export default report properties
	QDomElement report_elmt = xml_document.createElement("report");
	report_elmt.setAttribute("label", defaultReportProperties());
	xml_element.appendChild(report_elmt);

		// export default XRef properties
	QDomElement xrefs_elmt = xml_document.createElement("xrefs");
		//Sorted, because defaultXRefProperties() is a QHash and its key order
		//is randomised per process. Writing it unsorted made two saves of an
		//unchanged project differ only in the order of these <xref> children,
		//so a save was not reproducible and diffing two saved files showed
		//spurious changes.
	QStringList xref_keys = defaultXRefProperties().keys();
	xref_keys.sort();
	for (QString &key : xref_keys)
	{
		auto xrp = defaultXRefProperties(key);
		xrp.setKey(key);
		auto xref_dom = xrp.toXml(xml_document);
		xrefs_elmt.appendChild(xref_dom);
	}
	xml_element.appendChild(xrefs_elmt);

	if (m_terminal_strip_labels) {
		QDomElement labels = xml_document.createElement(QStringLiteral("terminal_strip_labels"));
		labels.setAttribute(QStringLiteral("at_first_terminal"), QStringLiteral("true"));
		xml_element.appendChild(labels);
	}
	if (m_terminal_strip_bridges) {
		QDomElement bridges = xml_document.createElement(QStringLiteral("terminal_strip_bridges"));
		bridges.setAttribute(QStringLiteral("between_terminals"), QStringLiteral("true"));
		xml_element.appendChild(bridges);
	}
		//Written only when on, so a project that never used it saves as
		//before; an older QElectroTech skips it and keeps bridges apart
	if (m_bridges_join_potential) {
		QDomElement join = xml_document.createElement(QStringLiteral("bridge_potential"));
		join.setAttribute(QStringLiteral("join"), QStringLiteral("true"));
		xml_element.appendChild(join);
	}
		//The same for joining terminals by their label, and for joined
		//terminals being one circuit (issue #2136)
	if (m_terminals_join_by_label || m_joined_terminals_one_circuit) {
		QDomElement join =
				xml_document.createElement(QStringLiteral("terminal_join"));
		if (m_terminals_join_by_label) {
			join.setAttribute(QStringLiteral("by_label"),
							  QStringLiteral("true"));
		}
		if (m_joined_terminals_one_circuit) {
			join.setAttribute(QStringLiteral("one_circuit"),
							  QStringLiteral("true"));
		}
		xml_element.appendChild(join);
	}
		//The same for the internal and external sides of the terminals
	if (m_terminal_sides) {
		QDomElement sides =
				xml_document.createElement(QStringLiteral("terminal_sides"));
		sides.setAttribute(QStringLiteral("used"), QStringLiteral("true"));
		xml_element.appendChild(sides);
	}

		//The numbering is written from the project database, its only
		//home (QETZ-DB-FIRST stage 2b)
	writeNumberingXml(m_data_base.numbering(), xml_element);

	// Export default guides
	QDomElement guides_elmt = xml_document.createElement("guides");
	for (const auto &g : m_default_guides) {
		QDomElement guide_elmt = xml_document.createElement("guide");
		guide_elmt.setAttribute("orientation", static_cast<int>(g.orientation));
		guide_elmt.setAttribute("position", g.position);
		guide_elmt.setAttribute("color", g.color.name());
		guides_elmt.appendChild(guide_elmt);
	}
	xml_element.appendChild(guides_elmt);
}

/**
	@brief QETProject::storeSettings
	Write the project's settings to the project database, one row per value
	(projectDataBase::storeProjectSettings()), as a save writes them: the
	title and uuid, the project properties, wire hops, upright texts, wiring rules
	and the defaults for new folios. Not the numbering (its own tables,
	QETZ-DB-FIRST 2b) nor the usage time (counted while the project is open,
	written at save).
*/
void QETProject::storeSettings()
{
	QDomDocument document;
	QDomElement root = document.createElement(QStringLiteral("project"));
	document.appendChild(root);
	root.setAttribute(QStringLiteral("title"), project_title_);
	root.setAttribute(QStringLiteral("uuid"), m_uuid.toString());
	QDomElement properties = document.createElement(QStringLiteral("properties"));
	writeProjectPropertiesXml(properties);
	root.appendChild(properties);
	writeWireHopsXml(root);
	writeAutoConductorXml(root);
	writeSymbolTextsXml(root);
	writeDesignationSideXml(root);
	writeContactDirectionXml(root);
	writePlantLocationXml(root);
	writeWireShapesXml(root);
	writeWireEndsXml(root);
	writeWireRoutesXml(root);
	m_text_colors.toXml(root);
	writeDesignationDisplayXml(root);
	writeDeviceTypeRulesXml(root);
	writeContactIdsXml(root);
	writeLanguagesXml(root);
	writePotentialTypesXml(root);
	writeRevisionsXml(root);
	writeTerminalLabelSplitXml(root);
	writeWiringRulesXml(root);
	writeDefinitionMarkStyleXml(root);
	writeChainedReportsXml(root);
	writeConductorPlantCountersXml(root);
	writeDeviceTypesXml(root);
	writeDrawingLayersXml(root);
	writeOriginXml(root);
	QDomElement new_diagrams = document.createElement(QStringLiteral("newdiagrams"));
	writeDefaultPropertiesXml(new_diagrams);
	for (const QString &numbering : {QStringLiteral("conductors_autonums"), QStringLiteral("folio_autonums"),
									 QStringLiteral("element_autonums"), QStringLiteral("cable_autonums")})
		new_diagrams.removeChild(new_diagrams.firstChildElement(numbering));
	root.appendChild(new_diagrams);
		//The default layout of the terminal strips, written only when the
		//project has strips, as a save does
	if (m_terminal_strip_vector.count()
		|| m_project_properties_handler.terminalStripLayoutHandler().planSheet())
		m_project_properties_handler.terminalStripLayoutHandler().toXml(root);
	m_data_base.storeProjectSettings(root);
	emit settingsChanged();
}

/**
	@brief QETProject::writeNumberingXml
	Export @p numbering as the <conductors_autonums>, <folio_autonums>,
	<element_autonums> and <cable_autonums> children of @p xml_element
*/
void QETProject::writeNumberingXml(const projectDataBase::Numbering &numbering,
								   QDomElement &xml_element)
{
	QDomDocument xml_document = xml_element.ownerDocument();
		//Sorted, as the xrefs are: the schemes come in no particular order
		//(they were QHash, whose key order is randomised per process), so
		//an unsorted write reorders these children on every save.
	auto schemes = [&numbering](const QString &kind) {
		QMap<QString, projectDataBase::NumberingScheme> sorted;
		QStringList titles;
		for (const auto &scheme : numbering.schemes) {
			if (scheme.kind == kind) {
				sorted.insert(scheme.title, scheme);
				titles << scheme.title;
			}
		}
		titles.sort();
		QList<projectDataBase::NumberingScheme> list;
		for (const QString &title : std::as_const(titles))
			list << sorted.value(title);
		return list;
	};
	auto formula = [](const projectDataBase::NumberingScheme &scheme) {
		return autonum::numerotationContextToFormula(scheme.context);
	};

	//Export Conductor Autonums
	QDomElement conductor_autonums = xml_document.createElement("conductors_autonums");
	conductor_autonums.setAttribute("current_autonum", numbering.current_conductor);
	conductor_autonums.setAttribute("freeze_new_conductors", numbering.freeze_new_conductors ? "true" : "false");
	conductor_autonums.setAttribute("auto_break_conductors", numbering.auto_break_conductors ? "true" : "false");
	if (numbering.live_auto_connect)
		conductor_autonums.setAttribute(QStringLiteral("live_auto_connect"), QStringLiteral("true"));
	for (auto scheme : schemes(QStringLiteral("conductor"))) {
	QDomElement conductor_autonum = scheme.context.toXml(xml_document, "conductor_autonum");
		if (scheme.title != "" && formula(scheme) != "") {
			conductor_autonum.setAttribute("title", scheme.title);
			conductor_autonum.setAttribute("formula", formula(scheme));
			conductor_autonums.appendChild(conductor_autonum);
		}
	}
	xml_element.appendChild(conductor_autonums);

	//Export Folio Autonums
	QDomElement folio_autonums = xml_document.createElement("folio_autonums");
	for (auto scheme : schemes(QStringLiteral("folio"))) {
	QDomElement folio_autonum = scheme.context.toXml(xml_document, "folio_autonum");
		folio_autonum.setAttribute("title", scheme.title);
		folio_autonums.appendChild(folio_autonum);
	}
	xml_element.appendChild(folio_autonums);

	//Export Element Autonums
	const QList<projectDataBase::NumberingScheme> element_schemes = schemes(QStringLiteral("element"));
	QUuid current_element_id;
	for (const auto &scheme : element_schemes)
		if (scheme.title == numbering.current_element) current_element_id = scheme.uuid;
	QDomElement element_autonums = xml_document.createElement("element_autonums");
	element_autonums.setAttribute("current_autonum", numbering.current_element);
	if (!current_element_id.isNull()) {
		element_autonums.setAttribute("current_autonum_id", current_element_id.toString());
	}
	element_autonums.setAttribute("freeze_new_elements", numbering.freeze_new_elements ? "true" : "false");
	for (auto scheme : element_schemes) {
	QDomElement element_autonum = scheme.context.toXml(xml_document, "element_autonum");
		if (scheme.title != "" && formula(scheme) != "") {
			element_autonum.setAttribute("title", scheme.title);
			element_autonum.setAttribute("id", scheme.uuid.toString());
			element_autonum.setAttribute("formula", formula(scheme));
			element_autonums.appendChild(element_autonum);
		}
	}
	xml_element.appendChild(element_autonums);

	//Export Cable Autonum -- one rule, but stored exactly like the others
	//so it travels with the project and survives a re-save untouched.
	//
	//Only when it holds something, though. An element which is not there
	//reads back as exactly the defaults a project which never touched
	//cable numbering already has, so writing it every time put
	//<cable_autonums> into every file the program saved -- into the
	//example projects and into projects without a single cable in them.
	//
	//That is not the same as writing it only for projects with cables,
	//which would cost data: a rule named before the first cable is
	//drawn, an axis chosen before it, and the numbering question
	//answered with no are answers only this element can carry.
	QDomElement cable_autonums = xml_document.createElement("cable_autonums");
	cable_autonums.setAttribute("current_autonum", numbering.current_cable);
	cable_autonums.setAttribute("axis_priority",
								numbering.cable_x_axis_first ? "x" : "y");
		//Only the no is written down: a project which has not answered
		//the numbering question yet asks again, so silence in the file
		//means asking rather than holding back.
	if (!numbering.cable_ask_numbering) {
		cable_autonums.setAttribute("ask_numbering_rule", "false");
	}
	int written_cable_rules = 0;
	for (auto scheme : schemes(QStringLiteral("cable"))) {
		QDomElement cable_autonum = scheme.context.toXml(xml_document, "cable_autonum");
		if (scheme.title != "" && formula(scheme) != "") {
			cable_autonum.setAttribute("title", scheme.title);
			cable_autonum.setAttribute("formula", formula(scheme));
			cable_autonums.appendChild(cable_autonum);
			++written_cable_rules;
		}
	}
		//Nothing to keep when the project never named a rule, never
		//chose an axis other than the default and has not answered the
		//numbering question with no -- then this element would say
		//nothing the reader does not assume anyway.
	if (!numbering.current_cable.isEmpty()
	    || !numbering.cable_ask_numbering
	    || !numbering.cable_x_axis_first
	    || written_cable_rules > 0) {
		xml_element.appendChild(cable_autonums);
	}
}

/**
	@brief QETProject::addDiagram
	Add a diagram in this project
	@param diagram added diagram
	@param pos position of the new diagram, by default at the end
*/
void QETProject::addDiagram(Diagram *diagram, int pos)
{
	if (!diagram) {
		return;
	}

	connect(&diagram->border_and_titleblock,
		&BorderTitleBlock::needFolioData,
		this,
		&QETProject::updateDiagramsFolioData);
	connect(diagram, &Diagram::usedTitleBlockTemplateChanged,
		this, &QETProject::usedTitleBlockTemplateChanged);

	if (pos == -1) {
		m_diagrams_list << diagram;
	} else {
		m_diagrams_list.insert(pos, diagram);
	}
	m_folios_shown.clear();

	updateDiagramsFolioData();
	CabinetLayoutReferenceItem::foliosChanged(this);
	emit diagramAdded(this, diagram);
}

/**
	@brief QETProject::detachDiagram
	Inverse of addDiagram(): removes \p diagram from this project's diagram
	list and disconnects the signals set up by addDiagram(), without
	destroying it. Used by RemoveDiagramCommand (and removeDiagram()) so a
	removed diagram can be parked and later reinserted by undo.
	@param diagram
*/
void QETProject::detachDiagram(Diagram *diagram)
{
	if (!diagram || !m_diagrams_list.contains(diagram)) {
		return;
	}

	disconnect(&diagram->border_and_titleblock,
		&BorderTitleBlock::needFolioData,
		this,
		&QETProject::updateDiagramsFolioData);
	disconnect(diagram, &Diagram::usedTitleBlockTemplateChanged,
		this, &QETProject::usedTitleBlockTemplateChanged);
	m_folios_shown.clear();

		//A folio that holds a table or a symbol is removed: tables on folios
		//not built yet (lazy folios) are built while it is still in the
		//project, as they are with every folio built (F121). A table split
		//over several folios keeps its query in its first part, and the next
		//part takes it over only if that part was built
		//(QetGraphicsTableItem::toXml()); built later, from the file, it
		//names a part that is gone and saves no query. A built table also
		//follows the project's database, so a parts list that showed this
		//folio's symbols is resized like every other. A folio with neither
		//builds no other.
	if (folioHoldsTablesOrSymbols(diagram)) {
		buildFoliosHoldingTables();
	}

	m_diagrams_list.removeAll(diagram);
	updateDiagramsFolioData();
	CabinetLayoutReferenceItem::foliosChanged(this);
	emit diagramRemoved(this, diagram);
}

/**
	@brief QETProject::writeBackup
	Write a backup file of this project, in the case that QET crash.
	The snapshots are written in turn to m_backup_files, so a write made
	while the project is already in a bad state only replaces the oldest
	snapshot, and the earlier ones are still there to recover from.
*/
void QETProject::writeBackup()
{
	if (!m_backup_enabled)
		return;
		//Don't launch a new backup while the previous one is still writing:
		//both could write through the same m_backup_files slot on different threads.
	if (m_backup_future.isRunning())
		return;
		//toXml() walks the whole project on the GUI thread, which freezes
		//big projects for seconds (bugtracker #273, #329). A backup of an
		//unchanged project would be identical to the last one, so skip it.
	if (!m_backup_needed)
		return;
	m_backup_needed = false;
		//Capture the document by value (implicitly shared, so cheap): the
		//Qt5-style QtConcurrent::run(function, reference-args) call did not
		//survive the Qt6 API change, a lambda behaves identically on both.
	QHash<int, QByteArray> kept_folios;
	QDomDocument xml_project(toXml(&kept_folios));
	KAutoSaveFile *target = &m_backup_files[m_next_backup_slot];
	m_next_backup_slot = (m_next_backup_slot + 1) % BackupGenerations;
	m_backup_future = QtConcurrent::run([target, xml_project, kept_folios]() mutable {
		return QET::writeTextToFile(spliceKeptFolios(xml_project.toString(4), kept_folios),
									target, nullptr);
	});
}

/**
	@return true if project options (title, project-wide properties, settings
	for new diagrams, diagrams order...) were modified, false otherwise.
*/
bool QETProject::projectOptionsWereModified()
{
	// unlike similar methods, this method does not compare the content against
	// expected values; instead, we just check whether we have been set as modified.
	return(m_modified);
}

/**
	@return the project-wide properties made available to child diagrams.
*/
DiagramContext QETProject::projectProperties()
{
	return(m_project_properties);
}

namespace {
		/// The project property holding the drawing standard: in the
		/// project's properties so that an older QElectroTech keeps it when
		/// it saves the project (#1289 rule 4)
	const QString drawing_standard_key = QETProject::drawingStandardKey();
		/// The project property holding the drawing scale, kept the same way
	const QString scale_key = QETProject::drawingScaleKey();
		/// The project property holding the module M, kept the same way
	const QString module_key = QETProject::drawingModuleKey();
}

QString QETProject::drawingStandardKey()
{
	return QStringLiteral("drawing_standard");
}

QString QETProject::drawingScaleKey()
{
	return QStringLiteral("drawing_scale");
}

QString QETProject::drawingModuleKey()
{
	return QStringLiteral("drawing_module");
}

QString QETProject::wireTextsClearKey()
{
	return QStringLiteral("wire_texts_clear");
}

/**
	@brief QETProject::wireTextsClear
	@return whether the project asks for the texts of its wires, where they
	are placed automatically, to be slid off the other wires: the property
	is there (@sa Conductor::calculateTextItemPosition)
*/
bool QETProject::wireTextsClear() const
{
	return m_project_properties.value(wireTextsClearKey()).toString()
			.trimmed().toLower() == QLatin1String("true");
}

/**
	@brief QETProject::setWireTextsClear
	Off removes the property, so the project saves exactly as one that
	never had it.
*/
void QETProject::setWireTextsClear(bool on)
{
	DiagramContext properties = m_project_properties;
	if (on)
		properties.addValue(wireTextsClearKey(), QStringLiteral("true"));
	else
		properties.remove(wireTextsClearKey());
	if (properties != m_project_properties) {
		setProjectProperties(properties);
		setModified(true);
	}
}

QString QETProject::symbolIsoWidthsKey()
{
	return QStringLiteral("symbol_iso_widths");
}

QStringList QETProject::documentFieldKeys()
{
	return {QStringLiteral("owner"), QStringLiteral("code"),
			QStringLiteral("type"), QStringLiteral("status"),
			QStringLiteral("approval")};
}

/**
	@brief QETProject::symbolIsoWidths
	@return whether the project says it draws symbol weights at ISO widths:
	the property is there. Only used in a project drawn to scale, see
	symbolWeightsPxPerMm().
*/
bool QETProject::symbolIsoWidths() const
{
	return m_project_properties.value(symbolIsoWidthsKey()).toString()
			.trimmed().toLower() == QLatin1String("true");
}

/**
	@brief QETProject::setSymbolIsoWidths
	Off removes the property, so the project saves exactly as one that
	never had it.
*/
void QETProject::setSymbolIsoWidths(bool on)
{
	DiagramContext properties = m_project_properties;
	if (on)
		properties.addValue(symbolIsoWidthsKey(), QStringLiteral("true"));
	else
		properties.remove(symbolIsoWidthsKey());
	if (properties != m_project_properties) {
		setProjectProperties(properties);
		setModified(true);
	}
}

qreal QETProject::symbolWeightsPxPerMm() const
{
	return scale() == Scale::Mm && symbolIsoWidths() ? m_px_per_mm : 0;
}

/**
	@brief QETProject::drawingStandardName
	@return the name a standard is stored as: "iec", "nfpa", empty for
	As before
*/
QString QETProject::drawingStandardName(DrawingStandard standard)
{
	switch (standard) {
		case DrawingStandard::Iec:  return QStringLiteral("iec");
		case DrawingStandard::Nfpa: return QStringLiteral("nfpa");
		case DrawingStandard::AsBefore: break;
	}
	return QString();
}

/**
	@brief QETProject::drawingStandardFromName
	@param name : a stored value, in any case, spaces around it ignored
	@param known : set to false for a value this QElectroTech does not
	know, which reads as As before
*/
QETProject::DrawingStandard QETProject::drawingStandardFromName(const QString &name, bool *known)
{
	const QString value = name.trimmed().toLower();
	if (known) *known = true;
	if (value == QLatin1String("iec"))  return DrawingStandard::Iec;
	if (value == QLatin1String("nfpa")) return DrawingStandard::Nfpa;
	if (known && !value.isEmpty()) *known = false;
	return DrawingStandard::AsBefore;
}

QString QETProject::drawingStandardText() const
{
	return m_project_properties.value(drawing_standard_key).toString();
}

QETProject::DrawingStandard QETProject::drawingStandard() const
{
	return m_drawing_standard;
}

/**
	@brief QETProject::setDrawingStandard
	As before removes the property, so the project saves exactly as one
	that never had it.
*/
void QETProject::setDrawingStandard(DrawingStandard standard)
{
	DiagramContext properties = m_project_properties;
	if (standard == DrawingStandard::AsBefore)
		properties.remove(drawing_standard_key);
	else
		properties.addValue(drawing_standard_key, drawingStandardName(standard));
	if (properties != m_project_properties) {
		setProjectProperties(properties);
		setModified(true);
	}
}

/**
	@brief QETProject::scaleName
	@return the name a scale is stored as: "mm", empty for Px
*/
QString QETProject::scaleName(Scale scale)
{
	switch (scale) {
		case Scale::Mm: return QStringLiteral("mm");
		case Scale::Px: break;
	}
	return QString();
}

/**
	@brief QETProject::scaleFromName
	@param name : a stored value, in any case, spaces around it ignored
	@param known : set to false for a value this QElectroTech does not
	know, which reads as Px
*/
QETProject::Scale QETProject::scaleFromName(const QString &name, bool *known)
{
	const QString value = name.trimmed().toLower();
	if (known) *known = true;
	if (value == QLatin1String("mm")) return Scale::Mm;
	if (known && !value.isEmpty()) *known = false;
	return Scale::Px;
}

QString QETProject::scaleText() const
{
	return m_project_properties.value(scale_key).toString();
}

QETProject::Scale QETProject::scale() const
{
	return m_scale;
}

/**
	@brief QETProject::refreshScaleCache
	Read the scale, the module M, the pixels per millimetre and the
	drawing standard from the project properties again. They are asked for
	each time something is drawn, so the strings are parsed once, whenever
	the properties change.
*/
void QETProject::refreshScaleCache()
{
	m_scale = scaleFromName(scaleText());
	m_drawing_standard = drawingStandardFromName(drawingStandardText());
	m_module_mm = moduleFromName(moduleText());
	m_px_per_mm = QetUnits::pxPerMmFor(m_module_mm);
}

/**
	@brief QETProject::setScale
	Px removes the property, so the project saves exactly as one that
	never had it.
*/
void QETProject::setScale(Scale scale)
{
	DiagramContext properties = m_project_properties;
	if (scale == Scale::Px)
		properties.remove(scale_key);
	else
		properties.addValue(scale_key, scaleName(scale));
	if (properties != m_project_properties) {
		setProjectProperties(properties);
		setModified(true);
	}
}

/**
	@brief QETProject::modulesMm
	@return the modules M IEC 61082-1 (5.7.3.2) allows, in mm
*/
QList<qreal> QETProject::modulesMm()
{
	return {1.8, 2.0, QetUnits::defaultModuleMm, 3.5, 5.0};
}

/**
	@brief QETProject::moduleName
	@return the name a module is stored as: "1.8", "2.0", "3.5", "5.0",
	empty for 2.5 (and for a value that is none of them)
*/
QString QETProject::moduleName(qreal module_mm)
{
	if (qFuzzyCompare(module_mm, QetUnits::defaultModuleMm)) return QString();
	for (qreal module : modulesMm())
		if (qFuzzyCompare(module_mm, module))
			return QString::number(module, 'f', 1);
	return QString();
}

/**
	@brief QETProject::moduleFromName
	@param name : a stored value, "2" and "2,0" read as 2.0, spaces around
	it ignored
	@param known : set to false for a value that is none of the modules,
	which reads as 2.5
*/
qreal QETProject::moduleFromName(const QString &name, bool *known)
{
	QString value = name.trimmed();
	value.replace(QLatin1Char(','), QLatin1Char('.'));
	if (known) *known = true;
	if (value.isEmpty()) return QetUnits::defaultModuleMm;
	bool ok = false;
	const qreal number = value.toDouble(&ok);
	if (ok)
		for (qreal module : modulesMm())
			if (qFuzzyCompare(number, module)) return module;
	if (known) *known = false;
	return QetUnits::defaultModuleMm;
}

QString QETProject::moduleText() const
{
	return m_project_properties.value(module_key).toString();
}

qreal QETProject::moduleMm() const
{
	return m_module_mm;
}

/**
	@brief QETProject::setModuleMm
	2.5 removes the property, so the project saves exactly as one that
	never had it. The pixels of the drawing are not rescaled: only what
	they mean on paper changes.
*/
void QETProject::setModuleMm(qreal module_mm)
{
	DiagramContext properties = m_project_properties;
	const QString name = moduleName(module_mm);
	if (name.isEmpty())
		properties.remove(module_key);
	else
		properties.addValue(module_key, name);
	if (properties != m_project_properties) {
		setProjectProperties(properties);
		setModified(true);
	}
}

/**
	@brief QETProject::pxPerMm
	@return 10 / moduleMm(): the pixels of one millimetre of paper
*/
qreal QETProject::pxPerMm() const
{
	return m_px_per_mm;
}

/**
	@brief QETProject::paperPxPerMm
	@return pxPerMm() in a project drawn to scale (Scale::Mm), 0 in a
	project in pixels, which has no pixels per millimetre: the caller
	keeps the 96 dpi or the 2 px/mm it always used
*/
qreal QETProject::paperPxPerMm() const
{
	return scale() == Scale::Mm ? m_px_per_mm : 0;
}

/**
	@brief QETProject::replaceProperties
	Makes \a context the project properties, and if the drawing scale or
	the module M changes, redraws what the scale draws: the thin lines of
	the symbols and the dimensions; if the drawing standard goes to or from
	IEC, letters the rows again. Both setters of the properties go through
	here.
*/
void QETProject::replaceProperties(const DiagramContext &context)
{
	const bool was_iec = drawingStandard() == DrawingStandard::Iec;
	const Scale old_scale = scale();
	const qreal old_px_per_mm = pxPerMm();
	const bool old_texts_clear = wireTextsClear();
	const qreal old_weights_px_per_mm = symbolWeightsPxPerMm();
	m_project_properties = context;
		//What the cache is going to hold, before it does
	const Scale new_scale = scaleFromName(scaleText());
	const qreal new_px_per_mm = QetUnits::pxPerMmFor(moduleFromName(moduleText()));
	const bool scale_changed = new_scale != old_scale
			|| !qFuzzyCompare(new_px_per_mm, old_px_per_mm);
		//Dimensions measure the drawing in mm: they say their bounds are
		//going to change while they still give the old ones, which is
		//what Qt keeps to paint the area they leave
	if (scale_changed)
		for (Diagram *diagram : diagrams())
			for (QGraphicsItem *item : diagram->items())
				if (auto *dimension = dynamic_cast<DimensionItem *>(item))
					dimension->projectScaleAboutToChange();
	refreshScaleCache();
		//Thin lines of the symbols are 0.18 mm in a project drawn to
		//scale, and so as many pixels as the module M says; the other
		//weights too when the project asks for it
	if (scale_changed
			|| !qFuzzyCompare(1 + symbolWeightsPxPerMm(), 1 + old_weights_px_per_mm))
	{
		for (Diagram *diagram : diagrams())
		{
			for (Element *element : diagram->elements())
				element->updateThinWeight();
			if (scale_changed) {
				for (QGraphicsItem *item : diagram->items())
					if (auto *dimension = dynamic_cast<DimensionItem *>(item))
						dimension->projectScaleChanged();
					//The boxes of a cabinet layout are in mm of paper too
				if (diagram->cabinetLayoutEnabled())
					diagram->resizeCabinetLayoutBoxes();
			}
		}
	}
		//IEC rows have no I and no O (BorderTitleBlock::rowLabel()): the
		//cells the folios name change. No folio is built for it (lazy
		//folios): only the letters change, not where anything is, so the
		//database renames the cells of the folios not built, whose rows it
		//keeps as the document gave them (relabelRows()). The database
		//first: the texts refreshed after it read their partners' cells.
	const bool iec = drawingStandard() == DrawingStandard::Iec;
	if (iec != was_iec)
	{
		m_data_base.updateDBForce();
		m_data_base.relabelRows(was_iec, iec);
		for (Diagram *diagram : folios())
		{
			diagram->refreshContents();
			diagram->border_and_titleblock.rowLettersChanged();
			diagram->update();
		}
	}
		//The texts of the wires placed automatically move off the other
		//wires, or back to the middle of their wire; a folio built later
		//places them so when it is built. The gap they keep is in mm: a
		//new scale places them again too.
	if (wireTextsClear() != old_texts_clear
			|| (scale_changed && wireTextsClear()))
		for (Diagram *diagram : builtFolios())
			for (Conductor *conductor : diagram->conductors())
				conductor->calculateTextItemPosition();
}

/**
	Use \a context as project-wide properties made available to child diagrams.
*/
void QETProject::setProjectProperties(const DiagramContext &context) {
	replaceProperties(context);
	storeSettings();
		//Folio and symbol texts are made from them
	markKeptFoliosStale();
	updateDiagramsFolioData();
	emit projectInformationsChanged(this);
}

/**
	@brief QETProject::setUnshownProjectProperties
	Like setProjectProperties(), for a change to properties no folio shows
	(the choices of the checks, CheckSettings): stored without refreshing
	the folios' texts (updateDiagramsFolioData()), which would build those
	not built yet and move a folio numbering. A change of drawing standard
	still letters the rows again (replaceProperties()).
*/
void QETProject::setUnshownProjectProperties(const DiagramContext &context) {
	replaceProperties(context);
	storeSettings();
}

/**
 * @brief QETProject::terminalStrip
 * @return a QVector who contain all terminal strip owned by this project
 */
QVector<TerminalStrip *> QETProject::terminalStrip() const {
	return m_terminal_strip_vector;
}

/**
 * @brief QETProject::newTerminalStrip
 * @param installation : installation of the terminal strip
 * @param location : location of the terminal strip
 * @param name : name of the terminal strip
 * @return Create a new terminal strip with this project as parent.
 * You can retrieve this terminal strip at any time by calling the function
 * QETProject::terminalStrip()
 */
TerminalStrip *QETProject::newTerminalStrip(QString installation, QString location, QString name)
{
	auto ts = new TerminalStrip(installation,
								location,
								name,
								this);

	m_terminal_strip_vector.append(ts);
	watchTerminalStrip(ts);
	emit terminalStripAdded(ts);
	return ts;
}

/**
 * @brief QETProject::watchTerminalStrip
 * The spare terminals of @a strip (on no folio) are lines of the
 * nomenclature : keep the database up to date with them.
 * @param strip
 * @param watch : false to stop watching @a strip
 */
void QETProject::watchTerminalStrip(TerminalStrip *strip, bool watch)
{
	if (!strip) {
		return;
	}
	disconnect(strip, nullptr, &m_data_base, nullptr);
	if (watch) {
			//Whatever the strip saves is written through to the database
		auto store = [this, strip] {m_data_base.storeTerminalStrip(strip);};
		connect(strip, &TerminalStrip::orderChanged, &m_data_base, store);
		connect(strip, &TerminalStrip::dataChanged, &m_data_base, store);
		connect(strip, &TerminalStrip::bridgeChanged, &m_data_base, store);
		connect(strip, &TerminalStrip::bridgeColorChanged, &m_data_base, store);
			//The symbols joined as one terminal, the bridges or a function
			//separation may have changed: with them what is one potential
		auto texts = [this] {queuePotentialTexts();};
		connect(strip, &TerminalStrip::orderChanged, &m_data_base, texts);
		connect(strip, &TerminalStrip::dataChanged, &m_data_base, texts);
		connect(strip, &TerminalStrip::bridgeChanged, &m_data_base, texts);
			//After it: this tells the parts tables to read the database
		connect(strip, &TerminalStrip::orderChanged, &m_data_base, &projectDataBase::spareTerminalsChanged);
		connect(strip, &TerminalStrip::dataChanged, &m_data_base, &projectDataBase::spareTerminalsChanged);
		store();
	}
	if (!watch) {
		m_data_base.forgetTerminalStrip(strip->uuid());
	}
		//Its joins come and go with it: an undo brings a strip back with
		//the joins made already
	queuePotentialTexts();
		//The layout is saved only while there are strips: the first one
		//added and the last one removed change the settings
	if (m_terminal_strip_vector.count() == (watch ? 1 : 0)) {
		storeSettings();
	}
	m_data_base.spareTerminalsChanged();
}

/**
 * @brief QETProject::addTerminalStrip
 * Add \p strip to the terminal strip list of the project.
 * The project of \p strip must this project
 * @param strip
 * @return true if successfully added
 */
bool QETProject::addTerminalStrip(TerminalStrip *strip)
{
	if (strip->parent() != this)
		return false;

	if (m_terminal_strip_vector.contains(strip))
		return true;

	m_terminal_strip_vector.append(strip);
	watchTerminalStrip(strip);
	emit terminalStripAdded(strip);
	return true;
}

/**
 * @brief QETProject::removeTerminalStrip
 * Remove \p strip from the terminal strip list of this project.
 * Strip is removed from the list but not deleted.
 * @param strip
 * @return true if successfully removed.
 */
bool QETProject::removeTerminalStrip(TerminalStrip *strip)
{
	const bool removed_ = m_terminal_strip_vector.removeOne(strip);
	if (removed_) {
		watchTerminalStrip(strip, false);
		emit terminalStripRemoved(strip);
	}
	return removed_;
}

/**
 * @brief QETProject::cables
 * @return every cable of this project
 */
QVector<Cable *> QETProject::cables() const {
	return m_cables;
}

/**
 * @brief QETProject::newCable
 * Create a cable owned by this project and watch it: whenever it changes,
 * the cable field of every conductor it feeds is worked out again.
 * @return the new cable
 */
Cable *QETProject::newCable()
{
	auto cable = new Cable(this);
	addCable(cable);
	return cable;
}

/**
 * @brief QETProject::addCable
 * @param cable
 * @return true when the cable is now held by this project
 */
bool QETProject::addCable(Cable *cable)
{
	if (!cable || cable->parent() != this)
		return false;

	if (m_cables.contains(cable))
		return true;

	m_cables.append(cable);
	m_data_base.queueCables();
	connect(cable, &Cable::changed, this, [this]() {
		m_data_base.queueCables();
		CableManager::refreshLabels(this);
		setModified(true);
	});
	emit cableAdded(cable);
	return true;
}

/**
	@brief QETProject::setCircuits
	The project's circuit types and instances become @p circuits
	(CircuitSetCommand, for the undo stack)
*/
void QETProject::setCircuits(const CircuitSet &circuits)
{
	if (circuits == m_circuits) return;
	m_circuits = circuits;
	m_circuit_items = m_circuits.itemInstances();
	m_circuit_symbols = m_circuits.symbolsUsed();
	m_data_base.queueCircuits();
	setModified(true);
	emit circuitsChanged();
}

/**
 * @brief QETProject::removeCable
 * Cable is removed from the list but not deleted, so an undo command can
 * put it back.
 * @param cable
 * @return true when the cable was in the list
 */
bool QETProject::removeCable(Cable *cable) {
	if (!m_cables.removeOne(cable))
		return false;

	disconnect(cable, nullptr, this, nullptr);
	m_data_base.queueCables();

		//A cable which is no longer one of ours stops writing its labels
		//into the conductors it used to feed.
	CableManager::refreshLabels(this);
	setModified(true);
	emit cableRemoved(cable);
	return true;
}

/**
 * @brief QETProject::bridges
 * @return every bridge of this project
 */
QVector<Bridge *> QETProject::bridges() const {
	return m_bridges;
}

/**
 * @brief QETProject::newBridge
 * Create a bridge owned by this project.
 * @return the new bridge
 */
Bridge *QETProject::newBridge()
{
	auto bridge = new Bridge(this);
	addBridge(bridge);
	return bridge;
}

/**
 * @brief QETProject::addBridge
 * @param bridge
 * @return true when the bridge is now held by this project
 */
bool QETProject::addBridge(Bridge *bridge)
{
	if (!bridge || bridge->parent() != this)
		return false;

	if (m_bridges.contains(bridge))
		return true;

	m_bridges.append(bridge);
	m_data_base.queueBridges();
	connect(bridge, &Bridge::changed, this, [this]() {
		m_data_base.queueBridges();
		queuePotentialTexts();
		setModified(true);
	});
	queuePotentialTexts();
	emit bridgeAdded(bridge);
	return true;
}

/**
 * @brief QETProject::removeBridge
 * Bridge is removed from the list but not deleted, so an undo command
 * can put it back.
 * @param bridge
 * @return true when the bridge was in the list
 */
bool QETProject::removeBridge(Bridge *bridge)
{
	if (!m_bridges.removeOne(bridge))
		return false;

	disconnect(bridge, nullptr, this, nullptr);
	m_data_base.queueBridges();
	queuePotentialTexts();
	setModified(true);
	emit bridgeRemoved(bridge);
	return true;
}

/**
 * @brief QETProject::diagramByUuid
 * @param uuid
 * @return the folio with that identity, or nullptr. A cable section says
 * which folio it is drawn on by identity, since folios are reordered and
 * renumbered freely.
 */
Diagram *QETProject::diagramByUuid(const QUuid &uuid)
{
	if (uuid.isNull()) return nullptr;
	for (Diagram *diagram : m_diagrams_list) {
		if (diagram && diagram->uuid() == uuid) return diagram;
	}
	return nullptr;
}

/**
	Cette methode sert a reperer un projet vide, c-a-d un projet identique a ce
	que l'on obtient en faisant Fichier > Nouveau.
	@return true si les schemas, la collection embarquee ou les proprietes de ce
	projet ont ete modifies.
	Concretement, le projet doit avoir un titre vide et ni ses schemas ni sa
	collection embarquee ne doivent avoir ete modifies.
	@see diagramsWereModified(), embeddedCollectionWasModified()
*/
bool QETProject::projectWasModified()
{

	if ( projectOptionsWereModified()    ||
		 !m_undo_stack -> isClean()       ||
		 m_titleblocks_collection.templates().count() )
		return(true);

	else
		return(false);
}

/**
	Indique a chaque schema du projet quel est son numero de folio et combien de
	folio le projet contient.
*/
/**
	@brief QETProject::projectWideProperties
	@return the project's properties as every folio's title block sees them:
	the user's project properties plus the project's title, path and file name.
*/
DiagramContext QETProject::projectWideProperties()
{
	DiagramContext project_wide_properties = m_project_properties;
	project_wide_properties.addValue("projecttitle", title());
	project_wide_properties.addValue("projectpath", filePath());
	project_wide_properties.addValue("projectfilename", QFileInfo(filePath()).completeBaseName());
	return project_wide_properties;
}

void QETProject::updateDiagramsFolioData()
{
	int total_folio = m_diagrams_list.count();

	const DiagramContext project_wide_properties = projectWideProperties();

		//While the folios are read, each one asks as its title block is
		//read: only that folio, the last one so far, needs its data then,
		//and every folio gets it again once all are read (readDiagramsXml()).
		//Walking every folio each time made a 136-folio open spend 0.7 s
		//here. Not once a folio numbered with %autonum is read: each pass
		//moves its counter, so the passes must stay as they were.
	int first = 0;
	if (m_reading_folios && total_folio) {
		const BorderTitleBlock &last = m_diagrams_list.last()->border_and_titleblock;
		if (last.folio().contains("%autonum") && !last.autoPageNum().isNull())
			m_reading_autonum_folio = true;
		if (!m_reading_autonum_folio)
			first = total_folio - 1;
	}

	for (int i = first ; i < total_folio ; ++ i)
	{
		QString autopagenum = m_diagrams_list[i]->border_and_titleblock.autoPageNum();
		NumerotationContext nC = folioAutoNum(autopagenum);
		NumerotationContextCommands nCC = NumerotationContextCommands(nC);

		if ((m_diagrams_list[i]->border_and_titleblock.folio().contains("%autonum")) &&
			(!autopagenum.isNull()))
		{
			m_diagrams_list[i] -> border_and_titleblock.setFolioData(i + 1, total_folio, nCC.toRepresentedString(), project_wide_properties);
			m_diagrams_list[i]->project()->addFolioAutoNum(autopagenum,nCC.next());
		}
		else {
			m_diagrams_list[i] -> border_and_titleblock.setFolioData(i + 1, total_folio, nullptr, project_wide_properties);
		}

		if (i > 0)
		{
			m_diagrams_list.at(i)->border_and_titleblock.setPreviousFolioNum(m_diagrams_list.at(i-1)->border_and_titleblock.finalfolio());
			m_diagrams_list.at(i-1)->border_and_titleblock.setNextFolioNum(m_diagrams_list.at(i)->border_and_titleblock.finalfolio());

			if (i == total_folio-1) {
				m_diagrams_list.at(i)->border_and_titleblock.setNextFolioNum(QString());
			}
		}
		else {
			m_diagrams_list.at(i)->border_and_titleblock.setPreviousFolioNum(QString());
		}
	}

	for (int i = first ; i < total_folio ; ++ i) {
		m_diagrams_list.at(i)->update();
	}

		//The numbers just worked out are the ones a formula makes a label
		//of, and what each symbol stores of its own label was written
		//under the ones before: the database writes them again at its
		//next update, which saving the project always is
		//(@sa projectDataBase::folioNumbersChanged())
	m_data_base.folioNumbersChanged();
}

/**
	Inform each diagram that the \a template_name title block changed.
	@param collection Title block templates collection
	@param template_name Name of the changed template
*/
void QETProject::updateDiagramsTitleBlockTemplate(TitleBlockTemplatesCollection *collection, const QString &template_name) {
	Q_UNUSED(collection)

	foreach (Diagram *diagram, m_diagrams_list) {
		diagram -> titleBlockTemplateChanged(template_name);
	}
}

/**
	Inform each diagram that the \a template_name title block is about to be removed.
	@param collection Title block templates collection
	@param template_name Name of the removed template
*/
void QETProject::removeDiagramsTitleBlockTemplate(TitleBlockTemplatesCollection *collection, const QString &template_name) {
	Q_UNUSED(collection)

	// warn diagrams that the given template is about to be removed
	foreach (Diagram *diagram, m_diagrams_list) {
		diagram -> titleBlockTemplateRemoved(template_name);
	}
}

/**
	Handles the fact that a diagram changed the title block template it uses
	@param template_name Name of the template
*/
void QETProject::usedTitleBlockTemplateChanged(const QString &template_name) {
	emit diagramUsedTemplate(embeddedTitleBlockTemplatesCollection(), template_name);
}

#include "elementprovider.h"
#include "qetgraphicsitem/reportelement.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/elementtextitemgroup.h"
#include "qetgraphicsitem/terminal.h"
#include "qetgraphicsitem/conductor.h"

namespace {
/**
	@brief reportMatchKey
	The string two folio reports must share to be chained together: the
	label each of them carries, or the function of the wire its terminal
	holds -- the wire the report reads its texts from
	(DynamicElementTextItem::setPotentialConductor). A report without a
	terminal, without a wire, or whose value is empty has no key and is
	never chained.
	@param report the report to read
	@param key what this project chains by
	@return the key of \a report, empty when it has none
*/
QString reportMatchKey(const ReportElement *report, QETProject::ReportLinkKey key)
{
	if (key == QETProject::ReportLinkKey::Label) {
		return report->elementInformations()
				.value(QStringLiteral("label")).toString().trimmed();
	}
	const QList<Terminal *> terminals = report->terminals();
	if (terminals.isEmpty()) {
		return QString();
	}
		//Of a wire: a pipe or a signal line has no function
	const Conductor *wire = Conductor::firstWire(terminals.first()->conductors());
	return wire ? wire->properties().m_function.trimmed() : QString();
}
}

/**
	@brief QETProject::starReportName
	The name a star report (@sa Element::isReportStar()) gathers its
	reports by: its label, else the function of the wire its terminal
	holds, else that wire's number. Empty when it has none.
*/
QString QETProject::starReportName(const ReportElement *report)
{
	if (!report) return QString();
	const QString label = reportMatchKey(report, ReportLinkKey::Label);
	if (!label.isEmpty()) return label;
	const QString function = reportMatchKey(report, ReportLinkKey::Function);
	if (!function.isEmpty()) return function;
	const QList<Terminal *> terminals = report->terminals();
	if (terminals.isEmpty() || terminals.first()->conductors().isEmpty())
		return QString();
		//Its first wire, else its first pipe or signal line
	const QList<Conductor *> lines = terminals.first()->conductors();
	const Conductor *wire = Conductor::firstWire(lines);
	return (wire ? wire : lines.first())->properties().text.trimmed();
}

/**
	@brief QETProject::starReportCandidates
	@return the free reports of the other kind that @p star would take if
	it were a star: on another folio, of the same name (starReportName()),
	in folio order. A report that is a star itself is left out.
*/
QList<ReportElement *> QETProject::starReportCandidates(const ReportElement *star)
{
	QList<ReportElement *> out;
	if (!star) return out;
	const QString name = starReportName(star);
	if (name.isEmpty()) return out;
		//A folio not built yet is built only when the database rows of
		//a free report of the other kind on it may give that name: its
		//label, else its wire's function, else its wire's number
	const ElementData::Types inverse_kind(star->linkType() == Element::NextReport
			? ElementData::PreviousReport : ElementData::NextReport);
	const QList<projectDataBase::FolioSymbol> unbuilt = unbuiltSymbols(inverse_kind, true);
	if (!unbuilt.isEmpty()) {
		QList<QUuid> uuids;
		for (const projectDataBase::FolioSymbol &symbol : unbuilt)
			uuids << symbol.uuid;
		const QHash<QUuid, projectDataBase::LinkRow> rows = m_data_base.linkRows(uuids);
		QSet<QUuid> named;
		for (const QUuid &uuid : std::as_const(uuids)) {
			const auto row = rows.constFind(uuid);
			QString saved;
			if (row != rows.constEnd()) {
				saved = row->label.trimmed();
				if (saved.isEmpty()) saved = row->wire_function.trimmed();
				if (saved.isEmpty()) saved = row->wire_number.trimmed();
			}
				//No row or no name in it: built to look, as before
			if (saved.isEmpty() || saved == name)
				named.insert(uuid);
		}
		if (!named.isEmpty())
			buildFoliosHoldingSymbols(named);
	}
	const int inverse = star->linkType() == Element::NextReport
			? Element::PreviousReport : Element::NextReport;
	for (Diagram *diagram : m_diagrams_list) {
		if (diagram == star->diagram()) continue;
		for (QGraphicsItem *item : diagram->items()) {
			auto *report = dynamic_cast<ReportElement *>(item);
			if (!report || report->linkType() != inverse || !report->isFree()
					|| report->isReportStar()
					|| !LinkElementCommand::reportsShareMedium(star, report))
				continue;
			if (starReportName(report) == name)
				out << report;
		}
	}
	return out;
}

void QETProject::scheduleAutoLink()
{
	if (!m_chained_reports || m_pending_auto_link) {
		return;
	}
	m_pending_auto_link = true;
	QTimer::singleShot(0, this, [this]() {
		m_pending_auto_link = false;
		autoLinkReportElements();
	});
}

/**
	@brief QETProject::reportKeySourceChanged
	A wire of a folio report was added to its terminal, taken off it, or
	the function of a wire took another value. When that function is what
	chains this project (ReportLinkKey::Function) it is what holds a chain
	together: a link whose two reports do not share it any more does not
	describe the drawing and is made again -- what a changed label does in
	a project chaining by the label (ChangeElementInformationCommand).
	Only the reports @p conductor ends on are looked at: a link elsewhere
	in the project is nobody's to take away. The chains of the names they
	are in are made again: a report that took another name may sit between
	two that were chained, and the chain has to go around it -- so every
	link of those names goes, whoever made it.
	@param conductor the wire that changed; every report is looked at when
	it is null
*/
void QETProject::reportKeySourceChanged(Conductor *conductor)
{
	if (m_report_keys_held || !chainsByWireFunction()) {
		return;
	}
		//A project opening keeps the links its file has, whoever made
		//them: the names of the wires say nothing about that until the
		//user edits one of them
	if (m_state == ProjectParsingRunning) {
		return;
	}
		//The chains are looked over again at once: what the change leaves
		//free is made again by the chaining in the next turn of the event
		//loop, and an undo brings its links back after this has run
	recheckReportKeys(conductor);
}

/**
	@brief QETProject::recheckReportKeys
	The chains of the names the changed wires carry are made again: a
	report that took another name may sit between two that were chained,
	and the chain has to go around it -- so every link of those names
	goes, whoever made it.
	@param conductor the wire that changed; every report is looked at when
	it is null
*/
void QETProject::recheckReportKeys(Conductor *conductor)
{
	QList<ReportElement *> touched;
	if (conductor) {
		for (Terminal *terminal : {conductor->terminal1, conductor->terminal2}) {
			ReportElement *report = terminal
					? dynamic_cast<ReportElement*>(
						  terminal->parentElement()) : nullptr;
			if (report && !touched.contains(report)) {
				touched << report;
			}
		}
	} else {
		ElementProvider ep(this);
		for (const QPointer<Element> &elmt_ptr : ep.find(ElementData::AllReport)) {
			ReportElement *report = dynamic_cast<ReportElement*>(elmt_ptr.data());
			if (report && !touched.contains(report)) {
				touched << report;
			}
		}
	}
		//The names the chains are made again for: what these reports are
		//called now, and what the partner of a linked one is called --
		//the name it left
	QSet<QString> names;
	for (ReportElement *report : std::as_const(touched)) {
		names << reportMatchKey(report, m_chained_reports_key);
		ReportElement *partner = dynamic_cast<ReportElement*>(
				report->linkedElements().value(0));
		if (partner) {
			names << reportMatchKey(partner, m_chained_reports_key);
		}
	}
	names.remove(QString());
	if (names.isEmpty()) {
		return;
	}
	ElementProvider ep(this);
	for (const QPointer<Element> &elmt_ptr : ep.find(ElementData::AllReport)) {
		ReportElement *report = dynamic_cast<ReportElement*>(elmt_ptr.data());
		if (report && !report->isFree()
				&& names.contains(reportMatchKey(report, m_chained_reports_key))) {
			report->unlinkAllElements();
		}
	}
	scheduleAutoLink();
}

/**
	@brief QETProject::dissolveReportLinks
	Take away every folio report link of this project. The chains a
	project has were made with one key: when the project starts chaining
	by another they do not describe what the new one pairs, so they go
	and are made again from it.
*/
void QETProject::dissolveReportLinks()
{
	ElementProvider ep(this);
	for (const QPointer<Element> &elmt_ptr : ep.find(ElementData::AllReport)) {
		if (!elmt_ptr) {
			continue;
		}
		if (!elmt_ptr->isFree()) {
			elmt_ptr->unlinkAllElements();
		}
	}
}

/**
	@brief QETProject::refreshReportTexts
	Make sure every report shows the text matching its current link state.
*/
void QETProject::refreshReportTexts()
{
	ElementProvider ep(this);
	for (const QPointer<Element> &elmt_ptr : ep.find(ElementData::AllReport)) {
		if (!elmt_ptr) {
			continue;
		}
		ReportElement *report = dynamic_cast<ReportElement*>(elmt_ptr.data());
		if (!report) {
			continue;
		}
		for (DynamicElementTextItem *deti : report->dynamicTextItems()) {
			deti->refreshReportText();
		}
		for (ElementTextItemGroup *group : report->textGroups()) {
			for (DynamicElementTextItem *deti : group->texts()) {
				deti->refreshReportText();
			}
		}
	}
}

void QETProject::autoLinkReportElements()
{
	if (!m_chained_reports) {
		return;
	}

	ElementProvider ep(this);
	const QVector<QPointer<Element>> all_report_elmts = ep.find(ElementData::AllReport);

	QHash<QString, QList<ReportElement*>> freeReports;
	QHash<QString, QList<ReportElement*>> stars;
		//Two reports of the same key on different media are not chained: a
		//wire does not go on as a pipe on another folio
	const auto keyOf = [this](const ReportElement *report) {
		const QString key = reportMatchKey(report, m_chained_reports_key);
		const QList<Terminal *> terminals = report->terminals();
		if (key.isEmpty() || terminals.isEmpty()
				|| terminals.first()->medium() == TerminalData::Electrical)
			return key;
		return key + QChar(0x1f) + TerminalData::mediumToString(terminals.first()->medium());
	};

	for (const auto &elmt_ptr : all_report_elmts) {
		if (!elmt_ptr) continue;
		ReportElement *report = dynamic_cast<ReportElement*>(elmt_ptr.data());
		if (!report) continue;

		// A star takes the free reports of its key even when it has
		// links already (@sa Element::isReportStar())
		if (report->isReportStar()) {
			const QString key = keyOf(report);
			if (!key.isEmpty()) {
				stars[key].append(report);
			}
			continue;
		}

		// Only auto-link reports that are currently unlinked (isFree() == true)
		// and have a non-empty key! Never overwrite existing or manual links.
		if (report->isFree()) {
			const QString key = keyOf(report);
			if (!key.isEmpty()) {
				freeReports[key].append(report);
			}
		}
	}

	bool linked_any = false;

		// A star first: every free report of the other kind with its key,
		// on another folio, goes to it -- one +24V out to many sheets
	for (auto it = stars.begin(); it != stars.end(); ++it) {
		QList<ReportElement*> &free = freeReports[it.key()];
		for (ReportElement *star : std::as_const(it.value())) {
			const int inverse = star->linkType() == Element::NextReport
					? Element::PreviousReport : Element::NextReport;
			for (int i = 0; i < free.size(); ) {
				ReportElement *other = free.at(i);
				if (other->linkType() == inverse && other->diagram() != star->diagram()
						&& !other->isReportStar()) {
					star->linkToElement(other);
					linked_any = true;
					free.removeAt(i);
				} else {
					++i;
				}
			}
		}
	}

	for (auto it = freeReports.begin(); it != freeReports.end(); ++it) {
		QList<ReportElement*> &reports = it.value();
		if (reports.size() < 2) continue;

		std::sort(reports.begin(), reports.end(), [this](ReportElement *a, ReportElement *b) {
			int idxA = m_diagrams_list.indexOf(a->diagram());
			int idxB = m_diagrams_list.indexOf(b->diagram());
			if (idxA != idxB) return idxA < idxB;
			if (a->scenePos().x() != b->scenePos().x()) return a->scenePos().x() < b->scenePos().x();
			return a->scenePos().y() < b->scenePos().y();
		});

		QList<ReportElement*> unmatched_next;
		QList<ReportElement*> unmatched_prev;

		auto takeOnOtherDiagram = [](QList<ReportElement*> &list, Diagram *diagram) -> ReportElement* {
			for (int i = 0; i < list.size(); ++i) {
				if (list.at(i)->diagram() != diagram) {
					return list.takeAt(i);
				}
			}
			return nullptr;
		};

		auto linkPair = [&linked_any](ReportElement *next_rep, ReportElement *prev_rep) {
			if (next_rep->isFree() && prev_rep->isFree()) {
				next_rep->linkToElement(prev_rep);
				linked_any = true;
			}
		};

		for (ReportElement *report : reports) {
			if (report->linkType() == Element::NextReport) {
				unmatched_next.append(report);
			} else if (report->linkType() == Element::PreviousReport) {
				if (ReportElement *next_rep = takeOnOtherDiagram(unmatched_next, report->diagram())) {
					linkPair(next_rep, report);
				} else {
					unmatched_prev.append(report);
				}
			}
		}

		// Backward cross-references (e.g., Folio 5 to Folio 2)
		for (int i = 0; i < unmatched_next.size(); ) {
			ReportElement *next_rep = unmatched_next.at(i);
			if (ReportElement *prev_rep = takeOnOtherDiagram(unmatched_prev, next_rep->diagram())) {
				linkPair(next_rep, prev_rep);
				unmatched_next.removeAt(i);
			} else {
				++i;
			}
		}
		// NOTE: Never pair on the same diagram! Any remaining reports stay unlinked.
	}

	if (linked_any) {
		setModified(true);
	}

	// Make sure every report shows the text matching its current link state.
	refreshReportTexts();
}
