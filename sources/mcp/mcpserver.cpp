/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpserver.h"

#include "mcpcommon.h"
#include "mcpproject.h"

#include "mcpworker.h"
#include "mcpworkspace.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QMap>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

#include <cstdio>
#include <iostream>
#include <string>

using Json = QJsonObject;
using namespace McpCommon;

namespace McpCommon
{
bool scriptingAllowed()
{
	return qEnvironmentVariable("QET_ENABLE_SCRIPTING") == QLatin1String("1");
}

/// Where QElectroTech writes what it tells assistants. As
/// AssistantInfo::path(); the variables are for tests.
QString infoFile()
{
	const QString named = qEnvironmentVariable("QET_MCP_INFO_FILE").trimmed();
	if (!named.isEmpty()) return McpWorkspace::expandUser(named);
	const QString scripts =
			qEnvironmentVariable("QET_MCP_SCRIPTS_DIR").trimmed();
	if (!scripts.isEmpty())
		// cleaned: with a "/" at the end, path() would be the folder itself
		return QFileInfo(QDir::cleanPath(McpWorkspace::expandUser(scripts)))
					   .path() +
			   QStringLiteral("/qet-assistant.json");
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
		   QStringLiteral("/qet-assistant.json");
}

/// The file's contents; empty if QElectroTech has not written it yet
Json assistantInfo()
{
	QFile file(infoFile());
	return file.open(QIODevice::ReadOnly)
				   ? QJsonDocument::fromJson(file.readAll()).object()
				   : Json();
}

QString scriptsFolder(const Json &info)
{
	const QString named = qEnvironmentVariable("QET_MCP_SCRIPTS_DIR").trimmed();
	if (!named.isEmpty()) return McpWorkspace::expandUser(named);
	const QString folder = info["folders"].toObject()["scripts"].toString();
	return folder.isEmpty()
				   ? QFileInfo(infoFile()).path() + QStringLiteral("/scripts")
				   : folder;
}

int timeoutOf(const Json &arguments, int fallback)
{
	const QJsonValue v = arguments["timeout"];
	if (v.isUndefined()) return fallback;
	return int(qBound(1.0, v.toDouble(), double(kLongestTimeoutS)));
}
/// Another folder next to the scripts, when those are chosen for a test
QString recordingsFolder(const Json &info)
{
	const QString folder = info["folders"].toObject()["recordings"].toString();
	return folder.isEmpty() || !qEnvironmentVariable("QET_MCP_SCRIPTS_DIR")
										.isEmpty()
				   ? QFileInfo(QDir::cleanPath(scriptsFolder(info))).path() +
							 QStringLiteral("/recordings")
				   : folder;
}

QString quoted(const QJsonValue &value)
{
	QString text = QString::fromUtf8(
			QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
	// Line ends to a script, not to JSON
	text.replace(QChar(0x2028), QLatin1String("\\u2028"));
	text.replace(QChar(0x2029), QLatin1String("\\u2029"));
	return text.mid(1, text.size() - 2);
}
} // namespace McpCommon

namespace
{
// The protocol that needs no "initialize": each request names it
const QLatin1String kModernProtocol("2026-07-28");
const QLatin1String kMeta("io.modelcontextprotocol/");
constexpr int kModernTtlMs = 3600000; // the tools never change while it runs

constexpr int kStartTimeoutMs = 30000;

/// True if @p path, below some folder, has a step up in it, or a name like
/// ".. ": Windows drops dots and spaces at the end of some names.
bool climbs(const QString &path)
{
	static const QRegularExpression upward(
			QStringLiteral("(^|[/\\\\])(?!\\.?([/\\\\]|$))[ .]+([/\\\\]|$)"));
	return path.contains(upward);
}

struct PathArguments {
		QStringList read, write;
};

/// The arguments of each tool that name a file. Every tool is here: one
/// without an entry is refused (see checkPaths()).
const QMap<QString, PathArguments> &pathArguments()
{
	static const QMap<QString, PathArguments> map{{"qet_about", {}},
			{"qet_drawing_guide", {}},
			{"qet_export", {{"project"}, {"output"}}},
			{"qet_query", {{"project"}, {}}}, {"qet_check", {{"project"}, {}}},
			{"qet_continuity", {{"project"}, {}}},
			{"qet_project_info", {{"path"}, {}}},
			{"qet_elements", {{"path"}, {}}}, {"qet_items", {{"path"}, {}}},
			{"qet_conductors", {{"path"}, {}}},
			{"qet_diff", {{"before", "after"}, {}}},
			{"qet_scan", {{"directory"}, {}}},
			{"qet_element_info", {{"path"}, {}}},
			{"qet_element_search", {{"directory"}, {}}},
			{"qet_edit", {{"project"}, {"output"}}},
			{"qet_project_new", {{}, {"output"}}},
			{"qet_element_build", {{}, {"output"}}},
			{"qet_fluidsim_import", {{"circuit"}, {"output"}}},
			{"qet_layout_check", {{"project"}, {}}},
			{"qet_live_layout_check", {}}, {"qet_script_api", {}},
			{"qet_script_list", {}}, {"qet_script_read", {}},
			{"qet_recording_check", {}}, {"qet_script_remove", {}},
			{"qet_script_test", {{"project"}, {}}},
			{"qet_script_install", {{"test_project"}, {}}},
			{"qet_recording_list", {}}, {"qet_recording_read", {}},
			{"qet_recording_remove", {}}, {"qet_live_status", {}},
			{"qet_live_run_script", {}}, {"qet_live_run_stored", {}},
			{"qet_live_command", {}}, {"qet_live_show_folio", {}},
			{"qet_live_new_project", {{}, {"path"}}},
			{"qet_live_open_project", {{"path"}, {}}},
			{"qet_live_switch_project", {{"path"}, {}}},
			{"qet_live_save_project", {{}, {"path"}}},
			{"qet_live_close_project", {}},
			{"qet_live_print", {{}, {"output_file"}}}, {"qet_live_changes", {}},
			{"qet_live_undo_last", {}}, {"qet_live_screenshot", {}}};
	return map;
}

Json ok(const QJsonValue &id, const Json &result)
{
	return {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
}

Json error(const QJsonValue &id, int code, const QString &message)
{
	return {{"jsonrpc", "2.0"}, {"id", id},
			{"error", Json{{"code", code}, {"message", message}}}};
}

QByteArray compact(const Json &object)
{
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool has(const Json &object, const char *key)
{
	const QJsonValue v = object[QLatin1String(key)];
	return !v.isUndefined() && !v.isNull();
}

bool isWhole(const QJsonValue &v)
{
	return v.isDouble() && v.toDouble() == double(v.toInteger());
}

QString resource(const QString &name)
{
	QFile file(QStringLiteral(":/mcp/") + name);
	return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll())
										  : QString();
}

/// One symbol per device role, the user's own choice; null without any
QJsonValue standardSymbols(const Json &info)
{
	QString path = qEnvironmentVariable("QET_MCP_STANDARD_SYMBOLS").trimmed();
	if (path.isEmpty()) {
		path = info["folders"].toObject()["data"].toString();
		if (path.isEmpty()) path = QFileInfo(infoFile()).path();
		path += QStringLiteral("/standard-symbols.json");
	}
	path = McpWorkspace::expandUser(path);
	QFile file(path);
	if (!file.exists()) return QJsonValue();
	if (!file.open(QIODevice::ReadOnly))
		return Json{{"error", QStringLiteral("%1 could not be read: %2")
									  .arg(path, file.errorString())}};
	QJsonParseError parse;
	const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parse);
	if (parse.error)
		return Json{{"error", QStringLiteral("%1 could not be read: %2")
									  .arg(path, parse.errorString())}};
	if (!doc.object()["roles"].isArray())
		return Json{{"error", path + QStringLiteral(" has no \"roles\" list")}};
	QJsonArray roles;
	for (const QJsonValue &role : doc.object()["roles"].toArray()) {
		if (role["path"].toString().isEmpty()) continue;
		Json kept;
		for (const char *key :
				{"id", "label", "letter", "path", "terminals", "note"})
			if (has(role.toObject(), key))
				kept[QLatin1String(key)] = role[QLatin1String(key)];
		roles << kept;
	}
	QJsonValue updated = doc.object()["updated"];
	if (updated.isUndefined()) updated = QJsonValue();
	return Json{{"file", path}, {"updated", updated}, {"roles", roles}};
}
} // namespace

McpServer::McpServer(const Options &options) :
	m_options(options), m_description(QJsonDocument::fromJson(
								resource(QStringLiteral("tools.json")).toUtf8())
										.object())
{
	// The file describes every tool of the Python server; offer those this
	// one has
	QStringList missing;
	for (const QJsonValue &tool : m_description["tools"].toArray())
		if (pathArguments().contains(tool["name"].toString())) m_tools << tool;
		else
			missing << tool["name"].toString();
	m_instructions = m_description["instructions"].toString();
	if (!missing.isEmpty())
		m_instructions.prepend(
				QStringLiteral("This is the server inside QElectroTech. It "
							   "has only the tools it lists. What is said here "
							   "and in their descriptions about these others "
							   "does not apply: %1.\n")
						.arg(missing.join(QLatin1String(", "))));
}

McpServer::~McpServer()
{
	stopWorker();
}

int McpServer::exec()
{
	std::string line;
	while (std::getline(std::cin, line)) {
		const QByteArray answer = reply(QByteArray::fromStdString(line));
		if (answer.isEmpty()) continue;
		fwrite(answer.constData(), 1, size_t(answer.size()), stdout);
		fputc('\n', stdout);
		fflush(stdout);
	}
	return 0;
}

QByteArray McpServer::reply(const QByteArray &line)
{
	if (line.trimmed().isEmpty()) return {};
	QJsonParseError parse;
	const QJsonDocument doc = QJsonDocument::fromJson(line, &parse);
	if (parse.error)
		return compact(error(QJsonValue(), -32700,
				QStringLiteral("parse error: ") + parse.errorString()));
	if (!doc.isObject())
		return compact(error(QJsonValue(), -32600,
				QStringLiteral("a message must be one JSON object")));
	const Json message = doc.object();
	// A notification is never answered, so no tool is run for one either:
	// nobody would be told what it did
	if (!message.contains("id") && message["method"].isString()) return {};
	const QJsonValue answer = handleAnyVersion(message);
	return answer.isObject() ? compact(answer.toObject()) : QByteArray();
}

/**
	@brief McpServer::handleAnyVersion
	A request that names its protocol version in _meta is answered by the
	rules of that version (2026-07-28 on), any other by the older ones.
*/
QJsonValue McpServer::handleAnyVersion(const Json &message)
{
	const QJsonValue id = message["id"];
	const bool answerable = has(message, "id");
	if (has(message, "params") && !message["params"].isObject())
		return answerable ? QJsonValue(error(
									id, -32602, "params must be an object"))
						  : QJsonValue();

	const QString method = message["method"].toString();
	const Json meta = message["params"].toObject()["_meta"].toObject();
	const QJsonValue version = meta[kMeta + QLatin1String("protocolVersion")];
	const bool modern = method != QLatin1String("initialize") &&
						(method == QLatin1String("server/discover") ||
								!version.isUndefined());
	if (!modern || !answerable) return handle(message);

	if (!version.isString())
		return error(id, -32602,
				QStringLiteral("_meta has no %1protocolVersion").arg(kMeta));
	if (version.toString() != kModernProtocol) {
		Json reply = error(
				id, -32022, QStringLiteral("Unsupported protocol version"));
		Json detail = reply["error"].toObject();
		detail["data"] = Json{{"supported", QJsonArray{kModernProtocol}},
				{"requested", version}};
		reply["error"] = detail;
		return reply;
	}
	if (!meta[kMeta + QLatin1String("clientCapabilities")].isObject())
		return error(id, -32602,
				QStringLiteral("_meta has no %1clientCapabilities").arg(kMeta));

	Json reply;
	if (method == QLatin1String("server/discover")) {
		reply = ok(id, {{"supportedVersions", QJsonArray{kModernProtocol}},
							   {"capabilities", Json{{"tools", Json()}}},
							   {"instructions", m_instructions}});
	} else {
		const QJsonValue answer = handle(message);
		// None: a notification of the older protocols, sent with an id
		reply = answer.isObject()
						? answer.toObject()
						: error(id, -32601,
								  QStringLiteral("method not found: ") +
										  method);
	}
	if (reply.contains("result")) {
		Json result = reply["result"].toObject();
		result["resultType"] = "complete";
		result["_meta"] = Json{{kMeta + QLatin1String("serverInfo"),
				Json{{"name", "qelectrotech"},
						{"version", m_description["version"]}}}};
		if (method == QLatin1String("server/discover") ||
				method == QLatin1String("tools/list")) {
			result["ttlMs"] = kModernTtlMs;
			result["cacheScope"] = "public";
		}
		reply["result"] = result;
	}
	return reply;
}

QJsonValue McpServer::handle(const Json &message)
{
	const QString method = message["method"].toString();
	QJsonValue id = message["id"];
	if (id.isUndefined()) id = QJsonValue();
	const Json params = message["params"].toObject();

	if (method == QLatin1String("initialize")) {
		QString version = params["protocolVersion"].toString();
		// A version without initialize cannot be agreed on through it
		if (version.isEmpty() || version >= kModernProtocol)
			version = m_description["protocol"].toString();
		return ok(id,
				{{"protocolVersion", version},
						{"capabilities", Json{{"tools", Json()}}},
						{"serverInfo",
								Json{{"name", "qelectrotech"},
										{"version", m_description["version"]}}},
						{"instructions", m_instructions}});
	}
	if (method == QLatin1String("notifications/initialized") ||
			method == QLatin1String("initialized"))
		return QJsonValue();
	if (method == QLatin1String("ping")) return ok(id, {});
	if (method == QLatin1String("tools/list"))
		return ok(id, {{"tools", m_tools}});
	if (method == QLatin1String("tools/call")) {
		const QString name = params["name"].toString();
		if (!pathArguments().contains(name))
			return error(id, -32602, QStringLiteral("unknown tool: ") + name);
		if (has(params, "arguments") && !params["arguments"].isObject())
			return error(
					id, -32602, QStringLiteral("arguments must be an object"));
		return ok(id, callTool(name, params["arguments"].toObject()));
	}
	if (!has(message, "id")) return QJsonValue();
	return error(id, -32601, QStringLiteral("method not found: ") + method);
}

/// What tools/call returns: the tool's answer as text, or why it was refused
Json McpServer::callTool(const QString &name, Json arguments)
{
	try {
		for (const QJsonValue &tool : std::as_const(m_tools))
			if (tool["name"].toString() == name)
				checkTypes(tool.toObject(), arguments);
		checkPaths(name, arguments);
		Json answer = run(name, arguments);
		QJsonArray content;
		// A picture is sent as one, so that the assistant can look at it
		const QString picture = answer.take("png_base64").toString();
		if (name == QLatin1String("qet_live_screenshot") && !picture.isEmpty())
			content << Json{{"type", "image"}, {"data", picture},
					{"mimeType", "image/png"}};
		content << Json{
				{"type", "text"}, {"text", QString::fromUtf8(compact(answer))}};
		return {{"content", content}};
	} catch (const Failure &failure) {
		return {{"isError", true},
				{"content", QJsonArray{Json{{"type", "text"},
									{"text", failure.text}}}}};
	}
}

Json McpServer::run(const QString &name, const Json &arguments)
{
	if (name == QLatin1String("qet_about")) return about();
	if (name == QLatin1String("qet_drawing_guide"))
		return drawingGuide(arguments["section"]);
	if (name == QLatin1String("qet_export")) return exportProject(arguments);
	if (name == QLatin1String("qet_query")) return query(arguments);
	if (name == QLatin1String("qet_live_layout_check"))
		return liveLayoutCheck(arguments);
	if (name.startsWith(QLatin1String("qet_live_")))
		return liveTool(name, arguments);
	return otherTool(name, arguments);
}

/**
	@brief McpServer::checkTypes
	Refuse a call whose arguments do not fit the tool's own description, so
	that each tool can rely on them. A null is taken as not given.
*/
void McpServer::checkTypes(const Json &tool, Json &arguments) const
{
	const Json schema = tool["inputSchema"].toObject();
	const Json properties = schema["properties"].toObject();
	for (const QString &key : arguments.keys()) {
		const QJsonValue value = arguments[key];
		if (value.isNull()) {
			arguments.remove(key);
			continue;
		}
		const QString type = properties[key].toObject()["type"].toString();
		const bool fits = type == QLatin1String("string")    ? value.isString()
						  : type == QLatin1String("integer") ? isWhole(value)
						  : type == QLatin1String("number")  ? value.isDouble()
						  : type == QLatin1String("boolean") ? value.isBool()
						  : type == QLatin1String("array")   ? value.isArray()
						  : type == QLatin1String("object")  ? value.isObject()
															 : true;
		if (!fits)
			throw Failure{
					QStringLiteral("'%1' must be of type %2").arg(key, type)};
	}
	for (const QJsonValue &key : schema["required"].toArray())
		if (!arguments.contains(key.toString()))
			throw Failure{
					QStringLiteral("'%1' is required").arg(key.toString())};
}

/**
	@brief McpServer::checkPaths
	The limits on what a call may touch. The assistant chooses the files, so
	they are held to the workspace; which QElectroTech runs is not its
	choice, and nothing is overwritten unless it says so.

	The paths in @p arguments are replaced by what they were judged as: the
	tools and QElectroTech must use those, since another reading of the text
	given ("..", links, spaces) could lead to another file.
*/
void McpServer::checkPaths(const QString &name, Json &arguments) const
{
	const QStringList roots = McpWorkspace::roots();
	const bool unlimited = McpWorkspace::isUnlimited();
	const bool live = name.startsWith(QLatin1String("qet_live_"));

	// Where a path leads. Following it to another computer would already tell
	// that computer who the user is, so such a path stays as it was given.
	auto follow = [unlimited](const QString &path, const QStringList &allowed) {
		return !unlimited && McpWorkspace::isOtherShare(path, allowed)
					   ? path
					   : McpWorkspace::resolve(path);
	};

	const QString binary = arguments["binary"].toString();
	const QString program = McpWorkspace::resolve(m_options.program);
	if (!binary.isEmpty() && follow(binary, {program}) != program)
		throw Failure{QStringLiteral(
				"'binary' is not an allowed QElectroTech: this server is "
				"part of %1 and runs no other. Leave it out.")
						.arg(m_options.program)};

	const QStringList collections = collectionRoots();
	const QString elements = arguments["elements_dir"].toString();
	if (!elements.isEmpty()) {
		const QStringList allowed = roots + collections;
		const QString folder = follow(elements, allowed);
		if (folder.isEmpty())
			throw Failure{
					QStringLiteral("'elements_dir' cannot be followed: ") +
					elements};
		if (!unlimited && !McpWorkspace::isWithin(folder, allowed))
			throw Failure{QStringLiteral(
					"'elements_dir' is outside the workspace: %1. Leave it "
					"out to use the installed collection, or list the "
					"directory in QET_MCP_ELEMENTS.")
							.arg(folder)};
		arguments["elements_dir"] = McpWorkspace::onSameDrive(folder, elements);
	}

	auto check = [&](const QString &argument, const QString &given,
						 const QStringList &more = {}) {
		if (given.isEmpty())
			throw Failure{QStringLiteral("'%1' must be a non-empty path")
							.arg(argument)};
		const QString path = follow(given, roots + more);
		// The open window trims what it is sent
		if (path.isEmpty() || (live && path != path.trimmed()))
			throw Failure{QStringLiteral("'%1' cannot be followed: %2")
							.arg(argument, given)};
		if (!unlimited && !McpWorkspace::isWithin(path, roots + more))
			throw Failure{QStringLiteral(
					"'%1' is outside the workspace: %2. Allowed: %3. Set "
					"QET_MCP_WORKSPACE to widen it, or "
					"QET_MCP_ALLOW_ANY_PATH=1 "
					"to disable this check (which grants this client local "
					"filesystem access).")
							.arg(argument, path,
									roots.isEmpty()
											? QStringLiteral("nothing yet")
											: roots.join(
													  QDir::listSeparator()))};
		if (live && !QDir::isAbsolutePath(McpWorkspace::expandUser(given)))
			throw Failure{QStringLiteral(
					"'%1' must be absolute, e.g. /home/me/projects/pump.qet")
							.arg(argument)};
		return McpWorkspace::onSameDrive(path, given);
	};

	// A symbol is named by its collection, or by a file: both can lead out
	auto checkSymbol = [&](const QString &argument,
							   const QString &symbol) -> QString {
		static const QRegularExpression drawn(
				QStringLiteral("^(project\\d+\\+)?embed://"));
		static const QRegularExpression in_collection(
				QStringLiteral("^(common|company|custom|macros)://"));
		if (unlimited || symbol.contains(drawn)) return symbol;
		const QRegularExpressionMatch match = in_collection.match(symbol);
		if (!match.hasMatch()) {
			return check(argument, symbol, collections);
		}
		// QElectroTech takes the name out wherever it is
		const QString rest = QString(symbol).remove(match.captured());
		const QString folder = arguments["elements_dir"].toString();
		if (climbs(rest) ||
				(match.captured(1) == QLatin1String("common") &&
						!folder.isEmpty() &&
						!McpWorkspace::isWithin(
								McpWorkspace::resolve(folder), collections) &&
						leadsOut(folder + '/' + rest, roots)))
			throw Failure{QStringLiteral("'%1' leads out of its collection: %2")
							.arg(argument, symbol)};
		return symbol;
	};

	const PathArguments paths = pathArguments().value(name);
	if (name == QLatin1String("qet_edit")) {
		// An operation can name a file of its own: a picture, a PDF
		QJsonArray operations = arguments["operations"].toArray();
		for (int i = 0; i < operations.size(); ++i) {
			if (!operations[i].isObject()) continue; // refused by the edit
			Json operation = operations[i].toObject();
			for (const char *key : {"path", "file"}) {
				const QJsonValue named = operation.value(QLatin1String(key));
				if (named.isUndefined()) continue;
				const QString given = named.toString();
				const QString argument = QStringLiteral("operations[%1].%2")
												 .arg(i)
												 .arg(QLatin1String(key));
				if (key[0] == 'p' && !named.isString())
					throw Failure{
							QStringLiteral("'%1' must be text").arg(argument)};
				// What an earlier operation gave is not known yet
				if (!unlimited && given.startsWith(QLatin1Char('$')))
					throw Failure{QStringLiteral(
							"'%1' must be a path, not a reference: %2")
									.arg(argument, given)};
				operation[QLatin1String(key)] =
						key[0] == 'p' ? checkSymbol(argument, given)
									  : check(argument, given);
			}
			operations[i] = operation;
		}
		if (arguments.contains("operations"))
			arguments["operations"] = operations;
	}
	const bool symbol_info = name == QLatin1String("qet_element_info");
	bool followed = false; // a symbol of an installed collection
	if (symbol_info && arguments.contains("path"))
		arguments["path"] = collectionFile(arguments["path"].toString(),
				arguments["elements_dir"].toString(), followed);
	for (const QString &argument : paths.read)
		if (arguments.contains(argument) && !followed)
			arguments[argument] = check(argument,
					arguments[argument].toString(),
					// it reads symbols, not projects
					symbol_info || name == QLatin1String("qet_element_search")
							? collections
							: QStringList());
	for (const QString &argument : paths.write) {
		if (!arguments.contains(argument)) continue;
		const QString path = check(argument, arguments[argument].toString());
		arguments[argument] = path;
		if (!QFileInfo::exists(path)) continue;
		if (live)
			throw Failure{QStringLiteral(
					"'%1' already exists: %2. This tool only creates new "
					"files; choose another name.")
							.arg(argument, path)};
		if (!arguments["overwrite"].toBool())
			throw Failure{QStringLiteral(
					"'%1' already exists: %2. Pass \"overwrite\": true to "
					"replace it, or choose another name.")
							.arg(argument, path)};
	}
}

// -------------------------------------------------------------- about, guide

Json McpServer::about() const
{
	const Json info = assistantInfo();
	const QString house_style = info["house_style"].toString();
	Json out{
			{"server",
					Json{{"version", m_description["version"]},
							{"qelectrotech_binary", m_options.program},
							{"workspace",
									McpWorkspace::isUnlimited()
											? QJsonValue("any path "
														 "(QET_MCP_ALLOW_ANY_"
														 "PATH=1)")
											: QJsonValue(
													  QJsonArray::fromStringList(
															  McpWorkspace::
																	  roots()))},
							{"scripting_allowed_here", scriptingAllowed()}}},
			{"info_file", infoFile()}, {"scripts_folder", scriptsFolder(info)},
			{"found", !info.isEmpty()},
			{"drawing_standard",
					house_style.trimmed().isEmpty()
							? QStringLiteral(
									  "No house style is known: read "
									  "qet_drawing_guide before the first "
									  "add_element and follow it, except where "
									  "the project's existing "
									  "sheets do otherwise: keep their "
									  "conventions.")
							: QStringLiteral("Follow house_style. For what it "
											 "leaves open, keep to the "
											 "project's existing sheets, then "
											 "to qet_drawing_guide, the "
											 "default standard.")}};
	if (info.isEmpty()) {
		out["note"] =
				"QElectroTech writes this file when an editor window opens; "
				"start it once (a version with script buttons) to fill it in. "
				"Until then folders are this server's own guess.";
		return out;
	}

	auto value = [&info](const char *key) {
		const QJsonValue v = info[QLatin1String(key)];
		return v.isUndefined() ? QJsonValue() : v;
	};
	out["qelectrotech"] = Json{
			{"qelectrotech_version", value("qelectrotech_version")},
			{"program", value("program")}, {"running", value("running")},
			{"written", value("written")}};
	for (const char *key : {"folders", "features", "stored_scripts",
				 "refused_scripts", "script_api", "house_style"})
		out[QLatin1String(key)] = value(key);
	// Never the token: it is for the live tools, not the conversation
	const Json live = info["live"].toObject();
	out["live"] = Json{{"open", !live.isEmpty()},
			{"pid", has(live, "pid") ? live["pid"] : QJsonValue()}};
	out["standard_symbols"] = standardSymbols(info);
	return out;
}

/// The default drawing standard, whole or one of its "## " sections
Json McpServer::drawingGuide(const QJsonValue &section) const
{
	QString text = resource(QStringLiteral("drawing-guide.md"));
	text = text.mid(text.indexOf(QLatin1String("# "))).trimmed() +
		   QLatin1Char('\n');
	static const QRegularExpression heading(
			QStringLiteral("^(?=## )"), QRegularExpression::MultilineOption);
	const QStringList parts = text.split(heading).mid(1);
	QJsonArray names;
	Json found;
	const QString wanted = section.toString().trimmed();
	for (const QString &part : parts) {
		const QString name =
				part.section(QLatin1Char('\n'), 0, 0).mid(3).trimmed();
		names << name;
		if (found.isEmpty() && !name.compare(wanted, Qt::CaseInsensitive))
			found = {{"ok", true}, {"section", name},
					{"guide", QString(part.trimmed() + QLatin1Char('\n'))}};
	}
	if (section.isUndefined())
		return {{"ok", true}, {"guide", text}, {"sections", names}};
	if (found.isEmpty())
		found = {{"ok", false},
				{"hint", QStringLiteral("no section '%1'; use one of "
										"\"sections\", or leave "
										"section out for the whole guide")
								 .arg(section.toString())}};
	found["sections"] = names;
	return found;
}

// ------------------------------------------------------ starting QElectroTech

QProcessEnvironment McpServer::childEnvironment(const QString &home) const
{
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	// Settings of its own: what the user set for the screen must not change
	// an export, and nothing may be saved into the user's settings
	env.insert("HOME", home);
	env.insert("XDG_CONFIG_HOME", home + "/.config");
	env.insert("XDG_DATA_HOME", home + "/.local/share");
	env.insert("QET_SETTINGS_DIR", home + "/.config");
#ifndef Q_OS_WIN
	// No display needed, and no icon in the Dock of a Mac. The Windows
	// packages do not have this plugin, and need none: no window is opened.
	env.insert("QT_QPA_PLATFORM", "offscreen");
#endif
	return env;
}

/// The collections a call may read outside the workspace
QStringList McpServer::collectionRoots() const
{
	QStringList roots =
			McpWorkspace::foldersFromEnvironment("QET_MCP_ELEMENTS");
	const QString installed = McpWorkspace::resolve(m_options.collection);
	if (!m_options.collection.isEmpty() && !installed.isEmpty())
		roots << installed;
	return roots;
}

/**
	@brief The file of a symbol named as qet_element_search names it
	("common://..."); any other path as it is.
	@param elements_dir what common:// stands for, if not the installed one
	@param installed set if the file is in an installed collection: its links
	are followed, as the search does
*/
QString McpServer::collectionFile(
		const QString &name, const QString &elements_dir, bool &installed) const
{
	static const QRegularExpression scheme(
			QStringLiteral("^(common|company|custom)://"));
	const QRegularExpressionMatch match = scheme.match(name);
	if (!match.hasMatch()) return name;
	const QString folder = collections(
			elements_dir.isEmpty() ? m_options.collection : elements_dir)
								   .value(match.captured(1));
	if (folder.isEmpty())
		throw Failure{
				QStringLiteral("this server knows no %1:// collection: %2")
						.arg(match.captured(1), name) +
				(match.captured(1) == QLatin1String("common")
								? QStringLiteral(". Give the directory you "
												 "searched as "
												 "\"elements_dir\".")
								: QString())};
	const QString rest = name.mid(match.capturedLength());
	installed = !climbs(rest) &&
				McpWorkspace::isWithin(
						McpWorkspace::resolve(folder), collectionRoots());
	return folder + '/' + rest;
}

/// The settings a started QElectroTech is given: where the collections are
McpServer::Collections McpServer::collections(const QString &elements_dir)
{
	Collections found;
	if (!elements_dir.isEmpty()) found["common"] = elements_dir;
	// The home folder above hides the user's own collection (#1450)
	const Json folders = assistantInfo()["folders"].toObject();
	for (const char *scheme : {"custom", "company"}) {
		const QString name = QLatin1String(scheme);
		QString path =
				qEnvironmentVariable(("QET_" + name.toUpper() + "_ELEMENTS_DIR")
											 .toLatin1()
											 .constData())
						.trimmed();
		if (path.isEmpty()) path = folders["elements_" + name].toString();
		if (QFileInfo(path).isDir()) found[name] = path;
	}
	return found;
}

bool McpServer::prepareHome(const QString &home, const Collections &folders)
{
	const QString folder = home + QStringLiteral("/.config/QElectroTech");
	if (home.isEmpty() || !QDir().mkpath(folder) ||
			!QDir().mkpath(home + QStringLiteral("/.local/share")))
		return false;
	QSettings settings(
			folder + QStringLiteral("/QElectroTech.ini"), QSettings::IniFormat);
	settings.beginGroup(QStringLiteral("elements-collections"));
	for (auto it = folders.cbegin(); it != folders.cend(); ++it)
		settings.setValue(it.key() + "-collection-path", it.value());
	settings.sync();
	return settings.status() == QSettings::NoError;
}

namespace
{
Json timedOut(int timeout_s)
{
	return {{"ok", false}, {"timed_out", true}, {"timeout_s", timeout_s},
			{"hint", "QElectroTech was stopped because it took too long: raise "
					 "\"timeout\" "
					 "for a large project, or ask for less"}};
}

} // namespace

/// Start a QElectroTech for one job and wait for it
Json McpServer::runOnce(const QStringList &arguments,
		const QProcessEnvironment &environment, int timeout_s) const
{
	QProcess process;
	process.setProcessEnvironment(environment);
	process.setStandardInputFile(QProcess::nullDevice());
	process.start(m_options.program, arguments);
	if (!process.waitForStarted(kStartTimeoutMs))
		throw Failure{QStringLiteral("QElectroTech did not start: ") +
					  process.errorString()};
	if (!process.waitForFinished(timeout_s * 1000) &&
			process.state() != QProcess::NotRunning) {
		process.kill();
		process.waitForFinished();
		return timedOut(timeout_s);
	}
	const bool crashed = process.exitStatus() == QProcess::CrashExit;
	Json result{{"ok", !crashed && process.exitCode() == 0},
			{"exit_code", process.exitCode()},
			{"stdout", QString::fromUtf8(process.readAllStandardOutput())
							   .right(kMessagesKept)},
			{"stderr", QString::fromUtf8(process.readAllStandardError())
							   .right(kMessagesKept)}};
	if (crashed) result["hint"] = "QElectroTech stopped unexpectedly";
	return result;
}

Json McpServer::exportProject(const Json &arguments)
{
	static const QMap<QString, QString> flags{{"pdf", "--export-pdf"},
			{"png", "--export-png"}, {"svg", "--export-svg"},
			{"dxf", "--export-dxf"}, {"bom", "--export-bom"},
			{"cables", "--export-cables"}, {"wires", "--export-wires"},
			{"wiring", "--export-wiring"}, {"nets", "--export-nets"},
			{"links", "--export-links"}, {"info", "--info"}};
	const QString format = arguments["format"].toString();
	if (!flags.contains(format))
		throw Failure{QStringLiteral("unknown format '%1'; expected one of %2")
						.arg(format, flags.keys().join(QLatin1String(", ")))};
	const bool no_slaves = arguments["no_slaves"].toBool();
	const bool no_junctions = arguments["no_junctions"].toBool();
	if ((no_slaves || no_junctions) && format != QLatin1String("bom"))
		throw Failure{QStringLiteral(
				"no_slaves and no_junctions only apply to format \"bom\"")};
	const QString project = arguments["project"].toString();
	if (!QFileInfo(project).isFile())
		throw Failure{QStringLiteral("no such project: ") + project};
	const QString output = arguments["output"].toString();
	// "overwrite" is for an export made before, not for the drawing itself
	if (sameFile(output, project))
		throw Failure{QStringLiteral(
				"output must differ from project: the export would replace "
				"the project")};
	// These write a file per folio into a folder, and would follow a link
	if (QFileInfo(output).isDir()) {
		const QString link = linkOutIn(output, format);
		if (!link.isEmpty())
			throw Failure{QStringLiteral(
					"%1 is a link that leads out of the workspace")
							.arg(link)};
	}

	QTemporaryDir home;
	if (!prepareHome(home.path(), collections(QString())))
		throw Failure{
				QStringLiteral("no temporary folder: ") + home.errorString()};
	QProcessEnvironment env = childEnvironment(home.path());
	// The same bytes for the same project: a fixed date instead of now
	const bool has_epoch = arguments.contains("source_date_epoch");
	if (has_epoch || arguments["reproducible"].toBool()) {
		bool number = true;
		const qint64 epoch =
				has_epoch ? arguments["source_date_epoch"].toInteger(-1)
						  : qEnvironmentVariable("SOURCE_DATE_EPOCH", "0")
									.toLongLong(&number);
		if (!number || epoch < 0)
			throw Failure{QStringLiteral(
					"source_date_epoch must be a whole number of "
					"seconds since 1970")};
		env.insert("SOURCE_DATE_EPOCH", QString::number(epoch));
	}

	QStringList args = m_options.arguments;
	args << flags[format] << project << output;
	if (no_slaves) args << QStringLiteral("--no-slaves");
	if (no_junctions) args << QStringLiteral("--no-junctions");

	Json result = runOnce(args, env, timeoutOf(arguments));

	const QFileInfo out(output);
	result["output"] = output;
	result["output_exists"] = out.exists();
	if (out.isFile()) {
		result["output_bytes"] = out.size();
		if (env.contains("SOURCE_DATE_EPOCH") &&
				format == QLatin1String("pdf") &&
				(has_epoch || arguments["reproducible"].toBool()))
			result["reproducible"] = result["ok"];
	}
	return result;
}

void McpServer::stopWorker()
{
	if (m_worker) {
		m_worker->closeWriteChannel();
		if (!m_worker->waitForFinished(5000)) {
			m_worker->kill();
			m_worker->waitForFinished();
		}
	}
	m_worker.reset();
	m_worker_home.reset();
}

/**
	@brief McpServer::askWorker
	Put a question to the process that holds the projects, starting it if it
	is not running. If it stops or takes longer than @p timeout_s, the
	answer says so and the next question starts a new one.
*/
Json McpServer::askWorker(const Json &question, const QString &elements_dir,
		int timeout_s, bool may_retry)
{
	// It reads where the collections are once, when it starts
	const Collections folders = collections(elements_dir);
	if (m_worker && (m_worker->state() != QProcess::Running ||
							m_worker_collections != folders))
		stopWorker();
	if (!m_worker) {
		m_worker_home = std::make_unique<QTemporaryDir>();
		if (!prepareHome(m_worker_home->path(), folders))
			throw Failure{QStringLiteral("no temporary folder: ") +
						  m_worker_home->errorString()};
		m_worker_collections = folders;
		m_worker = std::make_unique<QProcess>();
		QProcessEnvironment env = childEnvironment(m_worker_home->path());
		// QElectroTech stops a script after 30 seconds; here the timeout of
		// the call decides
		env.insert("QET_SCRIPT_TIMEOUT_MS",
				QString::number(qint64(kLongestTimeoutS) * 1000));
		m_worker->setProcessEnvironment(env);
		QStringList args;
		for (const QString &option : std::as_const(m_options.arguments))
			// it would come before the collection this call names
			if (elements_dir.isEmpty() ||
					!option.startsWith(QLatin1String("--common-elements-dir=")))
				args << option;
		m_worker->start(
				m_options.program, args << QStringLiteral("--mcp-worker"));
		if (!m_worker->waitForStarted(kStartTimeoutMs)) {
			const QString reason = m_worker->errorString();
			stopWorker();
			throw Failure{
					QStringLiteral("QElectroTech did not start: ") + reason};
		}
	}

	QElapsedTimer timer;
	timer.start();
	m_worker->write(compact(question) + '\n');
	bool received = false;
	QByteArray errors;
	// Also for the log of the client
	auto passMessagesOn = [this, &errors] {
		const QByteArray more = m_worker->readAllStandardError();
		fwrite(more.constData(), 1, size_t(more.size()), stderr);
		errors = (errors + more).right(kMessagesKept);
	};
	for (;;) {
		passMessagesOn();
		while (m_worker->canReadLine()) {
			const QByteArray line = m_worker->readLine();
			if (!line.startsWith(McpWorker::marker)) continue;
			const QByteArray text =
					line.mid(int(sizeof McpWorker::marker) - 1).trimmed();
			if (!text.isEmpty()) {
				// What it said before the answer may have arrived after it
				m_worker->waitForReadyRead(0);
				passMessagesOn();
				return QJsonDocument::fromJson(text).object();
			}
			received = true;
		}
		if (m_worker->state() != QProcess::Running) {
			passMessagesOn();
			const int code = m_worker->exitCode();
			stopWorker();
			// It had ended before this question: ask a new one, once
			if (!received && may_retry)
				return askWorker(question, elements_dir, timeout_s, false);
			const char *hint =
					received ? "QElectroTech stopped unexpectedly while "
							   "working on this project; other calls still work"
							 : "QElectroTech stopped before it read the "
							   "question: the project is not the reason";
			return {{"ok", false}, {"exit_code", code}, {"stdout", ""},
					{"stderr", QString::fromUtf8(errors)}, {"hint", hint}};
		}
		if (timer.elapsed() > qint64(timeout_s) * 1000) {
			m_worker->kill();
			stopWorker();
			return timedOut(timeout_s);
		}
		m_worker->waitForReadyRead(200);
	}
}

/**
	@brief McpServer::runScript
	Run a script on a project, and say how that went, in the words of one
	started QElectroTech. What the script ends with is JSON and comes back in
	@p value, undefined if it did not get that far.
	@param keep : the project may stay open for the next call
	@param messages_kept : how much of the end of the log "stderr" gives
*/
Json McpServer::runScript(const QString &project, const QString &script,
		const Json &arguments, QJsonValue &value, bool keep, int messages_kept)
{
	value = QJsonValue(QJsonValue::Undefined);
	if (!QFileInfo(project).isFile())
		throw Failure{QStringLiteral("no such project: ") + project};

	// A folder that is not there would be passed over for the default one
	const QString elements = arguments["elements_dir"].toString();
	if (!elements.isEmpty() && !QFileInfo(elements).isDir())
		throw Failure{
				QStringLiteral("no such elements directory: ") + elements};
	if (!scriptingAllowed()) {
		return {{"ok", false}, {"exit_code", 3}, {"stdout", ""},
				{"stderr", "Scripts are disabled."},
				{"hint", "this tool drives QElectroTech through a script, and "
						 "scripting is "
						 "switched off. Add QET_ENABLE_SCRIPTING=1 to the "
						 "environment this "
						 "server is started in -- in an MCP client that is the "
						 "\"env\" block "
						 "of its entry in the client configuration."}};
	}

	const Json answer = askWorker(
			{{"project", project}, {"script", script}, {"keep", keep}},
			elements, timeoutOf(arguments));
	if (answer.contains("ok")) return answer; // it gave none

	QStringList messages;
	for (const QJsonValue &message : answer["messages"].toArray())
		messages << message.toString();
	const bool failed = answer["failed"].toBool();
	value = QJsonDocument::fromJson(
			('[' + answer["result"].toString() + ']').toUtf8())
					.array()
					.at(0);
	return {{"ok", !failed}, {"exit_code", failed ? 1 : 0}, {"stdout", ""},
			{"stderr", messages.join(QLatin1Char('\n')).right(messages_kept)}};
}

Json McpServer::query(const Json &arguments)
{
	const QString sql = arguments["sql"].toString();
	if (!sql.isEmpty()) {
		// The project database applies the same rule; asking here spares
		// opening the project
		static const QRegularExpression word(
				QStringLiteral("^\\s*\\(*\\s*(\\S*)"));
		const QString head = word.match(sql).captured(1).toUpper();
		if (head != QLatin1String("SELECT") && head != QLatin1String("WITH"))
			throw Failure{QStringLiteral(
					"only read-only queries are allowed: a statement must "
					"begin with SELECT or WITH, not %1")
							.arg(head.isEmpty() ? QStringLiteral("(nothing)")
												: head)};
	}
	QJsonValue found;
	Json result = runScript(arguments["project"].toString(),
			QStringLiteral("var sql = %1;\n"
						   "var out = sql ? qet.query(sql) : qet.tables();\n"
						   "JSON.stringify({rows: out, error: "
						   "qet.queryError()});\n")
					.arg(quoted(sql)),
			arguments, found);
	if (result.contains("hint")) return result;
	if (!found["rows"].isArray()) {
		result["ok"] = false;
		result["hint"] =
				"the query returned nothing at all: \"stderr\" says why";
		return result;
	}
	const QJsonArray rows = found["rows"].toArray();
	if (!found["error"].toString().isEmpty()) {
		result["ok"] = false;
		result["error"] = found["error"];
	}
	result["rows"] = rows;
	result["row_count"] = rows.size();
	result["listing"] = sql.isEmpty();
	return result;
}

// ------------------------------------------------- live mode: the open window

Json McpServer::liveTool(const QString &name, const Json &arguments) const
{
	auto consent = [] {
		if (!scriptingAllowed())
			throw Failure{QStringLiteral(
					"changing what is open in QElectroTech needs the same "
					"consent as editing a project: QET_ENABLE_SCRIPTING=1 in "
					"the environment this server is started in.")};
	};
	auto index = [&arguments] {
		if (arguments["index"].toInteger() < 0)
			throw Failure{QStringLiteral(
					"'index' must be a whole number counted from 0")};
		return arguments["index"];
	};
	const QString command = name.mid(int(strlen("qet_live_")));
	Json request{{"cmd", command}};

	if (command == QLatin1String("status") ||
			command == QLatin1String("screenshot"))
		return liveCall(request);

	if (command == QLatin1String("show_folio")) {
		request["folio"] = arguments["folio"];
		return liveCall(request);
	}
	if (command == QLatin1String("open_project")) {
		request["path"] = arguments["path"];
		return liveCall(request);
	}
	if (command == QLatin1String("switch_project")) {
		if (arguments.contains("index") == arguments.contains("path"))
			throw Failure{QStringLiteral(
					"give exactly one of 'index' (from qet_live_status's "
					"\"projects\") or 'path'")};
		if (arguments.contains("index")) request["index"] = index();
		else
			request["path"] = arguments["path"];
		return liveCall(request);
	}
	if (command == QLatin1String("changes")) {
		if (arguments.contains("since")) {
			if (arguments["since"].toInteger() < -1)
				throw Failure{QStringLiteral(
						"'since' must be a step index from an earlier "
						"answer (or -1)")};
			request["since"] = arguments["since"];
		}
		return liveCall(request);
	}

	// From here on the open project or its files may change
	consent();
	if (command == QLatin1String("undo_last")) return liveCall(request);
	if (command == QLatin1String("run_script")) {
		const QString title = arguments["name"].toString();
		if (arguments["source"].toString().trimmed().isEmpty())
			throw Failure{QStringLiteral("'source' must be the script's text")};
		request["source"] = arguments["source"];
		request["name"] = title.isEmpty() ? QStringLiteral("script") : title;
		return liveCall(request, timeoutOf(arguments, 300));
	}
	if (command == QLatin1String("run_stored")) {
		static const QRegularExpression id(QRegularExpression::anchoredPattern(
				QStringLiteral("[a-z0-9][a-z0-9_-]{0,63}")));
		if (!id.match(arguments["id"].toString()).hasMatch())
			throw Failure{QStringLiteral(
					"'id' must be 1-64 characters of a-z, 0-9, '-' and "
					"'_', starting with a letter or digit: it is the "
					"file name")};
		request["script"] = arguments["id"];
		return liveCall(request, timeoutOf(arguments, 60));
	}
	if (command == QLatin1String("command")) {
		if (arguments["action"].toString().isEmpty())
			throw Failure{QStringLiteral("'action' must be a command id, e.g. "
										 "diagrameditor.zoom_fit")};
		request["action"] = arguments["action"];
		return liveCall(request);
	}
	if (command == QLatin1String("new_project")) {
		const qint64 folios = arguments["folios"].toInteger(1);
		if (folios < 1 || folios > 100)
			throw Failure{QStringLiteral(
					"'folios' must be a whole number from 1 to 100")};
		request["folios"] = folios;
		if (!arguments["title"].toString().isEmpty())
			request["title"] = arguments["title"];
		if (arguments.contains("path")) request["path"] = arguments["path"];
		return liveCall(request);
	}
	if (command == QLatin1String("save_project")) {
		if (arguments.contains("path")) request["path"] = arguments["path"];
		return liveCall(request);
	}
	if (command == QLatin1String("close_project")) {
		if (arguments.contains("index")) request["index"] = index();
		return liveCall(request);
	}
	if (command == QLatin1String("print")) {
		const QJsonValue folios = arguments.contains("folios")
										  ? arguments["folios"]
										  : QJsonValue("all");
		if (folios.isArray()) {
			bool whole = !folios.toArray().isEmpty();
			for (const QJsonValue &f : folios.toArray())
				whole = whole && isWhole(f) && f.toInteger() >= 0;
			if (!whole)
				throw Failure{
						QStringLiteral("'folios' as a list holds folio indexes "
									   "counted from 0")};
		} else if (folios.toString() != QLatin1String("all") &&
				   folios.toString() != QLatin1String("current")) {
			throw Failure{QStringLiteral(
					"'folios' must be \"all\", \"current\" or a list "
					"of indexes")};
		}
		const QString printer = arguments["printer"].toString();
		if (!printer.isEmpty() && arguments.contains("output_file"))
			throw Failure{QStringLiteral(
					"give 'printer' or 'output_file', not both")};
		request["folios"] = folios;
		if (!printer.isEmpty()) request["printer"] = printer;
		if (arguments.contains("output_file"))
			request["output_file"] = arguments["output_file"];
		// The user answers QElectroTech's question before anything prints
		return liveCall(request, 300);
	}
	throw Failure{QStringLiteral("unknown tool: ") + name};
}

/**
	@brief McpServer::liveCall
	One request to the QElectroTech the user has open, over the local socket
	it names in qet-assistant.json while live mode is on (LiveServer).
*/
Json McpServer::liveCall(Json request, int timeout_s) const
{
	const Json info = assistantInfo();
	if (info.isEmpty())
		throw Failure{QStringLiteral(
				"QElectroTech has not written qet-assistant.json yet (looked "
				"for %1): start QElectroTech, a version with live mode, first.")
						.arg(infoFile())};
	const Json live = info["live"].toObject();
	if (!info["running"].toBool() || live.isEmpty()) {
		const QString why =
				!info["running"].toBool()
						? QStringLiteral("QElectroTech is not running")
				: !info["features"].toObject()["live_mode_setting"].toBool()
						? QStringLiteral("live mode is off: in QElectroTech, "
										 "tick Settings > Configure "
										 "QElectroTech > General > Projects > "
										 "\"Allow an AI assistant to act on "
										 "the open project (live mode)\", "
										 "then restart it")
						: QStringLiteral("live mode is on but not open for "
										 "this session: answer \"Continue\" "
										 "in the warning "
										 "QElectroTech shows at start, or "
										 "restart it if \"Not this session\" "
										 "or \"Stop\" was chosen");
		throw Failure{QStringLiteral(
				"no QElectroTech is listening for an assistant: %1.")
						.arg(why)};
	}

	request["token"] = live["token"];
	request["id"] = 1;
	QLocalSocket socket;
	auto unreachable = [&socket] {
		return Failure{QStringLiteral(
				"could not reach QElectroTech's live channel (%1); it may "
				"have been stopped, or QElectroTech closed")
						.arg(socket.errorString())};
	};
	auto late = [timeout_s] {
		return Failure{QStringLiteral(
				"no answer within %1 seconds, but QElectroTech has the "
				"request: it may still be working on it, or waiting for the "
				"user to answer a question. Do not send it again before "
				"looking with qet_live_status or qet_live_changes.")
						.arg(timeout_s)};
	};
	socket.connectToServer(live["socket"].toString());
	if (!socket.waitForConnected(5000)) throw unreachable();
	socket.write(compact(request) + '\n');
	QElapsedTimer timer;
	timer.start();
	while (!socket.canReadLine()) {
		const qint64 left = qint64(timeout_s) * 1000 - timer.elapsed();
		if (left <= 0) throw late();
		if (!socket.waitForReadyRead(int(left)) && !socket.canReadLine()) {
			if (socket.state() == QLocalSocket::ConnectedState) throw late();
			throw Failure{QStringLiteral(
					"QElectroTech closed the live channel without answering")};
		}
	}
	const QJsonDocument reply = QJsonDocument::fromJson(socket.readLine());
	if (!reply.isObject())
		throw Failure{
				QStringLiteral("QElectroTech's answer could not be read: look "
							   "with qet_live_status or qet_live_changes "
							   "whether the request was carried out")};
	Json answer = reply.object();
	answer.remove("id");
	return answer;
}
