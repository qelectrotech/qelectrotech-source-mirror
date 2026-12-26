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
#include "cutpaste.h"
#include "diagram.h"
#include "diagramview.h"
#include "projectview.h"
#include "qetapptest.h"
#include "qetgraphicsitem/element.h"
#include "qetinformation.h"
#include "qetproject.h"

#include <QTemporaryDir>
#include <QTest>
#include <QUndoStack>

/**
	A coil is cut and pasted in the editor, on a project opened with lazy
	folios, in each file format. A paste still on the mouse goes on to the
	folio shown, no folio is built for it, and dropping it stays there even
	if a contact of the coil is on another folio (after #2260).
*/
class tst_pastetabchange : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	static QString information(Element *e, const QString &key)
	{ return e->elementInformations().value(key).toString(); }

		/// The coil of the first folio having one with a label and a contact
		/// on another folio. Shows the folios up to that one.
	static Element *coil(ProjectView *project_view)
	{
		for (DiagramView *view : project_view->diagram_views()) {
			project_view->showDiagram(view);
			for (Element *e : view->diagram()->elements()) {
				if (e->linkType() != Element::Master
					|| information(e, QETInformation::ELMT_LABEL).isEmpty())
					continue;
				for (Element *contact : e->linkedElements())
					if (contact->diagram() != e->diagram()) return e;
			}
		}
		return nullptr;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QVERIFY(m_dir.isValid());
			//Every folio built, to be written in the other formats
		qputenv("QET_EAGER_FOLIOS", "1");
		QETProject project(QStringLiteral(QET_EXAMPLES_DIR "/affuteuse_250h.qet"));
		for (const char *format : {"qet", "qetz", "qetdb"}) {
			project.setFilePath(m_dir.filePath(QStringLiteral("project.") + format));
			const QETResult result = project.write();
			QVERIFY2(result.isOk(), qPrintable(result.errorMessage()));
		}
		qunsetenv("QET_EAGER_FOLIOS");
	}

	void cleanup()
	{
		QSettings().remove(QStringLiteral("diagramcommands/cut-paste-keeps-links"));
	}

	void aPasteGoesOnToTheFolioShown_data()
	{
		QTest::addColumn<QString>("format");
		QTest::addColumn<bool>("keeps_links");
		QTest::addColumn<bool>("changes_folio");
		QTest::addColumn<int>("pastes");
		for (const char *format : {"qet", "qetz", "qetdb"}) {
			QTest::addRow("%s, a copy", format) << format << false << true << 1;
			QTest::addRow("%s, a move", format) << format << true << true << 1;
			QTest::addRow("%s, a move on its folio", format) << format << true << false << 1;
		}
		QTest::addRow("Ctrl+V twice") << "qet" << true << true << 2;
	}

	void aPasteGoesOnToTheFolioShown()
	{
		QFETCH(QString, format);
		QFETCH(bool, keeps_links);
		QFETCH(bool, changes_folio);
		QFETCH(int, pastes);
		CutPaste::setKeepsLinks(keeps_links);

			//A file of its own: one open already is not opened again
		const QString path = m_dir.filePath(QStringLiteral("row%1%2%3%4.%5")
				.arg(format).arg(keeps_links).arg(changes_folio).arg(pastes).arg(format));
		QVERIFY(QFile::copy(m_dir.filePath("project." + format), path));
		QETDiagramEditor *editor = QetAppTest::editor();
		QVERIFY(editor->openAndAddProject(path, false));
		editor->show();
		ProjectView *project_view = editor->currentProjectView();
		QVERIFY(project_view);
		QETProject *project = project_view->project();
		QCOMPARE(project->filePath(), path);

		Element *cut = coil(project_view);
		QVERIFY(cut);
		DiagramView *from = project_view->currentDiagram();
		const QList<Element *> contacts = cut->linkedElements();
		const QString formula = information(cut, QETInformation::ELMT_FORMULA);
		const QString label = information(cut, QETInformation::ELMT_LABEL);
		DiagramView *to = from;
		if (changes_folio)
			for (DiagramView *view : project_view->diagram_views())
				if (!view->diagram()->isLoaded()) to = view;
		QCOMPARE(to != from, changes_folio);

		const int unbuilt = project->unloadedFolioCount();
		QVERIFY(unbuilt > 0);
		from->diagram()->clearSelection();
		cut->setSelected(true);
		from->cut();
		QCoreApplication::processEvents();
		QAction *paste = nullptr;
		for (QAction *action : editor->findChildren<QAction *>())
			if (action->shortcut() == QKeySequence(QKeySequence::Paste)) paste = action;
		QVERIFY(paste);
		const QList<Element *> stayed = from->diagram()->elements();
		for (int i = 0 ; i < pastes ; ++i) paste->trigger();
		QVERIFY(from->diagram()->eventInterfaceIsRunning());
		QCOMPARE(project->unloadedFolioCount(), unbuilt);

		project_view->showDiagram(to);
		QCoreApplication::processEvents();
		QVERIFY(to->diagram()->eventInterfaceIsRunning());
		if (changes_folio) {
			QVERIFY(!from->diagram()->eventInterfaceIsRunning());
			QCOMPARE(from->diagram()->elements().size(), stayed.size());
		}

		const int step = project->undoStack()->index();
		const QPoint centre = to->viewport()->rect().center();
		QTest::mouseMove(to->viewport(), centre);
		QTest::mouseClick(to->viewport(), Qt::LeftButton, {}, centre);
		QCoreApplication::processEvents();
		QCOMPARE(project->undoStack()->index(), step + 1);
		QVERIFY(!to->diagram()->eventInterfaceIsRunning());
		QCOMPARE(project_view->currentDiagram(), to);

		Element *pasted = nullptr;
		for (Element *e : to->diagram()->elements())
			if (e->linkType() == Element::Master && !stayed.contains(e)
				&& e->location() == cut->location()
				&& e->linkedElements().size() == (keeps_links ? contacts.size() : 0)
				&& information(e, QETInformation::ELMT_FORMULA) == (keeps_links ? formula : QString()))
				pasted = e;
		QVERIFY(pasted);
		if (keeps_links) {
			for (Element *contact : contacts)
				QVERIFY(pasted->linkedElements().contains(contact));
			if (formula.isEmpty())
				QCOMPARE(information(pasted, QETInformation::ELMT_LABEL), label);
		}

		const int count = to->diagram()->elements().size();
		project->undoStack()->undo();
		QCOMPARE(project_view->currentDiagram(), to);
		QCOMPARE(to->diagram()->elements().size(), count - 1);
		project->undoStack()->redo();
		QCOMPARE(project_view->currentDiagram(), to);
		QCOMPARE(pasted->linkedElements().size(), keeps_links ? contacts.size() : 0);
		project->undoStack()->undo();
		project->undoStack()->undo();
		QCOMPARE(cut->linkedElements().size(), contacts.size());
		QCOMPARE(information(cut, QETInformation::ELMT_LABEL), label);

		project->setModified(false);
		editor->closeProject(project);
	}
};

QET_APP_TEST_MAIN(tst_pastetabchange)
#include "tst_pastetabchange.moc"
