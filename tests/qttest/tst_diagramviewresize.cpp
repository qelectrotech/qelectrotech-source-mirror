/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#include "qetapptest.h"
#include "qetproject.h"

#include <QDockWidget>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QScrollBar>
#include <QTabWidget>
#include <QToolBar>

/**
	The drawing does not move on screen when a dock beside the folio is
	widened, narrowed or folded, on the left as on the right. The view was
	anchored under the mouse: with the pointer out of it, the drawing moved
	by half the change.
*/
class tst_diagramviewresize : public QObject
{
	Q_OBJECT

	DiagramView *m_view = nullptr;

		//The point of the folio seen at @p place of the window
	static QPointF seenAt(const DiagramView *view, const QPoint &place)
	{
		return view->mapToScene(view->viewport()->mapFrom(view->window(), place));
	}

		//The middle of the view, as a place of the window
	static QPoint middle(const DiagramView *view)
	{
		return view->viewport()->mapTo(view->window(), view->viewport()->rect().center());
	}

	static QString text(const QPointF &p)
	{
		return QStringLiteral("(%1, %2)").arg(p.x()).arg(p.y());
	}

	static void settle()
	{
		QTest::qWait(100);
	}

		//QElectroTech sets the direction before any window is shown. Set later,
		//it moves the scroll bar without a resize: make one.
	void setDirection(Qt::LayoutDirection direction)
	{
		if (m_view->layoutDirection() == direction) {
			return;
		}
		m_view->setLayoutDirection(direction);
		QETDiagramEditor *editor = QetAppTest::editor();
		editor->resize(1600, 960);
		settle();
		editor->resize(1600, 1000);
		settle();
	}

	private slots:
		void initTestCase()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			m_view = QetAppTest::view();
			QVERIFY(editor && m_view);
			editor->showNormal();
			editor->resize(1600, 1000);
			QVERIFY(QTest::qWaitForWindowExposed(editor));
		}

			//Folios in tabs, zoomed in, scrolled to the middle
		void init()
		{
			setDirection(Qt::LeftToRight);
			m_view->setCellRulersShown(false);
			auto *area = QetAppTest::editor()->findChild<QMdiArea *>();
			QVERIFY(area);
			area->setViewMode(QMdiArea::TabbedView);
			DiagramView *view = m_view;
			view->setTransform(QTransform::fromScale(4, 4));
			settle();
			QScrollBar *across = view->horizontalScrollBar();
			QScrollBar *down = view->verticalScrollBar();
			QVERIFY(across->maximum() > 400 && down->maximum() > 0);
			across->setValue(across->maximum() / 2);
			down->setValue(down->maximum() / 2);
			settle();
		}

		void aDockWidened_data()
		{
			QTest::addColumn<QString>("name");
			QTest::addColumn<bool>("right_to_left");
			QTest::newRow("on the right") << "elements_collection_widget" << false;
			QTest::newRow("on the left") << "projects panel" << false;
			QTest::newRow("on the right, right to left") << "elements_collection_widget" << true;
			QTest::newRow("on the left, right to left") << "projects panel" << true;
		}

		void aDockWidened()
		{
			QFETCH(QString, name);
			QFETCH(bool, right_to_left);
			QETDiagramEditor *editor = QetAppTest::editor();
			DiagramView *view = m_view;
			auto *dock = editor->findChild<QDockWidget *>(name);
			QVERIFY(dock);
			setDirection(right_to_left ? Qt::RightToLeft : Qt::LeftToRight);
			dock->show();
			dock->raise();
			settle();
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			const int width = view->width();
			const int dock_width = dock->width();

			editor->resizeDocks({dock}, {dock_width + 150}, Qt::Horizontal);
			QTRY_COMPARE(view->width(), width - 150);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));

			editor->resizeDocks({dock}, {dock_width}, Qt::Horizontal);
			QTRY_COMPARE(view->width(), width);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));
		}

		void theLeftDocksFolded_data()
		{
			QTest::addColumn<QString>("start");
			QTest::addColumn<bool>("still");
			QTest::newRow("from the middle") << "middle" << true;
			QTest::newRow("from the right end") << "right" << true;
				//Nothing left to scroll: only the way back is exact
			QTest::newRow("from the left end") << "left" << false;
			QTest::newRow("the whole folio shown") << "whole" << false;
			QTest::newRow("near the left end, with rulers") << "rulers" << false;
		}

		void theLeftDocksFolded()
		{
			QFETCH(QString, start);
			QFETCH(bool, still);
			DiagramView *view = m_view;
			QAction *fold = QetAppTest::action(QStringLiteral("fold_left_docks"));
			QVERIFY(fold);
			QScrollBar *across = view->horizontalScrollBar();
			if (start == QLatin1String("whole")) {
				view->zoomFit();
			} else if (start == QLatin1String("rulers")) {
				across->setValue(150);
				view->setCellRulersShown(true);
			} else if (start != QLatin1String("middle")) {
				across->setValue(start == QLatin1String("left") ? across->minimum() : across->maximum());
			}
			settle();
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			const int width = view->width();

			fold->trigger();
			QTRY_VERIFY(view->width() > width + 100);
			settle();
			if (still) {
				QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
						 qPrintable(text(before) + " became " + text(seenAt(view, place))));
			}

			fold->trigger();
			QTRY_COMPARE(view->width(), width);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " came back as " + text(seenAt(view, place))));
		}

			//Scrolled between folding and unfolding: nothing to catch up
		void scrolledWhileFolded()
		{
			DiagramView *view = m_view;
			QAction *fold = QetAppTest::action(QStringLiteral("fold_left_docks"));
			QVERIFY(fold);
			view->horizontalScrollBar()->setValue(0);
			settle();
			const int width = view->width();
			fold->trigger();
			QTRY_VERIFY(view->width() > width + 100);
			settle();
			view->horizontalScrollBar()->setValue(600);
			settle();
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			fold->trigger();
			QTRY_COMPARE(view->width(), width);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));
		}

			//Folded at the left end, scrolled away and back to that end: what
			//the fold could not scroll is forgotten
		void scrolledAwayAndBackWhileFolded()
		{
			DiagramView *view = m_view;
			QAction *fold = QetAppTest::action(QStringLiteral("fold_left_docks"));
			QVERIFY(fold);
			QScrollBar *across = view->horizontalScrollBar();
			across->setValue(across->minimum());
			settle();
			const int width = view->width();
			fold->trigger();
			QTRY_VERIFY(view->width() > width + 100);
			settle();
			across->setValue(600);
			settle();
			across->setValue(across->minimum());
			settle();
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			fold->trigger();
			QTRY_COMPARE(view->width(), width);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));
		}

			//A row of tools taken from the top to the bottom: the folio moves in
			//the window and keeps its size. The next resize must not move the
			//drawing either.
		void aToolBarMoved()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			DiagramView *view = m_view;
			auto *dock = editor->findChild<QDockWidget *>(QStringLiteral("projects panel"));
			QVERIFY(dock);
			QToolBar bar;
			bar.setObjectName(QStringLiteral("test_bar"));
			bar.addAction(QStringLiteral("Test"));
			editor->addToolBarBreak(Qt::TopToolBarArea);
			editor->addToolBar(Qt::TopToolBarArea, &bar);
			bar.show();
			settle();
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			const QSize size = view->size();
			const int top = view->mapTo(editor, QPoint(0, 0)).y();

			editor->addToolBar(Qt::BottomToolBarArea, &bar);
			QTRY_VERIFY(view->mapTo(editor, QPoint(0, 0)).y() < top - 10);
			settle();
			QCOMPARE(view->size(), size);
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));

			const QPointF then = seenAt(view, place);
			const int dock_width = dock->width();
			editor->resizeDocks({dock}, {dock_width + 150}, Qt::Horizontal);
			QTRY_COMPARE(view->width(), size.width() - 150);
			settle();
			const QPointF after = seenAt(view, place);
			editor->resizeDocks({dock}, {dock_width}, Qt::Horizontal);
			editor->removeToolBar(&bar);
			settle();
			QVERIFY2(QLineF(after, then).length() < 1,
					 qPrintable(text(then) + " became " + text(after)));
		}

			//A row of tools comes above the folio, then goes
		void aToolBarAdded_data()
		{
			QTest::addColumn<bool>("at_the_bottom");
			QTest::newRow("from the middle") << false;
			QTest::newRow("from the bottom") << true;
		}

		void aToolBarAdded()
		{
			QFETCH(bool, at_the_bottom);
			QETDiagramEditor *editor = QetAppTest::editor();
			DiagramView *view = m_view;
			if (at_the_bottom) {
				view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
				settle();
			}
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			const int height = view->height();
			QToolBar bar;
			bar.setObjectName(QStringLiteral("test_bar"));
			bar.addAction(QStringLiteral("Test"));

			editor->addToolBarBreak(Qt::TopToolBarArea);
			editor->addToolBar(Qt::TopToolBarArea, &bar);
			bar.show();
			QTRY_VERIFY(view->height() < height);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));

			editor->removeToolBar(&bar);
			QTRY_COMPARE(view->height(), height);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));
		}

			//The window made smaller, which narrows the dock on the left too
		void theWindowResized()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			DiagramView *view = m_view;
			auto *dock = editor->findChild<QDockWidget *>(QStringLiteral("projects panel"));
			QVERIFY(dock);
			const int dock_width = dock->width();
			editor->resizeDocks({dock}, {700}, Qt::Horizontal);
			settle();
			const int wide = dock->width();
			const QPoint place = view->viewport()->mapTo(editor, QPoint(20, 20));
			const QPointF before = seenAt(view, place);
			editor->resize(1000, 800);
			QTRY_VERIFY(dock->width() < wide - 50);
			settle();
			const QPointF after = seenAt(view, place);
			editor->resize(1600, 1000);
			settle();
			editor->resizeDocks({dock}, {dock_width}, Qt::Horizontal);
			settle();
			QVERIFY2(QLineF(after, before).length() < 1,
					 qPrintable(text(before) + " became " + text(after)));
		}

			//A dock widened while another folio is shown, narrowed after
		void aFolioShownAgain()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			DiagramView *view = m_view;
			QTabWidget *tabs = nullptr;
			for (QWidget *w = view; w && !tabs; w = w->parentWidget()) {
				tabs = qobject_cast<QTabWidget *>(w);
			}
			auto *dock = editor->findChild<QDockWidget *>(QStringLiteral("projects panel"));
			QVERIFY(tabs && dock);
			const int dock_width = dock->width();

			view->diagram()->project()->addNewDiagram();
			QTRY_VERIFY(!view->isVisible());
			editor->resizeDocks({dock}, {dock_width + 150}, Qt::Horizontal);
			settle();
			tabs->setCurrentWidget(view);
			QTRY_VERIFY(view->isVisible());
			settle();
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			const int width = view->width();

			editor->resizeDocks({dock}, {dock_width}, Qt::Horizontal);
			QTRY_COMPARE(view->width(), width + 150);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));
		}

			//The docks folded and unfolded while another folio is shown: the
			//folio comes back at the same size, without a resize
		void aFolioShownAgainAtTheSameSize()
		{
			DiagramView *view = m_view;
			QAction *fold = QetAppTest::action(QStringLiteral("fold_left_docks"));
			QTabWidget *tabs = nullptr;
			for (QWidget *w = view; w && !tabs; w = w->parentWidget()) {
				tabs = qobject_cast<QTabWidget *>(w);
			}
			QVERIFY(fold && tabs);
			const int width = view->width();
			view->diagram()->project()->addNewDiagram();
			QTRY_VERIFY(!view->isVisible());
			fold->trigger();
			settle();
			fold->trigger();
			settle();
			tabs->setCurrentWidget(view);
			QTRY_VERIFY(view->isVisible());
			settle();
			QCOMPARE(view->width(), width);
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);

			fold->trigger();
			QTRY_VERIFY(view->width() > width + 100);
			settle();
			const QPointF after = seenAt(view, place);
			fold->trigger();
			QTRY_COMPARE(view->width(), width);
			QVERIFY2(QLineF(after, before).length() < 1,
					 qPrintable(text(before) + " became " + text(after)));
		}

			//The docks folded on this folio, unfolded while another one is
			//shown: this one comes back as it was before the fold
		void unfoldedWhileAnotherFolioIsShown()
		{
			DiagramView *view = m_view;
			QAction *fold = QetAppTest::action(QStringLiteral("fold_left_docks"));
			QTabWidget *tabs = nullptr;
			for (QWidget *w = view; w && !tabs; w = w->parentWidget()) {
				tabs = qobject_cast<QTabWidget *>(w);
			}
			QVERIFY(fold && tabs);
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			const int width = view->width();

			fold->trigger();
			QTRY_VERIFY(view->width() > width + 100);
			settle();
			view->diagram()->project()->addNewDiagram();
			QTRY_VERIFY(!view->isVisible());
			fold->trigger();
			settle();
			tabs->setCurrentWidget(view);
			QTRY_COMPARE(view->width(), width);
			settle();
			QVERIFY2(QLineF(seenAt(view, place), before).length() < 1,
					 qPrintable(text(before) + " became " + text(seenAt(view, place))));
		}

			//A row of tools taken from the top to the bottom while another folio
			//is shown: this one comes back at the same size, higher in the window
		void aToolBarMovedWhileAnotherFolioIsShown()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			DiagramView *view = m_view;
			QTabWidget *tabs = nullptr;
			for (QWidget *w = view; w && !tabs; w = w->parentWidget()) {
				tabs = qobject_cast<QTabWidget *>(w);
			}
			QVERIFY(tabs);
			QToolBar bar;
			bar.setObjectName(QStringLiteral("test_bar"));
			bar.addAction(QStringLiteral("Test"));
			editor->addToolBarBreak(Qt::TopToolBarArea);
			editor->addToolBar(Qt::TopToolBarArea, &bar);
			bar.show();
			settle();
			const QPoint place = middle(view);
			const QPointF before = seenAt(view, place);
			const int top = view->mapTo(editor, QPoint(0, 0)).y();

			view->diagram()->project()->addNewDiagram();
			QTRY_VERIFY(!view->isVisible());
			editor->addToolBar(Qt::BottomToolBarArea, &bar);
			settle();
			tabs->setCurrentWidget(view);
			QTRY_VERIFY(view->isVisible());
			settle();
			const QPointF after = seenAt(view, place);
			const int moved = top - view->mapTo(editor, QPoint(0, 0)).y();
			editor->removeToolBar(&bar);
			settle();
			QVERIFY(moved > 10);
			QVERIFY2(QLineF(after, before).length() < 1,
					 qPrintable(text(before) + " became " + text(after)));
		}

			//The rulers shown, then hidden, while another folio is shown
		void rulersToggledWhileAnotherFolioIsShown_data()
		{
			QTest::addColumn<bool>("window_before");
			QTest::addColumn<bool>("window_after");
			QTest::addColumn<bool>("at_the_end");
			QTest::newRow("in a tab") << false << false << false;
			QTest::newRow("in a tab, at the end") << false << false << true;
			QTest::newRow("in a sub-window") << true << true << false;
			QTest::newRow("from a tab to a sub-window") << false << true << false;
		}

		void rulersToggledWhileAnotherFolioIsShown()
		{
			QFETCH(bool, window_before);
			QFETCH(bool, window_after);
			QFETCH(bool, at_the_end);
			DiagramView *view = m_view;
			QTabWidget *tabs = nullptr;
			for (QWidget *w = view; w && !tabs; w = w->parentWidget()) {
				tabs = qobject_cast<QTabWidget *>(w);
			}
			QVERIFY(tabs);
			auto toSubWindow = [] {
				auto *area = QetAppTest::editor()->findChild<QMdiArea *>();
				area->setViewMode(QMdiArea::SubWindowView);
				QMdiSubWindow *sub = area->subWindowList().value(0);
				sub->showNormal();
				sub->setGeometry(10, 10, 600, 500);
				settle();
			};
			QScrollBar *across = view->horizontalScrollBar();
			QScrollBar *down = view->verticalScrollBar();
			if (window_before) {
				toSubWindow();
				across->setValue(200);
				down->setValue(200);
			} else if (at_the_end) {
				across->setValue(across->maximum());
				down->setValue(down->maximum());
			}
			settle();
				//In the view, not in the window: a sub-window has another place
			auto seen = [view] {
				return view->mapToScene(view->viewport()->mapFrom(view, QPoint(100, 100)));
			};
			const QPointF before = seen();
			for (const bool shown : {true, false}) {
				view->diagram()->project()->addNewDiagram();
				QTRY_VERIFY(!view->isVisible());
				if (shown && window_after && !window_before) {
					toSubWindow();
				}
				view->setCellRulersShown(shown);
				settle();
				tabs->setCurrentWidget(view);
				QTRY_VERIFY(view->isVisible());
				settle();
				QVERIFY2(QLineF(seen(), before).length() < 1,
						 qPrintable(text(before) + " became " + text(seen())));
			}
		}

			//A folio in a sub-window, pulled by its top left corner
		void aSubWindow()
		{
			auto *area = QetAppTest::editor()->findChild<QMdiArea *>();
			DiagramView *view = m_view;
			area->setViewMode(QMdiArea::SubWindowView);
			QMdiSubWindow *sub = area->subWindowList().value(0);
			QVERIFY(sub);
			sub->showNormal();
			sub->setGeometry(10, 10, 600, 500);
			settle();
			view->horizontalScrollBar()->setValue(200);
			settle();
			const QPointF before = view->mapToScene(0, 0);
			sub->setGeometry(90, 60, 520, 450);
			settle();
			QVERIFY2(QLineF(view->mapToScene(0, 0), before).length() < 1,
					 qPrintable(text(before) + " became " + text(view->mapToScene(0, 0))));
		}
};

QET_APP_TEST_MAIN(tst_diagramviewresize)
#include "tst_diagramviewresize.moc"
