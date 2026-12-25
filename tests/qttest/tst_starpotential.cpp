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
#include "conductorautonumerotation.h"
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
#include "qetresult.h"
#include "ui/formulaassistantdialog.h"
#include "ui/potentialselectordialog.h"
#include "undocommand/linkelementcommand.h"
#include "undocommand/reportstarcommand.h"

#include <QDialogButtonBox>
#include <QDomDocument>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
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
			//"-" for a report with no wire
		if (numbers.first() != QLatin1String("-"))
			star.wires << wire(symbol(folio, QStringLiteral("simple"), 100, QStringLiteral("K0")),
							   source, numbers.first());
		for (int i = 1 ; i < numbers.size() ; ++i) {
			folio = project.addNewDiagram();
			Element *branch = symbol(folio, QStringLiteral("previous_report"), 100, QStringLiteral("24V"));
			star.branches << branch;
			if (numbers.at(i) == QLatin1String("-")) continue;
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
		QTest::addColumn<QString>("chosen");
		QTest::newRow("first branch differs") << QStringList{"24V", "1", "24V", "24V"} << "24V";
		QTest::newRow("last branch differs") << QStringList{"24V", "24V", "24V", "3"} << "24V";
		QTest::newRow("all differ") << QStringList{"24V", "1", "2", "3"} << "24V";
			//The branches with each other, not only with the source
		QTest::newRow("a branch chosen") << QStringList{"24V", "1", "2", "3"} << "2";
		QTest::newRow("source with no wire") << QStringList{"-", "1", "2", "2"} << "1";
		QTest::newRow("a branch with no wire") << QStringList{"24V", "-", "2", "3"} << "3";
	}
	void linkingKeepsEveryBranch()
	{
		QFETCH(QStringList, numbers);
		QFETCH(QString, chosen);
		QETProject project;
		Star star = draw(project, numbers);
		int asked = 0;
		bool found = false;
		QTimer answer;
		connect(&answer, &QTimer::timeout, this, [&]() {
			if (auto *dialog = qobject_cast<PotentialSelectorDialog *>(QApplication::activeModalWidget())) {
				++asked;
				for (auto *choice : dialog->findChildren<QRadioButton *>())
					if (choice->text().endsWith(QStringLiteral("Number: ") + chosen)) {
						choice->setChecked(true);
						found = true;
						break;
					}
					//Pressed as the user does: it is what applies the choice
				dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			}
		});
		answer.start(10);
		project.undoStack()->push(ReportStar::command(star.source, true));
		answer.stop();
		QCOMPARE(asked, 1);
		QVERIFY(found);
		QCOMPARE(star.source->linkedElements().size(), 3);
		for (const Conductor *wire : std::as_const(star.wires))
			QCOMPARE(wire->properties().text, chosen);
		for (Element *branch : std::as_const(star.branches))
			QCOMPARE(branch->linkedElements(), QList<Element *>{star.source});

		project.undoStack()->undo();
		QVERIFY(star.source->isFree());
		numbers.removeAll(QStringLiteral("-"));
		for (int i = 0 ; i < numbers.size() ; ++i)
			QCOMPARE(star.wires.at(i)->properties().text, numbers.at(i));
		project.undoStack()->redo();
		QCOMPARE(star.source->linkedElements().size(), 3);
	}

		/// One more report linked to a star that has its number: the star
		/// is one potential, with all its wires, and is proposed first
	void aBranchMoreMeetsTheWholeStar()
	{
		QETProject project;
		Star star = draw(project, {"24V", "24V", "24V", "24V", "24V", "24V"});
		project.undoStack()->push(ReportStar::command(star.source, true));
		QCOMPARE(star.source->linkedElements().size(), 5);
			//One folio kept its own number, as it may
		ConductorProperties own = star.wires.last()->properties();
		own.text = QStringLiteral("9");
		star.wires.last()->setProperties(own);

		Diagram *folio = project.addNewDiagram();
		Element *branch = symbol(folio, QStringLiteral("previous_report"), 100, QStringLiteral("24V"));
		Element *device = symbol(folio, QStringLiteral("simple"), 200, QStringLiteral("K8"));
		QList<Conductor *> added {wire(branch, device, QStringLiteral("7")),
								  wire(branch, symbol(folio, QStringLiteral("simple"), 300,
													  QStringLiteral("K9")), QStringLiteral("7"))};
		QStringList choices;
		QTimer answer;
		connect(&answer, &QTimer::timeout, this, [&]() {
			if (auto *dialog = qobject_cast<PotentialSelectorDialog *>(QApplication::activeModalWidget())) {
				for (auto *choice : dialog->findChildren<QRadioButton *>())
					choices << choice->text().left(1) + choice->text().section(QStringLiteral("Number: "), 1)
							+ (choice->isChecked() ? QStringLiteral("*") : QString());
				dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			}
		});
		answer.start(10);
		auto *link = new LinkElementCommand(star.source);
		link->setLinkedAfter(star.source->linkedElements() << branch);
		project.undoStack()->push(link);
		answer.stop();
		QCOMPARE(choices, QStringList({"624V*", "27"}));
		QCOMPARE(star.source->linkedElements().size(), 6);
		for (const Conductor *wire : std::as_const(added))
			QCOMPARE(wire->properties().text, QStringLiteral("24V"));
			//The star itself was not in question
		QCOMPARE(star.wires.last()->properties().text, QStringLiteral("9"));
	}

		/// Branches that say the same are one choice, and many choices are
		/// scrolled with the buttons in view
	void manyFoliosStayReadable()
	{
		QStringList numbers {"24V"};
		for (int i = 0 ; i < 39 ; ++i) numbers << QStringLiteral("24V");
		numbers << QStringLiteral("1");
		QETProject project;
		Star star = draw(project, numbers);
		QStringList choices;
		bool scrolled = true;
		QTimer answer;
		connect(&answer, &QTimer::timeout, this, [&]() {
			if (auto *dialog = qobject_cast<PotentialSelectorDialog *>(QApplication::activeModalWidget())) {
				for (auto *choice : dialog->findChildren<QRadioButton *>())
					choices << choice->text().section(QStringLiteral(" "), 0, 0);
				scrolled = dialog->findChild<QScrollArea *>() != nullptr;
				dialog->reject();
			}
		});
		answer.start(10);
		project.undoStack()->push(ReportStar::command(star.source, true));
		answer.stop();
		QCOMPARE(choices, QStringList({"40", "1"}));
		QVERIFY(!scrolled);

		for (int i = 0 ; i < star.wires.size() ; ++i) {
			ConductorProperties properties = star.wires.at(i)->properties();
			properties.text = QString::number(i);
			star.wires.at(i)->setProperties(properties);
		}
		PotentialSelectorDialog dialog(star.source);
		QCOMPARE(dialog.findChildren<QRadioButton *>().size(), 41);
		QVERIFY(dialog.findChild<QScrollArea *>());
		dialog.show();
		QVERIFY2(dialog.height() < 700, qPrintable(QString::number(dialog.height())));
			//At least three of them are in view, also when the size
			//remembered is the one of a choice between two
		dialog.resize(dialog.width(), 1);
		QVERIFY(dialog.findChild<QScrollArea *>()->viewport()->height()
				>= 3 * dialog.findChild<QRadioButton *>()->height());
		QVERIFY(dialog.findChild<QDialogButtonBox *>()->isVisible());
		QCOMPARE(star.source->linkedElements().size(), 40);
	}

		/// Folios with wires of two sections are one choice when their
		/// numbers agree
	void sectionsDoNotSplitTheChoices()
	{
		QETProject project;
		Star star = draw(project, {"24V", "24V", "24V", "24V", "1"});
		for (Element *branch : star.branches) {
			Conductor *thick = wire(branch, symbol(branch->diagram(), QStringLiteral("simple"), 300),
									branch == star.branches.last() ? QStringLiteral("1")
																   : QStringLiteral("24V"));
			ConductorProperties properties = thick->properties();
			properties.m_wire_section = QStringLiteral("2.5");
			thick->setProperties(properties);
		}
		QTimer answer;
		connect(&answer, &QTimer::timeout, this, []() {
			if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
				dialog->reject();
		});
		answer.start(10);
		project.undoStack()->push(ReportStar::command(star.source, true));
		answer.stop();
		QCOMPARE(star.source->linkedElements().size(), 4);
		PotentialSelectorDialog dialog(star.source);
		QStringList numbers;
		for (auto *choice : dialog.findChildren<QRadioButton *>())
			numbers << choice->text().section(QStringLiteral(" "), 0, 0) + QLatin1Char('x')
					   + choice->text().section(QStringLiteral("Number:"), 1).simplified();
		QCOMPARE(numbers, QStringList({"7x24V", "2x1"}));
	}

		/// A folio whose wire is drawn in another colour or line style is a
		/// choice of its own
	void aRedBranchIsAskedAbout_data()
	{
		QTest::addColumn<bool>("colour");
		QTest::newRow("colour") << true;
		QTest::newRow("line style") << false;
	}
	void aRedBranchIsAskedAbout()
	{
		QFETCH(bool, colour);
		QETProject project;
		Star star = draw(project, {"24V", "24V", "24V", "24V"});
		ConductorProperties properties = star.wires.last()->properties();
		if (colour) properties.color = Qt::red;
		else properties.style = Qt::DashLine;
		star.wires.last()->setProperties(properties);
		int choices = 0;
		QTimer answer;
		connect(&answer, &QTimer::timeout, this, [&choices]() {
			if (auto *dialog = qobject_cast<PotentialSelectorDialog *>(QApplication::activeModalWidget())) {
				choices = dialog->findChildren<QRadioButton *>().size();
				dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			}
		});
		answer.start(10);
		project.undoStack()->push(ReportStar::command(star.source, true));
		answer.stop();
		QCOMPARE(choices, 2);
		QCOMPARE(star.wires.last()->properties().color, star.wires.first()->properties().color);
		QCOMPARE(star.wires.last()->properties().style, star.wires.first()->properties().style);
	}

		/// The number chosen goes to the other wires. The section and the
		/// function, which differ in the potential chosen, go to none
	void aChoiceLeavesWhatDiffers_data()
	{
		QTest::addColumn<bool>("drawn");
		QTest::newRow("a wire is drawn") << true;
		QTest::newRow("two arrows are linked") << false;
	}
	void aChoiceLeavesWhatDiffers()
	{
		QFETCH(bool, drawn);
		const auto say = [](Conductor *wire, const QString &section, const QString &function) {
			ConductorProperties properties = wire->properties();
			properties.m_wire_section = section;
			properties.m_function = function;
			wire->setProperties(properties);
		};
		const auto said = [](const Conductor *wire) {
			const ConductorProperties p = wire->properties();
			return QStringList({p.text, p.m_wire_section, p.m_function}).join(QLatin1Char('/'));
		};
		QETProject project;
		Star pair = draw(project, {"24V", "1"});
		Diagram *folio = pair.source->diagram();
		Conductor *thick = wire(symbol(folio, QStringLiteral("simple"), 50), pair.source,
								QStringLiteral("24V"));
		say(pair.wires.first(), QStringLiteral("1.5"), QStringLiteral("feed"));
		say(thick, QStringLiteral("2.5"), QStringLiteral("return"));
		Conductor *other = pair.wires.last();
		if (drawn) {
			Element *hub = symbol(folio, QStringLiteral("simple"), 400);
			other = wire(hub, symbol(folio, QStringLiteral("simple"), 500), QStringLiteral("1"));
			say(other, QStringLiteral("4"), QStringLiteral("x"));
			auto *join = new Conductor(pair.source->terminals().first(), hub->terminals().last());
			folio->addItem(join);
			PotentialSelectorDialog dialog(join);
			QVERIFY(dialog.hasChoice());
			dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			QCOMPARE(join->properties().text, QStringLiteral("24V"));
			QVERIFY(join->properties().m_wire_section.isEmpty());
		} else {
			say(other, QStringLiteral("4"), QStringLiteral("x"));
			pair.source->linkToElement(pair.branches.first());
			QUndoCommand undo;
			PotentialSelectorDialog dialog(pair.source, &undo);
			QVERIFY(dialog.hasChoice());
			dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			undo.redo();
		}
		QCOMPARE(said(pair.wires.first()), QStringLiteral("24V/1.5/feed"));
		QCOMPARE(said(thick), QStringLiteral("24V/2.5/return"));
		QCOMPARE(said(other), QStringLiteral("24V/4/x"));
	}

		/// A star whose folios still have numbers of their own: a wire drawn
		/// on it takes the one it is drawn to, and nothing is asked
	void aWireDrawnOnAMixedStarTakesTheNearest()
	{
		QETProject project;
		Star star = draw(project, {"48V", "48V", "24V", "24V"});
		QTimer answer;
		int asked = 0;
		connect(&answer, &QTimer::timeout, this, [&asked]() {
			if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
				++asked;
				dialog->reject();
			}
		});
		answer.start(10);
		project.undoStack()->push(ReportStar::command(star.source, true));
		QCOMPARE(asked, 1);
		QCOMPARE(star.source->linkedElements().size(), 3);
		asked = 0;
		for (int i = 0 ; i < star.branches.size() ; ++i) {
			Element *branch = star.branches.at(i);
			Conductor *drawn = wire(branch, symbol(branch->diagram(), QStringLiteral("simple"), 300,
												   QStringLiteral("M1")), QString());
			ConductorAutoNumerotation(drawn, branch->diagram()).numerate();
			QCOMPARE(drawn->properties().text, i == 0 ? QStringLiteral("48V") : QStringLiteral("24V"));
		}
		QCOMPARE(asked, 0);
		QCOMPARE(star.wires.at(0)->properties().text, QStringLiteral("48V"));
		QCOMPARE(star.wires.at(3)->properties().text, QStringLiteral("24V"));
	}

		/// Two arrows linked one to one: asked whenever their wires do not
		/// all agree, also when the two next to the join do
	void twoArrowsAreAskedAsBefore_data()
	{
		QTest::addColumn<QString>("second");
		QTest::addColumn<QString>("formula");
		QTest::newRow("another number behind") << "6" << "";
		QTest::newRow("another formula behind") << "5" << "X";
	}
	void twoArrowsAreAskedAsBefore()
	{
		QFETCH(QString, second);
		QFETCH(QString, formula);
		QETProject project;
		Star pair = draw(project, {"5", "5"});
		Conductor *more = wire(symbol(pair.source->diagram(), QStringLiteral("simple"), 50,
									  QStringLiteral("K7")), pair.source, second);
		ConductorProperties properties = more->properties();
		properties.m_formula = formula;
		more->setProperties(properties);
		pair.source->linkToElement(pair.branches.first());
		PotentialSelectorDialog dialog(pair.source);
		QVERIFY(dialog.hasChoice());
		QCOMPARE(dialog.findChildren<QRadioButton *>().size(), 2);
	}

		/// A file another program wrote may name a link on one side only,
		/// whichever side that is
	void theDatabaseFollowsALinkOfOneSide()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("pair.qetdb"));
		QStringList reports;
		{
			QETProject project;
			Star pair = draw(project, {"1", "1"});
			pair.source->linkToElement(pair.branches.first());
			reports << pair.source->uuid().toString() << pair.branches.first()->uuid().toString();
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		const QString name = QStringLiteral("one_side");
		{
			QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
			db.setDatabaseName(path);
			QVERIFY(db.open());
			QCOMPARE(projectDataBase::potentialGroupsOf(db).count, 1);
			for (const QString &side : std::as_const(reports)) {
				QVERIFY(db.transaction());
				QSqlQuery query(db);
				QVERIFY(query.exec(QStringLiteral("DELETE FROM link WHERE element_uuid = '%1'").arg(side)));
				QCOMPARE(query.numRowsAffected(), 1);
				QCOMPARE(projectDataBase::potentialGroupsOf(db).count, 1);
				query.finish();
				QVERIFY(db.rollback());
			}
			db.close();
		}
		QSqlDatabase::removeDatabase(name);
	}

		/// The source without a wire: the database joins its branches too
	void theDatabaseFollowsAnUnwiredSource()
	{
		QETProject project;
		Star star = draw(project, {"-", "24V", "24V", "24V"});
		project.undoStack()->push(ReportStar::command(star.source, true));
		QVERIFY(project.dataBase()->potentialTypeMismatches().isEmpty());
		QSet<QUuid> all;
		for (Conductor *wire : std::as_const(star.wires)) all << wire->uuid();
		QCOMPARE(all.size(), 3);
		for (Conductor *wire : std::as_const(star.wires)) {
			QCOMPARE(wire->relatedPotentialConductors(), others(star.wires, wire));
			QCOMPARE(project.dataBase()->potentialWires(wire->uuid()).value_or(QSet<QUuid>()), all);
		}
	}

		/// A project just opened, with one folio built: the wire there finds
		/// those of every folio of the star
	void aStarOnFoliosNotBuiltYet()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("star.qetdb"));
		QSet<QUuid> all;
		QUuid first;
		{
			QETProject project;
			Star star = draw(project, {"24V", "24V", "24V", "24V"});
			project.undoStack()->push(ReportStar::command(star.source, true));
			for (Conductor *wire : std::as_const(star.wires)) all << wire->uuid();
			first = star.wires.at(1)->uuid();
				//A .qet with a star has all its folios built when opened,
				//a .qetdb leaves them until they are needed
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		const QByteArray previous = qgetenv("QET_EAGER_FOLIOS");
		qputenv("QET_EAGER_FOLIOS", "0");
		QETProject project(path);
		if (previous.isNull()) qunsetenv("QET_EAGER_FOLIOS");
		else qputenv("QET_EAGER_FOLIOS", previous);
		QCOMPARE(project.state(), QETProject::Ok);
		Diagram *folio = project.folios().at(1);
		project.buildFolios({folio});
		QVERIFY(project.unloadedFolioCount() > 0);
		Conductor *wire = nullptr;
		for (Conductor *c : folio->conductors())
			if (c->uuid() == first) wire = c;
		QVERIFY(wire);
		QSet<QUuid> found {first};
		for (const Conductor *c : wire->relatedPotentialConductors()) found << c->uuid();
		QCOMPARE(found, all);
	}

		/// The chosen number has a formula a folio report cannot carry: the
		/// one typed in its place is for every wire of the star
	void theFormulaTypedIsForEveryWire()
	{
		QETProject project;
		Star star = draw(project, {"24V", "1", "2", "3"});
		ConductorProperties properties = star.wires.first()->properties();
		properties.m_formula = QStringLiteral("X%id");
		star.wires.first()->setProperties(properties);
		const QString shown = star.wires.first()->properties().text;
		bool typed = false;
			//A timer does not fire again while its own slot waits for a
			//dialog, so the second dialog has one of its own
		QTimer type;
		connect(&type, &QTimer::timeout, this, [&typed]() {
			if (auto *assistant = qobject_cast<FormulaAssistantDialog *>(QApplication::activeModalWidget())) {
				typed = true;
				assistant->setFormula(QStringLiteral("N1"));
				assistant->accept();
			}
		});
		type.start(10);
		QTimer answer;
		connect(&answer, &QTimer::timeout, this, [&]() {
			if (auto *dialog = qobject_cast<PotentialSelectorDialog *>(QApplication::activeModalWidget())) {
				for (auto *choice : dialog->findChildren<QRadioButton *>())
					if (choice->text().endsWith(QStringLiteral("Number: ") + shown))
						choice->setChecked(true);
				dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			}
		});
		answer.start(10);
		project.undoStack()->push(ReportStar::command(star.source, true));
		answer.stop();
		QVERIFY(typed);
		for (const Conductor *wire : std::as_const(star.wires))
			QCOMPARE(wire->properties().m_formula, QStringLiteral("N1"));
	}

		/// A wire drawn to the unwired source of a star: its number is one
		/// of the choices, whichever branch has the wire
	void aWireDrawnToAStarOffersItsNumber()
	{
		QETProject project;
		Star star = draw(project, {"-", "-", "24V", "24V"});
		project.undoStack()->push(ReportStar::command(star.source, true));
		QCOMPARE(star.source->linkedElements().size(), 3);
		Diagram *folio = star.source->diagram();
		Element *node = symbol(folio, QStringLiteral("terminal"), 400);
		QVERIFY(node);
		wire(symbol(folio, QStringLiteral("simple"), 500, QStringLiteral("K9")), node, QStringLiteral("B"));
		Conductor *drawn = wire(node, star.source, QString());
		PotentialSelectorDialog dialog(drawn);
		QStringList choices;
		for (const auto *choice : dialog.findChildren<QRadioButton *>())
			choices << choice->text().section(QStringLiteral("Number: "), 1);
		choices.sort();
		QCOMPARE(choices, QStringList({"24V", "B"}));
	}
};

QET_APP_TEST_MAIN(tst_starpotential)
#include "tst_starpotential.moc"
