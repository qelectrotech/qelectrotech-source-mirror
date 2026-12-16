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
#include "utils/qetsettings.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

/**
	The file type Save As starts on for a project with no file yet: a new
	user gets .qetz, and .qetdb is not offered, until the settings say
	otherwise. A value nobody understands reads as the default.
*/
class tst_defaultprojectformat : public QObject
{
	Q_OBJECT

	private:
		QTemporaryDir m_dir;

	private slots:
		void initTestCase()
		{
				//Settings of this test only, never the user's
			QVERIFY(m_dir.isValid());
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
					   m_dir.path());
			QSettings().clear();
		}

		void aNewUserKeepsTheOldStart()
		{
			QSettings().clear();
			QCOMPARE(QetSettings::defaultProjectFormat(), QStringLiteral("qetz"));
			QVERIFY(!QetSettings::qetdbEnabled());
			QCOMPARE(QetSettings::saveAsStartFormat(), QStringLiteral("qetz"));
		}

		void theChoiceIsKept_data()
		{
			QTest::addColumn<QString>("stored");
			QTest::addColumn<QString>("expected");
			QTest::newRow("qet") << "qet" << "qet";
			QTest::newRow("qetz") << "qetz" << "qetz";
			QTest::newRow("qetdb") << "qetdb" << "qetdb";
			QTest::newRow("unknown") << "docx" << "qetz";
			QTest::newRow("empty") << "" << "qetz";
		}

		void theChoiceIsKept()
		{
			QFETCH(QString, stored);
			QFETCH(QString, expected);
			QSettings().clear();
			QetSettings::setDefaultProjectFormat(stored);
			QCOMPARE(QetSettings::defaultProjectFormat(), expected);
				//A value another version wrote is read the same way
			QSettings().setValue("projects/default_format", stored);
			QCOMPARE(QetSettings::defaultProjectFormat(), expected);
		}

		void qetdbStartNeedsQetdbOffered()
		{
			QSettings().clear();
			QetSettings::setDefaultProjectFormat("qetdb");
				//Not offered: the dialog starts on .qetz, the choice stays
			QCOMPARE(QetSettings::saveAsStartFormat(), QStringLiteral("qetz"));
			QCOMPARE(QetSettings::defaultProjectFormat(), QStringLiteral("qetdb"));
			QetSettings::setQetdbEnabled(true);
			QCOMPARE(QetSettings::saveAsStartFormat(), QStringLiteral("qetdb"));
			QetSettings::setDefaultProjectFormat("qet");
			QCOMPARE(QetSettings::saveAsStartFormat(), QStringLiteral("qet"));
		}

		void qetdbCanBeTurnedOff()
		{
			QSettings().clear();
			QetSettings::setQetdbEnabled(true);
			QVERIFY(QetSettings::qetdbEnabled());
			QetSettings::setQetdbEnabled(false);
			QVERIFY(!QetSettings::qetdbEnabled());
		}
};

QTEST_GUILESS_MAIN(tst_defaultprojectformat)
#include "tst_defaultprojectformat.moc"
