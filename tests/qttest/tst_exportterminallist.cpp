// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QFile>
#include <QTemporaryDir>

#include "qetapptest.h"
#include "qetproject.h"
#include "scripting/qetscriptapi.h"
#include "terminallist/terminallistrows.h"

// A script can export the terminal list as CSV: the same bytes the
// diagram editor's "Export the terminal list to CSV format" action
// writes -- every default column, the header line, the rows the list
// shows -- without the dialog and without a CLI flag behind it.
class tst_exportterminallist : public QObject
{
	Q_OBJECT

	private slots:

		// The file the action writes: the very bytes of
		// TerminalList::toCsv() with a fresh dialog's defaults, and
		// rows to list in the first place
	void writesTheList()
	{
		QETProject project(QFINDTESTDATA("fixtures/terminal_stage_form.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		const QVector<QMap<QString, QString>> rows =
				TerminalList::rows(&project);
		QVERIFY2(!rows.isEmpty(), "the fixture has terminals to list");

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString out = dir.filePath(QStringLiteral("terminal_list.csv"));
		QetScriptApi api(&project);
		QVERIFY(api.exportTerminalList(out));

		QFile f(out);
		QVERIFY(f.open(QIODevice::ReadOnly));
		const QByteArray written = f.readAll();
		QVERIFY2(written.startsWith("\xEF\xBB\xBF"),
				 "the CSV every export writes starts with a UTF-8 BOM");
		QCOMPARE(written,
				 TerminalList::toCsv(&project, QStringList(), true, false));
	}

		// A path that cannot be written is said so, and no file is
		// left behind under a name that pretends otherwise
	void refusesABadPath()
	{
		QETProject project(QFINDTESTDATA("fixtures/terminal_stage_form.qet"));
		QCOMPARE(project.state(), QETProject::Ok);

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString out = dir.filePath(QStringLiteral("missing/dir/list.csv"));
		QetScriptApi api(&project);
		QVERIFY(!api.exportTerminalList(out));
		QVERIFY(!QFile::exists(out));
	}
};

QET_APP_TEST_MAIN(tst_exportterminallist)
#include "tst_exportterminallist.moc"
