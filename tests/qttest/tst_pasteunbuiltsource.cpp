// SPDX-License-Identifier: GPL-2.0-or-later
#include "copyfragment.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramcontent.h"
#include "diagramview.h"
#include "projectview.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/diagramimageitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"

#include <QClipboard>
#include <QTemporaryDir>
#include <QTest>
#include <QUndoStack>

/**
	Something copied from a folio is pasted after the project was opened
	again, that folio not built yet (lazy folios). The copy is read under the
	uuids of the originals: the originals must still be in the .qetdb saved
	next, whatever becomes of the copy. The same with that folio built.
*/
class tst_pasteunbuiltsource : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	int m_opened = 0;
	QUuid m_source;                          ///< the folio copied from
	QHash<QString, QString> m_fragments;     ///< what copying each kind gives
	QUuid m_empty;                           ///< the folio pasted on
	QString m_source_xml;                    ///< m_source, as it must stay

	static Diagram *folio(QETProject *project, const QUuid &uuid)
	{
		for (Diagram *d : project->folios())
			if (d->uuid() == uuid) return d;
		return nullptr;
	}

		/// The folio copied from, as the .qetdb @p path gives it back
	QString sourceXml(const QString &path) const
	{
		QETProject project(path);
		Diagram *source = folio(&project, m_source);
		if (project.state() != QETProject::Ok || !source) return QString();
		source->ensureLoaded();
		return source->toXml().toString();
	}

	void copied(const QString &kind, Diagram *source, const QList<QGraphicsItem *> &items)
	{
		source->clearSelection();
		for (QGraphicsItem *item : items) item->setSelected(true);
		m_fragments.insert(kind, source->selectionFragment().toString());
		source->clearSelection();
	}

	ProjectView *open(const QString &format)
	{
		const QString path = m_dir.filePath(
				QStringLiteral("case%1.%2").arg(++m_opened).arg(format));
		QETDiagramEditor *editor = QetAppTest::editor();
		if (!QFile::copy(m_dir.filePath("project." + format), path)
			|| !editor->openAndAddProject(path, false))
			return nullptr;
		editor->show();
		return editor->currentProjectView();
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QVERIFY(m_dir.isValid());
			//Every folio built, to be written in the formats opened below
		qputenv("QET_EAGER_FOLIOS", "1");
		QETProject project(QStringLiteral(QET_EXAMPLES_DIR "/Habitat-Schemas_developpes.qet"));
		QCOMPARE(project.state(), QETProject::Ok);

			//The last folio with a wire between two symbols: not the one shown
			//when the project is opened
		Diagram *source = nullptr;
		Conductor *wire = nullptr;
		for (Diagram *d : project.folios())
			for (Conductor *c : d->conductors())
				if (c->terminal1->parentElement() != c->terminal2->parentElement()) {
					source = d;
					wire = c;
				}
		QVERIFY(source);
		QVERIFY(source != project.folios().first());
		m_source = source->uuid();

			//Two of each: what is copied is under the other one
		QPixmap picture(16, 16);
		picture.fill(Qt::red);
		QList<IndependentTextItem *> texts;
		QList<QetShapeItem *> shapes;
		QList<DiagramImageItem *> images;
		for (int i = 0 ; i < 2 ; ++i) {
			texts << new IndependentTextItem(QStringLiteral("text %1").arg(i));
			shapes << new QetShapeItem(QPointF(10, 10), QPointF(60 + i, 40), QetShapeItem::Rectangle);
			images << new DiagramImageItem(picture);
			source->addItem(texts.last());
			source->addItem(shapes.last());
			source->addItem(images.last());
		}

		Element *end = wire->terminal1->parentElement();
		copied("text", source, {texts.first()});
		copied("shape", source, {shapes.first()});
		copied("image", source, {images.first()});
		copied("symbol", source, {end});
		copied("wire", source, {end, wire->terminal2->parentElement(), wire});
		m_empty = project.addNewDiagram(0)->uuid();

		for (const char *format : {"qet", "qetz", "qetdb"}) {
			project.setFilePath(m_dir.filePath(QStringLiteral("project.") + format));
			const QETResult result = project.write();
			QVERIFY2(result.isOk(), qPrintable(result.errorMessage()));
		}
		qunsetenv("QET_EAGER_FOLIOS");
		m_source_xml = sourceXml(m_dir.filePath("project.qetdb"));
		QVERIFY(!m_source_xml.isEmpty());
	}

	void theOriginalsAreSaved_data()
	{
		QTest::addColumn<QString>("format");
		QTest::addColumn<QString>("kind");
		QTest::addColumn<QString>("gesture");
		QTest::addColumn<QString>("before");
		for (const char *kind : {"text", "shape", "image", "symbol", "wire"}) {
			for (const char *gesture : {"cancelled", "dropped", "undone", "paste here", "fragment"})
				QTest::addRow("qetdb, %s, %s", kind, gesture) << "qetdb" << kind << gesture << "";
		}
			//Saved with the copy still on the mouse, as an autosave does. Not
			//a symbol nor a wire: saved so, one of a folio built is lost too
		for (const char *kind : {"text", "shape", "image"})
			QTest::addRow("qetdb, %s, carried", kind) << "qetdb" << kind << "carried" << "";
			//Whatever the project was opened from
		for (const char *kind : {"text", "wire"})
			for (const char *format : {"qet", "qetz"})
				QTest::addRow("%s, %s, dropped", format, kind) << format << kind << "dropped" << "";
			//The folio copied from built, or shown, since the opening: its
			//drawn items may still wait to be written
		for (const char *before : {"built", "shown"})
			for (const char *kind : {"text", "shape", "image"})
				for (const char *gesture : {"cancelled", "dropped", "carried"})
					QTest::addRow("qetdb, %s, %s, %s", kind, gesture, before)
							<< "qetdb" << kind << gesture << before;
	}

	void theOriginalsAreSaved()
	{
		QFETCH(QString, format);
		QFETCH(QString, kind);
		QFETCH(QString, gesture);
		QFETCH(QString, before);

		ProjectView *project_view = open(format);
		QVERIFY(project_view);
		QETProject *project = project_view->project();
		Diagram *source = folio(project, m_source);
		QVERIFY(source);
		DiagramView *view = project_view->currentDiagram();
		QVERIFY(view && view->diagram()->uuid() == m_empty);
		QVERIFY(!source->isLoaded());
		if (before == QLatin1String("built")) {
			source->ensureLoaded();
		} else if (before == QLatin1String("shown")) {
			project_view->showDiagram(source);
			QCoreApplication::processEvents();
			project_view->showDiagram(view->diagram());
			QCoreApplication::processEvents();
			QCOMPARE(project_view->currentDiagram(), view);
		}
		const int unbuilt = project->unloadedFolioCount();
		const int step = project->undoStack()->index();

		if (gesture == QLatin1String("paste here")) {
			QApplication::clipboard()->setText(m_fragments.value(kind));
			view->paste(QPointF(300, 300));
		} else if (gesture == QLatin1String("fragment")) {
				//As a macro is placed, and a folio duplicated
			QDomDocument document;
			QVERIFY(document.setContent(m_fragments.value(kind)));
			DiagramContent content;
			CopyFragment::Lines lines = CopyFragment::read(
					view->diagram(), document.documentElement(), QPointF(300, 300), content);
			CopyFragment::push(view->diagram(), lines, content,
							   new PasteDiagramCommand(view->diagram(), content));
		} else {
			QApplication::clipboard()->setText(m_fragments.value(kind));
			for (QAction *action : QetAppTest::editor()->findChildren<QAction *>())
				if (action->shortcut() == QKeySequence(QKeySequence::Paste)) {
					action->trigger();
					break;
				}
			QVERIFY(view->diagram()->eventInterfaceIsRunning());
			if (gesture == QLatin1String("cancelled")) {
				QTest::keyClick(view, Qt::Key_Escape);
			} else if (gesture != QLatin1String("carried")) {
				const QPoint centre = view->viewport()->rect().center();
				QTest::mouseMove(view->viewport(), centre);
				QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, centre);
			}
			QCoreApplication::processEvents();
			QCOMPARE(view->diagram()->eventInterfaceIsRunning(),
					 gesture == QLatin1String("carried"));
		}
		const bool placed = gesture != QLatin1String("cancelled")
				&& gesture != QLatin1String("carried");
		QCOMPARE(project->undoStack()->index(), step + (placed ? 1 : 0));
		const int built = unbuilt - project->unloadedFolioCount();
		if (gesture == QLatin1String("undone")) project->undoStack()->undo();

		const QString saved = m_dir.filePath(QStringLiteral("saved%1.qetdb").arg(m_opened));
		project->setFilePath(saved);
		const QETResult result = project->write();
		QVERIFY2(result.isOk(), qPrintable(result.errorMessage()));
		project->undoStack()->setClean();
		project->setModified(false);
		QetAppTest::editor()->closeProject(project);

		QCOMPARE(sourceXml(saved), m_source_xml);
			//No other folio was built for it
		QCOMPARE(built, before.isEmpty() ? 1 : 0);
	}
};

QET_APP_TEST_MAIN(tst_pasteunbuiltsource)
#include "tst_pasteunbuiltsource.moc"
