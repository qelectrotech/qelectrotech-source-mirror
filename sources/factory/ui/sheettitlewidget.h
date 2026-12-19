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
#ifndef SHEETTITLEWIDGET_H
#define SHEETTITLEWIDGET_H

#include <factory/ui/tablevariables.h>

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;

/**
	@brief The SheetTitleWidget class
	The sheet title of a dialog which puts a table or a terminal plan
	on sheets: the text to put on every one of those sheets, the
	variables of the list beside it in a dropdown of their own -- the
	names the table gives those informations, the variables never
	translated -- and a line saying at once when a variable typed by
	 hand is one this list does not have.
*/
class SheetTitleWidget : public QWidget
{
	Q_OBJECT

	public:
		explicit SheetTitleWidget(QWidget *parent = nullptr);

			/// The title as it was typed, without the spaces around
			/// it: an empty string means the sheets keep the title
			/// they have
		QString title() const;
		void setTitle(const QString &title);

			/// Offer these variables in the dropdown. The checkbox
			/// and the dropdown are left out of the row when there
			/// is none to offer
		void setVariables(const QVector<TableVariables::Variable> &variables);
			/// @return the key of every variable the dropdown offers
		QStringList offeredKeys() const {return m_offered_keys;}

	private:
			/// Write @p variable into the field at the cursor, with a
			/// space in front of it when the text before it needs one
		void insertVariable(const QString &variable);
			/// Say which variable of @p title this list does not have
		void checkVariables(const QString &title);

	private:
		QLineEdit *m_title_le = nullptr;
		QCheckBox *m_insert_variable_cb = nullptr;
		QComboBox *m_variable_cb = nullptr;
		QLabel *m_warning = nullptr;
		QStringList m_offered_keys;
};

#endif // SHEETTITLEWIDGET_H
