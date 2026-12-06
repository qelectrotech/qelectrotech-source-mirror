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
#include "QPropertyUndoCommand/qpropertyundocommand.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "elementsmover.h"
#include "properties/revisionlist.h"
#include "qetapptest.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/revisionsconfigpage.h"
#include "ui/diagrampropertiesdialog.h"
#include "undocommand/changetitleblockcommand.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "diagramcontent.h"
#include "panel/panelshapewidget.h"

#include <QApplication>
#include <QDialog>
#include <QDomDocument>
#include <QListWidget>
#include <QTimer>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtTest>

/**
	#2069: an open revision ticks the sheets edited while it is open.
	Started and closed on Project properties > Revisions; saved as
	state="open" / "closed" on the revision.
*/
class tst_revisionautomark : public QObject
{
	Q_OBJECT
	QTemporaryDir m_dir;

	struct Fixture
	{
		QETProject project;
		QList<Diagram *> folios;
		explicit Fixture(Revision::State state = Revision::State::Open)
		{
			for (int i = 0 ; i < 3 ; ++i)
				folios << project.addNewDiagram();
			RevisionList list;
			list.setRevisions({{QStringLiteral("A"), {}, QStringLiteral("First issue"), {}, {}, {},
								Revision::State::Closed},
							   {QStringLiteral("B"), {}, QStringLiteral("Pump"), {}, {}, {}, state}});
			project.setRevisions(list);
			settle();
		}
		QString uuid(int i) const {return folios.at(i)->uuid().toString();}
		QStringList ticked(int revision = 1) const
		{
			return project.revisions().revisions().at(revision).folios;
		}
			/// What the folios did to be made is no edit
		void settle()
		{
			QCoreApplication::processEvents();
			project.dataBase()->updateDB();
			project.dataBase()->takeEditedFolios();
		}
			/// An edit of folio @p i through its own undo stack, as Sheet
			/// properties makes one
		void editTitleBlock(int i)
		{
			Diagram *folio = folios.at(i);
			TitleBlockProperties before = folio->border_and_titleblock.exportTitleBlock();
			TitleBlockProperties after = before;
			after.title = QStringLiteral("Edited %1").arg(i);
			folio->undoStack().push(new ChangeTitleBlockCommand(folio, before, after));
		}
	};

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QETProject::setBackupEnabled(false);
	}

	void xmlKeepsTheState()
	{
		RevisionList list;
		list.setRevisions({{QStringLiteral("A"), {}, {}, {}, {}, {}, Revision::State::Closed},
						   {QStringLiteral("B"), {}, {}, {}, {}, {}, Revision::State::Open},
						   {QStringLiteral("C"), {}, {}, {}, {}, {}, Revision::State::None}});
		QDomDocument document;
		const QDomElement e = list.toXml(document);
		const QDomNodeList rows = e.elementsByTagName(QStringLiteral("revision"));
		QCOMPARE(rows.at(0).toElement().attribute(QStringLiteral("state")), QStringLiteral("closed"));
		QCOMPARE(rows.at(1).toElement().attribute(QStringLiteral("state")), QStringLiteral("open"));
		QVERIFY(!rows.at(2).toElement().hasAttribute(QStringLiteral("state")));
		QCOMPARE(RevisionList::fromXml(e), list);
		QCOMPARE(list.openIndex(), 1);
		QCOMPARE(RevisionList().openIndex(), -1);
	}

		//An edit pushed by a folio ticks it, once, on the open revision
	void anEditTicksItsSheet()
	{
		Fixture f;
		QVERIFY(f.ticked().isEmpty());
		f.editTitleBlock(1);
		QCOMPARE(f.ticked(), QStringList({f.uuid(1)}));
		f.editTitleBlock(1);
		f.project.undoStack()->undo();
		QCOMPARE(f.ticked(), QStringList({f.uuid(1)}));
		QVERIFY(f.project.revisions().revisions().at(0).folios.isEmpty());
	}

		//An edit pushed on the project's stack (a script, search and
		//replace) ticks the folios whose items it changed
	void anItemChangedTicksItsSheet()
	{
		Fixture f;
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 50), QetShapeItem::Rectangle);
		f.folios.at(2)->addItem(shape);
		f.settle();
		QVERIFY(f.ticked().isEmpty());
		auto *move = new QPropertyUndoCommand(shape, "pos", shape->pos(), QPointF(100, 100));
		f.project.undoStack()->push(move);
		QCOMPARE(f.ticked(), QStringList({f.uuid(2)}));
	}

		//A deletion pushed on the project's stack ticks its folio
	void aDeletionTicksItsSheet()
	{
		Fixture f;
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 50), QetShapeItem::Rectangle);
		f.folios.at(2)->addItem(shape);
		f.settle();
		shape->setSelected(true);
		const DiagramContent content(f.folios.at(2));
		QVERIFY(content.m_shapes.contains(shape));
		f.project.undoStack()->push(new DeleteQGraphicsItemCommand(f.folios.at(2), content));
		QVERIFY(!shape->scene());
		QCOMPARE(f.ticked(), QStringList({f.uuid(2)}));
	}

		//What only watches the stack (the shape panel following the
		//shape selected) is no edit of that shape's folio
	void watchingIsNoEdit()
	{
		Fixture f;
		auto *watched = new QetShapeItem(QPointF(0, 0), QPointF(50, 50), QetShapeItem::Rectangle);
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 50), QetShapeItem::Rectangle);
		f.folios.at(0)->addItem(watched);
		f.folios.at(2)->addItem(shape);
		f.settle();
		PanelShapePropertiesWidget panel(nullptr);
		panel.setItem(watched);
		f.project.undoStack()->push(new QPropertyUndoCommand(shape, "pos", shape->pos(), QPointF(20, 20)));
		QCOMPARE(f.ticked(), QStringList({f.uuid(2)}));
	}

		//A table on a folio follows what changes elsewhere: that is no
		//edit of its folio
	void aTableRefreshedIsNoEdit()
	{
		Fixture f;
		ProjectDBModel model(&f.project);
		model.setIdentifier(QStringLiteral("summary"));
		model.setQuery(QStringLiteral("SELECT title, pos FROM project_summary_view ORDER BY pos"));
		auto *table = new QetGraphicsTableItem();
		table->setModel(&model);
		f.folios.at(0)->addItem(table);
		f.settle();
		f.editTitleBlock(2);
		f.project.dataBase()->updateDB();
		QCoreApplication::processEvents();
		f.editTitleBlock(2);
		QCOMPARE(f.ticked(), QStringList({f.uuid(2)}));
		f.folios.at(0)->removeItem(table);
		delete table;
	}

		//A drag called off is no edit: the next edit ticks only its own
		//folio
	void aCancelledDragIsNoEdit()
	{
		Fixture f;
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 50), QetShapeItem::Rectangle);
		f.folios.at(0)->addItem(shape);
		f.settle();
		shape->setSelected(true);
		ElementsMover &mover = f.folios.at(0)->elementsMover();
			//No driver: the mouse moves a driver itself
		QVERIFY(mover.beginMovement(f.folios.at(0), nullptr) >= 0);
		mover.continueMovement(QPointF(40, 40));
		QCOMPARE(shape->pos(), QPointF(40, 40));
		mover.cancelMovement();
		QCOMPARE(shape->pos(), QPointF(0, 0));
		f.editTitleBlock(2);
		QCOMPARE(f.ticked(), QStringList({f.uuid(2)}));
	}

		//Sheet properties: its title block edited and OK pressed, the
		//folio stays ticked -- the box shown unticked is not unticked
	void sheetPropertiesKeepsTheTick()
	{
		Fixture f;
		QTimer::singleShot(0, this, [&]() {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			QVERIFY(dialog);
				//As the dialog's own title block change is pushed, before
				//the revisions are applied
			f.editTitleBlock(1);
			QCOMPARE(f.ticked(), QStringList({f.uuid(1)}));
			dialog->accept();
		});
		DiagramPropertiesDialog::diagramPropertiesDialog(f.folios.at(1));
		QCOMPARE(f.ticked(), QStringList({f.uuid(1)}));

			//Unticked by hand, it is unticked
		QTimer::singleShot(0, this, [&]() {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			QVERIFY(dialog);
			auto *list = dialog->findChild<QListWidget *>(QStringLiteral("folioRevisions"));
			QVERIFY(list);
			list->item(1)->setCheckState(Qt::Unchecked);
			dialog->accept();
		});
		DiagramPropertiesDialog::diagramPropertiesDialog(f.folios.at(1));
		QVERIFY(f.ticked().isEmpty());
	}

		//Edited before a revision was opened: not the revision's
	void anEditBeforeStartingIsNotTicked()
	{
		Fixture f{Revision::State::Closed};
		auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 50), QetShapeItem::Rectangle);
		f.folios.at(0)->addItem(shape);
		f.settle();
			//Moved with no command pushed, as a drag on a locked folio
		shape->setPos(QPointF(30, 30));
		QList<Revision> revisions = f.project.revisions().revisions();
		revisions[1].state = Revision::State::Open;
		RevisionList list;
		list.setRevisions(revisions);
		f.project.setRevisions(list);
		f.editTitleBlock(2);
		QCOMPARE(f.ticked(), QStringList({f.uuid(2)}));
	}

	void nothingTickedWithoutAnOpenRevision_data()
	{
		QTest::addColumn<int>("state");
		QTest::newRow("none") << int(Revision::State::None);
		QTest::newRow("closed") << int(Revision::State::Closed);
	}

	void nothingTickedWithoutAnOpenRevision()
	{
		QFETCH(int, state);
		Fixture f{Revision::State(state)};
		f.editTitleBlock(0);
		QVERIFY(f.ticked().isEmpty());
		QVERIFY(f.ticked(0).isEmpty());
	}

		//Reading the project is no edit
	void openingTicksNothing()
	{
		const QString file = m_dir.filePath(QStringLiteral("open.qet"));
		{
			Fixture f;
			auto *shape = new QetShapeItem(QPointF(0, 0), QPointF(50, 50), QetShapeItem::Rectangle);
			f.folios.at(0)->addItem(shape);
			f.settle();
			f.project.setFilePath(file);
			const QETResult written = f.project.write();
			QVERIFY2(written.isOk(), qPrintable(written.errorMessage()));
		}
		QETProject again(file);
		QCOMPARE(again.revisions().openIndex(), 1);
		QCoreApplication::processEvents();
		again.dataBase()->updateDB();
		QVERIFY(again.revisions().revisions().at(1).folios.isEmpty());
			//And the first edit ticks only its folio
		Diagram *folio = again.folios().at(2);
		TitleBlockProperties before = folio->border_and_titleblock.exportTitleBlock();
		TitleBlockProperties after = before;
		after.title = QStringLiteral("Edited");
		folio->undoStack().push(new ChangeTitleBlockCommand(folio, before, after));
		QCOMPARE(again.revisions().revisions().at(1).folios,
				 QStringList({folio->uuid().toString()}));
	}

		//Start a revision: the next index, open; Close the revision
	void thePageStartsAndClosesIt()
	{
		Fixture f{Revision::State::Closed};
		RevisionsConfigPage page(&f.project);
		auto *table = page.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		auto *start = page.findChild<QPushButton *>(QStringLiteral("startRevision"));
		auto *close = page.findChild<QPushButton *>(QStringLiteral("closeRevision"));
		QVERIFY(table && start && close);
		QCOMPARE(table->horizontalHeaderItem(6)->text(), QStringLiteral("Status"));
		QCOMPARE(table->item(1, 6)->text(), QStringLiteral("closed"));
		QVERIFY(start->isEnabled());
		QVERIFY(!close->isEnabled());
		start->click();
		QCOMPARE(table->rowCount(), 3);
		QCOMPARE(table->item(2, 0)->text(), QStringLiteral("C"));
		QCOMPARE(table->item(2, 1)->text(), QDate::currentDate().toString(Qt::ISODate));
		QCOMPARE(table->item(2, 6)->text(), QStringLiteral("open"));
			//One open at a time
		QVERIFY(!start->isEnabled());
		QVERIFY(close->isEnabled());
		page.applyProjectConf();
		QCOMPARE(f.project.revisions().openIndex(), 2);
		f.editTitleBlock(0);
		QCOMPARE(f.ticked(2), QStringList({f.uuid(0)}));

		RevisionsConfigPage again(&f.project);
		auto *table2 = again.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		QCOMPARE(table2->item(2, 5)->text(), QStringLiteral("1"));
			//Close the revision asks what it was (tst_revisionlock)
		QTimer::singleShot(0, this, []() {
			if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
				dialog->accept();
		});
		again.findChild<QPushButton *>(QStringLiteral("closeRevision"))->click();
		QCOMPARE(table2->item(2, 6)->text(), QStringLiteral("closed"));
		again.applyProjectConf();
		QCOMPARE(f.project.revisions().openIndex(), -1);
		f.editTitleBlock(1);
		QCOMPARE(f.ticked(2), QStringList({f.uuid(0)}));
	}

	void nextIndex_data()
	{
		QTest::addColumn<QString>("last");
		QTest::addColumn<QString>("next");
		QTest::newRow("letter") << QStringLiteral("B") << QStringLiteral("C");
		QTest::newRow("number") << QStringLiteral("09") << QStringLiteral("10");
		QTest::newRow("Z") << QStringLiteral("Z") << QString();
		QTest::newRow("text") << QStringLiteral("rev 3") << QString();
	}

	void nextIndex()
	{
		QFETCH(QString, last);
		QFETCH(QString, next);
		QETProject project;
		project.addNewDiagram();
		RevisionList list;
		list.setRevisions({{last, {}, {}, {}, {}, {}, Revision::State::Closed}});
		project.setRevisions(list);
		RevisionsConfigPage page(&project);
		page.findChild<QPushButton *>(QStringLiteral("startRevision"))->click();
		auto *table = page.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		QCOMPARE(table->item(1, 0)->text(), next);
	}
};

QET_APP_TEST_MAIN(tst_revisionautomark)
#include "tst_revisionautomark.moc"
