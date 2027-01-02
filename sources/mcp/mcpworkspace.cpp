/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpworkspace.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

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
/// @p path, which is absolute, in the form without a limit on its length
std::wstring native(const QString &path)
{
	const QString plain = QDir::toNativeSeparators(path);
	return (plain.startsWith(QLatin1String("\\\\"))
					? QLatin1String("\\\\?\\UNC\\") + plain.mid(2)
					: QLatin1String("\\\\?\\") + plain)
			.toStdWString();
}

/// True if the system says that there is nothing at @p path. Any other
/// trouble is not that: what is there cannot be told.
bool isMissing(const QString &path)
{
	if (GetFileAttributesW(native(path).c_str()) != INVALID_FILE_ATTRIBUTES)
		return false;
	const DWORD error = GetLastError();
	return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

/// The folder @p path is in; empty for a drive and a shared network folder
QString folderOf(const QString &path)
{
	const QString parent = QFileInfo(path).path();
	const bool is_server = parent.startsWith(QLatin1String("//")) &&
						   parent.indexOf(QLatin1Char('/'), 2) < 0;
	return parent == path || is_server ? QString() : parent;
}

/// True if a part of @p path, which exists, is a link or a junction, or if
/// that cannot be told
bool hasLink(const QString &path)
{
	for (QString head = path; !head.isEmpty(); head = folderOf(head)) {
		const DWORD attributes = GetFileAttributesW(native(head).c_str());
		if (attributes == INVALID_FILE_ATTRIBUTES ||
				(attributes & FILE_ATTRIBUTE_REPARSE_POINT))
			return true;
	}
	return false;
}

/// Where @p path really is, links and junctions followed, in the long names
/// and the letter case of the disk; empty if it cannot be opened
QString finalPath(const QString &path)
{
	const HANDLE file = CreateFileW(native(path).c_str(), 0,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
			OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (file == INVALID_HANDLE_VALUE) return QString();
	std::wstring name(32768, L'\0');
	const DWORD length = GetFinalPathNameByHandleW(
			file, name.data(), DWORD(name.size()), FILE_NAME_NORMALIZED);
	CloseHandle(file);
	if (!length || length >= name.size())
		// Some RAM disks and network drives cannot tell. Without a link on
		// the way, the path is where it says.
		return hasLink(path) ? QString() : path;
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
	// Another user's home folder: not known here, and not a folder "~name"
	static const QRegularExpression other_home(
			QStringLiteral("^~[^/\\\\]+[/\\\\]"));
	if (other_home.match(path).hasMatch()) return QString();
#ifdef Q_OS_WIN
	// Windows drops dots and spaces at the end of a name: ".. " may be ".."
	const QString given = QDir::fromNativeSeparators(expandUser(path));
	const QStringList names = given.split(QLatin1Char('/'));
	for (const QString &name : names)
		if (name != QLatin1String(".") && name != QLatin1String("..") &&
				(name.endsWith(QLatin1Char('.')) ||
						name.endsWith(QLatin1Char(' '))))
			return QString();
	// It takes ".." off the text before it looks at any link
	const QString plain = QDir::cleanPath(QFileInfo(given).absoluteFilePath());
	// As much of the path as exists, as the system itself opens it
	QString tail;
	for (QString head = plain; !head.isEmpty(); head = folderOf(head)) {
		const QString real = finalPath(head);
		if (!real.isEmpty()) return QDir::cleanPath(real + tail);
		// There, but it cannot be opened: a link to what does not exist,
		// where writing would create it, or no permission to look
		if (!isMissing(head)) return QString();
		tail.prepend(QLatin1Char('/') + QFileInfo(head).fileName());
	}
	return QString();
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

QString onSameDrive(const QString &resolved, const QString &given)
{
#ifdef Q_OS_WIN
	const QString drive =
			QFileInfo(QDir::fromNativeSeparators(expandUser(given)))
					.absoluteFilePath()
					.left(3);
	if (drive.size() == 3 && drive.endsWith(QLatin1String(":/"))) {
		QString behind = finalPath(drive);
		if (!behind.isEmpty() && !behind.endsWith(QLatin1Char('/')))
			behind += QLatin1Char('/');
		if (!behind.isEmpty() &&
				resolved.startsWith(behind, Qt::CaseInsensitive))
			return drive + resolved.mid(behind.size());
	}
#else
	Q_UNUSED(given)
#endif
	return resolved;
}

bool isOtherShare(const QString &path, const QStringList &allowed)
{
#ifdef Q_OS_WIN
	const QString given = QDir::fromNativeSeparators(expandUser(path));
	if (!given.startsWith(QLatin1String("//"))) return false;
	// "//server/share": also "//?/UNC" and "//./pipe", which are refused
	const QString share = given.section(QLatin1Char('/'), 0, 3);
	// A share can have two names: resolved, a folder may be on another server
	// than the one it was set up with, which is as good
	QStringList folders = allowed;
	folders << QDir::currentPath();
	for (const char *name : {"QET_MCP_WORKSPACE", "QET_MCP_ELEMENTS"})
		for (const QString &typed :
				qEnvironmentVariable(name).split(QDir::listSeparator())) {
			const QString folder = QDir::fromNativeSeparators(typed);
			if (!folder.startsWith(QLatin1String("//?/")) &&
					!folder.startsWith(QLatin1String("//./")))
				folders << folder;
		}
	for (const QString &folder : std::as_const(folders))
		if (!folder.section(QLatin1Char('/'), 0, 3)
						.compare(share, Qt::CaseInsensitive))
			return false;
	return true;
#else
	Q_UNUSED(path)
	Q_UNUSED(allowed)
	return false;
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
		if (root.isEmpty()) continue; // a folder that cannot be resolved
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
					.isEmpty()) {
		// Some assistants start their servers in "/": that is no choice of
		// the user's, and not a folder of projects
		const QString start = resolve(QDir::currentPath());
		if (!start.isEmpty() && !QDir(start).isRoot()) folders << start;
	} else {
		folders = foldersFromEnvironment("QET_MCP_WORKSPACE");
	}
	return folders;
}

} // namespace McpWorkspace
