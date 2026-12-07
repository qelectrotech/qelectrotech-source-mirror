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
#include "diagramview.h"
#include "properties/revisionlist.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetproject.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "ui/configpage/revisionsconfigpage.h"

#include <QDomDocument>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTableWidget>
#include <QtTest>

/**
	#2069: who edits a revision, and what it changed. The User name
	setting (General > Projects, the login name when empty) is the author
	of a revision started and is added to it by each edit; the items
	edited while it is open are kept on it and framed on screen, never
	in print.
*/
class tst_revisionusermarks : public QObject
{
	Q_OBJECT

	struct Fixture
	{
		QETProject project;
		Diagram *folio = nullptr;
		QetShapeItem *shape = nullptr;
		QetShapeItem *other = nullptr;
		Fixture()
		{
			folio = project.addNewDiagram();
			shape = new QetShapeItem(QPointF(100, 100), QPointF(200, 160), QetShapeItem::Rectangle);
			other = new QetShapeItem(QPointF(400, 100), QPointF(500, 160), QetShapeItem::Rectangle);
			folio->addItem(shape);
			folio->addItem(other);
			RevisionList list;
			list.setRevisions({{QStringLiteral("A"), {}, QStringLiteral("Pump"), QStringLiteral("SR"),
								{}, {}, Revision::State::Open}});
			project.setRevisions(list);
			QCoreApplication::processEvents();
			project.dataBase()->updateDB();
			project.dataBase()->takeEditedFolios();
			project.dataBase()->takeEditedItems();
		}
		void moveShape()
		{
			project.undoStack()->push(new QPropertyUndoCommand(shape, "pos", shape->pos(), QPointF(10, 10)));
		}
		Revision open() const {return project.revisions().revisions().at(0);}
	};

		//Pixels of the mark's orange in @p image
	static int orange(const QImage &image)
	{
		int count = 0;
		for (int y = 0 ; y < image.height() ; ++y)
			for (int x = 0 ; x < image.width() ; ++x) {
				const QColor c = image.pixelColor(x, y);
				if (c.red() > 230 && c.green() > 110 && c.green() < 170 && c.blue() < 60)
					++count;
			}
		return count;
	}

private slots:
	void init()
	{
		QSettings().remove(QStringLiteral("general/user_name"));
		QSettings().remove(QStringLiteral("diagrameditor/revision_changes"));
		qputenv("USER", "login");
	}

	void theUserName()
	{
		QCOMPARE(QETApp::systemUserName(), QStringLiteral("login"));
		QCOMPARE(QETApp::userName(), QStringLiteral("login"));
		QSettings().setValue(QStringLiteral("general/user_name"), QStringLiteral(" Jo Doe "));
		QCOMPARE(QETApp::userName(), QStringLiteral("Jo Doe"));
	}

		//General > Projects > User name: empty, the login name shows
	void theSettingsPageKeepsIt()
	{
		GeneralConfigurationPage page;
		auto *edit = page.findChild<QLineEdit *>(QStringLiteral("m_user_name_le"));
		QVERIFY(edit);
		QVERIFY(edit->text().isEmpty());
		QCOMPARE(edit->placeholderText(), QStringLiteral("login"));
		edit->setText(QStringLiteral("JD "));
		page.applyConf();
		QCOMPARE(QSettings().value(QStringLiteral("general/user_name")).toString(), QStringLiteral("JD"));
	}

		//Start a revision: its author is the user
	void aRevisionStartedIsTheUsers()
	{
		QSettings().setValue(QStringLiteral("general/user_name"), QStringLiteral("JD"));
		QETProject project;
		project.addNewDiagram();
		RevisionsConfigPage page(&project);
		page.findChild<QPushButton *>(QStringLiteral("startRevision"))->click();
		auto *table = page.findChild<QTableWidget *>(QStringLiteral("revisionTable"));
		QCOMPARE(table->item(0, 3)->text(), QStringLiteral("JD"));
	}

		//An edit adds its user to the open revision, once, and keeps the
		//items it edited
	void anEditKeepsWhoAndWhat()
	{
		QSettings().setValue(QStringLiteral("general/user_name"), QStringLiteral("JD"));
		Fixture f;
		f.moveShape();
		QCOMPARE(f.open().author, QStringLiteral("SR, JD"));
		QCOMPARE(f.open().items, QStringList({f.shape->uuid().toString()}));
		QVERIFY(f.project.openRevisionItems().contains(f.shape->uuid().toString()));
		QVERIFY(!f.project.openRevisionItems().contains(f.other->uuid().toString()));
		f.moveShape();
		QCOMPARE(f.open().author, QStringLiteral("SR, JD"));
		QCOMPARE(f.open().items.size(), 1);

			//Kept in the file, and by the Revisions page
		QDomDocument document;
		QCOMPARE(RevisionList::fromXml(f.project.revisions().toXml(document)), f.project.revisions());
		RevisionsConfigPage page(&f.project);
		page.applyProjectConf();
		QCOMPARE(f.open().items, QStringList({f.shape->uuid().toString()}));

			//Closed: nothing is marked any more
		QList<Revision> revisions = f.project.revisions().revisions();
		revisions[0].state = Revision::State::Closed;
		RevisionList closed;
		closed.setRevisions(revisions);
		f.project.setRevisions(closed);
		QVERIFY(f.project.openRevisionItems().isEmpty());
	}

		//Items added to a revision are in no table: no table is told to
		//read the database again for them
	void itemsAloneRefreshNoTable()
	{
		Fixture f;
		QSignalSpy refreshed(f.project.dataBase(), &projectDataBase::dataBaseUpdated);
		QSignalSpy marked(&f.project, &QETProject::revisionsChanged);
		QList<Revision> revisions = f.project.revisions().revisions();
		revisions[0].items << f.shape->uuid().toString();
		RevisionList list;
		list.setRevisions(revisions);
		f.project.setRevisions(list);
		QCOMPARE(refreshed.count(), 0);
		QCOMPARE(marked.count(), 1);
		QVERIFY(f.project.openRevisionItems().contains(f.shape->uuid().toString()));
		revisions[0].description = QStringLiteral("Pump P2");
		list.setRevisions(revisions);
		f.project.setRevisions(list);
		QCOMPARE(refreshed.count(), 1);
	}

		//Framed in the view, never when the folio itself is drawn (print,
		//export); and not at all with the setting off
	void markedOnScreenOnly()
	{
		Fixture f;
		f.moveShape();
		DiagramView view(f.folio);
		view.resize(900, 700);
			//Grabbed, not shown: shown, a view asks its editor for the
			//grid, and here it has none
		view.fitInView(f.shape->sceneBoundingRect().adjusted(-200, -200, 200, 200), Qt::KeepAspectRatio);
		QCoreApplication::processEvents();
		const QImage shown = view.grab().toImage();
		QVERIFY(orange(shown) > 0);
			//Within what a move of the item draws again (its bounds and
			//the view's 2 pixels around them), or it leaves traces
		const QRect redrawn = view.mapFromScene(f.shape->sceneBoundingRect())
				.boundingRect().adjusted(-2, -2, 2, 2);
		QImage outside = shown;
		{
			QPainter painter(&outside);
			painter.fillRect(redrawn, Qt::white);
		}
		QCOMPARE(orange(outside), 0);

		view.setRevisionChangesShown(false);
		QCoreApplication::processEvents();
		QCOMPARE(orange(view.grab().toImage()), 0);
		view.setRevisionChangesShown(true);

		QImage printed(800, 600, QImage::Format_ARGB32);
		printed.fill(Qt::white);
		{
			QPainter painter(&printed);
			f.folio->render(&painter, QRectF(), f.shape->sceneBoundingRect().adjusted(-200, -200, 200, 200));
		}
		QCOMPARE(orange(printed), 0);
	}
};

QET_APP_TEST_MAIN(tst_revisionusermarks)
#include "tst_revisionusermarks.moc"
