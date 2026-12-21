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
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "circuits/circuitbuilder.h"
#include "circuits/circuitcommands.h"
#include "circuits/circuitdialogs.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramcontent.h"
#include "factory/elementfactory.h"
#include "qet.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/elementtextitemgroup.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "undocommand/removediagramcommand.h"

#include <QDomDocument>
#include <QPushButton>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QtTest>

/**
	Circuit types and instances (IEC 61082-1 11.2, discussion #2207,
	stage M2): a type made of a selection keeps its
	drawing, its ${name} variables and its ports; each instance is drawn
	from it with its own designation and value set, its items given uuids
	made of the instance and their id in the type; a .qet and a .qetdb keep
	types and instances; detaching leaves the drawing as it is.
*/
class tst_circuittypes : public QObject
{
	Q_OBJECT

	Element *symbol(Diagram *diagram, const QString &label, const QPointF &pos)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		const QString kind = QStringLiteral("device");
		if (!collection->exist(QStringLiteral("import/") + kind + QStringLiteral(".elmt"))) {
			QDomDocument definition;
			if (!definition.setContent(QString(
					R"(<definition type="element" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test symbol</name></names>
<kindInformations><kindInformation name="type">simple</kindInformation></kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2" name="A1"/><terminal x="0" y="20" orientation="s" uuid="%3" name="A2"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString())))
				return nullptr;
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
		element->setPos(pos);
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
		return element;
	}

		/// A folio with -K1 (labelled ${designation}-K1, part ${ref}) wired
		/// A2 to A1 of -K2, both selected; a third symbol not selected
	struct Drawn { Element *k1; Element *k2; Element *other; };
	Drawn drawStarter(Diagram *folio)
	{
		Drawn d{symbol(folio, QStringLiteral("${designation}-K1"), QPointF(100, 100)),
				symbol(folio, QStringLiteral("${designation}-K2"), QPointF(100, 200)),
				symbol(folio, QStringLiteral("X9"), QPointF(300, 100))};
		if (!d.k1 || !d.k2 || !d.other) return d;
		auto info = d.k1->elementInformations();
		info.addValue(QStringLiteral("manufacturer_reference"), QStringLiteral("${ref}"));
		d.k1->setElementInformations(info);
		folio->addItem(new Conductor(d.k1->terminals().last(), d.k2->terminals().first()));
		d.k1->setSelected(true);
		d.k2->setSelected(true);
		return d;
	}

		/// A type of the starter, with value sets "small" (ref AAA) and "big" (ref BBB)
	CircuitType starterType(Diagram *folio)
	{
		CircuitType type = CircuitBuilder::makeType(folio, QStringLiteral("Starter"));
		CircuitValueSet small{QStringLiteral("small"), {{QStringLiteral("ref"), QStringLiteral("AAA")}}};
		CircuitValueSet big{QStringLiteral("big"), {{QStringLiteral("ref"), QStringLiteral("BBB")}}};
		type.value_sets = {small, big};
		return type;
	}

	static void addType(QETProject *project, const CircuitType &type)
	{
		CircuitSet after = project->circuits();
		after.types.append(type);
		project->undoStack()->push(new CircuitSetCommand(project, project->circuits(), after));
	}

	static CircuitInstance instance(const CircuitType &type, const QString &designation,
									const QString &value_set, const QPointF &origin)
	{
		CircuitInstance i;
		i.uuid = QUuid::createUuid();
		i.type = type.uuid;
		i.value_set = value_set;
		i.designation = designation;
		i.origin = origin;
		return i;
	}

	static Element *drawnElement(Diagram *folio, const CircuitInstance &instance, const QString &id)
	{
		const QUuid uuid = instance.itemUuid(id);
		for (Element *e : folio->elements())
			if (e->uuid() == uuid) return e;
		return nullptr;
	}

	static QString info(Element *e, const QString &key)
	{
		return e ? e->elementInformations().value(key).toString() : QStringLiteral("<none>");
	}

private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }

		//The type keeps the selection, an id per item, its variables
		//and a port per terminal with no wire to another selected symbol
	void typeOfASelection()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Drawn d = drawStarter(folio);
		QVERIFY(d.k1 && d.k2 && d.other);
		const CircuitType type = CircuitBuilder::makeType(folio, QStringLiteral("Starter"));
		QVERIFY(!type.isNull());
		QCOMPARE(type.itemIds(), QStringList({QStringLiteral("e1"), QStringLiteral("e2"), QStringLiteral("c1")}));
		QCOMPARE(type.variables.size(), 1);
		QCOMPARE(type.variables.first().name, QStringLiteral("ref"));
		QCOMPARE(type.ports.size(), 2);
		QStringList names;
		for (const CircuitPort &port : type.ports) names << port.name;
		names.sort();
		QCOMPARE(names, QStringList({QStringLiteral("-K1:A1"), QStringLiteral("-K2:A2")}));

		folio->clearSelection();
		QVERIFY(CircuitBuilder::makeType(folio, QStringLiteral("none")).isNull());
	}

		//Two instances: each its designation, its value set, its own
		//value over the set's; the wire inside joins the instance's own
		//symbols; one undo step each
	void instancesAreDrawnFromTheirType()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		const CircuitType type = starterType(folio);
		addType(&project, type);
		const int before = int(folio->elements().size());

		const CircuitInstance a3 = instance(type, QStringLiteral("A3"), QStringLiteral("small"), QPointF(500, 100));
		CircuitInstance a4 = instance(type, QStringLiteral("A4"), QStringLiteral("big"), QPointF(500, 400));
		a4.values.append({QStringLiteral("ref"), QStringLiteral("CCC")});
		QVERIFY(InsertCircuitInstanceCommand::insert(folio, type, a3));
		QVERIFY(InsertCircuitInstanceCommand::insert(folio, type, a4));
		QCOMPARE(int(folio->elements().size()), before + 4);
		QCOMPARE(project.circuits().instances.size(), 2);
		QCOMPARE(project.circuits().instances.first().folio, folio->uuid());

		Element *a3k1 = drawnElement(folio, a3, QStringLiteral("e1"));
		Element *a3k2 = drawnElement(folio, a3, QStringLiteral("e2"));
		Element *a4k1 = drawnElement(folio, a4, QStringLiteral("e1"));
		QVERIFY(a3k1 && a3k2 && a4k1);
		QCOMPARE(info(a3k1, QStringLiteral("label")), QStringLiteral("A3-K1"));
		QCOMPARE(info(a3k2, QStringLiteral("label")), QStringLiteral("A3-K2"));
		QCOMPARE(info(a4k1, QStringLiteral("label")), QStringLiteral("A4-K1"));
		QCOMPARE(info(a3k1, QStringLiteral("manufacturer_reference")), QStringLiteral("AAA"));
		QCOMPARE(info(a4k1, QStringLiteral("manufacturer_reference")), QStringLiteral("CCC"));

		const QList<Conductor *> wires = a3k1->conductors();
		QCOMPARE(wires.size(), 1);
		QCOMPARE(wires.first()->uuid(), a3.itemUuid(QStringLiteral("c1")));
		QCOMPARE(wires.first()->terminal2->parentElement(), a3k2);
		QCOMPARE(CircuitBuilder::items(folio, type, a3).size(), 3);
		QCOMPARE(project.circuitItemInstances().value(a4k1->uuid()), a4.uuid);

			//Same inputs, same drawing
		QCOMPARE(CircuitBuilder::instanceContent(type, a3).toString(-1),
				 CircuitBuilder::instanceContent(type, a3).toString(-1));

		project.undoStack()->undo();
		QCOMPARE(int(folio->elements().size()), before + 2);
		QCOMPARE(project.circuits().instances.size(), 1);
		project.undoStack()->redo();
		QCOMPARE(int(folio->elements().size()), before + 4);
		QCOMPARE(project.circuits().instances.size(), 2);
		QVERIFY(drawnElement(folio, a4, QStringLiteral("e1")));
	}

		//Saved and opened again, as .qet and as .qetdb: the same types
		//and instances, each finding its drawing; the database lists the
		//instances
	void typesAndInstancesAreSaved_data()
	{
		QTest::addColumn<QString>("file");
		QTest::newRow(".qet") << QStringLiteral("circuits.qet");
		QTest::newRow(".qetdb") << QStringLiteral("circuits.qetdb");
	}
	void typesAndInstancesAreSaved()
	{
		QFETCH(QString, file);
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(file);
		CircuitSet saved;
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			QVERIFY(drawStarter(folio).k1);
			const CircuitType type = starterType(folio);
			addType(&project, type);
			QVERIFY(InsertCircuitInstanceCommand::insert(
						folio, type, instance(type, QStringLiteral("A3"), QStringLiteral("small"), QPointF(500, 100))));
			CircuitInstance a4 = instance(type, QStringLiteral("A4"), QStringLiteral("big"), QPointF(500, 400));
			a4.values.append({QStringLiteral("ref"), QStringLiteral("C&C <\"x\">")});
			QVERIFY(InsertCircuitInstanceCommand::insert(folio, type, a4));
			saved = project.circuits();
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject project(path);
		project.loadFolios();
			//The type's drawing is not taken for a folio
		QCOMPARE(project.diagrams().size(), 1);
		QCOMPARE(project.circuits().types.size(), 1);
		QCOMPARE(project.circuits().instances.size(), 2);
		QVERIFY(project.circuits().types.first() == saved.types.first());
		QCOMPARE(project.circuits().instances, saved.instances);
		Diagram *folio = project.diagrams().first();
		for (const CircuitInstance &i : project.circuits().instances) {
			QCOMPARE(CircuitBuilder::items(folio, project.circuits().types.first(), i).size(), 3);
		}

		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(
					QStringLiteral("SELECT designation, type_name, value_set, folio_number "
								   "FROM qet_circuit_instances ORDER BY designation"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QStringList rows;
		while (query.next()) {
			rows << QStringLiteral("%1 %2 %3 %4").arg(query.value(0).toString(), query.value(1).toString(),
													  query.value(2).toString(), query.value(3).toString());
		}
		QCOMPARE(rows, QStringList({QStringLiteral("A3 Starter small 1"), QStringLiteral("A4 Starter big 1")}));
	}

		//Detached, an instance is gone from the project and its drawing
		//stays, ordinary; undo brings the instance back
	void detachLeavesTheDrawing()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		const CircuitType type = starterType(folio);
		addType(&project, type);
		const CircuitInstance a3 = instance(type, QStringLiteral("A3"), QStringLiteral("small"), QPointF(500, 100));
		QVERIFY(InsertCircuitInstanceCommand::insert(folio, type, a3));
		const int count = int(folio->elements().size());
		Element *k1 = drawnElement(folio, a3, QStringLiteral("e1"));
		QVERIFY(k1);

		CircuitSet after = project.circuits();
		after.instances.clear();
		project.undoStack()->push(new CircuitSetCommand(&project, project.circuits(), after));
		QVERIFY(!project.circuitItemInstances().contains(k1->uuid()));
		QCOMPARE(int(folio->elements().size()), count);
		QCOMPARE(info(k1, QStringLiteral("label")), QStringLiteral("A3-K1"));
		project.undoStack()->undo();
		QVERIFY(project.circuitItemInstances().contains(k1->uuid()));
	}

		//The insert dialog: the value set's values shown, only what is
		//typed over them kept as the instance's own
	void dialogKeepsOnlyTypedValues()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		const CircuitType type = starterType(folio);
		CircuitSet set;
		set.types << type;
		CircuitInstanceDialog dialog(set);
		dialog.setType(type.uuid);
		dialog.setValueSet(QStringLiteral("big"));
		dialog.setDesignation(QStringLiteral(" A7 "));
		CircuitInstance chosen = dialog.instance();
		QCOMPARE(chosen.designation, QStringLiteral("A7"));
		QCOMPARE(chosen.value_set, QStringLiteral("big"));
		QVERIFY(chosen.values.isEmpty());
		QCOMPARE(chosen.value(type, QStringLiteral("ref")), QStringLiteral("BBB"));
		dialog.setValue(QStringLiteral("ref"), QStringLiteral("ZZZ"));
		chosen = dialog.instance();
		QCOMPARE(chosen.values.size(), 1);
		QCOMPARE(chosen.value(type, QStringLiteral("ref")), QStringLiteral("ZZZ"));
	}

		//A value typed in the insert dialog stays when another value set
		//is picked
	void dialogKeepsTypedValueAcrossSets()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		const CircuitType type = starterType(folio);
		CircuitSet set;
		set.types << type;
		CircuitInstanceDialog dialog(set);
		dialog.setType(type.uuid);
		dialog.setValueSet(QStringLiteral("small"));
		dialog.setValue(QStringLiteral("ref"), QStringLiteral("ZZZ"));
		dialog.setValueSet(QStringLiteral("big"));
		const CircuitInstance chosen = dialog.instance();
		QCOMPARE(chosen.value_set, QStringLiteral("big"));
		QCOMPARE(chosen.value(type, QStringLiteral("ref")), QStringLiteral("ZZZ"));
	}

		//Remove value set acts only on a value set's column the user chose
	void removeValueSetNeedsAChosenSet()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		CircuitSet set;
		set.types << starterType(folio);
		CircuitTypesDialog dialog(set);
		QPushButton *remove = nullptr;
		for (QPushButton *b : dialog.findChildren<QPushButton *>())
			if (b->text() == QStringLiteral("Remove value set")) remove = b;
		QVERIFY(remove);
			//The value sets' table: Default, small, big
		QTableWidget *table = nullptr;
		for (QTableWidget *t : dialog.findChildren<QTableWidget *>())
			if (t->columnCount() == 3) table = t;
		QVERIFY(table);
		QVERIFY(!remove->isEnabled());
		table->setCurrentCell(0, 0);
		QVERIFY(!remove->isEnabled());
		table->setCurrentCell(0, 1);
		QVERIFY(remove->isEnabled());
		remove->click();
		QCOMPARE(dialog.circuits().types.first().value_sets.size(), 1);
		QCOMPARE(dialog.circuits().types.first().value_sets.first().name, QStringLiteral("big"));
	}

		//The texts of a type's symbols, and the text groups naming them,
		//get each instance's own uuids
	void textsAreTheInstancesOwn()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const Drawn d = drawStarter(folio);
		QVERIFY(d.k1);
		auto *text = new DynamicElementTextItem(d.k1);
		d.k1->addDynamicTextItem(text);
		ElementTextItemGroup *group = d.k1->addTextGroup(QStringLiteral("g"));
		QVERIFY(d.k1->addTextToGroup(text, group));
		const QString original = text->uuid().toString();
		const CircuitType type = starterType(folio);
		auto uuids = [&](const CircuitInstance &i) {
			QStringList found;
			const QDomDocument drawn = CircuitBuilder::instanceContent(type, i);
			const QDomNodeList texts = drawn.elementsByTagName(QStringLiteral("dynamic_elmt_text"));
			for (int n = 0 ; n < texts.size() ; ++n)
				found << QUuid(texts.at(n).toElement().attribute(QStringLiteral("uuid"))).toString();
			const QDomNodeList grouped = drawn.elementsByTagName(QStringLiteral("texts_group"));
			for (int n = 0 ; n < grouped.size() ; ++n) {
				const QDomElement t = grouped.at(n).toElement().firstChildElement(QStringLiteral("texts"))
										  .firstChildElement(QStringLiteral("text"));
				found << QUuid(t.attribute(QStringLiteral("uuid"))).toString();
			}
			return found;
		};
		const QStringList a = uuids(instance(type, QStringLiteral("A3"), QString(), QPointF(500, 100)));
		const QStringList b = uuids(instance(type, QStringLiteral("A4"), QString(), QPointF(500, 400)));
		QCOMPARE(a.size(), 2);
		QCOMPARE(a.at(0), a.at(1));
		QVERIFY(a.at(0) != original);
		QVERIFY(a.at(0) != b.at(0));
	}

		//A type's drawing is kept as CDATA, and a "]]>" in one of its
		//texts survives save and open
	void drawingIsKeptAsCdata()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		CircuitType type = starterType(folio);
		type.content.documentElement().setAttribute(QStringLiteral("note"), QStringLiteral("a]]>b]]>"));
		QDomDocument document;
		document.appendChild(type.toXml(document));
		const QString saved = document.toString(1);
		QVERIFY(saved.contains(QStringLiteral("<content><![CDATA[")));
		QDomDocument reread;
		QVERIFY(reread.setContent(saved));
		const CircuitType back = CircuitType::fromXml(reread.documentElement());
		QCOMPARE(back.content.documentElement().attribute(QStringLiteral("note")), QStringLiteral("a]]>b]]>"));
		QCOMPARE(back.content.toString(-1), type.content.toString(-1));
	}

		//A group of the type is each instance's own: not shared with the
		//drawing the type was made of, nor between instances
	void groupsAreTheInstancesOwn()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		CircuitType type = starterType(folio);
		const QString group = QUuid::createUuid().toString();
		QDomElement root = type.content.documentElement();
		for (QDomElement e = root.firstChildElement(QStringLiteral("elements")).firstChildElement() ;
			 !e.isNull() ; e = e.nextSiblingElement()) {
			e.setAttribute(QStringLiteral("group"), group);
		}
		auto groups = [&](const CircuitInstance &i) {
			QStringList found;
			const QDomDocument drawn = CircuitBuilder::instanceContent(type, i);
			for (QDomElement e = drawn.documentElement().firstChildElement(QStringLiteral("elements")).firstChildElement() ;
				 !e.isNull() ; e = e.nextSiblingElement()) {
				found << e.attribute(QStringLiteral("group"));
			}
			return found;
		};
		const QStringList a = groups(instance(type, QStringLiteral("A3"), QString(), QPointF(500, 100)));
		const QStringList b = groups(instance(type, QStringLiteral("A4"), QString(), QPointF(500, 400)));
		QCOMPARE(a.size(), 2);
		QCOMPARE(a.at(0), a.at(1));
		QVERIFY(a.at(0) != group);
		QVERIFY(a.at(0) != b.at(0));
	}

		//The symbols a type draws with stay in the project when no folio
		//shows them any more: Clean project must not take them away
	void typeKeepsItsSymbols()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Drawn d = drawStarter(folio);
		QVERIFY(d.k1);
		const ElementsLocation location = d.k1->location();
		addType(&project, starterType(folio));
			//Off the folio and destroyed: the wires first, they hold
			//pointers to the symbols' terminals
		QSet<Conductor *> wires;
		for (Element *e : folio->elements())
			for (Conductor *c : e->conductors()) wires.insert(c);
		for (Conductor *c : std::as_const(wires)) {
			folio->removeItem(c);
			delete c;
		}
		for (Element *e : folio->elements()) {
			folio->removeItem(e);
			delete e;
		}
		QVERIFY(folio->elements().isEmpty());
		QVERIFY(project.usesElement(location));
		CircuitSet none;
		project.setCircuits(none);
		QVERIFY(!project.usesElement(location));
	}

		//Deleting the last symbol of an instance takes the instance out of
		//the project, in the same undo step; deleting one of two does not
	void deletingTheDrawingRemovesTheInstance()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		const CircuitType type = starterType(folio);
		addType(&project, type);
		const CircuitInstance a3 = instance(type, QStringLiteral("A3"), QStringLiteral("small"), QPointF(500, 100));
		const CircuitInstance a4 = instance(type, QStringLiteral("A4"), QStringLiteral("small"), QPointF(700, 100));
		QVERIFY(InsertCircuitInstanceCommand::insert(folio, type, a3));
		QVERIFY(InsertCircuitInstanceCommand::insert(folio, type, a4));
		Element *k1 = drawnElement(folio, a3, QStringLiteral("e1"));
		Element *k2 = drawnElement(folio, a3, QStringLiteral("e2"));
		QVERIFY(k1 && k2);

			//As the editor deletes a selection: with the wires on it
		folio->clearSelection();
		k1->setSelected(true);
		project.undoStack()->push(new DeleteQGraphicsItemCommand(folio, DiagramContent(folio)));
		QCOMPARE(project.circuits().instances.size(), 2);

		folio->clearSelection();
		k2->setSelected(true);
		project.undoStack()->push(new DeleteQGraphicsItemCommand(folio, DiagramContent(folio)));
		QCOMPARE(project.circuits().instances.size(), 1);
		QCOMPARE(project.circuits().instances.first().uuid, a4.uuid);
		QVERIFY(!project.circuitItemInstances().contains(a3.itemUuid(QStringLiteral("e2"))));

		project.undoStack()->undo();
		QCOMPARE(project.circuits().instances.size(), 2);
			//Back in its place: the file is written as before
		QCOMPARE(project.circuits().instances.first().uuid, a3.uuid);
		QCOMPARE(project.circuitItemInstances().value(k2->uuid()), a3.uuid);
		project.undoStack()->redo();
		QCOMPARE(project.circuits().instances.size(), 1);
	}

		//A symbol of the type whose definition is not in the project:
		//nothing of the instance is placed, rather than part of it
	void missingSymbolPlacesNothing()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(drawStarter(folio).k1);
		CircuitType type = starterType(folio);
		type.content = type.content.cloneNode(true).toDocument();
		QDomElement second = QET::findInDomElement(type.content.documentElement(),
												   QStringLiteral("elements"),
												   QStringLiteral("element")).last();
		second.setAttribute(QStringLiteral("type"), QStringLiteral("embed://import/missing.elmt"));
		addType(&project, type);
		const int elements = int(folio->elements().size());
		const int items = int(folio->items().size());

		const CircuitInstance a3 = instance(type, QStringLiteral("A3"), QStringLiteral("small"), QPointF(500, 100));
		QVERIFY(!InsertCircuitInstanceCommand::insert(folio, type, a3));
		QCOMPARE(int(folio->elements().size()), elements);
		QCOMPARE(int(folio->items().size()), items);
		QVERIFY(project.circuits().instances.isEmpty());
	}

		//Removing a folio removes the instances drawn on it, undone with it
	void removingTheFolioRemovesItsInstances()
	{
		QETProject project;
		Diagram *first = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		QVERIFY(drawStarter(first).k1);
		const CircuitType type = starterType(first);
		addType(&project, type);
		const CircuitInstance a3 = instance(type, QStringLiteral("A3"), QStringLiteral("small"), QPointF(500, 100));
		const CircuitInstance b1 = instance(type, QStringLiteral("B1"), QStringLiteral("big"), QPointF(100, 100));
		QVERIFY(InsertCircuitInstanceCommand::insert(first, type, a3));
		QVERIFY(InsertCircuitInstanceCommand::insert(second, type, b1));
		QCOMPARE(project.circuits().instances.size(), 2);

		project.undoStack()->push(new RemoveDiagramCommand(&project, second));
		QCOMPARE(project.diagrams().size(), 1);
		QCOMPARE(project.circuits().instances.size(), 1);
		QCOMPARE(project.circuits().instances.first().uuid, a3.uuid);
		project.undoStack()->undo();
		QCOMPARE(project.diagrams().size(), 2);
		QCOMPARE(project.circuits().instances.size(), 2);

			//Not undoable, the same
		project.removeDiagram(second);
		QCOMPARE(project.circuits().instances.size(), 1);
		QCOMPARE(project.circuits().instances.first().uuid, a3.uuid);
	}

		//Only the type's own names are filled in: any other ${...} stays
		//as typed, rather than becoming an empty text
	void unknownNamesStayAsTyped()
	{
		CircuitType type;
		type.variables.append({QStringLiteral("ref"), QStringLiteral("R0")});
		CircuitInstance i;
		i.designation = QStringLiteral("A3");
		QCOMPARE(CircuitBuilder::substitute(QStringLiteral("${designation}-K1 ${ref} cost ${total}"), type, i),
				 QStringLiteral("A3-K1 R0 cost ${total}"));
	}

		//An instance's origin survives save and open exactly
	void originIsSavedExactly()
	{
		CircuitInstance i;
		i.uuid = QUuid::createUuid();
		i.type = QUuid::createUuid();
		i.origin = QPointF(1234567.25, 0.1 + 0.2);
		QDomDocument document;
		const CircuitInstance back = CircuitInstance::fromXml(i.toXml(document));
		QCOMPARE(back.origin.x(), i.origin.x());
		QCOMPARE(back.origin.y(), i.origin.y());
	}

		//A project with no circuit writes no <circuits>
	void noCircuitsNoBlock()
	{
		QETProject project;
		project.addNewDiagram();
		QVERIFY(project.toXml().documentElement().firstChildElement(QStringLiteral("circuits")).isNull());
	}
};

QET_APP_TEST_MAIN(tst_circuittypes)
#include "tst_circuittypes.moc"
