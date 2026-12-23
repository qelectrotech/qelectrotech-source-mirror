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
#include <QtTest>

#include <QFile>
#include <QTemporaryDir>

#include "qetapptest.h"
#include "qetproject.h"
#include "qetresult.h"

/**
	What a project remembers of the .qet it has just saved
	(QETProject::rememberDiskState()): the hash is made of the text written,
	not of the file read back, and has to be the one of the file.
*/
class tst_savedfilehash : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

		// Gives the file another time, an hour back, and nothing else
	static bool makeOlder(const QString &path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadWrite)
			&& file.setFileTime(QDateTime::currentDateTime().addSecs(-3600),
								QFileDevice::FileModificationTime);
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QETProject::setBackupEnabled(false);
	}

		// Text beyond ASCII too: the file is UTF-8
	void aSavedFileOnlyTouchedIsNoChange()
	{
		const QString path = m_dir.filePath(QStringLiteral("touched.qet"));
		QETProject project;
		project.addNewDiagram();
		project.setTitle(QStringLiteral("Größe 1,5 mm² – Ω 电"));
		project.setFilePath(path);
		QVERIFY(project.write().isOk());
		QVERIFY(!project.changedOnDisk());

		QVERIFY(makeOlder(path));
		QVERIFY(!project.changedOnDisk());
		QVERIFY(project.write().isOk());
	}

		// Another content of the same size is found, and not written over
	void aSavedFileChangedByAnotherIsFound()
	{
		const QString path = m_dir.filePath(QStringLiteral("changed.qet"));
		QETProject project;
		project.addNewDiagram();
		project.setTitle(QStringLiteral("before"));
		project.setFilePath(path);
		QVERIFY(project.write().isOk());

		QFile file(path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QByteArray content = file.readAll();
		file.close();
		QVERIFY(content.contains("before"));
		content.replace("before", "behind");
		QVERIFY(file.open(QIODevice::WriteOnly));
		QCOMPARE(file.write(content), qint64(content.size()));
		file.close();
		QVERIFY(makeOlder(path));

		QVERIFY(project.changedOnDisk());
		QVERIFY(!project.write().isOk());
	}
};

QET_APP_TEST_MAIN(tst_savedfilehash)
#include "tst_savedfilehash.moc"
