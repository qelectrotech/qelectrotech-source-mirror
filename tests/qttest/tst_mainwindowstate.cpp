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
#include "utils/mainwindowstate.h"

#include <QDockWidget>
#include <QMainWindow>
#include <QResizeEvent>
#include <QTest>
#include <QToolBar>
#include <QWindow>

/**
	A main window may be made small for a moment as it opens, maximized or
	not. Its docks, restored into the small window, must get back their
	saved width once the window has grown.
*/
class tst_mainwindowstate : public QObject
{
	Q_OBJECT

		//A main window with a central widget at least 500 wide, a left dock,
		//a bottom dock and a toolbar
	static QMainWindow *newWindow()
	{
		auto window = new QMainWindow;
		auto central = new QWidget;
		central->setMinimumWidth(500);
		window->setCentralWidget(central);
		auto dock = new QDockWidget(QStringLiteral("Projects"));
		dock->setObjectName(QStringLiteral("projects"));
		dock->setWidget(new QWidget);
		window->addDockWidget(Qt::LeftDockWidgetArea, dock);
		auto bottom = new QDockWidget(QStringLiteral("Checks"));
		bottom->setObjectName(QStringLiteral("checks"));
		bottom->setWidget(new QWidget);
		window->addDockWidget(Qt::BottomDockWidgetArea, bottom);
		auto toolbar = window->addToolBar(QStringLiteral("Scripts"));
		toolbar->setObjectName(QStringLiteral("scripts"));
		return window;
	}

	static QDockWidget *dockOf(QMainWindow *window)
	{
		return window->findChild<QDockWidget *>(QStringLiteral("projects"));
	}

		//The state of a large window whose left dock is 400 wide
	static QByteArray savedState(bool bottom_shown = true)
	{
		QScopedPointer<QMainWindow> window(newWindow());
		window->resize(1600, 1000);
		window->show();
		if (!QTest::qWaitForWindowExposed(window.data()))
			return {};
		window->findChild<QDockWidget *>(QStringLiteral("checks"))->setVisible(bottom_shown);
		window->resizeDocks({dockOf(window.data())}, {400}, Qt::Horizontal);
		QCoreApplication::processEvents();
		return window->saveState();
	}

		//A shown small window, flagged maximized as the window system
		//does before growing it
	static QMainWindow *smallMaximizedWindow(Qt::WindowState state = Qt::WindowMaximized)
	{
		QMainWindow *window = newWindow();
		window->resize(746, 480);
		window->show();
		if (!QTest::qWaitForWindowExposed(window))
			return window;
		window->overrideWindowState(state);
		return window;
	}

	private slots:
		void theDockGetsItsWidthBackWhenTheWindowGrows()
		{
			const QByteArray state = savedState();
			QVERIFY(!state.isEmpty());

			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(window->isMaximized());
			QVERIFY(MainWindowState::restore(window.data(), state));
			QVERIFY(dockOf(window.data())->width() < 400);

				//In two steps, as seen under Wayland
			window->resize(800, 600);
			QTest::qWait(50);
			QVERIFY(dockOf(window.data())->width() < 400);
			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
		}

		void aFullScreenWindowToo()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow(Qt::WindowFullScreen));
			QVERIFY(MainWindowState::restore(window.data(), state));
				//The window system says so again: not a switch by the user
			window->overrideWindowState(Qt::WindowFullScreen);
			QResizeEvent same(window->size(), window->size());
			QCoreApplication::sendEvent(window.data(), &same);
			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
		}

			//The user switches to full screen in the first seconds: the
			//window grows, but the layout is already theirs
		void switchingToFullScreenLeavesTheLayoutAlone()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			window->resize(1500, 900);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
			window->resizeDocks({dockOf(window.data())}, {250}, Qt::Horizontal);
			window->overrideWindowState(Qt::WindowFullScreen);
			window->resize(1600, 1000);
			QTest::qWait(50);
			QCOMPARE(dockOf(window.data())->width(), 250);
		}

			//The same, right after a growth whose turn has not come yet
		void switchingToFullScreenDropsTheGrowthJustSeen()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			window->resize(1500, 900);
			window->resizeDocks({dockOf(window.data())}, {250}, Qt::Horizontal);
			window->overrideWindowState(Qt::WindowFullScreen);
			QTest::qWait(50);
			QCOMPARE(dockOf(window.data())->width(), 250);
		}

			//Parsing a large project given on the command line blocks before
			//any event is handled: that time does not count
		void aLongStartupDoesNotCount()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			QTest::qSleep(5500);
			QTest::qWait(50);
			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
		}

			//The editor hides its scripts toolbar as it opens when there are
			//no scripts, and the user may fold a dock away: neither comes back
			//with the widths
		void whatWasHiddenSinceStaysHidden()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			auto toolbar = window->findChild<QToolBar *>(QStringLiteral("scripts"));
			auto bottom = window->findChild<QDockWidget *>(QStringLiteral("checks"));
			QVERIFY(!toolbar->isHidden());
			QVERIFY(!bottom->isHidden());
			toolbar->hide();
			bottom->hide();

			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
			QVERIFY(toolbar->isHidden());
			QVERIFY(bottom->isHidden());
		}

		void whatWasShownSinceStaysShown()
		{
			const QByteArray state = savedState(false);
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			auto bottom = window->findChild<QDockWidget *>(QStringLiteral("checks"));
			QVERIFY(bottom->isHidden());
			bottom->show();

			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
			QVERIFY(!bottom->isHidden());
		}

			//Once the window has kept its size for 5 s, the layout belongs to
			//the user
		void aLateGrowthIsLeftAlone()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			const int squeezed = dockOf(window.data())->width();
			QTest::qWait(6000);
			window->resize(1600, 1000);
			QTest::qWait(50);
			QCOMPARE(dockOf(window.data())->width(), squeezed);
		}

			//Under Wayland a window may be made small, then get its size back,
			//all before it is exposed
		void aWindowMadeSmallBeforeItIsExposed()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(newWindow());
			window->resize(1600, 1000);
			window->show();
			QVERIFY(!window->windowHandle()->isExposed());
			QVERIFY(MainWindowState::restore(window.data(), state));

			window->resize(750, 548);
			QCoreApplication::sendPostedEvents(window.data(), QEvent::LayoutRequest);
			QVERIFY(dockOf(window.data())->width() < 400);
			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
		}

			//The user un-maximizes the window in the first seconds, then
			//maximizes it again: the layout is already theirs
		void aWindowMadeSmallerByTheUserIsLeftAlone()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
			window->resizeDocks({dockOf(window.data())}, {250}, Qt::Horizontal);
			window->resize(1200, 800);
			window->resize(1600, 1000);
			QTest::qWait(50);
			QCOMPARE(dockOf(window.data())->width(), 250);
		}

			//Hidden to the system tray in the first seconds: the tray keeps
			//the layout and restores it itself
		void aWindowHiddenSinceIsLeftAlone()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(MainWindowState::restore(window.data(), state));
			window->resize(1500, 900);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
			window->resizeDocks({dockOf(window.data())}, {250}, Qt::Horizontal);
			window->hide();
			window->show();
			window->resize(1600, 1000);
			QTest::qWait(50);
			QCOMPARE(dockOf(window.data())->width(), 250);
		}

			//The window may already be small when its state is restored, and
			//get its size before it is exposed
		void aWindowSmallBeforeItIsExposed()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(newWindow());
			window->resize(750, 548);
			window->show();
			QVERIFY(!window->windowHandle()->isExposed());
			QVERIFY(MainWindowState::restore(window.data(), state));

			window->resize(1600, 1000);
			QTRY_COMPARE(dockOf(window.data())->width(), 400);
		}

			//A window that is not maximized, resized by the user: the dock
			//the user resized too stays as the user leaves it
		void aWindowNotMaximizedIsLeftAlone()
		{
			const QByteArray state = savedState();
			QScopedPointer<QMainWindow> window(newWindow());
			window->resize(1200, 800);
			window->show();
			QVERIFY(QTest::qWaitForWindowExposed(window.data()));
			QVERIFY(MainWindowState::restore(window.data(), state));
			QCOMPARE(dockOf(window.data())->width(), 400);

			window->resizeDocks({dockOf(window.data())}, {250}, Qt::Horizontal);
			window->resize(1600, 1000);
			QTest::qWait(50);
			QCOMPARE(dockOf(window.data())->width(), 250);
		}

		void aStateThatCannotBeReadIsRefused()
		{
			QScopedPointer<QMainWindow> window(smallMaximizedWindow());
			QVERIFY(!MainWindowState::restore(window.data(), QByteArray("not a state")));
		}
};

QTEST_MAIN(tst_mainwindowstate)
#include "tst_mainwindowstate.moc"
