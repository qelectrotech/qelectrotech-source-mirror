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
#include "diagram.h"
#include "diagramview.h"
#include "properties/revisionlist.h"
#include "qetapptest.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/revisionsconfigpage.h"

#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUndoView>
#include <QtTest>

/**
	#2069: a closed revision locks the project. While its last revision
	is closed and none is open, its sheets cannot be edited; it can be
	saved, and a revision started or reopened unlocks it. A revision
	with no state (typed in, or from an older project) never locks.
*/
class tst_revisionlock : public QObject
{
	Q_OBJECT
	QTemporaryDir m_dir;

	static RevisionList revisions(Revision::State first, Revision::State last)
	{
		RevisionList list;
		list.setRevisions({{QStringLiteral("A"), {}, QStringLiteral("First issue"), {}, {}, {}, first},
						   {QStringLiteral("B"), {}, QStringLiteral("Pump"), {}, {}, {}, last}});
		return list;
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QETProject::setBackupEnabled(false);
	}

	void whenItLocks_data()
	{
		QTest::addColumn<int>("first");
		QTest::addColumn<int>("last");
		QTest::addColumn<bool>("locked");
		const int none = int(Revision::State::None), open = int(Revision::State::Open),
				closed = int(Revision::State::Closed);
		QTest::newRow("older project") << none << none << false;
		QTest::newRow("last closed") << none << closed << true;
		QTest::newRow("all closed") << closed << closed << true;
		QTest::newRow("last open") << closed << open << false;
		QTest::newRow("an earlier one reopened") << open << closed << false;
		QTest::newRow("typed in after a closed one") << closed << none << false;
	}

	void whenItLocks()
	{
		QFETCH(int, first);
		QFETCH(int, last);
		QFETCH(bool, locked);
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		project.setRevisions(revisions(Revision::State(first), Revision::State(last)));
		QCOMPARE(project.isRevisionLocked(), locked);
		QCOMPARE(project.isReadOnly(), locked);
		QCOMPARE(folio->isReadOnly(), locked);
		QVERIFY(!project.isFileReadOnly());
		QCOMPARE(project.addNewDiagram() == nullptr, locked);
		QCOMPARE(project.pathNameTitle().contains(QLatin1String("[revision B closed]")),
				 locked && Revision::State(last) == Revision::State::Closed);
	}

		//The editors follow it as they do a project read-only
	void theEditorsAreTold()
	{
		QETProject project;
		project.addNewDiagram();
		QSignalSpy spy(&project, &QETProject::readOnlyChanged);
		project.setRevisions(revisions(Revision::State::Closed, Revision::State::Open));
		QCOMPARE(spy.count(), 0);
		project.setRevisions(revisions(Revision::State::Closed, Revision::State::Closed));
		QCOMPARE(spy.count(), 1);
		QCOMPARE(spy.at(0).at(1).toBool(), true);
		project.setRevisions(revisions(Revision::State::Open, Revision::State::Closed));
		QCOMPARE(spy.count(), 2);
		QCOMPARE(spy.at(1).at(1).toBool(), false);
	}

		//Undo and Redo would change a closed revision: the editor keeps
		//them off while it is locked
	void undoIsOffWhileLocked()
	{
		DiagramView *view = QetAppTest::view();
		QVERIFY(view);
		QETProject *project = view->diagram()->project();
		auto *undo_view = QetAppTest::editor()->findChild<QUndoView *>();
		QVERIFY(undo_view && undo_view->group());
		project->setRevisions(revisions(Revision::State::Closed, Revision::State::Open));
		QCOMPARE(undo_view->group()->activeStack(), project->undoStack());
		project->setRevisions(revisions(Revision::State::Closed, Revision::State::Closed));
		QCOMPARE(undo_view->group()->activeStack(), nullptr);
		QVERIFY(!undo_view->group()->canUndo());
		project->setRevisions(revisions(Revision::State::Open, Revision::State::Closed));
		QCOMPARE(undo_view->group()->activeStack(), project->undoStack());
	}

		//Locked, it is still saved, and opens locked
	void savedLocked()
	{
		const QString file = m_dir.filePath(QStringLiteral("locked.qet"));
		{
			QETProject project;
			project.addNewDiagram();
			project.setRevisions(revisions(Revision::State::Closed, Revision::State::Closed));
			project.setFilePath(file);
			const QETResult written = project.write();
			QVERIFY2(written.isOk(), qPrintable(written.errorMessage()));
			QVERIFY(project.isRevisionLocked());
		}
		QETProject again(file);
		QVERIFY(again.isRevisionLocked());
		QVERIFY(again.folios().first()->isReadOnly());
		QVERIFY(!again.isFileReadOnly());
	}

		//Close the revision asks what it was, and locks once applied;
		//Reopen unlocks. The page is applied while the project is locked
	void thePageClosesAndReopens()
	{
		QETProject project;
		project.addNewDiagram();
		project.setRevisions(revisions(Revision::State::Closed, Revision::State::Open));
		RevisionsConfigPage page(&project);
		auto *table = page.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		auto *close = page.findChild<QPushButton *>(QStringLiteral("closeRevision"));
		auto *reopen = page.findChild<QPushButton *>(QStringLiteral("reopenRevision"));
		QVERIFY(table && close && reopen);
		QVERIFY(close->isEnabled());
		QVERIFY(!reopen->isEnabled());

		QTimer::singleShot(0, this, [&]() {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			QVERIFY(dialog);
			QCOMPARE(dialog->findChild<QLineEdit *>(QStringLiteral("description"))->text(),
					 QStringLiteral("Pump"));
			QCOMPARE(dialog->findChild<QLineEdit *>(QStringLiteral("date"))->text(),
					 QDate::currentDate().toString(Qt::ISODate));
			dialog->findChild<QLineEdit *>(QStringLiteral("description"))->setText(QStringLiteral("Pump P2 added"));
			dialog->findChild<QLineEdit *>(QStringLiteral("approver"))->setText(QStringLiteral("JD"));
			dialog->accept();
		});
		close->click();
		QCOMPARE(table->item(1, 6)->text(), QStringLiteral("closed"));
		QCOMPARE(table->item(1, 2)->text(), QStringLiteral("Pump P2 added"));
		QCOMPARE(table->item(1, 4)->text(), QStringLiteral("JD"));
		page.applyConf();
		QVERIFY(project.isRevisionLocked());
		QCOMPARE(project.revisions().latest().approver, QStringLiteral("JD"));
		QCOMPARE(project.revisions().latest().date, QDate::currentDate().toString(Qt::ISODate));

			//Locked: the page still works, and Reopen unlocks
		RevisionsConfigPage again(&project);
		auto *table2 = again.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		auto *reopen2 = again.findChild<QPushButton *>(QStringLiteral("reopenRevision"));
		QVERIFY(again.findChild<QPushButton *>(QStringLiteral("startRevision"))->isEnabled());
		table2->setCurrentCell(1, 0);
		QVERIFY(reopen2->isEnabled());
		reopen2->click();
		QCOMPARE(table2->item(1, 6)->text(), QStringLiteral("open"));
		QVERIFY(!reopen2->isEnabled());
		again.applyConf();
		QVERIFY(!project.isRevisionLocked());
		QCOMPARE(project.revisions().openIndex(), 1);
	}

		//Cancelled, nothing changes
	void closingCanBeCancelled()
	{
		QETProject project;
		project.addNewDiagram();
		project.setRevisions(revisions(Revision::State::Closed, Revision::State::Open));
		RevisionsConfigPage page(&project);
		QTimer::singleShot(0, this, [&]() {
			if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
				dialog->reject();
		});
		page.findChild<QPushButton *>(QStringLiteral("closeRevision"))->click();
		auto *table = page.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		QCOMPARE(table->item(1, 6)->text(), QStringLiteral("open"));
	}
};

QET_APP_TEST_MAIN(tst_revisionlock)
#include "tst_revisionlock.moc"
