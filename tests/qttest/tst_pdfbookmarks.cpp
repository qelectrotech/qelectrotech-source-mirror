// SPDX-License-Identifier: GPL-2.0-or-later
/*
	--export-pdf --bookmarks gives the PDF one bookmark per folio, in folio
	order, each leading to its page, and opens it with the bookmarks shown.
	The file keeps a single xref table which matches it, so that
	--embed-project can still attach the project afterwards. Without the
	switch there are no bookmarks.
*/
#include <QDir>
#include <QFile>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include "qettesttimeout.h"

class tst_pdfbookmarks : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	QByteArray exportPdf(const QStringList &extra, const QString &name)
	{
		const QString home = m_dir.filePath(name + QStringLiteral("_home"));
		const QString tmp = m_dir.filePath(name + QStringLiteral("_tmp"));
		const QString out = m_dir.filePath(name + QStringLiteral(".pdf"));
		QDir().mkpath(home);
		QDir().mkpath(tmp);
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("HOME"), home);
		env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/.config"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/.local/share"));
		env.insert(QStringLiteral("TMPDIR"), tmp);

		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
				   QStringList{QStringLiteral("--export-pdf"), project(), out} + extra);
		if (!proc.waitForFinished(QetTest::timeout(120000)) || proc.exitCode() != 0)
			return {};
		QFile file(out);
		if (!file.open(QIODevice::ReadOnly))
			return {};
		return file.readAll();
	}

	static QString project()
	{
		return QStringLiteral(QET_EXAMPLES_DIR) + QStringLiteral("/industrial.qet");
	}

	// Object number -> its text, up to endobj.
	static QMap<int, QString> objects(const QByteArray &pdf)
	{
		QMap<int, QString> objs;
		static const QRegularExpression obj(QStringLiteral(R"((?:^|\n)(\d+) 0 obj\n([\s\S]*?)\nendobj)"));
		auto it = obj.globalMatch(QString::fromLatin1(pdf));
		while (it.hasNext()) {
			const auto m = it.next();
			objs.insert(m.captured(1).toInt(), m.captured(2));
		}
		return objs;
	}

	static int ref(const QString &text, const QString &key)
	{
		const QRegularExpression re(key + QStringLiteral(R"( (\d+) 0 R)"));
		const auto m = re.match(text);
		return m.hasMatch() ? m.captured(1).toInt() : -1;
	}

	// Every in-use row of every xref section points at its "N 0 obj".
	static bool xrefMatches(const QByteArray &pdf, QString *why)
	{
		int at = -1;
		static const QRegularExpression startxref(QStringLiteral(R"(startxref\s+(\d+)\s+%%EOF\s*$)"));
		const auto sx = startxref.match(QString::fromLatin1(pdf.right(64)));
		if (!sx.hasMatch()) { *why = QStringLiteral("no startxref"); return false; }
		at = sx.captured(1).toInt();
		int sections = 0;
		while (at != -1) {
			if (!pdf.mid(at).startsWith("xref\n")) {
				*why = QStringLiteral("no xref at %1").arg(at);
				return false;
			}
			++sections;
			int pos = at + 5;
			while (pos < pdf.size() && !pdf.mid(pos).startsWith("trailer")) {
				const int eol = pdf.indexOf('\n', pos);
				const QList<QByteArray> head = pdf.mid(pos, eol - pos).trimmed().split(' ');
				const int first = head.value(0).toInt();
				const int count = head.value(1).toInt();
				pos = eol + 1;
				for (int i = 0; i < count; ++i, pos += 20) {
					const QByteArray row = pdf.mid(pos, 20);
					if (row.at(17) != 'n') continue;
					const int offset = row.left(10).toInt();
					if (!pdf.mid(offset).startsWith(QByteArray::number(first + i) + " 0 obj")) {
						*why = QStringLiteral("object %1 not at %2").arg(first + i).arg(offset);
						return false;
					}
				}
			}
			const int end = pdf.indexOf("startxref", pos);
			static const QRegularExpression prev(QStringLiteral(R"(/Prev (\d+))"));
			const auto p = prev.match(QString::fromLatin1(pdf.mid(pos, end - pos)));
			at = p.hasMatch() ? p.captured(1).toInt() : -1;
		}
		return sections > 0;
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QVERIFY(QFile::exists(QStringLiteral(QET_TEST_BINARY_PATH)));
		QVERIFY2(QFile::exists(project()), "examples/industrial.qet not found");
	}

	void oneBookmarkPerFolio()
	{
		const QByteArray pdf = exportPdf({QStringLiteral("--bookmarks")},
										 QStringLiteral("bookmarks"));
		QVERIFY2(!pdf.isEmpty(), "--export-pdf --bookmarks failed");
		QString why;
		QVERIFY2(xrefMatches(pdf, &why), qPrintable(why));
		// one xref table, as Qt writes it
		QVERIFY(!pdf.mid(pdf.lastIndexOf("trailer")).contains("/Prev"));
		const QMap<int, QString> objs = objects(pdf);

		// The pages in order
		int catalog = -1, pageTree = -1;
		for (auto it = objs.cbegin(); it != objs.cend(); ++it) {
			if (it.value().contains(QLatin1String("/Type /Catalog"))) catalog = it.key();
			if (it.value().contains(QLatin1String("/Type /Pages"))) pageTree = it.key();
		}
		QVERIFY(catalog != -1 && pageTree != -1);
		QList<int> pages;
		static const QRegularExpression kidsRe(QStringLiteral(R"(/Kids\s*\[([^\]]*)\])"));
		static const QRegularExpression refRe(QStringLiteral(R"((\d+) 0 R)"));
		auto kids = refRe.globalMatch(kidsRe.match(objs.value(pageTree)).captured(1));
		while (kids.hasNext()) pages << kids.next().captured(1).toInt();
		QVERIFY(pages.size() > 1);

		// The catalog opens the bookmarks pane on the outline
		QVERIFY(objs.value(catalog).contains(QLatin1String("/PageMode /UseOutlines")));
		const int outline = ref(objs.value(catalog), QStringLiteral("/Outlines"));
		QVERIFY(outline != -1);
		QVERIFY(objs.value(outline).contains(QLatin1String("/Type /Outlines")));
		QVERIFY(objs.value(outline).contains(QStringLiteral("/Count %1").arg(pages.size())));

		// Walk the items: one per page, in page order, each with a title
		int item = ref(objs.value(outline), QStringLiteral("/First"));
		const int last = ref(objs.value(outline), QStringLiteral("/Last"));
		static const QRegularExpression destRe(QStringLiteral(R"(/Dest \[(\d+) 0 R /Fit\])"));
		static const QRegularExpression titleRe(QStringLiteral(R"(/Title <FEFF([0-9A-F]+)>)"));
		int previous = -1;
		for (int i = 0; i < pages.size(); ++i) {
			QVERIFY2(item != -1, qPrintable(QStringLiteral("bookmark %1 missing").arg(i + 1)));
			const QString text = objs.value(item);
			QCOMPARE(ref(text, QStringLiteral("/Parent")), outline);
			QCOMPARE(destRe.match(text).captured(1).toInt(), pages.at(i));
			QVERIFY2(titleRe.match(text).hasMatch(), qPrintable(text));
			QCOMPARE(ref(text, QStringLiteral("/Prev")), previous);
			previous = item;
			item = ref(text, QStringLiteral("/Next"));
		}
		QCOMPARE(item, -1);
		QCOMPARE(previous, last);
	}

	void bookmarksAndProjectTogether()
	{
		const QByteArray pdf = exportPdf({QStringLiteral("--bookmarks"),
										  QStringLiteral("--embed-project")},
										 QStringLiteral("both"));
		QVERIFY2(!pdf.isEmpty(), "--export-pdf --bookmarks --embed-project failed");
		QString why;
		QVERIFY2(xrefMatches(pdf, &why), qPrintable(why));
		QVERIFY(pdf.contains("/Type /Outlines"));
		QVERIFY(pdf.contains("/EmbeddedFiles"));
	}

	void noBookmarksWithoutTheSwitch()
	{
		const QByteArray pdf = exportPdf({}, QStringLiteral("plain"));
		QVERIFY2(!pdf.isEmpty(), "--export-pdf failed");
		QVERIFY(!pdf.contains("/Outlines"));
		QVERIFY(!pdf.contains("/UseOutlines"));
	}
};

QTEST_MAIN(tst_pdfbookmarks)
#include "tst_pdfbookmarks.moc"
