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
#ifndef FORMULAVARIABLEPICKER_H
#define FORMULAVARIABLEPICKER_H

#include "../formulavariables.h"

#include <QDialog>
#include <QPointer>

class QLabel;
class QLineEdit;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

/**
	@brief The FormulaVariablePicker class
	A small window listing the variables that work in a formula field, in
	plain words, with what each gives. Double-clicking one (or Insert)
	puts it in the field at the cursor. Below the list, the formula typed
	so far is worked out with example values, and a variable that does
	not work in this field is named.

	Not modal: the field stays usable, and the result follows what is
	typed in it. The field itself stays a plain text box.
*/
class FormulaVariablePicker : public QDialog
{
	Q_OBJECT

	public:
			/// adds an "fx" button in @p edit that opens the picker
		static void attach(QLineEdit *edit, autonum::FormulaUse use);

		FormulaVariablePicker(QLineEdit *target,
							  autonum::FormulaUse use,
							  QWidget *parent = nullptr);

	private slots:
		void updatePreview();
		void updateSelection();
		void insertSelected();

	private:
		const autonum::FormulaVariable *selectedVariable() const;

		QPointer<QLineEdit> m_target;
		autonum::FormulaUse m_use;
		QList<autonum::FormulaVariable> m_variables;
		QTreeWidget *m_tree = nullptr;
		QLabel *m_description = nullptr;
		QLabel *m_formula = nullptr;
		QLabel *m_result = nullptr;
		QLabel *m_warning = nullptr;
		QSpinBox *m_number = nullptr;
		QLabel *m_number_label = nullptr;
		QPushButton *m_insert = nullptr;
};

#endif // FORMULAVARIABLEPICKER_H
