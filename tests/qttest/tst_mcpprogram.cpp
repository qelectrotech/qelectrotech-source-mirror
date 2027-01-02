/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "qettesttimeout.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

/**
	@brief "qelectrotech --mcp" itself, as an assistant uses it: over stdin
	and stdout, on a real project. tst_mcpserver tests the rest without it.
*/
class tst_mcpprogram : public QObject
{
		Q_OBJECT

	private:
		QTemporaryDir m_dir;
		QProcess m_server;

		const QJsonObject send(const QJsonObject &message)
		{
			m_server.write(
					QJsonDocument(message).toJson(QJsonDocument::Compact) +
					'\n');
			QElapsedTimer timer;
			timer.start();
			while (!m_server.canReadLine() &&
					timer.elapsed() < QetTest::timeout(60000) &&
					m_server.state() == QProcess::Running)
				m_server.waitForReadyRead(200);
			return QJsonDocument::fromJson(m_server.readLine()).object();
		}
		const QJsonObject call(
				const QString &tool, const QJsonObject &arguments)
		{
			const QJsonObject r = send(
					{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"},
							{"params", QJsonObject{{"name", tool},
											   {"arguments", arguments}}}});
			return QJsonDocument::fromJson(r["result"]["content"]
												   .toArray()
												   .last()["text"]
												   .toString()
												   .toUtf8())
					.object();
		}
		QString titleOfFolio(const QString &project)
		{
			const QJsonObject a = call("qet_query",
					{{"project", project},
							{"sql", "SELECT title FROM project_summary_view"}});
			if (!a["ok"].toBool()) qWarning() << a;
			return a["rows"][0]["title"].toString();
		}
		static void writeProject(const QString &path, const QString &title)
		{
			QFile f(path);
			QVERIFY(f.open(QIODevice::WriteOnly));
			f.write(QStringLiteral(
					"<project version=\"0.100.0\" title=\"t\">\n<diagram "
					"title=\"%1\" "
					"cols=\"17\" colsize=\"60\" rows=\"8\" rowsize=\"80\" "
					"height=\"660\"/>\n</project>\n")
							.arg(title)
							.toUtf8());
		}

	private slots:
		void initTestCase()
		{
			QVERIFY(m_dir.isValid());
			QDir(m_dir.path()).mkdir("home");
			QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
			env.insert("HOME", m_dir.path() + "/home");
			env.insert("XDG_CONFIG_HOME", m_dir.path() + "/home");
			env.insert("XDG_DATA_HOME", m_dir.path() + "/home");
			env.insert("QET_SETTINGS_DIR", m_dir.path() + "/home");
			env.insert("QET_ENABLE_SCRIPTING", "1");
			env.remove("QET_MCP_WORKSPACE");
			m_server.setProcessEnvironment(env);
			m_server.setWorkingDirectory(m_dir.path());
			m_server.setProcessChannelMode(QProcess::ForwardedErrorChannel);
			m_server.start(QET_PROGRAM, {"--mcp"});
			QVERIFY(m_server.waitForStarted());
		}

		void answers()
		{
			const QJsonObject r = send({{"jsonrpc", "2.0"}, {"id", "é"},
					{"method", "initialize"}});
			QCOMPARE(r["id"].toString(), QString("é"));
			QCOMPARE(r["result"]["serverInfo"]["name"].toString(),
					QString("qelectrotech"));
		}

		/// The project stays open, and is read again once it has changed
		void query()
		{
			writeProject(m_dir.path() + "/a.qet", "first é Ω");
			QCOMPARE(titleOfFolio("a.qet"), QString("first é Ω"));
			QCOMPARE(titleOfFolio("a.qet"), QString("first é Ω"));
			// as long as before, and with the time it had before
			const QString path = m_dir.path() + "/a.qet";
			const QDateTime time = QFileInfo(path).lastModified();
			const qint64 size = QFileInfo(path).size();
			writeProject(path, "other é Ω");
			QFile f(path);
			QVERIFY(f.open(QIODevice::ReadWrite));
			QVERIFY(f.setFileTime(time, QFileDevice::FileModificationTime));
			f.close();
			QCOMPARE(QFileInfo(path).lastModified(), time);
			QCOMPARE(QFileInfo(path).size(), size);
			QCOMPARE(titleOfFolio("a.qet"), QString("other é Ω"));
			writeProject(m_dir.path() + "/b.qet", "b");
			QCOMPARE(titleOfFolio("b.qet"), QString("b"));
			QCOMPARE(titleOfFolio("a.qet"), QString("other é Ω"));
		}

		/// A line end to JavaScript, which the query is handed over in
		void queryWithLineSeparator()
		{
			const QString odd = QString("a") + QChar(0x2028) + QChar(0x2029);
			const QJsonObject a = call("qet_query",
					{{"project", m_dir.path() + "/a.qet"},
							{"sql", "SELECT '" + odd + "' AS odd"}});
			QCOMPARE(a["rows"][0]["odd"].toString(), odd);
		}

		void notAProject()
		{
			for (const char *name : {"/broken.qet", "/odd%2b.qet"}) {
				QFile f(m_dir.path() + name);
				QVERIFY(f.open(QIODevice::WriteOnly));
				f.write("<project");
			}
			QVERIFY(call("qet_query", {{"project", "odd%2b.qet"}})["stderr"]
							.toString()
							.contains("odd%2b.qet (state "));
			const QJsonObject a =
					call("qet_query", {{"project", "broken.qet"}});
			QCOMPARE(a["ok"].toBool(true), false);
			QVERIFY(a["stderr"].toString().contains("Failed to open project"));
			const QJsonObject c =
					call("qet_check", {{"project", "broken.qet"}});
			QCOMPARE(c["ok"].toBool(true), false);
			QVERIFY(c["stderr"].toString().contains("Failed to open project"));
			QVERIFY(call("qet_query", {{"project", "a.qet"}})["ok"].toBool());
		}

		/// A project that cannot be opened takes the place of no other
		void brokenLeavesOthersOpen()
		{
			auto query = [this](const QString &project) {
				return call("qet_query",
						{{"project", project}, {"sql", "SELECT 1"}});
			};
			QString first;
			for (const char *name : {"k1", "k2", "k3"}) {
				// Big enough that its times differ when it is opened again
				QVERIFY(QFile::copy(QET_SOURCE "/examples/industrial.qet",
						m_dir.path() + "/" + name + ".qet"));
				const QJsonObject a = query(QString(name) + ".qet");
				QVERIFY(a["ok"].toBool());
				if (first.isEmpty()) first = a["stderr"].toString();
			}
			QVERIFY(first.contains("seconds"));
			QCOMPARE(query("broken.qet")["ok"].toBool(true), false);
			// The times are of when it was opened: the same, so not again
			QCOMPARE(query("k1.qet")["stderr"].toString(), first);
		}

		void exportProject()
		{
			const QJsonObject a = call("qet_export",
					{{"project", "a.qet"}, {"format", "pdf"},
							{"output", "a.pdf"}, {"reproducible", true}});
			QVERIFY(a["ok"].toBool());
			QFile pdf(m_dir.path() + "/a.pdf");
			QVERIFY(pdf.open(QIODevice::ReadOnly));
			QVERIFY(pdf.readAll().contains(
					"/CreationDate (D:19700101000000Z)"));
		}

		/// A project from nothing, drawn on, and checked
		void draw()
		{
			QJsonObject a = call("qet_project_new",
					{{"output", "new.qet"}, {"title", "é"}, {"folios", 2}});
			QVERIFY2(a["ok"].toBool(), qPrintable(a["hint"].toString()));
			QCOMPARE(std::as_const(a)["project"]["folio_count"].toInt(), 2);

			auto edit = [this](const QString &output, const QJsonArray &ops) {
				return call(
						"qet_edit", {{"project", "new.qet"}, {"output", output},
											{"operations", ops}});
			};
			const QJsonObject text{{"op", "add_text"}, {"folio", 1},
					{"text", "Note é \u2028 \"'"}, {"x", 100}, {"y", 100},
					{"id", "t"}};
			// Into a folder that is not there yet
			a = edit("made/here/more.qet", {text});
			QVERIFY2(a["ok"].toBool(), qPrintable(a["hint"].toString()));
			a = edit("drawn.qet",
					{text,
							QJsonObject{{"op", "rotate_text"}, {"folio", 1},
									{"index", "$t"}, {"angle", 90}},
							QJsonObject{{"op", "add_text_table"}, {"folio", 0},
									{"x", 100}, {"y", 100},
									{"rows", QJsonArray{QJsonArray{"a", "b"},
													 QJsonArray{"", "c"}}}},
							QJsonObject{{"op", "add_folio"}, {"id", "f"}},
							QJsonObject{
									{"op", "insert_folio"}, {"position", 0}},
							QJsonObject{{"op", "set_folio_title"},
									{"folio", "$f"}, {"title", "last"}}});
			QVERIFY2(a["ok"].toBool(), qPrintable(a["hint"].toString()));
			QCOMPARE(a["operations"].toArray().size(), 6);
			// "$f" is the folio, not where it was before the next one came
			const QJsonObject info =
					call("qet_project_info", {{"path", "drawn.qet"}});
			QCOMPARE(info["folios"][3]["title"].toString(), QString("last"));
			const QJsonArray items = call("qet_items",
					{{"path", "drawn.qet"}, {"kind", "text"}})["items"]
											 .toArray();
			QCOMPARE(items.size(), 4);

			// One that fails: the rest is left, what was done is saved
			a = edit("part.qet", {text,
										 QJsonObject{{"op", "delete_text"},
												 {"folio", 1}, {"index", 7}},
										 QJsonObject{{"op", "add_folio"}}});
			QCOMPARE(a["ok"].toBool(true), false);
			QCOMPARE(a["operations"].toArray().size(), 2);
			QVERIFY(a["hint"].toString().contains("operation 1"));
			QVERIFY(a["output_exists"].toBool());

			// -1 is the project's defaults: a folio that is not there is not
			a = edit("default.qet",
					{QJsonObject{{"op", "set_conductor_default"},
							{"folio", "{00000000-0000-0000-0000-000000000001}"},
							{"property", "num"}, {"value", "X"}}});
			QCOMPARE(a["ok"].toBool(true), false);
			QCOMPARE(a["operations"].toArray().size(), 1);

			// A project that is a database, written and read
			a = edit("drawn.qetdb", {QJsonObject{{"op", "add_folio"}}});
			QVERIFY2(a["ok"].toBool(), qPrintable(a["hint"].toString()));
			a = call("qet_edit",
					{{"project", "drawn.qetdb"}, {"output", "again.qet"},
							{"operations", QJsonArray{QJsonObject{
												   {"op", "add_folio"}}}}});
			QVERIFY2(a["ok"].toBool(), qPrintable(a["hint"].toString()));
			a = call("qet_project_info", {{"path", "drawn.qetdb"}});
			QCOMPARE(a["folio_count"].toInt(), 3);

			// Not taken for "every folio"
			a = call("qet_layout_check",
					{{"project", "drawn.qet"}, {"folio", qint64(4294967297)}});
			QCOMPARE(a["ok"].toBool(true), false);
			a = call("qet_layout_check", {{"project", "drawn.qet"}});
			QVERIFY2(a["ok"].toBool(), qPrintable(a["hint"].toString()));
			QCOMPARE(std::as_const(a)["summary"]["folios"].toInt(), 4);
			QVERIFY(std::as_const(a)["summary"]["free_items"].toInt() > 0);
		}

		/// Every mistake is found before the first operation runs
		void wrongOperations_data()
		{
			QTest::addColumn<QJsonObject>("operation");
			QTest::addColumn<QString>("says");
			QTest::newRow("unknown")
					<< QJsonObject{{"op", "explode"}} << "unknown op";
			QTest::newRow("a name every object has")
					<< QJsonObject{{"op", "toString"}} << "unknown op";
			QTest::newRow("argument missing")
					<< QJsonObject{{"op", "set_folio_title"}, {"folio", 0}}
					<< "missing \"title\"";
			QTest::newRow("not a number")
					<< QJsonObject{{"op", "add_text"}, {"folio", 0},
							   {"text", ""}, {"x", "1"}, {"y", 1}}
					<< "\"x\" must be a number";
			QTest::newRow("no such name")
					<< QJsonObject{{"op", "delete_text"}, {"folio", 0},
							   {"index", "$n"}}
					<< "no earlier operation";
			QTest::newRow("template")
					<< QJsonObject{{"op", "set_title_block_template"},
							   {"xml", "<a"}}
					<< "not well-formed";
			QTest::newRow("no such property")
					<< QJsonObject{{"op", "set_folio"}, {"folio", 0},
							   {"property", "x"}, {"value", ""}}
					<< "unknown folio property";
		}
		void wrongOperations()
		{
			QFETCH(QJsonObject, operation);
			QFETCH(QString, says);
			const QJsonObject r = send({{"jsonrpc", "2.0"}, {"id", 1},
					{"method", "tools/call"},
					{"params",
							QJsonObject{{"name", "qet_edit"},
									{"arguments",
											QJsonObject{{"project", "a.qet"},
													{"output", "wrong.qet"},
													{"operations",
															QJsonArray{
																	QJsonObject{{"op",
																			"ad"
																			"d_"
																			"fo"
																			"li"
																			"o"}},
																	operation}}}}}}});
			const QString text = r["result"]["content"][0]["text"].toString();
			QVERIFY2(text.contains(says), qPrintable(text));
			QVERIFY(r["result"]["isError"].toBool());
			QVERIFY(!QFileInfo::exists(m_dir.path() + "/wrong.qet"));
		}

		void operationThatIsNoObject()
		{
			const QJsonObject r = send({{"jsonrpc", "2.0"}, {"id", 1},
					{"method", "tools/call"},
					{"params",
							QJsonObject{{"name", "qet_edit"},
									{"arguments",
											QJsonObject{{"project", "a.qet"},
													{"output", "wrong.qet"},
													{"operations",
															QJsonArray{
																	"x"}}}}}}});
			QVERIFY(r["result"]["content"][0]["text"].toString().contains(
					"is not an object"));
		}

		/// It ends when the assistant closes stdin, and saved nothing
		void ends()
		{
			m_server.closeWriteChannel();
			QVERIFY(m_server.waitForFinished(QetTest::timeout(20000)));
			QCOMPARE(m_server.exitStatus(), QProcess::NormalExit);
			QCOMPARE(m_server.exitCode(), 0);
			QDirIterator files(m_dir.path() + "/home",
					QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
			QVERIFY2(!files.hasNext(), qPrintable(files.next()));
		}

		/// tools.json is written by the Python server: both say the same
		void sameDescriptionAsPython()
		{
			const QString python = QStandardPaths::findExecutable("python3");
			if (python.isEmpty()) QSKIP("no python3");
			QProcess p;
			p.start(python,
					{QET_SOURCE "/misc/qet-mcp/qet_mcp.py", "--describe"});
			QVERIFY(p.waitForFinished(QetTest::timeout(30000)));
			if (p.exitCode()) QSKIP("python3 did not run");
			QFile f(QET_SOURCE "/misc/qet-mcp/tools.json");
			QVERIFY(f.open(QIODevice::ReadOnly));
			QVERIFY2(QJsonDocument::fromJson(f.readAll()) ==
							 QJsonDocument::fromJson(p.readAllStandardOutput()),
					"run: python3 misc/qet-mcp/qet_mcp.py --describe > "
					"misc/qet-mcp/tools.json");
		}
};

QTEST_GUILESS_MAIN(tst_mcpprogram)

#include "tst_mcpprogram.moc"
