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
#include "qetscriptapi.h"

#include <QRegularExpression>
#include <optional>

#include <ElementsCollection/elementslocation.h>
#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <cli_export.h>
#include <copyfragment.h>
#include <dataBase/qetdbfile.h>
#include <diagram.h>
#include <bomexport.h>
#include <cablelist/cablelistrows.h>
#include <cablelist/cablequerywidget.h>
#include <terminallist/terminallistrows.h>
#include <dataBase/ui/elementquerywidget.h>
#include <dataBase/ui/summaryquerywidget.h>
#include <diagramcontent.h>
#include <diagramview.h>
#include <factory/elementfactory.h>
#include <factory/elementpicturefactory.h>
#include <imagedrop.h>
#include <factory/qetgraphicstablefactory.h>
#include <factory/ui/addtabledialog.h>
#include <qet.h>
#include <qetgraphicsitem/ViewItem/qetgraphicstableitem.h>
#include <qetgraphicsitem/ViewItem/projectdbmodel.h>
#include <textclearance.h>
#include <qetgraphicsitem/element.h>
#include <qetmessagebox.h>
#include <dataBase/projectdatabase.h>
#include <qetapp.h>
#include <qetproject.h>
#include <projectlock.h>
#include <qetresult.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/conductortextitem.h>
#include <conductorsegment.h>
#include <conductorrouter.h>
#include <qetgraphicsitem/diagramimageitem.h>
#include <utils/qetsettings.h>
#include "assistantinfo.h"
#include "../panel/panel3d.h"
#include "../panel/panelbuilder.h"
#include "../panel/panelcheck.h"
#include "../panel/panelcommands.h"
#include "../panel/paneldxf.h"
#include "../panel/panellayout.h"
#include "../panel/panelwiring.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

// See diagrameventaddpdf.h: a missing QtPdf module (or Qt < 6.4) is not
// fatal at build time, so addPdfPage() is always declared -- a script
// asking qet.addPdfPage exists must never get "not a function" for a
// reason it has no way to discover -- and logs a clear refusal instead of
// failing to compile.
#ifdef QET_HAS_QTPDF
#include <QPdfDocument>
#include <QPainter>
#endif
#include <QPageSize>
#include <cmath>
#include <qetgraphicsitem/diagramtextitem.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QtMath>
#include <qetgraphicsitem/qetshapeitem.h>
#include <undocommand/mirrorselectioncommand.h>
#include <undocommand/promoteshapecommand.h>
#include <TerminalStrip/UndoCommand/addterminalstripcommand.h>
#include <TerminalStrip/UndoCommand/addterminaltostripcommand.h>
#include <TerminalStrip/UndoCommand/bridgeterminalscommand.h>
#include <TerminalStrip/UndoCommand/changeterminalstripdata.h>
#include <TerminalStrip/UndoCommand/groupterminalscommand.h>
#include <TerminalStrip/UndoCommand/sortterminalstripcommand.h>
#include <TerminalStrip/GraphicsItem/terminalstripitem.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/terminalstripbridge.h>
#include <undocommand/changeelementdatacommand.h>
#include <autoNum/autonumschemecommand.h>
#include <autoNum/elementautonumschemecommand.h>
#include <autoNum/assignvariables.h>
#include <autoNum/numerotationcontext.h>
#include <borderproperties.h>
#include <titleblock/templatescollection.h>
#include <titleblocktemplate.h>
#include <textanchor.h>
#include <ui/titleblockpropertieswidget.h>
#include <diagramcommands.h>
#include <placerename.h>
#include <symboltextplacement.h>
#include <qetgraphicsitem/terminal.h>
#include <qetgraphicsitem/terminalelement.h>
#include <qetinformation.h>
#include <titleblockproperties.h>
#include <undocommand/addgraphicsobjectcommand.h>
#include <undocommand/addelementtextcommand.h>
#include <undocommand/changeelementinformationcommand.h>
#include <undocommand/changetitleblockcommand.h>
#include <undocommand/deleteqgraphicsitemcommand.h>
#include <undocommand/linkelementcommand.h>
#include <undocommand/removediagramcommand.h>
#include <utils/conductorcreator.h>

#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QDir>
#include <QDomDocument>
#include <QFileInfo>
#include <cable/addcablecommand.h>
#include <cable/cable.h>
#include <cable/cablemanager.h>
#include <cable/cablepart.h>
#include <cable/editcablecommand.h>
#include <utils/qetutils.h>
#include <QFont>
#include <QSet>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QTextDocument>
#include <QTextStream>
#include <QUndoCommand>

QetScriptApi::QetScriptApi(QETProject *project, DiagramView *view, QObject *parent) :
	QObject(parent),
	m_project(project),
	m_view(view)
{
}

QString QetScriptApi::projectTitle() const
{
	return m_project ? m_project->title() : QString();
}

QString QetScriptApi::filePath() const
{
	return m_project ? m_project->filePath() : QString();
}

int QetScriptApi::folioCount() const
{
	return m_project ? m_project->folios().count() : 0;
}

/**
	@brief QetScriptApi::currentFolio
	The index of the folio on screen, so a script started from the editor
	acts where the user is looking. With no view (--run) there is no such
	folio, and the first one stands in for it so a script written for the
	editor can still be tried headless; -1 if the project has none.
*/
/**
	@brief QetScriptApi::apiSignatures
	Every call a script can make, as "returnType name(type param, ...)",
	read from the meta-object rather than written out by hand, so the list
	is the one this build has and cannot drift from it: for a person
	writing a script, and for an assistant that has to write one without
	the source at hand. A call with default arguments is listed once, with
	all of them.
*/
QStringList QetScriptApi::apiSignatures() const
{
	return signatures();
}

/**
	@brief QetScriptApi::signatures
	apiSignatures() without a script running: what qet-assistant.json lists
	for an assistant before it has run anything.
*/
QStringList QetScriptApi::signatures()
{
	QStringList list;
	const QMetaObject *meta = &staticMetaObject;
	for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
		const QMetaMethod method = meta->method(i);
		if (method.methodType() != QMetaMethod::Method
		    || method.access() != QMetaMethod::Public
		    || (method.attributes() & QMetaMethod::Cloned)) {
			continue;
		}
		const QList<QByteArray> types = method.parameterTypes();
		const QList<QByteArray> names = method.parameterNames();
		QStringList params;
		for (int p = 0; p < types.size(); ++p) {
			params << QString::fromLatin1(types.at(p) + ' ' + names.value(p));
		}
		list << QStringLiteral("%1 %2(%3)")
			.arg(QString::fromLatin1(method.typeName()),
			     QString::fromLatin1(method.name()),
			     params.join(QStringLiteral(", ")));
	}
	return list;
}

int QetScriptApi::currentFolio() const
{
	if (!m_project) return -1;
	const QList<Diagram *> diagrams = m_project->folios();
	if (m_view && m_view->diagram()) {
		return diagrams.indexOf(m_view->diagram());
	}
	return diagrams.isEmpty() ? -1 : 0;
}

QString QetScriptApi::folioTitle(int index) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (index < 0 || index >= diagrams.count()) return QString();
	return diagrams.at(index)->title();
}

/**
	@brief QetScriptApi::folioUuid
	The uuid of the folio at @p index, or an empty string.
	The uuid is what to hold across an edit; the index is what the other
	calls take, and it shifts when a folio is added, removed or moved.
*/
QString QetScriptApi::folioUuid(int index) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (index < 0 || index >= diagrams.count()) return QString();
	return diagrams.at(index)->uuid().toString();
}

/**
	@brief QetScriptApi::folioIndex
	The current index of the folio carrying @p uuid, or -1. No two folios
	of a project carry the same uuid: a clash is renewed on load.
*/
int QetScriptApi::folioIndex(const QString &uuid) const
{
	if (!m_project) return -1;
	const QUuid wanted(uuid);
	if (wanted.isNull()) return -1;
	const QList<Diagram *> diagrams = m_project->folios();
	for (int i = 0 ; i < diagrams.count() ; ++i) {
		if (diagrams.at(i)->uuid() == wanted) return i;
	}
	return -1;
}

int QetScriptApi::elementCount(int folioIndex) const
{
	if (!m_project) return 0;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return 0;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return content.m_elements.count();
}

int QetScriptApi::conductorCount(int folioIndex) const
{
	if (!m_project) return 0;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return 0;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return content.conductors(DiagramContent::AnyConductor).count();
}

/**
	@brief QetScriptApi::runFlag
	Build a CLIExport::run() argument list from this project's own file
	path plus @p args, and run it. Reopens the project from disk -- see the
	class comment for why that trade-off was made.
	@param flag one of the --export-* / --resave / --set-titleblock flags
	@param args the flag's own positional arguments (output path, etc.)
	@return true if CLIExport::run() returned 0 (success)
*/
bool QetScriptApi::runFlag(const QString &flag, const QStringList &args)
{
	if (!m_project) {
		log(QStringLiteral("qet.%1: no project").arg(flag));
		return false;
	}
	const QString path = m_project->filePath();
	if (path.isEmpty()) {
		log(QStringLiteral("qet.%1: project has no file path -- save it first").arg(flag));
		return false;
	}
	QStringList full_args;
	full_args << flag << path << args;
		//The project's own file, which this session has locked, is no conflict
	if (m_project->lock() && m_project->lock()->isHeld() && args.value(0) == path)
		full_args << QStringLiteral("--ignore-lock");

	if (m_view)
	{
		// Interactive "Run Script...": CLIExport::run() opens a second,
		// temporary QETProject on the same file the GUI already has open.
		// Backups are only disabled on the headless --run path (main.cpp);
		// here that second, short-lived project would otherwise manage its
		// own KAutoSaveFile for the same path as the user's real, already
		// open project, racing it and risking a stale-restore prompt next
		// launch. Disable backups for just this one export and restore
		// them right after -- the headless path must never see this
		// change, since it depends on backups staying off for the whole
		// run (see the crash note next to the other setBackupEnabled(false)
		// call in main.cpp).
		QETProject::setBackupEnabled(false);
		const int result = CLIExport::run(full_args);
		QETProject::setBackupEnabled(true);
		return result == 0;
	}

	return CLIExport::run(full_args) == 0;
}

bool QetScriptApi::exportPdf(const QString &output, bool showTerminals)
{
	QStringList args{output};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-pdf"), args);
}

bool QetScriptApi::exportPng(const QString &outDir, bool showTerminals)
{
	QStringList args{outDir};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-png"), args);
}

bool QetScriptApi::exportSvg(const QString &outDir, bool showTerminals)
{
	QStringList args{outDir};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-svg"), args);
}

bool QetScriptApi::exportDxf(const QString &outDir, bool showTerminals)
{
	QStringList args{outDir};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-dxf"), args);
}

bool QetScriptApi::exportCables(const QString &output)
{
	return runFlag(QStringLiteral("--export-cables"), {output});
}

bool QetScriptApi::exportWires(const QString &output)
{
	return runFlag(QStringLiteral("--export-wires"), {output});
}

bool QetScriptApi::exportBom(const QString &output, bool noSlaves,
							 bool noJunctions)
{
	QStringList args{output};
	if (noSlaves) args << QStringLiteral("--no-slaves");
	if (noJunctions) args << QStringLiteral("--no-junctions");
	return runFlag(QStringLiteral("--export-bom"), args);
}

/**
	@brief QetScriptApi::exportCableList
	Write the cable list of this project to @p output as CSV -- the same
	bytes the "Exporter la liste des câbles au format CSV" action writes,
	every column of CableList, every cable of the project. Written from
	the project in memory rather than through runFlag(): the rows are
	worked out from the cables themselves, there is no CLI flag and no
	reopening of the file to do it through.
	@param output path of the file to write
	@return true when the file was written
*/
bool QetScriptApi::exportCableList(const QString &output)
{
	if (!m_project) {
		log(QStringLiteral("qet.exportCableList: no project"));
		return false;
	}
	QString error;
	if (!BomExport::writeCsv(output, CableList::toCsv(m_project), &error)) {
		log(QStringLiteral("qet.exportCableList: %1").arg(error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::exportTerminalList
	Write the terminal list of this project to @p output as CSV -- the
	same bytes the "Export the terminal list to CSV format" action of the
	diagram editor writes with its own parts at their defaults: every
	default column, the header line, the rows by label rather than in
	plan order. Written from the project in memory rather than through
	runFlag(): there is no CLI flag for it and no reopening of the file
	to do it through.
	@param output path of the file to write
	@return true when the file was written
*/
bool QetScriptApi::exportTerminalList(const QString &output)
{
	if (!m_project) {
		log(QStringLiteral("qet.exportTerminalList: no project"));
		return false;
	}
	QString error;
	const QByteArray csv = TerminalList::toCsv(
				m_project, QStringList(), true, false);
	if (!BomExport::writeCsv(output, csv, &error)) {
		log(QStringLiteral("qet.exportTerminalList: %1").arg(error));
		return false;
	}
	return true;
}

bool QetScriptApi::exportWiring(const QString &output)
{
	return runFlag(QStringLiteral("--export-wiring"), {output});
}

bool QetScriptApi::exportNets(const QString &output)
{
	return runFlag(QStringLiteral("--export-nets"), {output});
}

bool QetScriptApi::exportLinks(const QString &output)
{
	return runFlag(QStringLiteral("--export-links"), {output});
}

bool QetScriptApi::exportInfo(const QString &output)
{
	return runFlag(QStringLiteral("--info"), output.isEmpty() ? QStringList{} : QStringList{output});
}

bool QetScriptApi::setTitleBlock(const QString &output, const QStringList &assignments)
{
	QStringList args{output};
	args << assignments;
	return runFlag(QStringLiteral("--set-titleblock"), args);
}

/**
	@brief QetScriptApi::saveFromDatabase
	Write @p output from the project database alone (QET-SQL-FORMAT S3z1).
	@return false if the database could not be copied or the file written
*/
bool QetScriptApi::saveFromDatabase(const QString &output)
{
	if (!m_project || output.isEmpty()) return false;
	QString error;
	if (!m_project->dataBase()->writeProjectFromDatabase(output, &error)) {
		log(QStringLiteral("qet.saveFromDatabase: %1").arg(error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::save
	Write this project's own current in-memory state -- unlike every export
	method above, this does NOT go through runFlag()/CLIExport::run(): that
	reopens the project fresh from its file on disk, which would never see
	any addElement()/setElementPosition()/moveElement()/deleteElement() this
	script made, only silently rewrite the file exactly as it already was.
	Caught by testing this against a script that added an element and
	called save(): the element counted correctly in memory but the saved
	file didn't have it, since the old implementation opened an unrelated,
	unmodified second copy of the project to write.

	With no output path, this goes through QETProject::write() -- the same
	path "Enregistrer" uses -- so it honours read-only mode the same way,
	updates saveddate/savedtime, and clears the modified flag. A plain
	QFile write used to skip all of that and could tear the file on an
	interruption, where write() goes through QET::writeXmlFile()'s
	QSaveFile. With an explicit output path this is a save to a different
	file, so it goes through QET::writeXmlFile() directly without touching
	the project's own filePath() or read-only state, the same way "Save As"
	targeting a writable location is allowed even for a project opened
	read-only.
	An output path ending in .qetdb is written as one, keeping the history
	the project's file keeps (QETProject::writeDatabaseFile()).
	@param output path to write to; the project's own file path if empty
	@return false if there is no output path to use, or the write failed
*/
bool QetScriptApi::save(const QString &output)
{
	if (!m_project) return false;

		//Not onto a file someone else has open (their lock beside it); the
		//lock this project holds itself is no conflict
	{
		const QString target = output.isEmpty() ? m_project->filePath() : output;
		const ProjectLock::Holder holder = target.isEmpty() ? ProjectLock::Holder()
			: ProjectLock::liveHolder(target, m_project->lock() ? m_project->lock()->session() : QString());
		if (holder.valid) {
			log(QStringLiteral("qet.save: %1 is open by %2 on %3 (lock file %4); not written -- pass another output path")
				.arg(target, holder.user, holder.host, ProjectLock::lockPathFor(target)));
			return false;
		}
	}

	if (output.isEmpty())
	{
		if (m_project->filePath().isEmpty()) {
			log(QStringLiteral("qet.save: no output path given and the project has none of its own -- pass one"));
			return false;
		}
		const QETResult result = m_project->write();
		if (!result.isOk()) {
			log(QStringLiteral("qet.save: %1").arg(result.errorMessage()));
			return false;
		}
		return true;
	}

	QString error_message;
	if (QetDbFile::isDatabasePath(output)
			? !m_project->writeDatabaseFile(output, &error_message)
			: QETProject::isContainerPath(output)
			? !m_project->writeContainerFile(output, &error_message)
			: ![&]() { QDomDocument xml_doc(m_project->toXml());
					   return QET::writeXmlFile(xml_doc, output, &error_message); }()) {
		log(QStringLiteral("qet.save: %1").arg(error_message));
		return false;
	}
	return true;
}

void QetScriptApi::log(const QString &message)
{
	QTextStream(stderr) << message << "\n";
	if (m_live_log) m_live_log->append(message);
}

/**
	@brief QetScriptApi::setLive
	A run asked for by an assistant (LiveServer): what the script logs is
	collected in @p log for the answer, and a message box -- which would
	wait for someone who did not ask for it -- is logged instead.
*/
void QetScriptApi::setLive(QStringList *log)
{
	m_live_log = log;
}

/**
	@brief QetScriptApi::unbuiltInformation
	@return the information of the symbol @p elementUuid on the folio
	@p folioIndex when that folio is not built (lazy folios) and the
	symbol's information can be read and changed through the project
	database alone (projectDataBase::canEditUnbuilt()); nothing otherwise,
	the folio to be built
*/
std::optional<DiagramContext> QetScriptApi::unbuiltInformation(int folioIndex, const QString &elementUuid) const
{
	if (!m_project || folioIndex < 0 || folioIndex >= m_project->folios().count()) return std::nullopt;
	Diagram *folio = m_project->folios().at(folioIndex);
	const QUuid uuid(elementUuid);
	projectDataBase *database = m_project->dataBase();
	if (folio->isLoaded() || !database->rowsFromDocument()
			|| !database->folioUuidsOfElements({uuid}).contains(folio->uuid())
			|| !database->canEditUnbuilt(uuid)) {
		return std::nullopt;
	}
	return database->elementInformation(uuid);
}

/**
	@brief QetScriptApi::built
	@return @p folio, built if it was not yet (lazy folios), as showing
	it builds it: what a call reading or changing its items needs. A
	folio's own data (title block, border, wire defaults) needs no build.
*/
Diagram *QetScriptApi::built(Diagram *folio) const
{
	if (folio && m_project)
		m_project->buildFolioToShow(folio);
	return folio;
}

/**
	@brief QetScriptApi::findElement
	@param folioIndex
	@param elementUuid as returned by addElement(), or read from the
	element's own uuid attribute
	@return the matching element on that folio, or nullptr
*/
Element *QetScriptApi::findElement(int folioIndex, const QString &elementUuid) const
{
	if (!m_project) return nullptr;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return nullptr;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Element *elmt : std::as_const(content.m_elements)) {
		if (elmt->uuid().toString() == elementUuid)
			return elmt;
	}
	return nullptr;
}

Terminal *QetScriptApi::findTerminal(int folioIndex, const QString &elementUuid,
									 int terminalIndex, const QString &caller)
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) {
		log(QStringLiteral("qet.%1: no element %2 on folio %3").arg(caller, elementUuid).arg(folioIndex));
		return nullptr;
	}
	const QList<Terminal *> terminals = element->terminals();
	if (terminalIndex < 0 || terminalIndex >= terminals.count()) {
		log(QStringLiteral("qet.%1: %2 has %3 terminal(s), no index %4")
			.arg(caller, element->name()).arg(terminals.count()).arg(terminalIndex));
		return nullptr;
	}
	return terminals.at(terminalIndex);
}

/**
	@brief QetScriptApi::findConductor
	The single conductor attached to a terminal, or nullptr.

	Conductors carry no persisted uuid, and the terminal1/terminal2 ids the
	file uses for their ends are folio-scoped integers QElectroTech
	renumbers on every save, so a conductor has no name that survives a
	save/load cycle. Naming one by a terminal it is attached to does, and
	it reads the way the question is usually asked ("the wire on A1 of
	KM1"). A terminal with several conductors on it does not name one, so
	refuse rather than silently take the first.
*/
Conductor *QetScriptApi::findConductor(int folioIndex, const QString &elementUuid,
									   int terminalIndex, const QString &caller)
{
	Terminal *terminal = findTerminal(folioIndex, elementUuid, terminalIndex, caller);
	if (!terminal) return nullptr;
	const QList<Conductor *> conductors = terminal->conductors();
	if (conductors.isEmpty()) {
		log(QStringLiteral("qet.%1: terminal %2 of %3 has no conductor on it")
			.arg(caller).arg(terminalIndex).arg(elementUuid));
		return nullptr;
	}
	if (conductors.count() > 1) {
		log(QStringLiteral("qet.%1: terminal %2 of %3 carries %4 conductors, so it does "
						   "not name one -- use a terminal with a single conductor")
			.arg(caller).arg(terminalIndex).arg(elementUuid).arg(conductors.count()));
		return nullptr;
	}
	return conductors.first();
}

namespace {

/**
	Read or write one named conductor property. The names are the ones the
	project file uses for the same fields (ConductorProperties::toXml), so
	that what a script sets is what a reader of the .qet sees, rather than
	a third spelling invented here.
*/
QString conductorPropertyValue(const ConductorProperties &p, const QString &name)
{
	if (name == QLatin1String("num"))               return p.text;
	if (name == QLatin1String("formula"))           return p.m_formula;
	if (name == QLatin1String("function"))          return p.m_function;
	if (name == QLatin1String("bus"))               return p.m_bus;
	if (name == QLatin1String("cable"))             return p.m_cable;
	if (name == QLatin1String("tension_protocol"))  return p.m_tension_protocol;
	if (name == QLatin1String("conductor_color"))   return p.m_wire_color;
	if (name == QLatin1String("conductor_section")) return p.m_wire_section;
	if (name == QLatin1String("color"))             return p.color.name();
	if (name == QLatin1String("text_color"))        return p.text_color.name();
	if (name == QLatin1String("color2"))            return p.m_color_2.name();
	if (name == QLatin1String("bicolor"))           return p.m_bicolor ? QStringLiteral("true") : QStringLiteral("false");
	if (name == QLatin1String("dash-size"))         return QString::number(p.m_dash_size);
	if (name == QLatin1String("condsize"))          return QString::number(p.cond_size);
	if (name == QLatin1String("numsize"))           return QString::number(p.text_size);
	if (name == QLatin1String("displaytext"))       return p.m_show_text ? QStringLiteral("true") : QStringLiteral("false");
	if (name == QLatin1String("style")) {
		if (p.style == Qt::DashLine)    return QStringLiteral("dashed");
		if (p.style == Qt::DashDotLine) return QStringLiteral("dashdotted");
		return QStringLiteral("normal");
	}
	return QString();
}

/**
	@return what to log when setConductorPropertyValue() refuses @p value
	for @p name on a wire holding @p p
*/
QString refusedConductorValue(const QString &caller, const ConductorProperties &p,
							  const QString &name, const QString &value)
{
	if (name == QLatin1String("conductor_section") && p.m_section_from_cable)
		return QStringLiteral("qet.%1: this wire is a core of cable %2 and shows the "
							  "cross-section of that cable; change it on the cable")
			.arg(caller, p.m_cable);
	return QStringLiteral("qet.%1: '%2' is not a valid value for %3").arg(caller, value, name);
}

bool setConductorPropertyValue(ConductorProperties &p, const QString &name, const QString &value)
{
	if (name == QLatin1String("num"))               { p.text = value; return true; }
	if (name == QLatin1String("formula"))           { p.m_formula = value; return true; }
	if (name == QLatin1String("function"))          { p.m_function = value; return true; }
	if (name == QLatin1String("bus"))               { p.m_bus = value; return true; }
	if (name == QLatin1String("cable"))             { p.m_cable = value; return true; }
	if (name == QLatin1String("tension_protocol"))  { p.m_tension_protocol = value; return true; }
	if (name == QLatin1String("conductor_color"))   { p.m_wire_color = value; return true; }
	if (name == QLatin1String("conductor_section")) {
			//A core shows the section its cable gives, which the next
			//pass over the cables would write back: change it on the
			//cable (@see ConductorProperties::m_section_from_cable)
		if (p.m_section_from_cable) return value == p.m_wire_section;
		p.m_wire_section = value;
		return true;
	}
	// The two real colours are QColor, not free text: an unparseable name
	// would otherwise be stored as an invalid colour and drawn as black.
	if (name == QLatin1String("color") || name == QLatin1String("text_color")
		|| name == QLatin1String("color2"))
	{
		const QColor c(value);
		if (!c.isValid()) return false;
		if (name == QLatin1String("color")) p.color = c;
		else if (name == QLatin1String("color2")) p.m_color_2 = c;
		else p.text_color = c;
		return true;
	}
	if (name == QLatin1String("bicolor") || name == QLatin1String("displaytext"))
	{
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) return false;
		(name == QLatin1String("bicolor") ? p.m_bicolor : p.m_show_text) = (v == QLatin1String("true"));
		return true;
	}
	if (name == QLatin1String("dash-size") || name == QLatin1String("numsize"))
	{
		bool ok = false;
		const int n = value.toInt(&ok);
		if (!ok || n < 1) return false;
		(name == QLatin1String("dash-size") ? p.m_dash_size : p.text_size) = n;
		return true;
	}
	if (name == QLatin1String("condsize"))
	{
		bool ok = false;
		const double d = value.toDouble(&ok);
		if (!ok || d <= 0) return false;
		p.cond_size = d;
		return true;
	}
	if (name == QLatin1String("style"))
	{
		// The three the file format can express (ConductorProperties::readStyle);
		// any other Qt pen style would be written back as a solid line.
		if (value == QLatin1String("normal"))          p.style = Qt::SolidLine;
		else if (value == QLatin1String("dashed"))     p.style = Qt::DashLine;
		else if (value == QLatin1String("dashdotted")) p.style = Qt::DashDotLine;
		else return false;
		return true;
	}
	return false;
}

const QStringList &conductorPropertyNames()
{
	static const QStringList names {
		QStringLiteral("num"), QStringLiteral("formula"), QStringLiteral("function"),
		QStringLiteral("bus"), QStringLiteral("cable"), QStringLiteral("tension_protocol"),
		QStringLiteral("conductor_color"), QStringLiteral("conductor_section"),
		QStringLiteral("color"), QStringLiteral("text_color"), QStringLiteral("color2"),
		QStringLiteral("bicolor"), QStringLiteral("style"), QStringLiteral("dash-size"),
		QStringLiteral("condsize"), QStringLiteral("numsize"), QStringLiteral("displaytext")};
	return names;
}

} // namespace

bool QetScriptApi::setInfoKey(int folioIndex, const QString &elementUuid,
							  const QString &key, const QString &value, const QString &caller)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (key.isEmpty()) {
		log(QStringLiteral("qet.%1: empty information key").arg(caller));
		return false;
	}
	if (key == QETInformation::ELMT_FORMULA_ID) {
		log(QStringLiteral("qet.%1: \"%2\" is internal, follow a numbering with numberElement()")
				.arg(caller, key));
		return false;
	}
		//A symbol on a folio not built whose information nothing else
		//shows is changed through the project database, its folio left
		//unbuilt (stage D5)
	if (key != QETInformation::ELMT_FORMULA) {
		if (const auto stored = unbuiltInformation(folioIndex, elementUuid)) {
			if (stored->value(key).toString() == value) return true; // nothing to push
			DiagramContext new_info = *stored;
			new_info.addValue(key, value);
			m_project->undoStack()->push(new ChangeStoredElementInformationCommand(
											 m_project, QUuid(elementUuid), *stored, new_info));
			return true;
		}
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	const DiagramContext old_info = element->elementInformations();
	if (old_info.value(key).toString() == value) return true; // nothing to push
	DiagramContext new_info = old_info;
	new_info.addValue(key, value);
		// A formula written by hand follows no numbering scheme
	if (key == QETInformation::ELMT_FORMULA) {
		new_info.remove(QETInformation::ELMT_FORMULA_ID);
	}

	auto *cmd = new ChangeElementInformationCommand(element, old_info, new_info);
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::addElement
	Place a new element on a folio, through the same AddGraphicsObjectCommand
	the interactive drag-from-collection-panel path uses (see
	DiagramEventAddElement::addElement()) -- so Ctrl+Z undoes it exactly as
	it would a manually dropped element.

	Like that path, the element is first imported into the project's own
	embedded collection (QETProject::importElement()): building straight
	from a common://custom:// location without embedding it left the saved
	.qet referencing a definition outside the project, missing on any
	machine that doesn't have that same collection installed.

	importElement() can, on a name collision with a different, already
	embedded element, pop a modal dialog asking the user to choose -- with
	nobody there to answer it in a script, headless or interactive, that is
	exactly the hang class this whole API is built to avoid (see the class
	comment). Detected and refused before it can happen, rather than risked.

	@param folioIndex
	@param locationPath an element collection path, e.g.
	"embed://some/path.elmt" or "common://10_electric/...elmt"
	@param x @param y target position, in the diagram's own coordinates
	@return the new element's uuid (empty string on failure -- read-only
	project, bad folio index, an import collision, or the location could
	not be resolved/built)
*/
QString QetScriptApi::addElement(int folioIndex, const QString &locationPath, double x, double y)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addElement: project is read-only"));
		return QString();
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	Diagram *diagram = built(diagrams.at(folioIndex));

	// ElementsLocation::setPath() forces ANY path to embed:// as soon as a
	// non-null project is given, common://custom:// included -- passing
	// m_project unconditionally here (as the pre-fix code did) silently
	// turned every non-embed:: locationPath into a lookup for an embedded
	// element that was never there. Caught by actually running this
	// against a common:// path: "does not resolve to an element" even
	// though the file plainly exists.
	ElementsLocation location = locationPath.startsWith(QStringLiteral("embed://"))
			? ElementsLocation(locationPath, m_project)
			: ElementsLocation(locationPath);
	if (!location.isElement() || !location.exist()) {
		log(QStringLiteral("qet.addElement: '%1' does not resolve to an element").arg(locationPath));
		return QString();
	}

	ElementsLocation import_location = location;
	if (!(location.isProject() && location.project() == m_project))
	{
		const QString import_path = location.isFileSystem()
				? QStringLiteral("import/") + location.collectionPath(false)
				: location.collectionPath(false);
		// An element file that exists but cannot be read gives a null
		// uuid(), which the collision check below would misreport as "a
		// different element" -- say what actually went wrong instead.
		if (location.isFileSystem()
				&& location.pugiXml().document_element().empty()) {
			const QString file = QDir::toNativeSeparators(
						QFileInfo(location.fileSystemPath()).absoluteFilePath());
			log(QStringLiteral("qet.addElement: could not read element '%1' (file '%2', "
								"%3 characters)").arg(locationPath, file).arg(file.size()));
			return QString();
		}
		const ElementsLocation existing(import_path, m_project);
		if (existing.exist() && existing.uuid() != location.uuid()) {
			log(QStringLiteral("qet.addElement: '%1' would collide with a different element "
								"already embedded under the same name -- refusing rather than "
								"risk the interactive import-conflict dialog").arg(locationPath));
			return QString();
		}

		import_location = m_project->importElement(location);
		if (!import_location.exist()) {
			log(QStringLiteral("qet.addElement: could not import '%1' into the project").arg(locationPath));
			return QString();
		}
	}

	int state = 0;
	Element *element = ElementFactory::Instance()->createElement(import_location, nullptr, &state);
	if (state) {
		delete element;
		log(QStringLiteral("qet.addElement: could not build element from '%1'").arg(locationPath));
		return QString();
	}

	const QPointF pos(x, y);
	element->setPos(pos);
	diagram->addItem(element);

	auto *undo_group = new QUndoCommand(QObject::tr("insert %1").arg(element->name()));
	new AddGraphicsObjectCommand(element, diagram, pos, undo_group);
	diagram->undoStack().push(undo_group);

	return element->uuid().toString();
}

bool QetScriptApi::setElementPosition(int folioIndex, const QString &elementUuid, double x, double y)
{
	if (m_project && m_project->isReadOnly()) {
		log(QStringLiteral("qet.setElementPosition: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	const QVariant old_value = element->pos();
	const QVariant new_value = QPointF(x, y);
	if (old_value == new_value) return true; // already there; nothing to push

	auto *cmd = new QPropertyUndoCommand(element, "pos", old_value, new_value);
	cmd->setText(QObject::tr("Move %1").arg(element->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::moveElement(int folioIndex, const QString &elementUuid, double dx, double dy)
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	const QPointF p = element->pos();
	return setElementPosition(folioIndex, elementUuid, p.x() + dx, p.y() + dy);
}

/**
	@brief QetScriptApi::deleteElement
	Through DeleteQGraphicsItemCommand -- the same command the Delete key
	uses -- so any conductors attached to the element's terminals are
	cleaned up the same way, not left dangling.
*/
bool QetScriptApi::deleteElement(int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_elements << element;
		// The wires on its terminals go with it, as when the Delete key
		// removes a selected element (DiagramContent puts them in
		// m_conductors_to_update); without them they stay on the folio,
		// attached to an element that is no longer there.
	for (Terminal *terminal : element->terminals()) {
		for (Conductor *conductor : terminal->conductors()) {
			if (!content.m_conductors_to_update.contains(conductor))
				content.m_conductors_to_update << conductor;
		}
	}
	if (DeleteQGraphicsItemCommand::hasNonDeletableTerminal(content)) {
		log(QStringLiteral("qet.deleteElement: %1 has a non-deletable terminal (linked master/slave?), refusing").arg(elementUuid));
		return false;
	}

	auto *cmd = new DeleteQGraphicsItemCommand(diagram, content);
	diagram->undoStack().push(cmd);
	return true;
}

bool QetScriptApi::rotateElement(int folioIndex, const QString &elementUuid, double angle)
{
	if (m_project && m_project->isReadOnly()) {
		log(QStringLiteral("qet.rotateElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	// The same property command RotateSelectionCommand pushes for an
	// Element -- deliberately not RotateSelectionCommand itself, which
	// works on diagram->selectedItems() and would mean quietly rewriting
	// the user's selection to rotate one element by uuid. For a single
	// element the two are mechanically identical: that class special-cases
	// Element::Type to exactly this one command, and only adds a second,
	// positional one when rotating a multi-item selection as a group.
	auto *cmd = new QPropertyUndoCommand(element, "rotation",
										 QVariant(element->rotation()),
										 QVariant(element->rotation() + angle));
	cmd->setText(QObject::tr("Rotate %1").arg(element->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::mirrorElement
	Mirror an element in place, as "Miroir horizontal" (left and right
	swap) or, with @p vertical, "Miroir vertical" (top and bottom swap)
	do on a selection. Mirroring twice the same way puts it back.
	@return false if the element is not found or the project is read only
*/
bool QetScriptApi::mirrorElement(int folioIndex, const QString &elementUuid, bool vertical)
{
	if (m_project && m_project->isReadOnly()) {
		log(QStringLiteral("qet.mirrorElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	m_project->undoStack()->push(new MirrorSelectionCommand(
		{element}, vertical ? Qt::Vertical : Qt::Horizontal));
	return true;
}

/**
	@brief QetScriptApi::elementMirror
	@return the mirrors of the element about its own axes, as saved in the
	project (Element::setMirror()): "horizontal", "vertical", "both", or ""
	if it is not mirrored or not found. On a turned element, a horizontal
	mirror of the folio is a vertical mirror of the element.
*/
QString QetScriptApi::elementMirror(int folioIndex, const QString &elementUuid) const
{
	const Element *element = findElement(folioIndex, elementUuid);
	if (!element || !element->isMirrored()) return QString();
	if (!element->hasVerticalMirror()) return QStringLiteral("horizontal");
	if (!element->hasHorizontalMirror()) return QStringLiteral("vertical");
	return QStringLiteral("both");
}

QStringList QetScriptApi::elementUuids(int folioIndex) const
{
	QStringList uuids;
	if (!m_project) return uuids;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return uuids;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Element *elmt : std::as_const(content.m_elements)) {
		uuids << elmt->uuid().toString();
	}
	return uuids;
}

QString QetScriptApi::elementName(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	return element ? element->name() : QString();
}

/**
	@brief QetScriptApi::elementTerminals
	The element's terminals, in the order addConductor() indexes them: one
	entry per terminal, "<index>: <name> (<n> conductor(s)) <uuid>".
	Descriptive rather than structured because its only job is to let a
	script -- or a human reading a script's output -- see which index is
	which before wiring anything to it.

	The calls take the index; the uuid is what to hold instead, and
	terminalIndex() turns it back into the index. It is Terminal::
	stableUuid(): the terminal's own uuid, which every terminal of an
	opened project has (TerminalUuids::fillMissing()), or for a symbol
	imported since the project was opened the value the next opening will
	give it. It comes from the symbol's definition, so it names a terminal
	only together with its element: two coils of one type placed side by
	side have the same terminal uuids.

	The index is the terminal's place in Element::terminals(), and that is
	@b not the order the .elmt lists them in. Element::parseTerminal()
	re-sorts the list on every insertion, top to bottom and then left to
	right on each terminal's local position, so index 0 is the topmost
	terminal. bobine_ka_a_remanence.elmt writes A2 (y=20) before A1 (y=-20)
	and index 0 is A1. Of the 837 shipped elements whose terminals all have
	distinct names, 619 list them in a different order than this. Two
	terminals at the same point tie, and the sort is not stable, so which
	of those is which is undefined -- read this listing rather than
	assuming.
*/
QStringList QetScriptApi::elementTerminals(int folioIndex, const QString &elementUuid) const
{
	QStringList list;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return list;
	const QList<Terminal *> terminals = element->terminals();
	for (int i = 0 ; i < terminals.count() ; ++i)
	{
		Terminal *t = terminals.at(i);
			//One multi-argument arg(): chained ones would also replace a
			//"%3" or "%4" inside the terminal's name
		list << QStringLiteral("%1: %2 (%3 conductor(s)) %4")
				.arg(QString::number(i),
					 t->name().isEmpty() ? QStringLiteral("-") : t->name(),
					 QString::number(t->conductorsCount()),
					 t->stableUuid().toString());
	}
	return list;
}

/**
	@brief QetScriptApi::terminalIndex
	The current index in elementTerminals() of the terminal of the element
	@p elementUuid whose uuid is @p terminalUuid, or -1 -- also when two of
	its terminals carry that uuid, since the index would then be a guess.
	The index is what addConductor() and the conductor calls take; unlike
	the uuid, it is undefined between two terminals at the same point.
*/
int QetScriptApi::terminalIndex(int folioIndex, const QString &elementUuid,
								const QString &terminalUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	const QUuid wanted(terminalUuid);
	if (!element || wanted.isNull()) return -1;

	int found = -1;
	const QList<Terminal *> terminals = element->terminals();
	for (int i = 0 ; i < terminals.count() ; ++i) {
		if (terminals.at(i)->stableUuid() != wanted) continue;
		if (found >= 0) return -1;
		found = i;
	}
	return found;
}

QString QetScriptApi::elementInfo(int folioIndex, const QString &elementUuid, const QString &key) const
{
	if (const auto stored = unbuiltInformation(folioIndex, elementUuid))
		return stored->value(key).toString();
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return QString();
	return element->elementInformations().value(key).toString();
}

bool QetScriptApi::setElementInfo(int folioIndex, const QString &elementUuid,
								  const QString &key, const QString &value)
{
	return setInfoKey(folioIndex, elementUuid, key, value, QStringLiteral("setElementInfo"));
}

QString QetScriptApi::elementLabel(int folioIndex, const QString &elementUuid) const
{
	return elementInfo(folioIndex, elementUuid, QETInformation::ELMT_LABEL);
}

bool QetScriptApi::setElementLabel(int folioIndex, const QString &elementUuid, const QString &label)
{
	return setInfoKey(folioIndex, elementUuid, QETInformation::ELMT_LABEL, label,
					  QStringLiteral("setElementLabel"));
}

/**
	@brief QetScriptApi::addConductor
	Wire terminal terminalIndexA of one element to terminalIndexB of
	another, on the same folio, through ConductorCreator -- the same class
	the "draw a selection rectangle over terminals" GUI path uses. Going
	through it rather than constructing a Conductor directly is what makes
	the new conductor inherit an existing potential's properties and take
	part in conductor auto-numbering; a hand-built one would be silently
	outside both.

	Refuses, rather than creating anything, when the two terminals sit on
	two different existing potentials: ConductorCreator then has to ask
	which one's properties the new conductor should inherit, and it asks
	with a plain modal QDialog that QET::QetMessageBox's non-interactive
	mode does not cover -- so under headless --run there would be nobody to
	answer it and the script would hang forever. Same reasoning, and the
	same choice, as addElement() makes about the import-conflict dialog.
	@return true if a conductor was created
*/
bool QetScriptApi::addConductor(int folioIndex,
								const QString &elementUuidA, int terminalIndexA,
								const QString &elementUuidB, int terminalIndexB)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addConductor: project is read-only"));
		return false;
	}
	const QString caller = QStringLiteral("addConductor");
	Terminal *t1 = findTerminal(folioIndex, elementUuidA, terminalIndexA, caller);
	Terminal *t2 = findTerminal(folioIndex, elementUuidB, terminalIndexB, caller);
	if (!t1 || !t2) return false;

	if (t1 == t2) {
		log(QStringLiteral("qet.addConductor: both ends are the same terminal"));
		return false;
	}
	if (t1->isLinkedTo(t2)) {
		log(QStringLiteral("qet.addConductor: those two terminals are already wired together"));
		return false;
	}
	if (!t1->sameMediumAs(t2)) {
		log(QStringLiteral("qet.addConductor: those two terminals connect different media (%1, %2)")
			.arg(Terminal::mediumName(t1->medium()), Terminal::mediumName(t2->medium())));
		return false;
	}
	for (const Terminal *t : {t1, t2}) {
		if (t->medium() == TerminalData::Pipe && !t->hasRoomForWire()) {
			log(QStringLiteral("qet.addConductor: a nozzle takes one pipe, and one is already connected"));
			return false;
		}
	}
	if (!t1->hasRoomForWire() || !t2->hasRoomForWire()) {
		log(QStringLiteral("qet.addConductor: a terminal already has as many wires as the "
						   "project's wires-per-terminal limit allows"));
		return false;
	}
	if (!t1->canBeLinkedTo(t2)) {
		log(QStringLiteral("qet.addConductor: those two terminals cannot be linked"));
		return false;
	}

	const QList<Terminal *> terminals {t1, t2};
	if (ConductorCreator::needsPotentialChoice(terminals)) {
		log(QStringLiteral("qet.addConductor: those terminals are on two different existing "
						   "potentials, so creating a conductor would ask which one to inherit "
						   "-- refusing rather than open a dialog no script can answer"));
		return false;
	}

	Diagram *diagram = built(m_project->folios().at(folioIndex));
	ConductorCreator creator(diagram, terminals);
	Q_UNUSED(creator)

	// ConductorCreator has no return value and several ways to decline
	// quietly, so report what actually happened rather than that it ran.
	return t1->isLinkedTo(t2);
}

namespace {
/// "{element uuid} terminal N", the form conductors() prints an end in and
/// the conductor calls take as element uuid + terminal index.
QString describeEnd(Terminal *t)
{
	if (!t || !t->parentElement()) return QStringLiteral("?");
	return QStringLiteral("%1 terminal %2")
			.arg(t->parentElement()->uuid().toString())
			.arg(t->parentElement()->terminals().indexOf(t));
}
} // namespace

/**
	@brief QetScriptApi::conductors
	One line per conductor on the folio: which terminals it joins and its
	number, in the form setConductorProperty() addresses them. Descriptive
	rather than structured for the same reason elementTerminals() is -- it
	exists so a script, or a person reading its output, can see what is
	there before changing it.
*/
QStringList QetScriptApi::conductors(int folioIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return list;

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	const QList<Conductor *> all = content.conductors(DiagramContent::AnyConductor);
	for (Conductor *c : all)
	{
		list << QStringLiteral("%1 -- %2 : num='%3'")
				.arg(describeEnd(c->terminal1), describeEnd(c->terminal2), c->properties().text);
	}
	return list;
}

/**
	@brief QetScriptApi::conductorUuids
	The uuid of every conductor on the folio, in the order conductors()
	lists them.
*/
QStringList QetScriptApi::conductorUuids(int folioIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return list;

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Conductor *c : content.conductors(DiagramContent::AnyConductor))
		list << c->uuid().toString();
	return list;
}

/**
	@brief QetScriptApi::conductorEnds
	The two ends of the conductor carrying @p uuid, each as
	"{element uuid} terminal N" -- the element uuid and terminal index the
	conductor calls take -- or an empty list if the folio has no such
	conductor. A uuid names one conductor even where two meet at a terminal,
	which an element uuid + terminal index cannot.
*/
QStringList QetScriptApi::conductorEnds(int folioIndex, const QString &uuid) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	const QUuid wanted(uuid);
	if (wanted.isNull()) return {};

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Conductor *c : content.conductors(DiagramContent::AnyConductor))
		if (c->uuid() == wanted)
			return {describeEnd(c->terminal1), describeEnd(c->terminal2)};
	return {};
}

QString QetScriptApi::conductorProperty(int folioIndex, const QString &elementUuid,
										int terminalIndex, const QString &property) const
{
	// const_cast: findConductor logs, and log() writes to stderr, which is
	// not a const operation on this object. The lookup itself changes
	// nothing.
	auto *self = const_cast<QetScriptApi *>(this);
	Conductor *conductor = self->findConductor(folioIndex, elementUuid, terminalIndex,
											   QStringLiteral("conductorProperty"));
	if (!conductor) return QString();
	return conductorPropertyValue(conductor->properties(), property);
}

/**
	@brief QetScriptApi::setConductorProperty
	Set one property on the conductor attached to a terminal -- and on
	every other conductor of the same electrical potential.

	That is not a convenience, it is the rule the application already
	follows: SearchAndReplaceWorker does exactly this, pushing one
	QPropertyUndoCommand per conductor of relatedPotentialConductors()
	inside a single macro, because a wire number, colour or section
	describes a potential and not one drawn segment. Setting it on one
	conductor and leaving the rest of the potential disagreeing would
	produce a file no GUI action could have produced.

	One thing stops at a terminal element with its function separation
	enabled: every property but what the node itself describes -- the
	voltage / protocol and the drawing of the wire -- which still
	crosses it (@see Conductor::functionSeparatedConductors).
	@return true if anything was changed, or if it already held that value
*/
bool QetScriptApi::setConductorProperty(int folioIndex, const QString &elementUuid,
										int terminalIndex, const QString &property,
										const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setConductorProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!conductorPropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, conductorPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex, caller);
	if (!conductor) return false;

	ConductorProperties properties = conductor->properties();
	if (!setConductorPropertyValue(properties, property, value)) {
		log(refusedConductorValue(caller, conductor->properties(), property, value));
		return false;
	}
	return applyConductorProperties(conductor, properties, caller);
}

/**
	@brief QetScriptApi::applyConductorProperties
	Give @p conductor and every wire at its potential the properties
	@p properties, one undo step. Refused for a field of wires (section,
	function, cable...) on a pipe or a signal line, which takes none.
*/
bool QetScriptApi::applyConductorProperties(Conductor *conductor, const ConductorProperties &properties,
											const QString &caller)
{
	//Captured before the pushes below: QPropertyUndoCommand applies on
	//push, so reading the properties afterwards would already give back
	//@a properties.
	const ConductorProperties before = conductor->properties();
	if (properties == before) return true; // already so
	if (conductor->medium() != TerminalData::Electrical
			&& properties.withElectricalFieldsOf(before) == before) {
		log(QStringLiteral("qet.%1: this line is a pipe or a signal line, it takes no property made for wires")
			.arg(caller));
		return false;
	}

	QSet<Conductor *> potential = conductor->relatedPotentialConductors(true);
	potential << conductor;

	m_project->undoStack()->beginMacro(QObject::tr("Edit the conductor properties"));
	for (Conductor *c : std::as_const(potential))
	{
		QVariant old_value, new_value;
		old_value.setValue(c->properties());
			//The block of a global overwrite is each wire's own: a
			//call reaching it from elsewhere gives it the values,
			//never the mark and never takes its own one away
		ConductorProperties spread = properties;
		spread.m_block_global_overwrite =
			c->properties().m_block_global_overwrite;
			//What a cable says of its core stays with that core
		if (c != conductor)
			spread.keepCableOf(c->properties());
		new_value.setValue(spread);
		m_project->undoStack()->push(new QPropertyUndoCommand(c, "properties", old_value, new_value));
	}
		//The other side of a function separated terminal element gets
		//only what the separation lets through -- the voltage / protocol
		//and the drawing of the wire, the properties of the node rather
		//than of one side of it. And they only arrive when this call
		//really changed them -- before / after is the edit, not the far
		//wire's own value, which differs from it just as often as not and
		//would then be overwritten by every call, colour included.
	for (Conductor *c : conductor->functionSeparatedConductors(true))
	{
		ConductorProperties separated_properties = c->properties();
		separated_properties.applyNodePropertiesChange(before, properties);
		if (separated_properties == c->properties())
			continue;

		QVariant old_value, new_value;
		old_value.setValue(c->properties());
		new_value.setValue(separated_properties);
		m_project->undoStack()->push(new QPropertyUndoCommand(c, "properties", old_value, new_value));
	}
	m_project->undoStack()->endMacro();
	return true;
}

namespace {
	//The wire properties a .qetz's database holds in its own columns, which
	//nothing on a folio computes from but a wire's number formula
const QStringList &storedConductorPropertyNames()
{
	static const QStringList names {
		QStringLiteral("num"), QStringLiteral("function"), QStringLiteral("bus"),
		QStringLiteral("cable"), QStringLiteral("tension_protocol"),
		QStringLiteral("conductor_color"), QStringLiteral("conductor_section")};
	return names;
}

	//true if @p a and @p b differ only in storedConductorPropertyNames()
bool differOnlyInStored(const ConductorProperties &a, const ConductorProperties &b)
{
	QHash<QString, QString> left, right;
	for (const auto &attribute : a.attributes()) left.insert(attribute.first, attribute.second);
	for (const auto &attribute : b.attributes()) right.insert(attribute.first, attribute.second);
	QSet<QString> names(left.keyBegin(), left.keyEnd());
	for (const QString &name : right.keys()) names.insert(name);
	for (const QString &name : std::as_const(names))
		if (left.value(name) != right.value(name) && !storedConductorPropertyNames().contains(name))
			return false;
	return true;
}

	//Wires given their properties by uuid, built or not (lazy folios):
	//projectDataBase::setPlacedConductorProperties()
class ChangeStoredConductorPropertiesCommand : public QUndoCommand
{
	public:
		ChangeStoredConductorPropertiesCommand(QETProject *project,
											   const QHash<QUuid, std::pair<ConductorProperties, ConductorProperties>> &changes) :
			m_project(project), m_changes(changes)
		{ setText(QObject::tr("Edit the conductor properties")); }
		void undo() override { apply(false); }
		void redo() override { apply(true); }
	private:
		void apply(bool forward) {
			if (!m_project) return;
			for (auto it = m_changes.cbegin() ; it != m_changes.cend() ; ++it)
				m_project->dataBase()->setPlacedConductorProperties(
							it.key(), forward ? it->second : it->first);
		}
		QPointer<QETProject> m_project;
		QHash<QUuid, std::pair<ConductorProperties, ConductorProperties>> m_changes;
};
}

/**
	@brief QetScriptApi::findConductorByUuid
	@return the wire @p conductorUuid of the folio @p folioIndex, the folio
	built, or nullptr (said in the log)
*/
Conductor *QetScriptApi::findConductorByUuid(int folioIndex, const QString &conductorUuid,
											 const QString &caller)
{
	if (!m_project || folioIndex < 0 || folioIndex >= m_project->folios().count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return nullptr;
	}
	const QUuid wanted(conductorUuid);
	if (wanted.isNull()) {
		log(QStringLiteral("qet.%1: '%2' is not a conductor uuid").arg(caller, conductorUuid));
		return nullptr;
	}
	for (Conductor *c : built(m_project->folios().at(folioIndex))->conductors())
		if (c->uuid() == wanted) return c;
	log(QStringLiteral("qet.%1: no conductor %2 on folio %3").arg(caller, conductorUuid).arg(folioIndex));
	return nullptr;
}

/**
	@brief QetScriptApi::unbuiltConductorChange
	Change the property @p property of the wire @p wire, on the folio
	@p folioIndex not built (lazy folios), and of every wire at its potential,
	through the project database, as applyConductorProperties() would: when
	they are all on folios not built, none is numbered by a formula, and what
	changes in each is only what the .qetz database holds
	(storedConductorPropertyNames()) -- nothing then is computed from it.
	@return true if done; false for the folio to be built, @p refused set when
	the value itself is not one
*/
bool QetScriptApi::unbuiltConductorChange(int folioIndex, const QUuid &wire, const QString &property,
										  const QString &value, bool *refused)
{
	*refused = false;
	projectDataBase *database = m_project->dataBase();
	Diagram *folio = m_project->folios().at(folioIndex);
	QUuid on;
	if (folio->isLoaded() || !database->rowsFromDocument() || !storedConductorPropertyNames().contains(property)
			|| !database->unbuiltWire(wire, &on) || on != folio->uuid()) {
		return false;
	}
	ConductorProperties properties = database->conductorProperties(wire);
		//Conductor::setProperties() keeps the fields of wires from a
		//conductor of another medium: its folio is built
	if (properties.m_medium != TerminalData::Electrical) {
		return false;
	}
	if (!setConductorPropertyValue(properties, property, value)) {
		*refused = true;
		return false;
	}
	if (!properties.m_formula.isEmpty()) {
		return false;
	}
	const auto potential = database->potentialWires(wire);
	if (!potential) {
		return false;
	}
	QHash<QUuid, std::pair<ConductorProperties, ConductorProperties>> changes;
	for (const QUuid &other : *potential) {
		if (!database->unbuiltWire(other)) return false;
		const ConductorProperties old = database->conductorProperties(other);
		if (!differOnlyInStored(old, properties)) return false;
		if (!(old == properties)) changes.insert(other, {old, properties});
	}
	if (!changes.isEmpty())
		m_project->undoStack()->push(new ChangeStoredConductorPropertiesCommand(m_project, changes));
	return true;
}

QString QetScriptApi::conductorPropertyByUuid(int folioIndex, const QString &conductorUuid,
											  const QString &property) const
{
	if (!m_project || folioIndex < 0 || folioIndex >= m_project->folios().count()) return QString();
	Diagram *folio = m_project->folios().at(folioIndex);
	projectDataBase *database = m_project->dataBase();
	QUuid on;
	if (!folio->isLoaded() && database->rowsFromDocument()
			&& database->unbuiltWire(QUuid(conductorUuid), &on) && on == folio->uuid())
		return conductorPropertyValue(database->conductorProperties(QUuid(conductorUuid)), property);
	auto *self = const_cast<QetScriptApi *>(this);
	Conductor *conductor = self->findConductorByUuid(folioIndex, conductorUuid,
													 QStringLiteral("conductorPropertyByUuid"));
	return conductor ? conductorPropertyValue(conductor->properties(), property) : QString();
}

bool QetScriptApi::setConductorPropertyByUuid(int folioIndex, const QString &conductorUuid,
											  const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setConductorPropertyByUuid");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!conductorPropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, conductorPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	if (folioIndex < 0 || folioIndex >= m_project->folios().count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return false;
	}
		//The folio left unbuilt when the change can go through the project
		//database (stage D5)
	bool refused = false;
	if (unbuiltConductorChange(folioIndex, QUuid(conductorUuid), property, value, &refused))
		return true;
	if (refused) {
		log(refusedConductorValue(caller,
								  m_project->dataBase()->conductorProperties(QUuid(conductorUuid)),
								  property, value));
		return false;
	}
	Conductor *conductor = findConductorByUuid(folioIndex, conductorUuid, caller);
	if (!conductor) return false;
	ConductorProperties properties = conductor->properties();
	if (!setConductorPropertyValue(properties, property, value)) {
		log(refusedConductorValue(caller, conductor->properties(), property, value));
		return false;
	}
	return applyConductorProperties(conductor, properties, caller);
}

/**
	@brief QetScriptApi::setSingleConductorPropertyByUuid
	Set one property on the wire @p conductorUuid alone, as the properties
	window does without "apply to all conductors of this potential": the
	other wires at its potential keep theirs. One undo step.

	A wire number is refused on a wire numbered by a formula: the formula
	would write its own number back at once.
	@return true if the wire was changed, or already held that value
	@sa setConductorPropertyByUuid(), which changes the whole potential
*/
bool QetScriptApi::setSingleConductorPropertyByUuid(int folioIndex, const QString &conductorUuid,
													const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setSingleConductorPropertyByUuid");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!conductorPropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, conductorPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	Conductor *conductor = findConductorByUuid(folioIndex, conductorUuid, caller);
	if (!conductor) return false;

	const ConductorProperties before = conductor->properties();
	ConductorProperties properties = before;
	if (!setConductorPropertyValue(properties, property, value)) {
		log(refusedConductorValue(caller, before, property, value));
		return false;
	}
	if (properties == before) return true; // already so
	if (property == QLatin1String("num") && !before.m_formula.isEmpty()) {
		log(QStringLiteral("qet.%1: this wire is numbered by the formula '%2'; empty its "
						   "formula first").arg(caller, before.m_formula));
		return false;
	}
	if (conductor->medium() != TerminalData::Electrical
			&& properties.withElectricalFieldsOf(before) == before) {
		log(QStringLiteral("qet.%1: this line is a pipe or a signal line, it takes no property made for wires")
			.arg(caller));
		return false;
	}

	QVariant old_value, new_value;
	old_value.setValue(before);
	new_value.setValue(properties);
		//In a macro: two of these commands in a row on one wire would merge
		//into a single undo step
	const QString step = QObject::tr("Edit the conductor properties");
	m_project->undoStack()->beginMacro(step);
	auto *cmd = new QPropertyUndoCommand(conductor, "properties", old_value, new_value);
	cmd->setText(step);
	m_project->undoStack()->push(cmd);
	m_project->undoStack()->endMacro();
	return true;
}

/**
	@brief QetScriptApi::conductorSegments
	List the drawn path of the conductor on a terminal, one line per
	segment: "index: (x1,y1)-(x2,y2) horizontal|vertical static|movable".
	static marks a segment anchored to a terminal (moveConductorSegment()
	on it is a no-op, the same as dragging its handle would be -- there is
	no handle on it in the GUI). Points are in scene coordinates, matching
	element_geometry().
*/
namespace {
QStringList segmentLines(Conductor *conductor)
{
	QStringList result;
	const QList<ConductorSegment *> segs = conductor->segmentsList();
	for (int i = 0; i < segs.count(); ++i) {
		ConductorSegment *seg = segs.at(i);
		const QPointF p1 = conductor->mapToScene(seg->firstPoint());
		const QPointF p2 = conductor->mapToScene(seg->secondPoint());
		result << QStringLiteral("%1: (%2,%3)-(%4,%5) %6 %7")
			.arg(i)
			.arg(p1.x()).arg(p1.y()).arg(p2.x()).arg(p2.y())
			.arg(seg->isHorizontal() ? QStringLiteral("horizontal") : QStringLiteral("vertical"),
				 seg->isStatic() ? QStringLiteral("static") : QStringLiteral("movable"));
	}
	return result;
}
} // namespace

QStringList QetScriptApi::conductorSegments(int folioIndex, const QString &elementUuid,
											int terminalIndex) const
{
	// const_cast: findConductor logs, and log() writes to stderr, which is
	// not a const operation on this object. The lookup itself changes
	// nothing.
	auto *self = const_cast<QetScriptApi *>(this);
	Conductor *conductor = self->findConductor(folioIndex, elementUuid, terminalIndex,
											   QStringLiteral("conductorSegments"));
	return conductor ? segmentLines(conductor) : QStringList();
}

/**
	@brief QetScriptApi::conductorSegmentsByUuid
	conductorSegments() for the wire @p conductorUuid (conductorUuids()),
	which names it even where its terminals carry other wires too.
*/
QStringList QetScriptApi::conductorSegmentsByUuid(int folioIndex, const QString &conductorUuid) const
{
	auto *self = const_cast<QetScriptApi *>(this);
	Conductor *conductor = self->findConductorByUuid(folioIndex, conductorUuid,
													 QStringLiteral("conductorSegmentsByUuid"));
	return conductor ? segmentLines(conductor) : QStringList();
}

/**
	@brief QetScriptApi::moveConductorSegment
	Move one segment of the conductor on a terminal by (dx, dy) and push
	one undo step for the whole move -- Conductor::moveSegment(), the same
	primitive a manual handle drag applies. A segment only moves
	perpendicular to its own direction, the same as dragging its handle:
	dx moves a vertical segment, dy moves a horizontal one, and the other
	of the pair is ignored (ConductorSegment::moveX()/moveY() each silently
	no-op on the wrong axis) -- check conductorSegments() for which one
	applies before calling this. dx/dy are in scene coordinates; a
	translation-only item (every conductor) makes a scene-space delta equal
	to a local one, so no conversion is needed. A static segment or an
	out-of-range index is refused.
*/
bool QetScriptApi::moveConductorSegment(int folioIndex, const QString &elementUuid,
										int terminalIndex, int segmentIndex,
										double dx, double dy)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("moveConductorSegment");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex, caller);
	return conductor && moveSegmentOf(conductor, segmentIndex, dx, dy, caller);
}

/**
	@brief QetScriptApi::moveConductorSegmentByUuid
	moveConductorSegment() for the wire @p conductorUuid (conductorUuids()).
*/
bool QetScriptApi::moveConductorSegmentByUuid(int folioIndex, const QString &conductorUuid,
											  int segmentIndex, double dx, double dy)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("moveConductorSegmentByUuid");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Conductor *conductor = findConductorByUuid(folioIndex, conductorUuid, caller);
	return conductor && moveSegmentOf(conductor, segmentIndex, dx, dy, caller);
}

/**
	@brief QetScriptApi::moveSegmentOf
	Moves one segment of @a conductor by dx, dy. The caller must already
	have checked isReadOnly(); this does not.
*/
bool QetScriptApi::moveSegmentOf(Conductor *conductor, int segmentIndex, double dx, double dy,
								 const QString &caller)
{
	const QList<ConductorSegment *> segs = conductor->segmentsList();
	if (segmentIndex < 0 || segmentIndex >= segs.count()) {
		log(QStringLiteral("qet.%1: the conductor has %2 segment(s), no index %3")
			.arg(caller).arg(segs.count()).arg(segmentIndex));
		return false;
	}
	if (segs.at(segmentIndex)->isStatic()) {
		log(QStringLiteral("qet.%1: segment %2 is anchored to a terminal and cannot be moved")
			.arg(caller).arg(segmentIndex));
		return false;
	}

	return conductor->moveSegment(segmentIndex, dx, dy);
}

namespace {
ConductorRouter::Direction routerDirection(Qet::Orientation o)
{
	switch (o) {
		case Qet::North: return ConductorRouter::Direction::North;
		case Qet::East:  return ConductorRouter::Direction::East;
		case Qet::South: return ConductorRouter::Direction::South;
		case Qet::West:  return ConductorRouter::Direction::West;
	}
	return ConductorRouter::Direction::North;
}
} // namespace

namespace {
	///The router's request for @p conductor: its two terminals, every
	///symbol on the folio as an obstacle, and every conductor not in
	///@p skip as a wire to keep clear of.
ConductorRouter::Request routeRequestFor(Conductor *conductor, const QSet<Conductor *> &skip)
{
	Diagram *diagram = conductor->diagram();
	ConductorRouter::Request request;
	request.start = conductor->terminal1->dockConductor();
	request.start_direction = routerDirection(conductor->terminal1->orientation());
	request.end = conductor->terminal2->dockConductor();
	request.end_direction = routerDirection(conductor->terminal2->orientation());
	request.grid = Diagram::xGrid;
	request.bounds = diagram->border_and_titleblock.insideBorderRect();
	for (Element *e : diagram->elements())
		request.obstacles << e->mapRectToScene(e->boundingRect());
	if (Element *e = conductor->terminal1->parentElement())
		request.start_symbol = e->mapRectToScene(e->boundingRect());
	if (Element *e = conductor->terminal2->parentElement())
		request.end_symbol = e->mapRectToScene(e->boundingRect());
	for (Conductor *other : diagram->conductors()) {
		if (skip.contains(other)) continue;
		QVector<QPointF> wire;
		const QList<ConductorSegment *> segs = other->segmentsList();
		for (ConductorSegment *seg : segs) {
			if (wire.isEmpty()) wire << other->mapToScene(seg->firstPoint());
			wire << other->mapToScene(seg->secondPoint());
		}
		request.wires << wire;
	}
	return request;
}
} // namespace

/**
	@brief QetScriptApi::applyRoute
	Redraw @p conductor around the symbols on its folio (ConductorRouter),
	as one undo step through Conductor::setPathPoints() -- the same
	ChangeConductorCommand a handle drag pushes, so the path is saved and
	survives a reload. Obstacles are every element's own rectangle, its
	texts left out, except one drawn around either end's own symbol (a
	frame); the other conductors are not obstacles but cost extra to run
	along or cross.
	@return "routed", or "no-route" with the reason logged when there is
	no such path -- the conductor then keeps the path it had. Not a
	failure: the wire exists and joins the right terminals either way.
*/
QString QetScriptApi::applyRoute(Conductor *conductor, const QString &caller)
{
	Diagram *diagram = conductor->diagram();
	if (!diagram) return QString();

	const ConductorRouter::Request request = routeRequestFor(conductor, {conductor});
	const ConductorRouter::Result route = ConductorRouter::route(request);
	if (route.points.isEmpty()) {
		log(QStringLiteral("qet.%1: %2; the conductor keeps its path")
			.arg(caller, route.error));
		return QStringLiteral("no-route");
	}
	if (!conductor->setPathPoints(route.points)) {
			// ConductorRouter always gives at least the two terminals and an
			// exit point between them, so this is a route that is not a run
			// of horizontal and vertical segments from one terminal to the
			// other -- a bug in the router, not something the folio did.
		log(QStringLiteral("qet.%1: the route found was refused (it must run in "
						   "horizontal and vertical segments from one terminal to "
						   "the other); the conductor keeps its path").arg(caller));
		return QStringLiteral("no-route");
	}
	return QStringLiteral("routed");
}

/**
	@brief QetScriptApi::routeConductorsByUuid
	Route a group of wires on one folio together (ConductorRouter::routeGroup):
	every order of the wires is tried, each seeing the ones routed before
	it, and the best is kept -- fewest crossings, then bends, then wire. The
	whole group is one undo step. The other conductors on the folio are
	not part of the group: they are kept clear of, as in applyRoute().
	@param conductorUuids the wires, as conductorUuids() gives them
	@return "routed", or "no-route" (every wire keeps its path, the reason
	logged) when no order of the group could be routed or the group is too
	large; an empty string if a wire is not found, the wires are not all
	on one folio, or the project is read-only
*/
QString QetScriptApi::routeConductorsByUuid(int folioIndex, const QStringList &conductorUuids)
{
	if (!m_project) return QString();
	const QString caller = QStringLiteral("routeConductorsByUuid");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return QString();
	}
	QList<Conductor *> conductors;
	for (const QString &uuid : conductorUuids) {
		Conductor *c = findConductorByUuid(folioIndex, uuid, caller);
		if (!c) return QString();
		if (conductors.contains(c)) {
			log(QStringLiteral("qet.%1: the wire %2 is listed twice").arg(caller, uuid));
			return QString();
		}
		conductors << c;
	}
	if (conductors.isEmpty()) return QStringLiteral("routed");

	const QSet<Conductor *> group(conductors.begin(), conductors.end());
	QList<ConductorRouter::Request> requests;
	for (Conductor *c : conductors) requests << routeRequestFor(c, group);

	const ConductorRouter::GroupResult planned = ConductorRouter::routeGroup(requests);
	if (planned.routes.isEmpty()) {
		log(QStringLiteral("qet.%1: %2; the wires keep their paths").arg(caller, planned.error));
		return QStringLiteral("no-route");
	}

		// Every route is checked before any is applied, so a refused one
		// cannot leave the group half done or an empty undo step behind.
	for (int i = 0; i < conductors.size(); ++i) {
		if (!conductors.at(i)->canSetPathPoints(planned.routes.at(i).points)) {
			log(QStringLiteral("qet.%1: a route found was refused (it must run in horizontal "
							   "and vertical segments from one terminal to the other); "
							   "the wires keep their paths").arg(caller));
			return QStringLiteral("no-route");
		}
	}
	QUndoStack *stack = m_project->undoStack();
	stack->beginMacro(QObject::tr("Route a group of conductors"));
	for (int i = 0; i < conductors.size(); ++i)
		conductors.at(i)->setPathPoints(planned.routes.at(i).points);
	stack->endMacro();
	return QStringLiteral("routed");
}

/**
	@brief QetScriptApi::routeConductor
	Redraw the conductor on a terminal so it goes around the symbols in
	its way instead of through them -- see applyRoute(). Addressed as the
	other conductor calls address one.
	@return "routed", "no-route" (path unchanged, reason logged), or an
	empty string if there is no such conductor or the project is read-only
*/
QString QetScriptApi::routeConductor(int folioIndex, const QString &elementUuid,
									 int terminalIndex)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.routeConductor: project is read-only"));
		return QString();
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex,
										 QStringLiteral("routeConductor"));
	if (!conductor) return QString();
	return applyRoute(conductor, QStringLiteral("routeConductor"));
}

/**
	@brief QetScriptApi::routeConductorByUuid
	routeConductor() for the wire @p conductorUuid (conductorUuids()).
*/
QString QetScriptApi::routeConductorByUuid(int folioIndex, const QString &conductorUuid)
{
	if (!m_project) return QString();
	const QString caller = QStringLiteral("routeConductorByUuid");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return QString();
	}
	Conductor *conductor = findConductorByUuid(folioIndex, conductorUuid, caller);
	return conductor ? applyRoute(conductor, caller) : QString();
}

/**
	@brief QetScriptApi::routeConductorBetween
	routeConductor() for the conductor joining two given terminals, which
	names it even where either terminal carries other conductors too --
	the case just after addConductor() onto a terminal already wired.
*/
QString QetScriptApi::routeConductorBetween(int folioIndex,
											const QString &elementUuidA, int terminalIndexA,
											const QString &elementUuidB, int terminalIndexB)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.routeConductorBetween: project is read-only"));
		return QString();
	}
	const QString caller = QStringLiteral("routeConductorBetween");
	Terminal *a = findTerminal(folioIndex, elementUuidA, terminalIndexA, caller);
	Terminal *b = findTerminal(folioIndex, elementUuidB, terminalIndexB, caller);
	if (!a || !b) return QString();
	for (Conductor *c : a->conductors()) {
		if (c->terminal1 == b || c->terminal2 == b)
			return applyRoute(c, caller);
	}
	log(QStringLiteral("qet.%1: no conductor joins those two terminals").arg(caller));
	return QString();
}

/**
	@brief QetScriptApi::setConductorPathBetween
	Give the conductor joining two terminals the path through @p corners
	("x,y;x,y;…", scene coordinates, from terminal A's side; a space also
	separates pairs; a first or last point on a terminal itself is the
	same point twice and is taken once), as one
	ChangeConductorCommand through Conductor::setPathPoints() -- the path
	a hand drag would leave, saved and kept on reload. An importer uses it
	to draw a wire where the source drawing had it (EPLAN export: the
	corners of the connection line). A corner within one unit of the
	previous point's x or y is put exactly on it, so that coordinates
	rounded on the way still give horizontal and vertical segments.
	@return "set"; "kept", the conductor keeping its path, when the
	corners do not make a run of horizontal and vertical segments from one
	terminal to the other (a note, not a failure: the wire is there); empty
	when there is no such conductor or a corner is not x,y
*/
QString QetScriptApi::setConductorPathBetween(int folioIndex,
											  const QString &elementUuidA, int terminalIndexA,
											  const QString &elementUuidB, int terminalIndexB,
											  const QString &corners)
{
	if (!m_project) return QString();
	const QString caller = QStringLiteral("setConductorPathBetween");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return QString();
	}
	Terminal *a = findTerminal(folioIndex, elementUuidA, terminalIndexA, caller);
	Terminal *b = findTerminal(folioIndex, elementUuidB, terminalIndexB, caller);
	if (!a || !b) return QString();
	Conductor *conductor = nullptr;
	for (Conductor *c : a->conductors()) {
		if (c->terminal1 == b || c->terminal2 == b) {
			conductor = c;
			break;
		}
	}
	if (!conductor) {
		log(QStringLiteral("qet.%1: no conductor joins those two terminals").arg(caller));
		return QString();
	}
	QList<QPointF> points{a->dockConductor()};
		//Corners are "x,y" pairs, ';' between them; a space between pairs
		//is taken as well, and a pair written "x, y" is not split by it
	QString normalised = corners.trimmed();
	normalised.replace(QRegularExpression(QStringLiteral("\\s*,\\s*")), QStringLiteral(","));
	normalised.replace(QRegularExpression(QStringLiteral("[;\\s]+")), QStringLiteral(";"));
	for (const QString &pair : normalised.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
		const QStringList xy = pair.split(QLatin1Char(','));
		bool okx = false, oky = false;
		const qreal x = xy.value(0).toDouble(&okx), y = xy.value(1).toDouble(&oky);
		if (xy.size() != 2 || !okx || !oky || !qIsFinite(x) || !qIsFinite(y)) {
			log(QStringLiteral("qet.%1: '%2' is not a corner x,y; expected the corners "
							   "between the two terminals as \"x,y;x,y\" (scene coordinates). "
							   "Got: %3")
				.arg(caller, pair, corners));
			return QString();
		}
		points << QPointF(x, y);
	}
	points << b->dockConductor();
		//Snap: each corner onto the previous point's x or y when within
		//one unit; the last corner also onto the far terminal. The far
		//terminal's dock itself never moves: setPathPoints() wants it
		//exactly there.
	for (int i = 1; i < points.size() - 1; ++i) {
		QPointF &p = points[i];
		const QPointF &q = points.at(i - 1);
		if (qAbs(p.x() - q.x()) <= 1.0) p.setX(q.x());
		else if (qAbs(p.y() - q.y()) <= 1.0) p.setY(q.y());
	}
	if (points.size() > 2) {
		QPointF &last = points[points.size() - 2];
		const QPointF end = points.last();
		if (qAbs(last.x() - end.x()) <= 1.0) last.setX(end.x());
		else if (qAbs(last.y() - end.y()) <= 1.0) last.setY(end.y());
	}
		//No zero-length steps
	QList<QPointF> path;
	for (const QPointF &p : std::as_const(points)) {
		if (path.isEmpty() || qAbs(path.last().x() - p.x()) > 0.01
				|| qAbs(path.last().y() - p.y()) > 0.01)
			path << p;
	}
	if (path.size() < 2) path << b->dockConductor();
	if (conductor->terminal1 != a) std::reverse(path.begin(), path.end());
	if (!conductor->setPathPoints(path)) {
		log(QStringLiteral("qet.%1: the corners do not make horizontal and vertical "
						   "segments from one terminal to the other; the conductor "
						   "keeps its path").arg(caller));
		return QStringLiteral("kept");
	}
	return QStringLiteral("set");
}

QString QetScriptApi::elementLinkType(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return QString();
	switch (element->linkType())
	{
		case Element::Simple:         return QStringLiteral("simple");
		case Element::NextReport:     return QStringLiteral("next_report");
		case Element::PreviousReport: return QStringLiteral("previous_report");
		case Element::Master:         return QStringLiteral("master");
		case Element::Slave:          return QStringLiteral("slave");
		case Element::Terminale:      return QStringLiteral("terminal");
		case Element::Junction:       return QStringLiteral("junction");
		default:                      return QStringLiteral("unknown");
	}
}

QStringList QetScriptApi::linkedElements(int folioIndex, const QString &elementUuid) const
{
	QStringList list;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return list;
	const QList<Element *> linked = element->linkedElements();
	for (Element *e : linked) {
		list << e->uuid().toString();
	}
	return list;
}

/**
	@brief QetScriptApi::linkElements
	Link two elements -- a master to a slave, or one report to its
	counterpart. Two folio indices because a master and its slave normally
	sit on different folios; that is the usual case, not the exception.

	Whether a given pair may be linked is not decided here.
	LinkElementCommand::isLinkable() already holds those rules -- that a
	master takes a slave and not another master, that a PLC master pairs
	only with a PLC slave, that a next-report pairs only with a
	previous-report, and that the target is free -- and asking it rather
	than re-deriving them is what keeps a script from producing a link the
	GUI would refuse to make.
*/
bool QetScriptApi::linkElements(int folioIndexA, const QString &elementUuidA,
								int folioIndexB, const QString &elementUuidB,
								int groupIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.linkElements: project is read-only"));
		return false;
	}
	Element *a = findElement(folioIndexA, elementUuidA);
	Element *b = findElement(folioIndexB, elementUuidB);
	if (!a || !b) {
		log(QStringLiteral("qet.linkElements: %1 does not resolve to an element")
			.arg(a ? elementUuidB : elementUuidA));
		return false;
	}
	if (a == b) {
		log(QStringLiteral("qet.linkElements: an element cannot be linked to itself"));
		return false;
	}
	if (!LinkElementCommand::isLinkable(a, b)) {
		log(QStringLiteral("qet.linkElements: %1 (%2) cannot be linked to %3 (%4) -- "
						   "check the two link types, and that the target is still free")
			.arg(elementUuidA, elementLinkType(folioIndexA, elementUuidA),
				 elementUuidB, elementLinkType(folioIndexB, elementUuidB)));
		return false;
	}
	// Linking two report elements (next_report/previous_report) that each
	// already carry a conductor with differing properties (colour, line
	// style, text, function or tension protocol) makes
	// LinkElementCommand::redo() open PotentialSelectorDialog -- a plain
	// QDialog::exec(), not routed through QET::QetMessageBox, so headless
	// --run has nobody to answer it and hangs until killed. Measured:
	// confirmed hanging with the fix below NOT in place, confirmed clean
	// (no hang, false returned) with it in place. Same reasoning and the
	// same choice addConductor() already makes about ConductorCreator's
	// own ambiguous-potential dialog. Only reports ask (the same condition
	// LinkElementCommand::redo() checks): a coil and its contact, or a
	// terminal and its bridge, never do, whatever their conductors carry,
	// and refusing them here left an importer unable to link a master to
	// a slave whose wires differ in colour or section.
	if ((a->linkType() & Element::AllReport)
		&& LinkElementCommand::reportLinkNeedsPotentialChoice(a, b)) {
		log(QStringLiteral("qet.linkElements: %1 and %2 already carry conductors whose "
						   "colour, style, text, function or tension protocol disagree -- "
						   "linking them would open a dialog asking which to keep, and "
						   "nobody is there to answer it under --run. Use "
						   "qet.checkContinuity() to see the mismatch, resolve it with "
						   "setConductorProperty() on one side, then link")
			.arg(elementUuidA, elementUuidB));
		return false;
	}
	auto isPlcMaster = [](Element *e) {
		return e->elementData().m_type == ElementData::Master
			&& e->elementData().m_master_type == ElementData::PLC;
	};
	if (groupIndex >= 0 && !isPlcMaster(a) && !isPlcMaster(b)) {
		log(QStringLiteral("qet.linkElements: groupIndex only applies to a PLC "
						   "master/slave pair -- neither %1 nor %2 is a PLC master")
			.arg(elementUuidA, elementUuidB));
		return false;
	}

	// LinkElementCommand only reads m_group_index when the command's OWN
	// element is the Slave -- when it is the Master it looks in a
	// per-slave m_group_indices map this call never populates, and
	// setGroupIndex() is silently a no-op. Build the command from the
	// slave's side instead, exactly as PlcLinkWidget does (m_element is
	// always the slave being edited there).
	Element *slave = (groupIndex >= 0 && b->elementData().m_type == ElementData::Slave) ? b : a;
	Element *master = (slave == a) ? b : a;

	auto *cmd = new LinkElementCommand(slave);
	cmd->setLink(master);
	if (groupIndex >= 0)
		cmd->setGroupIndex(groupIndex);
	m_project->undoStack()->push(cmd);
	return a->linkedElements().contains(b);
}

/**
	@brief QetScriptApi::elementLinkGroupIndex
	The PLC IO row a linked slave is attached to -- the index passed as
	linkElements()'s groupIndex when the link was made, or -1 if the pair
	is not linked or the link carries no group index (an ordinary
	master/slave or report pair, not a PLC one).
*/
int QetScriptApi::elementLinkGroupIndex(int folioIndex, const QString &elementUuid,
										int otherFolioIndex, const QString &otherElementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	Element *other = findElement(otherFolioIndex, otherElementUuid);
	if (!element || !other) return -1;
	return element->groupIndexForElement(other);
}

bool QetScriptApi::unlinkElement(int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.unlinkElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	if (element->linkedElements().isEmpty()) return true; // nothing to undo

	auto *cmd = new LinkElementCommand(element);
	cmd->unlinkAll();
	m_project->undoStack()->push(cmd);
	return element->linkedElements().isEmpty();
}

namespace {
bool isPlcMaster(Element *element)
{
	return element
		&& element->elementData().m_type == ElementData::Master
		&& element->elementData().m_master_type == ElementData::PLC;
}
}

/**
	@brief QetScriptApi::plcIOs
	List a PLC master's IO table, one line per row: "index: type address
	'functionText' 'comment' -> crossRef". crossRef is empty until a slave
	is linked onto that row (linkElements()'s groupIndex).
*/
QStringList QetScriptApi::plcIOs(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) return {};

	QStringList result;
	const auto ios = element->elementData().plcMasterData().ios;
	for (int i = 0; i < ios.count(); ++i) {
		const auto &io = ios.at(i);
		result << QStringLiteral("%1: %2 %3 '%4' '%5' -> %6")
			.arg(i)
			.arg(ElementData::plcIOTypeToString(io.type), io.address,
				 io.functionText, io.comment, io.crossRef);
	}
	return result;
}

/**
	@brief QetScriptApi::addPlcIO
	Append a row to a PLC master's IO table. type is one of
	entree_digitale, sortie_digitale, entree_analogique, sortie_analogique,
	entree_universelle, sortie_universelle. Returns the new row's index, or
	-1 if elementUuid is not a PLC master.

	This edits ElementData directly through setElementData(), the same as
	MasterPropertiesWidget's own PLC IO table -- which, like it, is NOT
	undoable: MasterPropertiesWidget::associatedUndo() deliberately returns
	nullptr for PLC masters (their linking is managed through the IO table,
	not the link-tree widget it would otherwise build an unlink-all command
	from), so qet.undo() cannot revert an addPlcIO/setPlcIO/removePlcIO call
	any more than the GUI's own PLC IO editor can.
*/
int QetScriptApi::addPlcIO(int folioIndex, const QString &elementUuid, const QString &type,
						   const QString &address, const QString &functionText,
						   const QString &comment)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPlcIO: project is read-only"));
		return -1;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) {
		log(QStringLiteral("qet.addPlcIO: %1 is not a PLC master").arg(elementUuid));
		return -1;
	}

	ElementData ed = element->elementData();
	ElementData::PlcMasterData plc_data = ed.plcMasterData();
	ElementData::PlcIO io;
	io.type = ElementData::plcIOTypeFromString(type);
	io.address = address;
	io.functionText = functionText;
	io.comment = comment;
	plc_data.ios.append(io);
	ed.setPlcMasterData(plc_data);
	element->setElementData(ed);
	if (element->scene()) element->update();

	return plc_data.ios.count() - 1;
}

/**
	@brief QetScriptApi::setPlcIO
	Change one field of a PLC master IO row: type, address, function
	(functionText) or comment. See addPlcIO() for the undo caveat this
	shares.
*/
bool QetScriptApi::setPlcIO(int folioIndex, const QString &elementUuid, int ioIndex,
							const QString &property, const QString &value)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setPlcIO: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) {
		log(QStringLiteral("qet.setPlcIO: %1 is not a PLC master").arg(elementUuid));
		return false;
	}

	ElementData ed = element->elementData();
	ElementData::PlcMasterData plc_data = ed.plcMasterData();
	if (ioIndex < 0 || ioIndex >= plc_data.ios.count()) {
		log(QStringLiteral("qet.setPlcIO: %1 has %2 IO row(s), no index %3")
			.arg(elementUuid).arg(plc_data.ios.count()).arg(ioIndex));
		return false;
	}

	ElementData::PlcIO &io = plc_data.ios[ioIndex];
	if (property == QLatin1String("type")) {
		io.type = ElementData::plcIOTypeFromString(value);
	} else if (property == QLatin1String("address")) {
		io.address = value;
	} else if (property == QLatin1String("function")) {
		io.functionText = value;
	} else if (property == QLatin1String("comment")) {
		io.comment = value;
	} else {
		log(QStringLiteral("qet.setPlcIO: unknown property '%1'; expected type, "
						   "address, function or comment").arg(property));
		return false;
	}

	ed.setPlcMasterData(plc_data);
	element->setElementData(ed);
	if (element->scene()) element->update();
	return true;
}

/**
	@brief QetScriptApi::removePlcIO
	Remove one row from a PLC master's IO table. See addPlcIO() for the
	undo caveat this shares. Indexes shift afterwards.
*/
bool QetScriptApi::removePlcIO(int folioIndex, const QString &elementUuid, int ioIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removePlcIO: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) {
		log(QStringLiteral("qet.removePlcIO: %1 is not a PLC master").arg(elementUuid));
		return false;
	}

	ElementData ed = element->elementData();
	ElementData::PlcMasterData plc_data = ed.plcMasterData();
	if (ioIndex < 0 || ioIndex >= plc_data.ios.count()) {
		log(QStringLiteral("qet.removePlcIO: %1 has %2 IO row(s), no index %3")
			.arg(elementUuid).arg(plc_data.ios.count()).arg(ioIndex));
		return false;
	}

	plc_data.ios.removeAt(ioIndex);
	ed.setPlcMasterData(plc_data);
	element->setElementData(ed);
	if (element->scene()) element->update();
	return true;
}

namespace {

/**
	Reading order for items that have no identity but their position:
	top to bottom, then left to right.

	On sceneBoundingRect(), not pos(): a QetShapeItem keeps its geometry in
	its line/rect/polygon, and its pos() stays at the origin, so three
	shapes drawn in different places all sort as (0, 0) and the ordering
	collapses -- which is exactly what the first version of this did, and
	it made every shape index refer to whichever one the set happened to
	yield first. The scene bounding rect reflects where the item actually
	is for both kinds.
*/
template <typename T>
QList<T *> sortedByPosition(const QList<T *> &items_in)
{
	QList<T *> list = items_in;
	std::sort(list.begin(), list.end(), [](T *a, T *b) {
		const QPointF pa = a->sceneBoundingRect().topLeft();
		const QPointF pb = b->sceneBoundingRect().topLeft();
		if (pa.y() != pb.y()) return pa.y() < pb.y();
		if (pa.x() != pb.x()) return pa.x() < pb.x();
		// Two items genuinely at the same point still need a total order,
		// or std::sort's result depends on the set's iteration order.
		return a < b;
	});
	return list;
}

template <typename T>
QList<T *> sortedByPosition(const QSet<T *> &items)
{
	// Qt 6 makes QVector an alias of QList, so this one overload also
	// serves m_tables (a QVector<QetGraphicsTableItem *>) without a
	// separate one -- adding one was a redefinition error, not a second
	// overload, on this Qt version.
	return sortedByPosition(QList<T *>(items.cbegin(), items.cend()));
}

} // namespace

QList<IndependentTextItem *> QetScriptApi::sortedTexts(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_text_fields);
}

QList<QetShapeItem *> QetScriptApi::sortedShapes(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_shapes);
}

IndependentTextItem *QetScriptApi::findText(int folioIndex, int textIndex, const QString &caller)
{
	const QList<IndependentTextItem *> list = sortedTexts(folioIndex);
	if (textIndex < 0 || textIndex >= list.count()) {
		log(QStringLiteral("qet.%1: folio %2 has %3 independent text(s), no index %4")
			.arg(caller).arg(folioIndex).arg(list.count()).arg(textIndex));
		return nullptr;
	}
	return list.at(textIndex);
}

QStringList QetScriptApi::texts(int folioIndex) const
{
	QStringList out;
	const QList<IndependentTextItem *> list = sortedTexts(folioIndex);
	for (int i = 0 ; i < list.count() ; ++i)
	{
		IndependentTextItem *t = list.at(i);
		const QPointF at = t->sceneBoundingRect().topLeft();
		out << QStringLiteral("%1: '%2' at (%3, %4) %5")
				.arg(i)
				.arg(t->toPlainText())
				.arg(at.x())
				.arg(at.y())
				.arg(t->uuid().toString());
	}
	return out;
}

/**
	@brief QetScriptApi::addText
	Place a free-standing text, as the "add text" tool does.
	@return its index in texts(), or -1
*/
int QetScriptApi::addText(int folioIndex, const QString &text, double x, double y)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addText: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	Diagram *diagram = built(diagrams.at(folioIndex));

	auto *item = new IndependentTextItem();
	item->setPlainText(text);
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return sortedTexts(folioIndex).indexOf(item);
}

/**
	@brief QetScriptApi::addFormattedText
	addText() with a font size and an alignment of its own.
	@param x, @param y : where the top of the text goes: its left edge for
	@p align "left", its middle for "center", its right edge for "right"
	@param size : in points, or 0 for the size addText() gives
	@param bold : false is not bold, even if the usual font is
	@param align : "left", "center" or "right"; lines of a text of several
	lines are aligned to each other the same way
	@return its index in texts(), or -1
*/
int QetScriptApi::addFormattedText(int folioIndex, const QString &text, double x, double y,
								   double size, bool bold, const QString &align)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addFormattedText: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	if (!(size >= 0 && size <= 1000)) {
		log(QStringLiteral("qet.addFormattedText: size %1 is not a number of points from "
						   "0 (the usual size) to 1000").arg(size));
		return -1;
	}
	Qt::Alignment alignment;
	if (align == QLatin1String("left"))        alignment = Qt::AlignLeft;
	else if (align == QLatin1String("center")) alignment = Qt::AlignHCenter;
	else if (align == QLatin1String("right"))  alignment = Qt::AlignRight;
	else {
		log(QStringLiteral("qet.addFormattedText: unknown alignment '%1'; expected left, "
						   "center or right").arg(align));
		return -1;
	}
	Diagram *diagram = built(diagrams.at(folioIndex));

	auto *item = new IndependentTextItem();
	QFont font = item->font();
	if (size > 0) font.setPointSizeF(size);
	if (font.bold() != bold) {
			//A style name ("Regular") is saved too and wins over the weight
		font.setStyleName(QString());
		font.setBold(bold);
	}
	item->setFont(font);
	item->setPlainText(text);
	if (alignment != Qt::AlignLeft) {
		item->alignLines(alignment);
		item->setFitsWidth(true);
	}
	const QPointF pos = TextAnchor::itemPosFor(item, alignment | Qt::AlignTop, QPointF(x, y));
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, pos));
	return sortedTexts(folioIndex).indexOf(item);
}

QString QetScriptApi::textContent(int folioIndex, int textIndex) const
{
	auto *self = const_cast<QetScriptApi *>(this);
	IndependentTextItem *item = self->findText(folioIndex, textIndex, QStringLiteral("textContent"));
	if (!item) return QString();
	return item->toPlainText();
}

/**
	@brief QetScriptApi::setTextContent
	Change the words of a text. A centred or right-aligned one stays so, and
	keeps its middle or its right edge where it is.
	@return true if the text was changed, or already held these words
*/
bool QetScriptApi::setTextContent(int folioIndex, int textIndex, const QString &text)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTextContent: project is read-only"));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("setTextContent"));
	if (!item) return false;
	if (item->toPlainText() == text) return true;

		//A fitted text too, whose lines may have been aligned differently
		//since: undo gives them back
	if (item->lineAlignment() != Qt::AlignLeft || item->fitsWidth()) {
		m_project->undoStack()->push(new SetAlignedTextCommand(item, text, true));
		return true;
	}

	auto *cmd = new QPropertyUndoCommand(item, "plainText",
										 QVariant(item->toPlainText()), QVariant(text));
	cmd->setText(QObject::tr("Edit a text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::setTextColor(int folioIndex, int textIndex, const QString &color)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTextColor: project is read-only"));
		return false;
	}
	const QColor new_color(color);
	if (!new_color.isValid()) {
		log(QStringLiteral("qet.setTextColor: '%1' is not a valid colour").arg(color));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("setTextColor"));
	if (!item) return false;
	if (item->color() == new_color) return true;

	auto *cmd = new QPropertyUndoCommand(item, "color",
										 QVariant(item->color()), QVariant(new_color));
	cmd->setText(QObject::tr("Change the color of a text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::setTextRotation(int folioIndex, int textIndex, double angle)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTextRotation: project is read-only"));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("setTextRotation"));
	if (!item) return false;

	auto *cmd = new QPropertyUndoCommand(item, "rotation",
										 QVariant(item->rotation()),
										 QVariant(item->rotation() + angle));
	cmd->setText(QObject::tr("Rotate a text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::deleteText(int folioIndex, int textIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteText: project is read-only"));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("deleteText"));
	if (!item) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_text_fields << item;
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

QStringList QetScriptApi::shapes(int folioIndex) const
{
	QStringList out;
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	for (int i = 0 ; i < list.count() ; ++i)
	{
		QetShapeItem *shape = list.at(i);
		const QRectF r = shape->sceneBoundingRect();
		out << QStringLiteral("%1: %2 (%3, %4) to (%5, %6) %7")
				.arg(i)
				.arg(shape->name())
				.arg(r.left()).arg(r.top()).arg(r.right()).arg(r.bottom())
				.arg(shape->uuid().toString());
	}
	return out;
}

/**
	@brief QetScriptApi::addShape
	Draw a line, rectangle, ellipse or polygon, as the shape tools do.
	Path is deliberately absent: it is built by successive clicks and has
	no two-point form to give here.
	@return the shape's index in shapes(), or -1
*/
int QetScriptApi::addShape(int folioIndex, const QString &type,
						   double x1, double y1, double x2, double y2)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addShape: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;

	QetShapeItem::ShapeType shape_type;
	const QString t = type.toLower();
	if (t == QLatin1String("line"))           shape_type = QetShapeItem::Line;
	else if (t == QLatin1String("rectangle")) shape_type = QetShapeItem::Rectangle;
	else if (t == QLatin1String("ellipse"))   shape_type = QetShapeItem::Ellipse;
	else if (t == QLatin1String("polygon"))   shape_type = QetShapeItem::Polygon;
	else {
		log(QStringLiteral("qet.addShape: unknown shape '%1'; expected line, "
						   "rectangle, ellipse or polygon").arg(type));
		return -1;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *shape = new QetShapeItem(QPointF(x1, y1), QPointF(x2, y2), shape_type);
	diagram->undoStack().push(new AddGraphicsObjectCommand(shape, diagram, QPointF(0, 0)));
	return sortedShapes(folioIndex).indexOf(shape);
}

namespace {
// Match every requested conductor once, keeping the order along the line.
bool selectCableCrossings(QList<CableCrossing> &crossings,
						  const QStringList &conductorUuids)
{
	if (conductorUuids.isEmpty()) return true;
	QSet<QUuid> wanted;
	for (const QString &text : conductorUuids) {
		const QUuid uuid(text);
		if (uuid.isNull() || wanted.contains(uuid)) return false;
		wanted.insert(uuid);
	}
	QList<CableCrossing> selected;
	for (const CableCrossing &crossing : std::as_const(crossings)) {
		if (crossing.conductor && wanted.remove(crossing.conductor->uuid()))
			selected.append(crossing);
	}
	if (!wanted.isEmpty()) return false;
	crossings = selected;
	return true;
}
} // namespace

/**
	@brief QetScriptApi::addCable
	Draw a cable across conductors, as the cable tool does: the line from
	(x1, y1) to (x2, y2) on the folio becomes the cable's trunk, every
	conductor it crosses gets the next core, in order along the line, and
	with it the colour @p coreColors lists at that place. The cable is a
	new one, named @p designation (the next free name when empty), of
	type @p type, as long as @p length says. One undo step, through the
	same AddCableCommand the tool pushes.
	A conductor another cable already holds is not taken away from it:
	the call is refused instead, since a script cannot be asked, as the
	tool's dialog asks, whether to move it.
	An optional conductorUuids list selects only those crossed wires. Every
	named wire must be crossed and named once; other wires remain untouched.
	@return the cable's uuid, or an empty string
*/
QString QetScriptApi::addCable(int folioIndex, const QString &designation,
							   const QString &type, const QStringList &coreColors,
							   const QString &length,
							   double x1, double y1, double x2, double y2,
							   const QStringList &conductorUuids)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addCable: project is read-only"));
		return QString();
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	Diagram *diagram = built(diagrams.at(folioIndex));

	const QLineF line(QPointF(x1, y1), QPointF(x2, y2));
	QList<CableCrossing> crossings = CableManager::crossedConductors(diagram, line);
	if (!selectCableCrossings(crossings, conductorUuids)) return {};
	if (crossings.isEmpty()) {
		log(QStringLiteral("qet.addCable: the line crosses no conductor"));
		return QString();
	}
	for (const CableCrossing &crossing : crossings) {
		if (crossing.conductor && !crossing.conductor->properties().m_cable_uuid.isNull()) {
			log(QStringLiteral("qet.addCable: a crossed conductor already belongs to a cable"));
			return QString();
		}
	}

	Cable *cable = m_project->newCable();
	cable->setType(type);
	cable->setCoreCount(qMax(int(coreColors.size()), int(crossings.size())));
	cable->setCoreColors(coreColors);
	cable->setLength(length);
	if (designation.trimmed().isEmpty()) {
		cable->setDesignation(CableManager::nextDesignation(m_project, diagram));
	} else {
		cable->setDesignation(designation.trimmed());
		cable->setDesignationByHand(true);
	}

	CablePartData part;
	part.uuid = QUuid::createUuid();
	part.diagram = diagram->uuid();
	part.p1 = line.p1();
	part.p2 = line.p2();
	cable->addPart(part);

	int core_number = 0;
	for (const CableCrossing &crossing : crossings)
	{
		Conductor *conductor = crossing.conductor;
		if (!conductor) continue;
		CableManager::claimConductor(m_project, conductor, cable);
			//A cable binds a conductor by its identity (@see
			//CableCreateDialog::assignCrossings)
		conductor->setUuid(conductor->uuid());
		CableCore core;
		core.core = core_number++;
		core.part = part.uuid;
		core.conductor = conductor->uuid();
		core.position = crossing.position;
		cable->setCore(core);
	}

	auto *item = new CablePart(part);
	item->setCable(cable);
	diagram->addItem(item);
	m_project->undoStack()->push(new AddCableCommand(cable, item, diagram, true));
	return cable->uuid().toString();
}

/**
	@brief QetScriptApi::cables
	@return one line per cable of the project: designation, type, cores
	used of cores, length and uuid
*/
QStringList QetScriptApi::cables() const
{
	QStringList out;
	if (!m_project) return out;
	for (Cable *cable : m_project->cables()) {
		out << QStringLiteral("%1: %2, %3/%4 cores, %5 %6")
				.arg(cable->designation(), cable->type())
				.arg(cable->usedCoreCount()).arg(cable->coreCount())
				.arg(cable->length(), cable->uuid().toString());
	}
	return out;
}


/**
	@brief QetScriptApi::cableProperties
	Read the cable's editable fields by identity, including its text formats.
	Offsets are scene units; fonts use QET's saved font descriptions.
*/
QVariantMap QetScriptApi::cableProperties(const QString &cableUuid) const
{
	Cable *cable = CableManager::cableByUuid(m_project, QUuid(cableUuid));
	if (!cable) return {};
	const CableProperties p = cable->properties();
	QVariantMap out{
		{QStringLiteral("designation"), p.designation},
		{QStringLiteral("type"), p.type},
		{QStringLiteral("manufacturer"), p.manufacturer},
		{QStringLiteral("manufacturer_reference"), p.manufacturer_reference},
		{QStringLiteral("article_number"), p.article_number},
		{QStringLiteral("machine_manufacturer_reference"), p.machine_manufacturer_reference},
		{QStringLiteral("supplier"), p.supplier},
		{QStringLiteral("ean"), p.ean},
		{QStringLiteral("cross_section"), p.cross_section},
		{QStringLiteral("comment"), p.comment},
		{QStringLiteral("installation"), p.installation},
		{QStringLiteral("location"), p.location},
		{QStringLiteral("length"), p.length},
		{QStringLiteral("show_designation"), p.show_designation},
		{QStringLiteral("show_type"), p.show_type},
		{QStringLiteral("show_installation"), p.show_installation},
		{QStringLiteral("show_location"), p.show_location},
		{QStringLiteral("show_length"), p.show_length},
		{QStringLiteral("show_core_names"), p.show_core_names},
		{QStringLiteral("text_offset_x"), p.text_offset.x()},
		{QStringLiteral("text_offset_y"), p.text_offset.y()},
		{QStringLiteral("core_offset_x"), p.core_offset.x()},
		{QStringLiteral("core_offset_y"), p.core_offset.y()}
	};
	const QStringList keys{QStringLiteral("designation"), QStringLiteral("type"),
		QStringLiteral("installation"), QStringLiteral("location"),
		QStringLiteral("length"), QStringLiteral("cores")};
	for (const QString &key : keys) {
		const CableTextFormat format = p.texts.value(key);
		out.insert(QStringLiteral("font.") + key, format.font);
		if (key != QLatin1String("cores")) {
			const QString align = format.alignment == Qt::AlignLeft ? QStringLiteral("left")
				: format.alignment == Qt::AlignHCenter ? QStringLiteral("center")
				: format.alignment == Qt::AlignRight ? QStringLiteral("right")
				: QStringLiteral("default");
			out.insert(QStringLiteral("alignment.") + key, align);
		}
	}
	return out;
}

/**
	@brief QetScriptApi::setCableProperty
	Edit one existing cable field through the properties dialog's undo command.
	Invalid fields or values leave both the project and undo stack untouched.
	Changing the type here changes its text only, not its cores or assignments.
*/
bool QetScriptApi::setCableProperty(const QString &cableUuid,
		const QString &property, const QString &value)
{
	if (!m_project || m_project->isReadOnly()) return false;
	Cable *cable = CableManager::cableByUuid(m_project, QUuid(cableUuid));
	if (!cable || !cableProperties(cableUuid).contains(property)) return false;
	const CableProperties before = cable->properties();
	CableProperties after = before;
	if (property == QLatin1String("designation")) {
		if (value.trimmed().isEmpty()) return false;
		after.designation = value.trimmed();
		after.designation_by_hand = true;
	} else if (property == QLatin1String("type")) after.type = value;
	else if (property == QLatin1String("manufacturer")) after.manufacturer = value;
	else if (property == QLatin1String("manufacturer_reference")) after.manufacturer_reference = value;
	else if (property == QLatin1String("article_number")) after.article_number = value;
	else if (property == QLatin1String("machine_manufacturer_reference")) after.machine_manufacturer_reference = value;
	else if (property == QLatin1String("supplier")) after.supplier = value;
	else if (property == QLatin1String("ean")) after.ean = value;
	else if (property == QLatin1String("cross_section")) after.cross_section = value;
	else if (property == QLatin1String("comment")) after.comment = value;
	else if (property == QLatin1String("installation")) after.installation = value;
	else if (property == QLatin1String("location")) after.location = value;
	else if (property == QLatin1String("length")) after.length = value;
	else if (property.startsWith(QLatin1String("show_"))) {
		if (value != QLatin1String("true") && value != QLatin1String("false")) return false;
		const bool show = value == QLatin1String("true");
		if (property == QLatin1String("show_designation")) after.show_designation = show;
		else if (property == QLatin1String("show_type")) after.show_type = show;
		else if (property == QLatin1String("show_installation")) after.show_installation = show;
		else if (property == QLatin1String("show_location")) after.show_location = show;
		else if (property == QLatin1String("show_length")) after.show_length = show;
		else after.show_core_names = show;
	} else if (property.contains(QLatin1String("_offset_"))) {
		bool ok = false;
		const double offset = value.toDouble(&ok);
		if (!ok || !std::isfinite(offset)) return false;
		if (property == QLatin1String("text_offset_x")) after.text_offset.setX(offset);
		else if (property == QLatin1String("text_offset_y")) after.text_offset.setY(offset);
		else if (property == QLatin1String("core_offset_x")) after.core_offset.setX(offset);
		else after.core_offset.setY(offset);
	} else if (property.startsWith(QLatin1String("font."))) {
		QFont font;
		if (!value.isEmpty() && !QETUtils::fontFromString(font, value)) return false;
		after.texts[property.mid(5)].font = value;
	} else if (property.startsWith(QLatin1String("alignment."))) {
		int alignment = 0;
		if (value == QLatin1String("left")) alignment = Qt::AlignLeft;
		else if (value == QLatin1String("center")) alignment = Qt::AlignHCenter;
		else if (value == QLatin1String("right")) alignment = Qt::AlignRight;
		else if (value != QLatin1String("default")) return false;
		after.texts[property.mid(10)].alignment = alignment;
	}
	if (after != before) {
		m_project->undoStack()->push(new ChangeCablePropertiesCommand(cable, before, after));
	}
	return true;
}

/** @brief QetScriptApi::cableParts Read section identities and scene geometry. */
QVariantList QetScriptApi::cableParts(const QString &cableUuid) const
{
	Cable *cable = CableManager::cableByUuid(m_project, QUuid(cableUuid));
	if (!cable) return {};
	QVariantList out;
	for (const CablePartData &part : cable->parts()) {
		out.append(QVariantMap{
			{QStringLiteral("uuid"), part.uuid.toString()},
			{QStringLiteral("diagram"), part.diagram.toString()},
			{QStringLiteral("x1"), part.p1.x()}, {QStringLiteral("y1"), part.p1.y()},
			{QStringLiteral("x2"), part.p2.x()}, {QStringLiteral("y2"), part.p2.y()}});
	}
	return out;
}

/**
	@brief QetScriptApi::addCablePart
	Draw another section of an existing cable. Each zero-based core index
	matches a selected conductor in crossing order. An omitted or empty
	conductor list includes all crossings. With both lists empty, draw an
	unassigned continuation.
*/
QString QetScriptApi::addCablePart(int folioIndex, const QString &cableUuid,
		const QVariantList &coreIndices, double x1, double y1, double x2, double y2,
		const QStringList &conductorUuids)
{
	if (!m_project || m_project->isReadOnly()) return {};
	Cable *cable = CableManager::cableByUuid(m_project, QUuid(cableUuid));
	const QList<Diagram *> diagrams = m_project->folios();
	if (!cable || folioIndex < 0 || folioIndex >= diagrams.size()) return {};
	if (!std::isfinite(x1) || !std::isfinite(y1)
			|| !std::isfinite(x2) || !std::isfinite(y2)
			|| (x1 == x2 && y1 == y2)) return {};
	Diagram *diagram = built(diagrams.at(folioIndex));
	const QLineF line(x1, y1, x2, y2);
	QList<CableCrossing> crossings = CableManager::crossedConductors(diagram, line);
	if (!selectCableCrossings(crossings, conductorUuids)) return {};
	if ((!coreIndices.isEmpty() || !conductorUuids.isEmpty())
			&& coreIndices.size() != crossings.size()) return {};
	QList<int> indices;
	for (const QVariant &value : coreIndices) {
		bool ok = false;
		const double number = value.toDouble(&ok);
		if (!ok || value.userType() == QMetaType::Bool || !std::isfinite(number) || number < 0
				|| number >= cable->coreCount() || std::floor(number) != number) return {};
		const int index = int(number);
		if (indices.contains(index) || cable->hasCore(index)) return {};
		indices.append(index);
	}
	if (!indices.isEmpty()) {
		for (const CableCrossing &crossing : crossings) {
			if (!crossing.conductor || !crossing.conductor->properties().m_cable_uuid.isNull()) return {};
		}
	}
	CablePartData part;
	part.uuid = QUuid::createUuid();
	part.diagram = diagram->uuid();
	part.p1 = line.p1();
	part.p2 = line.p2();
	cable->addPart(part);
	for (int i = 0; i < indices.size(); ++i) {
		const CableCrossing &crossing = crossings.at(i);
		crossing.conductor->setUuid(crossing.conductor->uuid());
		CableCore core;
		core.core = indices.at(i);
		core.part = part.uuid;
		core.conductor = crossing.conductor->uuid();
		core.position = crossing.position;
		cable->setCore(core);
	}
	auto *item = new CablePart(part);
	item->setCable(cable);
	diagram->addItem(item);
	m_project->undoStack()->push(new AddCableCommand(cable, item, diagram, false));
	return part.uuid.toString();
}

namespace {
const QStringList &shapePropertyNames()
{
	static const QStringList n{QStringLiteral("color"), QStringLiteral("fill"),
		QStringLiteral("width"), QStringLiteral("line-style"), QStringLiteral("rotation")};
	return n;
}
} // namespace

QString QetScriptApi::shapeProperty(int folioIndex, int shapeIndex, const QString &property) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return QString();
	QetShapeItem *shape = list.at(shapeIndex);
	if (property == QLatin1String("color"))  return shape->pen().color().name();
	if (property == QLatin1String("width"))  return QString::number(shape->pen().widthF());
	if (property == QLatin1String("fill"))
		return shape->brush().style() == Qt::NoBrush ? QStringLiteral("none") : shape->brush().color().name();
	if (property == QLatin1String("rotation")) return QString::number(shape->rotation());
	if (property == QLatin1String("line-style")) {
		switch (shape->pen().style()) {
			case Qt::DashLine:    return QStringLiteral("dashed");
			case Qt::DotLine:     return QStringLiteral("dotted");
			case Qt::DashDotLine: return QStringLiteral("dashdot");
			default:              return QStringLiteral("solid");
		}
	}
	return QString();
}

/**
	@brief QetScriptApi::setShapeProperty
	Change one aspect of a shape's look through QPropertyUndoCommand on the
	"pen", "brush" or "rotation" property, the properties the shape's own
	style editor publishes. Values are validated and refused rather than
	stored: a colour that does not parse, a non-positive width, a line
	style outside solid/dashed/dotted/dashdot.
*/
bool QetScriptApi::setShapeProperty(int folioIndex, int shapeIndex,
									const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setShapeProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!shapePropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, shapePropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.%1: folio %2 has %3 shape(s), no index %4")
			.arg(caller).arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);

	QString what;
	QVariant old_value, new_value;
	const char *qt_property = nullptr;
	if (property == QLatin1String("color") || property == QLatin1String("width")
		|| property == QLatin1String("line-style"))
	{
		QPen pen = shape->pen();
		if (property == QLatin1String("color")) {
			const QColor c(value);
			if (!c.isValid()) { log(QStringLiteral("qet.%1: '%2' is not a valid colour").arg(caller, value)); return false; }
			pen.setColor(c);
		} else if (property == QLatin1String("width")) {
			bool ok = false;
			const double w = value.toDouble(&ok);
			if (!ok || w <= 0) { log(QStringLiteral("qet.%1: '%2' is not a positive width").arg(caller, value)); return false; }
			pen.setWidthF(w);
		} else {
			if (value == QLatin1String("solid"))        pen.setStyle(Qt::SolidLine);
			else if (value == QLatin1String("dashed"))  pen.setStyle(Qt::DashLine);
			else if (value == QLatin1String("dotted"))  pen.setStyle(Qt::DotLine);
			else if (value == QLatin1String("dashdot")) pen.setStyle(Qt::DashDotLine);
			else { log(QStringLiteral("qet.%1: unknown line-style '%2'").arg(caller, value)); return false; }
		}
		if (pen == shape->pen()) return true;
		old_value = shape->pen(); new_value = pen; qt_property = "pen"; what = QObject::tr("Edit line of a form");
	}
	else if (property == QLatin1String("fill"))
	{
		QBrush brush = shape->brush();
		if (value == QLatin1String("none")) brush.setStyle(Qt::NoBrush);
		else {
			const QColor c(value);
			if (!c.isValid()) { log(QStringLiteral("qet.%1: '%2' is not a valid colour").arg(caller, value)); return false; }
			brush.setStyle(Qt::SolidPattern); brush.setColor(c);
		}
		if (brush == shape->brush()) return true;
		old_value = shape->brush(); new_value = brush; qt_property = "brush"; what = QObject::tr("Edit filling a form");
	}
	else
	{
		bool ok = false;
		const double angle = value.toDouble(&ok);
		if (!ok) { log(QStringLiteral("qet.%1: '%2' is not an angle").arg(caller, value)); return false; }
		if (angle == shape->rotation()) return true;
		old_value = shape->rotation(); new_value = angle; qt_property = "rotation"; what = QObject::tr("Rotate a shape");
	}

	auto *cmd = new QPropertyUndoCommand(shape, qt_property, old_value, new_value);
	cmd->setText(what);
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::deleteShape(int folioIndex, int shapeIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteShape: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.deleteShape: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_shapes << list.at(shapeIndex);
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

namespace {

bool variantToPointF(const QVariant &v, QPointF &out)
{
	const QVariantMap m = v.toMap();
	if (!m.contains(QStringLiteral("x")) || !m.contains(QStringLiteral("y"))) return false;
	bool okx = false, oky = false;
	const double x = m.value(QStringLiteral("x")).toDouble(&okx);
	const double y = m.value(QStringLiteral("y")).toDouble(&oky);
	if (!okx || !oky) return false;
	out = QPointF(x, y);
	return true;
}

QPolygonF variantToPolygon(const QVariantList &points, bool *ok)
{
	QPolygonF poly;
	for (const QVariant &v : points) {
		QPointF p;
		if (!variantToPointF(v, p)) { *ok = false; return {}; }
		poly << p;
	}
	*ok = true;
	return poly;
}

QVariantMap pointFToVariant(const QPointF &p)
{
	QVariantMap m;
	m.insert(QStringLiteral("x"), p.x());
	m.insert(QStringLiteral("y"), p.y());
	return m;
}

QetShapeItem::NodeKind nodeKindFromString(const QString &s)
{
	if (s == QLatin1String("smooth")) return QetShapeItem::NodeKind::Smooth;
	if (s == QLatin1String("symmetric")) return QetShapeItem::NodeKind::Symmetric;
	return QetShapeItem::NodeKind::Corner;
}

QString nodeKindToString(QetShapeItem::NodeKind k)
{
	switch (k) {
		case QetShapeItem::NodeKind::Smooth:    return QStringLiteral("smooth");
		case QetShapeItem::NodeKind::Symmetric: return QStringLiteral("symmetric");
		default:                                return QStringLiteral("corner");
	}
}

// Node format: {x, y, kind: "corner"|"smooth"|"symmetric", inHandle:
// {x,y}, outHandle: {x,y}} -- inHandle/outHandle are omitted (not merely
// null) when a node has none, matching PathNode's std::optional.
bool variantToPathNode(const QVariant &v, QetShapeItem::PathNode &out)
{
	const QVariantMap m = v.toMap();
	QPointF anchor;
	if (!variantToPointF(v, anchor)) return false;
	out.anchor = anchor;
	out.kind = nodeKindFromString(m.value(QStringLiteral("kind")).toString());
	if (m.contains(QStringLiteral("inHandle"))) {
		QPointF h;
		if (!variantToPointF(m.value(QStringLiteral("inHandle")), h)) return false;
		out.inHandle = h;
	}
	if (m.contains(QStringLiteral("outHandle"))) {
		QPointF h;
		if (!variantToPointF(m.value(QStringLiteral("outHandle")), h)) return false;
		out.outHandle = h;
	}
	return true;
}

QVariantMap pathNodeToVariant(const QetShapeItem::PathNode &n)
{
	QVariantMap m = pointFToVariant(n.anchor);
	m.insert(QStringLiteral("kind"), nodeKindToString(n.kind));
	if (n.inHandle) m.insert(QStringLiteral("inHandle"), pointFToVariant(*n.inHandle));
	if (n.outHandle) m.insert(QStringLiteral("outHandle"), pointFToVariant(*n.outHandle));
	return m;
}

} // namespace

/**
	@brief QetScriptApi::addPolygon
	Place a Polygon shape with as many points as given -- addShape()'s
	"polygon" only ever produces the degenerate two-point form, since it
	shares addShape()'s p1/p2 constructor and nothing else. Points are in
	scene coordinates, as [{x,y}, ...]. Returns the new shape's index, or
	-1 (at least 2 points are required).
*/
int QetScriptApi::addPolygon(int folioIndex, const QVariantList &points, bool closed)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPolygon: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	if (points.count() < 2) {
		log(QStringLiteral("qet.addPolygon: at least 2 points are required, got %1")
			.arg(points.count()));
		return -1;
	}
	bool ok = false;
	const QPolygonF poly = variantToPolygon(points, &ok);
	if (!ok) {
		log(QStringLiteral("qet.addPolygon: every point must be an {x, y} object"));
		return -1;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *shape = new QetShapeItem(poly.first(), poly.last(), QetShapeItem::Polygon);
	shape->setPolygon(poly);
	shape->setClosed(closed);
	diagram->undoStack().push(new AddGraphicsObjectCommand(shape, diagram, QPointF(0, 0)));
	return sortedShapes(folioIndex).indexOf(shape);
}

/**
	@brief QetScriptApi::shapePolygon
	A Polygon shape's own points, in scene coordinates, as [{x,y}, ...].
	Empty for any other shape type or an out-of-range index.
*/
QVariantList QetScriptApi::shapePolygon(int folioIndex, int shapeIndex) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return {};
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Polygon) return {};
	QVariantList result;
	for (const QPointF &p : shape->polygon())
		result << pointFToVariant(shape->mapToScene(p));
	return result;
}

/**
	@brief QetScriptApi::setShapePolygon
	Replace a Polygon shape's points through QPropertyUndoCommand on its
	"polygon" Q_PROPERTY, the same as dragging one of its point handles.
*/
bool QetScriptApi::setShapePolygon(int folioIndex, int shapeIndex, const QVariantList &points)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setShapePolygon: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapePolygon: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Polygon) {
		log(QStringLiteral("qet.setShapePolygon: shape %1 is not a polygon").arg(shapeIndex));
		return false;
	}
	if (points.count() < 2) {
		log(QStringLiteral("qet.setShapePolygon: at least 2 points are required, got %1")
			.arg(points.count()));
		return false;
	}
	bool ok = false;
	const QPolygonF poly = variantToPolygon(points, &ok);
	if (!ok) {
		log(QStringLiteral("qet.setShapePolygon: every point must be an {x, y} object"));
		return false;
	}

	const QVariant old_value = QVariant::fromValue(shape->polygon());
	const QVariant new_value = QVariant::fromValue(poly);
	if (shape->polygon() == poly) return true;
	auto *cmd = new QPropertyUndoCommand(shape, "polygon", old_value, new_value);
	cmd->setText(QObject::tr("Change the shape of %1").arg(shape->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::addPath
	Place a Path shape -- a Polygon's points plus, per node, a kind
	(corner/smooth/symmetric) and optional bezier in/out handles, the same
	model the pen tool and node-edit mode build. See variantToPathNode()
	for the node format. Returns the new shape's index, or -1 (at least 2
	nodes are required).
*/
int QetScriptApi::addPath(int folioIndex, const QVariantList &nodes, bool closed)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPath: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	if (nodes.count() < 2) {
		log(QStringLiteral("qet.addPath: at least 2 nodes are required, got %1").arg(nodes.count()));
		return -1;
	}
	QVector<QetShapeItem::PathNode> path_nodes;
	for (const QVariant &v : nodes) {
		QetShapeItem::PathNode node;
		if (!variantToPathNode(v, node)) {
			log(QStringLiteral("qet.addPath: every node must be an {x, y} object, "
							   "optionally with kind/inHandle/outHandle"));
			return -1;
		}
		path_nodes << node;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *shape = new QetShapeItem(path_nodes.first().anchor, path_nodes.last().anchor,
								   QetShapeItem::Path);
	shape->setPathNodes(path_nodes);
	shape->setClosed(closed);
	diagram->undoStack().push(new AddGraphicsObjectCommand(shape, diagram, QPointF(0, 0)));
	return sortedShapes(folioIndex).indexOf(shape);
}

/**
	@brief QetScriptApi::shapePathNodes
	A Path shape's own nodes, in scene coordinates -- see
	variantToPathNode()/pathNodeToVariant() for the format. Empty for any
	other shape type or an out-of-range index.
*/
QVariantList QetScriptApi::shapePathNodes(int folioIndex, int shapeIndex) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return {};
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Path) return {};
	QVariantList result;
	for (const QetShapeItem::PathNode &n : shape->pathNodes()) {
		QetShapeItem::PathNode scene_node = n;
		scene_node.anchor = shape->mapToScene(n.anchor);
		if (n.inHandle) scene_node.inHandle = shape->mapToScene(*n.inHandle);
		if (n.outHandle) scene_node.outHandle = shape->mapToScene(*n.outHandle);
		result << pathNodeToVariant(scene_node);
	}
	return result;
}

/**
	@brief QetScriptApi::setShapePathNodes
	Replace a Path shape's nodes. PathNode/QVector<PathNode> is not a
	Q_PROPERTY-friendly type (it holds std::optional<QPointF> members), so
	this reuses PromoteShapeCommand's generic before/after XML snapshot
	mechanism instead -- the same one the node-edit handle drag itself
	falls back to, and for the identical reason (see the PathAnchor case
	in QetShapeItem::associatedUndoCommand()).
*/
bool QetScriptApi::setShapePathNodes(int folioIndex, int shapeIndex, const QVariantList &nodes)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setShapePathNodes: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapePathNodes: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Path) {
		log(QStringLiteral("qet.setShapePathNodes: shape %1 is not a path").arg(shapeIndex));
		return false;
	}
	if (nodes.count() < 2) {
		log(QStringLiteral("qet.setShapePathNodes: at least 2 nodes are required, got %1")
			.arg(nodes.count()));
		return false;
	}
	QVector<QetShapeItem::PathNode> path_nodes;
	for (const QVariant &v : nodes) {
		QetShapeItem::PathNode node;
		if (!variantToPathNode(v, node)) {
			log(QStringLiteral("qet.setShapePathNodes: every node must be an {x, y} "
							   "object, optionally with kind/inHandle/outHandle"));
			return false;
		}
		path_nodes << node;
	}
	if (path_nodes == shape->pathNodes()) return true;

	const QDomElement before = shape->snapshotXml();
	shape->setPathNodes(path_nodes);
	const QDomElement after = shape->snapshotXml();

	auto *cmd = new PromoteShapeCommand(shape, before, after);
	cmd->setText(QObject::tr("Change the shape of %1").arg(shape->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::setShapeClosed
	Open or close a Polygon or Path shape through QPropertyUndoCommand on
	its "close" Q_PROPERTY. A no-op (returns true) on any other shape type,
	the same as QetShapeItem::setClosed() itself.
*/
bool QetScriptApi::setShapeClosed(int folioIndex, int shapeIndex, bool closed)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setShapeClosed: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapeClosed: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->isClosed() == closed) return true;

	auto *cmd = new QPropertyUndoCommand(shape, "close", shape->isClosed(), closed);
	cmd->setText(QObject::tr("Close/Open %1").arg(shape->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::setShapePanel
	Give shape @p shapeIndex of a folio its meaning in a cabinet layout:
	@p panelXml is a <panel role="surface|din_rail|duct|cutout|keepout" ...>
	element (see PanelData); "" makes it an ordinary shape again. One
	undo step.
*/
bool QetScriptApi::setShapePanel(int folioIndex, int shapeIndex, const QString &panelXml)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setShapePanel: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapePanel: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	PanelData data;
	if (!panelXml.trimmed().isEmpty()) {
		QDomDocument doc;
		if (!doc.setContent(panelXml)) {
			log(QStringLiteral("qet.setShapePanel: not XML: %1").arg(panelXml.left(80)));
			return false;
		}
		data = PanelData::fromXml(doc.documentElement());
		if (data.isNull()) {
			log(QStringLiteral("qet.setShapePanel: no <panel> with a known role"));
			return false;
		}
	}
	m_project->undoStack()->push(new ChangePanelDataCommand(list.at(shapeIndex), data));
	return true;
}

/**
	@brief QetScriptApi::shapePanel
	@return the <panel> element of a shape as text, empty for an ordinary shape
*/
QString QetScriptApi::shapePanel(int folioIndex, int shapeIndex) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return QString();
	const PanelData data = list.at(shapeIndex)->panelData();
	if (data.isNull()) return QString();
	QDomDocument doc;
	doc.appendChild(data.toXml(doc));
	return doc.toString(-1);
}

/**
	@brief QetScriptApi::panelSurface
	The mounting surface of a folio the panel calls work on: its first
	one, logged when there is none.
*/
QetShapeItem *QetScriptApi::panelSurface(int folioIndex, const QString &caller)
{
	if (!m_project) return nullptr;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.%1: no folio %2").arg(caller).arg(folioIndex));
		return nullptr;
	}
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(built(diagrams.at(folioIndex)));
	if (surfaces.isEmpty()) {
		log(QStringLiteral("qet.%1: folio %2 has no mounting surface").arg(caller).arg(folioIndex));
		return nullptr;
	}
	return surfaces.first();
}

/**
	@brief QetScriptApi::addPanelSurface
	A mounting surface of @p widthMm x @p heightMm at the top left of the
	folio; @p mmPerUnit 0: the scale at which it fits the folio.
	@return its index among the shapes of the folio, -1 on failure
*/
int QetScriptApi::addPanelSurface(int folioIndex, double widthMm, double heightMm,
								  const QString &designation, double mmPerUnit)
{
	if (!m_project || m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPanelSurface: no project or read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.addPanelSurface: no folio %1").arg(folioIndex));
		return -1;
	}
	PanelData data = PanelData::defaults(PanelData::Surface);
	data.designation = designation;
	data.mm_per_unit = mmPerUnit;
	QetShapeItem *shape = PanelBuilder::addSurface(built(diagrams.at(folioIndex)), widthMm, heightMm, data);
	return shape ? int(sortedShapes(folioIndex).indexOf(shape)) : -1;
}

/**
	@brief QetScriptApi::addPanelGrid
	Ducts along the edges of the folio's mounting surface and between
	@p rows rows of devices, one 35 mm DIN rail per row, @p ductMm wide.
	@return the number of parts added
*/
int QetScriptApi::addPanelGrid(int folioIndex, int rows, double ductMm)
{
	if (!m_project || m_project->isReadOnly()) return 0;
	QetShapeItem *surface = panelSurface(folioIndex, QStringLiteral("addPanelGrid"));
	return surface ? PanelBuilder::addGrid(surface, rows, ductMm) : 0;
}

/**
	@brief QetScriptApi::placePanelDevices
	Every device of the schematic that has a size (informations width_mm
	and height_mm) and is on no layout yet goes onto the DIN rails of the
	folio's mounting surface.
	@return the number of devices placed
*/
int QetScriptApi::placePanelDevices(int folioIndex)
{
	if (!m_project || m_project->isReadOnly()) return 0;
	QetShapeItem *surface = panelSurface(folioIndex, QStringLiteral("placePanelDevices"));
	if (!surface) return 0;
	QList<PanelBuilder::Candidate> chosen;
	for (const PanelBuilder::Candidate &c : PanelBuilder::candidates(qobject_cast<Diagram *>(surface->scene())))
		if (!c.placed) chosen << c;
	QStringList report;
	const int placed = PanelBuilder::placeDevices(surface, chosen, &report);
	for (const QString &line : std::as_const(report)) log(QStringLiteral("qet.placePanelDevices: ") + line);
	return placed;
}

/**
	@brief QetScriptApi::placePanelTerminalStrip
	The terminal strip @p name of the project onto the first DIN rail of
	the folio's mounting surface with room for it: as long as the widths
	of its terminals, @p heightMm across the rail.
*/
bool QetScriptApi::placePanelTerminalStrip(int folioIndex, const QString &name, double heightMm)
{
	if (!m_project || m_project->isReadOnly()) return false;
	QetShapeItem *surface = panelSurface(folioIndex, QStringLiteral("placePanelTerminalStrip"));
	if (!surface) return false;
	for (TerminalStrip *strip : m_project->terminalStrip())
		if (strip && strip->name() == name)
			return PanelBuilder::placeTerminalStrip(surface, name, PanelBuilder::terminalWidths(strip), heightMm);
	log(QStringLiteral("qet.placePanelTerminalStrip: no terminal strip %1").arg(name));
	return false;
}

/**
	@brief QetScriptApi::panelReport
	@return JSON: one entry per mounting surface of the folio with its
	size, the holes (kind, x and y in mm from its zero point, what made
	them), the devices on it, the cut list and the warnings
*/
QString QetScriptApi::panelReport(int folioIndex) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	const auto round1 = [](double v) {return qRound(v * 10) / 10.0;};
	QJsonArray surfaces;
	for (QetShapeItem *surface : PanelLayout::surfaces(built(diagrams.at(folioIndex))))
	{
		const PanelLayout layout(surface);
		QJsonObject s;
		s[QStringLiteral("name")] = layout.name();
		s[QStringLiteral("width_mm")] = round1(layout.widthMm());
		s[QStringLiteral("height_mm")] = round1(layout.heightMm());
		QJsonArray holes;
		for (const PanelHole &h : layout.holes()) {
			QJsonObject o;
			o[QStringLiteral("kind")] = h.kindName();
			o[QStringLiteral("x")] = round1(h.x);
			o[QStringLiteral("y")] = round1(h.y);
			o[QStringLiteral("source")] = h.source;
			holes.append(o);
		}
		s[QStringLiteral("holes")] = holes;
		QJsonArray devices;
		for (const PanelDevice &d : layout.devices()) {
			QJsonObject o;
			o[QStringLiteral("designation")] = d.designation;
			o[QStringLiteral("on_rail")] = d.on_rail;
			o[QStringLiteral("x")] = round1(d.rect_mm.left());
			o[QStringLiteral("y")] = round1(d.rect_mm.top());
			o[QStringLiteral("width_mm")] = round1(d.rect_mm.width());
			o[QStringLiteral("height_mm")] = round1(d.rect_mm.height());
			devices.append(o);
		}
		s[QStringLiteral("devices")] = devices;
		s[QStringLiteral("cut_list")] = QJsonArray::fromStringList(layout.cutList());
		s[QStringLiteral("warnings")] = QJsonArray::fromStringList(layout.warnings());
		surfaces.append(s);
	}
	return QString::fromUtf8(QJsonDocument(surfaces).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::exportPanelDxf
	One DXF file of the drilling pattern per mounting surface of the folio
	into @p outDir, named after the surface; two surfaces of the same name
	get distinct files (PanelDxf::fileNames()).
	@return the files written
*/
QStringList QetScriptApi::exportPanelDxf(int folioIndex, const QString &outDir, bool labels)
{
	QStringList written;
	if (!m_project) return written;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return written;
	if (!QDir().mkpath(outDir)) {
		log(QStringLiteral("qet.exportPanelDxf: cannot create %1").arg(outDir));
		return written;
	}
	PanelDxf::Options options;
	options.labels = labels;
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(built(diagrams.at(folioIndex)));
	QStringList names;
	for (QetShapeItem *surface : surfaces) names << PanelLayout(surface).name();
	const QStringList files = PanelDxf::fileNames(names);
	for (int i = 0; i < surfaces.size(); ++i)
	{
		const PanelLayout layout(surfaces.at(i));
		const QString path = QDir(outDir).filePath(files.at(i));
		QString error;
		if (PanelDxf::write(layout, path, options, &error)) written << path;
		else log(QStringLiteral("qet.exportPanelDxf: %1: %2").arg(path, error));
	}
	return written;
}

/**
	@brief QetScriptApi::panelCheck
	The layout check of the folio (PanelCheck): a duct filled to
	@p fillLimitPercent or more is a finding.
	@return JSON: one entry per mounting surface with its findings (part,
	text), and the devices and terminal strips no layout holds yet
*/
QString QetScriptApi::panelCheck(int folioIndex, double fillLimitPercent) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	Diagram *diagram = built(diagrams.at(folioIndex));
	QJsonArray surfaces;
	for (QetShapeItem *surface : PanelLayout::surfaces(diagram))
	{
		const PanelLayout layout(surface);
		QJsonArray findings;
		for (const PanelFinding &f : PanelCheck::check(layout, fillLimitPercent))
			findings.append(QJsonObject{{QStringLiteral("part"), f.part}, {QStringLiteral("text"), f.text}});
		surfaces.append(QJsonObject{{QStringLiteral("name"), layout.name()},
									{QStringLiteral("findings"), findings}});
	}
	const QJsonObject out{{QStringLiteral("surfaces"), surfaces},
						  {QStringLiteral("not_placed"), QJsonArray::fromStringList(PanelCheck::notPlaced(diagram))}};
	return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::panelWiring
	@return JSON: one entry per mounting surface of the folio with the
	wires routed through its ducts and the fill of each duct (PanelWiring)
*/
QString QetScriptApi::panelWiring(int folioIndex) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	QJsonArray surfaces;
	for (QetShapeItem *surface : PanelLayout::surfaces(built(diagrams.at(folioIndex))))
	{
		const PanelLayout layout(surface);
		QJsonObject o = PanelWiring::route(layout).toJson();
		o.insert(QStringLiteral("name"), layout.name());
		surfaces.append(o);
	}
	return QString::fromUtf8(QJsonDocument(surfaces).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::exportPanelWireList
	The wire list of the mounting surfaces of the folio as CSV into
	@p path, with @p reserveMm at each end of a wire in its cut length.
	@return false when the folio has no mounting surface or the file
	cannot be written
*/
bool QetScriptApi::exportPanelWireList(int folioIndex, const QString &path, double reserveMm)
{
	QetShapeItem *first = panelSurface(folioIndex, QStringLiteral("exportPanelWireList"));
	if (!first) return false;
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(qobject_cast<Diagram *>(first->scene()));
	QString csv;
	for (QetShapeItem *surface : surfaces)
	{
		const PanelLayout layout(surface);
		if (surfaces.size() > 1) csv += layout.name() + QLatin1Char('\n');
		csv += PanelWiring::route(layout).wireListCsv(reserveMm);
	}
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
		log(QStringLiteral("qet.exportPanelWireList: %1").arg(file.errorString()));
		return false;
	}
	file.write(csv.toUtf8());
	return true;
}

/**
	@brief QetScriptApi::exportPanel3D
	The cabinet layout of the folio in 3D as a binary glTF file (.glb) at
	@p path: the surfaces, rails, ducts and devices as boxes of their
	size, a device with an assigned STEP model (information step_file) as
	that model when QElectroTech is built with Open CASCADE, turned and
	shifted as step_orientation (or step_rotation) and step_offset say.
	What could not be shown as it is goes to the log.
	@return false when the folio has no mounting surface or the file
	cannot be written
*/
bool QetScriptApi::exportPanel3D(int folioIndex, const QString &path)
{
	if (!m_project) return false;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	QStringList notes;
	const QList<Panel3DBody> bodies = Panel3D::build(built(diagrams.at(folioIndex)), &notes);
	for (const QString &note : std::as_const(notes)) log(QStringLiteral("qet.exportPanel3D: ") + note);
	if (bodies.isEmpty()) {
		log(QStringLiteral("qet.exportPanel3D: the folio has no mounting surface"));
		return false;
	}
	QString error;
	if (!Panel3D::writeGlb(bodies, path, &error)) {
		log(QStringLiteral("qet.exportPanel3D: %1: %2").arg(path, error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::tables
	The tables and views the project database holds, as "name (type)".

	Worth reading before writing a query against them: the three *_view
	entries are the queryable surface and are named for it; the tables are
	how the cache is arranged today.
*/
QStringList QetScriptApi::tables() const
{
	QStringList list;
	if (!m_project || !m_project->dataBase()) return list;

	QSqlQuery q = m_project->dataBase()->newQuery(QStringLiteral(
		"SELECT name, type FROM sqlite_master WHERE type IN ('table','view') "
		"ORDER BY type, name"));
	while (q.next()) {
		list << QStringLiteral("%1 (%2)").arg(q.value(0).toString(), q.value(1).toString());
	}
	return list;
}

/**
	@brief QetScriptApi::query
	Run a read-only SELECT against the project database and return its rows
	as objects, one property per column.

	Goes through projectDataBase::newQuery(), which applies
	isReadOnlySelect() itself -- the same rule, and the same rejection
	message, that the "Requête SQL personnalisée" box in the element-query
	dialog shows a user. Nothing here can write: a statement that is not a
	single SELECT or WITH...SELECT is refused before it reaches SQLite.

	No updateDB() first, deliberately. A script that has just edited
	something is the expected caller, so querying a stale cache was the
	obvious hazard -- but projectDataBase maintains itself incrementally
	through addElement()/elementInfoChanged()/addConductor() and the rest,
	which the undo commands behind every edit here already call. Tested
	both ways on the cases most likely to be stale: an element added and
	labelled, and a conductor property changed, each queried immediately
	afterwards through both the table and the view. The counts are the
	same with the rebuild and without it. Since updateDB() is a full
	repopulation of every table, calling it per query would have been a
	real cost for no observable benefit -- so it is not called, and this
	note exists so it is not added back on the assumption that it must be
	needed.

	@return the rows; empty on refusal or SQL error, with queryError()
	saying which. An empty result and a failure are not the same thing.
	A result that ran past projectDataBase::MaxResultRows is cut there and
	queryError() says so, so a truncated list is never mistaken for a
	complete one.
*/
QVariantList QetScriptApi::query(const QString &sql)
{
	m_query_error.clear();
	QVariantList rows;
	if (!m_project || !m_project->dataBase()) {
		m_query_error = QStringLiteral("no project database");
		return rows;
	}

	QString rejection;
	QSqlQuery q = m_project->dataBase()->newQuery(sql, &rejection);
	if (!rejection.isEmpty()) {
		m_query_error = rejection;
		log(QStringLiteral("qet.query: %1").arg(rejection));
		return rows;
	}
	if (q.lastError().isValid()) {
		m_query_error = q.lastError().text();
		log(QStringLiteral("qet.query: %1").arg(m_query_error));
		return rows;
	}

	const QSqlRecord record = q.record();
	while (q.next())
	{
		//SQLite produces rows lazily, so a query that never stops
		//producing them makes this loop never stop either -- "WITH
		//RECURSIVE c(n) AS (SELECT 1 UNION ALL SELECT n+1 FROM c) SELECT n
		//FROM c" is one line and runs until memory is gone. The script
		//engine's own 30 s interrupt does not reach here: that aborts
		//JavaScript execution, and this is C++ inside a single call.
		//@see projectDataBase::MaxResultRows.
		if (rows.size() >= projectDataBase::MaxResultRows) {
			m_query_error = QStringLiteral(
						"result truncated at %1 rows; add a LIMIT or a "
						"WHERE clause")
					.arg(projectDataBase::MaxResultRows);
			log(QStringLiteral("qet.query: %1").arg(m_query_error));
			break;
		}

		QVariantMap row;
		for (int i = 0 ; i < record.count() ; ++i) {
			row.insert(record.fieldName(i), q.value(i));
		}
		rows << row;
	}
	return rows;
}

QString QetScriptApi::queryError() const
{
	return m_query_error;
}

/**
	@brief QetScriptApi::exportQuery
	Write the rows of the read-only @p sql query to @p output as CSV --
	the same bytes every CSV export of this program writes: UTF-8 BOM,
	';' between the fields, every field quoted, one line of column names
	first in the order the query names them. The SQL is the same
	qet.query() takes, through the same read-only check: a statement
	which is not a single SELECT or WITH ... SELECT is refused before it
	reaches SQLite, and no file is written then.

	Nothing of the project is written back here either (see query() for
	why updateDB() is not called): the rows are read as the database
	has them, straight from the open project.

	A result past projectDataBase::MaxResultRows writes no file at all:
	a cut list under a name which looks complete is worse than no file,
	and queryError() says what happened. An empty result is a file of
	its own -- the line of column names and no rows -- because an empty
	list and a failure are not the same thing.
	@param sql a single read-only SELECT or WITH ... SELECT
	@param output path of the file to write
	@return true when the file was written
*/
bool QetScriptApi::exportQuery(const QString &sql, const QString &output)
{
	m_query_error.clear();
	if (!m_project || !m_project->dataBase()) {
		m_query_error = QStringLiteral("no project database");
		log(QStringLiteral("qet.exportQuery: %1").arg(m_query_error));
		return false;
	}

	QString rejection;
	QSqlQuery q = m_project->dataBase()->newQuery(sql, &rejection);
	if (!rejection.isEmpty()) {
		m_query_error = rejection;
		log(QStringLiteral("qet.exportQuery: %1").arg(rejection));
		return false;
	}
	if (q.lastError().isValid()) {
		m_query_error = q.lastError().text();
		log(QStringLiteral("qet.exportQuery: %1").arg(m_query_error));
		return false;
	}

	const QSqlRecord record = q.record();
	QStringList header;
	for (int i = 0 ; i < record.count() ; ++i) {
		header << record.fieldName(i);
	}
	QByteArray csv("\xEF\xBB\xBF");
	csv += BomExport::csvRecord(header);

		//In a workbook, a column is numbers when the query gave only
		//numbers for it (COUNT(*), SUM()); every other cell is text
	QList<bool> numbers(record.count(), true), any(record.count(), false);
	int rows = 0;
	while (q.next())
	{
		//The same ceiling qet.query() has, and a stricter answer to
		//it: that one returns the rows it got and says it cut them,
		//this one writes no file, so nothing on disk looks complete
		//when it is not
		//@see projectDataBase::MaxResultRows.
		if (++rows > projectDataBase::MaxResultRows) {
			m_query_error = QStringLiteral(
						"result truncated at %1 rows; add a LIMIT or a "
						"WHERE clause")
					.arg(projectDataBase::MaxResultRows);
			log(QStringLiteral("qet.exportQuery: %1").arg(m_query_error));
			return false;
		}
		QStringList values;
		for (int i = 0 ; i < record.count() ; ++i) {
			values << (q.isNull(i) ? QString() : q.value(i).toString());
			if (!q.isNull(i)) {
				any[i] = true;
				numbers[i] = numbers.at(i) && BomExport::isNumber(q.value(i));
			}
		}
		csv += BomExport::csvRecord(values);
	}
	QSet<int> number_columns;
	for (int i = 0 ; i < record.count() ; ++i) {
		if (numbers.at(i) && any.at(i)) number_columns.insert(i);
	}

	QString error;
	if (!BomExport::writeCsv(output, csv, &error, number_columns)) {
		m_query_error = error;
		log(QStringLiteral("qet.exportQuery: %1").arg(error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::deleteConductor
	Delete the single conductor attached to a terminal (same addressing as
	setConductorProperty()). Unlike a property change this removes only that
	conductor: DeleteQGraphicsItemCommand itself rebuilds the remaining
	conductors of the potential so it stays connected, exactly as when a user
	selects one conductor and presses Delete.
*/
bool QetScriptApi::deleteConductor(int folioIndex, const QString &elementUuid, int terminalIndex)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("deleteConductor");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex, caller);
	if (!conductor) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_conductors_to_move << conductor;
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

/**
	@brief QetScriptApi::removeFolio
	Remove a folio through RemoveDiagramCommand, the command the GUI's
	"delete folio" pushes (minus its confirmation box, which nobody could
	answer headlessly). Undoable. Later folio indexes shift down by one.
*/
bool QetScriptApi::removeFolio(int folioIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removeFolio: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	m_project->undoStack()->push(new RemoveDiagramCommand(m_project, diagrams.at(folioIndex)));
	return m_project->folios().count() == diagrams.count() - 1;
}

namespace {
QString *titleBlockField(TitleBlockProperties &p, const QString &name)
{
	if (name == QLatin1String("title"))     return &p.title;
	if (name == QLatin1String("author"))    return &p.author;
	if (name == QLatin1String("filename"))  return &p.filename;
	if (name == QLatin1String("plant"))     return &p.plant;
	if (name == QLatin1String("locmach"))   return &p.locmach;
	if (name == QLatin1String("indexrev"))  return &p.indexrev;
	// Not "version": TitleBlockProperties::version is the file-format stamp
	// QElectroTech writes on every save, so a value set here reports success
	// and is overwritten -- measured: set "V9-USER", read back "0.200.1-dev".
	if (name == QLatin1String("folio"))     return &p.folio;
	// Not "template" either: template_name resolves against the project's
	// embedded collection, not free text, so it goes through
	// setFolioProperty()'s own branch (embedTitleBlockTemplate() first)
	// rather than this direct field lookup.
	return nullptr;
}
const QStringList &titleBlockFieldNames()
{
	static const QStringList n{QStringLiteral("title"), QStringLiteral("author"),
		QStringLiteral("filename"), QStringLiteral("plant"), QStringLiteral("locmach"),
		QStringLiteral("indexrev"), QStringLiteral("folio"), QStringLiteral("template")};
	return n;
}
} // namespace

QString QetScriptApi::folioProperty(int folioIndex, const QString &property) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	Diagram *diagram = diagrams.at(folioIndex);
	if (property == QLatin1String("template"))
		return diagram->border_and_titleblock.titleBlockTemplateName();
	TitleBlockProperties p = diagram->border_and_titleblock.exportTitleBlock();
	// The date is not a plain string field (value + mode); exportDate()
	// speaks the same vocabulary setFolioProperty() accepts, so a set
	// reads back unchanged.
	if (property == QLatin1String("date"))
		return p.exportDate();
	QString *field = titleBlockField(p, property);
	return field ? *field : QString();
}

/**
	@brief QetScriptApi::setFolioProperty
	Set one field of a folio's title block (title, author, filename,
	plant, locmach, indexrev, folio) via ChangeTitleBlockCommand,
	like setFolioTitle() which this generalises; the template goes
	through its own branch below.
	The date carries a mode besides the value (a fixed date vs. the
	current date), so a plain string cannot express it honestly on its
	own -- it takes the vocabulary exportDate() writes instead:
	"yyyyMMdd", "today", "now" or "null". A set reads back unchanged
	through folioProperty().
*/
bool QetScriptApi::setFolioProperty(int folioIndex, const QString &property, const QString &value)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setFolioProperty: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = diagrams.at(folioIndex);

	// Not a TitleBlockProperties field like the others below: the template
	// is named by whatever the project's embedded collection calls it, not
	// by a value stored on this folio's own properties, so it has to be
	// embedded (or already present) before Diagram::setTitleBlockTemplate()
	// -- the same public slot BorderTitleBlock's own needTitleBlockTemplate
	// signal calls -- can find it.
	if (property == QLatin1String("template")) {
		// BorderTitleBlock::titleBlockTemplateName() normalises a template
		// literally named "default" back to "" -- indistinguishable, once
		// set, from no override at all (a template named "default" ships
		// in the common collection and is genuinely what "no override"
		// renders with). Compare against that same normalised form, or a
		// script setting "default" would see this report failure although
		// the application applied it correctly -- measured: it did.
		const QString normalised = (value == QLatin1String("default")) ? QString() : value;
		if (diagram->border_and_titleblock.titleBlockTemplateName() == normalised) return true;
		if (!embedTitleBlockTemplate(value)) return false;
		diagram->setTitleBlockTemplate(value);
		return diagram->border_and_titleblock.titleBlockTemplateName() == normalised;
	}

	TitleBlockProperties old_p = diagram->border_and_titleblock.exportTitleBlock();
	TitleBlockProperties new_p = old_p;
	// The date is a QDate plus a mode (fixed value vs. the current date),
	// not a plain string field, so it takes the exportDate() vocabulary --
	// see the doc comment above. Everything else is a QString and goes
	// through titleBlockField() below.
	if (property == QLatin1String("date")) {
		if (value.compare(QLatin1String("now"), Qt::CaseInsensitive) == 0) {
			new_p.useDate = TitleBlockProperties::CurrentDate;
			new_p.date = QDate::currentDate();
		} else if (value.isEmpty() || value == QLatin1String("null")) {
			new_p.useDate = TitleBlockProperties::UseDateValue;
			new_p.date = QDate();
		} else {
			const bool today = value.compare(QLatin1String("today"), Qt::CaseInsensitive) == 0;
			QDate d = today ? QDate::currentDate()
					: QDate::fromString(value, QStringLiteral("yyyyMMdd"));
			if (!d.isValid())
				d = QDate::fromString(value, Qt::ISODate);
			if (!d.isValid()) {
				log(QStringLiteral("qet.setFolioProperty: bad date '%1'; expected "
						  "yyyyMMdd, ISO (yyyy-MM-dd), 'today', 'now' or 'null'")
					.arg(value));
				return false;
			}
			new_p.useDate = TitleBlockProperties::UseDateValue;
			new_p.date = d;
		}
		if (old_p.useDate == new_p.useDate && old_p.date == new_p.date) return true;
		m_project->undoStack()->push(new ChangeTitleBlockCommand(diagram, old_p, new_p));
		return true;
	}
	QString *field = titleBlockField(new_p, property);
	if (!field) {
		log(QStringLiteral("qet.setFolioProperty: unknown property '%1'; expected one of %2")
			.arg(property, titleBlockFieldNames().join(QStringLiteral(", "))));
		return false;
	}
	if (*field == value) return true;
	*field = value;
	m_project->undoStack()->push(new ChangeTitleBlockCommand(diagram, old_p, new_p));
	return true;
}

/**
	@brief QetScriptApi::folioCustomProperties
	@return the custom fields of a folio's title block (Folio properties >
	Custom), name to value
*/
QVariantMap QetScriptApi::folioCustomProperties(int folioIndex) const
{
	QVariantMap map;
	if (!m_project) return map;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return map;
	const DiagramContext context =
			diagrams.at(folioIndex)->border_and_titleblock.exportTitleBlock().context;
	for (const QString &key : context.keys())
		map.insert(key, context.value(key).toString());
	return map;
}

/**
	@brief QetScriptApi::setFolioCustomProperties
	Set custom fields of a folio's title block, which a template shows as
	%{name}, in one undo step (ChangeTitleBlockCommand). Fields not named
	keep their value; null removes one.
	@param values : name to value. A name is made of lowercase letters,
	digits, "-" and "_", and is not one the title block fills itself
	(title, author, folio...).
	@return false, nothing changed, if any name is refused
*/
bool QetScriptApi::setFolioCustomProperties(int folioIndex, const QVariantMap &values)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setFolioCustomProperties: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = diagrams.at(folioIndex);

	const TitleBlockProperties old_p = diagram->border_and_titleblock.exportTitleBlock();
	TitleBlockProperties new_p = old_p;
	for (auto it = values.cbegin() ; it != values.cend() ; ++it) {
		if (it.value().isNull()) {
			new_p.context.remove(it.key());
			continue;
		}
		if (TitleBlockPropertiesWidget::standardVariables().contains(it.key())) {
			log(QStringLiteral("qet.setFolioCustomProperties: '%1' is a field of every title "
							   "block, not a custom one").arg(it.key()));
			return false;
		}
		const bool show = !old_p.context.contains(it.key())
				|| old_p.context.keyMustShow(it.key());
		if (!it.value().canConvert<QString>()) {
			log(QStringLiteral("qet.setFolioCustomProperties: the value of '%1' is not a text "
							   "or a number").arg(it.key()));
			return false;
		}
		if (!new_p.context.addValue(it.key(), it.value().toString(), show)) {
			log(QStringLiteral("qet.setFolioCustomProperties: '%1' is not a valid name: use "
							   "lowercase letters, digits, - and _").arg(it.key()));
			return false;
		}
	}
	if (new_p.context == old_p.context) return true;
	m_project->undoStack()->push(new ChangeTitleBlockCommand(diagram, old_p, new_p));
	return true;
}

/**
	@brief QetScriptApi::renamePlant
	Rename a plant in the whole project, in one undo step, as Project >
	Plants and locations > Rename plant does.
	@param merge : the new name may already be a plant, the two becoming
	one; false refuses that, as the screen asks before it merges
	@param counters : when both plants have wire counters, which to keep:
	"higher" (the higher number of each), "new" or "old"
	@return false, with the reason logged, when nothing was renamed
*/
bool QetScriptApi::renamePlant(const QString &plant, const QString &newName,
							   bool merge, const QString &counters)
{
	PlaceRename::Request request;
	request.plant = plant;
	request.new_name = newName;
	PlaceRename::CounterPolicy policy = PlaceRename::CounterPolicy::MergeHigher;
	if (counters == QLatin1String("new")) {
		policy = PlaceRename::CounterPolicy::KeepNew;
	} else if (counters == QLatin1String("old")) {
		policy = PlaceRename::CounterPolicy::KeepOld;
	} else if (counters != QLatin1String("higher")) {
		log(QStringLiteral("qet.renamePlant: counters must be \"higher\", \"new\" or \"old\", not '%1'")
			.arg(counters));
		return false;
	}
	return rename(QStringLiteral("renamePlant"), request, merge, policy);
}

/**
	@brief QetScriptApi::renameLocation
	Rename the location @p location of @p plant in the whole project, in one
	undo step. @p merge is as for renamePlant().
*/
bool QetScriptApi::renameLocation(const QString &plant, const QString &location,
								  const QString &newName, bool merge)
{
	PlaceRename::Request request;
	request.plant = plant;
	request.location = location;
	request.new_name = newName;
	request.rename_location = true;
	return rename(QStringLiteral("renameLocation"), request, merge,
				  PlaceRename::CounterPolicy::MergeHigher);
}

/**
	@brief QetScriptApi::rename
	What renamePlant() and renameLocation() share. Every folio is built
	first: a structure box exists only on a built folio.
*/
bool QetScriptApi::rename(const QString &name, const PlaceRename::Request &request,
						  bool merge, PlaceRename::CounterPolicy policy)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(name));
		return false;
	}
	QString why;
	if (!PlaceRename::isValid(request, &why)) {
		log(QStringLiteral("qet.%1: %2").arg(name, why));
		return false;
	}
	m_project->diagrams();
	if (!merge && PlaceRename::targetExists(m_project, request)) {
		log(QStringLiteral("qet.%1: '%2' already exists; pass merge true to make the two one")
			.arg(name, request.new_name));
		return false;
	}
	QUndoCommand *command = PlaceRename::command(m_project, request, policy);
	if (!command) {
		log(QStringLiteral("qet.%1: the project stores no such name").arg(name));
		return false;
	}
	m_project->undoStack()->push(command);
	return true;
}

QStringList QetScriptApi::terminalStrips() const
{
	QStringList list;
	if (!m_project) return list;
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	for (int i = 0 ; i < strips.count() ; ++i)
	{
		TerminalStrip *t = strips.at(i);
		list << QStringLiteral("%1: installation='%2' location='%3' name='%4' (%5 terminal(s))")
				.arg(i).arg(t->installation(), t->location(), t->name())
				.arg(t->realTerminals().count());
	}
	return list;
}

/**
	@brief QetScriptApi::addTerminalStrip
	Create an empty terminal strip through AddTerminalStripCommand, as the
	editor's creation dialog does after it is accepted.
	@return its index in terminalStrips(), or -1
*/
int QetScriptApi::addTerminalStrip(const QString &installation, const QString &location,
								   const QString &name)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addTerminalStrip: project is read-only"));
		return -1;
	}
	auto *strip = new TerminalStrip(installation, location, name, m_project);
	m_project->undoStack()->push(new AddTerminalStripCommand(strip, m_project));
	return m_project->terminalStrip().indexOf(strip);
}

bool QetScriptApi::removeTerminalStrip(int stripIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removeTerminalStrip: project is read-only"));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.removeTerminalStrip: no strip at index %1").arg(stripIndex));
		return false;
	}
	m_project->undoStack()->push(new RemoveTerminalStripCommand(strips.at(stripIndex), m_project));
	return m_project->terminalStrip().count() == strips.count() - 1;
}

bool QetScriptApi::addTerminalToStrip(int stripIndex, int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("addTerminalToStrip");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	auto *terminal_element = qobject_cast<TerminalElement *>(element);
	if (!terminal_element) {
		log(QStringLiteral("qet.%1: %2 is not a terminal-type element").arg(caller, elementUuid));
		return false;
	}
	QSharedPointer<RealTerminal> real = terminal_element->realTerminal();
	if (!real) return false;
	if (real->parentStrip()) {
		log(QStringLiteral("qet.%1: %2 already belongs to a strip").arg(caller, elementUuid));
		return false;
	}
	m_project->undoStack()->push(new AddTerminalToStripCommand(real, strips.at(stripIndex)));
	return real->parentStrip() == strips.at(stripIndex);
}

/**
	@brief QetScriptApi::stripRealTerminals
	The strip's real terminals -- the wire-ends added by addTerminalToStrip()
	-- one line per index: the owning element's uuid, the terminal's own
	name, and which physical position (clamp) it currently sits on, by that
	position's own index (so several real terminals reporting the same
	physical index are already grouped together).
*/
QStringList QetScriptApi::stripRealTerminals(int stripIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) return list;
	TerminalStrip *strip = strips.at(stripIndex);

	const QVector<QSharedPointer<PhysicalTerminal>> physical = strip->physicalTerminal();
	const QVector<QSharedPointer<RealTerminal>> real = strip->realTerminals();
	for (int i = 0 ; i < real.count() ; ++i)
	{
		QSharedPointer<RealTerminal> rt = real.at(i);
		QSharedPointer<PhysicalTerminal> pt = rt->physicalTerminal();
		const int physical_index = pt ? physical.indexOf(pt) : -1;
		list << QStringLiteral("%1: %2 terminal '%3', physical position %4 (%5 terminal(s) there)")
				.arg(i)
				.arg(rt->element() ? rt->element()->uuid().toString() : QStringLiteral("?"))
				.arg(rt->label())
				.arg(physical_index)
				.arg(pt ? pt->realTerminalCount() : 0);
	}
	return list;
}

namespace {
/**
	Resolve a list of indices into stripRealTerminals() to the RealTerminal
	objects the group and bridge operations need, or an empty (and
	therefore refusable) list if any index is out of range or the list has
	fewer than @a minimum terminals: two to group or bridge, one to
	ungroup or unbridge.
*/
QVector<QSharedPointer<RealTerminal>> resolveRealTerminals(
		TerminalStrip *strip, const QVariantList &indices, const QString &caller,
		QetScriptApi *api, int minimum = 2)
{
	QVector<QSharedPointer<RealTerminal>> out;
	const QVector<QSharedPointer<RealTerminal>> all = strip->realTerminals();
	if (indices.count() < minimum) {
		api->log(minimum == 1
				 ? QStringLiteral("qet.%1: at least one real terminal is required").arg(caller)
				 : QStringLiteral("qet.%1: at least two real terminals are required").arg(caller));
		return {};
	}
	for (const QVariant &v : indices) {
		bool ok = false;
		const int i = v.toInt(&ok);
		if (!ok || i < 0 || i >= all.count()) {
			api->log(QStringLiteral("qet.%1: %2 is not a valid real terminal index (strip has %3)")
				.arg(caller, v.toString()).arg(all.count()));
			return {};
		}
		out << all.at(i);
	}
	return out;
}
} // namespace

/**
	@brief QetScriptApi::groupTerminals
	Merge several real terminals onto one physical position, through
	GroupTerminalsCommand exactly as the terminal strip editor's "group"
	button does -- including which position receives the others: the one
	among those named that already carries the most real terminals, the
	same heuristic the editor applies, not necessarily the first one given.
*/
bool QetScriptApi::groupTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("groupTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return false;
	}
	TerminalStrip *strip = strips.at(stripIndex);
	const QVector<QSharedPointer<RealTerminal>> chosen = resolveRealTerminals(strip, realTerminalIndices, caller, this);
	if (chosen.isEmpty()) return false;

	QSharedPointer<PhysicalTerminal> receiver = chosen.first()->physicalTerminal();
	int best_count = 0;
	for (const QSharedPointer<RealTerminal> &rt : chosen) {
		QSharedPointer<PhysicalTerminal> pt = rt->physicalTerminal();
		const int count = pt ? pt->realTerminalCount() : 0;
		if (count > 1 && count > best_count) {
			best_count = count;
			receiver = pt;
		}
	}
	if (!receiver) {
		log(QStringLiteral("qet.%1: no physical position to receive the group").arg(caller));
		return false;
	}

	QVector<QSharedPointer<RealTerminal>> to_group = chosen;
	for (const QSharedPointer<RealTerminal> &rt : receiver->realTerminals()) {
		to_group.removeOne(rt);
	}
	if (to_group.isEmpty()) {
		log(QStringLiteral("qet.%1: every named terminal is already on the receiving position").arg(caller));
		return true;
	}
	const int before = strip->physicalTerminalCount();
	m_project->undoStack()->push(new GroupTerminalsCommand(strip, receiver, to_group));
	return strip->physicalTerminalCount() < before;
}

QVariantList QetScriptApi::stripBridges(int stripIndex) const
{
	QVariantList result;
	if (!m_project || stripIndex < 0 || stripIndex >= m_project->terminalStrip().size()) return result;
	auto *strip = m_project->terminalStrip().at(stripIndex);
	QSet<QUuid> seen;
	for (const auto &terminal : strip->realTerminals()) {
		for (const auto &bar : strip->bridgesOf(terminal)) {
			if (seen.contains(bar->uuid())) continue;
			seen.insert(bar->uuid());
			QStringList members;
			for (const auto &member : bar->realTerminals())
				members << member->elementUuid().toString();
			result << QVariantMap{{QStringLiteral("uuid"), bar->uuid().toString()},
				{QStringLiteral("color"), bar->color().name()}, {QStringLiteral("track"), bar->track()},
				{QStringLiteral("automatic"), bar->automatic()}, {QStringLiteral("elements"), members}};
		}
	}
	return result;
}

QString QetScriptApi::addStripPlanBridge(int stripIndex, const QVariantList &indices,
		const QString &color, int track)
{
	if (!m_project || m_project->isReadOnly() || stripIndex < 0
			|| stripIndex >= m_project->terminalStrip().size() || !QColor(color).isValid()) return {};
	auto *strip = m_project->terminalStrip().at(stripIndex);
	for (const QVariant &value : indices) {
		bool ok = false;
		const double index = value.toDouble(&ok);
		if (!ok || value.userType() == QMetaType::Bool || !std::isfinite(index)
				|| std::floor(index) != index) return {};
	}
	const auto members = resolveRealTerminals(strip, indices, QStringLiteral("addStripPlanBridge"), this);
	if (members.size() < 2 || !strip->availableBridgeTracks(members).contains(track)) return {};
	auto *command = new CreateStripBridgeCommand(strip, members, track, QColor(color));
	m_project->undoStack()->push(command);
	return command->bridgeUuid().toString();
}

/**
	@brief QetScriptApi::bridgeTerminals
	Wire several real terminals together electrically, through
	BridgeTerminalsCommand as the editor's "bridge" button does. Refused,
	via TerminalStrip::isBridgeable(), when they are not all at the same
	level -- the editor's own check, not a rule reimplemented here.
*/
bool QetScriptApi::bridgeTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("bridgeTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return false;
	}
	TerminalStrip *strip = strips.at(stripIndex);
	const QVector<QSharedPointer<RealTerminal>> chosen = resolveRealTerminals(strip, realTerminalIndices, caller, this);
	if (chosen.isEmpty()) return false;

	if (!strip->isBridgeable(chosen)) {
		log(QStringLiteral("qet.%1: these terminals cannot be bridged -- they are not all at the same level")
			.arg(caller));
		return false;
	}
	m_project->undoStack()->push(new BridgeTerminalsCommand(strip, chosen));
	return true;
}

/**
	@brief QetScriptApi::sortTerminalStrip
	Reorder a strip's physical positions into the order the plan is
	drawn in -- folio by folio, then left to right -- the same
	SortTerminalStripCommand the editor's own "sort" button pushes.
*/
bool QetScriptApi::sortTerminalStrip(int stripIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.sortTerminalStrip: project is read-only"));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.sortTerminalStrip: no strip at index %1").arg(stripIndex));
		return false;
	}
	m_project->undoStack()->push(new SortTerminalStripCommand(strips.at(stripIndex)));
	return true;
}

namespace {
/**
	The strip at @a stripIndex, or nullptr, said in the log, when there is
	none.
*/
TerminalStrip *scriptStrip(QETProject *project, int stripIndex, const QString &caller,
						   QetScriptApi *api)
{
	const QVector<TerminalStrip *> strips = project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		api->log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return nullptr;
	}
	return strips.at(stripIndex);
}

/**
	The real terminal at @a index in stripRealTerminals() order, or a null
	pointer, said in the log, when there is none.
*/
QSharedPointer<RealTerminal> scriptRealTerminal(TerminalStrip *strip, int index,
												const QString &caller, QetScriptApi *api)
{
	const QVector<QSharedPointer<RealTerminal>> all = strip->realTerminals();
	if (index < 0 || index >= all.count()) {
		api->log(QStringLiteral("qet.%1: %2 is not a valid real terminal index (strip has %3)")
			.arg(caller).arg(index).arg(all.count()));
		return {};
	}
	return all.at(index);
}
} // namespace

/**
	@brief QetScriptApi::terminalStripProperty
	One of the properties the terminal strip editor shows for a strip:
	installation, location, name, comment or description. An empty string,
	said in the log, for any other property or a strip that does not exist.
*/
QString QetScriptApi::terminalStripProperty(int stripIndex, const QString &property) const
{
	if (!m_project) return QString();
	const QString caller = QStringLiteral("terminalStripProperty");
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller,
									   const_cast<QetScriptApi *>(this));
	if (!strip) return QString();

	if (property == QLatin1String("installation")) return strip->installation();
	if (property == QLatin1String("location"))     return strip->location();
	if (property == QLatin1String("name"))         return strip->name();
	if (property == QLatin1String("comment"))      return strip->comment();
	if (property == QLatin1String("description"))  return strip->description();
	const_cast<QetScriptApi *>(this)->log(
		QStringLiteral("qet.%1: unknown property '%2' (installation, location, name, "
					   "comment, description)").arg(caller, property));
	return QString();
}

/**
	@brief QetScriptApi::setTerminalStripProperty
	Rename a strip, or change its installation, location, comment or
	description, through ChangeTerminalStripData -- the undo step the
	terminal strip editor's Apply button pushes. Setting the value a strip
	already has is a success that pushes nothing.
*/
bool QetScriptApi::setTerminalStripProperty(int stripIndex, const QString &property,
											const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setTerminalStripProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;

		//Start from the current data: keep the uuid of the strip
	TerminalStripData data = strip->data();
	QString *field = nullptr;
	if (property == QLatin1String("installation"))     field = &data.m_installation;
	else if (property == QLatin1String("location"))    field = &data.m_location;
	else if (property == QLatin1String("name"))        field = &data.m_name;
	else if (property == QLatin1String("comment"))     field = &data.m_comment;
	else if (property == QLatin1String("description")) field = &data.m_description;
	if (!field) {
		log(QStringLiteral("qet.%1: unknown property '%2' (installation, location, name, "
						   "comment, description)").arg(caller, property));
		return false;
	}
	if (*field == value) return true;
	*field = value;
	m_project->undoStack()->push(new ChangeTerminalStripData(strip, data));
	return true;
}

/**
	@brief QetScriptApi::removeTerminalFromStrip
	Take a terminal out of its strip, so that it is a free terminal again,
	through RemoveTerminalFromStripCommand as the editor's move to
	"Independent terminals" does. Like the editor, it removes the whole physical
	position the terminal sits on: the terminals grouped with it leave the
	strip too. Ungroup it first (ungroupTerminals()) to take out only one.
	Refused for a spare terminal, which exists only in its strip, and for a
	terminal on a bridge: taking it out would drop it from the bridge, and
	undo would not put it back. Unbridge it first (unbridgeTerminals()).
	Undo puts the position back at the end of the strip, as it does in the
	editor; sortTerminalStrip() puts it back in drawing order.
*/
bool QetScriptApi::removeTerminalFromStrip(int stripIndex, int realTerminalIndex)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("removeTerminalFromStrip");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	QSharedPointer<RealTerminal> real = scriptRealTerminal(strip, realTerminalIndex, caller, this);
	if (!real) return false;
	if (real->isSpare()) {
		log(QStringLiteral("qet.%1: terminal %2 is a spare terminal, it has no folio to go back to")
			.arg(caller).arg(realTerminalIndex));
		return false;
	}
	QSharedPointer<PhysicalTerminal> physical = real->physicalTerminal();
	if (!physical) return false;
	for (const QSharedPointer<RealTerminal> &rt : physical->realTerminals()) {
		if (rt->isSpare()) {
			log(QStringLiteral("qet.%1: terminal %2 is grouped with a spare terminal; ungroup it first")
				.arg(caller).arg(realTerminalIndex));
			return false;
		}
		if (strip->isBridged(rt)) {
			log(QStringLiteral("qet.%1: terminal %2, or one grouped with it, is on a bridge; "
							   "unbridge it first").arg(caller).arg(realTerminalIndex));
			return false;
		}
	}
	m_project->undoStack()->push(new RemoveTerminalFromStripCommand(physical, strip));
	return real->parentStrip() == nullptr;
}

/**
	@brief QetScriptApi::stripTerminals
	The strip's real terminals, in the same order and with the same indices
	as stripRealTerminals(), one object each:
	- index, element (its uuid, empty for a spare terminal), spare, label
	- position: the index of the physical position (clamp) it sits on,
	  terminalsAtPosition: how many real terminals share that position,
	  level: its level within that position
	- type and function, as the symbol editor writes them ("generic",
	  "fuse", ... and "generic", "phase", "neutral")
	- bridge: the uuid of the bridge it is on, empty when none, and
	  automaticBridge: true when that bridge comes from the drawing, which
	  the strip cannot unbridge
*/
QVariantList QetScriptApi::stripTerminals(int stripIndex) const
{
	QVariantList list;
	if (!m_project) return list;
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) return list;
	TerminalStrip *strip = strips.at(stripIndex);

	const QVector<QSharedPointer<PhysicalTerminal>> physical = strip->physicalTerminal();
	const QVector<QSharedPointer<RealTerminal>> real = strip->realTerminals();
	for (int i = 0 ; i < real.count() ; ++i)
	{
		const QSharedPointer<RealTerminal> rt = real.at(i);
		const QSharedPointer<PhysicalTerminal> pt = rt->physicalTerminal();
		const QSharedPointer<TerminalStripBridge> bridge = strip->isBridged(rt);
		const ElementData data = rt->terminalData();

		QVariantMap map;
		map.insert(QStringLiteral("index"), i);
		map.insert(QStringLiteral("element"), rt->element() ? rt->element()->uuid().toString()
														   : QString());
		map.insert(QStringLiteral("spare"), rt->isSpare());
		map.insert(QStringLiteral("label"), rt->label());
		map.insert(QStringLiteral("position"), pt ? physical.indexOf(pt) : -1);
		map.insert(QStringLiteral("terminalsAtPosition"), pt ? pt->realTerminalCount() : 0);
		map.insert(QStringLiteral("level"), rt->level());
		map.insert(QStringLiteral("type"), ElementData::terminalTypeToString(data.terminalType()));
		map.insert(QStringLiteral("function"),
				   ElementData::terminalFunctionToString(data.terminalFunction()));
		map.insert(QStringLiteral("bridge"), bridge ? bridge->uuid().toString() : QString());
		map.insert(QStringLiteral("automaticBridge"), bridge ? bridge->automatic() : false);
		list << map;
	}
	return list;
}

/**
	@brief QetScriptApi::setStripTerminalProperty
	Set the type ("generic", "fuse", "sectional", "diode", "ground",
	"antiparallel_diodes", "resistor", "varistor", "test_socket",
	"diode_reversed") or the function ("generic", "phase", "neutral") of one
	terminal of a strip, the two columns the terminal strip editor edits,
	through the same undo step: ChangeElementDataCommand for a drawn
	terminal, ChangeSpareTerminalDataCommand for a spare one.
*/
bool QetScriptApi::setStripTerminalProperty(int stripIndex, int realTerminalIndex,
											const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setStripTerminalProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	QSharedPointer<RealTerminal> real = scriptRealTerminal(strip, realTerminalIndex, caller, this);
	if (!real) return false;

	const ElementData old_data = real->terminalData();
	ElementData new_data = old_data;
		//The parsers fall back to "generic" on a word they do not know:
		//a value is only taken when it reads back the same
	if (property == QLatin1String("type")) {
		const ElementData::TerminalType type = ElementData::terminalTypeFromString(value);
		if (ElementData::terminalTypeToString(type) != value) {
			log(QStringLiteral("qet.%1: unknown terminal type '%2'").arg(caller, value));
			return false;
		}
		new_data.setTerminalType(type);
	} else if (property == QLatin1String("function")) {
		const ElementData::TerminalFunction function = ElementData::terminalFunctionFromString(value);
		if (ElementData::terminalFunctionToString(function) != value) {
			log(QStringLiteral("qet.%1: unknown terminal function '%2'").arg(caller, value));
			return false;
		}
		new_data.setTerminalFunction(function);
	} else {
		log(QStringLiteral("qet.%1: unknown property '%2' (type, function)").arg(caller, property));
		return false;
	}

	if (new_data == old_data) return true;
	if (Element *element = real->element()) {
		m_project->undoStack()->push(new ChangeElementDataCommand(element, new_data));
	} else if (real->isSpare()) {
		m_project->undoStack()->push(new ChangeSpareTerminalDataCommand(real, new_data));
	} else {
		log(QStringLiteral("qet.%1: terminal %2 has no symbol and is no spare terminal")
			.arg(caller).arg(realTerminalIndex));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::ungroupTerminals
	Give each named real terminal a physical position of its own again,
	through UnGroupTerminalsCommand as the editor's "ungroup" button does.
	Refused when none of them shares its position with another terminal.
*/
bool QetScriptApi::ungroupTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("ungroupTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	const QVector<QSharedPointer<RealTerminal>> chosen =
			resolveRealTerminals(strip, realTerminalIndices, caller, this, 1);
	if (chosen.isEmpty()) return false;

	const bool any_grouped = std::any_of(chosen.cbegin(), chosen.cend(),
		[](const QSharedPointer<RealTerminal> &rt) {
			return rt->physicalTerminal() && rt->physicalTerminal()->realTerminalCount() > 1;
		});
	if (!any_grouped) {
		log(QStringLiteral("qet.%1: none of these terminals is grouped with another").arg(caller));
		return false;
	}
	const int before = strip->physicalTerminalCount();
	m_project->undoStack()->push(new UnGroupTerminalsCommand(strip, chosen));
	return strip->physicalTerminalCount() > before;
}

/**
	@brief QetScriptApi::unbridgeTerminals
	Take terminals off their bridge, through UnBridgeTerminalsCommand as
	the editor's "unbridge" button does. Refused, via
	TerminalStrip::canUnBridge() -- the editor's own check --, unless they
	are all on the same bridge, next to each other, at one or both ends of
	it, and the bridge was made in the strip, not brought by the drawing.
*/
bool QetScriptApi::unbridgeTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("unbridgeTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	const QVector<QSharedPointer<RealTerminal>> chosen =
			resolveRealTerminals(strip, realTerminalIndices, caller, this, 1);
	if (chosen.isEmpty()) return false;

	if (!strip->canUnBridge(chosen)) {
		log(QStringLiteral("qet.%1: these terminals cannot be unbridged -- they must be on one "
						   "bridge made in the strip, next to each other, at an end of it")
			.arg(caller));
		return false;
	}
	m_project->undoStack()->push(new UnBridgeTerminalsCommand(strip, chosen));
	return true;
}

namespace {
class ChangeTerminalLayoutCommand : public QUndoCommand
{
public:
	enum Field { FontSize, TerminalWidths };
	ChangeTerminalLayoutCommand(QETProject *project, Field field, const QList<double> &before,
			const QList<double> &after) :
		QUndoCommand(QObject::tr("Change terminal plan layout")), m_project(project),
		m_field(field), m_before(before), m_after(after) {}
	void redo() override { apply(m_after); }
	void undo() override { apply(m_before); }

private:
	void apply(const QList<double> &values)
	{
		if (!m_project) return;
		auto &handler = m_project->projectPropertiesHandler().terminalStripLayoutHandler();
		auto layout = handler.defaultLayout();
		if (m_field == FontSize) {
			auto font = layout->font();
			font.setPixelSize(int(values.first()));
			layout->setFont(font);
		} else {
			for (int i = 0; i < values.size(); ++i)
				layout->m_terminal_rect[i].setWidth(values.at(i));
		}
		for (auto *diagram : m_project->folios()) {
			for (auto *item : diagram->items()) {
				if (auto *strip = qgraphicsitem_cast<TerminalStripItem *>(item))
					strip->refreshGeometry();
			}
		}
		emit handler.changed();
	}
	QPointer<QETProject> m_project;
	Field m_field;
	QList<double> m_before, m_after;
};
} // namespace

QVariantMap QetScriptApi::terminalStripLayoutProperties() const
{
	if (!m_project) return {};
	const auto layout = m_project->projectPropertiesHandler().terminalStripLayoutHandler().defaultLayout();
	return {{QStringLiteral("font_pixel_size"), layout->font().pixelSize()},
		{QStringLiteral("terminal_width"), layout->m_terminal_rect.first().width()}};
}

bool QetScriptApi::setTerminalStripLayoutProperty(const QString &property, const QString &value)
{
	if (!m_project || m_project->isReadOnly()) return false;
	const auto layout = m_project->projectPropertiesHandler().terminalStripLayoutHandler().defaultLayout();
	bool ok = false;
	const double number = value.toDouble(&ok);
	if (!ok || !std::isfinite(number) || number <= 0 || number > 1000) return false;
	ChangeTerminalLayoutCommand::Field field;
	QList<double> before;
	if (property == QLatin1String("font_pixel_size")) {
		if (std::floor(number) != number || number > 99) return false;
		field = ChangeTerminalLayoutCommand::FontSize;
		before.append(layout->font().pixelSize());
	} else if (property == QLatin1String("terminal_width")) {
		field = ChangeTerminalLayoutCommand::TerminalWidths;
		for (const auto &rect : layout->m_terminal_rect) before.append(rect.width());
	} else return false;
	const QList<double> after(before.size(), number);
	if (before != after)
		m_project->undoStack()->push(new ChangeTerminalLayoutCommand(m_project, field, before, after));
	return true;
}

namespace {
/**
	The drawing style a script names: the names a project saves it with
	("schematic", "realistic_push_in", "realistic_screw"). False for any
	other name.
*/
bool scriptDrawStyle(const QString &name, TerminalStripLayoutPattern::DrawStyle &style)
{
	using DrawStyle = TerminalStripLayoutPattern::DrawStyle;
	for (const DrawStyle candidate : {DrawStyle::Schematic,
									  DrawStyle::RealisticPushIn,
									  DrawStyle::RealisticScrew})
	{
		if (name == TerminalStripLayoutPattern::drawStyleToString(candidate)) {
			style = candidate;
			return true;
		}
	}
	return false;
}
}

/**
	@brief QetScriptApi::addTerminalStripDrawing
	Place the drawing of a terminal strip on a folio, its top left corner
	at @a x, @a y, as "Add a terminal plan" does after its dialog: the
	same TerminalStripItem, pushed as one undo step. @a style is
	"schematic" (the default when empty), "realistic_push_in" or
	"realistic_screw".
*/
bool QetScriptApi::addTerminalStripDrawing(int folioIndex, int stripIndex, double x, double y,
										   const QString &style)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("addTerminalStripDrawing");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	auto draw_style = TerminalStripLayoutPattern::DrawStyle::Schematic;
	if (!style.isEmpty() && !scriptDrawStyle(style, draw_style)) {
		log(QStringLiteral("qet.%1: unknown style '%2'").arg(caller, style));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *item = new TerminalStripItem(strip);
	item->setDrawStyle(draw_style);
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return item->scene() == diagram;
}

QList<TerminalStripItem *> QetScriptApi::sortedTerminalStripDrawings(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(QList<TerminalStripItem *>(content.m_terminal_strip.cbegin(),
													   content.m_terminal_strip.cend()));
}

/**
	@brief QetScriptApi::terminalStripDrawings
	@return one line per terminal plan on the folio, top to bottom then
	left to right: "index: 'name' at (x, y), style", where name is the
	name of the terminal strip the plan draws. The index is the one
	setTerminalStripDrawingStyle() takes.
*/
QStringList QetScriptApi::terminalStripDrawings(int folioIndex) const
{
	QStringList list;
	const QList<TerminalStripItem *> all = sortedTerminalStripDrawings(folioIndex);
	for (int i = 0 ; i < all.count() ; ++i)
	{
		TerminalStripItem *item = all.at(i);
		const QPointer<TerminalStrip> strip = item->terminalStrip();
		const QString name = strip ? strip->name() : QString();
		list << QStringLiteral("%1: '%2' at (%3, %4), %5")
				.arg(i).arg(name).arg(item->pos().x()).arg(item->pos().y())
				.arg(TerminalStripLayoutPattern::drawStyleToString(item->drawStyle()));
	}
	return list;
}

/**
	@brief QetScriptApi::setTerminalStripDrawingStyle
	Change the drawing style of the terminal plan @a drawingIndex
	(see terminalStripDrawings()) of a folio, as the folio's context menu
	"Drawing style" does: one undo step. @a style is "schematic",
	"realistic_push_in" or "realistic_screw". True when the plan has the
	style afterwards, also when it had it already. False for one part of a
	strip broken at placement: the break depends on the style.
*/
bool QetScriptApi::setTerminalStripDrawingStyle(int folioIndex, int drawingIndex,
												const QString &style)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setTerminalStripDrawingStyle");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	auto draw_style = TerminalStripLayoutPattern::DrawStyle::Schematic;
	if (!scriptDrawStyle(style, draw_style)) {
		log(QStringLiteral("qet.%1: unknown style '%2'").arg(caller, style));
		return false;
	}
	const QList<TerminalStripItem *> all = sortedTerminalStripDrawings(folioIndex);
	if (drawingIndex < 0 || drawingIndex >= all.count()) {
		log(QStringLiteral("qet.%1: no terminal plan at index %2 on folio %3")
			.arg(caller).arg(drawingIndex).arg(folioIndex));
		return false;
	}
	TerminalStripItem *item = all.at(drawingIndex);
	if (item->drawStyle() != draw_style && item->isSection()) {
		log(QStringLiteral("qet.%1: the terminal plan at index %2 is one part of a "
						   "strip broken at placement; place it again to change its style")
			.arg(caller).arg(drawingIndex));
		return false;
	}
	if (item->drawStyle() != draw_style && item->diagram())
	{
			//a parent command, as the folio's menu does: a bare property
			//command would merge with the next style change of this plan
		auto *undo = new QUndoCommand();
		new QPropertyUndoCommand(item, "drawStyleIndex", item->drawStyleIndex(),
								 static_cast<int>(draw_style), undo);
		undo->setText(DiagramView::tr("Change the drawing style of %n terminal plan(s)",
									  nullptr, 1));
		item->diagram()->undoStack().push(undo);
	}
	return item->drawStyle() == draw_style;
}

QList<QetGraphicsTableItem *> QetScriptApi::sortedTables(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_tables);
}

QStringList QetScriptApi::tables(int folioIndex) const
{
	QStringList list;
	const QList<QetGraphicsTableItem *> all = sortedTables(folioIndex);
	for (int i = 0 ; i < all.count() ; ++i)
	{
		QetGraphicsTableItem *t = all.at(i);
		list << QStringLiteral("%1: '%2' at (%3, %4), %5 row(s)")
				.arg(i).arg(t->tableName()).arg(t->pos().x()).arg(t->pos().y())
				.arg(t->model() ? t->model()->rowCount() : 0);
	}
	return list;
}

/**
	@brief QetScriptApi::addTable
	Place a BOM/nomenclature or summary (table of contents) table, through
	QetGraphicsTableFactory::create() -- the same factory call the "add
	table" menu action makes, minus the modal AddTableDialog it collects
	its settings from first. That dialog is built here too, off-screen and
	never shown or exec'd: create() reads the table's name and the query
	widget's identifier/query string from it rather than taking them as
	plain arguments, so the dialog exists only to be read from, and its two
	checkboxes -- "adjust to folio" and "add a new folio if the table
	overflows" -- are forced off despite defaulting to checked in the .ui
	file, so one call creates exactly the one table asked for. A script
	that wants either behaviour can resize the result or add a folio itself.

	kind is "nomenclature" (an ElementQueryWidget, over placed elements),
	"summary" (a SummaryQueryWidget, over folios) or "cable_list" (a
	CableQueryWidget, over the cables of the project); query is required
	for the first two, since
	both widgets otherwise build their own from a set of checkboxes that
	default to none checked, and "SELECT with no columns" is not a useful
	table -- query() against element_nomenclature_view or
	project_summary_view is the way to find one that is. For
	"cable_list" the query is comma-joined column keys of CableList, and
	empty means the default columns.

	Undoable: newTable(), which create() calls, puts each table on the
	sheet through an AddGraphicsObjectCommand, in the stock action as much
	as here. Which of the (possibly several) tables
	create() left in the diagram is the new one is found by set difference
	against the folio's table listing taken just before the call, since
	create()'s return type is void and newTable() itself is private.
	@return the table's index in tables(), or -1
*/
int QetScriptApi::addTable(int folioIndex, const QString &kind, const QString &name,
						   const QString &query)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("addTable");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return -1;
	}
	if (query.isEmpty() && kind != QLatin1String("cable_list")) {
		// Both widgets build their query from a set of checkboxes that
		// default to none checked, so "no query" is not "the sensible
		// default" here the way it might look -- it is SELECT with no
		// columns. Measured: a table left to that default reports 0 rows
		// against a folio that plainly has some. A real SELECT is required
		// instead, over query() -- the same project database and the same
		// two views this project already exposes, element_nomenclature_view
		// for a nomenclature table and project_summary_view for a summary.
		// A cable list is not read from that database (its rows come
		// straight from the cables of the project), so for that kind an
		// empty query is allowed and simply means "the default columns".
		log(QStringLiteral("qet.%1: a query is required -- try qet.query() against "
						   "element_nomenclature_view or project_summary_view first "
						   "to find one that returns what is wanted").arg(caller));
		return -1;
	}

	QWidget *content = nullptr;
	if (kind == QLatin1String("nomenclature")) {
		auto *w = new ElementQueryWidget();
		w->setQuery(query);
		content = w;
	} else if (kind == QLatin1String("summary")) {
		auto *w = new SummaryQueryWidget();
		w->setQuery(query);
		content = w;
	} else if (kind == QLatin1String("cable_list")) {
		auto *w = new CableQueryWidget();
		if (!query.isEmpty()) {
			// Comma-joined column keys; keys the list does not know are
			// ignored by setFields(), and an empty list of usable keys
			// leaves the default columns rather than a blank table.
			const QStringList fields = query.split(QLatin1Char(','), Qt::SkipEmptyParts);
			w->setFields(fields);
			if (w->selectedKeys().isEmpty()) {
				w->setFields(CableList::defaultKeys());
			}
		} else {
			// No query for this kind means the default columns, as
			// promised above. The dialog a user opens leaves an empty
			// table when nothing is picked, but a script asking for
			// "a cable list" asks for the columns everybody gets.
			w->setFields(CableList::defaultKeys());
		}
		content = w;
	} else {
		log(QStringLiteral("qet.%1: unknown kind '%2'; expected nomenclature, summary or cable_list").arg(caller, kind));
		return -1;
	}

	AddTableDialog dialog(content);
	dialog.setTableName(name);
	// QetGraphicsTableFactory::newTable() is private -- only create() (its
	// own class) may call it -- and create()'s own two checkboxes both
	// default to checked in the .ui file: "adjust to folio" and "add a new
	// folio if the table overflows". Forced off here rather than left at
	// that default, since a script calling addTable() once should create
	// exactly the one table it asked for, not possibly several across
	// folios it never asked to add.
	dialog.setAdjustTableToFolio(false);
	dialog.setAddNewTableToNewDiagram(false);

	const QList<QetGraphicsTableItem *> before = sortedTables(folioIndex);
	QetGraphicsTableFactory::create(built(diagrams.at(folioIndex)), &dialog);
	const QList<QetGraphicsTableItem *> after = sortedTables(folioIndex);
	for (QetGraphicsTableItem *t : after) {
		if (!before.contains(t)) return after.indexOf(t);
	}
	log(QStringLiteral("qet.%1: the table could not be created").arg(caller));
	return -1;
}

namespace {

class ChangeTableQueryCommand : public QUndoCommand
{
	public:
		ChangeTableQueryCommand(ProjectDBModel *model, const QString &query) :
			QUndoCommand(QObject::tr("Change table query")),
			m_model(model), m_before(model->queryString()), m_after(query) {}
		void redo() override {if (m_model) m_model->setQuery(m_after);}
		void undo() override {if (m_model) m_model->setQuery(m_before);}
	private:
		QPointer<ProjectDBModel> m_model;
		QString m_before, m_after;
};

} // namespace

/**
	@brief QetScriptApi::tableQuery
	Return a database table's saved query, empty for other table models.
*/
QString QetScriptApi::tableQuery(int folioIndex, int tableIndex) const
{
	const auto tables = sortedTables(folioIndex);
	if (tableIndex < 0 || tableIndex >= tables.size()) return {};
	auto *model = qobject_cast<ProjectDBModel *>(tables.at(tableIndex)->model());
	return model ? model->queryString() : QString();
}

/**
	@brief QetScriptApi::setTableQuery
	Replace a database table's source, preserving its geometry and format.
	Only queries accepted by the project's read-only SQL gateway are allowed.
	The change goes through the project undo stack like other script edits.
*/
bool QetScriptApi::setTableQuery(int folioIndex, int tableIndex,
								  const QString &query)
{
	if (!m_project || m_project->isReadOnly()) return false;
	const auto tables = sortedTables(folioIndex);
	if (tableIndex < 0 || tableIndex >= tables.size()) return false;
	auto *model = qobject_cast<ProjectDBModel *>(tables.at(tableIndex)->model());
	if (!model || query.trimmed().isEmpty()) return false;
	QString rejection;
	QSqlQuery check = m_project->dataBase()->newQuery(query, &rejection);
	if (!rejection.isEmpty() || check.lastError().isValid() || !check.isActive()) {
		log(QStringLiteral("qet.setTableQuery: invalid query"));
		return false;
	}
	// Release the read cursor before setQuery refreshes the database.
	check.finish();
	if (model->queryString() == query) return true;
	m_project->undoStack()->push(new ChangeTableQueryCommand(model, query));
	return true;
}

bool QetScriptApi::deleteTable(int folioIndex, int tableIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteTable: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = built(diagrams.at(folioIndex));

	const QList<QetGraphicsTableItem *> all = sortedTables(folioIndex);
	if (tableIndex < 0 || tableIndex >= all.count()) {
		log(QStringLiteral("qet.deleteTable: folio %1 has %2 table(s), no index %3")
			.arg(folioIndex).arg(all.count()).arg(tableIndex));
		return false;
	}
	DiagramContent to_remove;
	to_remove.m_tables << all.at(tableIndex);
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, to_remove));
	return true;
}

/**
	@brief QetScriptApi::setTablePosition
	Move a table on its folio through QPropertyUndoCommand, the same
	mechanism setElementPosition() uses -- QetGraphicsTableFactory::newTable()
	places every new table at a fixed (50, 50), so a script adding more than
	one table must reposition all but the first itself or they stack exactly
	on top of each other.
*/
bool QetScriptApi::setTablePosition(int folioIndex, int tableIndex, double x, double y)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTablePosition: project is read-only"));
		return false;
	}
	const QList<QetGraphicsTableItem *> all = sortedTables(folioIndex);
	if (tableIndex < 0 || tableIndex >= all.count()) {
		log(QStringLiteral("qet.setTablePosition: folio %1 has %2 table(s), no index %3")
			.arg(folioIndex).arg(all.count()).arg(tableIndex));
		return false;
	}
	QetGraphicsTableItem *table = all.at(tableIndex);

	const QVariant old_value = table->pos();
	const QVariant new_value = QPointF(x, y);
	if (old_value == new_value) return true; // already there; nothing to push

	auto *cmd = new QPropertyUndoCommand(table, "pos", old_value, new_value);
	cmd->setText(QObject::tr("Move %1").arg(table->tableName()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::clearTextsFromWires
	Move the texts of a folio that sit on a wire off it, the shortest way
	that leaves distance between the text and the wire, as the "Keep texts
	clear of wires" command does. One undo step.
	@return the number of texts moved, or -1
*/
int QetScriptApi::clearTextsFromWires(int folioIndex, double distance, double maxMove)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.clearTextsFromWires: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.clearTextsFromWires: no folio at index %1").arg(folioIndex));
		return -1;
	}
	TextClearance::Settings settings;
	settings.distance = qBound(0.0, distance, 100.0);
	settings.maxMove = qBound(1.0, maxMove, 300.0);
	const TextClearance::Plan plan = TextClearance::plan(diagrams.at(folioIndex), settings, false);
	if (QUndoCommand *undo = TextClearance::command(plan))
		m_project->undoStack()->push(undo);
	return plan.moves.size();
}

namespace {
QHash<QString, NumerotationContext> autoNumTable(QETProject *project, const QString &kind, bool *ok)
{
	*ok = true;
	if (kind == QLatin1String("conductor")) return project->conductorAutoNum();
	if (kind == QLatin1String("element"))   return project->elementAutoNum();
	if (kind == QLatin1String("folio"))     return project->folioAutoNum();
	*ok = false;
	return {};
}
} // namespace

QStringList QetScriptApi::autoNums(const QString &kind) const
{
	QStringList list;
	if (!m_project) return list;
	bool ok;
	const QHash<QString, NumerotationContext> table = autoNumTable(m_project, kind, &ok);
	if (!ok) return list;
	const QStringList names = table.keys();
	for (const QString &name : names) {
		list << QStringLiteral("%1: formula='%2'")
				.arg(name, autonum::numerotationContextToFormula(table.value(name)));
	}
	list.sort();
	return list;
}

/**
	@brief QetScriptApi::addAutoNum
	Define (or replace) a named numbering context. Each part is
	"type[:value[:increase]]"; a numeric type takes its starting value and
	how much it advances by, a text type its text. Anything the
	NumerotationContext rejects -- an unknown type, a non-numeric value for
	a numeric type -- is refused rather than dropped.
*/
bool QetScriptApi::addAutoNum(const QString &kind, const QString &name, const QStringList &parts)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addAutoNum: project is read-only"));
		return false;
	}
	bool ok;
	autoNumTable(m_project, kind, &ok);
	if (!ok) {
		log(QStringLiteral("qet.addAutoNum: unknown kind '%1'; expected conductor, element or folio").arg(kind));
		return false;
	}
	if (name.isEmpty() || parts.isEmpty()) {
		log(QStringLiteral("qet.addAutoNum: a name and at least one part are required"));
		return false;
	}

	NumerotationContext context;
	for (const QString &part : parts)
	{
		const QStringList f = part.split(QLatin1Char(':'));
		const QString type = f.value(0);
		const QVariant value = f.size() > 1 ? QVariant(f.at(1)) : QVariant(1);
		bool inc_ok = true;
		const int increase = f.size() > 2 ? f.at(2).toInt(&inc_ok) : 1;
			// A part counting per folio starts every folio at its value,
			// as one written in the numbering dialog does
		const bool per_folio = type == QLatin1String("unitfolio")
				|| type == QLatin1String("tenfolio")
				|| type == QLatin1String("hundredfolio");
		const int start = per_folio ? value.toInt() : 0;
		if (!context.keyIsAcceptable(type) || !inc_ok
				|| !context.addValue(type, value, increase, start)) {
			log(QStringLiteral("qet.addAutoNum: cannot use part '%1'").arg(part));
			return false;
		}
	}

	if (kind == QLatin1String("element")) {
			// Through the undo stack, and an existing scheme is edited
			// rather than replaced: the elements following it follow
			// the new definition (see ElementAutoNumSchemeCommand)
		ElementAutoNumSchemeCommand *cmd = nullptr;
		if (m_project->elementAutoNum().contains(name)) {
			const int frozen = ElementAutoNumSchemeCommand::editBlockedBy(m_project, name, context).size();
			if (frozen) {
				log(QStringLiteral("qet.addAutoNum: %1 element(s) with a frozen label follow '%2', "
								   "its formula cannot change").arg(frozen).arg(name));
				return false;
			}
			if (const auto conflict = ElementAutoNumSchemeCommand::counterConflict(m_project, name, context)) {
				log(QStringLiteral("qet.addAutoNum: the counter %1 of '%2' is at or below %3 number(s) in use "
								   "(up to %4); new elements will skip them")
						.arg(conflict->counter).arg(name).arg(conflict->count).arg(conflict->highest));
			}
			cmd = ElementAutoNumSchemeCommand::edit(m_project, name, name, context, false);
		} else {
			const QString problem = ElementAutoNumSchemeCommand::nameProblem(m_project, name);
			if (!problem.isEmpty()) {
				log(QStringLiteral("qet.addAutoNum: %1").arg(problem));
				return false;
			}
			cmd = ElementAutoNumSchemeCommand::create(m_project, name, context, QUuid(), false);
		}
		if (cmd) m_project->undoStack()->push(cmd);
		return true;
	}
		// Conductor and folio numberings: undoable too, an existing one is
		// edited, and a new name is unique and not empty
	const auto scheme_kind = kind == QLatin1String("conductor")
			? AutoNumSchemeCommand::Kind::Conductor
			: AutoNumSchemeCommand::Kind::Folio;
	AutoNumSchemeCommand *cmd = nullptr;
	if (AutoNumSchemeCommand::contains(m_project, scheme_kind, name)) {
		cmd = AutoNumSchemeCommand::edit(m_project, scheme_kind, name, name, context);
	} else {
		const QString problem = AutoNumSchemeCommand::nameProblem(m_project, scheme_kind, name);
		if (!problem.isEmpty()) {
			log(QStringLiteral("qet.addAutoNum: %1").arg(problem));
			return false;
		}
		cmd = AutoNumSchemeCommand::create(m_project, scheme_kind, name, context);
	}
	if (cmd) m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::renameAutoNum
	Rename a numbering context. What follows it follows it under its new
	name: the elements for an element numbering, the folios for a conductor
	or folio numbering. Undoable.
*/
bool QetScriptApi::renameAutoNum(const QString &kind, const QString &name, const QString &newName)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.renameAutoNum: project is read-only"));
		return false;
	}
	if (kind != QLatin1String("element") && kind != QLatin1String("conductor")
			&& kind != QLatin1String("folio")) {
		log(QStringLiteral("qet.renameAutoNum: unknown kind '%1'; expected conductor, element or folio").arg(kind));
		return false;
	}

	if (kind != QLatin1String("element"))
	{
			// The folios which follow it follow it under its new name
		const auto scheme_kind = kind == QLatin1String("conductor")
				? AutoNumSchemeCommand::Kind::Conductor
				: AutoNumSchemeCommand::Kind::Folio;
		if (!AutoNumSchemeCommand::contains(m_project, scheme_kind, name)) {
			log(QStringLiteral("qet.renameAutoNum: no %1 auto-numbering named '%2'").arg(kind, name));
			return false;
		}
		const QString problem = AutoNumSchemeCommand::nameProblem(m_project, scheme_kind, newName, name);
		if (!problem.isEmpty()) {
			log(QStringLiteral("qet.renameAutoNum: %1").arg(problem));
			return false;
		}
		auto *cmd = AutoNumSchemeCommand::edit(
					m_project, scheme_kind, name, newName,
					AutoNumSchemeCommand::contextOf(m_project, scheme_kind, name));
		if (cmd) m_project->undoStack()->push(cmd);
		return true;
	}

	if (!m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.renameAutoNum: no element auto-numbering named '%1'").arg(name));
		return false;
	}
	const QString problem = ElementAutoNumSchemeCommand::nameProblem(m_project, newName, name);
	if (!problem.isEmpty()) {
		log(QStringLiteral("qet.renameAutoNum: %1").arg(problem));
		return false;
	}
	auto *cmd = ElementAutoNumSchemeCommand::edit(
				m_project, name, newName, m_project->elementAutoNum(name), false);
	if (cmd) m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::removeAutoNum(const QString &kind, const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removeAutoNum: project is read-only"));
		return false;
	}
	bool ok;
	const QHash<QString, NumerotationContext> table = autoNumTable(m_project, kind, &ok);
	if (!ok || !table.contains(name)) {
		log(QStringLiteral("qet.removeAutoNum: no %1 auto-numbering named '%2'").arg(kind, name));
		return false;
	}
	if (kind == QLatin1String("element")) {
		const int used = m_project->elementsUsingElementAutoNum(name).size();
		if (used) {
			log(QStringLiteral("qet.removeAutoNum: %1 element(s) follow '%2', it cannot be removed")
					.arg(used).arg(name));
			return false;
		}
		if (auto *cmd = ElementAutoNumSchemeCommand::remove(m_project, name)) {
			m_project->undoStack()->push(cmd);
		}
		return true;
	}
	const auto scheme_kind = kind == QLatin1String("conductor")
			? AutoNumSchemeCommand::Kind::Conductor
			: AutoNumSchemeCommand::Kind::Folio;
	const int used = AutoNumSchemeCommand::usersOf(m_project, scheme_kind, name).size();
	if (used) {
		log(QStringLiteral("qet.removeAutoNum: %1 folio(s) follow '%2', it cannot be removed")
				.arg(used).arg(name));
		return false;
	}
	if (auto *cmd = AutoNumSchemeCommand::remove(m_project, scheme_kind, name)) {
		m_project->undoStack()->push(cmd);
	}
	return true;
}

/**
	@brief QetScriptApi::useConductorAutoNum
	Make new conductors on a folio take their number from a named context.
	Sets both what the folio follows, which is what ConductorAutoNumerotation
	reads and advances, and the project's current name.
*/
bool QetScriptApi::useConductorAutoNum(int folioIndex, const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.useConductorAutoNum: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	if (!name.isEmpty() && !m_project->conductorAutoNum().contains(name)) {
		log(QStringLiteral("qet.useConductorAutoNum: no conductor auto-numbering named '%1'").arg(name));
		return false;
	}
	diagrams.at(folioIndex)->setConductorsAutonumName(name);
	m_project->setCurrentConductorAutoNum(name);
	return true;
}

QList<DiagramImageItem *> QetScriptApi::sortedImages(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_images);
}

QStringList QetScriptApi::images(int folioIndex) const
{
	QStringList out;
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	for (int i = 0 ; i < list.count() ; ++i)
	{
		DiagramImageItem *item = list.at(i);
		const QPixmap px = item->pixmap();
		const QPointF at = item->sceneBoundingRect().topLeft();
		out << QStringLiteral("%1: %2x%3 px at (%4, %5) scale=%6 rotation=%7 %8")
				.arg(i).arg(px.width()).arg(px.height()).arg(at.x()).arg(at.y())
				.arg(item->scaleFactorX()).arg(item->rotationAngle())
				.arg(item->uuid().toString());
	}
	return out;
}

namespace {

template <typename T>
int indexOfUuid(const QList<T *> &sorted, const QString &uuid)
{
	const QUuid wanted(uuid);
	if (wanted.isNull()) return -1;
	for (int i = 0 ; i < sorted.count() ; ++i) {
		if (sorted.at(i)->uuid() == wanted) return i;
	}
	return -1;
}

} // namespace

/**
	@brief QetScriptApi::textIndex
	The current index in texts() of the text carrying @p uuid, or -1.
	The uuid is what to hold across an edit; the index is what the other
	text calls take, and it shifts when a text is added or removed.
*/
int QetScriptApi::textIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedTexts(folioIndex), uuid);
}

/// @brief QetScriptApi::shapeIndex as textIndex(), for shapes().
int QetScriptApi::shapeIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedShapes(folioIndex), uuid);
}

/// @brief QetScriptApi::imageIndex as textIndex(), for images().
int QetScriptApi::imageIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedImages(folioIndex), uuid);
}

/// @brief QetScriptApi::tableIndex as textIndex(), for tables(folioIndex).
int QetScriptApi::tableIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedTables(folioIndex), uuid);
}

/**
	@brief QetScriptApi::elementTextIndex
	The current index in elementTexts() of the text field carrying
	@p textUuid, on the element @p elementUuid, or -1.
	A field's uuid is unique only within its element: copying an element
	keeps its fields' uuids, so the element is part of the address.
*/
int QetScriptApi::elementTextIndex(int folioIndex, const QString &elementUuid,
				   const QString &textUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return -1;
	return indexOfUuid(element->dynamicTextItems(), textUuid);
}

/**
	@brief QetScriptApi::addImage
	Place a picture from a file, as the "add image" tool does after its file
	dialog. The pixels are copied into the project (DiagramImageItem::toXml
	writes them inline), so the file need not exist afterwards.
	@return the image's index in images(), or -1
*/
int QetScriptApi::addImage(int folioIndex, const QString &filePath, double x, double y)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addImage: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;

	// Same checks as a picture dropped on a folio: a regular file of at
	// most 10 MB (it is embedded in the project) and a bounded pixel count.
	QString error;
	const QImage image = ImageDrop::load(filePath, &error);
	if (image.isNull()) {
		log(QStringLiteral("qet.addImage: '%1': %2").arg(filePath, error));
		return -1;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *item = new DiagramImageItem(QPixmap::fromImage(image));
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return sortedImages(folioIndex).indexOf(item);
}

bool QetScriptApi::setImageScale(int folioIndex, int imageIndex, double factor)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setImageScale: project is read-only"));
		return false;
	}
	if (factor <= 0) {
		log(QStringLiteral("qet.setImageScale: the factor must be positive"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.setImageScale: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	DiagramImageItem *item = list.at(imageIndex);
	if (item->scaleFactorX() == factor && item->scaleFactorY() == factor) return true;

	// Both axes, one undo step: a script that scales an image means the
	// image, not one axis of it.
	m_project->undoStack()->beginMacro(QObject::tr("Resize an image"));
	m_project->undoStack()->push(new QPropertyUndoCommand(item, "scaleFactorX",
								 QVariant(item->scaleFactorX()), QVariant(factor)));
	m_project->undoStack()->push(new QPropertyUndoCommand(item, "scaleFactorY",
								 QVariant(item->scaleFactorY()), QVariant(factor)));
	m_project->undoStack()->endMacro();
	return true;
}

bool QetScriptApi::setImageRotation(int folioIndex, int imageIndex, double angle)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setImageRotation: project is read-only"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.setImageRotation: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	DiagramImageItem *item = list.at(imageIndex);
	if (item->rotationAngle() == angle) return true;
	auto *cmd = new QPropertyUndoCommand(item, "rotationAngle",
										 QVariant(item->rotationAngle()), QVariant(angle));
	cmd->setText(QObject::tr("Rotate an image"));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::cropImage
	Show only the rectangle (x, y, width, height) of the image's original,
	in the original's own pixels, as the crop tool does: one undo step,
	the kept region staying where it is on the folio.
	@return false if nothing was cropped: no such image, read-only
	project, or a rectangle that is empty, outside the original, or the
	current crop.
*/
bool QetScriptApi::cropImage(int folioIndex, int imageIndex, int x, int y, int width, int height)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.cropImage: project is read-only"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.cropImage: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	return list.at(imageIndex)->applyCrop(QRect(x, y, width, height));
}

/**
	@brief QetScriptApi::imageCrop
	@return the image's crop rectangle in its original's pixels, as
	{x, y, width, height} like elementGeometry(), or an empty map for no
	such image.
*/
QVariantMap QetScriptApi::imageCrop(int folioIndex, int imageIndex) const
{
	QVariantMap crop;
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) return crop;
	const QRect r = list.at(imageIndex)->cropRect();
	crop.insert(QStringLiteral("x"), r.x());
	crop.insert(QStringLiteral("y"), r.y());
	crop.insert(QStringLiteral("width"), r.width());
	crop.insert(QStringLiteral("height"), r.height());
	return crop;
}

bool QetScriptApi::deleteImage(int folioIndex, int imageIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteImage: project is read-only"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.deleteImage: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	Diagram *diagram = built(m_project->folios().at(folioIndex));
	DiagramContent content;
	content.m_images << list.at(imageIndex);
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

namespace {
		/// @a rect as a box of folio coordinates, for a script
	QVariantMap boxOf(const QRectF &rect)
	{
		return {{QStringLiteral("left"), rect.left()}, {QStringLiteral("top"), rect.top()},
				{QStringLiteral("right"), rect.right()},
				{QStringLiteral("bottom"), rect.bottom()}};
	}

	/**
		Whether @a item is turned by an angle that is not a multiple of a
		quarter turn: its box in folio coordinates then holds empty corners,
		so it says where the text is only roughly.
	*/
	bool slanted(const QGraphicsItem *item)
	{
		const QTransform t = item->sceneTransform();
		const qreal degrees = qRadiansToDegrees(std::atan2(t.m12(), t.m11()));
		const qreal off = std::fmod(std::fabs(degrees), 90.0);
		return qMin(off, 90.0 - off) > 0.5;
	}

	/**
		The ink of a text item, in folio coordinates: each laid-out line's
		characters measured tightly from its baseline, then turned and
		placed as the item is. Not the item's box, which adds the document
		margin and the font's full line height on every side; a check of
		what a text touches needs what is drawn.
		@return an empty rect for a text that draws nothing
	*/
	QRectF inkOf(const DiagramTextItem *item)
	{
			//What is drawn: the text in the project's active language
		const QTextDocument *doc = item->shownDocument();
		const QFontMetricsF metrics(item->font());
		QRectF ink;
		for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
			const QTextLayout *layout = block.layout();
			if (!layout) continue;
			const QPointF at = doc->documentLayout()->blockBoundingRect(block).topLeft();
			for (int i = 0; i < layout->lineCount(); ++i) {
				const QTextLine line = layout->lineAt(i);
				const QRectF tight = metrics.tightBoundingRect(
					block.text().mid(line.textStart(), line.textLength()));
					//naturalTextRect() starts where the aligned letters
					//start, not at the line's left edge
				ink |= tight.translated(at + QPointF(line.naturalTextRect().x(),
													 line.y() + line.ascent()));
			}
		}
			//A text cut to a fixed height draws only what its box holds
		const auto *dynamic = qobject_cast<const DynamicElementTextItem *>(item);
		if (dynamic && dynamic->textHeight() > 0)
			ink &= item->boundingRect();
		return ink.isEmpty() ? QRectF() : item->mapRectToScene(ink);
	}
}

/**
	@brief QetScriptApi::elementTextGeometry
	Where one of a symbol's text fields is drawn on the folio, in folio
	coordinates: left, top, right, bottom of the text as shown. A label
	that sits on a wire is visible here, not from x/y alone (x/y are
	relative to the symbol and say nothing about the text's size).
	"ink" holds the box of what is drawn, without the item's margin and
	line spacing, turned with the text, in the project's active language,
	with its frame if it has one; absent when it draws nothing.
	"slanted" is true for a text turned by other than a quarter turn: its
	boxes then hold empty corners.
	@return an empty map when the text does not exist
*/
QVariantMap QetScriptApi::elementTextGeometry(int folioIndex, const QString &elementUuid,
											  int textIndex) const
{
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex,
												QStringLiteral("elementTextGeometry"));
	if (!t) return {};
	QVariantMap box = boxOf(t->sceneBoundingRect());
	QRectF ink = inkOf(t);
		//A framed text draws its frame too
	if (t->frame() && !ink.isEmpty())
		ink |= t->mapRectToScene(t->frameRect());
	if (!ink.isEmpty())
		box.insert(QStringLiteral("ink"), boxOf(ink));
	if (slanted(t))
		box.insert(QStringLiteral("slanted"), true);
	return box;
}

/**
	@brief QetScriptApi::addPdfPage
	Render one page of a PDF file to an image and place it, as the "add
	PDF" toolbar action does after its file and page-selection dialogs --
	same QPdfDocument::render() call, same white-background compositing
	for a transparent PDF, same DiagramImageItem/AddGraphicsObjectCommand
	underneath addImage() itself. Only reachable in a build with the
	QtPdf module (Qt >= 6.4); refused with a clear reason otherwise, since
	a missing module or a too-old Qt is a real possibility this project
	ships around (see diagrameventaddpdf.h) rather than something a script
	should read as "no such method".
	@param pageNumber 1-based, as PdfPagesDialog shows it
	@param dpi resolution to render at; the GUI dialog defaults to 150
	@return the new image's index in images(), or -1
*/
int QetScriptApi::addPdfPage(int folioIndex, const QString &pdfPath, int pageNumber,
							 int dpi, double x, double y)
{
#ifndef QET_HAS_QTPDF
	Q_UNUSED(folioIndex) Q_UNUSED(pdfPath) Q_UNUSED(pageNumber)
	Q_UNUSED(dpi) Q_UNUSED(x) Q_UNUSED(y)
	log(QStringLiteral("qet.addPdfPage: this build has no QtPdf module (or Qt < 6.4); "
					   "PDF page import is unavailable"));
	return -1;
#else
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPdfPage: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	if (dpi <= 0) {
		log(QStringLiteral("qet.addPdfPage: dpi must be positive, got %1").arg(dpi));
		return -1;
	}
	const QFileInfo info(pdfPath);
	if (!info.isFile()) {
		log(QStringLiteral("qet.addPdfPage: '%1' is not a file").arg(pdfPath));
		return -1;
	}

	QPdfDocument document;
	document.load(pdfPath);
	if (document.status() != QPdfDocument::Status::Ready) {
		log(QStringLiteral("qet.addPdfPage: '%1' could not be loaded as a PDF").arg(pdfPath));
		return -1;
	}
	const int pageCount = document.pageCount();
	if (pageNumber < 1 || pageNumber > pageCount) {
		log(QStringLiteral("qet.addPdfPage: '%1' has %2 page(s), no page %3")
			.arg(pdfPath).arg(pageCount).arg(pageNumber));
		return -1;
	}
	const int pageIndex = pageNumber - 1;

	// PDF point = 1/72 inch, same conversion PdfPagesDialog applies.
	const QSizeF pageSize = document.pagePointSize(pageIndex);
	const int pixelWidth = qRound((pageSize.width() / 72.0) * dpi);
	const int pixelHeight = qRound((pageSize.height() / 72.0) * dpi);
	if (pixelWidth <= 0 || pixelHeight <= 0) {
		log(QStringLiteral("qet.addPdfPage: could not determine page %1's size").arg(pageNumber));
		return -1;
	}

	const QImage rendered = document.render(pageIndex, QSize(pixelWidth, pixelHeight));
	if (rendered.isNull()) {
		log(QStringLiteral("qet.addPdfPage: page %1 could not be rendered").arg(pageNumber));
		return -1;
	}

	// A transparent PDF page would otherwise composite onto whatever is
	// under it on the folio, unlike every other placed image.
	QImage background(rendered.size(), QImage::Format_ARGB32_Premultiplied);
	background.fill(Qt::white);
	QPainter painter(&background);
	painter.drawImage(0, 0, rendered);
	painter.end();

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *item = new DiagramImageItem(QPixmap::fromImage(background));
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return sortedImages(folioIndex).indexOf(item);
#endif
}

namespace {
QString textSourceName(DynamicElementTextItem::TextFrom from)
{
	switch (from) {
		case DynamicElementTextItem::ElementInfo:   return QStringLiteral("info");
		case DynamicElementTextItem::CompositeText: return QStringLiteral("composite");
		default:                                    return QStringLiteral("text");
	}
}

const QStringList &elementTextPropertyNames()
{
	static const QStringList n{QStringLiteral("text"), QStringLiteral("source"), QStringLiteral("info"),
		QStringLiteral("composite"), QStringLiteral("frame"), QStringLiteral("size"),
		QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("rotation"), QStringLiteral("width")};
	return n;
}
} // namespace

DynamicElementTextItem *QetScriptApi::findElementText(int folioIndex, const QString &elementUuid,
													  int textIndex, const QString &caller) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return nullptr;
	const QList<DynamicElementTextItem *> list = element->dynamicTextItems();
	if (textIndex < 0 || textIndex >= list.count()) {
		const_cast<QetScriptApi *>(this)->log(
			QStringLiteral("qet.%1: %2 has %3 text field(s), no index %4")
				.arg(caller, element->name()).arg(list.count()).arg(textIndex));
		return nullptr;
	}
	return list.at(textIndex);
}

QStringList QetScriptApi::elementTexts(int folioIndex, const QString &elementUuid) const
{
	QStringList out;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return out;
	const QList<DynamicElementTextItem *> list = element->dynamicTextItems();
	for (int i = 0 ; i < list.count() ; ++i)
	{
		DynamicElementTextItem *t = list.at(i);
		const QString source = textSourceName(t->textFrom());
		QString what;
		if (t->textFrom() == DynamicElementTextItem::ElementInfo) what = QStringLiteral(" info='%1'").arg(t->infoName());
		else if (t->textFrom() == DynamicElementTextItem::CompositeText) what = QStringLiteral(" composite='%1'").arg(t->compositeText());
		out << QStringLiteral("%1: source=%2%3 shows='%4' at (%5, %6) size=%7")
				.arg(i).arg(source, what, t->toPlainText())
				.arg(t->pos().x()).arg(t->pos().y()).arg(t->font().pointSizeF());
	}
	return out;
}

QString QetScriptApi::elementTextProperty(int folioIndex, const QString &elementUuid,
										  int textIndex, const QString &property) const
{
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex,
												QStringLiteral("elementTextProperty"));
	if (!t) return QString();
	if (property == QLatin1String("text"))      return t->text();
	if (property == QLatin1String("shows"))     return t->toPlainText();
	if (property == QLatin1String("source"))    return textSourceName(t->textFrom());
	if (property == QLatin1String("info"))      return t->infoName();
	if (property == QLatin1String("composite")) return t->compositeText();
	if (property == QLatin1String("frame"))     return t->frame() ? QStringLiteral("true") : QStringLiteral("false");
	if (property == QLatin1String("size"))      return QString::number(t->font().pointSizeF());
	if (property == QLatin1String("x"))         return QString::number(t->pos().x());
	if (property == QLatin1String("y"))         return QString::number(t->pos().y());
	if (property == QLatin1String("rotation"))  return QString::number(t->rotation());
	if (property == QLatin1String("width"))     return QString::number(t->textWidth());
	return QString();
}

/**
	@brief QetScriptApi::addElementText
	Add a text field to a symbol, through AddElementTextCommand as the
	element-texts editor does.
	@param source "text" (value is the string shown), "info" (value is an
	information key such as "label", and the field then follows that key) or
	"composite" (value is a formula)
	@return the field's index in elementTexts(), or -1
*/
int QetScriptApi::addElementText(int folioIndex, const QString &elementUuid,
								 const QString &source, const QString &value,
								 double x, double y)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("addElementText");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return -1;

	auto *item = new DynamicElementTextItem(element);
	if (source == QLatin1String("text")) {
		item->setTextFrom(DynamicElementTextItem::UserText);
		item->setText(value);
	} else if (source == QLatin1String("info")) {
		if (!QETInformation::elementInfoKeys().contains(value)) {
			log(QStringLiteral("qet.%1: '%2' is not an element information key").arg(caller, value));
			delete item;
			return -1;
		}
		item->setTextFrom(DynamicElementTextItem::ElementInfo);
		item->setInfoName(value);
	} else if (source == QLatin1String("composite")) {
		item->setTextFrom(DynamicElementTextItem::CompositeText);
		item->setCompositeText(value);
	} else {
		log(QStringLiteral("qet.%1: unknown source '%2'; expected text, info or composite").arg(caller, source));
		delete item;
		return -1;
	}
	item->setPos(x, y);
	m_project->undoStack()->push(new AddElementTextCommand(element, item));
	return element->dynamicTextItems().indexOf(item);
}

/**
	@brief QetScriptApi::setElementTextProperty
	Change one aspect of a symbol's text field through QPropertyUndoCommand on
	the item's own properties, the way the element-texts editor does.
	Properties: text, source (text|info|composite), info, composite, frame
	(true|false), size (points), x, y (in the element's coordinates),
	rotation, width.
*/
bool QetScriptApi::setElementTextProperty(int folioIndex, const QString &elementUuid,
										  int textIndex, const QString &property,
										  const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setElementTextProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!elementTextPropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, elementTextPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex, caller);
	if (!t) return false;

	auto number = [&](double &out, bool positive) {
		bool ok = false;
		out = value.toDouble(&ok);
		if (!ok || (positive && out <= 0)) {
			log(QStringLiteral("qet.%1: '%2' is not a valid %3").arg(caller, value, property));
			return false;
		}
		return true;
	};

	const char *qt_property = nullptr;
	QVariant old_value, new_value;
	double d = 0;

	if (property == QLatin1String("text"))            { qt_property = "text"; old_value = t->text(); new_value = value; }
	else if (property == QLatin1String("info")) {
		if (!QETInformation::elementInfoKeys().contains(value)) {
			log(QStringLiteral("qet.%1: '%2' is not an element information key").arg(caller, value));
			return false;
		}
		qt_property = "infoName"; old_value = t->infoName(); new_value = value;
	}
	else if (property == QLatin1String("composite"))  { qt_property = "compositeText"; old_value = t->compositeText(); new_value = value; }
	else if (property == QLatin1String("source")) {
		DynamicElementTextItem::TextFrom from;
		if (value == QLatin1String("text"))           from = DynamicElementTextItem::UserText;
		else if (value == QLatin1String("info"))      from = DynamicElementTextItem::ElementInfo;
		else if (value == QLatin1String("composite")) from = DynamicElementTextItem::CompositeText;
		else { log(QStringLiteral("qet.%1: unknown source '%2'").arg(caller, value)); return false; }
		qt_property = "textFrom"; old_value = QVariant::fromValue(t->textFrom()); new_value = QVariant::fromValue(from);
	}
	else if (property == QLatin1String("frame")) {
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) {
			log(QStringLiteral("qet.%1: frame is true or false, not '%2'").arg(caller, value));
			return false;
		}
		qt_property = "frame"; old_value = t->frame(); new_value = (v == QLatin1String("true"));
	}
	else if (property == QLatin1String("size")) {
		if (!number(d, true)) return false;
		QFont f = t->font(); f.setPointSizeF(d);
		qt_property = "font"; old_value = t->font(); new_value = f;
	}
	else if (property == QLatin1String("x") || property == QLatin1String("y")) {
		if (!number(d, false)) return false;
		QPointF p = t->pos();
		(property == QLatin1String("x") ? p.rx() : p.ry()) = d;
		qt_property = "pos"; old_value = t->pos(); new_value = p;
	}
	else if (property == QLatin1String("rotation")) { if (!number(d, false)) return false; qt_property = "rotation"; old_value = t->rotation(); new_value = d; }
	else { if (!number(d, false)) return false; qt_property = "textWidth"; old_value = t->textWidth(); new_value = d; }

	if (old_value == new_value) return true;
	auto *cmd = new QPropertyUndoCommand(t, qt_property, old_value, new_value);
	cmd->setText(QObject::tr("Edit element text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::deleteElementText(int folioIndex, const QString &elementUuid, int textIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteElementText: project is read-only"));
		return false;
	}
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex,
												QStringLiteral("deleteElementText"));
	if (!t) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));
	DiagramContent content;
	content.m_element_texts << t;
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

/**
	@brief QetScriptApi::placeElementTexts
	Place the texts of symbols -- the label and the notes beside it -- as
	one block at one of nine points around each symbol, as Edit > Place
	symbol texts does for the selection (SymbolTextPlacement): left of the
	symbol the lines are aligned right, right of it left, else centred.
	@param elementUuids : the symbols, all on folio @a folioIndex
	@param where : top-left, top, top-right, left, center, right,
	bottom-left, bottom or bottom-right
	@return true when the texts of at least one symbol were placed, in
	one undo step
*/
bool QetScriptApi::placeElementTexts(int folioIndex, const QStringList &elementUuids,
				     const QString &where)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.placeElementTexts: project is read-only"));
		return false;
	}
	static const QHash<QString, Qt::Alignment> points {
		{QStringLiteral("top-left"),     Qt::AlignLeft    | Qt::AlignTop},
		{QStringLiteral("top"),          Qt::AlignHCenter | Qt::AlignTop},
		{QStringLiteral("top-right"),    Qt::AlignRight   | Qt::AlignTop},
		{QStringLiteral("left"),         Qt::AlignLeft    | Qt::AlignVCenter},
		{QStringLiteral("center"),       Qt::AlignCenter},
		{QStringLiteral("right"),        Qt::AlignRight   | Qt::AlignVCenter},
		{QStringLiteral("bottom-left"),  Qt::AlignLeft    | Qt::AlignBottom},
		{QStringLiteral("bottom"),       Qt::AlignHCenter | Qt::AlignBottom},
		{QStringLiteral("bottom-right"), Qt::AlignRight   | Qt::AlignBottom}};
	if (!points.contains(where)) {
		log(QStringLiteral("qet.placeElementTexts: unknown point '%1'").arg(where));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.placeElementTexts: no folio %1").arg(folioIndex));
		return false;
	}
		//The folio's symbols looked up once, not once per uuid
	QHash<QString, Element *> on_folio;
	const DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Element *elmt : std::as_const(content.m_elements))
		on_folio.insert(elmt->uuid().toString(), elmt);
	QList<Element *> elements;
	for (const QString &uuid : elementUuids) {
		Element *element = on_folio.value(uuid);
		if (!element) {
			log(QStringLiteral("qet.placeElementTexts: no symbol %1 on folio %2")
				.arg(uuid).arg(folioIndex));
			return false;
		}
		elements << element;
	}
	QUndoCommand *cmd = SymbolTextPlacement::place(elements, points.value(where));
	if (!cmd) {
		log(QStringLiteral("qet.placeElementTexts: none of the symbols has a text"));
		return false;
	}
	built(m_project->folios().at(folioIndex))->undoStack().push(cmd);
	return true;
}

/**
	@brief QetScriptApi::useElementAutoNum
	Make an element numbering context the project's current one, as choosing
	it in the auto-numbering panel does. An empty name clears the selection.
*/
bool QetScriptApi::useElementAutoNum(const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.useElementAutoNum: project is read-only"));
		return false;
	}
	if (!name.isEmpty() && !m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.useElementAutoNum: no element auto-numbering named '%1'").arg(name));
		return false;
	}
	m_project->setCurrrentElementAutonum(name);
	return true;
}

/**
	@brief QetScriptApi::numberElement
	Give one element its label from the current element numbering context,
	through Element::setUpFormula() -- the call the "add element" tool makes
	right after placing one.

	Refused where setUpFormula() would do nothing, rather than reporting
	success: a slave or a report takes its label from its master, a
	conductor definition labels a wire rather than naming an item, and
	with no current context there is no formula to apply.
*/
bool QetScriptApi::numberElement(int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("numberElement");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	if (!element->takesSchemeNumber()) {
		log(QStringLiteral("qet.%1: a slave, a report or a conductor definition takes no number from a scheme").arg(caller));
		return false;
	}
	if (m_project->elementAutoNumCurrentFormula().isEmpty()) {
		log(QStringLiteral("qet.%1: no element auto-numbering is selected (see useElementAutoNum)").arg(caller));
		return false;
	}

	// setUpFormula() writes the label straight into the element's
	// information and pushes only the counter's advance onto the undo stack.
	// For a new element that is fine -- undoing the placement removes it --
	// but for one already on the folio, one undo rolled the counter back and
	// left the label behind (measured: c3 stayed "K3" while the counter went
	// back to expecting K3), so the next numbering would repeat a label the
	// counter had forgotten. So take the label it computed, put the
	// information back, and push the change as a command of its own inside
	// the same macro as the counter, making both one step.
	const DiagramContext old_info = element->elementInformations();
	QUndoStack *stack = m_project->undoStack();
	stack->beginMacro(QObject::tr("Automatically number an element"));
	element->setUpFormula(true);
	const DiagramContext new_info = element->elementInformations();
	if (new_info.value(QETInformation::ELMT_LABEL) == old_info.value(QETInformation::ELMT_LABEL)
		&& new_info.value(QStringLiteral("formula")) == old_info.value(QStringLiteral("formula"))
		&& new_info.value(QETInformation::ELMT_FORMULA_ID) == old_info.value(QETInformation::ELMT_FORMULA_ID)) {
		stack->endMacro();
		return false;
	}
	element->setElementInformations(old_info);
	stack->push(new ChangeElementInformationCommand(element, old_info, new_info));
	stack->endMacro();
	return true;
}

/**
	@brief QetScriptApi::renumberElementAutoNum
	Number again, from the first number, the elements following the
	element auto-numbering @p name, in folio and position order, as the
	"Renumber" button of the project's numberings does. Undoable, one
	step.

	An element whose label is frozen is left as it is, and its label is
	not given to another element.
	@return how many elements were left as they are because their label
	is frozen, -1 if there is no such numbering or the project is read-only
*/
int QetScriptApi::renumberElementAutoNum(const QString &name)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("renumberElementAutoNum");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	if (!m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.%1: no element auto-numbering named '%2'").arg(caller, name));
		return -1;
	}
	QVector<Element *> frozen;
	if (auto *cmd = ElementAutoNumSchemeCommand::renumber(
				m_project, name, &frozen,
				QObject::tr("Renumber elements (%1)").arg(name))) {
		m_project->undoStack()->push(cmd);
	}
	return static_cast<int>(frozen.size());
}

/**
	@brief QetScriptApi::freeElementNumbers
	The numbers an element which follows an element auto-numbering may be
	given by hand with assignElementNumber(): from 1 to a few past the
	highest in use, those no other element of the numbering carries and which
	would not give it the label of another element. Empty if the element
	follows no auto-numbering, or one whose numbers are not a single sequence
	(a folio number, a cycle or letters in the definition).
*/
QVariantList QetScriptApi::freeElementNumbers(int folioIndex, const QString &elementUuid)
{
	QVariantList list;
	if (!m_project) return list;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return list;
	const QString title = m_project->elementAutoNumTitle(
				QUuid(element->elementInformations().value(QETInformation::ELMT_FORMULA_ID).toString()));
	for (int n : ElementAutoNumSchemeCommand::freeNumbers(m_project, title, element)) {
		list << n;
	}
	return list;
}

/**
	@brief QetScriptApi::assignElementNumber
	Give an element which follows an element auto-numbering the number
	@p number of it, which must be free (see freeElementNumbers()): its label
	is the formula worked out with that number and it keeps following the
	numbering. If the counter of the numbering is at or below @p number it
	moves past it. Undoable, one step.
*/
bool QetScriptApi::assignElementNumber(int folioIndex, const QString &elementUuid, int number)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("assignElementNumber");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	QString problem;
	auto *cmd = ElementAutoNumSchemeCommand::assignNumber(m_project, element, number, &problem);
	if (!cmd) {
		log(QStringLiteral("qet.%1: %2").arg(caller, problem));
		return false;
	}
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::assignElementAutoNum
	Make an element follow the element auto-numbering @p name: it gets
	the formula and the next number of that numbering, which moves on.
	The same command as picking the numbering in the element's
	information window. Undoable, one step.

	The element is left alone, and false returned, when it follows that
	numbering already, is a slave or a report, or when something would be
	lost: a frozen label, or a formula it follows or holds already, unless
	@p overwrite is true. A label typed by hand, with no formula, is
	replaced.
*/
bool QetScriptApi::assignElementAutoNum(const QString &name, int folioIndex,
										const QString &elementUuid, bool overwrite)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("assignElementAutoNum");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.%1: no element auto-numbering named '%2'").arg(caller, name));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	auto *cmd = ElementAutoNumSchemeCommand::assign(m_project, name, {element}, overwrite);
	if (!cmd) {
		log(QStringLiteral("qet.%1: the element was left as it is").arg(caller));
		return false;
	}
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::duplicateElements
	Copy elements, and the conductors between them, to another place.

	Mirrors DiagramView::copy() and DiagramView::paste(): the copy is
	Diagram::toXml(false, true) of the diagram's @em selection, so the named
	elements are selected for the moment and the previous selection restored
	before returning; the paste is Diagram::fromXml() at the position,
	followed by one PasteDiagramCommand so it is a single undo step.

	As for a paste in the editor, the copies of elements which follow an
	element numbering get the next numbers of it (the preference "number
	pasted elements"), and the numbering moves on; undoing gives them back.
	@return the uuids of the new elements, or an empty list on failure
*/
QStringList QetScriptApi::duplicateElements(int fromFolioIndex, const QStringList &elementUuids,
											int toFolioIndex, double x, double y)
{
	QStringList created;
	if (!m_project) return created;
	const QString caller = QStringLiteral("duplicateElements");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return created;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (fromFolioIndex < 0 || fromFolioIndex >= diagrams.count()
		|| toFolioIndex < 0 || toFolioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.%1: folio index out of range").arg(caller));
		return created;
	}
	if (elementUuids.isEmpty()) {
		log(QStringLiteral("qet.%1: no elements named").arg(caller));
		return created;
	}
	Diagram *source = built(diagrams.at(fromFolioIndex));
	Diagram *target = built(diagrams.at(toFolioIndex));

	QList<Element *> chosen;
	for (const QString &uuid : elementUuids) {
		Element *e = findElement(fromFolioIndex, uuid);
		if (!e) {
			log(QStringLiteral("qet.%1: no element %2 on folio %3").arg(caller, uuid).arg(fromFolioIndex));
			return created;
		}
		chosen << e;
	}

	// Copying works on the selection, so borrow it and give it back.
	const QList<QGraphicsItem *> previous = source->selectedItems();
	source->clearSelection();
	for (Element *e : std::as_const(chosen)) e->setSelected(true);
	const QDomDocument document = source->selectionFragment();
	source->clearSelection();
	for (QGraphicsItem *item : previous) item->setSelected(true);

	DiagramContent pasted;
	QDomDocument copy = document;
		//The cable and bridge lines come with the items and are put
		//down with them, all of it as one step
	CopyFragment::Lines lines =
			CopyFragment::read(target, copy.documentElement(), QPointF(x, y), pasted);
	if (!pasted.count() && lines.cables.isEmpty() && lines.bridges.isEmpty()) {
		log(QStringLiteral("qet.%1: nothing was pasted").arg(caller));
		return created;
	}
	target->clearSelection();
	CopyFragment::push(target, lines, pasted,
					   pasted.count() ? new PasteDiagramCommand(target, pasted) : nullptr);

	// The pasted list comes back in the scene's order, not the order the
	// caller asked in: requesting the elements at x = 700, 100, 900 returned
	// the copies of 100, 700, 900. A caller pairing copies with sources by
	// index would be wired to the wrong ones with no error. A paste is a pure
	// translation, so sorting sources and copies by position pairs them
	// correctly, and the result can be returned in the request's order.
	auto by_position = [](Element *a, Element *b) {
		const QPointF pa = a->pos(), pb = b->pos();
		if (pa.y() != pb.y()) return pa.y() < pb.y();
		return pa.x() < pb.x();
	};
	QList<Element *> sources_sorted = chosen;
	std::stable_sort(sources_sorted.begin(), sources_sorted.end(), by_position);
	QList<Element *> copies_sorted = pasted.m_elements;
	std::stable_sort(copies_sorted.begin(), copies_sorted.end(), by_position);
	if (copies_sorted.count() != sources_sorted.count()) {
		// A paste that produced a different number of elements than were
		// copied cannot be paired, and a wrong pairing is worse than none.
		log(QStringLiteral("qet.%1: %2 element(s) were copied but %3 pasted; "
						   "cannot say which copy is which").arg(caller)
			.arg(sources_sorted.count()).arg(copies_sorted.count()));
		for (Element *e : std::as_const(copies_sorted)) created << e->uuid().toString();
		return created;
	}
	for (Element *source_element : std::as_const(chosen)) {
		created << copies_sorted.at(sources_sorted.indexOf(source_element))->uuid().toString();
	}
	return created;
}

bool QetScriptApi::setProjectTitle(const QString &title)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setProjectTitle: project is read-only"));
		return false;
	}
	m_project->setTitle(title);
	return m_project->title() == title;
}

namespace {
const QStringList &folioBorderNames()
{
	static const QStringList n{QStringLiteral("columns"), QStringLiteral("column-width"),
		QStringLiteral("display-columns"), QStringLiteral("rows"), QStringLiteral("row-height"),
		QStringLiteral("display-rows")};
	return n;
}
} // namespace

QString QetScriptApi::folioBorder(int folioIndex, const QString &property) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	const BorderProperties b = diagrams.at(folioIndex)->border_and_titleblock.exportBorder();
	if (property == QLatin1String("columns"))         return QString::number(b.columns_count);
	if (property == QLatin1String("column-width"))    return QString::number(b.columns_width);
	if (property == QLatin1String("display-columns")) return b.display_columns ? QStringLiteral("true") : QStringLiteral("false");
	if (property == QLatin1String("rows"))            return QString::number(b.rows_count);
	if (property == QLatin1String("row-height"))      return QString::number(b.rows_height);
	if (property == QLatin1String("display-rows"))    return b.display_rows ? QStringLiteral("true") : QStringLiteral("false");
	const QRectF r = diagrams.at(folioIndex)->border_and_titleblock.borderAndTitleBlockRect();
	if (property == QLatin1String("width"))           return QString::number(r.width());
	if (property == QLatin1String("height"))          return QString::number(r.height());
	return QString();
}

namespace {
/// The sheets "preset" knows, by the name it takes before -portrait or
/// -landscape. Tabloid and ledger are the same 11 x 17 in sheet.
const QList<QPair<QString, QPageSize::PageSizeId>> &folioPaper()
{
	static const QList<QPair<QString, QPageSize::PageSizeId>> p{
		{QStringLiteral("a0"), QPageSize::A0}, {QStringLiteral("a1"), QPageSize::A1},
		{QStringLiteral("a2"), QPageSize::A2}, {QStringLiteral("a3"), QPageSize::A3},
		{QStringLiteral("a4"), QPageSize::A4}, {QStringLiteral("a5"), QPageSize::A5},
		{QStringLiteral("letter"), QPageSize::Letter}, {QStringLiteral("legal"), QPageSize::Legal},
		{QStringLiteral("tabloid"), QPageSize::Tabloid}, {QStringLiteral("ledger"), QPageSize::Tabloid}};
	return p;
}

/**
	The count (1-99) and whole size (20-200) of cells that fill @p available
	without going over it. Any fill within two units of it will do -- a PDF
	export rounds a page that close to a standard sheet up to the sheet
	(QPageSize's fuzzy match allows 3 pt, and two units are 1.5 pt) -- and
	among those the size nearest @p current wins, so the grid keeps the
	look it had rather than turning into nine huge columns that happen to
	divide the sheet exactly. Failing that, the fullest fill. False if not
	even one cell of the smallest size fits.
*/
bool fitCells(qreal available, qreal current, int &count, qreal &size)
{
	constexpr qreal slack = 2.0;
	int best_n = 0, best_s = 0, best_fill = 0;
	bool best_close = false;
	for (int s = 20; s <= 200; ++s) {
		const int n = qMin(99, int(std::floor(available / s + 1e-9)));
		if (n < 1) continue;
		const int fill = n * s;
		const bool close = fill >= available - slack;
		bool better;
		if (close != best_close)
			better = close;
		else if (close && qAbs(s - current) != qAbs(best_s - current))
			better = qAbs(s - current) < qAbs(best_s - current);
		else
			better = fill > best_fill;
		if (!best_n || better) {
			best_n = n;
			best_s = s;
			best_fill = fill;
			best_close = close;
		}
	}
	if (!best_n) return false;
	count = best_n;
	size = best_s;
	return true;
}
} // namespace

/**
	@brief QetScriptApi::folioPresets
	The values setFolioBorder() takes for "preset".
*/
QStringList QetScriptApi::folioPresets() const
{
	QStringList names;
	for (const auto &paper : folioPaper())
		names << paper.first + QStringLiteral("-portrait")
			  << paper.first + QStringLiteral("-landscape");
	return names;
}

/**
	@brief QetScriptApi::houseStyle
	This installation's drawing conventions (grid, flow direction, routing,
	tagging, grouping, ...), as free text the user wrote once. Empty when
	nobody has set any. Not project-scoped: the same text for every
	project this QElectroTech opens, same as liveAssistantEnabled().
	@return the text
*/
QString QetScriptApi::houseStyle() const
{
	return QetSettings::houseStyle();
}

/**
	@brief QetScriptApi::setHouseStyle
	Write the installation's drawing conventions. Always succeeds (a plain
	setting, not project data, so there is nothing here to refuse); @return
	is for a consistent call shape with the rest of the API.
	@param text
*/
bool QetScriptApi::setHouseStyle(const QString &text)
{
	QetSettings::setHouseStyle(text);
		//qet-assistant.json carries it: an assistant reading the file
		//now must see the new text, not the one from the last start
	AssistantInfo::refresh();
	return true;
}

/**
	@brief QetScriptApi::setFolioBorder
	Change one field of a folio's frame through ChangeBorderCommand, as the
	folio properties panel does. Counts are whole numbers from 1 to 99 and
	sizes are from 1 to 1000. The panel's own upper limits are 99 and 1000;
	its lower limit is 0, which is deliberately not offered -- a grid with
	no columns, or columns of no width, has no use here and 0 was not
	tested, so it is left refused rather than assumed safe. The extremes
	that are offered (99 x 99 cells, widths from 1 to 1000) were exported to
	PNG and did not hang or crash.

	"preset" sets all four at once for a sheet of paper, as one command:
	see the class comment.
*/
bool QetScriptApi::setFolioBorder(int folioIndex, const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setFolioBorder");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!folioBorderNames().contains(property) && property != QLatin1String("preset")) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3, preset")
			.arg(caller, property, folioBorderNames().join(QStringLiteral(", "))));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = diagrams.at(folioIndex);

	const BorderProperties old_b = diagram->border_and_titleblock.exportBorder();
	BorderProperties new_b = old_b;
	bool ok = false;
	if (property == QLatin1String("preset")) {
		const QString v = value.toLower();
		const int dash = v.lastIndexOf(QLatin1Char('-'));
		const QString orientation = v.mid(dash + 1);
		bool known = dash > 0 && (orientation == QLatin1String("portrait")
								  || orientation == QLatin1String("landscape"));
		QSizeF mm;
		if (known) {
			known = false;
			for (const auto &paper : folioPaper()) {
				if (paper.first != v.left(dash)) continue;
				mm = QPageSize(paper.second).size(QPageSize::Millimeter);
				known = true;
			}
		}
		if (!known) {
			log(QStringLiteral("qet.%1: unknown preset '%2'; expected one of %3")
				.arg(caller, value, folioPresets().join(QStringLiteral(", "))));
			return false;
		}
		if ((orientation == QLatin1String("landscape")) != (mm.width() > mm.height()))
			mm.transpose();
		// Scene units are pixels at 96 per inch, as the PDF export draws
		// them; the export adds one for the frame's own line.
		const qreal page_w = std::floor(mm.width()  / 25.4 * 96.0 + 1e-6) - 1;
		const qreal page_h = std::floor(mm.height() / 25.4 * 96.0 + 1e-6) - 1;
		// Whatever is not columns or rows -- the headers, and the title
		// block on whichever edge it sits -- measured rather than assumed,
		// since it depends on the template.
		const QRectF r = diagram->border_and_titleblock.borderAndTitleBlockRect();
		const qreal extra_w = r.width()  - old_b.columns_count * old_b.columns_width;
		const qreal extra_h = r.height() - old_b.rows_count * old_b.rows_height;
		if (!fitCells(page_w - extra_w, old_b.columns_width, new_b.columns_count, new_b.columns_width)
			|| !fitCells(page_h - extra_h, old_b.rows_height, new_b.rows_count, new_b.rows_height)) {
			log(QStringLiteral("qet.%1: preset '%2' leaves no room for a column or a row "
							   "beside this folio's title block").arg(caller, value));
			return false;
		}
	} else if (property == QLatin1String("columns") || property == QLatin1String("rows")) {
		const int n = value.toInt(&ok);
		if (!ok || n < 1 || n > 99) {
			log(QStringLiteral("qet.%1: %2 must be a whole number from 1 to 99, not '%3'").arg(caller, property, value));
			return false;
		}
		(property == QLatin1String("columns") ? new_b.columns_count : new_b.rows_count) = n;
	} else if (property == QLatin1String("column-width") || property == QLatin1String("row-height")) {
		const double d = value.toDouble(&ok);
		if (!ok || d < 1 || d > 1000) {
			log(QStringLiteral("qet.%1: %2 must be a number from 1 to 1000, not '%3'").arg(caller, property, value));
			return false;
		}
		(property == QLatin1String("column-width") ? new_b.columns_width : new_b.rows_height) = d;
	} else {
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) {
			log(QStringLiteral("qet.%1: %2 is true or false, not '%3'").arg(caller, property, value));
			return false;
		}
		(property == QLatin1String("display-columns") ? new_b.display_columns : new_b.display_rows) = (v == QLatin1String("true"));
	}
	if (new_b == old_b) return true;
	m_project->undoStack()->push(new ChangeBorderCommand(diagram, old_b, new_b));
	return true;
}

/**
	@brief QetScriptApi::conductorDefault
	One property of the conductor defaults: a folio's (what its new
	conductors start from, and where "one text per potential" lives), or
	with folioIndex -1, the project's, which each new folio copies.
	Empty if the folio or the property does not exist.
*/
QString QetScriptApi::conductorDefault(int folioIndex, const QString &property) const
{
	if (!m_project) return QString();
	ConductorProperties p;
	if (folioIndex == -1) {
		p = m_project->defaultConductorProperties();
	} else {
		const QList<Diagram *> diagrams = m_project->folios();
		if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
		p = diagrams.at(folioIndex)->defaultConductorProperties;
	}
	if (property == QLatin1String("onetextperfolio"))
		return p.m_one_text_per_folio ? QStringLiteral("true") : QStringLiteral("false");
	return conductorPropertyValue(p, property);
}

/**
	@brief QetScriptApi::setConductorDefault
	Set one property of the conductor defaults, under the names
	setConductorProperty() takes plus "onetextperfolio" (true/false: one
	number per potential on each folio). Like the Folio properties and
	Project properties dialogs, this is not on the undo stack: neither
	dialog has an undo command for it.
*/
bool QetScriptApi::setConductorDefault(int folioIndex, const QString &property, const QString &value)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setConductorDefault: project is read-only"));
		return false;
	}
	Diagram *diagram = nullptr;
	if (folioIndex != -1) {
		const QList<Diagram *> diagrams = m_project->folios();
		if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
		diagram = diagrams.at(folioIndex);
	}
	const ConductorProperties old_p = diagram ? diagram->defaultConductorProperties
											  : m_project->defaultConductorProperties();
	ConductorProperties new_p = old_p;
	if (property == QLatin1String("onetextperfolio")) {
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) {
			log(QStringLiteral("qet.setConductorDefault: onetextperfolio is true or false, not '%1'").arg(value));
			return false;
		}
		new_p.m_one_text_per_folio = (v == QLatin1String("true"));
	} else if (!setConductorPropertyValue(new_p, property, value)) {
		log(QStringLiteral("qet.setConductorDefault: cannot set '%1' to '%2'; properties are onetextperfolio, %3")
			.arg(property, value, conductorPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	if (new_p == old_p) return true;

	if (!diagram) {
		m_project->setDefaultConductorProperties(new_p);
		return true;
	}
	diagram->defaultConductorProperties = new_p;
	diagram->queueValuesStore();
	// Show or hide the conductor texts now, as the Folio properties dialog
	// does (DiagramPropertiesDialog), or an export later in this run would
	// draw them as they were.
	if (new_p.m_one_text_per_folio != old_p.m_one_text_per_folio)
	{
		const QList<Conductor *> conductor_list = diagram->conductors();
		for (Conductor *c : conductor_list)
			c->updateTextVisibility();
		for (Conductor *c : conductor_list)
			c->calculateTextItemPosition();
	}
	return true;
}

/**
	@brief QetScriptApi::elementGeometry
	Where an element is: x and y are its origin (what setElementPosition()
	sets), rotation is in degrees, and left/top/right/bottom are the box it
	occupies on the folio, its drawn extent rather than its origin -- which
	differs from it by the hotspot and, for a rotated element, is the
	rotated extent. Empty if the element is not found.
*/
QVariantMap QetScriptApi::elementGeometry(int folioIndex, const QString &elementUuid) const
{
	QVariantMap g;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return g;
	const QRectF box = element->sceneBoundingRect();
	g.insert(QStringLiteral("x"), element->pos().x());
	g.insert(QStringLiteral("y"), element->pos().y());
	g.insert(QStringLiteral("rotation"), element->rotation());
	g.insert(QStringLiteral("left"), box.left());
	g.insert(QStringLiteral("top"), box.top());
	g.insert(QStringLiteral("right"), box.right());
	g.insert(QStringLiteral("bottom"), box.bottom());
	return g;
}

/**
	@brief QetScriptApi::terminalPosition
	Where a wire docks on terminal @p terminalIndex of the element, in folio
	coordinates (Terminal::dockConductor(), the point conductorSegments()
	and conductorPath() start or end at), and which way the terminal sends
	its wire on the folio, the element's rotation included: "n", "e", "s"
	or "w". Two terminals facing each other are joined by a straight wire
	exactly when their x (n/s) or y (e/w) are equal, which is what a
	script needs to place a symbol in line with another before wiring it.
	Empty if the element or terminal is not found.
*/
QVariantMap QetScriptApi::terminalPosition(int folioIndex, const QString &elementUuid,
										   int terminalIndex) const
{
	// const_cast: findTerminal logs, and log() writes to stderr, which is
	// not a const operation on this object. The lookup itself changes
	// nothing.
	auto *self = const_cast<QetScriptApi *>(this);
	Terminal *terminal = self->findTerminal(folioIndex, elementUuid, terminalIndex,
											QStringLiteral("terminalPosition"));
	if (!terminal) return {};
	const QPointF p = terminal->dockConductor();
	static const char *const facing[] = {"n", "e", "s", "w"};
	const int o = static_cast<int>(terminal->orientation());
	QVariantMap m;
	m.insert(QStringLiteral("x"), p.x());
	m.insert(QStringLiteral("y"), p.y());
	m.insert(QStringLiteral("facing"),
			 QString::fromLatin1(o >= 0 && o < 4 ? facing[o] : "?"));
	return m;
}

/**
	@brief QetScriptApi::conductorPath
	The drawn path of the conductor carrying @p conductorUuid on the folio,
	as a list of {x, y} points in folio coordinates: the first is where it
	docks on its first terminal (conductorEnds()[0]), the last where it
	docks on its second, and every point between is a corner or a segment
	end. The same points conductorSegments() lists, but for any conductor
	-- conductorSegments() names one by a terminal and so refuses a
	terminal that carries two. Empty if there is no such conductor.
*/
QVariantList QetScriptApi::conductorPath(int folioIndex, const QString &conductorUuid) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	const QUuid wanted(conductorUuid);
	if (wanted.isNull()) return {};

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Conductor *c : content.conductors(DiagramContent::AnyConductor)) {
		if (c->uuid() != wanted) continue;
		QVariantList points;
		auto add = [&points](const QPointF &p) {
			QVariantMap m;
			m.insert(QStringLiteral("x"), p.x());
			m.insert(QStringLiteral("y"), p.y());
			points << m;
		};
		const QList<ConductorSegment *> segs = c->segmentsList();
		for (int i = 0; i < segs.count(); ++i) {
			if (i == 0) add(c->mapToScene(segs.at(i)->firstPoint()));
			add(c->mapToScene(segs.at(i)->secondPoint()));
		}
		return points;
	}
	return {};
}

/**
	@brief QetScriptApi::elementOutline
	The lines a symbol draws, in folio coordinates, as its picture is
	drawn: each line, the sides of each rectangle (rounded corners as
	square), each polygon as the line through its points, and circles,
	ellipses and arcs as short straight pieces. Texts are not lines: see
	elementTextGeometry(). Turns and mirrors are those of the symbol.
	The shapes at the ends of a line (arrows, dots) and a PLC symbol's
	table, which is drawn when shown, are not included.
	Parts that show nothing on paper (no pen or a white one, and no
	fill) and the boxes of pictures are left out.
	@return a list of [x1, y1, x2, y2], empty if the element is not found
*/
QVariantList QetScriptApi::elementOutline(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return {};
	const ElementPictureFactory::primitives drawn =
			ElementPictureFactory::instance()->getPrimitives(element->location());
	QVariantList out;
	const auto line = [element, &out](const QPointF &a, const QPointF &b) {
		const QPointF p = element->mapToScene(a), q = element->mapToScene(b);
		out.append(QVariant(QVariantList{p.x(), p.y(), q.x(), q.y()}));
	};
		//An ellipse in its box, from start for span degrees as Qt counts
		//them (anticlockwise from three o'clock), in pieces of 15 degrees
	const auto curve = [&line](const QRectF &box, qreal start, qreal span) {
		const int pieces = qMax(1, qCeil(qAbs(span) / 15.0));
		const QPointF c = box.center();
		const auto at = [&](qreal degrees) {
			const qreal r = qDegreesToRadians(degrees);
			return QPointF(c.x() + box.width() / 2 * qCos(r),
						   c.y() - box.height() / 2 * qSin(r));
		};
		for (int i = 0 ; i < pieces ; ++i)
			line(at(start + span * i / pieces), at(start + span * (i + 1) / pieces));
	};
		//Parts that show nothing on paper (no pen, a white one, a
		//picture's box) are left out
	const auto shows = [](const QList<bool> &flags, int i) {
		return i >= flags.size() || flags.at(i);
	};
	for (int i = 0 ; i < drawn.m_lines.size() ; ++i)
		if (shows(drawn.m_lines_drawn, i))
			line(drawn.m_lines.at(i).p1(), drawn.m_lines.at(i).p2());
	for (int i = 0 ; i < drawn.m_rectangles.size() ; ++i) {
		if (!shows(drawn.m_rectangles_drawn, i)) continue;
		const QRectF &r = drawn.m_rectangles.at(i);
		line(r.topLeft(), r.topRight());
		line(r.topRight(), r.bottomRight());
		line(r.bottomRight(), r.bottomLeft());
		line(r.bottomLeft(), r.topLeft());
	}
	for (int i = 0 ; i < drawn.m_polygons.size() ; ++i) {
		if (!shows(drawn.m_polygons_drawn, i)) continue;
		const QVector<QPointF> &points = drawn.m_polygons.at(i);
		for (int k = 1 ; k < points.size() ; ++k) line(points.at(k - 1), points.at(k));
	}
	for (int i = 0 ; i < drawn.m_circles.size() ; ++i)
		if (shows(drawn.m_circles_drawn, i)) curve(drawn.m_circles.at(i), 0, 360);
	for (int i = 0 ; i < drawn.m_arcs.size() ; ++i) {
		const QVector<qreal> &arc = drawn.m_arcs.at(i);
		if (shows(drawn.m_arcs_drawn, i) && arc.size() >= 6)
			curve(QRectF(arc[0], arc[1], arc[2], arc[3]), arc[4], arc[5]);
	}
	return out;
}

/**
	@brief QetScriptApi::conductorTextGeometry
	Where the text of a wire (its number, its colour) is drawn, in folio
	coordinates: the box of its ink, without the margin and line spacing
	the text item keeps around it. Turned with the text; "slanted" is true
	when that is by other than a quarter turn.
	@return an empty map when the wire is not found or shows no text
*/
QVariantMap QetScriptApi::conductorTextGeometry(int folioIndex,
												const QString &conductorUuid) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	const QUuid wanted(conductorUuid);
	if (wanted.isNull()) return {};

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Conductor *c : content.conductors(DiagramContent::AnyConductor)) {
		if (c->uuid() != wanted) continue;
		ConductorTextItem *text = c->textItem();
		if (!text || !text->isVisible() || text->toPlainText().trimmed().isEmpty())
			return {};
		const QRectF ink = inkOf(text);
		if (ink.isEmpty()) return {};
		QVariantMap box = boxOf(ink);
		if (slanted(text))
			box.insert(QStringLiteral("slanted"), true);
		return box;
	}
	return {};
}

/**
	@brief QetScriptApi::cableTextGeometry
	Every text the cable markers of a folio draw, in folio coordinates: the
	lines of a cable's label, its type, its length, its folio references
	and the colour beside each core (CablePart::drawnTexts()).
	@return a list of {cable, part, what, left, top, right, bottom}
*/
QVariantList QetScriptApi::cableTextGeometry(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	QVariantList out;
	for (QGraphicsItem *item : built(diagrams.at(folioIndex))->items()) {
		if (item->type() != CablePart::Type) continue;
		auto *part = static_cast<CablePart *>(item);
		for (const CablePart::DrawnText &text : part->drawnTexts()) {
			QVariantMap m = boxOf(text.rect);
			m.insert(QStringLiteral("cable"),
					 part->cable() ? part->cable()->uuid().toString() : QString());
			m.insert(QStringLiteral("part"), part->partUuid().toString());
			m.insert(QStringLiteral("what"), text.what);
			out.append(m);
		}
	}
	return out;
}

/**
	@brief QetScriptApi::insertFolio
	Add a folio at a position (0 is first, folioCount() is last) through
	QETProject::addNewDiagram(pos) -- undoable. The position is checked
	here: QETProject::addDiagram() hands it straight to QList::insert(),
	which is undefined past the end.
	@return the new folio's index, or -1
*/
int QetScriptApi::insertFolio(int position)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.insertFolio: project is read-only"));
		return -1;
	}
	if (position < 0 || position > m_project->folios().count()) {
		log(QStringLiteral("qet.insertFolio: position %1 is outside 0..%2")
			.arg(position).arg(m_project->folios().count()));
		return -1;
	}
	Diagram *diagram = m_project->addNewDiagram(position);
	if (!diagram) return -1;
	return m_project->folios().indexOf(diagram);
}

/**
	@brief QetScriptApi::titleBlockTemplates
	Every title block template this project can use right now (embedded)
	or could embed and then use (common, company, custom), each name
	suffixed with which. A name can appear more than once, under different
	sources -- embedding does not remove it from where it came from, and a
	project can have its own embedded copy of a name the common collection
	also has, which then shadows it (Diagram::setTitleBlockTemplate() only
	ever looks in the embedded one).
*/
QStringList QetScriptApi::titleBlockTemplates() const
{
	QStringList list;
	if (!m_project) return list;
	auto describe = [&list](TitleBlockTemplatesCollection *c, const QString &source) {
		if (!c) return;
		const QStringList names = c->templates();
		for (const QString &n : names) {
			list << QStringLiteral("%1 (%2)").arg(n, source);
		}
	};
	describe(m_project->embeddedTitleBlockTemplatesCollection(), QStringLiteral("embedded"));
	describe(QETApp::commonTitleBlockTemplatesCollection(), QStringLiteral("common"));
	describe(QETApp::companyTitleBlockTemplatesCollection(), QStringLiteral("company"));
	describe(QETApp::customTitleBlockTemplatesCollection(), QStringLiteral("custom"));
	return list;
}

/**
	@brief QetScriptApi::embedTitleBlockTemplate
	Copy a template's XML into the project's own embedded collection, from
	the first of common/company/custom that has it -- the same
	get/setTemplateXmlDescription() round trip the template editor itself
	uses to save one, not scripting-specific code. A no-op, reporting
	success, if the project already has an embedded copy of that name: the
	embedded one is what Diagram::setTitleBlockTemplate() will use either
	way, so re-embedding would only discard a project-specific edit to it
	for no reason.
*/
bool QetScriptApi::embedTitleBlockTemplate(const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.embedTitleBlockTemplate: project is read-only"));
		return false;
	}
	if (name.isEmpty()) {
		log(QStringLiteral("qet.embedTitleBlockTemplate: empty name"));
		return false;
	}
	auto *embedded = m_project->embeddedTitleBlockTemplatesCollection();
	if (embedded->templates().contains(name)) return true;

	const QList<TitleBlockTemplatesCollection *> sources{
		QETApp::commonTitleBlockTemplatesCollection(),
		QETApp::companyTitleBlockTemplatesCollection(),
		QETApp::customTitleBlockTemplatesCollection()};
	for (TitleBlockTemplatesCollection *source : sources)
	{
		if (!source || !source->templates().contains(name)) continue;
		const QDomElement xml = source->getTemplateXmlDescription(name);
		if (xml.isNull()) continue;
		return embedded->setTemplateXmlDescription(name, xml);
	}
	log(QStringLiteral("qet.embedTitleBlockTemplate: no collection has a template named '%1'").arg(name));
	return false;
}

namespace {
	//A title block template put in the project's own collection, in place of
	//the one of that name if there is one
class SetTitleBlockTemplateXmlCommand : public QUndoCommand
{
	public:
		SetTitleBlockTemplateXmlCommand(QETProject *project, const QString &name, const QDomElement &xml) :
			m_project(project),
			m_name(name),
			m_new_xml(xml),
			m_old_xml(project->embeddedTitleBlockTemplatesCollection()->getTemplateXmlDescription(name))
		{ setText(QObject::tr("Set a title block template")); }

		void redo() override {
			m_project->embeddedTitleBlockTemplatesCollection()->setTemplateXmlDescription(m_name, m_new_xml);
			for (const QPointer<Diagram> &folio : std::as_const(m_users))
				if (folio) folio->setTitleBlockTemplate(m_name);
			m_users.clear();
		}
		void undo() override {
			auto *collection = m_project->embeddedTitleBlockTemplatesCollection();
			if (!m_old_xml.isNull()) {
				collection->setTemplateXmlDescription(m_name, m_old_xml);
				return;
			}
				//The folios given the template since by a call that is not
				//on the undo stack: they show the default one meanwhile
			const QList<Diagram *> folios = m_project->folios();
			for (Diagram *folio : folios)
				if (folio->border_and_titleblock.titleBlockTemplateName() == m_name)
					m_users << folio;
			collection->removeTemplate(m_name);
		}

	private:
		QETProject *m_project;
		QString m_name;
		QDomElement m_new_xml, m_old_xml;
		QList<QPointer<Diagram>> m_users;
};
}

/**
	@brief QetScriptApi::setTitleBlockTemplateXml
	Put the title block template written in @p xml (a <titleblocktemplate>,
	its logos inside it) in the project's own collection, under the name the
	XML gives, replacing the one the project has of that name. One undo step.
	@return the template's name, or "" with the reason logged
	@sa embedTitleBlockTemplate(), which copies one of an installed collection
*/
QString QetScriptApi::setTitleBlockTemplateXml(const QString &xml)
{
	return putTitleBlockTemplate(xml, nullptr);
}

/**
	@brief QetScriptApi::setTitleBlockTemplateXml
	The same, and show it on a folio, in the same undo step.
	@param folioIndex : of that folio. -1, which folioIndex() answers for a
	folio that is not there, is refused as any other wrong index
	@return the template's name, or "" with the reason logged
*/
QString QetScriptApi::setTitleBlockTemplateXml(const QString &xml, int folioIndex)
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.setTitleBlockTemplateXml: no folio at index %1").arg(folioIndex));
		return QString();
	}
	return putTitleBlockTemplate(xml, diagrams.at(folioIndex));
}

/**
	@brief QetScriptApi::putTitleBlockTemplate
	What both setTitleBlockTemplateXml() do.
	@param diagram : the folio to show the template, or nullptr
*/
QString QetScriptApi::putTitleBlockTemplate(const QString &xml, Diagram *diagram)
{
	if (!m_project) return QString();
	const QString caller = QStringLiteral("setTitleBlockTemplateXml");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return QString();
	}
	QDomDocument document;
	if (!static_cast<bool>(document.setContent(xml))) {
		log(QStringLiteral("qet.%1: the template is not well-formed XML").arg(caller));
		return QString();
	}
	const QDomElement root = document.documentElement();
	const QString name = root.attribute(QStringLiteral("name"));
	if (root.tagName() != QLatin1String("titleblocktemplate") || name.isEmpty()) {
		log(QStringLiteral("qet.%1: expected a <titleblocktemplate> with a name").arg(caller));
		return QString();
	}
		//A folio using "default" is saved as using none, and shows the
		//application's own
	if (name == QLatin1String("default")) {
		log(QStringLiteral("qet.%1: \"default\" is the name of the application's own template; "
						   "give this one another").arg(caller));
		return QString();
	}
		//Read once here, as reading it later says nothing of what is wrong
	TitleBlockTemplate probe;
	probe.loadFromXmlElement(root);
	if (probe.rowsCount() < 1 || probe.columnsCount() < 1) {
		log(QStringLiteral("qet.%1: template '%2' has no <grid> with rows and cols").arg(caller, name));
		return QString();
	}
	const QString logos_tag = QStringLiteral("logos"), logo_tag = QStringLiteral("logo");
	for (QDomElement logos = root.firstChildElement(logos_tag) ; !logos.isNull() ;
		 logos = logos.nextSiblingElement(logos_tag)) {
		for (QDomElement e = logos.firstChildElement(logo_tag) ; !e.isNull() ;
			 e = e.nextSiblingElement(logo_tag)) {
			const QString logo = e.attribute(QStringLiteral("name"));
			if (!probe.logos().contains(logo)) {
				log(QStringLiteral("qet.%1: logo '%2' of template '%3' cannot be read")
					.arg(caller, logo, name));
				return QString();
			}
		}
	}

	QUndoStack *stack = m_project->undoStack();
	stack->beginMacro(QObject::tr("Set a title block template"));
	stack->push(new SetTitleBlockTemplateXmlCommand(m_project, name, root));
	if (diagram) {
		const TitleBlockProperties old_p = diagram->border_and_titleblock.exportTitleBlock();
		if (old_p.template_name != name) {
			TitleBlockProperties new_p = old_p;
			new_p.template_name = name;
			stack->push(new ChangeTitleBlockCommand(diagram, old_p, new_p));
		}
	}
	stack->endMacro();
	return name;
}

int QetScriptApi::addFolio()
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addFolio: project is read-only"));
		return -1;
	}
	Diagram *diagram = m_project->addNewDiagram();
	if (!diagram) return -1;
	return m_project->folios().indexOf(diagram);
}

bool QetScriptApi::setFolioTitle(int folioIndex, const QString &title)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setFolioTitle: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = diagrams.at(folioIndex);

	// The folio title is one field of the title block properties, so it
	// changes the way the title block dialog changes it: read the whole
	// struct, set one member, push the command with both versions.
	const TitleBlockProperties old_properties = diagram->border_and_titleblock.exportTitleBlock();
	if (old_properties.title == title) return true;
	TitleBlockProperties new_properties = old_properties;
	new_properties.title = title;

	auto *cmd = new ChangeTitleBlockCommand(diagram, old_properties, new_properties);
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::setUndoGrouped
	Set by QetScripting::runOnProject() while the whole run is one undo
	macro. QUndoStack cannot undo or redo inside a macro: it prints a
	warning and does nothing, so undo() and redo() say so instead.
*/
void QetScriptApi::setUndoGrouped(bool grouped)
{
	m_undo_grouped = grouped;
}

bool QetScriptApi::undo()
{
	if (m_undo_grouped) {
		log(QStringLiteral("qet.undo: not available here -- this run is one "
				   "undo step; press Ctrl+Z after it to undo it"));
		return false;
	}
	if (!m_project || !m_project->undoStack()->canUndo()) return false;
	m_project->undoStack()->undo();
	return true;
}

bool QetScriptApi::redo()
{
	if (m_undo_grouped) {
		log(QStringLiteral("qet.redo: not available while this run is one undo step"));
		return false;
	}
	if (!m_project || !m_project->undoStack()->canRedo()) return false;
	m_project->undoStack()->redo();
	return true;
}

bool QetScriptApi::canUndo() const
{
	return m_project && m_project->undoStack()->canUndo();
}

bool QetScriptApi::canRedo() const
{
	return m_project && m_project->undoStack()->canRedo();
}

/**
	@brief QetScriptApi::searchAndReplace
	Find and replace a pattern within one text field, across every folio,
	as a single undo step -- the project-wide, single-action counterpart
	to reading a value with elementInfo()/conductorProperty()/
	textContent(), computing a new one in the script itself, and writing
	it back one item at a time (each of those pushes its own undo step; a
	JS loop doing that across hundreds of items would leave hundreds of
	entries on the undo stack instead of one).

	This is NOT QET's own "Search and replace" panel, whose replace model
	is a batch overwrite-with-sentinel template (each field left empty
	keeps the original, a magic string clears it, anything else replaces
	it outright) built for picking items from a tree interactively -- a
	poor fit for a script, which can already express "which items"
	precisely without a GUI tree. This does what the name plainly says
	instead: an actual substring or regex replace within the field's
	current value, changing only the items where the pattern is found.

	@param kind "element_info" (field is an information key, e.g.
	"label"), "conductor" (field is one of setConductorProperty()'s
	property names -- replacing on one conductor of a potential updates
	the whole potential, the same as setConductorProperty() always does;
	a conductor of another medium than electrical is left alone),
	or "text" (independent texts; field is ignored)
	@param field the information key or conductor property; ignored for
	"text"
	@param pattern the text (or, if useRegex, the regular expression) to
	search for; never matches an empty field, so nothing already blank
	is ever touched
	@param replacement the replacement text; with useRegex, \1 etc. in
	it refer to pattern's capturing groups, the same as
	QString::replace(QRegularExpression, QString)
	@return the number of items actually changed, or -1 on a usage error
	(nothing was touched)
*/
int QetScriptApi::searchAndReplace(const QString &kind, const QString &field,
								   const QString &pattern, const QString &replacement,
								   bool useRegex, bool caseSensitive)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("searchAndReplace");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	if (pattern.isEmpty()) {
		log(QStringLiteral("qet.%1: pattern must not be empty").arg(caller));
		return -1;
	}
	if (kind != QLatin1String("element_info") && kind != QLatin1String("conductor")
		&& kind != QLatin1String("text"))
	{
		log(QStringLiteral("qet.%1: unknown kind '%2'; expected element_info, "
						   "conductor or text").arg(caller, kind));
		return -1;
	}
	if (kind == QLatin1String("element_info") && field.isEmpty()) {
		log(QStringLiteral("qet.%1: element_info needs a field (information key)").arg(caller));
		return -1;
	}
	if (kind == QLatin1String("conductor") && !conductorPropertyNames().contains(field)) {
		log(QStringLiteral("qet.%1: unknown conductor property '%2'; expected one of %3")
			.arg(caller, field, conductorPropertyNames().join(QStringLiteral(", "))));
		return -1;
	}

	QRegularExpression re;
	if (useRegex) {
		const auto opts = caseSensitive ? QRegularExpression::NoPatternOption
										: QRegularExpression::CaseInsensitiveOption;
		re = QRegularExpression(pattern, opts);
		if (!re.isValid()) {
			log(QStringLiteral("qet.%1: '%2' is not a valid regular expression: %3")
				.arg(caller, pattern, re.errorString()));
			return -1;
		}
	}
	const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;

	// nullopt when the pattern is not found -- distinguishes "no match"
	// from "matched but happened to produce the same text".
	auto replaced = [&](const QString &current) -> std::optional<QString> {
		if (current.isEmpty()) return std::nullopt;
		if (useRegex) {
			if (!current.contains(re)) return std::nullopt;
			QString updated = current;
			updated.replace(re, replacement);
			return updated;
		}
		if (!current.contains(pattern, cs)) return std::nullopt;
		QString updated = current;
		updated.replace(pattern, replacement, cs);
		return updated;
	};

	const QList<Diagram *> diagrams = m_project->diagrams();

	// Applies the search across every folio, either just counting matches
	// (dryRun) or actually writing them back. Run twice rather than
	// tracked with a flag on every write call: QUndoStack::endMacro()
	// still pushes an empty macro when nothing was added to it (it does
	// not silently discard one the way an empty QUndoCommand child list
	// might suggest), which would leave a no-op "Rechercher et remplacer"
	// entry on the undo stack for a run that changed nothing -- easy to
	// trigger (any search with zero matches) and confusing once there
	// (undoing it visibly does nothing). Counting matches first, and
	// never touching the undo stack at all when that count is zero, is
	// simpler than adding an after-the-fact "was anything pushed" check.
	auto apply = [&](bool dryRun) -> int {
		int count = 0;
		for (int f = 0; f < diagrams.count(); ++f) {
			if (kind == QLatin1String("element_info")) {
				DiagramContent content(diagrams.at(f), false);
				for (Element *elmt : std::as_const(content.m_elements)) {
					const QString current = elmt->elementInformations().value(field).toString();
					const auto updated = replaced(current);
					if (!updated) continue;
					if (dryRun || setInfoKey(f, elmt->uuid().toString(), field, *updated, caller))
						++count;
				}
			} else if (kind == QLatin1String("conductor")) {
				DiagramContent content(diagrams.at(f), false);
				const QList<Conductor *> all = content.conductors(DiagramContent::AnyConductor);
				for (Conductor *c : all) {
						//Wires only: not a pipe nor a signal line
					if (c->medium() != TerminalData::Electrical) continue;
					const QString current = conductorPropertyValue(c->properties(), field);
					const auto updated = replaced(current);
					if (!updated) continue;
					// setConductorProperty() applies to the whole potential, so a
					// sibling conductor processed later in this same loop will
					// already read the new value above and find no more match --
					// each potential is touched once, not once per conductor in
					// it. On the dry run nothing is written, so this dedup
					// does not happen there; the dry run's count is only ever
					// used as a nonzero/zero test, not compared to the real one.
					// Prefer whichever terminal carries exactly this one
					// conductor: a hub terminal (several conductors meeting
					// at one point, as in a star topology) is ambiguous --
					// findConductor() (via setConductorProperty()) refuses
					// to address a conductor through it, the same as
					// conductorProperty()/setConductorProperty() called
					// directly would. Skip only if genuinely neither end is
					// addressable; the rest of the potential is still
					// covered by whichever other conductor in it has an
					// unambiguous terminal.
					Terminal *t = c->terminal1;
					if (!t || t->conductors().count() != 1) t = c->terminal2;
					if (!t || t->conductors().count() != 1 || !t->parentElement()) continue;
					Element *elmt = t->parentElement();
					const int terminal_index = elmt->terminals().indexOf(t);
					if (dryRun || setConductorProperty(f, elmt->uuid().toString(),
													   terminal_index, field, *updated))
						++count;
				}
			} else {
				const QList<IndependentTextItem *> list = sortedTexts(f);
				for (int i = 0; i < list.count(); ++i) {
					const auto updated = replaced(list.at(i)->toPlainText());
					if (!updated) continue;
					if (dryRun || setTextContent(f, i, *updated)) ++count;
				}
			}
		}
		return count;
	};

	if (apply(/*dryRun=*/true) == 0) return 0;

	m_project->undoStack()->beginMacro(QObject::tr("Search and replace"));
	const int changed = apply(/*dryRun=*/false);
	m_project->undoStack()->endMacro();
	return changed;
}

/**
	@brief QetScriptApi::checkContinuity
	Structural electrical checks against the live scene graph -- Terminal/
	Conductor/relatedPotentialConductors() -- rather than a heuristic read
	of the saved XML the way qet_check's Python side works. Two checks:

	1. unconnected_terminal (severity "info"): a terminal with no
	   conductor at all. Reported at low confidence deliberately -- an
	   unconnected terminal is routine (a spare relay contact, an unused
	   optional pin), not necessarily a mistake, so this is a prompt to
	   look, not a claim that something is wrong.

	2. potential_mismatch (severity "error"): two conductors that
	   electrically belong to the same potential (connected transitively
	   through shared terminals, following bridged terminal strips and
	   linked report elements the same way setConductorProperty() does)
	   but disagree on num, conductor_color, conductor_section, function,
	   bus or cable. QElectroTech's own setConductorProperty() always
	   writes every member of a potential identically, so any divergence
	   found here did not come from this API or the GUI's equivalent
	   action -- it came from hand-edited XML, a legacy file, or an
	   external tool, and it is a real defect: two wire numbers on what
	   is electrically one node is exactly the kind of thing a human
	   reading the schematic would get wrong from.

	What this deliberately does NOT check, because QElectroTech's own
	terminal data model does not carry the information a real check would
	need: pin electrical direction/power conflicts (no terminal in this
	model is marked input/output/power the way a KiCad pin is -- only
	Generic/Inner/Outer/No/Nc/Common, which describe contact role within
	one relay/switch, not signal direction), and short circuits between a
	contact's No and Nc terminals sharing a Common (would need per-
	contact-group semantics this does not attempt). Treat this as
	continuity/consistency checking, not full ERC.

	@param folioIndex a single folio, or -1 for the whole project
	@return a list of {kind, severity, folio, message, ...} objects;
	kind-specific keys: unconnected_terminal has element/elementLabel/
	terminal/terminalName, potential_mismatch has property/values
*/
QVariantList QetScriptApi::checkContinuity(int folioIndex)
{
	QVariantList findings;
	if (!m_project) return findings;
	const QList<Diagram *> diagrams = m_project->diagrams();
	if (folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.checkContinuity: folio %1 does not exist (%2 folio(s))")
			.arg(folioIndex).arg(diagrams.count()));
		return findings;
	}

	for (int f = 0; f < diagrams.count(); ++f) {
		if (folioIndex >= 0 && f != folioIndex) continue;
		DiagramContent content(diagrams.at(f), false);
		for (Element *elmt : std::as_const(content.m_elements)) {
			const QList<Terminal *> terminals = elmt->terminals();
			for (int ti = 0; ti < terminals.count(); ++ti) {
				Terminal *t = terminals.at(ti);
				if (!t->conductors().isEmpty()) continue;
					//A nozzle may be left free on purpose, as in the checks
				if (t->medium() != TerminalData::Electrical) continue;
				QVariantMap finding;
				finding.insert(QStringLiteral("kind"), QStringLiteral("unconnected_terminal"));
				finding.insert(QStringLiteral("severity"), QStringLiteral("info"));
				finding.insert(QStringLiteral("folio"), f);
				finding.insert(QStringLiteral("element"), elmt->uuid().toString());
				finding.insert(QStringLiteral("elementLabel"), elmt->actualLabel());
				finding.insert(QStringLiteral("terminal"), ti);
				finding.insert(QStringLiteral("terminalName"), t->name());
				finding.insert(QStringLiteral("message"),
					QStringLiteral("terminal %1 ('%2') of %3 has no conductor")
						.arg(ti).arg(t->name(), elmt->actualLabel()));
				findings << finding;
			}
		}
	}

	// "color"/"style" are the rendered pen -- what a person actually sees
	// as "this wire is blue" -- distinct from "conductor_color"
	// (ConductorProperties::m_wire_color), a separate free-text
	// documentation field that is typically empty and says nothing about
	// how the wire is drawn. A mismatch check that only covered the
	// documentation field would miss exactly the visible kind of
	// inconsistency a person would report (issue #974: the two halves of
	// one folio-link conductor drawn in different colours).
	static const QStringList checked_properties = {
		QStringLiteral("num"), QStringLiteral("color"), QStringLiteral("style"),
		QStringLiteral("conductor_color"), QStringLiteral("conductor_section"),
		QStringLiteral("function"), QStringLiteral("bus"), QStringLiteral("cable")};

	QSet<Conductor *> visited;
	for (int f = 0; f < diagrams.count(); ++f) {
		if (folioIndex >= 0 && f != folioIndex) continue;
		DiagramContent content(diagrams.at(f), false);
		const QList<Conductor *> all = content.conductors(DiagramContent::AnyConductor);
		for (Conductor *c : all) {
			if (visited.contains(c)) continue;
			QSet<Conductor *> potential = c->relatedPotentialConductors(true);
			potential << c;
			visited += potential;
			if (potential.count() < 2) continue;

			QHash<QString, QSet<QString>> distinct_values;
			for (Conductor *pc : std::as_const(potential)) {
				for (const QString &prop : checked_properties) {
						//A conductor held by a cable carries its core's label
						//(15W1:BN) in the cable field, written by CableManager:
						//one conductor, one core. Two conductors of a potential
						//running in two cables are the normal case, not a
						//divergence.
					if (prop == QLatin1String("cable")
							&& !pc->properties().m_cable_uuid.isNull()) {
						continue;
					}
						//Nor the section a core shows, which is its
						//cable's: the other wires of the potential have
						//their own or none
					if (prop == QLatin1String("conductor_section")
							&& pc->properties().m_section_from_cable) {
						continue;
					}
					distinct_values[prop].insert(conductorPropertyValue(pc->properties(), prop));
				}
			}
			for (const QString &prop : checked_properties) {
				if (distinct_values.value(prop).count() <= 1) continue;
				QStringList values(distinct_values.value(prop).begin(),
								   distinct_values.value(prop).end());
				values.sort();
				QVariantMap finding;
				finding.insert(QStringLiteral("kind"), QStringLiteral("potential_mismatch"));
				finding.insert(QStringLiteral("severity"), QStringLiteral("error"));
				finding.insert(QStringLiteral("folio"), f);
				finding.insert(QStringLiteral("property"), prop);
				finding.insert(QStringLiteral("values"), values);
				finding.insert(QStringLiteral("message"),
					QStringLiteral("conductors on the same electrical potential disagree "
								   "on %1: %2").arg(prop, values.join(QStringLiteral(", "))));
				findings << finding;
			}
		}
	}

	// report_link_mismatch (warning, not error): a next_report/
	// previous_report pair -- QElectroTech's folio-jump-arrow links,
	// e.g. "Folio suivant"/"Folio précédent" -- is meant to represent one
	// wire continuing across a folio boundary, but LinkElementCommand::
	// isLinkable() only ever checks type and freedom (see its own doc
	// comment), never conductor properties. Nothing in QElectroTech
	// copies one side's colour/style/num onto the other when the link is
	// made, or keeps them in sync afterwards, so this is a real,
	// unenforced gap rather than something a script or the GUI could
	// have broken -- hence "warning", not "error" the way
	// potential_mismatch is (which the app's own edits can never
	// produce, so any occurrence there is definitely external tampering).
	// Terminals are matched by index between the two linked elements: a
	// report pair is authored as matching symbols carrying the same set
	// of wires in the same declared order, the same convention terminal
	// indexing already follows everywhere else in this API.
	QSet<Element *> visited_report;
	for (int f = 0; f < diagrams.count(); ++f) {
		if (folioIndex >= 0 && f != folioIndex) continue;
		DiagramContent content(diagrams.at(f), false);
		for (Element *elmt : std::as_const(content.m_elements)) {
			if (elmt->linkType() != Element::NextReport
				&& elmt->linkType() != Element::PreviousReport) continue;
			if (visited_report.contains(elmt)) continue;

			const QList<Element *> linked = elmt->linkedElements();
			for (Element *other : linked) {
				if (visited_report.contains(other)) continue;
				visited_report << elmt << other;

				const QList<Terminal *> ta = elmt->terminals();
				const QList<Terminal *> tb = other->terminals();
				const int n = qMin(ta.count(), tb.count());
				auto *other_diagram = qobject_cast<Diagram *>(other->scene());
				const int other_folio = other_diagram ? diagrams.indexOf(other_diagram) : -1;

				for (int i = 0; i < n; ++i) {
					const QList<Conductor *> ca = ta.at(i)->conductors();
					const QList<Conductor *> cb = tb.at(i)->conductors();
					// ambiguous (>1) or unconnected (0) on either side:
					// nothing to meaningfully compare
					if (ca.count() != 1 || cb.count() != 1) continue;

					for (const QString &prop : checked_properties) {
						const QString va = conductorPropertyValue(ca.first()->properties(), prop);
						const QString vb = conductorPropertyValue(cb.first()->properties(), prop);
						if (va == vb) continue;
						QVariantMap finding;
						finding.insert(QStringLiteral("kind"), QStringLiteral("report_link_mismatch"));
						finding.insert(QStringLiteral("severity"), QStringLiteral("warning"));
						finding.insert(QStringLiteral("folio"), f);
						finding.insert(QStringLiteral("element"), elmt->uuid().toString());
						finding.insert(QStringLiteral("otherFolio"), other_folio);
						finding.insert(QStringLiteral("otherElement"), other->uuid().toString());
						finding.insert(QStringLiteral("terminal"), i);
						finding.insert(QStringLiteral("property"), prop);
						finding.insert(QStringLiteral("values"), QStringList{va, vb});
						finding.insert(QStringLiteral("message"),
							QStringLiteral("folio-link conductor disagrees on %1 across the "
										   "link: '%2' vs '%3'").arg(prop, va, vb));
						findings << finding;
					}
				}
			}
		}
	}

	return findings;
}

bool QetScriptApi::selectElement(const QString &elementUuid)
{
	if (!m_project) return false;
		//The folio the project database places it on, built; every folio
		//when it places it on none
	QList<Diagram *> folios;
	const QSet<QUuid> on = m_project->dataBase()->folioUuidsOfElements({QUuid(elementUuid)});
	for (Diagram *diagram : m_project->folios())
		if (on.contains(diagram->uuid())) folios << built(diagram);
	if (folios.isEmpty())
		folios = m_project->diagrams();
	for (Diagram *diagram : std::as_const(folios)) {
		DiagramContent content(diagram, false);
		for (Element *elmt : std::as_const(content.m_elements)) {
			if (elmt->uuid().toString() == elementUuid) {
				elmt->setSelected(true);
				return true;
			}
		}
	}
	return false;
}

QStringList QetScriptApi::selectedElements(int folioIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return list;
	for (QGraphicsItem *item : diagrams.at(folioIndex)->selectedItems()) {
		if (item->type() == Element::Type) {
			list << static_cast<Element *>(item)->uuid().toString();
		}
	}
	list.sort();
	return list;
}

void QetScriptApi::deselectAll(int folioIndex)
{
	if (!m_project) return;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return;
	diagrams.at(folioIndex)->clearSelection();
}

bool QetScriptApi::zoomFit()
{
	if (!m_view) return false;
	m_view->zoomFit();
	return true;
}

bool QetScriptApi::zoomToContent()
{
	if (!m_view) return false;
	m_view->zoomContent();
	return true;
}

bool QetScriptApi::zoomReset()
{
	if (!m_view) return false;
	m_view->zoomReset();
	return true;
}

/**
	@brief QetScriptApi::showMessage
	A modal QET::QetMessageBox::information() -- safe to call headless
	because non-interactive mode is already set for the whole process
	before any script runs (main.cpp), which is exactly the mechanism
	that keeps --export-* and --resave from hanging on a warning dialog.
	Interactively, a real person is there to see and dismiss it.
*/
void QetScriptApi::showMessage(const QString &text)
{
	if (m_live_log) {
		log(QStringLiteral("qet.showMessage: ") + text);
		return;
	}
	QET::QetMessageBox::information(nullptr, QObject::tr("Script"), text);
}
