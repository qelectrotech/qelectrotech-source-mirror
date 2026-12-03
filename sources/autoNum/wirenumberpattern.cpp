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
#include "../diagram.h"
#include "../diagramcontext.h"
#include "../diagramposition.h"
#include "../qet.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetproject.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QUndoCommand>
#include <algorithm>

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

QString folioText(Diagram *folio)
{
	const QString text =
		folio->border_and_titleblock.finalfolio().trimmed();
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

	/// A regular expression matching every text @p pattern can give
QRegularExpression matcherOf(const QString &pattern)
{
	QString re = QStringLiteral("^");
	int last = 0;
	auto it = tokenRe().globalMatch(pattern);
	while (it.hasNext()) {
		const auto m = it.next();
		re += QRegularExpression::escape(
			pattern.mid(last, m.capturedStart() - last));
		re += m.captured(1) == QLatin1String("n")
			? QStringLiteral("(?:[0-9]+|[A-Za-z]+)")
			: QStringLiteral(".*?");
		last = m.capturedEnd();
	}
	re += QRegularExpression::escape(pattern.mid(last));
	re += QStringLiteral("$");
	return QRegularExpression(re);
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
					option.isEmpty() ? 1 : option.toInt(),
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
		if (name == QLatin1String("n"))
			counter = true;
	}
	if (!counter)
		return QCoreApplication::translate(
			"WireNumberPattern",
			"The pattern needs the counter {n}");
	return QString();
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
	yet. In fixed mode only their potentials are numbered; empty numbers
	every potential without a number.
*/
WireNumberPattern::Plan WireNumberPattern::plan(
		QETProject *project, const Settings &s,
		const QList<Conductor *> &drawn)
{
	Plan result;
	if (!project || !problem(s.pattern).isEmpty())
		return result;
	const QList<Diagram *> folios = project->diagrams();
	project->buildFolios(folios);
	const QRegularExpression matcher = matcherOf(s.pattern);
	static const QRegularExpression auto_like(
		QStringLiteral("^[0-9]+(?:[.:/-][0-9]+)*$"));
	const QSet<Conductor *> drawn_set(drawn.begin(), drawn.end());

	struct Potential {
		QList<Conductor *> wires;
		Diagram *folio = nullptr;
		QPointF start;
		QString text;
		bool keep = false;
	};
	QList<Potential> potentials;
	QSet<Conductor *> seen;
	for (Diagram *folio : folios) {
		QList<Conductor *> wires = folio->conductors();
		for (Conductor *wire : drawn)
			if (!wires.contains(wire) && folioOf(wire) == folio)
				wires << wire;
		std::sort(wires.begin(), wires.end(),
			  [&s](Conductor *a, Conductor *b) {
			return before(startOf(a, s.order), startOf(b, s.order),
				      s.order);
		});
		for (Conductor *wire : std::as_const(wires)) {
			if (seen.contains(wire))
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
			bool frozen = false;
			bool touched = drawn_set.isEmpty()
				|| s.mode == Mode::Recalculate;
				//"_" is what a new wire carries before anything
				//numbers it
			for (Conductor *w : std::as_const(p.wires)) {
				const QString text =
					w->properties().text.trimmed();
				if (p.text.isEmpty()
				    && text != QLatin1String("_"))
					p.text = text;
				if (w->isFreezeLabel())
					frozen = true;
				if (drawn_set.contains(w))
					touched = true;
			}
			if (!touched || frozen)
				p.keep = true;
			else if (s.mode == Mode::Fixed)
				p.keep = !p.text.isEmpty();
				//Recalculate: a number the pattern gives, or
				//one of digits and separators only (given
				//before by another pattern), is numbered anew;
				//a name typed by hand stays (L1, +24V, PE)
			else
				p.keep = !p.text.isEmpty()
					&& !matcher.match(p.text).hasMatch()
					&& !auto_like.match(p.text).hasMatch();
			potentials << p;
		}
	}
	result.potentials = int(potentials.size());

	QSet<QString> used;
	for (const Potential &p : std::as_const(potentials))
		if (p.keep && !p.text.isEmpty())
			used.insert(p.text);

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
		const QString location = stripped(
			folio->border_and_titleblock.locmach(),
			QLatin1Char('+'));
		const QString key = s.scope == Scope::Location
			? location : QString();
		const int base = s.scope == Scope::Folio
			? s.start : next_base.value(key, s.start);
		int n = base;
		for (int k = i ; k < end ; ++k) {
			const Potential &p = potentials.at(k);
			if (p.keep) {
				++result.kept;
				continue;
			}
			const DiagramPosition pos =
				folio->convertPosition(p.start);
			Context c;
			c.page = folioText(folio);
			if (pos.number())
				c.column = QString::number(pos.number());
			c.row = pos.letter();
			c.location = location;
			c.plant = stripped(
				folio->border_and_titleblock.plant(),
				QLatin1Char('='));
			QString text;
				//Skip the numbers other wires keep
			for (int guard = 0 ; guard < 100000 ; ++guard) {
				text = format(s.pattern, c, n++);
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
