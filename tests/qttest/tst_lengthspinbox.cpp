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
#include "qetapptest.h"

#include "editor/ui/lengthspinbox.h"

#include <QLineEdit>
#include <QSignalSpy>

/**
	Issue #2169, stage 1 (SYMBOL-TRUE-SIZE-SCOPE.md): with the setting
	"Show sizes in millimetres" the position and size fields of the symbol
	editor show and take mm; value() stays in px, as the symbol is saved.
	Off by default: px as before.
*/
class tst_lengthspinbox : public QObject
{
	Q_OBJECT

	static LengthSpinBox *box(QObject *parent)
	{
		auto *sb = new LengthSpinBox();
		sb->setParent(qobject_cast<QWidget *>(parent));
		sb->setLocale(QLocale::c());
		sb->setRange(-5000, 5000);
		sb->setDecimals(2);
		return sb;
	}

	private slots:
		void offByDefault()
		{
			QVERIFY(!LengthSpinBox::sizesInMm());
			LengthSpinBox::setSizesInMm(true);
			QVERIFY(LengthSpinBox::sizesInMm());
			LengthSpinBox::setSizesInMm(false);
			QVERIFY(!LengthSpinBox::sizesInMm());
		}

		void pixelsAsBefore()
		{
			QWidget parent;
			LengthSpinBox *sb = box(&parent);
			sb->setValue(36);
			QCOMPARE(sb->text(), QStringLiteral("36.00px"));
			QCOMPARE(sb->singleStep(), 1.0);
		}

			/// The rectangle of the report: 36 px is 18 mm at 2 px/mm,
			/// 9 mm in a project drawn to scale at M = 2.5 mm
		void showsMillimetres()
		{
			QWidget parent;
			LengthSpinBox *sb = box(&parent);
			sb->setValue(36);
			sb->setUnit(true, 2.0);
			QCOMPARE(sb->text(), QStringLiteral("18.00mm"));
			QCOMPARE(sb->value(), 36.0);
			QCOMPARE(sb->singleStep(), 2.0);
			sb->setUnit(true, 4.0);
			QCOMPARE(sb->text(), QStringLiteral("9.00mm"));
			sb->setUnit(false, 4.0);
			QCOMPARE(sb->text(), QStringLiteral("36.00px"));
			QCOMPARE(sb->singleStep(), 1.0);
		}

			/// Typing 36 mm stores 72 px: what #2169 wanted
		void takesMillimetres()
		{
			QWidget parent;
			LengthSpinBox *sb = box(&parent);
			sb->setUnit(true, 2.0);
			sb->findChild<QLineEdit *>()->setText(QStringLiteral("36mm"));
			sb->interpretText();
			QCOMPARE(sb->value(), 72.0);
			sb->setUnit(true, 4.0);
			sb->findChild<QLineEdit *>()->setText(QStringLiteral("18.1mm"));
			sb->interpretText();
			QCOMPARE(sb->value(), 72.4);
		}

			/// Showing a value in mm and leaving the field does not move
			/// the part by the rounding of the mm text
		void unchangedTextKeepsValue()
		{
			QWidget parent;
			LengthSpinBox *sb = box(&parent);
			sb->setValue(36.25);
			QSignalSpy changed(sb, &QDoubleSpinBox::valueChanged);
			sb->setUnit(true, 4.0);
			QCOMPARE(sb->text(), QStringLiteral("9.06mm"));
			sb->interpretText();
			QCOMPARE(sb->value(), 36.25);
			sb->setUnit(true, 2.0);
			sb->interpretText();
			QCOMPARE(sb->value(), 36.25);
			QCOMPARE(changed.count(), 0);
		}

			/// The range is in px: a mm value is checked once converted
		void rangeCheckedInPixels()
		{
			QWidget parent;
			LengthSpinBox *sb = box(&parent);
			sb->setRange(1, 10000);
			sb->setUnit(true, 4.0);
			QString text = QStringLiteral("0.5mm");
			int pos = 3;
			QCOMPARE(sb->validate(text, pos), QValidator::Acceptable);
			sb->findChild<QLineEdit *>()->setText(text);
			sb->interpretText();
			QCOMPARE(sb->value(), 2.0);

			sb->setRange(-5000, 5000);
			sb->setUnit(true, 2.0);
			text = QStringLiteral("3000mm");
			QCOMPARE(sb->validate(text, pos), QValidator::Intermediate);
			text = QStringLiteral("2500mm");
			QCOMPARE(sb->validate(text, pos), QValidator::Acceptable);
			text = QStringLiteral("abc");
			QCOMPARE(sb->validate(text, pos), QValidator::Invalid);
		}

			/// German: the comma is the decimal separator, and a point
			/// typed for the decimals is not a thousands separator
		void germanDecimals()
		{
			QWidget parent;
			LengthSpinBox *sb = box(&parent);
			sb->setLocale(QLocale(QLocale::German));
			sb->setUnit(true, 2.0);
			for (const QString &typed : {QStringLiteral("1,5mm"), QStringLiteral("1.5mm")}) {
				sb->setValue(0);
				sb->findChild<QLineEdit *>()->setText(typed);
				sb->interpretText();
				QCOMPARE(sb->value(), 3.0);
			}
			sb->findChild<QLineEdit *>()->setText(QStringLiteral("1.250mm"));
			sb->interpretText();
			QCOMPARE(sb->value(), 2.5);
		}

			/// Showing the field again in the same unit does not touch
			/// what is being typed
		void sameUnitKeepsText()
		{
			QWidget parent;
			LengthSpinBox *sb = box(&parent);
			sb->setUnit(true, 2.0);
			sb->findChild<QLineEdit *>()->setText(QStringLiteral("12"));
			sb->setUnit(true, 2.0);
			QCOMPARE(sb->findChild<QLineEdit *>()->text(), QStringLiteral("12mm"));
		}
};

QET_APP_TEST_MAIN(tst_lengthspinbox)
#include "tst_lengthspinbox.moc"
