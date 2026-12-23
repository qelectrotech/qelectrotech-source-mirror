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
#include "qetapptest.h"
#include "diagram.h"
#include "duplicatelabels.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/livecheck.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "undocommand/changeelementinformationcommand.h"
#include "utils/qetsettings.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUndoStack>

/**
	Check while drawing: the findings a project has already are only
	noted, those an edit brings in are reported until they are put right.
*/
class tst_livecheck : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	QString copy(const QString &fixture)
	{
		const QString path = m_dir.filePath(fixture);
		QFile::remove(path);
		if (!QFile::copy(QFINDTESTDATA(QStringLiteral("fixtures/") + fixture), path)) return {};
		QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
		return path;
	}

		/// Symbols which nothing links and which are no terminal blocks:
		/// two of them with one label clash
	static QList<Element *> loneSymbols(QETProject &project)
	{
		QList<Element *> list;
		for (Diagram *folio : project.diagrams())
			for (Element *element : folio->elements())
				if ((element->linkType() & (Element::Simple | Element::Master))
					&& element->linkedElements().isEmpty()
					&& !element->isFreezeLabel())
					list << element;
		return list;
	}

	static void label(QETProject &project, Element *element, const QString &text)
	{
		const DiagramContext before = element->elementInformations();
		DiagramContext after = before;
		after.addValue(QStringLiteral("formula"), QString());
		after.addValue(QStringLiteral("label"), text);
			// One place for all of them, whatever box or folio they are in
		after.addValue(QStringLiteral("plant"), QStringLiteral("LIVE"));
		after.addValue(QStringLiteral("location"), QStringLiteral("LIVE"));
		project.undoStack()->push(
			new ChangeElementInformationCommand(element, before, after));
	}

		/// Long enough for a pass to start and end
	static bool settle(LiveCheck &check)
	{
		QTest::qWait(400);
		return check.isReady();
	}

	private slots:
		void initTestCase() {QVERIFY(m_dir.isValid());}

		void offByDefault()
		{
			QVERIFY(!QetSettings::checkWhileDrawing());
			QetSettings::setCheckWhileDrawing(true);
			QVERIFY(QetSettings::checkWhileDrawing());
			QetSettings::setCheckWhileDrawing(false);
		}

			/// Not switched on, it neither builds a folio nor reports
		void idleUntilActive()
		{
			QETProject project(copy(QStringLiteral("every_feature.qet")));
			const int waiting = project.unloadedFolioCount();
			QVERIFY(waiting > 0);
			LiveCheck check(&project);
			check.setQuietTime(10);
			QVERIFY(!settle(check));
			QCOMPARE(project.unloadedFolioCount(), waiting);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			QCOMPARE(project.unloadedFolioCount(), 0);
			QVERIFY(!project.undoStack()->canUndo());
		}

		void reportsWhatAnEditBringsIn()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY2(symbols.size() >= 4, "the fixture has too few symbols");
				// A clash there before it is switched on
			label(project, symbols.at(0), QStringLiteral("-OLD1"));
			label(project, symbols.at(1), QStringLiteral("-OLD1"));

			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			QVERIFY(check.news().isEmpty());
			QSignalSpy changed(&check, &LiveCheck::newsChanged);

				// An edit that brings in nothing
			label(project, symbols.at(2), QStringLiteral("-NEW1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			QCOMPARE(changed.count(), 0);

				// A second -NEW1
			label(project, symbols.at(3), QStringLiteral("-NEW1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::DuplicateLabels);
			QVERIFY(check.news().first().finding.text.contains(QStringLiteral("-NEW1")));
			QCOMPARE(changed.count(), 1);

				// It stays through another edit, and goes once undone. The
				// clash of before, undone back, is nothing new
			label(project, symbols.at(0), QStringLiteral("-OLD2"));
			QVERIFY(settle(check));
			QCOMPARE(int(check.news().size()), 1);
			project.undoStack()->undo();
			project.undoStack()->undo();
			QTRY_VERIFY(check.news().isEmpty());

				// Those two with another label they share are
			label(project, symbols.at(0), QStringLiteral("-NEW2"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			label(project, symbols.at(1), QStringLiteral("-NEW2"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QVERIFY(check.news().first().finding.text.contains(QStringLiteral("-NEW2")));
		}

			/// Three of one label: with one given another, the two left
			/// are nothing new. A third added to two is
		void fewerIsNotNewMoreIs()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 4);
			for (int i = 0 ; i < 3 ; ++i)
				label(project, symbols.at(i), QStringLiteral("-OLD1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			label(project, symbols.at(2), QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());

			label(project, symbols.at(3), QStringLiteral("-OLD1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(int(check.news().first().finding.places.size()), 3);

				// Told to be quiet about it
			check.dismiss();
			QVERIFY(check.news().isEmpty());
			label(project, symbols.at(2), QStringLiteral("-FREE2"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
		}

			/// A check switched off for the project does not report; an
			/// option changed is no edit to report
		void followsTheProjectsChoices()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 4);
			const auto option = CheckSettings::Option::DuplicatesCaseSensitive;
			CheckSettings::setValue(&project, option, true);
			label(project, symbols.at(0), QStringLiteral("-CASE1"));
			label(project, symbols.at(1), QStringLiteral("-case1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			CheckSettings::setValue(&project, option, false);
			label(project, symbols.at(2), QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());

			CheckSettings::setRuleEnabled(&project, ProjectCheck::Kind::DuplicateLabels, false);
			label(project, symbols.at(3), QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
		}

			/// Switched off it forgets; the parts of a finding are what its
			/// lasting id is made of
		void switchedOffItForgets()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 2);
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			label(project, symbols.at(0), QStringLiteral("-NEW1"));
			label(project, symbols.at(1), QStringLiteral("-NEW1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(int(CheckSettings::findingParts(check.news().first().finding).size()), 2);
			check.setActive(false);
			QVERIFY(check.news().isEmpty());
			QVERIFY(!check.isReady());
			label(project, symbols.at(1), QStringLiteral("-NEW2"));
			QTest::qWait(100);
			QVERIFY(!check.isReady());
		}
};

QET_APP_TEST_MAIN(tst_livecheck)

#include "tst_livecheck.moc"
