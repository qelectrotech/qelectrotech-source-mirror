/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "../import/fluidsim/fluidsimimport.h"
#include "mcpcommon.h"
#include "mcpserver.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <cmath>

using Json = QJsonObject;
using namespace McpCommon;

// The tools that make or change projects and symbols

namespace
{
constexpr int kFoliosMax = 200;
constexpr int kImportTimeoutS = 600;
constexpr int kTimeToEndMs = 15000;

QString resource(const QString &name)
{
	QFile file(QStringLiteral(":/mcp/") + name);
	return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll())
										  : QString();
}

/// As JSON, for a message
QString shown(const QJsonValue &value)
{
	return value.isUndefined() ? QStringLiteral("nothing") : quoted(value);
}

void makeFolderOf(const QString &path)
{
	const QString folder = QFileInfo(path).absolutePath();
	if (!QDir().mkpath(folder))
		throw McpFailure{QStringLiteral("%1 cannot be made").arg(folder)};
}

void checkTemplate(int i, const QJsonValue &xml)
{
	QDomDocument document;
	const QDomDocument::ParseResult parsed =
			document.setContent(xml.toString());
	const QDomElement root = document.documentElement();
	const QString name = root.attribute("name");
	QString wrong;
	if (!parsed)
		wrong = QStringLiteral("the template is not well-formed XML: ") +
				parsed.errorMessage;
	else if (root.tagName() != QLatin1String("titleblocktemplate") ||
			 name.isEmpty())
		wrong = "\"xml\" must be a <titleblocktemplate> with a name";
	else if (name == QLatin1String("default"))
		wrong = "\"default\" is the name of QElectroTech's own template; give "
				"this one another";
	if (!wrong.isEmpty())
		throw McpFailure{QStringLiteral("operation %1: %2").arg(i).arg(wrong)};
}

/**
	Why an operation on a symbol failed, if it is on another folio:
	qet_elements numbers folios from 1, as the application does, and an
	operation counts them from 0.
*/
QString wrongFolio(const QDomElement &root, const Json &operation,
		const QJsonArray &arguments)
{
	if (!operation["folio"].isDouble()) return QString();
	QSet<QString> named;
	for (const QJsonValue &argument : arguments)
		if (argument[1].toString() == QLatin1String("elmt"))
			named << operation[argument[0].toString()].toString();
	int folio = 0;
	for (const QDomElement &d :
			McpProject::all(root, QStringLiteral("diagram"))) {
		++folio;
		if (folio - 1 == operation["folio"].toInt()) continue;
		for (const QDomElement &e :
				McpProject::all(d, QStringLiteral("element")))
			if (!e.attribute("uuid").isEmpty() &&
					named.contains(e.attribute("uuid")))
				return QStringLiteral(
						" Element %1 is on folio %2 as qet_elements numbers "
						"it, which is \"folio\": %3 here: qet_edit counts "
						"folios from 0.")
						.arg(e.attribute("uuid"))
						.arg(folio)
						.arg(folio - 1);
	}
	return QString();
}

// ------------------------------------------------------------------- symbols

struct PartKind {
		QStringList required, optional;
};

const QMap<QString, PartKind> &partKinds()
{
	static const QMap<QString, PartKind> kinds{
			{"line", {{"x1", "y1", "x2", "y2"},
							 {"end1", "end2", "length1", "length2"}}},
			{"rect", {{"x", "y", "width", "height"}, {"rx", "ry"}}},
			{"ellipse", {{"x", "y", "width", "height"}, {}}},
			{"circle", {{"x", "y", "diameter"}, {}}},
			{"arc", {{"x", "y", "width", "height", "start", "angle"}, {}}},
			{"polygon", {{"points"}, {"closed"}}},
			{"text", {{"x", "y", "text"}, {"size", "rotation", "color"}}}};
	return kinds;
}

/// A number given as one, or as a text
double number(const QJsonValue &value, const QString &where)
{
	bool is_number = value.isDouble();
	const double n = is_number ? value.toDouble()
							   : value.toString().toDouble(&is_number);
	if (!is_number || !std::isfinite(n))
		throw McpFailure{QStringLiteral("%1: expected a number, got %2")
						.arg(where, shown(value))};
	return n;
}

/// As QElectroTech writes it: no ".0" at the end
QString written(const QJsonValue &value)
{
	if (value.isBool()) return value.toBool() ? "true" : "false";
	if (!value.isDouble()) return value.toString();
	return QString::number(
			value.toDouble(), 'g', QLocale::FloatingPointShortest);
}

/// The text of a value that should have been one
QString asText(const QJsonValue &value)
{
	return value.isString() ? value.toString() : written(value);
}

void checkPart(int i, const QJsonValue &value)
{
	static const QRegularExpression uuid(
			QStringLiteral("\\A\\{?[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-"
						   "F]{12}\\}?\\z"));
	const Json part = value.toObject();
	const QString kind = part["type"].toString();
	auto refuse = [&](const QString &text) {
		throw McpFailure{QStringLiteral("part %1 (%2): %3")
						.arg(QString::number(i), kind, text)};
	};
	if (!value.isObject())
		throw McpFailure{QStringLiteral("part %1 is not an object: %2")
						.arg(QString::number(i), shown(value))};
	if (!partKinds().contains(kind))
		throw McpFailure{
				QStringLiteral("part %1: unknown type %2; expected one of %3")
						.arg(QString::number(i), shown(part["type"]),
								partKinds().keys().join(", "))};
	const PartKind known = partKinds()[kind];
	for (const QString &key : known.required)
		if (!part.contains(key))
			refuse(QStringLiteral("'%1' is missing").arg(key));
	QStringList allowed = known.required + known.optional +
						  QStringList{"type", "style", "antialias", "uuid"};
	allowed.sort();
	for (const QString &key : part.keys())
		if (!allowed.contains(key))
			refuse(QStringLiteral("unexpected '%1'; allowed: %2")
							.arg(key, allowed.join(", ")));
	if (part.contains("uuid") &&
			!uuid.match(part["uuid"].toString()).hasMatch())
		refuse(QStringLiteral("uuid must look like "
							  "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}, got ") +
				shown(part["uuid"]));
	if (kind != QLatin1String("polygon")) return;
	const QJsonArray points = part["points"].toArray();
	if (points.size() < 2) refuse("needs at least two points");
	for (const QJsonValue &point : points)
		if (point.toArray().size() != 2)
			refuse(QStringLiteral("each point is [x, y], got ") + shown(point));
}

/// The box of what is drawn
struct Extent {
		double left = INFINITY, top = INFINITY;
		double right = -INFINITY, bottom = -INFINITY;

		void add(double x, double y)
		{
			left = qMin(left, x);
			right = qMax(right, x);
			top = qMin(top, y);
			bottom = qMax(bottom, y);
		}
};

void addPart(Extent &extent, const Json &part)
{
	const QString kind = part["type"].toString();
	auto n = [&](const char *key) {
		return number(part[QLatin1String(key)], kind + '.' + key);
	};
	if (kind == QLatin1String("line")) {
		extent.add(n("x1"), n("y1"));
		extent.add(n("x2"), n("y2"));
	} else if (kind == QLatin1String("polygon")) {
		for (const QJsonValue &p : part["points"].toArray())
			extent.add(number(p[0], "polygon point"),
					number(p[1], "polygon point"));
	} else {
		extent.add(n("x"), n("y"));
		if (kind == QLatin1String("circle"))
			extent.add(n("x") + n("diameter"), n("y") + n("diameter"));
		else if (kind != QLatin1String("text"))
			extent.add(n("x") + n("width"), n("y") + n("height"));
	}
}

QString newUuid()
{
	return QUuid::createUuid().toString();
}

QDomElement partElement(QDomDocument &document, const Json &part)
{
	const QString kind = part["type"].toString();
	QDomElement e = document.createElement(kind);
	const QString uuid = part["uuid"].toString();
	e.setAttribute("uuid", uuid.isEmpty()         ? newUuid()
						   : uuid.startsWith('{') ? uuid
												  : '{' + uuid + '}');
	if (kind == QLatin1String("text")) {
		e.setAttribute("x", written(part["x"]));
		e.setAttribute("y", written(part["y"]));
		e.setAttribute("text", asText(part["text"]));
		e.setAttribute("rotation",
				written(part["rotation"].isUndefined() ? QJsonValue(0)
													   : part["rotation"]));
		const int size = part.contains("size")
								 ? int(number(part["size"], "text.size"))
								 : 9;
		e.setAttribute("font",
				QStringLiteral("Sans Serif,%1,-1,5,50,0,0,0,0,0").arg(size));
		e.setAttribute("color", part["color"].toString("#000000"));
		return e;
	}
	if (kind == QLatin1String("polygon")) {
		int n = 0;
		for (const QJsonValue &p : part["points"].toArray()) {
			++n;
			e.setAttribute(QStringLiteral("x%1").arg(n), written(p[0]));
			e.setAttribute(QStringLiteral("y%1").arg(n), written(p[1]));
		}
		e.setAttribute("closed", written(part["closed"].toBool(true)));
	} else {
		const PartKind known = partKinds()[kind];
		for (const QString &key : known.required + known.optional)
			if (part.contains(key)) e.setAttribute(key, written(part[key]));
	}
	e.setAttribute("antialias", written(part["antialias"].toBool(true)));
	e.setAttribute("style",
			part["style"].toString("line-style:normal;line-weight:normal;"
								   "filling:none;color:black"));
	return e;
}
} // namespace

/**
	@brief McpServer::edit
	Change a project and save the result as another file. The answer has what
	each operation returned, and the difference between the two files: that a
	call was accepted does not say what the file came out as.
*/
QJsonObject McpServer::edit(const Json &arguments)
{
	const QString project = arguments["project"].toString();
	const QString output = arguments["output"].toString();
	const QJsonArray operations = arguments["operations"].toArray();
	if (!QFileInfo(project).isFile())
		throw Failure{QStringLiteral("no such project: ") + project};
	if (operations.isEmpty())
		throw Failure{QStringLiteral("operations must be a non-empty list")};
	if (QFileInfo(output) == QFileInfo(project))
		throw Failure{
				QStringLiteral("output must differ from project; this tool "
							   "does not edit a project in place")};
	for (int i = 0; i < operations.size(); ++i)
		if (operations[i]["op"] == QLatin1String("set_title_block_template"))
			checkTemplate(i, operations[i]["xml"]);

	const Json table = m_description["edit"].toObject();
	QJsonValue done;
	Json result = runScript(project,
			resource(QStringLiteral("edit.js")) +
					QStringLiteral("JSON.stringify(qetMcpEdit(%1, %2, %3));\n")
							.arg(quoted(table), quoted(operations),
									quoted(output)),
			arguments, done, false);
	if (done["refused"].isString()) throw Failure{done["refused"].toString()};
	result["output"] = output;
	result["output_exists"] = QFileInfo::exists(output);
	if (!done.isObject()) {
		result["ok"] = false;
		if (!result.contains("hint"))
			result["hint"] = "the operations did not come to an end: "
							 "\"stderr\" says why";
		return result;
	}
	const Json answer = done.toObject();
	for (auto it = answer.begin(); it != answer.end(); ++it)
		result[it.key()] = it.value();

	const QDomDocument before = document(project);
	for (const QJsonValue &operation : answer["operations"].toArray()) {
		if (operation["succeeded"].toBool()) continue;
		const int index = operation["index"].toInt();
		const QString name = operation["op"].toString();
		QString hint = QStringLiteral(
				"operation %1 (%2) returned %3; later operations were "
				"skipped. qet.log lines in stderr/stdout say why.")
							   .arg(QString::number(index), name,
									   shown(operation["result"]));
		if (operation["note"].isString())
			hint += " Note: " + operation["note"].toString() + '.';
		hint += wrongFolio(before.documentElement(),
				operations[index].toObject(), table["ops"][name][1].toArray());
		result["ok"] = false;
		if (!result.contains("hint")) result["hint"] = hint;
		break;
	}
	if (!answer["saved"].toBool()) {
		result["ok"] = false;
		if (!result.contains("hint"))
			result["hint"] = "the edits were made but save() failed";
	}
	// not what an earlier call left there
	if (answer["saved"].toBool() && QFileInfo(output).isFile()) {
		result["output_bytes"] = QFileInfo(output).size();
		try {
			result["diff"] = McpProject::diff(before.documentElement(),
					document(output).documentElement());
		} catch (const Failure &failure) {
			result["ok"] = false;
			result["diff_error"] = failure.text;
		}
	}
	return result;
}

/**
	@brief McpServer::newProject
	A new, empty project. QElectroTech writes it: it is given the least it
	opens, adds the folios and saves.
*/
QJsonObject McpServer::newProject(const Json &arguments)
{
	const QString output = arguments["output"].toString();
	const QString title = arguments["title"].toString("Untitled");
	const QString author = arguments["author"].toString();
	const QJsonValue folios =
			arguments.contains("folios") ? arguments["folios"] : QJsonValue(1);
	QJsonArray titles;
	qint64 count = folios.toInteger(-1);
	if (folios.isArray()) {
		for (const QJsonValue &t : folios.toArray()) titles << asText(t);
		count = titles.size();
	} else if (!folios.isDouble() || folios.toDouble() != double(count)) {
		throw Failure{
				QStringLiteral("folios must be a count or a list of titles")};
	}
	if (count < 0 || count > kFoliosMax)
		throw Failure{QStringLiteral("folios must be between 0 and %1")
						.arg(kFoliosMax)};
	while (titles.size() < count) titles << QString();
	if (title.trimmed().isEmpty())
		throw Failure{QStringLiteral("title must be a non-empty string")};
	if (scriptingAllowed()) makeFolderOf(output);

	QDomDocument skeleton;
	QDomElement root = skeleton.createElement("project");
	root.setAttribute("version", "0.100.0");
	root.setAttribute("title", title);
	skeleton.appendChild(root);
	// As in a project made in the application: the texts of turned symbols
	// stay horizontal. A file without this one does not say so.
	QDomElement texts = skeleton.createElement("symbol_texts");
	texts.setAttribute("upright", "true");
	root.appendChild(texts);
	QTemporaryDir folder;
	QFile file(folder.filePath(QStringLiteral("skeleton.qet")));
	if (!file.open(QIODevice::WriteOnly) ||
			file.write(skeleton.toByteArray()) < 0)
		throw Failure{
				QStringLiteral("no temporary file: ") + file.errorString()};
	file.close();

	QJsonValue made;
	Json result = runScript(file.fileName(),
			QStringLiteral(
					"var author = %1;\n"
					"var made = %2.map(function (title) {\n"
					"	var f = qet.addFolio();\n"
					"	if (f >= 0 && title) qet.setFolioTitle(f, title);\n"
					"	if (f >= 0 && author)\n"
					"		qet.setFolioProperty(f, 'author', author);\n"
					"	return f;\n"
					"});\n"
					"JSON.stringify({folios: made, saved: qet.save(%3)});\n")
					.arg(quoted(author), quoted(titles), quoted(output)),
			arguments, made, false);
	if (!made["saved"].toBool() || !QFileInfo(output).isFile()) {
		result["ok"] = false;
		if (!result.contains("hint"))
			result["hint"] = "QElectroTech did not write the project: "
							 "\"stderr\" says why";
		return result;
	}
	if (made["folios"].toArray().contains(-1)) {
		result["ok"] = false;
		result["hint"] = "a folio could not be added";
		return result;
	}
	// What is there now, not what was asked for
	const Json info =
			McpProject::info(document(output).documentElement(), output);
	if (info["title"] != title || info["folio_count"] != count) {
		result["ok"] = false;
		result["hint"] =
				QStringLiteral("the file on disk has title '%1' and %2 "
							   "folio(s), not what was requested")
						.arg(info["title"].toString())
						.arg(info["folio_count"].toInt());
	}
	result["output"] = output;
	result["project"] = info;
	return result;
}

/// Write a symbol from a list of its parts and terminals
QJsonObject McpServer::buildElement(const Json &arguments)
{
	static const QStringList link_types{"simple", "thumbnail", "master",
			"slave", "terminal", "next_report", "previous_report"};
	static const QStringList orientations{"n", "s", "e", "w"};
	const QString output = arguments["output"].toString();
	const Json names = arguments["names"].toObject();
	const Json informations = arguments["informations"].toObject();
	const QJsonArray parts = arguments["parts"].toArray();
	const QJsonArray terminals = arguments["terminals"].toArray();
	const QString link_type = arguments["link_type"].toString("simple");
	if (names.isEmpty())
		throw Failure{QStringLiteral("names must be a non-empty object, e.g. "
									 "{\"en\": \"Coil\", \"fr\": \"Bobine\"}")};
	if (!link_types.contains(link_type))
		throw Failure{
				QStringLiteral("unknown link_type '%1'; expected one of %2")
						.arg(link_type, link_types.join(", "))};
	Extent extent;
	for (int i = 0; i < parts.size(); ++i) {
		checkPart(i, parts[i]);
		addPart(extent, parts[i].toObject());
	}
	for (int i = 0; i < terminals.size(); ++i) {
		const QString where = QStringLiteral("terminal %1").arg(i);
		const Json t = terminals[i].toObject();
		for (const char *key : {"x", "y", "orientation"})
			if (!t.contains(QLatin1String(key)))
				throw Failure{where + QStringLiteral(" is missing '%1'")
											  .arg(QLatin1String(key))};
		if (!orientations.contains(t["orientation"].toString()))
			throw Failure{
					where + QStringLiteral(": orientation is one of %1, got %2")
									.arg(orientations.join(", "),
											shown(t["orientation"]))};
		extent.add(number(t["x"], "terminal.x"), number(t["y"], "terminal.y"));
	}
	// It could be placed and never connected, and nothing would say so
	if (terminals.isEmpty() &&
			QStringList{"master", "slave", "simple"}.contains(link_type))
		throw Failure{QStringLiteral(
				"a %1 element with no terminals cannot be connected; add "
				"terminals, or use link_type 'thumbnail' for a drawing-only "
				"element")
						.arg(link_type)};
	if (parts.isEmpty() && terminals.isEmpty())
		throw Failure{QStringLiteral(
				"an element needs at least one part or terminal")};

	// The box a symbol says it has must hold its drawing, or it shows cut
	// off in the collection. In tens, as in the collection.
	auto tens = [](double n) { return int(std::ceil((n + 5) / 10) * 10); };
	const int hotspot_x = tens(-extent.left), hotspot_y = tens(-extent.top);
	const Json geometry{{"width", tens(extent.right + hotspot_x)},
			{"height", tens(extent.bottom + hotspot_y)},
			{"hotspot_x", hotspot_x}, {"hotspot_y", hotspot_y}};

	QDomDocument document;
	document.appendChild(document.createProcessingInstruction(
			"xml", "version='1.0' encoding='utf-8'"));
	QDomElement root = document.createElement("definition");
	document.appendChild(root);
	root.setAttribute("version", "0.100.0");
	root.setAttribute("type", "element");
	root.setAttribute("link_type", link_type);
	for (auto it = geometry.begin(); it != geometry.end(); ++it)
		root.setAttribute(it.key(), written(it.value()));
	auto add = [&document](QDomElement &parent, const char *tag) {
		QDomElement e = document.createElement(QLatin1String(tag));
		parent.appendChild(e);
		return e;
	};
	const QString uuid = arguments["uuid"].toString();
	add(root, "uuid").setAttribute("uuid", uuid.isEmpty() ? newUuid() : uuid);
	auto addTexts = [&](QDomElement parent, const char *tag, const char *key,
							const Json &texts) {
		for (auto it = texts.begin(); it != texts.end(); ++it) {
			QDomElement e = add(parent, tag);
			e.setAttribute(QLatin1String(key), it.key());
			e.appendChild(document.createTextNode(asText(it.value())));
		}
	};
	addTexts(add(root, "names"), "name", "lang", names);
	if (!informations.isEmpty())
		addTexts(add(root, "kindInformations"), "kindInformation", "name",
				informations);
	add(root, "informations");
	QDomElement description = add(root, "description");
	QJsonArray uuids;
	for (const QJsonValue &part : parts) {
		const QDomElement e = partElement(document, part.toObject());
		if (uuids.contains(e.attribute("uuid")))
			throw Failure{QStringLiteral("two parts were given the same uuid")};
		uuids << e.attribute("uuid");
		description.appendChild(e);
	}
	for (const QJsonValue &t : terminals) {
		QDomElement e = add(description, "terminal");
		e.setAttribute("x", written(t["x"]));
		e.setAttribute("y", written(t["y"]));
		e.setAttribute("orientation", t["orientation"].toString());
		e.setAttribute("type", t["type"].toString("Generic"));
		e.setAttribute("uuid", newUuid());
		if (!asText(t["name"]).isEmpty())
			e.setAttribute("name", asText(t["name"]));
	}

	makeFolderOf(output);
	QSaveFile file(output);
	if (!file.open(QIODevice::WriteOnly) ||
			file.write(document.toByteArray(4)) < 0 || !file.commit())
		throw Failure{QStringLiteral("%1 cannot be written: %2")
						.arg(output, file.errorString())};

	// What is there now, not what was meant
	const Json info = McpProject::elementInfo(
			McpProject::read(output).documentElement(), output);
	QJsonArray order;
	for (const QJsonValue &t : info["terminals"].toArray())
		order << (t["name"].toString().isEmpty()
						  ? '(' + t["x"].toString() + ',' + t["y"].toString() +
									')'
						  : t["name"].toString());
	Json out{{"ok", true}, {"output", output},
			{"bytes", QFileInfo(output).size()},
			{"bbox", QJsonArray{extent.left, extent.top, extent.right,
							 extent.bottom}},
			// Not the order they were given in
			{"terminal_index_order", order}, {"part_uuids", uuids},
			{"verified", info}};
	for (auto it = geometry.begin(); it != geometry.end(); ++it)
		out[it.key()] = it.value();
	return out;
}

/**
	@brief McpServer::importFluidSim
	FluidSIM circuits as a new project, by the program that File > Import
	runs (FluidSimImport), which needs Python 3.
*/
QJsonObject McpServer::importFluidSim(const Json &arguments)
{
	const QString circuit = arguments["circuit"].toString();
	const QString output = arguments["output"].toString();
	if (!QFileInfo::exists(circuit))
		throw Failure{QStringLiteral("no such circuit or folder: ") + circuit};
	// The import takes every circuit of a folder, and follows links
	if (QFileInfo(circuit).isDir()) {
		const QDir folder(circuit);
		const QStringList files = folder.entryList(
				{"*.circ"}, QDir::AllEntries | QDir::Hidden | QDir::System);
		for (const QString &file : files)
			if (leadsOut(folder.filePath(file)))
				throw Failure{QStringLiteral("%1 is a link that leads out of "
											 "the workspace")
								.arg(folder.filePath(file))};
	}
	if (QFileInfo(output).suffix().toLower() != QLatin1String("qet"))
		throw Failure{QStringLiteral("output must end in .qet")};
	if (!scriptingAllowed())
		throw Failure{QStringLiteral(
				"the import writes the project through QElectroTech's "
				"scripting, so it needs the same consent as editing a "
				"project: QET_ENABLE_SCRIPTING=1 in the environment this "
				"server is started in.")};
	const QString program =
			FluidSimImport::findScript(QCoreApplication::applicationDirPath());
	if (program.isEmpty())
		throw Failure{QStringLiteral(
				"the FluidSIM import program (fluidsim_import/"
				"fluidsim_import.py) is not installed with this QElectroTech; "
				"set QET_FLUIDSIM_IMPORT to its path")};

	QTemporaryDir folder;
	if (!folder.isValid())
		throw Failure{
				QStringLiteral("no temporary folder: ") + folder.errorString()};
	// Python as the user has it: the program gives the QElectroTech it starts
	// settings of its own
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("PYTHONIOENCODING", "utf-8");
	environment.insert("PYTHONUTF8", "1");
	const QString report = folder.filePath(QStringLiteral("report.json"));
	const int timeout_s = timeoutOf(arguments, kImportTimeoutS);

	QString tried;
	for (const QString &python : FluidSimImport::pythons()) {
		QStringList args = FluidSimImport::arguments(
				program, {circuit}, output, m_options.program);
		args << QStringLiteral("--report") << QDir::toNativeSeparators(report);
		if (QFileInfo(python).baseName().compare(
					QLatin1String("py"), Qt::CaseInsensitive) == 0)
			args.prepend(QStringLiteral("-3"));
		QProcess process;
		process.setProcessEnvironment(environment);
		process.start(python, args);
		if (!process.waitForStarted()) continue;
		if (!process.waitForFinished(timeout_s * 1000) &&
				process.state() != QProcess::NotRunning) {
			// It stops the QElectroTech it started when its input closes
			process.closeWriteChannel();
			if (!process.waitForFinished(kTimeToEndMs)) {
				process.kill();
				process.waitForFinished();
			}
			return {{"ok", false}, {"timed_out", true}};
		}
		QString messages = QString::fromUtf8(process.readAllStandardError());
		QFile file(report);
		const bool reported = file.open(QIODevice::ReadOnly);
		// A Python 2, or one without what the program needs
		if (!reported && process.exitCode() != 0 &&
				(messages.contains(QLatin1String("SyntaxError")) ||
						messages.contains(
								QLatin1String("ModuleNotFoundError")))) {
			tried += python + QLatin1String(": ") +
					 messages.trimmed().section('\n', -1) + '\n';
			continue;
		}
		const Json data = QJsonDocument::fromJson(file.readAll()).object();
		const bool good = process.exitStatus() == QProcess::NormalExit &&
						  process.exitCode() == 0 && reported;
		Json result{{"ok", good}, {"output", output}};
		if (reported) {
			for (const char *key : {"parts", "wires", "links", "labels_added",
						 "push_buttons", "manual_valves", "not_imported"})
				result[QLatin1String(key)] = data[QLatin1String(key)];
			result["failed_operations"] = data["failures"];
			result["grafcet"] = Json{{"steps", data["steps"]},
					{"transitions", data["transitions"]},
					{"actions", data["actions"]}};
		}
		if (!good) {
			if (messages.isEmpty())
				messages = QString::fromUtf8(process.readAllStandardOutput());
			result["exit_code"] = process.exitCode();
			result["stderr"] = messages.right(kMessagesKept);
		}
		return result;
	}
	if (!tried.isEmpty())
		throw Failure{QStringLiteral("no Python 3 here could run the FluidSIM "
									 "import program %1:\n%2")
						.arg(program, tried.trimmed())};
	throw Failure{QStringLiteral(
			"the FluidSIM import needs Python 3, and none was found")};
}
