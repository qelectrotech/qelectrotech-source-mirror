/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpworkspace.h"

#include <QDir>
#include <QFileInfo>

#ifndef Q_OS_WIN
#include <deque>
#include <filesystem>

namespace fs = std::filesystem;
#endif

#ifndef Q_OS_WIN
namespace
{
fs::path toPath(const QString &s)
{
	return fs::path(QFile::encodeName(s).toStdString());
}

QString toString(const fs::path &p)
{
	return QFile::decodeName(QByteArray::fromStdString(p.string()));
}

constexpr int kMaxLinks = 40; // as Linux
} // namespace
#endif

namespace McpWorkspace
{

QString expandUser(const QString &path)
{
	if (path == QLatin1String("~")) return QDir::homePath();
	if (path.startsWith(QLatin1String("~/"))
#ifdef Q_OS_WIN
			|| path.startsWith(QLatin1String("~\\"))
#endif
	) {
		return QDir::homePath() + QLatin1Char('/') + path.mid(2);
	}
	return path;
}

QString resolve(const QString &path)
{
#ifdef Q_OS_WIN
	// Windows takes ".." off the text before it looks at any link, and drops
	// dots and spaces at the end of a name
	const QString plain = QDir::cleanPath(
			QFileInfo(QDir::fromNativeSeparators(expandUser(path)))
					.absoluteFilePath());
	const QStringList names = plain.split(QLatin1Char('/'));
	for (const QString &name : names)
		if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
			return QString();
	// The system follows links and junctions, and knows the long names and
	// the letter case, for as much of the path as exists
	QString tail;
	for (QString head = plain;;) {
		const QFileInfo info(head);
		const QString real = info.canonicalFilePath();
		if (!real.isEmpty()) return QDir::cleanPath(real + tail);
		// A link to what does not exist: writing would create it there
		if (info.isSymbolicLink() || info.isJunction()) return QString();
		const QString parent = info.path();
		if (parent == head) return QString();
		tail.prepend(QLatin1Char('/') + info.fileName());
		head = parent;
	}
#else
	std::error_code error;
	const fs::path start = fs::absolute(toPath(expandUser(path)), error);
	if (error) return QString();

	fs::path done = start.root_path();
	std::deque<fs::path> rest;
	for (const fs::path &part : start.relative_path()) rest.push_back(part);

	int links = 0;
	while (!rest.empty()) {
		const fs::path part = rest.front();
		rest.pop_front();
		if (part.empty() || part == ".") continue;
		if (part == "..") {
			done = done.parent_path();
			continue;
		}
		const fs::path next = done / part;
		if (!fs::is_symlink(fs::symlink_status(next, error))) {
			done = next;
			continue;
		}
		if (++links > kMaxLinks) return QString();
		const fs::path target = fs::read_symlink(next, error);
		if (error) return QString();
		if (target.has_root_path()) done = (done / target).root_path();
		std::deque<fs::path> parts;
		for (const fs::path &p : target.relative_path()) parts.push_back(p);
		rest.insert(rest.begin(), parts.begin(), parts.end());
	}

	return toString(done);
#endif
}

bool isWithin(const QString &path, const QStringList &roots)
{
#ifdef Q_OS_WIN
	constexpr Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
	constexpr Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
	if (path.isEmpty()) return false;
	for (const QString &root : roots) {
		if (!path.compare(root, cs)) return true;
		const QString folder = root.endsWith(QLatin1Char('/'))
									   ? root
									   : root + QLatin1Char('/');
		if (path.startsWith(folder, cs)) return true;
	}
	return false;
}

QStringList foldersFromEnvironment(const char *name)
{
	QStringList folders;
	const QStringList parts =
			qEnvironmentVariable(name).split(QDir::listSeparator());
	for (const QString &part : parts) {
		if (part.trimmed().isEmpty()) continue;
		const QString folder = resolve(part);
		if (!folder.isEmpty()) folders << folder;
	}
	return folders;
}

bool isUnlimited()
{
	return qEnvironmentVariable("QET_MCP_ALLOW_ANY_PATH") == QLatin1String("1");
}

QStringList roots()
{
	if (isUnlimited()) return {};
	QStringList folders;
	if (qEnvironmentVariable("QET_MCP_WORKSPACE")
					.remove(QDir::listSeparator())
					.trimmed()
					.isEmpty())
		folders << resolve(QDir::currentPath());
	else
		folders = foldersFromEnvironment("QET_MCP_WORKSPACE");
	return folders;
}

} // namespace McpWorkspace
