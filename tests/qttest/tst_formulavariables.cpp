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
#include "qetapptest.h"
#include "autoNum/assignvariables.h"
#include "autoNum/formulavariables.h"
#include "bordertitleblock.h"

#include <QStandardPaths>
#include <QtTest>

using namespace autonum;

/**
	The list of short-form variables a picker shows must be the list
	AssignVariables really works out, and say where each one works.
	Each check resolves the variable the way a label or wire formula is
	resolved, so a variable renamed or removed there fails here.
*/
class tst_formulavariables : public QObject
{
	Q_OBJECT

	static FormulaContext contextFor(FormulaUse use)
	{
		FormulaContext c;
		c.folio = QStringLiteral("=A1/3");
		c.folio_title = QStringLiteral("Motor starter");
		c.folio_index = 2;
		c.folio_total = 5;
		c.plant = QStringLiteral("A1");
		c.locmach = QStringLiteral("P2");
		if (use == FormulaUse::ElementLabel) {
			c.has_element = true;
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

	static sequentialNumbers counters()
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

private slots:
	void initTestCase() {QStandardPaths::setTestModeEnabled(true);}

	void everyTokenIsUniqueAndDescribed()
	{
		QSet<QString> seen;
		for (const FormulaVariable &v : formulaVariables()) {
			QVERIFY2(v.token.startsWith(QLatin1Char('%')), qPrintable(v.token));
			QVERIFY2(!seen.contains(v.token), qPrintable(v.token));
			seen << v.token;
			QVERIFY2(!v.label.isEmpty(), qPrintable(v.token));
			QVERIFY2(!v.description.isEmpty(), qPrintable(v.token));
			QVERIFY2(!v.example.isEmpty(), qPrintable(v.token));
			QVERIFY2(v.uses != FormulaUses(), qPrintable(v.token));
		}
	}

		// A variable is listed for a use exactly when a formula of that use
		// has it replaced.
	void listedExactlyWhereItIsWorkedOut_data()
	{
		QTest::addColumn<int>("use");
		QTest::newRow("symbol label") << int(FormulaUse::ElementLabel);
		QTest::newRow("wire text") << int(FormulaUse::WireText);
		QTest::newRow("reference") << int(FormulaUse::Reference);
	}
	void listedExactlyWhereItIsWorkedOut()
	{
		QFETCH(int, use);
		const FormulaUse u = static_cast<FormulaUse>(use);
		for (const FormulaVariable &v : formulaVariables()) {
				// %autonum is worked out by the title block, below
			if (v.token == QLatin1String("%autonum")) {
				continue;
			}
			sequentialNumbers seq = u == FormulaUse::Reference
					? sequentialNumbers() : counters();
			const QString formula = v.text(1);
			const QString out = AssignVariables::formulaToLabel(
						formula, seq, contextFor(u));
			QVERIFY2((out != formula) == v.worksIn(u),
					 qPrintable(QStringLiteral("%1: gives \"%2\", listed as %3")
								.arg(formula, out,
									 v.worksIn(u) ? "working" : "not working")));
		}
	}

	void valuesAreTheOnesShownAsExamples()
	{
		sequentialNumbers seq = counters();
		const FormulaContext wire = contextFor(FormulaUse::WireText);
		QCOMPARE(AssignVariables::formulaToLabel(QStringLiteral("%wc"), seq, wire),
				 QStringLiteral("BU"));
		QCOMPARE(AssignVariables::formulaToLabel(QStringLiteral("%seqt_1"), seq, wire),
				 QStringLiteral("03"));
		QCOMPARE(AssignVariables::formulaToLabel(QStringLiteral("%seqa_1"), seq, wire),
				 QStringLiteral("C"));
	}

	void folioNumberFieldWorksOutItsVariables()
	{
		BorderTitleBlock border;
		border.setFolio(QStringLiteral("%autonum-%id/%total"));
		border.setFolioData(2, 5, QStringLiteral("X"), DiagramContext());
		QCOMPARE(border.finalfolio(), QStringLiteral("X-2/5"));
		for (const QString &token : {QStringLiteral("%autonum"),
									 QStringLiteral("%id"),
									 QStringLiteral("%total")}) {
			bool found = false;
			for (const FormulaVariable &v : formulaVariables(FormulaUse::FolioNumber)) {
				found = found || v.token == token;
			}
			QVERIFY2(found, qPrintable(token));
		}
	}

	void numberedVariablesTakeTheirNumber()
	{
		for (const FormulaVariable &v : formulaVariables()) {
			if (v.numbered) {
				QVERIFY(v.token.endsWith(QLatin1Char('_')));
				QCOMPARE(v.text(3), v.token + QStringLiteral("3"));
			} else {
				QCOMPARE(v.text(3), v.token);
			}
		}
	}
};

int main(int argc, char **argv)
{
	QStandardPaths::setTestModeEnabled(true);
	return QetAppTest::run<tst_formulavariables>(argc, argv);
}

#include "tst_formulavariables.moc"
