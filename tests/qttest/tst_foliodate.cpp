// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QDate>
#include <QTemporaryDir>

#include "qetapptest.h"
#include "qetproject.h"
#include "scripting/qetscriptapi.h"

// A script can set a folio's title block date. The date carries a mode
// besides the value -- a fixed date vs. the current date -- which a plain
// string cannot express honestly, so setFolioProperty() takes the
// vocabulary TitleBlockProperties::exportDate() writes ("yyyyMMdd",
// "today", "now", "null") and folioProperty() reads it back unchanged.
// Every set goes through ChangeTitleBlockCommand like the other title
// block fields: one undo reverts it.
class tst_foliodate : public QObject
{
	Q_OBJECT

	private slots:

	/// The script API's set and read, on the editor's project.
	void roundTrip()
	{
		QVERIFY(QetAppTest::editor());
		QETProject *project = QetAppTest::diagram()->project();
		QVERIFY(project);
		QetScriptApi api(project);
		if (api.folioCount() == 0) QVERIFY(api.addFolio() >= 0);
		const int folio = 0;

			// a fixed date, in both spellings exportDate() writes
		QVERIFY(api.setFolioProperty(folio, QStringLiteral("date"), QStringLiteral("20261209")));
		QCOMPARE(api.folioProperty(folio, QStringLiteral("date")), QStringLiteral("20261209"));
		QVERIFY(api.setFolioProperty(folio, QStringLiteral("date"), QStringLiteral("2026-12-25")));
		QCOMPARE(api.folioProperty(folio, QStringLiteral("date")), QStringLiteral("20261225"));
			// "today" is the current date, kept as a fixed value
		QVERIFY(api.setFolioProperty(folio, QStringLiteral("date"), QStringLiteral("today")));
		QCOMPARE(api.folioProperty(folio, QStringLiteral("date")),
				 QDate::currentDate().toString(QStringLiteral("yyyyMMdd")));
			// the two modes a plain string could not express honestly
		QVERIFY(api.setFolioProperty(folio, QStringLiteral("date"), QStringLiteral("now")));
		QCOMPARE(api.folioProperty(folio, QStringLiteral("date")), QStringLiteral("now"));
		QVERIFY(api.setFolioProperty(folio, QStringLiteral("date"), QStringLiteral("null")));
		QCOMPARE(api.folioProperty(folio, QStringLiteral("date")), QStringLiteral("null"));
			// a bad value is refused and leaves the date as it was
		QVERIFY(!api.setFolioProperty(folio, QStringLiteral("date"), QStringLiteral("yesterday")));
		QCOMPARE(api.folioProperty(folio, QStringLiteral("date")), QStringLiteral("null"));
			// one undo takes the last set back (ChangeTitleBlockCommand)
		QVERIFY(api.setFolioProperty(folio, QStringLiteral("date"), QStringLiteral("20260101")));
		QVERIFY(api.undo());
		QCOMPARE(api.folioProperty(folio, QStringLiteral("date")), QStringLiteral("null"));
	}

	/// What a script saves, the next session reads.
	void survivesSaveAndReload()
	{
		QVERIFY(QetAppTest::editor());
		QETProject *project = QetAppTest::diagram()->project();
		QVERIFY(project);
		QetScriptApi api(project);
		if (api.folioCount() == 0) QVERIFY(api.addFolio() >= 0);

		QVERIFY(api.setFolioProperty(0, QStringLiteral("date"), QStringLiteral("20261209")));
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("date.qet"));
		QVERIFY(api.save(path));

		QETProject reloaded(path);
		QCOMPARE(reloaded.state(), QETProject::Ok);
		QetScriptApi again(&reloaded);
		QCOMPARE(again.folioProperty(0, QStringLiteral("date")), QStringLiteral("20261209"));
	}
};

QET_APP_TEST_MAIN(tst_foliodate)
#include "tst_foliodate.moc"
