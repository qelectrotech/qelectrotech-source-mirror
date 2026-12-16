// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "formulavariables.h"
#include "assignvariables.h"

#include <QCoreApplication>
#include <algorithm>

namespace autonum
{
	QString FormulaVariable::text(int number) const
	{
		return numbered ? token + QString::number(number) : token;
	}

	/**
		@brief formulaVariables
		Keep this in step with AssignVariables (assignvariables.cpp) and
		BorderTitleBlock::setFolioData(): tst_formulavariables checks that
		each token here is replaced by them, so a variable removed or
		renamed there fails the test until the list follows.
	*/
	QList<FormulaVariable> formulaVariables()
	{
		const FormulaUses everywhere =
				FormulaUse::ElementLabel | FormulaUse::WireText
				| FormulaUse::Reference;
		const FormulaUses numbering =
				FormulaUse::ElementLabel | FormulaUse::WireText;

		QList<FormulaVariable> list;
		QString group;
		auto add = [&list, &group](const QString &token, const QString &label,
						   const QString &description, FormulaUses uses,
						   const QString &example, bool numbered = false)
		{
			FormulaVariable v;
			v.group = group;
			v.token = token;
			v.label = label;
			v.description = description;
			v.uses = uses;
			v.example = example;
			v.numbered = numbered;
			list << v;
		};

			// The folio the text is on
		group = QCoreApplication::translate("autonum::FormulaVariables", "Folio");
		add(QStringLiteral("%f"), QCoreApplication::translate("autonum::FormulaVariables", "Folio number"),
			QCoreApplication::translate("autonum::FormulaVariables", "The number of the folio: 1, 2, 3..."),
			everywhere, QStringLiteral("3"));
		add(QStringLiteral("%F"), QCoreApplication::translate("autonum::FormulaVariables", "Folio name"),
			QCoreApplication::translate("autonum::FormulaVariables", "What is written in the folio field of the title block."),
			everywhere, QStringLiteral("=A1/3"));
		add(QStringLiteral("%sf"), QCoreApplication::translate("autonum::FormulaVariables", "Folio number, other folios only"),
			QCoreApplication::translate("autonum::FormulaVariables", "The folio number, left out when the text is on that folio. "
			   "For cross references: \"/3.B2\", or \"/.B2\" on the same sheet."),
			everywhere, QStringLiteral("3"));
		add(QStringLiteral("%sF"), QCoreApplication::translate("autonum::FormulaVariables", "Folio name, other folios only"),
			QCoreApplication::translate("autonum::FormulaVariables", "The folio name, left out when the text is on that folio."),
			everywhere, QStringLiteral("=A1/3"));
		add(QStringLiteral("%id"), QCoreApplication::translate("autonum::FormulaVariables", "Folio number (position)"),
			QCoreApplication::translate("autonum::FormulaVariables", "The position of the folio in the project: 1, 2, 3..."),
			everywhere | FormulaUse::FolioNumber, QStringLiteral("3"));
		add(QStringLiteral("%total"), QCoreApplication::translate("autonum::FormulaVariables", "Number of folios"),
			QCoreApplication::translate("autonum::FormulaVariables", "How many folios the project has."),
			everywhere | FormulaUse::FolioNumber, QStringLiteral("12"));
		add(QStringLiteral("%autonum"), QCoreApplication::translate("autonum::FormulaVariables", "Automatic folio number"),
			QCoreApplication::translate("autonum::FormulaVariables", "The number the folio gets from the project's folio numbering."),
			FormulaUses(FormulaUse::FolioNumber), QStringLiteral("3"));
		add(QStringLiteral("%T"), QCoreApplication::translate("autonum::FormulaVariables", "Folio title"),
			QCoreApplication::translate("autonum::FormulaVariables", "The title of the folio."),
			everywhere, QStringLiteral("Motor starter"));
		add(QStringLiteral("%M"), QCoreApplication::translate("autonum::FormulaVariables", "Installation"),
			QCoreApplication::translate("autonum::FormulaVariables", "The installation (plant) set in the folio properties."),
			everywhere, QStringLiteral("A1"));
		add(QStringLiteral("%LM"), QCoreApplication::translate("autonum::FormulaVariables", "Location"),
			QCoreApplication::translate("autonum::FormulaVariables", "The location set in the folio properties."),
			everywhere, QStringLiteral("P2"));

			// Where a symbol is on its folio
		group = QCoreApplication::translate("autonum::FormulaVariables", "Symbol");
		add(QStringLiteral("%c"), QCoreApplication::translate("autonum::FormulaVariables", "Column"),
			QCoreApplication::translate("autonum::FormulaVariables", "The column of the folio the symbol is in."),
			FormulaUse::ElementLabel | FormulaUse::Reference,
			QStringLiteral("4"));
		add(QStringLiteral("%l"), QCoreApplication::translate("autonum::FormulaVariables", "Row"),
			QCoreApplication::translate("autonum::FormulaVariables", "The row letter of the folio the symbol is in."),
			FormulaUse::ElementLabel | FormulaUse::Reference,
			QStringLiteral("B"));
		add(QStringLiteral("%prefix"), QCoreApplication::translate("autonum::FormulaVariables", "Prefix of the symbol"),
			QCoreApplication::translate("autonum::FormulaVariables", "The label prefix of the symbol, such as K or Q."),
			FormulaUse::ElementLabel | FormulaUse::Reference,
			QStringLiteral("K"));

			// What a wire carries
		group = QCoreApplication::translate("autonum::FormulaVariables", "Wire");
		add(QStringLiteral("%wf"), QCoreApplication::translate("autonum::FormulaVariables", "Wire function"),
			QCoreApplication::translate("autonum::FormulaVariables", "The function set in the wire's properties."),
			FormulaUses(FormulaUse::WireText), QStringLiteral("Control"));
		add(QStringLiteral("%wv"), QCoreApplication::translate("autonum::FormulaVariables", "Wire voltage / protocol"),
			QCoreApplication::translate("autonum::FormulaVariables", "The voltage or protocol set in the wire's properties."),
			FormulaUses(FormulaUse::WireText), QStringLiteral("24V"));
		add(QStringLiteral("%wc"), QCoreApplication::translate("autonum::FormulaVariables", "Wire colour"),
			QCoreApplication::translate("autonum::FormulaVariables", "The colour set in the wire's properties."),
			FormulaUses(FormulaUse::WireText), QStringLiteral("BU"));
		add(QStringLiteral("%ws"), QCoreApplication::translate("autonum::FormulaVariables", "Wire section"),
			QCoreApplication::translate("autonum::FormulaVariables", "The cross-section set in the wire's properties."),
			FormulaUses(FormulaUse::WireText), QStringLiteral("1.5"));
		add(QStringLiteral("%wt"), QCoreApplication::translate("autonum::FormulaVariables", "Wire type"),
			QCoreApplication::translate("autonum::FormulaVariables", "The kind of wire, such as H07V-K."),
			FormulaUses(FormulaUse::WireText), QStringLiteral("H07V-K"));
		add(QStringLiteral("%wb"), QCoreApplication::translate("autonum::FormulaVariables", "Cable"),
			QCoreApplication::translate("autonum::FormulaVariables", "The cable the wire is a core of."),
			FormulaUses(FormulaUse::WireText), QStringLiteral("W1"));

			// Counters. The number after the token picks which counter of
			// the numbering rule is meant: the first, the second...
		group = QCoreApplication::translate("autonum::FormulaVariables", "Counters");
		add(QStringLiteral("%sequ_"), QCoreApplication::translate("autonum::FormulaVariables", "Counter"),
			QCoreApplication::translate("autonum::FormulaVariables", "A running number: 1, 2, 3... The number after it says "
			   "which counter of the numbering rule is meant."),
			numbering, QStringLiteral("7"), true);
		add(QStringLiteral("%sequf_"), QCoreApplication::translate("autonum::FormulaVariables", "Counter, separate for each folio"),
			QCoreApplication::translate("autonum::FormulaVariables", "A running number that each folio counts on its own."),
			numbering, QStringLiteral("2"), true);
		add(QStringLiteral("%seqt_"), QCoreApplication::translate("autonum::FormulaVariables", "Counter, two digits"),
			QCoreApplication::translate("autonum::FormulaVariables", "A running number written with two digits: 01, 02, 03..."),
			numbering, QStringLiteral("03"), true);
		add(QStringLiteral("%seqtf_"), QCoreApplication::translate("autonum::FormulaVariables", "Counter, two digits, separate for each folio"),
			QCoreApplication::translate("autonum::FormulaVariables", "Two digits (01, 02...), counted on its own by each folio."),
			numbering, QStringLiteral("03"), true);
		add(QStringLiteral("%seqh_"), QCoreApplication::translate("autonum::FormulaVariables", "Counter, three digits"),
			QCoreApplication::translate("autonum::FormulaVariables", "A running number written with three digits: 001, 002..."),
			numbering, QStringLiteral("003"), true);
		add(QStringLiteral("%seqhf_"), QCoreApplication::translate("autonum::FormulaVariables", "Counter, three digits, separate for each folio"),
			QCoreApplication::translate("autonum::FormulaVariables", "Three digits (001, 002...), counted on its own by each folio."),
			numbering, QStringLiteral("003"), true);
		add(QStringLiteral("%seqa_"), QCoreApplication::translate("autonum::FormulaVariables", "Letter counter"),
			QCoreApplication::translate("autonum::FormulaVariables", "A running letter: A, B, C..."),
			numbering, QStringLiteral("C"), true);
		add(QStringLiteral("%seqw_"), QCoreApplication::translate("autonum::FormulaVariables", "Counter that starts over"),
			QCoreApplication::translate("autonum::FormulaVariables", "A running number that goes back to its start after the "
			   "limit set in the numbering rule."),
			numbering, QStringLiteral("2"), true);
		return list;
	}

	QList<FormulaVariable> formulaVariables(FormulaUse use)
	{
		QList<FormulaVariable> list;
		for (const FormulaVariable &v : formulaVariables()) {
			if (v.worksIn(use)) {
				list << v;
			}
		}
		return list;
	}
}

namespace autonum
{
	QString formulaUseName(FormulaUse use)
	{
		switch (use) {
			case FormulaUse::ElementLabel:
				return QCoreApplication::translate("autonum::FormulaVariables", "a symbol's label");
			case FormulaUse::WireText:
				return QCoreApplication::translate("autonum::FormulaVariables", "a wire's text");
			case FormulaUse::Reference:
				return QCoreApplication::translate("autonum::FormulaVariables", "cross reference and folio report texts");
			case FormulaUse::FolioNumber:
				return QCoreApplication::translate("autonum::FormulaVariables", "the folio number field");
		}
		return QString();
	}

	namespace
	{
			/// the values every example in formulaVariables() is read from
		FormulaContext sampleContext(FormulaUse use)
		{
			FormulaContext c;
			c.folio = QStringLiteral("=A1/3");
			c.folio_title = QStringLiteral("Motor starter");
			c.folio_index = 2;
			c.folio_total = 12;
			c.plant = QStringLiteral("A1");
			c.locmach = QStringLiteral("P2");
			if (use == FormulaUse::ElementLabel || use == FormulaUse::Reference) {
				c.has_element = true;
				c.element_position = DiagramPosition(QStringLiteral("B"), 4);
				c.element_prefix = QStringLiteral("K");
			}
			if (use == FormulaUse::WireText) {
				c.has_conductor = true;
				c.wire_function = QStringLiteral("Control");
				c.wire_tension_protocol = QStringLiteral("24V");
				c.wire_color = QStringLiteral("BU");
				c.wire_section = QStringLiteral("1.5");
				c.wire_type = QStringLiteral("H07V-K");
				c.wire_cable = QStringLiteral("W1");
			}
			return c;
		}

		sequentialNumbers sampleCounters()
		{
			sequentialNumbers s;
			s.unit << QStringLiteral("7");
			s.wrap << QStringLiteral("2");
			s.unit_folio << QStringLiteral("2");
			s.ten << QStringLiteral("03");
			s.ten_folio << QStringLiteral("03");
			s.hundred << QStringLiteral("003");
			s.hundred_folio << QStringLiteral("003");
			s.alpha << QStringLiteral("C");
			return s;
		}
	}

	QString previewFormula(const QString &formula, FormulaUse use)
	{
		sequentialNumbers counters = use == FormulaUse::Reference
				|| use == FormulaUse::FolioNumber
				? sequentialNumbers() : sampleCounters();
		QString text = formula;
			// the title block works these out itself, not AssignVariables:
			// the folio's own number, then the folio number field's
		if (use == FormulaUse::FolioNumber) {
			text.replace(QLatin1String("%autonum"), QStringLiteral("3"));
			text.replace(QLatin1String("%id"), QStringLiteral("3"));
			text.replace(QLatin1String("%total"), QStringLiteral("12"));
			return text;
		}
		return AssignVariables::formulaToLabel(
					text, counters, sampleContext(use));
	}

	QStringList misplacedVariables(const QString &formula, FormulaUse use)
	{
			// longest first, so "%total" is not read as "%T" and "%seqt_"
			// not as "%seq"
		QList<FormulaVariable> all = formulaVariables();
		std::sort(all.begin(), all.end(),
				  [](const FormulaVariable &a, const FormulaVariable &b) {
			return a.token.size() > b.token.size();
		});
		QStringList found;
		int i = 0;
		while ((i = formula.indexOf(QLatin1Char('%'), i)) != -1) {
			bool matched = false;
			for (const FormulaVariable &v : all) {
				if (!formula.mid(i).startsWith(v.token)) {
					continue;
				}
					// like AssignVariables, "%T" is only the title when no
					// letter, digit or underscore follows ("%Title" is not)
				if (v.token == QLatin1String("%T")) {
					const int next = i + v.token.size();
					if (next < formula.size()
						&& (formula.at(next).isLetterOrNumber()
							|| formula.at(next) == QLatin1Char('_'))) {
						continue;
					}
				}
				int length = v.token.size();
				if (v.numbered) {
					int digits = 0;
					while (i + length + digits < formula.size()
						   && formula.at(i + length + digits).isDigit()) {
						++digits;
					}
					if (digits == 0) {
						continue;
					}
					length += digits;
				}
				if (!v.worksIn(use)) {
					const QString text = formula.mid(i, length);
					if (!found.contains(text)) {
						found << text;
					}
				}
				i += length;
				matched = true;
				break;
			}
			if (!matched) {
				++i;
			}
		}
		return found;
	}
}
