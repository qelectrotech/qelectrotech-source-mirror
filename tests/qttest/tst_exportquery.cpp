// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QFile>
#include <QTemporaryDir>

#include "qetapptest.h"
#include "qetproject.h"
#include "scripting/qetscriptapi.h"

// A script can write a query's rows to a CSV file: the same read-only
// SQL qet.query() takes, the bytes every CSV export of this program
// writes -- UTF-8 BOM, ';', every field quoted, the line of column
// names first in the order the query names them. A statement which is
// not a SELECT writes no file, and neither does a result too big to
// stand behind.
class tst_exportquery : public QObject
{
	Q_OBJECT

	private slots:

		// The rows the query names, as CSV: header in the query's own
		// column order, fields quoted and separated the way the other
		// exports write them, NULL as an empty field
	void writesTheRows()
	{
		QETProject project(QFINDTESTDATA("fixtures/terminal_stage_form.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		QetScriptApi api(&project);

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString out = dir.filePath(QStringLiteral("query.csv"));
		QVERIFY(api.exportQuery(
					QStringLiteral("SELECT 'b' AS second, 'a' AS first, "
								   "NULL AS empty_field"), out));

		QFile f(out);
		QVERIFY(f.open(QIODevice::ReadOnly));
		QCOMPARE(f.readAll(),
				 QByteArray("\xEF\xBB\xBF\"second\";\"first\";\"empty_field\"\n"
							"\"b\";\"a\";\"\"\n"));
		QVERIFY(api.queryError().isEmpty());
	}

		// A query which names no row at all still writes its line of
		// column names: an empty list is not a failure
	void writesTheHeaderOfAnEmptyResult()
	{
		QETProject project(QFINDTESTDATA("fixtures/terminal_stage_form.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		QetScriptApi api(&project);

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString out = dir.filePath(QStringLiteral("empty.csv"));
		QVERIFY(api.exportQuery(
					QStringLiteral("SELECT uuid AS folio FROM diagram "
								   "WHERE uuid IS NULL"), out));

		QFile f(out);
		QVERIFY(f.open(QIODevice::ReadOnly));
		QCOMPARE(f.readAll(), QByteArray("\xEF\xBB\xBF\"folio\"\n"));
	}

		// A statement which would write is refused before it reaches
		// SQLite, and no file is left behind pretending otherwise
	void refusesAWritingStatement()
	{
		QETProject project(QFINDTESTDATA("fixtures/terminal_stage_form.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		QetScriptApi api(&project);

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString out = dir.filePath(QStringLiteral("evil.csv"));
		QVERIFY(!api.exportQuery(
					QStringLiteral("DELETE FROM diagram"), out));
		QVERIFY(!api.queryError().isEmpty());
		QVERIFY(!QFile::exists(out));
	}

		// A path that cannot be written is said so, and no file is
		// left behind under a name that pretends otherwise
	void refusesABadPath()
	{
		QETProject project(QFINDTESTDATA("fixtures/terminal_stage_form.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		QetScriptApi api(&project);

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString out =
				dir.filePath(QStringLiteral("missing/dir/query.csv"));
		QVERIFY(!api.exportQuery(QStringLiteral("SELECT 1 AS one"), out));
		QVERIFY(!api.queryError().isEmpty());
		QVERIFY(!QFile::exists(out));
	}
};

QET_APP_TEST_MAIN(tst_exportquery)
#include "tst_exportquery.moc"
