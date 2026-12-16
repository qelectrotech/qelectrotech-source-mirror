// SPDX-License-Identifier: GPL-2.0-or-later
// --folio-group G [--folio-subgroup S] (issue #730): an export of the
// drawings limited to one folio group, the file names keeping the folio's
// number in the project, and the mistakes the options refuse. Runs the
// real binary on industrial.qet with plants and locations written in.

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "qettesttimeout.h"

class tst_cliexportgroup : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	QString m_project;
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
		env.remove(QStringLiteral("QET_EAGER_FOLIOS"));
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

		//The files written by an export of the project to @p format,
		//with @p options, sorted
	QStringList exported(const QString &format, const QStringList &options)
	{
		const QString out = m_dir.filePath(QStringLiteral("out%1").arg(m_run));
		const Result result = run(QStringList{QStringLiteral("--export-") + format,
						      m_project, out} + options);
		if (result.code != 0)
			return {QStringLiteral("(exit %1) ").arg(result.code) + result.err};
		QStringList files = QDir(out).entryList(QDir::Files, QDir::Name);
		return files;
	}

		//The two-digit numbers the files start with
	static QStringList numbers(const QStringList &files)
	{
		QStringList result;
		for (const QString &file : files)
			result << file.left(2);
		return result;
	}

	static QStringList range(int first, int last)
	{
		QStringList result;
		for (int i = first ; i <= last ; ++i)
			result << QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
		return result;
	}

private slots:
		//industrial.qet with folios 1-10 in PlantA / X, 11-20 in
		//PlantA / Y and the rest in PlantB / X
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QFile in(QStringLiteral(QET_EXAMPLES_DIR "/industrial.qet"));
		QVERIFY(in.open(QIODevice::ReadOnly));
		QString xml = QString::fromUtf8(in.readAll());
		const QRegularExpression folio(QStringLiteral("<diagram [^>]*>"));
		const QRegularExpression order(QStringLiteral(" order=\"(\\d+)\""));
		QString changed;
		qsizetype last = 0;
		auto it = folio.globalMatch(xml);
		int count = 0;
		while (it.hasNext()) {
			const QRegularExpressionMatch m = it.next();
			const int n = order.match(m.captured()).captured(1).toInt();
			const QString plant = n <= 20 ? QStringLiteral("PlantA") : QStringLiteral("PlantB");
			const QString location = n > 10 && n <= 20 ? QStringLiteral("Y") : QStringLiteral("X");
			QString tag = m.captured();
			tag.remove(QRegularExpression(QStringLiteral(" (plant|locmach)=\"[^\"]*\"")));
			tag.replace(0, 9, QStringLiteral("<diagram plant=\"%1\" locmach=\"%2\" ").arg(plant, location));
			changed += xml.mid(last, m.capturedStart() - last) + tag;
			last = m.capturedEnd();
			++count;
		}
		changed += xml.mid(last);
		QCOMPARE(count, 50);
		m_project = m_dir.filePath(QStringLiteral("groups.qet"));
		QFile out(m_project);
		QVERIFY(out.open(QIODevice::WriteOnly));
		out.write(changed.toUtf8());
	}

	void exportOneGroup()
	{
		const QStringList all = exported(QStringLiteral("svg"), {});
		QVERIFY2(all.size() == 50, qPrintable(all.join(QLatin1Char('\n'))));
		QCOMPARE(numbers(exported(QStringLiteral("svg"),
					  {QStringLiteral("--folio-group"), QStringLiteral("PlantA")})),
			 range(1, 20));
			// a folio keeps its number in the project
		QCOMPARE(numbers(exported(QStringLiteral("svg"),
					  {QStringLiteral("--folio-group"), QStringLiteral("PlantA"),
					   QStringLiteral("--folio-subgroup"), QStringLiteral("Y")})),
			 range(11, 20));
		QCOMPARE(numbers(exported(QStringLiteral("dxf"),
					  {QStringLiteral("--folio-group"), QStringLiteral("PlantB")})),
			 range(21, 50));
	}

	void mistakesAreRefused_data()
	{
		QTest::addColumn<QStringList>("args");
		QTest::addColumn<QString>("message");
		const QString g = QStringLiteral("--folio-group");
		const QString s = QStringLiteral("--folio-subgroup");
		const QString p = QStringLiteral("--export-pdf");
		QTest::newRow("unknown group") << QStringList{p, g, QStringLiteral("Nope")}
					       << QStringLiteral("--folio-group \"PlantA\" --folio-subgroup \"Y\"");
		QTest::newRow("blank name") << QStringList{p, g, QStringLiteral(" ")}
					    << QStringLiteral("--folio-group \"PlantA\" --folio-subgroup \"Y\"");
		QTest::newRow("no name") << QStringList{p, g}
					 << QStringLiteral("--folio-group needs a name");
		QTest::newRow("an option for a name") << QStringList{p, g, s, QStringLiteral("Y")}
						      << QStringLiteral("--folio-group needs a name");
		QTest::newRow("sub-group alone") << QStringList{p, s, QStringLiteral("Y")}
						 << QStringLiteral("--folio-subgroup needs --folio-group");
		QTest::newRow("given twice") << QStringList{p, g, QStringLiteral("PlantA"), g, QStringLiteral("PlantB")}
					     << QStringLiteral("--folio-group is given more than once");
		QTest::newRow("not a drawing") << QStringList{QStringLiteral("--export-bom"), g, QStringLiteral("PlantA")}
					       << QStringLiteral("--folio-group only applies to");
	}

	void mistakesAreRefused()
	{
		QFETCH(QStringList, args);
		QFETCH(QString, message);
			// the verb, then the project and the output, then the options
		QStringList full{args.first(), m_project, m_dir.filePath(QStringLiteral("refused"))};
		full << args.mid(1);
		const Result result = run(full);
		QCOMPARE(result.code, 2);
		QVERIFY2(result.err.contains(message), qPrintable(result.err));
	}
};

QTEST_MAIN(tst_cliexportgroup)
#include "tst_cliexportgroup.moc"
