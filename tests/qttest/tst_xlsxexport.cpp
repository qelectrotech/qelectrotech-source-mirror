// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QDomDocument>
#include <QTemporaryDir>

#include "bomexport.h"
#include "container/qetzip.h"
#include "xlsxexport.h"

// The Excel workbook a list export writes instead of CSV (#1990): labels
// Excel would read as formulas, dates or numbers stay text, plain numbers
// stay numbers, and the rows are the ones of the CSV.
class tst_xlsxexport : public QObject
{
	Q_OBJECT

		/// The cells of sheet1.xml of the workbook at @p path, by
		/// reference (A1, B2...): value, and whether it is text
	static QMap<QString, QPair<QString, bool>> cells(const QString &path)
	{
		QList<QetZip::Entry> entries;
		QString error;
		if (!QetZip::read(path, &entries, &error)) {
			qWarning() << error;
			return {};
		}
		QDomDocument sheet;
		for (const auto &entry : std::as_const(entries)) {
			if (entry.name == QLatin1String("xl/worksheets/sheet1.xml")) {
				sheet.setContent(entry.data);
			}
		}
		QMap<QString, QPair<QString, bool>> result;
		const QDomNodeList list = sheet.elementsByTagName(QStringLiteral("c"));
		for (int i = 0; i < list.size(); ++i) {
			const QDomElement c = list.at(i).toElement();
			const bool text = c.attribute(QStringLiteral("t")) == QLatin1String("inlineStr");
			const QString value = text
					? c.firstChildElement(QStringLiteral("is")).firstChildElement(QStringLiteral("t")).text()
					: c.firstChildElement(QStringLiteral("v")).text();
			result.insert(c.attribute(QStringLiteral("r")), {value, text});
		}
		return result;
	}

private slots:
	void parseCsv_data()
	{
		QTest::addColumn<QByteArray>("csv");
		QTest::addColumn<QList<QStringList>>("rows");

		QTest::newRow("quoted, with BOM")
				<< QByteArray("\xEF\xBB\xBF\"label\";\"qty\"\n\"-K1\";\"2\"\n")
				<< QList<QStringList>{{"label", "qty"}, {"-K1", "2"}};
		QTest::newRow("unquoted")
				<< QByteArray("a;b;c\n1;;3\n")
				<< QList<QStringList>{{"a", "b", "c"}, {"1", "", "3"}};
		QTest::newRow("quote, separator and line break inside quotes")
				<< QByteArray("\"say \"\"hi\"\"\";\"a;b\";\"two\nlines\"\n")
				<< QList<QStringList>{{"say \"hi\"", "a;b", "two\nlines"}};
		QTest::newRow("CRLF, no last line break")
				<< QByteArray("x;y\r\n+A1-Q2;z")
				<< QList<QStringList>{{"x", "y"}, {"+A1-Q2", "z"}};
		QTest::newRow("one column")
				<< QByteArray("=A1+B2-K1\n@X1\n")
				<< QList<QStringList>{{"=A1+B2-K1"}, {"@X1"}};
		QTest::newRow("quote inside an unquoted field")
				<< QByteArray("W1;Pipe 1/2\";-K1\nW2;x;y\n")
				<< QList<QStringList>{{"W1", "Pipe 1/2\"", "-K1"}, {"W2", "x", "y"}};
		QTest::newRow("empty") << QByteArray() << QList<QStringList>{};
	}
	void parseCsv()
	{
		QFETCH(QByteArray, csv);
		QFETCH(QList<QStringList>, rows);
		QCOMPARE(XlsxExport::parseCsv(csv), rows);
	}

	void isPlainNumber_data()
	{
		QTest::addColumn<QString>("value");
		QTest::addColumn<bool>("number");
		for (const char *n : {"0", "12", "-3", "0.5", "1.25", "-0.75", "12345678901", "-1234567.25"}) {
			QTest::newRow(n) << QString::fromLatin1(n) << true;
		}
		for (const char *t : {"", "-K1", "+A1-Q2", "=A1+B2-K1", "@X1", "1-2", "01", "1E3",
							  "1.50", "+5", "-0", ".5", "5.", "1 000", "1,5",
							  "123456789012", "4011209123456", "K1"}) {
			QTest::newRow(t[0] ? t : "(empty)") << QString::fromLatin1(t) << false;
		}
	}
	void isPlainNumber()
	{
		QFETCH(QString, value);
		QFETCH(bool, number);
		QCOMPARE(XlsxExport::isPlainNumber(value), number);
	}

		/// The labels of the test files of #1990, through the same writer
		/// as the parts list: each is a text cell holding what was written
	void writeCsvToXlsx()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QStringList labels {"-K1", "+A1-Q2", "=A1+B2-K1", "@X1", "1-2", "01", "1E3", "K1"};
		QByteArray csv("\xEF\xBB\xBF");
		csv += BomExport::csvRecord({"label", "quantity"});
		for (const QString &label : labels) {
			csv += BomExport::csvRecord({label, "2"});
		}
		const QString path = dir.filePath("parts list.xlsx");
		QString error;
		QVERIFY2(BomExport::writeCsv(path, csv, &error), qPrintable(error));

		const auto sheet = cells(path);
		QCOMPARE(sheet.value("A1"), qMakePair(QStringLiteral("label"), true));
		for (int i = 0; i < labels.size(); ++i) {
			const QString row = QString::number(i + 2);
			QCOMPARE(sheet.value("A" + row), qMakePair(labels.at(i), true));
			QCOMPARE(sheet.value("B" + row), qMakePair(QStringLiteral("2"), false));
		}

			//A path ending in .csv still gets the CSV bytes, unchanged
		const QString csv_path = dir.filePath("parts list.csv");
		QVERIFY(BomExport::writeCsv(csv_path, csv, &error));
		QFile file(csv_path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QCOMPARE(file.readAll(), csv);
	}

		/// What XML cannot hold is left out rather than making Excel
		/// refuse the file; what it can is escaped
	void xmlEscaping()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath("x.xlsx");
		QVERIFY(XlsxExport::write(path, {{QStringLiteral("a<b>&\"c\""), QString("bell\x07" "end"),
										  QStringLiteral("é ü –010")}},
								  QStringLiteral("x"), nullptr));
		const auto sheet = cells(path);
		QCOMPARE(sheet.value("A1").first, QStringLiteral("a<b>&\"c\""));
		QCOMPARE(sheet.value("B1").first, QStringLiteral("bellend"));
		QCOMPARE(sheet.value("C1").first, QStringLiteral("é ü –010"));
	}

		/// Every part a workbook needs is there and is well-formed XML
	void workbookParts()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath("l.xlsx");
		QVERIFY(XlsxExport::write(path, {{"a"}}, QStringLiteral("bad:name[1]/x?"), nullptr));
		QList<QetZip::Entry> entries;
		QVERIFY(QetZip::read(path, &entries));
		QStringList names;
		for (const auto &entry : std::as_const(entries)) {
			names << entry.name;
			QDomDocument doc;
			QVERIFY2(bool(doc.setContent(entry.data)), qPrintable(entry.name));
			if (entry.name == QLatin1String("xl/workbook.xml")) {
				QCOMPARE(doc.elementsByTagName("sheet").at(0).toElement().attribute("name"),
						 QStringLiteral("badname1x"));
			}
		}
		names.sort();
		QCOMPARE(names, QStringList({"[Content_Types].xml", "_rels/.rels", "xl/_rels/workbook.xml.rels",
									 "xl/styles.xml", "xl/workbook.xml", "xl/worksheets/sheet1.xml"}));
	}

	void suffix()
	{
		const QString xlsx = XlsxExport::fileFilter();
		const QString csv = QStringLiteral("CSV files (*.csv)");
		QCOMPARE(XlsxExport::withSuffix("/d/list.csv", xlsx), QStringLiteral("/d/list.xlsx"));
		QCOMPARE(XlsxExport::withSuffix("/d/list", xlsx), QStringLiteral("/d/list.xlsx"));
		QCOMPARE(XlsxExport::withSuffix("/d/list.XLSX", xlsx), QStringLiteral("/d/list.XLSX"));
		QCOMPARE(XlsxExport::withSuffix("/d/list.csv", csv), QStringLiteral("/d/list.csv"));
		QCOMPARE(XlsxExport::withSuffix("/d/list", csv), QStringLiteral("/d/list"));
		QCOMPARE(XlsxExport::withSuffix(QString(), xlsx), QString());
			//A native dialog that gives the filter back reworded
		QCOMPARE(XlsxExport::withSuffix("/d/list", "*.xlsx"), QStringLiteral("/d/list.xlsx"));
	}

		/// Terminal numbers 1, 2, 10 next to 1a are all text, the same
		/// as each other; a column of numbers only stays numbers
	void numbersByColumn()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath("t.xlsx");
		QVERIFY(XlsxExport::write(path, {{"terminal", "count"}, {"1", "3"}, {"10", "4"},
										 {"1a", ""}, {"2", "5"}},
								  QStringLiteral("t"), nullptr));
		const auto sheet = cells(path);
		for (const QString &ref : {"A2", "A3", "A4", "A5"}) {
			QVERIFY2(sheet.value(ref).second, qPrintable(ref));
		}
		QCOMPARE(sheet.value("A3"), qMakePair(QStringLiteral("10"), true));
		for (const QString &ref : {"B2", "B3", "B5"}) {
			QVERIFY2(!sheet.value(ref).second, qPrintable(ref));
		}
	}

		/// Rows handed over as they are keep a ';', a quote or a line
		/// break inside one cell, which the unquoted CSV of the wiring
		/// list could not; a cell of several lines is wrapped
	void rowsAsTheyAre()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath("w.xlsx");
		QVERIFY(XlsxExport::writeRows(path, {{"a;b", "\"x", "one\ntwo"}}, nullptr));
		const auto sheet = cells(path);
		QCOMPARE(sheet.value("A1").first, QStringLiteral("a;b"));
		QCOMPARE(sheet.value("B1").first, QStringLiteral("\"x"));
		QCOMPARE(sheet.value("C1").first, QStringLiteral("one\ntwo"));
		QCOMPARE(sheet.size(), 3);

		QList<QetZip::Entry> entries;
		QVERIFY(QetZip::read(path, &entries));
		for (const auto &entry : std::as_const(entries)) {
			if (entry.name != QLatin1String("xl/worksheets/sheet1.xml")) continue;
			QDomDocument doc;
			QVERIFY(bool(doc.setContent(entry.data)));
			const QDomNodeList list = doc.elementsByTagName("c");
			QCOMPARE(list.at(0).toElement().attribute("s"), QStringLiteral("1"));
			QCOMPARE(list.at(2).toElement().attribute("s"), QStringLiteral("2"));
		}
	}

		/// "History" is Excel's own sheet name
	void reservedSheetName()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath("History.xlsx");
		QVERIFY(XlsxExport::writeFromCsv(path, "a\n", nullptr));
		QList<QetZip::Entry> entries;
		QVERIFY(QetZip::read(path, &entries));
		for (const auto &entry : std::as_const(entries)) {
			if (entry.name != QLatin1String("xl/workbook.xml")) continue;
			QDomDocument doc;
			QVERIFY(bool(doc.setContent(entry.data)));
			QCOMPARE(doc.elementsByTagName("sheet").at(0).toElement().attribute("name"),
					 QStringLiteral("History_"));
		}
	}
};

QTEST_GUILESS_MAIN(tst_xlsxexport)
#include "tst_xlsxexport.moc"
