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
#include <QList>

class QButtonGroup;
class QCheckBox;

/**
	@brief The SplitWireNumbersDialog class
	Asks which numbers the two sides of a numbered wire take when a symbol
	that parts its potential is put on it, showing each answer drawn. The
	choice can be remembered: it is then the setting
	QetSettings::splitWireNumbers(), and the question is not asked again.
*/
class SplitWireNumbersDialog : public QDialog
{
	Q_OBJECT

	public:
			/// One answer and the numbers it gives
		struct Answer {
			QetSettings::SplitWireNumbers numbers =
				QetSettings::SplitWireNumbers::Keep;
			QString first;		///< Top or left side
			QString second;		///< Bottom or right side
				/// false: a frozen number forbids it
			bool possible = true;
		};

			/// The wire the question is about
		struct Example {
			QString symbol;		///< Name of the symbol
			QString number;		///< Number of the old wire
			bool horizontal = false;
			int wires = 0;		///< Wires cut in the step
			QList<Answer> answers;
				/// The answer ticked when the dialog opens
			QetSettings::SplitWireNumbers proposed =
				QetSettings::SplitWireNumbers::FirstKeeps;
		};

		explicit SplitWireNumbersDialog(const Example &example,
						QWidget *parent = nullptr);

		QetSettings::SplitWireNumbers choice() const;
		bool remember() const;

		static QetSettings::SplitWireNumbers ask(const Example &example,
							 QWidget *parent);

	private:
		QButtonGroup *m_answers;
		QCheckBox *m_remember_cb;
};

#endif // SPLITWIRENUMBERSDIALOG_H
