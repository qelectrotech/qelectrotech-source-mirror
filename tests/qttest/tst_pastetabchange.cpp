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
	int m_opened = 0;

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

		/// A project of its own for each case: one open already is not
		/// opened again
	ProjectView *open(const QString &format)
	{
		const QString path = m_dir.filePath(
				QStringLiteral("case%1.%2").arg(++m_opened).arg(format));
		QETDiagramEditor *editor = QetAppTest::editor();
		if (!QFile::copy(m_dir.filePath("project." + format), path)
			|| !editor->openAndAddProject(path, false))
			return nullptr;
		editor->show();
		ProjectView *project_view = editor->currentProjectView();
		return project_view && project_view->project()->filePath() == path
				? project_view : nullptr;
	}

	static void close(ProjectView *project_view)
	{
		project_view->project()->undoStack()->setClean();
		project_view->project()->setModified(false);
		QetAppTest::editor()->closeProject(project_view->project());
	}

	static void cut(Element *element, DiagramView *view)
	{
		view->diagram()->clearSelection();
		element->setSelected(true);
		view->cut();
		QCoreApplication::processEvents();
	}

		/// Ctrl+V, or the editor's action of another shortcut
	static bool paste(const QKeySequence &keys = QKeySequence::Paste)
	{
		for (QAction *action : QetAppTest::editor()->findChildren<QAction *>())
			if (action->shortcut() == keys) {
				action->trigger();
				return true;
			}
		return false;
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
			QTest::addRow("%s, a copy", format)
					<< format << false << true << 1;
			QTest::addRow("%s, a move", format)
					<< format << true << true << 1;
			QTest::addRow("%s, a move on its folio", format)
					<< format << true << false << 1;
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

		ProjectView *project_view = open(format);
		QVERIFY(project_view);
		QETProject *project = project_view->project();
		Element *original = coil(project_view);
		QVERIFY(original);
		DiagramView *from = project_view->currentDiagram();
		const QList<Element *> contacts = original->linkedElements();
		const QString formula = information(original, QETInformation::ELMT_FORMULA);
		const QString label = information(original, QETInformation::ELMT_LABEL);
		DiagramView *to = from;
		if (changes_folio)
			for (DiagramView *view : project_view->diagram_views())
				if (!view->diagram()->isLoaded()) to = view;
		QCOMPARE(to != from, changes_folio);

		const int unbuilt = project->unloadedFolioCount();
		QVERIFY(unbuilt > 0);
		cut(original, from);
		const QList<Element *> stayed = from->diagram()->elements();
		for (int i = 0 ; i < pastes ; ++i) QVERIFY(paste());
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
		const QString kept_formula = keeps_links ? formula : QString();
		const int kept_links = keeps_links ? contacts.size() : 0;
		for (Element *e : to->diagram()->elements())
			if (e->linkType() == Element::Master && !stayed.contains(e)
				&& e->location() == original->location()
				&& e->linkedElements().size() == kept_links
				&& information(e, QETInformation::ELMT_FORMULA)
						== kept_formula)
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
		QCOMPARE(pasted->linkedElements().size(), kept_links);
		project->undoStack()->undo();
		project->undoStack()->undo();
		QCOMPARE(original->linkedElements().size(), contacts.size());
		QCOMPARE(information(original, QETInformation::ELMT_LABEL), label);

		close(project_view);
	}

		/// Moving the tab of the folio pasted on changes no folio: the paste
		/// stays there, and still goes on to the folio shown next
	void aPasteStaysWhenItsTabIsMoved()
	{
		CutPaste::setKeepsLinks(true);
		ProjectView *project_view = open("qet");
		QVERIFY(project_view);
		Element *original = coil(project_view);
		QVERIFY(original);
		DiagramView *from = project_view->currentDiagram();
		DiagramView *to = project_view->diagram_views().last();
		QVERIFY(from != to);
		cut(original, from);
		QVERIFY(paste());
		const int position = project_view->project()->folioIndex(from->diagram());
		project_view->setDiagramPosition(from->diagram(), position ? 0 : 1);
		QCoreApplication::processEvents();
		QCOMPARE(project_view->currentDiagram(), from);
		for (DiagramView *view : project_view->diagram_views())
			QCOMPARE(view->diagram()->eventInterfaceIsRunning(), view == from);

		project_view->showDiagram(to);
		QCoreApplication::processEvents();
		QVERIFY(!from->diagram()->eventInterfaceIsRunning());
		QVERIFY(to->diagram()->eventInterfaceIsRunning());
		close(project_view);
	}

		/// The folio pasted on is removed, then put back
	void aPasteGoesOnFromAFolioRemoved()
	{
		CutPaste::setKeepsLinks(true);
		ProjectView *project_view = open("qet");
		QVERIFY(project_view);
		Element *original = coil(project_view);
		QVERIFY(original);
		DiagramView *from = project_view->currentDiagram();
		Diagram *removed = from->diagram();
		cut(original, from);
		const int count = removed->elements().size();
		QVERIFY(paste());
		project_view->removeDiagram(from, true);
		QCoreApplication::processEvents();
		QCOMPARE(removed->elements().size(), count);
		QVERIFY(project_view->currentDiagram()->diagram()
						->eventInterfaceIsRunning());

		project_view->project()->undoStack()->undo();
		QCoreApplication::processEvents();
		int running = 0;
		for (DiagramView *view : project_view->diagram_views())
			running += view->diagram()->eventInterfaceIsRunning();
		QCOMPARE(running, 1);
		QVERIFY(project_view->currentDiagram()->diagram()
						->eventInterfaceIsRunning());
		close(project_view);
	}

		/// A paste kept in its column goes on in it
	void aLockedAxisStaysLocked()
	{
		CutPaste::setKeepsLinks(true);
		ProjectView *project_view = open("qet");
		QVERIFY(project_view);
		Element *original = coil(project_view);
		QVERIFY(original);
		DiagramView *from = project_view->currentDiagram();
		DiagramView *to = project_view->diagram_views().last();
		cut(original, from);
		QVERIFY(paste());
		QTest::keyClick(from->viewport(), Qt::Key_X);
		project_view->showDiagram(to);
		QCoreApplication::processEvents();
		QVERIFY(to->diagram()->eventInterfaceIsRunning());

		for (const QPoint &pos : {QPoint(60, 60), QPoint(160, 120)}) {
			QTest::mouseMove(to->viewport(), pos);
			QCoreApplication::processEvents();
			Element *carried = nullptr;
			for (Element *e : to->diagram()->elements())
				if (e->uuid() == original->uuid()) carried = e;
			QVERIFY(carried);
			QCOMPARE(carried->pos().x(), original->pos().x());
		}
		close(project_view);
	}

		/// Pasted at its original position, the pointer goes to the paste;
		/// not on a tab change: the button is still down on the tab, which
		/// would be dragged along
	void thePointerStaysOnTheTabs()
	{
		ProjectView *project_view = open("qet");
		QVERIFY(project_view);
		Element *original = coil(project_view);
		QVERIFY(original);
		DiagramView *from = project_view->currentDiagram();
		DiagramView *to = project_view->diagram_views().last();
		cut(original, from);
		QVERIFY(paste(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V)));

		const QPoint on_the_tabs = project_view->mapToGlobal(QPoint(5, 5));
		QCursor::setPos(on_the_tabs);
		QCOMPARE(QCursor::pos(), on_the_tabs);
		project_view->showDiagram(to);
		QCoreApplication::processEvents();
		QVERIFY(to->diagram()->eventInterfaceIsRunning());
		QCOMPARE(QCursor::pos(), on_the_tabs);
		close(project_view);
	}

		/// Undoing the cut shows its folio before it puts the coil back:
		/// what is carried there is a copy, with no label of the coil
	void theCutUndoneFromAnotherFolio()
	{
		CutPaste::setKeepsLinks(true);
		ProjectView *project_view = open("qet");
		QVERIFY(project_view);
		Element *original = coil(project_view);
		QVERIFY(original);
		DiagramView *from = project_view->currentDiagram();
		const QString label = information(original, QETInformation::ELMT_LABEL);
		const QList<Element *> contacts = original->linkedElements();
		cut(original, from);
		QVERIFY(paste());
		project_view->showDiagram(project_view->diagram_views().last());
		QCoreApplication::processEvents();

		project_view->project()->undoStack()->undo();
		QCoreApplication::processEvents();
		QCOMPARE(project_view->currentDiagram(), from);
		QCOMPARE(information(original, QETInformation::ELMT_LABEL), label);
		QCOMPARE(original->linkedElements().size(), contacts.size());
		QVERIFY(from->diagram()->eventInterfaceIsRunning());
		int carried = 0;
		for (Element *e : from->diagram()->elements())
			if (e != original && e->uuid() == original->uuid()) {
				++carried;
				QCOMPARE(information(e, QETInformation::ELMT_LABEL), QString());
			}
		QCOMPARE(carried, 1);
		close(project_view);
	}
};

QET_APP_TEST_MAIN(tst_pastetabchange)
#include "tst_pastetabchange.moc"
