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
#ifndef SPLITWIRENUMBERSDIALOG_H
#define SPLITWIRENUMBERSDIALOG_H

#include "../utils/qetsettings.h"

#include <QDialog>
#include <QPair>

class QCheckBox;
class QRadioButton;

/**
	@brief The SplitWireNumbersDialog class
	Asks which numbers the two sides of a numbered wire take when a symbol
	that parts its potential is put on it, showing both answers drawn. The
	choice can be remembered: it is then the setting
	QetSettings::splitWireNumbers(), and the question is not asked again.
*/
class SplitWireNumbersDialog : public QDialog
{
	Q_OBJECT

	public:
			/// The wire the question is about
		struct Example {
			QString symbol;		///< Name of the symbol
			QString number;		///< Number of the old wire
				/// Numbers of the top (left) and bottom (right)
				/// side for each answer
			QPair<QString, QString> one_side;
			QPair<QString, QString> both_sides;
			bool horizontal = false;
			int wires = 0;		///< Wires cut in the step
		};

		explicit SplitWireNumbersDialog(const Example &example,
						QWidget *parent = nullptr);

		QetSettings::SplitWireNumbers choice() const;
		bool remember() const;

		static QetSettings::SplitWireNumbers ask(const Example &example,
							 QWidget *parent);

	private:
		QRadioButton *m_one_side_rb;
		QRadioButton *m_both_sides_rb;
		QCheckBox *m_remember_cb;
};

#endif // SPLITWIRENUMBERSDIALOG_H
