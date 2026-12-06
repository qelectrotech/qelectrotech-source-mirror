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
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "factory/ui/revisionquerywidget.h"
#include "properties/revisionlist.h"
#include "qetapptest.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/revisionsconfigpage.h"
#include "ui/diagrampropertiesdialog.h"

#include <QApplication>
#include <QDialog>
#include <QDomDocument>
#include <QListWidget>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

/**
	#2069: a revision says which folios it changed. Ticked on the
	revision (Project properties > Revisions, Sheets column) or on the
	folio (Sheet properties); a summary shows one column per revision with
	an X where it changed the folio; a revision table can list only its
	own folio's revisions.
*/
class tst_revisionfolios : public QObject
{
	Q_OBJECT
	QTemporaryDir m_dir;

		/// A project of three folios, revision A changed the first and
		/// the third, B the second
	struct Fixture
	{
		QETProject project;
		QList<Diagram *> folios;
		Fixture()
		{
			for (int i = 0 ; i < 3 ; ++i)
				folios << project.addNewDiagram();
			RevisionList list;
			list.setRevisions({{QStringLiteral("A"), QStringLiteral("2026-11-01"),
								QStringLiteral("First issue"), QString(), QString(),
								{uuid(0), uuid(2)}},
							   {QStringLiteral("B"), QStringLiteral("2026-12-01"),
								QStringLiteral("Pump added"), QString(), QString(),
								{uuid(1)}}});
			project.setRevisions(list);
			project.dataBase()->updateDB();
		}
		QString uuid(int i) const {return folios.at(i)->uuid().toString();}
	};

	static QStringList column(const ProjectDBModel &model, int c)
	{
		QStringList values;
		for (int r = 0 ; r < model.rowCount() ; ++r)
			values << model.data(model.index(r, c)).toString();
		return values;
	}
	static QStringList headers(const ProjectDBModel &model)
	{
		QStringList values;
		for (int c = 0 ; c < model.columnCount() ; ++c)
			values << model.headerData(c, Qt::Horizontal).toString();
		return values;
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QETProject::setBackupEnabled(false);
	}

		//One attribute, written only when the revision has folios, so an
		//older QElectroTech reads the rest as before
	void xmlKeepsTheFolios()
	{
		Revision r{QStringLiteral("A"), {}, {}, {}, {}, {}};
		r.setChanged(QStringLiteral("{1}"), true);
		r.setChanged(QStringLiteral("{2}"), true);
		r.setChanged(QStringLiteral("{1}"), true);
		QCOMPARE(r.folios, QStringList({QStringLiteral("{1}"), QStringLiteral("{2}")}));
		r.setChanged(QStringLiteral("{1}"), false);
		QVERIFY(!r.changed(QStringLiteral("{1}")));
		QVERIFY(r.changed(QStringLiteral("{2}")));

		RevisionList list;
		list.setRevisions({r, {QStringLiteral("B"), {}, {}, {}, {}, {}}});
		QDomDocument document;
		const QDomElement e = list.toXml(document);
		QCOMPARE(e.firstChildElement().attribute(QStringLiteral("folios")), QStringLiteral("{2}"));
		QVERIFY(!e.lastChildElement().hasAttribute(QStringLiteral("folios")));
		QCOMPARE(RevisionList::fromXml(e), list);
	}

	void projectFilesKeepThem_data()
	{
		QTest::addColumn<QString>("file");
		QTest::newRow("qet") << QStringLiteral("folios.qet");
		QTest::newRow("qetz") << QStringLiteral("folios.qetz");
		QTest::newRow("qetdb") << QStringLiteral("folios.qetdb");
	}

	void projectFilesKeepThem()
	{
		QFETCH(QString, file);
		Fixture f;
		f.project.setFilePath(m_dir.filePath(file));
		const QETResult written = f.project.write();
		QVERIFY2(written.isOk(), qPrintable(written.errorMessage()));
		QETProject again(m_dir.filePath(file));
		QCOMPARE(again.revisions(), f.project.revisions());
	}

	void theViewGivesThem()
	{
		Fixture f;
		QSqlQuery query = f.project.dataBase()->newQuery(
			QStringLiteral("SELECT revision, folios FROM qet_revisions ORDER BY position"));
		QVERIFY(query.exec());
		QVERIFY(query.next());
		QCOMPARE(query.value(1).toString(), f.uuid(0) + QLatin1Char(' ') + f.uuid(2));
		QVERIFY(query.next());
		QCOMPARE(query.value(1).toString(), f.uuid(1));
	}

		//revision_marks is one column per revision, headed by its index,
		//X where it changed the folio; a revision more is a column more
	void aSummaryHasAColumnPerRevision()
	{
		Fixture f;
		ProjectDBModel model(&f.project);
		model.setIdentifier(QStringLiteral("summary"));
		model.setQuery(QStringLiteral("SELECT pos, revision_marks FROM project_summary_view ORDER BY pos"));
		QCOMPARE(headers(model), QStringList({QStringLiteral("Position"), QStringLiteral("A"),
											  QStringLiteral("B")}));
		QCOMPARE(column(model, 1), QStringList({QStringLiteral("X"), QString(), QStringLiteral("X")}));
		QCOMPARE(column(model, 2), QStringList({QString(), QStringLiteral("X"), QString()}));
			//The saved query keeps the key
		QVERIFY(model.queryString().contains(ProjectDBModel::revisionMarksKey()));

		QList<Revision> revisions = f.project.revisions().revisions();
		revisions << Revision{QStringLiteral("C"), {}, {}, {}, {}, {f.uuid(1), f.uuid(2)}};
		RevisionList three;
		three.setRevisions(revisions);
		f.project.setRevisions(three);
		QCOMPARE(headers(model), QStringList({QStringLiteral("Position"), QStringLiteral("A"),
											  QStringLiteral("B"), QStringLiteral("C")}));
		QCOMPARE(column(model, 3), QStringList({QString(), QStringLiteral("X"), QStringLiteral("X")}));

			//An update which renames no revision heads nothing again
		QSignalSpy headed(&model, &QAbstractItemModel::headerDataChanged);
		emit f.project.dataBase()->dataBaseUpdated();
		QCOMPARE(headed.count(), 0);

			//Renamed: the header follows
		revisions[0].revision = QStringLiteral("00");
		three.setRevisions(revisions);
		f.project.setRevisions(three);
		QCOMPARE(model.headerData(1, Qt::Horizontal).toString(), QStringLiteral("00"));
		QVERIFY(headed.count() > 0);

			//No revision: no column, and the query still runs
		f.project.setRevisions(RevisionList());
		QCOMPARE(headers(model), QStringList({QStringLiteral("Position")}));
		QCOMPARE(model.rowCount(), 3);
	}

		//The table's own folio: only the revisions that changed it
	void aRevisionTableCanListOnlyItsFolio()
	{
		Fixture f;
		QCOMPARE(RevisionQueryWidget::queryStr(false), RevisionQueryWidget::queryStr());
		RevisionQueryWidget widget;
		widget.setQuery(RevisionQueryWidget::queryStr(true));
		QCOMPARE(widget.query(), RevisionQueryWidget::queryStr(true));
		widget.setQuery(RevisionQueryWidget::queryStr(false));
		QCOMPARE(widget.query(), RevisionQueryWidget::queryStr(false));

		ProjectDBModel model(&f.project);
		model.setIdentifier(RevisionQueryWidget::modelIdentifier());
		model.setQuery(RevisionQueryWidget::queryStr(true));
			//On no folio yet: nothing
		QCOMPARE(model.rowCount(), 0);

			//Placed on the second folio, the table tells its model
		auto *table = new QetGraphicsTableItem();
		table->setModel(&model);
		f.folios.at(1)->addItem(table);
		QCOMPARE(model.folio(), f.uuid(1));
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("B")}));
		model.setFolio(f.uuid(2));
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("A")}));
		f.folios.at(1)->removeItem(table);
		delete table;
	}

		//The Sheets column: the folios by position, kept when applied
	void thePageShowsAndKeepsThem()
	{
		Fixture f;
		RevisionsConfigPage page(&f.project);
		auto *table = page.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		QVERIFY(table);
		QCOMPARE(table->columnCount(), 7);
		QCOMPARE(table->horizontalHeaderItem(5)->text(), QStringLiteral("Sheets"));
		QCOMPARE(table->item(0, 5)->text(), QStringLiteral("1, 3"));
		QCOMPARE(table->item(1, 5)->text(), QStringLiteral("2"));
		QVERIFY(!(table->item(0, 5)->flags() & Qt::ItemIsEditable));
		table->item(1, 2)->setText(QStringLiteral("Pump P2 added"));
		page.applyProjectConf();
		QCOMPARE(f.project.revisions().revisions().at(0).folios,
				 QStringList({f.uuid(0), f.uuid(2)}));
		QCOMPARE(f.project.revisions().revisions().at(1).folios, QStringList({f.uuid(1)}));

			//Ticked in the list the Sheets... button opens
		table->setCurrentCell(1, 0);
		QTimer::singleShot(0, this, [&]() {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			QVERIFY(dialog);
			auto *list = dialog->findChild<QListWidget *>(QStringLiteral("revisionFolios"));
			QVERIFY(list);
			QCOMPARE(list->count(), 3);
			QCOMPARE(list->item(1)->checkState(), Qt::Checked);
			list->item(2)->setCheckState(Qt::Checked);
			dialog->accept();
		});
		page.findChild<QPushButton *>(QStringLiteral("chooseFolios"))->click();
		QCOMPARE(table->item(1, 5)->text(), QStringLiteral("2, 3"));
		page.applyProjectConf();
		QCOMPARE(f.project.revisions().revisions().at(1).folios,
				 QStringList({f.uuid(1), f.uuid(2)}));
	}

		//Sheet properties: the revisions that changed this folio
	void sheetPropertiesTickThem()
	{
		Fixture f;
		QTimer::singleShot(0, this, [&]() {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			QVERIFY(dialog);
			auto *list = dialog->findChild<QListWidget *>(QStringLiteral("folioRevisions"));
			QVERIFY(list);
			QCOMPARE(list->count(), 2);
			QCOMPARE(list->item(0)->checkState(), Qt::Unchecked);
			QCOMPARE(list->item(1)->checkState(), Qt::Checked);
			list->item(0)->setCheckState(Qt::Checked);
			list->item(1)->setCheckState(Qt::Unchecked);
			dialog->accept();
		});
		DiagramPropertiesDialog::diagramPropertiesDialog(f.folios.at(1));
		const QList<Revision> revisions = f.project.revisions().revisions();
		QCOMPARE(revisions.at(0).folios, QStringList({f.uuid(0), f.uuid(2), f.uuid(1)}));
		QVERIFY(revisions.at(1).folios.isEmpty());
	}

		//No revision: Sheet properties has no list
	void noRevisionNoList()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		bool found = true;
		QTimer::singleShot(0, this, [&]() {
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			QVERIFY(dialog);
			found = dialog->findChild<QListWidget *>(QStringLiteral("folioRevisions"));
			dialog->reject();
		});
		DiagramPropertiesDialog::diagramPropertiesDialog(folio);
		QVERIFY(!found);
	}
};

QET_APP_TEST_MAIN(tst_revisionfolios)
#include "tst_revisionfolios.moc"
