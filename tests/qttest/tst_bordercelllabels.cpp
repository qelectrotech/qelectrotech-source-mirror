#include <QtTest>

#include "bordercelllabels.h"

class tst_bordercelllabels : public QObject
{
	Q_OBJECT

	// A copy of BorderTitleBlock::incrementLetters(), the walk the folio
	// border used to draw its row labels with, as the reference rowLabel()
	// must reproduce.
	static QString incrementLetters(const QString &string)
	{
		if (string.isEmpty())
			return QStringLiteral("A");
		const QString first_digits(string.left(string.length() - 1));
		const QChar last_digit(string.at(string.length() - 1));
		if (last_digit != QLatin1Char('Z'))
			return first_digits + QChar(last_digit.unicode() + 1);
		return incrementLetters(first_digits) + QLatin1Char('A');
	}

private slots:
	// The settings page and the sheet share one default (issue #1692): a
	// fresh install numbers columns from 1, as the unticked box says.
	void columnsStartAtOneByDefault()
	{
		QVERIFY(!BorderCellLabels::defaultColumnsFromZero);
	}

	void rowLabelsFollowTheBorderSequence()
	{
		QString expected(QStringLiteral("A"));
		for (int row = 1; row <= 1000; ++row) {
			QCOMPARE(BorderCellLabels::rowLabel(row), expected);
			expected = incrementLetters(expected);
		}
	}

	void rowLabelSamples()
	{
		QCOMPARE(BorderCellLabels::rowLabel(1), QStringLiteral("A"));
		QCOMPARE(BorderCellLabels::rowLabel(26), QStringLiteral("Z"));
		QCOMPARE(BorderCellLabels::rowLabel(27), QStringLiteral("AA"));
		QCOMPARE(BorderCellLabels::rowLabel(52), QStringLiteral("AZ"));
		QCOMPARE(BorderCellLabels::rowLabel(53), QStringLiteral("BA"));
		QCOMPARE(BorderCellLabels::rowLabel(702), QStringLiteral("ZZ"));
		QCOMPARE(BorderCellLabels::rowLabel(703), QStringLiteral("AAA"));
	}

	// IEC 61082-1 5.7.3.4 (#1971): rows lettered without I and O, which
	// read like 1 and 0
	void rowLabelSamplesWithoutIAndO()
	{
		QCOMPARE(BorderCellLabels::rowLabel(8, true), QStringLiteral("H"));
		QCOMPARE(BorderCellLabels::rowLabel(9, true), QStringLiteral("J"));
		QCOMPARE(BorderCellLabels::rowLabel(13, true), QStringLiteral("N"));
		QCOMPARE(BorderCellLabels::rowLabel(14, true), QStringLiteral("P"));
		QCOMPARE(BorderCellLabels::rowLabel(24, true), QStringLiteral("Z"));
		QCOMPARE(BorderCellLabels::rowLabel(25, true), QStringLiteral("AA"));
		QCOMPARE(BorderCellLabels::rowLabel(32, true), QStringLiteral("AH"));
		QCOMPARE(BorderCellLabels::rowLabel(33, true), QStringLiteral("AJ"));
		QCOMPARE(BorderCellLabels::rowLabel(49, true), QStringLiteral("BA"));
		QCOMPARE(BorderCellLabels::rowLabel(600, true), QStringLiteral("ZZ"));
		QCOMPARE(BorderCellLabels::rowLabel(601, true), QStringLiteral("AAA"));
	}

	// A folio has 8 rows by default: A..H either way
	void firstEightRowsAreTheSame()
	{
		for (int row = 1; row <= 8; ++row)
			QCOMPARE(BorderCellLabels::rowLabel(row, true),
				 BorderCellLabels::rowLabel(row, false));
	}

	void noIOrOWhenSkipped()
	{
		QSet<QString> seen;
		for (int row = 1; row <= 2000; ++row) {
			const QString label = BorderCellLabels::rowLabel(row, true);
			QVERIFY2(!label.contains(QLatin1Char('I')) && !label.contains(QLatin1Char('O')),
				 qPrintable(label));
			QVERIFY2(!seen.contains(label), qPrintable(label));
			seen.insert(label);
		}
	}

	void rowNumberIsTheReverse()
	{
		for (const bool skip : {false, true})
			for (int row = 1; row <= 2000; ++row) {
				const QString label = BorderCellLabels::rowLabel(row, skip);
				QCOMPARE(BorderCellLabels::rowNumber(label, skip), row);
				QCOMPARE(BorderCellLabels::rowNumber(label.toLower(), skip), row);
			}
	}

	void rowNumberRefuses()
	{
		QCOMPARE(BorderCellLabels::rowNumber(QString(), false), 0);
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("A1"), false), 0);
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("I"), false), 9);
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("I"), true), 0);
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("o"), true), 0);
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("AO"), true), 0);
			// past the last row
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("H"), false, 8), 8);
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("J"), true, 8), 0);
		QCOMPARE(BorderCellLabels::rowNumber(QStringLiteral("ZZZZZZZZZZ"), false), 0);
	}

	void columnLabels()
	{
		QCOMPARE(BorderCellLabels::columnLabel(1, true), QStringLiteral("0"));
		QCOMPARE(BorderCellLabels::columnLabel(1, false), QStringLiteral("1"));
		QCOMPARE(BorderCellLabels::columnLabel(17, true), QStringLiteral("16"));
		QCOMPARE(BorderCellLabels::columnLabel(17, false), QStringLiteral("17"));
	}
};

QTEST_APPLESS_MAIN(tst_bordercelllabels)

#include "tst_bordercelllabels.moc"
