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
#include "bomexport.h"
#include "cable/cable.h"
#include "cable/cablepart.h"
#include "cable/editcablecommand.h"
#include "cablelist/cablelistrows.h"
#include "cablelist/cabletypelist.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "conductorautonumerotation.h"
#include "conductorproperties.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramcontent.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "qetapptest.h"
#include "qetproject.h"
#include "SearchAndReplace/searchandreplaceworker.h"
#include "scripting/qetscriptapi.h"
#include "utils/conductorcreator.h"

#include <QDomDocument>
#include <QSqlQuery>
#include <QtTest>

/**
	qet_cables: the project's cables, one row each, read from the cables
	themselves. A cable's plant and location are its own, else those of
	the first folio it is drawn on; structure_id composes them with its
	designation like a device's. Also the rows of the cable list
	(Lists > cable list): where each cable starts and ends.
*/
class tst_cablelist : public QObject
{
	Q_OBJECT

	static void setPlace(Diagram *diagram, const QString &plant, const QString &location)
	{
		auto block = diagram->border_and_titleblock.exportTitleBlock();
		block.plant = plant;
		block.locmach = location;
		diagram->border_and_titleblock.importTitleBlock(block);
	}

	static QUuid drawOn(Cable *cable, Diagram *diagram)
	{
		CablePartData part;
		part.uuid = QUuid::createUuid();
		part.diagram = diagram->uuid();
		part.p1 = QPointF(100, 100);
		part.p2 = QPointF(100, 200);
		cable->addPart(part);
		return part.uuid;
	}

	/// A symbol with two terminals, top and bottom, of the given link type
	static Element *symbol(Diagram *diagram, const QString &link_type, const QString &label,
						   const QPointF &pos)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		const QString name = QStringLiteral("test_") + link_type;
		if (!collection->exist(QStringLiteral("import/%1.elmt").arg(name))) {
			QDomDocument definition;
			definition.setContent(
				QString(R"(<definition type="element" link_type="%1" uuid="%2" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"/><terminal x="0" y="20" orientation="s" uuid="%4"/>
</description></definition>)")
					.arg(link_type, QUuid::createUuid().toString(),
						 QUuid::createUuid().toString(), QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), name,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name),
							 diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		DiagramContext info = element->elementInformations();
		info.addValue(QETInformation::ELMT_LABEL, label);
		element->setElementInformations(info);
		return element;
	}

	static Terminal *terminalAt(Element *element, bool bottom)
	{
		const QList<Terminal *> terminals = element->terminals();
		Terminal *found = terminals.value(0);
		for (Terminal *t : terminals)
			if ((t->scenePos().y() > found->scenePos().y()) == bottom && t != found)
				found = t;
		return found;
	}

	static Cable *cable(QETProject &project, const QString &designation)
	{
		auto *cable = new Cable(&project);
		cable->setDesignation(designation);
		project.addCable(cable);
		return cable;
	}

  private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }

	void oneRowPerCore()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		setPlace(folio, QStringLiteral("FACTORY"), QStringLiteral("CP1"));
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(3);
		const QUuid part = drawOn(w1, folio);
		CableCore free;
		free.core = 2;
		free.part = part;
		w1->setCore(free);
		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT structure_id, position, core, wire_number FROM qet_cable_cores"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList rows;
		while (query.next())
			rows << query.value(0).toString() + QLatin1Char('|') + query.value(1).toString()
					+ QLatin1Char('|') + query.value(2).toString() + QLatin1Char('|')
					+ query.value(3).toString();
		QCOMPARE(rows, QStringList({QStringLiteral("=FACTORY+CP1-W1|0|1|"),
									QStringLiteral("=FACTORY+CP1-W1|1|2|"),
									QStringLiteral("=FACTORY+CP1-W1|2|3|")}));
	}

	void coreNamesCanBeLeftOffTheDrawing()
	{
		QETProject project;
		Cable *w1 = cable(project, QStringLiteral("W1"));
		QVERIFY(w1->properties().show_core_names);      //as ever, unless asked
		QDomDocument document;
		QVERIFY(!w1->toXml(document).hasAttribute(QStringLiteral("show_core_names")));

		CableProperties properties = w1->properties();
		properties.show_core_names = false;
		w1->setProperties(properties);
		const QDomElement saved = w1->toXml(document);
		QCOMPARE(saved.attribute(QStringLiteral("show_core_names")), QStringLiteral("0"));
		Cable copy(&project);
		copy.fromXml(saved);
		QVERIFY(!copy.properties().show_core_names);
	}

		//Without the names the cable takes the room of its line and its own
		//texts, not all the way to the corner of the folio
	void aCableWithoutCoreNamesStaysWhereItIs()
	{
		QETProject project(QFINDTESTDATA("fixtures/cable_core_names.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		int parts = 0;
		for (Diagram *folio : project.diagrams()) {
			for (QGraphicsItem *item : folio->items()) {
				auto *part = qgraphicsitem_cast<CablePart *>(item);
				if (!part || !part->cable() || part->cable()->usedCores().isEmpty()) continue;
				++parts;
				for (const bool named : {true, false}) {
					CableProperties properties = part->cable()->properties();
					properties.show_core_names = named;
					part->cable()->setProperties(properties);
					QVERIFY(part->boundingRect().top() > 50);
				}
					//Upright and without a text of its own, the slashes
					//reach out furthest: a click on them is the cable's
				CableProperties bare;
				part->cable()->setProperties(bare);
				CableProperties unnamed = part->cable()->properties();
				unnamed.show_core_names = false;
				part->cable()->setProperties(unnamed);
				part->setLine({300, 200}, {300, 400});
				const QRectF box = part->boundingRect();
				const QRectF grab = part->shape().boundingRect();
				QVERIFY2(box.contains(grab), qPrintable(
					QStringLiteral("%1 < %2").arg(grab.left()).arg(box.left())));
			}
		}
		QVERIFY(parts > 0);
	}

	void oneRowPerCable()
	{
		QETProject project;
		Diagram *first = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		setPlace(first, QStringLiteral("FACTORY"), QStringLiteral("CP1"));
		setPlace(second, QStringLiteral("FACTORY"), QStringLiteral("CP2"));

			//Drawn on both folios: in the place of the first; two cores
			//drawn, one of them on a wire
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setType(QStringLiteral("CONTROL 6C+E"));
		w1->setCoreCount(7);
		drawOn(w1, second);
		const QUuid part = drawOn(w1, first);
		CableCore wired;
		wired.core = 0;
		wired.part = part;
		wired.conductor = QUuid::createUuid();
		w1->setCore(wired);
		CableCore free;
		free.core = 6;
		free.part = part;
		w1->setCore(free);
			//Its own place, drawn nowhere
		Cable *w2 = cable(project, QStringLiteral("W2"));
		w2->setInstallation(QStringLiteral("SILO"));
		w2->setLocation(QStringLiteral("P1"));
		w2->setCoreCount(3);
			//Drawn on the second folio only
		drawOn(cable(project, QStringLiteral("W3")), second);

		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT structure_id, designation, type, cores, drawn_cores, wired_cores, "
			"folios, folio_number, cable_uuid FROM qet_cables"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList rows;
		QString w1_uuid;
		while (query.next()) {
			QStringList row;
			for (int i = 0 ; i < 8 ; ++i) row << query.value(i).toString();
			rows << row.join(QLatin1Char('|'));
			if (query.value(1).toString() == QLatin1String("W1"))
				w1_uuid = query.value(8).toString();
		}
		QCOMPARE(rows, QStringList({
			QStringLiteral("=FACTORY+CP1-W1|W1|CONTROL 6C+E|7|2|1|2|1"),
			QStringLiteral("=FACTORY+CP2-W3|W3||0|0|0|1|2"),
			QStringLiteral("=SILO+P1-W2|W2||3|0|0|0|")}));
		QCOMPARE(w1_uuid, w1->uuid().toString());
	}

		//Item C7 of #1878: a cable's id takes the == and ++ of the folio it
		//is first drawn on, as its plant and location do; its cores too
	void aCableTakesTheHigherLevelsOfItsFirstFolio()
	{
		QETProject project;
		Diagram *first = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		setPlace(first, QStringLiteral("FACTORY"), QStringLiteral("CP1"));
		setPlace(second, QStringLiteral("FACTORY"), QStringLiteral("CP2"));
		auto block = first->border_and_titleblock.exportTitleBlock();
		block.higher_plant = QStringLiteral("==A1");
		block.higher_location = QStringLiteral("S1");
		first->border_and_titleblock.importTitleBlock(block);

		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		drawOn(w1, second);
		drawOn(w1, first);
			//Its own plant: the folio's == still goes above it
		Cable *w2 = cable(project, QStringLiteral("W2"));
		w2->setInstallation(QStringLiteral("SILO"));
		drawOn(w2, first);
			//Drawn on a folio without them, or nowhere: as before
		drawOn(cable(project, QStringLiteral("W3")), second);
		Cable *w4 = cable(project, QStringLiteral("W4"));
		w4->setInstallation(QStringLiteral("SILO"));

		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT structure_id FROM qet_cables"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList ids;
		while (query.next()) ids << query.value(0).toString();
		ids.sort();
		QCOMPARE(ids, QStringList({QStringLiteral("==A1=FACTORY++S1+CP1-W1"),
								   QStringLiteral("==A1=SILO++S1+CP1-W2"),
								   QStringLiteral("=FACTORY+CP2-W3"),
								   QStringLiteral("=SILO-W4")}));
		query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT structure_id FROM qet_cable_cores WHERE designation = 'W1'"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QVERIFY(query.next());
		QCOMPARE(query.value(0).toString(), QStringLiteral("==A1=FACTORY++S1+CP1-W1"));
	}

		//A cable whose cores land on the terminals of one strip ends at the
		//strip, not at its first two terminals
	void coresOnOneStripAreOneEnd()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("-W1"));
		w1->setCoreCount(2);
		Element *x1_1 = symbol(folio, QStringLiteral("terminal"), QStringLiteral("-X1:1"), {100, 100});
		Element *x1_2 = symbol(folio, QStringLiteral("terminal"), QStringLiteral("-X1:2"), {140, 100});
		Element *motor = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), {120, 300});
		QVERIFY(x1_1 && x1_2 && motor);
		for (Element *terminal : {x1_1, x1_2}) {
			auto *core = new Conductor(terminalAt(terminal, true), terminalAt(motor, false));
			folio->addItem(core);
			ConductorProperties properties = core->properties();
			properties.m_cable_uuid = w1->uuid();
			core->setProperties(properties);
		}
		const auto rows = CableList::rows(&project);
		QCOMPARE(rows.size(), 1);
		QCOMPARE(rows.first().value(QStringLiteral("bmk_start")), QStringLiteral("-X1"));
		QCOMPARE(rows.first().value(QStringLiteral("bmk_end")), QStringLiteral("-M1"));
	}

		//A cable's manufacturer and part number: kept by the file, read by
		//qet_cables, and counted by the grouped parts list like a part
	void partNumberIsKeptAndCounted()
	{
		QETProject project;
		project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		CableProperties properties = w1->properties();
		properties.manufacturer = QStringLiteral("Maker A");
		properties.manufacturer_reference = QStringLiteral("CAB-0001");
		w1->setProperties(properties);
		w1->setType(QStringLiteral("INSTRUMENT 12PR"));
		cable(project, QStringLiteral("W2"))->setManufacturerReference(QStringLiteral("CAB-0001"));
		cable(project, QStringLiteral("W3"));

		QDomDocument document;
		Cable copy(&project);
		copy.fromXml(w1->toXml(document));
		QCOMPARE(copy.manufacturer(), QStringLiteral("Maker A"));
		QCOMPARE(copy.manufacturerReference(), QStringLiteral("CAB-0001"));
		QCOMPARE(copy.properties(), w1->properties());

		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT designation, manufacturer, article FROM qet_cables"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList rows;
		while (query.next())
			rows << query.value(0).toString() + "|" + query.value(1).toString()
					+ "|" + query.value(2).toString();
		QCOMPARE(rows, QStringList({QStringLiteral("W1|Maker A|CAB-0001"),
									QStringLiteral("W2||CAB-0001"),
									QStringLiteral("W3||")}));

		BomExport::GroupedOptions options;
		options.numbering = false;
		query = project.dataBase()->newQuery(BomExport::groupedQuery(options), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		rows.clear();
		while (query.next()) {
			QStringList row;
			for (int i = 0 ; i < 5 ; ++i) row << query.value(i).toString();
			rows << row.join(QLatin1Char('|'));
		}
			//W2 says nothing of its maker, so it is not merged with W1
		QCOMPARE(rows, QStringList({QStringLiteral("1|W2|CAB-0001|W2|"),
									QStringLiteral("1|INSTRUMENT 12PR|CAB-0001|W1|Maker A")}));
	}

		//The cross-section of a cable is that of the wires which are its
		//cores, as long as they are: a wire's own stays its own, and a
		//project without any is saved as before
	void crossSectionIsThatOfTheCores()
	{
		QTemporaryDir dir;
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(2);
		const QUuid part = drawOn(w1, folio);
		QList<Conductor *> wires;
		for (int x : {100, 200}) {
			Element *top = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K%1").arg(x), QPointF(x, 100));
			Element *bottom = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M%1").arg(x), QPointF(x, 300));
			QVERIFY(top && bottom);
			wires << new Conductor(terminalAt(top, true), terminalAt(bottom, false));
			folio->addItem(wires.last());
		}
		Element *lamp = symbol(folio, QStringLiteral("simple"), QStringLiteral("-H1"), QPointF(300, 100));
		QVERIFY(lamp);
		ConductorProperties own = wires.at(1)->properties();
		own.m_wire_section = QStringLiteral("4");
		wires.at(1)->setProperties(own);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = wires.at(0)->uuid();
		w1->setCore(core);
		const auto section = [&wires](int i) {return wires.at(i)->properties().m_wire_section;};
		QVERIFY(!wires.at(0)->properties().m_cable_uuid.isNull());
		QCOMPARE(section(0), QString());
		const QString without = project.toXml().toString();
		QVERIFY(!without.contains(QStringLiteral("cross_section")) && !without.contains(QStringLiteral("section_from_cable")));

		CableProperties after = w1->properties();
		after.cross_section = QStringLiteral("1.5 mm²");
		project.undoStack()->push(new ChangeCablePropertiesCommand(w1, w1->properties(), after));
		QCOMPARE(section(0), QStringLiteral("1.5 mm²"));
		QCOMPARE(section(1), QStringLiteral("4"));
			//A new wire of the potential is no core of the cable
		for (int i : {0, 1}) {
			Terminal *end = terminalAt(lamp, i);
			ConductorCreator(folio, {wires.at(i)->terminal1, end});
			QCOMPARE(end->conductors().size(), 1);
			QCOMPARE(end->conductors().first()->properties().m_wire_section, i ? QStringLiteral("4") : QString());
			project.undoStack()->undo();
			QVERIFY(end->conductors().isEmpty());
		}

		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT c.cross_section, k.position, k.section FROM qet_cables c "
			"JOIN qet_cable_cores k ON k.cable_uuid = c.cable_uuid ORDER BY k.position"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QVERIFY(query.next());
		QCOMPARE(query.value(0).toString(), QStringLiteral("1.5 mm²"));
		QCOMPARE(query.value(2).toString(), QStringLiteral("1.5 mm²"));
		QVERIFY(!CableList::defaultKeys().contains(QStringLiteral("cross_section")));
		QCOMPARE(CableList::rows(&project).first().value(QStringLiteral("cross_section")), QStringLiteral("1.5 mm²"));

		project.undoStack()->undo();
		QCOMPARE(section(0), QString());
		QCOMPARE(project.toXml().toString(), without);
		project.undoStack()->redo();
		QCOMPARE(section(0), QStringLiteral("1.5 mm²"));

			//Opened again, the wire still knows whose section it is
		QFile file(dir.filePath(QStringLiteral("cable.qet")));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(project.toXml().toByteArray());
		file.close();
		QETProject again(file.fileName());
		QCOMPARE(again.state(), QETProject::Ok);
		QStringList sections;
		const auto read = [&]() {
			sections.clear();
			for (Conductor *wire : again.diagrams().first()->conductors()) sections << wire->properties().m_wire_section;
			sections.sort();
			return sections;
		};
		QCOMPARE(read(), QStringList({QStringLiteral("1.5 mm²"), QStringLiteral("4")}));
		QCOMPARE(again.cables().size(), 1);
		again.cables().first()->setCrossSection(QString());
		QCOMPARE(read(), QStringList({QString(), QStringLiteral("4")}));

			//No core of it any more
		w1->removeCore(0);
		QCOMPARE(section(0), QString());
		QVERIFY(wires.at(0)->properties().m_cable_uuid.isNull());
		QVERIFY(!wires.at(0)->properties().m_section_from_cable);
	}

		//The section a cable gives its cores is no value of the potential
		//they are on: a wire drawn there takes it neither from two cores
		//which differ in their slot (applyForEqualAttributes) nor from one
		//core alone (the whole properties of the potential), and the file
		//does not keep it on that wire
	void aNewWireTakesNoSectionFromACore()
	{
		const QString given = QStringLiteral("1.5 mm²");
		for (int count : {2, 1}) {
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			Cable *w1 = cable(project, QStringLiteral("W1"));
			w1->setCoreCount(2);
			const QUuid part = drawOn(w1, folio);
			Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
			Element *h1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-H1"), QPointF(400, 100));
			QVERIFY(k1 && h1);
			QList<Conductor *> cores;
			for (int i = 0 ; i < count ; ++i) {
				Element *m = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M%1").arg(i + 1),
									QPointF(100 + 100 * i, 300));
				QVERIFY(m);
				cores << new Conductor(terminalAt(k1, true), terminalAt(m, false));
				folio->addItem(cores.last());
				CableCore core;
				core.core = i;
				core.part = part;
				core.conductor = cores.last()->uuid();
				w1->setCore(core);
			}
			w1->setCrossSection(given);
			for (Conductor *core : cores) {
				QCOMPARE(core->properties().m_wire_section, given);
				QVERIFY(core->properties().m_section_from_cable);
			}
			if (count == 2)
				QVERIFY(!(cores.at(0)->properties() == cores.at(1)->properties()));

			auto *drawn = new Conductor(terminalAt(k1, true), terminalAt(h1, false));
			folio->addItem(drawn);
			ConductorAutoNumerotation(drawn, folio, nullptr).numerate();
			QCOMPARE(drawn->properties().m_wire_section, QString());
			QVERIFY(!drawn->properties().m_section_from_cable);

			QString saved = QStringLiteral("missing");
			const QDomNodeList wires = project.toXml().elementsByTagName(QStringLiteral("conductor"));
			for (int i = 0 ; i < wires.size() ; ++i) {
				const QDomElement wire = wires.at(i).toElement();
				if (QUuid(wire.attribute(QStringLiteral("uuid"))) == drawn->uuid())
					saved = wire.attribute(QStringLiteral("conductor_section"));
			}
			QCOMPARE(saved, QString());
				//The cores keep theirs
			for (Conductor *core : cores)
				QCOMPARE(core->properties().m_wire_section, given);
		}
	}

		//applyForEqualAttributes reads a section a cable gave as no
		//section of the wire's own, and leaves a core's own alone
	void equalAttributesLeaveTheCableSection()
	{
		ConductorProperties core_1;
		core_1.m_cable_uuid = QUuid::createUuid();
		core_1.m_cable_slot = 0;
		core_1.m_wire_section = QStringLiteral("1.5");
		core_1.m_section_from_cable = true;
		ConductorProperties core_2 = core_1;
		core_2.m_cable_slot = 1;

		ConductorProperties wire;
		wire.m_wire_section = QStringLiteral("4");
		for (const QList<ConductorProperties> &list : {QList<ConductorProperties>{core_1},
													   QList<ConductorProperties>{core_1, core_2}}) {
			ConductorProperties result = wire;
			result.applyForEqualAttributes(list);
			QCOMPARE(result.m_wire_section, QString());
			QVERIFY(!result.m_section_from_cable);
		}

			//A wire's own section still spreads, but never onto a core
		ConductorProperties own;
		own.m_wire_section = QStringLiteral("2.5");
		ConductorProperties result = wire;
		result.applyForEqualAttributes({own, own});
		QCOMPARE(result.m_wire_section, QStringLiteral("2.5"));
		result = core_1;
		result.applyForEqualAttributes({own, own});
		QCOMPARE(result.m_wire_section, QStringLiteral("1.5"));
		QVERIFY(result.m_section_from_cable);
		result = core_1;
		result.applyForEqualAttributes({own});
		QCOMPARE(result.m_wire_section, QStringLiteral("1.5"));
	}

		//A core shows the section its cable gives, which is changed on
		//the cable: a script and Search & Replace leave it, and say so,
		//rather than write a value the next pass over the cables takes
		//away again. Any other wire takes what they write.
	void aCoreSectionIsChangedOnItsCable()
	{
		const QString given = QStringLiteral("1.5 mm²");
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		QList<Conductor *> wires;
		for (int x : {100, 200}) {
			Element *top = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K%1").arg(x), QPointF(x, 100));
			Element *bottom = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M%1").arg(x), QPointF(x, 300));
			QVERIFY(top && bottom);
			wires << new Conductor(terminalAt(top, true), terminalAt(bottom, false));
			folio->addItem(wires.last());
		}
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = wires.at(0)->uuid();
		w1->setCore(core);
		w1->setCrossSection(given);
		QCOMPARE(wires.at(0)->properties().m_wire_section, given);

		ConductorProperties change = SearchAndReplaceWorker::invalidConductorProperties();
		change.m_wire_section = QStringLiteral("6");
		QCOMPARE(SearchAndReplaceWorker::applyChange(wires.at(0)->properties(), change).m_wire_section, given);
		QCOMPARE(SearchAndReplaceWorker::applyChange(wires.at(1)->properties(), change).m_wire_section,
				 QStringLiteral("6"));

		QetScriptApi api(&project);
		const int index = int(project.folios().indexOf(folio));
		QVERIFY(!api.setConductorPropertyByUuid(index, wires.at(0)->uuid().toString(),
												QStringLiteral("conductor_section"), QStringLiteral("6")));
		QCOMPARE(wires.at(0)->properties().m_wire_section, given);
		QVERIFY(api.setConductorPropertyByUuid(index, wires.at(0)->uuid().toString(),
											   QStringLiteral("conductor_section"), given));
		QVERIFY(api.setConductorPropertyByUuid(index, wires.at(1)->uuid().toString(),
											   QStringLiteral("conductor_section"), QStringLiteral("6")));
		QCOMPARE(wires.at(1)->properties().m_wire_section, QStringLiteral("6"));
	}

		//A script's edit spreads over the potential without moving a
		//cable's section from its core to another wire or the other way
		//round, and the continuity check does not take the section a
		//core shows for a disagreement of the potential
	void aScriptKeepsTheCableSectionOnItsCore()
	{
		const QString given = QStringLiteral("1.5 mm²");
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
		Element *m1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), QPointF(100, 300));
		Element *h1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-H1"), QPointF(300, 100));
		QVERIFY(k1 && m1 && h1);
		auto *core_wire = new Conductor(terminalAt(k1, true), terminalAt(m1, false));
		folio->addItem(core_wire);
		auto *plain = new Conductor(terminalAt(k1, true), terminalAt(h1, false));
		folio->addItem(plain);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = core_wire->uuid();
		w1->setCore(core);
		w1->setCrossSection(given);
		QCOMPARE(core_wire->properties().m_wire_section, given);
		QCOMPARE(plain->properties().m_wire_section, QString());

		QetScriptApi api(&project);
		const int index = int(project.folios().indexOf(folio));
		const auto sectionMismatch = [&]() {
			for (const QVariant &finding : api.checkContinuity(index)) {
				const QVariantMap map = finding.toMap();
				if (map.value(QStringLiteral("kind")) == QStringLiteral("potential_mismatch")
						&& map.value(QStringLiteral("property")) == QStringLiteral("conductor_section"))
					return true;
			}
			return false;
		};
		QVERIFY(!sectionMismatch());

		QVERIFY(api.setConductorPropertyByUuid(index, plain->uuid().toString(),
											   QStringLiteral("conductor_section"), QStringLiteral("6")));
		QCOMPARE(plain->properties().m_wire_section, QStringLiteral("6"));
		QCOMPARE(core_wire->properties().m_wire_section, given);
		QVERIFY(core_wire->properties().m_section_from_cable);

		QVERIFY(api.setConductorPropertyByUuid(index, core_wire->uuid().toString(),
											   QStringLiteral("num"), QStringLiteral("12")));
		QCOMPARE(plain->properties().text, QStringLiteral("12"));
		QVERIFY(plain->properties().m_wire_section != given);
		QVERIFY(!plain->properties().m_section_from_cable);
		QCOMPARE(core_wire->properties().m_wire_section, given);
	}

		//An edit of one wire reaching the others of its potential: each
		//keeps its own cable, and a section of its own where the edit
		//came from a core, which has none to give
	void anEditOfThePotentialLeavesTheCablesAlone()
	{
		const QString given = QStringLiteral("1.5 mm²");
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
		Element *m1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), QPointF(100, 300));
		Element *h1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-H1"), QPointF(300, 100));
		QVERIFY(k1 && m1 && h1);
		auto *core_wire = new Conductor(terminalAt(k1, true), terminalAt(m1, false));
		folio->addItem(core_wire);
		auto *plain = new Conductor(terminalAt(k1, true), terminalAt(h1, false));
		folio->addItem(plain);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = core_wire->uuid();
		w1->setCore(core);
			//The core has a section of its own under its cable's
		ConductorProperties properties = core_wire->properties();
		properties.m_wire_section = QStringLiteral("6");
		core_wire->setProperties(properties);
		w1->setCrossSection(given);
		QCOMPARE(core_wire->properties().m_section_under_cable, QStringLiteral("6"));
		properties = plain->properties();
		properties.m_wire_section = QStringLiteral("4");
		plain->setProperties(properties);
		const ConductorProperties core_before = core_wire->properties();

		const auto plainKeptItsOwn = [&]() {
			return plain->properties().m_wire_section == QStringLiteral("4")
					&& !plain->properties().m_section_from_cable
					&& plain->properties().m_cable_uuid.isNull();
		};
		const auto coreKeptItsCable = [&]() {
			const ConductorProperties now = core_wire->properties();
			return now.m_cable == core_before.m_cable
					&& now.m_cable_uuid == w1->uuid()
					&& now.m_cable_slot == core_before.m_cable_slot
					&& now.m_wire_section == given && now.m_section_from_cable
					&& now.m_section_under_cable == QStringLiteral("6");
		};

			//By script, from the core and from the other wire
		QetScriptApi api(&project);
		const int index = int(project.folios().indexOf(folio));
		QVERIFY(api.setConductorPropertyByUuid(index, core_wire->uuid().toString(),
											   QStringLiteral("num"), QStringLiteral("12")));
		QCOMPARE(plain->properties().text, QStringLiteral("12"));
		QVERIFY(plainKeptItsOwn());
		QVERIFY(coreKeptItsCable());
		QVERIFY(api.setConductorPropertyByUuid(index, plain->uuid().toString(),
											   QStringLiteral("num"), QStringLiteral("13")));
		QCOMPARE(core_wire->properties().text, QStringLiteral("13"));
		QVERIFY(plainKeptItsOwn());
		QVERIFY(coreKeptItsCable());

			//From the core to the whole potential, both ways of it
		for (const bool only_text : {true, false}) {
			properties = core_wire->properties();
			properties.text = only_text ? QStringLiteral("14") : QStringLiteral("15");
			core_wire->setPropertyToPotential(properties, only_text);
			QCOMPARE(plain->properties().text, properties.text);
			QVERIFY(plainKeptItsOwn());
			QVERIFY(coreKeptItsCable());
		}

			//A section typed on a wire of no cable still goes to the others
		Element *h2 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-H2"), QPointF(500, 100));
		QVERIFY(h2);
		auto *third = new Conductor(terminalAt(k1, true), terminalAt(h2, false));
		folio->addItem(third);
		QVERIFY(api.setConductorPropertyByUuid(index, plain->uuid().toString(),
											   QStringLiteral("conductor_section"), QStringLiteral("10")));
		QCOMPARE(third->properties().m_wire_section, QStringLiteral("10"));
		QVERIFY(coreKeptItsCable());
	}

		//A core holding a section of its own, from before its cable gave
		//one, shows it again when the cable's goes: undoing the cable's
		//section gives back what was there
	void undoingTheCableSectionGivesBackTheCoreOwn()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
		Element *m1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), QPointF(100, 300));
		QVERIFY(k1 && m1);
		auto *wire = new Conductor(terminalAt(k1, true), terminalAt(m1, false));
		folio->addItem(wire);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = wire->uuid();
		w1->setCore(core);
		ConductorProperties own = wire->properties();
		own.m_wire_section = QStringLiteral("6");
		wire->setProperties(own);

		CableProperties after = w1->properties();
		after.cross_section = QStringLiteral("1.5 mm²");
		project.undoStack()->push(new ChangeCablePropertiesCommand(w1, w1->properties(), after));
		QCOMPARE(wire->properties().m_wire_section, QStringLiteral("1.5 mm²"));
		project.undoStack()->undo();
		QCOMPARE(wire->properties().m_wire_section, QStringLiteral("6"));
		QVERIFY(!wire->properties().m_section_from_cable);
		project.undoStack()->redo();
		QCOMPARE(wire->properties().m_wire_section, QStringLiteral("1.5 mm²"));
		project.undoStack()->undo();
		QCOMPARE(wire->properties().m_wire_section, QStringLiteral("6"));
	}

		//A wire number written with %ws follows the section the cable
		//gives its core, and loses it again with it
	void aWireNumberShowsTheCableSection()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
		Element *m1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), QPointF(100, 300));
		QVERIFY(k1 && m1);
		auto *wire = new Conductor(terminalAt(k1, true), terminalAt(m1, false));
		folio->addItem(wire);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = wire->uuid();
		w1->setCore(core);
		ConductorProperties numbered = wire->properties();
		numbered.m_formula = QStringLiteral("N-%ws");
		wire->setProperties(numbered);
		QCOMPARE(wire->properties().text, QStringLiteral("N-"));

		w1->setCrossSection(QStringLiteral("2,5"));
		QCOMPARE(wire->properties().text, QStringLiteral("N-2,5"));
		QCOMPARE(wire->textItem()->toPlainText(), QStringLiteral("N-2,5"));
		w1->setCrossSection(QString());
		QCOMPARE(wire->properties().text, QStringLiteral("N-"));
	}

		//A frozen wire number stays as it is when the cable gives its
		//core a section
	void aFrozenWireNumberStays()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
		Element *m1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), QPointF(100, 300));
		QVERIFY(k1 && m1);
		auto *wire = new Conductor(terminalAt(k1, true), terminalAt(m1, false));
		folio->addItem(wire);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = wire->uuid();
		w1->setCore(core);
		ConductorProperties numbered = wire->properties();
		numbered.m_formula = QStringLiteral("N-%ws");
		wire->setProperties(numbered);
		wire->setFreezeLabel(true);
		QCOMPARE(wire->properties().text, QStringLiteral("N-"));

		w1->setCrossSection(QStringLiteral("2,5"));
		QCOMPARE(wire->properties().m_wire_section, QStringLiteral("2,5"));
		QCOMPARE(wire->properties().text, QStringLiteral("N-"));
		QCOMPARE(wire->textItem()->toPlainText(), QStringLiteral("N-"));
	}

		//Deleting a symbol joins the wires it held: the wire made from a
		//core's properties is no core, and shows no section of its cable
	void aJoinedWireTakesNoCableSection()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
		Element *m1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), QPointF(200, 300));
		Element *h1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-H1"), QPointF(300, 100));
		QVERIFY(k1 && m1 && h1);
		auto *core_wire = new Conductor(terminalAt(k1, true), terminalAt(m1, false));
		folio->addItem(core_wire);
		auto *plain = new Conductor(terminalAt(h1, true), terminalAt(m1, false));
		folio->addItem(plain);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = core_wire->uuid();
		w1->setCore(core);
		w1->setCrossSection(QStringLiteral("1.5 mm²"));
		QVERIFY(core_wire->properties().m_section_from_cable);

		for (QGraphicsItem *item : folio->items())
			item->setSelected(item == m1);
		project.undoStack()->push(new DeleteQGraphicsItemCommand(folio, DiagramContent(folio, true)));
		const QList<Conductor *> joined = terminalAt(k1, true)->conductors();
		QCOMPARE(joined.size(), 1);
		QVERIFY(joined.first() != core_wire);
		QCOMPARE(joined.first()->properties().m_wire_section, QString());
		QVERIFY(!joined.first()->properties().m_section_from_cable);
	}

		//The section a core held of its own under its cable's is kept by
		//the file, and comes back when the cable's goes after reopening;
		//a project with none is saved as before
	void theOwnSectionUnderTheCableIsSaved()
	{
		QTemporaryDir dir;
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		w1->setCoreCount(1);
		const QUuid part = drawOn(w1, folio);
		Element *k1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-K1"), QPointF(100, 100));
		Element *m1 = symbol(folio, QStringLiteral("simple"), QStringLiteral("-M1"), QPointF(100, 300));
		QVERIFY(k1 && m1);
		auto *wire = new Conductor(terminalAt(k1, true), terminalAt(m1, false));
		folio->addItem(wire);
		CableCore core;
		core.core = 0;
		core.part = part;
		core.conductor = wire->uuid();
		w1->setCore(core);
		w1->setCrossSection(QStringLiteral("1.5 mm²"));
		QVERIFY(!project.toXml().toString().contains(QStringLiteral("section_under_cable")));
		w1->setCrossSection(QString());
		ConductorProperties own = wire->properties();
		own.m_wire_section = QStringLiteral("6");
		wire->setProperties(own);
		w1->setCrossSection(QStringLiteral("1.5 mm²"));
		QCOMPARE(wire->properties().m_wire_section, QStringLiteral("1.5 mm²"));

		QFile file(dir.filePath(QStringLiteral("under.qet")));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(project.toXml().toByteArray());
		file.close();
		QETProject again(file.fileName());
		QCOMPARE(again.state(), QETProject::Ok);
		QCOMPARE(again.cables().size(), 1);
		Conductor *reopened = nullptr;
		for (Diagram *d : again.diagrams())
			for (Conductor *c : d->conductors())
				if (c->uuid() == wire->uuid()) reopened = c;
		QVERIFY(reopened);
		QCOMPARE(reopened->properties().m_wire_section, QStringLiteral("1.5 mm²"));
		again.cables().first()->setCrossSection(QString());
		QCOMPARE(reopened->properties().m_wire_section, QStringLiteral("6"));
		QVERIFY(!reopened->properties().m_section_from_cable);
	}

		//A cable's comment (#2002): kept by the file only when there is
		//one, read by qet_cables, offered by the cable list but left off
	void commentIsKeptAndListed()
	{
		QETProject project;
		project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		CableProperties properties = w1->properties();
		properties.comment = QStringLiteral("Laid in the floor duct");
		w1->setProperties(properties);
		Cable *w2 = cable(project, QStringLiteral("W2"));

		QDomDocument document;
		QCOMPARE(w1->toXml(document).attribute(QStringLiteral("comment")),
				 QStringLiteral("Laid in the floor duct"));
		QVERIFY(!w2->toXml(document).hasAttribute(QStringLiteral("comment")));
		Cable copy(&project);
		copy.fromXml(w1->toXml(document));
		QCOMPARE(copy.comment(), QStringLiteral("Laid in the floor duct"));
		QCOMPARE(copy.properties(), w1->properties());

		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT designation, comment FROM qet_cables"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList rows;
		while (query.next())
			rows << query.value(0).toString() + "|" + query.value(1).toString();
		QCOMPARE(rows, QStringList({QStringLiteral("W1|Laid in the floor duct"),
									QStringLiteral("W2|")}));

		QVERIFY(!CableList::defaultKeys().contains(QStringLiteral("comment")));
		bool offered = false;
		for (const CableList::Column &column : CableList::allColumns())
			offered = offered || column.key == QStringLiteral("comment");
		QVERIFY(offered);
	}

		//The part fields a cable has like an element (#2145): kept by the
		//file only when filled in, read by qet_cables, named like those of
		//an element and left off a list drawn by default
	void partFieldsOfAnElement()
	{
		const QStringList keys{QStringLiteral("article_number"),
							   QStringLiteral("machine_manufacturer_reference"),
							   QStringLiteral("supplier"),
							   QStringLiteral("ean")};
		QETProject project;
		project.addNewDiagram();
		Cable *w1 = cable(project, QStringLiteral("W1"));
		CableProperties properties = w1->properties();
		properties.article_number = QStringLiteral("100234");
		properties.machine_manufacturer_reference = QStringLiteral("M-77");
		properties.supplier = QStringLiteral("Shop B");
		properties.ean = QStringLiteral("4006381333931");
		QVERIFY(properties != w1->properties());
		w1->setProperties(properties);
		Cable *w2 = cable(project, QStringLiteral("W2"));

		QDomDocument document;
		const QDomElement saved = w1->toXml(document);
		const QDomElement bare = w2->toXml(document);
		for (const QString &key : keys) {
			QVERIFY2(saved.hasAttribute(key), qPrintable(key));
			QVERIFY2(!bare.hasAttribute(key), qPrintable(key));
			QVERIFY2(!CableList::defaultKeys().contains(key), qPrintable(key));
		}
		Cable copy(&project);
		copy.fromXml(saved);
		QCOMPARE(copy.properties(), w1->properties());

		const auto row = CableList::rows(&project).first();
		QCOMPARE(row.value(keys.at(0)), QStringLiteral("100234"));
		QCOMPARE(row.value(keys.at(1)), QStringLiteral("M-77"));
		QCOMPARE(row.value(keys.at(2)), QStringLiteral("Shop B"));
		QCOMPARE(row.value(keys.at(3)), QStringLiteral("4006381333931"));
		QCOMPARE(CableList::labelOf(keys.at(0)), QStringLiteral("Article number"));
		QCOMPARE(CableList::labelOf(QStringLiteral("manufacturer_reference")),
				 QStringLiteral("Order number"));

		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT designation, article_number, internal_number, supplier, ean "
			"FROM qet_cables"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList rows;
		while (query.next())
			rows << query.value(0).toString() + "|" + query.value(1).toString()
					+ "|" + query.value(2).toString() + "|" + query.value(3).toString()
					+ "|" + query.value(4).toString();
		QCOMPARE(rows, QStringList({QStringLiteral("W1|100234|M-77|Shop B|4006381333931"),
									QStringLiteral("W2||||")}));
	}

		//What a cable type is bought as. The designation column is the
		//article number in the material file, the name of the type in the
		//file of cable types
	void partFieldsOfItsType()
	{
		CableTypeRecord record;
		record.setValue(QStringLiteral("designation"), QStringLiteral("100234"));
		record.setValue(QStringLiteral("manufacturer"), QStringLiteral("Maker A"));
		record.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("CAB-1"));
		record.setValue(QStringLiteral("supplier"), QStringLiteral("Shop B"));
			//As the online catalogue names it
		record.setValue(QStringLiteral("GTIN"), QStringLiteral("4006381333931"));
		CableProperties properties;
		properties.machine_manufacturer_reference = QStringLiteral("of the old type");
		CableTypeList::fillPart(record, true, &properties);
		QCOMPARE(properties.article_number, QStringLiteral("100234"));
		QCOMPARE(properties.manufacturer, QStringLiteral("Maker A"));
		QCOMPARE(properties.manufacturer_reference, QStringLiteral("CAB-1"));
		QCOMPARE(properties.supplier, QStringLiteral("Shop B"));
		QCOMPARE(properties.ean, QStringLiteral("4006381333931"));
		QVERIFY(properties.machine_manufacturer_reference.isEmpty());
		CableTypeList::fillPart(record, false, &properties);
		QVERIFY(properties.article_number.isEmpty());
	}
};

QET_APP_TEST_MAIN(tst_cablelist)
#include "tst_cablelist.moc"
