/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpcommon.h"
#include "mcpserver.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#ifdef QET_HAS_SCRIPTING
#include <QJSEngine>
#include <QJsonDocument>
#include <QSemaphore>
#endif

#include <algorithm>
#include <cmath>
#include <thread>
#include <tuple>

using Json = QJsonObject;
using namespace McpCommon;

// qet_layout_check: how well a drawing reads. The rules are in mcplayout.js;
// here are reading the project, and trying the fixes on copies of it.

namespace
{
double value(const QString &text, double otherwise, bool *ok)
{
	if (text.isEmpty()) return otherwise;
	bool is_number = false;
	const double v = text.toDouble(&is_number);
	*ok = *ok && is_number;
	return v;
}

/**
	What the scripting API does not tell, for each folio: the free texts
	drawn as they come (not turned, nor wrapped to a width) with the size of
	their font, the symbols with a text group, the shapes turned at an angle
	and the type of each shape.
*/
QJsonArray sheetFacts(const QDomElement &root)
{
	QList<QPair<int, QDomElement>> diagrams;
	bool ordered = true;
	for (QDomElement d = root.firstChildElement(QStringLiteral("diagram"));
			!d.isNull(); d = d.nextSiblingElement(QStringLiteral("diagram"))) {
		bool is_number = false;
		diagrams << qMakePair(d.attribute("order").toInt(&is_number), d);
		ordered = ordered && is_number;
	}
	if (ordered)
		std::stable_sort(diagrams.begin(), diagrams.end(),
				[](const auto &a, const auto &b) { return a.first < b.first; });

	QJsonArray facts;
	for (const auto &[order, d] : std::as_const(diagrams)) {
		QJsonArray texts, grouped, turned;
		Json types;
		for (const QDomElement &t :
				McpProject::all(d, QStringLiteral("input"))) {
			bool ok = true;
			const double rotation = value(t.attribute("rotation"), 0, &ok);
			const double width = value(t.attribute("text_width"), -1, &ok);
			const double x = value(t.attribute("x"), 0, &ok);
			const double y = value(t.attribute("y"), 0, &ok);
			if (!ok || std::fmod(rotation, 360) != 0 || width > 0) continue;
			const double size = t.attribute("font")
										.section(QLatin1Char(','), 1, 1)
										.toDouble();
			texts << QJsonArray{x, y, size > 0 ? size : 9};
		}
		for (const QDomElement &e :
				McpProject::all(d, QStringLiteral("element")))
			if (!e.firstChildElement(QStringLiteral("texts_groups"))
							.firstChildElement()
							.isNull())
				grouped << e.attribute("uuid");
		for (const QDomElement &s :
				McpProject::all(d, QStringLiteral("shape"))) {
			const QString uuid = s.attribute("uuid");
			if (uuid.isEmpty()) continue;
			if (!s.attribute("type").isEmpty())
				types[uuid] = s.attribute("type");
			const QDomElement t =
					s.firstChildElement(QStringLiteral("transform"));
			bool ok = true;
			if (std::fmod(value(t.attribute("rotation"), 0, &ok), 90) != 0 ||
					value(t.attribute("skewX"), 0, &ok) != 0 ||
					value(t.attribute("skewY"), 0, &ok) != 0 || !ok)
				turned << uuid;
		}
		facts << Json{{"texts", texts}, {"grouped", grouped},
				{"turned", turned}, {"types", types}};
	}
	return facts;
}

/// What a fix must not make worse, the most important first
using Faults = std::tuple<double, int, int>;

Faults faultsOf(const Json &answer, bool without_split = false)
{
	const Json s = answer["summary"].toObject();
	// A row that only the planned moves would split is not crooked yet
	const int split = without_split ? s["rows_split_by_fixes"].toInt() : 0;
	return {-s["score_exact"].toDouble(), s["warnings"].toInt() - split,
			s["crossings"].toInt()};
}

bool isWorse(const Faults &now, const Faults &before)
{
	const auto [score, warnings, crossings] = now;
	const auto [old_score, old_warnings, old_crossings] = before;
	if (std::abs(score - old_score) > 1e-6) return score > old_score;
	return warnings > old_warnings || crossings > old_crossings;
}

bool isMove(const QJsonValue &fix)
{
	return fix["op"] == QLatin1String("move_element");
}

/**
	After planned moves were dropped: a row in line as drawn that only they
	would split is not split any more once none of its symbols moves. Its
	finding goes, and such a row past the limit goes from the counts.
*/
void dropUnsplitRows(Json &answer, const QJsonArray &rows)
{
	QStringList moved;
	for (const QJsonValue &m : answer["fixes"].toArray())
		moved << QString::number(m["folio"].toInt() + 1) +
						 m["element"].toString();
	auto split = [&moved](const QJsonValue &folio, const QJsonValue &elements) {
		for (const QJsonValue &e : elements.toArray())
			if (moved.contains(QString::number(folio.toInt()) + e.toString()))
				return true;
		return false;
	};
	int removed = 0, shown = 0;
	for (const QJsonValue &row : rows)
		if (!split(row[0], row[1])) ++removed;
	QJsonArray findings;
	for (const QJsonValue &f : answer["findings"].toArray())
		if (f["after_fixes"].toBool() && !split(f["folio"], f["elements"]))
			++shown;
		else
			findings << f;
	answer["findings"] = findings;
	const int truncated =
			answer["truncated"].toInt() - qMax(0, removed - shown);
	if (truncated > 0) answer["truncated"] = truncated;
	else
		answer.remove("truncated");
	Json summary = answer["summary"].toObject();
	for (const char *key :
			{"neighbours_out_of_line", "warnings", "rows_split_by_fixes"})
		summary[QLatin1String(key)] =
				summary[QLatin1String(key)].toInt() - removed;
	answer["summary"] = summary;
}
} // namespace

#ifdef QET_HAS_SCRIPTING
QJSValue McpCommon::evaluateWithin(
		QJSEngine &engine, const QString &source, int ms)
{
	QSemaphore done;
	std::thread watch([&] {
		if (!done.tryAcquire(1, ms)) engine.setInterrupted(true);
	});
	const QJSValue value = engine.evaluate(source);
	done.release();
	watch.join();
	return value;
}
#endif

/// Reads the folios and applies the rules to them; no fix is tried
QJsonObject McpServer::scoreLayout(
		const QString &project, const Json &arguments, int limit, bool keep)
{
#ifdef QET_HAS_SCRIPTING
	const Json table = m_description["layout"].toObject();
	QJsonValue read;
	const Json result = runScript(project,
			QStringLiteral("var found = [];\n"
						   "function emit(data) { found.push(data); }\n") +
					table["script"].toString().replace("@FOLIO@",
							QString::number(
									arguments["folio"].toInteger() - 1)) +
					QStringLiteral("\nJSON.stringify(found);\n"),
			arguments, read, keep);
	QJsonArray folios = read.toArray();
	if (folios.isEmpty()) {
		Json answer{{"ok", false}, {"hint", result["hint"]}};
		if (!result.contains("hint"))
			answer["hint"] = read.isArray()
									 ? "no layout came back: the folio does "
									   "not exist"
									 : "the folios could not be read: "
									   "\"stderr\" says why";
		if (!read.isArray() && result.contains("stderr"))
			answer["stderr"] = result["stderr"];
		if (result.contains("exit_code"))
			answer["exit_code"] = result["exit_code"];
		return answer;
	}
	const QJsonArray facts = sheetFacts(document(project).documentElement());
	for (int i = 0; i < folios.size(); ++i) {
		Json folio = folios[i].toObject();
		folio["file"] = facts.at(folio["folio"].toInt());
		folios[i] = folio;
	}

	QFile rules(QStringLiteral(":/mcp/layout.js"));
	if (!rules.open(QIODevice::ReadOnly))
		throw Failure{QStringLiteral("the rules are missing")};
	QJSEngine engine;
	engine.globalObject().setProperty("input",
			QString::fromUtf8(QJsonDocument(
					Json{{"layout", table}, {"folios", folios},
							{"shift", arguments["max_shift"].toDouble(40)},
							{"style", arguments["style"].toString("auto")},
							{"limit", limit}})
							.toJson(QJsonDocument::Compact)));
	const int seconds = timeoutOf(arguments);
	const QJSValue answer = evaluateWithin(engine,
			QString::fromUtf8(rules.readAll()) +
					QStringLiteral("var i = JSON.parse(input), l = "
								   "qetMcpLayout(i.layout);\n"
								   "JSON.stringify(l.answer(i.folios.map("
								   "function (f) {\n"
								   "	return l.folio(f, i.shift);\n"
								   "}), i.style, i.limit));\n"),
			seconds * 1000);
	if (engine.isInterrupted())
		return {{"ok", false}, {"timed_out", true}, {"timeout_s", seconds},
				{"hint", "the layout check took too long: give \"folio\" to "
						 "check one folio, or raise \"timeout\""}};
	if (answer.isError())
		throw Failure{QStringLiteral("the layout check failed: ") +
					  answer.toString()};
	return QJsonDocument::fromJson(answer.toString().toUtf8()).object();
#else
	Q_UNUSED(project)
	Q_UNUSED(arguments)
	Q_UNUSED(limit)
	Q_UNUSED(keep)
	throw Failure{
			QStringLiteral("this QElectroTech was built without scripting")};
#endif
}

QJsonObject McpServer::layoutCheck(
		const Json &arguments, bool verify, bool keep)
{
	const QString project = arguments["project"].toString();
	const int limit = arguments["limit"].toInt(50);
	QStringList styles;
	for (const QJsonValue &s :
			m_description.value("layout")["styles"].toArray())
		styles << s.toString();
	if (!QFileInfo(project).isFile())
		throw Failure{QStringLiteral("no such project: ") + project};
	if (!styles.contains(arguments["style"].toString("auto")))
		throw Failure{QStringLiteral("unknown style '%1'; expected one of %2")
						.arg(arguments["style"].toString(), styles.join(", "))};
	if (arguments["folio"].toInteger(1) < 1)
		throw Failure{QStringLiteral("folio is counted from 1, as "
									 "qet_elements numbers them")};
	for (const char *key :
			{"max_shift", "limit", "verify_limit", "verify_seconds"})
		if (arguments[QLatin1String(key)].toDouble() < 0)
			throw Failure{
					QStringLiteral("%1 must be >= 0").arg(QLatin1String(key))};

	Json answer = scoreLayout(project, arguments, limit, keep);
	const QJsonArray split_rows = answer.take("split_rows").toArray();
	if (verify && answer["ok"].toBool())
		verifyFixes(answer, arguments, split_rows);
	return answer;
}

/**
	@brief McpServer::verifyFixes
	Try the fixes on copies, and take out those that make the drawing worse.
	Each finding's own fix is tried by itself; the planned moves together
	and, when that is worse, a folio at a time. A fix that could not be
	tried, for the limit, the time or a failed edit, is marked.
*/
void McpServer::verifyFixes(
		Json &answer, const Json &arguments, const QJsonArray &split_rows)
{
	const QString project = arguments["project"].toString();
	const int most = arguments["verify_limit"].toInt(8);
	const double seconds = arguments["verify_seconds"].toDouble(60);
	QElapsedTimer timer;
	timer.start();
	auto late = [&] { return timer.elapsed() > seconds * 1000; };

	QJsonArray findings = answer["findings"].toArray();
	const QJsonArray moves = answer["fixes"].toArray();
	if (moves.isEmpty() &&
			std::none_of(findings.begin(), findings.end(),
					[](const QJsonValue &f) { return f["fix"].isObject(); }))
		return;

	QTemporaryDir folder;
	int copies = 0;
	// The score after these operations; nothing if they could not be done
	auto after = [&](const QJsonArray &operations) -> Json {
		Json a = arguments;
		const QString copy =
				folder.filePath(QStringLiteral("try%1.qet").arg(++copies));
		a["operations"] = operations;
		a["output"] = copy;
		try {
			if (!operations.isEmpty() && !edit(a)["ok"].toBool()) return {};
			if (operations.isEmpty()) {
				QJsonValue saved;
				runScript(project,
						QStringLiteral("JSON.stringify(qet.save(%1));")
								.arg(quoted(copy)),
						arguments, saved, false);
				if (!saved.toBool()) return {};
			}
			const Json again = scoreLayout(copy, arguments, 0, false);
			return again["ok"].toBool() ? again : Json();
		} catch (const Failure &) {
			return {};
		}
	};

	// Shapes get their uuid on the first save, and the rules see more of
	// them then: compare the copies with a saved copy
	Json judged = answer;
	const QDomDocument file = document(project);
	const auto shapes =
			McpProject::all(file.documentElement(), QStringLiteral("shape"));
	if (std::any_of(shapes.begin(), shapes.end(), [](const QDomElement &s) {
			return s.attribute("uuid").isEmpty();
		})) {
		const Json again = after({});
		if (!again.isEmpty()) judged = again;
	}
	const Faults before = faultsOf(judged);
	const Faults before_moves = faultsOf(judged, true);

	Json report{{"score_before", answer["score"]}};
	int tried = 0, dropped = 0, unverified = 0;
	auto markUnverified = [&unverified](Json &finding) {
		finding["fix_unverified"] = true;
		++unverified;
	};

	// Before the moves, which can take all the time there is
	QList<QPair<QJsonValue, Json>> results;
	for (int i = 0; i < findings.size(); ++i) {
		Json f = findings[i].toObject();
		const QJsonValue fix = f["fix"];
		if (!fix.isObject() || isMove(fix)) continue;
		auto known = std::find_if(results.begin(), results.end(),
				[&fix](const auto &r) { return r.first == fix; });
		if (known == results.end() && (results.size() >= most || late())) {
			markUnverified(f);
			findings[i] = f;
			continue;
		}
		if (known == results.end()) {
			++tried;
			results << qMakePair(fix, after({fix}));
			known = results.end() - 1;
		}
		const Json &again = known->second;
		if (again.isEmpty()) markUnverified(f);
		else if (isWorse(faultsOf(again), before)) {
			f.remove("fix");
			f["fix_dropped"] = Json{{"score_after", again["score"]}};
			++dropped;
		} else
			f["fix_score_after"] = again["score"];
		findings[i] = f;
	}

	if (!moves.isEmpty()) {
		const Json all = after(moves);
		++tried;
		report["fixes_score_after"] =
				all.isEmpty() ? QJsonValue() : all["score"];
		if (all.isEmpty()) {
			++unverified;
			for (int i = 0; i < findings.size(); ++i)
				if (isMove(findings.at(i)["fix"])) {
					Json f = findings[i].toObject();
					f["fix_unverified"] = true;
					findings[i] = f;
				}
		} else if (isWorse(faultsOf(all, true), before_moves)) {
			// Which folios' moves are to blame? Those of one folio are
			// planned together and stay together. Each is judged with the
			// moves kept so far; one not tried was in a set that is worse,
			// so it goes too.
			QMap<int, QJsonArray> groups;
			for (const QJsonValue &m : moves) groups[m["folio"].toInt()] << m;
			QJsonArray kept, gone;
			Faults reference = before_moves;
			QMap<int, QJsonValue> bad; // folio -> the score with its moves
			int untried = 0;
			report["fixes_score_after"] = QJsonValue();
			for (auto group = groups.begin(); group != groups.end(); ++group) {
				Json trial;
				if (groups.size() == 1) trial = all;
				else if (!late()) {
					QJsonArray with = kept;
					for (const QJsonValue &m : *group) with << m;
					trial = after(with);
					++tried;
				}
				if (!trial.isEmpty() &&
						!isWorse(faultsOf(trial, true), reference)) {
					for (const QJsonValue &m : *group) kept << m;
					reference = faultsOf(trial, true);
					report["fixes_score_after"] = trial["score"];
					continue;
				}
				for (const QJsonValue &m : *group) gone << m;
				if (trial.isEmpty()) untried += int(group->size());
				else {
					bad[group.key()] = trial["score"];
					dropped += int(group->size());
				}
			}
			answer["fixes"] = kept;
			answer["fixes_dropped"] = gone;
			if (untried) report["dropped_untried"] = untried;
			for (int i = 0; i < findings.size(); ++i) {
				Json f = findings[i].toObject();
				if (!isMove(f["fix"]) || !gone.contains(f["fix"])) continue;
				const int folio = f.take("fix")["folio"].toInt();
				f["fix_dropped"] = bad.contains(folio)
										   ? Json{{"score_after", bad[folio]}}
										   : Json{{"untried", true}};
				findings[i] = f;
			}
			answer["findings"] = findings;
			if (!gone.isEmpty()) dropUnsplitRows(answer, split_rows);
			findings = answer["findings"].toArray();
		}
	}
	answer["findings"] = findings;
	report["tried"] = tried;
	report["dropped"] = dropped;
	if (unverified) report["unverified"] = unverified;
	answer["fixes_verified"] = report;
}

/**
	@brief McpServer::liveLayoutCheck
	The same check of the project the user has open, with its unsaved
	changes: QElectroTech writes a copy, and the copy is read. No fix is
	tried: they would be applied to the open project by a script.
*/
QJsonObject McpServer::liveLayoutCheck(const Json &arguments)
{
	QTemporaryDir folder;
	const Json copy = liveCall({{"cmd", "snapshot"},
			{"path", folder.filePath(QStringLiteral("live.qet"))}});
	if (!copy["ok"].toBool()) return copy;
	Json a = arguments;
	a["project"] = copy["path"];
	const QJsonValue folio = a.take("folio");
	if (folio.isUndefined() || folio == QLatin1String("current")) {
		if (copy["folio"].toInt(-1) >= 0)
			a["folio"] = copy["folio"].toInt() + 1;
	} else if (folio.toInteger() >= 1)
		a["folio"] = folio;
	else if (folio != QLatin1String("all"))
		throw Failure{QStringLiteral("'folio' is \"current\", \"all\" or a "
									 "folio number counted from 1")};
	Json answer = layoutCheck(a, false, false);
	answer["checked"] =
			"the open project, as on screen (unsaved changes included)";
	return answer;
}
