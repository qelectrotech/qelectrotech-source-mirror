// SPDX-License-Identifier: GPL-2.0-or-later
// --export-links and --export-nets given an output ending in .xlsx
// (issue #2220): the links list is written as a workbook, as the other
// list exports are since #1990; the nets, which are JSON, are refused
// rather than written as JSON under a name Excel cannot open. Runs the
// real binary on an example project. Also: the links list comes out in
// the same order every run.

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include "qettesttimeout.h"

class tst_clilinksnets : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	int m_run = 0;

	struct Result {
		int code = -1;
		QString err;
	};

	Result run(const QStringList &args)
	{
		const QString home = m_dir.filePath(QStringLiteral("home%1").arg(m_run++));
		QDir().mkpath(home);
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("HOME"), home);
		env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/config"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/data"));
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
				   QStringList{QStringLiteral("--common-elements-dir=" QET_ELEMENTS_DIR "/")} + args);
		Result result;
		if (!proc.waitForFinished(QetTest::timeout(300000))) return result;
		result.code = proc.exitCode();
		result.err = QString::fromUtf8(proc.readAllStandardError());
		return result;
	}

	static QByteArray contents(const QString &path)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly)) return {};
		return file.readAll();
	}

	static QString project()
	{
		return QStringLiteral(QET_EXAMPLES_DIR "/2612_ats_singlephase.qet");
	}

	private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QVERIFY(QFile::exists(project()));
	}

		//A workbook is a zip holding a worksheet; the CSV stays as it was
	void linksWorkbook()
	{
		const QString xlsx = m_dir.filePath(QStringLiteral("links.xlsx"));
		const Result result = run({QStringLiteral("--export-links"), project(), xlsx});
		QCOMPARE(result.code, 0);
		const QByteArray bytes = contents(xlsx);
		QVERIFY2(bytes.startsWith("PK\x03\x04"), bytes.left(40).constData());
		QVERIFY(bytes.contains("xl/worksheets/sheet1.xml"));

		const QString csv = m_dir.filePath(QStringLiteral("links.csv"));
		QCOMPARE(run({QStringLiteral("--export-links"), project(), csv}).code, 0);
		const QByteArray text = contents(csv);
		QVERIFY2(text.startsWith("element;link_type;linked_to;folio;status\n"),
				 text.left(60).constData());
		QVERIFY(text.count('\n') > 1);
	}

		//The same rows in the same order every run: the scene lists its
		//elements in a different order each time, which the export
		//followed until it sorted them
	void linksSameEveryRun()
	{
		QByteArray first;
		for (int i = 0 ; i < 4 ; ++i) {
			const QString csv = m_dir.filePath(QStringLiteral("same%1.csv").arg(i));
			QCOMPARE(run({QStringLiteral("--export-links"), project(), csv}).code, 0);
			const QByteArray text = contents(csv);
			if (i == 0)
				first = text;
			else
				QCOMPARE(text, first);
		}
	}

		//Refused with a reason, and no file written
	void netsNoWorkbook()
	{
		const QString xlsx = m_dir.filePath(QStringLiteral("nets.xlsx"));
		const Result result = run({QStringLiteral("--export-nets"), project(), xlsx});
		QCOMPARE(result.code, 1);
		QVERIFY2(result.err.contains(QStringLiteral(".xlsx")), qPrintable(result.err));
		QVERIFY(!QFile::exists(xlsx));

		const QString json = m_dir.filePath(QStringLiteral("nets.json"));
		QCOMPARE(run({QStringLiteral("--export-nets"), project(), json}).code, 0);
		QVERIFY(contents(json).trimmed().startsWith('{'));
	}
};

QTEST_MAIN(tst_clilinksnets)
#include "tst_clilinksnets.moc"
