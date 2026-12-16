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
#ifndef FORMULAVARIABLES_H
#define FORMULAVARIABLES_H

#include <QFlags>
#include <QList>
#include <QString>
#include <QStringList>

namespace autonum
{
	/**
		@brief The FormulaUse enum
		Where a formula is typed, which decides which variables mean
		something in it. A variable is valid in every use it lists.
	*/
	enum class FormulaUse
	{
			/// the label formula of a symbol (auto-numbering of symbols)
		ElementLabel = 1,
			/// the text formula of a wire (auto-numbering of wires)
		WireText = 2,
			/// a text on a folio that names the folio or another place:
			/// cross reference and folio report texts
		Reference = 4,
			/// the folio number field of the title block
		FolioNumber = 8
	};
	Q_DECLARE_FLAGS(FormulaUses, FormulaUse)

	/**
		@brief The FormulaVariable struct
		One short-form variable (%f, %wc, %seqf_1...) that
		AssignVariables::formulaToLabel() replaces, in words a user
		reads. The braced %{...} variables are not here: they are listed
		by QETInformation.
	*/
	struct FormulaVariable
	{
			/// what is typed: "%wc". For a numbered variable the part
			/// before the number: "%sequ_"
		QString token;
			/// the heading a picker lists it under, translated: "Wire"
		QString group;
			/// a short name, translated: "Wire colour"
		QString label;
			/// one line on what it gives, translated
		QString description;
			/// the uses it works in
		FormulaUses uses;
			/// true when a number follows the token ("%sequ_1")
		bool numbered = false;
			/// what the variable gives, for a hint; not translated
		QString example;

			/// @return the text to put in a formula; for a numbered
			/// variable @p number follows the token
		QString text(int number = 1) const;
			/// @return true when @p use is one of the uses
		bool worksIn(FormulaUse use) const { return uses.testFlag(use); }
	};

	/// @return every short-form variable, in the order a picker shows them
	QList<FormulaVariable> formulaVariables();
	/// @return the variables that work in @p use
	QList<FormulaVariable> formulaVariables(FormulaUse use);

	/// @return where @p use is, as a user says it: "a wire's text"
	QString formulaUseName(FormulaUse use);

	/**
		@brief previewFormula
		@return @p formula worked out for @p use by AssignVariables with
		fixed example values (the ones each variable lists as its
		example), so a user sees what a formula gives before using it
	*/
	QString previewFormula(const QString &formula, FormulaUse use);

	/**
		@brief misplacedVariables
		@return the short-form variables in @p formula that do not work
		in @p use, in the order typed, each once: "%wc" typed in a
		symbol's label formula is left as it is, and the user sees that
		only when the label comes out wrong
	*/
	QStringList misplacedVariables(const QString &formula, FormulaUse use);
}

Q_DECLARE_OPERATORS_FOR_FLAGS(autonum::FormulaUses)

#endif // FORMULAVARIABLES_H
