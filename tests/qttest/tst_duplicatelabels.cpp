// SPDX-License-Identifier: GPL-2.0-or-later
#include "ElementsCollection/elementscollectionwidget.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "container/qetzwriter.h"
#include "duplicatelabels.h"
#include "elementspanel.h"
#include "elementspanelwidget.h"
#include "factory/elementfactory.h"
#include "projectcheck/checksettings.h"
#include "projectview.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetmessagebox.h"
#include "qetproject.h"
#include "ui/duplicatelabelsdialog.h"
#include "undocommand/removediagramcommand.h"
#include "utils/qetsettings.h"

#include <QCheckBox>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopeGuard>
#include <QTimer>
#include <QTranslator>
#include <QTreeView>
#include <QTreeWidget>

class tst_duplicatelabels : public QObject
{
	Q_OBJECT
	QTemporaryDir m_definitions;
	int			  m_position = 0;
	bool		  m_by_designation = true;

	Element* symbol(
		Diagram*	   diagram,
		const QString& kind	 = "simple",
		const QString& label = {})
	{
		const QString path = m_definitions.filePath(kind + ".elmt");
		if (! QFile::exists(path))
		{
			QFile file(path);
			if (! file.open(QIODevice::WriteOnly)) return nullptr;
			file.write(
				QString(
					R"(<definition type="element" link_type="%1" uuid="%2" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test symbol</name></names>
<kindInformations><kindInformation name="type">%5</kindInformation></kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"%6/><terminal x="0" y="20" orientation="s" uuid="%4"%6/>
</description></definition>)")
					.arg(
						kind == "pipe" ? "simple" : kind,
						QUuid::createUuid().toString(),
						QUuid::createUuid().toString(),
						QUuid::createUuid().toString(),
						kind == "slave"	   ? "simple" :
						kind == "terminal" ? "generic" :
											 "coil",
						kind == "pipe" ? " medium=\"pipe\"" : "")
					.toUtf8());
		}
		auto* collection = diagram->project()->embeddedElementCollection();
		if (! collection->exist("import/" + kind + ".elmt"))
		{
			QFile		 file(path);
			QDomDocument definition;
			if (! file.open(QIODevice::ReadOnly)
				|| ! definition.setContent(&file))
				return nullptr;
			if (! collection->addElementDefinition(
					"import",
					kind,
					definition.documentElement()))
				return nullptr;
		}
		int		 state	 = 0;
		Element* element = ElementFactory::Instance()->createElement(
			ElementsLocation(
				"embed://import/" + kind + ".elmt",
				diagram->project()),
			nullptr,
			&state);
		if (state || ! element) return nullptr;
		diagram->addItem(element);
		const int position = m_position++;
		element->setPos(100 + 80 * (position % 8), 150 + 100 * (position / 8));
		setLabel(element, label);
		return element;
	}

	static void setLabel(Element* element, const QString& label)
	{
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
	}

	static void exclude(Element* element, const QString& flag)
	{
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("exclude_from_bom"), flag);
		element->setElementInformations(info);
	}

	static Conductor* wire(Element* a, Element* b, const QString& label)
	{
		auto* conductor =
			new Conductor(a->terminals().last(), b->terminals().first());
		a->diagram()->addItem(conductor);
		auto properties = conductor->properties();
		properties.text = label;
		conductor->setProperties(properties);
		return conductor;
	}

	Conductor* isolated(Diagram* diagram, const QString& label)
	{
		return wire(symbol(diagram), symbol(diagram), label);
	}

	static void
	setPlace(Diagram* diagram, const QString& plant, const QString& location)
	{
		auto block	  = diagram->border_and_titleblock.exportTitleBlock();
		block.plant	  = plant;
		block.locmach = location;
		diagram->border_and_titleblock.importTitleBlock(block);
	}

	// Close @p project from the editor as the user does, discarding its
	// changes if asked, and wait until it is deleted.
	static bool closeInEditor(QETProject* project)
	{
		if (! project) return true;
		QPointer<QETProject> closing(project);
		QTimer				 discard;
		QObject::connect(
			&discard,
			&QTimer::timeout,
			[]()
			{
				auto* box = qobject_cast<QMessageBox*>(
					QApplication::activeModalWidget());
				if (auto* button =
						box ? box->button(QMessageBox::Discard) : nullptr)
					button->click();
			});
		discard.start(20);
		QetAppTest::editor()->closeProject(project);
		discard.stop();
		return QTest::qWaitFor([&closing]() { return closing.isNull(); });
	}

	// The editor's element collection, loaded on worker threads 250 ms after
	// the editor is first activated, has finished loading.
	static bool collectionLoaded()
	{
		auto* collection =
			QetAppTest::editor()->findChild<ElementsCollectionWidget*>();
		if (! collection) return false;
		for (QTreeView* view : collection->findChildren<QTreeView*>())
			if (! view->model() || ! view->isEnabled()) return false;
		return true;
	}

  private slots:
	void initTestCase()
	{
		QVERIFY(m_definitions.isValid());
		QETProject::setBackupEnabled(false);
		QET::QetMessageBox::setNonInteractive(true);
		// The dialog cases here are about QET's links; the designation rule
		// has its own case, which turns it on itself.
		m_by_designation = QetSettings::duplicateLabelsByDesignation();
		QetSettings::setDuplicateLabelsByDesignation(false);
		// What the app does 250 ms after the project tree is first shown.
		// Until then the tree holds no project: the editor would select
		// items of the projects these cases open outside of it, and
		// closing a project would leave the tree pointing at freed items.
		auto* panel = QetAppTest::editor()->findChild<ElementsPanelWidget*>();
		QVERIFY(panel);
		panel->elementsPanel().reload();
		// Activated now, the editor starts loading its element collection
		// before the first case rather than during any of them.
		QetAppTest::editor()->activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(QetAppTest::editor()));
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		for (const QString& kind :
			 {"simple",
			  "master",
			  "slave",
			  "terminal",
			  "next_report",
			  "previous_report"})
		{
			auto* element = symbol(diagram, kind);
			QVERIFY(element);
			QCOMPARE(element->terminals().size(), 2);
		}
	}

	void init() { m_position = 0; }

	// The editor ends without the projects these cases opened in it
	// (QetAppTest::diagram()), as the user leaves it before quitting, and
	// with its element collection loaded: worker threads still loading it
	// when the application ends would use it after it is gone.
	void cleanupTestCase()
	{
		QetSettings::setDuplicateLabelsByDesignation(m_by_designation);
		for (ProjectView* view : QetAppTest::editor()->openedProjects())
			QVERIFY(closeInEditor(view->project()));
		QVERIFY(QetAppTest::editor()->openedProjects().isEmpty());
		QVERIFY(QTest::qWaitFor(collectionLoaded, 300000));
	}

	void isolatedSignalsAcrossSheets()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   a	  = isolated(first, "W1");
		auto*	   b	  = isolated(second, "W1");
		const auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().kind, DuplicateLabels::Kind::Signal);
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 2);
		QCOMPARE(groups.first().occurrences.first().item.data(), a);
		QCOMPARE(groups.first().occurrences.last().item.data(), b);
	}

	void signalsPerPlant()
	{
			//Numbered per installation: 101 in =FACTORY
			//and 101 in =SILO are two wires, two 101 in =SILO a duplicate
		QETProject project;
		auto*	   factory = project.addNewDiagram();
		auto*	   silo	   = project.addNewDiagram();
		auto*	   silo2   = project.addNewDiagram();
		setPlace(factory, "FACTORY", {});
		setPlace(silo, "SILO", {});
		setPlace(silo2, "SILO", "CP2");
		isolated(factory, "101");
		auto* a = isolated(silo, "101");
		isolated(factory, "102");
		auto* b = isolated(silo2, "102");
		isolated(silo, "103");

			//Project-wide, as before: 101 and 102 clash, and no group has a place
		auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 2);
		for (const auto& group : groups)
			QVERIFY(group.place.isEmpty());

			//Per plant: 101 and 102 are fine across plants
		groups = DuplicateLabels::find(
			&project, Qt::CaseSensitive,
			DuplicateLabels::ComponentRule::LinkedOnly,
			DuplicateLabels::SignalScope::Plant);
		QVERIFY(groups.isEmpty());

			//...and clash within one, whatever the location
		isolated(silo2, "101");
		groups = DuplicateLabels::find(
			&project, Qt::CaseSensitive,
			DuplicateLabels::ComponentRule::LinkedOnly,
			DuplicateLabels::SignalScope::Plant);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().label, QString("101"));
		QCOMPARE(groups.first().place, QString("=SILO"));
		QCOMPARE(groups.first().occurrences.first().item.data(), a);
		Q_UNUSED(b)
	}

	void reportLinksAreOneSignal()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   out	  = symbol(first, "next_report");
		auto*	   in	  = symbol(second, "previous_report");
		wire(symbol(first), out, "24V");
		wire(in, symbol(second), "24V");
		out->linkToElement(in);
		QVERIFY(! out->isFree());
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		isolated(second, "24V");
		auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 3);
		out->unlinkAllElements();
		groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.first().entity_count, 3);
	}

	void connectedSegmentsAndSeparatedTerminals()
	{
		QETProject project;
		auto*	   diagram	= project.addNewDiagram();
		auto*	   terminal = symbol(diagram, "terminal");
		wire(symbol(diagram), terminal, "W7");
		wire(terminal, symbol(diagram), "W7");
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		auto info = terminal->elementInformations();
		info.addValue(
			QStringLiteral("potential_isolating"),
			QStringLiteral("true"));
		terminal->setElementInformations(info);
		const auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().entity_count, 2);
	}

	// One potential, two numbers: what find() cannot see, as each number
	// is on one potential only.
	void severalNumbersOnOnePotential()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		auto*	   middle  = symbol(diagram, "terminal");
		auto*	   first   = wire(symbol(diagram), middle, "102");
		auto*	   second  = wire(middle, symbol(diagram), "101");
		isolated(diagram, "103");
		QVERIFY(DuplicateLabels::find(&project).isEmpty());

		auto groups = DuplicateLabels::severalNumbers(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().label, QString("101, 102"));
		QCOMPARE(groups.first().entity_count, 1);
		QCOMPARE(groups.first().occurrences.size(), 2);
		QCOMPARE(groups.first().occurrences.at(0).item.data(), first);
		QCOMPARE(groups.first().occurrences.at(1).item.data(), second);

		// A separation made on purpose: two signals, two numbers
		auto info = middle->elementInformations();
		info.addValue(
			QStringLiteral("potential_isolating"),
			QStringLiteral("true"));
		middle->setElementInformations(info);
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
	}

	// No number, the "_" of a new wire, spaces and a single-line wire are
	// no other number; letter case is one if asked for.
	void whatIsNotAnotherNumber()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		auto*	   middle  = symbol(diagram, "terminal");
		wire(symbol(diagram), middle, "L1");
		auto* other		 = wire(middle, symbol(diagram), {});
		auto  properties = other->properties();
		for (const QString& text : {"", "_", " L1 "})
		{
			properties.text = text;
			other->setProperties(properties);
			QVERIFY2(
				DuplicateLabels::severalNumbers(&project).isEmpty(),
				qPrintable(text));
		}
		properties.text = "l1";
		other->setProperties(properties);
		QCOMPARE(DuplicateLabels::severalNumbers(&project).size(), 1);
		QVERIFY(DuplicateLabels::severalNumbers(
					&project, Qt::CaseInsensitive).isEmpty());
		properties.text = "L2";
		properties.type = ConductorProperties::Single;
		other->setProperties(properties);
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
	}

	// Through a folio report, one place per number and folio; a formula
	// with the folio's number reads differently on each and is one number.
	void severalNumbersAcrossSheets()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		first->border_and_titleblock.setFolio("1");
		second->border_and_titleblock.setFolio("2");
		auto* out  = symbol(first, "next_report");
		auto* in   = symbol(second, "previous_report");
		auto* node = symbol(second, "terminal");
		auto* a	   = wire(symbol(first), out, "24V");
		auto* b	   = wire(in, node, "25V");
		auto* c	   = wire(node, symbol(second), "25V");
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
		out->linkToElement(in);
		auto groups = DuplicateLabels::severalNumbers(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().label, QString("24V, 25V"));
		QCOMPARE(groups.first().occurrences.size(), 2);
		QCOMPARE(groups.first().occurrences.first().item.data(), a);

		// The number on the fewest wires leads, here on the second folio
		auto single	 = a->properties();
		single.text	 = "25V";
		a->setProperties(single);
		single		 = c->properties();
		single.text	 = "24V";
		c->setProperties(single);
		groups = DuplicateLabels::severalNumbers(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().occurrences.size(), 3);
		QCOMPARE(groups.first().occurrences.at(0).item.data(), c);
		QCOMPARE(groups.first().occurrences.at(1).item.data(), a);

		for (Conductor* part : {a, b, c})
		{
			auto properties		 = part->properties();
			properties.m_formula = "%F-7";
			part->setProperties(properties);
		}
		QCOMPARE(DuplicateLabels::displayedLabel(a), QString("1-7"));
		QCOMPARE(DuplicateLabels::displayedLabel(b), QString("2-7"));
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
	}

	// A typed or frozen text beside a formula, on two folios
	void aTypedNumberBesideAFormula()
	{
		QETProject project;
		auto* first	 = project.addNewDiagram();
		auto* second = project.addNewDiagram();
		first->border_and_titleblock.setFolio("1");
		second->border_and_titleblock.setFolio("2");
		auto* out = symbol(first, "next_report");
		auto* in  = symbol(second, "previous_report");
		auto* a	  = wire(symbol(first), out, "2-7");
		auto* b	  = wire(in, symbol(second), {});
		out->linkToElement(in);
		auto properties		 = b->properties();
		properties.m_formula = "%F-7";
		b->setProperties(properties);
		QCOMPARE(DuplicateLabels::displayedLabel(b), QString("2-7"));
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());

		// 1-7 is typed on the first folio, the second one shows 2-7
		auto typed = a->properties();
		typed.text = "1-7";
		a->setProperties(typed);
		const auto groups = DuplicateLabels::severalNumbers(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().label, QString("1-7, 2-7"));

		// One formula, frozen on one folio as it reads there
		typed.m_formula = "%F-7";
		a->setProperties(typed);
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
		properties.text = "2-7";
		b->setProperties(properties);
		b->setFreezeLabel(true);
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
		// Frozen as 2-7, its folio is 3 now
		second->border_and_titleblock.setFolio("3");
		QCOMPARE(DuplicateLabels::displayedLabel(b), QString("2-7"));
		QCOMPARE(DuplicateLabels::severalNumbers(&project).size(), 1);
	}

	// The folios show two numbers, though each wire reads like another one
	// somewhere else.
	void numbersThatOnlySeemTheSame()
	{
		QETProject project;
		QList<Diagram*>	  folios;
		QList<Conductor*> wires;
		for (const QString& number : {"1", "2", "3"})
		{
			folios << project.addNewDiagram();
			folios.last()->border_and_titleblock.setFolio(number);
		}
		auto* source = symbol(folios.first(), "next_report");
		auto* node	 = symbol(folios.first(), "terminal");
		wires << wire(node, source, {});
		source->setReportStar(true);
		for (int i : {1, 2})
		{
			auto* branch = symbol(folios.at(i), "previous_report");
			wires << wire(branch, symbol(folios.at(i)), {});
			source->linkToElement(branch);
		}
		const auto set =
			[](Conductor* on, const QString& text, const QString& formula)
		{
			auto properties		 = on->properties();
			properties.text		 = text;
			properties.m_formula = formula;
			on->setProperties(properties);
		};
		const auto numbers = [&project]()
		{
			const auto groups = DuplicateLabels::severalNumbers(&project);
			return groups.isEmpty() ? QString() : groups.first().label;
		};
		for (Conductor* each : std::as_const(wires)) set(each, {}, "%F-7");
		QCOMPARE(numbers(), QString());

		// 2-7, as the formula reads on folio 2, typed on folio 1 or 3
		auto* typed = wire(symbol(folios.first()), node, "2-7");
		QCOMPARE(numbers(), QString("1-7, 2-7, 3-7"));
		set(typed, "1-7", {});
		QCOMPARE(numbers(), QString());
		set(wires.last(), "2-7", {});
		QCOMPARE(numbers(), QString("1-7, 2-7"));

		// Two formulas which are both empty on the first folio
		set(typed, {}, {});
		set(wires.at(0), {}, {});
		set(wires.at(1), {}, "%M");
		set(wires.at(2), {}, "%LM");
		setPlace(folios.at(1), "A", {});
		setPlace(folios.at(2), {}, "B");
		QCOMPARE(numbers(), QString("A, B"));
		set(typed, "A", {});
		QCOMPARE(numbers(), QString("A, B"));

		// The cable and the kind of wire, as the folio shows them
		set(typed, {}, {});
		for (int i : {1, 2})
		{
			auto properties				= wires.at(i)->properties();
			properties.m_formula		= "%wb-7%wt";
			properties.m_cable			= QStringLiteral("W%1").arg(i);
			properties.m_conductor_type = "H07V-K";
			wires.at(i)->setProperties(properties);
			wires.at(i)->refreshText();
			QCOMPARE(
				DuplicateLabels::displayedLabel(wires.at(i)),
				wires.at(i)->properties().text);
		}
		QCOMPARE(numbers(), QString("W1-7H07V-K, W2-7H07V-K"));
	}

	// Accepted, the numbers of a potential stay accepted when wires come
	// and go or the folios are numbered differently.
	void acceptedNumbersStayAccepted()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		first->border_and_titleblock.setFolio("1");
		second->border_and_titleblock.setFolio("2");
		auto* out  = symbol(first, "next_report");
		auto* in   = symbol(second, "previous_report");
		auto* node = symbol(second, "terminal");
		out->linkToElement(in);
		wire(symbol(first), out, "A9");
		const QList<Conductor*> numbered {
			wire(in, node, {}), wire(node, symbol(second), {})};
		for (Conductor* each : numbered)
		{
			auto properties		 = each->properties();
			properties.m_formula = "%F-7";
			each->setProperties(properties);
		}
		const auto kind	   = ProjectCheck::Kind::SeveralNumbers;
		const auto finding = [&project, kind]()
		{ return ProjectCheck::run(&project, kind).findings.value(0); };
		const auto isAccepted = [&]()
		{
			const auto accepted = CheckSettings::acceptedFindings(&project);
			return accepted.contains(
				CheckSettings::findingId(kind, finding(), accepted));
		};
		QCOMPARE(finding().places.size(), 2);
		QVERIFY(! isAccepted());
		CheckSettings::acceptFinding(
			&project, CheckSettings::findingId(kind, finding()), {});
		QVERIFY(isAccepted());

		// Twenty wires more: one of them sorts before those there were
		// (if not, once in two million runs, this tests a little less)
		const QUuid		  by = finding().one_of.first();
		QList<Conductor*> more;
		for (int i = 0; i < 20; ++i)
			more << wire(node, symbol(second), i % 2 ? "A9" : "a9");
		QVERIFY(isAccepted());
		for (Conductor* each : std::as_const(more))
			if (each->uuid() != by) delete each;
		QVERIFY(isAccepted());

		second->border_and_titleblock.setFolio("5");
		QVERIFY(finding().text.contains("5-7"));
		QVERIFY(isAccepted());

		// Another number is another finding, and so is another potential
		auto* other = wire(node, symbol(second), "B1");
		QVERIFY(! isAccepted());
		delete other;
		QVERIFY(isAccepted());
		auto* apart = symbol(first, "terminal");
		wire(symbol(first), apart, "A9");
		auto* formula		 = wire(apart, symbol(first), {});
		auto  properties	 = formula->properties();
		properties.m_formula = "%F-7";
		formula->setProperties(properties);
		const auto accepted = CheckSettings::acceptedFindings(&project);
		int		   hidden	= 0;
		const auto result	= ProjectCheck::run(&project, kind);
		QCOMPARE(result.findings.size(), 2);
		for (const auto& each : result.findings)
			hidden += accepted.contains(
				CheckSettings::findingId(kind, each, accepted));
		QCOMPARE(hidden, 1);

		// Both accepted, then joined: taken back once is taken back
		for (const auto& each : result.findings)
			CheckSettings::acceptFinding(
				&project, CheckSettings::findingId(kind, each), {});
		wire(apart, out, "A9");
		QCOMPARE(ProjectCheck::run(&project, kind).findings.size(), 1);
		QVERIFY(isAccepted());
		CheckSettings::unacceptFinding(&project, kind, finding());
		QVERIFY(! isAccepted());
	}

	// %F and %f read the same while the folios are numbered by position:
	// each wire is known by its own formula nevertheless.
	void twoFormulasReadingTheSame()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		diagram->border_and_titleblock.setFolio("1");
		auto* node = symbol(diagram, "terminal");
		wire(symbol(diagram), node, "B1");
		for (const QString& formula : {"%F-7", "%f-7"})
		{
			auto* each			 = wire(node, symbol(diagram), {});
			auto  properties	 = each->properties();
			properties.m_formula = formula;
			each->setProperties(properties);
		}
		const auto written = [&project]()
		{
			return DuplicateLabels::severalNumbers(&project)
				.value(0)
				.written;
		};
		const QStringList before = written();
		QCOMPARE(before.size(), 3);
		diagram->border_and_titleblock.setFolio("5");
		QCOMPARE(written(), before);
	}

	// Two cables, two numbers: no duplicate, as the folio shows them
	void numbersWithTheCableName()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		for (const QString& cable : {"W1", "W2"})
		{
			auto* each			 = isolated(diagram, {});
			auto  properties	 = each->properties();
			properties.m_formula = "%wb-7";
			properties.m_cable	 = cable;
			each->setProperties(properties);
			QCOMPARE(DuplicateLabels::displayedLabel(each), cable + "-7");
		}
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		isolated(diagram, "W1-7");
		QCOMPARE(DuplicateLabels::find(&project).size(), 1);
	}

	// Pipes carry no potential
	void aPipeHasNoWireNumber()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		auto*	   middle  = symbol(diagram, "terminal");
		wire(middle, symbol(diagram), "101");
		auto* nozzle = symbol(diagram, "pipe");
		auto* pipe	 = wire(nozzle, middle, "P1");
		QCOMPARE(pipe->medium(), TerminalData::Pipe);
		wire(nozzle, symbol(diagram, "pipe"), "P2");
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
		wire(symbol(diagram), middle, "102");
		const auto groups = DuplicateLabels::severalNumbers(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().label, QString("101, 102"));
	}

	// A star: one source linked to a report on each of several folios is
	// one potential, whichever of its wires is met first.
	void severalNumbersFromAStar()
	{
		QETProject project;
		QList<Element*> branches;
		for (const QString& number : {"24V", "25V", "24V"})
		{
			auto* folio	 = project.addNewDiagram();
			auto* branch = symbol(folio, "previous_report");
			wire(branch, symbol(folio), number);
			branches.append(branch);
		}
		auto* folio	 = project.addNewDiagram();
		auto* source = symbol(folio, "next_report");
		wire(symbol(folio), source, "24V");
		source->setReportStar(true);
		for (Element* branch : std::as_const(branches))
			source->linkToElement(branch);
		QCOMPARE(source->linkedElements().size(), 3);
		const auto groups = DuplicateLabels::severalNumbers(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().label, QString("24V, 25V"));
		QCOMPARE(groups.first().occurrences.size(), 4);
		QCOMPARE(groups.first().occurrences.first().label, QString("25V"));
	}

	// A bridge joins two numbers only when the project says bridges join
	// the circuit; else it is documentation.
	void severalNumbersOverAStripBridge()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		auto*	   a	   = symbol(diagram, "terminal");
		auto*	   b	   = symbol(diagram, "terminal");
		wire(symbol(diagram), a, "1");
		wire(symbol(diagram), b, "2");
		auto* strip = project.newTerminalStrip({}, {}, "X1");
		QVERIFY(strip);
		QVERIFY(strip->addTerminal(a));
		QVERIFY(strip->addTerminal(b));
		QVERIFY(strip->setBridge(
			{static_cast<TerminalElement*>(a)->realTerminal(),
			 static_cast<TerminalElement*>(b)->realTerminal()}));
		QVERIFY(! project.bridgesJoinPotential());
		QVERIFY(DuplicateLabels::severalNumbers(&project).isEmpty());
		project.setBridgesJoinPotential(true);
		QCOMPARE(DuplicateLabels::severalNumbers(&project).size(), 1);
	}

	void deviceRelationsIncludingExcludedMaster()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   master = symbol(first, "master", "K1");
		auto*	   a	  = symbol(first, "slave", "K1");
		auto*	   b	  = symbol(second, "slave", "K1");
		master->linkToElement(a);
		master->linkToElement(b);
		QCOMPARE(master->linkedElements().size(), 2);
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		auto* other	 = symbol(second, "master", "K1");
		auto  groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().kind, DuplicateLabels::Kind::Component);
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 4);
		exclude(master, "true");
		groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 3);
		exclude(other, "true");
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
	}

	void componentsClashOnlyInOnePlace()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		setPlace(first, {}, "UV1");
		setPlace(second, {}, "UV2");
		auto* a = symbol(first, "simple", "F1");
		auto* b = symbol(second, "simple", "F1");
		QCOMPARE(DuplicateLabels::place(a), QString("+UV1"));
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		// The element's own location comes before its folio's.
		auto info = b->elementInformations();
		info.addValue(QStringLiteral("location"), QStringLiteral("UV1"));
		b->setElementInformations(info);
		auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().place, QString("+UV1"));
		// A plant is not a location of the same name.
		setPlace(second, "UV1", {});
		info.remove(QStringLiteral("location"));
		b->setElementInformations(info);
		QCOMPARE(DuplicateLabels::place(b), QString("=UV1"));
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		setPlace(second, {}, "UV2");
		// A contact drawn on another folio is part of its master's device,
		// in the master's place.
		auto* master  = symbol(second, "master", "K1");
		auto* contact = symbol(first, "slave", "K1");
		master->linkToElement(contact);
		symbol(first, "simple", "K1");
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		symbol(second, "simple", "K1");
		groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().place, QString("+UV2"));
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 3);
		DuplicateLabelsDialog dialog(&project);
		auto* tree = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		QCOMPARE(
			tree->topLevelItem(0)->text(0),
			QCoreApplication::translate(
				"DuplicateLabelsDialog",
				"Duplicate component: %1 in %2")
				.arg("K1", "+UV2"));
	}

	// A symbol in a structure box is in the box's place, as its texts and
	// the parts list say: two F1 on one folio, one of them in +FIELD, are
	// two devices. A box with no location of its own leaves the folio's.
	void componentsInAStructureBoxAreInItsPlace()
	{
		QETProject project;
		auto*	   folio = project.addNewDiagram();
		setPlace(folio, "P1", "UV1");
		auto* inside  = symbol(folio, "simple", "F1");
		auto* outside = symbol(folio, "simple", "F1");
		auto* field	  = new StructureBoxItem(
			 inside->scenePos() - QPointF(40, 40),
			 inside->scenePos() + QPointF(40, 40));
		field->setLocation(QStringLiteral("FIELD"));
		folio->addItem(field);
		QCOMPARE(DuplicateLabels::place(inside), QString("=P1+FIELD"));
		QCOMPARE(DuplicateLabels::place(outside), QString("=P1+UV1"));
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		field->setLocation({});
		const auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().place, QString("=P1+UV1"));
	}

	void stripBridgesJoinSignals()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		auto*	   a	   = symbol(diagram, "terminal");
		auto*	   b	   = symbol(diagram, "terminal");
		wire(symbol(diagram), a, "0V");
		wire(symbol(diagram), b, "0V");
		QCOMPARE(DuplicateLabels::find(&project).size(), 1);
		auto* strip = project.newTerminalStrip({}, {}, "X1");
		QVERIFY(strip);
		QVERIFY(strip->addTerminal(a));
		QVERIFY(strip->addTerminal(b));
		QVERIFY(strip->setBridge(
			{static_cast<TerminalElement*>(a)->realTerminal(),
			 static_cast<TerminalElement*>(b)->realTerminal()}));
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		strip->unBridge({static_cast<TerminalElement*>(a)->realTerminal()});
		QCOMPARE(DuplicateLabels::find(&project).size(), 1);
	}

	void terminalSymbolsOnOnePotentialAreOneComponent()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   splice = symbol(first, "terminal", "X0:6L");
		auto*	   out	  = symbol(first, "next_report");
		auto*	   in	  = symbol(second, "previous_report");
		auto*	   again  = symbol(second, "terminal", "X0:6L");
		wire(symbol(first), splice, "6L");
		wire(splice, out, "6L");
		wire(in, again, "6L");
		out->linkToElement(in);
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		// Another terminal block with that number, on another potential.
		auto* other = symbol(second, "terminal", "X0:6L");
		wire(other, symbol(second), "7L");
		auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().kind, DuplicateLabels::Kind::Component);
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 3);
		// Unwired terminal blocks are separate components.
		symbol(first, "terminal", "X9");
		symbol(second, "terminal", "X9");
		groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 2);
		QCOMPARE(groups.at(1).label, QString("X9"));
		QCOMPARE(groups.at(1).entity_count, 2);
	}

	void caseSensitivityIsConfigurable()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		isolated(first, "w1");
		isolated(second, "W1");
		symbol(first, "simple", "k1");
		symbol(second, "simple", "K1");
		QVERIFY(DuplicateLabels::find(&project, Qt::CaseSensitive).isEmpty());
		const auto groups =
			DuplicateLabels::find(&project, Qt::CaseInsensitive);
		QCOMPARE(groups.size(), 2);
		QCOMPARE(groups.at(0).kind, DuplicateLabels::Kind::Signal);
		QCOMPARE(groups.at(0).label, QString("W1, w1"));
		QCOMPARE(groups.at(0).occurrences.at(0).label, QString("w1"));
		QCOMPARE(groups.at(0).occurrences.at(1).label, QString("W1"));
		QCOMPARE(groups.at(1).kind, DuplicateLabels::Kind::Component);
		QCOMPARE(groups.at(1).label, QString("K1, k1"));
	}

	void folioVariablesCompareAsDisplayed()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		first->border_and_titleblock.setFolio("1");
		second->border_and_titleblock.setFolio("2");
		auto* formula_wire	 = isolated(first, {});
		auto  properties	 = formula_wire->properties();
		properties.m_formula = "%F21";
		formula_wire->setProperties(properties);
		auto* coil = symbol(first);
		auto  info = coil->elementInformations();
		info.addValue(QStringLiteral("formula"), QStringLiteral("%F-K1"));
		coil->setElementInformations(info);
		QCOMPARE(DuplicateLabels::displayedLabel(formula_wire), QString("121"));
		QCOMPARE(DuplicateLabels::displayedLabel(coil), QString("1-K1"));
		auto* manual_wire = isolated(second, "121");
		auto* manual_coil = symbol(second, "simple", "1-K1");
		auto  groups	  = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 2);
		QCOMPARE(groups.at(0).label, QString("121"));
		QCOMPARE(groups.at(1).label, QString("1-K1"));
		// Renaming the folio leaves stored texts behind; the sheet and the
		// check follow the folio.
		first->border_and_titleblock.setFolio("3");
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		properties		= manual_wire->properties();
		properties.text = "321";
		manual_wire->setProperties(properties);
		setLabel(manual_coil, "3-K1");
		groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 2);
		QCOMPARE(groups.at(0).occurrences.at(0).item.data(), formula_wire);
		QCOMPARE(groups.at(0).occurrences.at(0).label, QString("321"));
		QCOMPARE(groups.at(1).occurrences.at(0).item.data(), coil);
		QCOMPARE(groups.at(1).occurrences.at(0).label, QString("3-K1"));
		// Freezing keeps the label the sheet shows now: it is "3-K1" on
		// folio 3, so freezing it must not bring back the "1-K1" of
		// folio 1 -- and renaming the folio again must not move it.
		coil->freezeLabel(true);
		QCOMPARE(DuplicateLabels::displayedLabel(coil), QString("3-K1"));
		formula_wire->setFreezeLabel(true);
		QCOMPARE(
			DuplicateLabels::displayedLabel(formula_wire),
			formula_wire->properties().text);
		first->border_and_titleblock.setFolio("7");
		QCOMPARE(DuplicateLabels::displayedLabel(coil), QString("3-K1"));
	}

	void removedSheetsDoNotJoinSignals()
	{
		QETProject project;
		auto*	   first	  = project.addNewDiagram();
		auto*	   bridge	  = project.addNewDiagram();
		auto*	   last		  = project.addNewDiagram();
		auto*	   out		  = symbol(first, "next_report");
		auto*	   in		  = symbol(bridge, "previous_report");
		auto*	   bridge_out = symbol(bridge, "next_report");
		auto*	   last_in	  = symbol(last, "previous_report");
		wire(symbol(first), out, "W1");
		wire(in, bridge_out, "W1");
		wire(last_in, symbol(last), "W1");
		out->linkToElement(in);
		bridge_out->linkToElement(last_in);
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		project.undoStack()->push(new RemoveDiagramCommand(&project, bridge));
		const auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 2);
		project.undoStack()->undo();
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
	}

	void removedSheetsDoNotJoinDevices()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   master = symbol(second, "master", "K1");
		auto*	   a	  = symbol(first, "slave", "K1");
		auto*	   b	  = symbol(first, "slave", "K1");
		master->linkToElement(a);
		master->linkToElement(b);
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		project.undoStack()->push(new RemoveDiagramCommand(&project, second));
		const auto groups = DuplicateLabels::find(&project);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().entity_count, 2);
		QCOMPARE(groups.first().occurrences.size(), 2);
		project.undoStack()->undo();
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
	}

	void bomFlags_data()
	{
		QTest::addColumn<QString>("flag");
		for (const QString& flag : {"true", "1", "yes", "on", " TRUE "})
			QTest::newRow(qPrintable(flag)) << flag;
	}

	void bomFlags()
	{
		QFETCH(QString, flag);
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		symbol(diagram, "simple", "Q1");
		auto* second = symbol(diagram, "slave", "Q1");
		QCOMPARE(DuplicateLabels::find(&project).size(), 1);
		exclude(second, flag);
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		exclude(second, "false");
		QCOMPARE(DuplicateLabels::find(&project).size(), 1);
	}

	void placeholdersAndNamespaces()
	{
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		isolated(diagram, "_");
		isolated(diagram, "_");
		isolated(diagram, " ");
		isolated(diagram, "W1");
		isolated(diagram, "w1");
		symbol(diagram, "simple", "W1"); // components and signals are separate
		symbol(diagram, "simple", "_");
		symbol(diagram, "simple", "_");
		QVERIFY(DuplicateLabels::find(&project).isEmpty());
		isolated(diagram, " W1 ");
		QCOMPARE(DuplicateLabels::find(&project).size(), 1);
	}

	void dialogNavigatesAndHandlesDeletedItems()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		// A group of signals, then one of components
		const QList<QGraphicsObject*> items {
			isolated(first, "W1"),
			isolated(second, "W1"),
			symbol(first, "simple", "K1"),
			symbol(second, "simple", "K1")};
		ProjectView view(&project, QetAppTest::editor());
		view.resize(1000, 700);
		view.show();
		DuplicateLabelsDialog dialog(&project);
		dialog.show();
		QCoreApplication::processEvents();
		auto* tree = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		QVERIFY(tree);
		QCOMPARE(tree->topLevelItemCount(), 2);
		for (int group = 0; group < 2; ++group)
		{
			auto* root = tree->topLevelItem(group);
			QCOMPARE(root->childCount(), 2);
			for (int i = 0; i < 2; ++i)
			{
				QTest::mouseClick(
					tree->viewport(),
					Qt::LeftButton,
					Qt::NoModifier,
					tree->visualItemRect(root->child(i)).center());
				QCoreApplication::processEvents();
				QGraphicsObject* expected = items.at(2 * group + i);
				auto*			 diagram = DuplicateLabels::diagramOf(expected);
				QCOMPARE(view.currentDiagram()->diagram(), diagram);
				QVERIFY(expected->isSelected());
				QCOMPARE(diagram->selectedItems().size(), 1);
				QVERIFY(
					view.currentDiagram()
						->mapToScene(view.currentDiagram()->viewport()->rect())
						.boundingRect()
						.intersects(expected->sceneBoundingRect()));
			}
		}
		delete items.at(3);
		dialog.showOccurrence(tree->topLevelItem(1)->child(1));
		QCOMPARE(
			dialog.findChild<QLabel*>("duplicateSummary")->text(),
			QCoreApplication::translate(
				"DuplicateLabelsDialog",
				"This occurrence no longer exists. Refresh the results."));
		dialog.findChild<QPushButton*>("refreshDuplicates")->click();
		QCOMPARE(tree->topLevelItemCount(), 1);
	}

	void dialogGroupsAreCollapsibleRows()
	{
		QETProject			  project;
		auto*				  first	   = project.addNewDiagram();
		auto*				  second   = project.addNewDiagram();
		auto*				  terminal = symbol(first, "terminal");
		auto*				  a		   = wire(symbol(first), terminal, "W1");
		auto*				  b		   = wire(terminal, symbol(first), "W1");
		auto*				  alone	   = isolated(second, "W1");
		DuplicateLabelsDialog dialog(&project);
		auto* tree = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		QCOMPARE(tree->columnCount(), 3);
		QCOMPARE(tree->topLevelItemCount(), 1);
		auto* root = tree->topLevelItem(0);
		QVERIFY(root->isExpanded());
		QCOMPARE(root->childCount(), 2);
		const auto occurrences = [](int count)
		{
			return QCoreApplication::translate(
				"DuplicateLabelsDialog",
				"%n occurrences",
				nullptr,
				count);
		};
		auto* joined = root->child(0);
		QCOMPARE(
			joined->text(0),
			QCoreApplication::translate("DuplicateLabelsDialog", "Group %1")
				.arg(1));
		QCOMPARE(joined->text(1), QString("1"));
		QCOMPARE(joined->text(2), occurrences(2));
		QVERIFY(! joined->isExpanded());
		QCOMPARE(joined->childCount(), 2);
		auto* single = root->child(1);
		QCOMPARE(single->text(1), QString("2"));
		QCOMPARE(single->text(2), occurrences(1));
		QCOMPARE(single->childCount(), 1);
		QCOMPARE(single->child(0)->text(0), QString("W1"));
		// A group row shows its first occurrence.
		dialog.showOccurrence(single);
		QVERIFY(alone->isSelected());
		dialog.showOccurrence(joined->child(1));
		QVERIFY(a->isSelected() != b->isSelected());
	}

	// A device drawn again on a cabinet layout, a folio marked as one or a
	// plate, is the one of the schematic; what may be two devices clashes.
	void aLayoutViewIsTheWiredDevice()
	{
		QETProject project;
		auto* first	 = project.addNewDiagram();
		auto* second = project.addNewDiagram();
		auto* layout = project.addNewDiagram();
		auto* wired	 = symbol(first, "simple", "K1");
		auto* view	 = symbol(layout, "simple", "K1");
		const auto count = [&project]()
		{ return DuplicateLabels::find(&project).size(); };
		// Neither has a wire: nothing says which is the device
		QCOMPARE(count(), 1);
		wire(wired, symbol(first), "1");
		// A folio with no wire is not a cabinet layout for that
		QCOMPARE(count(), 1);
		// A plate under the symbol makes one, a plate elsewhere does not
		auto* plate = new QetShapeItem(
			QPointF(2000, 2000), QPointF(2400, 2400), QetShapeItem::Rectangle);
		layout->addItem(plate);
		plate->setPanelData(PanelData::defaults(PanelData::Surface));
		QCOMPARE(count(), 1);
		plate->setPos(view->sceneBoundingRect().center() - QPointF(2200, 2200));
		QCOMPARE(count(), 0);
		delete plate;
		QCOMPARE(count(), 1);
		// So does the folio marked as a cabinet layout
		layout->setCabinetLayoutEnabled(true);
		QCOMPARE(count(), 0);
		// Two part numbers are two devices
		const auto part = [](Element* element, const QString& number)
		{
			auto info = element->elementInformations();
			info.addValue(QStringLiteral("manufacturer_reference"), number);
			element->setElementInformations(info);
		};
		part(wired, "A9");
		QCOMPARE(count(), 0);
		part(view, "B1");
		QCOMPARE(count(), 1);
		part(view, "A9");
		QCOMPARE(count(), 0);
		// Twice on one layout: two devices
		auto* again = symbol(layout, "simple", "K1");
		QCOMPARE(count(), 1);
		setLabel(again, "K2");
		QCOMPARE(count(), 0);
		// Another on the schematic, with a wire or without: two devices
		auto* other = symbol(second, "simple", "K1");
		wire(symbol(second), symbol(second), "2");
		QCOMPARE(count(), 1);
		wire(other, symbol(second), "3");
		QCOMPARE(count(), 1);
		setLabel(other, "K3");
		QCOMPARE(count(), 0);
		// Its symbol wired on the layout: it is one more device
		wire(view, symbol(layout), "4");
		QCOMPARE(count(), 1);
	}

	// Symbols with no part number: one line for a device and its contacts,
	// for a strip and for one label; the two options; a symbol accepted on
	// its own stays accepted.
	void noPartNumberIsOneLinePerDevice()
	{
		using CheckSettings::Option;
		QETProject project;
		const bool skip		 = QetSettings::partNumberSkipContacts();
		const bool article	 = QetSettings::partNumberOrArticle();
		const auto restore	 = qScopeGuard(
			  [skip, article]()
			  {
				  QetSettings::setPartNumberSkipContacts(skip);
				  QetSettings::setPartNumberOrArticle(article);
			  });
		QetSettings::setPartNumberSkipContacts(false);
		QetSettings::setPartNumberOrArticle(false);
		auto* folio	  = project.addNewDiagram();
		auto* coil	  = symbol(folio, "master", "K1");
		auto* contact = symbol(folio, "slave");
		auto* loose	  = symbol(folio, "slave", "K9");
		coil->linkToElement(contact);
		auto* one = symbol(folio, "terminal", "X1:1");
		symbol(folio, "terminal", "X1:2");
		symbol(folio, "terminal", "X2:1");
		const auto lines = [&project]()
		{
			QList<int> places;
			for (const auto& finding :
				 ProjectCheck::run(&project, ProjectCheck::Kind::NoPartNumber)
					 .findings)
				places << int(finding.places.size());
			return places;
		};
		// K1 with its contact, K9, X1 with two terminals, X2
		QCOMPARE(lines(), QList<int>({2, 1, 2, 1}));

		// The article number counts only when the option says so
		auto info = coil->elementInformations();
		info.addValue(QStringLiteral("designation"), QStringLiteral("A9"));
		coil->setElementInformations(info);
		QCOMPARE(lines(), QList<int>({2, 1, 2, 1}));
		CheckSettings::setValue(&project, Option::PartNumberOrArticle, true);
		QCOMPARE(lines(), QList<int>({1, 1, 2, 1}));
		// Linked contacts left out: not the one linked to nothing
		CheckSettings::setValue(&project, Option::PartNumberSkipContacts, true);
		QCOMPARE(lines(), QList<int>({1, 2, 1}));
		QVERIFY(loose->isFree());

		// Accepted before the terminals of a strip were one line
		ProjectCheck::Finding alone;
		ProjectCheck::Place	  place;
		place.element = one->uuid();
		alone.places << place;
		CheckSettings::acceptFinding(
			&project,
			CheckSettings::findingId(ProjectCheck::Kind::NoPartNumber, alone),
			"spare");
		QCOMPARE(lines(), QList<int>({1, 1, 1, 1}));
	}

	// K1 in +A1 and K1 in +A2 are two devices, so two lines, whether the
	// symbol, its structure box or its folio says the place. A contact is
	// where its device is.
	void noPartNumberIsOneLinePerPlace()
	{
		const bool skip	   = QetSettings::partNumberSkipContacts();
		const auto restore = qScopeGuard(
			[skip]() { QetSettings::setPartNumberSkipContacts(skip); });
		QetSettings::setPartNumberSkipContacts(false);
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   a	  = symbol(first, "master", "K1");
		auto*	   b	  = symbol(first, "master", "K1");
		const auto lines  = [&project]()
		{
			QStringList texts;
			for (const auto& finding :
				 ProjectCheck::run(&project, ProjectCheck::Kind::NoPartNumber)
					 .findings)
				texts << finding.text.section(':', 0, 0)
						+ QString(" %1").arg(finding.places.size());
			texts.sort();
			return texts;
		};
		const auto set = [](Element* element, const QString& name,
							const QString& value)
		{
			auto info = element->elementInformations();
			info.addValue(name, value);
			element->setElementInformations(info);
		};
		QCOMPARE(lines(), QStringList({"K1 2"}));
		set(a, "location", "A1");
		set(b, "location", "A2");
		QCOMPARE(lines(), QStringList({"+A1-K1 1", "+A2-K1 1"}));
		// One place typed with its sign and without is one place
		set(b, "location", "+A1");
		QCOMPARE(lines(), QStringList({"K1 2"}));
		// So do two plants
		set(b, "plant", "P2");
		QCOMPARE(lines(), QStringList({"+A1-K1 1", "=P2+A1-K1 1"}));
		// The contact is on another folio, with a place of its own
		auto block	  = second->border_and_titleblock.exportTitleBlock();
		block.locmach = "A2";
		second->border_and_titleblock.importTitleBlock(block);
		auto* contact = symbol(second, "slave");
		a->linkToElement(contact);
		QCOMPARE(lines(), QStringList({"+A1-K1 2", "=P2+A1-K1 1"}));
		// The place of the folio
		symbol(second, "master", "K1");
		QCOMPARE(lines(),
				 QStringList({"+A1-K1 2", "+A2-K1 1", "=P2+A1-K1 1"}));
	}

	// An accepted strip stays accepted when a terminal is added to it: only
	// the new one is listed, and taking it back takes back all of them.
	void noPartNumberAcceptedStripGrows()
	{
		const auto kind = ProjectCheck::Kind::NoPartNumber;
		QETProject project;
		auto*	   folio = project.addNewDiagram();
		symbol(folio, "terminal", "X1:1");
		symbol(folio, "terminal", "X1:2");
		const auto findings = [&project, kind]()
		{ return ProjectCheck::run(&project, kind).findings; };
		// The terminals of the lines accepted, or not
		const auto count = [&](bool wanted)
		{
			const auto accepted = CheckSettings::acceptedFindings(&project);
			QList<int> places;
			for (const auto& finding : findings())
				if (accepted.contains(CheckSettings::findingId(
						kind, finding, accepted)) == wanted)
					places << int(finding.places.size());
			return places;
		};
		QCOMPARE(count(false), QList<int>({2}));
		CheckSettings::acceptFinding(&project, kind, findings().first(), "spare");
		QCOMPARE(count(false), QList<int>());
		QCOMPARE(count(true), QList<int>({2}));

		auto* added = symbol(folio, "terminal", "X1:9");
		QCOMPARE(count(false), QList<int>({1}));
		QCOMPARE(count(true), QList<int>({2}));
		for (const auto& finding : findings())
			if (finding.places.size() == 1)
				QCOMPARE(finding.places.first().element, added->uuid());

		// Accepted for another reason: its own line keeps its own note
		for (const auto& finding : findings())
			if (finding.places.size() == 1)
				CheckSettings::acceptFinding(&project, kind, finding, "later");
		QCOMPARE(count(false), QList<int>());
		QCOMPARE(count(true).size(), 2);

		for (const auto& finding : findings())
			CheckSettings::unacceptFinding(&project, kind, finding);
		QCOMPARE(count(false), QList<int>({3}));
		QVERIFY(CheckSettings::acceptedFindings(&project).isEmpty());
	}

	// One designation, one device: two unlinked symbols with one label in
	// one place agree to be one -- a socket drawn on two sheets -- and clash
	// only when they name different part numbers. Terminal blocks still go
	// by their potentials.
	void sameDesignationIsOneDevice()
	{
		using Rule = DuplicateLabels::ComponentRule;
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   a	  = symbol(first, "simple", "XS13");
		auto*	   b	  = symbol(second, "simple", "XS13");
		QCOMPARE(DuplicateLabels::find(&project).size(), 1);
		QVERIFY(DuplicateLabels::find(&project, Qt::CaseSensitive,
									  Rule::SameDesignation).isEmpty());
		// One part number on one of them: no disagreement
		auto info = a->elementInformations();
		info.addValue(QStringLiteral("manufacturer_reference"), QStringLiteral("A9"));
		a->setElementInformations(info);
		QVERIFY(DuplicateLabels::find(&project, Qt::CaseSensitive,
									  Rule::SameDesignation).isEmpty());
		// Another on the other: two devices under one name
		info = b->elementInformations();
		info.addValue(QStringLiteral("manufacturer_reference"), QStringLiteral(" B1 "));
		b->setElementInformations(info);
		auto groups = DuplicateLabels::find(&project, Qt::CaseSensitive,
											Rule::SameDesignation);
		QCOMPARE(groups.size(), 1);
		QCOMPARE(groups.first().parts, QStringList({"A9", "B1"}));
		QCOMPARE(groups.first().entity_count, 2);
		QVERIFY(DuplicateLabels::find(&project).first().parts.isEmpty());
		// Terminal blocks of one number on two potentials still clash
		auto* t1 = symbol(first, "terminal", "X1:2");
		auto* t2 = symbol(second, "terminal", "X1:2");
		wire(symbol(first), t1, "1");
		wire(symbol(second), t2, "2");
		groups = DuplicateLabels::find(&project, Qt::CaseSensitive,
									   Rule::SameDesignation);
		QCOMPARE(groups.size(), 2);
		// The dialog follows the setting and says why
		const bool previous = QetSettings::duplicateLabelsByDesignation();
		const auto restore	= qScopeGuard(
			 [previous]()
			 { QetSettings::setDuplicateLabelsByDesignation(previous); });
		QetSettings::setDuplicateLabelsByDesignation(true);
		DuplicateLabelsDialog dialog(&project);
		auto* tree = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		auto* option = dialog.findChild<QCheckBox*>("duplicateByDesignation");
		QVERIFY(tree && option && option->isChecked());
		QCOMPARE(tree->topLevelItemCount(), 2);
		QStringList titles;
		for (int i = 0; i < tree->topLevelItemCount(); ++i)
			titles << tree->topLevelItem(i)->text(0);
		const QString parts = QCoreApplication::translate(
			"DuplicateLabelsDialog", "%1 — different part numbers: %2")
			.arg(QCoreApplication::translate("DuplicateLabelsDialog",
											 "Duplicate component: %1")
					 .arg("XS13"),
				 "A9, B1");
		QVERIFY2(titles.contains(parts), qPrintable(titles.join(" | ")));
		option->setChecked(false);
		QCOMPARE(tree->topLevelItemCount(), 2);
		QVERIFY(! QetSettings::duplicateLabelsByDesignation());
	}

	void dialogCaseOption()
	{
		const bool previous = QetSettings::duplicateLabelsCaseSensitive();
		const auto restore	= qScopeGuard(
			 [previous]()
			 { QetSettings::setDuplicateLabelsCaseSensitive(previous); });
		QetSettings::setDuplicateLabelsCaseSensitive(false);
		QETProject project;
		auto*	   diagram = project.addNewDiagram();
		isolated(diagram, "w1");
		isolated(diagram, "W1");
		DuplicateLabelsDialog dialog(&project);
		auto* tree	 = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		auto* option = dialog.findChild<QCheckBox*>("duplicateCaseSensitive");
		QVERIFY(option);
		QVERIFY(! option->isChecked());
		QCOMPARE(tree->topLevelItemCount(), 1);
		auto* root = tree->topLevelItem(0);
		QCOMPARE(root->child(0)->child(0)->text(0), QString("w1"));
		QCOMPARE(root->child(1)->child(0)->text(0), QString("W1"));
		option->setChecked(true);
		QVERIFY(QetSettings::duplicateLabelsCaseSensitive());
		QCOMPARE(tree->topLevelItemCount(), 0);
		DuplicateLabelsDialog reopened(&project);
		QVERIFY(reopened.findChild<QCheckBox*>("duplicateCaseSensitive")
					->isChecked());
	}

	void dialogRejectsRemovedSheets()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		isolated(first, "W1");
		auto*				  removed = isolated(second, "W1");
		DuplicateLabelsDialog dialog(&project);
		auto* tree = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		auto* row  = tree->topLevelItem(0)->child(1)->child(0);
		project.undoStack()->push(new RemoveDiagramCommand(&project, second));
		dialog.showOccurrence(row);
		QVERIFY(! removed->isSelected());
		QCOMPARE(
			dialog.findChild<QLabel*>("duplicateSummary")->text(),
			QCoreApplication::translate(
				"DuplicateLabelsDialog",
				"This occurrence no longer exists. Refresh the results."));
		project.undoStack()->undo();
		dialog.showOccurrence(row);
		QVERIFY(removed->isSelected());
	}

	void dialogActivatesItsProject()
	{
		auto* editor = QetAppTest::editor();
		editor->newProject();
		auto* project = editor->currentProjectView()->project();
		QList<QPointer<QETProject>> opened {project};

		// Closed once the dialog is gone, as the user closes them, so that
		// the next cases find the editor without these projects.
		const auto close = qScopeGuard(
			[&opened]()
			{
				for (const auto& p : std::as_const(opened)) closeInEditor(p);
			});
		auto* diagram =
			editor->currentProjectView()->currentDiagram()->diagram();
		isolated(diagram, "W1");
		isolated(diagram, "W1");
		DuplicateLabelsDialog dialog(project, editor);
		editor->newProject();
		auto* other = editor->currentProjectView()->project();
		opened << other;
		editor->activateProject(other);
		QCOMPARE(editor->currentProjectView()->project(), other);
		auto* tree = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		dialog.showOccurrence(tree->topLevelItem(0)->child(0)->child(0));
		QCOMPARE(editor->currentProjectView()->project(), project);
		QCOMPARE(
			editor->currentProjectView()->currentDiagram()->diagram(),
			diagram);
	}

	void translatedDialog_data()
	{
		QTest::addColumn<QString>("language");
		QTest::addColumn<int>("count");
		QTest::addColumn<QString>("summary");
		QTest::newRow("English singular")
			<< "en" << 1 << "1 duplicate label found.";
		QTest::newRow("English plural")
			<< "en" << 2 << "2 duplicate labels found.";
		QTest::newRow("Spanish singular")
			<< "es" << 1 << "Se ha encontrado 1 identificador duplicado.";
		QTest::newRow("Spanish plural")
			<< "es" << 2 << "Se han encontrado 2 identificadores duplicados.";
	}

	void translatedDialog()
	{
		QFETCH(QString, language);
		QFETCH(int, count);
		QFETCH(QString, summary);
		QTranslator translator;
		QVERIFY(translator.load(
			QStringLiteral(QET_TEST_TRANSLATIONS_DIR "/qet_") + language
			+ ".qm"));
		QVERIFY(QCoreApplication::installTranslator(&translator));
		const auto remove_translator =
			qScopeGuard([&translator]()
						{ QCoreApplication::removeTranslator(&translator); });
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		for (int i = 0; i < count; ++i)
		{
			const QString label = QStringLiteral("K%1").arg(i + 1);
			symbol(first, "simple", label);
			symbol(second, "simple", label);
		}
		DuplicateLabelsDialog dialog(&project);
		QCOMPARE(
			dialog.findChild<QLabel*>("duplicateSummary")->text(),
			summary);
		QCOMPARE(
			dialog.windowTitle(),
			language == "es" ?
				QString::fromUtf8("Señales y componentes duplicados") :
				QStringLiteral("Duplicate signals and components"));
		auto* tree = dialog.findChild<QTreeWidget*>("duplicateOccurrences");
		QCOMPARE(
			tree->topLevelItem(0)->text(0),
			language == "es" ? QStringLiteral("Componente duplicado: K1") :
							   QStringLiteral("Duplicate component: K1"));
	}

	void editorActionWorksForReadOnlyProjects()
	{
		auto* diagram = QetAppTest::diagram();
		QVERIFY(diagram);
		auto* editor = QetAppTest::editor();
		auto* action = editor->findChild<QAction*>("findDuplicateLabels");
		QVERIFY(action);
		// In the Project menu, right below Clean project
		QAction* above = nullptr;
		for (QMenu* menu : editor->findChildren<QMenu*>())
		{
			const auto actions = menu->actions();
			const auto at	   = actions.indexOf(action);
			if (at > 0) above = actions.at(at - 1);
		}
		QVERIFY(above);
		QCOMPARE(
			above->text(),
			QCoreApplication::translate("QETDiagramEditor", "Clean project"));
		diagram->project()->setReadOnly(true);
		QCoreApplication::processEvents();
		QVERIFY(action->isEnabled());
		action->trigger();
		auto* dialog = editor->findChild<DuplicateLabelsDialog*>();
		QVERIFY(dialog);
		QVERIFY(dialog->isVisible());
		dialog->close();
		diagram->project()->setReadOnly(false);
	}

	// A project opened with folios not built yet: the dialog builds them
	// first, showing its progress, and leaves the project as it found it.
	void dialogShowsFolioBuildProgress()
	{
		QETProject project;
		for (int i = 0; i < 3; ++i)
			isolated(project.addNewDiagram(), QStringLiteral("W1"));
		const QString path = m_definitions.filePath("progress.qet");
		{
			QFile file(path);
			QVERIFY(file.open(QIODevice::WriteOnly));
			file.write(project.toXml().toByteArray());
		}
		QETProject reopened(path);
		QCOMPARE(reopened.state(), QETProject::Ok);
		QVERIFY2(
			reopened.unloadedFolioCount() > 0,
			"the fixture must exercise lazy folios");
		QStringList shown;
		QTimer		watch;
		connect(
			&watch,
			&QTimer::timeout,
			this,
			[&shown]()
			{
				for (QWidget* widget : QApplication::topLevelWidgets())
					if (auto* progress = qobject_cast<QProgressDialog*>(widget);
						progress && progress->isVisible())
						shown << progress->labelText();
			});
		watch.start(0);
		DuplicateLabelsDialog dialog(&reopened);
		watch.stop();
		QCOMPARE(reopened.unloadedFolioCount(), 0);
		QVERIFY2(
			! shown.isEmpty()
				&& shown.last()
					   == QCoreApplication::translate(
							  "DuplicateLabelsDialog",
							  "Reading folio %1 of %2...")
							  .arg(3)
							  .arg(3),
			qPrintable(shown.join(QStringLiteral(" | "))));
		QVERIFY(! QApplication::overrideCursor());
		QCOMPARE(
			dialog.findChild<QTreeWidget*>("duplicateOccurrences")
				->topLevelItemCount(),
			1);
		// Built now: refreshing builds nothing and shows nothing.
		shown.clear();
		watch.start(0);
		dialog.refresh();
		watch.stop();
		QVERIFY(shown.isEmpty());
	}

	// A .qetz container; dialogShowsFolioBuildProgress() reads a .qet file
	// with folios not built yet.
	void lazySaveReload()
	{
		QETProject project;
		auto*	   first  = project.addNewDiagram();
		auto*	   second = project.addNewDiagram();
		auto*	   out	  = symbol(first, "next_report");
		auto*	   in	  = symbol(second, "previous_report");
		wire(symbol(first), out, "LINKED");
		wire(in, symbol(second), "LINKED");
		out->linkToElement(in);
		isolated(first, "ISOLATED");
		isolated(second, "ISOLATED");
		symbol(first, "simple", "DUPLICATE");
		symbol(second, "simple", "DUPLICATE");
		const auto before = DuplicateLabels::find(&project);
		QCOMPARE(before.size(), 2);
		const QString path = m_definitions.filePath("roundtrip.qetz");
		QString		  error;
		QVERIFY2(
			QetzWriter::write(project.toXml(), path, &error),
			qPrintable(error));
		QETProject reopened(path);
		QCOMPARE(reopened.state(), QETProject::Ok);
		QVERIFY2(
			reopened.unloadedFolioCount() > 0,
			"the fixture must exercise lazy folios");
		const int  undo_count = reopened.undoStack()->count();
		const auto after	  = DuplicateLabels::find(&reopened);
		QCOMPARE(after.size(), before.size());
		for (int i = 0; i < before.size(); ++i)
		{
			QCOMPARE(after.at(i).kind, before.at(i).kind);
			QCOMPARE(after.at(i).label, before.at(i).label);
			QCOMPARE(after.at(i).entity_count, before.at(i).entity_count);
			QCOMPARE(
				after.at(i).occurrences.size(),
				before.at(i).occurrences.size());
		}
		QCOMPARE(reopened.undoStack()->count(), undo_count);
		QCOMPARE(reopened.unloadedFolioCount(), 0);
	}
};

QET_APP_TEST_MAIN(tst_duplicatelabels)
#include "tst_duplicatelabels.moc"
