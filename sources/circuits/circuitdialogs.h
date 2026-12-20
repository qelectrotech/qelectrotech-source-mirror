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
#ifndef CIRCUITDIALOGS_H
#define CIRCUITDIALOGS_H

#include "circuittype.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;

/**
	Insert circuit instance: which type, which value set, the designation,
	and any value typed for this instance alone
*/
class CircuitInstanceDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit CircuitInstanceDialog(const CircuitSet &circuits, QWidget *parent = nullptr);

			/// The instance chosen, with a new uuid; its folio and origin
			/// are the caller's to set
		CircuitInstance instance() const;
		const CircuitType *type() const;

			/// For the tests and the scripting: what the dialog shows
		void setType(const QUuid &type);
		void setValueSet(const QString &name);
		void setDesignation(const QString &designation);
		void setValue(const QString &variable, const QString &value);

	private:
		void fillTypes();
		void typeChanged();
		void valueSetChanged();

		CircuitSet m_circuits;
		QUuid m_uuid;
		QComboBox *m_type = nullptr;
		QComboBox *m_value_set = nullptr;
		QLineEdit *m_designation = nullptr;
		QTableWidget *m_values = nullptr;
		QPushButton *m_ok = nullptr;
			/// The values typed in the table, by variable: kept when
			/// another value set is picked
		QHash<QString, QString> m_typed;
		bool m_filling = false;
};

/**
	Circuit types: each type's value sets (a column per set, a row per
	variable, the default first) and its ports, and deleting a type no
	instance uses. Gives the whole set back; the caller pushes it as one
	CircuitSetCommand.
*/
class CircuitTypesDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit CircuitTypesDialog(const CircuitSet &circuits, QWidget *parent = nullptr);
		CircuitSet circuits() const;

	private:
		void fillTypeList();
		void showType(int row);
		void storeShownType();
		void addValueSet();
		void removeValueSet();
		void renameType();
		void deleteType();

		CircuitSet m_circuits;
		int m_shown = -1;
		bool m_filling = false;
		QListWidget *m_types = nullptr;
		QTableWidget *m_sets = nullptr;
		QTableWidget *m_ports = nullptr;
		QLabel *m_usage = nullptr;
		QPushButton *m_delete = nullptr;
		QPushButton *m_remove_set = nullptr;
};

#endif // CIRCUITDIALOGS_H
