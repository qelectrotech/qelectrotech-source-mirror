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
#include "conductorproperties.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "duplicatelabels.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/reportelement.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "ui/potentialselectordialog.h"
#include "undocommand/reportstarcommand.h"

#include <QDomDocument>
#include <QRadioButton>
#include <QTimer>
#include <QUndoStack>

/**
	A star folio report joins the wires of every report it is linked to:
	whichever wire of the potential is asked, all the others are found,
	and linking a star asks for one number without letting go of a link.
*/
class tst_starpotential : public QObject
{
	Q_OBJECT

		/// A symbol of @p kind with a terminal at the top and at the bottom
	static Element *symbol(Diagram *diagram, const QString &kind, qreal x,
						   const QString &label = QString())
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		const QString path = QStringLiteral("import/%1.elmt").arg(kind);
		if (!collection->exist(path)) {
			QDomDocument definition;
			definition.setContent(
				QString(R"(<definition type="element" link_type="%1" uuid="%2" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test</name></names>
<kindInformations><kindInformation name="type">generic</kindInformation></kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"/><terminal x="0" y="20" orientation="s" uuid="%4"/>
</description></definition>)")
					.arg(kind, QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), kind,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://") + path, diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(x, 200);
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		element->setElementInformations(info);
		return element;
	}

	static Conductor *wire(Element *a, Element *b, const QString &number)
	{
		auto *conductor = new Conductor(a->terminals().last(), b->terminals().first());
		a->diagram()->addItem(conductor);
		ConductorProperties properties = conductor->properties();
		properties.text = number;
		conductor->setProperties(properties);
		return conductor;
	}

		/// One source and a branch on each of three other folios, each with
		/// a wire to a device: K0 at the source, K1 to K3 at the branches
	struct Star {
		ReportElement *source = nullptr;
		QList<Element *> branches;
		QList<Conductor *> wires;   ///< the source's first
	};

	static Star draw(QETProject &project, const QStringList &numbers)
	{
		Star star;
		Diagram *folio = project.addNewDiagram();
		Element *source = symbol(folio, QStringLiteral("next_report"), 200, QStringLiteral("24V"));
		star.source = qobject_cast<ReportElement *>(source);
		star.wires << wire(symbol(folio, QStringLiteral("simple"), 100, QStringLiteral("K0")),
						   source, numbers.first());
		for (int i = 1 ; i < numbers.size() ; ++i) {
			folio = project.addNewDiagram();
			Element *branch = symbol(folio, QStringLiteral("previous_report"), 100, QStringLiteral("24V"));
			star.branches << branch;
			star.wires << wire(branch, symbol(folio, QStringLiteral("simple"), 200,
											  QStringLiteral("K%1").arg(i)), numbers.at(i));
		}
		return star;
	}

	static QSet<Conductor *> others(const QList<Conductor *> &wires, Conductor *wire)
	{
		QSet<Conductor *> set(wires.begin(), wires.end());
		set.remove(wire);
		return set;
	}

private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }

		/// Asked from the source or from any branch, the potential is the
		/// same, and the one the project database gives
	void everyWireFindsAllTheOthers()
	{
		QETProject project;
		Star star = draw(project, {"24V", "24V", "24V", "24V"});
		QVERIFY(star.source);
		project.undoStack()->push(ReportStar::command(star.source, true));
		QCOMPARE(star.source->linkedElements().size(), 3);
			//A check writes the links still held back to the database
		QVERIFY(project.dataBase()->potentialTypeMismatches().isEmpty());
		QSet<QUuid> all;
		for (Conductor *wire : std::as_const(star.wires)) all << wire->uuid();
		for (Conductor *wire : std::as_const(star.wires)) {
			QCOMPARE(wire->relatedPotentialConductors(), others(star.wires, wire));
			QCOMPARE(project.dataBase()->potentialWires(wire->uuid()).value_or(QSet<QUuid>()), all);
				//Neither on one folio only nor when reports are not followed
			QVERIFY(wire->relatedPotentialConductors(false).isEmpty());
			QVERIFY(wire->relatedPotentialConductors(true, nullptr, false, true).isEmpty());
		}
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
	}

		/// A wire going to a branch goes to the source, not to the other
		/// branches: a terminal plan names one place, as before
	void aWireGoesToItsOwnPartner()
	{
		QETProject project;
		Star star = draw(project, {"24V", "24V", "24V", "24V"});
		project.undoStack()->push(ReportStar::command(star.source, true));
		for (Element *branch : std::as_const(star.branches))
			QCOMPARE(linkedReportTerminals(branch->terminals().first()), star.source->terminals());
		QCOMPARE(linkedReportTerminals(star.source->terminals().first()),
				 star.source->linkedElements().first()->terminals());
	}

		/// Two reports linked one to one stay as they were
	void onePartnerIsUnchanged()
	{
		QETProject project;
		Star pair = draw(project, {"1", "1"});
		pair.source->linkToElement(pair.branches.first());
		QCOMPARE(pair.wires.at(0)->relatedPotentialConductors(), others(pair.wires, pair.wires.at(0)));
		QCOMPARE(pair.wires.at(1)->relatedPotentialConductors(), others(pair.wires, pair.wires.at(1)));
		QCOMPARE(relatedPotentialTerminal(pair.source->terminals().first()),
				 pair.branches.first()->terminals());
	}

		/// Wires with several numbers made one potential by a star: the
		/// number is asked for once, every wire takes it, and every branch
		/// stays linked. One undo step gives it all back
	void linkingKeepsEveryBranch_data()
	{
		QTest::addColumn<QStringList>("numbers");
		QTest::newRow("first branch differs") << QStringList{"24V", "1", "24V", "24V"};
		QTest::newRow("last branch differs") << QStringList{"24V", "24V", "24V", "3"};
		QTest::newRow("all differ") << QStringList{"24V", "1", "2", "3"};
	}
	void linkingKeepsEveryBranch()
	{
		QFETCH(QStringList, numbers);
		QETProject project;
		Star star = draw(project, numbers);
		int asked = 0;
		QTimer answer;
		connect(&answer, &QTimer::timeout, this, [&asked]() {
			if (auto *dialog = qobject_cast<PotentialSelectorDialog *>(QApplication::activeModalWidget())) {
				++asked;
					//The first choice is the wires of the star itself
				for (auto *choice : dialog->findChildren<QRadioButton *>())
					if (choice->text().contains(QStringLiteral("24V"))
						&& !choice->text().contains(QStringLiteral("Number: 1"))) {
						choice->setChecked(true);
						break;
					}
				dialog->accept();
			}
		});
		answer.start(10);
		project.undoStack()->push(ReportStar::command(star.source, true));
		answer.stop();
		QCOMPARE(asked, 1);
		QCOMPARE(star.source->linkedElements().size(), 3);
		for (Element *branch : std::as_const(star.branches))
			QCOMPARE(branch->linkedElements(), QList<Element *>{star.source});

		project.undoStack()->undo();
		QVERIFY(star.source->isFree());
		for (int i = 0 ; i < numbers.size() ; ++i)
			QCOMPARE(star.wires.at(i)->properties().text, numbers.at(i));
		project.undoStack()->redo();
		QCOMPARE(star.source->linkedElements().size(), 3);
	}
};

QET_APP_TEST_MAIN(tst_starpotential)
#include "tst_starpotential.moc"
