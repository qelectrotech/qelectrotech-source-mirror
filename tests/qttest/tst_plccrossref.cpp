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
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "properties/elementdata.h"
#include "properties/xrefproperties.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "qetresult.h"
#include "undocommand/linkelementcommand.h"

#include <QDomDocument>
#include <QFile>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>

/**
	A PLC slave keeps where its master stands (%{plc_crossref}), written
	when they are linked. It follows the master when the master moves,
	when the folios are put in another order or one is removed, and when
	the project's "plc" cross reference formula changes; what it shows and
	what it keeps (and the lists read) stay the same.
*/
class tst_plccrossref : public QObject
{
	Q_OBJECT

		/// A PLC card (master), or a PLC point (slave) with a text
		/// showing %{plc_crossref}
	Element *symbol(Diagram *diagram, bool master, QPointF at)
	{
		const QString kind = master ? QStringLiteral("plc_card") : QStringLiteral("plc_point");
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/") + kind + QStringLiteral(".elmt"))) {
			QDomDocument definition;
			definition.setContent(QString(
				R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations><kindInformation name="type">plc</kindInformation></kindInformations>
<description><line x1="-20" y1="-30" x2="20" y2="-30"/>%5
<terminal x="0" y="30" orientation="s" uuid="%4"/></description></definition>)")
				.arg(master ? QStringLiteral("master") : QStringLiteral("slave"),
					 QUuid::createUuid().toString(), kind, QUuid::createUuid().toString(),
					 master ? QString()
							: QStringLiteral(R"(<dynamic_text x="10" y="0" z="1" text_from="CompositeText" uuid="%1"><text></text><composite_text>%{plc_crossref}</composite_text></dynamic_text>)")
								.arg(QUuid::createUuid().toString())));
			if (!collection->addElementDefinition(QStringLiteral("import"), kind,
												 definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/") + kind + QStringLiteral(".elmt"),
							 diagram->project()), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		return element;
	}

		/// A card A1 of two digital inputs on the first folio, a point
		/// linked to its first input on the second
	struct Linked
	{
		Element *card = nullptr;
		Element *point = nullptr;
	};
	Linked link(QETProject &project)
	{
		Diagram *folio = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		Linked linked{symbol(folio, true, {100, 100}), symbol(second, false, {400, 300})};
		if (!linked.card || !linked.point) return {};
		ElementData data = linked.card->elementData();
		auto plc = data.plcMasterData();
		for (int i = 0 ; i < 2 ; ++i) {
			ElementData::PlcIO io;
			io.type = ElementData::EntreeDigitale;
			io.address = QStringLiteral("I0.%1").arg(i);
			io.functionText = QStringLiteral("FUNCTION %1").arg(i + 1);
			plc.ios << io;
		}
		data.setPlcMasterData(plc);
		linked.card->setElementData(data);
		DiagramContext info = linked.card->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("A1"));
		linked.card->setElementInformations(info);
		auto *command = new LinkElementCommand(linked.point);
		command->setLink(linked.card);
		command->setGroupIndex(0);
		project.undoStack()->push(command);
		return linked;
	}

		/// What the point's %{plc_crossref} shows, once the queued
		/// refresh ran, and what it keeps
	static QString drawn(Element *point)
	{
		QCoreApplication::processEvents();
		const auto texts = point->dynamicTextItems();
		return texts.isEmpty() ? QString() : texts.first()->toPlainText();
	}
	static QString kept(Element *point)
	{
		return point->elementInformations().value(QStringLiteral("plc_crossref")).toString();
	}
	static QString cellOf(Element *element)
	{
		return element->diagram()->convertPosition(element->scenePos()).toString();
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void linkingShowsIt()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		QCOMPARE(drawn(linked.point), QStringLiteral("(1-A2)"));
		QCOMPARE(kept(linked.point), QStringLiteral("(1-A2)"));
	}

	void itFollowsAMove()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		linked.card->setPos(900, 500);
		const QString moved = QStringLiteral("(1-%1)").arg(cellOf(linked.card));
		QVERIFY(moved != QStringLiteral("(1-A2)"));
		QCOMPARE(drawn(linked.point), moved);
		QCOMPARE(kept(linked.point), moved);

		linked.card->setPos(100, 100);
		QCOMPARE(drawn(linked.point), QStringLiteral("(1-A2)"));
	}

	void itFollowsTheFolioOrder()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		project.diagramOrderChanged(0, 1);
		QCOMPARE(drawn(linked.point), QStringLiteral("(2-A2)"));
	}

	void itFollowsAFolioRemoved()
	{
		QETProject project;
		Diagram *first = project.addNewDiagram();
		const Linked linked = link(project);
		QVERIFY(linked.card);
		QCOMPARE(drawn(linked.point), QStringLiteral("(2-A2)"));
		project.removeDiagram(first);
		QCOMPARE(drawn(linked.point), QStringLiteral("(1-A2)"));
	}

	void itFollowsTheFormula()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		XRefProperties xrp = project.defaultXRefProperties(QStringLiteral("plc"));
		xrp.setSlaveLabel(QStringLiteral("/%f.%l%c"));
		project.setDefaultXRefProperties(QStringLiteral("plc"), xrp);
		QCOMPARE(drawn(linked.point), QStringLiteral("/1.A2"));
	}

		/// Wider columns put the card in another column
	void itFollowsTheGrid()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		linked.card->setPos(400, 100);
		const QString before = drawn(linked.point);
		linked.card->diagram()->border_and_titleblock.setColumnsWidth(120);
		const QString after = QStringLiteral("(1-%1)").arg(cellOf(linked.card));
		QVERIFY(after != before);
		QCOMPARE(drawn(linked.point), after);
	}

		/// A formula that gives nothing, saved and opened, then given
		/// back: the point follows again
	void anEmptyCrossRefStillFollows()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("empty.qet"));
		{
			QETProject project;
			const Linked linked = link(project);
			QVERIFY(linked.card);
			XRefProperties xrp = project.defaultXRefProperties(QStringLiteral("plc"));
			xrp.setSlaveLabel(QString());
			project.setDefaultXRefProperties(QStringLiteral("plc"), xrp);
			QCOMPARE(drawn(linked.point), QString());
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		again.loadFolios();
		Element *point = nullptr;
		for (Element *element : again.diagrams().value(1)->elements())
			if (element->linkType() == Element::Slave) point = element;
		QVERIFY(point);
		XRefProperties xrp = again.defaultXRefProperties(QStringLiteral("plc"));
		xrp.setSlaveLabel(QStringLiteral("/%f.%l%c"));
		again.setDefaultXRefProperties(QStringLiteral("plc"), xrp);
		QCOMPARE(drawn(point), QStringLiteral("/1.A2"));
	}

		/// A drag moves the master at every step: the point is written
		/// once, when it runs
	void aDragWritesOnce()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		QCoreApplication::processEvents();
		int writes = 0;
		connect(linked.point, &Element::elementInfoChange, this, [&writes]() {++writes;});
		for (int x = 110 ; x <= 900 ; x += 10)
			linked.card->setPos(x, 100);
		QCoreApplication::processEvents();
		QCOMPARE(writes, 1);
	}

		/// Unlinked, the point follows nothing any more
	void anUnlinkedPointFollowsNothing()
	{
		QETProject project;
		const Linked linked = link(project);
		QVERIFY(linked.card);
		auto *command = new LinkElementCommand(linked.point);
		command->unlinkAll();
		project.undoStack()->push(command);
		const QString before = kept(linked.point);
		linked.card->setPos(900, 500);
		QCoreApplication::processEvents();
		QCOMPARE(kept(linked.point), before);
	}

		/// A file saved with a cross reference from before the card moved
		/// (an older version) shows where the card is once opened
	void aStaleFileIsPutRight()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("stale.qet"));
		QString moved;
		{
			QETProject project;
			const Linked linked = link(project);
			QVERIFY(linked.card);
			linked.card->setPos(900, 500);
			moved = drawn(linked.point);
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QFile file(path);
		QVERIFY(file.open(QIODevice::ReadOnly));
		QString xml = QString::fromUtf8(file.readAll());
		file.close();
		QVERIFY(xml.contains(moved));
		xml.replace(moved, QStringLiteral("(1-A2)"));
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write(xml.toUtf8());
		file.close();

		QETProject again(path);
		again.loadFolios();
		Element *point = nullptr;
		for (Element *element : again.diagrams().value(1)->elements())
			if (element->linkType() == Element::Slave) point = element;
		QVERIFY(point);
		QCOMPARE(drawn(point), moved);
		QCOMPARE(kept(point), moved);
	}

		/// Saved and opened again: the same, and the project opens
		/// unmodified
	void savedAndOpened()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("plc.qet"));
		QString moved;
		{
			QETProject project;
			const Linked linked = link(project);
			QVERIFY(linked.card);
			linked.card->setPos(900, 500);
			moved = drawn(linked.point);
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		again.loadFolios();
		QCoreApplication::processEvents();
		QVERIFY(!again.projectWasModified());
		Element *point = nullptr;
		for (Element *element : again.diagrams().value(1)->elements())
			if (element->linkType() == Element::Slave) point = element;
		QVERIFY(point);
		QCOMPARE(drawn(point), moved);
	}
};

QET_APP_TEST_MAIN(tst_plccrossref)
#include "tst_plccrossref.moc"
