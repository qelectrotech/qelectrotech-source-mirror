/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpworkspace.h"

#include <QDir>
#include <QFileInfo>

#include <deque>
#include <filesystem>

namespace fs = std::filesystem;

namespace {
	fs::path toPath(const QString &s)
	{
#ifdef Q_OS_WIN
		return fs::path(s.toStdWString());
#else
		return fs::path(QFile::encodeName(s).toStdString());
#endif
	}

	QString toString(const fs::path &p)
	{
#ifdef Q_OS_WIN
		return QDir::fromNativeSeparators(QString::fromStdWString(p.wstring()));
#else
		return QFile::decodeName(QByteArray::fromStdString(p.string()));
#endif
	}

	constexpr int kMaxLinks = 40;	// as Linux
}

namespace McpWorkspace {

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

	QString result = toString(done);
#ifdef Q_OS_WIN
	// Junctions, short names (PROGRA~1) and letter case: ask the system,
	// for as much of the path as exists
	QString tail;
	for (QFileInfo info(result); ; info.setFile(info.path())) {
		const QString real = info.canonicalFilePath();
		if (!real.isEmpty()) return QDir::cleanPath(real + tail);
		if (info.path() == info.filePath()) break;
		tail.prepend(QLatin1Char('/') + info.fileName());
	}
#endif
	return result;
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
		const QString folder = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
		if (path.startsWith(folder, cs)) return true;
	}
	return false;
}

QStringList foldersFromEnvironment(const char *name)
{
	QStringList folders;
	const QStringList parts = qEnvironmentVariable(name).split(QDir::listSeparator());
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
	if (qEnvironmentVariable("QET_MCP_WORKSPACE").remove(QDir::listSeparator()).trimmed().isEmpty())
		folders << resolve(QDir::currentPath());
	else
		folders = foldersFromEnvironment("QET_MCP_WORKSPACE");
	return folders;
}

}
