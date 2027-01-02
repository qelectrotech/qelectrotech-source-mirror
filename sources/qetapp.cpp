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
#include "qetapp.h"

#include "configdialog.h"
#include "qet.h"
#include "ui/configpage/configpages.h"
#include "editor/ui/qetelementeditor.h"
#include "elementscollectioncache.h"
#include "factory/elementfactory.h"
#include "factory/elementpicturefactory.h"
#include "diagramview.h"
#include "projectview.h"
#include "qetdiagrameditor.h"
#include "qeticons.h"
#include "qetpalette.h"
#include "qetstyle.h"
#include "utils/qetutils.h"
#include "utils/configprofile.h"
#include "utils/qetsettings.h"
#include "dataBase/projectdatabase.h"
#include "qetmessagebox.h"
#include "qetproject.h"
#include "qtextorientationspinboxwidget.h"
#include "recentfiles.h"
#include "titleblock/qettemplateeditor.h"
#include "titleblock/templatescollection.h"
#include "titleblocktemplate.h"
#include "ui/aboutqetdialog.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "ui/configpage/shortcutsconfigpage.h"
#include "ui/configpage/gesturesconfigpage.h"
#include "ui/configpage/shortcutbarconfigpage.h"
#include "ui/configpage/toolbarsconfigpage.h"
#include "ui/configpage/toolbarcommandsconfigpage.h"
#include "ui/customizedialog.h"
#include "ui/workflowdialog.h"
#include "workflow/workflowpresets.h"
#include <QTabWidget>
#include <QFormLayout>
#include <QLineEdit>
#include "machine_info.h"
#include "TerminalStrip/ui/terminalstripeditorwindow.h"
#include "qetversion.h"
#ifdef QET_SPACEMOUSE_SUPPORT
#	include "spacemouse/spacemouselistener.h"
#	include "ui/configpage/spacemouseconfigpage.h"
#endif
#include "logging/qetlogger.h"
#include "logging/ui/diagnosticsreportdialog.h"

#include <cstdlib>
#include <iostream>
#define QUOTE(x) STRINGIFY(x)
#define STRINGIFY(x) #x
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLabel>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStyleFactory>
#include <QStyleHints>
#include <QVBoxLayout>
#ifdef BUILD_WITHOUT_KF
#	include "ui/nokde/kautosavefile.h"
#else
#	include <KAutoSaveFile>
#endif
#include "ui/backuprestoredialog.h"
#include "ui/dialogwaiting.h"

#include <algorithm>
#include <utility>

#ifdef QET_ALLOW_OVERRIDE_CED_OPTION
QString QETApp::m_overrided_common_elements_dir = QString();
#endif

#ifdef QET_ALLOW_OVERRIDE_CTBTD_OPTION
QString QETApp::common_tbt_dir_ = QString();
#endif

#ifdef QET_ALLOW_OVERRIDE_CD_OPTION
QString QETApp::config_dir = QString();
#endif

#ifdef QET_ALLOW_OVERRIDE_DD_OPTION
QString QETApp::data_dir = QString();
#endif

QString QETApp::lang_dir = QString();
TitleBlockTemplatesFilesCollection *QETApp::m_common_tbt_collection;
TitleBlockTemplatesFilesCollection *QETApp::m_company_tbt_collection;
TitleBlockTemplatesFilesCollection *QETApp::m_custom_tbt_collection;
ElementsCollectionCache *QETApp::collections_cache_ = nullptr;
QMap<uint, QETProject *> QETApp::registered_projects_ = QMap<uint, QETProject *>();
uint QETApp::next_project_id = 0;
RecentFiles *QETApp::m_projects_recent_files = nullptr;
RecentFiles *QETApp::m_elements_recent_files = nullptr;
TitleBlockTemplate *QETApp::default_titleblock_template_ = nullptr;

QString QETApp::m_common_element_dir = QString();
bool QETApp::m_common_element_dir_is_set = false;

QString QETApp::m_company_element_dir = QString();
bool QETApp::m_company_element_dir_is_set = false;

QString QETApp::m_custom_element_dir = QString();
bool QETApp::m_custom_element_dir_is_set = false;

QString QETApp::m_user_company_tbt_dir = QString();

QString QETApp::m_user_custom_tbt_dir = QString();

QString QETApp::m_user_macros_dir = QString();

QETApp *QETApp::m_qetapp = nullptr;


/**
	@brief QETApp::QETApp
*/
QETApp::QETApp() :
	m_splash_screen(nullptr),
	non_interactive_execution_(false)
{
	m_qetapp = this;
	parseArguments();
	if (non_interactive_execution_) {
		std::exit(EXIT_SUCCESS);
	}
	initConfiguration();
	initLanguage();
	initIconTheme();
	QET::Icons::initIcons();
	initFonts();
	initStyle();
	QET::loadCustomColors();
	initSplashScreen();
	initSystemTray();

	connect(&signal_map, &QSignalMapper::mappedObject, this, [this](QObject *object) { invertMainWindowVisibility(qobject_cast<QWidget *>(object)); });

	qApp->setQuitOnLastWindowClosed(false);
	connect(qApp, &QApplication::lastWindowClosed,
		this, &QETApp::checkRemainingWindows);

	setSplashScreenStep(
		tr("Loading... Initializing the elements collection cache",
		   "splash screen caption"));
	if (!collections_cache_) {
	QString cache_path = QETApp::dataDir() + "/elements_cache.sqlite";

		collections_cache_ = new ElementsCollectionCache(cache_path, this);
		collections_cache_->setLocale(langFromSetting());
	}

	if (qet_arguments_.files().isEmpty())
	{
		setSplashScreenStep(tr("Loading... Sheets editor",
					   "splash screen caption"));
		new QETDiagramEditor();
	} else
	{
		setSplashScreenStep(tr("Loading... Opening files",
					   "splash screen caption"));
		openFiles(qet_arguments_);
	}

	buildSystemTrayMenu();
	if (m_splash_screen) {
		m_splash_screen -> hide();
	}
    
#ifdef QET_SPACEMOUSE_SUPPORT
		//Always safe to construct: it silently does nothing when spacenavd
		//isn't running or no device is attached, which is the common case
		//even in a build with this feature compiled in. See
		//SpaceMouseListener's class comment.
	m_space_mouse_listener = new SpaceMouseListener(this);
#endif

		//Deferred so this constructor returns before the prompts appear.
		//checkBackupFiles() opens modal dialogs, and main() still has work to
		//do once we return -- in particular connecting
		//SingleApplication::receivedMessage to receiveMessage(). While those
		//prompts were up that connection did not exist yet, so a file handed
		//to the already-running instance during start-up was accepted by the
		//socket and then dropped on the floor.
		//The projects of the last session are reopened after that prompt,
		//so the recovery files of a crash are still offered for them.
	const bool reopen = qet_arguments_.files().isEmpty();
		//Nor when another instance handed over a file meanwhile (a file
		//opened twice while the first start is still busy).
	QMetaObject::invokeMethod(this, [this, reopen]() {
		checkBackupFiles();
		if (reopen && !m_files_received)
			reopenLastProjects();
	}, Qt::QueuedConnection);
}

/**
	@brief QETApp::reopenLastProjects
	When the setting is on, open again the projects that were open when
	QElectroTech was last left (@see QETDiagramEditor::closeEvent), each
	on the folio it showed then. A project already open, from a recovery
	file for instance, is not opened twice; one that no longer exists is
	skipped without a word.
*/
void QETApp::reopenLastProjects()
{
	QSettings settings;
	if (!settings.value(QStringLiteral("projects/reopen_at_start"), false).toBool())
		return;
	QStringList files;
	for (const QString &file : settings.value(QStringLiteral("projects/open_at_quit")).toStringList())
		if (QFileInfo::exists(file) && !diagramEditorForFile(file))
			files << file;
	if (files.isEmpty())
		return;
	QETDiagramEditor *editor = diagramEditors().isEmpty() ? new QETDiagramEditor()
							      : diagramEditors().first();
	const QVariantMap folio_at_quit = settings.value(QStringLiteral("projects/folio_at_quit")).toMap();
	for (const QString &file : std::as_const(files)) {
		if (!editor->openAndAddProject(file, false))
			continue;
			//Show again the folio it showed when it was left
		ProjectView *project_view = nullptr;
		for (ProjectView *view : editor->openedProjects())
			if (view->project()->filePath() == file)
				project_view = view;
		if (!project_view || !folio_at_quit.contains(file))
			continue;
		const QList<Diagram *> folios = project_view->project()->folios();
		const int index = folio_at_quit.value(file).toInt();
		if (index >= 0 && index < folios.size())
			project_view->showDiagram(folios.at(index));
	}
}

/**
	@brief QETApp::~QETApp
*/
QETApp::~QETApp()
{
	QET::saveCustomColors();
	m_elements_recent_files->save();
	m_projects_recent_files->save();

	delete m_splash_screen;
	delete m_elements_recent_files;
	delete m_projects_recent_files;
	delete m_qsti;

	if (m_custom_tbt_collection)
		delete m_custom_tbt_collection;
	if (m_company_tbt_collection)
		delete m_company_tbt_collection;
	if (m_common_tbt_collection)
		delete m_common_tbt_collection;

	ElementFactory::dropInstance();
	ElementPictureFactory::dropInstance();
	MachineInfo::dropInstance();
	TerminalStripEditorWindow::dropInstance();
}


/**
	@brief QETApp::instance
	\~ @return the instance of the QETApp
	\~French l'instance de la QETApp
*/
QETApp *QETApp::instance()
{
	return m_qetapp;
}

/**
	@brief QETApp::loadedQetTranslationFile
	@return path of the QET .qm file actually loaded, empty if none
	(diagnostic helper for the startup log, see MachineInfo)
*/
QString QETApp::loadedQetTranslationFile()
{
	return m_qetapp ? m_qetapp->qetTranslator.filePath() : QString();
}

/**
	@brief QETApp::loadedQtTranslationFile
	@return path of the Qt .qm file actually loaded, empty if none
	(diagnostic helper for the startup log, see MachineInfo)
*/
QString QETApp::loadedQtTranslationFile()
{
	return m_qetapp ? m_qetapp->qtTranslator.filePath() : QString();
}

/**
	@brief QETApp::setLanguage
	Change the language used by the application.
	\~French Change le langage utilise par l'application.
	\~ @param desired_language :
	wanted language
	\~French langage voulu
*/
void QETApp::setLanguage(const QString &desired_language) {
	QString languages_path = languagesPath();
	
	m_interface_language = desired_language;

	// load Qt library translations
	QString qt_l10n_path = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
	if (!qtTranslator.load("qt_" + desired_language, qt_l10n_path))
	{
		qWarning() << "failed to load"
				   << "qt_" + desired_language << qt_l10n_path << "("
				   << __FILE__ << __LINE__ << __FUNCTION__ << ")";
		if(!qtTranslator.load("qt_" + desired_language, languages_path))
			qWarning() << "failed to load"
					   << "qt_" + desired_language << languages_path << "("
					   << __FILE__ << __LINE__ << __FUNCTION__ << ")";
	}
	qApp->installTranslator(&qtTranslator);

	// load translations for the QET application
	// charge les traductions pour l'application QET
	// desired_language may be a full locale such as "pt_BR": try that exact
	// translation, then the base language ("pt"), then fall back to English.
	// English is the application's source language: qet_en only adds the
	// plural forms, and French is a translation like any other.
	// A .qm compiled from an untranslated .ts (0% done) loads "successfully"
	// but is empty: treat it as missing, so the user falls back to English
	// instead of silently getting the untranslated source strings.
	const QString base_language = desired_language.section('_', 0, 0);
	auto loadQet = [this, &languages_path](const QString &name) {
		return qetTranslator.load(name, languages_path)
			&& !qetTranslator.isEmpty();
	};
	bool loaded = loadQet("qet_" + desired_language);
	if (!loaded && base_language != desired_language)
		loaded = loadQet("qet_" + base_language);
	if (!loaded) {
		// use of the English version by default
		// utilisation de la version anglaise par defaut
		if(!loadQet("qet_en"))
			qWarning() << "failed to load"
					   << "qet_en" << languages_path << "(" << __FILE__
					   << __LINE__ << __FUNCTION__ << ")";
	}
	qApp->installTranslator(&qetTranslator);

	QString ltr_special_string = tr(
		"LTR",
		"Translate this string to RTL if you are translating \
		 to a Right-to-Left language, else translate to LTR"
	);
	if (ltr_special_string == "RTL") switchLayout(Qt::RightToLeft);
}

/**
	@brief QETApp::langFromSetting
	@return the langage found in setting file
	if nothing was found return the system local.
*/
QString QETApp::langFromSetting()
{
		//Read once, as before. The elements collection asks for it from its
		//loading threads (NamesList::name()), which may make the first call
		//all at once: a static is filled by one thread, the others wait.
	static const QString system_language = []()
	{
		QSettings settings;
		QString language = settings.value("lang", "system").toString();
		if ((language == "system") || (language == QString())) {
			// Keep the full locale (e.g. "pt_BR"), not just the base language
			// ("pt"): QET ships regional translations (pt_BR, nl_BE, nl_NL) and
			// truncating here loaded the wrong one. setLanguage() falls back to
			// the base language when no regional translation exists.
			language = QLocale::system().name();
		}
		return language;
	}();

	return system_language;
}
/**
	Switches the application to the provided layout.
*/
void QETApp::switchLayout(Qt::LayoutDirection direction) {
	qApp->setLayoutDirection(direction);
}

/**
	@brief QETApp::systray
	Manages QSystemTrayIcon related events
	\~French Gere les evenements relatifs au QSystemTrayIcon
	\~ @param reason :
	reason an integer representing the event on the systray
	\~French reason un entier representant l'evenement survenu sur le systray
*/
void QETApp::systray(QSystemTrayIcon::ActivationReason reason) {
	if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
	switch(reason) {
		case QSystemTrayIcon::Context:
			// menu display
			// affichage du menu
			buildSystemTrayMenu();
			m_qsti -> contextMenu() -> show();
			break;
		case QSystemTrayIcon::DoubleClick:
		case QSystemTrayIcon::Trigger:
			// reduce or restore the application
			// reduction ou restauration de l'application
			fetchWindowStats(
						diagramEditors(),
						elementEditors(),
						titleBlockTemplateEditors());
			if (every_editor_reduced)
				restoreEveryEditor();
			else
				reduceEveryEditor();
			break;
		case QSystemTrayIcon::Unknown:
		default:
			// do nothing
			// ne rien faire
		break;
	}
}

/**
	@brief QETApp::reduceEveryEditor
	Minimizes all application windows in the systray
	\~French Reduit toutes les fenetres de l'application dans le systray
*/
void QETApp::reduceEveryEditor()
{
	reduceDiagramEditors();
	reduceElementEditors();
	reduceTitleBlockTemplateEditors();
	every_editor_reduced = true;
}

/**
	@brief QETApp::restoreEveryEditor
	Restores all application windows in the systray
	\~French Restaure toutes les fenetres de l'application dans le systray
*/
void QETApp::restoreEveryEditor()
{
	restoreDiagramEditors();
	restoreElementEditors();
	restoreTitleBlockTemplateEditors();
	every_editor_reduced = false;
}

/**
	@brief QETApp::reduceDiagramEditors
	Minimize all schema editors in the systray
	\~French Reduit tous les editeurs de schemas dans le systray
*/
void QETApp::reduceDiagramEditors()
{
	setMainWindowsVisible<QETDiagramEditor>(false);
}

/**
	@brief QETApp::restoreDiagramEditors
	Restore all schema editors in the systray
	\~French Restaure tous les editeurs de schemas dans le systray
*/
void QETApp::restoreDiagramEditors()
{
	setMainWindowsVisible<QETDiagramEditor>(true);
}


/**
	@brief QETApp::reduceElementEditors
	Minimize all element editors in systray
	\~French Reduit tous les editeurs d'element dans le systray
*/
void QETApp::reduceElementEditors()
{
	setMainWindowsVisible<QETElementEditor>(false);
}

/**
	@brief QETApp::restoreElementEditors
	Restore all element editors in the systray
	\~French Restaure tous les editeurs d'element dans le systray
*/
void QETApp::restoreElementEditors()
{
	setMainWindowsVisible<QETElementEditor>(true);
}

/**
	@brief QETApp::reduceTitleBlockTemplateEditors
	Reduce all known template editors
*/
void QETApp::reduceTitleBlockTemplateEditors()
{
	setMainWindowsVisible<QETTitleBlockTemplateEditor>(false);
}

/**
	@brief QETApp::restoreTitleBlockTemplateEditors
	Restore all known template editors
*/
void QETApp::restoreTitleBlockTemplateEditors()
{
	setMainWindowsVisible<QETTitleBlockTemplateEditor>(true);
}

/**
	@brief QETApp::newDiagramEditor
	launches a new schema editor
	\~French lance un nouvel editeur de schemas
*/
void QETApp::newDiagramEditor()
{
	new QETDiagramEditor();
}

/**
	@brief QETApp::newElementEditor
	launches a new element editor
	\~French lance un nouvel editeur d'element
*/
void QETApp::newElementEditor()
{
	new QETElementEditor();
}

/**
	@brief QETApp::collectionCache
	@return the collection cache provided by the application itself.
*/
ElementsCollectionCache *QETApp::collectionCache()
{
	return(collections_cache_);
}

/**
	@brief QETApp::commonTitleBlockTemplatesCollection
	@return the common title block templates collection,
	i.e. the one provided by QElecrotTech
*/
TitleBlockTemplatesFilesCollection *QETApp::commonTitleBlockTemplatesCollection()
{
	if (!m_common_tbt_collection) {
		m_common_tbt_collection =
				new TitleBlockTemplatesFilesCollection(
					QETApp::commonTitleBlockTemplatesDir());
		m_common_tbt_collection -> setTitle(
					tr("QET title blocks",
					   "title of the title block templates \
					collection provided by QElectroTech"));
		m_common_tbt_collection -> setProtocol(QETAPP_COMMON_TBT_PROTOCOL);
		m_common_tbt_collection -> setCollection(QET::QetCollection::Common);
	}
	return(m_common_tbt_collection);
}

/**
	@brief QETApp::companyTitleBlockTemplatesCollection
	@return the company's title block templates collection,
	i.e. the one managed by the admin
*/
TitleBlockTemplatesFilesCollection *QETApp::companyTitleBlockTemplatesCollection()
{
	if (!m_company_tbt_collection) {
		m_company_tbt_collection =
				new TitleBlockTemplatesFilesCollection(
					QETApp::companyTitleBlockTemplatesDir());
		m_company_tbt_collection -> setTitle(
					tr("Company title-blocks",
					   "title of the company's \
					title block templates collection"));
		m_company_tbt_collection -> setProtocol(QETAPP_COMPANY_TBT_PROTOCOL);
		m_company_tbt_collection -> setCollection(QET::QetCollection::Company);
	}
	return(m_company_tbt_collection);
}

/**
	@brief QETApp::customTitleBlockTemplatesCollection
	@return the custom title block templates collection,
	i.e. the one managed by the end user
*/
TitleBlockTemplatesFilesCollection *QETApp::customTitleBlockTemplatesCollection()
{
	if (!m_custom_tbt_collection) {
		m_custom_tbt_collection =
				new TitleBlockTemplatesFilesCollection(
					QETApp::customTitleBlockTemplatesDir());
		m_custom_tbt_collection -> setTitle(tr("User title blocks",
							   "title of the user's \
					title block templates collection"));
		m_custom_tbt_collection -> setProtocol(QETAPP_CUSTOM_TBT_PROTOCOL);
		m_custom_tbt_collection -> setCollection(QET::QetCollection::Custom);
	}
	return(m_custom_tbt_collection);
}

/**
	@brief QETApp::availableTitleBlockTemplatesCollections
	@return the list of all available title block templates collections,
	beginning with the common and custom ones, plus the projects-embedded ones.
*/
QList<TitleBlockTemplatesCollection *> QETApp::availableTitleBlockTemplatesCollections()
{
	QList<TitleBlockTemplatesCollection *> collections_list;

	collections_list << commonTitleBlockTemplatesCollection();
	collections_list << companyTitleBlockTemplatesCollection();
	collections_list << customTitleBlockTemplatesCollection();

	foreach(QETProject *opened_project, registered_projects_) {
		collections_list << opened_project -> embeddedTitleBlockTemplatesCollection();
	}

	return(collections_list);
}

/**
	@brief QETApp::titleBlockTemplatesCollection
	@param protocol Protocol string
	@return the templates collection matching the provided protocol,
	or 0 if none could be found
*/
TitleBlockTemplatesCollection *QETApp::titleBlockTemplatesCollection(
		const QString &protocol) {
	if (protocol == QETAPP_COMMON_TBT_PROTOCOL) {
		return(m_common_tbt_collection);
	} else if (protocol == QETAPP_COMPANY_TBT_PROTOCOL) {
		return(m_company_tbt_collection);
	} else if (protocol == QETAPP_CUSTOM_TBT_PROTOCOL) {
		return(m_custom_tbt_collection);
	} else {
		QETProject *project = QETApp::projectFromString(protocol);
		if (project) {
			return(project -> embeddedTitleBlockTemplatesCollection());
		}
	}
	return(nullptr);
}

/**
	@brief resolveConfiguredDataPath
	Resolve a data directory baked in at compile time.

	An absolute path is returned unchanged. A relative one used to be
	interpreted against the process working directory, which is only correct
	when QET is started from its own installation folder: opening a document
	from a file manager sets the working directory to the document's folder,
	so the data was not found there. Resolve it against the executable
	instead, trying the folder next to the binary and then its parent -- some
	packagings put the binary in a "bin" subfolder with the data beside it
	(see issue #86).

	The working-directory interpretation is still attempted first, so any
	setup that relied on it keeps working.

	\~French Resout un dossier de donnees fixe a la compilation.
	@param configured : the compile-time path
	@return an existing directory if one is found, @a configured otherwise
*/
static QString resolveConfiguredDataPath(const QString &configured)
{
	if (configured.isEmpty() || QDir::isAbsolutePath(configured)) {
		return(configured);
	}
	if (QDir(configured).exists()) {
		return(configured);
	}

	const QString bin_dir = QCoreApplication::applicationDirPath();
	const QStringList candidates = {
		QDir::cleanPath(bin_dir + "/" + configured) + "/",
		QDir::cleanPath(bin_dir + "/../" + configured) + "/"
	};
	for (const QString &candidate : candidates) {
		if (QDir(candidate).exists()) {
			return(candidate);
		}
	}
	return(configured);
}

/**
	@brief QETApp::commonElementsDir
	@return the dir path of the common elements collection.
*/
QString QETApp::commonElementsDir()
{
	if (m_common_element_dir_is_set)
	{
		return m_common_element_dir;
	}
	else
	{
		m_common_element_dir_is_set = true;

#ifdef QET_ALLOW_OVERRIDE_CED_OPTION
			//A folder given on the command line, for this run, comes
			//before the one saved in the settings.
		if (m_overrided_common_elements_dir != QString()) {
			m_common_element_dir = m_overrided_common_elements_dir;
			return(m_common_element_dir);
		}
#endif

			//Check if user define a custom path
			//for the common collection
		QSettings settings;
		QString path = settings.value(
						   "elements-collections/common-collection-path",
						   "default").toString();
		if (path != "default" && !path.isEmpty())
		{
			QDir dir(path);
			if (dir.exists())
			{
				m_common_element_dir = path;
				return m_common_element_dir;
			}
		}

#ifndef QET_COMMON_COLLECTION_PATH
		/* in the absence of a compilation option,
		 *  we use the elements folder, located next to the executable binary
		 */
		m_common_element_dir = QCoreApplication::applicationDirPath() + "/elements";
		return m_common_element_dir;
#else
#ifndef QET_COMMON_COLLECTION_PATH_RELATIVE_TO_BINARY_PATH
		/* the compilation option represents a classic absolute
		 *  or relative path
		 */
		m_common_element_dir =
				resolveConfiguredDataPath(QUOTE(QET_COMMON_COLLECTION_PATH));
		return m_common_element_dir;
#else
		/* the compilation option represents a path
			 *  relative to the folder containing the executable binary
			 */
		m_common_element_dir = QCoreApplication::applicationDirPath()
							   + "/"
							   + QUOTE(QET_COMMON_COLLECTION_PATH);
		return m_common_element_dir;
#endif
#endif
	}
}

/**
	@brief QETApp::customElementsDir
	@return the dir path of user elements collection appended with a
	"/" separator
*/
QString QETApp::customElementsDir()
{
	if (m_custom_element_dir_is_set)
	{
		return m_custom_element_dir;
	}
	else
	{
		m_custom_element_dir_is_set = true;

		QSettings settings;
		QString path = settings.value(
						   "elements-collections/custom-collection-path",
						   "default").toString();
		if (path != "default" && !path.isEmpty())
		{
			QDir dir(path);
			if (dir.exists())
			{
				m_custom_element_dir = path;
				if(!m_custom_element_dir.endsWith("/")) {
					m_custom_element_dir.append("/");
				}
				return m_custom_element_dir;
			}
		}

		m_custom_element_dir = dataDir() + "/elements/";
		return m_custom_element_dir;
	}
}

/**
	@brief QETApp::companyElementsDir
	@return the dir path of company elements collection appended with a
	"/" separator
*/
QString QETApp::companyElementsDir()
{
	if (m_company_element_dir_is_set)
	{
		return m_company_element_dir;
	}
	else
	{
		m_company_element_dir_is_set = true;

		QSettings settings;
		QString path = settings.value(
						   "elements-collections/company-collection-path",
						   "default").toString();
		if (path != "default" && !path.isEmpty())
		{
			QDir dir(path);
			if (dir.exists())
			{
				m_company_element_dir = path;
				if(!m_company_element_dir.endsWith("/")) {
					m_company_element_dir.append("/");
				}
				return m_company_element_dir;
			}
		}

		m_company_element_dir = dataDir() + "/elements-company/";
		return m_company_element_dir;
	}
}

/**
	@brief QETApp::commonElementsDirN
	like QString QETApp::commonElementsDir but without "/" at the end
	@return QString path
*/
QString QETApp::commonElementsDirN()
{
	QString path = commonElementsDir();
	if (path.endsWith("/")) path.remove(path.length()-1, 1);
	return path;
}

/**
	@brief QETApp::companyElementsDirN
	like QString QETApp::companyElementsDir but without "/" at the end
	@return QString path
*/
QString QETApp::companyElementsDirN()
{
	QString path = companyElementsDir();
	if (path.endsWith("/")) path.remove(path.length()-1, 1);
	return path;
}

/**
	@brief QETApp::customElementsDirN
	like QString QETApp::customElementsDir but without "/" at the end
	@return QString path
*/
QString QETApp::customElementsDirN()
{
	QString path = customElementsDir();
	if (path.endsWith("/")) path.remove(path.length()-1, 1);
	return path;
}

/**
 * @brief QETApp::resetCollectionsPath
 * Reset the path of the user and common element collection
 * and also the user titleblock path.
 * Use this function when one of these three path change.
 */
void QETApp::resetCollectionsPath()
{
	m_common_element_dir.clear();
	m_common_element_dir_is_set = false;

	m_company_element_dir.clear();
	m_company_element_dir_is_set = false;

	m_custom_element_dir.clear();
	m_custom_element_dir_is_set = false;

	m_user_company_tbt_dir.clear();

	m_user_custom_tbt_dir.clear();

	m_user_macros_dir.clear();
}

/**
	@brief QETApp::commonTitleBlockTemplatesDir
	@return the path of the directory containing the common title block
	templates collection.
*/
QString QETApp::commonTitleBlockTemplatesDir()
{
#ifdef QET_ALLOW_OVERRIDE_CTBTD_OPTION
	if (common_tbt_dir_ != QString()) return(common_tbt_dir_);
#endif
#ifndef QET_COMMON_TBT_PATH
	/* without any compile-time option,
	 *  use the "titleblocks" directory next to the executable binary
	 */
	return(QCoreApplication::applicationDirPath() + "/titleblocks/");
#else
	/* QET_COMMON_COLLECTION_PATH_RELATIVE_TO_BINARY_PATH used to decide
	 *  this path too, so it still does
	 */
	#if !defined(QET_COMMON_TBT_PATH_RELATIVE_TO_BINARY_PATH) \
		&& !defined(QET_COMMON_COLLECTION_PATH_RELATIVE_TO_BINARY_PATH)
		// the compile-time option represents a usual path
		// (be it absolute or relative)
		return(resolveConfiguredDataPath(QUOTE(QET_COMMON_TBT_PATH)));
	#else
		/* the compile-time option represents a path relative
		 * to the directory that contains the executable binary
		 */
		return(QCoreApplication::applicationDirPath()
			   + "/" + QUOTE(QET_COMMON_TBT_PATH));
	#endif
#endif
}

/**
	@brief QETApp::companyTitleBlockTemplatesDir
	@return the path of the directory containing the company title block
	templates collection.
*/
QString QETApp::companyTitleBlockTemplatesDir()
{
		if (m_user_company_tbt_dir.isEmpty())
	{
			QSettings settings;
			QString path = settings.value(
						"elements-collections/company-tbt-path",
						"default").toString();
			if (path != "default" && !path.isEmpty())
			{
				QDir dir(path);
				if (dir.exists())
				{
					m_user_company_tbt_dir = path;
					return m_user_company_tbt_dir;
				}
			}
		else {
			m_user_company_tbt_dir = "default";
		}
	}
	else if (m_user_company_tbt_dir != "default") {
		return m_user_company_tbt_dir;
	}

	return(dataDir() + "/titleblocks-company/");
}

/**
	@brief QETApp::customTitleBlockTemplatesDir
	@return the path of the directory containing the custom title block
	templates collection.
*/
QString QETApp::customTitleBlockTemplatesDir()
{
		if (m_user_custom_tbt_dir.isEmpty())
	{
			QSettings settings;
			QString path = settings.value(
						"elements-collections/custom-tbt-path",
						"default").toString();
			if (path != "default" && !path.isEmpty())
			{
				QDir dir(path);
				if (dir.exists())
				{
					m_user_custom_tbt_dir = path;
					return m_user_custom_tbt_dir;
				}
			}
		else {
			m_user_custom_tbt_dir = "default";
		}
	}
	else if (m_user_custom_tbt_dir != "default") {
		return m_user_custom_tbt_dir;
	}

	return(dataDir() + "/titleblocks/");
}

/**
	@brief QETApp::commonProjectTemplatesDir
	@return the folder of the project templates QElectroTech ships, beside
	the title block templates (empty if the packaging does not ship any)
*/
QString QETApp::commonProjectTemplatesDir()
{
	return QDir::cleanPath(commonTitleBlockTemplatesDir() + QStringLiteral("/../templates"));
}

/**
	@brief QETApp::customProjectTemplatesDir
	@return the folder of the user's own project templates
*/
QString QETApp::customProjectTemplatesDir()
{
	return dataDir() + QStringLiteral("/templates");
}

/**
	@brief QETApp::projectTemplateFolders
	@return the folders project templates are looked for in: those
	QElectroTech ships, the user's own, and the shared folder set by the
	"project-templates/shared-path" setting, for templates a team keeps on
	a shared drive (#852)
*/
QList<ProjectTemplates::Folder> QETApp::projectTemplateFolders()
{
	QList<ProjectTemplates::Folder> folders;
	folders << ProjectTemplates::Folder{tr("QElectroTech"), commonProjectTemplatesDir()};
	folders << ProjectTemplates::Folder{tr("My templates"), customProjectTemplatesDir()};
	const QString shared = QSettings().value(QStringLiteral("project-templates/shared-path")).toString();
	if (!shared.isEmpty())
		folders << ProjectTemplates::Folder{tr("Shared"), shared};
	return folders;
}

/**
 * @brief QETApp::userMacrosDir
 * @return the path of the directory containing the user macros collection.
 */
QString QETApp::userMacrosDir()
{
	if (m_user_macros_dir.isEmpty())
	{
		QSettings settings;
		QString path = settings.value(
			"elements-collections/macros-path",
			"default").toString();
			if (path != "default" && !path.isEmpty())
			{
				QDir dir(path);
				if (dir.exists())
				{
					m_user_macros_dir = path;
					return m_user_macros_dir;
				}
			}
			else {
				m_user_macros_dir = "default";
			}
	}
	else if (m_user_macros_dir != "default") {
		return m_user_macros_dir;
	}

	return(dataDir() + "/macros/");
}

/**
	@brief QETApp::configDir
	Return the QET configuration folder, i.e. the path to the folder in
	which QET will read configuration and customization information
	specific to the current user. This file is generally
	C:/Users/<USER>/AppData/Local/<APPNAME>
	on Windows and
	~/.config/<APPNAME>
	under UNIX-like systems.
	\~French Renvoie le dossier de configuration de QET,
	c-a-d le chemin du dossier dans lequel QET lira les informations
	de configuration et de personnalisation propres a l'utilisateur courant.
	Ce dossier est generalement
	C:/Users/<USER>/AppData/Local/<APPNAME>
	sous Windows et
	~/.config/<APPNAME>
	sous les systemes type UNIX.
	\~ @return The path of the QElectroTech configuration folder
	\~French Le chemin du dossier de configuration de QElectroTech
*/
QString QETApp::configDir()
{
#ifdef QET_ALLOW_OVERRIDE_CD_OPTION
	if (config_dir != QString()) return(config_dir);
#endif
	// C++11 static-local init runs exactly once across all threads — safe to
	// call from QtConcurrent background threads (QStandardPaths is not).
	static const QString configdir = []() {
		QString d = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
		while (d.endsWith('/')) d.chop(1);
		return d;
	}();
	return configdir;
}

/**
	@brief QETApp::dataDir
	Return the QET data folder, i.e. the path to the folder in
	which QET will save log-files and elements-cache and where
	to find user-collections and user-titleblocks by default
	specific to the current user. This directory is generally
	C:/Users/<USER>/AppData/Roaming/<APPNAME>
	on Windows and
	~/.local/share/<APPNAME>
	under UNIX-like systems.
	\~ @return The path of the QElectroTech data-folder
*/
QString QETApp::dataDir()
{
#ifdef QET_ALLOW_OVERRIDE_DD_OPTION
	if (data_dir != QString()) return(data_dir);
#endif
	// C++11 static-local init runs exactly once across all threads — safe to
	// call from QtConcurrent background threads (QStandardPaths is not).
	static const QString datadir = []() {
		QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
		while (d.endsWith('/')) d.chop(1);
		return d;
	}();
	return datadir;
}

/**
	@brief QETApp::documentDir
	Return the standard-folder where to save users documents
	This directory is generally
	C:/Users/<USER>/Documents
	on Windows and
	~/Documents
	under UNIX-like systems.
	\~ @return The path of users document-folder
*/
QString QETApp::documentDir()
{
	QString docdir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
	while (docdir.endsWith('/')) {
		docdir.remove(docdir.length()-1, 1);
	}
	return docdir;
}

/**
	@brief QETApp::pictureDir
	Returns the standard-folder of users pictures
	This directory is generally
	C:/Users/<USER>/Pictures
	on Windows and
	~/Pictures
	under UNIX-like systems.
	\~ @return The path of users picture-folder
*/
QString QETApp::pictureDir()
{
	QString picturedir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
	while (picturedir.endsWith('/')) {
		picturedir.remove(picturedir.length()-1, 1);
	}
	return picturedir;
}

namespace {
	/**
		Where the dialog of @p which kind starts: the folder its last
		file was picked from while the "remember the last folder" setting
		is on and that folder still exists, @p fallback otherwise.
		\~ @return The path of the directory to start the dialog in
	*/
	QString lastDirFor(QetSettings::FileDialog which, const QString &fallback)
	{
		const QString stored = QetSettings::lastDir(which);
		if (!stored.isEmpty() && QDir(stored).exists()) {
			return stored;
		}
		return fallback;
	}

	/**
		Record the folder @p path was picked from, so the next dialog of
		@p which kind starts there. Nothing is recorded while the
		"remember the last folder" setting is off, so a user who never
		turned it on has no path of theirs in the settings file.
		@param path File or folder the user picked
	*/
	void rememberDirFor(QetSettings::FileDialog which, const QString &path)
	{
		const QFileInfo info(path);
		QetSettings::setLastDir(which, info.isDir() ? QDir(path).absolutePath() : info.absolutePath());
	}
}

/**
	@brief QETApp::lastPictureDir
	Where the dialog that asks for a picture starts: the folder the last
	picture was picked from while the "remember the last folder" setting
	is on, the pictures folder otherwise.
	\~ @return The path of the directory to start the picture dialog in
*/
QString QETApp::lastPictureDir()
{
	return lastDirFor(QetSettings::FileDialog::Picture, pictureDir());
}

/**
	@brief QETApp::lastPdfDir
	Where the dialog that asks for a PDF starts: the folder the last PDF
	was picked from while the "remember the last folder" setting is on,
	the documents folder otherwise.
	\~ @return The path of the directory to start the PDF dialog in
*/
QString QETApp::lastPdfDir()
{
	return lastDirFor(QetSettings::FileDialog::Pdf, documentDir());
}

/**
	@brief QETApp::lastFileDir
	Where a dialog that asks for any other file starts: the folder the
	last such file was picked from while the "remember the last folder"
	setting is on, @p fallback otherwise -- the folder the caller
	started in before, so that turning the setting off leaves every
	dialog exactly where it was.
	@param fallback Directory to start in when nothing was picked yet
	\~ @return The path of the directory to start the dialog in
*/
QString QETApp::lastFileDir(const QString &fallback)
{
	return lastDirFor(QetSettings::FileDialog::File, fallback);
}

/**
	@brief QETApp::rememberPictureDir
	Record the folder a picture was picked from, so the next picture
	dialog starts there. Nothing is recorded while the "remember the
	last folder" setting is off.
	@param file_path Path of the file the user picked
*/
void QETApp::rememberPictureDir(const QString &file_path)
{
	rememberDirFor(QetSettings::FileDialog::Picture, file_path);
}

/**
	@brief QETApp::rememberPdfDir
	Record the folder a PDF was picked from, so the next PDF dialog
	starts there. Nothing is recorded while the "remember the last
	folder" setting is off.
	@param file_path Path of the file the user picked
*/
void QETApp::rememberPdfDir(const QString &file_path)
{
	rememberDirFor(QetSettings::FileDialog::Pdf, file_path);
}

/**
	@brief QETApp::rememberFileDir
	Record the folder a file or a folder was picked from, so the next
	dialog asking for one starts there. Nothing is recorded while the
	"remember the last folder" setting is off.
	@param path File or folder the user picked
*/
void QETApp::rememberFileDir(const QString &path)
{
	rememberDirFor(QetSettings::FileDialog::File, path);
}

/**
	@brief QETApp::realPath
	Allows you to know the absolute path of the * .elmt file
	corresponding to a symbolic path
	(of the type custom: // tools_pervers / sado_maso / contact_bizarre)
	\~French Permet de connaitre le chemin absolu du fichier *.elmt
	correspondant a un chemin symbolique
	(du type custom://outils_pervers/sado_maso/contact_bizarre)
	\~ @param sym_path
	Character string representing the absolute path of the file
	\~French Chaine de caracteres representant le chemin absolu du fichier
	\~ @return An empty string in case of error or the absolute path
	of the * .elmt file.
	\~French Une chaine de caracteres vide en cas d'erreur ou
	le chemin absolu du fichier *.elmt.
*/
QString QETApp::realPath(const QString &sym_path) {
	QString directory;
	if (sym_path.startsWith("common://")) {
		directory = commonElementsDir();
	} else if (sym_path.startsWith("company://")) {
		directory = companyElementsDir();
	} else if (sym_path.startsWith("macros://")) {
		directory = userMacrosDir();
	} else if (sym_path.startsWith("company://")) {
		directory = companyElementsDir();
	} else if (sym_path.startsWith("custom://")) {
		directory = customElementsDir();
	} else if (sym_path.startsWith(QETAPP_COMMON_TBT_PROTOCOL "://")) {
		directory = commonTitleBlockTemplatesDir();
	} else if (sym_path.startsWith(QETAPP_COMPANY_TBT_PROTOCOL "://")) {
		directory = companyTitleBlockTemplatesDir();
	} else if (sym_path.startsWith(QETAPP_CUSTOM_TBT_PROTOCOL "://")) {
		directory = customTitleBlockTemplatesDir();
	} else return(QString());
	return(directory
		   + QDir::toNativeSeparators(sym_path.right(sym_path.length() - 9)));
}


/**
	@brief QETApp::symbolicPath
	Build the symbolic path
	(of the type custom: // tools_pervers / sado_maso / contact_bizarre)
	corresponding to a file.
	\~French Construit le chemin symbolique
	(du type custom://outils_pervers/sado_maso/ contact_bizarre)
	correspondant a un fichier.
	\~ @param real_path :
	Character string representing the symbolic path of the file
	\~French Chaine de caracteres representant le chemin symbolique du fichier
	\~ @return An empty string in case of error
	or the path symbolic designating the element.
	\~French Une chaine de caracteres vide en cas d'erreur ou le chemin
	symbolique designant l'element.
*/
QString QETApp::symbolicPath(const QString &real_path) {
	// get the common and custom folders
	// recupere les dossier common et custom
	QString commond = commonElementsDir();
	QString companyd = companyElementsDir();
	QString customd = customElementsDir();
	QString macrosd = userMacrosDir();
	QString chemin;
	// analyzes the file path passed in parameter
	// analyse le chemin de fichier passe en parametre
	if (real_path.startsWith(commond)) {
		chemin = "common://"
				+ real_path.right(
					real_path.length() - commond.length());
	} else if (real_path.startsWith(companyd)) {
		chemin = "company://"
				+ real_path.right(
					real_path.length() - companyd.length());
	} else if (real_path.startsWith(macrosd)) {
		chemin = "macros://"
		+ real_path.right(
			real_path.length() - macrosd.length());
	} else if (real_path.startsWith(customd)) {
		chemin = "custom://"
				+ real_path.right(
					real_path.length() - customd.length());
	} else chemin = QString();
	return(chemin);
}

/**
	@brief QETApp::handledFileExtensions
	@return the list of file extensions QElectroTech is able to open and
	supposed to handle. Note they are provided with no leading point.
*/
QStringList QETApp::handledFileExtensions()
{
	static QStringList ext;
	if (!ext.count()) {
		ext << "qet";
		ext << "qetz";
		ext << "qetdb";
		ext << "elmt";
		ext << QString(TITLEBLOCKS_FILE_EXTENSION).remove(QRegularExpression("^\\."));
	}
	return(ext);
}

/**
	@brief QETApp::handledFiles
	@param urls : URLs list
	@return the list of filepaths QElectroTech is able to open.
*/
QStringList QETApp::handledFiles(const QList<QUrl> &urls) {
	QList<QString> filepaths;
	foreach (QUrl url, urls) {
		if (url.scheme() != "file") continue;
		QString local_path = url.toLocalFile();
		QFileInfo local_path_info(local_path);
		QString local_path_ext = local_path_info.completeSuffix();
		if (handledFileExtensions().contains(local_path_ext)) {
			filepaths << local_path;
		}
	}
	return(filepaths);
}

/**
	@brief QETApp::diagramEditorForFile
	\~French
	\~ @param filepath : A file path
	\~French Un chemin de fichier
	\~ @note if filepath is an empty string, this method returns 0.
	\~French si filepath est une chaine vide, cette methode retourne 0.
	\~ @return the QETDiagramEditor editing the filepath file,
	or 0 if this file is not edited by the application.
	\~French le QETDiagramEditor editant le fichier filepath,
	ou 0 si ce fichier n'est pas edite par l'application.
*/
QETDiagramEditor *QETApp::diagramEditorForFile(const QString &filepath) {
	if (filepath.isEmpty()) return(nullptr);

	QETApp *qet_app(QETApp::instance());
	foreach (QETDiagramEditor *diagram_editor, qet_app -> diagramEditors())
	{
		if (diagram_editor -> viewForFile(filepath)) {
			return(diagram_editor);
		}
	}

	return(nullptr);
}

/**
	@brief QETApp::diagramEditorAncestorOf
	@param child
	@return the parent QETDiagramEditor
	(or grandparent and so on to any level) of the given child.
	If not return nullptr;
*/
QETDiagramEditor *QETApp::diagramEditorAncestorOf (const QWidget *child)
{
	foreach (QETDiagramEditor *qde, QETApp::diagramEditors()) {
		if (qde->isAncestorOf(child)) {
			return qde;
		}
	}

	return nullptr;
}

#ifdef QET_ALLOW_OVERRIDE_CED_OPTION
/**
	@brief QETApp::overrideCommonElementsDir
	Redefines the path of the common elements folder
	\~French Redefinit le chemin du dossier des elements communs
	\~ @param new_ced :
	New path of the common elements folder
	\~French Nouveau chemin du dossier des elements communs
*/
void QETApp::overrideCommonElementsDir(const QString &new_ced) {
	QFileInfo new_ced_info(new_ced);
	if (new_ced_info.isDir())
	{
		m_overrided_common_elements_dir = new_ced_info.absoluteFilePath();
		if (!m_overrided_common_elements_dir.endsWith("/"))
			m_overrided_common_elements_dir += "/";
	}
}
#endif

#ifdef QET_ALLOW_OVERRIDE_CTBTD_OPTION
/**
	@brief QETApp::overrideCommonTitleBlockTemplatesDir
	Define the path of the directory containing the common title block
	templates collection.
	@param new_ctbtd
*/
void QETApp::overrideCommonTitleBlockTemplatesDir(const QString &new_ctbtd) {
	QFileInfo new_ctbtd_info(new_ctbtd);
	if (new_ctbtd_info.isDir()) {
		common_tbt_dir_ = new_ctbtd_info.absoluteFilePath();
		if (!common_tbt_dir_.endsWith("/")) common_tbt_dir_ += "/";
	}
}
#endif

#ifdef QET_ALLOW_OVERRIDE_CD_OPTION
/**
	@brief QETApp::overrideConfigDir
	Redefines the path of the configuration folder
	\~French Redefinit le chemin du dossier de configuration
	\~ @param new_cd :
	New path to configuration folder
	\~French Nouveau chemin du dossier de configuration
*/
void QETApp::overrideConfigDir(const QString &new_cd) {
	QFileInfo new_cd_info(new_cd);
	if (new_cd_info.isDir()) {
		config_dir = new_cd_info.absoluteFilePath();
		// directory entries always without trailing slash
		while (config_dir.endsWith('/')) {
			config_dir.remove(config_dir.length()-1, 1);
		}
	}
}
#endif


#ifdef QET_ALLOW_OVERRIDE_DD_OPTION
/**
	@brief QETApp::overrideDataDir
	Redefines the path of the data folder
	\~French Redefinit le chemin du dossier de data
	\~ @param new_dd :
	New path to data folder
	\~French Nouveau chemin du dossier de data
*/
void QETApp::overrideDataDir(const QString &new_dd) {
	QFileInfo new_dd_info(new_dd);
	if (new_dd_info.isDir()) {
		data_dir = new_dd_info.absoluteFilePath();
		// directory entries always without trailing slash
		while (data_dir.endsWith('/')) {
			data_dir.remove(data_dir.length()-1, 1);
		}
	}
}
#endif

/**
	@brief QETApp::overrideLangDir
	Redefines the path of the folder containing the language files
	\~French Redefinit le chemin du dossier contenant les fichiers de langue
	\~ @param new_ld :
	New path of the folder containing the language files
	\~French Nouveau chemin du dossier contenant les fichiers de langue
*/
void QETApp::overrideLangDir(const QString &new_ld) {
	QFileInfo new_ld_info(new_ld);
	if (new_ld_info.isDir()) {
		lang_dir = new_ld_info.absoluteFilePath();
		if (!lang_dir.endsWith("/")) lang_dir += "/";
	}
}

/**
	@brief QETApp::languagesPath
	@return The path of the folder containing the language files
	\~French Le chemin du dossier contenant les fichiers de langue
*/
QString QETApp::languagesPath()
{
	if (!lang_dir.isEmpty()) {
		return(lang_dir);
	} else {
#ifndef QET_LANG_PATH
	/* in the absence of a compilation option, we use the lang folder,
	 *  located next to the executable binary
	 * en l'absence d'option de compilation, on utilise le dossier lang,
	 *  situe a cote du binaire executable
	 */
	{
		const QString bin_dir = QCoreApplication::applicationDirPath();
		const QString next_to_bin = bin_dir + "/lang/";
		// Some packagings (notably the Windows installer) put the binary in a
		// "bin" subfolder while "lang" sits beside it (../lang). Fall back to
		// that layout when the folder next to the binary is absent, so the
		// translations are found without a --lang-dir argument. See issue #86.
		if (!QDir(next_to_bin).exists()) {
			const QString sibling_of_bin =
				QDir::cleanPath(bin_dir + "/../lang") + "/";
			if (QDir(sibling_of_bin).exists())
				return(sibling_of_bin);
		}
		return(next_to_bin);
	}
#else
	#ifndef QET_LANG_PATH_RELATIVE_TO_BINARY_PATH
		/* the compilation option represents
		 *  a classic absolute or relative path
		 * l'option de compilation represente
		 *  un chemin absolu ou relatif classique
		 */
		return(resolveConfiguredDataPath(QUOTE(QET_LANG_PATH)));
	#else
		/* the compilation option represents a path relative
		 *  to the folder containing the executable binary
		 * l'option de compilation represente un chemin relatif
		 *  au dossier contenant le binaire executable
		 */
		return(QCoreApplication::applicationDirPath()
			   + "/" + QUOTE(QET_LANG_PATH));
	#endif
#endif
	}
}

/**
	@brief QETApp::closeEveryEditor
	Close all editors
	\~French Ferme tous les editeurs
	\~ @return true if the user has accepted all closures, false otherwise
	\~French true si l'utilisateur a accepte toutes les fermetures,
	false sinon
*/
bool QETApp::closeEveryEditor()
{
		//The projects open in every window, for the next start
		//(reopenLastProjects()), written once they all closed, and the
		//folio each one shows
	QStringList open_at_quit;
	QVariantMap folio_at_quit = QSettings().value(QStringLiteral("projects/folio_at_quit")).toMap();
	for (QETDiagramEditor *editor : diagramEditors())
		for (ProjectView *project_view : editor->openedProjects()) {
			const QString file = project_view->project()->filePath();
			if (file.isEmpty() || open_at_quit.contains(file))
				continue;
			open_at_quit << file;
			if (DiagramView *view = project_view->currentDiagram())
				folio_at_quit.insert(file, project_view->project()->folioIndex(view->diagram()));
		}
	// make sure all windows are visible before leaving
	// s'assure que toutes les fenetres soient visibles avant de quitter
	restoreEveryEditor();
	foreach(QETProject *project, registered_projects_) {
		project -> close();
	}
	bool every_window_closed = true;
	foreach(QETDiagramEditor *e, diagramEditors()) {
		every_window_closed = every_window_closed && e -> close();
	}
	foreach(QETElementEditor *e, elementEditors()) {
		every_window_closed = every_window_closed && e -> close();
	}
	if (every_window_closed) {
		QSettings settings;
		settings.setValue(QStringLiteral("projects/open_at_quit"), open_at_quit);
		settings.setValue(QStringLiteral("projects/folio_at_quit"), folio_at_quit);
	}
	return(every_window_closed);
}

/**
	@brief QETApp::diagramTextsFont
	The font to use
	By default the font is "Liberation Sans" and size 9.
	@param size : the size of font
	@return the font to use
*/
QFont QETApp::diagramTextsFont(qreal size)
{
	QSettings settings;

	//Font to use
	QString diagram_texts_family = settings.value("diagramitemfont",
							  "Liberation Sans").toString();
	qreal diagram_texts_size     = settings.value("diagramitemsize",
							  9.0).toDouble();
	auto diagram_texts_item_weight =
			static_cast<QFont::Weight>(
				settings.value("diagramitemweight", QFont::Normal).toInt());
	QString diagram_texts_item_style  = settings.value("diagramitemstyle",
							   "Regular").toString();

	if (size != -1.0) {
		diagram_texts_size = size;
	}
	QFont diagram_texts_font = QFont(diagram_texts_family);
	diagram_texts_font.setPointSizeF(diagram_texts_size);
	diagram_texts_font.setWeight(diagram_texts_item_weight);
	diagram_texts_font.setStyleHint(QFont::SansSerif);
	diagram_texts_font.setStyleName(diagram_texts_item_style);
	if (diagram_texts_size <= 4.0) {
		diagram_texts_font.setWeight(QFont::Light);
	}
	return(diagram_texts_font);
}
/**
	@brief QETApp::diagramTextsItemFont
	the font to use in independent text items
	@param size of font
	@return
*/
QFont QETApp::diagramTextsItemFont(qreal size)
{
	QSettings settings;

	//Font to use
	QString diagram_texts_item_family = settings.value("diagramitemfont",
							   "Liberation Sans").toString();
	qreal diagram_texts_item_size     = settings.value("diagramitemsize",
							   9.0).toDouble();
	auto diagram_texts_item_weight =
			static_cast<QFont::Weight>(
				settings.value("diagramitemweight", QFont::Normal).toInt());
	QString diagram_texts_item_style  = settings.value("diagramitemstyle",
							   "Regular").toString();

	if (size != -1.0) {
		diagram_texts_item_size = size;
	}
	QFont diagram_texts_item_font = QFont(diagram_texts_item_family);
	diagram_texts_item_font.setPointSizeF(diagram_texts_item_size);
	diagram_texts_item_font.setWeight(diagram_texts_item_weight);
	diagram_texts_item_font.setStyleHint(QFont::SansSerif);
	diagram_texts_item_font.setStyleName(diagram_texts_item_style);
	if (diagram_texts_item_size <= 4.0) {
		diagram_texts_item_font.setWeight(QFont::Light);
	}
	return(diagram_texts_item_font);
}
/**
	@brief QETApp::dynamicTextsFont
	the default font of dynamic element text item
	@param size
	@return dynamic text font with PointSizeF(size)
*/
QFont QETApp::dynamicTextsItemFont(qreal size)
{
	QSettings settings;
	//Font to use
	QFont font_ = diagramTextsItemFont();
	if (settings.contains("diagrameditor/dynamic_text_font")) {
		QETUtils::fontFromString(font_, settings.value(
					 "diagrameditor/dynamic_text_font"
						).toString());
	}
	if (size > 0) {
		font_.setPointSizeF(size);
	}
	return(font_);
}



/**
	@brief QETApp::indiTextsItemFont
	The default font to use for independent text item
	@param size
	@return independent text font with PointSizeF(size)
*/
QFont QETApp::indiTextsItemFont(qreal size)
{
	QSettings settings;
	//Font to use
	QFont font_ = diagramTextsItemFont();
	if (settings.contains("diagrameditor/independent_text_font")) {
		QETUtils::fontFromString(font_, settings.value(
					 "diagrameditor/independent_text_font"
					 ).toString());
	}
	if (size > 0) {
		font_.setPointSizeF(size);
	}
	return(font_);
}

/**
	@brief QETApp::cableTextsFont
	@return the font the texts of a cable (designation, type,
	installation, location, length) are written with when the cable
	itself has been given no font of its own and the very text has no
	default of its own either.

	That is what the preferences offer on the "Textes" page for all of
	them at once -- which is what an installation which picked one
	before they were set apart still holds, and what every text which
	has no default of its own falls back to -- and, when nothing has
	been chosen there at all, the font the drawing writes its own texts
	with, a shade smaller: the way every cable has always been drawn,
	so that opening the preferences changes nothing until he picks
	something.
*/
QFont QETApp::cableTextsFont()
{
	QSettings settings;
	if (settings.contains("cable-management/cable-text-font"))
	{
		QFont font;
		if (QETUtils::fontFromString(
				font, settings.value("cable-management/cable-text-font").toString())) {
			return font;
		}
	}

	QFont font = diagramTextsItemFont();
	font.setPointSizeF(font.pointSizeF() * 0.9);
	return font;
}

/**
	@brief The settings key holding the default font of one named text
	of a cable, an empty string when @p key names no text the
	preferences may set apart from the others.

	The names are spelled the very same way here as in the cables
	themselves (see CablePart::fontOf), so that one name reads the
	setting and asks the drawing for the font in one go.
	@param key the name of a text of a cable
	@return the key, or nothing when there is none to hold a font
*/
static QString cableTextFontKey(const QString &key)
{
	if (key == QLatin1String("cores")) {
		return QStringLiteral("cable-management/cable-core-font");
	}
	if (key == QLatin1String("designation")
		|| key == QLatin1String("type")
		|| key == QLatin1String("installation")
		|| key == QLatin1String("location")
		|| key == QLatin1String("length"))
	{
		return QStringLiteral("cable-management/cable-text-font-") + key;
	}
	return QString();
}

/**
	@brief QETApp::cableTextsFont
	@param key the name of one text of a cable: "designation", "type",
	"installation", "location", "length" or "cores"
	@return the font that text is written with when neither the cable
	itself nor the preferences give it a font of its own.

	Each of the five has a default of its own since they were set
	apart, so that a length may be written smaller than the designation
	above it, and the colours of the cores have one of theirs as well
	-- all of them drawn in one row beside the line, so never set
	apart from each other. What he has left alone follows the font all
	five share, which is what the preferences offered for them together
	before -- so that an installation which had picked one keeps it --
	and, when nothing has been picked at all, the font the drawing
	writes its own texts with, a shade smaller.

	Any other name than those six answers with the font they all
	share: the reference to another folio has a default of its own set
	under Cross-references rather than here.
*/
QFont QETApp::cableTextsFont(const QString &key)
{
	const QString setting = cableTextFontKey(key);
	if (!setting.isEmpty())
	{
		const QSettings settings;
		if (settings.contains(setting))
		{
			QFont font;
			if (QETUtils::fontFromString(font, settings.value(setting).toString())) {
				return font;
			}
		}
	}
	return cableTextsFont();
}

/**
	@brief QETApp::hasCableTextFont
	@param key the name of one text of a cable: "designation", "type",
	"installation", "location", "length" or "cores"
	@return true when the preferences hold a font of their own for
	that very text, false when it follows the one all five share --
	which is what the reset beside its font button has to know.
*/
bool QETApp::hasCableTextFont(const QString &key)
{
	const QString setting = cableTextFontKey(key);
	if (setting.isEmpty()) return false;

	const QSettings settings;
	return settings.contains(setting);
}

/**
	@brief QETApp::setCableTextFont
	Keep what the preferences chose as the way one named text of a
	cable is written, for the cables which say nothing about it
	themselves.
	@param key the name of that text: "designation", "type",
	"installation", "location", "length" or "cores"; any other name is
	ignored, since the preferences offer no default of its own for it
	@param font what that text is to be written with from now on
*/
void QETApp::setCableTextFont(const QString &key, const QFont &font)
{
	const QString setting = cableTextFontKey(key);
	if (setting.isEmpty()) return;

	QSettings settings;
	settings.setValue(setting, QETUtils::fontToString(font));
}

/**
	@brief QETApp::clearCableTextFont
	Take the default font of one named text of a cable away again, so
	that it goes back to following the font all five share -- or, for
	the colours of the cores, the very same one.
	@param key the name of that text; any other name is ignored
*/
void QETApp::clearCableTextFont(const QString &key)
{
	const QString setting = cableTextFontKey(key);
	if (setting.isEmpty()) return;

	QSettings settings;
	settings.remove(setting);
}

/**
	@brief QETApp::cableCoreFont
	@return the font the colour labels of the cores are written with
	when the cable itself has been given no font of its own.

	That is what the preferences offer on the "Textes" page, where the
	row of colours has a button of its own beside the five texts; until
	he picks something there, the colours follow the texts of the
	cable, so one setting alone already resizes the whole label of a
	cable. All the colours of one cable are read as one row, which is
	why they are never set apart from each other.
*/
QFont QETApp::cableCoreFont()
{
	return cableTextsFont(QStringLiteral("cores"));
}

/**
	@brief QETApp::cableTextAlignment
	@return how the texts of a cable line up at the left end of their
	line when the cable itself asks for nothing: what the preferences
	offer on the "Textes" page, and -- until he has picked something
	there -- the way every text has always stood, with its right end at
	the place where the line begins.
*/
Qt::Alignment QETApp::cableTextAlignment()
{
	const QSettings settings;
	const QString name = settings.value("cable-management/cable-align").toString();
	if (name == QLatin1String("left")) {
		return Qt::AlignLeft;
	}
	if (name == QLatin1String("center")) {
		return Qt::AlignHCenter;
	}
	return Qt::AlignRight;
}

/**
	@brief QETApp::setCableTextAlignment
	Keep what the preferences chose as the way every cable lines up its
	texts, for the cables which say nothing about it themselves.
	@param alignment Qt::AlignRight, Qt::AlignHCenter or Qt::AlignLeft
*/
void QETApp::setCableTextAlignment(Qt::Alignment alignment)
{
	QString name = QLatin1String("right");
	if (alignment == Qt::AlignLeft) {
		name = QLatin1String("left");
	} else if (alignment == Qt::AlignHCenter) {
		name = QLatin1String("center");
	}
	QSettings settings;
	settings.setValue("cable-management/cable-align", name);
}

/**
	@brief QETApp::diagramEditors
	@return schema editors
	\~French les editeurs de schemas
*/
QList<QETDiagramEditor *> QETApp::diagramEditors()
{
	return(QETApp::instance() -> detectWindows<QETDiagramEditor>());
}

/**
 * @brief QETApp::diagramEditor
 * @param project
 * @return The diagram editor of @a project or nullptr.
 */
QETDiagramEditor *QETApp::diagramEditor(QETProject *project)
{
	for (const auto &editor : QETApp::instance()->detectWindows<QETDiagramEditor>())
	{
		for (const auto &project_view : editor->openedProjects())
		{
			if (project_view->project() == project)
			{
				return editor;
			}
		}
	}

	return nullptr;
}

/**
	@brief QETApp::elementEditors
	@return element editors
	\~French les editeurs d'elements
*/
QList<QETElementEditor *> QETApp::elementEditors()
{
	return(QETApp::instance() -> detectWindows<QETElementEditor>());
}

/**
	@brief QETApp::titleBlockTemplateEditors
	@return the title block template editors
*/
QList<QETTitleBlockTemplateEditor *> QETApp::titleBlockTemplateEditors()
{
	return(QETApp::instance() -> detectWindows<QETTitleBlockTemplateEditor>());
}

/**
	@brief QETApp::titleBlockTemplateEditors
	@param project Opened project object.
	@return the list of title block template editors which are currently
	editing a template embedded within \a project.
*/
QList<QETTitleBlockTemplateEditor *> QETApp::titleBlockTemplateEditors(
		QETProject *project) {
	QList<QETTitleBlockTemplateEditor *> editors;
	if (!project) return(editors);

	// foreach known template editor
	foreach (QETTitleBlockTemplateEditor *tbt_editor,
		 titleBlockTemplateEditors()) {
		if (tbt_editor -> location().parentProject() == project) {
			editors << tbt_editor;
		}
	}

	return(editors);
}

/**
	@brief QETApp::createTextOrientationSpinBoxWidget
	Instantiates a QTextOrientationSpinBoxWidget and configures:
	  - his font
	  - his strings
	\~French Instancie un QTextOrientationSpinBoxWidget et configure :
	  - sa police de caracteres
	  - ses chaines de caracteres
	\~ @note that the deletion of the widget thus allocated is the
	responsibility of the caller.
	\~French que la suppression du widget ainsi alloue est a la charge
	de l'appelant.
	\~ @return
	\~ @see QTextOrientationSpinBoxWidget
*/
QTextOrientationSpinBoxWidget *QETApp::createTextOrientationSpinBoxWidget()
{
	QTextOrientationSpinBoxWidget *widget = new QTextOrientationSpinBoxWidget();
	widget -> orientationWidget() -> setFont(QETApp::diagramTextsFont());
	widget -> orientationWidget() -> setUsableTexts(QList<QString>()
		<< QETApp::tr("Q",
				  "Single-letter example text - translate length, not meaning")
		<< QETApp::tr("QET",
				  "Small example text - translate length, not meaning")
		<< QETApp::tr("Diagram",
				  "Normal example text - translate length, not meaning")
		<< QETApp::tr("Electric",
				  "Normal example text - translate length, not meaning")
		<< QETApp::tr("QElectroTech",
				  "Long example text - translate length, not meaning")
	);
	return(widget);
}

/**
	@brief QETApp::defaultTitleBlockTemplate
	@return the default titleblock template for diagrams
*/
TitleBlockTemplate *QETApp::defaultTitleBlockTemplate()
{
	if (!QETApp::default_titleblock_template_) {
		TitleBlockTemplate *titleblock_template = new TitleBlockTemplate(QETApp::instance());
		if (titleblock_template -> loadFromXmlFile(":/titleblocks/default.titleblock")) {
			QETApp::default_titleblock_template_ = titleblock_template;
		}
	}
	return(default_titleblock_template_);
}

/**
	@brief QETApp::elementEditors
	@param project : a project
	\~French un projet
	\~ @return element editors editing
	an element belonging to the QETProject project
	\~French les editeurs d'elements editant un element appartenant
	au projet project
*/
QList<QETElementEditor *> QETApp::elementEditors(QETProject *project) {
	QList<QETElementEditor *> editors;
	if (!project) return(editors);

	// for each element editor ...
	// pour chaque editeur d'element...
	foreach(QETElementEditor *elmt_editor, elementEditors()) {
		// we retrieve the location of the element it edits
		// on recupere l'emplacement de l'element qu'il edite
		ElementsLocation elmt_editor_loc(elmt_editor -> location());

		// the editor may edit an unsaved item or a file
		// il se peut que l'editeur edite un element non enregistre ou un fichier
		if (elmt_editor_loc.isNull()) continue;

		if (elmt_editor_loc.project() == project) {
			editors << elmt_editor;
		}
	}

	return(editors);
}

/**
	@brief QETApp::receiveMessage
	openFiles from message
	@param instanceId Q_UNUSED
	@param message
*/
void QETApp::receiveMessage(int instanceId, QByteArray message)
{
	Q_UNUSED(instanceId);

	QString str(message);

	if (str.startsWith("launched-with-args: "))
	{
		QString my_message(str.mid(20));
		QStringList args_list = QET::splitWithSpaces(my_message);

		// Deferred, not called directly.
		//
		// This slot runs inside SingleApplication's readyRead handling:
		// SingleApplicationPrivate::slotDataAvailable() emits
		// receivedMessage() synchronously from the socket's readyRead
		// lambda. openFiles() then loads a project -- seconds of work on
		// a large one -- and openAndAddProject() puts up a modal
		// BackupDialog, whose exec() runs a nested event loop while the
		// socket handler is still on the stack.
		//
		// During that nested loop the secondary instance exits, the
		// connection closes and the QLocalSocket is deleted. When the
		// dialog is dismissed and the stack unwinds, QMetaObject::
		// activate() continues emitting on the freed sender and the
		// process dies. Reported with a backtrace on PR #861;
		// reproduced on Qt 6.10.2 by dismissing the dialog, which is the
		// step that makes it fail -- leaving it open never unwinds.
		//
		// A zero-timer returns to the event loop first, so the socket
		// stack is fully unwound before any of this runs.
		const QETArguments deferred_args{args_list};
		if (!deferred_args.files().isEmpty())
			m_files_received = true;
		QTimer::singleShot(0, this, [this, deferred_args]() {
			openFiles(deferred_args);
		});
	}
}

/**
	@param T a class inheriting QMainWindow
	@return the list of windows of type T
*/
template <class T> QList<T *> QETApp::detectWindows() const
{
	QList<T *> windows;
	foreach(QWidget *widget, qApp->topLevelWidgets()) {
		if (!widget -> isWindow()) continue;
		if (T *window = qobject_cast<T *>(widget)) {
			windows << window;
		}
	}
	return(windows);
}

/**
	T a class inheriting QMainWindow
	@param visible whether detected main windows should be visible
*/
template <class T> void QETApp::setMainWindowsVisible(bool visible) {
	foreach(T *e, detectWindows<T>()) {
		setMainWindowVisible(e, visible);
	}
}

/**
	@brief QETApp::projectsRecentFiles
	@return The list of recent files for projects
	\~French La liste des fichiers recents pour les projets
*/
RecentFiles *QETApp::projectsRecentFiles()
{
	return(m_projects_recent_files);
}

/**
	@brief QETApp::elementsRecentFiles
	@return The list of recent files for the elements
	\~French La liste des fichiers recents pour les elements
*/
RecentFiles *QETApp::elementsRecentFiles()
{
	return(m_elements_recent_files);
}

/**
	@brief QETApp::setMainWindowVisible
	Show or hide a window (schema editors / element editors)
	\~French Affiche ou cache une fenetre
	(editeurs de schemas / editeurs d'elements)
	\~ @param window : window to show / hide
	\~French fenetre a afficher / cacher
	\~ @param visible : true to display the window, false otherwise
	\~French true pour affiche la fenetre, false sinon
*/
void QETApp::setMainWindowVisible(QMainWindow *window, bool visible) {
	if (window -> isVisible() == visible) return;
	if (!visible) {
		window_geometries.insert(window, window -> saveGeometry());
		window_states.insert(window, window -> saveState());
		window -> hide();
		// cache aussi les toolbars et les docks
		foreach (QWidget *qw, floatingToolbarsAndDocksForMainWindow(window)) {
			qw -> hide();
		}
	} else {
		window -> show();
#ifndef Q_OS_WIN32
		window -> restoreGeometry(window_geometries[window]);
#endif
		window -> restoreState(window_states[window]);
	}
}

/**
	@brief QETApp::invertMainWindowVisibility
	Display a window (schema editors / element editors)
	if this is hidden or hides it if it is displayed.
	\~French Affiche une fenetre (editeurs de schemas / editeurs d'elements)
	si celle-ci est cachee ou la cache si elle est affichee.
	\~ @param window : window to show / hide
	\~French fenetre a afficher / cacher
*/
void QETApp::invertMainWindowVisibility(QWidget *window) {
	if (QMainWindow *w = qobject_cast<QMainWindow *>(window))
		setMainWindowVisible(w, !w -> isVisible());
}

/**
	@brief QETApp::useSystemPalette
	Change the application palette
	\~French Change la palette de l'application
	\~ @param use :
	true to use the system colors, false to use those of the current theme
	\~French true pour utiliser les couleurs du systeme,
	false pour utiliser celles du theme en cours
*/
void QETApp::useSystemPalette(bool use) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	// Follow the system light/dark setting again (see useCustomPalette()).
	qApp->styleHints()->unsetColorScheme();
#endif
	// The base palette is always initial_palette_ (see initStyle()); the
	// setting only decides whether the user's style.css is layered on top.
	qApp->setPalette(initial_palette_);
	// A custom color may have switched the icon theme; switch it back.
	applyIconTheme(initial_palette_);
	if (use) {
		// Drop any stylesheet previously loaded from style.css: with system
		// colors requested, the palette set just above is what provides them.
		//
		// This used to install a one-rule stylesheet whose only declaration
		// was invalid CSS ("background-color -> setPalette(initial_palette_);",
		// a note-to-self committed in e6c32bc0, 2014). It styled nothing, but
		// a non-empty application stylesheet still wraps every widget in
		// QStyleSheetStyle, which overrides per-widget QWidget::setStyle().
		qApp->setStyleSheet(QString());
	} else {
		QFile file(configDir() + "/style.css");
		if (file.open(QFile::ReadOnly)) {
			QString styleSheet = QLatin1String(file.readAll());
			qApp->setStyleSheet(styleSheet);
			file.close();
		}
	}
	// Widgets with their own style sheet keep the palette they were
	// polished with; after a live light/dark switch they would stay in
	// the old colors (see QET::Palette::refreshStyleSheets).
	QET::Palette::refreshStyleSheets();
}

/**
	@brief QETApp::useCustomPalette
	Apply a user-chosen color as the application-wide palette.
	Builds a full QPalette from \a color, keeping the system palette
	as a fallback for roles we don't touch.
	@param color the user-chosen base color
*/
void QETApp::useCustomPalette(const QColor &color) {
	if (!color.isValid())
		return;

	// Derive readable text colors from the chosen color.
	const bool dark = color.lightness() < 128;
	const QColor text = dark ? QColor(220, 220, 220) : QColor(30, 30, 30);
	const QColor disabled_text = dark ? QColor(175, 175, 175) : QColor(128, 128, 128);

	// Slightly lighter/darker for button and window shading.
	QColor button = color;
	button = QColor::fromHslF(color.hslHueF(),
				  color.hslSaturationF(),
				  dark ? qMin(color.lightnessF() + 0.08, 1.0)
				       : qMax(color.lightnessF() - 0.08, 0.0));
	QColor light = QColor::fromHslF(color.hslHueF(),
					color.hslSaturationF(),
					dark ? qMin(color.lightnessF() + 0.15, 1.0)
					     : qMax(color.lightnessF() - 0.15, 0.0));
	QColor mid = QColor::fromHslF(color.hslHueF(),
				     color.hslSaturationF(),
				     dark ? qMin(color.lightnessF() + 0.04, 1.0)
				          : qMax(color.lightnessF() - 0.04, 0.0));
	QColor dark_c = QColor::fromHslF(color.hslHueF(),
					 color.hslSaturationF(),
					 dark ? qMin(color.lightnessF() - 0.04, 1.0)
					      : qMax(color.lightnessF() - 0.12, 0.0));
	QColor shadow = QColor::fromHslF(color.hslHueF(),
					 color.hslSaturationF(),
					 dark ? qMin(color.lightnessF() - 0.10, 1.0)
					      : qMax(color.lightnessF() - 0.20, 0.0));

	QPalette p;
	// Active and Inactive get the same colors; only Disabled differs.
	for (auto group : {QPalette::Active, QPalette::Inactive}) {
		p.setColor(group, QPalette::Window,          color);
		p.setColor(group, QPalette::WindowText,      text);
		p.setColor(group, QPalette::Base,            color);
		p.setColor(group, QPalette::AlternateBase,   button);
		p.setColor(group, QPalette::Text,            text);
		p.setColor(group, QPalette::Button,          button);
		p.setColor(group, QPalette::ButtonText,      text);
		p.setColor(group, QPalette::BrightText,      dark ? QColor(255,90,90) : Qt::white);
		p.setColor(group, QPalette::Highlight,       QColor(30, 96, 176));
		p.setColor(group, QPalette::HighlightedText, Qt::white);
		p.setColor(group, QPalette::ToolTipBase,     button);
		p.setColor(group, QPalette::ToolTipText,     text);
		p.setColor(group, QPalette::Light,           light);
		p.setColor(group, QPalette::Midlight,        mid);
		p.setColor(group, QPalette::Mid,             mid);
		p.setColor(group, QPalette::Dark,            dark_c);
		p.setColor(group, QPalette::Shadow,          shadow);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
		p.setColor(group, QPalette::Accent,          QColor(30, 96, 176));
#endif
	}
	p.setColor(QPalette::Disabled, QPalette::WindowText, disabled_text);
	p.setColor(QPalette::Disabled, QPalette::Text,       disabled_text);
	p.setColor(QPalette::Disabled, QPalette::ButtonText, disabled_text);

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	// Tell the style whether the chosen color is light or dark. Some
	// styles draw part of their text from the system color scheme, not
	// from the palette: the Windows 11 style keeps white menu bar and
	// toolbar text on a light custom color when Windows is in dark
	// mode (issue #1591).
	qApp->styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark
	                                        : Qt::ColorScheme::Light);
#endif
	qApp->setPalette(p);
	qApp->setStyleSheet(QString());

	// Switch icon theme to match light/dark.
	applyIconTheme(p);
	QET::Palette::refreshStyleSheets();
}

/**
	@brief QETApp::quitQET
	Request the closing of all windows;
	if the user accepts them, the application quits
	\~French Demande la fermeture de toutes les fenetres ;
	si l'utilisateur les accepte, l'application quitte
*/
void QETApp::quitQET()
{
#if TODO_LIST
#pragma message("@TODO Segmentation fault when closing program before loading elements is finished")
#endif
	if (closeEveryEditor()) {
		qApp->quit();
	}
}

/**
	@brief QETApp::checkRemainingWindows
	Check if there are any windows (hidden or not)
	and exit if there are no more.
	\~French Verifie s'il reste des fenetres (cachees ou non)
	et quitte s'il n'en reste plus.
*/
void QETApp::checkRemainingWindows()
{
	/* little hack:
	 *  the slot remembers after 500 ms of waiting in order to compensate
	 *  for the fact that some windows can still appear alive when they
	 *  have just been closed
	 * petite bidouille :
	 *  le slot se rappelle apres 500 ms d'attente afin de compenser
	 *  le fait que certaines fenetres peuvent encore paraitre vivantes
	 *  alors qu'elles viennent d'etre fermees
	*/
	static bool sleep = true;
	if (sleep) {
		QTimer::singleShot(500, this, &QETApp::checkRemainingWindows);
	} else {
		if (!diagramEditors().count() && !elementEditors().count()) {
			qApp->quit();
		}
	}
	sleep = !sleep;
}

/**
	@brief QETApp::openFiles
	Open files passed as arguments
	\~French Ouvre les fichiers passes en arguments
	\~ @param args :
	Object containing arguments; the files
	\~French Objet contenant des arguments ; les fichiers
	\~ @see openProjectFiles openElementFiles
*/
void QETApp::openFiles(const QETArguments &args) {
	QStringList projects = args.projectFiles();
		//A project is being read while its progress dialog is up, and the
		//dialog lets events through. A project handed over now (by the
		//system or by another instance) would be read inside that one,
		//which then resumes with the dialog the second one has closed, and
		//crashes (#1978). It is opened once the dialog is gone
	if (!projects.isEmpty() && DialogWaiting::hasInstance()) {
		for (const QString &project : std::as_const(projects))
			if (!m_waiting_projects.contains(project))
				m_waiting_projects << project;
		projects.clear();
		connect(DialogWaiting::instance(), &QObject::destroyed,
			this, &QETApp::openWaitingProjects,
			Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection));
	}
	openProjectFiles(projects);
	openElementFiles(args.elementFiles());
	openTitleBlockTemplateFiles(args.titleBlockTemplateFiles());
}

/**
	@brief QETApp::openWaitingProjects
	Open the projects given to openFiles() while a project was read
*/
void QETApp::openWaitingProjects()
{
	openFiles(QETArguments(std::exchange(m_waiting_projects, {})));
}

/**
	@brief QETApp::openProjectFiles
	Opens a list of files.
	Files are opened in the first visible schematic editor.
	Otherwise, the first existing schema editor becomes visible and is uses.
	If there is no schematic editor open, a new one is created and uses.
	\~French Ouvre une liste de fichiers.
	Les fichiers sont ouverts dans le premier editeur de schemas visible
	venu. Sinon, le premier editeur de schemas existant venu devient
	visible et est utilise. S'il n'y a aucun editeur de schemas ouvert,
	un nouveau est cree et utilise.
	\~ @param files_list :
	Files to open
	\~French Fichiers a ouvrir
*/
void QETApp::openProjectFiles(const QStringList &files_list) {
	if (files_list.isEmpty()) return;

	// list of open schema editors
	// liste des editeurs de schema ouverts
	QList<QETDiagramEditor *> diagrams_editors = diagramEditors();

	// if there are open diagram editors, we look for those that are visible
	// s'il y a des editeur de schemas ouvert, on cherche ceux qui sont visibles
	if (diagrams_editors.count()) {
		QList<QETDiagramEditor *> visible_diagrams_editors;
		foreach(QETDiagramEditor *de, diagrams_editors) {
			if (de -> isVisible()) visible_diagrams_editors << de;
		}

		// we choose either the first visible or the very first
		// on choisit soit le premier visible soit le premier tout court
		QETDiagramEditor *de_open;
		if (visible_diagrams_editors.count()) {
			de_open = visible_diagrams_editors.first();
		} else {
			de_open = diagrams_editors.first();
			de_open -> setVisible(true);
		}

		// opens the files in the editor thus chosen
		// ouvre les fichiers dans l'editeur ainsi choisi
		foreach(QString file, files_list) {
			de_open -> openAndAddProject(file);
		}
	} else {
		// create a new editor that will open the files
		// cree un nouvel editeur qui ouvrira les fichiers
		new QETDiagramEditor(files_list);
	}
}

/**
	@brief QETApp::openElementFiles
	Open the elements files passed in parameter.
	If an element is already open, the window which edits it is activated.
	\~French Ouvre les fichiers elements passes en parametre.
	Si un element est deja ouvert, la fenetre qui l'edite est activee.
	\~ @param files_list : Files to open
	\~French Fichiers a ouvrir
*/
void QETApp::openElementFiles(const QStringList &files_list) {
	if (files_list.isEmpty()) return;

	// avoid as much as possible duplicates in the list provided
	// evite autant que possible les doublons dans la liste fournie
	QSet<QString> files_set;
	foreach(QString file, files_list) {
		QString canonical_filepath = QFileInfo(file).canonicalFilePath();
		if (!canonical_filepath.isEmpty()) files_set << canonical_filepath;
	}
	// at this stage, all the files in the Set exist and are a priori different
	// a ce stade, tous les fichiers dans le Set existent et sont a priori differents
	if (files_set.isEmpty()) return;

	// list of open item editors
	// liste des editeurs d'element ouverts
	QList<QETElementEditor *> element_editors = elementEditors();

	// we process the files one after the other ...
	// on traite les fichiers a la queue leu leu...
	foreach(QString element_file, files_set) {
		bool already_opened_in_existing_element_editor = false;
		foreach(QETElementEditor *element_editor, element_editors) {
			if (element_editor -> isEditing(element_file)) {
				// this file is already open in an editor
				// ce fichier est deja ouvert dans un editeur
				already_opened_in_existing_element_editor = true;
				element_editor -> setVisible(true);
				element_editor -> raise();
				element_editor -> activateWindow();
				break;
			}
		}
		if (!already_opened_in_existing_element_editor) {
			// this file is not open in any editor
			// ce fichier n'est ouvert dans aucun editeur
			QETElementEditor *element_editor = new QETElementEditor();
			element_editor -> fromFile(element_file);
		}
	}
}

/**
	@brief QETApp::openElementLocations
	Open the elements whose location is passed in parameter. If an element
	is already open, the window which is edited is active.
	\~French Ouvre les elements dont l'emplacement est passe en parametre.
	Si un element est deja ouvert, la fentre qui l'edite est activee.
	\~ @param locations_list : Locations to open
	\~French Emplacements a ouvrir
*/
void QETApp::openElementLocations(const QList<ElementsLocation> &locations_list) {
	if (locations_list.isEmpty()) return;

	// list of open item editors
	// liste des editeurs d'element ouverts
	QList<QETElementEditor *> element_editors = elementEditors();

	// we treat the sites in a single file ...
	// on traite les emplacements  a la queue leu leu...
	foreach(ElementsLocation element_location, locations_list) {
		bool already_opened_in_existing_element_editor = false;
		foreach(QETElementEditor *element_editor, element_editors) {
			if (element_editor -> isEditing(element_location)) {
				// this location is already open in an editor
				// cet emplacement est deja ouvert dans un editeur
				already_opened_in_existing_element_editor = true;
				element_editor -> setVisible(true);
				element_editor -> raise();
				element_editor -> activateWindow();
				break;
			}
		}
		if (!already_opened_in_existing_element_editor) {
			// this location is not open in any editor
			// cet emplacement n'est ouvert dans aucun editeur
			QETElementEditor *element_editor = new QETElementEditor();
			element_editor -> fromLocation(element_location);
		}
	}
}

/**
	@brief QETApp::openTitleBlockTemplate
	Launch a new title block template editor to edit the given template
	@param location location of the title block template to be edited

	@param duplicate if true, the template is opened for duplication,
	which means the user will be prompter for a new template name.
	@see QETTitleBlockTemplateEditor::setOpenForDuplication()
*/
void QETApp::openTitleBlockTemplate(const TitleBlockTemplateLocation &location,
					bool duplicate) {
	QETTitleBlockTemplateEditor *qet_template_editor = new QETTitleBlockTemplateEditor();
	qet_template_editor -> setOpenForDuplication(duplicate);
	qet_template_editor -> edit(location);
	qet_template_editor -> show();
	qet_template_editor -> readSettingsState();  // must run after show() in Qt6
}

/**
	@brief QETApp::openTitleBlockTemplate
	Launch a new title block template editor to edit the given template
	@param filepath Path of the .titleblock file to be opened
*/
void QETApp::openTitleBlockTemplate(const QString &filepath) {
	QETTitleBlockTemplateEditor *qet_template_editor = new QETTitleBlockTemplateEditor();
	qet_template_editor -> edit(filepath);
	qet_template_editor -> show();
	qet_template_editor -> readSettingsState();  // must run after show() in Qt6
}

/**
	@brief QETApp::openTitleBlockTemplateFiles
	Open provided title block template files.
	If a title block template is already opened,
	the adequate window is activated.
	@param files_list Files to be opened
*/
void QETApp::openTitleBlockTemplateFiles(const QStringList &files_list) {
	if (files_list.isEmpty()) return;

	// avoid duplicates in the provided files list
	QSet<QString> files_set;
	foreach (QString file, files_list) {
		QString canonical_filepath = QFileInfo(file).canonicalFilePath();
		if (!canonical_filepath.isEmpty()) files_set << canonical_filepath;
	}
	// here, we can assume all files in the set exist and are different
	if (files_set.isEmpty()) return;

	// opened title block template editors
	QList<QETTitleBlockTemplateEditor *> tbt_editors = titleBlockTemplateEditors();

	foreach(QString tbt_file, files_set) {
		bool already_opened_in_existing_tbt_editor = false;
		foreach(QETTitleBlockTemplateEditor *tbt_editor, tbt_editors) {
			if (tbt_editor -> isEditing(tbt_file)) {
				// this file is already opened
				already_opened_in_existing_tbt_editor = true;
				tbt_editor -> setVisible(true);
				tbt_editor -> raise();
				tbt_editor -> activateWindow();
				break;
			}
		}
		if (!already_opened_in_existing_tbt_editor) {
			// this file is not opened yet
			openTitleBlockTemplate(tbt_file);
		}
	}
}

/**
	@brief QETApp::configureQET
	Allows the user to configure QET by launching an appropriate dialog.
	\~French Permet a l'utilisateur de configurer QET
	en lancant un dialogue approprie.
	\~ @see ConfigDialog
*/
void QETApp::configureQET()
{
	openConfigDialog(false);
}

/**
	@brief QETApp::configureQETMaterialsList
	Open the QElectroTech configuration dialog directly on the materials
	list settings tab.
*/
void QETApp::configureQETMaterialsList()
{
	openConfigDialog(true);
}

void QETApp::openConfigDialog(bool focus_materials_list)
{
	// determine the parent widget to use for the dialog
	// determine le widget parent a utiliser pour le dialogue
	QWidget *parent_widget = qApp->activeWindow();

	// create dialogue
	// cree le dialogue
	ConfigDialog cd;
	cd.setWindowTitle(tr("Configure QElectroTech", "window title"));
	// ApplicationModal so no other window can dispatch events while the dialog
	// holds raw pointers derived from the current project list.  Same class of
	// bug as ProjectPropertiesDialog — see issue #527.
	cd.setWindowModality(Qt::ApplicationModal);
	auto *general_page = new GeneralConfigurationPage();
	cd.addPage(general_page);
	cd.addPage(new NewDiagramPage());
	cd.addPage(new ExportConfigPage());
	cd.addPage(new PrintConfigPage());
		//The toolbar, shortcut bar, keyboard and gesture pages are in the
		//Customise window (customizeQET()), not here as well (#1319)
#ifdef QET_SPACEMOUSE_SUPPORT
	cd.addPage(new SpaceMouseConfigPage());
#endif

	if (focus_materials_list) {
		general_page->focusMaterialsListSettings();
	}

	// associates the dialog with a possible parent widget
	// associe le dialogue a un eventuel widget parent
	if (parent_widget) {
		cd.setParent(parent_widget, cd.windowFlags());
		cd.setMaximumWidth(std::min(parent_widget->width(),
									 (int)(0.94 * MachineInfo::instance()->i_max_available_width())));
		cd.setMaximumHeight(std::min(parent_widget->height(),
									  (int)(0.94 * MachineInfo::instance()->i_max_available_height())));
	}

	// display the dialog then avoid linking it to any parent widget
	// affiche le dialogue puis evite de le lier a un quelconque widget parent
	cd.exec();
	cd.setParent(nullptr, cd.windowFlags());
	settingsChosen();
}

/**
	@brief QETApp::settingsChosen
	A window changed the settings: what is open follows them
*/
void QETApp::settingsChosen()
{
	emit textGridChanged();
	for (QETDiagramEditor *editor : diagramEditors())
		editor->updateLiveCheck();
	const auto projects = registeredProjects();
	for (QETProject *project : projects)
	{
		emit project->settingsChanged();
			//The size of a terminal plan can change with them
		for (Diagram *diagram : project->builtFolios())
		{
			diagram->refreshTerminalStripPlans();
			diagram->update();
		}
	}

#ifdef QET_SPACEMOUSE_SUPPORT
	if (m_space_mouse_listener) {
		m_space_mouse_listener->reloadSettings();
	}
#endif
}

namespace {
QString partLabel(ConfigProfile::Part part);
}

/**
	@brief QETApp::chooseWorkflow
	Open the Workflow window, a list of saved settings, and use the one
	picked (discussion #2351). QElectroTech only closes when one of the
	settings that change is read at start.
*/
void QETApp::chooseWorkflow()
{
	QWidget *parent_widget = qApp->activeWindow();
	WorkflowDialog dialog;
		//Same reason as the configuration dialog (#527)
	dialog.setWindowModality(Qt::ApplicationModal);
	if (parent_widget) {
		dialog.setParent(parent_widget, dialog.windowFlags());
	}
	const bool picked = dialog.exec() == QDialog::Accepted;
	dialog.setParent(nullptr, dialog.windowFlags());
	if (!picked) return;

	const QString title = tr("Workflow", "message box title");
	const QString path = dialog.path();
	const bool restart = !path.isEmpty()
			&& WorkflowPresets::needsRestart(path);

	const auto parts = WorkflowPresets::savedParts(dialog.name());
	QStringList question;
	if (path.isEmpty()) {
		question << tr("“%1” will replace some of your settings.")
			    .arg(dialog.name());
	} else if (parts.contains(ConfigProfile::Part::Folders)) {
		question << tr("Your settings will be replaced with those saved "
			       "in “%1”.").arg(dialog.name());
	} else {
		QStringList labels{tr("“%1” will replace your settings for:")
				   .arg(dialog.name())};
		for (ConfigProfile::Part part : parts)
			labels << QStringLiteral("• ") + partLabel(part);
		question << labels.join(QLatin1Char('\n'));
	}
	question << (WorkflowPresets::hasMine()
			? tr("Changes you have not saved as a workflow will be "
			     "lost.")
			: tr("Your current settings are first saved as “%1”, so "
			     "that you can go back.")
			  .arg(WorkflowPresets::mine()));
	question << tr("Options kept in a project, such as automatic wires, "
		       "change for new projects only.");
	if (restart)
		question << tr("QElectroTech will then close. Start it again to "
			       "use the new settings.");
	question << tr("Do you want to continue?");
	if (QET::QetMessageBox::question(parent_widget, title,
			question.join(QStringLiteral("\n\n")),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::No) != QMessageBox::Yes) return;

	bool used = path.isEmpty() || WorkflowPresets::canUse(path);
		//As in importConfiguration(): once every editor is closed, so
		//that none saves its settings over the new ones
	if (used && restart && !closeEveryEditor()) return;
	if (used)
		used = path.isEmpty() ? WorkflowPresets::use(dialog.kind())
				      : WorkflowPresets::use(path);
	if (!used) {
		QET::QetMessageBox::critical(parent_widget, title,
				tr("“%1” could not be used. Your settings are "
				   "unchanged.").arg(dialog.name()));
		return;
	}
		//Saved again on exit: the new ones, not those of before
	QET::loadCustomColors();
	if (restart) qApp->quit();
	else settingsChosen();
}

/**
	@brief QETApp::customizeQET
	Open the Customise window: the toolbar, shortcut bar, keyboard and
	gesture pages of the configuration dialog, as tabs of one window.
	@param tab : the tab to show first
*/
void QETApp::customizeQET(int tab)
{
	QWidget *parent_widget = qApp->activeWindow();

	CustomizeDialog dialog;
		//Same reason as the configuration dialog (#527)
	dialog.setWindowModality(Qt::ApplicationModal);
	dialog.addPage(new ToolbarsConfigPage());
	dialog.addPage(new ToolbarCommandsConfigPage());
	dialog.addPage(new ShortcutBarConfigPage());
	dialog.addPage(new ShortcutsConfigPage());
	dialog.addPage(new GesturesConfigPage());
	if (auto *tabs = dialog.findChild<QTabWidget *>(QStringLiteral("customizeTabs"))) {
		tabs->setCurrentIndex(tab);
	}
	QET::trackDialogGeometry(&dialog);

	if (parent_widget) {
		dialog.setParent(parent_widget, dialog.windowFlags());
	}
	dialog.exec();
	dialog.setParent(nullptr, dialog.windowFlags());
}

namespace {
/**
	@brief partLabel
	@return the name of @a part shown to the user
*/
QString partLabel(ConfigProfile::Part part)
{
	switch (part) {
		case ConfigProfile::Part::Controls:
			return QETApp::tr("Toolbars, keyboard shortcuts, mouse and trackpad gestures");
		case ConfigProfile::Part::NewProject:
			return QETApp::tr("Defaults for new projects: folio, title block, "
							  "wires, numbering");
		case ConfigProfile::Part::Other:
			return QETApp::tr("All other settings: appearance, grid, language...");
		case ConfigProfile::Part::Folders:
			return QETApp::tr("Folders of the collections");
	}
	return QString();
}

/**
	@brief choosePartsToSave
	Ask which parts of the settings to save, all of them ticked to begin
	with.
	@return the parts chosen, or an empty list if the user cancelled
*/
QList<ConfigProfile::Part> choosePartsToSave(QWidget *parent,
		QString *name = nullptr)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(QETApp::tr("Save settings as...", "dialog title"));

	auto *layout = new QVBoxLayout(&dialog);
	QLineEdit *name_edit = nullptr;
	QLabel *refused = nullptr;	//why the name cannot be used
	if (name) {
		name_edit = new QLineEdit(*name, &dialog);
		name_edit->selectAll();
		auto *form = new QFormLayout();
		form->addRow(QETApp::tr("Name of the workflow:"), name_edit);
		layout->addLayout(form);
		refused = new QLabel(&dialog);
		refused->setWordWrap(true);
		layout->addWidget(refused);
	}
	layout->addWidget(new QLabel(QETApp::tr("Settings to save:"), &dialog));

	QMap<ConfigProfile::Part, QCheckBox *> boxes;
	for (ConfigProfile::Part part : ConfigProfile::choosableParts()) {
		auto *box = new QCheckBox(partLabel(part), &dialog);
		box->setChecked(true);
		layout->addWidget(box);
		boxes.insert(part, box);
	}

	auto *note = new QLabel(QETApp::tr("The folders of your collections are "
									   "saved only when every part is ticked."),
							&dialog);
	note->setWordWrap(true);
	layout->addWidget(note);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok
										 | QDialogButtonBox::Cancel,
										 &dialog);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

		//Nothing ticked, nothing to save
	auto update_ok = [&boxes, buttons, name_edit, refused]() {
		bool any = false;
		bool every = true;
		for (QCheckBox *box : std::as_const(boxes)) {
			any = any || box->isChecked();
			every = every && box->isChecked();
		}
		bool named = true;
		if (name_edit) {
			const QString text = name_edit->text().trimmed();
			QString why;
			if (WorkflowPresets::isReadyMade(text))
				why = QETApp::tr("This name is taken by a workflow "
						 "of QElectroTech.");
			else if (WorkflowPresets::isMine(text) && !every)
				why = QETApp::tr("“%1” is the copy to go back to: "
						 "it needs every part.").arg(text);
			else if (!text.isEmpty()
					&& !WorkflowPresets::isValidName(text))
				why = QETApp::tr("A file cannot have this name.");
			refused->setText(why);
			refused->setVisible(!why.isEmpty());
			refused->window()->adjustSize();
			named = !text.isEmpty() && why.isEmpty();
		}
		buttons->button(QDialogButtonBox::Ok)->setEnabled(any && named);
	};
		//A workflow saved again keeps the parts it was saved with. With
		//another name typed after, every part is proposed again.
	auto name_changed = [&boxes, name_edit, update_ok,
			     from_saved = false]() mutable {
		auto parts = WorkflowPresets::savedParts(
				name_edit->text().trimmed());
		const bool saved = !parts.isEmpty();
		if (!saved) parts = ConfigProfile::choosableParts();
		if (saved || from_saved)
			for (auto it = boxes.cbegin() ; it != boxes.cend() ; ++it)
				it.value()->setChecked(parts.contains(it.key()));
		from_saved = saved;
		update_ok();
	};
	if (name_edit) {
		QObject::connect(name_edit, &QLineEdit::textChanged,
				&dialog, name_changed);
		emit name_edit->textChanged(name_edit->text());
	}
	for (QCheckBox *box : std::as_const(boxes)) {
		QObject::connect(box, &QCheckBox::toggled, &dialog, update_ok);
	}

	if (dialog.exec() != QDialog::Accepted) {
		return {};
	}
	if (name) *name = name_edit->text().trimmed();

	QList<ConfigProfile::Part> parts;
	for (ConfigProfile::Part part : ConfigProfile::choosableParts()) {
		if (boxes.value(part)->isChecked()) {
			parts << part;
		}
	}
	return parts;
}
}

/**
	@brief QETApp::saveWorkflow
	Save the settings as a workflow the user names, @p name proposed
	@return its name, empty when nothing was saved
*/
QString QETApp::saveWorkflow(QWidget *parent, QString name)
{
	const auto parts = choosePartsToSave(parent, &name);
	if (parts.isEmpty()) return QString();
	const QString title = tr("Workflow", "message box title");
	if (QFile::exists(WorkflowPresets::file(name))
		&& QET::QetMessageBox::question(parent, title,
				tr("Replace the workflow “%1” with your current "
				   "settings?").arg(name),
				QMessageBox::Yes | QMessageBox::No,
				QMessageBox::No) != QMessageBox::Yes)
		return QString();
	if (WorkflowPresets::save(name, parts)) return name;
	QET::QetMessageBox::critical(parent, title,
			tr("Cannot save the settings to “%1”.")
			.arg(WorkflowPresets::file(name)));
	return QString();
}

/**
	@brief QETApp::exportConfiguration
	Save the settings of QElectroTech to a file the user chooses, to keep
	them as a named profile or copy them to another computer (discussion
	#610). The file is always written in the ini format, whatever the
	platform stores its live settings in, so a profile saved on Windows
	loads on Linux and macOS. See ConfigProfile for the keys left out.

	The user first chooses which parts of the settings to save, to share
	the defaults for new projects alone for example (discussion #1405).
*/
void QETApp::exportConfiguration()
{
	QWidget *parent_widget = qApp->activeWindow();

	const QList<ConfigProfile::Part> parts = choosePartsToSave(parent_widget);
	if (parts.isEmpty()) {
		return;
	}

	QString path = QFileDialog::getSaveFileName(
				parent_widget,
				tr("Save settings as...", "dialog title"),
				QString(),
				tr("QElectroTech settings (*.conf)", "file dialog filter"));
	if (path.isEmpty()) {
		return;
	}
	if (!path.endsWith(QLatin1String(".conf"), Qt::CaseInsensitive)) {
		path += QLatin1String(".conf");
	}

	QSettings live_settings;
	QSettings file_settings(path, QSettings::IniFormat);
	ConfigProfile::exportTo(live_settings, file_settings, parts);

	if (file_settings.status() != QSettings::NoError) {
		QET::QetMessageBox::critical(
					parent_widget,
					tr("Error", "message box title"),
					tr("Cannot save the settings to “%1”.").arg(path));
	}
}

/**
	@brief QETApp::importConfiguration
	Replace the settings of QElectroTech with a file saved by
	exportConfiguration(), then close QElectroTech. A file holding only
	some parts of the settings replaces only those parts. A file holding
	only the defaults for new projects needs no restart: they are read
	again for every new project.

	The settings are read by each part of QElectroTech when it starts, and
	there is no signal telling all of them that a setting changed, so the
	new settings are applied by starting QElectroTech again. That restart
	is left to the user: a second copy started from here would find this
	one still running, hand its arguments over to it and exit (main.cpp).
*/
void QETApp::importConfiguration()
{
	QWidget *parent_widget = qApp->activeWindow();

	const QString path = QFileDialog::getOpenFileName(
				parent_widget,
				tr("Load settings...", "dialog title"),
				lastFileDir(QString()),
				tr("QElectroTech settings (*.conf)", "file dialog filter"));
	if (path.isEmpty()) {
		return;
	}
	rememberFileDir(path);

	QSettings file_settings(path, QSettings::IniFormat);
	const QList<ConfigProfile::Part> parts = ConfigProfile::partsOf(file_settings);
	if (file_settings.status() != QSettings::NoError
		|| !ConfigProfile::isProfile(file_settings)
		|| parts.isEmpty())
	{
		QET::QetMessageBox::critical(
					parent_widget,
					tr("Error", "message box title"),
					tr("“%1” is not a settings file saved by QElectroTech.").arg(path));
		return;
	}

	const bool complete = parts.contains(ConfigProfile::Part::Folders);
	const bool restart = ConfigProfile::needsRestart(parts);
	QString question;
	if (complete) {
		question = tr("These settings will replace your current ones, except the "
					  "window layout, the recent files and the last folders "
					  "used.\n"
					  "\n"
					  "QElectroTech will then close. Start it again to use the new "
					  "settings.\n"
					  "\n"
					  "Do you want to continue?");
	} else {
		QStringList labels;
		for (ConfigProfile::Part part : parts) {
			labels << QStringLiteral("• ") + partLabel(part);
		}
		question = tr("These settings will replace your current ones for:\n"
					  "%1\n"
					  "All your other settings are kept.")
				   .arg(labels.join(QLatin1Char('\n')));
		question += QStringLiteral("\n\n");
		question += restart
				? tr("QElectroTech will then close. Start it again to use the new "
					 "settings.")
				: tr("Projects already open keep their own defaults.");
		question += QStringLiteral("\n\n") + tr("Do you want to continue?");
	}

		//Said before anything closes: once the last window is closed,
		//QElectroTech quits by itself (checkRemainingWindows()).
	const auto answer = QET::QetMessageBox::question(
				parent_widget,
				tr("Load settings", "message box title"),
				question,
				QMessageBox::Yes | QMessageBox::No,
				QMessageBox::No);
	if (answer != QMessageBox::Yes) {
		return;
	}

	if (!restart) {
		QSettings live_settings;
		ConfigProfile::importFrom(file_settings, live_settings);
		QET::QetMessageBox::information(
					parent_widget,
					tr("Load settings", "message box title"),
					tr("The settings are loaded. They are used for the next "
					   "new project."));
		return;
	}

		//Asks to save any modified project, as quitQET() does. The settings
		//are only replaced once every editor is closed, so that the editors
		//saving their own settings on close cannot overwrite them, and a
		//cancelled close leaves them untouched.
	if (!closeEveryEditor()) {
		return;
	}

	QSettings live_settings;
	ConfigProfile::importFrom(file_settings, live_settings);
		//~QETApp() saves the colour dialog's custom colours on exit: load
		//the profile's into it first, or the old ones overwrite them
	QET::loadCustomColors();
	qApp->quit();
}

/**
	@brief QETApp::aboutQET
	Open the dialog about qet.
*/
void QETApp::aboutQET()
{
	AboutQETDialog aqd(qApp->activeWindow());
#ifdef Q_OS_MACOS
	aqd.setWindowFlags(Qt::Sheet);
#endif
	aqd.exec();
}

/**
	@brief QETApp::floatingToolbarsAndDocksForMainWindow
	\~French
	\~ @param window :
	window where you have to find the toolbars and floating dock
	\~French fenetre dont il faut trouver les barres d'outils et dock flottants
	\~ @return the window's toolbars and floating dock
	\~French les barres d'outils et dock flottants de la fenetre
*/
QList<QWidget *> QETApp::floatingToolbarsAndDocksForMainWindow(
		QMainWindow *window) const
{
	QList<QWidget *> widgets;
	foreach(QWidget *qw, qApp->topLevelWidgets()) {
		if (!qw -> isWindow()) continue;
		if (qobject_cast<QToolBar *>(qw)
			|| qobject_cast<QDockWidget *>(qw)) {
			if (qw -> parent() == window) widgets << qw;
		}
	}
	return(widgets);
}


/**
	@brief QETApp::applyDirectoryArguments
	Apply the folder options (--common-elements-dir=, --common-tbt-dir=,
	--config-dir=, --data-dir=, --lang-dir=) of @p arguments. Static, so
	the headless export and --run in main() can apply them too: they
	return before a QETApp exists.
*/
void QETApp::applyDirectoryArguments(const QETArguments &arguments)
{
#ifdef QET_ALLOW_OVERRIDE_CED_OPTION
	if (arguments.commonElementsDirSpecified()) {
		overrideCommonElementsDir(arguments.commonElementsDir());
	}
#endif
#ifdef QET_ALLOW_OVERRIDE_CTBTD_OPTION
	if (arguments.commonTitleBlockTemplatesDirSpecified()) {
		overrideCommonTitleBlockTemplatesDir(
				arguments.commonTitleBlockTemplatesDir());
	}
#endif
#ifdef QET_ALLOW_OVERRIDE_CD_OPTION
	if (arguments.configDirSpecified()) {
		overrideConfigDir(arguments.configDir());
	}
#endif
#ifdef QET_ALLOW_OVERRIDE_DD_OPTION
	if (arguments.dataDirSpecified()) {
		overrideDataDir(arguments.dataDir());
	}
#endif

	if (arguments.langDirSpecified()) {
		overrideLangDir(arguments.langDir());
	}
}

/**
	@brief QETApp::parseArguments
	Parse the following arguments:
	  - --common-elements-dir=
	  - --config-dir
	  - --data-dir
	  - --help
	  - --version
	  - -v
	  - --license

	The other arguments are normally file paths.
	If they exist, they are just stored in the arguments_files_ attribute.
	Otherwise, they are stored in the arguments_options_ attribute.
	\~French
	Parse les arguments suivants :
	  - --common-elements-dir=
	  - --config-dir
	  - --data-dir
	  - --help
	  - --version
	  - -v
	  - --license

	Les autres arguments sont normalement des chemins de fichiers.
	S'ils existent, ils sont juste memorises dans l'attribut arguments_files_.
	Sinon, ils sont memorises dans l'attribut arguments_options_.
*/
void QETApp::parseArguments()
{
	// get the arguments
	// recupere les arguments
	QList<QString> arguments_list(qApp->arguments());

	// remove the first argument: this is the binary file
	// enleve le premier argument : il s'agit du fichier binaire
	arguments_list.takeFirst();

	// analyze the arguments
	// analyse les arguments
	qet_arguments_ = QETArguments(arguments_list);
	applyDirectoryArguments(qet_arguments_);

	if (qet_arguments_.printLicenseRequested()) {
		printLicense();
		non_interactive_execution_ = true;
	}
	if (qet_arguments_.printHelpRequested()) {
		printHelp();
		non_interactive_execution_ = true;
	}
	if (qet_arguments_.printVersionRequested()) {
		printVersion();
		non_interactive_execution_ = true;
	}
}

/**
	@brief QETApp::initSplashScreen
	Initializes the splash screen if and only if the execution is
	interactive. Otherwise, the splash_screen_ attribute is 0.
	\~French Initialise le splash screen si et seulement si l'execution est
	interactive. Autrement, l'attribut splash_screen_ vaut 0.
*/
void QETApp::initSplashScreen()
{
	if (non_interactive_execution_) return;
	m_splash_screen = new QSplashScreen(QPixmap(":/ico/app/splash.png"));
	m_splash_screen -> show();
	setSplashScreenStep(tr("Loading...", "splash screen caption"));
}

/**
	@brief QETApp::setSplashScreenStep
	Changes the text of the splash screen and takes events into account.
	If the application is running non-interactively,
	this method does nothing.
	\~French Change le texte du splash screen et prend en compte les
	evenements. Si l'application s'execute de facon non interactive,
	cette methode ne fait rien.
	\~ @param message : the text of the splash screen
	\~French
*/
void QETApp::setSplashScreenStep(const QString &message) {
	if (!m_splash_screen) return;
	if (!message.isEmpty()) {
		m_splash_screen -> showMessage(message,
						   Qt::AlignBottom | Qt::AlignLeft);
	}
	qApp->processEvents();
}

/**
	@brief QETApp::initLanguage
	Determine and apply the language to use for the application
	\~French Determine et applique le langage a utiliser pour l'application
*/
void QETApp::initLanguage()
{
	setLanguage(langFromSetting());
}

/**
	@brief QETApp::initFonts
	Setup the fonts to use in the application
*/
void QETApp::initFonts()
{
	QStringList fonts = {

        /** "Liberation Fonts" Font Software is licensed under the SIL Open Font License, Version 1.1

			See the file "fonts/liberation-fonts.LICENSE" for license information. */
		":/fonts/LiberationMono-Regular.ttf",
		":/fonts/LiberationMono-Bold.ttf",
		":/fonts/LiberationMono-Italic.ttf",
		":/fonts/LiberationMono-BoldItalic.ttf",
		":/fonts/LiberationSans-Regular.ttf",
		":/fonts/LiberationSans-Bold.ttf",
		":/fonts/LiberationSans-Italic.ttf",
		":/fonts/LiberationSans-BoldItalic.ttf",
		":/fonts/LiberationSerif-Regular.ttf",
		":/fonts/LiberationSerif-Bold.ttf",
		":/fonts/LiberationSerif-Italic.ttf",
		":/fonts/LiberationSerif-BoldItalic.ttf",

        /** "osifont" Font Software is licensed under the GNU GENERAL PUBLIC LICENSE, Version 3
		    As a special exception, if you create a document which uses this font, and embed this font or unaltered
			portions of this font into the document, this font does not by itself cause the resulting document to be
			covered by the GNU General Public License. This exception does not however invalidate any other reasons why
			the document might be covered by the GNU General Public License. If you modify this font, you may extend
			this exception to your version of the font, but you are not obligated to do so. If you do not wish to do so,
			delete this exception statement from your version.

			See the file "fonts/osifont.LICENSE" for license information. */
		":/fonts/osifont.ttf",
		":/fonts/osifont-italic.ttf",	
	};

	for (const QString &font : fonts) {
		if (QFontDatabase::addApplicationFont(font) == -1) {
			qWarning() << "Failed to load font:" << font;
		}
	}
}

/**
	@brief QETApp::initIconTheme
	Register QET's two icon themes ("qet" and "qet-dark", see
	misc/make_icon_themes.py and ico/icon-themes.qrc) and pick the one
	matching the current palette. Must run before QET::Icons::initIcons(),
	which looks icons up by name.
*/
void QETApp::initIconTheme()
{
	QStringList paths = QIcon::themeSearchPaths();
	paths.prepend(QStringLiteral(":/ico/themes"));
	QIcon::setThemeSearchPaths(paths);
	applyIconTheme(qApp->palette());
}

/**
	@brief QETApp::applyIconTheme
	Select "qet-dark" for a dark palette, "qet" otherwise. Icons created
	with QIcon::fromTheme() re-resolve on their next paint, so this can be
	called again whenever the palette changes.
*/
void QETApp::applyIconTheme(const QPalette &palette)
{
	QIcon::setThemeName(QET::Palette::isDark(palette)
	                    ? QStringLiteral("qet-dark")
	                    : QStringLiteral("qet"));
}

/**
	@brief QETApp::initStyle
	Setup the gui style
*/
void QETApp::initStyle()
{
	// Wrap the running style so icons get a hover state (see qetstyle.h).
	// The proxy keeps the base style's object name, so the Fusion checks
	// below still see "fusion".
	if (!qobject_cast<QETStyle *>(qApp->style()))
		qApp->setStyle(new QETStyle(QStyleFactory::create(qApp->style()->objectName())));

	initial_palette_ = qApp->palette();

#ifdef Q_OS_MACOS
	// main.cpp forces the Fusion style on macOS, but the palette Qt hands
	// us there is the one its platform theme builds for the native style:
	// Window, Button and Base share one color, and in dark mode the
	// Inactive ButtonText is black. Fusion draws its frames, gradients and
	// combo box text from those roles, so controls lose their edges and
	// combo text goes black once the window loses focus. Replace it with a
	// palette laid out the way Fusion expects (see qetpalette.h).
	//
	// macOS only: on Linux, Fusion is Qt's default style on desktops
	// without a platform theme, and the palette there carries the user's
	// desktop colors, which must stay in effect. Making Fusion and this
	// palette the default everywhere is discussed in #870.
	if (QET::Palette::styleIsFusion(qApp->style()))
		initial_palette_ = QET::Palette::forFusion(initial_palette_);
#endif
	applyIconTheme(initial_palette_);

	//Apply or not the system style
	QSettings settings;
	if (settings.value("usesystemcolors", true).toBool()) {
		useSystemPalette(true);
	} else if (settings.contains("customapplicationcolor")) {
		useCustomPalette(QColor(settings.value("customapplicationcolor").toString()));
	} else {
		useSystemPalette(false);
	}

#if defined(Q_OS_MACOS) && QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
	// Setting an application palette stops Qt from following the OS
	// light/dark switch on its own, so follow it here. The platform accent
	// color is not reachable any more at this point; the palette's own
	// selection blue is used instead.
	connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this,
	        [this](Qt::ColorScheme scheme)
	{
		if (!QET::Palette::styleIsFusion(qApp->style()))
			return;
		QSettings settings;
		// A custom color keeps its palette whatever the OS does; it also
		// requests its own color scheme, which lands here too.
		if (!settings.value("usesystemcolors", true).toBool()
		    && settings.contains("customapplicationcolor"))
			return;
		initial_palette_ = scheme == Qt::ColorScheme::Dark
		                   ? QET::Palette::fusionDark()
		                   : QET::Palette::fusionLight();
		applyIconTheme(initial_palette_);
		useSystemPalette(settings.value("usesystemcolors", true).toBool());
	});
#endif
}

/**
	@brief QETApp::initConfiguration
	Reads and takes into account the configuration of the application.
	This method will create, if necessary:
	  - the configuration folder
	  - the folder of the personal collection
	  - the directory for custom title blocks
	\~French
	Lit et prend en compte la configuration de l'application.
	Cette methode creera, si necessaire :
	  - le dossier de configuration
	  - le dossier de la collection perso
	  - the directory for custom title blocks
*/
void QETApp::initConfiguration()
{
	// create configuration files if necessary
	// cree les dossiers de configuration si necessaire
	QDir config_dir(QETApp::configDir());
	if (!config_dir.exists()) config_dir.mkpath(QETApp::configDir());

	// we definitely need the dataDir for log files and element cache
	// Nous avons absolument besoin du répertoire dataDir pour
	// les fichiers journaux et le cache des éléments.
	QDir data_dir(QETApp::dataDir());
	if (!data_dir.exists()) data_dir.mkpath(QETApp::dataDir());

	QDir custom_elements_dir(QETApp::customElementsDir());
	if (!custom_elements_dir.exists())
		custom_elements_dir.mkpath(QETApp::customElementsDir());

	QDir company_elements_dir(QETApp::companyElementsDir());
	if (!company_elements_dir.exists())
		company_elements_dir.mkpath(QETApp::companyElementsDir());

	QDir company_tbt_dir(QETApp::companyTitleBlockTemplatesDir());
	if (!company_tbt_dir.exists())
		company_tbt_dir.mkpath(QETApp::companyTitleBlockTemplatesDir());

	QDir custom_tbt_dir(QETApp::customTitleBlockTemplatesDir());
	if (!custom_tbt_dir.exists())
		custom_tbt_dir.mkpath(QETApp::customTitleBlockTemplatesDir());

	QDir macros_dir(QETApp::userMacrosDir());
	if (!macros_dir.exists())
		macros_dir.mkpath(QETApp::userMacrosDir());

	/* recent files
	 * note:
	 *  icons must be initialized before these instructions
	 *  (which create menus internally)
	 *
	 * fichiers recents
	 * note :
	 *  les icones doivent etre initialisees avant ces instructions
	 *  (qui creent des menus en interne)
	*/
	m_projects_recent_files = new RecentFiles("projects");
	m_projects_recent_files -> setIconForFiles(QET::Icons::ProjectFile);
	m_elements_recent_files = new RecentFiles("elements");
	m_elements_recent_files -> setIconForFiles(QET::Icons::Element);
}

/**
	@brief QETApp::initSystemTray
	Build the icon in the systray and its menu
	\~French Construit l'icone dans le systray et son menu
*/
void QETApp::initSystemTray()
{
	setSplashScreenStep(tr("Loading... Systray icon",
				   "splash screen caption"));
	// initialization of the icon menus in the systray
	// initialisation des menus de l'icone dans le systray
	menu_systray = new QMenu(tr("QElectroTech", "systray menu title"));

	quitter_qet       = new QAction(QET::Icons::ApplicationExit,
					tr("&Quit"),this);
	reduce_appli      = new QAction(QET::Icons::Hide,
					tr("&Hide"),this);
	restore_appli     = new QAction(QET::Icons::Restore,
					tr("&Show"),this);
	reduce_diagrams   = new QAction(QET::Icons::Hide,
					tr("&Hide diagram editor"),
					this);
	restore_diagrams  = new QAction(QET::Icons::Restore,
					tr("&Show diagram editors"),
					this);
	reduce_elements   = new QAction(QET::Icons::Hide,
					tr("&Hide element editor"),
					this);
	restore_elements  = new QAction(QET::Icons::Restore,
					tr("&Show element editor"),
					this);
	reduce_templates  = new QAction(QET::Icons::Hide,
					tr("&Hide title block template editor",
					   "systray submenu entry"), this);
	restore_templates = new QAction(QET::Icons::Restore,
					tr("&Show title block template editors",
					   "systray submenu entry"), this);
	new_diagram       = new QAction(QET::Icons::WindowNew,
					tr("&New diagram editor"),this);
	new_element       = new QAction(QET::Icons::WindowNew,
					tr("&New element editor"),this);

	quitter_qet   -> setStatusTip(tr("Closes QElectroTech"));
	reduce_appli  -> setToolTip(tr("Reduces QElectroTech into the systray"));
	restore_appli -> setToolTip(tr("Restore QElectroTech"));

	connect(quitter_qet, &QAction::triggered, this, &QETApp::quitQET);
	connect(reduce_appli, &QAction::triggered, this, &QETApp::reduceEveryEditor);
	connect(restore_appli, &QAction::triggered, this, &QETApp::restoreEveryEditor);
	connect(reduce_diagrams, &QAction::triggered, this, &QETApp::reduceDiagramEditors);
	connect(restore_diagrams, &QAction::triggered, this, &QETApp::restoreDiagramEditors);
	connect(reduce_elements, &QAction::triggered, this, &QETApp::reduceElementEditors);
	connect(restore_elements, &QAction::triggered, this, &QETApp::restoreElementEditors);
	connect(reduce_templates, &QAction::triggered, this, &QETApp::reduceTitleBlockTemplateEditors);
	connect(restore_templates, &QAction::triggered, this, &QETApp::restoreTitleBlockTemplateEditors);
	connect(new_diagram, &QAction::triggered, this, &QETApp::newDiagramEditor);
	connect(new_element, &QAction::triggered, this, &QETApp::newElementEditor);

	// initialization of the systray icon
	// initialisation de l'icone du systray
	//Pixels only: the logo comes from QElectroTech's own icon theme,
	//bundled in its resources, so it carries the theme name "qet".
	//On Linux the tray (StatusNotifierItem) then sends only that name,
	//which the panel -- another process, without those resources --
	//cannot resolve, and the slot stays empty. Each size at a device
	//pixel ratio of 1, so a HiDPI screen does not double them.
	QIcon tray_icon;
	for (int size : {16, 22, 24, 32, 48, 64, 128, 256}) {
		const QPixmap pixmap = QET::Icons::QETLogo.pixmap(QSize(size, size), 1.0);
		if (!pixmap.isNull())
			tray_icon.addPixmap(pixmap);
	}
	m_qsti = new QSystemTrayIcon(tray_icon.isNull() ? QET::Icons::QETLogo : tray_icon, this);
	m_qsti -> setToolTip(tr("QElectroTech", "systray icon tooltip"));
	connect(m_qsti, &QSystemTrayIcon::activated, this, &QETApp::systray);
	m_qsti -> setContextMenu(menu_systray);
	m_qsti -> show();
}

/**
	Add a list of \a windows to \a menu.
	This template function assumes it will be given a QList of pointers to
	objects inheriting the QMainWindow class.
	T the class inheriting QMainWindow
	@param menu the menu windows will be added to
	@param windows A list of top-level windows.
*/
template <class T> void QETApp::addWindowsListToMenu(
		QMenu *menu, const QList<T *> &windows) {
	menu -> addSeparator();
	foreach (QMainWindow *window, windows) {
		QAction *current_menu = menu -> addAction(window -> windowTitle());
		current_menu -> setCheckable(true);
		current_menu -> setChecked(window -> isVisible());
		connect(current_menu, &QAction::triggered, &signal_map, qOverload<>(&QSignalMapper::map));
		signal_map.setMapping(current_menu, window);
	}
}

/**
	@brief QETApp::projectIdFromString
	@param url The location of a collection item (title block template,
	element, category, ...).
	@return the id of the project mentionned in the URL,
	or -1 if none could be found.
*/
int QETApp::projectIdFromString(const QString &url) {
	QRegularExpression embedded(
				"^project(?<project_id>[0-9]+)\\+embed.*$",
				QRegularExpression::CaseInsensitiveOption);
	if (!embedded.isValid())
	{
		qWarning() <<QObject::tr("this is an error in the code")
			  << embedded.errorString()
			  << embedded.patternErrorOffset();
		return(-1);
	}
	QRegularExpressionMatch match = embedded.match(url);
	if (!match.hasMatch())
	{
		qDebug()<<"no Match => return"
			   <<url;
		return(-1);
	}
	bool conv_ok = false;
	int project_id = match.captured("project_id").toUInt(&conv_ok);
	if (conv_ok) {
		return(project_id);
	}
	return(-1);
}

/**
	@brief QETApp::projectFromString
	@param url The location of a collection item (title block template,
	element, category, ...).
	@return the project mentionned in the URL, or 0 if none could be
	found.
*/
QETProject *QETApp::projectFromString(const QString &url) {
	int project_id = projectIdFromString(url);
	if (project_id == -1) return(nullptr);
	return(project(project_id));
}

/**
	@brief QETApp::buildSystemTrayMenu
	builds the icon menu in the systray
	\~French construit le menu de l'icone dans le systray
*/
void QETApp::buildSystemTrayMenu()
{
	menu_systray -> clear();

	// get editors
	// recupere les editeurs
	QList<QETDiagramEditor *> diagrams = diagramEditors();
	QList<QETElementEditor *> elements = elementEditors();
	QList<QETTitleBlockTemplateEditor *> tbtemplates = titleBlockTemplateEditors();
	fetchWindowStats(diagrams, elements, tbtemplates);

	// add reduce / restore button to menu
	// ajoute le bouton reduire / restaurer au menu
	menu_systray -> addAction(every_editor_reduced ? restore_appli : reduce_appli);

	// add schema editors in a submenu
	// ajoute les editeurs de schemas dans un sous-menu
	QMenu *diagrams_submenu = menu_systray -> addMenu(tr("Diagram editors"));
	diagrams_submenu -> addAction(reduce_diagrams);
	diagrams_submenu -> addAction(restore_diagrams);
	diagrams_submenu -> addAction(new_diagram);
	reduce_diagrams -> setEnabled(!diagrams.isEmpty() && !every_diagram_reduced);
	restore_diagrams -> setEnabled(!diagrams.isEmpty() && !every_diagram_visible);
	addWindowsListToMenu<QETDiagramEditor>(diagrams_submenu, diagrams);

	// add item editors to the menu
	// ajoute les editeurs d'elements au menu
	QMenu *elements_submenu = menu_systray -> addMenu(tr("Element editors"));
	elements_submenu -> addAction(reduce_elements);
	elements_submenu -> addAction(restore_elements);
	elements_submenu -> addAction(new_element);
	reduce_elements -> setEnabled(!elements.isEmpty() && !every_element_reduced);
	restore_elements -> setEnabled(!elements.isEmpty() && !every_element_visible);
	elements_submenu -> addSeparator();
	addWindowsListToMenu<QETElementEditor>(elements_submenu, elements);

	// add title block template editors in a submenu
	// add title block template editors in a submenu
	QMenu *tbtemplates_submenu = menu_systray -> addMenu(tr("Title block template editors",
								"systray menu entry"));
	tbtemplates_submenu -> addAction(reduce_templates);
	tbtemplates_submenu -> addAction(restore_templates);
	reduce_templates  -> setEnabled(!tbtemplates.isEmpty() && !every_template_reduced);
	restore_templates -> setEnabled(!tbtemplates.isEmpty() && !every_template_visible);
	addWindowsListToMenu<QETTitleBlockTemplateEditor>(tbtemplates_submenu, tbtemplates);

	// add the exit button to the menu
	// ajoute le bouton quitter au menu
	menu_systray -> addSeparator();
	menu_systray -> addAction(quitter_qet);
}

/**
	@brief QETApp::checkBackupFiles
	Check for backup files.
	If backup was found, open a dialog and ask user what to do.
*/
void QETApp::checkBackupFiles()
{
	QList<KAutoSaveFile *> stale_files = KAutoSaveFile::allStaleFiles();

	//Remove from the list @stale_files, the stales file of opened project
	const QList<KAutoSaveFile *> sf = stale_files;
	for (KAutoSaveFile *kasf : sf)
	{
		for (QETProject *project : registeredProjects().values())
		{
			if (QET::autosaveManagedFilePath(kasf->managedFile())
				== project->filePath()) {
				stale_files.removeOne(kasf);
			}
		}
	}

		//Not asked: the backup files are kept, and offered again once the
		//question is switched back on
	QSettings settings;
	if (!settings.value(QStringLiteral("projects/offer_backups"), true).toBool()) {
			//Said in the status bar, so the work to recover is not
			//forgotten
		if (!stale_files.isEmpty()) {
			const int count = stale_files.count();
			QTimer::singleShot(0, this, [this, count]() {
				const QList<QETDiagramEditor *> editors = diagramEditors();
				if (!editors.isEmpty())
					editors.first()->statusBar()->showMessage(
						tr("%n automatic backup(s) kept and not offered: Settings > General, "
						   "\"Offer to restore automatic backups at start\"", "", count),
						20000);
			});
		}
		stale_files.clear();
	}

		//The working copies left by projects open when QElectroTech did not
		//close normally (QET-SQL-FORMAT S3z3). Those with nothing to
		//recover are deleted even with the setting off; the others wait
		//for it to be turned on.
	QList<WorkingCopyRecovery::LeftWorkingCopy> working_copies =
			WorkingCopyRecovery::leftWorkingCopies(projectDataBase::workingCopyDir());
	if (!QetSettings::workingCopyRecovery()) {
		working_copies.clear();
	}

	if (!stale_files.isEmpty() || !working_copies.isEmpty()) {
		offerBackupFiles(stale_files, working_copies);
	}

	// Discussion #644 step 5 asks that the recovery prompt and the crash
	// report never show at the same time -- not that the report be dropped
	// whenever there is something to recover. Offering it here, once the
	// recovery prompt has been answered, keeps the two sequential without
	// losing the report after the most common crash there is: one with a
	// project open, which always leaves a stale file behind, so the report
	// was unreachable in exactly the case it is most wanted (issue #901).
	checkCrashDump();
}

/**
	@brief QETApp::offerBackupFiles
	Ask whether to reopen the recovery files left by a previous run, and
	open or discard them accordingly. A project can leave several recovery
	files, one per snapshot (@see QETProject::writeBackup): they are grouped
	by project, and the user picks which one to reopen, the newest by default.
	@param stale_files : the recovery files to offer
	@param working_copies : the working copies to offer, above the recovery
	files of their project. Deleted once opened, or if not picked.
*/
void QETApp::offerBackupFiles(const QList<KAutoSaveFile *> &stale_files,
			      const QList<WorkingCopyRecovery::LeftWorkingCopy> &working_copies)
{
		//Group the snapshots by the project they recover, newest first.
	QHash<QString, QList<KAutoSaveFile *>> groups;
	for (KAutoSaveFile *kasf : stale_files) {
		groups[kasf->managedFile().path()].append(kasf);
	}
	for (auto &snapshots : groups) {
		std::sort(snapshots.begin(), snapshots.end(),
			[](KAutoSaveFile *a, KAutoSaveFile *b) {
				return QFileInfo(*a).lastModified()
					 > QFileInfo(*b).lastModified();
			});
	}

	QHash<QString, WorkingCopyRecovery::LeftWorkingCopy> copy_for_key;
	QHash<QString, QDateTime> committed;
	for (const auto &copy : working_copies) {
			//Keyed as the recovery files are, by the path of a URL
		const QString key = copy.project_file.isEmpty()
				? BackupRestoreDialog::neverSavedKey(copy.path)
				: QUrl::fromLocalFile(copy.project_file).path();
			//Newest first: a second copy of the same project is older
		if (copy_for_key.contains(key)) {
			WorkingCopyRecovery::remove(copy.path);
			continue;
		}
		copy_for_key.insert(key, copy);
		committed.insert(key, copy.committed);
	}

	BackupRestoreDialog dialog(groups, nullptr, committed);
	if (dialog.exec() == QDialog::Accepted)
	{
		QList<WorkingCopyRecovery::LeftWorkingCopy> copies_to_open;
		const QStringList picked = dialog.selectedWorkingCopies();
		for (auto it = copy_for_key.constBegin(); it != copy_for_key.constEnd(); ++it) {
			if (picked.contains(it.key())) {
				copies_to_open << it.value();
			} else {
				WorkingCopyRecovery::remove(it.value().path);
			}
		}

			//The snapshots not picked are no longer needed.
		for (KAutoSaveFile *discarded : dialog.discardedFiles())
		{
			discarded->open(QIODevice::ReadWrite);
			delete discarded;
		}

		const QList<KAutoSaveFile *> to_open = dialog.selectedFiles();
		//If there are open editors, find those that are visible
		if (diagramEditors().count())
		{
			diagramEditors().first()->setVisible(true);
			diagramEditors().first()->openBackupFiles(to_open);
			diagramEditors().first()->openWorkingCopies(copies_to_open);
		}
		else
		{
			QETDiagramEditor *editor = new QETDiagramEditor();
			editor->openBackupFiles(to_open);
			editor->openWorkingCopies(copies_to_open);
		}
	}
	else //Clear backup file
	{
		for (const auto &copy : std::as_const(copy_for_key)) {
			WorkingCopyRecovery::remove(copy.path);
		}
		//Remove the stale files
		for (KAutoSaveFile *stale : stale_files)
		{
			stale->open(QIODevice::ReadWrite);
			delete stale;
		}
	}
}

/**
	@brief QETApp::checkCrashDump
	Discussion #644, step 5: if the crash handler (step 4) left an
	unretrieved dump from a previous run, offer it to the user. Only
	called from checkBackupFiles() when there was no stale project file
	to recover this run, so the two prompts never both show at once.
*/
void QETApp::checkCrashDump()
{
	QetLogger &logger = QetLogger::instance();

	// Listed once, then used both to build the contents and to delete
	// below. Re-listing after the dialog closes would delete a dump
	// written while it was open, unseen -- see clearPendingCrashDump().
	const QStringList offered = logger.pendingCrashDumpFiles();
	if (offered.isEmpty()) {
		return;
	}

	const QByteArray content = logger.pendingCrashDumpContents(offered);

	DiagnosticsReportDialog dialog(
			tr("Crash report"),
			tr("QElectroTech did not close correctly the last time it was run.\n"
			   "Here are the last messages logged before it closed — you can save them to "
			   "include them in a bug report."),
			content);
	dialog.exec();

	// Offered once, then marked retrieved -- regardless of whether the
	// user chose to save it -- so it is never offered a second time.
	logger.clearPendingCrashDump(offered);
}

/**
	@brief QETApp::showDiagnosticsReport
	Discussion #644, step 5: the manual "Help > Diagnostics > Save
	report" action. Unlike checkCrashDump(), this is about the *current*,
	still-running session, not a previous one.
*/
void QETApp::showDiagnosticsReport()
{
	const QByteArray content = QetLogger::instance().buildDiagnosticsReport();

	DiagnosticsReportDialog dialog(
			tr("Diagnostic report"),
			tr("This contains the latest log entries for this session. Please check the "
			   "contents before attaching it to a public bug report."),
			content);
	dialog.exec();
}

/**
	@brief QETApp::fetchWindowStats
	Updates the booleans concerning the state of the windows
	\~French Met a jour les booleens concernant l'etat des fenetres
	\~ @param diagrams : QList<QETDiagramEditor *>
	\~ @param elements : QList<QETElementEditor *>
	\~ @param tbtemplates : QList<QETTitleBlockTemplateEditor *>
*/
void QETApp::fetchWindowStats(
	const QList<QETDiagramEditor *> &diagrams,
	const QList<QETElementEditor *> &elements,
	const QList<QETTitleBlockTemplateEditor *> &tbtemplates
) {
	// count the number of visible diagrams
	// compte le nombre de schemas visibles
	int visible_diagrams = 0;
	foreach(QMainWindow *w, diagrams)
		if (w -> isVisible())
			++ visible_diagrams;
	every_diagram_reduced = !visible_diagrams;
	every_diagram_visible = visible_diagrams == diagrams.count();

	// count the number of visible elements
	// compte le nombre de schemas visibles
	int visible_elements = 0;
	foreach(QMainWindow *w, elements)
		if (w -> isVisible())
			++ visible_elements;
	every_element_reduced = !visible_elements;
	every_element_visible = visible_elements == elements.count();

	// count visible template editors
	int visible_templates = 0;
	foreach(QMainWindow *window, tbtemplates) {
		if (window -> isVisible())
			++ visible_templates;
	}
	every_template_reduced = !visible_templates;
	every_template_visible = visible_templates == tbtemplates.count();

	// determines if all elements are reduced
	// determine si tous les elements sont reduits
	every_editor_reduced = every_element_reduced && every_diagram_reduced;
}

#ifdef Q_OS_DARWIN
/**
	Gere les evenements, en particulier l'evenement FileOpen sous MacOs.
	Installe comme event filter sur QApplication dans main(), une fois
	QETApp construite (voir main.cpp).
	@param object Objet cible de l'evenement
	@param e Evenement a gerer
*/
bool QETApp::eventFilter(QObject *object, QEvent *e) {
	// gere l'ouverture de fichiers (sous MacOs)
	if (e -> type() == QEvent::FileOpen) {
	// nom du fichier a ouvrir
	QString filename = static_cast<QFileOpenEvent *>(e) -> file();
	openFiles(QETArguments(QStringList() << filename));
	return(true);
	} else {
	return QObject::eventFilter(object, e);
	}
}
#endif

/**
	@brief QETApp::printHelp
	Display help and usage on standard output
	\~French Affiche l'aide et l'usage sur la sortie standard
*/
void QETApp::printHelp()
{
	QString help(
		tr("Usage: ")
		+ QFileInfo(qApp->applicationFilePath()).fileName()
		+ tr(" [options] [file]...\n\n")
		+ tr("QElectroTech, an application to design electric diagrams.\n"
		"\n"
		"Available options: \n"
		"  --help                        Display this help\n"
		"  -v, --version                 Display the version\n"
		"  --license                     Display the license\n")
#ifdef QET_ALLOW_OVERRIDE_CED_OPTION
		+ tr("  --common-elements-dir=DIR     Define the elements collection directory\n")
#endif
#ifdef QET_ALLOW_OVERRIDE_CTBTD_OPTION
		+ tr("  --common-tbt-dir=DIR          Define the title block templates collection directory\n")
#endif
#ifdef QET_ALLOW_OVERRIDE_CD_OPTION
		+ tr("  --config-dir=DIR              Define configuration directory\n")
#endif
#ifdef QET_ALLOW_OVERRIDE_DD_OPTION
		+ tr("  --data-dir=DIR                Define data directory\n")
#endif
		+ tr("  --lang-dir=DIR                Define the language files directory\n")
	);
	std::cout << qPrintable(help) << std::endl;
}

/**
	@brief QETApp::printVersion
	Print version to standard output
	\~French Affiche la version sur la sortie standard
*/
void QETApp::printVersion()
{
	std::cout << qPrintable(QetVersion::displayedVersion()) << std::endl;
}

/**
	@brief QETApp::printLicense
	Display license on standard output
	\~French Affiche la licence sur la sortie standard
*/
void QETApp::printLicense()
{
	std::cout << qPrintable(QET::license()) << std::endl;
}

/**
	@brief QETApp::registeredProjects
	@return the list of projects with their associated ids
	\~French la liste des projets avec leurs ids associes
*/
QMap<uint, QETProject *> QETApp::registeredProjects()
{
	return(registered_projects_);
}

/**
	@brief QETApp::registerProject
	\~ @param project :
	Project to register with the application
	\~French Projet a enregistrer aupres de l'application
	\~ @return true if the project could be saved, false otherwise
	Failure to save a project usually means that it is already saved.
	\~French true si le projet a pu etre enregistre, false sinon
	L'echec de l'enregistrement d'un projet signifie
	generalement qu'il est deja enregistre.
*/
bool QETApp::registerProject(QETProject *project) {
	// the project must seem valid
	// le projet doit sembler valide
	if (!project) return(false);

	// if the project is already saved, returns false
	// si le projet est deja enregistre, renvoie false
	if (projectId(project) != -1) return(false);

	// save the project
	// enregistre le projet
	registered_projects_.insert(next_project_id ++, project);
	return(true);
}

/**
	@brief QETApp::unregisterProject
	Cancel the recording of the project project
	\~French Annule l'enregistrement du projet project
	\~ @param project :
	Project to be unregistered
	\~French Projet dont il faut annuler l'enregistrement
	\~ @return true if the cancellation was successful, false otherwise
	The failure of this method usually means that the project was not saved.
	\~French true si l'annulation a reussi, false sinon L'echec de cette
	methode signifie generalement que le projet n'etait pas enregistre.
*/
bool QETApp::unregisterProject(QETProject *project) {
	int project_id = projectId(project);

	// if the project is not saved, returns false
	// si le projet n'est pas enregistre, renvoie false
	if (project_id == -1) return(false);

	// cancels the registration of the project
	// annule l'enregistrement du projet
	return(registered_projects_.remove(project_id) == 1);
}

/**
	@brief QETApp::project
	\~French
	\~ @param id :
	Id of the desired project
	\~French Id du projet voulu
	\~ @return the project corresponds to the id passed in parameter
	\~French le projet correspond a l'id passe en parametre
*/
QETProject *QETApp::project(const uint &id) {
	if (registered_projects_.contains(id)) {
		return(registered_projects_[id]);
	} else {
		return(nullptr);
	}
}

/**
	@brief QETApp::projectId
	\~French
	\~ @param project :
	Project whose id we want to retrieve
	\~French Projet dont on souhaite recuperer l'id
	\~ @return the project id as a parameter if it is saved, -1 otherwise
	\~French l'id du projet en parametre si celui-ci est enregistre, -1 sinon
*/
int QETApp::projectId(const QETProject *project) {
	foreach(int id, registered_projects_.keys()) {
		if (registered_projects_[id] == project) {
			return(id);
		}
	}
	return(-1);
}

QString QETApp::m_interface_language;

/**
	@brief QETApp::userName
	@return the User name setting (General > Projects), else the login
	name: written on the revisions this user starts and edits (#2069)
*/
QString QETApp::userName()
{
	const QString name = QSettings().value(QStringLiteral("general/user_name")).toString().trimmed();
	return name.isEmpty() ? systemUserName() : name;
}

QString QETApp::systemUserName()
{
	QString name = qEnvironmentVariable("USER");
	if (name.isEmpty())
		name = qEnvironmentVariable("USERNAME");
	return name.trimmed();
}
