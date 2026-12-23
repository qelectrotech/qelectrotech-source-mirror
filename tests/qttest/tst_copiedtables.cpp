// SPDX-License-Identifier: GPL-2.0-or-later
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

#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramview.h"
#include "elementspanel.h"
#include "elementspanelwidget.h"
#include "placecopy.h"
#include "projectview.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetgraphicsitem/ViewItem/ui/graphicstablepropertieseditor.h"
#include "qetmessagebox.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidgetItem>
#include <QUndoStack>
#include <QtTest>

/**
	A copied table is a table of its own: it has its own uuid, or a .qetdb
	keeps only one of the two, and its own list, or it shows nothing. A list
	which runs over several folios runs over their copies if they are copied
	together, and always stays whole on the folios copied.
*/
class tst_copiedtables : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	QPointer<QETProject> m_project;

	static QList<QetGraphicsTableItem *> tablesOf(Diagram *folio)
	{
		QList<QetGraphicsTableItem *> found;
		for (QGraphicsItem *item : folio->items(Qt::AscendingOrder))
			if (auto *table = dynamic_cast<QetGraphicsTableItem *>(item))
				found << table;
		return found;
	}

		/// What each table shows, a line per table: folio title, name, rows
	static QStringList shown(QETProject *project)
	{
		project->loadFolios();
		QStringList lines;
		for (Diagram *folio : project->folios())
			for (QetGraphicsTableItem *table : tablesOf(folio)) {
				const int first = table->previousTable()
						? table->previousTable()->displayNRowOffset() : 0;
				QStringList rows;
				for (int i = 0 ; i < table->displayedRowCount() ; ++i)
					rows << table->model()->index(first + i, 0).data().toString();
				lines << QStringLiteral("%1 %2: %3")
						 .arg(project->folioIndex(folio) + 1)
						 .arg(table->tableName(), rows.join(QLatin1Char(' ')));
			}
		return lines;
	}

	static int uuids(QETProject *project)
	{
		QSet<QUuid> found;
		for (Diagram *folio : project->folios())
			for (QetGraphicsTableItem *table : tablesOf(folio))
				found << table->uuid();
		return found.size();
	}

		/// One table on each of folios 2 to @p tables + 1, two rows each, of
		/// one list: the titles of the first six folios
	void make(int tables)
	{
		QVERIFY(QetAppTest::editor()->newProject());
		m_project = QetAppTest::editor()->currentProjectView()->project();
		while (m_project->folios().size() < 6) m_project->addNewDiagram();
		for (int i = 0 ; i < 6 ; ++i) {
			Diagram *folio = m_project->folios().at(i);
			auto block = folio->border_and_titleblock.exportTitleBlock();
			block.title = QStringLiteral("t%1").arg(i + 1);
			if (i > 0 && i <= tables) block.plant = QStringLiteral("P");
			folio->border_and_titleblock.importTitleBlock(block);
		}
		m_project->dataBase()->updateDB();
		auto *model = new ProjectDBModel(m_project, m_project);
		model->setQuery(QStringLiteral("SELECT DISTINCT title FROM project_summary_view "
									   "ORDER BY title"));
		QetGraphicsTableItem *previous = nullptr;
		for (int i = 1 ; i <= tables ; ++i) {
			auto *table = new QetGraphicsTableItem();
			table->setTableName(QStringLiteral("list %1").arg(i));
			m_project->folios().at(i)->addItem(table);
			table->setPos(50, 50);
			if (previous) table->setPreviousTable(previous);
			else table->setModel(model);
			table->setDisplayNRow(2);
			previous = table;
		}
	}

	void duplicate(const QList<int> &numbers)
	{
		auto *widget = QetAppTest::editor()->findChild<ElementsPanelWidget *>();
		QVERIFY(widget);
		ElementsPanel &panel = widget->elementsPanel();
		QList<Diagram *> wanted;
		for (int number : numbers) wanted << m_project->folios().at(number - 1);
		panel.clearSelection();
		QTreeWidgetItemIterator it(&panel);
		QList<QTreeWidgetItem *> items;
		for ( ; *it ; ++it) items << *it;
		QList<QTreeWidgetItem *> chosen;
		for (QTreeWidgetItem *item : items) {
			panel.clearSelection();
			item->setSelected(true);
			const QList<Diagram *> selected = panel.selectedDiagrams();
			if (selected.size() == 1 && wanted.contains(selected.first()))
				chosen << item;
		}
		panel.clearSelection();
		for (QTreeWidgetItem *item : chosen) item->setSelected(true);
		QCOMPARE(panel.selectedDiagrams().size(), numbers.size());
		widget->duplicateDiagram();
	}

	QStringList reopened(const QString &suffix)
	{
		const QString path = m_dir.filePath(
				QString::fromLatin1(QTest::currentTestFunction()) + suffix);
		m_project->setFilePath(path);
		if (!m_project->write().isOk()) return {QStringLiteral("not saved")};
		QETProject again(path);
		return shown(&again);
	}

		/// The project shows @p wanted, now and after a save in each format
	void check(const QStringList &wanted)
	{
			//As showing each folio does: a table finds the one before it
		for (Diagram *folio : m_project->folios())
			folio->refreshContents();
		QCOMPARE(shown(m_project), wanted);
		QCOMPARE(uuids(m_project), int(wanted.size()));
		QCOMPARE(reopened(QStringLiteral(".qet")), wanted);
		QCOMPARE(reopened(QStringLiteral(".qetdb")), wanted);
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QETProject::setBackupEnabled(false);
		QET::QetMessageBox::setNonInteractive(true);
		auto *panel = QetAppTest::editor()->findChild<ElementsPanelWidget *>();
		QVERIFY(panel);
		panel->elementsPanel().reload();
	}
	void cleanup()
	{
		if (!m_project) return;
		QTimer discard;
		connect(&discard, &QTimer::timeout, []() {
			auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
			if (auto *button = box ? box->button(QMessageBox::Discard) : nullptr)
				button->click();
		});
		discard.start(20);
		QetAppTest::editor()->closeProject(m_project);
		QVERIFY(QTest::qWaitFor([this]() {return m_project.isNull();}));
	}
	void aCopiedFolioKeepsItsTable()
	{
		make(1);
		const QSize size = tablesOf(m_project->folios().at(1)).first()->size();
		duplicate({2});
		check({QStringLiteral("2 list 1: t1 t2"), QStringLiteral("7 list 1: t1 t2")});
		QCOMPARE(tablesOf(m_project->folios().at(6)).first()->size(), size);
	}

		//The folio before it is not copied: the copy has a list of its own
	void theCopyOfAContinuationIsNotEmpty()
	{
		make(3);
		duplicate({3});
		check({QStringLiteral("2 list 1: t1 t2"), QStringLiteral("3 list 2: t3 t4"),
			   QStringLiteral("4 list 3: t5 t6"), QStringLiteral("7 list 2: t1 t2")});
	}

	void foliosCopiedTogetherShareTheirList()
	{
		make(3);
		duplicate({2, 3});
		check({QStringLiteral("2 list 1: t1 t2"), QStringLiteral("3 list 2: t3 t4"),
			   QStringLiteral("4 list 3: t5 t6"), QStringLiteral("7 list 1: t1 t2"),
			   QStringLiteral("8 list 2: t3 t4")});
	}

	void aCopiedPlantSharesItsList()
	{
		make(3);
		const QStringList before = shown(m_project);
		QVERIFY(PlaceCopy::copy(m_project, QStringLiteral("P"), QStringLiteral("Q")));
		check(before + QStringList{QStringLiteral("5 list 1: t1 t2"),
								   QStringLiteral("6 list 2: t3 t4"),
								   QStringLiteral("7 list 3: t5 t6")});
		m_project->undoStack()->undo();
		QCOMPARE(shown(m_project), before);
	}

		//It had no list: showing its properties ended the program
	void aPastedContinuationHasItsList()
	{
		make(3);
		Diagram *folio = m_project->folios().at(2);
		auto *view = qobject_cast<DiagramView *>(folio->views().value(0));
		QVERIFY(view);
		tablesOf(folio).first()->setSelected(true);
		view->copy();
		view->paste(QPointF(300, 300), QClipboard::Clipboard);
		check({QStringLiteral("2 list 1: t1 t2"), QStringLiteral("3 list 2: t3 t4"),
			   QStringLiteral("3 list 2: t1 t2"), QStringLiteral("4 list 3: t5 t6")});
	}

		//Two tables with one uuid, as an older version saved a copied folio
	void aCopyOfAnOlderVersionIsRepaired()
	{
		make(1);
		duplicate({2});
		const QString path = m_dir.filePath(QStringLiteral("older.qet"));
		m_project->setFilePath(path);
		QVERIFY(m_project->write().isOk());
		QFile file(path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QByteArray content = file.readAll();
		file.close();
		const QUuid own = tablesOf(m_project->folios().at(1)).first()->uuid();
		const QUuid copied = tablesOf(m_project->folios().at(6)).first()->uuid();
		QCOMPARE(content.count(copied.toByteArray()), 1);
		content.replace(copied.toByteArray(), own.toByteArray());
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(content);
		file.close();

		const QStringList wanted{QStringLiteral("2 list 1: t1 t2"),
								 QStringLiteral("7 list 1: t1 t2")};
		QUuid renewed;
		for (int open = 0 ; open < 2 ; ++open) {
			QETProject older(path);
			QCOMPARE(shown(&older), wanted);
			QCOMPARE(uuids(&older), 2);
			QCOMPARE(tablesOf(older.folios().at(1)).first()->uuid(), own);
			const QUuid now = tablesOf(older.folios().at(6)).first()->uuid();
			if (open) QCOMPARE(now, renewed);
			renewed = now;
		}
			//Saved without a look at its folios
		const QString saved = m_dir.filePath(QStringLiteral("older.qetdb"));
		{
			QETProject older(path);
			older.setFilePath(saved);
			QVERIFY(older.write().isOk());
		}
		QETProject again(saved);
		QCOMPARE(shown(&again), wanted);
	}

		//Its own file may hold one, copied by an older version
	void aTableWithoutAListCanBeLookedAt()
	{
		QETProject project;
		auto *table = new QetGraphicsTableItem();
		project.addNewDiagram()->addItem(table);
		GraphicsTablePropertiesEditor editor(table);
		QCOMPARE(table->displayedRowCount(), 0);
	}
};

QET_APP_TEST_MAIN(tst_copiedtables)
#include "tst_copiedtables.moc"
