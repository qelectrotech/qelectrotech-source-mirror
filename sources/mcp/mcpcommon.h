/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#ifndef MCPCOMMON_H
#define MCPCOMMON_H

#include <QJsonObject>
#include <QString>

#ifdef QET_HAS_SCRIPTING
#include <QJSValue>
class QJSEngine;
#endif

/// What the parts of the MCP server share
namespace McpCommon
{
constexpr int kAnswerTimeoutS = 180;
constexpr int kLongestTimeoutS = 24 * 60 * 60;
constexpr int kMessagesKept = 4000;

/// True if the user allowed scripts, and with them changes to files
bool scriptingAllowed();

/// What QElectroTech tells assistants (qet-assistant.json): its file, and its
/// contents, empty if QElectroTech has not written it yet
QString infoFile();
QJsonObject assistantInfo();

/// Where the stored scripts are, and the recordings
QString scriptsFolder(const QJsonObject &info);
QString recordingsFolder(const QJsonObject &info);

/// The seconds a call may take
int timeoutOf(const QJsonObject &arguments, int fallback = kAnswerTimeoutS);

/// True if @p file is a link, or in one, that leads out of the workspace,
/// which is @p roots: read once where many files are asked about
bool leadsOut(const QString &file, const QStringList &roots);

/// True if both are the same file, by another name or a hard link too
bool sameFile(const QString &a, const QString &b);

/// A file in @p folder that ends in @p suffix, but leads out of the workspace
QString linkOutIn(const QString &folder, const QString &suffix);

#ifdef QET_HAS_SCRIPTING
/// What @p source gives; stopped, and @p engine interrupted, after @p ms
QJSValue evaluateWithin(QJSEngine &engine, const QString &source, int ms);
#endif

/// @p value as a script writes it
QString quoted(const QJsonValue &value);
} // namespace McpCommon

#endif // MCPCOMMON_H
