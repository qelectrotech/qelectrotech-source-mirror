/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#ifndef MCPPROJECT_H
#define MCPPROJECT_H

#include <QDomDocument>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>

#include <functional>

/// A call refused, and why
struct McpFailure {
		QString text;
};

/**
	@brief What the MCP server reads from project and symbol files.

	From the saved file, without opening the project in QElectroTech. The
	answers are those of the Python server in misc/qet-mcp; folios are
	numbered from 1, as in the application.
*/
namespace McpProject
{
/// The document in @p path, a .qet or .elmt file
QDomDocument read(const QString &path);

/// An attribute, null when there is none (and not the empty text)
QJsonValue attribute(const QDomElement &e, const char *name);
/// The text of @p e before its first child element
QString text(const QDomElement &e);
/// @p e and everything in it called @p tag, in the order of the file
QList<QDomElement> all(const QDomElement &e, const QString &tag);
/// The terminals in the order a script counts them, and whether two are at
/// the same point, which leaves their order open
QPair<QList<QDomElement>, bool> terminalsInIndexOrder(const QDomElement &e);

QJsonObject info(const QDomElement &root, const QString &path);
QJsonObject elements(const QDomElement &root, const QJsonObject &arguments);
QJsonObject items(const QDomElement &root, const QJsonObject &arguments);
QJsonObject conductors(const QDomElement &root, const QJsonObject &arguments);
QJsonObject diff(const QDomElement &before, const QDomElement &after);
QJsonObject elementInfo(const QDomElement &root, const QString &path);

/// @p open gives the document of one project, or throws McpFailure; a
/// project that @p leads_out of the workspace is not opened
QJsonObject scan(const QJsonObject &arguments,
		const std::function<bool(const QString &)> &leads_out,
		const std::function<QDomDocument(const QString &)> &open);
} // namespace McpProject

#endif // MCPPROJECT_H
