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
#include "autoNum/autonumschemecommand.h"
#include "autoNum/numerotationcontext.h"
#include "autoNum/renumberconductorscommand.h"
#include "autoNum/ui/autonumberingdockwidget.h"
#include "conductorautonumerotation.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "projectview.h"
#include "qetproject.h"

#include <QDomDocument>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>

/**
	A wire numbering which counts per folio: each folio goes on from the
	last number it gave, whatever folio was looked at or numbered since,
	and a symbol numbering of the same name is not moved by it.
*/
class tst_wirefoliocounter : public QObject
{
	Q_OBJECT

	Element *symbol(Diagram *diagram, QPointF at)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/simple.elmt"))) {
			QDomDocument definition;
			definition.setContent(QString(
				R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test symbol</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)").arg(QUuid::createUuid().toString(),
				QUuid::createUuid().toString(),
				QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(
					QStringLiteral("import"),
					QStringLiteral("simple"),
					definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/simple.elmt"),
					 diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		return element;
	}

		//A wire drawn by hand between two new symbols, on a potential of
		//its own: what it is numbered
	QString draw(Diagram *d, const QString &colour = QString())
	{
		m_x += 40;
		auto *step = new QUndoCommand();
		auto *wire = new Conductor(
			symbol(d, {m_x, 100})->terminals().last(),
			symbol(d, {m_x, 200})->terminals().first());
		ConductorProperties properties = wire->properties();
		properties.m_wire_color = colour;
		wire->setProperties(properties);
		new AddGraphicsObjectCommand(wire, d, QPointF(), step);
		ConductorAutoNumerotation(wire, d, step).numerate();
		d->undoStack().push(step);
		return wire->properties().text;
	}

		//The folio is looked at, as ProjectView does when its tab is
	static void lookAt(Diagram *d) {emit d->diagramActivated();}

	static NumerotationContext rule(const QString &text, int start = 1)
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), text);
		rule.addValue(QStringLiteral("unitfolio"), start, 1, start);
		return rule;
	}

	static Diagram *folio(QETProject &project)
	{
		Diagram *d = project.addNewDiagram();
		d->setConductorsAutonumName(QStringLiteral("R"));
		return d;
	}

	static void wireRule(QETProject &project)
	{
		project.addConductorAutoNum(QStringLiteral("R"),
					    rule(QStringLiteral("W")));
		project.setCurrentConductorAutoNum(QStringLiteral("R"));
	}

		//What the folio has counted: the value it numbers from and the
		//one saved with the project, which must agree
	static QString counted(Diagram *d,
			       const QString &name = QStringLiteral("R"))
	{
		const QStringList used = d->m_cnd_unitfolio_max.value(name);
		const QStringList saved = d->project()->dataBase()
				->folioCounterValues(
					d->uuid(), QStringLiteral("conductor"),
					QStringLiteral("unitfolio"), name);
		return used == saved ? used.join(QLatin1Char(' '))
				     : QStringLiteral("used and saved differ");
	}

	static void edit(QETProject &project, const QString &title,
			 const NumerotationContext &context)
	{
		auto *command = AutoNumSchemeCommand::edit(
				&project, AutoNumSchemeCommand::Kind::Conductor,
				QStringLiteral("R"), title, context);
		QVERIFY(command);
		project.undoStack()->push(command);
	}

	qreal m_x = 0;

private slots:
	void init() {m_x = 0;}

		//Looking at another folio and back does not start again
	void goesOnAfterAnotherFolio()
	{
		QETProject project;
		wireRule(project);
		Diagram *first = folio(project), *second = folio(project);
		lookAt(first);
		QCOMPARE(draw(first), QStringLiteral("W1"));
		QCOMPARE(draw(first), QStringLiteral("W2"));
		lookAt(second);
		QCOMPARE(draw(second), QStringLiteral("W1"));
		lookAt(first);
		QCOMPARE(draw(first), QStringLiteral("W3"));
		lookAt(second);
		QCOMPARE(draw(second), QStringLiteral("W2"));
	}

		//Nor does saving the project and opening it again
	void goesOnAfterOpening()
	{
		QDomDocument saved;
		{
			QETProject project;
			wireRule(project);
			Diagram *d = folio(project);
			lookAt(d);
			QCOMPARE(draw(d), QStringLiteral("W1"));
			QCOMPARE(draw(d), QStringLiteral("W2"));
			saved = project.toXml();
		}
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("p.qet"));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(saved.toByteArray());
		file.close();
		QETProject project(path);
		QCOMPARE(project.state(), QETProject::Ok);
		Diagram *d = project.diagrams().first();
		QCOMPARE(d->conductorsAutonumName(), QStringLiteral("R"));
		lookAt(d);
		m_x = 400;
		QCOMPARE(draw(d), QStringLiteral("W3"));
	}

		//Two folios with a rule each: a wire follows the rule of its own
		//folio, whichever rule was chosen last
	void eachFolioItsOwnRule()
	{
		QETProject project;
		wireRule(project);
		Diagram *first = folio(project), *second = folio(project);
		project.addConductorAutoNum(QStringLiteral("Q"),
					    rule(QStringLiteral("V")));
		second->setConductorsAutonumName(QStringLiteral("Q"));
		project.setCurrentConductorAutoNum(QStringLiteral("Q"));
		lookAt(second);
		QCOMPARE(draw(second), QStringLiteral("V1"));
		lookAt(first);
		QCOMPARE(draw(first), QStringLiteral("W1"));
		QCOMPARE(draw(first), QStringLiteral("W2"));
		lookAt(second);
		QCOMPARE(draw(second), QStringLiteral("V2"));
	}

		//Numbering two folios in turn, neither looked at in between
	void inTurnWithoutLooking()
	{
		QETProject project;
		wireRule(project);
		Diagram *first = folio(project), *second = folio(project);
		QCOMPARE(draw(first), QStringLiteral("W1"));
		QCOMPARE(draw(first), QStringLiteral("W2"));
		QCOMPARE(draw(second), QStringLiteral("W1"));
		QCOMPARE(draw(first), QStringLiteral("W3"));
		QCOMPARE(counted(first), QStringLiteral("3"));
		QCOMPARE(counted(second), QStringLiteral("1"));
	}

		//Undo gives the numbers back to the folio, one by one
	void followsUndo()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		lookAt(d);
		draw(d);
		draw(d);
		QCOMPARE(counted(d), QStringLiteral("2"));
		d->undoStack().undo();
		QCOMPARE(counted(d), QStringLiteral("1"));
		d->undoStack().redo();
		QCOMPARE(counted(d), QStringLiteral("2"));
		d->undoStack().undo();
		d->undoStack().undo();
		QCOMPARE(draw(d), QStringLiteral("W1"));
	}

		//Renumbering the wires leaves each folio at its last number
	void followsRenumbering()
	{
		QETProject project;
		wireRule(project);
		Diagram *first = folio(project), *second = folio(project);
		for (int i = 0 ; i < 3 ; ++i) draw(first);
		draw(second);
		first->setFolioSeqValues(QStringLiteral("conductor"),
					 QStringLiteral("unitfolio"),
					 QStringLiteral("R"),
					 {QStringLiteral("9")});
		project.undoStack()->push(new RenumberConductorsCommand(
			&project, QStringLiteral("R"),
			RenumberConductorsCommand::plan(
				&project, QStringLiteral("R"), project.diagrams()),
			QStringLiteral("renumber")));
		QCOMPARE(counted(first), QStringLiteral("3"));
			//No number is given twice, W1 to W3 are taken
		QCOMPARE(counted(second), QStringLiteral("4"));
		project.undoStack()->undo();
		QCOMPARE(counted(first), QStringLiteral("9"));
		QCOMPARE(counted(second), QStringLiteral("1"));
		project.undoStack()->redo();
		QCOMPARE(draw(first), QStringLiteral("W4"));
	}

		//A rule given a new start starts each folio there; renaming it or
		//changing its text does not
	void followsTheRule()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		draw(d);
		draw(d);
			//As the rule's editor gives it: its counter left as shown
		const auto shown = [&project](const QString &text) {
			NumerotationContext context =
				project.conductorAutoNum(QStringLiteral("R"));
			NumerotationContext out;
			out.addValue(QStringLiteral("string"), text);
			out.addValue(QStringLiteral("unitfolio"),
				     context.itemAt(1).at(1), 1, 1);
			return out;
		};
		edit(project, QStringLiteral("R"), shown(QStringLiteral("X")));
		QCOMPARE(draw(d), QStringLiteral("X3"));
		edit(project, QStringLiteral("S"), shown(QStringLiteral("X")));
		QCOMPARE(counted(d), QString());
		QCOMPARE(counted(d, QStringLiteral("S")), QStringLiteral("3"));
		QCOMPARE(draw(d), QStringLiteral("X4"));
		project.undoStack()->undo();
		project.undoStack()->undo();
		QCOMPARE(counted(d), QStringLiteral("3"));

		edit(project, QStringLiteral("R"), rule(QStringLiteral("X"), 100));
		QCOMPARE(draw(d), QStringLiteral("X100"));
		project.undoStack()->undo();
		project.undoStack()->undo();
		QCOMPARE(counted(d), QStringLiteral("3"));
		QCOMPARE(draw(d), QStringLiteral("X4"));
	}

		//The start given again starts the count again; the numbers the
		//wires have are passed over
	void startsAgainAtTheSameStart()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		draw(d);
		draw(d);
		edit(project, QStringLiteral("R"), rule(QStringLiteral("W")));
		QCOMPARE(counted(d), QString());
		QCOMPARE(draw(d), QStringLiteral("W3"));
		project.undoStack()->undo();
		project.undoStack()->undo();
		QCOMPARE(counted(d), QStringLiteral("2"));
	}

		//A part added to the rule leaves the others where they were
	void keepsCountingWithAPartMore()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		draw(d);
		draw(d);
		NumerotationContext more =
				project.conductorAutoNum(QStringLiteral("R"));
		more.addValue(QStringLiteral("string"), QStringLiteral("."));
		more.addValue(QStringLiteral("tenfolio"), 5, 1, 5);
		edit(project, QStringLiteral("R"), more);
		QCOMPARE(draw(d), QStringLiteral("W3.05"));
		QCOMPARE(draw(d), QStringLiteral("W4.06"));
	}

		//A part taken out of the rule and put in again later starts where
		//the rule says then, not where the old one had got to
	void startsAPartPutInAgain()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		draw(d);
		draw(d);
		NumerotationContext without;
		without.addValue(QStringLiteral("string"), QStringLiteral("W"));
		edit(project, QStringLiteral("R"), without);
		QCOMPARE(counted(d), QString());
		edit(project, QStringLiteral("R"), rule(QStringLiteral("W"), 100));
		QCOMPARE(draw(d), QStringLiteral("W100"));
		for (int i = 0 ; i < 3 ; ++i) project.undoStack()->undo();
		QCOMPARE(counted(d), QStringLiteral("2"));
	}

		//A frozen wire keeps its number when the others are renumbered,
		//and the next wire drawn does not get it
	void passesAFrozenNumber()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		draw(d);
		draw(d);
		draw(d);
		for (Conductor *wire : d->conductors())
			wire->setFreezeLabel(wire->properties().text
					     == QLatin1String("W3"));
		project.undoStack()->push(new RenumberConductorsCommand(
			&project, QStringLiteral("R"),
			RenumberConductorsCommand::plan(
				&project, QStringLiteral("R"), project.diagrams()),
			QStringLiteral("renumber")));
		QCOMPARE(draw(d), QStringLiteral("W4"));
	}

		//The same with a part which has a step of its own: it takes the
		//carry on top of it
	void keepsACarryOnTopOfAStep()
	{
		QETProject project;
		wireRule(project);
		NumerotationContext both;
		both.addValue(QStringLiteral("unitfolio"), 1, 1, 1);
		both.addValue(QStringLiteral("string"), QStringLiteral("."));
		both.addValue(QStringLiteral("wrap"), 0, 1, 0, 3);
		project.addConductorAutoNum(QStringLiteral("R"), both);
		Diagram *d = folio(project);
		QStringList texts;
		for (int i = 0 ; i < 5 ; ++i) texts << draw(d);
		QCOMPARE(texts, QStringList({"1.0", "2.1", "3.2", "5.0", "6.1"}));
	}

		//Byte and bit: the part counting per folio goes on when the
		//cyclic one comes round, not at every wire
	void carriesFromACyclicPart()
	{
		QETProject project;
		wireRule(project);
		NumerotationContext bits;
		bits.addValue(QStringLiteral("unitfolio"), 1, 0, 1);
		bits.addValue(QStringLiteral("string"), QStringLiteral("."));
		bits.addValue(QStringLiteral("wrap"), 0, 1, 0, 3);
		project.addConductorAutoNum(QStringLiteral("R"), bits);
		Diagram *d = folio(project);
		QStringList texts;
			//The folio looked at again each time, even just as it goes on
		for (int i = 0 ; i < 5 ; ++i) {
			lookAt(d);
			texts << draw(d);
		}
		QCOMPARE(texts, QStringList({"1.0", "1.1", "1.2", "2.0", "2.1"}));
		d->undoStack().undo();
		d->undoStack().undo();
		QCOMPARE(draw(d), QStringLiteral("2.0"));
	}

		//Deleting the rule forgets what the folios counted, undo brings it
		//back
	void goesWithTheRule()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		draw(d);
		draw(d);
		d->setConductorsAutonumName(QString());
		auto *command = AutoNumSchemeCommand::remove(
				&project, AutoNumSchemeCommand::Kind::Conductor,
				QStringLiteral("R"));
		QVERIFY(command);
		project.undoStack()->push(command);
		QCOMPARE(counted(d), QString());
		project.undoStack()->undo();
		QCOMPARE(counted(d), QStringLiteral("2"));
		project.undoStack()->redo();
		project.addConductorAutoNum(QStringLiteral("R"),
					    rule(QStringLiteral("N")));
		d->setConductorsAutonumName(QStringLiteral("R"));
		QCOMPARE(draw(d), QStringLiteral("N1"));
	}

		//A project saved when the count of the wires was lost: the numbers
		//the folio's wires have are passed over
	void passesNumbersInUse()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		draw(d);
		draw(d);
		d->setFolioSeqValues(QStringLiteral("conductor"),
				     QStringLiteral("unitfolio"),
				     QStringLiteral("R"), {QStringLiteral("0")});
		lookAt(d);
		QCOMPARE(draw(d), QStringLiteral("W3"));
		QCOMPARE(counted(d), QStringLiteral("3"));
			//Those of another folio are not
		QCOMPARE(draw(folio(project)), QStringLiteral("W1"));
	}

		//A number shown with something of the wire itself, its colour
	void passesNumbersShownWithTheColour()
	{
		QETProject project;
		wireRule(project);
		project.addConductorAutoNum(QStringLiteral("R"),
					    rule(QStringLiteral("%wc-")));
		Diagram *d = folio(project);
		const QString red = QStringLiteral("RD");
			//The colour is put in when the wire works its text out again
		const auto texts = [d]() {
			QStringList list;
			for (Conductor *wire : d->conductors()) {
				wire->refreshText();
				list << wire->properties().text;
			}
			list.sort();
			return list;
		};
		draw(d, red);
		draw(d, red);
		QCOMPARE(texts(), QStringList({"RD-1", "RD-2"}));
		d->setFolioSeqValues(QStringLiteral("conductor"),
				     QStringLiteral("unitfolio"),
				     QStringLiteral("R"), {QStringLiteral("0")});
		draw(d, red);
		QCOMPARE(texts(), QStringList({"RD-1", "RD-2", "RD-3"}));
	}

		//A folio renumbered with no wire of its own left counts anew
	void renumberingAnEmptyFolio()
	{
		QETProject project;
		wireRule(project);
		Diagram *first = folio(project), *second = folio(project);
		draw(first);
		second->setFolioSeqValues(QStringLiteral("conductor"),
					  QStringLiteral("unitfolio"),
					  QStringLiteral("R"),
					  {QStringLiteral("5")});
		project.undoStack()->push(new RenumberConductorsCommand(
			&project, QStringLiteral("R"),
			RenumberConductorsCommand::plan(
				&project, QStringLiteral("R"), project.diagrams()),
			QStringLiteral("renumber")));
		QCOMPARE(counted(second), QString());
		project.undoStack()->undo();
		QCOMPARE(counted(second), QStringLiteral("5"));
	}

		//The numbering panel shows the next number of the folio, after an
		//undo too, and gives the one typed in it
	void thePanelFollows()
	{
			//The view owns its project
		auto *project = new QETProject;
		wireRule(*project);
		Diagram *d = folio(*project);
		ProjectView view(project);
		view.showDiagram(d);
		QVERIFY(view.currentDiagram());
		QCOMPARE(view.currentDiagram()->diagram(), d);
		AutoNumberingDockWidget panel;
		panel.setProject(project, &view);
		panel.setConductorActive(view.currentDiagram());
		auto *value = panel.findChild<QLineEdit *>(
				QStringLiteral("m_conductor_value_le"));
		QVERIFY(value);
		QUndoStack *undo = project->undoStack();

		QCOMPARE(draw(d), QStringLiteral("W1"));
		QCOMPARE(value->text(), QStringLiteral("2"));
		undo->undo();
		QCOMPARE(value->text(), QStringLiteral("1"));
		undo->redo();
		QCOMPARE(value->text(), QStringLiteral("2"));

		QCOMPARE(draw(d), QStringLiteral("W2"));
		delete d->conductors().first();
		undo->push(new RenumberConductorsCommand(
			project, QStringLiteral("R"),
			RenumberConductorsCommand::plan(
				project, QStringLiteral("R"), project->diagrams()),
			QStringLiteral("renumber")));
		QCOMPARE(value->text(), QStringLiteral("2"));
		undo->undo();
		QCOMPARE(value->text(), QStringLiteral("3"));

		edit(*project, QStringLiteral("R"),
		     rule(QStringLiteral("W"), 5));
		QCOMPARE(value->text(), QStringLiteral("5"));
		undo->undo();
		QCOMPARE(value->text(), QStringLiteral("3"));

			//Another folio looked at, and back
		Diagram *other = folio(*project);
		view.showDiagram(d);
		QCOMPARE(value->text(), QStringLiteral("3"));
		view.showDiagram(other);
		QCOMPARE(view.currentDiagram()->diagram(), other);
		QCOMPARE(value->text(), QStringLiteral("1"));
		view.showDiagram(d);
		QCOMPARE(value->text(), QStringLiteral("3"));

			//A part counting down
		NumerotationContext down;
		down.addValue(QStringLiteral("string"), QStringLiteral("D"));
		down.addValue(QStringLiteral("unitfolio"), 10, -1, 10);
		project->addConductorAutoNum(QStringLiteral("R"), down);
		value->setText(QStringLiteral("8"));
		QVERIFY(QMetaObject::invokeMethod(
				&panel, "on_m_conductor_value_le_editingFinished"));
		QCOMPARE(draw(d), QStringLiteral("D8"));
	}

		//A count over the whole project put back by hand gives its numbers
		//again, as it always did
	void aProjectCountMayGoBack()
	{
		QETProject project;
		wireRule(project);
		NumerotationContext over_all;
		over_all.addValue(QStringLiteral("string"), QStringLiteral("W"));
		over_all.addValue(QStringLiteral("unit"), 1, 1, 1);
		project.addConductorAutoNum(QStringLiteral("R"), over_all);
		Diagram *d = folio(project);
		QCOMPARE(draw(d), QStringLiteral("W1"));
		project.addConductorAutoNum(QStringLiteral("R"), over_all);
		QCOMPARE(draw(d), QStringLiteral("W1"));
	}

		//A numbering which cannot go on gives its text again
	void aFixedTextStays()
	{
		QETProject project;
		wireRule(project);
		NumerotationContext fixed;
		fixed.addValue(QStringLiteral("string"), QStringLiteral("PE"));
		fixed.addValue(QStringLiteral("unitfolio"), 1, 0, 1);
		project.addConductorAutoNum(QStringLiteral("R"), fixed);
		Diagram *d = folio(project);
		QCOMPARE(draw(d), QStringLiteral("PE1"));
		QCOMPARE(draw(d), QStringLiteral("PE1"));
	}

		//A part counting down, and one whose step goes to 0 and back
	void anyStep()
	{
		QETProject project;
		wireRule(project);
		Diagram *d = folio(project);
		const auto step = [](int value, int by) {
			NumerotationContext out;
			out.addValue(QStringLiteral("string"), QStringLiteral("W"));
			out.addValue(QStringLiteral("unitfolio"), value, by, 10);
			return out;
		};
		project.addConductorAutoNum(QStringLiteral("R"), step(10, -1));
		QCOMPARE(draw(d), QStringLiteral("W10"));
		QCOMPARE(draw(d), QStringLiteral("W9"));
		edit(project, QStringLiteral("R"), step(8, 0));
		edit(project, QStringLiteral("R"), step(8, 1));
		QCOMPARE(draw(d), QStringLiteral("W11"));
	}

		//Byte and bit with a frozen wire, renumbered: no number twice
	void passesAFrozenByteAndBit()
	{
		QETProject project;
		wireRule(project);
		NumerotationContext bits;
		bits.addValue(QStringLiteral("unitfolio"), 1, 0, 1);
		bits.addValue(QStringLiteral("string"), QStringLiteral("."));
		bits.addValue(QStringLiteral("wrap"), 0, 1, 0, 3);
		project.addConductorAutoNum(QStringLiteral("R"), bits);
		Diagram *d = folio(project);
		for (int i = 0 ; i < 5 ; ++i) draw(d);
		for (Conductor *wire : d->conductors())
			wire->setFreezeLabel(wire->properties().text
					     == QLatin1String("2.1"));
		project.undoStack()->push(new RenumberConductorsCommand(
			&project, QStringLiteral("R"),
			RenumberConductorsCommand::plan(
				&project, QStringLiteral("R"), project.diagrams()),
			QStringLiteral("renumber")));
		for (int i = 0 ; i < 6 ; ++i) draw(d);
		QStringList texts;
		for (const Conductor *wire : d->conductors())
			texts << wire->properties().text;
		QCOMPARE(texts.size(), 11);
		QCOMPARE(texts.removeDuplicates(), 0);
	}

		//A symbol numbering of the same name counts on its own
	void leavesSymbolsAlone()
	{
		QETProject project;
		wireRule(project);
		project.addElementAutoNum(QStringLiteral("R"),
					  rule(QStringLiteral("K")));
		project.setCurrrentElementAutonum(QStringLiteral("R"));
		Diagram *d = folio(project);
		lookAt(d);
		QCOMPARE(draw(d), QStringLiteral("W1"));
		QCOMPARE(draw(d), QStringLiteral("W2"));

		Element *element = symbol(d, {600, 300});
		auto *step = new QUndoCommand();
		new AddGraphicsObjectCommand(element, d, element->pos(), step);
		element->setUpFormula(true, step);
		d->undoStack().push(step);
		QCOMPARE(element->actualLabel(), QStringLiteral("K1"));
	}
};

QET_APP_TEST_MAIN(tst_wirefoliocounter)
#include "tst_wirefoliocounter.moc"
