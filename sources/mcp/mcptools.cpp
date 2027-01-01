/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpcommon.h"
#include "mcpserver.h"
#include "mcpworkspace.h"

#include <scripting/scriptheader.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <filesystem>

using Json = QJsonObject;
using namespace McpCommon;

// The tools that read files, check projects and keep scripts

namespace
{
constexpr int kZippedKept = 4;
constexpr int kZippedTimeoutS = 900; // saving builds every folio
constexpr int kScriptMaxKb = 256;
constexpr int kIconMaxKb = 64;
constexpr int kScriptLogKept = 400000;
constexpr int kLogLinesKept = 60;

} // namespace

bool McpCommon::leadsOut(const QString &file, const QStringList &roots)
{
	return !McpWorkspace::isUnlimited() &&
		   !McpWorkspace::isWithin(McpWorkspace::resolve(file), roots);
}

bool McpCommon::sameFile(const QString &a, const QString &b)
{
	std::error_code unknown; // one that is not there is no other file
	return QFileInfo(a) == QFileInfo(b) ||
		   std::filesystem::equivalent(QFileInfo(a).filesystemFilePath(),
				   QFileInfo(b).filesystemFilePath(), unknown);
}

QString McpCommon::linkOutIn(const QString &folder, const QString &suffix)
{
	const QDir dir(folder);
	const QStringList roots = McpWorkspace::roots();
	const QStringList files = dir.entryList({QStringLiteral("*.") + suffix},
			QDir::AllEntries | QDir::Hidden | QDir::System);
	for (const QString &file : files)
		if (leadsOut(dir.filePath(file), roots)) return dir.filePath(file);
	return {};
}

namespace
{
QString textOf(const QString &path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		throw McpFailure{QStringLiteral("%1 cannot be read: %2")
						.arg(path, file.errorString())};
	return QString::fromUtf8(file.readAll());
}

/// Written whole or not at all: QElectroTech watches the folder
void write(const QString &path, const QString &text)
{
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 ||
			!file.commit())
		throw McpFailure{QStringLiteral("%1 cannot be written: %2")
						.arg(path, file.errorString())};
}

void copy(const QString &from, const QString &to)
{
	QFile file(from);
	if (!file.copy(to))
		throw McpFailure{QStringLiteral("%1 cannot be copied: %2")
						.arg(from, file.errorString())};
	// A project that may not be written to must not stop its copy from it
	QFile::setPermissions(to, QFile::permissions(to) | QFile::WriteOwner);
}

// ------------------------------------------------------------------- scripts

void requireConsent()
{
	if (!scriptingAllowed())
		throw McpFailure{QStringLiteral(
				"storing or removing a script or a recording needs the same "
				"consent as editing a project: QET_ENABLE_SCRIPTING=1 in the "
				"environment this server is started in. A stored script runs "
				"with the user's "
				"rights when they click it.")};
}

QString scriptId(const Json &arguments)
{
	static const QRegularExpression valid(
			QStringLiteral("\\A[a-z0-9][a-z0-9_-]{0,63}\\z"));
	const QString id = arguments["id"].toString();
	if (!valid.match(id).hasMatch())
		throw McpFailure{QStringLiteral(
				"'id' must be 1-64 characters of a-z, 0-9, '-' and '_', "
				"starting with a letter or digit: it is the file name")};
	return id;
}

Json header(const QString &source, const QString &id)
{
	const ScriptHeader h = ScriptHeader::parse(source, id);
	Json out{{"id", h.id}, {"name", h.name}, {"icon", h.icon},
			{"tooltip", h.tooltip}, {"shortcut", h.shortcut},
			{"context", h.context}, {"api", h.api},
			{"action_id", "diagrameditor.script." + h.id}};
	if (!h.isValid()) out["error"] = h.error;
	return out;
}

QFileInfoList storedScripts(const QString &folder)
{
	return QDir(folder).entryInfoList(
			{"*.js"}, QDir::Files | QDir::Hidden, QDir::Name);
}

/// The file of a stored script, which must be there
QString storedScript(const QString &folder, const QString &id)
{
	const QString path = QDir(folder).filePath(id + QStringLiteral(".js"));
	if (!QFileInfo(path).isFile())
		throw McpFailure{
				QStringLiteral("no stored script '%1' in %2").arg(id, folder)};
	return path;
}

Json listScripts()
{
	const QString folder = scriptsFolder(assistantInfo());
	QJsonArray scripts, refused;
	for (const QFileInfo &file : storedScripts(folder)) {
		Json entry;
		try {
			entry = header(textOf(file.filePath()), file.completeBaseName());
		} catch (const McpFailure &failure) {
			entry["error"] = failure.text;
		}
		if (entry.contains("error"))
			refused << Json{
					{"file", file.fileName()}, {"error", entry["error"]}};
		else
			scripts << entry;
	}
	return {{"folder", folder}, {"exists", QFileInfo(folder).isDir()},
			{"scripts", scripts}, {"refused", refused}};
}

Json readScript(const Json &arguments)
{
	const QString id = scriptId(arguments);
	const QString folder = scriptsFolder(assistantInfo());
	const QString path = storedScript(folder, id);
	const QString source = textOf(path);
	Json out{{"id", id}, {"path", path}, {"source", source},
			{"header", header(source, id)}};
	const QString icon = QDir(folder).filePath(id + QStringLiteral(".svg"));
	if (QFileInfo(icon).isFile()) out["icon_svg"] = textOf(icon);
	return out;
}

Json removeScript(const Json &arguments)
{
	requireConsent();
	const QString id = scriptId(arguments);
	const QString folder = scriptsFolder(assistantInfo());
	const QString path = storedScript(folder, id);
	const QString icon = ScriptHeader::parse(textOf(path), id).icon;
	QFile file(path);
	if (!file.remove())
		throw McpFailure{QStringLiteral("%1 cannot be removed: %2")
						.arg(path, file.errorString())};
	QJsonArray removed{path};
	// Its icon too, unless another script uses that. The name comes from the
	// script's text: nothing outside this folder.
	static const QRegularExpression elsewhere(QStringLiteral("[:/\\\\]"));
	bool used = icon.isEmpty() || icon.contains(elsewhere);
	for (const QFileInfo &other : storedScripts(folder)) {
		if (used) break;
		try {
			used = ScriptHeader::parse(textOf(other.filePath()), QString())
						   .icon == icon;
		} catch (const McpFailure &) {
			used = true; // it may be: the icon stays
		}
	}
	const QString icon_path = QDir(folder).filePath(icon);
	if (!used && QFileInfo(icon_path).isFile() && QFile::remove(icon_path))
		removed << icon_path;
	return {{"removed", removed}};
}

// ---------------------------------------------------------------- recordings

struct Recording {
		QString id;
		QDir folder;
		Json data;

		QString file(const QString &name) const
		{
			return folder.filePath(name);
		}
		bool has(const QString &name) const
		{
			return QFileInfo(file(name)).isFile();
		}
};

Recording recording(const Json &arguments)
{
	static const QRegularExpression valid(
			QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9_-]{0,63}\\z"));
	const QString id = arguments["id"].toString();
	if (!valid.match(id).hasMatch())
		throw McpFailure{QStringLiteral(
				"'id' must be a recording id as qet_recording_list gives it")};
	const QString all = recordingsFolder(assistantInfo());
	Recording found{id, QDir(QDir(all).filePath(id)), {}};
	if (!found.has("recording.json"))
		throw McpFailure{
				QStringLiteral("no recording '%1' in %2").arg(id, all)};
	found.data = QJsonDocument::fromJson(
			textOf(found.file("recording.json")).toUtf8())
						 .object();
	return found;
}

/// A value as JSON has it: null when it is missing
QJsonValue orNull(const QJsonValue &value)
{
	return value.isUndefined() ? QJsonValue() : value;
}

Json listRecordings()
{
	const QString folder = recordingsFolder(assistantInfo());
	QJsonArray found;
	for (const QString &id : QDir(folder).entryList(
				 QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden,
				 QDir::Name | QDir::Reversed)) {
		QFile file(QDir(folder).filePath(id + "/recording.json"));
		if (!file.open(QIODevice::ReadOnly)) continue;
		const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
		if (!document.isObject()) continue;
		found << Json{{"id", id}, {"name", orNull(document["name"])},
				{"steps", document["steps"].toArray().size()},
				{"started", orNull(document["started"])},
				{"complete", orNull(document["complete"])},
				{"project", orNull(document["project_title"])},
				{"start_folio", orNull(document["start"]["folio"])}};
	}
	return {{"folder", folder}, {"recordings", found}};
}

/// A comparison with only what differs; null for nothing
QJsonValue onlyChanges(const QJsonValue &value)
{
	if (value.isArray())
		return value.toArray().isEmpty() ? QJsonValue() : value;
	if (!value.isObject()) return value;
	static const QSet<QString> about{"before", "after", "keyed_by",
			"moved_count", "distinct_move_deltas"};
	Json out;
	const Json object = value.toObject();
	for (auto it = object.begin(); it != object.end(); ++it) {
		if (about.contains(it.key())) continue;
		const QJsonValue kept = onlyChanges(it.value());
		if (kept.isNull() || kept == QJsonValue(0) || kept == QJsonValue("") ||
				kept == QJsonValue(false))
			continue;
		out[it.key()] = kept;
	}
	return out.isEmpty() ? QJsonValue() : QJsonValue(out);
}

Json difference(const QDomDocument &before, const QDomDocument &after)
{
	return McpProject::diff(before.documentElement(), after.documentElement());
}

/// One folio as a project of its own
QDomDocument folioAlone(const QDomElement &folio, const QDomElement &collection)
{
	QDomDocument document;
	QDomElement root = document.createElement(QStringLiteral("project"));
	document.appendChild(root);
	if (!collection.isNull())
		root.appendChild(document.importNode(collection, true));
	root.appendChild(document.importNode(folio, true));
	return document;
}

Json readRecording(const Json &arguments)
{
	const Recording r = recording(arguments);
	const bool finished = r.has("after.qet");
	const QDomDocument before = McpProject::read(r.file("before.qet"));
	Json out{{"id", r.id}, {"name", orNull(r.data["name"])},
			{"project", orNull(r.data["project_title"])},
			{"start", orNull(r.data["start"])},
			{"complete", orNull(r.data["complete"])},
			{"files",
					Json{{"before", r.file("before.qet")},
							{"after", finished ? QJsonValue(r.file("after.qet"))
											   : QJsonValue()}}}};
	if (!r.data["note"].toString().isEmpty()) out["note"] = r.data["note"];
	if (finished)
		out["overall_change"] = onlyChanges(
				difference(before, McpProject::read(r.file("after.qet"))));

	const QDomElement root = before.documentElement();
	const QDomElement collection = root.firstChildElement("collection");
	QHash<int, QDomDocument> last; // each folio as the step before left it
	int n = 0;
	for (QDomElement d = root.firstChildElement("diagram"); !d.isNull();
			d = d.nextSiblingElement("diagram"))
		last[n++] = folioAlone(d, collection);
	QJsonArray steps;
	for (const QJsonValue &step : r.data["steps"].toArray()) {
		Json row;
		for (const char *key : {"n", "kind", "undo_text", "folio",
					 "folio_title", "selected_elements"})
			row[QLatin1String(key)] = orNull(step[QLatin1String(key)]);
		QJsonArray parts;
		for (const QJsonValue &part : step["parts"].toArray())
			if (!part.toString().isEmpty()) parts << part;
		row["parts"] = parts;
		// A name in the recording's own folder, nothing else
		const QString file = step["folio_file"].toString();
		const QString path = QFileInfo(r.file(file)).canonicalFilePath();
		if (step["folio"].isDouble() && !file.isEmpty() && r.has(file) &&
				path.startsWith(r.folder.canonicalPath() + '/')) {
			const int folio = step["folio"].toInt();
			const QDomDocument now = folioAlone(
					McpProject::read(path).documentElement(), collection);
			if (last.contains(folio))
				row["change"] = onlyChanges(difference(last[folio], now));
			last[folio] = now;
		}
		steps << row;
	}
	out["steps"] = steps;
	out["how_to_use"] =
			"Write a script that has the same effect in general (e.g. on "
			"qet.selectedElements(qet.currentFolio()) rather than these "
			"uuids), then qet_recording_check it against this recording until "
			"it matches, then qet_script_install it.";
	return out;
}

Json removeRecording(const Json &arguments)
{
	requireConsent();
	Recording r = recording(arguments);
	const QFileInfo folder(r.folder.path());
	// A link to a folder is not the folder, nor is a junction on Windows
	const bool removed = folder.isJunction()  ? QDir().rmdir(folder.filePath())
						 : folder.isSymLink() ? QFile::remove(folder.filePath())
											  : r.folder.removeRecursively();
	if (!removed)
		throw McpFailure{QStringLiteral("%1 cannot be removed completely")
						.arg(folder.filePath())};
	return {{"removed", r.folder.path()}};
}

void requireSource(const Json &arguments)
{
	if (arguments["source"].toString().trimmed().isEmpty())
		throw McpFailure{QStringLiteral("'source' must be the script's text")};
}
} // namespace

QJsonObject McpServer::otherTool(const QString &name, const Json &arguments)
{
	const QString path = arguments["path"].toString();
	if (name == QLatin1String("qet_element_info"))
		return McpProject::elementInfo(
				McpProject::read(path).documentElement(), path);
	if (name == QLatin1String("qet_element_search")) {
		// Some systems install a collection as links: those are followed
		const bool installed = McpWorkspace::isWithin(
				McpWorkspace::resolve(arguments["directory"].toString()),
				collectionRoots());
		Collections known = collections(QString());
		if (!m_options.collection.isEmpty())
			known["common"] = m_options.collection;
		if (installed) return m_symbols.search(arguments, known, nullptr);
		return m_symbols.search(arguments, known,
				[roots = McpWorkspace::roots()](
						const QString &file) { return leadsOut(file, roots); });
	}
	if (name == QLatin1String("qet_diff"))
		return difference(document(arguments["before"].toString()),
				document(arguments["after"].toString()));
	if (name == QLatin1String("qet_scan"))
		return McpProject::scan(
				arguments,
				[roots = McpWorkspace::roots()](
						const QString &file) { return leadsOut(file, roots); },
				[this](const QString &file) { return document(file); });
	if (name == QLatin1String("qet_edit")) return edit(arguments);
	if (name == QLatin1String("qet_project_new")) return newProject(arguments);
	if (name == QLatin1String("qet_element_build"))
		return buildElement(arguments);
	if (name == QLatin1String("qet_fluidsim_import"))
		return importFluidSim(arguments);
	if (name == QLatin1String("qet_layout_check"))
		return layoutCheck(arguments, arguments["verify_fixes"].toBool(true));
	if (name == QLatin1String("qet_check")) return check(arguments);
	if (name == QLatin1String("qet_continuity")) return continuity(arguments);
	if (name == QLatin1String("qet_script_api")) return scriptApi(arguments);
	if (name == QLatin1String("qet_script_list")) return listScripts();
	if (name == QLatin1String("qet_script_read")) return readScript(arguments);
	if (name == QLatin1String("qet_script_remove"))
		return removeScript(arguments);
	if (name == QLatin1String("qet_script_test")) return testScript(arguments);
	if (name == QLatin1String("qet_script_install"))
		return installScript(arguments);
	if (name == QLatin1String("qet_recording_list")) return listRecordings();
	if (name == QLatin1String("qet_recording_read"))
		return readRecording(arguments);
	if (name == QLatin1String("qet_recording_check"))
		return checkRecording(arguments);
	if (name == QLatin1String("qet_recording_remove"))
		return removeRecording(arguments);

	const QDomDocument project = document(path);
	const QDomElement root = project.documentElement();
	if (name == QLatin1String("qet_project_info"))
		return McpProject::info(root, path);
	if (name == QLatin1String("qet_elements"))
		return McpProject::elements(root, arguments);
	if (name == QLatin1String("qet_items"))
		return McpProject::items(root, arguments);
	if (name == QLatin1String("qet_conductors"))
		return McpProject::conductors(root, arguments);
	throw Failure{QStringLiteral("unknown tool: ") + name};
}

QDomDocument McpServer::document(const QString &path)
{
	// Zipped, or a database: read as the .qet QElectroTech saves from it
	if (!path.endsWith(QLatin1String(".qetz"), Qt::CaseInsensitive) &&
			!path.endsWith(QLatin1String(".qetdb"), Qt::CaseInsensitive))
		return McpProject::read(path);
	QFile file(path);
	QCryptographicHash hash(QCryptographicHash::Sha256);
	if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly) ||
			!hash.addData(&file))
		throw Failure{QStringLiteral("no such file: ") + path};
	const QByteArray contents = hash.result();
	for (const auto &[key, folder] : m_unzipped)
		if (key == contents)
			return McpProject::read(
					folder->filePath(QStringLiteral("project.qet")));

	auto folder = std::make_shared<QTemporaryDir>();
	const QString home = folder->filePath(QStringLiteral("home"));
	if (!folder->isValid() || !prepareHome(home, collections(QString())))
		throw Failure{QStringLiteral("no temporary folder: ") +
					  folder->errorString()};
	const QString out = folder->filePath(QStringLiteral("project.qet"));
	const Json result =
			runOnce(m_options.arguments + QStringList{"--resave", path, out},
					childEnvironment(home), kZippedTimeoutS);
	// A run that failed may have left part of a file
	if (!result["ok"].toBool() || !QFileInfo(out).size())
		throw Failure{QStringLiteral("QElectroTech could not read %1: %2")
						.arg(QFileInfo(path).fileName(),
								result.contains("timed_out")
										? result["hint"].toString()
										: result["stderr"]
												  .toString()
												  .trimmed()
												  .right(400))};
	const QDomDocument document = McpProject::read(out);
	while (m_unzipped.size() >= kZippedKept) m_unzipped.removeFirst();
	m_unzipped << qMakePair(contents, folder);
	return document;
}

/// Read-only questions to the project database, already written down
QJsonObject McpServer::check(const Json &arguments)
{
	QMap<QString, Json> known;
	QStringList chosen;
	for (const QJsonValue &c : m_description["checks"].toArray()) {
		known[c["name"].toString()] = c.toObject();
		chosen << c["name"].toString();
	}
	const QJsonArray asked = arguments["checks"].toArray();
	if (!asked.isEmpty()) chosen.clear();
	for (const QJsonValue &c : asked) {
		if (!known.contains(c.toString()))
			throw Failure{
					QStringLiteral("unknown check '%1'; expected one of %2")
							.arg(c.toString(), known.keys().join(", "))};
		if (!chosen.contains(c.toString())) chosen << c.toString();
	}
	const int sample = arguments["sample"].toInt(10);
	if (sample < 0) throw Failure{QStringLiteral("sample must be >= 0")};

	QJsonArray queries;
	for (const QString &name : std::as_const(chosen))
		queries << known[name]["sql"];
	QJsonValue answers;
	const Json result = runScript(arguments["project"].toString(),
			QStringLiteral("JSON.stringify(%1.map(function (sql) { "
						   "return {rows: qet.query(sql), "
						   "error: qet.queryError()}; }));\n")
					.arg(quoted(queries)),
			arguments, answers);

	QJsonArray passed, failures;
	QMap<QString, QMap<QString, Json>> found; // by severity, then by name
	static const QStringList severities{"error", "warning", "info"};
	for (int i = 0; i < chosen.size(); ++i) {
		const QString name = chosen[i];
		const QJsonValue answer = answers[i];
		const QJsonArray rows = answer["rows"].toArray();
		const QString error = answer.isObject()
									  ? answer["error"].toString()
									  : QStringLiteral("no result came back");
		if (!error.isEmpty()) {
			failures << Json{{"check", name}, {"error", error}};
		} else if (rows.isEmpty()) {
			passed << name;
		} else {
			QJsonArray shown;
			for (int r = 0; r < qMin(sample, int(rows.size())); ++r)
				shown << rows[r];
			const QString severity = known[name]["severity"].toString();
			found[severity][name] = {{"check", name}, {"severity", severity},
					{"count", rows.size()}, {"note", known[name]["note"]},
					{"rows", shown}};
		}
	}
	QJsonArray findings;
	for (const QString &severity : severities)
		for (const Json &finding : found[severity]) findings << finding;
	Json out{{"ok", failures.isEmpty() && found["error"].isEmpty()},
			{"summary", Json{{"errors", found["error"].size()},
								{"warnings", found["warning"].size()},
								{"info", found["info"].size()},
								{"passed", passed.size()},
								{"check_failures", failures.size()}}},
			{"findings", findings}, {"passed", passed},
			{"check_failures", failures}};
	if (result.contains("hint") || !answers.isArray()) {
		out["ok"] = false;
		out["hint"] = result.contains("hint")
							  ? result["hint"]
							  : QJsonValue("the checks could not be run: "
										   "\"stderr\" says why");
		out["exit_code"] = orNull(result["exit_code"]);
		if (!answers.isArray() && result.contains("stderr"))
			out["stderr"] = result["stderr"];
	}
	return out;
}

/// The wires as QElectroTech has them joined, where check() reads the tables
QJsonObject McpServer::continuity(const Json &arguments)
{
	// It counts from 0 and finds nothing wrong with a folio that is not there,
	// so the last number qet_elements gives must be refused
	const QString script = QStringLiteral(
			"var n = qet.folioCount(), folio = %1;\n"
			"JSON.stringify(folio === null ? qet.checkContinuity(-1)\n"
			"    : folio < 0 || folio >= n ? n : "
			"qet.checkContinuity(folio));\n")
								   .arg(quoted(orNull(arguments["folio"])));
	QJsonValue found;
	Json result = runScript(
			arguments["project"].toString(), script, arguments, found);
	if (found.isDouble())
		throw Failure{QStringLiteral(
				"folio %1 does not exist: the project has %2 folio(s), "
				"indexed 0 to %3 here. qet_continuity counts folios from 0; "
				"the folio qet_elements calls N is N - 1.")
						.arg(arguments["folio"].toInteger())
						.arg(found.toInt())
						.arg(found.toInt() - 1)};
	if (!found.isArray()) {
		result["ok"] = false;
		if (!result.contains("hint"))
			result["hint"] = "no findings came back at all: \"stderr\" says "
							 "why";
		return result;
	}
	QMap<QString, int> count;
	QJsonArray findings;
	for (const QJsonValue &value : found.toArray()) {
		Json finding = value.toObject();
		// As qet_elements and the application number it
		finding["folio_number"] = finding["folio"].toInt() + 1;
		++count[finding["severity"].toString()];
		findings << finding;
	}
	result["findings"] = findings;
	result["finding_count"] = findings.size();
	result["errors"] = count["error"];
	result["warnings"] = count["warning"];
	result["info"] = count["info"];
	return result;
}

/// The calls a script can make, asked of the QElectroTech that will run it
QJsonObject McpServer::scriptApi(const Json &arguments)
{
	QTemporaryDir folder;
	const QString project = folder.filePath(QStringLiteral("api.qet"));
	write(project,
			QStringLiteral("<project version=\"0.100.0\" title=\"api\">\n"
						   "</project>\n"));
	Json with = arguments;
	with["timeout"] = timeoutOf(arguments, 120);
	QJsonValue calls;
	Json result = runScript(project,
			QStringLiteral("JSON.stringify(qet.apiSignatures());"), with, calls,
			false);
	if (!calls.isArray()) {
		result["ok"] = false;
		return result;
	}
	return {{"ok", true}, {"header_format", m_description["script_header"]},
			{"calls", calls}, {"call_count", calls.toArray().size()}};
}

/**
	@brief McpServer::runOnCopy
	Run a script on a copy of a project, and save that.
	@param before : put on the script's own first line, so that the line
	numbers in its errors are its own
	@return its errors and log, and a hint if QElectroTech did not get to it;
	"saved" says whether the copy is what the script made of it
*/
QJsonObject McpServer::runOnCopy(
		const QString &copy, const QString &before, const Json &arguments)
{
	QJsonValue saved;
	const Json result = runScript(copy,
			before + arguments["source"].toString() +
					QStringLiteral("\nJSON.stringify(qet.save(%1));\n")
							.arg(quoted(copy)),
			arguments, saved, false, kScriptLogKept);
	QJsonArray errors;
	QStringList log;
	for (const QString &line :
			result["stderr"].toString().split(QLatin1Char('\n'))) {
		if (line.contains(QLatin1String("Script error:")))
			errors << line.trimmed();
		else if (!line.trimmed().isEmpty())
			log << line;
	}
	Json out{{"saved", saved == QJsonValue(true)}, {"errors", errors},
			{"log", QJsonArray::fromStringList(
							log.mid(qMax(0, log.size() - kLogLinesKept)))}};
	for (const char *key : {"hint", "timed_out"})
		if (result.contains(QLatin1String(key)))
			out[QLatin1String(key)] = result[QLatin1String(key)];
	return out;
}

/// What clicking a script's button would do, without touching the project
QJsonObject McpServer::testScript(const Json &arguments)
{
	const QString project = arguments["project"].toString();
	if (!QFileInfo(project).isFile())
		throw Failure{QStringLiteral("no such project: ") + project};
	requireSource(arguments);
	QTemporaryDir folder;
	const QString changed = folder.filePath(QFileInfo(project).fileName());
	copy(project, changed);
	Json out = runOnCopy(changed, QString(), arguments);
	const bool saved = out.take("saved").toBool();
	out["ok"] = saved && out["errors"].toArray().isEmpty();
	if (saved) out["diff"] = difference(document(project), document(changed));
	else if (out["errors"].toArray().isEmpty())
		out["errors"] = QJsonArray{"the script did not finish: it threw before "
								   "the copy could be saved, or never ran"};
	const Json head =
			header(arguments["source"].toString(), QStringLiteral("test"));
	out["header"] = head;
	if (head.contains("error"))
		out["header_warning"] =
				QStringLiteral("QElectroTech would show no button for this "
							   "script: ") +
				head["error"].toString();
	return out;
}

/// Store a script, so that QElectroTech shows it as a button
QJsonObject McpServer::installScript(const Json &arguments)
{
	requireConsent();
	const QString id = scriptId(arguments);
	requireSource(arguments);
	const QString source = arguments["source"].toString();
	if (source.toUtf8().size() > kScriptMaxKb * 1024)
		throw Failure{
				QStringLiteral("'source' is over %1 KB").arg(kScriptMaxKb)};
	const Json head = header(source, id);
	if (head.contains("error"))
		throw Failure{QStringLiteral("QElectroTech would refuse this header: "
									 "%1. %2")
						.arg(head["error"].toString(),
								m_description["script_header"].toString())};

	const QString folder = scriptsFolder(assistantInfo());
	const QString icon = head["icon"].toString();
	const QString own_icon = id + QStringLiteral(".svg");
	const QString svg = arguments["icon_svg"].toString();
	if (arguments.contains("icon_svg")) {
		if (svg.toUtf8().size() > kIconMaxKb * 1024)
			throw Failure{
					QStringLiteral("'icon_svg' must be SVG text under %1 KB")
							.arg(kIconMaxKb)};
		QDomDocument picture;
		const QDomDocument::ParseResult parsed = picture.setContent(
				svg, QDomDocument::ParseOption::UseNamespaceProcessing);
		if (!parsed)
			throw Failure{
					QStringLiteral("'icon_svg' is not well-formed XML: ") +
					parsed.errorMessage};
		if (picture.documentElement().localName() != QLatin1String("svg"))
			throw Failure{QStringLiteral(
					"'icon_svg' must have <svg> as its root element")};
		if (icon != own_icon)
			throw Failure{QStringLiteral(
					"with 'icon_svg', the header must say '// @icon %1'")
							.arg(own_icon)};
	} else if (!icon.isEmpty() && !icon.startsWith(QLatin1String("builtin:")) &&
			   !QFileInfo(QDir(folder).filePath(icon)).isFile()) {
		throw Failure{QStringLiteral(
				"the header names icon file '%1', which is not in %2: pass its "
				"SVG as 'icon_svg', use builtin:<name>, or leave @icon out for "
				"an initials tile")
						.arg(icon, folder)};
	}
	const QString target = QDir(folder).filePath(id + QStringLiteral(".js"));
	if (QFileInfo::exists(target) && !arguments["overwrite"].toBool())
		throw Failure{QStringLiteral(
				"a script with id '%1' is already stored: %2. Pass "
				"\"overwrite\": true to replace it.")
						.arg(id, target)};

	Json out{{"ok", true}, {"installed", target}, {"header", head},
			{"where", "Project > Scripts, the Scripts toolbar, command search "
					  "(Ctrl+Shift+M) and the shortcut bar's Customise list; "
					  "an open QElectroTech picks it up without a restart"}};
	if (arguments.contains("test_project")) {
		Json test_arguments = arguments;
		test_arguments["project"] = arguments["test_project"];
		const Json test = testScript(test_arguments);
		if (!test["ok"].toBool())
			return {{"ok", false}, {"installed", QJsonValue()},
					{"reason", "the test run failed, so nothing was stored"},
					{"test", test}};
		out["test"] = Json{{"ok", true}, {"diff", test["diff"]}};
	}
	if (!QDir().mkpath(folder))
		throw Failure{QStringLiteral("%1 cannot be made").arg(folder)};
	if (arguments.contains("icon_svg"))
		write(QDir(folder).filePath(own_icon), svg);
	write(target, source);
	return out;
}

/**
	Run a script on a copy of the project a recording started from, as the
	person had it (the folio on screen, the selection), and compare with what
	they made of it.
*/
QJsonObject McpServer::checkRecording(const Json &arguments)
{
	requireSource(arguments);
	const Recording r = recording(arguments);
	if (!r.has("after.qet"))
		throw Failure{QStringLiteral(
				"this recording has no after.qet (the project was closed while "
				"recording), so there is nothing to compare with")};
	const int folio = r.data["start"]["folio"].toInt(0);
	QJsonArray selected;
	for (const QJsonValue &e : r.data["start"]["selected_elements"].toArray())
		if (!e["uuid"].toString().isEmpty()) selected << e["uuid"];

	QTemporaryDir folder;
	const QString changed = folder.filePath(QStringLiteral("result.qet"));
	copy(r.file("before.qet"), changed);
	// The methods of "qet" cannot be replaced: something in front of it
	// answers currentFolio() and hands it everything else
	const QString before = QStringLiteral(
			"var __qet = qet; qet = new Proxy(__qet, {get: function (t, k) { "
			"if (k === 'currentFolio') return function () { return %1; }; "
			"var v = t[k]; return typeof v === 'function' ? v.bind(t) : v; "
			"}}); %2.forEach(function (u) { __qet.selectElement(u); }); ")
								   .arg(folio)
								   .arg(quoted(selected));
	const Json run = runOnCopy(changed, before, arguments);
	Json out{{"errors", run["errors"]},
			{"started_from", Json{{"folio", folio}, {"selected", selected}}}};
	if (run.contains("hint")) out["hint"] = run["hint"];
	const bool failed = !run["errors"].toArray().isEmpty();
	if (!run["saved"].toBool()) {
		out["matches"] = false;
		if (!failed)
			out["errors"] = QJsonArray{
					"the script did not finish, so nothing was compared"};
		return out;
	}
	const QDomDocument result = McpProject::read(changed);
	Json remaining = onlyChanges(
			difference(McpProject::read(r.file("after.qet")), result))
							 .toObject();
	// Where and when it was saved always differs
	remaining.remove("project");
	out["matches"] = remaining.isEmpty() && !failed;
	out["difference_from_recording"] =
			remaining.isEmpty() ? QJsonValue() : QJsonValue(remaining);
	out["script_change"] = onlyChanges(
			difference(McpProject::read(r.file("before.qet")), result));
	return out;
}
