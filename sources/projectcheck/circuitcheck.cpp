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
#include "circuitcheck.h"

#include "../diagram.h"
#include "../duplicatelabels.h"
#include "../panel/panellayout.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetgraphicsitem/terminalelement.h"
#include "../qetinformation.h"
#include "../qetproject.h"

#include <QHash>
#include <QLocale>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <functional>

namespace {

using Finding = ProjectCheck::Finding;

QString labelOf(Element *e)
{
	return DuplicateLabels::displayedLabel(e).simplified();
}

QString shownOf(Element *e)
{
	const QString label = labelOf(e);
	return label.isEmpty() ? e->name() : label;
}

QString infoOf(Element *e, const QString &key)
{
	return e->elementInformations().value(key).toString().trimmed();
}

	/// a number written with a comma or a point
double numberOf(QString text)
{
	return text.replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
}

	/// a number at the start of @p text ("16", "16 A"), 0 when none
double leadingNumber(QString text)
{
	static const QRegularExpression re(QStringLiteral("^\\+?\\d+(?:[.,]\\d+)?"));
	const QRegularExpressionMatch m = re.match(text.trimmed());
	return m.hasMatch() ? numberOf(m.captured(0)) : 0;
}

QString fmt(double v, int digits = 3)
{
	return QLocale().toString(v, 'g', digits);
}

	/// the texts of a device a rating may be written in
QString describedOf(Element *e)
{
	return QStringList{infoOf(e, QETInformation::ELMT_DESCRIPTION),
					   infoOf(e, QETInformation::ELMT_DESIGNATION),
					   infoOf(e, QETInformation::ELMT_COMMENT),
					   infoOf(e, QETInformation::ELMT_MANUFACTURER_REF),
					   labelOf(e)}.join(QLatin1Char(' '));
}

	/// a part of a cabinet layout, not a symbol of the schematic
bool isPanelDevice(Element *e)
{
	return !e->elementInformations().value(QStringLiteral("panel_of")).toString().isEmpty();
}

	/// a strip terminal drawn as a plain symbol (no link type): named so,
	/// or kept in the collection's folder of terminals
bool isPlainTerminal(Element *e)
{
	static const QRegularExpression re(QStringLiteral(
		"^(klemme|klemmblock|reihenklemme|durchgangsklemme|terminal|terminal block|borne|borne continuit[ée])\\b"),
		QRegularExpression::CaseInsensitiveOption);
	return e->terminals().size() >= 2
		&& (e->name().trimmed().contains(re)
			|| e->location().toString().contains(QLatin1String("130_terminals_terminal_strips")));
}

	/// A finding about @p elements and @p wires; @p rule tells it from
	/// another finding about the same items (CheckSettings::findingId())
ProjectCheck::Finding finding(QETProject *project, const char *rule, const QString &text,
							  const QList<Element *> &elements,
							  const QList<Conductor *> &wires = {})
{
	Finding f;
	f.text = text;
	f.ids << QString::fromLatin1(rule);
	for (Element *e : elements)
		f.places << ProjectCheck::itemPlace(project, e, shownOf(e));
	for (Conductor *w : wires) {
		const QString number = w->properties().text.trimmed();
		f.places << ProjectCheck::itemPlace(project, w, number.isEmpty()
				? ProjectCheck::tr("Wire") : ProjectCheck::tr("Wire %1").arg(number));
	}
	return f;
}

/* ---- the potentials of the schematic --------------------------------- */

	/// Wires, junctions, folio reports and the two sides of a strip
	/// terminal make one potential (net); every other symbol is a device
class Nets
{
	public:
		explicit Nets(QETProject *project)
		{
			for (Diagram *d : project->diagrams()) {
				if (!PanelLayout::surfaces(d).isEmpty()) continue;
				for (Conductor *w : d->conductors()) {
						//A pipe or a signal line carries no potential
					if (w->medium() != TerminalData::Electrical) continue;
					unite(w->terminal1, w->terminal2);
					m_wires << w;
				}
				for (Element *e : d->elements()) {
					if (isPanelDevice(e)) continue;
					const ElementData data = e->elementData();
					if (data.m_type == ElementData::Thumbnail
						|| data.m_type == ElementData::ConductorDefinition)
						continue;
					const QList<Terminal *> own = e->terminals();
					if ((data.m_type & (ElementData::AllReport | ElementData::Junction
										| ElementData::Terminal))
						|| qobject_cast<TerminalElement *>(e)) {
						for (int i = 1 ; i < own.size() ; ++i) unite(own.first(), own.at(i));
						if (data.m_type & ElementData::AllReport) {
							for (Element *other : e->linkedElements())
								if (!own.isEmpty() && !other->terminals().isEmpty())
									unite(own.first(), other->terminals().first());
							if (e->linkedElements().isEmpty() && !own.isEmpty())
								m_open_reports << own.first();
						}
						continue;
					}
						// a strip terminal drawn with a plain symbol: its
						// terminals one above the other are one potential
					if (data.m_type == ElementData::Simple && isPlainTerminal(e)) {
						QMap<int, QList<Terminal *>> column;
						for (Terminal *t : own)
							column[qRound(e->mapFromScene(t->dockConductor()).x())] << t;
						for (const QList<Terminal *> &c : std::as_const(column))
							for (int i = 1 ; i < c.size() ; ++i) unite(c.first(), c.at(i));
						continue;
					}
					m_devices << qMakePair(d, e);
				}
			}
			for (Conductor *w : std::as_const(m_wires)) {
				const int n = of(w->terminal1);
				m_net_wires[n] << w;
				const ConductorProperties p = w->properties();
				for (const QString &name : {p.m_function, p.m_tension_protocol})
					if (!name.trimmed().isEmpty()) m_names[n] << name.trimmed();
			}
		}

		int of(Terminal *t)
		{
			if (!t) return -1;
			Terminal *r = root(t);
			auto it = m_id.find(r);
			if (it == m_id.end()) it = m_id.insert(r, m_count++);
			return it.value();
		}

		QList<QPair<Diagram *, Element *>> m_devices;
		QList<Conductor *> m_wires;
		QList<Terminal *> m_open_reports;  ///< of folio reports linked to none
		QHash<int, QList<Conductor *>> m_net_wires;
		QHash<int, QStringList> m_names;

	private:
		Terminal *root(Terminal *t)
		{
			Terminal *p = m_parent.value(t, t);
			if (p == t) return t;
			Terminal *r = root(p);
			m_parent.insert(t, r);
			return r;
		}
		void unite(Terminal *a, Terminal *b)
		{
			if (!a || !b) return;
			Terminal *ra = root(a), *rb = root(b);
			if (ra != rb) m_parent.insert(ra, rb);
		}
		QHash<Terminal *, Terminal *> m_parent;
		QHash<Terminal *, int> m_id;
		int m_count = 0;
};

/* ---- contacts and their terminals ------------------------------------ */

	/// two terminals of a device that a contact or a pole joins; kind 1
	/// make (NO), 2 break (NC), 0 not known; directed: a is the input
struct Pair { Terminal *a = nullptr; Terminal *b = nullptr; int kind = 0; bool main = false; bool directed = false; };

	/// the kind of a contact from its function digits (EN 50005,
	/// IEC 60947-1 annex L): 1-2 and 5-6 break, 3-4 and 7-8 make
int kindOfDigits(int f1, int f2)
{
	if ((f1 == 1 && f2 == 2) || (f1 == 5 && f2 == 6)) return 2;
	if ((f1 == 3 && f2 == 4) || (f1 == 7 && f2 == 8)) return 1;
	return 0;
}

	/// whether @p t is an output of its device: the even numbered
	/// terminals (1-2, 3-4, 5-6); without numbers the terminals at the
	/// bottom
bool isOutput(Terminal *t, const QList<Terminal *> &all)
{
	bool numbered = false;
	for (Terminal *o : all) {
		bool ok = false;
		o->name().trimmed().toInt(&ok);
		numbered |= ok;
	}
	if (numbered) {
		bool ok = false;
		const int n = t->name().trimmed().toInt(&ok);
		return ok && n % 2 == 0;
	}
	return t->orientation() == Qet::South;
}

QList<Pair> pairsOf(Element *e)
{
	const QList<Terminal *> ts = e->terminals();
	QList<Pair> out;
	static const QRegularExpression two(QStringLiteral("^(\\d)(\\d)$"));
	static const QRegularExpression one(QStringLiteral("^([1-8])$"));
		// "IN.1", "OUT.2": the number after the point
	auto nameOf = [](Terminal *t) { return t->name().trimmed().toUpper().section(QLatin1Char('.'), -1); };
		// where a terminal is in the symbol itself, whatever its rotation
	auto local = [e](Terminal *t) { return e->mapFromScene(t->dockConductor()); };

	if (ts.size() == 2) {
		Pair p;
		p.a = ts.at(0);
		p.b = ts.at(1);
		const QRegularExpressionMatch ma = two.match(nameOf(p.a)), mb = two.match(nameOf(p.b));
		const QRegularExpressionMatch sa = one.match(nameOf(p.a)), sb = one.match(nameOf(p.b));
		if (ma.hasMatch() && mb.hasMatch() && ma.captured(1) == mb.captured(1)) {
			int f1 = ma.captured(2).toInt(), f2 = mb.captured(2).toInt();
			if (f1 > f2) {std::swap(p.a, p.b); std::swap(f1, f2);}
			p.kind = kindOfDigits(f1, f2);
		} else if (sa.hasMatch() && sb.hasMatch()) {
			int a = sa.captured(1).toInt(), b = sb.captured(1).toInt();
			if (a > b) {std::swap(p.a, p.b); std::swap(a, b);}
			p.main = true;
			p.directed = a % 2 == 1 && b == a + 1;
		} else if (nameOf(p.a).isEmpty() && nameOf(p.b).isEmpty()) {
				// no names: the upper one is the input
			if (local(p.a).y() > local(p.b).y()) std::swap(p.a, p.b);
			p.directed = true;
		}
		out << p;
		return out;
	}

	QHash<QString, Terminal *> by_name;
	QList<Terminal *> neutral;
	for (Terminal *t : ts) {
		const QString n = nameOf(t);
		if (n == QLatin1String("N") || n == QLatin1String("N'") || n == QLatin1String("N1")
			|| n == QLatin1String("N2"))
			neutral << t;
		by_name.insert(n, t);
	}
		// auxiliary contacts: x1-x2, x3-x4, x5-x6, x7-x8; a changeover
		// x1-x2 and x1-x4
	for (int ord = 0 ; ord <= 9 ; ++ord)
		for (int f : {1, 3, 5, 7}) {
			Terminal *a = by_name.value(QStringLiteral("%1%2").arg(ord).arg(f));
			Terminal *b = by_name.value(QStringLiteral("%1%2").arg(ord).arg(f + 1));
			if (a && b) {
				Pair p; p.a = a; p.b = b; p.kind = kindOfDigits(f, f + 1);
				out << p;
			}
			if (f == 1 && a && !by_name.value(QStringLiteral("%1%2").arg(ord).arg(3))) {
				if (Terminal *c = by_name.value(QStringLiteral("%1%2").arg(ord).arg(4))) {
					Pair p; p.a = a; p.b = c; p.kind = 1;
					out << p;
				}
			}
		}
		// poles: 1-2, 3-4, 5-6, 7-8 and L1-T1, L2-T2, L3-T3
	for (int a = 1 ; a <= 7 ; a += 2) {
		Terminal *in = by_name.value(QString::number(a)), *o = by_name.value(QString::number(a + 1));
		if (in && o) {Pair p; p.a = in; p.b = o; p.main = true; p.directed = true; out << p;}
	}
	for (int k = 1 ; k <= 3 ; ++k) {
		Terminal *in = by_name.value(QStringLiteral("L%1").arg(k));
		Terminal *o = by_name.value(QStringLiteral("T%1").arg(k));
		if (in && o) {Pair p; p.a = in; p.b = o; p.main = true; p.directed = true; out << p;}
	}
	if (neutral.size() == 2) {Pair p; p.a = neutral.at(0); p.b = neutral.at(1); p.main = true; out << p;}

		// terminals left without a pair (no names, as most symbols of the
		// collection): one above the other in the symbol, the upper one
		// the input
	QSet<Terminal *> paired;
	for (const Pair &p : std::as_const(out)) paired << p.a << p.b;
	QMap<int, QList<Terminal *>> by_x;
	for (Terminal *t : ts)
		if (!paired.contains(t)) by_x[qRound(local(t).x())] << t;
	for (const QList<Terminal *> &column : std::as_const(by_x)) {
		if (column.size() != 2) continue;
		Pair p;
		p.a = column.at(0);
		p.b = column.at(1);
		if (local(p.a).y() > local(p.b).y()) std::swap(p.a, p.b);
		p.directed = true;
		out << p;
	}
	return out;
}

	/// the letter of the class of a device (IEC 81346-2): "-S3" S,
	/// "=A1+B2-K4" K
QChar letterOf(Element *e)
{
	QString label = labelOf(e);
	const int dash = int(label.lastIndexOf(QLatin1Char('-')));
	if (dash >= 0) label = label.mid(dash + 1);
	for (const QChar ch : label)
		if (ch.isLetter()) return ch.toUpper();
	return QChar();
}

	/// whether a symbol with two unnamed terminals is a break contact, by
	/// its name or its file in the collection
bool looksBreak(Element *e)
{
	const QString name = e->name().toLower();
	const QString path = e->location().toString().toLower();
	return name.contains(QStringLiteral("öffner")) || name.contains(QLatin1String(" nc"))
		|| name.contains(QLatin1String("(nc)")) || name.contains(QLatin1String("break"))
		|| path.endsWith(QLatin1String("_nf.elmt")) || path.endsWith(QLatin1String("_nc.elmt"));
}

bool looksMake(Element *e)
{
	const QString name = e->name().toLower();
	const QString path = e->location().toString().toLower();
	return name.contains(QStringLiteral("schließer")) || name.contains(QLatin1String("schliesser"))
		|| name.contains(QLatin1String(" no")) || name.contains(QLatin1String("(no)"))
		|| name.contains(QLatin1String("make")) || path.endsWith(QLatin1String("_no.elmt"))
		|| path.endsWith(QLatin1String("_na.elmt"));
}

bool isFuse(Element *e)
{
		// the name of an old embedded symbol may be missing: its file or
		// folder names it too
	static const QRegularExpression re(QStringLiteral("fusible|fusibile|sicherung|bezpiecz|\\bfuse|odlacznik_bez"),
									   QRegularExpression::CaseInsensitiveOption);
	return e->name().contains(re) || e->location().toString().contains(re);
}

bool isRcd(Element *e)
{
	static const QRegularExpression re(QStringLiteral(
		"\\b(FI|RCD|RCCB|RCBO|FI/LS)\\b|fehlerstrom|residual|diff[ée]rentiel|differential"),
		QRegularExpression::CaseInsensitiveOption);
	if ((describedOf(e) + QLatin1Char(' ') + e->name()).contains(re)) return true;
		// the name of an old embedded symbol may be missing: its folder or
		// file names it ("interrupteurs_differentiels/int_diff1.elmt")
	static const QRegularExpression path(QStringLiteral("differenti|int_?diff|residual_current|fehlerstrom|/ddr\\d"),
										 QRegularExpression::CaseInsensitiveOption);
	return e->location().toString().contains(path);
}

	/// a circuit-breaker or RCD drawn with a plain symbol (link type
	/// "simple"): a protective device all the same
bool isPlainProtection(Element *e)
{
	if (e->elementData().m_type != ElementData::Simple || e->terminals().size() < 2) return false;
	static const QRegularExpression re(QStringLiteral(
		"disjonct|circuit.?breaker|leitungsschutz|schutzschalter|motorschutz|protective_gears|residual_current"),
		QRegularExpression::CaseInsensitiveOption);
	return isRcd(e) || e->name().contains(re) || e->location().toString().contains(re);
}

int plcRow(Element *card, Element *channel)
{
	const int row = card->groupIndexForElement(channel);
	return row >= 0 ? row : channel->groupIndexForElement(card);
}

/* ---- the circuit: branches between potentials ------------------------- */

	/// a switching path between two nets; var -1 always closed (a pole of
	/// a protective device, a fuse), else closed while var is true (make)
	/// or false (break, neg)
struct Branch {
	int a = -1, b = -1;
	int var = -1;
	bool neg = false;
	bool timer = false;     ///< a delayed contact of a timer relay
	bool main = false;      ///< a main contact (pole), for the power circuit
	bool directed = false;  ///< a is the input, b the output
	Element *e = nullptr;
	Diagram *d = nullptr;
};

struct Var {
	QString name;
	Element *coil = nullptr;   ///< the coil of a contactor or relay, else an input
	bool plc = false;
};

struct CoilInfo { Diagram *d; Element *e; int var; int n1; int n2; };

class Circuit
{
	public:
		explicit Circuit(Nets &nets) : m_nets(nets)
		{
				// coils first: their contacts point to them
			for (const auto &de : nets.m_devices) {
				Element *e = de.second;
				const ElementData data = e->elementData();
				if (data.m_type != ElementData::Master || data.m_master_type != ElementData::Coil)
					continue;
				Terminal *a1 = nullptr, *a2 = nullptr;
				for (Terminal *t : e->terminals()) {
					const QString n = t->name().trimmed().toUpper();
					if (n == QLatin1String("A1")) a1 = t;
					else if (n == QLatin1String("A2")) a2 = t;
				}
				if ((!a1 || !a2) && e->terminals().size() == 2) {
					a1 = e->terminals().at(0);
					a2 = e->terminals().at(1);
				}
				if (!a1 || !a2) continue;
				const int var = varFor(QStringLiteral("coil:") + e->uuid().toString(), shownOf(e), e);
				m_coil_var.insert(e, var);
				m_coils << CoilInfo{de.first, e, var, nets.of(a1), nets.of(a2)};
			}

			QSet<int> named_plus, named_minus, fed;
				// protective devices and fuses: their input and output nets,
				// sorted out below (a supply only when nothing switches in
				// front)
			QList<QPair<QSet<int>, QSet<int>>> feeders;
			for (const auto &de : nets.m_devices) {
				Diagram *d = de.first;
				Element *e = de.second;
				const ElementData data = e->elementData();
				const QList<Terminal *> own = e->terminals();
				auto branch = [&](const Pair &p, int var, bool neg, bool timer, bool main) {
					Branch b;
					b.a = nets.of(p.a);
					b.b = nets.of(p.b);
					if (b.a < 0 || b.b < 0 || b.a == b.b) return;
					b.var = var; b.neg = neg; b.timer = timer; b.main = main || p.main;
					b.directed = p.directed; b.e = e; b.d = d;
					m_branches << b;
				};
				auto freeVar = [&](int i) {
					return varFor(QStringLiteral("free:%1:%2").arg(e->uuid().toString()).arg(i), shownOf(e));
				};

				if (data.m_type == ElementData::Slave && data.m_slave_type == ElementData::PLCSlave) {
					const QList<Element *> linked = e->linkedElements();
					if (linked.isEmpty()) continue;
					Element *card = linked.first();
					const int row = plcRow(card, e);
					const auto ios = card->elementData().plcMasterData().ios;
					if (row < 0 || row >= ios.size()) continue;
					const auto type = ios.at(row).type;
					if (type != ElementData::SortieDigitale && type != ElementData::SortieUniverselle)
						continue;
					const int var = varFor(QStringLiteral("plc:") + e->uuid().toString(), shownOf(e));
					m_vars[var].plc = true;
					for (Terminal *t : own) m_plc_source.insert(nets.of(t), var);
					continue;
				}
				if (data.m_type == ElementData::Slave) {
					const QList<Element *> linked = e->linkedElements();
					if (linked.isEmpty()) continue;
					Element *master = linked.first();
					const int var = m_coil_var.contains(master)
						? m_coil_var.value(master)
						: varFor(QStringLiteral("in:") + master->uuid().toString(), shownOf(master));
					const bool timer = data.m_slave_type == ElementData::DelayOn
									   || data.m_slave_type == ElementData::DelayOff
									   || data.m_slave_type == ElementData::delayOnOff;
					const bool power = data.m_slave_type == ElementData::Power;
					int i = 0;
					for (const Pair &p : pairsOf(e)) {
						int kind = p.kind;
						if (!kind && data.m_slave_state == ElementData::NO) kind = 1;
						if (!kind && data.m_slave_state == ElementData::NC) kind = 2;
						if (kind) branch(p, var, kind == 2, timer, power);
						else branch(p, freeVar(i), false, false, power);
						++i;
					}
					continue;
				}
				if ((data.m_type == ElementData::Master && data.m_master_type == ElementData::Protection)
					|| isPlainProtection(e)) {
					m_protection << de;
					QSet<int> ins, outs;
					for (const Pair &p : pairsOf(e)) {
						branch(p, -1, false, false, true);
						if (p.directed) {ins << nets.of(p.a); outs << nets.of(p.b);}
					}
					if (outs.isEmpty())
						for (Terminal *t : own) (isOutput(t, own) ? outs : ins) << nets.of(t);
					feeders << qMakePair(ins, outs);
					continue;
				}
				if (data.m_type == ElementData::Master && data.m_master_type == ElementData::Commutator) {
					const int var = varFor(QStringLiteral("in:") + e->uuid().toString(), shownOf(e));
					int i = 0;
					for (const Pair &p : pairsOf(e)) {
						int kind = p.kind;
						if (!kind) kind = looksBreak(e) ? 2 : (looksMake(e) ? 1 : 0);
						if (kind) branch(p, var, kind == 2, false, true);
						else branch(p, freeVar(i), false, false, true);
						++i;
					}
					continue;
				}
				if (data.m_type != ElementData::Simple) continue;

					// IEC 81346-2: S turns a manual action into a signal, B
					// a measured variable (a limit or pressure switch)
				const QChar letter = letterOf(e);
				if (letter == QLatin1Char('S') || letter == QLatin1Char('B')) {
					const int var = varFor(QStringLiteral("in:") + e->uuid().toString(), shownOf(e));
					int i = 0;
					for (const Pair &p : pairsOf(e)) {
						int kind = p.kind;
						if (!kind && own.size() == 2) kind = looksBreak(e) ? 2 : (looksMake(e) ? 1 : 0);
						if (kind) branch(p, var, kind == 2, false, false);
						else branch(p, freeVar(i), false, false, false);
						++i;
					}
					continue;
				}
					// IEC 81346-2: F protects
				if (own.size() == 2 && (letter == QLatin1Char('F') || isFuse(e))) {
					Pair p; p.a = own.at(0); p.b = own.at(1);
					branch(p, -1, false, false, true);
						// no direction: either side may be the input
					feeders << qMakePair(QSet<int>{nets.of(own.at(0))}, QSet<int>{nets.of(own.at(1))});
					feeders << qMakePair(QSet<int>{nets.of(own.at(1))}, QSet<int>{nets.of(own.at(0))});
				}
			}

				// a protective device feeds when no relay contact and no coil
				// is at its input: one drawn inside a control path (the
				// auxiliary contact of a motor protection) is no supply
			QSet<int> switched_or_coil;
			for (const Branch &b : std::as_const(m_branches))
				if (b.var >= 0 && m_vars.at(b.var).coil) switched_or_coil << b.a << b.b;
			for (const CoilInfo &c : std::as_const(m_coils)) switched_or_coil << c.n1 << c.n2;
			for (const auto &f : std::as_const(feeders)) {
				bool clean = true;
				for (int n : f.first) if (switched_or_coil.contains(n)) clean = false;
				if (clean) fed += f.second;
			}

				// the rails of the control circuit: those the functions of
				// the wires name first, else the outputs of the protective
				// devices and the common return of the coils
			static const QRegularExpression plus_name(QStringLiteral(
				"^(L\\+|\\+|\\+?24 ?V( ?DC)?|\\+?230 ?V( ?AC)?|L1|L2|L3|L|P)$"),
				QRegularExpression::CaseInsensitiveOption);
			static const QRegularExpression minus_name(QStringLiteral(
				"^(M|0 ?V( ?DC)?|N|L-|-|GND)$"), QRegularExpression::CaseInsensitiveOption);
			for (auto it = nets.m_names.cbegin() ; it != nets.m_names.cend() ; ++it)
				for (const QString &name : it.value()) {
					if (name.contains(plus_name)) named_plus << it.key();
					if (name.contains(minus_name)) named_minus << it.key();
				}
			m_given = !named_plus.isEmpty() || !named_minus.isEmpty();
			m_fed = fed;
			m_fed.remove(-1);
			m_plus = named_plus.isEmpty() ? fed : named_plus;
			m_minus = named_minus;
			if (m_minus.isEmpty()) {
					// every common return: a net with two coils or more and
					// no contact; a single coil: its side without a contact
				QSet<int> switched;
				for (const Branch &b : std::as_const(m_branches)) switched << b.a << b.b;
				QHash<int, int> count;
				for (const CoilInfo &c : std::as_const(m_coils)) {
					++count[c.n1];
					if (c.n2 != c.n1) ++count[c.n2];
				}
				for (auto it = count.cbegin() ; it != count.cend() ; ++it)
					if (it.key() >= 0 && it.value() >= 2 && !switched.contains(it.key()))
						m_minus << it.key();
				if (m_coils.size() == 1) {
					const CoilInfo &c = m_coils.first();
					if (c.n2 >= 0 && !switched.contains(c.n2)) m_minus << c.n2;
					else if (c.n1 >= 0 && !switched.contains(c.n1)) m_minus << c.n1;
				}
			}
			m_plus.subtract(m_minus);
			m_plus.remove(-1);

			for (int i = 0 ; i < m_branches.size() ; ++i) {
				m_adj[m_branches.at(i).a] << i;
				m_adj[m_branches.at(i).b] << i;
			}
		}

		int varFor(const QString &key, const QString &name, Element *coil = nullptr)
		{
			auto it = m_var_of.find(key);
			if (it != m_var_of.end()) return it.value();
			m_vars << Var{name, coil, false};
			m_var_of.insert(key, int(m_vars.size()) - 1);
			return int(m_vars.size()) - 1;
		}

		Nets &m_nets;
		QVector<Branch> m_branches;
		QVector<Var> m_vars;
		QVector<CoilInfo> m_coils;
		QHash<Element *, int> m_coil_var;
		QHash<QString, int> m_var_of;
		QSet<int> m_plus, m_minus;
		QSet<int> m_fed;        ///< outputs of protective devices and fuses
		bool m_given = false;   ///< rails named by the functions of the wires
		QHash<int, int> m_plc_source;   ///< net of a PLC output -> its variable
		QList<QPair<Diagram *, Element *>> m_protection;
		QHash<int, QVector<int>> m_adj;  ///< net -> branches
};

/* ---- the direction of the power flow --------------------------------- */

	/// an earth or frame symbol
bool isEarth(Element *e)
{
	static const QRegularExpression earth(QStringLiteral(
		"\\b(earth|ground|terre|masse|erde)\\b|/(terre|masse|ground)\\w*\\.elmt"),
		QRegularExpression::CaseInsensitiveOption);
	return e->name().contains(earth) || e->location().toString().contains(earth);
}

	/// a source of the installation, by its name or its folder in the
	/// collection (10_allpole/110_network_supplies); the earth and frame
	/// symbols kept there are none
bool isSource(Element *e)
{
	if (isEarth(e)) return false;
	const QString name = e->name(), path = e->location().toString();
	static const QRegularExpression source(QStringLiteral(
		"network_suppl|\\bsource\\b|einspeisung|netzanschluss|hausanschluss|infeed|"
		"alimentation r[ée]seau|/src_"),
		QRegularExpression::CaseInsensitiveOption);
	return name.contains(source) || path.contains(source);
}

	/// The two sides of each protective device, and which of them is its
	/// input: the side that leads to the supply without passing through
	/// the device. The supply is a source symbol, or the open end of a
	/// supply: a wire from a folio report linked to no other, or a side
	/// of a protective device with wires and no other symbol on it, as an
	/// infeed is drawn. Never the terminal numbers: a device conducts
	/// both ways and may be fed from below. Every contact is taken as
	/// closed. A device whose two sides both lead to the
	/// supply (a loop, a second infeed), or neither, has no input.
class PowerFlow
{
	public:
		struct Device
		{
			Element *e = nullptr;
			QSet<int> side[2];    ///< the nets at its terminals, each side
			QSet<int> beyond[2];  ///< what each side reaches, not through it
			int input = -1;       ///< the side of the supply, -1 not known

			bool decided() const {return input >= 0;}
			QSet<int> ins() const {return decided() ? side[input] : QSet<int>();}
			QSet<int> outs() const {return decided() ? side[1 - input] : QSet<int>();}
				/// the nets behind it, those of its outputs included
			QSet<int> below() const {return decided() ? beyond[1 - input] : QSet<int>();}
			QSet<int> reach() const {return beyond[0] + beyond[1];}
		};

		PowerFlow(Nets &nets, const Circuit &c) : m_c(c)
		{
			QHash<int, QSet<Element *>> at;
			QSet<int> feeds;
			for (const auto &de : std::as_const(nets.m_devices))
				for (Terminal *t : de.second->terminals()) {
					const int n = nets.of(t);
					at[n] << de.second;
					if (isSource(de.second)) feeds << n;
				}
				// a wire coming from a folio report that leads nowhere
			for (Terminal *t : std::as_const(nets.m_open_reports))
				if (nets.m_net_wires.contains(nets.of(t))) feeds << nets.of(t);
			for (const auto &de : std::as_const(c.m_protection)) {
				Device dev;
				dev.e = de.second;
				for (const Pair &p : pairsOf(dev.e)) {
					if (!p.directed) continue;
					dev.side[0] << nets.of(p.a);
					dev.side[1] << nets.of(p.b);
				}
				const QList<Terminal *> own = dev.e->terminals();
				if (dev.side[0].isEmpty() && own.size() == 2) {
					dev.side[0] << nets.of(own.at(0));
					dev.side[1] << nets.of(own.at(1));
				}
				dev.side[0].remove(-1);
				dev.side[1].remove(-1);
				if (!dev.side[0].isEmpty() && !dev.side[1].isEmpty()
					&& !dev.side[0].intersects(dev.side[1]))
					for (int s : {0, 1}) dev.beyond[s] = flood(dev.side[s], dev.e);
				m_devices << dev;
			}
				// the open ends of the supply
			for (const Device &dev : std::as_const(m_devices))
				for (int s : {0, 1}) {
					bool wired = false, alone = true;
					for (int n : dev.beyond[s]) {
						if (nets.m_net_wires.contains(n)) wired = true;
						for (Element *other : at.value(n)) if (other != dev.e) alone = false;
					}
					if (wired && alone) feeds += dev.beyond[s];
				}
			for (Device &dev : m_devices) {
				if (dev.beyond[0].isEmpty() || dev.beyond[0].intersects(dev.beyond[1])) continue;
				const bool fed0 = dev.beyond[0].intersects(feeds);
				const bool fed1 = dev.beyond[1].intersects(feeds);
				if (fed0 != fed1) dev.input = fed0 ? 0 : 1;
			}
		}

		QList<Device> m_devices;

	private:
			/// the nets @p start reaches through every branch but those of
			/// @p skip
		QSet<int> flood(const QSet<int> &start, Element *skip) const
		{
			QSet<int> seen = start;
			QList<int> todo(start.cbegin(), start.cend());
			while (!todo.isEmpty()) {
				const int n = todo.takeLast();
				for (int i : m_c.m_adj.value(n)) {
					const Branch &b = m_c.m_branches.at(i);
					if (b.e == skip) continue;
					const int m = b.a == n ? b.b : b.a;
					if (!seen.contains(m)) {seen << m; todo << m;}
				}
			}
			return seen;
		}

		const Circuit &m_c;
};

/* ---- the condition of a coil as a sum of products --------------------- */

	/// a product of literals (var * 2 + neg), sorted; via: the contacts
struct Term {
	QVector<int> lits;
	QVector<Element *> via;
	bool timer = false;
};

bool addLit(Term &t, int lit)
{
	if (t.lits.contains(lit ^ 1)) return false;
	if (!t.lits.contains(lit)) {
		t.lits << lit;
		std::sort(t.lits.begin(), t.lits.end());
	}
	return true;
}

bool joinTerms(Term &t, const Term &o)
{
	for (int lit : o.lits)
		if (!addLit(t, lit)) return false;
	for (Element *e : o.via)
		if (!t.via.contains(e)) t.via << e;
	t.timer = t.timer || o.timer;
	return true;
}

	/// the coil circuits: paths through at most kMaxDepth branches, at
	/// most kMaxTerms products; beyond, the coil is not followed
constexpr int kMaxDepth = 24;
constexpr int kMaxTerms = 512;

class CoilLogic
{
	public:
		explicit CoilLogic(Circuit &c) : m_c(c) {}

			/// every simple path from @p start to a net of @p targets, not
			/// through @p forbidden; toward the plus rail a PLC output counts
		QList<Term> paths(int start, const QSet<int> &targets, const QSet<int> &forbidden,
						  bool to_plus, bool *overflow)
		{
			QList<Term> out;
			QSet<int> visited;
			Term cur;
			std::function<void(int, int)> walk = [&](int net, int depth) {
				if (*overflow) return;
				if (targets.contains(net)) {out << cur; return;}
				if (forbidden.contains(net)) return;
				if (to_plus && m_c.m_plc_source.contains(net)) {
					Term t = cur;
					if (addLit(t, m_c.m_plc_source.value(net) * 2)) out << t;
				}
				if (out.size() > kMaxTerms || depth > kMaxDepth) {*overflow = true; return;}
				visited << net;
				for (int i : m_c.m_adj.value(net)) {
					const Branch &b = m_c.m_branches.at(i);
					const int other = b.a == net ? b.b : b.a;
					if (visited.contains(other)) continue;
					const Term keep = cur;
					if (b.var >= 0) {
						if (!addLit(cur, b.var * 2 + (b.neg ? 1 : 0))) {cur = keep; continue;}
						if (!cur.via.contains(b.e)) cur.via << b.e;
						cur.timer = cur.timer || b.timer;
					}
					walk(other, depth + 1);
					cur = keep;
				}
				visited.remove(net);
			};
			if (start >= 0) walk(start, 0);
			return out;
		}

		static QList<Term> product(const QList<Term> &x, const QList<Term> &y)
		{
			QList<Term> out;
			for (const Term &a : x)
				for (const Term &b : y) {
					Term t = a;
					if (joinTerms(t, b)) out << t;
				}
			return out;
		}

			/// drop every product that holds a smaller one
		static QList<Term> minimal(QList<Term> terms)
		{
			std::sort(terms.begin(), terms.end(),
					  [](const Term &a, const Term &b) {return a.lits.size() < b.lits.size();});
			QList<Term> kept;
			for (const Term &t : std::as_const(terms)) {
				bool covered = false;
				for (const Term &k : std::as_const(kept))
					if (std::includes(t.lits.begin(), t.lits.end(), k.lits.begin(), k.lits.end())) {
						covered = true;
						break;
					}
				if (!covered) kept << t;
			}
			return kept;
		}

			/// when coil @p i carries the voltage; false when it could not
			/// be followed to the end
		bool condition(int i, QList<Term> *out)
		{
			const CoilInfo &coil = m_c.m_coils.at(i);
			bool overflow = false;
				// rails not named: a coil side right on a common return or
				// on the output of a protective device is this coil's
				// return; the other side must reach another rail
			if (!m_c.m_given) {
				int ret = -1;
				if (m_c.m_minus.contains(coil.n2) || m_c.m_fed.contains(coil.n2)) ret = coil.n2;
				else if (m_c.m_minus.contains(coil.n1) || m_c.m_fed.contains(coil.n1)) ret = coil.n1;
				if (ret >= 0) {
					QSet<int> targets = m_c.m_plus + m_c.m_minus + m_c.m_fed;
					targets.remove(ret);
					*out = minimal(paths(ret == coil.n2 ? coil.n1 : coil.n2, targets, {ret}, true, &overflow));
					return !overflow;
				}
			}
			const QList<Term> a = product(paths(coil.n1, m_c.m_plus, m_c.m_minus, true, &overflow),
										  paths(coil.n2, m_c.m_minus, m_c.m_plus, false, &overflow));
			const QList<Term> b = product(paths(coil.n1, m_c.m_minus, m_c.m_plus, false, &overflow),
										  paths(coil.n2, m_c.m_plus, m_c.m_minus, true, &overflow));
			*out = minimal(a + b);
			return !overflow;
		}

	private:
		Circuit &m_c;
};

	/// whether every product holds @p lit
bool everyTermHas(const QList<Term> &terms, int lit)
{
	if (terms.isEmpty()) return false;
	for (const Term &t : terms)
		if (!t.lits.contains(lit)) return false;
	return true;
}

	/// "S2 actuated, K1 off": the state a product asks for
QString stateText(const Circuit &c, const QVector<int> &lits, const QSet<int> &skip)
{
	QStringList parts;
	for (int lit : lits) {
		const int var = lit / 2;
		if (skip.contains(var)) continue;
		const Var &v = c.m_vars.at(var);
		const bool on = !(lit & 1);
		if (v.coil || v.plc)
			parts << (on ? ProjectCheck::tr("%1 on") : ProjectCheck::tr("%1 off")).arg(v.name);
		else
			parts << (on ? ProjectCheck::tr("%1 actuated")
						 : ProjectCheck::tr("%1 not actuated")).arg(v.name);
	}
	return parts.isEmpty() ? ProjectCheck::tr("the supply alone") : parts.join(QStringLiteral(", "));
}

/* ---- the power circuit: which contactors must exclude each other ------- */

class Dsu
{
	public:
		int find(int x)
		{
			const int p = m_p.value(x, x);
			if (p == x) return x;
			const int r = find(p);
			m_p.insert(x, r);
			return r;
		}
		void unite(int a, int b) {a = find(a); b = find(b); if (a != b) m_p.insert(a, b);}
	private:
		QHash<int, int> m_p;
};

	/// the pairs of contactors (coil variables) whose main contacts, both
	/// closed, join two potentials of the supply that neither joins alone
QList<QPair<int, int>> exclusivePairs(Circuit &c)
{
	QHash<int, QVector<int>> main_of;   // coil var -> main branches
	for (int i = 0 ; i < c.m_branches.size() ; ++i) {
		const Branch &b = c.m_branches.at(i);
		if (b.var >= 0 && b.main && c.m_vars.at(b.var).coil) main_of[b.var] << i;
	}
	QList<int> contactors = main_of.keys();
	std::sort(contactors.begin(), contactors.end());
	if (contactors.size() < 2) return {};

		// the supply: the nets of protective devices, else the inputs of
		// the main contacts
	QSet<int> sources;
	for (const auto &de : std::as_const(c.m_protection))
		for (Terminal *t : de.second->terminals()) sources << c.m_nets.of(t);
	QSet<int> main_nets;
	for (const auto &list : std::as_const(main_of))
		for (int i : list) main_nets << c.m_branches.at(i).a << c.m_branches.at(i).b;
	Dsu all;
	for (const Branch &b : std::as_const(c.m_branches)) all.unite(b.a, b.b);
	QSet<int> main_roots;
	for (int n : std::as_const(main_nets)) main_roots << all.find(n);
	QList<int> src;
	for (int s : std::as_const(sources))
		if (main_roots.contains(all.find(s))) src << s;
	if (src.isEmpty())
		for (const auto &list : std::as_const(main_of))
			for (int i : list)
				if (c.m_branches.at(i).directed && !src.contains(c.m_branches.at(i).a))
					src << c.m_branches.at(i).a;

		// the potentials of the supply: with every contactor open, the
		// parts of the power circuit that hold a source and no output of a
		// main contact (behind a contactor is no supply: two contactors in
		// a row join nothing). Two of them joined is a short circuit.
	Dsu open;
	for (const Branch &b : std::as_const(c.m_branches))
		if (b.var < 0 || !c.m_vars.at(b.var).coil) open.unite(b.a, b.b);
	QSet<int> behind;
	for (const auto &list : std::as_const(main_of))
		for (int i : list) behind << open.find(c.m_branches.at(i).b);
	QList<int> supply;   // one net per potential of the supply
	QSet<int> supply_roots;
	for (int s : std::as_const(src)) {
		const int root = open.find(s);
		if (behind.contains(root) || supply_roots.contains(root)) continue;
		supply_roots << root;
		supply << s;
	}
	if (supply.size() < 2) return {};
	auto shorts = [&](const QSet<int> &closed) {
		Dsu d;
		for (const Branch &b : std::as_const(c.m_branches))
			if (b.var < 0 || !c.m_vars.at(b.var).coil || (b.main && closed.contains(b.var)))
				d.unite(b.a, b.b);
		for (int i = 0 ; i < supply.size() ; ++i)
			for (int j = i + 1 ; j < supply.size() ; ++j)
				if (d.find(supply.at(i)) == d.find(supply.at(j))) return true;
		return false;
	};
		// line contactors: a main contact on the supply itself; they may be
		// on while the pair is checked (the line contactor of a star-delta
		// starter), every other contactor is off
	QList<int> line;
	for (int var : std::as_const(contactors))
		for (int i : main_of.value(var))
			if ((supply_roots.contains(open.find(c.m_branches.at(i).a))
				 || supply_roots.contains(open.find(c.m_branches.at(i).b)))
				&& !line.contains(var))
				line << var;

	QList<QPair<int, int>> out;
	for (int x = 0 ; x < contactors.size() ; ++x)
		for (int y = x + 1 ; y < contactors.size() ; ++y) {
			const int A = contactors.at(x), B = contactors.at(y);
			const int root_a = all.find(c.m_branches.at(main_of.value(A).first()).a);
			if (root_a != all.find(c.m_branches.at(main_of.value(B).first()).a))
				continue;   // apart in the power circuit
			QList<int> others;
			for (int var : std::as_const(line))
				if (var != A && var != B
					&& all.find(c.m_branches.at(main_of.value(var).first()).a) == root_a)
					others << var;
			if (others.size() > 8) others = others.mid(0, 8);
			bool must = false;
			for (quint32 mask = 0 ; mask < (1u << others.size()) && !must ; ++mask) {
				QSet<int> o;
				for (int k = 0 ; k < others.size() ; ++k) if ((mask >> k) & 1u) o << others.at(k);
				const QSet<int> with_a = o + QSet<int>{A}, with_b = o + QSet<int>{B};
				must = shorts(with_a + with_b) && !shorts(with_a) && !shorts(with_b);
			}
			if (must) out << qMakePair(A, B);
		}
	return out;
}

} // namespace

/* ---- the control circuit ---------------------------------------------- */

/**
	@brief CircuitCheck::controlCircuit
	The condition of each coil that has contacts, as a sum of products of
	the contacts and inputs on its paths between the rails. Lists the
	pairs of contactors that short-circuit the supply and can pull in
	together, or are interlocked one way or by push-buttons only (IEC
	60204-1, 9.3.4), a self-holding contact with nothing to switch it off,
	and a loop of coils with no stable state for some state of its inputs
	(unless a timer is in the loop: a flasher). The rails are the wires
	whose function names them (L+, M, N...), else the outputs of the
	protective devices and the common return of the coils.
*/
ProjectCheck::Result CircuitCheck::controlCircuit(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::ControlCircuit;
	if (!project) return result;
	Nets nets(project);
	Circuit c(nets);
	if (c.m_coils.isEmpty()) {
		result.note = ProjectCheck::tr("The project has no coil with two terminals.");
		return result;
	}
	CoilLogic logic(c);
	QStringList not_checked;

		// coils with contacts: the others are no part of a logic
	QSet<int> used_vars;
	for (const Branch &b : std::as_const(c.m_branches)) if (b.var >= 0) used_vars << b.var;
	const QList<QPair<int, int>> pairs = exclusivePairs(c);
	QSet<int> in_pairs;
	for (const auto &p : pairs) in_pairs << p.first << p.second;

	if (c.m_given ? (c.m_plus.isEmpty() || c.m_minus.isEmpty())
				  : (c.m_fed.isEmpty() && c.m_plus.isEmpty())) {
		int coils = 0;
		for (const CoilInfo &coil : std::as_const(c.m_coils))
			if (used_vars.contains(coil.var)) ++coils;
		result.note = coils
			? ProjectCheck::tr("The supply of the control circuit was not found (no wire with the "
							   "function L+ and M, and no protective device in front): %n coil(s) "
							   "not checked.", nullptr, coils)
			: ProjectCheck::tr("No coil of the project has a contact.");
			// A line of its own: the coils were not looked at
		if (coils) result.unchecked << result.note;
		return result;
	}

	QHash<int, int> coil_of_var;
	QVector<QList<Term>> cond(c.m_coils.size());
	QVector<bool> known(c.m_coils.size(), false);
	for (int i = 0 ; i < c.m_coils.size() ; ++i) {
		coil_of_var.insert(c.m_coils.at(i).var, i);
		if (!used_vars.contains(c.m_coils.at(i).var) && !in_pairs.contains(c.m_coils.at(i).var))
			continue;
		known[i] = logic.condition(i, &cond[i]);
		if (!known.at(i)) not_checked << c.m_vars.at(c.m_coils.at(i).var).name;
	}

		// interlocks of contactors that must exclude each other
	QStringList unsupplied;
	for (const auto &pair : pairs) {
		const int ia = coil_of_var.value(pair.first, -1), ib = coil_of_var.value(pair.second, -1);
		if (ia < 0 || ib < 0 || !known.at(ia) || !known.at(ib)) continue;
		const CoilInfo &A = c.m_coils.at(ia);
		const CoilInfo &B = c.m_coils.at(ib);
		const QString na = c.m_vars.at(A.var).name, nb = c.m_vars.at(B.var).name;
		if (cond.at(ia).isEmpty() || cond.at(ib).isEmpty()) {
			unsupplied << na + QStringLiteral(" / ") + nb;
			continue;
		}
		bool both = false;
		Term example;
		for (const Term &ta : cond.at(ia)) {
			for (const Term &tb : cond.at(ib)) {
				Term t = ta;
				if (joinTerms(t, tb) && addLit(t, A.var * 2) && addLit(t, B.var * 2)) {
					example = t;
					both = true;
					break;
				}
			}
			if (both) break;
		}
		const bool a_has = everyTermHas(cond.at(ia), B.var * 2 + 1);
		const bool b_has = everyTermHas(cond.at(ib), A.var * 2 + 1);
		if (both) {
			result.findings << finding(project, "interlock",
				//: %1 and %2 are contactors, %3 a state of the inputs, such as "S2 actuated, S3 actuated"
				ProjectCheck::tr("%1 and %2 can pull in at the same time (with %3), but their main "
								 "contacts then short-circuit the supply: each needs a normally "
								 "closed contact of the other in its coil circuit (IEC 60204-1, 9.3.4)")
					.arg(na, nb, stateText(c, example.lits, {A.var, B.var})),
				{A.e, B.e});
		} else if (a_has != b_has) {
			const QString lacking = a_has ? nb : na, other = a_has ? na : nb;
			result.findings << finding(project, "interlock",
				//: %1 and %2 are contactors, %3 the one lacking the interlock, %4 the other
				ProjectCheck::tr("%1 and %2 are interlocked in one direction only: the coil circuit "
								 "of %3 has no normally closed contact of %4 (IEC 60204-1, 9.3.4)")
					.arg(na, nb, lacking, other),
				{A.e, B.e});
		} else if (!a_has && !b_has) {
			result.findings << finding(project, "interlock",
				//: %1 and %2 are contactors
				ProjectCheck::tr("%1 and %2 are kept apart only by push-buttons or switches, not "
								 "by normally closed contacts of each other: a welded contact lets "
								 "both be on (IEC 60204-1, 9.3.4)").arg(na, nb),
				{A.e, B.e});
		}
	}

		// a self-holding contact with nothing in its path to switch it off
	for (int i = 0 ; i < c.m_coils.size() ; ++i) {
		if (!known.at(i)) continue;
		const CoilInfo &coil = c.m_coils.at(i);
		for (const Term &t : cond.at(i))
			if (t.lits.size() == 1 && t.lits.first() == coil.var * 2) {
				QList<Element *> items{coil.e};
				for (Element *e : t.via) if (!items.contains(e)) items << e;
				result.findings << finding(project, "self-holding",
					//: %1 is a contactor or relay
					ProjectCheck::tr("%1 holds itself through its own normally open contact, and "
									 "nothing in that path can switch it off")
						.arg(c.m_vars.at(coil.var).name),
					items);
				break;
			}
	}

		// stability: every loop of coils that act on each other must have
		// a state that keeps itself, for every state of its inputs
	const int n = int(c.m_coils.size());
	QVector<QSet<int>> dep(n);
	for (int i = 0 ; i < n ; ++i) {
		if (!known.at(i)) continue;
		for (const Term &t : cond.at(i))
			for (int lit : t.lits)
				if (coil_of_var.contains(lit / 2)) dep[i] << coil_of_var.value(lit / 2);
	}
		// strongly connected parts (Tarjan)
	QVector<int> index(n, -1), low(n, 0);
	QVector<bool> on_stack(n, false);
	QVector<int> stack;
	int counter = 0;
	QList<QVector<int>> groups;
	std::function<void(int)> strong = [&](int v) {
		index[v] = low[v] = counter++;
		stack << v;
		on_stack[v] = true;
		for (int w : dep.at(v)) {
			if (index.at(w) < 0) {strong(w); low[v] = qMin(low.at(v), low.at(w));}
			else if (on_stack.at(w)) low[v] = qMin(low.at(v), index.at(w));
		}
		if (low.at(v) == index.at(v)) {
			QVector<int> g;
			int w;
			do {w = stack.takeLast(); on_stack[w] = false; g << w;} while (w != v);
			groups << g;
		}
	};
	for (int v = 0 ; v < n ; ++v) if (index.at(v) < 0 && known.at(v)) strong(v);

	for (const QVector<int> &g : std::as_const(groups)) {
		if (g.size() == 1 && !dep.at(g.first()).contains(g.first())) continue;
		bool timed = false;
		QSet<int> inside, inputs;
		for (int i : g) inside << c.m_coils.at(i).var;
		for (int i : g)
			for (const Term &t : cond.at(i)) {
				timed = timed || t.timer;
				for (int lit : t.lits) if (!inside.contains(lit / 2)) inputs << lit / 2;
			}
		if (timed) continue;   // a timer in the loop: a flasher on purpose
		QList<int> in_list(inputs.begin(), inputs.end());
		std::sort(in_list.begin(), in_list.end());
		if (g.size() > 10 || in_list.size() > 14) {
			not_checked << c.m_vars.at(c.m_coils.at(g.first()).var).name;
			continue;
		}
		QHash<int, int> bit;   // var -> bit in the state of the loop
		for (int k = 0 ; k < g.size() ; ++k) bit.insert(c.m_coils.at(g.at(k)).var, k);
		QHash<int, int> in_bit;
		for (int k = 0 ; k < in_list.size() ; ++k) in_bit.insert(in_list.at(k), k);
		auto holds = [&](const Term &t, quint32 state, quint32 in) {
			for (int lit : t.lits) {
				const int var = lit / 2;
				const bool v = bit.contains(var) ? ((state >> bit.value(var)) & 1u)
												 : ((in >> in_bit.value(var)) & 1u);
				if (v == bool(lit & 1)) return false;
			}
			return true;
		};
		for (quint32 in = 0 ; in < (1u << in_list.size()) ; ++in) {
			bool stable = false;
			for (quint32 s = 0 ; s < (1u << g.size()) && !stable ; ++s) {
				bool fixed = true;
				for (int k = 0 ; k < g.size() && fixed ; ++k) {
					bool on = false;
					for (const Term &t : cond.at(g.at(k))) if (holds(t, s, in)) {on = true; break;}
					fixed = on == bool((s >> k) & 1u);
				}
				stable = fixed;
			}
			if (stable) continue;
			QVector<int> lits;
			for (int k = 0 ; k < in_list.size() ; ++k)
				lits << in_list.at(k) * 2 + (((in >> k) & 1u) ? 0 : 1);
			QList<Element *> items;
			QStringList names;
			for (int i : g) {
				items << c.m_coils.at(i).e;
				names << c.m_vars.at(c.m_coils.at(i).var).name;
			}
			result.findings << finding(project, "stable-state",
				//: %1 is a state of the inputs, %2 the coils
				ProjectCheck::tr("No stable state with %1: %2 switch on and off without end")
					.arg(stateText(c, lits, {}), names.join(QStringLiteral(", "))),
				items);
			break;
		}
	}

	QStringList notes;
	if (!unsupplied.isEmpty())
		//: %1 lists pairs of contactors, such as "K1 / K2"
		notes << ProjectCheck::tr("Never supplied from the rails found, interlock not checked: %1.")
				 .arg(unsupplied.join(QStringLiteral(", ")));
	if (!not_checked.isEmpty())
		//: %1 lists coils
		notes << ProjectCheck::tr("Circuit too large to follow, not checked: %1.")
				 .arg(not_checked.join(QStringLiteral(", ")));
	// every case left out is listed, so "nothing found" is not read as all checked
	result.unchecked = notes;
	result.note = notes.join(QLatin1Char(' '));
	return result;
}

/* ---- the protection of the wires -------------------------------------- */

double CircuitCheck::ratedCurrentOf(Element *e)
{
	const double own = leadingNumber(infoOf(e, QETInformation::ELMT_CURRENT_RATING));
	if (own > 0) return own;
		// "C16", "B 10 A" (IEC 60898-1: characteristic and In), "16 A"
	static const QRegularExpression curve(QStringLiteral(
		"(?<![A-Za-z0-9])[BCDKZ]\\s?(\\d+(?:[.,]\\d+)?)\\s?A?(?![A-Za-z0-9]|[.,]\\d)"));
	static const QRegularExpression amps(QStringLiteral(
		"(?<![A-Za-z0-9.,])(\\d+(?:[.,]\\d+)?)\\s?A(?![A-Za-z0-9])"));
	double best = 0;
	for (const QString &key : {QETInformation::ELMT_DESCRIPTION, QETInformation::ELMT_DESIGNATION,
							   QETInformation::ELMT_COMMENT, QETInformation::ELMT_LABEL}) {
		const QString text = infoOf(e, key);
		// a label like "D21" or "C3" is the designation of the device
		// (French "disjoncteur" D, IEC class letters), not a characteristic
		const bool label = key == QETInformation::ELMT_LABEL;
		for (const QRegularExpression *re : {&curve, &amps}) {
			if (label && re == &curve) continue;
			auto it = re->globalMatch(text);
			while (it.hasNext()) best = qMax(best, numberOf(it.next().captured(1)));
		}
	}
	return best;
}

double CircuitCheck::sectionOf(QString text)
{
	static const QRegularExpression value(QStringLiteral("\\d+(?:[.,]\\d+)?"));
		// the x or G of "3x1,5", "3G1,5", "3x,75" and "3x Cu 2,5" follows a
		// count: the section is read after it. A letter of a word after the
		// section ("16 mm² grey", "4G1,5 OLFLEX") is none, and a count with
		// no number after it ("3x", "5G") gives no section, never the count
	static const QRegularExpression times(QStringLiteral(
		"(?<=\\d)\\s*[xX×gG](?=\\s*\\(?\\s*[.,]?\\d)"
		"|(?<=\\d)[xX×gG](?![^\\W\\d_])"
		"|(?<=\\d)\\s+[x×](?![^\\W\\d_])"));
		// ",75" after the count is 0,75
	static const QRegularExpression leading(QStringLiteral("^(\\s*\\(?\\s*)[.,](?=\\d)"));
	text = text.trimmed();
	QRegularExpressionMatch last;
	for (auto it = times.globalMatch(text); it.hasNext();)
		last = it.next();
	if (last.hasMatch()) {
		text = text.mid(last.capturedEnd());
		const QRegularExpressionMatch lead = leading.match(text);
		if (lead.hasMatch()) text.insert(lead.capturedEnd(1), QLatin1Char('0'));
	}
	const QRegularExpressionMatch m = value.match(text);
	return m.hasMatch() ? numberOf(m.captured(0)) : 0;
}

double CircuitCheck::capacityOf(double mm2)
{
		// IEC 60364-5-52 table B.52.4: copper, PVC, three loaded
		// conductors, reference method B1, 30 °C
	static const double table[][2] = {
		{1.5, 15.5}, {2.5, 21}, {4, 28}, {6, 36}, {10, 50}, {16, 68},
		{25, 89}, {35, 110}, {50, 134}, {70, 171}, {95, 207}, {120, 239}};
	if (mm2 < 1.5 - 1e-9 || mm2 > 120 + 1e-9) return 0;
	double iz = 0;
	for (const auto &row : table)
		if (mm2 + 1e-9 >= row[0]) iz = row[1];
		// table B.52.14: PVC at 40 °C ambient air
	return iz * 0.87;
}

/**
	@brief CircuitCheck::wireProtection
	The wires behind each protective device (on the potentials of its
	outputs, through wires, junctions, folio reports and strip terminals)
	whose Iz is below the device's In. Its outputs are the side away from
	the supply (PowerFlow), not its even numbered terminals: it may be
	fed from below. A device with no rated current, one whose supply side
	is not found, and the wires with no cross-section or one outside the
	table, are counted in the result's note.
*/
ProjectCheck::Result CircuitCheck::wireProtection(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::WireProtection;
	if (!project) return result;
	Nets nets(project);
	Circuit c(nets);
	const PowerFlow flow(nets, c);
		// main switches and switch-disconnectors protect nothing
	static const QRegularExpression no_protection(QStringLiteral(
		"hauptschalter|lasttrenn|trennschalter|not-aus|disconnector|main switch"),
		QRegularExpression::CaseInsensitiveOption);
	int no_current = 0, unknown = 0, no_supply = 0;
	for (const PowerFlow::Device &dev : std::as_const(flow.m_devices)) {
		Element *e = dev.e;
		const ElementData data = e->elementData();
		if (data.m_type != ElementData::Master || data.m_master_type != ElementData::Protection)
			continue;
		if ((infoOf(e, QETInformation::ELMT_DESCRIPTION) + QLatin1Char(' ')
			 + infoOf(e, QETInformation::ELMT_COMMENT)).contains(no_protection))
			continue;
		if (!dev.decided()) {
			for (Terminal *t : e->terminals())
				if (nets.m_net_wires.contains(nets.of(t))) {
					++no_supply;
					break;
				}
			continue;
		}
		QSet<int> outs;
		for (int n : dev.outs())
			if (nets.m_net_wires.contains(n)) outs << n;
		if (outs.isEmpty()) continue;
		const double in = ratedCurrentOf(e);
		if (in <= 0) {
			++no_current;
			continue;
		}
		double smallest = 0;
		QList<Conductor *> too_thin;
		for (int net : std::as_const(outs))
			for (Conductor *w : nets.m_net_wires.value(net)) {
				const double s = sectionOf(w->properties().m_wire_section);
				const double iz = capacityOf(s);
				if (iz <= 0) {
					++unknown;
					continue;
				}
				if (iz >= in) continue;
				if (smallest <= 0 || s < smallest) smallest = s;
				too_thin << w;
			}
		if (too_thin.isEmpty()) continue;
		result.findings << finding(project, "in-iz",
			//: %1 is the protective device, %2 its rated current in A, %3 a cross-section in mm², %4 a current in A
			ProjectCheck::tr("%1: protected with %2 A, but %n wire(s) behind it are too thin: "
							 "%3 mm² carries %4 A (PVC, method B1, 40 °C)",
							 nullptr, int(too_thin.size()))
				.arg(shownOf(e), fmt(in, 4), fmt(smallest, 4),
					 QLocale().toString(capacityOf(smallest), 'f', 1)),
			{e}, too_thin);
	}
	QStringList notes;
	if (no_current) {
		notes << ProjectCheck::tr("%n protective device(s) with no current rating, not checked.",
								  nullptr, no_current);
		result.unchecked << notes.last();
	}
	if (no_supply)
		notes << ProjectCheck::tr("%n protective device(s) whose supply side was not found "
								  "(no source symbol and no open supply wire), not checked.",
								  nullptr, no_supply);
	if (no_supply)
		result.unchecked << ProjectCheck::tr("%n protective device(s) not checked: supply side "
											 "not found (add a source symbol at the infeed)",
											 nullptr, no_supply);
	if (unknown) {
		notes << ProjectCheck::tr("%n wire(s) with no cross-section between 1.5 and 120 mm², "
								  "not checked.", nullptr, unknown);
		result.unchecked << notes.last();
	}
	result.note = notes.join(QLatin1Char(' '));
	return result;
}

/* ---- residual current devices ----------------------------------------- */

namespace {
		/// IΔn in A written in the texts of an RCD ("30 mA"), 0 when none
	double ratedResidualOf(Element *e)
	{
		static const QRegularExpression ma(QStringLiteral("(\\d+(?:[.,]\\d+)?)\\s?mA\\b"));
		const QRegularExpressionMatch m = ma.match(describedOf(e) + QLatin1Char(' ') + e->name());
		return m.hasMatch() ? numberOf(m.captured(1)) / 1000 : 0;
	}

		/// an RCD of type S (time-delayed, selective), by its texts
	bool isSelectiveRcd(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"selektiv|selective|s[ée]lectif|\\btyp(e)?\\s*S\\b|\\[S\\]"),
			QRegularExpression::CaseInsensitiveOption);
		return (describedOf(e) + QLatin1Char(' ') + e->name()).contains(re);
	}

	bool isSocket(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"steckdose|socket|outlet|prise de courant|\\bprise\\b"),
			QRegularExpression::CaseInsensitiveOption);
		return e->name().contains(re) || e->location().toString().contains(re);
	}
}

/**
	@brief CircuitCheck::residualCurrent
	The RCDs, found by their names and texts, and the side of each that
	leads to the supply (PowerFlow; every contact closed). An RCD behind
	another is listed once, unless the one in front is of type S with at
	least three times its IΔn; a socket-outlet is listed unless an RCD of
	at most 30 mA is in front of it. An IΔn not written, an RCD whose
	supply side is not found, and a socket whose supply is not followed
	back to a protective device, are counted in the note.
*/
ProjectCheck::Result CircuitCheck::residualCurrent(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::ResidualCurrent;
	if (!project) return result;
	Nets nets(project);
	Circuit c(nets);
	const PowerFlow flow(nets, c);

	QList<const PowerFlow::Device *> rcds;
	int no_supply = 0;
	for (const PowerFlow::Device &dev : std::as_const(flow.m_devices))
		if (isRcd(dev.e)) {
			rcds << &dev;
			if (!dev.decided()) ++no_supply;
		}

	int undecided = 0;
	QSet<QPair<Element *, Element *>> pairs;
	for (const PowerFlow::Device *up : std::as_const(rcds)) {
		if (!up->decided()) continue;
		const QSet<int> below = up->below();
		for (const PowerFlow::Device *down : std::as_const(rcds)) {
			if (down == up || !down->decided() || !below.intersects(down->ins())) continue;
				// each pair once, even if drawn twice or reached twice
			if (pairs.contains(qMakePair(up->e, down->e))) continue;
			pairs << qMakePair(up->e, down->e);
			const double i_up = ratedResidualOf(up->e), i_down = ratedResidualOf(down->e);
			if (i_up <= 0 || i_down <= 0) {
				++undecided;
				continue;
			}
			if (isSelectiveRcd(up->e) && i_up >= 3 * i_down - 1e-12) continue;
			result.findings << finding(project, "rcd-series",
				//: %1 and %2 are RCDs, %3 a rated residual current in mA
				ProjectCheck::tr("%1 behind %2 is not selective: the one in front must be of type S, "
								 "with an IΔn of at least 3 × %3 mA")
					.arg(shownOf(down->e), shownOf(up->e), fmt(i_down * 1000)),
				{down->e, up->e});
		}
	}

	int not_followed = 0;
	for (const auto &de : std::as_const(nets.m_devices)) {
		Element *e = de.second;
		if (!isSocket(e)) continue;
		QSet<int> at;
		for (Terminal *t : e->terminals()) at << nets.of(t);
		at.remove(-1);
		bool ok = false, unknown = false, side_unknown = false, reached = false;
		QList<Element *> found;
		for (const PowerFlow::Device &dev : std::as_const(flow.m_devices)) {
			if (!dev.decided()) {
				if (isRcd(dev.e) && dev.reach().intersects(at)) side_unknown = true;
				continue;
			}
			if (!dev.below().intersects(at)) continue;
			reached = true;
			if (!isRcd(dev.e)) continue;
			found << dev.e;
			const double idn = ratedResidualOf(dev.e);
			if (idn <= 0) unknown = true;
			else if (idn <= 0.030 + 1e-12) ok = true;
		}
		if (ok) continue;
		if (!reached || side_unknown) {
			++not_followed;
			continue;
		}
		if (unknown) {
			++undecided;
			continue;
		}
		result.findings << finding(project, "socket", found.isEmpty()
			//: %1 is the socket-outlet
			? ProjectCheck::tr("%1: socket-outlet with no RCD in front: it needs one of at most "
							   "30 mA (IEC 60364-4-41, 411.3.3)").arg(shownOf(e))
			//: %1 is the socket-outlet
			: ProjectCheck::tr("%1: socket-outlet behind an RCD of more than 30 mA: it needs one of "
							   "at most 30 mA (IEC 60364-4-41, 411.3.3)").arg(shownOf(e)),
			QList<Element *>{e} + found);
	}

	QStringList notes;
	if (undecided) {
		notes << ProjectCheck::tr("%n case(s) not decided: an RCD with no IΔn in its texts "
								  "(such as 30 mA).", nullptr, undecided);
		result.unchecked << notes.last();
	}
	if (no_supply)
		notes << ProjectCheck::tr("%n residual current device(s) whose supply side was not found "
								  "(no source symbol and no open supply wire), not checked.",
								  nullptr, no_supply);
	if (no_supply)
		result.unchecked << ProjectCheck::tr("%n residual current device(s) not checked: supply "
											 "side not found (add a source symbol at the infeed)",
											 nullptr, no_supply);
	if (not_followed) {
		notes << ProjectCheck::tr("%n socket-outlet(s) whose supply was not followed back to a "
								  "protective device.", nullptr, not_followed);
		result.unchecked << notes.last();
	}
	result.note = notes.join(QLatin1Char(' '));
	return result;
}

/* ---- motors ----------------------------------------------------------- */

namespace {
		/// by its name or its file; its folders name other things too
		/// (391_consumers_actuators/10_engines, 340_converters_inverters)
	bool named(Element *e, const QRegularExpression &re)
	{
		return e->name().contains(re)
			|| e->location().toString().section(QLatin1Char('/'), -1).contains(re);
	}

		/// an electric motor, by its name or its folder in the collection;
		/// what protects, switches or drives one is none
	bool isMotor(Element *e)
	{
		if (e->terminals().isEmpty() || (e->elementData().m_type & ElementData::Slave)) return false;
		static const QRegularExpression other(QStringLiteral(
			"starter|driver|control|relay|relais|rel[èeé]\\b|breaker|disjonct|interruttore|salvamotor|"
			"guardamotor|protect|schutz|switch|choke|valve|vanne|hydr|pneum|mechanism|actuator|modul|spoustec|"
			"schaltger|generator|diesel|combust|variad|variat"),
			QRegularExpression::CaseInsensitiveOption);
		if (named(e, other)) return false;
		static const QRegularExpression name(QStringLiteral(
			"\\b(servo)?(motor|motors|moteur|motore|silnik)\\b|drehstrommotor|wechselstrommotor"),
			QRegularExpression::CaseInsensitiveOption);
		static const QRegularExpression folder(QStringLiteral("/(10_engines|\\d+_\\w+_motors)/"));
		return named(e, name) || e->location().toString().contains(folder);
	}

		/// protects against overload only: a fuse or a circuit-breaker
		/// still has to be in front of it
	bool isThermalRelay(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"thermal relay|relais_therm|overload relay|relais thermique|rel[èe] termic|rel[ée] t[ée]rmic|"
			"motorschutzrelais|thermorelais|[üu]berlastrelais"),
			QRegularExpression::CaseInsensitiveOption);
		return named(e, re) || e->location().toString().contains(QLatin1String("_thermal_relays/"));
	}

		/// a circuit-breaker made for one motor, with a lever: by its
		/// name, or its adjustable current ("2.2-3.2 A")
	bool isMotorBreaker(Element *e)
	{
		static const QRegularExpression name(QStringLiteral(
			"motorschutz|disjoncteur[ _]moteur|motor[ _-](circuit|protect)|salvamotor|guardamotor"),
			QRegularExpression::CaseInsensitiveOption);
		static const QRegularExpression range(QStringLiteral(
			"\\d\\s*(-|–|\\.{2,3}|…|÷)\\s*\\d+([.,]\\d+)?\\s*A\\b"));
		return named(e, name) || describedOf(e).contains(name) || describedOf(e).contains(range);
	}

		/// a circuit-breaker, whatever else its name says ("disjoncteur
		/// sectionneur"). Names are read in the language of the program
	bool isBreaker(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"disjonct|circuit.?breaker|leitungsschutz|motorschutz(?!relais)|magn[ée]to.?th?erm|"
			"interruttore automatico|\\bint\\. aut|salvamotor|guardamotor|disyuntor"),
			QRegularExpression::CaseInsensitiveOption);
		return named(e, re) && !isThermalRelay(e);
	}

		/// a strip terminal isPlainTerminal() does not know: by its file,
		/// or its name in other languages
	bool isStripTerminal(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"^borne|^terminale\\b|^morsett|^borna\\b|^borne\\b|^klemme|^zacisk|^svorka"),
			QRegularExpression::CaseInsensitiveOption);
		return named(e, re);
	}

		/// opens the circuit and protects nothing
	bool isDisconnector(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"hauptschalter|lasttrenn|trennschalter|not-aus|disconnector|main switch|sezionator|sectionneur|seccionador"),
			QRegularExpression::CaseInsensitiveOption);
		return !isFuse(e) && !isBreaker(e) && (named(e, re) || describedOf(e).contains(re));
	}

	bool isHandSwitch(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"\\bswitch\\b|interrupteur|schalter|interruttore|commutat"),
			QRegularExpression::CaseInsensitiveOption);
		return isDisconnector(e) || named(e, re);
	}

		/// a frequency converter, a soft starter, a servo drive
	bool isDrive(Element *e)
	{
		static const QRegularExpression re(QStringLiteral(
			"inverter|frequen|freq_conv|fr[ée]quence|variateur|umrichter|\\bvfd\\b|\\bdrives?\\b|soft.?start|"
			"sanftanl|d[ée]marreur progressif|servo.?(driver|amplif)|motor driver|"
			"altivar|\\bATV ?\\d|digidrive|sinamics|micromaster|powerflex|movitrac|movidrive"),
			QRegularExpression::CaseInsensitiveOption);
		return named(e, re) || describedOf(e).contains(re)
			|| e->location().toString().contains(QLatin1String("_drives/"));
	}

	/**
		What is in front of a motor. The same potentials and switching
		paths as the other checks, plus the devices they do not follow:
		fuses and switches of several poles drawn as plain symbols, and
		drives.

		A motor has no protective device when it still reaches a source
		with every protective device taken out; it has nothing to switch
		it when it still does with every contactor and drive taken out. So
		two contactors side by side (reversing, star-delta) count as one
		would. Whatever is not known to be so is Unknown.
	*/
	class MotorFeed
	{
		public:
			enum State {Neutral, Unknown, Missing, Present};

			MotorFeed(Nets &nets, const Circuit &c) : m_nets(nets)
			{
				for (const Branch &b : c.m_branches) {
					Edge edge{b.a, b.b, Pass, b.e};
					const ElementData data = b.e->elementData();
					Element *master = b.e;
					if (data.m_type == ElementData::Slave && !b.e->linkedElements().isEmpty())
						master = b.e->linkedElements().first();
					const ElementData of = master->elementData();
					const bool protects = (of.m_type == ElementData::Master
										   && of.m_master_type == ElementData::Protection)
										  || isPlainProtection(master);
					if (b.var >= 0 && c.m_vars.at(b.var).coil) edge.role = Contactor;
					else if (isDrive(master)) edge.role = Contactor;
					else if (isDisconnector(master)) edge.role = Hand;
					else if (protects && isThermalRelay(master)) edge.role = Pass;
					else if (protects && master != b.e && !b.main) edge.role = Pass;
					else if (protects || b.var < 0) edge.role = Protection;
					else edge.role = Hand;
					add(edge);
				}
				for (const auto &de : std::as_const(nets.m_devices)) {
					Element *e = de.second;
					for (Terminal *t : e->terminals()) m_at[nets.of(t)] << e;
					if (isSource(e))
						for (Terminal *t : e->terminals())
							if (!isEarthName(t->name())) m_sources << nets.of(t);
					if (!m_followed.contains(e)) addPlain(e);
				}
				for (Terminal *t : std::as_const(nets.m_open_reports)) m_open << nets.of(t);
				findInfeeds();
				findBuses();
			}

				/// the potentials of the terminals that feed @p motor: not
				/// its earth, nor its thermistor and brake when the
				/// windings are named
			QSet<int> supplyOf(Element *motor)
			{
				static const QRegularExpression winding(QStringLiteral("^[UVW][1-4]?$"),
														QRegularExpression::CaseInsensitiveOption);
				QList<Terminal *> own = motor->terminals(), windings;
				for (Terminal *t : std::as_const(own))
					if (t->name().trimmed().contains(winding)) windings << t;
				if (!windings.isEmpty()) own = windings;
				QSet<int> found;
				for (Terminal *t : std::as_const(own)) {
					const int n = m_nets.of(t);
					if (!m_nets.m_net_wires.contains(n) || isEarthName(t->name())) continue;
					bool earthed = false;
					for (const QString &name : m_nets.m_names.value(n)) earthed |= isEarthName(name);
					for (Element *e : m_at.value(n)) earthed |= isEarth(e);
					if (!earthed) found << n;
				}
				return found;
			}

			State protection(int net, const QSet<Element *> &motor) const
			{
				const QSet<int> near = flood({net}, {Protection});
				if (near.intersects(m_sources) || near.intersects(m_buses)) return Missing;
				const QSet<Element *> next = devices(near, Protection);
				for (int i : edgesAt(near)) {
					const Edge &edge = m_edges.at(i);
					if (edge.role != Protection || (near.contains(edge.a) && near.contains(edge.b))) continue;
						// its other side must lead to the supply: a device
						// beside the motor on the same bus protects another
					const QSet<int> far = flood({near.contains(edge.a) ? edge.b : edge.a}, {}, edge.e);
					if (far.contains(net)) continue;
					if (supplied(far) || far.intersects(m_open)) return Present;
						// a bus with no source drawn: the other protective
						// devices are on the far side only
					QSet<Element *> beyond = devices(far, Protection);
					beyond.remove(edge.e);
					if (next.size() == 1 && !beyond.isEmpty()) return Present;
				}
				return alone(near, motor) ? Neutral : Unknown;
			}

			State control(int net, const QSet<Element *> &motor, bool is_protected) const
			{
					// switched by hand, by a device that switches nothing else
				const QSet<int> by_hand = flood({net}, {Contactor, Hand});
				if (!supplied(by_hand) && onlyMotor(by_hand, motor)
					&& !devices(by_hand, Hand).isEmpty())
					return Present;

				const QSet<int> near = flood({net}, {Contactor});
				if (supplied(near)) return Missing;
				if (near.intersects(m_open)) return Unknown;
				const bool switched = !devices(near, Contactor).isEmpty();
				if (supplied(flood({net}, {})))
					return switched ? Present : Unknown;
					// no supply drawn: on a bus the contactor met may be the
					// one of another motor
				if (switched) return devices(near, Protection).size() <= 1 ? Present : Unknown;
				if (alone(near, motor)) return Neutral;
				return is_protected && !stopped(near, motor) ? Missing : Unknown;
			}

				/// the motor circuit-breaker which feeds @p motor alone, if any
			Element *motorBreaker(int net, const QSet<Element *> &motor) const
			{
				const QSet<int> near = flood({net}, {Contactor, Hand, Protection});
				if (!supplied(near) && onlyMotor(near, motor))
					for (Element *e : devices(near, Protection))
						if (isMotorBreaker(e)) return e;
				return nullptr;
			}

				/// what the terminals of a motor say together: one phase is
				/// enough, since a neutral is seldom protected or switched
			static State together(const QList<State> &states)
			{
				if (states.contains(Present)) return Present;
				if (states.contains(Unknown)) return Unknown;
				const auto missing = states.count(Missing);
				return missing && missing >= qMin<qsizetype>(2, states.size()) ? Missing : Unknown;
			}

		private:
			static bool isEarthName(const QString &name)
			{
				static const QRegularExpression earth(QStringLiteral("^(PE|PEN|GND|⏚)$"),
													  QRegularExpression::CaseInsensitiveOption);
				return name.trimmed().contains(earth);
			}

			enum Role {Pass, Protection, Contactor, Hand};
			struct Edge { int a; int b; Role role; Element *e; };

			void add(const Edge &edge)
			{
				if (edge.a < 0 || edge.b < 0 || edge.a == edge.b) return;
				m_adj[edge.a] << int(m_edges.size());
				m_adj[edge.b] << int(m_edges.size());
				m_edges << edge;
				m_followed << edge.e;
			}

			void addPlain(Element *e)
			{
				const ElementData data = e->elementData();
				Role role = Pass;
				if (data.m_type == ElementData::Slave) {
						// a main contact not linked to its contactor
					if (data.m_slave_type != ElementData::Power || !e->linkedElements().isEmpty()) return;
					role = Contactor;
				}
				else if (data.m_type != ElementData::Simple || isSource(e) || isMotor(e)) return;
				else if (isStripTerminal(e)) role = Pass;
				else if (isFuse(e) || isBreaker(e)) role = Protection;
				else if (isDrive(e)) {
					addDrive(e);
					return;
				}
				else if (isHandSwitch(e)) role = Hand;
				else return;
				for (const Pair &p : pairsOf(e))
					add({m_nets.of(p.a), m_nets.of(p.b), role, e});
			}

				/// every supply terminal of a drive to every motor terminal:
				/// by their names, else those at the top to those at the bottom
			void addDrive(Element *e)
			{
				static const QRegularExpression in(QStringLiteral("^([123]?L[123]?|[RSTN]|[135])$"),
												   QRegularExpression::CaseInsensitiveOption);
				static const QRegularExpression out(QStringLiteral("^([UVW][12]?|T[123]|[246])$"),
													QRegularExpression::CaseInsensitiveOption);
				QList<Terminal *> ins, outs, top, bottom;
				for (Terminal *t : e->terminals()) {
					const QString name = t->name().trimmed();
					if (name.contains(in)) ins << t;
					else if (name.contains(out)) outs << t;
					if (t->orientation() == Qet::North) top << t;
					else if (t->orientation() == Qet::South) bottom << t;
				}
				if (ins.isEmpty() || outs.isEmpty()) {
					ins = top;
					outs = bottom;
				}
				for (Terminal *a : std::as_const(ins))
					for (Terminal *b : std::as_const(outs))
						add({m_nets.of(a), m_nets.of(b), Contactor, e});
			}

				/// the side of a protective device, a contactor, a drive or
				/// a switch that has wires and no other symbol, as an infeed
				/// is drawn
			void findInfeeds()
			{
				for (const Edge &edge : std::as_const(m_edges)) {
					if (edge.role == Pass) continue;
					for (int side : {edge.a, edge.b}) {
						const QSet<int> nets = flood({side}, {}, edge.e);
						bool wired = false;
						for (int n : nets) wired |= m_nets.m_net_wires.contains(n);
						if (wired && alone(nets, {edge.e})) m_infeeds += nets;
					}
				}
			}

				/// a bus with no source drawn: whatever is on it leads to
				/// loads only, and two protective devices or more do, one of
				/// them to a motor. So the bus is what feeds them. With
				/// anything else on it (a drive, a transformer) the supply
				/// may come through that, and nothing is concluded
			void findBuses()
			{
				QSet<int> done;
				for (const Edge &first : std::as_const(m_edges)) {
					if (first.role != Protection) continue;
					for (int side : {first.a, first.b}) {
						if (done.contains(side)) continue;
						const QSet<int> bus = flood({side}, {Protection, Contactor, Hand});
						done += bus;
						if (isBus(bus)) m_buses += bus;
					}
				}
			}

			bool isBus(const QSet<int> &bus) const
			{
				for (int n : bus)
					for (Element *e : m_at.value(n))
						if (!m_followed.contains(e) && !isMotor(e) && !isEarth(e)) return false;
				QSet<Element *> feeding;
				bool motor = false;
				for (int i : edgesAt(bus)) {
					const Edge &edge = m_edges.at(i);
					if (bus.contains(edge.a) && bus.contains(edge.b)) continue;
					const QSet<int> far = flood({bus.contains(edge.a) ? edge.b : edge.a}, {}, edge.e);
					QSet<Element *> others = devices(far, Protection);
					others.remove(edge.e);
					if (far.intersects(bus) || supplied(far) || far.intersects(m_open) || !others.isEmpty())
						return false;
					bool load = false, to_motor = false;
					for (int n : far)
						for (Element *e : m_at.value(n)) {
							load |= !m_followed.contains(e);
							to_motor |= isMotor(e);
						}
					if (!load || (edge.role != Protection && !to_motor)) return false;
					if (edge.role != Protection) continue;
					feeding << edge.e;
					motor |= to_motor;
				}
				return motor && feeding.size() >= 2;
			}

			bool supplied(const QSet<int> &nets) const
			{
				return nets.intersects(m_sources) || nets.intersects(m_infeeds) || nets.intersects(m_buses);
			}

				/// the nets reached from @p start, not through the devices
				/// of the roles @p cut nor through @p skip
			QSet<int> flood(const QSet<int> &start, const QSet<int> &cut, Element *skip = nullptr) const
			{
				QSet<int> seen = start;
				QList<int> todo(start.cbegin(), start.cend());
				while (!todo.isEmpty()) {
					const int n = todo.takeLast();
					for (int i : m_adj.value(n)) {
						const Edge &edge = m_edges.at(i);
						if (edge.e == skip || cut.contains(edge.role)) continue;
						const int m = edge.a == n ? edge.b : edge.a;
						if (!seen.contains(m)) {seen << m; todo << m;}
					}
				}
				return seen;
			}

			QSet<int> edgesAt(const QSet<int> &nets) const
			{
				QSet<int> found;
				for (int n : nets)
					for (int i : m_adj.value(n)) found << i;
				return found;
			}

			QSet<Element *> devices(const QSet<int> &nets, Role role) const
			{
				QSet<Element *> found;
				for (int i : edgesAt(nets))
					if (m_edges.at(i).role == role) found << m_edges.at(i).e;
				return found;
			}

				/// no symbol on @p nets but @p own
			bool alone(const QSet<int> &nets, const QSet<Element *> &own) const
			{
				for (int n : nets)
					for (Element *e : m_at.value(n)) if (!own.contains(e)) return false;
				return true;
			}

				/// no load on @p nets but @p motor, nor a contactor, which
				/// may lead to another one
			bool onlyMotor(const QSet<int> &nets, const QSet<Element *> &motor) const
			{
				return !stopped(nets, motor) && devices(nets, Contactor).isEmpty();
			}

				/// a symbol on @p nets the circuit is not followed through:
				/// a load, or a device not recognised
			bool stopped(const QSet<int> &nets, const QSet<Element *> &motor) const
			{
				for (int n : nets)
					for (Element *e : m_at.value(n))
						if (!motor.contains(e) && !m_followed.contains(e) && !isEarth(e)) return true;
				return false;
			}

			Nets &m_nets;
			QVector<Edge> m_edges;
			QHash<int, QVector<int>> m_adj;       ///< net -> edges
			QHash<int, QSet<Element *>> m_at;     ///< net -> devices
			QSet<Element *> m_followed;           ///< devices with an edge
			QSet<int> m_sources, m_infeeds, m_buses, m_open;
	};
}

/**
	@brief CircuitCheck::motors
	The motors, found by their names and folders, with no fuse or
	circuit-breaker in front, or with nothing to switch them: no
	contactor, no drive, and no switch or motor circuit-breaker of their
	own. A motor drawn as several symbols of one label in one plant and
	location is one motor. One
	with no wire is left to the check of the symbols with no wire; one
	whose supply is not followed back is counted in the note.
*/
ProjectCheck::Result CircuitCheck::motors(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::MotorCircuits;
	if (!project) return result;
	Nets nets(project);

	QList<QList<Element *>> motors;
	QHash<QString, int> known;
		// The places of each label: -M1 in +A1 and -M1 in +A2 are two motors
	QHash<QString, QSet<QString>> places_of;
	for (const auto &de : std::as_const(nets.m_devices)) {
		if (!isMotor(de.second)) continue;
		const QString label = labelOf(de.second);
		if (!label.isEmpty()) {
			const QString place = DuplicateLabels::place(de.second);
			places_of[label] << place;
			const QString key = place + QChar(0x1F) + label;
			if (known.contains(key)) {
				motors[known.value(key)] << de.second;
				continue;
			}
			known.insert(key, int(motors.size()));
		}
		motors << QList<Element *>{de.second};
	}
	if (motors.isEmpty()) return result;

	const Circuit c(nets);
	MotorFeed feed(nets, c);

	int not_followed = 0;
	for (const QList<Element *> &motor : std::as_const(motors)) {
		const QSet<Element *> symbols(motor.cbegin(), motor.cend());
		QList<MotorFeed::State> protections, controls;
		Element *breaker = nullptr;
		for (Element *e : motor)
			for (int net : feed.supplyOf(e)) {
				protections << feed.protection(net, symbols);
				controls << feed.control(net, symbols, protections.last() == MotorFeed::Present);
				if (!breaker) breaker = feed.motorBreaker(net, symbols);
			}
		if (protections.isEmpty()) continue;
		const auto protection = MotorFeed::together(protections);
		const auto control = MotorFeed::together(controls);
		QString name = shownOf(motor.first());
			// One label in two places: the lines say which is which
		const QString place = DuplicateLabels::place(motor.first());
		if (!place.isEmpty() && places_of.value(labelOf(motor.first())).size() > 1)
			name = place + (name.startsWith(QLatin1Char('-')) ? QString() : QStringLiteral("-")) + name;
		if (protection == MotorFeed::Missing && control == MotorFeed::Missing)
			result.findings << finding(project, "motor-both",
				//: %1 is a motor
				ProjectCheck::tr("%1: no protective device and no contactor or drive in front").arg(name), motor);
		else if (protection == MotorFeed::Missing)
			result.findings << finding(project, "motor-protection",
				//: %1 is a motor
				ProjectCheck::tr("%1: no fuse or circuit-breaker in front").arg(name), motor);
		else if (control == MotorFeed::Missing && breaker) {
			result.findings << finding(project, "motor-breaker-only",
				//: %1 is a motor, %2 its motor circuit-breaker
				ProjectCheck::tr("%1: protected by %2, but no contactor, drive or switch of its own in front")
					.arg(name, shownOf(breaker)), motor);
			result.findings.last().severity = ProjectCheck::Severity::Notice;
		} else if (control == MotorFeed::Missing)
			result.findings << finding(project, "motor-control",
				//: %1 is a motor
				ProjectCheck::tr("%1: no contactor, drive or switch of its own in front").arg(name), motor);
		else if (protection == MotorFeed::Unknown || control == MotorFeed::Unknown)
			++not_followed;
	}
	if (not_followed) {
		result.note = ProjectCheck::tr("%n motor(s) not checked: the supply was not followed back "
									   "(link the folio reports, or add a source symbol at the infeed)",
									   nullptr, not_followed);
		result.unchecked << result.note;
	}
	return result;
}
