// SPDX-License-Identifier: GPL-2.0-or-later
#include "copyfragment.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramcontent.h"
#include "diagramview.h"
#include "projectview.h"
#include "dataBase/projectdatabase.h"
#include "qetapptest.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/diagramimageitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "undocommand/linkelementcommand.h"

#include <QClipboard>
#include <QSqlQuery>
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
	mutable int m_pasted = 0;                ///< items on m_empty, see sourceXml()
	int m_nothing = 0;                       ///< m_pasted with nothing pasted

	static Diagram *folio(QETProject *project, const QUuid &uuid)
	{
		for (Diagram *d : project->folios())
			if (d->uuid() == uuid) return d;
		return nullptr;
	}

		/// The folio copied from, as the project @p path gives it back
	QString sourceXml(const QString &path) const
	{
		QETProject project(path);
		if (Diagram *empty = folio(&project, m_empty)) {
			empty->ensureLoaded();
			m_pasted = int(empty->items().size());
		}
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

		/// Put down in the middle of the view what is on the mouse
	static void drop(DiagramView *view)
	{
		const QPoint centre = view->viewport()->rect().center();
		QTest::mouseMove(view->viewport(), centre);
		QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, centre);
		QCoreApplication::processEvents();
	}

	static void press(QKeySequence::StandardKey key)
	{
		for (QAction *action : QetAppTest::editor()->findChildren<QAction *>())
			if (action->shortcut() == QKeySequence(key)) {
				action->trigger();
				return;
			}
	}

		/// Ctrl+V
	static void paste(const QString &fragment)
	{
		QApplication::clipboard()->setText(fragment);
		press(QKeySequence::Paste);
	}

		/// @p xml with its wires in the order of their uuids: any item taken
		/// off a folio, a cancelled paste too, changes the one they are in
	static QString wiresSorted(const QString &xml)
	{
		QDomDocument document;
		document.setContent(xml);
		QDomElement wires = document.documentElement().firstChildElement("conductors");
		QMap<QString, QDomElement> by_uuid;
		for (QDomElement wire = wires.firstChildElement() ; !wire.isNull() ;
			 wire = wire.nextSiblingElement())
			by_uuid.insert(wire.attribute("uuid"), wire);
		for (const QDomElement &wire : std::as_const(by_uuid)) wires.appendChild(wire);
		return document.toString();
	}

		/// The first line of @p xml which is not that of @p expected
	static QString difference(const QString &xml, const QString &expected)
	{
		const QStringList a = xml.split('\n'), b = expected.split('\n');
		for (int i = 0 ; i < qMax(a.size(), b.size()) ; ++i)
			if (a.value(i) != b.value(i))
				return QStringLiteral("line %1 of %2 (%3)\n is: %4\n not: %5").arg(i).arg(a.size())
						.arg(b.size()).arg(a.value(i).trimmed(), b.value(i).trimmed());
		return QString();
	}

	static void close(QETProject *project)
	{
		project->undoStack()->setClean();
		project->setModified(false);
		QetAppTest::editor()->closeProject(project);
	}

		/// What @p query gives in the database of @p project, a line a row
	static QStringList rows(QETProject *project, const QString &query)
	{
		QStringList list;
		QSqlQuery q(project->dataBase()->database());
		if (!q.exec(query)) return {q.lastQuery()};
		while (q.next()) list << q.value(0).toString() + QLatin1Char(' ') + q.value(1).toString();
		list.sort();
		return list;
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
			//It is read again some three hundred times: two folios are enough
		while (project.folios().size() > 2) project.removeDiagram(project.folios().first());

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
		m_nothing = m_pasted;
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
			//Saved with the copy still on the mouse, as an autosave does,
			//on another folio than the original, then on the same one
		for (const char *kind : {"text", "shape", "image", "symbol", "wire"}) {
			QTest::addRow("qetdb, %s, carried", kind) << "qetdb" << kind << "carried" << "";
			QTest::addRow("qetdb, %s, carried, same folio", kind) << "qetdb" << kind << "carried" << "same folio";
		}
			//Whatever the project was opened from
		for (const char *kind : {"text", "wire"})
			for (const char *format : {"qet", "qetz"})
				QTest::addRow("%s, %s, dropped", format, kind) << format << kind << "dropped" << "";
			//The folio copied from built, or shown, since the opening: its
			//drawn items may still wait to be written
		for (const char *before : {"built", "shown"})
			for (const char *kind : {"text", "shape", "image", "symbol", "wire"})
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
		} else if (before == QLatin1String("same folio")) {
			project_view->showDiagram(source);
			QCoreApplication::processEvents();
			view = project_view->currentDiagram();
			QCOMPARE(view->diagram(), source);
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
			if (gesture == QLatin1String("cancelled"))
				QTest::keyClick(view, Qt::Key_Escape);
			else if (gesture != QLatin1String("carried"))
				drop(view);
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
		QStringList carried;
		if (gesture == QLatin1String("carried")) {
				//In each format, twice in a .qetdb: the copy is still on the
				//mouse after each save, where it was, and can be dropped
			const auto held = [view] {
				QStringList list;
				for (QGraphicsItem *item : view->diagram()->selectedItems())
					list << QStringLiteral("%1 %2 %3").arg(item->type())
							.arg(item->scenePos().x()).arg(item->scenePos().y());
				list.sort();
				return list;
			};
			const QStringList before_save = held();
			const int items = int(view->diagram()->items().size());
			QVERIFY(!before_save.isEmpty());
			for (const char *name : {"a.qetdb", "b.qet", "c.qetz", "d.qetdb"}) {
				carried << m_dir.filePath(QStringLiteral("carried%1%2").arg(m_opened).arg(name));
				project->setFilePath(carried.last());
				const QETResult result = project->write();
				QVERIFY2(result.isOk(), qPrintable(result.errorMessage()));
				QVERIFY(!project->projectWasModified());
				QVERIFY(view->diagram()->eventInterfaceIsRunning());
				QCOMPARE(held(), before_save);
				QCOMPARE(int(view->diagram()->items().size()), items);
			}
			drop(view);
			QCOMPARE(project->undoStack()->index(), step + 1);
			if (before == QLatin1String("same folio")) project->undoStack()->undo();
		}

		project->setFilePath(saved);
		const QETResult result = project->write();
		QVERIFY2(result.isOk(), qPrintable(result.errorMessage()));
		project->undoStack()->setClean();
		project->setModified(false);
		QetAppTest::editor()->closeProject(project);

		for (const QString &path : std::as_const(carried)) {
			const QString different = before == QLatin1String("same folio")
					? difference(wiresSorted(sourceXml(path)), wiresSorted(m_source_xml))
					: difference(sourceXml(path), m_source_xml);
			QVERIFY2(different.isEmpty(), qPrintable(path + QLatin1Char(' ') + different));
				//Not dropped yet: it is not in the file
			QCOMPARE(m_pasted, m_nothing);
		}
		if (before == QLatin1String("same folio"))
			QCOMPARE(wiresSorted(sourceXml(saved)), wiresSorted(m_source_xml));
		else
			QCOMPARE(sourceXml(saved), m_source_xml);
			//No other folio was built for it
		QCOMPARE(built, before.isEmpty() ? 1 : 0);
	}

	void whatWasCutIsSaved_data()
	{
		QTest::addColumn<QString>("kind");
		for (const char *kind : {"text", "symbol"}) QTest::newRow(kind) << kind;
	}

		/// Cut, then still on the mouse when the project is saved: the copy
		/// is all there is of it, and is written
	void whatWasCutIsSaved()
	{
		QFETCH(QString, kind);
		ProjectView *project_view = open("qetdb");
		QVERIFY(project_view);
		QETProject *project = project_view->project();
		Diagram *source = folio(project, m_source);
		QVERIFY(source);
		project_view->showDiagram(source);
		QCoreApplication::processEvents();
		DiagramView *view = project_view->currentDiagram();
		QCOMPARE(view->diagram(), source);

		const auto held = [&kind](Diagram *d) {
			QSet<QUuid> uuids;
			for (QGraphicsItem *item : d->items()) {
				if (auto element = qgraphicsitem_cast<Element *>(item)) {
					if (kind == QLatin1String("symbol")) uuids << element->uuid();
				} else if (auto text = qgraphicsitem_cast<IndependentTextItem *>(item)) {
					if (kind == QLatin1String("text")) uuids << text->uuid();
				}
			}
			return uuids;
		};
		const QSet<QUuid> all = held(source);
		QDomDocument document;
		QVERIFY(document.setContent(m_fragments.value(kind)));
		const QUuid uuid(document.documentElement().firstChildElement(
				kind == QLatin1String("text") ? "inputs" : "elements")
						 .firstChildElement().attribute("uuid"));
		QVERIFY(all.contains(uuid));

		source->clearSelection();
		for (QGraphicsItem *item : source->items()) {
			auto element = qgraphicsitem_cast<Element *>(item);
			auto text = qgraphicsitem_cast<IndependentTextItem *>(item);
			if ((element && element->uuid() == uuid) || (text && text->uuid() == uuid))
				item->setSelected(true);
		}
		view->cut();
		QVERIFY(!held(source).contains(uuid));
		for (QAction *action : QetAppTest::editor()->findChildren<QAction *>())
			if (action->shortcut() == QKeySequence(QKeySequence::Paste)) {
				action->trigger();
				break;
			}
		QVERIFY(source->eventInterfaceIsRunning());

		const QString saved = m_dir.filePath(QStringLiteral("cut%1.qetdb").arg(m_opened));
		project->setFilePath(saved);
		const QETResult result = project->write();
		QVERIFY2(result.isOk(), qPrintable(result.errorMessage()));
		QVERIFY(source->eventInterfaceIsRunning());
		project->undoStack()->setClean();
		project->setModified(false);
		QetAppTest::editor()->closeProject(project);

		QETProject again(saved);
		QCOMPARE(again.state(), QETProject::Ok);
		Diagram *folio_again = folio(&again, m_source);
		QVERIFY(folio_again);
		folio_again->ensureLoaded();
		QCOMPARE(held(folio_again), all);
	}

		/// Several copies one on the other: a save leaves them so
	void theCopiesStayStacked()
	{
		ProjectView *project_view = open("qetdb");
		QVERIFY(project_view);
		QETProject *project = project_view->project();
		Diagram *source = folio(project, m_source);
		DiagramView *view = project_view->currentDiagram();
		source->ensureLoaded();
		source->clearSelection();
			//Not made in the order they are stacked in
		QList<QetShapeItem *> shapes;
		for (int i = 0 ; i < 12 ; ++i)
			shapes << new QetShapeItem(QPointF(0, 0), QPointF(100, 100), QetShapeItem::Rectangle);
		for (int i = 0 ; i < 12 ; ++i) {
			QetShapeItem *shape = shapes.at((i * 5) % 12);
			shape->setRect(QRectF(0, 0, 100 + i, 100));
			source->addItem(shape);
			shape->setSelected(true);
		}
		const QString fragment = source->selectionFragment().toString();
			//The copies take the places of these in memory, in no order:
			//what goes by the address of the items shows
		QList<QetShapeItem *> freed;
		for (int i = 0 ; i < 60 ; ++i)
			freed << new QetShapeItem(QPointF(0, 0), QPointF(9, 9), QetShapeItem::Rectangle);
		for (int i = 0 ; i < 30 ; ++i) delete freed.at(2 * ((i * 23) % 30));
		paste(fragment);
		QVERIFY(view->diagram()->eventInterfaceIsRunning());
		const auto stacked = [view] {
			QList<int> widths;
			for (QGraphicsItem *item : view->diagram()->items(
					 QRectF(-1e9, -1e9, 2e9, 2e9), Qt::IntersectsItemBoundingRect, Qt::AscendingOrder))
				if (auto shape = qgraphicsitem_cast<QetShapeItem *>(item))
					widths << qRound(shape->rect().width());
			return widths;
		};
		const QList<int> before = stacked();
		QCOMPARE(before.size(), 12);
		project->setFilePath(m_dir.filePath("stacked.qetdb"));
		for (int i = 0 ; i < 3 ; ++i) {
				//An item leaving the folio is what upsets the order of items()
			auto *other = new IndependentTextItem(QStringLiteral("other"));
			view->diagram()->addItem(other);
			view->diagram()->removeItem(other);
			delete other;
			QVERIFY(project->write().isOk());
			QCOMPARE(stacked(), before);
		}
		close(project);
	}

	void aHiddenCopyIsNotWritten_data()
	{
		QTest::addColumn<QString>("kind");
		for (const char *kind : {"text", "wire"}) QTest::newRow(kind) << kind;
	}

		/// A layer switched off hides the copy too
	void aHiddenCopyIsNotWritten()
	{
		QFETCH(QString, kind);
		ProjectView *project_view = open("qetdb");
		QVERIFY(project_view);
		QETProject *project = project_view->project();
		Diagram *pasted_on = project_view->currentDiagram()->diagram();
		paste(m_fragments.value(kind));
		QVERIFY(pasted_on->eventInterfaceIsRunning());
		const QList<QGraphicsItem *> copies = pasted_on->selectedItems();
		QVERIFY(!copies.isEmpty());
		for (QGraphicsItem *copy : copies) copy->setVisible(false);
		const int items = int(pasted_on->items().size());
		QStringList saved;
		for (const char *name : {"hidden%1.qetdb", "hidden%1.qet"}) {
			saved << m_dir.filePath(QString(name).arg(m_opened));
			project->setFilePath(saved.last());
			QVERIFY(project->write().isOk());
			QCOMPARE(int(pasted_on->items().size()), items);
			for (QGraphicsItem *copy : copies) {
				QCOMPARE(copy->scene(), pasted_on);
				QVERIFY(!copy->isVisible());
			}
		}
		close(project);
		for (const QString &path : std::as_const(saved)) {
			const QString different = difference(sourceXml(path), m_source_xml);
			QVERIFY2(different.isEmpty(), qPrintable(path + QLatin1Char(' ') + different));
			QCOMPARE(m_pasted, m_nothing);
		}
	}

		/// A table copied with something else has a uuid of its own at once
	void aTableIsNotWrittenBeforeItIsDropped()
	{
		ProjectView *project_view = open("qetdb");
		QVERIFY(project_view);
		QETProject *project = project_view->project();
		Diagram *source = folio(project, m_source);
		source->ensureLoaded();
		source->clearSelection();
		auto *model = new ProjectDBModel(project);
		model->setQuery(QStringLiteral("SELECT DISTINCT title FROM project_summary_view ORDER BY title"));
		auto *table = new QetGraphicsTableItem();
		source->addItem(table);
		table->setModel(model);
		table->setSelected(true);
		for (QGraphicsItem *item : source->items())
			if (qgraphicsitem_cast<IndependentTextItem *>(item)) item->setSelected(true);
		paste(source->selectionFragment().toString());
		Diagram *pasted_on = project_view->currentDiagram()->diagram();
		QVERIFY(pasted_on->eventInterfaceIsRunning());
		const auto tables = [](Diagram *d) {
			int n = 0;
			for (QGraphicsItem *item : d->items())
				if (qgraphicsitem_cast<QetGraphicsTableItem *>(item)) ++n;
			return n;
		};
		QCOMPARE(tables(pasted_on), 1);
		for (const char *name : {"table.qetdb", "table.qet"}) {
			project->setFilePath(m_dir.filePath(name));
			QVERIFY(project->write().isOk());
			QCOMPARE(tables(pasted_on), 1);
		}
		close(project);
		for (const char *name : {"table.qetdb", "table.qet"}) {
			QETProject again(m_dir.filePath(name));
			Diagram *empty = folio(&again, m_empty);
			QVERIFY(empty);
			empty->ensureLoaded();
			QCOMPARE(tables(empty), 0);
		}
	}

	void theLinksAreSaved_data()
	{
		QTest::addColumn<QString>("gesture");
		QTest::addColumn<bool>("shown");
		for (const char *gesture : {"none", "cancelled", "dropped", "carried"})
			for (bool shown : {true, false})
				QTest::addRow("%s%s", gesture, shown ? ", folio shown" : "") << gesture << shown;
	}

		/// A symbol linked to one of a folio not built, copied: both ends
		/// of the link are still in the file, and what is known of the
		/// symbol is still its own
	void theLinksAreSaved()
	{
		QFETCH(QString, gesture);
		QFETCH(bool, shown);
		const QString path = m_dir.filePath(QStringLiteral("links%1.qetdb").arg(++m_opened));
		const QString start = m_dir.filePath("links.qetdb");
		static QUuid master, master_folio, first_folio;
		static QString fragment;
		if (master.isNull()) {
			qputenv("QET_EAGER_FOLIOS", "1");
			QETProject project(QStringLiteral(QET_EXAMPLES_DIR "/affuteuse_250h.qet"));
			qunsetenv("QET_EAGER_FOLIOS");
			first_folio = project.addNewDiagram(0)->uuid();
			for (Diagram *d : project.folios())
				for (Element *element : d->elements()) {
					if (!master.isNull() || element->linkType() != Element::Master) continue;
					for (Element *linked : element->linkedElements())
						if (linked->diagram() != d) {
							d->clearSelection();
							element->setSelected(true);
							fragment = d->selectionFragment().toString();
							master = element->uuid();
							master_folio = d->uuid();
							break;
						}
				}
			QVERIFY(!master.isNull());
			project.setFilePath(start);
			QVERIFY(project.write().isOk());
		}
		QVERIFY(QFile::copy(start, path));
		const QString links = QStringLiteral("SELECT element_uuid, linked_uuid FROM link");
		const QString place = QStringLiteral(
				"SELECT x, y FROM element_placement WHERE element_uuid = '%1'").arg(master.toString());
		QStringList expected;
		{
			QETProject project(path);
			expected = rows(&project, links);
			QVERIFY(expected.join(' ').contains(master.toString()));
		}

		QETDiagramEditor *editor = QetAppTest::editor();
		QVERIFY(editor->openAndAddProject(path, false));
		editor->show();
		ProjectView *project_view = editor->currentProjectView();
		QETProject *project = project_view->project();
		if (shown) {
			project_view->showDiagram(folio(project, master_folio));
			QCoreApplication::processEvents();
			project_view->showDiagram(folio(project, first_folio));
			QCoreApplication::processEvents();
		}
		DiagramView *view = project_view->currentDiagram();
		QCOMPARE(view->diagram()->uuid(), first_folio);
		QVERIFY(project->unloadedFolioCount() > 0);
		const QStringList placed = rows(project, place);
		QCOMPARE(placed.size(), 1);

		if (gesture != QLatin1String("none")) {
			paste(fragment);
			QVERIFY(view->diagram()->eventInterfaceIsRunning());
			QTest::mouseMove(view->viewport(), QPoint(40, 60));
			if (gesture == QLatin1String("cancelled")) QTest::keyClick(view, Qt::Key_Escape);
			else if (gesture == QLatin1String("dropped")) drop(view);
			QCoreApplication::processEvents();
		}
		const QString saved = m_dir.filePath(QStringLiteral("links%1b.qetdb").arg(m_opened));
		project->setFilePath(saved);
		const QETResult result = project->write();
		QVERIFY2(result.isOk(), qPrintable(result.errorMessage()));
		const QStringList placed_after = rows(project, place);
		close(project);

		QStringList missing = expected;
		{
			QETProject again(saved);
			const QStringList kept = rows(&again, links);
			for (const QString &row : kept) missing.removeOne(row);
		}
		if (gesture == QLatin1String("carried") || shown) QCOMPARE(placed_after, placed);
		QCOMPARE(missing, QStringList());
	}

	void aLinkUndoneMeanwhileStaysUndone_data()
	{
		QTest::addColumn<bool>("dropped");
		QTest::newRow("cancelled") << false;
		QTest::newRow("dropped") << true;
	}

		/// Ctrl+Z of a link while a copy of one of its ends is carried
	void aLinkUndoneMeanwhileStaysUndone()
	{
		QFETCH(bool, dropped);
		const QString path = m_dir.filePath(QStringLiteral("undone%1.qet").arg(++m_opened));
		QVERIFY(QFile::copy(QStringLiteral(QET_EXAMPLES_DIR "/affuteuse_250h.qet"), path));
		QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
		QETDiagramEditor *editor = QetAppTest::editor();
		QVERIFY(editor->openAndAddProject(path, false));
		editor->show();
		ProjectView *project_view = editor->currentProjectView();
		QETProject *project = project_view->project();
		Element *master = nullptr, *contact = nullptr;
		for (Diagram *d : project->folios()) d->ensureLoaded();
		for (Diagram *d : project->folios())
			for (Element *element : d->elements())
				if (!master && element->linkType() == Element::Master)
					for (Element *linked : element->linkedElements())
						if (linked->diagram() != d) {
							master = element;
							contact = linked;
						}
		QVERIFY(master);
		QUndoStack *stack = project->undoStack();
		auto *unlink = new LinkElementCommand(master);
		unlink->unlink({contact});
		stack->push(unlink);
		stack->setClean();
		auto *link = new LinkElementCommand(master);
		link->setLink(contact);
		stack->push(link);
		QVERIFY(contact->linkedElements().contains(master));

		Diagram *d = master->diagram();
		project_view->showDiagram(d);
		QCoreApplication::processEvents();
		d->clearSelection();
		master->setSelected(true);
		paste(d->selectionFragment().toString());
		QVERIFY(d->eventInterfaceIsRunning());
		press(QKeySequence::Undo);
		QCoreApplication::processEvents();
		QVERIFY(!contact->linkedElements().contains(master));
		QVERIFY(d->eventInterfaceIsRunning());
		DiagramView *view = project_view->currentDiagram();
		if (dropped) drop(view);
		else QTest::keyClick(view, Qt::Key_Escape);
		QVERIFY(!d->eventInterfaceIsRunning());

		const QString pair = QStringLiteral("SELECT element_uuid, linked_uuid FROM link WHERE "
				"(element_uuid = '%1' AND linked_uuid = '%2') OR (element_uuid = '%2' AND linked_uuid = '%1')")
				.arg(master->uuid().toString(), contact->uuid().toString());
		const QString saved = m_dir.filePath(QStringLiteral("undone%1b.qetdb").arg(m_opened));
		project->setFilePath(saved);
		QVERIFY(project->write().isOk());
		close(project);
		QETProject again(saved);
		QCOMPARE(rows(&again, pair), QStringList());
	}

		/// Reports chained by the function of their wire: a save takes no
		/// link away, and leaves nothing to save again
	void theChainedReportsStayLinked()
	{
		const QString path = m_dir.filePath("chained.qet");
		QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/chained_report_keys.qet"), path));
		QETDiagramEditor *editor = QetAppTest::editor();
		QVERIFY(editor->openAndAddProject(path, false));
		editor->show();
		ProjectView *project_view = editor->currentProjectView();
		QETProject *project = project_view->project();
		Diagram *going_from = nullptr;
		for (Diagram *d : project->diagrams()) {
			Element *report = nullptr;
			Terminal *end = nullptr;
			for (Element *element : d->elements()) {
				if (element->linkType() & Element::AllReport) report = element;
				else if (!end && !element->terminals().isEmpty()) end = element->terminals().first();
			}
			if (!report || !end) continue;
			auto *wire = new Conductor(report->terminals().first(), end);
			d->addItem(wire);
			ConductorProperties properties = wire->properties();
			properties.m_function = QStringLiteral("F1");
			wire->setProperties(properties);
			if (report->linkType() == Element::NextReport) {
				going_from = d;
				d->clearSelection();
				report->setSelected(true);
				end->parentElement()->setSelected(true);
				wire->setSelected(true);
			}
		}
		QVERIFY(going_from);
		const QString fragment = going_from->selectionFragment().toString();
		project->setChainedReportsKey(QETProject::ReportLinkKey::Function);
		project->setChainedReports(true);
		for (int i = 0 ; i < 5 ; ++i) QCoreApplication::processEvents();
		const auto linked = [project] {
			QStringList list;
			for (Diagram *d : project->diagrams())
				for (Element *element : d->elements())
					for (Element *other : element->linkedElements())
						list << QString::number(quintptr(element)) + QLatin1Char(' ')
								+ QString::number(quintptr(other));
			list.sort();
			return list;
		};
		QCOMPARE(linked().size(), 2);
		project_view->showDiagram(going_from);
		paste(fragment);
		QVERIFY(going_from->eventInterfaceIsRunning());
		for (int i = 0 ; i < 5 ; ++i) QCoreApplication::processEvents();
		const QStringList before = linked();
		project->setFilePath(m_dir.filePath("chained_saved.qetdb"));
		QVERIFY(project->write().isOk());
		QCOMPARE(linked(), before);
		for (int i = 0 ; i < 5 ; ++i) QCoreApplication::processEvents();
		QCOMPARE(linked(), before);
		QVERIFY(!project->projectWasModified());
		close(project);
	}
};

QET_APP_TEST_MAIN(tst_pasteunbuiltsource)
#include "tst_pasteunbuiltsource.moc"
