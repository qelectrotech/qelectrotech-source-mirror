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
#ifndef QETAPPTEST_H
#define QETAPPTEST_H

/**
	For tests that need the application around the class they test: a
	folio, the view showing it, the editor window and its actions. They
	link the application's own code (see qet_add_app_test() in
	CMakeLists.txt) and run a real QETApp, offscreen, with its settings,
	configuration and data in a folder of their own.
*/

#include "diagram.h"
#include "diagramview.h"
#include "qetapp.h"
#include "qetarguments.h"
#include "qetdiagrameditor.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QMap>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdio>

namespace QetAppTest {

/// The editor window QETApp opened at start.
inline QETDiagramEditor *editor()
{
	const QList<QETDiagramEditor *> editors = QETApp::diagramEditors();
	return editors.isEmpty() ? nullptr : editors.first();
}

/// The view of the folio shown in the editor, after a new project of one
/// folio if the editor has none open.
inline DiagramView *view()
{
	QETDiagramEditor *e = editor();
	if (!e)
		return nullptr;
	if (!e->findChild<DiagramView *>())
		e->newProject();
	return e->findChild<DiagramView *>();
}

inline Diagram *diagram()
{
	DiagramView *v = view();
	return v ? v->diagram() : nullptr;
}

/// The editor's action whose data() is @p name, as the menus, the
/// toolbar and the keyboard shortcut trigger it ("rotate_selection" is
/// Space).
inline QAction *action(const QString &name)
{
	QETDiagramEditor *e = editor();
	if (!e)
		return nullptr;
	for (QAction *a : e->findChildren<QAction *>())
		if (a->data().toString() == name)
			return a;
	return nullptr;
}

/// Run @p test inside a QETApp whose settings, configuration and data
/// live in a temporary folder, so that no test reads or changes the
/// user's own.
/// @p prepare, if any, runs once the settings are in the temporary
/// folder and before the QETApp starts: for a setting read at start.
template <typename Test>
int run(int argc, char **argv, void (*prepare)() = nullptr)
{
		//Some files are written to the standard folders whatever
		//--data-dir says (qet-assistant.json, with the live-mode token, as
		//the editor opens): test mode, before anything is written, keeps
		//them away from the user's own
	QStandardPaths::setTestModeEnabled(true);
	QApplication app(argc, argv);
	QCoreApplication::setOrganizationName("QElectroTech");
	QCoreApplication::setApplicationName("QElectroTech");
	QTemporaryDir home;
	if (!home.isValid())
		return 1;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, home.filePath("settings"));
	QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, home.filePath("settings"));
		//QETApp keeps its standard folders unless the ones named exist
	QDir().mkpath(home.filePath("config"));
	QDir().mkpath(home.filePath("data"));
	QETApp::applyDirectoryArguments(QETArguments(QList<QString>{
		"--config-dir=" + home.filePath("config"),
		"--data-dir=" + home.filePath("data")}));
	if (prepare)
		prepare();
	QETApp qetapp;
	QCoreApplication::processEvents();
	Test test;
	return QTest::qExec(&test, argc, argv);
}

/**
	Several test classes in one program (qet_add_app_test_suite() in
	CMakeLists.txt): each program of these links the whole application,
	hundreds of MB in a Debug build. The first argument names the class
	to run, so each still runs alone, in a QETApp of its own.
*/
using Runner = int (*)(int, char **);

inline QMap<QString, Runner> &suite()
{
	static QMap<QString, Runner> runners;
	return runners;
}

struct SuiteEntry
{
	SuiteEntry(const char *name, Runner runner)
	{ suite().insert(QString::fromLatin1(name), runner); }
};

inline int runSuite(int argc, char **argv)
{
	const Runner runner = argc > 1 ? suite().value(QString::fromLocal8Bit(argv[1])) : nullptr;
	if (!runner) {
		fprintf(stderr, "Usage: %s <test class> [QTest arguments]\nTest classes: %s\n",
				argv[0], qPrintable(suite().keys().join(QLatin1Char(' '))));
		return 2;
	}
		//QTest reads its own arguments after the class name
	for (int i = 1; i + 1 < argc; ++i)
		argv[i] = argv[i + 1];
	return runner(argc - 1, argv);
}

} // namespace QetAppTest

#ifdef QET_APP_TEST_SUITE
#define QET_APP_TEST_MAIN(Test) \
	static const QetAppTest::SuiteEntry qet_suite_entry_##Test(#Test, \
		[](int argc, char **argv) { return QetAppTest::run<Test>(argc, argv); });

#define QET_APP_TEST_MAIN_PREPARED(Test, prepare) \
	static const QetAppTest::SuiteEntry qet_suite_entry_##Test(#Test, \
		[](int argc, char **argv) { return QetAppTest::run<Test>(argc, argv, prepare); });
#else
#define QET_APP_TEST_MAIN(Test) \
	int main(int argc, char **argv) { return QetAppTest::run<Test>(argc, argv); }

#define QET_APP_TEST_MAIN_PREPARED(Test, prepare) \
	int main(int argc, char **argv) { return QetAppTest::run<Test>(argc, argv, prepare); }
#endif

#endif
