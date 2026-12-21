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
#include "foliobuildprogress.h"

#include <qetproject.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QProgressDialog>
#include <QScopeGuard>
#include <QThread>
#include <QWindow>

/**
	@brief QET::buildFoliosShowingProgress
	Build the folios of @p project not built yet (lazy folios), showing
	the progress: printing, exporting... read every folio, which can take
	a while on a big project. The message, its progress bar and the busy
	cursor say that QElectroTech is working, and the event loop runs
	between two folios, so that the window system does not say
	"not responding". Does nothing when every folio is built already.
	@param project : the project whose folios are built
	@param title : title of the message window, what is being done
	@param parent : parent widget of the message window
*/
void QET::buildFoliosShowingProgress(QETProject *project,
									 const QString &title,
									 QWidget *parent)
{
	if (!project || !project->unloadedFolioCount()) {
		return;
	}

	QProgressDialog progress(QObject::tr("Reading the folios..."), QString(),
							 0, project->unloadedFolioCount(), parent);
	progress.setWindowTitle(title);
		//Only a title : nothing to minimize, maximize or close
	progress.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
	progress.setWindowModality(Qt::ApplicationModal);
	progress.setCancelButton(nullptr);
	progress.setMinimumDuration(0);
	progress.show();
		//Paint the message before the long work starts. One pass of the
		//event loop is not enough : the window is shown by the window
		//system (Wayland compositor...) a bit later. Wait for it to be
		//exposed, a short time at most, then paint it.
	QElapsedTimer timer_;
	timer_.start();
	while (timer_.elapsed() < 500)
	{
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
		if (progress.windowHandle() && progress.windowHandle()->isExposed()) {
			break;
		}
		QThread::msleep(5);
	}
	progress.repaint();
	QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

	QApplication::setOverrideCursor(Qt::WaitCursor);
	const auto restore_ = qScopeGuard([project]() {
		project->setFolioBuildObserver({});
		QApplication::restoreOverrideCursor();
	});
	project->setFolioBuildObserver([&progress](int built, int total)
	{
		if (progress.maximum() != total) {
			progress.setMaximum(total);
		}
		progress.setLabelText(QObject::tr("Reading folio %1 of %2...")
							  .arg(built).arg(total));
		progress.setValue(built);
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	});
	project->loadFolios();
}
