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
#include "qetapptest.h"
#include "qetapp.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "cable/cable.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "duplicatelabels.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/livecheck.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "undocommand/changeelementinformationcommand.h"
#include "utils/qetsettings.h"
#include "wiringrules.h"

#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUndoStack>

/**
	Check while drawing: the findings a project has already are only
	noted, those an edit brings in are reported until they are put right.
*/
class tst_livecheck : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	QString copy(const QString &fixture)
	{
		const QString path = m_dir.filePath(fixture);
		QFile::remove(path);
		if (!QFile::copy(QFINDTESTDATA(QStringLiteral("fixtures/") + fixture), path)) return {};
		QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
		return path;
	}

		/// Symbols which nothing links and which are no terminal blocks:
		/// two of them with one label clash
	static QList<Element *> loneSymbols(QETProject &project)
	{
		QList<Element *> list;
		for (Diagram *folio : project.diagrams())
			for (Element *element : folio->elements())
				if ((element->linkType() & (Element::Simple | Element::Master))
					&& element->linkedElements().isEmpty()
					&& !element->isFreezeLabel())
					list << element;
		return list;
	}

	static void label(QETProject &project, Element *element, const QString &text)
	{
		const DiagramContext before = element->elementInformations();
		DiagramContext after = before;
		after.addValue(QStringLiteral("formula"), QString());
		after.addValue(QStringLiteral("label"), text);
			// One place for all of them, whatever box or folio they are in
		after.addValue(QStringLiteral("plant"), QStringLiteral("LIVE"));
		after.addValue(QStringLiteral("location"), QStringLiteral("LIVE"));
		project.undoStack()->push(
			new ChangeElementInformationCommand(element, before, after));
	}

		/// Long enough for a pass to start and end
	static bool settle(LiveCheck &check)
	{
		QTest::qWait(400);
		return check.isReady();
	}

	private slots:
		void initTestCase() {QVERIFY(m_dir.isValid());}

		void offByDefault()
		{
			QVERIFY(!QetSettings::checkWhileDrawing());
			QetSettings::setCheckWhileDrawing(true);
			QVERIFY(QetSettings::checkWhileDrawing());
			QetSettings::setCheckWhileDrawing(false);
		}

			/// Not switched on, it neither builds a folio nor reports
		void idleUntilActive()
		{
			QETProject project(copy(QStringLiteral("every_feature.qet")));
			const int waiting = project.unloadedFolioCount();
			QVERIFY(waiting > 0);
			LiveCheck check(&project);
			check.setQuietTime(10);
			QVERIFY(!settle(check));
			QCOMPARE(project.unloadedFolioCount(), waiting);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			QCOMPARE(project.unloadedFolioCount(), 0);
			QVERIFY(!project.undoStack()->canUndo());
		}

		void reportsWhatAnEditBringsIn()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY2(symbols.size() >= 4, "the fixture has too few symbols");
				// A clash there before it is switched on
			label(project, symbols.at(0), QStringLiteral("-OLD1"));
			label(project, symbols.at(1), QStringLiteral("-OLD1"));

			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			QVERIFY(check.news().isEmpty());
			QSignalSpy changed(&check, &LiveCheck::newsChanged);

				// An edit that brings in nothing
			label(project, symbols.at(2), QStringLiteral("-NEW1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			QCOMPARE(changed.count(), 0);

				// A second -NEW1
			label(project, symbols.at(3), QStringLiteral("-NEW1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::DuplicateLabels);
			QVERIFY(check.news().first().finding.text.contains(QStringLiteral("-NEW1")));
			QCOMPARE(changed.count(), 1);

				// It stays through another edit, and goes once undone. The
				// clash of before, undone back, is nothing new
			label(project, symbols.at(0), QStringLiteral("-OLD2"));
			QVERIFY(settle(check));
			QCOMPARE(int(check.news().size()), 1);
			project.undoStack()->undo();
			project.undoStack()->undo();
			QTRY_VERIFY(check.news().isEmpty());

				// Those two with another label they share are
			label(project, symbols.at(0), QStringLiteral("-NEW2"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			label(project, symbols.at(1), QStringLiteral("-NEW2"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QVERIFY(check.news().first().finding.text.contains(QStringLiteral("-NEW2")));
		}

			/// All that is still to do, there before or not, and nothing
			/// of it among the news. It goes as the drawing is finished
		void listsWhatIsUnfinished()
		{
			QVERIFY(!QetSettings::listUnfinishedWhileDrawing());
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QVERIFY(settle(check));
			QVERIFY(check.unfinished().isEmpty());

			const auto counts = [&check]() {
				QHash<ProjectCheck::Kind, int> found;
				for (const auto &one : check.unfinished()) ++found[one.kind];
				return found;
			};
			QSignalSpy changed(&check, &LiveCheck::unfinishedChanged);
			check.setListsUnfinished(true);
			QTRY_COMPARE(changed.count(), 1);
			const auto before = counts();
			int all = 0;
			for (const auto kind : LiveCheck::unfinishedKinds()) {
				QVERIFY(!LiveCheck::kinds().contains(kind));
				const int found = int(ProjectCheck::run(&project, kind).findings.size());
				QCOMPARE(before.value(kind), found);
				all += found;
			}
			QVERIFY(all > 0);

			using Kind = ProjectCheck::Kind;
			label(project, loneSymbols(project).first(), QStringLiteral("-K?"));
			QTRY_COMPARE(counts().value(Kind::UnansweredPrompts),
						 before.value(Kind::UnansweredPrompts) + 1);
			QVERIFY(check.news().isEmpty());
			project.undoStack()->undo();
			QTRY_COMPARE(counts(), before);

			check.setListsUnfinished(false);
			QVERIFY(check.unfinished().isEmpty());
		}

			/// Three of one label: with one given another, the two left
			/// are nothing new. A third added to two is
		void fewerIsNotNewMoreIs()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 4);
			for (int i = 0 ; i < 3 ; ++i)
				label(project, symbols.at(i), QStringLiteral("-OLD1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			label(project, symbols.at(2), QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());

			label(project, symbols.at(3), QStringLiteral("-OLD1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(int(check.news().first().finding.places.size()), 3);

				// Told to be quiet about it
			check.dismiss();
			QVERIFY(check.news().isEmpty());
			label(project, symbols.at(2), QStringLiteral("-FREE2"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
		}

			/// A check switched off for the project does not report; an
			/// option changed is no edit to report
		void followsTheProjectsChoices()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 4);
			const auto option = CheckSettings::Option::DuplicatesCaseSensitive;
			CheckSettings::setValue(&project, option, true);
			label(project, symbols.at(0), QStringLiteral("-CASE1"));
			label(project, symbols.at(1), QStringLiteral("-case1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			CheckSettings::setValue(&project, option, false);
			label(project, symbols.at(2), QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());

			CheckSettings::setRuleEnabled(&project, ProjectCheck::Kind::DuplicateLabels, false);
			label(project, symbols.at(3), QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
		}

			/// A drawing of its own: points to wire, @p count of them
		QList<Element *> points(QETProject &project, int count)
		{
			const QString path = QStringLiteral("import/point.elmt");
			auto *collection = project.embeddedElementCollection();
			QDomDocument document;
			document.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"simple\" width=\"20\" height=\"20\" "
				"hotspot_x=\"10\" hotspot_y=\"10\"><names><name lang=\"en\">point</name></names>"
				"<description><terminal x=\"0\" y=\"0\" orientation=\"n\" "
				"uuid=\"{6d2a0e43-7b51-4a8e-9a5f-0c1f2d3e4b01}\"/></description></definition>"));
			if (!collection->exist(path))
				collection->addElementDefinition(QStringLiteral("import"), QStringLiteral("point"),
												 document.documentElement());
			Diagram *diagram = project.addNewDiagram();
			QList<Element *> list;
			for (int i = 0 ; i < count ; ++i) {
				int state = 0;
				Element *element = ElementFactory::Instance()->createElement(
					ElementsLocation(QStringLiteral("embed://") + path, &project), nullptr, &state);
				if (!element) return {};
				diagram->addItem(element);
				element->setPos(40 + 40 * i, 100);
				list << element;
			}
			return list;
		}
		static Conductor *wire(QETProject &project, Element *from, Element *to,
							   const QString &text, const QString &type = QString())
		{
			auto *conductor = new Conductor(from->terminals().first(), to->terminals().first());
			ConductorProperties properties = conductor->properties();
			properties.text = text;
			properties.m_potential_type = type;
			conductor->setProperties(properties);
			project.undoStack()->push(new AddGraphicsObjectCommand(conductor, from->diagram()));
			return conductor;
		}
		static void typesOn(QETProject &project, bool on)
		{
			PotentialTypes types = project.potentialTypes();
			types.setEnabled(on);
			project.setPotentialTypes(types);
		}

			/// One more wire on a potential whose fault is known is no news;
			/// a third potential, or a third type, is
		void aKnownPotentialMayGrow()
		{
			QETProject project;
			typesOn(project, true);
			const auto p = points(project, 14);
			QCOMPARE(int(p.size()), 14);
			wire(project, p[0], p[1], QStringLiteral("1"));
			wire(project, p[2], p[3], QStringLiteral("1"));
			wire(project, p[4], p[5], QStringLiteral("7"), QStringLiteral("L1"));
			wire(project, p[4], p[6], QStringLiteral("7"), QStringLiteral("N"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			wire(project, p[1], p[7], QStringLiteral("1"));
			wire(project, p[5], p[8], QStringLiteral("7"), QStringLiteral("L1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());

			wire(project, p[9], p[10], QStringLiteral("1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::DuplicateLabels);
				//Told to be quiet about it, then one wire more
			check.dismiss();
			wire(project, p[10], p[11], QStringLiteral("1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());

			wire(project, p[8], p[12], QStringLiteral("7"), QStringLiteral("PE"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::PotentialTypes);
		}

			/// More wires on a terminal which had too many, a third cable
		void aKnownProblemMadeWorseIsNews()
		{
			QETProject project;
			WiringRules::Settings rules;
			rules.own = true;
			rules.max_wires = 2;
			WiringRules::setMasterEnabled(true);
			project.setWiringRules(rules);
			const auto p = points(project, 8);
			QCOMPARE(int(p.size()), 8);
			Conductor *core = nullptr;
			for (int i = 1 ; i < 4 ; ++i) core = wire(project, p[0], p[i], QString());
			const auto cable = [&project, core](const QString &name) {
				auto *added = new Cable(&project);
				added->setDesignation(name);
				added->setCoreCount(2);
				project.addCable(added);
				CableCore of;
				of.core = 0;
				of.conductor = core->uuid();
				added->setCore(of);
				project.dataBase()->updateDB();
			};
			cable(QStringLiteral("-W1"));
			cable(QStringLiteral("-W2"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			wire(project, p[5], p[6], QString());
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			wire(project, p[0], p[4], QString());
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::WiresPerTerminal);
			check.dismiss();
			cable(QStringLiteral("-W3"));
			wire(project, p[6], p[7], QString());
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::WireInTwoCables);
		}

			/// Two of one label, both given another one between two passes
		void anotherLabelForBothIsNews()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 2);
			label(project, symbols.at(0), QStringLiteral("-OLD1"));
			label(project, symbols.at(1), QStringLiteral("-OLD1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			label(project, symbols.at(0), QStringLiteral("-NEW5"));
			label(project, symbols.at(1), QStringLiteral("-NEW5"));
			QTRY_COMPARE(int(check.news().size()), 1);
		}

			/// What was reported stays when an option is set, and what the
			/// option brings in is not blamed on the next edit
		void settingAnOptionIsNoEdit()
		{
			QETProject project;
			const auto p = points(project, 12);
			QCOMPARE(int(p.size()), 12);
			wire(project, p[0], p[1], QStringLiteral("1"));
			wire(project, p[4], p[5], QStringLiteral("7"), QStringLiteral("L1"));
			wire(project, p[4], p[6], QStringLiteral("7"), QStringLiteral("N"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			wire(project, p[2], p[3], QStringLiteral("1"));
			QTRY_COMPARE(int(check.news().size()), 1);

			const auto unused = CheckSettings::Option::UnwiredSkipContacts;
			const auto used = CheckSettings::Option::DuplicatesCaseSensitive;
			for (const auto option : {unused, used}) {
				CheckSettings::setValue(&project, option, !CheckSettings::value(&project, option));
				wire(project, p[7], p[option == used ? 8 : 9], QString());
				QVERIFY(settle(check));
				QCOMPARE(int(check.news().size()), 1);
				CheckSettings::setValue(&project, option, !CheckSettings::value(&project, option));
			}
			typesOn(project, !project.potentialTypes().isEnabled());
			wire(project, p[9], p[10], QString());
			QVERIFY(settle(check));
			QCOMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::DuplicateLabels);
		}

			/// Too many wires, put right, and one too many again: that is
			/// news, though there were more at first. Undone, it is not
		void putRightAndBrokenAgainIsNews()
		{
			QETProject project;
			WiringRules::Settings rules;
			rules.own = true;
			rules.max_wires = 2;
			WiringRules::setMasterEnabled(true);
			project.setWiringRules(rules);
			const auto p = points(project, 8);
			QCOMPARE(int(p.size()), 8);
			for (int i = 1 ; i < 5 ; ++i) wire(project, p[0], p[i], QString());
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			project.undoStack()->undo();
			project.undoStack()->undo();
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			project.undoStack()->redo();
			project.undoStack()->redo();
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			project.undoStack()->undo();
			project.undoStack()->undo();
			QVERIFY(settle(check));
			wire(project, p[0], p[6], QString());
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(check.news().first().kind, ProjectCheck::Kind::WiresPerTerminal);
		}

			/// One of three given another label: the two left are the
			/// duplicate of before, though its text is another
		void aDuplicateWithOneSpellingLessIsNoNews()
		{
			const auto option = CheckSettings::Option::DuplicatesCaseSensitive;
			const bool was = CheckSettings::value(nullptr, option);
			const auto put_back = qScopeGuard([option, was]() {
				CheckSettings::setValue(nullptr, option, was);
			});
			CheckSettings::setValue(nullptr, option, false);
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 3);
			label(project, symbols.at(0), QStringLiteral("-OLD1"));
			label(project, symbols.at(1), QStringLiteral("-OLD1"));
			label(project, symbols.at(2), QStringLiteral("-old1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			label(project, symbols.at(2), QStringLiteral("-NEW6"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
		}

			/// An option that adds to a reported finding leaves it reported,
			/// and what it finds by itself is not blamed on the next edit,
			/// in any project the option goes for
		void anOptionThatFindsMore()
		{
			const auto option = CheckSettings::Option::DuplicatesCaseSensitive;
			const bool was = CheckSettings::value(nullptr, option);
			const auto put_back = qScopeGuard([option, was]() {
				CheckSettings::setValue(nullptr, option, was);
			});
			CheckSettings::setValue(nullptr, option, true);
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			QETProject other;
			QETApp::registerProject(&project);
			QETApp::registerProject(&other);
			const auto unregister = qScopeGuard([&project, &other]() {
				QETApp::unregisterProject(&project);
				QETApp::unregisterProject(&other);
			});
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 6);
			label(project, symbols.at(0), QStringLiteral("-k1"));
			label(project, symbols.at(1), QStringLiteral("-K1"));
			label(project, symbols.at(3), QStringLiteral("-a1"));
			label(project, symbols.at(4), QStringLiteral("-A1"));
			const auto p = points(other, 6);
			QCOMPARE(int(p.size()), 6);
			wire(other, p[0], p[1], QStringLiteral("x1"));
			LiveCheck check(&project), other_check(&other);
			for (LiveCheck *one : {&check, &other_check}) {
				one->setQuietTime(10);
				one->setActive(true);
			}
			QTRY_VERIFY(check.isReady() && other_check.isReady());
			label(project, symbols.at(2), QStringLiteral("-K1"));
			QTRY_COMPARE(int(check.news().size()), 1);

			CheckSettings::setValue(&project, option, false);
			QVERIFY(settle(check));
			QCOMPARE(int(check.news().size()), 1);
			QVERIFY(check.news().first().finding.text.contains(QStringLiteral("-k1")));
			label(project, symbols.at(5), QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QCOMPARE(int(check.news().size()), 1);
				//In the other project the edit comes after the option
			wire(other, p[2], p[3], QStringLiteral("X1"));
			QTRY_COMPARE(int(other_check.news().size()), 1);
		}

			/// A folio put in front changes the labels its number is in:
			/// the duplicates behind it are those of before
		void aFolioInFrontIsNoNews()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 3);
			for (int i = 0 ; i < 2 ; ++i) {
				label(project, symbols.at(i), QString());
				DiagramContext info = symbols.at(i)->elementInformations();
				info.addValue(QStringLiteral("formula"), QStringLiteral("%f-K1"));
				symbols.at(i)->setElementInformations(info);
			}
			const auto p = points(project, 6);
			for (int i = 0 ; i < 4 ; i += 2) {
				Conductor *one = wire(project, p[i], p[i + 1], QStringLiteral("1"));
				ConductorProperties properties = one->properties();
				properties.m_formula = QStringLiteral("%f.9");
				one->setProperties(properties);
			}
			const auto shown = [&project]() {
				QStringList list;
				for (const auto &finding : ProjectCheck::run(
						 &project, ProjectCheck::Kind::DuplicateLabels).findings)
					list << finding.text;
				return list;
			};
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			const auto before = shown();
			project.addNewDiagram(0);
			label(project, symbols.at(2), QStringLiteral("-FREE7"));
			QVERIFY(settle(check));
			QVERIFY(shown() != before);
			QCOMPARE(shown().size(), before.size());
			QVERIFY(check.news().isEmpty());

				//One more wire on it, with its number typed in
			wire(project, p[3], p[4], p[2]->terminals().first()->conductors()
											 .first()->properties().text);
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
		}

			/// Two symbols with one formula, put right by moving one, then
			/// the other moved to it: another label, so that is news
		void anotherLabelOfOneFormulaIsNews()
		{
			QETProject project;
			const auto p = points(project, 20);
			QCOMPARE(int(p.size()), 20);
			for (int i = 0 ; i < 2 ; ++i) {
				p[i]->setPos(100, 200 + 40 * i);
				label(project, p[i], QString());
				DiagramContext info = p[i]->elementInformations();
				info.addValue(QStringLiteral("formula"), QStringLiteral("-K%c"));
				p[i]->setElementInformations(info);
			}
			const QString before = DuplicateLabels::displayedLabel(p[0]);
			QCOMPARE(DuplicateLabels::displayedLabel(p[1]), before);
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			p[0]->setPos(500, 200);
			label(project, p[2], QStringLiteral("-FREE1"));
			QVERIFY(settle(check));
			QVERIFY(check.news().isEmpty());
			QVERIFY(DuplicateLabels::displayedLabel(p[0]) != before);
			p[1]->setPos(500, 240);
			label(project, p[2], QStringLiteral("-FREE2"));
			QTRY_COMPARE(int(check.news().size()), 1);
				//Both back where they were: the duplicate of before
			p[0]->setPos(100, 200);
			p[1]->setPos(100, 240);
			label(project, p[2], QStringLiteral("-FREE3"));
			QTRY_VERIFY(check.news().isEmpty());
		}

			/// Bridges set to join potentials: what that finds is not
			/// blamed on the next edit
		void joiningByBridgesIsAnOption()
		{
			QETProject project(copy(QStringLiteral("bridge_tracks.qet")));
			typesOn(project, true);
			TerminalStrip *strip = project.terminalStrip().value(0);
			QVERIFY(strip);
			QList<QSharedPointer<RealTerminal>> ends;
			for (const auto &real : strip->realTerminals())
				if (real->element() && strip->bridgesOf(real).isEmpty()
					&& real->element()->terminals().first()->conductors().isEmpty())
					ends << real;
			QVERIFY(ends.size() >= 2);
			ends = ends.mid(0, 2);
			QVERIFY(strip->setBridge(ends));
			const auto p = points(project, 4);
			for (int i = 0 ; i < 2 ; ++i) {
				p[i]->diagram()->removeItem(p[i]);
				ends.at(i)->element()->diagram()->addItem(p[i]);
				wire(project, ends.at(i)->element(), p[i], QString(),
					 i ? QStringLiteral("N") : QStringLiteral("L1"));
			}

			const auto found = [&project](ProjectCheck::Kind kind) {
				return int(ProjectCheck::run(&project, kind).findings.size());
			};
			const int types = found(ProjectCheck::Kind::PotentialTypes);
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			project.setBridgesJoinPotential(true);
			label(project, p[2], QStringLiteral("-K76"));
			QVERIFY(settle(check));
			QCOMPARE(found(ProjectCheck::Kind::PotentialTypes), types + 1);
			QVERIFY(check.news().isEmpty());

				//Inheriting places changes no check: a fault made next is news
			project.setPlantAndLocationInherited(true);
			label(project, p[2], QStringLiteral("-K77"));
			label(project, p[3], QStringLiteral("-K77"));
			QTRY_COMPARE(int(check.news().size()), 1);
		}

			/// Joined terminals made one circuit: a clash it brings is the
			/// option's, no news
		void joiningByDrawingsIsAnOption()
		{
			QETProject project(copy(QStringLiteral("bridge_tracks.qet")));
			typesOn(project, true);
			TerminalStrip *strip = project.terminalStrip().value(0);
			QVERIFY(strip);
			QList<QSharedPointer<RealTerminal>> ends;
			for (const auto &real : strip->realTerminals())
				if (real->element() && strip->bridgesOf(real).isEmpty()
					&& real->element()->terminals().first()->conductors().isEmpty())
					ends << real;
			QVERIFY(ends.size() >= 2);
			QVERIFY(strip->joinTerminals(ends.at(0), {ends.at(1)}));
			const auto p = points(project, 4);
			for (int i = 0 ; i < 2 ; ++i) {
				p[i]->diagram()->removeItem(p[i]);
				ends.at(i)->element()->diagram()->addItem(p[i]);
				wire(project, ends.at(i)->element(), p[i], QString(),
					 i ? QStringLiteral("N") : QStringLiteral("L1"));
			}
			const auto found = [&project]() {
				return int(ProjectCheck::run(
							   &project, ProjectCheck::Kind::PotentialTypes)
						   .findings.size());
			};
			const int types = found();
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());

			project.setJoinedTerminalsOneCircuit(true);
			label(project, p[2], QStringLiteral("-K76"));
			QVERIFY(settle(check));
			QCOMPARE(found(), types + 1);
			QVERIFY(check.news().isEmpty());
		}

			/// Accepted, or its check switched off: gone without an edit
		void acceptedItGoes()
		{
			QETProject project;
			const auto p = points(project, 8);
			QCOMPARE(int(p.size()), 8);
			wire(project, p[0], p[1], QStringLiteral("1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			wire(project, p[2], p[3], QStringLiteral("1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			CheckSettings::acceptFinding(&project, CheckSettings::findingId(
				check.news().first().kind, check.news().first().finding), QStringLiteral("meant"));
			QTRY_VERIFY(check.news().isEmpty());

			wire(project, p[4], p[5], QStringLiteral("1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			CheckSettings::setRuleEnabled(&project, ProjectCheck::Kind::DuplicateLabels, false);
			QTRY_VERIFY(check.news().isEmpty());
		}

			/// A new project is ready to be checked, whatever its memory
			/// held before
		void aNewProjectIsReady()
		{
			alignas(QETProject) static unsigned char memory[sizeof(QETProject)];
			volatile unsigned char *byte = memory;
			for (size_t i = 0 ; i < sizeof(memory) ; ++i) byte[i] = 0x5a;
			auto *project = new (memory) QETProject;
			const auto state = project->state();
			project->~QETProject();
			QCOMPARE(int(state), int(QETProject::Ok));
		}

			/// An edit made while the first pass is under way is an edit
		void anEditInTheFirstPassCounts()
		{
			QETProject project;
			const auto p = points(project, 4);
			QCOMPARE(int(p.size()), 4);
			wire(project, p[0], p[1], QStringLiteral("1"));
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTest::qWait(0);
			wire(project, p[2], p[3], QStringLiteral("1"));
			QTRY_COMPARE(int(check.news().size()), 1);
		}

			/// Switched off it forgets; the parts of a finding are what its
			/// lasting id is made of
		void switchedOffItForgets()
		{
			QETProject project(copy(QStringLiteral("motor_branches.qet")));
			const auto symbols = loneSymbols(project);
			QVERIFY(symbols.size() >= 2);
			LiveCheck check(&project);
			check.setQuietTime(10);
			check.setActive(true);
			QTRY_VERIFY(check.isReady());
			label(project, symbols.at(0), QStringLiteral("-NEW1"));
			label(project, symbols.at(1), QStringLiteral("-NEW1"));
			QTRY_COMPARE(int(check.news().size()), 1);
			QCOMPARE(int(CheckSettings::findingParts(check.news().first().finding).size()), 2);
			check.setActive(false);
			QVERIFY(check.news().isEmpty());
			QVERIFY(!check.isReady());
			label(project, symbols.at(1), QStringLiteral("-NEW2"));
			QTest::qWait(100);
			QVERIFY(!check.isReady());
		}
};

QET_APP_TEST_MAIN(tst_livecheck)

#include "tst_livecheck.moc"
