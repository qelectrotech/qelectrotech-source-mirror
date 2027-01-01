/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpworkspace.h"

#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <qt_windows.h>

#include <string>
#else
#include <deque>
#include <filesystem>

namespace fs = std::filesystem;
#endif

namespace
{
#ifdef Q_OS_WIN
const wchar_t *native(const QString &path)
{
	return reinterpret_cast<const wchar_t *>(path.utf16());
}

/// Where @p path really is, links and junctions followed, in the long names
/// and the letter case of the disk; empty if it cannot be opened
QString finalPath(const QString &path)
{
	const HANDLE file = CreateFileW(native(path), 0,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
			OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (file == INVALID_HANDLE_VALUE) return QString();
	std::wstring name(32768, L'\0');
	const DWORD length = GetFinalPathNameByHandleW(
			file, name.data(), DWORD(name.size()), FILE_NAME_NORMALIZED);
	CloseHandle(file);
	if (!length || length >= name.size()) return QString();
	QString result = QString::fromWCharArray(name.data(), int(length));
	if (result.startsWith(QLatin1String("\\\\?\\UNC\\")))
		result = QLatin1String("\\\\") + result.mid(8);
	else if (result.startsWith(QLatin1String("\\\\?\\")))
		result = result.mid(4);
	return QDir::fromNativeSeparators(result);
}
#else
fs::path toPath(const QString &s)
{
	return fs::path(QFile::encodeName(s).toStdString());
}

QString toString(const fs::path &p)
{
	return QFile::decodeName(QByteArray::fromStdString(p.string()));
}

constexpr int kMaxLinks = 40; // as Linux
#endif
} // namespace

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
	// Programs are started and files opened with C strings: they would use
	// only what comes before it
	if (path.contains(QChar(0))) return QString();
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
	// As much of the path as exists, as the system itself opens it
	QString tail;
	for (QString head = plain;;) {
		const QString real = finalPath(head);
		if (!real.isEmpty()) return QDir::cleanPath(real + tail);
		// There, but it cannot be opened: a link to what does not exist,
		// where writing would create it, or no permission to look
		if (GetFileAttributesW(native(head)) != INVALID_FILE_ATTRIBUTES)
			return QString();
		const QString parent = QFileInfo(head).path();
		if (parent == head) return QString();
		tail.prepend(QLatin1Char('/') + QFileInfo(head).fileName());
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
