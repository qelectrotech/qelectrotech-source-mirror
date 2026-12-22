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
#include "mainwindowstate.h"

#include <QDockWidget>
#include <QEvent>
#include <QMainWindow>
#include <QTimer>
#include <QToolBar>

namespace {

	/**
		Watches the window, maximized when its state was restored, while it
		may still grow to its maximized size, and applies the saved state
		again after each growth. The docks and toolbars shown or hidden
		since the window opened stay so. Goes away once the window has kept
		its size for a few seconds, or once the user switches to full
		screen: the layout then belongs to the user.
	*/
class StartupStateKeeper : public QObject
{
	public:
		StartupStateKeeper(QMainWindow *window, const QByteArray &state) :
			QObject(window),
			m_window(window),
			m_state(state),
			m_size(window->size()),
			m_full_screen(window->isFullScreen())
		{
			m_quiet.setSingleShot(true);
			m_quiet.setInterval(5000);
			connect(&m_quiet, &QTimer::timeout, this, &QObject::deleteLater);
				//From the first time events are handled: parsing a large
				//project given on the command line blocks before that
			QTimer::singleShot(0, &m_quiet, qOverload<>(&QTimer::start));
			window->installEventFilter(this);
		}

		bool eventFilter(QObject *watched, QEvent *event) override
		{
			if (watched != m_window)
				return false;
			if (event->type() == QEvent::WindowStateChange
			    && m_window->isFullScreen() && !m_full_screen) {
				m_window->removeEventFilter(this);
					//A growth just seen may still be waiting for its turn
				m_over = true;
				deleteLater();
			}
			if (event->type() != QEvent::Resize)
				return false;
			m_quiet.start();
			const QSize now = m_window->size();
			if (now.width() > m_size.width() || now.height() > m_size.height()) {
				m_size = now;
					// After the event, once the layout has the new size
				QTimer::singleShot(0, this, &StartupStateKeeper::applyAgain);
			}
			return false;
		}

	private:
		void applyAgain()
		{
			if (m_over)
				return;
			QList<QWidget *> parts;
			const auto docks = m_window->findChildren<QDockWidget *>(
				QString(), Qt::FindDirectChildrenOnly);
			const auto toolbars = m_window->findChildren<QToolBar *>(
				QString(), Qt::FindDirectChildrenOnly);
			for (QDockWidget *dock : docks)
				parts << dock;
			for (QToolBar *toolbar : toolbars)
				parts << toolbar;
			QList<bool> hidden;
			for (const QWidget *part : std::as_const(parts))
				hidden << part->isHidden();

			m_window->restoreState(m_state);

			for (int i = 0; i < parts.size(); ++i)
				if (parts.at(i)->isHidden() != hidden.at(i))
					parts.at(i)->setHidden(hidden.at(i));
		}

		QMainWindow *m_window;
		QByteArray m_state;
		QSize m_size;
		const bool m_full_screen;
		bool m_over = false;
		QTimer m_quiet;
};

}

/**
	@brief MainWindowState::restore
	Restore the state of the docks and toolbars of window, which must be shown.
	@param window
	@param state : as given by QMainWindow::saveState()
	@return false if the state could not be restored
*/
bool MainWindowState::restore(QMainWindow *window, const QByteArray &state)
{
	if (!window->restoreState(state))
		return false;
	if (window->isMaximized() || window->isFullScreen())
		new StartupStateKeeper(window, state);
	return true;
}
