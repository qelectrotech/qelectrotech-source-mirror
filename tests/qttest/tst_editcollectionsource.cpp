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
/*
	Editing a placed element reaches the folio. Saved into the project's
	copy, the placed elements are redrawn at once, taking over the frame
	the element editor recomputes. With "find and edit in the collection",
	finding and editing go to the collection element it was taken from,
	and saving that one updates the copy of the open project.
*/
#include "qetapptest.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "editor/ui/qetelementeditor.h"
#include "factory/elementfactory.h"
#include "qetapp.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "undocommand/resetsymboltextscommand.h"

#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>

class tst_editcollectionsource : public QObject
{
	Q_OBJECT

	private:
		Diagram *m_diagram = nullptr;
		QTemporaryDir m_collection;
		const QString m_uuid = QStringLiteral("{0e7c5a43-8d2e-4d0f-a6a1-3c3f6b0b7a01}");

		static QString definition(const QString &frame, const QString &terminal_uuid, int text_y)
		{
			return QStringLiteral(
				R"(<definition type="element" link_type="simple" %1>)"
				R"(<uuid uuid="{4b5c1b3e-2f7a-4b8e-9b55-0d8a5e2f1a10}"/>)"
				R"(<names><name lang="en">t</name></names>)"
				R"(<description><line x1="0" y1="-10" x2="0" y2="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>)"
				R"(<text text="PE" x="2" y="%3" size="4"/>)"
				R"(<terminal x="0" y="-10" orientation="n" uuid="%2"/></description></definition>)")
					.arg(frame, terminal_uuid).arg(text_y);
		}

		static QDomDocument document(const QString &xml)
		{
			QDomDocument d;
			d.setContent(xml);
			return d;
		}

		void writeCollection(const QString &xml)
		{
			QFile file(m_collection.filePath(QStringLiteral("t.elmt")));
			QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
			file.write(xml.toUtf8());
		}

		ElementsLocation embedded() const
		{
			return ElementsLocation(QStringLiteral("embed://import/t.elmt"), m_diagram->project());
		}

		Element *place(const QString &xml)
		{
			auto *collection = m_diagram->project()->embeddedElementCollection();
			collection->removeElement(QStringLiteral("import/t.elmt"));
			if (!collection->addElementDefinition(QStringLiteral("import"), QStringLiteral("t"),
							      document(xml).documentElement()))
				return nullptr;
			int state = 0;
			Element *element = ElementFactory::Instance()->createElement(embedded(), nullptr, &state);
			if (state || !element)
				return nullptr;
			m_diagram->addItem(element);
			element->setPos(200, 200);
			return element;
		}

			//A symbol with its terminals at -bottom and bottom, and two texts
		static QString symbol(int bottom, int text_x, int size,
				      const QString &bottom_uuid = QStringLiteral("{0e7c5a43-8d2e-4d0f-a6a1-3c3f6b0b7a02}"))
		{
			return QStringLiteral(
				R"(<definition type="element" link_type="simple" width="20" height="50" hotspot_x="10" hotspot_y="25">)"
				R"(<uuid uuid="{4b5c1b3e-2f7a-4b8e-9b55-0d8a5e2f1a10}"/><names><name lang="en">t</name></names><description>)"
				R"(<line x1="0" y1="-%1" x2="0" y2="%1" style="line-style:normal;line-weight:normal;filling:none;color:black"/>)"
				R"(<terminal x="0" y="-%1" orientation="n" uuid="{0e7c5a43-8d2e-4d0f-a6a1-3c3f6b0b7a01}"/>)"
				R"(<terminal x="0" y="%1" orientation="s" uuid="%4"/>)"
				R"(<dynamic_text x="%2" y="0" text_from="UserText" text_width="-1" font="Liberation Sans,%3,-1,5,50,0,0,0,0,0,Regular" uuid="{5ef9ecf5-8bdb-5177-b974-84399b5c28e4}"><text>1</text></dynamic_text>)"
				R"(<dynamic_text x="%2" y="9" text_from="UserText" text_width="-1" font="Liberation Sans,%3,-1,5,50,0,0,0,0,0,Regular" uuid="{5ef9ecf5-8bdb-5177-b974-84399b5c28e5}"><text>2</text></dynamic_text>)"
				R"(</description></definition>)").arg(bottom).arg(text_x).arg(size).arg(bottom_uuid);
		}

		static DynamicElementTextItem *text(Element *element, const QString &content)
		{
			for (DynamicElementTextItem *t : element->dynamicTextItems())
				if (t->text() == content) return t;
			return nullptr;
		}

			//A project file with symbol(20, 8, 4) on two folios and
			//another symbol on a third
		static bool writeThreeFolios(const QString &path)
		{
			QETProject project;
			auto *collection = project.embeddedElementCollection();
			for (const QString &name : {QStringLiteral("t"), QStringLiteral("other")})
				if (!collection->addElementDefinition(QStringLiteral("import"), name,
								      document(symbol(20, 8, 4)).documentElement()))
					return false;
			for (const QString &name : {QStringLiteral("t"), QStringLiteral("t"), QStringLiteral("other")}) {
				int state = 0;
				Element *element = ElementFactory::Instance()->createElement(
					ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), &project), nullptr, &state);
				if (state || !element)
					return false;
				project.addNewDiagram()->addItem(element);
				element->setPos(200, 200);
			}
			project.setFilePath(path);
			return project.write().isOk();
		}

		static QString frame(int w, int h, int hx, int hy)
		{
			return QStringLiteral(R"(width="%1" height="%2" hotspot_x="%3" hotspot_y="%4")")
					.arg(w).arg(h).arg(hx).arg(hy);
		}

	private slots:
		void initTestCase()
		{
			m_diagram = QetAppTest::diagram();
			QVERIFY(m_diagram);
			QVERIFY(m_collection.isValid());
			QSettings().setValue(QStringLiteral("elements-collections/custom-collection-path"), m_collection.path());
			QETApp::resetCollectionsPath();
		}

		void cleanup()
		{
			ElementsLocation::setFindsAndEditsCollectionSource(false);
			QSettings().remove(QStringLiteral("diagrameditor/edit_follows_moved_terminals"));
		}

			//The imported copy knows the collection element it came from;
			//find and edit go there only with the setting
		void source()
		{
			writeCollection(definition(frame(20, 20, 5, 10), m_uuid, -4));
			Element *element = place(definition(frame(20, 20, 5, 10), m_uuid, -4));
			QVERIFY(element);
			const ElementsLocation copy = element->location();
			QCOMPARE(copy.collectionSource().fileSystemPath(),
				 QFileInfo(m_collection.filePath(QStringLiteral("t.elmt"))).absoluteFilePath());
			QCOMPARE(copy.forFindAndEdit(), copy);
			ElementsLocation::setFindsAndEditsCollectionSource(true);
			QCOMPARE(copy.forFindAndEdit(), copy.collectionSource());
				//Not an imported copy: no source
			QVERIFY(copy.collectionSource().collectionSource().isNull());
			delete element;
		}

			//Saved into the project's copy with a new frame, as the element
			//editor writes it: the placed element shows it at once
		void savedIntoProjectCopy()
		{
			Element *element = place(definition(frame(20, 20, 5, 10), m_uuid, -4));
			QVERIFY(element);
			QVERIFY(embedded().setXml(document(definition(frame(30, 40, 15, 20), m_uuid, -2))));
			QETElementEditor::redrawPlacedElements(embedded());
			QCOMPARE(element->size(), QSize(30, 40));
			QCOMPARE(element->hotspot(), QPoint(15, 20));
			QCOMPARE(element->pos(), QPointF(200, 200));
			delete element;
		}

			//The symbol was scaled: its terminals moved. With the setting
			//the placed one follows at once with its wire, and with the
			//text nobody touched on the folio; without it nothing moves
		void savedWithMovedTerminals()
		{
			const QString uuid = QStringLiteral("{0e7c5a43-8d2e-4d0f-a6a1-3c3f6b0b7a02}");
			Element *element = place(symbol(20, 8, 4, uuid));
			QVERIFY(element);
			int state = 0;
			Element *other = ElementFactory::Instance()->createElement(embedded(), nullptr, &state);
			QVERIFY(other);
			m_diagram->addItem(other);
			other->setPos(200, 300);
			const auto bottom = [](Element *e) {
				for (Terminal *t : e->terminals())
					if (t->definitionOrientation() == Qet::South) return t;
				return static_cast<Terminal *>(nullptr);
			};
			const auto top = [](Element *e) {
				for (Terminal *t : e->terminals())
					if (t->definitionOrientation() == Qet::North) return t;
				return static_cast<Terminal *>(nullptr);
			};
			auto *wire = new Conductor(bottom(element), top(other));
			m_diagram->addItem(wire);
			QCOMPARE(bottom(element)->dockConductor(), QPointF(200, 220));
			QVERIFY(text(element, "1") && text(element, "2"));
			text(element, "2")->setPos(-30, 9);

			const QDomElement before = embedded().xml().cloneNode(true).toElement();
			QVERIFY(embedded().setXml(document(symbol(10, 4, 2, uuid))));
			QVERIFY(!Element::editFollowsMovedTerminals());
			QETElementEditor::redrawPlacedElements(embedded(), before);
			QCOMPARE(bottom(element)->dockConductor(), QPointF(200, 220));
			QCOMPARE(top(other)->dockConductor(), QPointF(200, 280));
			QCOMPARE(text(element, "1")->pos(), QPointF(8, 0));

			Element::setEditFollowsMovedTerminals(true);
			QETElementEditor::redrawPlacedElements(embedded(), before);
			for (Element *e : {element, other}) {
				QCOMPARE(top(e)->dockConductor(), e->pos() + QPointF(0, -10));
				QCOMPARE(bottom(e)->dockConductor(), e->pos() + QPointF(0, 10));
				QCOMPARE(e->reloadPicture(true), Element::ReloadPictureResult::Reloaded);
			}
			QCOMPARE(wire->terminal1, bottom(element));
			QCOMPARE(wire->terminal2, top(other));
			const QRectF drawn = wire->mapRectToScene(wire->path().boundingRect());
			QCOMPARE(drawn.top(), 210.0);
			QCOMPARE(drawn.bottom(), 290.0);
			QCOMPARE(text(element, "1")->pos(), QPointF(4, 0));
			QCOMPARE(text(element, "1")->font().pointSize(), 2);
				//Moved on the folio: left alone
			QCOMPARE(text(element, "2")->pos(), QPointF(-30, 9));
			QCOMPARE(text(element, "2")->font().pointSize(), 4);

				//Another terminal in its place: not a move, nothing changes
			QVERIFY(embedded().setXml(document(symbol(20, 8, 4,
				QStringLiteral("{0e7c5a43-8d2e-4d0f-a6a1-3c3f6b0b7a03}")))));
			QETElementEditor::redrawPlacedElements(embedded(), before);
			QCOMPARE(bottom(element)->dockConductor(), QPointF(200, 210));
			delete element;
			delete other;
		}

			//A text given another width, height or alignment on the folio
			//was laid out there: it stays, wherever it stands
		void textResizedOnTheFolioStays_data()
		{
			QTest::addColumn<QString>("change");
			for (const char *change : {"width", "height", "alignment"})
				QTest::newRow(change) << QString::fromLatin1(change);
		}

		void textResizedOnTheFolioStays()
		{
			QFETCH(QString, change);
			Element *element = place(symbol(20, 8, 4));
			QVERIFY(element);
			DynamicElementTextItem *resized = text(element, "2");
			QVERIFY(resized);
			if (change == QLatin1String("width")) resized->setTextWidth(60);
			else if (change == QLatin1String("height")) resized->setTextHeight(30);
			else resized->setAlignment(Qt::AlignRight | Qt::AlignTop);
			QCOMPARE(resized->pos(), QPointF(8, 9));
			QDomDocument xml;
			const QString width = resized->toXml(xml).attribute(QStringLiteral("text_width"));

			Element::setEditFollowsMovedTerminals(true);
			const QDomElement before = embedded().xml().cloneNode(true).toElement();
			QVERIFY(embedded().setXml(document(symbol(10, 4, 2))));
			QETElementEditor::redrawPlacedElements(embedded(), before);
			QCOMPARE(text(element, "1")->pos(), QPointF(4, 0));
			QCOMPARE(resized->toXml(xml).attribute(QStringLiteral("text_width")), width);
			QCOMPARE(resized->pos(), QPointF(8, 9));
			QCOMPARE(resized->font().pointSize(), 4);
			delete element;
		}

			//The symbol is on a folio not opened yet too: its texts follow
			//there as on the open one. Folios without it are not built,
			//and none is when no terminal moved
		void folioNotOpenedYet_data()
		{
			QTest::addColumn<bool>("in_collection");
			QTest::newRow("saved into the project") << false;
			QTest::newRow("saved into the collection") << true;
		}

		void folioNotOpenedYet()
		{
			QFETCH(bool, in_collection);
			if (!QETProject::lazyFolios())
				QSKIP("every folio is built at opening");
			const QString path = m_collection.filePath(QStringLiteral("three.qet"));
			QVERIFY(writeThreeFolios(path));
			QETProject project(path);
			QCOMPARE(project.state(), QETProject::Ok);
			const QList<Diagram *> folios = project.folios();
			QCOMPARE(folios.size(), 3);
			project.buildFolioToShow(folios.at(0));
			QVERIFY(folios.at(0)->isLoaded());
			QCOMPARE(project.unloadedFolioCount(), 2);

			const ElementsLocation copy(QStringLiteral("embed://import/t.elmt"), &project);
			const ElementsLocation source(m_collection.filePath(QStringLiteral("t.elmt")));
			const auto save = [&](const QString &xml) {
				writeCollection(xml);
				QETElementEditor editor;
				editor.fromLocation(source);
				return editor.toLocation(in_collection ? source : copy);
			};
			ElementsLocation::setFindsAndEditsCollectionSource(in_collection);
			QETApp::registerProject(&project);
			const auto unregister = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
			Element::setEditFollowsMovedTerminals(true);
			QVERIFY(save(symbol(20, 6, 4)));
			QCOMPARE(project.unloadedFolioCount(), 2);
			QVERIFY(save(symbol(20, 8, 4)));
			QVERIFY(save(symbol(10, 4, 2)));
			QVERIFY(!folios.at(2)->isLoaded());
			project.buildFolioToShow(folios.at(1));
			for (Diagram *folio : {folios.at(0), folios.at(1)}) {
				QCOMPARE(folio->elements().size(), 1);
				Element *element = folio->elements().first();
				for (Terminal *terminal : element->terminals())
					QCOMPARE(qAbs(terminal->dockConductor().y() - 200), 10.0);
				QCOMPARE(text(element, "1")->pos(), QPointF(4, 0));
				QCOMPARE(text(element, "1")->font().pointSize(), 2);
			}
		}

			//Saved into the collection: the open project takes it over
			//only with the setting
		void savedIntoCollection()
		{
			writeCollection(definition(frame(20, 20, 5, 10), m_uuid, -4));
			Element *element = place(definition(frame(20, 20, 5, 10), m_uuid, -4));
			QVERIFY(element);
			const ElementsLocation source = element->location().collectionSource();
			QVERIFY(!source.isNull());

			writeCollection(definition(frame(30, 40, 15, 20), m_uuid, -2));
			QETElementEditor::redrawPlacedElements(source);
			QCOMPARE(m_diagram->project()->outdatedElements().size(), 1);
			QCOMPARE(element->size(), QSize(20, 20));

			ElementsLocation::setFindsAndEditsCollectionSource(true);
			QETElementEditor::redrawPlacedElements(source);
			QVERIFY(m_diagram->project()->outdatedElements().isEmpty());
			QCOMPARE(embedded().xml().attribute(QStringLiteral("width")), QStringLiteral("30"));
			QCOMPARE(element->size(), QSize(30, 40));
			QCOMPARE(element->hotspot(), QPoint(15, 20));
			delete element;
		}

			//A placed symbol keeps its own copy of the symbol's texts; the
			//command lays it out again as the symbol does, and undo puts
			//it back
		void resetSymbolTexts()
		{
			const QString xml = definition(frame(20, 20, 5, 10), m_uuid, -4).replace(
				QStringLiteral("<terminal "),
				QStringLiteral(R"(<dynamic_text x="-40" y="8" text_from="ElementInfo" Halignment="AlignRight" Valignment="AlignTop" text_width="30" font="Liberation Sans,8,-1,5,50,0,0,0,0,0,Regular" uuid="{5ef9ecf5-8bdb-5177-b974-84399b5c28e4}"><text/><info_name>label</info_name></dynamic_text><terminal )"));
			Element *element = place(xml);
			QVERIFY(element);
			QCOMPARE(element->dynamicTextItems().size(), 1);
			DynamicElementTextItem *text = element->dynamicTextItems().first();
			text->setPos(-40, -2);

			ResetSymbolTextsCommand command({element});
			QCOMPARE(command.count(), 1);
			command.redo();
			QCOMPARE(text->pos(), QPointF(-40, 8));
			command.undo();
			QCOMPARE(text->pos(), QPointF(-40, -2));
				//Already where the symbol places it: nothing to do
			command.redo();
			QCOMPARE(ResetSymbolTextsCommand({element}).count(), 0);
			delete element;
		}
};

QET_APP_TEST_MAIN(tst_editcollectionsource)
#include "tst_editcollectionsource.moc"
