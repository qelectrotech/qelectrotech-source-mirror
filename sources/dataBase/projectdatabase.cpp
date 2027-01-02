/*
		Copyright 2006-2026 QElectroTech Team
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
#include "projectdatabase.h"
#include <qetversion.h>
#include "sqlreadonly.h"

#include <autoNum/assignvariables.h>
#include <bordercelllabels.h>
#include <borderproperties.h>
#include <bordertitleblock.h>
#include <diagram.h>
#include <container/qetcontainer.h>
#include <diagramposition.h>
#include <elementprovider.h>
#include <itemgroups.h>
#include <qetapp.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/diagramimageitem.h>
#include <qetgraphicsitem/dimensionitem.h>
#include <qetgraphicsitem/cabinetlayoutreferenceitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <qetgraphicsitem/ViewItem/qetgraphicstableitem.h>
#include <qetgraphicsitem/terminal.h>
#include <xml/terminalstripitemxml.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <qet.h>
#include <titleblockproperties.h>
#include <ElementsCollection/xmlelementcollection.h>
#include <titleblock/templatescollection.h>
#include <properties/elementdata.h>
#include <TerminalStrip/GraphicsItem/terminalstripitem.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <cable/cable.h>
#include <bridge/bridge.h>

#include <QDir>
#include <QLocale>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QDate>
#include <QCryptographicHash>
#include <QDomDocument>

#include <functional>
#include <QMetaEnum>
#include <QTextDocument>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlDriver>
#include <QSqlError>
#include <QSqlRecord>
#include <QTransform>
#include <optional>





/**
	@brief projectDataBase::projectDataBase
	Default constructor
	@param project : project from the database work
	@param parent : parent QObject
*/
projectDataBase::projectDataBase(QETProject *project, QObject *parent) :
	QObject(parent),
	m_project(project)
{
	createDataBase();
	connect(m_project, &QETProject::diagramAdded, [this](QETProject *, Diagram *diagram) {
		this->addDiagram(diagram);
	});
	connect(m_project, &QETProject::diagramRemoved, [this](QETProject *, Diagram *diagram) {
		this->removeDiagram(diagram);
	});
	connect(m_project, &QETProject::projectDiagramsOrderChanged, [this]()
	{
			//Only the folios' places: the rows are put in the new order
		m_content_changed = true;
		m_rows_in_folio_order = false;
		m_folio_places_changed = true;
		updateFolioPositions();
		emit dataBaseUpdated();
	});
}

/**
	@brief projectDataBase::~projectDataBase
	Destructor
*/
projectDataBase::~projectDataBase()
{
		//A clean close: what the folios' teardown wrote is not kept, and the
		//working copy goes (a crash leaves it as at the last commit)
	if (m_working_copy) {
		m_data_base.rollback();
	}
	m_data_base.close();
	if (m_working_copy) {
		removeWorkingCopy();
	}
}

/**
	@brief projectDataBase::openWorkingCopy
	Open the database in a file of its own, the working copy, in
	QET_WORKING_COPY_DIR or else QETApp::dataDir()/working-copies when
	backups are on, with a lock file beside it held while the project is
	open. In WAL mode without shared memory (locking_mode=EXCLUSIVE, set
	first): no -shm file, and no other connection can open it.
	@return false if there is none: the database is then made in memory, as
	with backups off, with one warning if the file could not be made
*/
bool projectDataBase::openWorkingCopy()
{
	if (qEnvironmentVariableIsEmpty("QET_WORKING_COPY_DIR") && !QETProject::backupEnabled()) {
		return false;
	}
	const QString dir = workingCopyDir();
	const QString base = QDir(dir).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
	auto lock = std::make_unique<QLockFile>(base + QStringLiteral(".lock"));
	if (!QDir().mkpath(dir) || !lock->tryLock(0)) {
		qWarning() << "projectDataBase: no working copy in" << dir << ", the database stays in memory";
		return false;
	}
	m_data_base.setDatabaseName(base + QStringLiteral(".sqlite"));
	if (!m_data_base.open()) {
		qWarning() << "projectDataBase: no working copy in" << dir << ":"
				   << m_data_base.lastError().text() << ", the database stays in memory";
		m_data_base.setDatabaseName(QString());
		return false;
	}
	QSqlQuery query(m_data_base);
	for (const char *pragma : {"PRAGMA temp_store = MEMORY", "PRAGMA locking_mode = EXCLUSIVE",
							   "PRAGMA journal_mode = WAL", "PRAGMA synchronous = NORMAL",
							   "PRAGMA cache_size = -65536"})
		if (!query.exec(QLatin1String(pragma))) {
			qWarning() << "projectDataBase:" << pragma << query.lastError().text();
		}
	m_working_copy_path = base + QStringLiteral(".sqlite");
	m_working_copy_lock = std::move(lock);
	m_opened = QDateTime::currentDateTimeUtc();
	return true;
}

/**
	@brief projectDataBase::workingCopyDir
	@return where working copies are made: QET_WORKING_COPY_DIR, or else
	QETApp::dataDir()/working-copies
*/
QString projectDataBase::workingCopyDir()
{
	const QString dir = qEnvironmentVariable("QET_WORKING_COPY_DIR");
	return dir.isEmpty() ? QETApp::dataDir() + QStringLiteral("/working-copies") : dir;
}

/**
	@brief projectDataBase::removeWorkingCopy
	Delete the working copy's files, the connection closed, then release
	its lock
*/
void projectDataBase::removeWorkingCopy()
{
	for (const char *suffix : {"", "-wal", "-shm", "-journal"})
		QFile::remove(m_working_copy_path + QLatin1String(suffix));
	m_working_copy_lock.reset();
}

/**
	@brief projectDataBase::endTransaction
	Commit the transaction the working copy keeps open (VACUUM INTO, a
	commit): what it holds is then in the file
*/
void projectDataBase::endTransaction()
{
	if (m_working_copy && !m_data_base.commit()) {
		qWarning() << "projectDataBase: working copy commit:" << m_data_base.lastError().text();
	}
}

/**
	@brief projectDataBase::beginTransaction
	Open the transaction the working copy keeps open: nothing written until
	the next commit reaches the file
*/
void projectDataBase::beginTransaction()
{
	if (m_working_copy && !m_data_base.transaction()) {
		qWarning() << "projectDataBase: working copy begin:" << m_data_base.lastError().text();
	}
}

/**
	@brief projectDataBase::totalChanges
	@return the rows changed through the connection since it was opened
*/
qint64 projectDataBase::totalChanges() const
{
	QSqlQuery query(m_data_base);
	return query.exec(QStringLiteral("SELECT total_changes()")) && query.next()
			? query.value(0).toLongLong() : -1;
}

/**
	@brief projectDataBase::workingCopyOpened
	The project is open: the first commit, which writes it all, marks the
	working copy ready (a copy left by a crash during the open is never
	one to recover). From now on anything changed outside the undo stack
	is committed within a second.
*/
void projectDataBase::workingCopyOpened()
{
	if (!m_working_copy || m_working_copy_ready) {
		return;
	}
	m_working_copy_ready = true;
	commitWorkingCopy();
	m_working_copy_poll = new QTimer(this);
	m_working_copy_poll->setInterval(1000);
	connect(m_working_copy_poll, &QTimer::timeout, this, [this]() {
		if (m_update_blocked || (m_project && m_project->isFileReadOnly())) {
			return;
		}
			//The second writes the queues the first leaves after a rebuild
		refresh();
		refresh();
		if (totalChanges() != m_committed_changes) {
			commitWorkingCopy();
		}
	});
	m_working_copy_poll->start();
}

/**
	@brief projectDataBase::commitWorkingCopy
	Bring every table up to date, note in working_copy when and whether
	the project then differed from its file, and commit. Not while a bulk
	operation or a folio build holds the tables back, nor for a project
	opened read-only (it never has a ready copy): the poll commits later.
*/
void projectDataBase::commitWorkingCopy()
{
	if (!m_working_copy_ready || m_update_blocked || !m_project || m_project->isFileReadOnly()) {
		return;
	}
		//The second writes the queues the first leaves after a rebuild
	refresh();
	refresh();
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("UPDATE working_copy SET project_file = :file, committed = :committed, "
								 "modified = :modified, ready = 1"));
	query.bindValue(QStringLiteral(":file"), m_project->filePath());
	query.bindValue(QStringLiteral(":committed"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
	query.bindValue(QStringLiteral(":modified"), int(m_project->projectOptionsWereModified()
													 || (m_project->undoStack() && !m_project->undoStack()->isClean())));
	if (!query.exec()) {
		qWarning() << "projectDataBase: working_copy row:" << query.lastError().text();
	}
	endTransaction();
	m_committed_changes = totalChanges();
	beginTransaction();
}

/**
	@brief projectDataBase::writeWorkingCopy
	Write @p project_file from the working copy @p working_copy, left by a
	QElectroTech that ended: its file and its WAL are copied, the copy
	opened (which puts the WAL's commits in) and taken out of WAL mode,
	then written as writeDocument() does.
*/
bool projectDataBase::writeWorkingCopy(const QString &working_copy, const QString &project_file, QString *error)
{
	QTemporaryDir dir;
	const QString copy = dir.filePath(QStringLiteral("working-copy.sqlite"));
	if (!dir.isValid() || !QFile::copy(working_copy, copy)
		|| (QFile::exists(working_copy + QStringLiteral("-wal"))
			&& !QFile::copy(working_copy + QStringLiteral("-wal"), copy + QStringLiteral("-wal")))) {
		if (error) *error = QStringLiteral("cannot copy %1").arg(working_copy);
		return false;
	}
	const QString connection = QStringLiteral("qet_working_copy_") + QUuid::createUuid().toString();
	bool ok = false;
	{
		QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
		db.setDatabaseName(copy);
		ok = db.open();
		QSqlQuery query(db);
		ok = ok && query.exec(QStringLiteral("PRAGMA journal_mode = DELETE"));
		if (!ok && error) {
			*error = db.isOpen() ? query.lastError().text() : db.lastError().text();
		}
			//Not ready: QElectroTech stopped while opening the project, the
			//tables are not all there
		if (ok && !(query.exec(QStringLiteral("SELECT ready FROM working_copy")) && query.next()
					&& query.value(0).toInt() == 1)) {
			ok = false;
			if (error) *error = QStringLiteral("the working copy is not ready (QElectroTech stopped while opening the project)");
		}
		query = QSqlQuery();
		db.close();
	}
	QSqlDatabase::removeDatabase(connection);
	return ok && writeDocument(copy, project_file, error);
}

static ElementData::Types allElementTypes();

/**
	@brief projectDataBase::updateDB
	Up to date the content of the data base.
	Emit the signal dataBaseUpdated
*/
void projectDataBase::updateDB()
{
		//A bulk operation is in progress and updates the database itself once
		//it is done : rebuilding now would only be thrown away by that final
		//rebuild. @see setUpdateBlocked().
	if (m_update_blocked) {
		return;
	}
	refresh();
		//Emitted even when nothing changed: callers and models rely on it
		//to refresh, and what they read back is unchanged either way.
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::updateForceDB
	Force an update of all database content.
*/
void projectDataBase::updateDBForce()
{
	m_content_changed = true;
	m_rebuild_all	  = true;
	updateDB();
}

/**
	@brief projectDataBase::relabelRows
	The rows of the folios changed letters, with or without I and O
	(BorderTitleBlock::rowLabel()), from @p skipped_i_and_o to
	@p skip_i_and_o: rename the cells of the elements of the folios not
	built (lazy folios), which keep the rows the document gave them
	(keepUnbuiltFolioRows()). Only the letters change, not the row each
	names, so no folio is built for it. A built folio's rows come from its
	symbols, whose cells follow the change by themselves.
*/
void projectDataBase::relabelRows(bool skipped_i_and_o, bool skip_i_and_o)
{
	if (skipped_i_and_o == skip_i_and_o) {
		return;
	}
	static const QRegularExpression cell_re(QStringLiteral("^([A-Za-z]+)(\\d+)$"));
	QSqlQuery select(m_data_base);
	select.prepare(QStringLiteral("SELECT uuid, pos FROM element WHERE diagram_uuid = :folio"));
	QSqlQuery update(m_data_base);
	update.prepare(QStringLiteral("UPDATE element SET pos = :pos WHERE uuid = :uuid"));
	bool changed = false;
	for (Diagram *folio : m_project->folios())
	{
		if (folio->isLoaded()) {
			continue;
		}
		select.bindValue(QStringLiteral(":folio"), folio->uuid().toString());
		if (!select.exec()) {
			qDebug() << "projectDataBase::relabelRows error : " << select.lastError();
			continue;
		}
		QList<std::pair<QString, QString>> renamed;
		while (select.next())
		{
			const QString pos = select.value(1).toString();
			const QRegularExpressionMatch match = cell_re.match(pos);
			if (!match.hasMatch()) {
				continue;
			}
			const int row = BorderCellLabels::rowNumber(match.captured(1), skipped_i_and_o);
			if (row < 1) {
				continue;
			}
			const QString relabelled = BorderCellLabels::rowLabel(row, skip_i_and_o)
					+ match.captured(2);
			if (relabelled != pos) {
				renamed.append({select.value(0).toString(), relabelled});
			}
		}
		for (const auto &[uuid, pos] : std::as_const(renamed))
		{
			update.bindValue(QStringLiteral(":pos"), pos);
			update.bindValue(QStringLiteral(":uuid"), uuid);
			if (!update.exec()) {
				qDebug() << "projectDataBase::relabelRows error : " << update.lastError();
			}
			changed = true;
		}
	}
	if (changed) {
		emit dataBaseUpdated();
	}
}

/**
	@brief projectDataBase::refresh
	Bring the tables up to date: write the queued rows, and rebuild the
	rows of the folios that changed (refreshChangedFolios()), or of every
	folio when what changed is not known to be one folio's.

	QET_CHECK_DB_REBUILD=1 rebuilds every folio after each such update
	and logs every table the full rebuild gives otherwise
	(rebuildMismatches()): a test and debugging aid.
*/
void projectDataBase::refresh()
{
	if (m_update_blocked) {
		return;
	}
	if (m_content_changed && !m_rebuild_all && !sharedElementUuids())
	{
		refreshChangedFolios();
		if (qEnvironmentVariableIntValue("QET_CHECK_DB_REBUILD") == 1) {
			const QStringList mismatches = rebuildMismatches();
			for (const QString &mismatch : mismatches)
				qWarning().noquote() << "projectDataBase: a full rebuild changes" << mismatch;
			qInfo().noquote() << "projectDataBase: update checked against a full rebuild,"
							  << mismatches.size() << "tables differ";
		}
		return;
	}

		//Nothing in the project has changed since the last rebuild, so
		//repopulating would insert exactly the rows that are already there.
	if (!m_content_changed)
	{
			//A folio's number changed with no row of its own to write:
			//what a formula makes of it does, in the labels and texts of
			//the built folios and in the copies of their labels
		if (m_folio_numbers_changed) {
			populateDiagramTable();
			populateDiagramInfoTable();
		}
		refreshNumberedFolioTexts();
		flushDrawingItems();
		flushLinks();
		flushElementPositions();
		flushElementTexts();
		flushCollections();
		flushFolioValues();
		flushCables();
		flushBridges();
		flushCircuits();
		flushConductorProperties();
		return;
	}

	keepUnbuiltFolioRows();
	populateDiagramTable();
	populateDiagramInfoTable();
	populateElementTable();
	populateElementInfoTable();
		//Not the spare_terminal table : it is not built from the folios, and
		//the database is made (and updateDB() called) by the constructor of the
		//project, before its terminal strips exist. It is filled when a strip
		//is added to the project or changed (spareTerminalsChanged()).
	populateConductorTable();
	populateLinkTable();
	populateDrawingItemTables();
	dropKeptRows();
	flushConductorProperties();
		//The rebuild made every row again from what the symbols show,
		//but the copy each keeps of its own label only follows a
		//renumbered sheet when something writes it back (@sa
		//Element::refreshStoredLabel())
	refreshNumberedFolioTexts();
	m_content_changed = false;
	m_rebuild_all = false;
	m_changed_folios.clear();
	m_rows_in_folio_order = false;
	m_folio_places_changed = false;
}

namespace {
	//The tables refreshChangedFolios() writes folio by folio, each with
	//its rows on the folios %1 (a list of folio uuids; alias t) and the
	//order a full rebuild writes them in
struct FolioRows { const char *table; const char *on; const char *order; };
const FolioRows folio_rows[] = {
	{"element", "t.diagram_uuid IN (%1)", "(SELECT pos FROM diagram d WHERE d.uuid = t.diagram_uuid)"},
	{"element_info", "t.element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid IN (%1))",
	 "(SELECT rowid FROM element e WHERE e.uuid = t.element_uuid)"},
	{"terminal", "t.element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid IN (%1))",
	 "(SELECT d.pos FROM element e JOIN diagram d ON d.uuid = e.diagram_uuid WHERE e.uuid = t.element_uuid)"},
	{"conductor", "t.diagram_uuid IN (%1)", "(SELECT pos FROM diagram d WHERE d.uuid = t.diagram_uuid)"},
	{"link", "t.element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid IN (%1))",
	 "(SELECT rowid FROM element e WHERE e.uuid = t.element_uuid)"}};
	//Between two rows put in order, room for the rows a folio gains
const qint64 row_spacing = 64;
}

/**
	@brief projectDataBase::refreshChangedFolios
	refresh() when only some folios changed: the queued rows are
	written, then the element, element_info, terminal, conductor and
	link rows of each changed folio that is built are made again from it,
	as a full rebuild makes them, and put where a full rebuild puts them
	(placeFolioRows(), or putRowsInFolioOrder() when there is no room).
	A folio not built changed only through the rows themselves
	(editUnbuiltElementInformation()), which a rebuild keeps as they are.
	A folio added, removed or moved, or one whose number changed,
	changes what the others show (refreshFolioTexts()).

	QET-SQL-FORMAT S3z1b (QETDB-S3-SCOPE.md 7.4): a full rebuild costs
	about 4 ms a folio, 0.6 s an edit on a 136-folio project.
*/
void projectDataBase::refreshChangedFolios()
{
		//A table split across folios saves the parts before and after it
		//(previous_table, next_table) and, the first part, the query: a
		//folio added, removed or moved can change them, with no signal
	if (m_folio_places_changed) {
		for (Diagram *diagram : m_project->folios()) {
			if (!diagram->isLoaded()) continue;
			for (QGraphicsItem *item : diagram->items())
				if (auto table = dynamic_cast<QetGraphicsTableItem *>(item))
					m_dirty_drawing_items.insert(table);
		}
	}
	flushDrawingItems();
	flushLinks();
	flushElementPositions();
	flushElementTexts();
	flushCollections();
	flushFolioValues();
	flushCables();
	flushBridges();
	flushCircuits();

	const bool own_transaction = m_data_base.transaction();
	const QSet<QUuid> waiting_symbols = waitingSymbols();
	const auto waiting = [&waiting_symbols](const QUuid &uuid) {return waiting_symbols.contains(uuid);};
	QSqlQuery query(m_data_base);
	QSqlQuery insert_link(m_data_base);
	insert_link.prepare(QStringLiteral("INSERT INTO link (element_uuid, linked_uuid, group_index, ord) "
									   "VALUES (:element_uuid, :linked_uuid, :group_index, :ord)"));
	for (Diagram *diagram : m_project->folios())
	{
		if (!m_changed_folios.contains(diagram->uuid()) || !diagram->isLoaded()) {
			continue;
		}
		const QString folio = diagram->uuid().toString();
			//The link rows as they are, as populateLinkTable() takes them
		QHash<QUuid, QList<std::pair<QUuid, int>>> old_links;
		query.prepare(QStringLiteral("SELECT element_uuid, linked_uuid, group_index FROM link "
									 "WHERE element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid = :folio) "
									 "ORDER BY ord, rowid"));
		query.bindValue(QStringLiteral(":folio"), folio);
		if (query.exec())
			while (query.next())
				old_links[QUuid(query.value(0).toString())].append(
						{QUuid(query.value(1).toString()), query.value(2).isNull() ? -1 : query.value(2).toInt()});
		const QHash<QString, std::pair<qint64, qint64>> ranges =
				m_rows_in_folio_order ? folioRowRanges(diagram->uuid())
									  : QHash<QString, std::pair<qint64, qint64>>();
		for (const char *sql : {
			 "DELETE FROM link WHERE element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid = :folio)",
			 "DELETE FROM element_info WHERE element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid = :folio)",
			 "DELETE FROM terminal WHERE element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid = :folio)",
			 "DELETE FROM conductor WHERE diagram_uuid = :folio",
			 "DELETE FROM element WHERE diagram_uuid = :folio"}) {
			query.prepare(QLatin1String(sql));
			query.bindValue(QStringLiteral(":folio"), folio);
			if (!query.exec()) {
				qDebug() << "projectDataBase::refreshChangedFolios error : " << query.lastError();
			}
		}

		insertFolioElementRows(diagram);
		query.prepare(QStringLiteral("SELECT uuid FROM element WHERE diagram_uuid = :folio ORDER BY rowid"));
		query.bindValue(QStringLiteral(":folio"), folio);
		QStringList uuids;
		if (query.exec())
			while (query.next())
				uuids << query.value(0).toString();
		for (const QString &uuid : std::as_const(uuids))
			insertElementInfoRow(uuid);
		insertFolioConductorRows(diagram);
		const ElementProvider ep(diagram);
		for (const auto &elmt : ep.find(allElementTypes())) {
			m_dirty_link_elements.removeAll(elmt);
			insertLinkRows(insert_link, elmt, waiting,
						   old_links.contains(elmt->uuid()) ? old_links.value(elmt->uuid())
															 : elmt->savedLinkList());
		}
		if (m_rows_in_folio_order && !placeFolioRows(diagram->uuid(), ranges)) {
			m_rows_in_folio_order = false;
		}
	}
	if (m_folio_places_changed || m_folio_numbers_changed) {
		populateDiagramTable();
		populateDiagramInfoTable();
		refreshFolioTexts();
		m_folio_places_changed = false;
		m_folio_numbers_changed = false;
	}
	if (m_rows_in_folio_order) {
		for (const FolioRows &rows : folio_rows) {
			query.exec(QStringLiteral("SELECT MAX(rowid) FROM %1").arg(QLatin1String(rows.table)));
			m_ordered_rows.insert(QLatin1String(rows.table), query.next() ? query.value(0).toLongLong() : 0);
		}
	} else {
		putRowsInFolioOrder();
	}
	if (own_transaction) {
		m_data_base.commit();
	}
	flushConductorProperties();
	m_content_changed = false;
	m_changed_folios.clear();
}

/**
	@brief projectDataBase::putRowsInFolioOrder
	Put the rows of the element, element_info, terminal, conductor and
	link tables in the order a full rebuild gives them: folio by folio,
	and in each folio the order they were written in. Their rowids are
	spaced (row_spacing), so that a folio rebuilt alone can put its rows
	back in their place (placeFolioRows()) without moving the others.
*/
void projectDataBase::putRowsInFolioOrder()
{
	QSqlQuery query(m_data_base);
	for (const FolioRows &rows : folio_rows)
	{
		const QString table = QLatin1String(rows.table);
		QStringList columns;
		const QSqlRecord record = m_data_base.record(table);
		for (int i = 0 ; i < record.count() ; ++i)
			columns << record.fieldName(i);
		const QString list = columns.join(QStringLiteral(", "));
		for (const QString &sql : {
			 QStringLiteral("CREATE TEMP TABLE folio_order AS SELECT t.* FROM %1 t ORDER BY %2, t.rowid")
				 .arg(table, QLatin1String(rows.order)),
			 QStringLiteral("DELETE FROM %1").arg(table),
			 QStringLiteral("INSERT INTO %1 (rowid, %2) SELECT rowid * %3, %2 FROM folio_order ORDER BY rowid")
				 .arg(table, list).arg(row_spacing),
			 QStringLiteral("DROP TABLE folio_order")}) {
			if (!query.exec(sql)) {
				qDebug() << "projectDataBase::putRowsInFolioOrder error : " << table << query.lastError();
			}
		}
	}
	for (const FolioRows &rows : folio_rows) {
		query.exec(QStringLiteral("SELECT MAX(rowid) FROM %1").arg(QLatin1String(rows.table)));
		m_ordered_rows.insert(QLatin1String(rows.table), query.next() ? query.value(0).toLongLong() : 0);
	}
	m_rows_in_folio_order = true;
}

/**
	@brief projectDataBase::refreshFolioTexts
	A folio was added, removed or moved, or its number changed: a label
	or a wire text made from a formula can show a folio's number (%F,
	%f, %id, %total), which changed for folios not otherwise touched.
	Write again, in place, each label and wire text of a built folio that
	differs from what it now shows -- and each label a symbol stores,
	which follows the sheet only when something writes it back (@sa
	Element::refreshStoredLabel()).

	Every symbol's label is looked at, not only those whose formula holds
	a variable: a PLC slave keeps a copy of its master's label in a row of
	its own, made without a formula, and the copy is what the lists and
	the plans read.
*/
void projectDataBase::refreshFolioTexts()
{
	QSqlQuery query(m_data_base);
	QSqlQuery update(m_data_base);
	update.prepare(QStringLiteral("UPDATE element_info SET label = :text WHERE element_uuid = :uuid"));
	if (query.exec(QStringLiteral("SELECT element_uuid, label FROM element_info")))
		while (query.next())
		{
			const QUuid uuid(query.value(0).toString());
				//The symbol holding the uuid gives the label
			Element *holder = otherHolder(uuid, nullptr);
			if (!holder || !holder->diagram()) {
				continue;
			}
				//A folio whose rows were just made again already holds
				//this label; what the symbol stores of it is written
				//either way, being the copy the file and the store of
				//symbol information read
			const bool row_is_fresh =
					m_changed_folios.contains(holder->diagram()->uuid());
			const QString label = holder->actualLabel();
			if (!row_is_fresh && query.value(1).toString() != label) {
				update.bindValue(QStringLiteral(":text"), label);
				update.bindValue(QStringLiteral(":uuid"), query.value(0));
				update.exec();
			}
			holder->refreshStoredLabel();
		}

	QHash<QString, QString> texts;
	if (query.exec(QStringLiteral("SELECT uuid, text FROM conductor")))
		while (query.next())
			texts.insert(query.value(0).toString(), query.value(1).toString());
	update.prepare(QStringLiteral("UPDATE conductor SET text = :text WHERE uuid = :uuid"));
	for (auto it = m_placed_conductors.cbegin() ; it != m_placed_conductors.cend() ; ++it)
	{
		Conductor *conductor = it.value();
		if (!conductor || !conductor->properties().m_formula.contains(QLatin1Char('%'))
			|| !conductor->diagram() || m_changed_folios.contains(conductor->diagram()->uuid())) {
			continue;
		}
		const QString uuid = conductor->uuid().toString();
		auto known = texts.constFind(uuid);
		if (known != texts.constEnd() && *known != conductor->properties().text) {
			update.bindValue(QStringLiteral(":text"), conductor->properties().text);
			update.bindValue(QStringLiteral(":uuid"), uuid);
			update.exec();
		}
	}
}

/**
	@brief projectDataBase::refreshNumberedFolioTexts
	refreshFolioTexts() for a folio number which changed (@sa
	folioNumbersChanged()), for the folios built so far. Used where the
	rows were just made or read again, and so must not be left marked
	changed by the write back it performs: what it writes is written in
	place, in element_info and in the store of symbol information.
*/
void projectDataBase::refreshNumberedFolioTexts()
{
	if (!m_folio_numbers_changed) {
		return;
	}
	m_folio_numbers_changed = false;
	refreshFolioTexts();
	m_content_changed = false;
	m_changed_folios.clear();
}

/**
	@brief projectDataBase::folioRowRanges
	@return for each folio-by-folio table, the first and last rowid of
	the rows of @p folio among those in folio order, before they are
	written again (placeFolioRows()); no entry for a table where it has
	none
*/
QHash<QString, std::pair<qint64, qint64>> projectDataBase::folioRowRanges(const QUuid &folio)
{
	QHash<QString, std::pair<qint64, qint64>> ranges;
	QSqlQuery query(m_data_base);
	for (const FolioRows &rows : folio_rows)
	{
		const QString table = QLatin1String(rows.table);
		query.prepare(QStringLiteral("SELECT MIN(t.rowid), MAX(t.rowid) FROM %1 t WHERE t.rowid <= :ordered AND %2")
					  .arg(table, QLatin1String(rows.on).arg(QStringLiteral(":folio"))));
		query.bindValue(QStringLiteral(":ordered"), m_ordered_rows.value(table));
		query.bindValue(QStringLiteral(":folio"), folio.toString());
		if (query.exec() && query.next() && !query.value(0).isNull()) {
			ranges.insert(table, {query.value(0).toLongLong(), query.value(1).toLongLong()});
		}
	}
	return ranges;
}

/**
	@brief projectDataBase::placeFolioRows
	The rows of the folio @p folio were just written again, after the rows
	in folio order: move them between the rows of the folios before it and
	those after it, where a full rebuild writes them. @p ranges is where
	its rows were (folioRowRanges()); for a table where it had none, the
	rows of the folios before and after it are looked for.
	@return false if there is no room for them there; the tables are
	then to be put in order (putRowsInFolioOrder())
*/
bool projectDataBase::placeFolioRows(const QUuid &folio, const QHash<QString, std::pair<qint64, qint64>> &ranges)
{
	QSqlQuery query(m_data_base);
	QVariant pos;
	for (const FolioRows &rows : folio_rows)
	{
		const QString table = QLatin1String(rows.table);
		const qint64 ordered = m_ordered_rows.value(table);
		auto value = [&](const QString &sql, const QString &folios) {
			query.prepare(sql.arg(table, QLatin1String(rows.on).arg(folios)));
			query.bindValue(QStringLiteral(":ordered"), ordered);
			query.bindValue(QStringLiteral(":pos"), pos);
			return query.exec() && query.next() ? query.value(0) : QVariant();
		};
		QList<qint64> own;
		query.prepare(QStringLiteral("SELECT t.rowid FROM %1 t WHERE t.rowid > :ordered AND %2 ORDER BY t.rowid")
					  .arg(table, QLatin1String(rows.on).arg(QStringLiteral(":folio"))));
		query.bindValue(QStringLiteral(":ordered"), ordered);
		query.bindValue(QStringLiteral(":folio"), folio.toString());
		if (!query.exec()) {
			return false;
		}
		while (query.next())
			own << query.value(0).toLongLong();
		if (own.isEmpty()) {
			continue;
		}

		qint64 low;
		QVariant after;
		if (ranges.contains(table)) {
				//Next to where they were
			query.prepare(QStringLiteral("SELECT COALESCE(MAX(rowid), 0) FROM %1 WHERE rowid < :from").arg(table));
			query.bindValue(QStringLiteral(":from"), ranges.value(table).first);
			low = query.exec() && query.next() ? query.value(0).toLongLong() : 0;
			query.prepare(QStringLiteral("SELECT MIN(rowid) FROM %1 WHERE rowid > :to AND rowid <= :ordered").arg(table));
			query.bindValue(QStringLiteral(":to"), ranges.value(table).second);
			query.bindValue(QStringLiteral(":ordered"), ordered);
			after = query.exec() && query.next() ? query.value(0) : QVariant();
		} else {
			if (pos.isNull()) {
				query.prepare(QStringLiteral("SELECT pos FROM diagram WHERE uuid = :folio"));
				query.bindValue(QStringLiteral(":folio"), folio.toString());
				if (!query.exec() || !query.next()) {
					return false;
				}
				pos = query.value(0);
			}
			after = value(QStringLiteral("SELECT MIN(t.rowid) FROM %1 t WHERE t.rowid <= :ordered AND %2"),
						  QStringLiteral("SELECT uuid FROM diagram WHERE pos > :pos"));
			low = value(QStringLiteral("SELECT COALESCE(MAX(t.rowid), 0) FROM %1 t WHERE t.rowid <= :ordered AND %2"),
						QStringLiteral("SELECT uuid FROM diagram WHERE pos < :pos")).toLongLong();
		}
			//Last: where they were written
		if (after.isNull()) {
			continue;
		}
		const qint64 high = after.toLongLong();
		const qint64 step = (high - low) / (own.size() + 1);
		if (step < 1) {
			return false;
		}
		query.prepare(QStringLiteral("UPDATE %1 SET rowid = :to WHERE rowid = :from").arg(table));
		for (int i = 0 ; i < own.size() ; ++i) {
			query.bindValue(QStringLiteral(":to"), low + (i + 1) * step);
			query.bindValue(QStringLiteral(":from"), own.at(i));
				//Taken by a row on no folio
			if (!query.exec()) {
				return false;
			}
		}
	}
	return true;
}

/**
	@brief projectDataBase::rebuildMismatches
	A test and debugging aid (QET_CHECK_DB_REBUILD): rebuild every table
	from the folios, as a full update does, and compare.
	@return one entry per table the full rebuild changed, with a row it
	gave and one it took away; empty when the tables were already what
	it gives
*/
QStringList projectDataBase::rebuildMismatches()
{
	QSqlQuery query(m_data_base);
	QStringList tables;
	query.exec(QStringLiteral("SELECT name FROM main.sqlite_master WHERE type = 'table' "
							  "AND name NOT LIKE 'sqlite_%' ORDER BY name"));
	while (query.next())
		tables << query.value(0).toString();
	for (const QString &table : std::as_const(tables))
		query.exec(QStringLiteral("CREATE TEMP TABLE \"check_%1\" AS SELECT * FROM main.\"%1\" ORDER BY rowid").arg(table));

	m_content_changed = true;
	m_rebuild_all = true;
	refresh();

		//Kept in the order their rows were written between full rebuilds,
		//before S3z1b too: a save takes the order of drawn items from
		//drawing_item (z, seq), not from these
	const QSet<QString> unordered{QStringLiteral("shape"), QStringLiteral("independent_text"),
								  QStringLiteral("image")};
	QStringList mismatches;
	for (const QString &table : std::as_const(tables))
	{
		const QString now = QStringLiteral("main.\"%1\"").arg(table);
		const QString then = QStringLiteral("temp.\"check_%1\"").arg(table);
		auto first = [&query](const QString &sql) {
			return query.exec(sql) && query.next() ? query.value(0).toString() : QString();
		};
		auto row = [&](const QString &a, const QString &b) {
			if (!query.exec(QStringLiteral("SELECT * FROM (SELECT * FROM %1 EXCEPT SELECT * FROM %2) LIMIT 1").arg(a, b))
				|| !query.next()) {
				return QString();
			}
			QStringList values;
			for (int i = 0 ; i < query.record().count() ; ++i)
				values << query.value(i).toString();
			return values.join(QLatin1Char('|'));
		};
		QString gave = row(now, then), took = row(then, now);
		bool order = false;
		if (gave.isEmpty() && took.isEmpty() && !unordered.contains(table)) {
				//Each row's place, or for a folio-by-folio table its folio's:
				//in a folio, the rows come in the order of the folio's scene
				//(Diagram::conductors() is QGraphicsScene::items()) when they
				//were last written, which a copy from the folio can change
				//with nothing on it changed, nor its save
			QString place = QStringLiteral("t.*");
			for (const FolioRows &rows : folio_rows)
				if (table == QLatin1String(rows.table))
					place = QLatin1String(rows.on).contains(QLatin1String("element_uuid"))
							? QStringLiteral("(SELECT d.pos FROM element e JOIN diagram d ON d.uuid = e.diagram_uuid "
											 "WHERE e.uuid = t.element_uuid)")
							: QStringLiteral("(SELECT pos FROM diagram d WHERE d.uuid = t.diagram_uuid)");
				//The first row out of place: its place, then its first column
			auto placed = [&](const QString &a, const QString &b) {
				return query.exec(QStringLiteral(
						"SELECT * FROM (SELECT ROW_NUMBER() OVER (ORDER BY t.rowid) AS check_n, %3 FROM %1 t "
						"EXCEPT SELECT ROW_NUMBER() OVER (ORDER BY t.rowid), %3 FROM %2 t) ORDER BY check_n LIMIT 1")
								  .arg(a, b, place))
						&& query.next()
						? query.value(0).toString() + QLatin1Char(' ') + query.value(1).toString() : QString();
			};
			gave = placed(now, then);
			took = placed(then, now);
			order = !gave.isEmpty();
		}
		const QString count_now = first(QStringLiteral("SELECT COUNT(*) FROM %1").arg(now));
		const QString count_then = first(QStringLiteral("SELECT COUNT(*) FROM %1").arg(then));
		if (gave.isEmpty() && took.isEmpty() && !order && count_now == count_then) {
			continue;
		}
		mismatches << QStringLiteral("%1 (%2 rows to %3%4): +%5 -%6")
					  .arg(table, count_then, count_now,
						   order ? QStringLiteral(", order only") : QString(),
						   gave.left(200), took.left(200));
	}
	for (const QString &table : std::as_const(tables))
		query.exec(QStringLiteral("DROP TABLE temp.\"check_%1\"").arg(table));
	return mismatches;
}

/**
	@brief projectDataBase::folioChanged
	A row of the folio @p folio changed: its rows are made again by the
	next update (refreshChangedFolios()). A null uuid, a change no folio
	is known for, rebuilds every folio.
*/
void projectDataBase::folioChanged(const QUuid &folio)
{
	m_content_changed = true;
	if (folio.isNull()) {
		m_rebuild_all = true;
	} else {
		m_changed_folios.insert(folio);
	}
}

void projectDataBase::folioChanged(Diagram *folio)
{
	folioChanged(folio ? folio->uuid() : QUuid());
}

/**
	@brief projectDataBase::elementFoliosChanged
	@p element changed: its folio, and the folios of the symbols linked
	to it, which show its label (a contact shows its coil's).
*/
void projectDataBase::elementFoliosChanged(Element *element)
{
	if (!element) {
		folioChanged(QUuid());
		return;
	}
	folioChanged(element->diagram());
	for (Element *linked : element->linkedElements())
		folioChanged(linked->diagram());
}

/**
	@brief projectDataBase::rowFolio
	@return the folio the row of @p uuid in @p table (element, conductor)
	is on, or a null uuid
*/
QUuid projectDataBase::rowFolio(const QString &table, const QUuid &uuid)
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT diagram_uuid FROM %1 WHERE uuid = :uuid").arg(table));
	query.bindValue(QStringLiteral(":uuid"), uuid.toString());
	if (query.exec() && query.next()) {
		return QUuid(query.value(0).toString());
	}
	return QUuid();
}

/**
	@brief projectDataBase::keepUnbuiltFolioRows
	Before the tables are rebuilt from the folios: keep the element,
	element_info, terminal, conductor and link rows of the folios not built
	yet (lazy folios). They came from the document, nothing of those
	folios can have changed since, and the rebuild puts them back where
	each folio comes (restoreKeptRows()). Nothing to do when every folio
	is built.
*/
void projectDataBase::keepUnbuiltFolioRows()
{
	m_kept_folios.clear();
	if (!m_project->unloadedFolioCount()) {
		return;
	}
		//Rows filled from the folios have none for a folio not built: it
		//is built (diagrams()) and the tables come from it
	if (!m_rows_from_document) {
		m_project->diagrams();
		return;
	}
	for (Diagram *folio : m_project->folios())
		if (!folio->isLoaded()) m_kept_folios.insert(folio);
	QSqlQuery query(m_data_base);
	query.exec(QStringLiteral("CREATE TEMP TABLE kept_folio (uuid VARCHAR(50) PRIMARY KEY)"));
	query.prepare(QStringLiteral("INSERT INTO kept_folio (uuid) VALUES (:uuid)"));
	for (Diagram *folio : std::as_const(m_kept_folios)) {
		query.bindValue(QStringLiteral(":uuid"), folio->uuid().toString());
		query.exec();
	}
	for (const QString &sql : {
		 QStringLiteral("CREATE TEMP TABLE kept_element AS SELECT * FROM element "
						"WHERE diagram_uuid IN (SELECT uuid FROM kept_folio) ORDER BY rowid"),
		 QStringLiteral("CREATE TEMP TABLE kept_element_info AS SELECT * FROM element_info "
						"WHERE element_uuid IN (SELECT uuid FROM kept_element) ORDER BY rowid"),
		 QStringLiteral("CREATE TEMP TABLE kept_terminal AS SELECT * FROM terminal "
						"WHERE element_uuid IN (SELECT uuid FROM kept_element) ORDER BY rowid"),
		 QStringLiteral("CREATE TEMP TABLE kept_conductor AS SELECT * FROM conductor "
						"WHERE diagram_uuid IN (SELECT uuid FROM kept_folio) ORDER BY rowid"),
		 QStringLiteral("CREATE TEMP TABLE kept_link AS SELECT * FROM link "
						"WHERE element_uuid IN (SELECT uuid FROM kept_element) ORDER BY rowid")}) {
		if (!query.exec(sql)) {
			qDebug() << "projectDataBase::keepUnbuiltFolioRows error : " << query.lastError();
		}
	}
}

/**
	@brief projectDataBase::restoreKeptRows
	Put back into @p table the rows kept for @p folio, not built
	(keepUnbuiltFolioRows()), in the order they had. @p where selects them
	in the kept table, with :folio for the folio's uuid.
*/
void projectDataBase::restoreKeptRows(const QString &table, Diagram *folio, const QString &where)
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("INSERT INTO %1 SELECT * FROM kept_%1 WHERE %2 ORDER BY rowid")
				  .arg(table, where));
	query.bindValue(QStringLiteral(":folio"), folio->uuid().toString());
	if (!query.exec()) {
		qDebug() << "projectDataBase::restoreKeptRows error : " << table << query.lastError();
	}
}

/**
	@brief projectDataBase::dropKeptRows
	The rows kept by keepUnbuiltFolioRows() are back: drop their copies
*/
void projectDataBase::dropKeptRows()
{
	if (m_kept_folios.isEmpty()) {
		return;
	}
	QSqlQuery query(m_data_base);
	for (const char *table : {"kept_folio", "kept_element", "kept_element_info",
							  "kept_terminal", "kept_conductor", "kept_link"})
		query.exec(QStringLiteral("DROP TABLE %1").arg(QLatin1String(table)));
	m_kept_folios.clear();
}

/**
	@brief projectDataBase::updateDB
	updateDB() for a project just read from @p document.

	The diagram, diagram_info, element, element_info, terminal, conductor
	and link tables are filled from the document itself when it carries everything
	they need -- see populateFromDocument() -- and from the built folios
	otherwise, as updateDB() does. Shapes, texts and pictures always come from
	the built folios: their boxes need the fonts and pens a folio renders with.

	The two fills give the same tables (tst_databasefromdocument checks it on
	the shipped examples). Reading the document instead of the folios is what
	the database needs before a project can be opened without building every
	folio; see DB-FROM-XML-SCOPE.md in qelectrotech-docker.
*/
void projectDataBase::updateDB(const QDomDocument &document)
{
		//A .qetdb's own tables, adopted (adoptFile()): only what the folios
		//built at open give, as the fill below ends with
	if (m_adopted) {
		qInfo() << "Project database read from the file";
			//The link rows are the file's (forgetLinks() at the open)
		m_holds_links = true;
		populateDrawingItemTables(true);
		flushConductorProperties();
			//As the fill below: what placing the folios marked changed is
			//what the tables hold already
		m_content_changed = false;
		m_rebuild_all = false;
		m_changed_folios.clear();
		m_rows_in_folio_order = false;
		m_folio_places_changed = false;
		refreshNumberedFolioTexts();
		emit dataBaseUpdated();
		return;
	}
	if (m_update_blocked || !m_content_changed) {
		updateDB();
		return;
	}
		//QET_DATABASE_FROM_FOLIOS=1 keeps the fill from the built folios:
		//a way back should the two ever disagree, and what the test that
		//says they do not compares against.
	QString why;
	if (qEnvironmentVariableIntValue("QET_DATABASE_FROM_FOLIOS") == 1) {
		why = QStringLiteral("QET_DATABASE_FROM_FOLIOS is set");
	} else if (populateFromDocument(document, &why)) {
		qInfo() << "Project database filled from the document";
		m_rows_from_document = true;
		populateDrawingItemTables();
		flushConductorProperties();
		m_content_changed = false;
		m_rebuild_all = false;
		m_changed_folios.clear();
		m_rows_in_folio_order = false;
		m_folio_places_changed = false;
		refreshNumberedFolioTexts();
		emit dataBaseUpdated();
		return;
	}
	qInfo().noquote() << "Project database filled from the folios:" << why;
		//Every folio: the project's rows were not written as it was read
	m_rebuild_all = true;
	updateDB();
}

/**
	@brief projectDataBase::documentRefusal
	@return why populateFromDocument() will refuse @p document, for the
	reasons it gives that the document alone can tell -- a folio, symbol
	or wire with no saved uuid, two symbols sharing one, a folio number
	using %autonum -- or an empty string. The other reasons need the
	project's definitions or every folio's links; a document refused for
	one of those is still filled from the folios, only later.
*/
QString projectDataBase::documentRefusal(const QDomDocument &document)
{
	if (qEnvironmentVariableIntValue("QET_DATABASE_FROM_FOLIOS") == 1) {
		return QStringLiteral("QET_DATABASE_FROM_FOLIOS is set");
	}
	QSet<QUuid> element_uuids;
	const QDomNodeList diagram_nodes = document.elementsByTagName(QStringLiteral("diagram"));
	for (int i = 0 ; i < diagram_nodes.size() ; ++i)
	{
		QDomElement diagram_xml = diagram_nodes.at(i).toElement();
		if (QUuid(diagram_xml.attribute(QStringLiteral("uuid"))).isNull()) {
			return QStringLiteral("a folio has no saved uuid");
		}
		if (diagram_xml.attribute(QStringLiteral("folio")).contains(QStringLiteral("%autonum"))) {
			return QStringLiteral("a folio number uses %autonum");
		}
		for (QDomElement element_xml : QET::findInDomElement(
				 diagram_xml, QStringLiteral("elements"), QStringLiteral("element")))
		{
				//Skipped by Diagram::fromXml() as well
			if (!Element::valideXml(element_xml)) {
				continue;
			}
			const QUuid uuid(element_xml.attribute(QStringLiteral("uuid")));
			if (uuid.isNull() || element_uuids.contains(uuid)) {
				return QStringLiteral("an element has no saved uuid, or shares one");
			}
			element_uuids.insert(uuid);
		}
		for (QDomElement conductor_xml : QET::findInDomElement(
				 diagram_xml, QStringLiteral("conductors"), QStringLiteral("conductor")))
		{
			if (Conductor::valideXml(conductor_xml)
				&& (QUuid(conductor_xml.attribute(QStringLiteral("uuid"))).isNull()
					|| !conductor_xml.hasAttribute(QStringLiteral("element1"))
					|| !conductor_xml.hasAttribute(QStringLiteral("element2")))) {
				return QStringLiteral("a conductor has no saved uuid, or names its ends the older way");
			}
		}
	}
	return QString();
}

namespace {
struct DocumentTerminal
{
	QString uuid;
	QString name;
	bool master_label = false;
	QVariant index;
};

	//The index each of @p points has in Element::terminals() -- the index
	//the scripting API's addConductor() and conductor calls take -- or a
	//null QVariant for a point another terminal shares. Element::
	//parseTerminal() sorts the list top to bottom, then left to right, on
	//each terminal's position in its definition, and the sort is not
	//stable, so which of two terminals at the same point comes first is
	//not defined: no index is given rather than one that can change.
QList<QVariant> terminalIndexes(const QList<QPointF> &points)
{
	QList<int> order;
	for (int i = 0 ; i < points.size() ; ++i) {
		order << i;
	}
	std::stable_sort(order.begin(), order.end(), [&points](int a, int b) {
		if (points.at(a).y() == points.at(b).y()) {
			return points.at(a).x() < points.at(b).x();
		}
		return points.at(a).y() < points.at(b).y();
	});
	QList<QVariant> indexes(points.size());
	for (int i = 0 ; i < order.size() ; ++i) {
		if (points.count(points.at(order.at(i))) == 1) {
			indexes[order.at(i)] = i;
		}
	}
	return indexes;
}

struct DocumentDefinition
{
	QString type;
	QString sub_type;
	QHash<QUuid, DocumentTerminal> terminals;
};

struct DocumentElement
{
	QString uuid;
	QString diagram_uuid;
	QString pos;
	QString type;
	QString sub_type;
	QVariant group;
	QString location;
	autonum::sequentialNumbers sequence;
	DiagramContext informations;
	QString label;
	QHash<QUuid, DocumentTerminal> terminals;
	QList<QPair<QString, int>> links;   //linked uuid, group index
};

	//The sequential values an element or a conductor was saved with, as
	//Element::fromXml() and Conductor::fromXml() read them -- false for
	//the attributes files written before <sequentialNumbers> carry.
bool readSequence(const QDomElement &item, autonum::sequentialNumbers *sequence)
{
	for (const char *name : {"sequ_1", "sequf_1", "seqt_1", "seqtf_1", "seqh_1", "seqhf_1"}) {
		if (item.hasAttribute(QLatin1String(name))) {
			return false;
		}
	}
	sequence->fromXml(item.firstChildElement(QStringLiteral("sequentialNumbers")));
	return true;
}

	//The sequential values an element was saved with, as Element::fromXml()
	//reads them, the older attributes included
autonum::sequentialNumbers elementSequence(const QDomElement &item)
{
	autonum::sequentialNumbers sequence;
	if (readSequence(item, &sequence)) {
		return sequence;
	}
	auto load = [&item](const QString &prefix, QStringList *list) {
		for (int i = 1 ; !item.attribute(prefix + QString::number(i)).isEmpty() ; ++i)
			list->append(item.attribute(prefix + QString::number(i)));
	};
	load(QStringLiteral("sequ_"),  &sequence.unit);
	load(QStringLiteral("sequf_"), &sequence.unit_folio);
	load(QStringLiteral("seqt_"),  &sequence.ten);
	load(QStringLiteral("seqtf_"), &sequence.ten_folio);
	load(QStringLiteral("seqh_"),  &sequence.hundred);
	load(QStringLiteral("seqhf_"), &sequence.hundred_folio);
	return sequence;
}

struct DocumentConductor
{
	QString uuid;
	QString diagram_uuid;
	QString element1, terminal1, element2, terminal2;
	QString text;
};
}

/**
	@brief projectDataBase::populateFromDocument
	Fill the diagram, diagram_info, element, element_info, terminal,
	conductor and link tables from @p document, the project as read from its file,
	with the same values the built folios give -- using the same code:
	a BorderTitleBlock read from each folio's XML gives the title-block
	values and each element's grid cell, the project's embedded collection
	gives each element's definition, and the binders are shared.

	Nothing is written unless the whole document can be read this way. It
	cannot -- and false is returned, for the caller to fill from the folios
	instead -- when a folio, element or conductor carries no saved uuid (the
	folios derive one on load), a conductor names its ends the older way,
	a folio number uses %autonum, a conductor ends on a terminal that shows
	its master's contact label, an element's definition is missing or
	not one the folios could build, two elements on a folio number their
	terminals alike, sequential numbers are saved as the attributes
	older files carry, or a link is listed by one side only, joins kinds
	that cannot link, or gives a contact or a folio report a second
	partner. A file saved by a current QElectroTech carries
	everything else.

	A label or a conductor text made from a formula is worked out again,
	as the folios do, with the same AssignVariables code: the one saved
	in the file is what the formula gave when it was saved, and a folio
	added or moved since changes it. A frozen conductor text is left to the
	folios, which work it out part-way through loading.
	@return true if the tables were filled
*/
bool projectDataBase::populateFromDocument(const QDomDocument &document, QString *why)
{
	auto refuse = [why](const QString &reason) {
		if (why) *why = reason;
		return false;
	};
	if (!m_project) {
		return refuse(QStringLiteral("no project"));
	}

		//The folios, in the order the project read them (readDiagramsXml()),
		//each with its saved uuid -- the one the built folio has.
	const QDomNodeList diagram_nodes = document.elementsByTagName(QStringLiteral("diagram"));
		//Built or not (lazy folios): only their uuids are read, and the
		//conductors of those built
	const QList<Diagram *> diagrams = m_project->folios();
	if (diagram_nodes.size() != diagrams.size()) {
		return refuse(QStringLiteral("the folios are not the document's"));
	}

	const DiagramContext project_wide = m_project->projectWideProperties();
	const DiagramContext project_properties = m_project->projectProperties();
		//One border and title block read from each folio's XML in turn:
		//only what it gives is kept.
	BorderTitleBlock reader;
		//It belongs to no folio, so it takes the origin from the document
		//(the project's own may not be read yet): the cells it names must
		//be the ones the built folios name.
	reader.setOrigin(ProjectOrigin::fromString(
		document.documentElement().firstChildElement(QStringLiteral("cell_origin"))
			.attribute(QStringLiteral("corner"))));
		//Its row letters follow the project's drawing standard, a project
		//property like those read above
	reader.setRowLettersSkipIAndO(
		m_project->drawingStandard() == QETProject::DrawingStandard::Iec);
	QList<DiagramContext> diagram_infos;
	QList<QDate> diagram_dates;
	QList<QUuid> diagram_uuids;
	QSet<QUuid> unjoined;
	QList<DocumentElement> elements;
	QList<DocumentConductor> conductors;
	QSet<QUuid> element_uuids;
	QHash<QString, DocumentDefinition> definitions;   //by element type

		//The project's own definitions by "embed://" path, which is how an
		//element's type names them
	const QHash<QString, QDomElement> stored = embeddedDefinitions();

	for (int i = 0 ; i < diagram_nodes.size() ; ++i)
	{
		const QDomElement diagram_xml = diagram_nodes.at(i).toElement();
		const QUuid diagram_uuid(diagram_xml.attribute(QStringLiteral("uuid")));
		if (diagram_uuid.isNull() || diagram_uuid != diagrams.at(i)->uuid()) {
			return refuse(QStringLiteral("a folio has no saved uuid"));
		}

		BorderTitleBlock *border = &reader;
			//As a new Diagram's border starts, before initFromXml() reads it
		border->importBorder(BorderProperties());
		border->importTitleBlock(TitleBlockProperties());
		border->titleBlockFromXml(diagram_xml);
		border->borderFromXml(diagram_xml);
		if (border->folio().contains(QStringLiteral("%autonum"))) {
			return refuse(QStringLiteral("a folio number uses %autonum"));
		}
		border->setFolioData(i + 1, int(diagram_nodes.size()), QString(), project_wide);
			//setFolioData() only writes through the store for a placed
			//folio (reader isn't one); store it here too, straight from
			//the document (habit 4), so a folio not yet built still has
			//its number queryable.
		storeFolioNumber(diagram_uuid, i + 1, int(diagram_nodes.size()));

			//What a formula on this folio is worked out from, as
			//AssignVariables::formulaToLabel() reads it off a built folio.
		autonum::FormulaContext folio_context;
		folio_context.folio = border->folio();
		folio_context.folio_index = i;
		folio_context.folio_total = border->folioTotal();
		folio_context.plant = border->plant();
		folio_context.locmach = border->locmach();
		folio_context.title_block_fields = border->additionalFields();
		folio_context.project_properties = project_properties;

		QHash<QUuid, int> on_this_folio;   //element uuid -> index in elements
		QSet<int> terminal_ids;            //the older terminal ids used so far
		for (QDomElement element_xml : QET::findInDomElement(
				 diagram_xml, QStringLiteral("elements"), QStringLiteral("element")))
		{
				//Skipped by Diagram::fromXml() as well
			if (!Element::valideXml(element_xml)) {
				continue;
			}
			const QUuid uuid(element_xml.attribute(QStringLiteral("uuid")));
			if (uuid.isNull() || element_uuids.contains(uuid)) {
				return refuse(QStringLiteral("an element has no saved uuid, or shares one"));
			}
			element_uuids.insert(uuid);

				//Element::fromXml() refuses an element whose terminals are
				//numbered like those of one read before it on the folio;
				//which of them it matches needs their geometry, so leave any
				//such folio to the folios. A current file numbers them
				//across the folio.
			QSet<int> ids;
			for (QDomElement t : QET::findInDomElement(
					 element_xml, QStringLiteral("terminals"), QStringLiteral("terminal"))) {
				if (Terminal::valideXml(t)) {
					ids.insert(t.attribute(QStringLiteral("id")).toInt());
				}
			}
			if (terminal_ids.intersects(ids)) {
				return refuse(QStringLiteral("two elements on a folio number their terminals alike"));
			}
			terminal_ids.unite(ids);

				//The definition the folio builds the element from, with the
				//checks Element::buildFromXml() refuses an element on --
				//read once per type, as many elements share one.
			const QString type = element_xml.attribute(QStringLiteral("type"));
			auto known = definitions.constFind(type);
			if (known == definitions.constEnd())
			{
				const QDomElement definition = stored.value(type);
				if (definition.isNull()) {
					return refuse(QStringLiteral("an element's definition is not in the project"));
				}
				int number;
				if (definition.tagName() != QLatin1String("definition")
					|| definition.attribute(QStringLiteral("type")) != QLatin1String("element")
					|| !QET::attributeIsAnInteger(definition, QStringLiteral("width"), &number)
					|| !QET::attributeIsAnInteger(definition, QStringLiteral("height"), &number)
					|| !QET::attributeIsAnInteger(definition, QStringLiteral("hotspot_x"), &number)
					|| !QET::attributeIsAnInteger(definition, QStringLiteral("hotspot_y"), &number)
					|| definition.firstChild().isNull()) {
					return refuse(QStringLiteral("an element's definition cannot be built"));
				}
				DocumentDefinition read;
				ElementData data;
				data.fromXml(definition);
				read.type = data.typeToString();
				read.sub_type = data.masterTypeToString();
					//Every terminal the element is built with counts towards
					//the indexes, as Element::parseTerminal() keeps every one
					//whose position reads, in every <description>.
				QList<QDomElement> parsed;
				QList<QPointF> points;
				for (QDomElement d = definition.firstChildElement(QStringLiteral("description")) ;
					 !d.isNull() ; d = d.nextSiblingElement(QStringLiteral("description"))) {
					for (QDomElement t = d.firstChildElement(QStringLiteral("terminal")) ;
						 !t.isNull() ; t = t.nextSiblingElement(QStringLiteral("terminal")))
					{
						qreal x, y;
						if (QET::attributeIsAReal(t, QStringLiteral("x"), &x)
							&& QET::attributeIsAReal(t, QStringLiteral("y"), &y)) {
							parsed << t;
							points << QPointF(x, y);
						}
					}
				}
				const QList<QVariant> indexes = terminalIndexes(points);
				const QDomElement description = definition.firstChildElement(QStringLiteral("description"));
				for (QDomElement t = description.firstChildElement(QStringLiteral("terminal")) ;
					 !t.isNull() ; t = t.nextSiblingElement(QStringLiteral("terminal")))
				{
					const QUuid terminal_uuid(t.attribute(QStringLiteral("uuid")));
					if (terminal_uuid.isNull()) {
						continue;
					}
					DocumentTerminal terminal;
					terminal.uuid = terminal_uuid.toString();
					terminal.name = t.attribute(QStringLiteral("name"));
					terminal.master_label = t.attribute(QStringLiteral("use_master_label")) == QLatin1String("true");
					const int place = parsed.indexOf(t);
					if (place >= 0) {
						terminal.index = indexes.at(place);
					}
						//Terminals copied in the symbol editor can share a uuid:
						//a wire to it docks on the first of them in
						//Element::terminals(), the lowest index (findTerminals()
						//in diagram.cpp), which is the one a built folio stores
					const auto kept = read.terminals.constFind(terminal_uuid);
					if (kept == read.terminals.constEnd()
						|| (terminal.index.isValid()
							&& (!kept->index.isValid() || terminal.index.toInt() < kept->index.toInt()))) {
						read.terminals.insert(terminal_uuid, terminal);
					}
				}
				known = definitions.insert(type, read);
			}

			DocumentElement element;
			element.uuid = uuid.toString();
			element.diagram_uuid = diagram_uuid.toString();
			DiagramPosition position = border->convertPosition(
						QPointF(element_xml.attribute(QStringLiteral("x")).toDouble(),
								element_xml.attribute(QStringLiteral("y")).toDouble()));
			element.pos = position.toString();
			element.type = known->type;
			element.sub_type = known->sub_type;
			element.terminals = known->terminals;
				//The name this placed symbol gave a terminal: the
				//definition it shares with every other copy of the symbol
				//does not have it, so it is read from the element
			for (const QDomElement &label : QET::findInDomElement(
					 element_xml, QStringLiteral("terminalLabels"), QStringLiteral("terminalLabel"))) {
				const QUuid terminal(label.attribute(QStringLiteral("terminal")));
				auto found = element.terminals.find(terminal);
				if (!terminal.isNull() && found != element.terminals.end())
					found->name = label.attribute(QStringLiteral("name"));
			}
			element.location = element_xml.attribute(QStringLiteral("type"));
			element.sequence = elementSequence(element_xml);
			const QUuid group = ItemGroups::read(element_xml);
			element.group = group.isNull() ? QVariant() : QVariant(group.toString());
			element.informations.fromXml(
						element_xml.firstChildElement(QStringLiteral("elementInformations")),
						QStringLiteral("elementInformation"));
				//Element::actualLabel()
			const QString formula = element.informations.value(QStringLiteral("formula")).toString();
			if (formula.isEmpty()) {
				element.label = element.informations.value(QStringLiteral("label")).toString();
			} else {
				autonum::sequentialNumbers sequence;
				if (!readSequence(element_xml, &sequence)) {
					return refuse(QStringLiteral("an element's sequential numbers are saved the older way"));
				}
				autonum::FormulaContext context = folio_context;
				context.has_element = true;
				context.element_position = position;
				context.element_prefix = element_xml.attribute(QStringLiteral("prefix"));
				element.label = autonum::AssignVariables::formulaToLabel(formula, sequence, context);
			}

			for (const QDomElement &link : QET::findInDomElement(
					 element_xml, QStringLiteral("links_uuids"), QStringLiteral("link_uuid"))) {
				element.links << qMakePair(QUuid(link.attribute(QStringLiteral("uuid"))).toString(),
										   link.attribute(QStringLiteral("group_index"),
														  QStringLiteral("-1")).toInt());
			}

			on_this_folio.insert(uuid, int(elements.size()));
			elements << element;
		}

			//The conductors the folio builds, and only those: an end that is
			//not found, a conductor from a terminal to itself and a second
			//conductor between the same two terminals are all dropped on load.
		QSet<QString> joined;
		for (QDomElement conductor_xml : QET::findInDomElement(
				 diagram_xml, QStringLiteral("conductors"), QStringLiteral("conductor")))
		{
			if (!Conductor::valideXml(conductor_xml)) {
				continue;
			}
			const QUuid uuid(conductor_xml.attribute(QStringLiteral("uuid")));
			if (uuid.isNull()
				|| !conductor_xml.hasAttribute(QStringLiteral("element1"))
				|| !conductor_xml.hasAttribute(QStringLiteral("element2"))) {
				return refuse(QStringLiteral("a conductor has no saved uuid, or names its ends the older way"));
			}
			QString ends[2][2];
			bool found = true;
			for (int n = 0 ; n < 2 ; ++n)
			{
				const QString index = QString::number(n + 1);
				const QUuid owner(conductor_xml.attribute(QStringLiteral("element") + index));
				const QUuid terminal(conductor_xml.attribute(QStringLiteral("terminal") + index));
				const int e = on_this_folio.value(owner, -1);
				if (e < 0) {
						//Building the folio leaves this wire out and
						//says so (Diagram::wiresNotReconnected())
					unjoined.insert(diagram_uuid);
					found = false;
					break;
				}
				if (!elements.at(e).terminals.contains(terminal)) {
						//The folio would try the terminal's derived uuid;
						//leave that to it.
					return refuse(QStringLiteral("a conductor ends on a terminal not in its element's definition"));
				}
				const DocumentTerminal &t = elements.at(e).terminals.value(terminal);
				if (t.master_label) {
					return refuse(QStringLiteral("a conductor ends on a terminal showing its master's label"));
				}
				ends[n][0] = elements.at(e).uuid;
				ends[n][1] = t.uuid;
			}
			if (!found) {
				continue;
			}
			const QString a = ends[0][0] + ends[0][1], b = ends[1][0] + ends[1][1];
			if (a == b) {
				continue;
			}
			const QString pair = a < b ? a + b : b + a;
			if (joined.contains(pair)) {
				continue;
			}
			joined.insert(pair);

			DocumentConductor conductor;
			conductor.uuid = uuid.toString();
			conductor.diagram_uuid = diagram_uuid.toString();
			conductor.element1 = ends[0][0];
			conductor.terminal1 = ends[0][1];
			conductor.element2 = ends[1][0];
			conductor.terminal2 = ends[1][1];
				//ConductorProperties::fromXml()'s text, without reading the
				//rest of the properties -- or, as Conductor::refreshText()
				//makes it, what its formula gives.
			const QString formula = conductor_xml.attribute(QStringLiteral("formula"));
			if (formula.isEmpty()) {
				conductor.text = conductor_xml.attribute(QStringLiteral("num"));
			} else {
				autonum::sequentialNumbers sequence;
				if (conductor_xml.attribute(QStringLiteral("freezeLabel")) == QLatin1String("true")) {
					return refuse(QStringLiteral("a conductor's text made from a formula is frozen"));
				}
				if (!readSequence(conductor_xml, &sequence)) {
					return refuse(QStringLiteral("a conductor's sequential numbers are saved the older way"));
				}
				autonum::FormulaContext context = folio_context;
				context.has_conductor = true;
				context.wire_function = conductor_xml.attribute(QStringLiteral("function"));
				context.wire_tension_protocol = conductor_xml.attribute(QStringLiteral("tension_protocol"));
				context.wire_color = conductor_xml.attribute(QStringLiteral("conductor_color"));
				context.wire_section = conductor_xml.attribute(QStringLiteral("conductor_section"));
				conductor.text = autonum::AssignVariables::formulaToLabel(formula, sequence, context);
			}
			conductors << conductor;
		}

		diagram_uuids << diagram_uuid;
		diagram_infos << border->titleblockInformation();
		diagram_dates << border->date();
	}

		//The links the folios make (Element::initLink()): a link to an
		//element the project does not have is dropped there too. Anything
		//else they would resolve one way or another -- a link only one side
		//lists, between kinds that cannot link, or a second coil for a
		//contact -- is left to them.
	QHash<QString, int> element_index;
	for (int i = 0 ; i < elements.size() ; ++i) {
		element_index.insert(elements.at(i).uuid, i);
	}
	auto canLink = [](const QString &a, const QString &b) {
		return (a == QLatin1String("master") && b == QLatin1String("slave"))
			|| (a == QLatin1String("slave") && b == QLatin1String("master"))
			|| (a == QLatin1String("next_report") && b == QLatin1String("previous_report"))
			|| (a == QLatin1String("previous_report") && b == QLatin1String("next_report"));
	};
	for (DocumentElement &element : elements)
	{
		QList<QPair<QString, int>> kept;
		QSet<QString> seen;
		for (const auto &link : std::as_const(element.links))
		{
			const int other = element_index.value(link.first, -1);
			if (other < 0) {
				continue;
			}
			const DocumentElement &partner = elements.at(other);
			bool listed_back = false;
			for (const auto &back : partner.links) {
				listed_back |= back.first == element.uuid;
			}
			if (seen.contains(link.first) || !listed_back
				|| !canLink(element.type, partner.type)) {
				return refuse(QStringLiteral("a link is not one the folios would make as saved"));
			}
			seen.insert(link.first);
			kept << link;
		}
		if (kept.size() > 1 && element.type != QLatin1String("master")) {
			return refuse(QStringLiteral("a link is not one the folios would make as saved"));
		}
		element.links = kept;
	}

		//Everything could be read: write it.
	QSqlQuery query(m_data_base);
	for (const QString &table : {QStringLiteral("diagram"), QStringLiteral("diagram_info"),
								 QStringLiteral("element"), QStringLiteral("element_info"),
								 QStringLiteral("conductor"), QStringLiteral("terminal"),
								 QStringLiteral("link")}) {
		query.exec(QStringLiteral("DELETE FROM ") + table);
	}
	m_dirty_link_elements.clear();
	m_moved_elements.clear();

	for (int i = 0 ; i < diagram_uuids.size() ; ++i)
	{
		m_insert_diagram_query.bindValue(":uuid", diagram_uuids.at(i).toString());
		m_insert_diagram_query.bindValue(":pos", i + 1);
		if (!m_insert_diagram_query.exec()) {
			qDebug() << "projectDataBase::populateFromDocument diagram insert error : " << m_insert_diagram_query.lastError();
		}
		bindDiagramInfoValues(m_insert_diagram_info_query, diagram_uuids.at(i),
							  diagram_infos.at(i), diagram_dates.at(i));
		if (!m_insert_diagram_info_query.exec()) {
			qDebug() << "projectDataBase::populateFromDocument diagram_info insert error : " << m_insert_diagram_info_query.lastError();
		}
	}

	for (const DocumentElement &element : std::as_const(elements))
	{
		m_insert_elements_query.bindValue(QStringLiteral(":uuid"), element.uuid);
		m_insert_elements_query.bindValue(QStringLiteral(":diagram_uuid"), element.diagram_uuid);
		m_insert_elements_query.bindValue(QStringLiteral(":pos"), element.pos);
		m_insert_elements_query.bindValue(QStringLiteral(":type"), element.type);
		m_insert_elements_query.bindValue(QStringLiteral(":sub_type"), element.sub_type);
		m_insert_elements_query.bindValue(QStringLiteral(":group_uuid"), element.group);
		m_insert_elements_query.bindValue(QStringLiteral(":definition"), element.location);
		m_insert_elements_query.bindValue(QStringLiteral(":sequence"), sequenceValue(element.sequence));
		if (!m_insert_elements_query.exec()) {
			qDebug() << "projectDataBase::populateFromDocument element insert error : " << m_insert_elements_query.lastError();
		}
		bindElementInfoValues(m_insert_element_info_query, element.uuid, element.informations,
							  element.label);
		if (!m_insert_element_info_query.exec()) {
			qDebug() << "projectDataBase::populateFromDocument element_info insert error : " << m_insert_element_info_query.lastError();
		}
	}

	query.prepare(QStringLiteral("INSERT INTO link (element_uuid, linked_uuid, group_index, ord) "
								 "VALUES (:element_uuid, :linked_uuid, :group_index, :ord)"));
	for (const DocumentElement &element : std::as_const(elements)) {
		int ord = 0;
		for (const auto &link : element.links) {
			query.bindValue(QStringLiteral(":element_uuid"), element.uuid);
			query.bindValue(QStringLiteral(":linked_uuid"), link.first);
			query.bindValue(QStringLiteral(":group_index"), link.second >= 0 ? QVariant(link.second) : QVariant());
			query.bindValue(QStringLiteral(":ord"), ord++);
			if (!query.exec()) {
				qDebug() << "projectDataBase::populateFromDocument link insert error : " << query.lastError();
			}
		}
	}
	m_holds_links = true;

	for (const DocumentConductor &conductor : std::as_const(conductors))
	{
		for (const auto &end : {std::make_pair(conductor.element1, conductor.terminal1),
								std::make_pair(conductor.element2, conductor.terminal2)}) {
			const DocumentElement &owner = elements.at(element_index.value(end.first));
			const DocumentTerminal &terminal = owner.terminals.value(QUuid(end.second));
			insertTerminal(end.second, end.first, terminal.name, terminal.index);
		}
		m_insert_conductor_query.bindValue(QStringLiteral(":uuid"), conductor.uuid);
		m_insert_conductor_query.bindValue(QStringLiteral(":diagram_uuid"), conductor.diagram_uuid);
		m_insert_conductor_query.bindValue(QStringLiteral(":terminal1_uuid"), conductor.terminal1);
		m_insert_conductor_query.bindValue(QStringLiteral(":terminal1_element_uuid"), conductor.element1);
		m_insert_conductor_query.bindValue(QStringLiteral(":terminal2_uuid"), conductor.terminal2);
		m_insert_conductor_query.bindValue(QStringLiteral(":terminal2_element_uuid"), conductor.element2);
		m_insert_conductor_query.bindValue(QStringLiteral(":text"), conductor.text);
		if (!m_insert_conductor_query.exec()) {
			qDebug() << "projectDataBase::populateFromDocument conductor insert error : " << m_insert_conductor_query.lastError();
		}
	}

		//While every folio is still built, their conductors are watched for
		//property changes as populateConductorTable() does -- the one walk
		//over the built folios left here.
	for (Diagram *diagram : diagrams) {
		for (Conductor *conductor : diagram->conductors()) {
			if (conductor->terminal1->parentElement() && conductor->terminal2->parentElement()) {
				watchConductor(conductor);
			}
		}
	}
	m_folios_with_unjoined_wires = unjoined;
	return true;
}

/**
	@brief projectDataBase::foliosWithUnjoinedWires
	@return the uuids of the folios whose document has a wire that building
	them will leave out, an end of it not being found: those whose
	Diagram::wiresNotReconnected() will not be empty. Known when the
	database was last filled from the document, else empty.
*/
QSet<QUuid> projectDataBase::foliosWithUnjoinedWires() const
{
	return m_folios_with_unjoined_wires;
}

/**
	@brief projectDataBase::elementTypesOnFolios
	@return the kind (ElementData::typeToString()) of every symbol on the
	folios @p folios, by uuid, read from the element table as it is: for
	folios not built yet (lazy folios) its rows came from the document
	and nothing can have changed them. A symbol whose definition was not
	found has no row.
*/
QHash<QUuid, QString> projectDataBase::elementTypesOnFolios(const QSet<QUuid> &folios) const
{
	QHash<QUuid, QString> types;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT uuid, type FROM element WHERE diagram_uuid = :folio"));
	for (const QUuid &folio : folios) {
		query.bindValue(QStringLiteral(":folio"), folio.toString());
		if (!query.exec()) {
			continue;
		}
		while (query.next()) {
			types.insert(QUuid(query.value(0).toString()), query.value(1).toString());
		}
	}
	return types;
}

/**
	@brief projectDataBase::symbolsOnFolios
	@return the symbols on the folios @p folios, folio by folio in that
	order and on each in the order of its rows -- the order the folio
	places them -- read from the element table as it is (see
	elementTypesOnFolios()). A symbol whose definition was not found has
	no row.
*/
QList<projectDataBase::FolioSymbol> projectDataBase::symbolsOnFolios(const QList<QUuid> &folios) const
{
	QList<FolioSymbol> symbols;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT uuid, type, definition, sequence FROM element "
								 "WHERE diagram_uuid = :folio ORDER BY rowid"));
	for (const QUuid &folio : folios) {
		query.bindValue(QStringLiteral(":folio"), folio.toString());
		if (!query.exec()) {
			continue;
		}
		while (query.next()) {
			symbols.append({QUuid(query.value(0).toString()), folio, query.value(1).toString(),
							query.value(2).toString(), sequenceFromValue(query.value(3))});
		}
	}
	return symbols;
}

/**
	@brief projectDataBase::linkRows
	@return what a list of symbols to link shows of each symbol of
	@p elements, read from qet_devices and qet_wires, so that a symbol on
	a folio not built yet (lazy folios) is listed without building it. A
	symbol with no wire has empty wire fields; one the database does not
	know has no entry.
	@param wires : false leaves the wire fields empty, for a list that does
	not show them: on a big project looking for the wires takes seconds
*/
QHash<QUuid, projectDataBase::LinkRow> projectDataBase::linkRows(const QList<QUuid> &elements,
																	bool wires) const
{
	QHash<QUuid, LinkRow> rows;
	QSqlQuery device(m_data_base);
	device.prepare(QStringLiteral("SELECT label, comment, sub_kind, position FROM qet_devices "
								  "WHERE device_uuid = :uuid"));
		//The first wire on it, else its first pipe or signal line, as the
		//list finds it on a built folio report
	QSqlQuery wire(m_data_base);
	wire.prepare(QStringLiteral("SELECT wire_number, function, voltage, colour, section "
								"FROM qet_wires WHERE from_device_uuid = :uuid "
								"OR to_device_uuid = :uuid "
								"ORDER BY CASE WHEN %1 THEN 0 ELSE 1 END LIMIT 1")
				 .arg(electricalWireSql(QStringLiteral("medium"))));
	for (const QUuid &element : elements) {
		device.bindValue(QStringLiteral(":uuid"), element.toString());
		if (!device.exec() || !device.next()) {
			continue;
		}
		LinkRow row;
		row.label = device.value(0).toString();
		row.comment = device.value(1).toString();
		row.sub_kind = device.value(2).toString();
		row.position = device.value(3).toString();
		if (!wires) {
			rows.insert(element, row);
			continue;
		}
		wire.bindValue(QStringLiteral(":uuid"), element.toString());
		if (wire.exec() && wire.next()) {
			row.wire_number = wire.value(0).toString();
			row.wire_function = wire.value(1).toString();
			row.wire_voltage = wire.value(2).toString();
			row.wire_colour = wire.value(3).toString();
			row.wire_section = wire.value(4).toString();
		}
		rows.insert(element, row);
	}
	return rows;
}

/**
	@brief projectDataBase::wiresOnFolios
	@return the wires on the folios @p folios, folio by folio in that order,
	read from the conductor table as it is (see elementTypesOnFolios())
*/
QList<projectDataBase::FolioWire> projectDataBase::wiresOnFolios(const QList<QUuid> &folios) const
{
	QList<FolioWire> wires;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT c.text, e1.type, e2.type, m.value FROM conductor c "
								 "LEFT JOIN element e1 ON e1.uuid = c.terminal1_element_uuid "
								 "LEFT JOIN element e2 ON e2.uuid = c.terminal2_element_uuid "
								 "LEFT JOIN conductor_properties m ON m.conductor_uuid = c.uuid AND m.name = 'medium' "
								 "WHERE c.diagram_uuid = :folio ORDER BY c.rowid"));
	for (const QUuid &folio : folios) {
		query.bindValue(QStringLiteral(":folio"), folio.toString());
		if (!query.exec()) {
			continue;
		}
		while (query.next()) {
			wires.append({query.value(0).toString(), query.value(1).toString(),
						  query.value(2).toString(), query.value(3).toString()});
		}
	}
	return wires;
}

/**
	@brief projectDataBase::elementLabel
	@return the label the symbol @p element shows, read from the element
	info table as it is (see elementTypesOnFolios())
*/
QString projectDataBase::elementLabel(const QUuid &element) const
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT label FROM element_info WHERE element_uuid = :uuid"));
	query.bindValue(QStringLiteral(":uuid"), element.toString());
	return query.exec() && query.next() ? query.value(0).toString() : QString();
}

/**
	@brief projectDataBase::terminalName
	@return the name of the terminal @p terminal of the symbol @p element,
	read from the terminal table as it is (see elementTypesOnFolios()): a
	terminal a wire ends on has a row
*/
QString projectDataBase::terminalName(const QUuid &terminal, const QUuid &element) const
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT name FROM terminal WHERE uuid = :uuid AND element_uuid = :element"));
	query.bindValue(QStringLiteral(":uuid"), terminal.toString());
	query.bindValue(QStringLiteral(":element"), element.toString());
	return query.exec() && query.next() ? query.value(0).toString() : QString();
}

/**
	@brief projectDataBase::potentialWires
	@return the wires at the potential of @p wire, @p wire included, read
	from the conductor, element and link tables as they are (see
	elementTypesOnFolios()), followed as Conductor::relatedPotentialConductors()
	follows them over every folio: through a wire's ends, from a folio
	report to the terminals of every report of its star, and from a
	terminal block's terminal to its others. Nothing when a terminal block
	on the way isolates its terminals (their groups are in its definition,
	not in the database), @p wire has no row, or it is of another medium
	than electrical (a pipe, a signal): it has no potential.
*/
std::optional<QSet<QUuid>> projectDataBase::potentialWires(const QUuid &wire)
{
		//One rule set for one wire and for all of them: potentialGroupsOf()
	const PotentialGroups groups = potentialGroups();
	const auto group = groups.group_of.constFind(wire);
	if (group == groups.group_of.constEnd() || groups.unknown.contains(group.value())) {
		return std::nullopt;
	}
	QSet<QUuid> wires;
	for (auto it = groups.group_of.constBegin() ; it != groups.group_of.constEnd() ; ++it)
		if (it.value() == group.value())
			wires.insert(it.key());
	return wires;
}

/**
	@brief projectDataBase::potentialGroups
	@return the potentials of the whole project, found in one pass over the
	conductor, element and link tables, by the rules potentialWires() follows
	for one wire: through a wire's ends, from a folio report to the terminals
	of every report of its star, and from a terminal block's terminal
	to its others. A group is unknown when a terminal block in it isolates its
	terminals (their groups are in its definition, not in the database): a
	check must not call that a mismatch. Wires without a row are not listed,
	nor the wires of another medium than electrical (a pipe, a signal): they
	have no potential, and join nothing.
	Costs one read of each table, however many wires there are, where asking
	potentialWires() for each wire reads them all again every time.
*/
projectDataBase::PotentialGroups projectDataBase::potentialGroupsOf(const QSqlDatabase &db)
{
	using Node = std::pair<QString, QString>;   //element uuid, terminal uuid
	QHash<Node, int> index;
	QList<int> parent;
	QHash<QString, QList<int>> nodes_of;
	QList<std::pair<QString, int>> wires;
	const auto node_id = [&](const Node &n) {
		const auto known = index.constFind(n);
		if (known != index.constEnd()) return known.value();
		const int id = static_cast<int>(parent.size());
		index.insert(n, id);
		parent << id;
		nodes_of[n.first] << id;
		return id;
	};
	const auto find = [&](int x) {
		while (parent[x] != x) {
			parent[x] = parent[parent[x]];
			x = parent[x];
		}
		return x;
	};
	const auto join = [&](int a, int b) {
		a = find(a);
		b = find(b);
		if (a != b) parent[b] = a;
	};

		//Pipes and signals, from the attribute their wires are saved with
	QSet<QString> not_electrical;
	{
		QSqlQuery query(db);
			//by the key of the table, not by a read of all its rows
		query.exec(QStringLiteral("SELECT conductor_uuid, value FROM conductor_properties "
								  "WHERE conductor_uuid IN (SELECT uuid FROM conductor) "
								  "AND name = 'medium'"));
		while (query.next())
			if (TerminalData::mediumFromString(query.value(1).toString()) != TerminalData::Electrical)
				not_electrical.insert(query.value(0).toString());
	}

	{
		QSqlQuery query(db);
		query.exec(QStringLiteral("SELECT uuid, terminal1_element_uuid, terminal1_uuid, "
								  "terminal2_element_uuid, terminal2_uuid FROM conductor"));
		while (query.next()) {
			if (not_electrical.contains(query.value(0).toString())) continue;
			const int a = node_id({query.value(1).toString(), query.value(2).toString()});
			const int b = node_id({query.value(3).toString(), query.value(4).toString()});
			join(a, b);
			wires.append({query.value(0).toString(), a});
		}
	}

		//The symbols each symbol is linked to, in one read; both ways, as a
		//file written by another program may name a link on one side only
	QHash<QString, QStringList> partners_of;
	{
		QSqlQuery query(db);
		query.exec(QStringLiteral("SELECT element_uuid, linked_uuid FROM link ORDER BY element_uuid, ord, rowid"));
		while (query.next())
		{
			partners_of[query.value(0).toString()] << query.value(1).toString();
			partners_of[query.value(1).toString()] << query.value(0).toString();
		}
	}
	QSet<QString> reports_done;

		//The terminal blocks that isolate their terminals, from the table
		//the symbols write their information through, so a .qetdb read
		//by itself gives the same answer as the project opened from it
	QSet<QString> isolating;
	{
		QSqlQuery query(db);
		query.exec(QStringLiteral("SELECT element_uuid, value FROM element_information "
								  "WHERE name = 'potential_isolating'"));
		while (query.next())
			if (QET::infoFlagIsTrue(query.value(1).toString()))
				isolating.insert(query.value(0).toString());
	}

	QList<int> isolated;
	{
		QSqlQuery query(db);
		query.exec(QStringLiteral("SELECT uuid, type FROM element"));
		while (query.next()) {
			const QString element = query.value(0).toString();
			const ElementData::Type kind = ElementData::typeFromString(query.value(1).toString());
			if (kind & ElementData::AllReport) {
					//Every report of a star, also through one with no wire
				if (reports_done.contains(element)) continue;
				reports_done << element;
				QStringList star {element};
				QList<int> wired;
				int reports_with_wires = 0;
				for (int i = 0 ; i < star.size() ; ++i) {
					const auto nodes = nodes_of.constFind(star.at(i));
					if (nodes != nodes_of.constEnd()) {
						++reports_with_wires;
						wired << nodes.value();
					}
					for (const QString &partner : partners_of.value(star.at(i)))
						if (!reports_done.contains(partner)) {
							reports_done << partner;
							star << partner;
						}
				}
				if (reports_with_wires > 1)
					for (int a : std::as_const(wired))
						join(wired.first(), a);
				continue;
			}
			const auto own = nodes_of.constFind(element);
			if (own == nodes_of.constEnd()) continue;
			if (kind & ElementData::Terminal) {
				for (int a : *own)
					join(own->first(), a);
				if (isolating.contains(element))
					isolated << own->first();
			} else if (kind & ElementData::Junction) {
				//A junction joins its own terminals into one potential -- the
				//pass-through a wire is drawn for -- but it isolates nothing:
				//its terminals are one node, so there is no separation to keep
				for (int a : *own)
					join(own->first(), a);
			}
		}
	}

		//Bridges, when the project says they join the circuit (#2048): the
		//terminal blocks one lies across are one potential, as
		//relatedPotentialTerminal() follows them. A block whose function
		//separation is ticked is never joined
		//The symbols joined as one terminal, when the project says they are
		//one circuit (#2136), are followed the same way
	const bool bridges_join = bridgesJoinPotentialOf(db);
	const bool drawings_join = joinedTerminalsOneCircuitOf(db);
	if (bridges_join || drawings_join) {
		QList<QStringList> bridges;
		if (bridges_join) {
				//Bridges of the terminal strip editor: one per strip and
				//section, the bridge's own [n] in the section when a strip
				//holds several
			QSqlQuery query(db);
			query.exec(QStringLiteral("SELECT strip_uuid, section, value FROM terminal_strip_value "
									  "WHERE section LIKE 'terminal_strip/terminal_strip_bridge%/real_terminals/real_terminal' "
									  "AND name = 'uuid' ORDER BY strip_uuid, section, ord"));
			QHash<QString, int> bridge_of;
			while (query.next()) {
				const QString key = query.value(0).toString() + QLatin1Char('|') + query.value(1).toString();
				auto known = bridge_of.find(key);
				if (known == bridge_of.end()) {
					known = bridge_of.insert(key, static_cast<int>(bridges.size()));
					bridges.append(QStringList());
				}
				bridges[known.value()] << query.value(2).toString();
			}
		}
		if (bridges_join) {
				//Bridges drawn on the folios, sheet references left out:
				//they carry the bridge to the next folio, they are no block
			QSqlQuery query(db);
			query.exec(QStringLiteral("SELECT bridge_uuid, ord, name, value FROM bridge_value "
									  "WHERE section = 'bridge/terminals/terminal' "
									  "AND name IN ('element', 'reference') ORDER BY bridge_uuid, ord"));
			QHash<std::pair<QString, int>, std::pair<QString, bool>> landing;
			while (query.next()) {
				const std::pair<QString, int> key {query.value(0).toString(), query.value(1).toInt()};
				auto &value = landing[key];
				if (query.value(2).toString() == QLatin1String("element"))
					value.first = query.value(3).toString();
				else
					value.second = query.value(3).toString() == QLatin1String("1");
			}
			QHash<QString, int> bridge_of;
			for (auto it = landing.cbegin() ; it != landing.cend() ; ++it) {
				if (it.value().second || it.value().first.isEmpty()) continue;
				auto known = bridge_of.find(it.key().first);
				if (known == bridge_of.end()) {
					known = bridge_of.insert(it.key().first, static_cast<int>(bridges.size()));
					bridges.append(QStringList());
				}
				bridges[known.value()] << it.value().first;
			}
		}
			//A symbol joined to a terminal as one more drawing of it
			//(issue #2136) is in the terminal's bridges
		QHash<QString, QStringList> drawings_of;
		{
			QSqlQuery query(db);
			query.exec(QStringLiteral("SELECT strip_uuid, section, ord, name, value "
									  "FROM terminal_strip_value "
									  "WHERE section LIKE 'terminal_strip/layout/physical_terminal%/real_terminal' "
									  "AND name IN ('element_uuid', 'drawing_of') "
									  "ORDER BY strip_uuid, section, ord"));
			QHash<QString, std::pair<QString, QString>> rows;
			while (query.next()) {
				const QString key = query.value(0).toString() + QLatin1Char('|')
						+ query.value(1).toString() + QLatin1Char('|')
						+ query.value(2).toString();
				auto &row = rows[key];
				if (query.value(3).toString() == QLatin1String("element_uuid"))
					row.first = query.value(4).toString();
				else
					row.second = query.value(4).toString();
			}
			for (const auto &row : std::as_const(rows))
				if (!row.first.isEmpty() && !row.second.isEmpty())
					drawings_of[row.second] << row.first;
		}
		if (drawings_join)
			for (auto it = drawings_of.cbegin() ; it != drawings_of.cend() ; ++it)
				bridges << QStringList {it.key()};
		for (QStringList blocks : std::as_const(bridges)) {
			for (const QString &block : QStringList(blocks))
				blocks << drawings_of.value(block);
			int first = -1;
			for (const QString &block : blocks) {
				if (isolating.contains(block)) continue;
					//One with no wire of its own too: two of these lists
					//may meet at it
				if (!nodes_of.contains(block)) node_id({block, QString()});
				const QList<int> own = nodes_of.value(block);
				if (first < 0) first = own.first();
				for (int a : own)
					join(first, a);
			}
		}
	}

	PotentialGroups groups;
	QHash<int, int> number_of;
	for (const auto &wire : std::as_const(wires)) {
		const int root = find(wire.second);
		auto number = number_of.find(root);
		if (number == number_of.end())
			number = number_of.insert(root, groups.count++);
		groups.group_of.insert(QUuid(wire.first), number.value());
	}
	for (int node : std::as_const(isolated)) {
		const auto number = number_of.constFind(find(node));
		if (number != number_of.constEnd())
			groups.unknown.insert(number.value());
	}
	return groups;
}

projectDataBase::PotentialGroups projectDataBase::potentialGroups()
{
		//The medium of a wire is one of its properties
	flushConductorProperties();
	return potentialGroupsOf(m_data_base);
}

QSet<QUuid> projectDataBase::otherMediumWires() const
{
	QSet<QUuid> wires;
	QSqlQuery query(m_data_base);
	query.exec(QStringLiteral("SELECT conductor_uuid, value FROM conductor_properties WHERE name = 'medium'"));
	while (query.next())
		if (TerminalData::mediumFromString(query.value(1).toString()) != TerminalData::Electrical)
			wires.insert(QUuid(query.value(0).toString()));
		//The table may not have the latest rows yet; what is held in
		//memory has them
	for (auto it = m_conductor_properties.constBegin() ; it != m_conductor_properties.constEnd() ; ++it) {
		if (it.value().m_medium == TerminalData::Electrical)
			wires.remove(it.key());
		else
			wires.insert(it.key());
	}
	return wires;
}

QString projectDataBase::electricalWireSql(const QString &medium)
{
	return QStringLiteral("COALESCE(%1, '') NOT IN ('%2', '%3')")
			.arg(medium, TerminalData::mediumToString(TerminalData::Pipe),
				 TerminalData::mediumToString(TerminalData::Signal));
}

/**
	@brief projectDataBase::refreshPotentialMembers
	Rebuild the TEMP table potential_member (wire_uuid, potential_id,
	is_unknown) from potentialGroups(), and make the TEMP view
	wire_potential_view over it: one row per wire with its potential, its
	effective potential type and where that type comes from ('wire' for the
	wire's own stored potential_type; a source-derived type will be 'source'),
	and the TEMP view potential_view: one row per potential, with its wires,
	terminals, folios, wire numbers, whether it carries several, and its
	names (the labels of its folio reports).
	All are TEMP on purpose: a .qetdb that holds a view outside the fixed
	list is refused as damaged by every QET that does not know it
	(QetDbFile), so nothing here is ever saved, and the file carries no
	data that could disagree with the drawing. Run on request only, never on
	a load, an edit or a paint.
*/
bool projectDataBase::refreshPotentialMembersOf(QSqlDatabase db, QHash<int, QStringList> *conflicts)
{
	const PotentialGroups groups = potentialGroupsOf(db);
		//Types from the source terminals count only in the mode that
		//draws from them: in the others they are kept, never applied
	DerivedPotentialTypes derived;
	if (potentialModeOf(db) == PotentialTypes::Mode::AtSource)
		derived = derivedPotentialTypesOf(db, groups);
	if (conflicts)
		*conflicts = derived.conflicts;

	QSqlQuery query(db);
	bool ok = true;
	const auto run = [&](const QString &sql) {
		if (!query.exec(sql)) {
			qDebug() << "projectDataBase::refreshPotentialMembersOf" << query.lastError();
			ok = false;
		}
	};
	run(QStringLiteral("CREATE TEMP TABLE IF NOT EXISTS potential_member ("
					   "wire_uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
					   "potential_id INTEGER NOT NULL, "
					   "is_unknown INTEGER NOT NULL, "
					   "derived_type TEXT)"));
		//Made again each time, so an old definition never outlives a change
	run(QStringLiteral("DROP VIEW IF EXISTS temp.wire_potential_view"));
	run(QStringLiteral(
		"CREATE TEMP VIEW wire_potential_view AS SELECT "
		"c.uuid AS wire_uuid, m.potential_id AS potential_id, "
		"COALESCE(m.is_unknown, 0) AS is_unknown, "
			//A wire's own type wins over the one it takes from a source
		"COALESCE(NULLIF(p.value, ''), m.derived_type) AS potential_type, "
		"CASE WHEN NULLIF(p.value, '') IS NOT NULL THEN 'wire' "
		"WHEN m.derived_type IS NOT NULL THEN 'source' END AS source "
		"FROM main.conductor c "
		"LEFT JOIN temp.potential_member m ON m.wire_uuid = c.uuid "
		"LEFT JOIN main.conductor_properties p ON p.conductor_uuid = c.uuid AND p.name = 'potential_type'"));
		//One row per potential, over the same members: its wires, the
		//terminals they end on, its folios, and its wire numbers. A
		//potential is one number in QElectroTech's own numbering;
		//several_numbers marks one that carries more (RSWire draws a
		//busbar's stubs with a number each). names are the labels of the
		//folio reports on it. potential_key, the potential's
		//smallest wire uuid, names it from one refresh to the next while that
		//wire is there; potential_id is only this refresh's number.
	run(QStringLiteral("DROP VIEW IF EXISTS temp.potential_view"));
	run(QStringLiteral(
		"CREATE TEMP VIEW potential_view AS SELECT "
		"MIN(c.uuid) AS potential_key, m.potential_id AS potential_id, "
		"COUNT(*) AS wires, "
		"(SELECT COUNT(*) FROM ("
			"SELECT c2.terminal1_element_uuid, c2.terminal1_uuid FROM main.conductor c2 "
			"JOIN temp.potential_member m2 ON m2.wire_uuid = c2.uuid WHERE m2.potential_id = m.potential_id "
			"UNION SELECT c2.terminal2_element_uuid, c2.terminal2_uuid FROM main.conductor c2 "
			"JOIN temp.potential_member m2 ON m2.wire_uuid = c2.uuid WHERE m2.potential_id = m.potential_id"
		")) AS terminals, "
		"COUNT(DISTINCT c.diagram_uuid) AS folios, MIN(d.pos) AS first_folio_number, "
		"(SELECT group_concat(n, ', ') FROM ("
			"SELECT DISTINCT NULLIF(c3.text, '') AS n FROM main.conductor c3 "
			"JOIN temp.potential_member m3 ON m3.wire_uuid = c3.uuid "
			"WHERE m3.potential_id = m.potential_id AND NULLIF(c3.text, '') IS NOT NULL ORDER BY n"
		")) AS wire_numbers, "
		"CASE WHEN COUNT(DISTINCT NULLIF(c.text, '')) > 1 THEN 1 ELSE 0 END AS several_numbers, "
			//The names of the potential: the labels of the folio reports on
			//it, which name the signal across the folios (and which chained
			//reports link by)
		"(SELECT group_concat(n, ', ') FROM ("
			"SELECT DISTINCT NULLIF(ei.label, '') AS n FROM main.conductor c4 "
			"JOIN temp.potential_member m4 ON m4.wire_uuid = c4.uuid "
			"JOIN main.element e ON e.uuid IN (c4.terminal1_element_uuid, c4.terminal2_element_uuid) "
			"JOIN main.element_info ei ON ei.element_uuid = e.uuid "
			"WHERE m4.potential_id = m.potential_id "
			"AND e.type IN ('next_report', 'previous_report') "
			"AND NULLIF(ei.label, '') IS NOT NULL ORDER BY n"
		")) AS names, "
			//Its type when its wires agree on one; none when they do not
			//(potential_mismatch lists those)
		"CASE WHEN COUNT(DISTINCT v.potential_type) = 1 THEN MIN(v.potential_type) END AS potential_type, "
		"MAX(m.is_unknown) AS is_unknown "
		"FROM main.conductor c "
		"JOIN temp.potential_member m ON m.wire_uuid = c.uuid "
		"LEFT JOIN main.diagram d ON d.uuid = c.diagram_uuid "
		"LEFT JOIN temp.wire_potential_view v ON v.wire_uuid = c.uuid "
		"GROUP BY m.potential_id"));
	const bool own_transaction = db.transaction();
	run(QStringLiteral("DELETE FROM temp.potential_member"));
	query.prepare(QStringLiteral("INSERT INTO temp.potential_member (wire_uuid, potential_id, is_unknown, derived_type) "
								 "VALUES (:wire, :potential, :unknown, :derived)"));
	for (auto it = groups.group_of.constBegin() ; it != groups.group_of.constEnd() ; ++it) {
		query.bindValue(QStringLiteral(":wire"), it.key().toString());
		query.bindValue(QStringLiteral(":potential"), it.value());
		query.bindValue(QStringLiteral(":unknown"), groups.unknown.contains(it.value()) ? 1 : 0);
		const auto type = derived.type_of.constFind(it.key());
		query.bindValue(QStringLiteral(":derived"), type == derived.type_of.constEnd()
						? QVariant(QMetaType(QMetaType::QString)) : QVariant(type.value()));
		if (!query.exec()) {
			qDebug() << "projectDataBase::refreshPotentialMembersOf insert" << query.lastError();
			ok = false;
		}
	}
	if (own_transaction && !db.commit()) {
		qDebug() << "projectDataBase::refreshPotentialMembersOf commit" << db.lastError();
		ok = false;
	}
	return ok;
}

void projectDataBase::refreshPotentialMembers()
{
		//newQuery() writes the pending wire properties first
	flushConductorProperties();
	refreshPotentialMembersOf(m_data_base);
}

/**
	@brief projectDataBase::bridgesJoinPotentialOf
	@return true when the project whose project_setting rows @p db holds
	says that bridges join the circuit (<bridge_potential join="true"/> in
	its defaults for new folios, #2048). False when there is none.
*/
bool projectDataBase::bridgesJoinPotentialOf(const QSqlDatabase &db)
{
	QSqlQuery query(db);
	query.exec(QStringLiteral("SELECT value FROM project_setting "
							  "WHERE section = 'newdiagrams/bridge_potential' AND name = 'join'"));
	return query.next() && query.value(0).toString() == QLatin1String("true");
}

/**
	@brief projectDataBase::joinedTerminalsOneCircuitOf
	@return true when the project whose project_setting rows @p db holds
	says that the symbols joined as one terminal are one circuit
	(<terminal_join one_circuit="true"/> in its defaults for new folios,
	issue #2136). False when there is none.
*/
bool projectDataBase::joinedTerminalsOneCircuitOf(const QSqlDatabase &db)
{
	QSqlQuery query(db);
	query.exec(QStringLiteral(
			"SELECT value FROM project_setting "
			"WHERE section = 'newdiagrams/terminal_join' "
			"AND name = 'one_circuit'"));
	return query.next()
			&& query.value(0).toString() == QLatin1String("true");
}

/**
	@brief projectDataBase::potentialModeOf
	@return the mode of the project whose project_setting rows @p db holds:
	the <potentialtypes> element's mode, or, for a file saved before the
	modes, its enabled flag (the per-wire mode). Off when there is none.
*/
PotentialTypes::Mode projectDataBase::potentialModeOf(const QSqlDatabase &db)
{
	QSqlQuery query(db);
	query.exec(QStringLiteral("SELECT name, value FROM project_setting "
							  "WHERE section = 'potentialtypes' AND name IN ('mode', 'enabled')"));
	QString mode, enabled;
	while (query.next())
		(query.value(0).toString() == QLatin1String("mode") ? mode : enabled) = query.value(1).toString();
	if (!mode.isNull())
		return PotentialTypes::modeFromName(mode);
	return enabled.toInt() != 0 ? PotentialTypes::Mode::PerWire : PotentialTypes::Mode::Off;
}

/**
	@brief projectDataBase::derivedPotentialTypesOf
	The types wires take from the source terminals declared on placed
	symbols (the element_value rows of section potentialSources/source, as
	Element::appendDataXml() writes them), spread over each potential of
	@p groups. A potential whose sources all name one type gives it to each
	of its wires; one whose sources name more is a conflict and gives none.
	A potential whose extent is unknown gives none either: a terminal block
	that isolates its terminals may split it, so a type there would be a
	guess. Reads @p db only, so a .qetdb gives the project's answer.
*/
projectDataBase::DerivedPotentialTypes projectDataBase::derivedPotentialTypesOf(
		const QSqlDatabase &db, const PotentialGroups &groups)
{
	DerivedPotentialTypes derived;

		//element uuid, ord -> terminal, type
	QHash<std::pair<QUuid, int>, std::pair<QUuid, QString>> sources;
	{
		QSqlQuery query(db);
		query.setForwardOnly(true);
		query.exec(QStringLiteral("SELECT element_uuid, ord, name, value FROM element_value "
								  "WHERE section = 'potentialSources/source'"));
		while (query.next()) {
			auto &source = sources[{QUuid(query.value(0).toString()), query.value(1).toInt()}];
			if (query.value(2).toString() == QLatin1String("terminal"))
				source.first = QUuid(query.value(3).toString());
			else if (query.value(2).toString() == QLatin1String("type"))
				source.second = query.value(3).toString();
		}
	}
	if (sources.isEmpty())
		return derived;

		//The potential at each declared terminal: that of a wire ending there
	QHash<std::pair<QUuid, QUuid>, int> potential_at;
	for (auto it = sources.constBegin() ; it != sources.constEnd() ; ++it)
		potential_at.insert({it.key().first, it.value().first}, -1);
	{
		QSqlQuery query(db);
		query.setForwardOnly(true);
		query.exec(QStringLiteral("SELECT uuid, terminal1_element_uuid, terminal1_uuid, "
								  "terminal2_element_uuid, terminal2_uuid FROM conductor"));
		while (query.next()) {
			const int potential = groups.group_of.value(QUuid(query.value(0).toString()), -1);
			if (potential < 0) continue;
			for (int end : {1, 3}) {
				const auto at = potential_at.find({QUuid(query.value(end).toString()),
												   QUuid(query.value(end + 1).toString())});
				if (at != potential_at.end()) at.value() = potential;
			}
		}
	}

	QHash<int, QStringList> types_of;
	for (auto it = sources.constBegin() ; it != sources.constEnd() ; ++it) {
		if (it.value().first.isNull() || it.value().second.isEmpty()) continue;
		const int potential = potential_at.value({it.key().first, it.value().first}, -1);
		if (potential < 0 || groups.unknown.contains(potential)) continue;
		QStringList &types = types_of[potential];
		if (!types.contains(it.value().second)) types << it.value().second;
	}
	for (auto it = types_of.begin() ; it != types_of.end() ; ++it)
		if (it.value().size() > 1) {
			std::sort(it.value().begin(), it.value().end());
			derived.conflicts.insert(it.key(), it.value());
		}
	for (auto it = groups.group_of.constBegin() ; it != groups.group_of.constEnd() ; ++it) {
		const auto types = types_of.constFind(it.value());
		if (types != types_of.constEnd() && types.value().size() == 1)
			derived.type_of.insert(it.key(), types.value().first());
	}
	return derived;
}

/**
	@brief projectDataBase::derivedPotentialTypes
	derivedPotentialTypesOf() on this project's tables, with what the
	project still holds back written first. Whatever the mode: the caller
	decides whether the types apply.
*/
projectDataBase::DerivedPotentialTypes projectDataBase::derivedPotentialTypes()
{
	flushLinks();
	flushElementTexts();
	return derivedPotentialTypesOf(m_data_base, potentialGroups());
}

/**
	@brief projectDataBase::potentialTypeMismatches
	The potentials that reach more than one potential type, read from
	wire_potential_view after refreshPotentialMembers(). A potential whose
	extent is unknown (a terminal block that isolates its terminals) is left
	out: that is not a mismatch.
	@return one entry per mismatching potential, in potential order
*/
QList<projectDataBase::PotentialMismatch> projectDataBase::potentialTypeMismatchesOf(QSqlDatabase db, bool *ok)
{
	QList<PotentialMismatch> mismatches;
	QHash<int, QStringList> conflicts;
	const bool refreshed = refreshPotentialMembersOf(db, &conflicts);
	if (ok) *ok = refreshed;
	if (!refreshed)
		return mismatches;

	QSqlQuery read(db);
	read.exec(QStringLiteral(
		"SELECT v.potential_id, v.potential_type, v.wire_uuid FROM temp.wire_potential_view v "
		"WHERE v.is_unknown = 0 AND v.potential_type IS NOT NULL "
		"AND v.potential_id IN (SELECT potential_id FROM temp.wire_potential_view "
		"WHERE is_unknown = 0 AND potential_type IS NOT NULL "
		"GROUP BY potential_id HAVING COUNT(DISTINCT potential_type) > 1) "
		"ORDER BY v.potential_id, v.potential_type, v.wire_uuid"));
	while (read.next()) {
		const int potential = read.value(0).toInt();
		if (mismatches.isEmpty() || mismatches.last().potential != potential) {
			PotentialMismatch mismatch;
			mismatch.potential = potential;
			mismatches << mismatch;
		}
		const QString type = read.value(1).toString();
		if (!mismatches.last().types.contains(type))
			mismatches.last().types << type;
		mismatches.last().wires << QUuid(read.value(2).toString());
	}

		//Sources of different types on one potential: none of them is
		//drawn, so the potential is reported with all of its wires
	if (!conflicts.isEmpty()) {
		QHash<int, QList<QUuid>> wires_of;
		QSqlQuery members(db);
		members.exec(QStringLiteral("SELECT potential_id, wire_uuid FROM temp.potential_member "
									"ORDER BY potential_id, wire_uuid"));
		while (members.next())
			if (conflicts.contains(members.value(0).toInt()))
				wires_of[members.value(0).toInt()] << QUuid(members.value(1).toString());
		for (auto it = conflicts.constBegin() ; it != conflicts.constEnd() ; ++it) {
			auto found = std::find_if(mismatches.begin(), mismatches.end(),
									  [&it](const PotentialMismatch &m) {return m.potential == it.key();});
			if (found == mismatches.end()) {
				PotentialMismatch mismatch;
				mismatch.potential = it.key();
				found = mismatches.insert(mismatches.end(), mismatch);
			}
			for (const QString &type : it.value())
				if (!found->types.contains(type)) found->types << type;
			std::sort(found->types.begin(), found->types.end());
			found->wires = wires_of.value(it.key());
		}
		std::sort(mismatches.begin(), mismatches.end(),
				  [](const PotentialMismatch &a, const PotentialMismatch &b) {return a.potential < b.potential;});
	}

		//A potential whose types are all joined on purpose, pair by pair
		//(0V and PE at a control supply), is meant: not a mismatch
	const QList<PotentialBond> bonds = potentialBondsOf(db);
	if (!bonds.isEmpty()) {
		const auto meant = [&bonds](const QStringList &types) {
			for (int i = 0 ; i < types.size() ; ++i)
				for (int j = i + 1 ; j < types.size() ; ++j) {
					bool joined = false;
					for (const PotentialBond &bond : bonds)
						if (bond.joins(types.at(i), types.at(j))) joined = true;
					if (!joined) return false;
				}
			return true;
		};
		for (int i = mismatches.size() - 1 ; i >= 0 ; --i)
			if (meant(mismatches.at(i).types))
				mismatches.removeAt(i);
	}

		//What was found, as rows a query reads: one per typed wire of each
		//mismatching potential. TEMP, like the table and view it is made from.
	QSqlQuery write(db);
	write.exec(QStringLiteral("CREATE TEMP TABLE IF NOT EXISTS potential_mismatch ("
							  "potential_id INTEGER NOT NULL, types TEXT NOT NULL, "
							  "wire_uuid VARCHAR(50) NOT NULL, potential_type TEXT NOT NULL)"));
	write.exec(QStringLiteral("DELETE FROM temp.potential_mismatch"));
	if (!mismatches.isEmpty()) {
		const bool own_transaction = db.transaction();
		QHash<QUuid, QString> type_of;
		QSqlQuery types(db);
		types.exec(QStringLiteral("SELECT wire_uuid, potential_type FROM temp.wire_potential_view "
								  "WHERE potential_type IS NOT NULL"));
		while (types.next())
			type_of.insert(QUuid(types.value(0).toString()), types.value(1).toString());
		write.prepare(QStringLiteral("INSERT INTO temp.potential_mismatch "
									 "(potential_id, types, wire_uuid, potential_type) "
									 "VALUES (:potential, :types, :wire, :type)"));
		for (const PotentialMismatch &mismatch : std::as_const(mismatches))
			for (const QUuid &wire : mismatch.wires) {
				write.bindValue(QStringLiteral(":potential"), mismatch.potential);
				write.bindValue(QStringLiteral(":types"), mismatch.types.join(QLatin1Char('+')));
				write.bindValue(QStringLiteral(":wire"), wire.toString());
				write.bindValue(QStringLiteral(":type"), type_of.value(wire));
				if (!write.exec()) {
					qDebug() << "projectDataBase::potentialTypeMismatchesOf" << write.lastError();
					if (ok) *ok = false;
				}
			}
		if (own_transaction)
			db.commit();
	}
	return mismatches;
}

/**
	@return the pairs of potential types the project says are joined on
	purpose, read from the project_setting rows of @p db alone
*/
QList<PotentialBond> projectDataBase::potentialBondsOf(const QSqlDatabase &db)
{
	QHash<int, PotentialBond> rows;
	QSqlQuery query(db);
	query.exec(QStringLiteral("SELECT ord, name, value FROM project_setting "
							  "WHERE section = 'potentialtypes/bond' AND name IN ('a', 'b')"));
	while (query.next()) {
		PotentialBond &bond = rows[query.value(0).toInt()];
		(query.value(1).toString() == QLatin1String("a") ? bond.a : bond.b) = query.value(2).toString();
	}
	QList<int> order = rows.keys();
	std::sort(order.begin(), order.end());
	QList<PotentialBond> bonds;
	for (int ord : std::as_const(order))
		if (!rows.value(ord).a.isEmpty() && !rows.value(ord).b.isEmpty())
			bonds << rows.value(ord);
	return bonds;
}

QList<projectDataBase::PotentialMismatch> projectDataBase::potentialTypeMismatches()
{
	flushLinks();
	flushElementTexts();
	flushConductorProperties();
	return potentialTypeMismatchesOf(m_data_base);
}

QList<OpenWireEnds::Finding> projectDataBase::openWireEnds()
{
	flushLinks();
	flushElementTexts();
	flushElementPositions();
	flushConductorProperties();
	return OpenWireEnds::check(m_data_base);
}

QList<TerminalBranches::Finding> projectDataBase::terminalBranches()
{
	flushLinks();
	flushElementTexts();
	flushElementPositions();
	flushCollections();
		//The medium of a wire is one of its properties
	flushConductorProperties();
	return TerminalBranches::check(m_data_base);
}

/**
	@brief projectDataBase::linkedSymbols
	@return the symbols @p element is linked to, read from the link table
	as it is (see elementTypesOnFolios())
*/
QList<QUuid> projectDataBase::linkedSymbols(const QUuid &element) const
{
	QList<QUuid> linked;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT linked_uuid FROM link WHERE element_uuid = :uuid ORDER BY ord, rowid"));
	query.bindValue(QStringLiteral(":uuid"), element.toString());
	if (query.exec()) {
		while (query.next())
			linked.append(QUuid(query.value(0).toString()));
	}
	return linked;
}

/**
	@brief projectDataBase::sequenceValue
	@return @p sequence as the element table's sequence column holds it:
	each part the file would save (sequentialNumbers::toXml()), by its tag,
	as JSON; null when the file would save none. sequenceFromValue() reads
	it back as reading the file would (sequentialNumbers::fromXml()).
*/
QVariant projectDataBase::sequenceValue(const autonum::sequentialNumbers &sequence)
{
	QDomDocument document;
	const QDomElement xml = sequence.toXml(document);
	if (!xml.hasChildNodes()) {
		return QVariant();
	}
	QJsonObject parts;
	for (QDomElement part = xml.firstChildElement() ; !part.isNull() ;
		 part = part.nextSiblingElement())
		parts.insert(part.tagName(), part.text());
	return QString::fromUtf8(QJsonDocument(parts).toJson(QJsonDocument::Compact));
}

/**
	@brief projectDataBase::sequenceFromValue
	@return the sequential numbers held by @p value (sequenceValue())
*/
autonum::sequentialNumbers projectDataBase::sequenceFromValue(const QVariant &value)
{
	autonum::sequentialNumbers sequence;
	if (value.isNull()) {
		return sequence;
	}
	const QJsonObject parts = QJsonDocument::fromJson(value.toString().toUtf8()).object();
	QDomDocument document;
	QDomElement xml = document.createElement(QStringLiteral("sequentialNumbers"));
	for (auto it = parts.constBegin() ; it != parts.constEnd() ; ++it) {
		QDomElement part = document.createElement(it.key());
		part.appendChild(document.createTextNode(it.value().toString()));
		xml.appendChild(part);
	}
	sequence.fromXml(xml);
	return sequence;
}

/**
	@brief projectDataBase::canEditUnbuilt
	@return true if the information of the symbol @p element can be changed
	through the store alone, its folio not built (lazy folios): it is
	placed once, on a folio not built, and nothing else shows its
	information -- no symbol built (alone or with its folio) holds it, no
	partner is linked to it, and it has no label formula, which could read
	what changes
*/
bool projectDataBase::canEditUnbuilt(const QUuid &element) const
{
	if (!hasElementInformation(element) || placedElementCount(element) != 0
			|| !linkedSymbols(element).isEmpty()
			|| !m_element_information.value(element).value(QStringLiteral("formula")).toString().isEmpty()) {
		return false;
	}
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT COUNT(*) FROM element WHERE uuid = :uuid"));
	query.bindValue(QStringLiteral(":uuid"), element.toString());
	return query.exec() && query.next() && query.value(0).toInt() == 1;
}

/**
	@brief projectDataBase::editUnbuiltElementInformation
	Change the information of the symbol @p element, on a folio not built
	(canEditUnbuilt()), to @p information, as Element::setElementInformations()
	would: the store and the symbol's element info row. Building the symbol
	takes it (takeUnbuiltEdit()); saving builds its folio first
	(foliosWithUnbuiltEdits()).
*/
void projectDataBase::editUnbuiltElementInformation(const QUuid &element, DiagramContext information)
{
	if (information.contains(QStringLiteral("formula_id"))
			&& information.value(QStringLiteral("formula")).toString().isEmpty()) {
		information.remove(QStringLiteral("formula_id"));
	}
	QUuid folio;
	{
		QSqlQuery query(m_data_base);
		query.prepare(QStringLiteral("SELECT diagram_uuid FROM element WHERE uuid = :uuid"));
		query.bindValue(QStringLiteral(":uuid"), element.toString());
		if (query.exec() && query.next()) folio = QUuid(query.value(0).toString());
	}
		//Whether the file has a block of information for it: a symbol
		//saves one when it has any (Element::toXml())
	const bool had_information = m_unbuilt_edits.contains(element)
			? m_unbuilt_edits.value(element).had_information
			: !m_element_information.value(element).keys().isEmpty();
	m_unbuilt_edits.insert(element, {information, folio, had_information});
	if (!storeElementInformation(element, information)) {
		return;
	}
	m_content_changed = true;
	if (!m_update_blocked) {
		bindElementInfoValues(m_update_element_query, element.toString(), information,
							  information.value(QStringLiteral("label")).toString());
		if (!m_update_element_query.exec()) {
			qDebug() << "projectDataBase::editUnbuiltElementInformation update error : " << m_update_element_query.lastError();
		}
	}
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::takeUnbuiltEdit
	@return the information @p element was given while its folio was not
	built (editUnbuiltElementInformation()), forgotten here: the symbol
	being built takes it. Nothing if it was given none.
*/
std::optional<DiagramContext> projectDataBase::takeUnbuiltEdit(const QUuid &element)
{
	const auto edit = m_unbuilt_edits.constFind(element);
	if (edit == m_unbuilt_edits.constEnd()) {
		return std::nullopt;
	}
	const DiagramContext information = edit->information;
	m_unbuilt_edits.erase(edit);
	return information;
}

/**
	@brief projectDataBase::foliosWithUnbuiltEdits
	@return the folios holding a symbol whose information was changed while
	they were not built (editUnbuiltElementInformation())
*/
QSet<QUuid> projectDataBase::foliosWithUnbuiltEdits() const
{
	QSet<QUuid> folios;
	for (const auto &edit : m_unbuilt_edits) folios.insert(edit.folio);
	for (const auto &edit : m_unbuilt_wire_edits) folios.insert(edit.folio);
	return folios;
}

/**
	@brief projectDataBase::unbuiltWire
	@return true if the wire @p wire is on a folio not built (lazy folios):
	it has a row and its properties are stored, and no wire built holds its
	uuid. @p folio is set to its folio.
*/
bool projectDataBase::unbuiltWire(const QUuid &wire, QUuid *folio) const
{
	if (placedConductorCount(wire) != 0 || !hasConductorProperties(wire)) {
		return false;
	}
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT diagram_uuid FROM conductor WHERE uuid = :uuid"));
	query.bindValue(QStringLiteral(":uuid"), wire.toString());
	if (!query.exec() || !query.next()) {
		return false;
	}
	if (folio) *folio = QUuid(query.value(0).toString());
	return !query.next();
}

/**
	@brief projectDataBase::editUnbuiltConductorProperties
	Give the wire @p wire, on a folio not built (unbuiltWire()), the
	properties @p properties as Conductor::setProperties() would: the store,
	its rows and its conductor row's text. Building it takes them
	(takeUnbuiltWireEdit()); a .qetz saves them in its database (QETProject::
	toXml()), anything else builds its folio to save.
*/
void projectDataBase::editUnbuiltConductorProperties(const QUuid &wire, const ConductorProperties &properties)
{
	QUuid folio;
	if (!unbuiltWire(wire, &folio)) {
		return;
	}
	m_unbuilt_wire_edits.insert(wire, {properties, folio});
	if (!storeConductorProperties(wire, properties)) {
		return;
	}
	m_content_changed = true;
	if (!m_update_blocked) {
		m_update_conductor_query.bindValue(QStringLiteral(":uuid"), wire.toString());
		m_update_conductor_query.bindValue(QStringLiteral(":text"), properties.text);
		if (!m_update_conductor_query.exec()) {
			qDebug() << "projectDataBase::editUnbuiltConductorProperties update error : " << m_update_conductor_query.lastError();
		}
	}
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::takeUnbuiltWireEdit
	@return the properties @p wire was given while its folio was not built,
	forgotten here: the wire being built takes them
*/
std::optional<ConductorProperties> projectDataBase::takeUnbuiltWireEdit(const QUuid &wire)
{
	const auto edit = m_unbuilt_wire_edits.constFind(wire);
	if (edit == m_unbuilt_wire_edits.constEnd()) {
		return std::nullopt;
	}
	const ConductorProperties properties = edit->properties;
	m_unbuilt_wire_edits.erase(edit);
	return properties;
}

/**
	@brief projectDataBase::unbuiltWireEditsOnFolio
	@return the properties given to the wires of the folio @p folio while it
	was not built, by wire
*/
QHash<QUuid, ConductorProperties> projectDataBase::unbuiltWireEditsOnFolio(const QUuid &folio) const
{
	QHash<QUuid, ConductorProperties> edits;
	for (auto it = m_unbuilt_wire_edits.cbegin() ; it != m_unbuilt_wire_edits.cend() ; ++it)
		if (it->folio == folio) edits.insert(it.key(), it->properties);
	return edits;
}

/**
	@brief projectDataBase::setPlacedConductorProperties
	Give the wire @p wire its properties @p properties: through the wire when
	it is built, through the store when it is not (unbuiltWire()). What
	undoing and redoing a change of wires not built does, the wires having
	perhaps been built since.
	@return false if neither can
*/
bool projectDataBase::setPlacedConductorProperties(const QUuid &wire, const ConductorProperties &properties)
{
	const QList<QPointer<Conductor>> placed = m_placed_conductors.values(wire);
	if (placed.size() == 1 && placed.first()) {
		placed.first()->setProperties(properties);
		return true;
	}
	if (placed.isEmpty() && unbuiltWire(wire)) {
		editUnbuiltConductorProperties(wire, properties);
		return true;
	}
	return false;
}

/**
	@brief projectDataBase::unbuiltEditsOnFolio
	@return the information changed through the store of the symbols on the
	folio @p folio, not built (editUnbuiltElementInformation()), by symbol.
	@p need_build is set when a .qetz cannot save one in place of the rows it
	was read with: the file has no block of information for the symbol, or
	the change empties it (a symbol with none saves no block)
*/
QHash<QUuid, DiagramContext> projectDataBase::unbuiltEditsOnFolio(const QUuid &folio, bool *need_build) const
{
	QHash<QUuid, DiagramContext> edits;
	if (need_build) *need_build = false;
	for (auto it = m_unbuilt_edits.cbegin() ; it != m_unbuilt_edits.cend() ; ++it) {
		if (it->folio != folio) continue;
		edits.insert(it.key(), it->information);
		if (need_build && (!it->had_information || it->information.keys().isEmpty()))
			*need_build = true;
	}
	return edits;
}

/**
	@brief projectDataBase::setPlacedElementInformation
	Give the symbol @p element its information @p information: through the
	symbol when it is built, through the store when it is not
	(canEditUnbuilt()). What undoing and redoing a change of a symbol not
	built does, the symbol having perhaps been built since.
	@return false if neither can
*/
bool projectDataBase::setPlacedElementInformation(const QUuid &element, const DiagramContext &information)
{
	const QList<QPointer<Element>> placed = m_placed_elements.values(element);
	if (placed.size() == 1 && placed.first()) {
		placed.first()->setElementInformations(information);
		elementInfoChanged(placed.first().data());
		return true;
	}
	if (placed.isEmpty() && m_unbuilt_edits.contains(element)) {
		editUnbuiltElementInformation(element, information);
		return true;
	}
	if (placed.isEmpty() && canEditUnbuilt(element)) {
		editUnbuiltElementInformation(element, information);
		return true;
	}
	return false;
}

/**
	@brief projectDataBase::folioUuidsOfElements
	@return the uuids of the folios the symbols @p elements are on, read
	from the element table as it is, without bringing it up to date: for a
	symbol on a folio not built yet (lazy folios) its row came from the
	document and nothing can have changed it.
*/
QSet<QUuid> projectDataBase::folioUuidsOfElements(const QSet<QUuid> &elements) const
{
	QSet<QUuid> folios;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT diagram_uuid FROM element WHERE uuid = :uuid"));
	for (const QUuid &uuid : elements) {
		query.bindValue(QStringLiteral(":uuid"), uuid.toString());
		if (query.exec() && query.next()) {
			folios.insert(QUuid(query.value(0).toString()));
		}
	}
	return folios;
}

/**
	@brief projectDataBase::folioUuidsOfItems
	@return the uuids of the folios the items @p items are on, whatever they
	are: symbols (see folioUuidsOfElements()), wires or drawn items.
*/
QSet<QUuid> projectDataBase::folioUuidsOfItems(const QSet<QUuid> &items) const
{
	QSet<QUuid> folios = folioUuidsOfElements(items);
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT diagram_uuid FROM conductor WHERE uuid = :uuid"));
	for (const QUuid &uuid : items) {
		const auto drawn = m_drawn_items.constFind(uuid);
		if (drawn != m_drawn_items.constEnd()) {
			folios.insert(drawn->folio);
			continue;
		}
		query.bindValue(QStringLiteral(":uuid"), uuid.toString());
		if (query.exec() && query.next()) {
			folios.insert(QUuid(query.value(0).toString()));
		}
	}
	return folios;
}

/**
	@brief projectDataBase::setUpdateBlocked
	@param blocked : whether updateDB() should skip the full rebuild
*/
void projectDataBase::setUpdateBlocked(bool blocked)
{
	m_update_blocked = blocked;
}

/**
	@brief projectDataBase::setBuildingFolio
	@see the declaration. The stores still take what building writes.
*/
void projectDataBase::setBuildingFolio(bool building)
{
		//A folio built while another is (a caller of diagrams() reached
		//from building it) nests: only the outermost restores.
	if (building) {
		if (m_building_folios++ == 0) {
			m_changed_before_folio = m_content_changed;
			m_rebuild_all_before_folio = m_rebuild_all;
			m_changed_folios_before_folio = m_changed_folios;
			m_blocked_before_folio = m_update_blocked;
			m_update_blocked = true;
		}
	} else if (m_building_folios > 0 && --m_building_folios == 0) {
		m_update_blocked = m_blocked_before_folio;
		m_content_changed = m_changed_before_folio;
		m_rebuild_all = m_rebuild_all_before_folio;
		m_changed_folios = m_changed_folios_before_folio;
	}
}

/**
	@brief projectDataBase::project
	@return the project of this  database
*/
QETProject *projectDataBase::project() const
{
	return m_project;
}

/**
	@brief projectDataBase::isReadOnlySelect
	Every query that reaches newQuery() goes through this check first --
	including one loaded from a saved nomenclature/summary table's <query>
	element (ProjectDBModel::fromXml()), which makes this a defense against
	a crafted project file, not just a careless custom-SQL edit
	(qelectrotech-source-mirror#886 asked for read-only enforcement on the
	custom SQL reports feature; this covers every path into newQuery(), not
	just that one dialog).

	Deliberately simple rather than a real SQL parser: reject more than one
	statement (blocks stacking a write after a leading SELECT with `;`), and
	require the query to start with SELECT or WITH. A determined attacker
	with arbitrary SQL access to a local SQLite connection can still find
	tricks a simple prefix check won't catch; this is meant to stop the
	ordinary mistake and the obvious payload, not to be a security boundary
	against a hostile file assumed to already run in some other trust
	context.
	@param query the raw SQL text to check
	@param error set to a human-readable reason when this returns false
	@return true if @p query looks like a single read-only SELECT/WITH
*/
bool projectDataBase::isReadOnlySelect(const QString &query, QString *error)
{
	if (error) {
		error->clear();
	}

	QString trimmed = query.trimmed();
	if (trimmed.endsWith(QLatin1Char(';'))) {
		trimmed.chop(1);
		trimmed = trimmed.trimmed();
	}

	if (trimmed.isEmpty()) {
		if (error) {
			*error = projectDataBase::tr("The query is empty.");
		}
		return false;
	}

	if (trimmed.contains(QLatin1Char(';'))) {
		if (error) {
			*error = projectDataBase::tr("Only a single SELECT query is allowed "
								  "(the ';' character may only appear at "
								  "the very end).");
		}
		return false;
	}

		//One pattern, compiled once: a QRegularExpression made here would
		//have PCRE2 compile and JIT it again for every query that reaches
		//newQuery()
	static const QRegularExpression space(QStringLiteral("\\s"));
	const int first_space = trimmed.indexOf(space);
	const QString first_word = (first_space == -1 ? trimmed : trimmed.left(first_space)).toUpper();
	if (first_word != QLatin1String("SELECT") && first_word != QLatin1String("WITH")) {
		if (error) {
			*error = projectDataBase::tr("Only read-only queries (SELECT or "
								  "WITH ... SELECT) are allowed.");
		}
		return false;
	}

	return true;
}

/**
	@brief projectDataBase::newQuery
	@param query the SQL text to run -- must be a single read-only
	SELECT/WITH statement, see isReadOnlySelect()
	@param error set to a human-readable reason when the query was rejected
	or failed
	@return the executed query, on the internal database of this class, or
	an empty, harmless QSqlQuery if the query was rejected or failed
*/
QSqlQuery projectDataBase::newQuery(const QString &query, QString *error) {
	QString reason;

		//Drawing-item rows are rewritten lazily, see drawingItemTouched().
		//Every read from outside comes through here, so this is the one
		//place the queue has to be emptied for a reader to see current rows.
		//The same goes for link rows, elements' folio cells and wires'
		//properties, see queueLinks(), elementMoved() and
		//storeConductorProperties().
		//The drawing tables hold what only built items know (a text's
		//laid-out size, a picture's pixels): with folios not built yet
		//(lazy folios) a read of them builds those first, and so does a
		//read of the view made of them. Every other table was filled from
		//the document. The one value that does not count is 'shape' in
		//quotes: the structure boxes' subquery (structurePlacesSql()) reads
		//drawing_item rows of section 'shape', filled from the document.
		//A quoted 'image' or 'independent_text' still needs the folios.
	static const QRegularExpression drawing_tables(
			QStringLiteral("\\b(independent_text|image|drawing_item_view)\\b|(?<!')\\bshape\\b(?!')"),
			QRegularExpression::CaseInsensitiveOption);
	if (m_project && m_project->unloadedFolioCount() && drawing_tables.match(query).hasMatch()) {
		m_project->loadFolios();
	}
		//Checking each update against a full rebuild (refresh()): each
		//read brings the tables up to date first, so that a script reading
		//after each edit has each edit checked
	if (qEnvironmentVariableIntValue("QET_CHECK_DB_REBUILD") == 1) {
		refresh();
	}
	flushDrawingItems();
	flushLinks();
	flushElementPositions();
	flushElementTexts();
	flushCollections();
	flushFolioValues();
	flushCables();
	flushBridges();
	flushCircuits();
	flushConductorProperties();
		//The potential check's TEMP table and views are made when asked for
		//(POTENTIAL-TYPES-PLAN.md): a query that names one brings them up
		//to date first, as for the tables above
	static const QRegularExpression potential_objects(
			QStringLiteral("\\b(wire_potential_view|potential_view|potential_member|potential_mismatch)\\b"),
			QRegularExpression::CaseInsensitiveOption);
	if (potential_objects.match(query).hasMatch()) {
		potentialTypeMismatchesOf(m_data_base);
	}

	// First gate: which kind of statement is acceptable here at all. A
	// textual check is the right tool for that and the wrong tool for
	// anything else -- see isReadOnlySelect()'s own comment. It is what
	// keeps ATTACH, BEGIN and PRAGMA out, none of which SQLite itself
	// considers writes.
	if (!isReadOnlySelect(query, &reason)) {
		qWarning().noquote() << "projectDataBase::newQuery: rejected query:" << reason << "--" << query;
		if (error) {
			*error = reason;
		}
		return QSqlQuery(m_data_base);
	}

	// Second gate, and the one that actually enforces read-only: SQLite
	// runs the statement with query_only set and refuses a write itself,
	// instead of the text being read for clues. The first gate cannot see
	// through a CTE prefix -- "WITH x AS (SELECT 1) DELETE FROM element"
	// starts with WITH, contains no semicolon, and deletes every row. That
	// matters beyond the custom-query box, because this path is reachable
	// from a file: a <graphics_table>'s saved <query> is read straight out
	// of the .qet by ProjectDBModel::fromXml() and executed by fillValue(),
	// so opening or exporting a project someone else produced would have
	// been enough.
	QSqlQuery result = QETSql::execReadOnly(m_data_base, query, &reason);
	if (!reason.isEmpty()) {
		qWarning().noquote() << "projectDataBase::newQuery: rejected query:" << reason << "--" << query;
		if (error) {
			*error = reason;
		}
	}
	return result;
}

/**
	@brief projectDataBase::excludedConductorCount
	@return how many conductors of the project are absent from the conductor
	table because an endpoint has no parent element to key on.

	Counted from the live scene rather than from the database, precisely
	because the database is where these conductors are *not*.

	This used to count conductors whose terminals had no uuid, which was most
	of them on most projects. Terminal::stableUuid() now derives an identity
	from the terminal's geometry when the definition provides no uuid, so that
	is no longer a reason to exclude anything, and this counts only the case
	that remains genuinely unkeyable.

	This is what lets a caller tell the user "N wires are missing and here
	is why", instead of silently presenting a short list as if it were
	complete.
*/
int projectDataBase::excludedConductorCount() const
{
	if (!m_project) {
		return 0;
	}

		//A folio not built (lazy folios) has none: reading a wire
		//drops it unless both its ends are found (Conductor::fromXml())
	int count = 0;
	for (auto *diagram : m_project->builtFolios())
	{
		const auto conductor_list = diagram->conductors();
		for (auto *conductor : conductor_list)
		{
				//Must match addConductor()'s guard exactly, or this reports
				//wires as missing that the list is in fact showing.
			if (!conductor->terminal1->parentElement()
				|| !conductor->terminal2->parentElement()) {
				++count;
			}
		}
	}
	return count;
}

/**
	@brief projectDataBase::addElement
	@param element
*/
void projectDataBase::addElement(Element *element)
{
	if (!element || !element->diagram()) {
		folioChanged(QUuid());
		qDebug() << "projectDataBase::addElement: null element or diagram";
		return;
	}

	elementFoliosChanged(element);
	noteEditedItem(element);
	placeElement(element);
	watch(element, &Element::linkedElementChanged, [this, element]() { queueLinks(element); });
	watch(element, &QGraphicsObject::xChanged, [this, element]() { elementMoved(element); });
	watch(element, &QGraphicsObject::yChanged, [this, element]() { elementMoved(element); });
	writeElementRows(element);
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::removeElement
	@param element
*/
void projectDataBase::removeElement(Element *element)
{
	const QUuid uuid = element->uuid();
		//A symbol built alone as a partner (Diagram::buildSymbols()) was
		//never placed: its rows are those of the symbol its folio builds
	if (!m_placed_elements.contains(uuid, element)) {
		return;
	}
	folioChanged(rowFolio(QStringLiteral("element"), uuid));
	for (Element *linked : element->linkedElements())
		folioChanged(linked->diagram());
	Element *other = otherHolder(uuid, element);
	removeElementRows(uuid, !other);
	unplaceElement(element, uuid);
		//Another symbol still holds the uuid (F100): the rows are its own.
	if (other) {
		folioChanged(other->diagram());
		writeElementRows(other);
		queueLinks(other);
		queueLinksNaming(uuid);
	}
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::elementInfoChanged
	@param element
*/
void projectDataBase::elementInfoChanged(Element *element)
{
	noteEditedItem(element);
	elementFoliosChanged(element);
	auto hash = elementInfoToString(element);
	for (auto str : QETInformation::elementInfoKeys()) {
		m_update_element_query.bindValue(":" + str, hash.value(str));
	}
	m_update_element_query.bindValue(":uuid", element->uuid().toString());
	if (!m_update_element_query.exec()) {
		qDebug() << "projectDataBase::elementInfoChanged update error : " << m_update_element_query.lastError();
	} else {
		emit dataBaseUpdated();
	}
}

void projectDataBase::elementInfoChanged(QList<Element *> elements)
{
	this->blockSignals(true);
		//Block signal for not emit dataBaseUpdated at
		//each call of the method elementInfoChanged(Element *element)

	const bool own_transaction = m_data_base.transaction();
	for (auto elmt : elements) {
		elementInfoChanged(elmt);
	}
	if (own_transaction) {
		m_data_base.commit();
	}

	this->blockSignals(false);
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::spareTerminalsChanged
	The spare terminals of a terminal strip (on no folio) were added, removed
	or changed : fill the spare_terminal table again.
*/
void projectDataBase::spareTerminalsChanged()
{
	populateSpareTerminalTable();
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::populateSpareTerminalTable
	Fill the spare_terminal table with the spare terminals of the terminal
	strips of the project, lines of the nomenclature like the terminals
	drawn on the folios (see createElementNomenclatureView()).
*/
void projectDataBase::populateSpareTerminalTable()
{
	QSqlQuery query_(m_data_base);
	query_.exec(QStringLiteral("DELETE FROM spare_terminal"));
	if (!m_project) {
		return;
	}

	const auto keys_ = QETInformation::elementInfoKeys();
	QString insert_(QStringLiteral("INSERT INTO spare_terminal (uuid, diagram_position, title, folio, position"));
	QString values_(QStringLiteral(" VALUES (:uuid, :diagram_position, :title, :folio, :position"));
	for (const auto &key_ : keys_) {
		insert_ += QStringLiteral(", ") + key_;
		values_ += QStringLiteral(", :") + key_;
	}
	query_.prepare(insert_ + QStringLiteral(")") + values_ + QStringLiteral(")"));

		//After the folios, strip by strip
	int strip_index_ = 0;
	for (const auto &strip_ : m_project->terminalStrip())
	{
		++strip_index_;
		const auto physical_ = strip_->physicalTerminal();
		for (int pos_ = 0 ; pos_ < physical_.size() ; ++pos_)
		{
			for (const auto &real_t : physical_.at(pos_)->realTerminals())
			{
				if (!real_t || !real_t->isSpare()) {
					continue;
				}
				const auto informations_ = real_t->spareData().m_informations;
				query_.bindValue(QStringLiteral(":uuid"), real_t->elementUuid().toString());
				query_.bindValue(QStringLiteral(":diagram_position"), 1000000 + strip_index_);
				query_.bindValue(QStringLiteral(":title"), QVariant());
				query_.bindValue(QStringLiteral(":folio"), QVariant());
				query_.bindValue(QStringLiteral(":position"), pos_);
				for (const auto &key_ : keys_) {
					query_.bindValue(QStringLiteral(":") + key_, informations_.value(key_).toString());
				}
				if (!query_.exec()) {
					qDebug() << "projectDataBase::populateSpareTerminalTable insert error : " << query_.lastError();
				}
			}
		}
	}
}

void projectDataBase::addDiagram(Diagram *diagram)
{
	folioChanged(diagram);
	m_folio_places_changed = true;
	placeFolio(diagram);
	m_insert_diagram_query.bindValue(":uuid", diagram->uuid().toString());
	m_insert_diagram_query.bindValue(":pos", m_project->folioIndex(diagram)+1);
	if(!m_insert_diagram_query.exec()) {
		qDebug() << "projectDataBase::addDiagram insert error : " << m_insert_diagram_query.lastError();
	}

	bindDiagramInfoValues(m_insert_diagram_info_query, diagram);

	if (!m_insert_diagram_info_query.exec()) {
		qDebug() << "projectDataBase::addDiagram insert info error : " << m_insert_diagram_info_query.lastError();
	}
	restoreRemovedFolioRows(diagram);

		//A folio put back by undoing its removal comes with its items already
		//on it, and their rows went with it: queue them again.
	const QList<QGraphicsItem *> items = diagram->items();
	for (QGraphicsItem *item : items) {
		addDrawingItem(item);
	}
		//So do its symbols, their wires and the links to and from them
		//(F107).
	const QList<Element *> elements = diagram->elements();
	const bool own_transaction = !elements.isEmpty() && m_data_base.transaction();
		//One signal for the folio, not one per symbol and wire: each makes
		//every folio table query the database again.
	const bool blocked = blockSignals(true);
	for (Element *element : elements) {
		addElement(element);
		queueLinks(element);
		for (Element *linked : element->linkedElements())
			queueLinks(linked);
	}
	for (Conductor *conductor : diagram->conductors())
		addConductor(conductor);
	blockSignals(blocked);
	if (own_transaction)
		m_data_base.commit();

		//The folios after the new one moved down, and a folio number made
		//from %id or %total changed on every folio.
	updateFolioPositions();
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::keepRemovedFolioRows
	Before the rows of the folio of uuid @p folio are deleted with it: keep
	a copy of its element, element_info, terminal, conductor and link rows,
	and of the link rows of other symbols to its own, for
	restoreRemovedFolioRows() if the removal is undone. A folio not built
	(lazy folios) has no symbols to write them again from, and a symbol on
	a folio not built none to write its link to the folio's.
*/
void projectDataBase::keepRemovedFolioRows(const QString &folio)
{
	QSqlQuery query(m_data_base);
	for (const char *table : {"element", "element_info", "terminal", "conductor", "link"})
		query.exec(QStringLiteral("CREATE TEMP TABLE IF NOT EXISTS removed_%1 AS SELECT * FROM %1 WHERE 0")
				   .arg(QLatin1String(table)));
	const QString of_folio = QStringLiteral("(SELECT uuid FROM element WHERE diagram_uuid = :folio)");
	for (const QString &sql : {
		 QStringLiteral("INSERT OR IGNORE INTO removed_link SELECT * FROM link WHERE element_uuid IN %1 "
						"OR linked_uuid IN %1 ORDER BY rowid").arg(of_folio),
		 QStringLiteral("INSERT OR IGNORE INTO removed_element_info SELECT * FROM element_info "
						"WHERE element_uuid IN %1 ORDER BY rowid").arg(of_folio),
		 QStringLiteral("INSERT OR IGNORE INTO removed_terminal SELECT * FROM terminal "
						"WHERE element_uuid IN %1 ORDER BY rowid").arg(of_folio),
		 QStringLiteral("INSERT OR IGNORE INTO removed_conductor SELECT * FROM conductor "
						"WHERE diagram_uuid = :folio ORDER BY rowid"),
		 QStringLiteral("INSERT OR IGNORE INTO removed_element SELECT * FROM element "
						"WHERE diagram_uuid = :folio ORDER BY rowid")}) {
		query.prepare(sql);
		query.bindValue(QStringLiteral(":folio"), folio);
		if (!query.exec()) {
			qDebug() << "projectDataBase::keepRemovedFolioRows error : " << query.lastError();
		}
	}
}

/**
	@brief projectDataBase::restoreRemovedFolioRows
	@p folio is put back by undoing its removal: put back the rows kept by
	keepRemovedFolioRows(), then drop their copies. Built, the folio writes
	its symbols and wires again itself (addDiagram()): only the link rows
	are put back, those of symbols on folios not built among them.
*/
void projectDataBase::restoreRemovedFolioRows(Diagram *folio)
{
	QSqlQuery query(m_data_base);
	if (!query.exec(QStringLiteral("SELECT 1 FROM removed_element LIMIT 1")) || !query.next()) {
		return;
	}
	const QString of_folio = QStringLiteral("(SELECT uuid FROM removed_element WHERE diagram_uuid = :folio)");
	QStringList restore = {QStringLiteral("INSERT OR IGNORE INTO link SELECT * FROM removed_link "
										  "WHERE element_uuid IN %1 OR linked_uuid IN %1 ORDER BY rowid")
						   .arg(of_folio)};
	if (!folio->isLoaded()) {
		restore << QStringLiteral("INSERT OR IGNORE INTO element SELECT * FROM removed_element "
								  "WHERE diagram_uuid = :folio ORDER BY rowid")
				<< QStringLiteral("INSERT OR IGNORE INTO element_info SELECT * FROM removed_element_info "
								  "WHERE element_uuid IN %1 ORDER BY rowid").arg(of_folio)
				<< QStringLiteral("INSERT OR IGNORE INTO terminal SELECT * FROM removed_terminal "
								  "WHERE element_uuid IN %1 ORDER BY rowid").arg(of_folio)
				<< QStringLiteral("INSERT OR IGNORE INTO conductor SELECT * FROM removed_conductor "
								  "WHERE diagram_uuid = :folio ORDER BY rowid");
	}
		//The copies go, the element ones last: the others are found by them
	for (const char *table : {"link", "element_info", "terminal"})
		restore << QStringLiteral("DELETE FROM removed_%1 WHERE element_uuid IN %2")
				   .arg(QLatin1String(table), of_folio);
	restore << QStringLiteral("DELETE FROM removed_link WHERE linked_uuid IN %1").arg(of_folio)
			<< QStringLiteral("DELETE FROM removed_conductor WHERE diagram_uuid = :folio")
			<< QStringLiteral("DELETE FROM removed_element WHERE diagram_uuid = :folio");
	const bool own_transaction = m_data_base.transaction();
	for (const QString &sql : std::as_const(restore)) {
		query.prepare(sql);
		query.bindValue(QStringLiteral(":folio"), folio->uuid().toString());
		if (!query.exec()) {
			qDebug() << "projectDataBase::restoreRemovedFolioRows error : " << query.lastError();
		}
	}
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::elementMoved
	@p element moved: its folio cell is written again by the next
	flushElementPositions().
*/
void projectDataBase::elementMoved(Element *element)
{
	if (element && !m_moved_elements.contains(element)) {
		m_moved_elements << element;
	}
	noteEditedItem(element);
}

/**
	@brief projectDataBase::flushElementPositions
	Write the folio cell of every element queued by elementMoved()
*/
void projectDataBase::flushElementPositions()
{
	if (m_moved_elements.isEmpty()) {
		return;
	}

	const auto moved = m_moved_elements;
	m_moved_elements.clear();
	const bool own_transaction = m_data_base.transaction();
	QSqlQuery update(m_data_base);
	update.prepare(QStringLiteral("UPDATE element SET pos = :pos WHERE uuid = :uuid"));
	for (const QPointer<Element> &element : moved)
	{
		if (!element || !element->diagram()) {
			continue;
		}
		update.bindValue(QStringLiteral(":pos"),
						 element->diagram()->convertPosition(element->scenePos()).toString());
		update.bindValue(QStringLiteral(":uuid"), element->uuid().toString());
		if (!update.exec()) {
			qDebug() << "projectDataBase::flushElementPositions error : " << update.lastError();
		}
	}
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief ownTextRows
	@return the rows of the texts and text groups of the symbol @p element,
	from its own items, as it saves them
*/
static QList<projectDataBase::ProjectSetting> ownTextRows(const Element *element)
{
	QDomDocument document;
	return projectDataBase::elementTextRowsOf(element->ownTextsXml(document));
}

/**
	@brief ownValueRows
	@return the rows of what the symbol @p element saves that no other
	table holds (Element::ownValuesXml()), from its own members
*/
static QList<projectDataBase::ProjectSetting> ownValueRows(const Element *element)
{
	QDomDocument document;
	return projectDataBase::elementValueRowsOf(element->ownValuesXml(document));
}

/**
	@brief projectDataBase::queueElementTexts
	The texts of @p element changed: they are written by the next
	flushElementTexts().
*/
void projectDataBase::queueElementTexts(Element *element)
{
	if (element && !m_text_changed_elements.contains(element)) {
		m_text_changed_elements << element;
	}
}

/**
	@brief projectDataBase::flushElementTexts
	Write the texts and the values (ownValueRows()) of every symbol queued
	by queueElementTexts() that is still placed and alone with its uuid
	(F100).
*/
void projectDataBase::flushElementTexts()
{
	if (m_text_changed_elements.isEmpty()) {
		return;
	}

	const auto changed = m_text_changed_elements;
	m_text_changed_elements.clear();
	const bool own_transaction = m_data_base.transaction();
	for (const QPointer<Element> &element : changed)
	{
		if (element && m_placed_elements.contains(element->uuid(), element)
			&& placedElementCount(element->uuid()) == 1) {
			storeElementTexts(element->uuid(), ownTextRows(element));
			storeElementValues(element->uuid(), ownValueRows(element));
		}
	}
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::queueCollections
	The project's symbols, their categories or its title-block templates
	changed: they are written by the next flushCollections().
*/
void projectDataBase::queueCollections()
{
	m_collections_changed = true;
}

/**
	@brief wholeXml
	@return @p element and everything in it, as one line of XML
*/
static QString wholeXml(const QDomElement &element)
{
	QDomDocument document;
	document.appendChild(document.importNode(element, true));
	return document.toString(-1);
}

/**
	@brief collectionRows
	Fill @p symbols and @p categories from the collection element
	@p parent, at the path @p path: a symbol whole, a category with its
	names only (its content has rows of its own). @p order gets each one's
	place in the collection, symbols and categories counted together, and
	the place of a category's names as "<category>/#names".
*/
static void collectionRows(const QDomElement &parent, const QString &path,
						   QHash<QString, QString> &symbols, QHash<QString, QString> &categories,
						   QHash<QString, int> &order)
{
	for (QDomElement child = parent.firstChildElement() ; !child.isNull()
		 ; child = child.nextSiblingElement()) {
		const QString child_path = (path.isEmpty() ? QString() : path + QLatin1Char('/'))
				+ child.attribute(QStringLiteral("name"));
		if (child.tagName() == QLatin1String("names") && !path.isEmpty()) {
				//Where its category's names sit among its children
			order.insert(path + QStringLiteral("/#names"), order.size());
		} else if (child.tagName() == QLatin1String("element")) {
				//Two under one path: QElectroTech uses the first
				//(XmlElementCollection::child())
			if (!symbols.contains(child_path)) {
				symbols.insert(child_path, wholeXml(child));
				order.insert(child_path, order.size());
			}
		} else if (child.tagName() == QLatin1String("category")) {
			if (!categories.contains(child_path)) {
				QDomElement own = child.cloneNode(false).toElement();
				const QDomElement names = child.firstChildElement(QStringLiteral("names"));
				if (!names.isNull()) own.appendChild(names.cloneNode(true));
				categories.insert(child_path, wholeXml(own));
				order.insert(child_path, order.size());
			}
			collectionRows(child, child_path, symbols, categories, order);
		}
	}
}

/**
	@brief projectDataBase::flushCollections
	Write the project's symbols, their categories and its title-block
	templates if queueCollections() was called since they were last
	written: only the rows that changed.
*/
void projectDataBase::flushCollections()
{
	if (!m_collections_changed || !m_project) {
		return;
	}
	m_collections_changed = false;

	QHash<QString, QString> symbols, categories, templates;
	QHash<QString, int> order;
	if (XmlElementCollection *collection = m_project->embeddedElementCollection())
		collectionRows(collection->root(), QString(), symbols, categories, order);
	TitleBlockTemplatesProjectCollection *tbt = m_project->embeddedTitleBlockTemplatesCollection();
	const QStringList names = tbt->templates();
	for (const QString &name : names) {
		const QDomElement xml = tbt->getTemplateXmlDescription(name);
		if (!xml.isNull()) templates.insert(name, wholeXml(xml));
	}

	const bool own_transaction = m_data_base.transaction();
	writeWholeRows(QStringLiteral("symbol_def"), QStringLiteral("path"), m_symbol_defs, symbols, &order);
	writeWholeRows(QStringLiteral("symbol_category"), QStringLiteral("path"), m_symbol_categories, categories, &order);
	writeWholeRows(QStringLiteral("titleblock_template"), QStringLiteral("name"), m_titleblock_templates, templates);
	QSqlQuery names_update(m_data_base);
	names_update.prepare(QStringLiteral("UPDATE symbol_category SET names_ord = :ord WHERE path = :path"));
	for (auto it = categories.constBegin() ; it != categories.constEnd() ; ++it) {
			//Every one: a row written again above lost it
		const QString key = it.key() + QStringLiteral("/#names");
		names_update.bindValue(QStringLiteral(":ord"), order.contains(key) ? QVariant(order.value(key)) : QVariant(QMetaType(QMetaType::Int)));
		names_update.bindValue(QStringLiteral(":path"), it.key());
		if (!names_update.exec()) {
			qDebug() << "projectDataBase::flushCollections names error : " << names_update.lastError();
		}
	}
	m_collection_order = order;
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::writeWholeRows
	Make @p table, whose rows are a @p key, a content and its hash, and the
	cache @p stored in front of it hold @p now: rows gone are deleted, new
	or changed ones written.
*/
void projectDataBase::writeWholeRows(const QString &table, const QString &key,
									 QHash<QString, QString> &stored, const QHash<QString, QString> &now,
									 const QHash<QString, int> *order)
{
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM %1 WHERE %2 = :key").arg(table, key));
	for (auto it = stored.constBegin() ; it != stored.constEnd() ; ++it) {
		if (now.contains(it.key())) continue;
		remove.bindValue(QStringLiteral(":key"), it.key());
		if (!remove.exec()) {
			qDebug() << "projectDataBase::writeWholeRows remove error : " << remove.lastError();
		}
	}
	QSqlQuery write(m_data_base);
	write.prepare(order ? QStringLiteral("INSERT OR REPLACE INTO %1 (%2, content, hash, ord) "
										 "VALUES (:key, :content, :hash, :ord)").arg(table, key)
						: QStringLiteral("INSERT OR REPLACE INTO %1 (%2, content, hash) "
										 "VALUES (:key, :content, :hash)").arg(table, key));
	for (auto it = now.constBegin() ; it != now.constEnd() ; ++it) {
		auto known = stored.constFind(it.key());
		if (known != stored.constEnd() && *known == it.value()
			&& (!order || m_collection_order.value(it.key(), -1) == order->value(it.key()))) continue;
		write.bindValue(QStringLiteral(":key"), it.key());
		if (order) write.bindValue(QStringLiteral(":ord"), order->value(it.key()));
		write.bindValue(QStringLiteral(":content"), it.value());
		write.bindValue(QStringLiteral(":hash"), QString::fromLatin1(
							QCryptographicHash::hash(it.value().toUtf8(), QCryptographicHash::Sha256).toHex()));
		if (!write.exec()) {
			qDebug() << "projectDataBase::writeWholeRows write error : " << write.lastError();
		}
	}
	stored = now;
}

/**
	@brief projectDataBase::updateFolioPositions
	Write every folio's position and folio number again, after a folio was
	added, removed or moved. A folio not built yet (lazy folios) has
	its position and title block already: it is not built for this.
*/
void projectDataBase::updateFolioPositions()
{
	for (auto diagram : m_project->folios())
	{
		m_diagram_order_changed.bindValue(":pos", m_project->folioIndex(diagram)+1);
		m_diagram_order_changed.bindValue(":uuid", diagram->uuid().toString());
		if (!m_diagram_order_changed.exec()) {
			qDebug() << "projectDataBase::updateFolioPositions position error : " << m_diagram_order_changed.lastError();
		}

		m_diagram_info_order_changed.bindValue(":folio", diagram->border_and_titleblock.titleblockInformation().value("folio"));
		m_diagram_info_order_changed.bindValue(":uuid", diagram->uuid().toString());
		if (!m_diagram_info_order_changed.exec()) {
			qDebug() << "projectDataBase::updateFolioPositions folio error : " << m_diagram_info_order_changed.lastError();
		}
	}
}

void projectDataBase::removeDiagram(Diagram *diagram)
{
		//Its rows go with it: the others are put in the new order
	m_content_changed = true;
	m_folio_places_changed = true;
	m_changed_folios.remove(diagram->uuid());
	const QString uuid_str = diagram->uuid().toString();
	unplaceFolio(diagram, diagram->uuid());
	for (Conductor *conductor : diagram->conductors())
		unplaceConductor(conductor, conductor->uuid());
		//Its symbols are no longer placed (they live on in the undo stack)
	for (Element *element : diagram->elements())
		unplaceElement(element, element->uuid());

		//Order matters: element_info and terminal are scoped through a
		//subquery on element, so they must run before element itself is
		//deleted below. The whole cascade runs in one transaction and is
		//rolled back on the first error, so a mid-cascade failure (e.g. a
		//locked DB) can't leave the diagram row deleted while its
		//element/terminal/element_info/conductor rows survive. A savepoint,
		//not a transaction: the working copy keeps one open (S3z2).
	QSqlQuery savepoint(m_data_base);
	savepoint.exec(QStringLiteral("SAVEPOINT remove_folio"));
	const auto rollback = [&savepoint]() {
		savepoint.exec(QStringLiteral("ROLLBACK TO remove_folio"));
		savepoint.exec(QStringLiteral("RELEASE remove_folio"));
	};
	keepRemovedFolioRows(uuid_str);

	QSqlQuery cascade_links(m_data_base);
	cascade_links.prepare(QStringLiteral(
			"DELETE FROM link WHERE element_uuid IN (SELECT uuid FROM element WHERE diagram_uuid = :uuid) "
			"OR linked_uuid IN (SELECT uuid FROM element WHERE diagram_uuid = :uuid)"));
	cascade_links.bindValue(QStringLiteral(":uuid"), uuid_str);
	if (!cascade_links.exec()) {
		qDebug() << "projectDataBase::removeDiagram link cascade error : "
				 << cascade_links.lastError();
		rollback();
		return;
	}

	m_cascade_remove_element_info_query.bindValue(":uuid", uuid_str);
	if (!m_cascade_remove_element_info_query.exec()) {
		qDebug() << "projectDataBase::removeDiagram element_info cascade error : "
				 << m_cascade_remove_element_info_query.lastError();
		rollback();
		return;
	}

	m_cascade_remove_terminal_query.bindValue(":uuid", uuid_str);
	if (!m_cascade_remove_terminal_query.exec()) {
		qDebug() << "projectDataBase::removeDiagram terminal cascade error : "
				 << m_cascade_remove_terminal_query.lastError();
		rollback();
		return;
	}

	m_cascade_remove_conductor_query.bindValue(":uuid", uuid_str);
	if (!m_cascade_remove_conductor_query.exec()) {
		qDebug() << "projectDataBase::removeDiagram conductor cascade error : "
				 << m_cascade_remove_conductor_query.lastError();
		rollback();
		return;
	}

	m_cascade_remove_element_query.bindValue(":uuid", uuid_str);
	if (!m_cascade_remove_element_query.exec()) {
		qDebug() << "projectDataBase::removeDiagram element cascade error : "
				 << m_cascade_remove_element_query.lastError();
		rollback();
		return;
	}

	for (const QString &table : {QStringLiteral("shape"),
								 QStringLiteral("independent_text"),
								 QStringLiteral("image")})
	{
		QSqlQuery cascade(m_data_base);
		cascade.prepare(QStringLiteral("DELETE FROM %1 WHERE diagram_uuid = :uuid").arg(table));
		cascade.bindValue(QStringLiteral(":uuid"), uuid_str);
		if (!cascade.exec()) {
			qDebug() << "projectDataBase::removeDiagram" << table << "cascade error : "
					 << cascade.lastError();
			rollback();
			return;
		}
	}
		//The folio's items keep existing (the removal can be undone), but
		//their rows are gone: forget them, so that nothing is deleted or
		//skipped later on the strength of a row that no longer exists.
	const QList<QObject *> tracked = m_drawing_item_row.keys();
	for (QObject *object : tracked) {
		auto *item = dynamic_cast<QGraphicsItem *>(object);
		if (item && item->scene() == diagram) {
			forgetDrawingItem(object);
		}
	}

	QSqlQuery remove_info(m_data_base);
	remove_info.prepare(QStringLiteral("DELETE FROM diagram_info WHERE diagram_uuid = :uuid"));
	remove_info.bindValue(QStringLiteral(":uuid"), uuid_str);
	if (!remove_info.exec()) {
		qDebug() << "projectDataBase::removeDiagram diagram_info delete error : " << remove_info.lastError();
		rollback();
		return;
	}

	m_remove_diagram_query.bindValue(":uuid", uuid_str);
	if (!m_remove_diagram_query.exec()) {
		qDebug() << "projectDataBase::removeDiagram delete error : " << m_remove_diagram_query.lastError();
		rollback();
		return;
	}

	savepoint.exec(QStringLiteral("RELEASE remove_folio"));
		//The folios after it moved up, and %id / %total changed.
	updateFolioPositions();
	emit dataBaseUpdated();
}

void projectDataBase::diagramInfoChanged(Diagram *diagram)
{
		//Its symbols' labels can show its title or number
	folioChanged(diagram);
		//Not while the project is being read: a folio's header read gives
		//it a folio number counted from the folios read so far ("1/1" for
		//the first of three); the rows are filled once every folio is
		//read, from the document or from the index a .qetz was saved with
	if (m_update_blocked) {
		return;
	}
	bindDiagramInfoValues(m_update_diagram_info_query, diagram);

	if (!m_update_diagram_info_query.exec()) {
		qDebug() << "projectDataBase::diagramInfoChanged update error : " << m_update_diagram_info_query.lastError();
	} else {
		emit dataBaseUpdated();
	}
}

void projectDataBase::diagramOrderChanged()
{
	m_content_changed = true;
	m_rows_in_folio_order = false;
	m_folio_places_changed = true;
}

/**
	@brief projectDataBase::folioNumbersChanged
	A folio's number changed without its place changing -- the folio's own
	properties were edited, or the numbering under it moved. Nothing
	changes in the rows themselves: what a formula makes of the number
	(%F, %f, %id, %total) does, in the labels and wire texts of the
	folios not otherwise touched and in the copy of its label each symbol
	stores (@sa Element::refreshStoredLabel()), and the folio's own title
	block rows (diagram, diagram_info). updateDB() writes them at the
	next update, which the save of the project (copyTo()) always is.
*/
void projectDataBase::folioNumbersChanged()
{
	m_folio_numbers_changed = true;
}

/**
	@brief projectDataBase::addConductor
	@param conductor
*/
void projectDataBase::addConductor(Conductor *conductor)
{
	folioChanged(conductor ? conductor->diagram() : nullptr);
	noteEditedItem(conductor);
	if (!conductor || !conductor->diagram()) {
		qDebug() << "projectDataBase::addConductor: null conductor or diagram";
		return;
	}

	placeConductor(conductor);
	watchConductor(conductor);
	writeConductorRow(conductor);
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::writeConductorRow
	Write the conductor row of @p conductor, a placed wire, and the rows of
	the terminals it ends on. A uuid that already has a row keeps it, as in
	a full rebuild; nothing is written while updates are blocked (the
	rebuild that ends them writes every row).
*/
void projectDataBase::writeConductorRow(Conductor *conductor)
{
	if (m_update_blocked) {
		return;
	}
		//Both endpoints must belong to an element: the terminal table is keyed
		//on (terminal, element) and a terminal with no parent has no identity
		//to key on. Terminals whose *definition* predates terminal uuids are
		//fine -- Terminal::stableUuid() derives one from the terminal's local
		//position, which is what the project format itself matches on.
	if (!conductor->terminal1->parentElement()
		|| !conductor->terminal2->parentElement()) {
		return;
	}

	insertTerminal(conductor->terminal1);
	insertTerminal(conductor->terminal2);

	bindConductorValues(m_insert_conductor_query, conductor, conductor->diagram());
	if (!m_insert_conductor_query.exec()) {
		qDebug() << "projectDataBase::writeConductorRow insert error : " << m_insert_conductor_query.lastError();
	}
}

/**
	@brief projectDataBase::removeConductor
	@param conductor
*/
void projectDataBase::removeConductor(Conductor *conductor)
{
	const QUuid uuid = conductor->uuid();
	folioChanged(rowFolio(QStringLiteral("conductor"), uuid));
	removeConductorRow(uuid);
	unplaceConductor(conductor, uuid);
		//Another wire still holds the uuid: the row is its own.
	if (Conductor *other = otherConductorHolder(uuid, conductor)) {
		writeConductorRow(other);
	}
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::removeConductorRow
	Remove the conductor row of @p uuid, and the rows of the terminals it
	ended on unless another conductor ends there; nothing while updates are
	blocked, as writeConductorRow().
*/
void projectDataBase::removeConductorRow(const QUuid &uuid)
{
	if (m_update_blocked) {
		return;
	}
		//The terminal table lists the terminals a conductor ends on: the
		//conductor's two ends go with it unless another conductor ends there.
	QList<QPair<QString, QString>> ends;
	QSqlQuery read_ends(m_data_base);
	read_ends.prepare(QStringLiteral("SELECT terminal1_uuid, terminal1_element_uuid, "
									 "terminal2_uuid, terminal2_element_uuid "
									 "FROM conductor WHERE uuid = :uuid"));
	read_ends.bindValue(QStringLiteral(":uuid"), uuid.toString());
	if (read_ends.exec() && read_ends.next()) {
		ends << qMakePair(read_ends.value(0).toString(), read_ends.value(1).toString())
			 << qMakePair(read_ends.value(2).toString(), read_ends.value(3).toString());
	}

	m_remove_conductor_query.bindValue(":uuid", uuid.toString());
	if (!m_remove_conductor_query.exec()) {
		qDebug() << "projectDataBase::removeConductorRow delete error : " << m_remove_conductor_query.lastError();
		return;
	}

	QSqlQuery remove_end(m_data_base);
	remove_end.prepare(QStringLiteral(
			"DELETE FROM terminal WHERE uuid = :uuid AND element_uuid = :element_uuid "
			"AND NOT EXISTS (SELECT 1 FROM conductor WHERE "
			"(terminal1_uuid = :uuid AND terminal1_element_uuid = :element_uuid) OR "
			"(terminal2_uuid = :uuid AND terminal2_element_uuid = :element_uuid))"));
	for (const auto &end : std::as_const(ends)) {
		remove_end.bindValue(QStringLiteral(":uuid"), end.first);
		remove_end.bindValue(QStringLiteral(":element_uuid"), end.second);
		if (!remove_end.exec()) {
			qDebug() << "projectDataBase::removeConductorRow terminal delete error : " << remove_end.lastError();
		}
	}
}

/**
	@brief projectDataBase::updateConductor
	Refresh the mutable columns of an already-inserted conductor.

	Only the text (the wire number) can change without the conductor being
	removed and re-added: its endpoints are fixed for its lifetime. Without
	this, renaming a wire left the database holding the old number and the
	wiring list showed a stale value until the next full repopulate.
	@param conductor
*/
void projectDataBase::updateConductor(Conductor *conductor)
{
	folioChanged(conductor ? conductor->diagram() : nullptr);
	if (!conductor) {
		return;
	}

	m_update_conductor_query.bindValue(QStringLiteral(":uuid"), conductor->uuid().toString());
	m_update_conductor_query.bindValue(QStringLiteral(":text"), conductor->properties().text);
	if (!m_update_conductor_query.exec()) {
		qDebug() << "projectDataBase::updateConductor update error : " << m_update_conductor_query.lastError();
	}

		//Deliberately no dataBaseUpdated() here, unlike add/remove. The only
		//column this touches is the wire text, which no view watched by
		//ProjectDBModel displays -- the nomenclature shows elements, and its
		//wire_count changes when a conductor appears or disappears, not when
		//it is renamed. Emitting would make every ProjectDBModel re-run its
		//query, and auto-numbering renames every conductor in the project in
		//one pass.
}

/**
	@brief projectDataBase::watchConductor
	Keep this conductor's row in step with its properties.

	Conductor::setProperties() has a dozen call sites (auto-numbering, the
	properties dialog, element moves, deletion re-links...), so listening to
	the signal it already emits is the only way to catch them all -- and the
	only way to catch the ones added later. A repeated insert or a full
	repopulate is harmless, see watch().
	@param conductor
*/
void projectDataBase::watchConductor(Conductor *conductor)
{
	watch(conductor, &Conductor::propertiesChange,
		  [this, conductor]() { conductorPropertiesChanged(conductor); });
}

/**
	@brief projectDataBase::conductorPropertiesChanged
*/
void projectDataBase::conductorPropertiesChanged(Conductor *conductor)
{
	folioChanged(conductor ? conductor->diagram() : nullptr);
	noteEditedItem(conductor);
	if (conductor) {
		updateConductor(conductor);
	}
}

/**
	@brief projectDataBase::bindConductorValues
	One binder for both insert paths, so a conductor added to a live diagram
	and one read from a file can never drift apart -- the same reason
	bindElementValues() exists for elements.
	@param query
	@param conductor
	@param diagram : the diagram the conductor belongs to
*/
void projectDataBase::bindConductorValues(QSqlQuery &query, Conductor *conductor, Diagram *diagram)
{
	query.bindValue(QStringLiteral(":uuid"), conductor->uuid().toString());
	query.bindValue(QStringLiteral(":diagram_uuid"), diagram->uuid().toString());
	query.bindValue(QStringLiteral(":terminal1_uuid"), conductor->terminal1->stableUuid().toString());
	query.bindValue(QStringLiteral(":terminal1_element_uuid"), conductor->terminal1->parentElement()->uuid().toString());
	query.bindValue(QStringLiteral(":terminal2_uuid"), conductor->terminal2->stableUuid().toString());
	query.bindValue(QStringLiteral(":terminal2_element_uuid"), conductor->terminal2->parentElement()->uuid().toString());
	query.bindValue(QStringLiteral(":text"), conductor->properties().text);
}

namespace {

/// Table holding @p object's row, or an empty string if it has none.
QString drawingItemTable(QObject *object)
{
	if (qobject_cast<QetShapeItem *>(object))        return QStringLiteral("shape");
	if (qobject_cast<IndependentTextItem *>(object)) return QStringLiteral("independent_text");
	if (qobject_cast<DiagramImageItem *>(object))    return QStringLiteral("image");
	return QString();
}

QUuid drawingItemUuid(QObject *object)
{
	if (auto s = qobject_cast<QetShapeItem *>(object))        return s->uuid();
	if (auto t = qobject_cast<IndependentTextItem *>(object)) return t->uuid();
	if (auto i = qobject_cast<DiagramImageItem *>(object))    return i->uuid();
	if (auto g = qobject_cast<QetGraphicsTableItem *>(object)) return g->uuid();
	if (auto d = qobject_cast<DimensionItem *>(object))       return d->uuid();
	if (auto b = qobject_cast<CabinetLayoutReferenceItem *>(object)) return b->uuid();
	if (auto p = qobject_cast<TerminalStripItem *>(object))   return p->uuid();
	return QUuid();
}

/// Whether @p object is kept in drawing_item: a shape, a free text, a
/// picture, a table, a dimension line or the plan of a terminal strip.
/// Shapes, texts and pictures also have a row in their own table
/// (drawingItemTable()).
bool isDrawnItem(QObject *object)
{
	return qobject_cast<QetShapeItem *>(object)
			|| qobject_cast<IndependentTextItem *>(object)
			|| qobject_cast<DiagramImageItem *>(object)
			|| qobject_cast<QetGraphicsTableItem *>(object)
			|| qobject_cast<DimensionItem *>(object)
			|| qobject_cast<CabinetLayoutReferenceItem *>(object)
			|| qobject_cast<TerminalStripItem *>(object);
}

/// Whether @p object has a row to keep at all.
bool isDrawingItem(QObject *object)
{
	return !drawingItemTable(object).isEmpty() || isDrawnItem(object);
}

/// The group_uuid column of @p item's row: its group, or NULL.
QVariant groupValue(const QGraphicsItem *item)
{
	const QUuid group = ItemGroups::groupOf(item);
	return group.isNull() ? QVariant() : QVariant(group.toString());
}

} // namespace

/**
	@brief projectDataBase::addDrawingItem
	Start keeping a row for a shape, an independent text or an image that
	was just added to a folio. Anything else is ignored, so Diagram::addItem()
	can pass every item it gets.

	The row is not written here but queued, like every later change to it:
	see drawingItemTouched() for why.
	@param item
*/
void projectDataBase::addDrawingItem(QGraphicsItem *item)
{
	QGraphicsObject *object = item ? item->toGraphicsObject() : nullptr;
	if (!object || !isDrawingItem(object)) {
		return;
	}

	const auto changed = [this, object]() { drawingItemTouched(object); };
	watch(object, &QGraphicsObject::xChanged, changed);
	watch(object, &QGraphicsObject::yChanged, changed);
	watch(object, &QGraphicsObject::rotationChanged, changed);
	connect(object, &QObject::destroyed, this, &projectDataBase::drawingItemDestroyed, Qt::UniqueConnection);

	if (auto shape = qobject_cast<QetShapeItem *>(object)) {
		watch(shape, &QetShapeItem::uuidChanged, changed);
		watch(shape, &QetShapeItem::geometryChanged, changed);
		watch(shape, &QetShapeItem::transformChanged, changed);
		watch(shape, &QetShapeItem::penChanged, changed);
		watch(shape, &QetShapeItem::brushChanged, changed);
			//A structure box is a shape whose row also holds its =plant +location
		if (auto box = qobject_cast<StructureBoxItem *>(object))
			watch(box, &StructureBoxItem::identityChanged, changed);
	}
	else if (auto text = qobject_cast<IndependentTextItem *>(object)) {
		watch(text, &IndependentTextItem::uuidChanged, changed);
			//Held in the row's saved form (destination attribute)
		watch(text, &IndependentTextItem::destinationChanged, changed);
			//Also changes the height of the text, kept in the row
		watch(text, &IndependentTextItem::textWidthChanged, changed);
			//Sent by the document, not the item. It is the one signal that
			//catches every way the text changes -- typing, undo, a script's
			//setTextContent().
		watch(text->document(), &QTextDocument::contentsChanged, changed);
	}
	else if (auto table = qobject_cast<QetGraphicsTableItem *>(object)) {
			//Size, name, rows shown, model and column widths: it sends one
			//signal for all of them.
		watch(table, &QetGraphicsTableItem::changed, changed);
	}
	else if (auto dimension = qobject_cast<DimensionItem *>(object)) {
		watch(dimension, &DimensionItem::uuidChanged, changed);
		watch(dimension, &DimensionItem::geometryChanged, changed);
		watch(dimension, &DimensionItem::propertiesChanged, changed);
	}
	else if (auto box = qobject_cast<CabinetLayoutReferenceItem *>(object)) {
		watch(box, &CabinetLayoutReferenceItem::uuidChanged, changed);
			//Its look, and the label and sizes it saw of its device
		watch(box, &CabinetLayoutReferenceItem::changed, changed);
	}
	else if (auto plan = qobject_cast<TerminalStripItem *>(object)) {
			//What is saved of it: the strip or device it draws, which
			//part, and how
		watch(plan, &TerminalStripItem::changed, changed);
	}
	else if (auto image = qobject_cast<DiagramImageItem *>(object)) {
		watch(image, &DiagramImageItem::uuidChanged, changed);
		watch(image, &DiagramImageItem::transformChanged, changed);
		watch(image, &DiagramImageItem::pixmapChanged, changed);
	}

	m_dirty_drawing_items.insert(object);
}

/**
	@brief projectDataBase::removeDrawingItem
	Drop the row of a shape, independent text or image taken off its folio.
	The item itself usually lives on in the undo stack, so it is also
	disconnected: a change to it there must not bring its row back.
	@param item
*/
void projectDataBase::removeDrawingItem(QGraphicsItem *item)
{
	QGraphicsObject *object = item ? item->toGraphicsObject() : nullptr;
	if (!object || !isDrawingItem(object)) {
		return;
	}

	disconnect(object, nullptr, this, nullptr);
	if (auto text = qobject_cast<IndependentTextItem *>(object)) {
		disconnect(text->document(), nullptr, this, nullptr);
	}

		//Still queued since its folio was built, it wrote no row yet, but the
		//rows read from the file are there under its uuid. Written now, they
		//are its own and go with it; left, they put it back in a .qetdb.
	if (!m_drawing_item_row.contains(object) && m_dirty_drawing_items.contains(object)) {
		writeDrawingItem(object);
	}

	const QUuid row = m_drawing_item_row.value(object);
	if (!row.isNull() && m_drawing_row_owner.value(row) == object
		&& !drawingItemTable(object).isEmpty())
	{
		QSqlQuery remove(m_data_base);
		remove.prepare(QStringLiteral("DELETE FROM %1 WHERE uuid = :uuid")
					   .arg(drawingItemTable(object)));
		remove.bindValue(QStringLiteral(":uuid"), row.toString());
		if (!remove.exec()) {
			qDebug() << "projectDataBase::removeDrawingItem delete error : " << remove.lastError();
		}
	}
	forgetDrawingItem(object);
}

/**
	@brief projectDataBase::itemGroupChanged
	@a item joined or left a group (discussion #1070). An element's row is
	updated at once; a drawing item's is queued like any other change to it.
	@param item
*/
void projectDataBase::itemGroupChanged(QGraphicsItem *item)
{
	if (auto element = qgraphicsitem_cast<Element *>(item))
	{
		QSqlQuery update(m_data_base);
		update.prepare(QStringLiteral("UPDATE element SET group_uuid = :group_uuid WHERE uuid = :uuid"));
		update.bindValue(QStringLiteral(":group_uuid"), groupValue(element));
		update.bindValue(QStringLiteral(":uuid"), element->uuid().toString());
		if (!update.exec()) {
			qDebug() << "projectDataBase::itemGroupChanged update error : " << update.lastError();
		}
		folioChanged(element->diagram());
		return;
	}

	QGraphicsObject *object = item ? item->toGraphicsObject() : nullptr;
	if (object && isDrawingItem(object)) {
		m_dirty_drawing_items.insert(object);
	}
}

/**
	@brief projectDataBase::drawingItemTouched
	Queue the row of @p object to be rewritten.

	Queued rather than written: a move sends xChanged/yChanged for every
	mouse step of every selected item, and nothing reads the rows between
	two steps. newQuery() and updateDB() flush the queue before anything
	does, so a reader never sees a stale row -- a queued write only costs a
	set insertion.
*/
void projectDataBase::drawingItemTouched(QObject *object)
{
	if (object && isDrawingItem(object)) {
		m_dirty_drawing_items.insert(object);
		noteEditedItem(object);
	}
}

/**
	@brief projectDataBase::noteEditedItem
	The folio of @p object, an element or a drawn item, was edited: an
	open revision ticks it (#2069). Not while the project is read or a
	folio built, which change no folio, nor for what only shows other
	folios (a table).
*/
void projectDataBase::noteEditedItem(QObject *object)
{
	if (m_update_blocked || isBuildingFolio()) {
		return;
	}
		//A table shows what the database reads, so it changes whenever
		//anything else does: never an edit of its own folio. Nor are an
		//element's texts (queueElementTexts()): a cross-reference or a
		//folio report shows what changed on another folio.
		//The plan of a terminal strip finds its strip or its device again
		//when that is loaded, which is no edit either.
	if (qobject_cast<QetGraphicsTableItem *>(object)
		|| qobject_cast<TerminalStripItem *>(object)) {
		return;
	}
	auto *item = qobject_cast<QGraphicsObject *>(object);
	if (auto *folio = item ? qobject_cast<Diagram *>(item->scene()) : nullptr) {
		m_edited_folios.insert(folio->uuid());
		const QString uuid = editedItemUuid(object);
		if (!uuid.isEmpty()) {
			m_edited_items.insert(uuid);
		}
	}
}

QString projectDataBase::editedItemUuid(QObject *object)
{
	if (auto *element = qobject_cast<Element *>(object)) {
		return element->uuid().toString();
	}
	if (auto *conductor = qobject_cast<Conductor *>(object)) {
		return conductor->uuid().toString();
	}
	const QUuid uuid = drawingItemUuid(object);
	return uuid.isNull() ? QString() : uuid.toString();
}

QSet<QString> projectDataBase::takeEditedItems()
{
	QSet<QString> items;
	items.swap(m_edited_items);
	return items;
}

/**
	@brief projectDataBase::takeEditedFolios
	@return the folios noteEditedItem() was told of since the last call
*/
QSet<QUuid> projectDataBase::takeEditedFolios()
{
	QSet<QUuid> folios;
	folios.swap(m_edited_folios);
	return folios;
}

void projectDataBase::forgetEditedItems()
{
	m_edited_folios.clear();
	m_edited_items.clear();
}

/**
	@brief projectDataBase::drawingItemDestroyed
	An item deleted while still on its folio (e.g. by the scene's own
	destructor) never went through removeDrawingItem(). Its type can no
	longer be asked -- this runs from QObject's destructor -- so its row,
	if it wrote one, is looked for in all three tables.
	@param object
*/
void projectDataBase::drawingItemDestroyed(QObject *object)
{
	const QUuid row = m_drawing_item_row.value(object);
	if (!row.isNull() && m_drawing_row_owner.value(row) == object)
	{
		for (const QString &table : {QStringLiteral("shape"),
									 QStringLiteral("independent_text"),
									 QStringLiteral("image")})
		{
			QSqlQuery remove(m_data_base);
			remove.prepare(QStringLiteral("DELETE FROM %1 WHERE uuid = :uuid").arg(table));
			remove.bindValue(QStringLiteral(":uuid"), row.toString());
			remove.exec();
		}
	}
	forgetDrawingItem(object);
}

void projectDataBase::forgetDrawingItem(QObject *object)
{
	const QUuid row = m_drawing_item_row.take(object);
	if (!row.isNull() && m_drawing_row_owner.value(row) == object) {
		m_drawing_row_owner.remove(row);
			//Its rows in drawing_item: this item wrote them
		forgetDrawingItemRows(row);
	}
	m_dirty_drawing_items.remove(object);
}

/**
	@brief projectDataBase::writeDrawingItem
	Write @p object's row under its current uuid.
	@return false if the row must wait: another live item still owns that
	uuid. That is a pasted copy in the moment between being added to the
	folio and PasteDiagramCommand giving it its own uuid; writing then would
	overwrite its source's row with the copy's position. The copy's
	uuidChanged() queues it again once it has one.
*/
bool projectDataBase::writeDrawingItem(QObject *object)
{
	auto *item = dynamic_cast<QGraphicsItem *>(object);
	auto *diagram = item ? qobject_cast<Diagram *>(item->scene()) : nullptr;
	if (!diagram || !m_project || !m_project->folios().contains(diagram)) {
			//Not on a folio of this project (any more): nothing to write,
			//and nothing to wait for.
		return true;
	}

	const QUuid uuid = drawingItemUuid(object);
	QObject *owner = m_drawing_row_owner.value(uuid);
	if (owner && owner != object) {
		return false;
	}

	QSqlQuery *query = nullptr;
	const QRectF rect = item->sceneBoundingRect();
	if (auto shape = qobject_cast<QetShapeItem *>(object))
	{
		query = &m_insert_shape_query;
		const QMetaEnum type = QetShapeItem::staticMetaObject.enumerator(
					QetShapeItem::staticMetaObject.indexOfEnumerator("ShapeType"));
		query->bindValue(QStringLiteral(":type"), QString::fromLatin1(type.valueToKey(shape->shapeType())));
		query->bindValue(QStringLiteral(":color"), shape->pen().color().name());
		query->bindValue(QStringLiteral(":fill"), shape->brush().style() == Qt::NoBrush
						 ? QStringLiteral("none")
						 : shape->brush().color().name());
	}
	else if (auto text = qobject_cast<IndependentTextItem *>(object))
	{
		query = &m_insert_independent_text_query;
		query->bindValue(QStringLiteral(":text"), text->toPlainText());
		query->bindValue(QStringLiteral(":rotation"), text->rotation());
			//NULL for the automatic width
		query->bindValue(QStringLiteral(":text_width"), text->textWidth() > 0
						 ? QVariant(text->textWidth()) : QVariant());
	}
	else if (auto image = qobject_cast<DiagramImageItem *>(object))
	{
		query = &m_insert_image_query;
		query->bindValue(QStringLiteral(":pixel_width"), image->pixmap().width());
		query->bindValue(QStringLiteral(":pixel_height"), image->pixmap().height());
	}
	if (!query && !isDrawnItem(object)) {
		return true;
	}

		//Renewed since its last write (a paste, a folio duplication): its
		//old row was its own, and describes nothing now.
	const QUuid previous = m_drawing_item_row.value(object);
	if (!previous.isNull() && previous != uuid
		&& m_drawing_row_owner.value(previous) == object)
	{
		if (!drawingItemTable(object).isEmpty()) {
			QSqlQuery remove(m_data_base);
			remove.prepare(QStringLiteral("DELETE FROM %1 WHERE uuid = :uuid")
						   .arg(drawingItemTable(object)));
			remove.bindValue(QStringLiteral(":uuid"), previous.toString());
			remove.exec();
		}
		forgetDrawingItemRows(previous);
		m_drawing_row_owner.remove(previous);
	}

		//A table has no row of its own besides drawing_item
	if (!query) {
		writeDrawnItem(object, uuid, diagram);
		m_drawing_item_row.insert(object, uuid);
		m_drawing_row_owner.insert(uuid, object);
		return true;
	}

	query->bindValue(QStringLiteral(":uuid"), uuid.toString());
	query->bindValue(QStringLiteral(":diagram_uuid"), diagram->uuid().toString());
	query->bindValue(QStringLiteral(":pos"), diagram->convertPosition(rect.topLeft()).toString());
	query->bindValue(QStringLiteral(":x"), rect.x());
	query->bindValue(QStringLiteral(":y"), rect.y());
	query->bindValue(QStringLiteral(":width"), rect.width());
	query->bindValue(QStringLiteral(":height"), rect.height());
	query->bindValue(QStringLiteral(":group_uuid"), groupValue(item));
	if (!query->exec()) {
		qDebug() << "projectDataBase::writeDrawingItem error : " << query->lastError();
		return true;
	}

	writeDrawnItem(object, uuid, diagram);
	m_drawing_item_row.insert(object, uuid);
	m_drawing_row_owner.insert(uuid, object);
	return true;
}

/**
	@brief projectDataBase::writeDrawnItem
	Write the drawing_item rows of the shape, free text, picture, table,
	dimension line or terminal strip plan @p object, from what its toXml()
	writes into a saved folio (group included).
*/
void projectDataBase::writeDrawnItem(QObject *object, const QUuid &uuid, Diagram *diagram)
{
	if (uuid.isNull() || !isDrawnItem(object)) return;
	QDomDocument document;
	QDomElement xml;
	if (auto shape = qobject_cast<QetShapeItem *>(object))
		xml = shape->toXml(document);
	else if (auto text = qobject_cast<IndependentTextItem *>(object))
		xml = text->toXml(document);
	else if (auto table = qobject_cast<QetGraphicsTableItem *>(object))
		xml = table->toXml(document);
	else if (auto image = qobject_cast<DiagramImageItem *>(object))
		xml = image->toXml(document);
	else if (auto dimension = qobject_cast<DimensionItem *>(object))
		xml = dimension->toXml(document);
	else if (auto box = qobject_cast<CabinetLayoutReferenceItem *>(object))
		xml = box->toXml(document);
	else if (auto plan = qobject_cast<TerminalStripItem *>(object))
		xml = TerminalStripItemXml::toXml(plan, document);
	if (xml.isNull()) {
			//The plan of a strip which is gone: a saved folio leaves it out
		forgetDrawingItemRows(uuid);
		return;
	}
	if (!qobject_cast<TerminalStripItem *>(object))
		ItemGroups::write(xml, dynamic_cast<QGraphicsItem *>(object));
	storeDrawingItem(uuid, diagram->uuid(), xml);
}

/**
	@brief projectDataBase::flushDrawingItems
	Write every queued drawing-item row. A row that has to wait for its uuid
	(see writeDrawingItem()) stays queued.
*/
void projectDataBase::flushDrawingItems()
{
	if (m_dirty_drawing_items.isEmpty()) {
		return;
	}

		//In each folio's stacking order, the order a save writes them in:
		//an item stored for the first time is given its place among the
		//items of its folio then (DrawnItem::seq)
	QList<QObject *> dirty = m_dirty_drawing_items.values();
	QHash<QGraphicsScene *, QHash<const QGraphicsItem *, int>> ranks;
	QHash<QObject *, int> rank;
	for (QObject *object : std::as_const(dirty)) {
		auto item = qobject_cast<QGraphicsObject *>(object);
		QGraphicsScene *scene = item ? item->scene() : nullptr;
		if (!scene) {
			rank.insert(object, INT_MAX);
			continue;
		}
		auto &scene_ranks = ranks[scene];
		if (scene_ranks.isEmpty()) {
			const QList<QGraphicsItem *> stacked = scene->items(
						QRectF(-1e9, -1e9, 2e9, 2e9), Qt::IntersectsItemBoundingRect, Qt::AscendingOrder);
			for (int i = 0 ; i < stacked.size() ; ++i)
				scene_ranks.insert(stacked.at(i), i);
		}
		rank.insert(object, scene_ranks.value(item, INT_MAX));
	}
	std::stable_sort(dirty.begin(), dirty.end(),
					 [&rank](QObject *a, QObject *b) { return rank.value(a) < rank.value(b); });
		//One transaction for the batch, unless a caller already holds one.
	const bool own_transaction = m_data_base.transaction();
	for (QObject *object : std::as_const(dirty)) {
		if (writeDrawingItem(object)) {
			m_dirty_drawing_items.remove(object);
		}
	}
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::populateDrawingItemTables
	Rebuild the shape, independent_text and image tables from every folio.
	With @p keep_rows (an adopted .qetdb) the rows stay: they are the file's,
	the folios not built have no items to write them again, and the items
	of the folios built rewrite their own, by uuid.
*/
void projectDataBase::populateDrawingItemTables(bool keep_rows)
{
	if (!keep_rows) {
		QSqlQuery query_(m_data_base);
		query_.exec(QStringLiteral("DELETE FROM shape"));
		query_.exec(QStringLiteral("DELETE FROM independent_text"));
		query_.exec(QStringLiteral("DELETE FROM image"));
		m_drawing_item_row.clear();
		m_drawing_row_owner.clear();
		m_dirty_drawing_items.clear();
	}

		//Queued directly, not through addDrawingItem(): every one of them
		//came onto its folio through Diagram::addItem(), which connected it
		//already, and a full rebuild runs on every load. A folio not built
		//yet (lazy folios) has none: its items write their rows as it
		//is built.
	for (auto diagram : m_project->folios())
	{
		const QList<QGraphicsItem *> items = diagram->items();
		for (QGraphicsItem *item : items)
		{
			QGraphicsObject *object = item->toGraphicsObject();
			if (object && isDrawingItem(object)) {
				m_dirty_drawing_items.insert(object);
			}
		}
	}
	flushDrawingItems();
}

/**
	@brief projectDataBase::createDataBase
	Create the data base
	@return : true if the data base was successfully created.
*/
bool projectDataBase::createDataBase()
{
	m_data_base = QSqlDatabase::addDatabase("QSQLITE", "qet_project_db_" + m_project->uuid().toString());
	m_working_copy = openWorkingCopy();
	if (!m_working_copy) {
		if(!m_data_base.open()) {
			m_data_base.close();
			return false;
		}

		QSqlQuery(m_data_base).exec("PRAGMA temp_store = MEMORY");
		QSqlQuery(m_data_base).exec("PRAGMA journal_mode = MEMORY");
		QSqlQuery(m_data_base).exec("PRAGMA synchronous = OFF");
	}

	QSqlQuery query_(m_data_base);
	bool first_ = true;

	//Create diagram table
	QString diagram_table("CREATE TABLE diagram ("
						  "uuid VARCHAR(50) PRIMARY KEY NOT NULL,"
						  "pos INTEGER)");
	if (!query_.exec(diagram_table)) {
		qDebug() << "diagram_table query : "<< query_.lastError();
	}

	//Create the table element
	QString element_table("CREATE TABLE element"
						  "( "
						  "uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
						  "diagram_uuid VARCHAR(50) NOT NULL,"
						  "pos VARCHAR(6) NOT NULL,"
						  "type VARCHAR(50),"
						  "sub_type VARCHAR(50),"
						  "group_uuid VARCHAR(50),"
						  "definition TEXT,"
						  "sequence TEXT,"
						  "FOREIGN KEY (diagram_uuid) REFERENCES diagram (uuid)"
						  ")");
	if (!query_.exec(element_table)) {
		qDebug() <<" element_table query : "<< query_.lastError();
	}
		//A folio's symbols, found by the folio: what writing a project from
		//the database reads its other tables through
	if (!query_.exec(QStringLiteral("CREATE INDEX idx_element_diagram ON element (diagram_uuid)"))) {
		qDebug() << " element index query : " << query_.lastError();
	}

	//Create the diagram info table
	QString diagram_info_table("CREATE TABLE diagram_info (diagram_uuid VARCHAR(50) PRIMARY KEY NOT NULL, ");
	first_ = true;
	for (auto string : QETInformation::diagramInfoKeys())
	{
		if (first_) {
			first_ = false;
		} else {
			diagram_info_table += ", ";
		}
		diagram_info_table += string += string=="date" ? " DATE" : " VARCHAR(100)";
	}
	diagram_info_table += ", FOREIGN KEY (diagram_uuid) REFERENCES diagram (uuid))";
	if (!query_.exec(diagram_info_table)) {
		qDebug() << "diagram_info_table query : " << query_.lastError();
	}

	//Create the element info table
	QString element_info_table("CREATE TABLE element_info(element_uuid VARCHAR(50) PRIMARY KEY NOT NULL,");
	first_=true;
	for (auto string : QETInformation::elementInfoKeys())
	{
		if (first_) {
			first_ = false;
		} else {
			element_info_table += ",";
		}

		element_info_table += string += " VARCHAR(100)";
	}
	element_info_table += ", FOREIGN KEY (element_uuid) REFERENCES element (uuid));";

	if (!query_.exec(element_info_table)) {
		qDebug() << " element_info_table query : " << query_.lastError();
	}

		//Create the element_information table: the information of every
		//symbol placed in the project, in full -- each key with its value
		//and whether it is shown -- the store symbols write through
		//(storeElementInformation()). Unlike element_info, which has one
		//column per known key and is filled again on every rebuild, this
		//is kept by the edits themselves.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE element_information ("
			"element_uuid VARCHAR(50) NOT NULL, "
			"ord INTEGER NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
			"show INTEGER NOT NULL, "
			"PRIMARY KEY (element_uuid, ord))"))) {
		qDebug() << " element_information_table query : " << query_.lastError();
	}

		//Create the element_kind_information table: a symbol's kind
		//information (NO/NC/SW/power and the like), baked into its own
		//definition and never edited after it is built, the store symbols
		//write through (storeElementKindInformation()).
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE element_kind_information ("
			"element_uuid VARCHAR(50) NOT NULL, "
			"ord INTEGER NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
			"show INTEGER NOT NULL, "
			"PRIMARY KEY (element_uuid, ord))"))) {
		qDebug() << " element_kind_information_table query : " << query_.lastError();
	}
		//Create the element_placement table: where each placed symbol comes
		//from and sits, as it saves them (storeElementPlacement()).
		//rotation is the orientation, 0 to 3 quarter turns. centre_x,
		//centre_y: the symbol's centre on its folio, where it is tested
		//against the structure boxes (structurePlacesSql()); NULL in a
		//file saved before them, which then takes x, y.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE element_placement ("
			"element_uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
			"type TEXT NOT NULL, "
			"x REAL NOT NULL, "
			"y REAL NOT NULL, "
			"rotation REAL NOT NULL, "
			"horizontal_mirror INTEGER NOT NULL, "
			"vertical_mirror INTEGER NOT NULL, "
			"z REAL NOT NULL, "
			"centre_x REAL, "
			"centre_y REAL)"))) {
		qDebug() << " element_placement_table query : " << query_.lastError();
	}
		//Create the sequential_number table: the sequential numbers of
		//every placed symbol and wire, one row per entry of each list
		//(storeSequence()). part names the list, ord is the entry's index.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE sequential_number ("
			"item_uuid VARCHAR(50) NOT NULL, "
			"part TEXT NOT NULL, "
			"ord INTEGER NOT NULL, "
			"value TEXT, "
			"PRIMARY KEY (item_uuid, part, ord))"))) {
		qDebug() << " sequential_number_table query : " << query_.lastError();
	}
		//Create the folio_titleblock table: the title block properties of
		//every folio, as a folio saves them, the store folios write
		//through (storeFolioTitleBlock()). One row per property, then one
		//per additional field ("custom:" and its name).
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE folio_titleblock ("
			"diagram_uuid VARCHAR(50) NOT NULL, "
			"ord INTEGER NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
			"show INTEGER NOT NULL, "
			"PRIMARY KEY (diagram_uuid, ord))"))) {
		qDebug() << " folio_titleblock_table query : " << query_.lastError();
	}

		//Create the folio_border table: the border/grid dimensions of
		//every folio (the column/row reference grid, e.g. "A1", "B2"), the
		//store each folio's border is written through
		//(storeFolioBorder()). One row per folio.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE folio_border ("
			"diagram_uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
			"columns_count INTEGER NOT NULL, "
			"columns_width REAL NOT NULL, "
			"columns_header_height REAL NOT NULL, "
			"display_columns INTEGER NOT NULL, "
			"rows_count INTEGER NOT NULL, "
			"rows_height REAL NOT NULL, "
			"rows_header_width REAL NOT NULL, "
			"display_rows INTEGER NOT NULL)"))) {
		qDebug() << " folio_border_table query : " << query_.lastError();
	}

		//Create the folio_number table: a folio's 1-based position among
		//the project's folios and the project's folio count, recomputed
		//whenever a folio is added, removed or reordered
		//(QETProject::updateDiagramsFolioData()), the store each folio's
		//number is written through (storeFolioNumber()). One row per folio.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE folio_number ("
			"diagram_uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
			"folio_index INTEGER NOT NULL, "
			"folio_total INTEGER NOT NULL)"))) {
		qDebug() << " folio_number_table query : " << query_.lastError();
	}

		//Create the project_setting table: the project's settings, one row
		//per value, the store they are written through
		//(storeProjectSettings()). section is where the value sits in the
		//saved project ("newdiagrams/inset"), ord tells apart repeated
		//items of one section (the xrefs, the guides).
		//Every table has a primary key: a revision is what SQLite's session
		//extension finds changed between two saves, and it leaves out a
		//table without one (QETDB-S6-SCOPE.md 2.3). The rowid stays, so
		//the rows keep the order they were written in.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE project_setting ("
			"section TEXT NOT NULL, "
			"ord INTEGER NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
			"PRIMARY KEY (section, ord, name))"))) {
		qDebug() << " project_setting_table query : " << query_.lastError();
	}

		//Create the terminal_strip_value table: what each terminal strip saves,
		//one row per value, the store strips write through
		//(storeTerminalStrip()). section and ord are those of project_setting.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE terminal_strip_value ("
			"strip_uuid VARCHAR(50) NOT NULL, "
			"section TEXT NOT NULL, "
			"ord INTEGER NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
			"PRIMARY KEY (strip_uuid, section, ord, name))"))) {
		qDebug() << " terminal_strip_value_table query : " << query_.lastError();
	}

		//Create the element_text_value table: the texts of each placed symbol
		//and their groups, as the symbol saves them, one row per value, the
		//store symbols write through (storeElementTexts()). section and ord
		//are those of project_setting.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE element_text_value ("
			"element_uuid VARCHAR(50) NOT NULL, "
			"section TEXT NOT NULL, "
			"ord INTEGER NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
			"PRIMARY KEY (element_uuid, section, ord, name))"))) {
		qDebug() << " element_text_value_table query : " << query_.lastError();
	}
		//Each store and forget names one symbol: without it, each is a
		//scan of every symbol's texts
	if (!query_.exec(QStringLiteral(
			"CREATE INDEX idx_element_text_value_element ON element_text_value (element_uuid)"))) {
		qDebug() << " element_text_value index query : " << query_.lastError();
	}

		//What a symbol, a folio or a cable saves that no other table holds,
		//one row per value as project_setting (storeElementValues(),
		//flushFolioValues(), flushCables(), flushBridges()): a symbol's prefix, frozen
		//label, whether it moves, a terminal's override properties and a
		//PLC's master data; a folio's default wire and its freeze and
		//numbering settings; each cable and each bridge whole
	for (const auto &[table, key] : {std::pair{QStringLiteral("element_value"), QStringLiteral("element_uuid")},
									 std::pair{QStringLiteral("folio_value"), QStringLiteral("diagram_uuid")},
									 std::pair{QStringLiteral("cable_value"), QStringLiteral("cable_uuid")},
									 std::pair{QStringLiteral("bridge_value"), QStringLiteral("bridge_uuid")},
									 std::pair{QStringLiteral("circuit_value"), QStringLiteral("circuit_uuid")}}) {
		if (!query_.exec(QStringLiteral("CREATE TABLE %1 (%2 VARCHAR(50) NOT NULL, section TEXT NOT NULL, "
										"ord INTEGER NOT NULL, name TEXT NOT NULL, value TEXT, "
										"PRIMARY KEY (%2, section, ord, name))").arg(table, key))) {
			qDebug() << table << "table query : " << query_.lastError();
		}
		if (!query_.exec(QStringLiteral("CREATE INDEX idx_%1_key ON %1 (%2)").arg(table, key))) {
			qDebug() << table << "index query : " << query_.lastError();
		}
	}

		//The symbols a folio keeps as read because their definition is
		//missing, and the wires it keeps (F127, F128), each whole as the save
		//writes it, in that order (flushFolioValues())
	if (!query_.exec(QStringLiteral("CREATE TABLE kept_item (diagram_uuid VARCHAR(50) NOT NULL, "
									"ord INTEGER NOT NULL, content TEXT NOT NULL, "
									"PRIMARY KEY (diagram_uuid, ord))"))) {
		qDebug() << " kept_item table query : " << query_.lastError();
	}

		//The blocks of XML under the project, or under a folio, that this
		//QET does not know, each whole, in the order they came
		//(storeForeignBlocks()). owner: "project" or the folio's uuid.
	if (!query_.exec(QStringLiteral("CREATE TABLE foreign_block (owner VARCHAR(50) NOT NULL, "
									"ord INTEGER NOT NULL, content TEXT NOT NULL, "
									"PRIMARY KEY (owner, ord))"))) {
		qDebug() << " foreign_block table query : " << query_.lastError();
	}

		//Create the project's own symbols, their categories and its
		//title-block templates, each whole as the project saves it
		//(flushCollections()). path is the place in the project's
		//collection ("import/10_electric/relay.elmt"), name a template's
		//name; hash the SHA-256 of content.
		//ord: the place in the collection, symbols and categories counted
		//together, as the save writes them; names_ord that of a category's
		//names, NULL when it has none
	for (const QString &table : {QStringLiteral("CREATE TABLE symbol_def ("
												"path TEXT PRIMARY KEY NOT NULL, "
												"content TEXT NOT NULL, "
												"hash VARCHAR(64) NOT NULL, "
												"ord INTEGER NOT NULL DEFAULT 0)"),
								 QStringLiteral("CREATE TABLE symbol_category ("
												"path TEXT PRIMARY KEY NOT NULL, "
												"content TEXT NOT NULL, "
												"hash VARCHAR(64) NOT NULL, "
												"ord INTEGER NOT NULL DEFAULT 0, "
												"names_ord INTEGER)"),
								 QStringLiteral("CREATE TABLE titleblock_template ("
												"name TEXT PRIMARY KEY NOT NULL, "
												"content TEXT NOT NULL, "
												"hash VARCHAR(64) NOT NULL)")}) {
		if (!query_.exec(table)) {
			qDebug() << " project collection table query : " << query_.lastError();
		}
	}

		//Create the conductor_properties table: the properties of every
		//wire placed in the project, as the attributes a saved wire carries,
		//the store wires write through (storeConductorProperties()).
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE conductor_properties ("
			"conductor_uuid VARCHAR(50) NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
			"PRIMARY KEY (conductor_uuid, name))"))) {
		qDebug() << " conductor_properties_table query : " << query_.lastError();
	}

		//Create the conductor_layout table: where each placed wire sits and
		//how its text was placed (storeConductorLayout()). A NULL text
		//position or rotation: the user did not move or rotate the text.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE conductor_layout ("
			"conductor_uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
			"x REAL NOT NULL, "
			"y REAL NOT NULL, "
			"freeze_label INTEGER NOT NULL, "
			"text_x REAL, "
			"text_y REAL, "
			"text_rotation REAL)"))) {
		qDebug() << " conductor_layout_table query : " << query_.lastError();
	}

		//Create the drawing_item table: the shapes, free texts and tables
		//of the folios, one row per value of what their toXml() writes
		//(storeDrawingItem()). kind is the tag, section the path inside
		//it ("shape/points/point"), ord which of a repeated child.
		//Create the blob table: the pictures, once each however many items
		//show them, by the SHA-256 of their bytes. A drawing_item row named
		//"#blob" holds the hash. Removed with the last item naming them.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE blob ("
			"hash TEXT PRIMARY KEY NOT NULL, "
			"media_type TEXT NOT NULL, "
			"bytes BLOB NOT NULL)"))) {
		qDebug() << " blob_table query : " << query_.lastError();
	}

	if (!query_.exec(QStringLiteral(
			"CREATE TABLE drawing_item ("
			"item_uuid VARCHAR(50) NOT NULL, "
			"folio_uuid VARCHAR(50) NOT NULL, "
			"kind TEXT NOT NULL, "
			"section TEXT NOT NULL, "
			"ord INTEGER NOT NULL, "
			"name TEXT NOT NULL, "
			"value TEXT, "
				//The item's place among the drawn items of its folio, for
				//those of the same z: first stored, first drawn, as the
				//folio stacks them (storeDrawnRows())
			"seq INTEGER NOT NULL DEFAULT 0, "
			"PRIMARY KEY (item_uuid, section, ord, name))"))) {
		qDebug() << " drawing_item_table query : " << query_.lastError();
	}
		//An item's rows are rewritten by its uuid and a folio's read by the
		//folio's: without these each looks through every row (a 136-folio
		//project: 27 126 rows of 2 689 items, 6 s of its 11 s to open)
	for (const QString &index : {QStringLiteral("CREATE INDEX idx_drawing_item_item ON drawing_item (item_uuid)"),
								 QStringLiteral("CREATE INDEX idx_drawing_item_folio ON drawing_item (folio_uuid)")})
		if (!query_.exec(index)) {
			qDebug() << " drawing_item index query : " << query_.lastError();
		}

		//Create the conductor_path table: the segments of each wire the
		//user reshaped (storeConductorPath()). No rows: not reshaped.
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE conductor_path ("
			"conductor_uuid VARCHAR(50) NOT NULL, "
			"ord INTEGER NOT NULL, "
			"horizontal INTEGER NOT NULL, "
			"length REAL NOT NULL, "
			"PRIMARY KEY (conductor_uuid, ord))"))) {
		qDebug() << " conductor_path_table query : " << query_.lastError();
	}

		//The saved path of each wire routed automatically, in a project
		//that keeps wire shapes (storeConductorRouted()): the ends it was
		//routed between, then its segments. No row: none saved
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE conductor_routed ("
			"conductor_uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
			"x1 REAL NOT NULL, y1 REAL NOT NULL, o1 INTEGER NOT NULL, "
			"x2 REAL NOT NULL, y2 REAL NOT NULL, o2 INTEGER NOT NULL)"))) {
		qDebug() << " conductor_routed_table query : " << query_.lastError();
	}
	if (!query_.exec(QStringLiteral(
			"CREATE TABLE conductor_routed_segment ("
			"conductor_uuid VARCHAR(50) NOT NULL, "
			"ord INTEGER NOT NULL, "
			"horizontal INTEGER NOT NULL, "
			"length REAL NOT NULL, "
			"PRIMARY KEY (conductor_uuid, ord))"))) {
		qDebug() << " conductor_routed_segment_table query : " << query_.lastError();
	}


		//Create the link table: one row per element and element it is
		//linked to -- a coil and its contacts, a pair of folio reports --
		//from each side, with the contact group the element saved for it,
		//and its place (ord) in the order the element saves its links.
	const QString link_table(QStringLiteral(
			"CREATE TABLE link ("
			"element_uuid VARCHAR(50) NOT NULL, "
			"linked_uuid VARCHAR(50) NOT NULL, "
			"group_index INTEGER, "
			"ord INTEGER NOT NULL DEFAULT 0, "
			"PRIMARY KEY (element_uuid, linked_uuid), "
			"FOREIGN KEY (element_uuid) REFERENCES element (uuid))"));
	if (!query_.exec(link_table)) {
		qDebug() << " link_table query : " << query_.lastError();
	}

		//The numbering tables (QETZ-DB-FIRST stage 2b): the project's
		//schemes, one row per part of each in its order, and the settings
		//saved with them; the save writes the numbering from them. Not
		//filled from the folios: QETProject writes them when it reads its
		//file and whenever its numbering changes.
	for (const char *table : {
			 "CREATE TABLE numbering_scheme ("
			 "kind VARCHAR(20) NOT NULL, title TEXT NOT NULL, uuid VARCHAR(50), "
			 "PRIMARY KEY (kind, title))",
			 "CREATE TABLE numbering_part ("
			 "kind VARCHAR(20) NOT NULL, title TEXT NOT NULL, ord INTEGER NOT NULL, "
			 "type TEXT, value TEXT, increase TEXT, initialvalue TEXT, modulus TEXT, format TEXT, "
			 "PRIMARY KEY (kind, title, ord), "
			 "FOREIGN KEY (kind, title) REFERENCES numbering_scheme (kind, title))",
			 "CREATE TABLE numbering_setting (name VARCHAR(50) PRIMARY KEY NOT NULL, value TEXT)"}) {
		if (!query_.exec(QLatin1String(table))) {
			qDebug() << " numbering table query : " << query_.lastError();
		}
	}

		//2b-4: a folio's own unit/ten/hundred-folio counters, one row per
		//(folio, owner, level, scheme title, ord). owner is "element" or
		//"conductor"; level keeps Diagram's own "unitfolio"/"tenfolio"/
		//"hundredfolio" strings. Not filled from the folio's XML here --
		//Diagram writes these rows itself, the same write-through pattern
		//as the numbering tables above.
	if (!query_.exec(QLatin1String(
			"CREATE TABLE folio_counter ("
			"folio_uuid VARCHAR(50) NOT NULL, owner VARCHAR(20) NOT NULL, "
			"level VARCHAR(20) NOT NULL, title TEXT NOT NULL, ord INTEGER NOT NULL, "
			"value TEXT, "
			"PRIMARY KEY (folio_uuid, owner, level, title, ord))"))) {
		qDebug() << " folio_counter table query : " << query_.lastError();
	}

	//Create the terminal table.
	//Terminal::uuid() is the terminal-position id baked into the catalog
	//.elmt definition (e.g. "the top terminal") -- identical across every
	//placed instance of that catalog element, not a per-instance id. A
	//terminal instance is only uniquely identified by (uuid, element_uuid)
	//together, so that pair is the primary key here, not uuid alone.
	QString terminal_table("CREATE TABLE terminal"
						  "( "
						  "uuid VARCHAR(50) NOT NULL, "
						  "element_uuid VARCHAR(50) NOT NULL,"
						  "name VARCHAR(50),"
						  "terminal_index INTEGER,"
						  "PRIMARY KEY (uuid, element_uuid),"
						  "FOREIGN KEY (element_uuid) REFERENCES element (uuid)"
						  ")");
	if (!query_.exec(terminal_table)) {
		qDebug() << "terminal_table query : "<< query_.lastError();
	}

	//Create the conductor table
	QString conductor_table("CREATE TABLE conductor"
						  "( "
						  "uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
						  "diagram_uuid VARCHAR(50) NOT NULL,"
						  "terminal1_uuid VARCHAR(50) NOT NULL,"
						  "terminal1_element_uuid VARCHAR(50) NOT NULL,"
						  "terminal2_uuid VARCHAR(50) NOT NULL,"
						  "terminal2_element_uuid VARCHAR(50) NOT NULL,"
						  "text VARCHAR(100),"
						  "FOREIGN KEY (diagram_uuid) REFERENCES diagram (uuid),"
						  "FOREIGN KEY (terminal1_uuid, terminal1_element_uuid) REFERENCES terminal (uuid, element_uuid),"
						  "FOREIGN KEY (terminal2_uuid, terminal2_element_uuid) REFERENCES terminal (uuid, element_uuid)"
						  ")");
	if (!query_.exec(conductor_table)) {
		qDebug() << "conductor_table query : "<< query_.lastError();
	}

		//The element-facing columns are looked up per element row, not per
		//conductor row: element_nomenclature_view carries a correlated
		//subquery counting the wires touching each element. Without these
		//indexes each element row full-scans the conductor table, which grows
		//as elements x conductors.
	for (const QString &index_ : {
			QStringLiteral("CREATE INDEX idx_conductor_terminal1_element ON conductor (terminal1_element_uuid)"),
			QStringLiteral("CREATE INDEX idx_conductor_terminal2_element ON conductor (terminal2_element_uuid)"),
			QStringLiteral("CREATE INDEX idx_conductor_diagram ON conductor (diagram_uuid)") })
	{
		if (!query_.exec(index_)) {
			qDebug() << "conductor index query : " << query_.lastError();
		}
	}

		//The folio's drawing furniture: shapes, independent texts, images.
		//x, y, width and height are the item's bounding rect on the folio,
		//pos the folio cell of its top left corner, as for element.
	const QString drawing_columns(
				"uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
				"diagram_uuid VARCHAR(50) NOT NULL, "
				"pos VARCHAR(6), "
				"x REAL, y REAL, width REAL, height REAL, "
				"group_uuid VARCHAR(50), ");
	for (const QString &table : {
			QStringLiteral("CREATE TABLE shape (") + drawing_columns +
				"type VARCHAR(20), color VARCHAR(20), fill VARCHAR(20), "
				"FOREIGN KEY (diagram_uuid) REFERENCES diagram (uuid))",
			QStringLiteral("CREATE TABLE independent_text (") + drawing_columns +
				"text TEXT, rotation REAL, text_width REAL, "
				"FOREIGN KEY (diagram_uuid) REFERENCES diagram (uuid))",
			QStringLiteral("CREATE TABLE image (") + drawing_columns +
				"pixel_width INTEGER, pixel_height INTEGER, "
				"FOREIGN KEY (diagram_uuid) REFERENCES diagram (uuid))",
			QStringLiteral("CREATE INDEX idx_shape_diagram ON shape (diagram_uuid)"),
			QStringLiteral("CREATE INDEX idx_independent_text_diagram ON independent_text (diagram_uuid)"),
			QStringLiteral("CREATE INDEX idx_image_diagram ON image (diagram_uuid)") })
	{
		if (!query_.exec(table)) {
			qDebug() << "drawing item table query : " << query_.lastError();
		}
	}

		//The spare terminals of the terminal strips : terminals on no folio,
		//lines of the nomenclature like the terminals drawn on the folios
		//(see createElementNomenclatureView()). One column by information,
		//like element_info.
	QString spare_terminal_table(QStringLiteral(
			"CREATE TABLE spare_terminal(uuid VARCHAR(50) PRIMARY KEY NOT NULL, "
			"diagram_position INTEGER, title VARCHAR(100), folio VARCHAR(100), position INTEGER"));
	for (const auto &key_ : QETInformation::elementInfoKeys()) {
		spare_terminal_table += QStringLiteral(", ") + key_ + QStringLiteral(" VARCHAR(100)");
	}
	spare_terminal_table += QStringLiteral(")");
	if (!query_.exec(spare_terminal_table)) {
		qDebug() << " spare_terminal_table query : " << query_.lastError();
	}

	createElementNomenclatureView();
	createSummaryView();
	createWiringListView();
	createDrawingItemView();
	createPublicViews();
		//After them: it reads qet_devices and qet_folios
	createPlcListView();
	createCircuitInstancesView();
	prepareQuery();

		//The working copy's one row, for recovering it at the next start:
		//written now, outside the transaction, ready only once the project
		//is open (workingCopyOpened())
	if (m_working_copy) {
		query_.exec(QStringLiteral("CREATE TABLE working_copy (project_file TEXT, version TEXT, "
								   "opened TEXT, committed TEXT, modified INTEGER, ready INTEGER)"));
		query_.prepare(QStringLiteral("INSERT INTO working_copy (version, opened, ready) "
									  "VALUES (:version, :opened, 0)"));
		query_.bindValue(QStringLiteral(":version"), QetVersion::displayedVersion());
		query_.bindValue(QStringLiteral(":opened"), m_opened.toString(Qt::ISODateWithMs));
		if (!query_.exec()) {
			qWarning() << "projectDataBase: working_copy row:" << query_.lastError().text();
		}
		beginTransaction();
	}
	updateDB();
	return true;
}

/**
	@brief folioGroupSql
	The SQL of a folio's group or sub-group: its own, from the title block
	properties the folio stores (folio_titleblock, written only when set),
	else its plant or location. The same rule as %{folio_group} /
	%{folio_subgroup} in its title block
	(TitleBlockProperties::resolvedFolioGroup()), so the summary and the
	public views say what the folio shows, built or not.
	@param name : folio_group or folio_subgroup
	@param folio_uuid : the folio's uuid column, e.g. d.uuid
	@param fallback : the folio's plant or location column, e.g. di.plant
*/
static QString folioGroupSql(const QString &name, const QString &folio_uuid,
							 const QString &fallback)
{
	return QStringLiteral(
		"COALESCE(NULLIF((SELECT ft.value FROM folio_titleblock ft "
		"WHERE ft.diagram_uuid = %2 AND ft.name = '%1'), ''), %3)")
			.arg(name, folio_uuid, fallback);
}

/**
	@brief effectiveStructureSql
	The SQL of an element's plant (=) or location (+): its own value, else
	the smallest structure box it is in that has one, else its folio's
	title block. This is the rule of the full designation
	(AssignVariables::replaceVariable()); %{plant} / %{location} in the
	element's texts show the element's own value only. Written once here
	for every view, so the parts list and the public views never
	disagree. In SQL, not on the live elements, so that a folio not
	built (lazy folios) answers the same.
	@param own : the element's own column, e.g. ei.plant
	@param box : the boxes' column, e.g. es.plant (structurePlacesSql())
	@param folio : the folio's column, e.g. di.plant
*/
static QString effectiveStructureSql(const QString &own, const QString &box,
									const QString &folio)
{
	return QStringLiteral("COALESCE(NULLIF(%1, ''), %2, %3)").arg(own, box, folio);
}

/**
	@brief effectiveStructureSql
	The same for what no structure box holds (a cable): its own value, else
	its folio's.
*/
static QString effectiveStructureSql(const QString &own, const QString &folio)
{
	return QStringLiteral("COALESCE(NULLIF(%1, ''), %2)").arg(own, folio);
}

/**
	@brief projectDataBase::structurePlacesSql
	A subquery: for each element inside one or more structure
	boxes (StructureBoxItem), the plant and the location the boxes give it,
	field by field from the smallest box that has one, as
	AssignVariables::replaceVariable() resolves it in the element's texts.
	A box is a shape row of drawing_item with structure_box = true; it
	contains an element when its rectangle (x1..x2 + posX, y1..y2 + posY)
	contains the centre of the element (element_placement centre_x,
	centre_y; x, y in a file saved before them), as
	StructureBoxItem::enclosing() tests it.
	product is the prefixes of all the boxes around it, the largest first,
	each with its sign ("-B2-A1"), as StructureBoxItem::placeIn() builds it.
	A symbol ticked as not part of the boxes around it (outside_box,
	Element::outsideBox()) has no row, as enclosing() gives it no box.
	NULL where no box gives a value: the views then take the folio's.
	Written into each view that reads it, not a view of its own: a .qetdb
	then holds no view an older QElectroTech does not know.
*/
QString projectDataBase::structurePlacesSql()
{
	const auto pivot = [](const char *name, bool real) {
		return QStringLiteral("MAX(CASE WHEN name = '%1' THEN %2 END)")
				.arg(QLatin1String(name),
					 real ? QStringLiteral("CAST(value AS REAL)") : QStringLiteral("value"));
	};
	return QStringLiteral(
		"(WITH box_rows AS (SELECT folio_uuid, %1 AS plant, %2 AS location, %10 AS prefix, "
			"%11 AS higher_plant, %12 AS higher_location, "
			"%3 AS x1, %4 AS x2, %5 AS y1, %6 AS y2, "
			"COALESCE(%7, 0) AS px, COALESCE(%8, 0) AS py "
			"FROM drawing_item WHERE section = 'shape' GROUP BY item_uuid, folio_uuid "
			"HAVING %9 = 'true'), "
		"boxes AS (SELECT folio_uuid, plant, location, prefix, higher_plant, higher_location, "
			"MIN(x1, x2) + px AS x_min, MAX(x1, x2) + px AS x_max, "
			"MIN(y1, y2) + py AS y_min, MAX(y1, y2) + py AS y_max, "
			"ABS(x2 - x1) * ABS(y2 - y1) AS area FROM box_rows), "
		"hits AS (SELECT e.uuid AS element_uuid, b.plant, b.location, b.prefix, "
			"b.higher_plant, b.higher_location, b.area "
			"FROM element e JOIN element_placement p ON p.element_uuid = e.uuid "
			"JOIN boxes b ON b.folio_uuid = e.diagram_uuid "
			"AND COALESCE(p.centre_x, p.x) BETWEEN b.x_min AND b.x_max "
			"AND COALESCE(p.centre_y, p.y) BETWEEN b.y_min AND b.y_max "
				//A symbol ticked as not part of the boxes around it
				//(Element::outsideBox()) lies in none
			"WHERE NOT EXISTS (SELECT 1 FROM element_information oi "
				"WHERE oi.element_uuid = e.uuid AND oi.name = 'outside_box' "
				"AND LOWER(TRIM(oi.value, ' ' || char(9) || char(10) || char(11) || char(12) || char(13))) "
				"IN ('true', '1', 'yes', 'on'))) "
		"SELECT DISTINCT element_uuid, "
			"FIRST_VALUE(NULLIF(plant, '')) OVER (PARTITION BY element_uuid "
				"ORDER BY COALESCE(plant, '') = '', area) AS plant, "
			"FIRST_VALUE(NULLIF(location, '')) OVER (PARTITION BY element_uuid "
				"ORDER BY COALESCE(location, '') = '', area) AS location, "
				//The == and ++ of the smallest box that has one, field by
				//field as the plant and the location
			"FIRST_VALUE(NULLIF(TRIM(higher_plant), '')) OVER (PARTITION BY element_uuid "
				"ORDER BY COALESCE(TRIM(higher_plant), '') = '', area) AS higher_plant, "
			"FIRST_VALUE(NULLIF(TRIM(higher_location), '')) OVER (PARTITION BY element_uuid "
				"ORDER BY COALESCE(TRIM(higher_location), '') = '', area) AS higher_location, "
				//The prefixes of every box around it, the largest first, each
				//with its sign: the product levels above its label
			"GROUP_CONCAT(CASE WHEN COALESCE(TRIM(prefix), '') = '' THEN NULL "
				"WHEN substr(TRIM(prefix), 1, 1) = '-' THEN TRIM(prefix) "
				"ELSE '-' || TRIM(prefix) END, '') OVER (PARTITION BY element_uuid "
				"ORDER BY area DESC, prefix ROWS BETWEEN UNBOUNDED PRECEDING "
				"AND UNBOUNDED FOLLOWING) AS product "
		"FROM hits)")
			.arg(pivot("plant", false), pivot("location", false),
				 pivot("x1", true), pivot("x2", true), pivot("y1", true), pivot("y2", true),
				 pivot("posX", true), pivot("posY", true), pivot("structure_box", false))
			.arg(pivot("prefix", false), pivot("higher_plant", false), pivot("higher_location", false));
}

/**
	@brief structureIdSql
	The SQL of the full designation: =plant+location-label, every part left out
	when it is empty, as AssignVariables::replaceVariable() composes it.
*/
/**
	@brief folioHigherLevelSql
	The SQL of a folio's == or ++ level, from the title block properties
	the folio stores (folio_titleblock, written only when set); NULL when
	it has none.
	@param name : higher_plant or higher_location
	@param folio_uuid : the folio's uuid column, e.g. e.diagram_uuid
*/
static QString folioHigherLevelSql(const QString &name, const QString &folio_uuid)
{
	return QStringLiteral("(SELECT ft.value FROM folio_titleblock ft "
						  "WHERE ft.diagram_uuid = %2 AND ft.name = '%1')")
			.arg(name, folio_uuid);
}

/**
	@brief withHigherLevelSql
	The SQL of AssignVariables::withHigherLevel(): @p value with the level
	@p higher above it in front ("==A1=P1"), @p value as it is when
	@p higher is empty.
*/
static QString withHigherLevelSql(const QString &sign, const QString &higher,
								  const QString &value)
{
	const QString level = QStringLiteral("LTRIM(TRIM(%1), '%2')").arg(higher, sign);
	return QStringLiteral("(CASE WHEN COALESCE(%1, '') = '' THEN %2 "
						  "ELSE '%3%3' || %1 || CASE WHEN COALESCE(%2, '') = '' THEN '' "
						  "WHEN substr(%2, 1, 1) = '%3' THEN %2 ELSE '%3' || %2 END END)")
			.arg(level, value, sign);
}

/**
	@brief structureIdSql
	The same, with the == and ++ levels given as SQL values rather than
	read from a folio; an empty @p higher_plant / @p higher_location
	string means none.
*/
static QString levelsStructureIdSql(const QString &plant, const QString &location,
									const QString &label, const QString &product,
									const QString &higher_plant, const QString &higher_location);

/**
	@brief elementHigherLevelSql
	The SQL of a symbol's == or ++: its own, else the smallest structure
	box around it that has one, else its folio's; NULL when none has one.
	@param name : higher_plant or higher_location
	@param own : the symbol's information's alias, e.g. ei
	@param box : the boxes' alias, e.g. es (structurePlacesSql())
	@param folio_uuid : the folio's uuid column, e.g. e.diagram_uuid
*/
static QString elementHigherLevelSql(const QString &name, const QString &own,
									 const QString &box, const QString &folio_uuid)
{
	return QStringLiteral("COALESCE(NULLIF(TRIM(%4.%1), ''), %2.%1, %3)")
			.arg(name, box, folioHigherLevelSql(name, folio_uuid), own);
}

/**
	@brief elementStructureIdSql
	structureIdSql() of a symbol, whose == and ++ are its boxes', else
	its folio's (elementHigherLevelSql())
*/
static QString elementStructureIdSql(const QString &plant, const QString &location,
									 const QString &label, const QString &own,
									 const QString &box, const QString &folio_uuid);

static QString structureIdSql(const QString &plant, const QString &location,
							  const QString &label, const QString &product = QString(),
							  const QString &folio_uuid = QString())
{
	return levelsStructureIdSql(plant, location, label, product,
		folio_uuid.isEmpty() ? QString()
			: folioHigherLevelSql(QStringLiteral("higher_plant"), folio_uuid),
		folio_uuid.isEmpty() ? QString()
			: folioHigherLevelSql(QStringLiteral("higher_location"), folio_uuid));
}

static QString elementStructureIdSql(const QString &plant, const QString &location,
									 const QString &label, const QString &own,
									 const QString &box, const QString &folio_uuid)
{
	const QString id = levelsStructureIdSql(plant, location, label, box + QStringLiteral(".product"),
		elementHigherLevelSql(QStringLiteral("higher_plant"), own, box, folio_uuid),
		elementHigherLevelSql(QStringLiteral("higher_location"), own, box, folio_uuid));
		//The label of a contact waiting for a device at another place is
		//the device's full ID (DeviceById::KeptId::full_id)
	return QStringLiteral("(CASE WHEN EXISTS(SELECT 1 FROM element_information wi "
						  "WHERE wi.element_uuid = %1.element_uuid AND wi.name = 'waits_for_full_id' "
						  "AND wi.value = 'true') THEN CASE WHEN substr(TRIM(%2), 1, 1) IN ('=', '+', '-') "
						  "THEN TRIM(%2) ELSE '-' || TRIM(%2) END ELSE %3 END)")
			.arg(own, label, id);
}

static QString levelsStructureIdSql(const QString &plant, const QString &location,
									const QString &label, const QString &product,
									const QString &higher_plant, const QString &higher_location)
{
	const auto part = [](const QString &sign, const QString &value) {
			//A value typed with its sign ("-K1") keeps one sign, as
			//AssignVariables::replaceVariable() does
		return QStringLiteral("CASE WHEN COALESCE(%2, '') = '' THEN '' "
							  "WHEN substr(%2, 1, 1) = '%1' THEN %2 "
							  "ELSE '%1' || %2 END")
				.arg(sign, value);
	};
		//The label with the product levels above it (the prefixes of the
		//structure boxes, "-B2-A1"), as AssignVariables::buildStructureId()
		//does: not doubled when the label starts with them, and none
		//without a label
	const QString signed_label = QStringLiteral(
			"CASE WHEN substr(%1, 1, 1) = '-' THEN %1 ELSE '-' || %1 END").arg(label);
	const QString label_part = product.isEmpty() ? part(QStringLiteral("-"), label)
		: QStringLiteral("CASE WHEN COALESCE(%1, '') = '' THEN '' "
						 "WHEN COALESCE(%2, '') <> '' AND (%3 = %2 "
						 "OR substr(%3, 1, length(%2) + 1) = %2 || '-') THEN %3 "
						 "ELSE COALESCE(%2, '') || %3 END")
			.arg(label, product, signed_label);
		//The folio's == and ++ levels above the plant and the location
	const QString plant_part = higher_plant.isEmpty() ? plant
		: withHigherLevelSql(QStringLiteral("="), higher_plant, plant);
	const QString location_part = higher_location.isEmpty() ? location
		: withHigherLevelSql(QStringLiteral("+"), higher_location, location);
	return QStringLiteral("(%1 || %2 || %3)")
			.arg(part(QStringLiteral("="), plant_part),
				 part(QStringLiteral("+"), location_part),
				 label_part);
}

/**
	@brief blockSymbolsSql
	@return SQL of the symbols of the terminal strips, by terminal block:
	element_uuid; line_uuid, the symbol which is the line of its block in
	the parts list -- the block's own one, unless exclude_from_bom keeps
	it out; n, its place in the block, 1 for that symbol; symbols, how
	many draw the block (more than 1: joined symbols, #2136); and excluded
*/
static QString blockSymbolsSql()
{
	return QStringLiteral(
		"SELECT element_uuid, excluded, "
		"FIRST_VALUE(element_uuid) OVER block AS line_uuid, "
		"ROW_NUMBER() OVER block AS n, "
		"COUNT(*) OVER (PARTITION BY strip_uuid, head_uuid) AS symbols "
		"FROM (SELECT t.strip_uuid, t.element_uuid, t.drawing_of, t.ord, "
			"COALESCE(t.drawing_of, t.element_uuid) AS head_uuid, "
			"COALESCE(LOWER(TRIM(ti.exclude_from_bom)), '') IN ('true', '1', 'yes', 'on') AS excluded "
			"FROM (SELECT strip_uuid, section, ord, "
				"MAX(CASE WHEN name = 'element_uuid' THEN value END) AS element_uuid, "
				"MAX(CASE WHEN name = 'drawing_of' THEN value END) AS drawing_of "
				"FROM terminal_strip_value "
				"WHERE section LIKE 'terminal_strip/layout/physical_terminal%/real_terminal' "
				"GROUP BY strip_uuid, section, ord) t "
			"JOIN element_info ti ON ti.element_uuid = t.element_uuid) "
		"WINDOW block AS (PARTITION BY strip_uuid, head_uuid "
		"ORDER BY excluded, drawing_of IS NOT NULL, ord)");
}

/**
	@brief joinedBlockKeys
	@return the informations a joined terminal block takes from any of its
	symbols -- all but those which say what and where a symbol is -- each
	with the part it tells of: 0 for the block, 1 to 4 for its auxiliary
	parts, -1 for none
*/
static QList<QPair<QString, int>> joinedBlockKeys()
{
	static const QStringList own{
		QETInformation::ELMT_LABEL, QETInformation::ELMT_FORMULA,
		QETInformation::ELMT_TERMINAL_NUMBER, QETInformation::ELMT_PLANT,
		QETInformation::ELMT_LOCATION, QETInformation::ELMT_HIGHER_PLANT,
		QETInformation::ELMT_HIGHER_LOCATION, QStringLiteral("exclude_from_bom")};
	static const QStringList no_part{
		QETInformation::ELMT_COMMENT, QETInformation::ELMT_FUNCTION,
		QETInformation::ELMT_NOTES};
	QList<QPair<QString, int>> keys;
	for (const QString &key : QETInformation::elementInfoKeys()) {
		if (own.contains(key)) continue;
		const int auxiliary = key.indexOf(QLatin1String("auxiliary"));
		keys.append({key, no_part.contains(key) ? -1
						: auxiliary < 0 ? 0 : key.mid(auxiliary + 9).toInt()});
	}
	return keys;
}

/**
	@brief joinedBlockSql
	@return SQL joining, as jb, the informations of the joined terminal
	blocks to the symbol e which is their line: for each of
	joinedBlockKeys() the one of the first symbol which has it, with the
	place of that symbol in front, in six digits. A symbol which names
	another part than the first one which names any tells nothing of that
	part, or the line would mix the two; neither does one which names
	another than those which are left.
*/
static QString joinedBlockSql()
{
	const QString filled = QStringLiteral("TRIM(COALESCE(%1, '')) <> ''");
		//The first value of %1 in the block, with its place in front
	const QString first = QStringLiteral(
		"MIN(CASE WHEN %2 THEN SUBSTR('00000' || n, -6) || %1 END)");
	const QString agree = QStringLiteral(
		"(TRIM(COALESCE(%1, '')) = '' OR TRIM(COALESCE(%2, '')) = '' "
		"OR LOWER(TRIM(%1)) = LOWER(TRIM(%2)))");
	const QString in_block = QStringLiteral(" OVER (PARTITION BY line_uuid)");
		//Of each part: the first symbol which names one, whether this one
		//agrees with it, and with the others which do
	QString names_part, like_first, same_part;
	for (int part = 0 ; part < 5 ; ++part) {
		const QString suffix = part
				? QStringLiteral("_auxiliary%1").arg(part) : QString();
		QStringList names{QETInformation::ELMT_DESIGNATION + suffix,
						  QETInformation::ELMT_MANUFACTURER + suffix,
						  QETInformation::ELMT_MANUFACTURER_REF + suffix,
						  QETInformation::ELMT_MACHINE_MANUFACTURER_REF + suffix};
		if (part) {
			names << QStringLiteral("auxiliary%1").arg(part);
		} else {
			names << QETInformation::ELMT_MODEL << QETInformation::ELMT_DEVICE_TYPE;
		}
		QStringList any, like, same;
		for (const QString &name : std::as_const(names)) {
			any << filled.arg(name);
			like << agree.arg(name, QStringLiteral("MAX(CASE WHEN n = first_part%1 THEN %2 END)")
							  .arg(QString::number(part), name) + in_block);
			same << agree.arg(name, QStringLiteral("SUBSTR(%1, 7)").arg(
				first.arg(name, QStringLiteral("like_first%1 AND %2")
						  .arg(QString::number(part), filled.arg(name))) + in_block));
		}
		const QString and_ = QStringLiteral(" AND ");
		names_part += QStringLiteral(", MIN(CASE WHEN %1 THEN n END)%2 AS first_part%3")
				.arg(any.join(QStringLiteral(" OR ")), in_block, QString::number(part));
		like_first += QStringLiteral(", (%1) AS like_first%2")
				.arg(like.join(and_), QString::number(part));
		same_part += QStringLiteral(", (like_first%2 AND %1) AS same_part%2")
				.arg(same.join(and_), QString::number(part));
	}
	QString columns;
	for (const auto &key : joinedBlockKeys()) {
		columns += QStringLiteral(", ") + first.arg(key.first, filled.arg(key.first));
		if (key.second >= 0) {
			columns += QStringLiteral(" FILTER (WHERE same_part%1)").arg(key.second);
		}
		columns += QStringLiteral(" AS ") + key.first;
	}
	return QStringLiteral(" LEFT JOIN (SELECT line_uuid AS element_uuid")
			+ columns
			+ QStringLiteral(" FROM (SELECT *") + same_part
			+ QStringLiteral(" FROM (SELECT *") + like_first
			+ QStringLiteral(" FROM (SELECT *") + names_part
			+ QStringLiteral(" FROM (SELECT m.line_uuid, m.n, ji.* FROM (") + blockSymbolsSql()
			+ QStringLiteral(") m JOIN element_info ji ON ji.element_uuid = m.element_uuid "
							 "WHERE m.symbols > 1 AND NOT m.excluded)))) "
							 "GROUP BY line_uuid) jb ON jb.element_uuid = e.uuid");
}

/**
	@brief projectDataBase::createElementNomenclatureView
*/
void projectDataBase::createElementNomenclatureView()
{
		//plant and location: the element's own, else its folio's. An
		//installation is structured by its folios (=plant +location, the
		//%M / %LM of the folio), as EPLAN builds the device tag from the
		//page structure: an element drawn on a +UV1 folio is in +UV1
		//without the information being typed into every element.
	const QString higher_plant_sql = elementHigherLevelSql(
				QStringLiteral("higher_plant"), QStringLiteral("ei"), QStringLiteral("es"), QStringLiteral("e.diagram_uuid"));
	const QString higher_location_sql = elementHigherLevelSql(
				QStringLiteral("higher_location"), QStringLiteral("ei"), QStringLiteral("es"), QStringLiteral("e.diagram_uuid"));
	QString create_view (QStringLiteral("CREATE VIEW element_nomenclature_view AS SELECT "
						 "ei.label AS label,")
						 + effectiveStructureSql(QStringLiteral("ei.plant"), QStringLiteral("es.plant"), QStringLiteral("di.plant"))
						 + QStringLiteral(" AS plant,")
						 + effectiveStructureSql(QStringLiteral("ei.location"), QStringLiteral("es.location"), QStringLiteral("di.locmach"))
						 + QStringLiteral(" AS location,")
							//The == and ++ the symbol takes: its own, else its
							//box's, else its folio's, as plant and location
						 + QStringLiteral("LTRIM(TRIM(") + higher_plant_sql
						 + QStringLiteral("), '=') AS higher_plant, LTRIM(TRIM(") + higher_location_sql
						 + QStringLiteral("), '+') AS higher_location,"
						 "ei.comment AS comment,"
						 "ei.function AS function,"
						 "ei.description AS description,"
						 "ei.designation AS designation,"
						 "ei.manufacturer AS manufacturer,"
						 "ei.manufacturer_reference AS manufacturer_reference,"
						 "ei.model AS model,"
						 "ei.category AS category,"
						 "ei.voltage_rating AS voltage_rating,"
						 "ei.current_rating AS current_rating,"
						 "ei.notes AS notes,"
						 "ei.machine_manufacturer_reference AS machine_manufacturer_reference,"
						 "ei.supplier AS supplier,"
						 "ei.quantity AS quantity,"
						 "ei.unity AS unity,"
						 "ei.auxiliary1 AS auxiliary1,"
						 "ei.description_auxiliary1 AS description_auxiliary1,"
						 "ei.designation_auxiliary1 AS designation_auxiliary1,"
						 "ei.manufacturer_auxiliary1 AS manufacturer_auxiliary1,"
						 "ei.manufacturer_reference_auxiliary1 AS manufacturer_reference_auxiliary1,"
						 "ei.machine_manufacturer_reference_auxiliary1 AS machine_manufacturer_reference_auxiliary1,"
						 "ei.supplier_auxiliary1 AS supplier_auxiliary1,"
						 "ei.quantity_auxiliary1 AS quantity_auxiliary1,"
						 "ei.unity_auxiliary1 AS unity_auxiliary1,"
						 
						 "ei.auxiliary2 AS auxiliary2,"
						 "ei.description_auxiliary2 AS description_auxiliary2,"
						 "ei.designation_auxiliary2 AS designation_auxiliary2,"
						 "ei.manufacturer_auxiliary2 AS manufacturer_auxiliary2,"
						 "ei.manufacturer_reference_auxiliary2 AS manufacturer_reference_auxiliary2,"
						 "ei.machine_manufacturer_reference_auxiliary2 AS machine_manufacturer_reference_auxiliary2,"
						 "ei.supplier_auxiliary2 AS supplier_auxiliary2,"
						 "ei.quantity_auxiliary2 AS quantity_auxiliary2,"
						 "ei.unity_auxiliary2 AS unity_auxiliary2,"
						 
						 "ei.auxiliary3 AS auxiliary3,"
						 "ei.description_auxiliary3 AS description_auxiliary3,"
						 "ei.designation_auxiliary3 AS designation_auxiliary3,"
						 "ei.manufacturer_auxiliary3 AS manufacturer_auxiliary3,"
						 "ei.manufacturer_reference_auxiliary3 AS manufacturer_reference_auxiliary3,"
						 "ei.machine_manufacturer_reference_auxiliary3 AS machine_manufacturer_reference_auxiliary3,"
						 "ei.supplier_auxiliary3 AS supplier_auxiliary3,"
						 "ei.quantity_auxiliary3 AS quantity_auxiliary3,"
						 "ei.unity_auxiliary3 AS unity_auxiliary3,"
						 
						 "ei.auxiliary4 AS auxiliary4,"
						 "ei.description_auxiliary4 AS description_auxiliary4,"
						 "ei.designation_auxiliary4 AS designation_auxiliary4,"
						 "ei.manufacturer_auxiliary4 AS manufacturer_auxiliary4,"
						 "ei.manufacturer_reference_auxiliary4 AS manufacturer_reference_auxiliary4,"
						 "ei.machine_manufacturer_reference_auxiliary4 AS machine_manufacturer_reference_auxiliary4,"
						 "ei.supplier_auxiliary4 AS supplier_auxiliary4,"
						 "ei.quantity_auxiliary4 AS quantity_auxiliary4,"
						 "ei.unity_auxiliary4 AS unity_auxiliary4,"
					 "ei.exclude_from_bom AS exclude_from_bom,"
					 
					 "ei.plc_type AS plc_type,"
					 "ei.plc_address AS plc_address,"
					 "ei.plc_function AS plc_function,"
					 "ei.plc_comment AS plc_comment,"
					 "ei.plc_crossref AS plc_crossref,"
					 "ei.xref AS xref,"
						//What the part is physically and what it costs: the
						//parts list export offers these fields, so they have
						//to be columns of this view
					 "ei.width AS width,"
					 "ei.height AS height,"
					 "ei.depth AS depth,"
					 "ei.rail_axis AS rail_axis,"
					 "ei.unit_price AS unit_price,"
					 "ei.labour_time AS labour_time,"
					 "ei.ean AS ean,"
						//The device type: the field of #1884, which the
						//parts list export offers too
					 "ei.device_type AS device_type,"
					
					 "d.pos AS diagram_position,"
						 "e.type AS element_type,"
						 "e.sub_type AS element_sub_type,"
						 "di.title AS title,"
						 "di.folio AS folio,"
						 "e.pos AS position "
						 " FROM element_info ei, diagram_info di, element e"
						 " LEFT JOIN ") + structurePlacesSql() + QStringLiteral(" es ON es.element_uuid = e.uuid")
						 + joinedBlockSql() + QStringLiteral(", diagram d"
						 " WHERE ei.element_uuid = e.uuid AND e.diagram_uuid = d.uuid AND di.diagram_uuid = d.uuid"
						 " AND COALESCE(LOWER(TRIM(ei.exclude_from_bom)), '') NOT IN ('true', '1', 'yes', 'on')"
							//The element table holds every element of the project; which
							//kinds belong in a nomenclature is this view's business, not
							//the table's. Kept identical to the mask populateElementTable()
							//used to apply, so what this view returns does not change --
							//a slave element (a relay contact) is still not a line item.
							 //Slave is here because an auxiliary contact block is
							 //separately orderable hardware with its own part
							 //number, even though it shares its master's BMK.
							 //Anything that should not be ordered -- a relay's
							 //own auxiliary contact, say -- is kept out by
							 //exclude_from_bom above, not by its base type.
							 //See discussion #847.
						 " AND e.type IN ('simple', 'terminal', 'master', 'slave', 'thumbnail')"
							//One terminal block drawn by several joined symbols
							//(#2136) is one part, and one line
						 " AND e.uuid NOT IN (SELECT element_uuid FROM (")
						 + blockSymbolsSql() + QStringLiteral(") WHERE n > 1)"));

		//The spare terminals of the terminal strips (on no folio) are lines of
		//the nomenclature too : the same columns, read in the spare_terminal
		//table. They come after the folios (diagram_position), in the order
		//of their strip (position).
	{
		const QString select_ = QStringLiteral(" AS SELECT ");
		const auto begin_ = create_view.indexOf(select_) + select_.size();
		const auto end_ = create_view.indexOf(QStringLiteral(" FROM element_info ei"));
		QString columns_ = create_view.mid(begin_, end_ - begin_);
		columns_.replace(effectiveStructureSql(QStringLiteral("ei.plant"), QStringLiteral("es.plant"), QStringLiteral("di.plant")),
						 QStringLiteral("COALESCE(NULLIF(st.plant, ''), '')"));
		columns_.replace(effectiveStructureSql(QStringLiteral("ei.location"), QStringLiteral("es.location"), QStringLiteral("di.locmach")),
						 QStringLiteral("COALESCE(NULLIF(st.location, ''), '')"));
			//Its own == and ++ only: no box, no folio
		columns_.replace(higher_plant_sql, QStringLiteral("COALESCE(ei.higher_plant, '')"));
		columns_.replace(higher_location_sql, QStringLiteral("COALESCE(ei.higher_location, '')"));
		columns_.replace(QStringLiteral("ei."), QStringLiteral("st."));
		columns_.replace(QStringLiteral("d.pos AS diagram_position"), QStringLiteral("st.diagram_position AS diagram_position"));
		columns_.replace(QStringLiteral("e.type AS element_type"), QStringLiteral("'terminal' AS element_type"));
		columns_.replace(QStringLiteral("e.sub_type AS element_sub_type"), QStringLiteral("NULL AS element_sub_type"));
		columns_.replace(QStringLiteral("di.title AS title"), QStringLiteral("st.title AS title"));
		columns_.replace(QStringLiteral("di.folio AS folio"), QStringLiteral("st.folio AS folio"));
			//A spare terminal is on no folio: no folio plant or location
			//to fall back to, its own value as before
		columns_.replace(QStringLiteral("di.plant"), QStringLiteral("''"));
		columns_.replace(QStringLiteral("di.locmach"), QStringLiteral("''"));
		columns_.replace(QStringLiteral("e.pos AS position"), QStringLiteral("st.position AS position"));
			//The line of a joined terminal block says what its own symbol
			//does not (joinedBlockSql()). Cast, for a query which compares it
			//with a number without quotes: an expression is no text to SQLite
		for (const auto &key_ : joinedBlockKeys()) {
			create_view.replace(QStringLiteral("ei.%1 AS %1,").arg(key_.first),
								QStringLiteral("CAST(COALESCE(SUBSTR(jb.%1, 7), ei.%1) AS TEXT) AS %1,").arg(key_.first));
		}
		create_view += QStringLiteral(" UNION ALL SELECT ") + columns_ +
					   QStringLiteral(" FROM spare_terminal st"
									  " WHERE COALESCE(LOWER(TRIM(st.exclude_from_bom)), '') NOT IN ('true', '1', 'yes', 'on')");
	}

	QSqlQuery query(m_data_base);
	if (!query.exec(create_view)) {
		qDebug() << query.lastError();
	}
	
	QSqlQuery query_version{m_data_base};
	query_version.exec("select sqlite_version();");
	query_version.next();
	QString version = query_version.value("sqlite_version()").toString();
	query_version.finish();
	
	qInfo() << "SQLite version: " << version;
}

/**
	@brief projectDataBase::createPlcListView
	One row per entry of each PLC master's I/O table, the rows the SPS
	list of a folio shows: the master's own data (its BMK, its place and
	what is ordered for it) repeated on each of its channels, the
	channel's number, type, address, function and comment read from the
	master's table, and -- where a symbol is drawn for the channel --
	its cross-references and where it stands. An entry no symbol is
	drawn for is a row too, with those columns empty: qet_plc_io lists
	them the same way, and a list of the channels of a card is not
	complete without them.

	Ordered by master, then by the order of the channels in the card,
	which is the order the card shows them in; the folio table of the
	SPS list keeps it and starts a new page at a master's first channel.
*/
void projectDataBase::createPlcListView()
{
	const QString create_view = QStringLiteral(
		"CREATE VIEW qet_plc_list AS "
		"WITH io AS (SELECT element_uuid, ord, "
			"MAX(CASE WHEN name = 'address' THEN value END) AS address, "
			"MAX(CASE WHEN name = 'type' THEN value END) AS io_type, "
			"MAX(CASE WHEN name = 'functionText' THEN value END) AS function_text, "
			"MAX(CASE WHEN name = 'comment' THEN value END) AS comment "
			"FROM element_value WHERE section = 'plcMasterData/plcIOs/plcIO' "
			"GROUP BY element_uuid, ord) "
		"SELECT m.structure_id AS structure_id, m.device_uuid AS plc_uuid, "
			//The BMK the drawing shows: the master's, the copy the slave
			//keeps when it was linked, used only if the master has none
		"COALESCE(NULLIF(m.label, ''), NULLIF(s.label, '')) AS label, "
			//Where the channel is drawn, else where the card is
		"COALESCE(NULLIF(s.plant, ''), m.plant) AS plant, "
		"COALESCE(NULLIF(s.location, ''), m.location) AS location, "
			//The card itself: what is ordered is the master. A slave
			//keeps no part data of its own (an auxiliary contact block
			//that is hardware of its own is a simple symbol, not a PLC
			//point), so these are the master's on every row
		"m.manufacturer AS manufacturer, m.article AS manufacturer_reference, "
		"m.designation AS designation, m.model AS model, "
		"m.description AS description, m.supplier AS supplier, "
		"io.ord + 1 AS entry, "
		"CASE io.io_type WHEN 'entree_digitale' THEN 'DI' WHEN 'sortie_digitale' THEN 'DO' "
			"WHEN 'entree_analogique' THEN 'AI' WHEN 'sortie_analogique' THEN 'AO' "
			"WHEN 'entree_universelle' THEN 'UI' WHEN 'sortie_universelle' THEN 'UO' "
			"ELSE io.io_type END AS plc_type, "
			//The type written out, as the symbol drawing the channel
			//keeps it when it is linked -- what the drawing shows too.
			//The card's own table holds the key (entree_digitale), not
			//the words, and SQL cannot translate it, so an entry no
			//symbol is drawn for has nothing to show here
		"si.plc_type AS plc_type_full, "
		"io.address AS plc_address, io.function_text AS plc_function, "
		"io.comment AS plc_comment, "
			//The cross-reference of the symbol drawn for the channel,
			//worked out the way the project's own ones are (%F.%c): its
			//own sheet and its own cell, so that the rows of a card
			//differ -- the stored one the drawing keeps is made on the
			//master and reads the same on every row of it. The cells
			//count from 1, which is what the drawing does unless its
			//"border-columns_0" setting says otherwise; that setting is
			//the person's, not the project's, so SQL cannot read it.
		"CASE WHEN COALESCE(s.folio, s.folio_number, '') = '' THEN '' "
			"ELSE COALESCE(s.folio, CAST(s.folio_number AS TEXT)) || '.' || "
			"CASE WHEN COALESCE(s.position, '') GLOB '[A-Za-z][A-Za-z][0-9]*' "
				"THEN substr(s.position, 3) "
			"WHEN COALESCE(s.position, '') GLOB '[A-Za-z][0-9]*' "
				"THEN substr(s.position, 2) "
			"ELSE COALESCE(s.position, '') END "
		"END AS plc_crossref, "
			//The cross-reference the drawing keeps, which points at the
			//master, and where the symbol stands: empty for an entry no
			//symbol is drawn for
		"si.xref AS xref, "
		"s.position AS position, s.folio_number AS diagram_position, s.folio AS folio, "
		"s.device_uuid AS slave_uuid, m.ean AS ean "
		"FROM io JOIN qet_devices m ON m.device_uuid = io.element_uuid "
		"LEFT JOIN link l ON l.element_uuid = io.element_uuid AND l.group_index = io.ord "
		"LEFT JOIN qet_devices s ON s.device_uuid = l.linked_uuid "
		"LEFT JOIN element_info si ON si.element_uuid = s.device_uuid "
		"ORDER BY m.structure_id, m.device_uuid, io.ord");

	QSqlQuery query(m_data_base);
	if (!query.exec(create_view)) {
		qDebug() << query.lastError();
	}
}

/**
	@brief projectDataBase::createSummaryView
*/
void projectDataBase::createSummaryView()
{
	QString create_view = QStringLiteral(
						 "CREATE VIEW project_summary_view AS SELECT "
						 "di.title AS title,"
						 "di.author AS author,"
						 "di.folio AS folio,"
						 "di.plant AS plant,"
						 "di.locmach AS locmach,")
			+ folioGroupSql(QStringLiteral("folio_group"), QStringLiteral("d.uuid"), QStringLiteral("di.plant"))
			+ QStringLiteral(" AS folio_group,")
			+ folioGroupSql(QStringLiteral("folio_subgroup"), QStringLiteral("d.uuid"), QStringLiteral("di.locmach"))
			+ QStringLiteral(" AS folio_subgroup,"
						 "di.indexrev AS indexrev,"
						 "di.date AS date,"
						 "d.pos AS pos"
						 " FROM diagram_info di, diagram d"
						 " WHERE di.diagram_uuid = d.uuid");

	QSqlQuery query(m_data_base);
	if (!query.exec(create_view)) {
		qDebug() << query.lastError();
	}
}

/**
	@brief projectDataBase::createWiringListView
	A from-to wiring list: one row per conductor, each endpoint resolved to
	its element label and terminal name.

	Two deliberate differences from an ordinary inner-join view like
	element_nomenclature_view:

	- No join to the element table. A terminal row already carries its
	  element_uuid, so joining element back just to read the same uuid adds
	  nothing -- and would actively drop rows, because populateElementTable()
	  only inserts elements matching Simple|Terminal|Master|Thumbnail. Slave
	  elements (relay contacts and the like, extremely common at the end of a
	  wire) and report elements are absent from that table after a project
	  load, so an inner join through it silently loses their conductors.
	- element_info is LEFT joined for the same reason. A wire whose endpoint
	  element carries no info row still belongs in a wiring list; it comes
	  back with an empty label rather than vanishing. Losing a wire from a
	  wiring list is a worse failure than showing one with a blank end.

	- diagram is LEFT joined for the same reason. It should
	  always match, since QETProject::diagramAdded is wired to addDiagram()
	  and a conductor cannot exist before its folio -- but an inner join here
	  would make that an assumption the view silently enforces, and a wire
	  missing from a wiring list is the one failure this view must not have.

	The result is that this view returns exactly as many rows as the
	conductor table holds -- what is already excluded upstream (conductors
	on legacy terminals without uuids) stays excluded, and nothing new is
	dropped here. Only the terminal joins are inner, and both are guaranteed
	by insertTerminal() running for each endpoint before the conductor row
	is written.
*/
void projectDataBase::createWiringListView()
{
		//A contact linked to a coil has no label of its own: the folio
		//shows the coil's, and so does the list (#2070)
	const auto label = [](const QString &info, const QString &end) {
		return QStringLiteral("COALESCE(NULLIF(%1.label, ''), "
			"(SELECT mi.label FROM link l JOIN element m ON m.uuid = l.linked_uuid "
			"JOIN element_info mi ON mi.element_uuid = m.uuid "
			"WHERE l.element_uuid = %2 AND m.type = 'master' AND COALESCE(mi.label, '') <> '' LIMIT 1), "
			"%1.label)").arg(info, end);
	};
	QString create_view (QStringLiteral("CREATE VIEW wiring_list_view AS SELECT "
						 "c.uuid AS conductor_uuid,"
						 "c.text AS wire_number,"
						 "t1.element_uuid AS from_element_uuid,")
						 + label(QStringLiteral("ei1"), QStringLiteral("t1.element_uuid"))
						 + QStringLiteral(" AS from_element_label,"
						 "t1.name AS from_terminal,"
						 "t2.element_uuid AS to_element_uuid,")
						 + label(QStringLiteral("ei2"), QStringLiteral("t2.element_uuid"))
						 + QStringLiteral(" AS to_element_label,"
						 "t2.name AS to_terminal,"
						 "d.pos AS diagram_position,"
						 "t1.uuid AS from_terminal_uuid,"
						 "t1.terminal_index AS from_terminal_index,"
						 "t2.uuid AS to_terminal_uuid,"
						 "t2.terminal_index AS to_terminal_index"
						 " FROM conductor c"
						 " JOIN terminal t1 ON c.terminal1_uuid = t1.uuid AND c.terminal1_element_uuid = t1.element_uuid"
						 " JOIN terminal t2 ON c.terminal2_uuid = t2.uuid AND c.terminal2_element_uuid = t2.element_uuid"
						 " LEFT JOIN element_info ei1 ON t1.element_uuid = ei1.element_uuid"
						 " LEFT JOIN element_info ei2 ON t2.element_uuid = ei2.element_uuid"
						 " LEFT JOIN diagram d ON c.diagram_uuid = d.uuid"));

	QSqlQuery query(m_data_base);
	if (!query.exec(create_view)) {
		qDebug() << query.lastError();
	}
}

/**
	@brief projectDataBase::createDrawingItemView
	One row per shape, independent text and image, whichever table holds it:
	find anything by uuid without knowing its kind first. folio is the
	folio's position in the project, starting at 1; description is the
	shape type, the text, or empty for an image.
*/
void projectDataBase::createDrawingItemView()
{
	QSqlQuery query(m_data_base);
	const QString create_view(
				"CREATE VIEW drawing_item_view AS "
				"SELECT i.uuid, i.kind, d.pos AS folio, i.diagram_uuid, i.pos, "
				"i.x, i.y, i.width, i.height, i.description FROM ("
				"SELECT uuid, 'shape' AS kind, diagram_uuid, pos, x, y, width, height, "
				"type AS description FROM shape "
				"UNION ALL SELECT uuid, 'text', diagram_uuid, pos, x, y, width, height, "
				"text FROM independent_text "
				"UNION ALL SELECT uuid, 'image', diagram_uuid, pos, x, y, width, height, "
				"'' FROM image"
				") AS i LEFT JOIN diagram AS d ON d.uuid = i.diagram_uuid");
	if (!query.exec(create_view)) {
		qDebug() << query.lastError();
	}
}

/**
	@brief projectDataBase::publicViews
	@return the names of the views createPublicViews() makes
*/
QStringList projectDataBase::publicViews()
{
	return {QStringLiteral("qet_folios"), QStringLiteral("qet_devices"),
			QStringLiteral("qet_wires"), QStringLiteral("qet_links"),
			QStringLiteral("qet_device_list"),
			QStringLiteral("qet_terminals"),
			QStringLiteral("qet_cables"),
			QStringLiteral("qet_plc_io"),
			QStringLiteral("qet_cable_cores"),
			QStringLiteral("qet_locations"),
			QStringLiteral("qet_revisions")};
}

/**
	@brief projectDataBase::createPublicViews
	The views other tools read a project through (QETDB-S10, Q1), with
	the same names and columns in every QElectroTech: the tables under
	them change with the schema, these do not. A column is only added,
	never renamed or removed, while PublicViewsVersion stays the same.

	Every column comes from a table filled when the project is opened, so
	a folio not built gives the same rows. folio_number is the folio's
	place in the project from 1, folio its label as its title block shows
	it, and document_kind (added last) the kind of document it is, an
	IEC 61355 code such as FS, '' for none. folio_designation, after it,
	is the sheet's full name: =plant+location&kind/folio_number, every
	part but the number left out when empty, as %{folio_designation}. A device's plant and location are its own, else the ones of the
	smallest structure box it is in, else its folio's, as in the parts list
	and in its texts (StructureBoxItem::placeOf()), and structure_id composes them with its label
	(=plant+location-label) as %{structure_id} does in its texts; each
	end of a wire has its own (from_structure_id, to_structure_id). An end
	on a contact linked to a coil, with no label of its own, is the coil's
	label and structure_id, as the folio names it (#2070). The
	IEC 81346 levels above the plant (==) and the location (++) are the
	symbol's own, else the smallest structure box's that has one, else
	the folio's; structure_id
	puts them in front (==A1=plant++S1+location-label), and qet_devices
	gives them last, as higher_plant and higher_location, without their
	signs ('' for none).
	The links are kept once each: coil to contact,
	going arrow to coming arrow.

	qet_device_list is the project's devices, one row each: a device is
	what one reference designation (=plant+location-label, IEC 81346)
	names, so every symbol with the same structure_id is part of it, and
	a contact is part of its coil's whatever it shows. Derived, never kept
	by hand: symbols, folios showing it, part numbers (articles) of its
	symbols, and where it is drawn -- its coil, else its first symbol by
	folio and position (head_uuid). Folio reports are left out, and so
	are symbols without a label. model is the head symbol's (qet_devices
	has each symbol's); it was added last to both.
	qet_cables is the project's cables, one row each, read from the cables
	themselves (cable_value, what Cable::toXml() writes): designation, type,
	the number of cores its type has, the cores drawn and the ones of them
	wired to a conductor, its length, the folios it is drawn on and the
	first of them, then its manufacturer and order number (article, as in
	qet_devices), the user's comment, the cross-section of its cores, its
	article number (designation in qet_devices, which is the name of a cable
	here), its internal number, its supplier and its
	EAN after cable_uuid. Its plant and location are its own, else the ones of
	that first folio, and structure_id composes them with the designation
	(=plant+location-designation) like a device's.

	qet_terminals is the terminals of each terminal strip, one row per
	terminal, read from the strips themselves (terminal_strip_value, what
	TerminalStrip::toXml() writes): the strip (=plant+location-name, its own
	plant and location), the position of the terminal in it and its level,
	both counted from 0 as the terminal strip editor shows them, and the
	symbol drawing it -- its label, its own structure_id and folio -- or
	spare = 1 for a terminal drawn nowhere. A terminal symbol in no strip
	is not in it: qet_devices lists every symbol, those of kind 'terminal'
	included. strip_kind is what the strip is: 'terminals' for a terminal
	strip, 'plug' or 'socket' for the male or female side of a connector
	(its terminals are then its pins). strip_device_type is the device type
	of a connector (its name, empty for none). drawing_of, the last column,
	is for a symbol joined to a terminal as one more drawing of it, on
	another folio (issue #2136): the element_uuid of the terminal it draws,
	on whose level it is; NULL for a terminal's own symbol.
	qet_locations is the project's structure as a query, never kept by hand:
	each (plant, location) a symbol or a folio's title block has, with the
	symbols in it (folio reports left out), the folios showing it and the
	first of them. Empty plant and location are '' (the row of what has
	neither), and structure_id is =plant+location. The same place under
	another == or ++ is another row: higher_plant and higher_location,
	added last, are the symbols' (qet_devices) or the folio's, and
	structure_id puts them in front (==A1=plant++S1+location). A folio counts under
	every place it shows, so the folios of different rows are not to be
	added up.
	qet_revisions is the project's revision history (#1295), one row per
	revision in the order of the list, position counted from 1: revision,
	date, description, author and approver, as typed; '' for an empty one.

*/
void projectDataBase::createPublicViews()
{
	QSqlQuery query(m_data_base);
	for (const QString &view : publicViewStatements()) {
		if (!query.exec(view)) {
			qDebug() << "projectDataBase::createPublicViews" << query.lastError();
		}
	}
}

/**
	@brief projectDataBase::publicViewStatements
	@return the CREATE VIEW statement of each of publicViews(): what
	createPublicViews() runs on the project database, and --query as
	TEMP views on a .qetdb it reads directly, so that a file saved before
	the views existed answers the same
*/
QStringList projectDataBase::publicViewStatements()
{
	const QString folio_of(QStringLiteral(
		" LEFT JOIN diagram d ON d.uuid = %1"
		" LEFT JOIN diagram_info di ON di.diagram_uuid = %1"));
	const auto property = [](const QString &name, const QString &column) {
		return QStringLiteral("(SELECT p.value FROM conductor_properties p"
							  " WHERE p.conductor_uuid = c.uuid AND p.name = '%1') AS %2")
				.arg(name, column);
	};
		//A contact linked to a coil, with no label of its own, is named by
		//the coil as the folio names it (#2070): its column @p column in
		//qet_devices, NULL for any other end
	const auto coil = [](const QString &info, const QString &end, const QString &column) {
		return QStringLiteral("CASE WHEN COALESCE(%1.label, '') = '' THEN "
			"(SELECT m.%3 FROM link l JOIN qet_devices m ON m.device_uuid = l.linked_uuid "
			"WHERE l.element_uuid = %2 AND m.kind = 'master' AND COALESCE(m.label, '') <> '' LIMIT 1) END")
				.arg(info, end, column);
	};
	const QString coil1_label = coil(QStringLiteral("ei1"), QStringLiteral("c.terminal1_element_uuid"), QStringLiteral("label"));
	const QString coil2_label = coil(QStringLiteral("ei2"), QStringLiteral("c.terminal2_element_uuid"), QStringLiteral("label"));
	const QStringList views {
		QStringLiteral(
			"CREATE VIEW qet_folios AS SELECT "
			"d.pos AS folio_number, di.folio AS folio, di.title AS title, "
			"di.author AS author, di.plant AS plant, di.locmach AS location, "
			"di.indexrev AS revision, di.date AS date, di.filename AS filename, "
			"d.uuid AS folio_uuid, ")
			+ folioGroupSql(QStringLiteral("folio_group"), QStringLiteral("d.uuid"), QStringLiteral("di.plant"))
			+ QStringLiteral(" AS folio_group, ")
			+ folioGroupSql(QStringLiteral("folio_subgroup"), QStringLiteral("d.uuid"), QStringLiteral("di.locmach"))
			+ QStringLiteral(" AS folio_subgroup, "
				//The kind of document (IEC 61355), '' for none: added last
			"COALESCE((SELECT ft.value FROM folio_titleblock ft WHERE ft.diagram_uuid = d.uuid "
				"AND ft.name = 'document_kind'), '') AS document_kind, "
				//The sheet's full name, =plant+location&kind/number, as
				//%{folio_designation} in its title block: added last
			"CASE WHEN COALESCE(TRIM(di.plant), '') = '' THEN '' "
				"WHEN substr(TRIM(di.plant), 1, 1) = '=' THEN TRIM(di.plant) ELSE '=' || TRIM(di.plant) END "
			"|| CASE WHEN COALESCE(TRIM(di.locmach), '') = '' THEN '' "
				"WHEN substr(TRIM(di.locmach), 1, 1) = '+' THEN TRIM(di.locmach) ELSE '+' || TRIM(di.locmach) END "
			"|| COALESCE((SELECT CASE WHEN TRIM(ft.value) = '' THEN '' "
				"WHEN substr(TRIM(ft.value), 1, 1) = '&' THEN TRIM(ft.value) ELSE '&' || TRIM(ft.value) END "
				"FROM folio_titleblock ft WHERE ft.diagram_uuid = d.uuid AND ft.name = 'document_kind'), '') "
			"|| '/' || d.pos AS folio_designation "
			"FROM diagram d LEFT JOIN diagram_info di ON di.diagram_uuid = d.uuid"),
		QStringLiteral(
			"CREATE VIEW qet_devices AS SELECT "
			"d.pos AS folio_number, di.folio AS folio, e.pos AS position, "
			"ei.label AS label, ")
			+ effectiveStructureSql(QStringLiteral("ei.plant"), QStringLiteral("es.plant"), QStringLiteral("di.plant"))
			+ QStringLiteral(" AS plant, ")
			+ effectiveStructureSql(QStringLiteral("ei.location"), QStringLiteral("es.location"), QStringLiteral("di.locmach"))
			+ QStringLiteral(" AS location, "
			"e.type AS kind, e.sub_type AS sub_kind, ei.function AS function, "
			"ei.description AS description, ei.designation AS designation, "
			"ei.manufacturer AS manufacturer, ei.manufacturer_reference AS article, "
			"ei.supplier AS supplier, ei.quantity AS quantity, ei.comment AS comment, "
			"e.definition AS symbol, e.uuid AS device_uuid, e.diagram_uuid AS folio_uuid, ")
			+ elementStructureIdSql(effectiveStructureSql(QStringLiteral("ei.plant"), QStringLiteral("es.plant"), QStringLiteral("di.plant")),
							 effectiveStructureSql(QStringLiteral("ei.location"), QStringLiteral("es.location"), QStringLiteral("di.locmach")),
							 QStringLiteral("ei.label"), QStringLiteral("ei"), QStringLiteral("es"),
							 QStringLiteral("e.diagram_uuid"))
			+ QStringLiteral(" AS structure_id, ei.model AS model, ")
				//Its == and ++, its own, its boxes' else its folio's: as structure_id
				//has them, for the lists that group by place
				//without their signs, so ==A1 and A1 are one level
			+ QStringLiteral("COALESCE(LTRIM(TRIM(") + elementHigherLevelSql(QStringLiteral("higher_plant"), QStringLiteral("ei"), QStringLiteral("es"), QStringLiteral("e.diagram_uuid"))
			+ QStringLiteral("), '='), '') AS higher_plant, COALESCE(LTRIM(TRIM(")
			+ elementHigherLevelSql(QStringLiteral("higher_location"), QStringLiteral("ei"), QStringLiteral("es"), QStringLiteral("e.diagram_uuid"))
			+ QStringLiteral("), '+'), '') AS higher_location, ei.ean AS ean "
			"FROM element e LEFT JOIN element_info ei ON ei.element_uuid = e.uuid "
			"LEFT JOIN ") + structurePlacesSql() + QStringLiteral(" es ON es.element_uuid = e.uuid")
			+ folio_of.arg(QStringLiteral("e.diagram_uuid")),
		QStringLiteral(
			"CREATE VIEW qet_wires AS SELECT "
			"d.pos AS folio_number, di.folio AS folio, c.text AS wire_number, "
			"COALESCE(") + coil1_label + QStringLiteral(", ei1.label) AS from_device, t1.name AS from_terminal, "
			"COALESCE(") + coil2_label + QStringLiteral(", ei2.label) AS to_device, t2.name AS to_terminal, ")
			+ property(QStringLiteral("conductor_color"), QStringLiteral("colour")) + QStringLiteral(", ")
			+ property(QStringLiteral("conductor_section"), QStringLiteral("section")) + QStringLiteral(", ")
			+ property(QStringLiteral("cable"), QStringLiteral("cable")) + QStringLiteral(", ")
			+ property(QStringLiteral("bus"), QStringLiteral("bus")) + QStringLiteral(", ")
			+ property(QStringLiteral("function"), QStringLiteral("function")) + QStringLiteral(", ")
			+ property(QStringLiteral("tension_protocol"), QStringLiteral("voltage")) + QStringLiteral(
			", c.uuid AS wire_uuid, t1.element_uuid AS from_device_uuid, "
			"t2.element_uuid AS to_device_uuid, COALESCE(")
			+ coil(QStringLiteral("ei1"), QStringLiteral("c.terminal1_element_uuid"), QStringLiteral("structure_id"))
			+ QStringLiteral(", ")
			+ elementStructureIdSql(effectiveStructureSql(QStringLiteral("ei1.plant"), QStringLiteral("es1.plant"), QStringLiteral("di.plant")),
							 effectiveStructureSql(QStringLiteral("ei1.location"), QStringLiteral("es1.location"), QStringLiteral("di.locmach")),
							 QStringLiteral("ei1.label"), QStringLiteral("ei1"), QStringLiteral("es1"),
							 QStringLiteral("c.diagram_uuid"))
			+ QStringLiteral(") AS from_structure_id, COALESCE(")
			+ coil(QStringLiteral("ei2"), QStringLiteral("c.terminal2_element_uuid"), QStringLiteral("structure_id"))
			+ QStringLiteral(", ")
			+ elementStructureIdSql(effectiveStructureSql(QStringLiteral("ei2.plant"), QStringLiteral("es2.plant"), QStringLiteral("di.plant")),
							 effectiveStructureSql(QStringLiteral("ei2.location"), QStringLiteral("es2.location"), QStringLiteral("di.locmach")),
							 QStringLiteral("ei2.label"), QStringLiteral("ei2"), QStringLiteral("es2"),
							 QStringLiteral("c.diagram_uuid"))
				//Last, the medium of the line (pipe, signal), empty for a
				//wire: a list of wires reads only those
			+ QStringLiteral(") AS to_structure_id, ")
			+ property(QStringLiteral("medium"), QStringLiteral("medium")) + QStringLiteral(
			" FROM conductor c "
			"LEFT JOIN terminal t1 ON t1.uuid = c.terminal1_uuid AND t1.element_uuid = c.terminal1_element_uuid "
			"LEFT JOIN terminal t2 ON t2.uuid = c.terminal2_uuid AND t2.element_uuid = c.terminal2_element_uuid "
			"LEFT JOIN element_info ei1 ON ei1.element_uuid = c.terminal1_element_uuid "
			"LEFT JOIN element_info ei2 ON ei2.element_uuid = c.terminal2_element_uuid "
			"LEFT JOIN ") + structurePlacesSql() + QStringLiteral(" es1 ON es1.element_uuid = c.terminal1_element_uuid "
			"LEFT JOIN ") + structurePlacesSql() + QStringLiteral(" es2 ON es2.element_uuid = c.terminal2_element_uuid")
			+ folio_of.arg(QStringLiteral("c.diagram_uuid")),
		QStringLiteral(
			"CREATE VIEW qet_links AS SELECT "
			"CASE e1.type WHEN 'master' THEN 'contact' ELSE 'report' END AS link_kind, "
			"ei1.label AS device, d1.pos AS folio_number, di1.folio AS folio, e1.pos AS position, "
			"ei2.label AS linked_device, d2.pos AS linked_folio_number, di2.folio AS linked_folio, "
			"e2.pos AS linked_position, l.element_uuid AS device_uuid, l.linked_uuid AS linked_uuid "
			"FROM link l JOIN element e1 ON e1.uuid = l.element_uuid "
			"JOIN element e2 ON e2.uuid = l.linked_uuid "
			"LEFT JOIN element_info ei1 ON ei1.element_uuid = l.element_uuid "
			"LEFT JOIN element_info ei2 ON ei2.element_uuid = l.linked_uuid "
			"LEFT JOIN diagram d1 ON d1.uuid = e1.diagram_uuid "
			"LEFT JOIN diagram_info di1 ON di1.diagram_uuid = e1.diagram_uuid "
			"LEFT JOIN diagram d2 ON d2.uuid = e2.diagram_uuid "
			"LEFT JOIN diagram_info di2 ON di2.diagram_uuid = e2.diagram_uuid "
			"WHERE e1.type IN ('master', 'next_report')"),
			//After qet_devices, which it reads
		QStringLiteral(
			"CREATE VIEW qet_device_list AS "
			"WITH symbol AS (SELECT d.*, "
				"(SELECT l.linked_uuid FROM link l JOIN element m ON m.uuid = l.linked_uuid "
				"WHERE l.element_uuid = d.device_uuid AND m.type = 'master' LIMIT 1) AS master_uuid "
				"FROM qet_devices d "
				"WHERE COALESCE(d.kind, '') NOT IN ('next_report', 'previous_report')), "
			"member AS (SELECT s.*, COALESCE(m.structure_id, s.structure_id) AS device, "
				"CASE WHEN s.kind = 'master' THEN 0 WHEN s.master_uuid IS NULL THEN 1 ELSE 2 END AS rank "
				"FROM symbol s LEFT JOIN qet_devices m ON m.device_uuid = s.master_uuid "
				"WHERE COALESCE(NULLIF(m.label, ''), s.label, '') <> ''), "
			"totals AS (SELECT device, COUNT(*) AS symbols, COUNT(DISTINCT folio_uuid) AS folios "
				"FROM member GROUP BY device), "
				//The main parts, then the auxiliary ones
			"part AS (SELECT device, article FROM member "
				"UNION ALL SELECT s.device, CASE a.n WHEN 1 THEN ei.manufacturer_reference_auxiliary1 "
				"WHEN 2 THEN ei.manufacturer_reference_auxiliary2 "
				"WHEN 3 THEN ei.manufacturer_reference_auxiliary3 "
				"ELSE ei.manufacturer_reference_auxiliary4 END "
				"FROM (SELECT 1 AS n UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4) a "
				"CROSS JOIN member s JOIN element_info ei ON ei.element_uuid = s.device_uuid), "
			"parts AS (SELECT device, GROUP_CONCAT(DISTINCT article) AS articles FROM part "
				"WHERE COALESCE(article, '') <> '' GROUP BY device), "
			"head AS (SELECT device, plant, location, label, folio_number, folio, position, "
				"designation, description, model, device_uuid, ROW_NUMBER() OVER (PARTITION BY device "
				"ORDER BY rank, folio_number, position, device_uuid) AS n FROM member) "
			"SELECT h.device AS structure_id, h.plant, h.location, h.label, t.symbols, t.folios, "
			"h.folio_number, h.folio, h.position, p.articles, h.designation, h.description, "
			"h.device_uuid AS head_uuid, h.model AS model "
			"FROM head h JOIN totals t ON t.device = h.device "
			"LEFT JOIN parts p ON p.device = h.device WHERE h.n = 1 ORDER BY h.device"),
			//After qet_devices, which it reads
		QStringLiteral(
			"CREATE VIEW qet_terminals AS "
			"WITH info AS (SELECT n.strip_uuid, n.value AS name, t.value AS value "
				"FROM terminal_strip_value n JOIN terminal_strip_value t "
				"ON t.strip_uuid = n.strip_uuid AND t.section = n.section AND t.ord = n.ord "
				"AND t.name = '#text' "
				"WHERE n.section = 'terminal_strip/terminal_strip_data/informations/information' "
				"AND n.name = 'name'), "
			"strip AS (SELECT s.strip_uuid, "
				"MAX(CASE WHEN i.name = 'installation' THEN i.value END) AS plant, "
				"MAX(CASE WHEN i.name = 'location' THEN i.value END) AS location, "
				"MAX(CASE WHEN i.name = 'name' THEN i.value END) AS name, "
				"MAX(CASE WHEN i.name = 'kind' THEN i.value END) AS kind, "
				"MAX(CASE WHEN i.name = 'device_type' THEN i.value END) AS device_type "
				"FROM (SELECT DISTINCT strip_uuid FROM terminal_strip_value) s "
				"LEFT JOIN info i ON i.strip_uuid = s.strip_uuid GROUP BY s.strip_uuid), "
				//A strip of one physical terminal writes it without [0]
			"saved_terminal AS (SELECT strip_uuid, "
				"CASE WHEN section = 'terminal_strip/layout/physical_terminal/real_terminal' THEN 0 "
				"ELSE CAST(SUBSTR(section, INSTR(section, '[') + 1, "
				"INSTR(section, ']') - INSTR(section, '[') - 1) AS INTEGER) END AS position, "
				"ord, "
				"MAX(CASE WHEN name = 'element_uuid' THEN value END) AS element_uuid, "
				"MAX(CASE WHEN name = 'spare_uuid' THEN 1 ELSE 0 END) AS spare, "
				"MAX(CASE WHEN name = 'drawing_of' THEN value END) AS drawing_of "
				"FROM terminal_strip_value "
				"WHERE section LIKE 'terminal_strip/layout/physical_terminal%/real_terminal' "
				"GROUP BY strip_uuid, section, ord), "
				//A further drawing of a level (issue #2136) is written
				//straight after it and is on its level: only the level's
				//own terminals count the levels
			"terminal AS (SELECT strip_uuid, position, element_uuid, spare, drawing_of, "
				"SUM(CASE WHEN drawing_of IS NULL THEN 1 ELSE 0 END) OVER "
				"(PARTITION BY strip_uuid, position ORDER BY ord) - 1 AS level, ord "
				"FROM saved_terminal), "
				//What is on each terminal: its wires' numbers and what they reach
			"ends AS (SELECT from_device_uuid AS element, wire_number AS number, "
				"to_structure_id || CASE WHEN COALESCE(to_terminal, '') = '' "
				"OR substr(to_structure_id, -length(to_terminal) - 1) = ':' || to_terminal "
				"THEN '' ELSE ':' || to_terminal END AS other FROM qet_wires "
				"WHERE COALESCE(medium, '') NOT IN ('pipe', 'signal') "
				"UNION ALL SELECT to_device_uuid, wire_number, "
				"from_structure_id || CASE WHEN COALESCE(from_terminal, '') = '' "
				"OR substr(from_structure_id, -length(from_terminal) - 1) = ':' || from_terminal "
				"THEN '' ELSE ':' || from_terminal END FROM qet_wires "
				"WHERE COALESCE(medium, '') NOT IN ('pipe', 'signal')), "
			"numbers AS (SELECT element, group_concat(number, ', ') AS wires FROM "
				"(SELECT DISTINCT element, number FROM ends WHERE COALESCE(number, '') <> '') "
				"GROUP BY element), "
			"reached AS (SELECT element, group_concat(other, ', ') AS connected_to FROM "
				"(SELECT DISTINCT element, other FROM ends WHERE other IS NOT NULL) "
				"GROUP BY element), "
				//The folio a strip is first drawn on, whose == and ++ go
				//above its plant and location, as a cable's do
			"first_folio AS (SELECT t.strip_uuid, d.folio_uuid, ROW_NUMBER() OVER "
				"(PARTITION BY t.strip_uuid ORDER BY d.folio_number, t.position, t.level) AS n "
				"FROM terminal t JOIN qet_devices d ON d.device_uuid = t.element_uuid) "
			"SELECT ")
			+ structureIdSql(QStringLiteral("s.plant"), QStringLiteral("s.location"), QStringLiteral("s.name"),
							 QString(), QStringLiteral("ff.folio_uuid"))
			+ QStringLiteral(" AS strip_id, COALESCE(s.plant, '') AS plant, "
			"COALESCE(s.location, '') AS location, s.name AS strip, t.position, t.level, "
			"d.label, d.structure_id AS terminal_id, t.spare, d.folio_number, d.folio, "
			"t.element_uuid, t.strip_uuid, n.wires, r.connected_to, "
			"COALESCE(s.kind, 'terminals') AS strip_kind, "
			"COALESCE(s.device_type, '') AS strip_device_type, "
			"t.drawing_of "
			"FROM terminal t JOIN strip s ON s.strip_uuid = t.strip_uuid "
			"LEFT JOIN first_folio ff ON ff.strip_uuid = s.strip_uuid AND ff.n = 1 "
			"LEFT JOIN qet_devices d ON d.device_uuid = t.element_uuid "
			"LEFT JOIN numbers n ON n.element = t.element_uuid "
			"LEFT JOIN reached r ON r.element = t.element_uuid "
			"ORDER BY strip_id, t.strip_uuid, t.position, t.ord"),
			//After qet_folios, which it reads
		QStringLiteral(
			"CREATE VIEW qet_cables AS "
			"WITH cable AS (SELECT cable_uuid, "
				"MAX(CASE WHEN name = 'designation' THEN value END) AS designation, "
				"MAX(CASE WHEN name = 'installation' THEN value END) AS plant, "
				"MAX(CASE WHEN name = 'location' THEN value END) AS location, "
				"MAX(CASE WHEN name = 'type' THEN value END) AS type, "
				"MAX(CASE WHEN name = 'cores' THEN CAST(value AS INTEGER) END) AS cores, "
				"MAX(CASE WHEN name = 'length' THEN value END) AS length, "
				"MAX(CASE WHEN name = 'manufacturer' THEN value END) AS manufacturer, "
				"MAX(CASE WHEN name = 'manufacturer_reference' THEN value END) AS article, "
				"MAX(CASE WHEN name = 'comment' THEN value END) AS comment, "
				"MAX(CASE WHEN name = 'cross_section' THEN value END) AS cross_section, "
				"MAX(CASE WHEN name = 'article_number' THEN value END) AS article_number, "
				"MAX(CASE WHEN name = 'machine_manufacturer_reference' THEN value END) AS internal_number, "
				"MAX(CASE WHEN name = 'supplier' THEN value END) AS supplier, "
				"MAX(CASE WHEN name = 'ean' THEN value END) AS ean "
				"FROM cable_value WHERE section = 'cable' GROUP BY cable_uuid), "
			"core AS (SELECT cable_uuid, COUNT(DISTINCT ord) AS drawn_cores, "
				"COUNT(DISTINCT CASE WHEN name = 'conductor' AND value <> '' THEN ord END) AS wired_cores "
				"FROM cable_value WHERE section = 'cable/core' GROUP BY cable_uuid), "
			"drawn AS (SELECT v.cable_uuid, f.folio_uuid, f.folio_number, f.folio, f.plant, f.location, "
				"ROW_NUMBER() OVER (PARTITION BY v.cable_uuid ORDER BY f.folio_number) AS n "
				"FROM cable_value v JOIN qet_folios f ON f.folio_uuid = v.value "
				"WHERE v.section = 'cable/part' AND v.name = 'diagram'), "
			"spread AS (SELECT cable_uuid, COUNT(DISTINCT folio_uuid) AS folios "
				"FROM drawn GROUP BY cable_uuid), "
			"placed AS (SELECT c.*, ")
			+ effectiveStructureSql(QStringLiteral("c.plant"), QStringLiteral("d.plant"))
			+ QStringLiteral(" AS eff_plant, ")
			+ effectiveStructureSql(QStringLiteral("c.location"), QStringLiteral("d.location"))
			+ QStringLiteral(" AS eff_location, COALESCE(s.folios, 0) AS folios, "
				"d.folio_number, d.folio, d.folio_uuid AS first_folio_uuid FROM cable c LEFT JOIN drawn d "
				"ON d.cable_uuid = c.cable_uuid AND d.n = 1 "
				"LEFT JOIN spread s ON s.cable_uuid = c.cable_uuid) "
			"SELECT ")
				//The == and ++ of the folio it is first drawn on, as its plant
				//and location fall back to that folio's
			+ structureIdSql(QStringLiteral("eff_plant"), QStringLiteral("eff_location"), QStringLiteral("designation"),
							 QString(), QStringLiteral("first_folio_uuid"))
			+ QStringLiteral(" AS structure_id, eff_plant AS plant, eff_location AS location, "
			"designation, type, COALESCE(cores, 0) AS cores, COALESCE(k.drawn_cores, 0) AS drawn_cores, "
			"COALESCE(k.wired_cores, 0) AS wired_cores, length, folios, folio_number, folio, "
			"p.cable_uuid, manufacturer, article, comment, cross_section, "
			"article_number, internal_number, supplier, ean FROM placed p LEFT JOIN core k ON k.cable_uuid = p.cable_uuid "
			"ORDER BY structure_id, p.cable_uuid"),
			//After qet_devices, which it reads: one row per entry of a PLC's
			//I/O table, with the slave linked to it where one is drawn
		QStringLiteral(
			"CREATE VIEW qet_plc_io AS "
			"WITH io AS (SELECT element_uuid, ord, "
				"MAX(CASE WHEN name = 'address' THEN value END) AS address, "
				"MAX(CASE WHEN name = 'type' THEN value END) AS io_type, "
				"MAX(CASE WHEN name = 'functionText' THEN value END) AS function_text, "
				"MAX(CASE WHEN name = 'comment' THEN value END) AS comment "
				"FROM element_value WHERE section = 'plcMasterData/plcIOs/plcIO' "
				"GROUP BY element_uuid, ord) "
			"SELECT m.structure_id AS structure_id, m.plant AS plant, m.location AS location, "
			"m.label AS plc, m.article AS article, io.ord + 1 AS entry, io.address AS address, "
			"CASE io.io_type WHEN 'entree_digitale' THEN 'DI' WHEN 'sortie_digitale' THEN 'DO' "
				"WHEN 'entree_analogique' THEN 'AI' WHEN 'sortie_analogique' THEN 'AO' "
				"WHEN 'entree_universelle' THEN 'UI' WHEN 'sortie_universelle' THEN 'UO' "
				"ELSE io.io_type END AS type, "
			"io.function_text AS function, io.comment AS comment, "
			"m.folio_number AS plc_folio_number, s.folio_number AS folio_number, "
			"s.folio AS folio, s.position AS position, "
			"m.device_uuid AS plc_uuid, s.device_uuid AS slave_uuid "
			"FROM io JOIN qet_devices m ON m.device_uuid = io.element_uuid "
			"LEFT JOIN link l ON l.element_uuid = io.element_uuid AND l.group_index = io.ord "
			"LEFT JOIN qet_devices s ON s.device_uuid = l.linked_uuid "
			"ORDER BY m.structure_id, io.ord"),
			//After qet_cables and qet_wires, which it reads: one row per
			//core of each cable, whether or not it is on a wire
		QStringLiteral(
			"CREATE VIEW qet_cable_cores AS "
			"WITH RECURSIVE counter(i) AS (SELECT 0 UNION ALL SELECT i + 1 FROM counter WHERE i < 999), "
			"colour AS (SELECT cable_uuid, ord AS position, value AS name FROM cable_value "
				"WHERE section = 'cable/colors/color' AND name = '#text'), "
			"on_wire AS (SELECT i.cable_uuid, CAST(i.value AS INTEGER) AS position, w.value AS wire_uuid "
				"FROM cable_value i JOIN cable_value w ON w.cable_uuid = i.cable_uuid "
				"AND w.section = i.section AND w.ord = i.ord AND w.name = 'conductor' "
				"WHERE i.section = 'cable/core' AND i.name = 'index'), "
				//The cores marked as spares (#2043)
			"spare AS (SELECT DISTINCT cable_uuid, CAST(value AS INTEGER) AS position FROM cable_value "
				"WHERE section = 'cable/spare' AND name = 'index'), "
				//A wired core is no spare, whatever its mark says
			"wired AS (SELECT DISTINCT cable_uuid, CAST(value AS INTEGER) AS position FROM cable_value "
				"WHERE section = 'cable/core' AND name = 'index') "
			"SELECT k.structure_id, k.plant, k.location, k.designation, c.i AS position, "
			"COALESCE(o.name, CAST(c.i + 1 AS TEXT)) AS core, w.wire_number, w.section, w.colour, "
			"w.from_structure_id, w.from_terminal, w.to_structure_id, w.to_terminal, "
			"w.folio_number, w.folio, k.cable_uuid, w.wire_uuid, "
			"CASE WHEN p.position IS NULL OR r.position IS NOT NULL THEN 0 ELSE 1 END AS spare "
			"FROM qet_cables k JOIN counter c ON c.i < k.cores "
			"LEFT JOIN colour o ON o.cable_uuid = k.cable_uuid AND o.position = c.i "
			"LEFT JOIN spare p ON p.cable_uuid = k.cable_uuid AND p.position = c.i "
			"LEFT JOIN wired r ON r.cable_uuid = k.cable_uuid AND r.position = c.i "
			"LEFT JOIN on_wire d ON d.cable_uuid = k.cable_uuid AND d.position = c.i "
			"LEFT JOIN qet_wires w ON w.wire_uuid = d.wire_uuid "
			"ORDER BY k.structure_id, k.cable_uuid, c.i"),
			//After qet_devices and qet_folios, which it reads
		QStringLiteral(
			"CREATE VIEW qet_locations AS SELECT plant, location, ")
			+ levelsStructureIdSql(QStringLiteral("plant"), QStringLiteral("location"), QStringLiteral("NULL"),
								   QString(), QStringLiteral("higher_plant"), QStringLiteral("higher_location"))
			+ QStringLiteral(" AS structure_id, SUM(is_symbol) AS symbols, "
			"COUNT(DISTINCT folio_uuid) AS folios, MIN(folio_number) AS first_folio_number, "
			"COALESCE(higher_plant, '') AS higher_plant, "
			"COALESCE(higher_location, '') AS higher_location "
				//The == and ++ of the folio: a place under ==A1 and the
				//same place under ==A2 are two rows
				//A symbol's from qet_devices (its boxes', else its folio's)
			"FROM (SELECT COALESCE(plant, '') AS plant, COALESCE(location, '') AS location, "
			"folio_uuid, folio_number, 1 AS is_symbol, higher_plant, higher_location FROM qet_devices "
			"WHERE COALESCE(kind, '') NOT IN ('next_report', 'previous_report') "
			"UNION ALL SELECT COALESCE(f.plant, ''), COALESCE(f.location, ''), "
			"f.folio_uuid, f.folio_number, 0, "
			"COALESCE((SELECT LTRIM(TRIM(ft.value), '=') FROM folio_titleblock ft WHERE ft.diagram_uuid = f.folio_uuid "
				"AND ft.name = 'higher_plant'), ''), "
			"COALESCE((SELECT LTRIM(TRIM(ft.value), '+') FROM folio_titleblock ft WHERE ft.diagram_uuid = f.folio_uuid "
				"AND ft.name = 'higher_location'), '') FROM qet_folios f) "
			"GROUP BY plant, location, COALESCE(higher_plant, ''), COALESCE(higher_location, '') "
			"ORDER BY plant, location, higher_plant, higher_location"),
			//The project's revision history, one row each in its order
			//(RevisionList, saved as <revisions> in the project settings)
		QStringLiteral(
			"CREATE VIEW qet_revisions AS SELECT ord + 1 AS position, "
			"COALESCE(MAX(CASE WHEN name = 'revision' THEN value END), '') AS revision, "
			"COALESCE(MAX(CASE WHEN name = 'date' THEN value END), '') AS date, "
			"COALESCE(MAX(CASE WHEN name = 'description' THEN value END), '') AS description, "
			"COALESCE(MAX(CASE WHEN name = 'author' THEN value END), '') AS author, "
			"COALESCE(MAX(CASE WHEN name = 'approver' THEN value END), '') AS approver, "
				//The folios it changed, uuids separated by a space (#2069)
			"COALESCE(MAX(CASE WHEN name = 'folios' THEN value END), '') AS folios "
			"FROM project_setting WHERE section = 'revisions/revision' "
			"GROUP BY ord ORDER BY ord")
	};
	return views;
}

void projectDataBase::populateDiagramTable()
{
	QSqlQuery query_(m_data_base);
	query_.exec("DELETE FROM diagram");

		//The folios' own data: folios() builds nothing
	for (auto diagram : m_project->folios())
	{
		m_insert_diagram_query.bindValue(":uuid", diagram->uuid().toString());
		m_insert_diagram_query.bindValue(":pos", m_project->folioIndex(diagram)+1);
		if(!m_insert_diagram_query.exec()) {
			qDebug() << "projectDataBase::populateDiagramTable insert error : " << m_insert_diagram_query.lastError();
		}
	}
}

/**
	@brief allElementTypes
	Every ElementData::Type, i.e. no filtering at all.

	The element table used to be populated with only
	Simple|Terminal|Master|Thumbnail, which quietly made it "the elements a
	nomenclature cares about" rather than "the elements of the project".
	Anything else reading the table -- the wiring list, and terminal plans
	later -- then could not see slave elements (relay contacts) or report
	elements, which are ordinary conductor endpoints. The filter now lives in
	element_nomenclature_view, where it belongs; see createElementNomenclatureView().
*/
static ElementData::Types allElementTypes()
{
	return ElementData::Simple
		   | ElementData::NextReport
		   | ElementData::PreviousReport
		   | ElementData::Master
		   | ElementData::Slave
		   | ElementData::Terminal
		   | ElementData::Thumbnail
		   | ElementData::ConductorDefinition
		   | ElementData::Junction;
}

/**
	@brief projectDataBase::populateElementTable
	Populate the element table
*/
void projectDataBase::populateElementTable()
{
	m_moved_elements.clear();
	QSqlQuery query_(m_data_base);
	query_.exec("DELETE FROM element");

	for (auto diagram : m_project->folios())
	{
		if (m_kept_folios.contains(diagram)) {
			restoreKeptRows(QStringLiteral("element"), diagram, QStringLiteral("diagram_uuid = :folio"));
			continue;
		}
		insertFolioElementRows(diagram);
	}
}

/**
	@brief projectDataBase::insertFolioElementRows
	Insert the element rows of the built folio @p diagram
*/
void projectDataBase::insertFolioElementRows(Diagram *diagram)
{
	const ElementProvider ep(diagram);
	const auto elmt_vector = ep.find(allElementTypes());
		//Insert all values into the database
	for (const auto &elmt : elmt_vector)
	{
		bindElementValues(m_insert_elements_query, elmt, diagram);
		if (!m_insert_elements_query.exec()) {
			qDebug() << "projectDataBase::populateElementTable insert error : " << m_insert_elements_query.lastError();
		}
	}
}

/**
	@brief projectDataBase::populateElementInfoTable
	Populate the element info table from the symbol information store
	in the order of the element table.
	The label column is the label a symbol shows, which its folio's
	numbering decides: the symbol holding the uuid gives it.

	A project where several symbols share a uuid (F100) is read from its
	folios as before: the first symbol on them owns the row, and the store
	does not know which one that is.
*/
void projectDataBase::populateElementInfoTable()
{
	QSqlQuery query(m_data_base);
	query.exec(QStringLiteral("DELETE FROM element_info"));

	if (sharedElementUuids()) {
		populateElementInfoTableFromFolios();
		return;
	}

	QSqlQuery uuids(m_data_base);
	if (!uuids.exec(QStringLiteral("SELECT uuid FROM element ORDER BY rowid"))) {
		qDebug() << "projectDataBase::populateElementInfoTable select error : " << uuids.lastError();
		return;
	}
	while (uuids.next())
		insertElementInfoRow(uuids.value(0).toString());
}

/**
	@brief projectDataBase::sharedElementUuids
	@return true if several placed symbols share a uuid (F100)
*/
bool projectDataBase::sharedElementUuids() const
{
	for (auto it = m_placed_elements.constBegin() ; it != m_placed_elements.constEnd() ; ++it) {
		if (placedElementCount(it.key()) > 1) {
			return true;
		}
	}
	return false;
}

/**
	@brief projectDataBase::insertElementInfoRow
	Insert the element_info row of the symbol @p uuid_str, from the
	information store and the label the symbol holding it shows
*/
void projectDataBase::insertElementInfoRow(const QString &uuid_str)
{
	const QUuid uuid(uuid_str);
	Element *holder = otherHolder(uuid, nullptr);
	if (!holder) {
			//A symbol on a folio not built: its row as it was
		if (!m_kept_folios.isEmpty()) {
			QSqlQuery kept(m_data_base);
			kept.prepare(QStringLiteral("INSERT INTO element_info SELECT * FROM kept_element_info "
										"WHERE element_uuid = :uuid"));
			kept.bindValue(QStringLiteral(":uuid"), uuid_str);
			kept.exec();
		}
		return;
	}
	bindElementInfoValues(m_insert_element_info_query, uuid_str,
						  m_element_information.value(uuid), holder->actualLabel());
	if (!m_insert_element_info_query.exec()) {
		qDebug() << "projectDataBase::populateElementInfoTable insert error : " << m_insert_element_info_query.lastError();
	}
}

/**
	@brief projectDataBase::populateElementInfoTableFromFolios
	populateElementInfoTable() from the symbols on the folios
*/
void projectDataBase::populateElementInfoTableFromFolios()
{
	for (const auto &diagram : m_project->folios())
	{
			//A folio not built: its rows as they were
		if (m_kept_folios.contains(diagram)) {
			restoreKeptRows(QStringLiteral("element_info"), diagram,
							QStringLiteral("element_uuid IN (SELECT uuid FROM kept_element "
										   "WHERE diagram_uuid = :folio)"));
			continue;
		}
		const ElementProvider ep(diagram);
		for (const auto &elmt : ep.find(allElementTypes()))
		{
			bindElementInfoValues(m_insert_element_info_query, elmt);
			if (!m_insert_element_info_query.exec()) {
				qDebug() << "projectDataBase::populateElementInfoTable insert error : " << m_insert_element_info_query.lastError();
			}
		}
	}
}

/**
	@brief projectDataBase::elementInformation
	@return the stored information of the placed symbol @p element, empty
	if it has none
*/
DiagramContext projectDataBase::elementInformation(const QUuid &element) const
{
	return m_element_information.value(element);
}

bool projectDataBase::hasElementInformation(const QUuid &element) const
{
	return m_element_information.contains(element);
}

int projectDataBase::placedElementCount(const QUuid &element) const
{
		//Without values(), which makes a list: this is asked on every read
		//of a placed symbol's information.
	int n = 0;
	for (auto it = m_placed_elements.constFind(element) ;
		 it != m_placed_elements.constEnd() && it.key() == element ; ++it)
		if (it.value()) ++n;
	return n;
}

/**
	@brief projectDataBase::storeElementInformation
	Store @p information as the information of the placed symbol @p element,
	in the element_information table and the cache in front of it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeElementInformation(const QUuid &element, const DiagramContext &information)
{
	if (element.isNull()) return false;
	auto known = m_element_information.constFind(element);
	if (known != m_element_information.constEnd() && *known == information) return false;
	m_element_information.insert(element, information);

	const QString uuid = element.toString();
	m_store_remove_query.bindValue(QStringLiteral(":uuid"), uuid);
	if (!m_store_remove_query.exec()) {
		qDebug() << "projectDataBase::storeElementInformation remove error : " << m_store_remove_query.lastError();
	}
	QSqlQuery &insert = m_store_insert_query;
	int ord = 0;
	for (const QString &key : information.keys()) {
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":ord"), ord++);
		insert.bindValue(QStringLiteral(":name"), key);
		insert.bindValue(QStringLiteral(":value"), information.value(key).toString());
		insert.bindValue(QStringLiteral(":show"), information.keyMustShow(key) ? 1 : 0);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeElementInformation insert error : " << insert.lastError();
		}
	}
	return true;
}

/**
	@brief projectDataBase::elementInformationChanged
	The placed symbol @p element now has @p information: the store keeps
	it, and its element_info row follows (F106: a pasted symbol's label is
	erased or numbered after its row is written, by
	Element::setElementInformations(), which tells no table).
	A uuid other symbols share (F100) keeps the row of the first of them.
*/
void projectDataBase::elementInformationChanged(Element *element, const DiagramContext &information)
{
	if (!storeElementInformation(element->uuid(), information)) {
		return;
	}
	elementFoliosChanged(element);
	if (m_update_blocked || placedElementCount(element->uuid()) != 1) {
		return;
	}
	const auto hash = elementInfoToString(element);
	for (const auto &key : QETInformation::elementInfoKeys()) {
		m_update_element_query.bindValue(QStringLiteral(":") + key, hash.value(key));
	}
	m_update_element_query.bindValue(QStringLiteral(":uuid"), element->uuid().toString());
	if (!m_update_element_query.exec()) {
		qDebug() << "projectDataBase::elementInformationChanged update error : " << m_update_element_query.lastError();
	}
}

/**
	@brief projectDataBase::forgetElementInformation
	The symbol @p element is no longer placed: its stored information goes.
*/
void projectDataBase::forgetElementInformation(const QUuid &element)
{
	if (!m_element_information.remove(element)) return;
	m_store_remove_query.bindValue(QStringLiteral(":uuid"), element.toString());
	if (!m_store_remove_query.exec()) {
		qDebug() << "projectDataBase::forgetElementInformation error : " << m_store_remove_query.lastError();
	}
}

/**
	@brief projectDataBase::elementKindInformation
	@return the stored kind information of the symbol @p element, or an
	empty context if it holds none
*/
DiagramContext projectDataBase::elementKindInformation(const QUuid &element) const
{
	return m_element_kind_information.value(element);
}

/**
	@brief projectDataBase::storeElementKindInformation
	Store @p information as the kind information of the placed symbol
	@p element, in the element_kind_information table and the cache in
	front of it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeElementKindInformation(const QUuid &element, const DiagramContext &information)
{
	if (element.isNull()) return false;
	auto known = m_element_kind_information.constFind(element);
	if (known != m_element_kind_information.constEnd() && *known == information) return false;
	m_element_kind_information.insert(element, information);

	const QString uuid = element.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM element_kind_information WHERE element_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeElementKindInformation remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO element_kind_information (element_uuid, ord, name, value, show) "
			"VALUES (:uuid, :ord, :name, :value, :show)"));
	int ord = 0;
	for (const QString &key : information.keys()) {
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":ord"), ord++);
		insert.bindValue(QStringLiteral(":name"), key);
		insert.bindValue(QStringLiteral(":value"), information.value(key).toString());
		insert.bindValue(QStringLiteral(":show"), information.keyMustShow(key) ? 1 : 0);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeElementKindInformation insert error : " << insert.lastError();
		}
	}
	return true;
}

/**
	@brief projectDataBase::forgetElementKindInformation
	The symbol @p element is no longer placed: its stored kind information
	goes.
*/
void projectDataBase::forgetElementKindInformation(const QUuid &element)
{
	if (!m_element_kind_information.remove(element)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM element_kind_information WHERE element_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), element.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetElementKindInformation error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::elementPlacement
	@return the stored placement of the symbol @p element
*/
projectDataBase::ElementPlacement projectDataBase::elementPlacement(const QUuid &element) const
{
	return m_element_placements.value(element);
}

/**
	@brief projectDataBase::storeElementPlacement
	Store @p placement as the placement of the placed symbol @p element, in
	the element_placement table and the cache in front of it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeElementPlacement(const QUuid &element, const ElementPlacement &placement)
{
	if (element.isNull()) return false;
	auto known = m_element_placements.constFind(element);
	if (known != m_element_placements.constEnd() && *known == placement) return false;
	m_element_placements.insert(element, placement);

	const QString uuid = element.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM element_placement WHERE element_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeElementPlacement remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO element_placement (element_uuid, type, x, y, rotation, horizontal_mirror, vertical_mirror, z, "
			"centre_x, centre_y) VALUES (:uuid, :type, :x, :y, :rot, :hm, :vm, :z, :cx, :cy)"));
	insert.bindValue(QStringLiteral(":uuid"), uuid);
	insert.bindValue(QStringLiteral(":type"), placement.type);
	insert.bindValue(QStringLiteral(":x"), placement.x);
	insert.bindValue(QStringLiteral(":y"), placement.y);
	insert.bindValue(QStringLiteral(":rot"), placement.rotation);
	insert.bindValue(QStringLiteral(":hm"), placement.horizontal_mirror ? 1 : 0);
	insert.bindValue(QStringLiteral(":vm"), placement.vertical_mirror ? 1 : 0);
	insert.bindValue(QStringLiteral(":z"), placement.z);
	const QVariant no_centre(QMetaType::fromType<double>());
	insert.bindValue(QStringLiteral(":cx"), placement.centre ? QVariant(placement.centre->x()) : no_centre);
	insert.bindValue(QStringLiteral(":cy"), placement.centre ? QVariant(placement.centre->y()) : no_centre);
	if (!insert.exec()) {
		qDebug() << "projectDataBase::storeElementPlacement insert error : " << insert.lastError();
	}
	return true;
}

/**
	@brief projectDataBase::forgetElementPlacement
	The symbol @p element is no longer placed: its stored placement goes.
*/
void projectDataBase::forgetElementPlacement(const QUuid &element)
{
	if (!m_element_placements.remove(element)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM element_placement WHERE element_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), element.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetElementPlacement error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::sequence
	@return the stored sequential numbers of the symbol or wire @p item
*/
autonum::sequentialNumbers projectDataBase::sequence(const QUuid &item) const
{
	return m_sequences.value(item);
}

/**
	@brief projectDataBase::storeSequence
	Store @p numbers as the sequential numbers of the placed symbol or wire
	@p item, in the sequential_number table and the cache in front of it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeSequence(const QUuid &item, const autonum::sequentialNumbers &numbers)
{
	if (item.isNull()) return false;
	auto known = m_sequences.constFind(item);
	if (known != m_sequences.constEnd() && *known == numbers) return false;
	m_sequences.insert(item, numbers);

	const QString uuid = item.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM sequential_number WHERE item_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeSequence remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO sequential_number (item_uuid, part, ord, value) "
			"VALUES (:uuid, :part, :ord, :value)"));
	const QList<QPair<QString, const QStringList *>> parts = {
		{QStringLiteral("unit"), &numbers.unit},
		{QStringLiteral("wrap"), &numbers.wrap},
		{QStringLiteral("unit_folio"), &numbers.unit_folio},
		{QStringLiteral("ten"), &numbers.ten},
		{QStringLiteral("ten_folio"), &numbers.ten_folio},
		{QStringLiteral("hundred"), &numbers.hundred},
		{QStringLiteral("hundred_folio"), &numbers.hundred_folio},
		{QStringLiteral("alpha"), &numbers.alpha}};
	for (const auto &part : parts) {
		for (int i = 0 ; i < part.second->size() ; ++i) {
			insert.bindValue(QStringLiteral(":uuid"), uuid);
			insert.bindValue(QStringLiteral(":part"), part.first);
			insert.bindValue(QStringLiteral(":ord"), i);
			insert.bindValue(QStringLiteral(":value"), part.second->at(i));
			if (!insert.exec()) {
				qDebug() << "projectDataBase::storeSequence insert error : " << insert.lastError();
			}
		}
	}
	return true;
}

/**
	@brief projectDataBase::forgetSequence
	The symbol or wire @p item is no longer placed: its numbers go.
*/
void projectDataBase::forgetSequence(const QUuid &item)
{
	if (!m_sequences.remove(item)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM sequential_number WHERE item_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), item.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetSequence error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::placeElement
	@p element is now placed: its information is stored under its uuid.
*/
void projectDataBase::placeElement(Element *element)
{
	if (!m_placed_elements.contains(element->uuid(), element))
		m_placed_elements.insert(element->uuid(), element);
		//A copy not dropped yet: the store holds what its original has
	if (otherHolder(element->uuid(), element)) return;
		//The label the drawing shows, not the one the file stored under
		//a sheet numbering it had then: this is the copy the file and
		//the lists read, and it follows the sheet only when something
		//writes it back (@sa Element::refreshStoredLabel())
	element->refreshStoredLabel();
	storeElementInformation(element->uuid(), element->ownInformations());
	storeElementKindInformation(element->uuid(), element->ownKindInformations());
	storeElementPlacement(element->uuid(), element->ownPlacement());
	storeSequence(element->uuid(), element->sequenceStruct());
	queueElementTexts(element);
}

/**
	@brief projectDataBase::unplaceElement
	@p element no longer holds @p uuid. If another placed symbol still does
	(the original of a copy), the row is written again from it; otherwise
	it goes.
*/
void projectDataBase::unplaceElement(Element *element, const QUuid &uuid)
{
	m_placed_elements.remove(uuid, element);
	for (const QPointer<Element> &other : m_placed_elements.values(uuid)) {
		if (other) {
				//Its own copy: the store still holds this symbol's
			storeElementInformation(uuid, other->ownInformations());
			storeElementKindInformation(uuid, other->ownKindInformations());
			storeElementPlacement(uuid, other->ownPlacement());
			storeSequence(uuid, other->sequenceStruct());
			queueElementTexts(other);
			return;
		}
	}
	m_placed_elements.remove(uuid);
	forgetElementInformation(uuid);
	forgetElementKindInformation(uuid);
	forgetElementPlacement(uuid);
	forgetSequence(uuid);
	forgetElementTexts(uuid);
	forgetElementValues(uuid);
}

/**
	@brief projectDataBase::anotherItemHasUuidOf
	@return true if @p item is not the only placed one with its uuid
*/
bool projectDataBase::anotherItemHasUuidOf(QGraphicsItem *item) const
{
	QGraphicsObject *object = item ? item->toGraphicsObject() : nullptr;
	if (!object) return false;
	if (auto element = qobject_cast<Element *>(object))
		return placedElementCount(element->uuid()) > 1;
	if (auto conductor = qobject_cast<Conductor *>(object))
		return placedConductorCount(conductor->uuid()) > 1;

		//One of them wrote the rows, the others wait to (writeDrawingItem())
	const QUuid uuid = drawingItemUuid(object);
	if (uuid.isNull()) return false;
	QObject *owner = m_drawing_row_owner.value(uuid);
	if (owner && owner != object) return true;
	for (QObject *other : m_dirty_drawing_items)
		if (other != object && drawingItemUuid(other) == uuid) return true;
	return false;
}

/**
	@brief projectDataBase::elementUuidChanged
	The uuid of the placed symbol @p element changed from @p old_uuid (a
	paste or a folio copy renews it): its information and its element,
	element_info and link rows follow it. A copy is placed while it still
	carries its original's uuid, so its rows could not be written then
	(the uuid was taken): they are written now. The old uuid keeps its rows
	only if another symbol still holds it (F106).
*/
void projectDataBase::elementUuidChanged(Element *element, const QUuid &old_uuid)
{
	if (!m_placed_elements.contains(old_uuid, element) || old_uuid == element->uuid()) return;
	elementFoliosChanged(element);
	Element *other = otherHolder(old_uuid, element);
	unplaceElement(element, old_uuid);
	removeElementRows(old_uuid, !other);
	if (other) {
			//The old uuid's rows may have been written from this symbol
			//while both held it: write them again from the one keeping it.
		writeElementRows(other);
		queueLinks(other);
		for (Element *linked : other->linkedElements())
			queueLinks(linked);
		queueLinksNaming(old_uuid);
	}
	placeElement(element);
	writeElementRows(element);
		//Its wires' rows name their ends' symbols: write them again
		//(a pasted wire is placed before its symbols get their uuids).
	for (Conductor *conductor : element->conductors()) {
		if (placedConductorCount(conductor->uuid()) == 1) {
			removeConductorRow(conductor->uuid());
			writeConductorRow(conductor);
		}
	}
	queueLinks(element);
	for (Element *linked : element->linkedElements())
		queueLinks(linked);
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::otherHolder
	@return a placed symbol other than @p element holding @p uuid, or
	nullptr. Two hold one uuid while a copy is being placed, and for good
	in files several symbols share a uuid in (F100).
*/
Element *projectDataBase::otherHolder(const QUuid &uuid, const Element *element) const
{
	for (const QPointer<Element> &other : m_placed_elements.values(uuid))
		if (other && other != element) return other;
	return nullptr;
}

/**
	@brief projectDataBase::writeElementRows
	Write the element and element_info rows of @p element, a placed symbol.
	A uuid that already has rows keeps them: the first symbol to hold a
	uuid owns its rows, as in a full rebuild.

	Nothing is written while updates are blocked (a project being opened,
	a paste being read): the rebuild that ends them writes every row.
*/
void projectDataBase::writeElementRows(Element *element)
{
	if (m_update_blocked) {
		return;
	}
	bindElementValues(m_insert_elements_query, element, element->diagram());
	if (!m_insert_elements_query.exec()) {
		qDebug() << "projectDataBase::writeElementRows insert element error : " << m_insert_elements_query.lastError();
	}
	bindElementInfoValues(m_insert_element_info_query, element);
	if (!m_insert_element_info_query.exec()) {
		qDebug() << "projectDataBase::writeElementRows insert element info error : " << m_insert_element_info_query.lastError();
	}
}

/**
	@brief projectDataBase::removeElementRows
	Remove the element, element_info and link rows of @p uuid; nothing
	while updates are blocked, as writeElementRows().
*/
void projectDataBase::removeElementRows(const QUuid &uuid, bool links)
{
	if (m_update_blocked) {
		return;
	}
	const QString uuid_str = uuid.toString();
	m_remove_element_query.bindValue(QStringLiteral(":uuid"), uuid_str);
	if (!m_remove_element_query.exec()) {
		qDebug() << "projectDataBase::removeElementRows remove error : " << m_remove_element_query.lastError();
	}
	m_remove_element_info_query.bindValue(QStringLiteral(":uuid"), uuid_str);
	if (!m_remove_element_info_query.exec()) {
		qDebug() << "projectDataBase::removeElementRows remove element_info error : " << m_remove_element_info_query.lastError();
	}
		//Those of a symbol which keeps the uuid, and of its partners: one
		//on a folio not built could not write its own again
	if (!links) return;
	m_remove_links_query.bindValue(QStringLiteral(":uuid"), uuid_str);
	if (!m_remove_links_query.exec()) {
		qDebug() << "projectDataBase::removeElementRows remove link error : " << m_remove_links_query.lastError();
	}
}

/**
	@brief projectDataBase::elementInformationMismatches
	Compare the store with every placed symbol, both ways: a symbol whose
	information differs or is missing, and a stored row no symbol has.
*/
QStringList projectDataBase::elementInformationMismatches() const
{
	QStringList out;
	QSet<QUuid> placed;
	for (Diagram *diagram : m_project->diagrams()) {
		for (Element *element : diagram->elements()) {
			placed.insert(element->uuid());
				//A uuid several symbols share has one row and cannot agree
				//with them all; those symbols answer from their own copy.
			if (placedElementCount(element->uuid()) > 1)
				continue;
			if (!m_element_information.contains(element->uuid()))
				out << element->uuid().toString() + QStringLiteral(": not stored");
			else if (m_element_information.value(element->uuid()) != element->elementInformations())
				out << element->uuid().toString() + QStringLiteral(": differs");
		}
	}
	for (auto it = m_element_information.constBegin() ; it != m_element_information.constEnd() ; ++it)
		if (!placed.contains(it.key()))
			out << it.key().toString() + QStringLiteral(": stored, not placed");
	QSqlQuery rows(m_data_base);
	if (rows.exec(QStringLiteral("SELECT count(*) FROM element_information")) && rows.next()) {
		int expected = 0;
		for (const DiagramContext &dc : m_element_information) expected += int(dc.keys().size());
		if (rows.value(0).toInt() != expected)
			out << QStringLiteral("table holds %1 rows, the cache %2").arg(rows.value(0).toInt()).arg(expected);
	}
	return out;
}

/**
	@brief projectDataBase::folioTitleBlock
	@return the stored title block properties of the folio @p folio
*/
TitleBlockProperties projectDataBase::folioTitleBlock(const QUuid &folio) const
{
	return m_folio_titleblocks.value(folio);
}

/**
	@brief projectDataBase::storedFolioTitleBlock
	@return the stored title block properties of the folio @p folio, or
	nullptr; valid until the store next changes
*/
const TitleBlockProperties *projectDataBase::storedFolioTitleBlock(const QUuid &folio) const
{
	auto it = m_folio_titleblocks.constFind(folio);
	return it == m_folio_titleblocks.constEnd() ? nullptr : &it.value();
}

/**
	@brief projectDataBase::placedFolio
	@return the folio of the project holding @p folio, or nullptr
*/
Diagram *projectDataBase::placedFolio(const QUuid &folio) const
{
	return m_placed_folios.value(folio);
}

/**
	@brief projectDataBase::storeFolioTitleBlock
	Store @p properties as the title block of the folio @p folio, in the
	folio_titleblock table and the cache in front of it.
*/
void projectDataBase::storeFolioTitleBlock(const QUuid &folio, const TitleBlockProperties &properties)
{
	if (folio.isNull()) return;
	auto known = m_folio_titleblocks.find(folio);
	if (known != m_folio_titleblocks.end() && *known == properties) return;
	m_folio_titleblocks.insert(folio, properties);

	const QString uuid = folio.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM folio_titleblock WHERE diagram_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeFolioTitleBlock remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral("INSERT INTO folio_titleblock (diagram_uuid, ord, name, value, show) "
								  "VALUES (:uuid, :ord, :name, :value, :show)"));
	int ord = 0;
	auto row = [&](const QString &name, const QString &value, bool show) {
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":ord"), ord++);
		insert.bindValue(QStringLiteral(":name"), name);
		insert.bindValue(QStringLiteral(":value"), value);
		insert.bindValue(QStringLiteral(":show"), show ? 1 : 0);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeFolioTitleBlock insert error : " << insert.lastError();
		}
	};
	row(QStringLiteral("title"), properties.title, true);
	row(QStringLiteral("author"), properties.author, true);
	row(QStringLiteral("date"), properties.date.isValid()
			? properties.date.toString(Qt::ISODate) : QString(), true);
	row(QStringLiteral("filename"), properties.filename, true);
	row(QStringLiteral("plant"), properties.plant, true);
	row(QStringLiteral("locmach"), properties.locmach, true);
		//Only when set, so a project without folio groups stores the same
		//rows as before
	if (!properties.folio_group.isEmpty())
		row(QStringLiteral("folio_group"), properties.folio_group, true);
	if (!properties.folio_subgroup.isEmpty())
		row(QStringLiteral("folio_subgroup"), properties.folio_subgroup, true);
	if (!properties.higher_plant.isEmpty())
		row(QStringLiteral("higher_plant"), properties.higher_plant, true);
	if (!properties.higher_location.isEmpty())
		row(QStringLiteral("higher_location"), properties.higher_location, true);
	if (!properties.document_kind.isEmpty())
		row(QStringLiteral("document_kind"), properties.document_kind, true);
	row(QStringLiteral("indexrev"), properties.indexrev, true);
	row(QStringLiteral("version"), properties.version, true);
	row(QStringLiteral("folio"), properties.folio, true);
	row(QStringLiteral("auto_page_num"), properties.auto_page_num, true);
	row(QStringLiteral("template_name"), properties.template_name, true);
	row(QStringLiteral("display_at"), properties.display_at == Qt::RightEdge
			? QStringLiteral("right") : QStringLiteral("bottom"), true);
	for (const QString &key : properties.context.keys()) {
		row(QStringLiteral("custom:") + key, properties.context.value(key).toString(),
			properties.context.keyMustShow(key));
	}
}

/**
	@brief projectDataBase::storedFolioBorder
	@return the stored border properties of the folio @p folio, or nullptr;
	valid until the store next changes
*/
const BorderProperties *projectDataBase::storedFolioBorder(const QUuid &folio) const
{
	auto it = m_folio_borders.constFind(folio);
	return it == m_folio_borders.constEnd() ? nullptr : &it.value();
}

/**
	@brief projectDataBase::storeFolioBorder
	Store @p properties as the border of the folio @p folio, in the
	folio_border table and the cache in front of it.
*/
void projectDataBase::storeFolioBorder(const QUuid &folio, const BorderProperties &properties)
{
	if (folio.isNull()) return;
	auto known = m_folio_borders.find(folio);
	if (known != m_folio_borders.end() && *known == properties) return;
	m_folio_borders.insert(folio, properties);

	const QString uuid = folio.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM folio_border WHERE diagram_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeFolioBorder remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO folio_border (diagram_uuid, columns_count, columns_width, "
			"columns_header_height, display_columns, rows_count, rows_height, "
			"rows_header_width, display_rows) VALUES (:uuid, :cc, :cw, :chh, :dc, "
			":rc, :rh, :rhw, :dr)"));
	insert.bindValue(QStringLiteral(":uuid"), uuid);
	insert.bindValue(QStringLiteral(":cc"), properties.columns_count);
	insert.bindValue(QStringLiteral(":cw"), properties.columns_width);
	insert.bindValue(QStringLiteral(":chh"), properties.columns_header_height);
	insert.bindValue(QStringLiteral(":dc"), properties.display_columns ? 1 : 0);
	insert.bindValue(QStringLiteral(":rc"), properties.rows_count);
	insert.bindValue(QStringLiteral(":rh"), properties.rows_height);
	insert.bindValue(QStringLiteral(":rhw"), properties.rows_header_width);
	insert.bindValue(QStringLiteral(":dr"), properties.display_rows ? 1 : 0);
	if (!insert.exec()) {
		qDebug() << "projectDataBase::storeFolioBorder insert error : " << insert.lastError();
	}
}

/**
	@brief projectDataBase::storedFolioNumber
	@param index set to the stored folio index, when found
	@param total set to the stored folio total, when found
	@return whether the folio @p folio has a stored number
*/
bool projectDataBase::storedFolioNumber(const QUuid &folio, int *index, int *total) const
{
	auto it = m_folio_numbers.constFind(folio);
	if (it == m_folio_numbers.constEnd()) return false;
	if (index) *index = it.value().first;
	if (total) *total = it.value().second;
	return true;
}

/**
	@brief projectDataBase::storeFolioNumber
	Store @p index and @p total as the number of the folio @p folio, in
	the folio_number table and the cache in front of it.
*/
void projectDataBase::storeFolioNumber(const QUuid &folio, int index, int total)
{
	if (folio.isNull()) return;
	const QPair<int, int> value(index, total);
	auto known = m_folio_numbers.find(folio);
	if (known != m_folio_numbers.end() && *known == value) return;
	m_folio_numbers.insert(folio, value);

	const QString uuid = folio.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM folio_number WHERE diagram_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeFolioNumber remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO folio_number (diagram_uuid, folio_index, folio_total) "
			"VALUES (:uuid, :idx, :tot)"));
	insert.bindValue(QStringLiteral(":uuid"), uuid);
	insert.bindValue(QStringLiteral(":idx"), index);
	insert.bindValue(QStringLiteral(":tot"), total);
	if (!insert.exec()) {
		qDebug() << "projectDataBase::storeFolioNumber insert error : " << insert.lastError();
	}
}

/**
	@brief projectDataBase::xmlRows
	Append to @p rows one row per value of @p element, which sits at
	@p section, the @p ord th of its kind there. Attributes in name order
	(a QDomElement keeps no order of its own); a <property name="..."> child
	(a DiagramContext) gives one row named after it, with its show flag as
	"<name>#show"; any other child is a section of its own; an element
	with no attribute, child or text gives one empty "#text" row. The section of
	a child of a repeated item names which one it belongs to
	("layout/physical_terminal[2]/real_terminal"), so no two rows of
	different items look alike.
*/
void projectDataBase::xmlRows(const QDomElement &element, const QString &section, int ord,
							  QList<ProjectSetting> &rows)
{
	xmlRows(element, section, ord, section, rows);
}

/**
	@brief projectDataBase::xmlRows
	As above; @p children_section is what the sections of @p element's
	children start with: @p section, with "[ord]" when @p element repeats.
*/
void projectDataBase::xmlRows(const QDomElement &element, const QString &section, int ord,
							  const QString &children_section, QList<ProjectSetting> &rows)
{
	const QDomNamedNodeMap attributes = element.attributes();
	QStringList names;
	for (int i = 0 ; i < attributes.count() ; ++i)
		names << attributes.item(i).nodeName();
	names.sort();
	for (const QString &name : std::as_const(names))
		rows.append({section, ord, name, element.attribute(name)});

	auto isProperty = [](const QDomElement &child) {
		return child.tagName() == QLatin1String("property") && child.hasAttribute(QStringLiteral("name"));
	};
	QHash<QString, int> count;
	for (QDomElement child = element.firstChildElement() ; !child.isNull()
		 ; child = child.nextSiblingElement())
		if (!isProperty(child)) ++count[child.tagName()];

	QHash<QString, int> seen;
	bool has_child = false;
	for (QDomElement child = element.firstChildElement() ; !child.isNull()
		 ; child = child.nextSiblingElement()) {
		has_child = true;
		if (isProperty(child)) {
			const QString name = child.attribute(QStringLiteral("name"));
			rows.append({section, ord, name, child.text()});
			if (child.hasAttribute(QStringLiteral("show")))
				rows.append({section, ord, name + QStringLiteral("#show"),
							 child.attribute(QStringLiteral("show"))});
			continue;
		}
		const QString child_section = children_section + QLatin1Char('/') + child.tagName();
		const int child_ord = seen[child_section]++;
		const QString grandchildren_section = count.value(child.tagName()) > 1
				? child_section + QStringLiteral("[%1]").arg(child_ord) : child_section;
		xmlRows(child, child_section, child_ord, grandchildren_section, rows);
	}
	if (!has_child && !element.text().isEmpty())
		rows.append({section, ord, QStringLiteral("#text"), element.text()});
		//An element with nothing in it still is one, and reading it can
		//differ from reading none (an empty <text> of a symbol's text is
		//no text, a missing one the default "Text")
	else if (!has_child && names.isEmpty())
		rows.append({section, ord, QStringLiteral("#text"), QString()});
}

/**
	@brief projectDataBase::storeProjectSettings
	Store the project's settings written into @p settings (a <project>
	element: its attributes, then each child as a section of its own), in
	the project_setting table and the cache in front of it.
*/
void projectDataBase::storeProjectSettings(const QDomElement &settings)
{
	QList<ProjectSetting> rows;
	const QDomNamedNodeMap attributes = settings.attributes();
	QStringList names;
	for (int i = 0 ; i < attributes.count() ; ++i)
		names << attributes.item(i).nodeName();
	names.sort();
	for (const QString &name : std::as_const(names))
		rows.append({QStringLiteral("project"), 0, name, settings.attribute(name)});
	QHash<QString, int> seen;
	for (QDomElement child = settings.firstChildElement() ; !child.isNull()
		 ; child = child.nextSiblingElement())
		xmlRows(child, child.tagName(), seen[child.tagName()]++, rows);

	if (rows == m_project_settings) return;
	m_project_settings = rows;

	QSqlQuery remove(m_data_base);
	if (!remove.exec(QStringLiteral("DELETE FROM project_setting"))) {
		qDebug() << "projectDataBase::storeProjectSettings remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral("INSERT INTO project_setting (section, ord, name, value) "
								  "VALUES (:section, :ord, :name, :value)"));
	for (const ProjectSetting &row : std::as_const(rows)) {
		insert.bindValue(QStringLiteral(":section"), row.section);
		insert.bindValue(QStringLiteral(":ord"), row.ord);
		insert.bindValue(QStringLiteral(":name"), row.name);
		insert.bindValue(QStringLiteral(":value"), row.value);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeProjectSettings insert error : " << insert.lastError();
		}
	}
}

/**
	@brief projectDataBase::storeTerminalStrip
	Store what @p strip saves, in the terminal_strip_value table and the
	cache in front of it. Nothing is written if the rows are unchanged.
*/
void projectDataBase::storeTerminalStrip(TerminalStrip *strip)
{
	if (!strip) return;
	const QUuid uuid = strip->uuid();
	QDomDocument document;
	QList<ProjectSetting> rows;
	xmlRows(strip->toXml(document), strip->xmlTagName(), 0, rows);
	if (m_terminal_strip_rows.contains(uuid) && m_terminal_strip_rows.value(uuid) == rows) return;
	m_terminal_strip_rows.insert(uuid, rows);

	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM terminal_strip_value WHERE strip_uuid = :strip"));
	remove.bindValue(QStringLiteral(":strip"), uuid.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeTerminalStrip remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral("INSERT INTO terminal_strip_value (strip_uuid, section, ord, name, value) "
								  "VALUES (:strip, :section, :ord, :name, :value)"));
	for (const ProjectSetting &row : std::as_const(rows)) {
		insert.bindValue(QStringLiteral(":strip"), uuid.toString());
		insert.bindValue(QStringLiteral(":section"), row.section);
		insert.bindValue(QStringLiteral(":ord"), row.ord);
		insert.bindValue(QStringLiteral(":name"), row.name);
		insert.bindValue(QStringLiteral(":value"), row.value);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeTerminalStrip insert error : " << insert.lastError();
		}
	}
}

/**
	@brief projectDataBase::elementTextRowsOf
	@return the rows of the texts and text groups of the saved symbol
	@p element: one row per value of its <dynamic_texts> and <texts_groups>.
	One missing (a symbol saved by an older QElectroTech) reads as empty:
	a built symbol writes both (Element::ownTextsXml()).
*/
QList<projectDataBase::ProjectSetting> projectDataBase::elementTextRowsOf(const QDomElement &element)
{
	QList<ProjectSetting> rows;
	for (const QString &tag : {QStringLiteral("dynamic_texts"), QStringLiteral("texts_groups")}) {
		QDomElement texts = element.firstChildElement(tag);
		if (texts.isNull())
			texts = element.ownerDocument().createElement(tag);
		xmlRows(texts, tag, 0, rows);
	}
	return rows;
}

/**
	@brief projectDataBase::storeElementTexts
	Store @p rows as the texts of the placed symbol @p element, in the
	element_text_value table and the cache in front of it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeElementTexts(const QUuid &element, const QList<ProjectSetting> &rows)
{
	if (element.isNull()) return false;
	readElementTexts(element);
	auto known = m_element_texts.constFind(element);
	if (known != m_element_texts.constEnd() && *known == rows) return false;
	m_element_texts.insert(element, rows);

	const QString uuid = element.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM element_text_value WHERE element_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeElementTexts remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral("INSERT INTO element_text_value (element_uuid, section, ord, name, value) "
								  "VALUES (:uuid, :section, :ord, :name, :value)"));
	for (const ProjectSetting &row : rows) {
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":section"), row.section);
		insert.bindValue(QStringLiteral(":ord"), row.ord);
		insert.bindValue(QStringLiteral(":name"), row.name);
		insert.bindValue(QStringLiteral(":value"), row.value);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeElementTexts insert error : " << insert.lastError();
		}
	}
	return true;
}

/**
	@brief projectDataBase::forgetElementTexts
	The symbol @p element is no longer placed: its stored texts go.
*/
void projectDataBase::forgetElementTexts(const QUuid &element)
{
	readElementTexts(element);
	if (!m_element_texts.remove(element)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM element_text_value WHERE element_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), element.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetElementTexts error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::elementValueRowsOf
	@return the rows of what the saved symbol @p element holds that no
	other table does: its frozen label, whether it moves and its prefix, as
	Element::fromXml() reads them (a file that leaves one out gives the
	value it is read as), whether a T-junction is shown as a dot, then its
	<properties>, <plcMasterData>, <xrefDisplay> and <potentialSources>
*/
QList<projectDataBase::ProjectSetting> projectDataBase::elementValueRowsOf(const QDomElement &element)
{
	QList<ProjectSetting> rows;
	const QString section = QStringLiteral("element");
		//Attributes in name order, as xmlRows()
	rows.append({section, 0, QStringLiteral("freezeLabel"),
				 element.attribute(QStringLiteral("freezeLabel"), QStringLiteral("false")) == QLatin1String("false")
				 ? QStringLiteral("false") : QStringLiteral("true")});
	rows.append({section, 0, QStringLiteral("is_movable"),
				 QString::number(int(bool(element.attribute(QStringLiteral("is_movable"), QStringLiteral("1")).toInt())))});
		//Only a pair cross-reference has the row: the contact it shows
	if (!element.attribute(QStringLiteral("pairOf")).isEmpty())
		rows.append({section, 0, QStringLiteral("pairOf"), element.attribute(QStringLiteral("pairOf"))});
	rows.append({section, 0, QStringLiteral("prefix"), element.attribute(QStringLiteral("prefix"))});
		//Only a folio report linked as a star has the row
	if (element.attribute(QStringLiteral("reportStar")) == QLatin1String("true"))
		rows.append({section, 0, QStringLiteral("reportStar"), QStringLiteral("true")});
		//Only a symbol drawn bigger or smaller has the row
	if (element.hasAttribute(QStringLiteral("scale")))
		rows.append({section, 0, QStringLiteral("scale"), element.attribute(QStringLiteral("scale"))});
		//Only a T-junction shown as a dot has the row
	if (element.attribute(QStringLiteral("shownAsDot")) == QLatin1String("true"))
		rows.append({section, 0, QStringLiteral("shownAsDot"), QStringLiteral("true")});
	for (const QString &tag : {QStringLiteral("properties"), QStringLiteral("plcMasterData"),
							   QStringLiteral("xrefDisplay"), QStringLiteral("potentialSources"),
							   QStringLiteral("terminalLabels")}) {
		const QDomElement child = element.firstChildElement(tag);
		if (!child.isNull())
			xmlRows(child, tag, 0, rows);
	}
	return rows;
}

/**
	@brief projectDataBase::storeElementValues
	Store @p rows (elementValueRowsOf()) for the placed symbol @p element
	@return true if that changed what was stored
*/
bool projectDataBase::storeElementValues(const QUuid &element, const QList<ProjectSetting> &rows)
{
	return storeKeyedRows(QStringLiteral("element_value"), QStringLiteral("element_uuid"),
						  m_element_values, element, rows);
}

/**
	@brief projectDataBase::forgetElementValues
	The symbol @p element is no longer placed: its stored values go.
*/
void projectDataBase::forgetElementValues(const QUuid &element)
{
	forgetKeyedRows(QStringLiteral("element_value"), QStringLiteral("element_uuid"), m_element_values, element);
}

/**
	@brief projectDataBase::storeKeyedRows
	Store @p rows under @p key in @p table, whose key column is @p column,
	and in @p cache in front of it. Nothing is written if they are unchanged.
	@return true if that changed what was stored
*/
bool projectDataBase::storeKeyedRows(const QString &table, const QString &column,
									 QHash<QUuid, QList<ProjectSetting>> &cache,
									 const QUuid &key, const QList<ProjectSetting> &rows)
{
	if (key.isNull()) return false;
	auto known = cache.constFind(key);
	if (known != cache.constEnd() && *known == rows) return false;
	cache.insert(key, rows);

	const QString uuid = key.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM %1 WHERE %2 = :uuid").arg(table, column));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeKeyedRows" << table << "remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral("INSERT INTO %1 (%2, section, ord, name, value) "
								  "VALUES (:uuid, :section, :ord, :name, :value)").arg(table, column));
	for (const ProjectSetting &row : rows) {
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":section"), row.section);
		insert.bindValue(QStringLiteral(":ord"), row.ord);
		insert.bindValue(QStringLiteral(":name"), row.name);
		insert.bindValue(QStringLiteral(":value"), row.value);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeKeyedRows" << table << "insert error : " << insert.lastError();
		}
	}
	return true;
}

/**
	@brief projectDataBase::forgetKeyedRows
	The rows of @p key go from @p table and @p cache
*/
void projectDataBase::forgetKeyedRows(const QString &table, const QString &column,
									  QHash<QUuid, QList<ProjectSetting>> &cache, const QUuid &key)
{
	if (!cache.remove(key)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM %1 WHERE %2 = :uuid").arg(table, column));
	remove.bindValue(QStringLiteral(":uuid"), key.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetKeyedRows" << table << "error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::flushFolioValues
	Write the values (Diagram::ownValuesXml()) of every placed folio, and
	the symbols and wires it keeps as read (Diagram::keptXml()), when
	queueFolioValues() said one may have changed. Folios not built hold
	their values too: they are read with the folio's header.
*/
void projectDataBase::flushFolioValues()
{
	if (!m_folio_values_changed) return;
	m_folio_values_changed = false;
	const bool own_transaction = m_data_base.transaction();
	for (auto it = m_placed_folios.constBegin() ; it != m_placed_folios.constEnd() ; ++it) {
		if (!it.value()) continue;
		QDomDocument document;
		QList<ProjectSetting> rows;
		xmlRows(it.value()->ownValuesXml(document), QStringLiteral("diagram"), 0, rows);
		storeKeyedRows(QStringLiteral("folio_value"), QStringLiteral("diagram_uuid"), m_folio_values, it.key(), rows);
			//The symbols and wires it keeps as read, each whole. A folio not
			//built has read none yet: its rows (an adopted .qetdb's) stay
		if (!it.value()->isLoaded()) continue;
		QStringList kept;
		for (const QDomElement &item : it.value()->keptXml(document)) {
			QString text;
			QTextStream stream(&text);
			item.save(stream, -1);
			kept << text;
		}
		if (m_kept_items.value(it.key()) == kept) continue;
		m_kept_items.insert(it.key(), kept);
		QSqlQuery remove(m_data_base);
		remove.prepare(QStringLiteral("DELETE FROM kept_item WHERE diagram_uuid = :uuid"));
		remove.bindValue(QStringLiteral(":uuid"), it.key().toString());
		if (!remove.exec()) {
			qDebug() << "projectDataBase::flushFolioValues kept remove error : " << remove.lastError();
		}
		QSqlQuery insert(m_data_base);
		insert.prepare(QStringLiteral("INSERT INTO kept_item (diagram_uuid, ord, content) VALUES (:uuid, :ord, :content)"));
		for (int i = 0 ; i < kept.size() ; ++i) {
			insert.bindValue(QStringLiteral(":uuid"), it.key().toString());
			insert.bindValue(QStringLiteral(":ord"), i);
			insert.bindValue(QStringLiteral(":content"), kept.at(i));
			if (!insert.exec()) {
				qDebug() << "projectDataBase::flushFolioValues kept insert error : " << insert.lastError();
			}
		}
	}
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::flushCables
	Write every cable of the project whole (Cable::toXml(), its sections
	included), when queueCables() said one changed, and forget the rows of
	the cables gone.
*/
void projectDataBase::flushCables()
{
	if (!m_cables_changed || !m_project) return;
	m_cables_changed = false;
	const bool own_transaction = m_data_base.transaction();
	QSet<QUuid> now;
	for (Cable *cable : m_project->cables()) {
		QDomDocument document;
		QList<ProjectSetting> rows;
		xmlRows(cable->toXml(document), QStringLiteral("cable"), 0, rows);
		now.insert(cable->uuid());
		storeKeyedRows(QStringLiteral("cable_value"), QStringLiteral("cable_uuid"), m_cable_values, cable->uuid(), rows);
	}
	const QList<QUuid> stored = m_cable_values.keys();
	for (const QUuid &uuid : stored)
		if (!now.contains(uuid))
			forgetKeyedRows(QStringLiteral("cable_value"), QStringLiteral("cable_uuid"), m_cable_values, uuid);
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::flushCircuits
	Write every circuit type and instance of the project whole
	(CircuitType::toXml(), CircuitInstance::toXml()), when queueCircuits()
	said they changed, and forget the rows of those gone.
*/
void projectDataBase::flushCircuits()
{
	if (!m_circuits_changed || !m_project) return;
	m_circuits_changed = false;
	const bool own_transaction = m_data_base.transaction();
	QSet<QUuid> now;
	const CircuitSet &circuits = m_project->circuits();
	auto store = [&](const QUuid &uuid, const QDomElement &xml) {
		QList<ProjectSetting> rows;
		xmlRows(xml, QStringLiteral("circuit"), 0, rows);
		now.insert(uuid);
		storeKeyedRows(QStringLiteral("circuit_value"), QStringLiteral("circuit_uuid"), m_circuit_values, uuid, rows);
	};
	for (const CircuitType &type : circuits.types) {
		QDomDocument document;
		store(type.uuid, type.toXml(document));
	}
	for (const CircuitInstance &instance : circuits.instances) {
		QDomDocument document;
		store(instance.uuid, instance.toXml(document));
	}
	const QList<QUuid> stored = m_circuit_values.keys();
	for (const QUuid &uuid : stored)
		if (!now.contains(uuid))
			forgetKeyedRows(QStringLiteral("circuit_value"), QStringLiteral("circuit_uuid"), m_circuit_values, uuid);
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::createCircuitInstancesView
	qet_circuit_instances: one row per circuit instance -- its uuid, its
	designation, the name of its type, the value set it uses, the folio it
	is drawn on and the type's version it was drawn from -- read from the
	rows flushCircuits() writes. Not one of the public views yet: its
	columns may still change with the review of discussion #2207.
*/
void projectDataBase::createCircuitInstancesView()
{
	QSqlQuery query(m_data_base);
	if (!query.exec(QStringLiteral(
			"CREATE VIEW qet_circuit_instances AS "
			"WITH c AS (SELECT circuit_uuid, "
				"MAX(CASE WHEN name = 'kind' THEN value END) AS kind, "
				"MAX(CASE WHEN name = 'name' THEN value END) AS name, "
				"MAX(CASE WHEN name = 'type' THEN value END) AS type, "
				"MAX(CASE WHEN name = 'version' THEN value END) AS version, "
				"MAX(CASE WHEN name = 'valueset' THEN value END) AS value_set, "
				"MAX(CASE WHEN name = 'designation' THEN value END) AS designation, "
				"MAX(CASE WHEN name = 'folio' THEN value END) AS folio "
				"FROM circuit_value WHERE section = 'circuit' GROUP BY circuit_uuid) "
			"SELECT i.circuit_uuid AS instance_uuid, COALESCE(i.designation, '') AS designation, "
			"COALESCE(t.name, '') AS type_name, COALESCE(i.value_set, '') AS value_set, "
			"f.folio_number AS folio_number, i.folio AS folio_uuid, i.type AS type_uuid, "
			"CAST(i.version AS INTEGER) AS type_version, CAST(t.version AS INTEGER) AS current_type_version "
			"FROM c i LEFT JOIN c t ON t.circuit_uuid = i.type AND t.kind = 'type' "
			"LEFT JOIN qet_folios f ON f.folio_uuid = i.folio "
			"WHERE i.kind = 'instance' ORDER BY f.folio_number, i.designation"))) {
		qDebug() << "qet_circuit_instances view : " << query.lastError();
	}
}

/**
	@brief projectDataBase::flushBridges
	Write every bridge of the project whole (Bridge::toXml(), its terminals
	and sections included), when queueBridges() said one changed, and
	forget the rows of the bridges gone.
*/
void projectDataBase::flushBridges()
{
	if (!m_bridges_changed || !m_project) return;
	m_bridges_changed = false;
	const bool own_transaction = m_data_base.transaction();
	QSet<QUuid> now;
	for (Bridge *bridge : m_project->bridges()) {
		QDomDocument document;
		QList<ProjectSetting> rows;
		xmlRows(bridge->toXml(document), Bridge::xmlTagName(), 0, rows);
		now.insert(bridge->uuid());
		storeKeyedRows(QStringLiteral("bridge_value"), QStringLiteral("bridge_uuid"), m_bridge_values, bridge->uuid(), rows);
	}
	const QList<QUuid> stored = m_bridge_values.keys();
	for (const QUuid &uuid : stored)
		if (!now.contains(uuid))
			forgetKeyedRows(QStringLiteral("bridge_value"), QStringLiteral("bridge_uuid"), m_bridge_values, uuid);
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::forgetTerminalStrip
	Drop the rows of the strip @p strip (it left the project).
*/
void projectDataBase::forgetTerminalStrip(const QUuid &strip)
{
	if (!m_terminal_strip_rows.remove(strip)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM terminal_strip_value WHERE strip_uuid = :strip"));
	remove.bindValue(QStringLiteral(":strip"), strip.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetTerminalStrip remove error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::drawingItemRows
	@return the stored rows of the drawn item @p item, none if unknown
*/
QList<projectDataBase::ProjectSetting> projectDataBase::drawingItemRows(const QUuid &item) const
{
	return m_drawn_items.value(item).rows;
}

/**
	@brief projectDataBase::storeDrawingItem
	Store the drawn item @p item of the folio @p folio, as the element
	@p xml (what its toXml() writes, or what the file holds for it), in the
	drawing_item table and the cache in front of it. Nothing changes when
	the rows are the ones already stored.
	@return true if that changed what was stored
*/
bool projectDataBase::storeDrawingItem(const QUuid &item, const QUuid &folio, const QDomElement &xml)
{
	if (item.isNull() || folio.isNull() || xml.isNull()) return false;
	return storeDrawnRows(item, drawnItemOf(folio, xml));
}

/**
	@brief projectDataBase::drawnItemOf
	The rows of the drawn item @p xml of the folio @p folio. A picture's
	bytes are not rows: they are @p picture, or when that is empty the
	base64 text its element starts with, read as Diagram::fromXml() reads it
	(the first text node, not QDomElement::text(), which would add the
	text of every child). The text, and the file name a .qetz keeps in its
	place, give way to one row, "#blob", holding the SHA-256 of the bytes.
*/
projectDataBase::DrawnItem projectDataBase::drawnItemOf(const QUuid &folio, const QDomElement &xml,
														 const QByteArray &picture)
{
	DrawnItem drawn;
	drawn.folio = folio;
	drawn.kind = xml.tagName();
	if (drawn.kind != QLatin1String("image")) {
		xmlRows(xml, drawn.kind, 0, drawn.rows);
		return drawn;
	}

	QDomElement copy = xml.cloneNode(true).toElement();
	drawn.picture = picture;
	if (!QetContainer::pictureFile(copy).isEmpty())
		QetContainer::inlinePicture(copy, picture);
	const QDomNode first = copy.firstChild();
	if (first.isText()) {
		if (drawn.picture.isEmpty())
			drawn.picture = QByteArray::fromBase64(first.toText().data().toLatin1());
		copy.removeChild(first);
	}
	xmlRows(copy, drawn.kind, 0, drawn.rows);
	if (!drawn.picture.isEmpty())
		drawn.rows.append({drawn.kind, 0, QStringLiteral("#blob"),
						   QString::fromLatin1(QCryptographicHash::hash(drawn.picture, QCryptographicHash::Sha256).toHex())});
	return drawn;
}

/// The SHA-256 a picture's rows name, none for any other item
static QString blobOfRows(const QList<projectDataBase::ProjectSetting> &rows);

/**
	@brief projectDataBase::recountBlobs
	How many drawn items name each picture, from m_drawn_items
	(loadCaches())
*/
void projectDataBase::recountBlobs()
{
	m_blob_refs.clear();
	for (const DrawnItem &drawn : std::as_const(m_drawn_items)) {
		const QString blob = blobOfRows(drawn.rows);
		if (!blob.isEmpty()) ++m_blob_refs[blob];
	}
}

static QString blobOfRows(const QList<projectDataBase::ProjectSetting> &rows)
{
	for (const auto &row : rows)
		if (row.name == QLatin1String("#blob")) return row.value;
	return QString();
}

/**
	@brief projectDataBase::storeDrawnRows
	The rows of storeDrawingItem(), already made.
*/
bool projectDataBase::storeDrawnRows(const QUuid &item, const DrawnItem &drawn)
{
	const QUuid folio = drawn.folio;
	auto known = m_drawn_items.constFind(item);
	if (known != m_drawn_items.constEnd() && known->folio == drawn.folio
		&& known->kind == drawn.kind && known->rows == drawn.rows) return false;
	const QString old_blob = known == m_drawn_items.constEnd() ? QString() : blobOfRows(known->rows);
	DrawnItem kept = drawn;
	kept.picture.clear();
		//Rewritten, an item keeps its place
	kept.seq = known == m_drawn_items.constEnd() ? ++m_drawn_seq : known->seq;
	m_drawn_items.insert(item, kept);

	const QString uuid = item.toString();
	const bool own_transaction = m_data_base.transaction();
		//The new picture first, so that one kept as it is is never removed
	const QString new_blob = blobOfRows(drawn.rows);
	if (!new_blob.isEmpty() && ++m_blob_refs[new_blob] == 1) {
		QSqlQuery blob(m_data_base);
		blob.prepare(QStringLiteral("INSERT OR REPLACE INTO blob (hash, media_type, bytes) "
									"VALUES (:hash, 'image/png', :bytes)"));
		blob.bindValue(QStringLiteral(":hash"), new_blob);
		blob.bindValue(QStringLiteral(":bytes"), drawn.picture);
		if (!blob.exec()) {
			qDebug() << "projectDataBase::storeDrawingItem blob error : " << blob.lastError();
		}
	}
	releaseBlob(old_blob);
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM drawing_item WHERE item_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeDrawingItem remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO drawing_item (item_uuid, folio_uuid, kind, section, ord, name, value, seq) "
			"VALUES (:uuid, :folio, :kind, :section, :ord, :name, :value, :seq)"));
	for (const ProjectSetting &row : std::as_const(drawn.rows)) {
		insert.bindValue(QStringLiteral(":seq"), kept.seq);
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":folio"), folio.toString());
		insert.bindValue(QStringLiteral(":kind"), drawn.kind);
		insert.bindValue(QStringLiteral(":section"), row.section);
		insert.bindValue(QStringLiteral(":ord"), row.ord);
		insert.bindValue(QStringLiteral(":name"), row.name);
		insert.bindValue(QStringLiteral(":value"), row.value);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeDrawingItem insert error : " << insert.lastError();
		}
	}
	if (own_transaction) m_data_base.commit();
	return true;
}

/**
	@brief projectDataBase::releaseBlob
	One item less names the picture @p hash: the last one takes it along.
*/
void projectDataBase::releaseBlob(const QString &hash)
{
	if (hash.isEmpty()) return;
	auto refs = m_blob_refs.find(hash);
	if (refs == m_blob_refs.end() || --*refs > 0) return;
	m_blob_refs.erase(refs);
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM blob WHERE hash = :hash"));
	remove.bindValue(QStringLiteral(":hash"), hash);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::releaseBlob error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::forgetDrawingItemRows
	No drawn item holds @p item any more: its rows go.
*/
void projectDataBase::forgetDrawingItemRows(const QUuid &item)
{
	const auto known = m_drawn_items.constFind(item);
	if (known == m_drawn_items.constEnd()) return;
	const QString blob = blobOfRows(known->rows);
	m_drawn_items.erase(known);
	releaseBlob(blob);
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM drawing_item WHERE item_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), item.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetDrawingItemRows error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::placeFolio
	@p folio is now a folio of the project: its title block and border are
	stored under its uuid.
*/
void projectDataBase::placeFolio(Diagram *folio)
{
	m_placed_folios.insert(folio->uuid(), folio);
	storeFolioTitleBlock(folio->uuid(), folio->border_and_titleblock.localTitleBlock());
	storeFolioBorder(folio->uuid(), folio->border_and_titleblock.exportBorder());
	queueFolioValues();
}

/**
	@brief projectDataBase::unplaceFolio
	@p folio no longer holds @p uuid (it was removed, or its uuid changed):
	the title block and border stored under it go.
*/
void projectDataBase::unplaceFolio(Diagram *folio, const QUuid &uuid)
{
	if (m_placed_folios.value(uuid) != folio) return;
	m_placed_folios.remove(uuid);
	storeForeignBlocks(uuid.toString(), {});
	if (m_kept_items.remove(uuid)) {
		QSqlQuery remove_kept(m_data_base);
		remove_kept.prepare(QStringLiteral("DELETE FROM kept_item WHERE diagram_uuid = :uuid"));
		remove_kept.bindValue(QStringLiteral(":uuid"), uuid.toString());
		if (!remove_kept.exec()) {
			qDebug() << "projectDataBase::unplaceFolio kept error : " << remove_kept.lastError();
		}
	}
	forgetKeyedRows(QStringLiteral("folio_value"), QStringLiteral("diagram_uuid"), m_folio_values, uuid);
	m_folio_titleblocks.remove(uuid);
	m_folio_borders.remove(uuid);
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM folio_titleblock WHERE diagram_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::unplaceFolio error : " << remove.lastError();
	}
	QSqlQuery remove_border(m_data_base);
	remove_border.prepare(QStringLiteral("DELETE FROM folio_border WHERE diagram_uuid = :uuid"));
	remove_border.bindValue(QStringLiteral(":uuid"), uuid.toString());
	if (!remove_border.exec()) {
		qDebug() << "projectDataBase::unplaceFolio border error : " << remove_border.lastError();
	}
	m_folio_numbers.remove(uuid);
	QSqlQuery remove_number(m_data_base);
	remove_number.prepare(QStringLiteral("DELETE FROM folio_number WHERE diagram_uuid = :uuid"));
	remove_number.bindValue(QStringLiteral(":uuid"), uuid.toString());
	if (!remove_number.exec()) {
		qDebug() << "projectDataBase::unplaceFolio number error : " << remove_number.lastError();
	}
}

/**
	@brief projectDataBase::folioUuidChanged
	The uuid of the placed folio @p folio changed from @p old_uuid: its
	stored title block follows it.
*/
void projectDataBase::folioUuidChanged(Diagram *folio, const QUuid &old_uuid)
{
	if (old_uuid == folio->uuid() || m_placed_folios.value(old_uuid) != folio) return;
	unplaceFolio(folio, old_uuid);
	placeFolio(folio);
}

/**
	@brief projectDataBase::folioTitleBlockMismatches
	Compare the store with every folio's own title block, both ways.
*/
QStringList projectDataBase::folioTitleBlockMismatches() const
{
	QStringList out;
	QSet<QUuid> folios;
	for (Diagram *diagram : m_project->diagrams()) {
		folios.insert(diagram->uuid());
		if (m_placed_folios.value(diagram->uuid()) != diagram)
			out << diagram->uuid().toString() + QStringLiteral(": not stored");
		else if (TitleBlockProperties(m_folio_titleblocks.value(diagram->uuid()))
				 != diagram->border_and_titleblock.localTitleBlock())
			out << diagram->uuid().toString() + QStringLiteral(": differs");
	}
	for (auto it = m_folio_titleblocks.constBegin() ; it != m_folio_titleblocks.constEnd() ; ++it)
		if (!folios.contains(it.key()))
			out << it.key().toString() + QStringLiteral(": stored, not a folio");
	return out;
}

/**
	@brief projectDataBase::conductorProperties
	@return the stored properties of the placed wire @p conductor
*/
ConductorProperties projectDataBase::conductorProperties(const QUuid &conductor) const
{
	return m_conductor_properties.value(conductor);
}

bool projectDataBase::hasConductorProperties(const QUuid &conductor) const
{
	return m_conductor_properties.contains(conductor);
}

int projectDataBase::placedConductorCount(const QUuid &conductor) const
{
		//Without values(), as placedElementCount()
	int n = 0;
	for (auto it = m_placed_conductors.constFind(conductor) ;
		 it != m_placed_conductors.constEnd() && it.key() == conductor ; ++it)
		if (it.value()) ++n;
	return n;
}

/**
	@brief projectDataBase::storeConductorProperties
	Store @p properties as the properties of the placed wire @p conductor,
	in the conductor_properties table -- the attributes a saved wire
	carries -- and the cache in front of it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeConductorProperties(const QUuid &conductor, const ConductorProperties &properties)
{
	if (conductor.isNull()) return false;
	auto known = m_conductor_properties.constFind(conductor);
	if (known != m_conductor_properties.constEnd() && *known == properties) return false;
	m_conductor_properties.insert(conductor, properties);
		//The rows are written by the next flushConductorProperties(): a
		//folio inserted or removed renumbers the wires of every folio after
		//it, one change each, and nothing reads them in between.
	m_dirty_conductor_properties.insert(conductor);
	return true;
}

/**
	@brief projectDataBase::conductorLayout
	@return the stored layout of the wire @p conductor
*/
projectDataBase::ConductorLayout projectDataBase::conductorLayout(const QUuid &conductor) const
{
	return m_conductor_layouts.value(conductor);
}

/**
	@brief projectDataBase::storeConductorLayout
	Store @p layout as the layout of the wire @p conductor, in the
	conductor_layout table and the cache in front of it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeConductorLayout(const QUuid &conductor, const ConductorLayout &layout)
{
	if (conductor.isNull()) return false;
	auto known = m_conductor_layouts.constFind(conductor);
	if (known != m_conductor_layouts.constEnd() && *known == layout) return false;
	m_conductor_layouts.insert(conductor, layout);

	const QString uuid = conductor.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM conductor_layout WHERE conductor_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeConductorLayout remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO conductor_layout (conductor_uuid, x, y, freeze_label, text_x, text_y, text_rotation) "
			"VALUES (:uuid, :x, :y, :freeze, :tx, :ty, :rot)"));
	insert.bindValue(QStringLiteral(":uuid"), uuid);
	insert.bindValue(QStringLiteral(":x"), layout.x);
	insert.bindValue(QStringLiteral(":y"), layout.y);
	insert.bindValue(QStringLiteral(":freeze"), layout.freeze_label ? 1 : 0);
	insert.bindValue(QStringLiteral(":tx"), layout.text_pos ? QVariant(layout.text_pos->x()) : QVariant(QMetaType(QMetaType::Double)));
	insert.bindValue(QStringLiteral(":ty"), layout.text_pos ? QVariant(layout.text_pos->y()) : QVariant(QMetaType(QMetaType::Double)));
	insert.bindValue(QStringLiteral(":rot"), layout.text_rotation ? QVariant(*layout.text_rotation) : QVariant(QMetaType(QMetaType::Double)));
	if (!insert.exec()) {
		qDebug() << "projectDataBase::storeConductorLayout insert error : " << insert.lastError();
	}
	return true;
}

/**
	@brief projectDataBase::forgetConductorLayout
	No wire holds @p conductor any more: its layout goes.
*/
void projectDataBase::forgetConductorLayout(const QUuid &conductor)
{
	if (!m_conductor_layouts.remove(conductor)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM conductor_layout WHERE conductor_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), conductor.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetConductorLayout error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::conductorPath
	@return the stored segments of the wire @p conductor; none if it was not
	reshaped
*/
ConductorPath projectDataBase::conductorPath(const QUuid &conductor) const
{
	return m_conductor_paths.value(conductor);
}

/**
	@brief projectDataBase::storeConductorPath
	Store @p path as the segments of the wire @p conductor, in the
	conductor_path table and the cache in front of it. An empty @p path
	stores nothing.
	@return true if that changed what was stored
*/
bool projectDataBase::storeConductorPath(const QUuid &conductor, const ConductorPath &path)
{
	if (conductor.isNull()) return false;
	auto known = m_conductor_paths.constFind(conductor);
	if (known == m_conductor_paths.constEnd() ? path.isEmpty() : *known == path) return false;
	if (path.isEmpty()) {
		forgetConductorPath(conductor);
		return true;
	}
	m_conductor_paths.insert(conductor, path);

	const QString uuid = conductor.toString();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM conductor_path WHERE conductor_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), uuid);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeConductorPath remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO conductor_path (conductor_uuid, ord, horizontal, length) "
			"VALUES (:uuid, :ord, :horizontal, :length)"));
	for (int i = 0 ; i < path.size() ; ++i) {
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":ord"), i);
		insert.bindValue(QStringLiteral(":horizontal"), path.at(i).horizontal ? 1 : 0);
		insert.bindValue(QStringLiteral(":length"), path.at(i).length);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeConductorPath insert error : " << insert.lastError();
		}
	}
	return true;
}

/**
	@brief projectDataBase::forgetConductorPath
	No wire holds @p conductor any more, or it is not reshaped: its segments go.
*/
void projectDataBase::forgetConductorPath(const QUuid &conductor)
{
	if (!m_conductor_paths.remove(conductor)) return;
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM conductor_path WHERE conductor_uuid = :uuid"));
	remove.bindValue(QStringLiteral(":uuid"), conductor.toString());
	if (!remove.exec()) {
		qDebug() << "projectDataBase::forgetConductorPath error : " << remove.lastError();
	}
}

/**
	@brief projectDataBase::conductorRouted
	@return the saved path of the wire @p conductor, routed automatically;
	empty if none is saved
*/
ConductorRoutedPath projectDataBase::conductorRouted(const QUuid &conductor) const
{
	return m_conductor_routed.value(conductor);
}

/**
	@brief projectDataBase::storeConductorRouted
	Store @p routed as the saved path of the wire @p conductor, in the
	conductor_routed and conductor_routed_segment tables and the cache in
	front of them. An empty @p routed forgets it.
	@return true if that changed what was stored
*/
bool projectDataBase::storeConductorRouted(const QUuid &conductor, const ConductorRoutedPath &routed)
{
	if (conductor.isNull()) return false;
	auto known = m_conductor_routed.constFind(conductor);
	if (known == m_conductor_routed.constEnd() ? routed.isEmpty() : *known == routed) return false;
	if (routed.isEmpty()) {
		forgetConductorRouted(conductor);
		return true;
	}
	m_conductor_routed.insert(conductor, routed);

	const QString uuid = conductor.toString();
	for (const QString &table : {QStringLiteral("conductor_routed"), QStringLiteral("conductor_routed_segment")}) {
		QSqlQuery remove(m_data_base);
		remove.prepare(QStringLiteral("DELETE FROM %1 WHERE conductor_uuid = :uuid").arg(table));
		remove.bindValue(QStringLiteral(":uuid"), uuid);
		if (!remove.exec()) {
			qDebug() << "projectDataBase::storeConductorRouted remove error : " << remove.lastError();
		}
	}
	QSqlQuery ends(m_data_base);
	ends.prepare(QStringLiteral(
			"INSERT INTO conductor_routed (conductor_uuid, x1, y1, o1, x2, y2, o2) "
			"VALUES (:uuid, :x1, :y1, :o1, :x2, :y2, :o2)"));
	ends.bindValue(QStringLiteral(":uuid"), uuid);
	ends.bindValue(QStringLiteral(":x1"), routed.x1);
	ends.bindValue(QStringLiteral(":y1"), routed.y1);
	ends.bindValue(QStringLiteral(":o1"), routed.o1);
	ends.bindValue(QStringLiteral(":x2"), routed.x2);
	ends.bindValue(QStringLiteral(":y2"), routed.y2);
	ends.bindValue(QStringLiteral(":o2"), routed.o2);
	if (!ends.exec()) {
		qDebug() << "projectDataBase::storeConductorRouted insert error : " << ends.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral(
			"INSERT INTO conductor_routed_segment (conductor_uuid, ord, horizontal, length) "
			"VALUES (:uuid, :ord, :horizontal, :length)"));
	for (int i = 0 ; i < routed.segments.size() ; ++i) {
		insert.bindValue(QStringLiteral(":uuid"), uuid);
		insert.bindValue(QStringLiteral(":ord"), i);
		insert.bindValue(QStringLiteral(":horizontal"), routed.segments.at(i).horizontal ? 1 : 0);
		insert.bindValue(QStringLiteral(":length"), routed.segments.at(i).length);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeConductorRouted insert error : " << insert.lastError();
		}
	}
	return true;
}

/**
	@brief projectDataBase::forgetAllConductorRouted
	The project no longer keeps wire shapes: every saved path goes, built
	folio or not.
*/
void projectDataBase::forgetAllConductorRouted()
{
	m_conductor_routed.clear();
	QSqlQuery remove(m_data_base);
	for (const QString &table : {QStringLiteral("conductor_routed"), QStringLiteral("conductor_routed_segment")}) {
		if (!remove.exec(QStringLiteral("DELETE FROM %1").arg(table))) {
			qDebug() << "projectDataBase::forgetAllConductorRouted error : " << remove.lastError();
		}
	}
}

/**
	@brief projectDataBase::storeWirePaths
	Store the path rows of every wire of @p conductors again
	(Conductor::storePath()), in one transaction unless one is open.
*/
void projectDataBase::storeWirePaths(const QList<Conductor *> &conductors)
{
	const bool own_transaction = m_data_base.transaction();
	for (Conductor *conductor : conductors) {
		conductor->storePath();
	}
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::forgetConductorRouted
	No wire holds @p conductor any more, or it has no saved path: its rows go.
*/
void projectDataBase::forgetConductorRouted(const QUuid &conductor)
{
	if (!m_conductor_routed.remove(conductor)) return;
	for (const QString &table : {QStringLiteral("conductor_routed"), QStringLiteral("conductor_routed_segment")}) {
		QSqlQuery remove(m_data_base);
		remove.prepare(QStringLiteral("DELETE FROM %1 WHERE conductor_uuid = :uuid").arg(table));
		remove.bindValue(QStringLiteral(":uuid"), conductor.toString());
		if (!remove.exec()) {
			qDebug() << "projectDataBase::forgetConductorRouted error : " << remove.lastError();
		}
	}
}

/**
	@brief projectDataBase::flushConductorProperties
	Write the conductor_properties rows of every wire changed since the last
	flush; only the attributes that changed.
*/
void projectDataBase::flushConductorProperties()
{
	if (m_dirty_conductor_properties.isEmpty()) {
		return;
	}
	const QSet<QUuid> dirty = m_dirty_conductor_properties;
	m_dirty_conductor_properties.clear();
	const bool own_transaction = m_data_base.transaction();
	for (const QUuid &conductor : dirty)
	{
		const QString uuid = conductor.toString();
		QHash<QString, QString> attributes;
		auto known = m_conductor_properties.constFind(conductor);
		if (known != m_conductor_properties.constEnd()) {
			for (const auto &attribute : known->attributes())
				attributes.insert(attribute.first, attribute.second);
		}
		QHash<QString, QString> &rows = m_conductor_attributes[conductor];
		for (auto it = rows.constBegin() ; it != rows.constEnd() ; ++it) {
			if (attributes.contains(it.key())) continue;
			m_conductor_property_remove_query.bindValue(QStringLiteral(":uuid"), uuid);
			m_conductor_property_remove_query.bindValue(QStringLiteral(":name"), it.key());
			if (!m_conductor_property_remove_query.exec()) {
				qDebug() << "projectDataBase::flushConductorProperties remove error : " << m_conductor_property_remove_query.lastError();
			}
		}
		for (auto it = attributes.constBegin() ; it != attributes.constEnd() ; ++it) {
			auto row = rows.constFind(it.key());
			if (row != rows.constEnd() && *row == it.value()) continue;
			m_conductor_properties_insert_query.bindValue(QStringLiteral(":uuid"), uuid);
			m_conductor_properties_insert_query.bindValue(QStringLiteral(":name"), it.key());
			m_conductor_properties_insert_query.bindValue(QStringLiteral(":value"), it.value());
			if (!m_conductor_properties_insert_query.exec()) {
				qDebug() << "projectDataBase::flushConductorProperties insert error : " << m_conductor_properties_insert_query.lastError();
			}
		}
		if (attributes.isEmpty())
			m_conductor_attributes.remove(conductor);
		else
			rows = attributes;

			//The conductor row's text, if the row is this wire's alone
		if (known != m_conductor_properties.constEnd() && !m_update_blocked
			&& placedConductorCount(conductor) == 1) {
			m_update_conductor_query.bindValue(QStringLiteral(":uuid"), uuid);
			m_update_conductor_query.bindValue(QStringLiteral(":text"), known->text);
			if (!m_update_conductor_query.exec()) {
				qDebug() << "projectDataBase::flushConductorProperties update error : " << m_update_conductor_query.lastError();
			}
		}
	}
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::conductorPropertiesStored
	The placed wire @p conductor now has @p properties: the store keeps
	them, and its conductor row's text follows at the next flush (a formula
	is numbered by Conductor::refreshText(), which tells no table).
*/
void projectDataBase::conductorPropertiesStored(Conductor *conductor, const ConductorProperties &properties)
{
	if (storeConductorProperties(conductor->uuid(), properties)) {
		folioChanged(conductor->diagram());
	}
}

/**
	@brief projectDataBase::placeConductor
	@p conductor is now placed: its properties are stored under its uuid.
*/
void projectDataBase::placeConductor(Conductor *conductor)
{
	if (!m_placed_conductors.contains(conductor->uuid(), conductor))
		m_placed_conductors.insert(conductor->uuid(), conductor);
		//As placeElement()
	if (otherConductorHolder(conductor->uuid(), conductor)) return;
	storeConductorProperties(conductor->uuid(), conductor->ownProperties());
	storeConductorLayout(conductor->uuid(), conductor->ownLayout());
	storeConductorPath(conductor->uuid(), conductor->ownPath());
	storeConductorRouted(conductor->uuid(), conductor->ownRoutedPath());
	storeSequence(conductor->uuid(), conductor->sequenceNum());
}

/**
	@brief projectDataBase::unplaceConductor
	@p conductor no longer holds @p uuid. If another placed wire still does
	(the original of a copy), its properties are stored again; otherwise
	they go.
*/
void projectDataBase::unplaceConductor(Conductor *conductor, const QUuid &uuid)
{
	m_placed_conductors.remove(uuid, conductor);
	if (Conductor *other = otherConductorHolder(uuid, nullptr)) {
		storeConductorProperties(uuid, other->ownProperties());
		storeConductorLayout(uuid, other->ownLayout());
		storeConductorPath(uuid, other->ownPath());
		storeConductorRouted(uuid, other->ownRoutedPath());
		storeSequence(uuid, other->sequenceNum());
		return;
	}
	m_placed_conductors.remove(uuid);
	forgetConductorLayout(uuid);
	forgetConductorPath(uuid);
	forgetConductorRouted(uuid);
	forgetSequence(uuid);
	if (m_conductor_properties.remove(uuid))
		m_dirty_conductor_properties.insert(uuid);
}

/**
	@brief projectDataBase::otherConductorHolder
	@return a placed wire other than @p conductor holding @p uuid, or nullptr
*/
Conductor *projectDataBase::otherConductorHolder(const QUuid &uuid, const Conductor *conductor) const
{
	for (const QPointer<Conductor> &other : m_placed_conductors.values(uuid))
		if (other && other != conductor) return other;
	return nullptr;
}

/**
	@brief projectDataBase::conductorUuidChanged
	The uuid of the placed wire @p conductor changed from @p old_uuid (a
	paste renews it, a file gives it): its properties and its row follow
	it. A copy is placed while it still carries its original's uuid, so its
	row could not be written then; the original's is written again.
*/
void projectDataBase::conductorUuidChanged(Conductor *conductor, const QUuid &old_uuid)
{
	if (!m_placed_conductors.contains(old_uuid, conductor) || old_uuid == conductor->uuid()) return;
	folioChanged(conductor->diagram());
	Conductor *other = otherConductorHolder(old_uuid, conductor);
	unplaceConductor(conductor, old_uuid);
	removeConductorRow(old_uuid);
	if (other) {
		writeConductorRow(other);
	}
	placeConductor(conductor);
	writeConductorRow(conductor);
	emit dataBaseUpdated();
}

/**
	@brief projectDataBase::conductorPropertiesMismatches
	Compare the store with every placed wire, both ways.
*/
QStringList projectDataBase::conductorPropertiesMismatches() const
{
	QStringList out;
	QSet<QUuid> placed;
	for (Diagram *diagram : m_project->diagrams()) {
		for (Conductor *conductor : diagram->conductors()) {
			placed.insert(conductor->uuid());
			if (placedConductorCount(conductor->uuid()) > 1)
				continue;
			if (!m_conductor_properties.contains(conductor->uuid()))
				out << conductor->uuid().toString() + QStringLiteral(": not stored");
			else if (m_conductor_properties.value(conductor->uuid()) != conductor->ownProperties())
				out << conductor->uuid().toString() + QStringLiteral(": differs");
		}
	}
	for (auto it = m_conductor_properties.constBegin() ; it != m_conductor_properties.constEnd() ; ++it)
		if (!placed.contains(it.key()))
			out << it.key().toString() + QStringLiteral(": stored, not placed");
	return out;
}

/**
	@brief projectDataBase::embeddedDefinitions
	@return the definitions of the project's embedded collection by
	"embed://" path, which is how a placed symbol's type names them: one
	walk of the collection rather than resolving an ElementsLocation per
	type
*/
QHash<QString, QDomElement> projectDataBase::embeddedDefinitions() const
{
	QHash<QString, QDomElement> stored;
	std::function<void (const QDomElement &, const QString &)> walk =
			[&stored, &walk](const QDomElement &category, const QString &path) {
		for (QDomElement child = category.firstChildElement() ;
			 !child.isNull() ; child = child.nextSiblingElement()) {
			const QString name = path + child.attribute(QStringLiteral("name"));
			if (child.tagName() == QLatin1String("category")) {
				walk(child, name + QLatin1Char('/'));
			} else if (child.tagName() == QLatin1String("element")) {
				stored.insert(name, child.firstChildElement(QStringLiteral("definition")));
			}
		}
	};
	if (auto collection = m_project->embeddedElementCollection()) {
		walk(collection->root(), QStringLiteral("embed://"));
	}
	return stored;
}

/**
	@brief frameCentre
	@return the centre on its folio of a symbol of @p definition placed as
	@p placement, as Element::sceneBoundingRect() gives it from the
	definition's frame: rounded and clamped as Element::setSize() and
	setHotspot() do, mirrored, then turned (Element::applyMirrorTransform()).
	A drawing beyond the frame is left out; building the folio then stores
	the exact centre. Nothing without the definition's frame.
*/
static std::optional<QPointF> frameCentre(const QDomElement &definition,
										  const ElementPlacement &placement)
{
	int w = 0, h = 0, hot_x = 0, hot_y = 0;
	if (definition.isNull()
			|| !QET::attributeIsAnInteger(definition, QStringLiteral("width"), &w)
			|| !QET::attributeIsAnInteger(definition, QStringLiteral("height"), &h)
			|| !QET::attributeIsAnInteger(definition, QStringLiteral("hotspot_x"), &hot_x)
			|| !QET::attributeIsAnInteger(definition, QStringLiteral("hotspot_y"), &hot_y))
		return std::nullopt;
	while (w % 10) ++w;
	while (h % 10) ++h;
	const QPoint hotspot = QSize(w, h).isNull() ? QPoint(0, 0)
												: QPoint(qMin(hot_x, w), qMin(hot_y, h));
	QPointF centre(w / 2.0 - hotspot.x(), h / 2.0 - hotspot.y());
	if (placement.horizontal_mirror) centre.setX(-centre.x());
	if (placement.vertical_mirror) centre.setY(-centre.y());
	centre = QTransform().rotate(placement.rotation * 90).map(centre);
	return QPointF(placement.x, placement.y) + centre;
}

/**
	@brief projectDataBase::prefillFromDocument
	Fill the stores of symbol information, folio title blocks and wire
	properties from @p document, the project being opened, before its
	folios are built: what step 5 (lazy folios) needs, a folio's data
	without its scene. In a .qetz these blocks come from project.sqlite.

	Only what the document names by a uuid it holds once: a symbol, wire
	or folio without one gets its uuid while it is built, and a uuid
	several symbols share (F100) names none of them. Building then writes
	the same stores again; endPrefill() says how often it agreed.
*/
void projectDataBase::prefillFromDocument(const QDomDocument &document)
{
		//The stores were loaded with the file's tables (adoptFile())
	if (m_adopted) {
		return;
	}
	m_prefilled_elements.clear();
	m_prefilled_kinds.clear();
	m_prefilled_placements.clear();
	m_prefilled_sequences.clear();
	m_prefilled_element_texts.clear();
	m_prefilled_element_values.clear();
	m_prefilled_folios.clear();
	m_prefilled_conductors.clear();
	m_prefilled_layouts.clear();
	m_prefilled_paths.clear();
	m_prefilled_routed.clear();
	m_prefilled_drawn_items.clear();
	for (PrefillTally &tally : m_prefill_tally) tally = PrefillTally();

	QHash<QUuid, int> seen;
	QHash<QUuid, DiagramContext> elements;
	QHash<QUuid, ConductorProperties> conductors;
	QHash<QUuid, ConductorLayout> layouts;
	QHash<QUuid, ConductorPath> paths;
	QHash<QUuid, ConductorRoutedPath> routed_paths;
		//Saved paths count only in a project that keeps wire shapes, as
		//Conductor::fromXml() reads them
	const QDomElement wire_shapes = document.documentElement().firstChildElement(QStringLiteral("wire_shapes"));
	const bool keeps_wire_shapes = wire_shapes.attribute(QStringLiteral("kept")) == QLatin1String("true");
	QHash<QUuid, DrawnItem> drawn_items;
	QList<QUuid> drawn_order;   //as the file holds them, which is how they stack
	QHash<QUuid, DiagramContext> kinds;
	QHash<QUuid, ElementPlacement> placements;
	QHash<QUuid, QList<ProjectSetting>> element_texts;
	QHash<QUuid, QList<ProjectSetting>> element_values;
	QHash<QUuid, autonum::sequentialNumbers> sequences;
		//Each type's kind information, read from its definition once
	const QHash<QString, QDomElement> definitions = embeddedDefinitions();
	QHash<QString, std::optional<DiagramContext>> kind_of_type;
		//Every <diagram>, as QETProject::readDiagramsXml() reads them: a
		//folio saved inside another one (a damaged file) is one too
	const QDomNodeList diagram_nodes = document.elementsByTagName(QStringLiteral("diagram"));
	for (int f = 0 ; f < diagram_nodes.size() ; ++f)
	{
		const QDomElement folio = diagram_nodes.at(f).toElement();
		const QUuid folio_uuid(folio.attribute(QStringLiteral("uuid")));
		if (!folio_uuid.isNull() && ++seen[folio_uuid] == 1) {
			TitleBlockProperties properties;
			properties.fromXml(folio);
				//What BorderTitleBlock::importTitleBlock() makes of them
			properties.version = QetVersion::displayedVersion();
			properties.collection = QET::QetCollection::Embedded;
			m_prefilled_folios.insert(folio_uuid, properties);
		}
		const QDomElement element_list = folio.firstChildElement(QStringLiteral("elements"));
		for (QDomElement element = element_list.firstChildElement(QStringLiteral("element")) ;
			 !element.isNull() ; element = element.nextSiblingElement(QStringLiteral("element")))
		{
			const QUuid uuid(element.attribute(QStringLiteral("uuid")));
			if (uuid.isNull() || ++seen[uuid] > 1) continue;
			DiagramContext information;
			information.fromXml(element.firstChildElement(QStringLiteral("elementInformations")),
								QStringLiteral("elementInformation"));
			elements.insert(uuid, information);

				//What Element::buildFromXml() reads from the definition
			const QString type = element.attribute(QStringLiteral("type"));
			auto kind = kind_of_type.find(type);
			if (kind == kind_of_type.end()) {
				std::optional<DiagramContext> read;
				const QDomElement definition = definitions.value(type);
				if (!definition.isNull()) {
					DiagramContext context;
					context.fromXml(definition.firstChildElement(QStringLiteral("kindInformations")),
									QStringLiteral("kindInformation"));
					read = context;
				}
				kind = kind_of_type.insert(type, read);
			}
			if (kind->has_value()) kinds.insert(uuid, **kind);

				//What Element::fromXml() makes of the same attributes
			ElementPlacement placement;
			placement.type = type;
			placement.x = element.attribute(QStringLiteral("x")).toDouble();
			placement.y = element.attribute(QStringLiteral("y")).toDouble();
			placement.z = element.attribute(QStringLiteral("z"), QStringLiteral("10")).toDouble();
			bool converted = false;
			int orientation = element.attribute(QStringLiteral("orientation")).toInt(&converted);
			if (!converted || orientation < 0 || orientation > 3) orientation = 0;
			placement.rotation = orientation;
			const QString mirror = element.attribute(QStringLiteral("mirror"));
			placement.horizontal_mirror = mirror == QLatin1String("horizontal") || mirror == QLatin1String("both");
			placement.vertical_mirror = mirror == QLatin1String("vertical") || mirror == QLatin1String("both");
			placement.centre = frameCentre(definitions.value(type), placement);
			placements.insert(uuid, placement);
			sequences.insert(uuid, elementSequence(element));
				//Element::fromXml() drops the definition's texts and reads
				//these: they are the symbol's texts as they stand
			element_texts.insert(uuid, elementTextRowsOf(element));
			element_values.insert(uuid, elementValueRowsOf(element));
		}
			//The shapes, free texts, tables, dimension lines and terminal
			//strip plans, as the file holds them: for a folio not built
			//that is what saving it writes again
		static const QPair<QString, QString> drawn_tags[] = {
			{QStringLiteral("shapes"), QStringLiteral("shape")},
			{QStringLiteral("inputs"), QStringLiteral("input")},
			{QStringLiteral("tables"), QStringLiteral("graphics_table")},
			{QStringLiteral("dimensions"), QStringLiteral("dimension")},
			{QStringLiteral("layout_boxes"), QStringLiteral("layout_box")},
			{QStringLiteral("terminal_strip_items"), QStringLiteral("terminal_strip_item")}};
		if (!folio_uuid.isNull())
			for (const auto &tags : drawn_tags)
			{
				const QDomElement list = folio.firstChildElement(tags.first);
				for (QDomElement item = list.firstChildElement(tags.second) ; !item.isNull() ;
					 item = item.nextSiblingElement(tags.second))
				{
					const QUuid uuid(item.attribute(QStringLiteral("uuid")));
					if (uuid.isNull() || ++seen[uuid] > 1) continue;
					DrawnItem drawn;
					drawn.folio = folio_uuid;
					drawn.kind = item.tagName();
					xmlRows(item, drawn.kind, 0, drawn.rows);
					drawn_items.insert(uuid, drawn);
					drawn_order.append(uuid);
				}
			}
			//The pictures too: their bytes are the base64 text of a .qet, or
			//the file a .qetz names
		if (!folio_uuid.isNull())
			for (const QDomElement &image : QET::findInDomElement(folio, QStringLiteral("images"), QStringLiteral("image")))
			{
				const QUuid uuid(image.attribute(QStringLiteral("uuid")));
				if (uuid.isNull() || ++seen[uuid] > 1) continue;
				const QString file = QetContainer::pictureFile(image);
				const QByteArray bytes = file.isEmpty() || !m_project
						? QByteArray() : m_project->containerPicture(file);
				drawn_items.insert(uuid, drawnItemOf(folio_uuid, image, bytes));
				drawn_order.append(uuid);
			}
		const QDomElement conductor_list = folio.firstChildElement(QStringLiteral("conductors"));
		for (QDomElement conductor = conductor_list.firstChildElement(QStringLiteral("conductor")) ;
			 !conductor.isNull() ; conductor = conductor.nextSiblingElement(QStringLiteral("conductor")))
		{
			const QUuid uuid(conductor.attribute(QStringLiteral("uuid")));
			if (uuid.isNull() || ++seen[uuid] > 1) continue;
			ConductorProperties properties;
			properties.fromXml(conductor);
			conductors.insert(uuid, properties);

				//What Conductor::fromXml() makes of the same attributes
			ConductorLayout layout;
			const qreal x = conductor.attribute(QStringLiteral("x")).toDouble();
			const qreal y = conductor.attribute(QStringLiteral("y")).toDouble();
			layout.x = qIsFinite(x) ? x : 0;
			layout.y = qIsFinite(y) ? y : 0;
			layout.freeze_label = conductor.attribute(QStringLiteral("freezeLabel")) == QLatin1String("true");
			const qreal user_x = conductor.attribute(QStringLiteral("userx")).toDouble();
			const qreal user_y = conductor.attribute(QStringLiteral("usery")).toDouble();
			if (conductor.hasAttribute(QStringLiteral("userx")) && qIsFinite(user_x) && qIsFinite(user_y))
				layout.text_pos = QPointF(user_x, user_y);
			const qreal rotation = conductor.attribute(QStringLiteral("rotation")).toDouble();
			if (conductor.hasAttribute(QStringLiteral("rotation")) && qIsFinite(rotation))
				layout.text_rotation = rotation;
			layouts.insert(uuid, layout);

				//The segments Conductor::pathFromXml() reads from it
			ConductorPath path;
			for (QDomElement segment = conductor.firstChildElement(QStringLiteral("segment")) ;
				 !segment.isNull() ; segment = segment.nextSiblingElement(QStringLiteral("segment")))
			{
				if (!segment.hasAttribute(QStringLiteral("length"))) continue;
				bool ok = false;
				const qreal length = segment.attribute(QStringLiteral("length")).toDouble(&ok);
				if (!ok || !qIsFinite(length)) continue;
				path.append({segment.attribute(QStringLiteral("orientation")) == QLatin1String("horizontal"), savedSegmentLength(length)});
			}
			paths.insert(uuid, path);
				//The saved path Conductor::routedPathFromXml() reads, if any
				//and if the wire was not reshaped
			const QDomElement routed = conductor.firstChildElement(QStringLiteral("routed"));
			if (keeps_wire_shapes && path.isEmpty() && !routed.isNull()) {
				ConductorRoutedPath saved;
				bool ok = true;
				const auto real = [&routed, &ok](const char *name) {
					bool read = false;
					const qreal value = routed.attribute(QLatin1String(name)).toDouble(&read);
					ok = ok && read && qIsFinite(value);
					return value;
				};
				saved.x1 = real("x1"); saved.y1 = real("y1");
				saved.x2 = real("x2"); saved.y2 = real("y2");
				bool o1_ok = false, o2_ok = false;
				saved.o1 = routed.attribute(QStringLiteral("o1")).toInt(&o1_ok);
				saved.o2 = routed.attribute(QStringLiteral("o2")).toInt(&o2_ok);
				ok = ok && o1_ok && o2_ok;
				for (QDomElement segment = routed.firstChildElement(QStringLiteral("segment")) ;
					 ok && !segment.isNull() ; segment = segment.nextSiblingElement(QStringLiteral("segment")))
				{
					bool read = false;
					const qreal length = segment.attribute(QStringLiteral("length")).toDouble(&read);
					if (!read || !qIsFinite(length)) continue;
					saved.segments.append({segment.attribute(QStringLiteral("orientation")) == QLatin1String("horizontal"),
										   savedSegmentLength(length)});
				}
					//As Conductor::segmentsFromXml(): the segments must reach
					//from one end to the other, within one unit, or the
					//path is not drawn. Whether the ends are where the
					//terminals are is checked when the wire is built.
				qreal width = 0, height = 0;
				for (const ConductorSegmentRow &row : std::as_const(saved.segments))
					(row.horizontal ? width : height) += row.length;
				ok = ok && !saved.segments.isEmpty()
					&& qAbs(saved.x2 - saved.x1 - width) <= 1.0
					&& qAbs(saved.y2 - saved.y1 - height) <= 1.0;
				if (ok) routed_paths.insert(uuid, saved);
			}
			sequences.insert(uuid, elementSequence(conductor));
		}
	}
		//A uuid held twice names nothing
	for (auto it = elements.constBegin() ; it != elements.constEnd() ; ++it)
		if (seen.value(it.key()) == 1) m_prefilled_elements.insert(it.key(), it.value());
	for (auto it = kinds.constBegin() ; it != kinds.constEnd() ; ++it)
		if (seen.value(it.key()) == 1) m_prefilled_kinds.insert(it.key(), it.value());
	for (auto it = placements.constBegin() ; it != placements.constEnd() ; ++it)
		if (seen.value(it.key()) == 1) m_prefilled_placements.insert(it.key(), it.value());
	for (auto it = sequences.constBegin() ; it != sequences.constEnd() ; ++it)
		if (seen.value(it.key()) == 1) m_prefilled_sequences.insert(it.key(), it.value());
	for (auto it = element_texts.constBegin() ; it != element_texts.constEnd() ; ++it)
		if (seen.value(it.key()) == 1) m_prefilled_element_texts.insert(it.key(), it.value());
	for (auto it = element_values.constBegin() ; it != element_values.constEnd() ; ++it)
		if (seen.value(it.key()) == 1) m_prefilled_element_values.insert(it.key(), it.value());
	for (auto it = conductors.constBegin() ; it != conductors.constEnd() ; ++it)
		if (seen.value(it.key()) == 1) {
			m_prefilled_conductors.insert(it.key(), it.value());
			m_prefilled_layouts.insert(it.key(), layouts.value(it.key()));
			m_prefilled_paths.insert(it.key(), paths.value(it.key()));
			if (routed_paths.contains(it.key()))
				m_prefilled_routed.insert(it.key(), routed_paths.value(it.key()));
		}
	for (const QUuid &uuid : std::as_const(drawn_order))
		if (seen.value(uuid) == 1) {
			m_prefilled_drawn_items.insert(uuid);
			storeDrawnRows(uuid, drawn_items.value(uuid));
		}
	for (auto it = m_prefilled_folios.begin() ; it != m_prefilled_folios.end() ; )
		it = seen.value(it.key()) == 1 ? std::next(it) : m_prefilled_folios.erase(it);

		//One transaction for the lot, unless a caller already holds one
	const bool own_transaction = m_data_base.transaction();
	for (auto it = m_prefilled_elements.constBegin() ; it != m_prefilled_elements.constEnd() ; ++it)
		storeElementInformation(it.key(), it.value());
	for (auto it = m_prefilled_kinds.constBegin() ; it != m_prefilled_kinds.constEnd() ; ++it)
		storeElementKindInformation(it.key(), it.value());
	for (auto it = m_prefilled_placements.constBegin() ; it != m_prefilled_placements.constEnd() ; ++it)
		storeElementPlacement(it.key(), it.value());
	for (auto it = m_prefilled_sequences.constBegin() ; it != m_prefilled_sequences.constEnd() ; ++it)
		storeSequence(it.key(), it.value());
	for (auto it = m_prefilled_element_texts.constBegin() ; it != m_prefilled_element_texts.constEnd() ; ++it)
		storeElementTexts(it.key(), it.value());
	for (auto it = m_prefilled_element_values.constBegin() ; it != m_prefilled_element_values.constEnd() ; ++it)
		storeElementValues(it.key(), it.value());
	for (auto it = m_prefilled_folios.constBegin() ; it != m_prefilled_folios.constEnd() ; ++it)
		storeFolioTitleBlock(it.key(), it.value());
	for (auto it = m_prefilled_conductors.constBegin() ; it != m_prefilled_conductors.constEnd() ; ++it)
		storeConductorProperties(it.key(), it.value());
	for (auto it = m_prefilled_layouts.constBegin() ; it != m_prefilled_layouts.constEnd() ; ++it)
		storeConductorLayout(it.key(), it.value());
	for (auto it = m_prefilled_paths.constBegin() ; it != m_prefilled_paths.constEnd() ; ++it)
		storeConductorPath(it.key(), it.value());
	for (auto it = m_prefilled_routed.constBegin() ; it != m_prefilled_routed.constEnd() ; ++it)
		storeConductorRouted(it.key(), it.value());
	if (own_transaction) {
		m_data_base.commit();
	}
}

/**
	@brief projectDataBase::endPrefill
	The folios are built: compare what prefillFromDocument() stored with
	what building stored, and forget what nothing was placed for -- unless
	@p keep_unplaced, when some folios are not built yet (lazy folios):
	the store then answers for their items until they are.
*/
void projectDataBase::endPrefill(bool keep_unplaced)
{
	auto tally = [](PrefillTally &t, const QStringList &differing) {
		if (differing.isEmpty()) { ++t.agree; return; }
		++t.differ;
		for (const QString &field : differing) ++t.fields[field];
	};
	for (auto it = m_prefilled_elements.constBegin() ; it != m_prefilled_elements.constEnd() ; ++it) {
		if (!placedElementCount(it.key())) {
			++m_prefill_tally[0].unplaced;
			if (!keep_unplaced && !m_placed_elements.contains(it.key())) {
				forgetElementInformation(it.key());
				forgetElementKindInformation(it.key());
				forgetElementPlacement(it.key());
				forgetSequence(it.key());
				forgetElementTexts(it.key());
				forgetElementValues(it.key());
			}
			continue;
		}
		const DiagramContext built = m_element_information.value(it.key());
		QStringList differing;
		const QList<QString> built_keys = built.keys();
		QSet<QString> names(built_keys.cbegin(), built_keys.cend());
		const QList<QString> prefilled_keys = it.value().keys();
		names.unite(QSet<QString>(prefilled_keys.cbegin(), prefilled_keys.cend()));
		for (const QString &name : names)
			if (built.value(name) != it.value().value(name)
				|| built.keyMustShow(name) != it.value().keyMustShow(name))
				differing << name;
		tally(m_prefill_tally[0], differing);
	}
	for (auto it = m_prefilled_folios.constBegin() ; it != m_prefilled_folios.constEnd() ; ++it) {
		if (!m_placed_folios.value(it.key())) {
			++m_prefill_tally[1].unplaced;
			if (!keep_unplaced) m_folio_titleblocks.remove(it.key());
			continue;
		}
		const TitleBlockProperties built = m_folio_titleblocks.value(it.key());
		const TitleBlockProperties &p = it.value();
		QStringList differing;
		if (built.title != p.title) differing << QStringLiteral("title");
		if (built.author != p.author) differing << QStringLiteral("author");
		if (built.date != p.date) differing << QStringLiteral("date");
		if (built.filename != p.filename) differing << QStringLiteral("filename");
		if (built.plant != p.plant) differing << QStringLiteral("plant");
		if (built.locmach != p.locmach) differing << QStringLiteral("locmach");
		if (built.folio_group != p.folio_group) differing << QStringLiteral("folio_group");
		if (built.folio_subgroup != p.folio_subgroup) differing << QStringLiteral("folio_subgroup");
		if (built.higher_plant != p.higher_plant) differing << QStringLiteral("higher_plant");
		if (built.higher_location != p.higher_location) differing << QStringLiteral("higher_location");
		if (built.document_kind != p.document_kind) differing << QStringLiteral("document_kind");
		if (built.indexrev != p.indexrev) differing << QStringLiteral("indexrev");
		if (built.version != p.version) differing << QStringLiteral("version");
		if (built.folio != p.folio) differing << QStringLiteral("folio");
		if (built.auto_page_num != p.auto_page_num) differing << QStringLiteral("auto_page_num");
		if (built.template_name != p.template_name) differing << QStringLiteral("template_name");
		if (!(built.context == p.context)) differing << QStringLiteral("context");
		if (built.display_at != p.display_at) differing << QStringLiteral("display_at");
		if (built.collection != p.collection) differing << QStringLiteral("collection");
		tally(m_prefill_tally[1], differing);
	}
	for (auto it = m_prefilled_conductors.constBegin() ; it != m_prefilled_conductors.constEnd() ; ++it) {
		if (!placedConductorCount(it.key())) {
			++m_prefill_tally[2].unplaced;
			if (!keep_unplaced && !m_placed_conductors.contains(it.key()) && m_conductor_properties.remove(it.key()))
				m_dirty_conductor_properties.insert(it.key());
			if (!keep_unplaced && !m_placed_conductors.contains(it.key()))
			{
				forgetConductorLayout(it.key());
				forgetConductorPath(it.key());
				forgetConductorRouted(it.key());
				forgetSequence(it.key());
			}
			continue;
		}
		QHash<QString, QString> built, prefilled;
		for (const auto &a : m_conductor_properties.value(it.key()).attributes()) built.insert(a.first, a.second);
		for (const auto &a : it.value().attributes()) prefilled.insert(a.first, a.second);
		QStringList differing;
		QSet<QString> names(built.keyBegin(), built.keyEnd());
		names.unite(QSet<QString>(prefilled.keyBegin(), prefilled.keyEnd()));
		for (const QString &name : names)
			if (built.value(name) != prefilled.value(name)) differing << name;
		tally(m_prefill_tally[2], differing);
	}
		//Drawn items nothing was built for. Their rows are written when
		//the queue is flushed, so flush it first.
	if (!keep_unplaced) {
		flushDrawingItems();
		for (const QUuid &item : std::as_const(m_prefilled_drawn_items))
			if (!m_drawing_row_owner.contains(item)) forgetDrawingItemRows(item);
	}
	m_prefilled_elements.clear();
	m_prefilled_kinds.clear();
	m_prefilled_placements.clear();
	m_prefilled_sequences.clear();
	m_prefilled_element_texts.clear();
	m_prefilled_element_values.clear();
	m_prefilled_folios.clear();
	m_prefilled_conductors.clear();
	m_prefilled_layouts.clear();
	m_prefilled_paths.clear();
	m_prefilled_routed.clear();
	m_prefilled_drawn_items.clear();
}

/**
	@brief projectDataBase::prefillReport
	@return how the last prefillFromDocument() compared with building, one
	line: per store, values that agreed, differed (and in which fields),
	and were not placed
*/
QString projectDataBase::prefillReport() const
{
	static const char *names[] = {"symbols", "folios", "wires"};
	QStringList parts;
	for (int i = 0 ; i < 3 ; ++i) {
		const PrefillTally &t = m_prefill_tally[i];
		QStringList fields;
		for (auto it = t.fields.constBegin() ; it != t.fields.constEnd() ; ++it)
			fields << QStringLiteral("%1 %2").arg(it.key()).arg(it.value());
		parts << QStringLiteral("%1 %2 agree, %3 differ%4, %5 not placed")
				 .arg(QLatin1String(names[i])).arg(t.agree).arg(t.differ)
				 .arg(fields.isEmpty() ? QString() : QStringLiteral(" (") + fields.join(QStringLiteral(", ")) + QLatin1Char(')'))
				 .arg(t.unplaced);
	}
	return parts.join(QStringLiteral("; "));
}

/**
	@brief projectDataBase::populateLinkTable
	Populate the link table from the built folios
*/
void projectDataBase::populateLinkTable()
{
	m_dirty_link_elements.clear();
	const QSet<QUuid> waiting_symbols = waitingSymbols();
	const auto waiting = [&waiting_symbols](const QUuid &uuid) {return waiting_symbols.contains(uuid);};
	QSqlQuery query(m_data_base);
		//The rows as they are: the order they give, and the partners on
		//folios not built, which no built symbol knows
	QHash<QUuid, QList<std::pair<QUuid, int>>> old_rows;
	if (query.exec(QStringLiteral("SELECT element_uuid, linked_uuid, group_index FROM link ORDER BY ord, rowid")))
		while (query.next())
			old_rows[QUuid(query.value(0).toString())].append(
					{QUuid(query.value(1).toString()), query.value(2).isNull() ? -1 : query.value(2).toInt()});
	query.exec(QStringLiteral("DELETE FROM link"));
	query.prepare(QStringLiteral("INSERT INTO link (element_uuid, linked_uuid, group_index, ord) "
								 "VALUES (:element_uuid, :linked_uuid, :group_index, :ord)"));

	for (const auto &diagram : m_project->folios())
	{
			//A folio not built: its rows, but to a partner since removed
		if (m_kept_folios.contains(diagram)) {
			restoreKeptRows(QStringLiteral("link"), diagram,
							QStringLiteral("element_uuid IN (SELECT uuid FROM kept_element "
										   "WHERE diagram_uuid = :folio) "
										   "AND linked_uuid IN (SELECT uuid FROM element)"));
			continue;
		}
		const ElementProvider ep(diagram);
		for (const auto &elmt : ep.find(allElementTypes()))
			insertLinkRows(query, elmt, waiting,
						   old_rows.contains(elmt->uuid()) ? old_rows.value(elmt->uuid())
														   : elmt->savedLinkList());
	}
	m_holds_links = true;
}

/**
	@brief projectDataBase::queueLinks
	The link rows of @p element are written again by the next flushLinks().
*/
void projectDataBase::queueLinks(Element *element)
{
	folioChanged(element ? element->diagram() : nullptr);
	if (element && !m_dirty_link_elements.contains(element)) {
		m_dirty_link_elements << element;
	}
}

/**
	@brief projectDataBase::queueLinksNaming
	queueLinks() of the built symbols whose link rows name @p uuid. While a
	copy shares it, the row of a symbol unlinked from the original is kept
	(linksLater()): once the copy is gone it is written again without it.
*/
void projectDataBase::queueLinksNaming(const QUuid &uuid)
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT DISTINCT element_uuid FROM link WHERE linked_uuid = :uuid"));
	query.bindValue(QStringLiteral(":uuid"), uuid.toString());
	if (!query.exec()) {
		qDebug() << "projectDataBase::queueLinksNaming error : " << query.lastError();
		return;
	}
	while (query.next())
		for (const QPointer<Element> &element : m_placed_elements.values(QUuid(query.value(0).toString())))
			if (element) queueLinks(element);
}

/**
	@brief projectDataBase::linkRowMismatches
	A test and debugging aid (QET_CHECK_LINK_ROWS): the placed
	symbols whose link rows are not their links: each built partner, in
	the order the symbol has them, and no other, but partners on folios
	not built (QETZ-DB-FIRST stage 2a-3: the rows are what is saved)
	@return one entry per such symbol: its uuid
*/
QStringList projectDataBase::linkRowMismatches()
{
	flushLinks();
	const QSet<QUuid> waiting = waitingSymbols();
	QStringList mismatches;
	for (auto it = m_placed_elements.cbegin() ; it != m_placed_elements.cend() ; ++it)
	{
		Element *element = it.value();
		if (!element) {
			continue;
		}
		QList<std::pair<QUuid, int>> expected;
		for (Element *linked : element->savedLinkPartners())
			if (m_placed_elements.contains(linked->uuid(), linked) || builtAlone(linked))
				expected.append({linked->uuid(), element->groupIndexForElement(linked)});
		QList<std::pair<QUuid, int>> rows;
		bool stray = false;
		for (const auto &row : linkRowsOf(element->uuid())) {
			bool built = false;
			for (const auto &link : std::as_const(expected))
				built |= link.first == row.first;
			if (built) {
				rows.append(row);
			} else {
				stray |= !waiting.contains(row.first);
			}
		}
		if (stray || rows != expected) {
			mismatches << element->uuid().toString();
		}
	}
	return mismatches;
}

/**
	@brief projectDataBase::setNumbering
	The numbering tables hold @p numbering from now on, and nothing else:
	what QETProject reads from its file (QETZ-DB-FIRST stage 2b)
*/
void projectDataBase::setNumbering(const Numbering &numbering)
{
	QSqlQuery query(m_data_base);
	for (const char *table : {"numbering_part", "numbering_scheme", "numbering_setting"}) {
		if (!query.exec(QStringLiteral("DELETE FROM %1").arg(QLatin1String(table)))) {
			qDebug() << "projectDataBase::setNumbering error : " << query.lastError();
		}
	}
	for (const NumberingScheme &item : numbering.schemes) {
		setNumberingScheme(item.kind, item.title, item.context, item.uuid);
	}
	setNumberingSetting(QStringLiteral("conductor_current"), numbering.current_conductor);
	setNumberingSetting(QStringLiteral("element_current"), numbering.current_element);
	setNumberingSetting(QStringLiteral("cable_current"), numbering.current_cable);
	setNumberingFlag(QStringLiteral("freeze_new_conductors"), numbering.freeze_new_conductors);
	setNumberingFlag(QStringLiteral("freeze_new_elements"), numbering.freeze_new_elements);
	setNumberingFlag(QStringLiteral("auto_break_conductors"), numbering.auto_break_conductors);
	setNumberingFlag(QStringLiteral("live_auto_connect"), numbering.live_auto_connect);
	setNumberingFlag(QStringLiteral("cable_x_axis_first"), numbering.cable_x_axis_first);
	setNumberingFlag(QStringLiteral("cable_ask_numbering"), numbering.cable_ask_numbering);
}

/**
	@brief projectDataBase::numbering
	@return the numbering the numbering tables hold (setNumbering()); the
	schemes in no particular order
*/
projectDataBase::Numbering projectDataBase::numbering() const
{
	return numberingOf(m_data_base);
}

/**
	@brief projectDataBase::numberingOf
	@return the numbering the tables of @p db hold
*/
projectDataBase::Numbering projectDataBase::numberingOf(const QSqlDatabase &db)
{
	Numbering numbering;
	QSqlQuery query(db);
	query.exec(QStringLiteral("SELECT kind, title, uuid FROM numbering_scheme"));
	QHash<std::pair<QString, QString>, int> index;
	while (query.next()) {
		NumberingScheme scheme;
		scheme.kind = query.value(0).toString();
		scheme.title = query.value(1).toString();
		scheme.uuid = QUuid(query.value(2).toString());
		index.insert({scheme.kind, scheme.title}, numbering.schemes.size());
		numbering.schemes << scheme;
	}
	query.exec(QStringLiteral("SELECT kind, title, type, value, increase, initialvalue, modulus, "
							  "format FROM numbering_part ORDER BY kind, title, ord"));
	while (query.next()) {
		const int at = index.value({query.value(0).toString(), query.value(1).toString()}, -1);
		if (at < 0) {
			continue;
		}
		numbering.schemes[at].context.addValue(query.value(2).toString(), query.value(3).toString(),
											   query.value(4).toInt(), query.value(5).toInt(),
											   query.value(6).toInt(), query.value(7).toString());
	}
	query.exec(QStringLiteral("SELECT name, value FROM numbering_setting"));
	while (query.next())
	{
		const QString name = query.value(0).toString();
		const QString value = query.value(1).toString();
		const bool flag = value == QLatin1String("true");
		if (name == QLatin1String("conductor_current")) numbering.current_conductor = value;
		else if (name == QLatin1String("element_current")) numbering.current_element = value;
		else if (name == QLatin1String("cable_current")) numbering.current_cable = value;
		else if (name == QLatin1String("freeze_new_conductors")) numbering.freeze_new_conductors = flag;
		else if (name == QLatin1String("freeze_new_elements")) numbering.freeze_new_elements = flag;
		else if (name == QLatin1String("auto_break_conductors")) numbering.auto_break_conductors = flag;
		else if (name == QLatin1String("live_auto_connect")) numbering.live_auto_connect = flag;
		else if (name == QLatin1String("cable_x_axis_first")) numbering.cable_x_axis_first = flag;
		else if (name == QLatin1String("cable_ask_numbering")) numbering.cable_ask_numbering = flag;
	}
	return numbering;
}

/**
	@brief projectDataBase::numberingSchemes
	@return the numbering schemes of @p kind (conductor, element, folio or
	cable) by title
*/
QHash<QString, NumerotationContext> projectDataBase::numberingSchemes(const QString &kind) const
{
	QHash<QString, NumerotationContext> schemes;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT title FROM numbering_scheme WHERE kind = :kind"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.exec();
	while (query.next()) {
		schemes.insert(query.value(0).toString(), NumerotationContext());
	}
	query.prepare(QStringLiteral("SELECT title, type, value, increase, initialvalue, modulus, format "
								 "FROM numbering_part WHERE kind = :kind ORDER BY title, ord"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.exec();
	while (query.next()) {
		const QString title = query.value(0).toString();
		if (!schemes.contains(title)) {
			continue;
		}
		schemes[title].addValue(query.value(1).toString(), query.value(2).toString(),
								query.value(3).toInt(), query.value(4).toInt(),
								query.value(5).toInt(), query.value(6).toString());
	}
	return schemes;
}

/**
	@brief projectDataBase::hasNumberingScheme
	@return true if there is a numbering scheme of @p kind titled @p title
*/
bool projectDataBase::hasNumberingScheme(const QString &kind, const QString &title) const
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT 1 FROM numbering_scheme WHERE kind = :kind AND title = :title"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.bindValue(QStringLiteral(":title"), title);
	return query.exec() && query.next();
}

/**
	@brief projectDataBase::numberingScheme
	@return the numbering scheme of @p kind titled @p title, empty if there
	is none
*/
NumerotationContext projectDataBase::numberingScheme(const QString &kind, const QString &title) const
{
	NumerotationContext context;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT type, value, increase, initialvalue, modulus, format "
								 "FROM numbering_part WHERE kind = :kind AND title = :title ORDER BY ord"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.bindValue(QStringLiteral(":title"), title);
	query.exec();
	while (query.next()) {
		context.addValue(query.value(0).toString(), query.value(1).toString(),
						 query.value(2).toInt(), query.value(3).toInt(),
						 query.value(4).toInt(), query.value(5).toString());
	}
	return context;
}

/**
	@brief projectDataBase::numberingSchemeUuid
	@return the uuid of the numbering scheme of @p kind titled @p title,
	null if there is no such scheme or it has none (only element schemes
	have one)
*/
QUuid projectDataBase::numberingSchemeUuid(const QString &kind, const QString &title) const
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT uuid FROM numbering_scheme WHERE kind = :kind AND title = :title"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.bindValue(QStringLiteral(":title"), title);
	if (query.exec() && query.next()) {
		return QUuid(query.value(0).toString());
	}
	return QUuid();
}

/**
	@brief projectDataBase::numberingSchemeTitle
	@return the title of the numbering scheme of @p kind whose uuid is
	@p uuid, empty if there is none
*/
QString projectDataBase::numberingSchemeTitle(const QString &kind, const QUuid &uuid) const
{
	if (uuid.isNull()) {
		return QString();
	}
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT title FROM numbering_scheme WHERE kind = :kind AND uuid = :uuid"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.bindValue(QStringLiteral(":uuid"), uuid.toString());
	if (query.exec() && query.next()) {
		return query.value(0).toString();
	}
	return QString();
}

/**
	@brief projectDataBase::setNumberingScheme
	Add the numbering scheme of @p kind titled @p title, or replace it:
	its parts are those of @p context, its uuid @p uuid
*/
void projectDataBase::setNumberingScheme(const QString &kind, const QString &title,
										 const NumerotationContext &context, const QUuid &uuid)
{
	QSqlQuery query(m_data_base);
	bool ok = true;
	query.prepare(QStringLiteral("DELETE FROM numbering_part WHERE kind = :kind AND title = :title"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.bindValue(QStringLiteral(":title"), title);
	ok = ok && query.exec();
	query.prepare(QStringLiteral("INSERT OR REPLACE INTO numbering_scheme (kind, title, uuid) "
								 "VALUES (:kind, :title, :uuid)"));
	query.bindValue(QStringLiteral(":kind"), kind);
	query.bindValue(QStringLiteral(":title"), title);
	query.bindValue(QStringLiteral(":uuid"), uuid.isNull() ? QVariant() : QVariant(uuid.toString()));
	ok = ok && query.exec();

	query.prepare(QStringLiteral("INSERT INTO numbering_part (kind, title, ord, type, value, "
								 "increase, initialvalue, modulus, format) VALUES (:kind, :title, "
								 ":ord, :type, :value, :increase, :initialvalue, :modulus, :format)"));
	for (int i = 0 ; i < context.size() ; ++i)
	{
		const QStringList fields = context.itemAt(i);
		query.bindValue(QStringLiteral(":kind"), kind);
		query.bindValue(QStringLiteral(":title"), title);
		query.bindValue(QStringLiteral(":ord"), i);
		int field = 0;
		for (const char *name : {":type", ":value", ":increase", ":initialvalue", ":modulus", ":format"}) {
			query.bindValue(QLatin1String(name), field < fields.size() ? QVariant(fields.at(field))
																	   : QVariant());
			++field;
		}
		ok = ok && query.exec();
	}
	if (!ok) {
		qDebug() << "projectDataBase::setNumberingScheme error : " << query.lastError();
	}
}

/**
	@brief projectDataBase::removeNumberingScheme
	Remove the numbering scheme of @p kind titled @p title
*/
void projectDataBase::removeNumberingScheme(const QString &kind, const QString &title)
{
	QSqlQuery query(m_data_base);
	for (const char *table : {"numbering_part", "numbering_scheme"})
	{
		query.prepare(QStringLiteral("DELETE FROM %1 WHERE kind = :kind AND title = :title")
					  .arg(QLatin1String(table)));
		query.bindValue(QStringLiteral(":kind"), kind);
		query.bindValue(QStringLiteral(":title"), title);
		if (!query.exec()) {
			qDebug() << "projectDataBase::removeNumberingScheme error : " << query.lastError();
		}
	}
}

/**
	@brief projectDataBase::renameNumberingScheme
	The numbering scheme of @p kind titled @p old_title is titled
	@p new_title from now on, with the same parts and uuid. The caller
	makes sure no scheme of @p kind is titled @p new_title.
*/
void projectDataBase::renameNumberingScheme(const QString &kind, const QString &old_title,
											const QString &new_title)
{
	QSqlQuery query(m_data_base);
	for (const char *table : {"numbering_scheme", "numbering_part"})
	{
		query.prepare(QStringLiteral("UPDATE %1 SET title = :new_title "
									 "WHERE kind = :kind AND title = :old_title")
					  .arg(QLatin1String(table)));
		query.bindValue(QStringLiteral(":new_title"), new_title);
		query.bindValue(QStringLiteral(":kind"), kind);
		query.bindValue(QStringLiteral(":old_title"), old_title);
		if (!query.exec()) {
			qDebug() << "projectDataBase::renameNumberingScheme error : " << query.lastError();
		}
	}
}

/**
	@brief projectDataBase::numberingSetting
	@return the numbering setting @p name (setNumbering() lists them),
	@p default_value if it was never set
*/
QString projectDataBase::numberingSetting(const QString &name, const QString &default_value) const
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT value FROM numbering_setting WHERE name = :name"));
	query.bindValue(QStringLiteral(":name"), name);
	if (query.exec() && query.next()) {
		return query.value(0).toString();
	}
	return default_value;
}

/**
	@brief projectDataBase::numberingFlag
	@return numberingSetting() @p name as a flag, @p default_value if it
	was never set
*/
bool projectDataBase::numberingFlag(const QString &name, bool default_value) const
{
	return numberingSetting(name, default_value ? QStringLiteral("true") : QStringLiteral("false"))
			== QLatin1String("true");
}

/**
	@brief projectDataBase::setNumberingSetting
	The numbering setting @p name is @p value from now on
*/
void projectDataBase::setNumberingSetting(const QString &name, const QString &value)
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("INSERT OR REPLACE INTO numbering_setting (name, value) "
								 "VALUES (:name, :value)"));
	query.bindValue(QStringLiteral(":name"), name);
	query.bindValue(QStringLiteral(":value"), value);
	if (!query.exec()) {
		qDebug() << "projectDataBase::setNumberingSetting error : " << query.lastError();
	}
}

/**
	@brief projectDataBase::setNumberingFlag
	setNumberingSetting() for a flag
*/
void projectDataBase::setNumberingFlag(const QString &name, bool value)
{
	setNumberingSetting(name, value ? QStringLiteral("true") : QStringLiteral("false"));
}

/**
	@brief projectDataBase::folioCounterValues
	@return the folio counter values for @p folio_uuid / @p owner /
	@p level / @p title, in @c ord order (Diagram::insertFolioSeqHash()'s
	@c max list); empty if never written
*/
QStringList projectDataBase::folioCounterValues(const QUuid &folio_uuid, const QString &owner,
												const QString &level, const QString &title) const
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral(
			"SELECT value FROM folio_counter WHERE folio_uuid = :folio_uuid "
			"AND owner = :owner AND level = :level AND title = :title ORDER BY ord"));
	query.bindValue(QStringLiteral(":folio_uuid"), folio_uuid.toString());
	query.bindValue(QStringLiteral(":owner"), owner);
	query.bindValue(QStringLiteral(":level"), level);
	query.bindValue(QStringLiteral(":title"), title);
	QStringList values;
	if (query.exec()) {
		while (query.next()) {
			values.append(query.value(0).toString());
		}
	} else {
		qDebug() << "projectDataBase::folioCounterValues error : " << query.lastError();
	}
	return values;
}

/**
	@brief projectDataBase::setFolioCounterValues
	The folio counter for @p folio_uuid / @p owner / @p level / @p title
	is @p values from now on (one row per entry, in order)
*/
void projectDataBase::setFolioCounterValues(const QUuid &folio_uuid, const QString &owner,
											const QString &level, const QString &title,
											const QStringList &values)
{
	QSqlQuery del(m_data_base);
	del.prepare(QStringLiteral(
			"DELETE FROM folio_counter WHERE folio_uuid = :folio_uuid "
			"AND owner = :owner AND level = :level AND title = :title"));
	del.bindValue(QStringLiteral(":folio_uuid"), folio_uuid.toString());
	del.bindValue(QStringLiteral(":owner"), owner);
	del.bindValue(QStringLiteral(":level"), level);
	del.bindValue(QStringLiteral(":title"), title);
	if (!del.exec()) {
		qDebug() << "projectDataBase::setFolioCounterValues delete error : " << del.lastError();
		return;
	}

	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral(
			"INSERT INTO folio_counter (folio_uuid, owner, level, title, ord, value) "
			"VALUES (:folio_uuid, :owner, :level, :title, :ord, :value)"));
	for (int i = 0; i < values.size(); ++i) {
		query.bindValue(QStringLiteral(":folio_uuid"), folio_uuid.toString());
		query.bindValue(QStringLiteral(":owner"), owner);
		query.bindValue(QStringLiteral(":level"), level);
		query.bindValue(QStringLiteral(":title"), title);
		query.bindValue(QStringLiteral(":ord"), i);
		query.bindValue(QStringLiteral(":value"), values.at(i));
		if (!query.exec()) {
			qDebug() << "projectDataBase::setFolioCounterValues insert error : " << query.lastError();
		}
	}
}

/**
	@brief projectDataBase::renameFolioCounterScheme
	Every folio_counter row for @p owner under @p old_title moves to
	@p new_title (renameNumberingScheme()'s counterpart for the rows a
	folio keeps on its own)
*/
void projectDataBase::renameFolioCounterScheme(const QString &owner, const QString &old_title,
												const QString &new_title)
{
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral(
			"UPDATE folio_counter SET title = :new_title "
			"WHERE owner = :owner AND title = :old_title"));
	query.bindValue(QStringLiteral(":new_title"), new_title);
	query.bindValue(QStringLiteral(":owner"), owner);
	query.bindValue(QStringLiteral(":old_title"), old_title);
	if (!query.exec()) {
		qDebug() << "projectDataBase::renameFolioCounterScheme error : " << query.lastError();
	}
}

/**
	@brief projectDataBase::savedLinks
	The links @p element saves, read from its link rows, in their order
	(insertLinkRows()): what Element::toXml() writes (QETZ-DB-FIRST stage
	2a). A partner the project no longer has, on a removed folio, has no
	row, so it is not saved.
	@return false if the database does not hold @p element (not placed in
	this project): the caller then takes the links from the symbol itself
*/
bool projectDataBase::savedLinks(const Element *element, QList<std::pair<QUuid, int>> *links)
{
	if (!element || !m_placed_elements.contains(element->uuid(), const_cast<Element *>(element))) {
		return false;
	}
	flushLinks();
	if (m_saved_links_query.lastQuery().isEmpty()) {
		m_saved_links_query = QSqlQuery(m_data_base);
		m_saved_links_query.prepare(QStringLiteral("SELECT linked_uuid, group_index FROM link "
												   "WHERE element_uuid = :uuid ORDER BY ord, rowid"));
	}
	m_saved_links_query.bindValue(QStringLiteral(":uuid"), element->uuid().toString());
	if (!m_saved_links_query.exec()) {
		qDebug() << "projectDataBase::savedLinks error : " << m_saved_links_query.lastError();
		return false;
	}
	links->clear();
	while (m_saved_links_query.next()) {
		links->append({QUuid(m_saved_links_query.value(0).toString()),
					   m_saved_links_query.value(1).isNull() ? -1 : m_saved_links_query.value(1).toInt()});
	}
	return true;
}

/**
	@brief projectDataBase::waitingSymbols
	@return the symbols on folios not built yet (lazy folios) and not
	built alone as partners either (Diagram::buildSymbols()): partners a
	symbol keeps its rows to until they are built; and the symbols a built
	folio could not build and keeps as read (Diagram::keptSymbolUuids())
*/
QSet<QUuid> projectDataBase::waitingSymbols() const
{
	QSet<QUuid> kept;
	if (m_project)
		for (Diagram *diagram : m_project->folios())
			if (diagram->isLoaded()) kept.unite(diagram->keptSymbolUuids());
	return unbuiltSymbols().unite(kept);
}

/**
	@brief projectDataBase::unbuiltSymbols
	@return the symbols on folios not built yet and not built alone
	(waitingSymbols())
*/
QSet<QUuid> projectDataBase::unbuiltSymbols() const
{
	if (!m_project || !m_project->unloadedFolioCount()) {
		return QSet<QUuid>();
	}
		//Kept while the same folios are not built and as many symbols are
		//built alone: finding them reads every such folio's rows
	QList<Diagram *> unbuilt;
	int alone = 0;
	for (Diagram *diagram : m_project->folios())
		if (!diagram->isLoaded()) {
			unbuilt << diagram;
			alone += int(diagram->partialElements().size());
		}
	if (unbuilt == m_waiting_folios && alone == m_waiting_alone) {
		return m_waiting_symbols;
	}
		//Folios only built since: their symbols are not waiting any more
	bool only_built = true;
	for (Diagram *diagram : std::as_const(unbuilt))
		only_built &= m_waiting_folios.contains(diagram);
	for (Diagram *diagram : std::as_const(m_waiting_folios))
		if (!unbuilt.contains(diagram))
			only_built &= m_project->folios().contains(diagram) && diagram->isLoaded();
	QSet<QUuid> waiting;
	if (only_built && !m_waiting_folios.isEmpty()) {
		waiting = m_waiting_symbols;
		for (Diagram *diagram : std::as_const(m_waiting_folios))
			if (!unbuilt.contains(diagram))
				for (Element *element : diagram->elements())
					waiting.remove(element->uuid());
	} else {
		waiting = m_project->symbolsOnUnbuiltFolios();
	}
	for (Diagram *diagram : std::as_const(unbuilt))
		for (const QUuid &built : diagram->partialElements().keys())
			waiting.remove(built);
	m_waiting_folios = unbuilt;
	m_waiting_alone = alone;
	m_waiting_symbols = waiting;
	return waiting;
}

/**
	@brief projectDataBase::builtAlone
	@return true if @p element is a symbol built alone, as a partner, on a
	folio of the project not built (Diagram::buildSymbols())
*/
bool projectDataBase::builtAlone(Element *element) const
{
	Diagram *diagram = element->diagram();
	return m_project && diagram && !diagram->isLoaded()
			&& m_project->folios().contains(diagram)
			&& diagram->partialElements().value(element->uuid()) == element;
}

/**
	@brief projectDataBase::linksLater
	@return true if a symbol of uuid @p uuid is placed but not linked from
	its rows yet (Element::initLink(), as its folio is being built): it
	links to the partners its rows and theirs name, so these are kept
*/
bool projectDataBase::linksLater(const QUuid &uuid) const
{
	for (const QPointer<Element> &element : m_placed_elements.values(uuid))
		if (element && !element->savedLinkList().isEmpty())
			return true;
	return false;
}

/**
	@brief projectDataBase::rowsToWrite
	@return the link rows of @p element: its built partners, and the
	partners on folios not built (@p waiting) that @p old_rows, its rows as
	they were, name, and those placed but not linked yet (linksLater()).
	The rows keep the order of @p old_rows, the order the file gave, and
	partners linked since come after them: the order the symbol has its
	partners in changes with the order symbols are built.
	A built partner the project no longer has (on a removed folio, linked
	still for the undo) gets no row.
*/
QList<std::pair<QUuid, int>> projectDataBase::rowsToWrite(Element *element, const std::function<bool(const QUuid &)> &waiting,
														   const QList<std::pair<QUuid, int>> &old_rows) const
{
	QList<Element *> built;
	for (Element *linked : element->savedLinkPartners())
		if (m_placed_elements.contains(linked->uuid(), linked) || builtAlone(linked))
			built << linked;
	QList<std::pair<QUuid, int>> rows;
	QSet<Element *> written;
	for (const auto &row : old_rows) {
		Element *linked = nullptr;
		for (Element *partner : std::as_const(built))
			if (partner->uuid() == row.first && !written.contains(partner)) { linked = partner; break; }
		if (linked) {
			written.insert(linked);
			rows.append({linked->uuid(), element->groupIndexForElement(linked)});
		} else if (waiting(row.first) || linksLater(row.first)) {
			rows.append(row);
		}
	}
	for (Element *partner : std::as_const(built))
		if (!written.contains(partner))
			rows.append({partner->uuid(), element->groupIndexForElement(partner)});
	return rows;
}

/**
	@brief projectDataBase::insertLinkRows
	Write @p element's link rows with @p insert (prepared with :element_uuid,
	:linked_uuid, :group_index and :ord), as rowsToWrite() gives them, in
	that order: @p waiting is the symbols on folios not built
	(waitingSymbols()) tells which, @p old_rows its rows before.
*/
void projectDataBase::insertLinkRows(QSqlQuery &insert, Element *element, const std::function<bool(const QUuid &)> &waiting,
									 const QList<std::pair<QUuid, int>> &old_rows)
{
	int ord = 0;
	for (const auto &link : rowsToWrite(element, waiting, old_rows))
	{
		insert.bindValue(QStringLiteral(":element_uuid"), element->uuid().toString());
		insert.bindValue(QStringLiteral(":linked_uuid"), link.first.toString());
		insert.bindValue(QStringLiteral(":group_index"), link.second >= 0 ? QVariant(link.second) : QVariant());
		insert.bindValue(QStringLiteral(":ord"), ord++);
		if (!insert.exec()) {
			qDebug() << "projectDataBase::insertLinkRows insert error : " << insert.lastError();
		}
	}
}

/**
	@brief projectDataBase::linkRowsOf
	@return the link rows of @p element: each partner and its contact group
	(-1 if none), in their order
*/
QList<std::pair<QUuid, int>> projectDataBase::linkRowsOf(const QUuid &element) const
{
	QList<std::pair<QUuid, int>> rows;
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT linked_uuid, group_index FROM link "
								 "WHERE element_uuid = :uuid ORDER BY ord, rowid"));
	query.bindValue(QStringLiteral(":uuid"), element.toString());
	if (query.exec())
		while (query.next())
			rows.append({QUuid(query.value(0).toString()),
						 query.value(1).isNull() ? -1 : query.value(1).toInt()});
	return rows;
}

/**
	@brief projectDataBase::partnersToLink
	@return the partners a symbol built links to (Element::initLink()): its
	link rows, in their order, then the symbols whose rows name it (no
	contact group: the group is the row owner's)
*/
QList<std::pair<QUuid, int>> projectDataBase::partnersToLink(const QUuid &element)
{
	flushLinks();
	QList<std::pair<QUuid, int>> partners = linkRowsOf(element);
	QSqlQuery query(m_data_base);
	query.prepare(QStringLiteral("SELECT element_uuid FROM link WHERE linked_uuid = :uuid ORDER BY rowid"));
	query.bindValue(QStringLiteral(":uuid"), element.toString());
	if (query.exec())
		while (query.next())
			partners.append({QUuid(query.value(0).toString()), -1});
	return partners;
}

/**
	@brief projectDataBase::waitingPartners
	@return the partners of @p element its link rows name among @p waiting,
	the symbols on folios not built (waitingSymbols()): those it is not
	linked to yet
*/
QSet<QUuid> projectDataBase::waitingPartners(const QUuid &element, const QSet<QUuid> &waiting)
{
	QSet<QUuid> partners;
	if (waiting.isEmpty()) {
		return partners;
	}
	flushLinks();
		//A partner built alone (Diagram::buildSymbols()) is built: its
		//folio, not built, still holds it
	for (const auto &row : linkRowsOf(element))
		if (waiting.contains(row.first) && waitingSymbols().contains(row.first))
			partners.insert(row.first);
	return partners;
}

/**
	@brief projectDataBase::flushLinks
	Write the link rows of every element queued by queueLinks()
*/
void projectDataBase::flushLinks()
{
	if (m_dirty_link_elements.isEmpty()) {
		return;
	}

	const auto dirty = m_dirty_link_elements;
	m_dirty_link_elements.clear();
		//The symbols on folios not built, looked up only when a row names
		//a partner not linked: finding them reads every such folio's rows
	std::optional<QSet<QUuid>> waiting_symbols;
	const auto waiting = [this, &waiting_symbols](const QUuid &uuid) {
		if (!waiting_symbols) {
			waiting_symbols = waitingSymbols();
		}
		return waiting_symbols->contains(uuid);
	};
	const bool own_transaction = m_data_base.transaction();
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM link WHERE element_uuid = :uuid"));
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral("INSERT INTO link (element_uuid, linked_uuid, group_index, ord) "
								  "VALUES (:element_uuid, :linked_uuid, :group_index, :ord)"));
	QList<QPointer<Element>> not_linked;
	for (const QPointer<Element> &element : dirty)
	{
		if (!element) {
			continue;
		}
		const bool placed = m_placed_elements.contains(element->uuid(), element);
			//A symbol not linked from its rows yet (Element::initLink())
			//keeps them as they are: a partner linking to it first has not
			//given it its contact groups. Written once it is linked.
		if (placed && m_holds_links && !element->savedLinkList().isEmpty()) {
			not_linked << element;
			continue;
		}
		QList<std::pair<QUuid, int>> old_rows;
		if (placed) {
			old_rows = linkRowsOf(element->uuid());
			if (old_rows.isEmpty()) {
				old_rows = element->savedLinkList();
			}
		}
		remove.bindValue(QStringLiteral(":uuid"), element->uuid().toString());
		if (!remove.exec()) {
			qDebug() << "projectDataBase::flushLinks remove error : " << remove.lastError();
		}
			//An element taken off its folio is unlinked first (findTerminals()
			//removeItem()), so it writes no rows here; one on a removed
			//folio is not, and writes none either.
		if (!placed) {
			continue;
		}
		insertLinkRows(insert, element, waiting, old_rows);
	}
	if (own_transaction) {
		m_data_base.commit();
	}
	m_dirty_link_elements << not_linked;
}

void projectDataBase::populateDiagramInfoTable()
{
	QSqlQuery query(m_data_base);
	query.exec("DELETE FROM diagram_info");

		//The folios' own data: folios() builds nothing
	for (auto *diagram : m_project->folios())
	{
		bindDiagramInfoValues(m_insert_diagram_info_query, diagram);

		if (!m_insert_diagram_info_query.exec()) {
			qDebug() << "projectDataBase::populateDiagramInfoTable insert error : " << m_insert_diagram_info_query.lastError();
		}
	}
}

/**
	@brief projectDataBase::populateConductorTable
	Populate the terminal and conductor tables. Terminals only matter here
	in the context of a conductor referencing them, so their population is
	folded into this method rather than tracked independently.
*/
void projectDataBase::populateConductorTable()
{
	QSqlQuery query(m_data_base);
	query.exec(QStringLiteral("DELETE FROM conductor"));
	query.exec(QStringLiteral("DELETE FROM terminal"));

	for (auto *diagram : m_project->folios())
	{
		if (m_kept_folios.contains(diagram)) {
			restoreKeptRows(QStringLiteral("terminal"), diagram,
							QStringLiteral("element_uuid IN (SELECT uuid FROM kept_element "
										   "WHERE diagram_uuid = :folio)"));
			restoreKeptRows(QStringLiteral("conductor"), diagram, QStringLiteral("diagram_uuid = :folio"));
			continue;
		}
		insertFolioConductorRows(diagram);
	}
}

/**
	@brief projectDataBase::insertFolioConductorRows
	Insert the conductor rows of the built folio @p diagram, and the
	terminal rows of their ends
*/
void projectDataBase::insertFolioConductorRows(Diagram *diagram)
{
	const auto conductor_list = diagram->conductors();
	for (auto *conductor : conductor_list)
	{
			//See addConductor(): only a terminal with no parent element is
			//skipped. A missing terminal uuid is handled by stableUuid().
		if (!conductor->terminal1->parentElement()
			|| !conductor->terminal2->parentElement()) {
			continue;
		}

		insertTerminal(conductor->terminal1);
		insertTerminal(conductor->terminal2);

		watchConductor(conductor);
		bindConductorValues(m_insert_conductor_query, conductor, diagram);
		if (!m_insert_conductor_query.exec()) {
			qDebug() << "projectDataBase::populateConductorTable insert error : " << m_insert_conductor_query.lastError();
		}
	}
}

/**
	@brief projectDataBase::terminalNameChanged
	Rewrite the name of the terminal @p terminal of @p element to
	@p name, the name its symbol's drawing reads now
	(@see Element::setTerminalLabel()).
	Nothing while updates are blocked, as every other writer, and nothing
	heard when no row holds the terminal anyway: a row written later is
	written from the live terminal, which already reads the new name.
	@param element uuid of the placed symbol the terminal belongs to
	@param terminal Terminal::stableUuid() of the terminal
	@param name the name the terminal reads now
*/
void projectDataBase::terminalNameChanged(const QUuid &element, const QUuid &terminal,
										  const QString &name)
{
	if (m_update_blocked || terminal.isNull() || element.isNull())
		return;
	m_update_terminal_name_query.bindValue(QStringLiteral(":uuid"), terminal.toString());
	m_update_terminal_name_query.bindValue(QStringLiteral(":element_uuid"), element.toString());
	m_update_terminal_name_query.bindValue(QStringLiteral(":name"), name);
	if (!m_update_terminal_name_query.exec()) {
		qDebug() << "projectDataBase::terminalNameChanged update error : " << m_update_terminal_name_query.lastError();
		return;
	}
	if (m_update_terminal_name_query.numRowsAffected() > 0)
		emit dataBaseUpdated();
}

/**
	@brief projectDataBase::insertTerminal
	Insert (or, if already present -- e.g. a junction shared by several
	conductors -- silently keep) @terminal in the terminal table.
	@param terminal
*/
void projectDataBase::insertTerminal(Terminal *terminal)
{
	const QList<Terminal *> terminals = terminal->parentElement()->terminals();
	QList<QPointF> points;
	for (const Terminal *t : terminals) {
		points << terminal->parentElement()->mapFromScene(t->dockConductor());
	}
	insertTerminal(terminal->stableUuid().toString(),
				   terminal->parentElement()->uuid().toString(),
				   terminal->name(),
				   terminalIndexes(points).value(terminals.indexOf(terminal)));
}

/**
	@brief projectDataBase::insertTerminal
	insertTerminal(Terminal *) from values rather than a live terminal.
*/
void projectDataBase::insertTerminal(const QString &uuid, const QString &element_uuid,
									 const QString &name, const QVariant &index)
{
	m_insert_terminal_query.bindValue(":uuid", uuid);
	m_insert_terminal_query.bindValue(":element_uuid", element_uuid);
	m_insert_terminal_query.bindValue(":name", name);
	m_insert_terminal_query.bindValue(":terminal_index", index);
	if (!m_insert_terminal_query.exec()) {
		qDebug() << "projectDataBase::insertTerminal insert error : " << m_insert_terminal_query.lastError();
	}
}

void projectDataBase::prepareQuery()
{
		//INSERT DIAGRAM
	m_insert_diagram_query = QSqlQuery(m_data_base);
	m_insert_diagram_query.prepare("INSERT INTO diagram (uuid, pos) VALUES (:uuid, :pos)");

		//REMOVE DIAGRAM (cascade first: element_info and terminal have no
		//diagram_uuid column of their own, so both are scoped through
		//element while the element rows for this diagram still exist).
	m_cascade_remove_element_info_query = QSqlQuery(m_data_base);
	m_cascade_remove_element_info_query.prepare(
		"DELETE FROM element_info WHERE element_uuid IN "
		"(SELECT uuid FROM element WHERE diagram_uuid = :uuid)");

	m_cascade_remove_terminal_query = QSqlQuery(m_data_base);
	m_cascade_remove_terminal_query.prepare(
		"DELETE FROM terminal WHERE element_uuid IN "
		"(SELECT uuid FROM element WHERE diagram_uuid = :uuid)");

	m_cascade_remove_conductor_query = QSqlQuery(m_data_base);
	m_cascade_remove_conductor_query.prepare(
		"DELETE FROM conductor WHERE diagram_uuid = :uuid");

	m_cascade_remove_element_query = QSqlQuery(m_data_base);
	m_cascade_remove_element_query.prepare(
		"DELETE FROM element WHERE diagram_uuid = :uuid");

		//The symbol information store and an element's link rows
	m_store_remove_query = QSqlQuery(m_data_base);
	m_store_remove_query.prepare(QStringLiteral("DELETE FROM element_information WHERE element_uuid = :uuid"));
	m_store_insert_query = QSqlQuery(m_data_base);
	m_store_insert_query.prepare(QStringLiteral("INSERT INTO element_information (element_uuid, ord, name, value, show) "
												"VALUES (:uuid, :ord, :name, :value, :show)"));
	m_conductor_properties_insert_query = QSqlQuery(m_data_base);
	m_conductor_properties_insert_query.prepare(QStringLiteral("INSERT OR REPLACE INTO conductor_properties (conductor_uuid, name, value) "
															   "VALUES (:uuid, :name, :value)"));
	m_conductor_property_remove_query = QSqlQuery(m_data_base);
	m_conductor_property_remove_query.prepare(QStringLiteral("DELETE FROM conductor_properties WHERE conductor_uuid = :uuid AND name = :name"));
	m_remove_links_query = QSqlQuery(m_data_base);
	m_remove_links_query.prepare(QStringLiteral("DELETE FROM link WHERE element_uuid = :uuid OR linked_uuid = :uuid"));

	m_remove_diagram_query = QSqlQuery(m_data_base);
	m_remove_diagram_query.prepare("DELETE FROM diagram WHERE uuid=:uuid");

		//DRAWING ITEMS. OR REPLACE: a row is rewritten in place on every
		//change, see writeDrawingItem().
	const QString drawing_columns("uuid, diagram_uuid, pos, x, y, width, height, group_uuid");
	const QString drawing_values(":uuid, :diagram_uuid, :pos, :x, :y, :width, :height, :group_uuid");
	m_insert_shape_query = QSqlQuery(m_data_base);
	m_insert_shape_query.prepare("INSERT OR REPLACE INTO shape (" + drawing_columns +
								 ", type, color, fill) VALUES (" + drawing_values +
								 ", :type, :color, :fill)");
	m_insert_independent_text_query = QSqlQuery(m_data_base);
	m_insert_independent_text_query.prepare("INSERT OR REPLACE INTO independent_text (" + drawing_columns +
											", text, rotation, text_width) VALUES (" + drawing_values +
											", :text, :rotation, :text_width)");
	m_insert_image_query = QSqlQuery(m_data_base);
	m_insert_image_query.prepare("INSERT OR REPLACE INTO image (" + drawing_columns +
								 ", pixel_width, pixel_height) VALUES (" + drawing_values +
								 ", :pixel_width, :pixel_height)");

		//INSERT DIAGRAM INFO
	m_insert_diagram_info_query = QSqlQuery(m_data_base);
	QStringList bind_diag_info_values;
	for (auto key : QETInformation::diagramInfoKeys()) {
		bind_diag_info_values << key.prepend(":");
	}
	QString insert_diag_info("INSERT INTO diagram_info (diagram_uuid, " +
				   QETInformation::diagramInfoKeys().join(", ") +
				   ") VALUES (:uuid, " +
				   bind_diag_info_values.join(", ") +
				   ")");
	m_insert_diagram_info_query.prepare(insert_diag_info);

		//UPDATE DIAGRAM INFO
	QString update_diagram_str("UPDATE diagram_info SET ");
	for (auto str : QETInformation::diagramInfoKeys()) {
		update_diagram_str.append(str % " = :" % str % ", ");
	}
	update_diagram_str.remove(update_diagram_str.length()-2, 2); //Remove the last ", "
	update_diagram_str.append(" WHERE diagram_uuid = :uuid");
	m_update_diagram_info_query = QSqlQuery(m_data_base);
	m_update_diagram_info_query.prepare(update_diagram_str);

		//UPDATE DIAGRAM ORDER
	m_diagram_order_changed = QSqlQuery(m_data_base);
	m_diagram_order_changed.prepare("UPDATE diagram SET pos = :pos WHERE uuid = :uuid");
	m_diagram_info_order_changed = QSqlQuery(m_data_base);
	m_diagram_info_order_changed.prepare("UPDATE diagram_info SET folio = :folio WHERE diagram_uuid = :uuid");

		//INSERT ELEMENT
	QString insert_element_query("INSERT INTO element (uuid, diagram_uuid, pos, type, sub_type, group_uuid, definition, sequence) "
								 "VALUES (:uuid, :diagram_uuid, :pos, :type, :sub_type, :group_uuid, :definition, :sequence)");
	m_insert_elements_query = QSqlQuery(m_data_base);
	m_insert_elements_query.prepare(insert_element_query);


		//INSERT ELEMENT INFO
	QStringList bind_values;
	for (auto key : QETInformation::elementInfoKeys()) {
		bind_values << key.prepend(":");
	}
	QString insert_element_info("INSERT INTO element_info (element_uuid," +
				   QETInformation::elementInfoKeys().join(", ") +
				   ") VALUES (:uuid," +
				   bind_values.join(", ") +
				   ")");
	m_insert_element_info_query = QSqlQuery(m_data_base);
	m_insert_element_info_query.prepare(insert_element_info);

		//REMOVE ELEMENT
	QString remove_element("DELETE FROM element WHERE uuid=:uuid");
	m_remove_element_query = QSqlQuery(m_data_base);
	m_remove_element_query.prepare(remove_element);

		//REMOVE ELEMENT INFO
		//element_info has no ON DELETE CASCADE (foreign keys aren't
		//enforced by this connection), so removeElement() must clear it
		//explicitly. Without this, the row is orphaned under the removed
		//element's uuid, and re-adding an element with that same uuid
		//later -- undo of this same removal, or a redo replaying it --
		//hits element_info's PRIMARY KEY constraint on element_uuid: the
		//element re-add succeeds, but its element_info insert silently
		//fails and is lost. removeDiagram()'s cascade already clears this
		//table when a whole folio goes, but that does not run for a
		//single element removed on its own.
	QString remove_element_info("DELETE FROM element_info WHERE element_uuid=:uuid");
	m_remove_element_info_query = QSqlQuery(m_data_base);
	m_remove_element_info_query.prepare(remove_element_info);

		//UPDATE ELEMENT INFO
	QString update_str("UPDATE element_info SET ");
	for (auto string : QETInformation::elementInfoKeys()) {
		update_str.append(string % " = :" % string % ", ");
	}
	update_str.remove(update_str.length()-2, 2); //Remove the last ", "
	update_str.append(" WHERE element_uuid = :uuid");
	m_update_element_query = QSqlQuery(m_data_base);
	m_update_element_query.prepare(update_str);

		//INSERT TERMINAL
	m_insert_terminal_query = QSqlQuery(m_data_base);
	m_insert_terminal_query.prepare("INSERT OR IGNORE INTO terminal (uuid, element_uuid, name, terminal_index) VALUES (:uuid, :element_uuid, :name, :terminal_index)");

		//A terminal row is written when its wire is, and never after, so
		//the name a placed symbol gives a terminal afterwards reaches the
		//row where it already is. Scoped to the element: every copy of a
		//symbol shares its terminals' uuids
	m_update_terminal_name_query = QSqlQuery(m_data_base);
	m_update_terminal_name_query.prepare("UPDATE terminal SET name = :name "
										 "WHERE uuid = :uuid AND element_uuid = :element_uuid");

		//INSERT CONDUCTOR
	m_insert_conductor_query = QSqlQuery(m_data_base);
	m_insert_conductor_query.prepare("INSERT INTO conductor (uuid, diagram_uuid, terminal1_uuid, terminal1_element_uuid, terminal2_uuid, terminal2_element_uuid, text) "
					  "VALUES (:uuid, :diagram_uuid, :terminal1_uuid, :terminal1_element_uuid, :terminal2_uuid, :terminal2_element_uuid, :text)");

		//UPDATE CONDUCTOR
	m_update_conductor_query = QSqlQuery(m_data_base);
	m_update_conductor_query.prepare(QStringLiteral("UPDATE conductor SET text = :text WHERE uuid = :uuid"));

		//REMOVE CONDUCTOR
	m_remove_conductor_query = QSqlQuery(m_data_base);
	m_remove_conductor_query.prepare("DELETE FROM conductor WHERE uuid=:uuid");
}

/**
	@brief projectDataBase::elementInfoToString
	@param elmt
	@return the element information in hash as key for the info name and value as the information value.
*/
QHash<QString, QString> projectDataBase::elementInfoToString(Element *elmt)
{
	QHash<QString, QString> hash; //Store the value for each columns
		//Read once: the label is worked out from its formula again on
		//every read (Element::withActualLabel()), so asking for each key
		//in turn would work it out once per key
	const DiagramContext informations = elmt->elementInformations();
	for (auto key : QETInformation::elementInfoKeys())
	{
		if (key == "label") {
			hash.insert(key, elmt->actualLabel());
		}
		else {
			hash.insert(key, informations[key].toString());
		}
	}

	return hash;
}

/**
	@brief projectDataBase::bindElementValues
	Bind one element's row for the element table.

	Shared by addElement() (a single element added to a live diagram) and
	populateElementTable() (a full rebuild), because those two used to bind
	the same row differently: the incremental path wrote
	kindInformations()["type"] into sub_type while the bulk path wrote
	elementData().masterTypeToString(). The element table therefore held
	different values depending on whether the project had been reloaded
	since the element was placed. One binder means live and reloaded agree
	by construction rather than by coincidence.

	The bulk path's values are the ones kept: they are what every already
	saved project contains, so nothing a reload produces changes.
	@param query : prepared insert query to bind into
	@param element : element to bind
	@param diagram : diagram holding @element
*/
void projectDataBase::bindElementValues(QSqlQuery &query, Element *element, Diagram *diagram)
{
	const auto element_data = element->elementData();
	query.bindValue(QStringLiteral(":uuid"), element->uuid().toString());
	query.bindValue(QStringLiteral(":diagram_uuid"), diagram->uuid().toString());
	query.bindValue(QStringLiteral(":pos"), diagram->convertPosition(element->scenePos()).toString());
	query.bindValue(QStringLiteral(":type"), element_data.typeToString());
	query.bindValue(QStringLiteral(":sub_type"), element_data.masterTypeToString());
	query.bindValue(QStringLiteral(":group_uuid"), groupValue(element));
	query.bindValue(QStringLiteral(":definition"), element->location().path());
	query.bindValue(QStringLiteral(":sequence"), sequenceValue(element->sequenceStruct()));
}

/**
	@brief projectDataBase::bindElementInfoValues
	Bind one element's row for the element info table.
	Shared by addElement() and populateElementInfoTable() for the same
	reason as bindElementValues().
	@param query : prepared insert query to bind into
	@param element : element to bind
*/
void projectDataBase::bindElementInfoValues(QSqlQuery &query, Element *element)
{
	query.bindValue(QStringLiteral(":uuid"), element->uuid().toString());
	const auto hash = elementInfoToString(element);
	for (const auto &key : hash.keys()) {
		query.bindValue(QStringLiteral(":") + key, hash.value(key));
	}
}

/**
	@brief projectDataBase::bindElementInfoValues
	bindElementInfoValues(QSqlQuery &, Element *) from values: the element's
	information and the label to store for it.
*/
void projectDataBase::bindElementInfoValues(QSqlQuery &query, const QString &element_uuid,
											const DiagramContext &informations,
											const QString &label)
{
	query.bindValue(QStringLiteral(":uuid"), element_uuid);
	for (const auto &key : QETInformation::elementInfoKeys()) {
		query.bindValue(QStringLiteral(":") + key,
						key == QLatin1String("label") ? label
													  : informations[key].toString());
	}
}

void projectDataBase::bindDiagramInfoValues(QSqlQuery &query, Diagram *diagram)
{
	bindDiagramInfoValues(query, diagram->uuid(), diagram->border_and_titleblock);
}

/**
	@brief projectDataBase::bindDiagramInfoValues
	bindDiagramInfoValues(QSqlQuery &, Diagram *) from a folio's uuid and its
	border and title block, which need not belong to a built folio.
*/
void projectDataBase::bindDiagramInfoValues(QSqlQuery &query, const QUuid &diagram_uuid,
											const BorderTitleBlock &border)
{
	bindDiagramInfoValues(query, diagram_uuid, border.titleblockInformation(), border.date());
}

/**
	@brief projectDataBase::bindDiagramInfoValues
	The same from a title block's information and date.
*/
void projectDataBase::bindDiagramInfoValues(QSqlQuery &query, const QUuid &diagram_uuid,
											const DiagramContext &infos, const QDate &date)
{
	query.bindValue(":uuid", diagram_uuid);

	for (auto key : QETInformation::diagramInfoKeys())
	{
		if (key == "date") {
				//The folio's own date, not the title block's text read
				//back: that text is the locale's short format, and where
				//it has a two-digit year (en_US "M/d/yy") toDate() reads
				//2010 back as 1910.
			query.bindValue(QStringLiteral(":date"), date);
		} else {
			auto value = infos.value(key);
			auto bind = key.prepend(":");
			query.bindValue(bind, value);
		}
	}
}

#ifdef QET_EXPORT_PROJECT_DB

/**
 * @brief projectDataBase::exportDb
 * Export the db, to a file.
 * @param db : database to export
 * @param parent : parent widget of a QDialog used in this function
 * @param caption : Title of the QDialog used in this function
 * @param dir : Default directory where the database must be saved.
 */
void projectDataBase::exportDb(projectDataBase *db,
			       QWidget *parent,
			       const QString &caption,
			       const QString &dir)
{
	auto caption_ = caption;
	if (caption_.isEmpty()) {
		caption_ = tr("Export the internal project database");
	}

	auto dir_ = dir;
	if(dir_.isEmpty()) {
		dir_ = db->project()->filePath();
		if (dir_.isEmpty()) {
			dir_ = QETApp::documentDir() % "/" % tr("untitled") % ".sqlite";
		} else {
			const QFileInfo project_file(dir_);
			dir_ = project_file.path() % "/" % project_file.completeBaseName() % ".sqlite";
		}
	}

#ifdef Q_OS_WASM
		//In the browser SQLite writes only to the page's in-memory file
		//system, never where the file dialog points: the copy is made
		//there, then handed to the browser as a download
	Q_UNUSED(caption_)
	QTemporaryDir wasm_dir;
	if (!wasm_dir.isValid()) {
		qWarning() << "Unable to export project database: no temporary folder";
		return;
	}
	auto path_ = wasm_dir.filePath(QStringLiteral("export.sqlite"));
#else
	auto path_ = QFileDialog::getSaveFileName(parent, caption_, dir_, "*.sqlite");
	if (path_.isNull()) {
		return;
	}
#endif

	// VACUUM INTO requires the destination not to exist. QFileDialog may ask
	// about overwriting, but it does not remove the existing file for us.
	if (QFile::exists(path_) && !QFile::remove(path_)) {
		qWarning() << "Unable to replace project database export:" << path_;
		return;
	}

	// VACUUM INTO creates a standalone copy of the current database without
	// requiring access to the SQLite driver's native connection handle.
	const auto escaped_path = path_.replace("'", "''");
	if (db->m_project) {
		db->m_project->loadFolios(); //the drawing tables need built folios
	}
	db->flushDrawingItems();
	db->flushLinks();
	db->flushElementPositions();
	db->flushElementTexts();
	db->flushCollections();
	db->flushFolioValues();
	db->flushCables();
	db->flushBridges();
	db->flushCircuits();
	db->flushConductorProperties();
		//VACUUM INTO cannot run inside the working copy's transaction
	db->endTransaction();
	QSqlQuery query(db->m_data_base);
	const bool exported = query.exec("VACUUM INTO '" % escaped_path % "'");
	if (!exported) {
		qWarning() << "Unable to export project database:" << query.lastError().text();
	}
	db->beginTransaction();
#ifdef Q_OS_WASM
	if (exported) {
		QFile file(wasm_dir.filePath(QStringLiteral("export.sqlite")));
		if (file.open(QIODevice::ReadOnly)) {
			QFileDialog::saveFileContent(file.readAll(), QFileInfo(dir_).fileName());
		} else {
			qWarning() << "Unable to read the exported project database";
		}
	}
	Q_UNUSED(parent)
#endif
}
#endif

/**
	@brief projectDataBase::foreignChildren
	@return the children of @p parent, a project (or a folio when @p folio)
	that this QET neither reads nor writes, each as the text of its XML, in
	their order. What a newer QET, or a fork, adds is among them: no format
	may lose it (QET-SQL-FORMAT-SCOPE.md 4.3). The children of older QETs
	that were dropped since (a misspelt <defaultcoductor>) are not.
*/
QStringList projectDataBase::foreignChildren(const QDomElement &parent, bool folio)
{
	static const QSet<QString> project_known{
		QStringLiteral("properties"), QStringLiteral("newdiagrams"), QStringLiteral("diagram"),
		QStringLiteral("collection"), QStringLiteral("titleblocktemplates"), QStringLiteral("usage"),
		QStringLiteral("wire_crossings"), QStringLiteral("auto_conductor"), QStringLiteral("symbol_texts"),
		QStringLiteral("designation_side"), QStringLiteral("contact_direction"),
		QStringLiteral("plant_location"), QStringLiteral("wire_shapes"), QStringLiteral("designation_display"),
		QStringLiteral("wire_ends"),
		QStringLiteral("wire_routes"),
		QStringLiteral("text_colors"),
		QStringLiteral("languages"),
		QStringLiteral("terminal_labelling"), QStringLiteral("wiring_rules"),
		QStringLiteral("chained_reports"), QStringLiteral("style"),
		QStringLiteral("terminal_strip_layout"), QStringLiteral("strip_break"),
		QStringLiteral("reverse_levels"), QStringLiteral("terminal_plan_sheet"),
		QStringLiteral("terminal_strips"),
		QStringLiteral("cables"), QStringLiteral("bridges"), QStringLiteral("circuits"),
			//Written only when not empty or not the default: if they were
			//kept as foreign, deleting them would not last past a save
		QStringLiteral("devicetype_rules"), QStringLiteral("devicetypes"), QStringLiteral("contact_ids"),
		QStringLiteral("conductor_plant_counters"), QStringLiteral("potentialtypes"),
		QStringLiteral("cell_origin")};
	static const QSet<QString> folio_known{
		QStringLiteral("defaultconductor"), QStringLiteral("elements"), QStringLiteral("conductors"),
		QStringLiteral("inputs"), QStringLiteral("images"), QStringLiteral("shapes"),
		QStringLiteral("tables"), QStringLiteral("dimensions"), QStringLiteral("layout_boxes"),
		QStringLiteral("properties"),
		QStringLiteral("terminal_strip_items"),
		QStringLiteral("elementautonumfoliosequentials"),
		QStringLiteral("conductorautonumfoliosequentials"),
			//Dropped by earlier QETs, still found in old files
		QStringLiteral("defaultcoductor"), QStringLiteral("autonum"), QStringLiteral("diagram")};
	const QSet<QString> &known = folio ? folio_known : project_known;
	QStringList blocks;
	for (QDomElement child = parent.firstChildElement() ; !child.isNull() ; child = child.nextSiblingElement()) {
		const QString tag = child.tagName();
		if (known.contains(tag) || tag.startsWith(QLatin1String("qetz-"))) continue;
		QString text;
		QTextStream stream(&text);
		child.save(stream, -1);
		blocks << text;
	}
	return blocks;
}

/**
	@brief projectDataBase::storeForeignBlocks
	Keep @p blocks (foreignChildren()) as the unknown blocks of @p owner
	(project_owner, or a folio's uuid), in the foreign_block table.
*/
void projectDataBase::storeForeignBlocks(const QString &owner, const QStringList &blocks)
{
	if (m_foreign_blocks.value(owner) == blocks) return;
	if (blocks.isEmpty()) m_foreign_blocks.remove(owner);
	else m_foreign_blocks.insert(owner, blocks);
	QSqlQuery remove(m_data_base);
	remove.prepare(QStringLiteral("DELETE FROM foreign_block WHERE owner = :owner"));
	remove.bindValue(QStringLiteral(":owner"), owner);
	if (!remove.exec()) {
		qDebug() << "projectDataBase::storeForeignBlocks remove error : " << remove.lastError();
	}
	QSqlQuery insert(m_data_base);
	insert.prepare(QStringLiteral("INSERT INTO foreign_block (owner, ord, content) VALUES (:owner, :ord, :content)"));
	for (int i = 0 ; i < blocks.size() ; ++i) {
		insert.bindValue(QStringLiteral(":owner"), owner);
		insert.bindValue(QStringLiteral(":ord"), i);
		insert.bindValue(QStringLiteral(":content"), blocks.at(i));
		if (!insert.exec()) {
			qDebug() << "projectDataBase::storeForeignBlocks insert error : " << insert.lastError();
		}
	}
}

/**
	@return the unknown blocks of @p owner (storeForeignBlocks())
*/
QStringList projectDataBase::foreignBlocks(const QString &owner) const
{
	return m_foreign_blocks.value(owner);
}

/**
	@return the unknown blocks of @p owner that @p db holds, read from
	its table alone (toDocument())
*/
QStringList projectDataBase::foreignBlocksOf(const QSqlDatabase &db, const QString &owner)
{
	QStringList blocks;
	QSqlQuery query(db);
	query.setForwardOnly(true);
	query.prepare(QStringLiteral("SELECT content FROM foreign_block WHERE owner = :owner ORDER BY ord"));
	query.bindValue(QStringLiteral(":owner"), owner);
	if (query.exec())
		while (query.next()) blocks << query.value(0).toString();
	return blocks;
}

/**
	Add @p blocks to @p parent, as the children they were, unless
	@p parent already has a child of that name (a QET that now knows the
	block writes it itself).
*/
void projectDataBase::appendForeignBlocks(QDomElement &parent, const QStringList &blocks)
{
	for (const QString &text : blocks) {
		QDomDocument part;
		if (!part.setContent(text, QDomDocument::ParseOption::PreserveSpacingOnlyNodes)) continue;
		const QDomElement block = part.documentElement();
		if (!parent.firstChildElement(block.tagName()).isNull()) continue;
		parent.appendChild(parent.ownerDocument().importNode(block, true));
	}
}
