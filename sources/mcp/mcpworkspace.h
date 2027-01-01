/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#ifndef MCPWORKSPACE_H
#define MCPWORKSPACE_H

#include <QString>
#include <QStringList>

/**
	@brief Which files an assistant may name.

	Every path in a tool call was written by a language model, possibly
	steered by text it read in a project. So each is resolved to the file
	it really means, links included, and refused outside the workspace:
	QET_MCP_WORKSPACE, or the folder the server was started in.
*/
namespace McpWorkspace
{

/// "~" and "~/..." as the user's home folder
QString expandUser(const QString &path);

/**
	@brief The absolute path @p path really leads to: "..", and links
	followed one after another as the system does it, also a link to a
	file that does not exist yet, which writing would create.
	Empty when that cannot be told, as when the links go in a circle.
*/
QString resolve(const QString &path);

/**
	@brief @p resolved, which is resolve(given), on the drive @p given names.

	On Windows a mapped drive resolves to the network folder behind it.
	QElectroTech does not know that as the project it has open from the
	drive, and would open it a second time.
*/
QString onSameDrive(const QString &resolved, const QString &given);

/**
	@brief True if @p path, as written, names a shared folder (Windows:
	"\\\\server\\share") that none of @p allowed is in. It does not touch the
	file system: asking for a file there makes Windows log in to that server.
*/
bool isOtherShare(const QString &path, const QStringList &allowed);

/// True if the resolved @p path is one of @p roots or below one
bool isWithin(const QString &path, const QStringList &roots);

/// The resolved folders listed in an environment variable
QStringList foldersFromEnvironment(const char *name);

/// The workspace's folders: QET_MCP_WORKSPACE, or the folder the server was
/// started in unless that is the whole disk. Empty allows nothing, except when
/// the user took the limit away with QET_MCP_ALLOW_ANY_PATH=1 (isUnlimited()).
QStringList roots();
bool isUnlimited();
} // namespace McpWorkspace

#endif // MCPWORKSPACE_H
