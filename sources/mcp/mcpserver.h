/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#ifndef MCPSERVER_H
#define MCPSERVER_H

#include "mcpcommon.h"
#include "mcpproject.h"
#include "mcpsymbols.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QMap>
#include <QStringList>
#include <QTemporaryDir>

#include <memory>

/**
	@brief The MCP server of "qelectrotech --mcp".

	An AI assistant starts it and talks to it over stdin and stdout, one
	JSON message per line (Model Context Protocol). It opens no network
	port and no project: projects are opened by a second QElectroTech it
	starts (McpWorker), so a crash or an endless loop there costs one call
	and not the connection.

	The tools, their names and their answers are those of the Python server
	in misc/qet-mcp. Their descriptions are in misc/qet-mcp/tools.json,
	which that server writes.
*/
class McpServer
{
	public:
		struct Options {
				QString program;       ///< the QElectroTech to start
				QStringList arguments; ///< folder options to pass on to it
				QString collection;    ///< the installed element collection
		};

		explicit McpServer(const Options &options);
		~McpServer();

		/// The reply to one line, or nothing when none is due
		QByteArray reply(const QByteArray &line);

		/// Answer stdin on stdout until it closes
		int exec();

	private:
		using Failure = McpFailure;

		QJsonValue handle(const QJsonObject &message);
		QJsonValue handleAnyVersion(const QJsonObject &message);
		QJsonObject callTool(const QString &name, QJsonObject arguments);
		QJsonObject run(const QString &name, const QJsonObject &arguments);

		void checkTypes(const QJsonObject &tool, QJsonObject &arguments) const;
		void checkPaths(const QString &name, QJsonObject &arguments) const;

		QJsonObject about() const;
		QJsonObject drawingGuide(const QJsonValue &section) const;
		QJsonObject exportProject(const QJsonObject &arguments);
		QJsonObject query(const QJsonObject &arguments);

		// mcptools.cpp
		QJsonObject otherTool(
				const QString &name, const QJsonObject &arguments);
		QJsonObject check(const QJsonObject &arguments);
		QJsonObject continuity(const QJsonObject &arguments);
		QJsonObject scriptApi(const QJsonObject &arguments);
		QJsonObject runOnCopy(const QString &copy, const QString &before,
				const QJsonObject &arguments);
		QJsonObject testScript(const QJsonObject &arguments);
		QJsonObject installScript(const QJsonObject &arguments);
		QJsonObject checkRecording(const QJsonObject &arguments);
		// mcpedit.cpp
		QJsonObject edit(const QJsonObject &arguments);
		QJsonObject newProject(const QJsonObject &arguments);
		QJsonObject buildElement(const QJsonObject &arguments);
		QJsonObject importFluidSim(const QJsonObject &arguments);

		// mcplayout.cpp
		QJsonObject layoutCheck(
				const QJsonObject &arguments, bool verify, bool keep = true);
		QJsonObject liveLayoutCheck(const QJsonObject &arguments);
		QJsonObject scoreLayout(const QString &project,
				const QJsonObject &arguments, int limit, bool keep);
		void verifyFixes(QJsonObject &answer, const QJsonObject &arguments,
				const QJsonArray &split_rows);

		/// The project in @p path; a zipped one as QElectroTech reads it
		QDomDocument document(const QString &path);

		QJsonObject liveTool(
				const QString &name, const QJsonObject &arguments) const;
		QJsonObject liveCall(QJsonObject request, int timeout_s = 60) const;

		QJsonObject runOnce(const QStringList &arguments,
				const QProcessEnvironment &environment, int timeout_s) const;
		QJsonObject runScript(const QString &project, const QString &script,
				const QJsonObject &arguments, QJsonValue &value,
				bool keep = true, int messages_kept = McpCommon::kMessagesKept);
		QJsonObject askWorker(const QJsonObject &question,
				const QString &elements_dir, int timeout_s,
				bool may_retry = true);
		void stopWorker();
		/// Folder of each element collection, by scheme
		using Collections = QMap<QString, QString>;
		QStringList collectionRoots() const;
		QString collectionFile(const QString &name, const QString &elements_dir,
				bool &installed) const;
		static Collections collections(const QString &elements_dir);
		static bool prepareHome(
				const QString &home, const Collections &folders);
		QProcessEnvironment childEnvironment(const QString &home) const;

		Options m_options;
		QJsonObject m_description; ///< tools.json
		QString m_instructions;
		QJsonArray m_tools; ///< the ones this server has
		std::unique_ptr<QProcess> m_worker;
		std::unique_ptr<QTemporaryDir> m_worker_home;
		Collections m_worker_collections;
		McpSymbols m_symbols;
		/// Zipped projects as .qet files, by the hash of the original
		QList<QPair<QByteArray, std::shared_ptr<QTemporaryDir>>> m_unzipped;
};

#endif // MCPSERVER_H
