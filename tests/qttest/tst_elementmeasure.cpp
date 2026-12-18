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

#include "editor/esevent/elementmeasureitem.h"
#include "editor/esevent/eseventmeasure.h"
#include "qetapp.h"
#include "qetproject.h"


/**
	Issue #2169: the tape measure of the symbol editor reads millimetres at
	the scale of the project the symbol belongs to (10 / M px per mm when it
	is drawn to scale), else at the 2 px/mm of a project in pixels, as the
	dimensions on a folio; and with the decimal separator of the language.
*/
class tst_elementmeasure : public QObject
{
	Q_OBJECT

	private slots:
		void cleanup()
		{
			QETApp::instance()->setLanguage(QStringLiteral("en"));
		}

		void noProjectKeepsTwoPxPerMm()
		{
			QCOMPARE(ESEventMeasure::pxPerMmFor(nullptr), 2.0);
		}

		void pixelsProjectKeepsTwoPxPerMm()
		{
			QETProject project;
			QCOMPARE(ESEventMeasure::pxPerMmFor(&project), 2.0);
		}

		void mmProjectUsesItsModule()
		{
			QETProject project;
			project.setScale(QETProject::Scale::Mm);
			QCOMPARE(ESEventMeasure::pxPerMmFor(&project), 4.0);
			project.setModuleMm(5.0);
			QCOMPARE(ESEventMeasure::pxPerMmFor(&project), 2.0);
		}

			/// The rectangle of the report: 36 px wide
		void lengthFollowsScale()
		{
			ElementMeasureItem item(QPointF(0, 0), QPointF(36, 0));
			QCOMPARE(item.lengthMM(), 18.0);
			item.setPxPerMm(4.0);
			QCOMPARE(item.lengthMM(), 9.0);
			QCOMPARE(item.deltaXMM(), 9.0);
			QCOMPARE(item.deltaYMM(), 0.0);
			item.setPxPerMm(0);
			QCOMPARE(item.pxPerMm(), 4.0);
		}

			/// QElectroTech's language, whatever the system's locale
		void decimalSeparatorOfLanguage()
		{
			QLocale::setDefault(QLocale(QLocale::German));
			QETApp::instance()->setLanguage(QStringLiteral("en"));
			QCOMPARE(ElementMeasureItem::mmText(18.0), QStringLiteral("18.0"));
			QLocale::setDefault(QLocale(QLocale::English));
			QETApp::instance()->setLanguage(QStringLiteral("fr"));
			QCOMPARE(ElementMeasureItem::mmText(18.0), QStringLiteral("18,0"));
			QLocale::setDefault(QLocale::c());
		}

			/// A long measure has no thousands separator to misread
		void noThousandsSeparator()
		{
			QETApp::instance()->setLanguage(QStringLiteral("en"));
			QCOMPARE(ElementMeasureItem::mmText(1234.5), QStringLiteral("1234.5"));
			QETApp::instance()->setLanguage(QStringLiteral("fr"));
			QCOMPARE(ElementMeasureItem::mmText(1234.5), QStringLiteral("1234,5"));
		}
};

QET_APP_TEST_MAIN(tst_elementmeasure)
#include "tst_elementmeasure.moc"
