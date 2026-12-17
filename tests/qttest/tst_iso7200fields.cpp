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
#include "ui/diagramcontextwidget.h"
#include "qetapptest.h"
#include "qetproject.h"
#include "ui/configpage/projectconfigpages.h"

#include <QLineEdit>
#include <QtTest>

/**
	ISO 7200 document fields (IEC 61082-1 gaps plan, G1): legal owner,
	document number, document type, document status and approved by have
	their own boxes in Project properties. They stay the project variables
	the shipped ISO 7200 title blocks read (%{owner}, %{code}, %{type},
	%{status}, %{approval}), so nothing in the file changes.
*/
class tst_iso7200fields : public QObject
{
	Q_OBJECT

	static QLineEdit *box(ProjectMainConfigPage &page, const QString &key)
	{
		return page.findChild<QLineEdit *>(QStringLiteral("document_") + key);
	}

	static QString value(QETProject &project, const QString &key)
	{
		return project.projectProperties().value(key).toString();
	}

private slots:
	void keysAreTheTemplateNames()
	{
		QCOMPARE(QETProject::documentFieldKeys(),
				 QStringList({"owner", "code", "type", "status", "approval"}));
	}

		//A project that already had them as variables (typed in the
		//table, or by an older QElectroTech) shows them in the boxes, and
		//the table no longer lists them
	void existingVariablesFillTheBoxes()
	{
		QETProject project;
		project.addNewDiagram();
		DiagramContext properties = project.projectProperties();
		properties.addValue(QStringLiteral("owner"), QStringLiteral("ACME Ltd"));
		properties.addValue(QStringLiteral("approval"), QStringLiteral("J. Smith"));
		properties.addValue(QStringLiteral("customer"), QStringLiteral("Plant 4"));
		project.setProjectProperties(properties);

		ProjectMainConfigPage page(&project);
		for (const QString &key : QETProject::documentFieldKeys())
			QVERIFY2(box(page, key), qPrintable(key));
		QCOMPARE(box(page, "owner")->text(), QStringLiteral("ACME Ltd"));
		QCOMPARE(box(page, "approval")->text(), QStringLiteral("J. Smith"));
		QVERIFY(box(page, "code")->text().isEmpty());

		auto *variables = page.findChild<DiagramContextWidget *>();
		QVERIFY(variables);
		for (const QString &key : QETProject::documentFieldKeys())
			QVERIFY2(!variables->context().contains(key), qPrintable(key));
		QVERIFY(variables->context().contains(QStringLiteral("customer")));

			//Applied unchanged: the project is as it was
		const DiagramContext before = project.projectProperties();
		page.applyProjectConf();
		QVERIFY(project.projectProperties() == before);
	}

		//Typed in the boxes: stored as typed; a box emptied keeps its
		//property, empty, so the title blocks show nothing there rather
		//than the placeholder (#973); the other variables are kept
	void boxesWriteTheVariables()
	{
		QETProject project;
		project.addNewDiagram();
		DiagramContext properties = project.projectProperties();
		properties.addValue(QStringLiteral("owner"), QStringLiteral("Old owner"));
		properties.addValue(QStringLiteral("customer"), QStringLiteral("Plant 4"));
		project.setProjectProperties(properties);

		ProjectMainConfigPage page(&project);
		box(page, "owner")->clear();
		box(page, "code")->setText(QStringLiteral("DOC-0042"));
		box(page, "type")->setText(QStringLiteral("Circuit diagram"));
		box(page, "status")->setText(QStringLiteral("Released"));
		box(page, "approval")->setText(QStringLiteral("J. Smith"));
		page.applyProjectConf();

		QVERIFY(project.projectProperties().contains(QStringLiteral("owner")));
		QVERIFY(value(project, "owner").isEmpty());
		QCOMPARE(value(project, "code"), QStringLiteral("DOC-0042"));
		QCOMPARE(value(project, "type"), QStringLiteral("Circuit diagram"));
		QCOMPARE(value(project, "status"), QStringLiteral("Released"));
		QCOMPARE(value(project, "approval"), QStringLiteral("J. Smith"));
		QCOMPARE(value(project, "customer"), QStringLiteral("Plant 4"));

			//Cleared again: every property kept, empty
		for (const QString &key : QETProject::documentFieldKeys())
			box(page, key)->clear();
		page.applyProjectConf();
		for (const QString &key : QETProject::documentFieldKeys()) {
			QVERIFY2(project.projectProperties().contains(key), qPrintable(key));
			QVERIFY2(value(project, key).isEmpty(), qPrintable(key));
		}
		QCOMPARE(value(project, "customer"), QStringLiteral("Plant 4"));
	}

		//A project without them: OK adds none; spaces around a value
		//are kept as they were, so OK alone changes nothing
	void unchangedStaysUnchanged()
	{
		QETProject project;
		project.addNewDiagram();
		{
			ProjectMainConfigPage page(&project);
			page.applyProjectConf();
			for (const QString &key : QETProject::documentFieldKeys())
				QVERIFY2(!project.projectProperties().contains(key), qPrintable(key));
		}
		DiagramContext properties = project.projectProperties();
		properties.addValue(QStringLiteral("code"), QStringLiteral(" DOC-1 "));
		project.setProjectProperties(properties);
		const DiagramContext before = project.projectProperties();
		ProjectMainConfigPage page(&project);
		page.applyProjectConf();
		QVERIFY(project.projectProperties() == before);
		QCOMPARE(value(project, "code"), QStringLiteral(" DOC-1 "));
	}

		//A row of the same name added in the variables table, as before
		//this page had boxes, is kept when its box is empty
	void tableRowStillCounts()
	{
		QETProject project;
		project.addNewDiagram();
		ProjectMainConfigPage page(&project);
		auto *variables = page.findChild<DiagramContextWidget *>();
		QVERIFY(variables);
		DiagramContext table = variables->context();
		table.addValue(QStringLiteral("approval"), QStringLiteral("J. Smith"));
		variables->setContext(table);
		page.applyProjectConf();
		QCOMPARE(value(project, "approval"), QStringLiteral("J. Smith"));
	}

		//A read-only project: the boxes cannot be edited
	void readOnlyProject()
	{
		QETProject project;
		project.addNewDiagram();
		project.setReadOnly(true);
		ProjectMainConfigPage page(&project);
		for (const QString &key : QETProject::documentFieldKeys())
			QVERIFY2(box(page, key)->isReadOnly(), qPrintable(key));
	}
};

QET_APP_TEST_MAIN(tst_iso7200fields)
#include "tst_iso7200fields.moc"
