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
/*
	The Edit menu stays short enough to read: families of commands sit
	one level down, every action keeps its shortcut.
*/
#include "qetapptest.h"

#include <QMenuBar>

class tst_tidyeditmenu : public QObject
{
	Q_OBJECT

	private:
		QMenu *editMenu()
		{
			QETDiagramEditor *e = QetAppTest::editor();
			if (!e) return nullptr;
			for (QAction *a : e->menuBar()->actions())
				if (a->menu() && a->text() == QETDiagramEditor::tr("&Edit"))
					return a->menu();
			return nullptr;
		}

		static void collect(QMenu *menu, QList<QAction *> &into)
		{
			for (QAction *a : menu->actions()) {
				if (a->menu()) collect(a->menu(), into);
				else if (!a->isSeparator()) into << a;
			}
		}

	private slots:
		void initTestCase()
		{
			QVERIFY(QetAppTest::view());
		}

		void editMenuShort()
		{
			QMenu *edit = editMenu();
			QVERIFY(edit);
			int entries = 0;
			for (QAction *a : edit->actions())
				if (!a->isSeparator()) ++entries;
			QVERIFY2(entries <= 30, qPrintable(QString::number(entries)));
		}

		/*
			Every menu of the menu bar fits a laptop screen in one
			column: 1366x768, or 1920x1080 at 150 %, leaves about 700
			pixels below the menu bar. Past that Qt either splits the
			menu into columns that cover the drawing (Fusion) or scrolls
			it (Windows), and a submenu opened from the bottom rows has
			nowhere left to go.
		*/
		void everyMenuFits_data()
		{
			QTest::addColumn<QString>("title");
			QETDiagramEditor *e = QetAppTest::editor();
			QVERIFY(e);
			for (QAction *a : e->menuBar()->actions())
				if (a->menu())
					QTest::newRow(qPrintable(a->text())) << a->text();
		}

		void everyMenuFits()
		{
			QFETCH(QString, title);
			QMenu *menu = nullptr;
			for (QAction *a : QetAppTest::editor()->menuBar()->actions())
				if (a->menu() && a->text() == title) menu = a->menu();
			QVERIFY(menu);
				//Filled when opened (the windows list, the cabinet menu)
			emit menu->aboutToShow();
			int entries = 0, separators = 0;
			for (QAction *a : menu->actions()) {
				if (!a->isVisible()) continue;
				a->isSeparator() ? ++separators : ++entries;
			}
			qInfo("%s: %d entries, %d separators",
			      qPrintable(title), entries, separators);
			QVERIFY2(entries <= 22,
				 qPrintable(QStringLiteral("%1: %2 entries")
					    .arg(title).arg(entries)));
		}

		void movedActionsStillThere()
		{
			QList<QAction *> all;
			collect(editMenu(), all);
			for (const QString &name : {QStringLiteral("rotate_selection"),
						    QStringLiteral("rotate_texts"),
						    QStringLiteral("paste_origin")}) {
				QAction *a = QetAppTest::action(name);
				if (!a) continue;
				QVERIFY2(all.contains(a), qPrintable(name));
			}
			QAction *rotate = QetAppTest::action(QStringLiteral("rotate_selection"));
			QVERIFY(rotate);
			QVERIFY(!editMenu()->actions().contains(rotate));
			QVERIFY(!rotate->shortcut().isEmpty());
		}
};

QET_APP_TEST_MAIN(tst_tidyeditmenu)

#include "tst_tidyeditmenu.moc"
