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
#include "dataBase/projectdatabase.h"
#include "projectorigin.h"
#include "qetapptest.h"
#include "qetproject.h"

#include <QSqlQuery>
#include <QtTest>

/**
	QETProject::setOrigin(): the cells in the project database are counted
	from the new corner, on every folio. A project opens without building
	its folios (lazy folios), and the rows of a folio not built used to
	keep the cells counted from the old corner until it was opened.
*/
class tst_projectorigincells : public QObject
{
	Q_OBJECT

	static QStringList cells(QETProject &project)
	{
		QStringList found;
		QSqlQuery query = project.dataBase()->newQuery(
				QStringLiteral("SELECT pos FROM element ORDER BY uuid"));
		if (query.exec())
			while (query.next())
				found << query.value(0).toString();
		return found;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void cellsOfFoliosNotBuilt()
	{
		const QString path = QStringLiteral(QET_EXAMPLES_DIR "/tremie_vibrante.qet");

			// the reference: every folio built before the origin moves
		QETProject built(path);
		QVERIFY(built.state() == QETProject::Ok);
		built.diagrams();
		QCOMPARE(built.unloadedFolioCount(), 0);
		built.setOrigin(ProjectOrigin::Mode::BottomLeft);
		const QStringList expected = cells(built);

		QETProject project(path);
		QVERIFY(project.state() == QETProject::Ok);
		QVERIFY(project.unloadedFolioCount() > 0);
		const QStringList before = cells(project);
		QVERIFY(!before.isEmpty());
		QVERIFY(expected != before);

		project.setOrigin(ProjectOrigin::Mode::BottomLeft);
		QCOMPARE(cells(project), expected);

		project.setOrigin(ProjectOrigin::Mode::TopLeft);
		QCOMPARE(cells(project), before);
	}
};

QET_APP_TEST_MAIN(tst_projectorigincells)
#include "tst_projectorigincells.moc"
