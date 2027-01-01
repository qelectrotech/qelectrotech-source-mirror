/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#ifndef MCPSERVER_H
#define MCPSERVER_H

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
	in misc/qet-mcp, which has more of them. Their descriptions are in
	misc/qet-mcp/tools.json, which that server writes.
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
		/// A call refused, and why
		struct Failure {
				QString text;
		};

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

		QJsonObject liveTool(
				const QString &name, const QJsonObject &arguments) const;
		QJsonObject liveCall(QJsonObject request, int timeout_s = 60) const;

		QJsonObject askWorker(const QJsonObject &question,
				const QString &elements_dir, int timeout_s,
				bool may_retry = true);
		void stopWorker();
		/// Folder of each element collection, by scheme
		using Collections = QMap<QString, QString>;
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
};

#endif // MCPSERVER_H
