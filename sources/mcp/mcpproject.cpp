/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpproject.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace
{
using Json = QJsonObject;
using Elements = QList<QDomElement>;

constexpr int kListed = 50; // of each kind of change

const QStringList kItemKinds{"text", "shape", "image", "table", "element_text"};

/// The fields of a folio, as the file names them
const QStringList kFolioFields{"title", "author", "plant", "locmach",
		"indexrev", "folio", "filename", "cols", "colsize", "rows", "rowsize",
		"displaycols", "displayrows", "titleblocktemplate"};

/// A map that remembers the order its keys came in
template <typename Value> class Ordered
{
	public:
		Value &operator[](const QString &key)
		{
			if (!m_values.contains(key)) m_keys << key;
			return m_values[key];
		}
		Value value(const QString &key) const
		{
			return m_values.value(key);
		}
		bool contains(const QString &key) const
		{
			return m_values.contains(key);
		}
		const QStringList &keys() const
		{
			return m_keys;
		}
		int size() const
		{
			return int(m_keys.size());
		}

	private:
		QStringList m_keys;
		QHash<QString, Value> m_values;
};

QStringList sorted(QStringList list)
{
	list.sort();
	return list;
}

Json merged(Json a, const Json &b)
{
	for (auto it = b.begin(); it != b.end(); ++it) a[it.key()] = it.value();
	return a;
}

/// What @p row has under @p keys, as one text: an identity without a uuid
QString keyOf(const Json &row, const QStringList &keys)
{
	QJsonArray values;
	for (const QString &key : keys) values << row[key];
	return QString::fromUtf8(
			QJsonDocument(values).toJson(QJsonDocument::Compact));
}

QJsonArray firstOf(const QJsonArray &rows, qsizetype count)
{
	QJsonArray out;
	for (const QJsonValue &row : rows) {
		if (out.size() >= count) break;
		out << row;
	}
	return out;
}

Json limited(const QJsonArray &rows, const char *name, const Json &arguments,
		int fallback)
{
	const qint64 limit = arguments["limit"].toInteger(fallback);
	if (limit < 0) throw McpFailure{QStringLiteral("limit must be 0 or more")};
	return {{"count", rows.size()}, {"truncated", rows.size() > limit},
			{QLatin1String(name), firstOf(rows, limit)}};
}

Elements children(const QDomElement &e, const QString &tag)
{
	Elements found;
	for (QDomElement c = e.firstChildElement(tag); !c.isNull();
			c = c.nextSiblingElement(tag))
		found << c;
	return found;
}

/// The elements at @p path, e.g. "conductors/conductor"
Elements at(const QDomElement &e, const QString &path)
{
	Elements found{e};
	for (const QString &tag : path.split(QLatin1Char('/'))) {
		Elements next;
		for (const QDomElement &f : std::as_const(found))
			next += children(f, tag);
		found = next;
	}
	return found;
}

/**
	The folio's conductors: children of <conductors> only. A folio's wire
	numbering rule is also saved as a <conductor>, under <autonum>, and is
	not a wire.
*/
Elements wires(const QDomElement &diagram)
{
	return at(diagram, QStringLiteral("conductors/conductor"));
}

QString uuidKey(const QString &uuid)
{
	QString key = uuid.trimmed();
	while (key.startsWith('{') || key.startsWith('}')) key.remove(0, 1);
	while (key.endsWith('{') || key.endsWith('}')) key.chop(1);
	return key.toLower();
}

/// n, e, s, w as 0 to 3; -1 for anything else
int orientation(const QString &text)
{
	if (text.isEmpty()) return -1;
	const int letter = int(QLatin1String("nesw").indexOf(text[0]));
	return letter >= 0 ? letter : int(QLatin1String("0123").indexOf(text[0]));
}

struct DefinitionTerminal {
		QString uuid;
		double x, y;
		int orientation;
};
using Definitions = QHash<QString, QList<DefinitionTerminal>>;

void collectDefinitions(
		const QDomElement &node, const QString &path, Definitions &found)
{
	for (QDomElement c = node.firstChildElement(); !c.isNull();
			c = c.nextSiblingElement()) {
		const QString name = path + QLatin1Char('/') + c.attribute("name");
		if (c.tagName() == QLatin1String("category")) {
			collectDefinitions(c, name, found);
		} else if (c.tagName() == QLatin1String("element")) {
			QList<DefinitionTerminal> terminals;
			for (const QDomElement &t :
					at(c, QStringLiteral("definition/description/terminal"))) {
				bool x_ok, y_ok;
				const DefinitionTerminal terminal{uuidKey(t.attribute("uuid")),
						t.attribute("x").toDouble(&x_ok),
						t.attribute("y").toDouble(&y_ok),
						qMax(0, orientation(t.attribute("orientation")))};
				if (x_ok && y_ok && !terminal.uuid.isEmpty())
					terminals << terminal;
			}
			if (!terminals.isEmpty())
				found[QStringLiteral("embed://") + name.mid(1)] = terminals;
		}
	}
}

/// The terminals of each symbol stored in the project
Definitions definitions(const QDomElement &root)
{
	Definitions found;
	collectDefinitions(
			root.firstChildElement(QStringLiteral("collection")), {}, found);
	return found;
}

QString instanceKey(const QString &element, const QString &terminal)
{
	return uuidKey(element) + QLatin1Char('\n') + uuidKey(terminal);
}

/**
	What each terminal of a folio is called, by a name that survives a save.

	A conductor names its ends in one of two ways. In older files by a
	number for each terminal of the folio, which QElectroTech gives out anew
	on every save; since then by the uuids of the symbol and of the terminal
	in its definition. The first save of an older file turns one into the
	other, and that must not read as another wire. So both lead to the same
	name here: the symbol's uuid and the place of the terminal in it.

	A symbol without a uuid gets none: by the place alone, all symbols of
	one kind would be the same. Its wires keep the number, marked with "#".
*/
QHash<QString, QString> terminalNames(
		const QDomElement &diagram, const Definitions &definitions)
{
	// Where a wire docks, from the terminal's own point, by orientation
	static const double dock[4][2] = {{0, 4}, {-4, 0}, {0, -4}, {4, 0}};
	QHash<QString, QString> names;
	for (const QDomElement &e :
			McpProject::all(diagram, QStringLiteral("element"))) {
		const QString uuid = e.attribute("uuid");
		if (uuid.isEmpty()) continue;
		const QString unknown(QLatin1Char('?'));
		QList<QPair<QDomElement, QString>> records;
		for (const QDomElement &t :
				McpProject::all(e, QStringLiteral("terminal"))) {
			if (!t.hasAttribute("id")) continue;
			const QString name = uuid + '@' + t.attribute("x", unknown) + ',' +
								 t.attribute("y", unknown) + ',' +
								 t.attribute("orientation", unknown);
			names[t.attribute("id")] = name;
			records << qMakePair(t, name);
		}
		for (const DefinitionTerminal &d :
				definitions.value(e.attribute("type"))) {
			for (const auto &[t, name] : std::as_const(records)) {
				bool x_ok, y_ok;
				const double x = t.attribute("x").toDouble(&x_ok);
				const double y = t.attribute("y").toDouble(&y_ok);
				if (!x_ok || !y_ok ||
						std::abs(x - d.x - dock[d.orientation][0]) >= 1e-6 ||
						std::abs(y - d.y - dock[d.orientation][1]) >= 1e-6 ||
						orientation(t.attribute("orientation")) !=
								d.orientation)
					continue;
				names[instanceKey(uuid, d.uuid)] = name;
				break;
			}
		}
	}
	return names;
}

/// The two ends of a conductor, in either order the same
QString conductorKey(
		int folio, const QDomElement &c, const QHash<QString, QString> &names)
{
	QStringList ends;
	for (const char n : {'1', '2'}) {
		const QString terminal =
				c.attribute(QStringLiteral("terminal") + n, "?");
		const QString element = c.attribute(QStringLiteral("element") + n);
		if (element.isEmpty()) {
			ends << names.value(terminal, '#' + terminal);
			continue;
		}
		ends << names.value(instanceKey(element, terminal),
				element + '/' +
						(terminal.isEmpty()
										? c.attribute(QStringLiteral(
															  "terminalname") +
															  n,
												  "?")
										: terminal));
	}
	ends.sort();
	return QString::number(folio) + ':' + ends.join(QLatin1String("--"));
}

Json conductorRow(
		int folio, const QDomElement &c, const QHash<QString, QString> &names)
{
	return {{"folio", folio}, {"uuid", c.attribute("uuid")},
			{"key", conductorKey(folio, c, names)},
			// "pipe" or "signal" in a process diagram, empty for a wire
			{"medium", c.attribute("medium")}, {"num", c.attribute("num")},
			{"formula", c.attribute("formula")},
			{"cable", c.attribute("cable")}, {"bus", c.attribute("bus")},
			{"function", c.attribute("function")},
			{"color", c.attribute("conductor_color")},
			{"section", c.attribute("conductor_section")},
			{"type", c.attribute("type")}};
}

Json elementRow(int folio, const QDomElement &e)
{
	Json info;
	for (const QDomElement &i :
			children(e.firstChildElement(QStringLiteral("elementInformations")),
					QStringLiteral("elementInformation")))
		if (!i.attribute("name").isEmpty())
			info[i.attribute("name")] = McpProject::text(i).trimmed();
	const QString type = e.attribute("type");
	QString name = type.section(QLatin1Char('/'), -1);
	if (name.endsWith(QLatin1String(".elmt"))) name.chop(5);
	return {{"folio", folio}, {"uuid", e.attribute("uuid")}, {"type", type},
			{"name", name}, {"x", McpProject::attribute(e, "x")},
			{"y", McpProject::attribute(e, "y")},
			{"label", info.value("label").toString()}, {"info", info}};
}

/// What a person means by the text: the file holds a whole HTML document
QString plainText(const QString &html)
{
	static const QRegularExpression body(
			QStringLiteral("<body[^>]*>(.*)</body>"),
			QRegularExpression::DotMatchesEverythingOption);
	static const QRegularExpression tag(QStringLiteral("<[^>]+>"));
	const QRegularExpressionMatch match = body.match(html);
	QString text = match.hasMatch() ? match.captured(1) : html;
	text.remove(tag);
	text.replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
	text.replace("&quot;", "\"").replace("&#39;", "'");
	return text.simplified();
}

/**
	A rotation from 0 up to 360 degrees. QElectroTech writes the same angle
	in more than one way ("-270" after turning and undoing what was "90").
*/
QString angle(const QString &text)
{
	bool number;
	double degrees = text.toDouble(&number);
	if (!number) return text;
	degrees = std::fmod(degrees, 360);
	if (degrees < 0) degrees += 360;
	return QString::number(degrees + 0.0, 'g', 6);
}

/// Something drawn on a folio that is no symbol and no wire
struct Item {
		QString uuid;
		QString key; ///< what it is compared by when uuids are missing
		Json label;  ///< what it is called in an answer
		Json value;  ///< the rest of it
};

Item item(const QDomElement &e, const QStringList &keys, const Json &label,
		const Json &value)
{
	return {e.attribute("uuid"), keyOf(label, keys), label, value};
}

/// What a folio holds besides symbols and wires
struct Extras {
		QList<QPair<QString, Json>> folios; ///< uuid and fields
		QList<Item> texts, shapes, images, tables, element_texts;
		Ordered<Json> strips;
};

void readElementTexts(int folio, const QDomElement &diagram, Extras &extras)
{
	for (const QDomElement &e :
			McpProject::all(diagram, QStringLiteral("element"))) {
		QMap<QString, int> seen;
		for (const QDomElement &t :
				McpProject::all(e, QStringLiteral("dynamic_elmt_text"))) {
			auto inside = [&t](const char *tag) {
				return McpProject::text(
						t.firstChildElement(QLatin1String(tag)));
			};
			const QString source = t.attribute("text_from");
			Json label{{"element", e.attribute("uuid")}, {"source", source},
					{"bound_to",
							inside(source == QLatin1String("ElementInfo")
											? "info_name"
									: source == QLatin1String("CompositeText")
											? "composite_text"
											: "text")}};
			const int n = ++seen[keyOf(label, {"source", "bound_to"})];
			label["n"] = n;
			Item found = item(t, {"element", "source", "bound_to", "n"}, label,
					{{"x", t.attribute("x")}, {"y", t.attribute("y")},
							{"size", t.attribute("font").section(',', 1, 1)},
							{"frame", t.attribute("frame")},
							{"rotation", angle(t.attribute("rotation"))},
							{"width", t.attribute("text_width")},
							{"shows", inside("text")}});
			found.label["folio"] = folio;
			extras.element_texts << found;
		}
	}
}

Extras extrasOf(const QDomElement &root)
{
	Extras extras;
	int n = 0;
	for (const QDomElement &d :
			McpProject::all(root, QStringLiteral("diagram"))) {
		++n;
		Json fields, custom;
		for (const QString &field : kFolioFields)
			fields[field] = d.attribute(field);
		// An empty one shows nothing, like one that is not there
		for (const QDomElement &p :
				at(d, QStringLiteral("properties/property")))
			if (!McpProject::text(p).isEmpty())
				custom[p.attribute("name")] = McpProject::text(p);
		fields["custom"] = custom;
		extras.folios << qMakePair(d.attribute("uuid"), fields);

		for (const QDomElement &t :
				at(d, QStringLiteral("tables/graphics_table")))
			extras.tables << item(t, {"folio", "name"},
					{{"folio", n}, {"name", t.attribute("name")}},
					{{"x", t.attribute("x")}, {"y", t.attribute("y")},
							{"width", t.attribute("width")},
							{"height", t.attribute("height")},
							{"rows_shown", t.attribute("display_n_row")}});
		// The folio's own only: symbols of older files have <inputs> too
		for (const QDomElement &t : at(d, QStringLiteral("inputs/input")))
			extras.texts << item(t, {"folio", "x", "y", "text"},
					{{"folio", n}, {"x", t.attribute("x")},
							{"y", t.attribute("y")},
							{"text", plainText(t.attribute("text"))}},
					{{"rotation", angle(t.attribute("rotation", "0"))},
							{"font", t.attribute("font")},
							{"color", t.attribute("color")}});
		for (const QDomElement &s : at(d, QStringLiteral("shapes/shape"))) {
			const QDomElement pen = s.firstChildElement("pen");
			const QDomElement brush = s.firstChildElement("brush");
			const bool filled =
					!brush.isNull() &&
					brush.attribute("style") != QLatin1String("NoBrush");
			extras.shapes << item(s, {"folio", "type", "from", "to"},
					{{"folio", n}, {"type", s.attribute("type")},
							{"from", QJsonArray{s.attribute("x1"),
											 s.attribute("y1")}},
							{"to", QJsonArray{s.attribute("x2"),
										   s.attribute("y2")}}},
					{{"line_color", pen.attribute("color")},
							{"line_style", pen.attribute("style")},
							{"line_width", pen.attribute("widthF")},
							{"fill", filled ? brush.attribute("color")
											: QStringLiteral("none")},
							{"rotation", angle(s.attribute("rotation", "0"))}});
		}
		for (const QDomElement &i : at(d, QStringLiteral("images/image")))
			extras.images << item(i, {"folio", "x", "y"},
					{{"folio", n}, {"x", i.attribute("x")},
							{"y", i.attribute("y")}},
					{{"scale", i.attribute("size")},
							{"rotation", angle(i.attribute("rotation"))}});
		readElementTexts(n, d, extras);
	}
	for (const QDomElement &strip :
			McpProject::all(root, QStringLiteral("terminal_strip"))) {
		const QDomElement data = strip.firstChildElement("terminal_strip_data");
		if (data.isNull()) continue;
		QMap<QString, QString> info;
		for (const QDomElement &i :
				McpProject::all(data, QStringLiteral("information")))
			info[i.attribute("name")] = McpProject::text(i);
		extras.strips[data.attribute("uuid")] = {
				{"installation", info.value("installation")},
				{"location", info.value("location")},
				{"name", info.value("name")},
				{"terminals",
						McpProject::all(strip, QStringLiteral("real_terminal"))
								.size()}};
	}
	return extras;
}

// ----------------------------------------------------------------- comparing

/**
	Whether uuids can tell things apart: each has one, and no two on a side
	the same. Copies of a symbol keep the uuids of its texts, so a project
	can hold one twenty times.
*/
bool usable(const QStringList &a, const QStringList &b)
{
	if (a.isEmpty() && b.isEmpty()) return false;
	for (const QStringList *side : {&a, &b})
		if (side->contains(QString()) ||
				QSet<QString>(side->begin(), side->end()).size() !=
						side->size())
			return false;
	return true;
}

/// [before, after] of each field that differs
Json changedFields(const Json &a, const Json &b)
{
	Json changed;
	for (auto it = a.begin(); it != a.end(); ++it)
		if (it.value() != b[it.key()])
			changed[it.key()] = QJsonArray{it.value(), b[it.key()]};
	return changed;
}

/// Keys of @p a that are not in @p b, sorted
template <typename Value>
QStringList without(const Ordered<Value> &a, const Ordered<Value> &b)
{
	QStringList keys;
	for (const QString &key : a.keys())
		if (!b.contains(key)) keys << key;
	return sorted(keys);
}

Json compare(const Ordered<Json> &a, const Ordered<Json> &b,
		const std::function<QJsonValue(const QString &)> &label)
{
	QJsonArray added, removed, changed;
	for (const QString &key : sorted(a.keys())) {
		if (!b.contains(key)) continue;
		const Json fields = changedFields(a.value(key), b.value(key));
		if (!fields.isEmpty() && changed.size() < kListed)
			changed << Json{{"item", label(key)}, {"changed", fields}};
	}
	for (const QString &key : without(b, a).mid(0, kListed))
		added << label(key);
	for (const QString &key : without(a, b).mid(0, kListed))
		removed << label(key);
	return {{"before", a.size()}, {"after", b.size()}, {"added", added},
			{"removed", removed}, {"changed", changed}};
}

/**
	By uuid when every item on both sides has one; then a move is a change
	to that item. The first save by a current QElectroTech gives the items
	of an older file their uuids, so a mixed pair is compared by place.
*/
Json compareItems(const QList<Item> &a, const QList<Item> &b, bool in_symbols)
{
	// The uuid of a text is its own only within its symbol
	auto id = [in_symbols](const Item &i) {
		const QString symbol = i.label["element"].toString();
		if (!in_symbols) return i.uuid;
		return symbol.isEmpty() || i.uuid.isEmpty()
					   ? QString()
					   : symbol + QLatin1Char('\n') + i.uuid;
	};
	QStringList a_ids, b_ids;
	for (const Item &i : a) a_ids << id(i);
	for (const Item &i : b) b_ids << id(i);
	const bool by_uuid = usable(a_ids, b_ids);

	Ordered<Json> sides[2];
	QHash<QString, Json> labels;
	for (int side = 0; side < 2; ++side)
		for (const Item &i : side ? b : a) {
			const QString key = by_uuid ? id(i) : i.key;
			Json label = i.label;
			if (in_symbols) label.remove("folio");
			sides[side][key] =
					by_uuid && !in_symbols ? merged(label, i.value) : i.value;
			if (by_uuid) label["uuid"] = i.uuid;
			labels[key] = label;
		}
	Json out = compare(sides[0], sides[1],
			[&labels](const QString &key) { return labels.value(key); });
	out["keyed_by"] = by_uuid ? "uuid" : "position";
	return out;
}

/// By uuid, a folio that moved is listed once and not as every one after it
Json compareFolios(const Extras &a, const Extras &b)
{
	QStringList a_ids, b_ids;
	for (const auto &folio : a.folios) a_ids << folio.first;
	for (const auto &folio : b.folios) b_ids << folio.first;
	const bool by_uuid = usable(a_ids, b_ids);
	QJsonArray changed, added, removed, reordered;
	for (int i = 0; i < b.folios.size(); ++i) {
		const auto &[uuid, fields] = b.folios[i];
		const int was = by_uuid               ? int(a_ids.indexOf(uuid))
						: i < a.folios.size() ? i
											  : -1;
		if (was < 0) {
			added << Json{{"folio", i + 1}, {"uuid", uuid},
					{"title", fields["title"]}};
			continue;
		}
		const Json differs = changedFields(a.folios[was].second, fields);
		if (!differs.isEmpty()) {
			Json entry{{"folio", i + 1}, {"changed", differs}};
			if (by_uuid) entry["uuid"] = uuid;
			changed << entry;
		}
		if (was != i)
			reordered << Json{{"uuid", uuid}, {"title", fields["title"]},
					{"from", was + 1}, {"to", i + 1}};
	}
	Json out{{"before", a.folios.size()}, {"after", b.folios.size()},
			{"keyed_by", by_uuid ? "uuid" : "position"},
			{"changed", firstOf(changed, kListed)}};
	if (by_uuid) {
		for (int i = 0; i < a.folios.size(); ++i)
			if (!b_ids.contains(a_ids[i]))
				removed << Json{{"folio", i + 1}, {"uuid", a_ids[i]},
						{"title", a.folios[i].second["title"]}};
		out["added"] = firstOf(added, kListed);
		out["removed"] = firstOf(removed, kListed);
		out["reordered"] = firstOf(reordered, kListed);
	} else if (a.folios.size() != b.folios.size() && !changed.isEmpty()) {
		out["note"] = "the folio count changed, so changes listed here may be "
					  "later folios shifting position rather than edits";
	}
	return out;
}

/// Equal for two elements that say the same, however they are written
QString canonical(const QDomNode &node)
{
	if (node.isText()) return node.nodeValue().trimmed().toHtmlEscaped();
	if (!node.isElement()) return QString();
	QStringList attributes;
	const QDomNamedNodeMap map = node.attributes();
	for (int i = 0; i < map.count(); ++i)
		attributes << map.item(i).nodeName() + "=\"" +
							  map.item(i).nodeValue().toHtmlEscaped() + '"';
	attributes.sort();
	QString text = '<' + node.nodeName() + ' ' + attributes.join(' ') + '>';
	for (QDomNode c = node.firstChild(); !c.isNull(); c = c.nextSibling())
		text += canonical(c);
	return text + QLatin1String("</>");
}

Json compareTemplates(const QDomElement &before, const QDomElement &after)
{
	Ordered<QString> sides[2];
	for (int side = 0; side < 2; ++side)
		for (const QDomElement &t : at(side ? after : before,
					 QStringLiteral("titleblocktemplates/titleblocktemplate")))
			sides[side][t.attribute("name")] = canonical(t);
	QStringList changed;
	for (const QString &name : sides[0].keys())
		if (sides[1].contains(name) &&
				sides[0].value(name) != sides[1].value(name))
			changed << name;
	return {{"added", QJsonArray::fromStringList(without(sides[1], sides[0]))},
			{"removed",
					QJsonArray::fromStringList(without(sides[0], sides[1]))},
			{"changed", QJsonArray::fromStringList(sorted(changed))}};
}

Json compareSymbols(const QDomElement &before, const QDomElement &after)
{
	Ordered<Json> sides[2];
	for (int side = 0; side < 2; ++side) {
		int folio = 0;
		for (const QDomElement &d : McpProject::all(
					 side ? after : before, QStringLiteral("diagram"))) {
			++folio;
			for (const QDomElement &e :
					McpProject::all(d, QStringLiteral("element"))) {
				Json row = elementRow(folio, e);
				// In quarter turns, and about the symbol's own axes:
				// the only trace a rotation or a mirror leaves
				row["orientation"] = e.attribute("orientation", "0");
				row["mirror"] = e.attribute("mirror");
				const QString uuid = row["uuid"].toString();
				sides[side][uuid.isEmpty()
									? QStringLiteral("%1:%2,%3:%4")
											  .arg(folio)
											  .arg(row["x"].toString(),
													  row["y"].toString(),
													  row["name"].toString())
									: uuid] = row;
			}
		}
	}
	// QElectroTech drops empty fields when it saves
	auto filled = [](const Json &info) {
		Json out;
		for (auto it = info.begin(); it != info.end(); ++it)
			if (!it.value().toString().isEmpty()) out[it.key()] = it.value();
		return out;
	};
	QJsonArray moved, rotated, mirrored, relabelled, info_changed;
	QList<QPair<double, double>> deltas;
	int moved_count = 0;
	for (const QString &key : sides[0].keys()) {
		if (!sides[1].contains(key)) continue;
		const Json a = sides[0].value(key), b = sides[1].value(key);
		const Json who{{"uuid", key}, {"name", a["name"]}};
		const Json where = merged(who, {{"folio", a["folio"]}});
		auto note = [&](QJsonArray &list, const char *field) {
			const QLatin1String name(field);
			if (a[name] != b[name] && list.size() < kListed)
				list << merged(where, {{name, QJsonArray{a[name], b[name]}}});
		};
		note(rotated, "orientation");
		note(mirrored, "mirror");
		if (a["x"] != b["x"] || a["y"] != b["y"]) {
			const double dx =
					b["x"].toString().toDouble() - a["x"].toString().toDouble();
			const double dy =
					b["y"].toString().toDouble() - a["y"].toString().toDouble();
			if (++moved_count <= 100)
				moved << merged(
						where, {{"from", QJsonArray{a["x"], a["y"]}},
									   {"to", QJsonArray{b["x"], b["y"]}},
									   {"delta", QJsonArray{dx, dy}}});
			deltas << qMakePair(dx, dy);
		}
		if (a["label"] != b["label"] && relabelled.size() < kListed)
			relabelled << merged(
					who, {{"from", a["label"]}, {"to", b["label"]}});
		const Json a_info = filled(a["info"].toObject());
		const Json b_info = filled(b["info"].toObject());
		if (a_info != b_info && info_changed.size() < kListed)
			info_changed << merged(who, {{"from", a_info}, {"to", b_info}});
	}
	std::sort(deltas.begin(), deltas.end());
	deltas.erase(std::unique(deltas.begin(), deltas.end()), deltas.end());
	QJsonArray distinct;
	for (const auto &[dx, dy] : std::as_const(deltas))
		distinct << QJsonArray{dx, dy};
	return {{"before", sides[0].size()}, {"after", sides[1].size()},
			{"added", QJsonArray::fromStringList(
							  without(sides[1], sides[0]).mid(0, kListed))},
			{"removed", QJsonArray::fromStringList(
								without(sides[0], sides[1]).mid(0, kListed))},
			{"moved", moved}, {"moved_count", moved_count},
			{"distinct_move_deltas", distinct}, {"relabelled", relabelled},
			{"info_changed", info_changed}, {"rotated", rotated},
			{"mirrored", mirrored}};
}

Json compareConductors(const QDomElement &before, const QDomElement &after)
{
	QList<Json> rows[2];
	QStringList ids[2];
	for (int side = 0; side < 2; ++side) {
		const QDomElement root = side ? after : before;
		const Definitions known = definitions(root);
		int folio = 0;
		for (const QDomElement &d :
				McpProject::all(root, QStringLiteral("diagram"))) {
			++folio;
			const QHash<QString, QString> names = terminalNames(d, known);
			for (const QDomElement &c : wires(d)) {
				Json row = conductorRow(folio, c, names);
				// A file leaves out what is at its default
				const QString color = c.attribute("color");
				const QString shown = c.attribute("displaytext");
				row["line_color"] = color.isEmpty() ? QStringLiteral("#000000")
													: color.toLower();
				row["displaytext"] =
						shown.isEmpty() ? QStringLiteral("1") : shown;
				rows[side] << row;
				ids[side] << row["uuid"].toString();
			}
		}
	}
	// A wire that was connected elsewhere is that wire, changed. Older files
	// have no uuids to see it by.
	const bool by_uuid = usable(ids[0], ids[1]);
	Ordered<Json> sides[2];
	for (int side = 0; side < 2; ++side)
		for (const Json &row : std::as_const(rows[side]))
			sides[side][row[by_uuid ? "uuid" : "key"].toString()] = row;

	QJsonArray changed;
	int changed_count = 0;
	for (const QString &id : sides[0].keys()) {
		if (!sides[1].contains(id)) continue;
		const Json a = sides[0].value(id), b = sides[1].value(id);
		Json fields = changedFields(a, b);
		fields.remove("folio");
		fields.remove("uuid");
		if (fields.contains("key")) fields["ends"] = fields.take("key");
		if (fields.isEmpty() || ++changed_count > 100) continue;
		Json entry{{"key", b["key"]}, {"changed", fields}};
		if (by_uuid) entry["uuid"] = id;
		changed << entry;
	}
	auto ends = [](const Ordered<Json> &a, const Ordered<Json> &b) {
		QStringList keys;
		for (const QString &id : without(a, b))
			keys << a.value(id)["key"].toString();
		return QJsonArray::fromStringList(sorted(keys).mid(0, kListed));
	};
	Json out{{"before", sides[0].size()}, {"after", sides[1].size()},
			{"keyed_by", by_uuid ? "uuid" : "ends"},
			{"added", ends(sides[1], sides[0])},
			{"removed", ends(sides[0], sides[1])}, {"changed", changed},
			{"changed_count", changed_count}};
	if (by_uuid) return out;
	QSet<QString> unstable;
	for (const Ordered<Json> &side : sides)
		for (const QString &id : side.keys())
			if (id.contains('#')) unstable << id;
	if (!unstable.isEmpty()) {
		out["unstable_keys"] = unstable.size();
		out["warning"] =
				"some conductors sit on elements with no persisted uuid, so "
				"they are keyed on folio-scoped terminal ids that "
				"QElectroTech renumbers on save; added/removed entries "
				"marked with # may be the same conductor, not a change";
	}
	return out;
}
} // namespace

namespace McpProject
{

QDomDocument read(const QString &path)
{
	QFile file(path);
	if (!QFileInfo(path).isFile())
		throw McpFailure{QStringLiteral("no such file: ") + path};
	if (!file.open(QIODevice::ReadOnly))
		throw McpFailure{QStringLiteral("%1 cannot be read: %2")
						.arg(path, file.errorString())};
	QString error;
	const QDomDocument document = parse(file.readAll(), &error);
	if (!error.isEmpty())
		throw McpFailure{QStringLiteral("%1 is not parseable XML: %2")
						.arg(QFileInfo(path).fileName(), error)};
	return document;
}

QJsonValue attribute(const QDomElement &e, const char *name)
{
	const QLatin1String key(name);
	return e.hasAttribute(key) ? QJsonValue(e.attribute(key)) : QJsonValue();
}

QString text(const QDomElement &e)
{
	QString found;
	for (QDomNode n = e.firstChild(); !n.isNull() && !n.isElement();
			n = n.nextSibling())
		if (n.isText()) found += n.nodeValue();
	return found;
}

QList<QDomElement> all(const QDomElement &e, const QString &tag)
{
	Elements found;
	// Not elementsByTagName(): a list that is searched anew at each step
	QDomElement at = e;
	while (!at.isNull()) {
		if (at.tagName() == tag) found << at;
		QDomElement next = at.firstChildElement();
		while (next.isNull() && at != e) {
			next = at.nextSiblingElement();
			if (next.isNull()) at = at.parentNode().toElement();
		}
		at = next;
	}
	return found;
}

/**
	Not the order of the file: Element::parseTerminal() sorts them top to
	bottom, then left to right. With the wrong order a wire goes to the
	other end of a coil and nothing complains.
*/
QPair<QList<QDomElement>, bool> terminalsInIndexOrder(const QDomElement &e)
{
	using Point = QPair<double, double>;
	QList<QPair<Point, QDomElement>> terminals;
	for (const QDomElement &t : all(e, QStringLiteral("terminal"))) {
		bool x_ok, y_ok;
		const double x = t.attribute("x", "0").toDouble(&x_ok);
		const double y = t.attribute("y", "0").toDouble(&y_ok);
		terminals << qMakePair(x_ok && y_ok ? Point(y, x) : Point(0, 0), t);
	}
	std::stable_sort(terminals.begin(), terminals.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	Elements ordered;
	bool ambiguous = false;
	for (int i = 0; i < terminals.size(); ++i) {
		ordered << terminals[i].second;
		if (i && terminals[i].first == terminals[i - 1].first) ambiguous = true;
	}
	return {ordered, ambiguous};
}

QJsonObject info(const QDomElement &root, const QString &path)
{
	QJsonArray folios;
	qint64 elements = 0, conductors = 0;
	for (const QDomElement &d : all(root, QStringLiteral("diagram"))) {
		const qint64 e = all(d, QStringLiteral("element")).size();
		const qint64 c = wires(d).size();
		elements += e;
		conductors += c;
		folios << Json{{"index", folios.size() + 1},
				{"uuid", d.attribute("uuid")}, {"title", d.attribute("title")},
				{"elements", e}, {"conductors", c}};
	}
	return {{"file", path}, {"title", root.attribute("title")},
			{"version", root.attribute("version")},
			{"folio_count", folios.size()}, {"element_count", elements},
			{"conductor_count", conductors}, {"folios", folios}};
}

QJsonObject elements(const QDomElement &root, const QJsonObject &arguments)
{
	const QString part = arguments["name_contains"].toString();
	QJsonArray rows;
	int folio = 0;
	for (const QDomElement &d : all(root, QStringLiteral("diagram"))) {
		++folio;
		if (arguments.contains("folio") && arguments["folio"] != folio)
			continue;
		for (const QDomElement &e : all(d, QStringLiteral("element"))) {
			const Json row = elementRow(folio, e);
			if (row["name"].toString().contains(part, Qt::CaseInsensitive))
				rows << row;
		}
	}
	return limited(rows, "elements", arguments, 200);
}

QJsonObject items(const QDomElement &root, const QJsonObject &arguments)
{
	const QString kind = arguments["kind"].toString();
	if (arguments.contains("kind") && !kItemKinds.contains(kind))
		throw McpFailure{QStringLiteral("kind must be one of %1, not '%2'")
						.arg(kItemKinds.join(", "), kind)};
	const Extras extras = extrasOf(root);
	// By folio, then by kind
	QMap<int, QJsonArray> folios;
	const QList<Item> *lists[] = {&extras.texts, &extras.shapes, &extras.images,
			&extras.tables, &extras.element_texts};
	for (int i = 0; i < kItemKinds.size(); ++i) {
		if (!kind.isEmpty() && kind != kItemKinds[i]) continue;
		for (const Item &found : *lists[i])
			folios[found.label["folio"].toInt()]
					<< merged(merged(found.label, found.value),
							   {{"kind", kItemKinds[i]}, {"uuid", found.uuid}});
	}
	QJsonArray rows;
	for (auto it = folios.cbegin(); it != folios.cend(); ++it)
		if (!arguments.contains("folio") || arguments["folio"] == it.key())
			for (const QJsonValue &row : it.value()) rows << row;
	return limited(rows, "items", arguments, 500);
}

QJsonObject conductors(const QDomElement &root, const QJsonObject &arguments)
{
	const QString name = arguments["attribute"].toString();
	const Definitions known = definitions(root);
	QJsonArray rows;
	int folio = 0;
	for (const QDomElement &d : all(root, QStringLiteral("diagram"))) {
		++folio;
		if (arguments.contains("folio") && arguments["folio"] != folio)
			continue;
		const QHash<QString, QString> names = terminalNames(d, known);
		for (const QDomElement &c : wires(d)) {
			Json row = conductorRow(folio, c, names);
			if (arguments.contains("attribute")) {
				const QString value = c.attribute(name);
				if (arguments["non_empty"].toBool() &&
						value.trimmed().isEmpty())
					continue;
				row["value"] = value;
			}
			rows << row;
		}
	}
	return limited(rows, "conductors", arguments, 200);
}

QJsonObject diff(const QDomElement &before, const QDomElement &after)
{
	const Extras a = extrasOf(before), b = extrasOf(after);
	Json title;
	if (before.attribute("title") != after.attribute("title"))
		title["title"] =
				QJsonArray{before.attribute("title"), after.attribute("title")};
	return {{"elements", compareSymbols(before, after)},
			{"conductors", compareConductors(before, after)},
			{"project", Json{{"changed", title}}},
			{"folios", compareFolios(a, b)},
			{"title_block_templates", compareTemplates(before, after)},
			{"texts", compareItems(a.texts, b.texts, false)},
			{"shapes", compareItems(a.shapes, b.shapes, false)},
			{"images", compareItems(a.images, b.images, false)},
			{"tables", compareItems(a.tables, b.tables, false)},
			{"element_texts",
					compareItems(a.element_texts, b.element_texts, true)},
			{"terminal_strips",
					compare(a.strips, b.strips, [&](const QString &uuid) {
						const Json strip = (b.strips.contains(uuid) ? b : a)
												   .strips.value(uuid);
						return QJsonValue((strip["installation"].toString() +
										   ' ' + strip["location"].toString() +
										   ' ' + strip["name"].toString())
										.trimmed());
					})}};
}

QJsonObject elementInfo(const QDomElement &root, const QString &path)
{
	Json names, parts;
	for (const QDomElement &n : all(root, QStringLiteral("name")))
		names[n.attribute("lang", "null")] = text(n);
	const auto [ordered, ambiguous] = terminalsInIndexOrder(root);
	QJsonArray terminals, part_list;
	for (const QDomElement &t : ordered)
		terminals << Json{{"index", terminals.size()}, {"x", attribute(t, "x")},
				{"y", attribute(t, "y")},
				{"orientation", attribute(t, "orientation")},
				{"name", t.attribute("name")}, {"type", t.attribute("type")},
				{"uuid", t.attribute("uuid")}};
	QStringList fields;
	for (const QDomElement &i : all(root, QStringLiteral("info_name")))
		fields << text(i).trimmed();
	fields.removeAll(QString());
	fields.removeDuplicates();
	for (QDomElement c =
					root.firstChildElement("description").firstChildElement();
			!c.isNull(); c = c.nextSiblingElement()) {
		parts[c.tagName()] = parts[c.tagName()].toInt() + 1;
		// Parts saved before they had a uuid have none
		if (c.tagName() != QLatin1String("terminal"))
			part_list << Json{
					{"type", c.tagName()}, {"uuid", c.attribute("uuid")}};
	}
	return {{"file", path}, {"type", root.attribute("type")},
			{"link_type", root.attribute("link_type")},
			{"width", attribute(root, "width")},
			{"height", attribute(root, "height")}, {"names", names},
			{"terminal_count", terminals.size()}, {"terminals", terminals},
			{"terminal_order",
					QStringLiteral("index order: top to bottom then left to "
								   "right, not the file's order") +
							(ambiguous ? QStringLiteral(
												 "; two terminals share a "
												 "point, so their relative "
												 "index is undefined")
									   : QString())},
			{"info_fields", QJsonArray::fromStringList(sorted(fields))},
			{"parts", parts}, {"part_list", part_list}};
}

QJsonObject scan(const QJsonObject &arguments,
		const std::function<bool(const QString &)> &leads_out,
		const std::function<QDomDocument(const QString &)> &open)
{
	const QString folder = arguments["directory"].toString();
	if (!QFileInfo(folder).isDir())
		throw McpFailure{QStringLiteral("not a directory: ") + folder};
	const QString tag = arguments["tag"].toString("conductor");
	const QString name = arguments["attribute"].toString("cable");
	const qint64 most_zipped = arguments["max_qetz"].toInteger(20);

	QList<QStringList> files; // in parts: a folder before what sorts after it
	QDirIterator it(folder, {"*.qet", "*.qetz", "*.qetdb"},
			QDir::Files | QDir::Hidden,
			arguments["recursive"].toBool(true)
					? QDirIterator::Subdirectories
					: QDirIterator::NoIteratorFlags);
	while (it.hasNext())
		files << QDir(folder).relativeFilePath(it.next()).split('/');
	std::sort(files.begin(), files.end());

	qint64 total = 0, filled = 0, zipped = 0;
	QJsonArray per_file, unreadable, skipped;
	Ordered<int> values;
	for (const QStringList &parts : std::as_const(files)) {
		const QString path = QDir(folder).filePath(parts.join('/'));
		if (leads_out(path)) {
			unreadable << Json{{"file", parts.last()},
					{"error", "a link that leads out of the workspace"}};
			continue;
		}
		if (!parts.last().endsWith(
					QLatin1String(".qet"), Qt::CaseInsensitive) &&
				++zipped > most_zipped) {
			skipped << parts.last();
			continue;
		}
		QDomDocument document;
		try {
			document = open(path);
		} catch (const McpFailure &failure) {
			unreadable << Json{{"file", parts.last()}, {"error", failure.text}};
			continue;
		}
		qint64 here = 0;
		Elements found = all(document.documentElement(), tag);
		// A folio's numbering rule is a <conductor> too, and no wire
		if (tag == QLatin1String("conductor"))
			found.removeIf([](const QDomElement &e) {
				return e.parentNode().nodeName() != QLatin1String("conductors");
			});
		for (const QDomElement &e : std::as_const(found)) {
			const QString value = e.attribute(name).trimmed();
			if (value.isEmpty()) continue;
			++here;
			++values[value];
		}
		total += found.size();
		filled += here;
		per_file << Json{{"file", parts.last()}, {tag, found.size()},
				{"non_empty", here}};
	}
	QStringList common = values.keys();
	std::stable_sort(common.begin(), common.end(),
			[&values](const QString &a, const QString &b) {
				return values.value(a) > values.value(b);
			});
	QJsonArray distinct;
	for (const QString &value : common.mid(0, 25))
		distinct << QJsonArray{value, values.value(value)};
	Json out{{"directory", folder}, {"files", files.size()},
			{"unreadable", unreadable}, {"tag", tag}, {"attribute", name},
			{"total", total}, {"non_empty", filled},
			{"distinct_values", distinct}, {"per_file", per_file}};
	if (!skipped.isEmpty()) {
		out["skipped_qetz"] = skipped;
		out["note"] = QStringLiteral(
				"only the first %1 .qetz and .qetdb were read (max_qetz)")
							  .arg(most_zipped);
	}
	return out;
}

} // namespace McpProject
