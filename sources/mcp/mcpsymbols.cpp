/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpsymbols.h"

#include "mcpproject.h"
#include "mcpworkspace.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <limits>
#include <tuple>

namespace
{
const QStringList kLinkTypes{"simple", "thumbnail", "master", "slave",
		"terminal", "next_report", "previous_report"};

/// Without case and accents: "resistance" finds "Résistance"
QString fold(const QString &text)
{
	QString out;
	for (const QChar c :
			text.toLower().normalized(QString::NormalizationForm_KD))
		if (!c.combiningClass()) out += c;
	return out;
}

/// The words of a text, with every way to write a normally open or closed
/// contact made "no" or "nc"
QStringList wordsOf(const QString &text)
{
	static const auto expression = [](const char *pattern) {
		return QRegularExpression(QLatin1String(pattern),
				QRegularExpression::UseUnicodePropertiesOption);
	};
	static const QRegularExpression closed =
			expression("\\bnormal(?:ly|ement)\\s+(?:closed|fermee?s?)\\b");
	static const QRegularExpression open =
			expression("\\bnormal(?:ly|ement)\\s+(?:open|ouverte?s?)\\b");
	static const QRegularExpression slash =
			expression("\\bn\\s*/\\s*([ocf])\\b");
	static const QRegularExpression word = expression("[^\\W_]+");
	QString folded = fold(text);
	folded.replace(closed, QStringLiteral(" nc "));
	folded.replace(open, QStringLiteral(" no "));
	folded.replace(slash, QStringLiteral(" n\\1 "));
	QStringList words;
	for (auto it = word.globalMatch(folded); it.hasNext();) {
		const QString found = it.next().captured();
		words << (found == QLatin1String("nf") ? QStringLiteral("nc") : found);
	}
	return words;
}

/// One or two letters must be a whole word: "no" is not in "normal"
bool matches(const QString &word, const QSet<QString> &words)
{
	if (words.contains(word)) return true;
	if (word.size() <= 2 && std::all_of(word.begin(), word.end(),
									[](QChar c) { return c.isLetter(); }))
		return false;
	return std::any_of(words.begin(), words.end(),
			[&word](const QString &w) { return w.contains(word); });
}
} // namespace

const McpSymbols::Folder &McpSymbols::folder(const QString &path,
		const std::function<bool(const QString &)> &skipped)
{
	QStringList files, state;
	QHash<QString, bool> passed_over; // folder -> it leads out
	// Without a limit, as in an installed collection, folders can be links too
	QDirIterator it(path, {"*.elmt"}, QDir::Files | QDir::Hidden,
			skipped ? QDirIterator::Subdirectories
					: QDirIterator::Subdirectories |
							  QDirIterator::FollowSymlinks);
	while (it.hasNext()) {
		const QString file = it.next();
		const QFileInfo info = it.fileInfo();
		if (skipped) {
			// On Windows a folder can be a link (junction) too
			const QString parent = info.path();
			if (!passed_over.contains(parent))
				passed_over[parent] = skipped(parent);
			if (passed_over[parent] || (info.isSymLink() && skipped(file)))
				continue;
		}
		files << file;
		state << QStringLiteral("%1 %2 %3")
						 .arg(info.lastModified().toMSecsSinceEpoch())
						 .arg(info.size())
						 .arg(file);
	}
	files.sort();
	state.sort();
	Folder &folder = m_folders[path];
	if (folder.read && folder.state == state) return folder;
	folder = {true, state, {}};
	for (const QString &file : std::as_const(files)) {
		QDomDocument document;
		try {
			document = McpProject::read(file);
		} catch (const McpFailure &) {
			continue; // a damaged file must not hide the others
		}
		const QDomElement root = document.documentElement();
		if (root.tagName() != QLatin1String("definition")) continue;
		Symbol s;
		s.path = QDir(path).relativeFilePath(file);
		QMap<QString, QString> names;
		QString text, first;
		for (const QDomElement &n :
				McpProject::all(root, QStringLiteral("name"))) {
			const QString name = McpProject::text(n).trimmed();
			if (names.isEmpty()) first = n.attribute("lang");
			names[n.attribute("lang")] = name;
		}
		for (const QString &name : std::as_const(names)) text += name + ' ';
		for (const QDomElement &k :
				McpProject::all(root, QStringLiteral("kindInformation")))
			if (k.attribute("name") == QLatin1String("type"))
				s.kind = McpProject::text(k).trimmed();
		for (const QString &language :
				{QStringLiteral("en"), QStringLiteral("fr"), first})
			if (s.name.isEmpty()) s.name = names.value(language);
		const auto [terminals, ambiguous] =
				McpProject::terminalsInIndexOrder(root);
		for (const QDomElement &t : terminals)
			s.terminals << t.attribute("name");
		s.ambiguous = ambiguous;
		s.link_type = root.attribute("link_type", "simple");
		s.languages = names.keys();
		s.width = McpProject::attribute(root, "width");
		s.height = McpProject::attribute(root, "height");
		const QStringList words = wordsOf(text + s.path + ' ' + s.kind);
		s.words = QSet<QString>(words.begin(), words.end());
		folder.symbols << s;
	}
	return folder;
}

QJsonObject McpSymbols::search(const QJsonObject &arguments,
		const QMap<QString, QString> &collections,
		const std::function<bool(const QString &)> &leads_out)
{
	const QString directory = arguments["directory"].toString();
	if (!QFileInfo(directory).isDir())
		throw McpFailure{QStringLiteral("no such directory: ") + directory};
	const QString link_type = arguments["link_type"].toString();
	if (arguments.contains("link_type") && !kLinkTypes.contains(link_type))
		throw McpFailure{
				QStringLiteral("unknown link_type '%1'; expected one of %2")
						.arg(link_type, kLinkTypes.join(", "))};
	const qint64 limit = arguments["limit"].toInteger(25);
	if (limit < 1) throw McpFailure{QStringLiteral("limit must be >= 1")};

	const QString query = arguments["query"].toString();
	const QStringList words = wordsOf(query);
	const QString whole = fold(query).simplified();
	const QString kind = fold(arguments["kind"].toString());
	const qint64 fewest = arguments["min_terminals"].toInteger(0);
	const qint64 most = arguments["max_terminals"].toInteger(
			std::numeric_limits<qint64>::max());

	// What a script calls a symbol found here: its collection and its place
	// in it. Any other folder is taken to be a common collection, as
	// "elements_dir" makes it one.
	const QString here = QFileInfo(directory).canonicalFilePath();
	QString prefix = QStringLiteral("common://");
	for (auto it = collections.cbegin(); it != collections.cend(); ++it) {
		const QString root = QFileInfo(it.value()).canonicalFilePath();
		if (!McpWorkspace::isWithin(here, {root})) continue;
		prefix = it.key() + QStringLiteral("://");
		if (here.size() > root.size())
			prefix += here.mid(root.size() + 1) + '/';
	}

	// Schematic symbols before drawings and makers' parts; then the whole
	// name, then its beginning, then the shorter name
	static const QRegularExpression secondary(
			QStringLiteral("(?:^|/)\\d+_(?:graphics|manufacturers_articles|"
						   "miscellaneous_unsorted)/"));
	using Rank = std::tuple<bool, bool, bool, qsizetype, QString>;
	QList<QPair<Rank, const Symbol *>> found;
	const Folder &all = folder(here, leads_out);
	for (const Symbol &s : all.symbols) {
		if ((!link_type.isEmpty() && s.link_type != link_type) ||
				!fold(s.kind).contains(kind) || s.terminals.size() < fewest ||
				s.terminals.size() > most ||
				!std::all_of(words.begin(), words.end(),
						[&s](const QString &w) { return matches(w, s.words); }))
			continue;
		const QString name = fold(s.name);
		const QString path = prefix + s.path;
		found << qMakePair(
				Rank(path.contains(secondary), whole.isEmpty() || name != whole,
						whole.isEmpty() ||
								!name.startsWith(whole.section(' ', 0, 0)),
						s.name.size(), path),
				&s);
	}
	std::sort(found.begin(), found.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	QJsonArray results;
	for (const auto &[rank, s] : std::as_const(found)) {
		if (results.size() >= limit) break;
		results << QJsonObject{{"path", prefix + s->path}, {"name", s->name},
				{"link_type", s->link_type}, {"kind", s->kind},
				{"terminals", s->terminals.size()},
				{"terminal_names", QJsonArray::fromStringList(s->terminals)},
				{"terminal_order_ambiguous", s->ambiguous}, {"width", s->width},
				{"height", s->height},
				{"languages", QJsonArray::fromStringList(s->languages)}};
	}
	return {{"query", query}, {"total_matches", found.size()},
			{"returned", results.size()}, {"indexed", all.symbols.size()},
			{"results", results}};
}
