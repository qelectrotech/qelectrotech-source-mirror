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
// SPDX-License-Identifier: GPL-2.0-or-later
/*
	The Align toolbar: hidden until switched on, and then a button with an
	icon for every command of Edit > Align, in the order of that menu.
*/
#include "qetapptest.h"
#include "diagramtoolbarsettings.h"
#include "qetmessagebox.h"

#include <QToolBar>
#include <QToolButton>

class TstAlignToolbar : public QObject
{
	Q_OBJECT

	private slots:
		void initTestCase()
		{
			QET::QetMessageBox::setNonInteractive(true);
			QVERIFY(QetAppTest::view());
			QApplication::processEvents();
		}

		void hasEveryCommand()
		{
			const QString name = QStringLiteral("align");
			auto *toolbar = QetAppTest::editor()->findChild<QToolBar *>(name);
			QVERIFY(toolbar);
			QVERIFY2(toolbar->isHidden(), "hidden until switched on");
			int commands = 0;
			for (const QString &id : DiagramToolbarSettings::defaultIds(name)) {
				if (id == DiagramToolbarSettings::separatorId())
					continue;
				++commands;
				QAction *action = QetAppTest::action(id.section('.', 1));
				QVERIFY2(action, qPrintable(id));
				QVERIFY2(!action->icon().isNull(), qPrintable(id));
				QVERIFY2(toolbar->actions().contains(action), qPrintable(id));
			}
			QCOMPARE(commands, 9);
		}
};

QET_APP_TEST_MAIN(TstAlignToolbar)

#include "tst_aligntoolbar.moc"
