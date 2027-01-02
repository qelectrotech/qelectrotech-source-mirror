/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcp/mcpcommon.h"
#include "mcp/mcpserver.h"
#include "mcp/mcpworker.h"
#include "mcp/mcpworkspace.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#ifdef QET_HAS_SCRIPTING
#include <QJSEngine>
#endif
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

/**
	@brief The MCP server (sources/mcp), without opening a project.

	This program is also the QElectroTech the server starts: run with
	--mcp-worker or an export flag it plays that part, and the project's
	name says what goes wrong. The real one is tested in tst_mcpprogram.
*/
class tst_mcpserver : public QObject
{
		Q_OBJECT

	private:
		QTemporaryDir m_dir;
		QString m_ws;

		McpServer server()
		{
			return McpServer({QCoreApplication::applicationFilePath(), {}, {}});
		}
		static const QJsonObject send(McpServer &s, const QByteArray &line)
		{
			return QJsonDocument::fromJson(s.reply(line)).object();
		}
		static const QJsonObject call(
				McpServer &s, const QString &tool, const QJsonObject &arguments)
		{
			return send(s,
					QJsonDocument(
							QJsonObject{{"jsonrpc", "2.0"}, {"id", 1},
									{"method", "tools/call"},
									{"params",
											QJsonObject{{"name", tool},
													{"arguments", arguments}}}})
							.toJson(QJsonDocument::Compact))["result"]
					.toObject();
		}
		static QString text(const QJsonObject &result)
		{
			return result["content"].toArray().last()["text"].toString();
		}
		static const QJsonObject answer(const QJsonObject &result)
		{
			return QJsonDocument::fromJson(text(result).toUtf8()).object();
		}
		static void write(const QString &path, const QByteArray &data = "x")
		{
			QFile f(path);
			QVERIFY(f.open(QIODevice::WriteOnly));
			f.write(data);
		}
		void liveInfo(const QString &socket)
		{
			write(m_ws + "/info.json",
					QJsonDocument(
							QJsonObject{{"running", true},
									{"live", QJsonObject{{"socket", socket},
													 {"token", "secret"},
													 {"pid", 7}}}})
							.toJson());
			qputenv("QET_MCP_INFO_FILE", (m_ws + "/info.json").toUtf8());
		}

	private slots:
		void initTestCase()
		{
			QVERIFY(m_dir.isValid());
			m_ws = QFileInfo(m_dir.path()).canonicalFilePath() + "/ws";
			QVERIFY(QDir().mkpath(m_ws + "/sub"));
			QVERIFY(QDir().mkpath(m_ws + "-other"));
			write(m_ws + "/good.qet");
			write(m_ws + "/crash.qet");
			write(m_ws + "/hang.qet");
			write(m_ws + "/noise.qet");
			write(m_ws + "/later.qet");
			write(m_ws + "/early.qet");
			write(m_ws + "-other/secret.qet");
		}

		void init()
		{
			qputenv("QET_MCP_WORKSPACE", m_ws.toUtf8());
			qputenv("QET_MCP_INFO_FILE", (m_ws + "/none.json").toUtf8());
			qputenv("QET_ENABLE_SCRIPTING", "1");
			qputenv("QET_SETTINGS_DIR", "the user's");
			qunsetenv("QET_MCP_ALLOW_ANY_PATH");
		}

		// --------------------------------------------------- the protocol

		void unanswered_data()
		{
			QTest::addColumn<QByteArray>("line");
			QTest::newRow("empty") << QByteArray("  ");
			QTest::newRow("notification") << QByteArray(
					R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
			QTest::newRow("call without an id") << QByteArray(
					R"({"jsonrpc":"2.0","method":"tools/call","params":{"name":"qet_element_build","arguments":{"names":{"en":"x"},"parts":[],"terminals":[],"output":")" +
					m_ws.toUtf8() + R"(/unasked.elmt"}}})");
		}
		void unanswered()
		{
			QFETCH(QByteArray, line);
			McpServer s = server();
			QCOMPARE(s.reply(line), QByteArray());
			QVERIFY(!QFile::exists(m_ws + "/unasked.elmt"));
		}

		void errors_data()
		{
			QTest::addColumn<QByteArray>("line");
			QTest::addColumn<int>("code");
			QTest::newRow("not JSON") << QByteArray("{nonsense") << -32700;
			QTest::newRow("not UTF-8")
					<< QByteArray("{\"id\":1,\"method\":\"\xff\"}") << -32700;
			QTest::newRow("very deep") << QByteArray(100000, '[') << -32700;
			QTest::newRow("a list") << QByteArray("[1]") << -32600;
			QTest::newRow("params a list")
					<< QByteArray(
							   R"({"id":1,"method":"tools/call","params":[1]})")
					<< -32602;
			QTest::newRow("arguments a list")
					<< QByteArray(
							   R"({"id":1,"method":"tools/call","params":{"name":"qet_about","arguments":[1]}})")
					<< -32602;
			QTest::newRow("unknown method")
					<< QByteArray(R"({"id":1,"method":"no/such"})") << -32601;
			QTest::newRow("unknown tool")
					<< QByteArray(
							   R"({"id":1,"method":"tools/call","params":{"name":"rm"}})")
					<< -32602;
			QTest::newRow("unknown version")
					<< QByteArray(
							   R"({"id":1,"method":"tools/list","params":)"
							   R"({"_meta":{"io.modelcontextprotocol/protocolVersion":"2030-01-01"}}})")
					<< -32022;
		}
		void errors()
		{
			QFETCH(QByteArray, line);
			QFETCH(int, code);
			McpServer s = server();
			QCOMPARE(send(s, line)["error"]["code"].toInt(), code);
			QVERIFY(send(s, R"({"id":"a","method":"ping"})")
							.contains("result"));
		}

		void initialize()
		{
			McpServer s = server();
			QJsonValue r =
					send(s, R"({"id":1,"method":"initialize","params":)"
							R"({"protocolVersion":"2024-11-05"}})")["result"];
			QCOMPARE(r["protocolVersion"].toString(), QString("2024-11-05"));
			// It has every tool that the instructions name
			QVERIFY(!r["instructions"].toString().contains("does not apply"));
			// Not agreed on through initialize: it has none
			r = send(s,
					R"({"id":1,"method":"initialize","params":{"protocolVersion":"2026-07-28"}})")
					["result"];
			QCOMPARE(r["protocolVersion"].toString(), QString("2025-06-18"));
		}

		void everyToolIsDescribed()
		{
			McpServer s = server();
			const QJsonArray tools = send(
					s, R"({"id":1,"method":"tools/list"})")["result"]["tools"]
											 .toArray();
			QCOMPARE(tools.size(), 44);
			for (const QJsonValue &tool : tools) {
				QVERIFY(!tool["description"].toString().isEmpty());
				QCOMPARE(tool["inputSchema"]["type"].toString(),
						QString("object"));
			}
		}

		// -------------------------------------------------- the workspace

		void paths_data()
		{
			QTest::addColumn<QString>("path");
			QTest::addColumn<bool>("allowed");
			QTest::newRow("inside") << "/good.qet" << true;
			QTest::newRow("not there yet") << "/sub/new.qet" << true;
			QTest::newRow("up and back") << "/sub/../good.qet" << true;
			QTest::newRow("up and out") << "/../ws-other/secret.qet" << false;
			QTest::newRow("cut short")
					<< "-other/new.qet" + QString(QChar(0)) + "/../../ws/a.qet"
					<< false;
			QTest::newRow("name begins the same")
					<< "-other/secret.qet" << false;
#ifndef Q_OS_WIN
			QTest::newRow("link out") << "/link_out.qet" << false;
			QTest::newRow("link to a file not there")
					<< "/dangling.qet" << false;
			QTest::newRow("through a linked folder")
					<< "/folder/secret.qet" << false;
			QTest::newRow("up from a linked folder")
					<< "/folder/../ws-other/secret.qet" << false;
			QTest::newRow("link of a link") << "/twice.qet" << false;
			QTest::newRow("link inside") << "/link_in.qet" << true;
			QTest::newRow("circle") << "/circle" << false;
#else
			QTest::newRow("junction out") << "/junction/secret.qet" << false;
			QTest::newRow("new, behind a junction")
					<< "/junction/new.qet" << false;
			QTest::newRow("junction to nothing") << "/gone/new.qet" << false;
			QTest::newRow("dots at the end")
					<< "/sub/.. /../ws-other/new.qet" << false;
#endif
		}
		void paths()
		{
#ifndef Q_OS_WIN
			QFile::link(m_ws + "-other/secret.qet", m_ws + "/link_out.qet");
			QFile::link(m_ws + "-other/new.qet", m_ws + "/dangling.qet");
			QFile::link("../ws-other", m_ws + "/folder");
			QFile::link("link_out.qet", m_ws + "/twice.qet");
			QFile::link("good.qet", m_ws + "/link_in.qet");
			QFile::link("circle", m_ws + "/circle");
#else
			for (const auto &[link, target] :
					{std::pair(m_ws + "/junction", m_ws + "-other"),
							std::pair(m_ws + "/gone", m_ws + "-gone")}) {
				if (QFileInfo(link).isJunction()) continue;
				QDir().mkdir(target);
				QCOMPARE(QProcess::execute("cmd",
								 {"/c", "mklink", "/J",
										 QDir::toNativeSeparators(link),
										 QDir::toNativeSeparators(target)}),
						0);
			}
			QDir().rmdir(m_ws + "-gone");
#endif
			QFETCH(QString, path);
			QFETCH(bool, allowed);
			QCOMPARE(McpWorkspace::isWithin(McpWorkspace::resolve(m_ws + path),
							 McpWorkspace::roots()),
					allowed);

			// and the tools ask: nothing is written outside
			QFile::copy(m_ws + "/good.qet", m_ws + "/from.qet");
			McpServer s = server();
			const QJsonObject r = call(s, "qet_export",
					{{"project", m_ws + "/from.qet"}, {"format", "info"},
							{"output", m_ws + path}, {"overwrite", true}});
			QCOMPARE(r["isError"].toBool(), !allowed);
			QVERIFY(!QFile::exists(m_ws + "-other/new.qet"));
		}

		void cannotBeFollowed()
		{
			QCOMPARE(McpWorkspace::resolve("~other/new.qet"), QString());
			QCOMPARE(McpWorkspace::resolve("~/a.qet"),
					QFileInfo(QDir::homePath()).canonicalFilePath() + "/a.qet");
#ifdef Q_OS_WIN
			// must not become a folder of this drive
			QCOMPARE(McpWorkspace::resolve("//nohost/share/x.qet"), QString());
			// nor be asked for, unless the user works there
			const QStringList ours{"C:/x", "//Server/share/projects"};
			for (const char *other : {"\\\\nohost\\share\\x.qet",
						 "//nohost/share", "//server/other/x.qet",
						 "\\\\?\\UNC\\nohost\\share\\x", "//./pipe/x",
						 "///nohost/share/x", "/\\nohost\\share\\x"})
				QVERIFY2(McpWorkspace::isOtherShare(other, ours), other);
			QVERIFY(!McpWorkspace::isOtherShare("//server/SHARE/x.qet", ours));
			QVERIFY(!McpWorkspace::isOtherShare("C:/x/y.qet", ours));
			// The name it was set up with, when Windows knows it by another
			qputenv("QET_MCP_WORKSPACE", "\\\\corp\\dfs\\projects");
			QVERIFY(!McpWorkspace::isOtherShare(
					"\\\\corp\\dfs\\projects\\x.qet", {"//fs01/projects$"}));
			QVERIFY(McpWorkspace::isOtherShare(
					"//corp/other/x.qet", {"//fs01/projects$"}));
			qputenv("QET_MCP_WORKSPACE", m_ws.toUtf8());
			McpServer s = server();
			QVERIFY(text(
					call(s, "qet_query", {{"project", "//nohost/share/x.qet"}}))
							.contains("outside the workspace"));
#endif
		}

		void workspaceIsTheStartFolderUnlessSet()
		{
			for (const QByteArray &value : {QByteArray(), QByteArray(" "),
						 QByteArray(1, QDir::listSeparator().toLatin1())}) {
				qputenv("QET_MCP_WORKSPACE", value);
				QCOMPARE(McpWorkspace::roots(),
						QStringList{QFileInfo(QDir::currentPath())
										.canonicalFilePath()});
			}
			// never the whole disk, unless the user names it
			const QString before = QDir::currentPath();
			const QString disk = QDir::rootPath();
			QVERIFY(QDir::setCurrent(disk));
			qunsetenv("QET_MCP_WORKSPACE");
			const QStringList unasked = McpWorkspace::roots();
			McpServer s = server();
			const QString refused = text(
					call(s, "qet_query", {{"project", m_ws + "/good.qet"}}));
			qputenv("QET_MCP_WORKSPACE", disk.toUtf8());
			const QStringList asked = McpWorkspace::roots();
			QVERIFY(QDir::setCurrent(before));
			QCOMPARE(unasked, QStringList());
			QVERIFY2(refused.contains("Allowed: nothing yet"),
					qPrintable(refused));
			QCOMPARE(asked, QStringList{disk});
		}

#ifndef Q_OS_WIN
		/// What is used is what was judged, not the text given
		void checkedPathIsUsed()
		{
			QVERIFY(QDir().mkpath(m_ws + "/a/b"));
			QFile::link("a/b", m_ws + "/deep");
			QFile::remove(m_ws + "/a/x.qet");
			McpServer s = server();
			const QJsonObject a = answer(call(s, "qet_export",
					{{"project", m_ws + "/good.qet"}, {"format", "info"},
							{"output", m_ws + "/deep/../x.qet"}}));
			QCOMPARE(a["output"].toString(), m_ws + "/a/x.qet");
			QVERIFY(QFile::exists(m_ws + "/a/x.qet"));
			QVERIFY(!QFile::exists(m_ws + "/x.qet"));
		}
#endif

		/// "overwrite" is for an earlier export, not for the drawing itself
		void exportKeepsTheProject()
		{
			McpServer s = server();
			QVERIFY(text(
					call(s, "qet_export",
							{{"project", m_ws + "/good.qet"}, {"format", "bom"},
									{"output", m_ws + "/./good.qet"},
									{"overwrite", true}}))
							.contains("must differ"));
#ifndef Q_OS_WIN
			// A second name of the same file
			QCOMPARE(::link(qPrintable(m_ws + "/good.qet"),
							 qPrintable(m_ws + "/hard.qet")),
					0);
			QVERIFY(text(
					call(s, "qet_export",
							{{"project", m_ws + "/good.qet"}, {"format", "bom"},
									{"output", m_ws + "/hard.qet"},
									{ "overwrite",
										true }}))
							.contains("must differ"));
			// A folder that gets a file per folio, one of them a link
			QVERIFY(QDir().mkpath(m_ws + "/sheets"));
			QVERIFY(QFile::link(
					m_ws + "-other/secret.qet", m_ws + "/sheets/01.png"));
			QVERIFY(text(
					call(s, "qet_export",
							{{"project", m_ws + "/good.qet"}, {"format", "png"},
									{"output", m_ws + "/sheets"},
									{ "overwrite",
										true }}))
							.contains("leads out"));
#endif
		}

		void existingFileIsKept()
		{
			McpServer s = server();
			const QJsonObject arguments{{"project", m_ws + "/good.qet"},
					{"format", "info"}, {"output", m_ws + "/crash.qet"}};
			QVERIFY(text(call(s, "qet_export", arguments))
							.contains("already exists"));
			QVERIFY(text(call(s, "qet_live_save_project",
								 {{"path", m_ws + "/crash.qet"},
										 {"overwrite", true}}))
							.contains("already exists"));
		}

		void noOtherProgram()
		{
			McpServer s = server();
			QVERIFY(call(s, "qet_query",
					{{"project", m_ws + "/good.qet"},
							{"binary", "/bin/true"}})["isError"]
							.toBool());
			// empty is left out
			QCOMPARE(answer(call(s, "qet_query",
							 {{"project", m_ws + "/good.qet"},
									 {"binary", ""}}))["ok"]
							 .toBool(),
					true);
		}

		/// The file QElectroTech writes is beside the scripts folder
		void infoBesideScripts()
		{
			qunsetenv("QET_MCP_INFO_FILE");
			write(m_ws + "/qet-assistant.json", R"({"house_style":"Mine"})");
			for (const char *name : {"/scripts", "/scripts/"}) {
				qputenv("QET_MCP_SCRIPTS_DIR", (m_ws + name).toUtf8());
				McpServer s = server();
				const QString about = text(call(s, "qet_about", {}));
				qunsetenv("QET_MCP_SCRIPTS_DIR");
				QVERIFY2(about.contains("Mine"), name);
			}
		}

#ifdef Q_OS_WIN
		/// A project opened from a mapped drive stays on it, and is still
		/// held to where the drive leads
		void mappedDrive()
		{
			const QString inside = QDir::toNativeSeparators(m_ws);
			if (QFileInfo::exists("Q:/") ||
					QProcess::execute("subst", {"Q:", inside}))
				QSKIP("no free drive letter Q");
			const QString given = "Q:/good.qet";
			const QString resolved = McpWorkspace::resolve(given);
			const QString used = McpWorkspace::onSameDrive(resolved, given);
			QProcess::execute("subst", {"Q:", "/D"});
			QCOMPARE(resolved.toLower(), (m_ws + "/good.qet").toLower());
			QCOMPARE(used, given);
		}
#endif

		void argumentTypes()
		{
			McpServer s = server();
			QCOMPARE(text(call(s, "qet_query", {})),
					QString("'project' is required"));
			QVERIFY(text(call(s, "qet_query", {{"project", 5}}))
							.contains("type string"));
			QVERIFY(text(call(s, "qet_live_show_folio", {{"folio", 1.5}}))
							.contains("type integer"));
			QVERIFY(text(call(s, "qet_query",
								 {{"project", m_ws + "/good.qet"},
										 {"elements_dir", m_ws + "/none"}}))
							.contains("no such elements"));
		}

		// --------------------------------------- the QElectroTech it starts

		void query()
		{
			McpServer s = server();
			const QJsonObject a = answer(call(s, "qet_query",
					{{"project", m_ws + "/good.qet"},
							{"sql", "SELECT 'é\"\\'"}}));
			QVERIFY2(a["ok"].toBool(), qPrintable(a["stderr"].toString()));
			QCOMPARE(a["row_count"].toInt(), 1);
			// the query reached the script whole
			const QString script = a["rows"][0]["script"].toString();
			QVERIFY2(script.contains(R"(var sql = "SELECT 'é\"\\'";)"),
					qPrintable(script));
		}

		/// The collection a call names comes before the server's own
		void elementsDir()
		{
			McpServer s({QCoreApplication::applicationFilePath(),
					{"--common-elements-dir=/a", "--lang-dir=/b"}, {}});
			QJsonObject arguments{{"project", m_ws + "/good.qet"}};
			QCOMPARE(answer(call(s, "qet_query", arguments))["rows"][0]["args"]
							 .toString(),
					QString("--common-elements-dir=/a --lang-dir=/b "
							"--mcp-worker"));
			arguments["elements_dir"] = m_ws + "/sub";
			QCOMPARE(answer(call(s, "qet_query", arguments))["rows"][0]["args"]
							 .toString(),
					QString("--lang-dir=/b --mcp-worker"));
		}

		/// The user may move a collection while the server runs
		void collectionMoved()
		{
			McpServer s = server();
			qputenv("QET_MCP_INFO_FILE", (m_ws + "/moved.json").toUtf8());
			for (const QString &folder : {QString(), m_ws, m_ws + "/sub"}) {
				write(m_ws + "/moved.json",
						QJsonDocument(QJsonObject{{"folders",
											  QJsonObject{{"elements_custom",
													  folder}}}})
								.toJson());
				const QJsonObject a = answer(call(
						s, "qet_query", {{"project", m_ws + "/good.qet"}}));
				QCOMPARE(a["rows"][0]["custom"].toString(), folder);
				// and a long query is stopped by its own timeout only
				QCOMPARE(a["rows"][0]["limit"].toString(), QString("86400000"));
			}
		}

		void onlyReading_data()
		{
			QTest::addColumn<QString>("sql");
			QTest::newRow("delete") << "DELETE FROM element";
			QTest::newRow("bracket") << "(DROP TABLE element)";
			QTest::newRow("comment") << "/* x */ DELETE FROM element";
			QTest::newRow("blank") << "  ";
		}
		void onlyReading()
		{
			QFETCH(QString, sql);
			McpServer s = server();
			QVERIFY(text(
					call(s, "qet_query",
							{{"project", m_ws + "/good.qet"}, {"sql", sql}}))
							.contains("only read-only"));
		}

		void crashCostsOneCall()
		{
			McpServer s = server();
			// by a process that had already answered one: still asked once
			call(s, "qet_query", {{"project", m_ws + "/good.qet"}});
			QFile::remove(m_ws + "/asked.txt");
			QJsonObject a = answer(
					call(s, "qet_query", {{"project", m_ws + "/crash.qet"}}));
			QCOMPARE(QFileInfo(m_ws + "/asked.txt").size(), 1);
			QVERIFY(a["stderr"].toString().contains("the reason"));
			QCOMPARE(a["ok"].toBool(true), false);
			QVERIFY(a["hint"].toString().contains("stopped unexpectedly"));
			a = answer(call(s, "qet_query", {{"project", m_ws + "/good.qet"}}));
			QVERIFY(a["ok"].toBool());
		}

		/// A QElectroTech that cannot start says nothing about the project
		void stoppedBeforeTheQuestion()
		{
			McpServer s = server();
			const QJsonObject a = answer(
					call(s, "qet_query", {{"project", m_ws + "/early.qet"}}));
			QCOMPARE(a["ok"].toBool(true), false);
			QCOMPARE(a["exit_code"].toInt(), 3);
			QVERIFY(a["hint"].toString().contains("not the reason"));
			QVERIFY(a["stderr"].toString().contains("no start"));
		}

		/// Stopped while nobody asked it anything: no call is lost
		void crashBetweenCalls()
		{
			McpServer s = server();
			QVERIFY(answer(call(
					s, "qet_query", {{"project", m_ws + "/later.qet"}}))["ok"]
							.toBool());
			QVERIFY(answer(call(
					s, "qet_query", {{"project", m_ws + "/good.qet"}}))["ok"]
							.toBool());
		}

		void endlessLoopIsStopped()
		{
			McpServer s = server();
			QJsonObject a = answer(call(s, "qet_query",
					{{"project", m_ws + "/hang.qet"}, {"timeout", 1}}));
			QVERIFY(a["timed_out"].toBool());
			a = answer(call(s, "qet_query", {{"project", m_ws + "/good.qet"}}));
			QVERIFY(a["ok"].toBool());
		}

		void printingIsNotAnAnswer()
		{
			McpServer s = server();
			QVERIFY(answer(call(
					s, "qet_query", {{"project", m_ws + "/noise.qet"}}))["ok"]
							.toBool());
		}

		void exportRuns()
		{
			McpServer s = server();
			auto run = [&](const QString &project,
							   const QJsonObject &more = {}) {
				QJsonObject a{{"project", m_ws + project}, {"format", "pdf"},
						{"output", m_ws + "/out.pdf"}, {"overwrite", true}};
				for (auto it = more.begin(); it != more.end(); ++it)
					a[it.key()] = it.value();
				return answer(call(s, "qet_export", a));
			};
			QJsonObject a = run("/good.qet", {{"source_date_epoch", 5}});
			QVERIFY(a["ok"].toBool());
			QVERIFY(a["output_exists"].toBool());
			QCOMPARE(a["stdout"].toString(), QString("5"));
			QCOMPARE(run("/good.qet")["stdout"].toString(), QString());
			a = run("/crash.qet",
					{{"reproducible", true}}); // the old file is there
			QCOMPARE(a["ok"].toBool(true), false);
			QCOMPARE(a["reproducible"].toBool(true), false);
			QVERIFY(run("/hang.qet", {{"timeout", 1}})["timed_out"].toBool());
		}

		void queryNeedsConsent()
		{
			qunsetenv("QET_ENABLE_SCRIPTING");
			McpServer s = server();
			const QJsonObject a = answer(
					call(s, "qet_query", {{"project", m_ws + "/good.qet"}}));
			QCOMPARE(a["ok"].toBool(true), false);
			QVERIFY(a["hint"].toString().contains("QET_ENABLE_SCRIPTING"));
		}

		// ------------------------------------- the tools without QElectroTech

#ifdef QET_HAS_SCRIPTING
		/// The rules answer as the Python server's do: that one is tested
		/// with the same file (test_qet_mcp.py, TestLayoutFixture)
		void layoutAsInPython()
		{
			auto contents = [](const QString &path) {
				QFile f(path);
				return f.open(QIODevice::ReadOnly)
							   ? QString::fromUtf8(f.readAll())
							   : QString();
			};
			QJSEngine engine;
			engine.globalObject().setProperty(
					"tools", contents(":/mcp/tools.json"));
			engine.globalObject().setProperty("cases",
					contents(QET_SOURCE "/misc/qet-mcp/fixtures/layout.json"));
			const QJSValue r = engine.evaluate(contents(":/mcp/layout.js") +
											   R"(
var l = qetMcpLayout(JSON.parse(tools).layout);
function different(a, b, at) {
	if (a === null || typeof a !== 'object')
		return a === b || Math.abs(a - b) < 1e-9 ? '' :
			at + ': ' + JSON.stringify(a) + ' not ' + JSON.stringify(b) + '\n';
	return Object.keys(Object.assign({}, a, b)).map(function (k) {
		return different(a[k] === undefined ? null : a[k],
			b && b[k] !== undefined ? b[k] : 'nothing', at + '/' + k);
	}).join('');
}
var n = 0;
JSON.parse(cases).map(function (c, i) {
	var answer = l.answer([l.folio(c.folio, c.max_shift)], 'auto', 1e6);
	delete answer.note;
	answer.findings.forEach(function (f) { delete f.note; n++; });
	return different(answer, c.answer, i);
}).join('') || n;
)");
			QVERIFY2(r.isNumber(), qPrintable(r.toString().left(2000)));
			QVERIFY(r.toInt() > 100);
		}
#endif

		void readProject()
		{
			write(m_ws + "/two.qet",
					"<project title='t' version='1'>"
					"<diagram title='one' order='1'><elements>"
					"<element uuid='{a}' type='embed://x/coil.elmt' x='1' "
					"y='2'>"
					"<elementInformations><elementInformation name='label'>"
					" K1 </elementInformation></elementInformations></element>"
					"<element uuid='{b}' type='embed://x/bare.elmt'/>"
					"</elements><conductors><conductor num='5'/></conductors>"
					"</diagram><diagram title='deux é'/></project>");
			McpServer s = server();
			const QString path = m_ws + "/two.qet";
			QJsonObject a =
					answer(call(s, "qet_project_info", {{"path", path}}));
			QCOMPARE(a["folio_count"].toInt(), 2);
			QCOMPARE(a["element_count"].toInt(), 2);
			QCOMPARE(a["conductor_count"].toInt(), 1);
			QCOMPARE(a["folios"][1]["title"].toString(), QString("deux é"));
			a = answer(call(s, "qet_elements", {{"path", path}}));
			QCOMPARE(a["elements"][0]["label"].toString(), QString("K1"));
			QCOMPARE(a["elements"][0]["name"].toString(), QString("coil"));
			// not one that says null
			QVERIFY(a["elements"][1]["info"].toObject().isEmpty());
			a = answer(call(s, "qet_elements",
					{{"path", path}, {"name_contains", "BARE"}}));
			QCOMPARE(a["count"].toInt(), 1);
			QVERIFY(text(
					call(s, "qet_elements", {{"path", m_ws + "/good.qet"}}))
							.contains("good.qet"));
		}

		void buildElement_data()
		{
			QTest::addColumn<QJsonObject>("changed");
			QTest::addColumn<QString>("refused");
			const QJsonObject line{{"type", "line"}, {"x1", 0}, {"y1", 0},
					{"x2", 0}, {"y2", 9}};
			auto with = [&line](const char *key, const QJsonValue &value) {
				QJsonObject p = line;
				p[QLatin1String(key)] = value;
				return QJsonObject{{"parts", QJsonArray{p}}};
			};
			QTest::newRow("good") << QJsonObject{} << QString();
			QTest::newRow("no such part")
					<< with("type", "blob") << QString("unknown type");
			QTest::newRow("unknown key")
					<< with("x3", 1) << QString("unexpected 'x3'");
			QTest::newRow("not a number")
					<< with("x1", "a") << QString("expected a number");
			QTest::newRow("bad uuid")
					<< with("uuid", "1") << QString("uuid must look like");
			QTest::newRow("no terminals")
					<< QJsonObject{{"terminals", QJsonArray{}}}
					<< QString("cannot be connected");
			QTest::newRow("bad side")
					<< QJsonObject{{"terminals",
							   QJsonArray{QJsonObject{{"x", 0}, {"y", 0},
									   {"orientation", "up"}}}}}
					<< QString("orientation is one of");
			QTest::newRow("no names") << QJsonObject{{"names", QJsonObject{}}}
									  << QString("names must be");
			QTest::newRow("outside")
					<< QJsonObject{{"output", m_ws + "-other/x.elmt"}}
					<< QString("outside");
		}
		void buildElement()
		{
			QFETCH(QJsonObject, changed);
			QFETCH(QString, refused);
			McpServer s = server();
			const QString path = m_ws + "/new/coil.elmt";
			QFile::remove(path);
			QJsonObject a{{"output", path},
					{"names", QJsonObject{{"en", "Coil <é>"}}}, {"uuid", ""},
					{"parts",
							QJsonArray{QJsonObject{{"type", "line"}, {"x1", 0},
									{"y1", -3.5}, {"x2", 0}, {"y2", 9}}}},
					{"terminals", QJsonArray{QJsonObject{{"x", 0}, {"y", 20},
													 {"orientation", "s"},
													 {"name", "A2"}},
										  QJsonObject{{"x", 0}, {"y", -20},
												  {"orientation", "n"}}}}};
			for (auto it = changed.begin(); it != changed.end(); ++it)
				a[it.key()] = it.value();
			const QJsonObject r = call(s, "qet_element_build", a);
			if (!refused.isEmpty()) {
				QVERIFY(r["isError"].toBool());
				QVERIFY2(text(r).contains(refused), qPrintable(text(r)));
				QVERIFY(!QFileInfo::exists(path));
				return;
			}
			const QJsonObject made = answer(r);
			QVERIFY2(made["ok"].toBool(), qPrintable(text(r)));
			QFile file(path);
			QVERIFY(file.open(QIODevice::ReadOnly));
			QVERIFY(!file.readAll().contains("uuid=\"\""));
			QCOMPARE(made["height"].toInt(), 60);
			QCOMPARE(made["hotspot_y"].toInt(), 30);
			QCOMPARE(made["terminal_index_order"].toArray(),
					(QJsonArray{"(0,-20)", "A2"}));
			QCOMPARE(made["verified"]["names"]["en"].toString(),
					QString("Coil <é>"));
		}

		/// From one end to the other, without a window
		void storedScripts()
		{
			qputenv("QET_MCP_SCRIPTS_DIR", (m_ws + "/scripts").toUtf8());
			const auto clean =
					qScopeGuard([] { qunsetenv("QET_MCP_SCRIPTS_DIR"); });
			McpServer s = server();
			const QJsonObject script{{"id", "note"},
					{"source", "// ==QETScript==\n// @name A é\n"
							   "// ==/QETScript==\nqet.log(1);\n"}};
			QVERIFY(answer(call(s, "qet_script_install", script))["ok"]
							.toBool());
			QVERIFY(call(s, "qet_script_install", script)["isError"].toBool());
			QCOMPARE(answer(call(
							 s, "qet_script_read", {{"id", "note"}}))["source"]
							 .toString(),
					script["source"].toString());
			for (const char *id : {"../good", "a/b", "", "A"})
				QVERIFY(call(s, "qet_script_read", {{"id", id}})["isError"]
								.toBool());
			qunsetenv("QET_ENABLE_SCRIPTING");
			QVERIFY(text(call(s, "qet_script_remove", {{"id", "note"}}))
							.contains("QET_ENABLE_SCRIPTING"));
			qputenv("QET_ENABLE_SCRIPTING", "1");
			QVERIFY(!call(s, "qet_script_remove", {{"id", "note"}})["isError"]
							.toBool());
			QVERIFY(call(s, "qet_script_read", {{"id", "note"}})["isError"]
							.toBool());
		}

		/// Symbols are also searched in the installed collection, which is
		/// outside the workspace; projects are not
		void searchInstalledCollection()
		{
			const QString collection = m_ws + "-collection";
			QVERIFY(QDir().mkpath(collection));
			write(collection + "/relay.elmt",
					"<definition width='20' height='20'><names>"
					"<name lang='en'>Relay</name></names></definition>");
			McpServer s(
					{QCoreApplication::applicationFilePath(), {}, collection});
			auto search = [&](const QString &folder) {
				return call(s, "qet_element_search",
						{{"directory", folder}, {"query", "relay"}});
			};
			QCOMPARE(answer(search(collection))["total_matches"].toInt(), 1);
			// and read by the name that the search gives
			auto info = [&s](const QString &name, const QString &dir = {}) {
				QJsonObject arguments{{"path", name}};
				if (!dir.isEmpty()) arguments["elements_dir"] = dir;
				return call(s, "qet_element_info", arguments);
			};
			// The collection that was searched, not the one installed
			const QString own = m_ws + "/searched";
			QVERIFY(QDir().mkpath(own));
			write(own + "/relay.elmt", "<definition type='mine'/>");
			QCOMPARE(
					answer(info("common://relay.elmt", own))["type"].toString(),
					QString("mine"));
			QVERIFY(text(info("common://secret.qet", m_ws + "-other"))
							.contains("outside"));
#ifndef Q_OS_WIN
			// Links of an installed collection are followed, others are not
			write(m_ws + "-other/store.elmt", "<definition type='linked'/>");
			QVERIFY(QFile::link(
					m_ws + "-other/store.elmt", collection + "/l.elmt"));
			QVERIFY(QFile::link(m_ws + "-other/store.elmt", own + "/l.elmt"));
			QCOMPARE(answer(info("common://l.elmt"))["type"].toString(),
					QString("linked"));
			QVERIFY(text(info("common://l.elmt", own)).contains("outside"));
			QVERIFY(QFile::remove(collection + "/l.elmt"));
#endif
			QVERIFY(text(info("common://relay.elmt")).contains("names"));
			QVERIFY(text(info("common://../ws-other/secret.qet"))
							.contains("outside"));
			QVERIFY(text(info("company://relay.elmt")).contains("knows no"));
			QVERIFY(text(search(m_ws + "-other")).contains("outside"));
			// Named from the collection's own folder, wherever it was searched
			QVERIFY(QDir().mkpath(collection + "/sub"));
			write(collection + "/sub/relay_c.elmt",
					"<definition><names><name lang='en'>Relay c</name></names>"
					"</definition>");
			QVERIFY(text(search(collection + "/sub"))
							.contains("common://sub/relay_c.elmt"));
			QVERIFY(QFile::remove(collection + "/sub/relay_c.elmt"));
			QVERIFY(text(call(s, "qet_scan", {{"directory", collection}}))
							.contains("outside"));
			// Renamed: as many files as before, and none newer
			QVERIFY(QFile::rename(
					collection + "/relay.elmt", collection + "/relay_b.elmt"));
			QVERIFY(text(search(collection)).contains("relay_b.elmt"));
			// Another one in its place, older than the one before
			write(collection + "/relay_b.elmt",
					"<definition width='20' height='20'><names>"
					"<name lang='en'>Relay, other</name></names></definition>");
			QFile file(collection + "/relay_b.elmt");
			QVERIFY(file.open(QIODevice::ReadWrite));
			QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-9),
					QFileDevice::FileModificationTime));
			file.close();
			QVERIFY(text(search(collection)).contains("Relay, other"));
		}

#ifndef Q_OS_WIN
		void scanFollowsNoLinkOut()
		{
			const QString folder = m_ws + "/scan";
			QVERIFY(QDir().mkpath(folder));
			write(folder + "/in.qet",
					"<project><autonum><conductor cable='W2'/></autonum>"
					"<conductors><conductor "
					"cable='W1'/></conductors></project>");
			write(m_ws + "-other/out.qet",
					"<project><conductors><conductor cable='W-secret-9'/>"
					"</conductors></project>");
			QVERIFY(QFile::link(m_ws + "-other/out.qet", folder + "/link.qet"));
			McpServer s = server();
			const QJsonObject r = call(s, "qet_scan",
					{{ "directory",
						folder }});
			QCOMPARE(answer(r)["total"].toInt(), 1); // the rule is no wire
			QCOMPARE(answer(r)["non_empty"].toInt(), 1);
			QVERIFY(text(r).contains("leads out"));
			QVERIFY(!text(r).contains("W-secret-9"));
			// A link to itself leads nowhere, and hides nothing else
			QVERIFY(QFile::link(folder + "/loop.qet", folder + "/loop.qet"));
			QCOMPARE(answer(call(s, "qet_scan",
							 {{ "directory",
								 folder }}))["non_empty"]
							 .toInt(),
					1);
			// A refused one takes no place of those that may be unpacked
			QVERIFY(QFile::link(m_ws + "-other/out.qet", folder + "/a.qetz"));
			write(folder + "/b.qetz", "not a zip");
			const QJsonObject few = answer(call(
					s, "qet_scan", {{"directory", folder}, {"max_qetz", 1}}));
			QVERIFY(!few.contains("skipped_qetz"));

			// Nor is a circuit in a folder of them imported
			write(m_ws + "-other/x.circ", "");
			QVERIFY(QFile::link(m_ws + "-other/x.circ", folder + "/x.circ"));
			QVERIFY(text(call(s, "qet_fluidsim_import",
								 {{"circuit", folder},
										 {"output", m_ws + "/fluid.qet"}}))
							.contains("leads out"));

			// Symbols too, except in an installed collection, where a folder
			// can be a link as well
			QVERIFY(QDir().mkpath(m_ws + "-other/symbols"));
			write(m_ws + "-other/symbols/deep.elmt",
					"<definition><names><name lang='en'>Deep</name></names>"
					"</definition>");
			QVERIFY(QFile::link(m_ws + "-other/symbols", folder + "/symbols"));
			const QByteArray symbol =
					"<definition><names><name lang='en'>Hidden</name></names>"
					"</definition>";
			write(m_ws + "-other/hidden.elmt", symbol);
			QVERIFY(QFile::link(
					m_ws + "-other/hidden.elmt", folder + "/hidden.elmt"));
			QCOMPARE(answer(call(s, "qet_element_search",
							 {{ "directory",
								 folder }}))["indexed"]
							 .toInt(-1),
					0);
			McpServer t({QCoreApplication::applicationFilePath(), {}, folder});
			QCOMPARE(answer(call(t, "qet_element_search",
							 {{ "directory",
								 folder }}))["indexed"]
							 .toInt(-1),
					2);
		}
#endif

		/// Of a recording that was moved and linked to, only the link goes
		void removedLinkKeepsItsFolder()
		{
			const QString kept = m_ws + "-other/kept";
			const QString link = m_ws + "/rec/recordings/moved";
			QVERIFY(QDir().mkpath(kept));
			QVERIFY(QDir().mkpath(m_ws + "/rec/recordings"));
			write(kept + "/recording.json", "{}");
#ifdef Q_OS_WIN
			QCOMPARE(QProcess::execute(
							 "cmd", {"/c", "mklink", "/J",
											QDir::toNativeSeparators(link),
											QDir::toNativeSeparators(kept)}),
					0);
#else
			QVERIFY(QFile::link(kept, link));
#endif
			qputenv("QET_MCP_SCRIPTS_DIR", (m_ws + "/rec/scripts").toUtf8());
			const auto reset =
					qScopeGuard([] { qunsetenv("QET_MCP_SCRIPTS_DIR"); });
			McpServer s = server();
			const QJsonObject r =
					call(s, "qet_recording_remove", {{"id", "moved"}});
			QVERIFY2(!r["isError"].toBool(), qPrintable(text(r)));
			QVERIFY(QFile::exists(kept + "/recording.json"));
			QVERIFY(!QFileInfo::exists(link));
		}

		/// The user's own collection, as typed in the settings
		void ownCollection()
		{
			const QString folder = m_ws + "/Own";
			QVERIFY(QDir().mkpath(folder + "/sub"));
			write(folder + "/sub/lamp.elmt",
					"<definition><names><name lang='en'>Lamp</name></names>"
					"</definition>");
#ifdef Q_OS_WIN
			qputenv("QET_CUSTOM_ELEMENTS_DIR", folder.toUpper().toUtf8());
#else
			qputenv("QET_CUSTOM_ELEMENTS_DIR", folder.toUtf8());
#endif
			const auto reset =
					qScopeGuard([] { qunsetenv("QET_CUSTOM_ELEMENTS_DIR"); });
			McpServer s = server();
			QVERIFY(text(call(s, "qet_element_search",
								 {{"directory", folder}, {"query", "lamp"}}))
							.contains("custom://sub/lamp.elmt"));
		}

		/// A collection that cannot be resolved allows nothing
		void noFolderIsNotEveryFolder()
		{
			QVERIFY(!McpWorkspace::isWithin("/etc/passwd", {QString()}));
			QVERIFY(!McpWorkspace::isWithin("//server/share", {QString()}));
			QVERIFY(McpWorkspace::isWithin("/a/b", {QString(), "/a"}));
		}

#ifdef QET_HAS_SCRIPTING
		/// The layout rules run in the server itself: they end in time
		void evaluateWithin()
		{
			QJSEngine quick;
			QCOMPARE(McpCommon::evaluateWithin(quick, "6 * 7", 60000).toInt(),
					42);
			QVERIFY(!quick.isInterrupted());
			QJSEngine endless;
			McpCommon::evaluateWithin(endless, "for (;;) ;", 100);
			QVERIFY(endless.isInterrupted());
		}
#endif

		/// A file an operation names is held to the allowed folders too
		void editPaths()
		{
			McpServer s = server();
			auto edit = [&](const QString &file) {
				return text(call(s, "qet_edit",
						{{"project", m_ws + "/good.qet"},
								{"output", m_ws + "/edited.qet"},
								{"operations",
										QJsonArray{QJsonObject{
												{"op", "add_image"},
												{"folio", 0}, {"file", file},
												{"x", 0}, {"y", 0}}}}}));
			};
			QVERIFY(edit(m_ws + "-other/secret.qet").contains("outside"));
			QVERIFY(edit("$t").contains("not a reference"));
			QVERIFY(!edit(m_ws + "/good.qet").contains("outside"));
			QVERIFY(text(
					call(s, "qet_edit",
							{{"project", m_ws + "/good.qet"},
									{"output", m_ws + "/edited.qet"},
									{"operations",
											QJsonArray{QJsonObject{
													{"op", "add_element"},
													{"folio", 0},
													{"path",
															QJsonArray{
																	"common://"
																	"a.elmt"}},
													{"x", 0}, {"y", 0}}}}}))
							.contains("must be text"));
			QVERIFY(text(
					call(s, "qet_edit",
							{{"project", m_ws + "/good.qet"},
									{"output", m_ws + "/good.qet"},
									{"overwrite", true},
									{"operations", QJsonArray{QJsonObject{{"op",
														   "add_folio"}}}}}))
							.contains("must differ"));
		}

		/// So is a symbol, by its file or from a collection
		void editSymbols()
		{
			QVERIFY(QDir().mkpath(m_ws + "/lib"));
			McpServer s = server();
			QString op = "add_element";
			auto edit = [&](const QString &symbol) {
				return text(call(s, "qet_edit",
						{{"project", m_ws + "/good.qet"},
								{"output", m_ws + "/edited.qet"},
								{"overwrite", true},
								{"elements_dir", m_ws + "/lib"},
								{"operations",
										QJsonArray{QJsonObject{{"op", op},
												{"folio", 0}, {"path", symbol},
												{"x", 0}, {"y", 0}}}}}));
			};
			QVERIFY(edit(m_ws + "-other/a.elmt").contains("outside"));
			QVERIFY(edit("$t").contains("not a reference"));
			op = "place_element";
			QVERIFY(edit(m_ws + "-other/a.elmt").contains("outside"));
			QVERIFY(edit("common://../a.elmt").contains("leads out"));
			op = "add_element";
			QVERIFY(edit("../ws-other/a.elmt").contains("outside"));
			for (const char *out : {"common://../../ws-other/a.elmt",
						 "custom://x/../../a.elmt", "common://..\\a.elmt",
						 "common://.common://./a.elmt",
						 "common://x/.. /.. /a.elmt", "common://.../a.elmt"})
				QVERIFY2(edit(out).contains("leads out"), out);
			for (const QString &in :
					{m_ws + "/lib/a.elmt", QString("common://x/a..b.elmt"),
							QString("embed://import/a.elmt")}) {
				const QString said = edit(in);
				QVERIFY2(!said.contains("outside") &&
								 !said.contains("leads out"),
						qPrintable(in));
			}
#ifndef Q_OS_WIN
			QVERIFY(QFile::link(
					m_ws + "-other/secret.qet", m_ws + "/lib/out.elmt"));
			QVERIFY(edit("common://out.elmt").contains("leads out"));
#endif
		}

		// -------------------------------------------------------- live mode

		void noWindow()
		{
			McpServer s = server();
			QVERIFY(text(call(s, "qet_live_status", {}))
							.contains("qet-assistant.json"));
			QVERIFY(!answer(call(s, "qet_about", {}))["found"].toBool(true));
		}

		void live()
		{
			QLocalServer window;
			QVERIFY(window.listen(
					"qet-tst-mcp-" +
					QString::number(QCoreApplication::applicationPid())));
			liveInfo(window.fullServerName());
			QJsonObject asked;
			QJsonObject result;
			auto ask = [&](const QString &tool, const QJsonObject &arguments,
							   const QByteArray &reply) {
				asked = {};
				QThread *client = QThread::create([&] {
					McpServer s = server();
					result = call(s, tool, arguments);
				});
				client->start();
				if (window.waitForNewConnection(5000)) {
					QLocalSocket *socket = window.nextPendingConnection();
					while (!socket->canReadLine() &&
							socket->waitForReadyRead(5000)) {
					}
					asked = QJsonDocument::fromJson(socket->readLine())
									.object();
					// in two pieces: one read is not one answer
					socket->write(reply.left(5));
					socket->waitForBytesWritten(1000);
					QTest::qWait(50);
					socket->write(reply.mid(5));
					socket->waitForBytesWritten(1000);
					delete socket;
				}
				client->wait();
				delete client;
			};
			ask("qet_live_show_folio", {{"folio", 2}},
					"{\"id\":1,\"ok\":true}\n");
			QCOMPARE(asked["cmd"].toString(), QString("show_folio"));
			QCOMPARE(asked["folio"].toInt(), 2);
			QCOMPARE(asked["token"].toString(), QString("secret"));
			QCOMPARE(text(result), QString("{\"ok\":true}"));

			ask("qet_live_screenshot", {},
					"{\"ok\":true,\"png_base64\":\"AAAA\"}\n");
			QCOMPARE(std::as_const(result)["content"][0]["type"].toString(),
					QString("image"));
			QCOMPARE(std::as_const(result)["content"][0]["data"].toString(),
					QString("AAAA"));

			ask("qet_live_status", {}, "not JSON\n");
			QVERIFY(text(result).contains("could not be read"));
			QVERIFY(result["isError"].toBool());

			ask("qet_live_status", {}, "half an answer");
			QVERIFY(text(result).contains("without answering"));

			McpServer s = server();
			QVERIFY(!text(call(s, "qet_about", {})).contains("secret"));
			window.close();
			QVERIFY(text(call(s, "qet_live_status", {}))
							.contains("could not reach"));
		}

		/// Told apart from a closed window, so that it is not sent twice
		void liveAnswerIsLate()
		{
			QLocalServer window;
			QVERIFY(window.listen(
					"qet-tst-late-" +
					QString::number(QCoreApplication::applicationPid())));
			liveInfo(window.fullServerName());
			QString said;
			QThread *client = QThread::create([&] {
				McpServer s = server();
				said = text(call(s, "qet_live_run_script",
						{{"source", "1"}, {"timeout", 1}}));
			});
			client->start();
			const bool connected = window.waitForNewConnection(5000);
			client->wait();
			delete client;
			QVERIFY(connected);
			QVERIFY2(said.contains("has the request"), qPrintable(said));
		}

		void liveChangesNeedConsent_data()
		{
			QTest::addColumn<QJsonObject>("arguments");
			QTest::newRow("run_script") << QJsonObject{{"source", "1"}};
			QTest::newRow("run_stored") << QJsonObject{{"id", "a"}};
			QTest::newRow("command") << QJsonObject{{"action", "a"}};
			QTest::newRow("new_project") << QJsonObject{};
			QTest::newRow("save_project") << QJsonObject{};
			QTest::newRow("close_project") << QJsonObject{};
			QTest::newRow("print") << QJsonObject{};
			QTest::newRow("undo_last") << QJsonObject{};
		}
		void liveChangesNeedConsent()
		{
			QFETCH(QJsonObject, arguments);
			qunsetenv("QET_ENABLE_SCRIPTING");
			liveInfo("nowhere");
			McpServer s = server();
			QVERIFY(text(call(s,
								 QLatin1String("qet_live_") +
										 QLatin1String(QTest::currentDataTag()),
								 arguments))
							.contains("consent"));
		}
};

namespace
{
void behave(const QString &project)
{
	if (project.endsWith("crash.qet")) {
		fprintf(stderr, "the reason\n");
		abort();
	}
	if (project.endsWith("hang.qet"))
		for (;;) QThread::sleep(1);
}

int fakeWorker()
{
	std::string line;
	while (std::getline(std::cin, line)) {
		const QJsonObject q =
				QJsonDocument::fromJson(QByteArray::fromStdString(line))
						.object();
		if (q["project"].toString().endsWith("early.qet")) {
			fprintf(stderr, "no start\n");
			return 3;
		}
		if (q["project"].toString().endsWith("noise.qet"))
			printf("half a line");
		printf("\n%s\n", McpWorker::marker);
		fflush(stdout);
		QFile asked(QFileInfo(q["project"].toString()).path() + "/asked.txt");
		if (asked.open(QIODevice::Append)) asked.write("x");
		asked.close();
		behave(q["project"].toString());
		const QString custom =
				QSettings(qEnvironmentVariable("QET_SETTINGS_DIR") +
								  "/QElectroTech/QElectroTech.ini",
						QSettings::IniFormat)
						.value("elements-collections/custom-collection-path")
						.toString();
		const QByteArray log = QJsonDocument(
				QJsonObject{
						{"rows", QJsonArray{QJsonObject{{"script", q["script"]},
										 {"args", QCoreApplication::arguments()
														  .mid(1)
														  .join(' ')},
										 {"limit", qEnvironmentVariable(
														   "QET_SCRIPT_TIMEOUT_"
														   "MS")},
										 {"custom", custom}}}},
						{"error", ""}})
									   .toJson();
		printf("%s%s\n", McpWorker::marker,
				QJsonDocument(QJsonObject{{"result", QString::fromUtf8(log)}})
						.toJson(QJsonDocument::Compact)
						.constData());
		fflush(stdout);
		if (q["project"].toString().endsWith("later.qet")) abort();
	}
	return 0;
}
} // namespace

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	const QStringList args = app.arguments();
	// What the user set must not reach the QElectroTech the server starts
	const bool users_settings =
			qEnvironmentVariable("QET_SETTINGS_DIR") == "the user's";
	if (args.contains("--mcp-worker")) return users_settings ? 1 : fakeWorker();
	for (const char *flag : {"--export-pdf", "--info"}) {
		const int at = int(args.indexOf(QLatin1String(flag)));
		if (at < 0) continue;
		if (users_settings) return 1;
		behave(args[at + 1]);
		printf("%s", qgetenv("SOURCE_DATE_EPOCH").constData());
		QFile out(args[at + 2]);
		return out.open(QIODevice::WriteOnly) && out.write("x") == 1 ? 0 : 1;
	}
	tst_mcpserver test;
	return QTest::qExec(&test, argc, argv);
}

#include "tst_mcpserver.moc"
