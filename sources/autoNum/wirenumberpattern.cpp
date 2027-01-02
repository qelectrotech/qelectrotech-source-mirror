/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wirenumberpattern.h"

#include "../QPropertyUndoCommand/qpropertyundocommand.h"
#include "../bordertitleblock.h"
#include "../diagram.h"
#include "../diagramcontext.h"
#include "../diagramposition.h"
#include "../qet.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetproject.h"
#include "../utils/qetsettings.h"

#include <QCoreApplication>
#include <QDomElement>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QUndoCommand>
#include <algorithm>
#include <limits>

namespace {

const QString key_active  = QStringLiteral("wire_number_pattern_active");
const QString key_pattern = QStringLiteral("wire_number_pattern");
const QString key_scope   = QStringLiteral("wire_number_pattern_scope");
const QString key_reserve = QStringLiteral("wire_number_pattern_reserve");
const QString key_order   = QStringLiteral("wire_number_pattern_order");
const QString key_mode    = QStringLiteral("wire_number_pattern_mode");
const QString key_start   = QStringLiteral("wire_number_pattern_start");

QStringList keys()
{
	return {key_active, key_pattern, key_scope, key_reserve,
		key_order, key_mode, key_start};
}

	/// {name} or {name:option}
const QRegularExpression &tokenRe()
{
	static const QRegularExpression re(QStringLiteral(
		"\\{([A-Za-z]+)(?::([0-9]+|[Aa]))?\\}"));
	return re;
}

bool isField(const QString &name)
{
	static const QStringList fields{
		QStringLiteral("page"), QStringLiteral("column"),
		QStringLiteral("row"), QStringLiteral("location"),
		QStringLiteral("plant"), QStringLiteral("n")};
	return fields.contains(name);
}

QString scopeName(WireNumberPattern::Scope scope)
{
	switch (scope) {
		case WireNumberPattern::Scope::Location:
			return QStringLiteral("location");
		case WireNumberPattern::Scope::Project:
			return QStringLiteral("project");
		case WireNumberPattern::Scope::Folio:
			break;
	}
	return QStringLiteral("folio");
}

	/// Where a wire starts on its folio: the left, then the upper, of its
	/// ends by columns; the upper, then the left, by rows
QPointF startOf(const Conductor *wire, WireNumberPattern::Order order)
{
	const QPointF a = wire->terminal1 ? wire->terminal1->dockConductor()
					  : QPointF();
	const QPointF b = wire->terminal2 ? wire->terminal2->dockConductor()
					  : QPointF();
	const bool a_first = order == WireNumberPattern::Order::Rows
		? (a.y() < b.y() || (a.y() == b.y() && a.x() <= b.x()))
		: (a.x() < b.x() || (a.x() == b.x() && a.y() <= b.y()));
	return a_first ? a : b;
}

bool before(const QPointF &a, const QPointF &b,
	    WireNumberPattern::Order order)
{
	if (order == WireNumberPattern::Order::Rows) {
		if (a.y() != b.y())
			return a.y() < b.y();
		return a.x() < b.x();
	}
	if (a.x() != b.x())
		return a.x() < b.x();
	return a.y() < b.y();
}

	/// The folio of @p wire; a wire just drawn is not on it yet, its
	/// terminals are
Diagram *folioOf(const Conductor *wire)
{
	if (Diagram *folio = wire->diagram())
		return folio;
	for (const Terminal *terminal : {wire->terminal1, wire->terminal2}) {
		if (!terminal)
			continue;
		if (auto *folio = dynamic_cast<Diagram *>(terminal->scene()))
			return folio;
	}
	return nullptr;
}

	/// The folio number of @p folio: its "folio" field up to a "/", so
	/// that "%id/%total" gives 1, not 1/3; its position when empty
QString folioText(Diagram *folio)
{
	QString text = folio->border_and_titleblock.finalfolio();
	const int slash = int(text.indexOf(QLatin1Char('/')));
	if (slash >= 0)
		text.truncate(slash);
	text = text.trimmed();
	if (text.isEmpty())
		return QString::number(folio->folioIndex() + 1);
	return text;
}

QString stripped(QString text, QChar prefix)
{
	text = text.trimmed();
	while (text.startsWith(prefix))
		text.remove(0, 1);
	return text.trimmed();
}

QString locationOf(Diagram *folio)
{
	return stripped(folio->border_and_titleblock.locmach(),
			QLatin1Char('+'));
}

	/// The widest counter: {n:9}
const int max_width = 9;

	/// The width @p option of {n:option} asks for, at most max_width
int widthOf(const QString &option)
{
	if (option.isEmpty())
		return 1;
	bool ok = false;
	const int width = option.toInt(&ok);
	return ok ? qBound(0, width, max_width) : max_width;
}

	/// The option of the first counter of @p pattern
QString counterOption(const QString &pattern)
{
	auto it = tokenRe().globalMatch(pattern);
	while (it.hasNext()) {
		const auto m = it.next();
		if (m.captured(1) == QLatin1String("n"))
			return m.captured(2);
	}
	return QString();
}

	/// The value of a counter written @p text with @p option: 12 for "12"
	/// or "L"; -1 when it does not fit in an int
qint64 counterValue(const QString &text, const QString &option)
{
	if (option.compare(QLatin1String("a"), Qt::CaseInsensitive) == 0) {
		qint64 n = 0;
		for (const QChar c : text) {
			n = n * 26 + (c.toUpper().unicode() - 'A' + 1);
			if (n > std::numeric_limits<int>::max())
				return -1;
		}
		return n;
	}
	bool ok = false;
	const int n = text.toInt(&ok);
	return ok ? n : -1;
}

	/// Every value a field can take on the folios of a plan
struct Values {
	QSet<QString> page, column, row, location, plant;
};

	/// A regular expression matching one of @p values
QString oneOf(const QSet<QString> &values)
{
	QStringList list(values.begin(), values.end());
		//The longest first: "10" before "1"
	std::sort(list.begin(), list.end(),
		  [](const QString &a, const QString &b) {
		return a.size() != b.size() ? a.size() > b.size() : a < b;
	});
	for (QString &value : list)
		value = QRegularExpression::escape(value);
	return QStringLiteral("(?:%1)").arg(list.join(QLatin1Char('|')));
}

	/// A regular expression matching every text @p pattern can give on
	/// folios whose fields take @p values; the first counter is captured
QRegularExpression matcherOf(const QString &pattern, const Values &values)
{
	QString re = QStringLiteral("^");
	bool counter = false;
	int last = 0;
	auto it = tokenRe().globalMatch(pattern);
	while (it.hasNext()) {
		const auto m = it.next();
		re += QRegularExpression::escape(
			pattern.mid(last, m.capturedStart() - last));
		last = m.capturedEnd();
		const QString name = m.captured(1);
		const QString option = m.captured(2);
		if (name == QLatin1String("n")) {
			QString digits;
			if (option == QLatin1String("A"))
				digits = QStringLiteral("[A-Z]+");
			else if (option == QLatin1String("a"))
				digits = QStringLiteral("[a-z]+");
			else if (widthOf(option) > 1)
				digits = QStringLiteral("[0-9]{%1,}")
						 .arg(widthOf(option));
			else
				digits = QStringLiteral("[0-9]+");
			re += counter ? QStringLiteral("(?:%1)").arg(digits)
				      : QStringLiteral("(%1)").arg(digits);
			counter = true;
		}
		else if (name == QLatin1String("page"))
			re += oneOf(values.page);
		else if (name == QLatin1String("column"))
			re += oneOf(values.column);
		else if (name == QLatin1String("row"))
			re += oneOf(values.row);
		else if (name == QLatin1String("location"))
			re += oneOf(values.location);
		else if (name == QLatin1String("plant"))
			re += oneOf(values.plant);
		else
			re += QRegularExpression::escape(m.captured(0));
	}
	re += QRegularExpression::escape(pattern.mid(last));
	re += QStringLiteral("$");
	return QRegularExpression(re);
}

WireNumberPattern::Context contextOf(Diagram *folio, const QPointF &start)
{
	WireNumberPattern::Context c;
	const DiagramPosition pos = folio->convertPosition(start);
	c.page = folioText(folio);
	if (pos.number())
		c.column = QString::number(pos.number());
	c.row = pos.letter();
	c.location = locationOf(folio);
	c.plant = stripped(folio->border_and_titleblock.plant(),
			   QLatin1Char('='));
	return c;
}

	/// What the fields of a pattern can stand for on @p folios
Values valuesOn(const QList<Diagram *> &folios)
{
	Values values;
	for (Diagram *folio : folios) {
		values.page.insert(folioText(folio));
		values.location.insert(locationOf(folio));
		values.plant.insert(stripped(
			folio->border_and_titleblock.plant(),
			QLatin1Char('=')));
		BorderTitleBlock &block = folio->border_and_titleblock;
		for (int c = 1 ; c <= block.columnsCount() ; ++c)
			values.column.insert(QString::number(c));
		for (int r = 1 ; r <= block.rowsCount() ; ++r)
			values.row.insert(block.rowLabel(r));
	}
	return values;
}

	/// The lowest number of a counter the pattern is taken to have given
int lowestOf(const WireNumberPattern::Settings &s)
{
	return QetSettings::renumberWiresBelowFirst()
		? qMin(s.start, 1) : s.start;
}

	/// The folios a plan for the wires @p drawn looks at: their own
	/// and, for a counter running over several folios, the folios
	/// before them that share it
QList<Diagram *> foliosToWalk(const QList<Diagram *> &folios,
			       const QList<Conductor *> &drawn,
			       WireNumberPattern::Scope scope)
{
	QSet<Diagram *> targets;
	for (Conductor *wire : drawn)
		if (Diagram *folio = folioOf(wire))
			targets.insert(folio);
	QSet<QString> locations;
	int last = -1;
	for (int i = 0 ; i < folios.size() ; ++i) {
		if (!targets.contains(folios.at(i)))
			continue;
		last = i;
		locations.insert(locationOf(folios.at(i)));
	}
	QList<Diagram *> walk;
	for (int i = 0 ; i <= last ; ++i) {
		Diagram *folio = folios.at(i);
		if (targets.contains(folio)
		    || scope == WireNumberPattern::Scope::Project
		    || (scope == WireNumberPattern::Scope::Location
			&& locations.contains(locationOf(folio))))
			walk << folio;
	}
	return walk;
}

void addText(QSet<QString> &used, const QString &text)
{
	const QString t = text.trimmed();
	if (!t.isEmpty() && t != QLatin1String("_"))
		used.insert(t);
}

	/// Add to @p used the wire texts of the folios of @p folios not in
	/// @p walked, without building a folio not built yet
void addTextsOfOtherFolios(QSet<QString> &used,
			   const QList<Diagram *> &folios,
			   const QList<Diagram *> &walked)
{
	const QSet<Diagram *> walked_set(walked.begin(), walked.end());
	for (Diagram *folio : folios) {
		if (walked_set.contains(folio))
			continue;
		if (folio->isLoaded()) {
			for (Conductor *wire : folio->conductors())
				if (wire->medium() == TerminalData::Electrical)
					addText(used, wire->properties().text);
			continue;
		}
		for (const QDomElement &xml : QET::findInDomElement(
			     folio->deferredXml(), QStringLiteral("conductors"),
			     QStringLiteral("conductor")))
			if (TerminalData::mediumFromString(xml.attribute(QStringLiteral("medium")))
			    == TerminalData::Electrical)
				addText(used, xml.attribute(QStringLiteral("num")));
	}
}

}

bool WireNumberPattern::Settings::operator==(const Settings &other) const
{
	return active == other.active && pattern == other.pattern
		&& scope == other.scope && reserve == other.reserve
		&& order == other.order && mode == other.mode
		&& start == other.start;
}

/**
	@brief WireNumberPattern::letters
	@return "A", "B" ... "Z", "AA" for 1, 2 ... 26, 27; empty for 0
*/
QString WireNumberPattern::letters(int n)
{
	QString out;
	while (n > 0) {
		--n;
		out.prepend(QChar('A' + n % 26));
		n /= 26;
	}
	return out;
}

/**
	@brief WireNumberPattern::format
	@return @p pattern with its fields replaced by @p context and the
	counter @p n. An unknown field is written as it is.
*/
QString WireNumberPattern::format(const QString &pattern,
				  const Context &context, int n)
{
	QString out;
	int last = 0;
	auto it = tokenRe().globalMatch(pattern);
	while (it.hasNext()) {
		const auto m = it.next();
		out += pattern.mid(last, m.capturedStart() - last);
		last = m.capturedEnd();
		const QString name = m.captured(1);
		const QString option = m.captured(2);
		if (name == QLatin1String("page"))
			out += context.page;
		else if (name == QLatin1String("column"))
			out += context.column;
		else if (name == QLatin1String("row"))
			out += context.row;
		else if (name == QLatin1String("location"))
			out += context.location;
		else if (name == QLatin1String("plant"))
			out += context.plant;
		else if (name == QLatin1String("n")) {
			if (option == QLatin1String("A"))
				out += letters(n);
			else if (option == QLatin1String("a"))
				out += letters(n).toLower();
			else
				out += QStringLiteral("%1").arg(
					n,
					widthOf(option),
					10, QLatin1Char('0'));
		}
		else
			out += m.captured(0);
	}
	out += pattern.mid(last);
	return out;
}

/**
	@brief WireNumberPattern::problem
	@return what is wrong with @p pattern (an unknown field, no counter),
	empty if nothing
*/
QString WireNumberPattern::problem(const QString &pattern)
{
	bool counter = false;
	auto it = tokenRe().globalMatch(pattern);
	while (it.hasNext()) {
		const auto m = it.next();
		const QString name = m.captured(1);
		if (!isField(name))
			return QCoreApplication::translate(
				"WireNumberPattern", "Unknown field %1")
					.arg(m.captured(0));
		if (name == QLatin1String("n")) {
			counter = true;
			const QString option = m.captured(2);
			bool ok = true;
			if (!option.isEmpty() && option.at(0).isDigit()
			    && (option.toInt(&ok) > max_width || !ok))
				return QCoreApplication::translate(
					"WireNumberPattern",
					"%1 is too wide: %2 digits at most")
						.arg(m.captured(0))
						.arg(max_width);
		}
	}
	if (!counter)
		return QCoreApplication::translate(
			"WireNumberPattern",
			"The pattern needs the counter {n}");
	return QString();
}

/**
	@brief WireNumberPattern::counterStandsAlone
	@return true if @p pattern has no fixed text, only fields: the
	numbers it gives may then look like names typed by hand (PE for
	{n:A}, 230 for {n} when the plant is empty), which recalculate numbers
	anew
*/
bool WireNumberPattern::counterStandsAlone(const QString &pattern)
{
	QString rest = pattern;
	rest.remove(tokenRe());
	return rest.trimmed().isEmpty();
}

/**
	@brief WireNumberPattern::isKey
	@return true if @p key is a project property of these settings
*/
bool WireNumberPattern::isKey(const QString &key)
{
	return keys().contains(key);
}

/**
	@brief WireNumberPattern::settings
	@return the settings stored in @p project, the defaults for what it
	does not store
*/
WireNumberPattern::Settings WireNumberPattern::settings(QETProject *project)
{
	Settings s;
	if (!project)
		return s;
	const DiagramContext p = project->projectProperties();
	if (p.contains(key_active))
		s.active = QET::infoFlagIsTrue(p.value(key_active).toString());
	const QString pattern = p.value(key_pattern).toString();
	if (!pattern.isEmpty())
		s.pattern = pattern;
	const QString scope = p.value(key_scope).toString();
	if (scope == QLatin1String("location"))
		s.scope = Scope::Location;
	else if (scope == QLatin1String("project"))
		s.scope = Scope::Project;
	if (p.contains(key_reserve))
		s.reserve = qMax(0, p.value(key_reserve).toString().toInt());
	if (p.value(key_order).toString() == QLatin1String("rows"))
		s.order = Order::Rows;
	if (p.value(key_mode).toString() == QLatin1String("recalculate"))
		s.mode = Mode::Recalculate;
	if (p.contains(key_start))
		s.start = qMax(0, p.value(key_start).toString().toInt());
	return s;
}

/**
	@brief WireNumberPattern::write
	Write @p s in @p p, the properties of a project; the default settings
	write nothing
*/
void WireNumberPattern::write(DiagramContext &p, const Settings &s)
{
	for (const QString &key : keys())
		p.remove(key);
	if (s != Settings()) {
		p.addValue(key_active, s.active ? QStringLiteral("true")
						: QStringLiteral("false"));
		p.addValue(key_pattern, s.pattern);
		p.addValue(key_scope, scopeName(s.scope));
		p.addValue(key_reserve, QString::number(s.reserve));
		p.addValue(key_order, s.order == Order::Rows
				      ? QStringLiteral("rows")
				      : QStringLiteral("columns"));
		p.addValue(key_mode, s.mode == Mode::Recalculate
				     ? QStringLiteral("recalculate")
				     : QStringLiteral("fixed"));
		p.addValue(key_start, QString::number(s.start));
	}
}

/**
	@brief WireNumberPattern::oneCount
	@return the settings which number the new wires 1, 2, 3... through the
	whole project, and keep the numbers there are
*/
WireNumberPattern::Settings WireNumberPattern::oneCount()
{
	Settings s;
	s.active = true;
	s.pattern = QStringLiteral("{n}");
	s.scope = Scope::Project;
	return s;
}

/**
	@brief WireNumberPattern::setSettings
	Store @p s in @p project. The default settings store nothing, so a
	project that only had a look at them saves as before.
*/
void WireNumberPattern::setSettings(QETProject *project, const Settings &s)
{
	if (!project || project->isReadOnly())
		return;
	DiagramContext p = project->projectProperties();
	const DiagramContext old = p;
	write(p, s);
	if (p == old)
		return;
	project->setUnshownProjectProperties(p);
	project->setModified(true);
}

/**
	@brief WireNumberPattern::plan
	@return what numbering the wires of @p project by @p s would do,
	nothing changed yet.
	@param drawn : wires just drawn, which may not be on their folio
	yet. Only their potentials are numbered, in both modes, and only
	the folios their number depends on are looked at. Empty numbers
	the whole project: in fixed mode every potential without a number,
	in recalculate mode every potential too.
	@param leaving : wires still on their folio that go with the step
	being made. They get no number, and theirs is not given again.
*/
WireNumberPattern::Plan WireNumberPattern::plan(
		QETProject *project, const Settings &s,
		const QList<Conductor *> &drawn,
		const QList<Conductor *> &leaving)
{
	Plan result;
	if (!project || !problem(s.pattern).isEmpty())
		return result;
	const QSet<Conductor *> drawn_set(drawn.begin(), drawn.end());
	const QList<Diagram *> all = project->diagrams();
	const QList<Diagram *> folios = drawn_set.isEmpty()
		? all : foliosToWalk(all, drawn, s.scope);
	project->buildFolios(folios);

	struct Potential {
		QList<Conductor *> wires;
		Diagram *folio = nullptr;
		QPointF start;
		Context context;
		QString text;
		bool frozen = false;
		bool touched = false;
		bool keep = false;
	};
	QList<Potential> potentials;
		//Not walked, they join nothing any more
	QSet<Conductor *> seen(leaving.begin(), leaving.end());
	for (Diagram *folio : folios) {
		QList<Conductor *> wires = folio->conductors();
		for (Conductor *wire : drawn)
			if (!wires.contains(wire) && folioOf(wire) == folio)
				wires << wire;
			//The other wires of the step being made are not on the
			//folio yet, but hang on its terminals: their numbers
			//are taken
		if (!drawn_set.isEmpty())
			for (const Element *element : folio->elements())
				for (const Terminal *terminal : element->terminals())
					for (Conductor *wire : terminal->conductors())
						if (!wire->diagram() && !wires.contains(wire))
							wires << wire;
		std::sort(wires.begin(), wires.end(),
			  [&s](Conductor *a, Conductor *b) {
			return before(startOf(a, s.order), startOf(b, s.order),
				      s.order);
		});
		for (Conductor *wire : std::as_const(wires)) {
				//A pipe or a signal line has a designation, no number
			if (seen.contains(wire)
			    || wire->medium() != TerminalData::Electrical)
				continue;
			QSet<Conductor *> group =
				wire->relatedPotentialConductors(true);
			group.insert(wire);
			seen.unite(group);
			Potential p;
			p.wires = QList<Conductor *>(group.begin(),
						     group.end());
			p.folio = folio;
			p.start = startOf(wire, s.order);
			p.context = contextOf(folio, p.start);
			p.touched = drawn_set.isEmpty();
				//"_" is what a new wire carries before anything
				//numbers it
			for (Conductor *w : std::as_const(p.wires)) {
				const QString text =
					w->properties().text.trimmed();
				if (p.text.isEmpty()
				    && text != QLatin1String("_"))
					p.text = text;
				if (w->isFreezeLabel())
					p.frozen = true;
				if (drawn_set.contains(w))
					p.touched = true;
			}
			potentials << p;
		}
	}
	result.potentials = int(potentials.size());

		//Recalculate numbers anew what the pattern gave: a text it
		//can give on the folios of the project, with a counter from
		//the first number on. Anything else was typed by hand (L1,
		//+24V, PE) and stays.
	const bool recalculate = s.mode == Mode::Recalculate
		&& drawn_set.isEmpty();
		//With the setting, also what it gave from a lower first number;
		//0 is the name of a potential
	const int lowest = lowestOf(s);
	QRegularExpression matcher;
	const QString option = counterOption(s.pattern);
	if (recalculate) {
		Values values = valuesOn(folios);
			//A wire that starts outside the border has no column
			//and no row
		for (const Potential &p : std::as_const(potentials)) {
			values.column.insert(p.context.column);
			values.row.insert(p.context.row);
		}
		matcher = matcherOf(s.pattern, values);
	}

	for (Potential &p : potentials) {
		if (!p.touched || p.frozen)
			p.keep = true;
		else if (!recalculate)
			p.keep = !p.text.isEmpty();
		else if (p.text.isEmpty())
			p.keep = false;
		else {
			const auto m = matcher.match(p.text);
			p.keep = !m.hasMatch()
				|| counterValue(m.captured(1), option) < lowest;
		}
	}

	QSet<QString> used;
	for (const Potential &p : std::as_const(potentials))
		if (p.keep)
			addText(used, p.text);
	for (const Conductor *wire : leaving)
		if (wire->medium() == TerminalData::Electrical)
			addText(used, wire->properties().text);
	if (!drawn_set.isEmpty())
		addTextsOfOtherFolios(used, all, folios);

		//The first number of each folio: after the numbers of the
		//folios before it in its scope and their reserve
	QHash<QString, int> next_base;
	int i = 0;
	while (i < potentials.size()) {
		Diagram *folio = potentials.at(i).folio;
		int end = i;
		while (end < potentials.size()
		       && potentials.at(end).folio == folio)
			++end;
		const QString key = s.scope == Scope::Location
			? locationOf(folio) : QString();
		const int base = s.scope == Scope::Folio
			? s.start : next_base.value(key, s.start);
		int n = base;
		for (int k = i ; k < end ; ++k) {
			const Potential &p = potentials.at(k);
			if (p.keep) {
				++result.kept;
				continue;
			}
			QString text;
				//Skip the numbers other wires keep
			for (int guard = 0 ; guard < 100000 ; ++guard) {
				text = format(s.pattern, p.context, n++);
				if (!used.contains(text))
					break;
			}
			used.insert(text);
			if (text == p.text)
				continue;
			Change change;
			change.wires = p.wires;
			change.old_text = p.text;
			change.new_text = text;
			result.changes << change;
		}
		if (s.scope != Scope::Folio)
			next_base.insert(key,
					 qMax(n, base + (end - i)) + s.reserve);
		i = end;
	}
	return result;
}

std::function<bool (const QString &)> WireNumberPattern::givenTexts(
		QETProject *project, const Settings &s)
{
	if (!project || !problem(s.pattern).isEmpty())
		return [](const QString &) {return false;};
	Values values = valuesOn(project->diagrams());
		//A wire that starts outside the border
	values.column.insert(QString());
	values.row.insert(QString());
	return [matcher = matcherOf(s.pattern, values),
		option = counterOption(s.pattern),
		lowest = lowestOf(s)](const QString &text) {
		const auto m = matcher.match(text);
		return m.hasMatch()
			&& counterValue(m.captured(1), option) >= lowest;
	};
}

/**
	@brief WireNumberPattern::command
	@return one undo step that does @p plan, a child of @p parent if
	given; nullptr when the plan changes nothing
*/
QUndoCommand *WireNumberPattern::command(const Plan &plan,
					 QUndoCommand *parent)
{
	if (plan.changes.isEmpty())
		return nullptr;
	auto *macro = new QUndoCommand(
		QCoreApplication::translate("WireNumberPattern",
					    "Number wires by pattern"),
		parent);
	for (const Change &change : plan.changes) {
		for (Conductor *wire : change.wires) {
			const ConductorProperties old_p = wire->properties();
			ConductorProperties new_p = old_p;
			new_p.text = change.new_text;
				//The number is the pattern's, not a formula's
				//to work out again
			new_p.m_formula.clear();
			QVariant o, n;
			o.setValue(old_p);
			n.setValue(new_p);
			new QPropertyUndoCommand(wire, "properties", o, n,
						 macro);
		}
	}
	return macro;
}
